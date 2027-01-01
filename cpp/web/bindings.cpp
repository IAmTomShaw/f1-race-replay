// The browser's way in: plain C functions that src/web/static/cpp-scene3d.js calls.
// Every function that can fail returns false and leaves the reason in f1_error().

#include <emscripten/emscripten.h>
#include <emscripten/html5.h>

#include <nlohmann/json.hpp>

#include "scene_report.hpp"
#include "circuit_replay.hpp"

using nlohmann::json;

namespace f1 {
namespace {

/** One view and its WebGL context. */
struct View {
  EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context = 0;
  std::unique_ptr<ReplayScene> scene;
  BufferFormat format;
  std::vector<float> labels;
  std::string text;  // the last string handed to JavaScript
};

std::string lastError;

template <typename Work>
bool attempt(Work work) {
  try {
    work();
    return true;
  } catch (const std::exception& error) {
    lastError = error.what();
    return false;
  }
}

json listOf(Vec3 v) { return {v.x, v.y, v.z}; }

const char* answer(View& view, const json& value) {
  view.text = value.dump();
  return view.text.c_str();
}

gfx::PointerEvent pointerEvent(int id, double x, double y, int button, int flags) {
  enum Flags { kTouch = 1, kShift = 2, kAlt = 4, kControl = 8 };
  return {id, x, y, button == 1 ? gfx::PointerButton::Middle : button == 2 ? gfx::PointerButton::Right : gfx::PointerButton::Left, (flags & kTouch) != 0, (flags & kShift) != 0, (flags & kAlt) != 0, (flags & kControl) != 0};
}

EMSCRIPTEN_WEBGL_CONTEXT_HANDLE openContext(const char* target) {
  EmscriptenWebGLContextAttributes attributes;
  emscripten_webgl_init_context_attributes(&attributes);
  attributes.alpha = false;
  attributes.antialias = true;
  attributes.majorVersion = 2;
  attributes.powerPreference = EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE;
  const auto context = emscripten_webgl_create_context(target, &attributes);
  if (context <= 0) throw std::runtime_error("This browser could not start WebGL 2");
  return context;
}

}  // namespace
}  // namespace f1

using namespace f1;

#define F1_EXPORT extern "C" EMSCRIPTEN_KEEPALIVE

F1_EXPORT const char* f1_error() { return lastError.c_str(); }

/** Null when WebGL 2 is not available. */
F1_EXPORT View* f1_create(const char* target) {
  auto view = std::make_unique<View>();
  const bool isOk = attempt([&] {
    view->context = openContext(target);
    emscripten_webgl_make_context_current(view->context);
    view->scene = std::make_unique<ReplayScene>();
  });
  return isOk ? view.release() : nullptr;
}

/** After a lost context comes back, everything on the GPU has to be made again. */
F1_EXPORT bool f1_restart(View* view) {
  return attempt([&] {
    emscripten_webgl_make_context_current(view->context);
    // If this throws, the old scene is still there to answer questions, though it cannot draw
    view->scene = std::make_unique<ReplayScene>();
    // The old scene's objects belong to the lost context, so WebGL complained about deleting them
    while (glGetError() != GL_NO_ERROR) {}
  });
}

F1_EXPORT void f1_resize(View* view, double width, double height, double pixelRatio) { view->scene->resize(width, height, pixelRatio); }

F1_EXPORT bool f1_set_car_model(View* view, const uint8_t* bytes, int size) {
  return attempt([&] { view->scene->setCarModel({bytes, size_t(size)}); });
}

F1_EXPORT bool f1_load(View* view, const char* meta) {
  return attempt([&] {
    const Session session = parseSession(json::parse(meta));
    view->format = session.format;
    view->scene->load(session);
  });
}

// The caller owns the frame allocation and copies it before releasing it.
F1_EXPORT const char* f1_circuit_replay(View* view, const char* input, float* frames, int count) {
  const bool ok = attempt([&] {
    auto data = json::parse(input);
    if (!frames || count <= 0) throw std::invalid_argument("Missing circuit replay storage");
    auto& meta = data.at("meta");
    buildCircuitReplay(meta, data.at("csv"), data.at("id"), {frames, size_t(count)});
    view->text = meta.dump();
  });
  return ok ? view->text.c_str() : nullptr;
}

