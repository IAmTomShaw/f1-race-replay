#pragma once
#include <map>
#include <string>

#include "material.hpp"

namespace f1 {

/** The generated ground, road and metal textures, built on first use and then shared. */
class SurfaceLibrary {
 public:
  struct Maps {
    gfx::TexturePtr albedo, normal, orm;
  };
  const Maps& maps(const std::string& name);

  /** Adds colour, normal, roughness and occlusion maps, for UVs that are already in tiles. */
  void applyAll(gfx::Material& material, const std::string& name);
  /** Adds everything but the colour, repeated, for materials with a colour map of their own. */
  void applyDetail(gfx::Material& material, const std::string& name, gfx::Vec2 repeat);

 private:
  std::map<std::string, Maps> maps_;
};

/** Repeats that fit a 0..1 strip along the lap: whole tiles, so the loop closes cleanly. */
gfx::Vec2 stripRepeat(const std::string& surface, double widthM, double lengthM);
/** Top-down UVs in tiles, from xyz positions. */
std::vector<float> groundUv(const std::string& surface, const std::vector<float>& positions);

// Small painted textures
gfx::TexturePtr paintAsphalt();
gfx::TexturePtr paintKerb();
gfx::TexturePtr paintCheckers();
gfx::TexturePtr paintFence();
gfx::TexturePtr paintFacade();
gfx::TexturePtr paintWater();
gfx::TexturePtr paintSign(const std::string& title);
gfx::TexturePtr paintCloud();
gfx::TexturePtr paintContactShadow();

}  // namespace f1
