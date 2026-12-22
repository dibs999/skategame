#include "facade.h"
#include "prop_models.h"
#include <algorithm>
#include <cmath>

namespace {
const Vec3 UP{0.0f, 1.0f, 0.0f};

unsigned next(unsigned& s) {
    s = s * 1664525u + 1013904223u;
    return s >> 12;
}
float unit(unsigned& s) { return (next(s) & 1023u) / 1023.0f; }
float yawOf(const Vec3& d) { return std::atan2(-d.z, d.x); }
}

void facade::window(ParkBatcher& b, int cell, const Vec3& c, const Vec3& along, const Vec3& out, float w, float h,
                    unsigned pick, const Style& s) {
    auto& pic = b.get(cell, MAT_WINDOW, false, LOD_MACRO);
    auto& stone = b.get(cell, MAT_ARCH_CONCRETE, false, LOD_OBSTACLE);
    const int n = std::max(1, (int)std::lround(w / (h * 0.75f)));
    pic.setColor(s.frame, 1.0f);
    static const unsigned kOffice[4] = {4, 9, 2, 6}, kHome[8] = {0, 1, 3, 5, 7, 8, 10, 11};
    const unsigned type = pick >> 3;
    for (int i = 0; i < n; i++) {
        const Vec3 m = c + along * (w * ((i + 0.5f) / n - 0.5f)) + out * 0.012f;
        const Vec3 x = along * (w * 0.5f / n), y = UP * (h * 0.5f);
        const unsigned k = s.office ? kOffice[(pick + (unsigned)i * 3u) & 3u] : kHome[(n > 1 ? type : pick) & 7u];
        const float inset = 1.5f / 1024.0f;
        const float u0 = (k % 4) * 0.25f + inset, u1 = u0 + 0.25f - 2.0f * inset;
        const float v1 = 1.0f - (k / 4) * (340.0f / 1024.0f) - inset, v0 = v1 - 340.0f / 1024.0f + 2.0f * inset;
        pic.quadUV(m - x - y, m + x - y, m + x + y, m - x + y, out, {u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}, 0.9f, 0.9f, 0.72f, 0.72f);
    }
    stone.setColor(s.stone, 1.0f);
    // Surround stands proud of the wall, so the pane sits in a shadow line
    stone.orientedBox(c - UP * (h * 0.5f + 0.045f) + out * 0.07f, along, UP, out, {w * 0.5f + 0.13f, 0.045f, 0.09f}, true, 0.85f);
    stone.orientedBox(c + UP * (h * 0.5f + 0.085f) + out * 0.035f, along, UP, out, {w * 0.5f + 0.10f, 0.085f, 0.055f}, true, 0.8f);
    for (float side : {-1.0f, 1.0f})
        stone.orientedBox(c + along * (side * (w * 0.5f + 0.035f)) + out * 0.03f, along, UP, out, {0.035f, h * 0.5f, 0.045f}, false, 0.9f);
}

void facade::windows(ParkBatcher& b, int cell, const Wall& w, const Style& s, unsigned seed) {
    const int floors = (int)std::floor((w.height + 0.25f) / s.storey);
    const int n = (int)std::floor((w.width - 0.9f) / s.pitch);
    if (floors < 1 || n < 1) return;
    const float floorH = w.height / floors, step = (w.width - 0.9f) / n;
    auto& stone = b.get(cell, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);
    auto& steel = b.get(cell, MAT_METAL_STEEL, true, LOD_DETAIL);
    seed ^= (unsigned)(std::fabs(w.foot.x) * 31.0f + std::fabs(w.foot.z) * 57.0f + std::fabs(w.along.x) * 7.0f);
    for (int f = 0; f < floors; f++) {
        for (int i = 0; i < n; i++) {
            const Vec3 c = w.foot + w.along * ((i - 0.5f * (n - 1)) * step) + UP * (floorH * f + floorH * 0.54f);
            const unsigned r = next(seed);
            window(b, cell, c, w.along, w.out, s.winW, std::min(s.winH, floorH - 0.75f), r, s);
            if (s.lived && r % 11u == 0u)
                props::add(b, cell, "prop_aircon", c + w.along * (s.winW * 0.5f + 0.55f) - UP * 0.85f + w.out * 0.21f, yawOf(w.out));
        }
        if (f > 0) {
            stone.setColor(s.stone, 1.0f);
            stone.orientedBox(w.foot + UP * (floorH * f) + w.out * 0.03f, w.along, UP, w.out, {w.width * 0.5f, 0.07f, 0.05f}, true, 0.85f);
        }
    }
    if (s.lived && w.width > 5.0f) {
        const float side = (next(seed) & 1u) ? 0.5f : -0.5f;
        const Vec3 p = w.foot + w.along * (side * (w.width - 0.45f)) + w.out * 0.09f;
        steel.setColor({0.42f, 0.42f, 0.41f}, 1.0f);
        steel.cylinder(p - UP * std::max(0.0f, w.foot.y - 0.15f), p + UP * w.height, 0.05f, 8, false);
        for (float y = 0.8f; y < w.height; y += 2.4f) steel.cylinder(p + UP * y, p + UP * (y + 0.06f), 0.066f, 8, true);
    }
}

