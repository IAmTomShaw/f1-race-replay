#pragma once
#include <optional>
#include <string>

namespace f1 {

/** A race worth opening at a particular moment, following a particular driver. */
struct RaceScenario {
  std::string name, driver;
  int lap = 1;
};

/** @param sessionType "R" for the race, "S" for the sprint */
std::optional<RaceScenario> scenarioForSession(int year, int round, const std::string& sessionType);

}  // namespace f1
