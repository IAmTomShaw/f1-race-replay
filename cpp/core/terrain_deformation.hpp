#pragma once
#include <optional>
#include <vector>

#include "math.hpp"

namespace f1 {

struct TerrainConfig {
  double xMin = 0, xMax = 1, zMin = 0, zMax = 1;
  int cols = 4, rows = 4;
  double maxDepthM = 0.85, maxBermM = 0.55, defaultSoftness = 0.7;
};

struct WheelImprint {
  double x = 0, z = 0;
  std::optional<double> radiusM;
  double depthM = 0.045, bermRatio = 0.36, loadN = 3200, slip = 0, wetness = 0;
};

enum class SculptMode { Crater, Depress, Raise, Smooth };

struct SculptBrush {
  double x = 0, z = 0, radiusM = 14, strengthM = 0.45;
  SculptMode mode = SculptMode::Crater;
  bool ignoreSoftness = false;
};

struct TerrainSample {
  double deltaY = 0, disturbance = 0, softness = 0;
  bool inBounds = false;
};

struct GridRegion {
  int minCol, maxCol, minRow, maxRow;
};

/** Height field that wheels press ruts into and the user can sculpt. */
class TerrainDeformation {
 public:
  explicit TerrainDeformation(const TerrainConfig& config);

  void setSoftnessAt(int col, int row, double value);
  /** Presses a rut and pushes the soil up around it. True if anything moved. */
  bool imprintWheel(const WheelImprint& input);
  bool sculptAt(const SculptBrush& brush);
  TerrainSample sample(double x, double z) const;
  void reset();
  /** The part of the grid that changed since the last call. */
  std::optional<GridRegion> consumeDirtyRegion();

  int indexOf(int col, int row) const { return row * stride + col; }
  double worldX(int col) const { return config.xMin + col * cellX; }
  double worldZ(int row) const { return config.zMin + row * cellZ; }

  TerrainConfig config;
  int stride;
  double cellX, cellZ;
  std::vector<float> deltas, disturbance, softness;
  int totalImprints = 0;

 private:
  bool touches(double x, double z, double radius) const;
  template <typename Visit>
  bool forEachVertexNear(double x, double z, double radius, Visit visit);
  bool apply(int col, int row, double previous, double next, double disturbed);

  std::optional<GridRegion> dirty_;
};

}  // namespace f1
