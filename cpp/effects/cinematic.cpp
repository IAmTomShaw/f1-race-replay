#include "cinematic.hpp"

#include "effect_shaders.hpp"

namespace f1::effects {

using gfx::Mat4;
using gfx::Uniforms;
using gfx::Vec2;

namespace {

constexpr double kMaxPixels = 2'500'000;
constexpr double kExposureSeconds = 1.0 / 90;
constexpr double kBloomStrength = 0.32;
// A box around one car, relative to its size: half of these each way
constexpr Vec3 kCarBox{2.24, 1.30, 6.20};
constexpr Vec3 kCarBoxCentre{0, 0.72, 0.16};
constexpr double kBlurRangeM = 800, kMaxStepM = 40;

int supportedSamples() {
  GLint most = 0;
  glGetIntegerv(GL_MAX_SAMPLES, &most);
  return std::min(int(most), 2);
}

}  // namespace

Cinematic::Cinematic(gfx::Renderer& renderer)
    : renderer_(renderer),
      frame_({.depth = gfx::DepthKind::Texture, .samples = supportedSamples()}),
      motion_({.format = gfx::PixelFormat::Bytes, .isLinear = false}),
      composite_(kComposite),
      present_(R"(
        varying vec2 vUv;
        uniform sampler2D source;
        void main() { gl_FragColor = texture2D(source, vUv); }
      )") {
  boxMaterial_ = gfx::share(gfx::Material{.shading = gfx::Shading::Custom, .side = gfx::Side::Double, .testsDepth = false, .writesDepth = false, .vertexCode = kCarMotionVertex, .fragmentCode = kCarMotionFragment});
}

void Cinematic::setMovers(std::vector<gfx::NodePtr> movers) {
  movers_.clear();
  for (auto& node : movers) movers_.push_back({node, {}, false});
  auto boxes = gfx::Instances::withCapacity(int(movers_.size()), false);
  boxes.extra.resize(movers_.size() * 3);
  boxScene_.root.clear();
  boxes_ = boxScene_.root.addInstances(gfx::share(gfx::box()), boxMaterial_, std::move(boxes));
  resetMotion();
}

void Cinematic::resetMotion() {
  hasPrevious_ = false;
  for (Mover& mover : movers_) mover.wasVisible = false;
}

void Cinematic::resize() {
  const double w = renderer_.windowWidth(), h = renderer_.windowHeight();
  const double scale = std::min(1.0, std::sqrt(kMaxPixels / (w * h)));
  const int width = std::max(1, int(w * scale)), height = std::max(1, int(h * scale));
  if (width == frame_.width() && height == frame_.height()) return;
  frame_.resize(width, height);
  motion_.resize(width, height);
  bloom_.resize(width, height);
  illumination_.resize(width, height);
  reflections_.resize(width, height);
  clouds_.resize(width, height);
  resetMotion();
}

void Cinematic::updateBoxes(const gfx::Camera& camera, double shutter) {
  gfx::Instances& boxes = *boxes_->mesh->instances;
  int count = 0;
  for (Mover& mover : movers_) {
    const gfx::Node& node = *mover.node;
    const Vec3 travel = node.position - mover.previous;
    const double step = length(travel);
    if (node.isVisible && mover.wasVisible && shutter > 0 && step > 0.001 && step < kMaxStepM && distance(node.position, camera.position) < kBlurRangeM) {
      const Vec3 s = node.scale;
      const Vec3 centre{kCarBoxCentre.x * s.x, kCarBoxCentre.y * s.y, kCarBoxCentre.z * s.z};
      boxes.setMatrix(count, gfx::compose(node.position + gfx::rotate(node.rotation, centre), node.rotation, {kCarBox.x * s.x, kCarBox.y * s.y, kCarBox.z * s.z}));
      float* out = &boxes.extra[size_t(count) * 3];
      out[0] = float(travel.x);
      out[1] = float(travel.y);
      out[2] = float(travel.z);
      count++;
    }
    mover.wasVisible = node.isVisible;
    mover.previous = node.position;
  }
  boxes.count = count;
  boxes.markChanged();
}

