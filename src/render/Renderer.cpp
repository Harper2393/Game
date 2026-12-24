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
out vec3 vNormal;
out vec2 vUV;
out float vDepth;
out float vCrest;

// 4-Octave Gerstner wave swell for crisp 3D river surface motion!
vec3 gerstnerWave(vec2 pos, vec2 dir, float steepness, float wavelength, float speed, inout vec3 tangent, inout vec3 binormal) {
    float k = 6.2831853 / wavelength;
    float c = speed;
    vec2 d = normalize(dir);
    float f = k * (dot(d, pos) - c * uTime);
    float a = steepness / k;

    tangent += vec3(-d.x * d.x * (steepness * sin(f)), d.x * (steepness * cos(f)), -d.x * d.y * (steepness * sin(f)));
    binormal += vec3(-d.x * d.y * (steepness * sin(f)), d.y * (steepness * cos(f)), -d.y * d.y * (steepness * sin(f)));
    return vec3(d.x * (a * cos(f)), a * sin(f), d.y * (a * cos(f)));
}

void main() {
    vec3 p = aPos;
    float depth = aColor.r;
    float damp = smoothstep(0.0, 0.28, depth);

    vec3 tangent = vec3(1.0, 0.0, 0.0);
    vec3 binormal = vec3(0.0, 0.0, 1.0);
    vec3 disp = vec3(0.0);
    disp += gerstnerWave(p.xz, vec2( 0.85,  0.52), 0.11 * damp, 6.2, 1.45, tangent, binormal);
    disp += gerstnerWave(p.xz, vec2(-0.42,  0.90), 0.08 * damp, 3.8, 1.80, tangent, binormal);
    disp += gerstnerWave(p.xz, vec2( 0.64, -0.76), 0.06 * damp, 2.3, 2.25, tangent, binormal);
    disp += gerstnerWave(p.xz, vec2(-0.92, -0.35), 0.04 * damp, 1.4, 2.65, tangent, binormal);

    p += disp;
    vWorldPos = p;
    vNormal = normalize(cross(binormal, tangent));
    vUV = aUV;
    vDepth = depth;
    vCrest = disp.y;
    gl_Position = uVP * vec4(p, 1.0);
}
)";

static const char* WATER_FRAG_SRC = R"(#version 300 es
precision highp float;
in vec3 vWorldPos;
in vec3 vNormal;
in vec2 vUV;
in float vDepth;
in float vCrest;

uniform vec3 uCamPos;
uniform vec3 uSunDir;
uniform vec3 uPlayerPos;
uniform float uTime;

out vec4 FragColor;

void main() {
    vec3 V = normalize(uCamPos - vWorldPos);
    // Fine high-frequency capillary ripples layered over the 3D Gerstner swell normals
    float r1 = sin(vWorldPos.x * 4.6 + vWorldPos.z * 2.2 + uTime * 3.1);
    float r2 = cos(vWorldPos.x * 3.3 - vWorldPos.z * 5.8 - uTime * 2.7);
    vec3 N = normalize(vNormal + vec3(r1 * 0.06 + r2 * 0.04, 0.0, r2 * 0.06 - r1 * 0.04));

    float fresnel = pow(1.0 - max(dot(N, V), 0.0), 3.4);
    vec3 shallowCol = vec3(0.08, 0.62, 0.64);
    vec3 deepCol    = vec3(0.02, 0.13, 0.24);
    vec3 skyRefl    = vec3(0.24, 0.42, 0.58);

    // Underwater Lifestream caustic shimmer visible in shallow water
    float caustic = pow(max(0.0, sin(vWorldPos.x * 2.6 + uTime * 1.9) * cos(vWorldPos.z * 2.8 - uTime * 1.5)), 2.0);
    vec3 col = mix(shallowCol, deepCol, smoothstep(0.05, 0.85, vDepth));
    col += vec3(0.12, 0.72, 0.66) * caustic * (1.0 - vDepth * 0.75) * 0.35;
    col = mix(col, skyRefl, clamp(fresnel * 0.82, 0.0, 0.88));

    // Crisp sun specular sparkle glints
    vec3 L = normalize(uSunDir);
    vec3 H = normalize(V + L);
    float spec = pow(max(dot(N, H), 0.0), 140.0);
    col += vec3(1.0, 0.90, 0.68) * spec * 1.45;

    // Delicate lacy shoreline foam + subtle wave-crest highlights
    float shoreWave = sin(vDepth * 34.0 - uTime * 3.6 + r1 * 2.2) * 0.5 + 0.5;
    float shoreFoam = smoothstep(0.11, 0.008, vDepth) * (0.35 + 0.55 * shoreWave);
    float crestFoam = smoothstep(0.085, 0.16, vCrest + r1 * 0.015) * 0.24;

    // Subtle expanding ripple ring when hero stands near the river/pier
    float pDist = length(vWorldPos.xz - uPlayerPos.xz);
    float wake = smoothstep(3.8, 0.5, pDist) * smoothstep(0.84, 0.98, sin(pDist * 6.5 - uTime * 5.0)) * 0.26;

    float foam = clamp(shoreFoam + crestFoam + wake, 0.0, 0.72);
    col = mix(col, vec3(0.62, 0.92, 0.96), foam * 0.65);

    // Distance fog
    float camDist = length(uCamPos - vWorldPos);
    float fog = clamp((camDist - 24.0) / 86.0, 0.0, 0.88);
    col = mix(col, vec3(0.055, 0.095, 0.155), fog);

    float alpha = clamp(0.74 + vDepth * 0.20 + foam * 0.14, 0.72, 0.94);
    FragColor = vec4(col / (col + vec3(0.85)), alpha);
}
)";

// ============================================================================
// GPU-Instanced 3D Swaying Grass & Wildflowers (Wind Waves + Boot Trample!)
// ============================================================================
static const char* GRASS_VERT_SRC = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aRootBend; // xy = rootXZ, z = bendFactor (0 root -> 1 tip)
layout(location = 2) in vec2 aPhaseFlower;
layout(location = 3) in vec3 aColor;

uniform mat4 uVP;
uniform vec3 uPlayerPos;
uniform float uTime;

out vec3 vWorldPos;
out vec3 vColor;
out float vBend;
out float vIsFlower;

void main() {
    vec3 wp = aPos;
    float bend = aRootBend.z;
    float bend2 = bend * bend;
    vec2 rootXZ = aRootBend.xy;
    float phase = aPhaseFlower.x;

    // Sweeping diagonal world wind gusts + crisp per-blade breeze flutter
    float gustWave = sin(uTime * 2.0 + rootXZ.x * 0.20 + rootXZ.y * 0.16);
    float flutter  = sin(uTime * 4.6 + phase + rootXZ.x * 0.8) * 0.35;
    float windAmt  = (gustWave * 0.14 + flutter * 0.05 + 0.04) * bend2;
    wp.x += windAmt * 1.15;
    wp.z += windAmt * 0.65;
    wp.y -= abs(windAmt) * 0.28 * bend;

    // Physical Boot-Trample Bending: grass bends away & flattens under the Hero's boots!
    vec2 away = rootXZ - uPlayerPos.xz;
    float dist = length(away);
    if (dist < 1.85 && dist > 0.001) {
        float push = (1.0 - dist / 1.85);
        push = push * push;
        vec2 dir = away / dist;
        wp.xz += dir * (push * 0.42 * bend);
        wp.y  -= push * 0.28 * bend;
    }

    vWorldPos = wp;
    vColor = aColor;
    vBend = bend;
    vIsFlower = aPhaseFlower.y;
    gl_Position = uVP * vec4(wp, 1.0);
}
)";

static const char* GRASS_FRAG_SRC = R"(#version 300 es
precision highp float;
in vec3 vWorldPos;
in vec3 vColor;
in float vBend;
in float vIsFlower;

uniform vec3 uCamPos;
uniform vec3 uSunDir;

out vec4 FragColor;

void main() {
    // Rich backlit dusk meadow shading + soft Mako glow on wildflowers
    float sunLit = 0.52 + 0.58 * vBend;
    vec3 col = vColor * sunLit * vec3(1.12, 1.06, 0.98);
    if (vIsFlower > 0.5 && vBend > 0.65) {
        col += vColor * (vBend - 0.65) * 1.65; // subtle blooming wildflower radiance
    }

    float camDist = length(uCamPos - vWorldPos);
    float fog = clamp((camDist - 26.0) / 84.0, 0.0, 0.86);
    col = mix(col, vec3(0.055, 0.095, 0.155), fog);
    FragColor = vec4(col / (col + vec3(0.85)), 1.0);
}
)";

// ============================================================================
// Physics-Simulated Fluttering Cloth Pennant / Banner Shader
// ============================================================================
static const char* CLOTH_VERT_SRC = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec3 aColor;

uniform mat4 uModel;
uniform mat4 uVP;
uniform float uTime;
uniform float uPhase;

out vec3 vWorldPos;
out vec3 vColor;
out float vWaveShade;

void main() {
    vec3 p = aPos;
    float pin = aUV.y; // 0 at top crossbar (pinned), 1 at free swallowtail tip
    float w1 = sin(pin * 6.5 - uTime * 4.4 + uPhase);
    float w2 = cos(aUV.x * 4.2 + pin * 9.0 - uTime * 6.2 + uPhase * 1.7);
    float billow = pin * pin;
    p.z += (w1 * 0.22 + w2 * 0.08) * billow + 0.10 * billow;
    p.x += sin(pin * 4.0 - uTime * 3.1 + uPhase) * 0.08 * billow;

    vec4 wp = uModel * vec4(p, 1.0);
    vWorldPos = wp.xyz;
    vColor = aColor;
    vWaveShade = 0.78 + 0.30 * w1 + 0.14 * w2;
    gl_Position = uVP * wp;
}
)";

