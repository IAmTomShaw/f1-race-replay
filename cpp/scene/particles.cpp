#include "particles.hpp"

namespace f1 {

using gfx::Material;

namespace {

constexpr int kMaxParticles = 2048, kMaxSparks = 900;
constexpr double kParticleRangeM = 250, kSparkRangeM = 320;

// Position and normal slots carry the initial position and velocity.
// The last attribute holds birth time, lifetime and a per-effect parameter.
const std::string kParticleInputs = R"(
layout(location = 9) in vec3 spawnData;
uniform float particleTime;
)";

const std::string kPointVertex = kParticleInputs + R"(
uniform float pixelScale;
uniform vec3 wind;
varying vec2 style;
void main() {
  float age = particleTime - spawnData.x;
  float t = age / spawnData.y;
  bool spray = spawnData.z > 0.0;
  vec3 p = position;
  p.xz += normal.xz * ((1.0 - exp(-2.8 * age)) / 2.8) + wind.xz * (0.45 * age);
  p.y += age * (normal.y + (spray ? -1.8 : 0.1) * age);
  vec4 view = modelViewMatrix * vec4(p, 1.0);
  gl_Position = t >= 1.0 ? vec4(2.0, 2.0, 2.0, 1.0) : projectionMatrix * view;
  float size = abs(spawnData.z) * (0.65 + 1.7 * t) * pixelScale / max(0.5, -view.z);
  gl_PointSize = clamp(size, 1.0, 96.0);
  float opacity = (spray ? 0.39 : 0.25) * min(t * 12.0, 1.0) * (1.0 - t) * (1.0 - t);
  style = vec2(opacity * min(size * size, 1.0), spray ? 1.0 : 0.0);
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
const std::string kSparkVertex = kParticleInputs + R"(
varying float vHeat;
void main() {
  float age = particleTime - spawnData.x;
  float tail = float(gl_VertexID % 2);
  float t = max(0.0, age - 0.022 * tail);
  float floorY = spawnData.z;
  vec3 p = position + normal * t;
  p.y -= 4.905 * t * t;
  // Solve the first impact, then let the spark rebound with 35% restitution.
  if (p.y < floorY) {
    float impactSpeed = sqrt(normal.y * normal.y + 19.62 * max(position.y - floorY, 0.0));
    float after = t - (normal.y + impactSpeed) / 9.81;
    p.y = floorY + max(0.0, after * (0.35 * impactSpeed - 4.905 * after));
  }
  vHeat = pow(max(0.0, 1.0 - age / spawnData.y), 1.5) * (1.0 - tail * 0.75);
  gl_Position = age >= spawnData.y ? vec4(2.0, 2.0, 2.0, 1.0)
                                   : projectionMatrix * modelViewMatrix * vec4(p, 1.0);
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

void store(std::vector<float>& out, size_t i, Vec3 v) {
  out[i * 3] = float(v.x);
  out[i * 3 + 1] = float(v.y);
  out[i * 3 + 2] = float(v.z);
}

}  // namespace

ParticleStream::ParticleStream(gfx::Node& parent, int capacity, gfx::Primitive primitive, Material material)
    : expires_(size_t(capacity)), verticesPerParticle_(primitive == gfx::Primitive::Lines ? 2 : 1) {
  gfx::Geometry g;
  g.positions.resize(size_t(capacity * verticesPerParticle_) * 3);
  g.normals.resize(g.positions.size());
  g.extra.resize(g.positions.size());
  g.extraSize = 3;
  material.shading = gfx::Shading::Custom;
  material.isTransparent = true;
  material.writesDepth = false;
  node_ = parent.addMesh(gfx::share(std::move(g)), gfx::share(std::move(material)));
  node_->mesh->primitive = primitive;
  node_->mesh->isCulled = false;
  reset();
}

void ParticleStream::reset() {
  next_ = 0;
  time_ = lastExpiry_ = 0;
  node_->mesh->drawCount = 0;
}

void ParticleStream::advance(double dt) {
  time_ += dt;
  if (time_ >= lastExpiry_) reset();
  uniforms()["particleTime"] = float(time_);
}

void ParticleStream::spawn(Vec3 origin, Vec3 velocity, double life, double parameter) {
  gfx::Geometry& g = *node_->mesh->geometry;
  const int first = next_ * verticesPerParticle_;
  for (int i = first; i < first + verticesPerParticle_; i++) {
    store(g.positions, i, origin);
    store(g.normals, i, velocity);
    store(g.extra, i, {time_, life, parameter});
  }
  expires_[next_] = time_ + life;
  lastExpiry_ = std::max(lastExpiry_, expires_[next_]);
  next_ = (next_ + 1) % int(expires_.size());
  g.markChanged(first, verticesPerParticle_);
  node_->mesh->drawCount = std::max(node_->mesh->drawCount, first + verticesPerParticle_);
}

int ParticleStream::count() const {
  const int used = node_->mesh->drawCount / verticesPerParticle_;
  return int(std::count_if(expires_.begin(), expires_.begin() + used, [this](double end) { return end > time_; }));
}

// ---- Spray and dust ----

Particles::Particles(gfx::Node& parent)
    : stream_(parent, kMaxParticles, gfx::Primitive::Points, {.vertexCode = kPointVertex, .fragmentCode = kPointFragment}) {}

void Particles::reset() {
  stream_.reset();
  emitters_.clear();
}

void Particles::update(double dt, double pixelsPerMetre, Vec3 cameraPosition, const std::vector<CarMotion>& cars, double wetness, Vec3 wind) {
  stream_.uniforms()["pixelScale"] = float(pixelsPerMetre);
  stream_.uniforms()["wind"] = wind;
  if (dt <= 0) return;
  stream_.advance(dt);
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
    const int amount = std::min(int(emitter.credit), kMaxParticles);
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
  const Vec3 origin = {along.x + (f.z * side - f.x * rear) * car.scale, y + (0.20 + random_() * 0.34) * car.scale, along.z - (f.x * side + f.z * rear) * car.scale};
  const Vec3 velocity = {f.z * drift - f.x * wake, (isSpray ? 1.1 : 0.45) + random_() * 2, -f.x * drift - f.z * wake};
  const double life = (isSpray ? 0.55 : 0.32) + random_() * 0.45;
  const double size = (isSpray ? 0.7 : 0.55) + random_() * 1.4;
  stream_.spawn(origin, velocity, life, isSpray ? size : -size);
}

// ---- Sparks ----

Sparks::Sparks(gfx::Node& parent)
    : stream_(parent, kMaxSparks, gfx::Primitive::Lines,
              {.blending = gfx::Blending::Additive, .vertexCode = kSparkVertex, .fragmentCode = kSparkFragment}) {}

void Sparks::reset() {
  stream_.reset();
  credit_.clear();
}

void Sparks::update(double dt, Vec3 cameraPosition, const std::vector<CarMotion>& cars, double wetness) {
  if (dt <= 0) return;
  stream_.advance(dt);
  credit_.resize(cars.size());
  for (size_t i = 0; i < cars.size(); i++) {
    const CarMotion& car = cars[i];
    if (!car.isVisible || distance(car.position, cameraPosition) > kSparkRangeM) continue;
    credit_[i] += sparkRate(car.speedKph, car.bottoming, -car.chassisHeave, wetness) * dt;
    for (; credit_[i] >= 1; credit_[i]--) spawn(car);
  }
}

void Sparks::spawn(const CarMotion& car) {
  const Vec3 f = car.forward;
  const double across = (random_() - 0.5) * 0.5, back = 0.4 + random_() * 1.6;
  // They leave the plank at a fraction of road speed, so relative to the car they stream backwards
  const double carried = car.speedKph / 3.6 * (0.25 + random_() * 0.35), spread = (random_() - 0.5) * 7;
  Spark s;
  s.pos = car.position + Vec3{f.z * across - f.x * back, 0.06, -f.x * across - f.z * back} * car.scale;
  s.vel = {f.x * carried + f.z * spread, 1.5 + random_() * 5.5, f.z * carried - f.x * spread};
  s.floor = car.position.y + 0.02;
  s.life = 0.25 + random_() * 0.6;
  stream_.spawn(s.pos, s.vel, s.life, s.floor);
}

}  // namespace f1
