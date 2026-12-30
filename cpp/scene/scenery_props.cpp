#include <map>

#include "scenery.hpp"

namespace f1 {

using gfx::hex;
using gfx::Material;

namespace {

constexpr uint32_t kTreeColors[] = {0x3e6335, 0x55743b, 0x36573a, 0x647c40, 0x285239};
const std::vector<uint32_t> kWallColors{0xf0d4ae, 0xe3ad90, 0xd8bd9f, 0xe9dfca, 0xd6c4ad, 0xf2ddaf};
const std::vector<uint32_t> kModernColors{0xc6c7c1, 0xb1bdc7, 0x96acb5, 0xe0d6bc, 0x97a2a9};

struct CityStyle {
  double step, clearance, height;
  uint32_t roof;
  bool isOutside = false, isModern = false;
};

const std::map<std::string, CityStyle> kCities{
    {"harbour", {41, 33, 22, 0xa56850}},
    {"village", {77, 108, 7, 0xa46951, true}},
    {"skyline", {55, 150, 36, 0x818184, true}},
    {"coastal", {54, 55, 38, 0x909a9e, false, true}},
    {"modern", {67, 90, 22, 0xa6a598, false, true}},
    {"marina", {79, 63, 14, 0xb6b3a0, false, true}},
    {"strip", {63, 38, 64, 0x9e97a9, false, true}},
};

const CityStyle* cityOf(const Venue& venue) {
  const auto it = kCities.find(venue.profile.city);
  return it == kCities.end() ? nullptr : &it->second;
}

/** Position on the lap where a landmark belongs, as a fraction; none for the middle of the infield. */
const std::map<std::string, double> kLandmarkLap{{"observation tower", 0.72}, {"ferris wheel", 0.94}, {"flyer", 0.88}, {"sphere", 0.25}, {"marina hotel", 0.86}, {"exhibition halls", 0.04}};

Vec3 landmarkAnchor(const std::string& name, const Track& track, const Bounds& b) {
  const auto lap = kLandmarkLap.find(name);
  if (lap != kLandmarkLap.end()) {
    const size_t i = size_t(std::floor(track.size() * lap->second));
    return {track.x[i], 0, track.z[i]};
  }
  Vec3 centre{(b.minX + b.maxX) / 2, 0, (b.minZ + b.maxZ) / 2};
  if (name == "sakhir tower") centre = centre + Vec3{(b.maxX - b.minX) * 0.22, 0, (b.maxZ - b.minZ) * 0.39};
  return centre;
}

}  // namespace

std::optional<Site> findLandmarkSite(const Lot& lot) {
  const std::string& name = lot.venue.profile.landmark;
  const double radius = landmarkRadius(name);
  if (radius == 0) return std::nullopt;
  const Track& track = lot.session.track;
  const Vec3 anchor = landmarkAnchor(name, track, lot.session.bounds);
  // Spiral outwards until it fits
  for (double offset = 0; offset <= radius + 360; offset += 27) {
    const int directions = offset == 0 ? 1 : 12;
    for (int i = 0; i < directions; i++) {
      const double angle = i * 2 * kPi / directions;
      const double x = anchor.x + std::cos(angle) * offset, z = anchor.z + std::sin(angle) * offset;
      if (sampleRoad(track, x, z).distance < radius + track.widthM / 2 + 8 || !isClearOfStands(lot.stands, x, z, radius)) continue;
      const double y = lot.terrain.heightAt(x, z);
      if (lot.isUnderwater(y) || (lot.water && lot.water->distanceAt(x, z) > -radius * 0.5)) continue;
      return Site{x, y, z, radius};
    }
  }
  return std::nullopt;
}

void addTrees(gfx::Node& group, const Lot& lot) {
  constexpr double kMargin = 270;
  std::vector<Placement> trunks, crowns;
  const double step = lot.venue.profile.trees;
  const CityStyle* city = cityOf(lot.venue);
  const Bounds& b = lot.session.bounds;
  for (double z = b.minZ - kMargin; z < b.maxZ + kMargin; z += step) {
    for (double x = b.minX - kMargin; x < b.maxX + kMargin; x += step) {
      const double seed = randomAt(x, z);
      if (seed < (step < 32 ? 0.2 : 0.46)) continue;
      const double px = x + (randomAt(z, x) - 0.5) * step * 0.9, pz = z + (seed - 0.5) * step * 0.9;
      const double distance = sampleRoad(lot.session.track, px, pz).distance;
      if (distance < 22 || !lot.isFree(px, pz)) continue;
      const double y = lot.terrain.heightAt(px, pz);
      if (lot.isUnderwater(y) || (city && distance > city->clearance - 1 && seed < 0.85)) continue;
      const double height = 3 + seed * 6.7, crown = height * 0.8;
      const uint32_t tint = kTreeColors[size_t(randomAt(x + 3, z) * std::size(kTreeColors))];
      trunks.push_back({{px, y + height * 0.28, pz}, {0.7, height * 0.65, 0.7}, 0, std::nullopt});
      crowns.push_back({{px, y + height * 0.71, pz}, {crown, height * 0.66, crown}, 0, tint});
      crowns.push_back({{px + crown * 0.28, y + height * 0.55, pz - crown * 0.2}, {crown * 0.8, height * 0.46, crown * 0.86}, 0, tint});
    }
  }
  addPlacements(group, gfx::cylinder(0.3, 0.52, 1, 5), {.color = hex(0x675844)}, trunks);
  addPlacements(group, gfx::icosahedron(0.5, 1), {}, crowns);
}

void addBuildings(gfx::Node& group, const Lot& lot) {
  const CityStyle* style = cityOf(lot.venue);
  if (!style) return;
  std::vector<Placement> walls, roofs;
  const std::vector<uint32_t>& palette = style->isModern ? kModernColors : kWallColors;
  const Bounds& b = lot.session.bounds;
  for (double z = b.minZ - 425; z < b.maxZ + 425; z += style->step) {
    for (double x = b.minX - 320; x < b.maxX + 320; x += style->step) {
      const double seed = randomAt(x, z), px = x + (seed - 0.5) * 12;
      const double distance = sampleRoad(lot.session.track, px, z).distance;
      if (seed < 0.2 || distance < style->clearance || (style->isOutside && isInsideCircuit(lot.session.track, px, z))) continue;
      const double base = lot.terrain.heightAt(px, z);
      if (lot.isUnderwater(base) || !lot.isFree(px, z, 12, 24)) continue;
      const double w = 15 + seed * 18, d = 13 + seed * 14;
      const double tallest = style->isOutside ? lerp(5, style->height, smoothstep(150, 620, distance)) : style->height;
      const double h = 8 + seed * seed * tallest;
      walls.push_back({{px, base + h / 2 - 1, z}, {w, h + 2, d}, 0, palette[size_t(randomAt(x + 7, z) * double(palette.size()))]});
      roofs.push_back({{px, base + h + 1.25, z}, {w + 1.5, style->isModern ? 1.4 : 3.2, d + 1.5}, kPi / 4, std::nullopt});
    }
  }
  addPlacements(group, gfx::box(), {.roughness = 0.86, .map = paintFacade()}, walls);
  addPlacements(group, gfx::cylinder(0.63, 0.71, 1, 4), {.color = hex(style->roof), .roughness = 0.92}, roofs);
}

void addMarina(gfx::Node& group, const Lot& lot) {
  std::vector<Placement> docks, hulls, cabins;
  const auto isAfloat = [&](double x, double z, double clearance) { return lot.terrain.heightAt(x, z) <= kSeaLevel && sampleRoad(lot.session.track, x, z).distance >= clearance; };
  for (double mooring = -300; mooring <= -93; mooring += 44) {
    const Vec3 dock = lot.water->fromHarbour(mooring, -3 + (mooring + 280) * 0.14);
    if (!isAfloat(dock.x, dock.z, 40)) continue;
    docks.push_back({{dock.x, kSeaLevel + 0.35, dock.z}, {3.2, 0.55, 36}, 0, std::nullopt});
    for (int slot = -1; slot <= 1; slot++) {
      const double x = dock.x + (slot % 2 ? -9 : 9), z = dock.z + slot * 12;
      if (!isAfloat(x, z, 26)) continue;
      hulls.push_back({{x, kSeaLevel + 0.6, z}, {15.5, 1.6, 4.5}, 0, std::nullopt});
      cabins.push_back({{x - 1.5, kSeaLevel + 1.8, z}, {6.3, 1.25, 3.1}, 0, std::nullopt});
    }
  }
  addPlacements(group, gfx::box(), {.color = hex(0xa89376)}, docks);
  addPlacements(group, gfx::sphere(0.5, 14, 8), {.color = hex(0xf2ede4)}, hulls);
  addPlacements(group, gfx::box(), {.color = hex(0xe8e5da)}, cabins);
}

void addFloodlights(gfx::Node& group, const Lot& lot) {
  constexpr double kOffset = 37, kHeight = 17;
  std::vector<Placement> poles, housings, lamps;
  const Track& track = lot.session.track;
  const size_t n = track.x.size();
  for (size_t i = 0; i < n; i += 38) {
    const size_t next = (i + 1) % n;
    const double dx = track.x[next] - track.x[i], dz = track.z[next] - track.z[i];
    const double span = std::hypot(dx, dz), length = span > 0 ? span : 1;
    for (const int side : {-1, 1}) {
      const double x = track.x[i] - kOffset * side * dz / length, z = track.z[i] + kOffset * side * dx / length;
      if (sampleRoad(track, x, z).distance < 21 || !lot.isFree(x, z)) continue;
      const double y = lot.terrain.heightAt(x, z);
      if (lot.isUnderwater(y)) continue;
      poles.push_back({{x, y + kHeight / 2, z}, {0.8, kHeight, 0.8}, 0, std::nullopt});
      const double yaw = std::atan2(-dz, dx);
      const Vec3 centre{x, y + kHeight, z};
      housings.push_back({centre, {8.5, 1.45, 0.6}, yaw});
      const Vec3 tangent{dx / length, 0, dz / length};
      const Vec3 inward{side * dz / length, 0, -side * dx / length};
      for (int column = -4; column <= 4; column++) {
        for (double row : {-0.31, 0.31}) {
          const Vec3 lens = centre + tangent * (column * 0.92) + inward * 0.32 + Vec3{0, row, 0};
          lamps.push_back({lens, {0.81, 0.5, 0.09}, yaw});
        }
      }
    }
  }
  addPlacements(group, gfx::cylinder(0.35, 0.65, 1, 6), {.color = hex(0x777c83)}, poles);
  addPlacements(group, gfx::box(), {.color = hex(0x353e48), .roughness = 0.36, .metalness = 0.78}, housings);
  const auto lenses = addPlacements(group, gfx::box(),
      {.color = hex(0xd5e0ea), .emissive = hex(0xffefd4) * (lot.venue.isNight ? 7.5 : 0.25), .roughness = 0.17}, lamps);
  if (lenses) lenses->mesh->castsShadow = false;
}

}  // namespace f1
