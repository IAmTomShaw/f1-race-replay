// The 3D replay written in C++ (see cpp/), compiled to WebAssembly. This class gives it the same
// members as F1Scene3D, so app.js can drive either one. Labels are HTML, placed where C++ says.

import createReplayModule from "./cpp/f1-replay.js";
import { WEBGL_UNAVAILABLE_MESSAGE, showViewportNotice } from "/static/viewport-fallback.js?v=6";

const MODEL_URL = "/static/models/f1-car.glb";
const MAX_PIXEL_RATIO = 2;
// Both lists follow the enums in cpp/scene
const CAMERA_MODES = ["orbit", "chase", "onboard", "heli", "top", "detail"];
const FEATURES = [
  "tags", "drsZones", "corners", "trail", "crowds", "weather", "cinematic", "hdriSky", "softShadows",
  "terrainDeformation", "suspension", "bloom", "reflections", "globalIllumination", "clouds",
];
const FLOATS_PER_LABEL = 4;
// Frames before and after the current one that C++ looks at
const FRAMES_BEHIND = 2;
const FRAMES_AHEAD = 3;

let nextCanvasId = 0;
const modulePromise = createReplayModule();

const toVector = ([x, y, z]) => ({ x, y, z });

function makeLabel(parent, className) {
  const element = document.createElement("div");
  element.className = className;
  Object.assign(element.style, { position: "absolute", left: "0", top: "0", display: "none" });
  parent.appendChild(element);
  return element;
}

export class CppScene3D {
  /** Loads the WebAssembly first. Rejects when it, or WebGL 2, is not available. */
  static async create(container, onSelectDriver) {
    return new CppScene3D(await modulePromise, container, onSelectDriver);
  }

  constructor(module, container, onSelectDriver) {
    this.module = module;
    this.container = container;
    this.onSelectDriver = onSelectDriver;
    this.cameraMode = "orbit";
    // Everything needed to build the scene again after the graphics context was lost
    this.settings = { features: {}, elevationScale: 2, carScale: 2.2, selected: 0, weather: null, meta: null, model: null };
    this.isLost = false;
    this.labels = { cars: [], corners: [], safetyCar: null };
    this.frames = { pointer: 0, length: 0 };

    this.canvas = document.createElement("canvas");
    this.canvas.style.display = "block";
    this.canvas.style.touchAction = "none";
    this.view = this._open();
    container.appendChild(this.canvas);
    this.labelLayer = makeLabel(container, "");
    Object.assign(this.labelLayer.style, { display: "", inset: "0", overflow: "hidden", pointerEvents: "none" });

    this._listen();
    this._resize();
    this._loadCarModel();
  }

  // ---- The members that app.js uses ----

  setCameraMode(mode) {
    this.cameraMode = mode;
    this.module._f1_set_camera_mode(this.view, Math.max(0, CAMERA_MODES.indexOf(mode)));
  }

  setElevationScale(value) {
    this.settings.elevationScale = value;
    this.module._f1_set_elevation_scale(this.view, value);
  }

  setCarScale(value) {
    this.settings.carScale = value;
    this.module._f1_set_car_scale(this.view, value);
  }

  setShowTags(on) { this._setFeature("tags", on); }
  setShowDrsZones(on) { this._setFeature("drsZones", on); }
  setShowCorners(on) { this._setFeature("corners", on); }
  setShowTrail(on) { this._setFeature("trail", on); }
  setShowCrowds(on) { this._setFeature("crowds", on); }
  setShowWeather(on) { this._setFeature("weather", on); }
  setShowCinematic(on) { this._setFeature("cinematic", on); }
  setShowHdriSky(on) { this._setFeature("hdriSky", on); }
  setShowSoftShadows(on) { this._setFeature("softShadows", on); }
  setShowTerrainDeformation(on) { this._setFeature("terrainDeformation", on); }
  setShowSuspension(on) { this._setFeature("suspension", on); }

  /** @param {"bloom"|"reflections"|"globalIllumination"|"clouds"} effect */
  setLightingEffect(effect, on) { this._setFeature(effect, on); }

  resetTerrainDeformation() { this.module._f1_reset_terrain(this.view); }
  resetCinematicMotion() { this.module._f1_reset_motion(this.view); }
  selectedSuspensionState() { return this._read("_f1_suspension"); }

  /** Weather sample in effect now, or null. */
  setWeather(sample) {
    const text = sample ? JSON.stringify(sample) : "";
    if (text === this.settings.weather) return;
    this.settings.weather = text;
    this._withText(text, (pointer) => this._check(this.module._f1_set_weather(this.view, pointer)));
  }

  selectDriver(index) {
    this.settings.selected = index;
    this.module._f1_select_driver(this.view, index);
    this.labels.cars.forEach(({ element }, i) => element.classList.toggle("selected", i === index));
  }

