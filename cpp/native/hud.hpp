#pragma once
#include <imgui.h>

#include <map>

#include "app.hpp"

namespace f1::native {

/** The panels over the 3D view: the same ones as on the web page, drawn with Dear ImGui. */
class Hud {
 public:
  /** Needs a current Dear ImGui context. */
  Hud();

  void draw(App& app);
  /** Key presses that no text box wants. */
  void press(App& app, ImGuiKey key) const;
  /** Middle of a button, slider or row that was drawn in the last frame, for the feature checks. */
  std::optional<ImVec2> find(const std::string& name) const;

 private:
  void drawLabels(App& app) const;
  void drawTopBar(App& app);
  void drawPickers(App& app);
  void drawStatus(App& app);
  void drawLeftColumn(App& app, float height);
  void drawViewCard(App& app);
  void drawToggles(App& app);
  void drawWeatherCard(App& app);
  void drawRaceControl(App& app);
  /** Returns its height. */
  float drawTelemetry(App& app);
  void drawTower(App& app);
  void drawTowerRow(App& app, const Standing& standing);
  void drawTransport(App& app);
  void drawTimeline(App& app, float width);
  void drawVolume(App& app);
  void drawDialogs(App& app);
  void drawSignIn(App& app);
  /** Remembers where the last widget is. */
  void mark(const std::string& name);

  std::map<std::string, ImVec2> places_, lastPlaces_;
  std::array<char, 128> username_{}, password_{};
  bool isSignInOpen_ = false, isSignInSent_ = false;
};

}  // namespace f1::native
