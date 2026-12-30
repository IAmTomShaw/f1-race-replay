// What the replay should sound like at this moment, given the camera view: which cars
// you hear, how loud, from which side, at what pitch, plus wind, rain, crowd and rotor
// noise. Pure maths, no Web Audio: race-audio.js plays the mix from recordings.
//
// Each camera view is a different microphone ("soundscape"):
//   Orbit 3D  - a trackside mic where the camera looks; zooming out widens what it hears
//   Chase     - a mic on the chase camera, with some wind
//   Car Detail - only the selected engine, from outside the cockpit
//   Onboard   - inside the selected car: its engine up front, wind rising with speed
//   Heli TV   - a broadcast mic on the car being filmed, with helicopter rotor noise
//   Top Map   - the race as a distant, muffled rumble from the pit wall
// Without a 3D view there are no positions, so only the selected car's engine plays.

export const SOUNDSCAPES = Object.freeze({
  orbit: { label: "Trackside mic", mic: "focus", followsCar: false, cockpit: false, engineLevel: 1, refDistance: 30, refPerCameraMetre: 0.15, rolloff: 1, wind: 0, crowd: 1, rain: 0.8, rotor: 0, busCutoff: 18000 },
  chase: { label: "Chase cam", mic: "camera", followsCar: true, cockpit: false, engineLevel: 0.9, refDistance: 14, refPerCameraMetre: 0, rolloff: 1, wind: 0.35, crowd: 0.8, rain: 1, rotor: 0, busCutoff: 18000 },
  detail: { label: "Car detail", mic: "car", followsCar: true, cockpit: false, engineLevel: 1, refDistance: 10, refPerCameraMetre: 0, rolloff: 1, wind: 0.2, crowd: 0.25, rain: 0.8, rotor: 0, busCutoff: 18000 },
  onboard: { label: "Cockpit", mic: "car", followsCar: true, cockpit: true, engineLevel: 1, refDistance: 10, refPerCameraMetre: 0, rolloff: 1.4, wind: 1, crowd: 0.4, rain: 0.9, rotor: 0, busCutoff: 18000 },
  heli: { label: "TV helicopter", mic: "focus", followsCar: true, cockpit: false, engineLevel: 0.75, refDistance: 60, refPerCameraMetre: 0, rolloff: 1, wind: 0, crowd: 0.5, rain: 0.5, rotor: 0.5, busCutoff: 9000 },
  top: { label: "Pit wall", mic: "focus", followsCar: false, cockpit: false, engineLevel: 0.3, refDistance: 150, refPerCameraMetre: 0.15, rolloff: 1, wind: 0, crowd: 0.3, rain: 0.4, rotor: 0, busCutoff: 1400 },
  engineOnly: { label: "Onboard engine", mic: "car", followsCar: true, cockpit: true, engineLevel: 1, refDistance: 10, refPerCameraMetre: 0, rolloff: 1, wind: 0.6, crowd: 0, rain: 0, rotor: 0, busCutoff: 18000 },
});

const SPEED_OF_SOUND_MS = 343;
const V6_CYLINDERS = 6;
const V8_CYLINDERS = 8;

// F1 power unit: idle around 4,200 rpm, upshifts near 11,800, limiter at 12,000.
// Speed (km/h) at the top of each gear, 1st to 8th, for a typical circuit.
const F1_IDLE_RPM = 4200;
const F1_SHIFT_RPM = 11800;
const F1_LIMIT_RPM = 12000;
const GEAR_TOP_KPH = [95, 135, 165, 195, 228, 260, 292, 340];

// The safety car is a road-going V8
const SC_IDLE_RPM = 900;
const SC_BASE_RPM = 1500;
const SC_RPM_PER_KPH = 28;
const SC_LIMIT_RPM = 7000;

const PAN_WIDTH = 0.9;
const MAX_DOPPLER = 2;
const MIN_DOPPLER = 0.5;
const COCKPIT_GAIN = 1;
const HELD_VOICE_BONUS = 1.25; // keeps a voice on its car unless another is clearly louder
const MIN_AUDIBLE_GAIN = 0.002;
const CROWD_REF_M = 60;
const CROWD_EXCITEMENT_RADIUS_M = 180;
const CROWD_FULL_EXCITEMENT_CARS = 4;
const WIND_FULL_KPH = 330;
// Engines fade out above 2x playback and are silent from 8x
const ENGINE_FULL_SPEED = 2;
const ENGINE_SILENT_SPEED = 8;

// Volume bar (0-100 %): squared so equal steps sound like equal changes, and above
// unity near the top because the mix is quiet next to other audio
export const DEFAULT_VOLUME_PERCENT = 80;
const MAX_VOLUME_GAIN = 2.5;

const STILL = Object.freeze({ x: 0, y: 0, z: 0 });
const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
const finiteOr = (v, fallback) => (Number.isFinite(v) ? v : fallback);
const distance = (a, b) => Math.hypot(a.x - b.x, a.y - b.y, a.z - b.z);

