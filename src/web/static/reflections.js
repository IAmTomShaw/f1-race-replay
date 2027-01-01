import * as THREE from "three";
import { colorTarget, DEPTH_HELPERS, ScreenPass } from "./screen-pass.js";

const STEPS = 44;
const REFINEMENTS = 5;

const MASK_VERTEX = `
  varying vec3 vNormal;
  varying float vEye;
  void main() {
    vNormal = mat3(modelMatrix) * normal;
    vec4 view = modelViewMatrix * vec4(position, 1.0);
    vEye = -view.z;
    gl_Position = projectionMatrix * view;
  }
`;

// Marks where reflective surfaces are actually visible: normal in rgb, shininess in alpha.
const MASK_FRAGMENT = `
  ${DEPTH_HELPERS}
  uniform vec2 maskSize;
  uniform float shine;
  varying vec3 vNormal;
  varying float vEye;
  void main() {
    float seen = eyeDepth(texture2D(sceneDepth, gl_FragCoord.xy / maskSize).r);
    if (abs(seen - vEye) > 0.12 + vEye * 0.012) discard;
    vec3 n = normalize(vNormal);
    gl_FragColor = vec4((n.y < 0.0 ? -n : n) * 0.5 + 0.5, shine);
  }
`;

const TRACE = `
  ${DEPTH_HELPERS}
  varying vec2 vUv;
  uniform sampler2D sceneColor;
  uniform sampler2D mask;
  uniform mat4 viewProjection;
  uniform vec3 viewOrigin;

  float ripple(vec2 p) {
    return sin(p.x * 3.1 + sin(p.y * 2.3)) * sin(p.y * 2.7 + sin(p.x * 1.9));
  }

  void main() {
    gl_FragColor = vec4(0.0);
    vec4 surface = texture2D(mask, vUv);
    if (surface.a < 0.02) return;
    vec3 p = worldPosition(vUv, texture2D(sceneDepth, vUv).r);
    vec3 view = p - viewOrigin;
    float range = length(view);
    view /= range;
    vec3 n = surface.rgb * 2.0 - 1.0;
    n.xz += vec2(ripple(p.xz), ripple(p.zx + 7.3)) * 0.012;
    n = normalize(n);
    vec3 ray = reflect(view, n);
    if (ray.y < 0.0) return;
    float fresnel = 0.05 + 0.95 * pow(1.0 - max(0.0, dot(-view, n)), 4.0);

    float stride = 0.25 + range * 0.006;
    float travelled = stride * (0.4 + pixelNoise(gl_FragCoord.xy));
    float before = 0.0;
    for (int i = 0; i < ${STEPS}; i++) {
      vec4 clip = viewProjection * vec4(p + ray * travelled, 1.0);
      if (clip.w <= 0.0) return;
      vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
      if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return;
      float behind = clip.w - eyeDepth(texture2D(sceneDepth, uv).r);
      if (behind > 0.0 && behind < stride * 1.6 + 0.5) {
        float low = before, high = travelled;
        for (int k = 0; k < ${REFINEMENTS}; k++) {
          float middle = (low + high) * 0.5;
          clip = viewProjection * vec4(p + ray * middle, 1.0);
          uv = clip.xy / clip.w * 0.5 + 0.5;
          if (clip.w > eyeDepth(texture2D(sceneDepth, uv).r)) high = middle; else low = middle;
        }
        // Skip hits on the reflecting surface itself
        if (texture2D(mask, uv).a > 0.02 && high < 1.5) return;
        vec2 border = smoothstep(vec2(0.0), vec2(0.12), uv) * smoothstep(vec2(0.0), vec2(0.12), 1.0 - uv);
        float fade = border.x * border.y * (1.0 - smoothstep(60.0, 190.0, high));
        gl_FragColor = vec4(min(texture2D(sceneColor, uv).rgb, vec3(12.0)), surface.a * mix(0.22, 1.0, fresnel) * fade);
        return;
      }
      before = travelled;
      stride *= 1.09;
      travelled += stride;
    }
  }
`;

/** Screen-space reflections on chosen meshes: the road, more so when wet, and open water. */
export class Reflections {
  constructor(shared) {
    this.shared = shared;
    this.maskSize = { value: new THREE.Vector2() };
    this.maskTarget = colorTarget({ type: THREE.UnsignedByteType, filter: THREE.NearestFilter });
    this.target = colorTarget();
    this.maskScene = new THREE.Scene();
    this.maskScene.matrixWorldAutoUpdate = false;
    this.surfaces = [];
    this.trace = new ScreenPass(TRACE, { ...shared, mask: { value: this.maskTarget.texture } });
  }

  get texture() {
    return this.target.texture;
  }

  resize(width, height) {
    const w = Math.max(1, width >> 1);
    const h = Math.max(1, height >> 1);
    this.maskTarget.setSize(w, h);
    this.target.setSize(w, h);
    this.maskSize.value.set(w, h);
  }

  /** @param {{mesh: THREE.Mesh, shine: () => number}[]} surfaces */
  setSurfaces(surfaces) {
    for (const { proxy } of this.surfaces) {
      this.maskScene.remove(proxy);
      proxy.material.dispose();
    }
    this.surfaces = surfaces.map(({ mesh, shine }) => {
      const proxy = new THREE.Mesh(mesh.geometry, new THREE.ShaderMaterial({
        uniforms: { ...this.shared, maskSize: this.maskSize, shine: { value: 0 } },
        vertexShader: MASK_VERTEX, fragmentShader: MASK_FRAGMENT,
        side: THREE.DoubleSide, depthTest: false, depthWrite: false, blending: THREE.NoBlending,
      }));
      proxy.frustumCulled = false;
      this.maskScene.add(proxy);
      return { mesh, shine, proxy };
    });
  }

  render(renderer, camera) {
    for (const { mesh, shine, proxy } of this.surfaces) {
      proxy.matrixWorld.copy(mesh.matrixWorld);
      proxy.material.uniforms.shine.value = shine();
    }
    renderer.setRenderTarget(this.maskTarget);
    const alpha = renderer.getClearAlpha();
    renderer.setClearAlpha(0);
    renderer.clear();
    renderer.render(this.maskScene, camera);
    this.trace.render(renderer, this.target);
    renderer.setClearAlpha(alpha);
  }
}
