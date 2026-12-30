#include "particles.hpp"

namespace f1 {

using gfx::Material;

namespace {

constexpr int kMaxParticles = 2048, kMaxSparks = 900;
constexpr double kParticleRangeM = 250, kSparkRangeM = 320;
constexpr double kStreakS = 0.022;

const std::string kPointVertex = R"(
layout(location = 9) in vec3 appearance;
uniform float pixelScale;
varying vec2 style;
void main() {
  vec4 view = modelViewMatrix * vec4(position, 1.0);
  gl_Position = projectionMatrix * view;
  float size = appearance.x * pixelScale / max(0.5, -view.z);
  gl_PointSize = clamp(size, 1.0, 96.0);
  style = vec2(appearance.y * min(size * size, 1.0), appearance.z);
}
)";
const std::string kPointFragment = R"(
varying vec2 style;
void main() {
  vec2 p = gl_PointCoord * 2.0 - 1.0;
  float shape = max(0.0, 1.0 - dot(p, p));
  gl_FragColor = vec4(forOutput(mix(vec3(0.34, 0.30, 0.25), vec3(0.56, 0.69, 0.80), style.y)), shape * shape * style.x);
}
)";
const std::string kSparkVertex = R"(
layout(location = 9) in float heat;
varying float vHeat;
void main() {
  vHeat = heat;
  gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
}
)";
// Fresh sparks are far above the bloom threshold
const std::string kSparkFragment = R"(
varying float vHeat;
void main() {
  vec3 glow = mix(vec3(1.0, 0.16, 0.02), vec3(1.0, 0.66, 0.28), vHeat);
  gl_FragColor = vec4(forOutput(glow * vHeat * 9.0), 1.0);
}
)";

gfx::NodePtr addStream(gfx::Node& parent, int vertices, int extraSize, gfx::Primitive primitive, Material material) {
  gfx::Geometry g;
  g.positions.resize(size_t(vertices) * 3);
  g.extra.resize(size_t(vertices * extraSize));
  g.extraSize = extraSize;
  material.shading = gfx::Shading::Custom;
  material.isTransparent = true;
  material.writesDepth = false;
  const auto node = parent.addMesh(gfx::share(std::move(g)), gfx::share(std::move(material)));
  node->mesh->primitive = primitive;
  node->mesh->isCulled = false;
  node->mesh->drawCount = 0;
  return node;
}

void store(std::vector<float>& out, size_t i, Vec3 v) {
  out[i * 3] = float(v.x);
  out[i * 3 + 1] = float(v.y);
  out[i * 3 + 2] = float(v.z);
}

}  // namespace

// ---- Spray and dust ----

Particles::Particles(gfx::Node& parent) : node_(addStream(parent, kMaxParticles, 3, gfx::Primitive::Points, {.vertexCode = kPointVertex, .fragmentCode = kPointFragment})) {}

void Particles::reset() {
  pool_.clear();
  emitters_.clear();
  node_->mesh->drawCount = 0;
}

void Particles::age(double dt, Vec3 wind) {
  const double drag = std::exp(-2.8 * dt);
  for (Particle& p : pool_) {
    p.age += dt;
    p.velocity = {p.velocity.x * drag, p.velocity.y - (p.isSpray ? 3.6 : -0.2) * dt, p.velocity.z * drag};
    p.position = p.position + (p.velocity + Vec3{wind.x * 0.45, 0, wind.z * 0.45}) * dt;
  }
  std::erase_if(pool_, [](const Particle& p) { return p.age >= p.life || p.position.y < p.floor; });

  gfx::Geometry& g = *node_->mesh->geometry;
  for (size_t i = 0; i < pool_.size(); i++) {
    const Particle& p = pool_[i];
    const double t = p.age / p.life;
    store(g.positions, i, p.position);
    store(g.extra, i, {p.size * (0.65 + t * 1.7), (p.isSpray ? 0.39 : 0.25) * std::min(t * 12, 1.0) * (1 - t) * (1 - t), p.isSpray ? 1.0 : 0.0});
  }
  g.markChanged(0, int(pool_.size()));
  node_->mesh->drawCount = int(pool_.size());
}

void Particles::update(double dt, double pixelsPerMetre, Vec3 cameraPosition, const std::vector<CarMotion>& cars, double wetness, Vec3 wind) {
  node_->mesh->material->uniforms = {{"pixelScale", float(pixelsPerMetre)}};
  if (dt <= 0) return;
  age(dt, wind);
  emitters_.resize(cars.size());
  for (size_t i = 0; i < cars.size(); i++) emit(emitters_[i], cars[i], dt, cameraPosition, wetness);
}

