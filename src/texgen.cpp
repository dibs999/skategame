// Procedural textures: tileable value noise + per-surface synthesis.
#include "texgen.h"
#include "glcore.h"
#include "math3d.h"
#include <vector>
#include <cmath>

static unsigned g_seed = 1;
static float hash2(int x, int y) {
    unsigned h = hashu((unsigned)(x * 73856093 ^ y * 19349663) + g_seed * 97U);
    return (h & 0xFFFFFF) / float(0x1000000);
}
static float vnoise(float x, float y, float period) {
    // tileable value noise with integer period in lattice cells
    int xi = (int)std::floor(x), yi = (int)std::floor(y);
    float xf = x - xi, yf = y - yi;
    auto at = [&](int ix, int iy) {
        int px = ((ix % (int)period) + (int)period) % (int)period;
        int py = ((iy % (int)period) + (int)period) % (int)period;
        return hash2(px * 4 + py * 1024, px + py * 7);
    };
    float sx = xf * xf * (3 - 2 * xf), sy = yf * yf * (3 - 2 * yf);
    return lerpf(lerpf(at(xi, yi), at(xi + 1, yi), sx),
                 lerpf(at(xi, yi + 1), at(xi + 1, yi + 1), sx), sy);
}
static float fbm2(float x, float y, float period, int oct) {
    float v = 0, a = 0.5f, p = period;
    for (int i = 0; i < oct; i++) {
        v += a * vnoise(x * p, y * p, p);
        p *= 2; a *= 0.5f;
    }
    return v;
}
static void speckle(std::vector<unsigned char>& img, int w, int h, int n,
                    int r, int g, int b, int alpha, unsigned& seed, int szmin=1, int szmax=1) {
    for (int i = 0; i < n; i++) {
        int x = (int)(randf(seed) * w), y = (int)(randf(seed) * h);
        int sz = szmin + (int)(randf(seed) * (szmax - szmin + 1));
        float a = alpha * (0.4f + 0.6f * randf(seed));
        for (int dy = 0; dy < sz; dy++)
            for (int dx = 0; dx < sz; dx++) {
                int px = (x + dx) % w, py = (y + dy) % h;
                unsigned char* p = &img[(py * w + px) * 4];
                for (int c = 0; c < 3; c++)
                    p[c] = (unsigned char)lerpf(p[c], (float)(c == 0 ? r : c == 1 ? g : b), a / 255.f);
            }
    }
}
static void strokes(std::vector<unsigned char>& img, int w, int h, int n,
                    int r, int g, int b, int alpha, unsigned& seed, int maxlen, bool horiz) {
    // random scratches / wax smears
    for (int i = 0; i < n; i++) {
        int x = (int)(randf(seed) * w), y = (int)(randf(seed) * h);
        int len = 4 + (int)(randf(seed) * maxlen);
        float a = alpha * (0.5f + 0.5f * randf(seed)) / 255.f;
        for (int s = 0; s < len; s++) {
            int px = horiz ? (x + s) % w : x, py = horiz ? y : (y + s) % h;
            for (int th = -1; th <= 1; th++) {
                int qx = horiz ? px : (px + th + w) % w;
                int qy = horiz ? (py + th + h) % h : py;
                unsigned char* p = &img[(qy * w + qx) * 4];
                float k = a * (th == 0 ? 1.f : 0.4f);
                for (int c = 0; c < 3; c++)
                    p[c] = (unsigned char)lerpf(p[c], (float)(c == 0 ? r : c == 1 ? g : b), k);
            }
        }
    }
}

