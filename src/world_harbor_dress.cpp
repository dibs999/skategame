// Everything that makes a port and a seafront out of flat ground: the coaster at the west quay, container
// yard, crane rails and yard paint; marina, kiosks and beach things. Runs after the street spots, in
// places that keep their lines free.
#include "world_internal.h"
#include "prop_models.h"
#include "trees.h"
#include "world_props.h"
#include <algorithm>
#include <cmath>

namespace {
constexpr float WHARF = 0.55f;
const Vec3 kPaintYellow{1.0f, 0.74f, 0.20f}, kPaintWhite{1.0f, 0.99f, 0.96f};
const Vec3 kBox[8] = {{0.30f, 0.62f, 0.92f}, {1.10f, 0.42f, 0.34f}, {0.28f, 0.78f, 0.78f}, {1.20f, 0.92f, 0.36f},
                      {0.40f, 0.76f, 0.50f}, {1.22f, 0.62f, 0.32f}, {0.62f, 0.70f, 0.80f}, {1.25f, 1.22f, 1.14f}};

float turn(const Vec3& d) { return std::atan2(d.z, d.x); }     // the model looks along d

// Flat strip from a to b, cut into pieces that belong to one cell each
void strip(ParkBatcher& B, MatId mat, const Vec3& a, const Vec3& b, float width, const Vec3& tint, BatchLod lod = LOD_OBSTACLE) {
    const Vec3 d = b - a, dir = Vec3(d.x, 0, d.z).normalized(), side(-dir.z * width * 0.5f, 0, dir.x * width * 0.5f);
    const int n = std::max(1, (int)std::ceil(d.len() / 20.0f));
    for (int i = 0; i < n; i++) {
        const Vec3 p = a.lerp(b, (float)i / n), q = a.lerp(b, (float)(i + 1) / n), m = p.lerp(q, 0.5f);
        MeshBuilder& s = B.getAt(m.x, m.z, mat, false, lod);
        s.setColor(tint, 1.0f);
        s.quad(p - side, q - side, q + side, p + side, {0, 1, 0});
    }
}
void dashes(ParkBatcher& B, const Vec3& a, const Vec3& b, float width, float on, float gap, const Vec3& tint) {
    const float len = (b - a).len();
    for (float t = 0.0f; t + on <= len + 0.01f; t += on + gap) strip(B, MAT_ROAD_PAINT, a.lerp(b, t / len), a.lerp(b, (t + on) / len), width, tint);
}
void frame(ParkBatcher& B, float x0, float z0, float x1, float z1, float y, float width, const Vec3& tint) {
    const float h = width * 0.5f;
    strip(B, MAT_ROAD_PAINT, {x0, y, z0 + h}, {x1, y, z0 + h}, width, tint);
    strip(B, MAT_ROAD_PAINT, {x0, y, z1 - h}, {x1, y, z1 - h}, width, tint);
    strip(B, MAT_ROAD_PAINT, {x0 + h, y, z0 + width}, {x0 + h, y, z1 - width}, width, tint);
    strip(B, MAT_ROAD_PAINT, {x1 - h, y, z0 + width}, {x1 - h, y, z1 - width}, width, tint);
}
// Diagonal hatching: keep clear
void hatch(ParkBatcher& B, float x0, float z0, float x1, float z1, float y) {
    frame(B, x0, z0, x1, z1, y, 0.14f, kPaintYellow);
    const float w = x1 - x0, h = z1 - z0;
    for (float t = 1.2f; t < w + h - 0.4f; t += 1.2f) {
        const Vec3 a(x0 + std::min(t, w), y, z0 + std::max(0.0f, t - w)), b(x0 + std::max(0.0f, t - h), y, z0 + std::min(t, h));
        if ((b - a).len() > 0.5f) strip(B, MAT_ROAD_PAINT, a, b, 0.12f, kPaintYellow);
    }
}
// One sign of the stencil sheet; `up` is where its upper edge points
void sign(ParkBatcher& B, char c, const Vec3& at, const Vec3& up, float size, const Vec3& tint = {1, 1, 1}) {
    static const std::string kSheet = "ABCD1234567890^x";
    const size_t k = kSheet.find(c);
    if (k == std::string::npos) return;
    const Vec3 r(-up.z, 0, up.x);
    const float u0 = (k % 4) * 0.25f, v1 = 1.0f - (k / 4) * 0.25f;
    MeshBuilder& m = B.getAt(at.x, at.z, MAT_STENCIL, false, LOD_DETAIL);
    m.setColor(tint, 1.0f);
    const Vec3 a = up * (size * 0.5f), b = r * (size * 0.5f);
    m.quadUV(at - a - b, at - a + b, at + a + b, at + a - b, {0, 1, 0}, {u0, v1 - 0.25f}, {u0 + 0.25f, v1 - 0.25f}, {u0 + 0.25f, v1}, {u0, v1});
}
void word(ParkBatcher& B, const char* text, const Vec3& at, const Vec3& up, float size, const Vec3& tint = {1, 1, 1}) {
    const Vec3 r(-up.z, 0, up.x);
    const int n = (int)std::strlen(text);
    for (int i = 0; i < n; i++) sign(B, text[i], at + r * (((float)i - 0.5f * (n - 1)) * size * 0.52f), up, size, tint);
}

// Containers in tiers, long side along x or z, with the painted bay around them
void stack(WorldBuildContext& ctx, float x, float z, bool alongX, int rows, int tiers, unsigned seed, const char* bay, bool topOff = true) {
    ParkBatcher& B = ctx.batcher;
    const Vec3 along = alongX ? Vec3(1, 0, 0) : Vec3(0, 0, 1), side = alongX ? Vec3(0, 0, 1) : Vec3(1, 0, 0);
    const float pitch = 2.66f;
    for (int r = 0; r < rows; r++) {
        seed = seed * 1103515245u + 12345u;
        const int high = tiers - (topOff && rows > 1 && ((seed >> 16) % 3u) == 0u ? 1 : 0);
        const Vec3 base = Vec3(x, WHARF, z) + side * ((r - 0.5f * (rows - 1)) * pitch);
        for (int t = 0; t < high; t++) {
            seed = seed * 1103515245u + 12345u;
            const float off = (((seed >> 12) & 63u) / 63.0f - 0.5f) * 0.10f;
            props::add(B, spatialCell(x, z), ((seed >> 20) & 1u) ? "own_container" : "own_container_b", base + Vec3(0, 2.6f * t, 0) + along * off,
                       turn(((seed >> 22) & 1u) ? along : -along), {1, 1, 1}, LOD_OBSTACLE, kBox[(seed >> 24) % 8u]);
        }
        const Vec3 h = along * 6.0f + side * 1.25f;
        ctx.addSolid({base - Vec3(h.x, 0, h.z), base + Vec3(h.x, 2.6f * high, h.z), SURF_METAL});
    }
    const Vec3 h = along * 6.35f + side * (0.5f * rows * pitch + 0.25f);
    frame(B, x - h.x, z - h.z, x + h.x, z + h.z, WHARF + 0.014f, 0.12f, kPaintYellow);
    word(B, bay, Vec3(x, WHARF + 0.016f, z) - along * 7.3f, side, 1.5f, {1.0f, 0.80f, 0.34f});
}

// Crane rail set into the ground between two dark joints
void craneRail(ParkBatcher& B, const Vec3& a, const Vec3& b) {
    strip(B, MAT_ASPHALT, a + Vec3(0, 0.006f, 0), b + Vec3(0, 0.006f, 0), 0.22f, {0.42f, 0.42f, 0.43f});
    strip(B, MAT_METAL_CHROME, a + Vec3(0, 0.013f, 0), b + Vec3(0, 0.013f, 0), 0.075f, {0.82f, 0.78f, 0.74f});
    const Vec3 d = (b - a).normalized(), s(-d.z * 0.42f, 0.012f, d.x * 0.42f);
    dashes(B, a + s, b + s, 0.10f, 1.0f, 1.0f, kPaintYellow);
    dashes(B, a + Vec3(-s.x, s.y, -s.z), b + Vec3(-s.x, s.y, -s.z), 0.10f, 1.0f, 1.0f, kPaintYellow);
}

// Nothing solid, no ramp, no grind edge and no spot's run-up inside the rectangle
bool isFree(const WorldBuildContext& ctx, float x0, float z0, float x1, float z1, float y) {
    for (const SolidBox& s : ctx.world.solids())
        if (s.mx.y > y + 0.05f && s.mn.y < y + 2.5f && s.mx.x > x0 && s.mn.x < x1 && s.mx.z > z0 && s.mn.z < z1) return false;
    for (const auto& f : ctx.fields) if (f.x1 > x0 && f.x0 < x1 && f.z1 > z0 && f.z0 < z1) return false;
    for (const auto& e : ctx.world.edges())
        if (std::max(e.a.x, e.b.x) > x0 && std::min(e.a.x, e.b.x) < x1 && std::max(e.a.z, e.b.z) > z0 && std::min(e.a.z, e.b.z) < z1) return false;
    for (const auto& s : ctx.world.streetSpots()) if (s.pos.x > x0 - 9.0f && s.pos.x < x1 + 9.0f && s.pos.z > z0 - 5.0f && s.pos.z < z1 + 5.0f) return false;
    return true;
}

// Rope with some slack
void rope(ParkBatcher& B, const Vec3& a, const Vec3& b, float sag, float r = 0.035f) {
    MeshBuilder& m = B.getAt(a.x, a.z, MAT_TRIM, true, LOD_OBSTACLE);
    m.setColor({0.72f, 0.63f, 0.46f}, 1.0f);
    Vec3 prev = a;
    for (int i = 1; i <= 7; i++) {
        const float t = i / 7.0f;
        const Vec3 p = a.lerp(b, t) - Vec3(0, sag * 4.0f * t * (1.0f - t), 0);
        m.cylinder(prev, p, r, 5, false);
        prev = p;
    }
}
}

