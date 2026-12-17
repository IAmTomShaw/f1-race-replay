"""
Overtake Counter insight window.

Counts on-track passes as the replay runs: how many each driver made and
suffered, and who passed whom on which lap. Positions are compared at the
timing line at the end of each lap (the replay's ``lap_positions``), so a pass
appears once both drivers have crossed the line. Places changed through the
pits, a retirement or a lap under a safety car, VSC or red flag are not
counted; see ``src/lib/overtakes.py``.
"""

import sys

from PySide6.QtCore import Qt
from PySide6.QtGui import QBrush, QColor, QFont
from PySide6.QtWidgets import (
    QAbstractItemView, QApplication, QHeaderView, QLabel, QListWidget,
    QTableWidget, QTableWidgetItem, QVBoxLayout, QWidget,
)

from src.gui.pit_wall_window import PitWallWindow
from src.insights.lap_chart_base import _display_safe_colour
from src.lib.overtakes import count_passes, tally, visible_positions

# Palette (consistent with the other insight windows)
_BG = "#0f0f0f"
_ROW_BG = "#1a1a1a"
_ROW_ALT = "#141414"
_HEADER_BG = "#111111"
_TEXT = "#E0E0E0"
_TEXT_DIM = "#888888"
_BORDER = "#2a2a2a"
_GAIN = "#27C93F"
_LOSS = "#E74C3C"

_COLUMNS = ("Driver", "Passes", "Passed by", "Net", "Start")
_HELP = (
    "Counted at the timing line at the end of each lap. Not counted: places changed "
    "through the pits, a retirement, or under a safety car, VSC or red flag. Two swaps "
    "between the same drivers within one lap cancel out. Start: places gained from the "
    "grid to the end of lap 1."
)


class _NumberItem(QTableWidgetItem):
    """A table cell that sorts by its number; a missing value sorts lowest."""

    def __init__(self, value, text):
        super().__init__(text)
        self.value = value
        self.setTextAlignment(Qt.AlignCenter)

    def __lt__(self, other):
        def key(item):
            value = getattr(item, "value", None)
            return float("-inf") if value is None else value
        return key(self) < key(other)


def _signed(value):
    if value is None:
        return "—"
    return f"{value:+d}" if value else "0"