// Bake a fake bump-lit relief into the albedo (light from the top-left): the height field is
// fbm noise, shading comes from its gradient. Gives surfaces a normal-map like depth.
static void bakeRelief(std::vector<unsigned char>& img, int w, int h, float freq, float strength, int oct = 4) {
    std::vector<float> ht(w * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            ht[y * w + x] = fbm2(x / (float)w * freq, y / (float)h * freq, freq, oct);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float hx = ht[y * w + (x + 1) % w] - ht[y * w + (x + w - 1) % w];
            float hy = ht[((y + 1) % h) * w + x] - ht[((y + h - 1) % h) * w + x];
            float shade = 1.f + (-hx - hy) * strength;
            unsigned char* p = &img[(y * w + x) * 4];
            for (int c = 0; c < 3; c++) p[c] = (unsigned char)clampf(p[c] * shade, 0, 255);
        }
}
// Soft dark/warm blotches (oil, gum, water stains) wherever noise exceeds a threshold.
static void stains(std::vector<unsigned char>& img, int w, int h, float freq, float thr,
                   float dark, float warm, unsigned salt) {
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float n = fbm2(x / (float)w * freq + salt * 0.37f, y / (float)h * freq + salt * 0.11f, freq, 4);
            float k = smoothstepf(thr, thr + 0.12f, n);
            if (k <= 0) continue;
            unsigned char* p = &img[(y * w + x) * 4];
            float m = 1.f - dark * k;
            p[0] = (unsigned char)clampf(p[0] * m * (1.f + warm * k), 0, 255);
            p[1] = (unsigned char)clampf(p[1] * m, 0, 255);
            p[2] = (unsigned char)clampf(p[2] * m * (1.f - warm * k), 0, 255);
        }
}
// Hairline cracks: random walks with slight branching, wrapped so the tile stays seamless.
static void cracks(std::vector<unsigned char>& img, int w, int h, int n, int len,
                   float strength, unsigned& seed) {
    for (int i = 0; i < n; i++) {
        float x = randf(seed) * w, y = randf(seed) * h;
        float ang = randf(seed) * 6.2831853f;
        for (int s = 0; s < len; s++) {
            ang += (randf(seed) - 0.5f) * 0.7f;
            x += std::cos(ang); y += std::sin(ang);
            int px = ((int)x % w + w) % w, py = ((int)y % h + h) % h;
            unsigned char* p = &img[(py * w + px) * 4];
            float k = strength * (1.f - s / (float)len * 0.6f);
            for (int c = 0; c < 3; c++) p[c] = (unsigned char)(p[c] * (1.f - k));
            if (randf(seed) < 0.03f) { // branch
                float a2 = ang + (randf(seed) - 0.5f) * 1.8f, bx = x, by = y;
                for (int t = 0; t < len / 4; t++) {
                    bx += std::cos(a2); by += std::sin(a2);
                    int qx = ((int)bx % w + w) % w, qy = ((int)by % h + h) % h;
                    unsigned char* q = &img[(qy * w + qx) * 4];
                    for (int c = 0; c < 3; c++) q[c] = (unsigned char)(q[c] * (1.f - k * 0.7f));
                }
            }
        }
    }
}
// Dark curved tyre / skid marks.
static void tyreMarks(std::vector<unsigned char>& img, int w, int h, int n, float strength, unsigned& seed) {
    for (int i = 0; i < n; i++) {
        float x = randf(seed) * w, y = randf(seed) * h;
        float ang = randf(seed) * 6.2831853f, curve = (randf(seed) - 0.5f) * 0.02f;
        int len = 60 + (int)(randf(seed) * 120);
        for (int s = 0; s < len; s++) {
            ang += curve;
            x += std::cos(ang); y += std::sin(ang);
            for (int tw = 0; tw < 2; tw++) { // two parallel tracks
                int px = (((int)(x - std::sin(ang) * (tw * 5)) % w) + w) % w;
                int py = (((int)(y + std::cos(ang) * (tw * 5)) % h) + h) % h;
                unsigned char* p = &img[(py * w + px) * 4];
                float k = strength * (0.5f + 0.5f * std::sin(s * 0.3f));
                for (int c = 0; c < 3; c++) p[c] = (unsigned char)(p[c] * (1.f - k));
            }
        }
    }
}
static void disc(std::vector<unsigned char>& img, int w, int h, float cx, float cy, float r,
                 Vec3 col, float a) {
    for (int dy = (int)-r - 1; dy <= (int)r + 1; dy++)
        for (int dx = (int)-r - 1; dx <= (int)r + 1; dx++) {
            float d = std::sqrt((float)(dx * dx + dy * dy));
            if (d > r) continue;
            int px = (((int)cx + dx) % w + w) % w, py = (((int)cy + dy) % h + h) % h;
            unsigned char* p = &img[(py * w + px) * 4];
            float k = a * clampf((r - d) * 1.5f, 0.f, 1.f);
            p[0] = (unsigned char)lerpf(p[0], col.x, k);
            p[1] = (unsigned char)lerpf(p[1], col.y, k);
            p[2] = (unsigned char)lerpf(p[2], col.z, k);
        }
}
static GLuint finish(std::vector<unsigned char>& img, int w, int h) {
    return makeTexture(w, h, img.data());
}
static std::vector<unsigned char> base(int w, int h, float r, float g, float b) {
    std::vector<unsigned char> img(w * h * 4);
    for (int i = 0; i < w * h; i++) {
        img[i * 4 + 0] = (unsigned char)r;
        img[i * 4 + 1] = (unsigned char)g;
        img[i * 4 + 2] = (unsigned char)b;
        img[i * 4 + 3] = 255;
    }
    return img;
}

