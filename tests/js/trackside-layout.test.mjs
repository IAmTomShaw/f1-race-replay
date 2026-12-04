import { test } from "node:test";
import assert from "node:assert/strict";

import { GRANDSTAND_LAYOUT, planGrandstands } from "../../src/web/static/trackside-layout.js";

const WIDTH_M = 14;

// A stadium-shaped circuit: two straights joined by semicircles, starting mid-way
// along the bottom straight and running anticlockwise when viewed from above.
function stadium({ straight = 600, radius = 150, step = 4 } = {}) {
  const pts = [];
  const half = straight / 2;
  const line = (x0, z0, x1, z1) => {
    const n = Math.max(1, Math.round(Math.hypot(x1 - x0, z1 - z0) / step));
    for (let i = 0; i < n; i++) pts.push([x0 + ((x1 - x0) * i) / n, z0 + ((z1 - z0) * i) / n]);
  };
  const arc = (cx, a0, a1) => {
    const n = Math.max(1, Math.round((Math.abs(a1 - a0) * radius) / step));
    for (let i = 0; i < n; i++) {
      const a = a0 + ((a1 - a0) * i) / n;
      pts.push([cx + Math.cos(a) * radius, Math.sin(a) * radius]);
    }
  };
  line(0, radius, half, radius);
  arc(half, Math.PI / 2, -Math.PI / 2);
  line(half, -radius, -half, -radius);
  arc(-half, -Math.PI / 2, -Math.PI * 1.5);
  line(-half, radius, 0, radius);
  return {
    x: pts.map((p) => p[0]),
    y: pts.map(() => 0),
    z: pts.map((p) => p[1]),
    width_m: WIDTH_M,
    corners: [
      { label: "1", x: half + radius, y: 0, z: 0 },
      { label: "2", x: -half - radius, y: 0, z: 0 },
    ],
  };
}

function footprintSamples(stand) {
  const along = [Math.cos(stand.yaw), -Math.sin(stand.yaw)];
  const out = [Math.sin(stand.yaw), Math.cos(stand.yaw)];
  const samples = [];
  for (let a = -0.5; a <= 0.5; a += 0.05) {
    for (let d = -0.5; d <= 0.5; d += 0.25) {
      samples.push([
        stand.x + along[0] * a * stand.length + out[0] * d * stand.depth,
        stand.z + along[1] * a * stand.length + out[1] * d * stand.depth,
      ]);
    }
  }
  return samples;
}

function nearestTrackDistance(track, [px, pz]) {
  let best = Infinity;
  for (let i = 0; i < track.x.length; i++) {
    best = Math.min(best, Math.hypot(track.x[i] - px, track.z[i] - pz));
  }
  return best;
}

function assertClearOfTrack(track, stands) {
  // Track points are ~4 m apart, so allow half a step of slack on the centre-line distance
  const minDistance = WIDTH_M / 2 + GRANDSTAND_LAYOUT.clearance - 2;
  for (const stand of stands) {
    for (const sample of footprintSamples(stand)) {
      const d = nearestTrackDistance(track, sample);
      assert.ok(d >= minDistance, `${stand.kind} stand at track index ${stand.trackIndex} is ${d.toFixed(1)} m from the track`);
    }
  }
}

test("puts the main grandstand on the start/finish straight", () => {
  const stands = planGrandstands(stadium());
  const main = stands.filter((s) => s.kind === "main");

  assert.equal(main.length, 1);
  assert.equal(main[0].trackIndex, 0);
  assert.equal(main[0].tiers, GRANDSTAND_LAYOUT.mainTiers);
});

test("puts corner grandstands on the outside of the turns", () => {
  const track = stadium();
  const corners = planGrandstands(track).filter((s) => s.kind === "corner");

  assert.ok(corners.length >= 2);
  for (const stand of corners) {
    const centreX = stand.x > 0 ? 300 : -300;
    assert.ok(Math.hypot(stand.x - centreX, stand.z) > 150, "stand is inside the turn");
  }
});

test("keeps every grandstand clear of the whole track", () => {
  const track = stadium();
  assertClearOfTrack(track, planGrandstands(track));
});

test("never squeezes a grandstand between two close parallel straights", () => {
  // Straights 34 m apart leave 20 m between the track edges: too narrow for a stand
  const track = stadium({ straight: 800, radius: 17 });
  const stands = planGrandstands(track);

  assert.ok(stands.length > 0);
  assertClearOfTrack(track, stands);
  for (const stand of stands) {
    assert.ok(Math.abs(stand.z) > 17 || Math.abs(stand.x) > 400, "stand sits between the straights");
  }
});

test("spaces grandstands apart and caps how many there are", () => {
  const stands = planGrandstands(stadium(), { maxCornerStands: 1 });

  assert.equal(stands.filter((s) => s.kind === "corner").length, 1);
  for (let i = 0; i < stands.length; i++) {
    for (let j = i + 1; j < stands.length; j++) {
      const gap = Math.hypot(stands[i].x - stands[j].x, stands[i].z - stands[j].z);
      assert.ok(gap >= GRANDSTAND_LAYOUT.minSpacing);
    }
  }
});

test("finds the sharpest turns itself when the circuit has no corner data", () => {
  const track = { ...stadium(), corners: [] };
  const corners = planGrandstands(track).filter((s) => s.kind === "corner");

  assert.ok(corners.length >= 1);
  for (const stand of corners) assert.ok(Math.abs(stand.x) > 300, "stand is not at a turn");
});

test("gives the same layout every time", () => {
  assert.deepEqual(planGrandstands(stadium()), planGrandstands(stadium()));
});

test("returns no grandstands for a track too short to measure", () => {
  assert.deepEqual(planGrandstands({ x: [0, 1, 2], y: [0, 0, 0], z: [0, 0, 0], width_m: 14 }), []);
  assert.deepEqual(planGrandstands({}), []);
});
