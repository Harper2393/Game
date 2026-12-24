#include "render/Texture.hpp"
#include "math/Math.hpp"
#include <cmath>

namespace mr {

TextureLibrary::~TextureLibrary() {
    destroy();
}

void TextureLibrary::destroy() {
    for (auto& tp : textures_) {
        if (tp.albedo) glDeleteTextures(1, &tp.albedo);
        if (tp.normal) glDeleteTextures(1, &tp.normal);
        tp = {};
    }
}

void TextureLibrary::init() {
    textures_[static_cast<size_t>(MaterialTex::White)]         = generateWhite();
    textures_[static_cast<size_t>(MaterialTex::CobbleStone)]   = generateCobble(128);
    textures_[static_cast<size_t>(MaterialTex::ReactorSteel)]  = generateReactorSteel(128);
    textures_[static_cast<size_t>(MaterialTex::TimberPlaster)] = generateTimberPlaster(128);
    textures_[static_cast<size_t>(MaterialTex::MakoCrystal)]   = generateMakoCrystal(128);
    textures_[static_cast<size_t>(MaterialTex::OrganicBark)]   = generateOrganicBark(128);
    textures_[static_cast<size_t>(MaterialTex::TerrainDetail)] = generateTerrainDetail(128);
}

GLuint TextureLibrary::uploadRGBA(int w, int h, const std::vector<uint8_t>& pixels, bool repeat) {
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    return tex;
}

std::vector<uint8_t> TextureLibrary::heightToNormal(int size, const std::vector<float>& heights, float strength) {
    std::vector<uint8_t> out(static_cast<size_t>(size * size * 4));
    auto sample = [&](int x, int y) {
        x = (x % size + size) % size;
        y = (y % size + size) % size;
        return heights[static_cast<size_t>(y * size + x)];
    };
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            float dx = (sample(x + 1, y) - sample(x - 1, y)) * strength;
            float dy = (sample(x, y + 1) - sample(x, y - 1)) * strength;
            Vec3 n = Vec3(-dx, -dy, 1.0f).normalized();
            size_t i = static_cast<size_t>((y * size + x) * 4);
            out[i + 0] = static_cast<uint8_t>(clampf((n.x * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
            out[i + 1] = static_cast<uint8_t>(clampf((n.y * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
            out[i + 2] = static_cast<uint8_t>(clampf((n.z * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
            out[i + 3] = 255;
        }
    }
    return out;
}

TexturePair TextureLibrary::generateWhite() {
    std::vector<uint8_t> w = {255, 255, 255, 255};
    std::vector<uint8_t> n = {128, 128, 255, 255};
    return {uploadRGBA(1, 1, w), uploadRGBA(1, 1, n)};
}

TexturePair TextureLibrary::generateCobble(int size) {
    std::vector<uint8_t> alb(static_cast<size_t>(size * size * 4));
    std::vector<float> h(static_cast<size_t>(size * size));

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            float u = float(x) / float(size);
            float v = float(y) / float(size);
            int row = static_cast<int>(v * 6.0f);
            float bx = std::fmod(u * 4.0f + (row % 2) * 0.5f, 1.0f);
            float by = std::fmod(v * 6.0f, 1.0f);

            float edgeX = std::min(bx, 1.0f - bx);
            float edgeY = std::min(by, 1.0f - by);
            float mortar = smoothstep(0.03f, 0.11f, std::min(edgeX, edgeY));
            float grain = fbm2D(u * 14.0f, v * 14.0f, 3, 111u);
            float shade = 0.55f + 0.35f * grain;
            float tileHash = hash21(static_cast<int>(u * 4.0f + (row % 2) * 0.5f), row, 222u);

            float height = mortar * (0.65f + 0.25f * grain + 0.1f * tileHash);
            h[static_cast<size_t>(y * size + x)] = height;

            Vec3 stone = Vec3(0.42f, 0.45f, 0.49f) * (shade * (0.85f + 0.25f * tileHash));
            Vec3 crevice = Vec3(0.14f, 0.22f, 0.23f); // Subtle Mako-moss mortar
            Vec3 col = lerp(crevice, stone, mortar);

            size_t i = static_cast<size_t>((y * size + x) * 4);
            alb[i + 0] = static_cast<uint8_t>(clampf(col.x * 255.0f, 0, 255));
            alb[i + 1] = static_cast<uint8_t>(clampf(col.y * 255.0f, 0, 255));
            alb[i + 2] = static_cast<uint8_t>(clampf(col.z * 255.0f, 0, 255));
            alb[i + 3] = 255;
        }
    }
    auto nrm = heightToNormal(size, h, 3.8f);
    return {uploadRGBA(size, size, alb), uploadRGBA(size, size, nrm)};
}

TexturePair TextureLibrary::generateReactorSteel(int size) {
    std::vector<uint8_t> alb(static_cast<size_t>(size * size * 4));
    std::vector<float> h(static_cast<size_t>(size * size));

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            float u = float(x) / float(size);
            float v = float(y) / float(size);
            float px = std::fmod(u * 2.0f, 1.0f);
            float py = std::fmod(v * 2.0f, 1.0f);
            float seam = smoothstep(0.015f, 0.045f, std::min(std::min(px, 1.0f - px), std::min(py, 1.0f - py)));

            // Rivets in panel corners
            float rx = std::min(std::fabs(px - 0.1f), std::fabs(px - 0.9f));
            float ry = std::min(std::fabs(py - 0.1f), std::fabs(py - 0.9f));
            float rivet = 1.0f - smoothstep(0.025f, 0.045f, std::sqrt(rx * rx + ry * ry));

            float brushed = fbm2D(u * 4.0f, v * 32.0f, 3, 333u);
            float wear = fbm2D(u * 10.0f, v * 10.0f, 3, 444u);
            h[static_cast<size_t>(y * size + x)] = seam * (0.55f + 0.12f * brushed) + rivet * 0.4f;

            Vec3 steel = Vec3(0.32f, 0.36f, 0.42f) * (0.82f + 0.32f * brushed) * (0.85f + 0.2f * wear);
            steel = lerp(Vec3(0.10f, 0.12f, 0.15f), steel, seam);
            steel += Vec3(0.14f, 0.16f, 0.18f) * rivet;

            size_t i = static_cast<size_t>((y * size + x) * 4);
            alb[i + 0] = static_cast<uint8_t>(clampf(steel.x * 255.0f, 0, 255));
            alb[i + 1] = static_cast<uint8_t>(clampf(steel.y * 255.0f, 0, 255));
            alb[i + 2] = static_cast<uint8_t>(clampf(steel.z * 255.0f, 0, 255));
            alb[i + 3] = 255;
        }
    }
    auto nrm = heightToNormal(size, h, 4.5f);
    return {uploadRGBA(size, size, alb), uploadRGBA(size, size, nrm)};
}

TexturePair TextureLibrary::generateTimberPlaster(int size) {
    std::vector<uint8_t> alb(static_cast<size_t>(size * size * 4));
    std::vector<float> h(static_cast<size_t>(size * size));

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            float u = float(x) / float(size);
            float v = float(y) / float(size);
            bool beamX = (u < 0.11f || u > 0.89f || (u > 0.45f && u < 0.55f));
            bool beamY = (v < 0.11f || v > 0.89f);
            bool isTimber = beamX || beamY;

            float n = fbm2D(u * 12.0f, v * 12.0f, 3, 555u);
            float woodGrain = fbm2D(u * 6.0f, v * 28.0f, 3, 666u);
            Vec3 col = isTimber
                ? Vec3(0.28f, 0.19f, 0.13f) * (0.75f + 0.45f * woodGrain)
                : Vec3(0.74f, 0.71f, 0.65f) * (0.86f + 0.22f * n);

            h[static_cast<size_t>(y * size + x)] = isTimber ? (0.85f + 0.15f * woodGrain) : (0.35f + 0.15f * n);

            size_t i = static_cast<size_t>((y * size + x) * 4);
            alb[i + 0] = static_cast<uint8_t>(clampf(col.x * 255.0f, 0, 255));
            alb[i + 1] = static_cast<uint8_t>(clampf(col.y * 255.0f, 0, 255));
            alb[i + 2] = static_cast<uint8_t>(clampf(col.z * 255.0f, 0, 255));
            alb[i + 3] = 255;
        }
    }
    auto nrm = heightToNormal(size, h, 3.6f);
    return {uploadRGBA(size, size, alb), uploadRGBA(size, size, nrm)};
}

TexturePair TextureLibrary::generateMakoCrystal(int size) {
    std::vector<uint8_t> alb(static_cast<size_t>(size * size * 4));
    std::vector<float> h(static_cast<size_t>(size * size));

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            float u = float(x) / float(size);
            float v = float(y) / float(size);
            float facet1 = std::fabs(std::sin((u * 5.0f + v * 3.0f) * PI));
            float facet2 = fbm2D(u * 8.0f, v * 8.0f, 3, 777u);
            float pulse = clampf(facet1 * 0.6f + facet2 * 0.55f, 0.0f, 1.0f);
            h[static_cast<size_t>(y * size + x)] = pulse;

            Vec3 col = lerp(Vec3(0.08f, 0.62f, 0.58f), Vec3(0.45f, 1.0f, 0.92f), pulse);
            size_t i = static_cast<size_t>((y * size + x) * 4);
            alb[i + 0] = static_cast<uint8_t>(clampf(col.x * 255.0f, 0, 255));
            alb[i + 1] = static_cast<uint8_t>(clampf(col.y * 255.0f, 0, 255));
            alb[i + 2] = static_cast<uint8_t>(clampf(col.z * 255.0f, 0, 255));
            alb[i + 3] = 255;
        }
    }
    auto nrm = heightToNormal(size, h, 5.0f);
    return {uploadRGBA(size, size, alb), uploadRGBA(size, size, nrm)};
}

