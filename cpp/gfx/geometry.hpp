#pragma once
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "linalg.hpp"
#include "texture.hpp"

namespace f1::gfx {

/** Fixed attribute slots shared by every shader. */
enum Attribute : GLuint { kPosition = 0, kNormal = 1, kUv = 2, kColor = 3, kInstanceMatrix = 4, kInstanceColor = 8, kExtra = 9 };

/** Vertex data on the CPU, uploaded on first use and again after changes. */
class Geometry {
 public:
  std::vector<float> positions, normals, uvs, colors;
  std::vector<float> extra;  // free-form values for custom shaders
  int extraSize = 0;
  std::vector<uint32_t> indices;

  int vertexCount() const { return int(positions.size() / 3); }
  int elementCount() const { return indices.empty() ? vertexCount() : int(indices.size()); }

  /** Smooth normals when indexed, flat ones when not. */
  Geometry& computeNormals();
  Geometry& transform(const Mat4& matrix);
  Geometry& translate(double x, double y, double z) { return transform(translation({x, y, z})); }

  const Sphere& boundingSphere() const;
  /** Nearest hit in the geometry's own space, as a distance along the ray. */
  std::optional<double> intersect(const Ray& ray) const;

  /** Call after editing vertices in [first, first + count), or with no arguments for all of them. */
  void markChanged() { isChanged_ = true; }
  void markChanged(int first, int count);
  /** Makes the bound vertex array read this geometry, uploading what changed. */
  void bindAttributes();
  void uploadChanges();

 private:
  struct Stream {
    BufferHandle buffer;
    size_t bytes = 0;
  };
  void uploadAll();
  static void upload(Stream& stream, std::span<const float> values, int first, int count, bool isWhole);

  Stream position_, normal_, uv_, color_, extra_;
  BufferHandle index_;
  bool isUploaded_ = false, isChanged_ = false;
  int changedFrom_ = 0, changedTo_ = 0;
  mutable std::optional<Sphere> sphere_;
};

using GeometryPtr = std::shared_ptr<Geometry>;

// Shapes with the same vertices as the three.js classes of the same name.
Geometry box(double width = 1, double height = 1, double depth = 1);
/** In the XY plane, facing +Z. */
Geometry plane(double width, double height, int columns = 1, int rows = 1);
Geometry cylinder(double radiusTop, double radiusBottom, double height, int sides, bool isOpen = false);
inline Geometry cone(double radius, double height, int sides) { return cylinder(0, radius, height, sides); }
Geometry sphere(double radius, int columns, int rows);
Geometry icosahedron(double radius, int detail);
Geometry torus(double radius, double tube, int sides, int segments);
Geometry ring(double inner, double outer, int segments);
/** A pipe along a smooth curve through the points. */
Geometry tube(const std::vector<Vec3>& points, int segments, double radius, int sides);

inline GeometryPtr share(Geometry geometry) {
  return std::make_shared<Geometry>(std::move(geometry));
}

}  // namespace f1::gfx
