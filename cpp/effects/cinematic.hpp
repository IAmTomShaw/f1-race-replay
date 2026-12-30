#pragma once
#include "screen_effects.hpp"

namespace f1::effects {

/** Effects that can be switched on and off one by one. */
struct EffectSwitches {
  bool hasBloom = true, hasReflections = true, hasGlobalIllumination = true, hasClouds = true;
};

/** Draws the scene into a high-range frame, then adds motion blur, haze and the screen effects. */
class Cinematic {
 public:
  explicit Cinematic(gfx::Renderer& renderer);

  /** Things whose own movement should blur, on top of the camera's. */
  void setMovers(std::vector<gfx::NodePtr> movers);
  void setMirrors(std::vector<MirrorSurface> surfaces) { reflections_.setSurfaces(std::move(surfaces)); }
  /** Follows the window's size. */
  void resize();
  /** Call after a jump, so it does not smear. */
  void resetMotion();
  void draw(gfx::Scene& scene, const gfx::Camera& camera, const Atmosphere& atmosphere, double groundHeight, double dt);
  int mirrorCount() const { return reflections_.surfaceCount(); }
  /** How long the last frame's shutter was open: 0 means no motion blur. */
  double shutter() const { return shutter_; }
  int frameHeight() const { return frame_.height(); }

  EffectSwitches switches;

 private:
  struct Mover {
    gfx::NodePtr node;
    Vec3 previous;
    bool wasVisible = false;
  };
  void updateBoxes(const gfx::Camera& camera, double shutter);
  gfx::Uniforms frameUniforms(const gfx::Scene& scene, const gfx::Camera& camera, const Atmosphere& atmosphere, double shutter) const;
  void drawEffects(gfx::Scene& scene, const gfx::Camera& camera, const gfx::Uniforms& frame, const Atmosphere& atmosphere, double dt);

  gfx::Renderer& renderer_;
  gfx::RenderTarget frame_, motion_;
  gfx::RenderTarget graded_{{.format = gfx::PixelFormat::Bytes}};
  Bloom bloom_;
  GlobalIllumination illumination_;
  Reflections reflections_;
  VolumetricClouds clouds_;
  gfx::ScreenPass composite_, present_;
  gfx::Scene boxScene_;
  gfx::NodePtr boxes_;
  gfx::MaterialPtr boxMaterial_;
  std::vector<Mover> movers_;
  gfx::Mat4 previousViewProjection_;
  Vec3 previousCamera_;
  bool hasPrevious_ = false;
  double shutter_ = 0;
};

}  // namespace f1::effects
