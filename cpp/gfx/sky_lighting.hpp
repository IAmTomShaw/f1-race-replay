#pragma once
#include <vector>

#include "shader.hpp"

namespace f1::gfx {

/** Turns an image of the whole sky into light: a cube map whose levels go from mirror to matt. */
class SkyLighting {
 public:
  SkyLighting();
  /** @param equirect RGBA floats, bottom row first */
  TexturePtr build(const std::vector<float>& equirect, int width, int height);

  static constexpr int kFaceSize = 256;
  static constexpr int kRoughestLevel = 5;  // 8 x 8 faces

 private:
  void drawFaces(const Texture& target, int level, ScreenPass& pass, Uniforms uniforms);

  ScreenPass toCube_, sharp_, rough_;
  TexturePtr source_;
  FramebufferHandle framebuffer_;
};

/** A one-pixel black cube map, for scenes without sky lighting. */
TexturePtr blackCube();

}  // namespace f1::gfx
