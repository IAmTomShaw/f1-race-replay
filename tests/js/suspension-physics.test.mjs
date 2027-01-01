import { test } from "node:test";
import assert from "node:assert/strict";

import {
  F1SuspensionRig,
  WHEEL_CORNERS,
  estimateCarDynamics,
} from "../../src/web/static/suspension-physics.js";

function runSteps(rig, count, input) {
  let pose = rig.getPose();
  for (let i = 0; i < count; i++) {
    pose = rig.step(input);
  }
  return pose;
}

test("heavy braking produces forward pitch dive and loads the front tyres more than the rear", () => {
  const rig = new F1SuspensionRig();
  const pose = runSteps(rig, 30, { dt: 1 / 60, speedMs: 70, longAccel: -38, brakePct: 100 });

  assert.ok(pose.chassisPitch > 0.008, `braking must pitch nose down (+pitch), got ${pose.chassisPitch}`);
  assert.ok(pose.compression[0] > pose.compression[2], "front-left should compress more than rear-left");
  assert.ok(pose.normalLoad[0] + pose.normalLoad[1] > pose.normalLoad[2] + pose.normalLoad[3]);
});

test("full-throttle acceleration squats the rear and pitches the nose up", () => {
  const rig = new F1SuspensionRig();
  const pose = runSteps(rig, 30, { dt: 1 / 60, speedMs: 25, longAccel: 14, throttlePct: 100 });

  assert.ok(pose.chassisPitch < -0.002, `acceleration must pitch nose up (-pitch), got ${pose.chassisPitch}`);
  assert.ok(pose.compression[2] > pose.compression[0], "rear-left should compress more than front-left");
});

test("left-hand cornering rolls the chassis onto the outer right wheels and steers left", () => {
  const rig = new F1SuspensionRig();
  const pose = runSteps(rig, 35, { dt: 1 / 60, speedMs: 55, latAccel: 32, yawRate: 0.58 });

  assert.ok(pose.chassisRoll > 0.01, `left turn must produce positive roll (+X lifted, -X compressed), got ${pose.chassisRoll}`);
  assert.ok(pose.compression[1] > pose.compression[0], "outer right front wheel should compress more than inner left");
  assert.ok(pose.compression[3] > pose.compression[2], "outer right rear wheel should compress more than inner left");
  assert.ok(pose.steerAngle > 0.01, "front wheels should steer left (+Y)");
});

test("aerodynamic downforce lowers ride height at 300 km/h and DRS reduces rear load", () => {
  const closedDrs = new F1SuspensionRig();
  const openDrs = new F1SuspensionRig();

  const pClosed = runSteps(closedDrs, 60, { dt: 1 / 60, speedMs: 85, drsOpen: false });
  const pOpen = runSteps(openDrs, 60, { dt: 1 / 60, speedMs: 85, drsOpen: true });

  assert.ok(pClosed.rideHeightDeltaM < -0.015, `high-speed aero should compress ride height (${pClosed.rideHeightDeltaM})`);
  assert.ok(pOpen.normalLoad[2] + pOpen.normalLoad[3] < pClosed.normalLoad[2] + pClosed.normalLoad[3], "DRS open should reduce rear aero load");
});

test("a single-wheel bump or kerb deflects that wheel upright independently", () => {
  const rig = new F1SuspensionRig();
  const pose = runSteps(rig, 12, {
    dt: 1 / 60,
    speedMs: 40,
    roadHeights: [0.09, 0, 0, 0],
    kerbHits: [0.9, 0, 0, 0],
  });

  assert.ok(pose.wheelOffsets[0] > pose.wheelOffsets[1] + 0.02, "FL upright should rise over the FL bump");
  assert.ok(pose.compression[0] > pose.compression[1]);
});

test("disabling suspension zeroes visual articulation and estimateCarDynamics detects turn direction", () => {
  const rig = new F1SuspensionRig();
  runSteps(rig, 20, { dt: 1 / 60, speedMs: 60, longAccel: -30, latAccel: 25 });
  rig.enabled = false;
  const flat = rig.getPose();
  assert.equal(flat.chassisHeave, 0);
  assert.equal(flat.chassisPitch, 0);
  assert.equal(flat.chassisRoll, 0);
  assert.equal(flat.steerAngle, 0);
  assert.deepEqual(flat.wheelOffsets, [0, 0, 0, 0]);
  assert.equal(WHEEL_CORNERS.length, 4);

  const dyn = estimateCarDynamics({
    prevForward: { x: 0, z: 1 },
    currForward: { x: Math.sin(0.1), z: Math.cos(0.1) },
    prevSpeedMs: 50,
    currSpeedMs: 46,
    dt: 0.1,
  });
  assert.ok(dyn.longAccel < -30);
  assert.ok(dyn.yawRate > 0.5, "turning from +Z toward +X should yield positive (left) yaw rate");
  assert.ok(dyn.latAccel > 20);
});

test("resetting the rig keeps it switched off, so the Suspension toggle stays off", () => {
  const rig = new F1SuspensionRig();
  rig.enabled = false;
  rig.reset();
  const pose = rig.step({ dt: 1 / 60, speedMs: 80, brakePct: 100, latAccel: 30 });
  assert.equal(rig.enabled, false);
  assert.equal(pose.chassisHeave, 0);
  assert.equal(pose.chassisPitch, 0);
});
