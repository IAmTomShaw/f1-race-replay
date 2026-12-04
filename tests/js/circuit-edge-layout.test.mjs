import { test } from "node:test";
import assert from "node:assert/strict";

import { circuitDetails } from "../../src/web/static/circuit-details.js";
import { clearOfRoad, KERB_WIDTH_M, planCircuitEdges } from "../../src/web/static/circuit-edge-layout.js";

function narrowCircuit() {
  const x = [];
  const y = [];
  const z = [];
  for (let i = 0; i < 360; i++) {
    const a = i * Math.PI / 180;
    x.push(Math.cos(a) * 155);
    y.push(Math.sin(a) * 2);
    z.push(Math.sin(a) * 17);
  }
  return { x, y, z, width_m: 12 };
}

test("barriers on both sides clear adjacent parts of a tight circuit", () => {
  const track = narrowCircuit();
  const clearance = track.width_m / 2 + KERB_WIDTH_M + 0.75;
  const segments = planCircuitEdges(track, circuitDetails("monza").barrier.setback);
  assert.deepEqual(new Set(segments.map(({ side }) => side)), new Set([-1, 1]));
  assert.ok(segments.length > track.x.length);

  for (const { a, b } of segments) {
    for (let j = 0; j <= 8; j++) {
      const t = j / 8;
      const x = a.x + (b.x - a.x) * t;
      const z = a.z + (b.z - a.z) * t;
      assert.ok(clearOfRoad(track, x, z, clearance), "barrier must clear both the road and the kerb");
    }
  }
});

test("street circuits use concrete walls and keep access gaps", () => {
  const track = narrowCircuit();
  const details = circuitDetails("monaco");
  assert.equal(details.barrier.wall, true);
  assert.equal(circuitDetails("monza").barrier.wall, false);
  const segments = planCircuitEdges(track, details.barrier.setback);
  assert.ok(segments.some(({ a, b }) => a.index === 359 && b.index === 0));
  assert.ok(segments.every(({ a, side }) => side !== 1 || a.index !== 12));
});
