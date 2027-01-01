#include "trackside.hpp"

namespace f1 {

using gfx::hex;
using gfx::Instances;
using gfx::Mat4;
using gfx::Material;

namespace {

constexpr double kGroundY = -2.2;
constexpr double kFrontWallM = 1.4, kTierRiseM = 1.15;
constexpr double kSeatSpacingM = 1.25, kSeatFill = 0.86;
constexpr double kRoofClearanceM = 3.6, kRoofPostSpacingM = 20;
constexpr double kRoofCover = 0.7;  // share of the stand's depth, from the back
constexpr double kFlagSpacingM = 18, kFlagPoleM = 5, kFlagWidthM = 3.2, kFlagHeightM = 2;
constexpr double kMinWindForHeading = 0.15;
// Farther than this a fan is under two pixels tall
constexpr double kFanDrawDistanceM = 900;

constexpr uint32_t kShirts[] = {0xd40000, 0xd40000, 0xff8000, 0xff8000, 0x1e2b5c, 0x00a19c, 0x006f62, 0x2173c6, 0xf2f2f2, 0x1a1a1a, 0xffd200, 0x6c7a89, 0xb6babd, 0x52e252};
constexpr uint32_t kSkins[] = {0xf1c27d, 0xe0ac69, 0xc68642, 0x8d5524, 0xffdbac, 0x6b4423};
constexpr uint32_t kFlagColors[] = {0xe10600, 0xff8000, 0x00a19c, 0x1e41ff, 0x006f62, 0xffd200, 0xffffff, 0x52e252};
constexpr uint32_t kSeatColors[] = {0x2f56b5, 0xb8323a, 0x23857a, 0x6a7385};
constexpr uint32_t kConcrete = 0x9aa1ab;

const std::string kCrowdMotion = R"(
vec4 fanOrigin = instanceMatrix * vec4(0.0, 0.0, 0.0, 1.0);
float fanSeed = fract(sin(dot(fanOrigin.xz, vec2(12.9898, 78.233))) * 43758.5453);
float bob = max(0.0, sin(uTime * (1.6 + fanSeed * 1.8) + fanSeed * 6.2831)) * 0.1;
float wave = smoothstep(0.92, 1.0, sin(uTime * 0.55 - (fanOrigin.x + fanOrigin.z) * 0.04)) * 0.65;
transformed.y += bob + wave;
)";

const std::string kFlagMotion = R"(
float along = clamp(position.x / 3.2, 0.0, 1.0);
vec4 flagOrigin = instanceMatrix * vec4(0.0, 0.0, 0.0, 1.0);
float phase = flagOrigin.x * 0.13 + flagOrigin.z * 0.07;
// In still air the flag swings down against the pole
float droop = -(1.0 - uWind) * 1.25;
float cd = cos(droop);
float sd = sin(droop);
transformed.xy = vec2(transformed.x * cd - transformed.y * sd, transformed.x * sd + transformed.y * cd);
transformed.z += sin(position.x * 1.9 - uTime * (2.0 + 9.0 * uWind) + phase) * (0.08 + 0.55 * uWind) * along;
)";

template <size_t N>
uint32_t pick(gfx::Random& random, const uint32_t (&list)[N]) {
  return list[size_t(random() * N)];
}

Instances copiesOf(const std::vector<Mat4>& matrices, const std::vector<uint32_t>& colors = {}) {
  Instances out = Instances::withCapacity(int(matrices.size()), !colors.empty());
  for (size_t i = 0; i < matrices.size(); i++) out.setMatrix(int(i), matrices[i]);
  for (size_t i = 0; i < colors.size(); i++) out.setColor(int(i), hex(colors[i]));
  return out;
}

gfx::Geometry raised(gfx::Geometry g, double height) {
  g.translate(0, height, 0);
  return g;
}

gfx::Geometry flagCloth() {
  gfx::Geometry cloth = gfx::plane(kFlagWidthM, kFlagHeightM, 12, 1);
  cloth.translate(kFlagWidthM / 2, -kFlagHeightM / 2, 0);
  return cloth;
}

}  // namespace

struct Trackside::Parts {
  std::vector<Mat4> tiers, roofs, posts, fans, poles;
  std::vector<uint32_t> tierColors, shirts, skins;
};

Trackside::Trackside(gfx::Node& parent) : group_(parent.addGroup()) {
  fanMaterial_ = gfx::share(Material{.shading = gfx::Shading::Lambert, .vertexCode = kCrowdMotion});
  flagMaterial_ = gfx::share(Material{.shading = gfx::Shading::Lambert, .side = gfx::Side::Double, .vertexCode = kFlagMotion});
  update(0, {}, 0, {});
}

