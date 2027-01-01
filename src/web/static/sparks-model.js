// Titanium skid-block sparks: when they fly and how they move. No three.js, so Node can test it.

const MIN_SPEED_KPH = 170;
const FULL_SPEED_KPH = 300;
const MAX_SPARKS_PER_SECOND = 260;
// How far the car must sink before its skid plank brushes the road, and before it drags
const PLANK_TOUCH_M = 0.048;
const PLANK_DRAG_M = 0.085;
const GRAVITY = 9.81;
const BOUNCE = 0.35;

const clamp01 = (v) => Math.min(1, Math.max(0, v));

/**
 * Sparks per second from one car: it must be fast, low on its springs, and on a dryish road.
 * @param {{speedKph: number, bottoming: number, dropM: number, wetness: number}} car
 */
export function sparkRate({ speedKph, bottoming, dropM, wetness }) {
  const speed = clamp01((speedKph - MIN_SPEED_KPH) / (FULL_SPEED_KPH - MIN_SPEED_KPH));
  const contact = Math.max(clamp01(bottoming), clamp01((dropM - PLANK_TOUCH_M) / (PLANK_DRAG_M - PLANK_TOUCH_M)));
  return MAX_SPARKS_PER_SECOND * speed * contact * clamp01(1 - wetness * 1.5);
}

/** The spark after `dt` seconds, or null once it has burnt out. */
export function stepSpark(spark, dt) {
  const age = spark.age + dt;
  if (age >= spark.life) return null;
  const vy = spark.vy - GRAVITY * dt;
  const y = spark.y + vy * dt;
  const landed = y < spark.floor;
  return {
    ...spark,
    age,
    x: spark.x + spark.vx * dt,
    y: landed ? spark.floor : y,
    z: spark.z + spark.vz * dt,
    vy: landed ? Math.abs(vy) * BOUNCE : vy,
  };
}
