#include <array>

#include "math.hpp"
#include "surfaces.hpp"

namespace f1 {
namespace {

constexpr int kAoDirections = 8;
constexpr std::array<int, 4> kAoSteps{1, 2, 4, 7};

double scramble(uint32_t h) {
  h = (h ^ (h >> 13)) * 1103515245u;
  h = (h ^ (h >> 16)) * 2246822519u;
  return (h ^ (h >> 15)) / 4294967296.0;
}

double hash2(int x, int y, int seed) {
  return scramble((uint32_t(x) * 374761393u) ^ (uint32_t(y) * 668265263u) ^ (uint32_t(seed) * 1274126177u));
}

double hash3(int x, int y, int z, int seed) {
  return scramble((uint32_t(x) * 374761393u) ^ (uint32_t(y) * 668265263u) ^ (uint32_t(z) * 2147483647u) ^
                  (uint32_t(seed) * 1274126177u));
}

double ease(double t) { return t * t * (3 - 2 * t); }

double valueNoise(double x, double y, int period, int seed) {
  const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
  const double u = ease(x - x0), v = ease(y - y0);
  const int left = wrap(x0, period), right = wrap(x0 + 1, period);
  const int top = wrap(y0, period), bottom = wrap(y0 + 1, period);
  const double a = hash2(left, top, seed), b = hash2(right, top, seed);
  const double c = hash2(left, bottom, seed), d = hash2(right, bottom, seed);
  return (a + (b - a) * u) * (1 - v) + (c + (d - c) * u) * v;
}

uint8_t toByte(double v) { return static_cast<uint8_t>(roundHalfUp(v)); }

struct CloudLayer {
  int period;
  double amplitude;
  std::vector<float> lattice;

  double at(int x, int y, int z) const {
    return lattice[size_t(x % period) + size_t(y % period) * period + size_t(z % period) * period * period];
  }

  double sample(double x, double y, double z) const {
    const int x0 = int(x), y0 = int(y), z0 = int(z);
    const double u = ease(x - x0), v = ease(y - y0), w = ease(z - z0);
    const auto slice = [&](int zi) {
      return (at(x0, y0, zi) * (1 - u) + at(x0 + 1, y0, zi) * u) * (1 - v) +
             (at(x0, y0 + 1, zi) * (1 - u) + at(x0 + 1, y0 + 1, zi) * u) * v;
    };
    return slice(z0) * (1 - w) + slice(z0 + 1) * w;
  }
};

CloudLayer makeCloudLayer(int period, double amplitude, int seed) {
  CloudLayer layer{period, amplitude, std::vector<float>(size_t(period) * period * period)};
  for (size_t i = 0; i < layer.lattice.size(); i++) {
    layer.lattice[i] = float(hash3(int(i % period), int(i / period % period), int(i / period / period), seed));
  }
  return layer;
}

}  // namespace

double fractalNoise(double x, double y, int period, int seed, int octaves) {
  double sum = 0, total = 0, amplitude = 1;
  int frequency = 1;
  for (int octave = 0; octave < octaves; octave++, frequency *= 2, amplitude *= 0.5) {
    sum += amplitude * valueNoise(x * frequency, y * frequency, period * frequency, seed + octave);
    total += amplitude;
  }
  return sum / total;
}

double cellNoise(double x, double y, int period, int seed) {
  const int cellX = int(std::floor(x)), cellY = int(std::floor(y));
  double nearest = 1;
  for (int dy = -1; dy <= 1; dy++) {
    for (int dx = -1; dx <= 1; dx++) {
      const int ix = wrap(cellX + dx, period), iy = wrap(cellY + dy, period);
      const double px = cellX + dx + hash2(ix, iy, seed) - x;
      const double py = cellY + dy + hash2(ix, iy, seed + 101) - y;
      nearest = std::min(nearest, px * px + py * py);
    }
  }
  return 1 - nearest;
}

Bytes normalsFromHeight(const std::vector<float>& height, int size, double relief) {
  Bytes out(size_t(size) * size * 4);
  const auto at = [&](int x, int y) { return double(height[size_t(wrap(y, size)) * size + wrap(x, size)]); };
  for (int y = 0; y < size; y++) {
    for (int x = 0; x < size; x++) {
      const double nx = (at(x - 1, y) - at(x + 1, y)) * 0.5 * relief;
      const double ny = (at(x, y - 1) - at(x, y + 1)) * 0.5 * relief;
      const double scale = 1 / std::sqrt(nx * nx + ny * ny + 1);
      uint8_t* pixel = &out[(size_t(y) * size + x) * 4];
      pixel[0] = toByte(127.5 + 127.5 * nx * scale);
      pixel[1] = toByte(127.5 + 127.5 * ny * scale);
      pixel[2] = toByte(127.5 + 127.5 * scale);
      pixel[3] = 255;
    }
  }
  return out;
}

std::vector<float> ambientOcclusion(const std::vector<float>& height, int size, double relief) {
  struct Offset {
    int dx, dy;
    double run;
  };
  std::array<std::array<Offset, kAoSteps.size()>, kAoDirections> offsets;
  for (int d = 0; d < kAoDirections; d++) {
    const double angle = double(d) / kAoDirections * kPi * 2;
    for (size_t s = 0; s < kAoSteps.size(); s++) {
      const int dx = int(roundHalfUp(std::cos(angle) * kAoSteps[s])), dy = int(roundHalfUp(std::sin(angle) * kAoSteps[s]));
      offsets[d][s] = {dx, dy, std::hypot(dx, dy)};
    }
  }
  std::vector<float> out(size_t(size) * size);
  for (int y = 0; y < size; y++) {
    for (int x = 0; x < size; x++) {
      const double here = height[size_t(y) * size + x];
      double blocked = 0;
      for (const auto& direction : offsets) {
        double slope = 0;
        for (const Offset& o : direction) {
          const double there = height[size_t(wrap(y + o.dy, size)) * size + wrap(x + o.dx, size)];
          slope = std::max(slope, (there - here) * relief / o.run);
        }
        blocked += slope / std::sqrt(1 + slope * slope);
      }
      out[size_t(y) * size + x] = float(1 - blocked / kAoDirections);
    }
  }
  return out;
}

Bytes buildCloudVolume(int size, int period, int octaves, int seed) {
  std::vector<CloudLayer> layers;
  for (int i = 0; i < octaves; i++) layers.push_back(makeCloudLayer(period << i, std::pow(0.55, i), seed + i));

  std::vector<float> raw(size_t(size) * size * size);
  double low = INFINITY, high = -INFINITY;
  for (size_t i = 0; i < raw.size(); i++) {
    const double x = double(i % size) / size, y = double(i / size % size) / size, z = double(i / size / size) / size;
    double sum = 0;
    for (const CloudLayer& layer : layers) {
      const double value = layer.sample(x * layer.period, y * layer.period, z * layer.period);
      // Folding the finer layers gives the cauliflower look of cumulus
      sum += layer.amplitude * (layer.period == period ? value : 1 - std::abs(2 * value - 1));
    }
    raw[i] = float(sum);
    low = std::min(low, sum);
    high = std::max(high, sum);
  }
  Bytes out(raw.size());
  for (size_t i = 0; i < raw.size(); i++) out[i] = toByte((raw[i] - low) / (high - low) * 255);
  return out;
}

}  // namespace f1
