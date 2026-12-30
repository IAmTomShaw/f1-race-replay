#include "renderer.hpp"

#include "dfg_table.hpp"
#include "shader_library.hpp"
#include "sky_lighting.hpp"

namespace f1::gfx {
namespace {

enum Unit { kMapUnit, kNormalMapUnit, kOrmUnit, kSkyUnit, kShadowUnit, kDfgUnit };

enum Flag : uint32_t {
  kInstanced = 1, kInstanceColors = 2, kVertexColors = 4, kHasMap = 8, kHasNormalMap = 16, kHasOrm = 32, kAlphaTest = 64,
  kDoubleSided = 128, kIsTransparent = 256, kIsSprite = 512, kToScreen = 1024, kToneMapped = 2048,
  kCoated = 4096, kLambert = 8192, kUnlit = 16384, kMirror = 32768,
};

constexpr std::pair<uint32_t, const char*> kDefines[] = {
    {kInstanced, "INSTANCED"}, {kInstanceColors, "INSTANCE_COLORS"}, {kVertexColors, "VERTEX_COLORS"}, {kHasMap, "HAS_MAP"},
    {kHasNormalMap, "HAS_NORMAL_MAP"}, {kHasOrm, "HAS_ORM"}, {kAlphaTest, "ALPHA_TEST"}, {kDoubleSided, "DOUBLE_SIDED"},
    {kIsTransparent, "TRANSPARENT"}, {kIsSprite, "SPRITE"}, {kToScreen, "TO_SCREEN"}, {kToneMapped, "TONE_MAPPED"},
    {kCoated, "COATED"}, {kLambert, "LAMBERT"}, {kUnlit, "UNLIT"}, {kMirror, "MIRROR_PASS"},
};

uint32_t flagsFor(const Mesh& mesh, bool isToScreen) {
  const Material& m = *mesh.material;
  uint32_t flags = 0;
  const auto set = [&](bool isOn, uint32_t flag) { flags |= isOn ? flag : 0; };
  set(mesh.instances != nullptr, kInstanced);
  set(mesh.instances && !mesh.instances->colors.empty(), kInstanceColors);
  set(m.hasVertexColors, kVertexColors);
  set(m.map != nullptr, kHasMap);
  set(m.normalMap != nullptr, kHasNormalMap);
  set(m.orm != nullptr, kHasOrm);
  set(m.alphaTest > 0, kAlphaTest);
  set(m.side == Side::Double, kDoubleSided);
  set(m.isTransparent, kIsTransparent);
  set(m.isSprite, kIsSprite);
  set(isToScreen, kToScreen);
  set(m.isToneMapped, kToneMapped);
  set(m.shading == Shading::Coated, kCoated);
  set(m.shading == Shading::Lambert, kLambert);
  set(m.shading == Shading::Unlit, kUnlit);
  return flags;
}

std::string definesFor(uint32_t flags) {
  std::string out;
  for (const auto& [flag, name] : kDefines) {
    if (flags & flag) out += std::string("#define ") + name + "\n";
  }
  return out;
}

/** Swaps the first occurrence of a placeholder. */
std::string replaced(std::string text, const std::string& placeholder, const std::string& with) {
  const size_t at = text.find(placeholder);
  return at == std::string::npos ? text : text.replace(at, placeholder.size(), with);
}

// What custom shaders can call to write a colour to a target or to the screen
const std::string kCustomOutput = std::string(kColorFunctions) + R"(
vec3 forOutput(vec3 color) {
#ifdef TO_SCREEN
#ifdef TONE_MAPPED
  color = filmicTone(color);
#endif
  color = toSrgb(color);
#endif
  return color;
}
)";

TexturePtr makeDfgTable() {
  auto table = std::make_shared<Texture>(GL_TEXTURE_2D, 16, 16);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RG16F, 16, 16, 0, GL_RG, GL_HALF_FLOAT, kDfgTable.data());
  for (const GLenum filter : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, filter, GL_LINEAR);
  for (const GLenum wrap : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTexParameteri(GL_TEXTURE_2D, wrap, GL_CLAMP_TO_EDGE);
  return table;
}

void updateBuffer(BufferHandle& buffer, const std::vector<float>& values, size_t used) {
  if (values.empty()) return;
  const bool isNew = !buffer;
  if (isNew) {
    GLuint id;
    glGenBuffers(1, &id);
    buffer = BufferHandle(id);
  }
  glBindBuffer(GL_ARRAY_BUFFER, buffer.id());
  if (isNew) glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(values.size() * 4), values.data(), GL_DYNAMIC_DRAW);
  else if (used > 0) glBufferSubData(GL_ARRAY_BUFFER, 0, GLsizeiptr(used * 4), values.data());
}

