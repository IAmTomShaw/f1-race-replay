"""
Helpers for minisector timing.

A lap is split into ``count`` equal slices of the reference lap's length.
Each car's x/y position is projected onto the reference lap (the same
nearest-point idea ``F1RaceReplayWindow._project_to_reference`` uses), the
projected distance is unwrapped across the start/finish line into one
continuous "progress" value, and the time the car reaches every slice
boundary is interpolated from the replay frames.

Boundaries are physical points on the track, so minisector N means the same
stretch of tarmac for every driver and every lap.

Everything here is pure numpy/scipy with no Qt or I/O, so it is easy to test.
"""

import numpy as np
from scipy.spatial import cKDTree

DEFAULT_MINISECTOR_COUNT = 25

# Limits for spotting untrustworthy frames. Position units differ between
# sources (FastF1 X/Y are tenths of a metre), so the limits are fractions of
# the reference lap length rather than metres. For a 5 km lap they work out
# to: 80 m away from the reference line (a telemetry gap being interpolated
# across the infield, bad position data), 125 m/s top speed, and 15 m of
# projection jitter per frame.
MAX_OFFSET_FRACTION = 0.016
MAX_SPEED_FRACTION_PER_S = 0.025
STEP_SLACK_FRACTION = 0.003


def build_reference(ref_xs, ref_ys):
    """
    Precompute what projection needs from a reference lap polyline.

    Returns a dict with the point arrays, cumulative distance, total length
    and a KD-tree, or None if the reference is unusable.
    """
    xs = np.asarray(ref_xs, dtype=float)
    ys = np.asarray(ref_ys, dtype=float)
    if xs.size < 2 or xs.size != ys.size:
        return None
    seg = np.hypot(np.diff(xs), np.diff(ys))
    cumdist = np.concatenate(([0.0], np.cumsum(seg)))
    length = float(cumdist[-1])
    if length <= 0:
        return None
    return {
        "xs": xs,
        "ys": ys,
        "cumdist": cumdist,
        "length": length,
        "tree": cKDTree(np.column_stack((xs, ys))),
    }


def project_onto_reference(xs, ys, ref):
    """
    Vectorised projection of points onto the reference lap.

    Returns (distance_along, offset), in the same units as the input: how far
    along the reference lap each point is, and how far it is from the line.
    """
    pts = np.column_stack((np.asarray(xs, dtype=float), np.asarray(ys, dtype=float)))
    offset, idx = ref["tree"].query(pts, workers=-1)
    idx = np.minimum(idx, ref["xs"].size - 2)

    x1, y1 = ref["xs"][idx], ref["ys"][idx]
    vx = ref["xs"][idx + 1] - x1
    vy = ref["ys"][idx + 1] - y1
    seg_len2 = vx * vx + vy * vy
    with np.errstate(invalid="ignore", divide="ignore"):
        frac = ((pts[:, 0] - x1) * vx + (pts[:, 1] - y1) * vy) / seg_len2
    frac = np.where(seg_len2 > 0, np.clip(frac, 0.0, 1.0), 0.0)
    along = ref["cumdist"][idx] + frac * np.sqrt(seg_len2)
    return along, offset


def unwrap_progress(t, along, offset, track_length):
    """
    Turn per-frame lap distance (which drops back to ~0 at the line) into a
    continuous progress value, and flag frames that can't be trusted.

    Returns (progress, bad) where ``bad[i]`` marks a frame that is far off
    the reference line or whose projected position jumped implausibly since
    the previous frame.
    """
    t = np.asarray(t, dtype=float)
    along = np.asarray(along, dtype=float)
    n = along.size
    bad = np.asarray(offset, dtype=float) > MAX_OFFSET_FRACTION * track_length
    if n == 0:
        return along.copy(), bad

    half = track_length / 2.0
    raw_step = np.diff(along)
    # Shortest signed step around the loop, so crossing the line is +few m.
    step = (raw_step + half) % track_length - half
    dt = np.diff(t)
    slack = STEP_SLACK_FRACTION * track_length
    max_speed = MAX_SPEED_FRACTION_PER_S * track_length
    too_far = (step > max_speed * np.maximum(dt, 0.0) + slack) | (step < -slack)
    bad[1:] |= too_far
    # Don't let a bad jump shift every later frame.
    step = np.where(too_far, 0.0, step)

    progress = np.empty(n)
    progress[0] = along[0]
    progress[1:] = along[0] + np.cumsum(step)
    return progress, bad


def _crossing_times(t, progress, targets):
    """Interpolated time at which monotone progress first reaches each target."""
    mono = np.maximum.accumulate(progress)
    idx = np.searchsorted(mono, targets, side="left")
    out = np.full(len(targets), np.nan)
    ok = (idx > 0) & (idx < mono.size)
    i = idx[ok]
    p0, p1 = mono[i - 1], mono[i]
    t0, t1 = t[i - 1], t[i]
    with np.errstate(invalid="ignore", divide="ignore"):
        w = np.where(p1 > p0, (targets[ok] - p0) / (p1 - p0), 0.0)
    out[ok] = t0 + w * (t1 - t0)
    return out, idx


