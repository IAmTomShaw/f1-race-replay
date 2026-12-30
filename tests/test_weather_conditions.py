import numpy as np
import pandas as pd
import pytest

from src.web.weather_conditions import (
    build_weather_timeline,
    classify_conditions,
    is_night_at,
    wet_tyre_share,
)

INTER, WET, SOFT, MEDIUM, HARD = 3, 4, 0, 1, 2


def _classify(**overrides):
    sample = {
        "rainfall": False,
        "track_temp": 40.0,
        "air_temp": 25.0,
        "wind_speed": 1.0,
        "wet_tyre_share": 0.0,
        "is_night": False,
    }
    return classify_conditions(**{**sample, **overrides})


@pytest.mark.parametrize(
    "track_temp, air_temp, expected_sky",
    [
        (40.0, 25.0, "clear"),  # sun heats the asphalt far above the air
        (32.0, 25.0, "partly_cloudy"),
        (27.0, 25.0, "cloudy"),  # no sun on the asphalt
    ],
)
def test_daytime_sky_follows_track_to_air_temperature_gap(track_temp, air_temp, expected_sky):
    assert _classify(track_temp=track_temp, air_temp=air_temp)["sky"] == expected_sky


def test_night_sky_is_clear_because_the_temperature_gap_says_nothing_after_dark():
    # Bahrain and Qatar night races have a gap of 4-5 C under a clear sky
    conditions = _classify(track_temp=28.0, air_temp=24.0, is_night=True)

    assert conditions["sky"] == "clear"
    assert conditions["is_night"] is True


def test_sky_is_clear_when_temperatures_are_missing():
    assert _classify(track_temp=None, air_temp=25.0)["sky"] == "clear"


def test_rain_on_a_field_still_on_slicks_is_drizzle():
    conditions = _classify(rainfall=True, wet_tyre_share=0.1)

    assert conditions["rain"] == "drizzle"
    assert conditions["sky"] == "overcast"
    assert conditions["track"] == "wet"


def test_rain_with_most_of_the_field_on_wet_weather_tyres_is_rain():
    assert _classify(rainfall=True, wet_tyre_share=0.5)["rain"] == "rain"


def test_rain_flag_without_tyre_data_is_treated_as_rain():
    assert _classify(rainfall=True, wet_tyre_share=None)["rain"] == "rain"


def test_track_stays_wet_after_rain_stops_while_the_field_is_on_wet_tyres():
    conditions = _classify(rainfall=False, wet_tyre_share=0.8)

    assert conditions["rain"] == "none"
    assert conditions["track"] == "wet"


def test_dry_conditions():
    conditions = _classify()

    assert conditions == {
        "sky": "clear",
        "rain": "none",
        "wind": "calm",
        "track": "dry",
        "is_night": False,
    }


@pytest.mark.parametrize(
    "wind_speed, expected",
    [(None, "calm"), (0.0, "calm"), (2.9, "calm"), (3.0, "breezy"), (5.4, "breezy"), (5.5, "windy"), (12.0, "windy")],
)
def test_wind_levels_in_metres_per_second(wind_speed, expected):
    assert _classify(wind_speed=wind_speed)["wind"] == expected


def test_wet_tyre_share_counts_intermediates_and_wets():
    assert wet_tyre_share([INTER, WET, SOFT, MEDIUM]) == pytest.approx(0.5)
    assert wet_tyre_share(np.array([HARD, HARD])) == 0.0


def test_wet_tyre_share_is_none_without_running_cars():
    assert wet_tyre_share([]) is None


@pytest.mark.parametrize(
    "local_start, offset_s, expected",
    [
        ("2024-03-02 18:00:00+03:00", 0.0, True),  # Bahrain, under lights
        ("2026-03-08 15:00:00+11:00", 5400.0, False),  # Melbourne afternoon
        ("2026-12-06 17:00:00+04:00", 0.0, False),  # Abu Dhabi starts before dark...
        ("2026-12-06 17:00:00+04:00", 3600.0, True),  # ...and finishes at night
        ("2026-11-22 22:00:00-08:00", 7200.0, True),  # Las Vegas, past midnight
    ],
)
def test_is_night_at_uses_local_time_of_day(local_start, offset_s, expected):
    assert is_night_at(pd.Timestamp(local_start), offset_s) is expected


def test_is_night_at_without_a_local_start_time_assumes_daytime():
    assert is_night_at(None, 0.0) is False


def _weather_df(rows):
    return pd.DataFrame(
        [
            {
                "Time": pd.Timedelta(seconds=t),
                "AirTemp": 20.0,
                "Humidity": 70.0,
                "Pressure": 1010.0,
                "Rainfall": rain,
                "TrackTemp": 23.0,
                "WindDirection": 200,
                "WindSpeed": wind,
            }
            for t, rain, wind in rows
        ]
    )


def test_build_weather_timeline_adds_conditions_relative_to_the_session_start():
    weather = _weather_df([(980.0, False, 1.0), (1000.0, False, 6.0), (1060.0, True, 2.0), (1120.0, np.nan, 2.0)])
    tyres_by_time = {0.0: [SOFT, MEDIUM], 60.0: [INTER, INTER], 120.0: [INTER, SOFT]}

    timeline = build_weather_timeline(
        weather,
        session_t0_s=1000.0,
        local_start=pd.Timestamp("2026-03-08 15:00:00+11:00"),
        tyres_at=lambda t: tyres_by_time[t],
    )

    # The sample 20 s before the start is dropped; the rest are timed from the start
    assert [s["t"] for s in timeline] == [0.0, 60.0, 120.0]
    assert timeline[0]["wind_speed"] == 6.0
    assert timeline[0]["condition"]["wind"] == "windy"
    assert timeline[0]["condition"]["sky"] == "cloudy"  # 3 C gap in daylight
    assert timeline[1]["rain_state"] == "RAINING"
    assert timeline[1]["condition"]["rain"] == "rain"
    # A missing rain reading is not rain; the field on inters keeps the track wet
    assert timeline[2]["rain_state"] == "DRY"
    assert timeline[2]["condition"]["rain"] == "none"
    assert timeline[2]["condition"]["track"] == "wet"


def test_build_weather_timeline_without_weather_data_is_empty():
    assert build_weather_timeline(None, 0.0, None, lambda t: []) == []
    assert build_weather_timeline(pd.DataFrame(), 0.0, None, lambda t: []) == []
