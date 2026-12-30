#include "hud_style.hpp"

#include <algorithm>
#include <array>
#include <filesystem>

namespace f1::native {

namespace {

constexpr std::array kFonts{"/System/Library/Fonts/SFNS.ttf", "/System/Library/Fonts/Helvetica.ttc", "C:\\Windows\\Fonts\\segoeui.ttf",
                            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf"};

struct TyreLook {
  const char* letter;
  uint32_t color;
};
constexpr std::array<TyreLook, 5> kTyres{{{"S", 0xff3b30}, {"M", 0xffd60a}, {"H", 0xf2f2f7}, {"I", 0x30d158}, {"W", 0x0a84ff}}};

void loadFont() {
  ImFontAtlas& fonts = *ImGui::GetIO().Fonts;
  for (const char* path : kFonts) {
    std::error_code ignored;
    if (std::filesystem::exists(path, ignored) && fonts.AddFontFromFileTTF(path, 13)) return;
  }
  fonts.AddFontDefault();
}

}  // namespace

void applyTheme() {
  loadFont();
  ImGui::StyleColorsDark();
  ImGuiStyle& style = ImGui::GetStyle();
  style.WindowRounding = 12;
  style.ChildRounding = 12;
  style.FrameRounding = style.GrabRounding = style.PopupRounding = 6;
  style.WindowBorderSize = style.FrameBorderSize = 1;
  style.WindowPadding = {12, 10};
  style.FramePadding = {8, 4};
  style.ItemSpacing = {6, 6};
  style.GrabMinSize = 12;
  style.ScrollbarSize = 8;
  style.Colors[ImGuiCol_Text] = tint(kText);
  style.Colors[ImGuiCol_TextDisabled] = tint(kMuted);
  style.Colors[ImGuiCol_WindowBg] = tint(0x0d111a, 0.86f);
  style.Colors[ImGuiCol_ChildBg] = tint(0x0d111a, 0.86f);
  style.Colors[ImGuiCol_PopupBg] = tint(0x0d111a, 0.97f);
  style.Colors[ImGuiCol_Border] = tint(0xffffff, 0.12f);
  style.Colors[ImGuiCol_FrameBg] = tint(0xffffff, 0.07f);
  style.Colors[ImGuiCol_FrameBgHovered] = tint(0xffffff, 0.13f);
  style.Colors[ImGuiCol_FrameBgActive] = tint(0xffffff, 0.18f);
  style.Colors[ImGuiCol_Button] = tint(0xffffff, 0.07f);
  style.Colors[ImGuiCol_ButtonHovered] = tint(0xffffff, 0.16f);
  style.Colors[ImGuiCol_ButtonActive] = tint(0xffffff, 0.24f);
  style.Colors[ImGuiCol_SliderGrab] = style.Colors[ImGuiCol_SliderGrabActive] = tint(kRed);
  style.Colors[ImGuiCol_Header] = tint(kRed, 0.35f);
  style.Colors[ImGuiCol_HeaderHovered] = tint(kRed, 0.5f);
  style.Colors[ImGuiCol_HeaderActive] = tint(kRed, 0.65f);
  style.Colors[ImGuiCol_ModalWindowDimBg] = tint(0x000000, 0.55f);
  style.Colors[ImGuiCol_NavCursor] = tint(kCyan);
}

void label(std::string_view text, float size, ImU32 color) {
  ImGui::PushFont(nullptr, size);
  ImGui::PushStyleColor(ImGuiCol_Text, color);
  ImGui::TextUnformatted(text.data(), text.data() + text.size());
  ImGui::PopStyleColor();
  ImGui::PopFont();
}

float labelWidth(std::string_view text, float size) { return ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0, text.data(), text.data() + text.size()).x; }

std::string shortened(const std::string& text, float size, float width) {
  if (labelWidth(text, size) <= width) return text;
  size_t length = text.size();
  const auto isInsideCharacter = [&](size_t at) { return (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80; };
  while (length > 0 && (isInsideCharacter(length) || labelWidth(text.substr(0, length) + "...", size) > width)) length--;
  return text.substr(0, length) + "...";
}

void centredText(ImDrawList& canvas, ImVec2 centre, std::string_view text, float size, ImU32 color) {
  canvas.AddText(ImGui::GetFont(), size, {std::round(centre.x - labelWidth(text, size) / 2), std::round(centre.y - size / 2)}, color, text.data(), text.data() + text.size());
}

void beginPanel(const char* name, ImVec2 position, ImVec2 size, ImGuiWindowFlags flags) {
  ImGui::SetNextWindowPos(position);
  ImGui::SetNextWindowSize(size);
  ImGui::Begin(name, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus | flags);
}

void endPanel() { ImGui::End(); }

bool chip(const std::string& text, bool isOn, uint32_t accent, const char* hint, ImVec2 size) {
  if (isOn) {
    ImGui::PushStyleColor(ImGuiCol_Button, tint(accent, 0.22f));
    ImGui::PushStyleColor(ImGuiCol_Border, tint(accent, 0.6f));
  }
  ImGui::PushFont(nullptr, 11);
  const bool isPressed = ImGui::Button(text.c_str(), size);
  ImGui::PopFont();
  if (isOn) ImGui::PopStyleColor(2);
  if (hint) ImGui::SetItemTooltip("%s", hint);
  return isPressed;
}

void badge(std::string_view text, ImU32 background, ImU32 color, float size, float lineHeight) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float width = labelWidth(text, size) + 10, height = size + 5, top = at.y + (lineHeight - height) / 2;
  ImDrawList& canvas = *ImGui::GetWindowDrawList();
  canvas.AddRectFilled({at.x, top}, {at.x + width, top + height}, background, 4);
  centredText(canvas, {at.x + width / 2, top + height / 2}, text, size, color);
  ImGui::Dummy({width, lineHeight});
}

void tyreMark(int tyre, float diameter) {
  const bool isKnown = tyre >= 0 && tyre < int(kTyres.size());
  const TyreLook look = isKnown ? kTyres[size_t(tyre)] : TyreLook{"?", 0x999999};
  const ImVec2 at = ImGui::GetCursorScreenPos(), centre{at.x + diameter / 2, at.y + diameter / 2};
  ImDrawList& canvas = *ImGui::GetWindowDrawList();
  canvas.AddCircleFilled(centre, diameter / 2, ink(0x14181f));
  canvas.AddCircle(centre, diameter / 2 - 1, ink(look.color), 0, 2);
  centredText(canvas, centre, look.letter, diameter * 0.56f, ink(0xffffff));
  ImGui::Dummy({diameter, diameter});
}

void bar(float width, float height, float share, ImU32 from, ImU32 to) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImDrawList& canvas = *ImGui::GetWindowDrawList();
  canvas.AddRectFilled(at, {at.x + width, at.y + height}, ink(0xffffff, 0.1f), height / 2);
  const float filled = width * std::clamp(share, 0.f, 1.f);
  if (filled > 0) canvas.AddRectFilledMultiColor(at, {at.x + filled, at.y + height}, from, to, to, from);
  ImGui::Dummy({width, height});
}

