#include "shader_library.hpp"

// The lighting model is the one three.js r187 uses for its standard and physical materials, so that
// this renderer and the JavaScript one look alike. Portions adapted from three.js:
// Copyright © 2010-2026 three.js authors, MIT licence (see THIRD_PARTY.md).

namespace f1::gfx {

const std::string kLitVertex = R"(
layout(location = 3) in vec3 color;
layout(location = 4) in mat4 instanceMatrix;
layout(location = 8) in vec3 instanceColor;
layout(location = 9) in vec3 instanceExtra;
uniform mat4 shadowMatrix;
uniform float shadowNormalBias;
#ifdef MIRROR_PASS
uniform vec3 clipNormal;
uniform float clipOffset;
out float vClipDistance;
#endif
uniform vec2 mapRepeat, normalRepeat, ormRepeat;
out vec3 vViewPosition;
out vec3 vNormal;
out vec3 vColor;
out vec4 vShadowCoord;
out vec2 vMapUv;
out vec2 vNormalUv;
out vec2 vOrmUv;
VERTEX_DECLARATIONS

void main() {
  vMapUv = uv * mapRepeat;
  vNormalUv = uv * normalRepeat;
  vOrmUv = uv * ormRepeat;
  vColor = vec3(1.0);
#ifdef VERTEX_COLORS
  vColor *= color;
#endif
#ifdef INSTANCE_COLORS
  vColor *= instanceColor;
#endif

  vec3 transformed = position;
  vec3 turned = normal;
#ifdef INSTANCED
  mat3 im = mat3(instanceMatrix);
  turned = im * (turned / vec3(dot(im[0], im[0]), dot(im[1], im[1]), dot(im[2], im[2])));
#endif
  turned = normalMatrix * turned;
  vNormal = normalize(turned);
  VERTEX_MOTION

  vec4 placed = vec4(transformed, 1.0);
#ifdef INSTANCED
  placed = instanceMatrix * placed;
#endif
#ifdef SPRITE
  vec4 seen = modelViewMatrix[3];
  seen.xy += position.xy * vec2(length(modelMatrix[0].xyz), length(modelMatrix[1].xyz));
#else
  vec4 seen = modelViewMatrix * placed;
#endif
  vViewPosition = -seen.xyz;
#ifdef MIRROR_PASS
  vClipDistance = dot(clipNormal, (modelMatrix * placed).xyz) - clipOffset;
#endif
  gl_Position = projectionMatrix * seen;

  vec3 worldNormal = normalize((vec4(turned, 0.0) * viewMatrix).xyz);
  vShadowCoord = shadowMatrix * (modelMatrix * placed + vec4(worldNormal * shadowNormalBias, 0.0));
}
)";

const std::string kLitFragment = std::string(kColorFunctions) + R"(
#define PI 3.141592653589793
#define RECIPROCAL_PI 0.3183098861837907

in vec3 vViewPosition;
#ifdef MIRROR_PASS
in float vClipDistance;
#endif
in vec3 vNormal;
in vec3 vColor;
in vec4 vShadowCoord;
in vec2 vMapUv;
in vec2 vNormalUv;
in vec2 vOrmUv;

uniform vec3 diffuse, emissive;
uniform float opacity, roughness, metalness, normalScale, alphaTest, coatRoughness;
uniform sampler2D map, normalMap, ormMap, dfgTable;
uniform samplerCube skyLight;
uniform float skyLightIntensity, skyLightLevels;
uniform sampler2DShadow sunShadowMap;
uniform bool receivesShadow;
uniform float shadowMapSize, shadowRadius, shadowBias, shadowIntensity;
uniform vec3 sunDirection, sunColor, fillDirection, fillColor;
uniform vec3 hemisphereUp, hemisphereSky, hemisphereGround;
uniform vec3 lampPosition, lampColor;
uniform float lampRange, lampDecay;
uniform vec3 fogColor;
uniform float fogDensity;

float pow2(float x) { return x * x; }
float pow4(float x) { return pow2(x * x); }

vec3 schlick(vec3 f0, float dotVH) {
  float fresnel = exp2((-5.55473 * dotVH - 6.98316) * dotVH);
  return f0 * (1.0 - fresnel) + fresnel;
}

// GGX highlight with Smith shadowing
vec3 highlight(vec3 l, vec3 v, vec3 n, vec3 f0, float rough) {
  float alpha = pow2(max(rough, 0.045));
  float a2 = pow2(alpha);
  vec3 h = normalize(l + v);
  float nl = saturate(dot(n, l)), nv = saturate(dot(n, v)), nh = saturate(dot(n, h)), vh = saturate(dot(v, h));
  float visibility = 0.5 / max(nl * sqrt(a2 + (1.0 - a2) * pow2(nv)) + nv * sqrt(a2 + (1.0 - a2) * pow2(nl)), 1e-6);
  float spread = RECIPROCAL_PI * a2 / pow2(pow2(nh) * (a2 - 1.0) + 1.0);
  return schlick(f0, vh) * (visibility * spread);
}

