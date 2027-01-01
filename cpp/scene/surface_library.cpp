#include "surface_library.hpp"

#include "random.hpp"
#include "scatter.hpp"
#include "surfaces.hpp"

namespace f1 {

using gfx::Canvas;
using gfx::cssHex;
using gfx::Paint;
using gfx::TextureOptions;
using gfx::TexturePtr;
using gfx::Vec2;

namespace {

constexpr int kAnisotropy = 8;

double distanceToGrid(double v, double spacing) { return std::abs(v - spacing * std::round(v / spacing)); }

}  // namespace

const SurfaceLibrary::Maps& SurfaceLibrary::maps(const std::string& name) {
  const auto known = maps_.find(name);
  if (known != maps_.end()) return known->second;
  const int size = surfaceRecipe(name).size;
  const SurfaceMaps pixels = buildSurface(name, size);
  const TextureOptions plain{.repeatS = true, .repeatT = true, .anisotropy = kAnisotropy};
  TextureOptions coloured = plain;
  coloured.isSrgb = true;
  return maps_[name] = {gfx::imageTexture(pixels.albedo.data(), size, size, coloured), gfx::imageTexture(pixels.normal.data(), size, size, plain),
                        gfx::imageTexture(pixels.orm.data(), size, size, plain)};
}

void SurfaceLibrary::applyAll(gfx::Material& material, const std::string& name) {
  applyDetail(material, name, {1, 1});
  material.map = maps(name).albedo;
}

void SurfaceLibrary::applyDetail(gfx::Material& material, const std::string& name, Vec2 repeat) {
  material.normalMap = maps(name).normal;
  material.orm = maps(name).orm;
  material.normalRepeat = material.ormRepeat = repeat;
}

Vec2 stripRepeat(const std::string& surface, double widthM, double lengthM) {
  const double tile = surfaceRecipe(surface).tileM;
  return {widthM / tile, std::max(1.0, roundHalfUp(lengthM / tile))};
}

std::vector<float> groundUv(const std::string& surface, const std::vector<float>& positions) {
  const double tile = surfaceRecipe(surface).tileM;
  std::vector<float> uv(positions.size() / 3 * 2);
  for (size_t i = 0; i < uv.size() / 2; i++) {
    uv[i * 2] = float(positions[i * 3] / tile);
    uv[i * 2 + 1] = float(positions[i * 3 + 2] / tile);
  }
  return uv;
}

TexturePtr paintAsphalt() {
  Canvas canvas(256, 256);
  canvas.fillRect(0, 0, 256, 256, cssHex(0x232426));
  gfx::Random random(2024);
  for (int i = 0; i < 4500; i++) {
    const double x = random() * 256, y = random() * 256, v = 22 + std::floor(random() * 26);
    canvas.fillRect(x, y, 1.5, 1.5, {v + 5, v + 5, v + 6, 1});
  }
  // A darker groove of rubber down the middle, then the white track-limit lines
  const std::vector<gfx::Stop> groove{{0, {255, 255, 255, 0}}, {0.5, {8, 10, 14, 0.34}}, {1, {255, 255, 255, 0}}};
  canvas.shade([&](double x, double) { return gfx::gradientAt(groove, x / 256); });
  canvas.fillRect(6, 0, 6, 256, cssHex(0xe8ecf2));
  canvas.fillRect(244, 0, 6, 256, cssHex(0xe8ecf2));
  return gfx::canvasTexture(canvas, {.repeatT = true, .anisotropy = kAnisotropy});
}

TexturePtr paintKerb() {
  Canvas canvas(64, 128);
  canvas.fillRect(0, 0, 64, 64, cssHex(0xd91414));
  canvas.fillRect(0, 64, 64, 64, cssHex(0xf2f4f8));
  return gfx::canvasTexture(canvas, {.repeatT = true});
}

TexturePtr paintCheckers() {
  constexpr int kSquare = 16;
  Canvas canvas(128, 32);
  for (int y = 0; y < 2; y++) {
    for (int x = 0; x < 8; x++) canvas.fillRect(x * kSquare, y * kSquare, kSquare, kSquare, cssHex((x + y) % 2 ? 0x111111 : 0xffffff));
  }
  return gfx::canvasTexture(canvas);
}

TexturePtr paintFence() {
  constexpr double kMesh = 8, kWire = 1.65;
  Canvas canvas(64, 64);
  canvas.shade([](double x, double y) {
    const double nearest = std::min(distanceToGrid(x - y, kMesh), distanceToGrid(x + y, kMesh)) / std::sqrt(2.0);
    Paint wire = cssHex(0x53606a);
    wire.a = clamp01(kWire / 2 - nearest + 0.5);
    return wire;
  });
  return gfx::canvasTexture(canvas, {.repeatS = true});
}

TexturePtr paintFacade() {
  Canvas canvas(128, 128);
  canvas.fillRect(0, 0, 128, 128, cssHex(0xeee9df));
  for (int y = 9; y < 119; y += 20) {
    canvas.fillRect(0, y + 12, 128, 2, cssHex(0xc8baa9));
    for (int x = 8; x < 125; x += 24) {
      canvas.fillRect(x, y, 12, 12, cssHex(0x545c62));
      canvas.fillRect(x + 2, y + 1, 4, 9, cssHex(0x899698));
      canvas.fillRect(x - 1, y + 11, 14, 2, cssHex(0xf4e9d7));
    }
  }
  return gfx::canvasTexture(canvas);
}

TexturePtr paintWater() {
  Canvas canvas(128, 128);
  canvas.fillRect(0, 0, 128, 128, cssHex(0xa8cad0));
  for (int i = 0; i < 260; i++) {
    canvas.fillRect(randomAt(i, 1) * 128, randomAt(i, 2) * 128, 3 + randomAt(i, 3) * 13, 0.65, cssHex(i % 3 ? 0xa0c2c9 : 0xb4d2d5));
  }
  return gfx::canvasTexture(canvas, {.repeatS = true, .repeatT = true});
}

TexturePtr paintSign(const std::string& title) {
  constexpr double kCapHeight = 12.4;  // of 17 px bold sans-serif
  Canvas canvas(256, 48);
  canvas.fillRect(0, 0, 256, 48, cssHex(0xf1efe9));
  canvas.fillText(title, 128, 24, kCapHeight, cssHex(0x293647));
  return gfx::canvasTexture(canvas);
}

TexturePtr paintCloud() {
  constexpr int kSize = 128;
  Canvas canvas(kSize, kSize);
  gfx::Random random(7);
  for (int i = 0; i < 14; i++) {
    const double x = kSize * (0.28 + random() * 0.44), y = kSize * (0.36 + random() * 0.28), r = kSize * (0.14 + random() * 0.16);
    canvas.shade([=](double px, double py) { return Paint{255, 255, 255, 0.55 * (1 - clamp01(std::hypot(px - x, py - y) / r))}; });
  }
  return gfx::canvasTexture(canvas);
}

TexturePtr paintContactShadow() {
  constexpr double kWidth = 128, kHeight = 256;
  struct Blob {
    double x, y, rx, ry, alpha;  // fractions of the canvas
  };
  // Floor, front wing and rear wing, then the four tyres
  constexpr Blob kBlobs[] = {{0.5, 0.50, 0.36, 0.36, 0.78},    {0.5, 0.17, 0.38, 0.11, 0.42},   {0.5, 0.84, 0.28, 0.11, 0.48},
                             {0.22, 0.27, 0.13, 0.085, 0.68}, {0.78, 0.27, 0.13, 0.085, 0.68}, {0.21, 0.73, 0.14, 0.095, 0.72},
                             {0.79, 0.73, 0.14, 0.095, 0.72}};
  Canvas canvas{int(kWidth), int(kHeight)};
  for (const Blob& b : kBlobs) {
    const std::vector<gfx::Stop> fade{{0, {4, 6, 10, b.alpha}}, {0.55, {4, 6, 10, b.alpha * 0.62}}, {1, {4, 6, 10, 0}}};
    canvas.shade([&](double x, double y) {
      const double r = std::hypot((x / kWidth - b.x) / b.rx, (y / kHeight - b.y) / b.ry);
      return gfx::gradientAt(fade, clamp01((r - 0.08) / 0.92));
    });
  }
  return gfx::canvasTexture(canvas);
}

}  // namespace f1
