#include "render/Renderer.hpp"
#include "game/WorldTerrain.hpp"
#include <algorithm>
#include <cmath>

namespace mr {

// ============================================================================
// GLSL ES 3.00 Shaders (Cook-Torrance GGX PBR + Shadows + Water + Sky + Bloom)
// ============================================================================

static const char* PBR_VERT_SRC = R"(#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec3 aColor;

uniform mat4 uModel;
uniform mat4 uVP;
uniform mat4 uLightVP;
uniform float uUVScale;

out vec3 vWorldPos;
out vec3 vNormal;
out vec2 vUV;
out vec3 vColor;
out vec4 vLightSpacePos;

void main() {
    vec4 wp = uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    vNormal = normalize(mat3(uModel) * aNormal);
    vUV = aUV * uUVScale;
    vColor = aColor;
    vLightSpacePos = uLightVP * wp;
    gl_Position = uVP * wp;
}
)";

static const char* PBR_FRAG_SRC = R"(#version 300 es
precision highp float;

in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;
in vec3 vColor;
in vec4 vLightSpacePos;

uniform sampler2D uAlbedoMap;
uniform sampler2D uNormalMap;
uniform sampler2D uShadowMap;

uniform vec3 uCamPos;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform vec3 uTint;
uniform vec3 uEmissive;
uniform float uMetallic;
uniform float uRoughness;
uniform float uNormalStrength;
uniform float uRimStrength;

uniform int uPointLightCount;
uniform vec4 uPointLightPosRad[8];   // xyz = pos, w = radius
uniform vec4 uPointLightColInt[8];   // rgb = color, w = intensity

out vec4 FragColor;

const float PI = 3.14159265359;

// Cotangent-frame normal perturbation (tangentless normal mapping)
vec3 perturbNormal(vec3 N, vec3 pos, vec2 uv) {
    if (uNormalStrength <= 0.01) return N;
    vec3 mapN = texture(uNormalMap, uv).xyz * 2.0 - 1.0;
    mapN.xy *= uNormalStrength;

    vec3 dp1 = dFdx(pos);
    vec3 dp2 = dFdy(pos);
    vec2 duv1 = dFdx(uv);
    vec2 duv2 = dFdy(uv);

    vec3 dp2perp = cross(dp2, N);
    vec3 dp1perp = cross(N, dp1);
    vec3 T = dp2perp * duv1.x + dp1perp * duv2.x;
    vec3 B = dp2perp * duv1.y + dp1perp * duv2.y;
    float invmax = inversesqrt(max(dot(T, T), dot(B, B)) + 1e-6);
    mat3 TBN = mat3(T * invmax, B * invmax, N);
    return normalize(TBN * mapN);
}

float distributionGGX(vec3 N, vec3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float denom = (NdotH * NdotH * (a2 - 1.0) + 1.0);
    return a2 / max(PI * denom * denom, 1e-5);
}

float geometrySchlickGGX(float NdotV, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return NdotV / max(NdotV * (1.0 - k) + k, 1e-5);
}

float geometrySmith(vec3 N, vec3 V, vec3 L, float roughness) {
    return geometrySchlickGGX(max(dot(N, V), 0.0), roughness) *
           geometrySchlickGGX(max(dot(N, L), 0.0), roughness);
}

vec3 fresnelSchlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 evalCookTorrance(vec3 N, vec3 V, vec3 L, vec3 radiance, vec3 albedo, float metallic, float roughness, vec3 F0) {
    vec3 H = normalize(V + L);
    float NdotL = max(dot(N, L), 0.0);
    if (NdotL <= 0.0) return vec3(0.0);
    float NdotV = max(dot(N, V), 0.001);

    float D = distributionGGX(N, H, roughness);
    float G = geometrySmith(N, V, L, roughness);
    vec3 F = fresnelSchlick(max(dot(H, V), 0.0), F0);

    vec3 spec = (D * G * F) / max(4.0 * NdotV * NdotL, 0.001);
    vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);
    return (kD * albedo / PI + spec) * radiance * NdotL;
}

float calcShadow(vec4 lightSpacePos, vec3 N, vec3 L) {
    vec3 proj = lightSpacePos.xyz / lightSpacePos.w;
    proj = proj * 0.5 + 0.5;
    if (proj.z > 0.999 || proj.x < 0.01 || proj.x > 0.99 || proj.y < 0.01 || proj.y > 0.99) {
        return 1.0;
    }
    float bias = max(0.0038 * (1.0 - dot(N, L)), 0.0012);
    vec2 texel = vec2(1.0 / 1024.0);
    float lit = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            float d = texture(uShadowMap, proj.xy + vec2(float(x), float(y)) * texel).r;
            lit += (proj.z - bias <= d) ? 1.0 : 0.0;
        }
    }
    return lit / 9.0;
}

void main() {
    vec3 texAlb = texture(uAlbedoMap, vUV).rgb;
    vec3 albedo = pow(clamp(texAlb * vColor * uTint, 0.001, 1.0), vec3(2.2));

    vec3 N = perturbNormal(normalize(vNormal), vWorldPos, vUV);
    vec3 V = normalize(uCamPos - vWorldPos);
    float roughness = clamp(uRoughness, 0.08, 0.98);
    float metallic = clamp(uMetallic, 0.0, 1.0);
    vec3 F0 = mix(vec3(0.04), albedo, metallic);

    // Directional Sun Key Light + 3x3 PCF Dynamic Shadow
    vec3 Lsun = normalize(uSunDir);
    float shadow = calcShadow(vLightSpacePos, N, Lsun);
    vec3 Lo = evalCookTorrance(N, V, Lsun, uSunColor, albedo, metallic, roughness, F0) * (0.18 + 0.82 * shadow);

    // Dynamic Colored Point Lights (Mako Spire, Forge, Campfire, Crystals, Spells!)
    for (int i = 0; i < 8; ++i) {
        if (i >= uPointLightCount) break;
        vec3 lpos = uPointLightPosRad[i].xyz;
        float rad = uPointLightPosRad[i].w;
        vec3 diff = lpos - vWorldPos;
        float dist = length(diff);
        if (dist < rad) {
            vec3 Lp = diff / max(dist, 0.001);
            float att = clamp(1.0 - dist / rad, 0.0, 1.0);
            att = att * att;
            vec3 radiance = uPointLightColInt[i].rgb * uPointLightColInt[i].w * att;
            Lo += evalCookTorrance(N, V, Lp, radiance, albedo, metallic, roughness, F0);
        }
    }

    // FF7 Remake Moody Twilight Hemisphere IBL + Specular Environment Reflection
    float hemi = N.y * 0.5 + 0.5;
    vec3 skyAmb = vec3(0.14, 0.24, 0.38);     // Midgar twilight blue-teal sky
    vec3 groundAmb = vec3(0.07, 0.08, 0.11);  // Cool dark stone bounce
    vec3 ambient = mix(groundAmb, skyAmb, hemi) * albedo * (1.0 - metallic * 0.65);

    // Environment metallic reflection approximation
    vec3 R = reflect(-V, N);
    float rHemi = clamp(R.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 envCol = mix(vec3(0.06, 0.12, 0.16), vec3(0.26, 0.45, 0.62), rHemi);
    vec3 Fenv = fresnelSchlick(max(dot(N, V), 0.0), F0);
    ambient += envCol * Fenv * (1.0 - roughness) * 0.65;

    // FF7 Remake Character / Edge Cyan-Amber Rim Light
    float fres = pow(1.0 - max(dot(N, V), 0.0), 3.2);
    vec3 rim = vec3(0.24, 0.72, 0.88) * fres * uRimStrength;

    vec3 color = ambient + Lo + rim + uEmissive;

    // Atmospheric Distance & Height Fog (FF7 Remake atmospheric depth)
    float camDist = length(uCamPos - vWorldPos);
    float fogFactor = clamp((camDist - 24.0) / 86.0, 0.0, 0.88);
    float heightMist = clamp((1.5 - vWorldPos.y) * 0.12, 0.0, 0.28) * clamp(camDist / 45.0, 0.0, 1.0);
    vec3 fogCol = vec3(0.055, 0.095, 0.155);
    color = mix(color, fogCol, clamp(fogFactor + heightMist, 0.0, 0.90));

    // Softly compress into [0..1] preserving HDR headroom for bloom pass
    FragColor = vec4(color / (color + vec3(0.85)), 1.0);
}
)";

static const char* SHADOW_VERT_SRC = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
uniform mat4 uModel;
uniform mat4 uLightVP;
void main() {
    gl_Position = uLightVP * uModel * vec4(aPos, 1.0);
}
)";

static const char* SHADOW_FRAG_SRC = R"(#version 300 es
precision highp float;
void main() {}
)";

static const char* SKY_VERT_SRC = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
out vec2 vNDC;
void main() {
    vNDC = aPos.xy;
    gl_Position = vec4(aPos.xy, 0.999, 1.0);
}
)";

static const char* SKY_FRAG_SRC = R"(#version 300 es
precision highp float;
in vec2 vNDC;
uniform mat4 uInvVP;
uniform vec3 uCamPos;
uniform vec3 uSunDir;
uniform float uTime;
out vec4 FragColor;

float hash2(vec2 p) {
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}
float noise2(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), f.x),
               mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), f.x), f.y);
}

void main() {
    vec4 farPt = uInvVP * vec4(vNDC, 1.0, 1.0);
    vec3 dir = normalize(farPt.xyz / farPt.w - uCamPos);
    float y = clamp(dir.y, -0.2, 1.0);

    // FF7 Remake Moody Dusk-to-Midgar-Teal Sky Gradient
    vec3 zenith = vec3(0.03, 0.06, 0.14);
    vec3 midSky = vec3(0.08, 0.16, 0.28);
    vec3 horizon = vec3(0.18, 0.25, 0.34);
    vec3 sunsetTint = vec3(0.42, 0.24, 0.18);

    vec3 col = mix(horizon, midSky, smoothstep(-0.02, 0.26, y));
    col = mix(col, zenith, smoothstep(0.22, 0.78, y));

    vec3 sunD = normalize(uSunDir);
    float sunDot = max(dot(dir, sunD), 0.0);
    col += sunsetTint * pow(sunDot, 3.0) * (1.0 - smoothstep(0.0, 0.45, y));
    col += vec3(1.0, 0.82, 0.55) * pow(sunDot, 220.0) * 1.4;
    col += vec3(0.14, 0.56, 0.52) * (1.0 - smoothstep(-0.05, 0.22, y)) * 0.25; // Mako horizon aurora

    // Drifting high twilight clouds
    if (dir.y > 0.02) {
        vec2 cuv = dir.xz / (dir.y + 0.18) * 1.4 + vec2(uTime * 0.012, uTime * 0.005);
        float c = noise2(cuv) * 0.6 + noise2(cuv * 2.3) * 0.4;
        float cloudMask = smoothstep(0.48, 0.78, c) * smoothstep(0.02, 0.18, dir.y);
        vec3 cloudCol = mix(vec3(0.16, 0.24, 0.35), vec3(0.55, 0.40, 0.34), pow(sunDot, 2.0));
        col = mix(col, cloudCol, cloudMask * 0.52);
    }

    // Subtle stars near zenith
    if (dir.y > 0.25) {
        vec2 suv = floor(dir.xz / max(dir.y, 0.2) * 140.0);
        float st = hash2(suv);
        if (st > 0.9965) {
            col += vec3(0.55, 0.85, 1.0) * smoothstep(0.25, 0.6, dir.y) * (0.6 + 0.4 * sin(uTime * 2.5 + st * 90.0));
        }
    }

    FragColor = vec4(col / (col + vec3(0.85)), 1.0);
}
)";

static const char* WATER_VERT_SRC = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec3 aColor;

uniform mat4 uVP;
uniform float uTime;

out vec3 vWorldPos;
out vec2 vUV;

void main() {
    vec3 p = aPos;
    p.y += sin(p.x * 0.75 + uTime * 1.8) * 0.045 + cos(p.z * 0.65 - uTime * 1.4) * 0.04;
    vWorldPos = p;
    vUV = aUV;
    gl_Position = uVP * vec4(p, 1.0);
}
)";

static const char* WATER_FRAG_SRC = R"(#version 300 es
precision highp float;
in vec3 vWorldPos;
in vec2 vUV;

uniform vec3 uCamPos;
uniform vec3 uSunDir;
uniform float uTime;

out vec4 FragColor;

void main() {
    vec3 V = normalize(uCamPos - vWorldPos);
    float w1 = sin(vWorldPos.x * 2.4 + uTime * 2.2) * cos(vWorldPos.z * 2.1 - uTime * 1.7);
    float w2 = sin(vWorldPos.x * 5.2 - vWorldPos.z * 4.3 + uTime * 3.1);
    vec3 N = normalize(vec3(w1 * 0.08 + w2 * 0.04, 1.0, w2 * 0.06 - w1 * 0.05));

    float fresnel = pow(1.0 - max(dot(N, V), 0.0), 3.6);
    vec3 deepCol = vec3(0.03, 0.16, 0.24);
    vec3 makoTint = vec3(0.08, 0.56, 0.58);
    vec3 skyRefl = vec3(0.22, 0.38, 0.55);

    vec3 L = normalize(uSunDir);
    vec3 H = normalize(V + L);
    float spec = pow(max(dot(N, H), 0.0), 96.0);

    vec3 col = mix(deepCol, makoTint, 0.35 + 0.25 * w1);
    col = mix(col, skyRefl, clamp(fresnel * 0.85, 0.0, 0.88));
    col += vec3(1.0, 0.88, 0.65) * spec * 1.25;

    // Distance fog
    float camDist = length(uCamPos - vWorldPos);
    float fog = clamp((camDist - 24.0) / 86.0, 0.0, 0.88);
    col = mix(col, vec3(0.055, 0.095, 0.155), fog);

    FragColor = vec4(col / (col + vec3(0.85)), 0.86);
}
)";

