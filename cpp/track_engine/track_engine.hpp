#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace f1::track {

struct Vec3 {
  double x = 0, y = 0, z = 0;
  Vec3 operator+(Vec3 v) const { return {x + v.x, y + v.y, z + v.z}; }
  Vec3 operator-(Vec3 v) const { return {x - v.x, y - v.y, z - v.z}; }
  Vec3 operator*(double k) const { return {x * k, y * k, z * k}; }
  double dot(Vec3 v) const { return x * v.x + y * v.y + z * v.z; }
  Vec3 cross(Vec3 v) const { return {y * v.z - z * v.y, z * v.x - x * v.z, x * v.y - y * v.x}; }
  double length() const { return std::hypot(x, y, z); }
  Vec3 normalized() const {
    const double n = length();
    if (!(n > 1e-12)) throw std::invalid_argument("Degenerate track direction");
    return *this * (1 / n);
  }
  bool finite() const { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }
};

enum class SurfaceType { Tarmac, Kerb, Grass, Gravel, Wall };
inline const char* surfaceName(SurfaceType type) {
  switch (type) {
    case SurfaceType::Tarmac: return "Tarmac";
    case SurfaceType::Kerb: return "Kerb";
    case SurfaceType::Grass: return "Grass";
    case SurfaceType::Gravel: return "Gravel";
    case SurfaceType::Wall: return "Wall";
  }
  throw std::invalid_argument("Unknown surface");
}

struct TrackNode {
  Vec3 position;
  double bankingAngle = 0, leftWidth = 6, rightWidth = 6, kerbWidth = 1, runoffWidth = 10;
  SurfaceType runoffType = SurfaceType::Grass;
};

struct Range {
  double start = 0, end = 0;
  // Half-open lap intervals can straddle the timing line.
  bool contains(double s) const { return start <= end ? s >= start && s < end : s >= start || s < end; }
};

struct PitLane {
  double entry = 0, exit = 0, speedLimitKmh = 0;
};

struct TrackDefinition {
  std::string name;
  double totalLength = 0;  // Derived from the spline, in metres.
  std::optional<double> lapRecordRef;  // Seconds
  std::array<Range, 3> sectors{};
  std::vector<Range> drsZones;
  std::optional<PitLane> pitLane;
  std::vector<TrackNode> nodes;
};

struct TrackSample : TrackNode {
  Vec3 forward, up, right;
};

struct TrackQueryResult {
  double distanceAlongTrack, lateralOffset;
  SurfaceType surfaceType;
  bool isOutOfBounds;
  double elevation, bankingAngle;
  int sectorIndex;
  bool inDRSZone, inPitLaneZone;
};

struct Vertex {
  Vec3 position, normal;
  std::array<double, 2> uv;
};
struct TrackMesh {
  std::vector<Vertex> vertices;
  std::vector<std::uint32_t> indices;
  std::vector<SurfaceType> triangleSurfaces;  // One material for every three indices.
};

namespace detail {
inline constexpr double tolerance = 1e-8;

struct Knot {
  double t, s;
  Vec3 position, velocity;
};

// One centripetal Catmull-Rom span expressed as a Hermite cubic.
// Non-uniform knot spacing keeps short corners beside long straights well behaved.
struct Span {
  Vec3 a, b, c, d;
  Vec3 center;
  double radius;
  std::vector<Knot> lut;

  Span(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3, double start) {
    const Vec3 u = p1 - p0, v = p2 - p1, w = p3 - p2;
    const double h = std::sqrt(u.length()), k = std::sqrt(v.length()), l = std::sqrt(w.length());
    const Vec3 m1 = (u * (k / h) + v * (h / k)) * (k / (h + k));
    const Vec3 m2 = (v * (l / k) + w * (k / l)) * (k / (k + l));
    a = m1 + m2 - v * 2;
    b = v * 3 - m1 * 2 - m2;
    c = m1;
    d = p1;
    // A cubic stays inside the convex hull of its four equivalent Bezier controls.
    center = p1 + v * 0.5;
    radius = std::max({v.length() / 2, (p1 + m1 * (1.0 / 3) - center).length(),
                       (p2 - m2 * (1.0 / 3) - center).length()});
    const int count = std::max(16, static_cast<int>(std::ceil(v.length() / 2)));
    lut.reserve(count + 1);
    for (int i = 0; i <= count; ++i) {
      const double t = double(i) / count;
      if (i) start += arc(lut.back().t, t);
      const Vec3 tangent = velocity(t);
      if (tangent.length() < 1e-9) throw std::invalid_argument("Track reverses at a cusp");
      lut.push_back({t, start, position(t), tangent});
    }
  }

