// 4-wheel quarter-car + 3-DOF sprung-chassis F1 suspension physics solver.
// Coordinate convention matches scene3d.js: +Z forward (nose), +Y up, +X left.
//   Positive pitch (rotation.x) tilts the nose DOWN (brake dive).
//   Positive roll  (rotation.z) lifts the +X (left) side and drops the -X (right) side (left turn).
//   Positive steer (rotation.y) turns front wheels LEFT (+X).
//
// Wheel index order:
//   0: FL (+X, +Z), 1: FR (-X, +Z), 2: RL (+X, -Z), 3: RR (-X, -Z)

const GRAVITY = 9.81;
const SUBSTEP_DT = 1 / 240;
const MAX_FRAME_DT = 0.08;

export const WHEEL_CORNERS = Object.freeze([
  Object.freeze({ id: "FL", x: 0.88, y: 0.35, z: 1.72, isFront: true, side: 1 }),
  Object.freeze({ id: "FR", x: -0.88, y: 0.35, z: 1.72, isFront: true, side: -1 }),
  Object.freeze({ id: "RL", x: 0.90, y: 0.36, z: -1.78, isFront: false, side: 1 }),
  Object.freeze({ id: "RR", x: -0.90, y: 0.36, z: -1.78, isFront: false, side: -1 }),
]);

export const DEFAULT_SUSPENSION_SPEC = Object.freeze({
  sprungMassKg: 720,
  unsprungMassKg: 19.5,
  pitchInertia: 980,
  rollInertia: 270,
  cgHeightM: 0.34,
  wheelbaseM: 3.50,
  // Tuned to real F1 stiffness balance with expressive visual articulation in 3D broadcast views
  kSpringFront: 118000,
  kSpringRear: 132000,
  cBumpFront: 4400,
  cReboundFront: 5600,
  cBumpRear: 4800,
  cReboundRear: 6200,
  kArbFront: 46000,
  kArbRear: 38000,
  kTyre: 265000,
  cTyre: 1200,
  // Aerodynamic downforce coefficients: 0.5 * rho * ClA
  aeroFrontCoeff: 1.05,
  aeroRearCoeff: 1.48,
  drsRearReduction: 0.24,
  // Physical travel limits (m) relative to static equilibrium
  maxCompressionM: 0.085,
  maxDroopM: 0.095,
  bumpStopStiffness: 420000,
  visualExaggeration: 1.85,
  maxSteerRad: 0.42,
});

function clamp(v, lo, hi) {
  return Math.min(hi, Math.max(lo, v));
}

export class F1SuspensionRig {
  /** @param {Partial<typeof DEFAULT_SUSPENSION_SPEC>} [overrides] */
  constructor(overrides = {}) {
    this.spec = { ...DEFAULT_SUSPENSION_SPEC, ...overrides };
    this.enabled = true;
    this.reset();
  }

  reset() {
    // 3-DOF sprung chassis state (offsets from static equilibrium)
    this.heave = 0;
    this.heaveVel = 0;
    this.pitch = 0;
    this.pitchVel = 0;
    this.roll = 0;
    this.rollVel = 0;

    // 4-corner unsprung vertical offsets & velocities
    this.wheelY = new Float64Array(4);
    this.wheelVel = new Float64Array(4);
    this.compression = new Float64Array(4);
    this.normalLoad = new Float64Array(4);
    const staticCornerLoad = (this.spec.sprungMassKg / 4 + this.spec.unsprungMassKg) * GRAVITY;
    this.normalLoad.fill(staticCornerLoad);

    this.steerAngle = 0;
    this.porpoisePhase = 0;
    this.bottoming = 0;
    this.longAccel = 0;
    this.latAccel = 0;
  }

