// Portable OpenGL 3.3 Core + OpenGL ES 3.0 / WebGL2 helpers:
// Shader (with auto version/precision preamble + uniform cache), PBR Vertex/Material,
// Mesh (with AABB), Texture, FBO (WebGL2/GL3 safe), SpriteBatch, QuadBatch, LineBatch.
#pragma once

#ifdef __EMSCRIPTEN__
#include <GLES3/gl3.h>
#include <emscripten/html5.h>
#else
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#endif
#include <GL/glew.h>
#endif

#include <cstdio>
#include <cstring>
#include <cmath>
#include <cstddef>
#include <vector>
#include <string>
#include <unordered_map>
#include "math3d.h"

#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#endif
#ifndef GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif

// ---- Capability helpers ----
inline bool glHasExtension(const char* extName) {
    if (!extName) return false;
    GLint n = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &n);
    for (GLint i = 0; i < n; i++) {
        const char* e = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, (GLuint)i));
        if (e && std::strcmp(e, extName) == 0) return true;
    }
    return false;
}

inline float glMaxAnisotropy() {
    static float cached = -1.0f;
    if (cached >= 0.0f) return cached;
#ifdef __EMSCRIPTEN__
    auto ctx = emscripten_webgl_get_current_context();
    if (emscripten_webgl_enable_extension(ctx, "EXT_texture_filter_anisotropic") ||
        emscripten_webgl_enable_extension(ctx, "WEBKIT_EXT_texture_filter_anisotropic")) {
        float m = 1.0f;
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &m);
        glGetError();
        cached = clampf(m, 1.0f, 8.0f);
    } else {
        cached = 1.0f;
    }
#else
    if (glHasExtension("GL_EXT_texture_filter_anisotropic") ||
        glHasExtension("GL_ARB_texture_filter_anisotropic")) {
        float m = 1.0f;
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &m);
        glGetError();
        cached = clampf(m, 1.0f, 8.0f);
    } else {
        cached = 1.0f;
    }
#endif
    return cached;
}

// ---- PBR Vertex (64 bytes, tightly packed) ----
struct Vertex {
    Vec3 pos{0, 0, 0};
    Vec3 norm{0, 1, 0};
    Vec2 uv{0, 0};
    Vec4 col{1, 1, 1, 1};       // rgb = vertex tint, a = baked vertex AO
    Vec4 tangent{1, 0, 0, 1};   // xyz = tangent, w = bitangent handedness (+1 / -1)
};

// ---- Shader (auto GL 3.30 core / GLES 3.00 es preamble + uniform cache) ----
struct Shader {
    GLuint prog = 0;
    mutable std::unordered_map<std::string, GLint> ucache;

    static std::string preprocess(const char* src) {
        if (!src) return {};
        // Skip leading whitespace / blank lines (strict GLSL ES 3.00 rejects text before #version)
        const char* p = src;
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
        // Strip an existing #version line if present so we inject the target profile cleanly
        if (std::strncmp(p, "#version", 8) == 0) {
            while (*p && *p != '\n') ++p;
            if (*p == '\n') ++p;
        }
#ifdef __EMSCRIPTEN__
        std::string out = "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\nprecision highp sampler2DShadow;\n";
#else
        std::string out = "#version 330 core\n";
#endif
        out += p;
        return out;
    }

    bool compile(const char* vs, const char* fs) {
        destroy();
        std::string vsrc = preprocess(vs);
        std::string fsrc = preprocess(fs);
        const char* vp = vsrc.c_str();
        const char* fp = fsrc.c_str();

        GLuint v = glCreateShader(GL_VERTEX_SHADER);
        glShaderSource(v, 1, &vp, nullptr);
        glCompileShader(v);
        if (!check(v, "vertex")) { glDeleteShader(v); return false; }

        GLuint f = glCreateShader(GL_FRAGMENT_SHADER);
        glShaderSource(f, 1, &fp, nullptr);
        glCompileShader(f);
        if (!check(f, "fragment")) { glDeleteShader(v); glDeleteShader(f); return false; }

        prog = glCreateProgram();
        glAttachShader(prog, v);
        glAttachShader(prog, f);
        glLinkProgram(prog);
        glDeleteShader(v);
        glDeleteShader(f);

        GLint ok = 0;
        glGetProgramiv(prog, GL_LINK_STATUS, &ok);
        if (!ok) {
            char log[2048];
            glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
            fprintf(stderr, "shader link error: %s\n", log);
            glDeleteProgram(prog);
            prog = 0;
            return false;
        }
        return true;
    }

