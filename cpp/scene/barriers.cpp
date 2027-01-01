#include "barriers.hpp"

#include "surfaces.hpp"

namespace f1 {

using gfx::Material;
using gfx::Side;

namespace {

constexpr double kWallTop = 0.66, kFenceTop = 1.86;

/** Triangles gathered as loose faces, with u along the track and v across each face. */
struct Faces {
  std::vector<float> positions, uvs;

  void add(Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
    for (const Vec3 p : {a, b, c, a, c, d}) positions.insert(positions.end(), {float(p.x), float(p.y), float(p.z)});
  }
  void addUv(double u0, double u1, double v0, double v1) {
    for (const auto& [u, v] : {std::pair{u0, v0}, {u1, v0}, {u1, v1}, {u0, v0}, {u1, v1}, {u0, v1}}) uvs.insert(uvs.end(), {float(u), float(v)});
  }
};

void addMesh(gfx::Node& group, Faces faces, Material material, bool castsShadow) {
  if (faces.positions.empty()) return;
  gfx::Geometry g;
  g.positions = std::move(faces.positions);
  g.uvs = std::move(faces.uvs);
  g.computeNormals();
  gfx::shadowed(group.addMesh(gfx::share(std::move(g)), gfx::share(std::move(material))), castsShadow);
}

/** `height` above the edge of the road and `lateral` metres outwards. */
Vec3 at(const EdgePoint& p, double height, double lateral = 0) { return {p.x + p.nx * lateral, p.y + height, p.z + p.nz * lateral}; }

struct Span {
  const EdgePoint &a, &b;
  double startM, endM;        // along the lap
  double groundA, groundB;    // heights of the land below
};

void addWall(Faces& out, const Span& s, double tile) {
  const Vec3 footA = at(s.a, s.groundA - s.a.y, -0.32), footB = at(s.b, s.groundB - s.b.y, -0.32);
  const Vec3 nearA = at(s.a, kWallTop, -0.23), nearB = at(s.b, kWallTop, -0.23);
  const Vec3 farA = at(s.a, kWallTop, 0.25), farB = at(s.b, kWallTop, 0.25);
  out.add(footA, footB, nearB, nearA);
  out.add(nearA, nearB, farB, farA);
  out.add(farA, farB, at(s.b, s.groundB - s.b.y, 0.32), at(s.a, s.groundA - s.a.y, 0.32));
  const double height = kWallTop + s.a.y - s.groundA;
  constexpr double kTopWidth = 0.48;
  for (const auto& [v0, v1] : {std::pair{0.0, height}, {height, height + kTopWidth}, {height, 0.0}}) out.addUv(s.startM / tile, s.endM / tile, v0 / tile, v1 / tile);
}

void addRails(Faces& out, const Span& s, double tile) {
  for (const double rail : {0.23, 0.48}) {
    const double top = rail + 0.14;
    out.add(at(s.a, rail, -0.11), at(s.b, rail, -0.11), at(s.b, top, -0.11), at(s.a, top, -0.11));
    out.add(at(s.a, top, -0.11), at(s.b, top, -0.11), at(s.b, top, 0.09), at(s.a, top, 0.09));
    out.addUv(s.startM / tile, s.endM / tile, rail / tile, top / tile);
    out.addUv(s.startM / tile, s.endM / tile, top / tile, (rail + 0.34) / tile);
  }
}

void addBarriers(gfx::Node& group, SurfaceLibrary& surfaces, const Track& track, const std::vector<EdgeSegment>& segments, const BarrierStyle& barrier, const HeightAt& heightAt) {
  const int n = track.size();
  const double lap = track.lengthM > 0 ? track.lengthM : n * 4;
  const std::string surface = barrier.hasWall ? "concrete" : "metal";
  const double tile = surfaceRecipe(surface).tileM;
  const int postSpacing = std::max(1, int(roundHalfUp(n * 11 / lap)));
  Faces solid, wire;
  std::vector<Placement> posts;
  for (const auto& [a, b, side] : segments) {
    const int endIndex = b.index ? b.index : n;
    const Span span{a, b, a.index * lap / n, endIndex * lap / n, std::min(a.y - 0.05, heightAt(a.x, a.z) - 0.08), std::min(b.y - 0.05, heightAt(b.x, b.z) - 0.08)};
    if (barrier.hasWall) addWall(solid, span, tile);
    else addRails(solid, span, tile);
    if (barrier.hasFence) {
      wire.add(at(a, kWallTop, 0.15), at(b, kWallTop, 0.15), at(b, kFenceTop, 0.31), at(a, kFenceTop, 0.31));
      wire.addUv(span.startM / 3.2, span.endM / 3.2, 0, 1);
    }
    if (a.index / postSpacing == endIndex / postSpacing) continue;
    const double top = a.y + (barrier.hasFence ? kFenceTop + 0.04 : kWallTop);
    posts.push_back({{a.x + a.nx * 0.15, (span.groundA + top) / 2, a.z + a.nz * 0.15}, {0.18, top - span.groundA, 0.18}, 0, std::nullopt});
  }

  Material solidMaterial{.color = gfx::hex(barrier.hasWall ? 0xb9b8b1 : 0xadb9bd), .roughness = barrier.hasWall ? 1 : 0.6, .metalness = barrier.hasWall ? 0 : 0.44, .side = Side::Double};
  surfaces.applyAll(solidMaterial, surface);
  addMesh(group, std::move(solid), std::move(solidMaterial), true);
  if (barrier.hasFence) addMesh(group, std::move(wire), {.roughness = 0.65, .metalness = 0.65, .map = paintFence(), .alphaTest = 0.4, .side = Side::Double}, true);
  if (const auto node = addPlacements(group, gfx::box(), {.color = gfx::hex(0x667076)}, posts)) gfx::shadowed(node, false, false);
}

bool isOuterTurn(const Track& track, const EdgePoint& point, int side) {
  const int n = track.size();
  const RoadFrame before = roadFrame(track, (point.index + n - 8) % n), after = roadFrame(track, (point.index + 8) % n);
  return (before.tx * after.tz - before.tz * after.tx) * -side > 0.12;
}

/** A point between the edge of the kerb (0) and the barrier (1). */
Vec3 runoffPoint(const EdgePoint& p, double f) { return {lerp(p.edgeX, p.x, f), p.y - 0.035, lerp(p.edgeZ, p.z, f)}; }

void addRunoff(gfx::Node& group, SurfaceLibrary& surfaces, const Track& track, const std::vector<EdgeSegment>& segments, const std::string& style) {
  const bool isPainted = style == "red-blue";
  const std::vector<uint32_t> colors = isPainted ? std::vector<uint32_t>{0x444c56, 0x2b5e9a, 0x454f61, 0x994048, 0x4b5660} : std::vector<uint32_t>{0xb59a73};
  const double count = double(colors.size()), edge = track.widthM / 2 + kKerbWidthM;
  std::vector<Faces> strips(colors.size());
  for (const auto& [a, b, side] : segments) {
    if (style == "gravel" && !isOuterTurn(track, a, side)) continue;
    if (!clearOfRoad(track, (a.edgeX + b.edgeX + a.x + b.x) / 4, (a.edgeZ + b.edgeZ + a.z + b.z) / 4, edge + 0.15)) continue;
    for (size_t i = 0; i < strips.size(); i++) {
      const double lo = double(i) / count, hi = double(i + 1) / count;
      strips[i].add(runoffPoint(a, lo), runoffPoint(b, lo), runoffPoint(b, hi), runoffPoint(a, hi));
    }
  }
  const std::string surface = isPainted ? "asphalt" : "gravel";
  for (size_t i = 0; i < strips.size(); i++) {
    if (strips[i].positions.empty()) continue;
    strips[i].uvs = groundUv(surface, strips[i].positions);
    Material material{.color = gfx::hex(colors[i]), .side = Side::Double};
    surfaces.applyAll(material, surface);
    addMesh(group, std::move(strips[i]), std::move(material), false);
  }
}

void addMarshalPosts(gfx::Node& group, const Track& track, const std::vector<EdgeSegment>& segments, const HeightAt& heightAt, const std::vector<Site>& obstacles, std::optional<double> waterLevel) {
  constexpr int kSites = 7;
  const int n = track.size();
  if (n < 15) return;
  std::vector<Placement> huts, roofs;
  for (int site = 0; site < kSites; site++) {
    const int index = int(std::floor(n * (0.11 + site * 0.123)));
    const int side = site % 2 ? -1 : 1;
    const auto segment = std::find_if(segments.begin(), segments.end(), [&](const EdgeSegment& s) { return std::abs(s.a.index - index) < 6 && s.side == side; });
    if (segment == segments.end()) continue;
    const double x = segment->a.x + segment->a.nx * 3.15, z = segment->a.z + segment->a.nz * 3.15, y = heightAt(x, z);
    if (waterLevel && y < *waterLevel + 0.2) continue;
    if (!isClearOfSites(obstacles, x, z, 3) || !clearOfRoad(track, x, z, track.widthM / 2 + 3)) continue;
    huts.push_back({{x, y + 0.8, z}, {3.7, 1.6, 2.9}, 0, std::nullopt});
    roofs.push_back({{x, y + 1.7, z}, {4.0, 0.2, 3.3}, 0, std::nullopt});
  }
  for (const auto& [parts, color] : {std::pair{huts, 0xf08834u}, {roofs, 0x6d7375u}}) {
    if (const auto node = addPlacements(group, gfx::box(), {.color = gfx::hex(color)}, parts)) gfx::shadowed(node, false, false);
  }
}

}  // namespace

void addCircuitBarriers(gfx::Node& group, SurfaceLibrary& surfaces, const Track& track, const CircuitDetails& details, const HeightAt& heightAt, const std::vector<Site>& obstacles, std::optional<double> waterLevel) {
  const std::vector<EdgeSegment> segments = planCircuitEdges(track, details.barrier.setback);
  if (!details.runoff.empty()) addRunoff(group, surfaces, track, segments, details.runoff);
  addBarriers(group, surfaces, track, segments, details.barrier, heightAt);
  addMarshalPosts(group, track, segments, heightAt, obstacles, waterLevel);
}

}  // namespace f1
