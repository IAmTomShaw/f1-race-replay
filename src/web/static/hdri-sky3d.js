// Procedural HDRI Sky & Image-Based Lighting (PMREM) renderer for the 3D F1 scene.
// Generates a linear Float32 equirectangular HDR environment texture for metallic/wet PBR
// reflections (via THREE.PMREMGenerator) and draws a crisp analytical HDR sky dome.

import * as THREE from "three";
import {
  buildEquirectangularHdriBuffer,
  computeHdriSkyParams,
  skylightParams,
  hdriStateSignature,
} from "./hdri-sky-model.js";

const HDRI_WIDTH = 192;
const HDRI_HEIGHT = 96;
const REBAKE_MIN_INTERVAL_S = 0.25;

const HDRI_DOME_VERTEX = /* glsl */ `
  varying vec3 vDir;
  void main() {
    vDir = position;
    gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
  }
`;

const HDRI_DOME_FRAGMENT = /* glsl */ `
  uniform vec3 uSunDir;
  uniform vec3 uZenith;
  uniform vec3 uHorizon;
  uniform vec3 uGroundBounce;
  uniform vec3 uSunTint;
  uniform float uSunRadiance;
  uniform float uSunClarity;
  uniform float uDaylight;
  uniform float uCloudCover;
  uniform float uPaintedClouds;
  uniform float uCloudShade;
  uniform float uTurbidity;
  uniform vec2 uCloudOffset;
  varying vec3 vDir;

  float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
  }

  float noise2(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
  }

  float fbm(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    mat2 rot = mat2(0.8, 0.6, -0.6, 0.8);
    for (int i = 0; i < 4; i++) {
      v += a * noise2(p);
      p = rot * p * 2.03 + vec2(13.1, 7.7);
      a *= 0.5;
    }
    return v;
  }

  void main() {
    vec3 dir = normalize(vDir);
    float sunDot = clamp(dot(dir, normalize(uSunDir)), -1.0, 1.0);
    vec3 col;

    if (dir.y < 0.0) {
      float gt = smoothstep(0.0, -0.45, dir.y);
      col = mix(uHorizon * 0.55, uGroundBounce, gt);
      float rim = pow(max(0.0, sunDot), 6.0) * 0.16 * (1.0 - gt) * uDaylight * uSunClarity;
      col += rim * uSunTint;
    } else {
      float elev = max(0.0, dir.y);
      float rayleighT = pow(1.0 - elev, 2.35);
      col = mix(uZenith, uHorizon, rayleighT);

      // Mie forward-scattering solar aureole & horizon glow
      float mieBroad = pow(max(0.0, sunDot), 5.0) * (0.28 + 0.035 * uTurbidity) * uSunClarity;
      float mieTight = pow(max(0.0, sunDot), 56.0) * 1.65 * uSunClarity;
      col += (mieBroad + mieTight) * mix(0.18, 1.0, uDaylight) * uSunTint;

      // HDR sun / moon disc (tone-mapped smoothly by ACESFilmic)
      float discCos = uDaylight > 0.35 ? 0.99925 : 0.99945;
      float disc = smoothstep(discCos - 0.0011, discCos + 0.00035, sunDot);
      col += disc * uSunRadiance * uSunTint;

      // Subtle atmospheric cloud veil across the HDR dome
      float cloudAmt = max(0.08 * uDaylight, uCloudCover) * uPaintedClouds;
      if (elev > 0.02 && cloudAmt > 0.01) {
        vec2 uv = dir.xz / (elev + 0.14) * 0.85 + uCloudOffset;
        float n = fbm(uv);
        float thresh = mix(0.67, 0.25, cloudAmt);
        float density = smoothstep(thresh, thresh + 0.26, n) * smoothstep(0.02, 0.18, elev);
        float silver = pow(max(0.0, sunDot), 12.0) * 0.72 * uSunClarity * uDaylight;
        float baseLum = mix(0.045, 0.80 * uCloudShade, uDaylight);
        vec3 cloudCol = vec3(baseLum, baseLum * 1.01, baseLum * 1.05) + silver * uSunTint;
        col = mix(col, cloudCol, clamp(density * (0.42 + 0.52 * uCloudCover), 0.0, 0.92));
      }

      // Crisp night starfield
      if (uDaylight < 0.35 && elev > 0.06) {
        float nightW = (1.0 - uDaylight / 0.35) * (1.0 - uCloudCover * 0.85);
        vec2 starCell = floor(vec2(atan(dir.z, dir.x), asin(elev)) * 180.0);
        float s = hash21(starCell);
        if (s > 0.9955) {
          float lum = ((s - 0.9955) / 0.0045) * 2.2 * nightW * smoothstep(0.06, 0.28, elev);
          col += lum * vec3(0.88, 0.94, 1.06);
        }
      }
    }

    gl_FragColor = vec4(col, 1.0);
    #include <tonemapping_fragment>
    #include <colorspace_fragment>
  }
`;