static GLuint genConcrete(int w, float basev, bool joints, bool wax) {
    auto img = base(w, w, basev, basev, basev - 4);
    int h = w;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float u = x / (float)w, v = y / (float)h;
            float n = fbm2(u * 8, v * 8, 8, 5) - 0.5f;         // big blotches
            float n2 = fbm2(u * 32, v * 32, 32, 4) - 0.5f;     // fine grain
            float t = 1.f + n * 0.22f + n2 * 0.10f;
            unsigned char* p = &img[(y * w + x) * 4];
            for (int c = 0; c < 3; c++) p[c] = (unsigned char)clampf(p[c] * t, 0, 255);
        }
    unsigned seed = 7;
    if (joints) {
        // expansion joints: dark seams every quarter, with slight wobble
        int per = w / 4;
        for (int j = 0; j < 4; j++) {
            int cx = j * per;
            for (int y = 0; y < h; y++) {
                int off = (int)(fbm2(0.3f, y * 0.03f, 8, 3) * 6 - 3);
                for (int d = -1; d <= 1; d++) {
                    int px = (cx + off + d + w) % w;
                    unsigned char* p = &img[(y * w + px) * 4];
                    float k = d == 0 ? 0.55f : 0.25f;
                    for (int c = 0; c < 3; c++) p[c] = (unsigned char)lerpf(p[c], 40.f, k);
                }
            }
            int cy = j * per;
            for (int x = 0; x < w; x++) {
                int off = (int)(fbm2(x * 0.03f, 0.7f, 8, 3) * 6 - 3);
                for (int d = -1; d <= 1; d++) {
                    int py = (cy + off + d + h) % h;
                    unsigned char* p = &img[(py * w + x) * 4];
                    float k = d == 0 ? 0.55f : 0.25f;
                    for (int c = 0; c < 3; c++) p[c] = (unsigned char)lerpf(p[c], 40.f, k);
                }
            }
        }
    }
    // relief, stains, cracks, tyre marks
    bakeRelief(img, w, h, 64, 5.0f, 3);
    stains(img, w, h, 6, 0.58f, 0.22f, 0.10f, 3);
    stains(img, w, h, 10, 0.64f, 0.30f, 0.0f, 9);
    cracks(img, w, h, joints ? 7 : 3, 90, 0.35f, seed);
    if (joints) tyreMarks(img, w, h, 4, 0.18f, seed);
    // scuffs and tire marks
    strokes(img, w, h, 60, 60, 60, 62, 90, seed, 30, false);
    strokes(img, w, h, 60, 60, 60, 62, 90, seed, 30, true);
    speckle(img, w, h, 900, 200, 200, 195, 60, seed);
    speckle(img, w, h, 900, 90, 90, 88, 70, seed);
    speckle(img, w, h, 160, 140, 125, 100, 50, seed, 2, 4); // small stains
    if (wax) {
        // pale wax smears (ledge wax rubbed on)
        strokes(img, w, h, 24, 225, 220, 205, 110, seed, 24, true);
    }
    return finish(img, w, h);
}

