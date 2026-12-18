"""Race position statistics based only on the points currently on the chart."""

from PySide6.QtCore import Qt, Signal
from PySide6.QtGui import QColor, QShortcut
from PySide6.QtWidgets import (
    QAbstractItemView, QFrame, QHeaderView, QLabel, QTableWidget,
    QHBoxLayout, QTableWidgetItem, QTabBar, QVBoxLayout, QWidget,
)


def position_stats(entries, stops):
    first = entries[0]
    grid = int(first["position"]) if first["lap"] == 0 and not first.get("estimated_grid") else None
    laps = [int(e["position"]) for e in entries if e["lap"] > 0]
    current = laps[-1] if laps else None
    net = grid - current if grid is not None and laps else None
    start = grid - laps[0] if grid is not None and len(entries) > 1 and entries[1]["lap"] == 1 else None
    return grid, current, net, start, min(laps, default=None), max(laps, default=None), stops


def signed(value):
    if value is None:
        return "-"
    return f"{value:+d}" if value else "0"


def position_analysis(entries, pits):
    """Use completed crossings only. Pit windows measure changes, not causes."""
    positions = {e["lap"]: e["position"] for e in entries if not e.get("estimated_grid")}
    laps = [lap for lap in positions if lap > 0]
    if not laps:
        return (None,) * 6, {}
    changes = [(positions[lap - 1] - positions[lap], lap)
               for lap in laps if lap - 1 in positions]
    details = {}
    gain = loss = None
    if changes:
        gain, gain_lap = max(changes, key=lambda pair: pair[0])
        loss, loss_lap = min(changes, key=lambda pair: pair[0])
        gain, loss = max(0, gain), min(0, loss)
        if gain:
            details[3] = f"Lap {gain_lap}"
        if loss:
            details[4] = f"Lap {loss_lap}"

    def window(first, last):
        return (f"L{first} P{positions[first]} to L{last} P{positions[last]}: "
                f"{signed(positions[first] - positions[last])}")

    stints = {}
    for entry in entries:
        if entry.get("stint") and entry["lap"] > 0:
            stints.setdefault(entry["stint"], []).append(entry["lap"])
    stint_delta = None
    if stints:
        rows = []
        for stint, group in stints.items():
            first, last = group[0], group[-1]
            if first != last:
                rows.append(f"Stint {stint}: {window(first, last)}")
                if last == laps[-1]:
                    stint_delta = positions[first] - positions[last]
            else:
                rows.append(f"Stint {stint}: L{first} only")
        details[5] = "\n".join(rows)

    visits = [lap for lap in sorted(pits)
              if lap in positions and lap - 1 in positions and lap + 1 in positions]
    pit_delta = None
    if visits:
        last = visits[-1]
        pit_delta = positions[last - 1] - positions[last + 1]
        details[6] = "\n".join(f"Pit L{lap}: {window(lap - 1, lap + 1)}" for lap in visits)
    led = sum(positions[lap] == 1 for lap in laps)
    average = sum(positions[lap] for lap in laps) / len(laps)
    return (led, average, gain, loss, stint_delta, pit_delta), details


class _Cell(QTableWidgetItem):
    def __lt__(self, other):
        a = self.data(Qt.ItemDataRole.UserRole)
        b = other.data(Qt.ItemDataRole.UserRole)
        if a == b:
            return False
        if a is None or b is None:
            ascending = self.tableWidget().horizontalHeader().sortIndicatorOrder() == Qt.SortOrder.AscendingOrder
            return b is None if ascending else a is None
        return a < b


