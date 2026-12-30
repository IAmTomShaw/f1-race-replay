#pragma once
#include <SDL3/SDL_audio.h>

#include <memory>

#include "sound_player.hpp"

namespace f1::native {

/** Plays the replay's sound through the computer's speakers. Off until it is switched on. */
class AudioOutput {
 public:
  /** @param soundFolder where the recordings are; they are read when sound is first switched on */
  explicit AudioOutput(std::string soundFolder) : soundFolder_(std::move(soundFolder)) {}

  /** Throws std::runtime_error when there is no sound device or a recording is missing. */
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

  std::string soundFolder_;
  // The callback uses the player, so it has to outlive the stream
  std::unique_ptr<SoundPlayer> player_;
  std::vector<float> block_;
  std::unique_ptr<SDL_AudioStream, CloseStream> stream_;
  double volume_ = kDefaultVolumePercent;
  std::atomic<double> loudness_ = 0;
  bool isEnabled_ = false, isHidden_ = false;
};

}  // namespace f1::native
