// The bar with the race pickers at the top, and the one with the timeline at the bottom.
#include "hud.hpp"
#include "hud_style.hpp"

namespace f1::native {

namespace {

struct FlagLook {
  const char* text;
  uint32_t glow, color;
};

FlagLook lookOf(Flag flag) {
  switch (flag) {
    case Flag::Yellow: return {"YELLOW FLAG", 0xffd600, 0xffe047};
    case Flag::Red: return {"RED FLAG", kRed, 0xff6b6b};
    case Flag::SafetyCar: return {"SAFETY CAR", 0xff9800, 0xffb74d};
    case Flag::VirtualSafetyCar: return {"VIRTUAL SC", 0xff9800, 0xffb74d};
    case Flag::Green: break;
  }
  return {"GREEN FLAG", kGreen, 0x5ef399};
}

uint32_t markerColor(const std::string& type) {
  if (type == "safety_car") return 0xff9800;
  if (type == "vsc") return 0xffb74d;
  if (type == "yellow_flag") return 0xffd600;
  if (type == "red_flag") return kRed;
  return type == "dnf" ? 0x90a4ae : 0xffffff;
}

enum class Icon { Play, Pause, Restart, Back, Forward };

void triangle(ImDrawList& canvas, ImVec2 c, float r, ImU32 color) { canvas.AddTriangleFilled({c.x - r * 0.7f, c.y - r}, {c.x + r, c.y}, {c.x - r * 0.7f, c.y + r}, color); }

void drawIcon(ImDrawList& canvas, ImVec2 c, Icon icon) {
  const ImU32 color = ink(kText);
  const auto block = [&](float x, float width, float half) { canvas.AddRectFilled({c.x + x, c.y - half}, {c.x + x + width, c.y + half}, color); };
  if (icon == Icon::Play) return triangle(canvas, c, 7, color);
  if (icon == Icon::Pause) return block(-6, 4, 7), block(2, 4, 7);
  const float r = icon == Icon::Forward ? 5.f : -5.f;
  triangle(canvas, {c.x - 4, c.y}, r, color);
  triangle(canvas, {c.x + 4, c.y}, r, color);
  if (icon == Icon::Restart) block(-11, 2, 5);
}

bool iconButton(const char* id, Icon icon, const char* hint, bool isMain = false) {
  if (isMain) ImGui::PushStyleColor(ImGuiCol_Button, tint(kRed));
  const bool isPressed = ImGui::Button(id, {isMain ? 40.f : 34.f, 32});
  if (isMain) ImGui::PopStyleColor();
  const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
  drawIcon(*ImGui::GetWindowDrawList(), {(a.x + b.x) / 2, (a.y + b.y) / 2}, icon);
  ImGui::SetItemTooltip("%s", hint);
  return isPressed;
}

void drawSpeaker(ImDrawList& canvas, ImVec2 c, bool isOn, double volume) {
  const ImU32 color = ink(isOn ? kText : kMuted);
  canvas.AddRectFilled({c.x - 9, c.y - 3}, {c.x - 4, c.y + 3}, color);
  canvas.AddTriangleFilled({c.x - 7, c.y}, {c.x, c.y - 7}, {c.x, c.y + 7}, color);
  if (!isOn || volume <= 0) {
    canvas.AddLine({c.x + 3, c.y - 3}, {c.x + 9, c.y + 3}, color, 1.6f);
    canvas.AddLine({c.x + 9, c.y - 3}, {c.x + 3, c.y + 3}, color, 1.6f);
    return;
  }
  constexpr double kLowVolume = 40;
  for (int i = 0; i < (volume < kLowVolume ? 1 : 2); i++) {
    canvas.PathArcTo({c.x + 1, c.y}, 5 + float(i) * 4, -0.75f, 0.75f);
    canvas.PathStroke(color, 0, 1.6f);
  }
}

}  // namespace

void Hud::drawTopBar(App& app) {
  beginPanel("Top bar", {kEdge, 10}, {ImGui::GetIO().DisplaySize.x - 2 * kEdge, kBarHeight}, ImGuiWindowFlags_NoScrollWithMouse);
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImGui::GetWindowDrawList()->AddRectFilled({at.x, at.y}, {at.x + 4, at.y + 34}, ink(kRed), 2);
  ImGui::SetCursorPos({26, 10});
  ImGui::BeginGroup();
  label("F1 3D RACE REPLAY", 14);
  const std::string& title = app.title;
  constexpr float kTitleWidth = 260;
  label(shortened(title, 11, kTitleWidth), 11, ink(kMuted));
  if (labelWidth(title, 11) > kTitleWidth) ImGui::SetItemTooltip("%s", title.c_str());
  ImGui::EndGroup();
  drawPickers(app);
  drawStatus(app);
  endPanel();
}

void Hud::drawPickers(App& app) {
  RacePicker& picker = app.picker;
  ImGui::SetCursorPos({310, 14});
  ImGui::SetNextItemWidth(72);
  const bool isYearOpen = ImGui::BeginCombo("##year", picker.year ? std::to_string(picker.year).c_str() : "Year");
  mark("year");
  if (isYearOpen) {
    for (const int year : picker.years) {
      if (ImGui::Selectable(std::to_string(year).c_str(), year == picker.year)) app.chooseYear(year);
      mark("year " + std::to_string(year));
    }
    ImGui::EndCombo();
  }

  const auto nameOf = [](const RaceEvent& e) { return "R" + std::to_string(e.round) + " — " + e.name + " (" + e.country + ")" + (e.isUpcoming ? " · upcoming" : ""); };
  const auto chosen = std::find_if(picker.events.begin(), picker.events.end(), [&](const RaceEvent& e) { return e.round == picker.round; });
  ImGui::SameLine();
  ImGui::SetNextItemWidth(clamp(ImGui::GetIO().DisplaySize.x - 1010, 120, 300));
  const bool isEventOpen = ImGui::BeginCombo("##event", chosen == picker.events.end() ? picker.note.c_str() : nameOf(*chosen).c_str(), ImGuiComboFlags_HeightLarge);
  mark("event");
  if (isEventOpen) {
    for (const RaceEvent& e : picker.events) {
      if (ImGui::Selectable(nameOf(e).c_str(), e.round == picker.round, e.isUpcoming ? ImGuiSelectableFlags_Disabled : 0)) picker.round = e.round;
      mark("round " + std::to_string(e.round));
    }
    ImGui::EndCombo();
  }

  ImGui::SameLine();
  ImGui::SetNextItemWidth(78);
  const bool isTypeOpen = ImGui::BeginCombo("##session", picker.sessionType == "S" ? "Sprint" : "Race");
  mark("session");
  if (isTypeOpen) {
    if (ImGui::Selectable("Race", picker.sessionType == "R")) picker.sessionType = "R";
    if (ImGui::Selectable("Sprint", picker.sessionType == "S")) picker.sessionType = "S";
    mark("sprint");
    ImGui::EndCombo();
  }

  ImGui::BeginDisabled(app.isLoading());
  ImGui::SameLine();
  ImGui::PushStyleColor(ImGuiCol_Button, tint(kRed));
  if (ImGui::Button("Load 3D Replay")) app.loadChosen();
  ImGui::PopStyleColor();
  mark("load");
  ImGui::SetItemTooltip("Load real FastF1 3D telemetry");
  ImGui::SameLine();
  if (ImGui::Button("Demo Track")) app.loadDemo();
  mark("demo");
  ImGui::SetItemTooltip("Switch to the instant 3D showcase circuit");
  if (!picker.circuits.empty()) {
    ImGui::SameLine(0, 2);
    if (ImGui::ArrowButton("##circuits", ImGuiDir_Down)) ImGui::OpenPopup("Circuit simulations");
    mark("circuits");
    ImGui::SetItemTooltip("Simulate a circuit");
    ImGui::SetNextWindowSizeConstraints({170, 0}, {350, 360});
    if (ImGui::BeginPopup("Circuit simulations")) {
      for (const auto& id : picker.circuits) {
        std::string label = id;
        std::replace(label.begin(), label.end(), '_', ' ');
        if (ImGui::Selectable(label.c_str())) app.loadCircuit(id);
      }
      ImGui::EndPopup();
    }
  }
  ImGui::EndDisabled();
}

void Hud::drawStatus(App& app) {
  const float right = ImGui::GetWindowWidth() - 12;
  const std::string account = app.account.isReady ? "F1TV Ready" : "F1TV Sign-in";
  const float buttonWidth = labelWidth(account, 13) + 18;
  ImGui::SetCursorPos({right - buttonWidth, 14});
  if (chip(account + "##account", !app.account.isReady, kAmber, "F1TV / FastF1 Authentication Status", {buttonWidth, 27})) {
    isSignInOpen_ = true;
    app.signInProblem.clear();
  }
  mark("account");
  if (!app.replay()) return;

  const RaceMoment& now = app.moment();
  ImGui::SetCursorPos({right - buttonWidth - 100, 9});
  ImGui::BeginGroup();
  label("LAP " + std::to_string(now.leaderLap) + " / " + std::to_string(app.replay()->session.totalLaps), 11, ink(kMuted));
  label(formatRaceClock(now.timeS), 15);
  ImGui::EndGroup();
  const FlagLook flag = lookOf(now.flag);
  ImGui::SetCursorPos({right - buttonWidth - 100 - labelWidth(flag.text, 11) - 22, 14});
  badge(flag.text, ink(flag.glow, 0.25f), ink(flag.color), 11, 27);
}

void Hud::drawTransport(App& app) {
  const ImVec2 screen = ImGui::GetIO().DisplaySize;
  beginPanel("Transport", {kEdge, screen.y - 10 - kBarHeight}, {screen.x - 2 * kEdge, kBarHeight}, ImGuiWindowFlags_NoScrollWithMouse);
  ImGui::SetCursorPosY(12);
  if (iconButton("##restart", Icon::Restart, "Restart (R)")) app.restart();
  mark("restart");
  ImGui::SameLine();
  if (iconButton("##back", Icon::Back, "Back 5s (Left arrow)")) app.skip(-Replay::kSkipS);
  mark("back");
  ImGui::SameLine();
  if (iconButton("##play", app.replay() && app.replay()->isPlaying ? Icon::Pause : Icon::Play, "Play / Pause (Space)", true)) app.togglePlay();
  mark("play");
  ImGui::SameLine();
  if (iconButton("##forward", Icon::Forward, "Forward 5s (Right arrow)")) app.skip(Replay::kSkipS);
  mark("forward");
  for (const double speed : {0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0}) {
    ImGui::SameLine(0, speed < 1 ? 12 : 3);
    const std::string text = speed < 1 ? "0.5x" : std::to_string(int(speed)) + "x";
    if (chip(text, app.replay() && app.replay()->speed == speed, kCyan, nullptr, {36, 32}) && app.replay()) app.replay()->speed = speed;
    mark("speed " + text);
  }
  ImGui::SameLine(0, 16);
  constexpr float kVolumeWidth = 200;
  drawTimeline(app, ImGui::GetContentRegionAvail().x - kVolumeWidth);
  ImGui::SameLine(0, 14);
  drawVolume(app);
  endPanel();
}

void Hud::drawTimeline(App& app, float width) {
  Replay* replay = app.replay();
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImDrawList& canvas = *ImGui::GetWindowDrawList();
  float share = replay ? float(replay->progress()) : 0;
  ImGui::SetCursorPosY(18);
  ImGui::SetNextItemWidth(width);
  ImGui::BeginDisabled(!replay);
  const bool isMoved = ImGui::SliderFloat("##timeline", &share, 0, 1, "", ImGuiSliderFlags_NoInput);
  ImGui::EndDisabled();
  mark("timeline");
  if (!replay) return;
  replay->isScrubbing = ImGui::IsItemActive();
  if (isMoved) app.seek(share);
  const double total = std::max(1, replay->session.format.numFrames);
  for (const ReplayEvent& e : replay->session.events) {
    const float x = at.x + width * float(clamp(e.frame / total, 0, 0.995));
    const float length = width * float(e.endFrame > e.frame ? std::max(0.004, (e.endFrame - e.frame) / total) : 0.004);
    canvas.AddRectFilled({x, at.y}, {std::min(x + length, at.x + width), at.y + 4}, ink(markerColor(e.type)), 1);
  }
}

void Hud::drawVolume(App& app) {
  const bool isOn = app.audio().isEnabled();
  ImGui::SetCursorPosY(12);
  if (ImGui::Button("##sound", {34, 32})) app.setSoundEnabled(!isOn);
  mark("sound");
  ImGui::SetItemTooltip("%s", isOn ? "Turn sound off (M)" : "Turn sound on (M)");
  const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
  drawSpeaker(*ImGui::GetWindowDrawList(), {(a.x + b.x) / 2, (a.y + b.y) / 2}, isOn, app.volume);
  ImGui::SameLine();
  ImGui::SetCursorPosY(18);
  ImGui::SetNextItemWidth(100);
  float volume = float(app.volume);
  if (ImGui::SliderFloat("##volume", &volume, 0, 100, "", ImGuiSliderFlags_NoInput)) app.setVolume(std::round(volume), false);
  mark("volume");
  if (ImGui::IsItemDeactivatedAfterEdit()) app.setVolume(app.volume, true);
  ImGui::SameLine();
  ImGui::SetCursorPosY(20);
  label(std::to_string(int(app.volume)) + "%", 12, ink(isOn ? kText : kMuted));
}

}  // namespace f1::native