void dressHarbor(WorldBuildContext& ctx) {
    ParkBatcher& B = ctx.batcher;
    const float sea = ctx.world.oceanY();
    const Vec3 X(1, 0, 0), Z(0, 0, 1);

    // ---- The coaster at the west quay, bow out to sea ----
    {
        const Vec3 at(187.0f, sea, 168.0f);
        const float yaw = turn(Z);
        const int cell = spatialCell(at.x, at.z);
        auto on = [&](float x, float y, float z) { return at + Vec3(-z, y, x); };       // ship's own axes
        props::add(B, cell, "own_ship", at, yaw, {1, 1, 1}, LOD_MACRO);
        props::add(B, cell, "own_house", on(-34.0f, 4.25f, 0.0f), yaw, {1, 1, 1}, LOD_MACRO);
        unsigned s = 90210u;
        for (int h = 0; h < 3; h++) for (int r = 0; r < 4; r++) for (int t = 0; t < 2; t++) {
            s = s * 1103515245u + 12345u;
            if (t == 1 && ((s >> 16) % 5u) == 0u) continue;
            props::add(B, cell, ((s >> 20) & 1u) ? "own_container" : "own_container_b", on(-18.0f + 18.0f * h, 5.97f + 2.6f * t, -3.78f + 2.52f * r), ((s >> 21) & 1u) ? yaw : yaw + PI, {1, 1, 1}, LOD_OBSTACLE, kBox[(s >> 24) % 8u]);
        }
        ctx.addSolid({{at.x - 7.1f, -3.0f, at.z - 46.0f}, {at.x + 7.1f, 4.4f, at.z + 40.0f}, SURF_METAL});
        ctx.addSolid({{at.x - 6.3f, 4.0f, at.z - 39.0f}, {at.x + 6.3f, 16.0f, at.z - 29.0f}, SURF_METAL});
        ctx.world.addBasin({at.x - 8.0f, at.z - 48.0f, at.x + 8.0f, at.z + 48.0f});     // no strollers on deck
        // Lines: head and stern out, springs back
        const float qx = 197.8f, qy = WHARF + 0.52f;
        rope(B, on(38.5f, 6.9f, -4.0f), {qx, qy, 208.0f + 6.0f}, 0.5f);
        rope(B, on(30.0f, 6.3f, -6.3f), {qx, qy, 186.0f}, 0.35f);
        rope(B, on(-44.0f, 5.5f, -5.6f), {qx, qy, 118.0f}, 0.45f);
        rope(B, on(-38.0f, 5.4f, -6.2f), {qx, qy, 142.0f}, 0.35f);
        for (float z : {118.0f, 214.0f}) {
            props::add(B, spatialCell(qx, z), "own_poller", {qx, WHARF, z}, 0.0f);
            ctx.addSolid({{qx - 0.26f, WHARF, z - 0.26f}, {qx + 0.26f, WHARF + 0.6f, z + 0.26f}, SURF_METAL});
        }
        MeshBuilder& rub = B.get(cell, MAT_ASPHALT, true, LOD_OBSTACLE);
        for (float z = 130.0f; z < 206.0f; z += 15.0f) {
            rub.setColor({0.20f, 0.20f, 0.21f}, 1.0f);
            rub.cylinder({195.1f, sea + 0.5f, z - 1.1f}, {195.1f, sea + 0.5f, z + 1.1f}, 0.72f, 14, true);
        }
    }
    // The tug lies at the south quay
    {
        const Vec3 at(246.0f, sea, 228.1f);
        props::add(B, spatialCell(at.x, at.z), "own_tug", at, turn(-X), {1, 1, 1}, LOD_OBSTACLE);
        ctx.addSolid({{at.x - 8.2f, -2.0f, at.z - 2.7f}, {at.x + 8.2f, 1.0f, at.z + 2.7f}, SURF_METAL});
        ctx.world.addBasin({at.x - 9.0f, at.z - 3.0f, at.x + 9.0f, at.z + 3.0f});
        rope(B, {at.x - 7.4f, sea + 2.5f, at.z - 0.8f}, {228.0f, WHARF + 0.5f, 222.2f}, 0.3f);
        rope(B, {at.x + 6.6f, sea + 1.6f, at.z - 1.8f}, {252.0f, WHARF + 0.5f, 222.2f}, 0.2f);
    }
    const Vec3 buoys[5] = {{160, 0, 214}, {128, 0, 168}, {70, 0, 186}, {-52, 0, 178}, {250, 0, 268}};
    for (const Vec3& p : buoys) props::add(B, spatialCell(p.x, p.z), "own_buoy", {p.x, sea - 0.05f, p.z}, p.x, {1, 1, 1}, LOD_OBSTACLE);

    // ---- Yard: stacks where nobody rides ----
    stack(ctx, 371.0f, 110.7f, true, 3, 3, 11u, "A1");
    stack(ctx, 372.0f, 66.3f, true, 1, 2, 12u, "A2");
    stack(ctx, 202.3f, 165.0f, false, 2, 3, 13u, "B1");
    stack(ctx, 202.3f, 202.0f, false, 2, 3, 14u, "B2");
    stack(ctx, 234.4f, 113.5f, false, 1, 2, 15u, "C1");
    stack(ctx, 248.6f, 180.0f, false, 1, 2, 16u, "C2");
    stack(ctx, 263.5f, 212.0f, true, 2, 2, 20u, "C4");
    stack(ctx, 368.0f, 166.0f, true, 2, 3, 17u, "D1");
    stack(ctx, 376.0f, 219.4f, true, 1, 3, 18u, "D2");
    stack(ctx, 362.6f, 219.4f, true, 1, 2, 19u, "D3");

    // Empty bays waiting for the next ship
    const float y = WHARF + 0.014f;
    const char* const kBays[6] = {"A3", "A4", "B3", "C3", "D4", "D5"};
    const float bays[6][4] = {{324.5f, 105.0f, 337.2f, 113.4f}, {352.0f, 96.0f, 364.5f, 101.6f}, {209.4f, 157.0f, 214.8f, 171.0f}, {230.6f, 170.0f, 236.2f, 184.0f}, {327.0f, 114.6f, 333.0f, 125.0f}, {346.0f, 188.0f, 350.6f, 200.0f}};
    for (int i = 0; i < 6; i++) {
        const float* b = bays[i];
        const float w = b[2] - b[0], h = b[3] - b[1];
        frame(B, b[0], b[1], b[2], b[3], y, 0.12f, kPaintYellow);
        const bool alongX = w > h;
        const int rows = std::max(1, (int)std::lround((alongX ? h : w) / 2.8f));
        for (int r = 1; r < rows; r++) {
            const float t = (float)r / rows;
            if (alongX) strip(B, MAT_ROAD_PAINT, {b[0], y, b[1] + h * t}, {b[2], y, b[1] + h * t}, 0.10f, kPaintYellow);
            else strip(B, MAT_ROAD_PAINT, {b[0] + w * t, y, b[1]}, {b[0] + w * t, y, b[3]}, 0.10f, kPaintYellow);
        }
        word(B, kBays[i], {0.5f * (b[0] + b[2]), y + 0.004f, 0.5f * (b[1] + b[3])}, alongX ? Z : X, 1.7f, {1.0f, 0.80f, 0.34f});
    }
    hatch(B, 345.6f, 132.0f, 350.6f, 142.5f, y);
    hatch(B, 345.6f, 176.0f, 350.6f, 186.0f, y);
    hatch(B, 212.6f, 122.0f, 216.0f, 128.0f, y);

    // Rails the cranes run on, along the whole line
    craneRail(B, {217.5f, WHARF, 114.0f}, {217.5f, WHARF, 206.0f});
    craneRail(B, {229.3f, WHARF, 114.0f}, {229.3f, WHARF, 206.0f});
    craneRail(B, {256.0f, WHARF, 86.0f}, {336.0f, WHARF, 86.0f});
    craneRail(B, {256.0f, WHARF, 98.0f}, {336.0f, WHARF, 98.0f});

    // Harbour Avenue: lane lines, arrows, crossings
    const float ry = WHARF + 0.012f;
    strip(B, MAT_ROAD_PAINT, {196.5f, ry, 80.35f}, {356.0f, ry, 80.35f}, 0.14f, kPaintWhite);
    strip(B, MAT_ROAD_PAINT, {196.5f, ry, 93.65f}, {356.0f, ry, 93.65f}, 0.14f, kPaintWhite);
    dashes(B, {213.0f, ry, 87.0f}, {354.0f, ry, 87.0f}, 0.14f, 3.0f, 4.5f, kPaintWhite);
    strip(B, MAT_ROAD_PAINT, {207.2f, ry, 80.6f}, {207.2f, ry, 86.8f}, 0.45f, kPaintWhite);
    for (float x : {216.0f, 254.0f, 312.0f, 344.0f}) { sign(B, '^', {x, ry + 0.003f, 90.3f}, X, 2.6f); sign(B, '^', {x + 6.0f, ry + 0.003f, 83.7f}, -X, 2.6f); }
    word(B, "10", {221.5f, ry + 0.003f, 90.3f}, X, 2.2f);
    world_props::addCrosswalk(ctx, {209.6f, WHARF - 0.006f, 87.0f}, 0.0f, 0.0f, 0.0f);

    // Trucks, forks, what stands about
    auto fork = [&](const Vec3& p, const Vec3& d, bool loaded) {
        const int cell = spatialCell(p.x, p.z);
        props::add(B, cell, "own_forklift", p, turn(d), {1, 1, 1}, LOD_OBSTACLE);
        if (loaded) props::add(B, cell, "own_pallet", p + d * 1.72f + Vec3(0, 0.05f, 0), turn(Vec3(-d.z, 0, d.x)), {1, 1, 1}, LOD_OBSTACLE);
        const Vec3 h(std::fabs(d.x) * 1.4f + std::fabs(d.z) * 0.58f, 0, std::fabs(d.z) * 1.4f + std::fabs(d.x) * 0.58f);
        ctx.addSolid({p - h, p + Vec3(h.x, 2.1f, h.z), SURF_METAL});
    };
    fork({213.4f, WHARF, 131.2f}, Vec3(0.94f, 0, 0.34f).normalized(), true);
    fork({377.6f, WHARF, 127.6f}, Vec3(-1, 0, 0), false);
    fork({349.0f, WHARF, 160.0f}, Vec3(0, 0, 1), true);
}