TexturePair TextureLibrary::generateOrganicBark(int size) {
    std::vector<uint8_t> alb(static_cast<size_t>(size * size * 4));
    std::vector<float> h(static_cast<size_t>(size * size));

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            float u = float(x) / float(size);
            float v = float(y) / float(size);
            float ridge = fbm2D(u * 22.0f, v * 6.0f, 4, 888u);
            h[static_cast<size_t>(y * size + x)] = ridge;
            Vec3 col = lerp(Vec3(0.30f, 0.25f, 0.20f), Vec3(0.85f, 0.80f, 0.74f), ridge);

            size_t i = static_cast<size_t>((y * size + x) * 4);
            alb[i + 0] = static_cast<uint8_t>(clampf(col.x * 255.0f, 0, 255));
            alb[i + 1] = static_cast<uint8_t>(clampf(col.y * 255.0f, 0, 255));
            alb[i + 2] = static_cast<uint8_t>(clampf(col.z * 255.0f, 0, 255));
            alb[i + 3] = 255;
        }
    }
    auto nrm = heightToNormal(size, h, 4.2f);
    return {uploadRGBA(size, size, alb), uploadRGBA(size, size, nrm)};
}

TexturePair TextureLibrary::generateTerrainDetail(int size) {
    std::vector<uint8_t> alb(static_cast<size_t>(size * size * 4));
    std::vector<float> h(static_cast<size_t>(size * size));

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            float u = float(x) / float(size);
            float v = float(y) / float(size);
            float g1 = fbm2D(u * 12.0f, v * 12.0f, 4, 1234u);
            float g2 = valueNoise2D(u * 36.0f, v * 36.0f, 5678u);
            float detail = 0.72f + 0.22f * g1 + 0.14f * g2;
            h[static_cast<size_t>(y * size + x)] = g1 * 0.7f + g2 * 0.3f;

            uint8_t v8 = static_cast<uint8_t>(clampf(detail * 255.0f, 120.0f, 255.0f));
            size_t i = static_cast<size_t>((y * size + x) * 4);
            alb[i + 0] = v8;
            alb[i + 1] = v8;
            alb[i + 2] = v8;
            alb[i + 3] = 255;
        }
    }
    auto nrm = heightToNormal(size, h, 3.0f);
    return {uploadRGBA(size, size, alb), uploadRGBA(size, size, nrm)};
}

} // namespace mr
