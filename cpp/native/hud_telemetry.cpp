// The followed driver's numbers, and the timing tower.
#include "hud.hpp"
#include "hud_style.hpp"

namespace f1::native {

namespace {

constexpr float kPodWidth = 344, kPodHeight = 232, kTowerWidth = 248;

std::string whole(double value) { return std::to_string(int(roundHalfUp(value))); }

void drawPedal(const char* name, double percent, ImU32 color) {
  drawMeter({.name = name, .value = whole(percent) + "%", .nameWidth = 26, .width = 116, .height = 7, .share = float(percent / 100), .from = color, .to = color});
}

void drawSuspension(const SuspensionReadout& s) {
  constexpr std::array<const char*, 4> kCorners{"FL", "FR", "RL", "RR"};
  constexpr double kFullTravelMm = 85;
  for (size_t i = 0; i < 4; i++) {
    if (i) ImGui::SameLine(0, 10);
    drawMeter({.name = kCorners[i], .nameWidth = 16, .width = 56, .height = 5, .share = float(clamp(0.5 + s.compressionMm[i] / kFullTravelMm * 0.5, 0.04, 1)), .from = ink(kCyan), .to = ink(0xff9800)});
  }
  std::array<char, 96> text{};
  if (s.isEnabled) std::snprintf(text.data(), text.size(), "RH %+dmm · P %.1f° · R %.1f° · Ruts %d", int(roundHalfUp(s.rideHeightMm)), s.pitchDeg, s.rollDeg, s.terrainImprints);
  else std::snprintf(text.data(), text.size(), "Suspension off · Ruts %d", s.terrainImprints);
  label(text.data(), 10, ink(kMuted));
}

/** The last seconds of speed, throttle and brake. */
void drawGraph(const std::deque<TelemetrySample>& history, ImVec2 size) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImDrawList& canvas = *ImGui::GetWindowDrawList();
  canvas.AddRectFilled(at, {at.x + size.x, at.y + size.y}, ink(0x000000, 0.3f), 6);
  const auto plot = [&](double TelemetrySample::*value, double most, ImU32 color, float width) {
    for (size_t i = 0; i < history.size(); i++) {
      const float x = at.x + float(i) / float(Replay::kHistory - 1) * size.x;
      canvas.PathLineTo({x, at.y + size.y - 4 - float(clamp(history[i].*value, 0, most) / most) * (size.y - 8)});
    }
    canvas.PathStroke(color, 0, width);
  };
  if (history.size() >= 2) {
    plot(&TelemetrySample::throttle, 100, ink(kGreen, 0.75f), 1.3f);
    plot(&TelemetrySample::brake, 100, ink(kRed, 0.8f), 1.3f);
    plot(&TelemetrySample::speed, 360, ink(0xffffff), 1.8f);
  }
  ImGui::Dummy(size);
}

void drawDriver(const Driver& driver, const Standing& s) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImGui::GetWindowDrawList()->AddRectFilled(at, {at.x + 4, at.y + 36}, ink(gfx::parseHexColor(driver.color, 0x999999)), 2);
  ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 12);
  ImGui::BeginGroup();
  label(s.isRunning() ? "P" + std::to_string(s.position) : "OUT", 18, ink(kAmber));
  ImGui::SameLine();
  label(driver.code, 18);
  ImGui::SameLine();
  if (s.drs == Standing::Drs::Open) badge("DRS OPEN", ink(kGreen, 0.28f), ink(0x5ef399), 10, 20);
  else if (s.drs == Standing::Drs::Available) badge("DRS AVAIL", ink(0xffd600, 0.2f), ink(0xffe047), 10, 20);
  else badge("DRS", ink(0xffffff, 0.08f), ink(kMuted), 10, 20);
  label(driver.name + (driver.team.empty() ? "" : " • " + driver.team), 11, ink(kMuted));
  ImGui::EndGroup();
  ImGui::SameLine(kPodWidth - 72);
  ImGui::BeginGroup();
  tyreMark(s.tyre, 24);
  ImGui::SameLine(0, 5);
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 5);
  label(std::to_string(s.tyreLife) + "L", 12);
  ImGui::EndGroup();
}

void drawGauges(const Standing& s) {
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {6, 0});
  ImGui::BeginGroup();
  label(whole(s.speedKph), 28);
  label("KM/H", 9, ink(kMuted));
  ImGui::EndGroup();
  ImGui::SameLine(92);
  ImGui::BeginGroup();
  label("GEAR", 9, ink(kMuted));
  label(s.gear > 0 ? std::to_string(s.gear) : "N", 26, ink(kCyan));
  ImGui::EndGroup();
  ImGui::PopStyleVar();
  ImGui::SameLine(140);
  ImGui::BeginGroup();
  drawPedal("THR", s.throttle, ink(kGreen));
  drawPedal("BRK", s.brake, ink(kRed));
  ImGui::EndGroup();
}

}  // namespace

