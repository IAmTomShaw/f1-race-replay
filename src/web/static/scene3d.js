import * as THREE from "three";
import { OrbitControls } from "three/addons/controls/OrbitControls.js";
import { CSS2DRenderer, CSS2DObject } from "three/addons/renderers/CSS2DRenderer.js";
import { Trackside } from "./trackside3d.js";
import { WeatherFX } from "./weather3d.js?v=3";
import { VenueScenery } from "./venue-scenery.js?v=5";
import { fitDetailToStrip, repeatingDetailMaps } from "./surface-materials.js";
import { KERB_WIDTH_M } from "./circuit-edge-layout.js";
import { ReplayCinematic } from "./replay-cinematic.js";
import { ReplayParticles } from "./replay-particles.js";
import { HdriSky } from "./hdri-sky3d.js";
import { SoftShadowRig } from "./soft-shadows3d.js";
import { F1SuspensionRig, WHEEL_CORNERS, estimateCarDynamics } from "./suspension-physics.js";

const DRY_ROAD_ROUGHNESS = 0.96; // scales the roughness map, which averages about 0.8
const ROAD_NORMAL_SCALE = 0.8;

const TYRE_RING_COLORS = {
  0: 0xff2d20, // SOFT (Red)
  1: 0xffd500, // MEDIUM (Yellow)
  2: 0xf4f4f6, // HARD (White)
  3: 0x2ecc71, // INTER (Green)
  4: 0x0a84ff, // WET (Blue)
};

function makeAsphaltTexture() {
  const canvas = document.createElement("canvas");
  canvas.width = 256;
  canvas.height = 256;
  const ctx = canvas.getContext("2d");
  ctx.fillStyle = "#1c2028";
  ctx.fillRect(0, 0, 256, 256);

  // Subtle asphalt aggregate speckle
  for (let i = 0; i < 4500; i++) {
    const x = Math.random() * 256;
    const y = Math.random() * 256;
    const v = 22 + Math.floor(Math.random() * 26);
    ctx.fillStyle = `rgb(${v},${v + 2},${v + 6})`;
    ctx.fillRect(x, y, 1.5, 1.5);
  }

  // Darker rubbered racing groove near center + crisp white track-limit lines
  const grad = ctx.createLinearGradient(0, 0, 256, 0);
  grad.addColorStop(0.0, "rgba(255,255,255,0)");
  grad.addColorStop(0.5, "rgba(8,10,14,0.34)");
  grad.addColorStop(1.0, "rgba(255,255,255,0)");
  ctx.fillStyle = grad;
  ctx.fillRect(0, 0, 256, 256);

  ctx.fillStyle = "#e8ecf2";
  ctx.fillRect(6, 0, 6, 256);
  ctx.fillRect(244, 0, 6, 256);

  const tex = new THREE.CanvasTexture(canvas);
  tex.wrapS = THREE.ClampToEdgeWrapping;
  tex.wrapT = THREE.RepeatWrapping;
  tex.repeat.set(1, 180);
  tex.colorSpace = THREE.SRGBColorSpace;
  tex.anisotropy = 8;
  return tex;
}

function makeKerbTexture() {
  const canvas = document.createElement("canvas");
  canvas.width = 64;
  canvas.height = 128;
  const ctx = canvas.getContext("2d");
  ctx.fillStyle = "#d91414";
  ctx.fillRect(0, 0, 64, 64);
  ctx.fillStyle = "#f2f4f8";
  ctx.fillRect(0, 64, 64, 64);
  const tex = new THREE.CanvasTexture(canvas);
  tex.wrapS = THREE.ClampToEdgeWrapping;
  tex.wrapT = THREE.RepeatWrapping;
  tex.repeat.set(1, 260);
  tex.colorSpace = THREE.SRGBColorSpace;
  return tex;
}

function makeCheckeredTexture() {
  const canvas = document.createElement("canvas");
  canvas.width = 128;
  canvas.height = 32;
  const ctx = canvas.getContext("2d");
  const sq = 16;
  for (let y = 0; y < 32; y += sq) {
    for (let x = 0; x < 128; x += sq) {
      ctx.fillStyle = ((x + y) / sq) % 2 === 0 ? "#ffffff" : "#111111";
      ctx.fillRect(x, y, sq, sq);
    }
  }
  const tex = new THREE.CanvasTexture(canvas);
  tex.colorSpace = THREE.SRGBColorSpace;
  return tex;
}

