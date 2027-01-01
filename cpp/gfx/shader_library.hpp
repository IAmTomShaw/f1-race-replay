#pragma once
#include <string>

namespace f1::gfx {

/** saturate, ACES tone mapping and the sRGB curve. Needs `uniform float toneMappingExposure` set. */
inline constexpr const char* kColorFunctions = R"(
#define saturate(a) clamp(a, 0.0, 1.0)
uniform float toneMappingExposure;

vec3 filmicTone(vec3 color) {
  const mat3 toAces = mat3(0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777);
  const mat3 fromAces = mat3(1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602);
  vec3 v = toAces * (color * toneMappingExposure / 0.6);
  v = (v * (v + 0.0245786) - 0.000090537) / (v * (0.983729 * v + 0.4329510) + 0.238081);
  return saturate(fromAces * v);
}

vec3 toSrgb(vec3 c) {
  return mix(pow(c, vec3(0.41666)) * 1.055 - vec3(0.055), c * 12.92, vec3(lessThanEqual(c, vec3(0.0031308))));
}
)";

extern const std::string kLitVertex;
extern const std::string kLitFragment;
extern const std::string kDepthVertex;
extern const std::string kDepthFragment;

}  // namespace f1::gfx
