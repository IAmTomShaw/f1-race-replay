#pragma once
#include <cstdint>
#include <memory>

#include "canvas.hpp"
#include "gl.hpp"

namespace f1::gfx {

/** An OpenGL name that is deleted with its owner. */
template <void (*Delete)(GLuint)>
class GlHandle {
 public:
  GlHandle() = default;
  explicit GlHandle(GLuint id) : id_(id) {}
  ~GlHandle() { reset(); }
  GlHandle(GlHandle&& other) noexcept : id_(other.id_) { other.id_ = 0; }
  GlHandle& operator=(GlHandle&& other) noexcept {
    if (this != &other) {
      reset();
      id_ = other.id_;
      other.id_ = 0;
    }
    return *this;
  }
  GlHandle(const GlHandle&) = delete;
  GlHandle& operator=(const GlHandle&) = delete;

  GLuint id() const { return id_; }
  explicit operator bool() const { return id_ != 0; }
  void reset() {
    if (id_) Delete(id_);
    id_ = 0;
  }

 private:
  GLuint id_ = 0;
};

inline void deleteTexture(GLuint id) { glDeleteTextures(1, &id); }
inline void deleteBuffer(GLuint id) { glDeleteBuffers(1, &id); }
inline void deleteVertexArray(GLuint id) { glDeleteVertexArrays(1, &id); }
inline void deleteFramebuffer(GLuint id) { glDeleteFramebuffers(1, &id); }
inline void deleteRenderbuffer(GLuint id) { glDeleteRenderbuffers(1, &id); }

using TextureHandle = GlHandle<deleteTexture>;
using BufferHandle = GlHandle<deleteBuffer>;
using VertexArrayHandle = GlHandle<deleteVertexArray>;
using FramebufferHandle = GlHandle<deleteFramebuffer>;
using RenderbufferHandle = GlHandle<deleteRenderbuffer>;

struct TextureOptions {
  bool isSrgb = false;
  bool repeatS = false, repeatT = false;
  bool hasMipmaps = true;
  int anisotropy = 1;
};

class Texture {
 public:
  Texture(GLenum target, int width, int height);

  void bind(int unit) const;
  GLuint id() const { return handle_.id(); }

  const GLenum target;
  int width, height;

 private:
  TextureHandle handle_;
};

using TexturePtr = std::shared_ptr<Texture>;

/** RGBA bytes, bottom row first. */
TexturePtr imageTexture(const uint8_t* rgba, int width, int height, const TextureOptions& options);
TexturePtr canvasTexture(const Canvas& canvas, TextureOptions options = {});
/** size^3 single-channel bytes that repeat in every direction. */
TexturePtr volumeTexture(const Bytes& values, int size);

enum class PixelFormat { Bytes, HalfFloat };
enum class DepthKind { None, Texture, Compare };

struct TargetOptions {
  PixelFormat format = PixelFormat::HalfFloat;
  DepthKind depth = DepthKind::None;
  bool isLinear = true;
  int samples = 0;
  bool hasColor = true;
};

/** Something to draw into and then read as textures. */
class RenderTarget {
 public:
  explicit RenderTarget(const TargetOptions& options);

  void resize(int width, int height);
  void bind() const;
  /** Averages the samples into the textures. Needed after drawing when `samples` is set. */
  void resolve() const;

  int width() const { return width_; }
  int height() const { return height_; }
  const TexturePtr& color() const { return color_; }
  const TexturePtr& depth() const { return depth_; }

 private:
  void attachTextures();
  void attachSamples();

  TargetOptions options_;
  int width_ = 0, height_ = 0;
  TexturePtr color_, depth_;
  FramebufferHandle framebuffer_, multisampled_;
  RenderbufferHandle colorSamples_, depthSamples_;
};

/** Whether the GPU can draw into half-float textures. */
bool canDrawHalfFloat();

}  // namespace f1::gfx
