#include <array>

#include "geometry.hpp"

namespace f1::gfx {
namespace {

void vertex(Geometry& g, Vec3 p, Vec3 n, double u, double v) {
  g.positions.insert(g.positions.end(), {float(p.x), float(p.y), float(p.z)});
  g.normals.insert(g.normals.end(), {float(n.x), float(n.y), float(n.z)});
  g.uvs.insert(g.uvs.end(), {float(u), float(v)});
}

/** Two triangles per cell of a grid of vertices `stride` wide. */
void quad(Geometry& g, uint32_t a, uint32_t b, uint32_t c, uint32_t d) { g.indices.insert(g.indices.end(), {a, b, d, b, c, d}); }

void boxSide(Geometry& g, Vec3 right, Vec3 up, Vec3 out, Vec3 half) {
  const auto scaled = [&](Vec3 v) { return Vec3{v.x * half.x, v.y * half.y, v.z * half.z}; };
  const uint32_t first = uint32_t(g.vertexCount());
  for (int row = 0; row < 2; row++) {
    for (int col = 0; col < 2; col++) vertex(g, scaled(right * (col * 2 - 1) + up * (1 - row * 2) + out), out, col, 1 - row);
  }
  quad(g, first, first + 2, first + 3, first + 1);
}

void cylinderCap(Geometry& g, double radius, double y, int sides, bool isTop) {
  const double sign = isTop ? 1 : -1;
  const uint32_t centre = uint32_t(g.vertexCount());
  for (int i = 0; i < sides; i++) vertex(g, {0, y, 0}, {0, sign, 0}, 0.5, 0.5);
  const uint32_t rim = uint32_t(g.vertexCount());
  for (int i = 0; i <= sides; i++) {
    const double theta = i * 2 * kPi / sides;
    vertex(g, {radius * std::sin(theta), y, radius * std::cos(theta)}, {0, sign, 0}, std::cos(theta) * 0.5 + 0.5, std::sin(theta) * 0.5 * sign + 0.5);
  }
  for (uint32_t i = 0; i < uint32_t(sides); i++) {
    if (isTop) g.indices.insert(g.indices.end(), {rim + i, rim + i + 1, centre + i});
    else g.indices.insert(g.indices.end(), {rim + i + 1, rim + i, centre + i});
  }
}

/** Centripetal Catmull-Rom curve through points, sampled by distance along it. */
class Curve {
 public:
  explicit Curve(const std::vector<Vec3>& points) : points_(points) {
    constexpr int kDivisions = 200;
    lengths_.push_back(0);
    Vec3 last = pointAt(0);
    for (int i = 1; i <= kDivisions; i++) {
      const Vec3 next = pointAt(double(i) / kDivisions);
      lengths_.push_back(lengths_.back() + distance(last, next));
      last = next;
    }
  }

  Vec3 atDistance(double u) const { return pointAt(parameter(u)); }

  Vec3 tangent(double u) const {
    constexpr double kDelta = 0.0001;
    const double t = parameter(u);
    return normalize(pointAt(std::min(1.0, t + kDelta)) - pointAt(std::max(0.0, t - kDelta)));
  }

 private:
  double parameter(double u) const {
    const double target = u * lengths_.back();
    const auto above = std::upper_bound(lengths_.begin(), lengths_.end(), target);
    const size_t i = size_t(std::max<ptrdiff_t>(0, above - lengths_.begin() - 1));
    if (i + 1 >= lengths_.size()) return 1;
    return (double(i) + (target - lengths_[i]) / (lengths_[i + 1] - lengths_[i])) / double(lengths_.size() - 1);
  }

  Vec3 pointAt(double t) const {
    const int n = int(points_.size());
    const double p = (n - 1) * t;
    int i = int(std::floor(p));
    double weight = p - i;
    if (weight == 0 && i == n - 1) {
      i = n - 2;
      weight = 1;
    }
    const Vec3 b = points_[size_t(i)], c = points_[size_t(i + 1)];
    const Vec3 a = i > 0 ? points_[size_t(i - 1)] : points_[0] * 2 - points_[1];
    const Vec3 d = i + 2 < n ? points_[size_t(i + 2)] : points_[size_t(n - 1)] * 2 - points_[size_t(n - 2)];
    double ab = std::pow(dot(a - b, a - b), 0.25), bc = std::pow(dot(b - c, b - c), 0.25), cd = std::pow(dot(c - d, c - d), 0.25);
    if (bc < 1e-4) bc = 1;
    if (ab < 1e-4) ab = bc;
    if (cd < 1e-4) cd = bc;
    const auto component = [&](double x0, double x1, double x2, double x3) {
      const double t1 = ((x1 - x0) / ab - (x2 - x0) / (ab + bc) + (x2 - x1) / bc) * bc;
      const double t2 = ((x2 - x1) / bc - (x3 - x1) / (bc + cd) + (x3 - x2) / cd) * bc;
      const double w = weight;
      return x1 + t1 * w + (-3 * x1 + 3 * x2 - 2 * t1 - t2) * w * w + (2 * x1 - 2 * x2 + t1 + t2) * w * w * w;
    };
    return {component(a.x, b.x, c.x, d.x), component(a.y, b.y, c.y, d.y), component(a.z, b.z, c.z, d.z)};
  }

