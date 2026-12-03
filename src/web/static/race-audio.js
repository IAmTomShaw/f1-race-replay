// Plays the replay's sound with the Web Audio API, all synthesised (no recordings):
// engines are tuned oscillators shaped by a soft clipper and a throttle-driven filter,
// and wind, rain, crowd and helicopter rotor are filtered noise. race-audio-model.js
// decides the mix for the current camera view; this module only voices it.

import {
  DEFAULT_VOLUME_PERCENT,
  assignVoices,
  engineBusLevel,
  mixSoundscape,
  volumeGain,
} from "./race-audio-model.js";

const F1_VOICES = 6;
const UPDATE_INTERVAL_S = 1 / 30;
const PITCH_TAU_S = 0.03;
const LEVEL_TAU_S = 0.06;
const AMBIENCE_TAU_S = 0.3;
const SWITCH_GAP_S = 0.04; // a voice moving to another car dips out for this long
const ENGINE_VOICE_LEVEL = 0.24;
const COCKPIT_LOW_BOOST_DB = 7;
const FADE_S = 0.25;
const AMBIENCE_LEVELS = { wind: 0.35, rain: 0.22, crowd: 0.3, rotor: 0.28 };
// Output limiter: holds peaks under full scale however far the volume bar is pushed
const LIMITER = { threshold: -9, knee: 3, ratio: 20, attack: 0.002, release: 0.2 };

// Harmonics of the firing note: [multiple, oscillator type, level, detune cents]
const F1_PARTIALS = [
  [1, "sawtooth", 0.5, 0],
  [0.5, "square", 0.22, 0],
  [2, "sawtooth", 0.18, 7],
];
const SAFETY_CAR_PARTIALS = [
  [1, "sawtooth", 0.4, 0],
  [0.5, "square", 0.55, 0],
  [2, "sawtooth", 0.08, -5],
];
const TURBO_WHINE_MULTIPLE = 4.2;
const TURBO_WHINE_LEVEL = 0.05;

function softClipCurve(drive) {
  const curve = new Float32Array(1024);
  for (let i = 0; i < curve.length; i++) {
    const x = (i / (curve.length - 1)) * 2 - 1;
    curve[i] = Math.tanh(drive * x) / Math.tanh(drive);
  }
  return curve;
}

function noiseBuffer(ctx, seconds) {
  const buffer = ctx.createBuffer(1, Math.round(ctx.sampleRate * seconds), ctx.sampleRate);
  const data = buffer.getChannelData(0);
  for (let i = 0; i < data.length; i++) data[i] = Math.random() * 2 - 1;
  return buffer;
}

const glide = (param, value, now, tau) => {
  param.cancelScheduledValues(now);
  param.setTargetAtTime(value, now, tau);
};

/** One engine: a few tuned oscillators through a clipper, a filter and a panner. */
class EngineVoice {
  constructor(ctx, destination, partials, withTurbo) {
    this.level = ctx.createGain();
    this.level.gain.value = 0;
    this.filter = ctx.createBiquadFilter();
    this.filter.type = "lowpass";
    this.filter.Q.value = 1.1;
    this.panner = ctx.createStereoPanner();
    const shaper = ctx.createWaveShaper();
    shaper.curve = softClipCurve(2.2);
    shaper.oversample = "2x";
    shaper.connect(this.filter).connect(this.level).connect(this.panner).connect(destination);

    this.partials = partials.map(([multiple, type, gain, detune]) => this._oscillator(ctx, shaper, type, gain, detune, multiple));
    this.turbo = withTurbo ? this._oscillator(ctx, this.panner, "sine", 0, 0, TURBO_WHINE_MULTIPLE) : null;
  }

  _oscillator(ctx, destination, type, gain, detune, multiple) {
    const osc = ctx.createOscillator();
    osc.type = type;
    osc.detune.value = detune;
    const amp = ctx.createGain();
    amp.gain.value = gain;
    osc.connect(amp).connect(destination);
    osc.start();
    return { osc, amp, multiple };
  }

