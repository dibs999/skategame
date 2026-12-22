// High-Performance PBR Renderer implementation:
// - Quality-tiered Hardware sampler2DShadow CSM (Off / 512 / 1024 / 1024+512 / 2048+1024)
// - Separate Opaque & Alpha-Cutout depth passes (Hi-Z fast path)
// - Cook-Torrance GGX + fast coastal IBL + dynamic nearest-8 floodlights
// - Dynamic-first & front-to-back/material-sorted opaque geometry + GL state caching
// - Early-Z post-opaque Rayleigh/Mie sky w/ pre-baked 256x256 tileable Cloud LUT
// - Quality-tiered California Pacific Ocean (scrolling normal maps)
// - Zero-depth-RBO 5-tap Karis Dual-Kawase HDR bloom
// - Fused single-pass Post-FX + inline HDR-luma FXAA directly to native Default FB (zero m_postFbo!)
#include "renderer.h"
#include "shaders.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace {

inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

Mesh buildUnitSkyCube() {
    static const float P[24][3] = {
        { 1,-1,-1},{ 1,-1, 1},{ 1, 1, 1},{ 1, 1,-1},
        {-1,-1, 1},{-1,-1,-1},{-1, 1,-1},{-1, 1, 1},
        {-1, 1,-1},{ 1, 1,-1},{ 1, 1, 1},{-1, 1, 1},
        {-1,-1, 1},{ 1,-1, 1},{ 1,-1,-1},{-1,-1,-1},
        { 1,-1, 1},{-1,-1, 1},{-1, 1, 1},{ 1, 1, 1},
        {-1,-1,-1},{ 1,-1,-1},{ 1, 1,-1},{-1, 1,-1}
    };
    std::vector<Vertex> verts;
    std::vector<unsigned> idx;
    verts.reserve(24);
    idx.reserve(36);
    for (int f = 0; f < 6; f++) {
        unsigned base = (unsigned)verts.size();
        for (int k = 0; k < 4; k++) {
            Vertex v;
            v.pos = {P[f * 4 + k][0], P[f * 4 + k][1], P[f * 4 + k][2]};
            v.norm = v.pos.normalized();
            verts.push_back(v);
        }
        idx.push_back(base + 0); idx.push_back(base + 1); idx.push_back(base + 2);
        idx.push_back(base + 0); idx.push_back(base + 2); idx.push_back(base + 3);
    }
    Mesh m;
    m.upload(verts, idx);
    return m;
}

Mesh buildContactShadowQuad() {
    std::vector<Vertex> verts(4);
    verts[0].pos = {-0.5f, 0.0f, -0.5f}; verts[0].norm = {0, 1, 0}; verts[0].uv = {0, 0};
    verts[1].pos = { 0.5f, 0.0f, -0.5f}; verts[1].norm = {0, 1, 0}; verts[1].uv = {1, 0};
    verts[2].pos = { 0.5f, 0.0f,  0.5f}; verts[2].norm = {0, 1, 0}; verts[2].uv = {1, 1};
    verts[3].pos = {-0.5f, 0.0f,  0.5f}; verts[3].norm = {0, 1, 0}; verts[3].uv = {0, 1};
    std::vector<unsigned> idx = {0, 2, 1, 0, 3, 2};
    Mesh m;
    m.upload(verts, idx);
    return m;
}

GLuint makeSolid1x1(unsigned char r, unsigned char g, unsigned char b, unsigned char a) {
    unsigned char px[4] = {r, g, b, a};
    return makeTexture(1, 1, px, false, true, false);
}

inline float cloudHash2f(int x, int y, uint32_t seed) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + seed * 1442695041u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= (h >> 16);
    return (h & 0xFFFFu) * (1.0f / 65535.0f);
}

// Ultra-fast separable tileable value-noise octave accumulator for 256x256 Cloud LUT (<1 ms!)
void addTileableCloudOctave(float* dst, int W, int px, int py, float weight, uint32_t seed) {
    const int stepX = W / px;
    const int stepY = W / py;
    const int mx = px - 1;
    const int my = py - 1;

    float sx[256], sy[256];
    for (int i = 0; i < stepX; ++i) {
        float t = (float)i / (float)stepX;
        sx[i] = t * t * (3.0f - 2.0f * t);
    }
    for (int i = 0; i < stepY; ++i) {
        float t = (float)i / (float)stepY;
        sy[i] = t * t * (3.0f - 2.0f * t);
    }

    float r0[256], r1[256], rowLerp[256];
    for (int gy = 0; gy < py; ++gy) {
        int gy1 = (gy + 1) & my;
        for (int gx = 0; gx < px; ++gx) {
            r0[gx] = cloudHash2f(gx, gy, seed);
            r1[gx] = cloudHash2f(gx, gy1, seed);
        }
        for (int dy = 0; dy < stepY; ++dy) {
            float ty = sy[dy];
            for (int gx = 0; gx < px; ++gx) {
                rowLerp[gx] = r0[gx] + (r1[gx] - r0[gx]) * ty;
            }
            float* outRow = dst + (size_t)(gy * stepY + dy) * (size_t)W;
            for (int gx = 0; gx < px; ++gx) {
                float a = rowLerp[gx];
                float d = rowLerp[(gx + 1) & mx] - a;
                int baseX = gx * stepX;
                for (int dx = 0; dx < stepX; ++dx) {
                    outRow[baseX + dx] += (a + d * sx[dx]) * weight;
                }
            }
        }
    }
}

void fillCloudFbm(std::vector<float>& dst, int W, int px, int py, int octaves, uint32_t seed) {
    dst.assign((size_t)W * (size_t)W, 0.0f);
    float amp = 0.5f, sumW = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        addTileableCloudOctave(dst.data(), W, std::min(px, W), std::min(py, W), amp, seed + (uint32_t)i * 197u);
        sumW += amp;
        px <<= 1;
        py <<= 1;
        amp *= 0.5f;
    }
    float inv = 1.0f / sumW;
    for (float& v : dst) v *= inv;
}

inline unsigned char toU8(float v) {
    int i = (int)(v * 255.0f + 0.5f);
    return (unsigned char)(i < 0 ? 0 : (i > 255 ? 255 : i));
}

} // namespace

Renderer::AtmospherePreset Renderer::presetFor(TimeOfDay tod) {
    AtmospherePreset p{};
    switch (tod) {
    case TOD_NOON:   // clear northern midday: hard, slightly warm sun, pale sky
        p.sunDir              = Vec3(0.46f, 0.70f, 0.48f).normalized();
        p.sunColor            = {3.70f, 3.38f, 2.92f};
        p.skyZenith           = {0.085f, 0.205f, 0.440f};
        p.skyHorizon          = {0.56f, 0.64f, 0.70f};
        p.skySunGlow          = {0.86f, 0.80f, 0.66f};
        p.groundBounce        = {0.23f, 0.215f, 0.19f};
        p.fogColor            = {0.55f, 0.62f, 0.67f};
        p.fogSunColor         = {0.90f, 0.84f, 0.70f};
        p.fogDensity          = 0.0015f;
        p.fogHeightFalloff    = 0.030f;
        p.cloudDensity        = 0.66f;
        p.exposure            = 0.86f;
        p.bloomAmt            = 0.20f;
        p.sunShaftGain        = 0.10f;
        p.floodlightIntensity = 0.0f;
        p.floodlightRadius    = 18.0f;
        p.floodlightColor     = {1.0f, 0.88f, 0.68f};
        p.gradeShadows        = {0.98f, 0.99f, 1.02f};
        p.gradeHighlights     = {1.03f, 1.00f, 0.95f};
        break;

    case TOD_SUNSET: // last light, sodium lamps take over
        p.sunDir              = Vec3(0.76f, 0.13f, 0.64f).normalized();
        p.sunColor            = {2.10f, 0.86f, 0.36f};
        p.skyZenith           = {0.022f, 0.040f, 0.110f};
        p.skyHorizon          = {0.52f, 0.27f, 0.18f};
        p.skySunGlow          = {0.95f, 0.46f, 0.18f};
        p.groundBounce        = {0.060f, 0.055f, 0.070f};
        p.fogColor            = {0.17f, 0.135f, 0.165f};
        p.fogSunColor         = {0.74f, 0.36f, 0.18f};
        p.fogDensity          = 0.0022f;
        p.fogHeightFalloff    = 0.040f;
        p.cloudDensity        = 0.92f;
        p.exposure            = 1.12f;
        p.bloomAmt            = 0.40f;
        p.sunShaftGain        = 0.30f;
        p.floodlightIntensity = 60.0f;
        p.floodlightRadius    = 36.0f;
        p.floodlightColor     = {1.0f, 0.70f, 0.36f};
        p.gradeShadows        = {0.92f, 0.95f, 1.08f};
        p.gradeHighlights     = {1.08f, 0.98f, 0.88f};
        break;

    case TOD_GOLDEN: // late afternoon in September, the look the game is built around
    default:
        p.sunDir              = Vec3(0.66f, 0.36f, 0.52f).normalized();
        p.sunColor            = {4.15f, 3.10f, 2.02f};
        p.skyZenith           = {0.075f, 0.190f, 0.430f};
        p.skyHorizon          = {0.56f, 0.595f, 0.60f};
        p.skySunGlow          = {1.10f, 0.70f, 0.34f};
        p.groundBounce        = {0.23f, 0.185f, 0.135f};
        p.fogColor            = {0.52f, 0.535f, 0.52f};
        p.fogSunColor         = {1.05f, 0.76f, 0.44f};
        p.fogDensity          = 0.0017f;
        p.fogHeightFalloff    = 0.030f;
        p.cloudDensity        = 0.70f;
        p.exposure            = 0.88f;
        p.bloomAmt            = 0.26f;
        p.sunShaftGain        = 0.26f;
        p.floodlightIntensity = 0.0f;
        p.floodlightRadius    = 18.0f;
        p.floodlightColor     = {1.0f, 0.84f, 0.56f};
        p.gradeShadows        = {0.96f, 0.98f, 1.04f};
        p.gradeHighlights     = {1.05f, 1.00f, 0.92f};
        break;
    }
    return p;
}

Mat4 Renderer::computeCascadeVP(const Vec3& focusPos, const Vec3& sunDir,
                                float halfSize, int shadowRes, float zRange) {
    Vec3 up = (std::fabs(sunDir.y) > 0.96f) ? Vec3(0, 0, 1) : Vec3(0, 1, 0);
    Mat4 baseLV = Mat4::lookAt(sunDir * 1.0f, {0, 0, 0}, up);
    Vec3 lsFocus = baseLV.transformPoint(focusPos);

    float texelWorld = (2.0f * halfSize) / (float)std::max(1, shadowRes);
    float snappedX = std::floor(lsFocus.x / texelWorld) * texelWorld;
    float snappedY = std::floor(lsFocus.y / texelWorld) * texelWorld;

    float distBack = zRange * 0.5f;
    Vec3 eye = focusPos + sunDir * distBack;
    Mat4 lv = Mat4::lookAt(eye, focusPos, up);

    Vec3 lsCenter = lv.transformPoint(focusPos);
    float offX = snappedX - lsFocus.x;
    float offY = snappedY - lsFocus.y;
    float l = lsCenter.x + offX - halfSize;
    float r = lsCenter.x + offX + halfSize;
    float b = lsCenter.y + offY - halfSize;
    float t = lsCenter.y + offY + halfSize;
    Mat4 lp = Mat4::ortho(l, r, b, t, 1.0f, zRange);
    return Mat4::mul(lp, lv);
}

