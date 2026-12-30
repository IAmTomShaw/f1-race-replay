#pragma once
#include <array>
#include <string>
#include <vector>

#include "math.hpp"

namespace f1 {

struct Corner {
  std::string number;
  double x = 0, y = 0, z = 0;
};

/** Centre line of the circuit in scene axes, as sent by the server. */
struct Track {
  std::vector<double> x, y, z;
  double widthM = 14;
  double lengthM = 0;
  std::vector<Corner> corners;

  int size() const { return int(x.size()); }
  double heightAt(int i) const { return i < int(y.size()) ? y[i] : 0; }
};

// ---- Grandstands ----

struct Grandstand {
  bool isMain = false;
  int trackIndex = 0;
  double x = 0, z = 0, baseY = 0;
  double yaw = 0;  // turns local +z to face away from the track
  double length = 0, depth = 0;
  int tiers = 0;
  double tierDepth = 0;
};

/** One stand on the start straight and smaller ones outside the sharpest corners. */
std::vector<Grandstand> planGrandstands(const Track& track);

// ---- Barriers ----

inline constexpr double kKerbWidthM = 1.45;

struct RoadFrame {
  double x, y, z, tx, tz;  // position and unit direction of travel
};

struct EdgePoint {
  double x, y, z, nx, nz, offset;
  int index;
  double edgeX, edgeZ;
};

struct EdgeSegment {
  EdgePoint a, b;
  int side;
};

RoadFrame roadFrame(const Track& track, int index);
/** True when no part of the centre line comes within `radius` of the point. */
bool clearOfRoad(const Track& track, double x, double z, double radius);
std::vector<EdgeSegment> planCircuitEdges(const Track& track, double setback);

}  // namespace f1
