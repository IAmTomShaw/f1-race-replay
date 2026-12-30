#include "sound_player.hpp"

#include "dsp.hpp"

namespace f1 {

using dsp::Biquad;
using dsp::FilterType;
using dsp::Glide;
using dsp::LoopReader;

namespace {

constexpr int kEngineVoices = 6;
constexpr int kControlStep = 32;  // samples between changes to a filter
constexpr double kPitchTauS = 0.03, kLevelTauS = 0.06, kAmbienceTauS = 0.3, kDipTauS = 0.01;
constexpr double kSwitchGapS = 0.04;  // a voice moving to another car dips out for this long
constexpr double kF1Level = 1, kSafetyCarLevel = 1, kCockpitLowBoostDb = 7;
constexpr double kWindLevel = 0.6, kRainLevel = 0.75, kCrowdLevel = 0.3, kCheerLevel = 0.3, kRotorLevel = 0.3;

/** One engine: its loops, faded by the note to play, through a filter and a stereo position. */
class Engine {
 public:
  /** @param loops must outlive this @param startShare where in the loops to begin, 0 to 1 */
  Engine(double rate, const std::vector<EngineLoop>& loops, double fullLevel, double startShare) : rate_(rate), loops_(loops), fullLevel_(fullLevel), fades_(loops.size()), filter_(FilterType::LowPass, rate, 350) {
    for (const EngineLoop& loop : loops) readers_.emplace_back(loop.recording, rate, startShare);
  }

  /** @param voice null for silence @param isSwitched true when the voice moves to another car */
  void apply(const EngineVoice* voice, bool isSwitched) {
    if (!voice) {
      level_.to(0, kLevelTauS * rate_);
      gap_ = 0;
      return;
    }
    const double level = voice->gain * fullLevel_;
    if (isSwitched) {
      // Dip out, retune while silent, then come back in on the new car
      level_.to(0, kDipTauS * rate_);
      gap_ = int(kSwitchGapS * rate_);
    }
    if (gap_ > 0) {
      frequencyAfterGap_ = voice->frequency;
      levelAfterGap_ = level;
    } else {
      const std::vector<double> weights = loopWeights(loops_, voice->frequency);
      frequency_.to(voice->frequency, kPitchTauS * rate_);
      for (size_t i = 0; i < fades_.size(); i++) fades_[i].to(weights[i], kPitchTauS * rate_);
      level_.to(level, kLevelTauS * rate_);
    }
    cutoff_.to(voice->cutoff, kLevelTauS * rate_ / kControlStep);
    pan_.to(voice->pan, kLevelTauS * rate_ / kControlStep);
  }

  void updateFilter() {
    filter_.set(cutoff_.next());
    const double angle = (clamp(pan_.next(), -1, 1) + 1) * kPi / 4;
    left_ = std::cos(angle);
    right_ = std::sin(angle);
  }

  void addTo(double& left, double& right) {
    if (gap_ > 0 && --gap_ == 0) retune();
    const double frequency = frequency_.next();
    double sum = 0;
    for (size_t i = 0; i < readers_.size(); i++) sum += readers_[i].next(frequency / loops_[i].hz) * fades_[i].next();
    const double out = filter_.next(sum) * level_.next();
    left += out * left_;
    right += out * right_;
  }

 private:
  void retune() {
    const std::vector<double> weights = loopWeights(loops_, frequencyAfterGap_);
    frequency_.jump(frequencyAfterGap_);
    for (size_t i = 0; i < fades_.size(); i++) fades_[i].jump(weights[i]);
    level_.to(levelAfterGap_, kLevelTauS * rate_);
  }

  double rate_;
  const std::vector<EngineLoop>& loops_;
  double fullLevel_;
  std::vector<LoopReader> readers_;
  std::vector<Glide> fades_;
  Biquad filter_;
  Glide frequency_{440}, level_, cutoff_{350}, pan_;
  int gap_ = 0;
  double frequencyAfterGap_ = 440, levelAfterGap_ = 0, left_ = 0.7071, right_ = 0.7071;
};

/** A background recording, played twice half a loop apart so that it sounds wide. */
class Surround {
 public:
  Surround(const Recording& recording, double rate) : left_(recording, rate, 0), right_(recording, rate, 0.5) {}
  void to(double level, double samples) { level_.to(level, samples); }
  void addTo(double& left, double& right) {
    const double level = level_.next();
    left += left_.next() * level;
    right += right_.next() * level;
  }

 private:
  LoopReader left_, right_;
  Glide level_;
};

/** Holds peaks under full scale, however far the volume is pushed. */
class Limiter {
 public:
  explicit Limiter(double rate) : attack_(1 - std::exp(-1 / (0.0005 * rate))), release_(1 - std::exp(-1 / (0.2 * rate))) {}

