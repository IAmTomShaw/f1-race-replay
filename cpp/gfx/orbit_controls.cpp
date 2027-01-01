#include "orbit_controls.hpp"

namespace f1::gfx {

void OrbitControls::turn(double dx, double dy) {
  turnTheta_ -= 2 * kPi * dx / viewHeight;
  turnPhi_ -= 2 * kPi * dy / viewHeight;
}

void OrbitControls::pan(double dx, double dy) {
  const double reach = distance(camera_.position, target) * std::tan(camera_.fovY * kPi / 360);
  panOffset_ = panOffset_ + camera_.right() * (-2 * dx * reach / viewHeight) + camera_.up() * (2 * dy * reach / viewHeight);
}

void OrbitControls::zoomBy(double delta) {
  const double step = std::pow(0.95, std::abs(delta * 0.01));
  if (delta < 0) zoom_ *= step;
  if (delta > 0) zoom_ /= step;
}

void OrbitControls::startPinch() {
  const Pointer &a = pointers_[0], &b = pointers_[1];
  drag_ = Drag::Pinch;
  pinchDistance_ = std::hypot(a.x - b.x, a.y - b.y);
  lastX_ = (a.x + b.x) / 2;
  lastY_ = (a.y + b.y) / 2;
}

void OrbitControls::pinch() {
  if (pointers_.size() < 2) return;
  const double before = pinchDistance_, x = lastX_, y = lastY_;
  startPinch();
  if (pinchDistance_ > 0) zoom_ *= before / pinchDistance_;
  pan(lastX_ - x, lastY_ - y);
}

void OrbitControls::pointerDown(const PointerEvent& e) {
  if (!isEnabled) return;
  std::erase_if(pointers_, [&](const Pointer& p) { return p.id == e.id; });
  pointers_.push_back({e.id, e.x, e.y});
  lastX_ = e.x;
  lastY_ = e.y;
  if (e.isTouch) {
    if (pointers_.size() == 1) drag_ = Drag::Turn;
    else if (pointers_.size() == 2) startPinch();
    else drag_ = Drag::None;
    return;
  }
  const bool isSwapped = e.shift || e.control;
  if (e.button == PointerButton::Middle) drag_ = Drag::Zoom;
  else drag_ = (e.button == PointerButton::Left) != isSwapped ? Drag::Turn : Drag::Pan;
}

void OrbitControls::pointerMove(const PointerEvent& e) {
  if (!isEnabled) return;
  for (Pointer& p : pointers_) {
    if (p.id == e.id) p = {e.id, e.x, e.y};
  }
  if (drag_ == Drag::Pinch) return pinch();
  const double dx = e.x - lastX_, dy = e.y - lastY_;
  if (drag_ == Drag::Turn) turn(dx, dy);
  if (drag_ == Drag::Pan) pan(dx, dy);
  if (drag_ == Drag::Zoom) zoomBy(dy);
  lastX_ = e.x;
  lastY_ = e.y;
}

void OrbitControls::pointerUp(const PointerEvent& e) {
  std::erase_if(pointers_, [&](const Pointer& p) { return p.id == e.id; });
  drag_ = Drag::None;
  if (pointers_.size() != 1 || !e.isTouch) return;
  // One finger lifted from a pinch: carry on turning with the other
  drag_ = Drag::Turn;
  lastX_ = pointers_[0].x;
  lastY_ = pointers_[0].y;
}

void OrbitControls::wheel(double deltaY) {
  if (isEnabled && drag_ == Drag::None) zoomBy(deltaY);
}

void OrbitControls::update() {
  constexpr double kPole = 0.000001;
  const Vec3 offset = camera_.position - target;
  const double radius = length(offset);
  const double theta = radius > 0 ? std::atan2(offset.x, offset.z) + turnTheta_ * damping : 0;
  double phi = radius > 0 ? std::acos(clamp(offset.y / radius, -1, 1)) : 0;
  phi = clamp(std::min(phi + turnPhi_ * damping, maxPolar), kPole, kPi - kPole);
  target = target + panOffset_ * damping;
  const double reach = clamp(radius * zoom_, minDistance, maxDistance);
  camera_.position = target + Vec3{std::sin(phi) * std::sin(theta), std::cos(phi), std::sin(phi) * std::cos(theta)} * reach;
  camera_.lookAt(target);
  turnTheta_ *= 1 - damping;
  turnPhi_ *= 1 - damping;
  panOffset_ = panOffset_ * (1 - damping);
  zoom_ = 1;
}

}  // namespace f1::gfx