void dressPromenade(WorldBuildContext& ctx) {
    ParkBatcher& B = ctx.batcher;
    const float sea = ctx.world.oceanY();
    const Vec3 X(1, 0, 0), Z(0, 0, 1);

    // ---- Marina west of the pier: one long pontoon with fingers, a gangway from the promenade ----
    {
        const float x0 = -166.0f, x1 = -48.0f, z0 = 124.0f, z1 = 126.4f, top = -0.13f;
        auto deck = [&](float ax, float az, float bx, float bz, bool alongX) {
            const float len = alongX ? bx - ax : bz - az;
            const int n = std::max(1, (int)std::ceil(len / 24.0f));
            for (int i = 0; i < n; i++) {
                const float s0 = (float)i / n, s1 = (float)(i + 1) / n;
                const Vec3 a(alongX ? lerpf(ax, bx, s0) : ax, 0, alongX ? az : lerpf(az, bz, s0)), b(alongX ? lerpf(ax, bx, s1) : bx, 0, alongX ? bz : lerpf(az, bz, s1));
                const float mx = 0.5f * (a.x + b.x), mz = 0.5f * (a.z + b.z);
                MeshBuilder& wood = B.getAt(mx, mz, MAT_PIER_WOOD, true, LOD_OBSTACLE);
                wood.setColor({1.02f, 0.98f, 0.92f}, 1.0f);
                wood.boxMinMax({a.x, top - 0.07f, a.z}, {b.x, top, b.z}, false, 0.8f);
                MeshBuilder& flt = B.getAt(mx, mz, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);
                flt.setColor({0.72f, 0.72f, 0.70f}, 1.0f);
                flt.boxMinMax({a.x + 0.06f, sea - 0.45f, a.z + 0.06f}, {b.x - 0.06f, top - 0.07f, b.z - 0.06f}, false, 0.7f);
            }
            ctx.addSolid({{ax, sea - 0.4f, az}, {bx, top, bz}, SURF_WOOD});
        };
        deck(x0, z0, x1, z1, true);
        // Rubbing strips take a grind over the water
        for (float z : {z0, z1}) {
            strip(B, MAT_METAL_CHROME, {x0, top + 0.004f, z == z0 ? z + 0.05f : z - 0.05f}, {x1, top + 0.004f, z == z0 ? z + 0.05f : z - 0.05f}, 0.10f, {0.92f, 0.94f, 0.96f});
            ctx.addEdge({{x0 + 0.2f, top + 0.012f, z}, {x1 - 0.2f, top + 0.012f, z}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        }
        unsigned s = 5150u;
        const Vec3 hulls[5] = {{1, 1, 1}, {0.92f, 0.98f, 1.04f}, {1.05f, 1.0f, 0.90f}, {0.86f, 0.90f, 0.95f}, {1.02f, 0.96f, 0.94f}};
        for (int k = 0; k < 12; k++) {
            const float fx = -160.0f + 9.5f * k;
            deck(fx - 0.45f, z1, fx + 0.45f, 134.6f, false);
            MeshBuilder& pile = B.getAt(fx, 134.0f, MAT_METAL_STEEL, true, LOD_OBSTACLE);
            for (const Vec3& p : {Vec3(fx, 0, 134.9f), Vec3(fx + 4.7f, 0, z0 - 0.22f)}) {
                if (p.x > -92.5f && p.x < -85.5f && p.z < z1) continue;      // the gangway lands here
                pile.setColor({0.62f, 0.60f, 0.56f}, 1.0f);
                pile.cylinder({p.x, sea - 1.5f, p.z}, {p.x, 1.55f, p.z}, 0.16f, 10, false);
                pile.setColor({1.7f, 1.7f, 1.65f}, 1.0f);
                pile.cone({p.x, 1.55f, p.z}, {p.x, 1.80f, p.z}, 0.19f, 10, true);
                ctx.addSolid({{p.x - 0.14f, sea, p.z - 0.14f}, {p.x + 0.14f, 1.6f, p.z + 0.14f}, SURF_METAL});
            }
            for (int side = 0; side < 2; side++) {
                s = s * 1103515245u + 12345u;
                const unsigned r = s >> 16;
                if (k == 11 && side == 1) continue;
                if (r % 7u == 0u) continue;                     // berth is empty, somebody is out sailing
                const float bx = fx + (side ? 6.95f : 2.55f);
                const bool motor = r % 3u == 0u;
                const Vec3 at(bx, sea, motor ? 131.3f : 132.7f);
                props::add(B, spatialCell(at.x, at.z), motor ? "own_cruiser" : "own_yacht", at, turn(-Z) + (((s >> 8) & 15u) / 15.0f - 0.5f) * 0.05f, {1, 1, 1}, LOD_OBSTACLE, hulls[(s >> 24) % 5u]);
                ctx.addSolid({{bx - 1.3f, sea - 1.0f, at.z - (motor ? 3.4f : 4.6f)}, {bx + 1.3f, sea + 1.2f, at.z + (motor ? 3.6f : 5.0f)}, SURF_METAL});
                for (float q : {-1.0f, 1.0f}) rope(B, {bx + q * 0.55f, sea + 1.15f, z1 + 1.0f}, {bx + q * 1.3f, top + 0.04f, z1 - 0.12f}, 0.08f, 0.014f);
            }
        }
        ctx.world.addBasin({x0 - 2.0f, z1 - 0.2f, x1 + 4.0f, 142.0f});      // boats and fingers
        // Gangway
        const float gx0 = -90.5f, gx1 = -87.3f, gz0 = 115.4f, y0 = 0.08f;
        const int cell = spatialCell(gx0, gz0);
        MeshBuilder& wood = B.get(cell, MAT_PIER_WOOD, true, LOD_OBSTACLE);
        MeshBuilder& steel = B.get(cell, MAT_METAL_STEEL, true, LOD_OBSTACLE);
        MeshBuilder& chrome = B.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);
        const Vec3 slope = Vec3(0, top - y0, z0 - gz0), dir = slope.normalized(), up = X.cross(dir).y < 0 ? -X.cross(dir) : X.cross(dir);
        const Vec3 mid(0.5f * (gx0 + gx1), 0.5f * (y0 + top), 0.5f * (gz0 + z0));
        wood.setColor({1.0f, 0.97f, 0.92f}, 1.0f);
        wood.orientedBox(mid - up * 0.05f, X, up, dir, {1.6f, 0.05f, 0.5f * slope.len() + 0.05f}, true, 0.8f);
        steel.setColor({0.62f, 0.64f, 0.66f}, 1.0f);
        for (float gx : {gx0 + 0.05f, gx1 - 0.05f}) {
            steel.orientedBox({gx, mid.y - 0.12f, mid.z}, X, up, dir, {0.05f, 0.12f, 0.5f * slope.len()}, true, 0.8f);
            const Vec3 a(gx, y0 + 0.92f, gz0 + 0.4f), b(gx, top + 0.92f, z0 - 0.3f);
            chrome.setColor({0.95f, 0.96f, 0.98f}, 1.0f);
            chrome.tubeRail(a, b, 0.032f, y0, top, 4, 10, true, true);
            ctx.addEdge({a + Vec3(0, 0.035f, 0), b + Vec3(0, 0.035f, 0), {0, 1, 0}, EDGE_RAIL, -1, -1});
        }
        ctx.addHF(gx0, gz0, gx1, z0 + 0.02f, HF_LINEAR_Z, y0, top, 0.0f, SURF_WOOD, false);
    }

    // ---- Paving: a cycle lane along the water, bands of small pavers across the walk ----
    {
        const float y = 0.010f, z0 = 109.95f, z1 = 111.75f;
        const float runs[2][2] = {{-66.0f, -29.0f}, {13.0f, 186.0f}};
        for (const auto& r : runs) {
            strip(B, MAT_ASPHALT, {r[0], y, 0.5f * (z0 + z1)}, {r[1], y, 0.5f * (z0 + z1)}, z1 - z0, {0.62f, 1.02f, 1.00f}, LOD_MACRO);
            for (float z : {z0 + 0.06f, z1 - 0.06f}) strip(B, MAT_ROAD_PAINT, {r[0], y + 0.004f, z}, {r[1], y + 0.004f, z}, 0.10f, kPaintWhite);
            dashes(B, {r[0] + 2.0f, y + 0.004f, 0.5f * (z0 + z1)}, {r[1] - 2.0f, y + 0.004f, 0.5f * (z0 + z1)}, 0.08f, 1.2f, 2.4f, kPaintWhite);
            for (float x = r[0] + 7.0f; x < r[1] - 4.0f; x += 26.0f) { sign(B, '^', {x, y + 0.006f, z0 + 0.48f}, -X, 0.75f); sign(B, '^', {x + 3.0f, y + 0.006f, z1 - 0.48f}, X, 0.75f); }
        }
        int k = 0;
        for (float x = -64.0f; x < 184.0f; x += 9.0f, k++) {
            if (x > -31.0f && x < 15.0f) continue;                  // stairs and mouth of the pier
            if (x > 26.0f && x < 73.0f) continue;                   // amphitheatre
            strip(B, MAT_PAVERS, {x, 0.007f, 95.4f}, {x, 0.007f, z0 - 0.02f}, k % 3 == 0 ? 1.5f : 0.6f, k % 3 == 0 ? Vec3(0.92f, 0.80f, 0.74f) : Vec3(0.66f, 0.66f, 0.68f), LOD_MACRO);
        }
        for (float z : {95.2f, 109.75f}) for (const auto& r : runs) {
            const float a = z < 100.0f ? r[0] : r[0], b = r[1];
            for (float x = a; x < b - 0.1f; x += 12.0f) {
                const float e = std::min(x + 12.0f, b);
                if (z < 100.0f && e > 26.0f && x < 73.0f) continue;
                strip(B, MAT_PAVERS, {x, 0.0085f, z}, {e, 0.0085f, z}, 0.36f, {0.66f, 0.66f, 0.68f}, LOD_MACRO);
            }
        }
    }

    // ---- Kiosks with a few tables ----
    auto kiosk = [&](const Vec3& p, const Vec3& d, const Vec3& tint) {
        props::add(B, spatialCell(p.x, p.z), "own_kiosk", p, turn(Vec3(d.z, 0, -d.x)), {1, 1, 1}, LOD_OBSTACLE, tint);     // the hatch is on its right side
        const Vec3 h(std::fabs(d.z) * 1.75f + std::fabs(d.x) * 1.25f, 0, std::fabs(d.x) * 1.75f + std::fabs(d.z) * 1.25f);
        ctx.addSolid({p - h, p + Vec3(h.x, 2.8f, h.z), SURF_WOOD});
        world_props::addTrashBin(ctx, p + Vec3(d.z, 0, -d.x) * 2.6f + d * 0.6f, 0.0f);
    };
    kiosk({-63.0f, 0.0f, 103.2f}, Z, {1, 1, 1});
    kiosk({117.4f, 0.0f, 101.2f}, Z, {1.15f, 0.92f, 0.80f});
    world_props::addCafeUmbrella(ctx, {-59.0f, 0.0f, 106.6f}, 0.3f, {0.88f, 0.30f, 0.22f});
    world_props::addCafeUmbrella(ctx, {-66.6f, 0.0f, 106.4f}, -0.2f, {0.88f, 0.30f, 0.22f});
    world_props::addCafeUmbrella(ctx, {113.0f, 0.0f, 98.6f}, 0.2f, {0.16f, 0.60f, 0.62f});
    world_props::addCafeUmbrella(ctx, {121.8f, 0.0f, 98.8f}, -0.3f, {0.16f, 0.60f, 0.62f});

    // ---- Raised beds of cast concrete, waxed along both sides ----
    {
        float last = -1.0e9f;
        int n = 0;
        for (float x = -61.0f; x < 176.0f; x += 1.0f) for (float z : {106.4f, 98.6f, 101.4f}) {
            const float hx = 3.2f, hz = 0.85f, top = 0.46f;
            if (x - last < 17.0f || !isFree(ctx, x - hx - 5.5f, z - hz - 1.5f, x + hx + 5.5f, z + hz + 1.5f, 0.0f)) continue;
            ctx.addCopingLedge(x - hx, z - hz, x + hx, z + hz, 0.0f, top, MAT_ARCH_CONCRETE, true, EDGE_LEDGE, LOD_OBSTACLE);
            const int cell = spatialCell(x, z);
            MeshBuilder& soil = B.get(cell, MAT_GRASS, false, LOD_OBSTACLE);
            soil.setColor({0.62f, 0.60f, 0.52f}, 1.0f);
            soil.quad({x - hx + 0.28f, top + 0.012f, z - hz + 0.28f}, {x + hx - 0.28f, top + 0.012f, z - hz + 0.28f}, {x + hx - 0.28f, top + 0.012f, z + hz - 0.28f}, {x - hx + 0.28f, top + 0.012f, z + hz - 0.28f}, {0, 1, 0});
            for (int i = 0; i < 7; i++) {
                const float q = 0.5f + 0.5f * std::sin(x * 1.7f + i * 2.3f);
                const Vec3 p(x - hx + 0.75f + i * (2.0f * hx - 1.5f) / 6.0f, top - 0.02f, z + 0.10f * std::sin(i * 1.9f));
                trees::add(B, cell, (i + n) % 3 == 1 ? trees::GRASS : trees::SHRUB, p, i * 1.3f + x, Vec3(1, 1, 1) * (0.42f + 0.20f * q), i % 3 == 2 ? Vec3(1.25f, 1.05f, 0.78f) : Vec3(0.95f, 1.08f, 0.88f));
            }
            last = x;
            n++;
        }
    }

    // ---- Beach: loungers by the parasols, towels, boards ----
    const Vec3 spots[6] = {{38.0f, 0, 119.5f}, {64.0f, 0, 118.8f}, {79.0f, 0, 120.2f}, {106.5f, 0, 119.2f}, {116.5f, 0, 120.4f}, {146.5f, 0, 119.4f}};
    const Vec3 cloth[4] = {{1.0f, 0.98f, 0.94f}, {0.50f, 0.78f, 0.90f}, {1.05f, 0.62f, 0.46f}, {0.98f, 0.86f, 0.52f}};
    for (int i = 0; i < 6; i++) for (float q : {-1.0f, 1.0f}) {
        const Vec3 p = spots[i] + Vec3(q * 0.95f, 0.03f, 0.35f + 0.1f * q);
        props::add(B, spatialCell(p.x, p.z), "own_lounger", p, turn(Vec3(0.10f * q, 0, 1).normalized()), {1, 1, 1}, LOD_DETAIL, cloth[(i + (q > 0)) % 4]);
        ctx.addSolid({{p.x - 0.32f, 0.0f, p.z - 0.95f}, {p.x + 0.32f, 0.36f, p.z + 0.85f}, SURF_WOOD});
    }
    unsigned s = 777u;
    for (int i = 0; i < 16; i++) {
        s = s * 1103515245u + 12345u;
        const float x = 32.0f + 7.6f * i + ((s >> 16) & 31u) * 0.12f, z = 117.6f + ((s >> 21) & 31u) * 0.13f, a = ((s >> 26) / 63.0f - 0.5f) * 0.9f;
        if (x > 90.0f && x < 102.5f) continue;
        bool clear = true;
        for (const Vec3& p : spots) if (std::fabs(p.x - x) < 2.6f) clear = false;
        if (!clear) continue;
        MeshBuilder& t = B.getAt(x, z, (i & 1) ? MAT_AWNING : MAT_STUCCO, false, LOD_DETAIL);
        const Vec3 u(std::cos(a), 0, std::sin(a)), v(-u.z, 0, u.x), c(x, 0.075f, z);
        t.setColor(cloth[i % 4] * ((i & 1) ? 1.0f : 0.8f), 1.0f);
        t.setUVScale(0.45f);
        t.quad(c - u * 0.45f - v * 0.9f, c + u * 0.45f - v * 0.9f, c + u * 0.45f + v * 0.9f, c - u * 0.45f + v * 0.9f, {0, 1, 0});
    }
    // Board rack beside the duckboard, two more stuck in the sand
    {
        const Vec3 tints[6] = {{1.0f, 1.0f, 0.98f}, {0.46f, 0.80f, 0.92f}, {1.0f, 0.80f, 0.36f}, {0.96f, 0.52f, 0.44f}, {0.62f, 0.90f, 0.72f}, {1.0f, 0.94f, 0.80f}};
        const int cell = spatialCell(103.0f, 117.4f);
        MeshBuilder& wood = B.get(cell, MAT_WOOD_SLAT, true, LOD_OBSTACLE);
        wood.setColor({0.92f, 0.80f, 0.64f}, 1.0f);
        for (float x : {101.2f, 104.9f}) wood.box({x, 0.62f, 117.35f}, {0.05f, 0.60f, 0.05f}, false, 0.8f);
        for (float h : {0.42f, 1.10f}) wood.box({103.05f, h, 117.35f}, {1.95f, 0.045f, 0.035f}, true, 0.8f);
        for (int i = 0; i < 6; i++) props::add(B, cell, "own_surfboard", {101.55f + 0.60f * i, 0.0f, 117.58f}, turn(Vec3(0, 0, 1)) + 0.05f * ((i * 7) % 3 - 1), {1, 0.94f + 0.03f * ((i * 5) % 4), 1}, LOD_OBSTACLE, tints[i]);
        ctx.addSolid({{101.1f, 0.0f, 117.2f}, {105.0f, 1.2f, 117.7f}, SURF_WOOD});
        props::add(B, spatialCell(58.0f, 121.0f), "own_surfboard", {58.0f, -0.25f, 121.4f}, 0.7f, {1, 1, 1}, LOD_OBSTACLE, tints[2]);
        props::add(B, spatialCell(134.0f, 121.0f), "own_surfboard", {138.0f, -0.25f, 121.0f}, 2.2f, {1, 1, 1}, LOD_OBSTACLE, tints[1]);
    }
}
