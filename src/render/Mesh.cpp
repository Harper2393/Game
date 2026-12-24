#include "render/Mesh.hpp"
#include "game/WorldTerrain.hpp"
#include <cmath>
#include <utility>

namespace mr {

Mesh::~Mesh() { destroy(); }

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

static void recomputeSmoothNormals(std::vector<Vertex>& v, const std::vector<uint32_t>& idx, size_t vStart, size_t iStart) {
    for (size_t i = vStart; i < v.size(); ++i) v[i].normal = {0, 0, 0};
    for (size_t i = iStart; i + 2 < idx.size(); i += 3) {
        uint32_t a = idx[i], b = idx[i + 1], c = idx[i + 2];
        Vec3 n = cross(v[b].pos - v[a].pos, v[c].pos - v[a].pos);
        v[a].normal += n;
        v[b].normal += n;
        v[c].normal += n;
    }
    for (size_t i = vStart; i < v.size(); ++i) {
        if (v[i].normal.lengthSq() > 1e-8f) v[i].normal = v[i].normal.normalized();
        else v[i].normal = {0, 1, 0};
    }
}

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

// Smooth curved multi-segment hair lock (sweeps smoothly from root -> mid -> tip!)
static void appendCurvedHairStrand(std::vector<Vertex>& v, std::vector<uint32_t>& idx,
                                   const Vec3& p0, const Vec3& p1, const Vec3& p2,
                                   float r0, float r1, const Vec3& colRoot, const Vec3& colTip, int sides = 6) {
    constexpr int steps = 5;
    size_t vStart = v.size();
    size_t iStart = idx.size();
    uint32_t base = static_cast<uint32_t>(v.size());

    for (int s = 0; s <= steps; ++s) {
        float t = float(s) / float(steps);
        float it = 1.0f - t;
        Vec3 pos = p0 * (it * it) + p1 * (2.0f * it * t) + p2 * (t * t);
        Vec3 tang = ((p1 - p0) * (2.0f * it) + (p2 - p1) * (2.0f * t)).normalized();
        Vec3 refUp = std::fabs(tang.y) < 0.88f ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
        Vec3 right = cross(tang, refUp).normalized();
        Vec3 up = cross(right, tang).normalized();

        float rad = (s == steps) ? 0.002f : lerpf(r0, r1, t) * (1.0f - 0.85f * t * t);
        Vec3 col = lerp(colRoot, colTip, t);

        for (int k = 0; k <= sides; ++k) {
            float a = float(k) / float(sides) * TWO_PI;
            float ca = std::cos(a), sa = std::sin(a);
            // Flatten strand slightly like sculpted anime hair ribbons
            Vec3 off = (right * ca * 1.25f + up * sa * 0.65f) * rad;
            v.push_back({pos + off, off.normalized(), {float(k) / float(sides), t}, col});
        }
    }
    int stride = sides + 1;
    for (int s = 0; s < steps; ++s) {
        for (int k = 0; k < sides; ++k) {
            uint32_t a = base + static_cast<uint32_t>(s * stride + k);
            uint32_t b = a + static_cast<uint32_t>(stride);
            idx.insert(idx.end(), {a, b, a + 1, a + 1, b, b + 1});
        }
    }
    recomputeSmoothNormals(v, idx, vStart, iStart);
}

// Smooth tapered cylinder/limb helper for appending into composite meshes
static void appendLathe(std::vector<Vertex>& v, std::vector<uint32_t>& idx,
                        const std::vector<Vec4>& profile, // x=yPos, y=rx, z=rz, w=zOffset
                        int segs, const Vec3& colBottom, const Vec3& colTop) {
    size_t vStart = v.size();
    size_t iStart = idx.size();
    uint32_t base = static_cast<uint32_t>(v.size());
    int rings = static_cast<int>(profile.size());

    for (int r = 0; r < rings; ++r) {
        float tv = float(r) / float(std::max(1, rings - 1));
        Vec3 col = lerp(colBottom, colTop, tv);
        float y = profile[static_cast<size_t>(r)].x;
        float rx = profile[static_cast<size_t>(r)].y;
        float rz = profile[static_cast<size_t>(r)].z;
        float zOff = profile[static_cast<size_t>(r)].w;
        for (int s = 0; s <= segs; ++s) {
            float tu = float(s) / float(segs);
            float a = tu * TWO_PI;
            float ca = std::cos(a), sa = std::sin(a);
            Vec3 p{ca * rx, y, sa * rz + zOff};
            Vec3 n{ca, 0.0f, sa};
            v.push_back({p, n, {tu, tv}, col});
        }
    }
    int stride = segs + 1;
    for (int r = 0; r < rings - 1; ++r) {
        for (int s = 0; s < segs; ++s) {
            uint32_t a = base + static_cast<uint32_t>(r * stride + s);
            uint32_t b = a + static_cast<uint32_t>(stride);
            idx.insert(idx.end(), {a, a + 1, b, a + 1, b + 1, b});
        }
    }
    recomputeSmoothNormals(v, idx, vStart, iStart);
}

static void appendOrganicPuff(std::vector<Vertex>& v, std::vector<uint32_t>& idx,
                              const Vec3& center, const Vec3& radii, uint32_t seed,
                              const Vec3& colDark, const Vec3& colLight, int rings = 9, int segs = 13) {
    size_t vStart = v.size();
    size_t iStart = idx.size();
    uint32_t base = static_cast<uint32_t>(v.size());

    for (int r = 0; r <= rings; ++r) {
        float vt = float(r) / float(rings);
        float phi = vt * PI;
        float sp = std::sin(phi), cp = std::cos(phi);
        for (int s = 0; s <= segs; ++s) {
            float ut = float(s) / float(segs);
            float theta = ut * TWO_PI;
            Vec3 dir{sp * std::cos(theta), cp, sp * std::sin(theta)};
            float bump = 0.78f + 0.42f * fbm2D(dir.x * 2.4f + dir.y * 1.9f + 4.0f,
                                               dir.z * 2.4f - dir.y * 1.4f + 7.0f, 3, seed);
            Vec3 p = center + Vec3(dir.x * radii.x, dir.y * radii.y, dir.z * radii.z) * bump;
            // Baked soft canopy AO: darker beneath, lush sunlit tops
            float ao = clampf(dir.y * 0.5f + 0.55f, 0.15f, 1.0f);
            Vec3 col = lerp(colDark, colLight, ao);
            v.push_back({p, dir, {ut * 2.0f, vt * 2.0f}, col});
        }
    }
    int stride = segs + 1;
    for (int r = 0; r < rings; ++r) {
        for (int s = 0; s < segs; ++s) {
            uint32_t a = base + static_cast<uint32_t>(r * stride + s);
            uint32_t b = a + static_cast<uint32_t>(stride);
            idx.insert(idx.end(), {a, b, a + 1, a + 1, b, b + 1});
        }
    }
    recomputeSmoothNormals(v, idx, vStart, iStart);
}

Mesh createBox(float sx, float sy, float sz, Vec3 col) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    appendBox(v, idx, {0, 0, 0}, {sx * 0.5f, sy * 0.5f, sz * 0.5f}, col);
    Mesh m; m.upload(v, idx); return m;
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
    Mesh m; m.upload(v, idx); return m;
}

