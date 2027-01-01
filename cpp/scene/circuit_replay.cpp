#include "circuit_replay.hpp"

#include <nlohmann/json.hpp>

#include "../track_engine/track_engine.hpp"

namespace f1 {
namespace {
using nlohmann::json;
constexpr int kStations = 1200;
constexpr double kMaxSpeed = 93;  // m/s

// Estimate corner speed from curvature, then propagate braking backwards and
// acceleration forwards. Two passes let the speed constraints cross the finish.
std::vector<double> speedProfile(const track::TrackEngine& engine, double step) {
  std::vector<double> speed(kStations);
  for (int i = 0; i < kStations; ++i) {
    const double s = i * step;
    const double curvature = (engine.sample(s + 8).forward - engine.sample(s - 8).forward).length() / 16;
    speed[i] = std::clamp(std::sqrt(33 / std::max(0.001, curvature)), 13.0, kMaxSpeed);
  }
  for (int pass = 0; pass < 2; ++pass) {
    for (int i = kStations - 1; i >= 0; --i) {
      const double next = speed[(i + 1) % kStations];
      speed[i] = std::min(speed[i], std::sqrt(next * next + 2 * 36 * step));
    }
    for (int i = 0; i < kStations; ++i) {
      const double previous = speed[(i + kStations - 1) % kStations];
      speed[i] = std::min(speed[i], std::sqrt(previous * previous + 2 * 10 * step));
    }
  }
  return speed;
}

void storePosition(float* out, track::Vec3 p) {
  out[0] = float(p.x);
  out[1] = float(p.y);
  out[2] = float(p.z);
}
}  // namespace

void buildCircuitReplay(json& meta, const std::string& csv, const std::string& id, std::span<float> frames) {
  const auto& format = meta.at("buffer_format");
  const int rows = format.at("num_frames"), slots = format.at("slots_per_frame");
  const double fps = format.at("fps");
  if (rows <= 0 || slots < 2 || slots > 100 || !(fps > 0) || format.at("floats_per_slot") != 8 ||
      size_t(slots - 1) != meta.at("drivers").size() || frames.size() != size_t(rows) * slots * 8)
    throw std::invalid_argument("Invalid circuit replay buffer");

  std::istringstream input(csv);
  const track::TrackEngine engine(track::readTrackCSV(input));
  const auto& d = engine.definition();
  const double step = d.totalLength / kStations;
  const auto speeds = speedProfile(engine, step);
  std::vector<double> x, y, z;
  double width = 0;
  json zones = json::array();
  for (int i = 0; i < kStations; ++i) {
    const auto f = engine.sample(i * step);
    x.push_back(f.position.x);
    y.push_back(f.position.y);
    z.push_back(f.position.z);
    width = std::max(width, 2 * std::max(f.leftWidth, f.rightWidth));
    for (const auto& r : d.drsZones) {
      if (!r.contains(i * step)) continue;
      if (zones.empty() || zones.back()["end_idx"] != i - 1) zones.push_back({{"start_idx",i}});
      zones.back()["end_idx"] = i;
      break;
    }
  }
  const auto [xmin,xmax] = std::minmax_element(x.begin(), x.end());
  const auto [ymin,ymax] = std::minmax_element(y.begin(), y.end());
  const auto [zmin,zmax] = std::minmax_element(z.begin(), z.end());
  meta["track"] = {{"csv",csv}, {"num_points",kStations}, {"x",x}, {"y",y}, {"z",z},
                   {"width_m",width}, {"length_m",d.totalLength}, {"corners",json::array()}, {"drs_zones",zones},
                   {"bounds",{{"min_x",*xmin},{"max_x",*xmax},{"min_y",*ymin},{"max_y",*ymax},
                              {"min_z",*zmin},{"max_z",*zmax},{"elevation_delta_m",*ymax - *ymin}}}};
  meta["session_key"] = "circuit_" + id;
  meta["is_demo"] = true;
  meta["session_info"] = {{"circuit_name",d.name}, {"event_name",d.name}, {"venue_id",id},
                          {"session_label","Circuit simulation"}, {"duration_s",rows / fps}};
  if (d.drsZones.empty() && meta.contains("race_control_messages"))
    std::erase_if(meta.at("race_control_messages").get_ref<json::array_t&>(),
                  [](const json& m) { return m.value("category", "") == "Drs"; });

  // Follow a common speed profile at staggered intervals. Each car has a small
  // lateral variation. Frame layout is shared with the recorded race player.
  const int gap = std::max(1, int(std::round(fps * 0.85)));
  const int leadIn = gap * (slots - 2);
  std::vector<double> distance(size_t(rows) + leadIn + 1);
  const auto speedAt = [&](double s) {
    const double wrapped = std::fmod(s, d.totalLength);
    const int index = int((wrapped < 0 ? wrapped + d.totalLength : wrapped) / step) % kStations;
    return speeds[index];
  };
  for (int i = leadIn; i > 0; --i) distance[i - 1] = distance[i] - speedAt(distance[i]) / fps;
  std::fill(frames.begin(), frames.end(), 0);
  for (int row = 0; row < rows; ++row) {
    const double t = row / fps;
    const int head = row + leadIn;
    const double s = distance[head];
    const bool safety = t >= 110 && t < 155;
    distance[head + 1] = s + speedAt(s) * (safety ? 0.62 : 1.0) / fps;
    auto* frame = frames.data() + size_t(row) * slots * 8;
    frame[0] = float(t);
    frame[1] = float(1 + int(s / d.totalLength));
    frame[7] = safety ? 4 : 1;
    if (safety) {
      storePosition(frame + 2, engine.sample(s + 120).position);
      frame[5] = 1;
      frame[6] = 1;
    }
    for (int car = 0; car < slots - 1; ++car) {
      const int i = head - gap * car;
      const double along = distance[i];
      const auto f = engine.sample(along);
      const double offset = 0.18 * std::min(f.leftWidth, f.rightWidth) * std::sin(t * 0.4 + car);
      auto* slot = frame + (car + 1) * 8;
      storePosition(slot, f.position + f.right * offset);
      const double speed = (distance[i + 1] - along) * fps;
      const double accel = i ? (speed - (along - distance[i - 1]) * fps) * fps : 0;
      const int lap = 1 + int(std::max(0.0, along) / d.totalLength);
      const int gear = std::clamp(int(std::round(speed * 3.6 / 41)), 2, 8);
      slot[3] = float(speed * 3.6);
      slot[4] = float(std::clamp(65 + accel * 4, 0.0, 100.0));
      slot[5] = float(std::clamp(-accel * 3, 0.0, 100.0));
      slot[6] = float(lap * 10000 + (car + 1) * 100 + gear);
      const bool drs = !safety && car > 0 && lap > 1 &&
          std::any_of(d.drsZones.begin(), d.drsZones.end(), [&](auto r) { return r.contains(std::fmod(along, d.totalLength)); });
      slot[7] = float((lap + 2) * 1000 + car % 3 * 100 + (drs ? 20 : 0));
    }
  }
  meta["session_info"]["total_laps"] = int(frames[size_t(rows - 1) * slots * 8 + 1]);
  if (meta.contains("events")) {
    for (auto& event : meta["events"]) {
      const int row = std::clamp(event.value("frame", 0), 0, rows - 1);
      event["lap"] = int(frames[size_t(row) * slots * 8 + 1]);
    }
  }
}
}  // namespace f1