void uploadInstances(Instances& instances) {
  if (!instances.isChanged) return;
  updateBuffer(instances.matrixBuffer, instances.matrices, size_t(instances.count) * 16);
  updateBuffer(instances.colorBuffer, instances.colors, size_t(instances.count) * 3);
  updateBuffer(instances.extraBuffer, instances.extra, size_t(instances.count) * 3);
  instances.isChanged = false;
}

void pointInstanced(const BufferHandle& buffer, GLuint slot, int size, int stride, size_t offset) {
  if (!buffer) return;
  glBindBuffer(GL_ARRAY_BUFFER, buffer.id());
  glEnableVertexAttribArray(slot);
  glVertexAttribPointer(slot, size, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offset));
  glVertexAttribDivisor(slot, 1);
}

constexpr GLenum kPrimitives[] = {GL_TRIANGLES, GL_LINES, GL_LINE_STRIP, GL_POINTS};

}  // namespace

Renderer::Renderer()
    : shadowMap_({.depth = DepthKind::Compare, .hasColor = false}),
      dfgTable_(makeDfgTable()),
      noSky_(blackCube()) {
  shadowMap_.resize(kShadowMapSize, kShadowMapSize);
#ifndef __EMSCRIPTEN__
  glEnable(GL_PROGRAM_POINT_SIZE);
#endif
}

void Renderer::setWindowSize(int width, int height) {
  windowWidth_ = std::max(1, width);
  windowHeight_ = std::max(1, height);
}

void Renderer::collect(Node& node, const Frustum& frustum, const Mat4& viewProjection) {
  if (!node.isVisible) return;
  if (node.mesh && node.mesh->drawCount != 0 && !(node.mesh->instances && node.mesh->instances->count == 0)) {
    Mesh& mesh = *node.mesh;
    const Sphere& local = mesh.geometry->boundingSphere();
    const Sphere bounds{transformPoint(node.world, local.centre), local.radius * maxScale(node.world)};
    if (mesh.castsShadow) casters_.push_back({&mesh, &node.world, 0});
    if (!mesh.isCulled || mesh.material->isSprite || frustum.intersects(bounds)) {
      auto& list = mesh.material->isTransparent ? clear_ : solid_;
      list.push_back({&mesh, &node.world, transformPoint(viewProjection, bounds.centre).z});
    }
  }
  for (const NodePtr& child : node.children()) collect(*child, frustum, viewProjection);
}

void Renderer::prepareVertexArray(Mesh& mesh) {
  if (mesh.instances) uploadInstances(*mesh.instances);
  if (mesh.vertexArray) {
    mesh.geometry->uploadChanges();
    glBindVertexArray(mesh.vertexArray.id());
    return;
  }
  GLuint id;
  glGenVertexArrays(1, &id);
  mesh.vertexArray = VertexArrayHandle(id);
  glBindVertexArray(id);
  mesh.geometry->bindAttributes();
  if (!mesh.instances) return;
  for (GLuint col = 0; col < 4; col++) pointInstanced(mesh.instances->matrixBuffer, kInstanceMatrix + col, 4, 64, col * 16);
  pointInstanced(mesh.instances->colorBuffer, kInstanceColor, 3, 0, 0);
  pointInstanced(mesh.instances->extraBuffer, kExtra, 3, 0, 0);
}

void Renderer::submit(Mesh& mesh) {
  const GLenum kind = kPrimitives[int(mesh.primitive)];
  const GLsizei count = mesh.drawCount < 0 ? mesh.geometry->elementCount() : mesh.drawCount;
  const GLsizei copies = mesh.instances ? mesh.instances->count : 1;
  const bool isIndexed = !mesh.geometry->indices.empty();
  if (mesh.instances && isIndexed) glDrawElementsInstanced(kind, count, GL_UNSIGNED_INT, nullptr, copies);
  else if (mesh.instances) glDrawArraysInstanced(kind, 0, count, copies);
  else if (isIndexed) glDrawElements(kind, count, GL_UNSIGNED_INT, nullptr);
  else glDrawArrays(kind, 0, count);
  stats.drawCalls++;
  if (mesh.primitive == Primitive::Triangles) stats.triangles += int64_t(count) / 3 * copies;
}

