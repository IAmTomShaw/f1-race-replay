import * as js from "../terrain-deformation-model.js?js";
import { maths, own } from "./core.js";

class CppTerrainDeformationField {
  constructor(config) {
    this.xMin = config.xMin;
    this.xMax = config.xMax;
    this.zMin = config.zMin;
    this.zMax = config.zMax;
    this.cols = Math.max(4, Math.floor(config.cols));
    this.rows = Math.max(4, Math.floor(config.rows));
    this.field = own(this, new maths.TerrainDeformation({ ...config, cols: this.cols, rows: this.rows }));
    this.stride = this.field.stride;
    this.count = this.stride * (this.rows + 1);
    this.cellX = this.field.cellX;
    this.cellZ = this.field.cellZ;
    this.maxDepthM = this.field.maxDepthM;
    this.maxBermM = this.field.maxBermM;
    this.views = {};
  }

  get deltas() { return this._view("deltas"); }
  get disturbance() { return this._view("disturbance"); }
  get softness() { return this._view("softness"); }
  get totalImprints() { return this.field.totalImprints; }

  indexOf(col, row) { return row * this.stride + col; }
  worldX(col) { return this.xMin + col * this.cellX; }
  worldZ(row) { return this.zMin + row * this.cellZ; }

  setSoftnessAt(col, row, value) { this.field.setSoftnessAt(col, row, value); }
  imprintWheel(input) { return this.field.imprintWheel(input); }
  sculptAt(input) { return this.field.sculptAt(input); }
  sample(x, z) { return this.field.sample(x, z); }
  reset() { this.field.reset(); }
  consumeDirtyRegion() { return this.field.consumeDirtyRegion(); }

  /** The numbers in C++ memory. When that memory grows, old views become empty. */
  _view(name) {
    if (!this.views[name]?.length) this.views[name] = this.field[name]();
    return this.views[name];
  }
}

export const TerrainDeformationField = maths ? CppTerrainDeformationField : js.TerrainDeformationField;
