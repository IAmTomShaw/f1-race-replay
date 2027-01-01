#include "session.hpp"

#include <limits>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace f1 {

using nlohmann::json;

namespace {

/** The value at `key`, or `fallback` when it is missing, null or of another type. */
template <typename T>
T get(const json& object, const char* key, T fallback) {
  const auto it = object.find(key);
  if (it == object.end()) return fallback;
  if constexpr (std::is_same_v<T, std::string>) return it->is_string() ? it->get<T>() : fallback;
  else if constexpr (std::is_same_v<T, bool>) return it->is_boolean() ? it->get<T>() : fallback;
  else return it->is_number() ? it->get<T>() : fallback;
}

std::optional<double> number(const json& object, const char* key) {
  const auto it = object.find(key);
  if (it == object.end() || !it->is_number()) return std::nullopt;
  return it->get<double>();
}

const json& list(const json& object, const char* key) {
  static const json kEmpty = json::array();
  const auto it = object.find(key);
  return it != object.end() && it->is_array() ? *it : kEmpty;
}

const json& child(const json& object, const char* key) {
  static const json kEmpty = json::object();
  const auto it = object.find(key);
  return it != object.end() && it->is_object() ? *it : kEmpty;
}

/** Labels arrive as text or as numbers. */
std::string text(const json& object, const char* key) {
  const auto it = object.find(key);
  if (it == object.end() || it->is_null()) return "";
  return it->is_string() ? it->get<std::string>() : it->dump();
}

Track parseTrack(const json& t) {
  Track track;
  track.x = t.at("x").get<std::vector<double>>();
  track.y = t.at("y").get<std::vector<double>>();
  track.z = t.at("z").get<std::vector<double>>();
  if (track.x.size() < 3 || track.x.size() != track.z.size() || track.x.size() != track.y.size()) throw std::invalid_argument("The session has no usable track");
  const double width = get(t, "width_m", 0.0);
  track.widthM = width > 0 ? width : 14;
  track.lengthM = get(t, "length_m", 0.0);
  for (const json& c : list(t, "corners")) track.corners.push_back({text(c, "label"), get(c, "x", 0.0), get(c, "y", 0.0), get(c, "z", 0.0)});
  return track;
}

SessionInfo parseInfo(const json& meta, const json& info) {
  SessionInfo out;
  out.location = get(info, "location", std::string());
  out.eventName = get(info, "event_name", std::string());
  out.sessionType = get(info, "session_type", std::string());
  out.sessionTitle = get(info, "session_label", std::string());
  out.year = get(info, "year", 0);
  out.round = get(info, "round", 0);
  out.isDemo = get(meta, "is_demo", false);
  out.venueId = get(info, "venue_id", std::string());
  return out;
}

// Use the measured path for a recording. CSV coordinates have a different origin
// and orientation, so substituting a same-name layout would move cars off the road.
std::shared_ptr<const track::TrackEngine> recordedCircuit(const Session& s) {
  const auto& source = s.track;
  track::TrackDefinition d;
  d.name = s.circuitName;
  const auto details = circuitDetails(venueProfile(s.info).id);
  const auto runoff = details.runoff == "gravel" ? track::SurfaceType::Gravel :
                      details.runoff == "red-blue" ? track::SurfaceType::Tarmac : track::SurfaceType::Grass;
  // Recorded laps can extend past the line and then double back when the
  // server closes the loop. Keep the timing origin, skip repeated positions
  // and remove reversals sharper than 120 degrees between adjacent samples.
  std::vector<int> sourceIndices;
  const auto position = [&](int i) { return track::Vec3{source.x[i], source.y[i], source.z[i]}; };
  const auto reverses = [](track::Vec3 a, track::Vec3 b, track::Vec3 c) {
    const auto u = b - a, v = c - b;
    return u.dot(v) < -0.5 * u.length() * v.length();
  };
  for (int i = 0; i < source.size(); ++i) {
    const auto p = position(i);
    while (sourceIndices.size() >= 2 &&
           reverses(position(sourceIndices[sourceIndices.size() - 2]), position(sourceIndices.back()), p))
      sourceIndices.pop_back();
    if (sourceIndices.empty() || (p - position(sourceIndices.back())).length() >= 1e-5) sourceIndices.push_back(i);
  }
  while (sourceIndices.size() > 3) {
    const auto end = position(sourceIndices.back());
    if ((end - position(0)).length() >= 1e-5 && !reverses(end, position(0), position(sourceIndices[1])) &&
        !reverses(position(sourceIndices[sourceIndices.size() - 2]), end, position(0))) break;
    sourceIndices.pop_back();
  }
  for (int i : sourceIndices)
    d.nodes.push_back({position(i), 0, source.widthM / 2, source.widthM / 2, kKerbWidthM,
                       std::max(0.0, details.barrier.setback - kKerbWidthM), runoff});
  if (d.nodes.size() < 3) throw std::invalid_argument("Too few distinct track points");
  if (d.nodes.size() == 3) {
    auto midpoint = d.nodes.back();
    midpoint.position = (midpoint.position + d.nodes.front().position) * 0.5;
    d.nodes.push_back(midpoint);
  }
  auto engine = std::make_shared<track::TrackEngine>(std::move(d));
  const auto boundary = [&](int i) {
    auto it = std::lower_bound(sourceIndices.begin(), sourceIndices.end(), i);
    if (it != sourceIndices.begin() && it != sourceIndices.end() &&
        (position(i) - position(*(it - 1))).length() < 1e-5) --it;
    return it == sourceIndices.end() ? engine->definition().totalLength : engine->nodeDistance(it - sourceIndices.begin());
  };
  std::vector<track::Range> zones;
  for (const auto& zone : s.drsZones) {
    if (zone.start < 0 || zone.start >= source.size() || zone.end < zone.start) continue;
    const double from = boundary(zone.start), to = boundary(std::min(zone.end, source.size() - 1) + 1);
    if (from < to) zones.push_back({from, to});
  }
  engine->setDrsZones(std::move(zones));
  return engine;
}

void parseTimelines(const json& meta, Session& s) {
  for (const json& m : list(meta, "track_statuses")) s.statuses.push_back({text(m, "status"), get(m, "start_time", 0.0), number(m, "end_time")});
  for (const json& m : list(meta, "race_control_messages")) s.messages.push_back({get(m, "time", 0.0), text(m, "category"), text(m, "message"), text(m, "flag")});
  for (const json& w : list(meta, "weather_timeline")) s.weather.push_back(parseWeatherSample(w));
  for (const json& e : list(meta, "events")) {
    const double frame = get(e, "frame", 0.0);
    s.events.push_back({text(e, "type"), text(e, "label"), frame, get(e, "end_frame", frame), get(e, "lap", 0)});
  }
}

}  // namespace

