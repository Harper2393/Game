#pragma once

#include "engine/Platform.hpp"
#include <cstdint>
#include <vector>

namespace mr {

enum class MaterialTex : uint8_t {
    White = 0,
    CobbleStone,
    ReactorSteel,
    TimberPlaster,
    MakoCrystal,
    OrganicBark,
    TerrainDetail,
    Count
};

struct TexturePair {
    GLuint albedo = 0;
    GLuint normal = 0;
};

class TextureLibrary {
public:
    ~TextureLibrary();
    void init();
    void destroy();
    const TexturePair& get(MaterialTex t) const { return textures_[static_cast<size_t>(t)]; }

private:
    TexturePair textures_[static_cast<size_t>(MaterialTex::Count)];

    GLuint uploadRGBA(int w, int h, const std::vector<uint8_t>& pixels, bool repeat = true);
    TexturePair generateCobble(int size);
    TexturePair generateReactorSteel(int size);
    TexturePair generateTimberPlaster(int size);
    TexturePair generateMakoCrystal(int size);
    TexturePair generateOrganicBark(int size);
    TexturePair generateTerrainDetail(int size);
    TexturePair generateWhite();
    std::vector<uint8_t> heightToNormal(int size, const std::vector<float>& heights, float strength);
};

} // namespace mr