float Hud::drawTelemetry(App& app) {
  beginPanel("Telemetry", {kEdge, ImGui::GetIO().DisplaySize.y - kColumnBottom - kPodHeight}, {kPodWidth, kPodHeight}, ImGuiWindowFlags_NoScrollWithMouse);
  const Replay* replay = app.replay();
  const std::vector<Standing>& standings = app.moment().standings;
  const auto it = std::find_if(standings.begin(), standings.end(), [&](const Standing& s) { return replay && s.driver == replay->selected; });
  if (it == standings.end()) {
    label("Select a car or driver", 12, ink(kMuted));
  } else {
    drawDriver(replay->session.drivers[size_t(it->driver)], *it);
    ImGui::Separator();
    drawGauges(*it);
    ImGui::Separator();
    drawSuspension(app.scene().suspension());
    drawGraph(replay->history, {kPodWidth - 24, 72});
  }
  endPanel();
  return kPodHeight;
}

void Hud::drawTower(App& app) {
  const ImVec2 screen = ImGui::GetIO().DisplaySize;
  beginPanel("Timing tower", {screen.x - kEdge - kTowerWidth, kColumnTop}, {kTowerWidth, screen.y - kColumnTop - kColumnBottom});
  label("TIMING TOWER", 11, ink(kMuted));
  ImGui::SameLine(kTowerWidth - 12 - labelWidth("Click driver to follow", 10));
  label("Click driver to follow", 10, ink(kMuted, 0.7f));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {6, 2});
  if (app.replay()) {
    for (const Standing& s : app.moment().standings) drawTowerRow(app, s);
    ImGui::Dummy({0, 0});  // so that the list ends below its last row
  }
  ImGui::PopStyleVar();
  endPanel();
}

void Hud::drawTowerRow(App& app, const Standing& s) {
  constexpr float kRowHeight = 25;
  const Driver& driver = app.replay()->session.drivers[size_t(s.driver)];
  const float width = ImGui::GetContentRegionAvail().x, top = ImGui::GetCursorPosY();
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const bool isSelected = s.driver == app.replay()->selected;
  if (ImGui::InvisibleButton(("row " + driver.code).c_str(), {width, kRowHeight})) app.selectDriver(s.driver);
  mark("driver " + driver.code);
  ImDrawList& canvas = *ImGui::GetWindowDrawList();
  if (isSelected || ImGui::IsItemHovered()) canvas.AddRectFilled(at, {at.x + width, at.y + kRowHeight}, isSelected ? ink(kRed, 0.24f) : ink(0xffffff, 0.08f), 6);
  if (isSelected) canvas.AddRect(at, {at.x + width, at.y + kRowHeight}, ink(kRed, 0.65f), 6);

  const float fade = s.isPresent ? 1 : 0.45f, middle = at.y + kRowHeight / 2;
  centredText(canvas, {at.x + 15, middle}, s.isRunning() ? std::to_string(s.position) : "OUT", s.isRunning() ? 12 : 10, ink(kText, fade));
  canvas.AddRectFilled({at.x + 30, middle - 7}, {at.x + 34, middle + 7}, ink(gfx::parseHexColor(driver.color, 0x999999), fade), 2);
  centredText(canvas, {at.x + 57, middle}, driver.code, 12, ink(kText, fade));
  ImGui::SetCursorPos({ImGui::GetStyle().WindowPadding.x + 80, top + 3.5f});
  tyreMark(s.tyre);
  ImGui::SameLine();
  ImGui::SetCursorPosY(top + 3.5f);
  if (!s.isPresent) badge("OUT", ink(0xffffff, 0.1f), ink(0x999999), 9);
  else if (s.isInPit) badge("PIT", ink(kAmber, 0.25f), ink(0xffd54f), 9);
  else if (s.drs == Standing::Drs::Open) badge("DRS", ink(kGreen, 0.25f), ink(0x5ef399), 9);
  else ImGui::Dummy({1, 18});
  const std::string speed = s.isPresent ? whole(s.speedKph) : "--";
  centredText(canvas, {at.x + width - 8 - labelWidth(speed, 12) / 2, middle}, speed, 12, ink(kText, fade));
  ImGui::SetCursorPosY(top + kRowHeight + 2);
}

}  // namespace f1::native
