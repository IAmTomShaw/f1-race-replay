#include "sound_bank.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <optional>
#include <stdexcept>
#include <string_view>

#include "math.hpp"

namespace f1 {

namespace {

constexpr uint16_t kPcm = 1;
// Two loops of the same note played together drift in and out of step, so the fade between
// neighbours takes only the middle part of the way from one to the other
constexpr double kFadeStart = 0.25, kFadeEnd = 0.75;

template <typename Number>
Number numberAt(std::span<const char> bytes, size_t at) {
  Number value;
  std::memcpy(&value, bytes.data() + at, sizeof value);
  return value;
}

std::string_view tagAt(std::span<const char> bytes, size_t at) { return {bytes.data() + at, 4}; }

/** The contents of one part of a WAV file. */
std::optional<std::span<const char>> wavPart(std::span<const char> bytes, std::string_view name) {
  for (size_t at = 12; at + 8 <= bytes.size();) {
    const size_t size = numberAt<uint32_t>(bytes, at + 4);
    if (size > bytes.size() - at - 8) throw std::runtime_error("the WAV file is cut short");
    if (tagAt(bytes, at) == name) return bytes.subspan(at + 8, size);
    at += 8 + size + size % 2;
  }
  return std::nullopt;
}

std::vector<char> readFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) throw std::runtime_error("there is no " + path);
  return {std::istreambuf_iterator<char>(file), {}};
}

Recording readRecording(const std::string& path) {
  try {
    return parseWav(readFile(path));
  } catch (const std::exception& error) {
    throw std::runtime_error(path + ": " + error.what());
  }
}

}  // namespace

Recording parseWav(std::span<const char> bytes) {
  if (bytes.size() < 12 || tagAt(bytes, 0) != "RIFF" || tagAt(bytes, 8) != "WAVE") throw std::runtime_error("not a WAV file");
  const auto format = wavPart(bytes, "fmt "), data = wavPart(bytes, "data");
  if (!format || format->size() < 16 || !data || data->size() < sizeof(int16_t)) throw std::runtime_error("the WAV file has no sound in it");
  const bool isMono16 = numberAt<uint16_t>(*format, 0) == kPcm && numberAt<uint16_t>(*format, 2) == 1 && numberAt<uint16_t>(*format, 14) == 16;
  if (!isMono16) throw std::runtime_error("only 16-bit mono WAV files can be played");
  Recording recording{double(numberAt<uint32_t>(*format, 4)), std::vector<float>(data->size() / sizeof(int16_t))};
  if (recording.rate <= 0) throw std::runtime_error("the WAV file has no sample rate");
  for (size_t i = 0; i < recording.samples.size(); i++) recording.samples[i] = float(numberAt<int16_t>(*data, i * sizeof(int16_t))) / 32768;
  return recording;
}

SoundBank loadSoundBank(const std::string& folder) {
  const std::vector<char> text = readFile(folder + "/sounds.json");
  const nlohmann::json contents = nlohmann::json::parse(text.begin(), text.end());
  const auto recording = [&](const nlohmann::json& name) { return readRecording(folder + "/" + name.get<std::string>()); };
  const auto loops = [&](const char* engine) {
    std::vector<EngineLoop> out;
    for (const nlohmann::json& loop : contents.at(engine)) out.push_back({loop.at("hz").get<double>(), recording(loop.at("file"))});
    if (out.empty()) throw std::runtime_error(folder + "/sounds.json lists no recording for " + engine);
    return out;
  };
  const nlohmann::json& ambience = contents.at("ambience");
  return {loops("f1"), loops("safetyCar"), recording(ambience.at("wind")), recording(ambience.at("rain")), recording(ambience.at("crowd")), recording(ambience.at("cheer")), recording(ambience.at("rotor"))};
}

std::vector<double> loopWeights(const std::vector<EngineLoop>& loops, double frequency) {
  std::vector<double> weights(loops.size(), 0);
  size_t above = 0;
  while (above < loops.size() && loops[above].hz <= frequency) above++;
  if (above == 0 || above == loops.size()) {
    weights[above == 0 ? 0 : above - 1] = 1;
    return weights;
  }
  const double way = std::log(frequency / loops[above - 1].hz) / std::log(loops[above].hz / loops[above - 1].hz);
  const double angle = clamp01((way - kFadeStart) / (kFadeEnd - kFadeStart)) * kPi / 2;
  weights[above - 1] = std::cos(angle);
  weights[above] = std::sin(angle);
  return weights;
}

}  // namespace f1
