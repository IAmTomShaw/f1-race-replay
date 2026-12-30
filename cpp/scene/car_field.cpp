#include "car_field.hpp"

#include <limits>

#include "soft_shadows.hpp"

namespace f1 {

namespace {

constexpr double kRideLift = 0.08;          // the road is drawn this far above its centre line
constexpr double kWheelSpinPerMetre = 2.8;  // radians
constexpr double kTeleportM = 25;

// Fields of a car's slot in the replay buffer
enum Field { kX, kY, kZ, kSpeed, kThrottle, kBrake, kLapPositionGear, kTyreDrs };

}  // namespace

// ---- Reading the buffer ----

FrameCursor::FrameCursor(const FrameWindow& w, double frameIndex) : window(w) {
  const int last = w.format.numFrames - 1;
  now = int(clamp(std::floor(frameIndex), 0, last));
  next = std::min(last, now + 1);
  ahead = std::min(last, now + 3);
  behind = std::max(0, now - 2);
  alpha = frameIndex - now;
}

double FrameCursor::at(int frame, int slot, int field, double fallback) const {
  const double v = window.at(frame, slot, field);
  return std::isfinite(v) ? v : fallback;
}

double FrameCursor::blend(int slot, int field) const {
  const double from = window.at(now, slot, field);
  return from + (at(next, slot, field, from) - from) * alpha;
}

// ---- Cars ----

CarState::CarState(gfx::Node& parent, const Driver& d, gfx::NodePtr contactShadow)
    : driver(d), color(gfx::parseHexColor(d.color, 0xe10600)), rig(parent, color, std::move(contactShadow), d.number), pose(suspension.pose()) {}

CarField::CarField(gfx::Node& parent) : group_(parent.addGroup()), fleet_(parent), shadowMap_(paintContactShadow()) {
  gfx::Geometry shape = gfx::plane(2.75, 6.4);
  shape.transform(gfx::compose({}, gfx::axisAngle({1, 0, 0}, -kPi / 2), {1, 1, 1}));
  shadowShape_ = gfx::share(std::move(shape));
}

gfx::NodePtr CarField::makeContactShadow() const {
  auto node = std::make_shared<gfx::Node>();
  node->mesh = std::make_unique<gfx::Mesh>();
  node->mesh->geometry = shadowShape_;
  node->mesh->material = gfx::share(gfx::Material{.shading = gfx::Shading::Unlit, .opacity = 0.65, .map = shadowMap_, .isTransparent = true, .writesDepth = false, .polygonOffset = {-1, -2}});
  node->mesh->order = 1;
  node->position = {0, 0.025, 0.04};
  return node;
}

void CarField::rebuild(const Session& session, double scale) {
  track_ = session.track;
  scale_ = scale;
  fleet_.setRigs({});
  group_->clear();
  cars_.clear();
  std::vector<const CarRig*> rigs;
  for (const Driver& driver : session.drivers) {
    cars_.push_back(std::make_unique<CarState>(*group_, driver, makeContactShadow()));
    CarState& car = *cars_.back();
    car.suspension.enabled = isSuspensionEnabled_;
    car.rig.setScale(scale);
    car.rig.pose(car.pose);
    car.rig.group->isVisible = false;
    rigs.push_back(&car.rig);
  }
  fleet_.setRigs(std::move(rigs));
}

void CarField::setScale(double scale) {
  scale_ = scale;
  for (const auto& car : cars_) car->rig.setScale(scale);
}

void CarField::setSuspensionEnabled(bool isEnabled) {
  isSuspensionEnabled_ = isEnabled;
  for (const auto& car : cars_) {
    car->suspension.enabled = isEnabled;
    if (isEnabled) continue;
    car->suspension.reset();
    car->pose = car->suspension.pose();
    car->rig.pose(car->pose);
  }
}

void CarField::placeCar(CarState& car, int slot, const Step& s) const {
  const FrameCursor& c = s.cursor;
  car.position = {c.blend(slot, kX), c.blend(slot, kY) * s.elevationScale + kRideLift, c.blend(slot, kZ)};
  // Heading and hill pitch from a few frames either side
  Vec3 travel;
  const auto span = [&](Field f) { return c.at(c.ahead, slot, f, c.at(c.next, slot, f, c.window.at(c.now, slot, f))) - c.at(c.behind, slot, f, c.window.at(c.now, slot, f)); };
  travel = {span(kX), span(kY) * s.elevationScale, span(kZ)};
  if (dot(travel, travel) > 0.002) car.forward = normalize(car.forward + (normalize(travel) - car.forward) * 0.35);
  Vec3 right = cross({0, 1, 0}, car.forward);
  right = dot(right, right) < 1e-5 ? Vec3{1, 0, 0} : normalize(right);
  car.rig.group->position = car.position;
  car.rig.group->rotation = gfx::fromRotation(gfx::fromBasis(right, normalize(cross(car.forward, right)), car.forward));
}

void CarField::readTelemetry(CarState& car, int slot, const Step& s) const {
  const FrameCursor& c = s.cursor;
  car.speedKph = c.at(c.now, slot, kSpeed, 0);
  car.brakePct = c.at(c.now, slot, kBrake, 0);
  car.racePosition = int(roundHalfUp(c.at(c.now, slot, kLapPositionGear, 0))) % 10000 / 100;
  const int packed = int(roundHalfUp(c.at(c.now, slot, kTyreDrs, 0)));
  car.rig.setTyre(packed % 1000 / 100);
  car.rig.setDrsOpen(packed % 100 / 10 == 2);
  car.rig.setBraking(car.brakePct > 25);
  car.rig.spinWheels(car.speedKph / 3.6 * s.dt * kWheelSpinPerMetre);
}

int CarField::nearestTrackIndex(const CarState& car) const {
  const int n = track_.size();
  double best = std::numeric_limits<double>::infinity();
  int index = std::max(0, car.trackIndex);
  const auto consider = [&](int i) {
    const double dx = car.position.x - track_.x[size_t(i)], dz = car.position.z - track_.z[size_t(i)];
    if (dx * dx + dz * dz >= best) return;
    best = dx * dx + dz * dz;
    index = i;
  };
  // It is almost always close to where it was
  constexpr int kReach = 24;
  if (car.trackIndex >= 0) {
    for (int off = -kReach; off <= kReach; off++) consider(((car.trackIndex + off) % n + n) % n);
  }
  if (best <= 900) return index;
  best = std::numeric_limits<double>::infinity();
  for (int i = 0; i < n; i++) consider(i);
  return index;
}

CarField::Wheels CarField::wheelsOf(CarState& car, const Scenery& scenery) const {
  car.trackIndex = nearestTrackIndex(car);
  const double centreX = track_.x[size_t(car.trackIndex)], centreZ = track_.z[size_t(car.trackIndex)];
  const double half = track_.widthM / 2, kerbInner = half - 1.1, kerbOuter = half + kKerbWidthM + 0.6;
  Vec3 right = cross({0, 1, 0}, car.forward);
  right = dot(right, right) < 1e-5 ? Vec3{1, 0, 0} : normalize(right);
  Wheels out;
  for (size_t i = 0; i < 4; i++) {
    const WheelCorner& corner = kWheelCorners[i];
    const double x = car.position.x + (right.x * corner.x + car.forward.x * corner.z) * scale_;
    const double z = car.position.z + (right.z * corner.x + car.forward.z * corner.z) * scale_;
    out.positions[i] = {x, 0, z};
    out.fromCentre[i] = std::hypot(x - centreX, z - centreZ);
    if (out.fromCentre[i] > kerbInner && out.fromCentre[i] < kerbOuter) out.kerbHits[i] = std::min(1.0, (out.fromCentre[i] - kerbInner) / 1.4);
    const TerrainSample ground = scenery.softGroundAt(x, z);
    if (ground.inBounds) out.roadHeights[i] = ground.deltaY * (out.fromCentre[i] > half - 0.8 ? 1 : 0.35);
  }
  return out;
}

void CarField::digIn(const CarState& car, const Wheels& wheels, double latAccel, double wetness, Scenery& scenery) const {
  if (car.speedKph / 3.6 <= 4) return;
  const double slip = std::min(1.0, car.brakePct / 100 * 0.75 + std::abs(latAccel) / 38);
  const double half = track_.widthM / 2;
  for (size_t i = 0; i < 4; i++) {
    const double d = wheels.fromCentre[i];
    if (d <= half - 0.65 && !(d > half * 0.48 && slip > 0.42)) continue;
    scenery.imprintWheel({.x = wheels.positions[i].x, .z = wheels.positions[i].z, .radiusM = 2.8, .depthM = 0.048, .loadN = car.pose.normalLoad[i], .slip = slip, .wetness = wetness});
  }
}

void CarField::workSuspension(CarState& car, int index, int slot, const Step& s, Scenery& scenery) {
  const double speedMs = car.speedKph / 3.6;
  // After a jump along the timeline the springs start from rest
  if (!car.hasPrevious || distance(car.position, car.previousPosition) > kTeleportM) {
    car.suspension.reset();
    car.previousForward = car.forward;
    car.previousSpeedMs = speedMs;
    car.hasPrevious = true;
  }
  const CarDynamics dynamics = s.isAdvancing ? estimateCarDynamics(car.previousForward, car.forward, car.previousSpeedMs, speedMs, std::max(s.dt, 1.0 / 120)) : CarDynamics{};
  const Wheels wheels = wheelsOf(car, scenery);
  SuspensionInput input;
  input.dt = s.isAdvancing ? s.dt : 0;
  input.speedMs = speedMs;
  input.longAccel = dynamics.longAccel;
  input.latAccel = dynamics.latAccel;
  input.yawRate = dynamics.yawRate;
  input.brakePct = car.brakePct;
  input.throttlePct = s.cursor.at(s.cursor.now, slot, kThrottle, 0);
  input.drsOpen = int(roundHalfUp(s.cursor.at(s.cursor.now, slot, kTyreDrs, 0))) % 100 / 10 == 2;
  input.roadHeights = wheels.roadHeights;
  input.kerbHits = wheels.kerbHits;
  input.surfaceTime = clock_ + index * 0.37;
  car.pose = car.suspension.step(input);
  car.rig.pose(car.pose);
  if (s.isAdvancing) digIn(car, wheels, dynamics.latAccel, s.atmosphere.wetness, scenery);
  car.previousForward = car.forward;
  car.previousPosition = car.position;
  car.previousSpeedMs = speedMs;
}

void CarField::update(const Step& s, Scenery& scenery) {
  if (s.isAdvancing) clock_ += s.dt;
  for (size_t i = 0; i < cars_.size(); i++) {
    CarState& car = *cars_[i];
    const int slot = int(i) + 1;  // slot 0 holds the frame's own data
    car.isVisible = std::isfinite(s.cursor.window.at(s.cursor.now, slot, kX));
    // Keep every driver's suspension and telemetry live when inspecting a single car.
    car.rig.group->isVisible = car.isVisible && (s.detailDriver < 0 || s.detailDriver == int(i));
    if (!car.isVisible) {
      car.hasPrevious = false;
      continue;
    }
    placeCar(car, slot, s);
    readTelemetry(car, slot, s);
    workSuspension(car, int(i), slot, s, scenery);
    const ContactShadow shadow = computeContactShadow(car.pose.rideHeightDeltaM, s.atmosphere.cloudCover, s.atmosphere.daylight, s.hasSoftShadows);
    car.rig.contactShadow->isVisible = shadow.visible;
    if (!shadow.visible) continue;
    car.rig.contactShadow->mesh->material->opacity = shadow.opacity;
    car.rig.contactShadow->scale = {shadow.scale, 1, shadow.scale};
  }
  fleet_.update();
}

std::vector<CarMotion> CarField::motion() const {
  std::vector<CarMotion> out;
  for (const auto& car : cars_) out.push_back({car->rig.group->isVisible, car->position, car->forward, scale_, car->speedKph, car->brakePct, car->pose.bottoming, car->pose.chassisHeave});
  return out;
}

}  // namespace f1
