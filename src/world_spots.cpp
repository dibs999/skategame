// Street spots across the whole city. A set of hand-designed obstacles (twin quarters, funboxes,
// ledge lines, step-ups with stairs, wall banks ...) is laid out on every open area that has room
// for it and for the run-up. A 1 m occupancy raster built from the finished districts keeps roads,
// buildings, props, lawns, water, warp points and traffic lanes clear.
#include "world_internal.h"
#include "world_props.h"
#include "loose_props.h"
#include "prop_models.h"
#include "trees.h"
#include <memory>

namespace {

constexpr int GW = 800, GH = 640;

struct Raster {
    std::vector<uint8_t> solid = std::vector<uint8_t>((size_t)GW * GH, 0);
    std::vector<uint8_t> lawn = std::vector<uint8_t>((size_t)GW * GH, 0);
    std::vector<uint8_t> reserved = std::vector<uint8_t>((size_t)GW * GH, 0);
    std::vector<float> level = std::vector<float>((size_t)GW * GH, 0.0f);

    static int ix(float x) { return (int)std::floor(x + 400.0f); }
    static int iz(float z) { return (int)std::floor(z + 320.0f); }

    template <class F> static void cells(float x0, float z0, float x1, float z1, F f) {
        const int a = std::max(0, ix(x0)), b = std::min(GW - 1, ix(x1)), c = std::max(0, iz(z0)), d = std::min(GH - 1, iz(z1));
        for (int j = c; j <= d; j++) for (int i = a; i <= b; i++) f((size_t)j * GW + i);
    }
    void block(float x0, float z0, float x1, float z1) { cells(x0, z0, x1, z1, [&](size_t k) { solid[k] = 1; }); }

    bool free(float x0, float z0, float x1, float z1, float y, bool foot) const {
        if (x0 < -392 || x1 > 392 || z0 < -312 || z1 > 312) return false;
        bool ok = true;
        cells(x0, z0, x1, z1, [&](size_t k) {
            if (solid[k] || lawn[k] || std::fabs(level[k] - y) > 0.02f || (foot && reserved[k])) ok = false;
        });
        return ok;
    }
};

// Local frame: u runs along the line you skate, v across it. rot 0..3 = +X, +Z, -X, -Z.
struct Spot {
    WorldBuildContext& ctx;
    float cx, cz, y;
    int rot;
    MatId body, trim;       // main surface / accents
    Vec3 tint;
    SurfaceType surf;

    Vec2 w(float u, float v) const {
        switch (rot & 3) {
        case 0:  return {cx + u, cz + v};
        case 1:  return {cx - v, cz + u};
        case 2:  return {cx - u, cz - v};
        default: return {cx + v, cz - u};
        }
    }
    Vec3 p(float u, float v, float h) const { const Vec2 q = w(u, v); return {q.x, y + h, q.y}; }
    Vec3 dir() const { const Vec2 a = w(0, 0), b = w(1, 0); return {b.x - a.x, 0, b.y - a.y}; }
    void rect(float u0, float v0, float u1, float v1, float& x0, float& z0, float& x1, float& z1) const {
        const Vec2 a = w(u0, v0), b = w(u1, v1);
        x0 = std::min(a.x, b.x); x1 = std::max(a.x, b.x); z0 = std::min(a.y, b.y); z1 = std::max(a.y, b.y);
    }
    MeshBuilder& mesh(MatId m, float uv = 0.40f) const {
        auto& mb = ctx.batcher.getAt(cx, cz, m, true, LOD_OBSTACLE);
        mb.setColor(m == body ? tint : Vec3(0.96f, 0.95f, 0.93f), 1.0f);
        mb.setUVScale(uv);
        return mb;
    }

