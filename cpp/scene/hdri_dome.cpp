#include "hdri_sky.hpp"
#include "sky.hpp"

namespace f1 {

using gfx::Color;
using gfx::Vec2;

namespace {

constexpr int kImageWidth = 192, kImageHeight = 96;
constexpr double kMinBakeIntervalS = 0.25;

const std::string kDomeVertex = R"(
varying vec3 vDir;
void main() {
  vDir = position;
  gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
}
)";

const std::string kDomeFragment = R"(
uniform vec3 uSunDir;
uniform vec3 uZenith;
uniform vec3 uHorizon;
uniform vec3 uGroundBounce;
uniform vec3 uSunTint;
uniform float uSunRadiance;
uniform float uSunClarity;
uniform float uDaylight;
uniform float uCloudCover;
uniform float uPaintedClouds;
uniform float uCloudShade;
uniform float uTurbidity;
uniform vec2 uCloudOffset;
varying vec3 vDir;

float hash21(vec2 p) {
  p = fract(p * vec2(123.34, 456.21));
  p += dot(p, p + 45.32);
  return fract(p.x * p.y);
}

float valueNoise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = hash21(i);
  float b = hash21(i + vec2(1.0, 0.0));
  float c = hash21(i + vec2(0.0, 1.0));
  float d = hash21(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float fbm(vec2 p) {
  float v = 0.0;
  float a = 0.5;
  mat2 rot = mat2(0.8, 0.6, -0.6, 0.8);
  for (int i = 0; i < 4; i++) {
    v += a * valueNoise(p);
    p = rot * p * 2.03 + vec2(13.1, 7.7);
    a *= 0.5;
  }
  return v;
}

void main() {
  vec3 dir = normalize(vDir);
  float sunDot = clamp(dot(dir, normalize(uSunDir)), -1.0, 1.0);
  vec3 col;

  if (dir.y < 0.0) {
    float gt = smoothstep(0.0, -0.45, dir.y);
    col = mix(uHorizon * 0.55, uGroundBounce, gt);
    float rim = pow(max(0.0, sunDot), 6.0) * 0.16 * (1.0 - gt) * uDaylight * uSunClarity;
    col += rim * uSunTint;
  } else {
    float elev = max(0.0, dir.y);
    float rayleighT = pow(1.0 - elev, 2.35);
    col = mix(uZenith, uHorizon, rayleighT);

    // Mie forward-scattering solar aureole & horizon glow
    float mieBroad = pow(max(0.0, sunDot), 5.0) * (0.28 + 0.035 * uTurbidity) * uSunClarity;
    float mieTight = pow(max(0.0, sunDot), 56.0) * 1.65 * uSunClarity;
    col += (mieBroad + mieTight) * mix(0.18, 1.0, uDaylight) * uSunTint;

    // HDR sun / moon disc (tone-mapped smoothly by ACESFilmic)
    float discCos = uDaylight > 0.35 ? 0.99925 : 0.99945;
    float disc = smoothstep(discCos - 0.0011, discCos + 0.00035, sunDot);
    col += disc * uSunRadiance * uSunTint;

    // Subtle atmospheric cloud veil across the HDR dome
    float cloudAmt = max(0.08 * uDaylight, uCloudCover) * uPaintedClouds;
    if (elev > 0.02 && cloudAmt > 0.01) {
      vec2 uv = dir.xz / (elev + 0.14) * 0.85 + uCloudOffset;
      float n = fbm(uv);
      float thresh = mix(0.67, 0.25, cloudAmt);
      float density = smoothstep(thresh, thresh + 0.26, n) * smoothstep(0.02, 0.18, elev);
      float silver = pow(max(0.0, sunDot), 12.0) * 0.72 * uSunClarity * uDaylight;
      float baseLum = mix(0.045, 0.80 * uCloudShade, uDaylight);
      vec3 cloudCol = vec3(baseLum, baseLum * 1.01, baseLum * 1.05) + silver * uSunTint;
      col = mix(col, cloudCol, clamp(density * (0.42 + 0.52 * uCloudCover), 0.0, 0.92));
    }

    // Crisp night starfield
    if (uDaylight < 0.35 && elev > 0.06) {
      float nightW = (1.0 - uDaylight / 0.35) * (1.0 - uCloudCover * 0.85);
      vec2 starCell = floor(vec2(atan(dir.z, dir.x), asin(elev)) * 180.0);
      float s = hash21(starCell);
      if (s > 0.9955) {
        float lum = ((s - 0.9955) / 0.0045) * 2.2 * nightW * smoothstep(0.06, 0.28, elev);
        col += lum * vec3(0.88, 0.94, 1.06);
      }
    }
  }

  gl_FragColor = vec4(forOutput(col), 1.0);
}
)";

Color linear(const Rgb& c) { return {c[0], c[1], c[2]}; }

}  // namespace

HdriSky::HdriSky(gfx::Scene& scene) : scene_(scene) {
  dome_ = scene.root.addMesh(gfx::share(gfx::sphere(8500, 32, 20)), gfx::share(gfx::Material{.shading = gfx::Shading::Custom, .side = gfx::Side::Back, .testsDepth = false, .writesDepth = false, .vertexCode = kDomeVertex, .fragmentCode = kDomeFragment}));
  dome_->mesh->order = -120;
  Atmosphere clear;
  clear.windX = 0.6;
  clear.windZ = 0.3;
  update(clear, 0, {});
}

void HdriSky::setEnabled(bool isEnabled) {
  isEnabled_ = isEnabled;
  dome_->isVisible = isEnabled;
  scene_.skyLight = isEnabled ? baked_ : nullptr;
  signature_.clear();  // look again on the next update
}

void HdriSky::update(const Atmosphere& atmosphere, double dt, Vec3 cameraPosition) {
  const HdriSkyParams p = computeHdriSky(atmosphere);
  sunDirection_ = normalize(p.sunDir);
  sunColor_ = linear(p.directSunColor);
  horizon_ = linear(p.horizon);
  dome_->position = cameraPosition;
  const double step = std::min(dt, 0.1);
  cloudOffset_ = {cloudOffset_.x + (atmosphere.windX * 0.002 + 0.0012) * step, cloudOffset_.y + (atmosphere.windZ * 0.002 + 0.0006) * step};
  dome_->mesh->material->uniforms = {
      {"uSunDir", sunDirection_},
      {"uZenith", linear(p.zenith)},
      {"uHorizon", horizon_},
      {"uGroundBounce", linear(p.groundBounce)},
      {"uSunTint", linear(p.sunTint)},
      {"uSunRadiance", float(p.sunRadiance)},
      {"uSunClarity", float(p.sunClarity)},
      {"uDaylight", float(p.daylight)},
      {"uCloudCover", float(p.cloudCover)},
      {"uPaintedClouds", float(paintedClouds_)},
      {"uCloudShade", float(p.cloudShade)},
      {"uTurbidity", float(p.turbidity)},
      {"uCloudOffset", cloudOffset_},
  };
  if (!isEnabled_) return;

  scene_.skyLightIntensity = p.envIntensity;
  sinceBake_ += std::max(0.0, dt);
  const std::string signature = hdriStateSignature(atmosphere);
  if (signature == signature_ || sinceBake_ < kMinBakeIntervalS) return;
  baked_ = lighting_.build(buildEquirectangularHdri(kImageWidth, kImageHeight, skylightParams(p)), kImageWidth, kImageHeight);
  scene_.skyLight = baked_;
  signature_ = signature;
  sinceBake_ = 0;
}

}  // namespace f1
