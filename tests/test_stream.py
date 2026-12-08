import json
import socket
import time

import threading

from src.services.stream import SLOW_KEYS, TelemetryStreamServer


def _read_lines(sock, count, timeout=3.0):
    sock.settimeout(timeout)
    buf = b""
    while buf.count(b"\n") < count:
        buf += sock.recv(65536)
    return [json.loads(l) for l in buf.split(b"\n") if l][:count]


def _free_port():
    with socket.socket() as s:
        s.bind(("localhost", 0))
        return s.getsockname()[1]


def test_slow_keys_split_from_ticks_and_replayed_to_new_clients():
    server = TelemetryStreamServer(port=_free_port())
    server.start()
    try:
        server.broadcast({"frame_index": 1, "lap_times": {"VER": []}})
        client = socket.create_connection(("localhost", server.port))
        # A late-joining client gets the cached slow state first
        slow = _read_lines(client, 1)[0]
        assert slow["slow_only"] is True and slow["lap_times"] == {"VER": []}

        server.broadcast({"frame_index": 2})
        tick = _read_lines(client, 1)[0]
        assert tick == {"frame_index": 2}
        assert not set(SLOW_KEYS) & set(tick)
        client.close()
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


def _want(sock, *keys):
    sock.sendall((json.dumps({"want": list(keys)}) + "\n").encode())


def _wait_for(predicate, timeout=3.0):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if predicate():
            return True
        time.sleep(0.01)
    return False


def test_on_request_keys_only_go_to_clients_that_ask():
    server = TelemetryStreamServer(port=_free_port())
    server.start()
    try:
        asker = socket.create_connection(("localhost", server.port))
        other = socket.create_connection(("localhost", server.port))
        _want(asker, "minisectors")
        assert _wait_for(lambda: "minisectors" in server._requested and len(server.clients) == 2)

        server.publish_on_request("minisectors", {"VER": {"2": [1.5]}})
        server.broadcast({"frame_index": 1, "lap_times": {"VER": []}})

        msgs = _read_lines(asker, 3)
        assert {"slow_only": True, "minisectors": {"VER": {"2": [1.5]}}} in msgs
        # The periodic slow state never carries it
        slow = next(m for m in msgs if "lap_times" in m)
        assert "minisectors" not in slow

        for msg in _read_lines(other, 2):
            assert "minisectors" not in msg
        asker.close()
        other.close()
    finally:
        server.stop()


def test_late_request_gets_published_value_immediately():
    server = TelemetryStreamServer(port=_free_port())
    server.start()
    try:
        server.publish_on_request("minisectors", {"LEC": {}})
        client = socket.create_connection(("localhost", server.port))
        _want(client, "minisectors")
        assert _read_lines(client, 1)[0] == {"slow_only": True, "minisectors": {"LEC": {}}}
        client.close()
    finally:
        server.stop()


def test_first_request_handler_runs_once():
    server = TelemetryStreamServer(port=_free_port())
    server.start()
    calls = []
    done = threading.Event()

    def handler():
        calls.append(1)
        done.set()

    try:
        server.on_first_request("minisectors", handler)
        a = socket.create_connection(("localhost", server.port))
        b = socket.create_connection(("localhost", server.port))
        _want(a, "minisectors")
        _want(b, "minisectors", "not_a_key")
        _want(a, "minisectors")
        assert done.wait(3.0)
        time.sleep(0.2)
        assert calls == [1]
        # Registering after a request runs the handler straight away
        server.on_first_request("minisectors", handler)
        assert calls == [1, 1]
        a.close()
        b.close()
    finally:
        server.stop()


def test_unknown_or_malformed_requests_are_ignored():
    server = TelemetryStreamServer(port=_free_port())
    server.start()
    try:
        client = socket.create_connection(("localhost", server.port))
        client.sendall(b'not json\n[1, 2]\n{"want": "minisectors"}\n')
        _want(client, "lap_times")
        assert _wait_for(lambda: len(server.clients) == 1)
        time.sleep(0.2)  # let the reader thread see all the requests
        server.broadcast({"frame_index": 3})
        assert _read_lines(client, 1)[0] == {"frame_index": 3}
        assert server._requested == set()
        client.close()
    finally:
        server.stop()
