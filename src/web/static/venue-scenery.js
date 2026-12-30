import * as THREE from "three";
import { groundUv, surfaceMaps } from "./surface-materials.js";
import { addCircuitBarriers } from "./circuit-barriers3d.js?v=3";
import { circuitDetails } from "./circuit-details.js";
import { KERB_WIDTH_M } from "./circuit-edge-layout.js";
import { TerrainDeformationField } from "./terrain-deformation-model.js";
import { addTrackObjects } from "./track-objects.js";
import { getVenueProfile } from "./venue-profiles.js";
import { LANDMARK_RADIUS, buildLandmark } from "./venue-landmarks.js";

const SEA_LEVEL = -1.7;
const TREE_COLORS = [0x3e6335, 0x55743b, 0x36573a, 0x647c40, 0x285239];
const WALL_COLORS = [0xf0d4ae, 0xe3ad90, 0xd8bd9f, 0xe9dfca, 0xd6c4ad, 0xf2ddaf];
const MODERN_COLORS = [0xc6c7c1, 0xb1bdc7, 0x96acb5, 0xe0d6bc, 0x97a2a9];
const CITY_STYLES = {
  harbour: { step: 41, clearance: 33, height: 22, roof: 0xa56850 },
  village: { step: 77, clearance: 108, height: 7, roof: 0xa46951, outside: true },
  skyline: { step: 55, clearance: 150, height: 36, roof: 0x818184, outside: true },
  coastal: { step: 54, clearance: 55, height: 38, roof: 0x909a9e, modern: true },
  modern: { step: 67, clearance: 90, height: 22, roof: 0xa6a598, modern: true },
  marina: { step: 79, clearance: 63, height: 14, roof: 0xb6b3a0, modern: true },
  strip: { step: 63, clearance: 38, height: 64, roof: 0x9e97a9, modern: true },
};

function randomAt(x, z) {
  const value = Math.sin(x * 127.1 + z * 311.7) * 43758.5453;
  return value - Math.floor(value);
}

function waterLayout(track, profile) {
  if (!profile) return null;
  const bounds = track.bounds;
  const width = Math.max(100, bounds.max_x - bounds.min_x);
  const depth = Math.max(100, bounds.max_z - bounds.min_z);
  const cx = (bounds.min_x + bounds.max_x) / 2;
  const cz = (bounds.min_z + bounds.max_z) / 2;
  const fromHarbour = (x, z) => [cx + (x - 31.54) * width / 1124, cz + (z + 37.24) * depth / 448];
  // Positive distances are inside the water, negative distances are inland.
  function distanceAt(x, z) {
    if (profile.kind === "harbour") {
      const mx = 31.54 + (x - cx) * 1124 / width;
      const mz = -37.24 + (z - cz) * 448 / depth;
      const coast = 92 + mx * 0.1 - 225 * Math.exp(-(((mx + 218) / 142) ** 4));
      return (mz - coast) * depth / 448;
    }
    if (profile.kind === "lake") {
      const rx = profile.rx * width;
      const rz = profile.rz * depth;
      const shoreline = (1 - Math.hypot((x - cx - profile.x * width) / rx, (z - cz - profile.z * depth) / rz)) * Math.min(rx, rz);
      if (profile.infield && shoreline > -40 && !isInsideCircuit(track, x, z)) return -40;
      return shoreline;
    }
    const across = profile.axis === "x" ? x - cx : z - cz;
    const along = profile.axis === "x" ? z - cz : x - cx;
    const edge = profile.edge * (profile.axis === "x" ? width : depth);
    const bend = Math.sin(along / 195) * 24;
    if (profile.kind === "river") return 26 - Math.abs(across - edge - bend);
    if (profile.kind === "island") return Math.abs(across) - edge + bend;
    return Math.sign(edge) * (across - edge) + bend;
  }
  return { ...profile, cx, cz, distanceAt, fromHarbour };
}

function sampleTrack(track, x, z, safetyRadius = 0) {
  let distanceSq = Infinity;
  let elevation = 0;
  let roadFloor = Infinity;
  const safetyRadiusSq = safetyRadius * safetyRadius;
  for (let i = 0; i < track.x.length; i++) {
    const dx = x - track.x[i];
    const dz = z - track.z[i];
    const distance = dx * dx + dz * dz;
    if (distance < distanceSq) {
      distanceSq = distance;
      elevation = track.y[i];
    }
    if (distance < safetyRadiusSq) roadFloor = Math.min(roadFloor, track.y[i]);
  }
  return { distance: Math.sqrt(distanceSq), elevation, roadFloor };
}

