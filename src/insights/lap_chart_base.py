"""Shared controls and driver colour handling for the two lap-based charts."""

import time

from src.gui.pit_wall_window import PitWallWindow


def _hex_to_rgb01(colour):
    colour = str(colour or "").strip()
    if not colour.startswith("#") or len(colour) != 7:
        return None
    try:
        return tuple(int(colour[i:i + 2], 16) / 255.0 for i in (1, 3, 5))
    except ValueError:
        return None


def _rgb01_to_hex(rgb):
    return "#{:02X}{:02X}{:02X}".format(
        int(max(0.0, min(1.0, rgb[0])) * 255.0),
        int(max(0.0, min(1.0, rgb[1])) * 255.0),
        int(max(0.0, min(1.0, rgb[2])) * 255.0),
    )


def _srgb_to_linear(channel):
    if channel <= 0.04045:
        return channel / 12.92
    return ((channel + 0.055) / 1.055) ** 2.4


def _relative_luminance(rgb):
    r, g, b = (_srgb_to_linear(c) for c in rgb)
    return 0.2126 * r + 0.7152 * g + 0.0722 * b


def _contrast_ratio(fg_hex, bg_hex):
    fg_rgb = _hex_to_rgb01(fg_hex)
    bg_rgb = _hex_to_rgb01(bg_hex)
    if fg_rgb is None or bg_rgb is None:
        return 1.0
    fg_l = _relative_luminance(fg_rgb)
    bg_l = _relative_luminance(bg_rgb)
    lighter = max(fg_l, bg_l)
    darker = min(fg_l, bg_l)
    return (lighter + 0.05) / (darker + 0.05)


def _mix_rgb(rgb_a, rgb_b, amount):
    return tuple(
        (1.0 - amount) * a + amount * b
        for a, b in zip(rgb_a, rgb_b)
    )


def _display_safe_colour(colour, bg_colour="#282828", min_contrast=3.2):
    if _contrast_ratio(colour, bg_colour) >= min_contrast:
        return colour

    rgb = _hex_to_rgb01(colour)
    if rgb is None:
        return colour

    white = (1.0, 1.0, 1.0)
    lo, hi = 0.0, 1.0
    best = white
    for _ in range(16):
        mid = (lo + hi) / 2.0
        candidate = _mix_rgb(rgb, white, mid)
        candidate_hex = _rgb01_to_hex(candidate)
        if _contrast_ratio(candidate_hex, bg_colour) >= min_contrast:
            best = candidate
            hi = mid
        else:
            lo = mid
    return _rgb01_to_hex(best)