static GLuint genWood(int w) {
    auto img = base(w, w, 158, 118, 74);
    int plank = w / 8;
    for (int y = 0; y < w; y++) {
        int row = y / plank;
        float rowTint = hash2(row, 5) * 0.25f + 0.85f;
        for (int x = 0; x < w; x++) {
            float u = x / (float)w;
            float grain = fbm2(u * 6 + hash2(row, 9) * 8, y * 0.02f, 8, 4);
            float ring = std::sin((u * 14 + grain * 3.f) * 6.28f) * 0.5f + 0.5f;
            float t = rowTint * (0.82f + ring * 0.22f + (grain - 0.5f) * 0.18f);
            unsigned char* p = &img[(y * w + x) * 4];
            p[0] = (unsigned char)clampf(168 * t, 0, 255);
            p[1] = (unsigned char)clampf(128 * t, 0, 255);
            p[2] = (unsigned char)clampf(82 * t, 0, 255);
        }
    }
    // plank seams
    for (int y = 0; y < w; y++)
        if (y % plank == 0)
            for (int x = 0; x < w; x++) {
                unsigned char* p = &img[(y * w + x) * 4];
                p[0] /= 2; p[1] /= 2; p[2] /= 2;
            }
    unsigned seed = 31;
    bakeRelief(img, w, w, 24, 2.5f, 3);
    for (int i = 0; i < 5; i++) { // knots
        float kx = randf(seed) * w, ky = randf(seed) * w;
        disc(img, w, w, kx, ky, 7, {70, 45, 25}, 0.55f);
        disc(img, w, w, kx, ky, 4, {50, 30, 16}, 0.6f);
    }
    speckle(img, w, w, 200, 60, 40, 20, 50, seed);
    strokes(img, w, w, 40, 215, 195, 160, 60, seed, 30, true); // scuffs
    return finish(img, w, w);
}

static GLuint genMetal(int w) {
    auto img = base(w, w, 165, 170, 178);
    for (int y = 0; y < w; y++)
        for (int x = 0; x < w; x++) {
            float streak = fbm2(x * 0.015f, y * 0.9f, 16, 4);
            float t = 0.78f + streak * 0.42f;
            unsigned char* p = &img[(y * w + x) * 4];
            for (int c = 0; c < 3; c++) p[c] = (unsigned char)clampf(p[c] * t, 0, 255);
        }
    unsigned seed = 3;
    speckle(img, w, w, 80, 120, 125, 135, 40, seed);
    strokes(img, w, w, 70, 235, 238, 245, 110, seed, 40, true); // bright scratches
    strokes(img, w, w, 40, 60, 62, 68, 90, seed, 30, true);     // dark scuffs
    stains(img, w, w, 8, 0.66f, 0.25f, 0.18f, 21);              // grime / light rust bloom
    return finish(img, w, w);
}

static GLuint genGrip(int w) {
    auto img = base(w, w, 22, 22, 24);
    for (int y = 0; y < w; y++)
        for (int x = 0; x < w; x++) {
            float n = fbm2(x * 0.9f, y * 0.9f, 64, 3);
            float t = 0.7f + n * 0.7f;
            unsigned char* p = &img[(y * w + x) * 4];
            for (int c = 0; c < 3; c++) p[c] = (unsigned char)clampf(p[c] * t, 0, 40);
        }
    unsigned seed = 13;
    speckle(img, w, w, 2600, 190, 190, 185, 90, seed); // grit sparkle
    return finish(img, w, w);
}

static GLuint genDeckArt(int w) {
    // bold deck graphic: diagonal stripes + circle logo + halftone
    auto img = base(w, w, 30, 34, 120);
    for (int y = 0; y < w; y++)
        for (int x = 0; x < w; x++) {
            float u = x / (float)w, v = y / (float)w;
            float band = std::fmod(u * 2.4f + v * 1.1f, 1.f);
            Vec3 c;
            if (band < 0.33f) c = {230, 60, 40};
            else if (band < 0.66f) c = {30, 34, 120};
            else c = {245, 200, 40};
            // halftone dots
            float d = std::fmod(u * 24, 1.f) - 0.5f + std::fmod(v * 24, 1.f) - 0.5f;
            if (d > 0.5f) c = c * 0.8f;
            // central burst
            float r = std::hypot(u - 0.5f, v - 0.5f);
            if (r < 0.22f) c = c.lerp({255, 255, 255}, 1.f - r / 0.22f);
            unsigned char* p = &img[(y * w + x) * 4];
            p[0] = (unsigned char)c.x; p[1] = (unsigned char)c.y; p[2] = (unsigned char)c.z;
        }
    unsigned seed = 77;
    speckle(img, w, w, 400, 20, 20, 24, 80, seed); // wear scratches
    strokes(img, w, w, 30, 210, 210, 210, 90, seed, 40, true);
    return finish(img, w, w);
}

