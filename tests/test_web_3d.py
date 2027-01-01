import gzip
import http.client
import json
import socket
import threading
from http.server import ThreadingHTTPServer
from types import SimpleNamespace

import numpy as np
import pandas as pd
import pytest
from fastf1.exceptions import DataNotLoadedError

from src.web import data_builder
from src.web.data_builder import (
    FLOATS_PER_SLOT,
    TRACK_RESAMPLE_POINTS,
    build_3d_track_geometry,
    build_demo_session_payload,
    build_web_session_payload,
    pack_frames_binary,
)
from src.web.server import ReplayServer, ReplayWebState, make_handler


class _SessionWithoutTimingData:
    # Mimics what FastF1's Session.load() leaves behind when no timing data exists:
    # it only logs warnings, and reading .laps raises DataNotLoadedError.

    def __init__(self, start_utc, laps_loaded=False):
        self.date = start_utc
        self.event = {"EventName": "Abu Dhabi Grand Prix"}
        self._laps_loaded = laps_loaded

    @property
    def laps(self):
        if self._laps_loaded:
            return pd.DataFrame()
        raise DataNotLoadedError("The data you are trying to access has not been loaded yet.")


def _utc_now():
    return pd.Timestamp.now(tz="UTC").tz_localize(None)


def _load_returns(monkeypatch, session):
    monkeypatch.setattr(data_builder, "enable_cache", lambda: None)
    monkeypatch.setattr(data_builder, "load_session", lambda *args: session)


def test_session_payload_explains_a_session_that_has_not_run_yet(monkeypatch):
    _load_returns(monkeypatch, _SessionWithoutTimingData(_utc_now() + pd.Timedelta(days=4)))

    with pytest.raises(RuntimeError, match="hasn't taken place yet") as exc:
        build_web_session_payload(2026, 23, "R")

    assert "2026 Abu Dhabi Grand Prix (Race)" in str(exc.value)


@pytest.mark.parametrize("laps_loaded", [False, True], ids=["laps-not-loaded", "laps-empty"])
def test_session_payload_explains_missing_data_for_a_past_session(monkeypatch, laps_loaded):
    past_start = _utc_now() - pd.Timedelta(hours=3)
    _load_returns(monkeypatch, _SessionWithoutTimingData(past_start, laps_loaded=laps_loaded))

    with pytest.raises(RuntimeError, match="No timing data is available") as exc:
        build_web_session_payload(2026, 23, "S")

    assert "2026 Abu Dhabi Grand Prix (Sprint)" in str(exc.value)


def test_session_payload_uses_telemetry_when_circuit_annotations_are_missing(monkeypatch):
    angles = np.linspace(0, 2 * np.pi, 120, endpoint=False)
    telemetry = pd.DataFrame({"X": 4000 * np.cos(angles), "Y": 3000 * np.sin(angles)})
    lap = SimpleNamespace(get_telemetry=lambda: telemetry)
    session = SimpleNamespace(
        event={"EventName": "Spanish Grand Prix", "Location": "Madrid"},
        laps=SimpleNamespace(empty=False, pick_fastest=lambda: lap),
        drivers=[],
        get_circuit_info=lambda: None,
    )
    _load_returns(monkeypatch, session)
    monkeypatch.setattr(data_builder, "get_driver_colors", lambda _: {})
    monkeypatch.setattr(data_builder, "_build_fast_vectorized_session", lambda **_: (b"", 1, 12.5, 1, [], [], [], []))

    meta, _ = build_web_session_payload(2026, 14, "R")

    assert meta["session_info"]["location"] == "Madrid"
    assert meta["track"]["num_points"] == TRACK_RESAMPLE_POINTS
    assert meta["track"]["corners"] == []


def test_build_3d_track_geometry_extracts_elevation_and_drs():
    angles = np.linspace(0, 2 * np.pi, 200, endpoint=False)
    # FastF1 coordinates are in decimeters (0.1 m)
    df = pd.DataFrame({
        "X": np.cos(angles) * 5000.0,
        "Y": np.sin(angles) * 4000.0,
        "Z": 100.0 + 150.0 * np.sin(angles),
        "DRS": np.where((angles > 0.5) & (angles < 1.3), 12, 0),
    })
    corners_df = pd.DataFrame({
        "X": [5000.0, 0.0],
        "Y": [0.0, 4000.0],
        "Number": [1, 2],
        "Letter": ["", "A"],
    })

    track, project_xy = build_3d_track_geometry(df, rotation_deg=15.0, corners_df=corners_df)

    assert track["num_points"] == TRACK_RESAMPLE_POINTS
    assert len(track["x"]) == TRACK_RESAMPLE_POINTS
    assert len(track["y"]) == TRACK_RESAMPLE_POINTS
    assert len(track["z"]) == TRACK_RESAMPLE_POINTS
    assert track["bounds"]["elevation_delta_m"] > 20.0
    assert len(track["drs_zones"]) == 1
    assert [c["label"] for c in track["corners"]] == ["1", "2A"]

    px, py, pz = project_xy(np.array([5000.0, np.nan]), np.array([0.0, np.nan]))
    assert np.isfinite(px[0]) and np.isfinite(py[0]) and np.isfinite(pz[0])
    assert np.isnan(px[1]) and np.isnan(py[1]) and np.isnan(pz[1])


