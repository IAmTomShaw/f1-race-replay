// Reads per-driver telemetry out of the packed replay buffer built by
// src/web/data_builder.py. Each frame is a header slot followed by one slot per driver:
// [x, y, z, speed km/h, throttle %, brake %, lap*10000 + position*100 + gear, tyre info].

const SPEED = 3;
const THROTTLE = 4;
const PACKED_LAP_POS_GEAR = 6;

// The second value in each frame's header slot is the leader's lap number.
export function firstFrameAtLap(floats, format, lap) {
  if (lap <= 1) return 0;
  const stride = format.slots_per_frame * format.floats_per_slot;
  for (let frame = 0; frame < format.num_frames; frame++) {
    if (floats[frame * stride + 1] >= lap) return frame;
  }
  return 0;
}

/**
 * @param {Float32Array} floats the whole replay buffer
 * @param {number} frameIndex frame to read; clamped into the buffer
 * @returns {Array<{id: number, present: boolean, speedKph: number, throttle: number, gear: number}>}
 */
export function carTelemetryAt(floats, frameIndex, slotsPerFrame, floatsPerSlot) {
  const frameStride = slotsPerFrame * floatsPerSlot;
  const numFrames = Math.floor(floats.length / frameStride);
  const frame = Math.max(0, Math.min(numFrames - 1, Math.floor(frameIndex)));
  return Array.from({ length: slotsPerFrame - 1 }, (_, d) => {
    const base = frame * frameStride + (1 + d) * floatsPerSlot;
    if (!Number.isFinite(floats[base])) return { id: d, present: false, speedKph: 0, throttle: 0, gear: 0 };
    return {
      id: d,
      present: true,
      speedKph: floats[base + SPEED] || 0,
      throttle: floats[base + THROTTLE] || 0,
      gear: Math.round(floats[base + PACKED_LAP_POS_GEAR] || 0) % 100,
    };
  });
}
