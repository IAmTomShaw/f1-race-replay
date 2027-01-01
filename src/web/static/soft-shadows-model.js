// Pure math for focus-tracking, texel-snapped soft directional shadows and car AO contact shadows.
// Keeps shadow texels tight around the active view while preventing shadow-edge shimmer.

function clamp(v, lo, hi) {
  return Math.min(hi, Math.max(lo, v));
}

function lerp(a, b, t) {
  return a + (b - a) * t;
}

function normalize3(x, y, z) {
  const len = Math.hypot(x, y, z) || 1;
  return [x / len, y / len, z / len];
}

function cross3(a, b) {
  return [
    a[1] * b[2] - a[2] * b[1],
    a[2] * b[0] - a[0] * b[2],
    a[0] * b[1] - a[1] * b[0],
  ];
}

function dot3(a, b) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/**
 * Computes light-space orthonormal basis from a unit direction pointing toward the sun.
 * @param {[number, number, number]} sunDir
 */
export function lightSpaceBasis(sunDir) {
  const forward = normalize3(sunDir[0], sunDir[1], sunDir[2]);
  const refUp = Math.abs(forward[1]) > 0.96 ? [0, 0, 1] : [0, 1, 0];
  const rRaw = cross3(refUp, forward);
  const right = normalize3(rRaw[0], rRaw[1], rRaw[2]);
  const uRaw = cross3(forward, right);
  const up = normalize3(uRaw[0], uRaw[1], uRaw[2]);
  return { right, up, forward };
}

/**
 * Snaps a world-space target onto the directional shadow map's texel grid in light space
 * so shadows stay rock-steady as the focus point moves.
 *
 * @param {[number, number, number]} target
 * @param {[number, number, number]} sunDir
 * @param {number} halfExtent
 * @param {number} mapSize
 * @returns {[number, number, number]}
 */
export function snapTargetToShadowTexels(target, sunDir, halfExtent, mapSize) {
  const texelSize = (2 * halfExtent) / Math.max(1, mapSize);
  const { right, up, forward } = lightSpaceBasis(sunDir);

  const rx = Math.round(dot3(target, right) / texelSize) * texelSize;
  const ry = Math.round(dot3(target, up) / texelSize) * texelSize;
  const rz = dot3(target, forward);

  return [
    right[0] * rx + up[0] * ry + forward[0] * rz,
    right[1] * rx + up[1] * ry + forward[1] * rz,
    right[2] * rx + up[2] * ry + forward[2] * rz,
  ];
}

/**
 * Computes shadow frustum extent, snapped sun/target coordinates, PCF penumbra radius,
 * weather-adapted intensity, and texel-scaled biases.
 *
 * @param {{
 *   focus: [number, number, number],
 *   cameraPos: [number, number, number],
 *   sunDir: [number, number, number],
 *   circuitSpan?: number,
 *   mapSize?: number,
 *   cloudCover?: number,
 *   rainAmount?: number,
 *   daylight?: number,
 *   softEnabled?: boolean,
 * }} input
 */
export function computeShadowRigConfig(input) {
  const focus = input.focus ?? [0, 0, 0];
  const cameraPos = input.cameraPos ?? [0, 500, 500];
  const sunDir = normalize3(
    input.sunDir?.[0] ?? 0.45,
    Math.max(0.18, input.sunDir?.[1] ?? 0.81),
    input.sunDir?.[2] ?? 0.37
  );
  const circuitSpan = Math.max(200, input.circuitSpan ?? 1200);
  const mapSize = Math.max(256, input.mapSize ?? 2048);
  const cloudCover = clamp(input.cloudCover ?? 0, 0, 1);
  const rainAmount = clamp(input.rainAmount ?? 0, 0, 1);
  const daylight = clamp(input.daylight ?? 1, 0, 1);
  const softEnabled = input.softEnabled !== false;

  const camDist = Math.hypot(
    cameraPos[0] - focus[0],
    cameraPos[1] - focus[1],
    cameraPos[2] - focus[2]
  );

  // Tighter frustum in chase/onboard/close orbit yields centimeter-level soft shadow precision.
  const maxExtent = Math.min(1300, Math.max(460, circuitSpan * 0.62));
  const halfExtent = softEnabled
    ? clamp(camDist * 0.92 + 32, 48, maxExtent)
    : maxExtent;

  const snappedTarget = softEnabled
    ? snapTargetToShadowTexels(focus, sunDir, halfExtent, mapSize)
    : [focus[0], focus[1], focus[2]];

  const lightDistance = Math.max(620, halfExtent * 1.9);
  const lightPos = [
    snappedTarget[0] + sunDir[0] * lightDistance,
    snappedTarget[1] + sunDir[1] * lightDistance,
    snappedTarget[2] + sunDir[2] * lightDistance,
  ];

  const texelSize = (2 * halfExtent) / mapSize;
  const overcastFactor = clamp(cloudCover * 0.72 + rainAmount * 0.28, 0, 1);

  // Soft penumbra widens as clouds diffuse sunlight, while crisp sun gives tighter soft edges.
  const radius = softEnabled ? lerp(3.4, 7.2, overcastFactor) : 1.0;
  const intensity = softEnabled
    ? lerp(0.92, 0.38, overcastFactor) * lerp(0.55, 1.0, daylight)
    : 1.0;

  // Bias scales with texel size to prevent both shadow acne and peter-panning at every zoom level.
  const bias = -clamp(0.00018 + texelSize * 0.00028, 0.00015, 0.0012);
  const normalBias = clamp(texelSize * 0.44, 0.018, 0.32);

  return {
    halfExtent,
    texelSize,
    lightPos,
    targetPos: snappedTarget,
    near: 40,
    far: lightDistance * 2.25 + halfExtent,
    radius,
    intensity,
    bias,
    normalBias,
  };
}

/**
 * Computes soft ambient-occlusion contact shadow styling underneath an F1 car from
 * its live suspension ride height offset (negative = compressed closer to asphalt).
 *
 * @param {{ rideHeightDeltaM?: number, cloudCover?: number, daylight?: number, softEnabled?: boolean }} input
 */
export function computeContactShadowParams(input = {}) {
  const softEnabled = input.softEnabled !== false;
  if (!softEnabled) {
    return { visible: false, opacity: 0, scaleX: 1, scaleZ: 1 };
  }
  const dh = clamp(input.rideHeightDeltaM ?? 0, -0.14, 0.16);
  const cloudCover = clamp(input.cloudCover ?? 0, 0, 1);
  const daylight = clamp(input.daylight ?? 1, 0, 1);

  // Lower ride height tightens and deepens the contact AO under the floorplank.
  const proximity = clamp(1 - dh * 3.8, 0.55, 1.25);
  const baseOpacity = lerp(0.42, 0.68, daylight) * lerp(1.0, 0.78, cloudCover);
  const opacity = clamp(baseOpacity * proximity, 0.18, 0.82);
  const spread = clamp(1 + dh * 1.4, 0.9, 1.18);

  return {
    visible: true,
    opacity,
    scaleX: spread,
    scaleZ: spread,
  };
}
