#include "effect_shaders.hpp"

namespace f1::effects {

const std::string kDepthHelpers = R"(
uniform sampler2D sceneDepth;
uniform mat4 inverseViewProjection;
uniform vec2 clipPlanes;

float eyeDepth(float d) {
  return clipPlanes.x * clipPlanes.y / mix(clipPlanes.y, clipPlanes.x, d);
}

vec3 worldPosition(vec2 uv, float depth) {
  vec4 p = inverseViewProjection * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
  return p.xyz / p.w;
}

float pixelNoise(vec2 pixel) {
  return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
}
)";

const std::string kBloomPrefilter = R"(
varying vec2 vUv;
uniform sampler2D source;
uniform sampler2D clouds;
uniform vec2 texel;
uniform float cloudAmount;
vec3 bright(vec2 uv) {
  vec3 c = min(texture2D(source, uv).rgb, vec3(24.0));
  float peak = max(c.r, max(c.g, c.b));
  float soft = clamp(peak - 0.70, 0.0, 0.90);
  float keep = max(soft * soft / 1.80, peak - 1.15) / max(peak, 0.0001);
  // Weighting by brightness stops single hot pixels from flickering
  return c * keep / (1.0 + peak * 0.25);
}
void main() {
  vec3 sum = bright(vUv + texel * vec2(-0.5, -0.5)) + bright(vUv + texel * vec2(0.5, -0.5))
           + bright(vUv + texel * vec2(-0.5, 0.5)) + bright(vUv + texel * vec2(0.5, 0.5));
  // Clouds in front of the sun dim its glow
  gl_FragColor = vec4(sum * 0.25 * mix(1.0, texture2D(clouds, vUv).a, cloudAmount), 1.0);
}
)";

const std::string kBloomDownsample = R"(
varying vec2 vUv;
uniform sampler2D source;
uniform vec2 texel;
void main() {
  vec3 c = texture2D(source, vUv).rgb * 4.0;
  c += texture2D(source, vUv + texel).rgb + texture2D(source, vUv - texel).rgb;
  c += texture2D(source, vUv + vec2(texel.x, -texel.y)).rgb + texture2D(source, vUv + vec2(-texel.x, texel.y)).rgb;
  gl_FragColor = vec4(c / 8.0, 1.0);
}
)";

const std::string kBloomUpsample = R"(
varying vec2 vUv;
uniform sampler2D source;
uniform vec2 texel;
void main() {
  vec3 c = texture2D(source, vUv).rgb * 4.0;
  c += 2.0 * (texture2D(source, vUv + vec2(texel.x, 0.0)).rgb + texture2D(source, vUv - vec2(texel.x, 0.0)).rgb
            + texture2D(source, vUv + vec2(0.0, texel.y)).rgb + texture2D(source, vUv - vec2(0.0, texel.y)).rgb);
  c += texture2D(source, vUv + texel).rgb + texture2D(source, vUv - texel).rgb;
  c += texture2D(source, vUv + vec2(texel.x, -texel.y)).rgb + texture2D(source, vUv + vec2(-texel.x, texel.y)).rgb;
  gl_FragColor = vec4(c / 16.0, 1.0);
}
)";

const std::string kGather = kDepthHelpers + R"(
varying vec2 vUv;
uniform sampler2D sceneColor;
uniform vec3 viewOrigin;
uniform vec2 frameSize;
uniform float pixelsPerMetre;

vec3 positionAt(vec2 uv) {
  return worldPosition(uv, texture2D(sceneDepth, uv).r);
}

// Use the neighbour on the same surface on each axis, so edges do not bend the normal
vec3 surfaceNormal(vec3 p) {
  vec2 px = 1.0 / frameSize;
  vec3 r = positionAt(vUv + vec2(px.x, 0.0)) - p, l = p - positionAt(vUv - vec2(px.x, 0.0));
  vec3 u = positionAt(vUv + vec2(0.0, px.y)) - p, d = p - positionAt(vUv - vec2(0.0, px.y));
  return normalize(cross(dot(r, r) < dot(l, l) ? r : l, dot(u, u) < dot(d, d) ? u : d));
}

