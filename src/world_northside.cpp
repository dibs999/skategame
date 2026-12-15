// Northside: city blocks filling the former empty lawn north of Foothill Blvd
// (X[-186, 186], Z[-300, -164]). Streets are emitted in world.cpp; this file fills the 8 blocks
// with storefront rows, houses, mid-rise towers, a skate plaza park and sidewalk furniture.
#include "world_internal.h"
#include "world_props.h"

namespace {

struct Rng {
    unsigned s;
    float f() { s = s * 1664525u + 1013904223u; return (float)((s >> 8) & 0xFFFFu) / 65535.0f; }
    float r(float a, float b) { return a + (b - a) * f(); }
    int i(int n) { return std::min(n - 1, (int)(f() * (float)n)); }
};

enum BlockKind { BLOCK_COMMERCIAL, BLOCK_RESIDENTIAL, BLOCK_PARK };

struct Block { float x0, x1, z0, z1; BlockKind kind; bool streetW, streetE; };

// One edge of a block: starts at `a`, runs `len` along `dir`, street lies toward `out`
struct Side { Vec3 a, dir, out; float len; bool hasStreet; };

const float kSetback = 4.5f; // sidewalk depth between curb and facades

float yawFacing(const Vec3& out) { return std::atan2(-out.x, out.z); } // LocalFrame right == out
float yawAlong(const Vec3& d)   { return std::atan2(d.z, d.x); }       // LocalFrame fwd == d

void grassRect(WorldBuildContext& ctx, float x0, float z0, float x1, float z1) {
    const float tile = 16.0f, y = 0.02f, uv = 0.10f;
    for (float x = x0; x < x1 - 0.05f; x += tile) {
        float xn = std::min(x + tile, x1);
        for (float z = z0; z < z1 - 0.05f; z += tile) {
            float zn = std::min(z + tile, z1);
            auto& g = ctx.batcher.getAt(0.5f * (x + xn), 0.5f * (z + zn), MAT_GRASS, false, LOD_MACRO);
            g.setColor({0.80f, 0.85f, 0.68f}, 1.0f);
            g.setUVScale(uv);
            g.quadUV({x, y, z}, {x, y, zn}, {xn, y, zn}, {xn, y, z}, {0, 1, 0},
                     {x * uv, -z * uv}, {x * uv, -zn * uv}, {xn * uv, -zn * uv}, {xn * uv, -z * uv});
        }
    }
}

void addTree(WorldBuildContext& ctx, const Vec3& p, Rng& rng, bool palm) {
    if (palm) {
        world_props::addPalmTree(ctx.batcher, -1, p, rng.r(8.0f, 11.0f), rng.r(0.0f, TAU), rng.r(0.4f, 1.2f),
                                 1000u + (unsigned)rng.i(9000));
    } else {
        world_props::addDeciduousTree(ctx.batcher, -1, p, rng.r(0.9f, 1.35f), 1000u + (unsigned)rng.i(9000));
    }
    ctx.addSolid({{p.x - 0.22f, p.y, p.z - 0.22f}, {p.x + 0.22f, p.y + 2.6f, p.z + 0.22f}, SURF_WOOD});
}

// Building lots along one block edge between s0 and s1 (metres from side.a)
void fillFrontage(WorldBuildContext& ctx, const Side& sd, float s0, float s1, BlockKind kind, Rng& rng) {
    static const Vec3 wallPal[] = {{0.96f, 0.91f, 0.82f}, {0.86f, 0.90f, 0.92f}, {0.94f, 0.84f, 0.70f},
                                   {0.82f, 0.88f, 0.78f}, {0.92f, 0.78f, 0.72f}};
    static const Vec3 roofPal[] = {{0.74f, 0.34f, 0.24f}, {0.36f, 0.38f, 0.42f}, {0.52f, 0.36f, 0.26f},
                                   {0.30f, 0.42f, 0.46f}};
    static const float storeH[] = {7.0f, 9.0f, 12.0f, 15.0f, 18.0f};
    float t = s0;
    if (kind == BLOCK_RESIDENTIAL) {
        const float lot = 24.0f;
        int n = (int)((s1 - s0) / lot);
        if (n < 1) return;
        float pad = ((s1 - s0) - n * lot) * 0.5f;
        for (int k = 0; k < n; k++) {
            Vec3 p = sd.a + sd.dir * (s0 + pad + (k + 0.5f) * lot) - sd.out * (kSetback + 2.0f + 4.2f);
            world_props::addSuburbanHouse(ctx, p, yawFacing(sd.out), wallPal[rng.i(5)], roofPal[rng.i(4)],
                                          rng.f() < 0.6f);
        }
        return;
    }
    while (t + 11.0f <= s1) {
        float w = std::min(rng.r(12.0f, 19.0f), s1 - t);
        if (s1 - (t + w) < 11.0f) w = s1 - t; // absorb a too-small remainder
        if (w > 26.0f) w *= 0.5f;
        Vec3 p = sd.a + sd.dir * (t + w * 0.5f) - sd.out * kSetback;
        world_props::addStorefrontBlock(ctx, p, yawFacing(sd.out), w - 0.5f, rng.r(9.0f, 12.0f),
                                        storeH[rng.i(5)]);
        t += w;
    }
}

// Lamps, trees, benches, hydrants etc. along the kerb, plus parked cars on the street
void fillSidewalk(WorldBuildContext& ctx, const Side& sd, bool palms, Rng& rng) {
    static const Vec3 carPal[] = {{0.88f, 0.24f, 0.18f}, {0.16f, 0.32f, 0.62f}, {0.92f, 0.92f, 0.90f},
                                  {0.14f, 0.15f, 0.17f}, {0.94f, 0.72f, 0.14f}, {0.22f, 0.52f, 0.40f},
                                  {0.62f, 0.64f, 0.68f}};
    ParkBatcher& B = ctx.batcher;
    World& W = ctx.world;
    int k = rng.i(6);
    for (float t = 7.0f; t <= sd.len - 7.0f; t += 8.0f, k++) {
        Vec3 p = sd.a + sd.dir * t - sd.out * 1.3f;
        switch (k % 6) {
        case 0:
            world_props::addStreetlight(B, W, -1, p, yawAlong(sd.out), 6.8f, false);
            break;
        case 1: case 3: case 5:
            if (sd.hasStreet || rng.f() < 0.5f) addTree(ctx, p, rng, palms);
            break;
        case 2:
            switch (rng.i(7)) {
            case 0: world_props::addFireHydrant(B, W, -1, p); break;
            case 1: world_props::addTrashBin(ctx, p, yawAlong(sd.dir)); break;
            case 2: world_props::addSkateBench(B, W, -1, p - sd.out * 1.2f, yawAlong(sd.dir), 2.4f, true); break;
            case 3: world_props::addBikeRack(ctx, p, yawAlong(sd.dir)); break;
            case 4: world_props::addElectricalBox(ctx, p - sd.out * 0.4f, yawAlong(sd.dir)); break;
            case 5: world_props::addNewsstand(B, W, -1, p, yawFacing(sd.out)); break;
            default: world_props::addBollard(B, W, -1, p, 0.88f, true); break;
            }
            break;
        default:
            break;
        }
    }
    if (!sd.hasStreet) return;
    for (float t = rng.r(12.0f, 20.0f); t <= sd.len - 12.0f; t += rng.r(9.0f, 26.0f)) {
        Vec3 p = sd.a + sd.dir * t + sd.out * 1.5f;
        float yaw = yawAlong(sd.dir) + ((sd.out.x + sd.out.z > 0.0f) ? 0.0f : PI);
        world_props::addParkedCar(ctx, p, yaw, carPal[rng.i(7)]);
    }
}

void addMidrise(WorldBuildContext& ctx, float cx, float cz, float w, float h, Rng& rng) {
    static const Vec3 glassPal[] = {{0.62f, 0.80f, 0.92f}, {0.70f, 0.86f, 0.84f}, {0.86f, 0.80f, 0.70f},
                                    {0.58f, 0.68f, 0.84f}};
    static const Vec3 pierPal[] = {{0.90f, 0.87f, 0.80f}, {0.78f, 0.80f, 0.84f}, {0.92f, 0.82f, 0.72f}};
    unsigned seed = 77u + (unsigned)rng.i(9000);
    world_props::addSkyscraperTower(ctx.batcher, spatialCell(cx, cz), {cx, 0.0f, cz}, w, w, h,
                                    glassPal[rng.i(4)], pierPal[rng.i(3)], rng.i(3), seed);
    float hw = w * 0.55f;
    ctx.addSolid({{cx - hw, 0.0f, cz - hw}, {cx + hw, h, cz + hw}, SURF_CONCRETE});
}

// Skate plaza in the middle of a park block: ledges, manual pad, planters, pole jam, mini ramp
void buildSkatePlaza(WorldBuildContext& ctx, float cx, float cz, Rng& rng) {
    ParkBatcher& B = ctx.batcher;
    World& W = ctx.world;
    ctx.addCopingLedge(cx - 13.0f, cz - 7.0f, cx - 5.0f, cz - 6.3f, 0.0f, 0.42f);
    ctx.addCopingLedge(cx - 3.0f, cz - 7.0f, cx + 6.0f, cz - 6.3f, 0.0f, 0.60f, MAT_MARBLE_PLAZA);
    ctx.addCopingLedge(cx - 4.0f, cz - 1.2f, cx + 4.0f, cz + 1.2f, 0.0f, 0.22f);           // manual pad
    ctx.addCopingLedge(cx - 12.0f, cz + 6.0f, cx - 4.0f, cz + 6.6f, 0.0f, 0.34f, MAT_MARBLE_PLAZA);
    world_props::addBrickPlanter(B, W, -1, {cx + 10.5f, 0.0f, cz - 2.0f}, 2.6f, 1.3f, 0.48f, true,
                                 300u + (unsigned)rng.i(900));
    world_props::addBrickPlanter(B, W, -1, {cx - 10.5f, 0.0f, cz + 1.0f}, 1.3f, 2.6f, 0.48f, true,
                                 300u + (unsigned)rng.i(900));
    world_props::addPoleJam(ctx, {cx + 3.0f, 0.0f, cz + 6.0f}, 0.0f, 1.05f);
    world_props::addSkateBench(B, W, -1, {cx + 9.0f, 0.0f, cz + 6.5f}, 0.0f, 2.8f, true);
    world_props::addSkateBench(B, W, -1, {cx - 1.0f, 0.0f, cz - 9.0f}, 0.0f, 2.8f, true);
    world_props::addTrashBin(ctx, {cx + 13.0f, 0.0f, cz + 8.0f}, 0.0f);
    world_props::addBleachers(B, W, -1, {cx, 0.0f, cz + 11.5f}, 0.0f, 12.0f, 4, true);
    world_props::addWoodHalfpipe(ctx, {cx + 24.0f, 0.0f, cz}, PI * 0.5f, 8.0f, 2.0f, 4.0f);
    for (float sx : {-15.0f, 15.0f}) {
        world_props::addStreetlight(B, W, -1, {cx + sx, 0.0f, cz - 9.5f}, PI * 0.5f, 6.8f, false);
        world_props::addStreetlight(B, W, -1, {cx + sx, 0.0f, cz + 9.5f}, -PI * 0.5f, 6.8f, false);
    }
}

void buildBlock(WorldBuildContext& ctx, const Block& bl, unsigned seed) {
    Rng rng{seed};
    const float w = bl.x1 - bl.x0, d = bl.z1 - bl.z0;
    const Side sides[4] = {
        {{bl.x0, 0, bl.z1}, {1, 0, 0}, {0, 0, 1},  w, true},        // south (toward core)
        {{bl.x0, 0, bl.z0}, {1, 0, 0}, {0, 0, -1}, w, true},        // north
        {{bl.x0, 0, bl.z0}, {0, 0, 1}, {-1, 0, 0}, d, bl.streetW},  // west
        {{bl.x1, 0, bl.z0}, {0, 0, 1}, {1, 0, 0},  d, bl.streetE}   // east
    };
    const float cx = 0.5f * (bl.x0 + bl.x1), cz = 0.5f * (bl.z0 + bl.z1);

    for (int i = 0; i < 4; i++) fillSidewalk(ctx, sides[i], i < 2 && bl.kind == BLOCK_COMMERCIAL, rng);

    if (bl.kind == BLOCK_PARK) {
        // Lawn ring around a concrete skate plaza, crossed by two concrete paths
        const float in = 5.0f, px = 34.0f, pz = 14.0f, path = 2.5f;
        grassRect(ctx, bl.x0 + in, bl.z0 + in, cx - path, cz - pz);
        grassRect(ctx, cx + path, bl.z0 + in, bl.x1 - in, cz - pz);
        grassRect(ctx, bl.x0 + in, cz + pz, cx - path, bl.z1 - in);
        grassRect(ctx, cx + path, cz + pz, bl.x1 - in, bl.z1 - in);
        grassRect(ctx, bl.x0 + in, cz - pz, cx - px, cz - path);
        grassRect(ctx, bl.x0 + in, cz + path, cx - px, cz + pz);
        grassRect(ctx, cx + px, cz - pz, bl.x1 - in, cz - path);
        grassRect(ctx, cx + px, cz + path, bl.x1 - in, cz + pz);
        buildSkatePlaza(ctx, cx - 4.0f, cz, rng);
        for (int k = 0; k < 30; k++) {
            float x = rng.r(bl.x0 + in + 2.0f, bl.x1 - in - 2.0f);
            float z = rng.r(bl.z0 + in + 2.0f, bl.z1 - in - 2.0f);
            bool onPlaza = std::fabs(x - cx) < px + 2.0f && std::fabs(z - cz) < pz + 2.0f;
            bool onPath = std::fabs(x - cx) < path + 1.5f || std::fabs(z - cz) < path + 1.5f;
            if (onPlaza || onPath) continue;
            addTree(ctx, {x, 0.0f, z}, rng, rng.f() < 0.2f);
        }
        return;
    }

    if (bl.kind == BLOCK_RESIDENTIAL) grassRect(ctx, bl.x0 + 3.0f, bl.z0 + 3.0f, bl.x1 - 3.0f, bl.z1 - 3.0f);

    fillFrontage(ctx, sides[0], 2.0f, w - 2.0f, bl.kind, rng);
    fillFrontage(ctx, sides[1], 2.0f, w - 2.0f, bl.kind, rng);
    fillFrontage(ctx, sides[2], 19.0f, d - 19.0f, bl.kind, rng);
    fillFrontage(ctx, sides[3], 19.0f, d - 19.0f, bl.kind, rng);

    if (bl.kind == BLOCK_COMMERCIAL) {
        // Mid-rise towers rising out of the block core
        int n = (w > 80.0f) ? 2 : 1;
        for (int k = 0; k < n; k++) {
            float tx = (n == 1) ? cx : cx + (k == 0 ? -14.0f : 14.0f);
            addMidrise(ctx, tx, cz, 18.0f, rng.r(30.0f, 58.0f), rng);
        }
    } else {
        // Backyard trees and a fence line splitting the block
        for (int k = 0; k < 10; k++) {
            float x = rng.r(bl.x0 + 22.0f, bl.x1 - 22.0f);
            float z = cz + rng.r(-6.0f, 6.0f);
            if (std::fabs(z - cz) < 1.2f) z += 2.4f;
            addTree(ctx, {x, 0.0f, z}, rng, false);
        }
        world_props::addBackyardFence(ctx, {bl.x0 + 22.0f, 0.0f, cz}, {bl.x1 - 22.0f, 0.0f, cz}, 1.35f);
    }
}

} // namespace

