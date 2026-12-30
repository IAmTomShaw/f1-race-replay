import * as THREE from "three";
import { WHEEL_CORNERS } from "./suspension-physics.js";

const DRS_PIVOT = [0, 0.93, -2.36];
const DRS_CLOSED_RAD = 0.38;

function child(parent, x = 0, y = 0, z = 0) {
  const node = new THREE.Object3D();
  node.position.set(x, y, z);
  parent.add(node);
  return node;
}

function makeSelectionRing() {
  const geometry = new THREE.RingGeometry(1.75, 2.15, 32);
  geometry.rotateX(-Math.PI / 2);
  const ring = new THREE.Mesh(geometry, new THREE.MeshBasicMaterial({
    color: 0x00e5ff, side: THREE.DoubleSide, transparent: true, opacity: 0.85,
  }));
  ring.position.y = 0.05;
  ring.visible = false;
  return ring;
}

/**
 * The moving skeleton of one car: nodes only, no bodywork. CarFleet draws the bodywork of every
 * car at these nodes. Nose along +Z, roof along +Y, about 5.6 m by 2 m.
 */
export function makeCarRig(teamHex, contactShadow) {
  const group = new THREE.Group();
  const chassisGroup = child(group);
  const drsFlap = child(chassisGroup, ...DRS_PIVOT);
  drsFlap.rotation.x = DRS_CLOSED_RAD;

  const corners = WHEEL_CORNERS.map((corner) => {
    const upright = child(group, corner.x, corner.y, corner.z);
    const steer = child(upright);
    const spin = child(steer);
    const face = child(spin);
    // The wheel model shows its outer face towards +X, so turn it round on the other side
    face.rotation.y = corner.side < 0 ? Math.PI : 0;
    const wishbone = {
      upperArm: child(group),
      lowerArm: child(group),
      innerX: corner.side * 0.3,
      outerX: corner.x - corner.side * 0.18,
      upperInnerY: corner.y + 0.15,
      lowerInnerY: corner.y - 0.13,
      upperOuterY: corner.y + 0.11,
      lowerOuterY: corner.y - 0.11,
      z: corner.z,
    };
    return { upright, steer, spin, face, wishbone };
  });

  const selRing = makeSelectionRing();
  group.add(selRing);
  if (contactShadow) group.add(contactShadow);

  const paint = new THREE.Color(teamHex || "#e10600");
  group.userData = {
    chassisGroup,
    drsFlap,
    wheels: corners.map((c) => c.spin),
    wheelUprights: corners.map((c) => c.upright),
    steerGroups: corners.map((c) => c.steer),
    wishbones: corners.map((c) => c.wishbone),
    contactShadow: contactShadow || null,
    selRing,
    currentTyre: -1,
    // Where each kind of part is drawn, and the colours that differ between cars
    anchors: {
      chassis: [chassisGroup],
      drs: [drsFlap],
      wheel: corners.map((c) => c.face),
      arm: corners.flatMap((c) => [c.wishbone.upperArm, c.wishbone.lowerArm]),
    },
    colors: {
      paint,
      drs: paint.clone(),
      helmet: paint.clone().offsetHSL(0.08, 0.1, 0.15),
      band: new THREE.Color(0xcccccc),
      brake: new THREE.Color(0x2a0505),
    },
  };
  return group;
}