void Particles::emit(Emitter& emitter, const CarMotion& car, double dt, Vec3 cameraPosition, double wetness) {
  if (!car.isVisible || distance(car.position, cameraPosition) > kParticleRangeM) {
    emitter.isReady = false;
    return;
  }
  const double moved = emitter.isReady ? distance(emitter.position, car.position) : 0;
  if (moved > 40 || moved < 0.001) {
    emitter.credit = 0;
  } else {
    const double speed = smoothstep(35, 240, car.speedKph);
    const double spray = wetness * speed, dust = (1 - wetness) * speed * 0.35 * smoothstep(55, 95, car.brakePct);
    emitter.credit += (spray * 90 + dust * 75) * dt;
    const int amount = std::min(int(emitter.credit), kMaxParticles - int(pool_.size()));
    emitter.credit = std::fmod(emitter.credit, 1);
    for (int i = 0; i < amount; i++) spawn(car, emitter.position, (i + 0.5) / amount, random_() * (spray + dust) < spray);
  }
  emitter.isReady = true;
  emitter.position = car.position;
}

void Particles::spawn(const CarMotion& car, Vec3 previous, double fraction, bool isSpray) {
  const Vec3 f = car.forward;
  const double sign = random_() < 0.5 ? -1 : 1;
  const double side = sign * (0.7 + random_() * 0.38), rear = 1.65 + random_() * 0.55;
  const double drift = sign * (0.8 + random_() * 2), wake = (isSpray ? 7 : 3) + random_() * 5;
  const Vec3 along = previous + (car.position - previous) * fraction;
  const double y = along.y - f.y * rear * car.scale;
  Particle p;
  p.position = {along.x + (f.z * side - f.x * rear) * car.scale, y + (0.20 + random_() * 0.34) * car.scale, along.z - (f.x * side + f.z * rear) * car.scale};
  p.velocity = {f.z * drift - f.x * wake, (isSpray ? 1.1 : 0.45) + random_() * 2, -f.x * drift - f.z * wake};
  p.floor = y - 0.25;
  p.age = 0;
  p.life = (isSpray ? 0.55 : 0.32) + random_() * 0.45;
  p.size = (isSpray ? 0.7 : 0.55) + random_() * 1.4;
  p.isSpray = isSpray;
  pool_.push_back(p);
}

// ---- Sparks ----

Sparks::Sparks(gfx::Node& parent) : node_(addStream(parent, kMaxSparks * 2, 1, gfx::Primitive::Lines, {.blending = gfx::Blending::Additive, .vertexCode = kSparkVertex, .fragmentCode = kSparkFragment})) {}

void Sparks::reset() {
  sparks_.clear();
  credit_.clear();
  node_->mesh->drawCount = 0;
}

void Sparks::update(double dt, Vec3 cameraPosition, const std::vector<CarMotion>& cars, double wetness) {
  if (dt <= 0) return;
  std::vector<Spark> next;
  for (const Spark& spark : sparks_) {
    if (const auto moved = stepSpark(spark, dt)) next.push_back(*moved);
  }
  credit_.resize(cars.size());
  for (size_t i = 0; i < cars.size(); i++) {
    const CarMotion& car = cars[i];
    if (!car.isVisible || distance(car.position, cameraPosition) > kSparkRangeM) continue;
    credit_[i] += sparkRate(car.speedKph, car.bottoming, -car.chassisHeave, wetness) * dt;
    for (; credit_[i] >= 1; credit_[i]--) next.push_back(spawn(car));
  }
  if (next.size() > kMaxSparks) next.erase(next.begin(), next.end() - kMaxSparks);
  sparks_ = std::move(next);
  upload();
}

Spark Sparks::spawn(const CarMotion& car) {
  const Vec3 f = car.forward;
  const double across = (random_() - 0.5) * 0.5, back = 0.4 + random_() * 1.6;
  // They leave the plank at a fraction of road speed, so relative to the car they stream backwards
  const double carried = car.speedKph / 3.6 * (0.25 + random_() * 0.35), spread = (random_() - 0.5) * 7;
  Spark s;
  s.pos = car.position + Vec3{f.z * across - f.x * back, 0.06, -f.x * across - f.z * back} * car.scale;
  s.vel = {f.x * carried + f.z * spread, 1.5 + random_() * 5.5, f.z * carried - f.x * spread};
  s.floor = car.position.y + 0.02;
  s.life = 0.25 + random_() * 0.6;
  return s;
}

void Sparks::upload() {
  gfx::Geometry& g = *node_->mesh->geometry;
  for (size_t i = 0; i < sparks_.size(); i++) {
    const Spark& s = sparks_[i];
    const double glow = std::pow(1 - s.age / s.life, 1.5);
    store(g.positions, i * 2, s.pos);
    store(g.positions, i * 2 + 1, s.pos - s.vel * kStreakS);
    g.extra[i * 2] = float(glow);
    g.extra[i * 2 + 1] = float(glow * 0.25);
  }
  g.markChanged(0, int(sparks_.size()) * 2);
  node_->mesh->drawCount = int(sparks_.size()) * 2;
}

}  // namespace f1