    static bool check(GLuint s, const char* what) {
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[2048];
            glGetShaderInfoLog(s, sizeof(log), nullptr, log);
            fprintf(stderr, "%s shader compile error: %s\n", what, log);
            return false;
        }
        return true;
    }

    void destroy() {
        if (prog) { glDeleteProgram(prog); prog = 0; }
        ucache.clear();
    }

    void use() const { glUseProgram(prog); }

    GLint loc(const char* n) const {
        auto it = ucache.find(n);
        if (it != ucache.end()) return it->second;
        GLint l = glGetUniformLocation(prog, n);
        ucache.emplace(n, l);
        return l;
    }

    // Fast pre-cached GLint location setters (zero string alloc/hash in hot loops)
    void setMat4(GLint l, const Mat4& m) const { if (l >= 0) glUniformMatrix4fv(l, 1, GL_FALSE, m.m); }
    void setMat3(GLint l, const float m[9]) const { if (l >= 0) glUniformMatrix3fv(l, 1, GL_FALSE, m); }
    void setVec4(GLint l, const Vec4& v) const { if (l >= 0) glUniform4f(l, v.x, v.y, v.z, v.w); }
    void setVec3(GLint l, const Vec3& v) const { if (l >= 0) glUniform3f(l, v.x, v.y, v.z); }
    void setVec2(GLint l, float x, float y) const { if (l >= 0) glUniform2f(l, x, y); }
    void setVec2(GLint l, const Vec2& v) const { if (l >= 0) glUniform2f(l, v.x, v.y); }
    void setF(GLint l, float v) const { if (l >= 0) glUniform1f(l, v); }
    void setI(GLint l, int v) const { if (l >= 0) glUniform1i(l, v); }
    void setBool(GLint l, bool v) const { if (l >= 0) glUniform1i(l, v ? 1 : 0); }

    // Name-based setters (backward-compatible)
    void setMat4(const char* n, const Mat4& m) const { setMat4(loc(n), m); }
    void setMat3(const char* n, const float m[9]) const { setMat3(loc(n), m); }
    void setVec4(const char* n, const Vec4& v) const { setVec4(loc(n), v); }
    void setVec3(const char* n, const Vec3& v) const { setVec3(loc(n), v); }
    void setVec2(const char* n, float x, float y) const { setVec2(loc(n), x, y); }
    void setVec2(const char* n, const Vec2& v) const { setVec2(loc(n), v); }
    void setF(const char* n, float v) const { setF(loc(n), v); }
    void setI(const char* n, int v) const { setI(loc(n), v); }
    void setBool(const char* n, bool v) const { setBool(loc(n), v); }
};

// ---- PBR Material ----
struct Material {
    GLuint albedoTex = 0;
    GLuint normalTex = 0;
    GLuint ormTex = 0;          // R = AO, G = Roughness, B = Metallic
    Vec3 color{1.0f, 1.0f, 1.0f};
    float roughness = 0.7f;
    float metallic = 0.0f;
    float uvScale = 1.0f;
    float emissive = 0.0f;
    float normalStrength = 1.0f;
    int grain = 0;              // -1 moving things, 0 static, 1 road (markings over asphalt), 3 skin, 4 clear glass, 5 foliage
    float worldScale = 0.0f;    // > 0: picture laid out in world space, tiles per metre
    float alpha = 1.0f;
    bool alphaCutout = false;
    bool doubleSided = false;
    bool unlit = false;
    bool isWater = false;
    bool castShadow = true;
};

// ---- Mesh (indexed triangles + automatic local AABB + dynamic skinning updates) ----
struct Mesh {
    GLuint vao = 0, vbo = 0, ebo = 0;
    GLsizei count = 0;
    size_t vboCapacity = 0;
    bool isDynamic = false;
    AABB bounds;

    bool valid() const { return vao != 0 && count > 0; }

