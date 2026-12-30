// Checks playback, the timing tower's numbers and sound. Usage: player_test <fixtures.json> <sounds>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>

#include "replay.hpp"
#include "sound_player.hpp"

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

std::vector<float> render(SoundPlayer& player, double seconds) {
  std::vector<float> out(size_t(seconds * kRate) * 2);
  constexpr size_t kBlock = 512;
  for (size_t i = 0; i < out.size(); i += kBlock * 2) player.render(&out[i], int(std::min(kBlock, (out.size() - i) / 2)));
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

template <typename Work>
std::string problemWith(Work work) {
  try {
    work();
  } catch (const std::exception& error) {
    return error.what();
  }
  return "";
}

void checkSoundBank(const std::string& folder) {
  const SoundBank bank = loadSoundBank(folder);
  const auto isUsable = [](const Recording& r) { return r.samples.size() > r.rate * 0.8 && std::all_of(r.samples.begin(), r.samples.end(), [](float v) { return std::abs(v) < 0.99; }); };
  bool areUsable = true;
  for (const std::vector<EngineLoop>* loops : {&bank.f1, &bank.safetyCar}) {
    areUsable = areUsable && loops->size() >= 2 && std::is_sorted(loops->begin(), loops->end(), [](const EngineLoop& a, const EngineLoop& b) { return a.hz < b.hz; });
    for (const EngineLoop& loop : *loops) areUsable = areUsable && isUsable(loop.recording);
  }
  for (const Recording* r : {&bank.wind, &bank.rain, &bank.crowd, &bank.cheer, &bank.rotor}) areUsable = areUsable && isUsable(*r);
  check("recordings load", areUsable);
  check("missing recordings are reported", problemWith([] { loadSoundBank("/nowhere"); }).find("/nowhere/sounds.json") != std::string::npos);
  const std::string page = "<!DOCTYPE html><html></html>", cut = std::string("RIFF\0\0\0\0WAVEdata\xff\xff\0\0", 20);
  check("other files are refused", problemWith([&] { parseWav(page); }) == "not a WAV file" && problemWith([&] { parseWav(cut); }) == "the WAV file is cut short");

  double worstPower = 0, worstStep = 0;
  std::vector<double> last = loopWeights(bank.f1, 100);
  for (double hz = 100; hz < 1200; hz++) {
    const std::vector<double> weights = loopWeights(bank.f1, hz);
    double power = 0;
    for (size_t i = 0; i < weights.size(); i++) {
      power += weights[i] * weights[i];
      worstStep = std::max(worstStep, std::abs(weights[i] - last[i]));
    }
    worstPower = std::max(worstPower, std::abs(power - 1));
    last = weights;
  }
  check("engine loops fade evenly into each other", worstPower < 1e-9 && worstStep < 0.05, std::to_string(worstStep));
}

/** The strongest frequency within 4% of the one expected. */
double noteNear(const std::vector<float>& stereo, double expected) {
  double best = 0, note = 0;
  for (double hz = expected * 0.96; hz <= expected * 1.04; hz += expected * 0.0025) {
    const double s = strength(stereo, hz);
    if (s > best) best = s, note = hz;
  }
  return note;
}

void checkNotes(const std::string& folder) {
  for (const double hz : {210.0, 300.0, 400.0, 500.0, 600.0, 900.0}) {
    SoundPlayer player(kRate, loadSoundBank(folder));
    player.setMasterGain(0.5);
    player.setMix(engineMix(hz), 1);
    render(player, 0.5);
    const std::vector<float> out = render(player, 1);
    const double note = noteNear(out, hz), beside = std::max(strength(out, hz * 0.86), strength(out, hz * 1.16));
    check("engine plays " + std::to_string(int(hz)) + " Hz", std::abs(note / hz - 1) < 0.02 && strength(out, note) > 3 * beside, std::to_string(note) + " " + std::to_string(strength(out, note) / beside));
  }
}

/** The largest jump between neighbouring samples: a click stands out. */
double roughest(const std::vector<float>& stereo) {
  double most = 0;
  for (size_t i = 2; i < stereo.size(); i += 2) most = std::max(most, double(std::abs(stereo[i] - stereo[i - 2])));
  return most;
}

void checkSoundPlayer(const std::string& folder) {
  SoundPlayer player(kRate, loadSoundBank(folder));
  player.setMasterGain(0.5);
  check("silent without a mix", loudness(render(player, 0.2), 0) < 1e-4);
  player.setMix(engineMix(400), 1);
  render(player, 0.5);
  const double steady = roughest(render(player, 4));  // every loop comes round at least once
  SoundMix other = engineMix(550);
  other.engines[0].id = 7;
  player.setMix(other, 1);
  check("no click when a voice moves to another car", roughest(render(player, 0.3)) < 2 * steady, std::to_string(steady));
  player.setMix(engineMix(400, -0.9), 1);
  render(player, 0.6);
  const std::vector<float> left = render(player, 0.4);
  check("engine on the left", loudness(left, 0) > 3 * loudness(left, 1), std::to_string(loudness(left, 0)) + " " + std::to_string(loudness(left, 1)));
  for (double SoundMix::*part : {&SoundMix::wind, &SoundMix::rain, &SoundMix::crowd, &SoundMix::cheer, &SoundMix::rotor}) {
    SoundPlayer around(kRate, loadSoundBank(folder));
    around.setMasterGain(0.5);
    SoundMix mix;
    mix.*part = 1;
    around.setMix(mix, 1);
    render(around, 1);
    const std::vector<float> out = render(around, 0.5);
    check("background sound is heard on both sides", loudness(out, 0) > 0.002 && loudness(out, 1) > 0.002, std::to_string(loudness(out, 0)));
  }
  SoundMix loud = engineMix(300);
  loud.engines[0].gain = 50;
  loud.wind = loud.rain = loud.crowd = loud.cheer = loud.rotor = 20;
  player.setMasterGain(1);
  player.setMix(loud, 1);
  const std::vector<float> peaks = render(player, 1);
  check("never clips", std::all_of(peaks.begin(), peaks.end(), [](float v) { return std::isfinite(v) && std::abs(v) <= 1; }));
  player.setMasterGain(0);
  render(player, 2);
  check("fades to silence", loudness(render(player, 0.2), 0) < 1e-3);
}

}  // namespace

int main(int count, char** arguments) {
  if (count < 3) return std::cerr << "usage: player_test <fixtures.json> <sounds>\n", 2;
  std::ifstream file(arguments[1]);
  const json fixtures = json::parse(file);
  checkStandings();
  checkPlayback();
  checkScenarios(fixtures["scenarios"]);
  checkSoundBank(arguments[2]);
  checkNotes(arguments[2]);
  checkSoundPlayer(arguments[2]);
  std::cout << failures << " failures\n";
  return failures ? 1 : 0;
}
