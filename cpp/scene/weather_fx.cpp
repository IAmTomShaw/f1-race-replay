#include "random.hpp"
#include "sky.hpp"
#include "surface_library.hpp"

namespace f1 {

using gfx::Color;
using gfx::Material;

namespace {

constexpr int kMaxDrops = 9000, kMaxClouds = 36;
// Rain falls in a box around the camera that grows with the distance to what it looks at
constexpr double kBoxMin = 48, kBoxMax = 512, kBoxReference = 64;
constexpr double kDrizzleFallMs = 5, kRainFallMs = 11, kWindCarry = 0.6, kStreakS = 0.05;
// Faster than the real wind, so the motion reads at the scale of a circuit
constexpr double kCloudDriftScale = 8, kCloudOpacity = 0.62;
// From above, clouds thin to a veil so the race stays visible
constexpr double kVeilFromAbove = 0.35;

const std::string kSkyVertex = R"(
varying vec3 direction;
void main() {
  direction = position;
  gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
}
)";
const std::string kSkyFragment = R"(
uniform vec3 zenith;
uniform vec3 horizon;
varying vec3 direction;
void main() {
  float elevation = normalize(direction).y;
  gl_FragColor = vec4(forOutput(mix(horizon, zenith, smoothstep(-0.025, 0.6, elevation))), 1.0);
}
)";

const std::string kRainVertex = R"(
uniform vec3 uCenter;
uniform float uBox;
uniform vec3 uOffset;
uniform vec3 uStreak;
layout(location = 9) in float aEnd;
varying float vEnd;
varying float vFade;

void main() {
  // Drops sit on a lattice fixed in the world, wrapped into a box around the camera
  vec3 origin = uCenter - 0.5 * uBox;
  vec3 p = mod(position * uBox + uOffset - origin, uBox) + origin;
  p -= uStreak * aEnd;
  vEnd = aEnd;
  // Fade drops right in front of the lens instead of drawing huge streaks
  vFade = smoothstep(uBox * 0.04, uBox * 0.15, distance(p, cameraPosition));
  gl_Position = projectionMatrix * viewMatrix * vec4(p, 1.0);
}
)";

const std::string kRainFragment = R"(
uniform vec3 uColor;
uniform float uOpacity;
varying float vEnd;
varying float vFade;

void main() {
  gl_FragColor = vec4(forOutput(uColor), uOpacity * vFade * mix(1.0, 0.15, vEnd));
}
)";

double orZero(const std::optional<double>& v) { return v.value_or(0); }

/** v moved into 0..size by whole sizes. */
double wrapped(double v, double size) { return v - size * std::floor(v / size); }

}  // namespace

WeatherFx::WeatherFx(gfx::Scene& scene) : scene_(scene), target_(atmosphereFor({}, 0, 0)), current_(target_) {
  sky_ = scene.root.addMesh(gfx::share(gfx::sphere(8000, 20, 12)), gfx::share(Material{.shading = gfx::Shading::Custom, .side = gfx::Side::Back, .isToneMapped = false, .testsDepth = false, .writesDepth = false, .vertexCode = kSkyVertex, .fragmentCode = kSkyFragment}));
  sky_->mesh->order = -100;
  addRain();
  addClouds();
}

void WeatherFx::addRain() {
  gfx::Geometry g;
  g.extraSize = 1;
  gfx::Random random(1234);
  for (int i = 0; i < kMaxDrops; i++) {
    const float x = float(random()), y = float(random()), z = float(random());
    g.positions.insert(g.positions.end(), {x, y, z, x, y, z});
    g.extra.insert(g.extra.end(), {0.f, 1.f});
  }
  rain_ = scene_.root.addMesh(gfx::share(std::move(g)), gfx::share(Material{.shading = gfx::Shading::Custom, .isTransparent = true, .writesDepth = false, .vertexCode = kRainVertex, .fragmentCode = kRainFragment}));
  rain_->isVisible = false;
  rain_->mesh->primitive = gfx::Primitive::Lines;
  rain_->mesh->isCulled = false;
  rain_->mesh->order = 2;
}

void WeatherFx::addClouds() {
  clouds_ = scene_.root.addGroup();
  const auto puff = paintCloud();
  const auto square = gfx::share(gfx::plane(1, 1));
  gfx::Random random(99);
  for (int i = 0; i < kMaxClouds; i++) {
    const auto node = clouds_->addMesh(square, gfx::share(Material{.shading = gfx::Shading::Unlit, .opacity = 0, .map = puff, .isTransparent = true, .isSprite = true, .writesDepth = false}));
    node->isVisible = false;
    // Clouds appear one by one as cover grows, in a fixed random order
    sprites_.push_back({node, random(), 300, {}});
  }
}

void WeatherFx::setConditions(const WeatherSample* sample) {
  const Condition condition = sample ? sample->condition : Condition{};
  const std::optional<double> direction = sample ? sample->windDirection : std::nullopt, speed = sample ? sample->windSpeed : std::nullopt;
  const std::string key = conditionKey(condition) + "|" + std::to_string(orZero(direction)) + "|" + std::to_string(orZero(speed));
  if (key_ == key) return;
  const bool isNewScene = !key_;
  key_ = key;
  target_ = atmosphereFor(condition, direction, speed);
  if (isNewScene) current_ = goal();
}