function buildF1CarMesh(hexColor, contactShadowMesh) {
  // Nose points along +Z, roof along +Y, width along X (~5.6m long x 2.0m wide)
  const group = new THREE.Group();
  const teamColor = new THREE.Color(hexColor || "#e10600");

  // Sprung chassis group (moves with live suspension heave, pitch & roll)
  const chassisGroup = new THREE.Group();
  group.add(chassisGroup);

  const bodyMat = new THREE.MeshStandardMaterial({
    color: teamColor,
    metalness: 0.52,
    roughness: 0.22,
  });
  const carbonMat = new THREE.MeshStandardMaterial({
    color: 0x15181f,
    metalness: 0.30,
    roughness: 0.52,
  });
  const rubberMat = new THREE.MeshStandardMaterial({
    color: 0x111215,
    roughness: 0.86,
  });
  const rimMat = new THREE.MeshStandardMaterial({
    color: 0x2b313c,
    metalness: 0.78,
    roughness: 0.26,
  });

  // Carbon floorplank
  const floor = new THREE.Mesh(new THREE.BoxGeometry(1.92, 0.08, 5.1), carbonMat);
  floor.position.set(0, 0.14, 0.05);
  floor.castShadow = true;
  floor.receiveShadow = true;
  chassisGroup.add(floor);

  // Main monocoque / engine cover
  const chassis = new THREE.Mesh(new THREE.BoxGeometry(0.76, 0.44, 3.3), bodyMat);
  chassis.position.set(0, 0.40, -0.15);
  chassis.castShadow = true;
  chassis.receiveShadow = true;
  chassisGroup.add(chassis);

  // Tapered nosecone (+Z)
  const noseGeo = new THREE.ConeGeometry(0.32, 1.75, 4);
  noseGeo.rotateY(Math.PI / 4);
  noseGeo.rotateX(Math.PI / 2);
  const nose = new THREE.Mesh(noseGeo, bodyMat);
  nose.scale.set(1.05, 0.62, 1.0);
  nose.position.set(0, 0.30, 2.18);
  nose.castShadow = true;
  nose.receiveShadow = true;
  chassisGroup.add(nose);

  // Sculpted sidepods
  for (const side of [-1, 1]) {
    const pod = new THREE.Mesh(new THREE.BoxGeometry(0.52, 0.34, 2.05), bodyMat);
    pod.position.set(side * 0.58, 0.35, -0.25);
    pod.castShadow = true;
    pod.receiveShadow = true;
    chassisGroup.add(pod);
  }

  // Airbox / T-cam fin
  const airbox = new THREE.Mesh(new THREE.BoxGeometry(0.32, 0.36, 1.15), bodyMat);
  airbox.position.set(0, 0.72, -0.55);
  airbox.castShadow = true;
  chassisGroup.add(airbox);

  const tCam = new THREE.Mesh(new THREE.BoxGeometry(0.28, 0.06, 0.10), carbonMat);
  tCam.position.set(0, 0.94, -0.25);
  chassisGroup.add(tCam);

  // Driver helmet + Halo
  const helmetMat = new THREE.MeshStandardMaterial({
    color: teamColor.clone().offsetHSL(0.08, 0.1, 0.15),
    metalness: 0.68,
    roughness: 0.14,
  });
  const helmet = new THREE.Mesh(new THREE.SphereGeometry(0.19, 12, 10), helmetMat);
  helmet.position.set(0, 0.66, 0.18);
  helmet.castShadow = true;
  chassisGroup.add(helmet);

  const halo = new THREE.Mesh(
    new THREE.TorusGeometry(0.30, 0.032, 8, 16, Math.PI),
    carbonMat
  );
  halo.rotation.x = Math.PI / 2 - 0.18;
  halo.rotation.z = -Math.PI / 2;
  halo.position.set(0, 0.74, 0.22);
  halo.castShadow = true;
  chassisGroup.add(halo);

  // Front wing + endplates
  const frontWing = new THREE.Mesh(new THREE.BoxGeometry(1.98, 0.06, 0.48), carbonMat);
  frontWing.position.set(0, 0.13, 2.72);
  frontWing.castShadow = true;
  chassisGroup.add(frontWing);
  const fwFlap = new THREE.Mesh(new THREE.BoxGeometry(1.88, 0.05, 0.24), bodyMat);
  fwFlap.position.set(0, 0.18, 2.62);
  fwFlap.castShadow = true;
  chassisGroup.add(fwFlap);
  for (const side of [-1, 1]) {
    const ep = new THREE.Mesh(new THREE.BoxGeometry(0.05, 0.26, 0.54), bodyMat);
    ep.position.set(side * 0.98, 0.22, 2.70);
    ep.castShadow = true;
    chassisGroup.add(ep);
  }

  // Rear wing assembly + animated DRS upper flap
  for (const side of [-1, 1]) {
    const rwEnd = new THREE.Mesh(new THREE.BoxGeometry(0.05, 0.62, 0.52), carbonMat);
    rwEnd.position.set(side * 0.54, 0.68, -2.42);
    rwEnd.castShadow = true;
    chassisGroup.add(rwEnd);
  }
  const rwMain = new THREE.Mesh(new THREE.BoxGeometry(1.06, 0.06, 0.34), carbonMat);
  rwMain.position.set(0, 0.72, -2.42);
  rwMain.castShadow = true;
  chassisGroup.add(rwMain);

  const drsMat = new THREE.MeshStandardMaterial({
    color: teamColor,
    emissive: new THREE.Color(0x000000),
    metalness: 0.45,
    roughness: 0.25,
  });
  const drsFlap = new THREE.Mesh(new THREE.BoxGeometry(1.04, 0.05, 0.26), drsMat);
  drsFlap.position.set(0, 0.92, -2.46);
  drsFlap.rotation.x = 0.38; // Closed angle
  drsFlap.castShadow = true;
  chassisGroup.add(drsFlap);

  // Rear ERS / Brake rain light
  const brakeLightMat = new THREE.MeshBasicMaterial({ color: 0x330505 });
  const brakeLight = new THREE.Mesh(new THREE.BoxGeometry(0.12, 0.12, 0.06), brakeLightMat);
  brakeLight.position.set(0, 0.34, -2.56);
  chassisGroup.add(brakeLight);

  // 4 Independent Pirelli Wheel Uprights + Steering Knuckles + Articulated Double Wishbones
  const tyreRingMat = new THREE.MeshBasicMaterial({ color: TYRE_RING_COLORS[1] });
  const wheelGeo = new THREE.CylinderGeometry(0.35, 0.35, 0.38, 18);
  wheelGeo.rotateZ(Math.PI / 2);
  const rimGeo = new THREE.CylinderGeometry(0.20, 0.20, 0.39, 14);
  rimGeo.rotateZ(Math.PI / 2);
  const ringGeo = new THREE.TorusGeometry(0.24, 0.028, 8, 18);
  ringGeo.rotateY(Math.PI / 2);
  const strutGeo = new THREE.BoxGeometry(1, 0.032, 0.048);

  const wheels = [];
  const wheelUprights = [];
  const steerGroups = [];
  const wishbones = [];

  for (const corner of WHEEL_CORNERS) {
    const upright = new THREE.Group();
    upright.position.set(corner.x, corner.y, corner.z);

    const steerGroup = new THREE.Group();
    upright.add(steerGroup);

    const spinGroup = new THREE.Group();
    steerGroup.add(spinGroup);

    const tyre = new THREE.Mesh(wheelGeo, rubberMat);
    tyre.castShadow = true;
    tyre.receiveShadow = true;
    spinGroup.add(tyre);

    const rim = new THREE.Mesh(rimGeo, rimMat);
    spinGroup.add(rim);

    const outerRing = new THREE.Mesh(ringGeo, tyreRingMat);
    outerRing.position.x = corner.side * 0.195;
    spinGroup.add(outerRing);

    group.add(upright);
    wheelUprights.push(upright);
    steerGroups.push(steerGroup);
    wheels.push(spinGroup);

    // Visible upper & lower carbon suspension wishbones connecting chassis to each upright
    const upperArm = new THREE.Mesh(strutGeo, carbonMat);
    const lowerArm = new THREE.Mesh(strutGeo, carbonMat);
    upperArm.castShadow = true;
    lowerArm.castShadow = true;
    group.add(upperArm, lowerArm);
    wishbones.push({
      corner,
      upperArm,
      lowerArm,
      innerX: corner.side * 0.30,
      outerX: corner.x - corner.side * 0.18,
      upperInnerY: corner.y + 0.15,
      lowerInnerY: corner.y - 0.13,
      upperOuterY: corner.y + 0.11,
      lowerOuterY: corner.y - 0.11,
      z: corner.z,
    });
  }

  // Soft AO contact shadow beneath the floorplank & wheels
  if (contactShadowMesh) {
    group.add(contactShadowMesh);
  }

  // Selection halo ring on the asphalt beneath selected car
  const selGeo = new THREE.RingGeometry(1.75, 2.15, 32);
  selGeo.rotateX(-Math.PI / 2);
  const selMat = new THREE.MeshBasicMaterial({
    color: 0x00e5ff,
    side: THREE.DoubleSide,
    transparent: true,
    opacity: 0.85,
  });
  const selRing = new THREE.Mesh(selGeo, selMat);
  selRing.position.y = 0.05;
  selRing.visible = false;
  group.add(selRing);

  group.userData = {
    chassisGroup,
    drsFlap,
    drsMat,
    brakeLightMat,
    tyreRingMat,
    wheels,
    wheelUprights,
    steerGroups,
    wishbones,
    contactShadow: contactShadowMesh || null,
    selRing,
    currentTyre: -1,
  };
  return group;
}

function buildSafetyCarMesh() {
  const group = new THREE.Group();
  const silverMat = new THREE.MeshStandardMaterial({
    color: 0xd8dee9,
    metalness: 0.72,
    roughness: 0.22,
  });
  const glassMat = new THREE.MeshStandardMaterial({
    color: 0x111822,
    metalness: 0.8,
    roughness: 0.15,
  });

  const lower = new THREE.Mesh(new THREE.BoxGeometry(1.96, 0.56, 4.7), silverMat);
  lower.position.set(0, 0.42, 0);
  lower.castShadow = true;
  group.add(lower);

  const cabin = new THREE.Mesh(new THREE.BoxGeometry(1.62, 0.46, 2.2), glassMat);
  cabin.position.set(0, 0.88, -0.2);
  group.add(cabin);

  const lightBarMat = new THREE.MeshBasicMaterial({ color: 0xffa000 });
  const lightBar = new THREE.Mesh(new THREE.BoxGeometry(1.25, 0.12, 0.24), lightBarMat);
  lightBar.position.set(0, 1.16, -0.15);
  group.add(lightBar);

  const beacon = new THREE.PointLight(0xffa000, 18, 35, 1.5);
  beacon.position.set(0, 1.6, -0.15);
  group.add(beacon);

  group.userData = { lightBarMat, beacon };
  return group;
}

