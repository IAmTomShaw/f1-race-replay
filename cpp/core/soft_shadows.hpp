#pragma once
#include "math.hpp"

namespace f1 {

struct ShadowRigInput {
  Vec3 focus{0, 0, 0}, cameraPos{0, 500, 500}, sunDir{0.45, 0.81, 0.37};
  double circuitSpan = 1200, mapSize = 2048;
  double cloudCover = 0, rainAmount = 0, daylight = 1;
  bool softEnabled = true;
};

struct ShadowRigConfig {
  double halfExtent, texelSize;
  Vec3 lightPos, targetPos;
  double near, far, radius, intensity, bias, normalBias;
};

struct LightBasis {
  Vec3 right, up, forward;
};

LightBasis lightSpaceBasis(Vec3 sunDir);
/** Moves the target onto the shadow map's texel grid, so edges do not shimmer as it moves. */
Vec3 snapTargetToShadowTexels(Vec3 target, Vec3 sunDir, double halfExtent, double mapSize);
ShadowRigConfig computeShadowRig(const ShadowRigInput& input);

struct ContactShadow {
  bool visible = false;
  double opacity = 0, scale = 1;
};

/** The dark patch under a car, from how far its body has moved on its springs. */
ContactShadow computeContactShadow(double rideHeightDeltaM, double cloudCover, double daylight, bool softEnabled);

}  // namespace f1
