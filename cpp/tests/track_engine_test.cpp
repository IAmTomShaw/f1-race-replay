#include "../track_engine/track_engine.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>

using namespace f1::track;

namespace {
void check(bool ok, const char* message) {
  if (!ok) throw std::runtime_error(message);
}

template <class F>
void rejects(F action) {
  try {
    action();
  } catch (const std::exception&) {
    return;
  }
  throw std::runtime_error("expected invalid input to be rejected");
}

void checkLap(const TrackEngine& track) {
  const double length = track.definition().totalLength;
  check(length > 0, "lap length");
  check((track.sample(-0.25).position - track.sample(2 * length - 0.25).position).length() < 1e-7, "wrap");
  for (const auto& node : track.definition().nodes) {
    const auto q = track.projectCarPosition(node.position);
    const auto frame = track.sample(q.distanceAlongTrack);
    check((frame.position - node.position).length() < 1e-6, "projection at spline join");
    const auto off = track.projectCarPosition(node.position + frame.right * 0.25);
    check(std::abs(std::remainder(off.distanceAlongTrack - q.distanceAlongTrack, length)) < 1e-6,
          "offset projection at spline join");
  }
  const auto line = track.sample(0);
  const Vec3 left = line.position - line.right * (line.leftWidth + 0.3);
  check(track.allWheelsOutOfBounds({left, left, left, left}), "four contacts beyond white line");
  check(!track.allWheelsOutOfBounds({left, left, left, line.position}), "one contact still legal");
  for (int i = 0; i < 97; ++i) {
    const double s = length * i / 97;
    const auto f = track.sample(s);
    check(std::abs(f.forward.length() - 1) < 1e-10 && std::abs(f.up.length() - 1) < 1e-10 &&
          (f.forward.cross(f.up) - f.right).length() < 1e-10, "orthonormal frame");
    check(std::abs((track.sample(s + 0.01).position - f.position).length() - 0.01) < 1e-6, "metric sampling");
    const double offset = i % 2 ? -1.25 : 0.75;
    const auto q = track.projectCarPosition(f.position + f.right * offset + f.up * 0.3);
    check(std::abs(std::remainder(q.distanceAlongTrack - s, length)) < 1e-5, "projection distance");
    check(std::abs(q.lateralOffset - offset) < 1e-6 && !q.isOutOfBounds, "projection offset");
    check(std::abs(q.elevation - (f.position + f.right * offset).y) < 1e-6, "banked elevation");
    check(q.surfaceType == SurfaceType::Tarmac && q.sectorIndex == i * 3 / 97 + 1, "sector and surface");
  }
  const auto mesh = track.generateTrackMesh(7);
  check(mesh.indices.size() == mesh.triangleSurfaces.size() * 3 && !mesh.indices.empty(), "mesh sizes");
  for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
    const auto& a = mesh.vertices.at(mesh.indices[i]);
    const auto& b = mesh.vertices.at(mesh.indices[i + 1]);
    const auto& c = mesh.vertices.at(mesh.indices[i + 2]);
    check(std::abs(a.normal.length() - 1) < 1e-8, "unit mesh normal");
    check((b.position - a.position).cross(c.position - a.position).dot(a.normal) > 0, "triangle winding");
  }
}

