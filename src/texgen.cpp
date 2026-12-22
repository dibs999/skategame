// Procedural PBR Material Library: high-craft Albedo (sRGB RGBA8) + Tangent-Space Normal
// (Sobel heightmap-derived) + packed ORM (R = AO, G = Roughness, B = Metallic) synthesis
// for all 41 MatId entries in Varnhaven / style.
// Uses separable power-of-2 lattice fBm grids, squared-distance SDF text stamping, buffer
// reuse, and shared normal/ORM maps across colorway variants for < 0.6s startup on CPU & WASM.
#include "texgen.h"
#include "prop_models.h"
#include "glcore.h"
#include "math3d.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#endif
#include "stb_image.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace {

// ============================================================================
// Fast Deterministic Integer Hashes & Separable Power-of-2 Tileable Noise Grids
// ============================================================================
static inline uint32_t fastHash2(uint32_t x, uint32_t y, uint32_t seed) {
    uint32_t h = x * 374761393u + y * 668265263u + seed * 1442695041u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static inline float hash2f(int x, int y, uint32_t seed) {
    return (fastHash2((uint32_t)x, (uint32_t)y, seed) & 0xFFFFu) * (1.0f / 65535.0f);
}

static inline float hash1f(int x, uint32_t seed) {
    return hash2f(x, 17, seed);
}

static inline uint8_t toU8(float v) {
    int i = (int)(v * 255.0f + 0.5f);
    return (uint8_t)(i < 0 ? 0 : (i > 255 ? 255 : i));
}

// Ultra-fast separable tileable noise accumulator: zero hashes in the inner X loop!
// W, H, px, py must be powers of 2 with px <= W, py <= H, and max(W,H) <= 512.
static void addTileNoiseGrid(float* dst, int W, int H, int px, int py,
                             float weight, uint32_t seed, bool ridged = false) {
    if (px > W) px = W;
    if (py > H) py = H;
    const int stepX = W / px;
    const int stepY = H / py;
    const int mx = px - 1;
    const int my = py - 1;

    float sx[512], sy[512];
    const float invSX = 1.0f / (float)stepX;
    const float invSY = 1.0f / (float)stepY;
    for (int i = 0; i < stepX; i++) {
        float t = i * invSX;
        sx[i] = t * t * (3.0f - 2.0f * t);
    }
    for (int i = 0; i < stepY; i++) {
        float t = i * invSY;
        sy[i] = t * t * (3.0f - 2.0f * t);
    }

    float r0[512], r1[512], rowLerp[512];
    for (int gy = 0; gy < py; gy++) {
        int gy1 = (gy + 1) & my;
        for (int gx = 0; gx < px; gx++) {
            r0[gx] = hash2f(gx, gy, seed);
            r1[gx] = hash2f(gx, gy1, seed);
        }
        for (int dy = 0; dy < stepY; dy++) {
            float ty = sy[dy];
            for (int gx = 0; gx < px; gx++) {
                rowLerp[gx] = r0[gx] + (r1[gx] - r0[gx]) * ty;
            }
            float* outRow = dst + (size_t)(gy * stepY + dy) * W;
            for (int gx = 0; gx < px; gx++) {
                float a = rowLerp[gx];
                float d = rowLerp[(gx + 1) & mx] - a;
                int baseX = gx * stepX;
                if (!ridged) {
                    for (int dx = 0; dx < stepX; dx++) {
                        outRow[baseX + dx] += (a + d * sx[dx]) * weight;
                    }
                } else {
                    for (int dx = 0; dx < stepX; dx++) {
                        float n = a + d * sx[dx];
                        float r = 1.0f - std::fabs(2.0f * n - 1.0f);
                        outRow[baseX + dx] += (r * r) * weight;
                    }
                }
            }
        }
    }
}

static void fillFbmGrid(std::vector<float>& dst, int W, int H, int px, int py,
                        int octaves, uint32_t seed, bool ridged = false) {
    const size_t n = (size_t)W * (size_t)H;
    dst.assign(n, 0.0f);
    float amp = 0.5f;
    float sumW = 0.0f;
    for (int i = 0; i < octaves; i++) {
        addTileNoiseGrid(dst.data(), W, H, px, py, amp, seed + (uint32_t)i * 131u, ridged);
        sumW += amp;
        if (px < W) px <<= 1;
        if (py < H) py <<= 1;
        amp *= 0.5f;
    }
    float invSum = 1.0f / sumW;
    for (size_t i = 0; i < n; i++) dst[i] *= invSum;
}

// Tileable 2D Worley cellular edge grid (F2 - F1) computed at resolution GxG for crisp Voronoi cracks.
static void fillWorleyEdgeGrid(std::vector<float>& dst, int G, int period, uint32_t seed) {
    dst.resize((size_t)G * (size_t)G);
    const int mask = period - 1;
    // Precompute cell feature points once (period*period <= 256)
    float fxPt[256], fyPt[256];
    for (int cy = 0; cy < period; cy++) {
        for (int cx = 0; cx < period; cx++) {
            uint32_t h = fastHash2((uint32_t)cx, (uint32_t)cy, seed);
            int ci = cy * period + cx;
            fxPt[ci] = (h & 0xFFu) * (1.0f / 255.0f);
            fyPt[ci] = ((h >> 8) & 0xFFu) * (1.0f / 255.0f);
        }
    }
    const float scale = (float)period / (float)G;
    for (int y = 0; y < G; y++) {
        float fy = (y + 0.5f) * scale;
        int cy = (int)fy;
        for (int x = 0; x < G; x++) {
            float fx = (x + 0.5f) * scale;
            int cx = (int)fx;
            float d1 = 1e9f, d2 = 1e9f;
            for (int dy = -1; dy <= 1; dy++) {
                int gy = (cy + dy) & mask;
                float baseY = (float)(cy + dy) - fy;
                for (int dx = -1; dx <= 1; dx++) {
                    int gx = (cx + dx) & mask;
                    int ci = gy * period + gx;
                    float px = (float)(cx + dx) + fxPt[ci] - fx;
                    float py = baseY + fyPt[ci];
                    float dd = px * px + py * py;
                    if (dd < d1) { d2 = d1; d1 = dd; }
                    else if (dd < d2) { d2 = dd; }
                }
            }
            dst[(size_t)y * G + x] = std::sqrt(d2) - std::sqrt(d1);
        }
    }
}

static inline float sampleGridBilin(const std::vector<float>& grid, int G, float u, float v) {
    int mask = G - 1;
    float fx = u * (float)G;
    float fy = v * (float)G;
    int ix = (int)fx - (fx < 0.0f ? 1 : 0);
    int iy = (int)fy - (fy < 0.0f ? 1 : 0);
    float tx = fx - (float)ix;
    float ty = fy - (float)iy;
    int x0 = ix & mask, x1 = (ix + 1) & mask;
    int y0 = iy & mask, y1 = (iy + 1) & mask;
    float a = grid[(size_t)y0 * G + x0];
    float b = grid[(size_t)y0 * G + x1];
    float c = grid[(size_t)y1 * G + x0];
    float d = grid[(size_t)y1 * G + x1];
    float ab = a + (b - a) * tx;
    float cd = c + (d - c) * tx;
    return ab + (cd - ab) * ty;
}

// ============================================================================
// 2D SDF Geometry & Vector Stroke Block Font
// ============================================================================
static inline float sdSegment2(const Vec2& p, const Vec2& a, const Vec2& b) {
    Vec2 pa = p - a, ba = b - a;
    float denom = ba.dot(ba);
    float h = denom > 1e-8f ? clampf(pa.dot(ba) / denom, 0.0f, 1.0f) : 0.0f;
    Vec2 d = pa - ba * h;
    return d.dot(d);
}

static inline float sdBox(const Vec2& p, const Vec2& b) {
    Vec2 q(std::fabs(p.x) - b.x, std::fabs(p.y) - b.y);
    float outside = Vec2(std::max(q.x, 0.0f), std::max(q.y, 0.0f)).len();
    float inside = std::min(std::max(q.x, q.y), 0.0f);
    return outside + inside;
}

static inline float sdRoundBox(const Vec2& p, const Vec2& b, float r) {
    return sdBox(p, b - Vec2(r, r)) - r;
}

// Signed distance to 5-pointed star (negative INSIDE star, positive OUTSIDE).
static inline float sdStar5(const Vec2& p, float r, float rf) {
    const float k1x = 0.809016994f, k1y = -0.587785252f;
    const float k2x = -k1x, k2y = k1y;
    Vec2 q(std::fabs(p.x), p.y);
    float d1 = 2.0f * std::max(k1x * q.x + k1y * q.y, 0.0f);
    q.x -= d1 * k1x; q.y -= d1 * k1y;
    float d2 = 2.0f * std::max(k2x * q.x + k2y * q.y, 0.0f);
    q.x -= d2 * k2x; q.y -= d2 * k2y;
    q.x = std::fabs(q.x);
    q.y -= r;
    Vec2 ba(rf * -k1y, rf * k1x - 1.0f);
    float h = clampf((q.x * ba.x + q.y * ba.y) / ba.dot(ba), 0.0f, r);
    Vec2 diff = q - ba * h;
    float sgn = (q.x * ba.y - q.y * ba.x) > 0.0f ? -1.0f : 1.0f;
    return diff.len() * sgn;
}

static inline Vec3 rgb(float r, float g, float b) {
    return {r * (1.0f / 255.0f), g * (1.0f / 255.0f), b * (1.0f / 255.0f)};
}

struct StrokeSeg { float x0, y0, x1, y1; };

static int getGlyphStrokes(char ch, StrokeSeg out[10]) {
    auto add = [&](int& n, float x0, float y0, float x1, float y1) {
        out[n++] = {x0, y0, x1, y1};
    };
    int n = 0;
    switch (ch) {
    case 'A':
        add(n, 0.08f, 0.0f, 0.50f, 1.0f); add(n, 0.50f, 1.0f, 0.92f, 0.0f);
        add(n, 0.24f, 0.34f, 0.76f, 0.34f); break;
    case 'B':
        add(n, 0.10f, 0.0f, 0.10f, 1.0f); add(n, 0.10f, 1.0f, 0.74f, 1.0f);
        add(n, 0.74f, 1.0f, 0.90f, 0.80f); add(n, 0.90f, 0.80f, 0.74f, 0.53f);
        add(n, 0.10f, 0.53f, 0.74f, 0.53f); add(n, 0.74f, 0.53f, 0.94f, 0.26f);
        add(n, 0.94f, 0.26f, 0.74f, 0.0f); add(n, 0.74f, 0.0f, 0.10f, 0.0f); break;
    case 'C':
        add(n, 0.90f, 0.86f, 0.72f, 1.0f); add(n, 0.72f, 1.0f, 0.24f, 1.0f);
        add(n, 0.24f, 1.0f, 0.08f, 0.80f); add(n, 0.08f, 0.80f, 0.08f, 0.20f);
        add(n, 0.08f, 0.20f, 0.24f, 0.0f); add(n, 0.24f, 0.0f, 0.72f, 0.0f);
        add(n, 0.72f, 0.0f, 0.90f, 0.14f); break;
    case 'D':
        add(n, 0.10f, 0.0f, 0.10f, 1.0f); add(n, 0.10f, 1.0f, 0.68f, 1.0f);
        add(n, 0.68f, 1.0f, 0.92f, 0.76f); add(n, 0.92f, 0.76f, 0.92f, 0.24f);
        add(n, 0.92f, 0.24f, 0.68f, 0.0f); add(n, 0.68f, 0.0f, 0.10f, 0.0f); break;
    case 'E':
        add(n, 0.88f, 1.0f, 0.10f, 1.0f); add(n, 0.10f, 1.0f, 0.10f, 0.0f);
        add(n, 0.10f, 0.0f, 0.88f, 0.0f); add(n, 0.10f, 0.52f, 0.72f, 0.52f); break;
    case 'F':
        add(n, 0.88f, 1.0f, 0.10f, 1.0f); add(n, 0.10f, 1.0f, 0.10f, 0.0f);
        add(n, 0.10f, 0.54f, 0.74f, 0.54f); break;
    case 'G':
        add(n, 0.90f, 0.86f, 0.72f, 1.0f); add(n, 0.72f, 1.0f, 0.24f, 1.0f);
        add(n, 0.24f, 1.0f, 0.08f, 0.80f); add(n, 0.08f, 0.80f, 0.08f, 0.20f);
        add(n, 0.08f, 0.20f, 0.24f, 0.0f); add(n, 0.24f, 0.0f, 0.78f, 0.0f);
        add(n, 0.78f, 0.0f, 0.92f, 0.16f); add(n, 0.92f, 0.16f, 0.92f, 0.48f);
        add(n, 0.92f, 0.48f, 0.52f, 0.48f); break;
    case 'H':
        add(n, 0.10f, 0.0f, 0.10f, 1.0f); add(n, 0.90f, 0.0f, 0.90f, 1.0f);
        add(n, 0.10f, 0.52f, 0.90f, 0.52f); break;
    case 'I':
        add(n, 0.22f, 1.0f, 0.78f, 1.0f); add(n, 0.50f, 1.0f, 0.50f, 0.0f);
        add(n, 0.22f, 0.0f, 0.78f, 0.0f); break;
    case 'J':
        add(n, 0.26f, 1.0f, 0.86f, 1.0f); add(n, 0.72f, 1.0f, 0.72f, 0.20f);
        add(n, 0.72f, 0.20f, 0.54f, 0.0f); add(n, 0.54f, 0.0f, 0.22f, 0.0f);
        add(n, 0.22f, 0.0f, 0.08f, 0.18f); break;
    case 'K':
        add(n, 0.10f, 0.0f, 0.10f, 1.0f); add(n, 0.90f, 1.0f, 0.14f, 0.46f);
        add(n, 0.36f, 0.60f, 0.92f, 0.0f); break;
    case 'L':
        add(n, 0.10f, 1.0f, 0.10f, 0.0f); add(n, 0.10f, 0.0f, 0.90f, 0.0f); break;
    case 'M':
        add(n, 0.06f, 0.0f, 0.06f, 1.0f); add(n, 0.06f, 1.0f, 0.50f, 0.36f);
        add(n, 0.50f, 0.36f, 0.94f, 1.0f); add(n, 0.94f, 1.0f, 0.94f, 0.0f); break;
    case 'N':
        add(n, 0.10f, 0.0f, 0.10f, 1.0f); add(n, 0.10f, 1.0f, 0.90f, 0.0f);
        add(n, 0.90f, 0.0f, 0.90f, 1.0f); break;
    case 'O': case '0':
        add(n, 0.24f, 1.0f, 0.76f, 1.0f); add(n, 0.76f, 1.0f, 0.92f, 0.80f);
        add(n, 0.92f, 0.80f, 0.92f, 0.20f); add(n, 0.92f, 0.20f, 0.76f, 0.0f);
        add(n, 0.76f, 0.0f, 0.24f, 0.0f); add(n, 0.24f, 0.0f, 0.08f, 0.20f);
        add(n, 0.08f, 0.20f, 0.08f, 0.80f); add(n, 0.08f, 0.80f, 0.24f, 1.0f); break;
    case 'P':
        add(n, 0.10f, 0.0f, 0.10f, 1.0f); add(n, 0.10f, 1.0f, 0.76f, 1.0f);
        add(n, 0.76f, 1.0f, 0.92f, 0.82f); add(n, 0.92f, 0.82f, 0.92f, 0.64f);
        add(n, 0.92f, 0.64f, 0.76f, 0.48f); add(n, 0.76f, 0.48f, 0.10f, 0.48f); break;
    case 'R':
        add(n, 0.10f, 0.0f, 0.10f, 1.0f); add(n, 0.10f, 1.0f, 0.76f, 1.0f);
        add(n, 0.76f, 1.0f, 0.92f, 0.82f); add(n, 0.92f, 0.82f, 0.92f, 0.64f);
        add(n, 0.92f, 0.64f, 0.76f, 0.48f); add(n, 0.76f, 0.48f, 0.10f, 0.48f);
        add(n, 0.52f, 0.48f, 0.92f, 0.0f); break;
    case 'S':
        add(n, 0.88f, 0.88f, 0.74f, 1.0f); add(n, 0.74f, 1.0f, 0.24f, 1.0f);
        add(n, 0.24f, 1.0f, 0.08f, 0.82f); add(n, 0.08f, 0.82f, 0.08f, 0.64f);
        add(n, 0.08f, 0.64f, 0.24f, 0.54f); add(n, 0.24f, 0.54f, 0.76f, 0.46f);
        add(n, 0.76f, 0.46f, 0.92f, 0.34f); add(n, 0.92f, 0.34f, 0.92f, 0.16f);
        add(n, 0.92f, 0.16f, 0.74f, 0.0f); add(n, 0.74f, 0.0f, 0.10f, 0.06f); break;
    case 'T':
        add(n, 0.04f, 1.0f, 0.96f, 1.0f); add(n, 0.50f, 1.0f, 0.50f, 0.0f); break;
    case 'U':
        add(n, 0.10f, 1.0f, 0.10f, 0.20f); add(n, 0.10f, 0.20f, 0.28f, 0.0f);
        add(n, 0.28f, 0.0f, 0.72f, 0.0f); add(n, 0.72f, 0.0f, 0.90f, 0.20f);
        add(n, 0.90f, 0.20f, 0.90f, 1.0f); break;
    case 'V':
        add(n, 0.06f, 1.0f, 0.50f, 0.0f); add(n, 0.50f, 0.0f, 0.94f, 1.0f); break;
    case 'W':
        add(n, 0.04f, 1.0f, 0.24f, 0.0f); add(n, 0.24f, 0.0f, 0.50f, 0.58f);
        add(n, 0.50f, 0.58f, 0.76f, 0.0f); add(n, 0.76f, 0.0f, 0.96f, 1.0f); break;
    case 'X':
        add(n, 0.08f, 1.0f, 0.92f, 0.0f); add(n, 0.92f, 1.0f, 0.08f, 0.0f); break;
    case 'Y':
        add(n, 0.08f, 1.0f, 0.50f, 0.50f); add(n, 0.92f, 1.0f, 0.50f, 0.50f);
        add(n, 0.50f, 0.50f, 0.50f, 0.0f); break;
    case 'Z':
        add(n, 0.08f, 1.0f, 0.92f, 1.0f); add(n, 0.92f, 1.0f, 0.08f, 0.0f);
        add(n, 0.08f, 0.0f, 0.92f, 0.0f); break;
    case '3':
        add(n, 0.12f, 0.92f, 0.76f, 1.0f); add(n, 0.76f, 1.0f, 0.90f, 0.78f);
        add(n, 0.90f, 0.78f, 0.72f, 0.52f); add(n, 0.34f, 0.52f, 0.72f, 0.52f);
        add(n, 0.72f, 0.52f, 0.92f, 0.24f); add(n, 0.92f, 0.24f, 0.74f, 0.0f);
        add(n, 0.74f, 0.0f, 0.12f, 0.08f); break;
    case '9':
        add(n, 0.90f, 0.56f, 0.24f, 0.56f); add(n, 0.24f, 0.56f, 0.10f, 0.72f);
        add(n, 0.10f, 0.72f, 0.10f, 0.86f); add(n, 0.10f, 0.86f, 0.26f, 1.0f);
        add(n, 0.26f, 1.0f, 0.76f, 1.0f); add(n, 0.76f, 1.0f, 0.90f, 0.84f);
        add(n, 0.90f, 0.84f, 0.90f, 0.16f); add(n, 0.90f, 0.16f, 0.72f, 0.0f);
        add(n, 0.72f, 0.0f, 0.20f, 0.0f); break;
    case '!':
        add(n, 0.50f, 1.0f, 0.50f, 0.30f); add(n, 0.50f, 0.10f, 0.50f, 0.02f); break;
    case '-':
        add(n, 0.16f, 0.50f, 0.84f, 0.50f); break;
    default: break;
    }
    return n;
}

// ============================================================================
// Reusable Scratch Buffers & Image Helpers
// ============================================================================
struct Scratch {
    std::vector<uint8_t> albedo;
    std::vector<uint8_t> normal;
    std::vector<uint8_t> orm;
    std::vector<float> height;
    std::vector<float> n0, n1, n2, n3;

    void resize(int w, int h) {
        size_t n = (size_t)w * (size_t)h;
        albedo.resize(n * 4);
        normal.resize(n * 4);
        orm.resize(n * 4);
        height.resize(n);
    }

    inline void setAlbedo(int i, const Vec3& c, float a = 1.0f) {
        uint8_t* p = &albedo[(size_t)i * 4];
        p[0] = toU8(c.x); p[1] = toU8(c.y); p[2] = toU8(c.z); p[3] = toU8(a);
    }
    inline void blendAlbedo(int i, const Vec3& c, float t) {
        t = clampf(t, 0.0f, 1.0f);
        uint8_t* p = &albedo[(size_t)i * 4];
        p[0] = toU8(lerpf(p[0] * (1.0f / 255.0f), c.x, t));
        p[1] = toU8(lerpf(p[1] * (1.0f / 255.0f), c.y, t));
        p[2] = toU8(lerpf(p[2] * (1.0f / 255.0f), c.z, t));
    }
    inline void setOrm(int i, float ao, float rough, float metal) {
        uint8_t* p = &orm[(size_t)i * 4];
        p[0] = toU8(ao); p[1] = toU8(rough); p[2] = toU8(metal); p[3] = 255;
    }
    inline void blendOrm(int i, float ao, float rough, float metal, float t) {
        t = clampf(t, 0.0f, 1.0f);
        uint8_t* p = &orm[(size_t)i * 4];
        p[0] = toU8(lerpf(p[0] * (1.0f / 255.0f), ao, t));
        p[1] = toU8(lerpf(p[1] * (1.0f / 255.0f), rough, t));
        p[2] = toU8(lerpf(p[2] * (1.0f / 255.0f), metal, t));
    }
};

// 3x3 Sobel height-to-tangent-space normal map (OpenGL +X right, +Y up in UV, +Z out).
static void buildNormalMapXY(Scratch& s, int w, int h, float strength, bool wrapX, bool wrapY) {
    const float* H = s.height.data();
    uint8_t* out = s.normal.data();
    const int wm = w - 1, hm = h - 1;
    for (int y = 0; y < h; y++) {
        int ym = wrapY ? (y > 0 ? y - 1 : hm) : (y > 0 ? y - 1 : 0);
        int yp = wrapY ? (y < hm ? y + 1 : 0) : (y < hm ? y + 1 : hm);
        const float* rowM = H + (size_t)ym * w;
        const float* rowC = H + (size_t)y  * w;
        const float* rowP = H + (size_t)yp * w;
        uint8_t* dstRow = out + (size_t)y * w * 4;
        for (int x = 0; x < w; x++) {
            int xm = wrapX ? (x > 0 ? x - 1 : wm) : (x > 0 ? x - 1 : 0);
            int xp = wrapX ? (x < wm ? x + 1 : 0) : (x < wm ? x + 1 : wm);
            float dx = (rowM[xp] + 2.0f * rowC[xp] + rowP[xp]) - (rowM[xm] + 2.0f * rowC[xm] + rowP[xm]);
            float dy = (rowP[xm] + 2.0f * rowP[x]  + rowP[xp]) - (rowM[xm] + 2.0f * rowM[x]  + rowM[xp]);
            float nx = -dx * strength;
            float ny = -dy * strength;
            float invL = 1.0f / std::sqrt(nx * nx + ny * ny + 1.0f);
            dstRow[x * 4 + 0] = toU8(nx * invL * 0.5f + 0.5f);
            dstRow[x * 4 + 1] = toU8(ny * invL * 0.5f + 0.5f);
            dstRow[x * 4 + 2] = toU8(invL * 0.5f + 0.5f);
            dstRow[x * 4 + 3] = 255;
        }
    }
}

static void buildNormalMap(Scratch& s, int w, int h, float strength, bool wrap = true) {
    buildNormalMapXY(s, w, h, strength, wrap, wrap);
}

// Fast zero-churn CPU 2x2 mipchain upload (avoids slow Mesa llvmpipe sRGB glGenerateMipmap
// and satisfies WebGL2 GL_SRGB8_ALPHA8 mipmap completeness with zero per-texture heap allocs).
static GLuint uploadRGBAFastMipsXY(const uint8_t* rgba, int w, int h,
                                   bool mipmaps, bool clampEdgeS, bool clampEdgeT, bool srgb) {
    if (!mipmaps || w <= 1 || h <= 1 || !rgba) {
        GLuint id = Texture::createRGBA(w, h, rgba, mipmaps, clampEdgeS, srgb).id;
        if (id && clampEdgeT != clampEdgeS) {
            glBindTexture(GL_TEXTURE_2D, id);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, clampEdgeT ? GL_CLAMP_TO_EDGE : GL_REPEAT);
            glBindTexture(GL_TEXTURE_2D, 0);
        }
        return id;
    }
    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    const GLint internalFmt = srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8;
    glTexImage2D(GL_TEXTURE_2D, 0, internalFmt, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);

    static std::vector<uint8_t> mipA;
    static std::vector<uint8_t> mipB;
    const uint8_t* src = rgba;
    int pw = w, ph = h, level = 1;
    while (pw > 1 || ph > 1) {
        int nw = std::max(1, pw >> 1);
        int nh = std::max(1, ph >> 1);
        std::vector<uint8_t>& dstBuf = (level & 1) ? mipA : mipB;
        dstBuf.resize((size_t)nw * (size_t)nh * 4u);
        uint8_t* dst = dstBuf.data();
        const int sxStep = (pw > 1) ? 2 : 1;
        const int syStep = (ph > 1) ? 2 : 1;
        const int sxOff  = (pw > 1) ? 1 : 0;
        const int syOff  = (ph > 1) ? 1 : 0;
        for (int y = 0; y < nh; y++) {
            const uint8_t* r0 = src + (size_t)(y * syStep) * (size_t)pw * 4u;
            const uint8_t* r1 = src + (size_t)(y * syStep + syOff) * (size_t)pw * 4u;
            uint8_t* outRow = dst + (size_t)y * (size_t)nw * 4u;
            for (int x = 0; x < nw; x++) {
                const size_t x0 = (size_t)(x * sxStep) * 4u;
                const size_t x1 = (size_t)(x * sxStep + sxOff) * 4u;
                uint8_t* o = outRow + (size_t)x * 4u;
                o[0] = (uint8_t)((r0[x0 + 0] + r0[x1 + 0] + r1[x0 + 0] + r1[x1 + 0] + 2) >> 2);
                o[1] = (uint8_t)((r0[x0 + 1] + r0[x1 + 1] + r1[x0 + 1] + r1[x1 + 1] + 2) >> 2);
                o[2] = (uint8_t)((r0[x0 + 2] + r0[x1 + 2] + r1[x0 + 2] + r1[x1 + 2] + 2) >> 2);
                o[3] = (uint8_t)((r0[x0 + 3] + r0[x1 + 3] + r1[x0 + 3] + r1[x1 + 3] + 2) >> 2);
            }
        }
        glTexImage2D(GL_TEXTURE_2D, level, internalFmt, nw, nh, 0, GL_RGBA, GL_UNSIGNED_BYTE, dst);
        src = dst;
        pw = nw;
        ph = nh;
        level++;
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, level - 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, clampEdgeS ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, clampEdgeT ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    float aniso = glMaxAnisotropy();
    if (aniso > 1.0f) {
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, aniso);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    return id;
}

static GLuint uploadRGBAFastMips(const uint8_t* rgba, int w, int h,
                                 bool mipmaps, bool clampEdge, bool srgb) {
    return uploadRGBAFastMipsXY(rgba, w, h, mipmaps, clampEdge, clampEdge, srgb);
}

static GLuint uploadTex(const std::vector<uint8_t>& buf, int w, int h,
                        bool mipmaps = true, bool clampEdge = false, bool srgb = false) {
    return uploadRGBAFastMips(buf.data(), w, h, mipmaps, clampEdge, srgb);
}

static GLuint uploadAlbedo(const std::vector<uint8_t>& buf, int w, int h,
                           bool mipmaps = true, bool clampEdge = false) {
    return uploadRGBAFastMips(buf.data(), w, h, mipmaps, clampEdge, true);
}

static GLuint make1x1(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    const uint8_t px[4] = {r, g, b, a};
    return Texture::createRGBA(1, 1, px, false, true, false).id;
}

// Fast bounding-box anti-aliased block text stamper (uses squared-distance segment eval!).
static void stampText(Scratch& s, int w, int h, const char* str,
                      float cx, float cy, float charW, float charH, float spacing,
                      float strokeR, float outlineR,
                      const Vec3& fillTop, const Vec3& fillBot, const Vec3& outlineCol,
                      bool dropShadow, float italicSkew, bool modifyOrm, float paintRough) {
    int len = (int)std::strlen(str);
    if (len == 0) return;
    float totalW = len * charW + (len - 1) * spacing;
    float startX = cx - totalW * 0.5f;
    float baseY = cy - charH * 0.5f;
    float aa = 1.5f / (float)std::min(w, h);
    float pad = outlineR + (dropShadow ? 0.018f : 0.004f) + std::fabs(italicSkew) * charH + aa * 2.0f;
    float maxR = outlineR + aa * 2.5f;
    float maxR2 = maxR * maxR;

    for (int ci = 0; ci < len; ci++) {
        char ch = str[ci];
        if (ch == ' ') continue;
        StrokeSeg rawSegs[10];
        int nSeg = getGlyphStrokes(ch, rawSegs);
        if (nSeg == 0) continue;

        // Precompute scaled endpoints + inverse squared segment lengths once per glyph
        Vec2 segA[10], segBA[10];
        float segInvLen2[10];
        for (int k = 0; k < nSeg; k++) {
            segA[k] = {rawSegs[k].x0 * charW, rawSegs[k].y0 * charH};
            segBA[k] = {(rawSegs[k].x1 - rawSegs[k].x0) * charW,
                        (rawSegs[k].y1 - rawSegs[k].y0) * charH};
            float l2 = segBA[k].dot(segBA[k]);
            segInvLen2[k] = l2 > 1e-8f ? (1.0f / l2) : 0.0f;
        }

        float gx0 = startX + ci * (charW + spacing);
        int px0 = std::max(0, (int)std::floor((gx0 - pad) * w));
        int px1 = std::min(w - 1, (int)std::ceil((gx0 + charW + pad) * w));
        int py0 = std::max(0, (int)std::floor((baseY - pad) * h));
        int py1 = std::min(h - 1, (int)std::ceil((baseY + charH + pad) * h));

        auto evalGlyph2 = [&](float lx, float ly) -> float {
            float d2 = 1e9f;
            for (int k = 0; k < nSeg; k++) {
                float pax = lx - segA[k].x;
                float pay = ly - segA[k].y;
                float hh = clampf((pax * segBA[k].x + pay * segBA[k].y) * segInvLen2[k], 0.0f, 1.0f);
                float dx = pax - segBA[k].x * hh;
                float dy = pay - segBA[k].y * hh;
                float dd = dx * dx + dy * dy;
                if (dd < d2) d2 = dd;
            }
            return d2;
        };

        for (int y = py0; y <= py1; y++) {
            float v = (y + 0.5f) / (float)h;
            float ly = v - baseY;
            float skewShift = italicSkew * (ly - charH * 0.5f);
            float tGrad = clampf(ly / charH, 0.0f, 1.0f);
            Vec3 fillCol = fillBot.lerp(fillTop, tGrad);
            for (int x = px0; x <= px1; x++) {
                float u = (x + 0.5f) / (float)w;
                float lx = u - gx0 - skewShift;
                int idx = y * w + x;

                if (dropShadow) {
                    float ds2 = evalGlyph2(lx - 0.008f, ly + 0.009f);
                    if (ds2 < maxR2) {
                        float shMask = 1.0f - smoothstep(outlineR - aa, outlineR + aa * 2.5f, std::sqrt(ds2));
                        if (shMask > 0.001f) s.blendAlbedo(idx, rgb(12, 12, 16), shMask * 0.62f);
                    }
                }
                float d2 = evalGlyph2(lx, ly);
                if (d2 >= maxR2) continue;
                float d = std::sqrt(d2);
                if (outlineR > strokeR) {
                    float outMask = 1.0f - smoothstep(outlineR - aa, outlineR + aa, d);
                    if (outMask > 0.001f) {
                        s.blendAlbedo(idx, outlineCol, outMask);
                        if (modifyOrm) s.blendOrm(idx, 0.96f, paintRough + 0.06f, 0.0f, outMask);
                    }
                }
                float inMask = 1.0f - smoothstep(strokeR - aa, strokeR + aa, d);
                if (inMask > 0.001f) {
                    s.blendAlbedo(idx, fillCol, inMask);
                    if (modifyOrm) s.blendOrm(idx, 1.0f, paintRough, 0.0f, inMask);
                }
            }
        }
    }
}

// Curved urethane wheel skid arcs & rubber scuff marks (tileable wrap).
static void addScuffArcs(Scratch& s, int w, int h, int count, uint32_t seed,
                         bool darkRubber, float alphaMul = 1.0f, int radiusPx = 1) {
    unsigned rng = seed;
    for (int i = 0; i < count; i++) {
        float cx = randf(rng) * w;
        float cy = randf(rng) * h;
        float rad = (0.04f + randf(rng) * 0.14f) * w;
        float a0 = randf(rng) * TAU;
        float sweep = (0.35f + randf(rng) * 0.85f) * (randf(rng) > 0.5f ? 1.0f : -1.0f);
        float alpha = (0.14f + randf(rng) * 0.22f) * alphaMul;
        int steps = std::max(12, (int)(std::fabs(sweep) * rad));
        Vec3 col = darkRubber ? rgb(56, 56, 60) : rgb(198, 194, 184);
        float scuffRough = darkRubber ? 0.88f : 0.42f;
        float invR = 1.0f / (float)(radiusPx + 1);
        for (int k = 0; k <= steps; k++) {
            float t = k / (float)steps;
            float fade = std::sin(t * PI);
            float a = a0 + sweep * t;
            int px = (int)(cx + std::cos(a) * rad);
            int py = (int)(cy + std::sin(a) * rad);
            for (int dy = -radiusPx; dy <= radiusPx; dy++) {
                for (int dx = -radiusPx; dx <= radiusPx; dx++) {
                    float dist = std::sqrt((float)(dx * dx + dy * dy)) * invR;
                    if (dist >= 1.0f) continue;
                    float wgt = (1.0f - dist) * (1.0f - dist);
                    int qx = (px + dx + w * 4) & (w - 1);
                    int qy = (py + dy + h * 4) & (h - 1);
                    int idx = qy * w + qx;
                    float amt = alpha * fade * wgt;
                    s.blendAlbedo(idx, col, amt);
                    s.blendOrm(idx, darkRubber ? 0.86f : 0.98f, scuffRough, 0.0f, amt * 0.85f);
                }
            }
        }
    }
}

// Glossy skate wax smears (localized near control joints/edges for subtle specular gleam).
static void addWaxSmears(Scratch& s, int w, int h, int count, uint32_t seed,
                         bool nearSeams, int seamDiv = 2, float waxRough = 0.38f) {
    unsigned rng = seed;
    int seamStep = w / seamDiv;
    for (int i = 0; i < count; i++) {
        bool horiz = (randf(rng) > 0.5f);
        float sx = randf(rng) * w;
        float sy = randf(rng) * h;
        if (nearSeams) {
            if (horiz) sy = (float)(((int)(randf(rng) * seamDiv) * seamStep) + (int)((randf(rng) - 0.5f) * 14.0f));
            else       sx = (float)(((int)(randf(rng) * seamDiv) * seamStep) + (int)((randf(rng) - 0.5f) * 14.0f));
        }
        int len = (int)((0.05f + randf(rng) * 0.10f) * w);
        int thick = 2 + (int)(randf(rng) * 3);
        float str = 0.22f + randf(rng) * 0.34f;
        Vec3 waxCol = rgb(216, 212, 198);
        for (int k = 0; k < len; k++) {
            float env = std::sin((k / (float)len) * PI);
            for (int th = -thick; th <= thick; th++) {
                float cross = 1.0f - std::fabs((float)th) / (float)(thick + 1);
                float amt = str * env * cross * cross;
                int qx = ((int)sx + (horiz ? k : th) + w * 4) & (w - 1);
                int qy = ((int)sy + (horiz ? th : k) + h * 4) & (h - 1);
                int idx = qy * w + qx;
                s.blendAlbedo(idx, waxCol, amt * 0.28f);
                s.blendOrm(idx, 1.0f, waxRough, 0.0f, amt * 0.78f);
                s.height[idx] = lerpf(s.height[idx], 0.53f, amt * 0.18f);
            }
        }
    }
}

// Directional metallic grind scratches (gouges height, brightens albedo, modulates roughness 0.12-0.38).
static void addGrindScratches(Scratch& s, int w, int h, int count, uint32_t seed,
                              bool horiz, float baseMetal) {
    unsigned rng = seed;
    for (int i = 0; i < count; i++) {
        float x0 = randf(rng) * w;
        float y0 = randf(rng) * h;
        float len = (0.12f + randf(rng) * 0.42f) * w;
        float angle = (horiz ? 0.0f : PI * 0.5f) + (randf(rng) - 0.5f) * 0.28f;
        float dx = std::cos(angle), dy = std::sin(angle);
        bool bright = randf(rng) > 0.35f;
        Vec3 col = bright ? rgb(236, 240, 245) : rgb(118, 122, 130);
        float scrRough = bright ? (0.11f + randf(rng) * 0.08f) : (0.30f + randf(rng) * 0.10f);
        float str = 0.35f + randf(rng) * 0.55f;
        int steps = (int)len;
        for (int k = 0; k < steps; k++) {
            float env = std::sin((k / (float)steps) * PI);
            int px = ((int)(x0 + dx * k) + w * 4) & (w - 1);
            int py = ((int)(y0 + dy * k) + h * 4) & (h - 1);
            int idx = py * w + px;
            float a = str * env;
            s.blendAlbedo(idx, col, a * 0.72f);
            s.blendOrm(idx, bright ? 0.98f : 0.78f, scrRough, baseMetal, a * 0.9f);
            s.height[idx] -= (bright ? 0.11f : 0.07f) * a;
            int bx = (px + (horiz ? 0 : 1)) & (w - 1);
            int by = (py + (horiz ? 1 : 0)) & (h - 1);
            s.height[by * w + bx] += 0.04f * a;
        }
    }
}

static void addPaintDrips(Scratch& s, int w, int h, int count, uint32_t seed, const Vec3& col) {
    unsigned rng = seed;
    for (int i = 0; i < count; i++) {
        int x0 = (int)((0.12f + randf(rng) * 0.76f) * w);
        int yTop = (int)((0.28f + randf(rng) * 0.44f) * h);
        int len = (int)((0.04f + randf(rng) * 0.14f) * h);
        for (int dy = 0; dy < len; dy++) {
            int py = yTop - dy;
            if (py < 0 || py >= h) break;
            float t = dy / (float)len;
            int rad = (t > 0.85f) ? 2 : 1;
            for (int dx = -rad; dx <= rad; dx++) {
                int px = (int)clampf((float)(x0 + dx), 0.0f, (float)(w - 1));
                float a = (dx == 0) ? 0.85f : 0.45f;
                int idx = py * w + px;
                s.blendAlbedo(idx, col, a);
                s.blendOrm(idx, 0.96f, 0.38f, 0.0f, a);
            }
        }
    }
}

// Fill transparent RGB pixels by dilating nearby opaque pixels so alpha-cutout mipmaps have ZERO dark halo!
static void bleedAlphaRGB(std::vector<uint8_t>& rgba, int w, int h, int passes) {
    std::vector<uint8_t> tmp(rgba.size());
    for (int pass = 0; pass < passes; pass++) {
        std::memcpy(tmp.data(), rgba.data(), rgba.size());
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                size_t i = ((size_t)y * w + x) * 4;
                if (tmp[i + 3] >= 20) continue;
                int sr = 0, sg = 0, sb = 0, cnt = 0;
                for (int dy = -1; dy <= 1; dy++) {
                    int ny = y + dy;
                    if (ny < 0 || ny >= h) continue;
                    for (int dx = -1; dx <= 1; dx++) {
                        int nx = x + dx;
                        if (nx < 0 || nx >= w) continue;
                        size_t ni = ((size_t)ny * w + nx) * 4;
                        if (tmp[ni + 3] >= 20) {
                            sr += tmp[ni + 0];
                            sg += tmp[ni + 1];
                            sb += tmp[ni + 2];
                            cnt++;
                        }
                    }
                }
                if (cnt > 0) {
                    rgba[i + 0] = (uint8_t)(sr / cnt);
                    rgba[i + 1] = (uint8_t)(sg / cnt);
                    rgba[i + 2] = (uint8_t)(sb / cnt);
                }
            }
        }
    }
}

