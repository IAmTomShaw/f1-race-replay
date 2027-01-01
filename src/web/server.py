"""
HTTP server for the 3D F1 Race Replay web application.

Usage:
    python main.py --web [--port 8765] [--no-browser]
    python -m src.web.server
"""

from __future__ import annotations

import gzip
import json
import mimetypes
import os
import threading
import traceback
import uuid
import webbrowser
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

from src.f1_data import enable_cache, get_race_weekends_by_year
from src.gui.f1tv_login_dialog import _f1account, get_auth_status, needs_sign_in
from src.lib.season import get_season
from src.web.data_builder import build_demo_session_payload, build_web_session_payload

STATIC_DIR = Path(__file__).resolve().parent / "static"
CIRCUIT_DIR = Path(__file__).resolve().parents[2] / "cpp" / "track_engine" / "tracks"


def circuit_files() -> dict[str, Path]:
    """Only expose local circuit definitions, never a path supplied by an HTTP client."""
    return {
        path.stem: path for path in sorted(CIRCUIT_DIR.glob("*.csv"))
        if path.is_file() and not path.is_symlink() and path.stem.isascii()
        and path.stem.replace("_", "").replace("-", "").isalnum()
    }

mimetypes.add_type("application/javascript", ".js")
mimetypes.add_type("application/javascript", ".mjs")
mimetypes.add_type("text/css", ".css")
mimetypes.add_type("application/wasm", ".wasm")
mimetypes.add_type("application/octet-stream", ".bin")


class ReplayWebState:
    """Thread-safe state store for schedules, background load jobs, and session payloads."""

    def __init__(self, max_cached_sessions: int = 3):
        self._lock = threading.Lock()
        self._max_cached = max_cached_sessions
        self._sessions: dict[str, tuple[dict, bytes]] = {}
        self._session_order: list[str] = []
        self._schedules: dict[int, list[dict]] = {}
        self._jobs: dict[str, dict] = {}
        self._demo: tuple[dict, bytes] | None = None

    def get_demo(self) -> tuple[dict, bytes]:
        with self._lock:
            if self._demo is not None:
                return self._demo
        demo = build_demo_session_payload()
        with self._lock:
            self._demo = demo
            return demo

    def get_schedule(self, year: int) -> list[dict]:
        with self._lock:
            if year in self._schedules:
                return self._schedules[year]
        weekends = get_race_weekends_by_year(year)
        with self._lock:
            self._schedules[year] = weekends
        return weekends

    def get_session(self, session_key: str) -> tuple[dict, bytes] | None:
        if session_key == "demo":
            return self.get_demo()
        with self._lock:
            return self._sessions.get(session_key)

    def put_session(self, session_key: str, meta: dict, frames_bin: bytes) -> None:
        with self._lock:
            if session_key in self._sessions:
                self._session_order.remove(session_key)
            self._sessions[session_key] = (meta, frames_bin)
            self._session_order.append(session_key)
            while len(self._session_order) > self._max_cached:
                evict = self._session_order.pop(0)
                self._sessions.pop(evict, None)

    def start_load_job(self, year: int, round_number: int, session_type: str = "R") -> dict:
        session_key = f"{year}_{round_number}_{session_type}"
        with self._lock:
            if session_key in self._sessions:
                job_id = f"cached-{session_key}"
                job = {
                    "job_id": job_id,
                    "session_key": session_key,
                    "status": "ready",
                    "stage": "Loaded from memory cache",
                    "progress": 100,
                    "error": None,
                }
                self._jobs[job_id] = job
                return dict(job)

            # Reuse active job if same session is already loading
            for existing in self._jobs.values():
                if existing["session_key"] == session_key and existing["status"] == "loading":
                    return dict(existing)

            job_id = uuid.uuid4().hex[:12]
            job = {
                "job_id": job_id,
                "session_key": session_key,
                "status": "loading",
                "stage": "Queued...",
                "progress": 2,
                "error": None,
            }
            self._jobs[job_id] = job

        def _worker():
            def _progress(stage: str, pct: int):
                with self._lock:
                    if job_id in self._jobs:
                        self._jobs[job_id]["stage"] = stage
                        self._jobs[job_id]["progress"] = int(pct)

            try:
                if needs_sign_in():
                    raise RuntimeError(
                        "F1TV sign-in required by FastF1. Click 'F1TV Sign-in' in the top bar first."
                    )
                meta, frames_bin = build_web_session_payload(
                    year=year,
                    round_number=round_number,
                    session_type=session_type,
                    progress_cb=_progress,
                )
                self.put_session(session_key, meta, frames_bin)
                with self._lock:
                    self._jobs[job_id]["status"] = "ready"
                    self._jobs[job_id]["stage"] = "Ready"
                    self._jobs[job_id]["progress"] = 100
            except Exception as exc:
                traceback.print_exc()
                with self._lock:
                    self._jobs[job_id]["status"] = "error"
                    self._jobs[job_id]["stage"] = "Failed"
                    self._jobs[job_id]["error"] = str(exc) or exc.__class__.__name__

        threading.Thread(target=_worker, daemon=True).start()
        return dict(job)

    def get_job(self, job_id: str) -> dict | None:
        with self._lock:
            job = self._jobs.get(job_id)
            return dict(job) if job else None


