import json
import socket
import time

from src.services.stream import SLOW_KEYS, TelemetryStreamServer


def _free_port():
    with socket.socket() as s:
        s.bind(("localhost", 0))
        return s.getsockname()[1]


def test_slow_keys_split_from_ticks_and_replayed_to_new_clients():
    server = TelemetryStreamServer(port=_free_port())
    server.start()
    try:
        server.broadcast({"frame_index": 1, "lap_times": {"VER": []}})
        server.broadcast({"frame_index": 2, "is_paused": True})
        with socket.create_connection(("localhost", server.port), timeout=3) as client:
            with client.makefile() as stream:
                assert json.loads(stream.readline()) == {"slow_only": True, "lap_times": {"VER": []}}
                assert json.loads(stream.readline()) == {"frame_index": 2, "is_paused": True}

                server.broadcast({"frame_index": 0, "is_paused": True})
                tick = json.loads(stream.readline())
                assert tick == {"frame_index": 0, "is_paused": True}
                assert not set(SLOW_KEYS) & set(tick)
    finally:
        server.stop()


def test_stalled_client_does_not_block_broadcast():
    server = TelemetryStreamServer(port=_free_port())
    server.start()
    try:
        stalled = socket.create_connection(("localhost", server.port))
        time.sleep(0.2)
        payload = {"frame_index": 0, "blob": "x" * 100_000}
        start = time.monotonic()
        for i in range(200):
            payload["frame_index"] = i
            server.broadcast(payload)
        assert time.monotonic() - start < 2.0
        stalled.close()
    finally:
        server.stop()
