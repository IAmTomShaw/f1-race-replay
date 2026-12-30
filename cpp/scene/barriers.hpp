#pragma once
#include "terrain.hpp"

namespace f1 {

using HeightAt = std::function<double(double x, double z)>;

/** Walls, guardrails, catch fencing, run-off areas and marshal shelters along both edges of the road. */
void addCircuitBarriers(gfx::Node& group, SurfaceLibrary& surfaces, const Track& track, const CircuitDetails& details,
                        const HeightAt& heightAt, const std::vector<Site>& obstacles, std::optional<double> waterLevel);

/** Buildings and structures that stand at particular corners. Returns every site now taken. */
struct ObjectContext {
  HeightAt heightAt;
  double roadClearance = 0, wallOffset = 0;
  std::vector<Site> sites;
  const std::vector<Grandstand>& stands;
  std::optional<double> waterLevel;
};
std::vector<Site> addTrackObjects(gfx::Node& group, const Track& track, const std::vector<TrackObject>& objects, const ObjectContext& context);

/** Radius to keep clear, or 0 for an unknown landmark. */
double landmarkRadius(const std::string& name);
gfx::NodePtr buildLandmark(const std::string& name);

}  // namespace f1
