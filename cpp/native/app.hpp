#pragma once
#include <optional>

#include "audio_output.hpp"
#include "replay.hpp"
#include "replay_scene.hpp"
#include "replay_service.hpp"

namespace f1::native {

/** What the pickers in the top bar show. */
struct RacePicker {
  std::vector<int> years;
  std::vector<std::string> circuits;
  std::vector<RaceEvent> events;
  std::string note = "Loading schedule...";  // instead of events
  int year = 0, round = 0;
  std::string sessionType = "R";
};

/** The replay behind the window: loads races, runs the clock, moves the scene and the sound. */
class App {
 public:
  App(const std::string& serverUrl, std::span<const uint8_t> carModel, std::string soundFolder, std::string settingsPath);
  ~App();
  App(const App&) = delete;
  App& operator=(const App&) = delete;

  /** Draws the scene for this moment into the window. */
  void update(double dt);
  void resize(double width, double height, double pixelRatio) { scene_.resize(width, height, pixelRatio); }
  void setHidden(bool isHidden) { audio_.setHidden(isHidden); }

  // Playback
  void togglePlay();
  void restart();
  void skip(double seconds);
  void seek(double share);
  void selectDriver(int index);

  // View
  void setCamera(CameraMode mode) { scene_.setCameraMode(mode); }
  void nextCamera();
  void toggle(Feature feature) { scene_.setFeature(feature, !scene_.hasFeature(feature)); }
  void setElevationScale(double scale);
  void setCarScale(double scale);

  // Sound
  void setSoundEnabled(bool isEnabled);
  void setVolume(double percent, bool isFinal);

  // Races
  void chooseYear(int year);
  void loadChosen();
  void loadDemo() { load({}); }
  void loadCircuit(const std::string& id) { load({.circuit = id}); }
  void signIn(const std::string& username, const std::string& password);

  ReplayScene& scene() { return scene_; }
  Replay* replay() { return replay_ ? &*replay_ : nullptr; }
  const RaceMoment& moment() const { return moment_; }
  const WeatherSample* weather() const { return weather_ ? &*weather_ : nullptr; }
  const ReplayService& service() const { return service_; }
  const AudioOutput& audio() const { return audio_; }
  bool isLoading() const { return loading_.valid(); }
  bool isSigningIn() const { return signingIn_.valid(); }

  RacePicker picker;
  std::string title = "Loading the demo...";
  std::string loadingTitle;  // empty while the demo loads, which needs no dialog
  std::string problem;       // shown in a dialog until it is cleared
  std::string soundLabel, signInProblem;
  SignIn account;
  double elevationScale = 2, carScale = 2.2, volume = kDefaultVolumePercent;

 private:
  void load(const RaceChoice& choice);
  void collectAnswers();
  void show(LoadedReplay loaded);
  void refresh(bool isForced);
  void updateSound(double dt);
  void readSettings();
  void saveSettings() const;

  ReplayService service_;
  ReplayScene scene_;
  AudioOutput audio_;
  std::optional<Replay> replay_;
  RaceMoment moment_;
  std::optional<WeatherSample> weather_;
  std::string settingsPath_, chosenName_;
  double sinceRefresh_ = 0, sinceMix_ = 0;

  std::future<ServerStatus> status_;
  std::future<std::vector<RaceEvent>> schedule_;
  std::vector<std::future<std::vector<RaceEvent>>> oldSchedules_;  // dropping one early would block until it is done
  std::future<LoadedReplay> loading_;
  std::future<SignIn> signingIn_;
};

}  // namespace f1::native
