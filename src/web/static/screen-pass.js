import * as THREE from "three";

export const SCREEN_VERTEX = `
  varying vec2 vUv;
  void main() {
    vUv = uv;
    gl_Position = vec4(position.xy, 0.0, 1.0);
  }
`;

// Turns a depth-buffer sample back into distances and world positions.
export const DEPTH_HELPERS = `
  uniform sampler2D sceneDepth;
  uniform mat4 inverseViewProjection;
  uniform vec2 clipPlanes;

  float eyeDepth(float d) {
    return clipPlanes.x * clipPlanes.y / mix(clipPlanes.y, clipPlanes.x, d);
  }

  vec3 worldPosition(vec2 uv, float depth) {
    vec4 p = inverseViewProjection * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    return p.xyz / p.w;
  }

  float pixelNoise(vec2 pixel) {
    return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
  }
`;

export function colorTarget({ type = THREE.HalfFloatType, filter = THREE.LinearFilter } = {}) {
  return new THREE.WebGLRenderTarget(1, 1, { type, minFilter: filter, magFilter: filter, depthBuffer: false });
}

/** A fragment shader drawn over a whole render target. */
export class ScreenPass {
  constructor(fragmentShader, uniforms, blending = THREE.NoBlending) {
    this.uniforms = uniforms;
    this.material = new THREE.ShaderMaterial({
      uniforms, vertexShader: SCREEN_VERTEX, fragmentShader, blending,
      transparent: blending !== THREE.NoBlending, depthTest: false, depthWrite: false, toneMapped: false,
    });
    this.scene = new THREE.Scene();
    this.camera = new THREE.OrthographicCamera();
    const screen = new THREE.Mesh(new THREE.PlaneGeometry(2, 2), this.material);
    screen.frustumCulled = false;
    this.scene.add(screen);
  }

  render(renderer, target) {
    renderer.setRenderTarget(target);
    renderer.render(this.scene, this.camera);
  }
}
