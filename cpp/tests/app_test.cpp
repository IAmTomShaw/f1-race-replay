// Uses the desktop app the way a person would: real mouse and key events on every control, in a hidden window.
//   app_test <server URL> [folder for pictures]
//   app_test <server URL> [folder for pictures] <year> <round>   loads a real race instead
#include <filesystem>
#include <iostream>
#include <nlohmann/json.hpp>

#include "input.hpp"
#include "renderer.hpp"
#include "replay_service.hpp"
#include "scene_report.hpp"
#include "window.hpp"

using namespace f1;
using namespace f1::native;
using nlohmann::json;

namespace {

int failures = 0;

void check(const std::string& name, bool isOk, const std::string& detail = "") {
  if (!isOk) failures++;
  std::cout << (isOk ? "PASS " : "FAIL ") << name << (detail.empty() ? "" : "  " + detail) << std::endl;
}

/** The app with a pretend person in front of it. */
class Desk {
 public:
  Desk(const std::string& server, const std::string& settings) : window_(1440, 900, true), app(server, readModel(), F1_SOUNDS, settings), input_(app, hud) {
    SDL_GL_SetSwapInterval(0);
  }

  /** Runs the app for a while at 60 frames a second, without waiting for real time to pass. */
  void run(double seconds) {
    for (int i = 0; i < std::max(1, int(seconds * 60)); i++) frame();
  }

  template <typename Condition>
  bool waitFor(Condition isDone, double seconds) {
    const Uint64 end = SDL_GetTicks() + Uint64(seconds * 1000);
    while (!isDone() && SDL_GetTicks() < end) frame();
    return isDone();
  }

  bool click(const std::string& name) {
    const auto at = hud.find(name);
    if (!at) return false;
    drag(*at, *at, SDL_BUTTON_LEFT);
    return true;
  }

  void drag(ImVec2 from, ImVec2 to, Uint8 button, SDL_Keymod keys = SDL_KMOD_NONE) {
    SDL_SetModState(keys);
    move(from);
    frame();
    press(from, button, true);
    frame();
    constexpr int kSteps = 10;
    for (int i = 1; i <= kSteps && (from.x != to.x || from.y != to.y); i++) {
      const float share = float(i) / kSteps;
      move({from.x + (to.x - from.x) * share, from.y + (to.y - from.y) * share});
      frame();
    }
    press(to, button, false);
    SDL_SetModState(SDL_KMOD_NONE);
    run(0.1);
  }

  void key(SDL_Keycode code) {
    for (const bool isDown : {true, false}) {
      SDL_Event e{};
      e.type = isDown ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
      e.key.windowID = SDL_GetWindowID(window_.handle());
      e.key.key = code;
      e.key.scancode = SDL_GetScancodeFromKey(code, nullptr);
      e.key.down = isDown;
      input_.handle(e);
      frame();
    }
  }

  void type(const char* text) {
    SDL_Event e{};
    e.type = SDL_EVENT_TEXT_INPUT;
    e.text.windowID = SDL_GetWindowID(window_.handle());
    e.text.text = text;
    input_.handle(e);
    run(0.05);
  }

  void wheel(ImVec2 at, float steps) {
    move(at);
    frame();
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_WHEEL;
    e.wheel.windowID = SDL_GetWindowID(window_.handle());
    e.wheel.y = steps;
    input_.handle(e);
    run(0.5);
  }

  json state() { return describe(app.scene()); }
  void picture(const std::string& path) {
    frame(path);
  }

 private:
  static std::vector<uint8_t> readModel() {
    size_t size = 0;
    const std::unique_ptr<void, decltype(&SDL_free)> data(SDL_LoadFile(F1_CAR_MODEL, &size), SDL_free);
    if (!data) throw std::runtime_error("The car model is missing");
    const auto* bytes = static_cast<const uint8_t*>(data.get());
    return {bytes, bytes + size};
  }

  void frame(const std::string& picturePath = "") {
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);  // the real mouse stays out of it
    window_.beginFrame();
    app.resize(1440, 900, window_.pixelRatio());
    app.update(1.0 / 60);
    hud.draw(app);
    window_.drawPanels();
    if (!picturePath.empty()) window_.savePicture(picturePath);
    window_.show();
  }

