#pragma once

#include "engine/Platform.hpp"
#include "game/GameState.hpp"
#include "math/Math.hpp"
#include "render/Mesh.hpp"
#include "render/Shader.hpp"
#include "render/Texture.hpp"
#include <array>
#include <vector>

namespace mr {

struct Camera {
    Vec3 target{0.0f, 1.5f, 9.0f};
    float yaw = 0.0f;       // Radians around Y (0 = looking North -Z)
    float pitch = 0.34f;    // Heroic FF7 Remake action-RPG elevation
    float distance = 8.6f;  // Closer framing so hero & combat pop on phone screens
    float fovDeg = 52.0f;

    Vec3 eyePos() const;
    Mat4 viewMatrix() const;
    Mat4 projMatrix(float aspect) const;
};

struct ProjectedLabel {
    Vec2 screenPos;
    std::string text;
    Vec3 color;
    float alpha = 1.0f;
    bool isBig = false;
};

class Renderer {
public:
    Renderer() = default;
    ~Renderer();

    bool init(int width, int height);
    void resize(int width, int height);
    void destroy();

    void updateCamera(const GameState& state, float dt);
    void render(const GameState& state);

    void orbitCamera(float deltaYaw, float deltaPitch);
    void zoomCamera(float deltaDist);
    bool screenToWorld(float sx, float sy, Vec3& outWorld) const;
    bool projectToScreen(const Vec3& worldPos, Vec2& outScreen) const;

    const Camera& camera() const { return cam_; }
    int width() const { return width_; }
    int height() const { return height_; }
    const std::vector<ProjectedLabel>& projectedFloating() const { return projectedFloating_; }

private:
    struct MaterialParams {
        MaterialTex tex = MaterialTex::White;
        Vec3 tint{1.0f, 1.0f, 1.0f};
        Vec3 emissive{0.0f, 0.0f, 0.0f};
        float metallic = 0.08f;
        float roughness = 0.65f;
        float uvScale = 1.0f;
        float normalStrength = 0.7f;
        float rimStrength = 0.15f;
    };

    struct PointLight {
        Vec3 pos;
        Vec3 color;
        float intensity = 0.0f;
        float radius = 12.0f;
    };

    int width_ = 1280;
    int height_ = 720;
    Camera cam_;
    float savedGameDist_ = 8.6f;
    float savedGamePitch_ = 0.34f;
    Mat4 viewMat_;
    Mat4 projMat_;
    Mat4 vpMat_;
    Mat4 lightVP_;

    // Shaders
    Shader pbrShader_;
    Shader shadowShader_;
    Shader skyShader_;
    Shader waterShader_;
    Shader vfxShader_;
    Shader bloomExtractShader_;
    Shader blurShader_;
    Shader compositeShader_;

    // Offscreen FBOs
    GLuint shadowFbo_ = 0;
    GLuint shadowTex_ = 0;
    static constexpr int SHADOW_RES = 1024;

    GLuint sceneFbo_ = 0;
    GLuint sceneColorTex_ = 0;
    GLuint sceneDepthRbo_ = 0;
    GLuint bloomFbo_[2] = {0, 0};
    GLuint bloomTex_[2] = {0, 0};
    int bloomW_ = 1;
    int bloomH_ = 1;
    bool postProcessReady_ = false;

    // Assets & Sculpted Meshes
    TextureLibrary textures_;
    Mesh terrainMesh_;
    Mesh waterMesh_;
    Mesh boxMesh_;
    Mesh cylMesh_;
    Mesh coneMesh_;
    Mesh capsuleMesh_;
    Mesh sphereMesh_;
    Mesh torusMesh_;
    Mesh crystalMesh_;
    Mesh ringMesh_;
    Mesh slashMesh_;

    // Sculpted FF7 Remake character, gear & nature meshes
    Mesh torsoMesh_;
    Mesh headMesh_;
    Mesh pauldronMesh_;
    Mesh capeMesh_;
    std::array<Mesh, 4> hairMeshes_;
    Mesh busterSwordMesh_;
    Mesh katanaMesh_;
    Mesh knightSwordMesh_;
    Mesh makoShieldMesh_;
    Mesh makoStaffMesh_;
    Mesh treeTrunkMesh_;
    Mesh treeCanopyMesh_;
    Mesh boulderMesh_;
    Mesh lanternMesh_;
    Mesh quadMesh_;

    std::vector<ProjectedLabel> projectedFloating_;
    bool shadowPass_ = false;

    bool initShaders();
    bool initShadowMap();
    void initPostProcess(int w, int h);
    void destroyPostProcess();

    void drawMesh(const Mesh& mesh, const Mat4& model, const MaterialParams& mat);
    void renderSceneGeometry(const GameState& state);
    void renderCitadelStructures(const GameState& state);
    void renderAncientRuins(const GameState& state);
    void renderResourceNodes(const GameState& state);
    void renderPlayer(const GameState& state);
    void renderNpc(const Npc& npc, float time);
    void renderEnemy(const Enemy& e, float time);
    void renderVfxAndMotes(const GameState& state);
    void renderWater(const GameState& state);
    void renderSky(const GameState& state);
    void gatherPointLights(const GameState& state, PointLight outLights[8]);
};

} // namespace mr
