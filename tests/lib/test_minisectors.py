import math

import numpy as np
import pytest

from src.lib.minisectors import (
    best_minisectors,
    build_reference,
    compute_driver_minisectors,
    compute_minisectors_from_frames,
    fastest_by_minisector,
    project_onto_reference,
    unwrap_progress,
)

RADIUS = 500.0
LENGTH = 2 * math.pi * RADIUS
FPS = 25


def _circle_reference(points=2000):
    ang = np.linspace(0, 2 * math.pi, points)
    return RADIUS * np.cos(ang), RADIUS * np.sin(ang)


def _drive(speed_fn, duration, start_m=-100.0, lap_offset=0.0):
    """
    Simulate a car going anticlockwise round the circle.

    speed_fn(distance_into_lap_m) -> m/s. Returns t, x, y, lap arrays sampled
    at the replay frame rate. The car starts ``start_m`` metres from the line
    (negative = behind it on the grid).
    """
    t = np.arange(0, duration, 1.0 / FPS)
    s = np.empty_like(t)
    s[0] = start_m
    for i in range(1, t.size):
        s[i] = s[i - 1] + speed_fn(s[i - 1] % LENGTH) / FPS
    ang = s / RADIUS
    lap = np.floor(s / LENGTH) + 1 + lap_offset
    lap = np.maximum(lap, 1)
    return t, RADIUS * np.cos(ang), RADIUS * np.sin(ang), lap


@pytest.fixture(scope="module")
def ref():
    return build_reference(*_circle_reference())


class TestProjection:
    def test_points_on_track_project_to_arc_length(self, ref):
        ang = np.array([0.1, 1.0, 3.0, 6.0])
        along, offset = project_onto_reference(RADIUS * np.cos(ang), RADIUS * np.sin(ang), ref)
        assert np.allclose(along, ang * RADIUS, atol=0.5)
        assert np.all(offset < 1.0)

    def test_offset_measures_distance_from_line(self, ref):
        _, offset = project_onto_reference([RADIUS + 40.0], [0.0], ref)
        assert offset[0] == pytest.approx(40.0, abs=0.5)

    def test_unusable_reference(self):
        assert build_reference([0.0], [0.0]) is None
        assert build_reference([0.0, 0.0], [0.0, 0.0]) is None


class TestUnwrap:
    def test_progress_keeps_counting_across_the_line(self):
        t = np.arange(4) / FPS
        along = np.array([LENGTH - 2.0, LENGTH - 0.5, 1.0, 2.5])
        progress, bad = unwrap_progress(t, along, np.zeros(4), LENGTH)
        assert np.allclose(progress, [LENGTH - 2.0, LENGTH - 0.5, LENGTH + 1.0, LENGTH + 2.5])
        assert not bad.any()

    def test_implausible_jump_is_flagged_and_ignored(self):
        t = np.arange(4) / FPS
        along = np.array([100.0, 103.0, 900.0, 106.0])
        progress, bad = unwrap_progress(t, along, np.zeros(4), LENGTH)
        assert bad.tolist() == [False, False, True, True]
        # Neither the jump out nor the jump back moves the progress.
        assert progress[-1] == pytest.approx(103.0)

    def test_far_from_reference_is_flagged(self):
        t = np.arange(3) / FPS
        _, bad = unwrap_progress(t, np.array([1.0, 2.0, 3.0]), np.array([0.0, 200.0, 0.0]), LENGTH)
        assert bad.tolist() == [False, True, False]


