#pragma once
#include <string>
#include <unordered_map>

#include "material.hpp"

namespace f1::gfx {

/** A linked pair of shaders. Unknown uniform names are ignored, as OpenGL does. */
class Program {
 public:
  /** `defines` goes in front of both sources. Throws std::runtime_error with the compiler's message. */
  Program(const std::string& defines, const std::string& vertex, const std::string& fragment);

  void use() const { glUseProgram(program_.id()); }
  GLint location(const std::string& name);

  void set(const std::string& name, double v) { glUniform1f(location(name), float(v)); }
  void set(const std::string& name, int v) { glUniform1i(location(name), v); }
  void set(const std::string& name, Vec2 v) { glUniform2f(location(name), float(v.x), float(v.y)); }
  void set(const std::string& name, Vec3 v) { glUniform3f(location(name), float(v.x), float(v.y), float(v.z)); }
  void set(const std::string& name, Color v) { glUniform3f(location(name), float(v.r), float(v.g), float(v.b)); }
  void set(const std::string& name, const Mat4& v) { glUniformMatrix4fv(location(name), 1, GL_FALSE, v.toFloats().data()); }
  /** Sets every value; textures take texture units from `firstUnit` up. */
  void setAll(const Uniforms& uniforms, int firstUnit);

  unsigned frame = 0;  // the frame whose lights and camera are already set

 private:
  static void deleteProgram(GLuint id) { glDeleteProgram(id); }
  GlHandle<deleteProgram> program_;
  std::unordered_map<std::string, GLint> locations_;
};

/** Draws one fragment shader over a whole target. */
class ScreenPass {
 public:
  explicit ScreenPass(std::string fragment, Blending blending = Blending::None);
  /** Null draws to the window, whose size is then needed. */
  void draw(const RenderTarget* target, const Uniforms& uniforms, int width = 0, int height = 0);
  /** Draws into whatever is bound now. */
  void drawHere(const Uniforms& uniforms);

 private:
  Program program_;
  Blending blending_;
};

/** The vertex array that ScreenPass draws with: a single triangle made in the shader. */
void drawFullScreenTriangle();

}  // namespace f1::gfx
