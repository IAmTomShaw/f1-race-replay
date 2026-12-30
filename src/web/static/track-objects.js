import * as THREE from "three";
import { clearOfRoad, roadFrame } from "./circuit-edge-layout.js";

// Half extents in metres across and along the local direction of travel.
const FOOTPRINTS = {
  "banked oval": [15, 39],
  canopies: [11, 31],
  castle: [10, 23],
  "champions wall": [1, 14],
  "covered stand": [13, 30],
  memorial: [6, 7],
  paddock: [13, 38],
  pavilion: [11, 17],
  plaza: [16, 21],
  pontoon: [4, 18],
  pool: [11, 25],
  terrace: [12, 24],
  "wing roof": [14, 34],
};

function box(group, w, h, d, tint, x, y, z, material) {
  const mesh = new THREE.Mesh(new THREE.BoxGeometry(w, h, d), material ?? new THREE.MeshStandardMaterial({ color: tint, roughness: 0.82 }));
  mesh.position.set(x, y, z);
  mesh.castShadow = true;
  mesh.receiveShadow = true;
  group.add(mesh);
  return mesh;
}

function sign(group, title, w, x, y, z) {
  const canvas = document.createElement("canvas");
  canvas.width = 256;
  canvas.height = 48;
  const ctx = canvas.getContext("2d");
  ctx.fillStyle = "#f1efe9";
  ctx.fillRect(0, 0, 256, 48);
  ctx.fillStyle = "#293647";
  ctx.font = "bold 17px sans-serif";
  ctx.textAlign = "center";
  ctx.textBaseline = "middle";
  ctx.fillText(title, 128, 24);
  const map = new THREE.CanvasTexture(canvas);
  map.colorSpace = THREE.SRGBColorSpace;
  const material = new THREE.MeshStandardMaterial({ map });
  box(group, 0.1, 0.75, w, 0xffffff, x, y, z, material);
}

function stand(group, kind, color, depth, length, towardsRoad) {
  const tiers = kind === "terrace" ? 5 : 8;
  const run = depth * 1.82 / tiers;
  for (let row = 0; row < tiers; row++) {
    const x = (depth - (row + 0.5) * run) * towardsRoad;
    box(group, run + 0.08, 0.48 + row * 0.42, length * 1.92, 0x9b9b96, x, (0.48 + row * 0.42) / 2, 0);
    box(group, run * 0.81, 0.2, length * 1.72, row % 3 === 2 ? 0xc9cecb : color, x, 0.55 + row * 0.42, 0);
  }
  if (kind === "terrace") return;
  for (const z of [-length * 0.83, 0, length * 0.83]) {
    box(group, 0.55, 5.9, 0.64, 0x68747a, -towardsRoad * depth * 0.76, 2.95, z);
  }
  box(group, depth * 1.96, 0.47, length * 2, color, 0, 6.1, 0);
}

