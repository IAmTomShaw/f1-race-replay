#include "sky_lighting.hpp"

// Same method and sample counts as PMREMGenerator in three.js r187 (MIT licence, see THIRD_PARTY.md).

namespace f1::gfx {
namespace {

constexpr int kGgxSamples = 256;
constexpr int kIntegrationSize = 16;
constexpr int kIntegratedLevels = 3;

const std::string kDirection = R"(
  #define PI 3.141592653589793
  in vec2 vUv;
  uniform vec3 faceRight, faceUp, faceOut;
  vec3 pixelDirection() {
    vec2 p = vUv * 2.0 - 1.0;
    return normalize(faceOut + faceRight * p.x + faceUp * p.y);
  }
)";

const std::string kToCube = kDirection + R"(
  uniform sampler2D envMap;
  vec3 look(vec3 d) {
    d = normalize(d);
    return textureLod(envMap, vec2(atan(d.z, d.x) * 0.15915494309189535 + 0.5, asin(clamp(d.y, -1.0, 1.0)) * 0.3183098861837907 + 0.5), 0.0).rgb;
  }
  void main() {
    vec3 d = pixelDirection();
    vec3 dx = dFdx(d) * 0.25, dy = dFdy(d) * 0.25;
    fragColor = vec4((look(d - dx - dy) + look(d + dx - dy) + look(d - dx + dy) + look(d + dx + dy)) * 0.25, 1.0);
  }
)";

const std::string kSharp = kDirection + R"(
  uniform samplerCube envMap;
  uniform float roughness, lodBias;
  uniform int sampleCount;
  float reversedBits(uint b) {
    b = (b << 16u) | (b >> 16u);
    b = ((b & 0x55555555u) << 1u) | ((b & 0xAAAAAAAAu) >> 1u);
    b = ((b & 0x33333333u) << 2u) | ((b & 0xCCCCCCCCu) >> 2u);
    b = ((b & 0x0F0F0F0Fu) << 4u) | ((b & 0xF0F0F0F0u) >> 4u);
    b = ((b & 0x00FF00FFu) << 8u) | ((b & 0xFF00FF00u) >> 8u);
    return float(b) * 2.3283064365386963e-10;
  }
  void main() {
    vec3 n = pixelDirection();
    if (roughness < 0.001) {
      fragColor = vec4(textureLod(envMap, n, 0.0).rgb, 1.0);
      return;
    }
    float alpha = roughness * roughness;
    float alpha2 = alpha * alpha;
    vec3 t = normalize(cross(abs(n.z) < 0.999 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0), n));
    vec3 b = cross(n, t);
    vec3 sum = vec3(0.0);
    float total = 0.0;
    for (int i = 0; i < sampleCount; i++) {
      float x = float(i) / float(sampleCount);
      float invQ = 1.0 / (1.0 - x + alpha2 * x);
      float nl = (1.0 - x - alpha2 * x) * invQ;
      if (nl <= 0.0) continue;
      float phi = 2.0 * PI * reversedBits(uint(i));
      float s = 2.0 * alpha * sqrt(x * (1.0 - x)) * invQ;
      vec3 l = n * nl + (t * cos(phi) + b * sin(phi)) * s;
      sum += textureLod(envMap, l, max(log2(alpha2 * invQ) + lodBias, 0.0)).rgb * nl;
      total += nl;
    }
    fragColor = vec4(sum / total, 1.0);
  }
)";

// Adds up every texel of a small copy of the sky: no noise at high roughness
const std::string kRough = kDirection + R"(
  uniform samplerCube envMap;
  uniform float roughness, sourceLod;
  uniform int sourceSize;
  void main() {
    vec3 n = pixelDirection();
    float alpha2 = pow(roughness, 4.0);
    float texel = 2.0 / float(sourceSize);
    vec3 sum = vec3(0.0);
    float total = 0.0;
    for (int face = 0; face < 3; face++) {
      for (int y = 0; y < sourceSize; y++) {
        for (int x = 0; x < sourceSize; x++) {
          vec2 p = (vec2(x, y) + 0.5) * texel - 1.0;
          vec3 l = face == 0 ? vec3(1.0, p) : (face == 1 ? vec3(p.x, 1.0, p.y) : vec3(p, 1.0));
          float invDistance = inversesqrt(1.0 + dot(p, p));
          float nl = dot(n, l);
          l *= nl < 0.0 ? -1.0 : 1.0;
          nl = abs(nl) * invDistance;
          float d = 1.0 + alpha2 + (alpha2 - 1.0) * nl;
          float weight = nl * invDistance * invDistance * invDistance / (d * d);
          sum += textureLod(envMap, l, sourceLod).rgb * weight;
          total += weight;
        }
      }
    }
    fragColor = vec4(sum / total, 1.0);
  }
)";

