#include "hdri_sky.hpp"

namespace f1 {
namespace {

constexpr double kSunAzimuthDeg = 49.4;
constexpr double kSkylightMuting = 0.6;

double hash3(double x, double y, double z) {
  const double n = std::sin(x * 127.1 + y * 311.7 + z * 74.7) * 43758.5453123;
  return n - std::floor(n);
}

double noise2(double x, double y) {
  const double ix = std::floor(x), iy = std::floor(y);
  const double fx = x - ix, fy = y - iy;
  const double ux = fx * fx * (3 - 2 * fx), uy = fy * fy * (3 - 2 * fy);
  return lerp(lerp(hash3(ix, iy, 0), hash3(ix + 1, iy, 0), ux), lerp(hash3(ix, iy + 1, 0), hash3(ix + 1, iy + 1, 0), ux),
              uy);
}

double fbm2(double x, double y) {
  double sum = 0, amplitude = 0.5, frequency = 1;
  for (int i = 0; i < 4; i++) {
    sum += amplitude * noise2(x * frequency, y * frequency);
    frequency *= 2.04;
    amplitude *= 0.5;
  }
  return sum;
}

Rgb muted(const Rgb& c) {
  const double luma = c[0] * 0.2126 + c[1] * 0.7152 + c[2] * 0.0722;
  return {lerp(c[0], luma, kSkylightMuting), lerp(c[1], luma, kSkylightMuting), lerp(c[2], luma, kSkylightMuting)};
}

Rgb plus(const Rgb& c, const Rgb& tint, double amount) {
  return {c[0] + amount * tint[0], c[1] + amount * tint[1], c[2] + amount * tint[2]};
}

Rgb mix(const Rgb& a, const Rgb& b, double t) { return {lerp(a[0], b[0], t), lerp(a[1], b[1], t), lerp(a[2], b[2], t)}; }

Rgb groundLight(double y, double sunDot, const HdriSkyParams& p) {
  const double t = smoothstep(0, -0.45, y);
  const Rgb horizon{p.horizon[0] * 0.55, p.horizon[1] * 0.55, p.horizon[2] * 0.55};
  const double rim = std::pow(std::max(0.0, sunDot), 6) * 0.16 * (1 - t) * p.daylight * p.sunClarity;
  return plus(mix(horizon, p.groundBounce, t), p.sunTint, rim);
}

Rgb withClouds(const Rgb& sky, Vec3 d, double sunDot, const HdriSkyParams& p) {
  const double amount = std::max(0.06 * p.daylight, p.cloudCover);
  if (d.y <= 0.025 || amount <= 0.01) return sky;
  const double projection = 1 / (d.y + 0.14);
  const double n = fbm2(d.x * projection * 0.85 + 3.1, d.z * projection * 0.85 - 1.7);
  const double threshold = lerp(0.66, 0.26, amount);
  const double density = smoothstep(threshold, threshold + 0.26, n) * smoothstep(0.025, 0.18, d.y);
  if (density <= 0.001) return sky;
  const double silver = std::pow(std::max(0.0, sunDot), 10) * 0.65 * p.sunClarity * p.daylight;
  const double base = lerp(0.045, 0.78 * p.cloudShade, p.daylight);
  const Rgb cloud = plus({base, base * 1.01, base * 1.05}, p.sunTint, silver);
  return mix(sky, cloud, clamp(density * (0.45 + 0.5 * p.cloudCover), 0, 0.92));
}

Rgb withStars(const Rgb& sky, Vec3 d, const HdriSkyParams& p) {
  if (p.daylight >= 0.35 || d.y <= 0.08) return sky;
  const double roll = hash3(std::floor(d.x * 110), std::floor(d.y * 110), std::floor(d.z * 110));
  if (roll <= 0.9945) return sky;
  const double night = (1 - p.daylight / 0.35) * (1 - p.cloudCover * 0.85);
  const double light = ((roll - 0.9945) / 0.0055) * 1.8 * night * smoothstep(0.08, 0.3, d.y);
  return plus(sky, {0.88, 0.93, 1.05}, light);
}

}  // namespace

HdriSkyParams computeHdriSky(const Atmosphere& a) {
  HdriSkyParams p{};
  p.daylight = clamp01(a.daylight);
  p.cloudCover = clamp01(a.cloudCover);
  p.cloudShade = clamp(a.cloudShade, 0.2, 1.2);
  p.rainAmount = clamp01(a.rainAmount);
  const double day = p.daylight, cover = p.cloudCover;

  const double azimuth = (kSunAzimuthDeg * kPi) / 180;
  const double elevationDeg = clamp(lerp(24, 54, day) - cover * 8 * day, 6, 82);
  const double elevation = (elevationDeg * kPi) / 180;
  p.sunDir = {std::sin(azimuth) * std::cos(elevation), std::sin(elevation), std::cos(azimuth) * std::cos(elevation)};
  p.sunClarity = (1 - cover * 0.78) * (1 - p.rainAmount * 0.65);
  p.sunRadiance = lerp(lerp(0.6, 2.8, p.sunClarity), lerp(3.5, 28.0, p.sunClarity), day);

  Rgb base;
  for (int i = 0; i < 3; i++) base[i] = std::pow(clamp01(a.skyColor[i]), 2.2);
  p.zenith = {lerp(0.008, std::max(0.04, base[0] * 0.82), day), lerp(0.015, std::max(0.09, base[1] * 0.88), day),
              lerp(0.042, std::max(0.18, base[2] * 1.06), day)};
  const double haze = (1 - cover * 0.7) * day;
  p.horizon = {lerp(0.025, lerp(base[0] * 1.15, 0.76, 0.35 * haze + 0.25), day),
               lerp(0.036, lerp(base[1] * 1.18, 0.80, 0.28 * haze + 0.25), day),
               lerp(0.068, lerp(base[2] * 1.12, 0.88, 0.20 * haze + 0.25), day)};

  const double lowSun = 1 - smoothstep(10, 42, elevationDeg);
  p.sunTint = {lerp(0.72, lerp(1.0, 1.15, lowSun), day), lerp(0.80, lerp(0.95, 0.78, lowSun), day),
               lerp(1.00, lerp(0.86, 0.52, lowSun), day)};
  p.directSunColor = {clamp01(p.sunTint[0]), clamp01(p.sunTint[1]), clamp01(p.sunTint[2])};
  p.groundBounce = {lerp(0.018, 0.11 * (1 - 0.35 * cover), day), lerp(0.022, 0.125 * (1 - 0.35 * cover), day),
                    lerp(0.030, 0.115 * (1 - 0.30 * cover), day)};
  p.envIntensity = lerp(0.42, lerp(1.18, 0.68, cover * 0.65 + p.rainAmount * 0.35), day);
  p.turbidity = lerp(2.2, 6.8, cover * 0.7 + p.rainAmount * 0.3);
  return p;
}

HdriSkyParams skylightParams(const HdriSkyParams& params) {
  HdriSkyParams light = params;
  light.zenith = muted(params.zenith);
  light.horizon = muted(params.horizon);
  return light;
}

Rgb sampleHdriRadiance(Vec3 direction, const HdriSkyParams& p) {
  const Vec3 d = normalize(direction);
  const double sunDot = clamp(dot(d, p.sunDir), -1, 1);
  if (d.y < 0) return groundLight(d.y, sunDot, p);

  const double towardsSun = std::max(0.0, sunDot);
  Rgb sky = mix(p.zenith, p.horizon, std::pow(1 - d.y, 2.35));
  const double glow = std::pow(towardsSun, 5) * (0.28 + 0.14 * p.turbidity * 0.25) * p.sunClarity +
                      std::pow(towardsSun, 48) * 1.45 * p.sunClarity;
  sky = plus(sky, p.sunTint, glow * lerp(0.18, 1.0, p.daylight));
  const double discCos = p.daylight > 0.35 ? 0.9991 : 0.99935;
  sky = plus(sky, p.sunTint, smoothstep(discCos - 0.0014, discCos + 0.0005, sunDot) * p.sunRadiance);
  sky = withStars(withClouds(sky, d, sunDot, p), d, p);
  return {std::max(0.0, sky[0]), std::max(0.0, sky[1]), std::max(0.0, sky[2])};
}

std::vector<float> buildEquirectangularHdri(int width, int height, const HdriSkyParams& params) {
  std::vector<float> data(static_cast<size_t>(width) * height * 4);
  for (int row = 0; row < height; row++) {
    const double phi = (1 - (row + 0.5) / height) * kPi;
    for (int col = 0; col < width; col++) {
      const double theta = ((col + 0.5) / width - 0.5) * 2 * kPi;
      const Rgb c = sampleHdriRadiance(
          {std::cos(theta) * std::sin(phi), std::cos(phi), std::sin(theta) * std::sin(phi)}, params);
      float* pixel = &data[(static_cast<size_t>(row) * width + col) * 4];
      for (int i = 0; i < 3; i++) pixel[i] = static_cast<float>(c[i]);
      pixel[3] = 1;
    }
  }
  return data;
}

std::string hdriStateSignature(const Atmosphere& a) {
  const auto quantized = [](double v, double step) { return std::to_string(int(roundHalfUp(clamp01(v) / step))); };
  return quantized(a.daylight, 0.05) + "|" + quantized(a.cloudCover, 0.05) + "|" + quantized(a.cloudShade, 0.1) + "|" +
         quantized(a.rainAmount, 0.1);
}

}  // namespace f1
