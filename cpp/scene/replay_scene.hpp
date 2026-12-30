#pragma once
#include "camera_rig.hpp"
#include "car_field.hpp"
#include "cinematic.hpp"
#include "sky.hpp"
#include "track_mesh.hpp"
#include "trackside.hpp"

namespace f1 {

/** Everything in the picture that can be switched on and off. */
enum class Feature {
  Tags, DrsZones, Corners, Trail, Crowds, Weather, Cinematic, HdriSky, SoftShadows, TerrainDeformation, Suspension,
  Bloom, Reflections, GlobalIllumination, Clouds,
};
inline constexpr int kFeatureCount = 15;

/** Text for the page or window to draw over the 3D view. */
struct Label {
  enum class Kind { Car, Corner, SafetyCar } kind;
  int index;  // car or corner
  double x, y;  // pixels from the top left
  double distance;  // from the camera, for stacking
  bool isVisible;
};

struct SuspensionReadout {
  bool isEnabled = true;
  double rideHeightMm = 0, pitchDeg = 0, rollDeg = 0, steerDeg = 0;
  std::array<double, 4> compressionMm{}, normalLoadKn{};
  int terrainImprints = 0;
};

/** Which layers are drawn, for checks. */
struct SceneParts {
  bool hasDrsZones, hasTrail, hasCrowds, hasGradientSky, hasCloudSprites, hasSoftGround, hasWater;
  int trailPoints, mirrors;
  double shutter, lowestGround, highestGround;
};

/** The whole 3D replay. Needs a current OpenGL context for its entire life. */
class ReplayScene {
 public:
  ReplayScene();

  /** Size of the view, and how many framebuffer pixels each of its pixels has. */
  void resize(double width, double height, double pixelRatio);
  /** The Blender-built car as binary glTF. Until then, and if it throws, plain cars are drawn. */
  void setCarModel(std::span<const uint8_t> glb);
  void load(const Session& session);
  void setWeather(const WeatherSample* sample) { weather_.setConditions(sample); }
  /** Moves the scene to a frame of the replay and draws it. */
  void update(const FrameWindow& window, double frameIndex, double dt, bool isAdvancing);

  void setFeature(Feature feature, bool isOn);
  bool hasFeature(Feature feature) const { return isOn_[size_t(feature)]; }
  void setCameraMode(CameraMode mode);
  void setElevationScale(double scale);
  void setCarScale(double scale);
  void selectDriver(int index);
  int selectedDriver() const { return selected_; }
  void resetTerrain() { scenery_.resetSoftGround(); }
  /** Call after a jump along the timeline, so it does not smear. */
  void resetMotion();

  void pointerDown(const gfx::PointerEvent& event);
  void pointerMove(const gfx::PointerEvent& event);
  /** Index of the car that was clicked, or -1. It is selected already. */
  int pointerUp(const gfx::PointerEvent& event);
  void wheel(double deltaY) { cameras_.controls.wheel(deltaY); }

  /** Aims the free cameras at a place. */
  void lookFrom(Vec3 position, Vec3 target);

  std::vector<Label> labels() const;
  SceneParts parts() const;
  SuspensionReadout suspension() const;

  // What the sound mix and the tests look at
  const gfx::Camera& camera() const { return cameras_.camera; }
  CameraMode cameraMode() const { return cameras_.mode(); }
  Vec3 focus() const;
  const std::vector<std::unique_ptr<CarState>>& cars() const { return cars_.cars(); }
  const SafetyCar& safetyCar() const { return safetyCar_; }
  std::vector<Vec3> audibleStands() const { return trackside_.isVisible() ? trackside_.standCentres() : std::vector<Vec3>{}; }
  const Atmosphere& atmosphere() const { return weather_.current(); }
  const gfx::Scene& scene() const { return scene_; }
  const gfx::Renderer& renderer() const { return renderer_; }
  const std::string& venueId() const { return scenery_.venueId(); }
  int particleCount() const { return particles_.count(); }
  int sparkCount() const { return sparks_.count(); }

 private:
  void rebuildTrack();
  void syncClouds();
  void moveSafetyCar(const FrameCursor& cursor, double dt);
  void growTrail(const CarState& car);
  void light(double dt);
  void draw(double dt, bool isAdvancing);
  const CarState* followed() const;
  gfx::Ray rayAt(const gfx::PointerEvent& event) const;
  void sculptAt(const gfx::PointerEvent& event);

  gfx::Renderer renderer_;
  gfx::Scene scene_;
  SurfaceLibrary surfaces_;
  CameraRig cameras_;
  WeatherFx weather_;
  HdriSky sky_;
  effects::Cinematic cinematic_;
  Particles particles_;
  Sparks sparks_;
  Trackside trackside_;
  Scenery scenery_;
  TrackMesh track_;
  CarField cars_;
  SafetyCar safetyCar_;
  gfx::NodePtr trail_;
  std::vector<Vec3> trailPoints_;

  std::optional<Session> session_;
  std::vector<Grandstand> stands_;
  std::array<bool, kFeatureCount> isOn_;
  double width_ = 1, height_ = 1;
  double elevationScale_ = 2, carScale_ = 2.2, circuitSpan_ = 1200, clock_ = 0;
  int selected_ = 0;
  bool isSculpting_ = false;
  gfx::Vec2 pressedAt_;
};

}  // namespace f1