WeatherSample parseWeatherSample(const json& w) {
  WeatherSample out;
  out.t = get(w, "t", 0.0);
  const json& c = child(w, "condition");
  const Condition usual;
  out.condition = {get(c, "sky", usual.sky), get(c, "rain", usual.rain), get(c, "wind", usual.wind), get(c, "track", usual.track), get(c, "is_night", false)};
  out.trackTemp = number(w, "track_temp");
  out.airTemp = number(w, "air_temp");
  out.humidity = number(w, "humidity");
  out.windSpeed = number(w, "wind_speed");
  out.windDirection = number(w, "wind_direction");
  return out;
}

Session parseSession(const json& meta) {
  Session s;
  const json& info = child(meta, "session_info");
  s.key = get(meta, "session_key", std::string());
  s.info = parseInfo(meta, info);
  s.circuitName = get(info, "circuit_name", std::string());
  s.country = get(info, "country", std::string());
  s.label = s.info.sessionTitle;
  s.date = get(info, "date", std::string());
  s.totalLaps = get(info, "total_laps", 0);
  s.durationS = get(info, "duration_s", 0.0);

  const json& f = meta.at("buffer_format");
  s.format = {f.at("floats_per_slot"), f.at("slots_per_frame"), f.at("num_frames"), get(f, "fps", 12.5)};
  if (s.format.frameStride() <= 0) throw std::invalid_argument("The session's buffer format is empty");
  for (const json& d : list(meta, "drivers")) s.drivers.push_back({text(d, "code"), text(d, "number"), text(d, "name"), text(d, "team"), text(d, "color")});

  const json& t = meta.at("track");
  s.track = parseTrack(t);
  const json& b = t.at("bounds");
  s.bounds = {b.at("min_x"), b.at("max_x"), b.at("min_y"), b.at("max_y"), b.at("min_z"), b.at("max_z")};
  for (const json& zone : list(t, "drs_zones")) s.drsZones.push_back({get(zone, "start_idx", 0), get(zone, "end_idx", 0)});
  s.hasCircuitCSV = t.contains("csv");
  if (s.hasCircuitCSV) {
    std::istringstream csv(t.at("csv").get<std::string>());
    s.engine = std::make_shared<track::TrackEngine>(track::readTrackCSV(csv));
  } else {
    s.engine = recordedCircuit(s);
  }
  parseTimelines(meta, s);
  return s;
}

double FrameWindow::at(int frame, int slot, int field) const {
  const int row = frame - first;
  if (row < 0 || row >= rows() || slot >= format.slotsPerFrame) return std::numeric_limits<double>::quiet_NaN();
  return floats[size_t(row) * format.frameStride() + size_t(slot) * format.floatsPerSlot + size_t(field)];
}

}  // namespace f1
