#pragma once
#include "cars.hpp"
#include "particles.hpp"
#include "scenery.hpp"

namespace f1 {

/** One driver's car: its skeleton, springs and where it was in the last frame. */
struct CarState {
  CarState(gfx::Node& parent, const Driver& driver, gfx::NodePtr contactShadow);

  Driver driver;
  uint32_t color;
  CarRig rig;
  SuspensionRig suspension;
  SuspensionPose pose;
  Vec3 position, forward{0, 0, 1};
  double speedKph = 0, brakePct = 0;
  int racePosition = 0;
  bool isVisible = false;

  Vec3 previousPosition, previousForward{0, 0, 1};
  double previousSpeedMs = 0;
  bool hasPrevious = false;
  track::TrackQueryResult trackQuery{};
  bool allWheelsOut = false;
};

/** Which frames of the replay buffer to blend. */
struct FrameCursor {
  FrameCursor(const FrameWindow& window, double frameIndex);
  /** Blends a field between the two frames around the cursor. */
  double blend(int slot, int field) const;
  /** The field at `frame`, or `fallback` where the buffer has no number. */
  double at(int frame, int slot, int field, double fallback) const;

  const FrameWindow& window;
  int now, next, ahead, behind;
  double alpha;
};

/** Moves every car, works its suspension and lets its wheels dig into soft ground. */
class CarField {
 public:
  explicit CarField(gfx::Node& parent);

  void rebuild(const Session& session, double scale);
  void setParts(std::vector<CarPart> parts) { fleet_.setParts(std::move(parts)); }
  void setScale(double scale);
  void setSuspensionEnabled(bool isEnabled);
  bool isSuspensionEnabled() const { return isSuspensionEnabled_; }

  struct Step {
    const FrameCursor& cursor;
    double dt, elevationScale;
    bool isAdvancing, hasSoftShadows;
    const Atmosphere& atmosphere;
    int detailDriver = -1;
  };
  void update(const Step& step, Scenery& scenery);

  const std::vector<std::unique_ptr<CarState>>& cars() const { return cars_; }
  std::vector<CarMotion> motion() const;
  int pick(const gfx::Ray& ray) const { return fleet_.pick(ray); }

 private:
  struct Wheels {
    std::array<Vec3, 4> positions;
    std::array<double, 4> fromCentre{}, halfWidth{}, roadHeights{}, kerbHits{};
  };
  void placeCar(CarState& car, int slot, const Step& step) const;
  void readTelemetry(CarState& car, int slot, const Step& step) const;
  Wheels wheelsOf(CarState& car, const Scenery& scenery) const;
  void workSuspension(CarState& car, int index, int slot, const Step& step, Scenery& scenery);
  void digIn(const CarState& car, const Wheels& wheels, double latAccel, double wetness, Scenery& scenery) const;
  gfx::NodePtr makeContactShadow() const;

  gfx::NodePtr group_;
  CarFleet fleet_;
  std::vector<std::unique_ptr<CarState>> cars_;
  std::shared_ptr<const track::TrackEngine> engine_;
  gfx::GeometryPtr shadowShape_;
  gfx::TexturePtr shadowMap_;
  double scale_ = 2.2, clock_ = 0;
  bool isSuspensionEnabled_ = true;
};

}  // namespace f1
