import * as js from "../cloud-noise.js?js";
import { maths } from "./core.js";

export const buildCloudVolume = maths
  ? (size, { period = 4, octaves = 4, seed = 7 } = {}) => maths.cloudVolume(size, period, octaves, seed)
  : js.buildCloudVolume;
