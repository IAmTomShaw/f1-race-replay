#include "track_mesh.hpp"

namespace f1 {

using gfx::hex;
using gfx::Material;
using gfx::Side;

namespace {

constexpr double kDryRoughness = 0.96;  // scales the roughness map, which averages about 0.8
constexpr double kRoadNormalScale = 0.8;
constexpr double kRoadLift = 0.08;

Vec3 world(track::Vec3 p, double scale) { return {p.x, p.y * scale + kRoadLift, p.z}; }

}  // namespace

// The engine uses metres for V. Replay textures repeat over one whole lap.
// Vertices are shared within a strip, never between different materials.
std::map<track::SurfaceType, gfx::Geometry> trackGeometry(const track::TrackMesh& mesh, double scale, double lap) {
  std::map<track::SurfaceType, gfx::Geometry> batches;
  std::vector<int> remap(mesh.vertices.size(), -1);
  for (size_t i = 0; i < mesh.indices.size(); ++i) {
    const auto type = mesh.triangleSurfaces[i / 3];
    auto& g = batches[type];
    const auto source = mesh.indices[i];
    if (remap[source] == -1) {
      remap[source] = g.vertexCount();
      const auto& v = mesh.vertices[source];
      auto p = world(v.position, scale);
      if (type == track::SurfaceType::Wall) p.y -= (scale - 1) * 1.1 * v.uv[0];
      const auto n = normalize({v.normal.x, v.normal.y / scale, v.normal.z});
      g.positions.insert(g.positions.end(), {float(p.x), float(p.y), float(p.z)});
      g.normals.insert(g.normals.end(), {float(n.x), float(n.y), float(n.z)});
      g.uvs.insert(g.uvs.end(), {float(v.uv[0]), float(v.uv[1] / lap)});
    }
    g.indices.push_back(uint32_t(remap[source]));
  }
  return batches;
}

TrackMesh::TrackMesh(gfx::Node& parent, SurfaceLibrary& surfaces)
    : group_(parent.addGroup()), drs_(parent.addGroup()), surfaces_(surfaces), asphalt_(paintAsphalt()), kerb_(paintKerb()), checkers_(paintCheckers()) {}

void TrackMesh::rebuild(const Session& session, double elevationScale) {
  group_->clear();
  drs_->clear();
  engine_ = session.engine;
  elevationScale_ = elevationScale;
  const double lap = engine_->definition().totalLength;
  const auto start = engine_->sample(0);
  auto batches = trackGeometry(engine_->generateTrackMesh(4, session.hasCircuitCSV), elevationScale, lap);
  for (auto& [type, geometry] : batches) {
    Material m{.side = Side::Double};
    if (type == track::SurfaceType::Tarmac) {
      m.map = asphalt_;
      m.mapRepeat = {1, 180};
      surfaces_.applyDetail(m, "asphalt", stripRepeat("asphalt", start.leftWidth + start.rightWidth, lap));
    } else if (type == track::SurfaceType::Kerb) {
      m.map = kerb_;
      m.mapRepeat = {1, 260};
      m.roughness = 0.8;
      surfaces_.applyDetail(m, "kerb", stripRepeat("kerb", start.kerbWidth, lap));
    } else if (type == track::SurfaceType::Wall) {
      m.color = hex(0xaeb4bb);
      m.roughness = 0.78;
      surfaces_.applyDetail(m, "metal", {1, lap / 3});
    } else {
      const bool gravel = type == track::SurfaceType::Gravel;
      const std::string surface = gravel ? "gravel" : "ground";
      m.color = hex(gravel ? 0xb59a73 : 0x799657);
      geometry.uvs = groundUv(surface, geometry.positions);
      surfaces_.applyAll(m, surface);
    }
    auto node = gfx::shadowed(group_->addMesh(gfx::share(std::move(geometry)), gfx::share(m)),
                              type == track::SurfaceType::Wall);
    if (type == track::SurfaceType::Tarmac) road_ = node;
  }
  setWetness(0);
  addStart(start);
  addDrsZones();
}

void TrackMesh::addStart(const track::TrackSample& f) {
  constexpr double kPostHeight = 9.5;
  const double widthM = f.leftWidth + f.rightWidth;
  const Vec3 start = world(f.position + f.right * ((f.rightWidth - f.leftWidth) / 2), elevationScale_);
  const double yaw = std::atan2(f.forward.x, f.forward.z), span = (widthM / 2 + f.kerbWidth) * 2.3;
  const Vec3 right = normalize({f.right.x, f.right.y * elevationScale_, f.right.z});
  const Vec3 forward = normalize({f.forward.x, f.forward.y * elevationScale_, f.forward.z});
  const auto line = group_->addMesh(gfx::share(gfx::plane(widthM, 3.4)), gfx::share(Material{.shading = gfx::Shading::Unlit, .map = checkers_, .side = Side::Double}));
  const Vec3 up = normalize(cross(right, forward));
  line->rotation = gfx::fromRotation(gfx::fromBasis(right, normalize(cross(up, right)), up));
  line->position = start + up * 0.06;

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

void TrackMesh::addDrsZones() {
  const auto green = gfx::share(Material{.shading = gfx::Shading::Unlit, .color = hex(0x2ecc71), .opacity = 0.88, .isTransparent = true});
  for (const auto& zone : engine_->definition().drsZones) {
    const double length = zone.end - zone.start + (zone.end < zone.start ? engine_->definition().totalLength : 0);
    const int steps = std::max(3, int(std::ceil(length / 4)));
    std::vector<Vec3> path;
    for (int i = 0; i <= steps; ++i) {
      const auto f = engine_->sample(zone.start + length * i / steps);
      path.push_back(world(f.position - f.right * f.leftWidth, elevationScale_) + Vec3{0, 0.35, 0});
    }
    drs_->addMesh(gfx::share(gfx::tube(path, std::max(12, steps), 0.48, 8)), green);
  }
}

gfx::MirrorPlane TrackMesh::roadPlane(Vec3 focus) const {
  const auto q = engine_->projectCarPosition({focus.x, (focus.y - kRoadLift) / elevationScale_, focus.z});
  const auto f = engine_->sample(q.distanceAlongTrack);
  const Vec3 normal = normalize({f.up.x, f.up.y / elevationScale_, f.up.z});
  return {normal, dot(normal, world(f.position, elevationScale_))};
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
