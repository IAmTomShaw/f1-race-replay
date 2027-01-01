// Runs the replay's JavaScript calculation modules and writes their inputs and outputs as JSON.
// parity_test.cpp feeds the same inputs to the C++ core and compares.
//   node make_fixtures.mjs <output.json>
import { writeFileSync } from "node:fs";

const web = (file) => import(new URL(`../../src/web/static/${file}`, import.meta.url));
const [suspension, terrain, shadows, sky, weather, surfaces, clouds, sparks, telemetry, audio, layout, edges, details, venues, scenarios] =
  await Promise.all([
    "suspension-physics.js", "terrain-deformation-model.js", "soft-shadows-model.js", "hdri-sky-model.js",
    "weather-model.js", "surface-recipes.js", "cloud-noise.js", "sparks-model.js", "frame-telemetry.js",
    "race-audio-model.js", "trackside-layout.js", "circuit-edge-layout.js", "circuit-details.js", "venue-profiles.js",
    "race-scenarios.js",
  ].map(web));

// Repeatable "random" numbers
let state = 12345;
const random = (lo = 0, hi = 1) => {
  state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
  return lo + (state / 4294967296) * (hi - lo);
};
const times = (n, make) => Array.from({ length: n }, (_, i) => make(i));

function suspensionCases() {
  const rig = new suspension.F1SuspensionRig();
  return times(600, (i) => {
    if (i === 300) rig.reset();
    rig.enabled = i < 500 || i > 520;
    const input = {
      dt: i % 50 === 0 ? 0.2 : random(0.004, 0.04), speedMs: random(0, 95), latAccel: random(-60, 60),
      brakePct: i % 3 ? 0 : random(0, 100), throttlePct: random(0, 100), drsOpen: i % 7 === 0,
      roadHeights: times(4, () => random(-0.05, 0.05)), kerbHits: times(4, () => (i % 5 ? 0 : random())),
      ...(i % 4 ? { longAccel: random(-50, 20) } : {}), ...(i % 6 ? { yawRate: random(-1, 1) } : {}),
      ...(i % 2 ? { surfaceTime: i / 60 } : {}),
    };
    return { reset: i === 300, enabled: rig.enabled, input, pose: rig.step(input) };
  });
}

function dynamicsCases() {
  return times(40, (i) => {
    const input = {
      prevForward: { x: random(-1, 1), y: 0, z: random(-1, 1) }, currForward: { x: random(-1, 1), y: 0, z: random(-1, 1) },
      prevSpeedMs: random(0, 90), currSpeedMs: random(0, 90), dt: i ? random(0.01, 0.1) : 0,
    };
    return { input, output: suspension.estimateCarDynamics(input) };
  });
}

function terrainCase() {
  const config = { xMin: -60, xMax: 60, zMin: -40, zMax: 45, cols: 30, rows: 22 };
  const field = new terrain.TerrainDeformationField(config);
  const softness = times(60, () => [Math.floor(random(0, 31)), Math.floor(random(0, 23)), random(-0.2, 1.2)]);
  for (const s of softness) field.setSoftnessAt(...s);
  const modes = ["crater", "depress", "raise", "smooth"];
  const steps = times(240, (i) => {
    const at = { x: random(-75, 75), z: random(-55, 60) };
    const step = i % 3
      ? { wheel: { ...at, radiusM: i % 2 ? random(0.5, 9) : undefined, loadN: random(0, 9000), slip: random(), wetness: random(), depthM: random(0, 0.4) } }
      : { sculpt: { ...at, radiusM: random(1, 20), strengthM: random(0.1, 1), mode: modes[(i / 3) % 4], ignoreSoftness: i % 2 === 0 } };
    const changed = step.wheel ? field.imprintWheel(step.wheel) : field.sculptAt(step.sculpt);
    return { ...step, changed, dirty: i % 10 === 9 ? field.consumeDirtyRegion() : undefined };
  });
  const samples = times(80, () => {
    const [x, z] = [random(-70, 70), random(-50, 55)];
    return { x, z, output: field.sample(x, z) };
  });
  return { config, softness, steps, samples, imprints: field.totalImprints, deltas: [...field.deltas], disturbance: [...field.disturbance] };
}

