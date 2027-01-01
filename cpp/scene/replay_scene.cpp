#include "replay_scene.hpp"

#include "soft_shadows.hpp"

namespace f1 {

using gfx::hex;

namespace {

constexpr size_t kTrailPoints = 90;
constexpr double kHemisphereShareWithHdri = 0.25;  // the sky map already lights the scene from above
constexpr double kDryRoadShine = 0.07, kWetRoadShine = 0.85, kWaterShine = 0.7;
constexpr double kClickSlop = 5;
constexpr double kDegrees = 180 / kPi;

// Fields of slot 0, which holds the frame's own data
enum FrameField { kTime, kLeaderLap, kSafetyX, kSafetyY, kSafetyZ, kSafetyAlpha };

gfx::NodePtr addTrail(gfx::Node& root) {
  gfx::Geometry g;
  g.positions.resize(kTrailPoints * 3);
  const auto node = root.addMesh(gfx::share(std::move(g)), gfx::share(gfx::Material{.shading = gfx::Shading::Unlit, .color = hex(0x00e5ff), .opacity = 0.72, .isTransparent = true}));
  node->mesh->primitive = gfx::Primitive::LineStrip;
  node->mesh->isCulled = false;
  node->mesh->drawCount = 0;
  return node;
}

}  // namespace

ReplayScene::ReplayScene()
    : weather_(scene_), sky_(scene_), cinematic_(renderer_), particles_(scene_.root), sparks_(scene_.root), trackside_(scene_.root), scenery_(scene_.root, surfaces_), track_(scene_.root, surfaces_), cars_(scene_.root), safetyCar_(scene_.root), trail_(addTrail(scene_.root)) {
  isOn_.fill(true);
  scene_.background = scene_.fogColor = hex(0x090d16);
  scene_.hemisphereSky = hex(0x9ec5ff);
  scene_.hemisphereGround = hex(0x18221c);
  scene_.fillDirection = {-500, 320, -450};
  scene_.fillColor = hex(0x5588ff);
  scene_.fillIntensity = 0.55;
  weather_.setGradientSkyVisible(false);
  cars_.setParts(placeholderCarParts(surfaces_));
  safetyCar_.group->scale = {carScale_, carScale_, carScale_};
  syncClouds();
}

void ReplayScene::resize(double width, double height, double pixelRatio) {
  width_ = std::max(1.0, width);
  height_ = std::max(1.0, height);
  cameras_.camera.aspect = width_ / height_;
  cameras_.controls.viewHeight = height_;
  renderer_.setWindowSize(int(width_ * pixelRatio), int(height_ * pixelRatio));
  cinematic_.resize();
}

void ReplayScene::setCarModel(std::span<const uint8_t> glb) { cars_.setParts(loadCarParts(glb, surfaces_)); }

void ReplayScene::load(const Session& session) {
  session_ = session;
  const Bounds& b = session.bounds;
  circuitSpan_ = std::max({200.0, b.maxX - b.minX, b.maxZ - b.minZ});
  stands_ = planGrandstands(session.track);
  cars_.rebuild(session, carScale_);
  std::vector<gfx::NodePtr> movers{safetyCar_.group};
  for (const auto& car : cars_.cars()) movers.push_back(car->rig.group);
  cinematic_.setMovers(std::move(movers));
  selectDriver(std::min(selected_, std::max(0, int(session.drivers.size()) - 1)));
  resetMotion();

  trackside_.rebuild(session.track, stands_, elevationScale_);
  scenery_.rebuild(session, stands_, circuitSpan_, elevationScale_);
  rebuildTrack();
  const double cx = (b.minX + b.maxX) / 2, cz = (b.minZ + b.maxZ) / 2;
  weather_.layoutForCircuit(cx, cz, circuitSpan_);
  // The CSV origin is the timing line. Tall north-south layouts need extra
  // room on the near side of the tilted orbit view.
  const double framing = session.hasCircuitCSV ? std::max(circuitSpan_, 1.34 * (b.maxZ - b.minZ)) : circuitSpan_;
  cameras_.frameCircuit({cx, b.maxY * elevationScale_ * 0.3, cz}, framing);
}

void ReplayScene::rebuildTrack() {
  if (!session_) return;
  track_.rebuild(*session_, elevationScale_);
  std::vector<effects::MirrorSurface> mirrors{{
      track_.road(), [this] { return lerp(kDryRoadShine, kWetRoadShine, atmosphere().wetness); },
      [this] { return track_.roadPlane(focus()); }}};
  if (scenery_.water()) {
    mirrors.push_back({scenery_.water(), [] { return kWaterShine; },
                       [this] { return gfx::MirrorPlane{{0, 1, 0}, scenery_.water()->world[13]}; }});
  }
  cinematic_.setMirrors(std::move(mirrors));
}

// ---- Controls ----

void ReplayScene::setFeature(Feature feature, bool isOn) {
  isOn_[size_t(feature)] = isOn;
  switch (feature) {
    case Feature::Tags:
    case Feature::Corners:
    case Feature::SoftShadows: break;  // read when drawing
    case Feature::DrsZones: track_.setDrsVisible(isOn); break;
    case Feature::Trail: trail_->isVisible = isOn; break;
    case Feature::Crowds: trackside_.setVisible(isOn); break;
    case Feature::Weather: weather_.setEnabled(isOn); break;
    case Feature::TerrainDeformation: scenery_.setSoftGroundEnabled(isOn); break;
    case Feature::Suspension: cars_.setSuspensionEnabled(isOn); break;
    case Feature::HdriSky:
      sky_.setEnabled(isOn);
      weather_.setGradientSkyVisible(!isOn);
      break;
    case Feature::Cinematic:
      particles_.setVisible(isOn);
      sparks_.setVisible(isOn);
      resetMotion();
      break;
    case Feature::Bloom: cinematic_.switches.hasBloom = isOn; break;
    case Feature::Reflections: cinematic_.switches.hasReflections = isOn; break;
    case Feature::GlobalIllumination: cinematic_.switches.hasGlobalIllumination = isOn; break;
    case Feature::Clouds: cinematic_.switches.hasClouds = isOn; break;
  }
  syncClouds();
}

/** The flat and painted clouds step aside for the volumetric ones. */
void ReplayScene::syncClouds() {
  const bool isVolumetric = hasFeature(Feature::Cinematic) && hasFeature(Feature::Clouds);
  weather_.setCloudSpritesVisible(!isVolumetric);
  sky_.setPaintedClouds(isVolumetric ? 0 : 1);
}

void ReplayScene::setCameraMode(CameraMode mode) {
  if ((mode == CameraMode::Detail) != (cameras_.mode() == CameraMode::Detail)) resetMotion();
  else if (mode != cameras_.mode()) cinematic_.resetMotion();
  cameras_.setMode(mode, circuitSpan_);
  if (selected_ >= 0 && selected_ < int(cars().size())) cars()[size_t(selected_)]->rig.setSelected(mode != CameraMode::Detail);
}

void ReplayScene::setElevationScale(double scale) {
  resetMotion();
  elevationScale_ = scale;
  scenery_.setElevationScale(scale);
  if (!session_) return;
  rebuildTrack();
  trackside_.rebuild(session_->track, stands_, scale);
}

void ReplayScene::setCarScale(double scale) {
  resetMotion();
  carScale_ = scale;
  cars_.setScale(scale);
  safetyCar_.group->scale = {scale, scale, scale};
}

void ReplayScene::selectDriver(int index) {
  if (index != selected_ && cameras_.mode() == CameraMode::Detail) resetMotion();
  else if (index != selected_) cinematic_.resetMotion();
  selected_ = index;
  trailPoints_.clear();
  for (size_t i = 0; i < cars().size(); i++) {
    const bool isSelected = int(i) == index;
    cars()[i]->rig.setSelected(isSelected && cameras_.mode() != CameraMode::Detail);
    if (isSelected) trail_->mesh->material->color = hex(cars()[i]->color);
  }
}

void ReplayScene::resetMotion() {
  cinematic_.resetMotion();
  particles_.reset();
  sparks_.reset();
}

// ---- Pointer ----

gfx::Ray ReplayScene::rayAt(const gfx::PointerEvent& e) const { return cameras_.camera.rayThrough(e.x / width_ * 2 - 1, 1 - e.y / height_ * 2); }

void ReplayScene::sculptAt(const gfx::PointerEvent& e) {
  if (const auto hit = scenery_.pickSoftGround(rayAt(e))) {
    scenery_.sculpt({.x = hit->x, .z = hit->z, .radiusM = 16, .strengthM = 0.42, .mode = e.alt ? SculptMode::Raise : SculptMode::Crater}, atmosphere().wetness);
  }
}

void ReplayScene::pointerDown(const gfx::PointerEvent& e) {
  pressedAt_ = {e.x, e.y};
  isSculpting_ = e.shift && hasFeature(Feature::TerrainDeformation) && cameras_.isFree();
  if (isSculpting_) sculptAt(e);
  else cameras_.controls.pointerDown(e);
}

void ReplayScene::pointerMove(const gfx::PointerEvent& e) {
  if (isSculpting_) sculptAt(e);
  else cameras_.controls.pointerMove(e);
}

int ReplayScene::pointerUp(const gfx::PointerEvent& e) {
  cameras_.controls.pointerUp(e);
  if (isSculpting_) {
    isSculpting_ = false;
    return -1;
  }
  if (std::hypot(e.x - pressedAt_.x, e.y - pressedAt_.y) >= kClickSlop) return -1;
  const int index = cars_.pick(rayAt(e));
  if (index >= 0) selectDriver(index);
  return index;
}

// ---- Each frame ----

void ReplayScene::moveSafetyCar(const FrameCursor& c, double dt) {
  clock_ += dt;
  const double x = c.window.at(c.now, 0, kSafetyX);
  const bool isOut = cameras_.mode() != CameraMode::Detail && std::isfinite(x) && c.window.at(c.now, 0, kSafetyAlpha) > 0.02;
  safetyCar_.group->isVisible = isOut;
  scene_.lamp.intensity = 0;
  if (!isOut) return;
  safetyCar_.group->position = {c.blend(0, kSafetyX), c.blend(0, kSafetyY) * elevationScale_ + 0.08, c.blend(0, kSafetyZ)};
  const double y = c.window.at(c.now, 0, kSafetyY), z = c.window.at(c.now, 0, kSafetyZ);
  const double frameDt = c.window.at(c.next, 0, kTime) - c.window.at(c.now, 0, kTime), nextX = c.window.at(c.next, 0, kSafetyX);
  if (frameDt > 0 && std::isfinite(nextX)) safetyCar_.speedKph = std::hypot(nextX - x, c.window.at(c.next, 0, kSafetyZ) - z) / frameDt * 3.6;

  const Vec3 travel{c.window.at(c.ahead, 0, kSafetyX) - x, (c.window.at(c.ahead, 0, kSafetyY) - y) * elevationScale_, c.window.at(c.ahead, 0, kSafetyZ) - z};
  if (std::isfinite(travel.x) && dot(travel, travel) > 0.01) {
    const Vec3 forward = normalize(travel), right = normalize(cross({0, 1, 0}, forward));
    safetyCar_.group->rotation = gfx::fromRotation(gfx::fromBasis(right, normalize(cross(forward, right)), forward));
    safetyCar_.forward = forward;
  }
  safetyCar_.flash(std::sin(clock_ * 18) > 0);
  const gfx::Node& body = *safetyCar_.group;
  scene_.lamp = {body.position + gfx::rotate(body.rotation, Vec3{0, SafetyCar::kLampHeight, -0.15} * carScale_), hex(0xffa000), safetyCar_.isBright() ? 28.0 : 6.0, SafetyCar::kLampRange, SafetyCar::kLampDecay};
}

const CarState* ReplayScene::followed() const {
  if (selected_ < 0 || selected_ >= int(cars().size()) || !cars()[size_t(selected_)]->isVisible) return nullptr;
  return cars()[size_t(selected_)].get();
}

void ReplayScene::growTrail(const CarState& car) {
  if (!hasFeature(Feature::Trail)) return;
  if (trailPoints_.empty() || distance(trailPoints_.back(), car.position) > std::sqrt(2.5)) {
    trailPoints_.push_back(car.position + Vec3{0, 0.35 * carScale_, 0});
    if (trailPoints_.size() > kTrailPoints) trailPoints_.erase(trailPoints_.begin());
  }
  gfx::Geometry& g = *trail_->mesh->geometry;
  for (size_t i = 0; i < trailPoints_.size(); i++) {
    g.positions[i * 3] = float(trailPoints_[i].x);
    g.positions[i * 3 + 1] = float(trailPoints_[i].y);
    g.positions[i * 3 + 2] = float(trailPoints_[i].z);
  }
  g.markChanged(0, int(trailPoints_.size()));
  trail_->mesh->drawCount = int(trailPoints_.size());
}

Vec3 ReplayScene::focus() const {
  const CarState* car = followed();
  return car && !cameras_.isFree() ? car->position : cameras_.controls.target;
}

void ReplayScene::light(double dt) {
  weather_.update(dt, cameras_.camera, focus());
  sky_.update(atmosphere(), dt, cameras_.camera.position);
  if (hasFeature(Feature::HdriSky)) {
    scene_.sunColor = sky_.sunColor();
    scene_.hemisphereIntensity *= kHemisphereShareWithHdri;
    scene_.fogColor = sky_.horizonColor();
  } else {
    scene_.sunColor = hex(0xfff4e0);
  }
  const Atmosphere& a = atmosphere();
  const ShadowRigConfig rig = computeShadowRig({.focus = focus(), .cameraPos = cameras_.camera.position, .sunDir = sky_.sunDirection(), .circuitSpan = circuitSpan_, .mapSize = double(gfx::Renderer::kShadowMapSize), .cloudCover = a.cloudCover, .rainAmount = a.rainAmount, .daylight = a.daylight, .softEnabled = hasFeature(Feature::SoftShadows)});
  scene_.sunPosition = rig.lightPos;
  scene_.sunTarget = rig.targetPos;
  scene_.sunShadow = {rig.halfExtent, rig.near, rig.far, rig.radius, rig.intensity, rig.bias, rig.normalBias};
}

void ReplayScene::draw(double dt, bool isAdvancing) {
  if (!hasFeature(Feature::Cinematic)) return renderer_.render(scene_, cameras_.camera, nullptr);
  const Atmosphere& a = atmosphere();
  const double step = isAdvancing ? dt : 0;
  const std::vector<CarMotion> motion = cars_.motion();
  const double pixelsPerMetre = cinematic_.frameHeight() * cameras_.camera.projection()[5] * 0.5;
  particles_.update(step, pixelsPerMetre, cameras_.camera.position, motion, a.wetness, {a.windX, 0, a.windZ});
  sparks_.update(step, cameras_.camera.position, motion, a.wetness);
  cinematic_.draw(scene_, cameras_.camera, a, session_->bounds.minY * elevationScale_, dt);
}

void ReplayScene::update(const FrameWindow& window, double frameIndex, double dt, bool isAdvancing) {
  if (!session_ || window.format.numFrames == 0 || window.floats.empty()) return;
  const FrameCursor cursor(window, frameIndex);
  moveSafetyCar(cursor, dt);
  const int detail = cameras_.mode() == CameraMode::Detail ? selected_ : -1;
  cars_.update({cursor, dt, elevationScale_, isAdvancing, hasFeature(Feature::SoftShadows), atmosphere(), detail}, scenery_);
  scenery_.sync(atmosphere().wetness);

  const CarState* car = followed();
  if (car) growTrail(*car);
  const CameraSubject subject = car ? CameraSubject{car->position, car->forward, carScale_, car->pose.chassisHeave, car->pose.chassisPitch} : CameraSubject{};
  cameras_.update(car ? &subject : nullptr, dt);
  // At kilometre distances a fixed half-metre near plane cannot distinguish
  // the road from the ground underneath it in the depth buffer.
  cameras_.camera.near = cameras_.isFree() ? clamp((cameras_.camera.position.y - session_->bounds.maxY * elevationScale_) * 0.02, 0.5, 50) : 0.5;
  light(dt);
  const Atmosphere& a = atmosphere();
  trackside_.update(dt, {a.windX, 0, a.windZ}, a.windStrength, cameras_.camera.position);
  track_.setWetness(a.wetness);
  draw(dt, isAdvancing);
}

void ReplayScene::lookFrom(Vec3 position, Vec3 target) {
  cameras_.camera.position = position;
  cameras_.controls.target = target;
  cameras_.controls.update();
}

// ---- Read-outs ----

SceneParts ReplayScene::parts() const {
  const auto [lowest, highest] = scenery_.softGroundRange();
  return {track_.isDrsVisible(), trail_->isVisible, trackside_.isVisible(), weather_.isGradientSkyVisible(), weather_.areCloudSpritesVisible(), scenery_.isSoftGroundVisible(), bool(scenery_.water()),
          trail_->mesh->drawCount, cinematic_.mirrorCount(), cinematic_.shutter(), lowest, highest};
}

std::vector<Label> ReplayScene::labels() const {
  std::vector<Label> out;
  if (!session_) return out;
  const gfx::Mat4 viewProjection = cameras_.camera.projection() * cameras_.camera.view();
  const auto add = [&](Label::Kind kind, int index, Vec3 at, bool isShown) {
    const Vec3 p = gfx::transformPoint(viewProjection, at);
    out.push_back({kind, index, (p.x + 1) * width_ / 2, (1 - p.y) * height_ / 2, distance(at, cameras_.camera.position), isShown && p.z >= -1 && p.z <= 1});
  };
  for (size_t i = 0; i < cars().size(); i++) {
    const CarState& car = *cars()[i];
    const bool hideTag = cameras_.mode() == CameraMode::Detail || (cameras_.mode() == CameraMode::Onboard && int(i) == selected_);
    add(Label::Kind::Car, int(i), gfx::transformPoint(car.rig.group->world, {0, 1.35, 0}), car.isVisible && hasFeature(Feature::Tags) && !hideTag);
  }
  for (size_t i = 0; i < session_->track.corners.size(); i++) {
    const Corner& c = session_->track.corners[i];
    add(Label::Kind::Corner, int(i), {c.x, c.y * elevationScale_ + 4.5, c.z}, hasFeature(Feature::Corners));
  }
  add(Label::Kind::SafetyCar, 0, gfx::transformPoint(safetyCar_.group->world, {0, 1.8, 0}), safetyCar_.group->isVisible);
  return out;
}

SuspensionReadout ReplayScene::suspension() const {
  SuspensionReadout out;
  out.isEnabled = cars_.isSuspensionEnabled();
  out.terrainImprints = scenery_.imprintCount();
  const CarState* car = followed();
  if (!car) return out;
  const SuspensionPose& p = car->pose;
  out.rideHeightMm = p.rideHeightDeltaM * 1000;
  out.pitchDeg = p.chassisPitch * kDegrees;
  out.rollDeg = p.chassisRoll * kDegrees;
  out.steerDeg = p.steerAngle * kDegrees;
  for (size_t i = 0; i < 4; i++) {
    out.compressionMm[i] = p.compression[i] * 1000;
    out.normalLoadKn[i] = p.normalLoad[i] / 1000;
  }
  return out;
}

}  // namespace f1
