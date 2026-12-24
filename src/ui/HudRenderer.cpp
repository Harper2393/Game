#include "ui/HudRenderer.hpp"
#include <algorithm>

namespace mr {

static const char* HUD_VERT_SRC = R"(#version 300 es
precision highp float;
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aCol;
uniform vec2 uScreen;
out vec4 vCol;
void main() {
    vec2 ndc = (aPos / uScreen) * 2.0 - 1.0;
    ndc.y = -ndc.y;
    vCol = aCol;
    gl_Position = vec4(ndc, 0.0, 1.0);
}
)";

static const char* HUD_FRAG_SRC = R"(#version 300 es
precision highp float;
in vec4 vCol;
out vec4 FragColor;
void main() {
    FragColor = vCol;
}
)";

HudRenderer::~HudRenderer() {
    destroy();
}

bool HudRenderer::init() {
    if (!shader_.compile(HUD_VERT_SRC, HUD_FRAG_SRC, "hud2d")) return false;
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(RectVert), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(RectVert), reinterpret_cast<void*>(sizeof(float) * 2));
    glBindVertexArray(0);
    return true;
}

void HudRenderer::destroy() {
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    vbo_ = vao_ = 0;
    shader_.destroy();
}

void HudRenderer::pushRect(float x, float y, float w, float h, const Vec4& c) {
    RectVert v0{x,     y,     c.x, c.y, c.z, c.w};
    RectVert v1{x + w, y,     c.x, c.y, c.z, c.w};
    RectVert v2{x + w, y + h, c.x, c.y, c.z, c.w};
    RectVert v3{x,     y + h, c.x, c.y, c.z, c.w};
    verts_.insert(verts_.end(), {v0, v1, v2, v0, v2, v3});
}

void HudRenderer::pushBar(float x, float y, float w, float h, float pct, const Vec4& fill, const Vec4& bg) {
    pct = clampf(pct, 0.0f, 1.0f);
    pushRect(x, y, w, h, bg);
    if (pct > 0.001f) {
        pushRect(x + 1.0f, y + 1.0f, (w - 2.0f) * pct, h - 2.0f, fill);
    }
}

void HudRenderer::render(const GameState& state, int width, int height) {
    verts_.clear();
    float fw = float(width);
    float fh = float(height);

    const Vec4 panelBg{0.03f, 0.07f, 0.14f, 0.78f};
    const Vec4 borderCyan{0.16f, 0.86f, 0.96f, 0.85f};
    const Vec4 barBg{0.08f, 0.12f, 0.20f, 0.90f};

    // Bottom-Center FF7 Remake Party Status Card (HP / MP / 2-bar ATB / LIMIT)
    float cardW = std::min(360.0f, fw * 0.42f);
    float cardH = 88.0f;
    float cx = (fw - cardW) * 0.5f;
    float cy = fh - cardH - 18.0f;

    pushRect(cx - 2, cy - 2, cardW + 4, cardH + 4, borderCyan);
    pushRect(cx, cy, cardW, cardH, panelBg);

    float hpPct = float(state.player.hp) / float(std::max(1, state.player.maxHp));
    float mpPct = float(state.player.mp) / float(std::max(1, state.player.maxMp));
    float atb1 = clampf(state.player.atb / 100.0f, 0.0f, 1.0f);
    float atb2 = clampf((state.player.atb - 100.0f) / 100.0f, 0.0f, 1.0f);
    float limPct = clampf(state.player.limit / 100.0f, 0.0f, 1.0f);

    float bx = cx + 14.0f;
    float bw = cardW - 28.0f;
    pushBar(bx, cy + 12.0f, bw, 12.0f, hpPct, {0.20f, 0.92f, 0.55f, 0.95f}, barBg);
    pushBar(bx, cy + 30.0f, bw, 10.0f, mpPct, {0.24f, 0.68f, 1.0f, 0.95f}, barBg);
    // 2-Segment FF7 Remake ATB gauge
    float segW = (bw - 6.0f) * 0.5f;
    pushBar(bx, cy + 47.0f, segW, 11.0f, atb1, {0.16f, 0.94f, 0.98f, 0.95f}, barBg);
    pushBar(bx + segW + 6.0f, cy + 47.0f, segW, 11.0f, atb2, {0.16f, 0.94f, 0.98f, 0.95f}, barBg);
    // Limit Break Gauge
    Vec4 limCol = limPct >= 1.0f ? Vec4(1.0f, 0.85f, 0.22f, 1.0f) : Vec4(0.92f, 0.42f, 0.20f, 0.95f);
    pushBar(bx, cy + 65.0f, bw, 10.0f, limPct, limCol, barBg);

    // Top-Center Target Enemy HP + STAGGER Bar
    for (const auto& e : state.enemies) {
        if (e.id == state.player.targetEnemyId && e.alive) {
            float tw = std::min(320.0f, fw * 0.45f);
            float tx = (fw - tw) * 0.5f;
            float ty = 18.0f;
            pushRect(tx - 2, ty - 2, tw + 4, 48.0f, {1.0f, 0.35f, 0.25f, 0.85f});
            pushRect(tx, ty, tw, 44.0f, panelBg);
            pushBar(tx + 10.0f, ty + 10.0f, tw - 20.0f, 12.0f, float(e.hp) / float(std::max(1, e.maxHp)),
                    {0.96f, 0.25f, 0.22f, 0.95f}, barBg);
            pushBar(tx + 10.0f, ty + 27.0f, tw - 20.0f, 9.0f, e.stagger / 100.0f,
                    e.staggered ? Vec4(1.0f, 0.72f, 0.14f, 1.0f) : Vec4(0.95f, 0.56f, 0.18f, 0.95f), barBg);
            break;
        }
    }

    flush(width, height);
}

void HudRenderer::flush(int width, int height) {
    if (verts_.empty()) return;
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    shader_.use();
    shader_.setVec2("uScreen", {float(width), float(height)});
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts_.size() * sizeof(RectVert)), verts_.data(), GL_DYNAMIC_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(verts_.size()));
    glBindVertexArray(0);

    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
}

} // namespace mr
