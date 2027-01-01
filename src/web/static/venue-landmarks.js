import * as THREE from "three";

// Dimensions are simplified so the models read well from race and orbit cameras.
export const LANDMARK_RADIUS = {
  "sakhir tower": 18,
  "observation tower": 19,
  "ferris wheel": 27,
  flyer: 78,
  sphere: 57,
  stadium: 135,
  "exhibition halls": 108,
  "marina hotel": 55,
  airfield: 92,
};

function part(group, geometry, color, x, y, z, emissive = 0) {
  const material = new THREE.MeshStandardMaterial({ color, emissive, roughness: 0.78 });
  const mesh = new THREE.Mesh(geometry, material);
  mesh.position.set(x, y, z);
  group.add(mesh);
  return mesh;
}

function box(group, w, h, d, color, x, y, z, emissive) {
  return part(group, new THREE.BoxGeometry(w, h, d), color, x, y, z, emissive);
}

function tower(group, sakhir) {
  if (sakhir) {
    part(group, new THREE.CylinderGeometry(7, 15, 29, 8), 0xd3c1aa, 0, 14.5, 0);
    for (let floor = 0; floor < 8; floor++) {
      const radius = 15.5 - floor * 0.925;
      part(group, new THREE.CylinderGeometry(radius, radius, 0.7, 8),
        0x415265, 0, 3.7 + floor * 3.35, 0, 0x333c45);
    }
    return;
  }

  part(group, new THREE.CylinderGeometry(2.8, 4.5, 35, 8), 0xd9dce0, 0, 17.5, 0);
  const deck = box(group, 15, 2, 12, 0xd7dce3, 2.3, 33, 0);
  deck.rotation.y = Math.PI / 10;
  box(group, 7, 2.4, 8.5, 0x7796a0, 2, 35, 0);
  const spine = box(group, 1.7, 37, 2, 0xb52b2b, -4.8, 18, 0);
  spine.rotation.z = -0.14;
  box(group, 9, 0.8, 2, 0xc02d2f, -0.8, 36.6, 0);
}

function wheel(group, radius, lit) {
  const hub = radius + 5;
  part(group, new THREE.TorusGeometry(radius, radius * 0.018, 8, 48),
    lit ? 0xc5dce9 : 0xe7e5d9, 0, hub, 0, lit ? 0x526e8a : 0);
  part(group, new THREE.SphereGeometry(radius * 0.065, 12, 8), 0xd4d8da, 0, hub, 0);
  for (const side of [-1, 1]) {
    const brace = box(group, radius * 0.045, hub * 1.08, radius * 0.045, 0xc8cbd0,
      side * hub * 0.16, hub * 0.49, 0);
    brace.rotation.z = side * 0.31;
  }
  const spokes = [];
  const cabins = new THREE.InstancedMesh(
    new THREE.SphereGeometry(1, 8, 6),
    new THREE.MeshStandardMaterial({ color: lit ? 0xb4e5ff : 0xcf694d, emissive: lit ? 0x346891 : 0 }),
    20,
  );
  const cabin = new THREE.Object3D();
  cabin.scale.set(radius * 0.055, radius * 0.044, radius * 0.037);
  for (let i = 0; i < cabins.count; i++) {
    const a = i * Math.PI * 2 / cabins.count;
    const x = radius * Math.cos(a);
    const y = hub + radius * Math.sin(a);
    spokes.push(0, hub, 0, x, y, 0);
    cabin.position.set(x, y, 0);
    cabin.updateMatrix();
    cabins.setMatrixAt(i, cabin.matrix);
  }
  group.add(cabins);
  const spokeGeometry = new THREE.BufferGeometry();
  spokeGeometry.setAttribute("position", new THREE.Float32BufferAttribute(spokes, 3));
  group.add(new THREE.LineSegments(spokeGeometry, new THREE.LineBasicMaterial({ color: 0xd3d9dc })));
}

function stadium(group) {
  box(group, 119, 1, 71, 0x6b9a4f, 0, 1.2, 0);
  for (const side of [-1, 1]) {
    box(group, 162, 10, 20, 0x64787b, 0, 5, side * 47);
    box(group, 18, 10, 105, 0x64787b, side * 82, 5, 0);
    box(group, 186, 2.4, 32, 0xe0e5e4, 0, 13, side * 54);
    box(group, 26, 2.4, 83, 0xe0e5e4, side * 85, 13, 0);
    box(group, 145, 1.2, 3, 0x1e9495, 0, 9, side * 38);
  }
}

function halls(group, color, exhibition) {
  const count = exhibition ? 3 : 2;
  const width = exhibition ? 53 : 49;
  for (let i = 0; i < count; i++) {
    const x = (i - (count - 1) / 2) * width * 1.08;
    box(group, width, 7.5, 74, 0x959b9d, x, 3.75, 0);
    box(group, width + 3, 2.6, 78, color, x, 8.8, 0);
    box(group, width * 0.76, 2.3, 0.7, 0x556c7b, x, 4.4, 37.1);
  }
}

export function buildLandmark(name) {
  const group = new THREE.Group();
  switch (name) {
    case "sakhir tower":
    case "observation tower":
      tower(group, name === "sakhir tower");
      break;
    case "ferris wheel":
    case "flyer":
      wheel(group, name === "flyer" ? 70 : 22, name === "flyer");
      break;
    case "sphere": {
      const orb = part(group, new THREE.SphereGeometry(46, 32, 20), 0xaa739b, 0, 28, 0, 0x4f214c);
      orb.scale.y = 0.78;
      part(group, new THREE.TorusGeometry(39, 1.4, 8, 36), 0xe8a6a3, 0, 46, 0, 0x834557).rotation.x = Math.PI / 2;
      break;
    }
    case "stadium":
      stadium(group);
      break;
    case "marina hotel": {
      box(group, 62, 13, 25, 0xb7a99a, 0, 6.5, 0);
      const canopy = part(group, new THREE.SphereGeometry(1, 24, 12), 0xb5d9e7,
        0, 10, 0, 0x375271);
      canopy.scale.set(43, 11, 21);
      break;
    }
    case "exhibition halls":
    case "airfield":
      halls(group, name === "exhibition halls" ? 0xd2ba8c : 0xb2b5b3, name === "exhibition halls");
      break;
  }
  return group;
}
