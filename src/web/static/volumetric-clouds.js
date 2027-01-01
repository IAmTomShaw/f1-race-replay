import * as THREE from "three";
import { buildCloudVolume } from "./cloud-noise.js";
import { colorTarget, DEPTH_HELPERS, ScreenPass } from "./screen-pass.js";

const VOLUME_SIZE = 64;
const STEPS = 30;
const LIGHT_STEPS = 4;
const RESOLUTION_DIVISOR = 3;
// Heights above the camera: the layer stays overhead in every view and never hides the track
const BASE_M = 620;
const TOP_M = 1180;
const DRIFT_SCALE = 5;

const FRAGMENT = `
  ${DEPTH_HELPERS}
  precision highp sampler3D;
  varying vec2 vUv;
  uniform sampler3D volume;
  uniform vec3 viewOrigin;
  uniform vec3 sunDirection;
  uniform vec3 sunColor;
  uniform vec3 atmosphereColor;
  uniform vec2 drift;
  uniform vec2 texel;
  uniform float sunStrength;
  uniform float daylight;
  uniform float cloudCover;
  uniform float cloudShade;

  float density(vec3 p, bool fine) {
    float h = (p.y - ${BASE_M}.0) / ${TOP_M - BASE_M}.0;
    if (h <= 0.0 || h >= 1.0) return 0.0;
    vec3 q = vec3(p.x + drift.x, p.y * 1.5, p.z + drift.y);
    float shape = texture(volume, q / 3400.0).r;
    // Flat bases and rounded tops; overcast skies fill the layer more evenly
    float profile = smoothstep(0.0, 0.14, h) * smoothstep(1.0, mix(0.35, 0.6, cloudCover), h);
    float need = mix(0.66, 0.24, cloudCover);
    float d = smoothstep(need, need + 0.24, shape * mix(0.75, 1.0, profile)) * profile;
    if (fine && d > 0.0) d = max(0.0, d - (1.0 - texture(volume, q / 640.0).r) * 0.42 * (1.0 - d * 0.6));
    return d;
  }

  float lightThrough(vec3 p) {
    float depth = 0.0;
    float stride = 46.0;
    for (int i = 0; i < ${LIGHT_STEPS}; i++) {
      p += sunDirection * stride;
      depth += density(p, false) * stride;
      stride *= 1.5;
    }
    // The second term is light scattered many times, which keeps thick cloud from going black
    return max(exp(-depth * 0.017), 0.3 * exp(-depth * 0.0035));
  }

  void main() {
    gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0);
    bool sky = texture2D(sceneDepth, vUv).r >= 1.0
      || texture2D(sceneDepth, vUv + texel).r >= 1.0 || texture2D(sceneDepth, vUv - texel).r >= 1.0
      || texture2D(sceneDepth, vUv + vec2(texel.x, -texel.y)).r >= 1.0
      || texture2D(sceneDepth, vUv + vec2(-texel.x, texel.y)).r >= 1.0;
    if (!sky) return;
    vec3 ray = normalize(worldPosition(vUv, 1.0) - viewOrigin);
    if (ray.y < 0.035) return;

    float near = ${BASE_M}.0 / ray.y;
    float stride = (${TOP_M}.0 / ray.y - near) / ${STEPS}.0;
    float t = near + stride * pixelNoise(gl_FragCoord.xy);
    float towardsSun = dot(ray, sunDirection);
    // Mostly forward scattering, for the silver lining, with a weak lobe back at the viewer
    float phase = 0.55 + 1.5 * pow(max(0.0, towardsSun), 9.0) + 0.18 * max(0.0, -towardsSun);
    vec3 sunlight = sunColor * sunStrength * phase * cloudShade;
    vec3 skylight = mix(vec3(0.012, 0.015, 0.024), atmosphereColor * 0.62 * cloudShade, daylight);

    vec3 light = vec3(0.0);
    float through = 1.0;
    for (int i = 0; i < ${STEPS}; i++) {
      vec3 p = vec3(viewOrigin.x, 0.0, viewOrigin.z) + ray * t;
      float d = density(p, true);
      if (d > 0.004) {
        float h = (p.y - ${BASE_M}.0) / ${TOP_M - BASE_M}.0;
        float slice = 1.0 - exp(-d * min(stride, 90.0) * 0.032);
        light += (sunlight * lightThrough(p) + skylight * mix(0.55, 1.1, h)) * through * slice;
        through *= 1.0 - slice;
        if (through < 0.02) break;
      }
      t += stride;
    }
    // Distant cloud sinks into the haze
    float haze = exp(-near / 7500.0) * smoothstep(0.035, 0.11, ray.y);
    gl_FragColor = vec4(light * haze, mix(1.0, through, haze));
  }
`;

/** Ray-marched cloud layer. Output: scattered light in rgb, how much sky shows through in alpha. */
export class VolumetricClouds {
  constructor(shared) {
    this.target = colorTarget();
    const volume = new THREE.Data3DTexture(buildCloudVolume(VOLUME_SIZE), VOLUME_SIZE, VOLUME_SIZE, VOLUME_SIZE);
    volume.format = THREE.RedFormat;
    volume.minFilter = volume.magFilter = THREE.LinearFilter;
    volume.wrapS = volume.wrapT = volume.wrapR = THREE.RepeatWrapping;
    volume.unpackAlignment = 1;
    volume.needsUpdate = true;
    this.drift = new THREE.Vector2();
    this.pass = new ScreenPass(FRAGMENT, {
      ...shared,
      volume: { value: volume },
      drift: { value: this.drift },
      texel: { value: new THREE.Vector2() },
      cloudShade: { value: 1 },
    });
  }

  get texture() {
    return this.target.texture;
  }

  resize(width, height) {
    const w = Math.max(1, Math.floor(width / RESOLUTION_DIVISOR));
    const h = Math.max(1, Math.floor(height / RESOLUTION_DIVISOR));
    this.target.setSize(w, h);
    this.pass.uniforms.texel.value.set(1 / w, 1 / h);
  }

  render(renderer, atmosphere, dt) {
    this.drift.x -= (atmosphere.windX * DRIFT_SCALE + 2) * Math.min(dt, 0.1);
    this.drift.y -= atmosphere.windZ * DRIFT_SCALE * Math.min(dt, 0.1);
    this.pass.uniforms.cloudShade.value = atmosphere.cloudShade;
    this.pass.render(renderer, this.target);
  }
}
