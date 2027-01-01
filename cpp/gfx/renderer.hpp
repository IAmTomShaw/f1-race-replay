#pragma once
#include "node.hpp"
#include "shader.hpp"

namespace f1::gfx {

struct RenderStats {
  int drawCalls = 0;
  int64_t triangles = 0;
};

/** Draws a Scene: sun shadows first, then solid things front to back, then see-through ones. */
class Renderer {
 public:
  static constexpr int kShadowMapSize = 2048;

  Renderer();

  /** Null draws to the window, tone mapped and in sRGB; targets get linear light. */
  void render(Scene& scene, const Camera& camera, const RenderTarget* target);
  /** Mirror opaque geometry using the sun depth from the main view. */
  Mat4 renderMirror(Scene& scene, const Camera& camera, const MirrorPlane& plane,
                    const Mesh& receiver, const RenderTarget& target);
  /** Adds an unlit scene to a target without clearing it or redrawing shadows. */
  void renderOver(Scene& scene, const Camera& camera, const RenderTarget& target);
  void setWindowSize(int width, int height);

  int windowWidth() const { return windowWidth_; }
  int windowHeight() const { return windowHeight_; }
  const TexturePtr& shadowDepth() const { return shadowMap_.depth(); }
  /** World space to shadow map coordinates (0..1), for the last frame. */
  const Mat4& shadowMatrix() const { return shadowMatrix_; }

  double exposure = 1.12;
  RenderStats stats;  // of the last call to render()

 private:
  struct Item {
    Mesh* mesh;
    const Mat4* world;
    double depth;
  };
  struct View {
    const Scene& scene;
    const Camera& camera;
    Mat4 view, projection;
    bool isToScreen;
    const MirrorPlane* clip = nullptr;
  };

  void collectAll(Scene& scene, const Mat4& viewProjection);
  void collect(Node& node, const Frustum& frustum, const Mat4& viewProjection);
  void drawShadows(Scene& scene);
  void drawItems(const std::vector<Item>& items, const View& view);
  void drawMesh(const Item& item, const View& view, Program& program, bool isNewMaterial);
  Program& programFor(const Mesh& mesh, const View& view);
  void setFrameUniforms(Program& program, const View& view);
  void setMaterial(Program& program, const Material& material);
  void applyState(const Material& material, Side side);
  void submit(Mesh& mesh);
  static void prepareVertexArray(Mesh& mesh);

  std::unordered_map<uint32_t, std::unique_ptr<Program>> programs_;
  std::unordered_map<std::string, std::unique_ptr<Program>> customPrograms_;
  std::unordered_map<uint32_t, std::unique_ptr<Program>> depthPrograms_;
  RenderTarget shadowMap_;
  Mat4 shadowMatrix_;
  TexturePtr dfgTable_, noSky_;
  std::vector<Item> solid_, clear_, casters_;
  unsigned frame_ = 0;
  int windowWidth_ = 1, windowHeight_ = 1;
};

}  // namespace f1::gfx