    void upload(const std::vector<Vertex>& verts, const std::vector<unsigned>& idx, bool dynamic = false) {
        bounds.reset();
        for (const auto& vt : verts) bounds.expand(vt.pos);
        if (!vao) {
            glGenVertexArrays(1, &vao);
            glGenBuffers(1, &vbo);
            glGenBuffers(1, &ebo);
        }
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        const size_t vbytes = verts.size() * sizeof(Vertex);
        const GLenum usage = dynamic ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW;
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vbytes, verts.data(), usage);
        vboCapacity = vbytes;
        isDynamic = dynamic;

        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(idx.size() * sizeof(unsigned)), idx.data(), GL_STATIC_DRAW);

        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, pos));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, norm));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, uv));
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, col));
        glEnableVertexAttribArray(4);
        glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, tangent));

        glBindVertexArray(0);
        count = (GLsizei)idx.size();
    }

    // Zero-reallocation dynamic vertex stream update (CPU-skinned skater mesh, dynamic decals)
    void updateVertices(const std::vector<Vertex>& verts) {
        if (!vao || !vbo || verts.empty()) return;
        bounds.reset();
        for (const auto& vt : verts) bounds.expand(vt.pos);
        const size_t vbytes = verts.size() * sizeof(Vertex);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        if (!isDynamic || vbytes > vboCapacity) {
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vbytes, verts.data(), GL_DYNAMIC_DRAW);
            vboCapacity = vbytes;
            isDynamic = true;
        } else {
            glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)vbytes, verts.data());
        }
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }

    void draw() const {
        if (!vao || count <= 0) return;
        glBindVertexArray(vao);
        glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT, nullptr);
    }

    void destroy() {
        if (ebo) { glDeleteBuffers(1, &ebo); ebo = 0; }
        if (vbo) { glDeleteBuffers(1, &vbo); vbo = 0; }
        if (vao) { glDeleteVertexArrays(1, &vao); vao = 0; }
        count = 0;
        vboCapacity = 0;
        isDynamic = false;
        bounds.reset();
    }
};

// Dynamic draw submission item (used by skater/board/props renderer)
struct DrawItem {
    const Mesh* mesh = nullptr;
    Mat4 model;
    Material mat;
    AABB worldBounds;
    bool hasBounds = false;
    bool castShadow = true;
    uint8_t lodTier = 0;        // 0=MACRO, 1=OBSTACLE, 2=DETAIL
    bool castShadowFar = true;  // false for tiny parts skipped in far cascade (bolts, laces, bearings)
    uint32_t matSortKey = 0;    // optional material batch sort key
};

// Dynamic world decal quad (powerslide skidmarks, grind scuffs, reflective wet puddles)
struct DecalQuad {
    Vec3  pos{0.0f, 0.0f, 0.0f};
    Vec3  normal{0.0f, 1.0f, 0.0f};
    Vec3  fwd{1.0f, 0.0f, 0.0f};
    float halfW = 0.25f;
    float halfL = 0.5f;
    Vec4  color{1.0f, 1.0f, 1.0f, 1.0f};
    int   kind  = 0;            // 0=skid, 1=grind, 2=puddle
    float age   = 0.0f;
};

// ---- WebGL2 + GL 3.3 Safe Texture ----
struct Texture {
    GLuint id = 0;
    int w = 0, h = 0;

