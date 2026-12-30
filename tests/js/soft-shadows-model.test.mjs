import { test } from "node:test";
import assert from "node:assert/strict";

import {
  computeContactShadowParams,
  computeShadowRigConfig,
  lightSpaceBasis,
  snapTargetToShadowTexels,
} from "../../src/web/static/soft-shadows-model.js";

test("lightSpaceBasis returns a right-handed orthonormal frame", () => {
  const { right, up, forward } = lightSpaceBasis([0.45, 0.81, 0.37]);
  const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
  assert.ok(Math.abs(dot(right, right) - 1) < 1e-6);
  assert.ok(Math.abs(dot(up, up) - 1) < 1e-6);
  assert.ok(Math.abs(dot(forward, forward) - 1) < 1e-6);
  assert.ok(Math.abs(dot(right, up)) < 1e-6);
  assert.ok(Math.abs(dot(right, forward)) < 1e-6);
  assert.ok(Math.abs(dot(up, forward)) < 1e-6);
});

test("snapTargetToShadowTexels locks sub-texel target jitter to the same snapped light-space texel", () => {
  const sunDir = [0.45, 0.81, 0.37];
  const halfExtent = 128;
  const mapSize = 1024; // texelSize = 0.25m

  const a = snapTargetToShadowTexels([10.0, 2.0, -5.0], sunDir, halfExtent, mapSize);
  const b = snapTargetToShadowTexels([10.03, 2.0, -4.98], sunDir, halfExtent, mapSize);

  const dist = Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
  assert.ok(dist < 0.06, `tiny sub-texel shift should stay snapped (moved ${dist}m)`);
});

test("computeShadowRigConfig tightens frustum for close chase views and widens for far orbit views", () => {
  const closeCfg = computeShadowRigConfig({
    focus: [100, 0, 50],
    cameraPos: [100, 8, 25],
    sunDir: [0.45, 0.81, 0.37],
    circuitSpan: 1400,
    cloudCover: 0,
    daylight: 1,
    softEnabled: true,
  });
  const farCfg = computeShadowRigConfig({
    focus: [100, 0, 50],
    cameraPos: [100, 900, 900],
    sunDir: [0.45, 0.81, 0.37],
    circuitSpan: 1400,
    cloudCover: 0,
    daylight: 1,
    softEnabled: true,
  });

  assert.ok(closeCfg.halfExtent < 100, "close chase frustum should be tight for crisp shadows");
  assert.ok(closeCfg.texelSize < 0.1, "close shadow texel should be sub-10cm");
  assert.ok(farCfg.halfExtent > closeCfg.halfExtent * 4, "far orbit should expand frustum");
  assert.ok(closeCfg.normalBias < farCfg.normalBias);
});

test("overcast weather softens shadow penumbra radius and lowers shadow harshness", () => {
  const sunny = computeShadowRigConfig({
    focus: [0, 0, 0],
    cameraPos: [0, 25, 40],
    sunDir: [0.45, 0.81, 0.37],
    cloudCover: 0,
    rainAmount: 0,
    daylight: 1,
    softEnabled: true,
  });
  const overcast = computeShadowRigConfig({
    focus: [0, 0, 0],
    cameraPos: [0, 25, 40],
    sunDir: [0.45, 0.81, 0.37],
    cloudCover: 1,
    rainAmount: 0.7,
    daylight: 1,
    softEnabled: true,
  });
  const hard = computeShadowRigConfig({
    focus: [0, 0, 0],
    cameraPos: [0, 25, 40],
    sunDir: [0.45, 0.81, 0.37],
    cloudCover: 0,
    softEnabled: false,
  });

  assert.ok(overcast.radius > sunny.radius);
  assert.ok(overcast.intensity < sunny.intensity);
  assert.equal(hard.radius, 1.0);
});

test("computeContactShadowParams deepens and tightens AO as suspension compresses", () => {
  const compressed = computeContactShadowParams({ rideHeightDeltaM: -0.06, cloudCover: 0, daylight: 1, softEnabled: true });
  const lifted = computeContactShadowParams({ rideHeightDeltaM: 0.06, cloudCover: 0, daylight: 1, softEnabled: true });
  const off = computeContactShadowParams({ rideHeightDeltaM: 0, softEnabled: false });

  assert.ok(compressed.opacity > lifted.opacity);
  assert.ok(compressed.scaleX < lifted.scaleX);
  assert.equal(off.visible, false);
});
