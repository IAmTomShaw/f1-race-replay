#pragma once
#include "scatter.hpp"
#include "surface_library.hpp"
#include "terrain_deformation.hpp"

namespace f1 {

struct Venue {
  VenueProfile profile;
  CircuitDetails details;
  bool isNight = false;
};

/** Where a venue's sea, river or lake lies relative to its circuit. */
class WaterLayout {
 public:
  WaterLayout(const Water& water, const Track& track, const Bounds& bounds);

  /** Metres into the water; negative inland. */
  double distanceAt(double x, double z) const;
  /** Monaco's harbour was drawn on a map of its own; this scales it to the loaded track. */
  Vec3 fromHarbour(double x, double z) const;
  bool isHarbour() const { return water.kind == WaterKind::Harbour; }

  Water water;
  double centreX, centreZ;

 private:
  double lakeAt(double x, double z) const;

  const Track& track_;
  double width_, depth_;
};

/** The land around the circuit: one coarse grid, kept below the road. */
class Terrain {
 public:
  Terrain(const Session& session, const Venue& venue, const WaterLayout* water, double span);

  /** Height of the drawn triangles, so props can sit on them. */
  double heightAt(double x, double z) const;
  const gfx::GeometryPtr& geometry() const { return geometry_; }

 private:
  gfx::GeometryPtr geometry_;
  int segments_;
  double cell_, xMin_, zMin_;
};

/** A finer patch near the road that wheels leave ruts in and the user can sculpt. */
class SoftGround {
 public:
  SoftGround(const Session& session, const Venue& venue, const WaterLayout* water, const Terrain& outer);

  /** Moves the vertices that changed since the last call. */
  void sync(double wetness);

  TerrainDeformation field;
  const gfx::GeometryPtr& geometry() const { return geometry_; }

 private:
  static TerrainConfig configFor(const Session& session, const Venue& venue);
  void recolor(int index, double wetness);
  void recomputeNormals(const GridRegion& region);

  gfx::GeometryPtr geometry_;
  std::vector<float> baseHeights_, baseColors_;
  gfx::Color soil_;
};

}  // namespace f1
