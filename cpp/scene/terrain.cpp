#include "terrain.hpp"

namespace f1 {

using gfx::Color;

namespace {

constexpr double kTerrainMargin = 2300, kTerrainCell = 30;
constexpr double kPatchMargin = 75, kPatchCell = 5.5;
constexpr uint32_t kHillColor = 0x71845b, kGravelColor = 0xb89c74;

double sideOf(double v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }

double undulationAt(double x, double z) { return std::sin(x / 172 + z / 155) * std::cos(z / 248 - x / 340); }

/** A flat grid facing up, with its first row at the lowest z. */
gfx::Geometry groundGrid(double width, double depth, int cols, int rows, double cx, double cz) {
  gfx::Geometry g = gfx::plane(width, depth, cols, rows);
  g.transform(gfx::compose({cx, 0, cz}, gfx::axisAngle({1, 0, 0}, -kPi / 2), {1, 1, 1}));
  return g;
}

bool isSandy(const std::string& id) { return id == "bahrain" || id == "lusail" || id == "zandvoort" || id == "yas_marina"; }

/** Ground colour before any gravel: patchy, greener on Monaco's hills, dark away from floodlights. */
Color shadeGround(Color color, const Venue& venue, const WaterLayout* water, double x, double z, double distance) {
  const double undulation = undulationAt(x, z);
  if (water && water->isHarbour()) {
    const double hillside = smoothstep(180, 540, -water->distanceAt(x, z));
    color = gfx::mix(color, gfx::hex(kHillColor), hillside * (0.75 + undulation * 0.25));
  }
  const double shade = 0.96 + undulation * 0.1 + randomAt(x, z) * 0.13;
  const double floodlit = venue.profile.floodlights && venue.isNight ? 0.28 + 0.72 * std::exp(-distance / 120) : 1;
  return color * (shade * floodlit);
}

double landHeight(const Venue& venue, const WaterLayout* water, double x, double z, const RoadSample& road) {
  const double undulation = undulationAt(x, z);
  const double hills = std::abs(undulation) * venue.profile.hills * smoothstep(140, 620, road.distance);
  const double height = road.elevation - 1.4 + hills + undulation * venue.profile.relief * std::min(1.0, road.distance / 260);
  if (!water) return height;
  const double inland = -water->distanceAt(x, z);
  const bool isHarbour = water->isHarbour();
  const double land = std::max(height, isHarbour ? 3 : kSeaLevel + 1.5) + (isHarbour ? smoothstep(8, 400, inland) * 42 : 0);
  const double dryMargin = isHarbour ? 0 : 1 - smoothstep(12, 44, road.distance);
  return lerp(kSeaLevel - 7, land, std::max(smoothstep(-23, 35, inland), dryMargin));
}

void storeColor(std::vector<float>& out, size_t i, Color c) {
  out[i * 3] = float(c.r);
  out[i * 3 + 1] = float(c.g);
  out[i * 3 + 2] = float(c.b);
}

}  // namespace

// ---- Water ----

WaterLayout::WaterLayout(const Water& w, const Track& track, const Bounds& b)
    : water(w), centreX((b.minX + b.maxX) / 2), centreZ((b.minZ + b.maxZ) / 2), track_(track), width_(std::max(100.0, b.maxX - b.minX)), depth_(std::max(100.0, b.maxZ - b.minZ)) {}

Vec3 WaterLayout::fromHarbour(double x, double z) const { return {centreX + (x - 31.54) * width_ / 1124, 0, centreZ + (z + 37.24) * depth_ / 448}; }

double WaterLayout::lakeAt(double x, double z) const {
  const double rx = water.rx * width_, rz = water.rz * depth_;
  const double shoreline = (1 - std::hypot((x - centreX - water.x * width_) / rx, (z - centreZ - water.z * depth_) / rz)) * std::min(rx, rz);
  return water.infield && shoreline > -40 && !isInsideCircuit(track_, x, z) ? -40 : shoreline;
}

double WaterLayout::distanceAt(double x, double z) const {
  if (water.kind == WaterKind::Lake) return lakeAt(x, z);
  if (isHarbour()) {
    const double mx = 31.54 + (x - centreX) * 1124 / width_, mz = -37.24 + (z - centreZ) * 448 / depth_;
    const double coast = 92 + mx * 0.1 - 225 * std::exp(-std::pow((mx + 218) / 142, 4));
    return (mz - coast) * depth_ / 448;
  }
  const bool isAcrossX = water.axis == 'x';
  const double across = isAcrossX ? x - centreX : z - centreZ, along = isAcrossX ? z - centreZ : x - centreX;
  const double edge = water.edge * (isAcrossX ? width_ : depth_);
  const double bend = std::sin(along / 195) * 24;
  if (water.kind == WaterKind::River) return 26 - std::abs(across - edge - bend);
  if (water.kind == WaterKind::Island) return std::abs(across) - edge + bend;
  return sideOf(edge) * (across - edge) + bend;
}

// ---- Surrounding land ----

Terrain::Terrain(const Session& session, const Venue& venue, const WaterLayout* water, double span) {
  const double size = span + kTerrainMargin;
  segments_ = int(std::ceil(size / kTerrainCell));
  cell_ = size / segments_;
  const double cx = (session.bounds.minX + session.bounds.maxX) / 2, cz = (session.bounds.minZ + session.bounds.maxZ) / 2;
  xMin_ = cx - size / 2;
  zMin_ = cz - size / 2;
  gfx::Geometry g = groundGrid(size, size, segments_, segments_, cx, cz);
  g.colors.resize(g.positions.size());
  // A whole cell's diagonal more than the road, so triangles between vertices stay below it too
  const double safetyRadius = session.track.widthM / 2 + std::sqrt(2.0) * cell_ + 4;
  for (size_t i = 0; i < size_t(g.vertexCount()); i++) {
    const double x = g.positions[i * 3], z = g.positions[i * 3 + 2];
    const RoadSample road = sampleRoad(session.track, x, z, safetyRadius);
    g.positions[i * 3 + 1] = float(std::min(landHeight(venue, water, x, z, road), road.roadFloor - 0.65));
    storeColor(g.colors, i, shadeGround(gfx::hex(venue.profile.ground), venue, water, x, z, road.distance));
  }
  g.uvs = groundUv("ground", g.positions);
  g.computeNormals();
  geometry_ = gfx::share(std::move(g));
}

double Terrain::heightAt(double x, double z) const {
  const double gx = clamp((x - xMin_) / cell_, 0, segments_ - 0.001), gz = clamp((z - zMin_) / cell_, 0, segments_ - 0.001);
  const int col = int(gx), row = int(gz), stride = segments_ + 1;
  const double u = gx - col, v = gz - row;
  const auto height = [&](int r, int c) { return double(geometry_->positions[size_t(r * stride + c) * 3 + 1]); };
  const double ne = height(row, col + 1), sw = height(row + 1, col);
  if (u + v <= 1) {
    const double nw = height(row, col);
    return nw + (ne - nw) * u + (sw - nw) * v;
  }
  const double se = height(row + 1, col + 1);
  return se + (sw - se) * (1 - u) + (ne - se) * (1 - v);
}

// ---- Soft ground beside the road ----

TerrainConfig SoftGround::configFor(const Session& s, const Venue& venue) {
  const Bounds& b = s.bounds;
  TerrainConfig config;
  config.xMin = b.minX - kPatchMargin;
  config.xMax = b.maxX + kPatchMargin;
  config.zMin = b.minZ - kPatchMargin;
  config.zMax = b.maxZ + kPatchMargin;
  config.cols = int(clamp(roundHalfUp(std::max(120.0, config.xMax - config.xMin) / kPatchCell), 64, 196));
  config.rows = int(clamp(roundHalfUp(std::max(120.0, config.zMax - config.zMin) / kPatchCell), 64, 196));
  config.maxDepthM = isSandy(venue.profile.id) || venue.details.runoff == "gravel" ? 0.95 : 0.72;
  config.maxBermM = 0.52;
  config.defaultSoftness = 0.65;
  return config;
}

SoftGround::SoftGround(const Session& session, const Venue& venue, const WaterLayout* water, const Terrain& outer) : field(configFor(session, venue)) {
  const TerrainConfig& c = field.config;
  const double width = std::max(120.0, c.xMax - c.xMin), depth = std::max(120.0, c.zMax - c.zMin);
  gfx::Geometry g = groundGrid(width, depth, c.cols, c.rows, (c.xMin + c.xMax) / 2, (c.zMin + c.zMax) / 2);
  g.uvs = groundUv("ground", g.positions);
  g.colors.resize(g.positions.size());
  baseHeights_.resize(size_t(g.vertexCount()));

  const bool isSand = isSandy(venue.profile.id), hasGravel = venue.details.runoff == "gravel";
  const double halfRoad = session.track.widthM / 2, edge = halfRoad + kKerbWidthM;
  const double safetyRadius = halfRoad + std::hypot(width / c.cols, depth / c.rows) + 1.5;
  for (int row = 0; row <= c.rows; row++) {
    for (int col = 0; col <= c.cols; col++) {
      const size_t i = size_t(field.indexOf(col, row));
      const double x = g.positions[i * 3], z = g.positions[i * 3 + 2];
      const RoadSample road = sampleRoad(session.track, x, z, safetyRadius);
      const double outerY = outer.heightAt(x, z);
      // Sinks below the outer land at the border, which hides the seam
      const double border = clamp01(std::min({col, c.cols - col, row, c.rows - row}) / 6.0);
      const double shoulder = 1 - smoothstep(edge, edge + 26, road.distance);
      double y = lerp(outerY + 0.04, std::min(road.roadFloor - 0.14, road.elevation - 0.16), shoulder * 0.82);
      if (road.distance < halfRoad + 0.4) y = std::min(y, road.roadFloor - 0.24);
      y = lerp(outerY - 0.18, y, border);
      const bool isUnderwater = water && outerY < kSeaLevel + 0.35;
      if (isUnderwater) y = outerY - 0.25;
      baseHeights_[i] = g.positions[i * 3 + 1] = float(y);

      double softness = 0;
      if (!isUnderwater && border > 0.15) {
        if (road.distance < halfRoad - 0.8) softness = 0.08;
        else if (road.distance <= edge + 14) softness = isSand || hasGravel ? 0.96 : 0.78;
        else softness = isSand ? 0.92 : 0.66;
      }
      field.softness[i] = float(softness * border);

      Color color = gfx::hex(venue.profile.ground);
      if (hasGravel && road.distance > edge && road.distance < edge + 16) {
        color = gfx::mix(color, gfx::hex(kGravelColor), 0.48 * (1 - smoothstep(edge + 2, edge + 16, road.distance)));
      }
      storeColor(g.colors, i, shadeGround(color, venue, water, x, z, road.distance));
    }
  }
  baseColors_ = g.colors;
  g.computeNormals();
  geometry_ = gfx::share(std::move(g));

  // Bare earth shows where wheels have dug in
  const Color dug = gfx::hex(venue.profile.ground) * (isSand ? 0.64 : 0.46);
  soil_ = {std::min(1.0, dug.r + 0.05), dug.g * 0.88, dug.b * 0.75};
}

void SoftGround::recolor(int i, double wetness) {
  const double dy = field.deltas[size_t(i)];
  // Raised banks catch lighter dust
  const double lift = dy > 0.01 ? std::min(0.14, dy * 0.35) : 0;
  const double share = std::min(0.88, field.disturbance[size_t(i)] * 0.85);
  const Color soil = soil_ * (1 - clamp01(wetness) * 0.28);
  const float* base = &baseColors_[size_t(i) * 3];
  storeColor(geometry_->colors, size_t(i), {std::min(1.0, lerp(base[0], soil.r, share) + lift), std::min(1.0, lerp(base[1], soil.g, share) + lift * 0.92), std::min(1.0, lerp(base[2], soil.b, share) + lift * 0.8)});
}

void SoftGround::recomputeNormals(const GridRegion& r) {
  const TerrainConfig& c = field.config;
  const auto height = [&](int row, int col) { return double(geometry_->positions[size_t(field.indexOf(col, row)) * 3 + 1]); };
  for (int row = r.minRow; row <= r.maxRow; row++) {
    const int up = std::max(0, row - 1), down = std::min(c.rows, row + 1);
    for (int col = r.minCol; col <= r.maxCol; col++) {
      const int left = std::max(0, col - 1), right = std::min(c.cols, col + 1);
      const Vec3 n = normalize({-(height(row, right) - height(row, left)) / ((right - left) * field.cellX), 1, -(height(down, col) - height(up, col)) / ((down - up) * field.cellZ)});
      float* out = &geometry_->normals[size_t(field.indexOf(col, row)) * 3];
      out[0] = float(n.x);
      out[1] = float(n.y);
      out[2] = float(n.z);
    }
  }
}

void SoftGround::sync(double wetness) {
  const auto dirty = field.consumeDirtyRegion();
  if (!dirty) return;
  for (int row = dirty->minRow; row <= dirty->maxRow; row++) {
    for (int col = dirty->minCol; col <= dirty->maxCol; col++) {
      const int i = field.indexOf(col, row);
      geometry_->positions[size_t(i) * 3 + 1] = baseHeights_[size_t(i)] + field.deltas[size_t(i)];
      recolor(i, wetness);
    }
  }
  const TerrainConfig& c = field.config;
  const GridRegion around{std::max(0, dirty->minCol - 1), std::min(c.cols, dirty->maxCol + 1), std::max(0, dirty->minRow - 1), std::min(c.rows, dirty->maxRow + 1)};
  recomputeNormals(around);
  geometry_->markChanged(field.indexOf(0, around.minRow), (around.maxRow - around.minRow + 1) * field.stride);
}

}  // namespace f1