void Renderer::drawShadows(Scene& scene) {
  const SunShadow& s = scene.sunShadow;
  const Mat4 projection = orthographic(-s.halfExtent, s.halfExtent, s.halfExtent, -s.halfExtent, s.near, s.far);
  const Mat4 view = inverse(compose(scene.sunPosition, cameraLookAt(scene.sunPosition, scene.sunTarget), {1, 1, 1}));
  const Mat4 viewProjection = projection * view;
  shadowMatrix_ = compose({0.5, 0.5, 0.5}, {}, {0.5, 0.5, 0.5}) * viewProjection;

  shadowMap_.bind();
  glDepthMask(GL_TRUE);
  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_LEQUAL);
  glDisable(GL_BLEND);
  glDisable(GL_POLYGON_OFFSET_FILL);
  glClear(GL_DEPTH_BUFFER_BIT);
  const Frustum frustum(viewProjection);
  for (const Item& item : casters_) {
    Mesh& mesh = *item.mesh;
    const Sphere& local = mesh.geometry->boundingSphere();
    if (mesh.isCulled && !frustum.intersects({transformPoint(*item.world, local.centre), local.radius * maxScale(*item.world)})) continue;
    const Material& m = *mesh.material;
    uint32_t flags = mesh.instances ? kInstanced : 0;
    if (m.alphaTest > 0 && m.map) flags |= kAlphaTest;
    auto& shader = depthPrograms_[flags];
    if (!shader) shader = std::make_unique<Program>(definesFor(flags), kDepthVertex, kDepthFragment);
    Program& program = *shader;
    program.use();
    if (flags & kAlphaTest) {
      program.set("map", kMapUnit);
      program.set("mapRepeat", m.mapRepeat);
      program.set("alphaTest", m.alphaTest);
      program.set("opacity", m.opacity);
      m.map->bind(kMapUnit);
    }
    if (program.frame != frame_) program.set("projectionMatrix", projection);
    program.frame = frame_;
    program.set("modelViewMatrix", view * *item.world);
    // Drawing the far sides of solid shapes keeps shadows off the faces that cast them
    if (mesh.material->side == Side::Double) {
      glDisable(GL_CULL_FACE);
    } else {
      glEnable(GL_CULL_FACE);
      glCullFace(mesh.material->side == Side::Front ? GL_FRONT : GL_BACK);
    }
    prepareVertexArray(mesh);
    submit(mesh);
  }
}

Program& Renderer::programFor(const Mesh& mesh, const View& view) {
  const Material& m = *mesh.material;
  // Keep discard out of opaque main-view shaders so early depth tests can run.
  const uint32_t flags = flagsFor(mesh, view.isToScreen) | (view.clip ? kMirror : 0);
  if (m.shading != Shading::Custom && m.vertexCode.empty()) {
    auto& program = programs_[flags];
    if (!program) {
      const std::string vertex = replaced(replaced(kLitVertex, "VERTEX_DECLARATIONS", ""), "VERTEX_MOTION", "");
      program = std::make_unique<Program>(definesFor(flags), vertex, kLitFragment);
    }
    return *program;
  }
  auto& program = customPrograms_[std::to_string(flags) + m.vertexCode + m.fragmentCode];
  if (program) return *program;
  if (m.shading == Shading::Custom) {
    program = std::make_unique<Program>(definesFor(flags), m.vertexCode, kCustomOutput + m.fragmentCode);
  } else {
    const std::string vertex = replaced(replaced(kLitVertex, "VERTEX_DECLARATIONS", "uniform float uTime, uWind;"), "VERTEX_MOTION", m.vertexCode);
    program = std::make_unique<Program>(definesFor(flags), vertex, kLitFragment);
  }
  return *program;
}