static Material makeMat(GLuint a, GLuint n, GLuint orm,
                        float rough, float metal, float normStr = 1.0f,
                        float uvScale = 1.0f, bool alphaCutout = false,
                        bool doubleSided = false, bool isWater = false,
                        bool castShadow = true) {
    Material m;
    m.albedoTex = a;
    m.normalTex = n;
    m.ormTex = orm;
    m.color = {1.0f, 1.0f, 1.0f};
    m.roughness = rough;
    m.metallic = metal;
    m.uvScale = uvScale;
    m.emissive = 0.0f;
    m.normalStrength = normStr;
    m.alpha = isWater ? 0.94f : 1.0f;
    m.alphaCutout = alphaCutout;
    m.doubleSided = doubleSided;
    m.unlit = false;
    m.isWater = isWater;
    m.castShadow = castShadow;
    return m;
}

// ============================================================================
// Group 1: Skatepark Ground, Ramps & Curbs
// ============================================================================
static Material buildConcretePlaza(Scratch& s) {
    const int W = 512;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 8, 8, 4, 101u);   // soft trowel tonal mottling
    fillFbmGrid(s.n1, W, W, 32, 32, 3, 211u); // subtle sand aggregate grain
    fillFbmGrid(s.n2, W, W, 16, 16, 1, 409u); // faint organic saw-cut wander

    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        int slabY = (int)(v * 2.0f) & 1;
        float fy = v * 2.0f - (float)slabY;
        float dyEdge = std::min(fy, 1.0f - fy);
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            int slabX = (int)(u * 2.0f) & 1;
            float fx = u * 2.0f - (float)slabX;
            float dxEdge = std::min(fx, 1.0f - fx);

            float slabTint = 0.975f + hash2f(slabX, slabY, 41u) * 0.05f;
            float blotch = s.n0[idx];
            float grain  = s.n1[idx];
            float micro  = hash2f(x >> 1, y >> 1, 307u);
            float warp   = (s.n2[idx] - 0.5f) * 0.0025f;

            // Thin, subtle warm-grey saw-cut expansion joints (2x2 large poured plaza slabs)
            float edgeDist = std::min(dxEdge, dyEdge) + warp;
            float jointMask = 1.0f - smoothstep(0.0020f, 0.0075f, edgeDist);
            float bevelMask = 1.0f - smoothstep(0.0065f, 0.0170f, edgeDist);
            float spall = smoothstep(0.76f, 0.94f, grain) * bevelMask * 0.22f;

            // Sun-bleached Varnhaven warm troweled concrete
            Vec3 baseCol = rgb(146, 143, 137) * slabTint;
            float tone = 0.91f + blotch * 0.14f + (grain - 0.5f) * 0.07f + (micro - 0.5f) * 0.045f;
            Vec3 c = baseCol * tone;
            if (micro > 0.85f) c = c.lerp(rgb(220, 217, 210), 0.22f);
            else if (micro < 0.13f) c = c.lerp(rgb(138, 135, 130), 0.20f);

            // Soft sunlit bevel highlight & warm-grey (never harsh black) control joint
            c = c.lerp(rgb(208, 204, 196), bevelMask * (1.0f - jointMask) * 0.14f);
            c = c.lerp(rgb(126, 122, 116), clampf(jointMask * 0.62f + spall, 0.0f, 0.68f));

            // Smooth troweled concrete heightmap (low amplitude so grazing sunset light stays silky!)
            float hVal = 0.52f + (blotch - 0.5f) * 0.025f + (grain - 0.5f) * 0.040f
                       + (micro - 0.5f) * 0.022f - jointMask * 0.15f - spall * 0.06f;
            float ao = clampf(1.0f - jointMask * 0.24f - spall * 0.10f - (1.0f - blotch) * 0.04f, 0.72f, 1.0f);
            float rough = clampf(0.84f + (1.0f - blotch) * 0.08f + jointMask * 0.06f + (micro - 0.5f) * 0.04f, 0.80f, 0.94f);

            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, 0.0f);
        }
    }
    addScuffArcs(s, W, W, 22, 901u, true, 0.42f, 1);
    addScuffArcs(s, W, W, 12, 977u, false, 0.45f, 1);
    addWaxSmears(s, W, W, 12, 1031u, true, 2, 0.36f);

    buildNormalMap(s, W, W, 0.95f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.86f, 0.0f, 0.48f);
}

static Material buildConcreteBowl(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 8, 8, 4, 521u);   // trowel mottling
    fillFbmGrid(s.n1, W, W, 32, 32, 3, 613u); // fine finish
    fillFbmGrid(s.n2, W, W, 4, 32, 2, 719u);  // horizontal wheel carve flow bands

    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float macro = s.n0[idx];
            float fine  = s.n1[idx];
            float carveLines = s.n2[idx];
            float swirl = std::sin((u * 3.0f + macro * 1.4f) * TAU) * std::cos((v * 3.0f - macro * 1.2f) * TAU);
            float trowel = 0.5f + 0.5f * swirl;

            Vec3 c = rgb(178, 180, 182) * (0.91f + macro * 0.14f + (fine - 0.5f) * 0.045f + trowel * 0.035f);
            float band = smoothstep(0.60f, 0.86f, carveLines);
            c = c.lerp(rgb(156, 158, 162), band * 0.18f);

            float hVal = 0.52f + (macro - 0.5f) * 0.035f + (fine - 0.5f) * 0.030f + trowel * 0.022f;
            float ao = clampf(0.94f + macro * 0.06f, 0.86f, 1.0f);
            float rough = clampf(0.66f - trowel * 0.07f - band * 0.12f + (fine - 0.5f) * 0.05f, 0.46f, 0.78f);

            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, 0.0f);
        }
    }
    addScuffArcs(s, W, W, 20, 1117u, true, 0.38f, 1);
    addWaxSmears(s, W, W, 8, 1181u, false, 2, 0.34f);

    buildNormalMap(s, W, W, 0.85f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.62f, 0.0f, 0.48f);
}

static Material buildPoolTile(Scratch& s) {
    const int W = 512;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 16, 16, 3, 853u); // ceramic glaze variation
    fillFbmGrid(s.n1, W, W, 16, 16, 3, 877u); // calcium waterline scale

    const float invW = 1.0f / W;
    const int NX = 8, NY = 8;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float ty = v * NY;
        int iy = (int)ty & (NY - 1);
        float fy = ty - std::floor(ty);
        float gy = std::min(fy, 1.0f - fy);
        float pilY = smoothstep(0.055f, 0.22f, gy);
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float tx = u * NX;
            int ix = (int)tx & (NX - 1);
            float fx = tx - std::floor(tx);
            float gx = std::min(fx, 1.0f - fx);

            float edge = std::min(gx, gy);
            float grout = 1.0f - smoothstep(0.035f, 0.068f, edge);
            float pillow = smoothstep(0.055f, 0.22f, gx) * pilY;

            float hTile = hash2f(ix, iy, 809u);
            float hTiltX = (hash2f(ix, iy, 821u) - 0.5f) * 0.07f;
            float hTiltY = (hash2f(ix, iy, 829u) - 0.5f) * 0.07f;
            float glazeVar = s.n0[idx];

            Vec3 colDeep = rgb(18, 92, 158);
            Vec3 colTeal = rgb(28, 144, 178);
            Vec3 colSky  = rgb(52, 164, 202);
            Vec3 tileCol = colDeep.lerp(colTeal, hTile);
            if (hTile > 0.72f) tileCol = tileCol.lerp(colSky, (hTile - 0.72f) * 1.8f);
            tileCol = tileCol * (0.76f + 0.30f * pillow + (glazeVar - 0.5f) * 0.14f);

            float scale = smoothstep(0.68f, 0.92f, s.n1[idx]) * 0.24f;
            tileCol = tileCol.lerp(rgb(218, 224, 226), scale);

            Vec3 groutCol = rgb(202, 204, 200) * (0.85f + glazeVar * 0.24f);
            Vec3 c = tileCol.lerp(groutCol, grout);

            float hVal = lerpf(0.54f + pillow * 0.26f + (fx - 0.5f) * hTiltX + (fy - 0.5f) * hTiltY
                               + (glazeVar - 0.5f) * 0.03f,
                               0.14f + glazeVar * 0.08f, grout);
            float ao = lerpf(0.95f + 0.05f * pillow, 0.50f, grout);
            float rough = lerpf(0.11f + scale * 0.35f + (1.0f - pillow) * 0.08f, 0.88f, grout);

            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, 0.0f);
        }
    }
    addScuffArcs(s, W, W, 12, 1291u, true, 0.75f, 1);
    buildNormalMap(s, W, W, 3.0f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.22f, 0.0f, 1.15f);
}

