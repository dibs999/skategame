// High-Performance PBR Renderer: quality-tiered HW sampler2DShadow CSM, Cook-Torrance GGX +
// fast coastal IBL, Early-Z post-opaque sky w/ pre-baked 256x256 Cloud LUT, quality-tiered ocean,
// contact shadow, zero-depth-RBO Dual-Kawase HDR bloom, fused single-pass Post-FX + inline FXAA,
// resolution scaling (HUD always native 1.0x), GL state caching, and front-to-back/material sorting.
#pragma once
#include <cstdint>
#include <vector>
#include "math3d.h"
#include "glcore.h"
#include "skater_pose.h"
#include "settings.h"
#include "world.h"

class Renderer {
public:
    struct PerfStats {
        int drawCalls = 0;
        int triangles = 0;
        float frameMs = 0.0f;
    };

    bool init(int w, int h, const GraphicsSettings& cfg = GraphicsSettings{});
    void resize(int w, int h);
    void setRoadSurface(const Material& m) { m_road[0] = m.albedoTex; m_road[1] = m.normalTex; m_road[2] = m.ormTex; }
    void setWear(GLuint tex) { m_road[3] = tex; }
    void setSplash(const Vec4& s) { m_splash = s; }                // see Game::splash
    void setWakes(const std::vector<Vec4>& w) { m_wakes = w; }     // boats under way, see boats.h
    void applySettings(const GraphicsSettings& cfg);
    void destroy();

    void renderFrame(const World& world,
                     const std::vector<DrawItem>& dynamicItems,
                     const SkaterRenderState& skater,
                     const CameraRenderState& cam,
                     TimeOfDay tod,
                     float timeSec,
                     SpriteBatch& particles,
                     float flashAlpha,
                     const GraphicsSettings& cfg,
                     const std::vector<DecalQuad>* decals = nullptr);

    PerfStats stats() const { return m_stats; }

private:
    struct AtmospherePreset {
        Vec3 sunDir;
        Vec3 sunColor;
        Vec3 skyZenith;
        Vec3 skyHorizon;
        Vec3 skySunGlow;
        Vec3 groundBounce;
        Vec3 fogColor;
        Vec3 fogSunColor;
        float fogDensity;
        float fogHeightFalloff;
        float cloudDensity;
        float exposure;
        float bloomAmt;
        float sunShaftGain;
        float floodlightIntensity;
        float floodlightRadius;
        Vec3 floodlightColor;
        Vec3 gradeShadows;
        Vec3 gradeHighlights;
    };

    // Tightly-packed dynamic world decal vertex (skids, grind scrapes, wet puddles)
    struct DecalVert {
        float x, y, z;
        float nx, ny, nz;
        float u, v;
        float r, g, b, a;
        float kind, age;
    };

    // Pre-cached GLint uniform locations (zero unordered_map<string> lookups per frame!)
    struct LitLocs {
        GLint mvp = -1, model = -1, normalMat = -1, shadowVP0 = -1, shadowVP1 = -1, uvScale = -1;
        GLint albedoTex = -1, normalTex = -1, ormTex = -1, shadowMap0 = -1, shadowMap1 = -1;
        GLint color = -1, roughness = -1, metallic = -1, emissive = -1, normalStrength = -1, alpha = -1;
        GLint grain = -1, worldScale = -1, wind = -1, roadC = -1, roadN = -1, roadO = -1, wear = -1;
        GLint hasAlbedo = -1, hasNormal = -1, hasOrm = -1, alphaCutout = -1, unlit = -1;
        GLint shadowQuality = -1, useNormalMaps = -1, shadowTexel0 = -1, shadowTexel1 = -1;
        GLint sunDir = -1, sunColor = -1, camPos = -1;
        GLint skyZenith = -1, skyHorizon = -1, skySunGlow = -1, groundBounce = -1;
        GLint fogColor = -1, fogSunColor = -1, fogDensity = -1, fogHeightFalloff = -1;
        GLint lightCount = -1, lightRadius = -1;
        GLint lightPos[8]   = {-1,-1,-1,-1,-1,-1,-1,-1};
        GLint lightColor[8] = {-1,-1,-1,-1,-1,-1,-1,-1};
    };
    struct DepthOpaqueLocs { GLint mvp = -1; };
    struct DepthCutoutLocs { GLint mvp = -1, uvScale = -1, albedoTex = -1; };
    struct SkyLocs {
        GLint vp = -1, cloudTex = -1, cloudQuality = -1;
        GLint sunDir = -1, sunColor = -1, skyZenith = -1, skyHorizon = -1;
        GLint skySunGlow = -1, groundBounce = -1, time = -1, cloudDensity = -1;
    };
    struct WaterLocs {
        GLint mvp = -1, model = -1, time = -1, normalTex = -1, hasNormal = -1;
        GLint waterQuality = -1, shore = -1, hasShore = -1, wake = -1, wakes = -1, splash = -1, camPos = -1, sunDir = -1, sunColor = -1;
        GLint skyZenith = -1, skyHorizon = -1, skySunGlow = -1;
        GLint fogColor = -1, fogSunColor = -1, fogDensity = -1;
    };
    struct ContactLocs { GLint mvp = -1, opacity = -1, softness = -1; };
    struct PointLocs   { GLint vp = -1, viewportH = -1, coreBoost = -1; };
    struct DecalLocs {
        GLint vp = -1, camPos = -1, sunDir = -1, sunColor = -1;
        GLint skyZenith = -1, skyHorizon = -1, skySunGlow = -1;
        GLint fogColor = -1, fogSunColor = -1, fogDensity = -1, time = -1;
    };
    struct SsaoLocs {
        GLint depthTex = -1, projScale = -1, nearP = -1, farP = -1, strength = -1;
    };
    struct SsaoBlurLocs { GLint tex = -1, texelDir = -1; };
    struct BloomPreLocs  { GLint tex = -1, texelSize = -1, threshold = -1, knee = -1; };
    struct BloomDownLocs { GLint tex = -1, halfPixel = -1; };
    struct BloomUpLocs   { GLint tex = -1, halfPixel = -1, weight = -1; };
    struct PostLocs {
        GLint scene = -1, bloom = -1, ssao = -1, sceneInvSize = -1;
        GLint fxaaEnabled = -1, ssaoEnabled = -1;
        GLint bloomAmt = -1, distort = -1, chromatic = -1, vignette = -1;
        GLint exposure = -1, flash = -1, motionBlur = -1;
        GLint sunScreenPos = -1, sunShaftStrength = -1, sunShaftColor = -1;
        GLint slowMo = -1, time = -1;
        GLint filmLook = -1, grain = -1;
        GLint gradeShadows = -1, gradeHighlights = -1;
    };

