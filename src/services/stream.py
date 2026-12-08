

# The stream service is used to broadcast telemetry data from the primary replay process to any number of secondary processes/windows (e.g. for running data analysis or additional visualizations in parallel). It uses a simple TCP socket server to send telemetry frames as JSON-encoded messages. Secondary processes can connect to the stream server to receive real-time telemetry data for the current session.

import socket
import json
import threading
import time
from PySide6.QtCore import QThread, Signal

# Keys that rarely change (large or static per session). The server sends them as a
# separate "slow" message instead of repeating them in every per-frame message, and
# the client merges the cached values back into each emitted dict.
SLOW_KEYS = (
  "lap_times", "status_laps", "track_geometry", "driver_colors",
  "circuit_length_m", "has_rc_data", "race_control_events",
)
_SLOW_PREFIX = b'{"slow_only": true'

# Keys that are only sent to windows that ask for them, because most windows
# never use them. A window asks by passing ``wants`` to TelemetryStreamClient,
# which sends one {"want": [...]} line after connecting. They are sent once
# when published (and on request), not with the periodic slow state.
ON_REQUEST_KEYS = ("minisectors",)
_MAX_EMIT_HZ = 30.0


class _ClientChannel:
  # Per-client sender. Holds only the latest tick and latest slow state, so a slow
  # consumer drops stale frames instead of blocking the replay (render) thread.

  def __init__(self, sock, on_close, on_want=None):
    self.sock = sock
    self.on_close = on_close
    self.on_want = on_want
    self.wants = set()
    self.cond = threading.Condition()
    self.tick = None
    self.slow = None
    self.extras = []  # on-request messages; never dropped, unlike ticks
    self.closed = False
    self.sock.settimeout(5.0)
    threading.Thread(target=self._run, daemon=True).start()
    threading.Thread(target=self._read_requests, daemon=True).start()

  def push(self, tick=None, slow=None, extra=None):
    with self.cond:
      if slow is not None:
        self.slow = slow
      if tick is not None:
        self.tick = tick
      if extra is not None:
        self.extras.append(extra)
      self.cond.notify()

  def _read_requests(self):
    # Clients may send {"want": [...]} lines to ask for ON_REQUEST_KEYS.
    buffer = b""
    while not self.closed:
      try:
        chunk = self.sock.recv(4096)
      except socket.timeout:
        continue
      except OSError:
        return
      if not chunk:
        return
      buffer += chunk
      if len(buffer) > 65536:  # nothing legitimate is this long
        return
      *lines, buffer = buffer.split(b"\n")
      for line in lines:
        try:
          msg = json.loads(line)
        except ValueError:
          continue
        wanted = msg.get("want") if isinstance(msg, dict) else None
        if not isinstance(wanted, list):
          continue
        keys = {k for k in wanted if k in ON_REQUEST_KEYS} - self.wants
        if keys:
          self.wants |= keys
          if self.on_want:
            self.on_want(self, keys)

  def _run(self):
    try:
      while True:
        with self.cond:
          while not self.closed and self.tick is None and self.slow is None and not self.extras:
            self.cond.wait()
          if self.closed:
            return
          slow, tick, extras = self.slow, self.tick, self.extras
          self.slow = self.tick = None
          self.extras = []
        # Slow state is sent first so ticks always find their cached values
        for extra in extras:
          self.sock.sendall(extra)
        if slow is not None:
          self.sock.sendall(slow)
        if tick is not None:
          self.sock.sendall(tick)
    except Exception as e:
      if not self.closed:
        print(f"Error sending to client: {e}")
    finally:
      self.close()

  def close(self):
    with self.cond:
      already = self.closed
      self.closed = True
      self.cond.notify()
    if not already:
      try:
        self.sock.close()
      except Exception:
        pass
      self.on_close(self)


