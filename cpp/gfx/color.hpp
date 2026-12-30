#pragma once
#include <cstdint>
#include <string>

#include "math.hpp"

namespace f1::gfx {

inline double srgbToLinear(double c) { return c < 0.04045 ? c * 0.0773993808 : std::pow(c * 0.9478672986 + 0.0521327014, 2.4); }
inline double linearToSrgb(double c) { return c < 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 0.41666) - 0.055; }

/** Linear light. */
struct Color {
  double r = 1, g = 1, b = 1;
};

inline Color operator*(Color c, double k) { return {c.r * k, c.g * k, c.b * k}; }
inline Color mix(Color a, Color b, double t) { return {lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t)}; }
inline Color fromSrgb(double r, double g, double b) { return {srgbToLinear(r), srgbToLinear(g), srgbToLinear(b)}; }
inline Color toSrgb(Color c) { return {linearToSrgb(c.r), linearToSrgb(c.g), linearToSrgb(c.b)}; }
/** 0xRRGGBB, as written in CSS. */
inline Color hex(uint32_t rgb) {
  return fromSrgb((rgb >> 16 & 255) / 255.0, (rgb >> 8 & 255) / 255.0, (rgb & 255) / 255.0);
}

/** "#rrggbb"; anything else gives the fallback. */
uint32_t parseHexColor(const std::string& text, uint32_t fallback);
/** Shifts hue, saturation and lightness (each 0..1). */
Color offsetHsl(Color color, double hue, double saturation, double lightness);

}  // namespace f1::gfx