    static Texture createRGBA(int w_, int h_, const unsigned char* rgba,
                              bool mipmaps = true, bool clampEdge = false, bool srgb = false) {
        Texture t;
        t.w = w_;
        t.h = h_;
        glGenTextures(1, &t.id);
        glBindTexture(GL_TEXTURE_2D, t.id);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        const GLint internalFmt = srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8;
        glTexImage2D(GL_TEXTURE_2D, 0, internalFmt, w_, h_, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        GLenum wrap = clampEdge ? GL_CLAMP_TO_EDGE : GL_REPEAT;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
        if (mipmaps && w_ > 1 && h_ > 1) {
#ifdef __EMSCRIPTEN__
            if (srgb && rgba) {
                // WebGL2 / GLES 3.0 forbids glGenerateMipmap on non-color-renderable GL_SRGB8_ALPHA8:
                // generate full mip chain on CPU (fast 2x2 box filter) so WebGL2 gets zero-error HW sRGB!
                std::vector<unsigned char> prev(rgba, rgba + (size_t)w_ * (size_t)h_ * 4u);
                std::vector<unsigned char> next;
                int pw = w_, ph = h_, level = 1;
                while (pw > 1 || ph > 1) {
                    int nw = std::max(1, pw >> 1);
                    int nh = std::max(1, ph >> 1);
                    next.resize((size_t)nw * (size_t)nh * 4u);
                    for (int y = 0; y < nh; ++y) {
                        int y0 = std::min(y * 2, ph - 1);
                        int y1 = std::min(y * 2 + 1, ph - 1);
                        for (int x = 0; x < nw; ++x) {
                            int x0 = std::min(x * 2, pw - 1);
                            int x1 = std::min(x * 2 + 1, pw - 1);
                            const unsigned char* p00 = &prev[((size_t)y0 * (size_t)pw + (size_t)x0) * 4u];
                            const unsigned char* p10 = &prev[((size_t)y0 * (size_t)pw + (size_t)x1) * 4u];
                            const unsigned char* p01 = &prev[((size_t)y1 * (size_t)pw + (size_t)x0) * 4u];
                            const unsigned char* p11 = &prev[((size_t)y1 * (size_t)pw + (size_t)x1) * 4u];
                            unsigned char* dst = &next[((size_t)y * (size_t)nw + (size_t)x) * 4u];
                            for (int c = 0; c < 4; ++c) {
                                dst[c] = (unsigned char)((p00[c] + p10[c] + p01[c] + p11[c] + 2) >> 2);
                            }
                        }
                    }
                    glTexImage2D(GL_TEXTURE_2D, level, internalFmt, nw, nh, 0, GL_RGBA, GL_UNSIGNED_BYTE, next.data());
                    prev.swap(next);
                    pw = nw;
                    ph = nh;
                    ++level;
                }
            } else {
                glGenerateMipmap(GL_TEXTURE_2D);
            }
#else
            glGenerateMipmap(GL_TEXTURE_2D);
#endif
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            float aniso = glMaxAnisotropy();
            if (aniso > 1.0f) {
                glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, aniso);
            }
        } else {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        }
        glBindTexture(GL_TEXTURE_2D, 0);
        return t;
    }

    // Single-channel 8-bit R8 texture for stb_truetype font atlases & masks (GL3.3 & WebGL2 core)
    static Texture createAlphaMask(int w_, int h_, const unsigned char* alpha, bool linear = true) {
        Texture t;
        t.w = w_;
        t.h = h_;
        glGenTextures(1, &t.id);
        glBindTexture(GL_TEXTURE_2D, t.id);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, w_, h_, 0, GL_RED, GL_UNSIGNED_BYTE, alpha);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        GLenum flt = linear ? GL_LINEAR : GL_NEAREST;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, flt);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, flt);
        glBindTexture(GL_TEXTURE_2D, 0);
        return t;
    }

    void destroy() {
        if (id) { glDeleteTextures(1, &id); id = 0; }
        w = h = 0;
    }
};

inline GLuint makeTexture(int w, int h, const unsigned char* rgba,
                          bool mipmaps = true, bool clampEdge = false, bool srgb = false) {
    return Texture::createRGBA(w, h, rgba, mipmaps, clampEdge, srgb).id;
}

// ---- WebGL2 + GL 3.3 Safe Framebuffer ----
struct FBO {
    GLuint fbo = 0, tex = 0, depthTex = 0, depthRbo = 0;
    int w = 0, h = 0;
    bool isHDR = false;
    bool isDepthOnly = false;
    bool isHwCompare = false;

    void destroy() {
        if (depthRbo) { glDeleteRenderbuffers(1, &depthRbo); depthRbo = 0; }
        if (depthTex) { glDeleteTextures(1, &depthTex); depthTex = 0; }
        if (tex)      { glDeleteTextures(1, &tex); tex = 0; }
        if (fbo)      { glDeleteFramebuffers(1, &fbo); fbo = 0; }
        w = h = 0;
        isHDR = false;
        isDepthOnly = false;
        isHwCompare = false;
    }