class OvertakeCounterWindow(PitWallWindow):
    """Pit wall insight counting on-track passes per driver."""

    def __init__(self):
        self._lap_positions = {}
        self._lap_times = {}
        self._status_laps = []
        self._driver_colors = {}
        self._now_s = None
        self._passes = []
        self._signature = None
        super().__init__()
        self.setWindowTitle("F1 Race Replay - Overtake Counter")
        self.setGeometry(160, 160, 560, 680)

    # ------------------------------------------------------------------ UI

    def setup_ui(self):
        central = QWidget()
        central.setStyleSheet(f"background-color: {_BG};")
        self.setCentralWidget(central)
        root = QVBoxLayout(central)
        root.setSpacing(8)
        root.setContentsMargins(12, 12, 12, 12)

        self._summary = QLabel("Waiting for lap positions…")
        self._summary.setFont(QFont("Arial", 12, QFont.Bold))
        self._summary.setStyleSheet(f"color: {_TEXT};")
        root.addWidget(self._summary)

        help_label = QLabel(_HELP)
        help_label.setWordWrap(True)
        help_label.setFont(QFont("Arial", 9))
        help_label.setStyleSheet(f"color: {_TEXT_DIM};")
        root.addWidget(help_label)

        self._table = QTableWidget(0, len(_COLUMNS))
        self._table.setHorizontalHeaderLabels(_COLUMNS)
        self._table.verticalHeader().setVisible(False)
        self._table.setEditTriggers(QAbstractItemView.NoEditTriggers)
        self._table.setSelectionBehavior(QAbstractItemView.SelectRows)
        self._table.setSelectionMode(QAbstractItemView.SingleSelection)
        self._table.setShowGrid(False)
        self._table.setAlternatingRowColors(True)
        self._table.setFont(QFont("Consolas", 10))
        self._table.setSortingEnabled(True)
        self._table.horizontalHeader().setSectionResizeMode(QHeaderView.Stretch)
        self._table.sortItems(1, Qt.DescendingOrder)
        self._table.itemSelectionChanged.connect(self._show_passes)
        self._table.setStyleSheet(f"""
            QTableWidget {{
                background-color: {_ROW_BG};
                alternate-background-color: {_ROW_ALT};
                color: {_TEXT};
                border: 1px solid {_BORDER};
            }}
            QHeaderView::section {{
                background-color: {_HEADER_BG};
                color: {_TEXT_DIM};
                border: none;
                border-bottom: 1px solid {_BORDER};
                padding: 4px;
                font-weight: bold;
            }}
        """)
        root.addWidget(self._table, stretch=3)

        self._passes_title = QLabel("Passes, latest first")
        self._passes_title.setFont(QFont("Arial", 10, QFont.Bold))
        self._passes_title.setStyleSheet(f"color: {_TEXT_DIM};")
        root.addWidget(self._passes_title)

        self._pass_list = QListWidget()
        self._pass_list.setFont(QFont("Consolas", 10))
        self._pass_list.setStyleSheet(
            f"background-color: {_ROW_BG}; color: {_TEXT}; border: 1px solid {_BORDER};"
        )
        root.addWidget(self._pass_list, stretch=2)

    # ----------------------------------------------------------- telemetry

    def on_telemetry_data(self, data):
        session = data.get("session_data") or {}
        if isinstance(session.get("time_s"), (int, float)):
            self._now_s = float(session["time_s"])
        if "lap_positions" in data:
            self._lap_positions = data["lap_positions"] or {}
        if "lap_times" in data:
            self._lap_times = data["lap_times"] or {}
        if "status_laps" in data:
            self._status_laps = data["status_laps"] or []
        if data.get("driver_colors"):
            # Lightened where needed so dark team colours stay readable on the table.
            self._driver_colors = {
                code: _display_safe_colour(colour, _ROW_BG, 4.5)
                for code, colour in data["driver_colors"].items()
            }
        if not self._lap_positions:
            return

        positions = visible_positions(self._lap_positions, self._lap_times, self._now_s)
        passes = count_passes(positions, self._lap_times, self._status_laps)
        rows = tally(positions, passes)
        # Broadcasts arrive many times a second: only redraw when the count changes.
        signature = (tuple(passes), tuple(sorted((code, row["start"]) for code, row in rows.items())))
        if signature != self._signature:
            self._signature = signature
            self._passes = passes
            self._rebuild(rows)

    # ------------------------------------------------------------ rendering

    def _selected_driver(self):
        items = self._table.selectedItems()
        return items[0].text() if items else None

    def _rebuild(self, rows):
        selected = self._selected_driver()
        count = len(self._passes)
        self._summary.setText(f"{count} on-track pass{'' if count == 1 else 'es'} so far")
        table = self._table
        table.setSortingEnabled(False)
        table.setRowCount(len(rows))
        for row, (code, counts) in enumerate(sorted(rows.items())):
            driver = QTableWidgetItem(code)
            driver.setForeground(QBrush(QColor(self._driver_colors.get(code, _TEXT))))
            table.setItem(row, 0, driver)
            net = counts["made"] - counts["lost"]
            cells = (
                (counts["made"], str(counts["made"])),
                (counts["lost"], str(counts["lost"])),
                (net, _signed(net)),
                (counts["start"], _signed(counts["start"])),
            )
            for col, (value, text) in enumerate(cells, start=1):
                item = _NumberItem(value, text)
                if col >= 3 and value:
                    item.setForeground(QBrush(QColor(_GAIN if value > 0 else _LOSS)))
                table.setItem(row, col, item)
        table.setSortingEnabled(True)
        if selected:
            match = table.findItems(selected, Qt.MatchExactly)
            if match:
                table.selectRow(match[0].row())
        self._show_passes()

    def _show_passes(self):
        driver = self._selected_driver()
        passes = [p for p in self._passes if driver is None or driver in p[1:]]
        self._passes_title.setText(
            f"{driver}: passes, latest first" if driver else "Passes, latest first"
        )
        self._pass_list.clear()
        self._pass_list.addItems(
            f"Lap {lap:>2}  {passer} passed {passed}" for lap, passer, passed in reversed(passes)
        )


def main():
    app = QApplication(sys.argv)
    app.setApplicationName("Overtake Counter")
    window = OvertakeCounterWindow()
    window.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
