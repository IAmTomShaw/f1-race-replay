#pragma once
#include <optional>

#include "math.hpp"

namespace f1 {

struct Spark {
  Vec3 pos, vel;
  double floor = 0, age = 0, life = 1;
};

/** Sparks per second from one car: it must be fast, low on its springs, and on a dryish road. */
inline double sparkRate(double speedKph, double bottoming, double dropM, double wetness) {
  constexpr double kMinKph = 170, kFullKph = 300, kMaxPerSecond = 260;
  // How far the car sinks before its skid plank brushes the road, and before it drags
  constexpr double kTouchM = 0.048, kDragM = 0.085;
  const double speed = clamp01((speedKph - kMinKph) / (kFullKph - kMinKph));
  const double contact = std::max(clamp01(bottoming), clamp01((dropM - kTouchM) / (kDragM - kTouchM)));
  return kMaxPerSecond * speed * contact * clamp01(1 - wetness * 1.5);
}

/** The spark after dt seconds, or nothing once it has burnt out. */
inline std::optional<Spark> stepSpark(const Spark& spark, double dt) {
  constexpr double kGravity = 9.81, kBounce = 0.35;
  if (spark.age + dt >= spark.life) return std::nullopt;
  Spark next = spark;
  next.age += dt;
  next.vel.y -= kGravity * dt;
  next.pos = spark.pos + next.vel * dt;
  if (next.pos.y < spark.floor) {
    next.pos.y = spark.floor;
    next.vel.y = std::abs(next.vel.y) * kBounce;
  }
  return next;
}

}  // namespace f1
