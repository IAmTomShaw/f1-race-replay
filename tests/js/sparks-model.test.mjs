import { test } from "node:test";
import assert from "node:assert/strict";

import { sparkRate, stepSpark } from "../../src/web/static/sparks-model.js";

const fast = { speedKph: 310, bottoming: 1, dropM: 0.02, wetness: 0 };
const spark = { x: 0, y: 1, z: 0, vx: 10, vy: 0, vz: 0, floor: 0, age: 0, life: 1 };

test("sparks need speed, a floor that touches the road, and a dry track", () => {
  assert.ok(sparkRate(fast) > 100);
  assert.equal(sparkRate({ ...fast, speedKph: 120 }), 0);
  assert.equal(sparkRate({ ...fast, bottoming: 0 }), 0);
  assert.equal(sparkRate({ ...fast, wetness: 1 }), 0);
});

test("a spark falls, bounces off the road and burns out", () => {
  const falling = stepSpark(spark, 0.1);
  assert.ok(falling.y < 1 && falling.vy < 0 && falling.x === 1);
  const bounced = stepSpark({ ...spark, y: 0.01, vy: -4 }, 0.1);
  assert.equal(bounced.y, 0);
  assert.ok(bounced.vy > 0);
  assert.equal(stepSpark({ ...spark, age: 0.95 }, 0.1), null);
});

test("stepping a spark leaves the original unchanged", () => {
  const before = { ...spark };
  stepSpark(spark, 0.1);
  assert.deepEqual(spark, before);
});

test("the plank also sparks when downforce presses the car low at top speed", () => {
  const pressed = { ...fast, bottoming: 0, dropM: 0.057 };
  assert.ok(sparkRate(pressed) > 20);
  assert.ok(sparkRate(pressed) < sparkRate(fast));
  assert.equal(sparkRate({ ...pressed, dropM: 0.03 }), 0);
});
