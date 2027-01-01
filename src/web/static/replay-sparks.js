import * as THREE from "three";
import { sparkRate, stepSpark } from "./sparks-model.js";

const CAPACITY = 900;
const VISIBLE_RANGE_M = 320;
const STREAK_SECONDS = 0.022;
const HOT = 9; // radiance of a fresh spark, well above the bloom threshold

/** Glowing streaks thrown up by cars whose floor touches the road. */
export class ReplaySparks {
  constructor(scene) {
    this.sparks = [];
    this.credit = new WeakMap();
    this.geometry = new THREE.BufferGeometry();
    for (const [name, size] of [["position", 3], ["heat", 1]]) {
      this.geometry.setAttribute(name, new THREE.BufferAttribute(new Float32Array(CAPACITY * 2 * size), size)
        .setUsage(THREE.DynamicDrawUsage));
    }
    this.lines = new THREE.LineSegments(this.geometry, new THREE.ShaderMaterial({
      vertexShader: `
        attribute float heat;
        varying float vHeat;
        void main() {
          vHeat = heat;
          gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
        }
      `,
      fragmentShader: `
        varying float vHeat;
        void main() {
          vec3 glow = mix(vec3(1.0, 0.16, 0.02), vec3(1.0, 0.66, 0.28), vHeat);
          gl_FragColor = vec4(glow * vHeat * ${HOT.toFixed(1)}, 1.0);
          #include <tonemapping_fragment>
          #include <colorspace_fragment>
        }
      `,
      transparent: true,
      depthWrite: false,
      blending: THREE.AdditiveBlending,
    }));
    this.lines.frustumCulled = false;
    this.reset();
    scene.add(this.lines);
  }

  reset() {
    this.sparks = [];
    this.credit = new WeakMap();
    this.geometry.setDrawRange(0, 0);
  }

  update(dt, camera, cars, wetness) {
    if (dt <= 0) return;
    const alive = this.sparks.map((spark) => stepSpark(spark, dt)).filter(Boolean);
    const fresh = cars.flatMap((car) => this._emit(car, dt, camera, wetness));
    this.sparks = [...alive, ...fresh].slice(-CAPACITY);
    this._upload();
  }

  _emit(car, dt, camera, wetness) {
    if (!car.visible || car.pos.distanceToSquared(camera.position) > VISIBLE_RANGE_M ** 2) return [];
    const { bottoming, chassisHeave } = car.lastPose;
    const rate = sparkRate({ speedKph: car.speedKph, bottoming, dropM: -chassisHeave, wetness });
    const owed = (this.credit.get(car) ?? 0) + rate * dt;
    this.credit.set(car, owed % 1);
    return Array.from({ length: Math.floor(owed) }, () => this._spawn(car));
  }

  _spawn({ pos, forward, group, speedKph }) {
    const scale = group.scale.x;
    const across = (Math.random() - 0.5) * 0.5;
    const back = 0.4 + Math.random() * 1.6;
    // They leave the plank nearly at road speed, so relative to the car they stream backwards
    const drag = (speedKph / 3.6) * (0.25 + Math.random() * 0.35);
    const spread = (Math.random() - 0.5) * 7;
    return {
      x: pos.x + (forward.z * across - forward.x * back) * scale,
      y: pos.y + 0.06 * scale,
      z: pos.z + (-forward.x * across - forward.z * back) * scale,
      floor: pos.y + 0.02,
      vx: forward.x * drag + forward.z * spread,
      vy: 1.5 + Math.random() * 5.5,
      vz: forward.z * drag - forward.x * spread,
      age: 0,
      life: 0.25 + Math.random() * 0.6,
    };
  }

  _upload() {
    const { position, heat } = this.geometry.attributes;
    this.sparks.forEach((s, i) => {
      position.setXYZ(i * 2, s.x, s.y, s.z);
      position.setXYZ(i * 2 + 1, s.x - s.vx * STREAK_SECONDS, s.y - s.vy * STREAK_SECONDS, s.z - s.vz * STREAK_SECONDS);
      const glow = (1 - s.age / s.life) ** 1.5;
      heat.setX(i * 2, glow);
      heat.setX(i * 2 + 1, glow * 0.25);
    });
    this.geometry.setDrawRange(0, this.sparks.length * 2);
    position.needsUpdate = true;
    heat.needsUpdate = true;
  }
}
