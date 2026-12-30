#include "shader.hpp"

#include <stdexcept>
#include <vector>

namespace f1::gfx {
namespace {

// The effects keep the GLSL they had in three.js, which spells these the older way
constexpr const char* kVertexNames =
    "#define attribute in\n#define varying out\n#define texture2D texture\n"
    "layout(location = 0) in vec3 position;\nlayout(location = 1) in vec3 normal;\nlayout(location = 2) in vec2 uv;\n"
    "uniform mat4 modelMatrix, viewMatrix, projectionMatrix, modelViewMatrix;\nuniform mat3 normalMatrix;\nuniform vec3 cameraPosition;\n";
constexpr const char* kFragmentNames =
    "#define varying in\n#define texture2D texture\n#define gl_FragColor fragColor\n"
    "layout(location = 0) out vec4 fragColor;\nuniform mat4 viewMatrix;\nuniform vec3 cameraPosition;\n";

constexpr const char* kScreenVertex = R"(
  out vec2 vUv;
  void main() {
    vUv = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(vUv * 2.0 - 1.0, 0.0, 1.0);
  }
)";

GLuint compile(GLenum kind, const std::string& source) {
  const GLuint shader = glCreateShader(kind);
  const char* text = source.c_str();
  glShaderSource(shader, 1, &text, nullptr);
  glCompileShader(shader);
  GLint isOk = 0;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &isOk);
  if (isOk) return shader;
  std::vector<char> log(4096);
  glGetShaderInfoLog(shader, GLsizei(log.size()), nullptr, log.data());
  glDeleteShader(shader);
  throw std::runtime_error(std::string("Shader does not compile: ") + log.data());
}

}  // namespace

Program::Program(const std::string& defines, const std::string& vertex, const std::string& fragment) {
  const GLuint vs = compile(GL_VERTEX_SHADER, kShaderHeader + defines + kVertexNames + vertex);
  const GLuint fs = compile(GL_FRAGMENT_SHADER, kShaderHeader + defines + kFragmentNames + fragment);
  program_ = GlHandle<deleteProgram>(glCreateProgram());
  glAttachShader(program_.id(), vs);
  glAttachShader(program_.id(), fs);
  glLinkProgram(program_.id());
  glDeleteShader(vs);
  glDeleteShader(fs);
  GLint isOk = 0;
  glGetProgramiv(program_.id(), GL_LINK_STATUS, &isOk);
  if (isOk) return;
  std::vector<char> log(4096);
  glGetProgramInfoLog(program_.id(), GLsizei(log.size()), nullptr, log.data());
  throw std::runtime_error(std::string("Shader does not link: ") + log.data());
}

GLint Program::location(const std::string& name) {
  const auto known = locations_.find(name);
  if (known != locations_.end()) return known->second;
  return locations_[name] = glGetUniformLocation(program_.id(), name.c_str());
}

void Program::setAll(const Uniforms& uniforms, int unit) {
  for (const auto& [name, value] : uniforms) {
    if (location(name) < 0) continue;
    if (const auto* texture = std::get_if<TexturePtr>(&value)) {
      if (!*texture) continue;
      (*texture)->bind(unit);
      set(name, unit++);
      continue;
    }
    std::visit([&, &key = name](const auto& v) {
      using T = std::decay_t<decltype(v)>;
      if constexpr (std::is_same_v<T, float>) set(key, double(v));
      else if constexpr (!std::is_same_v<T, TexturePtr>) set(key, v);
    }, value);
  }
}

void drawFullScreenTriangle() {
  static GLuint vertexArray = 0;
#ifdef __EMSCRIPTEN__
  // A restored WebGL context starts without the old objects
  if (vertexArray && !glIsVertexArray(vertexArray)) vertexArray = 0;
#endif
  if (!vertexArray) glGenVertexArrays(1, &vertexArray);
  glBindVertexArray(vertexArray);
  glDrawArrays(GL_TRIANGLES, 0, 3);
}

ScreenPass::ScreenPass(std::string fragment, Blending blending) : program_("", kScreenVertex, fragment), blending_(blending) {}

void ScreenPass::draw(const RenderTarget* target, const Uniforms& uniforms, int width, int height) {
  if (target) {
    target->bind();
  } else {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width, height);
  }
  drawHere(uniforms);
}

void ScreenPass::drawHere(const Uniforms& uniforms) {
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);
  glDepthMask(GL_FALSE);
  if (blending_ == Blending::Additive) {
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ONE, GL_ONE);
  } else {
    glDisable(GL_BLEND);
  }
  program_.use();
  program_.setAll(uniforms, 0);
  drawFullScreenTriangle();
}

}  // namespace f1::gfx
