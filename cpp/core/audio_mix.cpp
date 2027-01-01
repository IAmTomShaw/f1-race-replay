#include "audio_mix.hpp"

#include <iterator>
#include <map>
#include <set>

namespace f1 {
namespace {

using Mic = Soundscape::Mic;

const std::map<std::string, Soundscape> kSoundscapes{
    {"orbit", {"Trackside mic", Mic::Focus, false, false, 1, 30, 0.15, 1, 0, 1, 0.8, 0, 18000}},
    {"chase", {"Chase cam", Mic::Camera, true, false, 0.9, 14, 0, 1, 0.35, 0.8, 1, 0, 18000}},
    {"detail", {"Car detail", Mic::Car, true, false, 1, 10, 0, 1, 0.2, 0.25, 0.8, 0, 18000}},
    {"onboard", {"Cockpit", Mic::Car, true, true, 1, 10, 0, 1.4, 1, 0.4, 0.9, 0, 18000}},
    {"heli", {"TV helicopter", Mic::Focus, true, false, 0.75, 60, 0, 1, 0, 0.5, 0.5, 0.5, 9000}},
    {"top", {"Pit wall", Mic::Focus, false, false, 0.3, 150, 0.15, 1, 0, 0.3, 0.4, 0, 1400}},
};
// Without a 3D view there are no positions, so only the selected car plays
constexpr Soundscape kEngineOnly{"Onboard engine", Mic::Car, true, true, 1, 10, 0, 1, 0.6, 0, 0, 0, 18000};

constexpr double kSpeedOfSound = 343;
constexpr double kIdleRpm = 4200, kShiftRpm = 11800, kLimitRpm = 12000;
constexpr double kGearTopKph[] = {95, 135, 165, 195, 228, 260, 292, 340};
constexpr double kPanWidth = 0.9;
constexpr double kHeldVoiceBonus = 1.25;  // stops voices hopping between equally loud cars
constexpr double kMinAudibleGain = 0.002;
constexpr double kCrowdRefM = 60, kCrowdExcitementM = 180, kCrowdFullCars = 4;

double finiteOr(double v, double fallback) { return std::isfinite(v) ? v : fallback; }
double throttleShare(double throttle) { return clamp01(finiteOr(throttle, 0) / 100); }
double throttleGain(double share) { return 0.55 + 0.45 * share; }
double throttleCutoff(double share) { return 1600 + 12400 * share; }
double airCutoff(double d, double ref) { return 600 + 15400 / (1 + d / (ref * 3)); }

Vec3 velocityOf(const SoundCar& car) {
  return car.forward ? *car.forward * (std::max(0.0, finiteOr(car.speedKph, 0)) / 3.6) : Vec3{};
}

struct Listener {
  Vec3 pos, velocity, right;
  double ref, rolloff;
};

EngineVoice spatialVoice(int id, bool isSafetyCar, double frequency, double share, const SoundCar& car,
                         const Listener& mic) {
  const double d = distance(*car.pos, mic.pos);
  return {id,
          isSafetyCar,
          frequency * dopplerFactor(*car.pos, velocityOf(car), mic.pos, mic.velocity),
          distanceGain(d, mic.ref, mic.rolloff) * throttleGain(share),
          stereoPan(*car.pos, mic.pos, mic.right),
          std::min(throttleCutoff(share), airCutoff(d, mic.ref)),
          share};
}

struct Crowd {
  double proximity = 0, excitement = 0;  // both 0 to 1
};

/** How close the nearest grandstand is, and how much the cars there excite it. */
Crowd crowdNear(const std::vector<Vec3>& stands, Vec3 mic, const std::vector<SoundCar>& cars) {
  if (stands.empty()) return {};
  const Vec3 nearest = *std::min_element(stands.begin(), stands.end(),
                                         [&](Vec3 a, Vec3 b) { return distance(a, mic) < distance(b, mic); });
  const double passing = double(std::count_if(cars.begin(), cars.end(), [&](const SoundCar& c) {
    return c.pos && distance(*c.pos, nearest) < kCrowdExcitementM;
  }));
  return {kCrowdRefM / (kCrowdRefM + distance(nearest, mic)), std::min(1.0, passing / kCrowdFullCars)};
}

}  // namespace

const Soundscape& soundscape(const std::string& mode) {
  const auto it = kSoundscapes.find(mode);
  return it == kSoundscapes.end() ? kSoundscapes.at("orbit") : it->second;
}

double engineRpm(double speedKph, double gear) {
  const int g = int(roundHalfUp(finiteOr(gear, 0)));
  if (g < 1) return kIdleRpm;
  return clamp(std::max(0.0, finiteOr(speedKph, 0)) / kGearTopKph[std::min(g, 8) - 1] * kShiftRpm, kIdleRpm, kLimitRpm);
}

double safetyCarRpm(double speedKph) { return clamp(1500 + std::max(0.0, finiteOr(speedKph, 0)) * 28, 900, 7000); }

double firingFrequency(double rpm, int cylinders) { return (rpm / 60) * (cylinders / 2.0); }

double dopplerFactor(Vec3 source, Vec3 sourceVelocity, Vec3 listener, Vec3 listenerVelocity) {
  const double d = distance(source, listener);
  if (d < 1e-6) return 1;
  const Vec3 towards = (listener - source) * (1 / d);
  return clamp((kSpeedOfSound - dot(listenerVelocity, towards)) / (kSpeedOfSound - dot(sourceVelocity, towards)), 0.5, 2);
}

double distanceGain(double d, double ref, double rolloff) {
  return d <= ref ? 1 : ref / (ref + rolloff * (d - ref));
}

double stereoPan(Vec3 source, Vec3 listener, Vec3 right) {
  const double dx = source.x - listener.x, dz = source.z - listener.z;
  const double len = std::hypot(dx, dz), rightLen = std::hypot(right.x, right.z);
  if (len < 1e-6 || rightLen < 1e-6) return 0;
  return clamp((dx * right.x + dz * right.z) / (len * rightLen), -1, 1) * kPanWidth;
}

double volumeGain(double percent) {
  const double share = clamp(finiteOr(percent, kDefaultVolumePercent), 0, 100) / 100;
  return 2.5 * share * share;
}

double engineBusLevel(bool isPlaying, double playbackSpeed) {
  return isPlaying ? clamp01(1 - (finiteOr(playbackSpeed, 1) - 2) / (8 - 2)) : 0;
}

std::vector<int> assignVoices(const std::vector<int>& previous, std::vector<VoiceCandidate> candidates, int slots) {
  const std::set<int> held(previous.begin(), previous.end());
  std::erase_if(candidates, [](const VoiceCandidate& c) { return !(c.score > kMinAudibleGain); });
  for (VoiceCandidate& c : candidates) c.score *= held.contains(c.id) ? kHeldVoiceBonus : 1;
  std::stable_sort(candidates.begin(), candidates.end(), [](auto& a, auto& b) { return a.score > b.score; });
  if (int(candidates.size()) > slots) candidates.resize(slots);

  std::set<int> chosen;
  for (const VoiceCandidate& c : candidates) chosen.insert(c.id);
  std::vector<int> voices(slots, kNoVoice);
  for (int i = 0; i < slots && i < int(previous.size()); i++) {
    if (chosen.contains(previous[i])) voices[i] = previous[i];
  }
  const std::set<int> kept(voices.begin(), voices.end());
  auto next = candidates.begin();
  for (int& voice : voices) {
    if (voice != kNoVoice) continue;
    while (next != candidates.end() && kept.contains(next->id)) ++next;
    if (next == candidates.end()) break;
    voice = (next++)->id;
  }
  return voices;
}

SoundMix mixSoundscape(const SoundSnapshot& snap) {
  const bool has3d = snap.camera && snap.focus && snap.right;
  const Soundscape& scape = has3d ? soundscape(snap.mode) : kEngineOnly;
  std::vector<SoundCar> running;
  const bool solo = snap.mode == "detail";
  std::copy_if(snap.cars.begin(), snap.cars.end(), std::back_inserter(running), [&](const SoundCar& c) {
    return c.isPresent && (!solo || c.id == snap.selected);
  });
  const auto heroIt = std::find_if(running.begin(), running.end(), [&](auto& c) { return c.id == snap.selected; });
  const SoundCar* hero = heroIt == running.end() ? nullptr : &*heroIt;

  Listener mic{};
  mic.velocity = scape.followsCar && hero ? velocityOf(*hero) : Vec3{};
  mic.rolloff = scape.rolloff;
  mic.ref = scape.refDistance;
  if (has3d) {
    mic.pos = scape.mic == Mic::Focus ? *snap.focus : scape.mic == Mic::Car && hero && hero->pos ? *hero->pos : *snap.camera;
    mic.right = *snap.right;
    mic.ref += scape.refPerCameraMetre * distance(*snap.camera, *snap.focus);
  }

  SoundMix mix;
  mix.label = scape.label;
  mix.isCockpit = scape.isCockpit;
  mix.busCutoff = scape.busCutoff;
  for (const SoundCar& car : running) {
    const double frequency = firingFrequency(engineRpm(car.speedKph, car.gear), 6);
    const double share = throttleShare(car.throttle);
    if (scape.isCockpit && &car == hero) {
      mix.engines.push_back({car.id, false, frequency, throttleGain(share), 0, throttleCutoff(share), share});
    } else if (has3d && car.pos) {
      mix.engines.push_back(spatialVoice(car.id, false, frequency, share, car, mic));
    }
  }
  if (!solo && has3d && snap.safetyCar && snap.safetyCar->pos) {
    const double frequency = firingFrequency(safetyCarRpm(snap.safetyCar->speedKph), 8);
    mix.engines.push_back(spatialVoice(kSafetyCarId, true, frequency, 0.6, *snap.safetyCar, mic));
  }
  for (EngineVoice& engine : mix.engines) engine.gain *= scape.engineLevel;
  std::stable_sort(mix.engines.begin(), mix.engines.end(), [](auto& a, auto& b) { return a.gain > b.gain; });

  const double heroSpeed = hero ? std::max(0.0, finiteOr(hero->speedKph, 0)) : 0;
  mix.wind = scape.wind * std::min(1.0, std::pow(heroSpeed / 330, 2));
  mix.rain = scape.rain * clamp01(finiteOr(snap.rain, 0));
  const Crowd crowd = has3d ? crowdNear(snap.stands, mic.pos, running) : Crowd{};
  mix.crowd = scape.crowd * crowd.proximity * (0.45 + 0.55 * crowd.excitement);
  mix.cheer = scape.crowd * crowd.proximity * crowd.excitement;
  mix.rotor = scape.rotor;
  return mix;
}

}  // namespace f1
