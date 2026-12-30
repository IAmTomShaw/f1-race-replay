#pragma once
#include "node.hpp"
#include "random.hpp"
#include "sparks.hpp"

namespace f1 {

/** What the particle systems need to know about one car. */
struct CarMotion {
  bool isVisible = false;
  Vec3 position, forward{0, 0, 1};
  double scale = 1, speedKph = 0, brakePct = 0;
  double bottoming = 0, chassisHeave = 0;
};

/** Fixed ring of spawn records. Only new vertices are uploaded. The shader
 * evaluates each trajectory from its birth time, including on a paused frame. */
class ParticleStream {
 public:
  ParticleStream(gfx::Node& parent, int capacity, gfx::Primitive primitive, gfx::Material material);
  void advance(double dt);
  void spawn(Vec3 origin, Vec3 velocity, double life, double parameter);
  void reset();
  int count() const;
  void setVisible(bool visible) { node_->isVisible = visible; }
  gfx::Uniforms& uniforms() { return node_->mesh->material->uniforms; }

 private:
  gfx::NodePtr node_;
  std::vector<double> expires_;
  int verticesPerParticle_, next_ = 0;
  double time_ = 0, lastExpiry_ = 0;
};

/** Spray from wet roads and dust from locked wheels. */
class Particles {
 public:
  explicit Particles(gfx::Node& parent);
  void reset();
  void setVisible(bool isVisible) { stream_.setVisible(isVisible); }
  /** @param pixelsPerMetre size in pixels of one metre, one metre from the camera */
  void update(double dt, double pixelsPerMetre, Vec3 cameraPosition, const std::vector<CarMotion>& cars, double wetness, Vec3 wind);
  int count() const { return stream_.count(); }

 private:
  struct Emitter {
    Vec3 position;
    double credit = 0;
    bool isReady = false;
  };
  void emit(Emitter& emitter, const CarMotion& car, double dt, Vec3 cameraPosition, double wetness);
  void spawn(const CarMotion& car, Vec3 previous, double fraction, bool isSpray);

  ParticleStream stream_;
  std::vector<Emitter> emitters_;
  gfx::Random random_{11};
};

/** Glowing streaks from cars whose floor touches the road. */
class Sparks {
 public:
  explicit Sparks(gfx::Node& parent);
  void reset();
  void setVisible(bool isVisible) { stream_.setVisible(isVisible); }
  void update(double dt, Vec3 cameraPosition, const std::vector<CarMotion>& cars, double wetness);
  int count() const { return stream_.count(); }

 private:
  void spawn(const CarMotion& car);

  ParticleStream stream_;
  std::vector<double> credit_;
  gfx::Random random_{23};
};

}  // namespace f1
