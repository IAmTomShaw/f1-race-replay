#define CGLTF_IMPLEMENTATION
#include <cgltf.h>

#include <map>
#include <stdexcept>

#include "cars.hpp"

namespace f1 {

using gfx::hex;
using gfx::Material;
using gfx::MaterialPtr;

namespace {

const std::map<std::string, Anchor> kAnchors{{"chassis", Anchor::Chassis}, {"drs", Anchor::Drs}, {"wheel", Anchor::Wheel}};
const std::map<std::string, Tint> kTints{{"paint", Tint::Paint}, {"drs", Tint::Drs}, {"helmet", Tint::Helmet}, {"band", Tint::Band}, {"brake", Tint::Brake}};

std::map<std::string, MaterialPtr> makeMaterials(SurfaceLibrary& surfaces, bool hasVertexColors) {
  const auto finish = [&](Material m) {
    m.hasVertexColors = hasVertexColors;
    return gfx::share(std::move(m));
  };
  const auto woven = [&](Material m, const char* surface, double repeat, double strength) {
    surfaces.applyDetail(m, surface, {repeat, repeat});
    m.normalScale = strength;
    return finish(std::move(m));
  };
  // Lacquered paint: a clear, mirror-like coat over a slightly metallic base
  const Material lacquer{.shading = gfx::Shading::Coated, .roughness = 0.38, .metalness = 0.35};
  return {
      {"paint", finish(lacquer)},
      {"ivory", finish({.shading = gfx::Shading::Coated, .color = hex(0xe8f6fa), .roughness = 0.28, .metalness = 0.18})},
      {"drs", finish(lacquer)},
      {"helmet", finish({.shading = gfx::Shading::Coated, .roughness = 0.25, .metalness = 0.1})},
      // The weave repeats every few centimetres; the model's UVs are in metres
      {"carbon", woven({.color = hex(0x1b1e24), .roughness = 0.6, .metalness = 0.35}, "carbon", 5, 0.55)},
      {"dark", finish({.color = hex(0x08090b), .roughness = 0.75})},
      {"rubber", woven({.color = hex(0x16171a)}, "rubber", 3, 0.5)},
      {"rim", finish({.color = hex(0x5b626d), .roughness = 0.32, .metalness = 0.92})},
      {"band", finish({.roughness = 0.7})},
      {"brake", gfx::share(Material{.shading = gfx::Shading::Unlit})},
  };
}

/** One metre long along X: the skeleton stretches it between the chassis and the wheel. */
CarPart armPart(MaterialPtr material) { return {Anchor::Arm, Tint::None, gfx::share(gfx::box(1, 0.021, 0.038)), std::move(material)}; }

// One atlas and one instanced draw for both flanks of every engine cover.
CarPart numberPanels() {
  constexpr int w = 64, h = 96;
  Bytes atlas(w * h * 10 * 4);
  for (int digit = 0; digit < 10; ++digit) {
    gfx::Canvas tile(w, h);
    tile.fillText(std::to_string(digit), w / 2, h / 2, 72, gfx::cssHex(0xffffff));
    const Bytes pixels = tile.pixels();
    for (int y = 0; y < h; ++y)
      std::copy_n(pixels.begin() + y * w * 4, w * 4, atlas.begin() + (10 * y + digit) * w * 4);
  }
  gfx::Geometry panels;
  for (const int side : {-1, 1}) {
    for (const int slot : {0, 1}) {
      const uint32_t start = uint32_t(panels.vertexCount());
      for (const auto uv : {gfx::Vec2{0, 0}, {1, 0}, {1, 1}, {0, 1}}) {
        const double along = (slot + uv.x - 1) * 0.165 + (uv.y - 0.5) * 0.042;
        panels.positions.insert(panels.positions.end(), {side * 0.166f, float(0.653 + uv.y * 0.235), float(-0.77 - side * along)});
        panels.normals.insert(panels.normals.end(), {float(side), 0, 0});
        panels.uvs.insert(panels.uvs.end(), {float(2 * slot + uv.x), float(uv.y)});
      }
      panels.indices.insert(panels.indices.end(), {start, start + 1, start + 2, start, start + 2, start + 3});
    }
  }
  Material numbers{.roughness = 0.34, .map = gfx::imageTexture(atlas.data(), w * 10, h, {}), .alphaTest = 0.35};
  numbers.vertexCode = R"(
    float number = instanceExtra.x;
    bool units = uv.x > 1.5;
    float digit = units ? mod(number, 10.0) : floor(number / 10.0);
    vMapUv.x = (digit + uv.x - (units ? 2.0 : 0.0)) * 0.1;
    if (number < 10.0) {
      if (units) transformed.z += sign(position.x) * 0.0825;
      else transformed = vec3(0.0);
    }
  )";
  return {Anchor::Number, Tint::None, gfx::share(std::move(panels)), gfx::share(std::move(numbers))};
}

gfx::GeometryPtr shifted(gfx::Geometry g, double y, double z) {
  g.translate(0, y, z);
  return gfx::share(std::move(g));
}

/** Reads an attribute as floats, keeping the first `size` values of each vertex. */
std::vector<float> readFloats(const cgltf_accessor* accessor, size_t size) {
  const size_t width = cgltf_num_components(accessor->type);
  std::vector<float> all(accessor->count * width), out;
  if (width < size || cgltf_accessor_unpack_floats(accessor, all.data(), all.size()) != all.size()) throw std::runtime_error("The car model has an unreadable attribute");
  out.reserve(accessor->count * size);
  for (size_t i = 0; i < accessor->count; i++) out.insert(out.end(), all.begin() + long(i * width), all.begin() + long(i * width + size));
  return out;
}

gfx::GeometryPtr readGeometry(const cgltf_primitive& primitive) {
  gfx::Geometry g;
  for (size_t i = 0; i < primitive.attributes_count; i++) {
    const cgltf_attribute& a = primitive.attributes[i];
    if (a.type == cgltf_attribute_type_position) g.positions = readFloats(a.data, 3);
    if (a.type == cgltf_attribute_type_normal) g.normals = readFloats(a.data, 3);
    if (a.type == cgltf_attribute_type_texcoord && a.index == 0) g.uvs = readFloats(a.data, 2);
    if (a.type == cgltf_attribute_type_color && a.index == 0) g.colors = readFloats(a.data, 3);
  }
  if (!primitive.indices || g.positions.empty() || g.normals.size() != g.positions.size()) throw std::runtime_error("The car model has an incomplete mesh");
  g.indices.resize(primitive.indices->count);
  for (size_t i = 0; i < g.indices.size(); i++) g.indices[i] = uint32_t(cgltf_accessor_read_index(primitive.indices, i));
  return gfx::share(std::move(g));
}

}  // namespace

