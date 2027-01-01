#pragma once
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "math.hpp"

namespace f1 {

using Rgb = std::array<double, 3>;

/** Conditions as classified by the server (src/web/weather_conditions.py). */
struct Condition {
  std::string sky = "clear", rain = "none", wind = "calm", track = "dry";
  bool isNight = false;
};

struct WeatherSample {
  double t = 0;
  Condition condition;
  std::optional<double> trackTemp, airTemp, humidity, windSpeed, windDirection;
};

/** What the 3D scene eases toward. Sky colour is sRGB. */
struct Atmosphere {
  double rainAmount = 0, cloudCover = 0, cloudShade = 1, sunIntensity = 2.2, hemiIntensity = 0.95;
  double fogDensity = 0.00028;
  Rgb skyColor{0.33, 0.62, 0.86};
  double daylight = 1, wetness = 0, windX = 0, windZ = 0, windStrength = 0;
};

struct ConditionText {
  std::string title;
  std::vector<std::string> tags;
};

/** The latest sample at or before t, or nullptr when there are none. */
const WeatherSample* conditionAt(const std::vector<WeatherSample>& timeline, double t);
ConditionText describeConditions(const Condition& condition);
std::string conditionKey(const Condition& condition);
/** Where the wind blows to, in scene axes. The direction is where it comes from; north is -Z. */
Vec3 windVector(std::optional<double> directionDeg, std::optional<double> speedMs);
Atmosphere atmosphereFor(const Condition& condition, std::optional<double> windDirectionDeg,
                         std::optional<double> windSpeedMs);
Atmosphere approachAtmosphere(const Atmosphere& current, const Atmosphere& target, double dt, double rate = 0.9);

}  // namespace f1