void Trackside::layOut(const Grandstand& stand, double elevationScale, uint32_t seatColor, gfx::Random& random, Parts& parts) {
  const Mat4 frame = gfx::compose({stand.x, 0, stand.z}, gfx::axisAngle({0, 1, 0}, stand.yaw), {1, 1, 1});
  const auto place = [&](double x, double y, double z, Vec3 scale = {1, 1, 1}) { return frame * gfx::compose({x, y, z}, {}, scale); };
  const auto block = [&](double bottom, double top, double z, double width, double depth) { return place(0, (bottom + top) / 2, z, {width, top - bottom, depth}); };

  const double front = -stand.depth / 2, frontTop = stand.baseY * elevationScale + kFrontWallM;
  parts.tiers.push_back(block(kGroundY, frontTop, front - 0.2, stand.length, 0.4));
  parts.tierColors.push_back(kConcrete);
  double top = frontTop;
  for (int tier = 0; tier < stand.tiers; tier++) {
    top = frontTop + (tier + 1) * kTierRiseM;
    const double z = front + (tier + 0.5) * stand.tierDepth;
    parts.tiers.push_back(block(kGroundY, top, z, stand.length, stand.tierDepth));
    parts.tierColors.push_back(seatColor);
    for (double x = -stand.length / 2 + kSeatSpacingM / 2; x < stand.length / 2; x += kSeatSpacingM) {
      if (random() > kSeatFill) continue;
      parts.fans.push_back(place(x + (random() - 0.5) * 0.3, top, z + 0.2));
      parts.shirts.push_back(pick(random, kShirts));
      parts.skins.push_back(pick(random, kSkins));
    }
  }

  const double roofY = top + kRoofClearanceM, roofFront = stand.depth / 2 - stand.depth * kRoofCover;
  parts.roofs.push_back(block(roofY, roofY + 0.5, (roofFront + stand.depth / 2 + 0.6) / 2, stand.length + 2, stand.depth * kRoofCover + 0.6));
  for (double x = -stand.length / 2; x <= stand.length / 2 + 0.1; x += kRoofPostSpacingM) parts.posts.push_back(place(x, kGroundY, stand.depth / 2 + 0.3, {1, roofY - kGroundY, 1}));
  for (double x = -stand.length / 2 + kFlagSpacingM / 2; x < stand.length / 2; x += kFlagSpacingM) {
    parts.poles.push_back(place(x, roofY + 0.5, roofFront));
    flagTops_.push_back(gfx::transformPoint(frame, {x, roofY + 0.5 + kFlagPoleM - 0.1, roofFront}));
  }
}

void Trackside::rebuild(const Track&, const std::vector<Grandstand>& stands, double elevationScale) {
  group_->clear();
  fans_.clear();
  centres_.clear();
  flagTops_.clear();
  flags_ = nullptr;
  if (stands.empty()) return;
  Parts parts;
  for (size_t i = 0; i < stands.size(); i++) {
    gfx::Random random(uint32_t(1000 + int(i) * 97 + stands[i].trackIndex));
    layOut(stands[i], elevationScale, kSeatColors[i % std::size(kSeatColors)], random, parts);
    centres_.push_back({stands[i].x, stands[i].baseY * elevationScale, stands[i].z});
  }

  const auto roofMaterial = gfx::share(Material{.color = hex(0xdfe4ea), .roughness = 0.45, .metalness = 0.3});
  const auto unit = gfx::share(gfx::box());
  gfx::shadowed(group_->addInstances(unit, gfx::share(Material{.roughness = 0.85, .metalness = 0.05}), copiesOf(parts.tiers, parts.tierColors)));
  gfx::shadowed(group_->addInstances(unit, roofMaterial, copiesOf(parts.roofs)));
  group_->addInstances(gfx::share(raised(gfx::cylinder(0.22, 0.26, 1, 8), 0.5)), roofMaterial, copiesOf(parts.posts));
  fans_ = {group_->addInstances(gfx::share(raised(gfx::box(0.62, 1.05, 0.42), 0.55)), fanMaterial_, copiesOf(parts.fans, parts.shirts)),
           group_->addInstances(gfx::share(raised(gfx::box(0.36, 0.36, 0.36), 1.3)), fanMaterial_, copiesOf(parts.fans, parts.skins))};
  group_->addInstances(gfx::share(raised(gfx::cylinder(0.07, 0.09, kFlagPoleM, 6), kFlagPoleM / 2)), gfx::share(Material{.color = hex(0xb8c0cc), .roughness = 0.4, .metalness = 0.7}), copiesOf(parts.poles));

  Instances flags = Instances::withCapacity(int(flagTops_.size()), true);
  for (size_t i = 0; i < flagTops_.size(); i++) flags.setColor(int(i), hex(kFlagColors[i % std::size(kFlagColors)]));
  flags_ = group_->addInstances(gfx::share(flagCloth()), flagMaterial_, std::move(flags));
  placeFlags();
}

void Trackside::placeFlags() {
  const gfx::Quat turn = gfx::axisAngle({0, 1, 0}, flagHeading_);
  for (size_t i = 0; i < flagTops_.size(); i++) flags_->mesh->instances->setMatrix(int(i), gfx::compose(flagTops_[i], turn, {1, 1, 1}));
  flags_->mesh->instances->markChanged();
}

void Trackside::update(double dt, Vec3 wind, double strength, Vec3 cameraPosition) {
  time_ += dt;
  for (const auto& material : {fanMaterial_, flagMaterial_}) material->uniforms = {{"uTime", float(time_)}, {"uWind", float(strength)}};
  const bool isNear = std::any_of(centres_.begin(), centres_.end(), [&](Vec3 c) { return distance(c, cameraPosition) < kFanDrawDistanceM; });
  for (const auto& node : fans_) node->isVisible = isNear;
  if (!flags_ || std::hypot(wind.x, wind.z) < kMinWindForHeading) return;
  // The cloth hangs along local +x, so turn that downwind
  const double heading = std::atan2(-wind.z, wind.x);
  if (std::abs(heading - flagHeading_) < 0.01) return;
  flagHeading_ = heading;
  placeFlags();
}

}  // namespace f1