    // Lightweight per-frame GL & PBR material state cache (eliminates redundant GL calls)
    struct StateCache {
        GLuint prog = 0;
        GLuint vao = 0;
        GLuint tex[9] = {};
        int activeUnit = -1;
        int cullBack = -1;   // -1 unknown, 0 disabled, 1 enabled(BACK)
        int blendMode = -1;  // -1 unknown, 0 off, 1 alpha, 2 additive, 3 one_one
        int depthTest = -1;
        int depthMask = -1;

        bool matValid = false;
        GLuint matAlbedo = 0, matNormal = 0, matOrm = 0;
        Vec3 matColor{0, 0, 0};
        float matRough = -1.0f, matMetal = -1.0f, matUvScale = -1.0f;
        int matGrain = -99;
        float matWorld = -1.0f;
        float matEmissive = -1.0f, matNormStr = -1.0f, matAlpha = -1.0f;
        bool matHasAlbedo = false, matHasNormal = false, matHasOrm = false;
        bool matCutout = false, matUnlit = false;

        void reset() {
            prog = 0; vao = 0;
            for (GLuint& t : tex) t = 0;
            activeUnit = -1; cullBack = -1; blendMode = -1; depthTest = -1; depthMask = -1;
            matValid = false;
        }
        void useProg(GLuint p) {
            if (prog != p) { glUseProgram(p); prog = p; matValid = false; }
        }
        void bindTex(int unit, GLuint id) {
            if (tex[unit] == id) return;
            if (activeUnit != unit) { glActiveTexture(GL_TEXTURE0 + (GLenum)unit); activeUnit = unit; }
            glBindTexture(GL_TEXTURE_2D, id);
            tex[unit] = id;
        }
        void setCullBack(bool enable) {
            int want = enable ? 1 : 0;
            if (cullBack == want) return;
            if (enable) { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }
            else glDisable(GL_CULL_FACE);
            cullBack = want;
        }
        void setBlend(int mode) {
            if (blendMode == mode) return;
            if (mode == 0) {
                glDisable(GL_BLEND);
            } else {
                if (blendMode <= 0) glEnable(GL_BLEND);
                if (mode == 1) glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                else if (mode == 2) glBlendFunc(GL_SRC_ALPHA, GL_ONE);
                else glBlendFunc(GL_ONE, GL_ONE);
            }
            blendMode = mode;
        }
        void setDepthTest(bool enable) {
            int want = enable ? 1 : 0;
            if (depthTest == want) return;
            if (enable) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
            depthTest = want;
        }
        void setDepthMask(bool write) {
            int want = write ? 1 : 0;
            if (depthMask == want) return;
            glDepthMask(write ? GL_TRUE : GL_FALSE);
            depthMask = want;
        }
        void drawMesh(const Mesh& m, int& dc, int& tris) {
            if (!m.valid()) return;
            if (vao != m.vao) { glBindVertexArray(m.vao); vao = m.vao; }
            glDrawElements(GL_TRIANGLES, m.count, GL_UNSIGNED_INT, nullptr);
            dc++;
            tris += m.count / 3;
        }
    };

    struct SortedStatic {
        const DrawBatch* batch = nullptr;
        uint32_t sortKey = 0;
    };
    struct SortedDyn {
        const DrawItem* item = nullptr;
        uint32_t sortKey = 0;
    };