export class F1Scene3D {
  constructor(container, onSelectDriver) {
    this.container = container;
    this.onSelectDriver = onSelectDriver;

    this.scene = new THREE.Scene();
    this.scene.background = new THREE.Color(0x090d16);
    this.scene.fog = new THREE.FogExp2(0x090d16, 0.00028);

    this.camera = new THREE.PerspectiveCamera(
      52,
      window.innerWidth / window.innerHeight,
      0.5,
      12000
    );
    this.camera.position.set(0, 620, 780);

    this.renderer = new THREE.WebGLRenderer({
      antialias: true,
      powerPreference: "high-performance",
    });
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
    this.renderer.setSize(window.innerWidth, window.innerHeight);
    this.renderer.toneMapping = THREE.ACESFilmicToneMapping;
    this.renderer.toneMappingExposure = 1.12;
    this.renderer.shadowMap.enabled = true;
    this.renderer.shadowMap.type = THREE.PCFShadowMap;
    this.container.appendChild(this.renderer.domElement);

    this.labelRenderer = new CSS2DRenderer();
    this.labelRenderer.setSize(window.innerWidth, window.innerHeight);
    this.labelRenderer.domElement.style.position = "absolute";
    this.labelRenderer.domElement.style.top = "0";
    this.labelRenderer.domElement.style.left = "0";
    this.labelRenderer.domElement.style.pointerEvents = "none";
    this.container.appendChild(this.labelRenderer.domElement);

    this.controls = new OrbitControls(this.camera, this.renderer.domElement);
    this.controls.enableDamping = true;
    this.controls.dampingFactor = 0.07;
    this.controls.maxPolarAngle = Math.PI * 0.492;
    this.controls.minDistance = 8;
    this.controls.maxDistance = 4200;

    this._setupLighting();

    this.trackGroup = new THREE.Group();
    this.drsGroup = new THREE.Group();
    this.cornerGroup = new THREE.Group();
    this.carsGroup = new THREE.Group();
    this.scene.add(this.trackGroup, this.drsGroup, this.cornerGroup, this.carsGroup);

    this.weatherFx = new WeatherFX(this.scene, { sunLight: this.sunLight, hemiLight: this.hemiLight });
    this.hdriSky = new HdriSky(this.scene, this.renderer);
    this.weatherFx.setUseHdriSky(true);
    this.softShadows = new SoftShadowRig(this.renderer, this.scene, this.sunLight);
    this.showHdriSky = true;
    this.showSoftShadows = true;
    this.showTerrainDeform = true;
    this.showSuspension = true;
    this._simClock = 0;
    this._sculpting = false;
    this._unitX = new THREE.Vector3(1, 0, 0);
    this._strutDir = new THREE.Vector3();

    this.cinematic = new ReplayCinematic(this.renderer);
    this.cinematic.resize();
    this.particles = new ReplayParticles(this.scene);
    this.showCinematic = true;
    this.renderer.domElement.addEventListener("webglcontextrestored", () => this.resetCinematicMotion());
    this.trackside = new Trackside(this.scene);
    this.scenery = new VenueScenery(this.scene);
    this.roadMat = null;
    this._scForward = new THREE.Vector3(0, 0, 1);
    this._scSpeedKph = 0;
    this._audioRight = new THREE.Vector3(1, 0, 0);

    // Trail ribbon behind selected driver
    this.trailPositions = new Float32Array(90 * 3);
    this.trailGeo = new THREE.BufferGeometry();
    this.trailGeo.setAttribute("position", new THREE.BufferAttribute(this.trailPositions, 3));
    this.trailLine = new THREE.Line(
      this.trailGeo,
      new THREE.LineBasicMaterial({ color: 0x00e5ff, transparent: true, opacity: 0.72 })
    );
    this.trailLine.frustumCulled = false;
    this.scene.add(this.trailLine);
    this.trailHistory = [];

    this.asphaltTex = makeAsphaltTexture();
    this.kerbTex = makeKerbTexture();
    this.asphaltDetail = repeatingDetailMaps("asphalt");
    this.kerbDetail = repeatingDetailMaps("kerb");
    this.checkerTex = makeCheckeredTexture();

    this.carEntries = []; // { code, group, labelEl, labelObj, lastPos, forward }
    this.scMesh = buildSafetyCarMesh();
    this.scMesh.visible = false;
    const scDiv = document.createElement("div");
    scDiv.className = "sc-label-3d";
    scDiv.textContent = "SAFETY CAR";
    this.scLabel = new CSS2DObject(scDiv);
    this.scLabel.position.set(0, 1.8, 0);
    this.scMesh.add(this.scLabel);
    this.scene.add(this.scMesh);

    this.elevScale = 2.0;
    this.carScale = 2.2;
    this.cameraMode = "orbit"; // orbit | chase | onboard | heli | top
    this.showTags = true;
    this.showDrsZones = true;
    this.showCorners = true;
    this.showTrail = true;
    this.selectedDriverIdx = 0;

    this.rawTrack = null;
    this.heliAngle = 0;
    this._smoothCamPos = new THREE.Vector3(0, 500, 700);
    this._smoothCamLook = new THREE.Vector3(0, 0, 0);

    // Reusable math scratch objects
    this._vA = new THREE.Vector3();
    this._vB = new THREE.Vector3();
    this._fwd = new THREE.Vector3(0, 0, 1);
    this._right = new THREE.Vector3(1, 0, 0);
    this._up = new THREE.Vector3(0, 1, 0);
    this._worldUp = new THREE.Vector3(0, 1, 0);
    this._basisMat = new THREE.Matrix4();

    // Raycasting for clicking 3D cars and Shift+Drag interactive terrain sculpting
    this._raycaster = new THREE.Raycaster();
    this._pointer = new THREE.Vector2();
    this._downXY = [0, 0];
    this.renderer.domElement.addEventListener("pointerdown", (e) => {
      this._downXY = [e.clientX, e.clientY];
      if (e.shiftKey && this.showTerrainDeform && (this.cameraMode === "orbit" || this.cameraMode === "top")) {
        this._sculpting = true;
        this.controls.enabled = false;
        this._sculptTerrainFromPointer(e);
      }
    });
    this.renderer.domElement.addEventListener("pointermove", (e) => {
      if (this._sculpting) {
        this._sculptTerrainFromPointer(e);
      }
    });
    this.renderer.domElement.addEventListener("pointerup", (e) => {
      if (this._sculpting) {
        this._sculpting = false;
        this.controls.enabled = this.cameraMode === "orbit" || this.cameraMode === "top";
        return;
      }
      const dx = e.clientX - this._downXY[0];
      const dy = e.clientY - this._downXY[1];
      if (dx * dx + dy * dy < 25) {
        this._handlePick(e);
      }
    });

    window.addEventListener("resize", () => this.onResize());
  }

  _setupLighting() {
    this.hemiLight = new THREE.HemisphereLight(0x9ec5ff, 0x18221c, 0.95);
    this.scene.add(this.hemiLight);

    this.sunLight = new THREE.DirectionalLight(0xfff4e0, 2.2);
    this.sunLight.position.set(420, 780, 360);
    this.sunLight.castShadow = true;
    this.sunLight.shadow.mapSize.set(2048, 2048);
    this.sunLight.shadow.camera.near = 50;
    this.sunLight.shadow.camera.far = 2800;
    const d = 1100;
    this.sunLight.shadow.camera.left = -d;
    this.sunLight.shadow.camera.right = d;
    this.sunLight.shadow.camera.top = d;
    this.sunLight.shadow.camera.bottom = -d;
    this.scene.add(this.sunLight);

    const fillLight = new THREE.DirectionalLight(0x5588ff, 0.55);
    fillLight.position.set(-500, 320, -450);
    this.scene.add(fillLight);
  }

  _clearGroup(group) {
    while (group.children.length > 0) {
      const child = group.children[0];
      group.remove(child);
      if (child.geometry) child.geometry.dispose();
    }
  }

  loadSessionScene(meta) {
    this.rawTrack = meta.track;
    this._rebuildCars(meta.drivers);
    this.cinematic.setCars([this.scMesh, ...this.carEntries.map((entry) => entry.group)]);
    this.resetCinematicMotion();
    this.trackside.rebuild(this.rawTrack, this.elevScale);
    this.trailHistory = [];

    // Frame the whole 3D circuit nicely in Orbit mode
    const b = meta.track.bounds;
    const spanX = Math.max(200, b.max_x - b.min_x);
    const spanZ = Math.max(200, b.max_z - b.min_z);
    const maxSpan = Math.max(spanX, spanZ);
    const cx = (b.min_x + b.max_x) / 2;
    const cz = (b.min_z + b.max_z) / 2;
    this._circuitSpan = maxSpan;
    this.softShadows.setCircuitSpan(maxSpan);
    this.scenery.rebuild(meta, this.trackside.plan, maxSpan, this.elevScale);
    this.scenery.setTerrainDeformationEnabled(this.showTerrainDeform);
    this._rebuildTrackGeometry();
    this.weatherFx.layoutForCircuit(cx, cz, maxSpan);

    const distance = maxSpan * Math.max(1, 1.85 / this.camera.aspect);
    this.controls.target.set(cx, (b.max_y * this.elevScale) * 0.3, cz);
    this.camera.position.set(cx, distance * 0.62, cz + distance * 0.72);
    this.controls.update();
  }

