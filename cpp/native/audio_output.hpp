#pragma once
#include <SDL3/SDL_audio.h>

#include <memory>

#include "synth.hpp"

namespace f1::native {

/** Plays the synthesiser through the computer's speakers. Off until it is switched on. */
class AudioOutput {
 public:
  /** Throws std::runtime_error when there is no sound device. */
  void setEnabled(bool isEnabled);
  bool isEnabled() const { return isEnabled_; }
  /** @param percent 0 to 100 */
  void setVolume(double percent);
  /** Stops working while the window is hidden, since the replay stops too. */
  void setHidden(bool isHidden);
  void setMix(const SoundMix& mix, double engineLevel);
  /** Loudness of the last moments, 0 to 1. */
  double loudness() const { return loudness_; }

 private:
  struct CloseStream {
    void operator()(SDL_AudioStream* stream) const { SDL_DestroyAudioStream(stream); }
  };
  static void SDLCALL fill(void* self, SDL_AudioStream* stream, int needed, int total);
  void open();
  void applyGain();

  // The callback uses the synthesiser, so it has to outlive the stream
  std::unique_ptr<Synth> synth_;
  std::vector<float> block_;
  std::unique_ptr<SDL_AudioStream, CloseStream> stream_;
  double volume_ = kDefaultVolumePercent;
  std::atomic<double> loudness_ = 0;
  bool isEnabled_ = false, isHidden_ = false;
};

}  // namespace f1::native