float sunShadow() {
  if (!receivesShadow) return 1.0;
  vec3 p = vShadowCoord.xyz / vShadowCoord.w;
  p.z += shadowBias;
  if (p.x < 0.0 || p.x > 1.0 || p.y < 0.0 || p.y > 1.0 || p.z > 1.0) return 1.0;
  float radius = shadowRadius / shadowMapSize;
  float phi = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) * 2.0 * PI;
  float lit = 0.0;
  for (int i = 0; i < 5; i++) {
    float theta = float(i) * 2.399963229728653 + phi;
    lit += texture(sunShadowMap, vec3(p.xy + vec2(cos(theta), sin(theta)) * sqrt((float(i) + 0.5) / 5.0) * radius, p.z));
  }
  return mix(1.0, lit * 0.2, shadowIntensity);
}

// Tangent frame from screen derivatives, so meshes need no tangents
mat3 tangentFrame(vec3 eye, vec3 n, vec2 uv) {
  vec3 q0 = dFdx(eye), q1 = dFdy(eye);
  vec2 st0 = dFdx(uv), st1 = dFdy(uv);
  vec3 q1perp = cross(q1, n), q0perp = cross(n, q0);
  vec3 t = q1perp * st0.x + q0perp * st1.x;
  vec3 b = q1perp * st0.y + q0perp * st1.y;
  float det = max(dot(t, t), dot(b, b));
  float k = det == 0.0 ? 0.0 : inversesqrt(det);
  return mat3(t * k, b * k, n);
}

vec3 toWorld(vec3 v) { return normalize((vec4(v, 0.0) * viewMatrix).xyz); }

vec3 skyFrom(vec3 v, vec3 n, float rough) {
  vec3 r = normalize(mix(reflect(-v, n), n, pow4(rough)));
  return textureLod(skyLight, toWorld(r), skyLightLevels * rough * (2.0 - rough)).rgb * skyLightIntensity;
}

struct Surface {
  vec3 base, matt, f0, blendedF0;
  float metal, rough, coatRough;
  vec2 dfg;
  vec3 bounceGain;
};

struct Light {
  vec3 diffuse, specular, coat;
};

void addLight(vec3 l, vec3 color, vec3 v, vec3 n, vec3 coatNormal, Surface s, inout Light light) {
  vec3 arriving = saturate(dot(n, l)) * color;
#ifdef LAMBERT
  light.diffuse += arriving * RECIPROCAL_PI * s.base;
#else
#ifdef COATED
  light.coat += saturate(dot(coatNormal, l)) * color * highlight(l, v, coatNormal, vec3(0.04), s.coatRough);
#endif
  light.specular += arriving * highlight(l, v, n, s.blendedF0, s.rough) * s.bounceGain;
  float vh = saturate(dot(v, normalize(l + v)));
  light.diffuse += arriving * RECIPROCAL_PI * s.matt * (1.0 - schlick(s.f0, vh));
#endif
}

// Light that bounces between microfacets before leaving, after Fdez-Aguera
void scattering(vec2 dfg, vec3 f0, out vec3 single, out vec3 multiple) {
  single = f0 * dfg.x + dfg.y;
  float missing = 1.0 - (dfg.x + dfg.y);
  vec3 average = f0 + (1.0 - f0) * 0.047619;
  multiple = single * average / (1.0 - missing * average) * missing;
}

vec3 finish(vec3 color) {
#ifdef TO_SCREEN
#ifdef TONE_MAPPED
  color = filmicTone(color);
#endif
  color = toSrgb(color);
#endif
  float depth = vViewPosition.z;
  return mix(color, fogColor, 1.0 - exp(-fogDensity * fogDensity * depth * depth));
}

