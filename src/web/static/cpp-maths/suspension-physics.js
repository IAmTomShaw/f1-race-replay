import * as js from "../suspension-physics.js?js";
import { maths, own } from "./core.js";

export * from "../suspension-physics.js?js";

class CppSuspensionRig {
  constructor() {
    this.rig = own(this, new maths.SuspensionRig());
  }

  get enabled() { return this.rig.enabled; }
  set enabled(on) { this.rig.enabled = Boolean(on); }

  reset() { this.rig.reset(); }
  step(input) { return this.rig.step(input); }
  getPose() { return this.rig.pose(); }
}

export const F1SuspensionRig = maths ? CppSuspensionRig : js.F1SuspensionRig;
export const estimateCarDynamics = maths ? (input) => maths.carDynamics(input) : js.estimateCarDynamics;
