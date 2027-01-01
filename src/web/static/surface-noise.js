// Tileable noise and height-to-texture conversion. No three.js or DOM, so Node can test it.

const AO_DIRECTIONS = 8;
const AO_STEPS = [1, 2, 4, 7];

function wrap(value, period) {
  return ((value % period) + period) % period;
}

/** Integer lattice hash in 0..1. */
function hash(x, y, seed) {
  let h = Math.imul(x, 374761393) ^ Math.imul(y, 668265263) ^ Math.imul(seed, 1274126177);
  h = Math.imul(h ^ (h >>> 13), 1103515245);
  h = Math.imul(h ^ (h >>> 16), 2246822519);
  return ((h ^ (h >>> 15)) >>> 0) / 4294967296;
}

function valueNoise(x, y, period, seed) {
  const x0 = Math.floor(x);
  const y0 = Math.floor(y);
  const fx = x - x0;
  const fy = y - y0;
  const u = fx * fx * (3 - 2 * fx);
  const v = fy * fy * (3 - 2 * fy);
  const left = wrap(x0, period);
  const right = wrap(x0 + 1, period);
  const top = wrap(y0, period);
  const bottom = wrap(y0 + 1, period);
  const a = hash(left, top, seed);
  const b = hash(right, top, seed);
  const c = hash(left, bottom, seed);
  const d = hash(right, bottom, seed);
  return (a + (b - a) * u) * (1 - v) + (c + (d - c) * u) * v;
}

/** Layered value noise in 0..1 that repeats every `period` units on both axes. */
export function fractalNoise(x, y, { period, seed = 0, octaves = 4 }) {
  let sum = 0;
  let total = 0;
  for (let octave = 0; octave < octaves; octave++) {
    const frequency = 2 ** octave;
    const amplitude = 0.5 ** octave;
    sum += amplitude * valueNoise(x * frequency, y * frequency, period * frequency, seed + octave);
    total += amplitude;
  }
  return sum / total;
}

/** Rounded stones: 1 at the centre of each cell, falling to 0 between cells. Repeats every `period`. */
export function cellNoise(x, y, { period, seed = 0 }) {
  const cellX = Math.floor(x);
  const cellY = Math.floor(y);
  let nearest = 1;
  for (let dy = -1; dy <= 1; dy++) {
    for (let dx = -1; dx <= 1; dx++) {
      const ix = wrap(cellX + dx, period);
      const iy = wrap(cellY + dy, period);
      const px = cellX + dx + hash(ix, iy, seed) - x;
      const py = cellY + dy + hash(ix, iy, seed + 101) - y;
      nearest = Math.min(nearest, px * px + py * py);
    }
  }
  return 1 - nearest;
}

/** Tangent-space normal map as RGBA bytes. `relief` is the height range in texels. */
export function normalsFromHeight(height, size, relief) {
  const out = new Uint8Array(size * size * 4);
  for (let y = 0; y < size; y++) {
    const up = wrap(y - 1, size) * size;
    const down = wrap(y + 1, size) * size;
    for (let x = 0; x < size; x++) {
      const row = y * size;
      const nx = (height[row + wrap(x - 1, size)] - height[row + wrap(x + 1, size)]) * 0.5 * relief;
      const ny = (height[up + x] - height[down + x]) * 0.5 * relief;
      const scale = 1 / Math.sqrt(nx * nx + ny * ny + 1);
      const o = (row + x) * 4;
      out[o] = Math.round(127.5 + 127.5 * nx * scale);
      out[o + 1] = Math.round(127.5 + 127.5 * ny * scale);
      out[o + 2] = Math.round(127.5 + 127.5 * scale);
      out[o + 3] = 255;
    }
  }
  return out;
}

/** Horizon-based occlusion in 0..1: how much of the sky each texel of the height field sees. */
export function ambientOcclusion(height, size, relief) {
  const offsets = Array.from({ length: AO_DIRECTIONS }, (_, d) => {
    const angle = (d / AO_DIRECTIONS) * Math.PI * 2;
    return AO_STEPS.map((step) => {
      const dx = Math.round(Math.cos(angle) * step);
      const dy = Math.round(Math.sin(angle) * step);
      return { dx, dy, run: Math.hypot(dx, dy) };
    });
  });
  const out = new Float32Array(size * size);
  for (let i = 0; i < out.length; i++) {
    const x = i % size;
    const y = (i - x) / size;
    let blocked = 0;
    for (const direction of offsets) {
      let slope = 0;
      for (const { dx, dy, run } of direction) {
        const neighbour = height[wrap(y + dy, size) * size + wrap(x + dx, size)];
        slope = Math.max(slope, ((neighbour - height[i]) * relief) / run);
      }
      blocked += slope / Math.sqrt(1 + slope * slope); // sine of the horizon angle
    }
    out[i] = 1 - blocked / AO_DIRECTIONS;
  }
  return out;
}

/** three.js reads aoMap from red and roughnessMap from green, so one texture serves both. */
export function packOcclusionRoughness(occlusion, roughness) {
  const out = new Uint8Array(occlusion.length * 4);
  for (let i = 0; i < occlusion.length; i++) {
    out[i * 4] = Math.round(occlusion[i] * 255);
    out[i * 4 + 1] = Math.round(roughness[i] * 255);
    out[i * 4 + 3] = 255;
  }
  return out;
}
