#include "scatter.hpp"

#include <limits>

namespace f1 {

RoadSample sampleRoad(const Track& track, double x, double z, double safetyRadius) {
  double nearestSq = std::numeric_limits<double>::infinity();
  RoadSample out{0, 0, nearestSq};
  for (size_t i = 0; i < track.x.size(); i++) {
    const double dx = x - track.x[i], dz = z - track.z[i];
    const double distanceSq = dx * dx + dz * dz;
    if (distanceSq < nearestSq) {
      nearestSq = distanceSq;
      out.elevation = track.y[i];
    }
    if (distanceSq < safetyRadius * safetyRadius) out.roadFloor = std::min(out.roadFloor, track.y[i]);
  }
  out.distance = std::sqrt(nearestSq);
  return out;
}

bool isInsideCircuit(const Track& track, double x, double z) {
  bool isInside = false;
  const size_t n = track.x.size();
  for (size_t i = 0; i < n; i++) {
    const size_t j = (i + n - 1) % n;
    if ((track.z[i] > z) == (track.z[j] > z)) continue;
    const double crossing = track.x[i] + (z - track.z[i]) * (track.x[j] - track.x[i]) / (track.z[j] - track.z[i]);
    if (x < crossing) isInside = !isInside;
  }
  return isInside;
}

bool isClearOfStands(const std::vector<Grandstand>& stands, double x, double z, double margin) {
  return std::all_of(stands.begin(), stands.end(), [&](const Grandstand& s) { return std::hypot(x - s.x, z - s.z) >= s.length / 2 + margin; });
}

bool isClearOfSites(const std::vector<Site>& sites, double x, double z, double margin) {
  return std::all_of(sites.begin(), sites.end(), [&](const Site& s) { return std::hypot(x - s.x, z - s.z) >= s.radius + margin; });
}

gfx::NodePtr addPlacements(gfx::Node& group, gfx::Geometry geometry, gfx::Material material, const std::vector<Placement>& parts) {
  if (parts.empty()) return nullptr;
  auto copies = gfx::Instances::withCapacity(int(parts.size()), parts.front().tint.has_value());
  for (size_t i = 0; i < parts.size(); i++) {
    const Placement& p = parts[i];
    copies.setMatrix(int(i), gfx::compose(p.centre, gfx::axisAngle({0, 1, 0}, p.yaw), p.size));
    if (p.tint) copies.setColor(int(i), gfx::hex(*p.tint));
  }
  return gfx::shadowed(group.addInstances(gfx::share(std::move(geometry)), gfx::share(std::move(material)), std::move(copies)));
}

void BoxPile::add(double w, double h, double d, uint32_t color, double x, double y, double z, double tilt) {
  boxes_.push_back({gfx::compose({x, y, z}, gfx::axisAngle({0, 0, 1}, tilt), {w, h, d}), color});
}

void BoxPile::append(const BoxPile& other, const gfx::Mat4& place) {
  for (const Box& b : other.boxes_) boxes_.push_back({place * b.matrix, b.color});
}

void BoxPile::addTo(gfx::Node& group, const gfx::Mat4& place) const {
  if (boxes_.empty()) return;
  auto copies = gfx::Instances::withCapacity(int(boxes_.size()), true);
  for (size_t i = 0; i < boxes_.size(); i++) {
    copies.setMatrix(int(i), place * boxes_[i].matrix);
    copies.setColor(int(i), gfx::hex(boxes_[i].color));
  }
  gfx::shadowed(group.addInstances(gfx::share(gfx::box()), gfx::share(gfx::Material{.roughness = 0.82}), std::move(copies)));
}

}  // namespace f1