/** An empty string means that there is no weather data. */
F1_EXPORT bool f1_set_weather(View* view, const char* sample) {
  return attempt([&] {
    if (!*sample) return view->scene->setWeather(nullptr);
    const WeatherSample parsed = parseWeatherSample(json::parse(sample));
    view->scene->setWeather(&parsed);
  });
}

/** @param floats rows of the replay buffer, starting with frame `first` */
F1_EXPORT bool f1_update(View* view, const float* floats, int count, int first, double frameIndex, double dt, bool isAdvancing) {
  return attempt([&] { view->scene->update({{floats, size_t(count)}, view->format, first}, frameIndex, dt, isAdvancing); });
}

F1_EXPORT void f1_set_feature(View* view, int feature, bool isOn) {
  if (feature >= 0 && feature < kFeatureCount) view->scene->setFeature(Feature(feature), isOn);
}
F1_EXPORT void f1_set_camera_mode(View* view, int mode) { view->scene->setCameraMode(CameraMode(mode)); }
F1_EXPORT void f1_set_elevation_scale(View* view, double scale) { view->scene->setElevationScale(scale); }
F1_EXPORT void f1_set_car_scale(View* view, double scale) { view->scene->setCarScale(scale); }
F1_EXPORT void f1_select_driver(View* view, int index) { view->scene->selectDriver(index); }
F1_EXPORT void f1_reset_terrain(View* view) { view->scene->resetTerrain(); }
F1_EXPORT void f1_reset_motion(View* view) { view->scene->resetMotion(); }

F1_EXPORT void f1_pointer_down(View* view, int id, double x, double y, int button, int flags) { view->scene->pointerDown(pointerEvent(id, x, y, button, flags)); }
F1_EXPORT void f1_pointer_move(View* view, int id, double x, double y, int button, int flags) { view->scene->pointerMove(pointerEvent(id, x, y, button, flags)); }
/** Index of the car that was clicked, or -1. */
F1_EXPORT int f1_pointer_up(View* view, int id, double x, double y, int button, int flags) { return view->scene->pointerUp(pointerEvent(id, x, y, button, flags)); }
F1_EXPORT void f1_wheel(View* view, double deltaY) { view->scene->wheel(deltaY); }

/** Four numbers per label: x, y, distance, shown. In the order cars, corners, safety car. */
F1_EXPORT const float* f1_labels(View* view) {
  view->labels.clear();
  for (const Label& l : view->scene->labels()) view->labels.insert(view->labels.end(), {float(l.x), float(l.y), float(l.distance), l.isVisible ? 1.f : 0.f});
  return view->labels.data();
}

F1_EXPORT const char* f1_suspension(View* view) {
  const SuspensionReadout s = view->scene->suspension();
  return answer(*view, {{"enabled", s.isEnabled}, {"rideHeightMm", s.rideHeightMm}, {"pitchDeg", s.pitchDeg}, {"rollDeg", s.rollDeg}, {"steerDeg", s.steerDeg}, {"compressionMm", s.compressionMm}, {"normalLoadKn", s.normalLoadKn}, {"terrainImprints", s.terrainImprints}});
}

/** Positions that the sound mix needs. */
F1_EXPORT const char* f1_audio_view(View* view) {
  const ReplayScene& s = *view->scene;
  json cars = json::array(), stands = json::array();
  for (const auto& car : s.cars()) cars.push_back({{"pos", listOf(car->position)}, {"forward", listOf(car->forward)}, {"visible", car->isVisible}});
  for (const Vec3 centre : s.audibleStands()) stands.push_back(listOf(centre));
  json out{{"camera", listOf(s.camera().position)}, {"right", listOf(s.camera().right())}, {"focus", listOf(s.focus())}, {"cars", cars}, {"safetyCar", nullptr}, {"stands", stands}, {"rain", s.atmosphere().rainAmount}};
  const SafetyCar& sc = s.safetyCar();
  if (sc.group->isVisible) out["safetyCar"] = {{"pos", listOf(sc.group->position)}, {"forward", listOf(sc.forward)}, {"speedKph", sc.speedKph}};
  return answer(*view, out);
}

/** The state that the browser checks look at. */
F1_EXPORT const char* f1_debug(View* view) { return answer(*view, describe(*view->scene)); }

/** Aims the free cameras, for the browser checks. */
F1_EXPORT void f1_look_from(View* view, double x, double y, double z, double targetX, double targetY, double targetZ) {
  view->scene->lookFrom({x, y, z}, {targetX, targetY, targetZ});
}
