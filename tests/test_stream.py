import json
import socket
import struct
import time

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


def test_client_resets_connected_and_waits_after_connection_reset():
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.bind(("localhost", 0))
    srv.listen(1)
    port = srv.getsockname()[1]

    client = TelemetryStreamClient(port=port)
    statuses = []
    sleeps = []
    client.connection_status.connect(statuses.append)

    def fake_sleep(seconds):
        sleeps.append(seconds)
        client.running = False

    client.sleep = fake_sleep

    def drop_with_rst():
        conn, _ = srv.accept()
        # Send TCP RST on close to trigger ConnectionResetError on the client
        conn.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        conn.close()

    import threading
    t = threading.Thread(target=drop_with_rst, daemon=True)
    t.start()

    try:
        client.run()
        assert client.connected is False
        assert "Disconnected" in statuses
        assert sleeps == [2]
    finally:
        t.join(timeout=2.0)
        srv.close()
