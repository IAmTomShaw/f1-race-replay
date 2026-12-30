#include "canvas.hpp"

#include <map>

#include "linalg.hpp"

namespace f1::gfx {
namespace {

using Stroke = std::vector<Vec2>;

/** Letters as pen strokes in a box 1 high and `width` wide. Only those the signs need. */
struct Glyph {
  double width;
  std::vector<Stroke> strokes;
};

const std::map<char, Glyph>& glyphs() {
  static const std::map<char, Glyph> table{
      {' ', {0.3, {}}},
      {'0', {0.6, {{{0.12, 0}, {0.48, 0}, {0.6, 0.12}, {0.6, 0.88}, {0.48, 1}, {0.12, 1}, {0, 0.88}, {0, 0.12}, {0.12, 0}}}}},
      {'1', {0.3, {{{0, 0.21}, {0.3, 0}, {0.3, 1}}}}},
      {'2', {0.6, {{{0, 0.14}, {0.12, 0}, {0.48, 0}, {0.6, 0.12}, {0.6, 0.39}, {0, 0.87}, {0, 1}, {0.6, 1}}}}},
      {'3', {0.6, {{{0, 0}, {0.5, 0}, {0.6, 0.1}, {0.6, 0.39}, {0.48, 0.5}, {0.6, 0.61}, {0.6, 0.9}, {0.5, 1}, {0, 1}}, {{0.2, 0.5}, {0.48, 0.5}}}}},
      {'4', {0.6, {{{0.4, 0}, {0, 0.58}, {0, 0.65}, {0.6, 0.65}}, {{0.5, 0.3}, {0.5, 1}}}}},
      {'5', {0.6, {{{0.6, 0}, {0, 0}, {0, 0.45}, {0.48, 0.45}, {0.6, 0.57}, {0.6, 0.88}, {0.48, 1}, {0, 1}}}}},
      {'6', {0.6, {{{0.54, 0}, {0.2, 0}, {0, 0.22}, {0, 0.89}, {0.11, 1}, {0.49, 1}, {0.6, 0.89}, {0.6, 0.56}, {0.49, 0.45}, {0, 0.45}}}}},
      {'7', {0.6, {{{0, 0}, {0.6, 0}, {0.6, 0.12}, {0.16, 1}}}}},
      {'8', {0.6, {{{0.12, 0.5}, {0, 0.39}, {0, 0.11}, {0.11, 0}, {0.49, 0}, {0.6, 0.11}, {0.6, 0.39}, {0.48, 0.5}, {0.12, 0.5}, {0, 0.61}, {0, 0.89}, {0.11, 1}, {0.49, 1}, {0.6, 0.89}, {0.6, 0.61}, {0.48, 0.5}}}}},
      {'9', {0.6, {{{0.6, 0.55}, {0.11, 0.55}, {0, 0.44}, {0, 0.11}, {0.11, 0}, {0.49, 0}, {0.6, 0.11}, {0.6, 0.83}, {0.43, 1}, {0.08, 1}}}}},
      {'A', {0.72, {{{0, 1}, {0.36, 0}, {0.72, 1}}, {{0.13, 0.66}, {0.59, 0.66}}}}},
      {'C', {0.66, {{{0.66, 0.2}, {0.5, 0.02}, {0.24, 0.02}, {0.05, 0.22}, {0, 0.5}, {0.05, 0.78}, {0.24, 0.98}, {0.5, 0.98}, {0.66, 0.8}}}}},
      {'E', {0.52, {{{0.52, 0}, {0, 0}, {0, 1}, {0.52, 1}}, {{0, 0.48}, {0.46, 0.48}}}}},
      {'F', {0.5, {{{0.5, 0}, {0, 0}, {0, 1}}, {{0, 0.48}, {0.44, 0.48}}}}},
      {'H', {0.6, {{{0, 0}, {0, 1}}, {{0.6, 0}, {0.6, 1}}, {{0, 0.48}, {0.6, 0.48}}}}},
      {'I', {0.02, {{{0.01, 0}, {0.01, 1}}}}},
      {'L', {0.48, {{{0, 0}, {0, 1}, {0.48, 1}}}}},
      {'M', {0.74, {{{0, 1}, {0, 0}, {0.37, 0.8}, {0.74, 0}, {0.74, 1}}}}},
      {'N', {0.6, {{{0, 1}, {0, 0}, {0.6, 1}, {0.6, 0}}}}},
      {'O', {0.74, {{{0.37, 0.02}, {0.13, 0.12}, {0, 0.5}, {0.13, 0.88}, {0.37, 0.98}, {0.61, 0.88}, {0.74, 0.5}, {0.61, 0.12}, {0.37, 0.02}}}}},
      {'P', {0.55, {{{0, 1}, {0, 0}, {0.36, 0}, {0.55, 0.14}, {0.55, 0.4}, {0.36, 0.54}, {0, 0.54}}}}},
      {'R', {0.6, {{{0, 1}, {0, 0}, {0.38, 0}, {0.56, 0.14}, {0.56, 0.36}, {0.38, 0.5}, {0, 0.5}}, {{0.34, 0.5}, {0.6, 1}}}}},
      {'S', {0.56, {{{0.54, 0.18}, {0.38, 0.02}, {0.16, 0.02}, {0.02, 0.2}, {0.12, 0.42}, {0.44, 0.56}, {0.56, 0.76}, {0.42, 0.97}, {0.16, 0.98}, {0, 0.8}}}}},
      {'T', {0.58, {{{0, 0}, {0.58, 0}}, {{0.29, 0}, {0.29, 1}}}}},
      {'W', {0.98, {{{0, 0}, {0.24, 1}, {0.49, 0.1}, {0.74, 1}, {0.98, 0}}}}},
      {'Y', {0.64, {{{0, 0}, {0.32, 0.5}, {0.64, 0}}, {{0.32, 0.5}, {0.32, 1}}}}},
  };
  return table;
}

double distanceToSegment(Vec2 p, Vec2 a, Vec2 b) {
  const double dx = b.x - a.x, dy = b.y - a.y;
  const double t = clamp01(((p.x - a.x) * dx + (p.y - a.y) * dy) / std::max(1e-9, dx * dx + dy * dy));
  return std::hypot(p.x - a.x - dx * t, p.y - a.y - dy * t);
}

double overlap(double lo, double hi, int pixel) { return std::max(0.0, std::min(hi, pixel + 1.0) - std::max(lo, double(pixel))); }

}  // namespace

Paint gradientAt(const std::vector<Stop>& stops, double t) {
  if (t <= stops.front().at) return stops.front().paint;
  for (size_t i = 1; i < stops.size(); i++) {
    if (t > stops[i].at) continue;
    const Paint &a = stops[i - 1].paint, &b = stops[i].paint;
    const double k = (t - stops[i - 1].at) / (stops[i].at - stops[i - 1].at);
    return {lerp(a.r, b.r, k), lerp(a.g, b.g, k), lerp(a.b, b.b, k), lerp(a.a, b.a, k)};
  }
  return stops.back().paint;
}

Canvas::Canvas(int w, int h) : width(w), height(h), data_(size_t(w) * h, Paint{0, 0, 0, 0}) {}

void Canvas::blend(int x, int y, Paint paint, double coverage) {
  Paint& under = data_[size_t(y) * width + x];
  const double a = paint.a * coverage;
  under = {paint.r * a + under.r * (1 - a), paint.g * a + under.g * (1 - a), paint.b * a + under.b * (1 - a), a + under.a * (1 - a)};
}

void Canvas::fillRect(double x, double y, double w, double h, Paint paint) {
  const int x1 = std::min(width - 1, int(std::floor(x + w))), y1 = std::min(height - 1, int(std::floor(y + h)));
  for (int py = std::max(0, int(std::floor(y))); py <= y1; py++) {
    const double down = overlap(y, y + h, py);
    for (int px = std::max(0, int(std::floor(x))); px <= x1; px++) {
      const double coverage = down * overlap(x, x + w, px);
      if (coverage > 0) blend(px, py, paint, coverage);
    }
  }
}

void Canvas::shade(const std::function<Paint(double, double)>& shade) {
  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++) blend(x, y, shade(x + 0.5, y + 0.5), 1);
  }
}

