// Real-time 2D heightfield terrain deformation model.
// Models volume-preserving wheel ruts (depression + lateral displaced berms), surface
// softness by material (gravel/sand/mud/turf/asphalt), soil disturbance coloring,
// interactive sculpting, and dirty-patch tracking for fast GPU buffer updates.

function clamp(v, lo, hi) {
  return Math.min(hi, Math.max(lo, v));
}

function lerp(a, b, t) {
  return a + (b - a) * t;
}

export class TerrainDeformationField {
  /**
   * @param {{
   *   xMin: number,
   *   xMax: number,
   *   zMin: number,
   *   zMax: number,
   *   cols: number,
   *   rows: number,
   *   maxDepthM?: number,
   *   maxBermM?: number,
   *   defaultSoftness?: number,
   * }} config
   */
  constructor(config) {
    this.xMin = config.xMin;
    this.xMax = config.xMax;
    this.zMin = config.zMin;
    this.zMax = config.zMax;
    this.cols = Math.max(4, Math.floor(config.cols));
    this.rows = Math.max(4, Math.floor(config.rows));
    this.stride = this.cols + 1;
    this.count = (this.cols + 1) * (this.rows + 1);
    this.cellX = (this.xMax - this.xMin) / this.cols;
    this.cellZ = (this.zMax - this.zMin) / this.rows;
    this.maxDepthM = config.maxDepthM ?? 0.85;
    this.maxBermM = config.maxBermM ?? 0.55;

    this.deltas = new Float32Array(this.count);
    this.disturbance = new Float32Array(this.count);
    this.softness = new Float32Array(this.count);
    this.softness.fill(clamp(config.defaultSoftness ?? 0.7, 0, 1));

    this._dirty = false;
    this._dirtyMinCol = this.cols;
    this._dirtyMaxCol = 0;
    this._dirtyMinRow = this.rows;
    this._dirtyMaxRow = 0;
    this.totalImprints = 0;
  }

  /** Returns vertex index for grid (col, row). */
  indexOf(col, row) {
    return row * this.stride + col;
  }

  /** World X coordinate of a grid column. */
  worldX(col) {
    return this.xMin + col * this.cellX;
  }

  /** World Z coordinate of a grid row. */
  worldZ(row) {
    return this.zMin + row * this.cellZ;
  }

  /** Sets per-vertex material deformability (0 = rigid, 1 = loose gravel/sand/mud). */
  setSoftnessAt(col, row, value) {
    if (col < 0 || col > this.cols || row < 0 || row > this.rows) return;
    this.softness[this.indexOf(col, row)] = clamp(value, 0, 1);
  }

