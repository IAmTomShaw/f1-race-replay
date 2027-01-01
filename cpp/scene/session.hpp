#pragma once
#include <memory>
#include <nlohmann/json_fwd.hpp>
#include <span>

#include "telemetry.hpp"
#include "track.hpp"
#include "venues.hpp"
#include "weather.hpp"
#include "../track_engine/track_engine.hpp"

namespace f1 {

struct Driver {
  std::string code, number, name, team, color;
};

struct Bounds {
  double minX = 0, maxX = 0, minY = 0, maxY = 0, minZ = 0, maxZ = 0;
};

struct IndexRange {
  int start = 0, end = 0;
};

struct TrackStatus {
  std::string status;
  double start = 0;
  std::optional<double> end;
};

struct RaceControlMessage {
  double time = 0;
  std::string category, message, flag;
};

struct ReplayEvent {
  std::string type, label;
  double frame = 0, endFrame = 0;
  int lap = 0;
};

/** One race, qualifying or demo replay, as described by the server's meta.json. */
struct Session {
  std::string key;
  SessionInfo info;
  std::string circuitName, country, label, date;
  int totalLaps = 0;
  double durationS = 0;
  BufferFormat format;
  std::vector<Driver> drivers;
  Track track;
  std::shared_ptr<const track::TrackEngine> engine;
  bool hasCircuitCSV = false;
  Bounds bounds;
  std::vector<IndexRange> drsZones;
  std::vector<TrackStatus> statuses;
  std::vector<RaceControlMessage> messages;
  std::vector<WeatherSample> weather;
  std::vector<ReplayEvent> events;
};

/** Throws nlohmann::json::exception, or std::invalid_argument when there is no usable track. */
Session parseSession(const nlohmann::json& meta);
/** One entry of the weather timeline, or an object of the same shape. */
WeatherSample parseWeatherSample(const nlohmann::json& sample);

/** Part of the packed replay buffer: frames [first, first + rows). */
struct FrameWindow {
  std::span<const float> floats;
  BufferFormat format;
  int first = 0;

  int rows() const { return int(floats.size()) / format.frameStride(); }
  /** NaN for anything outside the window. */
  double at(int frame, int slot, int field) const;
};

}  // namespace f1
