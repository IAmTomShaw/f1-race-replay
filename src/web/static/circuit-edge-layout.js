// Plan the barrier centerlines in track metres, independent of the renderer.
export const KERB_WIDTH_M = 1.45;
const WALL_HALF_WIDTH = 0.34;

export function roadFrame(track, index) {
  const n = track.x.length;
  const prev = (index - 1 + n) % n;
  const next = (index + 1) % n;
  const dx = track.x[next] - track.x[prev];
  const dz = track.z[next] - track.z[prev];
  const length = Math.hypot(dx, dz);
  const tx = length ? dx / length : 0;
  const tz = length ? dz / length : 1;
  return { x: track.x[index], y: track.y[index] ?? 0, z: track.z[index], tx, tz };
}

export function clearOfRoad(track, x, z, radius) {
  const minX = x - radius;
  const maxX = x + radius;
  const minZ = z - radius;
  const maxZ = z + radius;
  const radiusSq = radius * radius;
  const n = track.x.length;
  for (let i = 0; i < n; i++) {
    const prev = (i + n - 1) % n;
    const ax = track.x[prev];
    const az = track.z[prev];
    const bx = track.x[i];
    const bz = track.z[i];
    if ((ax < minX && bx < minX) || (ax > maxX && bx > maxX)
      || (az < minZ && bz < minZ) || (az > maxZ && bz > maxZ)) continue;
    const dx = bx - ax;
    const dz = bz - az;
    const lengthSq = dx * dx + dz * dz;
    const u = lengthSq ? Math.max(0, Math.min(1, ((x - ax) * dx + (z - az) * dz) / lengthSq)) : 0;
    if ((x - ax - u * dx) ** 2 + (z - az - u * dz) ** 2 < radiusSq) return false;
  }
  return true;
}

function serviceOpening(progress, side) {
  // Leave two short access breaks beside the start/finish complex.
  return side === 1 && ((progress > 0.966 && progress < 0.98) || (progress > 0.026 && progress < 0.04));
}

export function planCircuitEdges(track, setback) {
  const n = track.x.length;
  if (n < 5) return [];
  const halfWidth = (track.width_m || 14) / 2;
  const edge = halfWidth + KERB_WIDTH_M;
  const minClearance = edge + WALL_HALF_WIDTH + 0.5;
  const segments = [];
  const stride = Math.max(1, Math.round(n / 600));
  const candidates = [halfWidth + setback, edge + 2.1, edge + 3.5];

  for (const side of [-1, 1]) {
    const points = [];
    for (let i = 0; i < n; i += stride) {
      const { x, y, z, tx, tz } = roadFrame(track, i);
      const nx = -tz * side;
      const nz = tx * side;
      let point = null;
      if (!serviceOpening(i / n, side)) {
        for (const offset of candidates) {
          const bx = x + nx * offset;
          const bz = z + nz * offset;
          if (!clearOfRoad(track, bx, bz, minClearance)) continue;
          point = { x: bx, y, z: bz, nx, nz, offset, index: i, edgeX: x + nx * (edge + 0.03), edgeZ: z + nz * (edge + 0.03) };
          break;
        }
      }
      points.push(point);
    }

    for (let i = 0; i < points.length; i++) {
      const a = points[i];
      const b = points[(i + 1) % points.length];
      if (!a || !b) continue;
      const distance = Math.hypot(a.x - b.x, a.z - b.z);
      if (distance < 0.03 || distance > 34) continue;
      const parts = Math.ceil(distance / 1.4);
      let clear = true;
      for (let j = 1; j < parts; j++) {
        const t = j / parts;
        if (!clearOfRoad(track, a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t, minClearance)) {
          clear = false;
          break;
        }
      }
      if (clear) segments.push({ a, b, side });
    }
  }
  return segments;
}
