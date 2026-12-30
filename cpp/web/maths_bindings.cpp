// The calculations on their own, without any drawing, for src/web/static/cpp-maths/*.js.
// Objects go in and out in the same shape as those of the JavaScript modules.

#include <emscripten/bind.h>

#include "audio_mix.hpp"
#include "soft_shadows.hpp"
#include "surfaces.hpp"
#include "suspension.hpp"
#include "terrain_deformation.hpp"

using emscripten::val;

namespace f1 {
namespace {

bool isMissing(const val& v) { return v.isUndefined() || v.isNull(); }

template <typename T>
T get(const val& object, const char* key, T fallback) {
  const val v = object[key];
  return isMissing(v) ? fallback : v.as<T>();
}

std::optional<double> number(const val& object, const char* key) {
  const val v = object[key];
  return isMissing(v) ? std::nullopt : std::optional(v.as<double>());
}

/** {x, y, z} */
Vec3 point(const val& v) { return {v["x"].as<double>(), get(v, "y", 0.0), v["z"].as<double>()}; }
std::optional<Vec3> optionalPoint(const val& v) { return isMissing(v) ? std::nullopt : std::optional(point(v)); }

/** [x, y, z] */
Vec3 triple(const val& v, Vec3 fallback) { return isMissing(v) ? fallback : Vec3{v[0].as<double>(), v[1].as<double>(), v[2].as<double>()}; }
val triple(Vec3 v) { return val::array(std::vector<double>{v.x, v.y, v.z}); }

std::array<double, 4> four(const val& v) {
  if (isMissing(v)) return {};
  std::array<double, 4> out{};
  for (int i = 0; i < 4; i++) out[size_t(i)] = v[i].isUndefined() ? 0 : v[i].as<double>();
  return out;
}
val four(const std::array<double, 4>& v) { return val::array(v.begin(), v.end()); }

/** A copy that JavaScript owns. */
val bytes(const Bytes& data) { return val::global("Uint8Array").new_(val(emscripten::typed_memory_view(data.size(), data.data()))); }

// ---- Suspension ----

val poseObject(const SuspensionPose& p) {
  val out = val::object();
  out.set("chassisHeave", p.chassisHeave);
  out.set("chassisPitch", p.chassisPitch);
  out.set("chassisRoll", p.chassisRoll);
  out.set("wheelOffsets", four(p.wheelOffsets));
  out.set("steerAngle", p.steerAngle);
  out.set("compression", four(p.compression));
  out.set("normalLoad", four(p.normalLoad));
  out.set("rideHeightDeltaM", p.rideHeightDeltaM);
  out.set("bottoming", p.bottoming);
  return out;
}

double maxDepth(const TerrainDeformation& field) { return field.config.maxDepthM; }
double maxBerm(const TerrainDeformation& field) { return field.config.maxBermM; }

val stepSuspension(SuspensionRig& rig, const val& in) {
  SuspensionInput input;
  input.dt = get(in, "dt", 0.0);
  input.speedMs = get(in, "speedMs", 0.0);
  input.longAccel = number(in, "longAccel");
  input.latAccel = get(in, "latAccel", 0.0);
  input.yawRate = number(in, "yawRate");
  input.brakePct = get(in, "brakePct", 0.0);
  input.throttlePct = get(in, "throttlePct", 0.0);
  input.drsOpen = get(in, "drsOpen", false);
  input.roadHeights = four(in["roadHeights"]);
  input.kerbHits = four(in["kerbHits"]);
  input.surfaceTime = number(in, "surfaceTime");
  return poseObject(rig.step(input));
}

val suspensionPose(const SuspensionRig& rig) { return poseObject(rig.pose()); }

val carDynamics(const val& in) {
  const CarDynamics d = estimateCarDynamics(point(in["prevForward"]), point(in["currForward"]), get(in, "prevSpeedMs", 0.0), get(in, "currSpeedMs", 0.0), get(in, "dt", 0.0));
  val out = val::object();
  out.set("longAccel", d.longAccel);
  out.set("latAccel", d.latAccel);
  out.set("yawRate", d.yawRate);
  return out;
}

// ---- Ground ----

TerrainDeformation* makeTerrain(const val& in) {
  TerrainConfig config{in["xMin"].as<double>(), in["xMax"].as<double>(), in["zMin"].as<double>(), in["zMax"].as<double>(), in["cols"].as<int>(), in["rows"].as<int>()};
  config.maxDepthM = get(in, "maxDepthM", config.maxDepthM);
  config.maxBermM = get(in, "maxBermM", config.maxBermM);
  config.defaultSoftness = get(in, "defaultSoftness", config.defaultSoftness);
  return new TerrainDeformation(config);
}

bool imprintWheel(TerrainDeformation& field, const val& in) {
  WheelImprint wheel{.x = in["x"].as<double>(), .z = in["z"].as<double>(), .radiusM = number(in, "radiusM")};
  wheel.depthM = get(in, "depthM", wheel.depthM);
  wheel.bermRatio = get(in, "bermRatio", wheel.bermRatio);
  wheel.loadN = get(in, "loadN", wheel.loadN);
  wheel.slip = get(in, "slip", wheel.slip);
  wheel.wetness = get(in, "wetness", wheel.wetness);
  return field.imprintWheel(wheel);
}

bool sculpt(TerrainDeformation& field, const val& in) {
  SculptBrush brush{.x = in["x"].as<double>(), .z = in["z"].as<double>()};
  brush.radiusM = get(in, "radiusM", brush.radiusM);
  brush.strengthM = get(in, "strengthM", brush.strengthM);
  const std::string mode = get<std::string>(in, "mode", "crater");
  brush.mode = mode == "depress" ? SculptMode::Depress : mode == "raise" ? SculptMode::Raise : mode == "smooth" ? SculptMode::Smooth : SculptMode::Crater;
  brush.ignoreSoftness = get(in, "ignoreSoftness", false);
  return field.sculptAt(brush);
}

val sampleTerrain(const TerrainDeformation& field, double x, double z) {
  const TerrainSample s = field.sample(x, z);
  val out = val::object();
  out.set("deltaY", s.deltaY);
  out.set("disturbance", s.disturbance);
  out.set("softness", s.softness);
  out.set("inBounds", s.inBounds);
  return out;
}

val dirtyRegion(TerrainDeformation& field) {
  const auto region = field.consumeDirtyRegion();
  if (!region) return val::null();
  val out = val::object();
  out.set("minCol", region->minCol);
  out.set("maxCol", region->maxCol);
  out.set("minRow", region->minRow);
  out.set("maxRow", region->maxRow);
  return out;
}

/** The field's own numbers, not a copy. The view dies when the memory grows. */
val live(const std::vector<float>& values) { return val(emscripten::typed_memory_view(values.size(), values.data())); }
val deltas(const TerrainDeformation& field) { return live(field.deltas); }
val disturbance(const TerrainDeformation& field) { return live(field.disturbance); }
val softness(const TerrainDeformation& field) { return live(field.softness); }

// ---- Shadows ----

val shadowRig(const val& in) {
  ShadowRigInput input;
  input.focus = triple(in["focus"], input.focus);
  input.cameraPos = triple(in["cameraPos"], input.cameraPos);
  input.sunDir = triple(in["sunDir"], input.sunDir);
  input.circuitSpan = get(in, "circuitSpan", input.circuitSpan);
  input.mapSize = get(in, "mapSize", input.mapSize);
  input.cloudCover = get(in, "cloudCover", 0.0);
  input.rainAmount = get(in, "rainAmount", 0.0);
  input.daylight = get(in, "daylight", 1.0);
  input.softEnabled = get(in, "softEnabled", true);
  const ShadowRigConfig c = computeShadowRig(input);
  val out = val::object();
  out.set("halfExtent", c.halfExtent);
  out.set("texelSize", c.texelSize);
  out.set("lightPos", triple(c.lightPos));
  out.set("targetPos", triple(c.targetPos));
  out.set("near", c.near);
  out.set("far", c.far);
  out.set("radius", c.radius);
  out.set("intensity", c.intensity);
  out.set("bias", c.bias);
  out.set("normalBias", c.normalBias);
  return out;
}

val contactShadow(const val& in) {
  const ContactShadow s = computeContactShadow(get(in, "rideHeightDeltaM", 0.0), get(in, "cloudCover", 0.0), get(in, "daylight", 1.0), get(in, "softEnabled", true));
  val out = val::object();
  out.set("visible", s.visible);
  out.set("opacity", s.opacity);
  out.set("scaleX", s.scale);
  out.set("scaleZ", s.scale);
  return out;
}

// ---- Surfaces ----

val surface(const std::string& name, int size) {
  const SurfaceMaps maps = buildSurface(name, size);
  val out = val::object();
  out.set("albedo", bytes(maps.albedo));
  out.set("normal", bytes(maps.normal));
  out.set("orm", bytes(maps.orm));
  return out;
}

val cloudVolume(int size, int period, int octaves, int seed) { return bytes(buildCloudVolume(size, period, octaves, seed)); }

// ---- Sound ----

SoundCar soundCar(const val& in, int id) {
  return {id, get(in, "present", true), get(in, "speedKph", 0.0), get(in, "gear", 0.0), get(in, "throttle", 0.0), optionalPoint(in["pos"]), optionalPoint(in["forward"])};
}

SoundSnapshot soundSnapshot(const val& in) {
  SoundSnapshot out;
  out.mode = get<std::string>(in, "mode", "");
  out.selected = get(in, "selected", kNoVoice);
  out.camera = optionalPoint(in["camera"]);
  out.right = optionalPoint(in["right"]);
  out.focus = optionalPoint(in["focus"]);
  for (const val& car : in["cars"]) out.cars.push_back(soundCar(car, car["id"].as<int>()));
  if (!isMissing(in["safetyCar"])) out.safetyCar = soundCar(in["safetyCar"], kSafetyCarId);
  if (!isMissing(in["stands"])) {
    for (const val& stand : in["stands"]) out.stands.push_back(point(stand));
  }
  out.rain = get(in, "rain", 0.0);
  return out;
}

val soundMix(const val& in) {
  const SoundMix mix = mixSoundscape(soundSnapshot(in));
  val engines = val::array(), ambience = val::object(), out = val::object();
  for (const EngineVoice& e : mix.engines) {
    val voice = val::object();
    voice.set("id", e.isSafetyCar ? val("safety_car") : val(e.id));
    voice.set("kind", e.isSafetyCar ? "safety_car" : "f1");
    voice.set("frequency", e.frequency);
    voice.set("gain", e.gain);
    voice.set("pan", e.pan);
    voice.set("cutoff", e.cutoff);
    voice.set("throttle", e.throttle);
    engines.call<void>("push", voice);
  }
  ambience.set("wind", mix.wind);
  ambience.set("rain", mix.rain);
  ambience.set("crowd", mix.crowd);
  ambience.set("cheer", mix.cheer);
  ambience.set("rotor", mix.rotor);
  out.set("label", mix.label);
  out.set("cockpit", mix.isCockpit);
  out.set("busCutoff", mix.busCutoff);
  out.set("engines", engines);
  out.set("ambience", ambience);
  return out;
}

}  // namespace
}  // namespace f1

