"""
Race Position Chart insight.

Plots each driver's classification position at the end of each lap,
creating a traditional lap chart / race position chart.
"""

import sys
import time

import matplotlib
matplotlib.use("QtAgg")
import matplotlib.lines as mlines
from matplotlib.figure import Figure
from matplotlib.offsetbox import VPacker
import matplotlib.ticker as ticker
from matplotlib.backend_bases import MouseEvent
from matplotlib.transforms import Bbox
from matplotlib.backends.backend_qtagg import FigureCanvasQTAgg as FigureCanvas

from PySide6.QtCore import QEvent, QTimer, Qt
from PySide6.QtGui import QCursor, QFont, QFontMetrics
from PySide6.QtWidgets import (
    QApplication,
    QCheckBox,
    QComboBox,
    QHBoxLayout,
    QLabel,
    QPushButton,
    QVBoxLayout,
    QWidget,
)

from src.insights.lap_chart_base import LapChartWindow, _display_safe_colour, _rgb01_to_hex
from src.insights.position_summary import PositionSummary, position_stats, signed
from src.lib.time import format_time
from src.lib.tyres import get_tyre_compound_int

_BG = "#282828"
_GRID = "#3A3A3A"
_TEXT = "#E0E0E0"
_TEXT_DIM = "#888888"
_DEFAULT_COLOUR = "#666666"

_SC_COLOUR = "#FFD700"
_VSC_COLOUR = "#FF8C00"
_RED_FLAG_COLOUR = "#FF2020"

_TYRE_MARKERS = {
    get_tyre_compound_int("SOFT"): "o",
    get_tyre_compound_int("MEDIUM"): "s",
    get_tyre_compound_int("HARD"): "^",
    get_tyre_compound_int("INTERMEDIATE"): "D",
    get_tyre_compound_int("WET"): "*",
}
_TYRE_COLOURS = {
    get_tyre_compound_int("SOFT"): "#FF3333",
    get_tyre_compound_int("MEDIUM"): "#FFD700",
    get_tyre_compound_int("HARD"): "#FFFFFF",
    get_tyre_compound_int("INTERMEDIATE"): "#43B02A",
    get_tyre_compound_int("WET"): "#0072CE",
}
_DEFAULT_MARKER = "o"
_PIT_ROW = 0.98
_POSITION_PADDING = 1.25


def _coerce_colour_to_hex(colour):
    if isinstance(colour, str):
        return colour
    if isinstance(colour, (tuple, list)) and len(colour) >= 3:
        rgb = []
        for channel in colour[:3]:
            if isinstance(channel, (int, float)):
                if channel <= 1.0:
                    rgb.append(max(0.0, min(1.0, float(channel))))
                else:
                    rgb.append(max(0.0, min(255.0, float(channel))) / 255.0)
            else:
                return _DEFAULT_COLOUR
        return _rgb01_to_hex(tuple(rgb))
    return _DEFAULT_COLOUR


def _format_position_tick(value, _pos=None):
    iv = int(round(value))
    if abs(value - iv) > 0.05 or iv < 1:
        return ""
    return f"P{iv}"


def _entry_is_pit_entry(entry):
    return bool(entry and entry.get("is_pit_entry"))


def _status_label(status_code):
    if status_code == "4":
        return "SC period"
    if status_code in {"6", "7"}:
        return "VSC period"
    if status_code == "5":
        return "Red Flag period"
    return None


class _OverlayBlitManager:
    """Manage a tiny animated overlay layer for hover crosshair and tooltip."""

    def __init__(self, canvas):
        self.canvas = canvas
        self.enabled = bool(getattr(canvas, "supports_blit", False))
        self._artists = []
        self._background = None
        canvas.mpl_connect("draw_event", self._on_draw)

    def set_artists(self, artists):
        self._artists = [artist for artist in artists if artist is not None]
        if self.enabled:
            for artist in self._artists:
                artist.set_animated(True)

    def reset(self):
        self._background = None

    def _on_draw(self, _event):
        self.capture()

    def capture(self):
        if not self.enabled:
            return
        try:
            self._background = self.canvas.copy_from_bbox(self.canvas.figure.bbox)
            self._draw_artists()
            # Qt is already painting this frame. Only mouse updates need a blit.
        except Exception:
            self._background = None

    def _draw_artists(self):
        fig = self.canvas.figure
        for artist in self._artists:
            if artist is not None and artist.get_visible():
                fig.draw_artist(artist)

    def update(self):
        if not self.enabled or self._background is None:
            return False
        try:
            self.canvas.restore_region(self._background)
            self._draw_artists()
            self.canvas.blit(self.canvas.figure.bbox)
            return True
        except Exception:
            self._background = None
            return False


