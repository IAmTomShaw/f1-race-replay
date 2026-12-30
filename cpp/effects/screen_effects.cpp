#include "screen_effects.hpp"

#include "effect_shaders.hpp"
#include "surfaces.hpp"

namespace f1::effects {

using gfx::Blending;
using gfx::RenderTarget;
using gfx::Uniforms;
using gfx::Vec2;

namespace {

Vec2 texelOf(const RenderTarget& target) { return {1.0 / target.width(), 1.0 / target.height()}; }

Uniforms with(Uniforms base, const Uniforms& more) {
  for (const auto& [name, value] : more) base[name] = value;
  return base;
}

int part(int size, int divisor) { return std::max(1, size / divisor); }

}  // namespace

// ---- Bloom ----

Bloom::Bloom() : prefilter_(kBloomPrefilter), down_(kBloomDownsample), up_(kBloomUpsample, Blending::Additive) {
  for (int i = 0; i < kLevels; i++) levels_.emplace_back(gfx::TargetOptions{});
}

void Bloom::resize(int width, int height) {
  for (int i = 0; i < kLevels; i++) levels_[size_t(i)].resize(std::max(1, width >> (i + 1)), std::max(1, height >> (i + 1)));
}

void Bloom::run(gfx::ScreenPass& pass, const RenderTarget& source, const RenderTarget& target, Uniforms uniforms) {
  uniforms["source"] = source.color();
  uniforms["texel"] = texelOf(source);
  pass.draw(&target, uniforms);
}

void Bloom::draw(const RenderTarget& frame, const gfx::TexturePtr& clouds) {
  run(prefilter_, frame, levels_[0], {{"clouds", clouds ? clouds : frame.color()}, {"cloudAmount", clouds ? 1.f : 0.f}});
  for (size_t i = 1; i < kLevels; i++) run(down_, levels_[i - 1], levels_[i]);
  // Each level is added on top of the next larger one
  for (size_t i = kLevels - 1; i > 0; i--) run(up_, levels_[i], levels_[i - 1]);
}

// ---- Global illumination ----

GlobalIllumination::GlobalIllumination() : a_(gfx::TargetOptions{}), b_(gfx::TargetOptions{}), gather_(kGather), blur_(kGatherBlur) {}

void GlobalIllumination::resize(int width, int height) {
  a_.resize(part(width, 2), part(height, 2));
  b_.resize(part(width, 2), part(height, 2));
}

void GlobalIllumination::draw(const Uniforms& frame) {
  gather_.draw(&a_, frame);
  blur_.draw(&b_, with(frame, {{"source", a_.color()}, {"direction", Vec2{1.0 / a_.width(), 0}}}));
  blur_.draw(&a_, with(frame, {{"source", b_.color()}, {"direction", Vec2{0, 1.0 / a_.height()}}}));
}

// ---- Reflections ----

Reflections::Reflections()
    : mask_({.format = gfx::PixelFormat::Bytes, .isLinear = false}),
      target_(gfx::TargetOptions{}),
      maskProgram_("", kMirrorMaskVertex, kMirrorMaskFragment),
      trace_(kMirrorTrace) {}

void Reflections::resize(int width, int height) {
  mask_.resize(part(width, 2), part(height, 2));
  target_.resize(part(width, 2), part(height, 2));
}

void Reflections::draw(const gfx::Camera& camera, const Uniforms& frame) {
  mask_.bind();
  glClearColor(0, 0, 0, 0);
  glClear(GL_COLOR_BUFFER_BIT);
  glDisable(GL_BLEND);
  glDisable(GL_CULL_FACE);
  glDisable(GL_DEPTH_TEST);
  maskProgram_.use();
  maskProgram_.setAll(frame, 0);
  maskProgram_.set("projectionMatrix", camera.projection());
  maskProgram_.set("maskSize", Vec2{double(mask_.width()), double(mask_.height())});
  const gfx::Mat4 view = camera.view();
  for (const MirrorSurface& surface : surfaces_) {
    maskProgram_.set("modelMatrix", surface.node->world);
    maskProgram_.set("modelViewMatrix", view * surface.node->world);
    maskProgram_.set("shine", surface.shine());
    if (!surface.node->mesh->vertexArray) continue;  // not drawn yet
    glBindVertexArray(surface.node->mesh->vertexArray.id());
    glDrawElements(GL_TRIANGLES, surface.node->mesh->geometry->elementCount(), GL_UNSIGNED_INT, nullptr);
  }
  trace_.draw(&target_, with(frame, {{"mask", mask_.color()}}));
}

// ---- Clouds ----

VolumetricClouds::VolumetricClouds() : target_(gfx::TargetOptions{}), pass_(kClouds) {
  constexpr int kVolumeSize = 64;
  volume_ = gfx::volumeTexture(buildCloudVolume(kVolumeSize), kVolumeSize);
}

void VolumetricClouds::resize(int width, int height) { target_.resize(part(width, 3), part(height, 3)); }

void VolumetricClouds::draw(const Uniforms& frame, const Atmosphere& atmosphere, double dt) {
  constexpr double kDriftScale = 5;
  const double step = std::min(dt, 0.1);
  drift_.x -= (atmosphere.windX * kDriftScale + 2) * step;
  drift_.y -= atmosphere.windZ * kDriftScale * step;
  pass_.draw(&target_, with(frame, {{"volume", volume_}, {"drift", drift_}, {"texel", texelOf(target_)}, {"cloudShade", float(atmosphere.cloudShade)}}));
}

}  // namespace f1::effects