static const char* VFX_VERT_SRC = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec3 aColor;
uniform mat4 uModel;
uniform mat4 uVP;
out vec2 vUV;
out vec3 vColor;
void main() {
    vUV = aUV;
    vColor = aColor;
    gl_Position = uVP * uModel * vec4(aPos, 1.0);
}
)";

static const char* VFX_FRAG_SRC = R"(#version 300 es
precision highp float;
in vec2 vUV;
in vec3 vColor;
uniform vec4 uColorAlpha;
out vec4 FragColor;
void main() {
    vec3 c = vColor * uColorAlpha.rgb;
    FragColor = vec4(c, uColorAlpha.a);
}
)";

static const char* QUAD_VERT_SRC = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 2) in vec2 aUV;
out vec2 vUV;
void main() {
    vUV = aUV;
    gl_Position = vec4(aPos.xy, 0.0, 1.0);
}
)";

static const char* BLOOM_EXTRACT_FRAG_SRC = R"(#version 300 es
precision highp float;
in vec2 vUV;
uniform sampler2D uSceneTex;
out vec4 FragColor;
void main() {
    vec3 c = texture(uSceneTex, vUV).rgb;
    float lum = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float soft = smoothstep(0.56, 0.92, lum);
    FragColor = vec4(c * soft, 1.0);
}
)";

static const char* BLUR_FRAG_SRC = R"(#version 300 es
precision highp float;
in vec2 vUV;
uniform sampler2D uTex;
uniform vec2 uDir;
out vec4 FragColor;
void main() {
    vec3 sum = texture(uTex, vUV).rgb * 0.227027;
    vec2 o1 = uDir * 1.384615;
    vec2 o2 = uDir * 3.230769;
    sum += texture(uTex, vUV + o1).rgb * 0.316216;
    sum += texture(uTex, vUV - o1).rgb * 0.316216;
    sum += texture(uTex, vUV + o2).rgb * 0.070270;
    sum += texture(uTex, vUV - o2).rgb * 0.070270;
    FragColor = vec4(sum, 1.0);
}
)";

static const char* COMPOSITE_FRAG_SRC = R"(#version 300 es
precision highp float;
in vec2 vUV;
uniform sampler2D uSceneTex;
uniform sampler2D uBloomTex;
out vec4 FragColor;

// ACES Filmic Tone Mapping
vec3 acesFilm(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

void main() {
    vec3 scene = texture(uSceneTex, vUV).rgb;
    vec3 bloom = texture(uBloomTex, vUV).rgb;
    // Unpack gentle filmic radiance + add Mako/Spell bloom
    vec3 col = scene * 1.28 + bloom * 0.72;
    col = acesFilm(col);

    // Subtle FF7 Remake cinematic vignette
    vec2 vig = vUV * 2.0 - 1.0;
    float v = 1.0 - dot(vig, vig) * 0.16;
    col *= clamp(v, 0.72, 1.0);

    // Gamma encode sRGB
    col = pow(clamp(col, 0.0, 1.0), vec3(1.0 / 2.2));
    FragColor = vec4(col, 1.0);
}
)";

// ============================================================================
// HD-2D PBR Sprite Shader (3D Point-Lit, Atmospheric Fog, Wind Sway & Tinting)
// ============================================================================
static const char* SPRITE_VERT_SRC = R"(#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;  // x in [-0.5, 0.5], y in [0.0, 1.0]
layout(location = 2) in vec2 aUV;

uniform mat4 uVP;
uniform vec3 uBasePos;
uniform vec3 uCamRight;
uniform vec2 uSize;
uniform float uFlipX;
uniform float uTiltZ;
uniform float uSway;
uniform float uTime;

out vec2 vUV;
out vec3 vWorldPos;

void main() {
    float lx = aPos.x * uSize.x;
    float ly = aPos.y * uSize.y;

    // Smooth tilt (attack lunge / lean) + wind sway on upper foliage
    float c = cos(uTiltZ), s = sin(uTiltZ);
    float rx = lx * c - ly * s;
    float ry = lx * s + ly * c;
    rx += sin(uTime * 1.9 + uBasePos.x * 0.45 + uBasePos.z * 0.35) * uSway * aPos.y * aPos.y;

    vec3 wp = uBasePos + uCamRight * rx + vec3(0.0, ry, 0.0);
    vWorldPos = wp;
    float u = (uFlipX > 0.5) ? (1.0 - aUV.x) : aUV.x;
    vUV = vec2(u, aUV.y);
    gl_Position = uVP * vec4(wp, 1.0);
}
)";

static const char* SPRITE_FRAG_SRC = R"(#version 300 es
precision highp float;

in vec2 vUV;
in vec3 vWorldPos;

uniform sampler2D uSpriteTex;
uniform vec3 uCamPos;
uniform vec3 uTint;
uniform vec3 uEmissive;
uniform vec4 uPointLightPosRad[8];
uniform vec4 uPointLightColInt[8];

out vec4 FragColor;

void main() {
    vec4 tex = texture(uSpriteTex, vUV);
    if (tex.a < 0.06) discard;

    // Decode sRGB sprite artwork to linear so it matches our PBR world + ACES filmic pass!
    vec3 col = pow(clamp(tex.rgb, 0.001, 1.0), vec3(2.2)) * uTint;

    // Preserve the artist-rendered PBR shading inside the sprite while dynamically
    // integrating 3D Midgar twilight ambient + all 8 dynamic world point lights!
    vec3 lightAccum = vec3(0.86, 0.90, 0.96);
    for (int i = 0; i < 8; ++i) {
        vec3 lpos = uPointLightPosRad[i].xyz;
        float rad = uPointLightPosRad[i].w;
        float dist = length(lpos - vWorldPos);
        if (dist < rad) {
            float att = clamp(1.0 - dist / rad, 0.0, 1.0);
            att = att * att;
            lightAccum += uPointLightColInt[i].rgb * (uPointLightColInt[i].w * 0.16 * att);
        }
    }

    // Subtle FF7 Remake top-edge dusk rim highlight
    float topRim = smoothstep(0.55, 0.98, 1.0 - vUV.y) * 0.14;
    col = col * lightAccum + vec3(0.24, 0.72, 0.85) * topRim * col + uEmissive;

    // Match atmospheric distance & height fog seamlessly with the 3D terrain!
    float camDist = length(uCamPos - vWorldPos);
    float fogFactor = clamp((camDist - 26.0) / 88.0, 0.0, 0.84);
    vec3 fogCol = vec3(0.055, 0.095, 0.155);
    col = mix(col, fogCol, fogFactor);

    // Match scene FBO encoding before Bloom + ACES Composite
    FragColor = vec4(col / (col + vec3(0.85)), tex.a);
}
)";

// ============================================================================
// Soft Ground Contact Shadow Shader (Instantly Grounds Every Sprite in 3D!)
// ============================================================================
static const char* BLOB_VERT_SRC = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 2) in vec2 aUV;
uniform mat4 uModel;
uniform mat4 uVP;
out vec2 vUV;
void main() {
    vUV = aUV;
    gl_Position = uVP * uModel * vec4(aPos, 1.0);
}
)";

static const char* BLOB_FRAG_SRC = R"(#version 300 es
precision highp float;
in vec2 vUV;
uniform float uOpacity;
out vec4 FragColor;
void main() {
    vec2 d = (vUV - 0.5) * 2.0;
    float r2 = dot(d, d);
    if (r2 > 0.94) discard;
    float s = smoothstep(0.94, 0.0, r2);
    float a = s * s * uOpacity;
    FragColor = vec4(0.01, 0.02, 0.04, a);
}
)";

// ============================================================================
// Camera Helpers
// ============================================================================

Vec3 Camera::eyePos() const {
    float cp = std::cos(pitch);
    float sp = std::sin(pitch);
    float sy = std::sin(yaw);
    float cy = std::cos(yaw);
    return target + Vec3(sy * cp * distance, sp * distance, cy * cp * distance);
}

Mat4 Camera::viewMatrix() const {
    return Mat4::lookAt(eyePos(), target, {0.0f, 1.0f, 0.0f});
}

Mat4 Camera::projMatrix(float aspect) const {
    return Mat4::perspective(fovDeg * DEG2RAD, std::max(0.2f, aspect), 0.25f, 220.0f);
}

// ============================================================================
// Renderer Lifecycle
// ============================================================================

Renderer::~Renderer() {
    destroy();
}

bool Renderer::init(int width, int height) {
    width_ = std::max(1, width);
    height_ = std::max(1, height);

    if (!initShaders()) return false;
    textures_.init();

    terrainMesh_     = MeshFactory::createTerrain(128);
    waterMesh_       = MeshFactory::createWaterPlane(36);
    boxMesh_         = MeshFactory::createBox(1.0f, 1.0f, 1.0f);
    cylMesh_         = MeshFactory::createCylinder(0.5f, 0.5f, 1.0f, 16);
    coneMesh_        = MeshFactory::createCylinder(0.55f, 0.02f, 1.0f, 16);
    capsuleMesh_     = MeshFactory::createCapsule(0.42f, 0.50f, 1.0f, 14, 4);
    sphereMesh_      = MeshFactory::createSphere(0.5f, 14, 20);
    torusMesh_       = MeshFactory::createTorus(1.0f, 0.11f, 28, 12);
    crystalMesh_     = MeshFactory::createCrystalShard(0.45f, 1.5f);
    ringMesh_        = MeshFactory::createRing(0.78f, 1.0f, 36);
    slashMesh_       = MeshFactory::createSlashCrescent(0.55f, 1.85f, 2.35f, 24);

    torsoMesh_       = MeshFactory::createSculptedTorso();
    headMesh_        = MeshFactory::createSculptedHead();
    pauldronMesh_    = MeshFactory::createSculptedPauldron();
    capeMesh_        = MeshFactory::createFlowingCape();
    for (int i = 0; i < 4; ++i) {
        hairMeshes_[static_cast<size_t>(i)] = MeshFactory::createHairStyle(i);
    }
    busterSwordMesh_ = MeshFactory::createBusterSword();
    katanaMesh_      = MeshFactory::createKatana();
    knightSwordMesh_ = MeshFactory::createKnightSword();
    makoShieldMesh_  = MeshFactory::createMakoShield();
    makoStaffMesh_   = MeshFactory::createMakoStaff();
    treeTrunkMesh_   = MeshFactory::createOrganicTreeTrunk();
    treeCanopyMesh_  = MeshFactory::createOrganicTreeCanopy();
    boulderMesh_     = MeshFactory::createOrganicBoulder(42u);
    lanternMesh_     = MeshFactory::createStreetLantern();
    quadMesh_        = MeshFactory::createFullscreenQuad();

    // Bottom-anchored upright billboard quad (x in [-0.5, 0.5], y in [0, 1], UV top=0 bottom=1)
    {
        std::vector<Vertex> sv = {
            {{-0.5f, 0.0f, 0.0f}, {0, 0, 1}, {0.0f, 1.0f}, {1, 1, 1}},
            {{ 0.5f, 0.0f, 0.0f}, {0, 0, 1}, {1.0f, 1.0f}, {1, 1, 1}},
            {{ 0.5f, 1.0f, 0.0f}, {0, 0, 1}, {1.0f, 0.0f}, {1, 1, 1}},
            {{-0.5f, 1.0f, 0.0f}, {0, 0, 1}, {0.0f, 0.0f}, {1, 1, 1}}
        };
        std::vector<uint32_t> si = {0, 1, 2, 0, 2, 3};
        spriteQuadMesh_.upload(sv, si);
    }
    // Horizontal ground quad for soft contact shadows
    {
        std::vector<Vertex> gv = {
            {{-0.5f, 0.0f, -0.5f}, {0, 1, 0}, {0.0f, 0.0f}, {1, 1, 1}},
            {{ 0.5f, 0.0f, -0.5f}, {0, 1, 0}, {1.0f, 0.0f}, {1, 1, 1}},
            {{ 0.5f, 0.0f,  0.5f}, {0, 1, 0}, {1.0f, 1.0f}, {1, 1, 1}},
            {{-0.5f, 0.0f,  0.5f}, {0, 1, 0}, {0.0f, 1.0f}, {1, 1, 1}}
        };
        std::vector<uint32_t> gi = {0, 2, 1, 0, 3, 2};
        groundQuadMesh_.upload(gv, gi);
    }

    initShadowMap();
    initPostProcess(width_, height_);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    return true;
}

bool Renderer::initShaders() {
    bool ok = true;
    ok &= pbrShader_.compile(PBR_VERT_SRC, PBR_FRAG_SRC, "pbr");
    ok &= shadowShader_.compile(SHADOW_VERT_SRC, SHADOW_FRAG_SRC, "shadow");
    ok &= skyShader_.compile(SKY_VERT_SRC, SKY_FRAG_SRC, "sky");
    ok &= waterShader_.compile(WATER_VERT_SRC, WATER_FRAG_SRC, "water");
    ok &= vfxShader_.compile(VFX_VERT_SRC, VFX_FRAG_SRC, "vfx");
    ok &= spriteShader_.compile(SPRITE_VERT_SRC, SPRITE_FRAG_SRC, "sprite");
    ok &= shadowBlobShader_.compile(BLOB_VERT_SRC, BLOB_FRAG_SRC, "shadow_blob");
    ok &= bloomExtractShader_.compile(QUAD_VERT_SRC, BLOOM_EXTRACT_FRAG_SRC, "bloom_extract");
    ok &= blurShader_.compile(QUAD_VERT_SRC, BLUR_FRAG_SRC, "blur");
    ok &= compositeShader_.compile(QUAD_VERT_SRC, COMPOSITE_FRAG_SRC, "composite");
    return ok;
}

void Renderer::uploadSpriteTexture(int slot, int width, int height, const uint8_t* rgbaPixels) {
    if (slot < 0 || slot >= static_cast<int>(SpriteSlot::Count) || !rgbaPixels || width <= 0 || height <= 0) return;
    GLuint& tex = spriteTex_[static_cast<size_t>(slot)];
    if (!tex) glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgbaPixels);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

bool Renderer::hasSprite(SpriteSlot slot) const {
    return spriteTex_[static_cast<size_t>(slot)] != 0;
}