Mesh createCapsule(float rBottom, float rTop, float height, int segs, int capRings, Vec3 col) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    std::vector<Vec4> prof;
    float halfBody = std::max(0.01f, (height - rBottom - rTop) * 0.5f);

    for (int i = 0; i <= capRings; ++i) {
        float a = -PI * 0.5f + (PI * 0.5f) * (float(i) / float(capRings));
        float r = std::max(0.002f, std::cos(a) * rBottom);
        prof.push_back({-halfBody + std::sin(a) * rBottom, r, r, 0.0f});
    }
    // Mid-shaft anatomical slight swell
    prof.push_back({0.0f, lerpf(rBottom, rTop, 0.5f) * 1.04f, lerpf(rBottom, rTop, 0.5f) * 1.04f, 0.0f});
    for (int i = 0; i <= capRings; ++i) {
        float a = (PI * 0.5f) * (float(i) / float(capRings));
        float r = std::max(0.002f, std::cos(a) * rTop);
        prof.push_back({halfBody + std::sin(a) * rTop, r, r, 0.0f});
    }
    appendLathe(v, idx, prof, segs, col * 0.92f, col);
    Mesh m; m.upload(v, idx); return m;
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
    Mesh m; m.upload(v, idx); return m;
}

Mesh createTorus(float majorR, float minorR, int majorSegs, int minorSegs, Vec3 col) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    for (int i = 0; i <= majorSegs; ++i) {
        float u = float(i) / float(majorSegs);
        float theta = u * TWO_PI;
        float ct = std::cos(theta), st = std::sin(theta);
        for (int j = 0; j <= minorSegs; ++j) {
            float tv = float(j) / float(minorSegs);
            float phi = tv * TWO_PI;
            float cp = std::cos(phi), sp = std::sin(phi);
            float r = majorR + minorR * cp;
            Vec3 p{r * ct, minorR * sp, r * st};
            Vec3 n{cp * ct, sp, cp * st};
            v.push_back({p, n.normalized(), {u * 3.0f, tv}, col});
        }
    }
    int stride = minorSegs + 1;
    for (int i = 0; i < majorSegs; ++i) {
        for (int j = 0; j < minorSegs; ++j) {
            uint32_t a = static_cast<uint32_t>(i * stride + j);
            uint32_t b = a + static_cast<uint32_t>(stride);
            idx.insert(idx.end(), {a, b, a + 1, a + 1, b, b + 1});
        }
    }
    Mesh m; m.upload(v, idx); return m;
}

Mesh createCrystalShard(float radius, float height, Vec3 col) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    constexpr int sides = 6;
    Vec3 mid[sides], base[sides];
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
    Mesh m; m.upload(v, idx); return m;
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
    Mesh m; m.upload(v, idx); return m;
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
    Mesh m; m.upload(v, idx); return m;
}

// ============================================================================
// Sculpted Anatomical FF7 Remake-Style Character Meshes (Zero Lego Blocks!)
// ============================================================================

Mesh createSculptedTorso() {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    // Anatomical V-tapered SOLDIER torso: hips -> waist -> ribs -> chest -> shoulders -> turtleneck collar
    std::vector<Vec4> prof = {
        {-0.30f, 0.17f, 0.115f,  0.00f}, // Lower pelvis
        {-0.22f, 0.165f, 0.110f, 0.00f}, // Belt line
        {-0.10f, 0.155f, 0.105f, 0.005f},// Tapered waist
        { 0.04f, 0.195f, 0.125f, 0.012f},// Lower chest
        { 0.16f, 0.235f, 0.138f, 0.015f},// Athletic pectoral chest
        { 0.25f, 0.245f, 0.125f, 0.005f},// Broad shoulder line
        { 0.30f, 0.135f, 0.095f, 0.00f}, // Collar base
        { 0.34f, 0.088f, 0.085f, 0.00f}  // High SOLDIER turtleneck collar
    };
    appendLathe(v, idx, prof, 18, {0.82f, 0.85f, 0.90f}, {1.0f, 1.0f, 1.0f});
    Mesh m; m.upload(v, idx); return m;
}

