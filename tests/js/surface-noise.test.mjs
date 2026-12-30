import { test } from "node:test";
import assert from "node:assert/strict";

import {
  ambientOcclusion,
  cellNoise,
  fractalNoise,
  normalsFromHeight,
  packOcclusionRoughness,
} from "../../src/web/static/surface-noise.js";
import { buildSurface, SURFACES } from "../../src/web/static/surface-recipes.js";

const SIZE = 64;
const flat = new Float32Array(SIZE * SIZE).fill(0.5);
const mean = (values) => values.reduce((sum, v) => sum + v, 0) / values.length;

function heightField(fn) {
  return Float32Array.from({ length: SIZE * SIZE }, (_, i) => fn(i % SIZE, Math.floor(i / SIZE)));
}

function channel(rgba, offset) {
  return Array.from({ length: rgba.length / 4 }, (_, i) => rgba[i * 4 + offset]);
}

for (const [name, noise] of [["fractal", fractalNoise], ["cell", cellNoise]]) {
  test(`${name} noise is repeatable, seeded, bounded and tiles without a seam`, () => {
    const sample = (x, y, seed = 3) => noise(x, y, { period: 8, seed });
    const values = [];
    for (let i = 0; i < 400; i++) {
      const x = (i % 20) * 0.41;
      const y = Math.floor(i / 20) * 0.41;
      const value = sample(x, y);
      values.push(value);
      assert.ok(value >= 0 && value <= 1, `${value} is outside 0..1`);
      assert.equal(value, sample(x, y));
      assert.ok(Math.abs(value - sample(x + 8, y)) < 1e-9);
      assert.ok(Math.abs(value - sample(x, y + 8)) < 1e-9);
    }
    assert.ok(Math.max(...values) - Math.min(...values) > 0.3, "noise has no contrast");
    assert.notEqual(sample(1.3, 2.7, 3), sample(1.3, 2.7, 4));
  });
}

test("a flat surface has straight-up normals and no occlusion", () => {
  const normals = normalsFromHeight(flat, SIZE, 4);
  const occlusion = ambientOcclusion(flat, SIZE, 4);
  assert.deepEqual([...normals.slice(0, 4)], [128, 128, 255, 255]);
  assert.ok(occlusion.every((v) => v === 1));
});

test("normals lean away from rising ground", () => {
  const ramp = heightField((x) => 0.5 + 0.5 * Math.sin((x / SIZE) * Math.PI * 2));
  const normals = normalsFromHeight(ramp, SIZE, 8);
  assert.ok(normals[0] < 128, "height rises with x at x=0, so the normal points to -x");
  assert.ok(normals[(SIZE / 2) * 4] > 128);
  assert.equal(normals[1], 128);
});

test("pits are occluded and the peaks beside them are open", () => {
  const pit = heightField((x, y) => (Math.hypot(x - 32, y - 32) < 3 ? 0 : 1));
  const occlusion = ambientOcclusion(pit, SIZE, 6);
  assert.ok(occlusion[32 * SIZE + 32] < 0.7);
  assert.equal(occlusion[0], 1);
});

test("occlusion goes in red and roughness in green, where three.js reads them", () => {
  const packed = packOcclusionRoughness(new Float32Array([0, 1]), new Float32Array([1, 0.2]));
  assert.deepEqual([...packed], [0, 255, 0, 255, 255, 51, 0, 255]);
});

for (const name of Object.keys(SURFACES)) {
  test(`${name} produces detail in every map`, () => {
    const { albedo, normal, orm } = buildSurface(name, SIZE);
    const spread = (values) => Math.max(...values) - Math.min(...values);
    for (const map of [albedo, normal, orm]) assert.equal(map.length, SIZE * SIZE * 4);
    assert.ok(spread(channel(normal, 0)) > 10, "normal x");
    assert.ok(spread(channel(normal, 1)) > 10, "normal y");
    assert.ok(spread(channel(orm, 0)) > 10, "occlusion");
    assert.ok(spread(channel(orm, 1)) > 10, "roughness");
    assert.ok(mean(channel(orm, 0)) > 150, "occlusion should not blacken the surface");
    assert.ok(mean(channel(albedo, 0)) > 170, "albedo should only tint the base colour");
  });
}

test("an unknown surface is rejected by name", () => {
  assert.throws(() => buildSurface("lava", SIZE), /lava/);
});