    void box(float u0, float u1, float v0, float v1, float h0, float h1, MatId m, bool edges, EdgeType et = EDGE_LEDGE) const {
        float x0, z0, x1, z1;
        rect(u0, v0, u1, v1, x0, z0, x1, z1);
        mesh(m).bevelBoxMinMax({x0, y + h0, z0}, {x1, y + h1, z1}, 0.022f, false, 0.72f);
        ctx.addSolid({{x0, y + h0, z0}, {x1, y + h1, z1}, surf});
        if (!edges) return;
        ctx.addLedgeBoxEdges(x0, z0, x1, z1, y + h1 + 0.01f, et);
        auto& c = mesh(MAT_METAL_CHROME, 1.0f);
        const float t = 0.024f, top = y + h1;
        c.boxMinMax({x0 - 0.003f, top - 0.022f, z0 - 0.003f}, {x1 + 0.003f, top + 0.005f, z0 + t}, false, 0.95f);
        c.boxMinMax({x0 - 0.003f, top - 0.022f, z1 - t}, {x1 + 0.003f, top + 0.005f, z1 + 0.003f}, false, 0.95f);
        c.boxMinMax({x0 - 0.003f, top - 0.022f, z0}, {x0 + t, top + 0.005f, z1}, false, 0.95f);
        c.boxMinMax({x1 - t, top - 0.022f, z0}, {x1 + 0.003f, top + 0.005f, z1}, false, 0.95f);
    }
    // Straight bank between two heights
    void bank(float u0, float u1, float v0, float v1, float h0, float h1, MatId m) const {
        const bool upward = h1 > h0;
        const float lo = std::min(h0, h1), hi = std::max(h0, h1), vm = 0.5f * (v0 + v1);
        const Vec3 d = dir() * (upward ? 1.0f : -1.0f);
        auto& mb = mesh(m);
        mb.bank(p(upward ? u0 : u1, vm, lo), d, v1 - v0, u1 - u0, hi - lo, true, false);
        float x0, z0, x1, z1;
        rect(u0, v0, u1, v1, x0, z0, x1, z1);
        if (lo > 0.01f) mb.boxMinMax({x0, y, z0}, {x1, y + lo, z1}, false, 0.72f);
        const bool alongX = !(rot & 1), flip = rot >= 2;
        ctx.addHF(x0, z0, x1, z1, alongX ? HF_LINEAR_X : HF_LINEAR_Z, y + (flip ? h1 : h0), y + (flip ? h0 : h1), 0.0f, surf, false);
    }
    // Quarterpipe rising towards +u (sgn > 0) or -u, foot at u, with platform and coping
    void quarter(float u, int sgn, float v0, float v1, float run, float h, float deck) const {
        const float k = 0.968f, vm = 0.5f * (v0 + v1), lip = u + sgn * run;
        const Vec3 d = dir() * (float)sgn;
        mesh(body, 0.36f).quarterPipe(p(u, vm, 0), d, v1 - v0, run, h, 16, k, deck, true, true);
        float x0, z0, x1, z1;
        rect(std::min(u, lip), v0, std::max(u, lip), v1, x0, z0, x1, z1);
        const HFKind kinds[4] = {HF_QP_POS_X, HF_QP_POS_Z, HF_QP_NEG_X, HF_QP_NEG_Z};
        ctx.addHF(x0, z0, x1, z1, kinds[(rot + (sgn > 0 ? 0 : 2)) & 3], y, h, k, surf, true);
        rect(std::min(lip, lip + sgn * deck), v0, std::max(lip, lip + sgn * deck), v1, x0, z0, x1, z1);
        ctx.addSolid({{x0, y, z0}, {x1, y + h, z1}, surf});
        const Vec3 a = p(lip, v0, h + 0.04f), b = p(lip, v1, h + 0.04f);
        mesh(MAT_METAL_CHROME, 1.0f).cylinder(a, b, 0.045f, 10, true);
        ctx.addEdge({a + Vec3(0, 0.01f, 0), b + Vec3(0, 0.01f, 0), Vec3(-d.x * 0.38f, 0.92f, -d.z * 0.38f), EDGE_COPING, -1, -1});
        ctx.addDeckRail(p(lip + sgn * (deck - 0.12f), v0 + 0.12f, h), p(lip + sgn * (deck - 0.12f), v1 - 0.12f, h), 1.05f, false, LOD_OBSTACLE);
    }
    void rail(std::vector<Vec3> uvh, float foot = 0.0f) const {
        auto& c = mesh(trim == MAT_CURB_YELLOW ? MAT_CURB_YELLOW : MAT_METAL_CHROME, 1.0f);
        std::vector<Vec3> pts;
        for (const Vec3& q : uvh) pts.push_back(p(q.x, q.y, q.z));
        for (size_t i = 0; i + 1 < pts.size(); i++) c.cylinder(pts[i], pts[i + 1], 0.034f, 10, true);
        for (size_t i = 0; i < pts.size(); i++) {
            c.sphere(pts[i], 0.036f, 10, 6);
            c.cylinder({pts[i].x, y + foot, pts[i].z}, pts[i], 0.028f, 8, false);
        }
        for (Vec3& q : pts) q.y += 0.036f;
        ctx.addEdgeChain(pts, {0, 1, 0}, EDGE_RAIL, false);
    }
    void gap(float u0, float u1, float v0, float v1, float h0, float h1, const char* name, int pts) const {
        float x0, z0, x1, z1;
        rect(u0, v0, u1, v1, x0, z0, x1, z1);
        ctx.addGap({{x0, y + h0, z0}, {x1, y + h1, z1}, name, pts});
    }
};

// ---- The obstacles ----

struct Design {
    const char* name;
    float halfU, halfV;     // footprint
    float runUp;            // free rolling room before and after
    void (*build)(const Spot&, LotRng&, int serial);
    int most;               // how many of them the city gets at most
};

const char* const kGapNames[] = {"SALT GAP", "DOUBLE SHIFT", "LUNCH BREAK", "NIGHT BUS", "LOW TIDE", "BACK DOOR", "SEVEN BRIDGES",
    "COLD COFFEE", "WET PAINT", "NO PARKING", "LAST ROUND", "SHORT CUT", "OLD TOWN HOP", "LOADING ZONE", "FERRY LINE", "ROUGH EDGE",
    "SIDE STREET", "PAYDAY", "TOLL BOOTH", "BRICK DROP", "NORTH WIND", "HARD SHOULDER", "SCAFFOLD", "GRAVEL PIT", "LONG WAY ROUND",
    "FOG HORN", "LOOSE CHANGE", "CORNER SHOP", "TWO STOREYS", "SPARE KEY"};
const char* gapName(int i) { return kGapNames[(size_t)i % (sizeof(kGapNames) / sizeof(kGapNames[0]))]; }

void twinQuarters(const Spot& s, LotRng& r, int) {
    const float h = r.r(1.7f, 2.3f), run = h * 1.28f;
    s.quarter(13.0f - run, +1, -5.5f, 5.5f, run, h, 2.6f);
    s.quarter(-13.0f + run, -1, -5.5f, 5.5f, run, h, 2.6f);
    s.box(-2.8f, 2.8f, -3.9f, -1.3f, 0.0f, 0.32f, s.trim == MAT_METAL_CHROME ? MAT_MARBLE_PLAZA : s.trim, true);
    s.rail({{-3.0f, 2.2f, 0.48f}, {3.0f, 2.2f, 0.48f}});
}
void miniRamp(const Spot& s, LotRng& r, int) {
    const float h = r.r(1.25f, 1.6f), run = h * 1.35f;
    s.quarter(6.6f - run, +1, -4.0f, 4.0f, run, h, 1.8f);
    s.quarter(-6.6f + run, -1, -4.0f, 4.0f, run, h, 1.8f);
}
void singleQuarter(const Spot& s, LotRng& r, int) {
    const float h = r.r(1.9f, 2.7f), run = h * 1.25f;
    s.quarter(2.4f - run, +1, -5.0f, 5.0f, run, h, 2.4f);
}
void funbox(const Spot& s, LotRng& r, int serial) {
    const float h = r.r(0.75f, 1.05f), run = h * 3.0f, top = 2.6f;
    s.bank(-top - run, -top, -3.6f, 3.6f, 0.0f, h, s.body);
    s.box(-top, top, -3.6f, 3.6f, 0.0f, h, s.body, false);
    s.bank(top, top + run, -3.6f, 3.6f, h, 0.0f, s.body);
    // Hubba ledge along one side, kinked rail on the other
    s.box(-top, top, -3.6f, -2.8f, h, h + 0.36f, MAT_MARBLE_PLAZA, true);
    s.rail({{-top - run * 0.8f, 1.9f, 0.42f + h * 0.2f}, {-top, 1.9f, h + 0.42f}, {top, 1.9f, h + 0.42f}, {top + run * 0.8f, 1.9f, 0.42f + h * 0.2f}});
    s.gap(-top + 0.4f, top - 0.4f, -2.7f, 1.6f, h + 0.45f, h + 3.5f, gapName(serial), 350);
}
void ledgeLine(const Spot& s, LotRng& r, int) {
    const MatId m = r.f() < 0.5f ? MAT_MARBLE_PLAZA : s.body;
    s.box(-11.0f, -5.5f, -2.6f, -1.8f, 0.0f, 0.34f, m, true);
    s.box(-2.6f, 2.8f, 0.7f, 1.5f, 0.0f, 0.46f, m, true);
    s.box(5.4f, 11.0f, -2.4f, -1.6f, 0.0f, 0.58f, m, true);
    s.box(5.4f, 11.0f, 1.6f, 2.9f, 0.0f, 0.20f, MAT_CURB_YELLOW, true);
}
void railYard(const Spot& s, LotRng&, int) {
    s.rail({{-9.5f, -1.8f, 0.34f}, {-4.0f, -1.8f, 0.34f}});
    s.rail({{-2.8f, 0.8f, 0.55f}, {3.2f, 0.8f, 0.55f}});
    s.rail({{4.2f, -1.4f, 0.80f}, {6.2f, -1.4f, 0.80f}, {9.2f, -1.4f, 0.36f}});
    s.box(4.4f, 8.8f, 1.5f, 2.2f, 0.0f, 0.42f, MAT_CURB_RED, true);
}
void manualPads(const Spot& s, LotRng&, int) {
    s.box(-6.0f, 0.4f, -1.9f, 1.9f, 0.0f, 0.18f, s.body, true);
    s.box(0.4f, 6.0f, -1.3f, 1.3f, 0.0f, 0.36f, MAT_MARBLE_PLAZA, true);
}
void kickerGap(const Spot& s, LotRng& r, int serial) {
    const float h = r.r(0.65f, 0.85f);
    s.bank(-9.0f, -6.2f, -2.2f, 2.2f, 0.0f, h, s.body);
    // Something to clear, painted so you see it coming
    s.box(-2.6f, -2.0f, -2.2f, 2.2f, 0.0f, 0.62f, MAT_CURB_YELLOW, true);
    s.box(0.2f, 3.4f, -2.4f, 2.4f, 0.0f, h, s.body, false);
    s.bank(3.4f, 7.4f, -2.4f, 2.4f, h, 0.0f, s.body);
    s.gap(-5.6f, -0.2f, -2.0f, 2.0f, 0.7f, 4.0f, gapName(serial), 450);
}
void stepUp(const Spot& s, LotRng&, int serial) {
    // Bank up to a terrace, stairs with rail and hubba on the far side
    const float h = 0.90f;
    s.bank(-10.5f, -7.4f, -3.8f, 3.8f, 0.0f, h, s.body);
    s.box(-7.4f, 4.0f, -3.8f, 3.8f, 0.0f, h, s.body, false);
    s.box(-5.6f, 1.2f, -3.8f, -2.9f, h, h + 0.40f, MAT_MARBLE_PLAZA, true);
    for (int i = 0; i < 4; i++) s.box(4.0f + i * 0.46f, 4.46f + i * 0.46f, -2.6f, 3.8f, 0.0f, h - (i + 1) * 0.18f, MAT_ARCH_CONCRETE, false);
    s.box(4.0f, 4.46f, -3.8f, -2.6f, 0.0f, h + 0.34f, MAT_MARBLE_PLAZA, false);
    s.bank(4.46f, 7.0f, -3.8f, -2.6f, h + 0.34f, 0.34f, MAT_MARBLE_PLAZA);
    s.ctx.addEdgeChain({s.p(4.0f, -2.62f, h + 0.355f), s.p(4.46f, -2.62f, h + 0.355f), s.p(7.0f, -2.62f, 0.355f)}, {0, 1, 0}, EDGE_HUBBA, false);
    s.rail({{3.6f, 0.6f, h + 0.62f}, {4.1f, 0.6f, h + 0.62f}, {6.0f, 0.6f, 0.62f}, {6.5f, 0.6f, 0.62f}});
    s.gap(4.4f, 5.7f, -2.4f, 3.6f, 0.95f, 4.0f, gapName(serial), 500);
}
void wallBank(const Spot& s, LotRng& r, int) {
    // Steep bank running into a painted wall: wallrides, bank-to-fakies
    s.bank(-0.6f, 2.4f, -6.0f, 6.0f, 0.0f, 1.25f, s.body);
    s.box(2.4f, 2.95f, -6.0f, 6.0f, 0.0f, 3.6f, MAT_ARCH_CONCRETE, false);
    const MatId g[4] = {MAT_GRAFFITI_1, MAT_GRAFFITI_2, MAT_GRAFFITI_3, MAT_GRAFFITI_4};
    const Vec3 n = s.dir() * -1.0f;
    const int first = r.i(4);
    for (int i = 0; i < 2; i++) {
        const float a = i ? 0.3f : -5.0f, b = a + 4.7f;
        auto& m = s.ctx.batcher.getAt(s.cx, s.cz, g[(first + i) % 4], false, LOD_OBSTACLE);
        m.setColor({1, 1, 1}, 1.0f);
        // Seen from the bank the wall's left-hand side is the +v end
        m.quadUV(s.p(2.385f, b, 1.30f), s.p(2.385f, a, 1.30f), s.p(2.385f, a, 3.52f), s.p(2.385f, b, 3.52f), n, {0, 0.25f}, {1, 0.25f}, {1, 0.75f}, {0, 0.75f});
    }
}
void kerbCut(const Spot& s, LotRng&, int) {
    s.box(-4.5f, 4.5f, -1.6f, -1.15f, 0.0f, 0.16f, MAT_CURB_YELLOW, true);
    s.box(-3.0f, 3.0f, 1.2f, 1.75f, 0.0f, 0.45f, MAT_WOOD_SLAT, true);
}

const Design kDesigns[] = {
    {"twin quarters", 15.8f, 5.9f, 1.0f, twinQuarters, 16},
    {"step-up", 10.8f, 4.0f, 8.0f, stepUp, 18},
    {"funbox", 6.3f, 3.8f, 8.0f, funbox, 18},
    {"kicker gap", 9.3f, 2.7f, 7.0f, kickerGap, 18},
    {"ledge line", 11.3f, 3.2f, 5.0f, ledgeLine, 16},
    {"mini ramp", 8.6f, 4.3f, 1.0f, miniRamp, 10},
    {"rail yard", 9.8f, 2.6f, 6.0f, railYard, 16},
    {"wall bank", 3.2f, 6.2f, 7.0f, wallBank, 12},
    {"single quarter", 5.0f, 5.3f, 8.0f, singleQuarter, 14},
    {"manual pads", 6.3f, 2.2f, 6.0f, manualPads, 12},
    {"kerb", 4.7f, 2.0f, 4.0f, kerbCut, 14},
};
constexpr int kDesignCount = (int)(sizeof(kDesigns) / sizeof(kDesigns[0]));

} // namespace

