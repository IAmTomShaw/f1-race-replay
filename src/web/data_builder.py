"""
Builds compact 3D circuit geometry + binary Float32Array telemetry buffers
for the Three.js 3D Race Replay web client.

Uses direct vectorized NumPy resampling over FastF1's `session.pos_data`,
`session.car_data`, and `session.laps` (~0.5s for 20 drivers across an entire GP,
avoiding 1,100+ per-lap `get_telemetry()` calls and multiprocessing Pool stalls).
"""

from __future__ import annotations

import logging
import math
import re
from datetime import timedelta
from typing import Callable, Optional

import numpy as np
import pandas as pd
from fastf1.exceptions import DataNotLoadedError
from scipy.spatial import cKDTree

from src.f1_data import (
    FPS,
    enable_cache,
    get_driver_colors,
    load_session,
)
from src.lib.tyres import get_tyre_compound_int
from src.web.weather_conditions import build_weather_timeline, classify_conditions

logger = logging.getLogger(__name__)

FLOATS_PER_SLOT = 8
TRACK_RESAMPLE_POINTS = 1200
WEB_REPLAY_FPS = 12.5


def _periodic_smooth(arr: np.ndarray, window: int = 15) -> np.ndarray:
    """Circular Gaussian-like moving average for closed-loop track coordinates."""
    if len(arr) < window or window <= 1:
        return arr.copy()
    half = window // 2
    sigma = max(1.0, window / 4.0)
    idx = np.arange(-half, half + 1, dtype=np.float64)
    kernel = np.exp(-0.5 * (idx / sigma) ** 2)
    kernel /= kernel.sum()
    padded = np.concatenate([arr[-half:], arr, arr[:half]])
    return np.convolve(padded, kernel, mode="valid")


def _extract_circuit_name(event_name: str) -> str:
    if not event_name:
        return ""
    cleaned = re.sub(r"\s+(Grand\s+Prix|GP)\s*$", "", event_name, flags=re.IGNORECASE).strip()
    return cleaned or event_name


def _rgb_to_hex(rgb) -> str:
    if isinstance(rgb, str) and rgb.startswith("#"):
        return rgb
    try:
        r, g, b = int(rgb[0]), int(rgb[1]), int(rgb[2])
        return f"#{r:02x}{g:02x}{b:02x}"
    except Exception:
        return "#888888"


def _drs_state_int(raw_drs: int) -> int:
    if raw_drs in (10, 12, 14):
        return 2
    if raw_drs == 8:
        return 1
    return 0


def _drs_state_vec(drs_arr: np.ndarray) -> np.ndarray:
    r = np.rint(drs_arr).astype(np.int32)
    out = np.zeros_like(r)
    out[r == 8] = 1
    out[(r == 10) | (r == 12) | (r == 14)] = 2
    return out


def _status_code_at_time(track_statuses: list[dict], t: float) -> float:
    code = 1.0
    for st in track_statuses:
        s_start = st.get("start_time", 0.0)
        s_end = st.get("end_time")
        if t >= s_start and (s_end is None or t < s_end):
            try:
                code = float(int(st.get("status", 1)))
            except (TypeError, ValueError):
                code = 1.0
    return code


def _transform_xy_to_world_xz(
    x_dm: np.ndarray,
    y_dm: np.ndarray,
    cx_m: float,
    cy_m: float,
    cos_r: float,
    sin_r: float,
) -> tuple[np.ndarray, np.ndarray]:
    xm = x_dm * 0.1 - cx_m
    ym = y_dm * 0.1 - cy_m
    rx = xm * cos_r - ym * sin_r
    ry = xm * sin_r + ym * cos_r
    return rx, -ry