  _rebuildTrackGeometry() {
    if (!this.rawTrack) return;
    this._clearGroup(this.trackGroup);
    this._clearGroup(this.drsGroup);

    // Remove old CSS2D corner labels cleanly
    for (const c of [...this.cornerGroup.children]) {
      if (c.element && c.element.parentNode) {
        c.element.parentNode.removeChild(c.element);
      }
      this.cornerGroup.remove(c);
    }

    const { x, y, z, width_m, drs_zones, corners } = this.rawTrack;
    const n = x.length;
    const halfW = (width_m || 14.0) * 0.5;
    const kerbW = KERB_WIDTH_M;

    const pts = [];
    for (let i = 0; i < n; i++) {
      pts.push(new THREE.Vector3(x[i], y[i] * this.elevScale, z[i]));
    }

    // Build closed ribbon geometry for asphalt + outer/inner kerbs + embankment skirt
    const roadPositions = new Float32Array((n + 1) * 2 * 3);
    const roadUVs = new Float32Array((n + 1) * 2 * 2);
    const roadIndices = [];

    const kerbLPos = new Float32Array((n + 1) * 2 * 3);
    const kerbRPos = new Float32Array((n + 1) * 2 * 3);
    const kerbUVs = new Float32Array((n + 1) * 2 * 2);
    const skirtPos = new Float32Array((n + 1) * 2 * 3);

    const leftPts = [];
    const rightPts = [];

    for (let i = 0; i <= n; i++) {
      const idx = i % n;
      const prev = pts[(idx - 1 + n) % n];
      const curr = pts[idx];
      const next = pts[(idx + 1) % n];

      const tangent = this._vA.subVectors(next, prev);
      tangent.y = 0;
      if (tangent.lengthSq() < 1e-6) tangent.set(0, 0, 1);
      tangent.normalize();

      // Horizontal lateral vector
      const normalX = -tangent.z;
      const normalZ = tangent.x;

      const lx = curr.x + normalX * halfW;
      const lz = curr.z + normalZ * halfW;
      const rx = curr.x - normalX * halfW;
      const rz = curr.z - normalZ * halfW;
      const ry = curr.y + 0.08;

      if (i < n) {
        leftPts.push(new THREE.Vector3(lx, ry, lz));
        rightPts.push(new THREE.Vector3(rx, ry, rz));
      }

      const vBase = i * 6;
      roadPositions[vBase] = lx;
      roadPositions[vBase + 1] = ry;
      roadPositions[vBase + 2] = lz;
      roadPositions[vBase + 3] = rx;
      roadPositions[vBase + 4] = ry;
      roadPositions[vBase + 5] = rz;

      const uBase = i * 4;
      const vCoord = i / n;
      roadUVs[uBase] = 0;
      roadUVs[uBase + 1] = vCoord;
      roadUVs[uBase + 2] = 1;
      roadUVs[uBase + 3] = vCoord;

      // Left & right FIA kerbs
      kerbLPos[vBase] = lx + normalX * kerbW;
      kerbLPos[vBase + 1] = ry - 0.02;
      kerbLPos[vBase + 2] = lz + normalZ * kerbW;
      kerbLPos[vBase + 3] = lx;
      kerbLPos[vBase + 4] = ry + 0.01;
      kerbLPos[vBase + 5] = lz;

      kerbRPos[vBase] = rx;
      kerbRPos[vBase + 1] = ry + 0.01;
      kerbRPos[vBase + 2] = rz;
      kerbRPos[vBase + 3] = rx - normalX * kerbW;
      kerbRPos[vBase + 4] = ry - 0.02;
      kerbRPos[vBase + 5] = rz - normalZ * kerbW;

      kerbUVs[uBase] = 0;
      kerbUVs[uBase + 1] = vCoord;
      kerbUVs[uBase + 2] = 1;
      kerbUVs[uBase + 3] = vCoord;

      // Structural embankment under elevated sections
      skirtPos[vBase] = curr.x + normalX * (halfW + kerbW);
      skirtPos[vBase + 1] = ry - 0.08;
      skirtPos[vBase + 2] = curr.z + normalZ * (halfW + kerbW);
      skirtPos[vBase + 3] = curr.x + normalX * (halfW + kerbW + 2.5);
      skirtPos[vBase + 5] = curr.z + normalZ * (halfW + kerbW + 2.5);
      skirtPos[vBase + 4] = Math.min(ry - 0.15, this.scenery.groundLevel(skirtPos[vBase + 3], skirtPos[vBase + 5]));

      if (i < n) {
        const a = i * 2;
        const b = a + 1;
        const c = a + 2;
        const d = a + 3;
        roadIndices.push(a, c, b, b, c, d);
      }
    }

    const roadGeo = new THREE.BufferGeometry();
    roadGeo.setAttribute("position", new THREE.BufferAttribute(roadPositions, 3));
    roadGeo.setAttribute("uv", new THREE.BufferAttribute(roadUVs, 2));
    roadGeo.setIndex(roadIndices);
    roadGeo.computeVertexNormals();

    const lapLengthM = this.rawTrack.length_m || n * 4;
    fitDetailToStrip("asphalt", this.asphaltDetail, halfW * 2, lapLengthM);
    fitDetailToStrip("kerb", this.kerbDetail, kerbW, lapLengthM);

    const roadMat = new THREE.MeshStandardMaterial({
      map: this.asphaltTex,
      ...this.asphaltDetail,
      normalScale: new THREE.Vector2(ROAD_NORMAL_SCALE, ROAD_NORMAL_SCALE),
      roughness: DRY_ROAD_ROUGHNESS,
      metalness: 0.12,
      side: THREE.DoubleSide,
    });
    this.roadMat = roadMat;
    const roadMesh = new THREE.Mesh(roadGeo, roadMat);
    roadMesh.receiveShadow = true;
    this.trackGroup.add(roadMesh);

    // Kerbs
    const kerbMat = new THREE.MeshStandardMaterial({
      map: this.kerbTex,
      ...this.kerbDetail,
      roughness: 0.8,
      side: THREE.DoubleSide,
    });
    for (const kPos of [kerbLPos, kerbRPos]) {
      const kGeo = new THREE.BufferGeometry();
      kGeo.setAttribute("position", new THREE.BufferAttribute(kPos, 3));
      kGeo.setAttribute("uv", new THREE.BufferAttribute(kerbUVs, 2));
      kGeo.setIndex(roadIndices);
      kGeo.computeVertexNormals();
      const kMesh = new THREE.Mesh(kGeo, kerbMat);
      kMesh.receiveShadow = true;
      this.trackGroup.add(kMesh);
    }

    // Subtle dark architectural viaduct wall under elevated track
    const skirtGeo = new THREE.BufferGeometry();
    skirtGeo.setAttribute("position", new THREE.BufferAttribute(skirtPos, 3));
    skirtGeo.setIndex(roadIndices);
    skirtGeo.computeVertexNormals();
    const skirtMesh = new THREE.Mesh(
      skirtGeo,
      new THREE.MeshStandardMaterial({
        color: 0x141c27,
        roughness: 0.9,
        side: THREE.DoubleSide,
        transparent: true,
        opacity: 0.65,
      })
    );
    this.trackGroup.add(skirtMesh);

    // Start / Finish Checkered Strip & 3D Overhead Start Lights Gantry at index 0
    if (pts.length > 2) {
      const p0 = pts[0];
      const pNext = pts[2];
      const dir = new THREE.Vector3().subVectors(pNext, p0).normalize();
      const gantryWidth = (halfW + kerbW) * 2.3;

      const finishPlane = new THREE.Mesh(
        new THREE.PlaneGeometry(width_m, 3.4),
        new THREE.MeshBasicMaterial({ map: this.checkerTex, side: THREE.DoubleSide })
      );
      finishPlane.rotation.x = -Math.PI / 2;
      finishPlane.rotation.z = Math.atan2(dir.x, dir.z);
      finishPlane.position.set(p0.x, p0.y + 0.14, p0.z);
      this.trackGroup.add(finishPlane);

      const gantryGroup = new THREE.Group();
      gantryGroup.position.copy(p0);
      const yaw = Math.atan2(dir.x, dir.z);
      gantryGroup.rotation.y = yaw;

      const trussMat = new THREE.MeshStandardMaterial({ color: 0x28303d, metalness: 0.7, roughness: 0.35 });
      const postH = 9.5;
      for (const s of [-1, 1]) {
        const post = new THREE.Mesh(new THREE.CylinderGeometry(0.28, 0.34, postH, 10), trussMat);
        post.position.set(s * (gantryWidth * 0.5), postH * 0.5, 0);
        post.castShadow = true;
        post.receiveShadow = true;
        gantryGroup.add(post);
      }
      const beam = new THREE.Mesh(new THREE.BoxGeometry(gantryWidth + 0.8, 0.9, 0.9), trussMat);
      beam.position.set(0, postH, 0);
      beam.castShadow = true;
      beam.receiveShadow = true;
      gantryGroup.add(beam);

      // 5 Iconic Red F1 Start Light Pods
      const podMat = new THREE.MeshBasicMaterial({ color: 0xe10600 });
      for (let li = -2; li <= 2; li++) {
        const lightPod = new THREE.Mesh(new THREE.BoxGeometry(0.55, 0.95, 0.35), podMat);
        lightPod.position.set(li * 1.15, postH - 0.85, 0.45);
        gantryGroup.add(lightPod);
      }
      this.trackGroup.add(gantryGroup);
    }

    // Glowing 3D Green DRS Zone Strips along outer edge
    const drsMat = new THREE.MeshBasicMaterial({
      color: 0x2ecc71,
      transparent: true,
      opacity: 0.88,
    });
    for (const zone of drs_zones || []) {
      const sIdx = Math.max(0, zone.start_idx || 0);
      const eIdx = Math.min(n - 1, zone.end_idx || 0);
      if (eIdx - sIdx < 3) continue;
      const curvePts = [];
      for (let k = sIdx; k <= eIdx; k++) {
        const lp = leftPts[k];
        curvePts.push(new THREE.Vector3(lp.x, lp.y + 0.35, lp.z));
      }
      const curve = new THREE.CatmullRomCurve3(curvePts, false);
      const tubeGeo = new THREE.TubeGeometry(curve, Math.max(12, eIdx - sIdx), 0.48, 8, false);
      this.drsGroup.add(new THREE.Mesh(tubeGeo, drsMat));
    }
    this.drsGroup.visible = this.showDrsZones;

    // 3D Corner Number Badges
    for (const c of corners || []) {
      const el = document.createElement("div");
      el.className = "corner-label-3d";
      el.textContent = `T${c.label}`;
      const labelObj = new CSS2DObject(el);
      labelObj.position.set(c.x, c.y * this.elevScale + 4.5, c.z);
      this.cornerGroup.add(labelObj);
    }
    this.cornerGroup.visible = this.showCorners;
  }

