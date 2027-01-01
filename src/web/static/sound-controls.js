// The sound controls in the playback bar: a speaker button that turns sound on and off,
// and a volume bar with its percentage. Moving the bar while sound is off turns it on,
// and the chosen volume is remembered between visits.

import { DEFAULT_VOLUME_PERCENT, parseVolume } from "./race-audio-model.js";

const VOLUME_STORAGE_KEY = "f1-replay.volume";
const LOW_VOLUME_PERCENT = 40;
const SOUND_OFF_HINT = "Sound is off: click the speaker in the playback bar, or press M";

// Storage can be blocked (private windows, site settings); the default volume then applies
function readSavedVolume() {
  try {
    return parseVolume(window.localStorage.getItem(VOLUME_STORAGE_KEY));
  } catch (err) {
    console.warn("Could not read the saved volume:", err);
    return null;
  }
}

function saveVolume(percent) {
  try {
    window.localStorage.setItem(VOLUME_STORAGE_KEY, String(percent));
  } catch (err) {
    console.warn("Could not save the volume:", err);
  }
}

export class SoundControls {
  /**
   * @param {import("./race-audio.js").RaceAudio} audio
   * @param {{root: HTMLElement, button: HTMLButtonElement, slider: HTMLInputElement,
   *          readout: HTMLOutputElement, sceneLabel: HTMLElement}} elements
   */
  constructor(audio, elements) {
    this.audio = audio;
    Object.assign(this, elements);
    this.problem = null; // why sound could not start, until it is tried again
    this.volume = readSavedVolume() ?? DEFAULT_VOLUME_PERCENT;
    this.audio.setVolume(this.volume);
    this.slider.value = String(this.volume);

    this.button.addEventListener("click", () => this.toggle());
    this.slider.addEventListener("input", () => this._onVolumeInput());
    this.slider.addEventListener("change", () => saveVolume(this.volume));
    document.addEventListener("visibilitychange", () => this.audio.setPageHidden(document.hidden));
    this._render();
  }

  /** Turns sound on or off; call only from a click or key press (browser autoplay rules). */
  toggle() {
    return this._setEnabled(!this.audio.enabled);
  }

  /** Shows which camera soundscape is playing; the app calls this with its HUD refresh. */
  refreshLabel() {
    const { enabled, label } = this.audio;
    const text = enabled ? `Listening: ${label ?? "starting…"}` : this.problem ?? SOUND_OFF_HINT;
    if (this.sceneLabel.textContent !== text) this.sceneLabel.textContent = text;
  }

  async _setEnabled(on) {
    this.problem = null;
    try {
      const change = this.audio.setEnabled(on);
      this._render(); // the recordings may take a moment to arrive
      await change;
    } catch (err) {
      console.error("Sound unavailable:", err);
      this.problem = `Sound unavailable: ${err.message || err}`;
    }
    this._render();
  }

  _onVolumeInput() {
    this.volume = Number(this.slider.value);
    this.audio.setVolume(this.volume);
    if (!this.audio.enabled && this.volume > 0) this._setEnabled(true);
    else this._render();
  }

  _render() {
    const on = this.audio.enabled;
    const level = !on || this.volume === 0 ? "off" : this.volume < LOW_VOLUME_PERCENT ? "low" : "high";
    this.root.dataset.level = level;
    this.root.classList.toggle("is-on", on);
    this.button.setAttribute("aria-pressed", String(on));
    const action = on ? "Turn sound off (M)" : "Turn sound on (M)";
    this.button.setAttribute("aria-label", action);
    this.button.title = action;
    this.readout.textContent = `${this.volume}%`;
    this.slider.setAttribute("aria-valuetext", `${this.volume}%`);
    this.slider.style.setProperty("--fill", `${this.volume}%`);
    this.refreshLabel();
  }
}
