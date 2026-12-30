// The recordings behind the replay's sound: loading them, and choosing between them.
//
// Every engine loop was recorded at one engine note (`hz`). Playing it faster or slower gives
// any other note, but far from its own it sounds unnatural, so there are several per engine and
// loopWeights() fades from one to the next as the revs change. tools/sound/build_loops.py makes
// the loops; THIRD_PARTY.md says who recorded them.

const SOUNDS_URL = "/static/sounds/";
const PCM = 1;
const BYTES_PER_SAMPLE = 2;
// Two loops of the same note played together drift in and out of step, so the fade between
// neighbours takes only the middle part of the way from one to the other
const FADE_START = 0.25;
const FADE_END = 0.75;

/**
 * @typedef {{rate: number, samples: Float32Array}} Recording
 * @typedef {Recording & {hz: number}} EngineLoop
 * @typedef {{f1: EngineLoop[], safetyCar: EngineLoop[], ambience: Record<string, Recording>}} SoundBank
 */

const tagAt = (view, at) => String.fromCharCode(...[0, 1, 2, 3].map((i) => view.getUint8(at + i)));

/** Start and size of each part of a WAV file, by name. */
function wavParts(view) {
  if (view.byteLength < 12 || tagAt(view, 0) !== "RIFF" || tagAt(view, 8) !== "WAVE") throw new Error("not a WAV file");
  const parts = new Map();
  for (let at = 12; at + 8 <= view.byteLength; ) {
    const size = view.getUint32(at + 4, true);
    if (at + 8 + size > view.byteLength) throw new Error("the WAV file is cut short");
    parts.set(tagAt(view, at), { start: at + 8, size });
    at += 8 + size + (size % 2);
  }
  return parts;
}

/**
 * Reads a 16-bit mono WAV file sample for sample. The browser's own decoder would convert it to
 * the sound card's rate, which leaves a click where a loop joins.
 * @param {ArrayBuffer} bytes
 * @returns {Recording}
 */
export function parseWav(bytes) {
  const view = new DataView(bytes);
  const parts = wavParts(view);
  const format = parts.get("fmt ");
  const data = parts.get("data");
  if (!format || format.size < 16 || !data || data.size < BYTES_PER_SAMPLE) throw new Error("the WAV file has no sound in it");
  const isMono16 = view.getUint16(format.start, true) === PCM && view.getUint16(format.start + 2, true) === 1 && view.getUint16(format.start + 14, true) === 16;
  if (!isMono16) throw new Error("only 16-bit mono WAV files can be played");
  const samples = Float32Array.from({ length: Math.floor(data.size / BYTES_PER_SAMPLE) }, (_, i) => view.getInt16(data.start + i * BYTES_PER_SAMPLE, true) / 32768);
  return { rate: view.getUint32(format.start + 4, true), samples };
}

/**
 * How loud to play each of an engine's loops for a note. The total power is always 1.
 * @param {number[]} notes the loops' own notes, lowest first
 * @param {number} frequency the note to play
 * @returns {number[]} a level from 0 to 1 per loop
 */
export function loopWeights(notes, frequency) {
  const above = notes.findIndex((hz) => hz > frequency);
  if (above === 0) return notes.map((_, i) => (i === 0 ? 1 : 0));
  if (above < 0) return notes.map((_, i) => (i === notes.length - 1 ? 1 : 0));
  const below = above - 1;
  const way = Math.log(frequency / notes[below]) / Math.log(notes[above] / notes[below]);
  const fade = Math.min(1, Math.max(0, (way - FADE_START) / (FADE_END - FADE_START)));
  const angle = (fade * Math.PI) / 2;
  return notes.map((_, i) => (i === below ? Math.cos(angle) : i === above ? Math.sin(angle) : 0));
}

/**
 * Downloads every recording.
 * @param {(url: string) => Promise<Response>} [download]
 * @returns {Promise<SoundBank>}
 */
export async function loadSoundBank(download = (url) => fetch(url)) {
  const get = async (name) => {
    const response = await download(SOUNDS_URL + name);
    if (!response.ok) throw new Error(`the recording ${name} could not be loaded (${response.status})`);
    return response;
  };
  const recording = async (name) => parseWav(await (await get(name)).arrayBuffer());
  const loops = (list) => Promise.all(list.map(async ({ file, hz }) => ({ hz, ...(await recording(file)) })));

  const contents = await (await get("sounds.json")).json();
  const names = Object.keys(contents.ambience);
  const [f1, safetyCar, ...around] = await Promise.all([loops(contents.f1), loops(contents.safetyCar), ...names.map((name) => recording(contents.ambience[name]))]);
  return { f1, safetyCar, ambience: Object.fromEntries(names.map((name, i) => [name, around[i]])) };
}
