import * as THREE from "three";
import { clearOfRoad, KERB_WIDTH_M, planCircuitEdges, roadFrame } from "./circuit-edge-layout.js";
import { groundUv, surfaceMaps } from "./surface-materials.js";
import { SURFACES } from "./surface-recipes.js";

const WALL_TOP = 0.66;
const FENCE_TOP = 1.86;

function face(buffer, a, b, c, d) {
  buffer.push(...a, ...b, ...c, ...a, ...c, ...d);
}

// UVs for the two triangles that face() writes, with u along the track and v across the face.
function faceUv(buffer, u0, u1, v0, v1) {
  buffer.push(u0, v0, u1, v0, u1, v1, u0, v0, u1, v1, u0, v1);
}

function meshFromFaces(group, name, faces, material, uv) {
  if (!faces.length) {
    material.map?.dispose();
    material.dispose();
    return;
  }
  const geometry = new THREE.BufferGeometry();
  geometry.setAttribute("position", new THREE.Float32BufferAttribute(faces, 3));
  if (uv) geometry.setAttribute("uv", new THREE.Float32BufferAttribute(uv, 2));
  geometry.computeVertexNormals();
  const mesh = new THREE.Mesh(geometry, material);
  mesh.name = name;
  mesh.castShadow = name === "Concrete walls" || name === "Steel guardrails";
  mesh.receiveShadow = true;
  group.add(mesh);
}

function at(p, height, lateral = 0) {
  return [p.x + p.nx * lateral, p.y + height, p.z + p.nz * lateral];
}

function fenceMap() {
  const canvas = document.createElement("canvas");
  canvas.width = canvas.height = 64;
  const ctx = canvas.getContext("2d");
  ctx.strokeStyle = "#53606a";
  ctx.lineWidth = 1.65;
  ctx.beginPath();
  for (let i = -64; i <= 128; i += 8) {
    ctx.moveTo(i, 0);
    ctx.lineTo(i + 64, 64);
    ctx.moveTo(i, 0);
    ctx.lineTo(i - 64, 64);
  }
  ctx.stroke();
  const texture = new THREE.CanvasTexture(canvas);
  texture.wrapS = THREE.RepeatWrapping;
  texture.colorSpace = THREE.SRGBColorSpace;
  return texture;
}

function addBarriers(group, track, segments, barrier, heightAt) {
  const solid = [];
  const solidUv = [];
  const wire = [];
  const uv = [];
  const posts = [];
  const n = track.x.length;
  const metresPerPoint = (track.length_m || n * 4) / n;
  const surface = barrier.wall ? "concrete" : "metal";
  const { tileM } = SURFACES[surface];
  const postSpacing = Math.max(1, Math.round(n * 11 / (track.length_m || n * 4)));
  for (const { a, b } of segments) {
    const startM = a.index * metresPerPoint;
    const endM = (b.index || n) * metresPerPoint;
    const groundA = Math.min(a.y - 0.05, heightAt(a.x, a.z) - 0.08);
    const groundB = Math.min(b.y - 0.05, heightAt(b.x, b.z) - 0.08);
    if (barrier.wall) {
      const footA = at(a, groundA - a.y, -0.32);
      const footB = at(b, groundB - b.y, -0.32);
      const nearA = at(a, WALL_TOP, -0.23);
      const nearB = at(b, WALL_TOP, -0.23);
      const farA = at(a, WALL_TOP, 0.25);
      const farB = at(b, WALL_TOP, 0.25);
      face(solid, footA, footB, nearB, nearA);
      face(solid, nearA, nearB, farB, farA);
      face(solid, farA, farB, at(b, groundB - b.y, 0.32), at(a, groundA - a.y, 0.32));
      const wallHeight = WALL_TOP + a.y - groundA;
      const wallTopWidth = 0.48;
      for (const [v0, v1] of [[0, wallHeight], [wallHeight, wallHeight + wallTopWidth], [wallHeight, 0]]) {
        faceUv(solidUv, startM / tileM, endM / tileM, v0 / tileM, v1 / tileM);
      }
    } else {
      for (const rail of [0.23, 0.48]) {
        face(solid, at(a, rail, -0.11), at(b, rail, -0.11), at(b, rail + 0.14, -0.11), at(a, rail + 0.14, -0.11));
        face(solid, at(a, rail + 0.14, -0.11), at(b, rail + 0.14, -0.11), at(b, rail + 0.14, 0.09), at(a, rail + 0.14, 0.09));
        for (const [v0, v1] of [[rail, rail + 0.14], [rail + 0.14, rail + 0.34]]) {
          faceUv(solidUv, startM / tileM, endM / tileM, v0 / tileM, v1 / tileM);
        }
      }
    }
    if (barrier.fence) {
      face(wire, at(a, WALL_TOP, 0.15), at(b, WALL_TOP, 0.15), at(b, FENCE_TOP, 0.31), at(a, FENCE_TOP, 0.31));
      faceUv(uv, startM / 3.2, endM / 3.2, 0, 1);
    }
    if (Math.floor(a.index / postSpacing) !== Math.floor((b.index || n) / postSpacing)) {
      posts.push({ point: a, ground: groundA, top: a.y + (barrier.fence ? FENCE_TOP + 0.04 : WALL_TOP) });
    }
  }

  meshFromFaces(group, barrier.wall ? "Concrete walls" : "Steel guardrails", solid, new THREE.MeshStandardMaterial({
    ...surfaceMaps(surface),
    color: barrier.wall ? 0xb9b8b1 : 0xadb9bd,
    metalness: barrier.wall ? 0 : 0.44,
    roughness: barrier.wall ? 1 : 0.6,
    side: THREE.DoubleSide,
  }), solidUv);
  if (barrier.fence) {
    meshFromFaces(group, "Catch fencing", wire, new THREE.MeshStandardMaterial({
      map: fenceMap(), alphaTest: 0.4, roughness: 0.9, side: THREE.DoubleSide,
    }), uv);
  }
  if (posts.length) {
    const mesh = new THREE.InstancedMesh(new THREE.BoxGeometry(), new THREE.MeshStandardMaterial({ color: 0x667076 }), posts.length);
    const pose = new THREE.Object3D();
    posts.forEach(({ point, ground, top }, i) => {
      pose.position.set(point.x + point.nx * 0.15, (ground + top) / 2, point.z + point.nz * 0.15);
      pose.scale.set(0.18, top - ground, 0.18);
      pose.updateMatrix();
      mesh.setMatrixAt(i, pose.matrix);
    });
    mesh.name = "Barrier posts";
    group.add(mesh);
  }
}

