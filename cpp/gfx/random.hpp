#pragma once
#include <cstdint>

namespace f1::gfx {

/** Small deterministic generator (mulberry32), so every session gets the same scenery. */
class Random {
 public:
  explicit Random(uint32_t seed) : state_(seed) {}
  /** The next number in 0..1. */
  double operator()() {
    state_ += 0x6d2b79f5u;
    uint32_t t = state_;
    t = (t ^ (t >> 15)) * (t | 1u);
    t ^= t + (t ^ (t >> 7)) * (t | 61u);
    return (t ^ (t >> 14)) / 4294967296.0;
  }

 private:
  uint32_t state_;
};

}  // namespace f1::gfx
