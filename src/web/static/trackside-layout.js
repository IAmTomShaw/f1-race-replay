// Decides where grandstands go around a circuit: one main grandstand on the
// start/finish straight and smaller ones on the outside of the sharpest corners.
// Every stand is checked against the whole track, so none ends up on the tarmac or
// squeezed between two close sections. Pure geometry: no Three.js here.
//
// A stand is { kind, trackIndex, x, z, baseY, yaw, length, depth, tiers, tierDepth },
// with (x, z) the centre of its footprint and yaw turning its local +z axis to face
// away from the track (local +x runs along the track).

export const GRANDSTAND_LAYOUT = Object.freeze({
  mainLength: 170, // m
  cornerLength: 80, // m
  mainTiers: 12,
  cornerTiers: 8,
  tierDepth: 2.2, // m per row of seats
  setback: 14, // m from the track edge to the stand's front wall
  clearance: 8, // minimum m between any part of a stand and any track edge
  maxCornerStands: 6,
  minSpacing: 200, // minimum m between stand centres
  turnWindow: 12, // track points either side used to measure how sharp a turn is
  sampleStep: 10, // m between footprint points checked against the track
});

const LEFT = 1;
const RIGHT = -1;

/**
 * @param {{x?: number[], y?: number[], z?: number[], width_m?: number,
 *          corners?: Array<{x: number, z: number}>}} track
 * @param {Partial<typeof GRANDSTAND_LAYOUT>} [options]
 */
export function planGrandstands(track, options = {}) {
  const cfg = { ...GRANDSTAND_LAYOUT, ...options };
  const n = track?.x?.length ?? 0;
  if (n < 2 * cfg.turnWindow + 3) return [];
  const geom = { x: track.x, y: track.y ?? [], z: track.z, n, halfWidth: (track.width_m || 14) / 2 };

  const stands = [];
  const main = placeStand(geom, 0, [LEFT, RIGHT], "main", cfg, stands);
  if (main) stands.push(main);

  let cornerStands = 0;
  for (const turn of sharpestTurns(geom, track.corners, cfg)) {
    if (cornerStands >= cfg.maxCornerStands) break;
    const stand = placeStand(geom, turn.index, [turn.outside], "corner", cfg, stands);
    if (stand) {
      stands.push(stand);
      cornerStands++;
    }
  }
  return stands;
}

function placeStand(geom, index, sides, kind, cfg, existing) {
  const isMain = kind === "main";
  const tiers = isMain ? cfg.mainTiers : cfg.cornerTiers;
  const length = isMain ? cfg.mainLength : cfg.cornerLength;
  const depth = tiers * cfg.tierDepth;
  const [tx, tz] = tangentAt(geom, index);

  for (const side of sides) {
    // Left of the direction of travel is (-tz, tx)
    const outX = -tz * side;
    const outZ = tx * side;
    const offset = geom.halfWidth + cfg.setback + depth / 2;
    const stand = {
      kind,
      trackIndex: index,
      x: geom.x[index] + outX * offset,
      z: geom.z[index] + outZ * offset,
      baseY: geom.y[index] ?? 0,
      yaw: Math.atan2(outX, outZ),
      length,
      depth,
      tiers,
      tierDepth: cfg.tierDepth,
    };
    if (farFromOthers(stand, existing, cfg.minSpacing) && clearOfTrack(geom, stand, cfg)) return stand;
  }
  return null;
}

// Candidate turns, sharpest first. Uses the circuit's corner list when it has one,
// otherwise looks for turns along the whole lap.
function sharpestTurns(geom, corners, cfg) {
  const indices = corners?.length
    ? corners.map((c) => nearestIndex(geom, c.x, c.z))
    : Array.from({ length: Math.floor(geom.n / cfg.turnWindow) }, (_, i) => i * cfg.turnWindow);
  return indices
    .map((index) => ({ index, ...turnAt(geom, index, cfg.turnWindow) }))
    .filter((turn) => turn.sharpness > 0.2)
    .sort((a, b) => b.sharpness - a.sharpness || a.index - b.index);
}

// How sharply the track turns at index (radians) and which side is the outside
function turnAt(geom, index, window) {
  const { x, z, n } = geom;
  const prev = (index - window + n) % n;
  const next = (index + window) % n;
  const ax = x[index] - x[prev];
  const az = z[index] - z[prev];
  const bx = x[next] - x[index];
  const bz = z[next] - z[index];
  const lengths = Math.hypot(ax, az) * Math.hypot(bx, bz);
  if (lengths < 1e-9) return { sharpness: 0, outside: LEFT };
  const cos = Math.max(-1, Math.min(1, (ax * bx + az * bz) / lengths));
  // Turning toward the left side puts the outside on the right
  const turningLeft = ax * bz - az * bx > 0;
  return { sharpness: Math.acos(cos), outside: turningLeft ? RIGHT : LEFT };
}

function tangentAt(geom, index) {
  const { x, z, n } = geom;
  const next = (index + 1) % n;
  const prev = (index - 1 + n) % n;
  const dx = x[next] - x[prev];
  const dz = z[next] - z[prev];
  const len = Math.hypot(dx, dz) || 1;
  return [dx / len, dz / len];
}

function nearestIndex(geom, px, pz) {
  let best = 0;
  let bestD = Infinity;
  for (let i = 0; i < geom.n; i++) {
    const d = (geom.x[i] - px) ** 2 + (geom.z[i] - pz) ** 2;
    if (d < bestD) {
      bestD = d;
      best = i;
    }
  }
  return best;
}

function farFromOthers(stand, others, minSpacing) {
  return others.every((o) => Math.hypot(o.x - stand.x, o.z - stand.z) >= minSpacing);
}

function clearOfTrack(geom, stand, cfg) {
  const minD2 = (geom.halfWidth + cfg.clearance) ** 2;
  const alongX = Math.cos(stand.yaw);
  const alongZ = -Math.sin(stand.yaw);
  const outX = Math.sin(stand.yaw);
  const outZ = Math.cos(stand.yaw);
  const alongSteps = Math.max(1, Math.ceil(stand.length / cfg.sampleStep));
  const depthSteps = Math.max(1, Math.ceil(stand.depth / cfg.sampleStep));

  for (let a = 0; a <= alongSteps; a++) {
    const along = (a / alongSteps - 0.5) * stand.length;
    for (let d = 0; d <= depthSteps; d++) {
      const out = (d / depthSteps - 0.5) * stand.depth;
      const px = stand.x + alongX * along + outX * out;
      const pz = stand.z + alongZ * along + outZ * out;
      for (let i = 0; i < geom.n; i++) {
        if ((geom.x[i] - px) ** 2 + (geom.z[i] - pz) ** 2 < minD2) return false;
      }
    }
  }
  return true;
}