  _rebuildCars(driversMeta) {
    // Clean up existing CSS2D elements first
    for (const entry of this.carEntries) {
      if (entry.labelEl && entry.labelEl.parentNode) {
        entry.labelEl.parentNode.removeChild(entry.labelEl);
      }
    }
    this._clearGroup(this.carsGroup);
    this.carEntries = [];

    driversMeta.forEach((drv, idx) => {
      const contactShadow = this.softShadows.createContactShadowMesh();
      const meshGroup = buildF1CarMesh(drv.color, contactShadow);
      meshGroup.scale.setScalar(this.carScale);

      const labelEl = document.createElement("div");
      labelEl.className = "car-label-3d";
      labelEl.innerHTML = `<span class="car-label-dot" style="background:${drv.color}"></span><span class="lbl-txt">${drv.code}</span>`;
      labelEl.addEventListener("click", (ev) => {
        ev.stopPropagation();
        this.selectDriver(idx);
        if (this.onSelectDriver) this.onSelectDriver(idx);
      });

      const labelObj = new CSS2DObject(labelEl);
      labelObj.position.set(0, 1.35, 0);
      meshGroup.add(labelObj);

      meshGroup.traverse((obj) => {
        obj.userData.driverIdx = idx;
      });

      const suspension = new F1SuspensionRig();
      suspension.enabled = this.showSuspension;

      this.carsGroup.add(meshGroup);
      this.carEntries.push({
        code: drv.code,
        color: drv.color,
        group: meshGroup,
        labelEl,
        labelObj,
        pos: new THREE.Vector3(),
        prevPos: new THREE.Vector3(),
        forward: new THREE.Vector3(0, 0, 1),
        prevForward: new THREE.Vector3(0, 0, 1),
        prevSpeedMs: 0,
        hasPrev: false,
        trackIdx: -1,
        suspension,
        lastPose: suspension.getPose(),
        visible: false,
      });
    });

    this.selectDriver(Math.min(this.selectedDriverIdx, Math.max(0, driversMeta.length - 1)));
  }

  _handlePick(event) {
    const rect = this.renderer.domElement.getBoundingClientRect();
    this._pointer.x = ((event.clientX - rect.left) / rect.width) * 2 - 1;
    this._pointer.y = -((event.clientY - rect.top) / rect.height) * 2 + 1;
    this._raycaster.setFromCamera(this._pointer, this.camera);
    const hits = this._raycaster.intersectObjects(this.carsGroup.children, true);
    if (hits.length > 0) {
      let obj = hits[0].object;
      while (obj && obj.userData.driverIdx === undefined) {
        obj = obj.parent;
      }
      if (obj && obj.userData.driverIdx !== undefined) {
        this.selectDriver(obj.userData.driverIdx);
        if (this.onSelectDriver) this.onSelectDriver(obj.userData.driverIdx);
      }
    }
  }

  selectDriver(idx) {
    if (idx !== this.selectedDriverIdx) this.cinematic.resetMotion();
    this.selectedDriverIdx = idx;
    this.trailHistory = [];
    this.carEntries.forEach((entry, i) => {
      const sel = i === idx;
      entry.group.userData.selRing.visible = sel;
      entry.labelEl.classList.toggle("selected", sel);
      if (sel) {
        this.trailLine.material.color.set(entry.color || "#00e5ff");
      }
    });
  }

  setElevationScale(val) {
    this.resetCinematicMotion();
    this.elevScale = val;
    this.scenery.setElevationScale(val);
    this._rebuildTrackGeometry();
    this.trackside.rebuild(this.rawTrack, val);
  }

  /** Weather sample in effect now (from the session's weather timeline), or null. */
  setWeather(sample) {
    this.weatherFx.setConditions(sample);
  }

  _sculptTerrainFromPointer(event) {
    const mesh = this.scenery.getDeformableMesh();
    if (!mesh) return;
    const rect = this.renderer.domElement.getBoundingClientRect();
    this._pointer.x = ((event.clientX - rect.left) / rect.width) * 2 - 1;
    this._pointer.y = -((event.clientY - rect.top) / rect.height) * 2 + 1;
    this._raycaster.setFromCamera(this._pointer, this.camera);
    const hits = this._raycaster.intersectObject(mesh, false);
    if (hits.length > 0) {
      const pt = hits[0].point;
      this.scenery.sculptTerrain(pt.x, pt.z, {
        radiusM: 16,
        strengthM: 0.42,
        mode: event.altKey ? "raise" : "crater",
        wetness: this.weatherFx.wetness,
      });
    }
  }

  _nearestTrackOffset(entry, wx, wz) {
    const track = this.rawTrack;
    if (!track || !track.x.length) return { dist: 0, idx: 0 };
    const xs = track.x;
    const zs = track.z;
    const n = xs.length;
    let bestIdx = entry.trackIdx >= 0 ? entry.trackIdx : 0;
    let bestDistSq = Infinity;

    if (entry.trackIdx >= 0) {
      const win = 24;
      for (let off = -win; off <= win; off++) {
        const i = (entry.trackIdx + off + n) % n;
        const dx = wx - xs[i];
        const dz = wz - zs[i];
        const d2 = dx * dx + dz * dz;
        if (d2 < bestDistSq) {
          bestDistSq = d2;
          bestIdx = i;
        }
      }
    }
    if (bestDistSq > 900) {
      bestDistSq = Infinity;
      for (let i = 0; i < n; i++) {
        const dx = wx - xs[i];
        const dz = wz - zs[i];
        const d2 = dx * dx + dz * dz;
        if (d2 < bestDistSq) {
          bestDistSq = d2;
          bestIdx = i;
        }
      }
    }
    entry.trackIdx = bestIdx;
    return { dist: Math.sqrt(bestDistSq), idx: bestIdx };
  }

