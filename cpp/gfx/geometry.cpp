#include "geometry.hpp"

namespace f1::gfx {
namespace {

Vec3 at(const std::vector<float>& values, size_t i) { return {values[i * 3], values[i * 3 + 1], values[i * 3 + 2]}; }
void put(std::vector<float>& values, size_t i, Vec3 v) {
  values[i * 3] = float(v.x);
  values[i * 3 + 1] = float(v.y);
  values[i * 3 + 2] = float(v.z);
}

GLuint newBuffer() {
  GLuint id;
  glGenBuffers(1, &id);
  return id;
}

}  // namespace

Geometry& Geometry::computeNormals() {
  std::vector<Vec3> sums(size_t(vertexCount()), Vec3{});
  const size_t corners = size_t(elementCount());
  for (size_t i = 0; i + 2 < corners; i += 3) {
    const size_t a = indices.empty() ? i : indices[i], b = indices.empty() ? i + 1 : indices[i + 1], c = indices.empty() ? i + 2 : indices[i + 2];
    const Vec3 pa = at(positions, a), pb = at(positions, b), pc = at(positions, c);
    const Vec3 n = cross(pc - pb, pa - pb);
    for (const size_t v : {a, b, c}) sums[v] = sums[v] + n;
  }
  normals.resize(positions.size());
  for (size_t i = 0; i < sums.size(); i++) put(normals, i, normalize(sums[i]));
  return *this;
}

Geometry& Geometry::transform(const Mat4& matrix) {
  const auto n = normalMatrix(matrix);
  for (size_t i = 0; i < size_t(vertexCount()); i++) {
    put(positions, i, transformPoint(matrix, at(positions, i)));
    if (normals.empty()) continue;
    const Vec3 v = at(normals, i);
    put(normals, i, normalize(Vec3{n[0] * v.x + n[3] * v.y + n[6] * v.z, n[1] * v.x + n[4] * v.y + n[7] * v.z, n[2] * v.x + n[5] * v.y + n[8] * v.z}));
  }
  sphere_.reset();
  return *this;
}

const Sphere& Geometry::boundingSphere() const {
  if (sphere_) return *sphere_;
  Vec3 lo{1e30, 1e30, 1e30}, hi{-1e30, -1e30, -1e30};
  for (size_t i = 0; i < size_t(vertexCount()); i++) {
    const Vec3 p = at(positions, i);
    lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
    hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
  }
  Sphere sphere{vertexCount() ? (lo + hi) * 0.5 : Vec3{}, 0};
  for (size_t i = 0; i < size_t(vertexCount()); i++) sphere.radius = std::max(sphere.radius, distance(sphere.centre, at(positions, i)));
  sphere_ = sphere;
  return *sphere_;
}

std::optional<double> Geometry::intersect(const Ray& ray) const {
  const Sphere& bounds = boundingSphere();
  const Vec3 toCentre = bounds.centre - ray.origin;
  const double along = dot(toCentre, ray.direction) / dot(ray.direction, ray.direction);
  if (distance(ray.origin + ray.direction * std::max(0.0, along), bounds.centre) > bounds.radius) return std::nullopt;
  std::optional<double> nearest;
  for (size_t i = 0; i + 2 < size_t(elementCount()); i += 3) {
    const size_t a = indices.empty() ? i : indices[i], b = indices.empty() ? i + 1 : indices[i + 1], c = indices.empty() ? i + 2 : indices[i + 2];
    const double t = intersectTriangle(ray, at(positions, a), at(positions, b), at(positions, c));
    if (t >= 0 && (!nearest || t < *nearest)) nearest = t;
  }
  return nearest;
}

void Geometry::markChanged(int first, int count) {
  if (count <= 0) return;
  changedFrom_ = changedTo_ > changedFrom_ ? std::min(changedFrom_, first) : first;
  changedTo_ = std::max(changedTo_, first + count);
}

void Geometry::upload(Stream& stream, std::span<const float> values, int first, int count, bool isWhole) {
  if (values.empty()) return;
  if (!stream.buffer) stream.buffer = BufferHandle(newBuffer());
  glBindBuffer(GL_ARRAY_BUFFER, stream.buffer.id());
  if (isWhole || stream.bytes != values.size_bytes()) {
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(values.size_bytes()), values.data(), stream.bytes ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
    stream.bytes = values.size_bytes();
    return;
  }
  glBufferSubData(GL_ARRAY_BUFFER, GLintptr(first) * 4, GLsizeiptr(count) * 4, values.data() + first);
}

void Geometry::uploadAll() {
  upload(position_, positions, 0, 0, true);
  upload(normal_, normals, 0, 0, true);
  upload(uv_, uvs, 0, 0, true);
  upload(color_, colors, 0, 0, true);
  upload(extra_, extra, 0, 0, true);
  isUploaded_ = true;
  isChanged_ = false;
  changedFrom_ = changedTo_ = 0;
}

void Geometry::uploadChanges() {
  if (!isUploaded_ || isChanged_) return uploadAll();
  if (changedTo_ <= changedFrom_) return;
  const int from = changedFrom_, count = changedTo_ - changedFrom_;
  upload(position_, positions, from * 3, count * 3, false);
  upload(normal_, normals, from * 3, normals.empty() ? 0 : count * 3, false);
  upload(color_, colors, from * 3, colors.empty() ? 0 : count * 3, false);
  upload(extra_, extra, from * extraSize, extra.empty() ? 0 : count * extraSize, false);
  changedFrom_ = changedTo_ = 0;
}

void Geometry::bindAttributes() {
  uploadChanges();
  const auto point = [](const Stream& stream, GLuint slot, int size) {
    if (!stream.buffer) return;
    glBindBuffer(GL_ARRAY_BUFFER, stream.buffer.id());
    glEnableVertexAttribArray(slot);
    glVertexAttribPointer(slot, size, GL_FLOAT, GL_FALSE, 0, nullptr);
  };
  point(position_, kPosition, 3);
  point(normal_, kNormal, 3);
  point(uv_, kUv, 2);
  point(color_, kColor, 3);
  point(extra_, kExtra, extraSize);
  if (indices.empty()) return;
  const bool isNew = !index_;
  if (isNew) index_ = BufferHandle(newBuffer());
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, index_.id());
  if (isNew) glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(indices.size() * 4), indices.data(), GL_STATIC_DRAW);
}

}  // namespace f1::gfx