  std::vector<Vec3> points_;
  std::vector<double> lengths_;
};

/** A direction at right angles to the curve's start, leaning on its smallest component. */
Vec3 firstNormal(Vec3 tangent) {
  const double x = std::abs(tangent.x), y = std::abs(tangent.y), z = std::abs(tangent.z);
  Vec3 axis{0, 0, 1};
  if (x <= y && x <= z) axis = {1, 0, 0};
  else if (y <= x && y <= z) axis = {0, 1, 0};
  return cross(tangent, normalize(cross(tangent, axis)));
}

}  // namespace

Geometry box(double w, double h, double d) {
  Geometry g;
  const Vec3 half{w / 2, h / 2, d / 2};
  boxSide(g, {0, 0, -1}, {0, 1, 0}, {1, 0, 0}, half);
  boxSide(g, {0, 0, 1}, {0, 1, 0}, {-1, 0, 0}, half);
  boxSide(g, {1, 0, 0}, {0, 0, -1}, {0, 1, 0}, half);
  boxSide(g, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}, half);
  boxSide(g, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, half);
  boxSide(g, {-1, 0, 0}, {0, 1, 0}, {0, 0, -1}, half);
  return g;
}

Geometry plane(double width, double height, int columns, int rows) {
  Geometry g;
  for (int row = 0; row <= rows; row++) {
    for (int col = 0; col <= columns; col++) {
      const double u = double(col) / columns, v = double(row) / rows;
      vertex(g, {(u - 0.5) * width, (0.5 - v) * height, 0}, {0, 0, 1}, u, 1 - v);
    }
  }
  const uint32_t stride = uint32_t(columns) + 1;
  for (uint32_t row = 0; row < uint32_t(rows); row++) {
    for (uint32_t col = 0; col < uint32_t(columns); col++) {
      const uint32_t a = row * stride + col;
      quad(g, a, a + stride, a + stride + 1, a + 1);
    }
  }
  return g;
}

Geometry cylinder(double top, double bottom, double height, int sides, bool isOpen) {
  Geometry g;
  const double slope = (bottom - top) / height;
  for (int row = 0; row < 2; row++) {
    const double radius = row ? bottom : top;
    for (int i = 0; i <= sides; i++) {
      const double theta = i * 2 * kPi / sides, s = std::sin(theta), c = std::cos(theta);
      vertex(g, {radius * s, (0.5 - row) * height, radius * c}, normalize(Vec3{s, slope, c}), double(i) / sides, 1 - row);
    }
  }
  const uint32_t stride = uint32_t(sides) + 1;
  for (uint32_t i = 0; i < uint32_t(sides); i++) {
    if (top > 0) g.indices.insert(g.indices.end(), {i, i + stride, i + 1});
    if (bottom > 0) g.indices.insert(g.indices.end(), {i + stride, i + stride + 1, i + 1});
  }
  if (isOpen) return g;
  if (top > 0) cylinderCap(g, top, height / 2, sides, true);
  if (bottom > 0) cylinderCap(g, bottom, -height / 2, sides, false);
  return g;
}

Geometry sphere(double radius, int columns, int rows) {
  Geometry g;
  for (int row = 0; row <= rows; row++) {
    const double v = double(row) / rows;
    for (int col = 0; col <= columns; col++) {
      const double u = double(col) / columns, phi = u * 2 * kPi, theta = v * kPi;
      const Vec3 n{-std::cos(phi) * std::sin(theta), std::cos(theta), std::sin(phi) * std::sin(theta)};
      vertex(g, n * radius, n, u, 1 - v);
    }
  }
  const uint32_t stride = uint32_t(columns) + 1;
  for (uint32_t row = 0; row < uint32_t(rows); row++) {
    for (uint32_t col = 0; col < uint32_t(columns); col++) {
      const uint32_t a = row * stride + col + 1, b = row * stride + col, c = b + stride, d = a + stride;
      if (row > 0) g.indices.insert(g.indices.end(), {a, b, d});
      if (row + 1 < uint32_t(rows)) g.indices.insert(g.indices.end(), {b, c, d});
    }
  }
  return g;
}