  Vec3 position(double t) const { return ((a * t + b) * t + c) * t + d; }
  Vec3 velocity(double t) const { return (a * (3 * t) + b * 2) * t + c; }

  // Five-point Gauss-Legendre quadrature over a short LUT interval.
  double arc(double lo, double hi) const {
    const double mid = (lo + hi) / 2, r = (hi - lo) / 2;
    const auto pair = [&](double x) { return velocity(mid - r * x).length() + velocity(mid + r * x).length(); };
    return r * (0.5688888888888889 * velocity(mid).length() + 0.4786286704993665 * pair(0.5384693101056831)
                + 0.2369268850561891 * pair(0.9061798459386640));
  }

  double parameter(double s) const {
    auto it = std::upper_bound(lut.begin(), lut.end(), s, [](double x, const Knot& n) { return x < n.s; });
    if (it == lut.begin()) return 0;
    if (it == lut.end()) return 1;
    const Knot& left = *(it - 1);
    double lo = left.t, hi = it->t;
    double t = lo + (hi - lo) * (s - left.s) / (it->s - left.s);
    // Refine the inverse even on a straight span with non-constant parameter speed.
    for (int i = 0; i < 32; ++i) {
      const double error = arc(left.t, t) - (s - left.s);
      if (std::abs(error) < 1e-10) break;
      (error > 0 ? hi : lo) = t;
      const double next = t - error / velocity(t).length();
      t = next > lo && next < hi ? next : (lo + hi) / 2;
    }
    return t;
  }

  // At a minimum of squared distance, (curve - car) dot curve' changes from - to +.
  // Bracket each candidate in 3D, including both levels of an overpass.
  void project(Vec3 car, double& bestSquared, double& bestS) const {
    const double lowerBound = (center - car).length() - radius;
    if (lowerBound > 0 && lowerBound * lowerBound > bestSquared) return;
    // A minimum exactly at a join can round to opposite sides of the two spans.
    const Vec3 fromCar = d - car;
    if (fromCar.dot(fromCar) < bestSquared) {
      bestSquared = fromCar.dot(fromCar);
      bestS = lut.front().s;
    }
    double previous = fromCar.dot(lut.front().velocity);
    for (std::size_t i = 1; i < lut.size(); ++i) {
      const Knot& left = lut[i - 1];
      const Knot& right = lut[i];
      const double current = (right.position - car).dot(right.velocity);
      if (previous <= 0 && current >= 0) {
        double lo = left.t, hi = right.t;
        for (int n = 0; n < 42; ++n) {
          const double t = (lo + hi) / 2;
          if ((position(t) - car).dot(velocity(t)) < 0) lo = t;
          else hi = t;
        }
        const double t = (lo + hi) / 2;
        const Vec3 delta = position(t) - car;
        const double squared = delta.dot(delta);
        if (squared < bestSquared) {
          bestSquared = squared;
          bestS = left.s + arc(left.t, t);
          // A material change belongs to the outgoing span, even after numerical inversion.
          if (bestS - lut.front().s < tolerance) bestS = lut.front().s;
          if (lut.back().s - bestS < tolerance) bestS = lut.back().s;
        }
      }
      previous = current;
    }
  }
};

inline double kerbHeight(double outside, double width) {
  if (outside <= 0 || outside >= width) return 0;
  return 0.05 * (1 - std::abs(2 * outside / width - 1));
}
}  // namespace detail