function isInsideCircuit(track, x, z) {
  let inside = false;
  for (let i = 0; i < track.x.length; i++) {
    const j = (i + track.x.length - 1) % track.x.length;
    const z0 = track.z[i];
    const z1 = track.z[j];
    if ((z0 > z) === (z1 > z)) continue;
    const crossing = track.x[i] + (z - z0) * (track.x[j] - track.x[i]) / (z1 - z0);
    if (x < crossing) inside = !inside;
  }
  return inside;
}

function buildTerrain(track, venue, water, span) {
  const size = span + 2300;
  const segments = Math.ceil(size / 30);
  const cell = size / segments;
  const cx = (track.bounds.min_x + track.bounds.max_x) / 2;
  const cz = (track.bounds.min_z + track.bounds.max_z) / 2;
  const xMin = cx - size / 2;
  const zMin = cz - size / 2;
  const geometry = new THREE.PlaneGeometry(size, size, segments, segments);
  geometry.rotateX(-Math.PI / 2);
  geometry.translate(cx, 0, cz);

  const positions = geometry.attributes.position;
  const colors = new Float32Array(positions.count * 3);
  const baseColor = new THREE.Color(venue.ground);
  const hillColor = new THREE.Color(0x71845b);
  const color = new THREE.Color();
  // Include the whole cell diagonal so interpolated terrain stays below the road.
  const safetyRadius = (track.width_m || 14) / 2 + Math.SQRT2 * cell + 4;
  for (let i = 0; i < positions.count; i++) {
    const x = positions.getX(i);
    const z = positions.getZ(i);
    const { distance, elevation, roadFloor } = sampleTrack(track, x, z, safetyRadius);
    const undulation = Math.sin(x / 172 + z / 155) * Math.cos(z / 248 - x / 340);
    const hills = venue.hills ? Math.abs(undulation) * venue.hills * THREE.MathUtils.smoothstep(distance, 140, 620) : 0;
    let height = elevation - 1.4 + hills + undulation * venue.relief * Math.min(1, distance / 260);
    const inland = water ? -water.distanceAt(x, z) : 0;
    if (water) {
      const coastalRise = water.kind === "harbour" ? THREE.MathUtils.smoothstep(inland, 8, 400) * 42 : 0;
      const land = Math.max(height, water.kind === "harbour" ? 3 : SEA_LEVEL + 1.5) + coastalRise;
      const shore = THREE.MathUtils.smoothstep(inland, -23, 35);
      const dryMargin = water.kind === "harbour" ? 0 : 1 - THREE.MathUtils.smoothstep(distance, 12, 44);
      height = THREE.MathUtils.lerp(SEA_LEVEL - 7, land, Math.max(shore, dryMargin));
    }
    positions.setY(i, Math.min(height, roadFloor - 0.65));
    const shade = 0.96 + undulation * 0.1 + randomAt(x, z) * 0.13;
    color.copy(baseColor);
    if (water?.kind === "harbour") {
      const hillside = THREE.MathUtils.smoothstep(inland, 180, 540);
      color.lerp(hillColor, hillside * (0.75 + undulation * 0.25));
    }
    const floodlightFalloff = venue.floodlights && venue.night ? 0.28 + 0.72 * Math.exp(-distance / 120) : 1;
    color.multiplyScalar(shade * floodlightFalloff).toArray(colors, i * 3);
  }
  geometry.setAttribute("color", new THREE.BufferAttribute(colors, 3));
  geometry.setAttribute("uv", new THREE.BufferAttribute(groundUv("ground", positions.array), 2));
  geometry.computeVertexNormals();

  const mesh = new THREE.Mesh(geometry, new THREE.MeshStandardMaterial({
    ...surfaceMaps("ground"), vertexColors: true, roughness: 1,
  }));
  mesh.receiveShadow = true;
  // Sample the same triangles used by PlaneGeometry so props can sit on the mesh.
  function heightAt(x, z) {
    const gx = THREE.MathUtils.clamp((x - xMin) / cell, 0, segments - 0.001);
    const gz = THREE.MathUtils.clamp((z - zMin) / cell, 0, segments - 0.001);
    const col = Math.floor(gx);
    const row = Math.floor(gz);
    const u = gx - col;
    const v = gz - row;
    const a = row * (segments + 1) + col;
    const nw = positions.getY(a);
    const ne = positions.getY(a + 1);
    const sw = positions.getY(a + segments + 1);
    const se = positions.getY(a + segments + 2);
    return u + v <= 1
      ? nw + (ne - nw) * u + (sw - nw) * v
      : se + (sw - se) * (1 - u) + (ne - se) * (1 - v);
  }
  return { mesh, heightAt };
}

