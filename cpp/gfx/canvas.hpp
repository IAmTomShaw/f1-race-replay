#pragma once
#include <functional>
#include <string>
#include <vector>

#include "surfaces.hpp"

namespace f1::gfx {

/** sRGB colour, each channel 0..255, and opacity 0..1. */
struct Paint {
  double r = 0, g = 0, b = 0, a = 1;
};

inline Paint cssHex(uint32_t rgb) { return {double(rgb >> 16 & 255), double(rgb >> 8 & 255), double(rgb & 255), 1}; }

struct Stop {
  double at;
  Paint paint;
};

/** Colour at t along a gradient. */
Paint gradientAt(const std::vector<Stop>& stops, double t);

/** Paints small textures in software. The origin is the top left corner, y points down. */
class Canvas {
 public:
  Canvas(int width, int height);

  /** Edges that fall between pixels are blended. */
  void fillRect(double x, double y, double w, double h, Paint paint);
  /** Paints every pixel with what `shade` returns for its centre. */
  void shade(const std::function<Paint(double x, double y)>& shade);
  /** Capital letters and spaces, centred on (x, y). */
  void fillText(const std::string& text, double x, double y, double height, Paint paint);

  /** RGBA rows, bottom row first, as OpenGL expects. */
  Bytes pixels() const;

  const int width, height;

 private:
  void blend(int x, int y, Paint paint, double coverage);
  std::vector<Paint> data_;  // premultiplied
};

}  // namespace f1::gfx
