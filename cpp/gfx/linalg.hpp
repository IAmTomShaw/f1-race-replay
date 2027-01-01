#pragma once
#include <array>

#include "math.hpp"

// Column-major matrices and quaternions with the same conventions as OpenGL: right-handed,
// cameras look down their own -Z.

namespace f1::gfx {

struct Vec2 {
  double x = 0, y = 0;
};

struct Quat {
  double x = 0, y = 0, z = 0, w = 1;
};

struct Mat4 {
  std::array<double, 16> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

  double operator[](int i) const { return m[size_t(i)]; }
  double& operator[](int i) { return m[size_t(i)]; }
  Vec3 column(int i) const { return {m[size_t(i) * 4], m[size_t(i) * 4 + 1], m[size_t(i) * 4 + 2]}; }
  std::array<float, 16> toFloats() const {
    std::array<float, 16> out;
    for (size_t i = 0; i < 16; i++) out[i] = float(m[i]);
    return out;
  }
};

inline Mat4 operator*(const Mat4& a, const Mat4& b) {
  Mat4 out;
  for (int col = 0; col < 4; col++) {
    for (int row = 0; row < 4; row++) {
      double sum = 0;
      for (int k = 0; k < 4; k++) sum += a[k * 4 + row] * b[col * 4 + k];
      out[col * 4 + row] = sum;
    }
  }
  return out;
}

/** Transforms a point and divides by w. */
inline Vec3 transformPoint(const Mat4& m, Vec3 p) {
  const double w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
  return Vec3{m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12], m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13],
              m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]} * (1 / w);
}

inline Vec3 transformVector(const Mat4& m, Vec3 v) {
  return {m[0] * v.x + m[4] * v.y + m[8] * v.z, m[1] * v.x + m[5] * v.y + m[9] * v.z,
          m[2] * v.x + m[6] * v.y + m[10] * v.z};
}

Mat4 inverse(const Mat4& m);
Mat4 compose(Vec3 position, Quat rotation, Vec3 scale);
Mat4 translation(Vec3 offset);

/** A world-space mirror. The normal is unit length and faces the viewer. */
struct MirrorPlane {
  Vec3 normal{0, 1, 0};
  double offset = 0;

  double signedDistance(Vec3 point) const { return dot(normal, point) - offset; }
  Mat4 reflection() const;
};
Mat4 fromBasis(Vec3 x, Vec3 y, Vec3 z);
Mat4 perspective(double fovYDegrees, double aspect, double near, double far);
Mat4 orthographic(double left, double right, double top, double bottom, double near, double far);
/** Inverse transpose of the upper 3x3, for turning normals. */
std::array<float, 9> normalMatrix(const Mat4& m);
/** How much the matrix can stretch a length. */
double maxScale(const Mat4& m);

Quat axisAngle(Vec3 axis, double radians);
/** Rotations about X, then Y, then Z in the parent's frame: the order three.js calls "XYZ". */
Quat euler(double x, double y, double z);
Quat fromRotation(const Mat4& m);
/** The turn that takes one unit vector to another. */
Quat between(Vec3 from, Vec3 to);
/** Orientation of a camera at `eye` looking at `target` with +Y up. */
Quat cameraLookAt(Vec3 eye, Vec3 target);
Vec3 rotate(Quat q, Vec3 v);

struct Sphere {
  Vec3 centre;
  double radius = 0;
};

struct Ray {
  Vec3 origin, direction;
};

/** Distance along the ray to a triangle, or a negative number when it misses. */
double intersectTriangle(const Ray& ray, Vec3 a, Vec3 b, Vec3 c);

class Frustum {
 public:
  explicit Frustum(const Mat4& viewProjection);
  bool intersects(const Sphere& sphere) const;

 private:
  struct Plane {
    Vec3 normal;
    double offset;
  };
  std::array<Plane, 6> planes_;
};

}  // namespace f1::gfx