float Renderer::dist2ToAABB(const Vec3& p, const AABB& b) {
    if (!b.valid()) return 0.0f;
    float cx = clampf(p.x, b.mn.x, b.mx.x);
    float cy = clampf(p.y, b.mn.y, b.mx.y);
    float cz = clampf(p.z, b.mn.z, b.mx.z);
    float dx = p.x - cx, dy = p.y - cy, dz = p.z - cz;
    return dx * dx + dy * dy + dz * dz;
}

void Renderer::buildCloudLutTexture() {
    if (m_cloudLutTex) { glDeleteTextures(1, &m_cloudLutTex); m_cloudLutTex = 0; }
    const int W = 256;
    std::vector<float> chR, chG, chB;
    fillCloudFbm(chR, W, 4, 4, 4, 1009u);  // soft cumulus base
    fillCloudFbm(chG, W, 8, 8, 3, 2027u);  // domain warp / detail erosion
    fillCloudFbm(chB, W, 4, 8, 3, 3037u);  // stretched cirrus wisps

    std::vector<unsigned char> rgba((size_t)W * (size_t)W * 4u);
    for (int i = 0; i < W * W; ++i) {
        rgba[(size_t)i * 4u + 0u] = toU8(chR[i]);
        rgba[(size_t)i * 4u + 1u] = toU8(chG[i]);
        rgba[(size_t)i * 4u + 2u] = toU8(chB[i]);
        rgba[(size_t)i * 4u + 3u] = 255u;
    }
    m_cloudLutTex = makeTexture(W, W, rgba.data(), true, false, false);
}

void Renderer::buildDummyShadowTexture() {
    if (m_dummyShadowTex) { glDeleteTextures(1, &m_dummyShadowTex); m_dummyShadowTex = 0; }
    GLuint tmpFbo = 0;
    glGenFramebuffers(1, &tmpFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, tmpFbo);

    glGenTextures(1, &m_dummyShadowTex);
    glBindTexture(GL_TEXTURE_2D, m_dummyShadowTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 1, 1, 0,
                 GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_dummyShadowTex, 0);

    GLenum none = GL_NONE;
    glDrawBuffers(1, &none);
    glReadBuffer(GL_NONE);
    glViewport(0, 0, 1, 1);
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);

    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &tmpFbo);
}

void Renderer::cacheUniforms() {
    // 1. LIT shader
    m_litLoc.mvp             = m_lit.loc("uMVP");
    m_litLoc.model           = m_lit.loc("uModel");
    m_litLoc.normalMat       = m_lit.loc("uNormalMat");
    m_litLoc.shadowVP0       = m_lit.loc("uShadowVP0");
    m_litLoc.shadowVP1       = m_lit.loc("uShadowVP1");
    m_litLoc.uvScale         = m_lit.loc("uUVScale");
    m_litLoc.albedoTex       = m_lit.loc("uAlbedoTex");
    m_litLoc.normalTex       = m_lit.loc("uNormalTex");
    m_litLoc.ormTex          = m_lit.loc("uOrmTex");
    m_litLoc.shadowMap0      = m_lit.loc("uShadowMap0");
    m_litLoc.shadowMap1      = m_lit.loc("uShadowMap1");
    m_litLoc.color           = m_lit.loc("uColor");
    m_litLoc.roughness       = m_lit.loc("uRoughness");
    m_litLoc.metallic        = m_lit.loc("uMetallic");
    m_litLoc.emissive        = m_lit.loc("uEmissive");
    m_litLoc.normalStrength  = m_lit.loc("uNormalStrength");
    m_litLoc.grain           = m_lit.loc("uGrain");
    m_litLoc.worldScale      = m_lit.loc("uWorldScale");
    m_litLoc.wind            = m_lit.loc("uWind");
    m_litLoc.roadC           = m_lit.loc("uRoadC");
    m_litLoc.roadN           = m_lit.loc("uRoadN");
    m_litLoc.roadO           = m_lit.loc("uRoadO");
    m_litLoc.wear            = m_lit.loc("uWear");
    m_litLoc.alpha           = m_lit.loc("uAlpha");
    m_litLoc.hasAlbedo       = m_lit.loc("uHasAlbedo");
    m_litLoc.hasNormal       = m_lit.loc("uHasNormal");
    m_litLoc.hasOrm          = m_lit.loc("uHasOrm");
    m_litLoc.alphaCutout     = m_lit.loc("uAlphaCutout");
    m_litLoc.unlit           = m_lit.loc("uUnlit");
    m_litLoc.shadowQuality   = m_lit.loc("uShadowQuality");
    m_litLoc.useNormalMaps   = m_lit.loc("uUseNormalMaps");
    m_litLoc.shadowTexel0    = m_lit.loc("uShadowTexel0");
    m_litLoc.shadowTexel1    = m_lit.loc("uShadowTexel1");
    m_litLoc.sunDir          = m_lit.loc("uSunDir");
    m_litLoc.sunColor        = m_lit.loc("uSunColor");
    m_litLoc.camPos          = m_lit.loc("uCamPos");
    m_litLoc.skyZenith       = m_lit.loc("uSkyZenith");
    m_litLoc.skyHorizon      = m_lit.loc("uSkyHorizon");
    m_litLoc.skySunGlow      = m_lit.loc("uSkySunGlow");
    m_litLoc.groundBounce    = m_lit.loc("uGroundBounce");
    m_litLoc.fogColor        = m_lit.loc("uFogColor");
    m_litLoc.fogSunColor     = m_lit.loc("uFogSunColor");
    m_litLoc.fogDensity      = m_lit.loc("uFogDensity");
    m_litLoc.fogHeightFalloff= m_lit.loc("uFogHeightFalloff");
    m_litLoc.lightCount      = m_lit.loc("uLightCount");
    m_litLoc.lightRadius     = m_lit.loc("uLightRadius");
    char uname[32];
    for (int i = 0; i < 8; ++i) {
        std::snprintf(uname, sizeof(uname), "uLightPos[%d]", i);
        m_litLoc.lightPos[i] = m_lit.loc(uname);
        std::snprintf(uname, sizeof(uname), "uLightColor[%d]", i);
        m_litLoc.lightColor[i] = m_lit.loc(uname);
    }

    // Bind constant texture unit indices ONCE at init!
    m_lit.use();
    m_lit.setI(m_litLoc.albedoTex,  0);
    m_lit.setI(m_litLoc.normalTex,  1);
    m_lit.setI(m_litLoc.ormTex,     2);
    m_lit.setI(m_litLoc.shadowMap0, 3);
    m_lit.setI(m_litLoc.shadowMap1, 4);
    m_lit.setI(m_litLoc.wear, 8);
    m_lit.setI(m_litLoc.roadC, 5);
    m_lit.setI(m_litLoc.roadN, 6);
    m_lit.setI(m_litLoc.roadO, 7);

    // 2. Depth shaders
    m_depthOpLoc.mvp        = m_depthOpaque.loc("uMVP");
    m_depthCutLoc.mvp       = m_depthCutout.loc("uMVP");
    m_depthCutLoc.uvScale   = m_depthCutout.loc("uUVScale");
    m_depthCutLoc.albedoTex = m_depthCutout.loc("uAlbedoTex");
    m_depthCutout.use();
    m_depthCutout.setI(m_depthCutLoc.albedoTex, 0);

    // 3. Sky shader
    m_skyLoc.vp           = m_sky.loc("uVP");
    m_skyLoc.cloudTex     = m_sky.loc("uCloudTex");
    m_skyLoc.cloudQuality = m_sky.loc("uCloudQuality");
    m_skyLoc.sunDir       = m_sky.loc("uSunDir");
    m_skyLoc.sunColor     = m_sky.loc("uSunColor");
    m_skyLoc.skyZenith    = m_sky.loc("uSkyZenith");
    m_skyLoc.skyHorizon   = m_sky.loc("uSkyHorizon");
    m_skyLoc.skySunGlow   = m_sky.loc("uSkySunGlow");
    m_skyLoc.groundBounce = m_sky.loc("uGroundBounce");
    m_skyLoc.time         = m_sky.loc("uTime");
    m_skyLoc.cloudDensity = m_sky.loc("uCloudDensity");
    m_sky.use();
    m_sky.setI(m_skyLoc.cloudTex, 0);

    // 4. Water shader
    m_waterLoc.mvp          = m_water.loc("uMVP");
    m_waterLoc.model        = m_water.loc("uModel");
    m_waterLoc.time         = m_water.loc("uTime");
    m_waterLoc.normalTex    = m_water.loc("uNormalTex");
    m_waterLoc.hasNormal    = m_water.loc("uHasNormal");
    m_waterLoc.waterQuality = m_water.loc("uWaterQuality");
    m_waterLoc.shore        = m_water.loc("uShore");
    m_waterLoc.hasShore     = m_water.loc("uHasShore");
    m_waterLoc.wake         = m_water.loc("uWake");
    m_waterLoc.wakes        = m_water.loc("uWakes");
    m_waterLoc.splash       = m_water.loc("uSplash");
    m_waterLoc.camPos       = m_water.loc("uCamPos");
    m_waterLoc.sunDir       = m_water.loc("uSunDir");
    m_waterLoc.sunColor     = m_water.loc("uSunColor");
    m_waterLoc.skyZenith    = m_water.loc("uSkyZenith");
    m_waterLoc.skyHorizon   = m_water.loc("uSkyHorizon");
    m_waterLoc.skySunGlow   = m_water.loc("uSkySunGlow");
    m_waterLoc.fogColor     = m_water.loc("uFogColor");
    m_waterLoc.fogSunColor  = m_water.loc("uFogSunColor");
    m_waterLoc.fogDensity   = m_water.loc("uFogDensity");
    m_water.use();
    m_water.setI(m_waterLoc.normalTex, 0);
    m_water.setI(m_waterLoc.shore, 1);

    // 5. Contact, Point & Decal shaders
    m_contactLoc.mvp      = m_contact.loc("uMVP");
    m_contactLoc.opacity  = m_contact.loc("uOpacity");
    m_contactLoc.softness = m_contact.loc("uSoftness");
    m_pointLoc.vp         = m_point.loc("uVP");
    m_pointLoc.viewportH  = m_point.loc("uViewportH");
    m_pointLoc.coreBoost  = m_point.loc("uCoreBoost");

    m_decalLoc.vp          = m_decal.loc("uVP");
    m_decalLoc.camPos      = m_decal.loc("uCamPos");
    m_decalLoc.sunDir      = m_decal.loc("uSunDir");
    m_decalLoc.sunColor    = m_decal.loc("uSunColor");
    m_decalLoc.skyZenith   = m_decal.loc("uSkyZenith");
    m_decalLoc.skyHorizon  = m_decal.loc("uSkyHorizon");
    m_decalLoc.skySunGlow  = m_decal.loc("uSkySunGlow");
    m_decalLoc.fogColor    = m_decal.loc("uFogColor");
    m_decalLoc.fogSunColor = m_decal.loc("uFogSunColor");
    m_decalLoc.fogDensity  = m_decal.loc("uFogDensity");
    m_decalLoc.time        = m_decal.loc("uTime");

    // 6. Half-Res SSAO & Bilateral Blur shaders
    m_ssaoLoc.depthTex  = m_ssao.loc("uDepthTex");
    m_ssaoLoc.projScale = m_ssao.loc("uProjScale");
    m_ssaoLoc.nearP     = m_ssao.loc("uNear");
    m_ssaoLoc.farP      = m_ssao.loc("uFar");
    m_ssaoLoc.strength  = m_ssao.loc("uStrength");
    m_ssao.use();
    m_ssao.setI(m_ssaoLoc.depthTex, 0);

    m_ssaoBlurLoc.tex      = m_ssaoBlur.loc("uTex");
    m_ssaoBlurLoc.texelDir = m_ssaoBlur.loc("uTexelDir");
    m_ssaoBlur.use();
    m_ssaoBlur.setI(m_ssaoBlurLoc.tex, 0);

    // 7. Bloom shaders
    m_bloomPreLoc.tex        = m_bloomPre.loc("uTex");
    m_bloomPreLoc.texelSize  = m_bloomPre.loc("uTexelSize");
    m_bloomPreLoc.threshold  = m_bloomPre.loc("uThreshold");
    m_bloomPreLoc.knee       = m_bloomPre.loc("uKnee");
    m_bloomPre.use();
    m_bloomPre.setI(m_bloomPreLoc.tex, 0);

    m_bloomDownLoc.tex       = m_bloomDown.loc("uTex");
    m_bloomDownLoc.halfPixel = m_bloomDown.loc("uHalfPixel");
    m_bloomDown.use();
    m_bloomDown.setI(m_bloomDownLoc.tex, 0);

    m_bloomUpLoc.tex         = m_bloomUp.loc("uTex");
    m_bloomUpLoc.halfPixel   = m_bloomUp.loc("uHalfPixel");
    m_bloomUpLoc.weight      = m_bloomUp.loc("uWeight");
    m_bloomUp.use();
    m_bloomUp.setI(m_bloomUpLoc.tex, 0);

    // 8. Fused Post-FX shader
    m_postLoc.scene            = m_postFused.loc("uScene");
    m_postLoc.bloom            = m_postFused.loc("uBloom");
    m_postLoc.ssao             = m_postFused.loc("uSsao");
    m_postLoc.sceneInvSize     = m_postFused.loc("uSceneInvSize");
    m_postLoc.fxaaEnabled      = m_postFused.loc("uFxaaEnabled");
    m_postLoc.ssaoEnabled      = m_postFused.loc("uSsaoEnabled");
    m_postLoc.bloomAmt         = m_postFused.loc("uBloomAmt");
    m_postLoc.distort          = m_postFused.loc("uDistort");
    m_postLoc.chromatic        = m_postFused.loc("uChromatic");
    m_postLoc.vignette         = m_postFused.loc("uVignette");
    m_postLoc.exposure         = m_postFused.loc("uExposure");
    m_postLoc.flash            = m_postFused.loc("uFlash");
    m_postLoc.motionBlur       = m_postFused.loc("uMotionBlur");
    m_postLoc.sunScreenPos     = m_postFused.loc("uSunScreenPos");
    m_postLoc.sunShaftStrength = m_postFused.loc("uSunShaftStrength");
    m_postLoc.sunShaftColor    = m_postFused.loc("uSunShaftColor");
    m_postLoc.slowMo           = m_postFused.loc("uSlowMo");
    m_postLoc.time             = m_postFused.loc("uTime");
    m_postLoc.filmLook         = m_postFused.loc("uFilmLook");
    m_postLoc.grain            = m_postFused.loc("uGrain");
    m_postLoc.gradeShadows     = m_postFused.loc("uGradeShadows");
    m_postLoc.gradeHighlights  = m_postFused.loc("uGradeHighlights");
    m_postFused.use();
    m_postFused.setI(m_postLoc.scene, 0);
    m_postFused.setI(m_postLoc.bloom, 1);
    m_postFused.setI(m_postLoc.ssao,  2);

    glUseProgram(0);
}