  void move(ImVec2 at) {
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.windowID = SDL_GetWindowID(window_.handle());
    e.motion.x = at.x;
    e.motion.y = at.y;
    input_.handle(e);
  }

  void press(ImVec2 at, Uint8 button, bool isDown) {
    SDL_Event e{};
    e.type = isDown ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.windowID = SDL_GetWindowID(window_.handle());
    e.button.button = button;
    e.button.down = isDown;
    e.button.x = at.x;
    e.button.y = at.y;
    input_.handle(e);
  }

  Window window_;

 public:
  App app;
  Hud hud;

 private:
  Input input_;
};

double apart(const json& a, const json& b) { return std::hypot(a[0].get<double>() - b[0].get<double>(), a[1].get<double>() - b[1].get<double>(), a[2].get<double>() - b[2].get<double>()); }

void checkSwitches(Desk& desk) {
  constexpr std::array<const char*, kFeatureCount> kNames{"Driver Tags", "DRS Zones", "Turns", "Trail", "Crowds", "Weather", "Cinematic", "HDRI Sky", "Soft Shadows", "Terrain Deform", "Suspension", "Bloom", "Reflections", "Global Light", "3D Clouds"};
  for (int i = 0; i < kFeatureCount; i++) {
    const bool isClicked = desk.click(kNames[size_t(i)]);
    const bool isOff = !desk.app.scene().hasFeature(Feature(i));
    desk.run(0.1);
    const int glError = desk.state()["glError"];
    desk.click(kNames[size_t(i)]);
    check(std::string("switch ") + kNames[size_t(i)], isClicked && isOff && desk.app.scene().hasFeature(Feature(i)) && glError == 0);
  }
}

void checkCameras(Desk& desk) {
  constexpr std::array<const char*, 5> kNames{"Orbit 3D", "Chase", "Onboard", "Heli TV", "Top Map"};
  for (int i = int(kNames.size()) - 1; i >= 0; i--) {
    desk.click(std::string("camera ") + kNames[size_t(i)]);
    desk.run(0.7);
    check(std::string("camera ") + kNames[size_t(i)], int(desk.app.scene().cameraMode()) == i);
  }
  desk.key(SDLK_C);
  check("key C", desk.app.scene().cameraMode() == CameraMode::Chase);
}

void checkMouse(Desk& desk) {
  const ImVec2 middle{760, 480};
  desk.click("camera Orbit 3D");
  json before = desk.state();
  desk.drag(middle, {860, 430}, SDL_BUTTON_LEFT);
  check("drag turns the camera", apart(before["camera"]["position"], desk.state()["camera"]["position"]) > 20);
  before = desk.state();
  desk.drag(middle, {860, 430}, SDL_BUTTON_RIGHT);
  // The nearer the camera, the smaller the step
  const double distance = apart(before["camera"]["position"], before["focus"]), moved = apart(before["focus"], desk.state()["focus"]);
  check("right drag moves the target", moved > 0.05 * distance && moved < 0.5 * distance, std::to_string(moved) + " from " + std::to_string(distance) + " away");
  before = desk.state();
  desk.wheel(middle, 5);
  const json after = desk.state();
  check("wheel zooms", apart(after["camera"]["position"], after["focus"]) < 0.95 * apart(before["camera"]["position"], before["focus"]));
  desk.run(2);  // until the camera has stopped gliding
  before = desk.state();
  desk.wheel({1300, 400}, 5);
  check("wheel over a panel leaves the view alone", apart(before["camera"]["position"], desk.state()["camera"]["position"]) < 0.5);
}

void checkDigging(Desk& desk) {
  const Track& t = desk.app.replay()->session.track;
  const double dx = t.x[22] - t.x[20], dz = t.z[22] - t.z[20], length = std::hypot(dx, dz);
  const Vec3 place{t.x[20] - dz / length * 30, t.y[20] * 2, t.z[20] + dx / length * 30};
  desk.click("Reset Terrain");
  desk.app.togglePlay();
  desk.app.scene().lookFrom(place + Vec3{-60 * dx / length, 45, -60 * dz / length}, place);
  desk.run(0.2);
  desk.drag({720, 460}, {800, 490}, SDL_BUTTON_LEFT, SDL_KMOD_LSHIFT);
  check("Shift+drag digs", desk.state()["groundRange"][0].get<double>() < -0.1, desk.state()["groundRange"].dump());
  desk.click("Reset Terrain");
  check("Reset Terrain", desk.state()["groundRange"] == json({0.0, 0.0}));
  desk.drag({720, 460}, {800, 490}, SDL_BUTTON_LEFT, SDL_Keymod(SDL_KMOD_LSHIFT | SDL_KMOD_LALT));
  check("Shift+Alt+drag raises", desk.state()["groundRange"][1].get<double>() > 0.1);
  desk.app.togglePlay();
}

