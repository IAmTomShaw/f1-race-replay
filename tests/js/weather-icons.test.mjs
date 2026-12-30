import { test } from "node:test";
import assert from "node:assert/strict";

import { DEFAULT_CONDITION } from "../../src/web/static/weather-model.js";
import { weatherIconSvg } from "../../src/web/static/weather-icons.js";

const icon = (overrides = {}) => weatherIconSvg({ ...DEFAULT_CONDITION, ...overrides });
const count = (svg, cls) => (svg.match(new RegExp(`class="[^"]*\\b${cls}\\b`, "g")) || []).length;

test("a sunny sky draws only the sun", () => {
  const svg = icon();

  assert.match(svg, /^<svg [^>]*viewBox="0 0 64 64"/);
  assert.match(svg, /aria-hidden="true"/);
  assert.equal(count(svg, "wx-sun"), 1);
  assert.equal(count(svg, "wx-cloud"), 0);
  assert.equal(count(svg, "wx-drop"), 0);
  assert.equal(count(svg, "wx-gust"), 0);
});

test("a clear night draws the moon instead of the sun", () => {
  const svg = icon({ is_night: true });

  assert.equal(count(svg, "wx-moon"), 1);
  assert.equal(count(svg, "wx-sun"), 0);
});

test("clouds build up from partly cloudy to overcast", () => {
  assert.equal(count(icon({ sky: "partly_cloudy" }), "wx-cloud"), 1);
  assert.equal(count(icon({ sky: "partly_cloudy" }), "wx-sun"), 1);
  assert.equal(count(icon({ sky: "cloudy" }), "wx-cloud"), 2);
  assert.equal(count(icon({ sky: "cloudy" }), "wx-sun"), 0);
  assert.match(icon({ sky: "overcast" }), /wx-overcast/);
});

test("drizzle falls in a few light drops, rain in more", () => {
  const drizzle = icon({ sky: "overcast", rain: "drizzle" });
  const rain = icon({ sky: "overcast", rain: "rain" });

  assert.equal(count(drizzle, "wx-drop"), 3);
  assert.match(drizzle, /wx-drizzle/);
  assert.equal(count(rain, "wx-drop"), 5);
  assert.match(rain, /wx-rain/);
});

test("wind adds gust lines, more of them when windy", () => {
  assert.equal(count(icon({ wind: "calm" }), "wx-gust"), 0);
  assert.equal(count(icon({ wind: "breezy" }), "wx-gust"), 2);
  assert.equal(count(icon({ wind: "windy" }), "wx-gust"), 3);
});

test("windy rain slants the drops", () => {
  assert.match(icon({ sky: "overcast", rain: "rain", wind: "windy" }), /class="wx-svg[^"]*\bwx-slant\b/);
  assert.doesNotMatch(icon({ sky: "overcast", rain: "rain" }), /wx-slant/);
});

test("unknown values fall back to a sunny icon", () => {
  const svg = weatherIconSvg({ sky: "volcanic", rain: "frogs", wind: "?" });

  assert.equal(count(svg, "wx-sun"), 1);
  assert.equal(count(svg, "wx-drop"), 0);
});