/** Engine speed of an F1 car from its road speed (km/h) and gear. */
export function engineRpm(speedKph, gear) {
  const g = Math.round(finiteOr(gear, 0));
  if (g < 1) return F1_IDLE_RPM;
  const top = GEAR_TOP_KPH[Math.min(g, GEAR_TOP_KPH.length) - 1];
  return clamp((Math.max(0, finiteOr(speedKph, 0)) / top) * F1_SHIFT_RPM, F1_IDLE_RPM, F1_LIMIT_RPM);
}

/** Engine speed of the safety car from its road speed (km/h). */
export function safetyCarRpm(speedKph) {
  return clamp(SC_BASE_RPM + Math.max(0, finiteOr(speedKph, 0)) * SC_RPM_PER_KPH, SC_IDLE_RPM, SC_LIMIT_RPM);
}

/** Cylinder firings per second of a four-stroke engine: the note you hear. */
export function firingFrequency(rpm, cylinders) {
  return (rpm / 60) * (cylinders / 2);
}

/**
 * Pitch factor heard at `listener` from a source moving at `sourceVelocity` (m/s
 * vectors). Above 1 when the source approaches, below 1 when it leaves.
 */
export function dopplerFactor(source, sourceVelocity, listener, listenerVelocity) {
  const d = distance(source, listener);
  if (d < 1e-6) return 1;
  const ux = (listener.x - source.x) / d;
  const uy = (listener.y - source.y) / d;
  const uz = (listener.z - source.z) / d;
  const towardListener = sourceVelocity.x * ux + sourceVelocity.y * uy + sourceVelocity.z * uz;
  const awayFromSource = listenerVelocity.x * ux + listenerVelocity.y * uy + listenerVelocity.z * uz;
  return clamp((SPEED_OF_SOUND_MS - awayFromSource) / (SPEED_OF_SOUND_MS - towardListener), MIN_DOPPLER, MAX_DOPPLER);
}

/** Inverse-distance loudness: 1 within refDistance, then falling off. */
export function distanceGain(d, refDistance, rolloff) {
  if (d <= refDistance) return 1;
  return refDistance / (refDistance + rolloff * (d - refDistance));
}

/** Left (-1) to right (+1) placement of a source, using the camera's right vector. */
export function stereoPan(source, listener, right) {
  const dx = source.x - listener.x;
  const dz = source.z - listener.z;
  const len = Math.hypot(dx, dz);
  const rightLen = Math.hypot(right.x, right.z);
  if (len < 1e-6 || rightLen < 1e-6) return 0;
  return clamp((dx * right.x + dz * right.z) / (len * rightLen), -1, 1) * PAN_WIDTH;
}

/** Output gain for a volume bar position in percent. */
export function volumeGain(percent) {
  const share = clamp(finiteOr(percent, DEFAULT_VOLUME_PERCENT), 0, 100) / 100;
  return MAX_VOLUME_GAIN * share * share;
}

/** A saved volume in percent, or null when it is missing or not a number from 0 to 100. */
export function parseVolume(raw) {
  if (raw === null || raw === undefined || String(raw).trim() === "") return null;
  const percent = Number(raw);
  return Number.isFinite(percent) && percent >= 0 && percent <= 100 ? Math.round(percent) : null;
}

/** Engine loudness for the playback state: silent when paused or fast-forwarding. */
export function engineBusLevel(isPlaying, playbackSpeed) {
  if (!isPlaying) return 0;
  const speed = finiteOr(playbackSpeed, 1);
  return clamp(1 - (speed - ENGINE_FULL_SPEED) / (ENGINE_SILENT_SPEED - ENGINE_FULL_SPEED), 0, 1);
}

/**
 * Gives the loudest candidates a voice each, keeping every voice on the car it already
 * follows while that car stays among the loudest (so voices do not hop and click).
 * @param {Array<string|number|null>} previous car id per voice from the last update
 * @param {Array<{id: string|number, score: number}>} candidates
 * @param {number} slots number of voices
 * @returns {Array<string|number|null>} car id per voice, null for a silent voice
 */
export function assignVoices(previous, candidates, slots) {
  const held = new Set(previous.filter((id) => id !== null && id !== undefined));
  const chosen = candidates
    .filter((c) => c.score > MIN_AUDIBLE_GAIN)
    .map((c) => ({ id: c.id, score: c.score * (held.has(c.id) ? HELD_VOICE_BONUS : 1) }))
    .sort((a, b) => b.score - a.score)
    .slice(0, slots)
    .map((c) => c.id);
  const chosenSet = new Set(chosen);
  const kept = Array.from({ length: slots }, (_, i) => (chosenSet.has(previous[i]) ? previous[i] : null));
  const keptSet = new Set(kept);
  const incoming = chosen.filter((id) => !keptSet.has(id));
  return kept.map((id) => id ?? incoming.shift() ?? null);
}

const throttleShare = (throttle) => clamp(finiteOr(throttle, 0) / 100, 0, 1);
// Off the throttle an engine is quieter and duller
const throttleGain = (share) => 0.55 + 0.45 * share;
const throttleCutoff = (share) => 1600 + 12400 * share;
// Distance takes the top end off a sound
const airCutoff = (d, ref) => 600 + 15400 / (1 + d / (ref * 3));

