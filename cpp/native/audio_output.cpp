#include "audio_output.hpp"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_init.h>

#include <cmath>
#include <stdexcept>
#include <string>

namespace f1::native {

namespace {

constexpr int kSampleRate = 48000;
constexpr int kBytesPerFrame = 2 * sizeof(float);

/** Keeps the callback out while the player changes. */
class StreamLock {
 public:
  explicit StreamLock(SDL_AudioStream* stream) : stream_(stream) { SDL_LockAudioStream(stream_); }
  ~StreamLock() { SDL_UnlockAudioStream(stream_); }
  StreamLock(const StreamLock&) = delete;
  StreamLock& operator=(const StreamLock&) = delete;

 private:
  SDL_AudioStream* stream_;
};

}  // namespace

void SDLCALL AudioOutput::fill(void* self, SDL_AudioStream* stream, int needed, int) {
  auto& output = *static_cast<AudioOutput*>(self);
  const int frames = (needed + kBytesPerFrame - 1) / kBytesPerFrame;
  if (frames <= 0) return;
  output.block_.resize(size_t(frames) * 2);
  output.player_->render(output.block_.data(), frames);
  double sum = 0;
  for (const float v : output.block_) sum += v * v;
  output.loudness_ = std::sqrt(sum / double(output.block_.size()));
  SDL_PutAudioStreamData(stream, output.block_.data(), frames * kBytesPerFrame);
}

void AudioOutput::open() {
  if (stream_) return;
  if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) throw std::runtime_error(SDL_GetError());
  player_ = std::make_unique<SoundPlayer>(kSampleRate, loadSoundBank(soundFolder_));
  const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, kSampleRate};
  stream_.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, fill, this));
  if (!stream_) throw std::runtime_error(SDL_GetError());
}

void AudioOutput::applyGain() {
  if (!stream_) return;
  {
    const StreamLock lock(stream_.get());
    player_->setMasterGain(isEnabled_ ? volumeGain(volume_) : 0);
  }
  if (isHidden_) SDL_PauseAudioStreamDevice(stream_.get());
  else SDL_ResumeAudioStreamDevice(stream_.get());
}

void AudioOutput::setEnabled(bool isEnabled) {
  if (isEnabled) open();
  isEnabled_ = isEnabled;
  applyGain();
}

void AudioOutput::setVolume(double percent) {
  volume_ = percent;
  applyGain();
}

void AudioOutput::setHidden(bool isHidden) {
  if (isHidden == isHidden_) return;
  isHidden_ = isHidden;
  applyGain();
}

void AudioOutput::setMix(const SoundMix& mix, double engineLevel) {
  if (!stream_) return;
  const StreamLock lock(stream_.get());
  player_->setMix(mix, engineLevel);
}

}  // namespace f1::native
