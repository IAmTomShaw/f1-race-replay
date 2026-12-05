import gzip
import json
import os
import pickle

import numpy as np

from src import f1_data


def test_cache_path_sanitizes_session_name_and_uses_settings(tmp_path, monkeypatch):
    class FakeSettings:
        computed_data_location = str(tmp_path / "custom_cache")

    monkeypatch.setattr(f1_data, "get_settings", lambda: FakeSettings())
    path = f1_data._computed_telemetry_cache_path(
        "2024 Season Round 1: Bahrain/../../Grand Prix", "race"
    )
    assert os.path.dirname(path) == str(tmp_path / "custom_cache")
    filename = os.path.basename(path)
    assert filename.endswith("_race_telemetry.json.gz")
    assert ":" not in filename
    assert "/" not in filename
    assert "\\" not in filename
    assert ".." not in filename


def test_save_and_load_telemetry_cache_round_trip(tmp_path):
    cache_file = str(tmp_path / "sub" / "session_race_telemetry.json.gz")
    payload = {
        "frames": [{"frame_index": np.int64(1), "t": np.float64(0.04)}],
        "driver_colors": {"VER": [54, 113, 198]},
        "track_statuses": [],
        "race_control_messages": [],
        "total_laps": np.int64(57),
        "max_tyre_life": {"1": 30},
    }
    f1_data._save_telemetry_cache(cache_file, payload)
    assert os.path.exists(cache_file)

    loaded = f1_data._load_telemetry_cache(cache_file)
    assert loaded == {
        "frames": [{"frame_index": 1, "t": 0.04}],
        "driver_colors": {"VER": [54, 113, 198]},
        "track_statuses": [],
        "race_control_messages": [],
        "total_laps": 57,
        "max_tyre_life": {"1": 30},
    }


def test_corrupt_or_pickle_cache_file_is_never_executed(tmp_path):
    cache_file = str(tmp_path / "bad_race_telemetry.json.gz")
    executed = []

    class Exploit:
        def __reduce__(self):
            executed.append(True)
            return (eval, ("1+1",))

    with open(cache_file, "wb") as f:
        pickle.dump(Exploit(), f)

    assert f1_data._load_telemetry_cache(cache_file) is None

    with gzip.open(cache_file, "wt", encoding="utf-8") as f:
        f.write("{not valid json")
    assert f1_data._load_telemetry_cache(cache_file) is None


def test_get_race_telemetry_restores_tuples_and_int_keys_from_cache(tmp_path, monkeypatch):
    class FakeSettings:
        computed_data_location = str(tmp_path)

    monkeypatch.setattr(f1_data, "get_settings", lambda: FakeSettings())
    monkeypatch.setattr(f1_data.sys, "argv", ["main.py"])

    session_name = "2025 Round 1: Australia"
    cache_path = f1_data._computed_telemetry_cache_path(session_name, "race")
    f1_data._save_telemetry_cache(
        cache_path,
        {
            "frames": [{"frame_index": 0}],
            "driver_colors": {"NOR": [255, 128, 0]},
            "track_statuses": [],
            "race_control_messages": [],
            "total_laps": 58,
            "max_tyre_life": {1: 25, 2: 35},
        },
    )

    result = f1_data.get_race_telemetry(session_name, session_type="R")
    assert result["driver_colors"]["NOR"] == (255, 128, 0)
    assert isinstance(result["driver_colors"]["NOR"], tuple)
    assert result["max_tyre_life"] == {1: 25, 2: 35}


def test_get_quali_telemetry_restores_color_tuples_from_cache(tmp_path, monkeypatch):
    class FakeSettings:
        computed_data_location = str(tmp_path)

    monkeypatch.setattr(f1_data, "get_settings", lambda: FakeSettings())
    monkeypatch.setattr(f1_data.sys, "argv", ["main.py"])

    session_name = "2025 Round 1: Australia"
    cache_path = f1_data._computed_telemetry_cache_path(session_name, "quali")
    f1_data._save_telemetry_cache(
        cache_path,
        {
            "results": [{"code": "NOR", "color": [255, 128, 0]}],
            "telemetry": {},
            "max_speed": 330.0,
            "min_speed": 60.0,
        },
    )

    result = f1_data.get_quali_telemetry(session_name, session_type="Q")
    assert result["results"][0]["color"] == (255, 128, 0)
    assert isinstance(result["results"][0]["color"], tuple)
