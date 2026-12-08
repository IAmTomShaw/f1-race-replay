"""
Minisectors insight window.

Compares two drivers through every minisector of a lap (25 equal slices of
the track by default). The track map is coloured by whichever driver was
faster through each slice, and a strip underneath shows the gap per slice.

"Best so far" compares each driver's best time in every minisector across
the laps the replay has reached, leaving out lap 1 and pit in/out laps.
Like the Sector Times window, nothing is shown before the replay reaches it.

Minisector times are not part of the regular stream. This window asks for
the ``minisectors`` key when it connects, and the replay computes them the
first time any window asks (see src/lib/minisectors.py). The payload is
{code: {lap: [seconds or None, ...]}}, with laps as strings after JSON.
"""

import math

from PySide6.QtWidgets import QWidget, QVBoxLayout, QHBoxLayout, QLabel, QComboBox
from PySide6.QtGui import QFont, QColor, QPainter, QPen, QPainterPath
from PySide6.QtCore import Qt, QPointF, QRectF

from src.gui.pit_wall_window import PitWallWindow
from src.insights.sector_times_window import SectorTimesWindow
from src.lib.minisectors import best_minisectors

_BG = "#0f0f0f"
_HEADER_BG = "#111111"
_TEXT = "#E0E0E0"
_TEXT_DIM = "#888888"
_BORDER = "#2a2a2a"
_NO_DATA = QColor("#3a3a3a")
_LEVEL = "#9a9a9a"
_TRACK_UNDERLAY = QColor("#1f1f1f")

BEST_SO_FAR = "Best so far"


def merge_minisectors(lap_times, minisectors, is_visible=lambda entry: True):
    """
    Join the ``minisectors`` payload onto ``lap_times`` entries.

    Returns {code: {lap: entry}} for laps that pass ``is_visible`` and have
    minisector times, where each entry is a copy of the lap_times entry with
    a ``minisectors_s`` list added. Lap keys may be ints or (after JSON)
    strings.
    """
    visible = {}
    for code, entries in (lap_times or {}).items():
        by_lap = (minisectors or {}).get(code) or {}
        if not by_lap:
            continue
        for entry in entries:
            lap = entry.get("lap")
            if not isinstance(lap, (int, float)):
                continue
            lap = int(lap)
            times = by_lap.get(str(lap), by_lap.get(lap))
            if times and is_visible(entry):
                visible.setdefault(code, {})[lap] = {**entry, "minisectors_s": times}
    return visible


def _format_delta(seconds):
    if seconds is None:
        return "—"
    return f"{seconds:+.3f}"


def _colours_too_close(a, b):
    ca, cb = QColor(a), QColor(b)
    return (
        abs(ca.red() - cb.red()) + abs(ca.green() - cb.green()) + abs(ca.blue() - cb.blue())
    ) < 90


def compare_minisectors(times_a, times_b):
    """
    Per-minisector comparison of two drivers.

    Returns (winners, deltas): winners[i] is "A", "B", "=" (identical times)
    or None (no data), and deltas[i] is time_b - time_a (positive = A
    faster) or None.
    """
    count = max(len(times_a or []), len(times_b or []))
    winners, deltas = [], []
    for i in range(count):
        a = times_a[i] if times_a and i < len(times_a) else None
        b = times_b[i] if times_b and i < len(times_b) else None
        if a is None or b is None:
            winners.append(None)
            deltas.append(None)
            continue
        deltas.append(round(b - a, 3))
        winners.append("A" if a < b else "B" if b < a else "=")
    return winners, deltas