    // Depth-only shadow FBO with optional hardware 2x2 PCF comparison (sampler2DShadow)
    bool createDepth(int w_, int h_, bool hwCompare = true) {
        destroy();
        w = std::max(1, w_);
        h = std::max(1, h_);
        isDepthOnly = true;
        isHwCompare = hwCompare;

        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);

        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0,
                     GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
        if (hwCompare) {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        } else {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
        }
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, tex, 0);

        GLenum none = GL_NONE;
        glDrawBuffers(1, &none);
        glReadBuffer(GL_NONE);
        bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (!ok) fprintf(stderr, "Depth FBO incomplete (%dx%d)\n", w, h);
        glBindTexture(GL_TEXTURE_2D, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return ok;
    }

    // Color FBO with optional HDR (RGBA16F -> RGBA8 fallback) and optional depth buffer.
    // Pass withDepth=false for bloom/post-FX targets to save VRAM & bandwidth!
    bool createColor(int w_, int h_, bool hdr, bool withDepth = true, bool withDepthTex = false) {
        destroy();
        w = std::max(1, w_);
        h = std::max(1, h_);
        isDepthOnly = false;
        isHwCompare = false;

        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);

        bool tryHdr = hdr;
#ifdef __EMSCRIPTEN__
        if (tryHdr) {
            auto ctx = emscripten_webgl_get_current_context();
            bool extOk = emscripten_webgl_enable_extension(ctx, "EXT_color_buffer_float") ||
                         emscripten_webgl_enable_extension(ctx, "EXT_color_buffer_half_float");
            if (!extOk) tryHdr = false;
        }
#endif
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        if (tryHdr) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
            isHDR = true;
        } else {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            isHDR = false;
        }
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);

        if (withDepth) {
            if (withDepthTex) {
                glGenTextures(1, &depthTex);
                glBindTexture(GL_TEXTURE_2D, depthTex);
                // GL 3.3 Core & WebGL2/GLES 3.0 safe depth texture for direct sampler2D reads (Half-Res SSAO)
                glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0,
                             GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depthTex, 0);
            } else {
                glGenRenderbuffers(1, &depthRbo);
                glBindRenderbuffer(GL_RENDERBUFFER, depthRbo);
                glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
                glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthRbo);
                glBindRenderbuffer(GL_RENDERBUFFER, 0);
            }
        }

        GLenum drawBuf = GL_COLOR_ATTACHMENT0;
        glDrawBuffers(1, &drawBuf);

        bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (!ok && isHDR) {
            // Clean fallback from RGBA16F to RGBA8
            isHDR = false;
            glBindTexture(GL_TEXTURE_2D, tex);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        }
        if (!ok) fprintf(stderr, "Color FBO incomplete (%dx%d, hdr=%d)\n", w, h, (int)hdr);
        glBindTexture(GL_TEXTURE_2D, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return ok;
    }

    bool hasDepthTex() const { return depthTex != 0; }

    // Legacy combined entry point (backward-compatible)
    bool create(int w_, int h_, bool depthOnly, bool hdr, bool withDepthTex = false) {
        if (depthOnly) return createDepth(w_, h_, false);
        return createColor(w_, h_, hdr, true, withDepthTex);
    }

    void bind() const {
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, w, h);
    }

    static void bindDefault(int w_, int h_) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, w_, h_);
    }
};

// ---- Point-sprite particle batch (persistent VBO + glBufferSubData, alpha/additive split) ----
struct SpriteVert {
    float x, y, z;
    float r, g, b, a;
    float size;
};

struct SpriteBatch {
    GLuint vao = 0, vbo = 0;
    size_t vboCap = 0;
    std::vector<SpriteVert> alphaVerts;
    std::vector<SpriteVert> addVerts;

