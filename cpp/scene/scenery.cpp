#include "scenery.hpp"

namespace f1 {

namespace {

constexpr double kNoGroundLevel = -2.15;

gfx::NodePtr addWater(gfx::Node& group, const WaterLayout& layout, double span) {
  const double size = span + 2300, repeat = roundHalfUp(size / 54);
  const auto node = group.addMesh(gfx::share(gfx::plane(size, size)), gfx::share(gfx::Material{.color = gfx::hex(layout.water.color), .roughness = 0.43, .metalness = 0.22, .map = paintWater(), .mapRepeat = {repeat, repeat}}));
  node->rotation = gfx::axisAngle({1, 0, 0}, -kPi / 2);
  node->position = {layout.centreX, kSeaLevel, layout.centreZ};
  return node;
}

}  // namespace

void Scenery::addLand(const Session& session, const WaterLayout* water, double span) {
  terrain_ = std::make_unique<Terrain>(session, venue_, water, span);
  gfx::Material land{.hasVertexColors = true};
  surfaces_.applyAll(land, "ground");
  gfx::shadowed(group_->addMesh(terrain_->geometry(), gfx::share(land)), false);

  soft_ = std::make_unique<SoftGround>(session, venue_, water, *terrain_);
  gfx::Material soil{.roughness = 0.96, .metalness = 0.02, .hasVertexColors = true, .polygonOffset = {-0.5, -1}};
  surfaces_.applyAll(soil, "ground");
  softNode_ = gfx::shadowed(group_->addMesh(soft_->geometry(), gfx::share(soil)));
  softNode_->isVisible = isSoftEnabled_;
}

void Scenery::rebuild(const Session& session, const std::vector<Grandstand>& stands, double span, double elevationScale) {
  group_->clear();
  venue_.profile = venueProfile(session.info);
  venue_.details = circuitDetails(venue_.profile.id);
  venue_.isNight = !session.weather.empty() && session.weather.front().condition.isNight;

  std::optional<WaterLayout> layout;
  if (venue_.profile.water) layout.emplace(*venue_.profile.water, session.track, session.bounds);
  const WaterLayout* water = layout ? &*layout : nullptr;
  addLand(session, water, span);
  water_ = water ? addWater(*group_, *water, span) : nullptr;

  Lot lot{session, venue_, *terrain_, water, stands, {}};
  if (water && water->isHarbour()) addMarina(*group_, lot);
  const std::optional<Site> landmark = findLandmarkSite(lot);
  if (landmark) lot.sites.push_back(*landmark);

  const auto heightAt = [this](double x, double z) { return terrain_->heightAt(x, z); };
  const std::optional<double> waterLevel = water ? std::optional(kSeaLevel) : std::nullopt;
  const double halfRoad = session.track.widthM / 2;
  lot.sites = addTrackObjects(*group_, session.track, venue_.details.objects, {heightAt, halfRoad + kKerbWidthM + 2, halfRoad + venue_.details.barrier.setback, lot.sites, stands, waterLevel});
  // CSV meshes already have node-specific runoff and walls.
  if (!session.hasCircuitCSV)
    addCircuitBarriers(*group_, surfaces_, session.track, venue_.details, heightAt, lot.sites, waterLevel);
  if (!venue_.profile.city.empty()) addBuildings(*group_, lot);
  if (venue_.profile.trees > 0) addTrees(*group_, lot);
  if (venue_.profile.floodlights) addFloodlights(*group_, lot);
  if (landmark) group_->add(buildLandmark(venue_.profile.landmark))->position = {landmark->x, landmark->y - 0.25, landmark->z};
  setElevationScale(elevationScale);
}

void Scenery::setSoftGroundEnabled(bool isEnabled) {
  isSoftEnabled_ = isEnabled;
  if (softNode_) softNode_->isVisible = isEnabled;
}

void Scenery::imprintWheel(const WheelImprint& imprint) {
  if (isSoftEnabled_ && soft_) soft_->field.imprintWheel(imprint);
}

void Scenery::sculpt(const SculptBrush& brush, double wetness) {
  if (isSoftEnabled_ && soft_ && soft_->field.sculptAt(brush)) soft_->sync(wetness);
}

std::pair<double, double> Scenery::softGroundRange() const {
  if (!soft_ || soft_->field.deltas.empty()) return {0, 0};
  const auto [lowest, highest] = std::minmax_element(soft_->field.deltas.begin(), soft_->field.deltas.end());
  return {*lowest, *highest};
}

void Scenery::resetSoftGround() {
  if (!soft_) return;
  soft_->field.reset();
  soft_->sync(0);
}

void Scenery::sync(double wetness) {
  if (soft_) soft_->sync(wetness);
}

TerrainSample Scenery::softGroundAt(double x, double z) const { return isSoftEnabled_ && soft_ ? soft_->field.sample(x, z) : TerrainSample{}; }

std::optional<Vec3> Scenery::pickSoftGround(const gfx::Ray& ray) const {
  if (!isSoftEnabled_ || !soft_) return std::nullopt;
  const gfx::Mat4 toLocal = gfx::inverse(gfx::compose(group_->position, group_->rotation, group_->scale));
  const auto t = soft_->geometry()->intersect({gfx::transformPoint(toLocal, ray.origin), gfx::transformVector(toLocal, ray.direction)});
  if (!t) return std::nullopt;
  return ray.origin + ray.direction * *t;
}

double Scenery::groundLevel(double x, double z) const {
  if (!terrain_) return kNoGroundLevel;
  return (terrain_->heightAt(x, z) + softGroundAt(x, z).deltaY) * group_->scale.y - 0.3;
}

}  // namespace f1
