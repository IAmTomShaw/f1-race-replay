#include "camera_rig.hpp"

namespace f1 {

CameraRig::CameraRig() {
  camera.position = {0, 620, 780};
  camera.lookAt({});
}

void CameraRig::setMode(CameraMode mode, double circuitSpan) {
  mode_ = mode;
  camera.fovY = mode == CameraMode::Detail ? 42 : 52;
  controls.isEnabled = isFree();
  if (mode != CameraMode::Top) return;
  controls.target = circuitCenter_;
  camera.position = circuitCenter_ + Vec3{0, circuitSpan * 1.32, 0.1};
  controls.update();
}

void CameraRig::frameCircuit(Vec3 target, double span) {
  circuitCenter_ = target;
  if (mode_ == CameraMode::Top) return setMode(mode_, span);
  const double away = span * std::max(1.0, 1.85 / camera.aspect);
  controls.target = target;
  camera.position = {target.x, away * 0.62, target.z + away * 0.72};
  controls.update();
}

void CameraRig::glideTo(Vec3 position, Vec3 target, double positionShare, double targetShare) {
  smoothPosition_ = smoothPosition_ + (position - smoothPosition_) * positionShare;
  smoothTarget_ = smoothTarget_ + (target - smoothTarget_) * targetShare;
  camera.position = smoothPosition_;
  camera.lookAt(smoothTarget_);
}

void CameraRig::update(const CameraSubject* subject, double dt) {
  if (!subject || isFree()) return controls.update();
  const Vec3 p = subject->position, f = subject->forward;
  const double share = 1 - std::exp(-8.5 * std::min(dt, 0.1));
  if (mode_ == CameraMode::Chase) {
    const double s = std::max(1.0, subject->scale * 0.75);
    glideTo(p + f * (-13.5 * s) + Vec3{0, 4.8 * s, 0}, p + f * (11 * s) + Vec3{0, 1.1 * s, 0}, share, share);
  } else if (mode_ == CameraMode::Detail) {
    // A front three-quarter tracking shot, keeping the entire wing in frame.
    const Vec3 side = normalize(cross({0, 1, 0}, f));
    const Vec3 up = cross(f, side);
    const Vec3 at = p + (up * 0.44 + f * 0.52) * subject->scale;
    const double scale = subject->scale * std::max(1.0, 1.48 / camera.aspect);
    camera.position = at + (side * 6.3 + f * 4.5 + up * 2.34) * scale;
    camera.lookAt(at);
  } else if (mode_ == CameraMode::Onboard) {
    // Above the cockpit, moving a little with the springs
    camera.position = p + Vec3{0, (1.08 + subject->heave * 0.65) * subject->scale, 0} + f * (-0.1 * subject->scale);
    camera.lookAt(p + f * 38 + Vec3{0, 0.72 * subject->scale - subject->pitch * 18, 0});
  } else {
    constexpr double kRadius = 145, kHeight = 82, kTurnPerSecond = 0.16;
    heliAngle_ += dt * kTurnPerSecond;
    glideTo(p + Vec3{std::cos(heliAngle_) * kRadius, kHeight, std::sin(heliAngle_) * kRadius}, p, share * 0.5, share);
  }
}

}  // namespace f1
