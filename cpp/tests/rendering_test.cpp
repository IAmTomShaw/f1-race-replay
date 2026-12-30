// Checks the inputs to the mirror and particle shaders without a GL context.
#include <iostream>

#include "particles.hpp"

using namespace f1;

namespace {

int failures = 0;

void check(bool ok, const char* name) {
  if (!ok) {
    std::cerr << "FAIL " << name << '\n';
    failures++;
  }
}

void checkMirror() {
  const Vec3 n = normalize({-0.1, 1, 0.25}), road{55, 7, -13};
  const gfx::MirrorPlane plane{n, dot(n, road)};
  const auto flip = plane.reflection();
  const Vec3 eye{52, 10, -12}, reflected = transformPoint(flip, eye);
  check(distance(transformPoint(flip, road), road) < 1e-9, "road stays on the mirror plane");
  check(std::abs(plane.signedDistance(eye) + plane.signedDistance(reflected)) < 1e-9,
        "reflected camera has opposite signed distance");
  check(distance(transformPoint(flip, reflected), eye) < 1e-9, "two reflections restore the camera");
}

void checkStream(gfx::Primitive primitive, int vertices) {
  gfx::Node scene;
  ParticleStream stream(scene, 2, primitive, {});
  const auto& mesh = *scene.children().front()->mesh;
  stream.spawn({1, 2, 3}, {}, 1, 0.5);
  stream.spawn({4, 5, 6}, {}, 2, 0.5);
  const auto positions = mesh.geometry->positions;
  stream.advance(0.5);
  stream.advance(0);
  check(mesh.geometry->positions == positions && std::get<float>(stream.uniforms().at("particleTime")) == 0.5f,
        "advancing changes only shader time and pause keeps it fixed");
  stream.spawn({7, 8, 9}, {10, 11, 12}, 0.25, 0.5);
  check(stream.count() == 2 && mesh.drawCount == 2 * vertices, "ring stays bounded");
  for (int i = 0; i < vertices; ++i) {
    const auto index = size_t(i) * 3;
    check(mesh.geometry->positions[index] == 7 && mesh.geometry->normals[index] == 10 &&
          mesh.geometry->extra[index] == 0.5f, "all vertices receive the new spawn record");
  }
  stream.advance(0.25);
  check(stream.count() == 1, "overwritten lifetime expires independently");
  stream.advance(1.25);
  check(stream.count() == 0 && mesh.drawCount == 0, "empty stream stops drawing");
  stream.spawn({}, {}, 1, 1);
  stream.reset();
  check(stream.count() == 0 && mesh.drawCount == 0, "seek clears active particles");
}

}  // namespace

int main() {
  checkMirror();
  checkStream(gfx::Primitive::Points, 1);
  checkStream(gfx::Primitive::Lines, 2);
  return failures ? 1 : 0;
}
