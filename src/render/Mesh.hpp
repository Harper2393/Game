#pragma once

#include "engine/Platform.hpp"
#include "math/Math.hpp"
#include <cstdint>
#include <vector>

namespace mr {

struct Vertex {
    Vec3 pos;
    Vec3 normal;
    Vec2 uv;
    Vec3 color;
};

class Mesh {
public:
    Mesh() = default;
    ~Mesh();

    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;
    Mesh(Mesh&& o) noexcept;
    Mesh& operator=(Mesh&& o) noexcept;

    void upload(const std::vector<Vertex>& verts, const std::vector<uint32_t>& indices);
    void destroy();
    void draw() const;

    bool valid() const { return vao_ != 0 && indexCount_ > 0; }

private:
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLuint ebo_ = 0;
    GLsizei indexCount_ = 0;
};

namespace MeshFactory {
    Mesh createBox(float sx = 1.0f, float sy = 1.0f, float sz = 1.0f, Vec3 col = {1, 1, 1});
    Mesh createCylinder(float rBottom, float rTop, float height, int segs = 14, Vec3 col = {1, 1, 1});
    Mesh createSphere(float radius, int rings = 12, int segs = 18, Vec3 col = {1, 1, 1});
    Mesh createCrystalShard(float radius, float height, Vec3 col = {1, 1, 1});
    Mesh createRing(float innerR, float outerR, int segs = 32, Vec3 col = {1, 1, 1});
    Mesh createSlashCrescent(float innerR, float outerR, float arcAngle = 2.4f, int segs = 22);
    Mesh createBusterSword();
    Mesh createSpikyHeroHair();
    Mesh createTerrain(int gridRes = 124);
    Mesh createWaterPlane(int gridRes = 40);
    Mesh createFullscreenQuad();
}

} // namespace mr
