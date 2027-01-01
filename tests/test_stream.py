import json
import socket
import struct
import threading
import time

import pytest
from PySide6.QtCore import Qt

from src.services import stream
from src.services.stream import SLOW_KEYS, TelemetryStreamClient, TelemetryStreamServer

TEST_RECONNECT_DELAY_S = 0.2
WAIT_TIMEOUT_S = 3.0
MAX_ERRORS_PER_DISCONNECT = 5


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


class _ClientRecorder:
    # Runs a TelemetryStreamClient's loop on a plain thread and records its signals.

    def __init__(self, port):
        self.client = TelemetryStreamClient(port=port)
        self.statuses = []
        self.errors = []
        self.data = []
        direct = Qt.ConnectionType.DirectConnection
        self.client.connection_status.connect(lambda s: self.statuses.append(s), direct)
        self.client.error_occurred.connect(lambda e: self.errors.append(e), direct)
        self.client.data_received.connect(lambda d: self.data.append(d), direct)
        self.thread = threading.Thread(target=self.client.run, daemon=True)

    def start(self):
        self.thread.start()

    def stop(self):
        self.client.stop()
        self.thread.join(WAIT_TIMEOUT_S)


@pytest.fixture
def listener():
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    sock.bind(("localhost", 0))
    sock.listen(5)
    sock.settimeout(WAIT_TIMEOUT_S)
    yield sock
    sock.close()


@pytest.fixture
def recorder(listener, monkeypatch):
    monkeypatch.setattr(stream, "_RECONNECT_DELAY_S", TEST_RECONNECT_DELAY_S)
    rec = _ClientRecorder(listener.getsockname()[1])
    rec.start()
    yield rec
    rec.stop()


def _wait_for(condition, timeout=WAIT_TIMEOUT_S):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if condition():
            return True
        time.sleep(0.01)
    return condition()


def _reset(conn):
    # SO_LINGER with a zero timeout makes close() send RST instead of FIN
    conn.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
    conn.close()


def test_client_reconnects_after_connection_reset(listener, recorder):
    first, _ = listener.accept()
    first.sendall(b'{"frame_index": 1}\n')
    assert _wait_for(lambda: recorder.data)
    _reset(first)

    second, _ = listener.accept()
    second.close()

    assert recorder.statuses[:4] == ["Connecting...", "Connected", "Disconnected", "Connecting..."]
    assert len(recorder.errors) <= MAX_ERRORS_PER_DISCONNECT


def test_client_closes_socket_and_waits_before_reconnecting_after_clean_close(listener, recorder):
    first, _ = listener.accept()
    first.shutdown(socket.SHUT_WR)
    closed_at = time.monotonic()
    # The client must close its end, which the server sees as EOF
    assert first.recv(1) == b""
    first.close()

    second, _ = listener.accept()
    reconnected_at = time.monotonic()
    second.close()

    assert recorder.statuses[:4] == ["Connecting...", "Connected", "Disconnected", "Connecting..."]
    assert reconnected_at - closed_at >= TEST_RECONNECT_DELAY_S * 0.9


class _AlwaysResetSocket:
    # Mimics Windows, where recv() on a reset socket raises on every call.
    created = []

    def __init__(self, *args):
        self.closed = False
        _AlwaysResetSocket.created.append(self)

    def settimeout(self, timeout):
        pass

    def connect(self, address):
        pass

    def recv(self, size):
        raise ConnectionResetError("Connection reset by peer")

    def close(self):
        self.closed = True


def test_client_does_not_spin_when_recv_keeps_raising(monkeypatch):
    fake_socket_module = type(socket)("fake_socket")
    fake_socket_module.socket = _AlwaysResetSocket
    fake_socket_module.AF_INET = socket.AF_INET
    fake_socket_module.SOCK_STREAM = socket.SOCK_STREAM
    fake_socket_module.timeout = socket.timeout
    monkeypatch.setattr(stream, "socket", fake_socket_module)
    monkeypatch.setattr(stream, "_RECONNECT_DELAY_S", TEST_RECONNECT_DELAY_S)
    _AlwaysResetSocket.created = []
    rec = _ClientRecorder(port=9)
    rec.start()

    time.sleep(TEST_RECONNECT_DELAY_S * 2.5)
    rec.stop()

    attempts = len(_AlwaysResetSocket.created)
    assert 1 <= attempts <= 4
    assert len(rec.errors) <= attempts
    assert rec.statuses.count("Disconnected") == attempts
    assert all(s.closed for s in _AlwaysResetSocket.created)


def test_stop_interrupts_reconnect_wait(listener, monkeypatch):
    monkeypatch.setattr(stream, "_RECONNECT_DELAY_S", 30)
    rec = _ClientRecorder(listener.getsockname()[1])
    rec.start()
    first, _ = listener.accept()
    first.close()
    assert _wait_for(lambda: "Disconnected" in rec.statuses)

    started = time.monotonic()
    rec.stop()

    assert not rec.thread.is_alive()
    assert time.monotonic() - started < 1.0
