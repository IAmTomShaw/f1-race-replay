#pragma once
#include <array>
#include <memory>
#include <vector>

#include "audio_mix.hpp"

namespace f1 {

/**
 * Makes the replay's sound, with no recordings: engines are tuned oscillators shaped by a soft
 * clipper and a filter that opens with the throttle; wind, rain, crowd and helicopter rotor are
 * filtered noise. The same recipe as src/web/static/race-audio.js.
 *
 * Not thread safe: the caller keeps setMix() and render() apart.
 */
class Synth {
 public:
  explicit Synth(double sampleRate);
  ~Synth();
  Synth(const Synth&) = delete;
  Synth& operator=(const Synth&) = delete;

  /** What to play from now on. Levels and pitches glide there. */
  void setMix(const SoundMix& mix, double engineLevel);
  /** Overall loudness; 0 fades to silence. */
  void setMasterGain(double gain);
  /** Fills interleaved left and right samples. */
  void render(float* stereo, int frames);

 private:
  struct Parts;
  std::unique_ptr<Parts> parts_;
};

}  // namespace f1