    void init() {
        if (!vao) {
            glGenVertexArrays(1, &vao);
            glGenBuffers(1, &vbo);
            glBindVertexArray(vao);
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            vboCap = 1024 * sizeof(SpriteVert);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vboCap, nullptr, GL_DYNAMIC_DRAW);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(SpriteVert), (void*)offsetof(SpriteVert, x));
            glEnableVertexAttribArray(1);
            glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(SpriteVert), (void*)offsetof(SpriteVert, r));
            glEnableVertexAttribArray(2);
            glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(SpriteVert), (void*)offsetof(SpriteVert, size));
            glBindVertexArray(0);
        }
        alphaVerts.reserve(512);
        addVerts.reserve(512);
    }

    void destroy() {
        if (vbo) { glDeleteBuffers(1, &vbo); vbo = 0; }
        if (vao) { glDeleteVertexArrays(1, &vao); vao = 0; }
        vboCap = 0;
        alphaVerts.clear();
        addVerts.clear();
    }

    void clear() {
        alphaVerts.clear();
        addVerts.clear();
    }

    void sprite(const Vec3& p, float size, const Vec3& c, float alpha, bool additive = false) {
        auto& dst = additive ? addVerts : alphaVerts;
        dst.push_back({p.x, p.y, p.z, c.x, c.y, c.z, alpha, size});
    }

    void flushList(std::vector<SpriteVert>& list) {
        if (list.empty() || !vao) return;
#ifndef __EMSCRIPTEN__
        glEnable(GL_PROGRAM_POINT_SIZE);
#endif
        const size_t bytes = list.size() * sizeof(SpriteVert);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        if (bytes > vboCap) {
            vboCap = std::max(bytes, vboCap * 2u);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vboCap, nullptr, GL_DYNAMIC_DRAW);
        }
        glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)bytes, list.data());
        glDrawArrays(GL_POINTS, 0, (GLsizei)list.size());
        list.clear();
    }

    void flushAlpha() {
        if (alphaVerts.empty()) return;
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        flushList(alphaVerts);
    }

    void flushAdditive() {
        if (addVerts.empty()) return;
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        flushList(addVerts);
    }

    void flush() {
        flushAlpha();
        flushAdditive();
    }
};

// ---- WebGL2-safe 2D Triangle & Textured Quad Batcher (persistent VBO, stb_truetype ready) ----
struct QuadVert2D {
    float x, y;
    float r, g, b, a;
    float u = 0.0f, v = 0.0f; // trailing defaults keep {x,y,r,g,b,a} aggregate init valid!
};

struct QuadBatch {
    GLuint vao = 0, vbo = 0;
    size_t vboCap = 0;
    Shader shader;
    GLint uProjLoc = -1;
    GLint uTexLoc = -1;
    GLint uTexModeLoc = -1;
    std::vector<QuadVert2D> verts;
    int viewW = 1, viewH = 1;
    Mat4 proj;
    GLuint curTex = 0;
    int curTexMode = 0; // 0=solid, 1=RGBA tex * color, 2=R8 alpha mask * color