class RacePositionChartWindow(LapChartWindow):
    def __init__(self):
        self._artist_layout = None
        self._axes_cache = None
        self._lap_positions = {}
        self._lap_times = {}
        self._status_laps = []
        self._driver_colors = {}
        self._known_drivers = []
        self._total_laps = 0
        self._current_time_s = None
        self._needs_full_redraw = True
        self._focused_drivers = set()
        self._has_ever_drawn = False

        self._annot = None
        self._crosshair_v = None
        self._crosshair_h = None
        self._overlay_blit = None
        self._legend_artist = None
        self._hud = None
        self._hud_visible = True
        self._hud_layout = None
        self._stats = {}
        self._summary_positions = {}
        self._retired = set()
        self._dns = set()
        self._terminal_times = {}
        self._legend_visible = True
        self._legend_map = {}
        self._legend_line_by_code = {}
        self._legend_text_by_code = {}
        self._legend_line_style_by_code = {}
        self._legend_text_style_by_code = {}
        self._legend_bbox = None
        self._legend_hitboxes = []
        self._legend_geometry = None
        self._plot_line_by_code = {}
        self._plot_line_style_by_code = {}
        self._hover_legend_code = None

        self._pan_press_px = None
        self._pan_origin_xlim = None
        self._pan_origin_ylim = None
        self._pan_active = False

        self._home_xlim = None
        self._home_ylim = None
        self._user_xlim = None
        self._user_ylim = None
        self._undo_stack = []
        self._redo_stack = []

        self._last_crosshair_state = None
        self._hover_point_key = None
        self._last_rendered_visibility_signature = ()
        self._last_render_monotonic = 0.0
        self._latest_stream_version = 0
        self._last_rendered_stream_version = 0
        self._chart_dirty = False
        self._render_in_flight = False
        self._pending_live_redraw = False
        self._zoom_snapshot_pending = True
        self._last_zoom_ts = 0.0
        self._last_interaction_ts = 0.0
        self._last_pan_draw_ts = 0.0
        self._resize_active = False
        self._hover_cache_dirty = False
        self._use_native_pinch_zoom = False

        self._cached_timing_entry_by_code_lap_all = {}
        self._cached_timing_entry_by_code_lap = {}
        self._cached_pit_entry_laps = {}
        self._cached_status_by_lap = {}
        self._cached_hover_candidates = []
        self._cached_hover_screen_points = []

        super().__init__()

        self._deferred_redraw_timer = QTimer(self)
        self._deferred_redraw_timer.setSingleShot(True)
        self._deferred_redraw_timer.timeout.connect(self._flush_deferred_redraw)
        self._render_timer = QTimer(self)
        self._render_timer.setSingleShot(True)
        self._render_timer.timeout.connect(self._flush_live_render)
        self._resize_refresh_timer = QTimer(self)
        self._resize_refresh_timer.setSingleShot(True)
        self._resize_refresh_timer.timeout.connect(self._refresh_after_resize)
        self._view_refresh_timer = QTimer(self)
        self._view_refresh_timer.setSingleShot(True)
        self._view_refresh_timer.timeout.connect(self._refresh_after_view_change)

        self._overlay_blit = _OverlayBlitManager(self._canvas)

        self.setWindowTitle("F1 Race Replay - Race Position Chart")
        self.setGeometry(120, 120, 1000, 600)

    def resizeEvent(self, event):
        super().resizeEvent(event)
        self._reposition_overlays()
        if getattr(self, "_has_ever_drawn", False):
            self._resize_active = True
            self._view_refresh_timer.stop()
            self._resize_refresh_timer.start(140)

    def _reserve_status_width(self):
        if not hasattr(self, "_lap_status"):
            return
        sample_total_laps = max(self._total_laps, 99)
        metrics = QFontMetrics(self._lap_status.font())
        lap_sample = f"Lap {sample_total_laps}/{sample_total_laps}"
        self._lap_status.setFixedWidth(metrics.horizontalAdvance(lap_sample) + 8)
        self._status_sep.setFixedWidth(metrics.horizontalAdvance(" · ") + 2)
        self._time_status.setFixedWidth(metrics.horizontalAdvance("00:00:00") + 8)

    def setup_ui(self):
        central = QWidget()
        self.setCentralWidget(central)
        root = QVBoxLayout(central)
        root.setSpacing(6)
        root.setContentsMargins(10, 10, 10, 10)

        ctrl = QHBoxLayout()
        ctrl.setSpacing(8)

        driver_label = QLabel("Driver:")
        driver_label.setFont(QFont("Arial", 11))
        self._driver_combo = QComboBox()
        self._driver_combo.setMinimumWidth(140)
        self._driver_combo.setFont(QFont("Arial", 11))
        self._driver_combo.addItem("All Drivers")
        self._driver_combo.currentTextChanged.connect(self._on_driver_changed)
        ctrl.addWidget(driver_label)
        ctrl.addWidget(self._driver_combo)

        ctrl.addSpacing(20)

        self._show_pits_cb = QCheckBox("Show Pit Laps")
        self._show_pits_cb.setFont(QFont("Arial", 11))
        self._show_pits_cb.setChecked(True)
        self._show_pits_cb.stateChanged.connect(self._trigger_redraw)
        ctrl.addWidget(self._show_pits_cb)

        ctrl.addSpacing(18)

        self._undo_btn = QPushButton("Undo")
        self._undo_btn.setFont(QFont("Arial", 10))
        self._undo_btn.clicked.connect(self._undo_view)
        ctrl.addWidget(self._undo_btn)

        self._redo_btn = QPushButton("Redo")
        self._redo_btn.setFont(QFont("Arial", 10))
        self._redo_btn.clicked.connect(self._redo_view)
        ctrl.addWidget(self._redo_btn)

        self._reset_btn = QPushButton("Reset")
        self._reset_btn.setFont(QFont("Arial", 10))
        self._reset_btn.clicked.connect(self._reset_view)
        ctrl.addWidget(self._reset_btn)

        ctrl.addSpacing(16)
        self._summary_btn = QPushButton("Summary")
        self._summary_btn.setFont(self._reset_btn.font())
        self._summary_btn.setCheckable(True)
        self._summary_btn.toggled.connect(self._toggle_summary)
        ctrl.addWidget(self._summary_btn)

        ctrl.addStretch()

        self._help_btn = QPushButton("?")
        self._help_btn.setFixedSize(26, 26)
        self._help_btn.setStyleSheet(
            """
            QPushButton {
                background-color: #333333; color: white;
                border-radius: 13px; font-weight: bold;
            }
            QPushButton:hover { background-color: #555555; }
            """
        )
        self._help_btn.clicked.connect(self._toggle_help)
        help_group = QHBoxLayout()
        help_group.setSpacing(2)
        help_group.addWidget(self._help_btn)
        status_font = QFont("Consolas", 10)
        help_hint = QLabel("H")
        help_hint.setFont(status_font)
        help_hint.setStyleSheet(f"color: {_TEXT_DIM};")
        help_group.addWidget(help_hint)
        ctrl.addLayout(help_group)

        self._lap_status = QLabel("")
        self._lap_status.setFont(status_font)
        self._lap_status.setStyleSheet(f"color: {_TEXT_DIM};")
        self._lap_status.setAlignment(Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter)
        ctrl.addWidget(self._lap_status)

        self._status_sep = QLabel(" · ")
        self._status_sep.setFont(status_font)
        self._status_sep.setStyleSheet(f"color: {_TEXT_DIM};")
        self._status_sep.setAlignment(Qt.AlignmentFlag.AlignCenter)
        ctrl.addWidget(self._status_sep)

        self._time_status = QLabel("")
        self._time_status.setFont(status_font)
        self._time_status.setStyleSheet(f"color: {_TEXT_DIM};")
        self._time_status.setAlignment(Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter)
        ctrl.addWidget(self._time_status)

        self._reserve_status_width()
        self._update_history_buttons()

        root.addLayout(ctrl)

        self._fig = Figure(figsize=(6, 4), facecolor=_BG, edgecolor=_BG)
        self._ax = self._fig.subplots()
        self._fig.subplots_adjust(left=0.10, right=0.97, top=0.95, bottom=0.13)
        self._fig.patch.set_linewidth(0)
        self._setup_axes(self._ax)

        self._canvas = FigureCanvas(self._fig)
        self._canvas.setStyleSheet("border: none; outline: none;")
        self._canvas.setFocusPolicy(Qt.FocusPolicy.StrongFocus)
        self._canvas.setSizePolicy(
            self._canvas.sizePolicy().horizontalPolicy(),
            self._canvas.sizePolicy().verticalPolicy(),
        )
        root.addWidget(self._canvas, stretch=1)

        self._canvas.mpl_connect("motion_notify_event", self._on_mouse_move)
        self._canvas.mpl_connect("pick_event", self._on_pick)
        self._canvas.mpl_connect("button_press_event", self._on_button_press)
        self._canvas.mpl_connect("button_release_event", self._on_button_release)

        app = QApplication.instance()
        platform_name = (app.platformName().lower() if app is not None else "")
        self._use_native_pinch_zoom = platform_name in {"cocoa", "wayland"}
        if not self._use_native_pinch_zoom:
            self._canvas.grabGesture(Qt.GestureType.PinchGesture)
        self._canvas.installEventFilter(self)

        self._create_overlays()
        self._summary = PositionSummary(self._canvas)
        self._summary.view_changed.connect(self._refresh_summary)
        self._summary.dismissed.connect(self._summary_btn.click)

    def _create_overlays(self):
        self._help_overlay = QLabel(self._canvas)
        self._help_overlay.setStyleSheet(
            """
            QLabel {
                background-color: #1E1E1E;
                color: #E0E0E0;
                border: 1px solid #555555;
                border-radius: 8px;
                padding: 20px;
            }
            h3 { margin-top: 0; color: #FFFFFF; font-size: 14px; margin-bottom: 8px; }
            h4 { margin-top: 12px; margin-bottom: 4px; color: #AAAAAA; font-size: 12px; text-transform: uppercase; }
            ul { margin-top: 0; margin-bottom: 0; padding-left: 20px; }
            li { margin-bottom: 4px; line-height: 1.4; }
            """
        )
        self._help_overlay.setFont(QFont("Arial", 11))
        self._help_overlay.setText(
            "<h3>Race Position Chart</h3>"
            "<h4>Key Features</h4>"
            "<ul>"
            "<li><b>Lap Chart:</b> Positions appear when that driver completes the lap</li>"
            "<li><b>Tyre Markers:</b> Point shape and fill colour show the compound on that lap</li>"
            "<li><b>Status Overlays:</b> SC, VSC, and Red Flag periods are shaded for race context</li>"
            "<li><b>Pit visits:</b> Crosses include pit-lane passages without a tyre change</li>"
            "<li><b>Retirements:</b> A hollow circle marks the last recorded position</li>"
            "<li><b>Focus Control:</b> Use the dropdown or click legend entries to isolate drivers</li>"
            "</ul>"
            "<h4>Controls</h4>"
            "<ul>"
            "<li><b>Scroll / Pinch:</b> Zoom in and out</li>"
            "<li><b>Left-Click & Drag:</b> Pan around the chart</li>"
            "<li><b>Undo / Redo / Reset:</b> Navigate or restore the default view</li>"
            "<li><b>Arrow Keys:</b> Pan the current view</li>"
            "<li><b>H:</b> Toggle this help overlay</li>"
            "<li><b>I:</b> Toggle the legend</li>"
            "<li><b>Shift+I:</b> Toggle the comparison HUD</li>"
            "<li><b>Summary:</b> Sort by column. Esc closes the table.</li>"
            "<li><b>Hover:</b> Inspect lap-by-lap position changes</li>"
            "</ul>"
        )
        self._help_overlay.adjustSize()
        self._help_overlay.hide()

    def _setup_axes(self, ax):
        ax.set_facecolor(_BG)
        ax.set_xlabel("Lap", color=_TEXT, fontsize=10, labelpad=2)
        ax.set_ylabel("Position", color=_TEXT, fontsize=10)
        ax.tick_params(colors=_TEXT, labelsize=9)
        ax.grid(True, color=_GRID, alpha=0.5, linewidth=0.5)
        ax.yaxis.set_major_formatter(ticker.FuncFormatter(_format_position_tick))
        for spine in ax.spines.values():
            spine.set_edgecolor("#555555")

    def _timing_entry_completion_visibility_time_s(self, entry):
        if not entry or entry.get("is_terminal_lap"):
            return None
        for key in ("replay_line_time_s", "replay_end_time_s"):
            value = entry.get(key)
            if isinstance(value, (int, float)):
                return float(value)
        if entry.get("time_source") == "frame_backfill" or entry.get("source") == "derived":
            for key in ("line_time_s", "end_time_s"):
                value = entry.get(key)
                if isinstance(value, (int, float)):
                    return float(value)
        return None



    def _is_position_entry_visible(self, code, pos_entry):
        lap = pos_entry.get("lap")
        if not isinstance(lap, (int, float)):
            return False
        lap_int = int(lap)
        if lap_int <= 0:
            return True
        finish_at_s = pos_entry.get("finish_visible_at_s")
        if isinstance(finish_at_s, (int, float)) and isinstance(self._current_time_s, (int, float)):
            return self._current_time_s >= finish_at_s
        timing_entry = self._cached_timing_entry_by_code_lap_all.get((code, lap_int))
        if timing_entry and timing_entry.get("fastf1_generated"):
            return False
        timing_visible_at_s = self._timing_entry_completion_visibility_time_s(timing_entry)
        if timing_visible_at_s is not None and isinstance(self._current_time_s, (int, float)):
            return self._current_time_s >= timing_visible_at_s
        visible_at_s = pos_entry.get("visible_at_s")
        if isinstance(visible_at_s, (int, float)) and isinstance(self._current_time_s, (int, float)):
            return self._current_time_s >= float(visible_at_s)
        # The leader starting another lap is not evidence this driver finished.
        return False

    def _visible_entry_signature(self):
        if not self._lap_positions:
            return ()
        visible = []
        for code, entries in self._lap_positions.items():
            for entry in entries:
                if self._is_position_entry_visible(code, entry):
                    visible.append((code, int(entry.get("lap", -1)), int(entry.get("position", -1))))
        return tuple(sorted(visible))

    def _reposition_overlays(self):
        if hasattr(self, "_help_overlay") and self._help_overlay:
            hx = (self._canvas.width() - self._help_overlay.width()) // 2
            hy = (self._canvas.height() - self._help_overlay.height()) // 2
            self._help_overlay.move(max(0, hx), max(0, hy))

    def _refresh_after_resize(self):
        if not hasattr(self, "_canvas") or not getattr(self, "_has_ever_drawn", False):
            return
        self._resize_active = False
        self._overlay_reset()
        self._mark_chart_dirty()
        self._request_live_render(immediate=True)

    def _refresh_after_view_change(self):
        if self._resize_active or not getattr(self, "_has_ever_drawn", False):
            return
        self._hover_cache_dirty = False
        self._rebuild_hover_screen_cache()
        self._refresh_hover_from_cursor()

    def _invalidate_hover_screen_cache(self, refresh_delay_ms=80):
        self._place_hud()
        self._hover_cache_dirty = True
        self._view_refresh_timer.start(refresh_delay_ms)

    def _overlay_reset(self):
        if self._overlay_blit is not None:
            self._overlay_blit.reset()

    def _overlay_update(self):
        if self._render_in_flight:
            return
        if self._overlay_blit is not None and self._overlay_blit.update():
            return
        self._canvas.draw_idle()

    def _mark_chart_dirty(self):
        self._chart_dirty = True

    def _mark_interaction_activity(self):
        self._last_interaction_ts = time.monotonic()

    def _is_interaction_hot(self):
        now = time.monotonic()
        latest = max(self._last_interaction_ts, self._last_zoom_ts)
        return (
            self._pan_press_px is not None
            or self._pan_active
            or (latest > 0.0 and (now - latest) < 0.18)
        )

    def _target_render_interval_ms(self):
        if self._hover_legend_code is not None:
            return 280
        if self._is_interaction_hot():
            return 100
        return 50

    def _request_live_render(self, immediate=False):
        self._mark_chart_dirty()
        if self._resize_active or self.isMinimized():
            return
        if immediate:
            if self._render_timer.isActive():
                self._render_timer.stop()
            self._flush_live_render()
            return
        interval_ms = self._target_render_interval_ms()
        elapsed_ms = (time.monotonic() - self._last_render_monotonic) * 1000.0 if self._last_render_monotonic else None
        if elapsed_ms is None or elapsed_ms >= interval_ms:
            delay_ms = 0
        else:
            delay_ms = max(0, int(interval_ms - elapsed_ms))
        if self._render_timer.isActive():
            return
        self._render_timer.start(delay_ms)

    def _schedule_deferred_redraw(self):
        self._deferred_redraw_timer.start(110 if self._hover_legend_code is not None else 140)

    def _flush_deferred_redraw(self):
        if self._chart_dirty:
            self._request_live_render(immediate=False)

    def _flush_live_render(self):
        if not self._chart_dirty or self._resize_active or self._render_in_flight or self.isMinimized():
            return
        if self._is_interaction_hot():
            self._schedule_deferred_redraw()
            return
        self._redraw_now()
        if self._chart_dirty or self._last_rendered_stream_version != self._latest_stream_version:
            self._request_live_render(immediate=False)

    def _capture_view_snapshot(self):
        if not hasattr(self, "_ax"):
            return None
        return {
            "xlim": tuple(self._ax.get_xlim()),
            "ylim": tuple(self._ax.get_ylim()),
        }

    def _set_user_view(self, xlim, ylim):
        self._user_xlim = tuple(xlim)
        self._user_ylim = tuple(ylim)

    def _restore_view_snapshot(self, snapshot):
        if not snapshot:
            return
        self._ax.set_xlim(snapshot["xlim"])
        self._ax.set_ylim(snapshot["ylim"])
        self._set_user_view(snapshot["xlim"], snapshot["ylim"])
        self._overlay_reset()
        self._invalidate_hover_screen_cache(refresh_delay_ms=30)
        self._update_history_buttons()
        self._canvas.draw_idle()

    def _on_driver_changed(self, text):
        if text == "Multiple Drivers":
            return
        if text == "All Drivers":
            self._focused_drivers.clear()
        else:
            self._focused_drivers = {text}
        self._needs_full_redraw = True
        self._redraw_now()

    def _trigger_redraw(self):
        self._needs_full_redraw = True
        self._redraw_now()

    def _redraw_now(self):
        stream_version = self._latest_stream_version
        self._render_in_flight = True
        try:
            self._redraw()
            self._chart_dirty = False
            self._last_rendered_stream_version = stream_version
        finally:
            self._last_render_monotonic = time.monotonic()
            self._render_in_flight = False

    def _reset_view(self):
        self._pan_press_px = None
        self._pan_active = False
        self._last_pan_draw_ts = 0.0
        self._user_xlim = None
        self._user_ylim = None
        self._canvas.unsetCursor()
        self._redraw_now()

    def _refresh_summary(self):
        colors = {code: _display_safe_colour(color, "#2b2b2b", 4.5)
                  for code, color in self._driver_colors.items()}
        self._summary.refresh(self._stats, colors, self._retired, self._dns,
                              self._summary_positions, self._cached_pit_entry_laps)

    def _toggle_summary(self, visible):
        if visible:
            self._help_overlay.hide()
            self._hide_hover()
            self._set_legend_hover_code(None)
            self._summary.setGeometry(self._canvas.rect())
            self._refresh_summary()
            self._summary.show()
            self._summary.raise_()
            self._summary.table.setFocus()
        else:
            self._summary.hide()
            self._canvas.setFocus()

    def _toggle_help(self):
        self._summary_btn.setChecked(False)
        if self._help_overlay.isHidden():
            self._reposition_overlays()
            self._help_overlay.show()
            self._help_overlay.raise_()
        else:
            self._help_overlay.hide()

    def _refresh_driver_list(self, drivers):
        incoming = sorted(drivers.keys())
        if incoming == self._known_drivers:
            return
        self._focused_drivers.intersection_update(incoming)
        self._driver_combo.blockSignals(True)
        self._driver_combo.clear()
        self._driver_combo.addItems(["All Drivers", "Multiple Drivers", *incoming])
        self._driver_combo.model().item(1).setEnabled(False)
        self._driver_combo.blockSignals(False)
        self._sync_driver_combo()
        self._known_drivers = incoming

    def _sync_driver_combo(self):
        text = "Multiple Drivers" if len(self._focused_drivers) > 1 else next(
            iter(self._focused_drivers), "All Drivers"
        )
        self._driver_combo.blockSignals(True)
        self._driver_combo.setCurrentText(text)
        self._driver_combo.blockSignals(False)

    def on_telemetry_data(self, data):
        frame = data.get("frame")
        if not frame:
            return
        drivers = frame.get("drivers", {})
        if not drivers:
            return

        metadata_changed = False
        colors = data.get("driver_colors", {})
        if colors:
            new_colors = {
                code: _display_safe_colour(_coerce_colour_to_hex(raw_colour))
                for code, raw_colour in colors.items()
            }

            metadata_changed = new_colors != self._driver_colors
            self._driver_colors = new_colors

        sd = data.get("session_data", {})
        if sd:
            tl = sd.get("total_laps", 0)
            if tl and int(tl) != self._total_laps:
                if self._total_laps:
                    self._user_xlim = self._user_ylim = None
                    self._undo_stack.clear()
                    self._redo_stack.clear()
                    self._update_history_buttons()
                metadata_changed = True
                self._total_laps = int(tl)
                self._reserve_status_width()
            time_s = sd.get("time_s")
            self._current_time_s = float(time_s) if isinstance(time_s, (int, float)) else None
            self._lap_status.setText(f"Lap {sd.get('lap', '?')}/{self._total_laps or '?'}")
            self._time_status.setText(sd.get("time", ""))

        if "lap_positions" in data:
            server_lap_positions = data.get("lap_positions")
            if server_lap_positions is not self._lap_positions:
                metadata_changed |= self._lap_positions != server_lap_positions
                self._lap_positions = server_lap_positions or {}
                self._dns = {code for code, entries in self._lap_positions.items()
                             if entries and entries[0].get("dns")}
                self._terminal_times = {
                    code: entries[-1]["retired_at_s"]
                    for code, entries in self._lap_positions.items()
                    if entries and "retired_at_s" in entries[-1]
                }
                if not self._has_ever_drawn:
                    self._needs_full_redraw = True

        if "lap_times" in data:
            server_lap_times = data.get("lap_times")
            if server_lap_times is not self._lap_times:
                metadata_changed |= self._lap_times != server_lap_times
                self._lap_times = server_lap_times or {}
                self._cached_timing_entry_by_code_lap_all = {
                    (code, int(entry["lap"])): entry
                    for code, entries in self._lap_times.items()
                    for entry in entries
                    if entry.get("lap") is not None
                }

        if "status_laps" in data:
            metadata_changed |= self._status_laps != data["status_laps"]
            self._status_laps = data.get("status_laps") or []

        self._refresh_driver_list(self._lap_positions or drivers)

        self._latest_stream_version += 1
        visible_signature = self._visible_entry_signature()
        visible_entries_changed = (
            visible_signature != self._last_rendered_visibility_signature
        )
        if metadata_changed or self._needs_full_redraw or visible_entries_changed or self._visible_retirements() != self._retired:
            force_redraw = self._needs_full_redraw
            self._needs_full_redraw = False
            if not self._has_ever_drawn:
                self._pending_live_redraw = False
                self._redraw_now()
            elif force_redraw and not self._resize_active:
                self._pending_live_redraw = False
                self._request_live_render(immediate=True)
            else:
                self._pending_live_redraw = True
                self._request_live_render(immediate=False)

    def changeEvent(self, event):
        super().changeEvent(event)
        if (event.type() == QEvent.Type.WindowStateChange and not self.isMinimized()
                and getattr(self, "_chart_dirty", False)):
            self._request_live_render()

    def _visible_retirements(self):
        return {code for code, t in self._terminal_times.items()
                if self._current_time_s is not None and t <= self._current_time_s}

    def _clamp_view_limits(self, new_x_lo, new_x_hi, new_y_lo, new_y_hi):
        if self._home_xlim:
            hx_lo, hx_hi = self._home_xlim
            span = new_x_hi - new_x_lo
            if span >= (hx_hi - hx_lo):
                new_x_lo, new_x_hi = hx_lo, hx_hi
            else:
                if new_x_lo < hx_lo:
                    new_x_lo, new_x_hi = hx_lo, hx_lo + span
                if new_x_hi > hx_hi:
                    new_x_lo, new_x_hi = hx_hi - span, hx_hi
        if self._home_ylim:
            # Normalize the inverted position axis into an increasing semantic
            # space, apply the parent's clamp logic there, then convert back.
            hy_lo = -float(self._home_ylim[0])
            hy_hi = -float(self._home_ylim[1])
            new_sy_lo = -float(new_y_lo)
            new_sy_hi = -float(new_y_hi)
            home_yspan = hy_hi - hy_lo
            span = new_sy_hi - new_sy_lo
            if span >= home_yspan:
                new_sy_lo, new_sy_hi = hy_lo, hy_hi
            else:
                if new_sy_lo < hy_lo:
                    new_sy_lo, new_sy_hi = hy_lo, hy_lo + span
                if new_sy_hi > hy_hi:
                    new_sy_lo, new_sy_hi = hy_hi - span, hy_hi
            new_y_lo = -new_sy_lo
            new_y_hi = -new_sy_hi
        return new_x_lo, new_x_hi, new_y_lo, new_y_hi

    def _apply_zoom(self, scale_factor, cx, cy):
        ax = self._ax
        x_lo, x_hi = ax.get_xlim()
        y_lo, y_hi = ax.get_ylim()
        new_x_lo = cx - (cx - x_lo) * scale_factor
        new_x_hi = cx + (x_hi - cx) * scale_factor

        # Apply the same zoom model as the parent window, but in a normalized
        # increasing y-space so the inverted position axis doesn't jitter.
        sy_lo = -float(y_lo)
        sy_hi = -float(y_hi)
        scy = -float(cy)
        new_sy_lo = scy - (scy - sy_lo) * scale_factor
        new_sy_hi = scy + (sy_hi - scy) * scale_factor
        new_y_lo = -new_sy_lo
        new_y_hi = -new_sy_hi

        if (new_x_hi - new_x_lo) < 3:
            return
        if abs(new_sy_hi - new_sy_lo) < 2:
            return

        new_x_lo, new_x_hi, new_y_lo, new_y_hi = self._clamp_view_limits(
            new_x_lo, new_x_hi, new_y_lo, new_y_hi
        )

        if (new_x_lo, new_x_hi, new_y_lo, new_y_hi) == (x_lo, x_hi, y_lo, y_hi):
            return
        if self._zoom_snapshot_pending:
            self._push_undo_state()
            self._zoom_snapshot_pending = False
        ax.set_xlim(new_x_lo, new_x_hi)
        ax.set_ylim(new_y_lo, new_y_hi)
        self._set_user_view((new_x_lo, new_x_hi), (new_y_lo, new_y_hi))
        self._overlay_reset()
        self._invalidate_hover_screen_cache()
        self._canvas.draw_idle()

    def _begin_zoom_gesture(self):
        now = time.monotonic()
        if now - self._last_zoom_ts > 0.35:
            self._zoom_snapshot_pending = True
        self._last_zoom_ts = now

    def _scale_factor_from_wheel_event(self, event):
        if event is None:
            return None
        use_pixel_delta = not event.pixelDelta().isNull()
        app = QApplication.instance()
        if app is not None and app.platformName() == "xcb":
            use_pixel_delta = False
        delta = event.pixelDelta() if use_pixel_delta else event.angleDelta()
        dx = float(delta.x())
        dy = float(delta.y())
        dominant = dy if abs(dy) >= abs(dx) else dx
        if abs(dominant) < 1e-6:
            return None
        steps = abs(dominant if use_pixel_delta else (dominant / 120.0))
        base_zoom = 0.985 if use_pixel_delta else 0.965
        raw = (base_zoom ** steps) if dominant > 0 else ((1.0 / base_zoom) ** steps)
        return self._smooth_zoom_factor(raw, deadband=0.004, clamp=0.16)

    def _px_to_data_delta(self, dx_px, dy_px):
        inv = self._ax.transData.inverted()
        origin = inv.transform((0, 0))
        moved = inv.transform((dx_px, dy_px))
        return moved[0] - origin[0], moved[1] - origin[1]

    def _pan_view_by_fraction(self, frac_x=0.0, frac_y=0.0):
        if not hasattr(self, "_ax"):
            return
        x_lo, x_hi = self._ax.get_xlim()
        y_lo, y_hi = self._ax.get_ylim()
        x_span = x_hi - x_lo
        y_span = y_hi - y_lo
        new_x_lo = x_lo + x_span * frac_x
        new_x_hi = x_hi + x_span * frac_x
        new_y_lo = y_lo + y_span * frac_y
        new_y_hi = y_hi + y_span * frac_y
        new_x_lo, new_x_hi, new_y_lo, new_y_hi = self._clamp_view_limits(
            new_x_lo, new_x_hi, new_y_lo, new_y_hi
        )
        if (new_x_lo, new_x_hi, new_y_lo, new_y_hi) == (x_lo, x_hi, y_lo, y_hi):
            return
        self._push_undo_state()
        self._ax.set_xlim(new_x_lo, new_x_hi)
        self._ax.set_ylim(new_y_lo, new_y_hi)
        self._set_user_view((new_x_lo, new_x_hi), (new_y_lo, new_y_hi))
        self._mark_interaction_activity()
        self._overlay_reset()
        self._invalidate_hover_screen_cache()
        self._canvas.draw_idle()

    def _show_hover_info(self, info):
        if self._annot is None:
            return
        code = info["code"]
        lap = info["lap"]
        pos = info["position"]
        prev_pos = info.get("prev_position")
        timing_entry = self._cached_timing_entry_by_code_lap.get((code, int(lap)))

        change_line = "Starting grid" if lap == 0 else "No change"
        if info.get("estimated_grid"):
            change_line = "First observed position"
        elif lap and prev_pos is None:
            change_line = "Previous position unavailable"
        if prev_pos is not None:
            delta = prev_pos - pos
            if delta > 0:
                change_line = f"Gained {delta} place{'s' if delta != 1 else ''}"
            elif delta < 0:
                delta = -delta
                change_line = f"Lost {delta} place{'s' if delta != 1 else ''}"

        extra = []
        if lap == 1 and prev_pos is not None:
            change_line = f"Lap 1 vs grid: {signed(prev_pos - pos)}"
        if lap > 1:
            grid, _, _, start, *_ = self._stats[code]
            if grid is not None:
                extra.append(f"From grid: {signed(grid - pos)}")
                if start is not None:
                    extra.append(f"Lap 1 gain: {signed(start)}")
        if code in self._dns:
            extra.append("Did not start")
        elif info.get("retired"):
            extra.append("Last position before retirement")
        if timing_entry:
            lap_time_s = timing_entry.get("time_s", -1)
            if isinstance(lap_time_s, (int, float)) and lap_time_s > 0:
                extra.append(f"Lap time: {format_time(float(lap_time_s))}")
        status_label = self._cached_status_by_lap.get(int(lap))
        if status_label:
            extra.append(status_label)
        if pos == 1 and lap > 0:
            extra.append("Race leader")

        title = f"{code}  Lap {lap}" if lap else code
        text = f"{title}\nPosition: P{pos}\n{change_line}"
        if extra:
            text += "\n" + "\n".join(extra)

        new_state = (code, lap)
        if new_state == self._last_crosshair_state and self._annot.get_visible():
            return
        self._last_crosshair_state = new_state
        self._hover_point_key = new_state

        self._annot.xy = (lap, pos)
        self._annot.set_text(text)
        self._annot.get_bbox_patch().set_edgecolor(self._driver_colors.get(code, _DEFAULT_COLOUR))
        self._annot.set_visible(True)

        # Matplotlib annotation offsets use points, but Qt/Retina bounds use pixels.
        renderer = self._canvas.get_renderer()
        scale = renderer.points_to_pixels(1)
        bounds = self._ax.bbox
        x, y = self._ax.transData.transform((lap, pos))
        self._annot.xyann = (0, 0)
        box = self._annot.get_window_extent(renderer)
        pad = 8 * scale
        left = x + 2 * pad if x + box.width + 3 * pad <= bounds.x1 else x - box.width - 2 * pad
        bottom = y + pad if y + box.height + 2 * pad <= bounds.y1 else y - box.height - pad
        left = max(bounds.x0 + pad, min(left, bounds.x1 - box.width - pad))
        bottom = max(bounds.y0 + pad, min(bottom, bounds.y1 - box.height - pad))
        if self._legend_bbox is not None and Bbox.from_bounds(
            left, bottom, box.width, box.height
        ).padded(pad).overlaps(self._legend_bbox):
            left = max(bounds.x0 + pad, min(x - box.width - 2 * pad,
                                            self._legend_bbox.x0 - box.width - pad))
        self._annot.xyann = ((left - box.x0) / scale, (bottom - box.y0) / scale)

        if self._crosshair_v:
            self._crosshair_v.set_xdata([lap])
            self._crosshair_v.set_visible(True)
        if self._crosshair_h:
            self._crosshair_h.set_ydata([pos])
            self._crosshair_h.set_visible(True)
        self._overlay_update()

    def _find_hover_info_by_key(self, hover_key):
        if not hover_key:
            return None
        hover_candidates = getattr(self, "_cached_hover_candidates", None) or []
        code, lap = hover_key
        for info in hover_candidates:
            if info.get("code") == code and info.get("lap") == lap:
                return info
        return None

    def _restore_hover_point(self, hover_key):
        info = self._find_hover_info_by_key(hover_key)
        if info is None:
            return False
        self._show_hover_info(info)
        return True

    def _set_legend_hover_code(self, code):
        if code == self._hover_legend_code:
            return
        if self._hover_legend_code is not None:
            self._apply_legend_hover_style(self._hover_legend_code, active=False)
        entering_hover = code is not None and self._hover_legend_code is None
        leaving_hover = code is None and self._hover_legend_code is not None
        self._hover_legend_code = code
        if entering_hover:
            if self._render_timer.isActive():
                self._render_timer.stop()
            if self._deferred_redraw_timer.isActive():
                self._deferred_redraw_timer.stop()
        if code is not None:
            self._apply_legend_hover_style(code, active=True)
        self._canvas.draw_idle()
        if (entering_hover or leaving_hover) and (
            self._chart_dirty
            or self._pending_live_redraw
            or self._last_rendered_stream_version != self._latest_stream_version
        ):
            self._request_live_render(immediate=False)

    def _hide_hover(self):
        changed = False
        if self._annot and self._annot.get_visible():
            self._annot.set_visible(False)
            changed = True
        if self._crosshair_v and self._crosshair_v.get_visible():
            self._crosshair_v.set_visible(False)
            changed = True
        if self._crosshair_h and self._crosshair_h.get_visible():
            self._crosshair_h.set_visible(False)
            changed = True
        self._last_crosshair_state = None
        self._hover_point_key = None
        if changed:
            self._overlay_update()

    def _rebuild_hover_screen_cache(self):
        hover_candidates = getattr(self, "_cached_hover_candidates", None)
        if not hover_candidates or not hasattr(self, "_ax"):
            self._cached_hover_screen_points = []
            self._hover_cache_dirty = False
            return
        coords = [(info["lap"], info["position"]) for info in hover_candidates]
        pixels = self._ax.transData.transform(coords)
        self._cached_hover_screen_points = [
            (float(x), float(y), info) for (x, y), info in zip(pixels, hover_candidates)
        ]
        self._hover_cache_dirty = False

    def _refresh_hover_from_cursor(self):
        if (
            not hasattr(self, "_canvas")
            or self._summary.isVisible()
            or not getattr(self, "_has_ever_drawn", False)
            or self._hover_cache_dirty
            or self._resize_active
        ):
            return
        local_pos = self._canvas.mapFromGlobal(QCursor.pos())
        if not self._canvas.rect().contains(local_pos):
            return
        ratio = self._canvas.devicePixelRatio()
        px_x = float(local_pos.x()) * ratio
        px_y = (self._canvas.height() - float(local_pos.y())) * ratio
        event = MouseEvent("motion_notify_event", self._canvas, px_x, px_y)
        self._on_mouse_move(event)

    def _on_mouse_move(self, event):
        if self._summary.isVisible():
            return
        legend_code = self._hovered_legend_code(event)
        if legend_code is not None:
            self._set_legend_hover_code(legend_code)
            self._hide_hover()
            return
        self._set_legend_hover_code(None)

        if event.xdata is None or event.ydata is None:
            self._hide_hover()
            return

        if self._is_over_legend(event):
            self._hide_hover()
            return

        if self._pan_press_px is not None:
            dx_px = event.x - self._pan_press_px[0]
            dy_px = event.y - self._pan_press_px[1]
            if not self._pan_active:
                if abs(dx_px) > 5 or abs(dy_px) > 5:
                    self._pan_active = True
                    self._canvas.setCursor(Qt.CursorShape.ClosedHandCursor)
                    self._hide_hover()
                    self._last_pan_draw_ts = 0.0
                else:
                    return
            if self._pan_active:
                now = time.monotonic()
                if now - self._last_pan_draw_ts < (1.0 / 90.0):
                    return
                self._mark_interaction_activity()
                ddx, ddy = self._px_to_data_delta(dx_px, dy_px)
                ox_lo, ox_hi = self._pan_origin_xlim
                oy_lo, oy_hi = self._pan_origin_ylim
                new_x_lo = ox_lo - ddx
                new_x_hi = ox_hi - ddx
                new_y_lo = oy_lo - ddy
                new_y_hi = oy_hi - ddy
                new_x_lo, new_x_hi, new_y_lo, new_y_hi = self._clamp_view_limits(
                    new_x_lo, new_x_hi, new_y_lo, new_y_hi
                )
                if not self._last_pan_draw_ts:
                    if (new_x_lo, new_x_hi, new_y_lo, new_y_hi) == (ox_lo, ox_hi, oy_lo, oy_hi):
                        return
                    self._push_undo_state()
                self._ax.set_xlim(new_x_lo, new_x_hi)
                self._ax.set_ylim(new_y_lo, new_y_hi)
                self._set_user_view((new_x_lo, new_x_hi), (new_y_lo, new_y_hi))
                self._invalidate_hover_screen_cache()
                self._last_pan_draw_ts = now
                self._canvas.draw_idle()
                return

        if not event.inaxes or self._annot is None:
            self._hide_hover()
            return

        if self._hover_cache_dirty:
            self._rebuild_hover_screen_cache()
        if not self._cached_hover_screen_points:
            self._hide_hover()
            return

        best_dist = float("inf")
        best_info = None
        for px, py, info in self._cached_hover_screen_points:
            dist = (px - event.x) ** 2 + (py - event.y) ** 2
            if dist < best_dist:
                best_dist = dist
                best_info = info

        hover_radius_px = 16.0
        if best_info and best_dist <= (hover_radius_px ** 2):
            self._show_hover_info(best_info)
        else:
            if self._annot.get_visible():
                self._hide_hover()

    def _on_button_press(self, event):
        if event.xdata is None or event.ydata is None:
            return
        if event.button == 1:
            self._canvas.setFocus()
            if event.dblclick:
                self._push_undo_state()
                self._reset_view()
            else:
                self._mark_interaction_activity()
                self._pan_press_px = (event.x, event.y)
                self._pan_origin_xlim = self._ax.get_xlim()
                self._pan_origin_ylim = self._ax.get_ylim()
                self._pan_active = False

    def _on_button_release(self, event):
        if event.button == 1:
            self._pan_press_px = None
            self._pan_active = False
            self._last_pan_draw_ts = 0.0
            self._canvas.unsetCursor()
            if self._hover_cache_dirty:
                self._view_refresh_timer.start(30)

    def _on_pick(self, event):
        if getattr(event.mouseevent, "button", None) != 1:
            return
        if self._pan_active:
            return
        artist = event.artist
        if artist in getattr(self, "_legend_map", {}):
            code = self._legend_map[artist]
            self._hover_legend_code = code
            self._focused_drivers.symmetric_difference_update({code})
            self._sync_driver_combo()
            self._needs_full_redraw = True
            self._redraw_now()
            QTimer.singleShot(0, self._refresh_hover_from_cursor)

    def on_connection_status_changed(self, status):
        if status != "Connected":
            self._lap_status.setText(status)
            self._time_status.setText("")

    def _handle_ui_key_event(self, event):
        key = event.key()
        if self._summary.isVisible():
            if key == Qt.Key.Key_Escape:
                self._summary_btn.setChecked(False)
            return True
        if key == Qt.Key.Key_H:
            self._toggle_help()
            event.accept()
            return True
        if key == Qt.Key.Key_I:
            if event.modifiers() & Qt.KeyboardModifier.ShiftModifier:
                self._hud_visible = not self._hud_visible
            else:
                self._legend_visible = not self._legend_visible
            self._needs_full_redraw = True
            self._redraw_now()
            event.accept()
            return True
        if self._canvas.hasFocus():
            pan_step_x = 0.12
            pan_step_y = 0.10
            if key == Qt.Key.Key_Left:
                self._pan_view_by_fraction(frac_x=-pan_step_x)
                event.accept()
                return True
            if key == Qt.Key.Key_Right:
                self._pan_view_by_fraction(frac_x=pan_step_x)
                event.accept()
                return True
            if key == Qt.Key.Key_Up:
                self._pan_view_by_fraction(frac_y=pan_step_y)
                event.accept()
                return True
            if key == Qt.Key.Key_Down:
                self._pan_view_by_fraction(frac_y=-pan_step_y)
                event.accept()
                return True
        return False

    def eventFilter(self, obj, event):
        if obj is self._canvas and hasattr(self, "_summary"):
            if event.type() == QEvent.Type.Resize:
                self._summary.setGeometry(self._canvas.rect())
            if self._summary.isVisible() and event.type() in (
                QEvent.Type.Wheel, QEvent.Type.NativeGesture, QEvent.Type.Gesture
            ):
                return True
        if event.type() == QEvent.Type.KeyPress:
            # Matplotlib's default `l` shortcut switches the y-axis to log
            # scale, which is invalid for ordinal race positions.
            if obj is self._canvas and event.key() == Qt.Key.Key_L:
                event.accept()
                return True
            if self._handle_ui_key_event(event):
                return True
        if event.type() == QEvent.Type.Wheel and obj is self._canvas:
            cx, cy = self._widget_pos_to_data(event.position())
            if cx is None or cy is None:
                return False
            self._begin_zoom_gesture()
            scale_factor = self._scale_factor_from_wheel_event(event)
            self._apply_zoom_from_input(scale_factor, cx, cy)
            return True
        if self._use_native_pinch_zoom and event.type() == QEvent.Type.NativeGesture and obj is self._canvas:
            gesture_type = event.gestureType()
            if gesture_type == Qt.NativeGestureType.BeginNativeGesture:
                self._begin_zoom_gesture()
                return True
            if gesture_type == Qt.NativeGestureType.EndNativeGesture:
                return True
            if gesture_type == Qt.NativeGestureType.ZoomNativeGesture:
                cx, cy = self._widget_pos_to_data(event.position())
                if cx is None or cy is None:
                    return False
                if self._last_zoom_ts == 0.0:
                    self._begin_zoom_gesture()
                scale_delta = 1.0 + float(event.value())
                if scale_delta <= 0.0:
                    return True
                zoom_factor = self._smooth_zoom_factor(1.0 / scale_delta, deadband=0.0035, clamp=0.10)
                self._apply_zoom_from_input(zoom_factor, cx, cy)
                return True
        if (not self._use_native_pinch_zoom) and event.type() == QEvent.Type.Gesture:
            pinch = event.gesture(Qt.GestureType.PinchGesture)
            if pinch:
                state = pinch.state()
                if state == Qt.GestureState.GestureStarted:
                    self._begin_zoom_gesture()
                if state == Qt.GestureState.GestureFinished:
                    return True
                current_scale = float(pinch.scaleFactor())
                last_scale = float(pinch.lastScaleFactor() or 1.0)
                if last_scale <= 0.0:
                    last_scale = 1.0
                incremental_scale = current_scale / last_scale if current_scale > 0.0 else 1.0
                zoom_factor = self._smooth_zoom_factor(1.0 / incremental_scale, deadband=0.0035, clamp=0.10)
                if zoom_factor is not None:
                    cx, cy = self._widget_pos_to_data(pinch.centerPoint())
                    self._apply_zoom_from_input(zoom_factor, cx, cy)
                return True
        return super().eventFilter(obj, event)

    def keyPressEvent(self, event):
        if self._handle_ui_key_event(event):
            return
        super().keyPressEvent(event)

    def _place_hud(self):
        if self._hud is None:
            return
        ax = self._ax
        renderer = self._canvas.get_renderer()
        width, height = self._hud.get_window_extent(renderer).size
        pad = renderer.points_to_pixels(5)
        bounds = ax.bbox
        # Only re-evaluate placement on explicit view changes, never as laps arrive.
        layout = (frozenset(self._focused_drivers), bounds.bounds, self._user_xlim,
                  self._user_ylim, self._legend_visible, self._show_pits_cb.isChecked())
        if self._hud_layout == layout:
            self._hud.set_bbox_to_anchor(self._hud_anchor)
            return
        self._hud_layout = layout
        self._hud_anchor = (0.01, 0.92)
        legend = self._legend_artist
        legend_box = legend.get_window_extent(renderer) if legend is not None else None
        paths = [
            line.get_transform().transform_path(line.get_path())
            for code, line in self._plot_line_by_code.items()
            if code in self._focused_drivers
        ]
        # Keep the first position and pit crosses readable across the plot.
        top = min(bounds.y1, ax.transData.transform((0, 1))[1]) - pad
        if self._show_pits_cb.isChecked():
            top = min(top, bounds.y0 + _PIT_ROW * bounds.height - pad * 1.5)
        top = max(top, bounds.y0 + height + pad)
        left = bounds.x0 + pad
        right = bounds.x1 - width - pad
        # Search outwards from the upper left in screen space. A small
        # horizontal inset often clears the first-lap position changes.
        step = 2 * pad
        cols = max(0, int((right - left) / step))
        rows = max(0, int((top - bounds.y0 - height) / step))
        best = None
        for distance in range(rows + cols + 1):
            for col in range(max(0, distance - rows), min(cols, distance) + 1):
                x = left + col * step
                y = top - (distance - col) * step
                box = Bbox.from_bounds(x, y - height, width, height).padded(pad)
                if legend_box is not None and box.overlaps(legend_box):
                    continue
                hits = sum(
                    path.intersects_bbox(box, filled=False)
                    or (len(path.vertices) == 1 and box.contains(*path.vertices[0]))
                    for path in paths
                )
                if hits == 0:
                    self._hud_anchor = ax.transAxes.inverted().transform((x, y))
                    self._hud.set_bbox_to_anchor(self._hud_anchor)
                    return
                if best is None or hits < best[0]:
                    best = (hits, x, y)
        if best is not None:
            self._hud_anchor = ax.transAxes.inverted().transform(best[1:])
        self._hud.set_bbox_to_anchor(self._hud_anchor)

    def _reset_artists(self):
        ax = self._ax
        self._marker_lines = {}
        self._pit_artists = {}
        self._retirement_markers = {}
        self._zone_artists = []
        self._drawn_zones = []
        self._overlay_blit.set_artists([])
        ax.clear()
        self._crosshair_v = self._crosshair_h = None
        self._hud = None
        self._setup_axes(ax)
        self._annot = None
        self._legend_artist = None
        self._legend_map = {}
        self._legend_line_by_code = {}
        self._legend_text_by_code = {}
        self._legend_line_style_by_code = {}
        self._legend_text_style_by_code = {}
        self._legend_bbox = None
        self._legend_hitboxes = []
        self._plot_line_by_code = {}
        self._plot_line_style_by_code = {}
        self._hover_legend_code = None

    def _redraw(self):
        ax = self._ax
        self._pending_live_redraw = False
        self._overlay_reset()
        previous_hover_legend_code = self._hover_legend_code
        previous_hover_point_key = self._hover_point_key
        self._hover_point_key = None
        self._last_crosshair_state = None

        self._retired = self._visible_retirements()
        visible_data = {}
        for code, entries in self._lap_positions.items():
            visible_entries = [entry for entry in entries if self._is_position_entry_visible(code, entry)]
            if visible_entries:
                visible_data[code] = visible_entries
        self._summary_positions = visible_data
        if not visible_data:
            self._axes_cache = None
            self._artist_layout = None
            self._reset_artists()
            self._stats = {}
            self._last_rendered_visibility_signature = ()
            if self._summary.isVisible():
                self._summary.refresh({}, {}, set())
            self._cached_hover_candidates = []
            self._cached_hover_screen_points = []
            self._canvas.draw_idle()
            return

        self._cached_timing_entry_by_code_lap = {}
        self._cached_pit_entry_laps = {}
        for code, positions in visible_data.items():
            for point in positions:
                lap = point["lap"]
                timing = self._cached_timing_entry_by_code_lap_all.get((code, lap))
                if not timing or timing.get("is_terminal_lap"):
                    continue
                self._cached_timing_entry_by_code_lap[code, lap] = timing
                if _entry_is_pit_entry(timing):
                    self._cached_pit_entry_laps.setdefault(code, set()).add(lap)
        self._cached_status_by_lap = {}

        self._stats = {
            code: position_stats(entries, len(self._cached_pit_entry_laps.get(code, ())))
            for code, entries in visible_data.items()
        }
        if self._summary.isVisible():
            self._refresh_summary()

        completed_visible_lap = max(
            (int(entry["lap"]) for entries in visible_data.values() for entry in entries if int(entry.get("lap", -1)) > 0),
            default=0,
        )

        merged_zones = []
        for sp in self._status_laps:
            if sp["start_lap"] > completed_visible_lap:
                continue
            end_lap = min(sp["end_lap"], completed_visible_lap)
            status = sp["status"]
            if status not in ("4", "5", "6", "7"):
                continue
            if status == "4":
                colour, label = _SC_COLOUR, "SC"
            elif status in ("6", "7"):
                colour, label = _VSC_COLOUR, "VSC"
            else:
                colour, label = _RED_FLAG_COLOUR, "RED"
            if merged_zones and sp["start_lap"] <= merged_zones[-1]["end"] + 1:
                prev = merged_zones[-1]
                prev["end"] = max(prev["end"], end_lap)
                if label != prev["label"].split("→")[-1]:
                    prev["label"] += f"→{label}"
                    prev["colour"] = colour
            else:
                merged_zones.append({
                    "start": sp["start_lap"],
                    "end": end_lap,
                    "colour": colour,
                    "label": label,
                })
            label_text = _status_label(status)
            if label_text:
                for lap in range(sp["start_lap"], end_lap + 1):
                    labels = self._cached_status_by_lap.get(lap, "").split(" / ")
                    if label_text not in labels:
                        self._cached_status_by_lap[lap] = " / ".join(filter(None, [*labels, label_text]))

        # Reuse the axes and legend while their membership and styling are stable.
        layout = (tuple((code, self._driver_colors.get(code)) for code in visible_data),
                  frozenset(self._focused_drivers), self._legend_visible, self._hud_visible)
        rebuild = layout != self._artist_layout
        if rebuild:
            self._reset_artists()
            self._artist_layout = layout
        else:
            for artist in (self._annot, self._crosshair_v, self._crosshair_h):
                artist.set_visible(False)

        if merged_zones != self._drawn_zones:
            self._axes_cache = None
            for artist in self._zone_artists:
                artist.remove()
            self._zone_artists.clear()
            self._drawn_zones = merged_zones
            for zone in merged_zones:
                span = ax.axvspan(zone["start"] - 0.5, zone["end"] + 0.5, color=zone["colour"], alpha=0.08, zorder=0)
                mid = (zone["start"] + zone["end"]) / 2
                label_artist = ax.text(
                    mid,
                    1.02,
                    zone["label"],
                    transform=ax.get_xaxis_transform(),
                    ha="center",
                    va="bottom",
                    fontsize=7,
                    fontweight="bold",
                    color=zone["colour"],
                    alpha=0.7,
                )
                self._zone_artists.extend((span, label_artist))

        max_position = max(len(self._lap_positions), max(
            entry["position"] for entries in visible_data.values() for entry in entries
        ))

        focus = self._focused_drivers
        hover_candidates = []
        hud_handles = []
        hud_labels = []
        any_grid = any(any(int(entry.get("lap", -1)) == 0 for entry in entries) for entries in visible_data.values())

        for code, entries in visible_data.items():
            colour = self._driver_colors.get(code, _DEFAULT_COLOUR)
            if focus:
                is_focused = code in focus
                alpha = 1.0 if is_focused else 0.12
                lw = 2.2 if is_focused else 0.6
                zorder = 10 if is_focused else 1
                show_detail = is_focused
            else:
                alpha = 0.75
                lw = 1.2
                zorder = 2
                show_detail = True

            laps = [int(entry["lap"]) for entry in entries]
            positions = [int(entry["position"]) for entry in entries]
            if rebuild:
                line, = ax.plot(
                    laps,
                    positions,
                    color=colour,
                    alpha=alpha,
                    linewidth=lw,
                    zorder=zorder,
                    label=code,
                )
                self._plot_line_by_code[code] = line
                self._plot_line_style_by_code[code] = {
                    "alpha": 1.0 if line.get_alpha() is None else float(line.get_alpha()),
                    "linewidth": float(line.get_linewidth()),
                    "zorder": float(line.get_zorder()),
                }
            else:
                self._plot_line_by_code[code].set_data(laps, positions)

            marker_groups = {}
            allow_hover = (not focus) or (code in focus)
            prev_pos = None
            prev_lap = None
            for entry in entries:
                lap = int(entry["lap"])
                pos = int(entry["position"])
                timing_entry = self._cached_timing_entry_by_code_lap.get((code, lap))
                tyre = timing_entry.get("tyre") if timing_entry else None
                marker = _TYRE_MARKERS.get(tyre, _DEFAULT_MARKER)
                facecolour = _TYRE_COLOURS.get(tyre, colour)
                marker_groups.setdefault((marker, facecolour), {"laps": [], "positions": []})
                marker_groups[(marker, facecolour)]["laps"].append(lap)
                marker_groups[(marker, facecolour)]["positions"].append(pos)
                if allow_hover:
                    hover_candidates.append({
                        "code": code,
                        "lap": lap,
                        "position": pos,
                        "prev_position": prev_pos if prev_lap == lap - 1 else None,
                        "estimated_grid": entry.get("estimated_grid"),
                        "retired": code in self._retired and entry is entries[-1],
                    })
                prev_lap = lap
                prev_pos = None if entry.get("estimated_grid") else pos

            markers = self._marker_lines.setdefault(code, {})
            for key in markers.keys() - marker_groups.keys():
                markers.pop(key).remove()
            for (marker, facecolour), coords in marker_groups.items():
                key = (marker, facecolour)
                if key in markers:
                    markers[key].set_data(coords["laps"], coords["positions"])
                    continue
                markers[key], = ax.plot(
                    coords["laps"],
                    coords["positions"],
                    linestyle="none",
                    marker=marker,
                    markersize=22 ** 0.5 if show_detail else 6 ** 0.5,
                    markerfacecolor=facecolour,
                    markeredgecolor=colour,
                    markeredgewidth=0.4 if show_detail else 0.25,
                    alpha=alpha * 0.95,
                    zorder=zorder + 1,
                )

            pits = self._pit_artists.setdefault(code, {})
            visible_pits = (self._cached_pit_entry_laps.get(code, set())
                            if self._show_pits_cb.isChecked() and code in focus else set())
            for lap in pits.keys() - visible_pits:
                for artist in pits.pop(lap):
                    artist.remove()
            for pit_lap in sorted(visible_pits - pits.keys()):
                guide = ax.axvline(
                    pit_lap,
                    color=colour,
                    alpha=0.55,
                    linewidth=1.2,
                    linestyle=":",
                    zorder=zorder - 2,
                )
                cross = ax.scatter(
                    pit_lap,
                    _PIT_ROW,
                    marker="x",
                    color=colour,
                    alpha=0.90,
                    s=46,
                    zorder=zorder + 2,
                    linewidths=1.8,
                    transform=ax.get_xaxis_transform(),
                )
                pits[pit_lap] = (guide, cross)

            retired = self._retirement_markers.get(code)
            if code not in self._retired:
                if retired is not None:
                    self._retirement_markers.pop(code).remove()
            elif retired is not None:
                retired.set_offsets([(laps[-1], positions[-1])])
            else:
                self._retirement_markers[code] = ax.scatter(
                    laps[-1], positions[-1], marker="o", facecolors=_BG,
                    edgecolors=colour, s=38, linewidths=1.5, alpha=alpha, zorder=zorder + 3,
                )
            if self._hud_visible and len(focus) <= 4 and code in focus:
                grid, current, net, _, _, _, stop_count = self._stats[code]
                start_label = f"P{grid}" if grid else "-"
                now = f"P{current}" if current else "-"
                if code in self._dns:
                    now, net = "DNS", None
                elif code in self._retired:
                    now, net = "RET", None
                if rebuild:
                    hud_handles.append(
                        mlines.Line2D([], [], color=colour, marker="s", linestyle="None", markersize=5)
                    )
                hud_labels.append(
                    f"{code} | Grid: {start_label} | Now: {now} | Net: {signed(net)} | Pit visits: {stop_count}"
                )

        ax.set_xlim(-0.5 if any_grid else 0.5, max(self._total_laps, completed_visible_lap) + 0.5)
        ax.xaxis.set_major_locator(ticker.MaxNLocator(integer=True))
        # Keep the pit row clear of P1 even when no drivers are selected.
        ax.set_ylim(max_position + _POSITION_PADDING, 1 - _POSITION_PADDING)
        ax.yaxis.set_major_locator(ticker.FixedLocator(list(range(1, max_position + 1))))

        if rebuild:
            self._create_chart_overlays(hud_handles, hud_labels)
        elif self._hud is not None:
            for text, label in zip(self._hud.get_texts(), hud_labels):
                text.set_text(label)

        self._home_xlim = ax.get_xlim()
        self._home_ylim = ax.get_ylim()

        if self._user_xlim is not None:
            ax.set_xlim(self._user_xlim)
        if self._user_ylim is not None:
            ax.set_ylim(self._user_ylim)
        self._place_hud()

        self._cached_hover_candidates = hover_candidates
        self._rebuild_hover_screen_cache()
        geometry = (ax.bbox.bounds, self._fig.dpi)
        if self._legend_artist is not None and (rebuild or geometry != self._legend_geometry):
            self._legend_geometry = geometry
            self._rebuild_legend_hitboxes()
            if previous_hover_legend_code in self._legend_line_by_code or previous_hover_legend_code in self._legend_text_by_code:
                self._hover_legend_code = previous_hover_legend_code
                self._apply_legend_hover_style(previous_hover_legend_code, active=True)
        self._last_rendered_visibility_signature = tuple(
            (code, e["lap"], e["position"])
            for code in sorted(visible_data) for e in visible_data[code]
        )
        self._has_ever_drawn = True
        self._needs_full_redraw = False
        legend_hover_restored = (
            previous_hover_legend_code is not None
            and self._hover_legend_code == previous_hover_legend_code
        )
        if not legend_hover_restored and not self._restore_hover_point(previous_hover_point_key):
            self._refresh_hover_from_cursor()
        if rebuild:
            self._axes_cache = None
        if not self._paint_live_chart():
            self._canvas.draw_idle()

    def _paint_live_chart(self):
        # In focus mode faded traces sit behind the grid, so painting all
        # traces over cached axes would change their appearance.
        canvas, ax = self._canvas, self._ax
        if (self._focused_drivers or not self._overlay_blit.enabled
                or self._resize_active or not canvas.isVisible()):
            return False
        key = (self._fig.dpi, self._fig.bbox.bounds, ax.bbox.bounds,
               ax.get_xlim(), ax.get_ylim(), self._home_ylim)
        # Preserve Matplotlib's stable z-order, including spines and legend.
        foreground = sorted(
            (a for a in ax.get_children() if a.get_visible()
             and not a.get_animated() and a.get_zorder() >= 2),
            key=lambda a: a.get_zorder(),
        )
        try:
            if self._axes_cache is None or self._axes_cache[0] != key:
                # Draw only the static layer into Agg, never present it alone.
                for artist in foreground:
                    artist.set_animated(True)
                try:
                    renderer = canvas.get_renderer()
                    renderer.clear()
                    self._fig.draw(renderer)
                    self._axes_cache = (key, canvas.copy_from_bbox(self._fig.bbox))
                finally:
                    for artist in foreground:
                        artist.set_animated(False)
            canvas.restore_region(self._axes_cache[1])
            for artist in foreground:
                ax.draw_artist(artist)
            self._overlay_blit.capture()
            canvas.update()
            return True
        except (AttributeError, RuntimeError, ValueError, TypeError):
            self._axes_cache = None
            self._overlay_reset()
            return False

    def _create_chart_overlays(self, hud_handles, hud_labels):
        ax = self._ax
        handles, labels = ax.get_legend_handles_labels()
        if handles and self._legend_visible:
            leg = ax.legend(
                handles,
                labels,
                loc="upper right", bbox_to_anchor=(1, 0.965),
                fontsize=7,
                framealpha=0.6,
                facecolor=_BG,
                edgecolor="#555555",
                labelcolor=_TEXT,
                ncol=2 if len(handles) > 10 else 1,
            )
            # Matplotlib has no footer slot. Put the title below the driver
            # rows in the same frame without adding a selectable legend entry.
            box = next((child for child in leg.get_children() if isinstance(child, VPacker)), None)
            if box is not None and len(box.get_children()) == 2:
                renderer = self._canvas.get_renderer()
                width = leg.get_window_extent(renderer).width
                leg.set_title("I: Toggle legend", prop={"size": 6})
                leg.get_title().set_color("#B0B0B0")
                if leg.get_window_extent(renderer).width > width:
                    leg.get_title().set_text("I: Hide")
                box.get_children().reverse()
            self._legend_artist = leg
            leg.set_zorder(40)
            for leg_line, orig_label in zip(leg.get_lines(), labels):
                leg_line.set_picker(5)
                leg_line.set_pickradius(5)
                self._legend_map[leg_line] = orig_label
                self._legend_line_by_code[orig_label] = leg_line
                self._legend_line_style_by_code[orig_label] = {
                    "alpha": 1.0 if leg_line.get_alpha() is None else float(leg_line.get_alpha()),
                    "linewidth": float(leg_line.get_linewidth()),
                }
            for leg_text, orig_label in zip(leg.get_texts(), labels):
                leg_text.set_picker(True)
                self._legend_map[leg_text] = orig_label
                self._legend_text_by_code[orig_label] = leg_text
                self._legend_text_style_by_code[orig_label] = {
                    "alpha": 1.0 if leg_text.get_alpha() is None else float(leg_text.get_alpha()),
                    "color": leg_text.get_color(),
                    "fontweight": leg_text.get_fontweight(),
                }
            ax.add_artist(leg)

        if hud_handles:
            self._hud = ax.legend(
                hud_handles,
                hud_labels,
                loc="upper left",
                borderaxespad=0,
                fontsize=8,
                framealpha=0.85,
                facecolor=_BG,
                edgecolor="#555555",
                labelcolor=_TEXT,
            )
            self._hud.set_zorder(50)
        else:
            self._hud_layout = None

        self._annot = ax.annotate(
            "",
            xy=(0, 0),
            xytext=(15, 15),
            textcoords="offset points",
            bbox=dict(boxstyle="round,pad=0.4", fc="#1E1E1E", ec="#555555", alpha=0.92),
            fontsize=8,
            color=_TEXT,
            arrowprops=dict(arrowstyle="->", color="#666666"),
            zorder=100,
        )
        self._annot.set_visible(False)

        self._crosshair_v = ax.axvline(0, color="#555555", linewidth=0.5, linestyle="--", visible=False, zorder=99)
        self._crosshair_h = ax.axhline(0, color="#555555", linewidth=0.5, linestyle="--", visible=False, zorder=99)
        if self._overlay_blit is not None:
            self._overlay_blit.set_artists([self._annot, self._crosshair_v, self._crosshair_h])


def main():
    app = QApplication(sys.argv)
    app.setApplicationName("Race Position Chart")
    window = RacePositionChartWindow()
    window.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