void main() {
  float depth = texture2D(sceneDepth, vUv).r;
  gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0);
  if (depth >= 1.0) return;
  vec3 p = worldPosition(vUv, depth);
  float range = distance(p, viewOrigin);
  float presence = 1.0 - smoothstep(260.0, 620.0, range);
  if (presence <= 0.0) return;

  vec3 n = surfaceNormal(p);
  float reach = clamp(5.0 * pixelsPerMetre / range, 5.0, 130.0);
  float spin = pixelNoise(gl_FragCoord.xy) * 6.2831853;
  vec3 light = vec3(0.0);
  float enclosed = 0.0;
  for (int i = 0; i < 14; i++) {
    float angle = float(i) * 2.3999632 + spin;
    float radius = reach * sqrt((float(i) + 0.5) / 14.0);
    vec2 uv = vUv + vec2(cos(angle), sin(angle)) * radius / frameSize;
    float d = texture2D(sceneDepth, uv).r;
    if (d >= 1.0 || any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) continue;
    vec3 toSample = worldPosition(uv, d) - p;
    float squared = max(dot(toSample, toSample), 0.0001);
    float facing = max(0.0, dot(n, toSample) / sqrt(squared) - 0.1);
    float weight = facing / (1.0 + squared * 0.0400 * 2.0);
    enclosed += weight;
    light += min(texture2D(sceneColor, uv).rgb, vec3(4.0)) * weight;
  }
  float open = 1.0 - min(0.8, enclosed / 14.0 * 2.1);
  gl_FragColor = vec4(light / 14.0 * 2.4 * presence, mix(1.0, open, presence));
}
)";

const std::string kGatherBlur = kDepthHelpers + R"(
varying vec2 vUv;
uniform sampler2D source;
uniform vec2 direction;
void main() {
  float centre = eyeDepth(texture2D(sceneDepth, vUv).r);
  vec4 sum = texture2D(source, vUv);
  float total = 1.0;
  for (int i = -4; i <= 4; i++) {
    if (i == 0) continue;
    vec2 uv = vUv + direction * float(i);
    float gap = abs(eyeDepth(texture2D(sceneDepth, uv).r) - centre);
    float weight = exp(-float(i * i) / 10.0) * max(0.0, 1.0 - gap / (0.25 + centre * 0.025));
    sum += texture2D(source, uv) * weight;
    total += weight;
  }
  gl_FragColor = sum / total;
}
)";

const std::string kMirrorMaskVertex = R"(
varying vec3 vNormal;
uniform vec3 planeNormal;
uniform float planeOffset;
varying float planeDistance;
varying float vEye;
void main() {
  planeDistance = dot((modelMatrix * vec4(position, 1.0)).xyz, planeNormal) - planeOffset;
  vNormal = normalMatrix * normal;
  vec4 view = modelViewMatrix * vec4(position, 1.0);
  vEye = -view.z;
  gl_Position = projectionMatrix * view;
}
)";

const std::string kMirrorMaskFragment = kDepthHelpers + R"(
uniform vec2 maskSize;
uniform float shine;
uniform float planarWeight;
varying float planeDistance;
varying vec3 vNormal;
varying float vEye;
void main() {
  float seen = eyeDepth(texture2D(sceneDepth, gl_FragCoord.xy / maskSize).r);
  if (abs(seen - vEye) > 0.12 + vEye * 0.012) discard;
  vec3 n = normalize(vNormal);
  float fit = 1.0 - smoothstep(0.08, 0.65, abs(planeDistance));
  gl_FragColor = vec4((n.y < 0.0 ? -n.xz : n.xz) * 0.5 + 0.5, fit * planarWeight, shine);
}
)";

const std::string kMirrorTrace = kDepthHelpers + R"(
varying vec2 vUv;
uniform sampler2D sceneColor;
uniform sampler2D mask;
uniform sampler2D planarImage;
uniform mat4 mirrorProjection;
uniform float rainAmount, rainTime;
uniform mat4 viewProjection;
uniform vec3 viewOrigin;

