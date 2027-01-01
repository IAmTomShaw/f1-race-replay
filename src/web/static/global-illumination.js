import * as THREE from "three";
import { colorTarget, DEPTH_HELPERS, ScreenPass } from "./screen-pass.js";

const GATHER_RADIUS_M = 5;
const SAMPLES = 14;
const FADE_FROM_M = 260;
const FADE_TO_M = 620;

// One bounce of diffuse light, gathered from what is on screen around each pixel. The same
// samples say how enclosed the pixel is, which gives ambient occlusion for free.
const GATHER = `
  ${DEPTH_HELPERS}
  varying vec2 vUv;
  uniform sampler2D sceneColor;
  uniform vec3 viewOrigin;
  uniform vec2 frameSize;
  uniform float pixelsPerMetre;

  vec3 positionAt(vec2 uv) {
    return worldPosition(uv, texture2D(sceneDepth, uv).r);
  }

  // Use the neighbour on the same surface on each axis, so edges do not bend the normal
  vec3 surfaceNormal(vec3 p) {
    vec2 px = 1.0 / frameSize;
    vec3 r = positionAt(vUv + vec2(px.x, 0.0)) - p, l = p - positionAt(vUv - vec2(px.x, 0.0));
    vec3 u = positionAt(vUv + vec2(0.0, px.y)) - p, d = p - positionAt(vUv - vec2(0.0, px.y));
    return normalize(cross(dot(r, r) < dot(l, l) ? r : l, dot(u, u) < dot(d, d) ? u : d));
  }

  void main() {
    float depth = texture2D(sceneDepth, vUv).r;
    gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0);
    if (depth >= 1.0) return;
    vec3 p = worldPosition(vUv, depth);
    float range = distance(p, viewOrigin);
    float presence = 1.0 - smoothstep(${FADE_FROM_M}.0, ${FADE_TO_M}.0, range);
    if (presence <= 0.0) return;

    vec3 n = surfaceNormal(p);
    float reach = clamp(${GATHER_RADIUS_M}.0 * pixelsPerMetre / range, 5.0, 130.0);
    float spin = pixelNoise(gl_FragCoord.xy) * 6.2831853;
    vec3 light = vec3(0.0);
    float enclosed = 0.0;
    for (int i = 0; i < ${SAMPLES}; i++) {
      float angle = float(i) * 2.3999632 + spin;
      float radius = reach * sqrt((float(i) + 0.5) / ${SAMPLES}.0);
      vec2 uv = vUv + vec2(cos(angle), sin(angle)) * radius / frameSize;
      float d = texture2D(sceneDepth, uv).r;
      if (d >= 1.0 || any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) continue;
      vec3 toSample = worldPosition(uv, d) - p;
      float squared = max(dot(toSample, toSample), 0.0001);
      float facing = max(0.0, dot(n, toSample) / sqrt(squared) - 0.1);
      float weight = facing / (1.0 + squared * ${(1 / GATHER_RADIUS_M ** 2).toFixed(4)} * 2.0);
      enclosed += weight;
      light += min(texture2D(sceneColor, uv).rgb, vec3(4.0)) * weight;
    }
    float open = 1.0 - min(0.8, enclosed / ${SAMPLES}.0 * 2.1);
    gl_FragColor = vec4(light / ${SAMPLES}.0 * 2.4 * presence, mix(1.0, open, presence));
  }
`;

const BLUR = `
  ${DEPTH_HELPERS}
  varying vec2 vUv;
  uniform sampler2D source;
  uniform vec2 direction;
  void main() {
    float centre = eyeDepth(texture2D(sceneDepth, vUv).r);
    vec4 sum = texture2D(source, vUv);
    float total = 1.0;
    for (int i = -4; i <= 4; i++) {
      if (i == 0) continue;
      vec2 uv = vUv + direction * float(i);
      float gap = abs(eyeDepth(texture2D(sceneDepth, uv).r) - centre);
      float weight = exp(-float(i * i) / 10.0) * max(0.0, 1.0 - gap / (0.25 + centre * 0.025));
      sum += texture2D(source, uv) * weight;
      total += weight;
    }
    gl_FragColor = sum / total;
  }
`;

/** Screen-space global illumination. Output: bounced light in rgb, openness to the sky in alpha. */
export class GlobalIllumination {
  /** @param {object} shared uniforms describing the frame (see ReplayCinematic) */
  constructor(shared) {
    this.targets = [colorTarget(), colorTarget()];
    this.gather = new ScreenPass(GATHER, shared);
    this.blur = new ScreenPass(BLUR, {
      ...shared, source: { value: null }, direction: { value: new THREE.Vector2() },
    });
  }

  get texture() {
    return this.targets[0].texture;
  }

  resize(width, height) {
    for (const target of this.targets) target.setSize(Math.max(1, width >> 1), Math.max(1, height >> 1));
  }

  render(renderer) {
    const [a, b] = this.targets;
    this.gather.render(renderer, a);
    const { source, direction } = this.blur.uniforms;
    source.value = a.texture;
    direction.value.set(1 / a.width, 0);
    this.blur.render(renderer, b);
    source.value = b.texture;
    direction.value.set(0, 1 / a.height);
    this.blur.render(renderer, a);
  }
}
