#include "sound_snapshot.hpp"

namespace f1 {

std::string cameraName(CameraMode mode) {
  switch (mode) {
    case CameraMode::Detail: return "detail";
    case CameraMode::Chase: return "chase";
    case CameraMode::Onboard: return "onboard";
    case CameraMode::Heli: return "heli";
    case CameraMode::Top: return "top";
    case CameraMode::Orbit: break;
  }
  return "orbit";
}

SoundSnapshot soundSnapshot(const Replay& replay, const ReplayScene& scene) {
  SoundSnapshot out;
  out.mode = cameraName(scene.cameraMode());
  out.selected = replay.selected;
  out.camera = scene.camera().position;
  out.right = scene.camera().right();
  out.focus = scene.focus();
  for (size_t i = 0; i < scene.cars().size(); i++) {
    const CarState& car = *scene.cars()[i];
    const CarTelemetry t = carTelemetryAt(replay.frames, replay.session.format, replay.frameIndex, int(i));
    out.cars.push_back({int(i), t.isPresent && car.isVisible, t.speedKph, double(t.gear), t.throttle, car.position, car.forward});
  }
  const SafetyCar& sc = scene.safetyCar();
  if (sc.group->isVisible) out.safetyCar = SoundCar{kSafetyCarId, true, sc.speedKph, 0, 0, sc.group->position, sc.forward};
  out.stands = scene.audibleStands();
  out.rain = scene.atmosphere().rainAmount;
  return out;
}

}  // namespace f1