void buildNorthsideInfill(WorldBuildContext& ctx) {
    using namespace WorldLayout;
    const float zS0 = NORTHSIDE_AVE_Z1, zS1 = -164.0f;            // south row
    const float zN0 = NORTH_RING_Z1,    zN1 = NORTHSIDE_AVE_Z0;   // north row
    const float xa0 = -186.0f, xa1 = CARVERTON_AVE_X0;
    const float xb0 = CARVERTON_AVE_X1, xb1 = PARKWAY_X0;
    const float xc0 = PARKWAY_X1,       xc1 = INDUSTRIAL_DR_X0;
    const float xd0 = INDUSTRIAL_DR_X1, xd1 = 186.0f;
    const Block blocks[] = {
        {xa0, xa1, zS0, zS1, BLOCK_RESIDENTIAL, false, true},
        {xb0, xb1, zS0, zS1, BLOCK_PARK,        true,  true},
        {xc0, xc1, zS0, zS1, BLOCK_COMMERCIAL,  true,  true},
        {xd0, xd1, zS0, zS1, BLOCK_RESIDENTIAL, true,  false},
        {xa0, xa1, zN0, zN1, BLOCK_COMMERCIAL,  false, true},
        {xb0, xb1, zN0, zN1, BLOCK_COMMERCIAL,  true,  true},
        {xc0, xc1, zN0, zN1, BLOCK_RESIDENTIAL, true,  true},
        {xd0, xd1, zN0, zN1, BLOCK_COMMERCIAL,  true,  false},
    };
    unsigned seed = 4201u;
    for (const Block& b : blocks) buildBlock(ctx, b, seed += 977u);

    // Zebra crossings at the three Northside Ave intersections
    const float zMid = 0.5f * (NORTHSIDE_AVE_Z0 + NORTHSIDE_AVE_Z1);
    const float xs[3][2] = {{CARVERTON_AVE_X0, CARVERTON_AVE_X1}, {PARKWAY_X0, PARKWAY_X1},
                            {INDUSTRIAL_DR_X0, INDUSTRIAL_DR_X1}};
    for (const auto& x : xs) {
        float xm = 0.5f * (x[0] + x[1]);
        world_props::addCrosswalk(ctx, {x[0] - 2.5f, 0.0f, zMid}, PI * 0.5f, 10.0f, 3.0f);
        world_props::addCrosswalk(ctx, {x[1] + 2.5f, 0.0f, zMid}, PI * 0.5f, 10.0f, 3.0f);
        world_props::addCrosswalk(ctx, {xm, 0.0f, NORTHSIDE_AVE_Z0 - 2.5f}, 0.0f, 10.0f, 3.0f);
        world_props::addCrosswalk(ctx, {xm, 0.0f, NORTHSIDE_AVE_Z1 + 2.5f}, 0.0f, 10.0f, 3.0f);
    }
}
