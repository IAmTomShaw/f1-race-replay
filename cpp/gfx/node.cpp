#include "node.hpp"

namespace f1::gfx {

Instances Instances::withCapacity(int count, bool hasColors) {
  Instances out;
  out.count = count;
  out.matrices.resize(size_t(count) * 16);
  if (hasColors) out.colors.resize(size_t(count) * 3, 1.f);
  return out;
}

void Instances::setMatrix(int i, const Mat4& matrix) {
  for (size_t k = 0; k < 16; k++) matrices[size_t(i) * 16 + k] = float(matrix.m[k]);
}

void Instances::setColor(int i, Color c) {
  float* out = &colors[size_t(i) * 3];
  out[0] = float(c.r);
  out[1] = float(c.g);
  out[2] = float(c.b);
}

NodePtr Node::addMesh(GeometryPtr geometry, MaterialPtr material) {
  NodePtr node = addGroup();
  node->mesh = std::make_unique<Mesh>();
  node->mesh->geometry = std::move(geometry);
  node->mesh->material = std::move(material);
  return node;
}

NodePtr Node::addInstances(GeometryPtr geometry, MaterialPtr material, Instances instances) {
  NodePtr node = addMesh(std::move(geometry), std::move(material));
  node->mesh->instances = std::make_unique<Instances>(std::move(instances));
  // The copies are spread out, so culling them as one would rarely help
  node->mesh->isCulled = false;
  return node;
}

void Node::updateWorld(const Mat4& parent) {
  world = parent * compose(position, rotation, scale);
  for (const NodePtr& child : children_) child->updateWorld(world);
}

void Node::visit(const std::function<void(Node&)>& visitor) {
  visitor(*this);
  for (const NodePtr& child : children_) child->visit(visitor);
}

NodePtr shadowed(NodePtr node, bool casts, bool receives) {
  node->mesh->castsShadow = casts;
  node->mesh->receivesShadow = receives;
  return node;
}

Ray Camera::rayThrough(double x, double y) const {
  const double half = std::tan(fovY * kPi / 360);
  return {position, normalize(rotate(rotation, {x * half * aspect, y * half, -1}))};
}

}  // namespace f1::gfx