static GLuint genDenim(int w) {
    auto img = base(w, w, 52, 70, 105);
    for (int y = 0; y < w; y++)
        for (int x = 0; x < w; x++) {
            float u = x / (float)w, v = y / (float)w;
            float weave = std::fmod(u * 96 + v * 96, 2.f) < 1.f ? 0.92f : 1.05f;
            float n = fbm2(u * 24, v * 24, 24, 4);
            float t = weave * (0.85f + n * 0.3f);
            unsigned char* p = &img[(y * w + x) * 4];
            p[0] = (unsigned char)clampf(56 * t, 0, 255);
            p[1] = (unsigned char)clampf(74 * t, 0, 255);
            p[2] = (unsigned char)clampf(110 * t, 0, 255);
        }
    unsigned seed = 55;
    strokes(img, w, w, 40, 140, 150, 170, 40, seed, 60, true); // fade streaks
    return finish(img, w, w);
}

static GLuint genFabric(int w, float r, float g, float b) {
    auto img = base(w, w, r, g, b);
    for (int y = 0; y < w; y++)
        for (int x = 0; x < w; x++) {
            float u = x / (float)w, v = y / (float)w;
            float n = fbm2(u * 48, v * 48, 48, 3) - 0.5f;
            float t = 1.f + n * 0.16f;
            unsigned char* p = &img[(y * w + x) * 4];
            for (int c = 0; c < 3; c++) p[c] = (unsigned char)clampf(p[c] * t, 0, 255);
        }
    return finish(img, w, w);
}

static GLuint genBark(int w) {
    auto img = base(w, w, 90, 70, 50);
    for (int y = 0; y < w; y++)
        for (int x = 0; x < w; x++) {
            float u = x / (float)w;
            float n = fbm2(u * 12, y * 0.02f, 16, 4);
            float t = 0.65f + n * 0.7f;
            unsigned char* p = &img[(y * w + x) * 4];
            for (int c = 0; c < 3; c++) p[c] = (unsigned char)clampf(p[c] * t, 0, 255);
        }
    return finish(img, w, w);
}

static GLuint genLeaf(int w) {
    auto img = base(w, w, 55, 120, 45);
    for (int y = 0; y < w; y++)
        for (int x = 0; x < w; x++) {
            float u = x / (float)w, v = y / (float)w;
            float n = fbm2(u * 20, v * 20, 20, 5);
            float t = 0.6f + n * 0.85f;
            unsigned char* p = &img[(y * w + x) * 4];
            p[0] = (unsigned char)clampf(60 * t, 0, 255);
            p[1] = (unsigned char)clampf(130 * t, 0, 255);
            p[2] = (unsigned char)clampf(50 * t, 0, 255);
        }
    return finish(img, w, w);
}