  /** @param {{frequency, gain, pan, cutoff, throttle}|null} p @param {boolean} switched */
  apply(p, now, switched) {
    if (!p) {
      glide(this.level.gain, 0, now, LEVEL_TAU_S);
      if (this.turbo) glide(this.turbo.amp.gain, 0, now, LEVEL_TAU_S);
      return;
    }
    const level = p.gain * ENGINE_VOICE_LEVEL;
    const all = this.turbo ? [...this.partials, this.turbo] : this.partials;
    if (switched) {
      // Dip out, retune while silent, then come back in on the new car
      glide(this.level.gain, 0, now, 0.01);
      for (const part of all) part.osc.frequency.setValueAtTime(p.frequency * part.multiple, now + SWITCH_GAP_S);
      this.level.gain.setTargetAtTime(level, now + SWITCH_GAP_S, LEVEL_TAU_S);
    } else {
      for (const part of all) glide(part.osc.frequency, p.frequency * part.multiple, now, PITCH_TAU_S);
      glide(this.level.gain, level, now, LEVEL_TAU_S);
    }
    glide(this.filter.frequency, p.cutoff, now, LEVEL_TAU_S);
    glide(this.panner.pan, p.pan, now, LEVEL_TAU_S);
    if (this.turbo) glide(this.turbo.amp.gain, TURBO_WHINE_LEVEL * p.throttle * p.gain, now, LEVEL_TAU_S);
  }
}

export class RaceAudio {
  constructor() {
    this.ctx = null;
    this.enabled = false;
    this.gain = volumeGain(DEFAULT_VOLUME_PERCENT);
    this.label = null;
    this.voiceIds = new Array(F1_VOICES).fill(null);
    this.lastUpdate = -Infinity;
  }

  /** Turns sound on or off. Must first be called from a click (browser autoplay rules). */
  async setEnabled(enabled) {
    if (enabled && !this.ctx) this._build();
    this.enabled = enabled;
    if (!this.ctx) return;
    const now = this.ctx.currentTime;
    if (enabled) {
      await this.ctx.resume();
      glide(this.master.gain, this.gain, this.ctx.currentTime, 0.08);
    } else {
      glide(this.master.gain, 0, now, FADE_S / 4);
      this.label = null;
      setTimeout(() => {
        if (!this.enabled) this.ctx.suspend();
      }, FADE_S * 1000);
    }
  }

  /** @param {number} percent volume bar position, 0-100 */
  setVolume(percent) {
    this.gain = volumeGain(percent);
    if (this.ctx && this.enabled) glide(this.master.gain, this.gain, this.ctx.currentTime, 0.05);
  }

  /** Pauses audio processing while the tab is hidden, since the replay stops too. */
  setPageHidden(hidden) {
    if (!this.ctx || !this.enabled) return;
    if (hidden) this.ctx.suspend();
    else this.ctx.resume();
  }

  /**
   * @param {() => object} buildSnapshot returns the mixSoundscape() snapshot; called only
   *   when an update is due
   * @param {{isPlaying: boolean, speed: number}} playback
   */
  update(buildSnapshot, playback) {
    if (!this.enabled || !this.ctx) return;
    const now = this.ctx.currentTime;
    if (now - this.lastUpdate < UPDATE_INTERVAL_S) return;
    this.lastUpdate = now;

    const mix = mixSoundscape(buildSnapshot());
    this.label = mix.label;
    const engineLevel = engineBusLevel(playback.isPlaying, playback.speed);
    glide(this.engineBus.gain, engineLevel, now, 0.15);
    glide(this.busFilter.frequency, mix.busCutoff, now, 0.2);
    glide(this.cockpitShelf.gain, mix.cockpit ? COCKPIT_LOW_BOOST_DB : 0, now, 0.2);

    const f1 = mix.engines.filter((e) => e.kind === "f1");
    const assignment = assignVoices(this.voiceIds, f1.map((e) => ({ id: e.id, score: e.gain })), F1_VOICES);
    const byId = new Map(f1.map((e) => [e.id, e]));
    assignment.forEach((id, i) => {
      // A voice taking a new car retunes while silent rather than sliding in pitch
      const changed = id !== null && id !== this.voiceIds[i];
      this.f1Voices[i].apply(id === null ? null : byId.get(id), now, changed);
    });
    this.voiceIds = assignment;
    this.safetyCarVoice.apply(mix.engines.find((e) => e.kind === "safety_car") ?? null, now, false);

    const { wind, rain, crowd, rotor } = mix.ambience;
    glide(this.ambience.wind.gain, wind * AMBIENCE_LEVELS.wind * engineLevel, now, AMBIENCE_TAU_S);
    glide(this.ambience.rain.gain, rain * AMBIENCE_LEVELS.rain, now, AMBIENCE_TAU_S);
    glide(this.ambience.crowd.gain, crowd * AMBIENCE_LEVELS.crowd, now, AMBIENCE_TAU_S);
    glide(this.ambience.rotor.gain, rotor * AMBIENCE_LEVELS.rotor, now, AMBIENCE_TAU_S);
  }

