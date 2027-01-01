// The left column: cameras and switches, the weather, and race control's messages.
#include "hud.hpp"
#include "hud_style.hpp"
#include "weather_icon.hpp"

namespace f1::native {

namespace {

constexpr float kColumnWidth = 268;

struct CameraButton {
  CameraMode mode;
  const char *text, *hint;
};
constexpr std::array<CameraButton, 6> kCameras{{{CameraMode::Orbit, "Orbit 3D", "Free 3D Orbit (Mouse drag / wheel)"},
                                                {CameraMode::Chase, "Chase", "3rd-person Chase Cam behind selected driver"},
                                                {CameraMode::Onboard, "Onboard", "Halo / T-Cam Onboard POV"},
                                                {CameraMode::Heli, "Heli TV", "Broadcast Helicopter Camera"},
                                                {CameraMode::Top, "Top Map", "Overhead Pit Wall Map"},
                                                {CameraMode::Detail, "Car Detail", "Front three-quarter view of the selected car"}}};

struct Switch {
  Feature feature;
  const char *text, *hint;
};
constexpr std::array<Switch, kFeatureCount> kSwitches{{
    {Feature::Tags, "Driver Tags", "Shortcut: L"},
    {Feature::DrsZones, "DRS Zones", "Shortcut: D"},
    {Feature::Corners, "Turns", "Toggle corner numbers"},
    {Feature::Trail, "Trail", "Motion wake trail behind selected car"},
    {Feature::Crowds, "Crowds", "Grandstands, fans and flags"},
    {Feature::Weather, "Weather", "Rain, clouds and weather lighting in 3D"},
    {Feature::Cinematic, "Cinematic", "Tyre particles, volumetric lighting, motion blur and color grading"},
    {Feature::Bloom, "Bloom", "Glow around the sun, lamps and sparks (needs Cinematic)"},
    {Feature::Reflections, "Reflections", "Planar and screen-space reflections on the road and water (needs Cinematic)"},
    {Feature::GlobalIllumination, "Global Light", "Screen-space global illumination: bounced light and ambient occlusion (needs Cinematic)"},
    {Feature::Clouds, "3D Clouds", "Volumetric clouds that follow the weather (needs Cinematic)"},
    {Feature::HdriSky, "HDRI Sky", "Physically-based procedural HDRI sky & IBL reflections"},
    {Feature::SoftShadows, "Soft Shadows", "Focus-tracked soft PCF shadows & car contact AO"},
    {Feature::TerrainDeformation, "Terrain Deform", "Real-time wheel ruts & berms (Shift+Drag in Orbit to sculpt, Shift+Alt+Drag to raise)"},
    {Feature::Suspension, "Suspension", "4-wheel F1 spring-damper, ARB, downforce & wishbone physics"},
}};

void beginCard(const char* title) {
  ImGui::BeginChild(title, {0, 0}, ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
  label(title, 11, ink(kMuted));
}

/** A slider with its name and value above it. Returns true when it moved. */
bool scaleSlider(const char* name, double& value, double lowest, double highest, double step) {
  std::array<char, 16> text{};
  std::snprintf(text.data(), text.size(), "%.1fx", value);
  label(name, 11, ink(kMuted));
  ImGui::SameLine(ImGui::GetContentRegionAvail().x - labelWidth(text.data(), 11) + ImGui::GetStyle().WindowPadding.x);
  label(text.data(), 11);
  ImGui::SetNextItemWidth(-1);
  float raw = float(value);
  pushSlimSliders();
  const bool isMoved = ImGui::SliderFloat((std::string("##") + name).c_str(), &raw, float(lowest), float(highest), "", ImGuiSliderFlags_NoInput);
  popSlimSliders();
  if (!isMoved) return false;
  const double rounded = clamp(lowest + std::round((raw - lowest) / step) * step, lowest, highest);
  if (rounded == value) return false;
  value = rounded;
  return true;
}

void drawReading(const char* name, const std::string& value) {
  ImGui::TableNextColumn();
  label(name, 10, ink(kMuted));
  label(value, 13);
}

std::string temperature(const std::optional<double>& value) {
  std::array<char, 16> text{};
  std::snprintf(text.data(), text.size(), "%.1f°", value.value_or(0));
  return value ? text.data() : "--";
}

std::string windText(const WeatherSample& sample) {
  constexpr std::array<const char*, 8> kCompass{"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  if (!sample.windSpeed) return "--";
  std::string text = std::to_string(int(roundHalfUp(*sample.windSpeed * 3.6))) + " km/h";
  if (sample.windDirection) text += std::string(" ") + kCompass[size_t(roundHalfUp(std::fmod(std::fmod(*sample.windDirection, 360) + 360, 360) / 45)) % 8];
  return text;
}

/** The arrow shows where the wind blows to; the reading names where it comes from. */
void drawWindArrow(double fromDegrees) {
  const ImVec2 at = ImGui::GetCursorScreenPos(), c{at.x + 7, at.y + 7};
  const float a = float((fromDegrees + 180) * kPi / 180), s = std::sin(a), k = std::cos(a);
  const auto turned = [&](float x, float y) { return ImVec2{c.x + x * k - y * s, c.y + x * s + y * k}; };
  const std::array<ImVec2, 4> shape{turned(0, -6.5f), turned(4.5f, 5), turned(0, 2.4f), turned(-4.5f, 5)};
  ImGui::GetWindowDrawList()->AddConcavePolyFilled(shape.data(), int(shape.size()), ink(kCyan));
  ImGui::Dummy({16, 14});
  ImGui::SameLine(0, 4);
}

}  // namespace

void Hud::drawLeftColumn(App& app, float height) {
  ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_Border, tint(0xffffff, 0.12f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
  ImGui::SetNextWindowPos({kEdge, kColumnTop});
  ImGui::SetNextWindowSize({kColumnWidth, std::max(120.f, height)});
  ImGui::Begin("Left column", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
  ImGui::PopStyleVar(2);
  drawViewCard(app);
  drawWeatherCard(app);
  drawRaceControl(app);
  ImGui::End();
  ImGui::PopStyleColor(2);
}

void Hud::drawViewCard(App& app) {
  beginCard("3D CAMERA & VIEW");
  const float width = (ImGui::GetContentRegionAvail().x - 12) / 3;
  for (size_t i = 0; i < kCameras.size(); i++) {
    if (i % 3) ImGui::SameLine();
    if (chip(kCameras[i].text, app.scene().cameraMode() == kCameras[i].mode, kRed, kCameras[i].hint, {width, 24})) app.setCamera(kCameras[i].mode);
    mark(std::string("camera ") + kCameras[i].text);
  }
  double elevation = app.elevationScale, cars = app.carScale;
  if (scaleSlider("Elevation", elevation, 1, 5, 0.5)) app.setElevationScale(elevation);
  mark("elevation");
  if (scaleSlider("Car Scale", cars, 1, 4.5, 0.2)) app.setCarScale(cars);
  mark("car scale");
  drawToggles(app);
  ImGui::PushTextWrapPos(0);
  label(app.soundLabel.empty() ? "Sound is off: click the speaker in the playback bar, or press M" : app.soundLabel, 11, ink(kMuted));
  ImGui::PopTextWrapPos();
  ImGui::EndChild();
}

void Hud::drawToggles(App& app) {
  bool isFirst = true;
  for (const Switch& s : kSwitches) {
    if (!isFirst) flow(labelWidth(s.text, 11) + 16);
    isFirst = false;
    if (chip(s.text, app.scene().hasFeature(s.feature), kCyan, s.hint)) app.toggle(s.feature);
    mark(s.text);
  }
  flow(labelWidth("Reset Terrain", 11) + 16);
  if (chip("Reset Terrain", false, kCyan, "Restore deformed trackside terrain & gravel")) app.scene().resetTerrain();
  mark("Reset Terrain");
}

void Hud::drawWeatherCard(App& app) {
  beginCard("TRACK CONDITIONS");
  const WeatherSample* sample = app.weather();
  if (sample) {
    constexpr float kIcon = 54;
    drawWeatherIcon(*ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(), kIcon, sample->condition, ImGui::GetTime());
    ImGui::Dummy({kIcon, kIcon});
    ImGui::SameLine();
    ImGui::BeginGroup();
    const ConditionText text = describeConditions(sample->condition);
    std::string tags;
    for (const std::string& tag : text.tags) tags += (tags.empty() ? "" : " · ") + tag;
    label(text.title, 15);
    label(tags.empty() ? " " : tags, 11, ink(kMuted));
    if (sample->windDirection) drawWindArrow(*sample->windDirection);
    label(windText(*sample), 12);
    ImGui::EndGroup();
  } else {
    label("No weather data", 13);
  }
  const WeatherSample none;
  const WeatherSample& s = sample ? *sample : none;
  std::array<char, 16> rise{};
  if (app.replay()) std::snprintf(rise.data(), rise.size(), "%.1fm", app.replay()->session.bounds.maxY - app.replay()->session.bounds.minY);
  if (ImGui::BeginTable("readings", 4)) {
    drawReading("Track", temperature(s.trackTemp));
    drawReading("Air", temperature(s.airTemp));
    drawReading("Humidity", s.humidity ? std::to_string(int(roundHalfUp(*s.humidity))) + "%" : "--");
    drawReading("Elev Δ", rise.data());
    ImGui::EndTable();
  }
  ImGui::EndChild();
}

void Hud::drawRaceControl(App& app) {
  constexpr size_t kMessages = 4;
  beginCard("RACE CONTROL FEED");
  const auto messages = app.replay() ? app.replay()->messagesUntil(app.moment().timeS, kMessages) : std::vector<const RaceControlMessage*>{};
  ImGui::PushTextWrapPos(0);
  if (messages.empty()) label("Session underway — monitoring Race Control", 11, ink(kMuted));
  for (const RaceControlMessage* m : messages) {
    label(formatRaceClock(m->time), 10, ink(kAmber));
    ImGui::SameLine();
    label(m->message, 11);
  }
  ImGui::PopTextWrapPos();
  ImGui::EndChild();
}

}  // namespace f1::native
