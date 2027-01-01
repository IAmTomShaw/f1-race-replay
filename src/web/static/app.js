import {
  NullScene3D,
  WEBGL_UNAVAILABLE_MESSAGE,
  showViewportNotice,
  watchContextLoss,
} from "/static/viewport-fallback.js?v=6";
import { WeatherHud } from "/static/weather-hud.js";
import { conditionAt } from "/static/weather-model.js";
import { carTelemetryAt, firstFrameAtLap } from "/static/frame-telemetry.js?v=2";
import { scenarioForSession } from "/static/race-scenarios.js";
import { RaceAudio } from "/static/race-audio.js";
import { SoundControls } from "/static/sound-controls.js";

// "?renderer=three" shows the older Three.js scene instead of the C++ one
async function createScene3D(container, onSelectDriver) {
  if (new URLSearchParams(window.location.search).get("renderer") === "three") {
    const { F1Scene3D } = await import("/static/scene3d.js?v=10");
    return new F1Scene3D(container, onSelectDriver);
  }
  const { CppScene3D } = await import("/static/cpp-scene3d.js");
  return CppScene3D.create(container, onSelectDriver);
}

const TYRE_LETTERS = { 0: "S", 1: "M", 2: "H", 3: "I", 4: "W" };

function formatRaceClock(seconds) {
  const s = Math.max(0, Math.floor(seconds || 0));
  const hrs = Math.floor(s / 3600);
  const mins = Math.floor((s % 3600) / 60);
  const secs = s % 60;
  return `${String(hrs).padStart(2, "0")}:${String(mins).padStart(2, "0")}:${String(secs).padStart(2, "0")}`;
}

class PitWall3DApp {
  constructor() {
    this.meta = null;
    this.floats = null;
    this.frameIndex = 0.0;
    this.isPlaying = true;
    this.playbackSpeed = 1.0;
    this.selectedDriverIdx = 0;
    this.sparkHistory = [];
    this.lastWallTime = performance.now();
    this.lastUiUpdate = 0;
    this.isScrubbing = false;

    this.scene3d = new NullScene3D();
  }

  async start() {
    this.scene3d = await this._createScene(document.getElementById("viewport"));
    this._cacheDom();
    this._bindEvents();
    this._init();
  }

  // A 3D failure (no WebGL) must not take the controls, calendar and timing down with it
  async _createScene(container) {
    try {
      const scene = await createScene3D(container, (idx) => this.selectDriver(idx));
      watchContextLoss(scene.canvas ?? scene.renderer.domElement, container);
      return scene;
    } catch (err) {
      console.error("3D view unavailable:", err);
      showViewportNotice(container, WEBGL_UNAVAILABLE_MESSAGE);
      return new NullScene3D();
    }
  }

  _cacheDom() {
    this.elSubtitle = document.getElementById("session-subtitle");
    this.elYear = document.getElementById("year-select");
    this.elEvent = document.getElementById("event-select");
    this.elSession = document.getElementById("session-select");
    this.elLoadBtn = document.getElementById("load-session-btn");
    this.elDemoBtn = document.getElementById("demo-btn");
    this.elCircuit = document.getElementById("circuit-select");
    this.elFlagPill = document.getElementById("flag-pill");
    this.elLapCounter = document.getElementById("lap-counter");
    this.elRaceClock = document.getElementById("race-clock");
    this.elAuthBtn = document.getElementById("auth-btn");

    this.elLeaderboard = document.getElementById("leaderboard-list");
    this.elRcFeed = document.getElementById("rc-feed");

    // Weather
    this.weatherHud = new WeatherHud(document.getElementById("weather-card"));

    // Sound: off until the speaker is clicked (browsers only start audio after a click)
    this.raceAudio = new RaceAudio();
    this.soundControls = new SoundControls(this.raceAudio, {
      root: document.getElementById("volume-control"),
      button: document.getElementById("toggle-sound"),
      slider: document.getElementById("sound-volume"),
      readout: document.getElementById("sound-volume-value"),
      sceneLabel: document.getElementById("sound-scene"),
    });
    this.elWElev = document.getElementById("w-elev");

    // Telemetry Pod
    this.elPodBar = document.getElementById("pod-color-bar");
    this.elPodPos = document.getElementById("pod-pos");
    this.elPodCode = document.getElementById("pod-code");
    this.elPodDrs = document.getElementById("pod-drs");
    this.elPodName = document.getElementById("pod-name");
    this.elPodTyreDot = document.getElementById("pod-tyre-dot");
    this.elPodTyreLife = document.getElementById("pod-tyre-life");
    this.elPodSpeed = document.getElementById("pod-speed");
    this.elPodGear = document.getElementById("pod-gear");
    this.elBarThr = document.getElementById("bar-thr");
    this.elBarBrk = document.getElementById("bar-brk");
    this.elValThr = document.getElementById("val-thr");
    this.elValBrk = document.getElementById("val-brk");
    this.elSuspBars = [
      document.getElementById("susp-fl"),
      document.getElementById("susp-fr"),
      document.getElementById("susp-rl"),
      document.getElementById("susp-rr"),
    ];
    this.elSuspMeta = document.getElementById("susp-meta");
    this.sparkCanvas = document.getElementById("telemetry-spark");
    this.sparkCtx = this.sparkCanvas.getContext("2d");

    // Transport
    this.elBtnPlay = document.getElementById("btn-play");
    this.elSlider = document.getElementById("timeline-slider");
    this.elMarkers = document.getElementById("timeline-markers");

    // Modals
    this.elLoadingOverlay = document.getElementById("loading-overlay");
    this.elLoadingTitle = document.getElementById("loading-title");
    this.elLoadingStage = document.getElementById("loading-stage");
    this.elLoadingBar = document.getElementById("loading-bar");

    this.elAuthModal = document.getElementById("auth-modal");
    this.elAuthStatusText = document.getElementById("auth-status-text");
    this.elAuthForm = document.getElementById("auth-form");
    this.elAuthError = document.getElementById("auth-error");
  }

