"""Turns FastF1 weather samples into the conditions the web replay draws.

FastF1 reports rain only as a yes/no flag and has no cloud cover, so two conditions
are inferred from other data:

- Rain or drizzle: once at least half the running cars are on intermediate or wet
  tyres, it is raining hard enough for teams to react, so it counts as rain. Rain
  falling on a field still on slicks counts as drizzle.
- Cloud cover, in daylight only: sunshine heats the asphalt well above the air
  temperature, and under cloud the gap shrinks. After dark the gap says nothing
  about cloud, so the sky is reported clear unless it rains.
"""

from collections.abc import Callable, Iterable

import numpy as np
import pandas as pd

SKY_CLEAR = "clear"
SKY_PARTLY_CLOUDY = "partly_cloudy"
SKY_CLOUDY = "cloudy"
SKY_OVERCAST = "overcast"

RAIN_NONE = "none"
RAIN_DRIZZLE = "drizzle"
RAIN_HEAVY = "rain"

WIND_CALM = "calm"
WIND_BREEZY = "breezy"
WIND_WINDY = "windy"

TRACK_DRY = "dry"
TRACK_WET = "wet"

# Track-minus-air temperature gaps (C). Sunny afternoons run 10-25 C, overcast ones a few.
SUNNY_TRACK_AIR_GAP_C = 10.0
PARTLY_SUNNY_TRACK_AIR_GAP_C = 5.0

# FastF1 wind speed is in m/s. 5.5 m/s is Beaufort 4, a "moderate breeze".
BREEZY_WIND_MS = 3.0
WINDY_WIND_MS = 5.5

# Share of running cars on intermediates or wets that marks proper rain or a wet track
WET_FIELD_SHARE = 0.5
WET_WEATHER_TYRES = (3, 4)  # INTERMEDIATE, WET in src.lib.tyres

# Local hours treated as dark: night races start at 18:00 or later
NIGHT_FROM_HOUR = 18.0
NIGHT_UNTIL_HOUR = 6.0

# Weather samples taken shortly before the start still describe the start
PRE_START_WINDOW_S = 10.0


def build_weather_timeline(
    weather_df: pd.DataFrame | None,
    session_t0_s: float,
    local_start: pd.Timestamp | None,
    tyres_at: Callable[[float], Iterable[int]],
) -> list[dict]:
    """Weather samples timed from the replay start, each with its classified conditions.

    session_t0_s is the session time (s) at which the replay starts, local_start the
    local wall-clock start of the session, and tyres_at(t) gives the tyre codes of the
    cars running t seconds into the replay.
    """
    if weather_df is None or weather_df.empty:
        return []
    timeline = []
    for row in weather_df.to_dict("records"):
        offset_s = float(row["Time"].total_seconds()) - session_t0_s
        if offset_s < -PRE_START_WINDOW_S:
            continue
        t = round(max(0.0, offset_s), 1)
        rainfall = _reading(row, "Rainfall") is not None and bool(row["Rainfall"])
        sample = {
            "t": t,
            "track_temp": _reading(row, "TrackTemp"),
            "air_temp": _reading(row, "AirTemp"),
            "humidity": _reading(row, "Humidity"),
            "wind_speed": _reading(row, "WindSpeed"),
            "wind_direction": _reading(row, "WindDirection"),
            "rain_state": "RAINING" if rainfall else "DRY",
        }
        sample["condition"] = classify_conditions(
            rainfall=rainfall,
            track_temp=sample["track_temp"],
            air_temp=sample["air_temp"],
            wind_speed=sample["wind_speed"],
            wet_tyre_share=wet_tyre_share(tyres_at(t)),
            is_night=is_night_at(local_start, t),
        )
        timeline.append(sample)
    return timeline


def classify_conditions(
    *,
    rainfall: bool,
    track_temp: float | None,
    air_temp: float | None,
    wind_speed: float | None,
    wet_tyre_share: float | None,
    is_night: bool,
) -> dict:
    """Classify one weather sample into sky, rain, wind and track-surface levels."""
    rain = _rain_level(rainfall, wet_tyre_share)
    field_on_wets = wet_tyre_share is not None and wet_tyre_share >= WET_FIELD_SHARE
    return {
        "sky": _sky_level(rain, track_temp, air_temp, is_night),
        "rain": rain,
        "wind": _wind_level(wind_speed),
        "track": TRACK_WET if rain != RAIN_NONE or field_on_wets else TRACK_DRY,
        "is_night": bool(is_night),
    }


def wet_tyre_share(tyre_codes: Iterable[int]) -> float | None:
    """Share of cars on intermediate or wet tyres, or None when no car is running."""
    codes = np.asarray(list(tyre_codes), dtype=np.int64)
    if codes.size == 0:
        return None
    return float(np.isin(codes, WET_WEATHER_TYRES).mean())


def is_night_at(local_start: pd.Timestamp | None, offset_s: float) -> bool:
    """Whether it is dark at the circuit offset_s seconds after the local session start."""
    if local_start is None or pd.isna(local_start):
        return False
    local_time = local_start + pd.Timedelta(seconds=offset_s)
    hour = local_time.hour + local_time.minute / 60.0
    return hour >= NIGHT_FROM_HOUR or hour < NIGHT_UNTIL_HOUR


def _reading(row: dict, column: str) -> float | None:
    value = row.get(column)
    return float(value) if value is not None and pd.notna(value) else None


def _rain_level(rainfall: bool, share: float | None) -> str:
    if not rainfall:
        return RAIN_NONE
    if share is not None and share < WET_FIELD_SHARE:
        return RAIN_DRIZZLE
    return RAIN_HEAVY


def _sky_level(rain: str, track_temp: float | None, air_temp: float | None, is_night: bool) -> str:
    if rain != RAIN_NONE:
        return SKY_OVERCAST
    if is_night or track_temp is None or air_temp is None:
        return SKY_CLEAR
    gap = track_temp - air_temp
    if gap >= SUNNY_TRACK_AIR_GAP_C:
        return SKY_CLEAR
    if gap >= PARTLY_SUNNY_TRACK_AIR_GAP_C:
        return SKY_PARTLY_CLOUDY
    return SKY_CLOUDY


def _wind_level(wind_speed: float | None) -> str:
    if wind_speed is None or wind_speed < BREEZY_WIND_MS:
        return WIND_CALM
    if wind_speed < WINDY_WIND_MS:
        return WIND_BREEZY
    return WIND_WINDY