static Material buildAsphalt(Scratch& s) {
    const int W = 512;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 8, 8, 4, 1301u);   // base bitumen & warp
    fillFbmGrid(s.n1, W, W, 64, 64, 3, 1327u); // stone aggregate
    fillFbmGrid(s.n2, W, W, 32, 32, 3, 1481u); // road paint wear
    const int WG = 256;
    fillWorleyEdgeGrid(s.n3, WG, 8, 1423u);

    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float yellowBand = 1.0f - smoothstep(0.014f, 0.020f, std::fabs(v - 0.05f));
        float stallMaskV = smoothstep(0.08f, 0.14f, v) * smoothstep(0.92f, 0.86f, v);
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float baseN = s.n0[idx];
            float agg   = s.n1[idx];
            float wear  = s.n2[idx];
            float grit  = hash2f(x, y, 1361u);

            float wu = u + (baseN - 0.5f) * 0.045f;
            float wv = v + (wear - 0.5f) * 0.032f;
            float edge = sampleGridBilin(s.n3, WG, wu, wv);
            float crack = 1.0f - smoothstep(0.008f, 0.032f, edge);
            float tarSeal = (1.0f - smoothstep(0.025f, 0.068f, edge)) * smoothstep(0.45f, 0.65f, baseN);

            Vec3 c = rgb(54, 56, 61) * (0.78f + baseN * 0.34f + (agg - 0.5f) * 0.28f);
            if (grit > 0.80f) c = c.lerp(rgb(138, 136, 132), 0.45f);
            else if (grit < 0.18f) c = c.lerp(rgb(28, 29, 32), 0.50f);

            c = c.lerp(rgb(26, 27, 30), tarSeal * 0.65f);
            c = c.lerp(rgb(18, 18, 20), crack * 0.85f);

            float whiteLine = (1.0f - smoothstep(0.012f, 0.018f, std::fabs(u - 0.08f))) * stallMaskV;
            float paintMaskW = whiteLine * smoothstep(0.32f, 0.62f, wear) * (1.0f - crack * 0.8f);
            float paintMaskY = yellowBand * smoothstep(0.28f, 0.58f, wear) * (1.0f - crack * 0.8f);

            c = c.lerp(rgb(214, 212, 204), paintMaskW * 0.85f);
            c = c.lerp(rgb(222, 174, 34), paintMaskY * 0.88f);

            float hVal = 0.50f + (agg - 0.5f) * 0.18f + (grit - 0.5f) * 0.12f
                       + (paintMaskW + paintMaskY) * 0.03f - crack * 0.34f;
            float ao = clampf(0.95f - crack * 0.52f - (1.0f - agg) * 0.12f, 0.35f, 1.0f);
            float rough = clampf(0.89f + (grit - 0.5f) * 0.08f - tarSeal * 0.34f
                               - (paintMaskW + paintMaskY) * 0.14f, 0.48f, 0.96f);

            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, 0.0f);
        }
    }
    addScuffArcs(s, W, W, 20, 1511u, true, 0.7f, 1);
    buildNormalMap(s, W, W, 2.0f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.89f, 0.0f, 0.78f);
}

static Material buildSkatelite(Scratch& s) {
    const int W = 512;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 8, 64, 4, 1627u);  // composite fiber grain
    fillFbmGrid(s.n1, W, W, 8, 8, 3, 1657u);   // tonal blotches
    fillFbmGrid(s.n2, W, W, 16, 4, 2, 1693u);  // wheel-track burnishing

    const float invW = 1.0f / W;
    const int NX = 4, NY = 2;
    static const float screwU[3] = {0.06f, 0.50f, 0.94f};
    static const float screwV[4] = {0.05f, 0.35f, 0.65f, 0.95f};

    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float sy = v * NY;
        int iy = (int)sy & (NY - 1);
        float fy = sy - std::floor(sy);
        float ey = std::min(fy, 1.0f - fy);
        int nearScrewJ = -1;
        float bestDV = 1.0f;
        for (int sj = 0; sj < 4; sj++) {
            float dv = (fy - screwV[sj]) * (1.0f / NY);
            if (std::fabs(dv) < 0.010f) { nearScrewJ = sj; bestDV = dv; break; }
        }
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float sx = u * NX;
            int ix = (int)sx & (NX - 1);
            float fx = sx - std::floor(sx);
            float ex = std::min(fx, 1.0f - fx);
            float seam = 1.0f - smoothstep(0.004f, 0.012f, std::min(ex, ey));

            float panelVar = 0.92f + hash2f(ix, iy, 1601u) * 0.16f;
            float fiber = s.n0[idx];
            float blotch = s.n1[idx];
            float burnish = smoothstep(0.55f, 0.85f, s.n2[idx]);

            Vec3 c = rgb(138, 102, 72) * panelVar * (0.87f + fiber * 0.18f + (blotch - 0.5f) * 0.12f);
            c = c.lerp(rgb(164, 132, 98), burnish * 0.20f);
            c = c.lerp(rgb(56, 40, 28), seam * 0.72f);

            float hVal = 0.54f + (fiber - 0.5f) * 0.05f - seam * 0.24f;
            float ao = clampf(0.96f - seam * 0.38f, 0.52f, 1.0f);
            float rough = clampf(0.48f - burnish * 0.10f + (fiber - 0.5f) * 0.06f + seam * 0.28f, 0.32f, 0.84f);
            float metal = 0.0f;

            if (nearScrewJ >= 0) {
                for (int si = 0; si < 3; si++) {
                    float du = (fx - screwU[si]) * (1.0f / NX);
                    float d2 = du * du + bestDV * bestDV;
                    if (d2 < 0.00009f) {
                        float d = std::sqrt(d2);
                        float dimple = 1.0f - smoothstep(0.0045f, 0.0090f, d);
                        float head = 1.0f - smoothstep(0.0032f, 0.0052f, d);
                        bool slot = (std::fabs(du) < 0.0009f && std::fabs(bestDV) < 0.0030f) ||
                                    (std::fabs(bestDV) < 0.0009f && std::fabs(du) < 0.0030f);
                        hVal -= dimple * 0.14f + (slot ? 0.08f : 0.0f);
                        ao = lerpf(ao, 0.66f, dimple * (1.0f - head));
                        c = c.lerp(slot ? rgb(52, 54, 58) : rgb(186, 190, 196), head);
                        rough = lerpf(rough, 0.30f, head);
                        metal = lerpf(metal, 0.88f, head);
                    }
                }
            }

            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, metal);
        }
    }
    addScuffArcs(s, W, W, 16, 1723u, true, 0.65f, 1);
    buildNormalMap(s, W, W, 1.7f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.46f, 0.0f, 0.68f);
}

static Material buildWoodSlat(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 4, 16, 4, 1847u);   // growth ring warp
    fillFbmGrid(s.n1, W, W, 16, 128, 2, 1871u); // fine wood fibers

    const float invW = 1.0f / W;
    const int PLANKS = 6;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float py = v * PLANKS;
        int row = (int)py;
        float fy = py - (float)row;
        float edge = std::min(fy, 1.0f - fy);
        float seam = 1.0f - smoothstep(0.025f, 0.065f, edge);
        float bevel = smoothstep(0.04f, 0.14f, edge);
        float rowTint = 0.84f + hash1f(row, 1801u) * 0.30f;
        float rowShift = hash1f(row, 1823u) * 3.7f;
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float warp = s.n0[idx];
            float fine = s.n1[idx];
            float rings = std::sin(((fy * 2.2f + warp * 2.6f) + rowShift) * TAU) * 0.5f + 0.5f;
            rings *= rings;

            Vec3 c = rgb(178, 134, 88).lerp(rgb(116, 78, 46), rings * 0.65f + (1.0f - fine) * 0.18f) * rowTint;
            c = c.lerp(rgb(154, 142, 128), (1.0f - bevel) * 0.25f);
            c = c.lerp(rgb(34, 24, 16), seam * 0.88f);

            float hVal = 0.52f + bevel * 0.12f - rings * 0.08f + (fine - 0.5f) * 0.07f - seam * 0.45f;
            float ao = clampf(0.96f * (0.42f + 0.58f * bevel) - seam * 0.35f, 0.30f, 1.0f);
            float rough = clampf(0.64f + rings * 0.18f + (1.0f - fine) * 0.08f, 0.52f, 0.90f);

            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, 0.0f);
        }
    }
    buildNormalMap(s, W, W, 2.3f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.72f, 0.0f, 1.0f);
}

static void buildCurbs(Scratch& s, Material& outRed, Material& outYellow) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 8, 8, 4, 1901u);  // paint chip mask
    fillFbmGrid(s.n1, W, W, 32, 32, 3, 1933u); // underlying raw concrete grain
    fillFbmGrid(s.n2, W, W, 4, 64, 2, 1973u);  // horizontal truck gouges
    fillFbmGrid(s.n3, W, W, 8, 16, 2, 1999u);  // wax buildup

    const float invW = 1.0f / W;
    std::vector<float> paintMaskBuf(W * W);
    std::vector<float> waxMaskBuf(W * W);

    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float topWear = smoothstep(0.55f, 0.96f, v);
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float chipN = s.n0[idx];
            float fineC = s.n1[idx];
            float gouge = s.n2[idx];
            float waxN  = s.n3[idx];

            float chipThresh = 0.34f + topWear * 0.36f + (gouge - 0.5f) * 0.14f;
            float paintMask = smoothstep(chipThresh - 0.05f, chipThresh + 0.05f, chipN);
            float wax = topWear * smoothstep(0.42f, 0.78f, waxN);
            paintMaskBuf[idx] = paintMask;
            waxMaskBuf[idx] = wax;

            Vec3 rawConc = rgb(156, 152, 144) * (0.82f + fineC * 0.32f);
            Vec3 redPaint = rgb(198, 44, 38) * (0.88f + chipN * 0.22f);
            Vec3 c = rawConc.lerp(redPaint, paintMask);
            c = c.lerp(rgb(228, 222, 204), wax * 0.42f);

            float hVal = 0.44f + (fineC - 0.5f) * 0.14f + paintMask * 0.18f - topWear * gouge * 0.08f;
            float ao = clampf(0.86f + paintMask * 0.12f - (1.0f - fineC) * 0.10f, 0.55f, 1.0f);
            float rough = lerpf(0.84f, 0.44f, paintMask);
            rough = lerpf(rough, 0.16f, wax * 0.85f);

            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, 0.0f);
        }
    }
    addGrindScratches(s, W, W, 18, 2027u, true, 0.25f);
    buildNormalMap(s, W, W, 2.4f, true);

    GLuint redAlb = uploadAlbedo(s.albedo, W, W);
    GLuint sharedNorm = uploadTex(s.normal, W, W);
    GLuint sharedOrm = uploadTex(s.orm, W, W);
    outRed = makeMat(redAlb, sharedNorm, sharedOrm, 0.50f, 0.0f, 1.05f);

    // YELLOW curb albedo sharing pixel-aligned normal & ORM
    for (int idx = 0; idx < W * W; idx++) {
        float paintMask = paintMaskBuf[idx];
        float wax = waxMaskBuf[idx];
        Vec3 rawConc = rgb(156, 152, 144) * (0.82f + s.n1[idx] * 0.32f);
        Vec3 yelPaint = rgb(228, 178, 30) * (0.88f + s.n0[idx] * 0.22f);
        Vec3 c = rawConc.lerp(yelPaint, paintMask);
        c = c.lerp(rgb(232, 226, 210), wax * 0.38f);
        s.setAlbedo(idx, c);
    }
    outYellow = makeMat(uploadAlbedo(s.albedo, W, W), sharedNorm, sharedOrm, 0.50f, 0.0f, 1.05f);
}

// ============================================================================
// Group 2: Metals & Chain-Link Fencing
// ============================================================================
static Material buildMetalChrome(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 4, 128, 3, 2111u); // directional brushed steel
    fillFbmGrid(s.n1, W, W, 8, 8, 3, 2143u);   // subtle polish mottling

    for (int idx = 0; idx < W * W; idx++) {
        float brush = s.n0[idx];
        float patch = s.n1[idx];
        Vec3 c = rgb(214, 220, 226) * (0.86f + brush * 0.18f + (patch - 0.5f) * 0.08f);
        s.setAlbedo(idx, c);
        s.height[idx] = 0.52f + (brush - 0.5f) * 0.10f;
        s.setOrm(idx, 0.92f + brush * 0.08f,
                 clampf(0.16f + (1.0f - brush) * 0.14f + (1.0f - patch) * 0.08f, 0.12f, 0.38f),
                 0.96f);
    }
    addGrindScratches(s, W, W, 65, 2203u, true, 0.96f);
    addGrindScratches(s, W, W, 20, 2237u, false, 0.95f);
    buildNormalMap(s, W, W, 2.0f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.22f, 0.95f, 0.85f);
}

static Material buildMetalSteel(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 16, 16, 4, 2309u);
    fillFbmGrid(s.n1, W, W, 8, 64, 2, 2341u);

    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float fy = v * 2.0f - std::floor(v * 2.0f);
        float seamH = 1.0f - smoothstep(0.01f, 0.025f, std::min(fy, 1.0f - fy));
        float ry = (fy - 0.10f) * 4.0f;
        bool nearRivetY = std::fabs(ry) < 0.18f;
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float grain = s.n0[idx];
            float streak = s.n1[idx];
            float wear = smoothstep(0.68f, 0.88f, grain) * (0.35f + seamH * 0.65f);

            Vec3 paintCol = rgb(62, 74, 88) * (0.85f + grain * 0.25f + (streak - 0.5f) * 0.08f);
            Vec3 c = paintCol.lerp(rgb(172, 178, 186), wear * 0.72f);
            c = c.lerp(rgb(30, 34, 40), seamH * 0.75f);

            float hVal = 0.50f + (grain - 0.5f) * 0.08f - seamH * 0.30f;
            float ao = clampf(0.95f - seamH * 0.45f, 0.40f, 1.0f);
            float rough = clampf(0.48f + (1.0f - grain) * 0.14f - wear * 0.20f, 0.24f, 0.68f);
            float metal = clampf(0.60f + wear * 0.32f, 0.52f, 0.94f);

            if (nearRivetY) {
                float rx = u * 8.0f - std::floor(u * 8.0f) - 0.5f;
                float r2 = rx * rx + ry * ry;
                if (r2 < 0.032f) {
                    float rMask = 1.0f - smoothstep(0.016f, 0.032f, r2);
                    hVal += rMask * 0.24f;
                    c = c.lerp(rgb(96, 108, 122), rMask * 0.55f);
                    rough = lerpf(rough, 0.34f, rMask);
                    metal = lerpf(metal, 0.82f, rMask);
                }
            }

            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, metal);
        }
    }
    buildNormalMap(s, W, W, 2.0f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.46f, 0.65f, 0.85f);
}

static Material buildChainlink(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 32, 32, 2, 2411u);
    const float invW = 1.0f / W;
    const float CELLS = 6.0f;
    const float wireR = 0.085f;
    const float invWireR = 1.0f / wireR;

    for (int y = 0; y < W; y++) {
        float v = y * invW;
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float a = (u + v) * CELLS;
            float b = (u - v) * CELLS;
            float fa = std::fabs(a - std::floor(a) - 0.5f);
            float fb = std::fabs(b - std::floor(b) - 0.5f);
            float da = 0.5f - fa;
            float db = 0.5f - fb;
            float dMin = std::min(da, db);
            float alpha = 1.0f - smoothstep(wireR - 0.018f, wireR + 0.018f, dMin);

            float na = da * invWireR, nb = db * invWireR;
            float profA = (na < 1.0f) ? std::sqrt(1.0f - na * na) : 0.0f;
            float profB = (nb < 1.0f) ? std::sqrt(1.0f - nb * nb) : 0.0f;
            int ia = (int)std::floor(a + 0.5f);
            int ib = (int)std::floor(b + 0.5f);
            bool aOver = ((ia + ib) & 1) == 0;
            float hVal = aOver ? std::max(profA * 0.95f, profB * 0.60f)
                               : std::max(profB * 0.95f, profA * 0.60f);

            float galv = s.n0[idx];
            // Populate galvanized silver RGB on EVERY pixel so mipmaps never bleed black!
            Vec3 c = rgb(182, 188, 194) * (0.82f + galv * 0.24f + hVal * 0.14f);
            s.setAlbedo(idx, c, alpha);
            s.height[idx] = hVal * 0.6f;
            s.setOrm(idx, 0.78f + hVal * 0.22f, clampf(0.52f + (1.0f - galv) * 0.16f, 0.45f, 0.70f), 0.55f);
        }
    }
    buildNormalMap(s, W, W, 2.6f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.34f, 0.88f, 1.0f, 1.0f, true, true, false, true);
}

// ============================================================================
// Group 3: Varnhaven Architecture, Graffiti & Sponsor Banners
// ============================================================================
static Material buildBrick(Scratch& s) {
    const int W = 512;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 32, 32, 4, 2609u); // clay pitting & mortar texture
    fillFbmGrid(s.n1, W, W, 8, 8, 3, 2671u);   // efflorescence mineral mottling
    fillFbmGrid(s.n2, W, W, 32, 32, 1, 2503u); // subtle mortar edge wobble

    const float invW = 1.0f / W;
    const int ROWS = 8, COLS = 4;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float ry = v * ROWS;
        int row = (int)ry & (ROWS - 1);
        float fy = ry - std::floor(ry);
        float eyBase = std::min(fy, 1.0f - fy);
        float shift = (row & 1) ? 0.5f : 0.0f;
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float rx = u * COLS + shift;
            int col = (int)std::floor(rx) & (COLS - 1);
            float fx = rx - std::floor(rx);

            float wobble = (s.n2[idx] - 0.5f) * 0.024f;
            float ex = std::min(fx, 1.0f - fx) * 2.0f + wobble;
            float ey = eyBase + wobble;
            float minE = std::min(ex, ey);
            float mortar = 1.0f - smoothstep(0.045f, 0.088f, minE);
            float bevel = smoothstep(0.06f, 0.16f, minE);

            float hB1 = hash2f(col, row, 2539u);
            float hB2 = hash2f(col, row, 2579u);
            float clay = s.n0[idx];
            float pores = hash2f(x >> 1, y >> 1, 2633u);

            Vec3 brickCol = rgb(164, 72, 54).lerp(rgb(178, 108, 72), hB1);
            if (hB2 < 0.25f) brickCol = brickCol.lerp(rgb(118, 54, 44), (0.25f - hB2) * 2.6f);
            brickCol = brickCol * (0.80f + clay * 0.30f + (pores - 0.5f) * 0.12f) * (0.84f + 0.16f * bevel);
            float salt = smoothstep(0.78f, 0.94f, s.n1[idx]) * 0.25f;
            brickCol = brickCol.lerp(rgb(212, 206, 196), salt);

            Vec3 mortarCol = rgb(166, 158, 146) * (0.82f + clay * 0.28f);
            Vec3 c = brickCol.lerp(mortarCol, mortar);

            float hVal = lerpf(0.56f + bevel * 0.22f + (clay - 0.5f) * 0.14f + (pores - 0.5f) * 0.09f,
                               0.16f + (clay - 0.5f) * 0.08f, mortar);
            float ao = lerpf(0.88f + bevel * 0.12f, 0.44f, mortar);
            float rough = lerpf(0.76f + (1.0f - clay) * 0.14f, 0.93f, mortar);

            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, 0.0f);
        }
    }
    buildNormalMap(s, W, W, 3.1f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.82f, 0.0f, 1.25f);
}

static Material buildArchConcrete(Scratch& s) {
    const int W = 512;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 8, 8, 4, 2707u);
    fillFbmGrid(s.n1, W, W, 32, 4, 3, 2777u); // vertical rain stain streaks

    const float invW = 1.0f / W;
    static const float hx[2] = {0.25f, 0.75f};
    static const float hy[2] = {0.28f, 0.72f};

    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float py = v * 2.0f - std::floor(v * 2.0f);
        float seamY = 1.0f - smoothstep(0.003f, 0.009f, std::min(py, 1.0f - py));
        float rib = std::sin(v * 16.0f * TAU) * 0.5f + 0.5f;
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float px = u * 2.0f - std::floor(u * 2.0f);
            float seamX = 1.0f - smoothstep(0.003f, 0.009f, std::min(px, 1.0f - px));
            float seam = std::max(seamX, seamY);

            float mott = s.n0[idx];
            float streak = s.n1[idx];
            float grain = hash2f(x >> 1, y >> 1, 2741u);

            Vec3 c = rgb(166, 164, 158) * (0.86f + mott * 0.20f + rib * 0.012f + (grain - 0.5f) * 0.08f);
            c = c.lerp(rgb(112, 108, 100), smoothstep(0.62f, 0.88f, streak) * 0.16f);
            c = c.lerp(rgb(68, 66, 62), seam * 0.42f);

            float hVal = 0.54f + rib * 0.012f + (mott - 0.5f) * 0.08f + (grain - 0.5f) * 0.06f - seam * 0.20f;
            float ao = clampf(0.95f - seam * 0.30f, 0.38f, 1.0f);
            float rough = clampf(0.76f + (1.0f - mott) * 0.14f + seam * 0.15f, 0.60f, 0.94f);

            for (int i = 0; i < 2; i++) {
                float du = px - hx[i];
                if (std::fabs(du) > 0.044f) continue;
                for (int j = 0; j < 2; j++) {
                    float dv = py - hy[j];
                    float d2 = du * du + dv * dv;
                    if (d2 < 0.00176f) {
                        float hole = 1.0f - smoothstep(0.008f, 0.020f, std::sqrt(d2));
                        hVal -= hole * 0.12f;
                        ao = lerpf(ao, 0.70f, hole);
                        c = c.lerp(rgb(54, 52, 48), hole * 0.30f);
                    } else if (dv < 0.0f && dv > -0.22f && std::fabs(du) < 0.022f) {
                        float drip = (1.0f - std::fabs(du) / 0.022f) * (1.0f + dv / 0.22f);
                        c = c.lerp(rgb(122, 104, 86), drip * 0.10f);
                    }
                }
            }

            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, 0.0f);
        }
    }
    buildNormalMap(s, W, W, 2.4f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.78f, 0.0f, 1.1f);
}

