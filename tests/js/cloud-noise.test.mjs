import { test } from "node:test";
import assert from "node:assert/strict";

import { buildCloudVolume } from "../../src/web/static/cloud-noise.js";

const SIZE = 24;
const volume = buildCloudVolume(SIZE);
const at = (x, y, z) => volume[x + y * SIZE + z * SIZE * SIZE];

test("the cloud volume uses the full byte range and is repeatable", () => {
  assert.equal(volume.length, SIZE ** 3);
  assert.equal(Math.min(...volume), 0);
  assert.equal(Math.max(...volume), 255);
  assert.deepEqual(buildCloudVolume(SIZE), volume);
  assert.notDeepEqual(buildCloudVolume(SIZE, { seed: 8 }), volume);
});

test("the cloud volume wraps without a visible seam on every axis", () => {
  const axes = [(i, a, b) => at(i, a, b), (i, a, b) => at(a, i, b), (i, a, b) => at(a, b, i)];
  for (const sample of axes) {
    const meanStep = (from, to) => {
      let sum = 0;
      for (let a = 0; a < SIZE; a++) for (let b = 0; b < SIZE; b++) sum += Math.abs(sample(from, a, b) - sample(to, a, b));
      return sum / SIZE ** 2;
    };
    assert.ok(meanStep(SIZE - 1, 0) < meanStep(10, 11) * 1.8 + 2);
  }
});
