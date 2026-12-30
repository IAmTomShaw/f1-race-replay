#pragma once
#include <SDL3/SDL.h>

#include <memory>
#include <span>
#include <string>
#include <vector>

namespace f1::native {

/** The app's window with its OpenGL context and Dear ImGui. */
class Window {
 public:
  /** Throws std::runtime_error when OpenGL 4.1 is not available. */
  Window(int width, int height, bool isHidden);
  ~Window();
  Window(const Window&) = delete;
  Window& operator=(const Window&) = delete;

  /** Clears the picture and starts a new set of panels. */
  void beginFrame();
  /** Draws the panels over the scene. */
  void drawPanels();
  void show();
  void savePicture(const std::string& path) const;

  SDL_Window* handle() const { return window_.get(); }
  double pixelRatio() const { return SDL_GetWindowPixelDensity(window_.get()); }

 private:
  struct Close {
    void operator()(SDL_Window* window) const { SDL_DestroyWindow(window); }
  };
  std::unique_ptr<SDL_Window, Close> window_;
  SDL_GLContext context_ = nullptr;
};

}  // namespace f1::native
