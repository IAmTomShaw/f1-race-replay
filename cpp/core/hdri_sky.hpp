#pragma once
#include <string>
#include <vector>

#include "weather.hpp"

namespace f1 {

/** Physically based sky in linear light; the sun's disc is far brighter than 1. */
struct HdriSkyParams {
  Vec3 sunDir;
  double sunRadiance, sunClarity;
  Rgb sunTint, directSunColor, zenith, horizon, groundBounce;
  double daylight, cloudCover, cloudShade, rainAmount, envIntensity, turbidity;
};

HdriSkyParams computeHdriSky(const Atmosphere& atmosphere);
/** The same sky as a light source: a clear zenith is so blue that it turns grey asphalt navy. */
HdriSkyParams skylightParams(const HdriSkyParams& params);
/** Linear light arriving from a direction. */
Rgb sampleHdriRadiance(Vec3 direction, const HdriSkyParams& params);
/** Equirectangular RGBA float image, bottom row first. */
std::vector<float> buildEquirectangularHdri(int width, int height, const HdriSkyParams& params);
/** Changes only when the sky has changed enough to rebuild the lighting from it. */
std::string hdriStateSignature(const Atmosphere& atmosphere);

}  // namespace f1