Geometry icosahedron(double radius, int detail) {
  const double t = (1 + std::sqrt(5)) / 2;
  const std::array<Vec3, 12> corners{{{-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0}, {0, -1, t}, {0, 1, t}, {0, -1, -t}, {0, 1, -t}, {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1}}};
  constexpr std::array<int, 60> kFaces{0, 11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11, 1, 5, 9, 5, 11, 4, 11, 10, 2, 10, 7, 6, 7, 1, 8,
                                       3, 9, 4, 3, 4, 2, 3, 2, 6, 3, 6, 8, 3, 8, 9, 4, 9, 5, 2, 4, 11, 6, 2, 10, 8, 6, 7, 9, 8, 1};
  Geometry g;
  const int cols = detail + 1;
  for (size_t face = 0; face < kFaces.size(); face += 3) {
    const Vec3 a = corners[size_t(kFaces[face])], b = corners[size_t(kFaces[face + 1])], c = corners[size_t(kFaces[face + 2])];
    const auto point = [&](int i, int j) {
      const double up = double(i) / cols;
      const Vec3 left = a + (c - a) * up, right = b + (c - b) * up;
      const Vec3 p = i == cols ? left : left + (right - left) * (double(j) / (cols - i));
      const Vec3 n = normalize(p);
      vertex(g, n * radius, n, 0, 0);
    };
    for (int i = 0; i < cols; i++) {
      for (int j = 0; j < 2 * (cols - i) - 1; j++) {
        const int k = j / 2;
        point(i, k + 1);
        point(i + 1, j % 2 ? k + 1 : k);
        if (j % 2) point(i + 1, k);
        else point(i, k);
      }
    }
  }
  if (detail == 0) g.computeNormals();
  return g;
}

Geometry torus(double radius, double thickness, int sides, int segments) {
  Geometry g;
  for (int j = 0; j <= sides; j++) {
    for (int i = 0; i <= segments; i++) {
      const double u = i * 2 * kPi / segments, v = j * 2 * kPi / sides;
      const Vec3 centre{radius * std::cos(u), radius * std::sin(u), 0};
      const Vec3 p{(radius + thickness * std::cos(v)) * std::cos(u), (radius + thickness * std::cos(v)) * std::sin(u), thickness * std::sin(v)};
      vertex(g, p, normalize(p - centre), double(i) / segments, double(j) / sides);
    }
  }
  const uint32_t stride = uint32_t(segments) + 1;
  for (uint32_t j = 1; j <= uint32_t(sides); j++) {
    for (uint32_t i = 1; i <= uint32_t(segments); i++) quad(g, stride * j + i - 1, stride * (j - 1) + i - 1, stride * (j - 1) + i, stride * j + i);
  }
  return g;
}

Geometry ring(double inner, double outer, int segments) {
  Geometry g;
  for (const double radius : {inner, outer}) {
    for (int i = 0; i <= segments; i++) {
      const double theta = i * 2 * kPi / segments;
      const Vec3 p{radius * std::cos(theta), radius * std::sin(theta), 0};
      vertex(g, p, {0, 0, 1}, (p.x / outer + 1) / 2, (p.y / outer + 1) / 2);
    }
  }
  const uint32_t stride = uint32_t(segments) + 1;
  for (uint32_t i = 0; i < uint32_t(segments); i++) quad(g, i, i + stride, i + stride + 1, i + 1);
  return g;
}

Geometry tube(const std::vector<Vec3>& points, int segments, double radius, int sides) {
  Geometry g;
  const Curve curve(points);
  Vec3 tangent = curve.tangent(0);
  Vec3 normal = firstNormal(tangent);
  for (int i = 0; i <= segments; i++) {
    const double u = double(i) / segments;
    const Vec3 next = curve.tangent(u);
    // Turn the frame with the curve and no further, so the pipe does not twist
    const Vec3 axis = cross(tangent, next);
    if (length(axis) > 1e-12) normal = rotate(axisAngle(normalize(axis), std::acos(clamp(dot(tangent, next), -1, 1))), normal);
    tangent = next;
    const Vec3 binormal = cross(tangent, normal);
    const Vec3 centre = curve.atDistance(u);
    for (int j = 0; j <= sides; j++) {
      const double v = j * 2 * kPi / sides;
      const Vec3 out = normalize(normal * -std::cos(v) + binormal * std::sin(v));
      vertex(g, centre + out * radius, out, u, double(j) / sides);
    }
  }
  const uint32_t stride = uint32_t(sides) + 1;
  for (uint32_t j = 1; j <= uint32_t(segments); j++) {
    for (uint32_t i = 1; i <= uint32_t(sides); i++) quad(g, stride * (j - 1) + i - 1, stride * j + i - 1, stride * j + i, stride * (j - 1) + i);
  }
  return g;
}

}  // namespace f1::gfx