std::vector<CarPart> placeholderCarParts(SurfaceLibrary& surfaces) {
  auto materials = makeMaterials(surfaces, false);
  gfx::Geometry wheel = gfx::cylinder(0.35, 0.35, 0.37, 20);
  wheel.transform(gfx::compose({}, gfx::axisAngle({0, 0, 1}, kPi / 2), {1, 1, 1}));
  return {{Anchor::Chassis, Tint::Paint, shifted(gfx::box(0.8, 0.45, 4.6), 0.4, 0.1), materials["paint"]},
          {Anchor::Chassis, Tint::None, shifted(gfx::box(1.8, 0.08, 4.2), 0.14, -0.4), materials["carbon"]},
          {Anchor::Wheel, Tint::None, gfx::share(std::move(wheel)), materials["rubber"]},
          armPart(materials["carbon"])};
}

std::vector<CarPart> loadCarParts(std::span<const uint8_t> glb, SurfaceLibrary& surfaces) {
  const cgltf_options options{};
  cgltf_data* raw = nullptr;
  if (cgltf_parse(&options, glb.data(), glb.size(), &raw) != cgltf_result_success) throw std::runtime_error("The car model is not a glTF file");
  const std::unique_ptr<cgltf_data, void (*)(cgltf_data*)> data(raw, cgltf_free);
  if (cgltf_load_buffers(&options, raw, nullptr) != cgltf_result_success || cgltf_validate(raw) != cgltf_result_success) throw std::runtime_error("The car model is damaged");

  auto materials = makeMaterials(surfaces, true);
  std::vector<CarPart> parts;
  for (size_t i = 0; i < data->nodes_count; i++) {
    const cgltf_node& node = data->nodes[i];
    if (!node.mesh || !node.name) continue;
    // Objects are called "<anchor>__<material>" (see tools/blender)
    const std::string name = node.name;
    const size_t split = name.find("__");
    const auto anchor = kAnchors.find(name.substr(0, split));
    const std::string look = split == std::string::npos ? "" : name.substr(split + 2);
    if (anchor == kAnchors.end() || !materials.contains(look)) throw std::runtime_error("Unknown car model part: " + name);
    const auto tint = kTints.find(look);
    for (size_t p = 0; p < node.mesh->primitives_count; p++) parts.push_back({anchor->second, tint == kTints.end() ? Tint::None : tint->second, readGeometry(node.mesh->primitives[p]), materials[look]});
  }
  if (parts.empty()) throw std::runtime_error("The car model has no parts");
  parts.push_back(numberPanels());
  parts.push_back(armPart(makeMaterials(surfaces, false)["carbon"]));
  return parts;
}

}  // namespace f1
