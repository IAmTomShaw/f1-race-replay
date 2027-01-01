#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>

#include "circuit_replay.hpp"
#include "track_mesh.hpp"

using namespace f1;
using nlohmann::json;

void check(bool result, const char* reason) {
  if (!result) throw std::runtime_error(reason);
}

int main(int argc, char** argv) try {
  check(argc > 1, "missing circuit fixtures");
  for (int i = 1; i < argc; ++i) {
    std::ifstream stream(argv[i]);
    const std::string csv{std::istreambuf_iterator<char>(stream), {}};
    json meta = {{"is_demo", true}, {"session_info", json::object()}, {"drivers", {{{"code","AAA"}},{{"code","BBB"}}}},
                 {"buffer_format", {{"num_frames", 1700}, {"slots_per_frame", 3}, {"floats_per_slot", 8}, {"fps", 12.5}}}};
    std::vector<float> frames(1700 * 24);
    buildCircuitReplay(meta, csv, "test", frames);
    const Session session = parseSession(meta);
    check(session.engine && session.track.size() >= 500 && session.track.lengthM > 3000, "circuit geometry");
    check(session.track.corners.empty() && session.drsZones.empty(), "showcase markers cleared");
    check(session.totalLaps >= 2 && frames[1] == 1 && frames[24 * 1699 + 1] > 1, "lap progress");
    for (int row = 0; row < 1700; row += 23) {
      const auto* frame = frames.data() + 24 * row;
      for (int car : {8,16}) {
        const auto q = session.engine->projectCarPosition({frame[car], frame[car+1], frame[car+2]});
        check(std::abs(q.lateralOffset) < 2 && std::abs(q.elevation - frame[car+1]) < 0.001, "cars on circuit");
        check(frame[car+3] > 0 && frame[car+3] <= 340, "speed");
      }
    }
    auto batches = trackGeometry(session.engine->generateTrackMesh(4), 2, session.track.lengthM);
    const auto& road = batches.at(track::SurfaceType::Tarmac);
    check(road.vertexCount() > 0 && road.normals.size() == road.positions.size(), "renderer road buffers");
    check(batches.count(track::SurfaceType::Wall) && batches.count(track::SurfaceType::Kerb), "barriers and kerbs");
    for (const auto& [type, g] : batches)
      for (auto index : g.indices) check(index < unsigned(g.vertexCount()), "indices rebased per material");
  }
  json meta = {{"buffer_format", {{"num_frames", 1}, {"slots_per_frame", 1}, {"floats_per_slot", 8}}},
               {"track", {{"x", {0,0,0,100,100,0}}, {"y", {0,0,0,0,0,0}}, {"z", {0,0,-100,-100,0,0}},
                          {"bounds", {{"min_x",0},{"min_y",0},{"min_z",-100},{"max_x",100},{"max_y",0},{"max_z",0}}},
                          {"drs_zones", {{{"start_idx",1},{"end_idx",2}}}}}}};
  auto race = parseSession(meta);
  check(race.engine->definition().nodes.size() == 4, "duplicate timing points removed");
  check(race.engine->projectCarPosition({0,0,0}).inDRSZone, "recorded DRS mapped to metres");
  // A measured lap can run a metre past the line and double back before closing.
  meta["track"]["x"] = {0,0,100,100,0,0,0,0};
  meta["track"]["y"] = {0,0,0,0,0,0,0,0};
  meta["track"]["z"] = {0,-100,-100,40,40,1,-1,-0.5};
  const auto overlap = parseSession(meta);
  check(overlap.engine->sample(0).forward.z < -0.99, "clean start tangent at an overlapping finish");
  std::cout << "Prepared render buffers and verified simulated motion across " << argc - 1 << " layouts\n";
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
