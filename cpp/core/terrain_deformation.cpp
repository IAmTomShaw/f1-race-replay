#include "terrain_deformation.hpp"

#include <utility>

namespace f1 {
namespace {

constexpr double kBermReach = 1.9;    // berm radius over rut radius
constexpr double kCraterReach = 1.65;

double bowl(double u) { return (1 - u * u) * (1 - u * u); }

double rimProfile(double distance, double inner, double outer) {
  const double rim = std::sin((distance - inner) / (outer - inner) * kPi);
  return rim * rim;
}

}  // namespace

TerrainDeformation::TerrainDeformation(const TerrainConfig& c) : config(c) {
  config.cols = std::max(4, c.cols);
  config.rows = std::max(4, c.rows);
  stride = config.cols + 1;
  cellX = (c.xMax - c.xMin) / config.cols;
  cellZ = (c.zMax - c.zMin) / config.rows;
  const size_t count = static_cast<size_t>(stride) * (config.rows + 1);
  deltas.assign(count, 0);
  disturbance.assign(count, 0);
  softness.assign(count, static_cast<float>(clamp01(c.defaultSoftness)));
}

void TerrainDeformation::setSoftnessAt(int col, int row, double value) {
  if (col < 0 || col > config.cols || row < 0 || row > config.rows) return;
  softness[indexOf(col, row)] = static_cast<float>(clamp01(value));
}

bool TerrainDeformation::touches(double x, double z, double radius) const {
  return x + radius >= config.xMin && x - radius <= config.xMax && z + radius >= config.zMin &&
         z - radius <= config.zMax;
}

template <typename Visit>
bool TerrainDeformation::forEachVertexNear(double x, double z, double radius, Visit visit) {
  if (!touches(x, z, radius)) return false;
  const int col0 = std::max(0, static_cast<int>(std::floor((x - radius - config.xMin) / cellX)));
  const int col1 = std::min(config.cols, static_cast<int>(std::ceil((x + radius - config.xMin) / cellX)));
  const int row0 = std::max(0, static_cast<int>(std::floor((z - radius - config.zMin) / cellZ)));
  const int row1 = std::min(config.rows, static_cast<int>(std::ceil((z + radius - config.zMin) / cellZ)));
  bool changed = false;
  for (int row = row0; row <= row1; row++) {
    for (int col = col0; col <= col1; col++) {
      const double distance = std::hypot(worldX(col) - x, worldZ(row) - z);
      if (distance < radius) changed = visit(col, row, distance) || changed;
    }
  }
  if (changed) totalImprints++;
  return changed;
}

bool TerrainDeformation::apply(int col, int row, double previous, double next, double disturbed) {
  if (std::abs(next - previous) <= 1e-5 && disturbed <= 0.002) return false;
  const int i = indexOf(col, row);
  deltas[i] = static_cast<float>(next);
  disturbance[i] = static_cast<float>(clamp01(disturbance[i] + disturbed));
  if (!dirty_) dirty_ = GridRegion{col, col, row, row};
  dirty_ = GridRegion{std::min(dirty_->minCol, col), std::max(dirty_->maxCol, col), std::min(dirty_->minRow, row),
                      std::max(dirty_->maxRow, row)};
  return true;
}

bool TerrainDeformation::imprintWheel(const WheelImprint& input) {
  const double radius = std::max(0.8, input.radiusM.value_or(std::max(cellX, cellZ) * 0.95));
  const double outer = radius * kBermReach;
  const double load = clamp(input.loadN / 3200, 0.25, 2.4);
  const double depth = std::max(0.0, input.depthM) * load * (1 + clamp01(input.slip) * 1.15) *
                       (1 + clamp01(input.wetness) * 0.65);
  const double berm = clamp(input.bermRatio, 0, 0.8);

  return forEachVertexNear(input.x, input.z, outer, [&](int col, int row, double distance) {
    const int i = indexOf(col, row);
    const double soft = softness[i];
    if (soft <= 0.005) return false;
    double change, disturbed;
    if (distance < radius) {
      const double profile = bowl(distance / radius);
      change = -depth * soft * profile;
      disturbed = 0.28 * soft * profile * load;
    } else {
      const double rim = rimProfile(distance, radius, outer);
      change = depth * berm * soft * rim;
      disturbed = 0.14 * soft * rim;
    }
    // Ruts and berms grow ever more slowly as they near their limits
    const double previous = deltas[i];
    const double deepest = config.maxDepthM * soft;
    const double highest = config.maxBermM * soft;
    const double next =
        change < 0 ? std::max(-deepest, previous + change * (1 - clamp(-previous / std::max(0.05, deepest), 0, 0.92)))
                   : std::min(highest, previous + change * (1 - clamp(previous / std::max(0.05, highest), 0, 0.92)));
    return apply(col, row, previous, next, disturbed);
  });
}

bool TerrainDeformation::sculptAt(const SculptBrush& brush) {
  const double radius = std::max(2.0, brush.radiusM);
  const double outer = brush.mode == SculptMode::Crater ? radius * kCraterReach : radius;
  const double floor = -config.maxDepthM * 2.2;
  const double ceiling = config.maxBermM * 3.5;

  return forEachVertexNear(brush.x, brush.z, outer, [&](int col, int row, double distance) {
    const int i = indexOf(col, row);
    if (!brush.ignoreSoftness && softness[i] <= 0.005f) return false;
    const double strength = brush.strengthM * (brush.ignoreSoftness ? 1 : std::max(0.25, double(softness[i])));
    const double previous = deltas[i];

    if (brush.mode == SculptMode::Smooth) {
      const double t = 1 - distance / radius;
      disturbance[i] = static_cast<float>(disturbance[i] * (1 - clamp01(t * 0.3)));
      return apply(col, row, previous, lerp(previous, 0, clamp01(t * 0.45)), 0);
    }
    if (brush.mode == SculptMode::Crater && distance >= radius) {
      const double rim = rimProfile(distance, radius, outer);
      return apply(col, row, previous, clamp(previous + strength * 0.42 * rim, floor, ceiling), 0.25 * rim);
    }
    const double w = bowl(distance / radius);
    const double direction = brush.mode == SculptMode::Raise ? 1 : -1;
    const double disturbed = brush.mode == SculptMode::Raise ? 0.35 : brush.mode == SculptMode::Depress ? 0.45 : 0.55;
    return apply(col, row, previous, clamp(previous + direction * strength * w, floor, ceiling), disturbed * w);
  });
}

TerrainSample TerrainDeformation::sample(double x, double z) const {
  if (x < config.xMin || x > config.xMax || z < config.zMin || z > config.zMax) return {};
  const double gx = clamp((x - config.xMin) / cellX, 0, config.cols - 1e-4);
  const double gz = clamp((z - config.zMin) / cellZ, 0, config.rows - 1e-4);
  const int col = static_cast<int>(gx);
  const int row = static_cast<int>(gz);
  const double u = gx - col;
  const double v = gz - row;
  const int a = indexOf(col, row), b = a + 1, c = a + stride, d = c + 1;
  // Follows the two triangles each grid cell is drawn with
  const auto interpolate = [&](const std::vector<float>& f) {
    return u + v <= 1 ? f[a] + (double(f[b]) - f[a]) * u + (double(f[c]) - f[a]) * v
                      : f[d] + (double(f[c]) - f[d]) * (1 - u) + (double(f[b]) - f[d]) * (1 - v);
  };
  return {interpolate(deltas), interpolate(disturbance), interpolate(softness), true};
}

void TerrainDeformation::reset() {
  std::fill(deltas.begin(), deltas.end(), 0.f);
  std::fill(disturbance.begin(), disturbance.end(), 0.f);
  totalImprints = 0;
  dirty_ = GridRegion{0, config.cols, 0, config.rows};
}

std::optional<GridRegion> TerrainDeformation::consumeDirtyRegion() {
  return std::exchange(dirty_, std::nullopt);
}

}  // namespace f1