Atmosphere WeatherFx::goal() const {
  if (isEnabled_) return target_;
  // Clear and dry, but with the real wind for the flags
  Condition clearSky;
  clearSky.isNight = target_.daylight == 0;
  Atmosphere clear = atmosphereFor(clearSky, 0, 0);
  clear.windX = target_.windX;
  clear.windZ = target_.windZ;
  clear.windStrength = target_.windStrength;
  return clear;
}

void WeatherFx::layoutForCircuit(double cx, double cz, double span) {
  key_.reset();
  centreX_ = cx;
  centreZ_ = cz;
  altitude_ = clamp(span * 0.42, 220, 700);
  half_ = span * 0.85;
  gfx::Random random(42);
  for (Cloud& cloud : sprites_) {
    cloud.size = span * (0.18 + random() * 0.14);
    const double x = random(), y = random(), z = random();
    cloud.base = {(x * 2 - 1) * half_, altitude_ * (0.92 + y * 0.16), (z * 2 - 1) * half_};
    cloud.node->scale = {cloud.size, cloud.size * 0.55, 1};
  }
}

void WeatherFx::update(double dt, const gfx::Camera& camera, Vec3 focus) {
  current_ = approachAtmosphere(current_, goal(), dt);
  sky_->position = camera.position;
  light(distance(camera.position, focus));
  moveRain(dt, camera, focus);
  moveClouds(dt, camera.position);
}

void WeatherFx::light(double focusDistance) {
  const Color zenith = gfx::fromSrgb(current_.skyColor[0], current_.skyColor[1], current_.skyColor[2]);
  const Color horizon = gfx::mix(zenith, gfx::hex(0xdce8f1), 0.015 + current_.daylight * 0.26);
  sky_->mesh->material->uniforms = {{"zenith", zenith}, {"horizon", horizon}};
  scene_.sunIntensity = current_.sunIntensity;
  scene_.hemisphereIntensity = current_.hemiIntensity;
  scene_.fogColor = horizon;
  // Thinner in wide views, so the far side of a long circuit stays visible
  scene_.fogDensity = current_.fogDensity * (1300 / std::max(1300.0, focusDistance));
}

void WeatherFx::moveRain(double dt, const gfx::Camera& camera, Vec3 focus) {
  const double amount = current_.rainAmount;
  rain_->isVisible = amount > 0.01;
  if (!rain_->isVisible) return;
  const double box = std::pow(2, roundHalfUp(std::log2(clamp(distance(camera.position, focus) * 0.5, kBoxMin, kBoxMax))));
  const double scale = box / kBoxReference, heaviness = clamp01((amount - 0.35) / 0.65);
  const Vec3 velocity{current_.windX * kWindCarry * scale, -lerp(kDrizzleFallMs, kRainFallMs, heaviness) * scale, current_.windZ * kWindCarry * scale};
  rainOffset_ = {wrapped(rainOffset_.x + velocity.x * dt, box), wrapped(rainOffset_.y + velocity.y * dt, box), wrapped(rainOffset_.z + velocity.z * dt, box)};
  rain_->mesh->material->uniforms = {
      // With the camera at the back of the box, the rain fills the view
      {"uCenter", camera.position + camera.forward() * (box * 0.35)},
      {"uBox", float(box)},
      {"uOffset", rainOffset_},
      {"uStreak", velocity * (kStreakS * (0.6 + 0.4 * heaviness))},
      {"uColor", gfx::hex(0xc4d4ea) * lerp(0.33, 1.0, current_.daylight)},
      {"uOpacity", float(0.22 + 0.33 * amount)},
  };
  rain_->mesh->drawCount = int(roundHalfUp(amount * kMaxDrops)) * 2;
}

void WeatherFx::moveClouds(double dt, Vec3 cameraPosition) {
  const double width = half_ * 2;
  drift_ = {wrapped(drift_.x + current_.windX * kCloudDriftScale * dt, width), 0, wrapped(drift_.z + current_.windZ * kCloudDriftScale * dt, width)};
  const double veil = 1 - (1 - kVeilFromAbove) * smoothstep(altitude_, altitude_ * 1.25, cameraPosition.y);
  for (const Cloud& cloud : sprites_) {
    const double presence = smoothstep(cloud.threshold - 0.08, cloud.threshold + 0.08, current_.cloudCover);
    cloud.node->isVisible = presence > 0.01;
    if (!cloud.node->isVisible) continue;
    cloud.node->position = {centreX_ + wrapped(cloud.base.x + drift_.x + half_, width) - half_, cloud.base.y, centreZ_ + wrapped(cloud.base.z + drift_.z + half_, width) - half_};
    const double nearFade = smoothstep(cloud.size * 0.5, cloud.size * 1.4, distance(cloud.node->position, cameraPosition));
    cloud.node->mesh->material->opacity = kCloudOpacity * presence * veil * nearFade;
    cloud.node->mesh->material->color = Color{} * current_.cloudShade;
  }
}

}  // namespace f1