  _applySuspensionPose(ud, pose) {
    ud.chassisGroup.position.y = pose.chassisHeave;
    ud.chassisGroup.rotation.x = pose.chassisPitch;
    ud.chassisGroup.rotation.z = pose.chassisRoll;

    for (let i = 0; i < 4; i++) {
      const c = WHEEL_CORNERS[i];
      ud.wheelUprights[i].position.y = c.y + pose.wheelOffsets[i];
      if (c.isFront) {
        ud.steerGroups[i].rotation.y = pose.steerAngle;
      }
      const wb = ud.wishbones[i];
      const chassisDeltaY = pose.chassisHeave - pose.chassisPitch * wb.z + pose.chassisRoll * wb.innerX;
      const wheelDeltaY = pose.wheelOffsets[i];
      this._placeWishbone(wb.upperArm, wb.innerX, wb.upperInnerY + chassisDeltaY, wb.outerX, wb.upperOuterY + wheelDeltaY, wb.z);
      this._placeWishbone(wb.lowerArm, wb.innerX, wb.lowerInnerY + chassisDeltaY, wb.outerX, wb.lowerOuterY + wheelDeltaY, wb.z);
    }
  }

  _placeWishbone(mesh, ix, iy, ox, oy, z) {
    const dx = ox - ix;
    const dy = oy - iy;
    const len = Math.hypot(dx, dy) || 0.01;
    mesh.position.set((ix + ox) * 0.5, (iy + oy) * 0.5, z);
    mesh.scale.set(len, 1, 1);
    this._strutDir.set(dx / len, dy / len, 0);
    mesh.quaternion.setFromUnitVectors(this._unitX, this._strutDir);
  }

  setShowHdriSky(show) {
    this.showHdriSky = Boolean(show);
    this.hdriSky.setEnabled(this.showHdriSky);
    this.weatherFx.setUseHdriSky(this.showHdriSky);
  }

  setShowSoftShadows(show) {
    this.showSoftShadows = Boolean(show);
    this.softShadows.setEnabled(this.showSoftShadows);
  }

  setShowTerrainDeformation(show) {
    this.showTerrainDeform = Boolean(show);
    this.scenery.setTerrainDeformationEnabled(this.showTerrainDeform);
  }

  resetTerrainDeformation() {
    this.scenery.resetTerrainDeformation();
  }

  setShowSuspension(show) {
    this.showSuspension = Boolean(show);
    for (const entry of this.carEntries) {
      entry.suspension.enabled = this.showSuspension;
      if (!this.showSuspension) {
        entry.suspension.reset();
        entry.lastPose = entry.suspension.getPose();
        this._applySuspensionPose(entry.group.userData, entry.lastPose);
      }
    }
  }

  /** Live suspension & terrain-deformation telemetry for the HUD. */
  selectedSuspensionState() {
    const sel = this.carEntries[this.selectedDriverIdx];
    const deform = this.scenery.getDeformationStats();
    if (!sel || !sel.visible) {
      return {
        enabled: this.showSuspension,
        rideHeightMm: 0,
        pitchDeg: 0,
        rollDeg: 0,
        steerDeg: 0,
        compressionMm: [0, 0, 0, 0],
        normalLoadKn: [0, 0, 0, 0],
        terrainImprints: deform.imprints,
      };
    }
    const p = sel.lastPose;
    const radToDeg = 180 / Math.PI;
    return {
      enabled: this.showSuspension,
      rideHeightMm: p.rideHeightDeltaM * 1000,
      pitchDeg: p.chassisPitch * radToDeg,
      rollDeg: p.chassisRoll * radToDeg,
      steerDeg: p.steerAngle * radToDeg,
      compressionMm: p.compression.map((c) => c * 1000),
      normalLoadKn: p.normalLoad.map((n) => n / 1000),
      terrainImprints: deform.imprints,
    };
  }

  setShowWeather(show) {
    this.weatherFx.setEnabled(show);
  }

  setShowCinematic(show) {
    this.showCinematic = show;
    this.particles.points.visible = show;
    this.resetCinematicMotion();
  }

  resetCinematicMotion() {
    this.cinematic.resetMotion();
    this.particles.reset();
  }

  setShowCrowds(show) {
    this.trackside.setVisible(show);
  }

  setCarScale(val) {
    this.resetCinematicMotion();
    this.carScale = val;
    for (const entry of this.carEntries) {
      entry.group.scale.setScalar(val);
    }
    this.scMesh.scale.setScalar(val);
  }

  setCameraMode(mode) {
    if (mode !== this.cameraMode) this.cinematic.resetMotion();
    this.cameraMode = mode;
    this.controls.enabled = mode === "orbit" || mode === "top";
    if (mode === "top") {
      const span = this._circuitSpan || 1200;
      this.controls.target.set(0, 0, 0);
      this.camera.position.set(0, span * 1.05, 0.1);
      this.controls.update();
    }
  }

  setShowTags(show) {
    this.showTags = show;
    for (const entry of this.carEntries) {
      entry.labelObj.visible = show && entry.visible;
    }
  }

  setShowDrsZones(show) {
    this.showDrsZones = show;
    this.drsGroup.visible = show;
  }

  setShowCorners(show) {
    this.showCorners = show;
    this.cornerGroup.visible = show;
  }

  setShowTrail(show) {
    this.showTrail = show;
    this.trailLine.visible = show;
  }

