#include "render/Mesh.hpp"
#include "game/WorldTerrain.hpp"
#include <cmath>
#include <utility>

namespace mr {

Mesh::~Mesh() {
    destroy();
}

Mesh::Mesh(Mesh&& o) noexcept
    : vao_(o.vao_), vbo_(o.vbo_), ebo_(o.ebo_), indexCount_(o.indexCount_) {
    o.vao_ = o.vbo_ = o.ebo_ = 0;
    o.indexCount_ = 0;
}

Mesh& Mesh::operator=(Mesh&& o) noexcept {
    if (this != &o) {
        destroy();
        vao_ = o.vao_; vbo_ = o.vbo_; ebo_ = o.ebo_; indexCount_ = o.indexCount_;
        o.vao_ = o.vbo_ = o.ebo_ = 0; o.indexCount_ = 0;
    }
    return *this;
}

void Mesh::destroy() {
    if (ebo_) glDeleteBuffers(1, &ebo_);
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    vao_ = vbo_ = ebo_ = 0;
    indexCount_ = 0;
}

void Mesh::upload(const std::vector<Vertex>& verts, const std::vector<uint32_t>& indices) {
    destroy();
    if (verts.empty() || indices.empty()) return;

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glGenBuffers(1, &ebo_);

    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(Vertex)), verts.data(), GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(uint32_t)), indices.data(), GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, pos)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, normal)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, uv)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, color)));

    glBindVertexArray(0);
    indexCount_ = static_cast<GLsizei>(indices.size());
}

void Mesh::draw() const {
    if (!valid()) return;
    glBindVertexArray(vao_);
    glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}

namespace MeshFactory {

static void appendBox(std::vector<Vertex>& v, std::vector<uint32_t>& idx,
                      const Vec3& center, const Vec3& half, const Vec3& col, const Mat4& xform = Mat4::identity()) {
    struct Face { Vec3 n; Vec3 u; Vec3 w; };
    const Face faces[6] = {
        {{ 0, 0, 1}, { 1, 0, 0}, {0, 1, 0}},
        {{ 0, 0,-1}, {-1, 0, 0}, {0, 1, 0}},
        {{ 1, 0, 0}, { 0, 0,-1}, {0, 1, 0}},
        {{-1, 0, 0}, { 0, 0, 1}, {0, 1, 0}},
        {{ 0, 1, 0}, { 1, 0, 0}, {0, 0,-1}},
        {{ 0,-1, 0}, { 1, 0, 0}, {0, 0, 1}}
    };
    const float du[4] = {-1, 1, 1, -1};
    const float dw[4] = {-1, -1, 1, 1};
    const Vec2 uvs[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};

    for (const auto& f : faces) {
        uint32_t base = static_cast<uint32_t>(v.size());
        Vec3 tn = xform.transformDir(f.n).normalized();
        for (int k = 0; k < 4; ++k) {
            Vec3 p = center + Vec3(f.n.x * half.x, f.n.y * half.y, f.n.z * half.z)
                            + Vec3(f.u.x * half.x, f.u.y * half.y, f.u.z * half.z) * du[k]
                            + Vec3(f.w.x * half.x, f.w.y * half.y, f.w.z * half.z) * dw[k];
            v.push_back({xform.transformPoint(p), tn, uvs[k], col});
        }
        idx.insert(idx.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }
}

static void appendPyramidSpike(std::vector<Vertex>& v, std::vector<uint32_t>& idx,
                               const Vec3& baseCenter, const Vec3& tip, float baseR, const Vec3& col) {
    Vec3 dir = (tip - baseCenter).normalized();
    Vec3 up = std::fabs(dir.y) < 0.9f ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
    Vec3 right = cross(dir, up).normalized();
    Vec3 fwd = cross(right, dir).normalized();

    constexpr int sides = 5;
    Vec3 ring[sides];
    for (int i = 0; i < sides; ++i) {
        float a = float(i) / float(sides) * TWO_PI;
        ring[i] = baseCenter + (right * std::cos(a) + fwd * std::sin(a)) * baseR;
    }
    for (int i = 0; i < sides; ++i) {
        Vec3 a = ring[i];
        Vec3 b = ring[(i + 1) % sides];
        Vec3 n = cross(b - a, tip - a).normalized();
        uint32_t bIdx = static_cast<uint32_t>(v.size());
        v.push_back({a, n, {0, 0}, col * 0.85f});
        v.push_back({b, n, {1, 0}, col * 0.85f});
        v.push_back({tip, n, {0.5f, 1}, col * 1.15f});
        idx.insert(idx.end(), {bIdx, bIdx + 1, bIdx + 2});
    }
}

Mesh createBox(float sx, float sy, float sz, Vec3 col) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    appendBox(v, idx, {0, 0, 0}, {sx * 0.5f, sy * 0.5f, sz * 0.5f}, col);
    Mesh m;
    m.upload(v, idx);
    return m;
}

Mesh createCylinder(float rBottom, float rTop, float height, int segs, Vec3 col) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    float h2 = height * 0.5f;
    float slope = (rBottom - rTop) / std::max(0.001f, height);

