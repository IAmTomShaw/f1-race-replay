import { test } from "node:test";
import assert from "node:assert/strict";

import {
  DEFAULT_VOLUME_PERCENT,
  SOUNDSCAPES,
  assignVoices,
  distanceGain,
  dopplerFactor,
  engineBusLevel,
  engineRpm,
  firingFrequency,
  mixSoundscape,
  parseVolume,
  stereoPan,
  volumeGain,
} from "../../src/web/static/race-audio-model.js";

const v = (x, y, z) => ({ x, y, z });
const near = (a, b, eps = 1e-6) => Math.abs(a - b) < eps;

function car(id, pos, overrides = {}) {
  return { id, present: true, speedKph: 250, gear: 7, throttle: 100, pos, forward: v(0, 0, 1), ...overrides };
}

function snapshot(overrides = {}) {
  return {
    mode: "orbit",
    selected: 0,
    camera: v(0, 50, -200),
    right: v(1, 0, 0),
    focus: v(0, 0, 0),
    cars: [car(0, v(0, 0, 0)), car(1, v(400, 0, 0))],
    safetyCar: null,
    stands: [],
    rain: 0,
    ...overrides,
  };
}

const engine = (mix, id) => mix.engines.find((e) => e.id === id);

test("engine revs climb through a gear and drop on the upshift", () => {
  assert.ok(engineRpm(200, 5) > engineRpm(150, 5));
  assert.ok(engineRpm(228, 6) < engineRpm(228, 5));
});

test("engine revs stay between idle and the rev limit", () => {
  assert.equal(engineRpm(0, 1), engineRpm(0, 0));
  assert.ok(engineRpm(0, 0) >= 4000);
  assert.ok(engineRpm(400, 8) <= 12500);
  assert.ok(Number.isFinite(engineRpm(NaN, NaN)));
});

test("a V6 at 12,000 rpm fires 600 times a second", () => {
  assert.equal(firingFrequency(12000, 6), 600);
});

test("pitch rises as a car approaches and falls as it leaves (Doppler)", () => {
  const mic = v(0, 0, 0);
  const still = v(0, 0, 0);
  const coming = dopplerFactor(v(0, 0, -100), v(0, 0, 80), mic, still);
  const going = dopplerFactor(v(0, 0, 100), v(0, 0, 80), mic, still);

  assert.ok(coming > 1.15 && coming < 1.4);
  assert.ok(going < 0.85 && going > 0.7);
  assert.ok(near(dopplerFactor(v(100, 0, 0), v(0, 0, 80), mic, still), 1));
  // A camera riding along with the car hears no shift
  assert.ok(near(dopplerFactor(v(0, 0, -10), v(0, 0, 80), mic, v(0, 0, 80)), 1));
  assert.equal(dopplerFactor(mic, v(0, 0, 80), mic, still), 1);
});

test("sound fades with distance beyond the reference distance", () => {
  assert.equal(distanceGain(5, 10, 1), 1);
  assert.ok(near(distanceGain(20, 10, 1), 0.5));
  assert.ok(distanceGain(200, 10, 1) < distanceGain(50, 10, 1));
});

test("stereo pan follows the side the car is on", () => {
  const right = v(1, 0, 0);
  assert.ok(stereoPan(v(50, 0, 0), v(0, 0, 0), right) > 0.5);
  assert.ok(stereoPan(v(-50, 0, 0), v(0, 0, 0), right) < -0.5);
  assert.ok(near(stereoPan(v(0, 0, 50), v(0, 0, 0), right), 0));
  assert.equal(stereoPan(v(0, 0, 0), v(0, 0, 0), right), 0);
});

test("engines are silent while paused and fade out at fast-forward speeds", () => {
  assert.equal(engineBusLevel(false, 1), 0);
  assert.equal(engineBusLevel(true, 1), 1);
  assert.ok(engineBusLevel(true, 4) > 0 && engineBusLevel(true, 4) < 1);
  assert.equal(engineBusLevel(true, 16), 0);
});

