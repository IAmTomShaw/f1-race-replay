#pragma once
#include "orbit_controls.hpp"

namespace f1 {

enum class CameraMode { Orbit, Chase, Onboard, Heli, Top };

/** The car that the follow cameras look at. */
struct CameraSubject {
  Vec3 position, forward;
  double scale = 1, heave = 0, pitch = 0;
};

/** The five ways of watching: free orbit, chase, on board, helicopter and from straight above. */
class CameraRig {
 public:
  CameraRig();

  void setMode(CameraMode mode, double circuitSpan);
  CameraMode mode() const { return mode_; }
  bool isFree() const { return mode_ == CameraMode::Orbit || mode_ == CameraMode::Top; }
  /** Puts the whole circuit in view. */
  void frameCircuit(Vec3 target, double span);
  /** Null when there is no car to follow. */
  void update(const CameraSubject* subject, double dt);

  gfx::Camera camera;
  gfx::OrbitControls controls{camera};

 private:
  void glideTo(Vec3 position, Vec3 target, double positionShare, double targetShare);

  CameraMode mode_ = CameraMode::Orbit;
  Vec3 smoothPosition_{0, 500, 700}, smoothTarget_;
  double heliAngle_ = 0;
};

}  // namespace f1
