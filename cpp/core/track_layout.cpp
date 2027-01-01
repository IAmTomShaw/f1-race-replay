#include <numeric>
#include <optional>

#include "track.hpp"

namespace f1 {
namespace {

constexpr double kMainLength = 170, kCornerLength = 80;
constexpr int kMainTiers = 12, kCornerTiers = 8;
constexpr double kTierDepth = 2.2, kSetback = 14, kClearance = 8, kMinSpacing = 200, kSampleStep = 10;
constexpr int kMaxCornerStands = 6;
constexpr int kTurnWindow = 12;  // track points either side used to measure a turn
constexpr double kMinSharpness = 0.2;

struct Turn {
  int index;
  double sharpness;
  int outside;  // 1 left, -1 right
};

Turn turnAt(const Track& t, int index) {
  const int n = t.size();
  const int prev = (index - kTurnWindow + n) % n, next = (index + kTurnWindow) % n;
  const double ax = t.x[index] - t.x[prev], az = t.z[index] - t.z[prev];
  const double bx = t.x[next] - t.x[index], bz = t.z[next] - t.z[index];
  const double lengths = std::hypot(ax, az) * std::hypot(bx, bz);
  if (lengths < 1e-9) return {index, 0, 1};
  return {index, std::acos(clamp((ax * bx + az * bz) / lengths, -1, 1)), ax * bz - az * bx > 0 ? -1 : 1};
}

int nearestIndex(const Track& t, double x, double z) {
  int best = 0;
  double bestSq = INFINITY;
  for (int i = 0; i < t.size(); i++) {
    const double sq = (t.x[i] - x) * (t.x[i] - x) + (t.z[i] - z) * (t.z[i] - z);
    if (sq < bestSq) {
      bestSq = sq;
      best = i;
    }
  }
  return best;
}

std::vector<Turn> sharpestTurns(const Track& t) {
  std::vector<Turn> turns;
  const auto consider = [&](int index) {
    const Turn turn = turnAt(t, index);
    if (turn.sharpness > kMinSharpness) turns.push_back(turn);
  };
  if (t.corners.empty()) {
    for (int i = 0; i < t.size() / kTurnWindow; i++) consider(i * kTurnWindow);
  } else {
    for (const Corner& c : t.corners) consider(nearestIndex(t, c.x, c.z));
  }
  std::stable_sort(turns.begin(), turns.end(), [](const Turn& a, const Turn& b) {
    return a.sharpness != b.sharpness ? a.sharpness > b.sharpness : a.index < b.index;
  });
  return turns;
}

bool clearOfTrack(const Track& t, const Grandstand& s) {
  const double clearance = t.widthM / 2 + kClearance;
  const double cosYaw = std::cos(s.yaw), sinYaw = std::sin(s.yaw);
  const int alongSteps = std::max(1, int(std::ceil(s.length / kSampleStep)));
  const int depthSteps = std::max(1, int(std::ceil(s.depth / kSampleStep)));
  for (int a = 0; a <= alongSteps; a++) {
    const double along = (double(a) / alongSteps - 0.5) * s.length;
    for (int d = 0; d <= depthSteps; d++) {
      const double out = (double(d) / depthSteps - 0.5) * s.depth;
      const double px = s.x + cosYaw * along + sinYaw * out, pz = s.z - sinYaw * along + cosYaw * out;
      for (int i = 0; i < t.size(); i++) {
        const double dx = t.x[i] - px, dz = t.z[i] - pz;
        if (dx * dx + dz * dz < clearance * clearance) return false;
      }
    }
  }
  return true;
}

std::optional<Grandstand> placeStand(const Track& t, int index, std::vector<int> sides, bool isMain,
                                     const std::vector<Grandstand>& existing) {
  const RoadFrame road = roadFrame(t, index);
  // A repeated point has no direction; this planner has always used a zero tangent there
  const int n = t.size();
  const bool isStill = t.x[(index + 1) % n] == t.x[(index - 1 + n) % n] && t.z[(index + 1) % n] == t.z[(index - 1 + n) % n];
  const double tx = isStill ? 0 : road.tx, tz = isStill ? 0 : road.tz;
  Grandstand s;
  s.isMain = isMain;
  s.trackIndex = index;
  s.tiers = isMain ? kMainTiers : kCornerTiers;
  s.tierDepth = kTierDepth;
  s.length = isMain ? kMainLength : kCornerLength;
  s.depth = s.tiers * kTierDepth;
  s.baseY = t.heightAt(index);
  for (const int side : sides) {
    const double outX = -tz * side, outZ = tx * side;
    const double offset = t.widthM / 2 + kSetback + s.depth / 2;
    s.x = t.x[index] + outX * offset;
    s.z = t.z[index] + outZ * offset;
    s.yaw = std::atan2(outX, outZ);
    const bool isApart = std::all_of(existing.begin(), existing.end(), [&](const Grandstand& o) {
      return std::hypot(o.x - s.x, o.z - s.z) >= kMinSpacing;
    });
    if (isApart && clearOfTrack(t, s)) return s;
  }
  return std::nullopt;
}

bool isServiceOpening(double progress, int side) {
  return side == 1 && ((progress > 0.966 && progress < 0.98) || (progress > 0.026 && progress < 0.04));
}

bool isSegmentClear(const Track& t, const EdgePoint& a, const EdgePoint& b, double distance, double clearance) {
  const int parts = int(std::ceil(distance / 1.4));
  for (int j = 1; j < parts; j++) {
    const double f = double(j) / parts;
    if (!clearOfRoad(t, a.x + (b.x - a.x) * f, a.z + (b.z - a.z) * f, clearance)) return false;
  }
  return true;
}

}  // namespace

std::vector<Grandstand> planGrandstands(const Track& track) {
  if (track.size() < 2 * kTurnWindow + 3) return {};
  std::vector<Grandstand> stands;
  if (const auto main = placeStand(track, 0, {1, -1}, true, stands)) stands.push_back(*main);
  int cornerStands = 0;
  for (const Turn& turn : sharpestTurns(track)) {
    if (cornerStands >= kMaxCornerStands) break;
    if (const auto stand = placeStand(track, turn.index, {turn.outside}, false, stands)) {
      stands.push_back(*stand);
      cornerStands++;
    }
  }
  return stands;
}

RoadFrame roadFrame(const Track& t, int index) {
  const int n = t.size();
  const int prev = (index - 1 + n) % n, next = (index + 1) % n;
  const double dx = t.x[next] - t.x[prev], dz = t.z[next] - t.z[prev];
  const double length = std::hypot(dx, dz);
  return {t.x[index], t.heightAt(index), t.z[index], length > 0 ? dx / length : 0, length > 0 ? dz / length : 1};
}

bool clearOfRoad(const Track& t, double x, double z, double radius) {
  const int n = t.size();
  for (int i = 0; i < n; i++) {
    const int prev = (i + n - 1) % n;
    const double ax = t.x[prev], az = t.z[prev], bx = t.x[i], bz = t.z[i];
    if ((ax < x - radius && bx < x - radius) || (ax > x + radius && bx > x + radius) ||
        (az < z - radius && bz < z - radius) || (az > z + radius && bz > z + radius)) {
      continue;
    }
    const double dx = bx - ax, dz = bz - az;
    const double lengthSq = dx * dx + dz * dz;
    const double u = lengthSq > 0 ? clamp01(((x - ax) * dx + (z - az) * dz) / lengthSq) : 0;
    const double ox = x - ax - u * dx, oz = z - az - u * dz;
    if (ox * ox + oz * oz < radius * radius) return false;
  }
  return true;
}

std::vector<EdgeSegment> planCircuitEdges(const Track& t, double setback) {
  const int n = t.size();
  if (n < 5) return {};
  const double halfWidth = t.widthM / 2;
  const double edge = halfWidth + kKerbWidthM;
  const double clearance = edge + 0.34 + 0.5;
  const int stride = std::max(1, int(roundHalfUp(n / 600.0)));
  std::vector<EdgeSegment> segments;

  for (const int side : {-1, 1}) {
    std::vector<std::optional<EdgePoint>> points;
    for (int i = 0; i < n; i += stride) {
      const RoadFrame r = roadFrame(t, i);
      const double nx = -r.tz * side, nz = r.tx * side;
      std::optional<EdgePoint> point;
      if (!isServiceOpening(double(i) / n, side)) {
        for (const double offset : {halfWidth + setback, edge + 2.1, edge + 3.5}) {
          const double bx = r.x + nx * offset, bz = r.z + nz * offset;
          if (!clearOfRoad(t, bx, bz, clearance)) continue;
          point = EdgePoint{bx, r.y, bz, nx, nz, offset, i, r.x + nx * (edge + 0.03), r.z + nz * (edge + 0.03)};
          break;
        }
      }
      points.push_back(point);
    }
    for (size_t i = 0; i < points.size(); i++) {
      const auto& a = points[i];
      const auto& b = points[(i + 1) % points.size()];
      if (!a || !b) continue;
      const double distance = std::hypot(a->x - b->x, a->z - b->z);
      if (distance < 0.03 || distance > 34) continue;
      if (isSegmentClear(t, *a, *b, distance, clearance)) segments.push_back({*a, *b, side});
    }
  }
  return segments;
}

}  // namespace f1
