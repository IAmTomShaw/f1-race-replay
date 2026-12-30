#include "effect_shaders.hpp"
#include "shader_library.hpp"

namespace f1::effects {
namespace {

const std::string kReprojection = R"(
uniform sampler2D sceneDepth;
uniform mat4 inverseViewProjection;
uniform mat4 previousViewProjection;
uniform vec2 resolution;
uniform float shutter;

vec3 worldPosition(vec2 uv, float depth) {
  vec4 p = inverseViewProjection * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
  return p.xyz / p.w;
}

vec2 motionPixels(vec2 uv, vec3 oldWorld) {
  vec4 p = previousViewProjection * vec4(oldWorld, 1.0);
  if (p.w <= 0.0) return vec2(0.0);
  vec2 motion = (uv - (p.xy / p.w * 0.5 + 0.5)) * resolution * shutter;
  return motion * min(1.0, 18.0 / max(length(motion), 0.001));
}
)";

}  // namespace

const std::string kCarMotionVertex = R"(
layout(location = 4) in mat4 instanceMatrix;
layout(location = 9) in vec3 travel;
varying vec3 displacement;
varying vec3 center;
varying vec3 axisX;
varying vec3 axisY;
varying vec3 axisZ;
void main() {
  displacement = travel;
  center = instanceMatrix[3].xyz;
  axisX = instanceMatrix[0].xyz;
  axisY = instanceMatrix[1].xyz;
  axisZ = instanceMatrix[2].xyz;
  gl_Position = projectionMatrix * viewMatrix * instanceMatrix * vec4(position, 1.0);
}
)";

const std::string kCarMotionFragment = kReprojection + R"(
varying vec3 displacement;
varying vec3 center;
varying vec3 axisX;
varying vec3 axisY;
varying vec3 axisZ;
void main() {
  vec2 uv = gl_FragCoord.xy / resolution;
  float depth = texture2D(sceneDepth, uv).r;
  if (depth >= 1.0) discard;
  vec3 world = worldPosition(uv, depth);
  vec3 local = world - center;
  // Keep the velocity only where the opaque scene surface lies within the moving car.
  if (abs(dot(local, axisX)) > 0.5 * dot(axisX, axisX) ||
      abs(dot(local, axisY)) > 0.5 * dot(axisY, axisY) ||
      abs(dot(local, axisZ)) > 0.5 * dot(axisZ, axisZ)) discard;
  vec2 motion = motionPixels(uv, world - displacement);
  gl_FragColor = vec4(motion / 36.0 + 0.5, 1.0, 1.0);
}
)";

const std::string kComposite = std::string(gfx::kColorFunctions) + kReprojection + R"(
varying vec2 vUv;
uniform sampler2D sceneColor;
uniform sampler2D carMotion;
uniform sampler2DShadow sunDepth;
uniform mat4 sunMatrix;
uniform vec3 sunDirection;
uniform vec3 sunColor;
uniform vec3 atmosphereColor;
uniform vec3 viewOrigin;
uniform vec3 cameraTravel;
uniform vec2 clipPlanes;
uniform float groundHeight;
uniform float hazeDensity;
uniform float daylight;
uniform float sunStrength;
uniform float cloudCover;
uniform float wetness;
uniform sampler2D bounceLight;
uniform sampler2D reflections;
uniform sampler2D bloom;
uniform sampler2D clouds;
uniform float bounceAmount;
uniform float reflectionAmount;
uniform float bloomAmount;
uniform float cloudAmount;

float eyeDepth(float d) {
  float n = clipPlanes.x, f = clipPlanes.y;
  return n * f / mix(f, n, d);
}

vec3 blurredColor(float depth, vec3 world) {
  vec3 base = texture2D(sceneColor, vUv).rgb;
  if (shutter == 0.0) return base;
  vec3 oldWorld = world - (depth >= 1.0 ? cameraTravel : vec3(0.0));
  vec2 velocity = motionPixels(vUv, oldWorld);
  vec4 car = texture2D(carMotion, vUv);
  if (car.b > 0.5) velocity = (car.rg - 0.5) * 36.0;
  if (length(velocity) < 0.75) return base;

  float centerDepth = eyeDepth(depth);
  float total = 1.0;
  vec2 stepUV = velocity / resolution / 6.0;
  for (int i = -3; i <= 3; i++) {
    if (i == 0) continue;
    vec2 uv = clamp(vUv + float(i) * stepUV, vec2(0.0), vec2(1.0));
    float sampleDepth = eyeDepth(texture2D(sceneDepth, uv).r);
    float weight = 1.0 - smoothstep(0.6, 3.0, abs(sampleDepth - centerDepth) / max(1.0, centerDepth * 0.045));
    base += texture2D(sceneColor, uv).rgb * weight;
    total += weight;
  }
  return base / total;
}

