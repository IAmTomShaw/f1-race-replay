"""Starts the replay server and the C++ desktop app (see cpp/README.md) together."""

import subprocess
import sys
import threading
from contextlib import contextmanager
from pathlib import Path

from src.f1_data import enable_cache
from src.web.server import ReplayServer, ReplayWebState, make_handler

PROJECT_DIR = Path(__file__).resolve().parents[2]
EXECUTABLE = PROJECT_DIR / "cpp" / "build" / "f1-replay-desktop"
HOW_TO_BUILD = """The desktop app has not been built yet. It needs CMake, SDL 3 and libcurl
(on a Mac: brew install cmake sdl3). Then run:

  cmake -S cpp -B cpp/build
  cmake --build cpp/build --parallel

"python main.py --web" shows the same replay in a browser and needs no building."""


@contextmanager
def serving(server: ReplayServer):
    """Answers requests in the background until the block ends."""
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    try:
        yield server
    finally:
        server.shutdown()
        server.server_close()
        thread.join()


def run_desktop_app(port: int = 0, executable: Path = EXECUTABLE) -> int:
    """Returns the app's exit code. Port 0 picks a free one."""
    if not executable.is_file():
        sys.exit(HOW_TO_BUILD)
    enable_cache()
    with serving(ReplayServer(("127.0.0.1", port), make_handler(ReplayWebState()))) as server:
        url = f"http://127.0.0.1:{server.server_address[1]}"
        try:
            return subprocess.run([str(executable), "--server", url], check=False).returncode
        except KeyboardInterrupt:
            return 0