static Material buildGlassTower(Scratch& s) {
    const int W = 512;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 16, 16, 1, 2837u); // subtle architectural glass flatness ripple

    const float invW = 1.0f / W;
    const int NX = 4, NY = 8;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float sy = v * NY;
        int story = (int)sy & (NY - 1);
        float fy = sy - std::floor(sy);
        bool spandrel = (fy < 0.22f || fy > 0.95f);
        float slats = 0.5f + 0.5f * std::sin(fy * 52.0f);
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float sx = u * NX;
            int bay = (int)sx & (NX - 1);
            float fx = sx - std::floor(sx);
            bool frame = spandrel || (fx < 0.055f || fx > 0.945f);

            uint32_t roomH = fastHash2((uint32_t)bay, (uint32_t)story, 2801u);
            float roomR = (roomH & 0xFFu) * (1.0f / 255.0f);
            float roomG = ((roomH >> 8) & 0xFFu) * (1.0f / 255.0f);
            float blindHeight = 0.35f + ((roomH >> 16) & 0xFFu) * (0.55f / 255.0f);

            Vec3 c;
            if (frame) {
                c = spandrel ? rgb(56, 64, 74) : rgb(72, 80, 90);
            } else {
                c = rgb(36, 68, 96).lerp(rgb(56, 98, 128), fy * 0.55f + roomR * 0.25f);
                if (fy > blindHeight) c = c.lerp(rgb(96, 118, 134), 0.25f + slats * 0.14f);
                if (roomG > 0.78f && fy > 0.26f && fy < 0.90f) {
                    float glow = (0.35f + 0.45f * (1.0f - fy)) * ((roomG - 0.78f) / 0.22f);
                    c = c.lerp(rgb(236, 192, 118), clampf(glow, 0.0f, 0.58f));
                }
            }

            s.setAlbedo(idx, c);
            s.height[idx] = frame ? (spandrel ? 0.64f : 0.76f) : (0.42f + s.n0[idx] * 0.025f);
            s.setOrm(idx, frame ? 0.88f : 0.96f,
                     frame ? (spandrel ? 0.34f : 0.28f) : 0.07f,
                     frame ? 0.82f : 0.20f);
        }
    }
    buildNormalMap(s, W, W, 2.2f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.14f, 0.26f, 0.85f);
}

static void buildGraffitiMurals(Scratch& s, Material& outG1, Material& outG2) {
    const int W = 512;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 8, 8, 4, 2903u);   // concrete wall base
    fillFbmGrid(s.n1, W, W, 32, 32, 3, 2927u); // concrete grain
    fillFbmGrid(s.n2, W, W, 16, 16, 3, 2957u); // spray overspray edge

    std::vector<uint8_t> wallBaseAlb((size_t)W * W * 4);
    for (int idx = 0; idx < W * W; idx++) {
        float n = s.n0[idx], g = s.n1[idx];
        Vec3 c = rgb(146, 144, 138) * (0.84f + n * 0.26f + (g - 0.5f) * 0.10f);
        s.setAlbedo(idx, c);
        s.height[idx] = 0.50f + (n - 0.5f) * 0.16f + (g - 0.5f) * 0.12f;
        s.setOrm(idx, 0.90f + n * 0.10f, 0.84f, 0.0f);
    }
    std::memcpy(wallBaseAlb.data(), s.albedo.data(), s.albedo.size());
    buildNormalMap(s, W, W, 2.0f, true);
    GLuint sharedNorm = uploadTex(s.normal, W, W);

    const float invW = 1.0f / W;

    // ---- Mural 1: Vibrant Wildstyle "VARNHAVEN / KANTSTEIN" Neon Cyan/Magenta/Gold on Concrete ----
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float spray = s.n2[idx];
            // Vibrant diagonal magenta-to-cyan aerosol backdrop cloud
            float cloudD = std::fabs(v - 0.52f + (u - 0.5f) * 0.18f + (spray - 0.5f) * 0.16f);
            float cloud = 1.0f - smoothstep(0.20f, 0.42f, cloudD);
            if (cloud > 0.01f) {
                Vec3 spCol = rgb(232, 42, 136).lerp(rgb(28, 206, 224), clampf(u * 1.15f, 0.0f, 1.0f));
                s.blendAlbedo(idx, spCol, cloud * 0.86f);
                s.blendOrm(idx, 0.96f, 0.44f, 0.0f, cloud * 0.85f);
            }
            // Bold angled gold lightning slash
            float slash = 1.0f - smoothstep(0.025f, 0.045f, std::fabs((v - 0.50f) - (u - 0.5f) * 0.42f));
            if (slash > 0.01f) {
                s.blendAlbedo(idx, rgb(250, 214, 34), slash * 0.92f);
                s.blendOrm(idx, 0.98f, 0.38f, 0.0f, slash);
            }
            // Gold 5-point street-art star badge in upper-right corner (bounding-box guarded!)
            float sx = u - 0.84f, sy = v - 0.82f;
            if (sx * sx + sy * sy < 0.014f) {
                float dStar = sdStar5(Vec2(sx, sy), 0.082f, 0.45f);
                float stOut = 1.0f - smoothstep(0.004f, 0.014f, dStar);
                float stIn  = 1.0f - smoothstep(-0.004f, 0.004f, dStar);
                if (stOut > 0.01f) s.blendAlbedo(idx, rgb(18, 20, 26), stOut);
                if (stIn > 0.01f)  s.blendAlbedo(idx, rgb(252, 216, 38), stIn);
            }
        }
    }
    stampText(s, W, W, "VARNHAVEN", 0.50f, 0.58f, 0.082f, 0.22f, 0.014f,
              0.018f, 0.030f, rgb(255, 240, 68), rgb(255, 92, 34), rgb(16, 18, 24),
              true, 0.22f, true, 0.36f);
    stampText(s, W, W, "KANTSTEIN", 0.50f, 0.28f, 0.072f, 0.14f, 0.018f,
              0.014f, 0.024f, rgb(92, 248, 255), rgb(28, 138, 224), rgb(16, 18, 24),
              true, 0.16f, true, 0.38f);
    addPaintDrips(s, W, W, 18, 2999u, rgb(255, 92, 34));
    addPaintDrips(s, W, W, 14, 3011u, rgb(28, 206, 224));

    GLuint g1Alb = uploadAlbedo(s.albedo, W, W);
    GLuint g1Orm = uploadTex(s.orm, W, W);
    outG1 = makeMat(g1Alb, sharedNorm, g1Orm, 0.60f, 0.0f, 0.85f);

    // ---- Mural 2: California Sunset Wave + Geometric Street Mural "PORT MEGA" ----
    std::memcpy(s.albedo.data(), wallBaseAlb.data(), s.albedo.size());
    for (int i = 0; i < W * W; i++) s.setOrm(i, 0.94f, 0.84f, 0.0f);

    for (int y = 0; y < W; y++) {
        float v = y * invW;
        Vec3 sky = rgb(72, 26, 118).lerp(rgb(246, 112, 34), smoothstep(0.88f, 0.36f, v));
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float spray = s.n2[idx];
            float frameD = sdRoundBox(Vec2(u - 0.5f, v - 0.5f), Vec2(0.45f, 0.43f), 0.05f)
                         + (spray - 0.5f) * 0.035f;
            float inFrame = 1.0f - smoothstep(-0.008f, 0.016f, frameD);
            if (inFrame > 0.01f) {
                float sunD = Vec2(u - 0.50f, v - 0.62f).len();
                float sun = 1.0f - smoothstep(0.21f, 0.225f, sunD);
                Vec3 art = sky.lerp(rgb(252, 224, 68), sun);
                float w1 = 0.34f + 0.08f * std::sin(u * TAU * 1.5f + 0.4f);
                float w2 = 0.24f + 0.06f * std::sin(u * TAU * 2.2f + 2.1f);
                if (v < w1) art = rgb(24, 152, 168);
                if (std::fabs(v - w1) < 0.014f) art = rgb(244, 248, 250);
                if (v < w2) art = rgb(16, 78, 126);
                if (std::fabs(v - w2) < 0.012f) art = rgb(142, 236, 198);

                float border = smoothstep(-0.022f, -0.006f, frameD) * inFrame;
                art = art.lerp(rgb(18, 20, 26), border);
                s.blendAlbedo(idx, art, inFrame * 0.94f);
                s.blendOrm(idx, 0.98f, 0.42f, 0.0f, inFrame * 0.90f);
            }
        }
    }
    stampText(s, W, W, "PORT", 0.50f, 0.72f, 0.12f, 0.18f, 0.022f,
              0.022f, 0.034f, rgb(252, 252, 248), rgb(252, 214, 72), rgb(18, 18, 24),
              true, -0.14f, true, 0.38f);
    stampText(s, W, W, "MEGA", 0.50f, 0.42f, 0.14f, 0.22f, 0.022f,
              0.024f, 0.038f, rgb(120, 248, 176), rgb(28, 192, 212), rgb(18, 18, 24),
              true, 0.18f, true, 0.38f);
    addPaintDrips(s, W, W, 16, 3089u, rgb(246, 112, 34));
    addPaintDrips(s, W, W, 12, 3109u, rgb(120, 248, 176));

    outG2 = makeMat(uploadAlbedo(s.albedo, W, W), sharedNorm, uploadTex(s.orm, W, W),
                    0.60f, 0.0f, 0.85f);
}

static void buildBanners(Scratch& s, Material& outB1, Material& outB2) {
    const int W = 512;
    s.resize(W, W);
    const float invW = 1.0f / W;

    // Shared woven vinyl banner normal + ORM (stitched hem + 4 corner brass grommets)
    float sinU[512], sinV[512];
    for (int i = 0; i < W; i++) {
        float t = i * invW;
        sinU[i] = std::sin(t * 128.0f * TAU);
        sinV[i] = std::sin(t * 128.0f * TAU);
    }
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float ev = std::min(v, 1.0f - v);
        float gv = std::min(std::fabs(v - 0.045f), std::fabs(v - 0.955f));
        for (int x = 0; x < W; x++) {
            float u = x * invW;
            float weave = sinU[x] * sinV[y] * 0.5f + 0.5f;
            float edge = std::min(std::min(u, 1.0f - u), ev);
            float hem = 1.0f - smoothstep(0.032f, 0.042f, edge);

            float hVal = 0.50f + weave * 0.06f + hem * 0.10f;
            float ao = 0.95f - hem * 0.10f;
            float rough = 0.56f + weave * 0.08f;
            float metal = 0.0f;

            if (gv < 0.024f) {
                float gu = std::min(std::fabs(u - 0.045f), std::fabs(u - 0.955f));
                float gd2 = gu * gu + gv * gv;
                if (gd2 < 0.000484f && gd2 > 0.000064f) {
                    hVal = 0.72f; rough = 0.28f; metal = 0.88f;
                }
            }
            int idx = y * W + x;
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, metal);
        }
    }
    buildNormalMap(s, W, W, 1.6f, false);
    GLuint sharedNorm = uploadTex(s.normal, W, W, true, true);
    GLuint sharedOrm  = uploadTex(s.orm, W, W, true, true);

    // ---- Banner 1: Varnhaven Orange/Black/White Sponsor Banner ----
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float gv = std::min(std::fabs(v - 0.045f), std::fabs(v - 0.955f));
        for (int x = 0; x < W; x++) {
            float u = x * invW;
            float diag = std::fmod(u * 2.5f + v * 0.9f, 1.0f);
            Vec3 c = rgb(24, 26, 30);
            if (v > 0.76f || v < 0.24f) {
                c = (diag < 0.55f) ? rgb(236, 94, 22) : rgb(30, 32, 38);
            } else {
                if (v > 0.72f || v < 0.28f) c = rgb(246, 244, 238);
                else if (std::fabs(u - 0.5f) > 0.44f) c = rgb(236, 94, 22);
            }
            if (gv < 0.024f) {
                float gu = std::min(std::fabs(u - 0.045f), std::fabs(u - 0.955f));
                float gd2 = gu * gu + gv * gv;
                if (gd2 < 0.000484f) c = (gd2 > 0.000081f) ? rgb(196, 168, 92) : rgb(18, 20, 24);
            }
            s.setAlbedo(y * W + x, c);
        }
    }
    stampText(s, W, W, "VARNHAVEN", 0.50f, 0.58f, 0.048f, 0.14f, 0.011f,
              0.011f, 0.016f, rgb(252, 250, 245), rgb(232, 228, 220), rgb(16, 18, 22),
              false, 0.08f, false, 0.5f);
    stampText(s, W, W, "SKATE PRO TOUR", 0.50f, 0.39f, 0.044f, 0.10f, 0.012f,
              0.009f, 0.013f, rgb(248, 126, 34), rgb(234, 82, 20), rgb(16, 18, 22),
              false, 0.08f, false, 0.5f);
    outB1 = makeMat(uploadAlbedo(s.albedo, W, W, true, true), sharedNorm, sharedOrm,
                    0.56f, 0.0f, 0.65f, 1.0f, false, true);

    // ---- Banner 2: Quarry Yard Teal/Gold/Navy Banner ----
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float gv = std::min(std::fabs(v - 0.045f), std::fabs(v - 0.955f));
        Vec3 panelBg = rgb(14, 34, 56).lerp(rgb(22, 108, 132), v);
        for (int x = 0; x < W; x++) {
            float u = x * invW;
            float chev = std::fabs(u - 0.5f) * 0.55f + v;
            Vec3 c = (std::fmod(chev * 3.0f, 1.0f) > 0.62f) ? rgb(24, 146, 166) : rgb(16, 38, 62);
            if (v > 0.22f && v < 0.78f && u > 0.05f && u < 0.95f) {
                c = panelBg;
                if (v > 0.74f || v < 0.26f) c = rgb(242, 192, 46);
            }
            // Gold 5-point star emblems flanking text (bounding-box guarded!)
            float sv = v - 0.50f;
            if (std::fabs(sv) < 0.06f) {
                float sl = u - 0.105f, sr = u - 0.895f;
                if (sl * sl + sv * sv < 0.0036f && sdStar5(Vec2(sl, sv), 0.048f, 0.45f) < 0.0f)
                    c = rgb(246, 198, 52);
                if (sr * sr + sv * sv < 0.0036f && sdStar5(Vec2(sr, sv), 0.048f, 0.45f) < 0.0f)
                    c = rgb(246, 198, 52);
            }
            if (gv < 0.024f) {
                float gu = std::min(std::fabs(u - 0.045f), std::fabs(u - 0.955f));
                float gd2 = gu * gu + gv * gv;
                if (gd2 < 0.000484f) c = (gd2 > 0.000081f) ? rgb(196, 168, 92) : rgb(14, 24, 36);
            }
            s.setAlbedo(y * W + x, c);
        }
    }
    stampText(s, W, W, "QUARRY", 0.50f, 0.60f, 0.052f, 0.13f, 0.011f,
              0.011f, 0.016f, rgb(252, 224, 88), rgb(236, 168, 28), rgb(12, 24, 42),
              false, 0.10f, false, 0.5f);
    stampText(s, W, W, "MEGA PARK", 0.50f, 0.39f, 0.062f, 0.14f, 0.013f,
              0.012f, 0.018f, rgb(246, 252, 255), rgb(142, 232, 242), rgb(12, 24, 42),
              false, 0.10f, false, 0.5f);
    outB2 = makeMat(uploadAlbedo(s.albedo, W, W, true, true), sharedNorm, sharedOrm,
                    0.56f, 0.0f, 0.65f, 1.0f, false, true);
}

// ============================================================================
// Group 4: Skateboard Materials
// ============================================================================
static Material buildGriptape(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 8, 8, 3, 3257u);   // dusty shoe-chalk stance wear
    fillFbmGrid(s.n1, W, W, 128, 128, 1, 3229u);

    for (int y = 0; y < W; y++) {
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float grit = hash2f(x, y, 3203u);
            float micro = s.n1[idx];
            float stanceWear = smoothstep(0.58f, 0.92f, s.n0[idx]) * 0.25f;

            Vec3 c = rgb(24, 25, 28) * (0.72f + grit * 0.45f + (micro - 0.5f) * 0.20f);
            if (grit > 0.93f) c = c.lerp(rgb(132, 134, 138), 0.55f);
            c = c.lerp(rgb(112, 108, 102), stanceWear);

            s.setAlbedo(idx, c);
            s.height[idx] = 0.35f + grit * 0.48f + (micro - 0.5f) * 0.16f;
            s.setOrm(idx, clampf(0.78f + grit * 0.22f, 0.68f, 1.0f),
                     clampf(0.92f + (1.0f - grit) * 0.07f, 0.90f, 0.99f), 0.0f);
        }
    }
    buildNormalMap(s, W, W, 2.2f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.95f, 0.0f, 1.3f);
}

static void buildDeckGraphics(Scratch& s, Material outDecks[4]) {
    const int W = 512;
    s.resize(W, W);
    // Precompute maple grain & center boardslide scuff masks ONCE and reuse across all 4 pro decks!
    fillFbmGrid(s.n0, W, W, 4, 64, 3, 3301u);  // translucent maple wood grain
    fillFbmGrid(s.n1, W, W, 16, 64, 2, 3331u); // boardslide scuff noise

    const float invW = 1.0f / W;
    float midEnv[512];
    for (int x = 0; x < W; x++) {
        float u = x * invW - 0.5f;
        midEnv[x] = std::exp(-u * u * 18.0f);
    }

    for (int y = 0; y < W; y++) {
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float grain = s.n0[idx];
            float slideScuff = midEnv[x] * smoothstep(0.62f, 0.90f, s.n1[idx]);
            s.height[idx] = 0.52f + (grain - 0.5f) * 0.06f - slideScuff * 0.12f;
            s.setOrm(idx, 0.98f - slideScuff * 0.12f,
                     clampf(0.18f + (1.0f - grain) * 0.05f + slideScuff * 0.36f, 0.14f, 0.62f),
                     0.0f);
            // Store wood-expose scuff factor in n1 for instant reuse across all 4 decks
            s.n1[idx] = slideScuff;
        }
    }
    buildNormalMap(s, W, W, 1.2f, false);
    GLuint sharedNorm = uploadTex(s.normal, W, W, true, true);
    GLuint sharedOrm  = uploadTex(s.orm, W, W, true, true);

    auto finishDeckPixel = [&](int idx, Vec3 c) {
        c = c * (0.94f + s.n0[idx] * 0.10f);
        float sc = s.n1[idx];
        if (sc > 0.35f) c = c.lerp(rgb(218, 188, 138), (sc - 0.35f) * 0.70f);
        s.setAlbedo(idx, c);
    };

    // ---- Deck 0: Varnhaven Sunset Wave ----
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float ev = std::min(v, 1.0f - v);
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            Vec3 c = rgb(58, 20, 96).lerp(rgb(242, 92, 42), smoothstep(0.10f, 0.58f, u));
            c = c.lerp(rgb(252, 198, 56), smoothstep(0.55f, 0.92f, u));

            float du = u - 0.52f, dv = (v - 0.50f) * 0.65f;
            if (du * du + dv * dv < 0.0484f) {
                bool stripeGap = (u < 0.50f) && (std::fmod(u * 26.0f, 1.0f) < 0.28f);
                if (!stripeGap)
                    c = rgb(254, 224, 72).lerp(rgb(248, 112, 44), clampf((0.62f - u) * 3.0f, 0.0f, 1.0f));
            }
            float waveY = 0.36f + 0.14f * std::sin(u * TAU * 1.4f + 0.8f) + 0.05f * std::cos(u * TAU * 3.0f);
            if (v < waveY) {
                c = rgb(36, 186, 196).lerp(rgb(14, 62, 112), clampf((waveY - v) * 3.0f, 0.0f, 1.0f));
                if (waveY - v < 0.028f) c = rgb(246, 250, 252);
            }
            float edge = std::min(std::min(u, 1.0f - u), ev);
            if (edge > 0.03f && edge < 0.045f) c = rgb(248, 208, 86);
            finishDeckPixel(idx, c);
        }
    }
    stampText(s, W, W, "VARNHAVEN", 0.50f, 0.72f, 0.056f, 0.14f, 0.010f,
              0.011f, 0.018f, rgb(252, 248, 236), rgb(250, 198, 72), rgb(24, 18, 42),
              true, 0.14f, false, 0.2f);
    outDecks[0] = makeMat(uploadAlbedo(s.albedo, W, W, true, true), sharedNorm, sharedOrm, 0.22f, 0.0f, 0.55f);

    // ---- Deck 1: Slam Clinic Skull over Electric Zigzag Lightning Bolt ----
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float hy = std::fmod(v * 32.0f, 1.0f) - 0.5f;
        float hy2 = hy * hy;
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float px = u - 0.5f, py = v - 0.5f;
            float rad = std::sqrt(px * px + py * py);
            float ang = std::atan2(py, px);
            float rays = std::sin(ang * 14.0f) > 0.0f ? 1.0f : 0.0f;
            Vec3 c = rgb(24, 20, 26).lerp(rgb(174, 24, 34), rays * smoothstep(0.65f, 0.12f, rad));
            float hx = std::fmod(u * 32.0f, 1.0f) - 0.5f;
            if (hx * hx + hy2 < 0.05f && rad > 0.26f) c = c * 0.72f;

            // Sharp 3-segment zigzag electric lightning bolt BEHIND the skull
            Vec2 uv(u, v);
            float b2 = std::min(sdSegment2(uv, {0.16f, 0.88f}, {0.66f, 0.68f}),
                       std::min(sdSegment2(uv, {0.66f, 0.68f}, {0.30f, 0.46f}),
                                sdSegment2(uv, {0.30f, 0.46f}, {0.84f, 0.22f})));
            if (b2 < 0.001225f) { // 0.035^2
                c = (b2 < 0.000484f) ? rgb(252, 224, 34) : rgb(16, 16, 20);
            }

            // Bold stylized bone-cream skull layered ON TOP of lightning bolt
            Vec2 sp(u - 0.50f, v - 0.56f);
            if (std::fabs(sp.x) < 0.22f && std::fabs(sp.y) < 0.24f) {
                float cranium = Vec2(sp.x * 1.04f, (sp.y - 0.04f) * 1.14f).len() - 0.175f;
                float jaw = sdRoundBox(Vec2(sp.x, sp.y + 0.115f), Vec2(0.102f, 0.082f), 0.03f);
                float skullD = std::min(cranium, jaw);
                if (skullD < 0.018f) {
                    c = (skullD < 0.0f) ? rgb(242, 234, 214) : rgb(14, 14, 18);
                    float eyeL = Vec2(sp.x + 0.062f, sp.y - 0.02f).len();
                    float eyeR = Vec2(sp.x - 0.062f, sp.y - 0.02f).len();
                    float nose = Vec2(sp.x * 1.45f, sp.y + 0.052f).len();
                    if (eyeL < 0.044f || eyeR < 0.044f || nose < 0.028f) c = rgb(18, 16, 22);
                    if (sp.y < -0.09f && sp.y > -0.18f && std::fabs(sp.x) < 0.072f) {
                        if (std::fabs(std::fmod((sp.x + 0.09f) * 32.0f, 1.0f) - 0.5f) < 0.13f)
                            c = rgb(20, 18, 24);
                    }
                }
            }
            finishDeckPixel(idx, c);
        }
    }
    stampText(s, W, W, "SLAM CLINIC", 0.50f, 0.14f, 0.046f, 0.10f, 0.008f,
              0.009f, 0.015f, rgb(252, 240, 224), rgb(238, 72, 42), rgb(14, 14, 18),
              true, 0.12f, false, 0.2f);
    outDecks[1] = makeMat(uploadAlbedo(s.albedo, W, W, true, true), sharedNorm, sharedOrm, 0.22f, 0.0f, 0.55f);

    // ---- Deck 2: Retro Pro Diagonal Racing Stripes & Starburst Medallion ----
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float diag = std::fmod(u * 2.4f + v * 1.1f, 1.0f);
            Vec3 c = rgb(36, 142, 166);
            if (diag < 0.24f)      c = rgb(226, 54, 42);
            else if (diag < 0.44f) c = rgb(246, 192, 42);
            else if (diag < 0.54f) c = rgb(242, 236, 222);
            else if (diag < 0.78f) c = rgb(24, 36, 78);

            Vec2 p(u - 0.50f, v - 0.48f);
            float r2 = p.dot(p);
            if (r2 < 0.0576f) { // r < 0.24
                float r = std::sqrt(r2);
                c = rgb(242, 236, 222);
                if (r < 0.21f) c = rgb(22, 28, 48);
                if (r < 0.18f) c = rgb(226, 54, 42);
                float st = sdStar5(p, 0.145f, 0.44f);
                if (st < 0.010f) c = (st < 0.0f) ? rgb(248, 206, 52) : rgb(18, 22, 34);
            }
            finishDeckPixel(idx, c);
        }
    }
    stampText(s, W, W, "PRO SERIES", 0.50f, 0.84f, 0.050f, 0.11f, 0.010f,
              0.010f, 0.016f, rgb(252, 250, 244), rgb(246, 204, 72), rgb(18, 22, 36),
              true, 0.10f, false, 0.2f);
    outDecks[2] = makeMat(uploadAlbedo(s.albedo, W, W, true, true), sharedNorm, sharedOrm, 0.22f, 0.0f, 0.55f);

    // ---- Deck 3: Teal & Gold Street Geometric / Tiger-Shard Pro ----
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float av = std::fabs(v - 0.5f);
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float fold = av * 1.4f + u * 1.2f;
            float band = std::fmod(fold * 3.0f, 1.0f);
            Vec3 c = rgb(18, 24, 30);
            if (band < 0.28f)      c = rgb(24, 168, 162);
            else if (band < 0.42f) c = rgb(238, 186, 48);
            else if (band < 0.48f) c = rgb(244, 242, 232);
            else if (band < 0.78f) c = rgb(18, 78, 86);

            float diam = std::fabs(u - 0.5f) * 1.15f + av * 1.35f;
            if (diam < 0.28f) c = rgb(244, 240, 226);
            if (diam < 0.25f) c = rgb(16, 26, 34);
            if (diam < 0.18f) c = rgb(238, 186, 48);
            if (diam < 0.12f) c = rgb(22, 162, 156);
            finishDeckPixel(idx, c);
        }
    }
    stampText(s, W, W, "MEGA TEAM", 0.50f, 0.50f, 0.058f, 0.13f, 0.011f,
              0.011f, 0.018f, rgb(252, 252, 248), rgb(248, 212, 82), rgb(12, 22, 28),
              true, 0.12f, false, 0.2f);
    outDecks[3] = makeMat(uploadAlbedo(s.albedo, W, W, true, true), sharedNorm, sharedOrm, 0.22f, 0.0f, 0.55f);
}

