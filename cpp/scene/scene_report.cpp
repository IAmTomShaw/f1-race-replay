#include "scene_report.hpp"

#include <nlohmann/json.hpp>

namespace f1 {

using nlohmann::json;

namespace {

json listOf(Vec3 v) { return {v.x, v.y, v.z}; }

json describeCar(const CarState& car) {
  return {{"code", car.driver.code}, {"visible", car.isVisible}, {"pos", listOf(car.position)}, {"forward", listOf(car.forward)},
          {"trackDistance", car.trackQuery.distanceAlongTrack}, {"lateralOffset", car.trackQuery.lateralOffset},
          {"surface", track::surfaceName(car.trackQuery.surfaceType)}, {"sector", car.trackQuery.sectorIndex},
          {"allWheelsOut", car.allWheelsOut}, {"inDRSZone", car.trackQuery.inDRSZone}, {"inPitLaneZone", car.trackQuery.inPitLaneZone},
          {"place", car.racePosition}, {"speedKph", car.speedKph}, {"brakePct", car.brakePct}, {"scale", car.rig.group->scale.x},
          {"heave", car.pose.chassisHeave}, {"pitch", car.pose.chassisPitch}, {"roll", car.pose.chassisRoll},
          {"steer", car.pose.steerAngle}, {"spin", car.rig.wheelSpin()}, {"compression", car.pose.compression},
          {"hasContactShadow", car.rig.contactShadow->isVisible}};
}

json describeLight(const gfx::Scene& scene) {
  return {{"position", listOf(scene.sunPosition)}, {"intensity", scene.sunIntensity}, {"shadowRadius", scene.sunShadow.radius},
          {"shadowHalfExtent", scene.sunShadow.halfExtent}, {"shadowIntensity", scene.sunShadow.intensity},
          {"fogDensity", scene.fogDensity}, {"hasSkyLight", bool(scene.skyLight)}, {"lamp", scene.lamp.intensity}};
}

}  // namespace

json describe(const ReplayScene& scene) {
  json cars = json::array(), features = json::array();
  for (const auto& car : scene.cars()) cars.push_back(describeCar(*car));
  for (int i = 0; i < kFeatureCount; i++) features.push_back(scene.hasFeature(Feature(i)));
  const Atmosphere& a = scene.atmosphere();
  const SceneParts parts = scene.parts();
  return {{"camera", {{"position", listOf(scene.camera().position)}, {"forward", listOf(scene.camera().forward())}}},
          {"focus", listOf(scene.focus())},
          {"selected", scene.selectedDriver()},
          {"cars", cars},
          {"features", features},
          {"venue", scene.venueId()},
          {"light", describeLight(scene.scene())},
          {"atmosphere", {{"rain", a.rainAmount}, {"wetness", a.wetness}, {"cloudCover", a.cloudCover}, {"daylight", a.daylight}}},
          {"shows", {{"drsZones", parts.hasDrsZones}, {"trail", parts.hasTrail}, {"crowds", parts.hasCrowds}, {"gradientSky", parts.hasGradientSky}, {"cloudSprites", parts.hasCloudSprites}, {"softGround", parts.hasSoftGround}, {"water", parts.hasWater}, {"safetyCar", scene.safetyCar().group->isVisible}}},
          {"trailPoints", parts.trailPoints},
          {"mirrors", parts.mirrors},
          {"shutter", parts.shutter},
          {"groundRange", {parts.lowestGround, parts.highestGround}},
          {"imprints", scene.suspension().terrainImprints},
          {"particles", scene.particleCount()},
          {"sparks", scene.sparkCount()},
          {"drawCalls", scene.renderer().stats.drawCalls},
          {"triangles", scene.renderer().stats.triangles},
          {"glError", int(glGetError())}};
}

}  // namespace f1
