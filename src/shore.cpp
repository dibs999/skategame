#include "shore.h"
#include <algorithm>
#include <cmath>
#include <vector>

GLuint shore::buildMap(const ParkBatcher& b, float seaLevel) {
    struct Near { float x = 1.0e9f, z = 1.0e9f; signed char dx = 0, dz = 0; unsigned char sand = 0; };     // dx, dz: uphill
    std::vector<Near> grid((size_t)SIZE * SIZE);
    const float texel = 2.0f * HALF / SIZE;
    auto worldOf = [&](int i) { return (i + 0.5f) * texel - HALF; };
    auto dist2 = [&](const Near& n, float x, float z) { return (n.x - x) * (n.x - x) + (n.z - z) * (n.z - z); };

    // Waterline: exact nearest point for the texels around every cut
    for (const auto& kv : b.buckets) {
        const MatId mat = kv.first.mat;
        if (mat == MAT_OCEAN_WATER || mat == MAT_FAR_TREE || mat == MAT_FOLIAGE_LEAF || mat == MAT_WAX || mat == MAT_STENCIL || kv.first.lod == LOD_FAR) continue;
        const MeshBuilder& m = kv.second;
        for (size_t t = 0; t + 2 < m.idx.size(); t += 3) {
            const Vec3* p[3] = {&m.v[m.idx[t]].pos, &m.v[m.idx[t + 1]].pos, &m.v[m.idx[t + 2]].pos};
            const float h[3] = {p[0]->y - seaLevel, p[1]->y - seaLevel, p[2]->y - seaLevel};
            if ((h[0] > 0) == (h[1] > 0) && (h[1] > 0) == (h[2] > 0)) continue;
            Vec2 cut[2];
            int n = 0;
            for (int e = 0; e < 3 && n < 2; e++) {
                const int a = e, c = (e + 1) % 3;
                if ((h[a] > 0) == (h[c] > 0)) continue;
                const float k = h[a] / (h[a] - h[c]);
                cut[n++] = {lerpf(p[a]->x, p[c]->x, k), lerpf(p[a]->z, p[c]->z, k)};
            }
            if (n < 2) continue;
            const float r = 1.6f * texel;
            Vec3 up = (*p[1] - *p[0]).cross(*p[2] - *p[0]);
            if (up.y > 0.0f) up = -up;      // its flat part points up the slope
            up = Vec3(up.x, 0, up.z).normalized() * 100.0f;
            const int i0 = std::max(0, (int)((std::min(cut[0].x, cut[1].x) - r + HALF) / texel)), i1 = std::min(SIZE - 1, (int)((std::max(cut[0].x, cut[1].x) + r + HALF) / texel));
            const int j0 = std::max(0, (int)((std::min(cut[0].y, cut[1].y) - r + HALF) / texel)), j1 = std::min(SIZE - 1, (int)((std::max(cut[0].y, cut[1].y) + r + HALF) / texel));
            const float dx = cut[1].x - cut[0].x, dz = cut[1].y - cut[0].y, len2 = std::max(dx * dx + dz * dz, 1.0e-8f);
            for (int j = j0; j <= j1; j++) for (int i = i0; i <= i1; i++) {
                const float x = worldOf(i), z = worldOf(j), k = clampf(((x - cut[0].x) * dx + (z - cut[0].y) * dz) / len2, 0.0f, 1.0f);
                const Near q{cut[0].x + dx * k, cut[0].y + dz * k, (signed char)up.x, (signed char)up.z, (unsigned char)(mat == MAT_SAND_BEACH)};
                Near& g = grid[(size_t)j * SIZE + i];
                const float d = dist2(q, x, z);
                if (d < r * r && d < dist2(g, x, z)) g = q;
            }
        }
    }

    // Hand the nearest point on from texel to texel, two sweeps there and back
    auto take = [&](int i, int j, int di, int dj) {
        if (i + di < 0 || i + di >= SIZE || j + dj < 0 || j + dj >= SIZE) return;
        const Near& from = grid[(size_t)(j + dj) * SIZE + (i + di)];
        Near& to = grid[(size_t)j * SIZE + i];
        const float x = worldOf(i), z = worldOf(j);
        if (dist2(from, x, z) < dist2(to, x, z)) to = from;
    };
    for (int j = 0; j < SIZE; j++) {
        for (int i = 0; i < SIZE; i++) { take(i, j, -1, 0); take(i, j, 0, -1); take(i, j, -1, -1); take(i, j, 1, -1); }
        for (int i = SIZE - 1; i >= 0; i--) take(i, j, 1, 0);
    }
    for (int j = SIZE - 1; j >= 0; j--) {
        for (int i = SIZE - 1; i >= 0; i--) { take(i, j, 1, 0); take(i, j, 0, 1); take(i, j, 1, 1); take(i, j, -1, 1); }
        for (int i = 0; i < SIZE; i++) take(i, j, -1, 0);
    }

    std::vector<unsigned char> px((size_t)SIZE * SIZE * 4, 255);
    for (int j = 0; j < SIZE; j++) for (int i = 0; i < SIZE; i++) {
        const Near& g = grid[(size_t)j * SIZE + i];
        const float d = std::sqrt(dist2(g, worldOf(i), worldOf(j)));
        unsigned char* o = &px[((size_t)j * SIZE + i) * 4];
        o[0] = (unsigned char)(clampf(d / REACH, 0.0f, 1.0f) * 255.0f + 0.5f);
        o[1] = g.sand ? 255 : 0;
        o[2] = g.sand && (worldOf(i) - g.x) * g.dx + (worldOf(j) - g.z) * g.dz > 0.0f ? 255 : 0;       // dry side
    }
    // Alpha: the sand mask with a wide soft edge, so that shallow and deep water run into each other
    std::vector<unsigned char> line(SIZE);
    const int r = 22;
    for (int pass = 0; pass < 4; pass++) for (int a = 0; a < SIZE; a++) {
        const int step = (pass & 1) ? SIZE * 4 : 4;
        unsigned char* p = &px[(pass & 1) ? (size_t)a * 4 + 3 : (size_t)a * SIZE * 4 + 3];
        for (int i = 0; i < SIZE; i++) line[(size_t)i] = p[(size_t)i * step - (pass == 0 ? 2 : 0)];      // starts from green
        int sum = 0;
        for (int i = -r; i <= r; i++) sum += line[(size_t)std::clamp(i, 0, SIZE - 1)];
        for (int i = 0; i < SIZE; i++) {
            p[(size_t)i * step] = (unsigned char)(sum / (2 * r + 1));
            sum += line[(size_t)std::min(i + r + 1, SIZE - 1)] - line[(size_t)std::max(i - r, 0)];
        }
    }

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, SIZE, SIZE, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return tex;
}