class _MinisectorMap(QWidget):
    """Track outline split into minisectors, each coloured by its winner."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setMinimumHeight(320)
        self._xs = []
        self._ys = []
        self._cum = []
        self._colours = []

    def set_geometry(self, xs, ys, rotation_deg=0.0):
        if len(xs) < 3:
            return
        cx = (min(xs) + max(xs)) / 2
        cy = (min(ys) + max(ys)) / 2
        rad = math.radians(rotation_deg or 0.0)
        cos_r, sin_r = math.cos(rad), math.sin(rad)
        self._xs, self._ys = [], []
        for x, y in zip(xs, ys):
            dx, dy = x - cx, y - cy
            self._xs.append(cx + dx * cos_r - dy * sin_r)
            self._ys.append(cy + dx * sin_r + dy * cos_r)
        cum = [0.0]
        for i in range(1, len(self._xs)):
            cum.append(cum[-1] + math.hypot(self._xs[i] - self._xs[i - 1], self._ys[i] - self._ys[i - 1]))
        total = cum[-1] or 1.0
        self._cum = [d / total for d in cum]
        self.update()

    def set_colours(self, colours):
        self._colours = list(colours)
        self.update()

    def paintEvent(self, event):  # noqa: N802
        painter = QPainter(self)
        painter.setRenderHint(QPainter.Antialiasing)
        painter.fillRect(self.rect(), QColor(_BG))
        if not self._xs:
            painter.setPen(QColor(_TEXT_DIM))
            painter.drawText(self.rect(), Qt.AlignCenter, "Waiting for track data…")
            return

        margin = 24
        min_x, max_x = min(self._xs), max(self._xs)
        min_y, max_y = min(self._ys), max(self._ys)
        scale = min(
            (self.width() - 2 * margin) / ((max_x - min_x) or 1.0),
            (self.height() - 2 * margin) / ((max_y - min_y) or 1.0),
        )
        mid_x, mid_y = (min_x + max_x) / 2, (min_y + max_y) / 2

        def to_widget(i):
            return QPointF(
                self.width() / 2 + (self._xs[i] - mid_x) * scale,
                self.height() / 2 - (self._ys[i] - mid_y) * scale,
            )

        # Underlay so gaps between segments don't show the background.
        path = QPainterPath(to_widget(0))
        for i in range(1, len(self._xs)):
            path.lineTo(to_widget(i))
        painter.setPen(QPen(_TRACK_UNDERLAY, 12, Qt.SolidLine, Qt.RoundCap, Qt.RoundJoin))
        painter.drawPath(path)

        count = len(self._colours)
        if count:
            for seg in range(count):
                lo, hi = seg / count, (seg + 1) / count
                pts = [i for i, f in enumerate(self._cum) if lo <= f <= hi]
                if len(pts) < 2:
                    continue
                seg_path = QPainterPath(to_widget(pts[0]))
                for i in pts[1:]:
                    seg_path.lineTo(to_widget(i))
                colour = self._colours[seg] or _NO_DATA
                painter.setPen(QPen(QColor(colour), 7, Qt.SolidLine, Qt.FlatCap, Qt.RoundJoin))
                painter.drawPath(seg_path)

        # Start/finish marker.
        sf = to_widget(0)
        painter.setPen(QPen(QColor("#FFFFFF"), 2))
        painter.drawEllipse(sf, 4, 4)
        painter.setPen(QColor(_TEXT_DIM))
        painter.setFont(QFont("Arial", 8))
        painter.drawText(QPointF(sf.x() + 8, sf.y() - 6), "S/F")


class _DeltaStrip(QWidget):
    """One bar per minisector: up when driver A was faster, down for B."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setMinimumHeight(110)
        self._deltas = []
        self._colour_a = QColor("#FFFFFF")
        self._colour_b = QColor("#FFFFFF")

    def set_data(self, deltas, colour_a, colour_b):
        self._deltas = list(deltas)
        self._colour_a = QColor(colour_a)
        self._colour_b = QColor(colour_b)
        self.update()

    def paintEvent(self, event):  # noqa: N802
        painter = QPainter(self)
        painter.setRenderHint(QPainter.Antialiasing)
        painter.fillRect(self.rect(), QColor(_HEADER_BG))
        count = len(self._deltas)
        if not count:
            return
        pad = 8
        w = self.width() - 2 * pad
        h = self.height() - 2 * pad - 14
        mid = pad + h / 2
        values = [abs(d) for d in self._deltas if d is not None]
        peak = max(values) if values else 0.0
        peak = max(peak, 0.05)
        slot = w / count

        painter.setPen(QPen(QColor(_BORDER), 1))
        painter.drawLine(QPointF(pad, mid), QPointF(pad + w, mid))

        painter.setFont(QFont("Arial", 7))
        for i, d in enumerate(self._deltas):
            x = pad + i * slot
            if d is not None and d != 0:
                bar_h = (abs(d) / peak) * (h / 2)
                colour = self._colour_a if d > 0 else self._colour_b
                top = mid - bar_h if d > 0 else mid
                painter.fillRect(QRectF(x + 1, top, max(slot - 2, 1), bar_h), colour)
            if count <= 30 and (i + 1) % 5 == 0:
                painter.setPen(QColor(_TEXT_DIM))
                painter.drawText(QRectF(x, pad + h, slot, 14), Qt.AlignCenter, str(i + 1))