  /**
   * Advances the 4-wheel suspension physics by `dt` seconds.
   *
   * @param {{
   *   dt: number,
   *   speedMs?: number,
   *   longAccel?: number,
   *   latAccel?: number,
   *   yawRate?: number,
   *   brakePct?: number,
   *   throttlePct?: number,
   *   drsOpen?: boolean,
   *   roadHeights?: number[], // 4 ground height offsets [FL, FR, RL, RR] in meters relative to car base Y
   *   kerbHits?: number[],    // 4 kerb rumble intensities [0..1]
   *   surfaceTime?: number,
   * }} input
   */
  step(input) {
    const dtTotal = clamp(input.dt || 0, 0, MAX_FRAME_DT);
    if (!this.enabled || dtTotal <= 1e-6) {
      return this.getPose();
    }

    const s = this.spec;
    const speedMs = Math.max(0, input.speedMs ?? 0);
    const brakeFrac = clamp((input.brakePct ?? 0) / 100, 0, 1);
    const throttleFrac = clamp((input.throttlePct ?? 0) / 100, 0, 1);
    const drsOpen = Boolean(input.drsOpen);

    // Combine kinematic acceleration with pedal cues for crisp dive/squat even on coarse telemetry steps
    const pedalLong = throttleFrac * 7.5 * (1 - clamp(speedMs / 105, 0, 0.72)) - brakeFrac * 34.0;
    const rawLong = Number.isFinite(input.longAccel) ? input.longAccel * 0.65 + pedalLong * 0.35 : pedalLong;
    const longAccel = clamp(rawLong, -55, 18);
    const latAccel = clamp(input.latAccel ?? 0, -52, 52);

    const smoothK = 1 - Math.exp(-16 * dtTotal);
    this.longAccel += (longAccel - this.longAccel) * smoothK;
    this.latAccel += (latAccel - this.latAccel) * smoothK;

    // Front wheel Ackermann steering angle from yaw rate & speed
    const yawRate = input.yawRate ?? (speedMs > 1 ? this.latAccel / speedMs : 0);
    const targetSteer = speedMs > 1.5
      ? clamp(Math.atan((s.wheelbaseM * yawRate) / Math.max(speedMs, 8)), -s.maxSteerRad, s.maxSteerRad)
      : 0;
    this.steerAngle += (targetSteer - this.steerAngle) * (1 - Math.exp(-14 * dtTotal));

    // Aerodynamic downforce (grows with v^2, rear reduces when DRS flap opens)
    const v2 = speedMs * speedMs;
    const aeroFront = s.aeroFrontCoeff * v2;
    const aeroRear = s.aeroRearCoeff * v2 * (drsOpen ? 1 - s.drsRearReduction : 1);

    // High-speed ground-effect porpoising harmonic above ~255 km/h
    const porpoiseStrength = clamp((speedMs - 70) / 25, 0, 1);
    this.porpoisePhase += dtTotal * (2 * Math.PI * 5.6);
    const porpoiseForce = porpoiseStrength * Math.sin(this.porpoisePhase) * 1450;

    // Longitudinal & lateral inertial weight-transfer moments around CG
    const pitchMomentExt = -s.sprungMassKg * this.longAccel * s.cgHeightM;
    const rollMomentExt = s.sprungMassKg * this.latAccel * s.cgHeightM;

    const baseRoadHeights = input.roadHeights ?? [0, 0, 0, 0];
    const kerbHits = input.kerbHits ?? [0, 0, 0, 0];
    const surfT = input.surfaceTime ?? this.porpoisePhase;

    // Static corner weight for normal load output
    const staticSprungPerCorner = (s.sprungMassKg * GRAVITY) / 4;
    const staticUnsprung = s.unsprungMassKg * GRAVITY;

    const substeps = Math.max(1, Math.ceil(dtTotal / SUBSTEP_DT));
    const dt = dtTotal / substeps;

    let maxComp = 0;

    for (let stepIdx = 0; stepIdx < substeps; stepIdx++) {
      let totalHeaveForce = -(aeroFront + aeroRear) + porpoiseForce;
      // Front/rear aero balance produces subtle high-speed pitch trim
      let totalPitchMoment = pitchMomentExt + (aeroFront * 1.72 - aeroRear * 1.78) * 0.35;
      let totalRollMoment = rollMomentExt;

      const comp = [0, 0, 0, 0];
      const compVel = [0, 0, 0, 0];
      const roadH = [0, 0, 0, 0];

      for (let i = 0; i < 4; i++) {
        const c = WHEEL_CORNERS[i];
        // Add high-frequency sawtooth kerb rumble when a tyre rides a kerb
        const kerb = clamp(kerbHits[i] ?? 0, 0, 1);
        const kerbRumble = kerb > 0.01
          ? kerb * (0.022 + 0.018 * Math.sin(surfT * (14 + speedMs * 0.35) + i * 1.7))
          : 0;
        roadH[i] = clamp((baseRoadHeights[i] ?? 0) + kerbRumble, -0.35, 0.35);

        const bodyCornerY = this.heave - this.pitch * c.z + this.roll * c.x;
        const bodyCornerVel = this.heaveVel - this.pitchVel * c.z + this.rollVel * c.x;

        // Positive compression means wheel pushed up closer to the chassis
        comp[i] = this.wheelY[i] - bodyCornerY;
        compVel[i] = this.wheelVel[i] - bodyCornerVel;
      }

      // Anti-roll bar force transfers load across left/right pairs on each axle
      const arbFront = (comp[0] - comp[1]) * s.kArbFront;
      const arbRear = (comp[2] - comp[3]) * s.kArbRear;
      const arbForces = [arbFront, -arbFront, arbRear, -arbRear];

      for (let i = 0; i < 4; i++) {
        const c = WHEEL_CORNERS[i];
        const kS = c.isFront ? s.kSpringFront : s.kSpringRear;
        const cD = compVel[i] >= 0
          ? (c.isFront ? s.cBumpFront : s.cBumpRear)
          : (c.isFront ? s.cReboundFront : s.cReboundRear);

        let springForce = kS * comp[i] + arbForces[i];

        // Progressive polyurethane bump stop / droop limiter
        if (comp[i] > s.maxCompressionM) {
          springForce += (comp[i] - s.maxCompressionM) * s.bumpStopStiffness;
        } else if (comp[i] < -s.maxDroopM) {
          springForce += (comp[i] + s.maxDroopM) * s.bumpStopStiffness;
        }

        // Tyre contact spring force pushing unsprung upright toward road height
        const tyreDeflection = roadH[i] - this.wheelY[i];
        const tyreSpring = s.kTyre * tyreDeflection;

        // Unconditionally stable semi-implicit update for light unsprung wheel upright
        const bodyCornerVel = this.heaveVel - this.pitchVel * c.z + this.rollVel * c.x;
        const wheelDamping = (cD + s.cTyre) / s.unsprungMassKg;
        const wheelAccel = (tyreSpring - springForce + cD * bodyCornerVel) / s.unsprungMassKg;
        this.wheelVel[i] = (this.wheelVel[i] + wheelAccel * dt) / (1 + wheelDamping * dt);
        this.wheelY[i] += this.wheelVel[i] * dt;
        this.wheelY[i] = clamp(this.wheelY[i], roadH[i] - 0.14, roadH[i] + 0.18);

        const strutForce = springForce + cD * (this.wheelVel[i] - bodyCornerVel);
        const tyreForce = tyreSpring - s.cTyre * this.wheelVel[i];

        // Apply upward strut reaction onto the sprung chassis (heave, pitch, roll)
        totalHeaveForce += strutForce;
        // Upward force at +Z (front) pitches nose UP (negative rotation.x)
        totalPitchMoment -= strutForce * c.z;
        // Upward force at +X (left) rolls +X side UP (positive rotation.z)
        totalRollMoment += strutForce * c.x;

        this.compression[i] = comp[i];
        this.normalLoad[i] = Math.max(0, staticSprungPerCorner + staticUnsprung + tyreForce);
        if (comp[i] > maxComp) maxComp = comp[i];
      }

      // Semi-implicit Euler chassis integration with light angular damping for numerical rock-solidity
      this.heaveVel += (totalHeaveForce / s.sprungMassKg) * dt;
      this.pitchVel += (totalPitchMoment / s.pitchInertia) * dt;
      this.rollVel += (totalRollMoment / s.rollInertia) * dt;

      this.heave += this.heaveVel * dt;
      this.pitch += this.pitchVel * dt;
      this.roll += this.rollVel * dt;

      // Hard physical safety clamps so extreme telemetry glitches can never flip the chassis
      this.heave = clamp(this.heave, -s.maxCompressionM * 1.15, s.maxDroopM * 1.15);
      this.pitch = clamp(this.pitch, -0.09, 0.09);
      this.roll = clamp(this.roll, -0.11, 0.11);
    }

    this.bottoming = clamp((maxComp - s.maxCompressionM * 0.72) / (s.maxCompressionM * 0.35), 0, 1);
    return this.getPose();
  }

