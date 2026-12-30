// Compares the C++ core with the JavaScript it was ported from, using the inputs and outputs
// written by make_fixtures.mjs. Usage: parity_test <fixtures.json>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>

#include "audio_mix.hpp"
#include "hdri_sky.hpp"
#include "soft_shadows.hpp"
#include "sparks.hpp"
#include "surfaces.hpp"
#include "suspension.hpp"
#include "telemetry.hpp"
#include "terrain_deformation.hpp"
#include "track.hpp"
#include "venues.hpp"
#include "weather.hpp"

using nlohmann::json;
using namespace f1;

namespace {

constexpr double kTolerance = 1e-7;
long checks = 0, failures = 0;
std::string section;

void fail(const std::string& what, const std::string& got, const std::string& want) {
  if (++failures <= 25) std::cout << "FAIL " << section << ": " << what << " got " << got << ", want " << want << "\n";
}
void near(const std::string& what, double got, double want, double tolerance = kTolerance) {
  checks++;
  if (!(std::abs(got - want) <= tolerance * std::max(1.0, std::abs(want)))) fail(what, std::to_string(got), std::to_string(want));
}
void near(const std::string& what, Vec3 got, const json& want) {
  const bool isArray = want.is_array();
  near(what + ".x", got.x, isArray ? want[0] : want["x"]);
  near(what + ".y", got.y, isArray ? want[1] : want["y"]);
  near(what + ".z", got.z, isArray ? want[2] : want["z"]);
}
template <typename List>
void nearAll(const std::string& what, const List& got, const json& want, double tolerance = kTolerance) {
  if (got.size() != want.size()) return fail(what, std::to_string(got.size()) + " items", std::to_string(want.size()));
  for (size_t i = 0; i < want.size(); i++) near(what + "[" + std::to_string(i) + "]", double(got[i]), want[i], tolerance);
}
template <typename T>
void same(const std::string& what, const T& got, const json& want) {
  checks++;
  if (json(got) != want) fail(what, json(got).dump(), want.dump());
}

Vec3 vec(const json& v) {
  return v.is_array() ? Vec3{v[0], v[1], v[2]} : Vec3{v["x"], v["y"], v["z"]};
}
std::optional<Vec3> maybeVec(const json& v) { return v.is_null() ? std::nullopt : std::optional(vec(v)); }
std::optional<double> maybeNumber(const json& o, const char* key) {
  return o.contains(key) && o[key].is_number() ? std::optional<double>(o[key]) : std::nullopt;
}

void checkSuspension(const json& cases) {
  SuspensionRig rig;
  for (const json& c : cases) {
    if (c["reset"]) rig.reset();
    rig.enabled = c["enabled"];
    const json& in = c["input"];
    SuspensionInput input;
    input.dt = in["dt"];
    input.speedMs = in["speedMs"];
    input.latAccel = in["latAccel"];
    input.brakePct = in["brakePct"];
    input.throttlePct = in["throttlePct"];
    input.drsOpen = in["drsOpen"];
    input.roadHeights = in["roadHeights"];
    input.kerbHits = in["kerbHits"];
    input.longAccel = maybeNumber(in, "longAccel");
    input.yawRate = maybeNumber(in, "yawRate");
    input.surfaceTime = maybeNumber(in, "surfaceTime");
    const SuspensionPose pose = rig.step(input);
    const json& want = c["pose"];
    near("heave", pose.chassisHeave, want["chassisHeave"]);
    near("pitch", pose.chassisPitch, want["chassisPitch"]);
    near("roll", pose.chassisRoll, want["chassisRoll"]);
    near("steer", pose.steerAngle, want["steerAngle"]);
    near("rideHeight", pose.rideHeightDeltaM, want["rideHeightDeltaM"]);
    near("bottoming", pose.bottoming, want["bottoming"]);
    nearAll("wheelOffsets", pose.wheelOffsets, want["wheelOffsets"]);
    nearAll("compression", pose.compression, want["compression"]);
    nearAll("normalLoad", pose.normalLoad, want["normalLoad"]);
  }
}

void checkDynamics(const json& cases) {
  for (const json& c : cases) {
    const json& in = c["input"];
    const CarDynamics d = estimateCarDynamics(vec(in["prevForward"]), vec(in["currForward"]), in["prevSpeedMs"], in["currSpeedMs"], in["dt"]);
    near("longAccel", d.longAccel, c["output"]["longAccel"]);
    near("latAccel", d.latAccel, c["output"]["latAccel"]);
    near("yawRate", d.yawRate, c["output"]["yawRate"]);
  }
}

void checkTerrain(const json& c) {
  const json& g = c["config"];
  TerrainDeformation field({g["xMin"], g["xMax"], g["zMin"], g["zMax"], g["cols"], g["rows"]});
  for (const json& s : c["softness"]) field.setSoftnessAt(s[0], s[1], s[2]);
  const std::map<std::string, SculptMode> modes{
      {"crater", SculptMode::Crater}, {"depress", SculptMode::Depress}, {"raise", SculptMode::Raise}, {"smooth", SculptMode::Smooth}};
  for (const json& step : c["steps"]) {
    bool changed;
    if (step.contains("wheel")) {
      const json& w = step["wheel"];
      changed = field.imprintWheel({w["x"], w["z"], maybeNumber(w, "radiusM"), w["depthM"], 0.36, w["loadN"], w["slip"], w["wetness"]});
    } else {
      const json& b = step["sculpt"];
      changed = field.sculptAt({b["x"], b["z"], b["radiusM"], b["strengthM"], modes.at(b["mode"]), b["ignoreSoftness"]});
    }
    same("changed", changed, step["changed"]);
    if (step.contains("dirty")) {
      const auto region = field.consumeDirtyRegion();
      if (!region) same("dirty", json(nullptr), step["dirty"]);
      else same("dirty", json{{"minCol", region->minCol}, {"maxCol", region->maxCol}, {"minRow", region->minRow}, {"maxRow", region->maxRow}}, step["dirty"]);
    }
  }
  nearAll("deltas", field.deltas, c["deltas"], 1e-6);
  nearAll("disturbance", field.disturbance, c["disturbance"], 1e-6);
  same("imprints", field.totalImprints, c["imprints"]);
  for (const json& s : c["samples"]) {
    const TerrainSample got = field.sample(s["x"], s["z"]);
    near("sample.deltaY", got.deltaY, s["output"]["deltaY"], 1e-6);
    near("sample.softness", got.softness, s["output"]["softness"], 1e-6);
    near("sample.disturbance", got.disturbance, s["output"]["disturbance"], 1e-6);
    same("sample.inBounds", got.inBounds, s["output"]["inBounds"]);
  }
}

void checkShadows(const json& cases) {
  for (const json& c : cases["rigs"]) {
    const json& in = c["input"];
    const json& want = c["output"];
    const ShadowRigConfig got = computeShadowRig({vec(in["focus"]), vec(in["cameraPos"]), vec(in["sunDir"]), in["circuitSpan"], 2048,
                                                  in["cloudCover"], in["rainAmount"], in["daylight"], in["softEnabled"]});
    near("lightPos", got.lightPos, want["lightPos"]);
    near("targetPos", got.targetPos, want["targetPos"]);
    for (const auto& [key, value] : std::map<std::string, double>{
             {"halfExtent", got.halfExtent}, {"texelSize", got.texelSize}, {"near", got.near}, {"far", got.far}, {"radius", got.radius},
             {"intensity", got.intensity}, {"bias", got.bias}, {"normalBias", got.normalBias}}) {
      near(key, value, want[key]);
    }
  }
  for (const json& c : cases["contacts"]) {
    const json& in = c["input"];
    const ContactShadow got = computeContactShadow(in["rideHeightDeltaM"], in["cloudCover"], in["daylight"], in["softEnabled"]);
    same("visible", got.visible, c["output"]["visible"]);
    near("opacity", got.opacity, c["output"]["opacity"]);
    near("scale", got.scale, c["output"]["scaleX"]);
  }
}

void checkAtmosphere(const std::string& what, const Atmosphere& got, const json& want) {
  for (const auto& [key, value] : std::map<std::string, double>{
           {"rainAmount", got.rainAmount}, {"cloudCover", got.cloudCover}, {"cloudShade", got.cloudShade}, {"sunIntensity", got.sunIntensity},
           {"hemiIntensity", got.hemiIntensity}, {"fogDensity", got.fogDensity}, {"daylight", got.daylight}, {"wetness", got.wetness},
           {"windX", got.windX}, {"windZ", got.windZ}, {"windStrength", got.windStrength}}) {
    near(what + "." + key, value, want[key]);
  }
  nearAll(what + ".skyColor", got.skyColor, want["skyColor"]);
}

void checkSky(const std::string& what, const HdriSkyParams& got, const json& want) {
  near(what + ".sunDir", got.sunDir, want["sunDir"]);
  for (const auto& [key, value] : std::map<std::string, double>{
           {"sunRadiance", got.sunRadiance}, {"sunClarity", got.sunClarity}, {"daylight", got.daylight}, {"cloudCover", got.cloudCover},
           {"cloudShade", got.cloudShade}, {"rainAmount", got.rainAmount}, {"envIntensity", got.envIntensity}, {"turbidity", got.turbidity}}) {
    near(what + "." + key, value, want[key]);
  }
  for (const auto& [key, value] : std::map<std::string, Rgb>{
           {"sunTint", got.sunTint}, {"directSunColor", got.directSunColor}, {"zenith", got.zenith}, {"horizon", got.horizon}, {"groundBounce", got.groundBounce}}) {
    nearAll(what + "." + key, value, want[key]);
  }
}

void checkWeather(const json& cases) {
  std::optional<Atmosphere> eased;
  for (const json& c : cases) {
    const json& in = c["condition"];
    const Condition condition{in["sky"], in["rain"], in["wind"], in["track"], in["is_night"]};
    const auto wind = [&](int i) { return c["wind"][i].is_null() ? std::nullopt : std::optional<double>(c["wind"][i]); };
    const Atmosphere target = atmosphereFor(condition, wind(0), wind(1));
    checkAtmosphere("target", target, c["target"]);
    eased = eased ? approachAtmosphere(*eased, target, c["dt"]) : target;
    checkAtmosphere("eased", *eased, c["eased"]);
    const ConditionText text = describeConditions(condition);
    same("title", text.title, c["text"]["title"]);
    same("tags", text.tags, c["text"]["tags"]);
    same("key", conditionKey(condition), c["key"]);
    same("signature", hdriStateSignature(*eased), c["signature"]);
    const HdriSkyParams params = computeHdriSky(*eased);
    checkSky("sky", params, c["params"]);
    checkSky("skylight", skylightParams(params), c["light"]);
    if (c.contains("image")) nearAll("image", buildEquirectangularHdri(32, 16, params), c["image"], 1e-5);
  }
}

void checkSurfaces(const json& cases, const json& clouds) {
  for (const json& c : cases) {
    const std::string name = c["name"];
    const SurfaceRecipe& recipe = surfaceRecipe(name);
    near(name + ".tileM", recipe.tileM, c["tileM"]);
    near(name + ".size", recipe.size, c["size"]);
    near(name + ".relief", recipe.relief, c["relief"]);
    const SurfaceMaps maps = buildSurface(name, 64);
    nearAll(name + ".albedo", maps.albedo, c["albedo"]);
    nearAll(name + ".normal", maps.normal, c["normal"]);
    nearAll(name + ".orm", maps.orm, c["orm"]);
  }
  nearAll("clouds", buildCloudVolume(clouds["size"]), clouds["output"]);
}

void checkSparks(const json& cases) {
  for (const json& c : cases["rates"]) {
    const json& in = c["input"];
    near("rate", sparkRate(in["speedKph"], in["bottoming"], in["dropM"], in["wetness"]), c["output"]);
  }
  for (const json& c : cases["steps"]) {
    const json& s = c["spark"];
    const auto got = stepSpark({{s["x"], s["y"], s["z"]}, {s["vx"], s["vy"], s["vz"]}, s["floor"], s["age"], s["life"]}, c["dt"]);
    same("alive", got.has_value(), !c["output"].is_null());
    if (!got) continue;
    near("pos", got->pos, c["output"]);
    near("vy", got->vel.y, c["output"]["vy"]);
    near("age", got->age, c["output"]["age"]);
  }
}

void checkTelemetry(const json& c) {
  std::vector<float> floats;
  for (const json& v : c["floats"]) floats.push_back(v.is_null() ? NAN : v.get<float>());
  const BufferFormat format{8, 5, 30, 12.5};
  for (const json& f : c["frames"]) {
    for (int d = 0; d < 4; d++) {
      const CarTelemetry got = carTelemetryAt(floats, format, f["frame"], d);
      const json& want = f["cars"][d];
      same("present", got.isPresent, want["present"]);
      near("speed", got.speedKph, want["speedKph"]);
      near("throttle", got.throttle, want["throttle"]);
      near("gear", got.gear, want["gear"]);
      if (got.isPresent) near("position", got.position, d + 1);
    }
  }
  for (const json& l : c["laps"]) same("lapFrame", firstFrameAtLap(floats, format, l["lap"]), l["frame"]);
}

SoundCar soundCar(const json& c) {
  SoundCar car;
  car.id = c.value("id", 0);
  car.isPresent = c.value("present", true);
  car.speedKph = c["speedKph"];
  car.gear = c.value("gear", 0.0);
  car.throttle = c.value("throttle", 0.0);
  car.pos = maybeVec(c["pos"]);
  car.forward = maybeVec(c["forward"]);
  return car;
}

void checkAudio(const json& cases) {
  for (const json& c : cases["mixes"]) {
    const json& in = c["snap"];
    const json& want = c["mix"];
    SoundSnapshot snap;
    snap.mode = in["mode"];
    snap.selected = in["selected"];
    snap.camera = maybeVec(in["camera"]);
    snap.right = maybeVec(in["right"]);
    snap.focus = maybeVec(in["focus"]);
    snap.rain = in["rain"];
    for (const json& s : in["stands"]) snap.stands.push_back(vec(s));
    for (const json& car : in["cars"]) snap.cars.push_back(soundCar(car));
    if (!in["safetyCar"].is_null()) snap.safetyCar = soundCar(in["safetyCar"]);
    const SoundMix mix = mixSoundscape(snap);
    same("label", mix.label, want["label"]);
    same("cockpit", mix.isCockpit, want["cockpit"]);
    near("busCutoff", mix.busCutoff, want["busCutoff"]);
    near("wind", mix.wind, want["ambience"]["wind"]);
    near("rain", mix.rain, want["ambience"]["rain"]);
    near("crowd", mix.crowd, want["ambience"]["crowd"]);
    near("cheer", mix.cheer, want["ambience"]["cheer"]);
    near("rotor", mix.rotor, want["ambience"]["rotor"]);
    same("engines", mix.engines.size(), want["engines"].size());
    for (size_t i = 0; i < std::min(mix.engines.size(), want["engines"].size()); i++) {
      const EngineVoice& got = mix.engines[i];
      const json& w = want["engines"][i];
      same("engine.id", got.id, w["id"].is_string() ? json(kSafetyCarId) : w["id"]);
      near("engine.frequency", got.frequency, w["frequency"]);
      near("engine.gain", got.gain, w["gain"]);
      near("engine.pan", got.pan, w["pan"]);
      near("engine.cutoff", got.cutoff, w["cutoff"]);
      near("engine.throttle", got.throttle, w["throttle"]);
    }
  }
  const auto ids = [](const json& list) {
    std::vector<int> out;
    for (const json& v : list) out.push_back(v.is_null() ? kNoVoice : v.get<int>());
    return out;
  };
  for (const json& c : cases["voices"]) {
    std::vector<VoiceCandidate> candidates;
    for (const json& k : c["candidates"]) candidates.push_back({k["id"], k["score"]});
    same("voices", assignVoices(ids(c["previous"]), candidates, c["slots"]), ids(c["output"]));
  }
  for (const json& v : cases["volumes"]) near("volume", volumeGain(v[0]), v[1]);
  for (const json& b : cases["buses"]) near("bus", engineBusLevel(b[0], b[1]), b[2]);
}

void checkTracks(const json& cases) {
  for (const json& c : cases) {
    const json& t = c["track"];
    Track track{t["x"], t["y"], t["z"], t["width_m"], t["length_m"], {}};
    for (const json& corner : t["corners"]) track.corners.push_back({corner["number"], corner["x"], corner["y"], corner["z"]});
    const auto stands = planGrandstands(track);
    same("stands", stands.size(), c["stands"].size());
    for (size_t i = 0; i < std::min(stands.size(), c["stands"].size()); i++) {
      const json& w = c["stands"][i];
      same("stand.kind", stands[i].isMain ? "main" : "corner", w["kind"]);
      same("stand.trackIndex", stands[i].trackIndex, w["trackIndex"]);
      near("stand.x", stands[i].x, w["x"]);
      near("stand.z", stands[i].z, w["z"]);
      near("stand.yaw", stands[i].yaw, w["yaw"]);
      near("stand.baseY", stands[i].baseY, w["baseY"]);
      near("stand.depth", stands[i].depth, w["depth"]);
    }
    for (const json& e : c["edges"]) {
      const auto segments = planCircuitEdges(track, e["setback"]);
      same("segments", segments.size(), e["segments"].size());
      for (size_t i = 0; i < std::min(segments.size(), e["segments"].size()); i++) {
        const json& w = e["segments"][i];
        same("segment.side", segments[i].side, w["side"]);
        for (const auto& [point, key] : {std::pair{segments[i].a, "a"}, {segments[i].b, "b"}}) {
          near("segment.x", point.x, w[key]["x"]);
          near("segment.z", point.z, w[key]["z"]);
          near("segment.edgeX", point.edgeX, w[key]["edgeX"]);
          near("segment.nz", point.nz, w[key]["nz"]);
          same("segment.index", point.index, w[key]["index"]);
        }
      }
    }
  }
}

void checkVenues(const json& cases) {
  const std::vector<std::string> kinds{"coast", "river", "lake", "harbour", "island"};
  for (const json& c : cases) {
    const json& info = c["meta"]["session_info"];
    SessionInfo session;
    session.isDemo = c["meta"]["is_demo"];
    session.location = info.value("location", "");
    session.eventName = info.value("event_name", "");
    session.year = info.value("year", 0);
    const VenueProfile got = venueProfile(session);
    const json& want = c["profile"];
    same("id", got.id, want["id"]);
    same("ground", got.ground, want["ground"]);
    near("relief", got.relief, want["relief"]);
    same("trees", got.trees, want["trees"]);
    near("hills", got.hills, want.value("hills", 0.0));
    same("city", got.city, want.value("city", ""));
    same("landmark", got.landmark, want.value("landmark", ""));
    same("floodlights", got.floodlights, want.value("floodlights", false));
    same("hasWater", got.water.has_value(), want.contains("water"));
    if (got.water) {
      const json& w = want["water"];
      same("water.kind", kinds[int(got.water->kind)], w["kind"]);
      same("water.axis", std::string(1, got.water->axis), w.value("axis", "z"));
      same("water.infield", got.water->infield, w.value("infield", false));
      same("water.color", got.water->color, w["color"]);
      for (const auto& [key, value] : std::map<std::string, double>{
               {"edge", got.water->edge}, {"x", got.water->x}, {"z", got.water->z}, {"rx", got.water->rx}, {"rz", got.water->rz}}) {
        near("water." + key, value, w.value(key, 0.0));
      }
    }
    const CircuitDetails details = circuitDetails(got.id);
    const json& d = c["details"];
    same("runoff", details.runoff, d.value("runoff", ""));
    near("setback", details.barrier.setback, d["barrier"]["setback"]);
    same("wall", details.barrier.hasWall, d["barrier"]["wall"]);
    same("fence", details.barrier.hasFence, d["barrier"]["fence"]);
    same("objects", details.objects.size(), d["objects"].size());
    for (size_t i = 0; i < std::min(details.objects.size(), d["objects"].size()); i++) {
      same("object.kind", details.objects[i].kind, d["objects"][i]["kind"]);
      same("object.turn", details.objects[i].turn, d["objects"][i].value("turn", ""));
      near("object.lap", details.objects[i].lap, d["objects"][i]["lap"]);
      same("object.color", details.objects[i].color, d["objects"][i]["color"]);
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: parity_test <fixtures.json>\n";
    return 2;
  }
  std::ifstream file(argv[1]);
  const json fixtures = json::parse(file);
  const auto run = [&](const std::string& name, auto check) {
    section = name;
    const long before = checks, failedBefore = failures;
    check();
    std::cout << (failures == failedBefore ? "ok   " : "FAIL ") << name << " (" << checks - before << " checks)\n";
  };
  run("suspension", [&] { checkSuspension(fixtures["suspension"]); });
  run("dynamics", [&] { checkDynamics(fixtures["dynamics"]); });
  run("terrain", [&] { checkTerrain(fixtures["terrain"]); });
  run("shadows", [&] { checkShadows(fixtures["shadows"]); });
  run("weather and sky", [&] { checkWeather(fixtures["weather"]); });
  run("surfaces and clouds", [&] { checkSurfaces(fixtures["surfaces"], fixtures["clouds"]); });
  run("sparks", [&] { checkSparks(fixtures["sparks"]); });
  run("telemetry", [&] { checkTelemetry(fixtures["telemetry"]); });
  run("audio", [&] { checkAudio(fixtures["audio"]); });
  run("track layout", [&] { checkTracks(fixtures["tracks"]); });
  run("venues", [&] { checkVenues(fixtures["venues"]); });
  std::cout << checks << " checks, " << failures << " failures\n";
  return failures ? 1 : 0;
}
