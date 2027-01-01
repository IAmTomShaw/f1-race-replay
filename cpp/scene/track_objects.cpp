#include <limits>
#include <map>

#include "barriers.hpp"

namespace f1 {

using gfx::Node;

namespace {

/** Half of the space an object takes, across and along the road. */
struct Footprint {
  double w, d;
};

const std::map<std::string, Footprint> kFootprints{
    {"banked oval", {15, 39}}, {"canopies", {11, 31}}, {"castle", {10, 23}},  {"champions wall", {1, 14}}, {"covered stand", {13, 30}},
    {"memorial", {6, 7}},      {"paddock", {13, 38}},  {"pavilion", {11, 17}}, {"plaza", {16, 21}},         {"pontoon", {4, 18}},
    {"pool", {11, 25}},        {"terrace", {12, 24}},  {"wing roof", {14, 34}}};

/** What a builder needs: where to put parts, the object's colour and which way the road is. */
struct Build {
  Node& group;
  BoxPile& boxes;
  Footprint half;
  uint32_t color;
  int toward;  // -1 or 1 along local x
};

void addSign(Node& group, const std::string& title, double length, double x, double y, double z) {
  const auto node = group.addMesh(gfx::share(gfx::box(0.1, 0.75, length)), gfx::share(gfx::Material{.map = paintSign(title)}));
  node->position = {x, y, z};
  gfx::shadowed(node);
}

void buildStand(const Build& b, bool isCovered) {
  const int tiers = isCovered ? 8 : 5;
  const double run = b.half.w * 1.82 / tiers;
  for (int row = 0; row < tiers; row++) {
    const double x = (b.half.w - (row + 0.5) * run) * b.toward, height = 0.48 + row * 0.42;
    b.boxes.add(run + 0.08, height, b.half.d * 1.92, 0x9b9b96, x, height / 2, 0);
    b.boxes.add(run * 0.81, 0.2, b.half.d * 1.72, row % 3 == 2 ? 0xc9cecb : b.color, x, 0.55 + row * 0.42, 0);
  }
  if (!isCovered) return;
  for (const double z : {-0.83, 0.0, 0.83}) b.boxes.add(0.55, 5.9, 0.64, 0x68747a, -b.toward * b.half.w * 0.76, 2.95, z * b.half.d);
  b.boxes.add(b.half.w * 1.96, 0.47, b.half.d * 2, b.color, 0, 6.1, 0);
}

void buildPaddock(const Build& b, double roofTilt) {
  const auto [w, d] = b.half;
  b.boxes.add(w * 1.8, 4.2, d * 1.81, 0xb6b9b7, 0, 2.1, 0);
  b.boxes.add(w * 1.9, 1.1, d * 1.88, 0x627581, 0, 4.55, 0);
  b.boxes.add(w * 2, 0.52, d * 1.98, b.color, 0, 5.4, 0, roofTilt);
  for (double z = -d * 0.76; z <= d * 0.76; z += 6) b.boxes.add(0.2, 2.6, 3.8, 0x46545e, b.toward * w * 0.905, 1.35, z);
}

void buildCastle(const Build& b) {
  const double d = b.half.d;
  b.boxes.add(4.5, 5.8, d * 1.85, b.color, 0, 2.9, 0);
  for (double z = -d * 0.87; z <= d * 0.87; z += 3.4) b.boxes.add(4.65, 1.2, 1.55, b.color, 0, 6.35, z);
  std::vector<Placement> towers;
  for (const double z : {-d * 0.72, d * 0.72}) towers.push_back({{-b.toward * 1.2, 4.4, z}, {1, 1, 1}, 0, std::nullopt});
  gfx::shadowed(addPlacements(b.group, gfx::cylinder(4.15, 4.45, 8.8, 10), {.color = gfx::hex(b.color)}, towers), false, false);
}

void buildCanopies(const Build& b) {
  const auto [w, d] = b.half;
  std::vector<Placement> roofs;
  for (double z = -d * 0.68; z <= d * 0.69; z += 13.5) {
    b.boxes.add(w * 1.55, 0.2, 10, 0x9e9d85, 0, 0.1, z);
    for (const double x : {-6.4, 6.4}) b.boxes.add(0.3, 3.25, 0.3, 0xc2c7c5, x, 1.62, z);
    roofs.push_back({{0, 4.95, z}, {9.3, 3.7, 7.8}, kPi / 4, std::nullopt});
  }
  gfx::shadowed(addPlacements(b.group, gfx::cone(1, 1, 4), {.color = gfx::hex(b.color)}, roofs), false, false);
}

void buildPool(const Build& b) {
  const auto [w, d] = b.half;
  b.boxes.add(w * 2, 0.44, d * 2, 0xc7bdab, 0, 0.18, 0);
  b.boxes.add(w * 1.62, 0.07, d * 1.74, b.color, 0, 0.43, 0);
  for (double x = -0.6 * w; x <= w * 0.65; x += 2.65) b.boxes.add(0.09, 0.035, d * 1.7, 0xd6e5e5, x, 0.49, 0);
}

void buildPontoon(const Build& b) {
  const auto [w, d] = b.half;
  b.boxes.add(w * 1.8, 0.44, d * 1.92, b.color, 0, 0.23, 0);
  for (double z = -0.88 * d; z < d * 0.89; z += 3.25) {
    for (const int side : {-1, 1}) b.boxes.add(0.24, 1.1, 0.24, 0x817f73, side * w * 0.81, 0.56, z);
  }
}

void buildMemorial(const Build& b) {
  b.boxes.add(8.8, 0.25, 12, 0x969d91, 0, 0.12, 0);
  b.boxes.add(2.2, 0.9, 2.8, 0xa7a59b, 0, 0.63, 0);
  b.boxes.add(1.5, 0.12, 1.1, b.color, 0, 1.14, 0);
  addSign(b.group, "AYRTON SENNA", 4, b.toward * 2, 1.0, -1.4);
}

void buildBankedOval(const Build& b) {
  const auto [w, d] = b.half;
  b.boxes.add(w * 1.9, 0.54, d * 1.95, b.color, 0, 2.2, 0, b.toward * 0.27);
  b.boxes.add(0.85, 0.9, d * 1.91, 0xaaa497, -b.toward * w * 0.9, 5.6, 0);
  for (const double z : {-d * 0.73, 0.0, d * 0.73}) b.boxes.add(1.1, 4.2, 1.25, 0xa0998e, -b.toward * w * 0.72, 2, z);
}

void buildPlaza(const Build& b) {
  b.boxes.add(b.half.w * 2, 0.31, b.half.d * 2, b.color, 0, 0.15, 0);
  b.boxes.add(0.4, 10.8, 0.43, 0xe1e6e5, 0, 5.4, 0);
  for (const double x : {-8.3, 8.3}) b.boxes.add(4.8, 0.22, 20, 0x7097a4, x, 0.33, 0);
}

void buildPavilion(const Build& b) {
  const auto [w, d] = b.half;
  b.boxes.add(w * 1.81, 2.45, d * 1.74, 0x6d8794, 0, 1.24, 0);
  b.boxes.add(w * 2, 0.55, d * 1.89, b.color, 0, 2.92, 0, -b.toward * 0.16);
  for (const double z : {-d * 0.68, 0.0, d * 0.68}) b.boxes.add(0.38, 2.8, 0.38, 0xc0c5c1, b.toward * w * 0.8, 1.4, z);
}

void buildChampionsWall(const Build& b) {
  b.boxes.add(0.58, 1.2, b.half.d * 1.95, b.color, 0, 0.6, 0);
  addSign(b.group, "WALL OF CHAMPIONS", b.half.d * 1.6, b.toward * 0.33, 0.73, 0);
}

const std::map<std::string, void (*)(const Build&)> kBuilders{
    {"banked oval", buildBankedOval},
    {"canopies", buildCanopies},
    {"castle", buildCastle},
    {"champions wall", buildChampionsWall},
    {"covered stand", [](const Build& b) { buildStand(b, true); }},
    {"memorial", buildMemorial},
    {"paddock", [](const Build& b) { buildPaddock(b, 0); }},
    {"pavilion", buildPavilion},
    {"plaza", buildPlaza},
    {"pontoon", buildPontoon},
    {"pool", buildPool},
    {"terrace", [](const Build& b) { buildStand(b, false); }},
    {"wing roof", [](const Build& b) { buildPaddock(b, -b.toward * 0.19); }},
};

bool isNearStand(const std::vector<Grandstand>& stands, double x, double z, double radius) {
  return std::any_of(stands.begin(), stands.end(), [&](const Grandstand& s) {
    const double dx = x - s.x, dz = z - s.z, cosine = std::cos(s.yaw), sine = std::sin(s.yaw);
    const double along = std::max(0.0, std::abs(dx * cosine - dz * sine) - s.length / 2);
    const double across = std::max(0.0, std::abs(dx * sine + dz * cosine) - s.depth / 2);
    return std::hypot(along, across) < radius;
  });
}

int turnIndex(const Track& track, const TrackObject& spec) {
  const auto corner = std::find_if(track.corners.begin(), track.corners.end(), [&](const Corner& c) { return !spec.turn.empty() && c.number == spec.turn; });
  if (corner == track.corners.end()) return std::min(track.size() - 1, int(std::floor(track.size() * spec.lap)));
  double best = std::numeric_limits<double>::infinity();
  int index = 0;
  for (int i = 0; i < track.size(); i++) {
    const double dx = track.x[size_t(i)] - corner->x, dz = track.z[size_t(i)] - corner->z;
    if (dx * dx + dz * dz >= best) continue;
    best = dx * dx + dz * dz;
    index = i;
  }
  return index;
}

struct Fit {
  RoadFrame frame;
  Site site;
  int toward;
};

bool isFootprintClear(const Track& track, const RoadFrame& f, Footprint half, double x, double z, double clearance) {
  for (double across = -half.w; across <= half.w + 0.1; across += half.w) {
    for (double along = -half.d; along <= half.d + 0.1; along += half.d / 2) {
      if (!clearOfRoad(track, x + f.tz * across + f.tx * along, z - f.tx * across + f.tz * along, clearance)) return false;
    }
  }
  return true;
}

std::optional<Fit> tryPlace(const Track& track, const TrackObject& spec, const ObjectContext& context, const RoadFrame& frame, Footprint half, double shoulder, int side) {
  const double radius = std::hypot(half.w, half.d), offset = context.wallOffset + half.w + shoulder;
  const double x = frame.x + frame.tz * side * offset, z = frame.z - frame.tx * side * offset;
  if (isNearStand(context.stands, x, z, radius) || !isClearOfSites(context.sites, x, z, radius)) return std::nullopt;
  if (!isFootprintClear(track, frame, half, x, z, context.roadClearance)) return std::nullopt;
  const double ground = context.heightAt(x, z);
  const bool isPontoon = spec.kind == "pontoon";
  if (context.waterLevel && ground < *context.waterLevel + 0.25 && !isPontoon) return std::nullopt;
  const double y = isPontoon && context.waterLevel ? std::max(ground, *context.waterLevel) : ground;
  return Fit{frame, {x, y, z, radius}, -side};
}

/** The nearest free place beside the road, or nothing. */
std::optional<Fit> fitBeside(const Track& track, const TrackObject& spec, const ObjectContext& context) {
  const Footprint half = kFootprints.at(spec.kind);
  const int n = track.size(), turn = turnIndex(track, spec);
  const std::vector<double> shoulders = spec.kind == "champions wall" ? std::vector<double>{0.5, 3, 9, 22} : std::vector<double>{3, 12, 25, 52, 82, 125, 170};
  for (const int shift : {0, 5, -5, 14, -14, 27, -27, 48, -48, 85, -85, 125, -125}) {
    const RoadFrame frame = roadFrame(track, ((turn + shift) % n + n) % n);
    for (const double shoulder : shoulders) {
      for (const int side : {1, -1}) {
        if (const auto fit = tryPlace(track, spec, context, frame, half, shoulder, side)) return fit;
      }
    }
  }
  return std::nullopt;
}

/** False where a higher part of the circuit runs through the space the crossing needs. */
bool isClearAbove(const Track& track, const RoadFrame& f, double width, double depth) {
  for (int i = 0; i < track.size(); i++) {
    if (track.heightAt(i) <= f.y + 1.3) continue;
    const double dx = track.x[size_t(i)] - f.x, dz = track.z[size_t(i)] - f.z;
    if (std::abs(dx * f.tz - dz * f.tx) <= width + 8 && std::abs(dx * f.tx + dz * f.tz) <= depth / 2 + 8) return false;
  }
  return true;
}

bool areLegsClear(const Track& track, const RoadFrame& f, double width, double depth, const ObjectContext& context) {
  for (const int side : {-1, 1}) {
    for (const double along : {-depth / 2, depth / 2}) {
      const double x = f.x + f.tz * side * width + f.tx * along, z = f.z - f.tx * side * width + f.tz * along;
      if (!clearOfRoad(track, x, z, context.roadClearance + 0.85) || isNearStand(context.stands, x, z, 1.5)) return false;
    }
  }
  return true;
}

gfx::Mat4 placeAt(double x, double y, double z, const RoadFrame& f) { return gfx::compose({x, y, z}, gfx::axisAngle({0, 1, 0}, std::atan2(f.tx, f.tz)), {1, 1, 1}); }

/** A bridge or tunnel roof over the road. */
void addCrossing(BoxPile& pile, const Track& track, const TrackObject& spec, const ObjectContext& context) {
  constexpr double kHeight = 5.5;
  const bool isTunnel = spec.kind == "tunnel canopy";
  const double depth = isTunnel ? 25 : 5.5, width = context.wallOffset + 2.7;
  const int n = track.size(), turn = turnIndex(track, spec);
  for (const int shift : {0, -6, 6, -15, 15, -24, 24, -40, 40}) {
    const RoadFrame frame = roadFrame(track, ((turn + shift) % n + n) % n);
    if (!areLegsClear(track, frame, width, depth, context) || !isClearAbove(track, frame, width, depth)) continue;
    BoxPile parts;
    for (const int side : {-1, 1}) {
      for (const double z : {-depth / 2, depth / 2}) parts.add(1.25, kHeight + 2.5, 1.3, spec.color, side * width, (kHeight - 2.5) / 2, z);
      if (!isTunnel) parts.add(width * 2 + 1.1, 0.65, 0.2, 0x6e786f, 0, kHeight + 1, side * depth / 2);
    }
    parts.add(width * 2 + 1.3, isTunnel ? 0.5 : 0.8, depth + 1.4, spec.color, 0, kHeight + 0.35, 0);
    pile.append(parts, placeAt(frame.x, frame.y, frame.z, frame));
    return;
  }
}

}  // namespace

std::vector<Site> addTrackObjects(Node& group, const Track& track, const std::vector<TrackObject>& objects, const ObjectContext& given) {
  ObjectContext context = given;
  BoxPile pile;
  for (const TrackObject& spec : objects) {
    if (spec.kind == "tunnel canopy" || spec.kind == "pedestrian bridge") {
      addCrossing(pile, track, spec, context);
      continue;
    }
    if (!kBuilders.contains(spec.kind)) continue;
    const auto fit = fitBeside(track, spec, context);
    if (!fit) continue;
    const gfx::NodePtr node = group.addGroup();
    node->position = {fit->site.x, fit->site.y, fit->site.z};
    node->rotation = gfx::axisAngle({0, 1, 0}, std::atan2(fit->frame.tx, fit->frame.tz));
    BoxPile parts;
    kBuilders.at(spec.kind)({*node, parts, kFootprints.at(spec.kind), spec.color, fit->toward});
    pile.append(parts, placeAt(fit->site.x, fit->site.y, fit->site.z, fit->frame));
    context.sites.push_back(fit->site);
  }
  pile.addTo(group);
  return context.sites;
}

}  // namespace f1
