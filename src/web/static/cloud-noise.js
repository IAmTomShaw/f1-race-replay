// Tileable 3D noise for the volumetric clouds. No three.js or DOM, so Node can test it.

function hash(x, y, z, seed) {
  let h = Math.imul(x, 374761393) ^ Math.imul(y, 668265263) ^ Math.imul(z, 2147483647) ^ Math.imul(seed, 1274126177);
  h = Math.imul(h ^ (h >>> 13), 1103515245);
  h = Math.imul(h ^ (h >>> 16), 2246822519);
  return ((h ^ (h >>> 15)) >>> 0) / 4294967296;
}

/** Random values on a period^3 lattice. */
function lattice(period, seed) {
  return Float32Array.from({ length: period ** 3 }, (_, i) =>
    hash(i % period, Math.floor(i / period) % period, Math.floor(i / period / period), seed));
}

function sampleLattice(values, period, x, y, z) {
  const x0 = Math.floor(x), y0 = Math.floor(y), z0 = Math.floor(z);
  const fx = x - x0, fy = y - y0, fz = z - z0;
  const u = fx * fx * (3 - 2 * fx), v = fy * fy * (3 - 2 * fy), w = fz * fz * (3 - 2 * fz);
  const xa = x0 % period, xb = (x0 + 1) % period;
  const ya = (y0 % period) * period, yb = ((y0 + 1) % period) * period;
  const za = (z0 % period) * period * period, zb = ((z0 + 1) % period) * period * period;
  const near = (values[xa + ya + za] * (1 - u) + values[xb + ya + za] * u) * (1 - v)
    + (values[xa + yb + za] * (1 - u) + values[xb + yb + za] * u) * v;
  const far = (values[xa + ya + zb] * (1 - u) + values[xb + ya + zb] * u) * (1 - v)
    + (values[xa + yb + zb] * (1 - u) + values[xb + yb + zb] * u) * v;
  return near * (1 - w) + far * w;
}

/** size^3 bytes of layered noise, stretched to use the full 0..255 range. Repeats on every axis. */
export function buildCloudVolume(size, { period = 4, octaves = 4, seed = 7 } = {}) {
  const layers = Array.from({ length: octaves }, (_, i) => ({
    period: period * 2 ** i,
    amplitude: 0.55 ** i,
    values: lattice(period * 2 ** i, seed + i),
  }));
  const raw = new Float32Array(size ** 3);
  let low = Infinity;
  let high = -Infinity;
  for (let i = 0; i < raw.length; i++) {
    const x = (i % size) / size;
    const y = (Math.floor(i / size) % size) / size;
    const z = Math.floor(i / size / size) / size;
    let sum = 0;
    for (const { period: p, amplitude, values } of layers) {
      // Folding the finer layers gives the billowed, cauliflower look of cumulus
      const value = sampleLattice(values, p, x * p, y * p, z * p);
      sum += amplitude * (p === period ? value : 1 - Math.abs(2 * value - 1));
    }
    raw[i] = sum;
    low = Math.min(low, sum);
    high = Math.max(high, sum);
  }
  return Uint8Array.from(raw, (v) => Math.round(((v - low) / (high - low)) * 255));
}