class TrackEngine {
 public:
  explicit TrackEngine(TrackDefinition data) : data_(std::move(data)) {
    const auto& nodes = data_.nodes;
    const auto count = nodes.size();
    if (count < 4) throw std::invalid_argument("A closed circuit needs at least four nodes");
    double perimeter = 0;
    for (std::size_t i = 0; i < count; ++i) {
      const auto& n = nodes[i];
      const double chord = (nodes[(i + 1) % count].position - n.position).length();
      perimeter += chord;
      if (!n.position.finite() || !std::isfinite(perimeter) || chord < 1e-5 || perimeter > 1000000)
        throw std::invalid_argument("Invalid or repeated node, or circuit longer than 1000 km");
      if (!std::isfinite(n.bankingAngle) || !std::isfinite(n.leftWidth + n.rightWidth + n.kerbWidth + n.runoffWidth)
          || n.leftWidth <= 0 || n.rightWidth <= 0 || n.kerbWidth < 0 || n.runoffWidth < 0)
        throw std::invalid_argument("Invalid banking angle or road widths");
      if (n.runoffType == SurfaceType::Wall && n.runoffWidth != 0)
        throw std::invalid_argument("Use zero runoff width for an immediate wall");
    }
    spans_.reserve(count);
    data_.totalLength = 0;
    for (std::size_t i = 0; i < count; ++i) {
      spans_.emplace_back(nodes[(i + count - 1) % count].position, nodes[i].position,
                          nodes[(i + 1) % count].position, nodes[(i + 2) % count].position, data_.totalLength);
      data_.totalLength = spans_.back().lut.back().s;
    }
    configureZones();
  }

  const TrackDefinition& definition() const { return data_; }
  double nodeDistance(std::size_t index) const { return spans_.at(index).lut.front().s; }
  // Timing feeds may give zone indices before their distance along the spline is known.
  void setDrsZones(std::vector<Range> zones) {
    for (auto r : zones)
      if (!validRange(r)) throw std::invalid_argument("Invalid DRS zone");
    data_.drsZones = std::move(zones);
  }

  TrackSample sample(double distance) const {
    const double s = wrap(distance);
    const auto it = std::upper_bound(spans_.begin(), spans_.end(), s,
                                     [](double x, const detail::Span& span) { return x < span.lut.back().s; });
    const auto index = static_cast<std::size_t>(it - spans_.begin());
    const auto& n = data_.nodes[index];
    const auto& next = data_.nodes[(index + 1) % spans_.size()];
    const double t = it->parameter(s);
    const double u = (s - it->lut.front().s) / (it->lut.back().s - it->lut.front().s);
    const auto blend = [u](double a, double b) { return a + (b - a) * u; };
    TrackSample f;
    f.position = it->position(t);
    f.bankingAngle = blend(n.bankingAngle, next.bankingAngle);
    f.leftWidth = blend(n.leftWidth, next.leftWidth);
    f.rightWidth = blend(n.rightWidth, next.rightWidth);
    f.kerbWidth = blend(n.kerbWidth, next.kerbWidth);
    f.runoffWidth = blend(n.runoffWidth, next.runoffWidth);
    // A wall-to-runoff transition widens from zero using the incoming material.
    f.runoffType = n.runoffType == SurfaceType::Wall ? next.runoffType : n.runoffType;
    // Gravity provides a consistent reference through straights and inflection points.
    f.forward = it->velocity(t).normalized();
    const Vec3 reference = std::abs(f.forward.y) > 0.999999999 ? Vec3{0,0,1} : Vec3{0,1,0};
    const Vec3 horizontal = f.forward.cross(reference).normalized();
    const Vec3 normal = horizontal.cross(f.forward);
    f.right = horizontal * std::cos(f.bankingAngle) + normal * std::sin(f.bankingAngle);
    f.up = f.right.cross(f.forward);
    return f;
  }