float ripple(vec2 p) {
  return sin(p.x * 3.1 + sin(p.y * 2.3)) * sin(p.y * 2.7 + sin(p.x * 1.9));
}

// Expanding rings at randomized, world-locked impact sites.
vec2 impacts(vec2 p) {
  vec2 cell = floor(p);
  float seed = fract(sin(dot(cell, vec2(71.1, 113.7))) * 317.43);
  vec2 center = 0.3 + 0.4 * fract(vec2(13.7, 37.9) * seed);
  vec2 delta = fract(p) - center;
  float r = length(delta);
  float age = fract(rainTime * 2.0 + seed);
  float wave = (r - 0.29 * age) * 70.0;
  return delta / max(r, 0.001) * sin(wave) * exp(-wave * wave * 0.16) * (1.0 - age);
}

void main() {
  gl_FragColor = vec4(0.0);
  vec4 surface = texture2D(mask, vUv);
  if (surface.a < 0.02) return;
  vec3 p = worldPosition(vUv, texture2D(sceneDepth, vUv).r);
  vec3 view = p - viewOrigin;
  float range = length(view);
  view /= range;
  vec2 slope = surface.rg * 2.0 - 1.0;
  vec3 n = vec3(slope.x, sqrt(max(0.0, 1.0 - dot(slope, slope))), slope.y);
  vec2 distortion = vec2(ripple(p.xz), ripple(p.zx + 7.3)) * 0.012;
  if (rainAmount > 0.01 && range < 55.0) {
    distortion += impacts(p.xz * 1.4) * 0.12 * rainAmount * (1.0 - smoothstep(18.0, 55.0, range));
  }
  n.xz += distortion;
  n = normalize(n);
  vec3 ray = reflect(view, n);
  float fresnel = 0.05 + 0.95 * pow(1.0 - max(0.0, dot(-view, n)), 4.0);
  float strength = surface.a * mix(0.22, 1.0, fresnel);
  if (surface.b > 0.0) {
    vec4 projected = mirrorProjection * vec4(p, 1.0);
    vec2 uv = projected.xy / projected.w * 0.5 + 0.5 + distortion * 0.18;
    if (projected.w > 0.0 && all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0)))) {
      vec4 reflected = texture(planarImage, uv);
      gl_FragColor = vec4(min(reflected.rgb, vec3(12.0)), strength * surface.b * reflected.a);
      if (surface.b * reflected.a > 0.98) return;
    }
  }
  if (ray.y < 0.0) return;

  float stride = 0.25 + range * 0.006;
  float travelled = stride * (0.4 + pixelNoise(gl_FragCoord.xy));
  float before = 0.0;
  for (int i = 0; i < 44; i++) {
    vec4 clip = viewProjection * vec4(p + ray * travelled, 1.0);
    if (clip.w <= 0.0) return;
    vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return;
    float behind = clip.w - eyeDepth(texture2D(sceneDepth, uv).r);
    if (behind > 0.0 && behind < stride * 1.6 + 0.5) {
      float low = before, high = travelled;
      for (int k = 0; k < 5; k++) {
        float middle = (low + high) * 0.5;
        clip = viewProjection * vec4(p + ray * middle, 1.0);
        uv = clip.xy / clip.w * 0.5 + 0.5;
        if (clip.w > eyeDepth(texture2D(sceneDepth, uv).r)) high = middle; else low = middle;
      }
      // Skip hits on the reflecting surface itself
      if (texture2D(mask, uv).a > 0.02 && high < 1.5) return;
      vec2 border = smoothstep(vec2(0.0), vec2(0.12), uv) * smoothstep(vec2(0.0), vec2(0.12), 1.0 - uv);
      float fade = border.x * border.y * (1.0 - smoothstep(60.0, 190.0, high));
      vec4 hit = vec4(min(texture2D(sceneColor, uv).rgb, vec3(12.0)), strength * fade);
      gl_FragColor = mix(hit, gl_FragColor, gl_FragColor.a / max(strength, 0.001));
      return;
    }
    before = travelled;
    stride *= 1.09;
    travelled += stride;
  }
}
)";