static Material buildDeckPly(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 8, 64, 3, 3407u);
    const float invW = 1.0f / W;
    static const Vec3 PLY_COLS[7] = {
        {218/255.f, 186/255.f, 134/255.f},
        {186/255.f,  42/255.f,  46/255.f},
        {222/255.f, 192/255.f, 142/255.f},
        { 34/255.f, 114/255.f, 168/255.f},
        {220/255.f, 188/255.f, 138/255.f},
        {186/255.f,  42/255.f,  46/255.f},
        {216/255.f, 184/255.f, 132/255.f}
    };
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float pv = v * 7.0f;
        int ply = std::min(6, (int)pv);
        float fp = pv - (float)ply;
        float glueLine = 1.0f - smoothstep(0.03f, 0.08f, std::min(fp, 1.0f - fp));
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float grain = s.n0[idx];
            Vec3 c = PLY_COLS[ply] * (0.86f + grain * 0.24f);
            c = c.lerp(rgb(64, 46, 32), glueLine * 0.65f);
            s.setAlbedo(idx, c);
            s.height[idx] = 0.52f + (grain - 0.5f) * 0.12f - glueLine * 0.18f;
            s.setOrm(idx, 0.96f - glueLine * 0.20f, 0.44f + (1.0f - grain) * 0.14f, 0.0f);
        }
    }
    buildNormalMap(s, W, W, 1.6f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.48f, 0.0f, 0.75f);
}

static Material buildWheelUrethane(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 16, 8, 3, 3511u);
    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float tread = smoothstep(0.28f, 0.40f, v) * smoothstep(0.72f, 0.60f, v);
        float hubShade = smoothstep(0.0f, 0.14f, v) * smoothstep(1.0f, 0.86f, v);
        float sideRing = (1.0f - smoothstep(0.012f, 0.022f, std::fabs(v - 0.22f)))
                       + (1.0f - smoothstep(0.012f, 0.022f, std::fabs(v - 0.78f)));
        float sideRing2 = (1.0f - smoothstep(0.008f, 0.015f, std::fabs(v - 0.17f)))
                        + (1.0f - smoothstep(0.008f, 0.015f, std::fabs(v - 0.83f)));
        float lathe = std::sin(v * 96.0f * TAU) * 0.5f + 0.5f;
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float dirt = s.n0[idx];
            float dash = (std::fmod(u * 8.0f, 1.0f) < 0.65f) ? 1.0f : 0.0f;

            Vec3 cream = rgb(238, 228, 204) * (0.88f + 0.12f * hubShade);
            Vec3 worn  = rgb(206, 188, 152) * (0.90f + dirt * 0.16f);
            Vec3 c = cream.lerp(worn, tread * (0.55f + dirt * 0.35f));
            c = c.lerp(rgb(208, 48, 38), clampf(sideRing, 0.0f, 1.0f) * 0.92f);
            c = c.lerp(rgb(28, 30, 36), clampf(sideRing2, 0.0f, 1.0f) * dash * 0.88f);

            s.setAlbedo(idx, c);
            s.height[idx] = 0.52f + lathe * 0.05f * tread + (dirt - 0.5f) * 0.06f;
            s.setOrm(idx, 0.90f + 0.08f * hubShade - tread * 0.05f, lerpf(0.32f, 0.58f, tread), 0.0f);
        }
    }
    buildNormalMap(s, W, W, 1.4f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.42f, 0.0f, 0.65f);
}

static Material buildTruckMetal(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 32, 32, 3, 3607u);
    for (int y = 0; y < W; y++) {
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float cast = s.n0[idx];
            float fine = hash2f(x >> 1, y >> 1, 3631u);
            Vec3 c = rgb(202, 206, 212) * (0.88f + cast * 0.16f + (fine - 0.5f) * 0.08f);
            s.setAlbedo(idx, c);
            s.height[idx] = 0.50f + (cast - 0.5f) * 0.14f + (fine - 0.5f) * 0.08f;
            s.setOrm(idx, 0.92f + cast * 0.08f, clampf(0.34f - cast * 0.10f, 0.22f, 0.42f), 0.93f);
        }
    }
    addGrindScratches(s, W, W, 48, 3671u, true, 0.95f);
    buildNormalMap(s, W, W, 1.9f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.28f, 0.92f, 0.8f);
}

// ============================================================================
// Group 5: Skater Apparel & Character Materials
// ============================================================================
static void buildHoodies(Scratch& s, Material outHoodies[4]) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 8, 8, 3, 3701u);

    const float invW = 1.0f / W;
    float knitU[256], ribU[256];
    for (int x = 0; x < W; x++) {
        float u = x * invW;
        knitU[x] = std::sin(u * 96.0f * TAU);
        ribU[x]  = std::sin(u * 64.0f * TAU) * 0.5f + 0.5f;
    }

    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float kY0 = std::sin(v * 96.0f * TAU);
        float kY1 = std::sin(v * 96.0f * TAU + 1.57f);
        bool isRib = (v < 0.09f);
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float weave = (knitU[x] * 0.45f + ((x & 1) ? kY1 : kY0) * 0.55f) * 0.5f + 0.5f;
            float fold = s.n0[idx];
            s.height[idx] = 0.48f + weave * 0.14f + (fold - 0.5f) * 0.10f + (isRib ? ribU[x] * 0.18f : 0.0f);
            s.setOrm(idx, clampf(0.88f + weave * 0.10f, 0.78f, 1.0f),
                     clampf(0.86f + (1.0f - weave) * 0.08f, 0.80f, 0.96f), 0.0f);
        }
    }
    buildNormalMap(s, W, W, 1.7f, true);
    GLuint sharedNorm = uploadTex(s.normal, W, W);
    GLuint sharedOrm  = uploadTex(s.orm, W, W);

    struct HoodieSpec { Vec3 main; Vec3 accent; Vec3 trim; float heather; };
    static const HoodieSpec SPECS[4] = {
        { { 48/255.f,  50/255.f,  56/255.f}, {198/255.f,  38/255.f,  46/255.f}, {238/255.f, 236/255.f, 230/255.f}, 0.10f },
        { { 36/255.f,  86/255.f,  56/255.f}, {232/255.f, 182/255.f,  46/255.f}, {244/255.f, 240/255.f, 224/255.f}, 0.08f },
        { { 34/255.f,  52/255.f,  92/255.f}, {236/255.f, 106/255.f,  32/255.f}, {244/255.f, 244/255.f, 242/255.f}, 0.08f },
        { {168/255.f, 172/255.f, 176/255.f}, { 28/255.f,  30/255.f,  36/255.f}, {214/255.f,  52/255.f,  44/255.f}, 0.24f },
    };

    for (int k = 0; k < 4; k++) {
        const auto& sp = SPECS[k];
        uint32_t seed = 3761u + (uint32_t)k * 53u;
        for (int y = 0; y < W; y++) {
            float v = y * invW;
            bool inBand = (v > 0.56f && v < 0.67f);
            bool inTrim = ((v > 0.67f && v < 0.695f) || (v > 0.535f && v < 0.56f));
            bool isRib  = (v < 0.09f);
            for (int x = 0; x < W; x++) {
                int idx = y * W + x;
                float fleck = (hash2f(x, y, seed) - 0.5f) * sp.heather;
                float fold = (s.n0[idx] - 0.5f) * 0.14f;
                Vec3 c = sp.main * (1.0f + fleck + fold + knitU[x] * 0.03f);
                if (inBand) c = sp.accent * (0.94f + fold * 0.5f);
                else if (inTrim) c = sp.trim * (0.94f + fold * 0.4f);
                if (isRib) c = c * (0.90f + 0.10f * ribU[x]);
                s.setAlbedo(idx, c);
            }
        }
        outHoodies[k] = makeMat(uploadAlbedo(s.albedo, W, W), sharedNorm, sharedOrm, 0.88f, 0.0f, 0.7f);
    }
}

static void buildPants(Scratch& s, Material outPants[3]) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 8, 8, 3, 3821u);   // fabric creases
    fillFbmGrid(s.n1, W, W, 16, 16, 4, 3877u); // stonewash variation
    fillFbmGrid(s.n2, W, W, 4, 32, 2, 3911u);  // horizontal whiskers

    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float diag = std::sin((u + v) * 96.0f * TAU) * 0.5f + 0.5f;
            float weft = std::sin((u - v) * 96.0f * TAU) * 0.5f + 0.5f;
            float seamDist = std::min(std::fabs(u - 0.04f), std::fabs(u - 0.96f));
            float seam = 1.0f - smoothstep(0.008f, 0.020f, seamDist);

            s.height[idx] = 0.48f + diag * 0.14f + weft * 0.04f + (s.n0[idx] - 0.5f) * 0.08f + seam * 0.18f;
            s.setOrm(idx, clampf(0.88f + diag * 0.10f - seam * 0.14f, 0.72f, 1.0f),
                     clampf(0.84f + (1.0f - diag) * 0.08f, 0.78f, 0.94f), 0.0f);
            s.n0[idx] = diag; // reuse n0 for precomputed twill rib!
        }
    }
    buildNormalMap(s, W, W, 1.8f, true);
    GLuint sharedNorm = uploadTex(s.normal, W, W);
    GLuint sharedOrm  = uploadTex(s.orm, W, W);

    struct PantsSpec { Vec3 base; Vec3 fade; Vec3 stitch; float washAmt; };
    static const PantsSpec SPECS[3] = {
        { { 50/255.f,  74/255.f, 114/255.f}, {122/255.f, 146/255.f, 182/255.f}, {198/255.f, 142/255.f,  66/255.f}, 0.42f },
        { {176/255.f, 152/255.f, 116/255.f}, {204/255.f, 184/255.f, 148/255.f}, {148/255.f, 126/255.f,  94/255.f}, 0.24f },
        { { 42/255.f,  44/255.f,  48/255.f}, { 92/255.f,  96/255.f, 102/255.f}, { 78/255.f,  80/255.f,  86/255.f}, 0.36f },
    };

    for (int k = 0; k < 3; k++) {
        const auto& sp = SPECS[k];
        for (int y = 0; y < W; y++) {
            float v = y * invW;
            float kneeBand = std::exp(-((v - 0.52f) * (v - 0.52f)) * 18.0f);
            bool dash = std::fmod(v * 36.0f, 1.0f) < 0.55f;
            for (int x = 0; x < W; x++) {
                int idx = y * W + x;
                float u = x * invW;
                float fadeT = clampf((kneeBand * 0.65f + (s.n1[idx] - 0.45f) * 0.6f + s.n2[idx] * 0.20f) * sp.washAmt, 0.0f, 0.72f);
                Vec3 c = sp.base.lerp(sp.fade, fadeT) * (0.90f + s.n0[idx] * 0.16f);
                if (dash && (std::fabs(u - 0.028f) < 0.005f || std::fabs(u - 0.052f) < 0.005f)) c = sp.stitch;
                s.setAlbedo(idx, c);
            }
        }
        outPants[k] = makeMat(uploadAlbedo(s.albedo, W, W), sharedNorm, sharedOrm,
                              (k == 1) ? 0.84f : 0.86f, 0.0f, (k == 1) ? 0.70f : 0.80f);
    }
}

static Material buildSkin(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 8, 8, 3, 4001u);
    for (int y = 0; y < W; y++) {
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float tone = s.n0[idx];
            float pore = hash2f(x >> 1, y >> 1, 4027u);
            Vec3 c = rgb(218, 170, 134).lerp(rgb(208, 146, 114), (tone - 0.5f) * 0.35f + 0.18f)
                   * (0.96f + (pore - 0.5f) * 0.05f);
            s.setAlbedo(idx, c);
            s.height[idx] = 0.50f + (pore - 0.5f) * 0.08f;
            s.setOrm(idx, 0.96f + pore * 0.04f, clampf(0.50f + (1.0f - tone) * 0.08f, 0.44f, 0.62f), 0.0f);
        }
    }
    buildNormalMap(s, W, W, 0.8f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.52f, 0.0f, 0.35f);
}

static Material buildSneaker(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 32, 32, 3, 4111u); // brushed suede grain
    fillFbmGrid(s.n1, W, W, 16, 16, 3, 4177u); // foxing ollie scuffs

    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        bool isFoxing = (v < 0.22f);
        bool isFoxStripe = (v > 0.19f && v < 0.22f);
        bool isStitchY = (std::fabs(v - 0.30f) < 0.008f);
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float suede = s.n0[idx];
            float micro = hash2f(x >> 1, y >> 1, 4139u);
            Vec3 c;
            float hVal, rough;
            if (isFoxing) {
                float knurl = std::sin(u * 96.0f * TAU) * 0.5f + 0.5f;
                float scuff = smoothstep(0.62f, 0.88f, s.n1[idx]) * 0.32f;
                c = isFoxStripe ? rgb(30, 32, 38) : rgb(236, 234, 228).lerp(rgb(138, 134, 128), scuff);
                hVal = 0.58f + knurl * 0.08f;
                rough = 0.52f + scuff * 0.28f;
            } else {
                c = rgb(44, 48, 58) * (0.86f + suede * 0.24f + (micro - 0.5f) * 0.10f);
                float stripeV = 0.44f + 0.10f * std::sin(u * TAU);
                if (std::fabs(v - stripeV) < 0.042f) c = rgb(236, 234, 228) * (0.94f + micro * 0.06f);
                if (isStitchY && std::fmod(u * 28.0f, 1.0f) < 0.55f) c = rgb(228, 226, 220);
                hVal = 0.48f + (suede - 0.5f) * 0.14f + (micro - 0.5f) * 0.08f;
                rough = 0.88f + (1.0f - suede) * 0.07f;
            }
            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, 0.94f, rough, 0.0f);
        }
    }
    buildNormalMap(s, W, W, 1.8f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.78f, 0.0f, 0.8f);
}

static Material buildCapFabric(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    const float invW = 1.0f / W;
    float ribU[256];
    for (int x = 0; x < W; x++) ribU[x] = std::sin(x * invW * 32.0f * TAU) * 0.5f + 0.5f;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        bool accentBand = (v > 0.16f && v < 0.23f);
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float rib = ribU[x];
            float knit = std::sin(v * 96.0f * TAU + rib * 1.4f) * 0.5f + 0.5f;
            float heather = (hash2f(x, y, 4211u) - 0.5f) * 0.14f;
            Vec3 c = accentBand ? (rgb(218, 86, 36) * (0.86f + rib * 0.18f))
                                : (rgb(52, 56, 66) * (0.82f + rib * 0.22f + knit * 0.08f + heather));
            s.setAlbedo(idx, c);
            s.height[idx] = 0.40f + rib * 0.34f + knit * 0.10f;
            s.setOrm(idx, clampf(0.76f + rib * 0.24f, 0.70f, 1.0f), 0.88f + (1.0f - rib) * 0.07f, 0.0f);
        }
    }
    buildNormalMap(s, W, W, 2.0f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.88f, 0.0f, 0.85f);
}

// ============================================================================
// Group 6: Foliage, Terrain & Seamless Ocean Water
// ============================================================================
static Material buildBark(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 16, 4, 4, 4357u, true);  // vertical bark ridges
    fillFbmGrid(s.n1, W, W, 4, 4, 2, 4391u);         // horizontal ring wobble
    fillFbmGrid(s.n2, W, W, 64, 16, 2, 4421u);       // fibrous bark grain

    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float ridge = s.n0[idx];
            float fiber = s.n2[idx];
            float ringPhase = v * 10.0f + s.n1[idx] * 0.55f;
            float ringFrac = ringPhase - std::floor(ringPhase);
            float ringGroove = 1.0f - smoothstep(0.04f, 0.14f, std::min(ringFrac, 1.0f - ringFrac));

            Vec3 c = rgb(58, 44, 34).lerp(rgb(124, 102, 82), clampf(ridge * 0.85f + fiber * 0.22f - ringGroove * 0.45f, 0.0f, 1.0f));
            s.setAlbedo(idx, c);
            s.height[idx] = clampf(ridge * 0.72f + fiber * 0.16f - ringGroove * 0.34f, 0.0f, 1.0f);
            s.setOrm(idx, clampf(0.45f + ridge * 0.48f - ringGroove * 0.24f, 0.32f, 1.0f),
                     clampf(0.86f + (1.0f - ridge) * 0.10f, 0.80f, 0.97f), 0.0f);
        }
    }
    buildNormalMap(s, W, W, 3.0f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.90f, 0.0f, 1.25f);
}

static Material buildFoliageLeaf(Scratch& s) {
    const int W = 512;
    s.resize(W, W);
    for (int i = 0; i < W * W; i++) {
        s.setAlbedo(i, rgb(70, 112, 48), 0.0f);
        s.height[i] = 0.25f;
        s.setOrm(i, 0.88f, 0.62f, 0.0f);
    }

    // A spray of small leaves on seven twigs, about 10 cm long on the tree
    struct LeafSpec { float cx, cy, ang, len, wid, shade; };
    std::vector<LeafSpec> LEAVES;
    auto rnd = [](int a, unsigned k) { return hash1f(a, 7001u + k); };
    for (int t = 0; t < 7; t++) {
        const float ta = PI * (0.5f + (t - 3) * 0.235f) + (rnd(t, 1) - 0.5f) * 0.15f;
        const float tl = 0.44f + 0.10f * rnd(t, 2);
        const Vec2 root(0.5f, 0.30f), dir(std::cos(ta), std::sin(ta));
        for (int y = 0; y < W; y++) for (int x = 0; x < W; x++) {
            const Vec2 p((x + 0.5f) / W, (y + 0.5f) / W);
            const float d2 = sdSegment2(p, {0.5f, 0.12f}, root), d3 = sdSegment2(p, root, {root.x + dir.x * tl, root.y + dir.y * tl});
            const float d = std::sqrt(std::min(d2, d3));
            if (d > 0.006f) continue;
            const int idx = y * W + x;
            s.setAlbedo(idx, rgb(84, 68, 46), 1.0f - smoothstep(0.003f, 0.006f, d));
            s.height[idx] = 0.40f;
        }
        for (int k = 0; k < 26; k++) {
            const int id = t * 40 + k;
            const float along = tl * (0.10f + 0.92f * k / 26.0f);
            const float sideA = ta + ((k & 1) ? 1.0f : -1.0f) * (0.55f + 0.75f * rnd(id, 3));
            const float len = 0.034f + 0.018f * rnd(id, 4), off = len * (0.8f + 1.1f * rnd(id, 5));
            LEAVES.push_back({clampf(root.x + dir.x * along + std::cos(sideA) * off, 0.06f, 0.94f), clampf(root.y + dir.y * along + std::sin(sideA) * off, 0.06f, 0.94f),
                              sideA, len, len * (0.40f + 0.14f * rnd(id, 6)), 0.62f + 0.42f * rnd(id, 7)});
        }
    }

    for (int li = 0; li < (int)LEAVES.size(); li++) {
        const auto& L = LEAVES[(size_t)li];
        float ca = std::cos(L.ang), sa = std::sin(L.ang);
        float rad = L.len + 0.02f;
        int x0 = std::max(0, (int)std::floor((L.cx - rad) * W));
        int x1 = std::min(W - 1, (int)std::ceil((L.cx + rad) * W));
        int y0 = std::max(0, (int)std::floor((L.cy - rad) * W));
        int y1 = std::min(W - 1, (int)std::ceil((L.cy + rad) * W));
        float hVar = hash1f(li, 4507u);
        Vec3 baseG = rgb(56, 98, 40).lerp(rgb(92, 128, 50), hVar);
        Vec3 tipG  = rgb(124, 152, 64);

        for (int y = y0; y <= y1; y++) {
            float v = (y + 0.5f) / (float)W;
            for (int x = x0; x <= x1; x++) {
                float u = (x + 0.5f) / (float)W;
                float dx = u - L.cx, dy = v - L.cy;
                float lx = (dx * ca + dy * sa) / L.len;
                float ly = (-dx * sa + dy * ca) / L.wid;
                if (lx < -1.0f || lx > 1.0f) continue;

                float halfW = std::sin((lx * 0.5f + 0.5f) * PI) * (1.0f - 0.18f * lx);
                float dEdge = halfW - std::fabs(ly);
                if (dEdge < -0.08f) continue;

                float alpha = smoothstep(-0.06f, 0.08f, dEdge);
                float midrib = 1.0f - smoothstep(0.04f, 0.14f, std::fabs(ly));
                float veinWave = std::sin((lx * 8.0f - std::fabs(ly) * 4.5f) * PI) * 0.5f + 0.5f;
                float sideVein = smoothstep(0.75f, 0.98f, veinWave) * (1.0f - midrib);

                Vec3 col = baseG.lerp(tipG, clampf(lx * 0.5f + 0.5f, 0.0f, 1.0f) * 0.55f) * L.shade;
                col = col.lerp(rgb(138, 184, 72), midrib * 0.35f + sideVein * 0.14f);

                float hLeaf = 0.45f + L.shade * 0.22f + std::fabs(ly) * 0.12f - midrib * 0.08f + sideVein * 0.04f;
                int idx = y * W + x;
                uint8_t* p = &s.albedo[(size_t)idx * 4];
                float prevA = p[3] * (1.0f / 255.0f);
                if (alpha > 0.02f) {
                    float outA = std::max(prevA, alpha);
                    float blend = (prevA < 0.05f) ? 1.0f : alpha;
                    p[0] = toU8(lerpf(p[0] * (1.0f / 255.0f), col.x, blend));
                    p[1] = toU8(lerpf(p[1] * (1.0f / 255.0f), col.y, blend));
                    p[2] = toU8(lerpf(p[2] * (1.0f / 255.0f), col.z, blend));
                    p[3] = toU8(outA);
                    s.height[idx] = lerpf(s.height[idx], hLeaf, blend);
                    s.setOrm(idx, clampf(0.74f + L.shade * 0.24f, 0.65f, 1.0f),
                             clampf(0.56f - midrib * 0.10f, 0.40f, 0.72f), 0.0f);
                }
            }
        }
    }
    bleedAlphaRGB(s.albedo, W, W, 3);
    buildNormalMap(s, W, W, 2.2f, false);
    return makeMat(uploadAlbedo(s.albedo, W, W, true, true), uploadTex(s.normal, W, W, true, true),
                   uploadTex(s.orm, W, W, true, true),
                   0.58f, 0.0f, 0.85f, 1.0f, true, true, false, true);
}