function velocityOf(source, speedKph = source.speedKph) {
  const f = source.forward;
  if (!f) return STILL;
  const ms = Math.max(0, finiteOr(speedKph, 0)) / 3.6;
  return { x: f.x * ms, y: f.y * ms, z: f.z * ms };
}

function micPosition(snap, scape, hero) {
  if (scape.mic === "focus") return snap.focus;
  if (scape.mic === "car" && hero?.pos) return hero.pos;
  return snap.camera;
}

function spatialVoice(id, kind, baseFrequency, share, source, mic, micVelocity, right, ref, rolloff) {
  const d = distance(source.pos, mic);
  return {
    id,
    kind,
    frequency: baseFrequency * dopplerFactor(source.pos, velocityOf(source), mic, micVelocity),
    gain: distanceGain(d, ref, rolloff) * throttleGain(share),
    pan: stereoPan(source.pos, mic, right),
    cutoff: Math.min(throttleCutoff(share), airCutoff(d, ref)),
    throttle: share,
  };
}

/** How close the nearest grandstand is (0-1), and how much the cars there excite it (0-1). */
function crowdNear(stands, mic, cars) {
  if (!mic || !stands?.length) return { proximity: 0, excitement: 0 };
  const nearest = stands.reduce((best, stand) => (distance(stand, mic) < distance(best, mic) ? stand : best));
  const passing = cars.filter((c) => c.pos && distance(c.pos, nearest) < CROWD_EXCITEMENT_RADIUS_M).length;
  return {
    proximity: CROWD_REF_M / (CROWD_REF_M + distance(nearest, mic)),
    excitement: Math.min(1, passing / CROWD_FULL_EXCITEMENT_CARS),
  };
}

/**
 * @param {{
 *   mode: string, selected: number,
 *   camera: {x,y,z}|null, right: {x,y,z}|null, focus: {x,y,z}|null,
 *   cars: Array<{id: number, present: boolean, speedKph: number, gear: number, throttle: number,
 *                pos: {x,y,z}|null, forward: {x,y,z}|null}>,
 *   safetyCar: {pos: {x,y,z}, forward: {x,y,z}, speedKph: number}|null,
 *   stands: Array<{x,y,z}>, rain: number,
 * }} snap
 */
export function mixSoundscape(snap) {
  const has3d = Boolean(snap.camera && snap.focus && snap.right);
  const scape = has3d ? SOUNDSCAPES[snap.mode] ?? SOUNDSCAPES.orbit : SOUNDSCAPES.engineOnly;
  const solo = snap.mode === "detail";
  const running = snap.cars.filter((c) => c.present && (!solo || c.id === snap.selected));
  const hero = running.find((c) => c.id === snap.selected) ?? null;
  const mic = has3d ? micPosition(snap, scape, hero) : null;
  const micVelocity = scape.followsCar && hero ? velocityOf(hero) : STILL;
  const ref = scape.refDistance + (has3d ? scape.refPerCameraMetre * distance(snap.camera, snap.focus) : 0);

  const engines = [];
  for (const c of running) {
    const base = firingFrequency(engineRpm(c.speedKph, c.gear), V6_CYLINDERS);
    const share = throttleShare(c.throttle);
    if (scape.cockpit && c === hero) {
      engines.push({ id: c.id, kind: "f1", frequency: base, gain: COCKPIT_GAIN * throttleGain(share), pan: 0, cutoff: throttleCutoff(share), throttle: share });
    } else if (mic && c.pos) {
      engines.push(spatialVoice(c.id, "f1", base, share, c, mic, micVelocity, snap.right, ref, scape.rolloff));
    }
  }
  const sc = snap.safetyCar;
  if (!solo && mic && sc?.pos) {
    const base = firingFrequency(safetyCarRpm(sc.speedKph), V8_CYLINDERS);
    engines.push(spatialVoice("safety_car", "safety_car", base, 0.6, sc, mic, micVelocity, snap.right, ref, scape.rolloff));
  }
  const engineLevel = scape.engineLevel;
  const levelled = engines.map((e) => ({ ...e, gain: e.gain * engineLevel })).sort((a, b) => b.gain - a.gain);

  const { proximity, excitement } = crowdNear(snap.stands, mic, running);
  const heroSpeed = hero ? Math.max(0, finiteOr(hero.speedKph, 0)) : 0;
  return {
    label: scape.label,
    cockpit: scape.cockpit,
    busCutoff: scape.busCutoff,
    engines: levelled,
    ambience: {
      wind: scape.wind * Math.min(1, (heroSpeed / WIND_FULL_KPH) ** 2),
      rain: scape.rain * clamp(finiteOr(snap.rain, 0), 0, 1),
      crowd: scape.crowd * proximity * (0.45 + 0.55 * excitement),
      cheer: scape.crowd * proximity * excitement,
      rotor: scape.rotor,
    },
  };
}