Mesh createSculptedHead() {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    // Sculpted anime-realistic humanoid head (tapered jaw, cheeks, nose bridge, eye sockets)
    constexpr int rings = 16;
    constexpr int segs = 22;
    for (int r = 0; r <= rings; ++r) {
        float vt = float(r) / float(rings);
        float phi = vt * PI; // 0 = top of skull, PI = chin tip
        float sp = std::sin(phi), cp = std::cos(phi);
        for (int s = 0; s <= segs; ++s) {
            float ut = float(s) / float(segs);
            float theta = ut * TWO_PI; // PI/2 = front (+Z)
            float ca = std::cos(theta), sa = std::sin(theta);

            float rx = 0.108f;
            float ry = 0.132f;
            float rz = 0.118f;

            // Taper lower face into realistic chin/jawline
            if (cp < 0.0f) {
                float jawT = clampf(-cp, 0.0f, 1.0f);
                rx *= lerpf(1.0f, 0.62f, jawT * jawT);
                rz *= lerpf(1.0f, 0.78f, jawT);
            }
            // Subtle nose bridge on front center (sa > 0.85, cp around -0.05..0.12)
            float frontMask = smoothstep(0.84f, 0.99f, sa);
            float noseMask = frontMask * (1.0f - smoothstep(0.0f, 0.22f, std::fabs(cp - 0.02f)));
            rz += noseMask * 0.016f;

            Vec3 p{sp * ca * rx, cp * ry, sp * sa * rz};
            Vec3 col{1.0f, 1.0f, 1.0f};

            // Subtle FF7 SOLDIER Mako-glowing eyes & brows baked cleanly on face front
            if (sa > 0.65f && cp > -0.10f && cp < 0.18f) {
                float ex = std::fabs(ca) - 0.34f;
                float ey = cp - 0.03f;
                float eyeD = std::sqrt(ex * ex * 2.2f + ey * ey * 6.5f);
                if (eyeD < 0.14f) {
                    col = Vec3(0.22f, 0.78f, 0.82f); // Luminous Mako SOLDIER irises!
                } else if (eyeD < 0.19f) {
                    col = Vec3(0.18f, 0.16f, 0.20f); // Eyelash/outline
                }
            }
            // Subtle warm cheek/chin shading
            if (cp < -0.45f) col *= 0.92f;

            v.push_back({p, p.normalized(), {ut, vt}, col});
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
    recomputeSmoothNormals(v, idx, 0, 0);
    Mesh m; m.upload(v, idx); return m;
}

Mesh createSculptedPauldron() {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    // Curved metallic dome shoulder guard (half-ellipsoid shell with lip!)
    constexpr int rings = 8;
    constexpr int segs = 14;
    for (int r = 0; r <= rings; ++r) {
        float vt = float(r) / float(rings);
        float phi = vt * PI * 0.56f;
        float sp = std::sin(phi), cp = std::cos(phi);
        for (int s = 0; s <= segs; ++s) {
            float ut = float(s) / float(segs);
            float theta = ut * TWO_PI;
            Vec3 p{sp * std::cos(theta) * 0.145f, cp * 0.115f, sp * std::sin(theta) * 0.155f};
            Vec3 col = (r >= rings - 1) ? Vec3(0.95f, 0.88f, 0.68f) : Vec3(0.82f, 0.86f, 0.92f);
            v.push_back({p, p.normalized(), {ut, vt}, col});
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
    recomputeSmoothNormals(v, idx, 0, 0);
    Mesh m; m.upload(v, idx); return m;
}

Mesh createFlowingCape() {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    // Sleek draped asymmetric FF7 SOLDIER / Sephiroth coat-tail cape!
    constexpr int rows = 8;
    constexpr int cols = 8;
    for (int r = 0; r <= rows; ++r) {
        float tv = float(r) / float(rows);
        float y = lerpf(0.24f, -0.68f, tv);
        float width = lerpf(0.20f, 0.36f, tv);
        float zSweep = -0.11f - tv * 0.14f - tv * tv * 0.08f;
        for (int c = 0; c <= cols; ++c) {
            float tu = float(c) / float(cols);
            float nx = (tu - 0.5f) * 2.0f;
            float x = nx * width;
            float fold = std::sin(tu * PI * 3.0f) * 0.024f * tv + (1.0f - nx * nx) * 0.03f;
            Vec3 p{x, y, zSweep - fold};
            Vec3 col = lerp(Vec3(0.95f, 0.96f, 1.0f), Vec3(0.55f, 0.60f, 0.68f), tv);
            v.push_back({p, {0, 0, -1}, {tu, tv}, col});
        }
    }
    int stride = cols + 1;
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            uint32_t a = static_cast<uint32_t>(r * stride + c);
            uint32_t b = a + static_cast<uint32_t>(stride);
            // Double-sided cape triangles
            idx.insert(idx.end(), {a, b, a + 1, a + 1, b, b + 1});
            idx.insert(idx.end(), {a, a + 1, b, a + 1, b + 1, b});
        }
    }
    recomputeSmoothNormals(v, idx, 0, 0);
    Mesh m; m.upload(v, idx); return m;
}

Mesh createHairStyle(int style) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    Vec3 rootCol{0.74f, 0.72f, 0.76f};
    Vec3 tipCol{1.05f, 1.05f, 1.05f};

    // Sculpted snug cranial hair cap so there are zero bald gaps
    appendOrganicPuff(v, idx, {0.0f, 0.045f, -0.015f}, {0.116f, 0.098f, 0.122f}, 301u + uint32_t(style), rootCol, tipCol, 7, 12);

    if (style == 0) {
        // 0: ICONIC SPIKY SOLDIER (sweeping curved FF7 Remake Cloud/Zack locks)
        appendCurvedHairStrand(v, idx, { 0.02f, 0.09f,  0.05f}, { 0.06f, 0.22f,  0.14f}, { 0.10f, 0.24f,  0.25f}, 0.055f, 0.030f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, {-0.04f, 0.09f,  0.05f}, {-0.10f, 0.20f,  0.13f}, {-0.16f, 0.20f,  0.22f}, 0.052f, 0.028f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, { 0.00f, 0.10f,  0.00f}, { 0.03f, 0.26f,  0.03f}, { 0.06f, 0.32f, -0.02f}, 0.058f, 0.032f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, { 0.08f, 0.07f,  0.01f}, { 0.17f, 0.15f,  0.03f}, { 0.24f, 0.13f,  0.05f}, 0.048f, 0.025f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, {-0.08f, 0.07f,  0.01f}, {-0.17f, 0.14f,  0.03f}, {-0.23f, 0.12f,  0.04f}, 0.048f, 0.025f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, { 0.05f, 0.08f, -0.05f}, { 0.13f, 0.17f, -0.14f}, { 0.17f, 0.13f, -0.22f}, 0.050f, 0.026f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, {-0.05f, 0.08f, -0.05f}, {-0.13f, 0.17f, -0.14f}, {-0.17f, 0.13f, -0.22f}, 0.050f, 0.026f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, { 0.00f, 0.05f, -0.08f}, { 0.00f, 0.09f, -0.18f}, { 0.00f, 0.02f, -0.25f}, 0.052f, 0.026f, rootCol, tipCol);
        // Cheek-framing locks
        appendCurvedHairStrand(v, idx, { 0.09f, 0.04f,  0.05f}, { 0.12f, -0.02f, 0.10f}, { 0.10f, -0.09f, 0.11f}, 0.032f, 0.015f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, {-0.09f, 0.04f,  0.05f}, {-0.12f, -0.02f, 0.10f}, {-0.10f, -0.09f, 0.11f}, 0.032f, 0.015f, rootCol, tipCol);
    } else if (style == 1) {
        // 1: LONG SWEPT (Sephiroth / Aerith flowing shoulder-length strands!)
        for (int i = -3; i <= 3; ++i) {
            float x = float(i) * 0.036f;
            float flare = float(i) * 0.055f;
            float zBack = -0.07f - (1.0f - std::fabs(float(i)) / 4.0f) * 0.05f;
            appendCurvedHairStrand(v, idx, {x, 0.07f, zBack}, {flare, -0.10f, zBack - 0.08f}, {flare * 1.3f, -0.34f, zBack - 0.12f}, 0.046f, 0.024f, rootCol, tipCol);
        }
        // Sweeping front bangs
        appendCurvedHairStrand(v, idx, { 0.04f, 0.10f, 0.05f}, { 0.11f, 0.06f, 0.11f}, { 0.13f, -0.12f, 0.09f}, 0.038f, 0.018f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, {-0.04f, 0.10f, 0.05f}, {-0.11f, 0.06f, 0.11f}, {-0.13f, -0.12f, 0.09f}, 0.038f, 0.018f, rootCol, tipCol);
    } else if (style == 2) {
        // 2: TACTICAL SHORT (Sleek cropped SOLDIER swept crest)
        appendCurvedHairStrand(v, idx, { 0.00f, 0.10f,  0.03f}, { 0.04f, 0.15f,  0.10f}, { 0.08f, 0.12f,  0.15f}, 0.048f, 0.022f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, {-0.05f, 0.09f,  0.03f}, {-0.04f, 0.14f,  0.09f}, {-0.02f, 0.10f,  0.14f}, 0.044f, 0.020f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, { 0.00f, 0.11f, -0.02f}, { 0.01f, 0.16f, -0.05f}, { 0.02f, 0.13f, -0.12f}, 0.052f, 0.024f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, { 0.07f, 0.07f, -0.02f}, { 0.10f, 0.08f, -0.08f}, { 0.08f, 0.01f, -0.12f}, 0.040f, 0.018f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, {-0.07f, 0.07f, -0.02f}, {-0.10f, 0.08f, -0.08f}, {-0.08f, 0.01f, -0.12f}, 0.040f, 0.018f, rootCol, tipCol);
    } else {
        // 3: TWIN LOCKS & HIGH PONYTAIL (Tifa / Ronin warrior silhouette!)
        appendCurvedHairStrand(v, idx, {0.0f, 0.09f, -0.09f}, {0.0f, 0.06f, -0.22f}, {0.0f, -0.28f, -0.26f}, 0.062f, 0.036f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, {0.02f, 0.08f, -0.09f}, {0.06f, 0.02f, -0.20f}, {0.08f, -0.24f, -0.23f}, 0.044f, 0.024f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, {-0.02f, 0.08f, -0.09f}, {-0.06f, 0.02f, -0.20f}, {-0.08f, -0.24f, -0.23f}, 0.044f, 0.024f, rootCol, tipCol);
        // Long twin front framing locks
        appendCurvedHairStrand(v, idx, { 0.08f, 0.07f, 0.05f}, { 0.13f, -0.02f, 0.10f}, { 0.11f, -0.20f, 0.09f}, 0.036f, 0.016f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, {-0.08f, 0.07f, 0.05f}, {-0.13f, -0.02f, 0.10f}, {-0.11f, -0.20f, 0.09f}, 0.036f, 0.016f, rootCol, tipCol);
        appendCurvedHairStrand(v, idx, { 0.00f, 0.10f, 0.06f}, { 0.02f, 0.12f, 0.13f}, {-0.02f, 0.04f, 0.15f}, 0.040f, 0.018f, rootCol, tipCol);
    }

    Mesh m; m.upload(v, idx); return m;
}

// ============================================================================
// 4 Sculpted Weapon Classes (Buster Sword, Katana, Knight Sword+Shield, Staff)
// ============================================================================

Mesh createBusterSword() {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;

    appendBox(v, idx, {0.0f, -0.08f, 0.0f}, {0.034f, 0.24f, 0.034f}, {0.22f, 0.16f, 0.13f});
    appendBox(v, idx, {0.0f, -0.34f, 0.0f}, {0.052f, 0.04f, 0.052f}, {0.62f, 0.56f, 0.44f});
    appendBox(v, idx, {0.0f, 0.18f, 0.0f},  {0.22f, 0.052f, 0.062f}, {0.50f, 0.46f, 0.40f});
    appendBox(v, idx, {-0.046f, 0.92f, 0.0f}, {0.125f, 0.72f, 0.026f}, {0.20f, 0.24f, 0.30f});
    appendBox(v, idx, {0.102f, 0.92f, 0.0f},  {0.052f, 0.72f, 0.013f}, {0.86f, 0.91f, 0.97f});
    Mat4 tipM = Mat4::translate({-0.02f, 1.64f, 0.0f}) * Mat4::rotateZ(0.24f) * Mat4::translate({0.02f, 0.11f, 0.0f});
    appendBox(v, idx, {0.0f, 0.0f, 0.0f}, {0.112f, 0.12f, 0.018f}, {0.72f, 0.78f, 0.86f}, tipM);
    // Glowing Materia slots
    appendBox(v, idx, {-0.02f, 0.42f, 0.0f}, {0.044f, 0.044f, 0.038f}, {0.18f, 1.0f, 0.58f});
    appendBox(v, idx, {-0.02f, 0.58f, 0.0f}, {0.044f, 0.044f, 0.038f}, {1.00f, 0.32f, 0.16f});

    Mesh m; m.upload(v, idx); return m;
}

Mesh createKatana() {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    // Wrapped tsuka hilt + ornate golden tsuba guard
    appendBox(v, idx, {0.0f, -0.10f, 0.0f}, {0.026f, 0.26f, 0.028f}, {0.14f, 0.14f, 0.20f});
    appendBox(v, idx, {0.0f, 0.17f, 0.0f},  {0.088f, 0.018f, 0.088f}, {0.88f, 0.74f, 0.34f});
    // Graceful curved long Masamune blade (6 gently curving segments)
    for (int i = 0; i < 6; ++i) {
        float y0 = 0.19f + float(i) * 0.28f;
        float curveX = -float(i * i) * 0.0055f;
        float tilt = float(i) * 0.028f;
        float width = lerpf(0.032f, 0.018f, float(i) / 6.0f);
        Mat4 m = Mat4::translate({curveX, y0 + 0.14f, 0.0f}) * Mat4::rotateZ(tilt);
        appendBox(v, idx, {0.0f, 0.0f, 0.0f}, {width, 0.145f, 0.009f}, {0.90f, 0.94f, 1.00f}, m);
    }
    Mesh m; m.upload(v, idx); return m;
}

Mesh createKnightSword() {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    appendBox(v, idx, {0.0f, -0.08f, 0.0f}, {0.028f, 0.18f, 0.028f}, {0.24f, 0.16f, 0.12f});
    appendBox(v, idx, {0.0f, 0.12f, 0.0f},  {0.16f, 0.032f, 0.042f}, {0.72f, 0.66f, 0.44f});
    appendBox(v, idx, {0.0f, 0.68f, 0.0f},  {0.056f, 0.56f, 0.014f}, {0.84f, 0.90f, 0.96f});
    appendBox(v, idx, {0.0f, 0.62f, 0.0f},  {0.020f, 0.42f, 0.022f}, {0.18f, 0.92f, 0.88f});
    Mesh m; m.upload(v, idx); return m;
}

Mesh createMakoShield() {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    // Sleek armored hexagonal kite shield with glowing Mako crystal core!
    appendBox(v, idx, {0.0f, 0.0f, 0.0f},   {0.28f, 0.36f, 0.032f}, {0.24f, 0.30f, 0.40f});
    appendBox(v, idx, {0.0f, -0.34f, 0.0f}, {0.19f, 0.14f, 0.028f}, {0.24f, 0.30f, 0.40f});
    appendBox(v, idx, {0.0f, 0.02f, 0.03f}, {0.16f, 0.22f, 0.020f}, {0.20f, 0.94f, 0.86f});
    Mesh m; m.upload(v, idx); return m;
}

Mesh createMakoStaff() {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    // Tall slender silver-and-obsidian arcane rod + crescent cradle + glowing Lifestream orb
    std::vector<Vec4> shaft = {
        {-0.35f, 0.024f, 0.024f, 0},
        { 1.38f, 0.028f, 0.028f, 0},
        { 1.48f, 0.058f, 0.058f, 0}
    };
    appendLathe(v, idx, shaft, 10, {0.28f, 0.32f, 0.38f}, {0.72f, 0.78f, 0.86f});
    appendBox(v, idx, {-0.10f, 1.62f, 0.0f}, {0.022f, 0.16f, 0.022f}, {0.78f, 0.82f, 0.88f}, Mat4::rotateZ(-0.35f));
    appendBox(v, idx, { 0.10f, 1.62f, 0.0f}, {0.022f, 0.16f, 0.022f}, {0.78f, 0.82f, 0.88f}, Mat4::rotateZ( 0.35f));
    appendOrganicPuff(v, idx, {0.0f, 1.68f, 0.0f}, {0.11f, 0.11f, 0.11f}, 812u, {0.15f, 0.88f, 0.78f}, {0.65f, 1.0f, 0.96f}, 8, 12);
    Mesh m; m.upload(v, idx); return m;
}

// ============================================================================
// Organic Sculpted World Props (Lush Trees, Craggy Boulders, Ornate Lamps)
// ============================================================================

Mesh createOrganicTreeTrunk() {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    // Root flare -> gently curved trunk -> branching crown boughs
    std::vector<Vec4> trunk = {
        {0.00f, 0.44f, 0.42f,  0.00f},
        {0.45f, 0.27f, 0.26f,  0.03f},
        {1.35f, 0.22f, 0.21f,  0.06f},
        {2.45f, 0.18f, 0.18f,  0.02f},
        {3.55f, 0.13f, 0.13f, -0.04f},
        {4.20f, 0.07f, 0.07f, -0.06f}
    };
    appendLathe(v, idx, trunk, 12, {0.58f, 0.50f, 0.44f}, {0.88f, 0.82f, 0.76f});
    // 3 organic upper boughs
    appendCurvedHairStrand(v, idx, {0, 3.0f, 0}, {0.65f, 3.65f, 0.30f}, {1.25f, 4.15f, 0.55f}, 0.11f, 0.04f, {0.65f, 0.56f, 0.48f}, {0.8f, 0.72f, 0.64f}, 7);
    appendCurvedHairStrand(v, idx, {0, 3.1f, 0}, {-0.62f, 3.72f, 0.25f}, {-1.18f, 4.20f, 0.45f}, 0.10f, 0.04f, {0.65f, 0.56f, 0.48f}, {0.8f, 0.72f, 0.64f}, 7);
    appendCurvedHairStrand(v, idx, {0, 3.2f, 0}, {0.05f, 3.80f, -0.58f}, {0.10f, 4.28f, -1.10f}, 0.10f, 0.04f, {0.65f, 0.56f, 0.48f}, {0.8f, 0.72f, 0.64f}, 7);
    Mesh m; m.upload(v, idx); return m;
}

Mesh createOrganicTreeCanopy() {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    // Lush multi-cluster organic billowing leaf puffs (replaces rigid flat cones!)
    Vec3 dark{0.42f, 0.54f, 0.48f};
    Vec3 light{1.05f, 1.12f, 1.00f};
    appendOrganicPuff(v, idx, { 0.00f, 4.85f,  0.00f}, {1.38f, 1.08f, 1.38f}, 101u, dark, light);
    appendOrganicPuff(v, idx, { 1.05f, 4.25f,  0.45f}, {0.98f, 0.76f, 0.96f}, 202u, dark, light);
    appendOrganicPuff(v, idx, {-1.02f, 4.30f,  0.40f}, {0.96f, 0.78f, 0.94f}, 303u, dark, light);
    appendOrganicPuff(v, idx, { 0.15f, 4.35f, -0.98f}, {1.02f, 0.78f, 0.98f}, 404u, dark, light);
    appendOrganicPuff(v, idx, {-0.35f, 5.55f,  0.22f}, {0.85f, 0.72f, 0.85f}, 505u, dark, light);
    Mesh m; m.upload(v, idx); return m;
}

Mesh createOrganicBoulder(uint32_t seed) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    appendOrganicPuff(v, idx, {0.0f, 0.45f, 0.0f}, {1.20f, 0.78f, 1.08f}, seed, {0.55f, 0.58f, 0.64f}, {1.02f, 1.04f, 1.08f}, 10, 14);
    Mesh m; m.upload(v, idx); return m;
}