def compute_driver_minisectors(t, xs, ys, laps, ref, count=DEFAULT_MINISECTOR_COUNT):
    """
    Minisector times for one driver.

    Args:
        t, xs, ys, laps: per-frame session time, position and lap number.
        ref: output of ``build_reference``.
        count: minisectors per lap.

    Returns:
        {lap_number: [seconds or None] * count}. A lap is the stretch between
        two start/finish line crossings, labelled with the lap number the
        car is on halfway through it. A minisector is None when the car never
        completed it or when any frame inside it is untrustworthy.
    """
    if ref is None:
        return {}
    t = np.asarray(t, dtype=float)
    laps = np.asarray(laps)
    if t.size < 2:
        return {}

    length = ref["length"]
    along, offset = project_onto_reference(xs, ys, ref)
    progress, bad = unwrap_progress(t, along, offset, length)

    first_line = np.ceil(progress[0] / length) * length
    last = float(np.max(progress))
    if last <= first_line:
        return {}

    slice_len = length / count
    n_bounds = int(np.floor((last - first_line) / slice_len + 1e-9)) + 1
    bounds = first_line + slice_len * np.arange(n_bounds)
    times, idx = _crossing_times(t, progress, bounds)

    # Prefix count of bad frames to test "any bad frame in (a, b]" quickly.
    bad_prefix = np.concatenate(([0], np.cumsum(bad)))

    result = {}
    row = None
    for k in range(n_bounds - 1):
        mini = k % count
        if mini == 0:
            # Label the lap by the lap number halfway round it. If that label
            # is already taken (e.g. the cool-down lap after the flag still
            # reports the final lap number) keep the first one.
            mid_k = min(k + count // 2, n_bounds - 1)
            mid_i = min(max(int(idx[mid_k]), 0), laps.size - 1)
            label = int(round(float(laps[mid_i])))
            row = [None] * count
            if label not in result:
                result[label] = row
        t0, t1 = times[k], times[k + 1]
        if np.isnan(t0) or np.isnan(t1) or t1 <= t0:
            continue
        # Frames used for this minisector: from just before its start crossing
        # to the frame that closes its end crossing.
        lo = max(int(idx[k]) - 1, 0)
        hi = min(int(idx[k + 1]) + 1, bad.size)
        if bad_prefix[hi] - bad_prefix[lo] > 0:
            continue
        row[mini] = round(float(t1 - t0), 3)
    return result


def compute_minisectors_from_frames(frames, ref_xs, ref_ys, count=DEFAULT_MINISECTOR_COUNT):
    """
    Minisector times for every driver from replay frames.

    Returns {driver_code: {lap_number: [seconds or None] * count}}.
    """
    ref = build_reference(ref_xs, ref_ys)
    if ref is None or not frames:
        return {}

    frames = [f for f in frames if f.get("t") is not None]
    if not frames:
        return {}
    t_all = np.fromiter((f["t"] for f in frames), dtype=float, count=len(frames))
    codes = set()
    for f in frames:
        codes.update(f.get("drivers", {}).keys())

    result = {}
    for code in sorted(codes):
        # A race has ~150k frames, so gather each column in one pass rather
        # than appending per frame.
        rows = [f["drivers"].get(code) for f in frames]
        keep = np.fromiter((r is not None for r in rows), dtype=bool, count=len(rows))
        rows = [r for r in rows if r is not None]
        xs = np.fromiter((r.get("x", 0.0) for r in rows), dtype=float, count=len(rows))
        ys = np.fromiter((r.get("y", 0.0) for r in rows), dtype=float, count=len(rows))
        laps = np.fromiter((r.get("lap", 0) for r in rows), dtype=float, count=len(rows))
        result[code] = compute_driver_minisectors(t_all[keep], xs, ys, laps, ref, count)
    return result


def fastest_by_minisector(times_by_code):
    """
    For each minisector index, the driver with the lowest time.

    Args:
        times_by_code: {driver_code: [seconds or None] * count}

    Returns a list of driver codes (None where nobody has a time). Ties go to
    the code that sorts first, so the result is deterministic.
    """
    if not times_by_code:
        return []
    count = max(len(v) for v in times_by_code.values())
    winners = []
    for i in range(count):
        best_code, best = None, None
        for code in sorted(times_by_code):
            vals = times_by_code[code]
            v = vals[i] if i < len(vals) else None
            if v is None:
                continue
            if best is None or v < best:
                best_code, best = code, v
        winners.append(best_code)
    return winners


def best_minisectors(laps_by_number, exclude_laps=()):
    """
    A driver's best time in each minisector across the given laps.

    Args:
        laps_by_number: {lap_number: [seconds or None] * count}
        exclude_laps: lap numbers to ignore (pit in/out laps, lap 1, ...).

    Returns a list of seconds or None, one per minisector.
    """
    skip = set(exclude_laps)
    rows = [v for lap, v in laps_by_number.items() if lap not in skip]
    if not rows:
        return []
    count = max(len(r) for r in rows)
    best = []
    for i in range(count):
        vals = [r[i] for r in rows if i < len(r) and r[i] is not None]
        best.append(min(vals) if vals else None)
    return best