EMSCRIPTEN_BINDINGS(f1_maths) {
  using namespace emscripten;
  class_<f1::SuspensionRig>("SuspensionRig")
      .constructor(+[] { return new f1::SuspensionRig(); }, allow_raw_pointers())
      .property("enabled", &f1::SuspensionRig::enabled)
      .function("reset", &f1::SuspensionRig::reset)
      .function("step", &f1::stepSuspension)
      .function("pose", &f1::suspensionPose);
  class_<f1::TerrainDeformation>("TerrainDeformation")
      .constructor(&f1::makeTerrain, allow_raw_pointers())
      .property("cellX", &f1::TerrainDeformation::cellX)
      .property("cellZ", &f1::TerrainDeformation::cellZ)
      .property("stride", &f1::TerrainDeformation::stride)
      .property("maxDepthM", &f1::maxDepth)
      .property("maxBermM", &f1::maxBerm)
      .property("totalImprints", &f1::TerrainDeformation::totalImprints)
      .function("setSoftnessAt", &f1::TerrainDeformation::setSoftnessAt)
      .function("imprintWheel", &f1::imprintWheel)
      .function("sculptAt", &f1::sculpt)
      .function("sample", &f1::sampleTerrain)
      .function("reset", &f1::TerrainDeformation::reset)
      .function("consumeDirtyRegion", &f1::dirtyRegion)
      .function("deltas", &f1::deltas)
      .function("disturbance", &f1::disturbance)
      .function("softness", &f1::softness);
  function("carDynamics", &f1::carDynamics);
  function("shadowRig", &f1::shadowRig);
  function("contactShadow", &f1::contactShadow);
  function("surface", &f1::surface);
  function("cloudVolume", &f1::cloudVolume);
  function("soundMix", &f1::soundMix);
}