    static AtmospherePreset presetFor(TimeOfDay tod);
    static Mat4 computeCascadeVP(const Vec3& focusPos, const Vec3& sunDir,
                                 float halfSize, int shadowRes, float zRange);
    static float dist2ToAABB(const Vec3& p, const AABB& b);

    void cacheUniforms();
    void rebuildScreenFBOs();
    void rebuildShadowFBOs();
    void buildCloudLutTexture();
    void buildDummyShadowTexture();
    void ensureScenicPuddles(const World& world);
    void appendDecalQuad(const DecalQuad& q, const Frustum& frustum,
                         const Vec3& camPos, float maxDist2) const;
    void drawDecalsPass(const World& world, const std::vector<DecalQuad>* decals,
                        const Mat4& vp, const Frustum& frustum, const Vec3& camPos,
                        float drawDist, const AtmospherePreset& atmo, float timeSec,
                        StateCache& st, int& dc, int& tris);
    void drawFSQ(StateCache& st, int& dc, int& tris) const;
    void drawShadowPass(const FBO& shadowFbo, const Mat4& shadowVP, bool isFarCascade,
                        const World& world, const std::vector<DrawItem>& dynamicItems,
                        StateCache& st, int& dc, int& tris) const;
    void bindPbrMaterial(const Material& mat, StateCache& st) const;

    int m_width = 1280;
    int m_height = 720;
    int m_sceneW = 1280;
    int m_sceneH = 720;
    bool m_initialized = false;
    bool m_ssaoActive = false;
    float m_slowMoBlend = 0.0f;
    GraphicsSettings m_cfg;
    PerfStats m_stats;

    // Shaders & cached uniform handles
    Shader m_lit;         LitLocs         m_litLoc;
    Shader m_depthOpaque; DepthOpaqueLocs m_depthOpLoc;
    Shader m_depthCutout; DepthCutoutLocs m_depthCutLoc;
    Shader m_sky;         SkyLocs         m_skyLoc;
    Shader m_water;       WaterLocs       m_waterLoc;
    Shader m_contact;     ContactLocs     m_contactLoc;
    Shader m_point;       PointLocs       m_pointLoc;
    Shader m_decal;       DecalLocs       m_decalLoc;
    Shader m_ssao;        SsaoLocs        m_ssaoLoc;
    Shader m_ssaoBlur;    SsaoBlurLocs    m_ssaoBlurLoc;
    Shader m_bloomPre;    BloomPreLocs    m_bloomPreLoc;
    Shader m_bloomDown;   BloomDownLocs   m_bloomDownLoc;
    Shader m_bloomUp;     BloomUpLocs     m_bloomUpLoc;
    Shader m_postFused;   PostLocs        m_postLoc;

    // Framebuffers (zero m_postFbo; bloom & SSAO targets allocated with withDepth=false!)
    static constexpr int MAX_BLOOM_MIPS = 4;
    int m_shadowRes0 = 1024;
    int m_shadowRes1 = 0;
    int m_activeBloomMips = 2;

    FBO m_shadow0;
    FBO m_shadow1;
    FBO m_sceneFbo;
    FBO m_ssaoFbo;
    FBO m_ssaoBlurFbo;
    FBO m_bloomMips[MAX_BLOOM_MIPS];

    // Internal meshes, persistent decal VBO & fallback/LUT textures
    Mesh m_skyCube;
    Mesh m_contactQuad;
    GLuint m_fsqVao = 0;
    GLuint m_fsqVbo = 0;
    GLuint m_decalVao = 0;
    GLuint m_decalVbo = 0;
    size_t m_decalVboCap = 0;
    GLuint m_whiteTex = 0;
    float m_windTime = 0.0f;
    std::vector<Vec4> m_wakes;
    Vec4 m_splash{0, 0, 99.0f, 0};
    GLuint m_road[4] = {0, 0, 0, 0};   // asphalt under every road marking (owned by the material library)
    GLuint m_flatNormTex = 0;
    GLuint m_defaultOrmTex = 0;
    GLuint m_blackTex = 0;
    GLuint m_dummyShadowTex = 0;
    GLuint m_cloudLutTex = 0;

    // Curated scenic coastal/fountain wet puddles cached per-world
    const void* m_puddleWorldTag = nullptr;
    size_t m_puddleBatchCount = 0;
    std::vector<DecalQuad> m_staticPuddles;

    // Pre-reserved per-frame scratch buffers (ZERO per-frame heap allocations!)
    mutable std::vector<int> m_lightOrder;
    mutable std::vector<SortedStatic> m_opaqueStatic;
    mutable std::vector<SortedStatic> m_cutoutStatic;
    mutable std::vector<SortedStatic> m_clearStatic;
    mutable std::vector<SortedDyn> m_sortedDyn;
    mutable std::vector<const DrawBatch*> m_shadowStaticOp;
    mutable std::vector<const DrawBatch*> m_shadowStaticCut;
    mutable std::vector<const DrawItem*> m_shadowDynOp;
    mutable std::vector<const DrawItem*> m_shadowDynCut;
    mutable std::vector<DecalVert> m_decalVerts;
};