  _bindEvents() {
    this.elYear.addEventListener("change", () => {
      this._fetchSchedule(Number(this.elYear.value));
    });

    this.elLoadBtn.addEventListener("click", () => this._loadSelectedSession());
    this.elDemoBtn.addEventListener("click", () => this._loadReplay());
    this.elCircuit.addEventListener("change", () => {
      const circuit = this.elCircuit.value;
      this.elCircuit.value = "";
      if (circuit) this._loadReplay({ circuit });
    });

    // Camera buttons
    document.getElementById("camera-buttons").addEventListener("click", (e) => {
      const btn = e.target.closest("button[data-cam]");
      if (!btn) return;
      this._setCameraMode(btn.dataset.cam);
    });

    // Elevation & Car scale sliders
    const elevSlider = document.getElementById("elev-scale");
    const elevVal = document.getElementById("elev-val");
    elevSlider.addEventListener("input", () => {
      const v = parseFloat(elevSlider.value);
      elevVal.textContent = `${v.toFixed(1)}x`;
      this.scene3d.setElevationScale(v);
    });

    const carSlider = document.getElementById("car-scale");
    const carVal = document.getElementById("car-scale-val");
    carSlider.addEventListener("input", () => {
      const v = parseFloat(carSlider.value);
      carVal.textContent = `${v.toFixed(1)}x`;
      this.scene3d.setCarScale(v);
    });

    // Toggle chips
    this._bindToggle("toggle-tags", (on) => this.scene3d.setShowTags(on));
    this._bindToggle("toggle-drs", (on) => this.scene3d.setShowDrsZones(on));
    this._bindToggle("toggle-corners", (on) => this.scene3d.setShowCorners(on));
    this._bindToggle("toggle-trail", (on) => this.scene3d.setShowTrail(on));
    this._bindToggle("toggle-crowds", (on) => this.scene3d.setShowCrowds(on));
    this._bindToggle("toggle-weather", (on) => this.scene3d.setShowWeather(on));
    this._bindToggle("toggle-cinematic", (on) => this.scene3d.setShowCinematic(on));
    this._bindToggle("toggle-bloom", (on) => this.scene3d.setLightingEffect("bloom", on));
    this._bindToggle("toggle-ssr", (on) => this.scene3d.setLightingEffect("reflections", on));
    this._bindToggle("toggle-gi", (on) => this.scene3d.setLightingEffect("globalIllumination", on));
    this._bindToggle("toggle-clouds", (on) => this.scene3d.setLightingEffect("clouds", on));
    this._bindToggle("toggle-hdri", (on) => this.scene3d.setShowHdriSky(on));
    this._bindToggle("toggle-shadows", (on) => this.scene3d.setShowSoftShadows(on));
    this._bindToggle("toggle-terrain", (on) => this.scene3d.setShowTerrainDeformation(on));
    this._bindToggle("toggle-suspension", (on) => this.scene3d.setShowSuspension(on));
    const resetTerrainBtn = document.getElementById("reset-terrain-btn");
    if (resetTerrainBtn) {
      resetTerrainBtn.addEventListener("click", () => this.scene3d.resetTerrainDeformation());
    }

    // Transport buttons
    this.elBtnPlay.addEventListener("click", () => this.togglePlay());
    document.getElementById("btn-restart").addEventListener("click", () => {
      this.frameIndex = 0;
      this.sparkHistory = [];
      this.scene3d.resetCinematicMotion();
    });
    document.getElementById("btn-back").addEventListener("click", () => this.skipSeconds(-5));
    document.getElementById("btn-fwd").addEventListener("click", () => this.skipSeconds(5));

    document.getElementById("speed-buttons").addEventListener("click", (e) => {
      const btn = e.target.closest("button[data-spd]");
      if (!btn) return;
      this.setPlaybackSpeed(parseFloat(btn.dataset.spd));
    });

    this.elSlider.addEventListener("pointerdown", () => {
      this.isScrubbing = true;
    });
    window.addEventListener("pointerup", () => {
      this.isScrubbing = false;
    });
    this.elSlider.addEventListener("input", () => {
      if (!this.meta) return;
      const maxF = Math.max(0, this.meta.buffer_format.num_frames - 1);
      this.frameIndex = (parseFloat(this.elSlider.value) / 1000) * maxF;
      this.sparkHistory = [];
      this.scene3d.resetCinematicMotion();
      this._refreshHud(true);
    });

    // Auth modal
    this.elAuthBtn.addEventListener("click", () => {
      this.elAuthError.textContent = "";
      this.elAuthModal.classList.remove("hidden");
    });
    document.getElementById("auth-close-btn").addEventListener("click", () => {
      this.elAuthModal.classList.add("hidden");
    });
    this.elAuthForm.addEventListener("submit", (e) => this._submitAuth(e));

    // Keyboard shortcuts matching desktop app ergonomics
    window.addEventListener("keydown", (e) => {
      if (e.target.tagName === "INPUT" || e.target.tagName === "SELECT") return;
      if (e.code === "Space") {
        e.preventDefault();
        this.togglePlay();
      } else if (e.code === "ArrowRight") {
        this.skipSeconds(5);
      } else if (e.code === "ArrowLeft") {
        this.skipSeconds(-5);
      } else if (e.key === "r" || e.key === "R") {
        this.frameIndex = 0;
        this.sparkHistory = [];
      } else if (e.key === "d" || e.key === "D") {
        document.getElementById("toggle-drs").click();
      } else if (e.key === "l" || e.key === "L") {
        document.getElementById("toggle-tags").click();
      } else if (e.key === "m" || e.key === "M") {
        this.soundControls.toggle();
      } else if (e.key === "c" || e.key === "C") {
        const modes = ["orbit", "chase", "onboard", "heli", "top", "detail"];
        const next = modes[(modes.indexOf(this.scene3d.cameraMode) + 1) % modes.length];
        this._setCameraMode(next);
      }
    });
  }

