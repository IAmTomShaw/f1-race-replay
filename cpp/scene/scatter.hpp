#pragma once
#include <vector>

#include "node.hpp"
#include "session.hpp"

// Shared helpers for placing scenery.

namespace f1 {

inline constexpr double kSeaLevel = -1.7;

/** A repeatable random number in 0..1 for a place on the map. */
inline double randomAt(double x, double z) {
  const double value = std::sin(x * 127.1 + z * 311.7) * 43758.5453;
  return value - std::floor(value);
}

/** Somewhere that other scenery must keep out of. */
struct Site {
  double x = 0, y = 0, z = 0, radius = 0;
};

struct RoadSample {
  double distance = 0, elevation = 0;
  double roadFloor = 0;  // lowest road within the safety radius, or infinity
};

RoadSample sampleRoad(const Track& track, double x, double z, double safetyRadius = 0);
bool isInsideCircuit(const Track& track, double x, double z);
bool isClearOfStands(const std::vector<Grandstand>& stands, double x, double z, double margin = 0);
bool isClearOfSites(const std::vector<Site>& sites, double x, double z, double margin = 0);

/** One copy of a shape: centre, size, turn about the vertical and an optional colour. */
struct Placement {
  Vec3 centre, size{1, 1, 1};
  double yaw = 0;
  std::optional<uint32_t> tint;
};

/** Draws every placement in one call. Adds nothing when there are none. */
gfx::NodePtr addPlacements(gfx::Node& group, gfx::Geometry geometry, gfx::Material material, const std::vector<Placement>& parts);

/** Boxes of many colours that end up in a single draw call. */
class BoxPile {
 public:
  void add(double w, double h, double d, uint32_t color, double x, double y, double z, double tilt = 0);
  /** `place` moves the whole pile. */
  void addTo(gfx::Node& group, const gfx::Mat4& place = {}) const;
  void append(const BoxPile& other, const gfx::Mat4& place);

 private:
  struct Box {
    gfx::Mat4 matrix;
    uint32_t color;
  };
  std::vector<Box> boxes_;
};

}  // namespace f1
