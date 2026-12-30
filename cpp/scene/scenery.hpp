#pragma once
#include "barriers.hpp"

namespace f1 {

/** Everything around the road that belongs to the venue: land, water, city, trees, barriers. */
class Scenery {
 public:
  Scenery(gfx::Node& parent, SurfaceLibrary& surfaces) : group_(parent.addGroup()), surfaces_(surfaces) {}

  void rebuild(const Session& session, const std::vector<Grandstand>& stands, double span, double elevationScale);
  void setElevationScale(double scale) { group_->scale.y = scale; }

  // Ground that gives way under wheels
  void setSoftGroundEnabled(bool isEnabled);
  void imprintWheel(const WheelImprint& imprint);
  void sculpt(const SculptBrush& brush, double wetness);
  void resetSoftGround();
  void sync(double wetness);
  TerrainSample softGroundAt(double x, double z) const;
  int imprintCount() const { return soft_ ? soft_->field.totalImprints : 0; }
  bool isSoftGroundVisible() const { return softNode_ && softNode_->isVisible; }
  /** Deepest and highest change to the soft ground, in metres. */
  std::pair<double, double> softGroundRange() const;
  /** Where the ray meets the soft ground, if it does. */
  std::optional<Vec3> pickSoftGround(const gfx::Ray& ray) const;

  /** Height just under the drawn ground, in world space. */
  double groundLevel(double x, double z) const;
  /** The water's surface, or null. */
  const gfx::NodePtr& water() const { return water_; }
  const std::string& venueId() const { return venue_.profile.id; }

 private:
  void addLand(const Session& session, const WaterLayout* water, double span);

  gfx::NodePtr group_, water_, softNode_;
  SurfaceLibrary& surfaces_;
  Venue venue_;
  std::unique_ptr<Terrain> terrain_;
  std::unique_ptr<SoftGround> soft_;
  bool isSoftEnabled_ = true;
};

/** What the scenery builders need to know about a venue. */
struct Lot {
  const Session& session;
  const Venue& venue;
  const Terrain& terrain;
  const WaterLayout* water;
  const std::vector<Grandstand>& stands;
  std::vector<Site> sites;

  bool isFree(double x, double z, double standMargin = 0, double siteMargin = 0) const { return isClearOfStands(stands, x, z, standMargin) && isClearOfSites(sites, x, z, siteMargin); }
  bool isUnderwater(double height) const { return water && height < kSeaLevel + 1; }
};

std::optional<Site> findLandmarkSite(const Lot& lot);
void addTrees(gfx::Node& group, const Lot& lot);
void addBuildings(gfx::Node& group, const Lot& lot);
void addMarina(gfx::Node& group, const Lot& lot);
void addFloodlights(gfx::Node& group, const Lot& lot);

}  // namespace f1
