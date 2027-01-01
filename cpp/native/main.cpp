// The desktop app: the same replay as the web page, in a window of its own.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "hud.hpp"
#include "input.hpp"
#include "window.hpp"

using namespace f1::native;

namespace {

constexpr const char* kUsage =
    "F1 3D Race Replay\n\n"
    "  --server URL       where the replay server is (default http://127.0.0.1:8765)\n"
    "  --model FILE       the car model\n"
    "  --sounds FOLDER    the sound recordings\n"
    "  --screenshot FILE  save a PNG after a few seconds, then close\n";

struct Options {
  std::string server = "http://127.0.0.1:8765", model = F1_CAR_MODEL, sounds = F1_SOUNDS, screenshot;
  bool isHelp = false;
};

Options parseOptions(int count, char** arguments) {
  Options options;
  for (int i = 1; i < count; i++) {
    const std::string name = arguments[i];
    if (name == "--help") {
      options.isHelp = true;
      continue;
    }
    std::string* value = name == "--server" ? &options.server : name == "--model" ? &options.model : name == "--sounds" ? &options.sounds : name == "--screenshot" ? &options.screenshot : nullptr;
    if (!value) throw std::invalid_argument("Unknown option " + name);
    if (++i == count) throw std::invalid_argument(name + " needs a value");
    *value = arguments[i];
  }
  return options;
}

std::vector<uint8_t> readFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    std::cerr << "No car model at " << path << ", so the cars will be simple shapes\n";
    return {};
  }
  return {std::istreambuf_iterator<char>(file), {}};
}

std::string settingsPath() {
  char* folder = SDL_GetPrefPath("f1-race-replay", "F1 3D Replay");
  const std::string path = folder ? std::string(folder) + "settings.json" : "";
  SDL_free(folder);
  return path;
}

void run(const Options& options) {
  constexpr double kScreenshotAfterS = 6;
  Window window(1440, 900, !options.screenshot.empty());
  App app(options.server, readFile(options.model), options.sounds, settingsPath());
  Hud hud;
  Input input(app, hud);
  Uint64 last = SDL_GetTicksNS();
  double elapsed = 0;
  for (bool isOpen = true; isOpen;) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) isOpen = input.handle(event) && isOpen;
    if (SDL_GetWindowFlags(window.handle()) & SDL_WINDOW_MINIMIZED) {
      SDL_Delay(50);
      last = SDL_GetTicksNS();
      continue;
    }
    const Uint64 now = SDL_GetTicksNS();
    const double dt = std::min(0.1, double(now - last) / 1e9);
    last = now;
    elapsed += dt;

    int width = 0, height = 0;
    SDL_GetWindowSize(window.handle(), &width, &height);
    window.beginFrame();
    app.resize(width, height, std::min(2.0, window.pixelRatio()));
    app.update(dt);
    hud.draw(app);
    window.drawPanels();
    if (!options.screenshot.empty() && elapsed > kScreenshotAfterS) {
      window.savePicture(options.screenshot);
      return;
    }
    window.show();
  }
}

}  // namespace

int main(int count, char** arguments) {
  try {
    const Options options = parseOptions(count, arguments);
    if (options.isHelp) std::cout << kUsage;
    else run(options);
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "F1 3D Race Replay could not run: " << error.what() << "\n";
    return 1;
  }
}
