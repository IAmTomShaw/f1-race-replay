// Animated weather icons for the HUD, built as inline SVG from a few fixed parts
// (sun or moon, clouds, raindrops, gusts of wind). The animation lives in styles.css
// (.wx-* rules) and stops for people who prefer reduced motion. Markup is built only
// from the constants below, never from data, so it is safe to insert as HTML.

import { DEFAULT_CONDITION } from "./weather-model.js";

const SKIES = new Set(["clear", "partly_cloudy", "cloudy", "overcast"]);
const RAINS = new Set(["none", "drizzle", "rain"]);
const WINDS = new Set(["calm", "breezy", "windy"]);

const GUST_COUNT = { calm: 0, breezy: 2, windy: 3 };
const RAIN_DROPS = {
  drizzle: { xs: [22, 32, 42], top: 45, length: 3 },
  rain: { xs: [18, 25, 32, 39, 46], top: 44, length: 7 },
};
// Gust lines: start x, y, length. Below the sky when dry, beside the rain when wet.
const GUSTS_DRY = [
  [8, 50, 30],
  [14, 55, 34],
  [6, 60, 24],
];
const GUSTS_WET = [
  [47, 42, 11],
  [50, 48, 10],
  [46, 54, 12],
];

const SUN_RAYS = Array.from({ length: 8 }, (_, i) => {
  const a = (i * Math.PI) / 4;
  const [c, s] = [Math.cos(a), Math.sin(a)];
  return `<line x1="${(c * 10.5).toFixed(2)}" y1="${(s * 10.5).toFixed(2)}" x2="${(c * 14).toFixed(2)}" y2="${(s * 14).toFixed(2)}"/>`;
}).join("");

const place = (x, y, scale, inner) => `<g transform="translate(${x} ${y}) scale(${scale})">${inner}</g>`;

const sun = (x, y, scale) =>
  place(x, y, scale, `<g class="wx-sun"><g class="wx-rays">${SUN_RAYS}</g><circle r="7.5"/></g>`);

const moon = (x, y, scale) =>
  place(x, y, scale, `<path class="wx-moon" d="M6.5 -11.26A13 13 0 1 0 6.5 11.26A12 12 0 0 1 6.5 -11.26Z"/>`);

const stars = () =>
  `<circle class="wx-star" cx="52" cy="13" r="1.4"/><circle class="wx-star wx-star-late" cx="12" cy="44" r="1.1"/>`;

const cloud = (x, y, scale, tone) =>
  place(
    x,
    y,
    scale,
    `<g class="wx-drift${tone === "back" ? " wx-drift-slow" : ""}"><g class="wx-cloud wx-${tone}">` +
      `<circle cx="-10" cy="2" r="8"/><circle cx="0" cy="-4" r="11"/><circle cx="11" cy="2" r="8"/>` +
      `<rect x="-18" y="2" width="37" height="8" rx="4"/></g></g>`
  );

function drops(rain, slant) {
  const spec = RAIN_DROPS[rain];
  if (!spec) return "";
  const dx = slant ? -spec.length * 0.45 : 0;
  return spec.xs
    .map(
      (x, i) =>
        `<line class="wx-drop wx-d${i + 1}" x1="${x}" y1="${spec.top}" x2="${(x + dx).toFixed(2)}" y2="${spec.top + spec.length}"/>`
    )
    .join("");
}

function gusts(wind, raining) {
  const lines = (raining ? GUSTS_WET : GUSTS_DRY).slice(0, GUST_COUNT[wind]);
  return lines
    .map(([x, y, len], i) => `<path class="wx-gust wx-g${i + 1}" d="M${x} ${y}h${len}c4 0 6-5 2-6"/>`)
    .join("");
}

function sky(c, raining) {
  const light = (x, y, scale) => (c.is_night ? moon(x, y, scale) : sun(x, y, scale));
  if (raining) return cloud(22, 22, 0.7, "back") + cloud(34, 30, 0.95, "dark");
  if (c.sky === "partly_cloudy") return light(23, 21, 0.95) + cloud(36, 34, 0.85, "front");
  if (c.sky === "cloudy") return cloud(24, 24, 0.75, "back") + cloud(37, 34, 0.9, "front");
  if (c.sky === "overcast") return cloud(24, 24, 0.75, "back") + cloud(37, 34, 0.9, "dark");
  const windy = c.wind !== "calm";
  return light(32, windy ? 24 : 30, windy ? 1.1 : 1.25) + (c.is_night ? stars() : "");
}

/** Inline SVG markup for a set of conditions ({sky, rain, wind, is_night}). */
export function weatherIconSvg(condition) {
  const raw = { ...DEFAULT_CONDITION, ...condition };
  const c = {
    sky: SKIES.has(raw.sky) ? raw.sky : "clear",
    rain: RAINS.has(raw.rain) ? raw.rain : "none",
    wind: WINDS.has(raw.wind) ? raw.wind : "calm",
    is_night: raw.is_night === true,
  };
  const raining = c.rain !== "none";
  const slant = raining && c.wind !== "calm";
  const classes = ["wx-svg", `wx-${c.sky}`, raining ? `wx-${c.rain}` : "", slant ? "wx-slant" : ""]
    .filter(Boolean)
    .join(" ");
  return (
    `<svg class="${classes}" viewBox="0 0 64 64" aria-hidden="true" focusable="false">` +
    sky(c, raining) +
    drops(c.rain, slant) +
    gusts(c.wind, raining) +
    `</svg>`
  );
}
