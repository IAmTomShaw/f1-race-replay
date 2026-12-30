#include "synth.hpp"

#include "dsp.hpp"

namespace f1 {

using dsp::Biquad;
using dsp::FilterType;
using dsp::Glide;
using dsp::Oscillator;
using dsp::Wave;

namespace {

constexpr int kEngineVoices = 6;
constexpr int kControlStep = 32;  // samples between changes to a filter
constexpr double kPitchTauS = 0.03, kLevelTauS = 0.06, kAmbienceTauS = 0.3, kDipTauS = 0.01;
constexpr double kSwitchGapS = 0.04;  // a voice moving to another car dips out for this long
constexpr double kEngineVoiceLevel = 0.24, kCockpitLowBoostDb = 7;
constexpr double kWindLevel = 0.35, kRainLevel = 0.22, kCrowdLevel = 0.3, kRotorLevel = 0.28;
constexpr double kClipDrive = 2.2;
constexpr double kTurboMultiple = 4.2, kTurboLevel = 0.05;

/** One harmonic of the firing note. */
struct Partial {
  double multiple;
  Wave wave;
  double level, detuneCents;
};
constexpr std::array<Partial, 3> kF1Partials{{{1, Wave::Sawtooth, 0.5, 0}, {0.5, Wave::Square, 0.22, 0}, {2, Wave::Sawtooth, 0.18, 7}}};
constexpr std::array<Partial, 3> kSafetyCarPartials{{{1, Wave::Sawtooth, 0.4, 0}, {0.5, Wave::Square, 0.55, 0}, {2, Wave::Sawtooth, 0.08, -5}}};

double softClip(double x) { return std::tanh(kClipDrive * clamp(x, -1, 1)) / std::tanh(kClipDrive); }

/** One engine: tuned oscillators through a clipper, a filter and a stereo position. */
class Engine {
 public:
  Engine(double rate, const std::array<Partial, 3>& partials, bool hasTurbo)
      : rate_(rate), partials_(partials), oscillators_{Oscillator(partials[0].wave), Oscillator(partials[1].wave), Oscillator(partials[2].wave)}, hasTurbo_(hasTurbo), filter_(FilterType::LowPass, rate, 350, 1.1) {
    for (size_t i = 0; i < 3; i++) steps_[i] = partials[i].multiple * std::pow(2, partials[i].detuneCents / 1200) / rate;
  }

  /** @param voice null for silence @param isSwitched true when the voice moves to another car */
  void apply(const EngineVoice* voice, bool isSwitched) {
    if (!voice) {
      level_.to(0, kLevelTauS * rate_);
      turbo_.to(0, kLevelTauS * rate_);
      gap_ = 0;
      return;
    }
    const double level = voice->gain * kEngineVoiceLevel;
    if (isSwitched) {
      // Dip out, retune while silent, then come back in on the new car
      level_.to(0, kDipTauS * rate_);
      gap_ = int(kSwitchGapS * rate_);
      frequencyAfterGap_ = voice->frequency;
      levelAfterGap_ = level;
    } else if (gap_ > 0) {
      frequencyAfterGap_ = voice->frequency;
      levelAfterGap_ = level;
    } else {
      frequency_.to(voice->frequency, kPitchTauS * rate_);
      level_.to(level, kLevelTauS * rate_);
    }
    cutoff_.to(voice->cutoff, kLevelTauS * rate_ / kControlStep);
    pan_.to(voice->pan, kLevelTauS * rate_ / kControlStep);
    if (hasTurbo_) turbo_.to(kTurboLevel * voice->throttle * voice->gain, kLevelTauS * rate_);
  }

  void updateFilter() {
    filter_.set(cutoff_.next());
    const double angle = (clamp(pan_.next(), -1, 1) + 1) * kPi / 4;
    left_ = std::cos(angle);
    right_ = std::sin(angle);
  }

  void addTo(double& left, double& right) {
    if (gap_ > 0 && --gap_ == 0) {
      frequency_.jump(frequencyAfterGap_);
      level_.to(levelAfterGap_, kLevelTauS * rate_);
    }
    const double frequency = frequency_.next();
    double sum = 0;
    for (size_t i = 0; i < 3; i++) sum += oscillators_[i].next(frequency * steps_[i]) * partials_[i].level;
    double out = filter_.next(softClip(sum)) * level_.next();
    if (hasTurbo_) out += whine_.next(frequency * kTurboMultiple / rate_) * turbo_.next();
    left += out * left_;
    right += out * right_;
  }

 private:
  double rate_;
  std::array<Partial, 3> partials_;
  std::array<double, 3> steps_{};
  std::array<Oscillator, 3> oscillators_;
  Oscillator whine_{Wave::Sine};
  bool hasTurbo_;
  Biquad filter_;
  Glide frequency_{440}, level_, cutoff_{350}, pan_, turbo_;
  int gap_ = 0;
  double frequencyAfterGap_ = 440, levelAfterGap_ = 0, left_ = 0.7071, right_ = 0.7071;
};

/** Holds peaks under full scale, however far the volume is pushed. */
class Limiter {
 public:
  explicit Limiter(double rate) : attack_(1 - std::exp(-1 / (0.0005 * rate))), release_(1 - std::exp(-1 / (0.2 * rate))) {}

  void apply(double& left, double& right) {
    const double peak = std::max(std::abs(left), std::abs(right));
    envelope_ += (peak - envelope_) * (peak > envelope_ ? attack_ : release_);
    const double gain = kMakeUp * reduction(20 * std::log10(std::max(1e-6, envelope_)));
    left = clamp(left * gain, -1, 1);
    right = clamp(right * gain, -1, 1);
  }

 private:
  static constexpr double kThresholdDb = -9, kKneeDb = 3, kRatio = 20;
  static constexpr double kMakeUp = 1.7;  // what Web Audio's compressor adds for these settings