Mesh createStreetLantern() {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    // Sculpted Midgar-Victorian tapered metal street lamp post with curved arm!
    std::vector<Vec4> pole = {
        {0.00f, 0.24f, 0.24f, 0},
        {0.35f, 0.14f, 0.14f, 0},
        {0.55f, 0.08f, 0.08f, 0},
        {3.20f, 0.06f, 0.06f, 0},
        {3.45f, 0.12f, 0.12f, 0}
    };
    appendLathe(v, idx, pole, 10, {0.32f, 0.36f, 0.42f}, {0.62f, 0.68f, 0.76f});
    appendCurvedHairStrand(v, idx, {0, 3.28f, 0}, {0.25f, 3.62f, 0}, {0.52f, 3.45f, 0}, 0.045f, 0.032f, {0.5f, 0.55f, 0.62f}, {0.7f, 0.75f, 0.82f}, 7);
    Mesh m; m.upload(v, idx); return m;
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

            float macro = fbm2D(x * 0.08f, z * 0.08f, 3, 707u);
            float micro = fbm2D(x * 0.32f, z * 0.32f, 2, 811u);
            Vec3 grass = lerp(Vec3(0.13f, 0.25f, 0.16f), Vec3(0.26f, 0.37f, 0.21f), macro * 0.75f + micro * 0.25f);
            Vec3 mossRock = lerp(Vec3(0.20f, 0.24f, 0.29f), Vec3(0.34f, 0.38f, 0.43f), macro);
            Vec3 cobble = lerp(Vec3(0.28f, 0.32f, 0.39f), Vec3(0.41f, 0.45f, 0.50f), macro);
            Vec3 ruinsStone = lerp(Vec3(0.18f, 0.25f, 0.31f), Vec3(0.16f, 0.36f, 0.39f), macro);
            Vec3 sand = Vec3(0.44f, 0.40f, 0.32f);

            Vec3 col = grass;
            float slope = 1.0f - clampf(n.y, 0.0f, 1.0f);
            col = lerp(col, mossRock, smoothstep(0.08f, 0.28f, slope));

            float shoreMask = 1.0f - smoothstep(0.05f, 0.72f, std::fabs(y - WorldTerrain::WATER_LEVEL));
            col = lerp(col, sand, shoreMask * 0.85f);

            float qDist = std::sqrt((x - 36.0f) * (x - 36.0f) + (z + 24.0f) * (z + 24.0f));
            col = lerp(col, mossRock * 0.92f, 1.0f - smoothstep(12.0f, 24.0f, qDist));

            float rDist = std::sqrt(x * x + (z + 44.0f) * (z + 44.0f));
            col = lerp(col, ruinsStone, 1.0f - smoothstep(13.0f, 22.0f, rDist));

            float townDist = std::sqrt(x * x + z * z);
            float plazaMask = 1.0f - smoothstep(13.5f, 18.0f, townDist);
            col = lerp(col, cobble, plazaMask);

            float roadNS = (1.0f - smoothstep(1.9f, 3.3f, std::fabs(x))) *
                           (1.0f - smoothstep(42.0f, 47.0f, std::fabs(z)));
            float roadEW = (1.0f - smoothstep(1.9f, 3.3f, std::fabs(z))) *
                           (1.0f - smoothstep(32.0f, 37.0f, std::fabs(x)));
            col = lerp(col, cobble * 0.92f, std::max(roadNS, roadEW) * 0.9f);

            float ringDist = std::fabs(townDist - 7.5f);
            if (ringDist < 0.42f) {
                col = lerp(col, Vec3(0.18f, 0.84f, 0.80f), 1.0f - ringDist / 0.42f);
            }

            v.push_back({{x, y, z}, n, {x * 0.18f, z * 0.18f}, col});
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

    Mesh m; m.upload(v, idx); return m;
}