  buildCircuitReplay(data) {
    const { num_frames, slots_per_frame, floats_per_slot } = data.meta.buffer_format;
    const count = num_frames * slots_per_frame * floats_per_slot;
    const frames = this.module._malloc(count * 4);
    if (!frames) throw new Error("Cannot allocate circuit replay");
    try {
      const result = this._withText(JSON.stringify(data), (pointer) =>
        this.module._f1_circuit_replay(this.view, pointer, frames, count));
      if (!result) throw this._error();
      return {
        meta: JSON.parse(this.module.UTF8ToString(result)),
        floats: this.module.HEAPF32.slice(frames / 4, frames / 4 + count),
      };
    } finally {
      this.module._free(frames);
    }
  }

  loadSessionScene(meta) {
    const text = JSON.stringify(meta);
    this._withText(text, (pointer) => this._check(this.module._f1_load(this.view, pointer)));
    this.settings.meta = text;
    this._rebuildLabels(meta);
    this.selectDriver(Math.min(this.settings.selected, Math.max(0, meta.drivers.length - 1)));
  }

  updateFrame(floats, frameIndex, numFrames, slotsPerFrame, floatsPerSlot, dt, advancing) {
    if (this.isLost || !floats || numFrames === 0) return;
    const stride = slotsPerFrame * floatsPerSlot;
    const now = Math.max(0, Math.min(numFrames - 1, Math.floor(frameIndex)));
    const first = Math.max(0, now - FRAMES_BEHIND);
    const rows = floats.subarray(first * stride, Math.min(numFrames, now + FRAMES_AHEAD + 1) * stride);
    this._reserveFrames(rows.length);
    this.module.HEAPF32.set(rows, this.frames.pointer / 4);
    this._check(this.module._f1_update(this.view, this.frames.pointer, rows.length, first, frameIndex, dt, advancing));
    this._placeLabels(floats, now * stride, floatsPerSlot);
  }

  /** Positions that the sound mix needs: camera, focus, cars, safety car, grandstands and rain. */
  audioView() {
    const view = this._read("_f1_audio_view");
    const place = (body) => ({ ...body, pos: toVector(body.pos), forward: toVector(body.forward) });
    return {
      camera: toVector(view.camera),
      right: toVector(view.right),
      focus: toVector(view.focus),
      cars: view.cars.map(place),
      safetyCar: view.safetyCar && place(view.safetyCar),
      stands: view.stands.map(toVector),
      rain: view.rain,
    };
  }

  /** A snapshot of the scene's state, for checks. */
  debugState() {
    const state = this._read("_f1_debug");
    return { ...state, features: Object.fromEntries(FEATURES.map((name, i) => [name, state.features[i]])) };
  }

  /** Aims the free cameras, for checks. */
  lookFrom(position, target) { this.module._f1_look_from(this.view, ...position, ...target); }

  // ---- Talking to C++ ----

  _open() {
    // Emscripten finds canvases by name
    const name = `!replay-canvas-${nextCanvasId++}`;
    this.module.specialHTMLTargets[name] = this.canvas;
    const view = this._withText(name, (pointer) => this.module._f1_create(pointer));
    if (!view) throw this._error();
    return view;
  }

  _error() { return new Error(this.module.UTF8ToString(this.module._f1_error())); }

  _check(isOk) {
    if (!isOk) throw this._error();
  }

  _withText(text, use) {
    const pointer = this.module.stringToNewUTF8(text);
    try {
      return use(pointer);
    } finally {
      this.module._free(pointer);
    }
  }

  _read(name) { return JSON.parse(this.module.UTF8ToString(this.module[name](this.view))); }

  _setFeature(name, on) {
    this.settings.features[name] = Boolean(on);
    this.module._f1_set_feature(this.view, FEATURES.indexOf(name), Boolean(on));
  }

  _reserveFrames(length) {
    if (length <= this.frames.length) return;
    this.module._free(this.frames.pointer);
    this.frames = { pointer: this.module._malloc(length * 4), length };
  }

  async _loadCarModel() {
    try {
      const response = await fetch(MODEL_URL);
      if (!response.ok) throw new Error(`HTTP ${response.status}`);
      this.settings.model = new Uint8Array(await response.arrayBuffer());
      this._useCarModel();
    } catch (err) {
      console.error("Car model unavailable, keeping the simple cars:", err);
    }
  }

  _useCarModel() {
    const { model } = this.settings;
    if (!model || this.isLost) return;
    const pointer = this.module._malloc(model.length);
    this.module.HEAPU8.set(model, pointer);
    try {
      this._check(this.module._f1_set_car_model(this.view, pointer, model.length));
    } finally {
      this.module._free(pointer);
    }
  }

  // ---- Page events ----