function buildDeformableCircuitGround(track, venue, water, outerTerrain, details) {
  const b = track.bounds;
  const pad = 75;
  const xMin = b.min_x - pad;
  const xMax = b.max_x + pad;
  const zMin = b.min_z - pad;
  const zMax = b.max_z + pad;
  const width = Math.max(120, xMax - xMin);
  const depth = Math.max(120, zMax - zMin);
  const cx = (xMin + xMax) / 2;
  const cz = (zMin + zMax) / 2;

  // Fine ~5.5m grid tightly fitted around the circuit & runoff for crisp wheel ruts & berms
  const cols = THREE.MathUtils.clamp(Math.round(width / 5.5), 64, 196);
  const rows = THREE.MathUtils.clamp(Math.round(depth / 5.5), 64, 196);
  const geometry = new THREE.PlaneGeometry(width, depth, cols, rows);
  geometry.rotateX(-Math.PI / 2);
  geometry.translate(cx, 0, cz);

  const positions = geometry.attributes.position;
  geometry.setAttribute("uv", new THREE.BufferAttribute(groundUv("ground", positions.array), 2));
  const baseY = new Float32Array(positions.count);
  const baseColors = new Float32Array(positions.count * 3);
  const colors = new Float32Array(positions.count * 3);

  const baseColor = new THREE.Color(venue.ground);
  const gravelColor = new THREE.Color(0xb89c74);
  const hillColor = new THREE.Color(0x71845b);
  const color = new THREE.Color();

  const isSandyVenue = venue.id === "bahrain" || venue.id === "lusail" || venue.id === "zandvoort" || venue.id === "yas_marina";
  const hasGravelRunoff = details.runoff === "gravel";
  const halfW = (track.width_m || 14) * 0.5;
  const edgeW = halfW + KERB_WIDTH_M;

  const field = new TerrainDeformationField({
    xMin,
    xMax,
    zMin,
    zMax,
    cols,
    rows,
    maxDepthM: isSandyVenue || hasGravelRunoff ? 0.95 : 0.72,
    maxBermM: 0.52,
    defaultSoftness: 0.65,
  });

  const stride = cols + 1;
  const cellDiag = Math.hypot(width / cols, depth / rows);
  const safetyRadius = halfW + cellDiag + 1.5;

  for (let row = 0; row <= rows; row++) {
    for (let col = 0; col <= cols; col++) {
      const i = row * stride + col;
      const x = positions.getX(i);
      const z = positions.getZ(i);
      const { distance, elevation, roadFloor } = sampleTrack(track, x, z, safetyRadius);
      const outerY = outerTerrain.heightAt(x, z);

      // Feather outer patch edges slightly below the coarse terrain so there is zero seam
      const edgeU = Math.min(col / 6, (cols - col) / 6, row / 6, (rows - row) / 6);
      const edgeBlend = THREE.MathUtils.clamp(edgeU, 0, 1);

      // Close to the track edge, grade shoulder near kerb level while keeping asphalt clear
      const shoulderT = 1 - THREE.MathUtils.smoothstep(distance, edgeW, edgeW + 26);
      const shoulderTarget = Math.min(roadFloor - 0.14, elevation - 0.16);
      let y = THREE.MathUtils.lerp(outerY + 0.04, shoulderTarget, shoulderT * 0.82);
      if (distance < halfW + 0.4) {
        y = Math.min(y, roadFloor - 0.24);
      }
      y = THREE.MathUtils.lerp(outerY - 0.18, y, edgeBlend);

      const underwater = Boolean(water && outerY < SEA_LEVEL + 0.35);
      if (underwater) {
        y = outerY - 0.25;
      }

      baseY[i] = y;
      positions.setY(i, y);

      // Assign physically motivated deformability by surface zone
      let softness = 0.0;
      if (!underwater && edgeBlend > 0.15) {
        if (distance < halfW - 0.8) {
          softness = 0.08;
        } else if (distance <= edgeW + 14) {
          softness = isSandyVenue || hasGravelRunoff ? 0.96 : 0.78;
        } else {
          softness = isSandyVenue ? 0.92 : 0.66;
        }
        softness *= edgeBlend;
      }
      field.softness[i] = softness;

      // Match outer terrain color smoothly, warming gravel shoulders slightly
      const undulation = Math.sin(x / 172 + z / 155) * Math.cos(z / 248 - x / 340);
      const shade = 0.96 + undulation * 0.1 + randomAt(x, z) * 0.13;
      color.copy(baseColor);
      if (hasGravelRunoff && distance > edgeW && distance < edgeW + 16) {
        color.lerp(gravelColor, 0.48 * (1 - THREE.MathUtils.smoothstep(distance, edgeW + 2, edgeW + 16)));
      }
      if (water?.kind === "harbour") {
        const inland = -water.distanceAt(x, z);
        const hillside = THREE.MathUtils.smoothstep(inland, 180, 540);
        color.lerp(hillColor, hillside * (0.75 + undulation * 0.25));
      }
      const floodlightFalloff = venue.floodlights && venue.night ? 0.28 + 0.72 * Math.exp(-distance / 120) : 1;
      color.multiplyScalar(shade * floodlightFalloff);
      baseColors[i * 3] = color.r;
      baseColors[i * 3 + 1] = color.g;
      baseColors[i * 3 + 2] = color.b;
      colors[i * 3] = color.r;
      colors[i * 3 + 1] = color.g;
      colors[i * 3 + 2] = color.b;
    }
  }

  geometry.setAttribute("color", new THREE.BufferAttribute(colors, 3));
  geometry.computeVertexNormals();

  const material = new THREE.MeshStandardMaterial({
    ...surfaceMaps("ground"),
    vertexColors: true,
    roughness: 0.96,
    metalness: 0.02,
    polygonOffset: true,
    polygonOffsetFactor: -0.5,
    polygonOffsetUnits: -1,
  });
  const mesh = new THREE.Mesh(geometry, material);
  mesh.name = "Deformable circuit terrain";
  mesh.receiveShadow = true;
  mesh.castShadow = true;

  // Exposed soil/gravel/mud tone revealed as ruts & berms deform the ground
  const soilColor = baseColor.clone().multiplyScalar(isSandyVenue ? 0.64 : 0.46);
  soilColor.r = Math.min(1, soilColor.r + 0.05);
  soilColor.g = Math.max(0, soilColor.g * 0.88);
  soilColor.b = Math.max(0, soilColor.b * 0.75);

  return { mesh, field, baseY, baseColors, soilColor, cols, rows };
}

