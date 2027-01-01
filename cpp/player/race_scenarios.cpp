#include "race_scenarios.hpp"

#include <map>
#include <tuple>

namespace f1 {

std::optional<RaceScenario> scenarioForSession(int year, int round, const std::string& sessionType) {
  static const std::map<std::tuple<int, int, std::string>, RaceScenario> kScenarios{
      {{2024, 1, "R"}, {"Bahrain · Desert night race", "VER", 1}},
      {{2024, 8, "R"}, {"Monaco · Street circuit", "LEC", 1}},
      {{2024, 16, "R"}, {"Monza · High-speed finish", "LEC", 47}},
      {{2024, 21, "R"}, {"Interlagos · Wet-weather race", "VER", 29}},
  };
  const auto it = kScenarios.find({year, round, sessionType});
  return it == kScenarios.end() ? std::nullopt : std::optional(it->second);
}

}  // namespace f1