class MinisectorsWindow(PitWallWindow):
    """Pit wall insight comparing two drivers minisector by minisector."""

    # Same reveal rule as the Sector Times window: a lap only counts once the
    # replay reaches the moment it was completed. It reads _current_time_s
    # and _leader_lap, which this class keeps up to date too.
    _entry_visible = SectorTimesWindow._entry_visible

    STREAM_WANTS = ("minisectors",)

    def __init__(self):
        self._lap_times = {}
        self._minisectors = None  # None until the replay has sent them
        self._colours = {}
        self._known_drivers = []
        self._current_time_s = None
        self._leader_lap = 0
        self._last_signature = None
        self._geometry_set = False

        super().__init__()

        self.setWindowTitle("F1 Race Replay - Minisectors")
        self.setGeometry(160, 160, 640, 720)

    # ------------------------------------------------------------------ UI

    def _combo(self, placeholder):
        combo = QComboBox()
        combo.setMinimumWidth(90)
        combo.setFont(QFont("Arial", 11))
        combo.setPlaceholderText(placeholder)
        combo.currentTextChanged.connect(self._on_selection_changed)
        return combo

    def _label(self, text):
        label = QLabel(text)
        label.setFont(QFont("Arial", 11))
        label.setStyleSheet(f"color: {_TEXT};")
        return label

    def setup_ui(self):
        central = QWidget()
        central.setStyleSheet(f"background-color: {_BG};")
        self.setCentralWidget(central)

        root = QVBoxLayout(central)
        root.setSpacing(8)
        root.setContentsMargins(12, 12, 12, 12)

        ctrl = QHBoxLayout()
        ctrl.setSpacing(8)
        self._combo_a = self._combo("Driver")
        self._combo_b = self._combo("Driver")
        self._combo_lap = self._combo("Lap")
        ctrl.addWidget(self._label("Compare"))
        ctrl.addWidget(self._combo_a)
        ctrl.addWidget(self._label("vs"))
        ctrl.addWidget(self._combo_b)
        ctrl.addSpacing(12)
        ctrl.addWidget(self._label("Lap"))
        ctrl.addWidget(self._combo_lap)
        ctrl.addStretch()
        root.addLayout(ctrl)

        self._legend = QLabel("")
        self._legend.setFont(QFont("Arial", 10))
        self._legend.setStyleSheet(f"color: {_TEXT_DIM};")
        root.addWidget(self._legend)

        self._map = _MinisectorMap()
        root.addWidget(self._map, stretch=1)

        self._strip = _DeltaStrip()
        root.addWidget(self._strip)

        self._summary = QLabel("Waiting for lap data…")
        self._summary.setFont(QFont("Consolas", 10))
        self._summary.setStyleSheet(
            f"color: {_TEXT}; background-color: {_HEADER_BG};"
            f"border: 1px solid {_BORDER}; padding: 6px;"
        )
        root.addWidget(self._summary)

    # ----------------------------------------------------------- telemetry

    def on_telemetry_data(self, data):
        sd = data.get("session_data", {})
        if sd:
            time_s = sd.get("time_s")
            if isinstance(time_s, (int, float)):
                self._current_time_s = float(time_s)
            leader_lap = sd.get("lap")
            if isinstance(leader_lap, (int, float)):
                self._leader_lap = int(leader_lap)

        if data.get("driver_colors"):
            self._colours = data["driver_colors"]

        if not self._geometry_set and data.get("track_geometry"):
            geo = data["track_geometry"]
            self._map.set_geometry(geo.get("x", []), geo.get("y", []), geo.get("rotation_deg", 0.0))
            self._geometry_set = True

        if data.get("lap_times"):
            self._lap_times = data["lap_times"]
        if isinstance(data.get("minisectors"), dict):
            self._minisectors = data["minisectors"]
        if not self._lap_times:
            return

        self._refresh_drivers()
        visible = self._visible_minisector_laps()
        signature = (self._minisectors is None,) + tuple(
            sorted((code, lap) for code, laps in visible.items() for lap in laps)
        )
        if signature != self._last_signature:
            self._last_signature = signature
            self._refresh_laps(visible)
            self._redraw(visible)

    # ------------------------------------------------------------- helpers

    def _visible_minisector_laps(self):
        """{code: {lap: entry}} for revealed laps that have minisector data.
        Each entry is a copy of the lap_times entry with ``minisectors_s``."""
        return merge_minisectors(self._lap_times, self._minisectors, self._entry_visible)

    def _refresh_drivers(self):
        incoming = sorted(self._lap_times.keys())
        if incoming == self._known_drivers:
            return
        for combo, default_idx in ((self._combo_a, 0), (self._combo_b, 1)):
            current = combo.currentText()
            combo.blockSignals(True)
            combo.clear()
            combo.addItems(incoming)
            if current in incoming:
                combo.setCurrentText(current)
            elif len(incoming) > default_idx:
                combo.setCurrentIndex(default_idx)
            combo.blockSignals(False)
        self._known_drivers = incoming

    def _refresh_laps(self, visible):
        a, b = self._combo_a.currentText(), self._combo_b.currentText()
        shared = sorted(set(visible.get(a, {})) & set(visible.get(b, {})))
        options = [BEST_SO_FAR] + [str(lap) for lap in shared]
        current = self._combo_lap.currentText() or BEST_SO_FAR
        self._combo_lap.blockSignals(True)
        self._combo_lap.clear()
        self._combo_lap.addItems(options)
        self._combo_lap.setCurrentText(current if current in options else BEST_SO_FAR)
        self._combo_lap.blockSignals(False)

    def _on_selection_changed(self, _text):
        visible = self._visible_minisector_laps()
        if self.sender() is not self._combo_lap:
            self._refresh_laps(visible)
        self._redraw(visible)

    @staticmethod
    def _best_for(laps):
        excluded = [
            lap for lap, entry in laps.items()
            if lap <= 1 or entry.get("is_pit_entry") or entry.get("is_out_lap")
        ]
        return best_minisectors(
            {lap: entry["minisectors_s"] for lap, entry in laps.items()},
            exclude_laps=excluded,
        )

    def _times_for(self, code, visible, lap_choice):
        laps = visible.get(code, {})
        if lap_choice == BEST_SO_FAR:
            return self._best_for(laps)
        try:
            entry = laps.get(int(lap_choice))
        except (TypeError, ValueError):
            return []
        return entry["minisectors_s"] if entry else []

    # ------------------------------------------------------------ rendering

    def _redraw(self, visible):
        a, b = self._combo_a.currentText(), self._combo_b.currentText()
        lap_choice = self._combo_lap.currentText() or BEST_SO_FAR
        if not a or not b:
            return
        if self._minisectors is None:
            self._summary.setText("Computing minisectors… (a few seconds for a full race)")
            return
        if not self._minisectors:
            self._summary.setText("Minisector times aren't available for this session.")
            return

        colour_a = self._colours.get(a, "#FFFFFF")
        colour_b = self._colours.get(b, "#FFFFFF")
        if _colours_too_close(colour_a, colour_b):
            # Team-mates share a colour: draw driver B in white instead.
            colour_b = "#FFFFFF" if not _colours_too_close(colour_a, "#FFFFFF") else "#888888"

        self._legend.setText(
            f"<span style='color:{colour_a};'>■</span> {a} faster   "
            f"<span style='color:{colour_b};'>■</span> {b} faster   "
            f"<span style='color:{_LEVEL};'>■</span> level   "
            f"<span style='color:{_NO_DATA.name()};'>■</span> no data"
        )

        times_a = self._times_for(a, visible, lap_choice)
        times_b = self._times_for(b, visible, lap_choice)
        winners, deltas = compare_minisectors(times_a, times_b)
        self._map.set_colours([
            colour_a if w == "A" else colour_b if w == "B" else _LEVEL if w == "=" else None
            for w in winners
        ])
        self._strip.set_data(deltas, colour_a, colour_b)

        if a == b:
            self._summary.setText("Pick two different drivers to compare.")
            return
        compared = [d for d in deltas if d is not None]
        if not compared:
            what = "best minisectors" if lap_choice == BEST_SO_FAR else f"lap {lap_choice}"
            self._summary.setText(f"No minisector data for both drivers on {what} yet.")
            return
        wins_a = sum(1 for w in winners if w == "A")
        wins_b = sum(1 for w in winners if w == "B")
        total = round(sum(compared), 3)
        if total == 0:
            overall = "level overall"
        else:
            overall = f"{a if total > 0 else b} ahead by {abs(total):.3f}s overall"
        label = "Best so far" if lap_choice == BEST_SO_FAR else f"Lap {lap_choice}"
        gap_note = "" if len(compared) == len(deltas) else f"  ({len(compared)}/{len(deltas)} compared)"
        self._summary.setText(
            f"{label}:  {a} faster in {wins_a}  ·  {b} faster in {wins_b}  ·  {overall}{gap_note}"
        )