function addInstances(group, geometry, material, parts, shadowOpts = {}) {
  if (!parts.length) {
    geometry.dispose();
    material.dispose();
    return;
  }
  const mesh = new THREE.InstancedMesh(geometry, material, parts.length);
  const transform = new THREE.Object3D();
  const color = new THREE.Color();
  parts.forEach(({ x, y, z, w, h, d, yaw = 0, tint }, i) => {
    transform.position.set(x, y, z);
    transform.rotation.y = yaw;
    transform.scale.set(w, h, d);
    transform.updateMatrix();
    mesh.setMatrixAt(i, transform.matrix);
    if (tint !== undefined) mesh.setColorAt(i, color.setHex(tint));
  });
  mesh.castShadow = shadowOpts.cast !== false;
  mesh.receiveShadow = shadowOpts.receive !== false;
  group.add(mesh);
}

function clearOfStands(stands, x, z, margin = 0) {
  return stands.every((s) => Math.hypot(x - s.x, z - s.z) >= s.length / 2 + margin);
}

function clearOfSites(sites, x, z, margin = 0) {
  return sites.every((site) => Math.hypot(x - site.x, z - site.z) >= site.radius + margin);
}

function addTrees(group, track, terrain, stands, venue, sites) {
  const trunks = [];
  const crowns = [];
  const step = venue.trees;
  const city = CITY_STYLES[venue.city];
  const { min_x, max_x, min_z, max_z } = track.bounds;
  for (let z = min_z - 270; z < max_z + 270; z += step) {
    for (let x = min_x - 270; x < max_x + 270; x += step) {
      const seed = randomAt(x, z);
      if (seed < (step < 32 ? 0.2 : 0.46)) continue;
      const px = x + (randomAt(z, x) - 0.5) * step * 0.9;
      const pz = z + (seed - 0.5) * step * 0.9;
      const { distance } = sampleTrack(track, px, pz);
      if (distance < 22 || !clearOfStands(stands, px, pz) || !clearOfSites(sites, px, pz)) continue;
      const y = terrain.heightAt(px, pz);
      if (venue.water && y < SEA_LEVEL + 1) continue;
      if (city && distance > city.clearance - 1 && seed < 0.85) continue;
      const height = 3 + seed * 6.7;
      const crown = height * 0.8;
      const tint = TREE_COLORS[Math.floor(randomAt(x + 3, z) * TREE_COLORS.length)];
      trunks.push({ x: px, y: y + height * 0.28, z: pz, w: 0.7, h: height * 0.65, d: 0.7 });
      crowns.push(
        { x: px, y: y + height * 0.71, z: pz, w: crown, h: height * 0.66, d: crown, tint },
        { x: px + crown * 0.28, y: y + height * 0.55, z: pz - crown * 0.2, w: crown * 0.8, h: height * 0.46, d: crown * 0.86, tint },
      );
    }
  }
  addInstances(group, new THREE.CylinderGeometry(0.3, 0.52, 1, 5), new THREE.MeshStandardMaterial({ color: 0x675844 }), trunks);
  addInstances(group, new THREE.IcosahedronGeometry(0.5, 1), new THREE.MeshStandardMaterial({ roughness: 1 }), crowns);
}