static Material buildPalmFrond(Scratch& s) {
    const int W = 512;
    s.resize(W, W);
    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = (y + 0.5f) * invW;
        float stemX = 0.50f + 0.025f * std::sin(v * PI);
        float sv = std::sin(clampf(v, 0.0f, 0.98f) * PI);
        float span = 0.46f * std::sqrt(std::max(sv, 0.0f)) * (0.85f + 0.15f * sv);
        float stemHalfW = lerpf(0.014f, 0.004f, v);
        float invSpan = 1.0f / std::max(span, 0.02f);

        for (int x = 0; x < W; x++) {
            float u = (x + 0.5f) * invW;
            float dx = u - stemX;
            float adx = std::fabs(dx);

            float alpha = 0.0f;
            Vec3 col = rgb(72, 142, 48);
            float hVal = 0.45f, ao = 0.92f, rough = 0.50f;

            if (v > 0.02f && v < 0.96f && adx < stemHalfW + 0.01f) {
                float aS = 1.0f - smoothstep(-0.004f, 0.006f, adx - stemHalfW);
                alpha = std::max(alpha, aS);
                col = rgb(126, 152, 66).lerp(rgb(92, 134, 48), v);
                hVal = 0.72f - (adx / std::max(stemHalfW, 0.001f)) * 0.14f;
                rough = 0.58f;
            }
            if (v > 0.07f && v < 0.97f && adx > stemHalfW * 0.5f && adx < span + 0.03f) {
                float fracSpan = clampf(adx * invSpan, 0.0f, 1.2f);
                float vRoot = v - adx * 0.42f + adx * adx * 0.25f;
                float pairCoord = vRoot * 34.0f;
                int pairIdx = (int)std::floor(pairCoord);
                float centerDist = std::fabs((pairCoord - (float)pairIdx) - 0.5f) * 2.0f;

                float bladeHalfW = (0.80f * (1.0f - fracSpan * 0.80f)) * smoothstep(0.05f, 0.14f, vRoot);
                float inSpan = 1.0f - smoothstep(0.92f, 1.03f, fracSpan);
                float aLeaf = smoothstep(-0.08f, 0.12f, bladeHalfW - centerDist) * inSpan;
                if (aLeaf > alpha) {
                    alpha = aLeaf;
                    float lVar = hash1f(pairIdx + (dx > 0 ? 100 : 0), 4603u);
                    col = rgb(62, 104, 44).lerp(rgb(118, 146, 62), fracSpan * 0.65f + lVar * 0.25f);
                    float rib = 1.0f - smoothstep(0.0f, 0.28f, centerDist);
                    col = col.lerp(rgb(150, 168, 84), rib * 0.28f);
                    hVal = 0.64f - centerDist * 0.22f;
                    ao = clampf(0.76f + fracSpan * 0.22f, 0.72f, 1.0f);
                    rough = clampf(0.46f + (1.0f - rib) * 0.12f, 0.38f, 0.64f);
                }
            }
            int idx = y * W + x;
            s.setAlbedo(idx, col, alpha);
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, 0.0f);
        }
    }
    bleedAlphaRGB(s.albedo, W, W, 3);
    buildNormalMap(s, W, W, 2.3f, false);
    return makeMat(uploadAlbedo(s.albedo, W, W, true, true), uploadTex(s.normal, W, W, true, true),
                   uploadTex(s.orm, W, W, true, true),
                   0.50f, 0.0f, 0.9f, 1.0f, true, true, false, true);
}

static Material buildGrass(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 8, 8, 4, 4703u);
    fillFbmGrid(s.n1, W, W, 64, 32, 3, 4733u);

    const float invW = 1.0f / W;
    float stripeU[256];
    for (int x = 0; x < W; x++) stripeU[x] = 0.94f + 0.08f * (std::sin(x * invW * 2.0f * TAU) * 0.5f + 0.5f);

    for (int y = 0; y < W; y++) {
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float patch = s.n0[idx];
            float blades = s.n1[idx];
            float tufts = hash2f(x >> 1, y >> 1, 4783u);

            Vec3 c = rgb(58, 98, 42).lerp(rgb(88, 118, 50), patch) * stripeU[x];
            c = c.lerp(rgb(76, 62, 42), smoothstep(0.32f, 0.06f, blades) * 0.55f);
            c = c * (0.82f + tufts * 0.34f);

            s.setAlbedo(idx, c);
            s.height[idx] = 0.30f + blades * 0.42f + tufts * 0.24f;
            s.setOrm(idx, clampf(0.55f + blades * 0.42f, 0.45f, 1.0f),
                     clampf(0.80f + (1.0f - tufts) * 0.14f, 0.72f, 0.95f), 0.0f);
        }
    }
    buildNormalMap(s, W, W, 1.3f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.82f, 0.0f, 0.55f);
}

static Material buildOceanWater(Scratch& s) {
    const int W = 512;
    s.resize(W, W);
    // Hero 512x512 100% seamlessly tileable ocean wave normal map (zero pow() in inner loop!)
    fillFbmGrid(s.n0, W, W, 16, 16, 3, 4903u, true);  // wind chop
    fillFbmGrid(s.n1, W, W, 64, 64, 2, 4937u, false); // capillary ripples

    struct WaveComp { float kx, ky, amp, phase; };
    static const WaveComp WAVES[6] = {
        { 2.0f,  1.0f, 0.24f, 0.4f},
        {-1.0f,  3.0f, 0.19f, 1.7f},
        { 3.0f, -2.0f, 0.15f, 2.9f},
        { 4.0f,  3.0f, 0.11f, 0.8f},
        {-5.0f,  2.0f, 0.08f, 4.1f},
        { 2.0f, -6.0f, 0.06f, 5.2f},
    };
    const float invW = 1.0f / W;
    // Precompute sin/cos along X and Y so each pixel uses pure multiply-add (zero trig in inner loop!)
    float sinX[6][512], cosX[6][512], sinY[6][512], cosY[6][512];
    for (int k = 0; k < 6; k++) {
        for (int i = 0; i < W; i++) {
            float t = i * invW * TAU;
            float ax = WAVES[k].kx * t + WAVES[k].phase;
            float ay = WAVES[k].ky * t;
            sinX[k][i] = std::sin(ax); cosX[k][i] = std::cos(ax);
            sinY[k][i] = std::sin(ay); cosY[k][i] = std::cos(ay);
        }
    }

    for (int y = 0; y < W; y++) {
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float h = 0.0f;
            for (int k = 0; k < 6; k++) {
                float sn = 0.5f + 0.5f * (sinX[k][x] * cosY[k][y] + cosX[k][x] * sinY[k][y]);
                // Trochoidal crest sharpening without expensive pow(): sn^1.5 ~ sn * (0.35 + 0.65*sn)
                h += WAVES[k].amp * sn * (0.35f + 0.65f * sn);
            }
            float hTotal = clampf(h * 0.68f + s.n0[idx] * 0.22f + s.n1[idx] * 0.10f, 0.0f, 1.0f);
            s.height[idx] = hTotal;
        }
    }
    buildNormalMap(s, W, W, 3.2f, true);
    GLuint normTex = uploadTex(s.normal, W, W);

    // Compact 128x128 coastal deep ocean albedo & ORM (WATER_FS uses normalTex + procedural body colors)
    const int AW = 128;
    s.albedo.resize((size_t)AW * AW * 4);
    s.orm.resize((size_t)AW * AW * 4);
    for (int y = 0; y < AW; y++) {
        for (int x = 0; x < AW; x++) {
            int idx = y * AW + x;
            float hTotal = s.height[(size_t)(y * 4) * W + (x * 4)];
            Vec3 c = rgb(16, 68, 104).lerp(rgb(34, 114, 144), smoothstep(0.35f, 0.85f, hTotal));
            s.setAlbedo(idx, c, 0.94f);
            s.setOrm(idx, 1.0f, 0.07f, 0.0f);
        }
    }
    return makeMat(uploadAlbedo(s.albedo, AW, AW), normTex, uploadTex(s.orm, AW, AW),
                   0.07f, 0.0f, 1.0f, 1.0f, false, false, true, false);
}

// ============================================================================
// Group 7: 6-District Varnhaven Open-World Procedural Materials & Fallbacks
// ============================================================================
static Material buildMarblePlaza(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 4, 4, 4, 5101u);          // warm travertine mineral tone
    fillFbmGrid(s.n1, W, W, 8, 8, 4, 5147u, true);    // delicate ridged marble veins
    fillFbmGrid(s.n2, W, W, 32, 32, 2, 5189u);        // fine honed limestone grain

    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        int ty = (int)(v * 2.0f) & 1;
        float fy = v * 2.0f - (float)ty;
        float ey = std::min(fy, 1.0f - fy);
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            int tx = (int)(u * 2.0f) & 1;
            float fx = u * 2.0f - (float)tx;
            float ex = std::min(fx, 1.0f - fx);
            float e = std::min(ex, ey);

            float grout = 1.0f - smoothstep(0.005f, 0.014f, e);
            float bevel = smoothstep(0.010f, 0.030f, e);
            float slabShift = 0.96f + hash2f(tx, ty, 5209u) * 0.08f;

            float tone = s.n0[idx];
            float vein = smoothstep(0.76f, 0.94f, s.n1[idx]);
            float grain = (s.n2[idx] - 0.5f) * 0.06f;

            Vec3 c = rgb(222, 214, 198).lerp(rgb(198, 188, 170), tone * 0.65f) * slabShift;
            c = c.lerp(rgb(164, 148, 128), vein * 0.42f);
            c = c * (1.0f + grain) * (0.92f + 0.08f * bevel);
            c = c.lerp(rgb(122, 116, 108), grout * 0.85f);

            float hVal = lerpf(0.56f + bevel * 0.14f + grain * 0.35f - vein * 0.05f, 0.22f, grout);
            float ao = lerpf(0.92f + bevel * 0.08f, 0.50f, grout);
            float rough = lerpf(clampf(0.36f + (1.0f - tone) * 0.14f + vein * 0.08f, 0.30f, 0.56f), 0.88f, grout);

            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, 0.0f);
        }
    }
    buildNormalMap(s, W, W, 1.8f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.42f, 0.0f, 0.80f);
}

static Material buildCorrugatedMetal(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 8, 8, 3, 5303u);   // industrial coating mottling
    fillFbmGrid(s.n1, W, W, 32, 4, 3, 5347u);  // vertical rain grime streaks

    // Neutral light painted steel base so Quarry containers & warehouses vertex-tint richly!
    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float horizSeam = 1.0f - smoothstep(0.004f, 0.012f, std::min(v, 1.0f - v));
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            // 8 trapezoidal corrugated ribs across U (authentic shipping container profile)
            float phase = std::fmod(u * 8.0f, 1.0f);
            float distMid = std::fabs(phase - 0.5f) * 2.0f; // 0 at crest, 1 at valley
            float rib = 1.0f - smoothstep(0.28f, 0.72f, distMid);
            float slopeMask = smoothstep(0.22f, 0.36f, distMid) * (1.0f - smoothstep(0.64f, 0.78f, distMid));

            float mottle = s.n0[idx];
            float streak = smoothstep(0.60f, 0.88f, s.n1[idx]);
            float speck = (hash2f(x >> 1, y >> 1, 5393u) - 0.5f) * 0.05f;

            float shade = 0.84f + rib * 0.16f + (mottle - 0.5f) * 0.08f + speck - streak * 0.10f - horizSeam * 0.25f;
            Vec3 c = rgb(220, 224, 228) * clampf(shade, 0.45f, 1.05f);
            // Subtle exposed metallic wear along outer rib crests
            float wear = smoothstep(0.85f, 0.98f, rib) * smoothstep(0.66f, 0.88f, mottle);
            c = c.lerp(rgb(238, 240, 244), wear * 0.45f);

            float hVal = clampf(0.18f + rib * 0.74f - horizSeam * 0.18f + speck * 0.2f, 0.05f, 0.98f);
            float ao = clampf(0.60f + rib * 0.38f - slopeMask * 0.06f - horizSeam * 0.25f, 0.38f, 1.0f);
            float rough = clampf(0.46f + (1.0f - rib) * 0.12f + streak * 0.14f - wear * 0.18f, 0.24f, 0.78f);
            float metal = clampf(0.68f + wear * 0.24f - streak * 0.16f, 0.40f, 0.94f);

            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, metal);
        }
    }
    buildNormalMap(s, W, W, 3.2f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.48f, 0.70f, 1.15f);
}

static Material buildSandBeach(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 8, 8, 3, 5501u);    // soft coastal sand dune undulations
    fillFbmGrid(s.n1, W, W, 64, 64, 2, 5531u);  // fine silica mineral grain

    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float dune = s.n0[idx];
            float grain = s.n1[idx];
            float sparkle = hash2f(x, y, 5569u);
            float ripple = std::sin((v * 14.0f + (dune - 0.5f) * 1.35f + std::sin(u * TAU) * 0.15f) * TAU) * 0.5f + 0.5f;

            Vec3 c = rgb(228, 208, 170).lerp(rgb(206, 182, 144), clampf(dune * 0.65f + (1.0f - ripple) * 0.28f, 0.0f, 1.0f));
            c = c * (0.92f + grain * 0.14f);
            if (sparkle > 0.94f) c = c.lerp(rgb(248, 242, 224), 0.35f);

            float hVal = clampf(0.32f + ripple * 0.36f + dune * 0.18f + (grain - 0.5f) * 0.14f, 0.0f, 1.0f);
            float ao = clampf(0.84f + ripple * 0.14f, 0.76f, 1.0f);
            float rough = (sparkle > 0.95f) ? 0.52f : clampf(0.88f + (1.0f - grain) * 0.08f, 0.82f, 0.97f);

            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, 0.0f);
        }
    }
    buildNormalMap(s, W, W, 1.9f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.92f, 0.0f, 0.85f);
}

static Material buildGraffiti3Fallback(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 8, 8, 3, 5701u);
    fillFbmGrid(s.n1, W, W, 16, 16, 3, 5743u);
    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float u = x * invW;
            float n = s.n0[idx];
            Vec3 c = rgb(146, 144, 138) * (0.86f + n * 0.24f);
            float d = Vec2(u - 0.5f, v - 0.5f).len() + (s.n1[idx] - 0.5f) * 0.14f;
            float splash = 1.0f - smoothstep(0.24f, 0.44f, d);
            if (splash > 0.01f) {
                Vec3 sp = rgb(148, 232, 46).lerp(rgb(30, 146, 224), u);
                c = c.lerp(sp, splash * 0.88f);
            }
            s.setAlbedo(idx, c);
            s.height[idx] = 0.50f + (n - 0.5f) * 0.16f;
            s.setOrm(idx, 0.90f + n * 0.10f, lerpf(0.84f, 0.42f, splash), 0.0f);
        }
    }
    stampText(s, W, W, "SHRED", 0.50f, 0.52f, 0.11f, 0.22f, 0.018f,
              0.020f, 0.032f, rgb(255, 224, 52), rgb(246, 98, 34), rgb(16, 18, 24),
              true, 0.16f, true, 0.38f);
    buildNormalMap(s, W, W, 1.9f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.60f, 0.0f, 0.85f);
}

static Material buildSignSkateshopFallback(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = y * invW;
        float ev = std::min(v, 1.0f - v);
        for (int x = 0; x < W; x++) {
            float u = x * invW;
            float edge = std::min(std::min(u, 1.0f - u), ev);
            Vec3 c = rgb(24, 78, 92);
            if (edge > 0.035f && edge < 0.055f) c = rgb(242, 234, 214);
            int idx = y * W + x;
            s.setAlbedo(idx, c);
            s.height[idx] = 0.52f;
            s.setOrm(idx, 0.94f, 0.38f, 0.24f);
        }
    }
    stampText(s, W, W, "VARNHAVEN", 0.50f, 0.62f, 0.068f, 0.18f, 0.012f,
              0.014f, 0.020f, rgb(246, 240, 224), rgb(228, 218, 196), rgb(14, 34, 42),
              false, 0.04f, false, 0.36f);
    stampText(s, W, W, "SKATE SHOP", 0.50f, 0.34f, 0.056f, 0.13f, 0.012f,
              0.011f, 0.016f, rgb(246, 122, 42), rgb(224, 84, 26), rgb(14, 34, 42),
              false, 0.04f, false, 0.36f);
    buildNormalMap(s, W, W, 1.2f, false);
    return makeMat(uploadAlbedo(s.albedo, W, W, true, true), uploadTex(s.normal, W, W, true, true),
                   uploadTex(s.orm, W, W, true, true), 0.38f, 0.24f, 0.55f);
}

// ============================================================================
// Group 7b: V3 AAA Remaster Procedural Fallbacks & Glossy Clearcoat Car Paint
// ============================================================================
static Material buildStorefrontFallback(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 16, 16, 3, 6101u);
    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = (y + 0.5f) * invW;
        for (int x = 0; x < W; x++) {
            float u = (x + 0.5f) * invW;
            int idx = y * W + x;
            float n = (s.n0[idx] - 0.5f) * 0.08f;
            bool inWinL = (u > 0.11f && u < 0.35f && v > 0.10f && v < 0.60f);
            bool inWinR = (u > 0.65f && u < 0.89f && v > 0.10f && v < 0.60f);
            bool inDoor = (u > 0.38f && u < 0.62f && v > 0.02f && v < 0.56f);
            bool inFascia = (v > 0.63f && v < 0.82f);
            bool inCornice = (v >= 0.82f);

            Vec3 c = rgb(188, 128, 96) * (1.0f + n);
            float hVal = 0.56f + n * 0.6f;
            float ao = 0.90f;
            float rough = 0.84f;
            float metal = 0.0f;

            if (inWinL || inWinR || inDoor) {
                bool mullion = (std::fabs(u - 0.23f) < 0.012f) || (std::fabs(u - 0.77f) < 0.012f) ||
                               (std::fabs(u - 0.50f) < 0.014f && inDoor) ||
                               (std::fabs(v - 0.48f) < 0.014f);
                if (mullion) {
                    c = rgb(52, 46, 42);
                    hVal = 0.68f; ao = 0.84f; rough = 0.32f; metal = 0.72f;
                } else {
                    c = rgb(198, 174, 140).lerp(rgb(112, 134, 148), 0.35f + v * 0.3f);
                    hVal = 0.36f; ao = 0.96f; rough = 0.12f; metal = 0.08f;
                }
            } else if (inFascia) {
                c = rgb(222, 206, 182) * (1.0f + n * 0.5f);
                hVal = 0.60f; rough = 0.82f;
            } else if (inCornice) {
                c = rgb(176, 108, 82) * (1.0f + n * 0.5f);
                hVal = 0.72f; rough = 0.78f;
            }
            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, metal);
        }
    }
    buildNormalMapXY(s, W, W, 1.8f, true, false);
    Material m = makeMat(uploadRGBAFastMipsXY(s.albedo.data(), W, W, true, false, true, true),
                         uploadRGBAFastMipsXY(s.normal.data(), W, W, true, false, true, false),
                         uploadRGBAFastMipsXY(s.orm.data(), W, W, true, false, true, false),
                         0.65f, 0.0f, 0.90f);
    m.emissive = 0.055f;
    return m;
}

static Material buildAwningFallback(Scratch& s) {
    const int W = 128;
    s.resize(W, W);
    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = (y + 0.5f) * invW;
        float sy = std::sin(v * 64.0f * TAU);
        for (int x = 0; x < W; x++) {
            float u = (x + 0.5f) * invW;
            int idx = y * W + x;
            float fx = std::fmod(u * 8.0f, 1.0f);
            float weave = (std::sin(u * 64.0f * TAU) * sy) * 0.5f + 0.5f;
            Vec3 c = rgb(228, 218, 194);
            if (fx > 0.25f && fx < 0.75f) {
                c = rgb(36, 126, 144);
            } else if (std::fabs(fx - 0.16f) < 0.045f || std::fabs(fx - 0.84f) < 0.045f) {
                c = rgb(198, 96, 68);
            }
            c = c * (0.95f + weave * 0.09f);
            s.setAlbedo(idx, c);
            s.height[idx] = 0.48f + weave * 0.14f;
            s.setOrm(idx, 0.84f + weave * 0.12f, 0.88f, 0.0f);
        }
    }
    buildNormalMap(s, W, W, 1.5f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.88f, 0.0f, 0.75f, 1.0f, false, true);
}

static Material buildCliffRockFallback(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 4, 16, 4, 6203u);         // stratified horizontal sandstone bands
    fillFbmGrid(s.n1, W, W, 8, 8, 4, 6247u, true);    // fractured sedimentary ledges
    fillFbmGrid(s.n2, W, W, 32, 32, 2, 6287u);        // sandstone grit
    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = (y + 0.5f) * invW;
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float strata = std::sin((v * 14.0f + s.n0[idx] * 2.2f) * TAU) * 0.5f + 0.5f;
            float crack = smoothstep(0.68f, 0.94f, s.n1[idx]);
            float grit = (s.n2[idx] - 0.5f) * 0.12f;
            Vec3 c = rgb(196, 152, 98).lerp(rgb(154, 110, 74), strata * 0.65f);
            c = c.lerp(rgb(102, 80, 56), crack * 0.55f) * (1.0f + grit);
            float hVal = clampf(0.45f + strata * 0.35f - crack * 0.32f + grit * 0.4f, 0.05f, 0.98f);
            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, clampf(0.50f + hVal * 0.50f, 0.35f, 1.0f), clampf(0.92f - hVal * 0.10f, 0.80f, 0.98f), 0.0f);
        }
    }
    buildNormalMap(s, W, W, 3.0f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.90f, 0.0f, 1.25f);
}

static Material buildPierWoodFallback(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 4, 32, 4, 6301u);         // long horizontal driftwood grain
    fillFbmGrid(s.n1, W, W, 16, 16, 2, 6343u);
    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        float v = (y + 0.5f) * invW;
        int plank = (int)(v * 8.0f) & 7;
        float fy = v * 8.0f - std::floor(v * 8.0f);
        float gap = 1.0f - smoothstep(0.025f, 0.060f, std::min(fy, 1.0f - fy));
        float tint = 0.88f + hash1f(plank, 6373u) * 0.24f;
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float grain = s.n0[idx];
            Vec3 wood = rgb(174, 146, 114).lerp(rgb(132, 108, 84), grain * 0.70f) * tint;
            Vec3 c = wood.lerp(rgb(26, 22, 18), gap * 0.92f);
            float hVal = lerpf(0.56f + (grain - 0.5f) * 0.24f, 0.08f, gap);
            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, lerpf(0.88f, 0.28f, gap), lerpf(0.78f, 0.96f, gap), 0.0f);
        }
    }
    buildNormalMap(s, W, W, 2.4f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.78f, 0.0f, 1.10f);
}

static Material buildRoadMarkedFallback(Scratch& s) {
    const int W = 256;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 32, 32, 3, 6401u);
    fillFbmGrid(s.n1, W, W, 8, 8, 3, 6449u);
    const float invW = 1.0f / W;
    for (int y = 0; y < W; y++) {
        for (int x = 0; x < W; x++) {
            float u = (x + 0.5f) * invW;
            int idx = y * W + x;
            float agg = s.n0[idx];
            float patch = s.n1[idx];
            Vec3 c = rgb(72, 74, 78) * (0.82f + agg * 0.34f) * (0.90f + patch * 0.18f);
            float hVal = 0.36f + agg * 0.38f;
            float ao = 0.62f + agg * 0.36f;
            float rough = 0.88f - agg * 0.10f;

            float dYellow = std::min(std::fabs(u - 0.482f), std::fabs(u - 0.518f));
            float yellowMask = 1.0f - smoothstep(0.008f, 0.012f, dYellow);
            float dWhite = std::min(std::fabs(u - 0.080f), std::fabs(u - 0.920f));
            float whiteMask = 1.0f - smoothstep(0.009f, 0.013f, dWhite);
            if (yellowMask > 0.01f) {
                c = c.lerp(rgb(218, 166, 44) * (0.90f + agg * 0.16f), yellowMask * 0.92f);
                hVal = lerpf(hVal, 0.66f, yellowMask);
                ao = lerpf(ao, 0.95f, yellowMask);
                rough = lerpf(rough, 0.44f, yellowMask);
            }
            if (whiteMask > 0.01f) {
                c = c.lerp(rgb(218, 220, 216) * (0.90f + agg * 0.16f), whiteMask * 0.90f);
                hVal = lerpf(hVal, 0.66f, whiteMask);
                ao = lerpf(ao, 0.95f, whiteMask);
                rough = lerpf(rough, 0.46f, whiteMask);
            }
            s.setAlbedo(idx, c);
            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, 0.0f);
        }
    }
    buildNormalMapXY(s, W, W, 2.2f, false, true);
    return makeMat(uploadRGBAFastMipsXY(s.albedo.data(), W, W, true, true, false, true),
                   uploadRGBAFastMipsXY(s.normal.data(), W, W, true, true, false, false),
                   uploadRGBAFastMipsXY(s.orm.data(), W, W, true, true, false, false),
                   0.85f, 0.0f, 1.05f);
}