bool Renderer::initShadowMap() {
    glGenFramebuffers(1, &shadowFbo_);
    glGenTextures(1, &shadowTex_);
    glBindTexture(GL_TEXTURE_2D, shadowTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, SHADOW_RES, SHADOW_RES, 0,
                 GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTex_, 0);
    GLenum none = GL_NONE;
    glDrawBuffers(1, &none);
    glReadBuffer(GL_NONE);
    bool ok = (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!ok) {
        MR_ERR("Shadow FBO incomplete; shadows disabled.");
    }
    return ok;
}

void Renderer::destroyPostProcess() {
    if (sceneDepthRbo_) glDeleteRenderbuffers(1, &sceneDepthRbo_);
    if (sceneColorTex_) glDeleteTextures(1, &sceneColorTex_);
    if (sceneFbo_) glDeleteFramebuffers(1, &sceneFbo_);
    for (int i = 0; i < 2; ++i) {
        if (bloomTex_[i]) glDeleteTextures(1, &bloomTex_[i]);
        if (bloomFbo_[i]) glDeleteFramebuffers(1, &bloomFbo_[i]);
        bloomTex_[i] = 0;
        bloomFbo_[i] = 0;
    }
    sceneDepthRbo_ = sceneColorTex_ = sceneFbo_ = 0;
    postProcessReady_ = false;
}

void Renderer::initPostProcess(int w, int h) {
    destroyPostProcess();
    w = std::max(1, w);
    h = std::max(1, h);

    // Main Scene FBO
    glGenFramebuffers(1, &sceneFbo_);
    glGenTextures(1, &sceneColorTex_);
    glBindTexture(GL_TEXTURE_2D, sceneColorTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenRenderbuffers(1, &sceneDepthRbo_);
    glBindRenderbuffer(GL_RENDERBUFFER, sceneDepthRbo_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);

    glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneColorTex_, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, sceneDepthRbo_);
    bool ok = (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);

    // Half-res Bloom ping-pong FBOs
    bloomW_ = std::max(1, w / 2);
    bloomH_ = std::max(1, h / 2);
    for (int i = 0; i < 2; ++i) {
        glGenFramebuffers(1, &bloomFbo_[i]);
        glGenTextures(1, &bloomTex_[i]);
        glBindTexture(GL_TEXTURE_2D, bloomTex_[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, bloomW_, bloomH_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloomTex_[i], 0);
        ok &= (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    postProcessReady_ = ok;
}

void Renderer::resize(int width, int height) {
    width_ = std::max(1, width);
    height_ = std::max(1, height);
    initPostProcess(width_, height_);
}

void Renderer::destroy() {
    destroyPostProcess();
    for (GLuint& t : spriteTex_) {
        if (t) { glDeleteTextures(1, &t); t = 0; }
    }
    if (shadowTex_) glDeleteTextures(1, &shadowTex_);
    if (shadowFbo_) glDeleteFramebuffers(1, &shadowFbo_);
    shadowTex_ = shadowFbo_ = 0;
    textures_.destroy();
}

void Renderer::orbitCamera(float deltaYaw, float deltaPitch) {
    cam_.yaw += deltaYaw;
    cam_.pitch = clampf(cam_.pitch + deltaPitch, 0.14f, 1.18f);
    savedGamePitch_ = cam_.pitch;
}

void Renderer::zoomCamera(float deltaDist) {
    cam_.distance = clampf(cam_.distance + deltaDist, 4.2f, 18.0f);
    savedGameDist_ = cam_.distance;
}

void Renderer::updateCamera(const GameState& state, float dt) {
    float aspect = float(width_) / float(std::max(1, height_));

    if (state.inCharacterCreator) {
        // Cinematic FF7 Remake Character Creator close-up portrait shot!
        float sideOffset = (aspect > 1.25f) ? 0.85f : 0.0f;
        Vec3 desiredTarget = state.player.pos + Vec3(sideOffset, 1.25f, 0.0f);
        cam_.target = lerp(cam_.target, desiredTarget, std::min(1.0f, dt * 7.0f));
        cam_.distance = lerpf(cam_.distance, 3.60f, std::min(1.0f, dt * 6.5f));
        cam_.pitch = lerpf(cam_.pitch, 0.08f, std::min(1.0f, dt * 6.5f));
        cam_.yaw = angleLerp(cam_.yaw, 0.0f, std::min(1.0f, dt * 5.0f));
        cam_.fovDeg = lerpf(cam_.fovDeg, 45.0f, std::min(1.0f, dt * 6.0f));

        viewMat_ = Mat4::lookAt(cam_.eyePos(), cam_.target, {0, 1, 0});
        projMat_ = cam_.projMatrix(aspect);
        vpMat_ = projMat_ * viewMat_;
        return;
    }

    Vec3 desired = state.player.pos + Vec3(0.0f, 1.45f, 0.0f);
    cam_.target = lerp(cam_.target, desired, std::min(1.0f, dt * 8.5f));
    cam_.distance = lerpf(cam_.distance, savedGameDist_, std::min(1.0f, dt * 5.0f));
    cam_.pitch = lerpf(cam_.pitch, savedGamePitch_, std::min(1.0f, dt * 5.0f));

    // Subtle dramatic zoom during Limit Break Cross-Slash!
    float targetFov = (state.limitCinematicTimer > 0.0f) ? 42.0f : 52.0f;
    cam_.fovDeg = lerpf(cam_.fovDeg, targetFov, std::min(1.0f, dt * 6.0f));
    if (state.limitCinematicTimer > 0.0f) {
        cam_.yaw += dt * 0.85f;
    }

    Vec3 shake{0, 0, 0};
    if (state.cameraShake > 0.01f) {
        float s = state.cameraShake * 0.22f;
        shake = {
            std::sin(state.worldTime * 47.0f) * s,
            std::cos(state.worldTime * 53.0f) * s * 0.7f,
            std::sin(state.worldTime * 39.0f) * s
        };
    }

    viewMat_ = Mat4::lookAt(cam_.eyePos() + shake, cam_.target + shake * 0.5f, {0, 1, 0});
    projMat_ = cam_.projMatrix(aspect);
    vpMat_ = projMat_ * viewMat_;
}

bool Renderer::screenToWorld(float sx, float sy, Vec3& outWorld) const {
    float ndcX = (2.0f * sx) / float(std::max(1, width_)) - 1.0f;
    float ndcY = 1.0f - (2.0f * sy) / float(std::max(1, height_));

    Mat4 invVP = Mat4::inverse(vpMat_);
    Vec3 nearPt = invVP.transformPoint({ndcX, ndcY, -1.0f});
    Vec3 farPt  = invVP.transformPoint({ndcX, ndcY,  1.0f});
    Vec3 rayDir = (farPt - nearPt).normalized();

    // Raymarch against procedural heightmap (fast, exact on hilly terrain!)
    float t = 0.5f;
    float prevDiff = nearPt.y - WorldTerrain::getHeight(nearPt.x, nearPt.z);
    for (int i = 0; i < 90; ++i) {
        Vec3 p = nearPt + rayDir * t;
        float h = std::max(WorldTerrain::getHeight(p.x, p.z), WorldTerrain::WATER_LEVEL);
        float diff = p.y - h;
        if (diff <= 0.0f && prevDiff >= 0.0f) {
            // Binary refine
            float lo = t - 1.1f, hi = t;
            for (int k = 0; k < 6; ++k) {
                float mid = 0.5f * (lo + hi);
                Vec3 mp = nearPt + rayDir * mid;
                float mh = std::max(WorldTerrain::getHeight(mp.x, mp.z), WorldTerrain::WATER_LEVEL);
                if (mp.y - mh > 0.0f) lo = mid; else hi = mid;
            }
            outWorld = nearPt + rayDir * hi;
            return true;
        }
        prevDiff = diff;
        t += 1.1f;
        if (t > 120.0f) break;
    }
    return false;
}

bool Renderer::projectToScreen(const Vec3& worldPos, Vec2& outScreen) const {
    Vec4 clip = vpMat_ * Vec4(worldPos, 1.0f);
    if (clip.w <= 0.01f) return false;
    float nx = clip.x / clip.w;
    float ny = clip.y / clip.w;
    if (nx < -1.1f || nx > 1.1f || ny < -1.1f || ny > 1.1f) return false;
    outScreen.x = (nx * 0.5f + 0.5f) * float(width_);
    outScreen.y = (0.5f - ny * 0.5f) * float(height_);
    return true;
}

// ============================================================================
// Dynamic Point Lights Gathering
// ============================================================================

void Renderer::gatherPointLights(const GameState& state, PointLight outLights[8]) {
    float t = state.worldTime;
    int n = 0;

    // 0. Central Aetherbrook Mako Reactor Fountain (vivid emerald-cyan pulse!)
    float makoPulse = 0.88f + 0.16f * std::sin(t * 2.6f);
    outLights[n++] = {{0.0f, 3.6f, 0.0f}, {0.14f, 1.0f, 0.84f}, 5.5f * makoPulse, 24.0f};

    // 1. Cooking Campfire (warm flickering firelight)
    float fireFlicker = 0.84f + 0.18f * std::sin(t * 11.3f) + 0.10f * std::cos(t * 19.7f);
    outLights[n++] = {{9.5f, 1.4f, -3.5f}, {1.0f, 0.48f, 0.14f}, 4.8f * fireFlicker, 15.0f};

    // 2. Cid's Mako Forge Anvil & Furnace
    outLights[n++] = {{-10.8f, 1.9f, -4.5f}, {1.0f, 0.55f, 0.18f}, 3.6f, 13.0f};

    // 3. Ancient Mako Ruins Northern Core (or Ancient Golem reactor core!)
    Vec3 golemPos = {0.0f, 4.2f, -45.0f};
    for (const auto& e : state.enemies) {
        if (e.isBoss && e.alive) { golemPos = e.pos + Vec3(0, 2.6f, 0); break; }
    }
    outLights[n++] = {golemPos, {0.18f, 0.98f, 0.78f}, 6.2f * makoPulse, 24.0f};

    // 4. Nearest glowing Mako Crystal Vein
    float bestDist = 999.0f;
    Vec3 nearestMako = {17.0f, 2.0f, -15.0f};
    for (const auto& r : state.resources) {
        if (!r.depleted && r.type == ResourceType::MakoCrystalVein) {
            float d = distXZ(state.player.pos, r.pos);
            if (d < bestDist) { bestDist = d; nearestMako = r.pos + Vec3(0, 1.6f, 0); }
        }
    }
    outLights[n++] = {nearestMako, {0.15f, 0.95f, 0.82f}, 3.4f, 14.0f};

    // 5. Player Buster Blade / Mako Aura rim light
    Vec3 playerGlow = (state.player.equippedWeapon == ItemId::MakoBusterBlade)
                          ? Vec3(0.18f, 0.96f, 0.88f)
                          : Vec3(0.28f, 0.65f, 0.92f);
    outLights[n++] = {state.player.pos + Vec3(0, 1.5f, 0), playerGlow, 1.45f, 7.5f};

    // 6-7. Dynamic active Spell / VFX explosion lights!
    for (const auto& v : state.vfxEvents) {
        if (n >= 8) break;
        float k = clampf(v.age / std::max(0.01f, v.duration), 0.0f, 1.0f);
        Vec3 pos = lerp(v.startPos, v.endPos, k);
        float inten = (1.0f - k) * 7.5f;
        outLights[n++] = {pos, v.color, inten, 16.0f};
    }
    while (n < 8) {
        outLights[n++] = {{0, -100, 0}, {0, 0, 0}, 0.0f, 1.0f};
    }
}

// ============================================================================
// Core Render Entrypoint
// ============================================================================

void Renderer::drawMesh(const Mesh& mesh, const Mat4& model, const MaterialParams& mat) {
    if (shadowPass_) {
        shadowShader_.setMat4("uModel", model);
        mesh.draw();
        return;
    }

    pbrShader_.setMat4("uModel", model);
    pbrShader_.setVec3("uTint", mat.tint);
    pbrShader_.setVec3("uEmissive", mat.emissive);
    pbrShader_.setFloat("uMetallic", mat.metallic);
    pbrShader_.setFloat("uRoughness", mat.roughness);
    pbrShader_.setFloat("uUVScale", mat.uvScale);
    pbrShader_.setFloat("uNormalStrength", mat.normalStrength);
    pbrShader_.setFloat("uRimStrength", mat.rimStrength);

    const auto& tp = textures_.get(mat.tex);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tp.albedo);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, tp.normal);

    mesh.draw();
}

void Renderer::render(const GameState& state) {
    Vec3 sunDir = Vec3(0.55f, 0.52f, 0.65f).normalized();
    Vec3 sunColor = Vec3(2.35f, 1.88f, 1.48f); // Dramatic FF7 Remake golden-dusk key sun

    // Light orthographic projection centered around player for crisp nearby shadows!
    Vec3 snapCenter = {
        std::floor(state.player.pos.x * 2.0f) * 0.5f,
        state.player.pos.y,
        std::floor(state.player.pos.z * 2.0f) * 0.5f
    };
    Mat4 lightView = Mat4::lookAt(snapCenter + sunDir * 42.0f, snapCenter, {0, 1, 0});
    Mat4 lightProj = Mat4::ortho(-34.0f, 34.0f, -34.0f, 34.0f, 4.0f, 95.0f);
    lightVP_ = lightProj * lightView;

    // ------------------------------------------------------------------------
    // PASS 1: Real-time Directional Shadow Map
    // ------------------------------------------------------------------------
    if (shadowFbo_) {
        shadowPass_ = true;
        glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
        glViewport(0, 0, SHADOW_RES, SHADOW_RES);
        glClear(GL_DEPTH_BUFFER_BIT);
        glCullFace(GL_FRONT); // Reduces shadow acne on thin meshes

        shadowShader_.use();
        shadowShader_.setMat4("uLightVP", lightVP_);
        renderSceneGeometry(state);

        glCullFace(GL_BACK);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        shadowPass_ = false;
    }

    // ------------------------------------------------------------------------
    // PASS 2: Main PBR Scene Pass (into offscreen FBO if bloom ready)
    // ------------------------------------------------------------------------
    glBindFramebuffer(GL_FRAMEBUFFER, postProcessReady_ ? sceneFbo_ : 0);
    glViewport(0, 0, width_, height_);
    glClearColor(0.04f, 0.07f, 0.12f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // 2a. Atmospheric Sky Dome
    renderSky(state);

    // 2b. PBR Opaque World, Architecture, Resources, Characters, Boss
    pbrShader_.use();
    pbrShader_.setMat4("uVP", vpMat_);
    pbrShader_.setMat4("uLightVP", lightVP_);
    pbrShader_.setVec3("uCamPos", cam_.eyePos());
    pbrShader_.setVec3("uSunDir", sunDir);
    pbrShader_.setVec3("uSunColor", sunColor);
    pbrShader_.setInt("uAlbedoMap", 0);
    pbrShader_.setInt("uNormalMap", 1);
    pbrShader_.setInt("uShadowMap", 2);

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, shadowTex_);

    gatherPointLights(state, frameLights_);
    pbrShader_.setInt("uPointLightCount", 8);
    GLint locPos = pbrShader_.getLoc("uPointLightPosRad");
    GLint locCol = pbrShader_.getLoc("uPointLightColInt");
    float posData[32], colData[32];
    for (int i = 0; i < 8; ++i) {
        posData[i * 4 + 0] = frameLights_[i].pos.x;
        posData[i * 4 + 1] = frameLights_[i].pos.y;
        posData[i * 4 + 2] = frameLights_[i].pos.z;
        posData[i * 4 + 3] = frameLights_[i].radius;
        colData[i * 4 + 0] = frameLights_[i].color.x;
        colData[i * 4 + 1] = frameLights_[i].color.y;
        colData[i * 4 + 2] = frameLights_[i].color.z;
        colData[i * 4 + 3] = frameLights_[i].intensity;
    }
    if (locPos >= 0) glUniform4fv(locPos, 8, posData);
    if (locCol >= 0) glUniform4fv(locCol, 8, colData);

    // Terrain
    MaterialParams terrainMat;
    terrainMat.tex = MaterialTex::TerrainDetail;
    terrainMat.roughness = 0.86f;
    terrainMat.metallic = 0.04f;
    terrainMat.normalStrength = 0.85f;
    terrainMat.rimStrength = 0.05f;
    drawMesh(terrainMesh_, Mat4::identity(), terrainMat);

    renderSceneGeometry(state);

    // 2c. Luminous River Water
    renderWater(state);

    // 2d. Ground Contact Shadows + Depth-Sorted HD-2D FF7 Remake PBR Sprites!
    renderSpritesPass(state);

    // 2e. Additive/Alpha VFX, Spells, Sword Slashes, Target Reticles & Lifestream Motes
    renderVfxAndMotes(state);

    // ------------------------------------------------------------------------
    // PASS 3 & 4: Half-Res Bloom + ACES Filmic Composite
    // ------------------------------------------------------------------------
    if (postProcessReady_) {
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);

        // Extract bright emissive areas
        glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[0]);
        glViewport(0, 0, bloomW_, bloomH_);
        bloomExtractShader_.use();
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, sceneColorTex_);
        bloomExtractShader_.setInt("uSceneTex", 0);
        quadMesh_.draw();

        // Horizontal Gaussian blur
        glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[1]);
        blurShader_.use();
        glBindTexture(GL_TEXTURE_2D, bloomTex_[0]);
        blurShader_.setInt("uTex", 0);
        blurShader_.setVec2("uDir", {1.35f / float(bloomW_), 0.0f});
        quadMesh_.draw();

        // Vertical Gaussian blur
        glBindFramebuffer(GL_FRAMEBUFFER, bloomFbo_[0]);
        glBindTexture(GL_TEXTURE_2D, bloomTex_[1]);
        blurShader_.setVec2("uDir", {0.0f, 1.35f / float(bloomH_)});
        quadMesh_.draw();

        // Final Composite to screen
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, width_, height_);
        compositeShader_.use();
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, sceneColorTex_);
        compositeShader_.setInt("uSceneTex", 0);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, bloomTex_[0]);
        compositeShader_.setInt("uBloomTex", 1);
        quadMesh_.draw();

        glEnable(GL_DEPTH_TEST);
        glEnable(GL_CULL_FACE);
    }

    // Project 3D floating damage & XP drops to 2D screen coordinates for HUD overlay
    projectedFloating_.clear();
    for (const auto& fe : state.floatingEvents) {
        Vec2 sp;
        if (projectToScreen(fe.worldPos, sp)) {
            ProjectedLabel pl;
            pl.screenPos = sp;
            pl.text = fe.text;
            pl.color = fe.color;
            pl.alpha = clampf(1.0f - (fe.age / fe.lifetime), 0.0f, 1.0f);
            pl.isBig = fe.isBig;
            projectedFloating_.push_back(pl);
        }
    }
}

