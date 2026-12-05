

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
_MAX_EMIT_HZ = 30.0
_MAX_BUFFER_BYTES = 16 * 1024 * 1024  # 16 MiB cap against unbounded line buffering


class _ClientChannel:
  # Per-client sender. Holds only the latest tick and latest slow state, so a slow
  # consumer drops stale frames instead of blocking the replay (render) thread.

  def __init__(self, sock, on_close):
    self.sock = sock
    self.on_close = on_close
    self.cond = threading.Condition()
    self.tick = None
    self.slow = None
    self.closed = False
    self.sock.settimeout(5.0)
    threading.Thread(target=self._run, daemon=True).start()

  def push(self, tick=None, slow=None):
    with self.cond:
      if slow is not None:
        self.slow = slow
      if tick is not None:
        self.tick = tick
      self.cond.notify()

  def _run(self):
    try:
      while True:
        with self.cond:
          while not self.closed and self.tick is None and self.slow is None:
            self.cond.wait()
          if self.closed:
            return
          slow, tick = self.slow, self.tick
          self.slow = self.tick = None
        # Slow state is sent first so ticks always find their cached values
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
        channel = _ClientChannel(client_socket, self._remove_client)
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

  def needs_slow_state(self):
    # True when no slow state has been published yet (e.g. before the first broadcast).
    with self.clients_lock:
      return self._slow_bytes is None

  def broadcast(self, data):
    slow_part = {k: data[k] for k in SLOW_KEYS if k in data}
    tick = None
    slow_bytes = None

    tick_part = {k: v for k, v in data.items() if k not in SLOW_KEYS}
    if tick_part:
      tick = (json.dumps(tick_part) + "\n").encode('utf-8')

    with self.clients_lock:
      if slow_part:
        self._slow_state.update(slow_part)
        slow_bytes = (json.dumps({"slow_only": True, **self._slow_state}) + "\n").encode('utf-8')
        self._slow_bytes = slow_bytes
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
  
  def __init__(self, host='localhost', port=9999):
    super().__init__()
    self.host = host
    self.port = port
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
          if len(buffer) > _MAX_BUFFER_BYTES:
            buffer.clear()
            self.error_occurred.emit("Receive error: message exceeded maximum buffer size")
            self.connected = False
            break
          # Slow messages are always applied; of the per-frame messages only the
          # newest is decoded, since older ones are already stale.
          for line in lines:
            if len(line) > _MAX_BUFFER_BYTES:
              self.error_occurred.emit("Receive error: message exceeded maximum buffer size")
              continue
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
        elif len(buffer) > _MAX_BUFFER_BYTES:
          buffer.clear()
          self.error_occurred.emit("Receive error: message exceeded maximum buffer size")
          self.connected = False
          break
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