Mesh createWaterPlane(int gridRes) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    float minX = 8.0f, maxX = 56.0f, minZ = 2.0f, maxZ = 58.0f;
    float y = WorldTerrain::WATER_LEVEL;
    for (int gz = 0; gz <= gridRes; ++gz) {
        float tz = float(gz) / float(gridRes);
        float z = lerpf(minZ, maxZ, tz);
        for (int gx = 0; gx <= gridRes; ++gx) {
            float tx = float(gx) / float(gridRes);
            float x = lerpf(minX, maxX, tx);
            float terrainY = WorldTerrain::getHeight(x, z);
            float depth = clampf((y - terrainY) / 2.2f, 0.0f, 1.0f);
            v.push_back({{x, y, z}, {0, 1, 0}, {tx * 10.0f, tz * 10.0f}, {depth, 0.45f, 0.56f}});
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
    Mesh m; m.upload(v, idx); return m;
}

Mesh createSubdividedSpriteGrid(int cols, int rows) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    v.reserve(static_cast<size_t>((cols + 1) * (rows + 1)));
    idx.reserve(static_cast<size_t>(cols * rows * 6));
    for (int r = 0; r <= rows; ++r) {
        float fy = float(r) / float(rows); // 0 at bottom (feet), 1 at top (head/crown)
        for (int c = 0; c <= cols; ++c) {
            float fx = float(c) / float(cols); // 0..1
            float px = fx - 0.5f;              // -0.5..0.5
            v.push_back({{px, fy, 0.0f}, {0, 0, 1}, {fx, 1.0f - fy}, {1, 1, 1}});
        }
    }
    int stride = cols + 1;
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            uint32_t a = static_cast<uint32_t>(r * stride + c);
            uint32_t b = a + static_cast<uint32_t>(stride);
            idx.insert(idx.end(), {a, a + 1, b + 1, a, b + 1, b});
        }
    }
    Mesh m; m.upload(v, idx); return m;
}