  TrackQueryResult projectCarPosition(const Vec3& carPos) const {
    if (!carPos.finite()) throw std::invalid_argument("Non-finite car position");
    double best = std::numeric_limits<double>::infinity(), s = 0;
    for (const auto& span : spans_) span.project(carPos, best, s);
    if (!std::isfinite(best)) throw std::runtime_error("Could not project car position");
    // Remove sub-micrometre inversion noise at half-open boundaries.
    const auto snap = [&](double boundary) { if (std::abs(s - boundary) < detail::tolerance) s = boundary; };
    snap(0);
    snap(data_.totalLength);
    for (const auto& r : data_.sectors) snap(r.start);
    for (const auto& r : data_.drsZones) { snap(r.start); snap(r.end); }
    const auto& pit = data_.pitLane;
    if (pit) { snap(pit->entry); snap(pit->exit); }
    s = wrap(s);
    const auto f = sample(s);
    const double offset = (carPos - f.position).dot(f.right);
    const double outside = std::abs(offset) - (offset < 0 ? f.leftWidth : f.rightWidth);
    const bool out = outside > detail::tolerance;
    SurfaceType type = SurfaceType::Tarmac;
    if (out) {
      if (outside <= f.kerbWidth + detail::tolerance) type = SurfaceType::Kerb;
      else if (outside <= f.kerbWidth + f.runoffWidth + detail::tolerance) type = f.runoffType;
      else type = SurfaceType::Wall;
    }
    const double height = (f.position + f.right * offset + f.up * detail::kerbHeight(outside, f.kerbWidth)).y;
    const bool drs = std::any_of(data_.drsZones.begin(), data_.drsZones.end(), [s](Range r) { return r.contains(s); });
    return {s, offset, type, out, height, f.bankingAngle,
            s < data_.sectors[0].end ? 1 : s < data_.sectors[1].end ? 2 : 3,
            drs, pit && Range{pit->entry, pit->exit}.contains(s)};
  }

  bool allWheelsOutOfBounds(const std::array<Vec3, 4>& contacts) const {
    return std::all_of(contacts.begin(), contacts.end(),
                       [&](Vec3 point) { return projectCarPosition(point).isOutOfBounds; });
  }

  TrackMesh generateTrackMesh(float stepMeters, bool includeSurroundings = true) const;

 private:
  TrackDefinition data_;
  std::vector<detail::Span> spans_;

  double wrap(double distance) const {
    if (!std::isfinite(distance)) throw std::invalid_argument("Non-finite lap distance");
    double s = std::fmod(distance, data_.totalLength);
    if (s < 0) s += data_.totalLength;
    return s >= data_.totalLength ? 0 : s;
  }

  bool validRange(Range r) const {
    const double length = data_.totalLength;
    return r.start >= 0 && r.start < length && r.end >= 0 && r.end <= length && r.start != r.end;
  }

  void configureZones() {
    const double length = data_.totalLength;
    auto& sectors = data_.sectors;
    if (std::all_of(sectors.begin(), sectors.end(), [](Range r) { return r.start == 0 && r.end == 0; }))
      sectors = {Range{0, length / 3}, Range{length / 3, 2 * length / 3}, Range{2 * length / 3, length}};
    if (sectors[2].end == 0) sectors[2].end = length;
    if (sectors[0].start != 0 || sectors[2].end != length || sectors[0].end != sectors[1].start ||
        sectors[1].end != sectors[2].start || !(0 < sectors[0].end && sectors[0].end < sectors[1].end &&
                                              sectors[1].end < length))
      throw std::invalid_argument("Sectors must partition the lap in order");
    setDrsZones(std::move(data_.drsZones));
    const auto& pit = data_.pitLane;
    if (pit && (!validRange({pit->entry, pit->exit}) || !(pit->speedLimitKmh > 0) || !std::isfinite(pit->speedLimitKmh)))
      throw std::invalid_argument("Invalid pit zone or speed limit");
    if (data_.lapRecordRef && (!std::isfinite(*data_.lapRecordRef) || *data_.lapRecordRef <= 0))
      throw std::invalid_argument("Invalid lap record");
  }
};

