#pragma once

#include "engine/Platform.hpp"
#include "game/GameState.hpp"
#include "render/Shader.hpp"
#include <vector>

namespace mr {

// Native OpenGL ES 3.0 FF7 Remake-styled HUD for Android, iOS, and Desktop builds
class HudRenderer {
public:
    HudRenderer() = default;
    ~HudRenderer();

    bool init();
    void destroy();
    void render(const GameState& state, int width, int height);

private:
    struct RectVert {
        float x, y;
        float r, g, b, a;
    };

    Shader shader_;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    std::vector<RectVert> verts_;

    void pushRect(float x, float y, float w, float h, const Vec4& col);
    void pushBar(float x, float y, float w, float h, float pct, const Vec4& fill, const Vec4& bg);
    void flush(int width, int height);
};

} // namespace mr
