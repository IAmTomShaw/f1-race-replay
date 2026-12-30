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

/** Spray from wet roads and dust from locked wheels. */
class Particles {
 public:
  explicit Particles(gfx::Node& parent);
  void reset();
  void setVisible(bool isVisible) { node_->isVisible = isVisible; }
  /** @param pixelsPerMetre size in pixels of one metre, one metre from the camera */
  void update(double dt, double pixelsPerMetre, Vec3 cameraPosition, const std::vector<CarMotion>& cars, double wetness, Vec3 wind);
  int count() const { return int(pool_.size()); }

 private:
  struct Particle {
    Vec3 position, velocity;
    double floor, age, life, size;
    bool isSpray;
  };
  struct Emitter {
    Vec3 position;
    double credit = 0;
    bool isReady = false;
  };
  void age(double dt, Vec3 wind);
  void emit(Emitter& emitter, const CarMotion& car, double dt, Vec3 cameraPosition, double wetness);
  void spawn(const CarMotion& car, Vec3 previous, double fraction, bool isSpray);

  gfx::NodePtr node_;
  std::vector<Particle> pool_;
  std::vector<Emitter> emitters_;
  gfx::Random random_{11};
};

/** Glowing streaks from cars whose floor touches the road. */
class Sparks {
 public:
  explicit Sparks(gfx::Node& parent);
  void reset();
  void setVisible(bool isVisible) { node_->isVisible = isVisible; }
  void update(double dt, Vec3 cameraPosition, const std::vector<CarMotion>& cars, double wetness);
  int count() const { return int(sparks_.size()); }

 private:
  Spark spawn(const CarMotion& car);
  void upload();

  gfx::NodePtr node_;
  std::vector<Spark> sparks_;
  std::vector<double> credit_;
  gfx::Random random_{23};
};

}  // namespace f1