function makeFacadeTexture() {
  const canvas = document.createElement("canvas");
  canvas.width = canvas.height = 128;
  const ctx = canvas.getContext("2d");
  ctx.fillStyle = "#eee9df";
  ctx.fillRect(0, 0, 128, 128);
  for (let y = 9; y < 119; y += 20) {
    ctx.fillStyle = "#c8baa9";
    ctx.fillRect(0, y + 12, 128, 2);
    for (let x = 8; x < 125; x += 24) {
      ctx.fillStyle = "#545c62";
      ctx.fillRect(x, y, 12, 12);
      ctx.fillStyle = "#899698";
      ctx.fillRect(x + 2, y + 1, 4, 9);
      ctx.fillStyle = "#f4e9d7";
      ctx.fillRect(x - 1, y + 11, 14, 2);
    }
  }
  const texture = new THREE.CanvasTexture(canvas);
  texture.colorSpace = THREE.SRGBColorSpace;
  return texture;
}

function addBuildings(group, track, terrain, stands, venue, sites) {
  const facades = [];
  const roofs = [];
  const { min_x, max_x, min_z, max_z } = track.bounds;
  const style = CITY_STYLES[venue.city];
  const { step } = style;
  const palette = style.modern ? MODERN_COLORS : WALL_COLORS;
  for (let z = min_z - 425; z < max_z + 425; z += step) {
    for (let x = min_x - 320; x < max_x + 320; x += step) {
      const seed = randomAt(x, z);
      const px = x + (seed - 0.5) * 12;
      const { distance } = sampleTrack(track, px, z);
      const base = terrain.heightAt(px, z);
      if (seed < 0.2 || distance < style.clearance || (style.outside && isInsideCircuit(track, px, z))) continue;
      if (venue.water && base < SEA_LEVEL + 1) continue;
      if (!clearOfStands(stands, px, z, 12) || !clearOfSites(sites, px, z, 24)) continue;
      const w = 15 + seed * 18;
      const d = 13 + seed * 14;
      const skylineHeight = style.outside ? THREE.MathUtils.lerp(5, style.height, THREE.MathUtils.smoothstep(distance, 150, 620)) : style.height;
      const h = 8 + seed * seed * skylineHeight;
      const tint = palette[Math.floor(randomAt(x + 7, z) * palette.length)];
      facades.push({ x: px, y: base + h / 2 - 1, z, w, h: h + 2, d, tint });
      roofs.push({ x: px, y: base + h + 1.25, z, w: w + 1.5, h: style.modern ? 1.4 : 3.2, d: d + 1.5, yaw: Math.PI / 4 });
    }
  }
  addInstances(group, new THREE.BoxGeometry(), new THREE.MeshStandardMaterial({ map: makeFacadeTexture(), roughness: 0.86 }), facades);
  addInstances(group, new THREE.CylinderGeometry(0.63, 0.71, 1, 4), new THREE.MeshStandardMaterial({ color: style.roof, roughness: 0.92 }), roofs);
}

