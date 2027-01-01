#pragma once

#include <nlohmann/json_fwd.hpp>
#include <span>
#include <string>

namespace f1 {

// Reuse the showcase roster, weather and timing format. Generate a new trajectory
// from the circuit, without needing a recorded session or a Python spline library.
void buildCircuitReplay(nlohmann::json& meta, const std::string& csv, const std::string& id, std::span<float> frames);

}  // namespace f1