function isOuterTurn(track, point, side) {
  const n = track.x.length;
  const before = roadFrame(track, (point.index + n - 8) % n);
  const after = roadFrame(track, (point.index + 8) % n);
  return (before.tx * after.tz - before.tz * after.tx) * -side > 0.12;
}

function addRunoff(group, track, segments, style) {
  const colors = style === "red-blue" ? [0x444c56, 0x2b5e9a, 0x454f61, 0x994048, 0x4b5660] : [0xb59a73];
  const strips = colors.map(() => []);
  const edge = (track.width_m || 14) / 2 + KERB_WIDTH_M;
  for (const { a, b, side } of segments) {
    if (style === "gravel" && !isOuterTurn(track, a, side)) continue;
    const midX = (a.edgeX + b.edgeX + a.x + b.x) / 4;
    const midZ = (a.edgeZ + b.edgeZ + a.z + b.z) / 4;
    if (!clearOfRoad(track, midX, midZ, edge + 0.15)) continue;
    function stripPoint(p, f) {
      return [THREE.MathUtils.lerp(p.edgeX, p.x, f), p.y - 0.035, THREE.MathUtils.lerp(p.edgeZ, p.z, f)];
    }
    strips.forEach((positions, i) => {
      const lo = i / strips.length;
      const hi = (i + 1) / strips.length;
      face(positions, stripPoint(a, lo), stripPoint(b, lo), stripPoint(b, hi), stripPoint(a, hi));
    });
  }
  const surface = style === "red-blue" ? "asphalt" : "gravel";
  strips.forEach((positions, i) => {
    meshFromFaces(group, style === "red-blue" ? "Painted runoff" : "Gravel traps", positions,
      new THREE.MeshStandardMaterial({ ...surfaceMaps(surface), color: colors[i], roughness: 1, side: THREE.DoubleSide }),
      groundUv(surface, positions));
  });
}

function addMarshalPosts(group, track, segments, heightAt, obstacles, waterLevel) {
  const n = track.x.length;
  if (n < 15) return;
  const mesh = [];
  // Select a few gaps alongside the fence for marshal and equipment shelters.
  for (let site = 0; site < 7; site++) {
    const i = Math.floor(n * (0.11 + site * 0.123));
    const segment = segments.find(({ a, side }) => Math.abs(a.index - i) < 6 && side === (site % 2 ? -1 : 1));
    if (!segment) continue;
    const { a } = segment;
    const x = a.x + a.nx * 3.15;
    const z = a.z + a.nz * 3.15;
    const y = heightAt(x, z);
    if (waterLevel !== null && y < waterLevel + 0.2) continue;
    if (obstacles.some((s) => Math.hypot(x - s.x, z - s.z) < s.radius + 3)) continue;
    if (clearOfRoad(track, x, z, (track.width_m || 14) / 2 + 3.0)) mesh.push({ x, y, z });
  }
  if (!mesh.length) return;
  const boxes = [
    new THREE.InstancedMesh(new THREE.BoxGeometry(3.7, 1.6, 2.9), new THREE.MeshStandardMaterial({ color: 0xf08834 }), mesh.length),
    new THREE.InstancedMesh(new THREE.BoxGeometry(4.0, 0.2, 3.3), new THREE.MeshStandardMaterial({ color: 0x6d7375 }), mesh.length),
  ];
  const matrix = new THREE.Matrix4();
  mesh.forEach(({ x, y, z }, i) => {
    boxes[0].setMatrixAt(i, matrix.makeTranslation(x, y + 0.8, z));
    boxes[1].setMatrixAt(i, matrix.makeTranslation(x, y + 1.7, z));
  });
  boxes.forEach((m) => { m.name = "Marshal shelters"; });
  group.add(...boxes);
}

export function addCircuitBarriers(group, track, details, heightAt, obstacles, waterLevel) {
  const segments = planCircuitEdges(track, details.barrier.setback);
  if (details.runoff) addRunoff(group, track, segments, details.runoff);
  addBarriers(group, track, segments, details.barrier, heightAt);
  addMarshalPosts(group, track, segments, heightAt, obstacles, waterLevel);
}