function addWater(group, layout, span) {
  const canvas = document.createElement("canvas");
  canvas.width = canvas.height = 128;
  const ctx = canvas.getContext("2d");
  ctx.fillStyle = "#a8cad0";
  ctx.fillRect(0, 0, 128, 128);
  for (let i = 0; i < 260; i++) {
    ctx.fillStyle = i % 3 ? "#a0c2c9" : "#b4d2d5";
    ctx.fillRect(randomAt(i, 1) * 128, randomAt(i, 2) * 128, 3 + randomAt(i, 3) * 13, 0.65);
  }
  const map = new THREE.CanvasTexture(canvas);
  map.colorSpace = THREE.SRGBColorSpace;
  map.wrapS = map.wrapT = THREE.RepeatWrapping;
  const size = span + 2300;
  map.repeat.setScalar(Math.round(size / 54));
  const water = new THREE.Mesh(new THREE.PlaneGeometry(size, size), new THREE.MeshStandardMaterial({
    color: layout.color, map, roughness: 0.43, metalness: 0.22,
  }));
  water.rotation.x = -Math.PI / 2;
  water.position.set(layout.cx, SEA_LEVEL, layout.cz);
  group.add(water);
  return water;
}

function addMarina(group, track, terrain, layout) {
  const hulls = [];
  const cabins = [];
  const docks = [];
  for (let mooring = -300; mooring <= -93; mooring += 44) {
    const [x, z] = layout.fromHarbour(mooring, -3 + (mooring + 280) * 0.14);
    if (terrain.heightAt(x, z) > SEA_LEVEL || sampleTrack(track, x, z).distance < 40) continue;
    docks.push({ x, y: SEA_LEVEL + 0.35, z, w: 3.2, h: 0.55, d: 36 });
    for (let slot = -1; slot <= 1; slot++) {
      const px = x + (slot % 2 ? -9 : 9);
      const pz = z + slot * 12;
      if (terrain.heightAt(px, pz) > SEA_LEVEL || sampleTrack(track, px, pz).distance < 26) continue;
      hulls.push({ x: px, y: SEA_LEVEL + 0.6, z: pz, w: 15.5, h: 1.6, d: 4.5 });
      cabins.push({ x: px - 1.5, y: SEA_LEVEL + 1.8, z: pz, w: 6.3, h: 1.25, d: 3.1 });
    }
  }
  addInstances(group, new THREE.BoxGeometry(), new THREE.MeshStandardMaterial({ color: 0xa89376 }), docks);
  addInstances(group, new THREE.SphereGeometry(0.5, 14, 8), new THREE.MeshStandardMaterial({ color: 0xf2ede4 }), hulls);
  addInstances(group, new THREE.BoxGeometry(), new THREE.MeshStandardMaterial({ color: 0xe8e5da }), cabins);
}

function addFloodlights(group, track, terrain, stands, sites, water) {
  const poles = [];
  const lamps = [];
  const n = track.x.length;
  for (let i = 0; i < n; i += 38) {
    const next = (i + 1) % n;
    const dx = track.x[next] - track.x[i];
    const dz = track.z[next] - track.z[i];
    const length = Math.hypot(dx, dz) || 1;
    const yaw = Math.atan2(-dz, dx);
    for (const side of [-1, 1]) {
      const px = track.x[i] - 37 * side * dz / length;
      const pz = track.z[i] + 37 * side * dx / length;
      if (sampleTrack(track, px, pz).distance < 21 || !clearOfStands(stands, px, pz) || !clearOfSites(sites, px, pz)) continue;
      const y = terrain.heightAt(px, pz);
      if (water && y < SEA_LEVEL + 1) continue;
      poles.push({ x: px, y: y + 8.5, z: pz, w: 0.8, h: 17, d: 0.8 });
      lamps.push({ x: px, y: y + 17, z: pz, w: 8.5, h: 1.2, d: 1.6, yaw });
    }
  }
  addInstances(group, new THREE.CylinderGeometry(0.35, 0.65, 1, 6), new THREE.MeshStandardMaterial({ color: 0x777c83 }), poles);
  addInstances(group, new THREE.BoxGeometry(), new THREE.MeshBasicMaterial({ color: 0xffefd4, toneMapped: false }), lamps);
}

