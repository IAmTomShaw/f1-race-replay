#include "track_engine.hpp"

#include <iomanip>
#include <iostream>

namespace {
using namespace f1::track;

void demonstrate(const TrackEngine& track) {
  const auto& d = track.definition();
  const auto mesh = track.generateTrackMesh(4);
  std::cout << '\n' << d.name << " | " << std::fixed << std::setprecision(2) << d.totalLength
            << " m | " << mesh.indices.size() / 3 << " triangles";
  if (d.lapRecordRef) std::cout << " | reference " << *d.lapRecordRef << " s";
  if (d.pitLane) std::cout << " | pit limit " << d.pitLane->speedLimitKmh << " km/h";
  std::cout << "\nSample                s (m)   Offset  Surface    Out   Elev m  Bank rad  Sector  DRS  Pit\n";
  const auto report = [&](const char* label, double s, double x) {
    const auto frame = track.sample(s);
    const auto q = track.projectCarPosition(frame.position + frame.right * x);
    std::cout << std::left << std::setw(19) << label << std::right << std::setw(8) << q.distanceAlongTrack
              << std::setw(9) << q.lateralOffset << "  " << std::left << std::setw(10) << surfaceName(q.surfaceType)
              << std::right << std::setw(4) << (q.isOutOfBounds ? "yes" : "no") << std::setw(9) << q.elevation
              << std::setprecision(3) << std::setw(10) << q.bankingAngle << std::setprecision(2)
              << std::setw(8) << q.sectorIndex << std::setw(5) << (q.inDRSZone ? "yes" : "no")
              << std::setw(5) << (q.inPitLaneZone ? "yes" : "no") << '\n';
  };
  const double s = d.totalLength * 0.04;
  const auto f = track.sample(s);
  report("Racing line", s, -0.25 * f.leftWidth);
  if (f.kerbWidth > 0) report("Left kerb", s, -f.leftWidth - f.kerbWidth / 2);
  if (f.runoffWidth > 0) report("Deep runoff", s, f.rightWidth + f.kerbWidth + 0.8 * f.runoffWidth);
  report("Beyond barrier", s, f.rightWidth + f.kerbWidth + f.runoffWidth + 0.5);
  if (!d.drsZones.empty()) {
    const Range zone = d.drsZones.front();
    report("DRS midpoint", (zone.start + zone.end + (zone.end < zone.start ? d.totalLength : 0)) / 2, 0);
  }
  report("Before finish", d.totalLength - 0.5, 0);
  report("After finish", d.totalLength + 0.5, 0);
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc == 1) {
    demonstrate(TrackEngine(TrackFactory::highSpeed()));
    demonstrate(TrackEngine(TrackFactory::street()));
  }
  for (int i = 1; i < argc; ++i) demonstrate(loadTrackFromCSV(argv[i]));
} catch (const std::exception& e) {
  std::cerr << "Track error: " << e.what() << '\n';
  return 1;
}
