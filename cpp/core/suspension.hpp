#pragma once
#include <array>
#include <optional>

#include "math.hpp"

namespace f1 {

// Four-wheel suspension with a sprung chassis that heaves, pitches and rolls.
// +Z is the nose, +Y up, +X left. Positive pitch puts the nose down, positive roll lifts +X.

struct WheelCorner {
  double x, y, z;
  bool isFront;
  int side;
};

/** Front left, front right, rear left, rear right. */
inline constexpr std::array<WheelCorner, 4> kWheelCorners{{
    {0.88, 0.35, 1.72, true, 1},
    {-0.88, 0.35, 1.72, true, -1},
    {0.90, 0.36, -1.78, false, 1},
    {-0.90, 0.36, -1.78, false, -1},
}};

struct SuspensionSpec {
  double sprungMassKg = 720, unsprungMassKg = 19.5;
  double pitchInertia = 980, rollInertia = 270;
  double cgHeightM = 0.34, wheelbaseM = 3.50;
  double kSpringFront = 118000, kSpringRear = 132000;
  double cBumpFront = 4400, cReboundFront = 5600;
  double cBumpRear = 4800, cReboundRear = 6200;
  double kArbFront = 46000, kArbRear = 38000;
  double kTyre = 265000, cTyre = 1200;
  double aeroFrontCoeff = 1.05, aeroRearCoeff = 1.48, drsRearReduction = 0.24;
  double maxCompressionM = 0.085, maxDroopM = 0.095, bumpStopStiffness = 420000;
  double visualExaggeration = 1.85, maxSteerRad = 0.42;
};

struct SuspensionInput {
  double dt = 0;
  double speedMs = 0;
  std::optional<double> longAccel;
  double latAccel = 0;
  std::optional<double> yawRate;
  double brakePct = 0, throttlePct = 0;
  bool drsOpen = false;
  std::array<double, 4> roadHeights{};  // m, relative to the car's base
  std::array<double, 4> kerbHits{};     // 0..1
  std::optional<double> surfaceTime;
};

struct SuspensionPose {
  double chassisHeave = 0, chassisPitch = 0, chassisRoll = 0;
  std::array<double, 4> wheelOffsets{};
  double steerAngle = 0;
  std::array<double, 4> compression{};
  std::array<double, 4> normalLoad{};
  double rideHeightDeltaM = 0;
  double bottoming = 0;
};

class SuspensionRig {
 public:
  explicit SuspensionRig(SuspensionSpec spec = {});

  /** Puts the car at rest. Leaves `enabled` as it is. */
  void reset();
  SuspensionPose step(const SuspensionInput& input);
  SuspensionPose pose() const;

  bool enabled = true;

 private:
  double advance(const SuspensionInput& input, double dt, double speedMs, double aeroFront, double aeroRear,
                 double porpoiseForce);

  SuspensionSpec spec_;
  double heave_, heaveVel_, pitch_, pitchVel_, roll_, rollVel_;
  std::array<double, 4> wheelY_, wheelVel_, compression_, normalLoad_;
  double steerAngle_, porpoisePhase_, bottoming_, longAccel_, latAccel_;
};

struct CarDynamics {
  double longAccel = 0, latAccel = 0, yawRate = 0;
};

/** Accelerations and yaw rate from two consecutive headings and speeds. */
CarDynamics estimateCarDynamics(Vec3 prevForward, Vec3 currForward, double prevSpeedMs, double currSpeedMs, double dt);

}  // namespace f1