  void apply(double& left, double& right) {
    const double peak = std::max(std::abs(left), std::abs(right));
    envelope_ += (peak - envelope_) * (peak > envelope_ ? attack_ : release_);
    const double gain = kMakeUp * reduction(20 * std::log10(std::max(1e-6, envelope_)));
    left = softCeiling(left * gain);
    right = softCeiling(right * gain);
  }

 private:
  static constexpr double kThresholdDb = -9, kKneeDb = 3, kRatio = 20;
  static constexpr double kMakeUp = 1.7;  // what Web Audio's compressor adds for these settings
  static constexpr double kSoftFrom = 0.8;

  /** Rounds off the peaks that are too short for the limiter, instead of cutting them. */
  static double softCeiling(double v) {
    const double over = std::abs(v) - kSoftFrom;
    return over <= 0 ? v : std::copysign(kSoftFrom + (1 - kSoftFrom) * std::tanh(over / (1 - kSoftFrom)), v);
  }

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

struct SoundPlayer::Parts {
  Parts(double sampleRate, SoundBank recordings)
      : rate(sampleRate), bank(std::move(recordings)), safetyCar(rate, bank.safetyCar, kSafetyCarLevel, 0), busFilter{Biquad(FilterType::LowPass, rate, 18000), Biquad(FilterType::LowPass, rate, 18000)}, cockpit{Biquad(FilterType::LowShelf, rate, 220), Biquad(FilterType::LowShelf, rate, 220)}, wind(bank.wind, rate), rain(bank.rain, rate), crowd(bank.crowd, rate), cheer(bank.cheer, rate), rotor(bank.rotor, rate), limiter(rate) {
    // Each voice starts somewhere else in the loops, so that two cars never sound as one
    for (int i = 0; i < kEngineVoices; i++) engines.emplace_back(rate, bank.f1, kF1Level, double(i) / kEngineVoices);
  }

  void updateFilters() {
    for (Engine& e : engines) e.updateFilter();
    safetyCar.updateFilter();
    const double cutoff = busCutoff.next(), boost = lowBoost.next();
    for (Biquad& f : busFilter) f.set(cutoff);
    for (Biquad& f : cockpit) f.set(220, boost);
  }

  double rate;
  SoundBank bank;  // everything below reads from it
  std::vector<Engine> engines;
  Engine safetyCar;
  std::vector<int> voiceIds = std::vector<int>(kEngineVoices, kNoVoice);
  std::array<Biquad, 2> busFilter, cockpit;
  Surround wind, rain, crowd, cheer, rotor;
  Glide master, engineLevel{1}, busCutoff{18000}, lowBoost;
  Limiter limiter;
  int untilControl = 0;
};

SoundPlayer::SoundPlayer(double sampleRate, SoundBank bank) : parts_(std::make_unique<Parts>(sampleRate, std::move(bank))) {}
SoundPlayer::~SoundPlayer() = default;

void SoundPlayer::setMasterGain(double gain) { parts_->master.to(gain, 0.06 * parts_->rate); }

void SoundPlayer::setMix(const SoundMix& mix, double engineLevel) {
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
  p.wind.to(mix.wind * kWindLevel * engineLevel, tau);  // it comes from driving, so it stops with the engines
  p.rain.to(mix.rain * kRainLevel, tau);
  p.crowd.to(mix.crowd * kCrowdLevel, tau);
  p.cheer.to(mix.cheer * kCheerLevel, tau);
  p.rotor.to(mix.rotor * kRotorLevel, tau);
}

void SoundPlayer::render(float* stereo, int frames) {
  Parts& p = *parts_;
  for (int i = 0; i < frames; i++) {
    if (p.untilControl-- == 0) {
      p.updateFilters();
      p.untilControl = kControlStep - 1;
    }
    double left = 0, right = 0;
    for (Engine& e : p.engines) e.addTo(left, right);
    p.safetyCar.addTo(left, right);
    const double level = p.engineLevel.next(), master = p.master.next();
    left = p.cockpit[0].next(p.busFilter[0].next(left * level));
    right = p.cockpit[1].next(p.busFilter[1].next(right * level));
    for (Surround* around : {&p.wind, &p.rain, &p.crowd, &p.cheer, &p.rotor}) around->addTo(left, right);
    left *= master;
    right *= master;
    p.limiter.apply(left, right);
    stereo[i * 2] = float(left);
    stereo[i * 2 + 1] = float(right);
  }
}

}  // namespace f1
