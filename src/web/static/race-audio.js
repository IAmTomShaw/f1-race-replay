// Plays the replay's sound with the Web Audio API, from real recordings: engine loops played
// faster or slower to follow the revs, and wind, rain, crowd and helicopter. sound-bank.js loads
// the recordings and race-audio-model.js decides the mix for the current camera view; this
// module only plays it.

import {
  DEFAULT_VOLUME_PERCENT,
  assignVoices,
  engineBusLevel,
  mixSoundscape,
  volumeGain,
} from "./race-audio-model.js";
import { loadSoundBank, loopWeights } from "./sound-bank.js";

const F1_VOICES = 6;
const UPDATE_INTERVAL_S = 1 / 30;
const PITCH_TAU_S = 0.03;
const LEVEL_TAU_S = 0.06;
const AMBIENCE_TAU_S = 0.3;
const SWITCH_GAP_S = 0.04; // a voice moving to another car dips out for this long
const F1_LEVEL = 1;
const SAFETY_CAR_LEVEL = 1;
const COCKPIT_LOW_BOOST_DB = 7;
const FADE_S = 0.25;
const AMBIENCE_LEVELS = { wind: 0.6, rain: 0.75, crowd: 0.3, cheer: 0.3, rotor: 0.3 };
// Output limiter: holds peaks under full scale however far the volume bar is pushed
const LIMITER = { threshold: -9, knee: 3, ratio: 20, attack: 0.002, release: 0.2 };

// Peaks too short for the limiter are rounded off above this level instead of cut
const SOFT_FROM = 0.8;
const CEILING_INPUT_RANGE = 2;

/** @returns {Float32Array} the curve for a WaveShaper fed with 1 / CEILING_INPUT_RANGE of the sound */
function softCeilingCurve() {
  return Float32Array.from({ length: 4097 }, (_, i) => {
    const v = (i / 2048 - 1) * CEILING_INPUT_RANGE;
    const over = Math.abs(v) - SOFT_FROM;
    return over <= 0 ? v : Math.sign(v) * (SOFT_FROM + (1 - SOFT_FROM) * Math.tanh(over / (1 - SOFT_FROM)));
  });
}

const glide = (param, value, now, tau) => {
  param.cancelScheduledValues(now);
  param.setTargetAtTime(value, now, tau);
};

/** Plays a recording round and round, starting at a share (0-1) of its length. */
function playLoop(ctx, { samples, rate }, startShare) {
  const buffer = ctx.createBuffer(1, samples.length, rate);
  buffer.copyToChannel(samples, 0);
  const source = ctx.createBufferSource();
  source.buffer = buffer;
  source.loop = true;
  source.start(0, startShare * buffer.duration);
  return source;
}

/** One engine: its loops, faded by the note to play, through a filter and a panner. */
class EngineVoice {
  constructor(ctx, destination, loops, fullLevel) {
    this.fullLevel = fullLevel;
    this.level = ctx.createGain();
    this.level.gain.value = 0;
    this.filter = ctx.createBiquadFilter();
    this.filter.type = "lowpass";
    this.panner = ctx.createStereoPanner();
    this.filter.connect(this.level).connect(this.panner).connect(destination);

    this.notes = loops.map((loop) => loop.hz);
    // Each voice starts somewhere else in the loops, so that two cars never sound as one
    const startShare = Math.random();
    this.loops = loops.map((loop) => {
      const source = playLoop(ctx, loop, startShare);
      const fade = ctx.createGain();
      fade.gain.value = 0;
      source.connect(fade).connect(this.filter);
      return { rate: source.playbackRate, fade: fade.gain, hz: loop.hz };
    });
  }

  /** @param {{frequency, gain, pan, cutoff}|null} p @param {boolean} switched */
  apply(p, now, switched) {
    if (!p) {
      glide(this.level.gain, 0, now, LEVEL_TAU_S);
      return;
    }
    const weights = loopWeights(this.notes, p.frequency);
    const level = p.gain * this.fullLevel;
    if (switched) {
      // Dip out, retune while silent, then come back in on the new car
      glide(this.level.gain, 0, now, 0.01);
      this.loops.forEach(({ rate, fade, hz }, i) => {
        rate.setValueAtTime(p.frequency / hz, now + SWITCH_GAP_S);
        fade.setValueAtTime(weights[i], now + SWITCH_GAP_S);
      });
      this.level.gain.setTargetAtTime(level, now + SWITCH_GAP_S, LEVEL_TAU_S);
    } else {
      this.loops.forEach(({ rate, fade, hz }, i) => {
        glide(rate, p.frequency / hz, now, PITCH_TAU_S);
        glide(fade, weights[i], now, PITCH_TAU_S);
      });
      glide(this.level.gain, level, now, LEVEL_TAU_S);
    }
    glide(this.filter.frequency, p.cutoff, now, LEVEL_TAU_S);
    glide(this.panner.pan, p.pan, now, LEVEL_TAU_S);
  }
}