  _bindToggle(id, cb) {
    const el = document.getElementById(id);
    el.addEventListener("click", () => {
      const active = el.classList.toggle("active");
      el.setAttribute("aria-pressed", String(active));
      cb(active);
    });
  }

  _setCameraMode(mode) {
    this.scene3d.setCameraMode(mode);
    document.querySelectorAll("#camera-buttons button").forEach((b) => {
      b.classList.toggle("active", b.dataset.cam === mode);
    });
  }

  togglePlay() {
    this.isPlaying = !this.isPlaying;
    this.elBtnPlay.textContent = this.isPlaying ? "⏸" : "▶";
  }

  skipSeconds(sec) {
    if (!this.meta) return;
    const fps = this.meta.buffer_format.fps || 12.5;
    const maxF = Math.max(0, this.meta.buffer_format.num_frames - 1);
    this.frameIndex = Math.max(0, Math.min(maxF, this.frameIndex + sec * fps));
    this.sparkHistory = [];
    this.scene3d.resetCinematicMotion();
  }

  setPlaybackSpeed(spd) {
    this.playbackSpeed = spd;
    document.querySelectorAll("#speed-buttons button").forEach((b) => {
      b.classList.toggle("active", parseFloat(b.dataset.spd) === spd);
    });
  }

  selectDriver(idx) {
    this.selectedDriverIdx = idx;
    this.sparkHistory = [];
    this.scene3d.selectDriver(idx);
    this._refreshHud(true);
  }

