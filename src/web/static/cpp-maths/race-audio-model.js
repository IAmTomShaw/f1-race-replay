import * as js from "../race-audio-model.js?js";
import { maths } from "./core.js";

export * from "../race-audio-model.js?js";

export const mixSoundscape = maths ? (snapshot) => maths.soundMix(snapshot) : js.mixSoundscape;
