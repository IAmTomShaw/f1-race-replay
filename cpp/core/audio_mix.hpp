#pragma once
#include <optional>
#include <string>
#include <vector>

#include "math.hpp"

namespace f1 {

// What the replay should sound like for a camera view: which cars you hear, how loud, from which
// side and at what pitch, plus wind, rain, crowd and rotor. SoundPlayer plays this from recordings.

inline constexpr int kNoVoice = -1;
inline constexpr int kSafetyCarId = 1000;
inline constexpr double kDefaultVolumePercent = 80;

struct Soundscape {
  const char* label;
  enum class Mic { Focus, Camera, Car } mic;
  bool followsCar, isCockpit;
  double engineLevel, refDistance, refPerCameraMetre, rolloff, wind, crowd, rain, rotor, busCutoff;
};

/** Unknown modes sound like the orbit view. */
const Soundscape& soundscape(const std::string& cameraMode);

double engineRpm(double speedKph, double gear);
double safetyCarRpm(double speedKph);
double firingFrequency(double rpm, int cylinders);
double dopplerFactor(Vec3 source, Vec3 sourceVelocity, Vec3 listener, Vec3 listenerVelocity);
double distanceGain(double distance, double refDistance, double rolloff);
double stereoPan(Vec3 source, Vec3 listener, Vec3 right);
double volumeGain(double percent);
/** Silent when paused or fast-forwarding. */
double engineBusLevel(bool isPlaying, double playbackSpeed);

struct VoiceCandidate {
  int id;
  double score;
};

/** Gives the loudest cars a voice each, keeping voices on the cars they already follow. */
std::vector<int> assignVoices(const std::vector<int>& previous, std::vector<VoiceCandidate> candidates, int slots);

struct SoundCar {
  int id = 0;
  bool isPresent = false;
  double speedKph = 0, gear = 0, throttle = 0;
  std::optional<Vec3> pos, forward;
};

struct SoundSnapshot {
  std::string mode;
  int selected = 0;
  std::optional<Vec3> camera, right, focus;
  std::vector<SoundCar> cars;
  std::optional<SoundCar> safetyCar;
  std::vector<Vec3> stands;
  double rain = 0;
};

struct EngineVoice {
  int id;
  bool isSafetyCar;
  double frequency, gain, pan, cutoff, throttle;
};

struct SoundMix {
  std::string label;
  bool isCockpit = false;
  double busCutoff = 18000;
  std::vector<EngineVoice> engines;  // loudest first
  double wind = 0, rain = 0, crowd = 0, cheer = 0, rotor = 0;
};

SoundMix mixSoundscape(const SoundSnapshot& snapshot);

}  // namespace f1