  async _init() {
    requestAnimationFrame((t) => this._tick(t));

    const circuit = this.scene3d.buildCircuitReplay && new URLSearchParams(location.search).get("circuit");
    const demoPromise = this._loadReplay({ initial: true, circuit });

    const statusPromise = (async () => {
      try {
        const res = await fetch("/api/status");
        const status = await res.json();
        this._updateAuthUi(status.auth);
        if (this.scene3d.buildCircuitReplay && status.circuits?.length) {
          for (const id of status.circuits) {
            const label = id.replaceAll("_", " ").replace(/\b\w/g, (c) => c.toUpperCase());
            this.elCircuit.add(new Option(label, id));
          }
          this.elCircuit.hidden = false;
        }

        // Default to the season the server reports, not a hard-coded year
        const currentSeason = status.current_season ?? new Date().getFullYear();
        const years = status.years?.length ? status.years : [currentSeason];
        const preferredYear = years.includes(currentSeason) ? currentSeason : years[0];
        this.elYear.innerHTML = years
          .map((y) => `<option value="${y}" ${y === preferredYear ? "selected" : ""}>${y}</option>`)
          .join("");

        await this._fetchSchedule(preferredYear);
      } catch (err) {
        console.error("Status init error:", err);
      }
    })();

    await Promise.all([demoPromise, statusPromise]);
  }

  _updateAuthUi(auth) {
    if (!auth) return;
    this.elAuthStatusText.textContent = auth.description || "";
    if (auth.signed_in || !auth.needs_sign_in) {
      this.elAuthBtn.textContent = "🔑 F1TV Ready";
      this.elAuthBtn.classList.remove("warn");
    } else {
      this.elAuthBtn.textContent = "🔑 F1TV Sign-in";
      this.elAuthBtn.classList.add("warn");
    }
  }