  /**
   * Returns current visual/telemetry pose for rendering the articulated 3D F1 car.
   */
  getPose() {
    const scale = this.enabled ? this.spec.visualExaggeration : 0;
    const z0 = (v) => (Object.is(v, -0) ? 0 : v);
    const wheelOffsets = [
      z0(clamp(this.wheelY[0] * scale, -0.16, 0.18)),
      z0(clamp(this.wheelY[1] * scale, -0.16, 0.18)),
      z0(clamp(this.wheelY[2] * scale, -0.16, 0.18)),
      z0(clamp(this.wheelY[3] * scale, -0.16, 0.18)),
    ];
    const chassisHeave = z0(clamp(this.heave * scale, -0.11, 0.13));
    const chassisPitch = z0(clamp(this.pitch * scale, -0.12, 0.12));
    const chassisRoll = z0(clamp(this.roll * scale, -0.14, 0.14));

    return {
      chassisHeave,
      chassisPitch,
      chassisRoll,
      wheelOffsets,
      steerAngle: this.enabled ? this.steerAngle : 0,
      compression: [
        this.compression[0],
        this.compression[1],
        this.compression[2],
        this.compression[3],
      ],
      normalLoad: [
        this.normalLoad[0],
        this.normalLoad[1],
        this.normalLoad[2],
        this.normalLoad[3],
      ],
      rideHeightDeltaM: this.enabled ? this.heave : 0,
      bottoming: this.enabled ? this.bottoming : 0,
    };
  }
}

/**
 * Helper to compute longitudinal and lateral accelerations + yaw rate from consecutive
 * world-space forward vectors and speeds.
 */
export function estimateCarDynamics({ prevForward, currForward, prevSpeedMs, currSpeedMs, dt }) {
  if (!dt || dt <= 1e-4) {
    return { longAccel: 0, latAccel: 0, yawRate: 0 };
  }
  const longAccel = (currSpeedMs - prevSpeedMs) / dt;
  // Signed yaw angle between previous and current horizontal forward vectors (+ = left turn)
  const crossY = prevForward.z * currForward.x - prevForward.x * currForward.z;
  const dotXZ = prevForward.x * currForward.x + prevForward.z * currForward.z;
  const dYaw = Math.atan2(crossY, dotXZ);
  const yawRate = clamp(dYaw / dt, -4.5, 4.5);
  const latAccel = currSpeedMs * yawRate;
  return { longAccel, latAccel, yawRate };
}