    for (int i = 0; i <= segs; ++i) {
        float t = float(i) / float(segs);
        float a = t * TWO_PI;
        float ca = std::cos(a), sa = std::sin(a);
        Vec3 n = Vec3(ca, slope, sa).normalized();
        v.push_back({{ca * rBottom, -h2, sa * rBottom}, n, {t, 0.0f}, col});
        v.push_back({{ca * rTop,     h2, sa * rTop},    n, {t, 1.0f}, col});
    }
    for (int i = 0; i < segs; ++i) {
        uint32_t b = static_cast<uint32_t>(i * 2);
        idx.insert(idx.end(), {b, b + 2, b + 3, b, b + 3, b + 1});
    }
    // Top cap
    if (rTop > 1e-4f) {
        uint32_t cIdx = static_cast<uint32_t>(v.size());
        v.push_back({{0, h2, 0}, {0, 1, 0}, {0.5f, 0.5f}, col});
        for (int i = 0; i <= segs; ++i) {
            float a = float(i) / float(segs) * TWO_PI;
            v.push_back({{std::cos(a) * rTop, h2, std::sin(a) * rTop}, {0, 1, 0}, {0.5f + 0.5f * std::cos(a), 0.5f + 0.5f * std::sin(a)}, col});
        }
        for (int i = 0; i < segs; ++i) {
            idx.insert(idx.end(), {cIdx, cIdx + 1 + static_cast<uint32_t>(i) + 1, cIdx + 1 + static_cast<uint32_t>(i)});
        }
    }
    // Bottom cap
    if (rBottom > 1e-4f) {
        uint32_t cIdx = static_cast<uint32_t>(v.size());
        v.push_back({{0, -h2, 0}, {0, -1, 0}, {0.5f, 0.5f}, col});
        for (int i = 0; i <= segs; ++i) {
            float a = float(i) / float(segs) * TWO_PI;
            v.push_back({{std::cos(a) * rBottom, -h2, std::sin(a) * rBottom}, {0, -1, 0}, {0.5f + 0.5f * std::cos(a), 0.5f + 0.5f * std::sin(a)}, col});
        }
        for (int i = 0; i < segs; ++i) {
            idx.insert(idx.end(), {cIdx, cIdx + 1 + static_cast<uint32_t>(i), cIdx + 1 + static_cast<uint32_t>(i) + 1});
        }
    }
    Mesh m;
    m.upload(v, idx);
    return m;
}

Mesh createSphere(float radius, int rings, int segs, Vec3 col) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    for (int r = 0; r <= rings; ++r) {
        float vt = float(r) / float(rings);
        float phi = vt * PI;
        float sp = std::sin(phi), cp = std::cos(phi);
        for (int s = 0; s <= segs; ++s) {
            float ut = float(s) / float(segs);
            float theta = ut * TWO_PI;
            Vec3 n = {sp * std::cos(theta), cp, sp * std::sin(theta)};
            v.push_back({n * radius, n, {ut, vt}, col});
        }
    }
    int stride = segs + 1;
    for (int r = 0; r < rings; ++r) {
        for (int s = 0; s < segs; ++s) {
            uint32_t a = static_cast<uint32_t>(r * stride + s);
            uint32_t b = a + static_cast<uint32_t>(stride);
            idx.insert(idx.end(), {a, b, a + 1, a + 1, b, b + 1});
        }
    }
    Mesh m;
    m.upload(v, idx);
    return m;
}

