import numpy as np
import pandas as pd

from src.f1_data import _process_single_driver


class _FakeLap:
    def __init__(self, lap_number, t_start, distances):
        self.LapNumber = lap_number
        self.Compound = "SOFT"
        self.TyreLife = lap_number
        self._tel = pd.DataFrame(
            {
                "SessionTime": pd.to_timedelta(
                    [t_start + i * 10 for i in range(len(distances))], unit="s"
                ),
                "X": np.zeros(len(distances)),
                "Y": np.zeros(len(distances)),
                "Distance": np.array(distances, dtype=float),
                "RelativeDistance": np.linspace(0.0, 1.0, len(distances)),
                "Speed": np.full(len(distances), 200.0),
                "nGear": np.full(len(distances), 5),
                "DRS": np.zeros(len(distances), dtype=int),
                "Throttle": np.full(len(distances), 100.0),
                "Brake": np.zeros(len(distances), dtype=float),
            }
        )

    def get_telemetry(self):
        return self._tel


class _FakeLaps:
    empty = False
    LapNumber = pd.Series([1, 2])

    def __init__(self, laps):
        self._laps = laps

    def iterlaps(self):
        for idx, lap in enumerate(self._laps):
            yield idx, lap


class _FakeSession:
    def __init__(self, laps):
        self._laps = laps

    @property
    def laps(self):
        return self

    def pick_drivers(self, driver_no):
        return _FakeLaps(self._laps)


def test_process_single_driver_accumulates_distance_across_laps():
    lap1 = _FakeLap(1, 0, [0.0, 2500.0, 5000.0])
    lap2 = _FakeLap(2, 30, [0.0, 2500.0, 5000.0])
    result = _process_single_driver(("1", _FakeSession([lap1, lap2]), "VER"))

    assert result is not None
    assert np.allclose(
        result["data"]["dist"],
        [0.0, 2500.0, 5000.0, 5000.0, 7500.0, 10000.0],
    )
