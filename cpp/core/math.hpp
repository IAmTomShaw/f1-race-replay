#pragma once
#include <algorithm>
#include <cmath>
#include <numbers>

namespace f1 {

inline constexpr double kPi = std::numbers::pi;

struct Vec3 {
  double x = 0, y = 0, z = 0;
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline double length(Vec3 a) { return std::sqrt(dot(a, a)); }
inline double distance(Vec3 a, Vec3 b) { return length(a - b); }
/** A zero vector stays zero. */
inline Vec3 normalize(Vec3 a) {
  const double l = length(a);
  return l > 0 ? a * (1 / l) : a;
}

// Same argument order and edge behaviour as the JavaScript helpers these were ported from.
inline double clamp(double v, double lo, double hi) { return std::min(hi, std::max(lo, v)); }
inline double clamp01(double v) { return clamp(v, 0, 1); }
inline double lerp(double a, double b, double t) { return a + (b - a) * t; }
inline double smoothstep(double edge0, double edge1, double x) {
  const double t = clamp01((x - edge0) / (edge1 - edge0));
  return t * t * (3 - 2 * t);
}
/** JavaScript's Math.round: halves go up. */
inline double roundHalfUp(double v) { return std::floor(v + 0.5); }
inline int wrap(int value, int period) { return ((value % period) + period) % period; }

}  // namespace f1