Mesh createCrystalShard(float radius, float height, Vec3 col) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    constexpr int sides = 6;
    Vec3 mid[sides];
    Vec3 base[sides];
    for (int i = 0; i < sides; ++i) {
        float a = float(i) / float(sides) * TWO_PI;
        float jitter = (i % 2 == 0) ? 1.0f : 0.84f;
        base[i] = {std::cos(a) * radius * 0.72f * jitter, 0.0f, std::sin(a) * radius * 0.72f * jitter};
        mid[i]  = {std::cos(a) * radius * jitter, height * 0.68f, std::sin(a) * radius * jitter};
    }
    Vec3 tip = {0.0f, height, 0.0f};

    for (int i = 0; i < sides; ++i) {
        int j = (i + 1) % sides;
        Vec3 nSide = cross(mid[i] - base[i], base[j] - base[i]).normalized();
        uint32_t b = static_cast<uint32_t>(v.size());
        v.push_back({base[i], nSide, {0, 0}, col * 0.72f});
        v.push_back({base[j], nSide, {1, 0}, col * 0.72f});
        v.push_back({mid[j],  nSide, {1, 0.7f}, col});
        v.push_back({mid[i],  nSide, {0, 0.7f}, col});
        idx.insert(idx.end(), {b, b + 1, b + 2, b, b + 2, b + 3});

        Vec3 nTop = cross(tip - mid[i], mid[j] - mid[i]).normalized();
        uint32_t t = static_cast<uint32_t>(v.size());
        v.push_back({mid[i], nTop, {0, 0.7f}, col});
        v.push_back({mid[j], nTop, {1, 0.7f}, col});
        v.push_back({tip,    nTop, {0.5f, 1.0f}, col * 1.3f});
        idx.insert(idx.end(), {t, t + 1, t + 2});
    }
    Mesh m;
    m.upload(v, idx);
    return m;
}

Mesh createRing(float innerR, float outerR, int segs, Vec3 col) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    for (int i = 0; i <= segs; ++i) {
        float t = float(i) / float(segs);
        float a = t * TWO_PI;
        float ca = std::cos(a), sa = std::sin(a);
        v.push_back({{ca * innerR, 0.0f, sa * innerR}, {0, 1, 0}, {t, 0}, col});
        v.push_back({{ca * outerR, 0.0f, sa * outerR}, {0, 1, 0}, {t, 1}, col});
    }
    for (int i = 0; i < segs; ++i) {
        uint32_t b = static_cast<uint32_t>(i * 2);
        idx.insert(idx.end(), {b, b + 1, b + 3, b, b + 3, b + 2});
    }
    Mesh m;
    m.upload(v, idx);
    return m;
}

Mesh createSlashCrescent(float innerR, float outerR, float arcAngle, int segs) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    for (int i = 0; i <= segs; ++i) {
        float t = float(i) / float(segs);
        float a = (t - 0.5f) * arcAngle;
        float ca = std::cos(a), sa = std::sin(a);
        float taper = std::sin(t * PI);
        float rOut = lerpf(innerR + 0.05f, outerR, taper);
        v.push_back({{ca * innerR, 0.0f, sa * innerR}, {0, 1, 0}, {t, 0.0f}, {0.4f, 0.9f, 1.0f}});
        v.push_back({{ca * rOut,   0.0f, sa * rOut},   {0, 1, 0}, {t, 1.0f}, {1.0f, 1.0f, 1.0f}});
    }
    for (int i = 0; i < segs; ++i) {
        uint32_t b = static_cast<uint32_t>(i * 2);
        idx.insert(idx.end(), {b, b + 1, b + 3, b, b + 3, b + 2});
    }
    Mesh m;
    m.upload(v, idx);
    return m;
}

// Sculpted FF7 Remake Buster Sword (origin at hilt grip, extends along +Y)
Mesh createBusterSword() {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;

    // Leather-wrapped grip + pommel
    appendBox(v, idx, {0.0f, -0.08f, 0.0f}, {0.036f, 0.24f, 0.036f}, {0.22f, 0.16f, 0.13f});
    appendBox(v, idx, {0.0f, -0.34f, 0.0f}, {0.055f, 0.04f, 0.055f}, {0.58f, 0.54f, 0.44f});

    // Reinforced metallic crossguard with brass rivets
    appendBox(v, idx, {0.0f, 0.18f, 0.0f}, {0.22f, 0.055f, 0.065f}, {0.46f, 0.44f, 0.39f});

    // Broad dark-steel spine of Buster Blade
    appendBox(v, idx, {-0.048f, 0.92f, 0.0f}, {0.130f, 0.72f, 0.028f}, {0.20f, 0.24f, 0.30f});

    // Gleaming honed silver cutting edge
    appendBox(v, idx, {0.105f, 0.92f, 0.0f}, {0.055f, 0.72f, 0.015f}, {0.84f, 0.89f, 0.96f});

    // Flush angled Buster Sword tip (tapered seamlessly on top of blade)
    Mat4 tipM = Mat4::translate({-0.02f, 1.64f, 0.0f}) * Mat4::rotateZ(0.24f) * Mat4::translate({0.02f, 0.11f, 0.0f});
    appendBox(v, idx, {0.0f, 0.0f, 0.0f}, {0.115f, 0.12f, 0.020f}, {0.68f, 0.74f, 0.82f}, tipM);

    // Twin Materia sockets glowing on the blade face!
    appendBox(v, idx, {-0.02f, 0.42f, 0.0f}, {0.045f, 0.045f, 0.040f}, {0.18f, 1.0f, 0.58f});
    appendBox(v, idx, {-0.02f, 0.58f, 0.0f}, {0.045f, 0.045f, 0.040f}, {1.00f, 0.32f, 0.16f});

    Mesh m;
    m.upload(v, idx);
    return m;
}