  /**
   * Volume-preserving wheel rut imprint: carves a smooth depression inside `radiusM`
   * and raises displaced soil/gravel berms around the rim (`radiusM .. 1.9 * radiusM`).
   *
   * @param {{
   *   x: number,
   *   z: number,
   *   radiusM?: number,
   *   depthM?: number,
   *   bermRatio?: number,
   *   loadN?: number,
   *   slip?: number,
   *   wetness?: number,
   * }} input
   * @returns {boolean} true if any vertex changed
   */
  imprintWheel(input) {
    const x = input.x;
    const z = input.z;
    const outerMult = 1.9;
    const radiusM = Math.max(0.8, input.radiusM ?? Math.max(this.cellX, this.cellZ) * 0.95);
    const outerR = radiusM * outerMult;

    if (
      x + outerR < this.xMin ||
      x - outerR > this.xMax ||
      z + outerR < this.zMin ||
      z - outerR > this.zMax
    ) {
      return false;
    }

    const loadFactor = clamp((input.loadN ?? 3200) / 3200, 0.25, 2.4);
    const slipFactor = 1 + clamp(input.slip ?? 0, 0, 1) * 1.15;
    const wetFactor = 1 + clamp(input.wetness ?? 0, 0, 1) * 0.65;
    const baseDepth = Math.max(0, input.depthM ?? 0.045) * loadFactor * slipFactor * wetFactor;
    const bermRatio = clamp(input.bermRatio ?? 0.36, 0, 0.8);

    const col0 = Math.max(0, Math.floor((x - outerR - this.xMin) / this.cellX));
    const col1 = Math.min(this.cols, Math.ceil((x + outerR - this.xMin) / this.cellX));
    const row0 = Math.max(0, Math.floor((z - outerR - this.zMin) / this.cellZ));
    const row1 = Math.min(this.rows, Math.ceil((z + outerR - this.zMin) / this.cellZ));

    let changed = false;

    for (let r = row0; r <= row1; r++) {
      const wz = this.zMin + r * this.cellZ;
      const dz = wz - z;
      for (let c = col0; c <= col1; c++) {
        const idx = r * this.stride + c;
        const soft = this.softness[idx];
        if (soft <= 0.005) continue;

        const wx = this.xMin + c * this.cellX;
        const dx = wx - x;
        const dist = Math.hypot(dx, dz);
        if (dist >= outerR) continue;

        let dH = 0;
        let distBoost = 0;
        if (dist < radiusM) {
          // Smooth quadratic-quartic depression at the contact patch
          const u = dist / radiusM;
          const profile = (1 - u * u) * (1 - u * u);
          dH = -baseDepth * soft * profile;
          distBoost = 0.28 * soft * profile * loadFactor;
        } else {
          // Displaced soil / gravel berm pushed outward along the rut walls
          const t = (dist - radiusM) / (outerR - radiusM);
          const rim = Math.sin(t * Math.PI);
          dH = baseDepth * bermRatio * soft * rim * rim;
          distBoost = 0.14 * soft * rim * rim;
        }

        // Diminishing returns as a rut approaches maximum compacted depth
        const prev = this.deltas[idx];
        const next = dH < 0
          ? Math.max(-this.maxDepthM * soft, prev + dH * (1 - clamp(-prev / Math.max(0.05, this.maxDepthM * soft), 0, 0.92)))
          : Math.min(this.maxBermM * soft, prev + dH * (1 - clamp(prev / Math.max(0.05, this.maxBermM * soft), 0, 0.92)));

        if (Math.abs(next - prev) > 1e-5 || distBoost > 0.002) {
          this.deltas[idx] = next;
          this.disturbance[idx] = clamp(this.disturbance[idx] + distBoost, 0, 1);
          this._markDirty(c, r);
          changed = true;
        }
      }
    }

    if (changed) this.totalImprints++;
    return changed;
  }

  /**
   * Interactive terrain sculpting brush: "crater" (rimmed impact), "depress", "raise", or "smooth".
   *
   * @param {{
   *   x: number,
   *   z: number,
   *   radiusM?: number,
   *   strengthM?: number,
   *   mode?: "crater" | "depress" | "raise" | "smooth",
   *   ignoreSoftness?: boolean,
   * }} input
   */
  sculptAt(input) {
    const x = input.x;
    const z = input.z;
    const mode = input.mode ?? "crater";
    const radiusM = Math.max(2, input.radiusM ?? 14);
    const strengthM = input.strengthM ?? 0.45;
    const outerR = mode === "crater" ? radiusM * 1.65 : radiusM;

    if (
      x + outerR < this.xMin ||
      x - outerR > this.xMax ||
      z + outerR < this.zMin ||
      z - outerR > this.zMax
    ) {
      return false;
    }

    const col0 = Math.max(0, Math.floor((x - outerR - this.xMin) / this.cellX));
    const col1 = Math.min(this.cols, Math.ceil((x + outerR - this.xMin) / this.cellX));
    const row0 = Math.max(0, Math.floor((z - outerR - this.zMin) / this.cellZ));
    const row1 = Math.min(this.rows, Math.ceil((z + outerR - this.zMin) / this.cellZ));

    let changed = false;

    for (let r = row0; r <= row1; r++) {
      const wz = this.zMin + r * this.cellZ;
      const dz = wz - z;
      for (let c = col0; c <= col1; c++) {
        const idx = r * this.stride + c;
        const soft = input.ignoreSoftness ? 1 : Math.max(0.25, this.softness[idx]);
        if (!input.ignoreSoftness && this.softness[idx] <= 0.005) continue;

        const wx = this.xMin + c * this.cellX;
        const dist = Math.hypot(wx - x, dz);
        if (dist >= outerR) continue;

        const prev = this.deltas[idx];
        let next = prev;
        let distAdd = 0;

        if (mode === "smooth") {
          const t = 1 - dist / radiusM;
          next = lerp(prev, 0, clamp(t * 0.45, 0, 1));
          this.disturbance[idx] *= 1 - clamp(t * 0.3, 0, 1);
        } else if (mode === "raise") {
          const u = dist / radiusM;
          const w = (1 - u * u) * (1 - u * u);
          next = clamp(prev + strengthM * soft * w, -this.maxDepthM * 2.2, this.maxBermM * 3.5);
          distAdd = 0.35 * w;
        } else if (mode === "depress") {
          const u = dist / radiusM;
          const w = (1 - u * u) * (1 - u * u);
          next = clamp(prev - strengthM * soft * w, -this.maxDepthM * 2.2, this.maxBermM * 3.5);
          distAdd = 0.45 * w;
        } else {
          // Crater: deep center + raised rim
          if (dist < radiusM) {
            const u = dist / radiusM;
            const w = (1 - u * u) * (1 - u * u);
            next = clamp(prev - strengthM * soft * w, -this.maxDepthM * 2.2, this.maxBermM * 3.5);
            distAdd = 0.55 * w;
          } else {
            const t = (dist - radiusM) / (outerR - radiusM);
            const rim = Math.sin(t * Math.PI);
            next = clamp(prev + strengthM * 0.42 * soft * rim * rim, -this.maxDepthM * 2.2, this.maxBermM * 3.5);
            distAdd = 0.25 * rim * rim;
          }
        }

        if (Math.abs(next - prev) > 1e-5 || distAdd > 0.002) {
          this.deltas[idx] = next;
          this.disturbance[idx] = clamp(this.disturbance[idx] + distAdd, 0, 1);
          this._markDirty(c, r);
          changed = true;
        }
      }
    }

    if (changed) this.totalImprints++;
    return changed;
  }

