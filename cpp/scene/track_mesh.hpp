#pragma once
#include "scatter.hpp"
#include "surface_library.hpp"

namespace f1 {

/** The road itself: asphalt, kerbs, embankment, start gantry and DRS strips. */
class TrackMesh {
 public:
  TrackMesh(gfx::Node& parent, SurfaceLibrary& surfaces);

  /** @param groundLevel height of the land at a place, for the foot of the embankment */
  void rebuild(const Session& session, double elevationScale, const std::function<double(double, double)>& groundLevel);
  /** Wet asphalt is darker and shinier, and water fills the gaps between its stones. */
  void setWetness(double wetness);
  void setDrsVisible(bool isVisible) { drs_->isVisible = isVisible; }
  bool isDrsVisible() const { return drs_->isVisible; }
  const gfx::NodePtr& road() const { return road_; }
  gfx::MirrorPlane roadPlane(Vec3 focus) const;

 private:
  void addStart(const std::vector<Vec3>& centre, double widthM);
  void addDrsZones(const Session& session, const std::vector<Vec3>& leftEdge);

  gfx::NodePtr group_, drs_, road_;
  SurfaceLibrary& surfaces_;
  gfx::TexturePtr asphalt_, kerb_, checkers_;
};

}  // namespace f1