bool Renderer::init(int w, int h, const GraphicsSettings& cfg) {
    destroy();
    m_width = std::max(1, w);
    m_height = std::max(1, h);
    m_cfg = cfg;

    if (!m_lit.compile(LIT_VS, LIT_FS)) return false;
    if (!m_depthOpaque.compile(DEPTH_OPAQUE_VS, DEPTH_OPAQUE_FS)) return false;
    if (!m_depthCutout.compile(DEPTH_CUTOUT_VS, DEPTH_CUTOUT_FS)) return false;
    if (!m_sky.compile(SKY_VS, SKY_FS)) return false;
    if (!m_water.compile(WATER_VS, WATER_FS)) return false;
    if (!m_contact.compile(CONTACT_VS, CONTACT_FS)) return false;
    if (!m_point.compile(POINT_VS, POINT_FS)) return false;
    if (!m_decal.compile(DECAL_VS, DECAL_FS)) return false;
    if (!m_ssao.compile(FSQ_VS, SSAO_FS)) return false;
    if (!m_ssaoBlur.compile(FSQ_VS, SSAO_BLUR_FS)) return false;
    if (!m_bloomPre.compile(FSQ_VS, BLOOM_PREFILTER_FS)) return false;
    if (!m_bloomDown.compile(FSQ_VS, BLOOM_DOWN_FS)) return false;
    if (!m_bloomUp.compile(FSQ_VS, BLOOM_UP_FS)) return false;
    if (!m_postFused.compile(FSQ_VS, POSTFX_FUSED_FS)) return false;

    cacheUniforms();

    // Fullscreen triangle VAO
    {
        float tri[6] = {-1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f};
        glGenVertexArrays(1, &m_fsqVao);
        glGenBuffers(1, &m_fsqVbo);
        glBindVertexArray(m_fsqVao);
        glBindBuffer(GL_ARRAY_BUFFER, m_fsqVbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(tri), tri, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glBindVertexArray(0);
    }

    // Persistent dynamic DecalQuad batch VAO/VBO (pre-allocated for 512 quads = 3072 verts)
    {
        glGenVertexArrays(1, &m_decalVao);
        glGenBuffers(1, &m_decalVbo);
        glBindVertexArray(m_decalVao);
        glBindBuffer(GL_ARRAY_BUFFER, m_decalVbo);
        m_decalVboCap = 3072u * sizeof(DecalVert);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)m_decalVboCap, nullptr, GL_DYNAMIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(DecalVert), (void*)offsetof(DecalVert, x));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(DecalVert), (void*)offsetof(DecalVert, nx));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(DecalVert), (void*)offsetof(DecalVert, u));
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(DecalVert), (void*)offsetof(DecalVert, r));
        glEnableVertexAttribArray(4);
        glVertexAttribPointer(4, 2, GL_FLOAT, GL_FALSE, sizeof(DecalVert), (void*)offsetof(DecalVert, kind));
        glBindVertexArray(0);
    }

    m_skyCube = buildUnitSkyCube();
    m_contactQuad = buildContactShadowQuad();

    m_whiteTex      = makeSolid1x1(255, 255, 255, 255);
    m_flatNormTex   = makeSolid1x1(128, 128, 255, 255);
    m_defaultOrmTex = makeSolid1x1(255, 178,   0, 255);
    m_blackTex      = makeSolid1x1(  0,   0,   0, 255);
    buildCloudLutTexture();
    buildDummyShadowTexture();

    // Pre-reserve per-frame scratch vectors for 64-cell 10-district open world (zero per-frame heap alloc!)
    m_lightOrder.reserve(64);
    m_opaqueStatic.reserve(1024);
    m_cutoutStatic.reserve(192);
    m_sortedDyn.reserve(256);
    m_shadowStaticOp.reserve(512);
    m_shadowStaticCut.reserve(128);
    m_shadowDynOp.reserve(256);
    m_shadowDynCut.reserve(32);
    m_decalVerts.reserve(2048);

    rebuildShadowFBOs();
    rebuildScreenFBOs();

    m_initialized = true;
    return true;
}

void Renderer::rebuildShadowFBOs() {
    int want0 = 0, want1 = 0;
    switch (m_cfg.shadowQuality) {
    case SHADOW_OFF:    want0 = 0;    want1 = 0;    break;
    case SHADOW_LOW:    want0 = 512;  want1 = 0;    break;
    case SHADOW_MEDIUM: want0 = 1024; want1 = 0;    break;
    case SHADOW_HIGH:   want0 = 1024; want1 = 512;  break;
    case SHADOW_ULTRA:  want0 = 2048; want1 = 1024; break;
    default:            want0 = 1024; want1 = 0;    break;
    }

    if (want0 != m_shadowRes0 || (want0 > 0 && !m_shadow0.fbo)) {
        m_shadowRes0 = want0;
        if (want0 > 0) m_shadow0.createDepth(want0, want0, true);
        else m_shadow0.destroy();
    }
    if (want1 != m_shadowRes1 || (want1 > 0 && !m_shadow1.fbo)) {
        m_shadowRes1 = want1;
        if (want1 > 0) m_shadow1.createDepth(want1, want1, true);
        else m_shadow1.destroy();
    }
}