Uniforms Cinematic::frameUniforms(const gfx::Scene& scene, const gfx::Camera& camera, const Atmosphere& a, double shutter) const {
  const Mat4 viewProjection = camera.projection() * camera.view();
  const Vec2 size{double(frame_.width()), double(frame_.height())};
  return {
      {"sceneColor", frame_.color()},
      {"sceneDepth", frame_.depth()},
      {"inverseViewProjection", gfx::inverse(viewProjection)},
      {"viewProjection", viewProjection},
      {"previousViewProjection", previousViewProjection_},
      {"viewOrigin", camera.position},
      {"clipPlanes", Vec2{camera.near, camera.far}},
      {"frameSize", size},
      {"resolution", size},
      {"shutter", float(shutter)},
      {"pixelsPerMetre", float(frame_.height() * camera.projection()[5] * 0.5)},
      {"sunColor", scene.sunColor},
      {"sunDirection", normalize(scene.sunPosition - scene.sunTarget)},
      {"atmosphereColor", scene.fogColor},
      {"daylight", float(a.daylight)},
      {"sunStrength", float(a.sunIntensity * 0.45)},
      {"cloudCover", float(a.cloudCover)},
      {"rainAmount", float(a.rainAmount)},
  };
}

void Cinematic::drawEffects(gfx::Scene& scene, const gfx::Camera& camera, const Uniforms& frame, const Atmosphere& atmosphere, double dt) {
  if (switches.hasClouds) clouds_.draw(frame, atmosphere, dt);
  if (switches.hasGlobalIllumination) illumination_.draw(frame);
  if (switches.hasReflections) reflections_.draw(renderer_, scene, camera, frame, dt);
  if (switches.hasBloom) bloom_.draw(frame_, switches.hasClouds ? clouds_.texture() : nullptr);
}

void Cinematic::draw(gfx::Scene& scene, const gfx::Camera& camera, const Atmosphere& a, double groundHeight, double dt) {
  renderer_.render(scene, camera, &frame_);
  const gfx::RenderStats sceneStats = renderer_.stats;
  const Mat4 sunMatrix = renderer_.shadowMatrix();

  const double shutter = hasPrevious_ && dt > 0 && dt < 0.085 ? std::min(1.0, kExposureSeconds / dt) : 0;
  Uniforms u = frameUniforms(scene, camera, a, shutter);
  updateBoxes(camera, shutter);
  shutter_ = shutter;
  boxMaterial_->uniforms = u;
  motion_.bind();
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  if (boxes_ && boxes_->mesh->instances->count > 0) renderer_.renderOver(boxScene_, camera, motion_);
  drawEffects(scene, camera, u, a, dt);

  u["bounceLight"] = illumination_.texture();
  u["reflections"] = reflections_.texture();
  u["bloom"] = bloom_.texture();
  u["clouds"] = clouds_.texture();
  u["bounceAmount"] = switches.hasGlobalIllumination ? 1.f : 0.f;
  u["reflectionAmount"] = switches.hasReflections ? 1.f : 0.f;
  u["bloomAmount"] = switches.hasBloom ? float(kBloomStrength) : 0.f;
  u["cloudAmount"] = switches.hasClouds ? 1.f : 0.f;
  u["carMotion"] = motion_.color();
  u["sunDepth"] = renderer_.shadowDepth();
  u["sunMatrix"] = sunMatrix;
  u["cameraTravel"] = camera.position - previousCamera_;
  u["groundHeight"] = float(groundHeight);
  u["hazeDensity"] = float(0.00075 + 0.0010 * a.wetness + 0.0005 * a.cloudCover);
  u["wetness"] = float(a.wetness);
  u["toneMappingExposure"] = float(renderer_.exposure);
  // On high-DPI displays, march the lighting rays once per scene pixel.
  // Upscale only the finished color. The HUD still draws at display resolution.
  const int width = renderer_.windowWidth(), height = renderer_.windowHeight();
  if (frame_.width() < width || frame_.height() < height) {
    graded_.resize(frame_.width(), frame_.height());
    composite_.draw(&graded_, u);
    present_.draw(nullptr, {{"source", graded_.color()}}, width, height);
  } else {
    composite_.draw(nullptr, u, width, height);
  }

  renderer_.stats = sceneStats;
  previousViewProjection_ = camera.projection() * camera.view();
  previousCamera_ = camera.position;
  hasPrevious_ = true;
}

}  // namespace f1::effects
