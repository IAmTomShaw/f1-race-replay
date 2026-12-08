import pytest

race_replay = pytest.importorskip("src.interfaces.race_replay")
minisectors_window = pytest.importorskip("src.insights.minisectors_window")


def test_merge_minisectors_joins_times_onto_matching_laps():
    lap_times = {
        "VER": [{"lap": 1, "time_s": 90}, {"lap": 2, "time_s": 180}, {"lap": None}],
        "HAM": [{"lap": 1}],
    }
    # After JSON, lap keys are strings
    minis = {"VER": {"2": [10.0, 11.0]}, "LEC": {"1": [9.0, 9.0]}}
    merged = minisectors_window.merge_minisectors(lap_times, minis)
    assert merged == {"VER": {2: {"lap": 2, "time_s": 180, "minisectors_s": [10.0, 11.0]}}}
    # The lap_times entries themselves are left alone
    assert "minisectors_s" not in lap_times["VER"][1]


def test_merge_minisectors_accepts_int_keys_and_applies_visibility():
    lap_times = {"VER": [{"lap": 1}, {"lap": 2}]}
    minis = {"VER": {1: [1.0], 2: [2.0]}}
    merged = minisectors_window.merge_minisectors(
        lap_times, minis, is_visible=lambda e: e["lap"] < 2
    )
    assert list(merged["VER"]) == [1]


def test_merge_minisectors_before_data_arrives():
    assert minisectors_window.merge_minisectors({"VER": [{"lap": 1}]}, None) == {}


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