static GLuint genAsphalt(int w) {
    auto img = base(w, w, 62, 62, 66);
    for (int y = 0; y < w; y++)
        for (int x = 0; x < w; x++) {
            float u = x / (float)w, v = y / (float)w;
            float n = fbm2(u * 40, v * 40, 40, 4) - 0.5f;
            float t = 1.f + n * 0.3f;
            unsigned char* p = &img[(y * w + x) * 4];
            for (int c = 0; c < 3; c++) p[c] = (unsigned char)clampf(p[c] * t, 0, 255);
        }
    // painted parking lines: white stripes every 5th cell band, worn
    for (int y = 0; y < w; y++)
        for (int x = 0; x < w; x++) {
            float u = x / (float)w, v = y / (float)w;
            float line = std::fabs(std::fmod(u * 4.f, 1.f) - 0.02f);
            bool mark = line < 0.012f && v > 0.1f && v < 0.9f;
            float wear = fbm2(u * 30, v * 30, 30, 3);
            if (mark && wear > 0.35f) {
                unsigned char* p = &img[(y * w + x) * 4];
                p[0] = 215; p[1] = 215; p[2] = 210;
            }
            // yellow curb line
            if (v > 0.03f && v < 0.05f && wear > 0.3f) {
                unsigned char* p = &img[(y * w + x) * 4];
                p[0] = 220; p[1] = 180; p[2] = 40;
            }
        }
    unsigned seed = 91;
    bakeRelief(img, w, w, 96, 6.0f, 3);
    stains(img, w, w, 5, 0.60f, 0.35f, 0.0f, 5);   // oil
    cracks(img, w, w, 6, 140, 0.45f, seed);
    tyreMarks(img, w, w, 6, 0.28f, seed);
    speckle(img, w, w, 700, 90, 90, 95, 60, seed);
    speckle(img, w, w, 500, 40, 40, 44, 60, seed);
    return finish(img, w, w);
}

static GLuint genCurbPaint(int w) {
    auto img = base(w, w, 235, 235, 230);
    unsigned seed = 17;
    for (int y = 0; y < w; y++)
        for (int x = 0; x < w; x++) {
            float u = x / (float)w, v = y / (float)w;
            float wear = fbm2(u * 12, v * 12, 12, 4);
            if (wear < 0.42f) { // chipped paint -> concrete underneath
                unsigned char* p = &img[(y * w + x) * 4];
                p[0] = 165; p[1] = 163; p[2] = 158;
            }
        }
    speckle(img, w, w, 300, 120, 118, 110, 70, seed);
    return finish(img, w, w);
}


static GLuint genBrick(int w) {
    auto img = base(w, w, 150, 78, 62);
    int rows = 16, cols = 8;
    float bh = w / (float)rows, bw = w / (float)cols;
    for (int y = 0; y < w; y++)
        for (int x = 0; x < w; x++) {
            int row = (int)(y / bh);
            float xo = x + ((row & 1) ? bw * 0.5f : 0.f);
            int col = (int)(xo / bw);
            float fy = std::fmod((float)y, bh), fx = std::fmod(xo, bw);
            bool mortar = fy < 2.f || fx < 2.f;
            float tint = 0.75f + hash2(col + 31, row) * 0.5f;
            float n = fbm2(x / (float)w * 24, y / (float)w * 24, 24, 4);
            unsigned char* p = &img[(y * w + x) * 4];
            if (mortar) {
                float m = 150.f + n * 40.f;
                p[0] = (unsigned char)m; p[1] = (unsigned char)(m * 0.97f); p[2] = (unsigned char)(m * 0.9f);
            } else {
                float t = tint * (0.8f + n * 0.4f);
                p[0] = (unsigned char)clampf(158 * t, 0, 255);
                p[1] = (unsigned char)clampf(82 * t, 0, 255);
                p[2] = (unsigned char)clampf(64 * t, 0, 255);
            }
        }
    unsigned seed = 211;
    bakeRelief(img, w, w, 48, 3.0f, 3);
    stains(img, w, w, 4, 0.55f, 0.35f, 0.0f, 13);   // soot / water streaks
    speckle(img, w, w, 500, 215, 205, 190, 90, seed, 1, 2); // chips
    speckle(img, w, w, 400, 40, 28, 22, 80, seed);
    return finish(img, w, w);
}

