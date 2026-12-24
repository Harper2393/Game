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
    Mesh createCylinder(float rBottom, float rTop, float height, int segs = 16, Vec3 col = {1, 1, 1});
    Mesh createCapsule(float rBottom, float rTop, float height, int segs = 14, int capRings = 4, Vec3 col = {1, 1, 1});
    Mesh createSphere(float radius, int rings = 14, int segs = 20, Vec3 col = {1, 1, 1});
    Mesh createTorus(float majorR, float minorR, int majorSegs = 28, int minorSegs = 12, Vec3 col = {1, 1, 1});
    Mesh createCrystalShard(float radius, float height, Vec3 col = {1, 1, 1});
    Mesh createRing(float innerR, float outerR, int segs = 36, Vec3 col = {1, 1, 1});
    Mesh createSlashCrescent(float innerR, float outerR, float arcAngle = 2.4f, int segs = 24);

    // Sculpted FF7 Remake-style anatomical character & gear meshes
    Mesh createSculptedTorso();
    Mesh createSculptedHead();
    Mesh createSculptedPauldron();
    Mesh createFlowingCape();
    Mesh createHairStyle(int style); // 0=Spiky SOLDIER, 1=Long Swept, 2=Tactical Short, 3=Twin Locks
    Mesh createBusterSword();
    Mesh createKatana();
    Mesh createKnightSword();
    Mesh createMakoShield();
    Mesh createMakoStaff();

    // Organic sculpted world props (non-Lego!)
    Mesh createOrganicTreeTrunk();
    Mesh createOrganicTreeCanopy();
    Mesh createOrganicBoulder(uint32_t seed = 42u);
    Mesh createStreetLantern();

    Mesh createTerrain(int gridRes = 128);
    Mesh createWaterPlane(int gridRes = 72);
    Mesh createSubdividedSpriteGrid(int cols = 20, int rows = 24);
    Mesh createGrassField();
    Mesh createBannerCloth(float width = 0.85f, float height = 3.2f, int segsX = 8, int segsY = 14);
    Mesh createFullscreenQuad();
}

} // namespace mr
