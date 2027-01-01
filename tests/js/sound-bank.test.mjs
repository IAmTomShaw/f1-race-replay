import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { test } from "node:test";

import { loadSoundBank, loopWeights, parseWav } from "../../src/web/static/sound-bank.js";

const SOUNDS = new URL("../../src/web/static/sounds/", import.meta.url);
const NOTES = [200, 400, 800];
const power = (weights) => weights.reduce((sum, w) => sum + w * w, 0);

function wav({ samples = [0, 16384, -32768], channels = 1, bits = 16, extra = 0 } = {}) {
  const junk = extra ? 8 + extra + (extra % 2) : 0;
  const view = new DataView(new ArrayBuffer(44 + junk + samples.length * 2));
  const tag = (at, text) => [...text].forEach((c, i) => view.setUint8(at + i, c.charCodeAt(0)));
  tag(0, "RIFF");
  view.setUint32(4, view.byteLength - 8, true);
  tag(8, "WAVE");
  tag(12, "fmt ");
  view.setUint32(16, 16, true);
  view.setUint16(20, 1, true);
  view.setUint16(22, channels, true);
  view.setUint32(24, 24000, true);
  view.setUint16(34, bits, true);
  if (extra) {
    tag(36, "LIST");
    view.setUint32(40, extra, true);
  }
  tag(36 + junk, "data");
  view.setUint32(40 + junk, samples.length * 2, true);
  samples.forEach((v, i) => view.setInt16(44 + junk + i * 2, v, true));
  return view.buffer;
}

const fromDisk = async (url) => {
  const bytes = await readFile(new URL(url.split("/").pop(), SOUNDS));
  return new Response(bytes);
};

test("reads the samples and the rate of a WAV file", () => {
  const { rate, samples } = parseWav(wav());
  assert.equal(rate, 24000);
  assert.deepEqual([...samples], [0, 0.5, -1]);
});

test("skips parts of a WAV file it does not need, odd sizes included", () => {
  assert.deepEqual([...parseWav(wav({ extra: 7 })).samples], [0, 0.5, -1]);
});

test("refuses files it cannot play", () => {
  assert.throws(() => parseWav(new ArrayBuffer(4)), /not a WAV/);
  assert.throws(() => parseWav(new TextEncoder().encode("<!DOCTYPE html><html>").buffer), /not a WAV/);
  assert.throws(() => parseWav(wav({ channels: 2 })), /16-bit mono/);
  assert.throws(() => parseWav(wav({ bits: 24 })), /16-bit mono/);
  assert.throws(() => parseWav(wav({ samples: [] })), /no sound/);
  assert.throws(() => parseWav(wav().slice(0, 46)), /cut short/);
});

test("plays one loop alone at its own note and beyond the last ones", () => {
  assert.deepEqual(loopWeights(NOTES, 50), [1, 0, 0]);
  assert.deepEqual(loopWeights(NOTES, 200), [1, 0, 0]);
  assert.deepEqual(loopWeights(NOTES, 400), [0, 1, 0]);
  assert.deepEqual(loopWeights(NOTES, 2000), [0, 0, 1]);
});

test("fades between neighbouring loops without a step or a change in loudness", () => {
  let last = loopWeights(NOTES, 190);
  for (let hz = 191; hz < 900; hz++) {
    const weights = loopWeights(NOTES, hz);
    assert.ok(Math.abs(power(weights) - 1) < 1e-9, `power at ${hz} Hz`);
    weights.forEach((w, i) => assert.ok(Math.abs(w - last[i]) < 0.03, `step at ${hz} Hz`));
    last = weights;
  }
});

test("the recordings load, are loud enough, do not clip and join without a click", async () => {
  const bank = await loadSoundBank(fromDisk);
  assert.deepEqual(Object.keys(bank.ambience).sort(), ["cheer", "crowd", "rain", "rotor", "wind"]);
  assert.ok(bank.f1.length >= 3 && bank.safetyCar.length >= 2);
  for (const loops of [bank.f1, bank.safetyCar]) assert.deepEqual(loops.map((l) => l.hz), loops.map((l) => l.hz).sort((a, b) => a - b));
  for (const { samples, rate } of [...bank.f1, ...bank.safetyCar, ...Object.values(bank.ambience)]) {
    const rms = Math.sqrt(samples.reduce((sum, v) => sum + v * v, 0) / samples.length);
    assert.ok(rms > 0.12 && rms < 0.2 && samples.every((v) => Math.abs(v) < 0.99) && samples.length > rate * 0.8);
    const steps = samples.map((v, i) => Math.abs(v - samples.at(i - 1)));
    assert.ok(steps[0] <= steps.subarray(1).reduce((most, v) => Math.max(most, v), 0), "the seam is no rougher than the rest");
  }
});

test("each engine loop really sounds at the note it is listed with", async () => {
  const { f1 } = await loadSoundBank(fromDisk);
  const strength = ({ samples, rate }, hz) => {
    const [re, im] = samples.reduce(([a, b], v, i) => [a + v * Math.cos((2 * Math.PI * hz * i) / rate), b + v * Math.sin((2 * Math.PI * hz * i) / rate)], [0, 0]);
    return Math.hypot(re, im) / samples.length;
  };
  for (const loop of f1) {
    const near = Math.max(...Array.from({ length: 25 }, (_, i) => strength(loop, loop.hz * (0.98 + i / 600))));
    const beside = Math.max(...[0.82, 0.87, 1.13, 1.18].map((k) => strength(loop, loop.hz * k)));
    assert.ok(near > 4 * beside, `${loop.hz} Hz: ${near} against ${beside}`);
  }
});

test("says which recording is missing", async () => {
  await assert.rejects(loadSoundBank(async () => new Response("", { status: 404 })), /sounds\.json could not be loaded \(404\)/);
});
