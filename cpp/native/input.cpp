#include "input.hpp"

#include <SDL3/SDL_keyboard.h>
#include <backends/imgui_impl_sdl3.h>

namespace f1::native {

namespace {

constexpr double kPixelsPerWheelStep = 100;  // what browsers report for one notch

gfx::PointerButton buttonOf(Uint8 button) {
  return button == SDL_BUTTON_MIDDLE ? gfx::PointerButton::Middle : button == SDL_BUTTON_RIGHT ? gfx::PointerButton::Right : gfx::PointerButton::Left;
}

gfx::PointerEvent pointerAt(float x, float y, Uint8 button) {
  const SDL_Keymod keys = SDL_GetModState();
  return {.id = 1, .x = x, .y = y, .button = buttonOf(button), .shift = (keys & SDL_KMOD_SHIFT) != 0, .alt = (keys & SDL_KMOD_ALT) != 0, .control = (keys & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0};
}

ImGuiKey shortcut(SDL_Keycode key) {
  switch (key) {
    case SDLK_SPACE: return ImGuiKey_Space;
    case SDLK_RIGHT: return ImGuiKey_RightArrow;
    case SDLK_LEFT: return ImGuiKey_LeftArrow;
    case SDLK_R: return ImGuiKey_R;
    case SDLK_D: return ImGuiKey_D;
    case SDLK_L: return ImGuiKey_L;
    case SDLK_M: return ImGuiKey_M;
    case SDLK_C: return ImGuiKey_C;
    default: return ImGuiKey_None;
  }
}

}  // namespace

bool Input::handle(const SDL_Event& event) {
  ImGui_ImplSDL3_ProcessEvent(&event);
  switch (event.type) {
    case SDL_EVENT_QUIT: return false;
    case SDL_EVENT_WINDOW_HIDDEN:
    case SDL_EVENT_WINDOW_MINIMIZED: app_.setHidden(true); break;
    case SDL_EVENT_WINDOW_SHOWN:
    case SDL_EVENT_WINDOW_RESTORED: app_.setHidden(false); break;
    case SDL_EVENT_KEY_DOWN: {
      const bool isShortcut = !ImGui::GetIO().WantTextInput && !(event.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI));
      const bool isDialogOpen = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
      if (isShortcut && !isDialogOpen) hud_.press(app_, shortcut(event.key.key));
      break;
    }
    default: handleMouse(event);
  }
  return true;
}

void Input::handleMouse(const SDL_Event& event) {
  const bool isOverPanel = ImGui::GetIO().WantCaptureMouse && held_ == 0;
  if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && !isOverPanel) {
    held_++;
    app_.scene().pointerDown(pointerAt(event.button.x, event.button.y, event.button.button));
  } else if (event.type == SDL_EVENT_MOUSE_MOTION && held_ > 0) {
    app_.scene().pointerMove(pointerAt(event.motion.x, event.motion.y, SDL_BUTTON_LEFT));
  } else if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && held_ > 0) {
    held_--;
    const int car = app_.scene().pointerUp(pointerAt(event.button.x, event.button.y, event.button.button));
    if (car >= 0) app_.selectDriver(car);
  } else if (event.type == SDL_EVENT_MOUSE_WHEEL && !isOverPanel) {
    app_.scene().wheel(-event.wheel.y * kPixelsPerWheelStep);
  }
}

}  // namespace f1::native
