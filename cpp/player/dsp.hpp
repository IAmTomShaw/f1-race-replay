#pragma once
#include <algorithm>
#include <cmath>
#include <span>

#include "math.hpp"
#include "sound_bank.hpp"

namespace f1::dsp {

/** A value that glides to its target, like the Web Audio API's setTargetAtTime. */
class Glide {
 public:
  explicit Glide(double value = 0) : value_(value), target_(value) {}
  /** @param samples time constant: after this many samples 63% of the way is done */
  void to(double target, double samples) {
    target_ = target;
    share_ = 1 - std::exp(-1 / std::max(1.0, samples));
  }
  void jump(double value) { value_ = target_ = value; }
  double next() { return value_ += (target_ - value_) * share_; }
  double value() const { return value_; }

 private:
  double value_, target_, share_ = 1;
};

enum class FilterType { LowPass, HighPass, BandPass, LowShelf };

/** Second-order filter with the Web Audio API's formulas. */
class Biquad {
 public:
  Biquad(FilterType type, double sampleRate, double frequency, double q = 1, double gainDb = 0) : type_(type), sampleRate_(sampleRate), q_(q) { set(frequency, gainDb); }

  void set(double frequency, double gainDb = 0) {
    const double w = 2 * kPi * clamp(frequency, 1, sampleRate_ * 0.499) / sampleRate_, c = std::cos(w), s = std::sin(w);
    // For low and high pass, Q is in decibels
    const double alpha = s / (2 * (type_ == FilterType::BandPass ? q_ : std::pow(10, q_ / 20)));
    double a0 = 1 + alpha;
    a1_ = -2 * c;
    a2_ = 1 - alpha;
    if (type_ == FilterType::LowPass) b0_ = b2_ = (1 - c) / 2, b1_ = 1 - c;
    else if (type_ == FilterType::HighPass) b0_ = b2_ = (1 + c) / 2, b1_ = -(1 + c);
    else if (type_ == FilterType::BandPass) b0_ = alpha, b1_ = 0, b2_ = -alpha;
    else a0 = setLowShelf(c, s, std::pow(10, gainDb / 40));
    b0_ /= a0, b1_ /= a0, b2_ /= a0, a1_ /= a0, a2_ /= a0;
  }

  double next(double x) {
    const double y = b0_ * x + z1_;
    z1_ = b1_ * x - a1_ * y + z2_;
    z2_ = b2_ * x - a2_ * y;
    return y;
  }

 private:
  double setLowShelf(double c, double s, double a) {
    const double k = std::sqrt(2) * s * std::sqrt(a);  // slope 1
    b0_ = a * (a + 1 - (a - 1) * c + k);
    b1_ = 2 * a * (a - 1 - (a + 1) * c);
    b2_ = a * (a + 1 - (a - 1) * c - k);
    a1_ = -2 * (a - 1 + (a + 1) * c);
    a2_ = a + 1 + (a - 1) * c - k;
    return a + 1 + (a - 1) * c + k;
  }

  FilterType type_;
  double sampleRate_, q_;
  double b0_ = 1, b1_ = 0, b2_ = 0, a1_ = 0, a2_ = 0, z1_ = 0, z2_ = 0;
};

/** Plays a recording round and round, at any speed. */
class LoopReader {
 public:
  /** @param recording must outlive this @param startShare where to begin, 0 to 1 */
  LoopReader(const Recording& recording, double sampleRate, double startShare)
      : samples_(recording.samples), step_(recording.rate / sampleRate), at_(startShare * double(samples_.size())) {}

  /** @param speed 1 plays it as recorded */
  double next(double speed = 1) {
    const size_t size = samples_.size(), i = size_t(at_) % size;
    const double t = at_ - std::floor(at_);
    const double a = samples_[(i + size - 1) % size], b = samples_[i], c = samples_[(i + 1) % size], d = samples_[(i + 2) % size];
    at_ += step_ * speed;
    if (at_ >= double(size)) at_ = std::fmod(at_, double(size));
    // A smooth curve through the four samples around the position
    return b + 0.5 * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));
  }

 private:
  std::span<const float> samples_;
  double step_, at_;
};

}  // namespace f1::dsp
