#pragma once
#include <array>
#include <memory>
#include <vector>

#include "audio_mix.hpp"
#include "sound_bank.hpp"

namespace f1 {

/**
 * Plays the replay's sound from real recordings: engine loops played faster or slower to follow
 * the revs, and wind, rain, crowd and helicopter. The same recipe as src/web/static/race-audio.js.
 *
 * Not thread safe: the caller keeps setMix() and render() apart.
 */
class SoundPlayer {
 public:
  SoundPlayer(double sampleRate, SoundBank bank);
  ~SoundPlayer();
  SoundPlayer(const SoundPlayer&) = delete;
  SoundPlayer& operator=(const SoundPlayer&) = delete;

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
