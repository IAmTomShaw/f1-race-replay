#pragma once
#include <functional>
#include <optional>

#include "renderer.hpp"
#include "weather.hpp"

namespace f1::effects {

/** Glow around anything brighter than white: the sun, lamps, sparks and glints. */
class Bloom {
 public:
  Bloom();
  void resize(int width, int height);
  /** @param clouds dims the sun's glow behind clouds; null for none */
  void draw(const gfx::RenderTarget& frame, const gfx::TexturePtr& clouds);
  const gfx::TexturePtr& texture() const { return levels_[0].color(); }

 private:
  static constexpr int kLevels = 5;
  static void run(gfx::ScreenPass& pass, const gfx::RenderTarget& source, const gfx::RenderTarget& target, gfx::Uniforms uniforms = {});
  std::vector<gfx::RenderTarget> levels_;
  gfx::ScreenPass prefilter_, down_, up_;
};

/** One bounce of light between nearby surfaces: colour in rgb, openness to the sky in alpha. */
class GlobalIllumination {
 public:
  GlobalIllumination();
  void resize(int width, int height);
  void draw(const gfx::Uniforms& frame);
  const gfx::TexturePtr& texture() const { return a_.color(); }

 private:
  gfx::RenderTarget a_, b_;
  gfx::ScreenPass gather_, blur_;
};

/** A mesh that mirrors the scene, with a function giving how shiny it is right now. */
struct MirrorSurface {
  gfx::NodePtr node;
  std::function<double()> shine;
  std::function<gfx::MirrorPlane()> plane;
};

/** A mirrored view for the shiniest plane, with screen-space tracing elsewhere. */
class Reflections {
 public:
  Reflections();
  void resize(int width, int height);
  void setSurfaces(std::vector<MirrorSurface> surfaces) { surfaces_ = std::move(surfaces); }
  int surfaceCount() const { return int(surfaces_.size()); }
  void draw(gfx::Renderer& renderer, gfx::Scene& scene, const gfx::Camera& camera,
            const gfx::Uniforms& frame, double dt);
  const gfx::TexturePtr& texture() const { return target_.color(); }

 private:
  gfx::RenderTarget mask_, target_, planar_;
  double rainTime_ = 0;
  gfx::Program maskProgram_;
  gfx::ScreenPass trace_;
  std::vector<MirrorSurface> surfaces_;
};

/** Ray-marched cloud layer: scattered light in rgb, how much sky shows through in alpha. */
class VolumetricClouds {
 public:
  VolumetricClouds();
  void resize(int width, int height);
  void draw(const gfx::Uniforms& frame, const Atmosphere& atmosphere, double dt);
  const gfx::TexturePtr& texture() const { return target_.color(); }

 private:
  gfx::RenderTarget target_;
  gfx::ScreenPass pass_;
  gfx::TexturePtr volume_;
  gfx::Vec2 drift_;
};

}  // namespace f1::effects
