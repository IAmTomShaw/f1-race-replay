#pragma once
#include "hdri_sky.hpp"
#include "node.hpp"
#include "sky_lighting.hpp"

namespace f1 {

/** Rain, flat cloud sprites and a plain gradient sky, easing from one weather sample to the next. */
class WeatherFx {
 public:
  explicit WeatherFx(gfx::Scene& scene);

  /** Null means that there is no weather data. */
  void setConditions(const WeatherSample* sample);
  void setEnabled(bool isEnabled) { isEnabled_ = isEnabled; }
  void setGradientSkyVisible(bool isVisible) { sky_->isVisible = isVisible; }
  void setCloudSpritesVisible(bool isVisible) { clouds_->isVisible = isVisible; }
  void layoutForCircuit(double cx, double cz, double span);
  /** Moves everything on by dt and sets the scene's sun, sky light and fog. */
  void update(double dt, const gfx::Camera& camera, Vec3 focus);

  const Atmosphere& current() const { return current_; }
  bool isGradientSkyVisible() const { return sky_->isVisible; }
  bool areCloudSpritesVisible() const { return clouds_->isVisible; }

 private:
  struct Cloud {
    gfx::NodePtr node;
    double threshold, size = 300;
    Vec3 base;
  };
  Atmosphere goal() const;
  void addRain();
  void addClouds();
  void light(double focusDistance);
  void moveRain(double dt, const gfx::Camera& camera, Vec3 focus);
  void moveClouds(double dt, Vec3 cameraPosition);

  gfx::Scene& scene_;
  gfx::NodePtr sky_, rain_, clouds_;
  std::vector<Cloud> sprites_;
  std::optional<std::string> key_;
  Atmosphere target_, current_;
  Vec3 rainOffset_, drift_;
  double centreX_ = 0, centreZ_ = 0, altitude_ = 400, half_ = 900;
  bool isEnabled_ = true;
};

/** The physically based sky, which also lights the scene. */
class HdriSky {
 public:
  explicit HdriSky(gfx::Scene& scene);

  void setEnabled(bool isEnabled);
  /** 0 when another layer draws the clouds. */
  void setPaintedClouds(double amount) { paintedClouds_ = amount; }
  void update(const Atmosphere& atmosphere, double dt, Vec3 cameraPosition);

  Vec3 sunDirection() const { return sunDirection_; }
  gfx::Color sunColor() const { return sunColor_; }
  gfx::Color horizonColor() const { return horizon_; }

 private:
  gfx::Scene& scene_;
  gfx::NodePtr dome_;
  gfx::SkyLighting lighting_;
  gfx::TexturePtr baked_;
  std::string signature_;
  double sinceBake_ = 1, paintedClouds_ = 1;
  gfx::Vec2 cloudOffset_;
  Vec3 sunDirection_{0.45, 0.81, 0.37};
  gfx::Color sunColor_, horizon_;
  bool isEnabled_ = true;
};

}  // namespace f1
