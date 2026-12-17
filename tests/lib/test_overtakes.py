from src.lib.overtakes import count_passes, tally, visible_positions


def _positions(**laps_by_driver):
    """VER=(1, 2, 2) -> {"VER": {0: 1, 1: 2, 2: 2}}: grid, then each lap end."""
    return {code: dict(enumerate(laps)) for code, laps in laps_by_driver.items()}


def _flag(code, lap, **flags):
    return {code: [{"lap": lap, **flags}]}


def test_a_swap_at_the_line_is_one_pass_each_way():
    positions = _positions(VER=(1, 1, 2), NOR=(2, 2, 1))
    passes = count_passes(positions, {}, [])
    assert passes == [(2, "NOR", "VER")]
    rows = tally(positions, passes)
    assert rows["NOR"] == {"made": 1, "lost": 0, "start": 0}
    assert rows["VER"] == {"made": 0, "lost": 1, "start": 0}


def test_places_changed_through_the_pits_are_not_passes():
    positions = _positions(VER=(1, 1, 3, 3), NOR=(2, 2, 1, 1), LEC=(3, 3, 2, 2))
    # VER's in-lap is lap 2.
    assert count_passes(positions, _flag("VER", 2, is_pit_affected=True), []) == []
    # An out-lap counts the same way.
    assert count_passes(positions, _flag("VER", 2, is_out_lap=True), []) == []
    # Without the pit flag, VER dropping two places would read as two passes.
    assert count_passes(positions, {}, []) == [(2, "NOR", "VER"), (2, "LEC", "VER")]


def test_a_retirement_is_not_a_pass_for_the_cars_behind():
    # SAI retires on lap 2: he has no lap 2 position, so NOR and LEC moving up passed nobody.
    positions = _positions(SAI=(1, 1), NOR=(2, 2, 1), LEC=(3, 3, 2))
    assert count_passes(positions, {}, []) == []
    # A retirement lap that still has a position is left out too.
    positions["SAI"][2] = 3
    assert count_passes(positions, _flag("SAI", 2, is_terminal_lap=True), []) == []


def test_no_passes_under_safety_car_but_the_restart_lap_counts():
    positions = _positions(VER=(1, 1, 2, 3), NOR=(2, 2, 1, 1), LEC=(3, 3, 3, 2))
    sc = [{"status": "4", "start_lap": 2, "end_lap": 2}]
    assert count_passes(positions, {}, sc) == [(3, "LEC", "VER")]
    vsc = [{"status": "6", "start_lap": 2, "end_lap": 3}]
    assert count_passes(positions, {}, vsc) == []
    yellow = [{"status": "2", "start_lap": 2, "end_lap": 3}]
    assert len(count_passes(positions, {}, yellow)) == 2


def test_start_gains_need_an_official_grid_slot():
    positions = _positions(VER=(5, 2), NOR=(1, 4))
    rows = tally(positions, count_passes(positions, {}, []))
    assert (rows["VER"]["start"], rows["NOR"]["start"]) == (3, -3)
    estimated = visible_positions({"VER": [{"lap": 0, "position": 5, "estimated_grid": True}]}, {}, 0.0)
    assert estimated == {}


def test_laps_only_show_once_the_driver_has_crossed_the_line():
    lap_positions = {
        "VER": [{"lap": 0, "position": 1}, {"lap": 1, "position": 1}, {"lap": 2, "position": 2}],
        "NOR": [{"lap": 0, "position": 2}, {"lap": 1, "position": 2}, {"lap": 2, "position": 1}],
    }
    lap_times = {
        "VER": [{"lap": 1, "replay_line_time_s": 90.0}, {"lap": 2, "replay_line_time_s": 181.0}],
        "NOR": [{"lap": 1, "replay_line_time_s": 90.5}, {"lap": 2, "replay_line_time_s": 180.0}],
    }
    # NOR is across the line for lap 2, VER is not yet: no pass to show.
    positions = visible_positions(lap_positions, lap_times, 180.5)
    assert positions == {"VER": {0: 1, 1: 1}, "NOR": {0: 2, 1: 2, 2: 1}}
    assert count_passes(positions, lap_times, []) == []
    positions = visible_positions(lap_positions, lap_times, 181.0)
    assert count_passes(positions, lap_times, []) == [(2, "NOR", "VER")]
    # Rewinding hides it again.
    assert count_passes(visible_positions(lap_positions, lap_times, 100.0), lap_times, []) == []


def test_generated_laps_and_laps_without_a_time_stay_hidden():
    lap_positions = {"VER": [{"lap": 1, "position": 1}, {"lap": 2, "position": 1, "visible_at_s": 50.0}]}
    lap_times = {"VER": [{"lap": 1, "replay_line_time_s": 10.0, "fastf1_generated": True}]}
    assert visible_positions(lap_positions, lap_times, 60.0) == {"VER": {2: 1}}