def test_pack_frames_binary_layout_and_values():
    angles = np.linspace(0, 2 * np.pi, 120, endpoint=False)
    df = pd.DataFrame({
        "X": np.cos(angles) * 3000.0,
        "Y": np.sin(angles) * 3000.0,
        "Z": np.zeros_like(angles),
        "DRS": np.zeros_like(angles),
    })
    _, project_xy = build_3d_track_geometry(df)

    frames = [
        {
            "t": 12.5,
            "lap": 3,
            "safety_car": {"x": 3000.0, "y": 0.0, "phase": "on_track", "alpha": 1.0},
            "drivers": {
                "VER": {
                    "x": 3000.0,
                    "y": 0.0,
                    "speed": 312.5,
                    "throttle": 99.0,
                    "brake": 0.0,
                    "lap": 3,
                    "position": 1,
                    "gear": 8,
                    "tyre": 0,
                    "tyre_life": 11,
                    "drs": 12,
                    "in_pit": False,
                }
            },
        }
    ]
    statuses = [{"status": "4", "start_time": 10.0, "end_time": 50.0}]

    raw, count, eff_fps = pack_frames_binary(frames, ["VER", "NOR"], statuses, project_xy, stride=1)
    assert count == 1
    assert eff_fps == 25.0

    arr = np.frombuffer(raw, dtype="<f4")
    # 1 header slot + 2 driver slots = 3 * 8 = 24 floats
    assert len(arr) == 3 * FLOATS_PER_SLOT
    assert np.isclose(arr[0], 12.5)
    assert np.isclose(arr[1], 3.0)
    assert np.isfinite(arr[2])  # SC worldX
    assert np.isclose(arr[7], 4.0)  # SC status code

    ver_slot = arr[FLOATS_PER_SLOT : 2 * FLOATS_PER_SLOT]
    nor_slot = arr[2 * FLOATS_PER_SLOT : 3 * FLOATS_PER_SLOT]
    assert np.isfinite(ver_slot[0])
    assert np.isclose(ver_slot[3], 312.5)
    assert int(ver_slot[6]) == 3 * 10000 + 1 * 100 + 8
    assert int(ver_slot[7]) == 11 * 1000 + 0 * 100 + 2 * 10 + 0
    assert np.isnan(nor_slot[0])  # Absent driver encoded as NaN


def test_web_server_serves_demo_and_threejs_assets():
    state = ReplayWebState()
    meta, demo_bin = build_demo_session_payload()
    expected_bytes = (
        meta["buffer_format"]["num_frames"]
        * meta["buffer_format"]["slots_per_frame"]
        * meta["buffer_format"]["floats_per_slot"]
        * 4
    )
    assert len(demo_bin) == expected_bytes

    server = ThreadingHTTPServer(("127.0.0.1", 0), make_handler(state))
    port = server.server_address[1]
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()

    try:
        conn = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
        conn.request("GET", "/api/demo/meta.json", headers={"Accept-Encoding": "gzip"})
        resp = conn.getresponse()
        assert resp.status == 200
        raw = resp.read()
        if resp.getheader("Content-Encoding") == "gzip":
            raw = gzip.decompress(raw)
        parsed = json.loads(raw.decode("utf-8"))
        assert parsed["session_key"] == "demo"
        assert len(parsed["drivers"]) == 20

        conn.request("GET", "/api/circuits/suzuka")
        circuit = conn.getresponse()
        assert circuit.status == 200
        payload = json.loads(circuit.read())
        assert payload["id"] == "suzuka"
        assert "name,Suzuka" in payload["csv"]
        assert "track" not in payload["meta"]
        assert payload["meta"]["drivers"] == parsed["drivers"]
        assert "track" in state.get_demo()[0]
        for invalid in ("unknown", "../LICENSE.md", "%2e%2e%2fmonaco"):
            conn.request("GET", f"/api/circuits/{invalid}")
            denied = conn.getresponse()
            assert denied.status == 404
            denied.read()

        conn.request("GET", "/static/vendor/three/three.module.js")
        resp2 = conn.getresponse()
        assert resp2.status == 200
        assert "javascript" in (resp2.getheader("Content-Type") or "")
        resp2.read()
        conn.close()
    finally:
        server.shutdown()
        server.server_close()


def test_running_tyre_codes_reads_cars_on_track_in_a_frame():
    frames = np.full((2, 3, FLOATS_PER_SLOT), np.nan, dtype=np.float32)
    # Driver 1 on track on inters (tyre 3, 12 laps old, DRS off, not in pit)
    frames[1, 1, 0] = 10.0
    frames[1, 1, 7] = 12 * 1000 + 3 * 100
    # Driver 2 retired: no position, so not counted

    assert data_builder.running_tyre_codes(frames, 1).tolist() == [3]
    assert data_builder.running_tyre_codes(frames, 0).tolist() == []


def test_demo_payload_cycles_through_weather_conditions():
    meta, _ = build_demo_session_payload()
    conditions = [s["condition"] for s in meta["weather_timeline"]]

    assert {c["rain"] for c in conditions} == {"none", "drizzle", "rain"}
    assert {c["wind"] for c in conditions} >= {"calm", "windy"}
    assert {c["sky"] for c in conditions} >= {"clear", "partly_cloudy", "cloudy", "overcast"}
    times = [s["t"] for s in meta["weather_timeline"]]
    assert times == sorted(times) and times[-1] < meta["session_info"]["duration_s"]


def test_server_queues_a_burst_of_connections_from_several_tabs():
    # Not serving yet, so every connection has to wait in the listen queue
    server = ReplayServer(("127.0.0.1", 0), make_handler(ReplayWebState()))
    clients = []
    try:
        for _ in range(24):
            clients.append(socket.create_connection(server.server_address, timeout=2))
        assert len(clients) == 24
    finally:
        for client in clients:
            client.close()
        server.server_close()