void buildStreetSpots(WorldBuildContext& ctx, const WorldGroundQuery& ground) {
    auto rp = std::make_unique<Raster>();
    Raster& R = *rp;

    // Roads, water, holes in the ground
    for (int j = 0; j < GH; j++) for (int i = 0; i < GW; i++) {
        const float x = i - 399.5f, z = j - 319.5f;
        if (ground.road(x, z)) R.solid[(size_t)j * GW + i] = 1;
    }
    for (const auto& c : ctx.cutouts) R.block(c.x0 - 1, c.z0 - 1, c.x1 + 1, c.z1 + 1);
    // Large low slabs are ground on another level, everything else solid is an obstacle
    for (const SolidBox& s : ctx.world.solids()) {
        const float area = (s.mx.x - s.mn.x) * (s.mx.z - s.mn.z);
        if (area > 420.0f && s.mx.y < 3.2f && s.mn.y < 0.3f)
            Raster::cells(s.mn.x + 1, s.mn.z + 1, s.mx.x - 1, s.mx.z - 1, [&](size_t k) { R.level[k] = std::max(R.level[k], s.mx.y); });
    }
    for (const SolidBox& s : ctx.world.solids()) {
        const float area = (s.mx.x - s.mn.x) * (s.mx.z - s.mn.z);
        const bool slab = area > 420.0f && s.mx.y < 3.2f && s.mn.y < 0.3f;
        if (slab) {
            // Keep away from the drop at its border
            R.block(s.mn.x - 1, s.mn.z - 1, s.mn.x + 1, s.mx.z + 1); R.block(s.mx.x - 1, s.mn.z - 1, s.mx.x + 1, s.mx.z + 1);
            R.block(s.mn.x - 1, s.mn.z - 1, s.mx.x + 1, s.mn.z + 1); R.block(s.mn.x - 1, s.mx.z - 1, s.mx.x + 1, s.mx.z + 1);
        } else if (s.mn.y < 6.0f && s.mx.y > 0.03f) {
            R.block(s.mn.x - 0.4f, s.mn.z - 0.4f, s.mx.x + 0.4f, s.mx.z + 0.4f);
        }
    }
    for (int j = 0; j < GH; j++) for (int i = 0; i < GW; i++) {
        const size_t k = (size_t)j * GW + i;
        if (R.level[k] < 0.05f && ground.water(i - 399.5f, j - 319.5f)) R.solid[k] = 1;
    }
    for (const auto& f : ctx.fields) R.block(f.x0 - 1, f.z0 - 1, f.x1 + 1, f.z1 + 1);
    for (const auto& b : ctx.bowls) { const float r = 22.0f; R.block(b.center.x - r, b.center.z - r, b.center.x + r, b.center.z + r); }
    for (const auto& rb : ctx.ribbons) for (size_t i = 0; i + 1 < rb.nodes.size(); i++) {
        const auto& a = rb.nodes[i]; const auto& b = rb.nodes[i + 1];
        const float hw = std::max(a.halfWidth + a.wallWidth + a.deckWidth, b.halfWidth + b.wallWidth + b.deckWidth) + 1.0f;
        const int n = std::max(1, (int)((b.pos - a.pos).len() / 1.5f));
        for (int k = 0; k <= n; k++) { const Vec3 q = a.pos.lerp(b.pos, (float)k / n); R.block(q.x - hw, q.z - hw, q.x + hw, q.z + hw); }
    }
    // Everything that is only drawn: props, lawns, sand
    for (const auto& kv : ctx.batcher.buckets) {
        const MeshBuilder& mb = kv.second;
        const MatId m = kv.first.mat;
        const bool soft = m == MAT_GRASS || m == MAT_SAND_BEACH || m == MAT_OCEAN_WATER || m == MAT_CLIFF_ROCK;
        for (size_t t = 0; t + 2 < mb.idx.size(); t += 3) {
            const Vec3 &a = mb.v[mb.idx[t]].pos, &b = mb.v[mb.idx[t + 1]].pos, &c = mb.v[mb.idx[t + 2]].pos;
            const float x0 = std::min({a.x, b.x, c.x}), x1 = std::max({a.x, b.x, c.x}), z0 = std::min({a.z, b.z, c.z}), z1 = std::max({a.z, b.z, c.z});
            const float y0 = std::min({a.y, b.y, c.y}), y1 = std::max({a.y, b.y, c.y});
            if (x1 < -400 || x0 > 400 || z1 < -320 || z0 > 320) continue;
            if (soft) { if (y1 > -0.2f) {
                if (m == MAT_GRASS && y1 < 0.12f) Raster::cells(x0, z0, x1, z1, [&](size_t q) { R.lawn[q] = 1; });
                else R.block(x0, z0, x1, z1);
            } continue; }
            if ((x1 - x0) * (z1 - z0) > 60.0f) continue; // ground slabs and roofs are covered by the solids
            const size_t k = (size_t)std::clamp(Raster::iz(0.5f * (z0 + z1)), 0, GH - 1) * GW + std::clamp(Raster::ix(0.5f * (x0 + x1)), 0, GW - 1);
            const float base = R.level[k];
            if (y1 > base + 0.07f && y0 < base + 2.4f) R.block(x0, z0, x1, z1);
        }
    }
    for (const auto& l : ctx.world.trafficLanes()) for (size_t i = 0; i < l.waypoints.size(); i++) {
        if (!l.closed && i + 1 == l.waypoints.size()) break;
        const Vec3 a = l.waypoints[i], b = l.waypoints[(i + 1) % l.waypoints.size()];
        const int n = std::max(1, (int)((b - a).len() / 2.0f));
        for (int k = 0; k <= n; k++) { const Vec3 q = a.lerp(b, (float)k / n); R.block(q.x - 3, q.z - 3, q.x + 3, q.z + 3); }
    }
    for (const auto& g : ctx.world.deathraceGates()) R.block(g.pos.x - 7, g.pos.z - 7, g.pos.x + 7, g.pos.z + 7);
    for (const auto& s : ctx.world.secretSpots()) R.block(s.pos.x - 3, s.pos.z - 3, s.pos.x + 3, s.pos.z + 3);
    for (const Vec2& q : ground.keepClear) R.block(q.x - 7, q.y - 7, q.x + 7, q.y + 7);

    // Parkland outside the centre gets paved squares with a painted kerb line, room for whole lines
    LotRng rng{20260917u};
    const Vec3 paveTint[3] = {{0.80f, 0.79f, 0.76f}, {0.70f, 0.66f, 0.62f}, {0.62f, 0.63f, 0.64f}};
    for (int t = 0; t < 60000; t++) {
        const float hx = std::round(rng.r(19.0f, 37.0f)), hz = std::round(rng.r(15.0f, 28.0f));
        const float x = std::round(rng.r(-385.0f, 385.0f)), z = std::round(rng.r(-305.0f, 305.0f));
        if (x - hx < -390 || x + hx > 390 || z - hz < -310 || z + hz > 310) continue;
        bool ok = true;
        size_t grass = 0, all = 0;
        Raster::cells(x - hx - 3, z - hz - 3, x + hx + 3, z + hz + 3, [&](size_t k) { if (R.solid[k] || R.level[k] > 0.02f || R.reserved[k]) ok = false; all++; grass += R.lawn[k]; });
        if (!ok || grass < all / 2) continue;
        const int kind = rng.i(3);
        world_lot::paveRect(ctx, x - hx, z - hz, x + hx, z + hz, 0.030f, kind == 2 ? MAT_ASPHALT : MAT_CONCRETE_PLAZA, paveTint[kind], kind == 2 ? 0.25f : 0.18f);
        for (int side = 0; side < 4; side++) { // flush painted border
            const float b = 0.18f;
            if (side == 0) world_lot::paveRect(ctx, x - hx, z - hz, x + hx, z - hz + b, 0.036f, MAT_CURB_YELLOW, {1, 1, 1}, 0.6f);
            if (side == 1) world_lot::paveRect(ctx, x - hx, z + hz - b, x + hx, z + hz, 0.036f, MAT_CURB_YELLOW, {1, 1, 1}, 0.6f);
            if (side == 2) world_lot::paveRect(ctx, x - hx, z - hz, x - hx + b, z + hz, 0.036f, MAT_CURB_YELLOW, {1, 1, 1}, 0.6f);
            if (side == 3) world_lot::paveRect(ctx, x + hx - b, z - hz, x + hx, z + hz, 0.036f, MAT_CURB_YELLOW, {1, 1, 1}, 0.6f);
        }
        // A tree and a lamp in opposite corners
        world_lot::addTree(ctx, {x - hx - 1.6f, 0, z - hz - 1.6f}, rng);
        world_props::addStreetlight(ctx.batcher, ctx.world, -1, {x + hx - 0.6f, 0, z + hz - 0.6f}, rng.r(0.0f, TAU));
        Raster::cells(x - hx + 1, z - hz + 1, x + hx - 1, z + hz - 1, [&](size_t k) { R.lawn[k] = 0; });
        R.block(x + hx - 2, z + hz - 2, x + hx, z + hz);
        Raster::cells(x - hx - 8, z - hz - 8, x + hx + 8, z + hz + 8, [&](size_t k) { if (R.lawn[k]) R.reserved[k] = 1; });
    }

    // Fill the city: big obstacles first, every try picks a place, a design and a direction
    struct Placed { float x, z; int design; };
    std::vector<Placed> placed;
    // One of each per round, largest first, so every part of town gets the full mix
    int built[kDesignCount] = {};
    for (int round = 0; round < 26; round++) {
        for (int d = 0; d < kDesignCount; d++) {
            const Design& D = kDesigns[d];
            if (built[d] >= D.most) continue;
            const int before = (int)placed.size();
            for (int t = 0; t < 2600 && (int)placed.size() == before; t++) {
            const float x = std::round(rng.r(-385.0f, 385.0f)), z = std::round(rng.r(-305.0f, 305.0f));
            const int rot = rng.i(4);
            const float hx = (rot & 1) ? D.halfV : D.halfU, hz = (rot & 1) ? D.halfU : D.halfV;
            const size_t k = (size_t)Raster::iz(z) * GW + Raster::ix(x);
            if (R.solid[k] || R.lawn[k] || R.reserved[k]) continue;
            const float y = R.level[k];
            if (!R.free(x - hx, z - hz, x + hx, z + hz, y, true)) continue;
            const float mu = D.runUp, mv = 1.6f, mx = (rot & 1) ? mv : mu, mz = (rot & 1) ? mu : mv;
            // One-sided obstacles only need the run-up in front of them
            float x0 = x - hx - mx, x1 = x + hx + mx, z0 = z - hz - mz, z1 = z + hz + mz;
            if (D.build == singleQuarter || D.build == wallBank) {
                if (rot == 0) x1 = x + hx + 1;
                else if (rot == 1) z1 = z + hz + 1;
                else if (rot == 2) x0 = x - hx - 1;
                else z0 = z - hz - 1;
            }
            if (!R.free(x0, z0, x1, z1, y, false)) continue;
            bool same = false;
            for (const Placed& q : placed) if (q.design == d && std::hypot(q.x - x, q.z - z) < 46.0f) { same = true; break; }
            if (same) continue;

            // Material follows the part of town
            Spot s{ctx, x, z, y, rot, MAT_CONCRETE_PLAZA, MAT_METAL_CHROME, {0.90f, 0.89f, 0.86f}, SURF_CONCRETE};
            const int district = ctx.world.districtIndexAt(x, z);
            const float mix = rng.f();
            if ((district == 7 || district == 3 || district == 8) && mix < 0.55f) { s.body = MAT_SKATELITE; s.tint = {0.80f, 0.74f, 0.66f}; s.surf = SURF_WOOD; }
            else if ((district == 1 || district == 0) && mix < 0.35f) { s.body = MAT_BRICK; s.tint = {0.90f, 0.84f, 0.78f}; }
            else if (mix > 0.75f) { s.body = MAT_ARCH_CONCRETE; s.tint = {0.86f, 0.85f, 0.82f}; }
            if (rng.f() < 0.35f) s.trim = MAT_CURB_YELLOW;
            D.build(s, rng, (int)placed.size());
            placed.push_back({x, z, d});
            ctx.world.addStreetSpot({{x, y, z}, rot * PI * 0.5f, D.halfU, D.name});
            R.block(x - hx, z - hz, x + hx, z + hz);
            Raster::cells(x0, z0, x1, z1, [&](size_t c) { R.reserved[c] = 1; });
            built[d]++;
            }
        }
    }

    // Slalom lines on open ground
    for (int t = 0, lines = 0; t < 40000 && lines < 16; t++) {
        const float x = std::round(rng.r(-385.0f, 385.0f)), z = std::round(rng.r(-305.0f, 305.0f));
        const bool alongX = rng.i(2) == 0;
        const float hx = alongX ? 8.0f : 2.0f, hz = alongX ? 2.0f : 8.0f, y = R.level[(size_t)Raster::iz(z) * GW + Raster::ix(x)];
        if (!R.free(x - hx, z - hz, x + hx, z + hz, y, true)) continue;
        for (int i = -3; i <= 3; i++) {
            const float a = i * 1.9f, off = 0.06f * rng.r(-1.0f, 1.0f);
            LooseProps::place(LOOSE_CONE, {x + (alongX ? a : off), y, z + (alongX ? off : a)}, rng.r(0.0f, TAU));
        }
        Raster::cells(x - hx - 20, z - hz - 20, x + hx + 20, z + hz + 20, [&](size_t k) { R.reserved[k] = 1; });
        lines++;
    }
    // Leftovers of the trades against walls: pallets, drums, tyres, boxes
    for (int t = 0, piles = 0; t < 200000 && piles < 46; t++) {
        const float x = std::round(rng.r(-385.0f, 385.0f)), z = std::round(rng.r(-305.0f, 305.0f));
        const float y = R.level[(size_t)Raster::iz(z) * GW + Raster::ix(x)];
        if (!R.free(x - 1.4f, z - 1.4f, x + 1.4f, z + 1.4f, y, false)) continue;
        // A tall wall right behind it, open ground in front
        int rot = -1;
        float gap = 0.0f;
        for (const SolidBox& s : ctx.world.solids()) {
            if (s.mx.y < y + 2.6f || s.mn.y > y + 0.3f || (s.mx.x - s.mn.x) * (s.mx.z - s.mn.z) < 14.0f) continue;
            const bool inX = x > s.mn.x + 1.5f && x < s.mx.x - 1.5f, inZ = z > s.mn.z + 1.5f && z < s.mx.z - 1.5f;
            if (inX && std::fabs(z - s.mx.z - 2.6f) < 0.8f) { rot = 0; gap = z - s.mx.z; }
            else if (inX && std::fabs(s.mn.z - z - 2.6f) < 0.8f) { rot = 2; gap = s.mn.z - z; }
            else if (inZ && std::fabs(x - s.mx.x - 2.6f) < 0.8f) { rot = 3; gap = x - s.mx.x; }
            else if (inZ && std::fabs(s.mn.x - x - 2.6f) < 0.8f) { rot = 1; gap = s.mn.x - x; }
            if (rot >= 0) break;
        }
        if (rot < 0) continue;
        const float yaw = rot * PI * 0.5f;
        const Vec3 u = fwdFromYaw(yaw), v = rightFromYaw(yaw);
        const int cell = spatialCell(x, z), kind = rng.i(4);
        auto at = [&](float a, float b, float h) { return Vec3(x, y + h, z) + u * a + v * (b + 0.98f - gap); };
        auto solid = [&](const Vec3& c, float a, float h, float b) {
            const Vec3 e(std::fabs(u.x) * a + std::fabs(v.x) * b, h * 0.5f, std::fabs(u.z) * a + std::fabs(v.z) * b);
            ctx.world.addSolid({c + Vec3(0, h * 0.5f, 0) - e, c + Vec3(0, h * 0.5f, 0) + e, SURF_WOOD});
        };
        if (kind == 0 || kind == 1) {
            const int n = 2 + rng.i(3);
            for (int i = 0; i < n; i++) props::add(ctx.batcher, cell, "own_pallet", at(rng.r(-0.03f, 0.03f), -0.35f + rng.r(-0.03f, 0.03f), i * 0.145f), yaw + rng.r(-0.03f, 0.03f), {1, 1, 1}, LOD_OBSTACLE);
            solid(at(0.0f, -0.35f, 0.0f), 0.60f, n * 0.145f, 0.40f);
            const Vec3 a = at(-0.6f, 0.05f, n * 0.145f + 0.01f), b = at(0.6f, 0.05f, n * 0.145f + 0.01f);
            ctx.world.addEdge({a, b, {0, 1, 0}, EDGE_LEDGE, -1, -1});
            LooseProps::place(LOOSE_BOX, at(1.05f, -0.30f, 0.0f), yaw + rng.r(-0.6f, 0.6f));
            if (kind == 1) LooseProps::place(LOOSE_BAG, at(-1.05f, -0.35f, 0.0f), rng.r(0.0f, TAU));
        } else if (kind == 2) {
            const Vec3 tints[4] = {{1, 1, 1}, {1.9f, 0.75f, 0.35f}, {0.9f, 1.3f, 0.8f}, {2.2f, 1.7f, 0.5f}};
            const int n = 2 + rng.i(2);
            for (int i = 0; i < n; i++) {
                const Vec3 p = at(-0.75f + i * 0.70f, -0.45f + 0.10f * (i & 1), 0.0f);
                props::add(ctx.batcher, cell, "prop_barrel_03", p, rng.r(0.0f, TAU), {0.95f, 0.98f, 0.95f}, LOD_OBSTACLE, tints[rng.i(4)]);
                solid(p, 0.30f, 0.90f, 0.30f);
            }
            LooseProps::place(LOOSE_BAG, at(0.2f, 0.55f, 0.0f), rng.r(0.0f, TAU));
        } else {
            const int n = 2 + rng.i(3);
            // Tyres lie flat: the model stands, so it is turned on its side by its own axes
            for (int i = 0; i < n; i++) props::addTurned(ctx.batcher, cell, "prop_old_tyre", at(-0.4f + rng.r(-0.04f, 0.04f), -0.40f + rng.r(-0.04f, 0.04f), 0.08f + i * 0.165f), rng.r(0.0f, TAU));
            solid(at(-0.4f, -0.40f, 0.0f), 0.28f, n * 0.165f, 0.28f);
            LooseProps::place(LOOSE_BOX, at(0.55f, -0.40f, 0.0f), yaw + rng.r(-0.6f, 0.6f));
            LooseProps::place(LOOSE_BOX, at(0.62f, 0.25f, 0.0f), yaw + rng.r(-0.9f, 0.9f));
        }
        R.block(x - 1.4f, z - 1.4f, x + 1.4f, z + 1.4f);
        Raster::cells(x - 9, z - 9, x + 9, z + 9, [&](size_t k) { R.solid[k] = 1; });
        piles++;
    }

    // Green: groups of trees with undergrowth, shrubs against walls, tufts of long grass
    LotRng wild{4711u};
    auto lawnAt = [&](float x, float z, float r) {
        if (x - r < -392 || x + r > 392 || z - r < -312 || z + r > 312) return false;
        bool ok = true;
        Raster::cells(x - r, z - r, x + r, z + r, [&](size_t k) { if (R.solid[k] || !R.lawn[k] || R.level[k] > 0.02f) ok = false; });
        return ok;
    };
    auto green = [&]() { return Vec3(1.0f, 1.08f, 0.94f).lerp({1.40f, 1.20f, 0.86f}, wild.f() * wild.f()); };
    for (int t = 0, groups = 0; t < 60000 && groups < 64; t++) {
        const float x = wild.r(-385.0f, 385.0f), z = wild.r(-305.0f, 305.0f);
        if (!lawnAt(x, z, 5.0f)) continue;
        const int trunks = 2 + wild.i(4);
        for (int k = 0; k < trunks; k++) {
            const float a = wild.r(0.0f, TAU), r = 1.2f + k * 1.15f;
            const Vec3 p(x + std::cos(a) * r, 0.0f, z + std::sin(a) * r);
            const float s = wild.r(0.75f, 1.45f);
            trees::add(ctx.batcher, spatialCell(p.x, p.z), (trees::Kind)wild.i(3), p, wild.r(0.0f, TAU), {s, s * wild.r(0.92f, 1.12f), s}, green());
            ctx.world.addSolid({{p.x - 0.16f, 0.0f, p.z - 0.16f}, {p.x + 0.16f, 2.0f, p.z + 0.16f}, SURF_WOOD});
        }
        for (int k = 0; k < 7; k++) {
            const float a = wild.r(0.0f, TAU), r = wild.r(1.0f, 5.5f), s = wild.r(0.6f, 1.35f);
            const Vec3 p(x + std::cos(a) * r, 0.0f, z + std::sin(a) * r);
            trees::add(ctx.batcher, spatialCell(p.x, p.z), trees::SHRUB, p, wild.r(0.0f, TAU), {s, s * wild.r(0.7f, 1.1f), s}, green());
        }
        Raster::cells(x - 13, z - 13, x + 13, z + 13, [&](size_t k) { R.reserved[k] = 1; });
        Raster::cells(x - 6, z - 6, x + 6, z + 6, [&](size_t k) { R.solid[k] = 1; });
        groups++;
    }
    for (int t = 0, n = 0; t < 90000 && n < 210; t++) {
        const float x = wild.r(-385.0f, 385.0f), z = wild.r(-305.0f, 305.0f);
        if (!lawnAt(x, z, 0.9f) || lawnAt(x, z, 2.4f)) continue;      // at the edge of the green
        const float s = wild.r(0.7f, 1.4f);
        trees::add(ctx.batcher, spatialCell(x, z), trees::SHRUB, {x, 0.0f, z}, wild.r(0.0f, TAU), {s, s * wild.r(0.7f, 1.15f), s}, green());
        n++;
    }
    for (int t = 0, n = 0; t < 60000 && n < 2600; t++) {
        const float x = wild.r(-385.0f, 385.0f), z = wild.r(-305.0f, 305.0f);
        if (!lawnAt(x, z, 0.4f)) continue;
        for (int k = 0; k < 3; k++) {
            const float s = wild.r(0.5f, 1.2f);
            const Vec3 p(x + wild.r(-0.6f, 0.6f), 0.0f, z + wild.r(-0.6f, 0.6f));
            trees::add(ctx.batcher, spatialCell(p.x, p.z), trees::GRASS, p, wild.r(0.0f, TAU), {s, s, s}, Vec3(1.15f, 1.12f, 0.9f).lerp({1.75f, 1.45f, 1.05f}, wild.f()));
        }
        n += 3;
    }
}
