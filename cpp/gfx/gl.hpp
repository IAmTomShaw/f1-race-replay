#pragma once
// One set of OpenGL calls for both builds: WebGL 2 in the browser, OpenGL 4.1 core on the desktop.

#ifdef __EMSCRIPTEN__
#include <GLES3/gl3.h>
#elif defined(__APPLE__)
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl3.h>
#else
#define GL_GLEXT_PROTOTYPES
#include <GL/glcorearb.h>
#endif

#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#endif

namespace f1::gfx {

/** Goes in front of every shader. The defines let shaders keep the older GLSL spelling. */
inline constexpr const char* kShaderHeader =
#ifdef __EMSCRIPTEN__
    "#version 300 es\n"
    "precision highp float;\nprecision highp int;\nprecision highp sampler2D;\nprecision highp samplerCube;\n"
    "precision highp sampler3D;\nprecision highp sampler2DShadow;\n";
#else
    "#version 410 core\n";
#endif

}  // namespace f1::gfx