  _listen() {
    const { canvas } = this;
    canvas.addEventListener("pointerdown", (e) => {
      canvas.setPointerCapture(e.pointerId);
      this._sendPointer("_f1_pointer_down", e);
    });
    canvas.addEventListener("pointermove", (e) => this._sendPointer("_f1_pointer_move", e));
    canvas.addEventListener("pointerup", (e) => {
      const index = this._sendPointer("_f1_pointer_up", e);
      if (index >= 0) this._choose(index);
    });
    // Far from where it was pressed, so it is never taken for a click
    canvas.addEventListener("pointercancel", (e) => this._sendPointer("_f1_pointer_up", e, 1e6));
    canvas.addEventListener("wheel", (e) => {
      e.preventDefault();
      const linesToPixels = e.deltaMode === WheelEvent.DOM_DELTA_LINE ? 16 : 1;
      this.module._f1_wheel(this.view, e.deltaY * linesToPixels);
    }, { passive: false });
    canvas.addEventListener("contextmenu", (e) => e.preventDefault());
    canvas.addEventListener("webglcontextlost", (e) => {
      e.preventDefault();
      this.isLost = true;
    });
    canvas.addEventListener("webglcontextrestored", () => {
      try {
        this._restore();
      } catch (err) {
        console.error("3D view could not be restored:", err);
        // A frame later, because app.js clears the notice about the lost context first
        requestAnimationFrame(() => showViewportNotice(this.container, WEBGL_UNAVAILABLE_MESSAGE));
      }
    });
    window.addEventListener("resize", () => this._resize());
  }

  _sendPointer(name, e, offset = 0) {
    const { left, top } = this.canvas.getBoundingClientRect();
    const flags = (e.pointerType === "touch" ? 1 : 0) | (e.shiftKey ? 2 : 0) | (e.altKey ? 4 : 0) | (e.ctrlKey || e.metaKey ? 8 : 0);
    return this.module[name](this.view, e.pointerId, e.clientX - left + offset, e.clientY - top, e.button, flags);
  }

  _choose(index) {
    this.selectDriver(index);
    this.onSelectDriver?.(index);
  }

  _resize() {
    const width = window.innerWidth;
    const height = window.innerHeight;
    const ratio = Math.min(window.devicePixelRatio, MAX_PIXEL_RATIO);
    this.canvas.width = Math.floor(width * ratio);
    this.canvas.height = Math.floor(height * ratio);
    this.canvas.style.width = `${width}px`;
    this.canvas.style.height = `${height}px`;
    if (!this.isLost) this.module._f1_resize(this.view, width, height, ratio);
  }

  _restore() {
    const { features, elevationScale, carScale, weather, meta, selected } = this.settings;
    this._check(this.module._f1_restart(this.view));
    this.isLost = false;
    this._resize();
    this.setElevationScale(elevationScale);
    this.setCarScale(carScale);
    this._useCarModel();
    if (meta) this.loadSessionScene(JSON.parse(meta));
    this.selectDriver(selected);
    for (const [name, on] of Object.entries(features)) this._setFeature(name, on);
    this.settings.weather = null;
    this.setWeather(weather ? JSON.parse(weather) : null);
    this.setCameraMode(this.cameraMode);
  }

  // ---- Labels ----

  _rebuildLabels(meta) {
    this.labelLayer.replaceChildren();
    const cars = meta.drivers.map(({ code, color }, index) => {
      const element = makeLabel(this.labelLayer, "car-label-3d");
      const dot = document.createElement("span");
      dot.className = "car-label-dot";
      dot.style.background = color;
      const text = document.createElement("span");
      text.className = "lbl-txt";
      text.textContent = code;
      element.append(dot, text);
      element.addEventListener("click", (e) => {
        e.stopPropagation();
        this._choose(index);
      });
      return { element, text, code };
    });
    const corners = (meta.track.corners ?? []).map(({ label }) => {
      const element = makeLabel(this.labelLayer, "corner-label-3d");
      element.textContent = `T${label}`;
      return { element };
    });
    const safetyCar = { element: makeLabel(this.labelLayer, "sc-label-3d") };
    safetyCar.element.textContent = "SAFETY CAR";
    this.labels = { cars, corners, safetyCar };
  }

  _placeLabels(floats, rowStart, floatsPerSlot) {
    const { cars, corners, safetyCar } = this.labels;
    const all = safetyCar ? [...cars, ...corners, safetyCar] : [];
    const start = this.module._f1_labels(this.view) / 4;
    const heap = this.module.HEAPF32;
    all.forEach(({ element }, i) => {
      const at = start + i * FLOATS_PER_LABEL;
      const isShown = heap[at + 3] > 0;
      element.style.display = isShown ? "" : "none";
      if (!isShown) return;
      element.style.transform = `translate(-50%, -50%) translate(${heap[at]}px, ${heap[at + 1]}px)`;
      // Nearer labels go on top
      element.style.zIndex = String(Math.max(0, 100000 - Math.round(heap[at + 2] * 10)));
    });
    cars.forEach(({ text, code }, i) => {
      const packed = Math.round(floats[rowStart + (1 + i) * floatsPerSlot + 6] || 0);
      const place = Math.floor((packed % 10000) / 100);
      const label = place > 0 ? `P${place} ${code}` : code;
      if (text.textContent !== label) text.textContent = label;
    });
  }
}