    bool init() {
        static const char* VS = R"(
layout(location=0) in vec2 aPos;
layout(location=1) in vec4 aColor;
layout(location=2) in vec2 aUV;
uniform mat4 uProj;
out vec4 vColor;
out vec2 vUV;
void main() {
    vColor = aColor;
    vUV = aUV;
    gl_Position = uProj * vec4(aPos, 0.0, 1.0);
}
)";
        static const char* FS = R"(
in vec4 vColor;
in vec2 vUV;
uniform sampler2D uTex;
uniform int uTexMode;
out vec4 fragColor;
void main() {
    if (uTexMode == 0) {
        fragColor = vColor;
    } else if (uTexMode == 2) {
        float m = texture(uTex, vUV).r;
        fragColor = vec4(vColor.rgb, vColor.a * m);
    } else {
        fragColor = texture(uTex, vUV) * vColor;
    }
}
)";
        if (!shader.compile(VS, FS)) return false;
        uProjLoc    = shader.loc("uProj");
        uTexLoc     = shader.loc("uTex");
        uTexModeLoc = shader.loc("uTexMode");

        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &vbo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        vboCap = 8192 * sizeof(QuadVert2D);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vboCap, nullptr, GL_DYNAMIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(QuadVert2D), (void*)offsetof(QuadVert2D, x));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(QuadVert2D), (void*)offsetof(QuadVert2D, r));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(QuadVert2D), (void*)offsetof(QuadVert2D, u));
        glBindVertexArray(0);

        verts.reserve(8192);
        curTex = 0;
        curTexMode = 0;
        return true;
    }

    void destroy() {
        shader.destroy();
        if (vbo) { glDeleteBuffers(1, &vbo); vbo = 0; }
        if (vao) { glDeleteVertexArrays(1, &vao); vao = 0; }
        vboCap = 0;
        uProjLoc = uTexLoc = uTexModeLoc = -1;
        curTex = 0;
        curTexMode = 0;
        verts.clear();
    }

    void begin(int w, int h) {
        viewW = std::max(1, w);
        viewH = std::max(1, h);
        proj = Mat4::ortho(0.0f, (float)viewW, (float)viewH, 0.0f, -1.0f, 1.0f);
        verts.clear();
        curTex = 0;
        curTexMode = 0;
    }

    // Switch active 2D texture (0 = solid color). Flushes current batch cleanly on change.
    void setTexture(GLuint tex, bool isAlphaMask = false) {
        int newMode = (tex == 0) ? 0 : (isAlphaMask ? 2 : 1);
        if (tex == curTex && newMode == curTexMode) return;
        flushBatch();
        curTex = tex;
        curTexMode = newMode;
    }

    void ensureSolid() {
        if (curTex != 0 || curTexMode != 0) setTexture(0, false);
    }

    void texturedRect(float x, float y, float w, float h,
                      float u0, float v0, float u1, float v1, const Vec4& col) {
        QuadVert2D p0{x,     y,     col.x, col.y, col.z, col.w, u0, v0};
        QuadVert2D p1{x + w, y,     col.x, col.y, col.z, col.w, u1, v0};
        QuadVert2D p2{x + w, y + h, col.x, col.y, col.z, col.w, u1, v1};
        QuadVert2D p3{x,     y + h, col.x, col.y, col.z, col.w, u0, v1};
        verts.push_back(p0); verts.push_back(p1); verts.push_back(p2);
        verts.push_back(p0); verts.push_back(p2); verts.push_back(p3);
    }

    void texturedRect(float x, float y, float w, float h,
                      float u0, float v0, float u1, float v1, const Vec3& col, float a = 1.0f) {
        texturedRect(x, y, w, h, u0, v0, u1, v1, Vec4(col, a));
    }

    void tri(const Vec2& a, const Vec2& b, const Vec2& c, const Vec4& col) {
        ensureSolid();
        verts.push_back({a.x, a.y, col.x, col.y, col.z, col.w, 0.0f, 0.0f});
        verts.push_back({b.x, b.y, col.x, col.y, col.z, col.w, 0.0f, 0.0f});
        verts.push_back({c.x, c.y, col.x, col.y, col.z, col.w, 0.0f, 0.0f});
    }

    void rect(float x, float y, float w, float h, const Vec4& col) {
        Vec2 p0(x, y), p1(x + w, y), p2(x + w, y + h), p3(x, y + h);
        tri(p0, p1, p2, col);
        tri(p0, p2, p3, col);
    }

    void rect(float x, float y, float w, float h, const Vec3& col, float a = 1.0f) {
        rect(x, y, w, h, Vec4(col, a));
    }

    void rectGrad(float x, float y, float w, float h, const Vec4& topCol, const Vec4& botCol) {
        ensureSolid();
        QuadVert2D v0{x,     y,     topCol.x, topCol.y, topCol.z, topCol.w, 0.0f, 0.0f};
        QuadVert2D v1{x + w, y,     topCol.x, topCol.y, topCol.z, topCol.w, 0.0f, 0.0f};
        QuadVert2D v2{x + w, y + h, botCol.x, botCol.y, botCol.z, botCol.w, 0.0f, 0.0f};
        QuadVert2D v3{x,     y + h, botCol.x, botCol.y, botCol.z, botCol.w, 0.0f, 0.0f};
        verts.push_back(v0); verts.push_back(v1); verts.push_back(v2);
        verts.push_back(v0); verts.push_back(v2); verts.push_back(v3);
    }

    void rectOutline(float x, float y, float w, float h, float t, const Vec4& col) {
        rect(x, y, w, t, col);
        rect(x, y + h - t, w, t, col);
        rect(x, y + t, t, std::max(0.0f, h - 2.0f * t), col);
        rect(x + w - t, y + t, t, std::max(0.0f, h - 2.0f * t), col);
    }

    void rectOutline(float x, float y, float w, float h, float t, const Vec3& col, float a = 1.0f) {
        rectOutline(x, y, w, h, t, Vec4(col, a));
    }

    void line(const Vec2& a, const Vec2& b, float thickness, const Vec4& col) {
        Vec2 d = b - a;
        float l = d.len();
        if (l < 1e-4f) {
            float r = thickness * 0.5f;
            rect(a.x - r, a.y - r, thickness, thickness, col);
            return;
        }
        Vec2 n(-d.y / l, d.x / l);
        Vec2 off = n * (thickness * 0.5f);
        Vec2 ext = (d / l) * (thickness * 0.25f);
        Vec2 p0 = a - ext - off, p1 = b + ext - off;
        Vec2 p2 = b + ext + off, p3 = a - ext + off;
        tri(p0, p1, p2, col);
        tri(p0, p2, p3, col);
    }

    void line(const Vec2& a, const Vec2& b, float thickness, const Vec3& col, float alpha = 1.0f) {
        line(a, b, thickness, Vec4(col, alpha));
    }

    void circle(const Vec2& center, float radius, const Vec4& col, int segs = 24) {
        if (segs < 6) segs = 6;
        for (int i = 0; i < segs; i++) {
            float a0 = (i / (float)segs) * TAU;
            float a1 = ((i + 1) / (float)segs) * TAU;
            Vec2 p0(center.x + std::cos(a0) * radius, center.y + std::sin(a0) * radius);
            Vec2 p1(center.x + std::cos(a1) * radius, center.y + std::sin(a1) * radius);
            tri(center, p0, p1, col);
        }
    }

    void circle(const Vec2& center, float radius, const Vec3& col, float a = 1.0f, int segs = 24) {
        circle(center, radius, Vec4(col, a), segs);
    }

    void arc(const Vec2& center, float radius, float thickness,
             float startAngle, float endAngle, const Vec4& col, int segs = 24) {
        if (segs < 4) segs = 4;
        float r0 = std::max(0.0f, radius - thickness * 0.5f);
        float r1 = radius + thickness * 0.5f;
        for (int i = 0; i < segs; i++) {
            float a0 = lerpf(startAngle, endAngle, i / (float)segs);
            float a1 = lerpf(startAngle, endAngle, (i + 1) / (float)segs);
            Vec2 c0(std::cos(a0), std::sin(a0));
            Vec2 c1(std::cos(a1), std::sin(a1));
            Vec2 i0 = center + c0 * r0, o0 = center + c0 * r1;
            Vec2 i1 = center + c1 * r0, o1 = center + c1 * r1;
            tri(i0, o0, o1, col);
            tri(i0, o1, i1, col);
        }
    }

    void arc(const Vec2& center, float radius, float thickness,
             float startAngle, float endAngle, const Vec3& col, float a = 1.0f, int segs = 24) {
        arc(center, radius, thickness, startAngle, endAngle, Vec4(col, a), segs);
    }

    void flushBatch() {
        if (verts.empty() || !vao || !shader.prog) return;
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        shader.use();
        shader.setMat4(uProjLoc, proj);
        shader.setI(uTexModeLoc, curTexMode);
        if (curTexMode != 0 && curTex != 0) {
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, curTex);
            shader.setI(uTexLoc, 0);
        }

        const size_t bytes = verts.size() * sizeof(QuadVert2D);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        if (bytes > vboCap) {
            vboCap = std::max(bytes, vboCap * 2u);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vboCap, nullptr, GL_DYNAMIC_DRAW);
        }
        glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)bytes, verts.data());
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)verts.size());
        verts.clear();
    }

    void flush() {
        flushBatch();
        glBindVertexArray(0);
        curTex = 0;
        curTexMode = 0;
        glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);
    }
};

// ---- 3D Line Batch (debug lines / optional 3D wireframes) ----
struct LineBatch {
    GLuint vao = 0, vbo = 0;
    std::vector<float> data; // x,y,z,r,g,b,a per vertex, pairs = lines

    void init() {
        if (!vao) {
            glGenVertexArrays(1, &vao);
            glGenBuffers(1, &vbo);
        }
    }
    void destroy() {
        if (vbo) { glDeleteBuffers(1, &vbo); vbo = 0; }
        if (vao) { glDeleteVertexArrays(1, &vao); vao = 0; }
        data.clear();
    }
    void line(const Vec3& a, const Vec3& b, const Vec3& c, float alpha = 1.0f) {
        data.insert(data.end(), {a.x, a.y, a.z, c.x, c.y, c.z, alpha,
                                 b.x, b.y, b.z, c.x, c.y, c.z, alpha});
    }
    void flush() {
        if (data.empty() || !vao) return;
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, data.size() * sizeof(float), data.data(), GL_DYNAMIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 7 * sizeof(float), (void*)12);
        glDrawArrays(GL_LINES, 0, (GLsizei)(data.size() / 7));
        glBindVertexArray(0);
        data.clear();
    }
};