void Renderer::setFrameUniforms(Program& p, const View& v) {
  if (p.frame == frame_) return;
  p.frame = frame_;
  const Scene& s = v.scene;
  const auto toView = [&](Vec3 world) { return normalize(transformVector(v.view, world)); };
  p.set("viewMatrix", v.view);
  p.set("projectionMatrix", v.projection);
  p.set("cameraPosition", v.camera.position);
  if (v.clip) {
    p.set("clipNormal", v.clip->normal);
    p.set("clipOffset", v.clip->offset);
  }
  p.set("toneMappingExposure", exposure);
  p.set("fogColor", v.isToScreen ? toSrgb(s.fogColor) : s.fogColor);
  p.set("fogDensity", s.fogDensity);
  p.set("hemisphereUp", toView({0, 1, 0}));
  p.set("hemisphereSky", s.hemisphereSky * s.hemisphereIntensity);
  p.set("hemisphereGround", s.hemisphereGround * s.hemisphereIntensity);
  p.set("sunDirection", toView(s.sunPosition - s.sunTarget));
  p.set("sunColor", s.sunColor * s.sunIntensity);
  p.set("fillDirection", toView(s.fillDirection));
  p.set("fillColor", s.fillColor * s.fillIntensity);
  p.set("lampPosition", transformPoint(v.view, s.lamp.position));
  p.set("lampColor", s.lamp.color * s.lamp.intensity);
  p.set("lampRange", std::max(1e-3, s.lamp.range));
  p.set("lampDecay", s.lamp.decay);
  p.set("shadowMatrix", shadowMatrix_);
  p.set("shadowNormalBias", s.sunShadow.normalBias);
  p.set("shadowMapSize", double(kShadowMapSize));
  p.set("shadowRadius", s.sunShadow.radius);
  p.set("shadowBias", s.sunShadow.bias);
  p.set("shadowIntensity", s.sunShadow.intensity);
  p.set("skyLightIntensity", s.skyLight ? s.skyLightIntensity : 0.0);
  p.set("skyLightLevels", double(SkyLighting::kRoughestLevel));
  p.set("map", kMapUnit);
  p.set("normalMap", kNormalMapUnit);
  p.set("ormMap", kOrmUnit);
  p.set("skyLight", kSkyUnit);
  p.set("sunShadowMap", kShadowUnit);
  p.set("dfgTable", kDfgUnit);
}

void Renderer::setMaterial(Program& p, const Material& m) {
  if (m.shading == Shading::Custom) return p.setAll(m.uniforms, kDfgUnit + 1);
  p.setAll(m.uniforms, kDfgUnit + 1);
  p.set("diffuse", m.color);
  p.set("emissive", m.emissive);
  p.set("opacity", m.opacity);
  p.set("roughness", m.roughness);
  p.set("metalness", m.metalness);
  p.set("normalScale", m.normalScale);
  p.set("alphaTest", m.alphaTest);
  p.set("coatRoughness", m.coatRoughness);
  p.set("mapRepeat", m.mapRepeat);
  p.set("normalRepeat", m.normalRepeat);
  p.set("ormRepeat", m.ormRepeat);
  if (m.map) m.map->bind(kMapUnit);
  if (m.normalMap) m.normalMap->bind(kNormalMapUnit);
  if (m.orm) m.orm->bind(kOrmUnit);
}

void Renderer::applyState(const Material& m, Side side) {
  if (side == Side::Double) {
    glDisable(GL_CULL_FACE);
  } else {
    glEnable(GL_CULL_FACE);
    glCullFace(side == Side::Front ? GL_BACK : GL_FRONT);
  }
  if (m.testsDepth) glEnable(GL_DEPTH_TEST);
  else glDisable(GL_DEPTH_TEST);
  glDepthMask(m.writesDepth ? GL_TRUE : GL_FALSE);
  if (m.isTransparent && m.blending != Blending::None) {
    glEnable(GL_BLEND);
    if (m.blending == Blending::Additive) glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ONE, GL_ONE);
    else glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  } else {
    glDisable(GL_BLEND);
  }
  if (m.polygonOffset.x != 0 || m.polygonOffset.y != 0) {
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(float(m.polygonOffset.x), float(m.polygonOffset.y));
  } else {
    glDisable(GL_POLYGON_OFFSET_FILL);
  }
}

