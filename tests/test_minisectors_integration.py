import pytest

race_replay = pytest.importorskip("src.interfaces.race_replay")
minisectors_window = pytest.importorskip("src.insights.minisectors_window")


def test_attach_minisectors_adds_times_to_matching_laps():
    lap_times = {
        "VER": [{"lap": 1}, {"lap": 2}, {"lap": None}],
        "HAM": [{"lap": 1}],
    }
    minis = {"VER": {2: [10.0, 11.0]}, "LEC": {1: [9.0, 9.0]}}
    attached = race_replay.F1RaceReplayWindow._attach_minisectors(lap_times, minis)
    assert attached == 1
    assert lap_times["VER"][1]["minisectors_s"] == [10.0, 11.0]
    assert "minisectors_s" not in lap_times["VER"][0]
    assert "minisectors_s" not in lap_times["HAM"][0]


def test_compare_minisectors():
    winners, deltas = minisectors_window.compare_minisectors(
        [10.0, 11.0, None, 9.0],
        [10.5, 10.8, 12.0, 9.0],
    )
    assert winners == ["A", "B", None, "="]
    assert deltas == [0.5, -0.2, None, 0.0]


def test_compare_minisectors_handles_missing_driver():
    winners, deltas = minisectors_window.compare_minisectors([10.0, 11.0], [])
    assert winners == [None, None]
    assert deltas == [None, None]