function shadowCases() {
  return {
    rigs: times(40, (i) => {
      const v = (r) => [random(-r, r), random(-r / 10, r), random(-r, r)];
      const input = {
        focus: v(900), cameraPos: v(i % 2 ? 60 : 2000), sunDir: i === 3 ? [0.01, 1, 0.02] : v(1), circuitSpan: random(100, 3000),
        cloudCover: random(), rainAmount: random(), daylight: random(), softEnabled: i % 5 !== 0,
      };
      return { input, output: shadows.computeShadowRigConfig(input) };
    }),
    contacts: times(20, (i) => {
      const input = { rideHeightDeltaM: random(-0.2, 0.2), cloudCover: random(), daylight: random(), softEnabled: i !== 4 };
      return { input, output: shadows.computeContactShadowParams(input) };
    }),
  };
}

const CONDITIONS = ["clear", "partly_cloudy", "cloudy", "overcast", "unknown"].flatMap((skyName) =>
  ["none", "drizzle", "rain"].flatMap((rain) => [false, true].map((is_night) => ({
    sky: skyName, rain, wind: is_night ? "breezy" : rain === "rain" ? "windy" : "calm", track: rain === "none" && !is_night ? "dry" : "wet", is_night,
  }))));

function weatherCases() {
  let eased = null;
  return CONDITIONS.map((condition, i) => {
    const wind = i % 4 ? [random(0, 360), random(0, 14)] : [null, null];
    const target = weather.atmosphereFor(condition, wind[0] ?? NaN, wind[1] ?? NaN);
    const dt = random(0, 2);
    eased = weather.approachAtmosphere(eased, target, dt);
    const params = sky.computeHdriSkyParams(eased);
    return {
      condition, wind, dt, target, eased, params, text: weather.describeConditions(condition), key: weather.conditionKey(condition),
      signature: sky.hdriStateSignature(eased), light: sky.skylightParams(params),
      image: i % 5 ? undefined : [...sky.buildEquirectangularHdriBuffer(32, 16, params)],
    };
  });
}

function telemetryCase() {
  const format = { floats_per_slot: 8, slots_per_frame: 5, num_frames: 30, fps: 12.5 };
  const floats = new Float32Array(times(8 * 5 * 30, () => random(0, 330)));
  for (let f = 0; f < 30; f++) {
    floats[f * 40 + 1] = 1 + Math.floor(f / 6);
    for (let d = 0; d < 4; d++) floats[f * 40 + (1 + d) * 8 + 6] = (1 + Math.floor(f / 6)) * 10000 + (d + 1) * 100 + (f % 9);
    if (f % 7 === 3) floats[f * 40 + 16] = NaN;
  }
  const frames = [-4, 0, 3, 7.9, 10, 29, 99].map((frame) => ({ frame, cars: telemetry.carTelemetryAt(floats, frame, 5, 8) }));
  const laps = [0, 1, 2, 4, 5, 9].map((lap) => ({ lap, frame: telemetry.firstFrameAtLap(floats, format, lap) }));
  return { format, floats: [...floats].map((v) => (Number.isFinite(v) ? v : null)), frames, laps };
}

function audioCases() {
  const point = (r) => ({ x: random(-r, r), y: random(0, 20), z: random(-r, r) });
  const mixes = ["orbit", "chase", "onboard", "heli", "top", "detail", "unknown", "no3d"].flatMap((mode) => times(4, (k) => {
    const flat = mode === "no3d";
    const snap = {
      mode, selected: k === 3 ? 99 : k, camera: flat ? null : point(300), right: flat ? null : { x: random(-1, 1), y: 0, z: random(-1, 1) },
      focus: flat ? null : point(300), rain: random(), stands: k === 2 ? [] : times(3, () => point(400)),
      cars: times(8, (id) => ({
        id, present: id !== 5, speedKph: random(0, 340), gear: Math.floor(random(0, 9)), throttle: random(0, 100),
        pos: flat ? null : point(400), forward: flat ? null : { x: random(-1, 1), y: 0, z: random(-1, 1) },
      })),
      safetyCar: k % 2 && !flat ? { pos: point(200), forward: { x: 0, y: 0, z: 1 }, speedKph: 140 } : null,
    };
    return { snap, mix: audio.mixSoundscape(snap) };
  }));
  let previous = [null, null, null, null];
  const voices = times(30, () => {
    const candidates = times(9, (id) => ({ id, score: random() < 0.3 ? 0.001 : random() }));
    const before = previous;
    previous = audio.assignVoices(previous, candidates, 4);
    return { previous: before, candidates, slots: 4, output: previous };
  });
  return {
    mixes, voices,
    volumes: [0, 1, 37, 80, 100, 140, -5].map((percent) => [percent, audio.volumeGain(percent)]),
    buses: [[true, 1], [true, 4], [true, 8], [true, 16], [false, 1]].map(([on, speed]) => [on, speed, audio.engineBusLevel(on, speed)]),
  };
}