Mesh createGrassField() {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    v.reserve(24000);
    idx.reserve(42000);

    // Scatter lush, slender, curved 3D grass tufts & glowing Lifestream wildflowers across natural meadows & woods
    const int gridN = 82;
    const float span = 52.0f;
    for (int gz = -gridN; gz <= gridN; ++gz) {
        for (int gx = -gridN; gx <= gridN; ++gx) {
            float h0 = hash21(gx, gz, 1337u);
            if (h0 < 0.44f) continue; // dense lush meadow coverage

            float jx = (hash21(gx, gz, 2001u) - 0.5f) * 0.62f;
            float jz = (hash21(gx, gz, 3007u) - 0.5f) * 0.62f;
            float x = (float(gx) / float(gridN)) * span + jx;
            float z = (float(gz) / float(gridN)) * span + jz;

            // Skip cobblestone Citadel plaza, roads, river water, quarry rocks, and ruins stone
            float distTown = std::sqrt(x * x + z * z);
            if (distTown < 15.2f) continue;
            if (std::fabs(x) < 3.4f && std::fabs(z) < 46.0f) continue;
            if (std::fabs(z) < 3.4f && std::fabs(x) < 36.0f) continue;
            if (WorldTerrain::isOnBridge(x, z) || WorldTerrain::isOnPier(x, z)) continue;

            float y = WorldTerrain::getHeight(x, z);
            if (y < WorldTerrain::WATER_LEVEL + 0.16f) continue;

            float qDist = std::sqrt((x - 36.0f) * (x - 36.0f) + (z + 24.0f) * (z + 24.0f));
            if (qDist < 17.0f) continue;
            float rDist = std::sqrt(x * x + (z + 44.0f) * (z + 44.0f));
            if (rDist < 15.5f) continue;

            Vec3 n = WorldTerrain::getNormal(x, z);
            if (n.y < 0.80f) continue;

            // Build slender, gracefully arching 3-blade grass tufts!
            float hRand = hash21(gx, gz, 4111u);
            float isFlower = (hash21(gx, gz, 5227u) > 0.92f) ? 1.0f : 0.0f;
            float bladeH = (0.30f + hRand * 0.36f) * (isFlower > 0.5f ? 1.18f : 1.0f);
            float bladeW = 0.032f + hRand * 0.018f;
            float baseAngle = hash21(gx, gz, 6199u) * TWO_PI;
            float phase = hash21(gx, gz, 7331u) * TWO_PI;

            Vec3 rootCol = {0.07f, 0.14f, 0.08f};
            Vec3 midCol  = lerp(Vec3(0.11f, 0.26f, 0.13f), Vec3(0.18f, 0.34f, 0.16f), hRand);
            Vec3 tipCol  = lerp(Vec3(0.20f, 0.42f, 0.18f), Vec3(0.32f, 0.50f, 0.21f), hRand);
            if (isFlower > 0.5f) {
                tipCol = (hash21(gx, gz, 8821u) > 0.45f)
                             ? Vec3(0.24f, 0.96f, 0.88f)
                             : Vec3(0.98f, 0.84f, 0.36f);
            }

            int bladesInTuft = (distTown < 34.0f) ? 3 : 2;
            for (int b = 0; b < bladesInTuft; ++b) {
                float a = baseAngle + float(b) * 2.094f;
                float ca = std::cos(a), sa = std::sin(a);
                float offX = ca * 0.055f, offZ = sa * 0.055f;
                float bx = x + offX, bz = z + offZ;
                float bh = bladeH * (0.85f + 0.15f * float(b));
                Vec3 side{-sa * bladeW, 0.0f, ca * bladeW};
                Vec3 lean{ca * bh * 0.36f, 0.0f, sa * bh * 0.36f};

                uint32_t base = static_cast<uint32_t>(v.size());
                v.push_back({{bx - side.x, y - 0.03f, bz - side.z}, {bx, bz, 0.0f}, {phase, isFlower}, rootCol});
                v.push_back({{bx + side.x, y - 0.03f, bz + side.z}, {bx, bz, 0.0f}, {phase, isFlower}, rootCol});
                v.push_back({{bx - side.x * 0.52f + lean.x * 0.42f, y + bh * 0.56f, bz - side.z * 0.52f + lean.z * 0.42f},
                             {bx, bz, 0.45f}, {phase, isFlower}, midCol});
                v.push_back({{bx + side.x * 0.52f + lean.x * 0.42f, y + bh * 0.56f, bz + side.z * 0.52f + lean.z * 0.42f},
                             {bx, bz, 0.45f}, {phase, isFlower}, midCol});
                v.push_back({{bx + lean.x, y + bh, bz + lean.z}, {bx, bz, 1.0f}, {phase, isFlower}, tipCol});

                idx.insert(idx.end(), {
                    base + 0, base + 1, base + 3,
                    base + 0, base + 3, base + 2,
                    base + 2, base + 3, base + 4
                });
            }
        }
    }

    Mesh m; m.upload(v, idx); return m;
}

