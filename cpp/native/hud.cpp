#include "hud.hpp"

#include "hud_style.hpp"

namespace f1::native {

Hud::Hud() { applyTheme(); }

void Hud::mark(const std::string& name) {
  const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
  places_[name] = {(a.x + b.x) / 2, (a.y + b.y) / 2};
}

std::optional<ImVec2> Hud::find(const std::string& name) const {
  const auto it = lastPlaces_.find(name);
  return it == lastPlaces_.end() ? std::nullopt : std::optional(it->second);
}

void Hud::draw(App& app) {
  places_.clear();
  drawLabels(app);
  drawTopBar(app);
  const float telemetryHeight = drawTelemetry(app);
  drawLeftColumn(app, ImGui::GetIO().DisplaySize.y - kColumnTop - kColumnBottom - telemetryHeight - 8);
  drawTower(app);
  drawTransport(app);
  drawDialogs(app);
  lastPlaces_ = places_;
}

void Hud::press(App& app, ImGuiKey key) const {
  switch (key) {
    case ImGuiKey_Space: app.togglePlay(); break;
    case ImGuiKey_RightArrow: app.skip(Replay::kSkipS); break;
    case ImGuiKey_LeftArrow: app.skip(-Replay::kSkipS); break;
    case ImGuiKey_R: app.restart(); break;
    case ImGuiKey_D: app.toggle(Feature::DrsZones); break;
    case ImGuiKey_L: app.toggle(Feature::Tags); break;
    case ImGuiKey_M: app.setSoundEnabled(!app.audio().isEnabled()); break;
    case ImGuiKey_C: app.nextCamera(); break;
    default: break;
  }
}

// ---- Labels over the 3D view ----

namespace {

void drawTag(ImDrawList& canvas, ImVec2 centre, const std::string& text, ImU32 background, ImU32 border, ImU32 color, float size, std::optional<ImU32> dot) {
  const float width = labelWidth(text, size) + 12 + (dot ? 10 : 0), height = size + 7;
  const ImVec2 a{std::round(centre.x - width / 2), std::round(centre.y - height / 2)}, b{a.x + width, a.y + height};
  canvas.AddRectFilled(a, b, background, 5);
  canvas.AddRect(a, b, border, 5);
  if (dot) canvas.AddCircleFilled({a.x + 9, centre.y}, 3, *dot);
  centredText(canvas, {centre.x + (dot ? 5 : 0), centre.y}, text, size, color);
}

}  // namespace

void Hud::drawLabels(App& app) const {
  if (!app.replay()) return;
  std::vector<Label> labels = app.scene().labels();
  std::erase_if(labels, [](const Label& l) { return !l.isVisible; });
  std::sort(labels.begin(), labels.end(), [](const Label& a, const Label& b) { return a.distance > b.distance; });
  ImDrawList& canvas = *ImGui::GetBackgroundDrawList();
  const Session& session = app.replay()->session;
  for (const Label& l : labels) {
    const ImVec2 at{float(l.x), float(l.y)};
    if (l.kind == Label::Kind::Corner) {
      drawTag(canvas, at, "T" + session.track.corners[size_t(l.index)].number, ink(0x141a26, 0.72f), ink(0xffffff, 0.18f), ink(0xcfd8dc), 10, std::nullopt);
    } else if (l.kind == Label::Kind::SafetyCar) {
      drawTag(canvas, {at.x, at.y - 12}, "SAFETY CAR", ink(0xffa000, 0.92f), ink(0xffa000), ink(0x111111), 11, std::nullopt);
    } else {
      const CarState& car = *app.scene().cars()[size_t(l.index)];
      const bool isSelected = l.index == app.replay()->selected;
      const std::string text = car.racePosition > 0 ? "P" + std::to_string(car.racePosition) + " " + car.driver.code : car.driver.code;
      drawTag(canvas, at, text, isSelected ? ink(kRed, 0.9f) : ink(0x0a0d14, 0.82f), isSelected ? ink(0xffffff) : ink(0xffffff, 0.22f), ink(0xffffff), 11, ink(car.color));
    }
  }
}

}  // namespace f1::native
