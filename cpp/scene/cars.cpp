#include "cars.hpp"

namespace f1 {

using gfx::Color;
using gfx::hex;
using gfx::Material;
using gfx::Node;
using gfx::NodePtr;

namespace {

constexpr Vec3 kDrsPivot{0, 0.93, -2.36};
constexpr double kDrsClosed = 0.38, kDrsOpen = 0.03;
// Lamps are brighter than white, so they glow
constexpr double kLampRadiance = 5, kDrsOpenGlow = 1.8;
constexpr uint32_t kTyreColors[] = {0xff2d20, 0xffd500, 0xf4f4f6, 0x2ecc71, 0x0a84ff};  // soft, medium, hard, intermediate, wet

NodePtr childAt(Node& parent, Vec3 position = {}) {
  const NodePtr node = parent.addGroup();
  node->position = position;
  return node;
}

NodePtr addSelectionRing(Node& parent) {
  gfx::Geometry ring = gfx::ring(1.75, 2.15, 32);
  ring.transform(gfx::compose({}, gfx::axisAngle({1, 0, 0}, -kPi / 2), {1, 1, 1}));
  const NodePtr node = parent.addMesh(gfx::share(std::move(ring)), gfx::share(Material{.shading = gfx::Shading::Unlit, .color = hex(0x00e5ff), .opacity = 0.85, .side = gfx::Side::Double, .isTransparent = true}));
  node->position.y = 0.05;
  node->isVisible = false;
  return node;
}

}  // namespace

// ---- One car ----

CarRig::CarRig(Node& parent, uint32_t teamColor, NodePtr shadow, const std::string& number)
    : group(parent.addGroup()), contactShadow(std::move(shadow)), chassis_(group->addGroup()), drs_(childAt(*chassis_, kDrsPivot)) {
  if (!number.empty() && number.size() <= 2 && number.find_first_not_of("0123456789") == std::string::npos) {
    raceNumber_ = 0;
    for (const char digit : number) raceNumber_ = 10 * raceNumber_ + digit - '0';
  }
  for (const WheelCorner& c : kWheelCorners) {
    Corner corner;
    corner.upright = childAt(*group, {c.x, c.y, c.z});
    corner.steer = corner.upright->addGroup();
    corner.spin = corner.steer->addGroup();
    corner.face = corner.spin->addGroup();
    // The wheel model shows its outer face towards +X
    if (c.side < 0) corner.face->rotation = gfx::axisAngle({0, 1, 0}, kPi);
    for (auto& link : corner.links) link = group->addGroup();
    corners_.push_back(corner);
  }
  ring_ = addSelectionRing(*group);
  if (contactShadow) group->add(contactShadow);
  const Color paint = hex(teamColor);
  colors_ = {Color{}, paint, paint, gfx::offsetHsl(paint, 0.08, 0.1, 0.15), hex(0xcccccc), hex(0x2a0505)};
  setDrsOpen(false);
}

void CarRig::placeArm(Node& arm, Vec3 inner, Vec3 outer) {
  const Vec3 across = outer - inner;
  const double span = length(across) > 0 ? length(across) : 0.01;
  arm.position = (inner + outer) * 0.5;
  arm.scale = {span, 1, 1};
  arm.rotation = gfx::between({1, 0, 0}, across * (1 / span));
}

void CarRig::pose(const SuspensionPose& p) {
  chassis_->position.y = p.chassisHeave;
  chassis_->rotation = gfx::euler(p.chassisPitch, 0, p.chassisRoll);
  for (size_t i = 0; i < corners_.size(); i++) {
    const WheelCorner& c = kWheelCorners[i];
    const Corner& corner = corners_[i];
    const double wheelY = c.y + p.wheelOffsets[i];
    corner.upright->position.y = wheelY;
    if (c.isFront) corner.steer->rotation = gfx::axisAngle({0, 1, 0}, p.steerAngle);
    // Double wishbones and an inclined pushrod. Inner pickups travel with
    // the nose/gearbox and outer ball joints with the unsprung upright.
    const auto pickup = [&](double y, double dz) {
      return chassis_->position + gfx::rotate(chassis_->rotation, {c.side * 0.09, y, c.z + dz});
    };
    const double outerX = c.x - c.side * 0.16;
    const Vec3 top{outerX, wheelY + 0.092, c.z}, bottom{outerX, wheelY - 0.105, c.z};
    for (int j = 0; j < 2; ++j) {
      const double dz = j ? 0.29 : -0.31;
      const double body = c.isFront ? 0.395 - dz * 0.18 : 0.37 + dz * 0.08;
      placeArm(*corner.links[j], pickup(body + 0.047, dz), top);
      placeArm(*corner.links[j + 2], pickup(body - 0.062, dz), bottom);
    }
    placeArm(*corner.links[4], pickup(0.48, c.isFront ? -0.1 : 0.1), bottom);
  }
}

void CarRig::spinWheels(double radians) {
  spin_ = std::fmod(spin_ + radians, 2 * kPi);
  for (const Corner& corner : corners_) corner.spin->rotation = gfx::axisAngle({1, 0, 0}, spin_);
}

void CarRig::setDrsOpen(bool isOpen) {
  drs_->rotation = gfx::axisAngle({1, 0, 0}, isOpen ? kDrsOpen : kDrsClosed);
  colors_[size_t(Tint::Drs)] = isOpen ? hex(0x1eea68) * kDrsOpenGlow : colors_[size_t(Tint::Paint)];
}

void CarRig::setBraking(bool isBraking) { colors_[size_t(Tint::Brake)] = isBraking ? hex(0xff1a1a) * kLampRadiance : hex(0x2a0505); }

void CarRig::setTyre(int compound) { colors_[size_t(Tint::Band)] = hex(compound >= 0 && compound < int(std::size(kTyreColors)) ? kTyreColors[compound] : 0xcccccc); }

std::vector<const Node*> CarRig::anchors(Anchor anchor) const {
  if (anchor == Anchor::Chassis || anchor == Anchor::Number) return {chassis_.get()};
  if (anchor == Anchor::Drs) return {drs_.get()};
  std::vector<const Node*> out;
  for (const Corner& c : corners_) {
    if (anchor == Anchor::Wheel) out.push_back(c.face.get());
    else for (const auto& link : c.links) out.push_back(link.get());
  }
  return out;
}

// ---- Every car ----

void CarFleet::setRigs(std::vector<const CarRig*> rigs) {
  rigs_ = std::move(rigs);
  rebuild();
}

void CarFleet::setParts(std::vector<CarPart> parts) {
  parts_ = std::move(parts);
  rebuild();
}

void CarFleet::rebuild() {
  group_->clear();
  meshes_.clear();
  if (rigs_.empty()) return;
  for (const CarPart& part : parts_) {
    auto copies = gfx::Instances::withCapacity(int(rigs_.size() * rigs_[0]->anchors(part.anchor).size()), part.tint != Tint::None);
    copies.count = 0;
    if (part.anchor == Anchor::Number) copies.extra.resize(rigs_.size() * 3);
    const bool isHidden = part.tint == Tint::Band || part.tint == Tint::Brake || part.anchor == Anchor::Number;
    meshes_.push_back(gfx::shadowed(group_->addInstances(part.geometry, part.material, std::move(copies)), !isHidden));
  }
}

void CarFleet::update() {
  for (const CarRig* rig : rigs_) {
    if (rig->group->isVisible) rig->group->updateWorld();
  }
  for (size_t i = 0; i < parts_.size() && i < meshes_.size(); i++) {
    gfx::Instances& copies = *meshes_[i]->mesh->instances;
    int slot = 0;
    for (const CarRig* rig : rigs_) {
      if (!rig->group->isVisible) continue;
      if (parts_[i].anchor == Anchor::Number) {
        if (rig->raceNumber() < 0) continue;
        copies.extra[size_t(slot) * 3] = float(rig->raceNumber());
      }
      for (const Node* node : rig->anchors(parts_[i].anchor)) {
        copies.setMatrix(slot, node->world);
        if (parts_[i].tint != Tint::None) copies.setColor(slot, rig->color(parts_[i].tint));
        slot++;
      }
    }
    copies.count = slot;
    copies.markChanged();
  }
}

int CarFleet::pick(const gfx::Ray& ray) const {
  int best = -1;
  double nearest = 1e30;
  for (size_t i = 0; i < rigs_.size(); i++) {
    if (!rigs_[i]->group->isVisible) continue;
    for (const CarPart& part : parts_) {
      for (const Node* node : rigs_[i]->anchors(part.anchor)) {
        const gfx::Mat4 toLocal = gfx::inverse(node->world);
        const auto t = part.geometry->intersect({gfx::transformPoint(toLocal, ray.origin), gfx::transformVector(toLocal, ray.direction)});
        if (!t || *t >= nearest) continue;
        nearest = *t;
        best = int(i);
      }
    }
  }
  return best;
}

// ---- Safety car ----

SafetyCar::SafetyCar(Node& parent) : group(parent.addGroup()) {
  group->isVisible = false;
  const NodePtr body = group->addMesh(gfx::share(gfx::box(1.96, 0.56, 4.7)), gfx::share(Material{.color = hex(0xd8dee9), .roughness = 0.22, .metalness = 0.72}));
  gfx::shadowed(body, true, false)->position = {0, 0.42, 0};
  group->addMesh(gfx::share(gfx::box(1.62, 0.46, 2.2)), gfx::share(Material{.color = hex(0x111822), .roughness = 0.15, .metalness = 0.8}))->position = {0, 0.88, -0.2};
  lights_ = gfx::share(Material{.color = hex(0xffa000), .roughness = 0.2});
  group->addMesh(gfx::share(gfx::box(1.25, 0.12, 0.24)), lights_)->position = {0, 1.16, -0.15};
}

void SafetyCar::flash(bool isBright) {
  isBright_ = isBright;
  lights_->emissive = hex(isBright ? 0xffb300 : 0xff5500) * (isBright ? 6.0 : 0.55);
}

}  // namespace f1
