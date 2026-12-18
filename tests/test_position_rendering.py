from PySide6.QtWidgets import QApplication

from src.insights.race_position_chart_window import RacePositionChartWindow
from src.lib.tyres import get_tyre_compound_int


def test_live_artist_reuse_matches_fresh_render_after_seeking(monkeypatch):
    monkeypatch.setenv("QT_QPA_PLATFORM", "offscreen")
    monkeypatch.setattr("src.gui.pit_wall_window.TelemetryStreamClient.start", lambda self: None)
    app = QApplication.instance() or QApplication([])
    chart = RacePositionChartWindow()
    monkeypatch.setattr(chart, "_refresh_hover_from_cursor", lambda: None)
    chart._focused_drivers = {"AAA"}
    chart._total_laps = 3
    chart._lap_positions = {"AAA": [
        {"lap": 0, "position": 2},
        {"lap": 1, "position": 1, "visible_at_s": 90},
        {"lap": 2, "position": 2, "visible_at_s": 180},
    ]}
    chart._terminal_times = {"AAA": 200}
    chart._status_laps = [{"status": "4", "start_lap": 1, "end_lap": 2}]
    chart._cached_timing_entry_by_code_lap_all = {
        ("AAA", 1): {"tyre": get_tyre_compound_int("SOFT"), "is_pit_entry": True},
        ("AAA", 2): {"tyre": get_tyre_compound_int("MEDIUM")},
    }

    def render(seconds):
        chart._current_time_s = seconds
        chart._redraw_now()
        chart._canvas.draw()
        return bytes(chart._canvas.buffer_rgba())

    try:
        start = render(0)
        line = chart._plot_line_by_code["AAA"]
        pit = render(90)
        finish = render(200)
        assert len({start, pit, finish}) == 3
        chart._show_hover_info(chart._cached_hover_candidates[-1])
        assert chart._hover_point_key == ("AAA", 2)
        assert render(90) == pit
        assert chart._hover_point_key is None and not chart._annot.get_visible()
        assert render(0) == start
        assert render(200) == finish
        assert chart._plot_line_by_code["AAA"] is line
        chart._artist_layout = None
        assert render(200) == finish
    finally:
        chart.close()
        app.processEvents()


def test_metadata_filter_and_history_changes(monkeypatch):
    monkeypatch.setenv("QT_QPA_PLATFORM", "offscreen")
    monkeypatch.setattr("src.gui.pit_wall_window.TelemetryStreamClient.start", lambda self: None)
    app = QApplication.instance() or QApplication([])
    chart = RacePositionChartWindow()

    def tick(code, pit=False):
        chart.on_telemetry_data({
            "frame": {"drivers": {code: {}}},
            "session_data": {"time_s": 100, "total_laps": 20},
            "lap_positions": {code: [{"lap": 1, "position": 4, "visible_at_s": 90}]},
            "lap_times": {code: [{"lap": 1, "is_pit_entry": pit}]},
        })

    try:
        tick("AAA")
        chart._driver_combo.setCurrentText("AAA")
        assert not chart._driver_combo.model().item(1).isEnabled()
        tick("AAA")
        assert not chart._chart_dirty
        tick("AAA", pit=True)
        assert chart._chart_dirty
        chart._flush_live_render()
        assert chart._stats["AAA"][-1] == 1
        tick("BBB")
        chart._flush_live_render()
        assert chart._driver_combo.currentText() == "All Drivers"
        assert not chart._focused_drivers
        assert chart._cached_hover_candidates[0]["code"] == "BBB"
        home = chart._capture_view_snapshot()
        chart._begin_zoom_gesture()
        chart._apply_zoom(1.1, 10, 2)
        chart._pan_view_by_fraction(.1)
        assert not chart._undo_stack
        chart._apply_zoom(.8, 10, 2)
        chart._undo_view()
        assert chart._capture_view_snapshot() == home
        chart._apply_zoom(1.1, 10, 2)
        assert chart._redo_stack
    finally:
        chart.close()
        app.processEvents()


def test_cached_axes_match_full_draw_when_rewinding_and_zooming(monkeypatch):
    monkeypatch.setenv("QT_QPA_PLATFORM", "offscreen")
    monkeypatch.setattr("src.gui.pit_wall_window.TelemetryStreamClient.start", lambda self: None)
    app = QApplication.instance() or QApplication([])
    chart = RacePositionChartWindow()
    monkeypatch.setattr(chart, "_refresh_hover_from_cursor", lambda: None)
    try:
        chart.show()
        app.processEvents()
        chart._total_laps = 10
        chart._lap_positions = {"AAA": [
            {"lap": lap, "position": lap + 1, "visible_at_s": lap * 90}
            for lap in range(6)
        ]}
        chart._status_laps = [{"start_lap": 2, "end_lap": 3, "status": "4"}]
        for seconds in (90, 180, 360, 450, 90):
            chart._current_time_s = seconds
            chart._redraw_now()
            assert chart._axes_cache is not None
            cached = bytes(chart._canvas.buffer_rgba())
            chart._canvas.draw()
            assert cached == bytes(chart._canvas.buffer_rgba())
            if seconds == 450:
                chart._apply_zoom(.75, 4, 3)
    finally:
        chart.close()
        app.processEvents()