void main() {
  vec4 base = vec4(diffuse * vColor, opacity);
#ifdef MIRROR_PASS
  if (vClipDistance < 0.0) discard;
#endif
#ifdef HAS_MAP
  base *= texture(map, vMapUv);
#endif
#ifdef ALPHA_TEST
  if (base.a < alphaTest) discard;
#endif
#ifndef TRANSPARENT
  base.a = 1.0;
#endif

#ifdef UNLIT
  fragColor = vec4(finish(base.rgb), base.a);
#else
  float facing = gl_FrontFacing ? 1.0 : -1.0;
  vec3 n = normalize(vNormal);
#ifdef DOUBLE_SIDED
  n *= facing;
#endif
  vec3 plainNormal = n;
#ifdef HAS_NORMAL_MAP
  mat3 tbn = tangentFrame(-vViewPosition, n, vNormalUv);
#ifdef DOUBLE_SIDED
  tbn[0] *= facing;
  tbn[1] *= facing;
#endif
  vec3 mapped = texture(normalMap, vNormalUv).xyz * 2.0 - 1.0;
  mapped.xy *= normalScale;
  n = normalize(tbn * mapped);
#endif
  vec3 v = normalize(vViewPosition);

  Surface s;
  s.base = base.rgb;
  s.metal = metalness;
  s.matt = base.rgb * (1.0 - metalness);
  s.f0 = vec3(0.04);
  s.blendedF0 = mix(s.f0, base.rgb, metalness);
  float rough = roughness, occlusion = 1.0;
#ifdef HAS_ORM
  vec2 packed_ = texture(ormMap, vOrmUv).rg;
  occlusion = packed_.r;
  rough *= packed_.g;
#endif
  // Roughen where the shape curves within a pixel, which stops glints from flickering
  vec3 bend = max(abs(dFdx(plainNormal)), abs(dFdy(plainNormal)));
  float bendRoughness = max(max(bend.x, bend.y), bend.z);
  s.rough = min(max(rough, 0.045) + bendRoughness, 1.0);
  s.coatRough = min(max(coatRoughness, 0.045) + bendRoughness, 1.0);
  float nv = saturate(dot(n, v));
#ifndef LAMBERT
  s.dfg = texture(dfgTable, vec2(s.rough, nv)).rg;
  s.bounceGain = 1.0 + s.blendedF0 * (1.0 / (s.dfg.x + s.dfg.y) - 1.0);
#endif

  Light direct = Light(vec3(0.0), vec3(0.0), vec3(0.0));
  if (lampColor != vec3(0.0)) {
    vec3 toLamp = lampPosition + vViewPosition;
    float d = length(toLamp);
    float falloff = 1.0 / max(pow(d, lampDecay), 0.01) * pow2(saturate(1.0 - pow4(d / lampRange)));
    addLight(normalize(toLamp), lampColor * falloff, v, n, plainNormal, s, direct);
  }
  addLight(sunDirection, sunColor * sunShadow(), v, n, plainNormal, s, direct);
  addLight(fillDirection, fillColor, v, n, plainNormal, s, direct);

  vec3 ambient = mix(hemisphereGround, hemisphereSky, 0.5 * dot(n, hemisphereUp) + 0.5);
  vec3 skyIrradiance = PI * textureLod(skyLight, toWorld(n), skyLightLevels).rgb * skyLightIntensity;
#ifdef LAMBERT
  vec3 color = direct.diffuse + (ambient + skyIrradiance) * RECIPROCAL_PI * s.base * occlusion;
#else
  vec3 single, multiple, singleMetal, multipleMetal;
  scattering(s.dfg, s.f0, single, multiple);
  scattering(s.dfg, s.base, singleMetal, multipleMetal);
  vec3 passed = s.matt * (1.0 - single - multiple);
  vec3 indirectDiffuse = (ambient + skyIrradiance) * RECIPROCAL_PI * passed * occlusion;
  vec3 indirectSpecular = skyFrom(v, n, s.rough) * mix(single, singleMetal, s.metal)
    + mix(multiple, multipleMetal, s.metal) * skyIrradiance * RECIPROCAL_PI;
#ifdef HAS_ORM
  indirectSpecular *= saturate(pow(nv + occlusion, exp2(-16.0 * s.rough - 1.0)) - 1.0 + occlusion);
#endif
  vec3 color = direct.diffuse + indirectDiffuse + direct.specular + indirectSpecular;
#ifdef COATED
  float coatView = saturate(dot(plainNormal, v));
  vec2 coatDfg = texture(dfgTable, vec2(s.coatRough, coatView)).rg;
  vec3 coatSky = skyFrom(v, plainNormal, s.coatRough) * (0.04 * coatDfg.x + coatDfg.y);
  color = color * (1.0 - schlick(vec3(0.04), coatView)) + direct.coat + coatSky;
#endif
#endif
  fragColor = vec4(finish(color + emissive), base.a);
#endif
}
)";

const std::string kDepthVertex = R"(
layout(location = 4) in mat4 instanceMatrix;
#ifdef ALPHA_TEST
uniform vec2 mapRepeat;
out vec2 vMapUv;
#endif
void main() {
#ifdef ALPHA_TEST
  vMapUv = uv * mapRepeat;
#endif
  vec4 placed = vec4(position, 1.0);
#ifdef INSTANCED
  placed = instanceMatrix * placed;
#endif
  gl_Position = projectionMatrix * modelViewMatrix * placed;
}
)";

const std::string kDepthFragment = R"(
#ifdef ALPHA_TEST
uniform sampler2D map;
uniform float alphaTest, opacity;
in vec2 vMapUv;
#endif
void main() {
#ifdef ALPHA_TEST
  if (texture(map, vMapUv).a * opacity < alphaTest) discard;
#endif
}
)";

}  // namespace f1::gfx