void checkPlayback(Desk& desk) {
  const auto frame = [&] { return desk.app.replay()->frameIndex; };
  desk.click("play");
  double from = frame();
  desk.run(0.3);
  check("pause", frame() == from);
  desk.key(SDLK_SPACE);
  desk.run(0.3);
  check("space plays", frame() > from);
  from = frame();
  desk.click("forward");
  check("forward 5 s", frame() - from > 55 && frame() - from < 75, std::to_string(frame() - from));
  from = frame();
  desk.key(SDLK_LEFT);
  check("left arrow goes back", from - frame() > 50);
  for (const char* speed : {"0.5x", "2x", "4x", "8x", "16x", "32x", "1x"}) {
    desk.click(std::string("speed ") + speed);
    from = frame();
    desk.run(0.5);
    const double expected = 0.5 * 12.5 * std::stod(speed);
    check(std::string("speed ") + speed, std::abs(frame() - from - expected) < expected * 0.1 + 0.3, std::to_string(frame() - from));
  }
  const ImVec2 at = *desk.hud.find("timeline");
  desk.drag(at, {at.x + 100, at.y}, SDL_BUTTON_LEFT);
  const double share = desk.app.replay()->progress();
  check("timeline jumps", share > 0.55 && share < 0.75, std::to_string(share));
  desk.click("restart");
  check("restart", frame() < 10);
}

void checkPanels(Desk& desk) {
  desk.click("driver HAM");
  const int selected = desk.app.replay()->selected;
  check("click a driver in the tower", desk.app.replay()->session.drivers[size_t(selected)].code == "HAM" && desk.app.scene().selectedDriver() == selected);
  // A car picked in the 3D view, from a camera that stays put.
  desk.app.togglePlay();
  desk.app.setCamera(CameraMode::Orbit);
  int hits = 0;
  for (const Vec3 side : {Vec3{40, 25, 0}, Vec3{-40, 25, 0}, Vec3{0, 60, 1}}) {
    const json at = desk.state()["cars"][size_t(selected)]["pos"];
    const Vec3 car{at[0], at[1], at[2]};
    desk.click("driver VER");
    desk.app.scene().lookFrom(car + side, car);
    desk.run(0.2);
    desk.drag({720, 450}, {720, 450}, SDL_BUTTON_LEFT);  // the middle of the window, where the camera points
    if (desk.app.scene().selectedDriver() == selected) hits++;
  }
  check("click on a car", hits == 3, std::to_string(hits) + " of 3");
  desk.click("driver HAM");
  desk.app.setCamera(CameraMode::Chase);
  desk.app.togglePlay();
  for (const char* slider : {"elevation", "car scale"}) {
    const ImVec2 at = *desk.hud.find(slider);
    desk.drag({at.x - 20, at.y}, {at.x + 60, at.y}, SDL_BUTTON_LEFT);
  }
  const json car = desk.state()["cars"][0];
  check("elevation and car scale", desk.app.elevationScale == 4 && desk.app.carScale > 3 && std::abs(car["scale"].get<double>() - desk.app.carScale) < 1e-9, std::to_string(desk.app.elevationScale) + " " + std::to_string(desk.app.carScale));
  const std::string year = std::to_string(desk.app.picker.year);
  check("race calendar", desk.waitFor([&] { return !desk.app.picker.events.empty(); }, 20) && desk.app.picker.round > 0, year + ", " + std::to_string(desk.app.picker.events.size()) + " races");
}

