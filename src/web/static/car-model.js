import * as THREE from "three";
import { GLTFLoader } from "three/addons/loaders/GLTFLoader.js";
import { repeatingDetailMaps } from "./surface-materials.js";

const MODEL_URL = "/static/models/f1-car.glb";
const TINTED = new Set(["paint", "drs", "helmet", "band", "brake"]);

function detail(surface, repeat, normalStrength) {
  const maps = repeatingDetailMaps(surface);
  for (const texture of [maps.normalMap, maps.roughnessMap]) texture.repeat.set(repeat, repeat);
  return { ...maps, normalScale: new THREE.Vector2(normalStrength, normalStrength) };
}

function makeMaterials(vertexColors) {
  const standard = (options) => new THREE.MeshStandardMaterial({ vertexColors, ...options });
  // Lacquered paint: a clear, mirror-like coat over a slightly metallic base
  const lacquer = (options) => new THREE.MeshPhysicalMaterial({
    vertexColors, metalness: 0.35, roughness: 0.38, clearcoat: 1, clearcoatRoughness: 0.06, ...options,
  });
  return {
    paint: lacquer({}),
    ivory: lacquer({ color: 0xe8f6fa, metalness: 0.18, roughness: 0.28 }),
    drs: lacquer({}),
    helmet: lacquer({ metalness: 0.1, roughness: 0.25 }),
    // The weave repeats every few centimetres; the model's UVs are in metres
    carbon: standard({ color: 0x1b1e24, metalness: 0.35, roughness: 0.6, ...detail("carbon", 5, 0.55) }),
    dark: standard({ color: 0x08090b, roughness: 0.75 }),
    rubber: standard({ color: 0x16171a, roughness: 1, ...detail("rubber", 3, 0.5) }),
    rim: standard({ color: 0x5b626d, metalness: 0.92, roughness: 0.32 }),
    band: standard({ roughness: 0.7 }),
    brake: new THREE.MeshBasicMaterial(),
  };
}

function armPart(material) {
  // One metre long along X: the rig stretches it between the chassis and the wheel
  const arm = new THREE.BoxGeometry(1, 0.026, 0.055);
  return { anchor: "arm", tint: null, geometry: arm, material };
}

/** Plain shapes to show while the model loads, or if it cannot be loaded. */
export function placeholderCarParts() {
  const materials = makeMaterials(false);
  const body = new THREE.BoxGeometry(0.8, 0.45, 4.6).translate(0, 0.4, 0.1);
  const floor = new THREE.BoxGeometry(1.8, 0.08, 4.2).translate(0, 0.14, -0.4);
  const wheel = new THREE.CylinderGeometry(0.35, 0.35, 0.37, 20).rotateZ(Math.PI / 2);
  return [
    { anchor: "chassis", tint: "paint", geometry: body, material: materials.paint },
    { anchor: "chassis", tint: null, geometry: floor, material: materials.carbon },
    { anchor: "wheel", tint: null, geometry: wheel, material: materials.rubber },
    armPart(materials.carbon),
  ];
}

/** Loads the Blender-built car. Object names are "<anchor>__<material>" (see tools/blender). */
export async function loadCarParts(url = MODEL_URL) {
  const { scene } = await new GLTFLoader().loadAsync(url);
  const materials = makeMaterials(true);
  const parts = [];
  scene.traverse((object) => {
    if (!object.isMesh) return;
    const [anchor, name] = object.name.split("__");
    if (!materials[name]) throw new Error(`Car model part "${object.name}" has no material`);
    parts.push({ anchor, tint: TINTED.has(name) ? name : null, geometry: object.geometry, material: materials[name] });
  });
  if (!parts.length) throw new Error(`No car parts found in ${url}`);
  const plainCarbon = materials.carbon.clone();
  plainCarbon.vertexColors = false;
  return [...parts, armPart(plainCarbon)];
}
