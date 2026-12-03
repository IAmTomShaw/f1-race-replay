import { test } from "node:test";
import assert from "node:assert/strict";

import { carTelemetryAt } from "../../src/web/static/frame-telemetry.js";

const FLOATS_PER_SLOT = 8;

// Two frames, a header slot and two drivers; driver 2 has retired (no position)
function buffer() {
  const slots = 3;
  const floats = new Float32Array(2 * slots * FLOATS_PER_SLOT).fill(NaN);
  const slot = (frame, s) => (frame * slots + s) * FLOATS_PER_SLOT;
  const d1 = slot(1, 1);
  floats.set([12, 3, -40, 287.5, 99, 0, 7 * 10000 + 2 * 100 + 7, 0], d1);
  return { floats, slots };
}

test("reads speed, throttle and gear of every driver in a frame", () => {
  const { floats, slots } = buffer();

  const [first, second] = carTelemetryAt(floats, 1, slots, FLOATS_PER_SLOT);

  assert.deepEqual(first, { id: 0, present: true, speedKph: 287.5, throttle: 99, gear: 7 });
  assert.deepEqual(second, { id: 1, present: false, speedKph: 0, throttle: 0, gear: 0 });
});

test("clamps the frame index into the buffer", () => {
  const { floats, slots } = buffer();

  assert.equal(carTelemetryAt(floats, 99, slots, FLOATS_PER_SLOT)[0].speedKph, 287.5);
  assert.equal(carTelemetryAt(floats, -3, slots, FLOATS_PER_SLOT)[0].present, false);
});
