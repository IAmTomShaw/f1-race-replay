#pragma once
#include <functional>
#include <map>
#include <variant>

#include "color.hpp"
#include "geometry.hpp"

namespace f1::gfx {

enum class Shading {
  Standard,  // metal and roughness, lit by sun, sky and lamps
  Coated,    // Standard under a clear lacquer
  Lambert,   // matt
  Unlit,
  Custom,  // the material brings its own shaders
};
enum class Side { Front, Back, Double };
enum class Blending { Normal, Additive, None };

using UniformValue = std::variant<float, int, Vec2, Vec3, Color, Mat4, TexturePtr>;
using Uniforms = std::map<std::string, UniformValue>;

struct Material {
  Shading shading = Shading::Standard;
  Color color, emissive{0, 0, 0};
  double opacity = 1, roughness = 1, metalness = 0;
  double coatRoughness = 0.06;

  TexturePtr map, normalMap;
  TexturePtr orm;  // occlusion in red, roughness in green
  Vec2 mapRepeat{1, 1}, normalRepeat{1, 1}, ormRepeat{1, 1};
  double normalScale = 1;
  double alphaTest = 0;

  Side side = Side::Front;
  Blending blending = Blending::Normal;
  bool isTransparent = false;
  bool hasVertexColors = false;
  bool isSprite = false;  // always faces the camera
  bool isToneMapped = true;
  bool testsDepth = true, writesDepth = true;
  Vec2 polygonOffset;  // factor and units; zero for none

  /** GLSL that moves `transformed` in lit materials, or a whole vertex shader for Custom ones. */
  std::string vertexCode;
  std::string fragmentCode;  // Custom only
  Uniforms uniforms;
};

using MaterialPtr = std::shared_ptr<Material>;
inline MaterialPtr share(Material material) { return std::make_shared<Material>(std::move(material)); }

}  // namespace f1::gfx