  updateFrame(floats, frameFloatIndex, numFrames, slotsPerFrame, floatsPerSlot, dtWall, advancing) {
    if (!floats || numFrames === 0) return;

    const f0 = Math.max(0, Math.min(numFrames - 1, Math.floor(frameFloatIndex)));
    const f1 = Math.min(numFrames - 1, f0 + 1);
    const alpha = frameFloatIndex - f0;
    const fLook = Math.min(numFrames - 1, f0 + 3);
    const fPrev = Math.max(0, f0 - 2);
    const frameStride = slotsPerFrame * floatsPerSlot;

    // Update Safety Car 3D mesh
    const h0 = f0 * frameStride;
    const h1 = f1 * frameStride;
    const scX0 = floats[h0 + 2];
    const scAlpha = floats[h0 + 5];

    if (Number.isFinite(scX0) && scAlpha > 0.02) {
      const scX1 = Number.isFinite(floats[h1 + 2]) ? floats[h1 + 2] : scX0;
      const scY = (floats[h0 + 3] + (Number.isFinite(floats[h1 + 3]) ? (floats[h1 + 3] - floats[h0 + 3]) * alpha : 0)) * this.elevScale;
      const scZ = floats[h0 + 4] + (Number.isFinite(floats[h1 + 4]) ? (floats[h1 + 4] - floats[h0 + 4]) * alpha : 0);
      const scX = scX0 + (scX1 - scX0) * alpha;

      this.scMesh.visible = true;
      this.scMesh.scale.setScalar(this.carScale);
      this.scMesh.position.set(scX, scY + 0.08, scZ);
      const scFrameDt = floats[h1] - floats[h0];
      if (scFrameDt > 0 && Number.isFinite(floats[h1 + 2])) {
        const scStep = Math.hypot(floats[h1 + 2] - scX0, floats[h1 + 4] - floats[h0 + 4]);
        this._scSpeedKph = (scStep / scFrameDt) * 3.6;
      }

      const hLook = fLook * frameStride;
      if (Number.isFinite(floats[hLook + 2])) {
        this._fwd.set(
          floats[hLook + 2] - scX0,
          (floats[hLook + 3] - floats[h0 + 3]) * this.elevScale,
          floats[hLook + 4] - floats[h0 + 4]
        );
        if (this._fwd.lengthSq() > 0.01) {
          this._fwd.normalize();
          this._right.crossVectors(this._worldUp, this._fwd).normalize();
          this._up.crossVectors(this._fwd, this._right).normalize();
          this._basisMat.makeBasis(this._right, this._up, this._fwd);
          this.scMesh.quaternion.setFromRotationMatrix(this._basisMat);
          this._scForward.copy(this._fwd);
        }
      }
      // Flash amber lightbar
      const flash = Math.sin(performance.now() * 0.018) > 0;
      this.scMesh.userData.lightBarMat.color.setHex(flash ? 0xffb300 : 0xff5500);
      this.scMesh.userData.beacon.intensity = flash ? 28 : 6;
    } else {
      this.scMesh.visible = false;
    }

    this._simClock += advancing ? dtWall : 0;
    const halfTrackW = (this.rawTrack?.width_m || 14) * 0.5;
    const kerbOuterW = halfTrackW + KERB_WIDTH_M + 0.6;
    const wetness = this.weatherFx.wetness;
    const atmosphere = this.weatherFx.current;

    // Update all 20 F1 cars
    for (let d = 0; d < this.carEntries.length; d++) {
      const entry = this.carEntries[d];
      const base0 = f0 * frameStride + (1 + d) * floatsPerSlot;
      const base1 = f1 * frameStride + (1 + d) * floatsPerSlot;

      const x0 = floats[base0];
      if (!Number.isFinite(x0)) {
        entry.visible = false;
        entry.hasPrev = false;
        entry.group.visible = false;
        entry.labelObj.visible = false;
        continue;
      }

      const x1 = Number.isFinite(floats[base1]) ? floats[base1] : x0;
      const y0 = floats[base0 + 1];
      const y1 = Number.isFinite(floats[base1 + 1]) ? floats[base1 + 1] : y0;
      const z0 = floats[base0 + 2];
      const z1 = Number.isFinite(floats[base1 + 2]) ? floats[base1 + 2] : z0;

      const wx = x0 + (x1 - x0) * alpha;
      const wy = (y0 + (y1 - y0) * alpha) * this.elevScale;
      const wz = z0 + (z1 - z0) * alpha;

      entry.visible = true;
      entry.group.visible = true;
      // Hide selected car's floating 2D tag in Onboard view so it doesn't block POV
      entry.labelObj.visible = this.showTags && !(this.cameraMode === "onboard" && d === this.selectedDriverIdx);
      entry.pos.set(wx, wy + 0.08, wz);
      entry.group.position.copy(entry.pos);

      // Compute smooth 3D heading + hill pitch from surrounding frames
      const bPrev = fPrev * frameStride + (1 + d) * floatsPerSlot;
      const bLook = fLook * frameStride + (1 + d) * floatsPerSlot;
      const px = Number.isFinite(floats[bPrev]) ? floats[bPrev] : x0;
      const py = Number.isFinite(floats[bPrev + 1]) ? floats[bPrev + 1] : y0;
      const pz = Number.isFinite(floats[bPrev + 2]) ? floats[bPrev + 2] : z0;
      const nx = Number.isFinite(floats[bLook]) ? floats[bLook] : x1;
      const ny = Number.isFinite(floats[bLook + 1]) ? floats[bLook + 1] : y1;
      const nz = Number.isFinite(floats[bLook + 2]) ? floats[bLook + 2] : z1;

      this._fwd.set(nx - px, (ny - py) * this.elevScale, nz - pz);
      if (this._fwd.lengthSq() > 0.002) {
        this._fwd.normalize();
        entry.forward.lerp(this._fwd, 0.35).normalize();
      }

      this._right.crossVectors(this._worldUp, entry.forward);
      if (this._right.lengthSq() < 1e-5) this._right.set(1, 0, 0);
      this._right.normalize();
      this._up.crossVectors(entry.forward, this._right).normalize();
      this._basisMat.makeBasis(this._right, this._up, entry.forward);
      entry.group.quaternion.setFromRotationMatrix(this._basisMat);

      // Unpack telemetry visual states (tyre color, DRS flap, brake light, wheel spin)
      const speedKph = floats[base0 + 3] || 0;
      const throttlePct = floats[base0 + 4] || 0;
      const brakePct = floats[base0 + 5] || 0;
      entry.speedKph = speedKph;
      entry.brakePct = brakePct;
      const speedMs = speedKph / 3.6;
      const packedA = Math.round(floats[base0 + 6] || 0);
      const packedB = Math.round(floats[base0 + 7] || 0);
      const pos = Math.floor((packedA % 10000) / 100);
      const tyreInt = Math.floor((packedB % 1000) / 100);
      const drsState = Math.floor((packedB % 100) / 10);

      const ud = entry.group.userData;
      if (ud.currentTyre !== tyreInt) {
        ud.currentTyre = tyreInt;
        ud.tyreRingMat.color.setHex(TYRE_RING_COLORS[tyreInt] ?? 0xcccccc);
      }

      // Open DRS flap flat & glow green when DRS active
      ud.drsFlap.rotation.x = drsState === 2 ? 0.03 : 0.38;
      ud.drsMat.emissive.setHex(drsState === 2 ? 0x1eea68 : 0x000000);

      // Flash rear rain/ERS light red under heavy braking
      ud.brakeLightMat.color.setHex(brakePct > 25 ? 0xff1a1a : 0x2a0505);

      // Spin wheels proportional to car speed
      const spinRad = speedMs * dtWall * 2.8;
      for (const w of ud.wheels) {
        w.rotation.x += spinRad;
      }

      // Reset suspension cleanly on timeline scrub / teleport
      const teleported = !entry.hasPrev || entry.pos.distanceToSquared(entry.prevPos) > 625;
      if (teleported) {
        entry.suspension.reset();
        entry.prevForward.copy(entry.forward);
        entry.prevPos.copy(entry.pos);
        entry.prevSpeedMs = speedMs;
        entry.hasPrev = true;
      }

      const dyn = advancing
        ? estimateCarDynamics({
            prevForward: entry.prevForward,
            currForward: entry.forward,
            prevSpeedMs: entry.prevSpeedMs,
            currSpeedMs: speedMs,
            dt: Math.max(dtWall, 1 / 120),
          })
        : { longAccel: 0, latAccel: 0, yawRate: 0 };

      // Sample per-wheel kerb contact & terrain deformation heightfield
      const trackInfo = this._nearestTrackOffset(entry, wx, wz);
      const roadHeights = [0, 0, 0, 0];
      const kerbHits = [0, 0, 0, 0];
      const wheelWorldXZ = [];
      const cs = this.carScale;

      for (let wi = 0; wi < 4; wi++) {
        const c = WHEEL_CORNERS[wi];
        const wwx = wx + (this._right.x * c.x + entry.forward.x * c.z) * cs;
        const wwz = wz + (this._right.z * c.x + entry.forward.z * c.z) * cs;
        wheelWorldXZ.push([wwx, wwz]);

        const wheelCenterDist = Math.hypot(
          wwx - (this.rawTrack?.x[trackInfo.idx] ?? wx),
          wwz - (this.rawTrack?.z[trackInfo.idx] ?? wz)
        );
        if (wheelCenterDist > halfTrackW - 1.1 && wheelCenterDist < kerbOuterW) {
          kerbHits[wi] = Math.min(1, (wheelCenterDist - (halfTrackW - 1.1)) / 1.4);
        }
        const deform = this.scenery.terrainDeltaAt(wwx, wwz);
        if (deform.inBounds) {
          const groundWeight = wheelCenterDist > halfTrackW - 0.8 ? 1.0 : 0.35;
          roadHeights[wi] = deform.deltaY * groundWeight;
        }
      }

      const pose = entry.suspension.step({
        dt: advancing ? dtWall : 0,
        speedMs,
        longAccel: dyn.longAccel,
        latAccel: dyn.latAccel,
        yawRate: dyn.yawRate,
        brakePct,
        throttlePct,
        drsOpen: drsState === 2,
        roadHeights,
        kerbHits,
        surfaceTime: this._simClock + d * 0.37,
      });
      entry.lastPose = pose;
      this._applySuspensionPose(ud, pose);
      this.softShadows.updateCarContactShadow(ud.contactShadow, pose.rideHeightDeltaM, atmosphere);

      // Imprint dynamic wheel ruts & displaced berms into trackside gravel/turf/shoulders
      if (advancing && this.showTerrainDeform && speedMs > 4) {
        const slip = Math.min(1, (brakePct / 100) * 0.75 + Math.abs(dyn.latAccel) / 38);
        const edgeTrigger = halfTrackW - 0.65;
        const cornerTrigger = halfTrackW * 0.48;
        for (let wi = 0; wi < 4; wi++) {
          const [wwx, wwz] = wheelWorldXZ[wi];
          const nearTrack = Math.hypot(
            wwx - (this.rawTrack?.x[trackInfo.idx] ?? wx),
            wwz - (this.rawTrack?.z[trackInfo.idx] ?? wz)
          );
          if (nearTrack > edgeTrigger || (nearTrack > cornerTrigger && slip > 0.42)) {
            this.scenery.imprintWheel(wwx, wwz, {
              radiusM: 2.8,
              depthM: 0.048,
              loadN: pose.normalLoad[wi],
              slip,
              wetness,
            });
          }
        }
      }

      entry.prevForward.copy(entry.forward);
      entry.prevPos.copy(entry.pos);
      entry.prevSpeedMs = speedMs;

      const txtNode = entry.labelEl.querySelector(".lbl-txt");
      if (txtNode) {
        txtNode.textContent = pos > 0 ? `P${pos} ${entry.code}` : entry.code;
      }
    }

    // Flush any modified terrain deformation vertices & normals to the GPU
    this.scenery.syncDeformedTerrain(wetness);

    // Update motion wake trail + active camera for selected car
    const sel = this.carEntries[this.selectedDriverIdx];
    if (sel && sel.visible) {
      if (this.showTrail) {
        const last = this.trailHistory[this.trailHistory.length - 1];
        if (!last || last.distanceToSquared(sel.pos) > 2.5) {
          this.trailHistory.push(sel.pos.clone().setY(sel.pos.y + 0.35 * this.carScale));
          if (this.trailHistory.length > 90) this.trailHistory.shift();
        }
        const nPts = this.trailHistory.length;
        for (let i = 0; i < 90; i++) {
          const src = this.trailHistory[Math.min(i, Math.max(0, nPts - 1))] || sel.pos;
          this.trailPositions[i * 3] = src.x;
          this.trailPositions[i * 3 + 1] = src.y;
          this.trailPositions[i * 3 + 2] = src.z;
        }
        this.trailGeo.attributes.position.needsUpdate = true;
        this.trailGeo.setDrawRange(0, nPts);
      }

      this._updateActiveCamera(sel, dtWall);
    } else {
      this.controls.update();
    }

    const focus = this._focusPoint();
    this.weatherFx.update(dtWall, this.camera, focus);
    this.hdriSky.update(this.weatherFx.current, dtWall, this.camera);
    if (this.showHdriSky) {
      this.sunLight.color.copy(this.hdriSky.directSunColor);
      this.scene.fog.color.copy(this.hdriSky.horizonColor);
    } else {
      this.sunLight.color.setHex(0xfff4e0);
    }
    this.softShadows.update({
      focus,
      cameraPos: this.camera.position,
      sunDir: this.hdriSky.sunDirection,
      atmosphere: this.weatherFx.current,
    });
    this.trackside.update(dtWall, this.weatherFx.wind, this.camera.position);
    this._applyTrackWetness(this.weatherFx.wetness);

    if (this.showCinematic) {
      const atmosphere = this.weatherFx.current;
      this.particles.update(advancing ? dtWall : 0, this.cinematic.frame.height, this.camera,
        this.carEntries, atmosphere);
      this.cinematic.render(this.scene, this.camera, this.sunLight, atmosphere,
        this.rawTrack.bounds.min_y * this.elevScale, dtWall);
    } else {
      this.renderer.render(this.scene, this.camera);
    }
    this.labelRenderer.render(this.scene, this.camera);
  }