class LapChartWindow(PitWallWindow):
    """Subclasses define their own view snapshots, axis limits and replay rendering."""

    def _push_undo_state(self):
        snapshot = self._capture_view_snapshot()
        if not snapshot:
            return
        if self._undo_stack and self._undo_stack[-1] == snapshot:
            return
        self._undo_stack.append(snapshot)
        self._redo_stack.clear()
        self._update_history_buttons()

    def _undo_view(self):
        if not self._undo_stack:
            return
        current = self._capture_view_snapshot()
        previous = self._undo_stack.pop()
        if current:
            self._redo_stack.append(current)
        self._restore_view_snapshot(previous)
        self._update_history_buttons()

    def _redo_view(self):
        if not self._redo_stack:
            return
        current = self._capture_view_snapshot()
        nxt = self._redo_stack.pop()
        if current:
            self._undo_stack.append(current)
        self._restore_view_snapshot(nxt)
        self._update_history_buttons()

    def _update_history_buttons(self):
        if hasattr(self, "_undo_btn"):
            self._undo_btn.setEnabled(bool(self._undo_stack))
        if hasattr(self, "_redo_btn"):
            self._redo_btn.setEnabled(bool(self._redo_stack))

    def _is_over_legend(self, event):
        bbox = getattr(self, "_legend_bbox", None)
        return bool(bbox is not None and bbox.contains(event.x, event.y))

    def _hovered_legend_code(self, event):
        if not getattr(self, "_legend_map", None):
            return None
        if event is None:
            return None
        hitboxes = getattr(self, "_legend_hitboxes", None) or []
        for bbox, code in hitboxes:
            if bbox.contains(event.x, event.y):
                return code
        for artist, code in self._legend_map.items():
            try:
                contains, _ = artist.contains(event)
            except Exception:
                contains = False
            if contains:
                return code
            try:
                bbox = artist.get_window_extent(self._canvas.renderer)
            except Exception:
                continue
            if bbox is not None and bbox.expanded(1.08, 1.25).contains(event.x, event.y):
                return code
        return None

    def _rebuild_legend_hitboxes(self):
        self._legend_bbox = None
        self._legend_hitboxes = []
        legend = getattr(self, "_legend_artist", None)
        if legend is None:
            return
        renderer = getattr(self._canvas, "renderer", None)
        if renderer is None:
            try:
                renderer = self._canvas.get_renderer()
            except Exception:
                renderer = None
        if renderer is None:
            return
        try:
            self._legend_bbox = legend.get_window_extent(renderer)
        except Exception:
            self._legend_bbox = None
        for artist, code in getattr(self, "_legend_map", {}).items():
            try:
                bbox = artist.get_window_extent(renderer)
            except Exception:
                continue
            if bbox is None:
                continue
            self._legend_hitboxes.append((bbox.expanded(1.08, 1.25), code))

    def _apply_legend_hover_style(self, code, active):
        plot_line = self._plot_line_by_code.get(code)
        plot_style = self._plot_line_style_by_code.get(code, {})
        if plot_line is not None and plot_style:
            if active:
                plot_line.set_alpha(min(1.0, plot_style["alpha"] + 0.20))
                plot_line.set_linewidth(plot_style["linewidth"] + 1.0)
                plot_line.set_zorder(plot_style["zorder"] + 5.0)
            else:
                plot_line.set_alpha(plot_style["alpha"])
                plot_line.set_linewidth(plot_style["linewidth"])
                plot_line.set_zorder(plot_style["zorder"])

        legend_line = self._legend_line_by_code.get(code)
        legend_line_style = self._legend_line_style_by_code.get(code, {})
        if legend_line is not None and legend_line_style:
            if active:
                legend_line.set_alpha(1.0)
                legend_line.set_linewidth(legend_line_style["linewidth"] + 1.0)
            else:
                legend_line.set_alpha(legend_line_style["alpha"])
                legend_line.set_linewidth(legend_line_style["linewidth"])

        legend_text = self._legend_text_by_code.get(code)
        legend_text_style = self._legend_text_style_by_code.get(code, {})
        if legend_text is not None and legend_text_style:
            if active:
                legend_text.set_color("#FFFFFF")
                legend_text.set_alpha(1.0)
            else:
                legend_text.set_color(legend_text_style["color"])
                legend_text.set_alpha(legend_text_style["alpha"])
                legend_text.set_fontweight(legend_text_style["fontweight"])

    def _widget_pos_to_data(self, pointf):
        if pointf is None:
            return None, None
        ratio = self._canvas.devicePixelRatio()
        px_x = float(pointf.x()) * ratio
        px_y = (self._canvas.height() - float(pointf.y())) * ratio
        try:
            cx, cy = self._ax.transData.inverted().transform((px_x, px_y))
        except Exception:
            return None, None
        return cx, cy

    def _smooth_zoom_factor(self, scale_factor, *, deadband=0.006, clamp=0.12):
        if scale_factor is None or scale_factor <= 0:
            return None
        delta = scale_factor - 1.0
        if abs(delta) < deadband:
            return None
        delta = max(-clamp, min(clamp, delta))
        return 1.0 + delta

    def _apply_zoom_from_input(self, scale_factor, cx, cy):
        if cx is None or cy is None or scale_factor is None or scale_factor <= 0:
            return
        self._mark_interaction_activity()
        self._apply_zoom(scale_factor, cx, cy)
        self._last_zoom_ts = time.monotonic()