def build_3d_track_geometry(
    example_lap: pd.DataFrame,
    rotation_deg: float = 0.0,
    corners_df: Optional[pd.DataFrame] = None,
) -> tuple[dict, Callable[[np.ndarray, np.ndarray], tuple[np.ndarray, np.ndarray, np.ndarray]]]:
    """
    Build resampled closed-loop 3D track geometry in meters and return
    (track_dict, project_xy_fn).
    """
    x_raw = example_lap["X"].to_numpy(dtype=np.float64)
    y_raw = example_lap["Y"].to_numpy(dtype=np.float64)
    if "Z" in example_lap.columns and example_lap["Z"].notna().any():
        z_raw = example_lap["Z"].ffill().bfill().fillna(0.0).to_numpy(dtype=np.float64)
    else:
        z_raw = np.zeros_like(x_raw)

    drs_raw = (
        example_lap["DRS"].fillna(0).to_numpy(dtype=np.float64)
        if "DRS" in example_lap.columns
        else np.zeros_like(x_raw)
    )

    xm = x_raw * 0.1
    ym = y_raw * 0.1
    zm = z_raw * 0.1

    seg_dx = np.diff(xm, prepend=xm[0] - 1.0)
    seg_dy = np.diff(ym, prepend=ym[0] - 1.0)
    keep = (seg_dx ** 2 + seg_dy ** 2) > 1e-4
    xm, ym, zm, drs_raw = xm[keep], ym[keep], zm[keep], drs_raw[keep]

    xm_closed = np.append(xm, xm[0])
    ym_closed = np.append(ym, ym[0])
    zm_closed = np.append(zm, zm[0])
    drs_closed = np.append(drs_raw, drs_raw[0])

    dxy = np.sqrt(np.diff(xm_closed) ** 2 + np.diff(ym_closed) ** 2)
    cum_s = np.concatenate([[0.0], np.cumsum(dxy)])
    total_length_m = float(cum_s[-1]) if cum_s[-1] > 0 else 5000.0

    s_uniform = np.linspace(0.0, total_length_m, TRACK_RESAMPLE_POINTS, endpoint=False)
    xu = np.interp(s_uniform, cum_s, xm_closed)
    yu = np.interp(s_uniform, cum_s, ym_closed)
    zu = np.interp(s_uniform, cum_s, zm_closed)
    drs_u = np.interp(s_uniform, cum_s, drs_closed)

    xu = _periodic_smooth(xu, window=11)
    yu = _periodic_smooth(yu, window=11)
    zu = _periodic_smooth(zu, window=25)

    cx_m = float(0.5 * (xu.min() + xu.max()))
    cy_m = float(0.5 * (yu.min() + yu.max()))
    cz_m = float(zu.min())

    rot_rad = float(np.deg2rad(rotation_deg or 0.0))
    cos_r = math.cos(rot_rad)
    sin_r = math.sin(rot_rad)

    rx = (xu - cx_m) * cos_r - (yu - cy_m) * sin_r
    ry = (xu - cx_m) * sin_r + (yu - cy_m) * cos_r
    wy = zu - cz_m
    wx = rx
    wz = -ry

    drs_active_mask = drs_u >= 9.5
    drs_zones = []
    in_zone = False
    z_start = 0
    for idx, active in enumerate(drs_active_mask):
        if active and not in_zone:
            in_zone = True
            z_start = idx
        elif not active and in_zone:
            in_zone = False
            if idx - z_start >= 4:
                drs_zones.append({"start_idx": int(z_start), "end_idx": int(idx - 1)})
    if in_zone and (TRACK_RESAMPLE_POINTS - z_start) >= 4:
        drs_zones.append({"start_idx": int(z_start), "end_idx": int(TRACK_RESAMPLE_POINTS - 1)})

    ref_xz = np.column_stack([wx, wz])
    kdtree = cKDTree(ref_xz)

    def project_xy(x_dm: np.ndarray, y_dm: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        px, pz = _transform_xy_to_world_xz(x_dm, y_dm, cx_m, cy_m, cos_r, sin_r)
        valid = np.isfinite(px) & np.isfinite(pz)
        py = np.full_like(px, np.nan, dtype=np.float64)
        if np.any(valid):
            pts = np.column_stack([px[valid], pz[valid]])
            _, nearest_idx = kdtree.query(pts, workers=-1)
            py[valid] = wy[nearest_idx]
        return px, py, pz

    corners = []
    if corners_df is not None and not corners_df.empty:
        try:
            cx_arr = corners_df["X"].to_numpy(dtype=np.float64)
            cy_arr = corners_df["Y"].to_numpy(dtype=np.float64)
            cwx, cwy, cwz = project_xy(cx_arr, cy_arr)
            for i, (_, row) in enumerate(corners_df.iterrows()):
                num = row.get("Number", "")
                letter = str(row.get("Letter", "") or "").strip()
                label = f"{int(num)}{letter}" if pd.notna(num) and str(num) != "" else letter
                if label and np.isfinite(cwx[i]):
                    corners.append({
                        "label": label,
                        "x": round(float(cwx[i]), 2),
                        "y": round(float(cwy[i]), 2),
                        "z": round(float(cwz[i]), 2),
                    })
        except Exception:
            pass

    elev_span = float(wy.max() - wy.min()) if len(wy) else 0.0
    track_dict = {
        "num_points": TRACK_RESAMPLE_POINTS,
        "width_m": 14.0,
        "length_m": round(total_length_m, 1),
        "x": np.round(wx, 2).tolist(),
        "y": np.round(wy, 2).tolist(),
        "z": np.round(wz, 2).tolist(),
        "drs_zones": drs_zones,
        "corners": corners,
        "bounds": {
            "min_x": round(float(wx.min()), 2),
            "max_x": round(float(wx.max()), 2),
            "min_y": round(float(wy.min()), 2),
            "max_y": round(float(wy.max()), 2),
            "min_z": round(float(wz.min()), 2),
            "max_z": round(float(wz.max()), 2),
            "elevation_delta_m": round(elev_span, 2),
        },
    }
    return track_dict, project_xy


def pack_frames_binary(
    frames: list[dict],
    driver_codes: list[str],
    track_statuses: list[dict],
    project_xy: Callable[[np.ndarray, np.ndarray], tuple[np.ndarray, np.ndarray, np.ndarray]],
    stride: Optional[int] = None,
) -> tuple[bytes, int, float]:
    """Pack a list of frame dicts into the little-endian Float32 buffer format."""
    total_raw = len(frames)
    if total_raw == 0:
        return b"", 0, float(FPS)

    if stride is None:
        stride = 2 if total_raw > 40000 else 1
    stride = max(1, int(stride))

    sampled_frames = frames[::stride]
    n_frames = len(sampled_frames)
    n_drivers = len(driver_codes)
    slots_per_frame = 1 + n_drivers

    drv_x_dm = np.full((n_frames, n_drivers), np.nan, dtype=np.float64)
    drv_y_dm = np.full((n_frames, n_drivers), np.nan, dtype=np.float64)
    sc_x_dm = np.full(n_frames, np.nan, dtype=np.float64)
    sc_y_dm = np.full(n_frames, np.nan, dtype=np.float64)

    out = np.full((n_frames, slots_per_frame, FLOATS_PER_SLOT), np.nan, dtype=np.float32)
    drv_index = {code: idx for idx, code in enumerate(driver_codes)}
    phase_map = {"deploying": 0.0, "on_track": 1.0, "returning": 2.0}

    for fi, frame in enumerate(sampled_frames):
        t = float(frame.get("t", 0.0))
        lap = float(frame.get("lap", 1))
        out[fi, 0, 0] = t
        out[fi, 0, 1] = lap
        out[fi, 0, 5] = 0.0
        out[fi, 0, 6] = 0.0
        out[fi, 0, 7] = _status_code_at_time(track_statuses, t)

        sc = frame.get("safety_car")
        if sc is not None and sc.get("x") is not None and sc.get("y") is not None:
            sc_x_dm[fi] = float(sc["x"])
            sc_y_dm[fi] = float(sc["y"])
            out[fi, 0, 5] = float(sc.get("alpha", 1.0))
            out[fi, 0, 6] = phase_map.get(sc.get("phase", "on_track"), 1.0)

        for code, d in frame.get("drivers", {}).items():
            di = drv_index.get(code)
            if di is None:
                continue
            slot = 1 + di
            drv_x_dm[fi, di] = float(d.get("x", np.nan))
            drv_y_dm[fi, di] = float(d.get("y", np.nan))

            speed = float(d.get("speed") or 0.0)
            throttle = float(np.clip(float(d.get("throttle") or 0.0), 0.0, 100.0))
            raw_brake = float(d.get("brake") or 0.0)
            brake = float(np.clip(raw_brake * 100.0 if raw_brake <= 1.0 else raw_brake, 0.0, 100.0))

            d_lap = max(0, min(999, int(d.get("lap") or 1)))
            pos = max(0, min(99, int(d.get("position") or 0)))
            gear = max(0, min(9, int(d.get("gear") or 0)))
            packed_a = float(d_lap * 10000 + pos * 100 + gear)

            tyre_life = max(0, min(99, int(round(float(d.get("tyre_life") or 0)))))
            tyre_int = max(0, min(9, int(round(float(d.get("tyre") or 0)))))
            drs_st = _drs_state_int(int(d.get("drs") or 0))
            in_pit = 1 if d.get("in_pit") else 0
            packed_b = float(tyre_life * 1000 + tyre_int * 100 + drs_st * 10 + in_pit)

            out[fi, slot, 3] = speed
            out[fi, slot, 4] = throttle
            out[fi, slot, 5] = brake
            out[fi, slot, 6] = packed_a
            out[fi, slot, 7] = packed_b

    flat_wx, flat_wy, flat_wz = project_xy(drv_x_dm.ravel(), drv_y_dm.ravel())
    out[:, 1:, 0] = flat_wx.reshape(n_frames, n_drivers).astype(np.float32)
    out[:, 1:, 1] = flat_wy.reshape(n_frames, n_drivers).astype(np.float32)
    out[:, 1:, 2] = flat_wz.reshape(n_frames, n_drivers).astype(np.float32)

    sc_wx, sc_wy, sc_wz = project_xy(sc_x_dm, sc_y_dm)
    out[:, 0, 2] = sc_wx.astype(np.float32)
    out[:, 0, 3] = sc_wy.astype(np.float32)
    out[:, 0, 4] = sc_wz.astype(np.float32)

    effective_fps = float(FPS) / float(stride)
    return out.astype("<f4").tobytes(), n_frames, effective_fps


def _build_fast_vectorized_session(
    session,
    track_dict: dict,
    project_xy: Callable[[np.ndarray, np.ndarray], tuple[np.ndarray, np.ndarray, np.ndarray]],
    drivers_meta: list[dict],
    drv_numbers: list[str],
) -> tuple[bytes, int, float, int, list[dict], list[dict], list[dict], list[dict]]:
    """
    Directly vectorize 20-driver race telemetry from `session.pos_data`,
    `session.car_data`, and `session.laps` in ~0.5s without multiprocessing Pool.
    """
    laps_df = session.laps
    if laps_df is None or laps_df.empty:
        raise RuntimeError("Session contains no lap records.")

    # Determine race start/end in SessionTime seconds
    lap1 = laps_df[laps_df["LapNumber"] == 1]
    start_candidates = lap1["LapStartTime"].dropna()
    if not start_candidates.empty:
        global_t_min = float(start_candidates.min().total_seconds())
    else:
        all_starts = laps_df["LapStartTime"].dropna()
        global_t_min = float(all_starts.min().total_seconds()) if not all_starts.empty else 0.0

    end_candidates = laps_df["Time"].dropna()
    if not end_candidates.empty:
        global_t_max = float(end_candidates.max().total_seconds())
    else:
        global_t_max = global_t_min + 3600.0

    dt = 1.0 / WEB_REPLAY_FPS
    timeline_abs = np.arange(global_t_min, global_t_max, dt, dtype=np.float64)
    timeline_rel = timeline_abs - global_t_min
    n_frames = len(timeline_abs)
    n_drivers = len(drv_numbers)
    slots_per_frame = 1 + n_drivers
    total_laps = int(laps_df["LapNumber"].max() or 1)
    track_len_m = max(1000.0, float(track_dict.get("length_m") or 5000.0))

    # Track status intervals
    formatted_statuses = []
    ts_df = getattr(session, "track_status", None)
    if ts_df is not None and not ts_df.empty:
        for row in ts_df.to_dict("records"):
            st_sec = timedelta.total_seconds(row["Time"]) - global_t_min
            if formatted_statuses:
                formatted_statuses[-1]["end_time"] = st_sec
            formatted_statuses.append({
                "status": str(row.get("Status", "1")),
                "start_time": round(st_sec, 3),
                "end_time": None,
            })

    # Vectorized status code array per frame
    status_codes = np.ones(n_frames, dtype=np.float32)
    for st in formatted_statuses:
        s0 = st["start_time"]
        s1 = st["end_time"] if st["end_time"] is not None else timeline_rel[-1] + 10.0
        mask = (timeline_rel >= s0) & (timeline_rel < s1)
        try:
            status_codes[mask] = float(int(st["status"]))
        except ValueError:
            pass

    # Race control messages
    rc_messages = []
    rc_df = getattr(session, "race_control_messages", None)
    if rc_df is not None and not rc_df.empty:
        for msg in rc_df.to_dict("records"):
            tv = msg.get("Time")
            if tv is None or pd.isna(tv):
                continue
            secs = tv.total_seconds() if hasattr(tv, "total_seconds") else (tv - session.t0_date).total_seconds()
            rel_t = secs - global_t_min
            if rel_t >= 0.0:
                rc_messages.append({
                    "time": round(float(rel_t), 2),
                    "category": str(msg.get("Category") or ""),
                    "message": str(msg.get("Message") or ""),
                    "flag": str(msg.get("Flag") or ""),
                })
        rc_messages.sort(key=lambda m: m["time"])

    out = np.full((n_frames, slots_per_frame, FLOATS_PER_SLOT), np.nan, dtype=np.float32)
    out[:, 0, 0] = timeline_rel.astype(np.float32)
    out[:, 0, 5] = 0.0
    out[:, 0, 6] = 0.0
    out[:, 0, 7] = status_codes

    drv_x_dm = np.full((n_frames, n_drivers), np.nan, dtype=np.float64)
    drv_y_dm = np.full((n_frames, n_drivers), np.nan, dtype=np.float64)
    progress_m = np.full((n_frames, n_drivers), -1e9, dtype=np.float64)
    drv_laps_matrix = np.ones((n_frames, n_drivers), dtype=np.int32)
    events = []

    for di, drv_no in enumerate(drv_numbers):
        code = drivers_meta[di]["code"]
        pos_df = session.pos_data.get(drv_no)
        car_df = session.car_data.get(drv_no)
        d_laps = laps_df.pick_drivers(drv_no)
        if pos_df is None or pos_df.empty or d_laps.empty:
            continue

        pt = pos_df["SessionTime"].dt.total_seconds().to_numpy(dtype=np.float64)
        px = pos_df["X"].to_numpy(dtype=np.float64)
        py = pos_df["Y"].to_numpy(dtype=np.float64)
        p_order = np.argsort(pt)
        pt, px, py = pt[p_order], px[p_order], py[p_order]

        # Determine active race interval for this driver (retired drivers stop appearing)
        completed_ends = d_laps["Time"].dropna()
        last_completed = float(completed_ends.max().total_seconds()) if not completed_ends.empty else global_t_min
        last_starts = d_laps["LapStartTime"].dropna()
        last_start = float(last_starts.max().total_seconds()) if not last_starts.empty else global_t_min

        drv_end_t = max(last_completed, last_start)
        # If driver retired mid-lap (last_start >= last_completed), include moving telemetry up to +95s
        if car_df is not None and not car_df.empty and last_start >= last_completed - 1.0:
            ct_all = car_df["SessionTime"].dt.total_seconds().to_numpy(dtype=np.float64)
            cs_all = car_df["Speed"].to_numpy(dtype=np.float64)
            moving_mask = (ct_all >= last_start) & (ct_all <= last_start + 110.0) & (cs_all > 8.0)
            if np.any(moving_mask):
                drv_end_t = max(drv_end_t, float(ct_all[moving_mask].max()))

        active = (timeline_abs >= max(global_t_min, pt[0])) & (timeline_abs <= min(global_t_max, drv_end_t + 0.5))
        if not np.any(active):
            continue

        # Record DNF marker if driver retired well before the finish
        if drv_end_t < global_t_max - 140.0:
            dnf_frame = int(np.clip((drv_end_t - global_t_min) * WEB_REPLAY_FPS, 0, n_frames - 1))
            events.append({
                "type": "dnf",
                "frame": dnf_frame,
                "end_frame": None,
                "label": code,
                "lap": int(d_laps["LapNumber"].max() or 1),
            })

        t_act = timeline_abs[active]
        drv_x_dm[active, di] = np.interp(t_act, pt, px)
        drv_y_dm[active, di] = np.interp(t_act, pt, py)

        if car_df is not None and not car_df.empty:
            ct = car_df["SessionTime"].dt.total_seconds().to_numpy(dtype=np.float64)
            c_order = np.argsort(ct)
            ct = ct[c_order]
            spd = np.interp(t_act, ct, car_df["Speed"].to_numpy(dtype=np.float64)[c_order])
            gear = np.rint(np.interp(t_act, ct, car_df["nGear"].to_numpy(dtype=np.float64)[c_order])).astype(np.int32)
            thr = np.clip(np.interp(t_act, ct, car_df["Throttle"].to_numpy(dtype=np.float64)[c_order]), 0.0, 100.0)
            raw_brk = car_df["Brake"].to_numpy(dtype=np.float64)[c_order]
            if raw_brk.max(initial=0.0) <= 1.05:
                raw_brk = raw_brk * 100.0
            brk = np.clip(np.interp(t_act, ct, raw_brk), 0.0, 100.0)
            drs_st = _drs_state_vec(np.interp(t_act, ct, car_df["DRS"].to_numpy(dtype=np.float64)[c_order]))
        else:
            spd = np.zeros_like(t_act)
            gear = np.zeros(len(t_act), dtype=np.int32)
            thr = np.zeros_like(t_act)
            brk = np.zeros_like(t_act)
            drs_st = np.zeros(len(t_act), dtype=np.int32)

        # Map lap number, tyre compound, tyre life, and pit stops via lap start times
        d_laps_sorted = d_laps.sort_values("LapNumber")
        lap_starts = []
        lap_nums = []
        lap_tyres = []
        lap_lives = []
        pit_intervals = []

        prev_s = global_t_min
        for _, lrow in d_laps_sorted.iterrows():
            ls = lrow.get("LapStartTime")
            l_end = lrow.get("Time")
            l_dur = lrow.get("LapTime")
            if pd.notna(ls):
                s_val = float(ls.total_seconds())
            elif pd.notna(l_end) and pd.notna(l_dur):
                s_val = float((l_end - l_dur).total_seconds())
            else:
                s_val = prev_s
            prev_s = s_val
            lap_starts.append(s_val)
            lap_nums.append(int(lrow.get("LapNumber") or 1))
            lap_tyres.append(int(get_tyre_compound_int(lrow.get("Compound"))))
            lap_lives.append(int(lrow["TyreLife"]) if pd.notna(lrow.get("TyreLife")) else 1)

            p_in = lrow.get("PitInTime")
            p_out = lrow.get("PitOutTime")
            if pd.notna(p_in):
                pi_s = float(p_in.total_seconds())
                # Look for matching PitOutTime on next lap if not on same row
                po_s = float(p_out.total_seconds()) if pd.notna(p_out) and p_out > p_in else pi_s + 26.0
                pit_intervals.append((pi_s, po_s))
            if pd.notna(p_out) and pit_intervals and pit_intervals[-1][1] == pit_intervals[-1][0] + 26.0:
                po_s = float(p_out.total_seconds())
                if 5.0 < (po_s - pit_intervals[-1][0]) < 90.0:
                    pit_intervals[-1] = (pit_intervals[-1][0], po_s)

        lap_starts_arr = np.array(lap_starts, dtype=np.float64)
        lap_idx = np.clip(np.searchsorted(lap_starts_arr, t_act, side="right") - 1, 0, len(lap_nums) - 1)
        lap_num_vec = np.array(lap_nums, dtype=np.int32)[lap_idx]
        tyre_vec = np.clip(np.array(lap_tyres, dtype=np.int32)[lap_idx], 0, 9)
        life_vec = np.clip(np.array(lap_lives, dtype=np.int32)[lap_idx], 0, 99)

        in_pit_vec = np.zeros(len(t_act), dtype=np.int32)
        for pi_s, po_s in pit_intervals:
            in_pit_vec[(t_act >= pi_s) & (t_act <= po_s)] = 1

        # Monotonic cumulative race distance for accurate live P1..P20 ordering
        step_m = (spd / 3.6) * dt
        cum_m = np.cumsum(step_m)
        progress_m[active, di] = cum_m
        drv_laps_matrix[active, di] = lap_num_vec

        slot = 1 + di
        out[active, slot, 3] = spd.astype(np.float32)
        out[active, slot, 4] = thr.astype(np.float32)
        out[active, slot, 5] = brk.astype(np.float32)
        # Temporarily store lap & gear; position added after cross-driver ranking
        out[active, slot, 6] = (np.clip(lap_num_vec, 0, 999) * 10000 + np.clip(gear, 0, 9)).astype(np.float32)
        out[active, slot, 7] = (
            life_vec * 1000 + tyre_vec * 100 + drs_st * 10 + in_pit_vec
        ).astype(np.float32)

    # Vectorized live standings across all frames: sort by (lap, cumulative_distance)
    composite_score = np.where(
        progress_m > -1e8,
        drv_laps_matrix.astype(np.float64) * (track_len_m * 4.0) + progress_m,
        -1e12,
    )
    order = np.argsort(-composite_score, axis=1)
    ranks = np.empty_like(order, dtype=np.int32)
    rows = np.arange(n_frames)[:, None]
    ranks[rows, order] = np.arange(1, n_drivers + 1)[None, :]

    leader_drv = order[:, 0]
    leader_laps = drv_laps_matrix[np.arange(n_frames), leader_drv]
    out[:, 0, 1] = np.clip(leader_laps, 1, total_laps).astype(np.float32)

    for di in range(n_drivers):
        slot = 1 + di
        valid_mask = np.isfinite(drv_x_dm[:, di])
        out[valid_mask, slot, 6] += (ranks[valid_mask, di] * 100).astype(np.float32)

    # Project all 20 drivers' (x_dm, y_dm) into 3D (worldX, worldY, worldZ) in one C call
    flat_wx, flat_wy, flat_wz = project_xy(drv_x_dm.ravel(), drv_y_dm.ravel())
    wx_mat = flat_wx.reshape(n_frames, n_drivers)
    wy_mat = flat_wy.reshape(n_frames, n_drivers)
    wz_mat = flat_wz.reshape(n_frames, n_drivers)
    out[:, 1:, 0] = wx_mat.astype(np.float32)
    out[:, 1:, 1] = wy_mat.astype(np.float32)
    out[:, 1:, 2] = wz_mat.astype(np.float32)

    # Compute 3D Safety Car position ahead of leader during status == 4
    tx = np.asarray(track_dict["x"], dtype=np.float64)
    ty = np.asarray(track_dict["y"], dtype=np.float64)
    tz = np.asarray(track_dict["z"], dtype=np.float64)
    ref_tree = cKDTree(np.column_stack([tx, tz]))
    offset_pts = max(8, int(round((140.0 / track_len_m) * len(tx))))

    sc_frames = np.where(status_codes == 4.0)[0]
    for fi in sc_frames:
        ld = int(leader_drv[fi])
        lx, lz = wx_mat[fi, ld], wz_mat[fi, ld]
        if np.isfinite(lx) and np.isfinite(lz):
            _, r_idx = ref_tree.query([lx, lz])
            sc_idx = (int(r_idx) + offset_pts) % len(tx)
            out[fi, 0, 2] = float(tx[sc_idx])
            out[fi, 0, 3] = float(ty[sc_idx])
            out[fi, 0, 4] = float(tz[sc_idx])
            out[fi, 0, 5] = 1.0
            out[fi, 0, 6] = 1.0

    # Add flag/SC events for timeline bar
    status_type_map = {"2": "yellow_flag", "4": "safety_car", "5": "red_flag", "6": "vsc", "7": "vsc"}
    for st in formatted_statuses:
        ev_type = status_type_map.get(str(st["status"]))
        if not ev_type:
            continue
        f_start = max(0, int(st["start_time"] * WEB_REPLAY_FPS))
        f_end = int(st["end_time"] * WEB_REPLAY_FPS) if st["end_time"] is not None else min(n_frames, f_start + 120)
        if f_end > 0:
            events.append({
                "type": ev_type,
                "frame": f_start,
                "end_frame": min(n_frames, f_end),
                "label": "",
                "lap": None,
            })

    frame_times = out[:, 0, 0]
    weather_timeline = build_weather_timeline(
        getattr(session, "weather_data", None),
        session_t0_s=global_t_min,
        local_start=_local_session_start(session),
        tyres_at=lambda t: running_tyre_codes(
            out, min(n_frames - 1, int(np.searchsorted(frame_times, t)))
        ),
    )

    return (
        out.astype("<f4").tobytes(),
        n_frames,
        WEB_REPLAY_FPS,
        total_laps,
        formatted_statuses,
        rc_messages,
        weather_timeline,
        events,
    )


def running_tyre_codes(frames: np.ndarray, frame_idx: int) -> np.ndarray:
    """Tyre compound codes of the cars on track in one frame of the packed buffer."""
    driver_slots = frames[frame_idx, 1:, :]
    on_track = np.isfinite(driver_slots[:, 0])
    packed = np.rint(driver_slots[on_track, 7]).astype(np.int64)
    return (packed % 1000) // 100


def _local_session_start(session) -> Optional[pd.Timestamp]:
    """Local wall-clock start of the session, used to tell day from night."""
    try:
        return session.event.get_session_date(session.name, utc=False)
    except (AttributeError, KeyError, ValueError) as exc:
        logger.warning("No local start time for %s; weather assumes daylight: %s", session, exc)
        return None


def _ensure_timing_data(session, year: int, round_number: int, session_type: str) -> None:
    """Raise a readable error when FastF1 loaded no timing data for the session.

    FastF1's Session.load() only logs warnings when data is unavailable (for example a
    session that has not run yet), and reading session.laps then fails with an
    unhelpful DataNotLoadedError.
    """
    try:
        has_laps = not session.laps.empty
    except DataNotLoadedError:
        has_laps = False
    if has_laps:
        return

    event_name = session.event.get("EventName") or f"Round {round_number}"
    label = f"{year} {event_name} ({'Sprint' if session_type == 'S' else 'Race'})"
    start_utc = session.date  # FastF1 gives the session start as naive UTC
    now_utc = pd.Timestamp.now(tz="UTC").tz_localize(None)
    if start_utc is not None and pd.notna(start_utc) and start_utc > now_utc:
        raise RuntimeError(
            f"{label} hasn't taken place yet (starts {start_utc:%d %b %Y %H:%M} UTC). "
            "Its replay becomes available once F1 publishes the timing data after the session."
        )
    raise RuntimeError(
        f"No timing data is available for {label} yet. F1 may not have published it, "
        "or the download failed. Try again later."
    )


def build_web_session_payload(
    year: int,
    round_number: int,
    session_type: str = "R",
    progress_cb: Optional[Callable[[str, int], None]] = None,
) -> tuple[dict, bytes]:
    """Load a FastF1 Race or Sprint session and return (meta_dict, frames_bin_bytes)."""
    def report(stage: str, pct: int):
        if progress_cb:
            progress_cb(stage, pct)

    report("Enabling FastF1 cache...", 5)
    enable_cache()

    report(f"Downloading / loading {year} Round {round_number} ({session_type}) from FastF1...", 20)
    session = load_session(year, round_number, session_type)
    if session is None:
        raise RuntimeError(f"Could not load FastF1 session {year} Round {round_number} ({session_type}).")
    _ensure_timing_data(session, year, round_number, session_type)

    report("Building 3D circuit elevation & DRS zones...", 55)
    fastest_lap = session.laps.pick_fastest()
    if fastest_lap is None:
        raise RuntimeError("No valid reference lap found in session.")
    example_lap = fastest_lap.get_telemetry()

    try:
        circuit_info = session.get_circuit_info()
    except Exception as exc:
        logger.info("Circuit annotations unavailable for %s: %s", session, exc)
        circuit_info = None

    track_dict, project_xy = build_3d_track_geometry(
        example_lap,
        rotation_deg=float(getattr(circuit_info, "rotation", 0.0) or 0.0),
        corners_df=getattr(circuit_info, "corners", None),
    )

    raw_colors = get_driver_colors(session)
    drivers_meta = []
    drv_numbers = []
    for drv_no in session.drivers:
        try:
            info = session.get_driver(drv_no)
            code = str(info.get("Abbreviation") or drv_no)
            drv_numbers.append(str(drv_no))
            drivers_meta.append({
                "code": code,
                "number": str(info.get("DriverNumber") or drv_no),
                "name": str(info.get("FullName") or code),
                "team": str(info.get("TeamName") or ""),
                "color": _rgb_to_hex(raw_colors.get(code, (180, 180, 180))),
            })
        except Exception:
            continue

    report("Vectorizing 20-driver 3D telemetry stream...", 80)
    (
        frames_bin,
        exported_frames,
        effective_fps,
        total_laps,
        track_statuses,
        rc_messages,
        weather_timeline,
        events,
    ) = _build_fast_vectorized_session(
        session=session,
        track_dict=track_dict,
        project_xy=project_xy,
        drivers_meta=drivers_meta,
        drv_numbers=drv_numbers,
    )

    event_name = str(session.event.get("EventName", f"Round {round_number}"))
    location = session.event.get("Location")
    event_date = session.event.get("EventDate")
    date_str = event_date.strftime("%B %d, %Y") if hasattr(event_date, "strftime") else str(event_date or "")

    meta = {
        "session_key": f"{year}_{round_number}_{session_type}",
        "is_demo": False,
        "session_info": {
            "event_name": event_name,
            "circuit_name": _extract_circuit_name(event_name),
            "location": str(location) if pd.notna(location) else "",
            "country": str(session.event.get("Country", "")),
            "year": int(year),
            "round": int(round_number),
            "session_type": session_type,
            "session_label": "Sprint" if session_type == "S" else "Grand Prix Race",
            "date": date_str,
            "total_laps": total_laps,
            "duration_s": round(exported_frames / effective_fps, 2),
        },
        "buffer_format": {
            "floats_per_slot": FLOATS_PER_SLOT,
            "slots_per_frame": 1 + len(drivers_meta),
            "num_frames": exported_frames,
            "fps": effective_fps,
        },
        "drivers": drivers_meta,
        "track": track_dict,
        "track_statuses": track_statuses,
        "race_control_messages": rc_messages,
        "weather_timeline": weather_timeline,
        "events": events,
    }

    report("Ready!", 100)
    return meta, frames_bin


# Scripted demo weather: a sunny start clouds over into drizzle and rain under the
# safety car, then dries out. Columns: t (s), track C, air C, humidity %, wind m/s,
# wind direction deg, raining, share of the field on wet-weather tyres.
_DEMO_WEATHER = (
    (0.0, 44.0, 26.0, 45.0, 1.2, 215.0, False, 0.0),
    (35.0, 33.0, 25.0, 52.0, 3.4, 220.0, False, 0.0),
    (70.0, 29.0, 25.0, 64.0, 4.6, 230.0, False, 0.0),
    (100.0, 27.0, 24.0, 78.0, 6.2, 240.0, True, 0.0),
    (130.0, 25.0, 22.0, 88.0, 7.8, 250.0, True, 0.8),
    (175.0, 24.0, 22.0, 90.0, 6.0, 250.0, True, 0.9),
    (200.0, 26.0, 23.0, 82.0, 3.6, 240.0, False, 0.9),
    (220.0, 33.0, 24.0, 70.0, 2.0, 230.0, False, 0.2),
)


def _demo_weather_timeline() -> list[dict]:
    timeline = []
    for t, track, air, humidity, wind, wind_dir, raining, wet_share in _DEMO_WEATHER:
        timeline.append({
            "t": t,
            "track_temp": track,
            "air_temp": air,
            "humidity": humidity,
            "wind_speed": wind,
            "wind_direction": wind_dir,
            "rain_state": "RAINING" if raining else "DRY",
            "condition": classify_conditions(
                rainfall=raining,
                track_temp=track,
                air_temp=air,
                wind_speed=wind,
                wet_tyre_share=wet_share,
                is_night=False,
            ),
        })
    return timeline


def build_demo_session_payload() -> tuple[dict, bytes]:
    """
    Generate an instant, realistic 3D showcase Grand Prix (undulating circuit
    with elevation climb/descent, 2 DRS zones, 12 corners, 20 F1 cars, and SC)
    so the 3D scene is immediately alive on startup.
    """
    n_pts = TRACK_RESAMPLE_POINTS
    theta = np.linspace(0.0, 2.0 * math.pi, n_pts, endpoint=False)

    r = (
        680.0
        + 210.0 * np.cos(2.0 * theta - 0.4)
        + 135.0 * np.sin(3.0 * theta + 0.8)
        + 75.0 * np.cos(5.0 * theta - 1.1)
        - 45.0 * np.sin(7.0 * theta + 0.3)
    )
    wx = r * np.cos(theta) * 1.18
    wz = -r * np.sin(theta) * 0.78

    wy = (
        18.0
        + 14.0 * np.sin(theta - 0.7)
        + 7.5 * np.cos(2.0 * theta + 0.5)
        + 4.5 * np.sin(3.0 * theta - 1.4)
    )
    wy = wy - wy.min()

    wx = _periodic_smooth(wx, 15)
    wz = _periodic_smooth(wz, 15)
    wy = _periodic_smooth(wy, 25)

    ds = np.sqrt(np.diff(wx, append=wx[0]) ** 2 + np.diff(wz, append=wz[0]) ** 2)
    cum_s = np.concatenate([[0.0], np.cumsum(ds)])
    total_len = float(cum_s[-1])

    dx = np.gradient(wx)
    dz = np.gradient(wz)
    ddx = np.gradient(dx)
    ddz = np.gradient(dz)
    curvature = np.abs(dx * ddz - dz * ddx) / np.maximum((dx ** 2 + dz ** 2) ** 1.5, 1e-3)
    curv_smooth = _periodic_smooth(curvature, 31)
    norm_curv = np.clip(curv_smooth / max(np.percentile(curv_smooth, 92), 1e-4), 0.0, 1.2)
    ref_speed_kph = np.clip(336.0 - 225.0 * (norm_curv ** 0.75), 92.0, 338.0)
    ref_speed_kph = _periodic_smooth(ref_speed_kph, 19)

    drs_zones = [
        {"start_idx": 30, "end_idx": 165},
        {"start_idx": 610, "end_idx": 745},
    ]

    corner_indices = [0, 110, 205, 295, 390, 480, 575, 690, 790, 895, 995, 1095]
    corners = [
        {
            "label": str(i + 1),
            "x": round(float(wx[idx]), 2),
            "y": round(float(wy[idx]), 2),
            "z": round(float(wz[idx]), 2),
        }
        for i, idx in enumerate(corner_indices)
    ]

    demo_roster = [
        ("VER", "1", "Max Verstappen", "Red Bull Racing", "#3671C6", 0),
        ("NOR", "4", "Lando Norris", "McLaren", "#FF8000", 1),
        ("LEC", "16", "Charles Leclerc", "Ferrari", "#E80020", 1),
        ("PIA", "81", "Oscar Piastri", "McLaren", "#FF8000", 0),
        ("HAM", "44", "Lewis Hamilton", "Ferrari", "#E80020", 2),
        ("RUS", "63", "George Russell", "Mercedes", "#27F4D2", 1),
        ("ANT", "12", "Kimi Antonelli", "Mercedes", "#27F4D2", 0),
        ("SAI", "55", "Carlos Sainz", "Williams", "#64C4FF", 1),
        ("ALO", "14", "Fernando Alonso", "Aston Martin", "#229971", 2),
        ("ALB", "23", "Alex Albon", "Williams", "#64C4FF", 0),
        ("GAS", "10", "Pierre Gasly", "Alpine", "#FF87BC", 1),
        ("TSU", "22", "Yuki Tsunoda", "Red Bull Racing", "#3671C6", 1),
        ("HUL", "27", "Nico Hulkenberg", "Kick Sauber", "#52E252", 2),
        ("OCO", "31", "Esteban Ocon", "Haas F1 Team", "#B6BABD", 1),
        ("BEA", "87", "Oliver Bearman", "Haas F1 Team", "#B6BABD", 0),
        ("LAW", "30", "Liam Lawson", "Racing Bulls", "#6692FF", 1),
        ("HAD", "6", "Isack Hadjar", "Racing Bulls", "#6692FF", 0),
        ("STR", "18", "Lance Stroll", "Aston Martin", "#229971", 2),
        ("DOO", "7", "Jack Doohan", "Alpine", "#FF87BC", 0),
        ("BOR", "5", "Gabriel Bortoleto", "Kick Sauber", "#52E252", 1),
    ]

    drivers_meta = [
        {"code": c, "number": num, "name": name, "team": team, "color": col}
        for c, num, name, team, col, _ in demo_roster
    ]
    n_drivers = len(drivers_meta)

    fps = 12.5
    dt = 1.0 / fps
    total_laps = 5
    duration_s = 240.0
    n_frames = int(duration_s * fps)
    slots = 1 + n_drivers
    out = np.full((n_frames, slots, FLOATS_PER_SLOT), np.nan, dtype=np.float32)

    tx = np.gradient(wx)
    tz = np.gradient(wz)
    tnorm = np.maximum(np.sqrt(tx ** 2 + tz ** 2), 1e-6)
    nx = -tz / tnorm
    nz = tx / tnorm

    sc_start, sc_end = 110.0, 155.0
    drv_dist = np.array([-i * 26.0 for i in range(n_drivers)], dtype=np.float64)
    sc_dist = 220.0

    wx_closed = np.append(wx, wx[0])
    wy_closed = np.append(wy, wy[0])
    wz_closed = np.append(wz, wz[0])
    nx_closed = np.append(nx, nx[0])
    nz_closed = np.append(nz, nz[0])
    spd_closed = np.append(ref_speed_kph, ref_speed_kph[0])

    for fi in range(n_frames):
        t = fi * dt
        in_sc = sc_start <= t <= sc_end + 6.0
        status_code = 4.0 if (sc_start <= t <= sc_end) else 1.0

        order = np.argsort(-drv_dist)
        ranks = np.empty(n_drivers, dtype=np.int32)
        ranks[order] = np.arange(1, n_drivers + 1)

        leader_lap = max(1, min(total_laps, int(max(0.0, drv_dist[order[0]]) // total_len) + 1))
        out[fi, 0, 0] = t
        out[fi, 0, 1] = float(leader_lap)
        out[fi, 0, 7] = status_code

        if in_sc:
            leader_s = drv_dist[order[0]] % total_len
            if t < sc_start + 4.0:
                phase = 0.0
                alpha = (t - sc_start) / 4.0
                sc_dist = (leader_s + 140.0) % total_len
            elif t <= sc_end:
                phase = 1.0
                alpha = 1.0
                sc_dist = (leader_s + 120.0) % total_len
            else:
                phase = 2.0
                alpha = max(0.0, 1.0 - (t - sc_end) / 6.0)
                sc_dist = (sc_dist + 68.0 * dt) % total_len
            out[fi, 0, 2] = float(np.interp(sc_dist, cum_s, wx_closed))
            out[fi, 0, 3] = float(np.interp(sc_dist, cum_s, wy_closed))
            out[fi, 0, 4] = float(np.interp(sc_dist, cum_s, wz_closed))
            out[fi, 0, 5] = alpha
            out[fi, 0, 6] = phase
        else:
            out[fi, 0, 5] = 0.0
            out[fi, 0, 6] = 0.0

        for di in range(n_drivers):
            s_mod = drv_dist[di] % total_len
            base_kph = float(np.interp(s_mod, cum_s, spd_closed))
            pace_factor = 1.012 - di * 0.0018 + 0.018 * math.sin(0.045 * t + di * 1.3)

            idx_est = int((s_mod / total_len) * n_pts) % n_pts
            in_drs_zone = any(z["start_idx"] <= idx_est <= z["end_idx"] for z in drs_zones)
            drs_state = 0
            if not in_sc and leader_lap >= 2 and ranks[di] > 1:
                ahead_di = order[ranks[di] - 2]
                gap_m = drv_dist[ahead_di] - drv_dist[di]
                if 0.0 < gap_m < 240.0:
                    drs_state = 2 if in_drs_zone else 1

            if drs_state == 2:
                pace_factor += 0.042
            kph = min(base_kph * 0.62, 205.0) if (sc_start <= t <= sc_end) else base_kph * pace_factor
            lat_offset = 2.6 * math.sin(0.55 * t + di * 2.1) if (drs_state == 2 or t < 18.0) else 0.9 * math.sin(0.18 * t + di)

            px = float(np.interp(s_mod, cum_s, wx_closed) + np.interp(s_mod, cum_s, nx_closed) * lat_offset)
            py = float(np.interp(s_mod, cum_s, wy_closed))
            pz = float(np.interp(s_mod, cum_s, wz_closed) + np.interp(s_mod, cum_s, nz_closed) * lat_offset)

            gear = max(2, min(8, int(round(kph / 41.0))))
            throttle = float(np.clip((kph - 95.0) / 2.1 + 15.0, 0.0, 100.0))
            brake = float(np.clip((185.0 - kph) * 1.25, 0.0, 100.0)) if kph < 175.0 else 0.0
            d_lap = max(1, min(total_laps, int(max(0.0, drv_dist[di]) // total_len) + 1))
            tyre_int = demo_roster[di][5]
            tyre_life = d_lap + 2

            slot = 1 + di
            out[fi, slot, 0] = px
            out[fi, slot, 1] = py
            out[fi, slot, 2] = pz
            out[fi, slot, 3] = kph
            out[fi, slot, 4] = throttle
            out[fi, slot, 5] = brake
            out[fi, slot, 6] = float(d_lap * 10000 + int(ranks[di]) * 100 + gear)
            out[fi, slot, 7] = float(tyre_life * 1000 + tyre_int * 100 + drs_state * 10)

            drv_dist[di] += (kph / 3.6) * dt

    track_statuses = [
        {"status": "1", "start_time": 0.0, "end_time": sc_start},
        {"status": "4", "start_time": sc_start, "end_time": sc_end},
        {"status": "1", "start_time": sc_end, "end_time": duration_s},
    ]
    rc_messages = [
        {"time": 1.0, "category": "Flag", "message": "GREEN LIGHT - PIT EXIT OPEN", "flag": "GREEN"},
        {"time": 55.0, "category": "Drs", "message": "DRS ENABLED", "flag": ""},
        {"time": sc_start, "category": "SafetyCar", "message": "SAFETY CAR DEPLOYED", "flag": "SC"},
        {"time": sc_end - 8.0, "category": "SafetyCar", "message": "SAFETY CAR IN THIS LAP", "flag": "SC"},
        {"time": sc_end, "category": "Flag", "message": "TRACK CLEAR - GREEN FLAG", "flag": "GREEN"},
    ]

    track_dict = {
        "num_points": n_pts,
        "width_m": 14.0,
        "length_m": round(total_len, 1),
        "x": np.round(wx, 2).tolist(),
        "y": np.round(wy, 2).tolist(),
        "z": np.round(wz, 2).tolist(),
        "drs_zones": drs_zones,
        "corners": corners,
        "bounds": {
            "min_x": round(float(wx.min()), 2),
            "max_x": round(float(wx.max()), 2),
            "min_y": round(float(wy.min()), 2),
            "max_y": round(float(wy.max()), 2),
            "min_z": round(float(wz.min()), 2),
            "max_z": round(float(wz.max()), 2),
            "elevation_delta_m": round(float(wy.max() - wy.min()), 2),
        },
    }

    meta = {
        "session_key": "demo",
        "is_demo": True,
        "session_info": {
            "event_name": "Instant 3D Showcase GP (Select any real F1 Race above)",
            "circuit_name": "F1 3D Showcase Circuit",
            "country": "Select Year & Round to load FastF1 Telemetry",
            "year": 2024,
            "round": 1,
            "session_type": "R",
            "session_label": "Demo Showcase",
            "date": "Live 3D Preview",
            "total_laps": total_laps,
            "duration_s": duration_s,
        },
        "buffer_format": {
            "floats_per_slot": FLOATS_PER_SLOT,
            "slots_per_frame": slots,
            "num_frames": n_frames,
            "fps": fps,
        },
        "drivers": drivers_meta,
        "track": track_dict,
        "track_statuses": track_statuses,
        "race_control_messages": rc_messages,
        "weather_timeline": _demo_weather_timeline(),
        "events": [
            {"type": "safety_car", "frame": int(sc_start * fps), "end_frame": int(sc_end * fps), "label": "SC", "lap": 3}
        ],
    }
    return meta, out.astype("<f4").tobytes()