function makeTrack(n, corners, seed) {
  const x = [], y = [], z = [];
  for (let i = 0; i < n; i++) {
    const a = (i / n) * Math.PI * 2;
    const r = 420 + 130 * Math.sin(3 * a + seed) + 60 * Math.cos(5 * a);
    x.push(Math.cos(a) * r * 1.3);
    z.push(Math.sin(a) * r);
    y.push(8 * Math.sin(2 * a));
  }
  const at = (i) => ({ number: String(i), x: x[i] + 3, y: y[i], z: z[i] - 2 });
  return { x, y, z, width_m: 14, length_m: 4300, corners: corners ? times(12, (k) => at(Math.floor((k * n) / 12))) : [] };
}

function trackCases() {
  return [makeTrack(700, true, 0), makeTrack(1500, false, 1), makeTrack(20, false, 2)].map((track) => ({
    track, stands: layout.planGrandstands(track),
    edges: [3.95, 7.5, 11.5, 20].map((setback) => ({ setback, segments: edges.planCircuitEdges(track, setback) })),
  }));
}

function venueCases() {
  const locations = ["Yas Island", "Melbourne", "Spielberg", "Baku", "Sakhir", "Spa-Francorchamps", "São Paulo", "Montréal", "Shanghai",
    "Le Castellet", "Hockenheim", "Nürburgring", "Silverstone", "Budapest", "Imola", "Monza", "Mugello", "Suzuka", "Mexico City",
    "Monte-Carlo", "Zandvoort", "Portimão", "Losail", "Sochi", "Jeddah", "Marina Bay", "Montmeló", "Madrid", "Istanbul", "Austin",
    "Las Vegas", "Miami Gardens", "Nowhere", "", "  MONACO  "];
  const events = ["Abu Dhabi Grand Prix", "Spanish Grand Prix", "São Paulo Grand Prix", "70th Anniversary Grand Prix", "Emilia Romagna Grand Prix",
    "United States Grand Prix", "Saudi Arabian Grand Prix", "Türkish Grand Prix", "Unknown"];
  const infos = [...locations.map((location) => ({ location, event_name: "x", year: 2024 })),
    ...events.flatMap((event_name) => [2024, 2026].map((year) => ({ location: "", event_name, year })))];
  return [{ is_demo: true, session_info: {} }, ...infos.map((session_info) => ({ is_demo: false, session_info }))].map((meta) => {
    const profile = venues.getVenueProfile(meta);
    return { meta, profile, details: details.circuitDetails(profile.id) };
  });
}

const surfaceNames = Object.keys(surfaces.SURFACES);
const fixtures = {
  suspension: suspensionCases(), dynamics: dynamicsCases(), terrain: terrainCase(), shadows: shadowCases(), weather: weatherCases(),
  surfaces: surfaceNames.map((name) => {
    const maps = surfaces.buildSurface(name, 64);
    const { tileM, size, relief } = surfaces.SURFACES[name];
    return { name, tileM, size, relief, albedo: [...maps.albedo], normal: [...maps.normal], orm: [...maps.orm] };
  }),
  clouds: { size: 20, output: [...clouds.buildCloudVolume(20)] },
  sparks: {
    rates: times(60, (i) => {
      const input = { speedKph: random(0, 350), bottoming: i % 3 ? 0 : random(), dropM: random(-0.05, 0.11), wetness: i % 4 ? 0 : random() };
      return { input, output: sparks.sparkRate(input) };
    }),
    steps: times(30, () => {
      const spark = { x: random(), y: random(0, 0.4), z: random(), vx: random(-9, 9), vy: random(-6, 6), vz: random(-9, 9), floor: 0.1, age: random(0, 0.5), life: random(0.3, 0.8) };
      return { spark, dt: 0.04, output: sparks.stepSpark(spark, 0.04) };
    }),
  },
  scenarios: [2023, 2024, 2025].flatMap((year) => times(24, (i) => i + 1).flatMap((round) => ["R", "S", "Q"].map((type) => (
    { year, round, type, output: scenarios.scenarioForSession(year, round, type) })))),
  telemetry: telemetryCase(), audio: audioCases(), tracks: trackCases(), venues: venueCases(),
};
writeFileSync(process.argv[2], JSON.stringify(fixtures));