void Renderer::rebuildScreenFBOs() {
    float scale = clampf(m_cfg.renderScale, 0.50f, 1.00f);
    int sw = std::max(64, (int)std::round((float)m_width * scale));
    int sh = std::max(64, (int)std::round((float)m_height * scale));
    int wantMips = m_cfg.bloomEnabled ? clampi((int)m_cfg.bloomMips, 2, MAX_BLOOM_MIPS) : 0;
    bool wantSsao = m_cfg.ssaoEnabled;

    bool sizeChanged = (sw != m_sceneW || sh != m_sceneH || !m_sceneFbo.fbo);
    bool depthModeChanged = (m_sceneFbo.hasDepthTex() != wantSsao);
    if (sizeChanged || depthModeChanged) {
        m_sceneW = sw;
        m_sceneH = sh;
        m_sceneFbo.createColor(m_sceneW, m_sceneH, true, true, wantSsao);
    }

    bool canSsao = wantSsao && m_sceneFbo.hasDepthTex();
    if (sizeChanged || canSsao != m_ssaoActive || (canSsao && !m_ssaoFbo.fbo)) {
        m_ssaoActive = canSsao;
        if (m_ssaoActive) {
            int aw = std::max(32, m_sceneW / 2);
            int ah = std::max(32, m_sceneH / 2);
            // Depthless half-res RGBA8 targets (R=AO, GB=16-bit packed depth) -> 100% WebGL2 & GL3.3 safe!
            if (!m_ssaoFbo.createColor(aw, ah, false, false, false) ||
                !m_ssaoBlurFbo.createColor(aw, ah, false, false, false)) {
                m_ssaoFbo.destroy();
                m_ssaoBlurFbo.destroy();
                m_ssaoActive = false;
            }
        } else {
            m_ssaoFbo.destroy();
            m_ssaoBlurFbo.destroy();
        }
    }

    if (sizeChanged || wantMips != m_activeBloomMips) {
        m_activeBloomMips = wantMips;
        int bw = std::max(1, m_sceneW / 2);
        int bh = std::max(1, m_sceneH / 2);
        for (int i = 0; i < MAX_BLOOM_MIPS; ++i) {
            if (i < m_activeBloomMips) {
                // Depthless HDR FBO (withDepth=false saves ~4.7 MB VRAM & bandwidth!)
                m_bloomMips[i].createColor(bw, bh, true, false, false);
                bw = std::max(1, bw / 2);
                bh = std::max(1, bh / 2);
            } else {
                m_bloomMips[i].destroy();
            }
        }
    }
}

void Renderer::resize(int w, int h) {
    w = std::max(1, w);
    h = std::max(1, h);
    if (w == m_width && h == m_height && m_initialized) return;
    m_width = w;
    m_height = h;
    if (m_initialized) rebuildScreenFBOs();
}

void Renderer::applySettings(const GraphicsSettings& cfg) {
    bool needRebuild = cfg.needsFboRebuild(m_cfg);
    m_cfg = cfg;
    if (m_initialized && needRebuild) {
        rebuildShadowFBOs();
        rebuildScreenFBOs();
    }
}

void Renderer::destroy() {
    m_lit.destroy();
    m_depthOpaque.destroy();
    m_depthCutout.destroy();
    m_sky.destroy();
    m_water.destroy();
    m_contact.destroy();
    m_point.destroy();
    m_decal.destroy();
    m_ssao.destroy();
    m_ssaoBlur.destroy();
    m_bloomPre.destroy();
    m_bloomDown.destroy();
    m_bloomUp.destroy();
    m_postFused.destroy();

    m_shadow0.destroy();
    m_shadow1.destroy();
    m_sceneFbo.destroy();
    m_ssaoFbo.destroy();
    m_ssaoBlurFbo.destroy();
    for (int i = 0; i < MAX_BLOOM_MIPS; ++i) m_bloomMips[i].destroy();
    m_shadowRes0 = 0;
    m_shadowRes1 = 0;
    m_activeBloomMips = 0;
    m_ssaoActive = false;
    m_slowMoBlend = 0.0f;

    m_skyCube.destroy();
    m_contactQuad.destroy();
    if (m_fsqVbo)        { glDeleteBuffers(1, &m_fsqVbo); m_fsqVbo = 0; }
    if (m_fsqVao)        { glDeleteVertexArrays(1, &m_fsqVao); m_fsqVao = 0; }
    if (m_decalVbo)      { glDeleteBuffers(1, &m_decalVbo); m_decalVbo = 0; }
    if (m_decalVao)      { glDeleteVertexArrays(1, &m_decalVao); m_decalVao = 0; }
    m_decalVboCap = 0;
    if (m_whiteTex)      { glDeleteTextures(1, &m_whiteTex); m_whiteTex = 0; }
    if (m_flatNormTex)   { glDeleteTextures(1, &m_flatNormTex); m_flatNormTex = 0; }
    if (m_defaultOrmTex) { glDeleteTextures(1, &m_defaultOrmTex); m_defaultOrmTex = 0; }
    if (m_blackTex)      { glDeleteTextures(1, &m_blackTex); m_blackTex = 0; }
    if (m_dummyShadowTex){ glDeleteTextures(1, &m_dummyShadowTex); m_dummyShadowTex = 0; }
    if (m_cloudLutTex)   { glDeleteTextures(1, &m_cloudLutTex); m_cloudLutTex = 0; }

    m_puddleWorldTag = nullptr;
    m_puddleBatchCount = 0;
    m_staticPuddles.clear();
    m_decalVerts.clear();
    m_initialized = false;
}

void Renderer::ensureScenicPuddles(const World& world) {
    const void* tag = world.batches().empty() ? (const void*)&world : (const void*)world.batches().data();
    const size_t cnt = world.batches().size();
    if (m_puddleWorldTag == tag && m_puddleBatchCount == cnt) return;

    m_puddleWorldTag = tag;
    m_puddleBatchCount = cnt;
    m_staticPuddles.clear();

    // Curated California coastal/fountain reflective wet puddles snapped to flat plaza/boardwalk surfaces
    struct PuddleSite { float x, z, hw, hl, yaw; };
    static const PuddleSite kSites[] = {
        {-52.5f,  17.5f, 1.85f, 1.35f,  0.35f}, // Downtown Civic Plaza hero view
        {-43.0f,  10.5f, 1.55f, 1.10f, -0.60f}, // Downtown Fountain apron
        {-64.5f,  21.0f, 1.40f, 1.15f,  0.90f}, // Downtown West plaza
        {-15.5f, 102.0f, 2.15f, 1.45f,  0.15f}, // Waterfront Boardwalk coastal spray
        {  5.5f,  99.5f, 1.90f, 1.30f, -0.40f}, // Waterfront Pier approach
        {-34.0f,  96.5f, 1.65f, 1.25f,  0.70f}, // Waterfront Marina promenade
        { 14.5f, -12.5f, 1.50f, 1.10f, -0.25f}, // Kettle Bowls deck
        {-20.0f, -79.0f, 1.60f, 1.20f,  0.50f}, // University courtyard
    };
    m_staticPuddles.reserve(sizeof(kSites) / sizeof(kSites[0]));
    for (const auto& s : kSites) {
        SupportInfo si = world.supportInfo(s.x, s.z, 2.5f);
        if (si.onBowl || si.onRamp) continue;
        if (si.normal.y < 0.985f) continue;
        if (si.y < -0.05f || si.y > 1.5f) continue;
        DecalQuad q;
        q.pos    = {s.x, si.y, s.z};
        q.normal = si.normal.normalized();
        q.fwd    = fwdFromYaw(s.yaw);
        q.halfW  = s.hw;
        q.halfL  = s.hl;
        q.color  = {1.0f, 1.0f, 1.0f, 0.90f};
        q.kind   = 2;
        q.age    = 0.0f;
        m_staticPuddles.push_back(q);
    }
}

void Renderer::appendDecalQuad(const DecalQuad& q, const Frustum& frustum,
                               const Vec3& camPos, float maxDist2) const {
    if (q.halfW <= 1e-4f || q.halfL <= 1e-4f || q.color.w <= 0.005f) return;
    if (q.pos.dist2(camPos) > maxDist2) return;
    const float radius = std::hypot(q.halfW, q.halfL) + 0.15f;
    if (!frustum.intersectsSphere(q.pos, radius)) return;

    Vec3 up = (q.normal.len2() > 1e-4f) ? q.normal.normalized() : Vec3(0.0f, 1.0f, 0.0f);
    Vec3 fwd = q.fwd.projectOnPlane(up);
    if (fwd.len2() < 1e-4f) fwd = Vec3(1.0f, 0.0f, 0.0f).projectOnPlane(up);
    if (fwd.len2() < 1e-4f) fwd = Vec3(0.0f, 0.0f, 1.0f).projectOnPlane(up);
    fwd = fwd.normalized();
    Vec3 right = fwd.cross(up).normalized();

    const float lift = (q.kind == 2) ? 0.011f : 0.014f;
    const Vec3 c = q.pos + up * lift;
    const Vec3 rx = right * q.halfW;
    const Vec3 fz = fwd * q.halfL;

    const Vec3 p0 = c - rx - fz;
    const Vec3 p1 = c + rx - fz;
    const Vec3 p2 = c + rx + fz;
    const Vec3 p3 = c - rx + fz;

    const float fk = (float)q.kind;
    const DecalVert v0{p0.x, p0.y, p0.z, up.x, up.y, up.z, 0.0f, 0.0f, q.color.x, q.color.y, q.color.z, q.color.w, fk, q.age};
    const DecalVert v1{p1.x, p1.y, p1.z, up.x, up.y, up.z, 1.0f, 0.0f, q.color.x, q.color.y, q.color.z, q.color.w, fk, q.age};
    const DecalVert v2{p2.x, p2.y, p2.z, up.x, up.y, up.z, 1.0f, 1.0f, q.color.x, q.color.y, q.color.z, q.color.w, fk, q.age};
    const DecalVert v3{p3.x, p3.y, p3.z, up.x, up.y, up.z, 0.0f, 1.0f, q.color.x, q.color.y, q.color.z, q.color.w, fk, q.age};

    m_decalVerts.push_back(v0);
    m_decalVerts.push_back(v1);
    m_decalVerts.push_back(v2);
    m_decalVerts.push_back(v0);
    m_decalVerts.push_back(v2);
    m_decalVerts.push_back(v3);
}

