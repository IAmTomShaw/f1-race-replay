import os

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import pytest
from PySide6.QtCore import Qt
from PySide6.QtWidgets import QApplication

from src.insights.overtake_counter_window import OvertakeCounterWindow
from src.services.stream import TelemetryStreamClient


@pytest.fixture
def window(monkeypatch):
    monkeypatch.setattr(TelemetryStreamClient, "start", lambda self: None)
    app = QApplication.instance() or QApplication([])
    window = OvertakeCounterWindow()
    yield window
    window.close()
    app.processEvents()


def _payload(time_s):
    # NOR passes VER on lap 2; LEC drops back through the pits on lap 2.
    def laps(*positions):
        return [{"lap": lap, "position": pos} for lap, pos in enumerate(positions)]

    return {
        "session_data": {"time_s": time_s},
        "driver_colors": {"VER": "#3671C6"},
        "lap_positions": {
            "VER": laps(1, 1, 2),
            "NOR": laps(3, 2, 1),
            "LEC": laps(2, 3, 3),
        },
        "lap_times": {
            code: [
                {"lap": 1, "replay_line_time_s": 90.0},
                {"lap": 2, "replay_line_time_s": 180.0, "is_pit_affected": code == "LEC"},
            ]
            for code in ("VER", "NOR", "LEC")
        },
        "status_laps": [],
    }


def _table(window):
    t = window._table
    return {
        t.item(r, 0).text(): tuple(t.item(r, c).text() for c in range(1, t.columnCount()))
        for r in range(t.rowCount())
    }


def test_counts_appear_as_the_replay_crosses_the_line(window):
    window.on_telemetry_data(_payload(100.0))
    assert _table(window)["NOR"] == ("0", "0", "0", "+1")
    assert window._pass_list.count() == 0

    window.on_telemetry_data(_payload(180.0))
    rows = _table(window)
    assert rows["NOR"] == ("1", "0", "+1", "+1")
    assert rows["VER"] == ("0", "1", "-1", "0")
    assert rows["LEC"] == ("0", "0", "0", "-1")
    assert window._pass_list.item(0).text() == "Lap  2  NOR passed VER"
    assert window._summary.text() == "1 on-track pass so far"

    # Rewinding before the line takes the pass away again.
    window.on_telemetry_data(_payload(120.0))
    assert _table(window)["NOR"] == ("0", "0", "0", "+1")


def test_selecting_a_driver_lists_only_their_passes(window):
    window.on_telemetry_data(_payload(200.0))
    lec_row = window._table.findItems("LEC", Qt.MatchExactly)[0].row()
    window._table.selectRow(lec_row)
    assert window._pass_list.count() == 0
    assert window._passes_title.text().startswith("LEC")