static Material buildCarPaint(Scratch& s) {
    // Neutral light pearl-metallic clearcoat base (vertex/material color tints cleanly per car!)
    const int W = 128;
    s.resize(W, W);
    fillFbmGrid(s.n0, W, W, 16, 16, 2, 6503u);        // ultra-subtle clearcoat orange-peel
    for (int y = 0; y < W; y++) {
        for (int x = 0; x < W; x++) {
            int idx = y * W + x;
            float flake = hash2f(x, y, 6529u);
            float peel  = s.n0[idx];
            float sparkle = 0.965f + flake * 0.055f;
            Vec3 c = rgb(242, 244, 248) * sparkle;
            s.setAlbedo(idx, c);
            s.height[idx] = 0.50f + (peel - 0.5f) * 0.08f + (flake - 0.5f) * 0.03f;
            float rough = clampf(0.14f + (peel - 0.5f) * 0.04f - (flake > 0.88f ? 0.03f : 0.0f), 0.09f, 0.22f);
            float metal = clampf(0.65f + (flake - 0.5f) * 0.08f, 0.58f, 0.74f);
            s.setOrm(idx, 0.98f, rough, metal);
        }
    }
    buildNormalMap(s, W, W, 0.30f, true);
    return makeMat(uploadAlbedo(s.albedo, W, W), uploadTex(s.normal, W, W), uploadTex(s.orm, W, W),
                   0.14f, 0.65f, 0.18f);
}

// ============================================================================
// Group 8: Fast Nano Banana PNG Loader & Material-Calibrated PBR Derivation
// ============================================================================
enum PngOrmMode {
    ORM_CONCRETE = 0,
    ORM_POOL_TILE,
    ORM_ASPHALT,
    ORM_BRICK,
    ORM_SKATELITE,
    ORM_GLASS_TOWER,
    ORM_GRAFFITI,
    ORM_SIGN_METAL,
    ORM_SNEAKER,
    ORM_MARBLE_PLAZA,
    ORM_STOREFRONT,
    ORM_AWNING_FABRIC,
    ORM_CLIFF_ROCK,
    ORM_PIER_WOOD,
    ORM_SKATER_FACE,
    ORM_ROAD_MARKED
};

static unsigned char* loadPngPixels(const char* assetDir, const char* filename, int& outW, int& outH) {
    outW = 0;
    outH = 0;
    int comp = 0;
    const std::string fname(filename);
    if (assetDir && assetDir[0] != '\0') {
        std::string p = std::string(assetDir) + "/" + fname;
        if (unsigned char* px = stbi_load(p.c_str(), &outW, &outH, &comp, 4)) return px;
    }
    if (!assetDir || std::strcmp(assetDir, "assets/textures") != 0) {
        std::string p = "assets/textures/" + fname;
        if (unsigned char* px = stbi_load(p.c_str(), &outW, &outH, &comp, 4)) return px;
    }
    std::string parent = "../assets/textures/" + fname;
    return stbi_load(parent.c_str(), &outW, &outH, &comp, 4);
}

static bool loadMaterialFromPngXY(Scratch& s, const char* assetDir, const char* filename,
                                  PngOrmMode mode, float sobelStr,
                                  float matRough, float matMetal, float normStr,
                                  bool wrapX, bool wrapY, bool doubleSided, Material& outMat,
                                  bool halfResDerived = false) {
    int w = 0, h = 0;
    unsigned char* px = loadPngPixels(assetDir, filename, w, h);
    if (!px || w <= 0 || h <= 0) {
        if (px) stbi_image_free(px);
        return false;
    }

    const int step = (halfResDerived && w >= 512 && h >= 512) ? 2 : 1;
    const int mw = w / step;
    const int mh = h / step;
    const size_t n = (size_t)mw * (size_t)mh;
    s.height.resize(n);
    s.normal.resize(n * 4);
    s.orm.resize(n * 4);

    const float inv255 = 1.0f / 255.0f;
    const float invW = 1.0f / (float)mw;
    const float invH = 1.0f / (float)mh;
    for (int y = 0; y < mh; y++) {
        float v = (y + 0.5f) * invH;
        const unsigned char* srcRow = px + (size_t)(y * step) * (size_t)w * 4u;
        for (int x = 0; x < mw; x++) {
            float u = (x + 0.5f) * invW;
            int idx = y * mw + x;
            const unsigned char* p = srcRow + (size_t)(x * step) * 4u;
            float r = p[0] * inv255;
            float g = p[1] * inv255;
            float b = p[2] * inv255;
            float luma = 0.299f * r + 0.587f * g + 0.114f * b;
            float cmax = std::max(r, std::max(g, b));
            float cmin = std::min(r, std::min(g, b));
            float sat  = (cmax > 1e-4f) ? ((cmax - cmin) / cmax) : 0.0f;

            float hVal = luma;
            float ao = 0.92f;
            float rough = matRough;
            float metal = matMetal;

            switch (mode) {
            case ORM_CONCRETE: {
                hVal = luma;
                ao = clampf(0.46f + 0.60f * luma, 0.38f, 1.0f);
                float wax = smoothstep(0.62f, 0.86f, luma);
                rough = clampf(0.88f - wax * 0.20f - (luma - 0.5f) * 0.10f, 0.56f, 0.95f);
                metal = 0.0f;
                break;
            }
            case ORM_POOL_TILE: {
                float tileMask = smoothstep(0.16f, 0.30f, sat);
                hVal = lerpf(0.20f + luma * 0.10f, 0.72f + luma * 0.20f, tileMask);
                ao = lerpf(0.48f, 0.96f, tileMask);
                rough = lerpf(0.88f, clampf(0.20f + (1.0f - luma) * 0.14f, 0.16f, 0.38f), tileMask);
                metal = 0.0f;
                break;
            }
            case ORM_ASPHALT: {
                hVal = luma;
                ao = clampf(0.42f + 0.78f * luma, 0.35f, 1.0f);
                rough = clampf(0.93f - luma * 0.18f, 0.70f, 0.96f);
                metal = 0.0f;
                break;
            }
            case ORM_BRICK: {
                float rb = r - b;
                float brickMask = smoothstep(0.10f, 0.22f, rb) * smoothstep(0.20f, 0.34f, sat);
                hVal = lerpf(0.18f + luma * 0.10f, 0.64f + luma * 0.26f, brickMask);
                ao = lerpf(0.46f, 0.92f, brickMask);
                rough = lerpf(0.93f, clampf(0.76f + (1.0f - luma) * 0.14f, 0.68f, 0.92f), brickMask);
                metal = 0.0f;
                break;
            }
            case ORM_SKATELITE: {
                float seam = 1.0f - smoothstep(0.26f, 0.42f, luma);
                float screw = (1.0f - smoothstep(0.10f, 0.20f, sat)) * smoothstep(0.32f, 0.56f, luma);
                hVal = clampf(0.58f + (luma - 0.5f) * 0.25f - seam * 0.32f - screw * 0.12f, 0.10f, 0.95f);
                ao = clampf(0.95f - seam * 0.42f - screw * 0.18f, 0.45f, 1.0f);
                rough = clampf(0.38f + (1.0f - luma) * 0.18f + seam * 0.26f - screw * 0.15f, 0.24f, 0.82f);
                metal = screw * 0.75f;
                break;
            }
            case ORM_GLASS_TOWER: {
                float isGlass = smoothstep(0.08f, 0.22f, sat) * smoothstep(0.22f, 0.36f, luma);
                float isFrame = 1.0f - isGlass;
                hVal = lerpf(0.38f + luma * 0.04f, 0.76f, isFrame);
                ao = lerpf(0.96f, 0.86f, isFrame);
                rough = lerpf(0.07f, 0.30f, isFrame);
                metal = lerpf(0.20f, 0.82f, isFrame);
                break;
            }
            case ORM_GRAFFITI: {
                float paint = smoothstep(0.16f, 0.36f, sat);
                hVal = lerpf(luma, 0.52f + (luma - 0.5f) * 0.20f, paint);
                ao = lerpf(clampf(0.76f + luma * 0.24f, 0.68f, 1.0f), 0.96f, paint);
                rough = lerpf(0.84f, 0.38f, paint);
                metal = 0.0f;
                break;
            }
            case ORM_SIGN_METAL: {
                hVal = 0.50f + (luma - 0.5f) * 0.18f;
                ao = clampf(0.86f + luma * 0.14f, 0.78f, 1.0f);
                rough = clampf(0.34f + (1.0f - sat) * 0.14f, 0.26f, 0.62f);
                metal = lerpf(0.35f, 0.18f, smoothstep(0.18f, 0.45f, sat));
                break;
            }
            case ORM_SNEAKER: {
                if (v < 0.205f) {
                    hVal = 0.58f + (luma - 0.5f) * 0.14f;
                    ao = clampf(0.84f + luma * 0.16f, 0.74f, 1.0f);
                    rough = clampf(0.50f + (1.0f - luma) * 0.24f, 0.44f, 0.78f);
                } else {
                    float isStripe = smoothstep(0.58f, 0.78f, luma);
                    hVal = lerpf(0.46f + (luma - 0.28f) * 0.35f, 0.64f, isStripe);
                    ao = clampf(0.86f + luma * 0.14f, 0.78f, 1.0f);
                    rough = lerpf(0.88f, 0.48f, isStripe);
                }
                metal = 0.0f;
                break;
            }
            case ORM_MARBLE_PLAZA: {
                // Warm satin travertine/granite civic slabs w/ recessed thin mitered grout joints
                float grout = 1.0f - smoothstep(0.44f, 0.62f, luma);
                hVal = lerpf(clampf(0.62f + (luma - 0.74f) * 0.38f, 0.35f, 0.92f), 0.16f, grout);
                ao = lerpf(clampf(0.84f + luma * 0.16f, 0.78f, 1.0f), 0.44f, grout);
                rough = lerpf(clampf(0.32f + (1.0f - luma) * 0.24f, 0.24f, 0.54f), 0.88f, grout);
                metal = 0.0f;
                break;
            }
            case ORM_STOREFRONT: {
                // Display glass windows & bronze double doors (v in [0.03..0.60]) vs matte brick piers & stucco fascia
                bool inWinL = (u > 0.105f && u < 0.355f && v > 0.105f && v < 0.600f);
                bool inWinR = (u > 0.645f && u < 0.895f && v > 0.105f && v < 0.600f);
                bool inDoor = (u > 0.375f && u < 0.625f && v > 0.030f && v < 0.565f);
                if (inWinL || inWinR || inDoor) {
                    float frameMask = 1.0f - smoothstep(0.16f, 0.28f, luma);
                    hVal  = lerpf(0.36f + luma * 0.05f, 0.68f, frameMask);
                    ao    = lerpf(0.96f, 0.84f, frameMask);
                    rough = lerpf(0.12f, 0.32f, frameMask);
                    metal = lerpf(0.08f, 0.72f, frameMask);
                } else {
                    hVal  = clampf(0.52f + (luma - 0.50f) * 0.48f, 0.12f, 0.94f);
                    ao    = clampf(0.58f + luma * 0.45f, 0.48f, 1.0f);
                    rough = clampf(0.86f - (luma - 0.50f) * 0.10f, 0.76f, 0.94f);
                    metal = 0.0f;
                }
                break;
            }
            case ORM_AWNING_FABRIC: {
                // Sun-faded woven outdoor coastal canvas stripes
                hVal = clampf(0.48f + (luma - 0.50f) * 0.32f, 0.18f, 0.84f);
                ao = clampf(0.78f + luma * 0.24f, 0.72f, 1.0f);
                rough = clampf(0.88f + (0.50f - luma) * 0.12f, 0.80f, 0.96f);
                metal = 0.0f;
                break;
            }
            case ORM_CLIFF_ROCK: {
                // Stratified California coastal sandstone w/ deep crevice AO & rough matte stone
                float crevice = 1.0f - smoothstep(0.24f, 0.52f, luma);
                hVal = clampf(0.16f + luma * 0.84f, 0.04f, 1.0f);
                ao = clampf(0.36f + luma * 0.74f, 0.32f, 1.0f);
                rough = clampf(0.95f - luma * 0.12f + crevice * 0.06f, 0.80f, 0.98f);
                metal = 0.0f;
                break;
            }
            case ORM_PIER_WOOD: {
                // Sun-bleached boardwalk timber planks w/ deep inter-plank gap cavity AO
                float gap = 1.0f - smoothstep(0.14f, 0.30f, luma);
                hVal = lerpf(clampf(0.54f + (luma - 0.48f) * 0.44f, 0.22f, 0.92f), 0.08f, gap);
                ao = lerpf(clampf(0.74f + luma * 0.30f, 0.66f, 1.0f), 0.26f, gap);
                rough = lerpf(clampf(0.84f - (luma - 0.45f) * 0.24f, 0.64f, 0.92f), 0.96f, gap);
                metal = 0.0f;
                break;
            }
            case ORM_SKATER_FACE: {
                // Soft sunlit natural California skin (rough ~0.58) w/ subtle eye/lip moisture & matte brows
                bool inEyeL = (u > 0.32f && u < 0.45f && v > 0.575f && v < 0.640f);
                bool inEyeR = (u > 0.55f && u < 0.68f && v > 0.575f && v < 0.640f);
                bool inLips = (u > 0.40f && u < 0.60f && v > 0.320f && v < 0.388f);
                hVal = 0.50f + (luma - 0.56f) * 0.14f;
                ao = clampf(0.86f + luma * 0.14f, 0.78f, 1.0f);
                rough = clampf(0.58f + (0.58f - luma) * 0.20f, 0.48f, 0.76f);
                if (inEyeL || inEyeR) {
                    rough = 0.24f;
                    hVal = 0.52f;
                } else if (inLips) {
                    rough = 0.44f;
                }
                metal = 0.0f;
                break;
            }
            case ORM_ROAD_MARKED: {
                // Coarse weathered asphalt aggregate vs smooth painted yellow centerline & white shoulder stripes
                float yellowPaint = smoothstep(0.32f, 0.52f, sat) * smoothstep(0.45f, 0.62f, r) * (1.0f - smoothstep(0.32f, 0.48f, b));
                float whitePaint  = smoothstep(0.56f, 0.70f, luma) * (1.0f - smoothstep(0.12f, 0.24f, sat));
                float paintMask   = clampf(std::max(yellowPaint, whitePaint), 0.0f, 1.0f);
                float baseH = luma;
                float baseAo = clampf(0.42f + 0.78f * luma, 0.35f, 1.0f);
                float baseRough = clampf(0.92f - luma * 0.18f, 0.72f, 0.96f);
                hVal  = lerpf(baseH, 0.66f + (luma - 0.65f) * 0.14f, paintMask);
                ao    = lerpf(baseAo, 0.95f, paintMask);
                rough = lerpf(baseRough, 0.44f, paintMask);
                metal = 0.0f;
                break;
            }
            }

            s.height[idx] = hVal;
            s.setOrm(idx, ao, rough, metal);
        }
    }

    buildNormalMapXY(s, mw, mh, sobelStr, wrapX, wrapY);
    const bool clampS = !wrapX;
    const bool clampT = !wrapY;
    GLuint albTex  = uploadRGBAFastMipsXY(px, w, h, true, clampS, clampT, /*srgb=*/true);
    GLuint normTex = uploadRGBAFastMipsXY(s.normal.data(), mw, mh, true, clampS, clampT, /*srgb=*/false);
    GLuint ormTex  = uploadRGBAFastMipsXY(s.orm.data(), mw, mh, true, clampS, clampT, /*srgb=*/false);
    stbi_image_free(px);

    outMat = makeMat(albTex, normTex, ormTex, matRough, matMetal, normStr, 1.0f, false, doubleSided);
    return true;
}

static bool loadMaterialFromPng(Scratch& s, const char* assetDir, const char* filename,
                                PngOrmMode mode, float sobelStr,
                                float matRough, float matMetal, float normStr,
                                bool wrap, bool doubleSided, Material& outMat,
                                bool halfResDerived = false) {
    return loadMaterialFromPngXY(s, assetDir, filename, mode, sobelStr,
                                 matRough, matMetal, normStr,
                                 wrap, wrap, doubleSided, outMat, halfResDerived);
}

static void deleteUnusedFallback(const Material& unused, const Material& kept) {
    if (unused.albedoTex && unused.albedoTex != kept.albedoTex) glDeleteTextures(1, &unused.albedoTex);
    if (unused.normalTex && unused.normalTex != kept.normalTex) glDeleteTextures(1, &unused.normalTex);
    if (unused.ormTex    && unused.ormTex    != kept.ormTex)    glDeleteTextures(1, &unused.ormTex);
}

static void loadOrBuildBanners(Scratch& s, const char* assetDir, Material& outB1, Material& outB2) {
    int w1 = 0, h1 = 0, w2 = 0, h2 = 0;
    unsigned char* p1 = loadPngPixels(assetDir, "banner_port.png", w1, h1);
    unsigned char* p2 = loadPngPixels(assetDir, "banner_mega.png", w2, h2);

    if (p1 || p2) {
        const int NW = 256, NH = 128;
        s.resize(NW, NH);
        const float invW = 1.0f / NW, invH = 1.0f / NH;
        for (int y = 0; y < NH; y++) {
            float v = y * invH;
            float ev = std::min(v, 1.0f - v);
            float gv = std::min(std::fabs(v - 0.06f), std::fabs(v - 0.94f));
            float sinV = std::sin(v * 64.0f * TAU);
            for (int x = 0; x < NW; x++) {
                float u = x * invW;
                float weave = std::sin(u * 128.0f * TAU) * sinV * 0.5f + 0.5f;
                float edge = std::min(std::min(u, 1.0f - u) * 2.0f, ev);
                float hem = 1.0f - smoothstep(0.035f, 0.050f, edge);
                float hVal = 0.50f + weave * 0.06f + hem * 0.09f;
                float ao = 0.95f - hem * 0.10f;
                float rough = 0.52f + weave * 0.08f;
                float metal = 0.0f;
                if (gv < 0.045f) {
                    float gu = std::min(std::fabs(u - 0.030f), std::fabs(u - 0.970f)) * 2.0f;
                    float gd2 = gu * gu + gv * gv;
                    if (gd2 < 0.0012f && gd2 > 0.00015f) {
                        hVal = 0.72f; rough = 0.28f; metal = 0.88f;
                    }
                }
                int idx = y * NW + x;
                s.height[idx] = hVal;
                s.setOrm(idx, ao, rough, metal);
            }
        }
        buildNormalMap(s, NW, NH, 1.5f, false);
        GLuint sharedNorm = uploadTex(s.normal, NW, NH, true, true, false);
        GLuint sharedOrm  = uploadTex(s.orm, NW, NH, true, true, false);

        if (p1) {
            GLuint alb1 = uploadRGBAFastMips(p1, w1, h1, true, true, true);
            stbi_image_free(p1);
            outB1 = makeMat(alb1, sharedNorm, sharedOrm, 0.54f, 0.0f, 0.65f, 1.0f, false, true);
        }
        if (p2) {
            GLuint alb2 = uploadRGBAFastMips(p2, w2, h2, true, true, true);
            stbi_image_free(p2);
            outB2 = makeMat(alb2, sharedNorm, sharedOrm, 0.54f, 0.0f, 0.65f, 1.0f, false, true);
        }
        if (outB1.albedoTex && outB2.albedoTex) return;

        Material fb1, fb2;
        buildBanners(s, fb1, fb2);
        if (!outB1.albedoTex) {
            outB1 = fb1;
            if (fb2.albedoTex) glDeleteTextures(1, &fb2.albedoTex);
        } else {
            outB2 = fb2;
            if (fb1.albedoTex) glDeleteTextures(1, &fb1.albedoTex);
        }
        return;
    }

    buildBanners(s, outB1, outB2);
}

static void loadOrBuildDecks(Scratch& s, const char* assetDir, Material outDecks[4]) {
    static const char* DECK_FILES[4] = { "deck_1.png", "deck_2.png", "deck_3.png", "deck_4.png" };
    unsigned char* px[4] = {nullptr, nullptr, nullptr, nullptr};
    int dw[4] = {0}, dh[4] = {0};
    int loadedCount = 0;
    for (int i = 0; i < 4; i++) {
        px[i] = loadPngPixels(assetDir, DECK_FILES[i], dw[i], dh[i]);
        if (px[i]) loadedCount++;
    }

    if (loadedCount > 0) {
        const int NW = 128, NH = 256;
        s.resize(NW, NH);
        fillFbmGrid(s.n0, NW, NH, 16, 4, 3, 3301u);
        fillFbmGrid(s.n1, NW, NH, 16, 8, 2, 3331u);
        const float invH = 1.0f / NH;
        for (int y = 0; y < NH; y++) {
            float v = y * invH - 0.5f;
            float midEnv = std::exp(-v * v * 18.0f);
            for (int x = 0; x < NW; x++) {
                int idx = y * NW + x;
                float grain = s.n0[idx];
                float scuff = midEnv * smoothstep(0.68f, 0.94f, s.n1[idx]);
                s.height[idx] = 0.52f + (grain - 0.5f) * 0.05f - scuff * 0.09f;
                s.setOrm(idx, 0.98f - scuff * 0.08f,
                         clampf(0.17f + (1.0f - grain) * 0.05f + scuff * 0.30f, 0.14f, 0.54f), 0.0f);
            }
        }
        buildNormalMap(s, NW, NH, 1.1f, false);
        GLuint sharedNorm = uploadTex(s.normal, NW, NH, true, true, false);
        GLuint sharedOrm  = uploadTex(s.orm, NW, NH, true, true, false);

        for (int i = 0; i < 4; i++) {
            if (px[i]) {
                GLuint alb = uploadRGBAFastMips(px[i], dw[i], dh[i], true, true, /*srgb=*/true);
                stbi_image_free(px[i]);
                outDecks[i] = makeMat(alb, sharedNorm, sharedOrm, 0.20f, 0.0f, 0.45f);
            }
        }
        if (loadedCount == 4) return;

        Material fb[4];
        buildDeckGraphics(s, fb);
        for (int i = 0; i < 4; i++) {
            if (!outDecks[i].albedoTex) {
                outDecks[i] = fb[i];
            } else if (fb[i].albedoTex) {
                glDeleteTextures(1, &fb[i].albedoTex);
            }
        }
        return;
    }

    buildDeckGraphics(s, outDecks);
}