void Renderer::renderSky(const GameState& state) {
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    skyShader_.use();
    skyShader_.setMat4("uInvVP", Mat4::inverse(vpMat_));
    skyShader_.setVec3("uCamPos", cam_.eyePos());
    skyShader_.setVec3("uSunDir", Vec3(0.55f, 0.52f, 0.65f).normalized());
    skyShader_.setFloat("uTime", state.worldTime);
    quadMesh_.draw();
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
}

void Renderer::renderWater(const GameState& state) {
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    waterShader_.use();
    waterShader_.setMat4("uVP", vpMat_);
    waterShader_.setVec3("uCamPos", cam_.eyePos());
    waterShader_.setVec3("uSunDir", Vec3(0.55f, 0.52f, 0.65f).normalized());
    waterShader_.setFloat("uTime", state.worldTime);
    waterMesh_.draw();
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void Renderer::drawContactShadow(const Vec3& worldPos, float radiusX, float radiusZ, float opacity) {
    float gy = WorldTerrain::getHeight(worldPos.x, worldPos.z);
    Vec3 n = WorldTerrain::getNormal(worldPos.x, worldPos.z).normalized();
    Vec3 right = cross({0.0f, 0.0f, 1.0f}, n).normalized();
    Vec3 fwd = cross(n, right).normalized();
    Vec3 center = {worldPos.x, gy + 0.075f, worldPos.z};

    Mat4 m = Mat4::identity();
    m.m[0] = right.x * (radiusX * 2.0f); m.m[1] = right.y * (radiusX * 2.0f); m.m[2]  = right.z * (radiusX * 2.0f);
    m.m[4] = n.x;                        m.m[5] = n.y;                        m.m[6]  = n.z;
    m.m[8] = fwd.x * (radiusZ * 2.0f);   m.m[9] = fwd.y * (radiusZ * 2.0f);   m.m[10] = fwd.z * (radiusZ * 2.0f);
    m.m[12] = center.x;                  m.m[13] = center.y;                  m.m[14] = center.z;

    shadowBlobShader_.setMat4("uModel", m);
    shadowBlobShader_.setFloat("uOpacity", opacity);
    groundQuadMesh_.draw();
}

void Renderer::drawPbrSprite(SpriteSlot slot, const Vec3& worldBasePos, float width, float height,
                             bool flipX, float tiltZ, const Vec3& tint, const Vec3& emissive,
                             float swayAmt, float time) {
    GLuint tex = spriteTex_[static_cast<size_t>(slot)];
    if (!tex) return;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    spriteShader_.setVec3("uBasePos", worldBasePos);
    spriteShader_.setVec2("uSize", {width, height});
    spriteShader_.setFloat("uFlipX", flipX ? 1.0f : 0.0f);
    spriteShader_.setFloat("uTiltZ", tiltZ);
    spriteShader_.setVec3("uTint", tint);
    spriteShader_.setVec3("uEmissive", emissive);
    spriteShader_.setFloat("uSway", swayAmt);
    spriteShader_.setFloat("uTime", time);
    spriteQuadMesh_.draw();
}

void Renderer::renderSpritesPass(const GameState& state) {
    bool anySprite = false;
    for (GLuint t : spriteTex_) if (t != 0) { anySprite = true; break; }
    if (!anySprite) return;

    struct SpriteDraw {
        SpriteSlot slot;
        Vec3 pos;
        float w, h;
        bool flipX;
        float tiltZ;
        Vec3 tint;
        Vec3 emissive;
        float sway;
        float shadowR;
        float shadowOp;
        float distSq;
    };

    Vec3 eye = cam_.eyePos();
    Vec3 camFwd = (cam_.target - eye);
    camFwd.y = 0.0f;
    camFwd = camFwd.normalized();
    Vec3 camRight = cross(camFwd, {0, 1, 0}).normalized();
    float t = state.worldTime;

    std::vector<SpriteDraw> list;
    list.reserve(64);

    auto push = [&](SpriteSlot slot, const Vec3& pos, float w, float h, bool flipX, float tiltZ,
                    const Vec3& tint, const Vec3& emissive, float sway, float shadowR, float shadowOp) {
        if (!hasSprite(slot)) return;
        Vec3 d = pos - eye;
        list.push_back({slot, pos, w, h, flipX, tiltZ, tint, emissive, sway, shadowR, shadowOp, d.lengthSq()});
    };

    // 1. Central Grand Mako Reactor Fountain Spire!
    if (hasSprite(SpriteSlot::MakoSpire)) {
        float by = WorldTerrain::getHeight(0.0f, 0.0f);
        push(SpriteSlot::MakoSpire, {0.0f, by - 0.12f, 0.0f}, 7.8f, 7.8f, false, 0.0f,
             {1.0f, 1.0f, 1.0f}, {0.03f, 0.14f, 0.12f}, 0.0f, 3.4f, 0.45f);
    }

    // 2. Trees & Crystal Ore Veins
    for (const auto& r : state.resources) {
        if (r.depleted) continue;
        float shake = r.shakeTimer > 0.0f ? std::sin(t * 52.0f) * 0.07f : 0.0f;
        if (r.type == ResourceType::OakTree && hasSprite(SpriteSlot::TreeOak)) {
            float sz = 6.2f * r.scale;
            push(SpriteSlot::TreeOak, r.pos + Vec3(0, -0.10f, 0), sz, sz, (r.id % 2 == 0), shake,
                 {0.96f, 1.0f, 0.94f}, {0, 0, 0}, 0.14f, 2.3f * r.scale, 0.44f);
        } else if (r.type == ResourceType::AetherWillow && hasSprite(SpriteSlot::TreeWillow)) {
            float sz = 6.5f * r.scale;
            push(SpriteSlot::TreeWillow, r.pos + Vec3(0, -0.10f, 0), sz, sz, (r.id % 2 == 1), shake,
                 {1.0f, 1.0f, 1.0f}, {0.04f, 0.18f, 0.16f}, 0.18f, 2.4f * r.scale, 0.42f);
        } else if ((r.type == ResourceType::IronVein || r.type == ResourceType::MithrilVein ||
                    r.type == ResourceType::MakoCrystalVein) && hasSprite(SpriteSlot::MakoCrystal)) {
            Vec3 tint = {1.0f, 1.0f, 1.0f};
            Vec3 emis = {0.05f, 0.22f, 0.20f};
            if (r.type == ResourceType::IronVein) { tint = {1.05f, 0.82f, 0.65f}; emis = {0.02f, 0.01f, 0.0f}; }
            else if (r.type == ResourceType::MithrilVein) { tint = {0.74f, 0.88f, 1.18f}; emis = {0.03f, 0.09f, 0.20f}; }
            float sz = 2.35f * r.scale;
            push(SpriteSlot::MakoCrystal, r.pos + Vec3(0, -0.06f, 0), sz, sz, (r.id % 2 == 0), shake,
                 tint, emis, 0.0f, 1.15f * r.scale, 0.48f);
        }
    }

    // 3. Citadel NPCs
    for (const auto& npc : state.npcs) {
        if (!hasSprite(SpriteSlot::NpcWarden)) continue;
        Vec3 tint = (npc.id == 2) ? Vec3(1.06f, 0.92f, 0.96f)
                  : (npc.id == 3 ? Vec3(0.86f, 1.04f, 1.06f) : Vec3(1.0f, 1.0f, 1.0f));
        float bob = std::sin(t * 2.2f + float(npc.id)) * 0.03f;
        push(SpriteSlot::NpcWarden, npc.pos + Vec3(0, bob, 0), 2.25f, 2.25f, (npc.id == 2), 0.0f,
             tint, {0, 0, 0}, 0.0f, 0.68f, 0.48f);
    }

    // 4. Monsters & Ancient Mako Golem Boss!
    for (const auto& e : state.enemies) {
        if (!e.alive) continue;
        SpriteSlot slot = SpriteSlot::EnemyScrapper;
        float sz = 2.35f;
        float shR = 0.85f;
        if (e.kind == EnemyKind::GuardHound) { slot = SpriteSlot::EnemyHound; sz = 2.15f; shR = 0.95f; }
        else if (e.kind == EnemyKind::MakoSentinel) { slot = SpriteSlot::EnemySentinel; sz = 2.95f; shR = 1.05f; }
        else if (e.kind == EnemyKind::AncientMakoGolem) { slot = SpriteSlot::EnemyGolem; sz = 5.4f; shR = 2.15f; }
        if (!hasSprite(slot)) continue;

        Vec3 facing{std::sin(e.yaw), 0.0f, std::cos(e.yaw)};
        bool flip = dot(facing, camRight) < -0.15f;
        float bob = std::fabs(std::sin(e.animPhase)) * 0.08f;
        float tilt = e.staggered ? 0.18f : (e.hitFlash > 0.0f ? -0.12f : 0.0f);
        Vec3 tint = {1.0f, 1.0f, 1.0f};
        Vec3 emis = {0.0f, 0.0f, 0.0f};
        if (e.hitFlash > 0.0f) emis += Vec3(0.95f, 0.30f, 0.25f);
        if (e.staggered) emis += Vec3(0.42f, 0.24f, 0.04f);
        if (e.chillTimer > 0.0f) tint = {0.72f, 0.92f, 1.18f};
        if (e.isBoss) emis += Vec3(0.04f, 0.14f, 0.12f);

        push(slot, e.pos + Vec3(0, bob, 0), sz, sz, flip, tilt, tint, emis, 0.0f, shR, 0.54f);
    }

    // 5. Customizable Hero Sprite!
    {
        const auto& p = state.player;
        WeaponClass wc = state.getEquippedWeaponClass();
        SpriteSlot slot = SpriteSlot::HeroBuster;
        if (wc == WeaponClass::Katana) slot = SpriteSlot::HeroKatana;
        else if (wc == WeaponClass::SwordShield) slot = SpriteSlot::HeroShield;
        else if (wc == WeaponClass::MakoStaff) slot = SpriteSlot::HeroStaff;

        if (hasSprite(slot)) {
            float buildW = (p.profile.build == 1) ? 0.92f : (p.profile.build == 2 ? 1.08f : 1.0f);
            float buildH = (p.profile.build == 1) ? 0.96f : (p.profile.build == 2 ? 1.06f : 1.0f);
            float baseSz = state.inCharacterCreator ? 2.45f : 2.55f;

            bool moving = (p.action == PlayerAction::Moving);
            float bob = moving ? std::fabs(std::sin(p.animPhase)) * 0.11f : std::sin(t * 2.4f) * 0.02f;
            Vec3 facing{std::sin(p.yaw), 0.0f, std::cos(p.yaw)};
            bool flip = state.inCharacterCreator ? false : (dot(facing, camRight) < -0.15f);

            float tilt = 0.0f;
            if (p.swingTimer > 0.0f) {
                float k = 1.0f - clampf(p.swingTimer / 0.45f, 0.0f, 1.0f);
                tilt = std::sin(k * PI) * (flip ? 0.22f : -0.22f);
            } else if (moving) {
                tilt = std::sin(p.animPhase) * 0.045f;
            }

            // Outfit theme armor tint + Lifestream aura rim so Character Creator choices visibly personalize the HD Hero!
            Vec3 accent = GameState::getOutfitAccent(p.profile.outfitIdx);
            Vec3 auraCol = GameState::getHairColor(p.profile.hairColorIdx);
            Vec3 outfitTint = (p.profile.outfitIdx == 0)
                ? Vec3(1.0f, 1.0f, 1.0f)
                : lerp(Vec3(1.0f, 1.0f, 1.0f), accent * 0.55f + Vec3(0.58f), 0.36f);
            Vec3 emis = p.hitFlash > 0.0f ? Vec3(0.9f, 0.22f, 0.20f) : auraCol * 0.07f;
            if (p.equippedArmor == ItemId::MakoAegisArmor) emis += Vec3(0.04f, 0.14f, 0.16f);

            push(slot, p.pos + Vec3(0, bob, 0), baseSz * buildW, baseSz * buildH, flip, tilt,
                 outfitTint, emis, 0.0f, 0.80f * buildW, 0.56f);
        }
    }

    // Pass A: Soft Ground Contact Shadows (grounds every single sprite into the 3D terrain!)
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    shadowBlobShader_.use();
    shadowBlobShader_.setMat4("uVP", vpMat_);
    for (const auto& s : list) {
        drawContactShadow(s.pos, s.shadowR, s.shadowR * 0.78f, s.shadowOp);
    }

    // Pass B: Sort all sprites back-to-front by camera distance and draw with 3D PBR lighting + fog!
    std::sort(list.begin(), list.end(), [](const SpriteDraw& a, const SpriteDraw& b) {
        return a.distSq > b.distSq;
    });

    spriteShader_.use();
    spriteShader_.setMat4("uVP", vpMat_);
    spriteShader_.setVec3("uCamPos", eye);
    spriteShader_.setVec3("uCamRight", camRight);
    spriteShader_.setInt("uSpriteTex", 0);

    GLint locPos = spriteShader_.getLoc("uPointLightPosRad");
    GLint locCol = spriteShader_.getLoc("uPointLightColInt");
    float posData[32], colData[32];
    for (int i = 0; i < 8; ++i) {
        posData[i * 4 + 0] = frameLights_[i].pos.x;
        posData[i * 4 + 1] = frameLights_[i].pos.y;
        posData[i * 4 + 2] = frameLights_[i].pos.z;
        posData[i * 4 + 3] = frameLights_[i].radius;
        colData[i * 4 + 0] = frameLights_[i].color.x;
        colData[i * 4 + 1] = frameLights_[i].color.y;
        colData[i * 4 + 2] = frameLights_[i].color.z;
        colData[i * 4 + 3] = frameLights_[i].intensity;
    }
    if (locPos >= 0) glUniform4fv(locPos, 8, posData);
    if (locCol >= 0) glUniform4fv(locCol, 8, colData);

    for (const auto& s : list) {
        drawPbrSprite(s.slot, s.pos, s.w, s.h, s.flipX, s.tiltZ, s.tint, s.emissive, s.sway, t);
    }

    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void Renderer::renderSceneGeometry(const GameState& state) {
    renderCitadelStructures(state);
    renderAncientRuins(state);
    renderResourceNodes(state);

    WeaponClass wc = state.getEquippedWeaponClass();
    SpriteSlot heroSlot = (wc == WeaponClass::Katana) ? SpriteSlot::HeroKatana
                        : (wc == WeaponClass::SwordShield ? SpriteSlot::HeroShield
                        : (wc == WeaponClass::MakoStaff ? SpriteSlot::HeroStaff : SpriteSlot::HeroBuster));
    if (!hasSprite(heroSlot)) {
        renderPlayer(state);
    }

    for (const auto& npc : state.npcs) renderNpc(npc, state.worldTime);

    for (const auto& e : state.enemies) {
        if (!e.alive) continue;
        SpriteSlot slot = (e.kind == EnemyKind::GuardHound) ? SpriteSlot::EnemyHound
                        : (e.kind == EnemyKind::MakoSentinel ? SpriteSlot::EnemySentinel
                        : (e.kind == EnemyKind::AncientMakoGolem ? SpriteSlot::EnemyGolem : SpriteSlot::EnemyScrapper));
        if (!hasSprite(slot)) renderEnemy(e, state.worldTime);
    }
}

// ============================================================================
// World Architecture: Aetherbrook Citadel (Midgar-Meets-Medieval Fusion)
// ============================================================================

void Renderer::renderCitadelStructures(const GameState& state) {
    float t = state.worldTime;

    MaterialParams stone{MaterialTex::CobbleStone, {0.82f, 0.85f, 0.90f}, {0,0,0}, 0.12f, 0.78f, 2.0f, 0.9f, 0.12f};
    MaterialParams steel{MaterialTex::ReactorSteel, {0.72f, 0.78f, 0.85f}, {0,0,0}, 0.82f, 0.34f, 1.5f, 1.0f, 0.25f};
    MaterialParams timber{MaterialTex::TimberPlaster, {0.95f, 0.92f, 0.88f}, {0,0,0}, 0.05f, 0.78f, 2.0f, 0.85f, 0.08f};
    MaterialParams roof{MaterialTex::CobbleStone, {0.20f, 0.25f, 0.34f}, {0,0,0}, 0.25f, 0.55f, 2.5f, 0.7f, 0.18f};
    MaterialParams makoGlow{MaterialTex::MakoCrystal, {0.25f, 1.0f, 0.88f}, {0.28f, 1.35f, 1.15f}, 0.2f, 0.2f, 1.0f, 0.6f, 0.5f};

    // 1. CENTRAL MAKO REACTOR FOUNTAIN SPIRE at (0, 0) (fallback 3D geometry only if HD sprite not loaded)
    if (!hasSprite(SpriteSlot::MakoSpire)) {
        float baseY = WorldTerrain::getHeight(0.0f, 0.0f);
        drawMesh(cylMesh_, Mat4::translate({0, baseY + 0.35f, 0}) * Mat4::scale({5.2f, 0.7f, 5.2f}), stone);
        drawMesh(cylMesh_, Mat4::translate({0, baseY + 0.72f, 0}) * Mat4::scale({4.3f, 0.18f, 4.3f}), makoGlow);
        drawMesh(cylMesh_, Mat4::translate({0, baseY + 2.6f, 0}) * Mat4::scale({1.7f, 3.8f, 1.7f}), steel);

        Mat4 coreM = Mat4::translate({0, baseY + 5.15f + std::sin(t * 2.1f) * 0.22f, 0})
                   * Mat4::rotateY(t * 0.9f)
                   * Mat4::scale({1.35f, 1.65f, 1.35f});
        drawMesh(crystalMesh_, coreM, makoGlow);
        drawMesh(torusMesh_, Mat4::translate({0, baseY + 5.3f, 0}) * Mat4::rotateY(t * 0.75f) * Mat4::rotateX(0.35f) * Mat4::scale(1.65f), steel);
        drawMesh(torusMesh_, Mat4::translate({0, baseY + 5.3f, 0}) * Mat4::rotateY(-t * 1.15f) * Mat4::rotateZ(0.45f) * Mat4::scale(1.22f), makoGlow);

        for (int i = 0; i < 4; ++i) {
            float a = float(i) * PI * 0.5f + PI * 0.25f;
            Vec3 pos = {std::cos(a) * 2.0f, baseY + 2.4f, std::sin(a) * 2.0f};
            Mat4 m = Mat4::translate(pos) * Mat4::rotateY(-a) * Mat4::rotateZ(0.22f) * Mat4::scale({0.42f, 4.4f, 0.52f});
            drawMesh(capsuleMesh_, m, steel);
        }
    }

    // 2. CID'S MAKO FORGE (West Town Quarter: -14, -9.5)
    float fy = WorldTerrain::getHeight(-14.0f, -9.5f);
    drawMesh(boxMesh_, Mat4::translate({-14.0f, fy + 1.2f, -9.5f}) * Mat4::scale({6.2f, 2.4f, 5.2f}), stone);
    drawMesh(boxMesh_, Mat4::translate({-14.0f, fy + 3.4f, -9.5f}) * Mat4::scale({6.5f, 2.1f, 5.5f}), timber);
    drawMesh(coneMesh_, Mat4::translate({-14.0f, fy + 5.7f, -9.5f}) * Mat4::rotateY(PI * 0.25f) * Mat4::scale({7.6f, 2.8f, 6.8f}), roof);
    drawMesh(cylMesh_, Mat4::translate({-11.2f, fy + 3.8f, -7.8f}) * Mat4::scale({0.85f, 5.6f, 0.85f}), steel);
    drawMesh(torusMesh_, Mat4::translate({-11.2f, fy + 5.8f, -7.8f}) * Mat4::scale({0.52f, 0.52f, 0.52f}), steel);
    drawMesh(boxMesh_, Mat4::translate({-13.2f, fy + 1.05f, -6.88f}) * Mat4::scale({1.85f, 1.55f, 0.28f}), steel);
    MaterialParams furnaceGlow{MaterialTex::MakoCrystal, {1.0f, 0.44f, 0.12f}, {1.5f, 0.52f, 0.12f}, 0.0f, 0.4f, 1.0f, 0.4f, 0.0f};
    drawMesh(boxMesh_, Mat4::translate({-13.2f, fy + 0.95f, -6.80f}) * Mat4::scale({1.35f, 1.15f, 0.22f}), furnaceGlow);

    // 3. AETHERBROOK WATCHTOWER (East Town Quarter: 14, -9.5)
    float wy = WorldTerrain::getHeight(14.0f, -9.5f);
    drawMesh(cylMesh_, Mat4::translate({14.0f, wy + 3.6f, -9.5f}) * Mat4::scale({4.4f, 7.2f, 4.4f}), stone);
    drawMesh(cylMesh_, Mat4::translate({14.0f, wy + 7.4f, -9.5f}) * Mat4::scale({5.2f, 0.9f, 5.2f}), steel);
    drawMesh(coneMesh_, Mat4::translate({14.0f, wy + 9.4f, -9.5f}) * Mat4::scale({5.4f, 3.2f, 5.4f}), roof);
    drawMesh(sphereMesh_, Mat4::translate({14.0f, wy + 8.1f, -7.2f}) * Mat4::scale(0.85f), makoGlow);

    // 4. ORNATE MIDGAR-VICTORIAN MAKO STREET LANTERNS
    const Vec2 lanterns[] = {
        {-5.2f, 6.5f}, {5.2f, 6.5f}, {-5.2f, -6.5f}, {5.2f, -6.5f},
        {-11.5f, 2.5f}, {11.5f, 2.5f}, {-3.8f, -18.0f}, {3.8f, -18.0f}
    };
    for (auto l : lanterns) {
        float ly = WorldTerrain::getHeight(l.x, l.y);
        float faceIn = std::atan2(-l.x, -l.y) - PI * 0.5f;
        Mat4 lm = Mat4::translate({l.x, ly, l.y}) * Mat4::rotateY(faceIn);
        drawMesh(lanternMesh_, lm, steel);
        drawMesh(sphereMesh_, lm * Mat4::translate({0.52f, 3.25f, 0.0f}) * Mat4::scale(0.36f), makoGlow);
    }

    // 5. LUMINOUS RIVER WOODEN FISHING PIER
    MaterialParams woodPlank{MaterialTex::OrganicBark, {0.48f, 0.34f, 0.22f}, {0,0,0}, 0.05f, 0.85f, 2.0f, 0.9f, 0.08f};
    float pierY = WorldTerrain::WATER_LEVEL + 0.38f;
    drawMesh(boxMesh_, Mat4::translate({20.5f, pierY, 19.5f}) * Mat4::scale({12.0f, 0.25f, 4.2f}), woodPlank);
    for (float px = 15.5f; px <= 26.0f; px += 3.4f) {
        drawMesh(cylMesh_, Mat4::translate({px, pierY - 0.7f, 17.6f}) * Mat4::scale({0.32f, 2.1f, 0.32f}), woodPlank);
        drawMesh(cylMesh_, Mat4::translate({px, pierY - 0.7f, 21.4f}) * Mat4::scale({0.32f, 2.1f, 0.32f}), woodPlank);
    }
    Mat4 pierLamp = Mat4::translate({26.0f, pierY, 17.6f});
    drawMesh(lanternMesh_, pierLamp * Mat4::scale(0.85f), steel);
    drawMesh(sphereMesh_, pierLamp * Mat4::translate({0.44f, 2.75f, 0.0f}) * Mat4::scale(0.32f), makoGlow);
}

void Renderer::renderAncientRuins(const GameState& state) {
    float ry = WorldTerrain::getHeight(0.0f, -44.0f);
    MaterialParams ruinStone{MaterialTex::CobbleStone, {0.42f, 0.50f, 0.56f}, {0,0,0}, 0.18f, 0.76f, 2.0f, 1.0f, 0.18f};
    MaterialParams runeGlow{MaterialTex::MakoCrystal, {0.18f, 0.98f, 0.82f}, {0.22f, 1.15f, 0.96f}, 0.2f, 0.2f, 1.0f, 0.5f, 0.4f};

    for (int i = 0; i < 8; ++i) {
        float a = float(i) / 8.0f * TWO_PI;
        float px = std::cos(a) * 13.5f;
        float pz = -44.0f + std::sin(a) * 13.5f;
        float h = (i % 2 == 0) ? 7.2f : 4.8f;
        float py = WorldTerrain::getHeight(px, pz);
        drawMesh(cylMesh_, Mat4::translate({px, py + h * 0.5f, pz}) * Mat4::scale({1.45f, h, 1.45f}), ruinStone);
        if (i % 2 == 0) {
            drawMesh(torusMesh_, Mat4::translate({px, py + h * 0.68f, pz}) * Mat4::scale({0.85f, 0.85f, 0.85f}), runeGlow);
        }
    }
    drawMesh(ringMesh_, Mat4::translate({0.0f, ry + 0.08f, -44.0f}) * Mat4::rotateY(state.worldTime * 0.2f) * Mat4::scale({8.5f, 1.0f, 8.5f}), runeGlow);
}

// ============================================================================
// RuneScape Skilling Nodes (Organic Billowing Trees, Craggy Ore Boulders, etc.)
// ============================================================================

void Renderer::renderResourceNodes(const GameState& state) {
    float t = state.worldTime;

    MaterialParams bark{MaterialTex::OrganicBark, {0.46f, 0.32f, 0.22f}, {0,0,0}, 0.04f, 0.88f, 1.5f, 0.95f, 0.08f};
    MaterialParams oakLeaf{MaterialTex::TerrainDetail, {0.18f, 0.45f, 0.22f}, {0,0,0}, 0.02f, 0.78f, 2.5f, 0.75f, 0.16f};
    MaterialParams willowLeaf{MaterialTex::MakoCrystal, {0.18f, 0.74f, 0.64f}, {0.06f, 0.34f, 0.30f}, 0.1f, 0.48f, 1.8f, 0.6f, 0.32f};
    MaterialParams rock{MaterialTex::CobbleStone, {0.46f, 0.49f, 0.54f}, {0,0,0}, 0.22f, 0.76f, 1.6f, 1.0f, 0.14f};
    MaterialParams ironOre{MaterialTex::ReactorSteel, {0.68f, 0.54f, 0.44f}, {0,0,0}, 0.82f, 0.32f, 1.0f, 0.85f, 0.22f};
    MaterialParams mithrilOre{MaterialTex::ReactorSteel, {0.38f, 0.62f, 0.96f}, {0.05f, 0.14f, 0.32f}, 0.90f, 0.24f, 1.0f, 0.85f, 0.32f};
    MaterialParams makoOre{MaterialTex::MakoCrystal, {0.22f, 1.0f, 0.86f}, {0.26f, 1.28f, 1.08f}, 0.25f, 0.18f, 1.0f, 0.75f, 0.48f};
    MaterialParams steel{MaterialTex::ReactorSteel, {0.48f, 0.52f, 0.58f}, {0,0,0}, 0.85f, 0.32f, 1.0f, 0.9f, 0.25f};

    for (const auto& r : state.resources) {
        float shake = r.shakeTimer > 0.0f ? std::sin(t * 55.0f) * 0.09f : 0.0f;
        Mat4 base = Mat4::translate(r.pos) * Mat4::rotateY(r.yaw) * Mat4::rotateZ(shake) * Mat4::scale(r.scale);

        if (r.type == ResourceType::OakTree || r.type == ResourceType::AetherWillow) {
            if (r.depleted) {
                drawMesh(cylMesh_, base * Mat4::translate({0, 0.35f, 0}) * Mat4::scale({0.75f, 0.7f, 0.75f}), bark);
            } else {
                SpriteSlot treeSlot = (r.type == ResourceType::AetherWillow) ? SpriteSlot::TreeWillow : SpriteSlot::TreeOak;
                if (!hasSprite(treeSlot)) {
                    const auto& canopyMat = (r.type == ResourceType::AetherWillow) ? willowLeaf : oakLeaf;
                    float wind = std::sin(t * 1.4f + r.pos.x * 0.3f) * 0.025f;
                    drawMesh(treeTrunkMesh_, base, bark);
                    drawMesh(treeCanopyMesh_, base * Mat4::rotateZ(wind), canopyMat);
                }
            }
        } else if (r.type == ResourceType::IronVein || r.type == ResourceType::MithrilVein || r.type == ResourceType::MakoCrystalVein) {
            if (r.depleted || !hasSprite(SpriteSlot::MakoCrystal)) {
                drawMesh(boulderMesh_, base * Mat4::scale(1.1f), rock);
                if (!r.depleted) {
                    const auto& veinMat = (r.type == ResourceType::MakoCrystalVein) ? makoOre
                                        : (r.type == ResourceType::MithrilVein ? mithrilOre : ironOre);
                    drawMesh(crystalMesh_, base * Mat4::translate({0.2f, 0.7f, 0.1f}) * Mat4::rotateZ(-0.25f) * Mat4::scale(1.1f), veinMat);
                    drawMesh(crystalMesh_, base * Mat4::translate({-0.45f, 0.6f, -0.25f}) * Mat4::rotateZ(0.38f) * Mat4::rotateX(0.2f) * Mat4::scale(0.85f), veinMat);
                    drawMesh(crystalMesh_, base * Mat4::translate({0.05f, 0.55f, -0.5f}) * Mat4::rotateX(-0.35f) * Mat4::scale(0.75f), veinMat);
                }
            }
        } else if (r.type == ResourceType::FishingTrout || r.type == ResourceType::FishingMakoSalmon) {
            float pulse = 0.85f + 0.25f * std::sin(t * 3.0f + float(r.id));
            MaterialParams fishMat = (r.type == ResourceType::FishingMakoSalmon) ? makoOre
                : MaterialParams{MaterialTex::White, {0.45f, 0.88f, 1.0f}, {0.18f, 0.55f, 0.85f}, 0.1f, 0.2f, 1.0f, 0.0f, 0.0f};
            drawMesh(ringMesh_, Mat4::translate(r.pos + Vec3(0, 0.06f, 0)) * Mat4::scale({1.35f * pulse, 1.0f, 1.35f * pulse}), fishMat);
        } else if (r.type == ResourceType::CraftingAnvil) {
            drawMesh(cylMesh_, base * Mat4::translate({0, 0.35f, 0}) * Mat4::scale({0.85f, 0.7f, 0.62f}), steel);
            drawMesh(boxMesh_, base * Mat4::translate({0, 0.82f, 0}) * Mat4::scale({1.45f, 0.32f, 0.54f}), steel);
            drawMesh(crystalMesh_, base * Mat4::translate({0.55f, 0.95f, 0}) * Mat4::scale(0.32f), makoOre);
        } else if (r.type == ResourceType::CookingCampfire) {
            for (int i = 0; i < 6; ++i) {
                float a = float(i) / 6.0f * TWO_PI;
                drawMesh(boulderMesh_, base * Mat4::translate({std::cos(a) * 0.75f, 0.08f, std::sin(a) * 0.75f}) * Mat4::scale(0.24f), rock);
            }
            drawMesh(capsuleMesh_, base * Mat4::translate({0, 0.22f, 0}) * Mat4::rotateZ(1.3f) * Mat4::scale({0.24f, 1.0f, 0.24f}), bark);
            drawMesh(capsuleMesh_, base * Mat4::translate({0, 0.22f, 0}) * Mat4::rotateX(1.3f) * Mat4::scale({0.24f, 1.0f, 0.24f}), bark);
            float fScale = 0.85f + 0.22f * std::sin(t * 14.0f);
            MaterialParams flame{MaterialTex::White, {1.0f, 0.65f, 0.15f}, {1.8f, 0.85f, 0.18f}, 0.0f, 0.3f, 1.0f, 0.0f, 0.0f};
            drawMesh(crystalMesh_, base * Mat4::translate({0, 0.22f, 0}) * Mat4::rotateY(t * 3.0f) * Mat4::scale({0.55f, 0.95f * fScale, 0.55f}), flame);
        }
    }
}

// ============================================================================
// Sculpted FF7 Remake Customizable Hero (Anatomical Capsules, Cape, 4 Hairs, 4 Weapons)
// ============================================================================

void Renderer::renderPlayer(const GameState& state) {
    const auto& p = state.player;
    const auto& prof = p.profile;

    float runAmp = (p.action == PlayerAction::Moving) ? 0.62f : 0.0f;
    float legSwing = std::sin(p.animPhase) * runAmp;
    float bob = std::fabs(std::cos(p.animPhase)) * (runAmp * 0.07f) + std::sin(state.worldTime * 2.5f) * 0.015f;

    float swingAngle = 0.0f;
    if (p.swingTimer > 0.0f) {
        float k = 1.0f - clampf(p.swingTimer / 0.5f, 0.0f, 1.0f);
        swingAngle = std::sin(k * PI) * 2.25f;
    }

    // Anatomical build scaling: 0=Athletic, 1=Lean, 2=Heroic
    float widthScale = (prof.build == 1) ? 0.88f : (prof.build == 2 ? 1.12f : 1.0f);
    float heightScale = (prof.build == 1) ? 0.97f : (prof.build == 2 ? 1.06f : 1.0f);

    Vec3 flashAdd = p.hitFlash > 0.0f ? Vec3(1.1f, 0.25f, 0.25f) : Vec3(0, 0, 0);
    bool hasMakoArmor = (p.equippedArmor == ItemId::MakoAegisArmor);
    bool hasMakoWeapon = (p.equippedWeapon == ItemId::MakoBusterBlade ||
                          p.equippedWeapon == ItemId::MakoKatana ||
                          p.equippedWeapon == ItemId::MakoAegisShield ||
                          p.equippedWeapon == ItemId::LifestreamStaff);

    Vec3 skinCol = GameState::getSkinColor(prof.skinToneIdx);
    Vec3 hairCol = GameState::getHairColor(prof.hairColorIdx);
    Vec3 outfitPrimary = hasMakoArmor ? lerp(GameState::getOutfitPrimary(prof.outfitIdx), Vec3(0.14f, 0.42f, 0.52f), 0.55f)
                                      : GameState::getOutfitPrimary(prof.outfitIdx);
    Vec3 outfitAccent = GameState::getOutfitAccent(prof.outfitIdx);

    MaterialParams skin{MaterialTex::White, skinCol, flashAdd, 0.02f, 0.56f, 1.0f, 0.0f, 0.30f};
    MaterialParams tunic{MaterialTex::TerrainDetail, outfitPrimary, flashAdd, 0.18f, 0.54f, 2.0f, 0.35f, 0.44f};
    MaterialParams capeMat{MaterialTex::TerrainDetail, outfitPrimary * 0.85f, outfitAccent * 0.08f + flashAdd, 0.10f, 0.62f, 1.5f, 0.25f, 0.50f};
    MaterialParams pants{MaterialTex::TerrainDetail, outfitPrimary * 0.52f + Vec3(0.05f), flashAdd, 0.08f, 0.68f, 1.5f, 0.25f, 0.30f};
    MaterialParams armor{MaterialTex::ReactorSteel, hasMakoArmor ? lerp(Vec3(0.55f, 0.78f, 0.90f), outfitAccent, 0.4f) : Vec3(0.62f, 0.67f, 0.74f),
                         hasMakoArmor ? outfitAccent * 0.32f + flashAdd : flashAdd, 0.90f, 0.24f, 1.2f, 0.85f, 0.55f};
    MaterialParams leather{MaterialTex::OrganicBark, {0.22f, 0.15f, 0.12f}, flashAdd, 0.10f, 0.58f, 1.2f, 0.45f, 0.22f};
    MaterialParams hair{MaterialTex::White, hairCol, flashAdd, 0.16f, 0.42f, 1.0f, 0.0f, 0.48f};
    MaterialParams bladeMat{MaterialTex::ReactorSteel, {1.0f, 1.0f, 1.0f},
                            hasMakoWeapon ? Vec3(0.14f, 0.85f, 0.78f) : Vec3(0.04f, 0.12f, 0.16f), 0.94f, 0.20f, 1.0f, 0.65f, 0.55f};

    Mat4 root = Mat4::translate(p.pos + Vec3(0.0f, bob, 0.0f)) * Mat4::rotateY(p.yaw) * Mat4::scale({1.0f, heightScale, 1.0f});

    // Smooth Anatomical Legs (Tapered Thighs + Kneeguards + Sculpted Boots)
    float hipX = 0.112f * widthScale;
    Mat4 lLeg = root * Mat4::translate({-hipX, 0.92f, 0.0f}) * Mat4::rotateX(legSwing);
    drawMesh(capsuleMesh_, lLeg * Mat4::translate({0, -0.22f, 0}) * Mat4::scale({0.19f * widthScale, 0.52f, 0.20f}), pants);
    drawMesh(sphereMesh_,  lLeg * Mat4::translate({0, -0.47f, 0.04f}) * Mat4::scale({0.14f, 0.13f, 0.14f}), armor);
    drawMesh(capsuleMesh_, lLeg * Mat4::translate({0, -0.68f, 0.01f}) * Mat4::scale({0.15f, 0.46f, 0.16f}), leather);
    drawMesh(capsuleMesh_, lLeg * Mat4::translate({0, -0.87f, 0.06f}) * Mat4::rotateX(1.57f) * Mat4::scale({0.14f, 0.26f, 0.11f}), armor);

    Mat4 rLeg = root * Mat4::translate({hipX, 0.92f, 0.0f}) * Mat4::rotateX(-legSwing);
    drawMesh(capsuleMesh_, rLeg * Mat4::translate({0, -0.22f, 0}) * Mat4::scale({0.19f * widthScale, 0.52f, 0.20f}), pants);
    drawMesh(sphereMesh_,  rLeg * Mat4::translate({0, -0.47f, 0.04f}) * Mat4::scale({0.14f, 0.13f, 0.14f}), armor);
    drawMesh(capsuleMesh_, rLeg * Mat4::translate({0, -0.68f, 0.01f}) * Mat4::scale({0.15f, 0.46f, 0.16f}), leather);
    drawMesh(capsuleMesh_, rLeg * Mat4::translate({0, -0.87f, 0.06f}) * Mat4::rotateX(1.57f) * Mat4::scale({0.14f, 0.26f, 0.11f}), armor);

    // Sculpted Pelvis + V-Tapered SOLDIER Torso + Utility Belt + Flowing Cape
    drawMesh(sphereMesh_, root * Mat4::translate({0, 0.92f, 0}) * Mat4::scale({0.36f * widthScale, 0.24f, 0.24f}), pants);
    Mat4 torso = root * Mat4::translate({0, 1.22f, 0}) * Mat4::rotateY(swingAngle * 0.25f);
    drawMesh(torsoMesh_, torso * Mat4::scale({widthScale, 1.0f, 1.0f}), tunic);
    drawMesh(torusMesh_, torso * Mat4::translate({0, -0.22f, 0}) * Mat4::scale({0.185f * widthScale, 0.25f, 0.13f}), leather);
    // Glowing SOLDIER belt buckle accent
    drawMesh(sphereMesh_, torso * Mat4::translate({0, -0.22f, 0.135f}) * Mat4::scale({0.09f, 0.08f, 0.05f}),
             MaterialParams{MaterialTex::MakoCrystal, outfitAccent, outfitAccent * 0.6f, 0.4f, 0.2f, 1.0f, 0.2f, 0.4f});

    // Flowing animated SOLDIER cape!
    float capeBillow = 0.08f + runAmp * 0.36f + std::sin(state.worldTime * 3.1f) * 0.05f;
    drawMesh(capeMesh_, torso * Mat4::rotateX(capeBillow) * Mat4::scale({widthScale, 1.0f, 1.0f}), capeMat);

    // Iconic FF7 Curved Metallic Left Shoulder Pauldron!
    drawMesh(pauldronMesh_, torso * Mat4::translate({-0.27f * widthScale, 0.22f, 0.0f}) * Mat4::rotateZ(0.32f), armor);

    // Neck + Sculpted Anime-Realistic Head (with Mako eyes!) + User's Chosen Hair Style!
    Mat4 head = torso * Mat4::translate({0, 0.42f, 0.01f});
    drawMesh(capsuleMesh_, torso * Mat4::translate({0, 0.31f, 0}) * Mat4::scale({0.11f, 0.15f, 0.11f}), skin);
    drawMesh(headMesh_, head, skin);
    int hIdx = std::max(0, std::min(3, prof.hairStyle));
    drawMesh(hairMeshes_[static_cast<size_t>(hIdx)], head, hair);

    // Smooth Anatomical Left Arm + Armored Gauntlet (+ Mako Shield if SwordShield!)
    WeaponClass wc = state.getEquippedWeaponClass();
    float lArmPitch = -legSwing * 0.7f - (p.castTimer > 0 ? 1.1f : 0.0f);
    if (wc == WeaponClass::SwordShield && (p.weaponDrawn || state.inCharacterCreator)) {
        lArmPitch = -0.65f;
    }
    Mat4 lArm = torso * Mat4::translate({-0.27f * widthScale, 0.20f, 0}) * Mat4::rotateX(lArmPitch);
    drawMesh(capsuleMesh_, lArm * Mat4::translate({0, -0.15f, 0}) * Mat4::scale({0.135f, 0.34f, 0.135f}), skin);
    drawMesh(capsuleMesh_, lArm * Mat4::translate({0, -0.40f, 0.02f}) * Mat4::scale({0.14f, 0.30f, 0.14f}), armor);
    if (wc == WeaponClass::SwordShield) {
        Mat4 shieldM = lArm * Mat4::translate({-0.11f, -0.38f, 0.10f}) * Mat4::rotateY(-0.55f);
        drawMesh(makoShieldMesh_, shieldM, bladeMat);
    }

    // Smooth Anatomical Right Arm + Equipped Weapon Class!
    float rArmPitch = legSwing * 0.7f;
    if (p.weaponDrawn || p.swingTimer > 0.0f || state.inCharacterCreator) {
        rArmPitch = -0.88f + swingAngle * 1.15f;
    } else if (p.castTimer > 0.0f) {
        rArmPitch = -1.35f;
    }
    Mat4 rArm = torso * Mat4::translate({0.27f * widthScale, 0.20f, 0}) * Mat4::rotateX(rArmPitch);
    drawMesh(capsuleMesh_, rArm * Mat4::translate({0, -0.15f, 0}) * Mat4::scale({0.135f, 0.34f, 0.135f}), skin);
    drawMesh(capsuleMesh_, rArm * Mat4::translate({0, -0.40f, 0.02f}) * Mat4::scale({0.14f, 0.30f, 0.14f}), armor);

    const Mesh* wepMesh = &busterSwordMesh_;
    if (wc == WeaponClass::Katana) wepMesh = &katanaMesh_;
    else if (wc == WeaponClass::SwordShield) wepMesh = &knightSwordMesh_;
    else if (wc == WeaponClass::MakoStaff) wepMesh = &makoStaffMesh_;

    if (p.weaponDrawn || p.swingTimer > 0.0f || state.inCharacterCreator) {
        Mat4 wepM = rArm * Mat4::translate({0.0f, -0.52f, 0.10f})
                         * Mat4::rotateX(1.30f)
                         * Mat4::rotateY(0.18f)
                         * Mat4::scale(0.96f);
        drawMesh(*wepMesh, wepM, bladeMat);
    } else {
        Mat4 backWep = torso * Mat4::translate({0.08f, -0.25f, -0.19f})
                             * Mat4::rotateZ(0.45f)
                             * Mat4::scale(0.92f);
        drawMesh(*wepMesh, backWep, bladeMat);
    }
}

// ============================================================================
// Sculpted NPCs & Enemies (Zero Lego Blocks!)
// ============================================================================

void Renderer::renderNpc(const Npc& npc, float time) {
    MaterialParams goldMarker{MaterialTex::White, {1.0f, 0.88f, 0.25f}, {1.2f, 0.92f, 0.18f}, 0.4f, 0.2f, 1.0f, 0.0f, 0.5f};

    if (!hasSprite(SpriteSlot::NpcWarden)) {
        float bob = std::sin(time * 2.2f + float(npc.id)) * 0.02f;
        Mat4 root = Mat4::translate(npc.pos + Vec3(0, bob, 0)) * Mat4::rotateY(npc.yaw);

        MaterialParams skin{MaterialTex::White, {0.88f, 0.72f, 0.60f}, {0,0,0}, 0.02f, 0.58f, 1.0f, 0.0f, 0.25f};
        MaterialParams coat{MaterialTex::TerrainDetail, npc.tunicColor, {0,0,0}, 0.12f, 0.62f, 1.5f, 0.35f, 0.34f};
        MaterialParams boots{MaterialTex::OrganicBark, {0.18f, 0.15f, 0.14f}, {0,0,0}, 0.12f, 0.68f, 1.0f, 0.4f, 0.18f};
        MaterialParams hair{MaterialTex::White, npc.id == 2 ? Vec3(0.46f, 0.26f, 0.18f) : (npc.id == 3 ? Vec3(0.84f, 0.86f, 0.90f) : Vec3(0.82f, 0.68f, 0.32f)),
                            {0,0,0}, 0.12f, 0.46f, 1.0f, 0.0f, 0.35f};

        drawMesh(capsuleMesh_, root * Mat4::translate({-0.11f, 0.44f, 0}) * Mat4::scale({0.16f, 0.88f, 0.16f}), boots);
        drawMesh(capsuleMesh_, root * Mat4::translate({ 0.11f, 0.44f, 0}) * Mat4::scale({0.16f, 0.88f, 0.16f}), boots);
        Mat4 torso = root * Mat4::translate({0, 1.20f, 0});
        drawMesh(torsoMesh_, torso, coat);
        drawMesh(capeMesh_, torso * Mat4::rotateX(0.06f), coat);
        drawMesh(capsuleMesh_, torso * Mat4::translate({-0.26f, -0.02f, 0}) * Mat4::scale({0.13f, 0.56f, 0.13f}), coat);
        drawMesh(capsuleMesh_, torso * Mat4::translate({ 0.26f, -0.02f, 0}) * Mat4::scale({0.13f, 0.56f, 0.13f}), coat);
        Mat4 head = torso * Mat4::translate({0, 0.42f, 0});
        drawMesh(headMesh_, head, skin);
        int npcHair = (npc.id == 2) ? 1 : (npc.id == 3 ? 2 : 0);
        drawMesh(hairMeshes_[static_cast<size_t>(npcHair)], head, hair);
    }

    float markerY = hasSprite(SpriteSlot::NpcWarden) ? 2.55f : 2.25f;
    Mat4 qm = Mat4::translate(npc.pos + Vec3(0, markerY + std::sin(time * 3.5f + float(npc.id)) * 0.12f, 0))
            * Mat4::rotateY(time * 2.0f) * Mat4::scale({0.24f, 0.34f, 0.24f});
    drawMesh(crystalMesh_, qm, goldMarker);
}

void Renderer::renderEnemy(const Enemy& e, float time) {
    Vec3 flash = e.hitFlash > 0.0f ? Vec3(1.5f, 0.55f, 0.45f) : Vec3(0, 0, 0);
    if (e.staggered) flash += Vec3(0.45f, 0.28f, 0.05f);
    if (e.chillTimer > 0.0f) flash += Vec3(0.08f, 0.30f, 0.52f);

    Mat4 root = Mat4::translate(e.pos) * Mat4::rotateY(e.yaw);
    if (e.staggered) root = root * Mat4::rotateX(0.28f);

    MaterialParams darkMetal{MaterialTex::ReactorSteel, {0.36f, 0.40f, 0.48f}, flash, 0.88f, 0.28f, 1.2f, 0.9f, 0.38f};
    MaterialParams rustArmor{MaterialTex::CobbleStone, {0.48f, 0.35f, 0.29f}, flash, 0.48f, 0.58f, 1.2f, 0.8f, 0.26f};
    MaterialParams redOptic{MaterialTex::White, {1.0f, 0.22f, 0.16f}, {1.6f, 0.25f, 0.18f}, 0.1f, 0.2f, 1.0f, 0.0f, 0.4f};
    MaterialParams makoCore{MaterialTex::MakoCrystal, {0.20f, 1.0f, 0.86f}, {0.30f, 1.45f, 1.20f}, 0.2f, 0.2f, 1.0f, 0.6f, 0.5f};

    float stride = std::sin(e.animPhase) * 0.45f;

    if (e.kind == EnemyKind::MakoScrapper) {
        drawMesh(capsuleMesh_, root * Mat4::translate({-0.16f, 0.42f, 0}) * Mat4::rotateX(stride) * Mat4::scale({0.20f, 0.82f, 0.20f}), rustArmor);
        drawMesh(capsuleMesh_, root * Mat4::translate({ 0.16f, 0.42f, 0}) * Mat4::rotateX(-stride) * Mat4::scale({0.20f, 0.82f, 0.20f}), rustArmor);
        drawMesh(torsoMesh_,   root * Mat4::translate({0, 1.05f, 0.06f}) * Mat4::rotateX(0.22f) * Mat4::scale({1.15f, 0.95f, 1.25f}), rustArmor);
        drawMesh(pauldronMesh_,root * Mat4::translate({-0.32f, 1.26f, 0.08f}) * Mat4::rotateZ(0.35f) * Mat4::scale(1.1f), darkMetal);
        drawMesh(sphereMesh_,  root * Mat4::translate({0, 1.50f, 0.14f}) * Mat4::scale({0.34f, 0.32f, 0.34f}), darkMetal);
        drawMesh(capsuleMesh_, root * Mat4::translate({0, 1.52f, 0.29f}) * Mat4::rotateZ(1.57f) * Mat4::scale({0.09f, 0.24f, 0.09f}), redOptic);
        drawMesh(crystalMesh_, root * Mat4::translate({0.42f, 1.05f, 0.35f}) * Mat4::rotateX(1.1f + stride * 0.5f) * Mat4::scale(0.55f), makoCore);
    } else if (e.kind == EnemyKind::GuardHound) {
        // Sleek biomechanical Shinra Hound
        drawMesh(capsuleMesh_, root * Mat4::translate({0, 0.78f, 0}) * Mat4::rotateX(1.57f) * Mat4::scale({0.55f, 1.25f, 0.48f}), darkMetal);
        drawMesh(capsuleMesh_, root * Mat4::translate({0, 0.96f, 0.64f}) * Mat4::rotateX(1.35f) * Mat4::scale({0.34f, 0.52f, 0.32f}), darkMetal);
        drawMesh(capsuleMesh_, root * Mat4::translate({0, 1.00f, 0.88f}) * Mat4::rotateZ(1.57f) * Mat4::scale({0.10f, 0.26f, 0.10f}), redOptic);
        const float lx[4] = {-0.23f, 0.23f, -0.23f, 0.23f};
        const float lz[4] = { 0.40f, 0.40f, -0.40f, -0.40f};
        for (int i = 0; i < 4; ++i) {
            float s = (i == 0 || i == 3) ? stride : -stride;
            drawMesh(capsuleMesh_, root * Mat4::translate({lx[i], 0.42f, lz[i]}) * Mat4::rotateX(s) * Mat4::scale({0.16f, 0.78f, 0.16f}), darkMetal);
        }
        drawMesh(crystalMesh_, root * Mat4::translate({0, 0.98f, -0.15f}) * Mat4::rotateX(-0.5f) * Mat4::scale({0.35f, 0.45f, 0.35f}), makoCore);
    } else if (e.kind == EnemyKind::MakoSentinel) {
        drawMesh(capsuleMesh_, root * Mat4::translate({-0.22f, 0.56f, 0}) * Mat4::rotateX(stride) * Mat4::scale({0.26f, 1.15f, 0.26f}), darkMetal);
        drawMesh(capsuleMesh_, root * Mat4::translate({ 0.22f, 0.56f, 0}) * Mat4::rotateX(-stride) * Mat4::scale({0.26f, 1.15f, 0.26f}), darkMetal);
        drawMesh(torsoMesh_,   root * Mat4::translate({0, 1.52f, 0}) * Mat4::scale({1.65f, 1.45f, 1.65f}), darkMetal);
        drawMesh(pauldronMesh_,root * Mat4::translate({-0.52f, 1.88f, 0}) * Mat4::rotateZ(0.35f) * Mat4::scale(1.6f), darkMetal);
        drawMesh(pauldronMesh_,root * Mat4::translate({ 0.52f, 1.88f, 0}) * Mat4::rotateZ(-0.35f) * Mat4::scale(1.6f), darkMetal);
        drawMesh(sphereMesh_,  root * Mat4::translate({0, 1.55f, 0.26f}) * Mat4::scale(0.38f), makoCore);
        drawMesh(sphereMesh_,  root * Mat4::translate({0, 2.24f, 0}) * Mat4::scale({0.42f, 0.44f, 0.42f}), darkMetal);
        drawMesh(capsuleMesh_, root * Mat4::translate({0, 2.28f, 0.21f}) * Mat4::rotateZ(1.57f) * Mat4::scale({0.09f, 0.28f, 0.09f}), redOptic);
        drawMesh(cylMesh_,     root * Mat4::translate({0.58f, 1.6f, 0.3f}) * Mat4::rotateX(0.35f) * Mat4::scale({0.10f, 2.6f, 0.10f}), darkMetal);
        drawMesh(crystalMesh_, root * Mat4::translate({0.58f, 2.6f, 0.65f}) * Mat4::rotateX(0.35f) * Mat4::scale({0.45f, 0.7f, 0.45f}), makoCore);
    } else {
        // BOSS: ANCIENT MAKO GOLEM (Sculpted Colossus + Rotating Reactor Torus + Orbiting Crystals!)
        float hover = std::sin(time * 2.2f) * 0.14f;
        MaterialParams golemStone{MaterialTex::CobbleStone, {0.30f, 0.36f, 0.44f}, flash, 0.44f, 0.56f, 2.0f, 1.0f, 0.38f};

        drawMesh(capsuleMesh_, root * Mat4::translate({-0.68f, 0.95f, 0}) * Mat4::rotateX(stride * 0.6f) * Mat4::scale({0.78f, 1.95f, 0.78f}), golemStone);
        drawMesh(capsuleMesh_, root * Mat4::translate({ 0.68f, 0.95f, 0}) * Mat4::rotateX(-stride * 0.6f) * Mat4::scale({0.78f, 1.95f, 0.78f}), golemStone);
        Mat4 body = root * Mat4::translate({0, 2.65f + hover, 0});
        drawMesh(torsoMesh_, body * Mat4::scale({3.8f, 2.75f, 3.8f}), golemStone);
        drawMesh(sphereMesh_, body * Mat4::translate({0, 0.05f, 0.62f}) * Mat4::scale(0.98f), makoCore);
        drawMesh(torusMesh_, body * Mat4::translate({0, 0.3f, -0.55f}) * Mat4::rotateX(1.57f) * Mat4::rotateZ(time * 1.1f) * Mat4::scale(1.65f), makoCore);
        drawMesh(pauldronMesh_, body * Mat4::translate({-1.35f, 0.65f, 0}) * Mat4::rotateZ(0.32f) * Mat4::scale(3.6f), darkMetal);
        drawMesh(pauldronMesh_, body * Mat4::translate({ 1.35f, 0.65f, 0}) * Mat4::rotateZ(-0.32f) * Mat4::scale(3.6f), darkMetal);
        drawMesh(capsuleMesh_, body * Mat4::translate({-1.58f, -0.72f + std::sin(time * 3.0f) * 0.12f, 0.35f}) * Mat4::scale({0.75f, 1.45f, 0.75f}), golemStone);
        drawMesh(capsuleMesh_, body * Mat4::translate({ 1.58f, -0.72f - std::sin(time * 3.0f) * 0.12f, 0.35f}) * Mat4::scale({0.75f, 1.45f, 0.75f}), golemStone);
        drawMesh(sphereMesh_, body * Mat4::translate({0, 1.25f, 0.1f}) * Mat4::scale({0.88f, 0.78f, 0.88f}), darkMetal);
        drawMesh(capsuleMesh_, body * Mat4::translate({0, 1.28f, 0.52f}) * Mat4::rotateZ(1.57f) * Mat4::scale({0.18f, 0.66f, 0.14f}), redOptic);
        for (int i = 0; i < 4; ++i) {
            float a = time * 1.4f + float(i) * PI * 0.5f;
            Vec3 orbPos = {std::cos(a) * 2.4f, 0.6f + std::sin(time * 2.5f + float(i)) * 0.25f, std::sin(a) * 2.4f};
            drawMesh(crystalMesh_, body * Mat4::translate(orbPos) * Mat4::rotateY(a * 2.0f) * Mat4::scale(0.68f), makoCore);
        }
    }
}

// ============================================================================
// Dramatic 3D Spell VFX, Slash Trails, Lock-On Rings, and Lifestream Motes
// ============================================================================

void Renderer::renderVfxAndMotes(const GameState& state) {
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE); // Additive glow for FF7 Remake energy feel!
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    vfxShader_.use();
    vfxShader_.setMat4("uVP", vpMat_);

    // 1. Enemy Target Lock-On Ring
    if (state.player.targetEnemyId != -1) {
        for (const auto& e : state.enemies) {
            if (e.id == state.player.targetEnemyId && e.alive) {
                float r = e.radius + 0.55f + 0.08f * std::sin(state.worldTime * 7.0f);
                Mat4 m = Mat4::translate(e.pos + Vec3(0, 0.14f, 0)) * Mat4::rotateY(state.worldTime * 2.2f) * Mat4::scale({r, 1.0f, r});
                vfxShader_.setMat4("uModel", m);
                Vec3 col = e.staggered ? Vec3(1.0f, 0.65f, 0.12f) : Vec3(1.0f, 0.25f, 0.22f);
                vfxShader_.setVec4("uColorAlpha", {col.x, col.y, col.z, 0.90f});
                ringMesh_.draw();
                break;
            }
        }
    }

    // 2. Active Combat & Skilling VFX
    for (const auto& v : state.vfxEvents) {
        float k = clampf(v.age / std::max(0.01f, v.duration), 0.0f, 1.0f);
        float alpha = (1.0f - k) * 0.95f;

        if (v.kind == VfxKind::MoveRing) {
            float sc = lerpf(0.35f, 1.35f, k) * v.scale;
            vfxShader_.setMat4("uModel", Mat4::translate(v.startPos) * Mat4::scale({sc, 1.0f, sc}));
            vfxShader_.setVec4("uColorAlpha", {v.color.x, v.color.y, v.color.z, alpha});
            ringMesh_.draw();
        } else if (v.kind == VfxKind::SlashArc) {
            Vec3 mid = lerp(v.startPos, v.endPos, 0.45f);
            float yaw = std::atan2(v.endPos.x - v.startPos.x, v.endPos.z - v.startPos.z);
            Mat4 m = Mat4::translate(mid) * Mat4::rotateY(yaw - PI * 0.5f + k * 0.8f) * Mat4::rotateZ(0.35f) * Mat4::scale(v.scale);
            vfxShader_.setMat4("uModel", m);
            vfxShader_.setVec4("uColorAlpha", {v.color.x, v.color.y, v.color.z, alpha});
            slashMesh_.draw();
        } else if (v.kind == VfxKind::Fireball) {
            Vec3 pos = lerp(v.startPos, v.endPos, std::min(1.0f, k * 1.4f));
            float sc = (k > 0.7f) ? lerpf(1.0f, 3.2f, (k - 0.7f) / 0.3f) : 0.95f;
            vfxShader_.setMat4("uModel", Mat4::translate(pos) * Mat4::scale(sc * v.scale));
            vfxShader_.setVec4("uColorAlpha", {1.0f, 0.45f, 0.10f, alpha});
            sphereMesh_.draw();
        } else if (v.kind == VfxKind::IceSpike) {
            float grow = smoothstep(0.0f, 0.25f, k);
            for (int i = 0; i < 3; ++i) {
                float a = float(i) * 2.1f;
                Mat4 m = Mat4::translate(v.startPos + Vec3(std::cos(a) * 0.5f, 0, std::sin(a) * 0.5f))
                       * Mat4::rotateY(a) * Mat4::rotateZ(0.22f)
                       * Mat4::scale({0.75f * v.scale, 1.85f * grow * v.scale, 0.75f * v.scale});
                vfxShader_.setMat4("uModel", m);
                vfxShader_.setVec4("uColorAlpha", {0.35f, 0.88f, 1.0f, alpha});
                crystalMesh_.draw();
            }
        } else if (v.kind == VfxKind::LightningBolt) {
            Vec3 mid = lerp(v.startPos, v.endPos, 0.5f);
            float len = (v.endPos - v.startPos).length();
            Mat4 m = Mat4::translate(mid) * Mat4::scale({0.28f * (1.0f - k * 0.5f), len, 0.28f * (1.0f - k * 0.5f)});
            vfxShader_.setMat4("uModel", m);
            vfxShader_.setVec4("uColorAlpha", {1.0f, 0.98f, 0.48f, alpha});
            cylMesh_.draw();
            // Ground shock ring
            float sr = lerpf(0.5f, 3.5f, k);
            vfxShader_.setMat4("uModel", Mat4::translate(v.endPos) * Mat4::scale({sr, 1.0f, sr}));
            vfxShader_.setVec4("uColorAlpha", {0.95f, 0.92f, 0.35f, alpha});
            ringMesh_.draw();
        } else if (v.kind == VfxKind::CureSpiral || v.kind == VfxKind::LevelUpPillar) {
            float h = lerpf(0.2f, 3.4f, k);
            float sc = lerpf(1.4f, 0.6f, k) * v.scale;
            vfxShader_.setMat4("uModel", Mat4::translate(v.startPos + Vec3(0, h, 0)) * Mat4::scale({sc, 1.0f, sc}));
            vfxShader_.setVec4("uColorAlpha", {v.color.x, v.color.y, v.color.z, alpha});
            ringMesh_.draw();
            vfxShader_.setMat4("uModel", Mat4::translate(v.startPos + Vec3(0, h * 0.5f, 0)) * Mat4::scale({sc * 0.65f, 1.0f, sc * 0.65f}));
            ringMesh_.draw();
        } else if (v.kind == VfxKind::CrossSlash) {
            // Iconic FF7 Limit Break Cross-Slash intersecting energy blades!
            for (int i = 0; i < 3; ++i) {
                float rot = float(i) * 1.05f + 0.4f;
                Mat4 m = Mat4::translate(v.startPos) * Mat4::rotateY(state.worldTime * 4.0f + rot)
                       * Mat4::rotateZ(rot) * Mat4::scale(v.scale * (0.75f + 0.6f * k));
                vfxShader_.setMat4("uModel", m);
                vfxShader_.setVec4("uColorAlpha", {0.22f, 0.98f, 0.92f, alpha});
                slashMesh_.draw();
            }
            float sr = lerpf(0.8f, 5.2f, k);
            vfxShader_.setMat4("uModel", Mat4::translate(v.startPos - Vec3(0, 1.1f, 0)) * Mat4::scale({sr, 1.0f, sr}));
            vfxShader_.setVec4("uColorAlpha", {0.32f, 0.85f, 1.0f, alpha * 0.85f});
            ringMesh_.draw();
        } else if (v.kind == VfxKind::GatherSparks) {
            for (int i = 0; i < 4; ++i) {
                float a = float(i) * 1.57f + v.age * 5.0f;
                Vec3 off = {std::cos(a) * k * 1.1f, k * 1.3f - k * k * 0.8f, std::sin(a) * k * 1.1f};
                vfxShader_.setMat4("uModel", Mat4::translate(v.startPos + off) * Mat4::scale(0.14f));
                vfxShader_.setVec4("uColorAlpha", {v.color.x, v.color.y, v.color.z, alpha});
                sphereMesh_.draw();
            }
        }
    }

    // 3. Ambient Floating Lifestream Mako Motes drifting upward around the player & Citadel!
    float t = state.worldTime;
    for (int i = 0; i < 56; ++i) {
        float seedA = hash21(i, 17, 901u) * TWO_PI;
        float seedR = 2.0f + hash21(i, 31, 902u) * 28.0f;
        float phase = std::fmod(t * (0.14f + hash21(i, 43, 903u) * 0.14f) + hash21(i, 59, 904u), 1.0f);
        Vec3 center = (i < 24) ? Vec3(0, 0, 0) : state.player.pos;
        float mx = center.x + std::cos(seedA + t * 0.22f) * seedR;
        float mz = center.z + std::sin(seedA + t * 0.22f) * seedR;
        float my = WorldTerrain::getHeight(mx, mz) + 0.4f + phase * 6.5f;
        float alpha = std::sin(phase * PI) * 0.72f;
        float sc = 0.08f + 0.06f * std::sin(t * 3.0f + float(i));
        vfxShader_.setMat4("uModel", Mat4::translate({mx, my, mz}) * Mat4::scale(sc));
        vfxShader_.setVec4("uColorAlpha", {0.20f, 1.0f, 0.86f, alpha});
        sphereMesh_.draw();
    }

    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

} // namespace mr