inline TrackMesh TrackEngine::generateTrackMesh(float stepMeters, bool includeSurroundings) const {
  if (!std::isfinite(stepMeters) || stepMeters <= 0 || data_.totalLength / stepMeters + spans_.size() > 1000000)
    throw std::invalid_argument("Mesh step must be positive and produce at most one million sections");
  TrackMesh mesh;
  // Independent strips keep sharp edges at kerb crests and at the foot of a wall.
  const auto strip = [&](Vertex a, Vertex b, Vertex c, Vertex d, SurfaceType material) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    mesh.vertices.insert(mesh.vertices.end(), {a,b,c,d});
    const auto triangle = [&](std::uint32_t i, std::uint32_t j, std::uint32_t k) {
      const auto& v = mesh.vertices[base + i];
      const Vec3 cross = (mesh.vertices[base + j].position - v.position).cross(mesh.vertices[base + k].position - v.position);
      const double facing = cross.dot(v.normal);
      if (std::abs(facing) < 1e-12) return;  // Tapered strip ending at zero width.
      if (facing < 0) std::swap(j, k);
      mesh.indices.insert(mesh.indices.end(), {base + i, base + j, base + k});
      mesh.triangleSurfaces.push_back(material);
    };
    triangle(0,1,2);
    triangle(2,1,3);
  };

  // Split at every material boundary, and duplicate the seam for continuous longitudinal UVs.
  TrackSample prev = sample(0);
  double lastS = 0;
  for (const auto& span : spans_) {
    const double start = span.lut.front().s, end = span.lut.back().s;
    const int steps = static_cast<int>(std::ceil((end - start) / stepMeters));
    for (int i = 1; i <= steps; ++i) {
      const double s = i == steps ? end : start + (end - start) * i / steps;
      const TrackSample next = sample(s);
      const auto road = [](const TrackSample& f, double v, int side) -> Vertex {
        const double x = side < 0 ? -f.leftWidth : f.rightWidth;
        return {f.position + f.right * x, f.up, {side < 0 ? 0.0 : 1.0, v}};
      };
      strip(road(prev,lastS,-1), road(prev,lastS,1), road(next,s,-1), road(next,s,1), SurfaceType::Tarmac);
      for (int side : {-1, 1}) {
        // A cross-section goes from white line to kerb crest, outer edge, wall foot and wall top.
        const auto edge = [side](const TrackSample& f, double v, int band, int corner) -> Vertex {
          const double width = side < 0 ? f.leftWidth : f.rightWidth;
          const double kerb = f.kerbWidth;
          const double outside[] = {0, kerb / 2, kerb, kerb + f.runoffWidth, kerb + f.runoffWidth};
          const double h = corner == 4 ? 1.1 : detail::kerbHeight(outside[corner], kerb);
          const Vec3 outward = f.right * side;
          Vec3 normal = f.up;
          if (band < 2 && kerb > 0)
            normal = (f.up * (kerb / 2) + outward * (band == 0 ? -0.05 : 0.05)).normalized();
          if (band == 3) normal = outward * -1;
          return {f.position + outward * (width + outside[corner]) + f.up * h, normal, {double(corner - band), v}};
        };
        for (int band = 0; band < (includeSurroundings ? 4 : 2); ++band) {
          if (band < 2 && prev.kerbWidth == 0 && next.kerbWidth == 0) continue;
          if (band == 2 && prev.runoffWidth == 0 && next.runoffWidth == 0) continue;
          const auto material = band < 2 ? SurfaceType::Kerb : band == 2 ? prev.runoffType : SurfaceType::Wall;
          strip(edge(prev,lastS,band,band), edge(prev,lastS,band,band+1),
                edge(next,s,band,band), edge(next,s,band,band+1), material);
        }
      }
      prev = next;
      lastS = s;
    }
  }
  return mesh;
}