static const char* CLOTH_FRAG_SRC = R"(#version 300 es
precision highp float;
in vec3 vWorldPos;
in vec3 vColor;
in float vWaveShade;

uniform vec3 uCamPos;
out vec4 FragColor;

void main() {
    vec3 col = vColor * vWaveShade * vec3(1.10, 1.08, 1.15);
    float camDist = length(uCamPos - vWorldPos);
    float fog = clamp((camDist - 26.0) / 86.0, 0.0, 0.85);
    col = mix(col, vec3(0.055, 0.095, 0.155), fog);
    FragColor = vec4(col / (col + vec3(0.85)), 1.0);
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
// HD-2D Skeletal Mesh-Deformed PBR Sprite Shader (Real Stride, Hair/Cloth Physics, Tree Flutter!)
// ============================================================================
static const char* SPRITE_VERT_SRC = R"(#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;  // x in [-0.5, 0.5], y in [0.0, 1.0] (20x24 subdivided mesh!)
layout(location = 2) in vec2 aUV;

uniform mat4 uVP;
uniform vec3 uBasePos;
uniform vec3 uCamRight;
uniform vec2 uSize;
uniform float uFlipX;
uniform float uTiltZ;
uniform float uSway;
uniform float uTime;

// Real Skeletal & Physics Animation Parameters (ZERO chess-piece hopping!)
uniform int uAnimMode;       // 0=Biped, 1=Quadruped, 2=Organic Tree, 3=Spire/Crystal
uniform float uStridePhase;
uniform float uSpeedNorm;
uniform float uAttackArc;
uniform float uLeanRecoil;
uniform float uHairWind;

out vec2 vUV;
out vec3 vWorldPos;

void main() {
    float fx = aPos.x; // -0.5 .. 0.5
    float fy = aPos.y; //  0.0 .. 1.0 (0 = ground/feet, 1 = crown/hair tips)
    float dirSign = (uFlipX > 0.5) ? -1.0 : 1.0;

    float lx = fx * uSize.x;
    float ly = fy * uSize.y;

    if (uAnimMode == 0) {
        // ---- BIPED HERO / NPC / ENEMY ARTICULATED SKELETAL KINEMATICS ----
        // 1. Opposing Left & Right Leg Stride (planted foot holds ground while swing leg arcs forward!)
        float legZone   = 1.0 - smoothstep(0.18, 0.46, fy);
        float footWeight = 1.0 - smoothstep(0.0, 0.42, fy);
        float leftMask  = smoothstep(0.05, -0.06, fx);
        float rightMask = smoothstep(-0.05, 0.06, fx);

        float sL = sin(uStridePhase);
        float sR = -sL;
        float strideX = (leftMask * sL + rightMask * sR) * 0.145 * uSize.x * uSpeedNorm * footWeight;
        // Lift ONLY the forward-swinging foot (planted foot stays glued to soil, zero chess-piece bounce!)
        float liftL = max(0.0, sin(uStridePhase + 1.15)) * leftMask;
        float liftR = max(0.0, sin(uStridePhase + 4.29)) * rightMask;
        float strideY = (liftL + liftR) * 0.068 * uSize.y * uSpeedNorm * footWeight;
        // Subtle knee-bend inward shift mid-leg
        float kneeBand = sin(clamp(fy / 0.44, 0.0, 1.0) * 3.14159);
        lx += strideX + (leftMask * max(0.0, sL) - rightMask * max(0.0, sR)) * 0.032 * uSize.x * uSpeedNorm * kneeBand;
        ly += strideY;

        // 2. Natural Torso Weight Transfer & Chest Breathing (above hips)
        float upperBody = smoothstep(0.36, 0.58, fy);
        float breathe = sin(uTime * 2.5 + uBasePos.x * 0.5) * 0.011 * uSize.y;
        float plantDrop = -abs(sin(uStridePhase)) * 0.020 * uSize.y * uSpeedNorm;
        ly += (breathe + plantDrop) * upperBody;
        // Subtle chest expansion on inhale
        lx *= 1.0 + sin(uTime * 2.5 + uBasePos.x * 0.5) * 0.014 * smoothstep(0.42, 0.72, fy) * (1.0 - smoothstep(0.76, 0.92, fy));

        // 3. Spring-Damper Forward Sprint Lean & Hit Knockback Recoil (pivoted smoothly at waist!)
        float waistPivot = max(0.0, fy - 0.34);
        lx += (uLeanRecoil * dirSign) * waistPivot * uSize.x * 0.55;

        // 4. Kinetic Weapon Swing / Attack Follow-Through (upper torso + weapon arm arcs forward!)
        if (uAttackArc > 0.001) {
            float swingCurve = sin(uAttackArc * 3.14159);
            float armMask = smoothstep(0.40, 0.65, fy);
            float swingSide = smoothstep(-0.15, 0.35, fx * dirSign);
            lx += dirSign * swingCurve * (0.18 + 0.14 * swingSide) * uSize.x * armMask;
            ly += swingCurve * (0.06 * swingSide - 0.04 * (1.0 - swingSide)) * uSize.y * armMask;
        }

        // 5. Realistic Flowing Hair & Cloak/Coat Hem Secondary Physics!
        float hairMask = smoothstep(0.76, 0.94, fy);
        float hairFlutter = sin(uTime * 5.2 + fx * 14.0 + uBasePos.x) * 0.016 + cos(uTime * 3.6 + fy * 18.0) * 0.012;
        lx += (-dirSign * uHairWind * 0.085 + hairFlutter) * uSize.x * hairMask;
        ly += sin(uTime * 4.1 + fx * 10.0) * 0.009 * uSize.y * hairMask;

        // Flowing cape/coat tails billow backward behind sprint velocity + breeze
        float coatHem = smoothstep(0.20, 0.40, fy) * (1.0 - smoothstep(0.55, 0.72, fy)) * smoothstep(0.10, 0.34, abs(fx));
        float coatWave = sin(uTime * 4.4 + fy * 11.0 + uBasePos.z * 0.5) * 0.022;
        lx += (-dirSign * uHairWind * 0.095 + coatWave) * uSize.x * coatHem;

    } else if (uAnimMode == 1) {
        // ---- QUADRUPED SHINRA GUARD HOUND GALLOP PHYSICS ----
        float legZone = 1.0 - smoothstep(0.18, 0.50, fy);
        float frontMask = smoothstep(0.08, -0.10, fx * dirSign);
        float rearMask  = smoothstep(-0.08, 0.10, fx * dirSign);
        float sF = sin(uStridePhase);
        float sB = sin(uStridePhase + 2.4);
        lx += (frontMask * sF + rearMask * sB) * 0.16 * uSize.x * uSpeedNorm * legZone;
        ly += (frontMask * max(0.0, cos(uStridePhase)) + rearMask * max(0.0, cos(uStridePhase + 2.4))) * 0.085 * uSize.y * uSpeedNorm * legZone;
        // Sinuous spine flex + lunging bite arc
        float spine = smoothstep(0.38, 0.78, fy);
        ly += sin(uStridePhase + fx * 3.5) * 0.032 * uSize.y * uSpeedNorm * spine;
        lx += dirSign * sin(uAttackArc * 3.14159) * 0.24 * uSize.x * spine;
        lx += (uLeanRecoil * dirSign) * max(0.0, fy - 0.25) * uSize.x * 0.50;

    } else if (uAnimMode == 2) {
        // ---- ORGANIC MULTI-FREQUENCY TREE WIND & CHOP-IMPACT PHYSICS ----
        // Roots & lower trunk (fy < 0.25) remain 100% locked into the earth!
        float trunkBend = smoothstep(0.22, 0.88, fy);
        float gust = sin(uTime * 1.65 + uBasePos.x * 0.28 + uBasePos.z * 0.22) * uSway;
        lx += (gust + uLeanRecoil * 0.45) * trunkBend * trunkBend * uSize.x * 0.25;

        // Turbulent outer leaf-cluster rustling in the upper crown!
        float canopyMask = smoothstep(0.42, 0.75, fy);
        float radialEdge = smoothstep(0.06, 0.44, length(vec2(fx, fy - 0.65)));
        float leafRustleX = sin(uTime * 4.3 + fx * 13.0 + fy * 7.0 + uBasePos.x) * 0.018
                          + cos(uTime * 2.9 + fx * 8.0 - fy * 11.0 + uBasePos.z) * 0.012;
        float leafRustleY = cos(uTime * 3.8 + fx * 11.0 + fy * 9.0 + uBasePos.z) * 0.014;
        lx += leafRustleX * uSize.x * canopyMask * (0.4 + 0.85 * radialEdge);
        ly += leafRustleY * uSize.y * canopyMask * (0.4 + 0.85 * radialEdge);

    } else {
        // ---- GRAND MAKO SPIRE / CRYSTAL HARMONIC LEVITATION ----
        float upperCrystal = smoothstep(0.54, 0.82, fy);
        ly += sin(uTime * 2.4 + uBasePos.x) * 0.022 * uSize.y * upperCrystal;
        lx += uLeanRecoil * smoothstep(0.15, 0.85, fy) * uSize.x * 0.22;
    }

    // Optional small overall tilt (stagger / chop hit)
    float c = cos(uTiltZ), s = sin(uTiltZ);
    float rx = lx * c - ly * s;
    float ry = lx * s + ly * c;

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
uniform vec3 uHairTint;
uniform float uHairTintStrength;
uniform vec4 uPointLightPosRad[8];
uniform vec4 uPointLightColInt[8];

out vec4 FragColor;

void main() {
    vec4 tex = texture(uSpriteTex, vUV);
    if (tex.a < 0.06) discard;

    // Decode sRGB sprite artwork to linear so it matches our PBR world + ACES filmic pass!
    vec3 baseLin = pow(clamp(tex.rgb, 0.001, 1.0), vec3(2.2));

    // Selective Hair Color customization in Character Creator (upper head crown region, preserving skin!)
    vec3 tintUse = uTint;
    if (uHairTintStrength > 0.01 && vUV.y < 0.24) {
        // Skin tends to have high R > G > B mid-saturation; hair crown sits in top 22% with distinct chroma/luma
        float headZone = 1.0 - smoothstep(0.14, 0.24, vUV.y);
        float isNotFaceCenter = smoothstep(0.04, 0.14, length(vec2((vUV.x - 0.5) * 1.4, vUV.y - 0.17)));
        float hairMask = headZone * clamp(isNotFaceCenter + (1.0 - smoothstep(0.06, 0.13, vUV.y)), 0.0, 1.0);
        float lum = dot(baseLin, vec3(0.299, 0.587, 0.114));
        vec3 recoloredHair = max(vec3(0.06), uHairTint) * (lum * 1.45 + 0.06);
        baseLin = mix(baseLin, recoloredHair, hairMask * uHairTintStrength);
        tintUse = mix(uTint, vec3(1.0), hairMask * 0.75);
    }

    vec3 col = baseLin * tintUse;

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
    waterMesh_       = MeshFactory::createWaterPlane(72);
    grassMesh_       = MeshFactory::createGrassField();
    bannerMesh_      = MeshFactory::createBannerCloth(0.95f, 3.4f, 8, 14);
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

    // High-resolution 20x24 subdivided sprite mesh for true skeletal stride, hair/cloth physics & leaf rustle!
    spriteQuadMesh_  = MeshFactory::createSubdividedSpriteGrid(20, 24);

    // Horizontal ground quad for soft slope-aligned contact shadows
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
    ok &= grassShader_.compile(GRASS_VERT_SRC, GRASS_FRAG_SRC, "grass");
    ok &= clothShader_.compile(CLOTH_VERT_SRC, CLOTH_FRAG_SRC, "cloth");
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

    // Update live world physics particles (footstep dust, falling leaves, forge smoke/embers, fountain mist)
    float dtPart = (lastParticleTime_ > 0.0f) ? clampf(state.worldTime - lastParticleTime_, 0.0f, 0.06f) : 0.016f;
    lastParticleTime_ = state.worldTime;
    updateWorldParticles(state, dtPart);

    // Terrain
    MaterialParams terrainMat;
    terrainMat.tex = MaterialTex::TerrainDetail;
    terrainMat.roughness = 0.86f;
    terrainMat.metallic = 0.04f;
    terrainMat.normalStrength = 0.85f;
    terrainMat.rimStrength = 0.05f;
    drawMesh(terrainMesh_, Mat4::identity(), terrainMat);

    renderSceneGeometry(state);

    // 2c. GPU-Instanced 3D Swaying Grass & Wildflowers (with Hero Boot Trample Physics!)
    renderGrassField(state);

    // 2d. Physics-Simulated Fluttering SOLDIER Banners (Watchtower & Arched Bridge!)
    renderClothBanners(state);

    // 2e. 4-Wave Gerstner Luminous River Water with Shoreline Foam & Caustics
    renderWater(state);

    // 2f. Ground Contact Shadows + Depth-Sorted Skeletal HD-2D FF7 Remake PBR Sprites!
    renderSpritesPass(state);

    // 2g. Additive/Alpha VFX, Spells, Sword Slashes, World Physics Particles & Lifestream Motes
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
    glDisable(GL_CULL_FACE);
    waterShader_.use();
    waterShader_.setMat4("uVP", vpMat_);
    waterShader_.setVec3("uCamPos", cam_.eyePos());
    waterShader_.setVec3("uSunDir", Vec3(0.55f, 0.52f, 0.65f).normalized());
    waterShader_.setVec3("uPlayerPos", state.player.pos);
    waterShader_.setFloat("uTime", state.worldTime);
    waterMesh_.draw();
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void Renderer::renderGrassField(const GameState& state) {
    if (!grassMesh_.valid()) return;
    glDisable(GL_CULL_FACE);
    grassShader_.use();
    grassShader_.setMat4("uVP", vpMat_);
    grassShader_.setVec3("uCamPos", cam_.eyePos());
    grassShader_.setVec3("uSunDir", Vec3(0.55f, 0.52f, 0.65f).normalized());
    grassShader_.setVec3("uPlayerPos", state.player.pos);
    grassShader_.setFloat("uTime", state.worldTime);
    grassMesh_.draw();
    glEnable(GL_CULL_FACE);
}

void Renderer::renderClothBanners(const GameState& state) {
    if (!bannerMesh_.valid()) return;
    glDisable(GL_CULL_FACE);
    clothShader_.use();
    clothShader_.setMat4("uVP", vpMat_);
    clothShader_.setVec3("uCamPos", cam_.eyePos());
    clothShader_.setFloat("uTime", state.worldTime);

    auto drawBanner = [&](const Vec3& pos, float yaw, float scale, float phase) {
        Mat4 m = Mat4::translate(pos) * Mat4::rotateY(yaw) * Mat4::scale(scale);
        clothShader_.setMat4("uModel", m);
        clothShader_.setFloat("uPhase", phase);
        bannerMesh_.draw();
    };

    // Twin SOLDIER banners fluttering from Aetherbrook Watchtower ramparts
    float wy = WorldTerrain::getHeight(14.0f, -9.5f);
    drawBanner({12.3f, wy + 7.2f, -6.9f}, 0.25f, 1.0f, 0.0f);
    drawBanner({15.7f, wy + 7.2f, -6.9f}, -0.25f, 1.0f, 1.8f);

    // Citadel Forge guild banner beside the warm hearth
    float fy = WorldTerrain::getHeight(-14.0f, -9.5f);
    drawBanner({-10.6f, fy + 4.3f, -6.7f}, 0.0f, 0.72f, 3.1f);

    // Bridge entrance pennants welcoming travelers across the Luminous River
    drawBanner({14.0f, 3.65f, 9.6f}, 0.0f, 0.65f, 0.9f);
    drawBanner({14.0f, 3.65f, 14.0f}, PI, 0.65f, 2.4f);

    glEnable(GL_CULL_FACE);
}

void Renderer::updateWorldParticles(const GameState& state, float dt) {
    auto nextF = [&]() -> float {
        particleRng_ = particleRng_ * 1664525u + 1013904223u;
        return float((particleRng_ >> 8) & 0xFFFFu) / 65535.0f;
    };

    // Integrate existing world physics particles (gravity, air drag, wind flutter)
    for (auto it = particles_.begin(); it != particles_.end(); ) {
        it->age += dt;
        if (it->age >= it->lifetime) {
            it = particles_.erase(it);
            continue;
        }
        it->vel.y -= it->gravity * dt;
        float damp = std::exp(-it->drag * dt);
        it->vel.x *= damp;
        it->vel.z *= damp;
        if (it->flutter > 0.0f) {
            it->vel.x += std::sin(state.worldTime * 3.8f + it->pos.y * 2.5f) * it->flutter * dt;
            it->vel.z += std::cos(state.worldTime * 3.1f + it->pos.x * 2.1f) * it->flutter * dt;
        }
        it->pos = it->pos + it->vel * dt;
        ++it;
    }

    if (particles_.size() > 160) return;

    // 1. Footstep Dust & Grass Sprays behind running Hero boots!
    if (!state.inCharacterCreator && state.player.speedNorm > 0.25f) {
        footstepTimer_ += dt * (1.0f + state.player.speedNorm * 2.2f);
        if (footstepTimer_ >= 0.26f) {
            footstepTimer_ = 0.0f;
            Vec3 p = state.player.pos;
            Biome b = WorldTerrain::getBiome(p.x, p.z);
            Vec3 dustCol = (b == Biome::MakoForest) ? Vec3(0.42f, 0.54f, 0.36f)
                         : (b == Biome::LuminousRiver ? Vec3(0.68f, 0.85f, 0.88f) : Vec3(0.56f, 0.58f, 0.64f));
            for (int i = 0; i < 2; ++i) {
                WorldParticle wp;
                wp.pos = p + Vec3((nextF() - 0.5f) * 0.45f, 0.08f, (nextF() - 0.5f) * 0.45f);
                wp.vel = Vec3(-state.player.vel.x * 0.22f + (nextF() - 0.5f) * 0.9f,
                              0.55f + nextF() * 0.65f,
                              -state.player.vel.z * 0.22f + (nextF() - 0.5f) * 0.9f);
                wp.color = dustCol;
                wp.size = 0.09f + nextF() * 0.06f;
                wp.lifetime = 0.55f + nextF() * 0.35f;
                wp.gravity = 1.4f;
                wp.drag = 2.4f;
                wp.additive = false;
                particles_.push_back(wp);
            }
        }
    }

    // 2. Ambient World Life: Forge Chimney Smoke & Embers, Fountain Mist, Falling Forest Leaves!
    ambientSpawnTimer_ += dt;
    if (ambientSpawnTimer_ >= 0.14f) {
        ambientSpawnTimer_ = 0.0f;

        // 2a. Rising Forge Chimney Smoke & Glowing Embers (-11.2, fy + 6.6, -7.8)
        float fy = WorldTerrain::getHeight(-14.0f, -9.5f);
        {
            WorldParticle sm;
            sm.pos = {-11.2f + (nextF() - 0.5f) * 0.35f, fy + 6.7f, -7.8f + (nextF() - 0.5f) * 0.35f};
            sm.vel = {0.55f + nextF() * 0.35f, 1.35f + nextF() * 0.55f, 0.28f + (nextF() - 0.5f) * 0.25f};
            sm.color = (nextF() > 0.72f) ? Vec3(1.0f, 0.52f, 0.16f) : Vec3(0.36f, 0.40f, 0.46f);
            sm.size = (sm.color.x > 0.8f) ? 0.08f : (0.24f + nextF() * 0.16f);
            sm.lifetime = 2.2f + nextF() * 1.1f;
            sm.gravity = -0.15f;
            sm.drag = 0.45f;
            sm.flutter = 0.7f;
            sm.additive = (sm.color.x > 0.8f);
            particles_.push_back(sm);
        }

        // 2b. Cid's Anvil & Campfire Rising Sparks
        if (nextF() > 0.45f) {
            bool anvil = nextF() > 0.5f;
            Vec3 origin = anvil ? Vec3(-10.5f, WorldTerrain::getHeight(-10.5f, -3.5f) + 1.05f, -3.5f)
                                : Vec3(9.5f, WorldTerrain::getHeight(9.5f, -3.5f) + 0.55f, -3.5f);
            WorldParticle sp;
            sp.pos = origin + Vec3((nextF() - 0.5f) * 0.3f, 0.0f, (nextF() - 0.5f) * 0.3f);
            sp.vel = {(nextF() - 0.5f) * 1.8f, 1.6f + nextF() * 1.5f, (nextF() - 0.5f) * 1.8f};
            sp.color = {1.0f, 0.68f, 0.18f};
            sp.size = 0.065f;
            sp.lifetime = 0.65f + nextF() * 0.45f;
            sp.gravity = anvil ? 4.2f : -0.4f;
            sp.drag = 0.8f;
            sp.additive = true;
            particles_.push_back(sp);
        }

        // 2c. Cascading Mako Fountain Mist & Spray around (0, 0)
        {
            float a = nextF() * TWO_PI;
            float r = 0.55f + nextF() * 1.25f;
            float by = WorldTerrain::getHeight(0.0f, 0.0f);
            WorldParticle mist;
            mist.pos = {std::cos(a) * r, by + 2.35f + nextF() * 1.2f, std::sin(a) * r};
            mist.vel = {std::cos(a) * (0.75f + nextF() * 0.5f), 0.7f + nextF() * 0.6f, std::sin(a) * (0.75f + nextF() * 0.5f)};
            mist.color = {0.22f, 0.98f, 0.90f};
            mist.size = 0.08f + nextF() * 0.06f;
            mist.lifetime = 1.15f + nextF() * 0.55f;
            mist.gravity = 2.6f;
            mist.drag = 0.5f;
            mist.additive = true;
            particles_.push_back(mist);
        }

        // 2d. Drifting Falling Forest Leaves & Golden/Mako Petals from nearby Trees!
        for (const auto& r : state.resources) {
            if (r.depleted) continue;
            if (r.type != ResourceType::OakTree && r.type != ResourceType::AetherWillow) continue;
            if (distXZ(r.pos, state.player.pos) > 22.0f) continue;
            if (nextF() > (r.shakeTimer > 0.0f ? 0.35f : 0.86f)) {
                WorldParticle lf;
                lf.pos = r.pos + Vec3((nextF() - 0.5f) * 3.6f, 2.8f + nextF() * 2.4f, (nextF() - 0.5f) * 3.6f);
                lf.vel = {0.55f + (nextF() - 0.5f) * 0.5f, -0.35f - nextF() * 0.35f, 0.25f + (nextF() - 0.5f) * 0.5f};
                if (r.type == ResourceType::AetherWillow) lf.color = {0.26f, 0.96f, 0.86f};
                else if (r.id % 3 == 0) lf.color = {0.96f, 0.58f, 0.20f}; // autumn dusk maple leaf!
                else lf.color = {0.36f, 0.68f, 0.24f};
                lf.size = 0.085f + nextF() * 0.045f;
                lf.lifetime = 2.6f + nextF() * 1.4f;
                lf.gravity = 0.22f;
                lf.drag = 0.95f;
                lf.flutter = 2.6f;
                lf.additive = (r.type == ResourceType::AetherWillow);
                particles_.push_back(lf);
                break;
            }
        }
    }
}

void Renderer::drawContactShadow(const Vec3& worldPos, float radiusX, float radiusZ, float opacity) {
    float gy = WorldTerrain::getWalkHeight(worldPos.x, worldPos.z);
    Vec3 n = (WorldTerrain::isOnBridge(worldPos.x, worldPos.z) || WorldTerrain::isOnPier(worldPos.x, worldPos.z))
                 ? Vec3{0.0f, 1.0f, 0.0f}
                 : WorldTerrain::getNormal(worldPos.x, worldPos.z).normalized();
    Vec3 right = cross({0.0f, 0.0f, 1.0f}, n).normalized();
    Vec3 fwd = cross(n, right).normalized();
    Vec3 center = {worldPos.x, gy + 0.065f, worldPos.z};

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
                             float swayAmt, float time, const SpriteAnimParams& anim) {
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

    spriteShader_.setInt("uAnimMode", anim.animMode);
    spriteShader_.setFloat("uStridePhase", anim.stridePhase);
    spriteShader_.setFloat("uSpeedNorm", anim.speedNorm);
    spriteShader_.setFloat("uAttackArc", anim.attackArc);
    spriteShader_.setFloat("uLeanRecoil", anim.leanRecoil);
    spriteShader_.setFloat("uHairWind", anim.hairWind);
    spriteShader_.setVec3("uHairTint", anim.hairTint);
    spriteShader_.setFloat("uHairTintStrength", anim.hairTintStrength);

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
        SpriteAnimParams anim;
    };

    Vec3 eye = cam_.eyePos();
    Vec3 camFwd = (cam_.target - eye);
    camFwd.y = 0.0f;
    camFwd = camFwd.normalized();
    Vec3 camRight = cross(camFwd, {0, 1, 0}).normalized();
    float t = state.worldTime;

    std::vector<SpriteDraw> list;
    list.reserve(72);

    auto push = [&](SpriteSlot slot, const Vec3& pos, float w, float h, bool flipX, float tiltZ,
                    const Vec3& tint, const Vec3& emissive, float sway, float shadowR, float shadowOp,
                    const SpriteAnimParams& anim) {
        if (!hasSprite(slot)) return;
        Vec3 d = pos - eye;
        list.push_back({slot, pos, w, h, flipX, tiltZ, tint, emissive, sway, shadowR, shadowOp, d.lengthSq(), anim});
    };

    // 1. Central Grand Mako Reactor Fountain Spire (rock-solid base + harmonic crystal energy pulse!)
    if (hasSprite(SpriteSlot::MakoSpire)) {
        float by = WorldTerrain::getHeight(0.0f, 0.0f);
        SpriteAnimParams spireAnim;
        spireAnim.animMode = 3;
        push(SpriteSlot::MakoSpire, {0.0f, by - 0.12f, 0.0f}, 7.8f, 7.8f, false, 0.0f,
             {1.0f, 1.0f, 1.0f}, {0.03f, 0.14f, 0.12f}, 0.0f, 3.3f, 0.45f, spireAnim);
    }

    // 2. Organic Wind-Rustling Trees (3 Unique Variants!) & Distinct Ore Crystal Clusters (3 Unique Variants!)
    for (const auto& r : state.resources) {
        if (r.depleted) continue;
        float chopWobble = r.shakeTimer > 0.0f ? std::sin(t * 46.0f) * (r.shakeTimer * 0.85f) : 0.0f;

        if (r.type == ResourceType::OakTree) {
            bool isBlossom = (r.id % 3 == 0) && hasSprite(SpriteSlot::TreeBlossom);
            SpriteSlot slot = isBlossom ? SpriteSlot::TreeBlossom : SpriteSlot::TreeOak;
            if (hasSprite(slot)) {
                SpriteAnimParams ta;
                ta.animMode = 2;
                ta.leanRecoil = chopWobble;
                float sz = (isBlossom ? 6.4f : 6.2f) * r.scale;
                push(slot, r.pos + Vec3(0, -0.10f, 0), sz, sz, (r.id % 2 == 0), 0.0f,
                     {1.0f, 1.0f, 1.0f}, isBlossom ? Vec3(0.06f, 0.02f, 0.0f) : Vec3(0, 0, 0),
                     0.24f, 2.25f * r.scale, 0.44f, ta);
            }
        } else if (r.type == ResourceType::AetherWillow && hasSprite(SpriteSlot::TreeWillow)) {
            SpriteAnimParams ta;
            ta.animMode = 2;
            ta.leanRecoil = chopWobble;
            float sz = 6.6f * r.scale;
            push(SpriteSlot::TreeWillow, r.pos + Vec3(0, -0.10f, 0), sz, sz, (r.id % 2 == 1), 0.0f,
                 {1.0f, 1.0f, 1.0f}, {0.04f, 0.18f, 0.16f}, 0.30f, 2.35f * r.scale, 0.42f, ta);
        } else if (r.type == ResourceType::IronVein || r.type == ResourceType::MithrilVein ||
                   r.type == ResourceType::MakoCrystalVein) {
            SpriteSlot oreSlot = SpriteSlot::MakoCrystal;
            Vec3 emis = {0.05f, 0.22f, 0.20f};
            if (r.type == ResourceType::IronVein && hasSprite(SpriteSlot::OreIron)) {
                oreSlot = SpriteSlot::OreIron;
                emis = {0.04f, 0.02f, 0.0f};
            } else if (r.type == ResourceType::MithrilVein && hasSprite(SpriteSlot::OreMithril)) {
                oreSlot = SpriteSlot::OreMithril;
                emis = {0.04f, 0.10f, 0.24f};
            }
            if (hasSprite(oreSlot)) {
                SpriteAnimParams oa;
                oa.animMode = 3;
                oa.leanRecoil = chopWobble * 0.5f;
                float sz = 2.4f * r.scale;
                push(oreSlot, r.pos + Vec3(0, -0.06f, 0), sz, sz, (r.id % 2 == 0), 0.0f,
                     {1.0f, 1.0f, 1.0f}, emis, 0.0f, 1.15f * r.scale, 0.48f, oa);
            }
        }
    }

    // 3. Three Completely Unique Citadel NPCs with Living Idle Motions (ZERO Clones!)
    for (const auto& npc : state.npcs) {
        SpriteSlot npcSlot = SpriteSlot::NpcWarden;
        if (npc.id == 2 && hasSprite(SpriteSlot::NpcCaptain)) npcSlot = SpriteSlot::NpcCaptain;
        else if (npc.id == 3 && hasSprite(SpriteSlot::NpcSage)) npcSlot = SpriteSlot::NpcSage;
        if (!hasSprite(npcSlot)) continue;

        SpriteAnimParams na;
        na.animMode = 0;
        na.stridePhase = t * 1.4f + float(npc.id) * 1.7f;
        na.speedNorm = 0.0f;
        na.hairWind = 0.28f + 0.14f * std::sin(t * 1.9f + float(npc.id));
        // Forge-Master Cid rhythmically works the forge; Elder Rowan channels Lifestream energy!
        if (npc.id == 1) {
            float cycle = std::fmod(t * 0.75f, 1.0f);
            na.attackArc = (cycle < 0.35f) ? (cycle / 0.35f) : 0.0f;
        } else if (npc.id == 3) {
            na.leanRecoil = std::sin(t * 1.4f) * 0.05f;
        }
        float npcSize = (npc.id == 2) ? 2.38f : 2.32f;
        push(npcSlot, npc.pos, npcSize, npcSize, false, 0.0f,
             {1.0f, 1.0f, 1.0f}, (npc.id == 3) ? Vec3(0.02f, 0.08f, 0.06f) : Vec3(0, 0, 0),
             0.0f, 0.68f, 0.48f, na);
    }

    // 4. Monsters & Ancient Mako Golem Boss (Skeletal Stride, Quadruped Gallop, Lunge & Knockback Physics!)
    for (const auto& e : state.enemies) {
        if (!e.alive) continue;
        SpriteSlot slot = SpriteSlot::EnemyScrapper;
        float sz = 2.38f;
        float shR = 0.85f;
        int mode = 0;
        if (e.kind == EnemyKind::GuardHound) { slot = SpriteSlot::EnemyHound; sz = 2.18f; shR = 0.95f; mode = 1; }
        else if (e.kind == EnemyKind::MakoSentinel) { slot = SpriteSlot::EnemySentinel; sz = 2.98f; shR = 1.05f; }
        else if (e.kind == EnemyKind::AncientMakoGolem) { slot = SpriteSlot::EnemyGolem; sz = 5.45f; shR = 2.15f; }
        if (!hasSprite(slot)) continue;

        Vec3 facing{std::sin(e.yaw), 0.0f, std::cos(e.yaw)};
        bool flip = dot(facing, camRight) < -0.15f;

        SpriteAnimParams ea;
        ea.animMode = mode;
        ea.stridePhase = e.animPhase;
        ea.speedNorm = e.speedNorm;
        ea.attackArc = (e.attackTimer > 0.0f) ? (1.0f - clampf(e.attackTimer / 0.48f, 0.0f, 1.0f)) : 0.0f;
        ea.leanRecoil = e.speedNorm * 0.14f - e.recoilSpring;
        ea.hairWind = 0.22f + e.speedNorm * 0.75f;

        float tilt = e.staggered ? (0.16f + std::sin(t * 14.0f) * 0.04f) : 0.0f;
        Vec3 tint = {1.0f, 1.0f, 1.0f};
        Vec3 emis = {0.0f, 0.0f, 0.0f};
        if (e.hitFlash > 0.0f) emis += Vec3(0.95f, 0.30f, 0.25f);
        if (e.staggered) emis += Vec3(0.42f, 0.24f, 0.04f);
        if (e.chillTimer > 0.0f) tint = {0.72f, 0.92f, 1.18f};
        if (e.isBoss) emis += Vec3(0.04f, 0.14f, 0.12f);

        // Grounded at e.pos (ZERO chess-piece vertical bounce — legs articulate inside the skeletal shader!)
        push(slot, e.pos, sz, sz, flip, tilt, tint, emis, 0.0f, shR, 0.54f, ea);
    }

    // 5. Customizable Hero Sprite (Real Articulated Stride, Flowing Hair/Coat Physics, Unique Hair Color!)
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
            float baseSz = state.inCharacterCreator ? 2.48f : 2.58f;

            Vec3 facing{std::sin(p.yaw), 0.0f, std::cos(p.yaw)};
            bool flip = state.inCharacterCreator ? false : (dot(facing, camRight) < -0.15f);

            SpriteAnimParams ha;
            ha.animMode = 0;
            ha.stridePhase = p.animPhase;
            ha.speedNorm = state.inCharacterCreator ? 0.0f : p.speedNorm;
            ha.attackArc = (p.swingTimer > 0.0f) ? (1.0f - clampf(p.swingTimer / 0.45f, 0.0f, 1.0f)) : 0.0f;
            ha.leanRecoil = state.inCharacterCreator ? 0.0f : (p.leanSpring - p.recoilSpring);
            ha.hairWind = state.inCharacterCreator
                              ? (0.35f + 0.15f * std::sin(t * 2.1f))
                              : (0.25f + p.speedNorm * 0.95f + 0.12f * std::sin(t * 2.4f));

            // Real selective Hair Color re-tinting on the HD hero!
            Vec3 hairCol = GameState::getHairColor(p.profile.hairColorIdx);
            ha.hairTint = hairCol;
            ha.hairTintStrength = (p.profile.hairColorIdx == 0 && wc == WeaponClass::BusterSword) ? 0.0f : 0.72f;

            Vec3 accent = GameState::getOutfitAccent(p.profile.outfitIdx);
            Vec3 outfitTint = (p.profile.outfitIdx == 0)
                ? Vec3(1.0f, 1.0f, 1.0f)
                : lerp(Vec3(1.0f, 1.0f, 1.0f), accent * 0.55f + Vec3(0.58f), 0.36f);
            Vec3 emis = p.hitFlash > 0.0f ? Vec3(0.9f, 0.22f, 0.20f) : Vec3(0.0f);
            if (p.equippedArmor == ItemId::MakoAegisArmor) emis += Vec3(0.04f, 0.14f, 0.16f);

            // Grounded solidly at p.pos (ZERO artificial vertical hopping!)
            push(slot, p.pos, baseSz * buildW, baseSz * buildH, flip, 0.0f,
                 outfitTint, emis, 0.0f, 0.80f * buildW, 0.56f, ha);
        }
    }

    // Pass A: Soft Slope-Aligned Ground Contact Shadows
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    shadowBlobShader_.use();
    shadowBlobShader_.setMat4("uVP", vpMat_);
    for (const auto& s : list) {
        drawContactShadow(s.pos, s.shadowR, s.shadowR * 0.78f, s.shadowOp);
    }

    // Pass B: Sort back-to-front by camera distance and draw with Skeletal Deformation + 3D PBR Lighting!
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
        drawPbrSprite(s.slot, s.pos, s.w, s.h, s.flipX, s.tiltZ, s.tint, s.emissive, s.sway, t, s.anim);
    }

    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void Renderer::renderSceneGeometry(const GameState& state) {
    renderCitadelStructures(state);
    renderBridgeAndPier(state);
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
// High-Definition Animated World Architecture (Spinning Turbines, Swinging Signs & Lanterns!)
// ============================================================================

void Renderer::renderCitadelStructures(const GameState& state) {
    float t = state.worldTime;

    MaterialParams stone{MaterialTex::CobbleStone, {0.78f, 0.82f, 0.88f}, {0,0,0}, 0.14f, 0.76f, 2.2f, 0.95f, 0.14f};
    MaterialParams darkStone{MaterialTex::CobbleStone, {0.42f, 0.46f, 0.54f}, {0,0,0}, 0.22f, 0.74f, 2.0f, 1.0f, 0.18f};
    MaterialParams steel{MaterialTex::ReactorSteel, {0.68f, 0.74f, 0.82f}, {0,0,0}, 0.86f, 0.30f, 1.5f, 1.0f, 0.28f};
    MaterialParams brass{MaterialTex::ReactorSteel, {0.86f, 0.70f, 0.36f}, {0.06f, 0.04f, 0.01f}, 0.88f, 0.26f, 1.2f, 0.8f, 0.35f};
    MaterialParams timber{MaterialTex::TimberPlaster, {0.92f, 0.88f, 0.82f}, {0,0,0}, 0.05f, 0.78f, 2.2f, 0.85f, 0.08f};
    MaterialParams darkBeam{MaterialTex::OrganicBark, {0.34f, 0.23f, 0.16f}, {0,0,0}, 0.06f, 0.84f, 2.0f, 0.95f, 0.08f};
    MaterialParams roof{MaterialTex::CobbleStone, {0.18f, 0.24f, 0.34f}, {0,0,0}, 0.26f, 0.54f, 3.0f, 0.85f, 0.20f};
    MaterialParams makoGlow{MaterialTex::MakoCrystal, {0.25f, 1.0f, 0.88f}, {0.28f, 1.35f, 1.15f}, 0.2f, 0.2f, 1.0f, 0.6f, 0.5f};
    MaterialParams warmWindow{MaterialTex::White, {1.0f, 0.78f, 0.40f}, {1.25f, 0.76f, 0.24f}, 0.0f, 0.25f, 1.0f, 0.0f, 0.2f};

    // 1. CENTRAL MAKO REACTOR FOUNTAIN — Animated Orbiting Lifestream Rings around HD Spire!
    {
        float baseY = WorldTerrain::getHeight(0.0f, 0.0f);
        // Always draw subtle orbiting Lifestream energy rings & fountain basin rim glow!
        drawMesh(ringMesh_, Mat4::translate({0, baseY + 0.10f, 0}) * Mat4::rotateY(t * 0.45f) * Mat4::scale({3.95f, 1.0f, 3.95f}), makoGlow);
        drawMesh(torusMesh_, Mat4::translate({0, baseY + 5.45f + std::sin(t * 2.0f) * 0.14f, 0})
                             * Mat4::rotateY(t * 0.85f) * Mat4::rotateX(0.32f) * Mat4::scale(1.48f), brass);
        drawMesh(torusMesh_, Mat4::translate({0, baseY + 5.45f, 0})
                             * Mat4::rotateY(-t * 1.25f) * Mat4::rotateZ(0.42f) * Mat4::scale(1.12f), makoGlow);

        if (!hasSprite(SpriteSlot::MakoSpire)) {
            drawMesh(cylMesh_, Mat4::translate({0, baseY + 0.35f, 0}) * Mat4::scale({5.2f, 0.7f, 5.2f}), stone);
            drawMesh(cylMesh_, Mat4::translate({0, baseY + 0.72f, 0}) * Mat4::scale({4.3f, 0.18f, 4.3f}), makoGlow);
            drawMesh(cylMesh_, Mat4::translate({0, baseY + 2.6f, 0}) * Mat4::scale({1.7f, 3.8f, 1.7f}), steel);
            Mat4 coreM = Mat4::translate({0, baseY + 5.15f + std::sin(t * 2.1f) * 0.22f, 0})
                       * Mat4::rotateY(t * 0.9f) * Mat4::scale({1.35f, 1.65f, 1.35f});
            drawMesh(crystalMesh_, coreM, makoGlow);
        }
    }

    // 2. CID'S HIGH-DEFINITION ANIMATED MAKO FORGE (-14, -9.5)
    //    Includes stone foundation plinth, timber framing beams, warm mullioned windows,
    //    pitched gable roof, spinning Mako-iron gear turbine, and wind-swinging Forge Sign!
    {
        float fy = WorldTerrain::getHeight(-14.0f, -9.5f);
        // Tiered stone foundation + corner masonry quoins
        drawMesh(boxMesh_, Mat4::translate({-14.0f, fy + 0.35f, -9.5f}) * Mat4::scale({6.7f, 0.7f, 5.7f}), darkStone);
        drawMesh(boxMesh_, Mat4::translate({-14.0f, fy + 1.45f, -9.5f}) * Mat4::scale({6.1f, 2.1f, 5.1f}), stone);
        // Timber-framed upper story with overhanging jetty
        drawMesh(boxMesh_, Mat4::translate({-14.0f, fy + 3.45f, -9.5f}) * Mat4::scale({6.55f, 2.0f, 5.55f}), timber);
        // Dark carved corner timber posts & crossbeams
        const float cx[2] = {-17.25f, -10.75f};
        const float cz[2] = {-12.25f, -6.75f};
        for (int ix = 0; ix < 2; ++ix) {
            for (int iz = 0; iz < 2; ++iz) {
                drawMesh(boxMesh_, Mat4::translate({cx[ix], fy + 2.4f, cz[iz]}) * Mat4::scale({0.34f, 4.4f, 0.34f}), darkBeam);
            }
        }
        drawMesh(boxMesh_, Mat4::translate({-14.0f, fy + 2.5f, -6.72f}) * Mat4::scale({6.7f, 0.24f, 0.24f}), darkBeam);
        drawMesh(boxMesh_, Mat4::translate({-14.0f, fy + 4.45f, -6.72f}) * Mat4::scale({6.8f, 0.26f, 0.26f}), darkBeam);

        // Warm glowing mullioned windows on front upper story
        for (float wx : {-15.4f, -12.6f}) {
            drawMesh(boxMesh_, Mat4::translate({wx, fy + 3.45f, -6.70f}) * Mat4::scale({1.15f, 1.05f, 0.14f}), darkBeam);
            drawMesh(boxMesh_, Mat4::translate({wx, fy + 3.45f, -6.66f}) * Mat4::scale({0.88f, 0.80f, 0.10f}), warmWindow);
        }

        // Pitched shingled dual-slope gabled roof + ridge beam + steel dormer vents
        drawMesh(boxMesh_, Mat4::translate({-14.0f, fy + 5.25f, -11.0f}) * Mat4::rotateX(-0.56f) * Mat4::scale({7.3f, 0.26f, 4.1f}), roof);
        drawMesh(boxMesh_, Mat4::translate({-14.0f, fy + 5.25f,  -8.0f}) * Mat4::rotateX( 0.56f) * Mat4::scale({7.3f, 0.26f, 4.1f}), roof);
        drawMesh(boxMesh_, Mat4::translate({-14.0f, fy + 6.32f,  -9.5f}) * Mat4::scale({7.45f, 0.34f, 0.36f}), darkBeam);

        // Tall riveted stone & steel chimney stack (smoke & embers rise from top!)
        drawMesh(boxMesh_, Mat4::translate({-11.2f, fy + 3.2f, -7.8f}) * Mat4::scale({1.15f, 6.4f, 1.15f}), darkStone);
        drawMesh(cylMesh_, Mat4::translate({-11.2f, fy + 6.5f, -7.8f}) * Mat4::scale({0.90f, 0.85f, 0.90f}), steel);
        drawMesh(torusMesh_, Mat4::translate({-11.2f, fy + 6.7f, -7.8f}) * Mat4::scale({0.58f, 0.58f, 0.58f}), brass);

        // Roaring flickering Forge Hearth arch
        float firePulse = 0.85f + 0.22f * std::sin(t * 13.0f);
        drawMesh(boxMesh_, Mat4::translate({-13.6f, fy + 1.10f, -6.88f}) * Mat4::scale({2.15f, 1.75f, 0.36f}), steel);
        MaterialParams furnaceGlow{MaterialTex::MakoCrystal, {1.0f, 0.44f, 0.12f},
                                   {1.7f * firePulse, 0.62f * firePulse, 0.14f}, 0.0f, 0.35f, 1.0f, 0.4f, 0.0f};
        drawMesh(boxMesh_, Mat4::translate({-13.6f, fy + 0.98f, -6.78f}) * Mat4::scale({1.45f, 1.25f, 0.24f}), furnaceGlow);

        // ANIMATED SPINNING MAKO-IRON TURBINE WHEEL mounted on Forge East Wall!
        Mat4 wheelRoot = Mat4::translate({-10.65f, fy + 2.05f, -9.5f}) * Mat4::rotateX(t * 1.45f);
        drawMesh(torusMesh_, wheelRoot * Mat4::rotateY(PI * 0.5f) * Mat4::scale(1.45f), steel);
        drawMesh(cylMesh_,   wheelRoot * Mat4::rotateZ(PI * 0.5f) * Mat4::scale({0.55f, 0.45f, 0.55f}), brass);
        for (int i = 0; i < 6; ++i) {
            float a = float(i) * (PI / 3.0f);
            drawMesh(boxMesh_, wheelRoot * Mat4::rotateX(a) * Mat4::scale({0.18f, 2.9f, 0.22f}), darkBeam);
        }
        drawMesh(sphereMesh_, Mat4::translate({-10.50f, fy + 2.05f, -9.5f}) * Mat4::scale(0.42f), makoGlow);

        // PENDULUM WIND-SWINGING HANGING FORGE SIGN outside front porch!
        float signSwing = std::sin(t * 2.2f) * 0.16f + std::sin(t * 4.7f) * 0.04f;
        Mat4 bracket = Mat4::translate({-11.2f, fy + 2.95f, -6.3f});
        drawMesh(boxMesh_, bracket * Mat4::scale({0.10f, 0.10f, 1.15f}), steel);
        Mat4 signM = bracket * Mat4::translate({0.0f, -0.05f, 0.45f}) * Mat4::rotateX(signSwing);
        drawMesh(boxMesh_, signM * Mat4::translate({0.0f, -0.45f, 0.0f}) * Mat4::scale({0.95f, 0.62f, 0.10f}), darkBeam);
        drawMesh(boxMesh_, signM * Mat4::translate({0.0f, -0.45f, 0.0f}) * Mat4::scale({0.78f, 0.44f, 0.13f}), brass);
    }

    // 3. AETHERBROOK HIGH-DEFINITION WATCHTOWER (14, -9.5)
    //    Includes 4 stone buttresses, crenellated battlements, glowing arched windows,
    //    and a continuously rotating arcane brass/Mako beacon gyroscope at the spire!
    {
        float wy = WorldTerrain::getHeight(14.0f, -9.5f);
        // Tapered stone keep + 4 corner masonry buttresses
        drawMesh(cylMesh_, Mat4::translate({14.0f, wy + 3.6f, -9.5f}) * Mat4::scale({4.4f, 7.2f, 4.4f}), stone);
        for (int i = 0; i < 4; ++i) {
            float a = float(i) * PI * 0.5f + PI * 0.25f;
            Vec3 bp = {14.0f + std::cos(a) * 2.25f, wy + 2.4f, -9.5f + std::sin(a) * 2.25f};
            drawMesh(boxMesh_, Mat4::translate(bp) * Mat4::rotateY(-a) * Mat4::scale({0.95f, 4.8f, 0.85f}), darkStone);
        }
        // Glowing arched watchtower windows
        for (float h : {2.6f, 5.1f}) {
            drawMesh(boxMesh_, Mat4::translate({14.0f, wy + h, -7.26f}) * Mat4::scale({0.72f, 1.25f, 0.18f}), darkStone);
            drawMesh(boxMesh_, Mat4::translate({14.0f, wy + h, -7.20f}) * Mat4::scale({0.46f, 0.96f, 0.14f}), warmWindow);
        }
        // Overhanging battlement deck + 8 crenellated stone merlons
        drawMesh(cylMesh_, Mat4::translate({14.0f, wy + 7.35f, -9.5f}) * Mat4::scale({5.4f, 0.85f, 5.4f}), darkStone);
        for (int i = 0; i < 8; ++i) {
            float a = float(i) / 8.0f * TWO_PI;
            Vec3 mp = {14.0f + std::cos(a) * 2.52f, wy + 8.1f, -9.5f + std::sin(a) * 2.52f};
            drawMesh(boxMesh_, Mat4::translate(mp) * Mat4::rotateY(-a) * Mat4::scale({0.62f, 0.85f, 0.92f}), stone);
        }
        // Steep gothic slate spire
        drawMesh(coneMesh_, Mat4::translate({14.0f, wy + 9.65f, -9.5f}) * Mat4::scale({4.6f, 3.3f, 4.6f}), roof);

        // ANIMATED ROTATING MAKO BEACON GYROSCOPE & RADAR VANES atop the Watchtower!
        Vec3 spireTop = {14.0f, wy + 11.75f, -9.5f};
        drawMesh(sphereMesh_, Mat4::translate(spireTop) * Mat4::scale(0.68f), makoGlow);
        drawMesh(torusMesh_, Mat4::translate(spireTop) * Mat4::rotateY(t * 1.15f) * Mat4::rotateX(0.45f) * Mat4::scale(1.35f), brass);
        drawMesh(torusMesh_, Mat4::translate(spireTop) * Mat4::rotateY(-t * 1.65f) * Mat4::rotateZ(0.55f) * Mat4::scale(0.95f), makoGlow);
    }

    // 4. ORNATE MIDGAR-VICTORIAN MAKO STREET LANTERNS (with Wind-Swinging Pendulum Cages!)
    const Vec2 lanterns[] = {
        {-5.2f, 6.5f}, {5.2f, 6.5f}, {-5.2f, -6.5f}, {5.2f, -6.5f},
        {-11.5f, 2.5f}, {11.5f, 2.5f}, {-3.8f, -18.0f}, {3.8f, -18.0f}
    };
    for (int i = 0; i < 8; ++i) {
        auto l = lanterns[i];
        float ly = WorldTerrain::getHeight(l.x, l.y);
        float faceIn = std::atan2(-l.x, -l.y) - PI * 0.5f;
        Mat4 lm = Mat4::translate({l.x, ly, l.y}) * Mat4::rotateY(faceIn);
        drawMesh(lanternMesh_, lm, steel);

        // Hanging glass Mako orb swings gently like a wind pendulum!
        float swing = std::sin(t * 2.3f + float(i) * 1.1f) * 0.14f;
        Mat4 cage = lm * Mat4::translate({0.52f, 3.48f, 0.0f}) * Mat4::rotateZ(swing);
        drawMesh(cylMesh_,    cage * Mat4::translate({0.0f, -0.14f, 0.0f}) * Mat4::scale({0.06f, 0.24f, 0.06f}), steel);
        drawMesh(sphereMesh_, cage * Mat4::translate({0.0f, -0.32f, 0.0f}) * Mat4::scale(0.35f), makoGlow);
    }
}

void Renderer::renderBridgeAndPier(const GameState& state) {
    float t = state.worldTime;
    MaterialParams stone{MaterialTex::CobbleStone, {0.72f, 0.76f, 0.82f}, {0,0,0}, 0.16f, 0.78f, 2.0f, 0.95f, 0.16f};
    MaterialParams steel{MaterialTex::ReactorSteel, {0.56f, 0.62f, 0.70f}, {0,0,0}, 0.88f, 0.28f, 1.5f, 1.0f, 0.30f};
    MaterialParams brass{MaterialTex::ReactorSteel, {0.86f, 0.70f, 0.36f}, {0.05f, 0.03f, 0.0f}, 0.88f, 0.26f, 1.2f, 0.8f, 0.35f};
    MaterialParams woodPlank{MaterialTex::OrganicBark, {0.48f, 0.34f, 0.22f}, {0,0,0}, 0.05f, 0.84f, 2.2f, 0.95f, 0.10f};
    MaterialParams woodDark{MaterialTex::OrganicBark, {0.32f, 0.21f, 0.14f}, {0,0,0}, 0.06f, 0.88f, 2.0f, 0.95f, 0.08f};
    MaterialParams makoGlow{MaterialTex::MakoCrystal, {0.25f, 1.0f, 0.88f}, {0.28f, 1.35f, 1.15f}, 0.2f, 0.2f, 1.0f, 0.6f, 0.5f};

    // 1. GRAND ARCHED MIDGAR-MEDIEVAL BRIDGE spanning the Luminous River (x: 13.5..36.5, z: 9.6..14.0)
    const float bx0 = 13.5f, bx1 = 36.5f, bzCenter = 11.8f;
    const int plankCount = 26;
    for (int i = 0; i < plankCount; ++i) {
        float u = (float(i) + 0.5f) / float(plankCount);
        float px = lerpf(bx0, bx1, u);
        float arch = std::sin(u * PI);
        float py = 0.28f + arch * 1.48f;
        float slope = std::cos(u * PI) * (1.48f * PI / (bx1 - bx0));
        float tilt = std::atan(slope);

        // Raised individual weathered timber deck planks
        Mat4 pm = Mat4::translate({px, py - 0.08f, bzCenter}) * Mat4::rotateZ(tilt);
        drawMesh(boxMesh_, pm * Mat4::scale({0.78f, 0.16f, 4.35f}), (i % 2 == 0) ? woodPlank : woodDark);

        // Twin steel arch stringer girders underneath deck
        drawMesh(boxMesh_, pm * Mat4::translate({0.0f, -0.22f, -1.95f}) * Mat4::scale({0.95f, 0.28f, 0.24f}), steel);
        drawMesh(boxMesh_, pm * Mat4::translate({0.0f, -0.22f,  1.95f}) * Mat4::scale({0.95f, 0.28f, 0.24f}), steel);

        // Riveted iron railing handrails following the arch curve
        drawMesh(boxMesh_, pm * Mat4::translate({0.0f, 0.95f, -2.05f}) * Mat4::scale({0.95f, 0.12f, 0.14f}), steel);
        drawMesh(boxMesh_, pm * Mat4::translate({0.0f, 0.95f,  2.05f}) * Mat4::scale({0.95f, 0.12f, 0.14f}), steel);
        drawMesh(boxMesh_, pm * Mat4::translate({0.0f, 0.48f, -2.05f}) * Mat4::scale({0.95f, 0.08f, 0.10f}), brass);
        drawMesh(boxMesh_, pm * Mat4::translate({0.0f, 0.48f,  2.05f}) * Mat4::scale({0.95f, 0.08f, 0.10f}), brass);
    }

    // 5 Heavy Stone Arch Piers & Steel Suspension Pylons with Swinging Bridge Lanterns!
    const float pierUs[5] = {0.02f, 0.26f, 0.50f, 0.74f, 0.98f};
    for (int i = 0; i < 5; ++i) {
        float u = pierUs[i];
        float px = lerpf(bx0, bx1, u);
        float py = 0.28f + std::sin(u * PI) * 1.48f;
        bool isTower = (i == 0 || i == 2 || i == 4);

        // Submerged stone support piers reaching down into the riverbed
        drawMesh(boxMesh_, Mat4::translate({px, py - 1.45f, bzCenter - 1.95f}) * Mat4::scale({1.05f, 2.9f, 0.95f}), stone);
        drawMesh(boxMesh_, Mat4::translate({px, py - 1.45f, bzCenter + 1.95f}) * Mat4::scale({1.05f, 2.9f, 0.95f}), stone);

        // Vertical steel railing posts & ornate bridge lamps
        float postH = isTower ? 3.2f : 1.35f;
        for (float side : {-2.05f, 2.05f}) {
            drawMesh(cylMesh_, Mat4::translate({px, py + postH * 0.5f, bzCenter + side}) * Mat4::scale({0.26f, postH, 0.26f}), steel);
            if (isTower) {
                // Overhead cross-arch brace + wind-swinging Mako bridge lantern!
                float swing = std::sin(t * 2.5f + float(i) * 1.4f + side) * 0.16f;
                Mat4 lampAnchor = Mat4::translate({px, py + postH - 0.15f, bzCenter + side * 0.82f}) * Mat4::rotateZ(swing);
                drawMesh(cylMesh_, lampAnchor * Mat4::translate({0, -0.18f, 0}) * Mat4::scale({0.06f, 0.32f, 0.06f}), brass);
                drawMesh(sphereMesh_, lampAnchor * Mat4::translate({0, -0.40f, 0}) * Mat4::scale(0.34f), makoGlow);
            }
        }
        if (isTower) {
            drawMesh(boxMesh_, Mat4::translate({px, py + postH, bzCenter}) * Mat4::scale({0.28f, 0.26f, 4.35f}), steel);
            drawMesh(crystalMesh_, Mat4::translate({px, py + postH + 0.45f, bzCenter}) * Mat4::scale(0.32f), makoGlow);
        }
    }

    // 2. HIGH-DEFINITION LUMINOUS RIVER FISHING PIER (individual planks, bollards, swaying lamp!)
    float pierY = WorldTerrain::WATER_LEVEL + 0.42f;
    for (int i = 0; i < 16; ++i) {
        float px = 14.8f + float(i) * 0.74f;
        drawMesh(boxMesh_, Mat4::translate({px, pierY, 19.5f}) * Mat4::scale({0.66f, 0.18f, 4.3f}), (i % 2 == 0) ? woodPlank : woodDark);
    }
    drawMesh(boxMesh_, Mat4::translate({20.5f, pierY - 0.16f, 17.75f}) * Mat4::scale({12.2f, 0.20f, 0.24f}), woodDark);
    drawMesh(boxMesh_, Mat4::translate({20.5f, pierY - 0.16f, 21.25f}) * Mat4::scale({12.2f, 0.20f, 0.24f}), woodDark);
    for (float px = 15.2f; px <= 26.2f; px += 2.75f) {
        drawMesh(cylMesh_, Mat4::translate({px, pierY - 0.55f, 17.55f}) * Mat4::scale({0.34f, 2.35f, 0.34f}), woodDark);
        drawMesh(cylMesh_, Mat4::translate({px, pierY - 0.55f, 21.45f}) * Mat4::scale({0.34f, 2.35f, 0.34f}), woodDark);
        // Iron mooring rings at top of pier bollards
        drawMesh(torusMesh_, Mat4::translate({px, pierY + 0.48f, 17.55f}) * Mat4::scale(0.18f), steel);
        drawMesh(torusMesh_, Mat4::translate({px, pierY + 0.48f, 21.45f}) * Mat4::scale(0.18f), steel);
    }
    Mat4 pierLamp = Mat4::translate({26.0f, pierY, 17.55f});
    drawMesh(lanternMesh_, pierLamp * Mat4::scale(0.88f), steel);
    float pierSwing = std::sin(t * 2.6f) * 0.15f;
    drawMesh(sphereMesh_, pierLamp * Mat4::translate({0.44f, 2.95f, 0.0f}) * Mat4::rotateZ(pierSwing) * Mat4::translate({0, -0.22f, 0}) * Mat4::scale(0.32f), makoGlow);

    // 3. BUOYANT WOODEN FISHING SKIFF BOAT pitching & rolling smoothly on the live river waves!
    {
        float boatX = 28.4f, boatZ = 22.8f;
        float waveHeave = std::sin(t * 1.9f + 0.8f) * 0.10f + std::cos(t * 2.7f) * 0.04f;
        float wavePitch = std::cos(t * 1.9f + 0.8f) * 0.08f;
        float waveRoll  = std::sin(t * 2.3f + 0.3f) * 0.11f;
        Mat4 boat = Mat4::translate({boatX, WorldTerrain::WATER_LEVEL + 0.14f + waveHeave, boatZ})
                  * Mat4::rotateY(0.55f + std::sin(t * 0.7f) * 0.06f)
                  * Mat4::rotateX(wavePitch)
                  * Mat4::rotateZ(waveRoll);
        // Sculpted bottom hull + pointed bow & stern prow + raised wooden gunwales
        drawMesh(boxMesh_, boat * Mat4::translate({0.0f, 0.02f, 0.0f}) * Mat4::scale({2.4f, 0.18f, 1.12f}), woodDark);
        drawMesh(boxMesh_, boat * Mat4::translate({0.0f, 0.28f, -0.58f}) * Mat4::rotateX(-0.22f) * Mat4::scale({2.6f, 0.42f, 0.12f}), woodPlank);
        drawMesh(boxMesh_, boat * Mat4::translate({0.0f, 0.28f,  0.58f}) * Mat4::rotateX( 0.22f) * Mat4::scale({2.6f, 0.42f, 0.12f}), woodPlank);
        drawMesh(coneMesh_, boat * Mat4::translate({1.62f, 0.24f, 0.0f}) * Mat4::rotateZ(-PI * 0.5f) * Mat4::scale({1.15f, 1.05f, 1.25f}), woodDark);
        drawMesh(coneMesh_, boat * Mat4::translate({-1.52f, 0.22f, 0.0f}) * Mat4::rotateZ( PI * 0.5f) * Mat4::scale({1.10f, 0.85f, 1.20f}), woodDark);
        // Wooden rowing benches + upright brass bow lantern post
        drawMesh(boxMesh_, boat * Mat4::translate({-0.42f, 0.34f, 0.0f}) * Mat4::scale({0.32f, 0.08f, 1.15f}), woodPlank);
        drawMesh(boxMesh_, boat * Mat4::translate({ 0.45f, 0.34f, 0.0f}) * Mat4::scale({0.32f, 0.08f, 1.15f}), woodPlank);
        drawMesh(cylMesh_, boat * Mat4::translate({1.35f, 0.62f, 0.0f}) * Mat4::scale({0.07f, 0.72f, 0.07f}), steel);
        drawMesh(sphereMesh_, boat * Mat4::translate({1.35f, 1.02f, 0.0f}) * Mat4::scale(0.24f), makoGlow);
    }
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

    SpriteSlot npcSlot = SpriteSlot::NpcWarden;
    if (npc.id == 2 && hasSprite(SpriteSlot::NpcCaptain)) npcSlot = SpriteSlot::NpcCaptain;
    else if (npc.id == 3 && hasSprite(SpriteSlot::NpcSage)) npcSlot = SpriteSlot::NpcSage;

    if (!hasSprite(npcSlot)) {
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

    float markerY = hasSprite(npcSlot) ? 2.58f : 2.25f;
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
// Dramatic 3D Spell VFX, Slash Trails, Physics Particles & Lifestream Motes
// ============================================================================

void Renderer::renderVfxAndMotes(const GameState& state) {
    glEnable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    vfxShader_.use();
    vfxShader_.setMat4("uVP", vpMat_);

    // 0. Alpha-blended Physics Particles (Footstep Dust, Chimney Smoke, Falling Leaves!)
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    for (const auto& pt : particles_) {
        if (pt.additive) continue;
        float k = clampf(pt.age / std::max(0.01f, pt.lifetime), 0.0f, 1.0f);
        float alpha = std::sin(k * PI) * 0.72f;
        float sc = pt.size * (pt.gravity < 0.0f ? (0.85f + k * 1.35f) : (1.0f - k * 0.35f));
        vfxShader_.setMat4("uModel", Mat4::translate(pt.pos) * Mat4::scale(sc));
        vfxShader_.setVec4("uColorAlpha", {pt.color.x, pt.color.y, pt.color.z, alpha});
        sphereMesh_.draw();
    }

    // Switch to Additive Glow for Spells, Embers, Fountain Mist, Lock-on Rings & Lifestream Motes
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);

    for (const auto& pt : particles_) {
        if (!pt.additive) continue;
        float k = clampf(pt.age / std::max(0.01f, pt.lifetime), 0.0f, 1.0f);
        float alpha = std::sin(k * PI) * 0.85f;
        float sc = pt.size * (1.0f - k * 0.45f);
        vfxShader_.setMat4("uModel", Mat4::translate(pt.pos) * Mat4::scale(sc));
        vfxShader_.setVec4("uColorAlpha", {pt.color.x, pt.color.y, pt.color.z, alpha});
        sphereMesh_.draw();
    }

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