class TelemetryStreamServer:

  # This class is going to be hosted by the race_replay window process, which is the primary consumer of telemetry data. It will broadcast the telemetry frames

  def __init__(self, host='localhost', port=9999):
    self.host = host
    self.port = port
    self.clients = []
    self.clients_lock = threading.Lock()
    self.server_socket = None
    self.running = False
    self._slow_state = {}
    self._slow_bytes = None
    self._on_request_bytes = {}  # key -> encoded slow message, once published
    self._requested = set()
    self._request_handlers = {}

  def start(self):
    self.server_socket = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    self.server_socket.bind((self.host, self.port))
    self.server_socket.listen(5)
    self.running = True
    threading.Thread(target=self.accept_clients, daemon=True).start()
  
  def accept_clients(self):
    while self.running:
      try:
        client_socket, addr = self.server_socket.accept()
        print(f"Client connected from {addr}")
        channel = _ClientChannel(client_socket, self._remove_client, self._on_want)
        with self.clients_lock:
          self.clients.append(channel)
          slow = self._slow_bytes
        # Newly connected windows immediately receive the latest slow state
        if slow is not None:
          channel.push(slow=slow)
      except Exception as e:
        if self.running:
          print(f"Error accepting client: {e}")
        break

  def _remove_client(self, channel):
    with self.clients_lock:
      try:
        self.clients.remove(channel)
      except ValueError:
        pass

  def _on_want(self, channel, keys):
    # Runs on the channel's reader thread.
    with self.clients_lock:
      first_time = keys - self._requested
      self._requested |= keys
      ready = [self._on_request_bytes[k] for k in keys if k in self._on_request_bytes]
      handlers = [self._request_handlers[k] for k in first_time if k in self._request_handlers]
    for data in ready:
      channel.push(extra=data)
    for handler in handlers:
      handler()

  def on_first_request(self, key, handler):
    """Call ``handler()`` the first time any client asks for ``key``.

    Lets the replay skip work nobody needs. If a client already asked,
    the handler runs right away. It runs on a background thread.
    """
    with self.clients_lock:
      self._request_handlers[key] = handler
      already = key in self._requested
    if already:
      handler()

  def publish_on_request(self, key, value):
    """Send ``value`` under ``key`` to every client that asked for it, now
    and on later requests. ``key`` must be in ON_REQUEST_KEYS."""
    if key not in ON_REQUEST_KEYS:
      raise ValueError(f"{key!r} is not an on-request key")
    data = (json.dumps({"slow_only": True, key: value}) + "\n").encode('utf-8')
    with self.clients_lock:
      self._on_request_bytes[key] = data
      targets = [c for c in self.clients if key in c.wants]
    for channel in targets:
      channel.push(extra=data)

  def needs_slow_state(self):
    # True when no slow state has been published yet (e.g. before the first broadcast).
    return self._slow_bytes is None

  def broadcast(self, data):
    slow_part = {k: data[k] for k in SLOW_KEYS if k in data}
    tick = None
    slow_bytes = None

    if slow_part:
      self._slow_state.update(slow_part)
      slow_bytes = (json.dumps({"slow_only": True, **self._slow_state}) + "\n").encode('utf-8')
      self._slow_bytes = slow_bytes

    tick_part = {k: v for k, v in data.items() if k not in SLOW_KEYS}
    if tick_part:
      tick = (json.dumps(tick_part) + "\n").encode('utf-8')

    with self.clients_lock:
      clients_copy = list(self.clients)
    for channel in clients_copy:
      channel.push(tick=tick, slow=slow_bytes)
  
  def stop(self):
    self.running = False
    if self.server_socket:
      self.server_socket.close()
    with self.clients_lock:
      clients = list(self.clients)
      self.clients = []
    for channel in clients:
      channel.close()

class TelemetryStreamClient(QThread):
    
  # This class is used by any secondary process/window that wants to consume the telemetry stream data. It connects to the stream server, receives data, and emits signals for the UI or other components to react to.

  data_received = Signal(dict)
  connection_status = Signal(str)
  error_occurred = Signal(str) 
  
  def __init__(self, host='localhost', port=9999, wants=()):
    super().__init__()
    self.host = host
    self.port = port
    self.wants = [k for k in wants if k in ON_REQUEST_KEYS]
    self.socket = None
    self.connected = False
    self.running = False
      
  def run(self):
    # Main thread loop - connects to server and receives data.
    self.running = True
    
    while self.running:
      try:
        self._connect_to_server()
        self._receive_data()
      except Exception as e:
        self.error_occurred.emit(f"Connection error: {str(e)}")
        if self.socket:
          self.socket.close()
        self.connected = False
        self.connection_status.emit("Disconnected")
        
        # Wait before attempting to reconnect
        self.sleep(2)
              
  def _connect_to_server(self):
    # Establish connection to the telemetry stream server.
    if self.connected:
      return
        
    self.connection_status.emit("Connecting...")
    self.socket = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    self.socket.settimeout(5.0)  # 5 second timeout
    
    try:
      self.socket.connect((self.host, self.port))
      if self.wants:
        self.socket.sendall((json.dumps({"want": self.wants}) + "\n").encode('utf-8'))
      self.connected = True
      self.connection_status.emit("Connected")
    except socket.timeout:
      self.error_occurred.emit(f"Connection timeout - is F1 Race Replay running?")
      raise
    except ConnectionRefusedError:
      self.error_occurred.emit(f"Connection refused - is F1 Race Replay running on {self.host}:{self.port}?")
      raise
          
  def _receive_data(self):
    # Receive and parse incoming telemetry data.
    buffer = bytearray()
    slow_cache = {}
    pending_tick = None
    last_emit = 0.0
    min_interval = 1.0 / _MAX_EMIT_HZ
    # Short timeout so a coalesced tick is still flushed when the stream goes quiet
    self.socket.settimeout(0.1)

    while self.running and self.connected:
      try:
        chunk = self.socket.recv(65536)
        if not chunk:
          # Server closed connection
          self.connected = False
          break

        buffer += chunk
        if b'\n' in buffer:
          *lines, rest = bytes(buffer).split(b'\n')
          buffer = bytearray(rest)
          # Slow messages are always applied; of the per-frame messages only the
          # newest is decoded, since older ones are already stale.
          for line in lines:
            if not line.strip():
              continue
            if line.startswith(_SLOW_PREFIX):
              try:
                msg = json.loads(line)
                msg.pop("slow_only", None)
                slow_cache.update(msg)
              except json.JSONDecodeError as e:
                self.error_occurred.emit(f"JSON decode error: {str(e)}")
            else:
              pending_tick = line
      except socket.timeout:
        pass
      except Exception as e:
        if self.running:  # Only report error if we're still supposed to be running
          self.error_occurred.emit(f"Receive error: {str(e)}")
        break

      now = time.monotonic()
      if pending_tick is not None and now - last_emit >= min_interval:
        line, pending_tick = pending_tick, None
        last_emit = now
        try:
          data = json.loads(line)
          self.data_received.emit({**slow_cache, **data})
        except json.JSONDecodeError as e:
          self.error_occurred.emit(f"JSON decode error: {str(e)}")
              
  def stop(self):
    # Stop the client thread.
    self.running = False
    self.connected = False
    if self.socket:
      self.socket.close()