void checkWeather(Desk& desk) {
  desk.app.setCamera(CameraMode::Chase);
  desk.app.replay()->frameIndex = 165 * 12.5;
  desk.run(4);
  json state = desk.state();
  check("rain, wet road and spray", state["atmosphere"]["rain"] > 0.5 && state["atmosphere"]["wetness"] > 0.3 && state["particles"] > 0, state["atmosphere"].dump());
  check("weather card", desk.app.weather() && desk.app.weather()->condition.rain == "rain");
  const auto& events = desk.app.replay()->session.events;
  const auto safetyCar = std::find_if(events.begin(), events.end(), [](const ReplayEvent& e) { return e.type == "safety_car"; });
  desk.app.replay()->frameIndex = safetyCar->frame + 60;
  desk.run(0.5);
  check("safety car", desk.state()["shows"]["safetyCar"] == true && desk.app.moment().flag == Flag::SafetyCar);
  check("race control messages", !desk.app.replay()->messagesUntil(desk.app.moment().timeS, 4).empty());
  desk.app.replay()->frameIndex = 30 * 12.5;
  desk.run(2);
  state = desk.state();
  const SuspensionReadout s = desk.app.scene().suspension();
  check("suspension, ruts and motion blur", std::abs(s.pitchDeg) > 0 && s.terrainImprints > 0 && state["shutter"] > 0, std::to_string(s.rideHeightMm) + " mm");
}

void checkSound(Desk& desk) {
  desk.click("sound");
  check("speaker turns sound on", desk.app.audio().isEnabled(), desk.app.soundLabel);
  std::map<std::string, double> heard;
  for (int i = 0; i <= int(CameraMode::Detail); i++) {
    desk.app.setCamera(CameraMode(i));
    desk.waitFor([] { return false; }, 0.6);
    heard[desk.app.soundLabel] = desk.app.audio().loudness();
  }
  std::string text;
  for (const auto& [name, level] : heard) text += name + " " + std::to_string(level) + "; ";
  check("each camera sounds different", heard.size() == 6 && std::all_of(heard.begin(), heard.end(), [](const auto& h) { return h.second > 0.005; }), text);
  const ImVec2 at = *desk.hud.find("volume");
  desk.drag({at.x + 30, at.y}, {at.x - 20, at.y}, SDL_BUTTON_LEFT);
  check("volume bar", desk.app.volume > 10 && desk.app.volume < 40, std::to_string(desk.app.volume));
  desk.key(SDLK_M);
  desk.waitFor([] { return false; }, 0.6);
  check("M mutes", !desk.app.audio().isEnabled() && desk.app.audio().loudness() < 0.001);
}

void checkDialogs(Desk& desk) {
  desk.click("account");
  desk.run(0.1);
  const bool isOpen = desk.click("username");
  desk.type("space m c");
  desk.key(SDLK_SPACE);
  check("sign-in dialog keeps typing to itself", isOpen && desk.app.replay()->isPlaying && !desk.app.audio().isEnabled());
  desk.click("sign in close");
  desk.run(0.1);
  check("sign-in closes", !desk.hud.find("username"));
  desk.app.problem = "A test problem";
  desk.run(0.1);
  desk.click("problem ok");
  check("problem dialog", desk.app.problem.empty());
  desk.app.loadCircuit("suzuka");
  check("CSV simulation", desk.waitFor([&] { return !desk.app.isLoading(); }, 20) &&
        desk.app.scene().venueId() == "suzuka" && desk.app.replay()->session.hasCircuitCSV);
  desk.run(0.25);
  check("CSV car follows track", desk.app.scene().cars().front()->trackQuery.surfaceType == track::SurfaceType::Tarmac);
  desk.click("demo");
  check("demo button", desk.waitFor([&] { return !desk.app.isLoading(); }, 20) && desk.app.title == "Interactive 3D Showcase");
}

/** Milliseconds per frame until the graphics card has finished it, without waiting for the screen. */
double frameCost(Desk& desk) {
  constexpr int kFrames = 120;
  desk.run(0.5);
  glFinish();
  const Uint64 start = SDL_GetTicksNS();
  desk.run(kFrames / 60.0);
  glFinish();
  return double(SDL_GetTicksNS() - start) / 1e6 / kFrames;
}

