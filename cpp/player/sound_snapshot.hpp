#pragma once
#include "audio_mix.hpp"
#include "replay.hpp"
#include "replay_scene.hpp"

namespace f1 {

/** Everything the sound mix needs for this moment: telemetry from the replay, positions from the scene. */
SoundSnapshot soundSnapshot(const Replay& replay, const ReplayScene& scene);

/** The camera's name in the sound mix. */
std::string cameraName(CameraMode mode);

}  // namespace f1