  /**
   * Samples the deformed height delta, disturbance, and surface softness at world (x, z)
   * using the same triangle interpolation as PlaneGeometry.
   *
   * @param {number} x
   * @param {number} z
   * @returns {{ deltaY: number, disturbance: number, softness: number, inBounds: boolean }}
   */
  sample(x, z) {
    if (x < this.xMin || x > this.xMax || z < this.zMin || z > this.zMax) {
      return { deltaY: 0, disturbance: 0, softness: 0, inBounds: false };
    }
    const gx = clamp((x - this.xMin) / this.cellX, 0, this.cols - 1e-4);
    const gz = clamp((z - this.zMin) / this.cellZ, 0, this.rows - 1e-4);
    const col = Math.floor(gx);
    const row = Math.floor(gz);
    const u = gx - col;
    const v = gz - row;

    const a = row * this.stride + col;
    const b = a + 1;
    const c = a + this.stride;
    const d = c + 1;

    const interp = (arr) =>
      u + v <= 1
        ? arr[a] + (arr[b] - arr[a]) * u + (arr[c] - arr[a]) * v
        : arr[d] + (arr[c] - arr[d]) * (1 - u) + (arr[b] - arr[d]) * (1 - v);

    return {
      deltaY: interp(this.deltas),
      disturbance: interp(this.disturbance),
      softness: interp(this.softness),
      inBounds: true,
    };
  }

  /** Resets all terrain deformations back to zero and marks the full grid dirty. */
  reset() {
    this.deltas.fill(0);
    this.disturbance.fill(0);
    this.totalImprints = 0;
    this._dirty = true;
    this._dirtyMinCol = 0;
    this._dirtyMaxCol = this.cols;
    this._dirtyMinRow = 0;
    this._dirtyMaxRow = this.rows;
  }

  /** Returns the dirty vertex bounds since last sync and resets the dirty flag. */
  consumeDirtyRegion() {
    if (!this._dirty) return null;
    const region = {
      minCol: this._dirtyMinCol,
      maxCol: this._dirtyMaxCol,
      minRow: this._dirtyMinRow,
      maxRow: this._dirtyMaxRow,
    };
    this._dirty = false;
    this._dirtyMinCol = this.cols;
    this._dirtyMaxCol = 0;
    this._dirtyMinRow = this.rows;
    this._dirtyMaxRow = 0;
    return region;
  }

  _markDirty(col, row) {
    this._dirty = true;
    if (col < this._dirtyMinCol) this._dirtyMinCol = col;
    if (col > this._dirtyMaxCol) this._dirtyMaxCol = col;
    if (row < this._dirtyMinRow) this._dirtyMinRow = row;
    if (row > this._dirtyMaxRow) this._dirtyMaxRow = row;
  }
}
