#include "linalg.hpp"

namespace f1::gfx {

Mat4 MirrorPlane::reflection() const {
  const auto flip = [this](Vec3 v) { return v - normal * (2 * dot(normal, v)); };
  return translation(normal * (2 * offset)) *
         fromBasis(flip({1, 0, 0}), flip({0, 1, 0}), flip({0, 0, 1}));
}

Mat4 inverse(const Mat4& a) {
  // Cofactors from 2x2 determinants of the upper and lower halves
  const auto& m = a.m;
  const double s0 = m[0] * m[5] - m[4] * m[1], s1 = m[0] * m[9] - m[8] * m[1], s2 = m[0] * m[13] - m[12] * m[1];
  const double s3 = m[4] * m[9] - m[8] * m[5], s4 = m[4] * m[13] - m[12] * m[5], s5 = m[8] * m[13] - m[12] * m[9];
  const double c5 = m[10] * m[15] - m[14] * m[11], c4 = m[6] * m[15] - m[14] * m[7], c3 = m[6] * m[11] - m[10] * m[7];
  const double c2 = m[2] * m[15] - m[14] * m[3], c1 = m[2] * m[11] - m[10] * m[3], c0 = m[2] * m[7] - m[6] * m[3];
  const double det = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
  const double k = det != 0 ? 1 / det : 0;
  Mat4 r;
  r[0] = (m[5] * c5 - m[9] * c4 + m[13] * c3) * k;
  r[4] = (-m[4] * c5 + m[8] * c4 - m[12] * c3) * k;
  r[8] = (m[7] * s5 - m[11] * s4 + m[15] * s3) * k;
  r[12] = (-m[6] * s5 + m[10] * s4 - m[14] * s3) * k;
  r[1] = (-m[1] * c5 + m[9] * c2 - m[13] * c1) * k;
  r[5] = (m[0] * c5 - m[8] * c2 + m[12] * c1) * k;
  r[9] = (-m[3] * s5 + m[11] * s2 - m[15] * s1) * k;
  r[13] = (m[2] * s5 - m[10] * s2 + m[14] * s1) * k;
  r[2] = (m[1] * c4 - m[5] * c2 + m[13] * c0) * k;
  r[6] = (-m[0] * c4 + m[4] * c2 - m[12] * c0) * k;
  r[10] = (m[3] * s4 - m[7] * s2 + m[15] * s0) * k;
  r[14] = (-m[2] * s4 + m[6] * s2 - m[14] * s0) * k;
  r[3] = (-m[1] * c3 + m[5] * c1 - m[9] * c0) * k;
  r[7] = (m[0] * c3 - m[4] * c1 + m[8] * c0) * k;
  r[11] = (-m[3] * s3 + m[7] * s1 - m[11] * s0) * k;
  r[15] = (m[2] * s3 - m[6] * s1 + m[10] * s0) * k;
  return r;
}

Mat4 compose(Vec3 p, Quat q, Vec3 s) {
  const double xx = q.x * q.x * 2, yy = q.y * q.y * 2, zz = q.z * q.z * 2;
  const double xy = q.x * q.y * 2, xz = q.x * q.z * 2, yz = q.y * q.z * 2;
  const double wx = q.w * q.x * 2, wy = q.w * q.y * 2, wz = q.w * q.z * 2;
  Mat4 r;
  r.m = {(1 - yy - zz) * s.x, (xy + wz) * s.x, (xz - wy) * s.x, 0,
         (xy - wz) * s.y, (1 - xx - zz) * s.y, (yz + wx) * s.y, 0,
         (xz + wy) * s.z, (yz - wx) * s.z, (1 - xx - yy) * s.z, 0,
         p.x, p.y, p.z, 1};
  return r;
}

Mat4 translation(Vec3 offset) { return compose(offset, {}, {1, 1, 1}); }

Mat4 fromBasis(Vec3 x, Vec3 y, Vec3 z) {
  Mat4 r;
  r.m = {x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, 0, 0, 0, 1};
  return r;
}

Mat4 perspective(double fovY, double aspect, double near, double far) {
  const double top = 1 / std::tan(fovY * kPi / 360);
  Mat4 r;
  r.m = {top / aspect, 0, 0, 0, 0, top, 0, 0, 0, 0, -(far + near) / (far - near), -1, 0, 0,
         -2 * far * near / (far - near), 0};
  return r;
}

Mat4 orthographic(double left, double right, double top, double bottom, double near, double far) {
  const double w = 1 / (right - left), h = 1 / (top - bottom), d = 1 / (far - near);
  Mat4 r;
  r.m = {2 * w, 0, 0, 0, 0, 2 * h, 0, 0, 0, 0, -2 * d, 0,
         -(right + left) * w, -(top + bottom) * h, -(far + near) * d, 1};
  return r;
}

std::array<float, 9> normalMatrix(const Mat4& m) {
  const Mat4 i = inverse(m);
  return {float(i[0]), float(i[4]), float(i[8]), float(i[1]), float(i[5]),
          float(i[9]), float(i[2]), float(i[6]), float(i[10])};
}

double maxScale(const Mat4& m) {
  return std::max({length(m.column(0)), length(m.column(1)), length(m.column(2))});
}

Quat axisAngle(Vec3 axis, double radians) {
  const double s = std::sin(radians / 2);
  return {axis.x * s, axis.y * s, axis.z * s, std::cos(radians / 2)};
}

Quat euler(double x, double y, double z) {
  const double c1 = std::cos(x / 2), c2 = std::cos(y / 2), c3 = std::cos(z / 2);
  const double s1 = std::sin(x / 2), s2 = std::sin(y / 2), s3 = std::sin(z / 2);
  return {s1 * c2 * c3 + c1 * s2 * s3, c1 * s2 * c3 - s1 * c2 * s3, c1 * c2 * s3 + s1 * s2 * c3,
          c1 * c2 * c3 - s1 * s2 * s3};
}

Quat fromRotation(const Mat4& a) {
  const double m11 = a[0], m12 = a[4], m13 = a[8], m21 = a[1], m22 = a[5], m23 = a[9], m31 = a[2], m32 = a[6], m33 = a[10];
  const double trace = m11 + m22 + m33;
  if (trace > 0) {
    const double s = 0.5 / std::sqrt(trace + 1);
    return {(m32 - m23) * s, (m13 - m31) * s, (m21 - m12) * s, 0.25 / s};
  }
  if (m11 > m22 && m11 > m33) {
    const double s = 2 * std::sqrt(1 + m11 - m22 - m33);
    return {0.25 * s, (m12 + m21) / s, (m13 + m31) / s, (m32 - m23) / s};
  }
  if (m22 > m33) {
    const double s = 2 * std::sqrt(1 + m22 - m11 - m33);
    return {(m12 + m21) / s, 0.25 * s, (m23 + m32) / s, (m13 - m31) / s};
  }
  const double s = 2 * std::sqrt(1 + m33 - m11 - m22);
  return {(m13 + m31) / s, (m23 + m32) / s, 0.25 * s, (m21 - m12) / s};
}

Quat between(Vec3 from, Vec3 to) {
  const double r = dot(from, to) + 1;
  // Opposite vectors have no unique turn: use any axis at right angles
  Quat q = r < 1e-8 ? (std::abs(from.x) > std::abs(from.z) ? Quat{-from.y, from.x, 0, 0} : Quat{0, -from.z, from.y, 0})
                    : Quat{cross(from, to).x, cross(from, to).y, cross(from, to).z, r};
  const double k = 1 / std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  return {q.x * k, q.y * k, q.z * k, q.w * k};
}

Quat cameraLookAt(Vec3 eye, Vec3 target) {
  Vec3 z = eye - target;
  if (dot(z, z) == 0) z.z = 1;
  z = normalize(z);
  Vec3 x = cross({0, 1, 0}, z);
  if (dot(x, x) == 0) {  // looking straight up or down
    z = normalize(Vec3{z.x, z.y, z.z + 0.0001});
    x = cross({0, 1, 0}, z);
  }
  x = normalize(x);
  return fromRotation(fromBasis(x, cross(z, x), z));
}

Vec3 rotate(Quat q, Vec3 v) {
  const Vec3 u{q.x, q.y, q.z};
  const Vec3 t = cross(u, v) * 2;
  return v + t * q.w + cross(u, t);
}

double intersectTriangle(const Ray& ray, Vec3 a, Vec3 b, Vec3 c) {
  const Vec3 ab = b - a, ac = c - a;
  const Vec3 p = cross(ray.direction, ac);
  const double det = dot(ab, p);
  if (std::abs(det) < 1e-14) return -1;
  const Vec3 fromA = ray.origin - a;
  const double u = dot(fromA, p) / det;
  if (u < 0 || u > 1) return -1;
  const Vec3 q = cross(fromA, ab);
  const double v = dot(ray.direction, q) / det;
  if (v < 0 || u + v > 1) return -1;
  return dot(ac, q) / det;
}

Frustum::Frustum(const Mat4& m) {
  const auto plane = [&](int row, double sign) {
    const Vec3 n{m[3] + sign * m[row], m[7] + sign * m[4 + row], m[11] + sign * m[8 + row]};
    const double k = 1 / length(n);
    return Plane{n * k, (m[15] + sign * m[12 + row]) * k};
  };
  planes_ = {plane(0, 1), plane(0, -1), plane(1, 1), plane(1, -1), plane(2, 1), plane(2, -1)};
}

bool Frustum::intersects(const Sphere& sphere) const {
  return std::all_of(planes_.begin(), planes_.end(), [&](const Plane& p) {
    return dot(p.normal, sphere.centre) + p.offset >= -sphere.radius;
  });
}

}  // namespace f1::gfx