export class HdriSky {
  /**
   * @param {THREE.Scene} scene
   * @param {THREE.WebGLRenderer} renderer
   */
  constructor(scene, renderer) {
    this.scene = scene;
    this.renderer = renderer;
    this.enabled = true;
    this.paintedClouds = 1; // 0 when another layer draws the clouds

    this.pmremGenerator = new THREE.PMREMGenerator(renderer);
    this.pmremGenerator.compileEquirectangularShader();

    this._hdriBuffer = new Float32Array(HDRI_WIDTH * HDRI_HEIGHT * 4);
    this._equirectTex = new THREE.DataTexture(
      this._hdriBuffer,
      HDRI_WIDTH,
      HDRI_HEIGHT,
      THREE.RGBAFormat,
      THREE.FloatType
    );
    this._equirectTex.mapping = THREE.EquirectangularReflectionMapping;
    this._equirectTex.colorSpace = THREE.LinearSRGBColorSpace;
    this._equirectTex.magFilter = THREE.LinearFilter;
    this._equirectTex.minFilter = THREE.LinearFilter;

    this._envRenderTarget = null;
    this._lastSig = null;
    this._timeSinceBake = REBAKE_MIN_INTERVAL_S;
    this._cloudOffset = new THREE.Vector2();
    this.sunDirection = new THREE.Vector3(0.45, 0.81, 0.37).normalize();
    this.directSunColor = new THREE.Color(0xfff4e0);
    this.horizonColor = new THREE.Color(0x9bc4e8);

    this.dome = new THREE.Mesh(
      new THREE.SphereGeometry(8500, 32, 20),
      new THREE.ShaderMaterial({
        uniforms: {
          uSunDir: { value: this.sunDirection.clone() },
          uZenith: { value: new THREE.Color() },
          uHorizon: { value: new THREE.Color() },
          uGroundBounce: { value: new THREE.Color() },
          uSunTint: { value: new THREE.Color(1, 1, 1) },
          uSunRadiance: { value: 24.0 },
          uSunClarity: { value: 1.0 },
          uDaylight: { value: 1.0 },
          uCloudCover: { value: 0.0 },
          uPaintedClouds: { value: 1.0 },
          uCloudShade: { value: 1.0 },
          uTurbidity: { value: 2.2 },
          uCloudOffset: { value: new THREE.Vector2() },
        },
        vertexShader: HDRI_DOME_VERTEX,
        fragmentShader: HDRI_DOME_FRAGMENT,
        side: THREE.BackSide,
        depthWrite: false,
        depthTest: false,
      })
    );
    this.dome.renderOrder = -120;
    this.scene.add(this.dome);

    // Bake initial clear daylight HDRI immediately so materials have IBL from frame 1.
    this.update({ daylight: 1, cloudCover: 0, cloudShade: 1, rainAmount: 0 }, 0, null);
  }

