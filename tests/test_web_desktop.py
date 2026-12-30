"""The desktop app's launcher: it starts the replay server, opens the app, and stops with it."""

import http.client
import sys
import textwrap

import pytest

from src.web import desktop
from src.web.server import ReplayServer, ReplayWebState, make_handler


@pytest.fixture
def fake_app(tmp_path):
    """Stands in for the C++ app: asks the server for its status and writes down the answer."""
    script = tmp_path / "f1-replay-desktop"
    script.write_text(textwrap.dedent(f"""\
        #!{sys.executable}
        import json, pathlib, sys, urllib.request
        assert sys.argv[1] == "--server"
        status = json.load(urllib.request.urlopen(sys.argv[2] + "/api/status", timeout=5))
        pathlib.Path({str(tmp_path / "seen.txt")!r}).write_text(sys.argv[2] + " " + str(status["current_season"]))
        sys.exit(3)
        """))
    script.chmod(0o755)
    return script


@pytest.mark.skipif(sys.platform == "win32", reason="the fake app is a Unix script")
def test_desktop_app_gets_a_running_server_and_its_exit_code_is_passed_on(fake_app, tmp_path, monkeypatch):
    monkeypatch.setattr(desktop, "enable_cache", lambda: None)

    exit_code = desktop.run_desktop_app(port=0, executable=fake_app)

    url, season = (tmp_path / "seen.txt").read_text().split()
    assert exit_code == 3
    assert url.startswith("http://127.0.0.1:") and int(season) >= 2025
    port = int(url.rsplit(":", 1)[1])
    with pytest.raises(OSError):
        http.client.HTTPConnection("127.0.0.1", port, timeout=1).request("GET", "/")


def test_missing_desktop_app_explains_how_to_build_it(tmp_path):
    with pytest.raises(SystemExit, match="cmake --build"):
        desktop.run_desktop_app(port=0, executable=tmp_path / "nothing-here")


@pytest.mark.parametrize("path", ["/static/cpp/f1-replay.wasm", "/static/cpp/f1-maths.wasm"])
def test_server_sends_webassembly_with_its_own_type(path):
    # Browsers refuse to compile it while it downloads when it has any other type
    server = ReplayServer(("127.0.0.1", 0), make_handler(ReplayWebState()))
    with desktop.serving(server):
        conn = http.client.HTTPConnection("127.0.0.1", server.server_address[1], timeout=5)
        conn.request("GET", path)
        response = conn.getresponse()
        body = response.read()
        conn.close()

    assert response.status == 200
    assert response.getheader("Content-Type") == "application/wasm"
    assert body[:4] == b"\0asm"
