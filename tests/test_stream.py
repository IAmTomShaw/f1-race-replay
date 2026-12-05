import json
import socket
import time

from src.services import stream as stream_mod
from src.services.stream import SLOW_KEYS, TelemetryStreamClient, TelemetryStreamServer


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


def test_client_rejects_oversized_unterminated_message(monkeypatch):
    monkeypatch.setattr(stream_mod, "_MAX_BUFFER_BYTES", 1024)

    listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    listener.bind(("localhost", 0))
    listener.listen(1)
    port = listener.getsockname()[1]

    client = TelemetryStreamClient(host="localhost", port=port)
    errors = []
    client.error_occurred.connect(errors.append)
    client.running = True
    client._connect_to_server()

    conn, _ = listener.accept()
    try:
        conn.sendall(b"x" * 2048)
        client._receive_data()
        assert client.connected is False
        assert any("maximum buffer size" in err.lower() for err in errors)
    finally:
        conn.close()
        listener.close()
        client.stop()