  setEnabled(enabled) {
    this.enabled = Boolean(enabled);
    this.dome.visible = this.enabled;
    if (this.enabled) {
      if (this._envRenderTarget) {
        this.scene.environment = this._envRenderTarget.texture;
      }
      this._lastSig = null; // Force rebake/sync on next update
    } else {
      this.scene.environment = null;
    }
  }

  /**
   * Updates the HDR sky dome uniforms every frame and rebakes the PMREM IBL cubemap
   * only when the weather/time-of-day state has moved past the quantization threshold.
   *
   * @param {object} atmosphere WeatherFX.current atmosphere snapshot
   * @param {number} dt seconds since last frame
   * @param {THREE.Camera | null} camera
   * @returns {ReturnType<typeof computeHdriSkyParams>}
   */
  update(atmosphere, dt, camera) {
    const params = computeHdriSkyParams(atmosphere);
    this.sunDirection.set(params.sunDir[0], params.sunDir[1], params.sunDir[2]).normalize();
    this.directSunColor.setRGB(
      params.directSunColor[0],
      params.directSunColor[1],
      params.directSunColor[2],
      THREE.LinearSRGBColorSpace
    );
    this.horizonColor.setRGB(
      params.horizon[0],
      params.horizon[1],
      params.horizon[2],
      THREE.LinearSRGBColorSpace
    );

    if (camera) {
      this.dome.position.copy(camera.position);
    }

    const windX = atmosphere?.windX ?? 0.6;
    const windZ = atmosphere?.windZ ?? 0.3;
    this._cloudOffset.x += (windX * 0.002 + 0.0012) * Math.min(dt || 0, 0.1);
    this._cloudOffset.y += (windZ * 0.002 + 0.0006) * Math.min(dt || 0, 0.1);

    const u = this.dome.material.uniforms;
    u.uSunDir.value.copy(this.sunDirection);
    u.uZenith.value.setRGB(params.zenith[0], params.zenith[1], params.zenith[2], THREE.LinearSRGBColorSpace);
    u.uHorizon.value.copy(this.horizonColor);
    u.uGroundBounce.value.setRGB(
      params.groundBounce[0],
      params.groundBounce[1],
      params.groundBounce[2],
      THREE.LinearSRGBColorSpace
    );
    u.uSunTint.value.setRGB(params.sunTint[0], params.sunTint[1], params.sunTint[2], THREE.LinearSRGBColorSpace);
    u.uSunRadiance.value = params.sunRadiance;
    u.uSunClarity.value = params.sunClarity;
    u.uDaylight.value = params.daylight;
    u.uCloudCover.value = params.cloudCover;
    u.uPaintedClouds.value = this.paintedClouds;
    u.uCloudShade.value = params.cloudShade;
    u.uTurbidity.value = params.turbidity;
    u.uCloudOffset.value.copy(this._cloudOffset);

    if (!this.enabled) {
      return params;
    }

    if ("environmentIntensity" in this.scene) {
      this.scene.environmentIntensity = params.envIntensity;
    }

    this._timeSinceBake += Math.max(0, dt || 0);
    const sig = hdriStateSignature(atmosphere);
    if (sig !== this._lastSig && this._timeSinceBake >= REBAKE_MIN_INTERVAL_S) {
      this._rebakeEnvironment(params);
      this._lastSig = sig;
      this._timeSinceBake = 0;
    }

    return params;
  }

  _rebakeEnvironment(params) {
    buildEquirectangularHdriBuffer(HDRI_WIDTH, HDRI_HEIGHT, skylightParams(params), this._hdriBuffer);
    this._equirectTex.needsUpdate = true;

    const prevTarget = this._envRenderTarget;
    this._envRenderTarget = this.pmremGenerator.fromEquirectangular(this._equirectTex);
    this.scene.environment = this._envRenderTarget.texture;
    if (prevTarget) prevTarget.dispose();
  }

  dispose() {
    this.scene.remove(this.dome);
    this.dome.geometry.dispose();
    this.dome.material.dispose();
    this._equirectTex.dispose();
    if (this._envRenderTarget) this._envRenderTarget.dispose();
    this.pmremGenerator.dispose();
  }
}
