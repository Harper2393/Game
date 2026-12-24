#pragma once

#include "math/Math.hpp"
#include <string>

namespace mr {

enum class Biome : uint8_t {
    CitadelPlaza = 0,
    MakoForest   = 1,
    LuminousRiver = 2,
    CrystalQuarry = 3,
    AncientRuins  = 4
};

class WorldTerrain {
public:
    static constexpr float WORLD_HALF_SIZE = 68.0f;
    static constexpr float WATER_LEVEL = -0.38f;

    static float getHeight(float x, float z);
    static float getWalkHeight(float x, float z);
    static Vec3 getNormal(float x, float z);
    static Biome getBiome(float x, float z);
    static const char* getBiomeName(Biome b);
    static bool isOnBridge(float x, float z);
    static bool isOnPier(float x, float z);
    static bool isWalkable(float x, float z);
    static bool isWater(float x, float z);
};

} // namespace mr