Mesh createBannerCloth(float width, float height, int segsX, int segsY) {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    for (int r = 0; r <= segsY; ++r) {
        float tv = float(r) / float(segsY); // 0 at top mount -> 1 at bottom swallowtail tip
        for (int c = 0; c <= segsX; ++c) {
            float tu = float(c) / float(segsX);
            float cx = (tu - 0.5f) * width;
            // Swallowtail V-notch at the bottom edge of the banner
            float edgeDist = std::fabs(tu - 0.5f) * 2.0f; // 0 center, 1 edge
            float localH = height * (1.0f - (1.0f - edgeDist) * 0.18f * smoothstep(0.65f, 1.0f, tv));
            float py = -tv * localH;
            // Rich SOLDIER banner colors: deep navy with gold trim & glowing cyan center stripe
            Vec3 col = {0.12f, 0.22f, 0.42f};
            if (edgeDist > 0.82f) col = {0.88f, 0.72f, 0.28f};
            else if (edgeDist < 0.18f) col = {0.18f, 0.92f, 0.84f};
            v.push_back({{cx, py, 0.0f}, {0, 0, 1}, {tu, tv}, col});
        }
    }
    int stride = segsX + 1;
    for (int r = 0; r < segsY; ++r) {
        for (int c = 0; c < segsX; ++c) {
            uint32_t a = static_cast<uint32_t>(r * stride + c);
            uint32_t b = a + static_cast<uint32_t>(stride);
            idx.insert(idx.end(), {a, b, a + 1, a + 1, b, b + 1});
        }
    }
    Mesh m; m.upload(v, idx); return m;
}

Mesh createFullscreenQuad() {
    std::vector<Vertex> v = {
        {{-1, -1, 0}, {0, 0, 1}, {0, 0}, {1, 1, 1}},
        {{ 1, -1, 0}, {0, 0, 1}, {1, 0}, {1, 1, 1}},
        {{ 1,  1, 0}, {0, 0, 1}, {1, 1}, {1, 1, 1}},
        {{-1,  1, 0}, {0, 0, 1}, {0, 1}, {1, 1, 1}}
    };
    std::vector<uint32_t> idx = {0, 1, 2, 0, 2, 3};
    Mesh m; m.upload(v, idx); return m;
}

} // namespace MeshFactory
} // namespace mr