const std::string kClouds = kDepthHelpers + R"(
varying vec2 vUv;
uniform sampler3D volume;
uniform vec3 viewOrigin;
uniform vec3 sunDirection;
uniform vec3 sunColor;
uniform vec3 atmosphereColor;
uniform vec2 drift;
uniform vec2 texel;
uniform float sunStrength;
uniform float daylight;
uniform float cloudCover;
uniform float cloudShade;

float density(vec3 p, bool fine) {
  float h = (p.y - 620.0) / 560.0;
  if (h <= 0.0 || h >= 1.0) return 0.0;
  vec3 q = vec3(p.x + drift.x, p.y * 1.5, p.z + drift.y);
  float shape = texture(volume, q / 3400.0).r;
  // Flat bases and rounded tops; overcast skies fill the layer more evenly
  float profile = smoothstep(0.0, 0.14, h) * smoothstep(1.0, mix(0.35, 0.6, cloudCover), h);
  float need = mix(0.66, 0.24, cloudCover);
  float d = smoothstep(need, need + 0.24, shape * mix(0.75, 1.0, profile)) * profile;
  if (fine && d > 0.0) d = max(0.0, d - (1.0 - texture(volume, q / 640.0).r) * 0.42 * (1.0 - d * 0.6));
  return d;
}

float lightThrough(vec3 p) {
  float depth = 0.0;
  float stride = 46.0;
  for (int i = 0; i < 4; i++) {
    p += sunDirection * stride;
    depth += density(p, false) * stride;
    stride *= 1.5;
  }
  // The second term is light scattered many times, which keeps thick cloud from going black
  return max(exp(-depth * 0.017), 0.3 * exp(-depth * 0.0035));
}

void main() {
  gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0);
  bool sky = texture2D(sceneDepth, vUv).r >= 1.0
    || texture2D(sceneDepth, vUv + texel).r >= 1.0 || texture2D(sceneDepth, vUv - texel).r >= 1.0
    || texture2D(sceneDepth, vUv + vec2(texel.x, -texel.y)).r >= 1.0
    || texture2D(sceneDepth, vUv + vec2(-texel.x, texel.y)).r >= 1.0;
  if (!sky) return;
  vec3 ray = normalize(worldPosition(vUv, 1.0) - viewOrigin);
  if (ray.y < 0.035) return;

  float near = 620.0 / ray.y;
  float stride = (1180.0 / ray.y - near) / 30.0;
  float t = near + stride * pixelNoise(gl_FragCoord.xy);
  float towardsSun = dot(ray, sunDirection);
  // Mostly forward scattering, for the silver lining, with a weak lobe back at the viewer
  float phase = 0.55 + 1.5 * pow(max(0.0, towardsSun), 9.0) + 0.18 * max(0.0, -towardsSun);
  vec3 sunlight = sunColor * sunStrength * phase * cloudShade;
  vec3 skylight = mix(vec3(0.012, 0.015, 0.024), atmosphereColor * 0.62 * cloudShade, daylight);

  vec3 light = vec3(0.0);
  float through = 1.0;
  for (int i = 0; i < 30; i++) {
    vec3 p = vec3(viewOrigin.x, 0.0, viewOrigin.z) + ray * t;
    float d = density(p, true);
    if (d > 0.004) {
      float h = (p.y - 620.0) / 560.0;
      float slice = 1.0 - exp(-d * min(stride, 90.0) * 0.032);
      light += (sunlight * lightThrough(p) + skylight * mix(0.55, 1.1, h)) * through * slice;
      through *= 1.0 - slice;
      if (through < 0.02) break;
    }
    t += stride;
  }
  // Distant cloud sinks into the haze
  float haze = exp(-near / 7500.0) * smoothstep(0.035, 0.11, ray.y);
  gl_FragColor = vec4(light * haze, mix(1.0, through, haze));
}
)";

}  // namespace f1::effects
