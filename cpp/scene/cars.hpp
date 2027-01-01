#pragma once
#include "node.hpp"
#include "suspension.hpp"
#include "surface_library.hpp"

namespace f1 {

/** Which part of a car's skeleton a piece of bodywork follows. */
enum class Anchor { Chassis, Drs, Wheel, Arm, Number };
/** Colours that differ from car to car. */
enum class Tint { None, Paint, Drs, Helmet, Band, Brake };

struct CarPart {
  Anchor anchor;
  Tint tint = Tint::None;
  gfx::GeometryPtr geometry;
  gfx::MaterialPtr material;
};

/** Plain shapes to show when there is no car model. */
std::vector<CarPart> placeholderCarParts(SurfaceLibrary& surfaces);
/** Reads the Blender-built car (binary glTF). Throws std::runtime_error when it is not usable. */
std::vector<CarPart> loadCarParts(std::span<const uint8_t> glb, SurfaceLibrary& surfaces);

/** The moving skeleton of one car, without bodywork. Nose along +Z, roof along +Y. */
class CarRig {
 public:
  CarRig(gfx::Node& parent, uint32_t teamColor, gfx::NodePtr contactShadow, const std::string& number);

  void pose(const SuspensionPose& pose);
  void spinWheels(double radians);
  void setDrsOpen(bool isOpen);
  void setBraking(bool isBraking);
  void setTyre(int compound);
  void setSelected(bool isSelected) { ring_->isVisible = isSelected; }
  void setScale(double scale) { group->scale = {scale, scale, scale}; }

  std::vector<const gfx::Node*> anchors(Anchor anchor) const;
  gfx::Color color(Tint tint) const { return colors_[size_t(tint)]; }
  double wheelSpin() const { return spin_; }
  int raceNumber() const { return raceNumber_; }

  gfx::NodePtr group, contactShadow;

 private:
  struct Corner {
    gfx::NodePtr upright, steer, spin, face;
    std::array<gfx::NodePtr, 5> links;
  };
  static void placeArm(gfx::Node& arm, Vec3 inner, Vec3 outer);

  gfx::NodePtr chassis_, drs_, ring_;
  std::vector<Corner> corners_;
  std::array<gfx::Color, 6> colors_;
  double spin_ = 0;
  int raceNumber_ = -1;
};

/** Draws the bodywork of every car with one call per part. */
class CarFleet {
 public:
  explicit CarFleet(gfx::Node& parent) : group_(parent.addGroup()) {}

  void setRigs(std::vector<const CarRig*> rigs);
  void setParts(std::vector<CarPart> parts);
  /** Copies the skeletons' poses and colours. Call once per frame, after moving them. */
  void update();
  /** Index of the car under the ray, or -1. */
  int pick(const gfx::Ray& ray) const;

 private:
  void rebuild();

  gfx::NodePtr group_;
  std::vector<const CarRig*> rigs_;
  std::vector<CarPart> parts_;
  std::vector<gfx::NodePtr> meshes_;
};

/** The silver safety car with its amber lights. */
class SafetyCar {
 public:
  explicit SafetyCar(gfx::Node& parent);
  void flash(bool isBright);
  bool isBright() const { return isBright_; }

  gfx::NodePtr group;
  Vec3 forward{0, 0, 1};
  double speedKph = 0;
  static constexpr double kLampRange = 35, kLampDecay = 1.5, kLampHeight = 1.6;

 private:
  gfx::MaterialPtr lights_;
  bool isBright_ = false;
};

}  // namespace f1