static GLuint genGraffiti(int w) {
    auto img = base(w, w, 168, 164, 156);
    for (int y = 0; y < w; y++)
        for (int x = 0; x < w; x++) {
            float n = fbm2(x / (float)w * 10, y / (float)w * 10, 10, 4) - 0.5f;
            unsigned char* p = &img[(y * w + x) * 4];
            float t = 1.f + n * 0.25f;
            for (int c = 0; c < 3; c++) p[c] = (unsigned char)clampf(p[c] * t, 0, 255);
        }
    unsigned seed = 404;
    static const Vec3 pal[] = {{235, 70, 50}, {250, 190, 40}, {40, 150, 220}, {70, 190, 90},
                               {230, 90, 170}, {245, 245, 240}, {120, 70, 200}};
    // layered tags: wavy thick strokes, dark outline first, bright fill on top
    for (int i = 0; i < 16; i++) {
        float x0 = randf(seed) * w, y0 = randf(seed) * w;
        float len = w * (0.15f + randf(seed) * 0.25f);
        float amp = 6 + randf(seed) * 18, fq = 3 + randf(seed) * 5, fq2 = 2 + randf(seed) * 4;
        float rad = 4.f + randf(seed) * 4.f;
        float ph = randf(seed) * 6.28f, slant = (randf(seed) - 0.5f) * 0.8f;
        Vec3 col = pal[(int)(randf(seed) * 7) % 7];
        for (int pass = 0; pass < 2; pass++)
            for (int s = 0; s < (int)len; s++) {
                float t = s / len;
                float cx = x0 + t * len;
                float cy = y0 + std::sin(t * fq * 6.28f + ph) * amp + t * len * slant
                         + std::sin(t * fq2 * 12.5f) * amp * 0.4f;
                if (pass == 0) disc(img, w, w, cx, cy, rad + 2.5f, {25, 22, 28}, 0.9f);
                else disc(img, w, w, cx, cy, rad, col, 0.95f);
            }
        if (i % 3 == 0) // highlight line
            for (int s = 0; s < (int)len; s++) {
                float t = s / len;
                float cy = y0 + std::sin(t * fq * 6.28f + ph) * amp + t * len * slant
                         + std::sin(t * fq2 * 12.5f) * amp * 0.4f;
                disc(img, w, w, x0 + t * len - 2, cy - 2, 1.4f, {255, 255, 255}, 0.7f);
            }
    }
    // paint drips
    for (int i = 0; i < 40; i++) {
        float x = randf(seed) * w, y = randf(seed) * w;
        Vec3 col = pal[(int)(randf(seed) * 7) % 7];
        int l = 6 + (int)(randf(seed) * 24);
        for (int s = 0; s < l; s++) disc(img, w, w, x, y + s, 1.2f, col, 0.7f);
    }
    bakeRelief(img, w, w, 80, 2.0f, 3);
    speckle(img, w, w, 600, 30, 30, 30, 60, seed);
    return finish(img, w, w);
}

static GLuint genStickers(int w) {
    auto img = base(w, w, 70, 72, 76);
    unsigned seed = 909;
    for (int y = 0; y < w; y++)
        for (int x = 0; x < w; x++) {
            float n = fbm2(x / (float)w * 16, y / (float)w * 16, 16, 4);
            unsigned char* p = &img[(y * w + x) * 4];
            for (int c = 0; c < 3; c++) p[c] = (unsigned char)clampf(p[c] * (0.8f + n * 0.4f), 0, 255);
        }
    int cells = 4, cs = w / cells;
    static const Vec3 pal[] = {{235, 70, 50}, {250, 200, 40}, {40, 150, 220}, {70, 190, 90},
                               {235, 235, 230}, {20, 20, 24}, {230, 90, 170}};
    for (int cy = 0; cy < cells; cy++)
        for (int cx = 0; cx < cells; cx++) {
            Vec3 a = pal[(int)(randf(seed) * 7) % 7], b = pal[(int)(randf(seed) * 7) % 7];
            float mx = cx * cs + cs * 0.5f, my = cy * cs + cs * 0.5f;
            int shape = (cx + cy * 2) % 3;
            float R = cs * 0.40f;
            for (int dy = -(int)R; dy <= (int)R; dy++)
                for (int dx = -(int)R; dx <= (int)R; dx++) {
                    float d = std::sqrt((float)(dx * dx + dy * dy));
                    bool in = shape == 0 ? d < R : shape == 1 ? (std::abs(dx) < R && std::abs(dy) < R * 0.7f)
                                                              : (std::abs(dx) + std::abs(dy) < R * 1.15f);
                    if (!in) continue;
                    float ring = shape == 0 ? d / R : std::max(std::abs(dx) / R, std::abs(dy) / (R * 0.7f));
                    Vec3 c = ring > 0.82f ? Vec3{240, 240, 235} : (ring > 0.55f ? a : b);
                    if (std::abs(std::abs(dx) - std::abs(dy)) < 3 && ring < 0.55f) c = Vec3{245, 245, 240};
                    unsigned char* p = &img[((int)(my + dy) * w + (int)(mx + dx)) * 4];
                    p[0] = (unsigned char)c.x; p[1] = (unsigned char)c.y; p[2] = (unsigned char)c.z;
                }
        }
    strokes(img, w, w, 80, 235, 235, 235, 110, seed, 20, true);  // peeled edges / scuffs
    speckle(img, w, w, 500, 30, 30, 34, 90, seed);
    return finish(img, w, w);
}