test("voices stay with their cars while those cars stay among the loudest", () => {
  const first = assignVoices([], [{ id: 1, score: 0.9 }, { id: 2, score: 0.8 }, { id: 3, score: 0.1 }], 2);
  assert.deepEqual(first, [1, 2]);

  // Car 2 drops out and car 3 takes its voice; car 1 keeps its own
  const second = assignVoices(first, [{ id: 3, score: 0.9 }, { id: 1, score: 0.85 }, { id: 2, score: 0.05 }], 2);
  assert.deepEqual(second, [1, 3]);
});

test("a voice does not flip between two cars that are about as loud", () => {
  const held = assignVoices([5], [{ id: 5, score: 0.5 }, { id: 6, score: 0.52 }], 1);
  assert.deepEqual(held, [5]);
});

test("unused voices are left empty and inaudible cars get none", () => {
  assert.deepEqual(assignVoices([], [{ id: 1, score: 0.4 }, { id: 2, score: 0 }], 3), [1, null, null]);
});

test("onboard puts you in the cockpit of the selected car", () => {
  const mix = mixSoundscape(snapshot({ mode: "onboard", selected: 1 }));
  const own = engine(mix, 1);

  assert.equal(mix.label, SOUNDSCAPES.onboard.label);
  assert.equal(mix.cockpit, true);
  assert.equal(own.pan, 0);
  assert.equal(own.gain, Math.max(...mix.engines.map((e) => e.gain)));
  assert.ok(near(own.frequency, firingFrequency(engineRpm(250, 7), 6)));
  assert.ok(mix.ambience.wind > 0.3);
});

test("the trackside mic hears the car beside it louder than one far away", () => {
  const mix = mixSoundscape(snapshot());

  assert.equal(mix.cockpit, false);
  assert.ok(engine(mix, 0).gain > engine(mix, 1).gain * 2);
  assert.ok(engine(mix, 1).pan > 0.5, "the far car is to the right of the camera");
  assert.ok(engine(mix, 1).cutoff < engine(mix, 0).cutoff, "distance muffles");
});

test("the trackside mic hears a car approach high and leave low", () => {
  const coming = car(0, v(0, 0, -40), { forward: v(0, 0, 1) });
  const going = car(1, v(0, 0, 40), { forward: v(0, 0, 1) });
  const mix = mixSoundscape(snapshot({ cars: [coming, going], selected: 5 }));
  const base = firingFrequency(engineRpm(250, 7), 6);

  assert.ok(engine(mix, 0).frequency > base * 1.1);
  assert.ok(engine(mix, 1).frequency < base * 0.9);
});

test("zooming the orbit camera out widens what you hear", () => {
  const close = mixSoundscape(snapshot({ camera: v(0, 30, -60) }));
  const wide = mixSoundscape(snapshot({ camera: v(0, 900, -1500) }));

  assert.ok(engine(wide, 1).gain > engine(close, 1).gain);
});

test("the helicopter view adds rotor noise and the chase view does not", () => {
  assert.ok(mixSoundscape(snapshot({ mode: "heli" })).ambience.rotor > 0);
  assert.equal(mixSoundscape(snapshot({ mode: "chase" })).ambience.rotor, 0);
});

test("the top map hears the race as a distant, muffled rumble", () => {
  const top = mixSoundscape(snapshot({ mode: "top", camera: v(0, 1200, 0.1) }));

  assert.equal(top.label, SOUNDSCAPES.top.label);
  assert.ok(top.busCutoff < 2000);
});

test("the safety car has its own, deeper engine", () => {
  const mix = mixSoundscape(
    snapshot({ safetyCar: { pos: v(10, 0, 0), forward: v(0, 0, 1), speedKph: 150 } })
  );
  const sc = mix.engines.find((e) => e.kind === "safety_car");

  assert.ok(sc);
  assert.ok(sc.frequency < engine(mix, 0).frequency);
  assert.ok(sc.gain > 0);
});