class TestDriverMinisectors:
    def test_constant_speed_gives_equal_minisectors(self, ref):
        speed = 80.0
        t, x, y, lap = _drive(lambda d: speed, duration=3 * LENGTH / speed)
        result = compute_driver_minisectors(t, x, y, lap, ref, count=10)
        expected = (ref["length"] / 10) / speed
        assert set(result) >= {1, 2}
        for lap_no in (1, 2):
            assert all(v == pytest.approx(expected, abs=0.01) for v in result[lap_no])

    def test_position_units_do_not_matter(self, ref):
        # FastF1 X/Y are tenths of a metre; the result must be the same.
        speed = 80.0
        t, x, y, lap = _drive(lambda d: speed, duration=2.5 * LENGTH / speed)
        ref_dm = build_reference(*(c * 10 for c in _circle_reference()))
        in_m = compute_driver_minisectors(t, x, y, lap, ref, count=10)
        in_dm = compute_driver_minisectors(t, x * 10, y * 10, lap, ref_dm, count=10)
        assert in_dm == in_m
        assert None not in in_dm[2]

    def test_minisectors_add_up_to_line_to_line_time(self, ref):
        # Slow in the second half of the lap, fast in the first.
        speed_fn = lambda d: 90.0 if d < LENGTH / 2 else 45.0  # noqa: E731
        t, x, y, lap = _drive(speed_fn, duration=200)
        result = compute_driver_minisectors(t, x, y, lap, ref, count=20)
        lap2 = result[2]
        assert None not in lap2
        expected_lap = (LENGTH / 2) / 90.0 + (LENGTH / 2) / 45.0
        assert sum(lap2) == pytest.approx(expected_lap, abs=0.05)
        assert lap2[0] < lap2[-1]

    def test_partial_final_lap_leaves_blanks(self, ref):
        speed = 80.0
        # Data ends (retirement) a quarter of the way through lap 2.
        t, x, y, lap = _drive(lambda d: speed, duration=(LENGTH * 1.25 + 100) / speed)
        result = compute_driver_minisectors(t, x, y, lap, ref, count=8)
        assert None not in result[1]
        assert result[2][:2] != [None, None]
        assert result[2][-1] is None

    def test_bad_frames_blank_only_their_minisector(self, ref):
        speed = 80.0
        t, x, y, lap = _drive(lambda d: speed, duration=2.2 * LENGTH / speed)
        # Teleport the car across the infield for one frame half way round lap 1.
        i = int((LENGTH * 0.5 + 100) / speed * FPS)
        x = x.copy()
        y = y.copy()
        x[i], y[i] = 0.0, 0.0
        result = compute_driver_minisectors(t, x, y, lap, ref, count=10)
        blanks = [k for k, v in enumerate(result[1]) if v is None]
        assert blanks == [4] or blanks == [5] or blanks == [4, 5]
        assert None not in result[2]

    def test_laps_are_labelled_with_replay_lap_numbers(self, ref):
        speed = 80.0
        t, x, y, lap = _drive(lambda d: speed, duration=3.1 * LENGTH / speed, lap_offset=10)
        result = compute_driver_minisectors(t, x, y, lap, ref, count=5)
        assert min(result) == 11

    def test_cool_down_lap_does_not_overwrite_final_lap(self, ref):
        # Lap numbers stop at 2, but the car keeps driving, slower, after the flag.
        speed_fn = lambda d: 80.0  # noqa: E731
        t, x, y, lap = _drive(speed_fn, duration=3.6 * LENGTH / 80.0)
        lap = np.minimum(lap, 2)
        result = compute_driver_minisectors(t, x, y, lap, ref, count=5)
        assert sorted(result) == [1, 2]
        expected = (ref["length"] / 5) / 80.0
        assert all(v == pytest.approx(expected, abs=0.01) for v in result[2])

    def test_never_reaching_the_line_gives_nothing(self, ref):
        t, x, y, lap = _drive(lambda d: 0.0, duration=5)
        assert compute_driver_minisectors(t, x, y, lap, ref) == {}

    def test_no_reference(self):
        assert compute_driver_minisectors([0, 1], [0, 1], [0, 1], [1, 1], None) == {}


class TestFromFrames:
    def test_builds_per_driver_results(self):
        speeds = {"VER": 82.0, "HAM": 80.0}
        tracks = {
            code: _drive(lambda d, s=s: s, duration=1.5 * LENGTH / 80.0)
            for code, s in speeds.items()
        }
        n = min(v[0].size for v in tracks.values())
        frames = []
        for i in range(n):
            frames.append({
                "t": float(tracks["VER"][0][i]),
                "drivers": {
                    code: {"x": float(v[1][i]), "y": float(v[2][i]), "lap": int(v[3][i])}
                    for code, v in tracks.items()
                },
            })
        result = compute_minisectors_from_frames(frames, *_circle_reference(), count=5)
        assert set(result) == {"VER", "HAM"}
        assert all(v < h for v, h in zip(result["VER"][1], result["HAM"][1]))

    def test_empty(self):
        assert compute_minisectors_from_frames([], *_circle_reference()) == {}


class TestComparisons:
    def test_fastest_by_minisector(self):
        winners = fastest_by_minisector({
            "VER": [10.0, 11.0, None],
            "NOR": [10.5, 10.9, None],
        })
        assert winners == ["VER", "NOR", None]

    def test_fastest_tie_goes_to_first_code(self):
        assert fastest_by_minisector({"VER": [10.0], "ALO": [10.0]}) == ["ALO"]

    def test_fastest_empty(self):
        assert fastest_by_minisector({}) == []

    def test_best_minisectors_skips_excluded_laps(self):
        laps = {
            1: [9.0, 9.0],      # lap 1, excluded
            2: [10.0, None],
            3: [10.2, 11.0],
        }
        assert best_minisectors(laps, exclude_laps=[1]) == [10.0, 11.0]
        assert best_minisectors(laps) == [9.0, 9.0]
        assert best_minisectors({}) == []
