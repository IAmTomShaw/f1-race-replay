#include "weather.hpp"

#include <map>

namespace f1 {
namespace {

constexpr double kFullWindMs = 10;

struct SkyLook {
  const char* title;
  double cloudCover, cloudShade, sunIntensity, hemiIntensity, fogDensity;
  Rgb skyColor;
};
struct RainLook {
  double amount, extraFog, sunScale;
};

const std::map<std::string, SkyLook> kSkies{
    {"clear", {"Sunny", 0, 1.0, 2.2, 0.95, 0.00028, {0.33, 0.62, 0.86}}},
    {"partly_cloudy", {"Partly cloudy", 0.4, 0.92, 1.75, 0.9, 0.0003, {0.42, 0.63, 0.8}}},
    {"cloudy", {"Cloudy", 0.75, 0.78, 1.15, 0.82, 0.00034, {0.45, 0.53, 0.63}}},
    {"overcast", {"Overcast", 1.0, 0.6, 0.8, 0.75, 0.0004, {0.34, 0.4, 0.49}}},
};

const SkyLook& skyLook(const std::string& sky) {
  const auto it = kSkies.find(sky);
  return it == kSkies.end() ? kSkies.at("clear") : it->second;
}

RainLook rainLook(const std::string& rain) {
  if (rain == "drizzle") return {0.35, 0.00008, 0.95};
  if (rain == "rain") return {1, 0.0002, 0.8};
  return {0, 0, 1};
}

bool isNumber(std::optional<double> v) { return v && std::isfinite(*v); }

}  // namespace

const WeatherSample* conditionAt(const std::vector<WeatherSample>& timeline, double t) {
  if (timeline.empty()) return nullptr;
  const WeatherSample* current = &timeline.front();
  for (const WeatherSample& sample : timeline) {
    if (sample.t > t) break;
    current = &sample;
  }
  return current;
}

ConditionText describeConditions(const Condition& c) {
  ConditionText text;
  const bool isRaining = c.rain == "drizzle" || c.rain == "rain";
  if (c.rain == "drizzle") text.title = "Drizzle";
  else if (c.rain == "rain") text.title = "Rain";
  else text.title = c.sky == "clear" && c.isNight ? "Clear night" : skyLook(c.sky).title;
  if (c.wind == "breezy") text.tags.push_back("Breezy");
  if (c.wind == "windy") text.tags.push_back("Windy");
  if (c.track == "wet" && !isRaining) text.tags.push_back("Wet track");
  return text;
}

std::string conditionKey(const Condition& c) {
  return c.sky + "|" + c.rain + "|" + c.wind + "|" + c.track + "|" + (c.isNight ? "night" : "day");
}

Vec3 windVector(std::optional<double> directionDeg, std::optional<double> speedMs) {
  if (!isNumber(directionDeg) || !isNumber(speedMs)) return {};
  const double rad = (*directionDeg * kPi) / 180;
  return {-std::sin(rad) * *speedMs, 0, std::cos(rad) * *speedMs};
}

Atmosphere atmosphereFor(const Condition& c, std::optional<double> windDirectionDeg,
                         std::optional<double> windSpeedMs) {
  const SkyLook& sky = skyLook(c.sky);
  const RainLook rain = rainLook(c.rain);
  const Vec3 wind = windVector(windDirectionDeg, windSpeedMs);
  Atmosphere a;
  a.rainAmount = rain.amount;
  a.cloudCover = sky.cloudCover;
  a.cloudShade = sky.cloudShade;
  a.sunIntensity = sky.sunIntensity * rain.sunScale * (c.isNight ? 0.67 : 1);
  a.hemiIntensity = sky.hemiIntensity * (c.isNight ? 0.68 : 1);
  a.fogDensity = sky.fogDensity + rain.extraFog;
  a.skyColor = c.isNight ? Rgb{0.035, 0.058, 0.12} : sky.skyColor;
  a.daylight = c.isNight ? 0 : 1;
  a.wetness = c.track == "wet" ? 1 : 0;
  a.windX = wind.x;
  a.windZ = wind.z;
  a.windStrength = std::min(1.0, (isNumber(windSpeedMs) ? std::max(0.0, *windSpeedMs) : 0) / kFullWindMs);
  return a;
}

Atmosphere approachAtmosphere(const Atmosphere& from, const Atmosphere& to, double dt, double rate) {
  const double k = 1 - std::exp(-rate * std::max(0.0, dt));
  Atmosphere next = from;
  for (double Atmosphere::*field :
       {&Atmosphere::rainAmount, &Atmosphere::cloudCover, &Atmosphere::cloudShade, &Atmosphere::sunIntensity,
        &Atmosphere::hemiIntensity, &Atmosphere::fogDensity, &Atmosphere::daylight, &Atmosphere::wetness,
        &Atmosphere::windX, &Atmosphere::windZ, &Atmosphere::windStrength}) {
    next.*field = lerp(from.*field, to.*field, k);
  }
  for (int i = 0; i < 3; i++) next.skyColor[i] = lerp(from.skyColor[i], to.skyColor[i], k);
  return next;
}

}  // namespace f1
