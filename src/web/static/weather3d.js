// 3D weather for the replay scene: falling rain or drizzle around the camera, a cloud
// layer drifting with the wind, and sun, sky and fog that dim as the weather closes in.
// The look eases toward each new weather sample over a few seconds instead of jumping.

import * as THREE from "three";
import { DEFAULT_CONDITION, approachAtmosphere, atmosphereFor, conditionKey, conditionOf } from "./weather-model.js?v=2";

const MAX_DROPS = 9000;
const MAX_CLOUDS = 36;

// Rain falls in a box around the camera, sized to how far away the camera is looking,
// with speeds given for the smallest box and scaled up with it
const RAIN_BOX_MIN = 48;
const RAIN_BOX_MAX = 512;
const RAIN_BOX_REFERENCE = 64;
const DRIZZLE_FALL_MS = 5;
const RAIN_FALL_MS = 11;
const RAIN_WIND_CARRY = 0.6;
const RAIN_STREAK_S = 0.05;

// Clouds drift faster than the real wind so the motion reads at circuit scale
const CLOUD_DRIFT_SCALE = 8;
const CLOUD_BASE_OPACITY = 0.62;
// Seen from above the cloud layer, clouds thin to a veil so the race stays visible
const CLOUD_VEIL_FROM_ABOVE = 0.35;

function makeSky() {
  const sky = new THREE.Mesh(new THREE.SphereGeometry(8000, 20, 12), new THREE.ShaderMaterial({
    uniforms: { zenith: { value: new THREE.Color() }, horizon: { value: new THREE.Color() } },
    vertexShader: /* glsl */ `
      varying vec3 direction;
      void main() {
        direction = position;
        gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
      }
    `,
    fragmentShader: /* glsl */ `
      uniform vec3 zenith;
      uniform vec3 horizon;
      varying vec3 direction;
      void main() {
        float elevation = normalize(direction).y;
        gl_FragColor = vec4(mix(horizon, zenith, smoothstep(-0.025, 0.6, elevation)), 1.0);
        #include <colorspace_fragment>
      }
    `,
    side: THREE.BackSide,
    depthWrite: false,
    depthTest: false,
  }));
  sky.renderOrder = -100;
  return sky;
}

const RAIN_VERTEX = /* glsl */ `
  uniform vec3 uCenter;
  uniform float uBox;
  uniform vec3 uOffset;
  uniform vec3 uStreak;
  attribute float aEnd;
  varying float vEnd;
  varying float vFade;

  void main() {
    // Drops sit on a lattice fixed in the world, wrapped into a box around the camera
    vec3 origin = uCenter - 0.5 * uBox;
    vec3 p = mod(position * uBox + uOffset - origin, uBox) + origin;
    p -= uStreak * aEnd;
    vEnd = aEnd;
    // Fade drops right in front of the lens instead of drawing huge streaks
    vFade = smoothstep(uBox * 0.04, uBox * 0.15, distance(p, cameraPosition));
    gl_Position = projectionMatrix * viewMatrix * vec4(p, 1.0);
  }
`;

const RAIN_FRAGMENT = /* glsl */ `
  uniform vec3 uColor;
  uniform float uOpacity;
  varying float vEnd;
  varying float vFade;

  void main() {
    gl_FragColor = vec4(uColor, uOpacity * vFade * mix(1.0, 0.15, vEnd));
  }
`;

// Small deterministic PRNG so every session gets the same sky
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

const clamp01 = (v) => Math.min(1, Math.max(0, v));
const smoothstep = (a, b, v) => {
  const t = clamp01((v - a) / (b - a));
  return t * t * (3 - 2 * t);
};
const wrap = (v, size) => ((v % size) + size) % size;

function makeCloudTexture() {
  const size = 128;
  const canvas = document.createElement("canvas");
  canvas.width = size;
  canvas.height = size;
  const ctx = canvas.getContext("2d");
  const random = mulberry32(7);
  for (let i = 0; i < 14; i++) {
    const x = size * (0.28 + random() * 0.44);
    const y = size * (0.36 + random() * 0.28);
    const r = size * (0.14 + random() * 0.16);
    const puff = ctx.createRadialGradient(x, y, 0, x, y, r);
    puff.addColorStop(0, "rgba(255,255,255,0.55)");
    puff.addColorStop(1, "rgba(255,255,255,0)");
    ctx.fillStyle = puff;
    ctx.fillRect(0, 0, size, size);
  }
  const tex = new THREE.CanvasTexture(canvas);
  tex.colorSpace = THREE.SRGBColorSpace;
  return tex;
}

