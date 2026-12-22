// Shared look of the KANTSTEIN interface: painted-curb stripes, ink, bone paper, two typefaces.
#pragma once
#include "font.h"
#include "glcore.h"
#include "math3d.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ui {

// sRGB palette
static const Vec3 INK   {0.082f, 0.082f, 0.090f};
static const Vec3 INK_2 {0.135f, 0.135f, 0.145f};
static const Vec3 BONE  {0.925f, 0.900f, 0.845f};
static const Vec3 BONE_2{0.850f, 0.820f, 0.755f};
static const Vec3 STONE {0.480f, 0.465f, 0.435f};
static const Vec3 CURB  {0.955f, 0.715f, 0.130f};
static const Vec3 BRICK {0.770f, 0.285f, 0.170f};
static const Vec3 SEA   {0.175f, 0.365f, 0.410f};

inline Vec4 col(const Vec3& c, float a = 1.0f) { return Vec4(c.x, c.y, c.z, a); }

struct Fonts {
    FontAtlas display;  // condensed poster face: titles, trick names, numbers
    FontAtlas text;     // everything that has to be read
};

inline float scaleFor(int w, int h) {
    return clampf(std::min((float)w / 1280.0f, (float)h / 720.0f), 0.62f, 2.4f);
}

inline float fit(const FontAtlas& f, const char* s, float size, float maxW) {
    const float w = f.measure(s, size);
    return (w > maxW && w > 1.0f) ? size * maxW / w : size;
}

// Diagonal kerb paint, clipped to the rectangle
inline void curbStripes(QuadBatch& qb, float x, float y, float w, float h, float step,
                        const Vec4& a, const Vec4& b, float phase = 0.0f) {
    qb.rect(x, y, w, h, b);
    const float half = step * 0.5f;
    float start = x - h - step + std::fmod(phase, step);
    for (float sx = start; sx < x + w; sx += step) {
        // Parallelogram: bottom edge [sx, sx+half], top edge shifted right by h. Clip in columns.
        Vec2 p[4] = {{sx, y + h}, {sx + half, y + h}, {sx + half + h, y}, {sx + h, y}};
        // Sutherland-Hodgman against the two vertical borders
        Vec2 in[8], out[8];
        int n = 4;
        for (int i = 0; i < 4; i++) in[i] = p[i];
        for (int side = 0; side < 2; side++) {
            const float lim = side == 0 ? x : x + w;
            int m = 0;
            for (int i = 0; i < n; i++) {
                const Vec2 c = in[i], d = in[(i + 1) % n];
                const bool ci = side == 0 ? c.x >= lim : c.x <= lim;
                const bool di = side == 0 ? d.x >= lim : d.x <= lim;
                if (ci) out[m++] = c;
                if (ci != di) {
                    const float t = (lim - c.x) / (d.x - c.x);
                    out[m++] = {lim, c.y + (d.y - c.y) * t};
                }
            }
            n = m;
            for (int i = 0; i < n; i++) in[i] = out[i];
        }
        for (int i = 2; i < n; i++) qb.tri(in[0], in[i - 1], in[i], a);
    }
}

// Solid label with text, returns its width
inline float chip(QuadBatch& qb, const FontAtlas& f, float x, float y, float size, const char* s,
                  const Vec4& bg, const Vec4& fg, float padX = 0.45f, float padY = 0.18f) {
    const float w = f.measure(s, size) + size * padX * 2.0f;
    qb.rect(x, y, w, size * (1.0f + padY * 2.0f), bg);
    f.draw(qb, x + size * padX, y + size * padY, size, fg, s, false);
    return w;
}

inline void commas(int v, char* out, size_t cap) {
    char raw[24];
    int n = std::snprintf(raw, sizeof(raw), "%d", std::max(0, v));
    size_t o = 0;
    for (int i = 0; i < n && o + 2 < cap; i++) {
        if (i > 0 && (n - i) % 3 == 0) out[o++] = ',';
        out[o++] = raw[i];
    }
    out[o] = '\0';
}

// Stick / mouse gesture as a list of points in stick space (x right, y forward)
struct Gesture {
    const char* name;
    const char* note;
    int count;
    Vec2 pts[14];
};

// Draws a gesture inside a pad of radius r; t in 0..1 moves the hand along the path
inline void gesturePad(QuadBatch& qb, Vec2 c, float r, const Gesture& g, float t,
                       const Vec4& ring, const Vec4& path, const Vec4& hand) {
    qb.arc(c, r, std::max(1.0f, r * 0.045f), 0.0f, TAU, ring, 36);
    auto at = [&](Vec2 p) { return Vec2{c.x + p.x * r * 0.86f, c.y - p.y * r * 0.86f}; };
    float total = 0.0f;
    for (int i = 1; i < g.count; i++) total += (g.pts[i] - g.pts[i - 1]).len();
    const float th = std::max(1.5f, r * 0.085f);
    for (int i = 1; i < g.count; i++) qb.line(at(g.pts[i - 1]), at(g.pts[i]), th, path);
    if (g.count >= 2) {
        const Vec2 e = at(g.pts[g.count - 1]);
        Vec2 d = e - at(g.pts[g.count - 2]);
        d = d.normalized();
        const Vec2 n{-d.y, d.x};
        const float s = r * 0.22f;
        qb.tri(e + d * s * 0.9f, e + n * s * 0.6f, e - n * s * 0.6f, path);
    }
    float want = clampf(t, 0.0f, 1.0f) * total;
    Vec2 p = g.count ? g.pts[0] : Vec2{0, 0};
    for (int i = 1; i < g.count; i++) {
        const float l = (g.pts[i] - g.pts[i - 1]).len();
        if (want <= l || i == g.count - 1) {
            p = g.pts[i - 1] + (g.pts[i] - g.pts[i - 1]) * (l > 1e-4f ? clampf(want / l, 0.0f, 1.0f) : 0.0f);
            break;
        }
        want -= l;
    }
    qb.circle(at(p), r * 0.15f, hand, 16);
}

} // namespace ui
