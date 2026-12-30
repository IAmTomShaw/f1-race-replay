// Weather conditions for the replay: picks the sample for the current race time, names
// it for the HUD, and turns it into the atmosphere the 3D scene eases toward.
// Conditions come from the server (src/web/weather_conditions.py) as
// { sky, rain, wind, track, is_night }.

export const DEFAULT_CONDITION = Object.freeze({
  sky: "clear",
  rain: "none",
  wind: "calm",
  track: "dry",
  is_night: false,
});

const SKY_TITLES = {
  clear: "Sunny",
  partly_cloudy: "Partly cloudy",
  cloudy: "Cloudy",
  overcast: "Overcast",
};
const RAIN_TITLES = { drizzle: "Drizzle", rain: "Rain" };
const WIND_TAGS = { breezy: "Breezy", windy: "Windy" };

// Sky colours are sRGB.
const SKY_LOOKS = {
  clear: { cloudCover: 0, cloudShade: 1.0, sunIntensity: 2.2, hemiIntensity: 0.95, fogDensity: 0.00028, skyColor: [0.33, 0.62, 0.86] },
  partly_cloudy: { cloudCover: 0.4, cloudShade: 0.92, sunIntensity: 1.75, hemiIntensity: 0.9, fogDensity: 0.0003, skyColor: [0.42, 0.63, 0.8] },
  cloudy: { cloudCover: 0.75, cloudShade: 0.78, sunIntensity: 1.15, hemiIntensity: 0.82, fogDensity: 0.00034, skyColor: [0.45, 0.53, 0.63] },
  overcast: { cloudCover: 1.0, cloudShade: 0.6, sunIntensity: 0.8, hemiIntensity: 0.75, fogDensity: 0.0004, skyColor: [0.34, 0.4, 0.49] },
};
const RAIN_LOOKS = {
  none: { rainAmount: 0, extraFog: 0, sunScale: 1 },
  drizzle: { rainAmount: 0.35, extraFog: 0.00008, sunScale: 0.95 },
  rain: { rainAmount: 1, extraFog: 0.0002, sunScale: 0.8 },
};

// Wind speed (m/s) at which flags, clouds and rain show the strongest wind
const FULL_WIND_MS = 10;
// How quickly the scene eases toward new conditions (per second)
const DEFAULT_EASE_RATE = 0.9;

/**
 * The weather sample in effect at race time t: the latest one at or before t.
 * @param {Array<{t: number}> | undefined} timeline samples sorted by t
 * @param {number} t race time in seconds
 */
export function conditionAt(timeline, t) {
  if (!timeline?.length) return null;
  let current = timeline[0];
  for (const sample of timeline) {
    if (sample.t > t) break;
    current = sample;
  }
  return current;
}

/** The classified conditions of a sample, defaulting any that are missing. */
export function conditionOf(sample) {
  return { ...DEFAULT_CONDITION, ...(sample?.condition ?? {}) };
}

/**
 * HUD wording for a set of conditions.
 * @returns {{title: string, tags: string[]}}
 */
export function describeConditions(condition) {
  const c = { ...DEFAULT_CONDITION, ...condition };
  const skyTitle = c.sky === "clear" && c.is_night ? "Clear night" : SKY_TITLES[c.sky] ?? SKY_TITLES.clear;
  const tags = [];
  if (WIND_TAGS[c.wind]) tags.push(WIND_TAGS[c.wind]);
  if (c.track === "wet" && !RAIN_TITLES[c.rain]) tags.push("Wet track");
  return { title: RAIN_TITLES[c.rain] ?? skyTitle, tags };
}

/** A string that changes only when the conditions do. */
export function conditionKey(condition) {
  const c = { ...DEFAULT_CONDITION, ...condition };
  return [c.sky, c.rain, c.wind, c.track, c.is_night ? "night" : "day"].join("|");
}

/**
 * Wind as a scene-space vector (m/s) pointing where the wind blows to. FastF1 gives the
 * direction the wind comes from in degrees; north is taken as up the map (-z), since
 * track coordinates carry no true heading.
 */
export function windVector(directionDeg, speedMs) {
  if (!Number.isFinite(directionDeg) || !Number.isFinite(speedMs)) return { x: 0, z: 0 };
  const rad = (directionDeg * Math.PI) / 180;
  return { x: -Math.sin(rad) * speedMs, z: Math.cos(rad) * speedMs };
}

/** Target look of the 3D scene for a set of conditions and the measured wind. */
export function atmosphereFor(condition, windDirectionDeg, windSpeedMs) {
  const c = { ...DEFAULT_CONDITION, ...condition };
  const sky = SKY_LOOKS[c.sky] ?? SKY_LOOKS.clear;
  const rain = RAIN_LOOKS[c.rain] ?? RAIN_LOOKS.none;
  const wind = windVector(windDirectionDeg, windSpeedMs);
  const speed = Number.isFinite(windSpeedMs) ? Math.max(0, windSpeedMs) : 0;
  return {
    rainAmount: rain.rainAmount,
    cloudCover: sky.cloudCover,
    cloudShade: sky.cloudShade,
    sunIntensity: sky.sunIntensity * rain.sunScale * (c.is_night ? 0.67 : 1),
    hemiIntensity: sky.hemiIntensity * (c.is_night ? 0.68 : 1),
    fogDensity: sky.fogDensity + rain.extraFog,
    skyColor: c.is_night ? [0.035, 0.058, 0.12] : [...sky.skyColor],
    daylight: c.is_night ? 0 : 1,
    wetness: c.track === "wet" ? 1 : 0,
    windX: wind.x,
    windZ: wind.z,
    windStrength: Math.min(1, speed / FULL_WIND_MS),
  };
}

/**
 * One easing step from the current atmosphere toward the target; returns a new object.
 * With no current atmosphere, starts at the target.
 */
export function approachAtmosphere(current, target, dt, rate = DEFAULT_EASE_RATE) {
  if (!current) return { ...target, skyColor: [...target.skyColor] };
  const k = 1 - Math.exp(-rate * Math.max(0, dt));
  const next = {};
  for (const [key, goal] of Object.entries(target)) {
    const from = current[key];
    next[key] = Array.isArray(goal)
      ? goal.map((g, i) => from[i] + (g - from[i]) * k)
      : from + (goal - from) * k;
  }
  return next;
}
