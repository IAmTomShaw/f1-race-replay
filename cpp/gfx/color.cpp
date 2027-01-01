#include "color.hpp"

namespace f1::gfx {
namespace {

struct Hsl {
  double h, s, l;
};

Hsl toHsl(Color c) {
  const double hi = std::max({c.r, c.g, c.b}), lo = std::min({c.r, c.g, c.b});
  const double l = (hi + lo) / 2, d = hi - lo;
  if (d == 0) return {0, 0, l};
  const double s = l <= 0.5 ? d / (hi + lo) : d / (2 - hi - lo);
  double h;
  if (hi == c.r) h = (c.g - c.b) / d + (c.g < c.b ? 6 : 0);
  else if (hi == c.g) h = (c.b - c.r) / d + 2;
  else h = (c.r - c.g) / d + 4;
  return {h / 6, s, l};
}

double channel(double p, double q, double t) {
  t -= std::floor(t);
  if (t < 1.0 / 6) return p + (q - p) * 6 * t;
  if (t < 0.5) return q;
  if (t < 2.0 / 3) return p + (q - p) * 6 * (2.0 / 3 - t);
  return p;
}

}  // namespace

uint32_t parseHexColor(const std::string& text, uint32_t fallback) {
  if (text.size() != 7 || text[0] != '#' || text.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos) return fallback;
  return uint32_t(std::stoul(text.substr(1), nullptr, 16));
}

Color offsetHsl(Color color, double hue, double saturation, double lightness) {
  const Hsl base = toHsl(color);
  const double h = base.h + hue, s = clamp01(base.s + saturation), l = clamp01(base.l + lightness);
  if (s == 0) return {l, l, l};
  const double q = l <= 0.5 ? l * (1 + s) : l + s - l * s;
  const double p = 2 * l - q;
  return {channel(p, q, h + 1.0 / 3), channel(p, q, h), channel(p, q, h - 1.0 / 3)};
}

}  // namespace f1::gfx
