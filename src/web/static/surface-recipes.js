import {
  ambientOcclusion,
  cellNoise,
  fractalNoise,
  normalsFromHeight,
  packOcclusionRoughness,
} from "./surface-noise.js";

const KERB_RIDGES = 8;

function clamp01(value) {
  return Math.min(1, Math.max(0, value));
}

// Each recipe maps a tile position (u, v in 0..1) to height, roughness and albedo in 0..1.
// tileM is the real size of one tile, size its resolution; relief is the height range in texels at 512px.
// Albedo is a multiplier on the material colour, so it stays close to 1.
export const SURFACES = {
  asphalt: {
    tileM: 4,
    size: 512,
    relief: 3.2,
    sample(u, v) {
      const stones = cellNoise(u * 88, v * 88, { period: 88, seed: 11 });
      const wear = fractalNoise(u * 6, v * 6, { period: 6, seed: 12 });
      return {
        height: stones * 0.75 + wear * 0.25,
        roughness: 1.08 - stones * 0.22 - wear * 0.2,
        albedo: 0.78 + stones * 0.12 + wear * 0.12,
      };
    },
  },
  kerb: {
    tileM: 3,
    size: 256,
    relief: 14,
    sample(u, v) {
      const ridge = 0.5 - 0.5 * Math.cos(v * KERB_RIDGES * Math.PI * 2);
      const grit = fractalNoise(u * 48, v * 48, { period: 48, seed: 21, octaves: 3 });
      const scuffs = fractalNoise(u * 4, v * 16, { period: 4, seed: 22 });
      return {
        height: ridge * 0.85 + grit * 0.15,
        roughness: 0.6 + grit * 0.2 + scuffs * 0.25,
        albedo: 0.76 + ridge * 0.12 + scuffs * 0.14,
      };
    },
  },
  concrete: {
    tileM: 4,
    size: 256,
    relief: 5,
    sample(u, v) {
      const grain = fractalNoise(u * 64, v * 64, { period: 64, seed: 31, octaves: 3 });
      const stains = fractalNoise(u * 5, v * 5, { period: 5, seed: 32, octaves: 5 });
      const pores = clamp01((cellNoise(u * 40, v * 40, { period: 40, seed: 33 }) - 0.94) * 16);
      return {
        height: grain * 0.45 + stains * 0.25 + 0.3 - pores * 0.3,
        roughness: 0.72 + grain * 0.16 + stains * 0.16,
        albedo: 0.72 + stains * 0.24 + grain * 0.08 - pores * 0.12,
      };
    },
  },
  ground: {
    tileM: 14,
    size: 256,
    relief: 9,
    sample(u, v) {
      const clumps = fractalNoise(u * 20, v * 20, { period: 20, seed: 41, octaves: 5 });
      const tufts = fractalNoise(u * 110, v * 110, { period: 110, seed: 42, octaves: 2 });
      return {
        height: clumps * 0.55 + tufts * 0.45,
        roughness: 1.02 - tufts * 0.16 - clumps * 0.08,
        albedo: 0.62 + clumps * 0.28 + tufts * 0.2,
      };
    },
  },
  gravel: {
    tileM: 5,
    size: 512,
    relief: 9,
    sample(u, v) {
      const large = cellNoise(u * 46, v * 46, { period: 46, seed: 51 });
      const small = cellNoise(u * 97, v * 97, { period: 97, seed: 52 });
      const drift = fractalNoise(u * 5, v * 5, { period: 5, seed: 53 });
      return {
        height: Math.max(large, small * 0.75) * 0.85 + drift * 0.15,
        roughness: 1.02 - large * 0.14,
        albedo: 0.55 + large * 0.3 + drift * 0.16,
      };
    },
  },
  // Twill weave: each strand passes over two and under two, stepping sideways every row
  carbon: {
    tileM: 0.2,
    size: 256,
    relief: 12,
    sample(u, v) {
      const strands = 16;
      const column = Math.floor(u * strands);
      const row = Math.floor(v * strands);
      const isWarpOnTop = (column + row) % 4 < 2;
      const across = isWarpOnTop ? u * strands - column : v * strands - row;
      const crown = Math.sin(across * Math.PI);
      const fibres = fractalNoise(u * 64, v * 64, { period: 64, seed: 61, octaves: 2 });
      return {
        height: crown * 0.7 + (isWarpOnTop ? 0.2 : 0) + fibres * 0.1,
        roughness: (isWarpOnTop ? 0.62 : 0.88) + fibres * 0.12,
        albedo: (isWarpOnTop ? 0.95 : 0.8) + fibres * 0.05,
      };
    },
  },
  rubber: {
    tileM: 0.33,
    size: 256,
    relief: 7,
    sample(u, v) {
      const grain = fractalNoise(u * 40, v * 40, { period: 40, seed: 71, octaves: 3 });
      const marbles = cellNoise(u * 14, v * 14, { period: 14, seed: 72 });
      return {
        height: grain * 0.65 + marbles * 0.35,
        roughness: 0.78 + grain * 0.24,
        albedo: 0.78 + grain * 0.2,
      };
    },
  },
  // Galvanised steel: faint spangle with shallow dents
  metal: {
    tileM: 2,
    size: 256,
    relief: 5,
    sample(u, v) {
      const spangle = cellNoise(u * 26, v * 26, { period: 26, seed: 81 });
      const dents = fractalNoise(u * 5, v * 5, { period: 5, seed: 82 });
      return {
        height: dents * 0.75 + spangle * 0.25,
        roughness: 0.6 + spangle * 0.15 + dents * 0.25,
        albedo: 0.8 + spangle * 0.08 + dents * 0.12,
      };
    },
  },
};

const REFERENCE_SIZE = 512;

/** RGBA byte maps for a named surface: albedo tint, normals, and packed occlusion/roughness. */
export function buildSurface(name, size) {
  const recipe = SURFACES[name];
  if (!recipe) throw new Error(`Unknown surface "${name}". Expected one of: ${Object.keys(SURFACES).join(", ")}`);
  const count = size * size;
  const height = new Float32Array(count);
  const roughness = new Float32Array(count);
  const albedo = new Uint8Array(count * 4);
  for (let i = 0; i < count; i++) {
    const x = i % size;
    const texel = recipe.sample(x / size, (i - x) / size / size);
    height[i] = clamp01(texel.height);
    roughness[i] = clamp01(texel.roughness);
    albedo.fill(Math.round(clamp01(texel.albedo) * 255), i * 4, i * 4 + 3);
    albedo[i * 4 + 3] = 255;
  }
  // Smaller textures have wider texels, so the same bump spans fewer of them.
  const relief = recipe.relief * size / REFERENCE_SIZE;
  return {
    albedo,
    normal: normalsFromHeight(height, size, relief),
    orm: packOcclusionRoughness(ambientOcclusion(height, size, relief), roughness),
  };
}