export class RaceAudio {
  constructor() {
    this.ctx = null;
    this.isReady = false; // true once the recordings have loaded
    this.enabled = false;
    this.gain = volumeGain(DEFAULT_VOLUME_PERCENT);
    this.label = null;
    this.voiceIds = new Array(F1_VOICES).fill(null);
    this.lastUpdate = -Infinity;
  }

  /**
   * Turns sound on or off. Must first be called from a click (browser autoplay rules). The first
   * time, it downloads the recordings; when that fails, sound is off again and it throws.
   */
  async setEnabled(enabled) {
    this.enabled = enabled;
    if (!enabled) {
      this._fadeOut();
      return;
    }
    try {
      this.ctx ??= this._createContext();
      // Resume before anything is awaited: some browsers only allow it during the click itself
      await Promise.all([this.ctx.resume(), this._loadOnce()]);
    } catch (err) {
      this.enabled = false;
      throw err;
    }
    if (this.enabled) glide(this.master.gain, this.gain, this.ctx.currentTime, 0.08);
  }

  _fadeOut() {
    this.label = null;
    if (!this.ctx) return;
    if (this.isReady) glide(this.master.gain, 0, this.ctx.currentTime, FADE_S / 4);
    setTimeout(() => {
      if (!this.enabled) this.ctx.suspend();
    }, FADE_S * 1000);
  }

  /** Loads the recordings and builds the players, once; a failed attempt can be repeated. */
  _loadOnce() {
    this.loading ??= loadSoundBank()
      .then((bank) => {
        this._build(this.ctx, bank);
        this.isReady = true;
      })
      .catch((err) => {
        this.loading = null;
        throw err;
      });
    return this.loading;
  }

  /** @param {number} percent volume bar position, 0-100 */
  setVolume(percent) {
    this.gain = volumeGain(percent);
    if (this.isReady && this.enabled) glide(this.master.gain, this.gain, this.ctx.currentTime, 0.05);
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
    if (!this.enabled || !this.isReady) return;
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

    for (const [name, channel] of Object.entries(this.ambience)) {
      // Wind comes from driving, so it stops with the engines
      const share = name === "wind" ? engineLevel : 1;
      glide(channel.gain, mix.ambience[name] * AMBIENCE_LEVELS[name] * share, now, AMBIENCE_TAU_S);
    }
  }

  _createContext() {
    const AudioContextClass = window.AudioContext || window.webkitAudioContext;
    if (!AudioContextClass) throw new Error("This browser has no Web Audio support");
    return new AudioContextClass();
  }

  /** @param {import("./sound-bank.js").SoundBank} bank */
  _build(ctx, bank) {
    const limiter = ctx.createDynamicsCompressor();
    for (const [param, value] of Object.entries(LIMITER)) limiter[param].value = value;
    const intoRange = ctx.createGain();
    intoRange.gain.value = 1 / CEILING_INPUT_RANGE;
    this.output = ctx.createWaveShaper();
    this.output.curve = softCeilingCurve();
    limiter.connect(intoRange).connect(this.output).connect(ctx.destination);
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
    this.f1Voices = Array.from({ length: F1_VOICES }, () => new EngineVoice(ctx, this.engineBus, bank.f1, F1_LEVEL));
    this.safetyCarVoice = new EngineVoice(ctx, this.engineBus, bank.safetyCar, SAFETY_CAR_LEVEL);
    this.ambience = Object.fromEntries(Object.keys(AMBIENCE_LEVELS).map((name) => [name, this._ambienceChannel(ctx, bank.ambience[name])]));
  }

  /** The recording twice, half a loop apart, left and right: that sounds wide, not in the head. */
  _ambienceChannel(ctx, recording) {
    const channel = ctx.createGain();
    channel.gain.value = 0;
    const sides = ctx.createChannelMerger(2);
    playLoop(ctx, recording, 0).connect(sides, 0, 0);
    playLoop(ctx, recording, 0.5).connect(sides, 0, 1);
    sides.connect(channel).connect(this.master);
    return channel;
  }
}
