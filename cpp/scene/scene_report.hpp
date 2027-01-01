#pragma once
#include <nlohmann/json_fwd.hpp>

#include "replay_scene.hpp"

namespace f1 {

/** What is in the picture right now, as numbers. The feature checks compare these before and after a click. */
nlohmann::json describe(const ReplayScene& scene);

}  // namespace f1