function buildSideObject(group, kind, color, toward) {
  const [w, d] = FOOTPRINTS[kind];
  switch (kind) {
    case "covered stand":
    case "terrace":
      stand(group, kind, color, w, d, toward);
      break;
    case "wing roof":
    case "paddock": {
      box(group, w * 1.8, 4.2, d * 1.81, 0xb6b9b7, 0, 2.1, 0);
      box(group, w * 1.9, 1.1, d * 1.88, 0x627581, 0, 4.55, 0);
      const roof = box(group, w * 2, 0.52, d * 1.98, color, 0, 5.4, 0);
      if (kind === "wing roof") roof.rotation.z = -toward * 0.19;
      for (let z = -d * 0.76; z <= d * 0.76; z += 6) {
        box(group, 0.2, 2.6, 3.8, 0x46545e, toward * w * 0.905, 1.35, z);
      }
      break;
    }
    case "castle":
      box(group, 4.5, 5.8, d * 1.85, color, 0, 2.9, 0);
      for (let z = -d * 0.87; z <= d * 0.87; z += 3.4) {
        box(group, 4.65, 1.2, 1.55, color, 0, 6.35, z);
      }
      for (const z of [-d * 0.72, d * 0.72]) {
        const tower = new THREE.Mesh(new THREE.CylinderGeometry(4.15, 4.45, 8.8, 10), new THREE.MeshStandardMaterial({ color }));
        tower.position.set(-toward * 1.2, 4.4, z);
        group.add(tower);
      }
      break;
    case "canopies":
      for (let z = -d * 0.68; z <= d * 0.69; z += 13.5) {
        box(group, w * 1.55, 0.2, 10, 0x9e9d85, 0, 0.1, z);
        for (const x of [-6.4, 6.4]) box(group, 0.3, 3.25, 0.3, 0xc2c7c5, x, 1.62, z);
        const roof = new THREE.Mesh(new THREE.ConeGeometry(1, 1, 4), new THREE.MeshStandardMaterial({ color }));
        roof.rotation.y = Math.PI / 4;
        roof.scale.set(9.3, 3.7, 7.8);
        roof.position.set(0, 4.95, z);
        group.add(roof);
      }
      break;
    case "pool":
      box(group, w * 2, 0.44, d * 2, 0xc7bdab, 0, 0.18, 0);
      box(group, w * 1.62, 0.07, d * 1.74, color, 0, 0.43, 0);
      for (let x = -0.6 * w; x <= w * 0.65; x += 2.65) {
        box(group, 0.09, 0.035, d * 1.7, 0xd6e5e5, x, 0.49, 0);
      }
      break;
    case "pontoon":
      box(group, w * 1.8, 0.44, d * 1.92, color, 0, 0.23, 0);
      for (let z = -0.88 * d; z < d * 0.89; z += 3.25) {
        for (const side of [-1, 1]) box(group, 0.24, 1.1, 0.24, 0x817f73, side * w * 0.81, 0.56, z);
      }
      break;
    case "champions wall":
      box(group, 0.58, 1.2, d * 1.95, color, 0, 0.6, 0);
      sign(group, "WALL OF CHAMPIONS", d * 1.6, toward * 0.33, 0.73, 0);
      break;
    case "memorial":
      box(group, 8.8, 0.25, 12, 0x969d91, 0, 0.12, 0);
      box(group, 2.2, 0.9, 2.8, 0xa7a59b, 0, 0.63, 0);
      box(group, 1.5, 0.12, 1.1, color, 0, 1.14, 0);
      sign(group, "AYRTON SENNA", 4, toward * 2, 1.0, -1.4);
      break;
    case "banked oval":
      box(group, w * 1.9, 0.54, d * 1.95, color, 0, 2.2, 0).rotation.z = toward * 0.27;
      box(group, 0.85, 0.9, d * 1.91, 0xaaa497, -toward * w * 0.9, 5.6, 0);
      for (const z of [-d * 0.73, 0, d * 0.73]) box(group, 1.1, 4.2, 1.25, 0xa0998e, -toward * w * 0.72, 2, z);
      break;
    case "plaza":
      box(group, w * 2, 0.31, d * 2, color, 0, 0.15, 0);
      box(group, 0.4, 10.8, 0.43, 0xe1e6e5, 0, 5.4, 0);
      for (const x of [-8.3, 8.3]) box(group, 4.8, 0.22, 20, 0x7097a4, x, 0.33, 0);
      break;
    case "pavilion":
      box(group, w * 1.81, 2.45, d * 1.74, 0x6d8794, 0, 1.24, 0);
      box(group, w * 2, 0.55, d * 1.89, color, 0, 2.92, 0).rotation.z = -toward * 0.16;
      for (const z of [-d * 0.68, 0, d * 0.68]) box(group, 0.38, 2.8, 0.38, 0xc0c5c1, toward * w * 0.8, 1.4, z);
      break;
  }
}

function nearStand(stands, x, z, radius) {
  return stands.some((s) => {
    const dx = x - s.x;
    const dz = z - s.z;
    const cosine = Math.cos(s.yaw ?? 0);
    const sine = Math.sin(s.yaw ?? 0);
    const along = Math.max(0, Math.abs(dx * cosine - dz * sine) - s.length / 2);
    const across = Math.max(0, Math.abs(dx * sine + dz * cosine) - s.depth / 2);
    return Math.hypot(along, across) < radius;
  });
}

function turnIndex(track, spec) {
  const corner = track.corners?.find((c) => c.label === spec.turn);
  if (!corner) return Math.min(track.x.length - 1, Math.floor(track.x.length * spec.lap));
  let best = Infinity;
  let index = 0;
  for (let i = 0; i < track.x.length; i++) {
    const distance = (track.x[i] - corner.x) ** 2 + (track.z[i] - corner.z) ** 2;
    if (distance < best) {
      best = distance;
      index = i;
    }
  }
  return index;
}