// Sculpted FF7 Remake realistic spiky blonde hair crown
Mesh createSpikyHeroHair() {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    Vec3 gold{0.92f, 0.78f, 0.34f};
    Vec3 goldDark{0.76f, 0.62f, 0.24f};

    // Crown cap
    appendBox(v, idx, {0.0f, 0.08f, -0.01f}, {0.135f, 0.09f, 0.145f}, goldDark);

    // Iconic sweeping anime-realistic spikes (swept up & forward/back)
    appendPyramidSpike(v, idx, { 0.02f, 0.11f,  0.04f}, { 0.08f, 0.32f,  0.22f}, 0.075f, gold);
    appendPyramidSpike(v, idx, {-0.05f, 0.12f,  0.03f}, {-0.14f, 0.30f,  0.19f}, 0.070f, gold);
    appendPyramidSpike(v, idx, { 0.00f, 0.13f, -0.02f}, { 0.04f, 0.36f,  0.02f}, 0.075f, gold);
    appendPyramidSpike(v, idx, { 0.08f, 0.09f,  0.00f}, { 0.24f, 0.22f,  0.06f}, 0.065f, gold);
    appendPyramidSpike(v, idx, {-0.08f, 0.09f,  0.00f}, {-0.23f, 0.21f,  0.05f}, 0.065f, gold);
    appendPyramidSpike(v, idx, { 0.05f, 0.10f, -0.06f}, { 0.16f, 0.25f, -0.20f}, 0.065f, goldDark);
    appendPyramidSpike(v, idx, {-0.05f, 0.10f, -0.06f}, {-0.16f, 0.24f, -0.20f}, 0.065f, goldDark);
    appendPyramidSpike(v, idx, { 0.00f, 0.07f, -0.09f}, { 0.00f, 0.12f, -0.26f}, 0.070f, goldDark);
    // Side locks framing face
    appendPyramidSpike(v, idx, { 0.10f, 0.05f,  0.06f}, { 0.14f, -0.08f, 0.14f}, 0.042f, gold);
    appendPyramidSpike(v, idx, {-0.10f, 0.05f,  0.06f}, {-0.14f, -0.08f, 0.14f}, 0.042f, gold);

    Mesh m;
    m.upload(v, idx);
    return m;
}