void checkSpeed(Desk& desk) {
  constexpr double kSmoothMs = 1000.0 / 60;
  for (const CameraMode mode : {CameraMode::Orbit, CameraMode::Chase, CameraMode::Onboard}) {
    desk.app.setCamera(mode);
    desk.app.replay()->frameIndex = 20 * 12.5;
    const double cost = frameCost(desk);
    check("60 frames a second, camera " + std::to_string(int(mode)), cost < kSmoothMs, std::to_string(cost) + " ms a frame");
  }
}

/** A real race, picked from the calendar like a person would. */
void checkRace(Desk& desk, int year, int round, const std::string& pictures) {
  desk.app.chooseYear(year);
  const auto isListed = [&] { return std::any_of(desk.app.picker.events.begin(), desk.app.picker.events.end(), [&](const RaceEvent& e) { return e.round == round; }); };
  check("calendar of " + std::to_string(year), desk.waitFor([&] { return desk.app.picker.year == year && isListed(); }, 30));
  desk.app.picker.round = round;
  desk.app.picker.sessionType = "R";
  desk.run(0.1);
  desk.click("load");
  desk.waitFor([&] { return !desk.app.isLoading(); }, 240);
  const Replay& replay = *desk.app.replay();
  check("race loads", desk.app.problem.empty() && replay.session.info.year == year && replay.session.format.numFrames > 10000, desk.app.title + " " + desk.app.problem);
  const std::array<std::pair<double, CameraMode>, 4> moments{{{0.02, CameraMode::Orbit}, {0.4, CameraMode::Chase}, {0.7, CameraMode::Onboard}, {0.9, CameraMode::Heli}}};
  for (const auto& [share, mode] : moments) {
    desk.app.setCamera(mode);
    desk.app.replay()->frameIndex = std::floor(share * (replay.session.format.numFrames - 1)) + 12;
    desk.app.replay()->isPlaying = true;
    desk.run(1);
    desk.app.replay()->isPlaying = false;
    desk.app.replay()->frameIndex = std::floor(share * (replay.session.format.numFrames - 1)) + 12;
    desk.run(0.5);
    std::string order;
    for (const Standing& s : desk.app.moment().standings) order += (order.empty() ? "" : " ") + replay.session.drivers[size_t(s.driver)].code;
    std::cout << "ORDER " << share << " " << order << std::endl;
    if (!pictures.empty()) desk.picture(pictures + "/race-" + std::to_string(year) + "-" + std::to_string(round) + "-" + std::to_string(int(mode)) + ".png");
    check("draws without errors", desk.state()["glError"] == 0);
  }
}

// A two-texel fence has a hole on the left and solid red on the right.
// A green card below the road would fill the hole without mirror clipping.
void checkMirrorAndShadow() {
  using namespace f1::gfx;
  Renderer renderer;
  Scene scene;
  scene.sunPosition = {0, 1, 6};
  scene.sunTarget = {0, 1, 0};
  scene.sunShadow = {.halfExtent = 2, .near = 1, .far = 10};
  Camera camera;
  camera.position = {0, 2, 6};
  camera.lookAt({0, -1, 0});
  const uint8_t rgba[] = {255, 0, 0, 0, 255, 0, 0, 255};
  auto fence = share(Material{.shading = Shading::Unlit, .map = imageTexture(rgba, 2, 1, {}),
                              .alphaTest = 0.5, .side = Side::Double});
  auto copies = Instances::withCapacity(1, false);
  copies.setMatrix(0, translation({0, 1, 0}));
  copies.count = 1;
  shadowed(scene.root.addInstances(share(plane(2, 1)), fence, std::move(copies)));
  const auto green = share(Material{.shading = Shading::Unlit, .color = {0, 1, 0}});
  scene.root.addMesh(share(plane(2, 0.6)), green)->position = {0, -0.5, 3};
  const auto road = scene.root.addMesh(share(box(8, 0.1, 8)), green);
  RenderTarget target({.depth = DepthKind::Texture});
  target.resize(128, 128);
  renderer.render(scene, camera, &target);
  const auto projection = renderer.renderMirror(scene, camera, {}, *road->mesh, target);
  const auto pixel = [&](double x) {
    const auto p = transformPoint(projection, {x, 1, 0});
    std::array<float, 4> color{};
    glReadPixels(int((p.x + 1) * 64), int((p.y + 1) * 64), 1, 1, GL_RGBA, GL_FLOAT, color.data());
    return color;
  };
  const auto solid = pixel(0.5);
  check("planar reflection shows the solid fence", solid[0] > 0.9 && solid[1] < 0.1);
  check("mirror clips the road and objects below the cutout", pixel(-0.5)[3] < 0.01);

  GLuint id;
  glGenFramebuffers(1, &id);
  FramebufferHandle depthReader(id);
  glBindFramebuffer(GL_FRAMEBUFFER, id);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, renderer.shadowDepth()->id(), 0);
  glDrawBuffer(GL_NONE);
  glReadBuffer(GL_NONE);
  const auto depth = [&](double x) {
    const auto p = transformPoint(renderer.shadowMatrix(), {x, 1, 0});
    float value = 0;
    glReadPixels(int(p.x * Renderer::kShadowMapSize), int(p.y * Renderer::kShadowMapSize),
                 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &value);
    return value;
  };
  check("only the opaque half casts a shadow", depth(-0.5) > 0.99 && depth(0.5) < 0.9);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void checkTimes() {
  const auto is = [](const char* text, std::optional<double> want) { return parseIsoTime(text) == want; };
  check("reads ISO times", is("1970-01-02", 86400) && is("2024-02-29T12:30:00Z", 1709209800) && is("2024-02-29T14:30:00+02:00", 1709209800) && is("", {}) && is("soon", {}));
}

}  // namespace

