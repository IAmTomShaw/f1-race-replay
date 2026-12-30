#pragma once
#include "random.hpp"
#include "scatter.hpp"

namespace f1 {

/** Grandstands: tiers, roofs, thousands of fans who bob and do the wave, and flags in the wind. */
class Trackside {
 public:
  explicit Trackside(gfx::Node& parent);

  void rebuild(const Track& track, const std::vector<Grandstand>& stands, double elevationScale);
  /** @param wind metres per second along x and z; `strength` is 0..1 */
  void update(double dt, Vec3 wind, double strength, Vec3 cameraPosition);
  void setVisible(bool isVisible) { group_->isVisible = isVisible; }
  bool isVisible() const { return group_->isVisible; }
  const std::vector<Vec3>& standCentres() const { return centres_; }

 private:
  struct Parts;
  void layOut(const Grandstand& stand, double elevationScale, uint32_t seatColor, gfx::Random& random, Parts& parts);
  void placeFlags();

  gfx::NodePtr group_, flags_;
  std::vector<gfx::NodePtr> fans_;
  gfx::MaterialPtr fanMaterial_, flagMaterial_;
  std::vector<Vec3> centres_, flagTops_;
  double time_ = 0, flagHeading_ = 0;
};

}  // namespace f1