test("Car Detail isolates the chosen engine while retaining rain", () => {
  const view = snapshot({
    mode: "detail", selected: 1, rain: 0.7,
    cars: [car(0, v(0, 0, 0)), car(1, v(20, 0, 0))],
    safetyCar: { pos: v(10, 0, 0), forward: v(0, 0, 1), speedKph: 150 },
  });
  const mix = mixSoundscape(view);
  assert.equal(mix.label, SOUNDSCAPES.detail.label);
  assert.deepEqual(mix.engines.map((e) => e.id), [1]);
  assert.ok(mix.ambience.rain > 0 && mix.engines[0].gain > 0);
  assert.deepEqual(mixSoundscape({ ...view, selected: 0 }).engines.map((e) => e.id), [0]);
  assert.equal(mixSoundscape({ ...view, selected: 99 }).engines.length, 0);
});

test("cars that are not running make no sound", () => {
  const mix = mixSoundscape(snapshot({ cars: [car(0, v(0, 0, 0)), car(1, v(5, 0, 0), { present: false })] }));

  assert.equal(engine(mix, 1), undefined);
});

test("without a 3D view only the selected car's engine plays", () => {
  const mix = mixSoundscape(
    snapshot({ camera: null, right: null, focus: null, cars: [car(0, null), car(1, null)], selected: 1 })
  );

  assert.equal(mix.label, SOUNDSCAPES.engineOnly.label);
  assert.deepEqual(mix.engines.map((e) => e.id), [1]);
});

test("rain and the crowd near a grandstand join the mix", () => {
  const dry = mixSoundscape(snapshot());
  const wet = mixSoundscape(snapshot({ rain: 1, stands: [v(20, 0, 20)] }));

  assert.equal(dry.ambience.rain, 0);
  assert.equal(dry.ambience.crowd, 0);
  assert.ok(wet.ambience.rain > 0.5);
  assert.ok(wet.ambience.crowd > 0.2);
});

test("the top map is quieter than the trackside mic for the same race moment", () => {
  const cars = [car(0, v(30, 0, 0)), car(1, v(-60, 0, 20)), car(2, v(0, 0, 90))];
  const loudest = (mix) => Math.max(...mix.engines.map((e) => e.gain));
  const orbit = mixSoundscape(snapshot({ cars, selected: 9 }));
  const top = mixSoundscape(snapshot({ cars, selected: 9, mode: "top", camera: v(0, 1200, 0.1) }));

  assert.ok(loudest(top) < loudest(orbit) * 0.5);
});

test("the volume bar is silent at 0%, rises steadily and boosts past unity near the top", () => {
  assert.equal(volumeGain(0), 0);
  assert.ok(volumeGain(25) < volumeGain(50) && volumeGain(50) < volumeGain(75));
  assert.ok(volumeGain(DEFAULT_VOLUME_PERCENT) > 1, "the default is louder than the raw mix");
  assert.ok(volumeGain(100) > volumeGain(DEFAULT_VOLUME_PERCENT));
});

test("out-of-range or junk volumes are clamped or fall back to the default", () => {
  assert.equal(volumeGain(150), volumeGain(100));
  assert.equal(volumeGain(-5), 0);
  assert.equal(volumeGain(NaN), volumeGain(DEFAULT_VOLUME_PERCENT));
});

test("a saved volume is used only when it is a number from 0 to 100", () => {
  assert.equal(parseVolume("65"), 65);
  assert.equal(parseVolume("0"), 0);
  assert.equal(parseVolume("42.6"), 43);
  assert.equal(parseVolume(null), null);
  assert.equal(parseVolume(""), null);
  assert.equal(parseVolume("loud"), null);
  assert.equal(parseVolume("140"), null);
});
