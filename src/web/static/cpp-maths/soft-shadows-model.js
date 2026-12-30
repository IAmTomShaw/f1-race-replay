import * as js from "../soft-shadows-model.js?js";
import { maths } from "./core.js";

export * from "../soft-shadows-model.js?js";

export const computeShadowRigConfig = maths ? (input) => maths.shadowRig(input) : js.computeShadowRigConfig;
export const computeContactShadowParams = maths ? (input = {}) => maths.contactShadow(input) : js.computeContactShadowParams;
