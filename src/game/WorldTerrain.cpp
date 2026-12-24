#include "game/WorldTerrain.hpp"
#include <cmath>

namespace mr {

float WorldTerrain::getHeight(float x, float z) {
    // Base gentle rolling hills
    float n1 = fbm2D(x * 0.032f + 11.3f, z * 0.032f - 7.1f, 4, 401u) - 0.5f;
    float n2 = fbm2D(x * 0.09f - 3.7f, z * 0.09f + 19.2f, 3, 991u) - 0.5f;
    float h = n1 * 3.8f + n2 * 0.65f;

    // Flatten Aetherbrook Citadel plaza around (0, 0)
    float distTown = std::sqrt(x * x + z * z);
    float townFlat = 1.0f - smoothstep(13.0f, 23.0f, distTown);
    h = lerpf(h, 0.25f, townFlat);

    // Flatten connecting stone roads (N-S and E-W)
    float roadNS = (1.0f - smoothstep(2.2f, 5.2f, std::fabs(x))) *
                   (1.0f - smoothstep(42.0f, 50.0f, std::fabs(z)));
    float roadEW = (1.0f - smoothstep(2.2f, 5.2f, std::fabs(z))) *
                   (1.0f - smoothstep(32.0f, 42.0f, std::fabs(x)));
    float roadMask = std::max(roadNS, roadEW);
    h = lerpf(h, 0.22f, roadMask * 0.72f);

    // Carve Luminous River channel in the Southeast (x > 12, z > 4)
    // Curves gently from (18, 45) through (28, 20) to (46, 8)
    float riverCenterX = 25.0f + std::sin(z * 0.075f) * 7.5f + std::max(0.0f, (24.0f - z) * 0.65f);
    float distRiver = std::fabs(x - riverCenterX);
    float riverSouthMask = smoothstep(2.0f, 12.0f, z);
    float riverCut = (1.0f - smoothstep(5.5f, 12.5f, distRiver)) * riverSouthMask;
    h -= riverCut * 2.15f;

    // Raise Crystal Quarry cliffs in the East / Northeast
    float quarryDist = std::sqrt((x - 36.0f) * (x - 36.0f) + (z + 24.0f) * (z + 24.0f));
    float quarryPlateau = 1.0f - smoothstep(10.0f, 22.0f, quarryDist);
    float quarryRim = smoothstep(12.0f, 20.0f, quarryDist) * (1.0f - smoothstep(20.0f, 30.0f, quarryDist));
    h = lerpf(h, 1.35f, quarryPlateau * 0.8f) + quarryRim * 1.4f;

    // Raise Ancient Mako Tech Ruins sanctuary in the North (0, -44)
    float ruinsDist = std::sqrt(x * x + (z + 44.0f) * (z + 44.0f));
    float ruinsArena = 1.0f - smoothstep(12.0f, 21.0f, ruinsDist);
    h = lerpf(h, 1.65f, ruinsArena);

    // Natural mountain ridge along the world edges
    float edgeDist = std::max(std::fabs(x), std::fabs(z));
    float borderWall = smoothstep(WORLD_HALF_SIZE - 12.0f, WORLD_HALF_SIZE + 4.0f, edgeDist);
    h += borderWall * 8.5f;

    return h;
}

Vec3 WorldTerrain::getNormal(float x, float z) {
    constexpr float e = 0.35f;
    float hL = getHeight(x - e, z);
    float hR = getHeight(x + e, z);
    float hD = getHeight(x, z - e);
    float hU = getHeight(x, z + e);
    return Vec3(hL - hR, 2.0f * e, hD - hU).normalized();
}

Biome WorldTerrain::getBiome(float x, float z) {
    float distTown = std::sqrt(x * x + z * z);
    if (distTown < 18.5f) return Biome::CitadelPlaza;

    if (z < -21.0f && std::fabs(x) < 25.0f) return Biome::AncientRuins;
    if (x > 16.0f && z < 4.0f) return Biome::CrystalQuarry;
    if (x > 10.0f && z >= 4.0f) return Biome::LuminousRiver;
    return Biome::MakoForest;
}

const char* WorldTerrain::getBiomeName(Biome b) {
    switch (b) {
        case Biome::CitadelPlaza:  return "Aetherbrook Citadel";
        case Biome::MakoForest:    return "Whispering Mako Woods";
        case Biome::LuminousRiver: return "Luminous River & Docks";
        case Biome::CrystalQuarry: return "Midgar Crystal Quarry";
        case Biome::AncientRuins:  return "Ancient Mako Ruins";
    }
    return "Mako Realm";
}

bool WorldTerrain::isOnBridge(float x, float z) {
    // Grand Arched Stone & Steel Bridge spanning the Luminous River (x: 13.5..36.5, z: 9.6..14.0)
    return (x >= 13.5f && x <= 36.5f && z >= 9.6f && z <= 14.0f);
}

bool WorldTerrain::isOnPier(float x, float z) {
    return (x >= 14.5f && x <= 26.5f && z >= 17.2f && z <= 21.8f);
}

float WorldTerrain::getWalkHeight(float x, float z) {
    float h = getHeight(x, z);
    if (isOnBridge(x, z)) {
        float u = clampf((x - 13.5f) / 23.0f, 0.0f, 1.0f);
        float arch = std::sin(u * PI);
        float deckY = 0.28f + arch * 1.48f;
        return std::max(h, deckY);
    }
    if (isOnPier(x, z)) {
        return std::max(h, WATER_LEVEL + 0.48f);
    }
    return h;
}

bool WorldTerrain::isWater(float x, float z) {
    if (isOnPier(x, z) || isOnBridge(x, z)) {
        return false;
    }
    return getHeight(x, z) < WATER_LEVEL - 0.05f;
}

bool WorldTerrain::isWalkable(float x, float z) {
    if (std::fabs(x) > WORLD_HALF_SIZE - 5.5f || std::fabs(z) > WORLD_HALF_SIZE - 5.5f) {
        return false;
    }
    // Central Mako Reactor Fountain collision radius
    if (x * x + z * z < 2.65f * 2.65f) {
        return false;
    }
    // Forge building footprint
    if (x > -17.5f && x < -10.5f && z > -12.5f && z < -6.2f) {
        return false;
    }
    // Watchtower building footprint
    if (x > 10.5f && x < 17.2f && z > -12.5f && z < -6.2f) {
        return false;
    }
    if (isWater(x, z)) {
        return false;
    }
    return true;
}

} // namespace mr
