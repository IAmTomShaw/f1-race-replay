import * as js from "../surface-recipes.js?js";
import { maths } from "./core.js";

export * from "../surface-recipes.js?js";

// The JavaScript version explains what is wrong with an unknown name
export const buildSurface = (name, size) => (maths && js.SURFACES[name] ? maths.surface(name, size) : js.buildSurface(name, size));
