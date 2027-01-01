#include "replay.hpp"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace f1 {

Replay::Replay(Session s, std::vector<float> f, const std::optional<RaceScenario>& scenario) : session(std::move(s)), frames(std::move(f)) {
  const BufferFormat& format = session.format;
  if (format.numFrames < 1 || format.frameStride() < 1 || frames.size() < size_t(format.numFrames) * size_t(format.frameStride())) {
    throw std::invalid_argument("The replay's frames do not match its description");
  }
  if (format.floatsPerSlot < 8 || format.slotsPerFrame < 1 + int(session.drivers.size())) throw std::invalid_argument("The replay's frames have no room for every driver");
  if (!scenario) return;
  frameIndex = firstFrameAtLap(frames, format, scenario->lap);
  const auto it = std::find_if(session.drivers.begin(), session.drivers.end(), [&](const Driver& d) { return d.code == scenario->driver; });
  if (it != session.drivers.end()) selected = int(it - session.drivers.begin());
}

bool Replay::advance(double dt) {
  if (!isAdvancing()) return false;
  frameIndex += dt * session.format.fps * speed;
  if (frameIndex < session.format.numFrames - 1) return false;
  restart();
  return true;
}

void Replay::skip(double seconds) {
  const double fps = session.format.fps > 0 ? session.format.fps : 12.5;
  frameIndex = clamp(frameIndex + seconds * fps, 0, session.format.numFrames - 1);
  history.clear();
}

void Replay::seek(double share) {
  frameIndex = clamp(share, 0, 1) * (session.format.numFrames - 1);
  history.clear();
}

void Replay::restart() {
  frameIndex = 0;
  history.clear();
}

void Replay::selectDriver(int index) {
  if (index < 0 || index >= int(session.drivers.size())) return;
  selected = index;
  history.clear();
}

double Replay::progress() const { return std::floor(frameIndex) / std::max(1, session.format.numFrames - 1); }

Standing Replay::standingAt(int frame, int driver) const {
  const int slot = driver + 1;
  Standing s;
  s.driver = driver;
  s.isPresent = std::isfinite(window().at(frame, slot, 0));
  s.speedKph = value(frame, slot, 3);
  s.throttle = value(frame, slot, 4);
  s.brake = value(frame, slot, 5);
  const int lapPositionGear = int(roundHalfUp(value(frame, slot, 6))), tyres = int(roundHalfUp(value(frame, slot, 7)));
  const int position = lapPositionGear % 10000 / 100;
  s.position = s.isPresent && position > 0 ? position : 99;
  s.gear = lapPositionGear % 100;
  s.tyreLife = tyres / 1000;
  s.tyre = tyres % 1000 / 100;
  const int drs = tyres % 100 / 10;
  s.drs = drs == 2 ? Standing::Drs::Open : drs == 1 ? Standing::Drs::Available : Standing::Drs::Closed;
  s.isInPit = tyres % 10 == 1;
  return s;
}

RaceMoment Replay::moment() const {
  const int frame = int(clamp(std::floor(frameIndex), 0, session.format.numFrames - 1));
  RaceMoment m;
  m.timeS = value(frame, 0, 0);
  m.leaderLap = std::max(1, int(roundHalfUp(value(frame, 0, 1))));
  switch (int(roundHalfUp(value(frame, 0, 7)))) {
    case 2: m.flag = Flag::Yellow; break;
    case 4: m.flag = Flag::SafetyCar; break;
    case 5: m.flag = Flag::Red; break;
    case 6:
    case 7: m.flag = Flag::VirtualSafetyCar; break;
    default: break;
  }
  for (int i = 0; i < int(session.drivers.size()); i++) m.standings.push_back(standingAt(frame, i));
  std::stable_sort(m.standings.begin(), m.standings.end(), [](const Standing& a, const Standing& b) { return a.position < b.position; });
  return m;
}

void Replay::recordTelemetry(const RaceMoment& moment) {
  const auto it = std::find_if(moment.standings.begin(), moment.standings.end(), [this](const Standing& s) { return s.driver == selected; });
  if (it == moment.standings.end()) return;
  history.push_back({it->speedKph, it->throttle, it->brake});
  if (history.size() > kHistory) history.pop_front();
}

std::vector<const RaceControlMessage*> Replay::messagesUntil(double timeS, size_t most) const {
  std::vector<const RaceControlMessage*> out;
  for (auto it = session.messages.rbegin(); it != session.messages.rend() && out.size() < most; ++it) {
    if (it->time <= timeS) out.push_back(&*it);
  }
  return out;
}

std::string formatRaceClock(double seconds) {
  const int s = std::max(0, int(std::floor(numberOrZero(seconds))));
  char text[32];
  std::snprintf(text, sizeof text, "%02d:%02d:%02d", s / 3600, s % 3600 / 60, s % 60);
  return text;
}

}  // namespace f1
