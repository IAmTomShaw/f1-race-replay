from types import SimpleNamespace

import pandas as pd
import pytest

from src.insights.race_position_chart_window import RacePositionChartWindow
from src.insights.position_summary import position_analysis, position_stats
from src.interfaces.race_replay import F1RaceReplayWindow


def test_official_grid_takes_precedence_over_first_frame():
    session = SimpleNamespace(results=pd.DataFrame([{"Abbreviation": "NOR", "GridPosition": 1}]))
    frames = [{"drivers": {"NOR": {"position": 7, "lap": 1}, "AAA": {"position": 2, "lap": 1}}}]
    positions = F1RaceReplayWindow._compute_lap_positions(frames, session)
    assert [p["position"] for p in positions["NOR"] if p["lap"] == 0] == [1]
    assert position_stats(positions["AAA"], 0)[:4] == (None, 2, None, None)


def test_bad_records_do_not_discard_later_official_positions():
    session = SimpleNamespace(
        results=pd.DataFrame([
            {"Abbreviation": "BAD", "GridPosition": "?", "Laps": "unknown"},
            {"Abbreviation": "AAA", "GridPosition": 4, "Laps": 1},
        ]),
        laps=pd.DataFrame([
            {"Driver": "BAD", "LapNumber": 1, "Position": float("inf")},
            {"Driver": "AAA", "LapNumber": 1, "Position": 2},
        ]),
    )
    entries = F1RaceReplayWindow._compute_lap_positions([], session)["AAA"]
    assert [(e["lap"], e["position"]) for e in entries] == [(0, 4), (1, 2)]


def test_summary_uses_only_visible_laps_and_excludes_grid_from_extremes():
    entries = [{"lap": i, "position": p} for i, p in enumerate((12, 8, 10, 3))]
    assert position_stats(entries[:1], 0) == (12, None, None, None, None, None, 0)
    assert position_stats(entries, 1) == (12, 3, 9, 4, 3, 10, 1)
    assert position_stats(entries[:3], 0) == (12, 10, 2, 4, 8, 10, 0)
    assert position_stats([entries[0], entries[2]], 0)[3] is None
    assert position_stats(entries[1:], 1)[:4] == (None, 3, None, None)


def test_analysis_uses_completed_windows_and_official_stints():
    entries = [{"lap": 0, "position": 6}]
    for lap, pos in enumerate((3, 1, 5, 4, 2), 1):
        entries.append({"lap": lap, "position": pos, "stint": 1 if lap <= 3 else 2})
    assert position_analysis(entries[:1], ())[0] == (None,) * 6
    assert position_analysis(entries[:4], {3})[0][-1] is None
    assert position_analysis(entries[:5], {3})[0][-2:] == (None, -3)
    values, notes = position_analysis(entries, {3, 5})
    assert values == (1, 3, 3, -4, 2, -3)
    assert notes[3] == "Lap 1" and notes[4] == "Lap 3"
    assert "Stint 1" in notes[5] and "Stint 2" in notes[5]
    assert "Pit L5" not in notes[6]


def test_analysis_does_not_bridge_missing_laps_or_estimate_grid_gains():
    entries = [{"lap": 0, "position": 10, "estimated_grid": True},
               {"lap": 1, "position": 2}, {"lap": 3, "position": 1}]
    assert position_analysis(entries, {1})[0] == (1, 1.5, None, None, None, None)


def test_retirement_reverses_on_seek():
    chart = SimpleNamespace(_terminal_times={"ALO": 100.5})
    for time_s, expected in ((100, set()), (100.5, {"ALO"}), (99, set())):
        chart._current_time_s = time_s
        assert RacePositionChartWindow._visible_retirements(chart) == expected


@pytest.mark.parametrize("terminal_time, expected", [(None, 120), (105, 105)])
def test_classified_retirement_uses_event_or_replay_end(terminal_time, expected):
    session = SimpleNamespace(results=pd.DataFrame([{
        "Abbreviation": "RUS", "GridPosition": 7, "Status": "Retired",
        "ClassifiedPosition": "20", "Laps": 1,
    }]))
    frames = [{"t": 120, "drivers": {"RUS": {"lap": 2, "position": 20}}}]
    timing = {"RUS": [{"lap": 2, "is_terminal_lap": True, "terminal_event_time_s": terminal_time}]}
    result = F1RaceReplayWindow._compute_lap_positions(frames, session, timing)
    assert result["RUS"][-1]["retired_at_s"] == expected
    assert all(p["lap"] <= 1 for p in result["RUS"])


