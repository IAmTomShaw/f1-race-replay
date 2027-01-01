import * as THREE from "three";
import { buildSurface, SURFACES } from "./surface-recipes.js";

const ANISOTROPY = 8;
const cache = new Map();

function dataTexture(pixels, size, colorSpace) {
  const texture = new THREE.DataTexture(pixels, size, size, THREE.RGBAFormat);
  texture.wrapS = texture.wrapT = THREE.RepeatWrapping;
  texture.magFilter = THREE.LinearFilter;
  texture.minFilter = THREE.LinearMipmapLinearFilter;
  texture.generateMipmaps = true;
  texture.anisotropy = ANISOTROPY;
  texture.colorSpace = colorSpace;
  texture.needsUpdate = true;
  return texture;
}

// Built on first use: a venue without gravel never pays for the gravel maps.
function surfaceTextures(name) {
  if (!cache.has(name)) {
    const { size } = SURFACES[name];
    const { albedo, normal, orm } = buildSurface(name, size);
    cache.set(name, {
      albedo: dataTexture(albedo, size, THREE.SRGBColorSpace),
      normal: dataTexture(normal, size, THREE.NoColorSpace),
      orm: dataTexture(orm, size, THREE.NoColorSpace),
    });
  }
  return cache.get(name);
}

/** MeshStandardMaterial maps for meshes whose UVs are already in tiles (metres / tileM). */
export function surfaceMaps(name) {
  const { albedo, normal, orm } = surfaceTextures(name);
  return { map: albedo, normalMap: normal, roughnessMap: orm, aoMap: orm };
}

/** Normal, roughness and occlusion maps with their own repeat, for meshes that keep their own colour map. */
export function repeatingDetailMaps(name) {
  const { normal, orm } = surfaceTextures(name);
  const normalMap = normal.clone();
  const packed = orm.clone();
  return { normalMap, roughnessMap: packed, aoMap: packed };
}

/** Fits detail maps to a 0..1 UV strip, using whole tiles along the lap so the loop closes cleanly. */
export function fitDetailToStrip(name, maps, widthM, lengthM) {
  const { tileM } = SURFACES[name];
  const along = Math.max(1, Math.round(lengthM / tileM));
  for (const texture of [maps.normalMap, maps.roughnessMap]) texture.repeat.set(widthM / tileM, along);
}

/** Top-down UVs in tiles from a flat list of xyz positions. */
export function groundUv(name, positions) {
  const { tileM } = SURFACES[name];
  const uv = new Float32Array((positions.length / 3) * 2);
  for (let i = 0; i < uv.length / 2; i++) {
    uv[i * 2] = positions[i * 3] / tileM;
    uv[i * 2 + 1] = positions[i * 3 + 2] / tileM;
  }
  return uv;
}
