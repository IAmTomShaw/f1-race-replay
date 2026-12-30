#include <map>

#include "barriers.hpp"

namespace f1 {

using gfx::hex;
using gfx::Node;
using gfx::NodePtr;

namespace {

const std::map<std::string, double> kRadius{{"sakhir tower", 18}, {"observation tower", 19}, {"ferris wheel", 27},     {"flyer", 78},   {"sphere", 57},
                                            {"stadium", 135},     {"exhibition halls", 108}, {"marina hotel", 55}, {"airfield", 92}};

NodePtr part(Node& group, gfx::Geometry geometry, uint32_t color, Vec3 position, uint32_t emissive = 0) {
  const NodePtr node = group.addMesh(gfx::share(std::move(geometry)), gfx::share(gfx::Material{.color = hex(color), .emissive = hex(emissive), .roughness = 0.78}));
  node->position = position;
  return gfx::shadowed(node);
}

void buildSakhirTower(Node& group) {
  part(group, gfx::cylinder(7, 15, 29, 8), 0xd3c1aa, {0, 14.5, 0});
  for (int floor = 0; floor < 8; floor++) {
    const double radius = 15.5 - floor * 0.925;
    part(group, gfx::cylinder(radius, radius, 0.7, 8), 0x415265, {0, 3.7 + floor * 3.35, 0}, 0x333c45);
  }
}

void buildObservationTower(Node& group) {
  part(group, gfx::cylinder(2.8, 4.5, 35, 8), 0xd9dce0, {0, 17.5, 0});
  part(group, gfx::box(15, 2, 12), 0xd7dce3, {2.3, 33, 0})->rotation = gfx::axisAngle({0, 1, 0}, kPi / 10);
  part(group, gfx::box(7, 2.4, 8.5), 0x7796a0, {2, 35, 0});
  part(group, gfx::box(1.7, 37, 2), 0xb52b2b, {-4.8, 18, 0})->rotation = gfx::axisAngle({0, 0, 1}, -0.14);
  part(group, gfx::box(9, 0.8, 2), 0xc02d2f, {-0.8, 36.6, 0});
}

void buildWheel(Node& group, double radius, bool isLit) {
  constexpr int kCabins = 20;
  const double hub = radius + 5;
  part(group, gfx::torus(radius, radius * 0.018, 8, 48), isLit ? 0xc5dce9 : 0xe7e5d9, {0, hub, 0}, isLit ? 0x526e8a : 0);
  part(group, gfx::sphere(radius * 0.065, 12, 8), 0xd4d8da, {0, hub, 0});
  for (const int side : {-1, 1}) {
    part(group, gfx::box(radius * 0.045, hub * 1.08, radius * 0.045), 0xc8cbd0, {side * hub * 0.16, hub * 0.49, 0})->rotation = gfx::axisAngle({0, 0, 1}, side * 0.31);
  }
  gfx::Geometry spokes;
  std::vector<Placement> cabins;
  for (int i = 0; i < kCabins; i++) {
    const double a = i * kPi * 2 / kCabins, x = radius * std::cos(a), y = hub + radius * std::sin(a);
    spokes.positions.insert(spokes.positions.end(), {0, float(hub), 0, float(x), float(y), 0});
    cabins.push_back({{x, y, 0}, {radius * 0.055, radius * 0.044, radius * 0.037}, 0, std::nullopt});
  }
  addPlacements(group, gfx::sphere(1, 8, 6), {.color = hex(isLit ? 0xb4e5ff : 0xcf694d), .emissive = hex(isLit ? 0x346891 : 0)}, cabins);
  const NodePtr lines = group.addMesh(gfx::share(std::move(spokes)), gfx::share(gfx::Material{.shading = gfx::Shading::Unlit, .color = hex(0xd3d9dc)}));
  lines->mesh->primitive = gfx::Primitive::Lines;
}

void buildSphere(Node& group) {
  part(group, gfx::sphere(46, 32, 20), 0xaa739b, {0, 28, 0}, 0x4f214c)->scale = {1, 0.78, 1};
  part(group, gfx::torus(39, 1.4, 8, 36), 0xe8a6a3, {0, 46, 0}, 0x834557)->rotation = gfx::axisAngle({1, 0, 0}, kPi / 2);
}

void buildStadium(Node& group) {
  BoxPile boxes;
  boxes.add(119, 1, 71, 0x6b9a4f, 0, 1.2, 0);
  for (const int side : {-1, 1}) {
    boxes.add(162, 10, 20, 0x64787b, 0, 5, side * 47);
    boxes.add(18, 10, 105, 0x64787b, side * 82, 5, 0);
    boxes.add(186, 2.4, 32, 0xe0e5e4, 0, 13, side * 54);
    boxes.add(26, 2.4, 83, 0xe0e5e4, side * 85, 13, 0);
    boxes.add(145, 1.2, 3, 0x1e9495, 0, 9, side * 38);
  }
  boxes.addTo(group);
}

void buildHalls(Node& group, uint32_t color, int count, double width) {
  BoxPile boxes;
  for (int i = 0; i < count; i++) {
    const double x = (i - (count - 1) / 2.0) * width * 1.08;
    boxes.add(width, 7.5, 74, 0x959b9d, x, 3.75, 0);
    boxes.add(width + 3, 2.6, 78, color, x, 8.8, 0);
    boxes.add(width * 0.76, 2.3, 0.7, 0x556c7b, x, 4.4, 37.1);
  }
  boxes.addTo(group);
}

void buildMarinaHotel(Node& group) {
  part(group, gfx::box(62, 13, 25), 0xb7a99a, {0, 6.5, 0});
  part(group, gfx::sphere(1, 24, 12), 0xb5d9e7, {0, 10, 0}, 0x375271)->scale = {43, 11, 21};
}

const std::map<std::string, void (*)(Node&)> kBuilders{
    {"sakhir tower", buildSakhirTower},
    {"observation tower", buildObservationTower},
    {"ferris wheel", [](Node& g) { buildWheel(g, 22, false); }},
    {"flyer", [](Node& g) { buildWheel(g, 70, true); }},
    {"sphere", buildSphere},
    {"stadium", buildStadium},
    {"marina hotel", buildMarinaHotel},
    {"exhibition halls", [](Node& g) { buildHalls(g, 0xd2ba8c, 3, 53); }},
    {"airfield", [](Node& g) { buildHalls(g, 0xb2b5b3, 2, 49); }},
};

}  // namespace

double landmarkRadius(const std::string& name) {
  const auto it = kRadius.find(name);
  return it == kRadius.end() ? 0 : it->second;
}

NodePtr buildLandmark(const std::string& name) {
  auto group = std::make_shared<Node>();
  const auto it = kBuilders.find(name);
  if (it != kBuilders.end()) it->second(*group);
  return group;
}

}  // namespace f1