int main(int count, char** arguments) {
  if (count < 2) return std::cerr << "app_test <server URL> [folder for pictures]\n", 2;
  SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");  // no noise while testing
  const std::string pictures = count > 2 ? arguments[2] : "";
  const std::filesystem::path settings = std::filesystem::temp_directory_path() / "f1-replay-app-test.json";
  std::filesystem::remove(settings);
  try {
    if (count == 5) {
      Desk desk(arguments[1], "");
      desk.waitFor([&] { return desk.app.replay() && desk.app.picker.year != 0 && !desk.app.isLoading(); }, 20);
      checkRace(desk, std::stoi(arguments[3]), std::stoi(arguments[4]), pictures);
      return failures ? 1 : 0;
    }
    Desk desk(arguments[1], settings.string());
    if (!desk.waitFor([&] { return desk.app.replay() != nullptr; }, 20)) throw std::runtime_error(desk.app.title);
    desk.waitFor([&] { return desk.app.picker.year != 0; }, 20);
    desk.run(1);
    const auto save = [&](const char* name) {
      if (!pictures.empty()) desk.picture(pictures + "/" + name + ".png");
    };
    save("app-orbit");
    checkTimes();
    checkSpeed(desk);
    checkSwitches(desk);
    checkCameras(desk);
    checkPanels(desk);
    save("app-chase");
    checkWeather(desk);
    checkMouse(desk);
    checkDigging(desk);
    checkPlayback(desk);
    checkSound(desk);
    checkDialogs(desk);
    desk.app.replay()->frameIndex = 32 * 12.5;
    desk.click("driver HAM");
    desk.click("camera Car Detail");
    desk.run(0.3);
    const auto drawn = [&] {
      const auto& cars = desk.app.scene().cars();
      return std::count_if(cars.begin(), cars.end(), [](const auto& car) { return car->rig.group->isVisible; });
    };
    check("Car Detail isolates the selected car", desk.app.scene().cameraMode() == CameraMode::Detail &&
          drawn() == 1 && desk.app.scene().cars().at(size_t(desk.app.scene().selectedDriver()))->rig.group->isVisible);
    save("app-detail");
    desk.app.setCamera(CameraMode::Onboard);
    desk.run(0.1);
    check("leaving Car Detail restores the field", drawn() > 1);
    desk.app.replay()->frameIndex = 165 * 12.5;
    desk.run(3);
    save("app-rain");
    checkMirrorAndShadow();
    check("no OpenGL errors", desk.state()["glError"] == 0);
    App again(arguments[1], {}, F1_SOUNDS, settings.string());
    check("volume is remembered", again.volume == desk.app.volume, std::to_string(again.volume));
  } catch (const std::exception& error) {
    check("the app runs", false, error.what());
  }
  std::filesystem::remove(settings);
  std::cout << (failures ? "FAILED " : "all passed ") << failures << "\n";
  return failures ? 1 : 0;
}
