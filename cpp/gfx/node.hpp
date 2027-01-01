#pragma once
#include <functional>

#include "material.hpp"

namespace f1::gfx {

/** Per-copy matrices and colours for drawing one geometry many times in one call. */
struct Instances {
  std::vector<float> matrices;  // 16 each
  std::vector<float> colors;    // 3 each, linear; may be empty
  std::vector<float> extra;     // 3 each, for custom shaders; may be empty
  int count = 0;

  static Instances withCapacity(int count, bool hasColors);
  void setMatrix(int i, const Mat4& matrix);
  void setColor(int i, Color color);
  void markChanged() { isChanged = true; }

  bool isChanged = true;
  BufferHandle matrixBuffer, colorBuffer, extraBuffer;
};

enum class Primitive { Triangles, Lines, LineStrip, Points };

struct Mesh {
  GeometryPtr geometry;
  MaterialPtr material;
  std::unique_ptr<Instances> instances;
  Primitive primitive = Primitive::Triangles;
  int drawCount = -1;  // vertices or indices to draw; -1 for all
  bool castsShadow = false, receivesShadow = false;
  bool isCulled = true;
  int order = 0;  // lower draws first

  VertexArrayHandle vertexArray;
};

class Node;
using NodePtr = std::shared_ptr<Node>;

class Node {
 public:
  Vec3 position;
  Quat rotation;
  Vec3 scale{1, 1, 1};
  bool isVisible = true;
  std::unique_ptr<Mesh> mesh;
  Mat4 world;

  NodePtr add(NodePtr child) {
    children_.push_back(child);
    return child;
  }
  NodePtr addGroup() { return add(std::make_shared<Node>()); }
  NodePtr addMesh(GeometryPtr geometry, MaterialPtr material);
  NodePtr addInstances(GeometryPtr geometry, MaterialPtr material, Instances instances);
  void clear() { children_.clear(); }
  void remove(const NodePtr& child) { std::erase(children_, child); }

  const std::vector<NodePtr>& children() const { return children_; }
  void updateWorld(const Mat4& parent = {});
  void visit(const std::function<void(Node&)>& visitor);

 private:
  std::vector<NodePtr> children_;
};

/** Sets castsShadow and receivesShadow; returns the node for chaining. */
NodePtr shadowed(NodePtr node, bool casts = true, bool receives = true);

struct Camera {
  Vec3 position;
  Quat rotation;
  double fovY = 52, aspect = 1, near = 0.5, far = 12000;

  void lookAt(Vec3 target) { rotation = cameraLookAt(position, target); }
  Mat4 world() const { return compose(position, rotation, {1, 1, 1}); }
  Mat4 view() const { return inverse(world()); }
  Mat4 projection() const { return perspective(fovY, aspect, near, far); }
  Vec3 right() const { return rotate(rotation, {1, 0, 0}); }
  Vec3 up() const { return rotate(rotation, {0, 1, 0}); }
  Vec3 forward() const { return rotate(rotation, {0, 0, -1}); }
  /** Ray through a point given in -1..1 across and up the view. */
  Ray rayThrough(double x, double y) const;
};

struct SunShadow {
  double halfExtent = 1100, near = 50, far = 2800;
  double radius = 4, intensity = 0.88, bias = -0.0003, normalBias = 0.06;
};

struct Scene {
  Node root;
  Color background{0, 0, 0};
  Color fogColor;
  double fogDensity = 0;

  Color hemisphereSky, hemisphereGround;
  double hemisphereIntensity = 1;

  Vec3 sunPosition{0, 1, 0}, sunTarget;
  Color sunColor;
  double sunIntensity = 1;
  SunShadow sunShadow;

  Vec3 fillDirection{0, 1, 0};
  Color fillColor;
  double fillIntensity = 0;

  struct Lamp {
    Vec3 position;
    Color color;
    double intensity = 0, range = 0, decay = 2;
  } lamp;

  TexturePtr skyLight;  // from SkyLighting; null for none
  double skyLightIntensity = 1;
};

}  // namespace f1::gfx