function findLandmarkSite(name, track, terrain, stands, water) {
  const radius = LANDMARK_RADIUS[name];
  if (!radius) return null;
  const { min_x, max_x, min_z, max_z } = track.bounds;
  const centreX = (min_x + max_x) / 2;
  const centreZ = (min_z + max_z) / 2;
  const lapFractions = { "observation tower": 0.72, "ferris wheel": 0.94, flyer: 0.88, sphere: 0.25, "marina hotel": 0.86, "exhibition halls": 0.04 };
  const index = Math.floor(track.x.length * (lapFractions[name] ?? 0));
  let anchorX = lapFractions[name] === undefined ? centreX : track.x[index];
  let anchorZ = lapFractions[name] === undefined ? centreZ : track.z[index];
  if (name === "sakhir tower") {
    anchorX += (max_x - min_x) * 0.22;
    anchorZ += (max_z - min_z) * 0.39;
  }

  for (let offset = 0; offset <= radius + 360; offset += 27) {
    const directions = offset === 0 ? 1 : 12;
    for (let i = 0; i < directions; i++) {
      const angle = i * 2 * Math.PI / directions;
      const x = anchorX + Math.cos(angle) * offset;
      const z = anchorZ + Math.sin(angle) * offset;
      if (sampleTrack(track, x, z).distance < radius + (track.width_m || 14) / 2 + 8) continue;
      if (!clearOfStands(stands, x, z, radius)) continue;
      const y = terrain.heightAt(x, z);
      if (water && (y < SEA_LEVEL + 1 || water.distanceAt(x, z) > -radius * 0.5)) continue;
      return { x, y, z, radius };
    }
  }
  return null;
}

export class VenueScenery {
  constructor(scene) {
    this.group = new THREE.Group();
    scene.add(this.group);
    this.deformationEnabled = true;
    this.deform = null;
    this._nA = new THREE.Vector3();
  }

  rebuild(meta, stands, span, elevationScale) {
    for (const child of this.group.children) {
      child.traverse((object) => {
        if (!object.geometry) return;
        object.dispose?.();
        object.geometry.dispose();
        object.material.map?.dispose();
        object.material.dispose();
      });
    }
    this.group.clear();
    this.deform = null;
    const venue = getVenueProfile(meta);
    venue.night = Boolean(meta.weather_timeline?.[0]?.condition?.is_night);

    const track = meta.track;
    const water = waterLayout(track, venue.water);
    const terrain = buildTerrain(track, venue, water, span);
    this.terrain = terrain;
    const site = findLandmarkSite(venue.landmark, track, terrain, stands, water);
    const details = circuitDetails(venue.id);
    this.group.add(terrain.mesh);

    this.deform = buildDeformableCircuitGround(track, venue, water, terrain, details);
    this.deform.mesh.visible = this.deformationEnabled;
    this.group.add(this.deform.mesh);

    this.water = water ? addWater(this.group, water, span) : null;
    if (water?.kind === "harbour") addMarina(this.group, track, terrain, water);
    const halfWidth = (track.width_m || 14) / 2;
    const waterLevel = water ? SEA_LEVEL : null;
    const reserved = addTrackObjects(this.group, track, details.objects, {
      heightAt: terrain.heightAt,
      roadClearance: halfWidth + KERB_WIDTH_M + 2,
      wallOffset: halfWidth + details.barrier.setback,
      sites: site ? [site] : [],
      stands,
      waterLevel,
    });
    addCircuitBarriers(this.group, track, details, terrain.heightAt, reserved, waterLevel);
    if (venue.city) addBuildings(this.group, track, terrain, stands, venue, reserved);
    if (venue.trees) addTrees(this.group, track, terrain, stands, venue, reserved);
    if (venue.floodlights) addFloodlights(this.group, track, terrain, stands, reserved, water);
    if (site) {
      const landmark = buildLandmark(venue.landmark);
      landmark.position.set(site.x, site.y - 0.25, site.z);
      landmark.traverse((obj) => {
        if (obj.isMesh) {
          obj.castShadow = true;
          obj.receiveShadow = true;
        }
      });
      this.group.add(landmark);
    }

    this.setElevationScale(elevationScale);
  }

  setElevationScale(scale) {
    this.group.scale.y = scale;
  }

  setTerrainDeformationEnabled(enabled) {
    this.deformationEnabled = Boolean(enabled);
    if (this.deform) {
      this.deform.mesh.visible = this.deformationEnabled;
    }
  }

  imprintWheel(x, z, opts) {
    if (!this.deformationEnabled || !this.deform) return false;
    return this.deform.field.imprintWheel({ x, z, ...opts });
  }

  sculptTerrain(x, z, opts) {
    if (!this.deformationEnabled || !this.deform) return false;
    const changed = this.deform.field.sculptAt({ x, z, ...opts });
    if (changed) this.syncDeformedTerrain(opts?.wetness ?? 0);
    return changed;
  }