static GLuint genGrass(int w) {
    auto img = base(w, w, 70, 120, 48);
    for (int y = 0; y < w; y++)
        for (int x = 0; x < w; x++) {
            float u = x / (float)w, v = y / (float)w;
            float big = fbm2(u * 6, v * 6, 6, 4);
            float blade = fbm2(u * 90, v * 60, 90, 2);
            float dry = smoothstepf(0.62f, 0.8f, fbm2(u * 4 + 3, v * 4, 4, 3));
            float t = 0.65f + big * 0.6f + (blade - 0.5f) * 0.35f;
            unsigned char* p = &img[(y * w + x) * 4];
            p[0] = (unsigned char)clampf(lerpf(62, 130, dry) * t, 0, 255);
            p[1] = (unsigned char)clampf(lerpf(122, 118, dry) * t, 0, 255);
            p[2] = (unsigned char)clampf(lerpf(44, 52, dry) * t, 0, 255);
        }
    unsigned seed = 515;
    for (int i = 0; i < 60; i++) // clover patches
        disc(img, w, w, randf(seed) * w, randf(seed) * w, 3 + randf(seed) * 5, {50, 150, 60}, 0.5f);
    speckle(img, w, w, 600, 190, 210, 120, 60, seed); // seed heads / dry blades
    return finish(img, w, w);
}

static GLuint genRail(int w) {
    // worn safety-yellow paint over steel: chipped edges and rust bloom
    auto img = base(w, w, 200, 160, 30);
    unsigned seed = 626;
    for (int y = 0; y < w; y++)
        for (int x = 0; x < w; x++) {
            float streak = fbm2(x * 0.02f, y * 0.8f, 16, 3);
            float wear = fbm2(x / (float)w * 10, y / (float)w * 10, 10, 5);
            unsigned char* p = &img[(y * w + x) * 4];
            float t = 0.8f + streak * 0.4f;
            if (wear > 0.58f) { // paint gone: bare steel, with rust at the centre of the chips
                float rust = smoothstepf(0.66f, 0.8f, wear);
                p[0] = (unsigned char)clampf(lerpf(150, 130, rust) * t, 0, 255);
                p[1] = (unsigned char)clampf(lerpf(155, 70, rust) * t, 0, 255);
                p[2] = (unsigned char)clampf(lerpf(162, 40, rust) * t, 0, 255);
            } else {
                p[0] = (unsigned char)clampf(210 * t, 0, 255);
                p[1] = (unsigned char)clampf(165 * t, 0, 255);
                p[2] = (unsigned char)clampf(30 * t, 0, 255);
            }
        }
    strokes(img, w, w, 90, 235, 238, 245, 120, seed, 40, true); // grind scratches along the rail
    speckle(img, w, w, 300, 40, 35, 30, 80, seed);
    return finish(img, w, w);
}

void generateAllTextures(TexSet& t) {
    g_seed = 12345;
    t.concrete = genConcrete(512, 165, true, true);
    g_seed = 22222;
    t.concreteBowl = genConcrete(512, 150, false, false);
    t.asphalt = genAsphalt(512);
    t.wood = genWood(512);
    t.metal = genMetal(256);
    t.grip = genGrip(256);
    t.deckArt = genDeckArt(256);
    t.denim = genDenim(256);
    t.fabric = genFabric(128, 200, 60, 55);
    t.bark = genBark(128);
    t.leaf = genLeaf(256);
    t.curbPaint = genCurbPaint(256);
    t.brick = genBrick(512);
    t.graffiti = genGraffiti(512);
    t.stickers = genStickers(256);
    t.grass = genGrass(256);
    t.rail = genRail(256);
}