def test_no_visibility_from_leader_or_generated_row():
    chart = SimpleNamespace(
        _current_time_s=100, _leader_lap=5,
        _cached_timing_entry_by_code_lap_all={("AAA", 1): {"lap": 1}},
        _timing_entry_completion_visibility_time_s=lambda entry: None,
    )
    visible = RacePositionChartWindow._is_position_entry_visible
    point = {"lap": 1, "position": 10}
    assert not visible(chart, "AAA", point)
    point["visible_at_s"] = 100
    assert visible(chart, "AAA", point)
    chart._cached_timing_entry_by_code_lap_all["AAA", 1]["fastf1_generated"] = True
    assert not visible(chart, "AAA", point)


def test_non_starters_and_generated_laps_do_not_change_positions():
    session = SimpleNamespace(results=pd.DataFrame([
        {"Abbreviation": "DNS", "GridPosition": 1, "Status": "Did not start", "Laps": 0},
        {"Abbreviation": "RET", "GridPosition": 2, "Status": "Retired", "Laps": 1},
        {"Abbreviation": "PIT", "GridPosition": 0, "Status": "Lapped", "Laps": 1},
    ]))
    frames = [
        {"t": lap * 90, "drivers": {
            code: {"lap": lap, "position": i}
            for i, code in enumerate(("DNS", "RET", "PIT"), 1)
        }}
        for lap in (1, 2)
    ]
    positions = F1RaceReplayWindow._compute_lap_positions(frames, session)
    assert len(positions["DNS"]) == 1 and positions["DNS"][0]["dns"]
    assert [p["lap"] for p in positions["RET"]] == [0, 1]
    assert position_stats(positions["PIT"], 0)[:4] == (None, 3, None, None)


@pytest.mark.parametrize("offset, expected", [(0.029, True), (0.041, False), (-19.5, False)])
def test_last_sample_only_covers_one_frame_of_official_race_time(offset, expected):
    point = {"lap": 55, "position": 19}
    timing = {"lap": 55, "replay_line_time_s": 100.095, "replay_end_time_s": 80.465,
              "end_time_s": 3700 + offset}
    results = pd.DataFrame([{"Abbreviation": "PER", "Status": "Finished", "Laps": 55}])
    F1RaceReplayWindow._attach_position_finish_times(
        {"PER": [point]}, {"PER": [timing]}, results, 100, pd.Timedelta(hours=1)
    )
    assert point.get("finish_visible_at_s") == (100 if expected else None)


@pytest.mark.parametrize(
    ("status", "laps", "overrides", "expected"),
    [
        ("Finished", 57, {}, True),
        ("+1 Lap", 57, {}, True),
        ("+2 Laps", 57, {}, True),
        ("Lapped", 57, {}, True),
        ("Accident", 57, {}, False),
        ("Did not start", 0, {}, False),
        ("Finished", float("nan"), {}, False),
        ("Finished", 56, {}, False),
        ("Finished", 57, {"is_terminal_lap": True}, False),
        ("Finished", 57, {"fastf1_generated": True}, False),
        ("Finished", 57, {"replay_line_time_s": 100.02}, False),
        ("Finished", 57, {"replay_end_time_s": 100.05}, False),
        ("Finished", 57, {"replay_end_time_s": None}, False),
        ("Finished", 57, {"replay_line_time_s": 101.0}, False),
    ],
)
def test_position_finish_accepts_only_confirmed_reachable_lap_end(status, laps, overrides, expected):
    point = {"lap": 57, "position": 14}
    timing = {"lap": 57, "replay_end_time_s": 100.023, "replay_line_time_s": 100.086, **overrides}
    results = pd.DataFrame([{"Abbreviation": "BEA", "Status": status, "Laps": laps}])

    F1RaceReplayWindow._attach_position_finish_times(
        {"BEA": [point]}, {"BEA": [timing]}, results, replay_end=100.04
    )

    assert point.get("finish_visible_at_s") == (100.023 if expected else None)


def test_position_finish_visibility_follows_drivers_own_completion_when_seeking():
    point = {"lap": 57, "position": 14, "finish_visible_at_s": 100.023}
    chart = SimpleNamespace()
    for time_s, expected in ((99.0, False), (100.0, False), (100.023, True), (100.04, True), (100.0, False)):
        chart._current_time_s = time_s
        assert RacePositionChartWindow._is_position_entry_visible(chart, "BEA", point) is expected