export class WeatherFX {
  /**
   * @param {THREE.Scene} scene must have FogExp2 fog
   * @param {{sunLight: THREE.DirectionalLight, hemiLight: THREE.HemisphereLight}} lights
   */
  constructor(scene, { sunLight, hemiLight }) {
    this.scene = scene;
    this.sunLight = sunLight;
    this.hemiLight = hemiLight;
    this.enabled = true;
    this.key = null;
    this.target = atmosphereFor(DEFAULT_CONDITION, 0, 0);
    this.current = approachAtmosphere(null, this.target, 0);
    this._skyColor = new THREE.Color();
    this._hazeColor = new THREE.Color(0xdce8f1);
    this.sky = makeSky();
    this.useHdriSky = false;

    this.rainOffset = new THREE.Vector3();
    this.rain = this._buildRain();
    this.cloudTexture = makeCloudTexture();
    this.clouds = this._buildClouds();
    this.cloudDrift = new THREE.Vector2();
    this.cloudLayout = { cx: 0, cz: 0, altitude: 400, half: 900 };
    scene.add(this.sky, this.rain, this.clouds);
  }

  /** Eases toward the conditions of a weather sample; null means no weather data. */
  setConditions(sample) {
    const condition = conditionOf(sample);
    const key = `${conditionKey(condition)}|${sample?.wind_direction}|${sample?.wind_speed}`;
    if (key === this.key) return;
    const newScene = this.key === null;
    this.key = key;
    this.target = atmosphereFor(condition, sample?.wind_direction, sample?.wind_speed);
    if (newScene) this.current = approachAtmosphere(null, this._goal(), 0);
  }

  setEnabled(enabled) {
    this.enabled = enabled;
  }

  /** Hides the legacy gradient sky dome when HdriSky is rendering the physical sky. */
  setUseHdriSky(useHdri) {
    this.useHdriSky = Boolean(useHdri);
    this.sky.visible = !this.useHdriSky;
  }

  /** Spreads the cloud layer over a circuit centred at (cx, cz) and `span` metres across. */
  layoutForCircuit(cx, cz, span) {
    this.key = null;
    const altitude = Math.min(700, Math.max(220, span * 0.42));
    this.cloudLayout = { cx, cz, altitude, half: span * 0.85 };
    const random = mulberry32(42);
    this.clouds.children.forEach((sprite) => {
      const size = span * (0.18 + random() * 0.14);
      sprite.userData.base = new THREE.Vector3(
        (random() * 2 - 1) * this.cloudLayout.half,
        altitude * (0.92 + random() * 0.16),
        (random() * 2 - 1) * this.cloudLayout.half
      );
      sprite.userData.size = size;
      sprite.scale.set(size, size * 0.55, 1);
    });
  }

  /** Smoothed wetness of the track surface, 0 (dry) to 1 (wet). */
  get wetness() {
    return this.current.wetness;
  }

  /** Smoothed wind: scene-space vector in m/s plus strength 0..1. */
  get wind() {
    const { windX, windZ, windStrength } = this.current;
    return { x: windX, z: windZ, strength: windStrength };
  }

  /**
   * @param {number} dt wall-clock seconds since the last frame
   * @param {THREE.Camera} camera
   * @param {THREE.Vector3} focus the point the camera is looking at
   */
  update(dt, camera, focus) {
    this.current = approachAtmosphere(this.current, this._goal(), dt);
    this.sky.position.copy(camera.position);
    this._applyLighting(camera.position.distanceTo(focus));
    this._updateRain(dt, camera, focus);
    this._updateClouds(dt, camera);
  }

  // With weather effects off, ease back to a clear, dry scene but keep the real wind
  // for the trackside flags
  _goal() {
    if (this.enabled) return this.target;
    const { daylight, windX, windZ, windStrength } = this.target;
    const clear = atmosphereFor({ ...DEFAULT_CONDITION, is_night: daylight === 0 }, 0, 0);
    return { ...clear, windX, windZ, windStrength };
  }

  _buildRain() {
    const positions = new Float32Array(MAX_DROPS * 2 * 3);
    const ends = new Float32Array(MAX_DROPS * 2);
    const random = mulberry32(1234);
    for (let i = 0; i < MAX_DROPS; i++) {
      const seed = [random(), random(), random()];
      positions.set(seed, i * 6);
      positions.set(seed, i * 6 + 3);
      ends[i * 2 + 1] = 1;
    }
    const geometry = new THREE.BufferGeometry();
    geometry.setAttribute("position", new THREE.BufferAttribute(positions, 3));
    geometry.setAttribute("aEnd", new THREE.BufferAttribute(ends, 1));
    geometry.setDrawRange(0, 0);

    const material = new THREE.ShaderMaterial({
      uniforms: {
        uCenter: { value: new THREE.Vector3() },
        uBox: { value: RAIN_BOX_REFERENCE },
        uOffset: { value: new THREE.Vector3() },
        uStreak: { value: new THREE.Vector3() },
        uColor: { value: new THREE.Color(0xc4d4ea) },
        uOpacity: { value: 0 },
      },
      vertexShader: RAIN_VERTEX,
      fragmentShader: RAIN_FRAGMENT,
      transparent: true,
      depthWrite: false,
    });
    const rain = new THREE.LineSegments(geometry, material);
    rain.frustumCulled = false;
    rain.visible = false;
    rain.renderOrder = 2;
    return rain;
  }

