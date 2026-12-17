"""
On-track overtakes, counted where the lap chart measures positions: at the
timing line.

The inputs are the replay's ``lap_positions`` (each driver's position every
time they cross the line, lap 0 being the grid), ``lap_times`` (pit and
retirement flags per lap) and ``status_laps`` (safety car, VSC and red flag
periods).

A driver passes another on lap N when they were behind at the end of lap
N - 1 and ahead at the end of lap N. Places that change hands through the
pits, a retirement or a neutralised lap are not passes, so a swap is left out
when either driver was on an in-lap, out-lap or their last lap, or when lap N
ran under a safety car, VSC or red flag. Because positions are only known at
the line, two swaps between the same drivers within one lap cancel out.
"""

# Track status codes that neutralise a lap: safety car, red flag, VSC, VSC ending.
NEUTRALISED = {"4", "5", "6", "7"}


def _completion_time(entry):
    """When the replay reaches the end of this timed lap, or None (as the lap chart does)."""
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


def _timing_by_lap(lap_times):
    return {
        (code, int(entry["lap"])): entry
        for code, entries in (lap_times or {}).items()
        for entry in entries
        if isinstance(entry.get("lap"), (int, float))
    }


def visible_positions(lap_positions, lap_times, now_s):
    """
    Positions each driver has reached by replay time ``now_s``:
    ``{code: {lap: position}}``.

    A lap shows only once the replay has passed the moment that driver
    completed it, as in the Race Position Chart. Lap 0 (the grid) is kept
    unless it was only estimated from the first frame.
    """
    timing = _timing_by_lap(lap_times)
    result = {}
    for code, entries in (lap_positions or {}).items():
        shown = {}
        for entry in entries:
            lap, position = entry.get("lap"), entry.get("position")
            if not isinstance(lap, (int, float)) or not isinstance(position, (int, float)):
                continue
            lap = int(lap)
            if lap <= 0:
                if not entry.get("estimated_grid"):
                    shown[lap] = int(position)
                continue
            if now_s is None:
                continue
            finish_at = entry.get("finish_visible_at_s")
            timing_entry = timing.get((code, lap))
            done_at = _completion_time(timing_entry)
            if isinstance(finish_at, (int, float)):
                visible = now_s >= finish_at
            elif timing_entry and timing_entry.get("fastf1_generated"):
                visible = False
            elif done_at is not None:
                visible = now_s >= done_at
            elif isinstance(entry.get("visible_at_s"), (int, float)):
                visible = now_s >= entry["visible_at_s"]
            else:
                visible = False
            if visible:
                shown[lap] = int(position)
        if shown:
            result[code] = shown
    return result


def _neutralised_laps(status_laps):
    laps = set()
    for period in status_laps or ():
        start, end = period.get("start_lap"), period.get("end_lap")
        if str(period.get("status")) in NEUTRALISED and isinstance(start, int) and isinstance(end, int):
            laps.update(range(start, end + 1))
    return laps


def count_passes(positions, lap_times, status_laps):
    """
    Every on-track pass in ``positions`` (from :func:`visible_positions`), as
    ``(lap, passer, passed)`` tuples in lap order.

    Lap 1 is left out: places gained there are start gains (see :func:`tally`).
    Status periods are in leader laps, so a lapped driver's lap is matched to
    the period with the same number.
    """
    timing = _timing_by_lap(lap_times)
    neutralised = _neutralised_laps(status_laps)

    def counts(code, lap):
        entry = timing.get((code, lap)) or {}
        return not (entry.get("is_pit_affected") or entry.get("is_out_lap") or entry.get("is_terminal_lap"))

    laps = sorted({lap for by_lap in positions.values() for lap in by_lap if lap >= 2})
    passes = []
    for lap in laps:
        if lap in neutralised:
            continue
        cars = [
            code for code, by_lap in positions.items()
            if lap in by_lap and lap - 1 in by_lap and counts(code, lap)
        ]
        for a in cars:
            for b in cars:
                before, after = positions[a], positions[b]
                if before[lap - 1] > after[lap - 1] and before[lap] < after[lap]:
                    passes.append((lap, a, b))
    return passes


def tally(positions, passes):
    """
    Per driver: passes made, times passed, and places gained from the grid to
    the end of lap 1 (None without an official grid slot or a lap 1 position).
    """
    rows = {}
    for code, by_lap in positions.items():
        start = by_lap[0] - by_lap[1] if 0 in by_lap and 1 in by_lap else None
        rows[code] = {"made": 0, "lost": 0, "start": start}
    for _, passer, passed in passes:
        rows[passer]["made"] += 1
        rows[passed]["lost"] += 1
    return rows