  _build() {
    const AudioContextClass = window.AudioContext || window.webkitAudioContext;
    if (!AudioContextClass) throw new Error("This browser has no Web Audio support");
    const ctx = new AudioContextClass();
    this.ctx = ctx;

    const limiter = ctx.createDynamicsCompressor();
    for (const [param, value] of Object.entries(LIMITER)) limiter[param].value = value;
    limiter.connect(ctx.destination);
    this.output = limiter;
    this.master = ctx.createGain();
    this.master.gain.value = 0;
    this.master.connect(limiter);

    // Engines: per-view muffling, plus extra low end inside the cockpit
    this.cockpitShelf = ctx.createBiquadFilter();
    this.cockpitShelf.type = "lowshelf";
    this.cockpitShelf.frequency.value = 220;
    this.busFilter = ctx.createBiquadFilter();
    this.busFilter.type = "lowpass";
    this.busFilter.frequency.value = 18000;
    this.engineBus = ctx.createGain();
    this.engineBus.connect(this.busFilter).connect(this.cockpitShelf).connect(this.master);
    this.f1Voices = Array.from({ length: F1_VOICES }, () => new EngineVoice(ctx, this.engineBus, F1_PARTIALS, true));
    this.safetyCarVoice = new EngineVoice(ctx, this.engineBus, SAFETY_CAR_PARTIALS, false);

    this.ambience = this._buildAmbience(ctx);
  }

  _buildAmbience(ctx) {
    const noise = ctx.createBufferSource();
    noise.buffer = noiseBuffer(ctx, 2);
    noise.loop = true;
    noise.start();

    const channel = (...nodes) => {
      const out = ctx.createGain();
      out.gain.value = 0;
      [noise, ...nodes, out].reduce((from, to) => from.connect(to));
      out.connect(this.master);
      return out;
    };
    const filter = (type, frequency, q = 0.7) => {
      const f = ctx.createBiquadFilter();
      f.type = type;
      f.frequency.value = frequency;
      f.Q.value = q;
      return f;
    };
    // A gain node whose level an oscillator swings around `base`
    const modulated = (base, depth, rate, type) => {
      const amp = ctx.createGain();
      amp.gain.value = base;
      const lfo = ctx.createOscillator();
      lfo.type = type;
      lfo.frequency.value = rate;
      const lfoDepth = ctx.createGain();
      lfoDepth.gain.value = depth;
      lfo.connect(lfoDepth).connect(amp.gain);
      lfo.start();
      return amp;
    };

    return {
      wind: channel(filter("bandpass", 700, 0.5)),
      rain: channel(filter("highpass", 1500), filter("lowpass", 9000)),
      crowd: channel(filter("bandpass", 900, 0.8), modulated(0.75, 0.25, 0.17, "sine")),
      rotor: channel(filter("lowpass", 180, 3), modulated(0.5, 0.5, 5.5, "square")),
    };
  }
}