Mesh createTerrain(int gridRes) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    v.reserve(static_cast<size_t>((gridRes + 1) * (gridRes + 1)));
    idx.reserve(static_cast<size_t>(gridRes * gridRes * 6));

    float half = WorldTerrain::WORLD_HALF_SIZE;
    float size = half * 2.0f;

    for (int gz = 0; gz <= gridRes; ++gz) {
        float tz = float(gz) / float(gridRes);
        float z = -half + tz * size;
        for (int gx = 0; gx <= gridRes; ++gx) {
            float tx = float(gx) / float(gridRes);
            float x = -half + tx * size;
            float y = WorldTerrain::getHeight(x, z);
            Vec3 n = WorldTerrain::getNormal(x, z);

            // Multi-biome rich FF7 Remake painterly terrain colors
            float macro = fbm2D(x * 0.08f, z * 0.08f, 3, 707u);
            Vec3 grass = lerp(Vec3(0.14f, 0.24f, 0.16f), Vec3(0.24f, 0.34f, 0.20f), macro);
            Vec3 mossRock = lerp(Vec3(0.22f, 0.25f, 0.29f), Vec3(0.32f, 0.36f, 0.40f), macro);
            Vec3 cobble = lerp(Vec3(0.30f, 0.34f, 0.40f), Vec3(0.40f, 0.44f, 0.48f), macro);
            Vec3 ruinsStone = lerp(Vec3(0.20f, 0.26f, 0.31f), Vec3(0.18f, 0.36f, 0.38f), macro);
            Vec3 sand = Vec3(0.44f, 0.40f, 0.32f);

            Vec3 col = grass;

            // Steep slopes turn rocky slate
            float slope = 1.0f - clampf(n.y, 0.0f, 1.0f);
            col = lerp(col, mossRock, smoothstep(0.08f, 0.28f, slope));

            // River shore sand/pebbles near water level
            float shoreMask = 1.0f - smoothstep(0.05f, 0.72f, std::fabs(y - WorldTerrain::WATER_LEVEL));
            col = lerp(col, sand, shoreMask * 0.85f);

            // Quarry plateau slate
            float qDist = std::sqrt((x - 36.0f) * (x - 36.0f) + (z + 24.0f) * (z + 24.0f));
            col = lerp(col, mossRock * 0.92f, 1.0f - smoothstep(12.0f, 24.0f, qDist));

            // Northern Ancient Ruins weathered teal-slate
            float rDist = std::sqrt(x * x + (z + 44.0f) * (z + 44.0f));
            col = lerp(col, ruinsStone, 1.0f - smoothstep(13.0f, 22.0f, rDist));

            // Aetherbrook Citadel Plaza cobblestone & glowing Mako conduit accents
            float townDist = std::sqrt(x * x + z * z);
            float plazaMask = 1.0f - smoothstep(13.5f, 18.0f, townDist);
            col = lerp(col, cobble, plazaMask);

            // Connecting stone roads (N-S and E-W)
            float roadNS = (1.0f - smoothstep(1.9f, 3.3f, std::fabs(x))) *
                           (1.0f - smoothstep(42.0f, 47.0f, std::fabs(z)));
            float roadEW = (1.0f - smoothstep(1.9f, 3.3f, std::fabs(z))) *
                           (1.0f - smoothstep(32.0f, 37.0f, std::fabs(x)));
            float road = std::max(roadNS, roadEW);
            col = lerp(col, cobble * 0.92f, road * 0.9f);

            // Subtle Mako energy vein strips running along plaza ring
            float ringDist = std::fabs(townDist - 7.5f);
            if (ringDist < 0.45f) {
                col = lerp(col, Vec3(0.18f, 0.82f, 0.78f), 1.0f - ringDist / 0.45f);
            }

            v.push_back({{x, y, z}, n, {x * 0.16f, z * 0.16f}, col});
        }
    }

    int stride = gridRes + 1;
    for (int gz = 0; gz < gridRes; ++gz) {
        for (int gx = 0; gx < gridRes; ++gx) {
            uint32_t a = static_cast<uint32_t>(gz * stride + gx);
            uint32_t b = a + static_cast<uint32_t>(stride);
            idx.insert(idx.end(), {a, b, a + 1, a + 1, b, b + 1});
        }
    }

    Mesh m;
    m.upload(v, idx);
    return m;
}

Mesh createWaterPlane(int gridRes) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    float minX = 8.0f, maxX = 56.0f;
    float minZ = 2.0f, maxZ = 58.0f;
    float y = WorldTerrain::WATER_LEVEL;

    for (int gz = 0; gz <= gridRes; ++gz) {
        float tz = float(gz) / float(gridRes);
        float z = lerpf(minZ, maxZ, tz);
        for (int gx = 0; gx <= gridRes; ++gx) {
            float tx = float(gx) / float(gridRes);
            float x = lerpf(minX, maxX, tx);
            v.push_back({{x, y, z}, {0, 1, 0}, {tx * 8.0f, tz * 8.0f}, {0.10f, 0.45f, 0.56f}});
        }
    }
    int stride = gridRes + 1;
    for (int gz = 0; gz < gridRes; ++gz) {
        for (int gx = 0; gx < gridRes; ++gx) {
            uint32_t a = static_cast<uint32_t>(gz * stride + gx);
            uint32_t b = a + static_cast<uint32_t>(stride);
            idx.insert(idx.end(), {a, b, a + 1, a + 1, b, b + 1});
        }
    }
    Mesh m;
    m.upload(v, idx);
    return m;
}

Mesh createFullscreenQuad() {
    std::vector<Vertex> v = {
        {{-1, -1, 0}, {0, 0, 1}, {0, 0}, {1, 1, 1}},
        {{ 1, -1, 0}, {0, 0, 1}, {1, 0}, {1, 1, 1}},
        {{ 1,  1, 0}, {0, 0, 1}, {1, 1}, {1, 1, 1}},
        {{-1,  1, 0}, {0, 0, 1}, {0, 1}, {1, 1, 1}}
    };
    std::vector<uint32_t> idx = {0, 1, 2, 0, 2, 3};
    Mesh m;
    m.upload(v, idx);
    return m;
}

} // namespace MeshFactory
} // namespace mr
