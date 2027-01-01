#pragma once
#include "scatter.hpp"
#include "surface_library.hpp"

namespace f1 {

/** Prepare per-material CPU buffers without requiring a graphics context. */
std::map<track::SurfaceType, gfx::Geometry> trackGeometry(const track::TrackMesh& mesh, double scale, double lap);

/** The road, raised kerbs, start gantry and DRS strips. */
class TrackMesh {
 public:
  TrackMesh(gfx::Node& parent, SurfaceLibrary& surfaces);

  void rebuild(const Session& session, double elevationScale);
  /** Wet asphalt is darker and shinier, and water fills the gaps between its stones. */
  void setWetness(double wetness);
  void setDrsVisible(bool isVisible) { drs_->isVisible = isVisible; }
  bool isDrsVisible() const { return drs_->isVisible; }
  const gfx::NodePtr& road() const { return road_; }
  gfx::MirrorPlane roadPlane(Vec3 focus) const;

 private:
  void addStart(const track::TrackSample& start);
  void addDrsZones();
  std::shared_ptr<const track::TrackEngine> engine_;
  double elevationScale_ = 1;

  gfx::NodePtr group_, drs_, road_;
  SurfaceLibrary& surfaces_;
  gfx::TexturePtr asphalt_, kerb_, checkers_;
};

}  // namespace f1