def _list_precomputed_files() -> list[str]:
    if not os.path.isdir("computed_data"):
        return []
    return sorted(f for f in os.listdir("computed_data") if f.endswith("_telemetry.pkl"))


def make_handler(state: ReplayWebState):
    class ReplayRequestHandler(BaseHTTPRequestHandler):
        timeout = 15

        def log_message(self, fmt, *args):
            msg = fmt % args if args else fmt
            if "/api/jobs/" not in msg:
                print(f"[web] {msg}", flush=True)

        def _send_bytes(
            self,
            payload: bytes,
            content_type: str,
            status: int = HTTPStatus.OK,
            compress: bool = True,
            cache_control: str = "no-cache",
            head_only: bool = False,
        ):
            accept_enc = self.headers.get("Accept-Encoding", "")
            use_gzip = compress and len(payload) > 1024 and "gzip" in accept_enc
            if use_gzip:
                payload = gzip.compress(payload, compresslevel=1)

            try:
                self.send_response(status)
                self.send_header("Content-Type", content_type)
                self.send_header("Content-Length", str(len(payload)))
                self.send_header("Cache-Control", cache_control)
                self.send_header("Connection", "close")
                if use_gzip:
                    self.send_header("Content-Encoding", "gzip")
                self.end_headers()
                if not head_only and payload:
                    # Large race buffers can exhaust macOS socket buffers in one sendall.
                    view = memoryview(payload)
                    chunk_size = 256 * 1024
                    for offset in range(0, len(view), chunk_size):
                        self.wfile.write(view[offset:offset + chunk_size])
            except (BrokenPipeError, ConnectionResetError):
                pass
            finally:
                self.close_connection = True

        def _send_json(self, obj: dict | list, status: int = HTTPStatus.OK):
            raw = json.dumps(obj, separators=(",", ":")).encode("utf-8")
            self._send_bytes(raw, "application/json; charset=utf-8", status=status)

        def _serve_static(self, rel_path: str):
            target = (STATIC_DIR / rel_path).resolve()
            if not str(target).startswith(str(STATIC_DIR)) or not target.is_file():
                self._send_json({"error": "Not found"}, status=HTTPStatus.NOT_FOUND)
                return
            ctype, _ = mimetypes.guess_type(str(target))
            if target.suffix in (".js", ".mjs"):
                ctype = "application/javascript; charset=utf-8"
            elif target.suffix == ".css":
                ctype = "text/css; charset=utf-8"
            elif target.suffix == ".html":
                ctype = "text/html; charset=utf-8"
            data = target.read_bytes()
            cache = "public, max-age=3600" if "vendor" in rel_path else "no-store, must-revalidate"
            self._send_bytes(data, ctype or "application/octet-stream", cache_control=cache)

        def do_HEAD(self):
            self._handle_get(head_only=True)

        def do_GET(self):
            self._handle_get(head_only=False)

        def _handle_get(self, head_only: bool = False):
            parsed = urlparse(self.path)
            path = parsed.path

            if path == "/favicon.ico":
                self._send_bytes(b"", "image/x-icon", status=HTTPStatus.NO_CONTENT, compress=False, head_only=head_only)
                return

            if path in ("/", "/index.html"):
                self._serve_static("index.html")
                return

            if path.startswith("/static/"):
                self._serve_static(path[len("/static/"):])
                return

            if path == "/api/status":
                signed_in, auth_desc = get_auth_status()
                current_season = get_season()
                self._send_json({
                    "auth": {
                        "signed_in": signed_in,
                        "needs_sign_in": needs_sign_in(),
                        "description": auth_desc,
                    },
                    "current_season": current_season,
                    "years": list(range(current_season, 2017, -1)),
                    "precomputed_files": _list_precomputed_files(),
                    "circuits": list(circuit_files()),
                })
                return

            if path == "/api/schedule":
                qs = parse_qs(parsed.query)
                try:
                    year = int(qs.get("year", [str(get_season())])[0])
                    weekends = state.get_schedule(year)
                    self._send_json({"year": year, "events": weekends})
                except Exception as exc:
                    self._send_json({"error": str(exc)}, status=HTTPStatus.BAD_REQUEST)
                return

            if path.startswith("/api/circuits/"):
                circuit_id = path[len("/api/circuits/"):]
                source = circuit_files().get(circuit_id)
                if source is None:
                    self._send_json({"error": "Unknown circuit"}, status=HTTPStatus.NOT_FOUND)
                    return
                demo, _ = state.get_demo()
                # Both C++ clients build the geometry and packed frames locally.
                meta = {k: v for k, v in demo.items() if k != "track"}
                self._send_json({"meta": meta, "id": circuit_id, "csv": source.read_text(encoding="utf-8-sig")})
                return

            if path == "/api/demo/meta.json":
                meta, _ = state.get_demo()
                self._send_json(meta)
                return

            if path == "/api/demo/frames.bin":
                _, frames_bin = state.get_demo()
                self._send_bytes(frames_bin, "application/octet-stream")
                return

            if path.startswith("/api/jobs/"):
                job_id = path[len("/api/jobs/"):].strip("/")
                job = state.get_job(job_id)
                if job is None:
                    self._send_json({"error": "Unknown job"}, status=HTTPStatus.NOT_FOUND)
                else:
                    self._send_json(job)
                return

            if path.startswith("/api/sessions/"):
                rest = path[len("/api/sessions/"):]
                parts = rest.split("/", 1)
                if len(parts) == 2:
                    session_key, resource = parts
                    item = state.get_session(session_key)
                    if item is None:
                        self._send_json({"error": "Session not loaded"}, status=HTTPStatus.NOT_FOUND)
                        return
                    meta, frames_bin = item
                    if resource == "meta.json":
                        self._send_json(meta)
                        return
                    if resource == "frames.bin":
                        self._send_bytes(frames_bin, "application/octet-stream")
                        return

            self._send_json({"error": "Not found"}, status=HTTPStatus.NOT_FOUND)

        def do_POST(self):
            parsed = urlparse(self.path)
            path = parsed.path
            length = int(self.headers.get("Content-Length", "0") or 0)
            body_raw = self.rfile.read(length) if length > 0 else b"{}"
            try:
                body = json.loads(body_raw.decode("utf-8"))
            except Exception:
                self._send_json({"error": "Invalid JSON body"}, status=HTTPStatus.BAD_REQUEST)
                return

            if path == "/api/sessions/load":
                try:
                    year = int(body["year"])
                    round_number = int(body["round"])
                    session_type = str(body.get("session_type", "R")).upper()
                    if session_type not in ("R", "S"):
                        session_type = "R"
                except (KeyError, TypeError, ValueError):
                    self._send_json({"error": "year and round are required integers"}, status=HTTPStatus.BAD_REQUEST)
                    return

                job = state.start_load_job(year, round_number, session_type=session_type)
                self._send_json(job)
                return

            if path == "/api/auth/login":
                username = str(body.get("username", "")).strip()
                password = str(body.get("password", ""))
                if not username or not password:
                    self._send_json({"error": "Username and password required"}, status=HTTPStatus.BAD_REQUEST)
                    return
                account = _f1account()
                if account is None:
                    self._send_json({"error": "FastF1 version does not support F1TV login"}, status=HTTPStatus.BAD_REQUEST)
                    return
                os.environ["F1_USERNAME"] = username
                os.environ["F1_PASSWORD"] = password
                try:
                    account.get_token(force_renew=True, method="password")
                    signed_in, desc = get_auth_status()
                    self._send_json({"signed_in": signed_in, "description": desc})
                except Exception as exc:
                    self._send_json({"error": str(exc) or exc.__class__.__name__}, status=HTTPStatus.UNAUTHORIZED)
                finally:
                    os.environ.pop("F1_USERNAME", None)
                    os.environ.pop("F1_PASSWORD", None)
                return

            self._send_json({"error": "Not found"}, status=HTTPStatus.NOT_FOUND)

    return ReplayRequestHandler


class ReplayServer(ThreadingHTTPServer):
    """Holds a burst of connections until they are accepted.

    A browser opens six at once per tab, but the default queue holds five. A dropped connection
    loses a JavaScript module, and the page then stays blank.
    """

    request_queue_size = 128


def run_web_server(host: str = "127.0.0.1", port: int = 8765, open_browser: bool = True):
    enable_cache()
    state = ReplayWebState()
    # Warm up instant 3D demo payload
    state.get_demo()

    server = ReplayServer((host, port), make_handler(state))
    url = f"http://{host}:{port}"
    print(f"🏎️  F1 3D Race Replay running at {url}", flush=True)
    if open_browser:
        threading.Timer(0.4, lambda: webbrowser.open(url)).start()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nShutting down 3D web server...")
    finally:
        server.server_close()


if __name__ == "__main__":
    run_web_server()