  resetTerrainDeformation() {
    if (!this.deform) return;
    this.deform.field.reset();
    this.syncDeformedTerrain(0);
  }

  getDeformableMesh() {
    return this.deformationEnabled && this.deform ? this.deform.mesh : null;
  }

  getDeformationStats() {
    return {
      enabled: this.deformationEnabled,
      imprints: this.deform ? this.deform.field.totalImprints : 0,
    };
  }

  terrainDeltaAt(x, z) {
    if (!this.deformationEnabled || !this.deform) {
      return { deltaY: 0, disturbance: 0, softness: 0, inBounds: false };
    }
    return this.deform.field.sample(x, z);
  }

  /** Flushes only the modified patch of the deformable terrain heightfield to GPU buffers. */
  syncDeformedTerrain(wetness = 0) {
    if (!this.deform) return;
    const region = this.deform.field.consumeDirtyRegion();
    if (!region) return;

    const { mesh, field, baseY, baseColors, soilColor, cols, rows } = this.deform;
    const posAttr = mesh.geometry.attributes.position;
    const colAttr = mesh.geometry.attributes.color;
    const normAttr = mesh.geometry.attributes.normal;
    const stride = cols + 1;

    const wetDarken = 1 - Math.min(1, Math.max(0, wetness)) * 0.28;
    const soilR = soilColor.r * wetDarken;
    const soilG = soilColor.g * wetDarken;
    const soilB = soilColor.b * wetDarken;

    for (let r = region.minRow; r <= region.maxRow; r++) {
      for (let c = region.minCol; c <= region.maxCol; c++) {
        const i = r * stride + c;
        const dy = field.deltas[i];
        posAttr.setY(i, baseY[i] + dy);

        const dist = field.disturbance[i];
        const b3 = i * 3;
        const br = baseColors[b3];
        const bg = baseColors[b3 + 1];
        const bb = baseColors[b3 + 2];

        // Depressed ruts darken into exposed earth/gravel; raised berms catch lighter dust
        const bermLift = dy > 0.01 ? Math.min(0.14, dy * 0.35) : 0;
        const mixT = Math.min(0.88, dist * 0.85);
        colAttr.setXYZ(
          i,
          Math.min(1, br + (soilR - br) * mixT + bermLift),
          Math.min(1, bg + (soilG - bg) * mixT + bermLift * 0.92),
          Math.min(1, bb + (soilB - bb) * mixT + bermLift * 0.8)
        );
      }
    }

    // Recompute local vertex normals across the dirty patch + 1-ring border
    const nMinR = Math.max(0, region.minRow - 1);
    const nMaxR = Math.min(rows, region.maxRow + 1);
    const nMinC = Math.max(0, region.minCol - 1);
    const nMaxC = Math.min(cols, region.maxCol + 1);
    const cellX = field.cellX;
    const cellZ = field.cellZ;

    for (let r = nMinR; r <= nMaxR; r++) {
      const rUp = Math.max(0, r - 1);
      const rDn = Math.min(rows, r + 1);
      const dzSpan = (rDn - rUp) * cellZ || cellZ;
      for (let c = nMinC; c <= nMaxC; c++) {
        const cLt = Math.max(0, c - 1);
        const cRt = Math.min(cols, c + 1);
        const dxSpan = (cRt - cLt) * cellX || cellX;

        const hL = posAttr.getY(r * stride + cLt);
        const hR = posAttr.getY(r * stride + cRt);
        const hU = posAttr.getY(rUp * stride + c);
        const hD = posAttr.getY(rDn * stride + c);

        const dhdx = (hR - hL) / dxSpan;
        const dhdz = (hD - hU) / dzSpan;
        this._nA.set(-dhdx, 1, -dhdz).normalize();
        normAttr.setXYZ(r * stride + c, this._nA.x, this._nA.y, this._nA.z);
      }
    }

    posAttr.needsUpdate = true;
    colAttr.needsUpdate = true;
    normAttr.needsUpdate = true;
  }

  groundLevel(x, z) {
    const base = this.terrain ? this.terrain.heightAt(x, z) : -2.15;
    const delta = this.deform && this.deformationEnabled ? this.deform.field.sample(x, z).deltaY : 0;
    return this.terrain ? (base + delta) * this.group.scale.y - 0.3 : -2.15;
  }
}
