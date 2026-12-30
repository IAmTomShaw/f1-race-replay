#include "soft_shadows.hpp"

namespace f1 {

LightBasis lightSpaceBasis(Vec3 sunDir) {
  const Vec3 forward = normalize(sunDir);
  const Vec3 reference = std::abs(forward.y) > 0.96 ? Vec3{0, 0, 1} : Vec3{0, 1, 0};
  const Vec3 right = normalize(cross(reference, forward));
  return {right, normalize(cross(forward, right)), forward};
}

Vec3 snapTargetToShadowTexels(Vec3 target, Vec3 sunDir, double halfExtent, double mapSize) {
  const double texel = (2 * halfExtent) / std::max(1.0, mapSize);
  const LightBasis b = lightSpaceBasis(sunDir);
  return b.right * (roundHalfUp(dot(target, b.right) / texel) * texel) +
         b.up * (roundHalfUp(dot(target, b.up) / texel) * texel) + b.forward * dot(target, b.forward);
}

ShadowRigConfig computeShadowRig(const ShadowRigInput& in) {
  const Vec3 sun = normalize({in.sunDir.x, std::max(0.18, in.sunDir.y), in.sunDir.z});
  const double span = std::max(200.0, in.circuitSpan);
  const double mapSize = std::max(256.0, in.mapSize);
  const double overcast = clamp01(clamp01(in.cloudCover) * 0.72 + clamp01(in.rainAmount) * 0.28);

  // A close camera gets a small, sharp shadow area; a far one covers the circuit
  const double widest = std::min(1300.0, std::max(460.0, span * 0.62));
  const double half =
      in.softEnabled ? clamp(distance(in.cameraPos, in.focus) * 0.92 + 32, 48, widest) : widest;
  const Vec3 target = in.softEnabled ? snapTargetToShadowTexels(in.focus, sun, half, mapSize) : in.focus;
  const double lightDistance = std::max(620.0, half * 1.9);
  const double texel = (2 * half) / mapSize;

  ShadowRigConfig out{};
  out.halfExtent = half;
  out.texelSize = texel;
  out.targetPos = target;
  out.lightPos = target + sun * lightDistance;
  out.near = 40;
  out.far = lightDistance * 2.25 + half;
  out.radius = in.softEnabled ? lerp(3.4, 7.2, overcast) : 1;
  out.intensity = in.softEnabled ? lerp(0.92, 0.38, overcast) * lerp(0.55, 1.0, clamp01(in.daylight)) : 1;
  out.bias = -clamp(0.00018 + texel * 0.00028, 0.00015, 0.0012);
  out.normalBias = clamp(texel * 0.44, 0.018, 0.32);
  return out;
}

ContactShadow computeContactShadow(double rideHeightDeltaM, double cloudCover, double daylight, bool softEnabled) {
  if (!softEnabled) return {};
  const double dh = clamp(rideHeightDeltaM, -0.14, 0.16);
  const double proximity = clamp(1 - dh * 3.8, 0.55, 1.25);
  const double base = lerp(0.42, 0.68, clamp01(daylight)) * lerp(1.0, 0.78, clamp01(cloudCover));
  return {true, clamp(base * proximity, 0.18, 0.82), clamp(1 + dh * 1.4, 0.9, 1.18)};
}

}  // namespace f1
