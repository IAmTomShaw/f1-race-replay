#include "weather_icon.hpp"

#include <algorithm>
#include <cmath>

#include "hud_style.hpp"

namespace f1::native {

namespace {

constexpr float kTurn = 2 * float(kPi);

/** Draws in the 64 by 64 units of the web page's icons. */
class IconPen {
 public:
  IconPen(ImDrawList& canvas, ImVec2 origin, float size, double seconds) : canvas_(canvas), origin_(origin), unit_(size / 64), time_(seconds) {}

  void sun(float x, float y, float scale) {
    const float turn = float(std::fmod(time_ / 16, 1)) * kTurn;
    for (int i = 0; i < 8; i++) {
      const float a = turn + float(i) * kTurn / 8, c = std::cos(a) * scale, s = std::sin(a) * scale;
      line(x + c * 10.5f, y + s * 10.5f, x + c * 14, y + s * 14, 2.4f * scale, ink(0xffc531));
    }
    circle(x, y, 7.5f * scale, ink(0xffc531));
  }

  void moon(float x, float y, float scale) {
    // The left edge of a disc, with the bite of a second disc taken out
    constexpr int kSteps = 24;
    for (int i = 0; i <= kSteps; i++) canvas_.PathLineTo(at(x + std::cos(outer(i, kSteps)) * 13 * scale, y + std::sin(outer(i, kSteps)) * 13 * scale));
    for (int i = kSteps; i >= 0; i--) canvas_.PathLineTo(at(x + (10.65f + std::cos(inner(i, kSteps)) * 12) * scale, y + std::sin(inner(i, kSteps)) * 12 * scale));
    canvas_.PathFillConcave(ink(0xe9edf7));
  }

  void star(float x, float y, float radius, float delay) { circle(x, y, radius, ink(0xe9edf7, 0.65f + 0.35f * wave(2.8f, delay))); }

  void cloud(float x, float y, float scale, uint32_t color, float period) {
    const float drift = wave(period * 2, 0) * 1.5f * scale;
    const auto part = [&](float cx, float cy, float r) { circle(x + drift + cx * scale, y + cy * scale, r * scale, ink(color)); };
    part(-10, 2, 8);
    part(0, -4, 11);
    part(11, 2, 8);
    canvas_.AddRectFilled(at(x + drift - 18 * scale, y + 2 * scale), at(x + drift + 19 * scale, y + 10 * scale), ink(color), 4 * scale * unit_);
  }

  void drop(float x, float y, float length, float slant, float period, float delay) {
    const float fall = float(std::fmod(time_ / period + delay, 1));
    const float dx = slant * fall * 8, dy = fall * 8;
    line(x + dx, y + dy, x + dx + slant * length, y + dy + length, 2, ink(0x5cb8ff, 1 - fall * 0.8f));
  }

  void gust(float x, float y, float length, float delay) {
    const float share = float(std::fmod(time_ / 2.2 + delay, 1)), slide = (share - 0.5f) * 10;
    const float opacity = std::clamp(std::min(share, 1 - share) / 0.35f, 0.f, 1.f);
    canvas_.PathLineTo(at(x + slide, y));
    canvas_.PathLineTo(at(x + slide + length, y));
    canvas_.PathBezierCubicCurveTo(at(x + slide + length + 4, y), at(x + slide + length + 6, y - 5), at(x + slide + length + 2, y - 6));
    canvas_.PathStroke(ink(0xb7c4d6, opacity), 0, 2.2f * unit_);
  }

 private:
  static float outer(int i, int steps) { return kTurn / 6 + float(i) / float(steps) * kTurn * 2 / 3; }
  static float inner(int i, int steps) { return kTurn / 2 - 1.217f + float(i) / float(steps) * 2.434f; }
  float wave(float period, float delay) const { return std::sin(float(std::fmod(time_ / period + delay, 1)) * kTurn); }
  ImVec2 at(float x, float y) const { return {origin_.x + x * unit_, origin_.y + y * unit_}; }
  void circle(float x, float y, float radius, ImU32 color) { canvas_.AddCircleFilled(at(x, y), radius * unit_, color); }
  void line(float x1, float y1, float x2, float y2, float width, ImU32 color) { canvas_.AddLine(at(x1, y1), at(x2, y2), color, width * unit_); }

  ImDrawList& canvas_;
  ImVec2 origin_;
  float unit_;
  double time_;
};

void drawSky(IconPen& pen, const Condition& c, bool isRaining) {
  constexpr uint32_t kFront = 0xe4eaf3, kBack = 0x8f9bb0, kDark = 0xa9b3c3;
  const auto light = [&](float x, float y, float scale) { c.isNight ? pen.moon(x, y, scale) : pen.sun(x, y, scale); };
  if (isRaining) {
    pen.cloud(22, 22, 0.7f, kBack, 7);
    pen.cloud(34, 30, 0.95f, kDark, 5);
  } else if (c.sky == "partly_cloudy") {
    light(23, 21, 0.95f);
    pen.cloud(36, 34, 0.85f, kFront, 5);
  } else if (c.sky == "cloudy" || c.sky == "overcast") {
    pen.cloud(24, 24, 0.75f, kBack, 7);
    pen.cloud(37, 34, 0.9f, c.sky == "cloudy" ? kFront : kDark, 5);
  } else {
    const bool isWindy = c.wind != "calm";
    light(32, isWindy ? 24 : 30, isWindy ? 1.1f : 1.25f);
    if (!c.isNight) return;
    pen.star(52, 13, 1.4f, 0);
    pen.star(12, 44, 1.1f, 0.5f);
  }
}

void drawRain(IconPen& pen, const Condition& c) {
  const float slant = c.wind == "calm" ? 0 : -0.45f;
  constexpr std::array<float, 5> kDelays{0.1f, 0.6f, 0.3f, 0.8f, 0.45f};
  if (c.rain == "drizzle") {
    for (int i = 0; i < 3; i++) pen.drop(22 + float(i) * 10, 45, 3, slant, 1.5f, kDelays[size_t(i)]);
  } else {
    for (int i = 0; i < 5; i++) pen.drop(18 + float(i) * 7, 44, 7, slant, 0.8f, kDelays[size_t(i)]);
  }
}

}  // namespace

void drawWeatherIcon(ImDrawList& canvas, ImVec2 topLeft, float size, const Condition& c, double seconds) {
  struct Gust {
    float x, y, length;
  };
  constexpr std::array<Gust, 3> kDry{{{8, 50, 30}, {14, 55, 34}, {6, 60, 24}}}, kWet{{{47, 42, 11}, {50, 48, 10}, {46, 54, 12}}};
  IconPen pen(canvas, topLeft, size, seconds);
  const bool isRaining = c.rain == "drizzle" || c.rain == "rain";
  drawSky(pen, c, isRaining);
  if (isRaining) drawRain(pen, c);
  const int gusts = c.wind == "windy" ? 3 : c.wind == "breezy" ? 2 : 0;
  for (int i = 0; i < gusts; i++) {
    const Gust& g = (isRaining ? kWet : kDry)[size_t(i)];
    pen.gust(g.x, g.y, g.length, float(i) / 3);
  }
}

}  // namespace f1::native
