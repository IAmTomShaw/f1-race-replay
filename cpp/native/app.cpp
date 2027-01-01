#include "app.hpp"

#include <SDL3/SDL_log.h>

#include <algorithm>
#include <fstream>

#include "sound_snapshot.hpp"

namespace f1::native {

using nlohmann::json;

namespace {

constexpr double kPanelIntervalS = 0.085, kMixIntervalS = 1.0 / 30;

template <typename T>
bool isReady(const std::future<T>& future) {
  return future.valid() && future.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

std::string titleOf(const LoadedReplay& loaded) {
  if (loaded.session.hasCircuitCSV) return loaded.session.circuitName + " • Simulation";
  if (loaded.isDemo) return "Interactive 3D Showcase";
  const Session& s = loaded.session;
  return std::to_string(s.info.year) + " " + (loaded.scenario ? loaded.scenario->name : s.info.eventName) + " • " + s.label + " (" + s.date + ")";
}

}  // namespace

App::App(const std::string& serverUrl, std::span<const uint8_t> carModel, std::string soundFolder, std::string settingsPath) : service_(serverUrl), audio_(std::move(soundFolder)), settingsPath_(std::move(settingsPath)) {
  readSettings();
  audio_.setVolume(volume);
  if (!carModel.empty()) scene_.setCarModel(carModel);
  status_ = service_.status();
  loadDemo();
}

App::~App() {
  service_.cancel();  // the futures wait for their work when they are destroyed
}

// ---- Settings ----

void App::readSettings() {
  std::ifstream file(settingsPath_);
  if (!file) return;
  const json settings = json::parse(file, nullptr, false);
  if (!settings.is_object() || !settings.contains("volume") || !settings["volume"].is_number()) return;
  volume = clamp(std::round(settings["volume"].get<double>()), 0, 100);
}

void App::saveSettings() const {
  if (settingsPath_.empty()) return;
  std::ofstream file(settingsPath_);
  file << json{{"volume", volume}}.dump(2) << "\n";
  if (!file) SDL_Log("Could not save the volume to %s", settingsPath_.c_str());
}

// ---- Races ----

void App::chooseYear(int year) {
  picker.year = year;
  picker.round = 0;
  picker.events.clear();
  picker.note = "Loading " + std::to_string(year) + " calendar...";
  std::erase_if(oldSchedules_, [](const auto& old) { return isReady(old); });
  if (schedule_.valid()) oldSchedules_.push_back(std::move(schedule_));
  schedule_ = service_.schedule(year);
}

void App::loadChosen() {
  if (picker.year == 0 || picker.round == 0) return;
  load({picker.year, picker.round, picker.sessionType});
}

void App::load(const RaceChoice& choice) {
  if (isLoading()) return;
  const auto scenario = scenarioForSession(choice.year, choice.round, choice.sessionType);
  chosenName_ = choice.round == 0 ? "replay" : scenario ? scenario->name : std::to_string(choice.year) + " Round " + std::to_string(choice.round) + (choice.sessionType == "S" ? " (Sprint)" : " (Race)");
  loadingTitle = choice.round == 0 ? "" : "Loading " + chosenName_ + "...";
  loading_ = service_.load(choice);
}

void App::signIn(const std::string& username, const std::string& password) {
  if (isSigningIn()) return;
  try {
    signingIn_ = service_.signIn(username, password);
    signInProblem = "Signing in to F1TV...";
  } catch (const std::exception& error) {
    signInProblem = error.what();
  }
}

void App::show(LoadedReplay loaded) {
  title = titleOf(loaded);
  if (loaded.scenario) setCamera(CameraMode::Orbit);
  replay_.emplace(std::move(loaded.session), std::move(loaded.frames), loaded.scenario);
  scene_.load(replay_->session);
  selectDriver(replay_->selected);
}

void App::collectAnswers() {
  if (isReady(status_)) try {
      const ServerStatus status = status_.get();
      account = status.signIn;
      picker.years = status.years;
      picker.circuits = status.circuits;
      const bool hasSeason = std::find(status.years.begin(), status.years.end(), status.season) != status.years.end();
      chooseYear(hasSeason ? status.season : status.years.front());
    } catch (const std::exception& error) {
      picker.note = "Schedule unavailable";
      problem = std::string(error.what()) + "\n\nStart the replay server with:  python main.py --web --no-browser";
    }
  if (isReady(schedule_)) try {
      picker.events = schedule_.get();
      picker.note = picker.events.empty() ? "No events found" : "Choose a race";
      const auto first = std::find_if(picker.events.begin(), picker.events.end(), [](const RaceEvent& e) { return !e.isUpcoming; });
      if (first != picker.events.end()) picker.round = first->round;
    } catch (const std::exception&) {
      picker.note = "Schedule unavailable";
    }
  if (isReady(loading_)) try {
      show(loading_.get());
    } catch (const std::exception& error) {
      if (replay_) problem = "Could not load " + chosenName_ + ": " + error.what();
      else title = "Could not load " + chosenName_ + ": " + error.what();
    }
  if (isReady(signingIn_)) try {
      account = signingIn_.get();
      signInProblem.clear();
    } catch (const std::exception& error) {
      signInProblem = error.what();
    }
}

// ---- Playback ----

void App::togglePlay() {
  if (replay_) replay_->isPlaying = !replay_->isPlaying;
}

void App::restart() {
  if (!replay_) return;
  replay_->restart();
  scene_.resetMotion();
}

void App::skip(double seconds) {
  if (!replay_) return;
  replay_->skip(seconds);
  scene_.resetMotion();
}

void App::seek(double share) {
  if (!replay_) return;
  replay_->seek(share);
  scene_.resetMotion();
  refresh(true);
}

void App::selectDriver(int index) {
  if (!replay_) return;
  replay_->selectDriver(index);
  scene_.selectDriver(replay_->selected);
  refresh(true);
}

void App::nextCamera() { setCamera(CameraMode((int(scene_.cameraMode()) + 1) % (int(CameraMode::Detail) + 1))); }

void App::setElevationScale(double scale) {
  elevationScale = scale;
  scene_.setElevationScale(scale);
}

void App::setCarScale(double scale) {
  carScale = scale;
  scene_.setCarScale(scale);
}

// ---- Sound ----

void App::setSoundEnabled(bool isEnabled) {
  try {
    audio_.setEnabled(isEnabled);
    soundLabel = isEnabled ? "Listening: starting…" : "";
  } catch (const std::exception& error) {
    soundLabel = std::string("Sound unavailable: ") + error.what();
  }
}

void App::setVolume(double percent, bool isFinal) {
  volume = clamp(percent, 0, 100);
  audio_.setVolume(volume);
  if (!audio_.isEnabled() && volume > 0) setSoundEnabled(true);
  if (isFinal) saveSettings();
}

void App::updateSound(double dt) {
  sinceMix_ += dt;
  if (!audio_.isEnabled() || sinceMix_ < kMixIntervalS) return;
  sinceMix_ = 0;
  const SoundMix mix = mixSoundscape(soundSnapshot(*replay_, scene_));
  soundLabel = "Listening: " + mix.label;
  audio_.setMix(mix, engineBusLevel(replay_->isAdvancing(), replay_->speed));
}

// ---- Each frame ----

void App::refresh(bool isForced) {
  sinceRefresh_ = 0;
  moment_ = replay_->moment();
  if (replay_->isPlaying || isForced) replay_->recordTelemetry(moment_);
  const WeatherSample* sample = replay_->weatherAt(moment_.timeS);
  weather_ = sample ? std::optional(*sample) : std::nullopt;
  scene_.setWeather(sample);
}

void App::update(double dt) {
  collectAnswers();
  if (!replay_) return;
  if (replay_->advance(dt)) scene_.resetMotion();
  scene_.update(replay_->window(), replay_->frameIndex, dt, replay_->isAdvancing());
  updateSound(dt);
  sinceRefresh_ += dt;
  if (sinceRefresh_ > kPanelIntervalS) refresh(false);
}

}  // namespace f1::native
