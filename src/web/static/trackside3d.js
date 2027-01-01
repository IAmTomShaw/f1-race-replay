// Grandstands for the replay scene: tiered stands filled with fans, roofs, and team
// flags that stream out with the wind (or hang limp when it drops). The placement comes
// from trackside-layout.js; this module turns it into instanced meshes, so thousands of
// fans cost a handful of draw calls. Fans bob and the crowd sends round a Mexican wave,
// both animated on the GPU.

import * as THREE from "three";
import { planGrandstands } from "./trackside-layout.js";

const GROUND_Y = -2.2; // matches the ground plane in scene3d.js
const FRONT_WALL_M = 1.4;
const TIER_RISE_M = 1.15;
const SEAT_SPACING_M = 1.25;
const SEAT_FILL = 0.86;
const ROOF_CLEARANCE_M = 3.6;
const ROOF_COVER = 0.7; // share of the stand's depth under the roof, from the back
const ROOF_POST_SPACING_M = 20;
const FLAG_SPACING_M = 18;
const FLAG_POLE_M = 5;
const FLAG_WIDTH_M = 3.2;
const FLAG_HEIGHT_M = 2;
const MIN_WIND_FOR_HEADING = 0.15; // m/s below which flags keep their last heading
// Beyond this camera distance a fan is under two pixels tall, so the crowd is skipped
// and the stands show just their seat colours
const FAN_DRAW_DISTANCE_M = 900;

const SHIRT_COLORS = [
  0xd40000, 0xd40000, 0xff8000, 0xff8000, 0x1e2b5c, 0x00a19c, 0x006f62, 0x2173c6,
  0xf2f2f2, 0x1a1a1a, 0xffd200, 0x6c7a89, 0xb6babd, 0x52e252,
];
const SKIN_TONES = [0xf1c27d, 0xe0ac69, 0xc68642, 0x8d5524, 0xffdbac, 0x6b4423];
const FLAG_COLORS = [0xe10600, 0xff8000, 0x00a19c, 0x1e41ff, 0x006f62, 0xffd200, 0xffffff, 0x52e252];
// Each stand gets one seat colour so stands read as distinct blocks from overhead
const SEAT_COLORS = [0x2f56b5, 0xb8323a, 0x23857a, 0x6a7385];
const CONCRETE_COLOR = 0x9aa1ab;

const CROWD_MOTION = /* glsl */ `
  vec4 fanOrigin = instanceMatrix * vec4(0.0, 0.0, 0.0, 1.0);
  float fanSeed = fract(sin(dot(fanOrigin.xz, vec2(12.9898, 78.233))) * 43758.5453);
  float bob = max(0.0, sin(uTime * (1.6 + fanSeed * 1.8) + fanSeed * 6.2831)) * 0.1;
  float wave = smoothstep(0.92, 1.0, sin(uTime * 0.55 - (fanOrigin.x + fanOrigin.z) * 0.04)) * 0.65;
  transformed.y += bob + wave;
`;

const FLAG_MOTION = /* glsl */ `
  float along = clamp(position.x / ${FLAG_WIDTH_M.toFixed(1)}, 0.0, 1.0);
  vec4 flagOrigin = instanceMatrix * vec4(0.0, 0.0, 0.0, 1.0);
  float phase = flagOrigin.x * 0.13 + flagOrigin.z * 0.07;
  // In still air the flag swings down against the pole
  float droop = -(1.0 - uWind) * 1.25;
  float cd = cos(droop);
  float sd = sin(droop);
  transformed.xy = vec2(transformed.x * cd - transformed.y * sd, transformed.x * sd + transformed.y * cd);
  transformed.z += sin(position.x * 1.9 - uTime * (2.0 + 9.0 * uWind) + phase) * (0.08 + 0.55 * uWind) * along;
`;