void Renderer::drawDecalsPass(const World& world, const std::vector<DecalQuad>* decals,
                              const Mat4& vp, const Frustum& frustum, const Vec3& camPos,
                              float drawDist, const AtmospherePreset& atmo, float timeSec,
                              StateCache& st, int& dc, int& tris) {
    if (!m_cfg.decalsEnabled || !m_decalVao) return;

    m_decalVerts.clear();
    const float maxDist = std::min(drawDist, 145.0f);
    const float maxDist2 = maxDist * maxDist;

    bool callerHasPuddles = false;
    if (decals) {
        for (const auto& q : *decals) {
            if (q.kind == 2) { callerHasPuddles = true; break; }
        }
    }
    // 1. Scenic coastal/fountain reflective puddles (fallback when caller supplies none)
    if (!callerHasPuddles) {
        ensureScenicPuddles(world);
        for (const auto& q : m_staticPuddles) {
            appendDecalQuad(q, frustum, camPos, maxDist2);
        }
    }
    // 2. Gameplay-emitted dynamic decals (skidmarks, grind scrapes, wet puddles)
    if (decals && !decals->empty()) {
        for (const auto& q : *decals) {
            appendDecalQuad(q, frustum, camPos, maxDist2);
        }
    }
    if (m_decalVerts.empty()) return;

    const size_t bytes = m_decalVerts.size() * sizeof(DecalVert);
    glBindVertexArray(m_decalVao);
    st.vao = m_decalVao;
    glBindBuffer(GL_ARRAY_BUFFER, m_decalVbo);
    if (bytes > m_decalVboCap) {
        m_decalVboCap = std::max(bytes, m_decalVboCap * 2u);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)m_decalVboCap, nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)bytes, m_decalVerts.data());

    st.setCullBack(false);
    st.setDepthTest(true);
    st.setDepthMask(false);
    st.setBlend(1);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-2.0f, -2.5f);

    st.useProg(m_decal.prog);
    m_decal.setMat4(m_decalLoc.vp, vp);
    m_decal.setVec3(m_decalLoc.camPos, camPos);
    m_decal.setVec3(m_decalLoc.sunDir, atmo.sunDir);
    m_decal.setVec3(m_decalLoc.sunColor, atmo.sunColor);
    m_decal.setVec3(m_decalLoc.skyZenith, atmo.skyZenith);
    m_decal.setVec3(m_decalLoc.skyHorizon, atmo.skyHorizon);
    m_decal.setVec3(m_decalLoc.skySunGlow, atmo.skySunGlow);
    m_decal.setVec3(m_decalLoc.fogColor, atmo.fogColor);
    m_decal.setVec3(m_decalLoc.fogSunColor, atmo.fogSunColor);
    m_decal.setF(m_decalLoc.fogDensity, atmo.fogDensity);
    m_decal.setF(m_decalLoc.time, timeSec);

    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)m_decalVerts.size());
    dc++;
    tris += (int)m_decalVerts.size() / 3;

    glDisable(GL_POLYGON_OFFSET_FILL);
    st.setDepthMask(true);
    st.setBlend(0);
}

void Renderer::drawFSQ(StateCache& st, int& dc, int& tris) const {
    if (st.vao != m_fsqVao) {
        glBindVertexArray(m_fsqVao);
        st.vao = m_fsqVao;
    }
    glDrawArrays(GL_TRIANGLES, 0, 3);
    dc++;
    tris += 1;
}

void Renderer::drawShadowPass(const FBO& shadowFbo, const Mat4& shadowVP, bool isFarCascade,
                              const World& world, const std::vector<DrawItem>& dynamicItems,
                              StateCache& st, int& dc, int& tris) const {
    if (!shadowFbo.fbo) return;
    Frustum frustum = Frustum::fromVP(shadowVP);
    const bool skipDetail = isFarCascade || (m_cfg.shadowQuality == SHADOW_LOW);

    m_shadowStaticOp.clear();
    m_shadowStaticCut.clear();
    m_shadowDynOp.clear();
    m_shadowDynCut.clear();

    auto collectWorldShadowBatch = [&](const DrawBatch& b) {
        if (!b.castShadow || !b.mat.castShadow || !b.mesh.valid()) return;
        if (b.cellId == World::CELL_SKYLINE) return;
        if (isFarCascade && (!b.castShadowFar || b.lodTier == 2)) return;
        if (skipDetail && b.lodTier == 2) return;
        if (b.worldBounds.valid() && !frustum.intersects(b.worldBounds)) return;
        if (b.mat.alphaCutout && b.mat.albedoTex != 0) m_shadowStaticCut.push_back(&b);
        else m_shadowStaticOp.push_back(&b);
    };

    for (const auto& b : world.batches()) {
        collectWorldShadowBatch(b);
    }
    // Automatically cast CSM shadows from Object Dropper dynamic props!
    for (const auto& b : world.dynamicPropBatches()) {
        collectWorldShadowBatch(b);
    }

    for (const auto& d : dynamicItems) {
        if (!d.mesh || !d.castShadow || !d.mat.castShadow || !d.mesh->valid()) continue;
        if (d.mat.alpha < 0.99f) continue;
        if (isFarCascade && (!d.castShadowFar || d.lodTier >= 2)) continue;
        if (skipDetail && d.lodTier >= 2) continue;
        if (d.hasBounds && d.worldBounds.valid() && !frustum.intersects(d.worldBounds)) continue;
        if (d.mat.alphaCutout && d.mat.albedoTex != 0) m_shadowDynCut.push_back(&d);
        else m_shadowDynOp.push_back(&d);
    }

    shadowFbo.bind();
    st.setDepthTest(true);
    st.setDepthMask(true);
    st.setBlend(0);
    glDepthFunc(GL_LESS);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.8f, 3.5f);

    // 1. Opaque shadow casters (Hi-Z fast path: ZERO texture binds, ZERO discard!)
    if (!m_shadowStaticOp.empty() || !m_shadowDynOp.empty()) {
        st.useProg(m_depthOpaque.prog);
        for (const DrawBatch* b : m_shadowStaticOp) {
            st.setCullBack(!b->mat.doubleSided);
            m_depthOpaque.setMat4(m_depthOpLoc.mvp, Mat4::mul(shadowVP, b->model));
            st.drawMesh(b->mesh, dc, tris);
        }
        for (const DrawItem* d : m_shadowDynOp) {
            st.setCullBack(!d->mat.doubleSided);
            m_depthOpaque.setMat4(m_depthOpLoc.mvp, Mat4::mul(shadowVP, d->model));
            st.drawMesh(*d->mesh, dc, tris);
        }
    }

    // 2. Alpha-cutout shadow casters (foliage & chain-link fences only)
    if (!m_shadowStaticCut.empty() || !m_shadowDynCut.empty()) {
        st.useProg(m_depthCutout.prog);
        st.setCullBack(false);
        for (const DrawBatch* b : m_shadowStaticCut) {
            m_depthCutout.setMat4(m_depthCutLoc.mvp, Mat4::mul(shadowVP, b->model));
            m_depthCutout.setF(m_depthCutLoc.uvScale, b->mat.uvScale);
            st.bindTex(0, b->mat.albedoTex);
            st.drawMesh(b->mesh, dc, tris);
        }
        for (const DrawItem* d : m_shadowDynCut) {
            m_depthCutout.setMat4(m_depthCutLoc.mvp, Mat4::mul(shadowVP, d->model));
            m_depthCutout.setF(m_depthCutLoc.uvScale, d->mat.uvScale);
            st.bindTex(0, d->mat.albedoTex);
            st.drawMesh(*d->mesh, dc, tris);
        }
    }

    glDisable(GL_POLYGON_OFFSET_FILL);
}

void Renderer::bindPbrMaterial(const Material& mat, StateCache& st) const {
    st.setCullBack(!mat.doubleSided);

    const GLuint tAlb = mat.albedoTex ? mat.albedoTex : m_whiteTex;
    const GLuint tNrm = mat.normalTex ? mat.normalTex : m_flatNormTex;
    const GLuint tOrm = mat.ormTex    ? mat.ormTex    : m_defaultOrmTex;
    const bool hasAlb = (mat.albedoTex != 0);
    const bool hasNrm = (mat.normalTex != 0);
    const bool hasOrm = (mat.ormTex != 0);

    if (!st.matValid ||
        st.matColor.x != mat.color.x || st.matColor.y != mat.color.y || st.matColor.z != mat.color.z) {
        m_lit.setVec3(m_litLoc.color, mat.color);
        st.matColor = mat.color;
    }
    if (!st.matValid || st.matRough != mat.roughness) {
        m_lit.setF(m_litLoc.roughness, mat.roughness);
        st.matRough = mat.roughness;
    }
    if (!st.matValid || st.matMetal != mat.metallic) {
        m_lit.setF(m_litLoc.metallic, mat.metallic);
        st.matMetal = mat.metallic;
    }
    if (!st.matValid || st.matUvScale != mat.uvScale) {
        m_lit.setF(m_litLoc.uvScale, mat.uvScale);
        st.matUvScale = mat.uvScale;
    }
    if (!st.matValid || st.matEmissive != mat.emissive) {
        m_lit.setF(m_litLoc.emissive, mat.emissive);
        st.matEmissive = mat.emissive;
    }
    if (!st.matValid || st.matNormStr != mat.normalStrength) {
        m_lit.setF(m_litLoc.normalStrength, mat.normalStrength);
        st.matNormStr = mat.normalStrength;
    }
    if (!st.matValid || st.matGrain != mat.grain) {
        m_lit.setI(m_litLoc.grain, mat.grain);
        glUniform2f(m_litLoc.wind, m_windTime, mat.grain == 5 ? 1.0f : 0.0f);
        st.matGrain = mat.grain;
    }
    if (!st.matValid || st.matWorld != mat.worldScale) {
        m_lit.setF(m_litLoc.worldScale, mat.worldScale);
        st.matWorld = mat.worldScale;
    }
    if (!st.matValid || st.matAlpha != mat.alpha) {
        m_lit.setF(m_litLoc.alpha, mat.alpha);
        st.matAlpha = mat.alpha;
    }
    if (!st.matValid || st.matCutout != mat.alphaCutout) {
        m_lit.setI(m_litLoc.alphaCutout, mat.alphaCutout ? 1 : 0);
        st.matCutout = mat.alphaCutout;
    }
    if (!st.matValid || st.matUnlit != mat.unlit) {
        m_lit.setI(m_litLoc.unlit, mat.unlit ? 1 : 0);
        st.matUnlit = mat.unlit;
    }
    if (!st.matValid || st.matHasAlbedo != hasAlb) {
        m_lit.setI(m_litLoc.hasAlbedo, hasAlb ? 1 : 0);
        st.matHasAlbedo = hasAlb;
    }
    if (!st.matValid || st.matHasNormal != hasNrm) {
        m_lit.setI(m_litLoc.hasNormal, hasNrm ? 1 : 0);
        st.matHasNormal = hasNrm;
    }
    if (!st.matValid || st.matHasOrm != hasOrm) {
        m_lit.setI(m_litLoc.hasOrm, hasOrm ? 1 : 0);
        st.matHasOrm = hasOrm;
    }

    st.bindTex(0, tAlb);
    st.bindTex(1, tNrm);
    st.bindTex(2, tOrm);
    st.matAlbedo = tAlb;
    st.matNormal = tNrm;
    st.matOrm    = tOrm;
    st.matValid  = true;
}

