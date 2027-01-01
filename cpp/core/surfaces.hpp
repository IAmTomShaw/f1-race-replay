#pragma once
#include <cstdint>
#include <string_view>
#include <vector>

namespace f1 {

using Bytes = std::vector<uint8_t>;

/** Layered noise in 0..1 that repeats every `period` units on both axes. */
double fractalNoise(double x, double y, int period, int seed, int octaves = 4);
/** Rounded stones: 1 at the centre of each cell, 0 between cells. */
double cellNoise(double x, double y, int period, int seed);
/** Tangent-space normals as RGBA bytes. `relief` is the height range in texels. */
Bytes normalsFromHeight(const std::vector<float>& height, int size, double relief);
/** How much of the sky each texel of a height field sees, 0..1. */
std::vector<float> ambientOcclusion(const std::vector<float>& height, int size, double relief);

struct SurfaceTexel {
  double height, roughness, albedo;
};

struct SurfaceRecipe {
  std::string_view name;
  double tileM;  // real size of one tile
  int size;      // pixels
  double relief;  // height range in texels at 512 px
  SurfaceTexel (*sample)(double u, double v);
};

/** Throws std::invalid_argument for an unknown name. */
const SurfaceRecipe& surfaceRecipe(std::string_view name);

struct SurfaceMaps {
  Bytes albedo, normal;
  Bytes orm;  // occlusion in red, roughness in green
};

SurfaceMaps buildSurface(std::string_view name, int size);

/** size^3 bytes of billowy noise using the full 0..255 range, repeating on every axis. */
Bytes buildCloudVolume(int size, int period = 4, int octaves = 4, int seed = 7);

}  // namespace f1
