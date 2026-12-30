#pragma once
#include <algorithm>
#include <cmath>

#include "math.hpp"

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

enum class Wave { Sine, Sawtooth, Square };

/** An oscillator whose corners are rounded, so that high notes do not whistle. */
class Oscillator {
 public:
  explicit Oscillator(Wave wave) : wave_(wave) {}

  /** @param step frequency / sample rate */
  double next(double step) {
    const double p = phase_;
    phase_ += step;
    phase_ -= std::floor(phase_);
    if (wave_ == Wave::Sine) return std::sin(2 * kPi * p);
    if (wave_ == Wave::Square) return kHeadroom * ((p < 0.5 ? 1 : -1) + corner(p, step) - corner(p < 0.5 ? p + 0.5 : p - 0.5, step));
    const double q = p < 0.5 ? p + 0.5 : p - 0.5;  // starts at zero, like Web Audio's
    return kHeadroom * (2 * q - 1 - corner(q, step));
  }

 private:
  // Browsers scale these waves so that their overshoot at the corners stays within 1
  static constexpr double kHeadroom = 0.848;

  static double corner(double p, double step) {
    if (step <= 0) return 0;
    if (p < step) return p /= step, p + p - p * p - 1;
    if (p > 1 - step) return p = (p - 1) / step, p * p + p + p + 1;
    return 0;
  }

  Wave wave_;
  double phase_ = 0;
};

}  // namespace f1::dsp