void Renderer::renderFrame(const World& world,
                           const std::vector<DrawItem>& dynamicItems,
                           const SkaterRenderState& skater,
                           const CameraRenderState& cam,
                           TimeOfDay tod,
                           float timeSec,
                           SpriteBatch& particles,
                           float flashAlpha,
                           const GraphicsSettings& cfg,
                           const std::vector<DecalQuad>* decals) {
    m_windTime = timeSec;
    if (!m_initialized) return;

    using Clock = std::chrono::steady_clock;
    const auto tFrameStart = Clock::now();

    // Live-apply settings changes (only rebuilds FBOs when scale/shadow/bloom/SSAO config changes)
    if (cfg.needsFboRebuild(m_cfg)) {
        applySettings(cfg);
    } else {
        m_cfg = cfg;
    }

    // Smooth cinematic slow-mo visual transition
    const float slowTarget = skater.slowMo ? 1.0f : 0.0f;
    m_slowMoBlend += (slowTarget - m_slowMoBlend) * 0.22f;
    if (std::fabs(m_slowMoBlend - slowTarget) < 0.002f) m_slowMoBlend = slowTarget;

    StateCache st;
    st.reset();
    int dc = 0;
    int tris = 0;

    const AtmospherePreset atmo = presetFor(tod);
    const float drawDist = clampf(m_cfg.drawDistance, 120.0f, 650.0f);

    // ---- Camera matrices (1400m far plane covers full V4 800x640m 64-cell open world + skyline + Bay Bridge + Pelican Island) ----
    constexpr float kNear = 0.08f;
    constexpr float kFar  = 1400.0f;
    float aspect = (float)m_width / (float)std::max(1, m_height);
    float fovy = clampf(cam.fovDeg, 12.0f, 125.0f) * DEG2RAD;
    Mat4 proj = Mat4::perspective(fovy, aspect, kNear, kFar);
    Mat4 view = Mat4::lookAt(cam.pos, cam.target, {0, 1, 0});
    if (std::fabs(cam.roll) > 0.0005f) {
        view = Mat4::mul(Mat4::rotateZ(cam.roll), view);
    }
    Mat4 vp = Mat4::mul(proj, view);
    Frustum camFrustum = Frustum::fromVP(vp);

    // ---- Quality-Tiered Cascaded Shadow Matrices (texel-snapped) ----
    const int shQual = (int)m_cfg.shadowQuality;
    Mat4 shadowVP0 = Mat4::identity();
    Mat4 shadowVP1 = Mat4::identity();
    if (shQual > 0 && m_shadow0.fbo) {
        Vec3 skaterFwd = fwdFromYaw(skater.yaw);
        float half0 = (shQual == (int)SHADOW_MEDIUM) ? 26.0f : ((shQual == (int)SHADOW_ULTRA) ? 22.0f : 20.0f);
        Vec3 focus0 = skater.pos + skaterFwd * 4.5f;
        shadowVP0 = computeCascadeVP(focus0, atmo.sunDir, half0, m_shadowRes0, 150.0f);
        drawShadowPass(m_shadow0, shadowVP0, false, world, dynamicItems, st, dc, tris);

        if (shQual >= (int)SHADOW_HIGH && m_shadow1.fbo) {
            Vec3 focus1 = skater.pos + skaterFwd * 26.0f;
            shadowVP1 = computeCascadeVP(focus1, atmo.sunDir, 90.0f, m_shadowRes1, 240.0f);
            drawShadowPass(m_shadow1, shadowVP1, true, world, dynamicItems, st, dc, tris);
        }
    }

    // ---- Pass 2: Main Linear HDR Scene (at renderScale resolution) ----
    m_sceneFbo.bind();
    st.setDepthTest(true);
    st.setDepthMask(true);
    st.setBlend(0);
    glDepthFunc(GL_LESS);
    glClearColor(atmo.fogColor.x, atmo.fogColor.y, atmo.fogColor.z, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // 2a. Lit PBR Geometry: Dynamic Skater/Living FIRST -> Opaque Static & Dropped Props -> Cutout Static
    {
        const float drawDist2 = drawDist * drawDist;
        const float detailDist = drawDist * 0.58f;
        const float detailDist2 = detailDist * detailDist;
        const float treeDist2 = drawDist2 * 0.40f * 0.40f;     // from here on pictures of trees
        const float macroDist = std::max(drawDist * 2.6f, 760.0f);
        const float macroDist2 = macroDist * macroDist;

        // Collect & material-sort visible dynamic skater/board/traffic/AI items
        m_sortedDyn.clear();
        for (const auto& d : dynamicItems) {
            if (!d.mesh || !d.mesh->valid()) continue;
            if (d.hasBounds && d.worldBounds.valid()) {
                if (!camFrustum.intersects(d.worldBounds)) continue;
                if (d.lodTier >= 2 && dist2ToAABB(cam.pos, d.worldBounds) > detailDist2) continue;
            }
            uint32_t key = d.matSortKey;
            if (key == 0u) {
                key = ((d.mat.alphaCutout ? 1u : 0u) << 31)
                    | (((uint32_t)d.mat.albedoTex & 0x3FFu) << 20)
                    | (((uint32_t)d.mat.normalTex & 0x3FFu) << 10)
                    | ((uint32_t)d.mat.ormTex & 0x3FFu);
            }
            m_sortedDyn.push_back({&d, key});
        }
        std::sort(m_sortedDyn.begin(), m_sortedDyn.end(),
                  [](const SortedDyn& a, const SortedDyn& b) { return a.sortKey < b.sortKey; });

        // Collect & frustum+LOD cull static world (64 playable cells 0..63 + CELL_SKYLINE=64) + Object Dropper props
        m_opaqueStatic.clear();
        m_cutoutStatic.clear();
        m_clearStatic.clear();
        auto collectWorldBatch = [&](const DrawBatch& b) {
            if (!b.mesh.valid()) return;
            const bool hasBounds = b.worldBounds.valid();
            if (hasBounds && !camFrustum.intersects(b.worldBounds)) return;

            float d2 = hasBounds ? dist2ToAABB(cam.pos, b.worldBounds) : 0.0f;
            if (b.cellId < World::CELL_SKYLINE) {
                if (b.lodTier == 0 && d2 > macroDist2) return;
                if (b.lodTier == 1 && d2 > drawDist2) return;
                if (b.lodTier == 2 && d2 > detailDist2) return;
                if (b.lodTier == 3 && d2 > treeDist2) return;
                if (b.lodTier == 4 && (d2 <= treeDist2 || d2 > macroDist2)) return;
            }

            if (b.mat.alpha < 0.99f) {
                m_clearStatic.push_back({&b, 0xFFFFFFFFu - (uint32_t)std::min(d2 * 16.0f, 4.0e9f)});   // far panes first
            } else if (b.mat.alphaCutout) {
                uint32_t key = ((uint32_t)b.matId << 16) | ((uint32_t)b.mat.albedoTex & 0xFFFFu);
                m_cutoutStatic.push_back({&b, key});
            } else {
                // 32m distance rings for Early-Z, batched by material inside each ring!
                uint32_t ring = (uint32_t)clampi((int)(std::sqrt(d2) * (1.0f / 32.0f)), 0, 63);
                uint32_t key = (ring << 24) | (((uint32_t)b.matId & 0x3FFu) << 14) | ((uint32_t)b.mat.albedoTex & 0x3FFFu);
                m_opaqueStatic.push_back({&b, key});
            }
        };

        for (const auto& b : world.batches()) {
            collectWorldBatch(b);
        }
        for (const auto& b : world.dynamicPropBatches()) {
            collectWorldBatch(b);
        }

        std::sort(m_opaqueStatic.begin(), m_opaqueStatic.end(),
                  [](const SortedStatic& a, const SortedStatic& b) { return a.sortKey < b.sortKey; });
        std::sort(m_cutoutStatic.begin(), m_cutoutStatic.end(),
                  [](const SortedStatic& a, const SortedStatic& b) { return a.sortKey < b.sortKey; });

        // Bind PBR program & frame-global uniforms via pre-cached GLint handles
        st.useProg(m_lit.prog);
        st.bindTex(3, (shQual > 0 && m_shadow0.tex) ? m_shadow0.tex : m_dummyShadowTex);
        st.bindTex(4, (shQual >= (int)SHADOW_HIGH && m_shadow1.tex) ? m_shadow1.tex : m_dummyShadowTex);

        for (int k = 0; k < 3; k++) st.bindTex(5 + k, m_road[k] ? m_road[k] : m_whiteTex);
        st.bindTex(8, m_road[3] ? m_road[3] : m_blackTex);
        m_lit.setI(m_litLoc.shadowQuality, shQual);
        m_lit.setI(m_litLoc.useNormalMaps, m_cfg.normalMaps ? 1 : 0);
        m_lit.setMat4(m_litLoc.shadowVP0, shadowVP0);
        m_lit.setMat4(m_litLoc.shadowVP1, shadowVP1);
        m_lit.setF(m_litLoc.shadowTexel0, m_shadowRes0 > 0 ? (1.0f / (float)m_shadowRes0) : 0.001f);
        m_lit.setF(m_litLoc.shadowTexel1, m_shadowRes1 > 0 ? (1.0f / (float)m_shadowRes1) : 0.002f);

        m_lit.setVec3(m_litLoc.sunDir, atmo.sunDir);
        m_lit.setVec3(m_litLoc.sunColor, atmo.sunColor);
        m_lit.setVec3(m_litLoc.camPos, cam.pos);
        m_lit.setVec3(m_litLoc.skyZenith, atmo.skyZenith);
        m_lit.setVec3(m_litLoc.skyHorizon, atmo.skyHorizon);
        m_lit.setVec3(m_litLoc.skySunGlow, atmo.skySunGlow);
        m_lit.setVec3(m_litLoc.groundBounce, atmo.groundBounce);
        m_lit.setVec3(m_litLoc.fogColor, atmo.fogColor);
        m_lit.setVec3(m_litLoc.fogSunColor, atmo.fogSunColor);
        m_lit.setF(m_litLoc.fogDensity, atmo.fogDensity);
        m_lit.setF(m_litLoc.fogHeightFalloff, atmo.fogHeightFalloff);

        // Bind up to 8 closest floodlights (zero heap allocation via m_lightOrder!)
        const auto& lights = world.floodlightPositions();
        int nLights = (atmo.floodlightIntensity > 0.01f) ? (int)std::min<size_t>(lights.size(), 8) : 0;
        m_lit.setI(m_litLoc.lightCount, nLights);
        m_lit.setF(m_litLoc.lightRadius, atmo.floodlightRadius);
        if (nLights > 0) {
            m_lightOrder.resize(lights.size());
            for (size_t i = 0; i < lights.size(); ++i) m_lightOrder[i] = (int)i;
            if (lights.size() > 8) {
                std::partial_sort(m_lightOrder.begin(), m_lightOrder.begin() + 8, m_lightOrder.end(),
                    [&](int a, int b) {
                        return lights[(size_t)a].dist2(skater.pos) < lights[(size_t)b].dist2(skater.pos);
                    });
            }
            Vec3 lightRad = atmo.floodlightColor * atmo.floodlightIntensity;
            for (int i = 0; i < nLights; ++i) {
                m_lit.setVec3(m_litLoc.lightPos[i], lights[(size_t)m_lightOrder[(size_t)i]]);
                m_lit.setVec3(m_litLoc.lightColor[i], lightRad);
            }
        }

        auto submitPbr = [&](const Mesh& mesh, const Mat4& model, const Material& mat) {
            bindPbrMaterial(mat, st);
            m_lit.setMat4(m_litLoc.mvp, Mat4::mul(vp, model));
            m_lit.setMat4(m_litLoc.model, model);
            float nm[9];
            model.normalMat3(nm);
            m_lit.setMat3(m_litLoc.normalMat, nm);
            st.drawMesh(mesh, dc, tris);
        };

        // 1) Dynamic skater/board/living FIRST (closest to camera -> Early-Z occludes background!)
        //    Split opaque dynamic items before translucent hologram/glass items cleanly!
        for (const auto& sd : m_sortedDyn) {
            if (sd.item->mat.alpha >= 0.99f) {
                submitPbr(*sd.item->mesh, sd.item->model, sd.item->mat);
            }
        }
        // 2) Opaque static world + Object Dropper props front-to-back
        //    Surfaces that lie in the same plane keep a fixed order: paint and paving over slabs, slabs over sand
        auto layerOf = [](int mat) {
            switch (mat) {
            case MAT_GLASS: case MAT_GLASS_TOWER: case MAT_SAND_BEACH: return 7;
            case MAT_ARCH_CONCRETE: return 6;
            case MAT_CONCRETE_PLAZA: case MAT_QUAY: return 5;
            case MAT_MARBLE_PLAZA: return 4;
            case MAT_GRASS: return 3;
            case MAT_ASPHALT: case MAT_CONCRETE_BOWL: case MAT_METAL_STEEL: case MAT_BRICK: return 2;
            case MAT_ROAD_MARKED: case MAT_SKATELITE: case MAT_CURB_YELLOW: case MAT_CURB_RED: case MAT_POOL_TILE: case MAT_PAVERS: return 1;
            default: return 0;
            }
        };
        int layer = 0;
        for (const auto& sb : m_opaqueStatic) {
            const int want = layerOf(sb.batch->matId);
            if (want != layer) {
                if (layer == 0) glEnable(GL_POLYGON_OFFSET_FILL);
                if (want == 0) glDisable(GL_POLYGON_OFFSET_FILL);
                else glPolygonOffset(0.01f * want, 2.0f * want);
                layer = want;
            }
            submitPbr(sb.batch->mesh, sb.batch->model, sb.batch->mat);
        }
        if (layer != 0) glDisable(GL_POLYGON_OFFSET_FILL);
        // 3) Alpha-cutout foliage/fences AFTER opaque (never disables Early-Z for opaque geometry)
        for (const auto& sb : m_cutoutStatic) {
            submitPbr(sb.batch->mesh, sb.batch->model, sb.batch->mat);
        }
    }

    // 2b. Early-Z Post-Opaque Rayleigh/Mie Sky Dome + Pre-Baked 256x256 Cloud LUT!
    // Drawn AFTER opaque geometry with GL_LEQUAL so Early-Z rejects 55-75% of sky pixels for FREE!
    {
        st.setCullBack(false);
        st.setDepthMask(false);
        glDepthFunc(GL_LEQUAL);

        Mat4 viewNoTrans = view;
        viewNoTrans(3, 0) = 0.0f;
        viewNoTrans(3, 1) = 0.0f;
        viewNoTrans(3, 2) = 0.0f;
        Mat4 skyVP = Mat4::mul(proj, viewNoTrans);

        st.useProg(m_sky.prog);
        st.bindTex(0, m_cloudLutTex);
        m_sky.setMat4(m_skyLoc.vp, skyVP);
        m_sky.setI(m_skyLoc.cloudQuality, (int)m_cfg.cloudQuality);
        m_sky.setVec3(m_skyLoc.sunDir, atmo.sunDir);
        m_sky.setVec3(m_skyLoc.sunColor, atmo.sunColor);
        m_sky.setVec3(m_skyLoc.skyZenith, atmo.skyZenith);
        m_sky.setVec3(m_skyLoc.skyHorizon, atmo.skyHorizon);
        m_sky.setVec3(m_skyLoc.skySunGlow, atmo.skySunGlow);
        m_sky.setVec3(m_skyLoc.groundBounce, atmo.groundBounce);
        m_sky.setF(m_skyLoc.time, timeSec);
        m_sky.setF(m_skyLoc.cloudDensity, atmo.cloudDensity);
        st.drawMesh(m_skyCube, dc, tris);

        glDepthFunc(GL_LESS);
        st.setDepthMask(true);
    }

    // 2c. Dynamic World Decals (Skid Marks, Grind Scrapes & Reflective Coastal Wet Puddles)
    drawDecalsPass(world, decals, vp, camFrustum, cam.pos, drawDist, atmo, timeSec, st, dc, tris);

    // 2d. Projected Soft Contact Shadow beneath Skateboard/Skater
    {
        Vec3 shadowPos = {skater.pos.x, skater.groundHeight + 0.018f, skater.pos.z};
        float heightAbove = std::max(0.0f, skater.pos.y - skater.groundHeight);
        if (heightAbove < 8.0f) {
            Vec3 up = skater.supportNormal.len2() > 0.1f ? skater.supportNormal.normalized() : Vec3(0, 1, 0);
            Vec3 rawFwd = fwdFromYaw(skater.yaw);
            Vec3 fwd = rawFwd.projectOnPlane(up);
            if (fwd.len2() < 1e-4f) fwd = Vec3(1, 0, 0).projectOnPlane(up);
            fwd = fwd.normalized();
            Vec3 right = fwd.cross(up).normalized();

            float spread = 1.0f + heightAbove * 0.42f;
            float lenX = 1.25f * spread;
            float widZ = 0.80f * spread;
            float opacity = 0.56f * std::exp(-heightAbove * 0.48f);
            float softness = clampf(heightAbove * 0.25f, 0.0f, 0.75f);

            Mat4 basis = Mat4::fromBasis(fwd, up, right, shadowPos);
            Mat4 model = Mat4::mul(basis, Mat4::scale({lenX, 1.0f, widZ}));

            st.setCullBack(false);
            st.setBlend(1);
            st.setDepthMask(false);
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(-2.0f, -2.0f);

            st.useProg(m_contact.prog);
            m_contact.setMat4(m_contactLoc.mvp, Mat4::mul(vp, model));
            m_contact.setF(m_contactLoc.opacity, opacity);
            m_contact.setF(m_contactLoc.softness, softness);
            st.drawMesh(m_contactQuad, dc, tris);

            glDisable(GL_POLYGON_OFFSET_FILL);
            st.setDepthMask(true);
            st.setBlend(0);
        }
    }

    // 2e. Quality-Tiered Animated Coastal Ocean Water
    if (!world.waterBatches().empty()) {
        st.setCullBack(false);
        st.setBlend(1);
        st.useProg(m_water.prog);
        m_water.setI(m_waterLoc.waterQuality, (int)m_cfg.waterQuality);
        m_water.setVec3(m_waterLoc.camPos, cam.pos);
        m_water.setVec3(m_waterLoc.sunDir, atmo.sunDir);
        m_water.setVec3(m_waterLoc.sunColor, atmo.sunColor);
        m_water.setVec3(m_waterLoc.skyZenith, atmo.skyZenith);
        m_water.setVec3(m_waterLoc.skyHorizon, atmo.skyHorizon);
        m_water.setVec3(m_waterLoc.skySunGlow, atmo.skySunGlow);
        m_water.setVec3(m_waterLoc.fogColor, atmo.fogColor);
        m_water.setVec3(m_waterLoc.fogSunColor, atmo.fogSunColor);
        m_water.setF(m_waterLoc.fogDensity, atmo.fogDensity);
        m_water.setF(m_waterLoc.time, timeSec);
        glUniform4fv(m_waterLoc.splash, 1, &m_splash.x);
        const int wakes = std::min((int)m_wakes.size(), 6);
        m_water.setI(m_waterLoc.wakes, wakes);
        if (wakes > 0) glUniform4fv(m_waterLoc.wake, wakes, &m_wakes[0].x);

        for (const auto& wb : world.waterBatches()) {
            if (!wb.mesh.valid()) continue;
            if (wb.worldBounds.valid() && !camFrustum.intersects(wb.worldBounds)) continue;
            st.bindTex(0, wb.mat.normalTex ? wb.mat.normalTex : m_flatNormTex);
            m_water.setI(m_waterLoc.hasNormal, wb.mat.normalTex ? 1 : 0);
            m_water.setI(m_waterLoc.hasShore, wb.mat.ormTex ? 1 : 0);
            st.bindTex(1, wb.mat.ormTex ? wb.mat.ormTex : m_whiteTex);
            m_water.setMat4(m_waterLoc.mvp, Mat4::mul(vp, wb.model));
            m_water.setMat4(m_waterLoc.model, wb.model);
            st.drawMesh(wb.mesh, dc, tris);
        }
        st.setBlend(0);
    }

    // 2e2. Translucent dynamic items (Object Dropper hologram shells, Hill Bomb glowing gate beacons)
    //      Drawn AFTER opaque + sky + decals + ocean so alpha blends cleanly over sky & water!
    {
        bool anyTranslucent = false;
        for (const auto& sd : m_sortedDyn) {
            if (sd.item->mat.alpha >= 0.99f) continue;
            if (!anyTranslucent) {
                st.useProg(m_lit.prog);
                st.setDepthTest(true);
                st.setDepthMask(false);
                st.setBlend(1);
                anyTranslucent = true;
            }
            bindPbrMaterial(sd.item->mat, st);
            m_lit.setMat4(m_litLoc.mvp, Mat4::mul(vp, sd.item->model));
            m_lit.setMat4(m_litLoc.model, sd.item->model);
            float nm[9];
            sd.item->model.normalMat3(nm);
            m_lit.setMat3(m_litLoc.normalMat, nm);
            st.drawMesh(*sd.item->mesh, dc, tris);
        }
        std::sort(m_clearStatic.begin(), m_clearStatic.end(), [](const SortedStatic& a, const SortedStatic& b) { return a.sortKey < b.sortKey; });
        for (const auto& ss : m_clearStatic) {
            if (!anyTranslucent) {
                st.useProg(m_lit.prog);
                st.setDepthTest(true);
                st.setDepthMask(false);
                st.setBlend(1);
                anyTranslucent = true;
            }
            const Mat4 one;
            const float nm[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            const bool flat = ss.batch->matId == MAT_WAX || ss.batch->matId == MAT_STENCIL;      // lies on another surface
            if (flat) { glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-1.0f, -3.0f); }
            bindPbrMaterial(ss.batch->mat, st);
            m_lit.setMat4(m_litLoc.mvp, vp);
            m_lit.setMat4(m_litLoc.model, one);
            m_lit.setMat3(m_litLoc.normalMat, nm);
            st.drawMesh(ss.batch->mesh, dc, tris);
            if (flat) glDisable(GL_POLYGON_OFFSET_FILL);
        }
        if (anyTranslucent) {
            st.setDepthMask(true);
            st.setBlend(0);
        }
    }

    // 2f. Particles (Soft billowing dust plumes + Streaked incandescent metal grind sparks)
    if (!particles.alphaVerts.empty() || !particles.addVerts.empty()) {
        st.setCullBack(false);
        st.setDepthMask(false);
        st.useProg(m_point.prog);
        m_point.setMat4(m_pointLoc.vp, vp);
        m_point.setF(m_pointLoc.viewportH, (float)m_sceneH);

        if (!particles.alphaVerts.empty()) {
            st.setBlend(1);
            m_point.setF(m_pointLoc.coreBoost, 0.0f);
            particles.flushAlpha();
            dc++;
        }
        if (!particles.addVerts.empty()) {
            st.setBlend(2);
            m_point.setF(m_pointLoc.coreBoost, 2.8f);
            particles.flushAdditive();
            dc++;
        }
        st.vao = 0; // SpriteBatch bound its own VAO
        st.setDepthMask(true);
        st.setBlend(0);
    }

    // ---- Pass 3a: Half-Res SSAO + Separable Edge-Preserving Bilateral Blur ----
    st.setDepthTest(false);
    st.setCullBack(false);
    st.setBlend(0);

    const bool runSsao = (m_cfg.ssaoEnabled && m_ssaoActive && m_sceneFbo.depthTex && m_ssaoFbo.fbo && m_ssaoBlurFbo.fbo);
    if (runSsao) {
        const float tanHalfFov = std::tan(fovy * 0.5f);
        // Half-res SSAO pass (samples full-res non-compare depthTex; m_sceneFbo is now unbound -> zero feedback!)
        m_ssaoFbo.bind();
        st.useProg(m_ssao.prog);
        st.bindTex(0, m_sceneFbo.depthTex);
        m_ssao.setVec2(m_ssaoLoc.projScale, tanHalfFov * aspect, tanHalfFov);
        m_ssao.setF(m_ssaoLoc.nearP, kNear);
        m_ssao.setF(m_ssaoLoc.farP, kFar);
        m_ssao.setF(m_ssaoLoc.strength, 1.35f);
        drawFSQ(st, dc, tris);

        // Separable Horizontal Bilateral Blur: m_ssaoFbo -> m_ssaoBlurFbo
        m_ssaoBlurFbo.bind();
        st.useProg(m_ssaoBlur.prog);
        st.bindTex(0, m_ssaoFbo.tex);
        m_ssaoBlur.setVec2(m_ssaoBlurLoc.texelDir, 1.0f / (float)m_ssaoFbo.w, 0.0f);
        drawFSQ(st, dc, tris);

        // Separable Vertical Bilateral Blur: m_ssaoBlurFbo -> m_ssaoFbo
        m_ssaoFbo.bind();
        st.bindTex(0, m_ssaoBlurFbo.tex);
        m_ssaoBlur.setVec2(m_ssaoBlurLoc.texelDir, 0.0f, 1.0f / (float)m_ssaoBlurFbo.h);
        drawFSQ(st, dc, tris);
    }

    // ---- Pass 3b: Quality-Tiered Depthless Dual-Kawase HDR Bloom ----
    const bool runBloom = (m_activeBloomMips >= 2 && m_cfg.bloomEnabled && atmo.bloomAmt > 0.005f);
    if (runBloom) {
        // 5-tap Karis NaN-safe prefilter -> mip[0]
        m_bloomMips[0].bind();
        st.useProg(m_bloomPre.prog);
        st.bindTex(0, m_sceneFbo.tex);
        m_bloomPre.setVec2(m_bloomPreLoc.texelSize, 1.0f / (float)m_sceneFbo.w, 1.0f / (float)m_sceneFbo.h);
        m_bloomPre.setF(m_bloomPreLoc.threshold, 1.38f);
        m_bloomPre.setF(m_bloomPreLoc.knee, 0.45f);
        drawFSQ(st, dc, tris);

        // Downsample chain mip[0] -> ... -> mip[activeBloomMips-1]
        st.useProg(m_bloomDown.prog);
        for (int i = 1; i < m_activeBloomMips; ++i) {
            m_bloomMips[i].bind();
            st.bindTex(0, m_bloomMips[i - 1].tex);
            m_bloomDown.setVec2(m_bloomDownLoc.halfPixel,
                                0.5f / (float)m_bloomMips[i - 1].w,
                                0.5f / (float)m_bloomMips[i - 1].h);
            drawFSQ(st, dc, tris);
        }

        // Additive tent upsample back to mip[0]
        st.setBlend(3); // GL_ONE, GL_ONE
        st.useProg(m_bloomUp.prog);
        for (int i = m_activeBloomMips - 1; i >= 1; --i) {
            m_bloomMips[i - 1].bind();
            st.bindTex(0, m_bloomMips[i].tex);
            m_bloomUp.setVec2(m_bloomUpLoc.halfPixel,
                              0.5f / (float)m_bloomMips[i].w,
                              0.5f / (float)m_bloomMips[i].h);
            m_bloomUp.setF(m_bloomUpLoc.weight, 0.82f);
            drawFSQ(st, dc, tris);
        }
        st.setBlend(0);
    }

    // ---- Pass 4: Fused Single-Pass Post-FX + Inline FXAA + SSAO + Motion Blur + Sun Shafts ----
    FBO::bindDefault(m_width, m_height);
    st.useProg(m_postFused.prog);
    st.bindTex(0, m_sceneFbo.tex);
    st.bindTex(1, runBloom ? m_bloomMips[0].tex : m_blackTex);
    st.bindTex(2, runSsao  ? m_ssaoFbo.tex      : m_whiteTex);

    float fisheye   = m_cfg.fisheyeCA ? clampf(cam.fisheye, 0.0f, 0.14f) : 0.0f;
    float chromatic = m_cfg.fisheyeCA
                    ? clampf(0.0005f + fisheye * 0.022f + cam.speedNorm * 0.0014f + cam.shake * 0.0032f,
                             0.0f, 0.0038f)
                    : 0.0f;
    float vignette  = (m_cfg.filmLook == 0) ? 0.06f : (0.24f + cam.speedNorm * 0.10f + fisheye * 0.90f);
    float flash     = clampf(std::max(flashAlpha, cam.flash), 0.0f, 1.0f);

    // Speed-sense radial peripheral motion blur (> 55 km/h downhill/Mega-Ramp bombs!)
    const float speedKmh = skater.speed * 3.6f;
    const float blurSpeed = smoothstep(55.0f, 108.0f, speedKmh);
    const float blurCam   = smoothstep(0.62f, 1.00f, cam.speedNorm);
    const float motionBlurAmt = m_cfg.motionBlur ? clampf(std::max(blurSpeed, blurCam * 0.85f), 0.0f, 1.0f) : 0.0f;

    // Project sun direction into screen space for crepuscular golden-hour shafts
    Vec2 sunScreenPos(0.5f, 0.5f);
    float sunShaftStrength = 0.0f;
    {
        Vec3 camFwd = (cam.target - cam.pos).normalized();
        float sunViewDot = camFwd.dot(atmo.sunDir);
        if (sunViewDot > 0.12f && atmo.sunShaftGain > 0.01f) {
            Vec3 farSun = cam.pos + atmo.sunDir * 500.0f;
            float cx = vp(0, 0) * farSun.x + vp(1, 0) * farSun.y + vp(2, 0) * farSun.z + vp(3, 0);
            float cy = vp(0, 1) * farSun.x + vp(1, 1) * farSun.y + vp(2, 1) * farSun.z + vp(3, 1);
            float cw = vp(0, 3) * farSun.x + vp(1, 3) * farSun.y + vp(2, 3) * farSun.z + vp(3, 3);
            if (cw > 0.1f) {
                float sx = (cx / cw) * 0.5f + 0.5f;
                float sy = (cy / cw) * 0.5f + 0.5f;
                sunScreenPos = {clampf(sx, -0.35f, 1.35f), clampf(sy, -0.35f, 1.35f)};
                float offScreenDist = std::hypot(std::max(0.0f, std::fabs(sx - 0.5f) - 0.55f),
                                                 std::max(0.0f, std::fabs(sy - 0.5f) - 0.55f));
                float offFade = 1.0f - smoothstep(0.0f, 0.65f, offScreenDist);
                sunShaftStrength = atmo.sunShaftGain * smoothstep(0.12f, 0.62f, sunViewDot) * offFade;
                if (!runBloom) sunShaftStrength *= 0.45f;
            }
        }
    }
    const Vec3 sunShaftColor = atmo.skySunGlow * 0.65f + atmo.sunColor * 0.14f;

    m_postFused.setVec2(m_postLoc.sceneInvSize, 1.0f / (float)m_sceneW, 1.0f / (float)m_sceneH);
    m_postFused.setI(m_postLoc.fxaaEnabled, m_cfg.fxaaEnabled ? 1 : 0);
    m_postFused.setI(m_postLoc.ssaoEnabled, runSsao ? 1 : 0);
    m_postFused.setF(m_postLoc.bloomAmt, runBloom ? atmo.bloomAmt : 0.0f);
    m_postFused.setF(m_postLoc.distort, fisheye);
    m_postFused.setF(m_postLoc.chromatic, chromatic);
    m_postFused.setF(m_postLoc.vignette, vignette);
    m_postFused.setF(m_postLoc.exposure, atmo.exposure);
    m_postFused.setF(m_postLoc.flash, flash);
    m_postFused.setF(m_postLoc.motionBlur, motionBlurAmt);
    m_postFused.setVec2(m_postLoc.sunScreenPos, sunScreenPos);
    m_postFused.setF(m_postLoc.sunShaftStrength, sunShaftStrength);
    m_postFused.setVec3(m_postLoc.sunShaftColor, sunShaftColor);
    m_postFused.setF(m_postLoc.slowMo, m_slowMoBlend);
    m_postFused.setI(m_postLoc.filmLook, m_cfg.filmLook);
    m_postFused.setF(m_postLoc.grain, m_cfg.filmGrain);
    m_postFused.setF(m_postLoc.time, timeSec);
    m_postFused.setVec3(m_postLoc.gradeShadows, atmo.gradeShadows);
    m_postFused.setVec3(m_postLoc.gradeHighlights, atmo.gradeHighlights);
    drawFSQ(st, dc, tris);

    // Restore clean GL state for subsequent native-res 2D HUD pass
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);

    // Update PerfStats
    float dtMs = (float)std::chrono::duration<double, std::milli>(Clock::now() - tFrameStart).count();
    m_stats.drawCalls = dc;
    m_stats.triangles = tris;
    m_stats.frameMs = (m_stats.frameMs <= 0.01f) ? dtMs : (m_stats.frameMs * 0.85f + dtMs * 0.15f);
}
