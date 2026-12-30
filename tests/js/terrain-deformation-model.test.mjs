import { test } from "node:test";
import assert from "node:assert/strict";

import { TerrainDeformationField } from "../../src/web/static/terrain-deformation-model.js";

function makeField() {
  return new TerrainDeformationField({
    xMin: -50,
    xMax: 50,
    zMin: -50,
    zMax: 50,
    cols: 50,
    rows: 50,
    maxDepthM: 0.8,
    maxBermM: 0.5,
    defaultSoftness: 1.0,
  });
}

test("imprintWheel carves a depression at the contact patch and raises displaced berms around the rim", () => {
  const field = makeField();
  const changed = field.imprintWheel({ x: 0, z: 0, radiusM: 4, depthM: 0.16, loadN: 3600, slip: 0.3, wetness: 0 });

  assert.equal(changed, true);
  const center = field.sample(0, 0);
  const rim = field.sample(5.8, 0);
  const far = field.sample(25, 25);

  assert.ok(center.deltaY < -0.05, `center should depress (got ${center.deltaY})`);
  assert.ok(center.disturbance > 0.1, "center should show exposed soil disturbance");
  assert.ok(rim.deltaY > 0.005, `rim should raise a displaced berm (got ${rim.deltaY})`);
  assert.equal(far.deltaY, 0);
});

test("wet soil and heavier wheel loads dig deeper ruts, while rigid surfaces resist deformation", () => {
  const dry = makeField();
  const wet = makeField();
  const rigid = makeField();
  rigid.softness.fill(0);

  dry.imprintWheel({ x: 0, z: 0, radiusM: 4, depthM: 0.08, loadN: 3200, wetness: 0 });
  wet.imprintWheel({ x: 0, z: 0, radiusM: 4, depthM: 0.08, loadN: 5200, wetness: 1 });
  const rigidChanged = rigid.imprintWheel({ x: 0, z: 0, radiusM: 4, depthM: 0.08, loadN: 5200, wetness: 1 });

  assert.ok(wet.sample(0, 0).deltaY < dry.sample(0, 0).deltaY);
  assert.equal(rigidChanged, false);
  assert.equal(rigid.sample(0, 0).deltaY, 0);
});

test("repeated wheel passes compact asymptotically and respect maxDepthM bounds", () => {
  const field = makeField();
  for (let i = 0; i < 80; i++) {
    field.imprintWheel({ x: 0, z: 0, radiusM: 4, depthM: 0.12, loadN: 4500, slip: 0.8, wetness: 1 });
  }
  const s = field.sample(0, 0);
  assert.ok(s.deltaY < -0.4);
  assert.ok(s.deltaY >= -field.maxDepthM - 1e-6);
});

test("sculptAt supports crater, raise, smooth, dirty-region tracking, and full reset", () => {
  const field = makeField();
  field.sculptAt({ x: 10, z: -10, radiusM: 8, strengthM: 0.6, mode: "crater" });
  const dirty1 = field.consumeDirtyRegion();
  assert.ok(dirty1 && dirty1.minCol <= dirty1.maxCol && dirty1.minRow <= dirty1.maxRow);
  assert.equal(field.consumeDirtyRegion(), null, "dirty region should clear after consumption");
  assert.ok(field.sample(10, -10).deltaY < -0.2);

  field.sculptAt({ x: -12, z: 12, radiusM: 8, strengthM: 0.5, mode: "raise" });
  assert.ok(field.sample(-12, 12).deltaY > 0.2);

  const beforeSmooth = Math.abs(field.sample(10, -10).deltaY);
  field.sculptAt({ x: 10, z: -10, radiusM: 10, mode: "smooth" });
  assert.ok(Math.abs(field.sample(10, -10).deltaY) < beforeSmooth);

  field.reset();
  assert.equal(field.sample(10, -10).deltaY, 0);
  assert.equal(field.sample(-12, 12).deltaY, 0);
  const fullDirty = field.consumeDirtyRegion();
  assert.equal(fullDirty.minCol, 0);
  assert.equal(fullDirty.maxCol, field.cols);
});

test("sample returns inBounds=false outside grid bounds", () => {
  const field = makeField();
  assert.deepEqual(field.sample(999, -999), { deltaY: 0, disturbance: 0, softness: 0, inBounds: false });
});