void Renderer::drawMesh(const Item& item, const View& view, Program& program, bool isNewMaterial) {
  Mesh& mesh = *item.mesh;
  const Material& material = *mesh.material;
  const Mat4 modelView = view.view * *item.world;
  program.set("modelMatrix", *item.world);
  program.set("modelViewMatrix", modelView);
  glUniformMatrix3fv(program.location("normalMatrix"), 1, GL_FALSE, normalMatrix(modelView).data());
  program.set("receivesShadow", int(mesh.receivesShadow));
  if (isNewMaterial) setMaterial(program, material);
  prepareVertexArray(mesh);
  if (material.isTransparent && material.side == Side::Double) {
    // Far faces first, so near ones blend over them
    applyState(material, Side::Back);
    submit(mesh);
    applyState(material, Side::Front);
  } else if (isNewMaterial) {
    applyState(material, material.side);
  }
  submit(mesh);
}

void Renderer::drawItems(const std::vector<Item>& items, const View& view) {
  const Material* lastMaterial = nullptr;
  const Program* lastProgram = nullptr;
  for (const Item& item : items) {
    Program& program = programFor(*item.mesh, view);
    const bool isNewProgram = &program != lastProgram;
    if (isNewProgram) {
      program.use();
      setFrameUniforms(program, view);
    }
    drawMesh(item, view, program, isNewProgram || item.mesh->material.get() != lastMaterial);
    lastProgram = &program;
    lastMaterial = item.mesh->material.get();
  }
}

void Renderer::collectAll(Scene& scene, const Mat4& viewProjection) {
  frame_++;
  stats = {};
  scene.root.updateWorld();
  solid_.clear();
  clear_.clear();
  casters_.clear();
  collect(scene.root, Frustum(viewProjection), viewProjection);
  std::stable_sort(solid_.begin(), solid_.end(), [](const Item& a, const Item& b) {
    if (a.mesh->order != b.mesh->order) return a.mesh->order < b.mesh->order;
    if (a.mesh->material != b.mesh->material) return a.mesh->material < b.mesh->material;
    return a.depth < b.depth;
  });
  std::stable_sort(clear_.begin(), clear_.end(), [](const Item& a, const Item& b) {
    return a.mesh->order != b.mesh->order ? a.mesh->order < b.mesh->order : a.depth > b.depth;
  });
}

void Renderer::renderOver(Scene& scene, const Camera& camera, const RenderTarget& target) {
  const View view{scene, camera, camera.view(), camera.projection(), false};
  collectAll(scene, view.projection * view.view);
  target.bind();
  drawItems(solid_, view);
  glBindVertexArray(0);
}

Mat4 Renderer::renderMirror(Scene& scene, const Camera& camera, const MirrorPlane& plane,
                            const Mesh& receiver, const RenderTarget& target) {
  const Mat4 flip = plane.reflection();
  Camera reflected = camera;
  reflected.position = transformPoint(flip, camera.position);
  const View view{scene, reflected, camera.view() * flip, camera.projection(), false, &plane};
  const Mat4 viewProjection = view.projection * view.view;
  collectAll(scene, viewProjection);
  std::erase_if(solid_, [&](const Item& item) {
    return item.mesh == &receiver || item.mesh->material->shading == Shading::Custom;
  });
  target.bind();
  glDepthMask(GL_TRUE);
  // Alpha zero leaves sky reflections to the prefiltered environment map.
  glClearColor(0, 0, 0, 0);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  (scene.skyLight ? scene.skyLight : noSky_)->bind(kSkyUnit);
  shadowMap_.depth()->bind(kShadowUnit);
  dfgTable_->bind(kDfgUnit);
  glFrontFace(GL_CW);
  drawItems(solid_, view);
  glFrontFace(GL_CCW);
  glBindVertexArray(0);
  return viewProjection;
}

void Renderer::render(Scene& scene, const Camera& camera, const RenderTarget* target) {
  const View view{scene, camera, camera.view(), camera.projection(), target == nullptr};
  collectAll(scene, view.projection * view.view);
  drawShadows(scene);

  if (target) {
    target->bind();
  } else {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, windowWidth_, windowHeight_);
  }
  const Color back = target ? scene.background : toSrgb(scene.background);
  glDepthMask(GL_TRUE);
  glClearColor(float(back.r), float(back.g), float(back.b), 1);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  (scene.skyLight ? scene.skyLight : noSky_)->bind(kSkyUnit);
  shadowMap_.depth()->bind(kShadowUnit);
  dfgTable_->bind(kDfgUnit);
  drawItems(solid_, view);
  drawItems(clear_, view);
  glBindVertexArray(0);
  if (target) target->resolve();
}

}  // namespace f1::gfx