void drawMeter(const Meter& m) {
  constexpr float kLine = 13, kText10 = 10;
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImDrawList& canvas = *ImGui::GetWindowDrawList();
  const float textTop = at.y + (kLine - kText10) / 2 - 1, valueWidth = m.value.empty() ? 0 : 36.f;
  canvas.AddText(ImGui::GetFont(), kText10, {at.x, textTop}, ink(kMuted), m.name.data(), m.name.data() + m.name.size());
  ImGui::SetCursorScreenPos({at.x + m.nameWidth, at.y + (kLine - m.height) / 2});
  bar(m.width, m.height, m.share, m.from, m.to);
  if (!m.value.empty()) canvas.AddText(ImGui::GetFont(), kText10, {at.x + m.nameWidth + m.width + 6, textTop}, ink(kText), m.value.data(), m.value.data() + m.value.size());
  ImGui::SetCursorScreenPos(at);
  ImGui::Dummy({m.nameWidth + m.width + valueWidth, kLine});
}

void pushSlimSliders() { ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {8, 0}); }
void popSlimSliders() { ImGui::PopStyleVar(); }

void flow(float width) {
  ImGui::SameLine();
  if (ImGui::GetContentRegionAvail().x < width) ImGui::NewLine();
}

}  // namespace f1::native