void Canvas::fillText(const std::string& text, double cx, double cy, double size, Paint paint) {
  constexpr double kGap = 0.24, kPenWidth = 0.19;
  double total = -kGap;
  for (const char c : text) total += glyphs().at(c).width + kGap;
  std::vector<Stroke> strokes;
  double left = cx - total * size / 2;
  for (const char c : text) {
    const Glyph& glyph = glyphs().at(c);
    for (const Stroke& stroke : glyph.strokes) {
      Stroke placed;
      for (const Vec2 p : stroke) placed.push_back({left + p.x * size, cy + (p.y - 0.5) * size});
      strokes.push_back(placed);
    }
    left += (glyph.width + kGap) * size;
  }
  shade([&](double x, double y) {
    double nearest = 1e9;
    for (const Stroke& s : strokes) {
      for (size_t i = 1; i < s.size(); i++) nearest = std::min(nearest, distanceToSegment({x, y}, s[i - 1], s[i]));
    }
    return Paint{paint.r, paint.g, paint.b, paint.a * clamp01(kPenWidth * size / 2 - nearest + 0.5)};
  });
}

Bytes Canvas::pixels() const {
  Bytes out(data_.size() * 4);
  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++) {
      const Paint& p = data_[size_t(height - 1 - y) * width + x];
      uint8_t* texel = &out[(size_t(y) * width + x) * 4];
      const double k = p.a > 0 ? 1 / p.a : 0;
      texel[0] = uint8_t(clamp(roundHalfUp(p.r * k), 0, 255));
      texel[1] = uint8_t(clamp(roundHalfUp(p.g * k), 0, 255));
      texel[2] = uint8_t(clamp(roundHalfUp(p.b * k), 0, 255));
      texel[3] = uint8_t(roundHalfUp(p.a * 255));
    }
  }
  return out;
}

}  // namespace f1::gfx
