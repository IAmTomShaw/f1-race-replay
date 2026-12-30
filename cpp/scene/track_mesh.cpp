#include "track_mesh.hpp"

namespace f1 {

using gfx::hex;
using gfx::Material;
using gfx::Side;

namespace {

constexpr double kDryRoughness = 0.96;  // scales the roughness map, which averages about 0.8
constexpr double kRoadNormalScale = 0.8;
constexpr double kRoadLift = 0.08;

/** Two points per station around the lap, joined into a closed strip. */
struct Ribbon {
  std::vector<float> positions, uvs;

  void add(Vec3 left, Vec3 right, double along) {
    positions.insert(positions.end(), {float(left.x), float(left.y), float(left.z), float(right.x), float(right.y), float(right.z)});
    uvs.insert(uvs.end(), {0.f, float(along), 1.f, float(along)});
  }
  gfx::GeometryPtr geometry() const {
    gfx::Geometry g;
    g.positions = positions;
    g.uvs = uvs;
    for (uint32_t a = 0; a + 3 < positions.size() / 3; a += 2) g.indices.insert(g.indices.end(), {a, a + 2, a + 1, a + 1, a + 2, a + 3});
    g.computeNormals();
    return gfx::share(std::move(g));
  }
};

}  // namespace

TrackMesh::TrackMesh(gfx::Node& parent, SurfaceLibrary& surfaces)
    : group_(parent.addGroup()), drs_(parent.addGroup()), surfaces_(surfaces), asphalt_(paintAsphalt()), kerb_(paintKerb()), checkers_(paintCheckers()) {}

void TrackMesh::rebuild(const Session& session, double elevationScale, const std::function<double(double, double)>& groundLevel) {
  group_->clear();
  drs_->clear();
  const Track& track = session.track;
  const size_t n = track.x.size();
  const double half = track.widthM / 2;
  std::vector<Vec3> centre, leftEdge;
  for (size_t i = 0; i < n; i++) centre.push_back({track.x[i], track.y[i] * elevationScale, track.z[i]});

  Ribbon road, leftKerb, rightKerb, bank;
  for (size_t i = 0; i <= n; i++) {
    const Vec3 c = centre[i % n];
    Vec3 along = centre[(i + 1) % n] - centre[(i % n + n - 1) % n];
    along.y = 0;
    along = dot(along, along) < 1e-6 ? Vec3{0, 0, 1} : normalize(along);
    const Vec3 out{-along.z, 0, along.x};  // towards the left edge
    const double y = c.y + kRoadLift, v = double(i) / double(n);
    const auto at = [&](double lateral, double height) { return Vec3{c.x + out.x * lateral, height, c.z + out.z * lateral}; };
    const Vec3 left = at(half, y), right = at(-half, y);
    if (i < n) leftEdge.push_back(left);
    road.add(left, right, v);
    leftKerb.add(at(half + kKerbWidthM, y - 0.02), at(half, y + 0.01), v);
    rightKerb.add(at(-half, y + 0.01), at(-half - kKerbWidthM, y - 0.02), v);
    const Vec3 foot = at(half + kKerbWidthM + 2.5, 0);
    bank.add(at(half + kKerbWidthM, y - 0.08), {foot.x, std::min(y - 0.15, groundLevel(foot.x, foot.z)), foot.z}, v);
  }

  const double lap = track.lengthM > 0 ? track.lengthM : double(n) * 4;
  Material asphalt{.map = asphalt_, .mapRepeat = {1, 180}, .side = Side::Double};
  surfaces_.applyDetail(asphalt, "asphalt", stripRepeat("asphalt", half * 2, lap));
  road_ = gfx::shadowed(group_->addMesh(road.geometry(), gfx::share(asphalt)), false);
  setWetness(0);

  Material kerb{.roughness = 0.8, .map = kerb_, .mapRepeat = {1, 260}, .side = Side::Double};
  surfaces_.applyDetail(kerb, "kerb", stripRepeat("kerb", kKerbWidthM, lap));
  const auto kerbMaterial = gfx::share(kerb);
  for (const Ribbon* ribbon : {&leftKerb, &rightKerb}) gfx::shadowed(group_->addMesh(ribbon->geometry(), kerbMaterial), false);
  group_->addMesh(bank.geometry(), gfx::share(Material{.color = hex(0x141c27), .opacity = 0.65, .roughness = 0.9, .side = Side::Double, .isTransparent = true}));
  addStart(centre, track.widthM);
  addDrsZones(session, leftEdge);
}

void TrackMesh::addStart(const std::vector<Vec3>& centre, double widthM) {
  constexpr double kPostHeight = 9.5;
  const Vec3 start = centre[0], direction = normalize(centre[2] - start);
  const double yaw = std::atan2(direction.x, direction.z), span = (widthM / 2 + kKerbWidthM) * 2.3;
  const auto line = group_->addMesh(gfx::share(gfx::plane(widthM, 3.4)), gfx::share(Material{.shading = gfx::Shading::Unlit, .map = checkers_, .side = Side::Double}));
  line->rotation = gfx::euler(-kPi / 2, 0, yaw);
  line->position = start + Vec3{0, 0.14, 0};

  const auto gantry = group_->addGroup();
  gantry->position = start;
  gantry->rotation = gfx::axisAngle({0, 1, 0}, yaw);
  auto steel = gfx::share(Material{.color = hex(0x48515c), .roughness = 0.48, .metalness = 0.78});
  surfaces_.applyDetail(*steel, "metal", {2, 8});
  const auto post = gfx::share(gfx::cylinder(0.28, 0.34, kPostHeight, 10));
  for (const int side : {-1, 1}) gfx::shadowed(gantry->addMesh(post, steel))->position = {side * span / 2, kPostHeight / 2, 0};
  gfx::shadowed(gantry->addMesh(gfx::share(gfx::box(span + 0.8, 0.9, 0.9)), steel))->position = {0, kPostHeight, 0};
  const auto red = gfx::share(Material{.shading = gfx::Shading::Unlit, .color = hex(0xe10600)});
  const auto pod = gfx::share(gfx::box(0.55, 0.95, 0.35));
  for (int i = -2; i <= 2; i++) gantry->addMesh(pod, red)->position = {i * 1.15, kPostHeight - 0.85, 0.45};
}

void TrackMesh::addDrsZones(const Session& session, const std::vector<Vec3>& leftEdge) {
  const auto green = gfx::share(Material{.shading = gfx::Shading::Unlit, .color = hex(0x2ecc71), .opacity = 0.88, .isTransparent = true});
  for (const IndexRange& zone : session.drsZones) {
    const int start = std::max(0, zone.start), end = std::min(int(leftEdge.size()) - 1, zone.end);
    if (end - start < 3) continue;
    std::vector<Vec3> path;
    for (int i = start; i <= end; i++) path.push_back(leftEdge[size_t(i)] + Vec3{0, 0.35, 0});
    drs_->addMesh(gfx::share(gfx::tube(path, std::max(12, end - start), 0.48, 8)), green);
  }
}

gfx::MirrorPlane TrackMesh::roadPlane(Vec3 focus) const {
  // The two edges of each station define the road's cross slope. Interpolate
  // the longitudinal normals along the nearest segment to avoid jumps at seams.
  const auto& g = *road_->mesh->geometry;
  const auto station = [](const std::vector<float>& data, size_t i) {
    return Vec3{data[i] + data[i + 3], data[i + 1] + data[i + 4], data[i + 2] + data[i + 5]} * 0.5;
  };
  double nearest = 1e30;
  gfx::MirrorPlane plane;
  for (size_t i = 6; i < g.positions.size(); i += 6) {
    const Vec3 a = station(g.positions, i - 6);
    const Vec3 segment = station(g.positions, i) - a;
    const double t = clamp01(dot(focus - a, segment) / std::max(1e-9, dot(segment, segment)));
    const Vec3 point = a + segment * t;
    const double d2 = dot(point - focus, point - focus);
    if (d2 >= nearest) continue;
    Vec3 n = normalize(station(g.normals, i - 6) * (1 - t) + station(g.normals, i) * t);
    if (std::abs(n.y) < 0.1) continue;
    if (n.y < 0) n = n * -1;
    plane = {n, dot(n, point)};
    nearest = d2;
  }
  return plane;
}

void TrackMesh::setWetness(double wetness) {
  if (!road_) return;
  Material& m = *road_->mesh->material;
  m.roughness = kDryRoughness - 0.62 * wetness;
  m.normalScale = kRoadNormalScale * (1 - 0.7 * wetness);
  m.metalness = 0.12 + 0.18 * wetness;
  m.color = gfx::Color{} * (1 - 0.3 * wetness);
}

}  // namespace f1
