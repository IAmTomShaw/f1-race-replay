#pragma once
#include <cmath>
#include <vector>

#include "math.hpp"

namespace f1 {

/** Layout of the packed replay buffer built by src/web/data_builder.py. */
struct BufferFormat {
  int floatsPerSlot = 8, slotsPerFrame = 1, numFrames = 0;
  double fps = 12.5;

  int frameStride() const { return floatsPerSlot * slotsPerFrame; }
};

struct CarTelemetry {
  bool isPresent = false;
  double speedKph = 0, throttle = 0, brake = 0;
  int lap = 0, position = 0, gear = 0;
};

inline double numberOrZero(double v) { return std::isfinite(v) ? v : 0; }

/** One car's numbers in a frame; the frame is clamped into the buffer. */
inline CarTelemetry carTelemetryAt(const std::vector<float>& floats, const BufferFormat& format, double frameIndex,
                                   int driver) {
  const int frames = int(floats.size()) / format.frameStride();
  const int frame = int(clamp(std::floor(frameIndex), 0, std::max(0, frames - 1)));
  const size_t base = size_t(frame) * format.frameStride() + size_t(1 + driver) * format.floatsPerSlot;
  if (base + 7 >= floats.size() || !std::isfinite(floats[base])) return {};
  const int packed = int(roundHalfUp(numberOrZero(floats[base + 6])));  // lap * 10000 + position * 100 + gear
  return {true,
          numberOrZero(floats[base + 3]),
          numberOrZero(floats[base + 4]),
          numberOrZero(floats[base + 5]),
          packed / 10000,
          packed / 100 % 100,
          packed % 100};
}

/** First frame in which the leader is on `lap` or later. */
inline int firstFrameAtLap(const std::vector<float>& floats, const BufferFormat& format, int lap) {
  if (lap <= 1) return 0;
  for (int frame = 0; frame < format.numFrames; frame++) {
    if (floats[size_t(frame) * format.frameStride() + 1] >= lap) return frame;
  }
  return 0;
}

}  // namespace f1