void facade::serviceDoor(ParkBatcher& b, int cell, const Wall& w, float at, const Vec3& tint) {
    auto& stone = b.get(cell, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);
    auto& steel = b.get(cell, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    auto& pipe = b.get(cell, MAT_METAL_CHROME, true, LOD_DETAIL);
    const Vec3 c = w.foot + w.along * at;
    stone.setColor({0.80f, 0.79f, 0.75f}, 1.0f);
    stone.orientedBox(c + UP * 2.19f + w.out * 0.03f, w.along, UP, w.out, {0.66f, 0.09f, 0.06f}, true, 0.85f);
    stone.orientedBox(c + UP * 0.05f + w.out * 0.18f, w.along, UP, w.out, {0.70f, 0.05f, 0.20f}, false, 0.8f);
    for (float s : {-0.60f, 0.60f}) stone.orientedBox(c + w.along * s + UP * 1.08f + w.out * 0.03f, w.along, UP, w.out, {0.06f, 1.08f, 0.06f}, false, 0.8f);
    steel.setColor(tint, 1.0f);
    steel.orientedBox(c + UP * 1.08f + w.out * 0.015f, w.along, UP, w.out, {0.54f, 1.04f, 0.02f}, false, 0.8f);
    for (float y : {0.55f, 1.55f}) steel.orientedBox(c + UP * y + w.out * 0.038f, w.along, UP, w.out, {0.40f, 0.36f, 0.006f}, false, 0.9f);
    pipe.setColor({0.8f, 0.8f, 0.8f}, 1.0f);
    pipe.cylinder(c + w.along * 0.42f + UP * 1.02f + w.out * 0.08f, c + w.along * 0.30f + UP * 1.02f + w.out * 0.08f, 0.014f, 8, true);
    pipe.cylinder(c + w.along * 0.42f + UP * 1.02f + w.out * 0.03f, c + w.along * 0.42f + UP * 1.02f + w.out * 0.09f, 0.014f, 8, true);
    // Bulkhead lamp and a louvre
    steel.setColor({0.20f, 0.21f, 0.22f}, 1.0f);
    steel.orientedBox(c + UP * 2.52f + w.out * 0.07f, w.along, UP, w.out, {0.13f, 0.07f, 0.07f}, true, 0.9f);
    for (int i = 0; i < 5; i++) steel.orientedBox(c + w.along * 1.35f + UP * (2.0f + i * 0.085f) + w.out * 0.03f, w.along, UP, w.out, {0.28f, 0.028f, 0.03f}, true, 0.7f);
}

void facade::roof(ParkBatcher& b, int cell, const Vec3& centre, const Vec3& fwd, const Vec3& right, float halfL, float halfW,
                  const Vec3& stone, unsigned seed) {
    auto& conc = b.get(cell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
    auto& steel = b.get(cell, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    auto& pipe = b.get(cell, MAT_METAL_CHROME, true, LOD_DETAIL);
    auto& wood = b.get(cell, MAT_PIER_WOOD, true, LOD_OBSTACLE);
    seed ^= (unsigned)(std::fabs(centre.x) * 13.0f + std::fabs(centre.z) * 29.0f);
    auto at = [&](float x, float y, float z) { return centre + fwd * x + UP * y + right * z; };
    auto box = [&](MeshBuilder& m, const Vec3& c, float x, float y, float z) { m.orientedBox(c, fwd, UP, right, {x, y, z}, false, 0.8f); };

    // Parapet with a coping stone
    const float ph = 0.42f;
    conc.setColor(stone, 1.0f);
    for (float s : {-1.0f, 1.0f}) {
        box(conc, at(0.0f, ph * 0.5f, s * (halfW - 0.11f)), halfL, ph * 0.5f, 0.11f);
        box(conc, at(s * (halfL - 0.11f), ph * 0.5f, 0.0f), 0.11f, ph * 0.5f, halfW - 0.22f);
        conc.orientedBox(at(0.0f, ph + 0.04f, s * (halfW - 0.09f)), fwd, UP, right, {halfL + 0.07f, 0.04f, 0.16f}, true, 0.9f);
        conc.orientedBox(at(s * (halfL - 0.09f), ph + 0.04f, 0.0f), fwd, UP, right, {0.16f, 0.04f, halfW + 0.07f}, true, 0.9f);
    }
    if (halfL < 2.2f || halfW < 1.8f) return;
    // Stair hut
    const float hx = (unit(seed) - 0.5f) * halfL * 0.9f, hz = -halfW * 0.35f;
    conc.setColor(stone * 0.88f, 1.0f);
    box(conc, at(hx, 1.25f, hz), 1.35f, 1.25f, std::min(1.5f, halfW * 0.5f));
    conc.orientedBox(at(hx, 2.55f, hz), fwd, UP, right, {1.50f, 0.07f, std::min(1.65f, halfW * 0.55f)}, true, 0.9f);
    steel.setColor({0.40f, 0.44f, 0.44f}, 1.0f);
    box(steel, at(hx, 1.02f, hz + std::min(1.5f, halfW * 0.5f)), 0.46f, 1.0f, 0.03f);
    // Air handling units on rails, with fan cowls
    const int units = 1 + (int)(next(seed) % 3u);
    for (int i = 0; i < units; i++) {
        const float x = (hx > 0.0f ? -1.0f : 1.0f) * halfL * (0.22f + 0.25f * i), z = halfW * (unit(seed) - 0.5f) * 0.7f;
        if (std::fabs(x) > halfL - 1.1f) break;
        steel.setColor({0.74f, 0.75f, 0.74f}, 1.0f);
        box(steel, at(x, 0.72f, z), 0.80f, 0.50f, 0.62f);
        steel.setColor({0.22f, 0.23f, 0.24f}, 1.0f);
        for (float s : {-0.55f, 0.55f}) box(steel, at(x + s, 0.11f, z), 0.05f, 0.11f, 0.66f);
        for (float s : {-0.38f, 0.38f}) steel.cylinder(at(x + s, 1.20f, z), at(x + s, 1.32f, z), 0.30f, 14, true);
        for (int k = 0; k < 4; k++) box(steel, at(x, 0.42f + k * 0.17f, z + 0.63f), 0.66f, 0.03f, 0.012f);
    }
    pipe.setColor({0.78f, 0.78f, 0.77f}, 1.0f);
    for (int i = 0; i < 4; i++) {
        const float x = (unit(seed) - 0.5f) * 1.7f * halfL, z = (unit(seed) - 0.5f) * 1.6f * halfW, h = 0.5f + unit(seed) * 0.8f;
        if (std::fabs(x - hx) < 1.7f && z < 0.4f) continue;
        pipe.cylinder(at(x, 0.0f, z), at(x, h, z), 0.07f, 8, true);
        pipe.cone(at(x, h + 0.05f, z), at(x, h + 0.20f, z), 0.13f, 8, true);
    }
    // Aerial on the hut
    pipe.cylinder(at(hx + 1.0f, 2.6f, hz), at(hx + 1.0f, 4.9f, hz), 0.018f, 6, true);
    for (int i = 0; i < 4; i++) pipe.cylinder(at(hx + 0.7f + i * 0.04f, 4.2f + i * 0.17f, hz), at(hx + 1.3f - i * 0.04f, 4.2f + i * 0.17f, hz), 0.010f, 5, true);
    if (next(seed) % 5u < 2u && halfL > 4.0f && halfW > 3.0f) {
        // Timber water tank on a steel frame
        const float tx = (hx > 0.0f ? -1.0f : 1.0f) * (halfL - 2.0f), tz = -halfW + 2.0f;
        steel.setColor({0.26f, 0.27f, 0.28f}, 1.0f);
        for (float sx : {-0.85f, 0.85f})
            for (float sz : {-0.85f, 0.85f}) steel.cylinder(at(tx + sx, 0.0f, tz + sz), at(tx + sx * 0.85f, 2.3f, tz + sz * 0.85f), 0.06f, 8, false);
        for (float s : {-1.0f, 1.0f}) {
            steel.cylinder(at(tx - 0.85f, 0.2f, tz + s * 0.85f), at(tx + 0.75f, 2.2f, tz + s * 0.75f), 0.025f, 6, false);
            steel.cylinder(at(tx + s * 0.85f, 0.2f, tz - 0.85f), at(tx + s * 0.75f, 2.2f, tz + 0.75f), 0.025f, 6, false);
        }
        steel.cylinder(at(tx, 2.3f, tz), at(tx, 2.42f, tz), 1.30f, 18, true);
        wood.setColor({0.86f, 0.78f, 0.68f}, 1.0f);
        wood.cylinder(at(tx, 2.42f, tz), at(tx, 4.7f, tz), 1.22f, 18, false);
        for (float y : {2.7f, 3.3f, 3.9f, 4.5f}) steel.cylinder(at(tx, y, tz), at(tx, y + 0.05f, tz), 1.245f, 18, true);
        steel.setColor({0.38f, 0.36f, 0.34f}, 1.0f);
        steel.cone(at(tx, 4.7f, tz), at(tx, 5.7f, tz), 1.36f, 18, true);
    }
}