float sunlightAt(vec3 p) {
  vec3 uvz = (sunMatrix * vec4(p, 1.0)).xyz;
  if (any(lessThan(uvz, vec3(0.0))) || any(greaterThan(uvz, vec3(1.0)))) return 1.0;
  return texture(sunDepth, vec3(uvz.xy, uvz.z - 0.0008));
}

// Adds the light other surfaces bounce here, and darkens corners the sky cannot reach.
vec3 bounce(vec3 color) {
  vec4 gi = texture2D(bounceLight, vUv);
  float luma = dot(color, vec3(0.2126, 0.7152, 0.0722));
  vec3 surfaceTint = color / (luma + 0.22); // stands in for the albedo, which is not stored
  vec3 lit = color * mix(1.0, gi.a, 0.8) + gi.rgb * surfaceTint * 0.55;
  return mix(color, lit, bounceAmount);
}

// Averages out the noise that hides the steps of the cloud march
vec4 softCloud() {
  vec2 px = 1.0 / vec2(textureSize(clouds, 0));
  vec4 sum = vec4(0.0);
  for (int y = -1; y <= 1; y++) {
    for (int x = -1; x <= 1; x++) sum += texture2D(clouds, vUv + vec2(x, y) * px * 1.35);
  }
  return sum / 9.0;
}

vec3 reflectScene(vec3 color) {
  vec2 px = 1.5 / resolution;
  vec4 sum = texture2D(reflections, vUv) * 2.0;
  sum += texture2D(reflections, vUv + vec2(px.x, px.y * 2.0)) + texture2D(reflections, vUv - vec2(px.x, px.y * 2.0));
  sum += texture2D(reflections, vUv + vec2(-px.x, px.y * 4.0)) + texture2D(reflections, vUv - vec2(-px.x, px.y * 4.0));
  sum /= 6.0;
  return mix(color, sum.rgb, clamp(sum.a, 0.0, 0.9) * reflectionAmount);
}

vec3 scatterLight(vec3 color, vec3 world) {
  vec3 path = world - viewOrigin;
  float distanceToSurface = length(path);
  vec3 ray = path / max(distanceToSurface, 0.001);
  float low = groundHeight - 18.0;
  float high = groundHeight + 230.0;
  float slope = abs(ray.y) < 0.0001 ? 0.0001 : ray.y;
  float a = (low - viewOrigin.y) / slope;
  float b = (high - viewOrigin.y) / slope;
  float start = max(0.0, min(a, b));
  float end = min(min(distanceToSurface, max(a, b)), start + 1800.0);
  if (end <= start) return color;

  const int STEPS = 8;
  float stepLength = (end - start) / float(STEPS);
  float jitter = fract(fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))) * 52.9829189);
  float alignment = max(0.0, dot(ray, sunDirection));
  float phase = 0.22 + 0.95 * pow(alignment, 5.0);
  vec3 ambient = atmosphereColor * mix(0.25, 0.58, daylight);
  float direct = sunStrength * phase * mix(1.0, 0.16, cloudCover) * daylight;
  vec3 sun = sunColor * direct;
  float transmittance = 1.0;
  vec3 light = vec3(0.0);

  for (int i = 0; i < STEPS; i++) {
    vec3 point = viewOrigin + ray * (start + (float(i) + jitter) * stepLength);
    float heightDensity = exp(-max(0.0, point.y - groundHeight) / 58.0);
    float slice = 1.0 - exp(-heightDensity * hazeDensity * stepLength);
    float lit = direct > 0.002 ? sunlightAt(point) : 0.0;
    light += (ambient + sun * lit) * transmittance * slice;
    transmittance *= 1.0 - slice;
  }
  return color * transmittance + light;
}

void main() {
  float depth = texture2D(sceneDepth, vUv).r;
  vec3 world = worldPosition(vUv, depth);
  vec3 color = blurredColor(depth, world);
  if (depth >= 1.0) {
    vec4 cloud = softCloud();
    color = mix(color, color * cloud.a + cloud.rgb, cloudAmount);
  } else {
    color = reflectScene(bounce(color));
  }
  color = scatterLight(color, world);
  color += texture2D(bloom, vUv).rgb * bloomAmount;

  // Split-toning in linear light, then the renderer's filmic tone curve and sRGB output.
  float luma = dot(color, vec3(0.2126, 0.7152, 0.0722));
  float midtones = smoothstep(0.015, 0.55, luma);
  color = mix(vec3(luma), color, mix(1.05, 0.86, wetness * 0.75 + (1.0 - daylight) * 0.25));
  color *= mix(vec3(0.86, 0.98, 1.15), vec3(1.08, 1.015, 0.93),
               midtones * daylight * (1.0 - wetness * 0.75));
  gl_FragColor = vec4(toSrgb(filmicTone(max(color, vec3(0.0)))), 1.0);
}
)";

}  // namespace f1::effects