// Small tagged CSV dialect. No quoted fields. Numbers use a decimal point.
inline TrackDefinition readTrackCSV(std::istream& input) {
  TrackDefinition d;
  std::string line;
  std::size_t lineNumber = 0;
  bool splits = false;
  while (std::getline(input, line)) {
    ++lineNumber;
    const auto fail = [&](const std::string& why) {
      throw std::invalid_argument("CSV line " + std::to_string(lineNumber) + ": " + why);
    };
    const auto first = line.find_first_not_of(" \t\r");
    if (first == std::string::npos || line[first] == '#') continue;
    std::vector<std::string> fields;
    std::istringstream row(line);
    for (std::string field; std::getline(row, field, ',');) {
      const auto start = field.find_first_not_of(" \t\r");
      if (start == std::string::npos) fail("empty field");
      fields.push_back(field.substr(start, field.find_last_not_of(" \t\r") - start + 1));
    }
    if (line.back() == ',') fail("empty last field");
    const auto number = [&](std::size_t i) {
      std::istringstream stream(fields.at(i));
      stream.imbue(std::locale::classic());
      double value = 0;
      if (!(stream >> value) || !stream.eof() || !std::isfinite(value)) fail("invalid number " + fields[i]);
      return value;
    };
    const auto& tag = fields.front();
    if (tag == "name" && fields.size() == 2 && d.name.empty()) d.name = fields[1];
    else if (tag == "lapRecordRef" && fields.size() == 2 && !d.lapRecordRef) d.lapRecordRef = number(1);
    else if (tag == "splits" && fields.size() == 3 && !splits) {
      const double a = number(1), b = number(2);
      if (!(a > 0 && b > a)) fail("expected two increasing sector splits");
      d.sectors = {Range{0,a}, Range{a,b}, Range{b,0}};
      splits = true;
    } else if (tag == "drs" && fields.size() == 3) d.drsZones.push_back({number(1), number(2)});
    else if (tag == "pit" && fields.size() == 4 && !d.pitLane) d.pitLane = PitLane{number(1), number(2), number(3)};
    else if (tag == "node" && fields.size() == 10) {
      std::optional<SurfaceType> surface;
      for (auto type : {SurfaceType::Tarmac, SurfaceType::Kerb, SurfaceType::Grass, SurfaceType::Gravel, SurfaceType::Wall})
        if (fields[9] == surfaceName(type)) surface = type;
      if (!surface) fail("unknown surface " + fields[9]);
      d.nodes.push_back({{number(1), number(2), number(3)}, number(4), number(5), number(6),
                         number(7), number(8), *surface});
    } else fail("unknown tag, duplicate metadata or wrong field count for " + tag);
  }
  if (input.bad()) throw std::runtime_error("Error reading circuit");
  if (d.name.empty()) throw std::invalid_argument("CSV needs a name");
  return d;
}

inline TrackEngine loadTrackFromCSV(const std::string& filepath) {
  std::ifstream file(filepath);
  if (!file) throw std::runtime_error("Cannot open " + filepath);
  try {
    return TrackEngine(readTrackCSV(file));
  } catch (const std::invalid_argument& e) {
    throw std::invalid_argument(filepath + ": " + e.what());
  }
}

namespace TrackFactory {
inline TrackDefinition highSpeed() {
  TrackDefinition d;
  d.name = "Pine Valley GP";
  d.drsZones = {{50,780}, {1710,2200}};
  d.pitLane = PitLane{2700,220,80};
  const Vec3 points[] = {
    {0,0,0}, {0,1,-500}, {0,2,-800}, {8,2,-823}, {45,2,-850}, {55,2,-880},
    {55,3,-1000}, {90,5,-1090}, {200,9,-1150}, {430,16,-1150}, {550,20,-1080},
    {590,22,-960}, {590,15,-550}, {590,8,-300}, {570,7,-270}, {520,6,-240},
    {500,5,-200}, {500,2,100}, {430,0,220}, {220,-2,285}, {65,-1,210}, {0,0,100}
  };
  for (const auto& p : points)
    d.nodes.push_back({p, p.y * 0.003, 6.5, 7, 1.2, 16, p.y > 10 ? SurfaceType::Grass : SurfaceType::Gravel});
  return d;
}

inline TrackDefinition street() {
  TrackDefinition d;
  d.name = "Harbour Streets";
  d.drsZones = {{20,240}};
  d.pitLane = PitLane{1250,90,60};
  const Vec3 points[] = {
    {0,0,0}, {0,1,-260}, {10,2,-280}, {100,5,-280}, {120,7,-300}, {120,11,-390},
    {140,12,-410}, {160,12,-390}, {160,9,-240}, {175,7,-220}, {290,4,-220},
    {310,3,-200}, {310,2,-110}, {295,1,-95}, {125,0,-95}, {105,0,-75},
    {105,0,65}, {85,0,90}, {20,0,90}, {0,0,70}
  };
  for (const auto& p : points)
    d.nodes.push_back({p, -0.015, 4.6, 5.0, 0.65, 0, SurfaceType::Wall});
  return d;
}
}  // namespace TrackFactory
}  // namespace f1::track