  async _submitAuth(e) {
    e.preventDefault();
    const username = document.getElementById("auth-email").value.trim();
    const password = document.getElementById("auth-pass").value;
    const btn = document.getElementById("auth-submit-btn");
    btn.disabled = true;
    this.elAuthError.textContent = "Signing in to F1TV...";
    try {
      const res = await fetch("/api/auth/login", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ username, password }),
      });
      const data = await res.json();
      document.getElementById("auth-pass").value = "";
      if (!res.ok) {
        this.elAuthError.textContent = data.error || "Sign-in failed";
      } else {
        this._updateAuthUi({ signed_in: true, needs_sign_in: false, description: data.description });
        this.elAuthModal.classList.add("hidden");
      }
    } catch (err) {
      this.elAuthError.textContent = String(err);
    } finally {
      btn.disabled = false;
    }
  }

  async _fetchSchedule(year) {
    this.elEvent.innerHTML = `<option value="">Loading ${year} calendar...</option>`;
    try {
      const res = await fetch(`/api/schedule?year=${year}`);
      const data = await res.json();
      if (Number(this.elYear.value) !== year) return;
      const events = data.events || [];
      if (!events.length) {
        this.elEvent.innerHTML = `<option value="">No events found</option>`;
        return;
      }
      const now = Date.now();
      this.elEvent.innerHTML = events.map((ev) => this._eventOptionHtml(ev, now)).join("");
    } catch (err) {
      if (Number(this.elYear.value) === year) {
        this.elEvent.innerHTML = `<option value="">Schedule unavailable</option>`;
      }
    }
  }

  // A round whose race hasn't started has no timing data yet, so it is shown but can't be picked
  _eventOptionHtml(ev, now) {
    const raceStart = Date.parse(ev.session_dates?.Race ?? ev.date);
    const isUpcoming = raceStart > now;
    const label = `R${ev.round_number} — ${ev.event_name} (${ev.country})${isUpcoming ? " · upcoming" : ""}`;
    return `<option value="${ev.round_number}" data-type="${ev.type || ""}"${isUpcoming ? " disabled" : ""}>${label}</option>`;
  }

  _loadSelectedSession() {
    const year = parseInt(this.elYear.value, 10);
    const round = parseInt(this.elEvent.value, 10);
    const sessionType = this.elSession.value || "R";
    if (!year || !round) return;
    return this._loadReplay({ year, round, sessionType });
  }

  async _loadReplay({ year, round, sessionType = "R", initial = false, circuit } = {}) {
    const scenario = scenarioForSession(year, round, sessionType);
    this.elLoadBtn.disabled = true;
    this.elDemoBtn.disabled = true;
    this.elCircuit.disabled = true;

    try {
      if (circuit) {
        const response = await fetch(`/api/circuits/${encodeURIComponent(circuit)}`);
        if (!response.ok) throw new Error("Circuit unavailable");
        const { meta, floats } = this.scene3d.buildCircuitReplay(await response.json());
        this._activateSession(meta, floats, null);
        return;
      }
      let resource = "/api/demo";
      if (round) {
        const name = scenario?.name ?? `${year} Round ${round} (${sessionType === "S" ? "Sprint" : "Race"})`;
        this.elLoadingOverlay.classList.remove("hidden");
        this.elLoadingTitle.textContent = `Loading ${name}...`;
        this.elLoadingStage.textContent = "Starting FastF1 telemetry pipeline...";
        this.elLoadingBar.style.width = "8%";
        const sessionKey = await this._waitForSession(year, round, sessionType);
        resource = `/api/sessions/${sessionKey}`;
        this.elLoadingStage.textContent = "Downloading 3D track & Float32 telemetry...";
        this.elLoadingBar.style.width = "95%";
      }

      const [metaRes, binRes] = await Promise.all([
        fetch(`${resource}/meta.json`),
        fetch(`${resource}/frames.bin`),
      ]);
      if (!metaRes.ok || !binRes.ok) throw new Error("Replay data could not be downloaded");
      const meta = await metaRes.json();
      const buf = await binRes.arrayBuffer();
      this._activateSession(meta, new Float32Array(buf), scenario);
    } catch (err) {
      const message = `Could not load ${scenario?.name ?? "replay"}: ${err.message || err}`;
      if (initial) this.elSubtitle.textContent = message;
      else alert(message);
    } finally {
      this.elLoadingOverlay.classList.add("hidden");
      this.elLoadBtn.disabled = false;
      this.elDemoBtn.disabled = false;
      this.elCircuit.disabled = false;
    }
  }

  async _waitForSession(year, round, sessionType) {
    const startRes = await fetch("/api/sessions/load", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ year, round, session_type: sessionType }),
    });
    let job = await startRes.json();
    if (!startRes.ok) throw new Error(job.error || "Failed to start session load");

    while (job.status === "loading") {
      await new Promise((resolve) => setTimeout(resolve, 700));
      const pollRes = await fetch(`/api/jobs/${job.job_id}`);
      job = await pollRes.json();
      if (!pollRes.ok) throw new Error(job.error || "Failed to check session progress");
      this.elLoadingStage.textContent = job.stage || "Processing...";
      this.elLoadingBar.style.width = `${Math.max(8, job.progress || 10)}%`;
    }

    if (job.status === "error") throw new Error(job.error || "Session failed to load");
    return job.session_key;
  }

  _activateSession(meta, floats, scenario) {
    // A rejected circuit must leave the old scene paired with its own frames.
    this.scene3d.loadSessionScene(meta);
    this.meta = meta;
    this.floats = floats;
    this.frameIndex = scenario ? firstFrameAtLap(floats, meta.buffer_format, scenario.lap) : 0;
    this.isPlaying = true;
    this.elBtnPlay.textContent = "⏸";
    this.sparkHistory = [];

    const info = meta.session_info;
    const subtitle = info.venue_id ? `${info.circuit_name} • Simulation` : meta.is_demo
      ? "Interactive 3D Showcase"
      : `${info.year} ${scenario?.name ?? info.event_name} • ${info.session_label} (${info.date})`;
    this.elSubtitle.textContent = subtitle;
    this.elSubtitle.title = subtitle;

    const elevDelta = meta.track?.bounds?.elevation_delta_m ?? 0;
    this.elWElev.textContent = `${elevDelta.toFixed(1)}m`;

    this._buildLeaderboardSkeleton(meta.drivers);
    this._buildTimelineMarkers(meta);

    if (scenario) this._setCameraMode("orbit");
    const detailCode = meta.is_demo && !scenario ? new URLSearchParams(location.search).get("car")?.toUpperCase() : null;
    const code = scenario?.driver ?? detailCode;
    const driverIndex = code ? meta.drivers.findIndex((driver) => driver.code === code) : 0;
    if (detailCode && driverIndex >= 0) this._setCameraMode("detail");
    this.selectDriver(Math.max(0, driverIndex));
  }

  _buildLeaderboardSkeleton(drivers) {
    this.elLeaderboard.innerHTML = "";
    this.lbRows = drivers.map((drv, idx) => {
      const row = document.createElement("div");
      row.className = "lb-row";
      row.innerHTML = `
        <span class="lb-pos">-</span>
        <span class="lb-bar" style="background:${drv.color}"></span>
        <span class="lb-code">${drv.code}</span>
        <span class="lb-badges">
          <span class="tyre-pill tyre-1">M</span>
          <span class="mini-tag tag-extra" style="display:none"></span>
        </span>
        <span class="lb-speed">0</span>
      `;
      row.addEventListener("click", () => this.selectDriver(idx));
      this.elLeaderboard.appendChild(row);
      return {
        idx,
        drv,
        row,
        posEl: row.querySelector(".lb-pos"),
        tyreEl: row.querySelector(".tyre-pill"),
        extraEl: row.querySelector(".tag-extra"),
        speedEl: row.querySelector(".lb-speed"),
      };
    });
  }

  _buildTimelineMarkers(meta) {
    this.elMarkers.innerHTML = "";
    const total = Math.max(1, meta.buffer_format.num_frames);
    const colorMap = {
      safety_car: "#ff9800",
      vsc: "#ffb74d",
      yellow_flag: "#ffd600",
      red_flag: "#e10600",
      dnf: "#90a4ae",
    };
    for (const ev of meta.events || []) {
      const leftPct = Math.max(0, Math.min(99.5, (ev.frame / total) * 100));
      const widthPct = ev.end_frame
        ? Math.max(0.4, ((ev.end_frame - ev.frame) / total) * 100)
        : 0.4;
      const div = document.createElement("div");
      div.className = "tl-marker";
      div.style.left = `${leftPct}%`;
      div.style.width = `${widthPct}%`;
      div.style.background = colorMap[ev.type] || "#ffffff";
      this.elMarkers.appendChild(div);
    }
  }

  _tick(now) {
    const dt = Math.min(0.1, (now - this.lastWallTime) / 1000);
    this.lastWallTime = now;

    if (this.meta && this.floats) {
      const fmt = this.meta.buffer_format;
      const advancing = this.isPlaying && !this.isScrubbing;
      if (advancing) {
        this.frameIndex += dt * fmt.fps * this.playbackSpeed;
        if (this.frameIndex >= fmt.num_frames - 1) {
          this.frameIndex = 0; // Loop smoothly at race finish
          this.sparkHistory = [];
          this.scene3d.resetCinematicMotion();
        }
      }

      this.scene3d.updateFrame(
        this.floats,
        this.frameIndex,
        fmt.num_frames,
        fmt.slots_per_frame,
        fmt.floats_per_slot,
        dt,
        advancing
      );
      this.raceAudio.update(() => this._audioSnapshot(), {
        isPlaying: advancing,
        speed: this.playbackSpeed,
      });

      if (now - this.lastUiUpdate > 85) {
        this.lastUiUpdate = now;
        this._refreshHud(false);
        this.soundControls.refreshLabel();
      }
    }

    requestAnimationFrame((t) => this._tick(t));
  }

  // Everything the sound mix needs for this frame: telemetry from the replay buffer and,
  // when the 3D view is running, positions from the scene
  _audioSnapshot() {
    const fmt = this.meta.buffer_format;
    const telemetry = carTelemetryAt(this.floats, this.frameIndex, fmt.slots_per_frame, fmt.floats_per_slot);
    const view = this.scene3d.audioView();
    return {
      mode: this.scene3d.cameraMode,
      selected: this.selectedDriverIdx,
      camera: view?.camera ?? null,
      right: view?.right ?? null,
      focus: view?.focus ?? null,
      cars: telemetry.map((t) => {
        const car = view?.cars[t.id];
        return {
          ...t,
          present: t.present && (!view || Boolean(car?.visible)),
          pos: car?.pos ?? null,
          forward: car?.forward ?? null,
        };
      }),
      safetyCar: view?.safetyCar ?? null,
      stands: view?.stands ?? [],
      rain: view?.rain ?? 0,
    };
  }

  _refreshHud(force) {
    if (!this.meta || !this.floats) return;
    const fmt = this.meta.buffer_format;
    const f0 = Math.max(0, Math.min(fmt.num_frames - 1, Math.floor(this.frameIndex)));
    const stride = fmt.slots_per_frame * fmt.floats_per_slot;
    const hBase = f0 * stride;

    const raceT = this.floats[hBase];
    const leaderLap = Math.max(1, Math.round(this.floats[hBase + 1] || 1));
    const statusCode = Math.round(this.floats[hBase + 7] || 1);

    this.elLapCounter.textContent = `LAP ${leaderLap} / ${this.meta.session_info.total_laps}`;
    this.elRaceClock.textContent = formatRaceClock(raceT);

    if (!this.isScrubbing) {
      this.elSlider.value = String(Math.round((f0 / Math.max(1, fmt.num_frames - 1)) * 1000));
    }

    // Track Flag Pill
    this.elFlagPill.className = "flag-pill";
    if (statusCode === 4) {
      this.elFlagPill.textContent = "SAFETY CAR";
      this.elFlagPill.classList.add("flag-sc");
    } else if (statusCode === 6 || statusCode === 7) {
      this.elFlagPill.textContent = "VIRTUAL SC";
      this.elFlagPill.classList.add("flag-sc");
    } else if (statusCode === 2) {
      this.elFlagPill.textContent = "YELLOW FLAG";
      this.elFlagPill.classList.add("flag-yellow");
    } else if (statusCode === 5) {
      this.elFlagPill.textContent = "RED FLAG";
      this.elFlagPill.classList.add("flag-red");
    } else {
      this.elFlagPill.textContent = "GREEN FLAG";
      this.elFlagPill.classList.add("flag-green");
    }

    // Leaderboard order & live badges
    const standings = [];
    for (let d = 0; d < this.lbRows.length; d++) {
      const base = hBase + (1 + d) * fmt.floats_per_slot;
      const present = Number.isFinite(this.floats[base]);
      const speed = this.floats[base + 3] || 0;
      const throttle = this.floats[base + 4] || 0;
      const brake = this.floats[base + 5] || 0;
      const packedA = Math.round(this.floats[base + 6] || 0);
      const packedB = Math.round(this.floats[base + 7] || 0);

      const pos = present ? Math.floor((packedA % 10000) / 100) || 99 : 99;
      const gear = packedA % 100;
      const tyreLife = Math.floor(packedB / 1000);
      const tyreInt = Math.floor((packedB % 1000) / 100);
      const drsState = Math.floor((packedB % 100) / 10);
      const inPit = packedB % 10 === 1;

      standings.push({
        d,
        present,
        pos,
        speed,
        throttle,
        brake,
        gear,
        tyreLife,
        tyreInt,
        drsState,
        inPit,
      });
    }

    standings.sort((a, b) => a.pos - b.pos || a.d - b.d);

    standings.forEach((st, rankIdx) => {
      const item = this.lbRows[st.d];
      item.row.style.order = String(rankIdx);
      item.row.classList.toggle("selected", st.d === this.selectedDriverIdx);
      item.row.classList.toggle("out", !st.present);

      item.posEl.textContent = st.present && st.pos < 99 ? String(st.pos) : "OUT";
      item.tyreEl.className = `tyre-pill tyre-${st.tyreInt}`;
      item.tyreEl.textContent = TYRE_LETTERS[st.tyreInt] || "?";

      if (!st.present) {
        item.extraEl.style.display = "inline-block";
        item.extraEl.className = "mini-tag tag-out";
        item.extraEl.textContent = "OUT";
        item.speedEl.textContent = "--";
      } else if (st.inPit) {
        item.extraEl.style.display = "inline-block";
        item.extraEl.className = "mini-tag tag-pit";
        item.extraEl.textContent = "PIT";
        item.speedEl.textContent = `${Math.round(st.speed)}`;
      } else if (st.drsState === 2) {
        item.extraEl.style.display = "inline-block";
        item.extraEl.className = "mini-tag tag-drs";
        item.extraEl.textContent = "DRS";
        item.speedEl.textContent = `${Math.round(st.speed)}`;
      } else {
        item.extraEl.style.display = "none";
        item.speedEl.textContent = `${Math.round(st.speed)}`;
      }

      // Selected Driver Telemetry Pod
      if (st.d === this.selectedDriverIdx) {
        const drv = this.meta.drivers[st.d];
        this.elPodBar.style.background = drv.color;
        this.elPodPos.textContent = st.present && st.pos < 99 ? `P${st.pos}` : "OUT";
        this.elPodCode.textContent = drv.code;
        this.elPodName.textContent = `${drv.name}${drv.team ? " • " + drv.team : ""}`;
        this.elPodTyreDot.className = `tyre-pill tyre-${st.tyreInt}`;
        this.elPodTyreDot.textContent = TYRE_LETTERS[st.tyreInt] || "?";
        this.elPodTyreLife.textContent = `${st.tyreLife}L`;

        this.elPodSpeed.textContent = String(Math.round(st.speed));
        this.elPodGear.textContent = st.gear > 0 ? String(st.gear) : "N";
        this.elBarThr.style.width = `${Math.round(st.throttle)}%`;
        this.elBarBrk.style.width = `${Math.round(st.brake)}%`;
        this.elValThr.textContent = `${Math.round(st.throttle)}%`;
        this.elValBrk.textContent = `${Math.round(st.brake)}%`;

        this.elPodDrs.className = "drs-badge";
        if (st.drsState === 2) {
          this.elPodDrs.classList.add("open");
          this.elPodDrs.textContent = "DRS OPEN";
        } else if (st.drsState === 1) {
          this.elPodDrs.classList.add("avail");
          this.elPodDrs.textContent = "DRS AVAIL";
        } else {
          this.elPodDrs.textContent = "DRS";
        }

        if (this.isPlaying || force) {
          this.sparkHistory.push({ speed: st.speed, thr: st.throttle, brk: st.brake });
          if (this.sparkHistory.length > 90) this.sparkHistory.shift();
          this._drawSparkline();
        }

        const susp = this.scene3d.selectedSuspensionState?.();
        if (susp && this.elSuspMeta) {
          for (let ci = 0; ci < 4; ci++) {
            const bar = this.elSuspBars[ci];
            if (!bar) continue;
            const compMm = susp.compressionMm[ci] || 0;
            const pct = Math.max(4, Math.min(100, 50 + (compMm / 85) * 50));
            bar.style.width = `${Math.round(pct)}%`;
          }
          const rh = Math.round(susp.rideHeightMm);
          const pitch = susp.pitchDeg.toFixed(1);
          const roll = susp.rollDeg.toFixed(1);
          this.elSuspMeta.textContent = susp.enabled
            ? `RH ${rh >= 0 ? "+" : ""}${rh}mm · P ${pitch}° · R ${roll}° · Ruts ${susp.terrainImprints}`
            : `Suspension off · Ruts ${susp.terrainImprints}`;
        }
      }
    });

    // Weather: HUD card and the 3D scene follow the sample in effect at this race time
    const weather = conditionAt(this.meta.weather_timeline, raceT);
    this.weatherHud.update(weather);
    this.scene3d.setWeather(weather);

    // Race Control Feed (latest 5 messages up to current race time)
    const msgs = this.meta.race_control_messages || [];
    const pastMsgs = [];
    for (let i = msgs.length - 1; i >= 0 && pastMsgs.length < 4; i--) {
      if (msgs[i].time <= raceT) pastMsgs.push(msgs[i]);
    }
    if (pastMsgs.length === 0) {
      this.elRcFeed.innerHTML = `<div class="rc-empty">Session underway — monitoring Race Control</div>`;
    } else {
      this.elRcFeed.innerHTML = pastMsgs
        .map(
          (m) =>
            `<div class="rc-item"><span class="rc-t">${formatRaceClock(m.time)}</span>${m.message}</div>`
        )
        .join("");
    }
  }

  _drawSparkline() {
    const ctx = this.sparkCtx;
    const w = this.sparkCanvas.width;
    const h = this.sparkCanvas.height;
    ctx.clearRect(0, 0, w, h);

    const n = this.sparkHistory.length;
    if (n < 2) return;

    const plotLine = (getter, maxVal, color, lineWidth) => {
      ctx.beginPath();
      ctx.strokeStyle = color;
      ctx.lineWidth = lineWidth;
      for (let i = 0; i < n; i++) {
        const x = (i / 89) * w;
        const y = h - 4 - (Math.min(maxVal, Math.max(0, getter(this.sparkHistory[i]))) / maxVal) * (h - 8);
        if (i === 0) ctx.moveTo(x, y);
        else ctx.lineTo(x, y);
      }
      ctx.stroke();
    };

    plotLine((s) => s.thr, 100, "rgba(46, 204, 113, 0.75)", 1.3);
    plotLine((s) => s.brk, 100, "rgba(225, 6, 0, 0.80)", 1.3);
    plotLine((s) => s.speed, 360, "#ffffff", 1.8);
  }
}

async function bootPitWall3D() {
  if (window.f1App) return;
  try {
    window.f1App = new PitWall3DApp();
    await window.f1App.start();
  } catch (err) {
    console.error("Failed to initialize F1 3D Pit Wall:", err);
    const sub = document.getElementById("session-subtitle");
    if (sub) sub.textContent = `Startup error: ${err.message || err}`;
  }
}

if (document.readyState === "loading") {
  window.addEventListener("DOMContentLoaded", bootPitWall3D, { once: true });
} else {
  bootPitWall3D();
}