  _buildClouds() {
    const group = new THREE.Group();
    const random = mulberry32(99);
    for (let i = 0; i < MAX_CLOUDS; i++) {
      const sprite = new THREE.Sprite(
        new THREE.SpriteMaterial({ map: this.cloudTexture, transparent: true, depthWrite: false, opacity: 0 })
      );
      // Clouds appear one by one as cover grows, in a fixed random order
      sprite.userData.threshold = random();
      sprite.userData.base = new THREE.Vector3();
      sprite.userData.size = 300;
      sprite.visible = false;
      group.add(sprite);
    }
    return group;
  }

  _applyLighting(focusDistance) {
    const a = this.current;
    this.sunLight.intensity = a.sunIntensity;
    this.hemiLight.intensity = a.hemiIntensity;
    this._skyColor.setRGB(a.skyColor[0], a.skyColor[1], a.skyColor[2], THREE.SRGBColorSpace);
    const { zenith, horizon } = this.sky.material.uniforms;
    zenith.value.copy(this._skyColor);
    horizon.value.copy(this._skyColor).lerp(this._hazeColor, 0.015 + a.daylight * 0.26);
    this.scene.fog.color.copy(horizon.value);
    // Preserve the visibility of the track in wide orbit views of long circuits.
    this.scene.fog.density = a.fogDensity * (1300 / Math.max(1300, focusDistance));
  }

  _updateRain(dt, camera, focus) {
    const amount = this.current.rainAmount;
    this.rain.visible = amount > 0.01;
    if (!this.rain.visible) return;

    const distance = camera.position.distanceTo(focus);
    const box = 2 ** Math.round(Math.log2(Math.min(RAIN_BOX_MAX, Math.max(RAIN_BOX_MIN, distance * 0.5))));
    const scale = box / RAIN_BOX_REFERENCE;
    const heaviness = clamp01((amount - 0.35) / 0.65);
    const fall = (DRIZZLE_FALL_MS + (RAIN_FALL_MS - DRIZZLE_FALL_MS) * heaviness) * scale;
    const vx = this.current.windX * RAIN_WIND_CARRY * scale;
    const vz = this.current.windZ * RAIN_WIND_CARRY * scale;

    this.rainOffset.set(
      wrap(this.rainOffset.x + vx * dt, box),
      wrap(this.rainOffset.y - fall * dt, box),
      wrap(this.rainOffset.z + vz * dt, box)
    );
    const u = this.rain.material.uniforms;
    u.uBox.value = box;
    u.uOffset.value.copy(this.rainOffset);
    u.uStreak.value.set(vx, -fall, vz).multiplyScalar(RAIN_STREAK_S * (0.6 + 0.4 * heaviness));
    u.uOpacity.value = 0.22 + 0.33 * amount;
    // Put the camera at the back of the box so the rain fills the view
    camera.getWorldDirection(u.uCenter.value);
    u.uCenter.value.multiplyScalar(box * 0.35).add(camera.position);
    this.rain.geometry.setDrawRange(0, Math.round(amount * MAX_DROPS) * 2);
  }

  _updateClouds(dt, camera) {
    const { cloudCover, cloudShade, windX, windZ } = this.current;
    const { cx, cz, altitude, half } = this.cloudLayout;
    this.cloudDrift.x = wrap(this.cloudDrift.x + windX * CLOUD_DRIFT_SCALE * dt, half * 2);
    this.cloudDrift.y = wrap(this.cloudDrift.y + windZ * CLOUD_DRIFT_SCALE * dt, half * 2);
    const veil = 1 - (1 - CLOUD_VEIL_FROM_ABOVE) * smoothstep(altitude, altitude * 1.25, camera.position.y);

    for (const sprite of this.clouds.children) {
      const { threshold, base, size } = sprite.userData;
      const presence = smoothstep(threshold - 0.08, threshold + 0.08, cloudCover);
      sprite.visible = presence > 0.01;
      if (!sprite.visible) continue;
      sprite.position.set(
        cx + wrap(base.x + this.cloudDrift.x + half, half * 2) - half,
        base.y,
        cz + wrap(base.z + this.cloudDrift.y + half, half * 2) - half
      );
      const nearFade = smoothstep(size * 0.5, size * 1.4, sprite.position.distanceTo(camera.position));
      sprite.material.opacity = CLOUD_BASE_OPACITY * presence * veil * nearFade;
      sprite.material.color.setScalar(cloudShade);
    }
  }
}