function mulberry32(seed) {
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6d2b79f5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

const pick = (random, list) => list[Math.floor(random() * list.length)];

/** A Lambert material whose vertices are moved by `motion` (GLSL) using uTime / uWind. */
function animatedMaterial(params, uniforms, motion) {
  const material = new THREE.MeshLambertMaterial(params);
  material.onBeforeCompile = (shader) => {
    shader.uniforms.uTime = uniforms.uTime;
    shader.uniforms.uWind = uniforms.uWind;
    shader.vertexShader = shader.vertexShader
      .replace("#include <common>", "#include <common>\nuniform float uTime;\nuniform float uWind;")
      .replace("#include <begin_vertex>", `#include <begin_vertex>\n${motion}`);
  };
  // Both animated materials share the hook's source text, so key programs by the motion
  material.customProgramCacheKey = () => motion;
  return material;
}

function instanced(geometry, material, matrices, colors) {
  const mesh = new THREE.InstancedMesh(geometry, material, matrices.length);
  matrices.forEach((m, i) => mesh.setMatrixAt(i, m));
  if (colors) {
    const color = new THREE.Color();
    colors.forEach((hex, i) => mesh.setColorAt(i, color.setHex(hex)));
  }
  mesh.instanceMatrix.needsUpdate = true;
  return mesh;
}

export class Trackside {
  /** @param {THREE.Scene} scene */
  constructor(scene) {
    this.group = new THREE.Group();
    scene.add(this.group);
    this.uniforms = { uTime: { value: 0 }, uWind: { value: 0 } };
    this.plan = [];
    this.plannedTrack = null;
    this.flagTops = [];
    this.flagHeading = 0;
    this.flagMesh = null;
    this.fanMeshes = [];
    this.standCentres = [];

    this.box = new THREE.BoxGeometry(1, 1, 1);
    this.post = new THREE.CylinderGeometry(0.22, 0.26, 1, 8).translate(0, 0.5, 0);
    this.pole = new THREE.CylinderGeometry(0.07, 0.09, FLAG_POLE_M, 6).translate(0, FLAG_POLE_M / 2, 0);
    this.body = new THREE.BoxGeometry(0.62, 1.05, 0.42).translate(0, 0.55, 0);
    this.head = new THREE.BoxGeometry(0.36, 0.36, 0.36).translate(0, 1.3, 0);
    this.cloth = new THREE.PlaneGeometry(FLAG_WIDTH_M, FLAG_HEIGHT_M, 12, 1).translate(FLAG_WIDTH_M / 2, -FLAG_HEIGHT_M / 2, 0);

    this.standMat = new THREE.MeshStandardMaterial({ roughness: 0.85, metalness: 0.05 });
    this.roofMat = new THREE.MeshStandardMaterial({ color: 0xdfe4ea, roughness: 0.45, metalness: 0.3 });
    this.poleMat = new THREE.MeshStandardMaterial({ color: 0xb8c0cc, roughness: 0.4, metalness: 0.7 });
    this.fanMat = animatedMaterial({}, this.uniforms, CROWD_MOTION);
    this.flagMat = animatedMaterial({ side: THREE.DoubleSide }, this.uniforms, FLAG_MOTION);
  }

  /** Rebuilds the stands for a track (x, y, z arrays in scene metres) at an elevation scale. */
  rebuild(track, elevScale) {
    this._clear();
    if (!track) return;
    if (track !== this.plannedTrack) {
      this.plan = planGrandstands(track);
      this.plannedTrack = track;
    }
    if (this.plan.length === 0) return;

    const parts = { tiers: [], tierColors: [], roofs: [], posts: [], fans: [], shirts: [], skins: [], poles: [] };
    this.flagTops = [];
    this.plan.forEach((stand, i) =>
      this._layoutStand(stand, elevScale, SEAT_COLORS[i % SEAT_COLORS.length], mulberry32(1000 + i * 97 + stand.trackIndex), parts)
    );

    const tiers = instanced(this.box, this.standMat, parts.tiers, parts.tierColors);
    const roofs = instanced(this.box, this.roofMat, parts.roofs);
    for (const mesh of [tiers, roofs]) {
      mesh.castShadow = true;
      mesh.receiveShadow = true;
    }
    this.fanMeshes = [
      instanced(this.body, this.fanMat, parts.fans, parts.shirts),
      instanced(this.head, this.fanMat, parts.fans, parts.skins),
    ];
    this.standCentres = this.plan.map((s) => new THREE.Vector3(s.x, s.baseY * elevScale, s.z));
    this.group.add(tiers, roofs, instanced(this.post, this.roofMat, parts.posts), ...this.fanMeshes, instanced(this.pole, this.poleMat, parts.poles));
    const flagColors = this.flagTops.map((_, i) => FLAG_COLORS[i % FLAG_COLORS.length]);
    this.flagMesh = instanced(this.cloth, this.flagMat, this._flagMatrices(), flagColors);
    this.group.add(this.flagMesh);
  }

  /**
   * @param {number} dt seconds since the last frame
   * @param {{x: number, z: number, strength: number}} wind
   * @param {THREE.Vector3} cameraPosition
   */
  update(dt, wind, cameraPosition) {
    this.uniforms.uTime.value += dt;
    this.uniforms.uWind.value = wind.strength;
    const nearest = Math.min(...this.standCentres.map((c) => c.distanceTo(cameraPosition)));
    for (const mesh of this.fanMeshes) mesh.visible = nearest < FAN_DRAW_DISTANCE_M;
    if (!this.flagMesh || Math.hypot(wind.x, wind.z) < MIN_WIND_FOR_HEADING) return;
    // Turn the flags' free edge (local +x) to point downwind
    const heading = Math.atan2(-wind.z, wind.x);
    if (Math.abs(heading - this.flagHeading) < 0.01) return;
    this.flagHeading = heading;
    this._flagMatrices().forEach((m, i) => this.flagMesh.setMatrixAt(i, m));
    this.flagMesh.instanceMatrix.needsUpdate = true;
  }

  setVisible(visible) {
    this.group.visible = visible;
  }

  _clear() {
    for (const mesh of [...this.group.children]) {
      this.group.remove(mesh);
      mesh.dispose();
    }
    this.flagMesh = null;
    this.fanMeshes = [];
    this.standCentres = [];
  }

  _flagMatrices() {
    const turn = new THREE.Quaternion().setFromAxisAngle(new THREE.Vector3(0, 1, 0), this.flagHeading);
    const one = new THREE.Vector3(1, 1, 1);
    return this.flagTops.map((top) => new THREE.Matrix4().compose(top, turn, one));
  }

  // Adds one stand's pieces to `parts` as world matrices (and colours for the fans)
  _layoutStand(stand, elevScale, seatColor, random, parts) {
    const frame = new THREE.Matrix4().compose(
      new THREE.Vector3(stand.x, 0, stand.z),
      new THREE.Quaternion().setFromAxisAngle(new THREE.Vector3(0, 1, 0), stand.yaw),
      new THREE.Vector3(1, 1, 1)
    );
    const place = (x, y, z, sx = 1, sy = 1, sz = 1) =>
      new THREE.Matrix4().multiplyMatrices(frame, new THREE.Matrix4().makeScale(sx, sy, sz).setPosition(x, y, z));
    // Scale is applied before translation in `place`, so position the scaled box by its centre
    const block = (x, yBottom, yTop, z, sx, sz) => place(x, (yBottom + yTop) / 2, z, sx, yTop - yBottom, sz);

    const front = -stand.depth / 2;
    const frontTop = stand.baseY * elevScale + FRONT_WALL_M;
    parts.tiers.push(block(0, GROUND_Y, frontTop, front - 0.2, stand.length, 0.4));
    parts.tierColors.push(CONCRETE_COLOR);

    let topY = frontTop;
    for (let k = 0; k < stand.tiers; k++) {
      topY = frontTop + (k + 1) * TIER_RISE_M;
      const z = front + (k + 0.5) * stand.tierDepth;
      parts.tiers.push(block(0, GROUND_Y, topY, z, stand.length, stand.tierDepth));
      parts.tierColors.push(seatColor);
      for (let x = -stand.length / 2 + SEAT_SPACING_M / 2; x < stand.length / 2; x += SEAT_SPACING_M) {
        if (random() > SEAT_FILL) continue;
        parts.fans.push(place(x + (random() - 0.5) * 0.3, topY, z + 0.2));
        parts.shirts.push(pick(random, SHIRT_COLORS));
        parts.skins.push(pick(random, SKIN_TONES));
      }
    }

    // Roof over the back of the stand, held up by posts along the back edge
    const roofY = topY + ROOF_CLEARANCE_M;
    const roofFront = stand.depth / 2 - stand.depth * ROOF_COVER;
    parts.roofs.push(block(0, roofY, roofY + 0.5, (roofFront + stand.depth / 2 + 0.6) / 2, stand.length + 2, stand.depth * ROOF_COVER + 0.6));
    for (let x = -stand.length / 2; x <= stand.length / 2 + 0.1; x += ROOF_POST_SPACING_M) {
      parts.posts.push(place(x, GROUND_Y, stand.depth / 2 + 0.3, 1, roofY - GROUND_Y, 1));
    }

    // Flag poles along the front edge of the roof
    const flagBase = new THREE.Vector3();
    for (let x = -stand.length / 2 + FLAG_SPACING_M / 2; x < stand.length / 2; x += FLAG_SPACING_M) {
      parts.poles.push(place(x, roofY + 0.5, roofFront));
      flagBase.set(x, roofY + 0.5 + FLAG_POLE_M - 0.1, roofFront).applyMatrix4(frame);
      this.flagTops.push(flagBase.clone());
    }
  }
}