class PositionSummary(QWidget):
    dismissed = Signal()
    view_changed = Signal()
    columns = ("Driver", "Grid", "Now", "Net", "Lap 1 +/-", "Best", "Worst", "Pit visits")
    analysis_columns = ("Driver", "Laps led", "Avg pos", "Max gain", "Max loss", "Stint +/-", "Last pit +/-")

    def __init__(self, canvas):
        super().__init__(canvas)
        self.hide()
        self.setObjectName("shade")
        self.setAttribute(Qt.WidgetAttribute.WA_StyledBackground)
        self.setStyleSheet("""
            #shade { background: rgba(0, 0, 0, 155); }
            #panel { background: #242424; border: 1px solid #505050; border-radius: 8px; }
            QLabel { color: #eee; font-size: 16px; font-weight: bold; }
            QTabBar::tab { background: #333; color: #ccc; padding: 5px 12px; }
            QTabBar::tab:selected { background: #555; color: white; }
            QTableWidget { background: #242424; alternate-background-color: #2b2b2b;
                           color: #eee; border: none; font-size: 13px; }
            QHeaderView::section { background: #373737; color: #ddd; border: none;
                                   font-size: 12px; padding: 4px 0; }
            QScrollBar:vertical { background: #242424; border: none; width: 12px; margin: 0; }
            QScrollBar::handle:vertical { background: #626262; border: none; border-radius: 4px;
                                          margin: 2px; min-height: 24px; }
            QScrollBar::handle:vertical:hover { background: #808080; }
            QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
            QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }
        """)
        layout = QVBoxLayout(self)
        self.panel = QFrame(self)
        self.panel.setObjectName("panel")
        self.panel.setMaximumWidth(780)
        layout.addWidget(self.panel)
        layout.setAlignment(self.panel, Qt.AlignmentFlag.AlignCenter)
        body = QVBoxLayout(self.panel)
        body.setContentsMargins(14, 12, 14, 12)
        body.setSpacing(10)
        header = QHBoxLayout()
        header.addWidget(QLabel("Race summary"))
        header.addStretch()
        self.tabs = QTabBar()
        self.tabs.setDrawBase(False)
        self.tabs.addTab("Overview")
        self.tabs.addTab("Analysis")
        header.addWidget(self.tabs)
        body.addLayout(header)
        table = self.table = QTableWidget(0, len(self.columns))
        body.addWidget(table)
        table.setHorizontalHeaderLabels(self.columns)
        table.verticalHeader().hide()
        table.verticalHeader().setDefaultSectionSize(25)
        table.horizontalHeader().setSectionResizeMode(QHeaderView.ResizeMode.Stretch)
        table.setShowGrid(False)
        table.setAlternatingRowColors(True)
        table.setEditTriggers(QAbstractItemView.EditTrigger.NoEditTriggers)
        table.setSelectionMode(QAbstractItemView.SelectionMode.NoSelection)
        table.setSortingEnabled(True)
        table.sortItems(2)
        self._sort = [(2, Qt.SortOrder.AscendingOrder), (1, Qt.SortOrder.DescendingOrder)]
        self.tabs.currentChanged.connect(self._change_view)
        QShortcut("Esc", self, self.dismissed.emit, context=Qt.ShortcutContext.WidgetWithChildrenShortcut)

    def _change_view(self, index):
        table = self.table
        header = table.horizontalHeader()
        self._sort[1 - index] = (header.sortIndicatorSection(), header.sortIndicatorOrder())
        columns = self.analysis_columns if index else self.columns
        table.setRowCount(0)
        table.setColumnCount(len(columns))
        table.setHorizontalHeaderLabels(columns)
        if index:
            for col, tip in enumerate((
                "Driver", "Completed laps in P1", "Mean of recorded lap-end positions",
                "Largest gain on one lap, including lap 1", "Largest loss on one lap, including lap 1",
                "First to latest completed lap of the latest recorded stint",
                "Lap before pit entry to out-lap, latest complete window",
            )):
                table.horizontalHeaderItem(col).setToolTip(tip)
        else:
            for col in range(len(columns)):
                table.horizontalHeaderItem(col).setToolTip("")
        table.sortItems(*self._sort[index])
        self.view_changed.emit()

    def mousePressEvent(self, event):
        if not self.panel.geometry().contains(event.position().toPoint()):
            self.dismissed.emit()
        event.accept()

    def wheelEvent(self, event):
        event.accept()

    def refresh(self, stats, colors, retired, dns=(), positions=None, pits=None):
        table = self.table
        analysis = self.tabs.currentIndex() == 1
        scroll = table.verticalScrollBar().value()
        table.setSortingEnabled(False)
        table.setRowCount(len(stats))
        for row, (code, values) in enumerate(sorted(stats.items())):
            details = {}
            if analysis:
                values, details = position_analysis(positions[code], pits.get(code, ()))
            for col, value in enumerate((code, *values)):
                color = "#eeeeee"
                if col == 0:
                    label = code
                    color = colors.get(code, color)
                elif analysis and col == 2:
                    label = f"{value:.2f}" if value is not None else "-"
                elif not analysis and col in (2, 3) and (code in retired or code in dns):
                    status = "DNS" if code in dns else "RET"
                    label, value, color = (status if col == 2 else "-"), None, "#aaa"
                elif col in (3, 4) or (analysis and col > 4):
                    label = signed(value)
                    if value:
                        color = "#77d6a1" if value > 0 else "#ff9089"
                else:
                    label = str(value) if value is not None else "-"
                cell = table.item(row, col)
                if cell is None:
                    cell = _Cell()
                    cell.setTextAlignment(Qt.AlignmentFlag.AlignCenter)
                    table.setItem(row, col, cell)
                cell.setData(Qt.ItemDataRole.UserRole, value)
                cell.setText(label)
                cell.setToolTip(details.get(col, ""))
                cell.setForeground(QColor(color))
        table.setSortingEnabled(True)
        table.verticalScrollBar().setValue(scroll)
        self._fit_panel()

    def resizeEvent(self, event):
        self._fit_panel()

    def _fit_panel(self):
        self.panel.setFixedSize(min(780, max(1, self.width() - 28)),
                                min(max(1, self.height() - 28), 92 + max(1, self.table.rowCount()) * 25))
