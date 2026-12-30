import { test } from "node:test";
import assert from "node:assert/strict";

import {
  DEFAULT_CONDITION,
  approachAtmosphere,
  atmosphereFor,
  conditionAt,
  conditionKey,
  conditionOf,
  describeConditions,
  windVector,
} from "../../src/web/static/weather-model.js";

const condition = (overrides = {}) => ({ ...DEFAULT_CONDITION, ...overrides });

test("conditionAt returns the latest sample at or before the race time", () => {
  const timeline = [{ t: 0 }, { t: 60 }, { t: 120 }];

  assert.equal(conditionAt(timeline, 90), timeline[1]);
  assert.equal(conditionAt(timeline, 120), timeline[2]);
  assert.equal(conditionAt(timeline, -5), timeline[0]);
});

test("conditionAt returns null without weather data", () => {
  assert.equal(conditionAt([], 10), null);
  assert.equal(conditionAt(undefined, 10), null);
});

test("conditionOf fills in a sample without classified conditions", () => {
  assert.deepEqual(conditionOf({ t: 0 }), DEFAULT_CONDITION);
  assert.deepEqual(conditionOf(null), DEFAULT_CONDITION);
  assert.equal(conditionOf({ condition: { rain: "rain" } }).rain, "rain");
});

test("describeConditions names rain before the sky", () => {
  assert.equal(describeConditions(condition({ rain: "rain", sky: "overcast" })).title, "Rain");
  assert.equal(describeConditions(condition({ rain: "drizzle", sky: "overcast" })).title, "Drizzle");
});

test("describeConditions names the sky by day and by night", () => {
  assert.equal(describeConditions(condition()).title, "Sunny");
  assert.equal(describeConditions(condition({ is_night: true })).title, "Clear night");
  assert.equal(describeConditions(condition({ sky: "partly_cloudy" })).title, "Partly cloudy");
  assert.equal(describeConditions(condition({ sky: "cloudy" })).title, "Cloudy");
  assert.equal(describeConditions(condition({ sky: "overcast" })).title, "Overcast");
});

test("describeConditions tags wind and a track that is still wet", () => {
  assert.deepEqual(describeConditions(condition({ wind: "windy" })).tags, ["Windy"]);
  assert.deepEqual(describeConditions(condition({ wind: "breezy", track: "wet" })).tags, ["Breezy", "Wet track"]);
  // While it rains, "wet track" adds nothing
  assert.deepEqual(describeConditions(condition({ rain: "rain", track: "wet" })).tags, []);
});

test("conditionKey changes only when the conditions change", () => {
  assert.equal(conditionKey(condition()), conditionKey(condition()));
  assert.notEqual(conditionKey(condition()), conditionKey(condition({ wind: "windy" })));
  assert.notEqual(conditionKey(condition()), conditionKey(condition({ is_night: true })));
});

test("windVector points where the wind blows to, with north up the map (-z)", () => {
  const fromNorth = windVector(0, 5);
  assert.ok(Math.abs(fromNorth.x) < 1e-9);
  assert.ok(Math.abs(fromNorth.z - 5) < 1e-9);

  const fromWest = windVector(270, 4);
  assert.ok(Math.abs(fromWest.x - 4) < 1e-9);
  assert.ok(Math.abs(fromWest.z) < 1e-9);

  assert.deepEqual(windVector(null, 5), { x: 0, z: 0 });
});

test("atmosphereFor is dry and bright in sunshine", () => {
  const sunny = atmosphereFor(condition(), 0, 0);

  assert.equal(sunny.rainAmount, 0);
  assert.equal(sunny.wetness, 0);
  assert.equal(sunny.windStrength, 0);
});

test("clear nights are darker than clear days", () => {
  const day = atmosphereFor(condition(), 0, 0);
  const night = atmosphereFor(condition({ is_night: true }), 0, 0);

  assert.equal(day.daylight, 1);
  assert.equal(night.daylight, 0);
  assert.ok(night.sunIntensity < day.sunIntensity);
  assert.ok(night.skyColor.every((channel, i) => channel < day.skyColor[i]));
});

test("atmosphereFor rains harder in rain than in drizzle", () => {
  const drizzle = atmosphereFor(condition({ rain: "drizzle", sky: "overcast", track: "wet" }), 0, 0);
  const rain = atmosphereFor(condition({ rain: "rain", sky: "overcast", track: "wet" }), 0, 0);

  assert.ok(drizzle.rainAmount > 0);
  assert.ok(rain.rainAmount > drizzle.rainAmount);
  assert.ok(rain.fogDensity > drizzle.fogDensity);
  assert.equal(rain.wetness, 1);
});

test("atmosphereFor adds cloud and dims the sun as the sky clouds over", () => {
  const skies = ["clear", "partly_cloudy", "cloudy", "overcast"].map((sky) =>
    atmosphereFor(condition({ sky }), 0, 0)
  );

  for (let i = 1; i < skies.length; i++) {
    assert.ok(skies[i].cloudCover > skies[i - 1].cloudCover);
    assert.ok(skies[i].sunIntensity < skies[i - 1].sunIntensity);
  }
});

test("atmosphereFor scales wind strength with wind speed", () => {
  const atmosphere = atmosphereFor(condition({ wind: "windy" }), 270, 7.5);

  assert.ok(Math.abs(atmosphere.windX - 7.5) < 1e-9);
  assert.ok(atmosphere.windStrength > 0.5 && atmosphere.windStrength <= 1);
  assert.equal(atmosphereFor(condition(), 0, 40).windStrength, 1);
});

test("approachAtmosphere eases toward the target without mutating its inputs", () => {
  const from = atmosphereFor(condition(), 0, 0);
  const to = atmosphereFor(condition({ rain: "rain", sky: "overcast", track: "wet" }), 0, 0);
  const fromCopy = structuredClone(from);

  const step = approachAtmosphere(from, to, 0.5);

  assert.deepEqual(from, fromCopy);
  assert.ok(step.rainAmount > from.rainAmount && step.rainAmount < to.rainAmount);
  assert.ok(step.skyColor[0] > from.skyColor[0] && step.skyColor[0] < to.skyColor[0]);
  assert.notEqual(step.skyColor, to.skyColor);
});

test("approachAtmosphere settles on the target and starts there without a previous state", () => {
  const to = atmosphereFor(condition({ sky: "cloudy" }), 90, 3);

  const settled = approachAtmosphere(atmosphereFor(condition(), 0, 0), to, 60);
  for (const [key, value] of Object.entries(to)) {
    if (Array.isArray(value)) continue;
    assert.ok(Math.abs(settled[key] - value) < 1e-6, key);
  }
  assert.deepEqual(approachAtmosphere(null, to, 0.1), to);
});
