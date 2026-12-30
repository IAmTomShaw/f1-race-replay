#pragma once
#include <SDL3/SDL_events.h>

#include "hud.hpp"

namespace f1::native {

/** Sends mouse, touch and key events to the panels, or to the 3D view when no panel wants them. */
class Input {
 public:
  Input(App& app, const Hud& hud) : app_(app), hud_(hud) {}
  /** Returns false when the window should close. */
  bool handle(const SDL_Event& event);

 private:
  void handleMouse(const SDL_Event& event);

  App& app_;
  const Hud& hud_;
  int held_ = 0;  // mouse buttons that went down over the 3D view
};

}  // namespace f1::native
