import * as THREE from "three";
import { colorTarget, ScreenPass } from "./screen-pass.js";

const LEVELS = 5;
const THRESHOLD = 1.15;
const KNEE = 0.45;

const PREFILTER = `
  varying vec2 vUv;
  uniform sampler2D source;
  uniform sampler2D clouds;
  uniform vec2 texel;
  uniform float cloudAmount;
  vec3 bright(vec2 uv) {
    vec3 c = min(texture2D(source, uv).rgb, vec3(24.0));
    float peak = max(c.r, max(c.g, c.b));
    float soft = clamp(peak - ${(THRESHOLD - KNEE).toFixed(2)}, 0.0, ${(2 * KNEE).toFixed(2)});
    float keep = max(soft * soft / ${(4 * KNEE).toFixed(2)}, peak - ${THRESHOLD.toFixed(2)}) / max(peak, 0.0001);
    // Weighting by brightness stops single hot pixels from flickering
    return c * keep / (1.0 + peak * 0.25);
  }
  void main() {
    vec3 sum = bright(vUv + texel * vec2(-0.5, -0.5)) + bright(vUv + texel * vec2(0.5, -0.5))
             + bright(vUv + texel * vec2(-0.5, 0.5)) + bright(vUv + texel * vec2(0.5, 0.5));
    // Clouds in front of the sun dim its glow
    gl_FragColor = vec4(sum * 0.25 * mix(1.0, texture2D(clouds, vUv).a, cloudAmount), 1.0);
  }
`;

const DOWNSAMPLE = `
  varying vec2 vUv;
  uniform sampler2D source;
  uniform vec2 texel;
  void main() {
    vec3 c = texture2D(source, vUv).rgb * 4.0;
    c += texture2D(source, vUv + texel).rgb + texture2D(source, vUv - texel).rgb;
    c += texture2D(source, vUv + vec2(texel.x, -texel.y)).rgb + texture2D(source, vUv + vec2(-texel.x, texel.y)).rgb;
    gl_FragColor = vec4(c / 8.0, 1.0);
  }
`;

const UPSAMPLE = `
  varying vec2 vUv;
  uniform sampler2D source;
  uniform vec2 texel;
  void main() {
    vec3 c = texture2D(source, vUv).rgb * 4.0;
    c += 2.0 * (texture2D(source, vUv + vec2(texel.x, 0.0)).rgb + texture2D(source, vUv - vec2(texel.x, 0.0)).rgb
              + texture2D(source, vUv + vec2(0.0, texel.y)).rgb + texture2D(source, vUv - vec2(0.0, texel.y)).rgb);
    c += texture2D(source, vUv + texel).rgb + texture2D(source, vUv - texel).rgb;
    c += texture2D(source, vUv + vec2(texel.x, -texel.y)).rgb + texture2D(source, vUv + vec2(-texel.x, texel.y)).rgb;
    gl_FragColor = vec4(c / 16.0, 1.0);
  }
`;

/** Glow around anything brighter than white: the sun, lamps, sparks and glints. */
export class Bloom {
  constructor() {
    this.levels = Array.from({ length: LEVELS }, () => colorTarget());
    const uniforms = () => ({ source: { value: null }, texel: { value: new THREE.Vector2() } });
    this.prefilter = new ScreenPass(PREFILTER, { ...uniforms(), clouds: { value: null }, cloudAmount: { value: 0 } });
    this.down = new ScreenPass(DOWNSAMPLE, uniforms());
    this.up = new ScreenPass(UPSAMPLE, uniforms(), THREE.AdditiveBlending);
  }

  get texture() {
    return this.levels[0].texture;
  }

  resize(width, height) {
    this.levels.forEach((target, i) => {
      target.setSize(Math.max(1, width >> (i + 1)), Math.max(1, height >> (i + 1)));
    });
  }

  render(renderer, frame, clouds) {
    this.prefilter.uniforms.clouds.value = clouds;
    this.prefilter.uniforms.cloudAmount.value = clouds ? 1 : 0;
    this._run(renderer, this.prefilter, frame, this.levels[0]);
    for (let i = 1; i < LEVELS; i++) this._run(renderer, this.down, this.levels[i - 1], this.levels[i]);
    const autoClear = renderer.autoClear;
    renderer.autoClear = false; // each level is added on top of the next larger one
    for (let i = LEVELS - 1; i > 0; i--) this._run(renderer, this.up, this.levels[i], this.levels[i - 1]);
    renderer.autoClear = autoClear;
  }

  _run(renderer, pass, source, target) {
    pass.uniforms.source.value = source.texture;
    pass.uniforms.texel.value.set(1 / source.width, 1 / source.height);
    pass.render(renderer, target);
  }
}
