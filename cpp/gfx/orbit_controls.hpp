#pragma once
#include <vector>

#include "node.hpp"

namespace f1::gfx {

enum class PointerButton { Left, Middle, Right };

struct PointerEvent {
  int id = 0;
  double x = 0, y = 0;  // CSS pixels from the top left of the view
  PointerButton button = PointerButton::Left;
  bool isTouch = false;
  bool shift = false, alt = false, control = false;
};

/** Drag to turn, right-drag to pan, wheel or pinch to zoom, all easing to a stop. */
class OrbitControls {
 public:
  explicit OrbitControls(Camera& camera) : camera_(camera) {}

  void pointerDown(const PointerEvent& event);
  void pointerMove(const PointerEvent& event);
  void pointerUp(const PointerEvent& event);
  void wheel(double deltaY);
  /** Call once per frame. */
  void update();

  Vec3 target;
  bool isEnabled = true;
  double damping = 0.07, minDistance = 8, maxDistance = 4200, maxPolar = kPi * 0.492;
  double viewHeight = 800;  // CSS pixels

 private:
  enum class Drag { None, Turn, Pan, Zoom, Pinch };
  struct Pointer {
    int id;
    double x, y;
  };
  void turn(double dx, double dy);
  void pan(double dx, double dy);
  void zoomBy(double delta);
  void pinch();
  void startPinch();

  Camera& camera_;
  Drag drag_ = Drag::None;
  std::vector<Pointer> pointers_;
  double turnTheta_ = 0, turnPhi_ = 0, zoom_ = 1;
  Vec3 panOffset_;
  double lastX_ = 0, lastY_ = 0, pinchDistance_ = 0;
};

}  // namespace f1::gfx
