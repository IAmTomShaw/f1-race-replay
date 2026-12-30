import * as THREE from "three";

const HIDDEN_FROM_SHADOWS = new Set(["band", "brake"]);

/**
 * Draws every car with one InstancedMesh per part, so the draw calls stay the same however many
 * cars are on track. A part is { anchor, tint, geometry, material }: `anchor` names the rig nodes
 * it sits on and `tint` the per-car colour, if any.
 */
export class CarFleet {
  constructor(parent) {
    this.group = new THREE.Group();
    this.group.name = "Car fleet";
    parent.add(this.group);
    this.rigs = [];
    this.parts = [];
    this.meshes = [];
    this.drawnCars = [];
  }

  /** @param {THREE.Group[]} rigs groups made by makeCarRig(), in driver order */
  setRigs(rigs) {
    this.rigs = rigs;
    this._rebuild();
  }

  setParts(parts) {
    this.parts = parts;
    this._rebuild();
  }

  _rebuild() {
    for (const { mesh } of this.meshes) {
      this.group.remove(mesh);
      mesh.dispose();
    }
    this.meshes = [];
    if (!this.rigs.length) return;
    this.meshes = this.parts.map((part) => {
      const perCar = this.rigs[0].userData.anchors[part.anchor].length;
      const mesh = new THREE.InstancedMesh(part.geometry, part.material, this.rigs.length * perCar);
      mesh.instanceMatrix.setUsage(THREE.DynamicDrawUsage);
      if (part.tint) {
        mesh.setColorAt(0, this.rigs[0].userData.colors[part.tint]);
        mesh.instanceColor.setUsage(THREE.DynamicDrawUsage);
      }
      mesh.castShadow = !HIDDEN_FROM_SHADOWS.has(part.tint);
      mesh.receiveShadow = true;
      mesh.frustumCulled = false; // the cars spread out over the whole circuit
      mesh.count = 0;
      this.group.add(mesh);
      return { mesh, part, perCar };
    });
  }

  /** Copies the rigs' current poses and colours to the GPU buffers. Call once per frame. */
  update() {
    this.drawnCars = this.rigs.flatMap((rig, index) => (rig.visible ? [index] : []));
    for (const index of this.drawnCars) this.rigs[index].updateMatrixWorld(true);
    for (const { mesh, part, perCar } of this.meshes) {
      let slot = 0;
      for (const index of this.drawnCars) {
        const { anchors, colors } = this.rigs[index].userData;
        for (const node of anchors[part.anchor]) {
          mesh.setMatrixAt(slot, node.matrixWorld);
          if (part.tint) mesh.setColorAt(slot, colors[part.tint]);
          slot++;
        }
      }
      mesh.count = this.drawnCars.length * perCar;
      mesh.instanceMatrix.needsUpdate = true;
      if (part.tint) mesh.instanceColor.needsUpdate = true;
    }
  }

  /** Index of the car under the ray, or -1. */
  pick(raycaster) {
    // Instances move every frame, so the cached bounds three.js culls rays with are stale
    for (const { mesh } of this.meshes) mesh.boundingSphere = null;
    const hit = raycaster.intersectObjects(this.meshes.map(({ mesh }) => mesh), false)[0];
    if (!hit) return -1;
    const { perCar } = this.meshes.find(({ mesh }) => mesh === hit.object);
    return this.drawnCars[Math.floor(hit.instanceId / perCar)];
  }
}