void checkCSV() {
  const std::string loop =
      "# x,y,z and road data\r\nname, Test Ring \r\nlapRecordRef,78.2\nsplits,60,175\n"
      "drs,300,10\ndrs,100,150\npit,310,20,60\n"
      "node,0,0,0,0.1,4,6,1,8,Grass\nnode,0,0,-100,0.1,4,6,1,8,Gravel\n"
      "node,100,5,-100,0,5,5,0,0,Wall\nnode,100,5,0,0,5,5,1,8,Tarmac\n";
  std::istringstream input(loop);
  const TrackEngine t(readTrackCSV(input));
  check(t.definition().name == "Test Ring" && t.definition().lapRecordRef == 78.2, "CSV metadata");
  const auto query = [&](double s, double offset = 0) {
    const auto f = t.sample(s);
    return t.projectCarPosition(f.position + f.right * offset);
  };
  check(query(-1).inDRSZone && query(-1).inPitLaneZone && query(1).inDRSZone && query(1).inPitLaneZone, "wrap zones");
  check(!query(40).inDRSZone && !query(40).inPitLaneZone && query(120).inDRSZone, "multiple DRS");
  check(query(59).sectorIndex == 1 && query(60).sectorIndex == 2 && query(175).sectorIndex == 3, "splits");
  check(!query(10).inDRSZone && !query(20).inPitLaneZone && query(100).inDRSZone, "half-open boundaries");
  check(!query(30,-4).isOutOfBounds && query(30,-4.1).isOutOfBounds, "white line");
  check(query(30,-4.5).surfaceType == SurfaceType::Kerb && query(30,5).surfaceType == SurfaceType::Tarmac, "asymmetry");
  check(query(30,8).surfaceType == SurfaceType::Grass && query(30,16).surfaceType == SurfaceType::Wall, "runoff");
  check(query(130,8).surfaceType == SurfaceType::Gravel && query(240,9).surfaceType == SurfaceType::Wall, "material change");
  check(query(240,6).surfaceType == SurfaceType::Tarmac && query(240,6).isOutOfBounds, "runoff taper from wall");
  check(query(350,8).surfaceType == SurfaceType::Tarmac && query(350,8).isOutOfBounds, "paved runoff");
  check(t.sample(30).right.y > 0 && std::abs(query(30).bankingAngle - 0.1) < 1e-8, "positive bank");
  for (const auto& bad : {"drs,1,9999", "node,1,2", "name,duplicate", "junk,1", "pit,1,2,0",
                          "node,0,0,0,0,1,1,0,0,Ice", "drs,nan,100", "drs,5ft,100", "drs,3,3"}) {
    rejects([&] { std::istringstream stream(loop + bad); TrackEngine invalid(readTrackCSV(stream)); });
  }
  rejects([&] { loadTrackFromCSV("does-not-exist.csv"); });
  rejects([&] { t.generateTrackMesh(0); });
  rejects([&] { t.sample(std::numeric_limits<double>::infinity()); });
  rejects([&] { t.projectCarPosition({0, NAN, 0}); });
  rejects([&] { TrackEngine invalid(TrackDefinition{}); });
  auto bad = t.definition();
  bad.nodes.push_back(bad.nodes.front());
  rejects([&] { TrackEngine invalid(bad); });
}

void checkBridge() {
  TrackDefinition bridge;
  bridge.name = "Overpass";
  for (Vec3 p : {Vec3{0,0,0}, {50,0,-50}, {80,5,0}, {50,10,50},
                 {0,10,0}, {-50,10,-50}, {-80,5,0}, {-50,0,50}})
    bridge.nodes.push_back(TrackNode{p});
  const TrackEngine t(bridge);
  check(t.projectCarPosition({0,0,0}).sectorIndex == 1 && t.projectCarPosition({0,10,0}).sectorIndex == 2,
        "height distinguishes crossing branches");
}

void checkSurfaceJoins(const TrackEngine& track) {
  for (const auto& node : track.definition().nodes) {
    const auto frame = track.sample(track.projectCarPosition(node.position).distanceAlongTrack);
    const auto runoff = track.projectCarPosition(frame.position + frame.right * 9);
    check(runoff.surfaceType == node.runoffType, "new runoff material at exact spline join");
    const auto kerb = track.projectCarPosition(frame.position + frame.right * (node.rightWidth + node.kerbWidth / 2));
    const double expected = frame.position.y + frame.right.y * (node.rightWidth + node.kerbWidth / 2) + frame.up.y * 0.05;
    check(std::abs(kerb.elevation - expected) < 1e-7, "raised kerb height");
  }
}
}  // namespace

int main(int argc, char** argv) try {
  checkCSV();
  checkBridge();
  const TrackEngine fast(TrackFactory::highSpeed());
  checkLap(fast);
  checkSurfaceJoins(fast);
  checkLap(TrackEngine(TrackFactory::street()));
  for (int i = 1; i < argc; ++i) {
    try {
      checkLap(loadTrackFromCSV(argv[i]));
    } catch (const std::exception& e) {
      throw std::runtime_error(std::string(argv[i]) + ": " + e.what());
    }
  }
  std::cout << "Passed both presets and " << argc - 1 << " CSV circuits\n";
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