  // What the camera is looking at: the followed car in the chase views, else the orbit target
  _focusPoint() {
    const sel = this.carEntries[this.selectedDriverIdx];
    return !this.controls.enabled && sel && sel.visible ? sel.pos : this.controls.target;
  }

  /** Positions the sound mix needs: camera, focus, cars, safety car, grandstands and rain. */
  audioView() {
    return {
      camera: this.camera.position,
      right: this._audioRight.setFromMatrixColumn(this.camera.matrixWorld, 0),
      focus: this._focusPoint(),
      cars: this.carEntries.map((e) => ({ pos: e.pos, forward: e.forward, visible: e.visible })),
      safetyCar: this.scMesh.visible
        ? { pos: this.scMesh.position, forward: this._scForward, speedKph: this._scSpeedKph }
        : null,
      stands: this.trackside.group.visible ? this.trackside.standCentres : [],
      rain: this.weatherFx.current.rainAmount,
    };
  }

  // Wet asphalt is darker and shinier: lower roughness picks up the sun's highlight,
  // and standing water fills the gaps between stones so the surface looks flatter.
  _applyTrackWetness(wetness) {
    if (!this.roadMat) return;
    this.roadMat.roughness = DRY_ROAD_ROUGHNESS - 0.62 * wetness;
    this.roadMat.normalScale.setScalar(ROAD_NORMAL_SCALE * (1 - 0.7 * wetness));
    this.roadMat.metalness = 0.12 + 0.18 * wetness;
    this.roadMat.color.setScalar(1 - 0.3 * wetness);
  }

  _updateActiveCamera(sel, dt) {
    const s = Math.max(1.0, this.carScale * 0.75);
    const damp = 1.0 - Math.exp(-8.5 * Math.min(dt, 0.1));

    if (this.cameraMode === "chase") {
      const desiredPos = this._vA
        .copy(sel.pos)
        .addScaledVector(sel.forward, -13.5 * s)
        .add(new THREE.Vector3(0, 4.8 * s, 0));
      const desiredLook = this._vB
        .copy(sel.pos)
        .addScaledVector(sel.forward, 11.0 * s)
        .add(new THREE.Vector3(0, 1.1 * s, 0));

      this._smoothCamPos.lerp(desiredPos, damp);
      this._smoothCamLook.lerp(desiredLook, damp);
      this.camera.position.copy(this._smoothCamPos);
      this.camera.lookAt(this._smoothCamLook);
    } else if (this.cameraMode === "onboard") {
      // Halo / T-Cam POV mounted right above cockpit, subtly coupled to live suspension heave/pitch
      const heaveLift = (sel.lastPose?.chassisHeave ?? 0) * this.carScale * 0.65;
      const pitchDip = (sel.lastPose?.chassisPitch ?? 0) * 18.0;
      const camPos = this._vA
        .copy(sel.pos)
        .add(new THREE.Vector3(0, 1.08 * this.carScale + heaveLift, 0))
        .addScaledVector(sel.forward, -0.1 * this.carScale);
      const lookPos = this._vB
        .copy(sel.pos)
        .addScaledVector(sel.forward, 38.0)
        .add(new THREE.Vector3(0, 0.72 * this.carScale - pitchDip, 0));
      this.camera.position.copy(camPos);
      this.camera.lookAt(lookPos);
    } else if (this.cameraMode === "heli") {
      this.heliAngle += dt * 0.16;
      const radius = 145;
      const desiredPos = this._vA.set(
        sel.pos.x + Math.cos(this.heliAngle) * radius,
        sel.pos.y + 82,
        sel.pos.z + Math.sin(this.heliAngle) * radius
      );
      this._smoothCamPos.lerp(desiredPos, damp * 0.5);
      this._smoothCamLook.lerp(sel.pos, damp);
      this.camera.position.copy(this._smoothCamPos);
      this.camera.lookAt(this._smoothCamLook);
    } else {
      this.controls.update();
    }
  }

  onResize() {
    const w = window.innerWidth;
    const h = window.innerHeight;
    this.camera.aspect = w / h;
    this.camera.updateProjectionMatrix();
    this.renderer.setSize(w, h);
    this.cinematic.resize();
    this.labelRenderer.setSize(w, h);
  }
}