static void loadOrBuildHoodies(Scratch& s, const char* assetDir, Material outHoodies[4]) {
    int w = 0, h = 0;
    unsigned char* px = loadPngPixels(assetDir, "hoodie_knit.png", w, h);
    if (!px || w <= 0 || h <= 0) {
        if (px) stbi_image_free(px);
        buildHoodies(s, outHoodies);
        return;
    }

    const int step = (w >= 512 && h >= 512) ? 2 : 1;
    const int mw = w / step, mh = h / step;
    const float inv255 = 1.0f / 255.0f;
    const float invH = 1.0f / (float)h;
    const float invW = 1.0f / (float)w;

    s.height.resize((size_t)mw * (size_t)mh);
    s.normal.resize((size_t)mw * (size_t)mh * 4u);
    s.orm.resize((size_t)mw * (size_t)mh * 4u);

    double sumLuma = 0.0;
    for (int y = 0; y < mh; y++) {
        const unsigned char* row = px + (size_t)(y * step) * (size_t)w * 4u;
        for (int x = 0; x < mw; x++) {
            const unsigned char* p = px + ((size_t)((y * step * 3) % h) * (size_t)w + (size_t)((x * step * 3) % w)) * 4u;
            (void)row;
            float lum = (0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]) * inv255;
            s.height[(size_t)y * mw + x] = lum;
            sumLuma += (double)lum;
        }
    }
    const float meanLuma = std::max(0.15f, (float)(sumLuma / (double)((size_t)mw * (size_t)mh)));

    const float invMH = 1.0f / (float)mh, invMW = 1.0f / (float)mw;
    for (int y = 0; y < mh; y++) {
        float v = y * invMH;
        bool isRib = (v < 0.09f);
        for (int x = 0; x < mw; x++) {
            int idx = y * mw + x;
            float delta = s.height[idx] - meanLuma;
            float rib = isRib ? (std::sin(x * invMW * 64.0f * TAU) * 0.5f + 0.5f) : 0.0f;
            s.height[idx] = clampf(0.50f + delta * 1.45f + (isRib ? rib * 0.14f : 0.0f), 0.05f, 0.95f);
            s.setOrm(idx, clampf(0.86f + delta * 0.55f, 0.74f, 1.0f),
                     clampf(0.88f - delta * 0.25f, 0.80f, 0.96f), 0.0f);
        }
    }
    buildNormalMap(s, mw, mh, 2.0f, true);
    GLuint sharedNorm = uploadTex(s.normal, mw, mh, true, false, false);
    GLuint sharedOrm  = uploadTex(s.orm, mw, mh, true, false, false);

    struct HoodieTint { Vec3 main; Vec3 accent; Vec3 trim; };
    static const HoodieTint TINTS[4] = {
        { { 62/255.f,  66/255.f,  74/255.f}, {198/255.f,  78/255.f,  46/255.f}, {238/255.f, 234/255.f, 224/255.f} },
        { { 44/255.f,  98/255.f,  64/255.f}, {234/255.f, 184/255.f,  48/255.f}, {244/255.f, 240/255.f, 224/255.f} },
        { { 42/255.f,  62/255.f, 108/255.f}, {238/255.f, 108/255.f,  34/255.f}, {244/255.f, 244/255.f, 240/255.f} },
        { {186/255.f, 190/255.f, 194/255.f}, { 36/255.f,  40/255.f,  46/255.f}, {216/255.f,  56/255.f,  48/255.f} },
    };

    s.albedo.resize((size_t)w * (size_t)h * 4u);
    std::vector<float> ribRow((size_t)w);
    for (int x = 0; x < w; x++) ribRow[x] = 0.91f + 0.10f * (std::sin(x * invW * 64.0f * TAU) * 0.5f + 0.5f);

    for (int k = 0; k < 4; k++) {
        const auto& sp = TINTS[k];
        for (int y = 0; y < h; y++) {
            float v = y * invH;
            bool inBand = (v > 0.56f && v < 0.67f);
            bool inTrim = ((v > 0.67f && v < 0.695f) || (v > 0.535f && v < 0.56f));
            bool isRib  = (v < 0.09f);
            Vec3 base = inBand ? sp.accent : (inTrim ? sp.trim : sp.main);
            for (int x = 0; x < w; x++) {
                int idx = y * w + x;
                const unsigned char* p = px + ((size_t)((y * 3) % h) * (size_t)w + (size_t)((x * 3) % w)) * 4u;
                float lum = (0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]) * inv255;
                float weaveMod = clampf(1.0f + (lum - meanLuma) * 0.75f, 0.72f, 1.22f);
                if (isRib) weaveMod *= ribRow[x];
                s.setAlbedo(idx, base * weaveMod);
            }
        }
        outHoodies[k] = makeMat(uploadAlbedo(s.albedo, w, h), sharedNorm, sharedOrm, 0.90f, 0.0f, 0.30f);
    }
    stbi_image_free(px);
}

static void loadOrBuildPants(Scratch& s, const char* assetDir, Material outPants[3]) {
    int w = 0, h = 0;
    unsigned char* px = loadPngPixels(assetDir, "denim_weave.png", w, h);
    if (!px || w <= 0 || h <= 0) {
        if (px) stbi_image_free(px);
        buildPants(s, outPants);
        return;
    }

    const int step = (w >= 512 && h >= 512) ? 2 : 1;
    const int mw = w / step, mh = h / step;
    const float inv255 = 1.0f / 255.0f;
    const float invH = 1.0f / (float)h;
    const float invW = 1.0f / (float)w;

    s.height.resize((size_t)mw * (size_t)mh);
    s.normal.resize((size_t)mw * (size_t)mh * 4u);
    s.orm.resize((size_t)mw * (size_t)mh * 4u);

    double sumLuma = 0.0;
    for (int y = 0; y < mh; y++) {
        const unsigned char* row = px + (size_t)(y * step) * (size_t)w * 4u;
        for (int x = 0; x < mw; x++) {
            const unsigned char* p = row + (size_t)(x * step) * 4u;
            float lum = (0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]) * inv255;
            s.height[(size_t)y * mw + x] = lum;
            sumLuma += (double)lum;
        }
    }
    const float meanLuma = std::max(0.10f, (float)(sumLuma / (double)((size_t)mw * (size_t)mh)));

    const float invMW = 1.0f / (float)mw;
    for (int y = 0; y < mh; y++) {
        for (int x = 0; x < mw; x++) {
            int idx = y * mw + x;
            float u = x * invMW;
            float seamDist = std::min(std::fabs(u - 0.04f), std::fabs(u - 0.96f));
            float seam = 1.0f - smoothstep(0.006f, 0.016f, seamDist);
            float delta = s.height[idx] - meanLuma;
            s.height[idx] = clampf(0.48f + delta * 1.40f + seam * 0.16f, 0.05f, 0.95f);
            s.setOrm(idx, clampf(0.88f + delta * 0.45f - seam * 0.14f, 0.72f, 1.0f),
                     clampf(0.85f - delta * 0.25f, 0.76f, 0.95f), 0.0f);
        }
    }
    buildNormalMap(s, mw, mh, 2.1f, true);
    GLuint sharedNorm = uploadTex(s.normal, mw, mh, true, false, false);
    GLuint sharedOrm  = uploadTex(s.orm, mw, mh, true, false, false);

    s.albedo.resize((size_t)w * (size_t)h * 4u);

    // Pants 0: Authentic Indigo Skate Denim directly from denim_weave.png + subtle knee fade & copper topstitch
    for (int y = 0; y < h; y++) {
        float v = y * invH;
        float kneeLift = 1.0f + std::exp(-((v - 0.52f) * (v - 0.52f)) * 18.0f) * 0.14f;
        bool dash = std::fmod(v * 38.0f, 1.0f) < 0.55f;
        for (int x = 0; x < w; x++) {
            int idx = y * w + x;
            float u = x * invW;
            const unsigned char* p = px + ((size_t)((y * 3) % h) * (size_t)w + (size_t)((x * 3) % w)) * 4u;
            Vec3 c(p[0] * inv255 * kneeLift, p[1] * inv255 * kneeLift, p[2] * inv255 * kneeLift);
            if (dash && (std::fabs(u - 0.028f) < 0.0045f || std::fabs(u - 0.052f) < 0.0045f)) {
                c = rgb(198, 142, 66);
            }
            s.setAlbedo(idx, c);
        }
    }
    outPants[0] = makeMat(uploadAlbedo(s.albedo, w, h), sharedNorm, sharedOrm, 0.88f, 0.0f, 0.32f);

    struct RecolorSpec { Vec3 base; Vec3 stitch; float rough; float normStr; float contrast; };
    static const RecolorSpec RECOLORS[2] = {
        { {186/255.f, 160/255.f, 122/255.f}, {148/255.f, 126/255.f,  94/255.f}, 0.84f, 0.72f, 0.95f },
        { { 58/255.f,  62/255.f,  70/255.f}, { 92/255.f,  96/255.f, 104/255.f}, 0.86f, 0.82f, 1.35f },
    };

    for (int k = 0; k < 2; k++) {
        const auto& rc = RECOLORS[k];
        for (int y = 0; y < h; y++) {
            float v = y * invH;
            float kneeLift = 1.0f + std::exp(-((v - 0.52f) * (v - 0.52f)) * 18.0f) * 0.10f;
            bool dash = std::fmod(v * 38.0f, 1.0f) < 0.55f;
            for (int x = 0; x < w; x++) {
                int idx = y * w + x;
                float u = x * invW;
                const unsigned char* p = px + ((size_t)((y * 3) % h) * (size_t)w + (size_t)((x * 3) % w)) * 4u;
                float lum = (0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]) * inv255;
                float twillMod = clampf(1.0f + (lum - meanLuma) * rc.contrast, 0.55f, 1.40f);
                Vec3 c = rc.base * (twillMod * kneeLift);
                if (dash && (std::fabs(u - 0.028f) < 0.0045f || std::fabs(u - 0.052f) < 0.0045f)) {
                    c = rc.stitch;
                }
                s.setAlbedo(idx, c);
            }
        }
        outPants[k + 1] = makeMat(uploadAlbedo(s.albedo, w, h), sharedNorm, sharedOrm, rc.rough, 0.0f, rc.normStr * 0.4f);
    }
    stbi_image_free(px);
}

} // namespace

// ============================================================================
// MaterialLibrary::init(assetDir) & destroy()
// ============================================================================
void MaterialLibrary::init(const char* assetDir) {
    if (initialized) destroy();

    stbi_set_flip_vertically_on_load(1);

    // 1x1 fallback textures matching texgen.h contract
    whiteTex      = make1x1(255, 255, 255, 255);
    flatNormTex   = make1x1(128, 128, 255, 255);
    defaultOrmTex = make1x1(255, 178,   0, 255);

    Scratch scratch;
    scratch.resize(512, 512); // pre-allocate once for zero reallocation churn

    // Group 1: Park ground, ramps & curbs (8)
    if (!loadMaterialFromPng(scratch, assetDir, "concrete_plaza.png", ORM_CONCRETE, 2.2f,
                             0.82f, 0.0f, 0.42f, true, false, mats[MAT_CONCRETE_PLAZA], true)) {
        mats[MAT_CONCRETE_PLAZA] = buildConcretePlaza(scratch);
    }
    mats[MAT_CONCRETE_BOWL] = buildConcreteBowl(scratch);
    if (!loadMaterialFromPng(scratch, assetDir, "pool_tile.png", ORM_POOL_TILE, 2.8f,
                             0.24f, 0.0f, 1.15f, true, false, mats[MAT_POOL_TILE], false)) {
        mats[MAT_POOL_TILE] = buildPoolTile(scratch);
    }
    if (!loadMaterialFromPng(scratch, assetDir, "asphalt_road.png", ORM_ASPHALT, 1.1f,
                             0.92f, 0.0f, 0.55f, true, false, mats[MAT_ASPHALT], true)) {
        mats[MAT_ASPHALT] = buildAsphalt(scratch);
    }
    if (!loadMaterialFromPng(scratch, assetDir, "skatelite_wood.png", ORM_SKATELITE, 2.0f,
                             0.44f, 0.0f, 0.90f, true, false, mats[MAT_SKATELITE], false)) {
        mats[MAT_SKATELITE] = buildSkatelite(scratch);
    }
    mats[MAT_WOOD_SLAT] = buildWoodSlat(scratch);
    buildCurbs(scratch, mats[MAT_CURB_RED], mats[MAT_CURB_YELLOW]);

    // Group 2: Metals & fencing (3)
    mats[MAT_METAL_CHROME] = buildMetalChrome(scratch);
    mats[MAT_METAL_STEEL]  = buildMetalSteel(scratch);
    mats[MAT_CHAINLINK]    = buildChainlink(scratch);

    // Group 3: Varnhaven architecture & signage (7 + 2 open-world extensions)
    if (!loadMaterialFromPng(scratch, assetDir, "brick_campus.png", ORM_BRICK, 3.0f,
                             0.82f, 0.0f, 1.25f, true, false, mats[MAT_BRICK], false)) {
        mats[MAT_BRICK] = buildBrick(scratch);
    }
    mats[MAT_ARCH_CONCRETE] = buildArchConcrete(scratch);
    if (!loadMaterialFromPng(scratch, assetDir, "skyscraper_glass.png", ORM_GLASS_TOWER, 2.0f,
                             0.14f, 0.26f, 0.85f, true, false, mats[MAT_GLASS_TOWER], false)) {
        mats[MAT_GLASS_TOWER] = buildGlassTower(scratch);
    }
    {
        bool g1Ok = loadMaterialFromPng(scratch, assetDir, "graffiti_1.png", ORM_GRAFFITI, 1.8f,
                                        0.60f, 0.0f, 0.85f, true, false, mats[MAT_GRAFFITI_1], true);
        bool g2Ok = loadMaterialFromPng(scratch, assetDir, "graffiti_2.png", ORM_GRAFFITI, 1.8f,
                                        0.60f, 0.0f, 0.85f, true, false, mats[MAT_GRAFFITI_2], true);
        if (!g1Ok || !g2Ok) {
            Material fb1, fb2;
            buildGraffitiMurals(scratch, fb1, fb2);
            if (!g1Ok) mats[MAT_GRAFFITI_1] = fb1;
            if (!g2Ok) mats[MAT_GRAFFITI_2] = fb2;
            if (g1Ok) deleteUnusedFallback(fb1, mats[MAT_GRAFFITI_2]);
            if (g2Ok) deleteUnusedFallback(fb2, mats[MAT_GRAFFITI_1]);
        }
    }
    loadOrBuildBanners(scratch, assetDir, mats[MAT_BANNER_1], mats[MAT_BANNER_2]);

    // Group 4: Skateboard materials (8)
    mats[MAT_GRIPTAPE]       = buildGriptape(scratch);
    loadOrBuildDecks(scratch, assetDir, &mats[MAT_DECK_ART_0]);
    mats[MAT_DECK_PLY]       = buildDeckPly(scratch);
    mats[MAT_WHEEL_URETHANE] = buildWheelUrethane(scratch);
    mats[MAT_TRUCK_METAL]    = buildTruckMetal(scratch);

    // Group 5: Skater apparel & character (10)
    loadOrBuildHoodies(scratch, assetDir, &mats[MAT_HOODIE_0]);
    loadOrBuildPants(scratch, assetDir, &mats[MAT_PANTS_0]);
    mats[MAT_SKIN] = buildSkin(scratch);
    if (!loadMaterialFromPng(scratch, assetDir, "sneaker_suede.png", ORM_SNEAKER, 1.9f,
                             0.78f, 0.0f, 0.85f, true, false, mats[MAT_SNEAKER], true)) {
        mats[MAT_SNEAKER] = buildSneaker(scratch);
    }
    mats[MAT_CAP_FABRIC] = buildCapFabric(scratch);

    // Group 6: Foliage, terrain & ocean (5)
    mats[MAT_BARK]         = buildBark(scratch);
    mats[MAT_FOLIAGE_LEAF] = buildFoliageLeaf(scratch);
    mats[MAT_PALM_FROND]   = buildPalmFrond(scratch);
    mats[MAT_GRASS]        = buildGrass(scratch);
    mats[MAT_OCEAN_WATER]  = buildOceanWater(scratch);

    // Group 7: 6-District Varnhaven open-world extensions (5 -> 46 total)
    if (!loadMaterialFromPng(scratch, assetDir, "graffiti_3.png", ORM_GRAFFITI, 1.8f,
                             0.60f, 0.0f, 0.85f, true, false, mats[MAT_GRAFFITI_3], true)) {
        mats[MAT_GRAFFITI_3] = buildGraffiti3Fallback(scratch);
    }
    if (!loadMaterialFromPng(scratch, assetDir, "sign_skateshop.png", ORM_SIGN_METAL, 1.3f,
                             0.36f, 0.26f, 0.65f, false, false, mats[MAT_SIGN_SKATESHOP], false)) {
        mats[MAT_SIGN_SKATESHOP] = buildSignSkateshopFallback(scratch);
    }
    if (!loadMaterialFromPng(scratch, assetDir, "marble_civic.png", ORM_MARBLE_PLAZA, 1.9f,
                             0.38f, 0.0f, 0.85f, true, false, mats[MAT_MARBLE_PLAZA], false)) {
        mats[MAT_MARBLE_PLAZA] = buildMarblePlaza(scratch);
    }
    mats[MAT_CORRUGATED_METAL] = buildCorrugatedMetal(scratch);
    mats[MAT_SAND_BEACH]       = buildSandBeach(scratch);

    // Group 8: V3 AAA Remaster materials (8 -> 54 total)
    if (loadMaterialFromPngXY(scratch, assetDir, "storefront_california.png", ORM_STOREFRONT, 2.0f,
                              0.65f, 0.0f, 0.90f, true, false, false, mats[MAT_STOREFRONT_1], false)) {
        mats[MAT_STOREFRONT_1].emissive = 0.055f;
    } else {
        mats[MAT_STOREFRONT_1] = buildStorefrontFallback(scratch);
    }
    if (!loadMaterialFromPng(scratch, assetDir, "awning_stripes.png", ORM_AWNING_FABRIC, 1.6f,
                             0.88f, 0.0f, 0.75f, true, true, mats[MAT_AWNING], false)) {
        mats[MAT_AWNING] = buildAwningFallback(scratch);
    }
    if (!loadMaterialFromPng(scratch, assetDir, "cliff_rock.png", ORM_CLIFF_ROCK, 3.2f,
                             0.90f, 0.0f, 1.30f, true, false, mats[MAT_CLIFF_ROCK], false)) {
        mats[MAT_CLIFF_ROCK] = buildCliffRockFallback(scratch);
    }
    if (!loadMaterialFromPng(scratch, assetDir, "pier_wood.png", ORM_PIER_WOOD, 2.6f,
                             0.78f, 0.0f, 1.15f, true, false, mats[MAT_PIER_WOOD], false)) {
        mats[MAT_PIER_WOOD] = buildPierWoodFallback(scratch);
    }
    if (!loadMaterialFromPng(scratch, assetDir, "graffiti_4.png", ORM_GRAFFITI, 1.8f,
                             0.60f, 0.0f, 0.85f, false, false, mats[MAT_GRAFFITI_4], true)) {
        mats[MAT_GRAFFITI_4] = buildGraffiti3Fallback(scratch);
    }
    if (!loadMaterialFromPngXY(scratch, assetDir, "skater_face.png", ORM_SKATER_FACE, 0.75f,
                               0.58f, 0.0f, 0.38f, true, false, false, mats[MAT_SKATER_FACE], false)) {
        mats[MAT_SKATER_FACE] = buildSkin(scratch);
    }
    if (!loadMaterialFromPngXY(scratch, assetDir, "road_asphalt_markings.png", ORM_ROAD_MARKED, 2.4f,
                               0.85f, 0.0f, 1.10f, false, true, false, mats[MAT_ROAD_MARKED], false)) {
        mats[MAT_ROAD_MARKED] = buildRoadMarkedFallback(scratch);
    }
    mats[MAT_CAR_PAINT] = buildCarPaint(scratch);

    // Photo-based surfaces (CC0, tools/assets/fetch_surfaces.py) at their real size. `mean` is the
    // average colour the picture should have here, `was` the one it comes with.
    auto surface = [&](MatId id, const char* name, float metres, const Vec3& mean, const Vec3& was, float relief) {
        const std::string n = name;
        int w = 0, h = 0;
        GLuint t[3] = {0, 0, 0};
        const char* suffix[3] = {"_c.jpg", "_n.jpg", "_o.jpg"};
        for (int k = 0; k < 3; k++) {
            unsigned char* px = loadPngPixels(assetDir, (n + suffix[k]).c_str(), w, h);
            if (!px) return;
            t[k] = uploadRGBAFastMips(px, w, h, true, false, k == 0);
            stbi_image_free(px);
        }
        Material& m = mats[id];
        m = makeMat(t[0], t[1], t[2], 0.85f, 0.0f, relief);
        m.color = {mean.x / was.x, mean.y / was.y, mean.z / was.z};
        m.worldScale = metres > 0.0f ? 1.0f / metres : 0.0f;
    };
    surface(MAT_ASPHALT, "ph_clean_asphalt", 2.1f, {76, 76, 78}, {69, 70, 70}, 1.0f);
    surface(MAT_CONCRETE_PLAZA, "ph_concrete_pavement", 3.6f, {156, 151, 143}, {127, 116, 102}, 0.9f);
    surface(MAT_CONCRETE_BOWL, "ph_concrete_floor_worn_001", 3.0f, {150, 149, 145}, {86, 86, 84}, 0.8f);
    surface(MAT_ARCH_CONCRETE, "ph_concrete_wall_007", 2.16f, {158, 154, 146}, {139, 130, 110}, 0.9f);
    surface(MAT_MARBLE_PLAZA, "ph_concrete_pavement_02", 3.6f, {172, 166, 156}, {130, 118, 107}, 0.9f);
    surface(MAT_BRICK, "ph_red_brick_03", 1.0f, {128, 84, 72}, {106, 83, 75}, 1.0f);
    surface(MAT_GRASS, "ph_leafy_grass", 2.0f, {120, 122, 74}, {151, 131, 89}, 1.0f);
    surface(MAT_CLIFF_ROCK, "ph_cliff_side", 5.5f, {136, 104, 76}, {124, 83, 49}, 1.0f);
    surface(MAT_CORRUGATED_METAL, "ph_corrugated_iron_02", 2.7f, {168, 168, 164}, {89, 88, 81}, 1.0f);
    surface(MAT_PIER_WOOD, "ph_wood_planks_grey", 1.5f, {136, 118, 96}, {70, 68, 63}, 1.0f);
    surface(MAT_BARK, "ph_bark_brown_02", 1.0f, {96, 84, 70}, {95, 86, 64}, 1.0f);
    surface(MAT_PAVERS, "ph_square_pavers", 1.6f, {128, 122, 112}, {91, 60, 52}, 1.0f);
    // Painted by tools/assets/make_surfaces.py
    surface(MAT_CURB_RED, "gen_curb_red", 2.16f, {1, 1, 1}, {1, 1, 1}, 1.0f);
    surface(MAT_CURB_YELLOW, "gen_curb_yellow", 2.16f, {1, 1, 1}, {1, 1, 1}, 1.0f);
    surface(MAT_METAL_STEEL, "gen_steel", 1.2f, {1, 1, 1}, {1, 1, 1}, 0.8f);
    surface(MAT_METAL_CHROME, "gen_pipe", 0.5f, {1, 1, 1}, {1, 1, 1}, 0.6f);
    surface(MAT_GLASS, "gen_glass", 2.0f, {1, 1, 1}, {1, 1, 1}, 0.5f);
    surface(MAT_GLASS_CLEAR, "gen_glass", 2.0f, {1, 1, 1}, {1, 1, 1}, 0.5f);
    mats[MAT_GLASS_CLEAR].alpha = 0.16f;
    mats[MAT_GLASS_CLEAR].grain = 4;
    surface(MAT_GLASS_TOWER, "gen_tower", 12.0f, {1.55f, 1.18f, 1.02f}, {1, 1, 1}, 0.6f);
    surface(MAT_WINDOW, "gen_window", 0.0f, {1, 1, 1}, {1, 1, 1}, 0.8f);
    mats[MAT_ROAD_MARKED].grain = 1;
    mats[MAT_SKATELITE].color = {0.80f, 1.02f, 1.10f};   // the brown of real ramp sheets, not orange

    // Street furniture
    const std::vector<ModelPart>& parts = props::parts();
    for (size_t i = 0; i < parts.size() && MAT_PROP_0 + (int)i <= MAT_PROP_LAST; i++) mats[MAT_PROP_0 + (int)i] = models::material(parts[i].name, parts[i].name);

    initialized = true;
}

void MaterialLibrary::destroy() {
    // Collect and deduplicate all GL texture IDs (shared normal/ORM maps must not be double-deleted).
    std::vector<GLuint> ids;
    ids.reserve(MAT_COUNT * 3 + 3);
    auto pushId = [&](GLuint id) {
        if (id != 0) ids.push_back(id);
    };

    pushId(whiteTex);
    pushId(flatNormTex);
    pushId(defaultOrmTex);
    whiteTex = flatNormTex = defaultOrmTex = 0;

    for (int i = 0; i < MAT_PROP_0; i++) {
        pushId(mats[i].albedoTex);
        pushId(mats[i].normalTex);
        pushId(mats[i].ormTex);
        mats[i] = Material{};
    }

    if (!ids.empty()) {
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        glDeleteTextures((GLsizei)ids.size(), ids.data());
    }
    initialized = false;
}