  static double reduction(double levelDb) {
    const double over = levelDb - kThresholdDb;
    if (over <= 0) return 1;
    const double inKnee = std::min(over, kKneeDb);
    // Through the knee the slope goes from 1:1 to the full ratio
    const double outDb = inKnee - inKnee * inKnee / (2 * kKneeDb) * (1 - 1 / kRatio) + std::max(0.0, over - kKneeDb) / kRatio;
    return std::pow(10, (outDb - over) / 20);
  }

  double attack_, release_, envelope_ = 0;
};

}  // namespace

struct Synth::Parts {
  explicit Parts(double sampleRate)
      : rate(sampleRate), safetyCar(rate, kSafetyCarPartials, false), busFilter{Biquad(FilterType::LowPass, rate, 18000), Biquad(FilterType::LowPass, rate, 18000)}, cockpit{Biquad(FilterType::LowShelf, rate, 220), Biquad(FilterType::LowShelf, rate, 220)}, windBand(FilterType::BandPass, rate, 700, 0.5), rainHigh(FilterType::HighPass, rate, 1500, 0.7), rainLow(FilterType::LowPass, rate, 9000, 0.7), crowdBand(FilterType::BandPass, rate, 900, 0.8), rotorLow(FilterType::LowPass, rate, 180, 3), limiter(rate) {
    for (int i = 0; i < kEngineVoices; i++) engines.emplace_back(rate, kF1Partials, true);
  }

  double noise() {
    seed = seed * 1664525u + 1013904223u;
    return double(seed) / 2147483648.0 - 1;
  }

  double ambience() {
    const double hiss = noise();
    const double crowdSwell = 0.75 + 0.25 * swell.next(0.17 / rate), bladeBeat = 0.5 + 0.5 * blades.next(5.5 / rate);
    return windBand.next(hiss) * wind.next() + rainLow.next(rainHigh.next(hiss)) * rain.next() + crowdBand.next(hiss) * crowdSwell * crowd.next() + rotorLow.next(hiss) * bladeBeat * rotor.next();
  }

  void updateFilters() {
    for (Engine& e : engines) e.updateFilter();
    safetyCar.updateFilter();
    const double cutoff = busCutoff.next(), boost = lowBoost.next();
    for (Biquad& f : busFilter) f.set(cutoff);
    for (Biquad& f : cockpit) f.set(220, boost);
  }

  double rate;
  std::vector<Engine> engines;
  Engine safetyCar;
  std::vector<int> voiceIds = std::vector<int>(kEngineVoices, kNoVoice);
  std::array<Biquad, 2> busFilter, cockpit;
  Biquad windBand, rainHigh, rainLow, crowdBand, rotorLow;
  Oscillator swell{Wave::Sine}, blades{Wave::Square};
  Glide master, engineLevel{1}, busCutoff{18000}, lowBoost, wind, rain, crowd, rotor;
  Limiter limiter;
  uint32_t seed = 1;
  int untilControl = 0;
};

Synth::Synth(double sampleRate) : parts_(std::make_unique<Parts>(sampleRate)) {}
Synth::~Synth() = default;

void Synth::setMasterGain(double gain) { parts_->master.to(gain, 0.06 * parts_->rate); }

void Synth::setMix(const SoundMix& mix, double engineLevel) {
  Parts& p = *parts_;
  p.engineLevel.to(engineLevel, 0.15 * p.rate);
  p.busCutoff.to(mix.busCutoff, 0.2 * p.rate / kControlStep);
  p.lowBoost.to(mix.isCockpit ? kCockpitLowBoostDb : 0, 0.2 * p.rate / kControlStep);

  std::vector<VoiceCandidate> candidates;
  const EngineVoice* safetyCar = nullptr;
  for (const EngineVoice& e : mix.engines) {
    if (e.isSafetyCar) safetyCar = &e;
    else candidates.push_back({e.id, e.gain});
  }
  const std::vector<int> assigned = assignVoices(p.voiceIds, std::move(candidates), kEngineVoices);
  for (size_t i = 0; i < p.engines.size(); i++) {
    const int id = assigned[i];
    const auto it = std::find_if(mix.engines.begin(), mix.engines.end(), [id](const EngineVoice& e) { return !e.isSafetyCar && e.id == id; });
    p.engines[i].apply(id == kNoVoice || it == mix.engines.end() ? nullptr : &*it, id != kNoVoice && id != p.voiceIds[i]);
  }
  p.voiceIds = assigned;
  p.safetyCar.apply(safetyCar, false);

  const double tau = kAmbienceTauS * p.rate;
  p.wind.to(mix.wind * kWindLevel * engineLevel, tau);
  p.rain.to(mix.rain * kRainLevel, tau);
  p.crowd.to(mix.crowd * kCrowdLevel, tau);
  p.rotor.to(mix.rotor * kRotorLevel, tau);
}

void Synth::render(float* stereo, int frames) {
  Parts& p = *parts_;
  for (int i = 0; i < frames; i++) {
    if (p.untilControl-- == 0) {
      p.updateFilters();
      p.untilControl = kControlStep - 1;
    }
    double left = 0, right = 0;
    for (Engine& e : p.engines) e.addTo(left, right);
    p.safetyCar.addTo(left, right);
    const double level = p.engineLevel.next(), master = p.master.next(), around = p.ambience();
    left = (p.cockpit[0].next(p.busFilter[0].next(left * level)) + around) * master;
    right = (p.cockpit[1].next(p.busFilter[1].next(right * level)) + around) * master;
    p.limiter.apply(left, right);
    stereo[i * 2] = float(left);
    stereo[i * 2 + 1] = float(right);
  }
}

}  // namespace f1
