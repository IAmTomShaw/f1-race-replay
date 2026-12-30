// Checks playback, the timing tower's numbers and the synthesiser. Usage: player_test <fixtures.json>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>

#include "replay.hpp"
#include "synth.hpp"

using nlohmann::json;
using namespace f1;

namespace {

int failures = 0;

void check(const std::string& name, bool isOk, const std::string& detail = "") {
  if (!isOk) failures++;
  std::cout << (isOk ? "ok   " : "FAIL ") << name << (isOk || detail.empty() ? "" : ": " + detail) << "\n";
}

constexpr int kFrames = 1000, kSlots = 4, kFields = 8;
constexpr double kRate = 48000;

Session makeSession() {
  Session s;
  s.format = {kFields, kSlots, kFrames, 10};
  s.drivers = {{"AAA", "1", "", "", ""}, {"BBB", "2", "", "", ""}, {"CCC", "3", "", "", ""}};
  s.messages = {{5, "", "first", ""}, {20, "", "second", ""}, {90, "", "third", ""}};
  return s;
}

/** AAA is third on lap 2, BBB leads with DRS open, CCC has retired. */
std::vector<float> makeFrames() {
  std::vector<float> out;
  for (int f = 0; f < kFrames; f++) {
    const float lap = f < 400 ? 1 : 2, status = f < 500 ? 1 : 4;
    for (const std::vector<float>& slot : std::vector<std::vector<float>>{
             {f / 10.f, lap, 0, 0, 0, 0, 0, status},
             {1, 2, 3, 250.5f, 80, 0, lap * 10000 + 307, 12 * 1000 + 100 + 1},
             {1, 2, 3, 310, 100, 5, lap * 10000 + 108, 3 * 1000 + 200 + 20},
             {NAN, NAN, NAN, 0, 0, 0, 0, 0}}) out.insert(out.end(), slot.begin(), slot.end());
  }
  return out;
}

void checkStandings() {
  Replay replay(makeSession(), makeFrames(), std::nullopt);
  replay.frameIndex = 450.7;
  const RaceMoment m = replay.moment();
  check("clock, lap and flag", m.timeS == 45 && m.leaderLap == 2 && m.flag == Flag::Green);
  const Standing first = m.standings.at(0), second = m.standings.at(1), third = m.standings.at(2);
  check("race order", first.driver == 1 && second.driver == 0 && third.driver == 2);
  check("leader's numbers", first.speedKph == 310 && first.brake == 5 && first.gear == 8 && first.tyre == 2 && first.tyreLife == 3 && first.drs == Standing::Drs::Open && !first.isInPit);
  check("car in the pits", second.position == 3 && second.gear == 7 && second.tyre == 1 && second.tyreLife == 12 && second.isInPit);
  check("retired car", !third.isRunning() && third.position == 99);
  replay.frameIndex = 600;
  check("safety car flag", replay.moment().flag == Flag::SafetyCar);
  check("race control messages, newest first", replay.messagesUntil(50, 4).size() == 2 && replay.messagesUntil(50, 1).at(0)->message == "second");
  check("race clock", formatRaceClock(3725.9) == "01:02:05" && formatRaceClock(-3) == "00:00:00");
}

void checkPlayback() {
  Replay replay(makeSession(), makeFrames(), RaceScenario{"", "BBB", 2});
  check("scenario opens at its lap and driver", replay.frameIndex == 400 && replay.selected == 1);
  replay.speed = 4;
  replay.advance(0.5);
  check("speed", replay.frameIndex == 420);
  replay.isScrubbing = true;
  replay.advance(0.5);
  check("waits while the timeline is dragged", replay.frameIndex == 420);
  replay.isScrubbing = false;
  replay.skip(-5);
  check("skip", replay.frameIndex == 370);
  replay.skip(-1000);
  check("skip stops at the start", replay.frameIndex == 0);
  replay.seek(2);
  check("seek stops at the end", replay.frameIndex == kFrames - 1 && replay.progress() == 1);
  check("starts again after the end", replay.advance(1) && replay.frameIndex == 0);
  for (size_t i = 0; i < 2 * Replay::kHistory; i++) replay.recordTelemetry(replay.moment());
  check("graph keeps its length", replay.history.size() == Replay::kHistory);
  replay.selectDriver(0);
  check("graph starts afresh for another driver", replay.history.empty());
  bool isRefused = false;
  try {
    Replay(makeSession(), std::vector<float>(10), std::nullopt);
  } catch (const std::invalid_argument&) {
    isRefused = true;
  }
  check("refuses frames that do not match", isRefused);
}

void checkScenarios(const json& cases) {
  const bool isSame = std::all_of(cases.begin(), cases.end(), [](const json& c) {
    const auto got = scenarioForSession(c["year"], c["round"], c["type"]);
    const json& want = c["output"];
    return got ? !want.is_null() && got->name == want["name"].get<std::string>() && got->driver == want["driver"].get<std::string>() && got->lap == want["lap"].get<int>() : want.is_null();
  });
  check("race scenarios match the page's", isSame && cases.size() == 216);
}

SoundMix engineMix(double frequency, double pan = 0) {
  SoundMix mix;
  mix.engines = {{.id = 0, .isSafetyCar = false, .frequency = frequency, .gain = 0.3, .pan = pan, .cutoff = 6000, .throttle = 1}};
  mix.busCutoff = 20000;
  return mix;
}

std::vector<float> render(Synth& synth, double seconds) {
  std::vector<float> out(size_t(seconds * kRate) * 2);
  constexpr size_t kBlock = 512;
  for (size_t i = 0; i < out.size(); i += kBlock * 2) synth.render(&out[i], int(std::min(kBlock, (out.size() - i) / 2)));
  return out;
}

double loudness(const std::vector<float>& stereo, size_t channel) {
  double sum = 0;
  for (size_t i = channel; i < stereo.size(); i += 2) sum += double(stereo[i]) * stereo[i];
  return std::sqrt(sum / (double(stereo.size()) / 2));
}

/** How strongly one frequency is present (Goertzel). */
double strength(const std::vector<float>& stereo, double frequency) {
  double re = 0, im = 0;
  for (size_t i = 0; i < stereo.size(); i += 2) {
    const double angle = 2 * kPi * frequency * double(i / 2) / kRate;
    re += stereo[i] * std::cos(angle);
    im += stereo[i] * std::sin(angle);
  }
  return std::hypot(re, im) / double(stereo.size());
}

void checkSynth() {
  Synth synth(kRate);
  synth.setMasterGain(0.5);
  check("silent without a mix", loudness(render(synth, 0.2), 0) < 1e-4);
  synth.setMix(engineMix(400), 1);
  render(synth, 1);
  const std::vector<float> engine = render(synth, 0.5);
  check("engine plays at its pitch", strength(engine, 400) > 8 * strength(engine, 470), std::to_string(strength(engine, 400)) + " " + std::to_string(strength(engine, 470)));
  synth.setMix(engineMix(400, -1), 1);
  render(synth, 1);
  const std::vector<float> left = render(synth, 0.5);
  check("engine on the left", loudness(left, 0) > 3 * loudness(left, 1), std::to_string(loudness(left, 0)) + " " + std::to_string(loudness(left, 1)));
  SoundMix loud = engineMix(300);
  loud.engines[0].gain = 50;
  loud.wind = loud.rain = loud.crowd = loud.rotor = 20;
  synth.setMasterGain(1);
  synth.setMix(loud, 1);
  const std::vector<float> peaks = render(synth, 1);
  check("never clips", std::all_of(peaks.begin(), peaks.end(), [](float v) { return std::isfinite(v) && std::abs(v) <= 1; }));
  synth.setMasterGain(0);
  render(synth, 2);
  check("fades to silence", loudness(render(synth, 0.2), 0) < 1e-3);
}

}  // namespace

int main(int count, char** arguments) {
  if (count < 2) return std::cerr << "usage: player_test <fixtures.json>\n", 2;
  std::ifstream file(arguments[1]);
  const json fixtures = json::parse(file);
  checkStandings();
  checkPlayback();
  checkScenarios(fixtures["scenarios"]);
  checkSynth();
  std::cout << failures << " failures\n";
  return failures ? 1 : 0;
}
