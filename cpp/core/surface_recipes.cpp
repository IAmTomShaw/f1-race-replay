#include <stdexcept>
#include <string>

#include "math.hpp"
#include "surfaces.hpp"

namespace f1 {
namespace {

constexpr int kReferenceSize = 512;

SurfaceTexel asphalt(double u, double v) {
  const double stones = cellNoise(u * 88, v * 88, 88, 11), wear = fractalNoise(u * 6, v * 6, 6, 12);
  return {stones * 0.75 + wear * 0.25, 1.08 - stones * 0.22 - wear * 0.2, 0.78 + stones * 0.12 + wear * 0.12};
}

SurfaceTexel kerb(double u, double v) {
  const double ridge = 0.5 - 0.5 * std::cos(v * 8 * kPi * 2);
  const double grit = fractalNoise(u * 48, v * 48, 48, 21, 3), scuffs = fractalNoise(u * 4, v * 16, 4, 22);
  return {ridge * 0.85 + grit * 0.15, 0.6 + grit * 0.2 + scuffs * 0.25, 0.76 + ridge * 0.12 + scuffs * 0.14};
}

SurfaceTexel concrete(double u, double v) {
  const double grain = fractalNoise(u * 64, v * 64, 64, 31, 3), stains = fractalNoise(u * 5, v * 5, 5, 32, 5);
  const double pores = clamp01((cellNoise(u * 40, v * 40, 40, 33) - 0.94) * 16);
  return {grain * 0.45 + stains * 0.25 + 0.3 - pores * 0.3, 0.72 + grain * 0.16 + stains * 0.16,
          0.72 + stains * 0.24 + grain * 0.08 - pores * 0.12};
}

SurfaceTexel ground(double u, double v) {
  const double clumps = fractalNoise(u * 20, v * 20, 20, 41, 5), tufts = fractalNoise(u * 110, v * 110, 110, 42, 2);
  return {clumps * 0.55 + tufts * 0.45, 1.02 - tufts * 0.16 - clumps * 0.08, 0.62 + clumps * 0.28 + tufts * 0.2};
}

SurfaceTexel gravel(double u, double v) {
  const double large = cellNoise(u * 46, v * 46, 46, 51), small = cellNoise(u * 97, v * 97, 97, 52);
  const double drift = fractalNoise(u * 5, v * 5, 5, 53);
  return {std::max(large, small * 0.75) * 0.85 + drift * 0.15, 1.02 - large * 0.14, 0.55 + large * 0.3 + drift * 0.16};
}

// Twill weave: each strand passes over two and under two, stepping sideways every row
SurfaceTexel carbon(double u, double v) {
  constexpr int strands = 16;
  const int column = int(u * strands), row = int(v * strands);
  const bool warpOnTop = (column + row) % 4 < 2;
  const double crown = std::sin((warpOnTop ? u * strands - column : v * strands - row) * kPi);
  const double fibres = fractalNoise(u * 64, v * 64, 64, 61, 2);
  return {crown * 0.7 + (warpOnTop ? 0.2 : 0) + fibres * 0.1, (warpOnTop ? 0.62 : 0.88) + fibres * 0.12,
          (warpOnTop ? 0.95 : 0.8) + fibres * 0.05};
}

SurfaceTexel rubber(double u, double v) {
  const double grain = fractalNoise(u * 40, v * 40, 40, 71, 3), marbles = cellNoise(u * 14, v * 14, 14, 72);
  return {grain * 0.65 + marbles * 0.35, 0.78 + grain * 0.24, 0.78 + grain * 0.2};
}

SurfaceTexel metal(double u, double v) {
  const double spangle = cellNoise(u * 26, v * 26, 26, 81), dents = fractalNoise(u * 5, v * 5, 5, 82);
  return {dents * 0.75 + spangle * 0.25, 0.6 + spangle * 0.15 + dents * 0.25, 0.8 + spangle * 0.08 + dents * 0.12};
}

constexpr SurfaceRecipe kRecipes[] = {
    {"asphalt", 4, 512, 3.2, asphalt}, {"kerb", 3, 256, 14, kerb},     {"concrete", 4, 256, 5, concrete},
    {"ground", 14, 256, 9, ground},    {"gravel", 5, 512, 9, gravel},  {"carbon", 0.2, 256, 12, carbon},
    {"rubber", 0.33, 256, 7, rubber},  {"metal", 2, 256, 5, metal},
};

}  // namespace

const SurfaceRecipe& surfaceRecipe(std::string_view name) {
  for (const SurfaceRecipe& recipe : kRecipes) {
    if (recipe.name == name) return recipe;
  }
  throw std::invalid_argument("Unknown surface \"" + std::string(name) + "\"");
}

SurfaceMaps buildSurface(std::string_view name, int size) {
  const SurfaceRecipe& recipe = surfaceRecipe(name);
  const size_t count = size_t(size) * size;
  std::vector<float> height(count), roughness(count);
  SurfaceMaps maps{Bytes(count * 4), {}, Bytes(count * 4)};
  for (size_t i = 0; i < count; i++) {
    const SurfaceTexel texel = recipe.sample(double(i % size) / size, double(i / size) / size);
    height[i] = float(clamp01(texel.height));
    roughness[i] = float(clamp01(texel.roughness));
    const auto albedo = uint8_t(roundHalfUp(clamp01(texel.albedo) * 255));
    for (int k = 0; k < 3; k++) maps.albedo[i * 4 + k] = albedo;
    maps.albedo[i * 4 + 3] = 255;
  }
  // Smaller textures have wider texels, so the same bump spans fewer of them
  const double relief = recipe.relief * size / kReferenceSize;
  maps.normal = normalsFromHeight(height, size, relief);
  const std::vector<float> occlusion = ambientOcclusion(height, size, relief);
  for (size_t i = 0; i < count; i++) {
    maps.orm[i * 4] = uint8_t(roundHalfUp(double(occlusion[i]) * 255));
    maps.orm[i * 4 + 1] = uint8_t(roundHalfUp(double(roughness[i]) * 255));
    maps.orm[i * 4 + 3] = 255;
  }
  return maps;
}

}  // namespace f1
