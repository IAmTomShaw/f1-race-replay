#include "texture.hpp"

#include <stdexcept>
#include <string>
#ifdef __EMSCRIPTEN__
#include <emscripten/html5.h>
#endif

namespace f1::gfx {
namespace {

GLuint generate(void (*make)(GLsizei, GLuint*)) {
  GLuint id = 0;
  make(1, &id);
  return id;
}

GLuint newTexture() { return generate([](GLsizei n, GLuint* ids) { glGenTextures(n, ids); }); }
GLuint newFramebuffer() { return generate([](GLsizei n, GLuint* ids) { glGenFramebuffers(n, ids); }); }
GLuint newRenderbuffer() { return generate([](GLsizei n, GLuint* ids) { glGenRenderbuffers(n, ids); }); }

/** Asks every time, because a context that was lost and restored has its extensions off again. */
bool hasExtension(const char* name) {
#ifdef __EMSCRIPTEN__
  return emscripten_webgl_enable_extension(emscripten_webgl_get_current_context(), name);
#else
  (void)name;
  return true;  // part of desktop OpenGL 4.1, or present on every GPU that has it
#endif
}

float maxAnisotropy() {
  return hasExtension("EXT_texture_filter_anisotropic") ? 16.f : 1.f;
}

void setFilter(GLenum target, GLint min, GLint mag) {
  glTexParameteri(target, GL_TEXTURE_MIN_FILTER, min);
  glTexParameteri(target, GL_TEXTURE_MAG_FILTER, mag);
}

void setWrap(GLenum target, GLint s, GLint t) {
  glTexParameteri(target, GL_TEXTURE_WRAP_S, s);
  glTexParameteri(target, GL_TEXTURE_WRAP_T, t);
}

void checkFramebuffer(const char* what) {
  const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  if (status != GL_FRAMEBUFFER_COMPLETE) throw std::runtime_error(std::string(what) + " is incomplete: " + std::to_string(status));
}

}  // namespace

Texture::Texture(GLenum kind, int w, int h) : target(kind), width(w), height(h), handle_(newTexture()) { glBindTexture(target, id()); }

void Texture::bind(int unit) const {
  glActiveTexture(GLenum(GL_TEXTURE0 + unit));
  glBindTexture(target, id());
}

TexturePtr imageTexture(const uint8_t* rgba, int width, int height, const TextureOptions& o) {
  auto texture = std::make_shared<Texture>(GL_TEXTURE_2D, width, height);
  glTexImage2D(GL_TEXTURE_2D, 0, o.isSrgb ? GL_SRGB8_ALPHA8 : GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  if (o.hasMipmaps) glGenerateMipmap(GL_TEXTURE_2D);
  setFilter(GL_TEXTURE_2D, o.hasMipmaps ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR, GL_LINEAR);
  setWrap(GL_TEXTURE_2D, o.repeatS ? GL_REPEAT : GL_CLAMP_TO_EDGE, o.repeatT ? GL_REPEAT : GL_CLAMP_TO_EDGE);
  const float anisotropy = std::min(float(o.anisotropy), maxAnisotropy());
  if (anisotropy > 1) glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, anisotropy);
  return texture;
}

TexturePtr canvasTexture(const Canvas& canvas, TextureOptions options) {
  options.isSrgb = true;
  return imageTexture(canvas.pixels().data(), canvas.width, canvas.height, options);
}

TexturePtr volumeTexture(const Bytes& values, int size) {
  auto texture = std::make_shared<Texture>(GL_TEXTURE_3D, size, size);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage3D(GL_TEXTURE_3D, 0, GL_R8, size, size, size, 0, GL_RED, GL_UNSIGNED_BYTE, values.data());
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  setFilter(GL_TEXTURE_3D, GL_LINEAR, GL_LINEAR);
  setWrap(GL_TEXTURE_3D, GL_REPEAT, GL_REPEAT);
  glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_REPEAT);
  return texture;
}

bool canDrawHalfFloat() {
  return hasExtension("EXT_color_buffer_float") || hasExtension("EXT_color_buffer_half_float");
}

RenderTarget::RenderTarget(const TargetOptions& options) : options_(options) {
  if (options_.format == PixelFormat::HalfFloat && !canDrawHalfFloat()) options_.format = PixelFormat::Bytes;
  resize(1, 1);
}

void RenderTarget::resize(int width, int height) {
  if (width == width_ && height == height_) return;
  width_ = width;
  height_ = height;
  attachTextures();
  if (options_.samples > 0) attachSamples();
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void RenderTarget::attachTextures() {
  framebuffer_ = FramebufferHandle(newFramebuffer());
  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_.id());
  if (options_.hasColor) {
    const bool isHalf = options_.format == PixelFormat::HalfFloat;
    const GLint filter = options_.isLinear ? GL_LINEAR : GL_NEAREST;
    color_ = std::make_shared<Texture>(GL_TEXTURE_2D, width_, height_);
    glTexImage2D(GL_TEXTURE_2D, 0, isHalf ? GL_RGBA16F : GL_RGBA8, width_, height_, 0, GL_RGBA, isHalf ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE, nullptr);
    setFilter(GL_TEXTURE_2D, filter, filter);
    setWrap(GL_TEXTURE_2D, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color_->id(), 0);
  } else {
    const GLenum none = GL_NONE;
    glDrawBuffers(1, &none);
    glReadBuffer(GL_NONE);
  }
  if (options_.depth != DepthKind::None) {
    const bool isCompare = options_.depth == DepthKind::Compare;
    const GLint filter = isCompare ? GL_LINEAR : GL_NEAREST;
    depth_ = std::make_shared<Texture>(GL_TEXTURE_2D, width_, height_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width_, height_, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    setFilter(GL_TEXTURE_2D, filter, filter);
    setWrap(GL_TEXTURE_2D, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
    if (isCompare) {
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    }
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth_->id(), 0);
  }
  checkFramebuffer("Render target");
}

void RenderTarget::attachSamples() {
  multisampled_ = FramebufferHandle(newFramebuffer());
  glBindFramebuffer(GL_FRAMEBUFFER, multisampled_.id());
  const auto attach = [&](RenderbufferHandle& buffer, GLenum format, GLenum point) {
    buffer = RenderbufferHandle(newRenderbuffer());
    glBindRenderbuffer(GL_RENDERBUFFER, buffer.id());
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, options_.samples, format, width_, height_);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, point, GL_RENDERBUFFER, buffer.id());
  };
  attach(colorSamples_, options_.format == PixelFormat::HalfFloat ? GL_RGBA16F : GL_RGBA8, GL_COLOR_ATTACHMENT0);
  attach(depthSamples_, GL_DEPTH_COMPONENT24, GL_DEPTH_ATTACHMENT);
  checkFramebuffer("Multisampled target");
}

void RenderTarget::bind() const {
  glBindFramebuffer(GL_FRAMEBUFFER, multisampled_ ? multisampled_.id() : framebuffer_.id());
  glViewport(0, 0, width_, height_);
}

void RenderTarget::resolve() const {
  if (!multisampled_) return;
  glBindFramebuffer(GL_READ_FRAMEBUFFER, multisampled_.id());
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer_.id());
  glBlitFramebuffer(0, 0, width_, height_, 0, 0, width_, height_, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
#ifdef __EMSCRIPTEN__
  const GLenum finished[] = {GL_COLOR_ATTACHMENT0, GL_DEPTH_ATTACHMENT};
  glInvalidateFramebuffer(GL_READ_FRAMEBUFFER, 2, finished);
#endif
  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_.id());
}

}  // namespace f1::gfx
