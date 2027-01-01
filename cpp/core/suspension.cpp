#include "suspension.hpp"

namespace f1 {
namespace {

constexpr double kGravity = 9.81;
constexpr double kSubstepDt = 1.0 / 240;
constexpr double kMaxFrameDt = 0.08;

}  // namespace

SuspensionRig::SuspensionRig(SuspensionSpec spec) : spec_(spec) { reset(); }

void SuspensionRig::reset() {
  heave_ = heaveVel_ = pitch_ = pitchVel_ = roll_ = rollVel_ = 0;
  wheelY_ = wheelVel_ = compression_ = {};
  normalLoad_.fill((spec_.sprungMassKg / 4 + spec_.unsprungMassKg) * kGravity);
  steerAngle_ = porpoisePhase_ = bottoming_ = longAccel_ = latAccel_ = 0;
}

SuspensionPose SuspensionRig::step(const SuspensionInput& input) {
  const double dtTotal = clamp(input.dt, 0, kMaxFrameDt);
  if (!enabled || dtTotal <= 1e-6) return pose();

  const SuspensionSpec& s = spec_;
  const double speedMs = std::max(0.0, input.speedMs);
  const double brake = clamp01(input.brakePct / 100);
  const double throttle = clamp01(input.throttlePct / 100);

  // Pedal cues keep dive and squat crisp even when the telemetry is coarse
  const double pedalLong = throttle * 7.5 * (1 - clamp(speedMs / 105, 0, 0.72)) - brake * 34.0;
  const bool hasLong = input.longAccel && std::isfinite(*input.longAccel);
  const double rawLong = hasLong ? *input.longAccel * 0.65 + pedalLong * 0.35 : pedalLong;
  const double smoothing = 1 - std::exp(-16 * dtTotal);
  longAccel_ += (clamp(rawLong, -55, 18) - longAccel_) * smoothing;
  latAccel_ += (clamp(input.latAccel, -52, 52) - latAccel_) * smoothing;

  const double yawRate = input.yawRate.value_or(speedMs > 1 ? latAccel_ / speedMs : 0);
  const double targetSteer =
      speedMs > 1.5 ? clamp(std::atan((s.wheelbaseM * yawRate) / std::max(speedMs, 8.0)), -s.maxSteerRad, s.maxSteerRad)
                    : 0;
  steerAngle_ += (targetSteer - steerAngle_) * (1 - std::exp(-14 * dtTotal));

  const double v2 = speedMs * speedMs;
  const double aeroFront = s.aeroFrontCoeff * v2;
  const double aeroRear = s.aeroRearCoeff * v2 * (input.drsOpen ? 1 - s.drsRearReduction : 1);

  // Ground-effect porpoising above about 255 km/h
  const double porpoiseStrength = clamp01((speedMs - 70) / 25);
  porpoisePhase_ += dtTotal * (2 * kPi * 5.6);
  const double porpoiseForce = porpoiseStrength * std::sin(porpoisePhase_) * 1450;

  const int substeps = std::max(1, static_cast<int>(std::ceil(dtTotal / kSubstepDt)));
  double maxCompression = 0;
  for (int i = 0; i < substeps; i++) {
    maxCompression =
        std::max(maxCompression, advance(input, dtTotal / substeps, speedMs, aeroFront, aeroRear, porpoiseForce));
  }
  bottoming_ = clamp01((maxCompression - s.maxCompressionM * 0.72) / (s.maxCompressionM * 0.35));
  return pose();
}

/** One substep. Returns the largest wheel compression. */
double SuspensionRig::advance(const SuspensionInput& input, double dt, double speedMs, double aeroFront,
                              double aeroRear, double porpoiseForce) {
  const SuspensionSpec& s = spec_;
  const double surfaceTime = input.surfaceTime.value_or(porpoisePhase_);
  double heaveForce = -(aeroFront + aeroRear) + porpoiseForce;
  double pitchMoment = -s.sprungMassKg * longAccel_ * s.cgHeightM + (aeroFront * 1.72 - aeroRear * 1.78) * 0.35;
  double rollMoment = s.sprungMassKg * latAccel_ * s.cgHeightM;

  std::array<double, 4> comp{}, compVel{}, road{};
  for (int i = 0; i < 4; i++) {
    const WheelCorner& c = kWheelCorners[i];
    const double kerb = clamp01(input.kerbHits[i]);
    const double rumble =
        kerb > 0.01 ? kerb * (0.022 + 0.018 * std::sin(surfaceTime * (14 + speedMs * 0.35) + i * 1.7)) : 0;
    road[i] = clamp(input.roadHeights[i] + rumble, -0.35, 0.35);
    comp[i] = wheelY_[i] - (heave_ - pitch_ * c.z + roll_ * c.x);
    compVel[i] = wheelVel_[i] - (heaveVel_ - pitchVel_ * c.z + rollVel_ * c.x);
  }

  const double arbFront = (comp[0] - comp[1]) * s.kArbFront;
  const double arbRear = (comp[2] - comp[3]) * s.kArbRear;
  const std::array<double, 4> arb{arbFront, -arbFront, arbRear, -arbRear};
  const double staticLoad = (s.sprungMassKg * kGravity) / 4 + s.unsprungMassKg * kGravity;
  double maxCompression = 0;

  for (int i = 0; i < 4; i++) {
    const WheelCorner& c = kWheelCorners[i];
    const double damping = compVel[i] >= 0 ? (c.isFront ? s.cBumpFront : s.cBumpRear)
                                           : (c.isFront ? s.cReboundFront : s.cReboundRear);
    double spring = (c.isFront ? s.kSpringFront : s.kSpringRear) * comp[i] + arb[i];
    if (comp[i] > s.maxCompressionM) {
      spring += (comp[i] - s.maxCompressionM) * s.bumpStopStiffness;
    } else if (comp[i] < -s.maxDroopM) {
      spring += (comp[i] + s.maxDroopM) * s.bumpStopStiffness;
    }
    const double tyreSpring = s.kTyre * (road[i] - wheelY_[i]);

    // Semi-implicit update: stays stable for the light, stiff wheel upright
    const double bodyVel = heaveVel_ - pitchVel_ * c.z + rollVel_ * c.x;
    const double wheelDamping = (damping + s.cTyre) / s.unsprungMassKg;
    const double wheelAccel = (tyreSpring - spring + damping * bodyVel) / s.unsprungMassKg;
    wheelVel_[i] = (wheelVel_[i] + wheelAccel * dt) / (1 + wheelDamping * dt);
    wheelY_[i] = clamp(wheelY_[i] + wheelVel_[i] * dt, road[i] - 0.14, road[i] + 0.18);

    const double strut = spring + damping * (wheelVel_[i] - bodyVel);
    heaveForce += strut;
    pitchMoment -= strut * c.z;
    rollMoment += strut * c.x;

    compression_[i] = comp[i];
    normalLoad_[i] = std::max(0.0, staticLoad + (tyreSpring - s.cTyre * wheelVel_[i]));
    maxCompression = std::max(maxCompression, comp[i]);
  }

  heaveVel_ += (heaveForce / s.sprungMassKg) * dt;
  pitchVel_ += (pitchMoment / s.pitchInertia) * dt;
  rollVel_ += (rollMoment / s.rollInertia) * dt;
  heave_ = clamp(heave_ + heaveVel_ * dt, -s.maxCompressionM * 1.15, s.maxDroopM * 1.15);
  pitch_ = clamp(pitch_ + pitchVel_ * dt, -0.09, 0.09);
  roll_ = clamp(roll_ + rollVel_ * dt, -0.11, 0.11);
  return maxCompression;
}

SuspensionPose SuspensionRig::pose() const {
  const double scale = enabled ? spec_.visualExaggeration : 0;
  // Adding 0 turns -0 into 0
  const auto shown = [scale](double value, double lowest, double highest) { return clamp(value * scale, lowest, highest) + 0.0; };
  SuspensionPose pose;
  pose.chassisHeave = shown(heave_, -0.11, 0.13);
  pose.chassisPitch = shown(pitch_, -0.12, 0.12);
  pose.chassisRoll = shown(roll_, -0.14, 0.14);
  for (int i = 0; i < 4; i++) pose.wheelOffsets[i] = shown(wheelY_[i], -0.16, 0.18);
  pose.compression = compression_;
  pose.normalLoad = normalLoad_;
  if (enabled) {
    pose.steerAngle = steerAngle_;
    pose.rideHeightDeltaM = heave_;
    pose.bottoming = bottoming_;
  }
  return pose;
}

CarDynamics estimateCarDynamics(Vec3 prev, Vec3 curr, double prevSpeedMs, double currSpeedMs, double dt) {
  if (!(dt > 1e-4)) return {};
  const double yaw = std::atan2(prev.z * curr.x - prev.x * curr.z, prev.x * curr.x + prev.z * curr.z);
  const double yawRate = clamp(yaw / dt, -4.5, 4.5);
  return {(currSpeedMs - prevSpeedMs) / dt, currSpeedMs * yawRate, yawRate};
}

}  // namespace f1
