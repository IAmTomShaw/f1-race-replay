import os

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import pytest
from PySide6.QtWidgets import QApplication

from src.insights.race_control_feed_window import RaceControlFeedWindow
from src.services.stream import TelemetryStreamClient

EVENTS = [
    {"time": 100.0, "message": "YELLOW FLAG"},
    {"time": 200.0, "message": "SAFETY CAR DEPLOYED"},
    {"time": 300.0, "message": "RED FLAG"},
]


@pytest.fixture
def window(monkeypatch):
    monkeypatch.setattr(TelemetryStreamClient, "start", lambda self: None)
    app = QApplication.instance() or QApplication([])
    window = RaceControlFeedWindow()
    yield window
    window.close()
    app.processEvents()


def _send(window, time_s, events):
    window.on_telemetry_data({
        "frame_index": int(time_s * 25),
        "session_data": {"time_s": time_s},
        "has_rc_data": True,
        "race_control_events": events,
    })


def _shown(window):
    text = window._text_browser.toPlainText()
    return [e["message"] for e in EVENTS if e["message"] in text]


def test_rewind_drops_messages_from_later_in_the_race(window):
    _send(window, 310.0, EVENTS)
    assert _shown(window) == ["YELLOW FLAG", "SAFETY CAR DEPLOYED", "RED FLAG"]

    # The first ticks after a rewind still carry the list sent before it.
    _send(window, 150.0, EVENTS)
    assert _shown(window) == ["YELLOW FLAG"]
    _send(window, 151.0, EVENTS[:1])
    assert _shown(window) == ["YELLOW FLAG"]

    # Playing on brings the later message back, once.
    _send(window, 200.0, EVENTS[:2])
    _send(window, 201.0, EVENTS[:2])
    assert _shown(window) == ["YELLOW FLAG", "SAFETY CAR DEPLOYED"]
    assert window._text_browser.toPlainText().count("SAFETY CAR DEPLOYED") == 1
