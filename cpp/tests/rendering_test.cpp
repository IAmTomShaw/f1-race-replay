// Checks the inputs to the mirror and particle shaders without a GL context.
#include <iostream>

#include "particles.hpp"
#include "cars.hpp"
#include "camera_rig.hpp"

using namespace f1;

namespace {

int failures = 0;

void check(bool ok, const char* name) {
  if (!ok) {
    std::cerr << "FAIL " << name << '\n';
    failures++;
  }
}

void checkCar() {
  gfx::Node parent;
  CarRig car(parent, 0xe80020, nullptr, "16");
  check(car.raceNumber() == 16 && CarRig(parent, 0, nullptr, "N/A").raceNumber() < 0,
        "race numbers come from the session and missing numbers stay blank");
  const SuspensionPose pose{.chassisPitch = 0.03, .chassisRoll = -0.02, .wheelOffsets = {0.05, 0, -0.01, 0.03}, .steerAngle = 0.14};
  car.pose(pose);
  parent.updateWorld();
  const auto arms = car.anchors(Anchor::Arm);
  check(arms.size() == 20, "four wishbone links and a pushrod per corner");
  for (size_t i = 0; i < kWheelCorners.size(); ++i) {
    const auto& c = kWheelCorners[i];
    for (size_t j = 0; j < 5; ++j) {
      const Vec3 joint = transformPoint(arms.at(5 * i + j)->world, {0.5, 0, 0});
      const Vec3 expected{c.x - c.side * 0.16, c.y + pose.wheelOffsets[i] + (j < 2 ? 0.092 : -0.105), c.z};
      check(distance(joint, expected) < 1e-6, "links stay attached to the moving upright");
    }
  }
  CameraRig rig;
  rig.setMode(CameraMode::Detail, 500);
  const CameraSubject subject{{0, 0, 0}, {0, 0, 1}, 2.2};
  for (double aspect : {0.6, 1.6, 2.2}) {
    rig.camera.aspect = aspect;
    rig.update(&subject, 0.016);
    const auto view = rig.camera.projection() * rig.camera.view();
    for (double x : {-1.07, 1.07}) {
      for (double z : {-2.66, 2.99}) {
        const Vec3 p = transformPoint(view, Vec3{x, 0.15, z} * subject.scale);
        check(std::abs(p.x) < 1 && std::abs(p.y) < 1 && p.z < 1, "both wings fit the detail view");
      }
    }
  }
  rig.setMode(CameraMode::Chase, 500);
  check(rig.camera.fovY == 52, "switching away restores the normal lens");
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
  checkCar();
  checkStream(gfx::Primitive::Points, 1);
  checkStream(gfx::Primitive::Lines, 2);
  return failures ? 1 : 0;
}