struct Face {
  Vec3 right, up, out;
};

// OpenGL's cube map faces, written as the directions of their texture axes
constexpr Face kFaces[6] = {
    {{0, 0, -1}, {0, -1, 0}, {1, 0, 0}}, {{0, 0, 1}, {0, -1, 0}, {-1, 0, 0}},
    {{1, 0, 0}, {0, 0, 1}, {0, 1, 0}},   {{1, 0, 0}, {0, 0, -1}, {0, -1, 0}},
    {{1, 0, 0}, {0, -1, 0}, {0, 0, 1}},  {{-1, 0, 0}, {0, -1, 0}, {0, 0, -1}},
};

TexturePtr newCube(int size, int levels, bool isSampledSmoothly) {
  auto cube = std::make_shared<Texture>(GL_TEXTURE_CUBE_MAP, size, size);
  const bool isHalf = canDrawHalfFloat();
  for (int level = 0; level < levels; level++) {
    for (GLenum face = 0; face < 6; face++) {
      glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, level, isHalf ? GL_RGBA16F : GL_RGBA8, size >> level, size >> level, 0, GL_RGBA, isHalf ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE, nullptr);
    }
  }
  glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, levels - 1);
  glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, isSampledSmoothly ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
  glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  return cube;
}

TexturePtr floatImage(const std::vector<float>& rgba, int width, int height) {
  auto texture = std::make_shared<Texture>(GL_TEXTURE_2D, width, height);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, rgba.data());
  for (const GLenum filter : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, filter, GL_LINEAR);
  for (const GLenum wrap : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTexParameteri(GL_TEXTURE_2D, wrap, GL_CLAMP_TO_EDGE);
  return texture;
}

}  // namespace

SkyLighting::SkyLighting() : toCube_(kToCube), sharp_(kSharp), rough_(kRough) {
#ifndef __EMSCRIPTEN__
  glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
#endif
  GLuint id;
  glGenFramebuffers(1, &id);
  framebuffer_ = FramebufferHandle(id);
}

void SkyLighting::drawFaces(const Texture& target, int level, ScreenPass& pass, Uniforms uniforms) {
  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_.id());
  glViewport(0, 0, target.width >> level, target.height >> level);
  for (GLenum face = 0; face < 6; face++) {
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, target.id(), level);
    uniforms["faceRight"] = kFaces[face].right;
    uniforms["faceUp"] = kFaces[face].up;
    uniforms["faceOut"] = kFaces[face].out;
    pass.drawHere(uniforms);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

TexturePtr SkyLighting::build(const std::vector<float>& equirect, int width, int height) {
  const int sourceLevels = int(std::log2(kFaceSize)) + 1;
  if (!source_) source_ = newCube(kFaceSize, sourceLevels, true);
  drawFaces(*source_, 0, toCube_, {{"envMap", floatImage(equirect, width, height)}});
  source_->bind(0);
  glGenerateMipmap(GL_TEXTURE_CUBE_MAP);

  TexturePtr result = newCube(kFaceSize, kRoughestLevel + 1, true);
  for (int level = 0; level <= kRoughestLevel; level++) {
    const double roughness = 1 - std::sqrt(1 - double(level) / kRoughestLevel);
    if (level > kRoughestLevel - kIntegratedLevels) {
      drawFaces(*result, level, rough_, {{"envMap", source_}, {"roughness", float(roughness)}, {"sourceSize", kIntegrationSize}, {"sourceLod", float(std::log2(kFaceSize / kIntegrationSize))}});
      continue;
    }
    // Read a blurrier level where samples are far apart, so their number does not show
    const double bias = roughness > 0 ? std::log2(kFaceSize) + 0.5 * std::log2(6 / (kGgxSamples * std::pow(roughness, 4))) + 0.5 : 0;
    drawFaces(*result, level, sharp_, {{"envMap", source_}, {"roughness", float(roughness)}, {"lodBias", float(bias)}, {"sampleCount", kGgxSamples}});
  }
  return result;
}

TexturePtr blackCube() {
  auto cube = std::make_shared<Texture>(GL_TEXTURE_CUBE_MAP, 1, 1);
  const uint8_t black[4] = {0, 0, 0, 255};
  for (GLenum face = 0; face < 6; face++) glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, black);
  glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  return cube;
}

}  // namespace f1::gfx
