// Soft shadow rig for Three.js r187: texel-snapped focus-tracking PCF soft shadows,
// weather-adaptive penumbra softening, and soft radial AO contact shadows under each F1 car.

import * as THREE from "three";
import { computeContactShadowParams, computeShadowRigConfig } from "./soft-shadows-model.js";

const SHADOW_MAP_SIZE = 2048;

function makeContactShadowTexture() {
  const w = 128;
  const h = 256;
  const canvas = document.createElement("canvas");
  canvas.width = w;
  canvas.height = h;
  const ctx = canvas.getContext("2d");

  ctx.clearRect(0, 0, w, h);

  // Main chassis/floorplank soft occlusion blob
  const drawEllipse = (cx, cy, rx, ry, alpha) => {
    ctx.save();
    ctx.translate(cx, cy);
    ctx.scale(rx, ry);
    const grad = ctx.createRadialGradient(0, 0, 0.08, 0, 0, 1);
    grad.addColorStop(0.0, `rgba(4, 6, 10, ${alpha})`);
    grad.addColorStop(0.55, `rgba(4, 6, 10, ${alpha * 0.62})`);
    grad.addColorStop(1.0, "rgba(4, 6, 10, 0)");
    ctx.fillStyle = grad;
    ctx.beginPath();
    ctx.arc(0, 0, 1, 0, Math.PI * 2);
    ctx.fill();
    ctx.restore();
  };

  // Floorplank core + nose + rear wing shadow footprint
  drawEllipse(w * 0.5, h * 0.50, w * 0.36, h * 0.36, 0.78);
  drawEllipse(w * 0.5, h * 0.17, w * 0.38, h * 0.11, 0.42); // Front wing AO
  drawEllipse(w * 0.5, h * 0.84, w * 0.28, h * 0.11, 0.48); // Rear diffuser / wing AO

  // 4 Tyre contact patches (deepest dark cores)
  drawEllipse(w * 0.22, h * 0.27, w * 0.13, h * 0.085, 0.68);
  drawEllipse(w * 0.78, h * 0.27, w * 0.13, h * 0.085, 0.68);
  drawEllipse(w * 0.21, h * 0.73, w * 0.14, h * 0.095, 0.72);
  drawEllipse(w * 0.79, h * 0.73, w * 0.14, h * 0.095, 0.72);

  const tex = new THREE.CanvasTexture(canvas);
  tex.colorSpace = THREE.SRGBColorSpace;
  return tex;
}

export class SoftShadowRig {
  /**
   * @param {THREE.WebGLRenderer} renderer
   * @param {THREE.Scene} scene
   * @param {THREE.DirectionalLight} sunLight
   */
  constructor(renderer, scene, sunLight) {
    this.renderer = renderer;
    this.scene = scene;
    this.sunLight = sunLight;
    this.enabled = true;
    this.circuitSpan = 1200;

    // Three.js r187 removed PCFSoftShadowMap; PCFShadowMap uses shadow.radius for soft penumbrae.
    this.renderer.shadowMap.enabled = true;
    this.renderer.shadowMap.type = THREE.PCFShadowMap;

    this.sunLight.castShadow = true;
    this.sunLight.shadow.mapSize.set(SHADOW_MAP_SIZE, SHADOW_MAP_SIZE);
    this.sunLight.shadow.radius = 4.0;
    this.sunLight.shadow.bias = -0.0003;
    this.sunLight.shadow.normalBias = 0.06;
    if ("intensity" in this.sunLight.shadow) {
      this.sunLight.shadow.intensity = 0.88;
    }

    if (!this.sunLight.target.parent) {
      this.scene.add(this.sunLight.target);
    }

    this._contactTexture = makeContactShadowTexture();
    this._contactGeo = new THREE.PlaneGeometry(2.75, 6.4);
    this._contactGeo.rotateX(-Math.PI / 2);
  }

  setCircuitSpan(span) {
    this.circuitSpan = Math.max(200, span || 1200);
  }

  setEnabled(enabled) {
    this.enabled = Boolean(enabled);
  }

  /** Creates a soft radial ambient-occlusion contact shadow decal to attach beneath a car. */
  createContactShadowMesh() {
    const mat = new THREE.MeshBasicMaterial({
      map: this._contactTexture,
      transparent: true,
      opacity: 0.65,
      depthWrite: false,
      polygonOffset: true,
      polygonOffsetFactor: -1,
      polygonOffsetUnits: -2,
    });
    const mesh = new THREE.Mesh(this._contactGeo, mat);
    mesh.position.set(0, 0.025, 0.04);
    mesh.renderOrder = 1;
    return mesh;
  }

  /**
   * Updates directional shadow frustum, texel-snapped target, and weather-softened penumbra.
   *
   * @param {{
   *   focus: THREE.Vector3,
   *   cameraPos: THREE.Vector3,
   *   sunDir: THREE.Vector3,
   *   atmosphere: object,
   * }} state
   */
  update({ focus, cameraPos, sunDir, atmosphere }) {
    const cfg = computeShadowRigConfig({
      focus: [focus.x, focus.y, focus.z],
      cameraPos: [cameraPos.x, cameraPos.y, cameraPos.z],
      sunDir: [sunDir.x, sunDir.y, sunDir.z],
      circuitSpan: this.circuitSpan,
      mapSize: SHADOW_MAP_SIZE,
      cloudCover: atmosphere?.cloudCover ?? 0,
      rainAmount: atmosphere?.rainAmount ?? 0,
      daylight: atmosphere?.daylight ?? 1,
      softEnabled: this.enabled,
    });

    this.sunLight.position.set(cfg.lightPos[0], cfg.lightPos[1], cfg.lightPos[2]);
    this.sunLight.target.position.set(cfg.targetPos[0], cfg.targetPos[1], cfg.targetPos[2]);
    this.sunLight.target.updateMatrixWorld();

    const cam = this.sunLight.shadow.camera;
    const extentChanged = Math.abs(cam.right - cfg.halfExtent) > 0.25 || Math.abs(cam.far - cfg.far) > 2;
    if (extentChanged) {
      cam.left = -cfg.halfExtent;
      cam.right = cfg.halfExtent;
      cam.top = cfg.halfExtent;
      cam.bottom = -cfg.halfExtent;
      cam.near = cfg.near;
      cam.far = cfg.far;
      cam.updateProjectionMatrix();
    }

    this.sunLight.shadow.radius = cfg.radius;
    this.sunLight.shadow.bias = cfg.bias;
    this.sunLight.shadow.normalBias = cfg.normalBias;
    if ("intensity" in this.sunLight.shadow) {
      this.sunLight.shadow.intensity = cfg.intensity;
    }

    return cfg;
  }

  /** Updates a car's contact shadow mesh from live suspension ride height and weather. */
  updateCarContactShadow(contactMesh, rideHeightDeltaM, atmosphere) {
    if (!contactMesh) return;
    const p = computeContactShadowParams({
      rideHeightDeltaM,
      cloudCover: atmosphere?.cloudCover ?? 0,
      daylight: atmosphere?.daylight ?? 1,
      softEnabled: this.enabled,
    });
    contactMesh.visible = p.visible;
    if (!p.visible) return;
    contactMesh.material.opacity = p.opacity;
    contactMesh.scale.set(p.scaleX, 1, p.scaleZ);
  }

  dispose() {
    this._contactTexture.dispose();
    this._contactGeo.dispose();
  }
}
