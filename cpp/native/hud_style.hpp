#pragma once
#include <imgui.h>

#include <string>
#include <string_view>

namespace f1::native {

inline constexpr float kEdge = 12, kBarHeight = 56, kColumnTop = 78, kColumnBottom = 76;

/** 0xRRGGBB and an opacity, as a colour for draw lists. */
constexpr ImU32 ink(uint32_t rgb, float opacity = 1) { return IM_COL32(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255, int(opacity * 255 + 0.5f)); }
inline ImVec4 tint(uint32_t rgb, float opacity = 1) { return ImGui::ColorConvertU32ToFloat4(ink(rgb, opacity)); }

inline constexpr uint32_t kRed = 0xe10600, kCyan = 0x00e5ff, kGreen = 0x2ecc71, kAmber = 0xffb300, kText = 0xf3f5f9, kMuted = 0x939db2;

/** Panel colours, rounded corners and the system's own typeface. */
void applyTheme();

/** Text in another size or colour. Never treats the text as a format. */
void label(std::string_view text, float size = 12, ImU32 color = ink(kText));
float labelWidth(std::string_view text, float size);
/** The text, or as much of its start as fits, ending in "...". */
std::string shortened(const std::string& text, float size, float width);
/** Text in the middle of a box, on any draw list. */
void centredText(ImDrawList& canvas, ImVec2 centre, std::string_view text, float size, ImU32 color);

/** A panel at a fixed place. Always pair with endPanel(). */
void beginPanel(const char* name, ImVec2 position, ImVec2 size, ImGuiWindowFlags flags = 0);
void endPanel();

/** A button with an "on" look. */
bool chip(const std::string& text, bool isOn, uint32_t accent, const char* hint = nullptr, ImVec2 size = {0, 0});
/** A small coloured label, vertically centred on a line of the given height. */
void badge(std::string_view text, ImU32 background, ImU32 color, float size = 10, float lineHeight = 18);
/** The round tyre mark: S, M, H, I or W in its colour. */
void tyreMark(int tyre, float diameter = 18);
void bar(float width, float height, float share, ImU32 from, ImU32 to);
/** A name, a bar and a value on one line. */
struct Meter {
  std::string_view name, value;
  float nameWidth, width, height, share;
  ImU32 from, to;
};
void drawMeter(const Meter& meter);
/** Slimmer sliders than the default, until the matching pop. */
void pushSlimSliders();
void popSlimSliders();
/** Moves to the next line when a widget of this width does not fit on this one. */
void flow(float width);

}  // namespace f1::native