function fitSide(track, spec, context) {
  const [w, d] = FOOTPRINTS[spec.kind];
  const radius = Math.hypot(w, d);
  const n = track.x.length;
  const ix = turnIndex(track, spec);
  const shoulders = spec.kind === "champions wall" ? [0.5, 3, 9, 22] : [3, 12, 25, 52, 82, 125, 170];
  for (const shift of [0, 5, -5, 14, -14, 27, -27, 48, -48, 85, -85, 125, -125]) {
    const frame = roadFrame(track, (ix + shift + n) % n);
    for (const shoulder of shoulders) for (const side of [1, -1]) {
      const offset = context.wallOffset + w + shoulder;
      const x = frame.x + frame.tz * side * offset;
      const z = frame.z - frame.tx * side * offset;
      if (nearStand(context.stands, x, z, radius) || context.sites.some((s) => Math.hypot(x - s.x, z - s.z) < radius + s.radius)) continue;
      let clear = true;
      for (let across = -w; across <= w + 0.1 && clear; across += w) {
        for (let along = -d; along <= d + 0.1; along += d / 2) {
          const px = x + frame.tz * across + frame.tx * along;
          const pz = z - frame.tx * across + frame.tz * along;
          if (!clearOfRoad(track, px, pz, context.roadClearance)) {
            clear = false;
            break;
          }
        }
      }
      if (!clear) continue;
      const ground = context.heightAt(x, z);
      const isPontoon = spec.kind === "pontoon";
      if (context.waterLevel !== null && ground < context.waterLevel + 0.25 && !isPontoon) continue;
      const y = isPontoon && context.waterLevel !== null ? Math.max(ground, context.waterLevel) : ground;
      return { ...frame, x, y, z, radius, toward: -side };
    }
  }
  return null;
}

function addCrossing(group, track, spec, context) {
  const n = track.x.length;
  const ix = turnIndex(track, spec);
  const isTunnel = spec.kind === "tunnel canopy";
  const depth = isTunnel ? 25 : 5.5;
  for (const shift of [0, -6, 6, -15, 15, -24, 24, -40, 40]) {
    const frame = roadFrame(track, (ix + shift + n) % n);
    const width = context.wallOffset + 2.7;
    let postsClear = true;
    for (const side of [-1, 1]) for (const along of [-depth / 2, depth / 2]) {
      const x = frame.x + frame.tz * side * width + frame.tx * along;
      const z = frame.z - frame.tx * side * width + frame.tz * along;
      postsClear &&= clearOfRoad(track, x, z, context.roadClearance + 0.85) && !nearStand(context.stands, x, z, 1.5);
    }
    if (!postsClear) continue;
    // The upper and lower parts of some circuits pass through the same area.
    // Reject a crossing if it would span a substantially higher racing surface.
    const clearAboveRoad = track.x.every((x, i) => {
      if ((track.y[i] ?? 0) <= frame.y + 1.3) return true;
      const dx = x - frame.x;
      const dz = track.z[i] - frame.z;
      return Math.abs(dx * frame.tz - dz * frame.tx) > width + 8
        || Math.abs(dx * frame.tx + dz * frame.tz) > depth / 2 + 8;
    });
    if (!clearAboveRoad) continue;
    const object = new THREE.Group();
    const height = 5.5;
    for (const side of [-1, 1]) for (const z of [-depth / 2, depth / 2]) {
      box(object, 1.25, height + 2.5, 1.3, spec.color, side * width, (height - 2.5) / 2, z);
    }
    box(object, width * 2 + 1.3, isTunnel ? 0.5 : 0.8, depth + 1.4, spec.color, 0, height + 0.35, 0);
    if (!isTunnel) {
      for (const side of [-1, 1]) box(object, width * 2 + 1.1, 0.65, 0.2, 0x6e786f, 0, height + 1, side * depth / 2);
    }
    object.name = spec.kind;
    object.position.set(frame.x, frame.y, frame.z);
    object.rotation.y = Math.atan2(frame.tx, frame.tz);
    group.add(object);
    return;
  }
}

export function addTrackObjects(group, track, objects, context) {
  const sites = [...context.sites];
  for (const spec of objects) {
    if (spec.kind === "tunnel canopy" || spec.kind === "pedestrian bridge") {
      addCrossing(group, track, spec, context);
      continue;
    }
    const site = fitSide(track, spec, { ...context, sites });
    if (!site) continue;
    const object = new THREE.Group();
    object.name = spec.kind;
    object.position.set(site.x, site.y, site.z);
    object.rotation.y = Math.atan2(site.tx, site.tz);
    buildSideObject(object, spec.kind, spec.color, site.toward);
    group.add(object);
    sites.push(site);
  }
  return sites;
}
