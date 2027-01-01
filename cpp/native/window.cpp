#include "window.hpp"

#include <backends/imgui_impl_opengl3.h>
#include <backends/imgui_impl_sdl3.h>
#include <imgui.h>

#include <cstring>
#include <stdexcept>

#include "gl.hpp"

namespace f1::native {

namespace {

void check(bool isOk) {
  if (!isOk) throw std::runtime_error(SDL_GetError());
}

}  // namespace

Window::Window(int width, int height, bool isHidden) {
  check(SDL_Init(SDL_INIT_VIDEO));
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
  SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
  SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 4);
  window_.reset(SDL_CreateWindow("F1 3D Race Replay", width, height, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (isHidden ? SDL_WINDOW_HIDDEN : 0)));
  check(window_ != nullptr);
  SDL_SetWindowMinimumSize(window_.get(), 1100, 700);
  context_ = SDL_GL_CreateContext(window_.get());
  check(context_ != nullptr);
  SDL_GL_SetSwapInterval(1);
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGui::GetIO().IniFilename = nullptr;
  ImGui_ImplSDL3_InitForOpenGL(window_.get(), context_);
  ImGui_ImplOpenGL3_Init("#version 410 core");
}

Window::~Window() {
  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
  SDL_GL_DestroyContext(context_);
  window_.reset();
  SDL_Quit();
}

void Window::beginFrame() {
  int width = 0, height = 0;
  SDL_GetWindowSizeInPixels(window_.get(), &width, &height);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glViewport(0, 0, width, height);
  glClearColor(0.03f, 0.04f, 0.07f, 1);
  glDepthMask(GL_TRUE);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  ImGui_ImplOpenGL3_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();
}

void Window::drawPanels() {
  ImGui::Render();
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

void Window::show() { SDL_GL_SwapWindow(window_.get()); }

void Window::savePicture(const std::string& path) const {
  int width = 0, height = 0;
  SDL_GetWindowSizeInPixels(window_.get(), &width, &height);
  std::vector<uint8_t> pixels(size_t(width) * size_t(height) * 4);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
  for (size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
  const size_t row = size_t(width) * 4;
  const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> picture(SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
  check(picture != nullptr);
  // OpenGL starts at the bottom
  for (int y = 0; y < height; y++) std::memcpy(static_cast<uint8_t*>(picture->pixels) + y * picture->pitch, pixels.data() + size_t(height - 1 - y) * row, row);
  check(SDL_SavePNG(picture.get(), path.c_str()));
}

}  // namespace f1::native
