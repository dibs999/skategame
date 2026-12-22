// Northside Terraces: one pedestrian skate lot north of Foothill Blvd (X[-186, 186], Z[-300, -164])
// instead of a street grid. A three-level plaza steps up to the north (0 / 1.2 / 2.4 m) with stair
// sets, banks, hubbas and planter ledges, framed by brick-and-glass mid-rises. West wing: lawn with
// long planter ledges. East wing: bank spine and mini ramp.
#include "facade.h"
#include "world_internal.h"
#include "world_props.h"

namespace {

const float kMidH = 1.2f, kTopH = 2.4f;
const Vec3 kConcTint{0.94f, 0.93f, 0.90f};
const Vec3 kGraniteTint{0.40f, 0.41f, 0.44f};

} // namespace

namespace world_lot {

// Flat surface decal slightly above `y`, split into tiles so each lands in its own spatial cell
void paveRect(WorldBuildContext& ctx, float x0, float z0, float x1, float z1, float y,
              MatId mat, const Vec3& tint, float uv) {
    const float tile = 16.0f;
    for (float x = x0; x < x1 - 0.05f; x += tile) {
        float xn = std::min(x + tile, x1);
        for (float z = z0; z < z1 - 0.05f; z += tile) {
            float zn = std::min(z + tile, z1);
            auto& g = ctx.batcher.getAt(0.5f * (x + xn), 0.5f * (z + zn), mat, false, LOD_MACRO);
            g.setColor(tint, 1.0f);
            g.setUVScale(uv);
            g.quadUV({x, y, z}, {x, y, zn}, {xn, y, zn}, {xn, y, z}, {0, 1, 0},
                     {x * uv, -z * uv}, {x * uv, -zn * uv}, {xn * uv, -zn * uv}, {xn * uv, -z * uv});
        }
    }
}

void grassRect(WorldBuildContext& ctx, float x0, float z0, float x1, float z1, float y) {
    paveRect(ctx, x0, z0, x1, z1, y, MAT_GRASS, {0.80f, 0.85f, 0.68f}, 0.10f);
}

// Raised concrete terrace slab, chunked along X for culling
void addTerrace(WorldBuildContext& ctx, float x0, float z0, float x1, float z1, float y0, float y1) {
    const float chunk = 30.0f;
    for (float x = x0; x < x1 - 0.05f; x += chunk) {
        float xn = std::min(x + chunk, x1);
        auto& mb = ctx.batcher.getAt(0.5f * (x + xn), 0.5f * (z0 + z1), MAT_CONCRETE_PLAZA, true, LOD_MACRO);
        mb.setColor(kConcTint, 1.0f);
        mb.setUVScale(0.18f);
        mb.boxMinMax({x, y0, z0}, {xn, y1, z1}, false, 0.72f);
    }
    ctx.addSolid({{x0, y0, z0}, {x1, y1, z1}, SURF_CONCRETE});
}

void addBankZ(WorldBuildContext& ctx, float x0, float x1, float z0, float z1, float yAtZ0, float yAtZ1) {
    float cx = 0.5f * (x0 + x1), cz = 0.5f * (z0 + z1);
    auto& mb = ctx.batcher.getAt(cx, cz, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
    mb.setColor(kConcTint, 1.0f);
    mb.setUVScale(0.36f);
    float lo = std::min(yAtZ0, yAtZ1);
    if (yAtZ1 >= yAtZ0) mb.bank({cx, yAtZ0, z0}, {0, 0, 1}, x1 - x0, z1 - z0, yAtZ1 - yAtZ0, true, false);
    else                mb.bank({cx, yAtZ1, z1}, {0, 0, -1}, x1 - x0, z1 - z0, yAtZ0 - yAtZ1, true, false);
    if (lo > 0.01f) mb.boxMinMax({x0, 0.0f, z0}, {x1, lo, z1}, false, 0.72f);
    ctx.addHF(x0, z0, x1, z1, HF_LINEAR_Z, yAtZ0, yAtZ1, 0.0f, SURF_CONCRETE, false);
}

void addBankX(WorldBuildContext& ctx, float x0, float x1, float z0, float z1, float yAtX0, float yAtX1) {
    float cx = 0.5f * (x0 + x1), cz = 0.5f * (z0 + z1);
    auto& mb = ctx.batcher.getAt(cx, cz, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
    mb.setColor(kConcTint, 1.0f);
    mb.setUVScale(0.36f);
    float lo = std::min(yAtX0, yAtX1);
    if (yAtX1 >= yAtX0) mb.bank({x0, yAtX0, cz}, {1, 0, 0}, z1 - z0, x1 - x0, yAtX1 - yAtX0, true, false);
    else                mb.bank({x1, yAtX1, cz}, {-1, 0, 0}, z1 - z0, x1 - x0, yAtX0 - yAtX1, true, false);
    if (lo > 0.01f) mb.boxMinMax({x0, 0.0f, z0}, {x1, lo, z1}, false, 0.72f);
    ctx.addHF(x0, z0, x1, z1, HF_LINEAR_X, yAtX0, yAtX1, 0.0f, SURF_CONCRETE, false);
}

// Stair set descending toward +Z from (yTop at zTop) to yBot, with a centre handrail and twin hubbas
void addStairSet(WorldBuildContext& ctx, float x0, float x1, float zTop, float yTop, float yBot,
                 const char* gapName, int gapScore) {
    const float run = 0.46f;
    const int n = std::max(2, (int)std::round((yTop - yBot) / 0.20f));
    const float rise = (yTop - yBot) / (float)n;
    const float cx = 0.5f * (x0 + x1), zBot = zTop + n * run;
    auto& mb = ctx.batcher.getAt(cx, zTop, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
    mb.setColor({0.90f, 0.89f, 0.86f}, 1.0f);
    mb.setUVScale(0.42f);
    mb.staircase({cx, yTop, zTop}, {0, 0, 1}, x1 - x0, n, rise, run, true, yBot);
    for (int i = 0; i < n; i++) {
        float ty = yTop - (i + 1) * rise;
        if (ty > yBot + 0.02f) ctx.addSolid({{x0, yBot, zTop + i * run}, {x1, ty, zTop + (i + 1) * run}, SURF_CONCRETE});
    }
    ctx.addDeckRail({cx, yTop, zTop - 0.2f}, {cx, yBot, zBot + 0.2f}, 0.72f, true);

    auto& gran = ctx.batcher.getAt(cx, zTop, MAT_MARBLE_PLAZA, true, LOD_OBSTACLE);
    gran.setColor(kGraniteTint, 1.0f);
    gran.setUVScale(0.42f);
    const float hubH = 0.38f, hRun = n * run + 0.4f;
    for (int side : {-1, 1}) {
        float hx0 = (side < 0) ? x0 - 1.2f : x1, hx1 = hx0 + 1.2f, hcx = 0.5f * (hx0 + hx1);
        gran.bevelBoxMinMax({hx0, yBot, zTop - 1.2f}, {hx1, yTop + hubH, zTop}, 0.025f, false, 0.76f);
        gran.boxMinMax({hx0, yBot, zTop}, {hx1, yBot + hubH, zTop + hRun}, false, 0.74f);
        gran.bank({hcx, yBot + hubH, zTop + hRun}, {0, 0, -1}, 1.2f, hRun, yTop - yBot, true, true);
        ctx.addSolid({{hx0, yBot, zTop - 1.2f}, {hx1, yTop + hubH, zTop}, SURF_CONCRETE});
        ctx.addHF(hx0, zTop, hx1, zTop + hRun, HF_LINEAR_Z, yTop + hubH, yBot + hubH, 0.0f, SURF_CONCRETE, false);
        float ex = (side < 0) ? hx1 - 0.03f : hx0 + 0.03f;
        ctx.addEdgeChain({{ex, yTop + hubH + 0.015f, zTop - 1.2f}, {ex, yTop + hubH + 0.015f, zTop},
                          {ex, yBot + hubH + 0.015f, zTop + hRun}}, {0, 1, 0}, EDGE_HUBBA, false);
    }
    ctx.addGap({{x0 + 0.2f, yBot + 0.3f, zTop + 0.2f}, {x1 - 0.2f, yTop + 4.0f, zBot - 0.1f}, gapName, gapScore});
}

void addTree(WorldBuildContext& ctx, const Vec3& p, LotRng& rng, float lo, float hi) {
    world_props::addDeciduousTree(ctx.batcher, -1, p, rng.r(lo, hi), 1000u + (unsigned)rng.i(9000));
    ctx.addSolid({{p.x - 0.22f, p.y, p.z - 0.22f}, {p.x + 0.22f, p.y + 2.6f, p.z + 0.22f}, SURF_WOOD});
}

// Raised lawn planter with a grindable granite kerb all around and trees inside
void addLawnPlanter(WorldBuildContext& ctx, float x0, float z0, float x1, float z1, float y, float h,
                    int trees, LotRng& rng) {
    const float t = 0.45f;
    ctx.addCopingLedge(x0, z0, x1, z0 + t, y, y + h, MAT_MARBLE_PLAZA);
    ctx.addCopingLedge(x0, z1 - t, x1, z1, y, y + h, MAT_MARBLE_PLAZA);
    ctx.addCopingLedge(x0, z0 + t, x0 + t, z1 - t, y, y + h, MAT_MARBLE_PLAZA);
    ctx.addCopingLedge(x1 - t, z0 + t, x1, z1 - t, y, y + h, MAT_MARBLE_PLAZA);
    grassRect(ctx, x0 + t, z0 + t, x1 - t, z1 - t, y + h - 0.06f);
    ctx.addSolid({{x0 + t, y, z0 + t}, {x1 - t, y + h - 0.06f, z1 - t}, SURF_GRASS});
    for (int k = 0; k < trees; k++) {
        float u = (trees == 1) ? 0.5f : k / (float)(trees - 1);
        bool alongX = (x1 - x0) >= (z1 - z0);
        Vec3 p = alongX ? Vec3(lerpf(x0 + 1.6f, x1 - 1.6f, u), y + h - 0.06f, 0.5f * (z0 + z1))
                        : Vec3(0.5f * (x0 + x1), y + h - 0.06f, lerpf(z0 + 1.6f, z1 - 1.6f, u));
        addTree(ctx, p, rng);
    }
}

// Mid-rise with a glazed ground floor, brick upper storeys, window bays and balconies on the south face
void addBrickGlassBlock(WorldBuildContext& ctx, float x0, float z0, float x1, float z1, float baseY,
                        float height, const Vec3& brickTint, LotRng& rng) {
    const float cx = 0.5f * (x0 + x1), cz = 0.5f * (z0 + z1);
    const int cell = spatialCell(cx, cz);
    auto& brick = ctx.batcher.get(cell, MAT_BRICK, true, LOD_MACRO);
    auto& conc  = ctx.batcher.get(cell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
    auto& glass = ctx.batcher.get(cell, MAT_GLASS_TOWER, false, LOD_MACRO);
    auto& steel = ctx.batcher.get(cell, MAT_METAL_STEEL, true, LOD_DETAIL);

    const float groundH = 4.2f, storeyH = 3.3f;
    const int storeys = std::max(2, (int)((height - groundH) / storeyH));
    const float top = baseY + groundH + storeys * storeyH;

    // Recessed glazed ground floor behind concrete columns
    glass.setColor({0.34f, 0.48f, 0.58f}, 1.0f);
    glass.setUVScale(0.22f);
    glass.boxMinMax({x0 + 0.5f, baseY, z0 + 0.5f}, {x1 - 0.5f, baseY + groundH, z1 - 0.5f}, false, 0.80f);
    conc.setColor({0.86f, 0.85f, 0.82f}, 1.0f);
    conc.setUVScale(0.26f);
    const int cols = std::max(3, (int)std::round((x1 - x0) / 4.4f));
    for (int c = 0; c <= cols; c++) {
        float fx = lerpf(x0 + 0.35f, x1 - 0.35f, c / (float)cols);
        for (float fz : {z0 + 0.35f, z1 - 0.35f})
            conc.box({fx, baseY + groundH * 0.5f, fz}, {0.35f, groundH * 0.5f, 0.35f}, false, 0.80f);
    }
    conc.boxMinMax({x0 - 0.25f, baseY + groundH - 0.45f, z0 - 0.25f}, {x1 + 0.25f, baseY + groundH, z1 + 0.25f},
                   true, 0.70f);

    brick.setColor(brickTint, 1.0f);
    brick.setUVScale(0.30f);
    brick.boxMinMax({x0, baseY + groundH, z0}, {x1, top, z1}, false, 0.78f);
    conc.boxMinMax({x0 - 0.2f, top, z0 - 0.2f}, {x1 + 0.2f, top + 0.6f, z1 + 0.2f}, false, 0.88f);

    steel.setColor({0.20f, 0.21f, 0.23f}, 1.0f);
    steel.setUVScale(0.5f);
    const float bay = (x1 - x0) / (float)cols;
    facade::Style look;
    look.pitch = 3.4f;
    look.storey = storeyH;
    facade::windows(ctx.batcher, cell, {{x1, baseY + groundH, cz}, {0, 0, -1}, {1, 0, 0}, z1 - z0, storeys * storeyH}, look, 3u);
    facade::windows(ctx.batcher, cell, {{x0, baseY + groundH, cz}, {0, 0, 1}, {-1, 0, 0}, z1 - z0, storeys * storeyH}, look, 4u);
    for (int s = 0; s < storeys; s++) {
        float fy = baseY + groundH + (s + 0.55f) * storeyH;
        for (int c = 0; c < cols; c++) {
            float fx = x0 + (c + 0.5f) * bay;
            for (float side : {1.0f, -1.0f})
                facade::window(ctx.batcher, cell, {fx, fy, side > 0.0f ? z1 : z0}, {side, 0, 0}, {0, 0, side}, bay * 0.56f, storeyH * 0.60f, (unsigned)(c * 7 + s * 13 + (side > 0.0f)), look);
            // Balcony on alternating bays of the plaza-facing side
            if (((c + s) & 1) == 0) {
                float by = fy - storeyH * 0.36f;
                conc.boxMinMax({fx - bay * 0.42f, by - 0.14f, z1}, {fx + bay * 0.42f, by, z1 + 1.25f}, true, 0.66f);
                steel.boxMinMax({fx - bay * 0.42f, by + 0.95f, z1 + 1.19f}, {fx + bay * 0.42f, by + 1.01f, z1 + 1.25f});
                for (float px : {fx - bay * 0.42f, fx, fx + bay * 0.42f - 0.05f})
                    steel.boxMinMax({px, by, z1 + 1.19f}, {px + 0.05f, by + 0.95f, z1 + 1.25f});
            }
        }
    }
    // Rooftop plant room
    rng.r(-3.0f, 3.0f); // keeps the sequence of everything placed after this block
    facade::roof(ctx.batcher, cell, {cx, top + 0.6f, cz}, {1, 0, 0}, {0, 0, 1}, 0.5f * (x1 - x0) + 0.1f, 0.5f * (z1 - z0) + 0.1f, {0.86f, 0.85f, 0.82f}, 5u);
    ctx.addSolid({{x0, baseY, z0}, {x1, top + 0.6f, z1}, SURF_CONCRETE});
}

void addGlassTower(WorldBuildContext& ctx, float cx, float cz, float w, float h, LotRng& rng) {
    static const Vec3 glassPal[] = {{0.62f, 0.80f, 0.92f}, {0.70f, 0.86f, 0.84f}, {0.58f, 0.68f, 0.84f}};
    static const Vec3 pierPal[] = {{0.90f, 0.87f, 0.80f}, {0.78f, 0.80f, 0.84f}};
    unsigned seed = 77u + (unsigned)rng.i(9000);
    world_props::addSkyscraperTower(ctx.batcher, spatialCell(cx, cz), {cx, 0.0f, cz}, w, w, h,
                                    glassPal[rng.i(3)], pierPal[rng.i(2)], rng.i(3), seed);
    float hw = w * 0.55f;
    ctx.addSolid({{cx - hw, 0.0f, cz - hw}, {cx + hw, h, cz + hw}, SURF_CONCRETE});
}

} // namespace world_lot

namespace {

using namespace world_lot;

// Brick paving bands and dark granite strips that break up the concrete and lead toward the stairs
void pavePlaza(WorldBuildContext& ctx) {
    const Vec3 brick{0.86f, 0.74f, 0.66f};
    for (float x = -84.0f; x <= 84.0f; x += 24.0f)
        paveRect(ctx, x - 1.5f, -199.5f, x + 1.5f, -166.0f, 0.014f, MAT_PAVERS, brick, 0.50f);
    paveRect(ctx, -90.0f, -182.0f, 90.0f, -179.0f, 0.016f, MAT_PAVERS, brick, 0.50f);
    paveRect(ctx, -90.0f, -168.0f, 90.0f, -167.0f, 0.016f, MAT_MARBLE_PLAZA, kGraniteTint, 0.40f);
    for (float x = -72.0f; x <= 72.0f; x += 24.0f)
        paveRect(ctx, x - 1.0f, -235.5f, x + 1.0f, -200.5f, kMidH + 0.014f, MAT_PAVERS, brick, 0.50f);
    paveRect(ctx, -89.5f, -219.0f, 89.5f, -217.0f, kMidH + 0.016f, MAT_MARBLE_PLAZA, kGraniteTint, 0.40f);
    paveRect(ctx, -59.5f, -255.0f, 59.5f, -253.0f, kTopH + 0.014f, MAT_PAVERS, brick, 0.50f);
}

void buildCentralTerraces(WorldBuildContext& ctx, LotRng& rng) {
    ParkBatcher& B = ctx.batcher;
    World& W = ctx.world;

    addTerrace(ctx, -90.0f, -236.0f, 90.0f, -200.0f, 0.0f, kMidH);
    addTerrace(ctx, -60.0f, -274.0f, 60.0f, -236.0f, 0.0f, kTopH);
    pavePlaza(ctx);

    // Lower -> mid: centre 6-stair, two banks, grindable terrace lip in between
    addStairSet(ctx, -9.0f, 9.0f, -200.0f, kMidH, 0.0f, "NORTHSIDE 6-STAIR", 500);
    addBankZ(ctx, -58.0f, -44.0f, -200.0f, -194.5f, kMidH, 0.0f);
    addBankZ(ctx, 44.0f, 58.0f, -200.0f, -194.5f, kMidH, 0.0f);
    for (auto seg : {std::pair<float, float>{-90.0f, -58.0f}, {-44.0f, -10.2f}, {10.2f, 44.0f}, {58.0f, 90.0f}})
        ctx.addEdge({{seg.first, kMidH + 0.01f, -200.0f}, {seg.second, kMidH + 0.01f, -200.0f}, {0, 1, 0},
                     EDGE_LEDGE, -1, -1});
    // Side roll-ins from the wings
    addBankX(ctx, -97.0f, -90.0f, -230.0f, -208.0f, 0.0f, kMidH);
    addBankX(ctx, 90.0f, 97.0f, -230.0f, -208.0f, kMidH, 0.0f);

    // Mid -> upper: two 6-stairs, wide centre bank
    addStairSet(ctx, -42.0f, -30.0f, -236.0f, kTopH, kMidH, "TERRACE WEST 6-STAIR", 500);
    addStairSet(ctx, 30.0f, 42.0f, -236.0f, kTopH, kMidH, "TERRACE EAST 6-STAIR", 500);
    addBankZ(ctx, -12.0f, 12.0f, -236.0f, -230.0f, kTopH, kMidH);
    for (auto seg : {std::pair<float, float>{-60.0f, -43.2f}, {-28.8f, -12.0f}, {12.0f, 28.8f}, {43.2f, 60.0f}})
        ctx.addEdge({{seg.first, kTopH + 0.01f, -236.0f}, {seg.second, kTopH + 0.01f, -236.0f}, {0, 1, 0},
                     EDGE_LEDGE, -1, -1});
    // Upper terrace side drops to the ground: bank on each flank
    addBankX(ctx, -68.0f, -60.0f, -268.0f, -246.0f, 0.0f, kTopH);
    addBankX(ctx, 60.0f, 68.0f, -268.0f, -246.0f, kTopH, 0.0f);

    // Lower plaza: lawn planters as ledges, manual pad, benches
    for (float sx : {-1.0f, 1.0f}) {
        addLawnPlanter(ctx, sx * 30.0f - 8.0f, -190.0f, sx * 30.0f + 8.0f, -185.0f, 0.0f, 0.45f, 3, rng);
        addLawnPlanter(ctx, sx * 72.0f - 8.0f, -178.0f, sx * 72.0f + 8.0f, -172.0f, 0.0f, 0.45f, 3, rng);
        world_props::addSkateBench(B, W, -1, {sx * 16.0f, 0.0f, -176.0f}, 0.0f, 2.8f, true);
        world_props::addSkateBench(B, W, -1, {sx * 52.0f, 0.0f, -188.0f}, PI * 0.5f, 2.8f, true);
        world_props::addStreetlight(B, W, -1, {sx * 44.0f, 0.0f, -170.0f}, PI * 0.5f, 6.8f, false);
        world_props::addStreetlight(B, W, -1, {sx * 86.0f, 0.0f, -192.0f}, PI * 0.5f, 6.8f, false);
        world_props::addTrashBin(ctx, {sx * 22.0f, 0.0f, -171.0f}, 0.0f);
    }
    ctx.addCopingLedge(-6.0f, -178.5f, 6.0f, -175.5f, 0.0f, 0.24f, MAT_MARBLE_PLAZA);   // manual pad
    ctx.addCopingLedge(-3.0f, -177.6f, 3.0f, -176.4f, 0.24f, 0.56f, MAT_MARBLE_PLAZA);  // stacked block on top

    // Mid terrace: long centre ledge, planters, flat bar, low-to-high ledge pair
    ctx.addCopingLedge(-14.0f, -220.6f, 14.0f, -219.8f, kMidH, kMidH + 0.42f, MAT_MARBLE_PLAZA);
    for (float sx : {-1.0f, 1.0f}) {
        addLawnPlanter(ctx, sx * 70.0f - 9.0f, -228.0f, sx * 70.0f + 9.0f, -222.0f, kMidH, 0.50f, 3, rng);
        addLawnPlanter(ctx, sx * 24.0f - 2.5f, -214.0f, sx * 24.0f + 2.5f, -205.0f, kMidH, 0.40f, 2, rng);
        ctx.addCopingLedge(sx * 76.0f - 5.0f, -207.0f, sx * 76.0f + 5.0f, -206.3f, kMidH, kMidH + 0.30f);
        ctx.addCopingLedge(sx * 76.0f - 5.0f, -210.0f, sx * 76.0f + 5.0f, -209.3f, kMidH, kMidH + 0.60f);
        world_props::addStreetlight(B, W, -1, {sx * 50.0f, kMidH, -233.0f}, PI * 0.5f, 6.8f, false);
    }
    ctx.addDeckRail({-6.0f, kMidH, -209.0f}, {6.0f, kMidH, -209.0f}, 0.36f, true);       // flat bar
    world_props::addPoleJam(ctx, {38.0f, kMidH, -226.0f}, 0.0f, 1.05f);

    // Upper terrace: forecourt of the mid-rises with planters and a long bench-height ledge run
    for (float x : {-48.0f, -16.0f, 16.0f, 48.0f})
        addLawnPlanter(ctx, x - 6.0f, -262.0f, x + 6.0f, -258.0f, kTopH, 0.45f, 2, rng);
    ctx.addCopingLedge(-26.0f, -246.4f, -4.0f, -245.6f, kTopH, kTopH + 0.40f, MAT_MARBLE_PLAZA);
    ctx.addCopingLedge(4.0f, -246.4f, 26.0f, -245.6f, kTopH, kTopH + 0.40f, MAT_MARBLE_PLAZA);
    world_props::addSkateBench(B, W, -1, {-34.0f, kTopH, -250.0f}, 0.0f, 2.8f, true);
    world_props::addSkateBench(B, W, -1, {34.0f, kTopH, -250.0f}, 0.0f, 2.8f, true);

    // Buildings: three mid-rises close the lot to the north, slim glass towers behind and beside them
    addBrickGlassBlock(ctx, -58.0f, -296.0f, -22.0f, -274.0f, 0.0f, 24.0f, {0.92f, 0.74f, 0.66f}, rng);
    addBrickGlassBlock(ctx, -16.0f, -298.0f, 16.0f, -274.0f, 0.0f, 31.0f, {0.84f, 0.80f, 0.74f}, rng);
    addBrickGlassBlock(ctx, 22.0f, -296.0f, 58.0f, -274.0f, 0.0f, 21.0f, {0.90f, 0.70f, 0.60f}, rng);
    addGlassTower(ctx, -82.0f, -288.0f, 18.0f, 62.0f, rng);
    addGlassTower(ctx, 84.0f, -286.0f, 18.0f, 48.0f, rng);
}

// West wing: lawn crossed by diagonal-free concrete paths, long kerb ledges, residential mid-rise
void buildWestGreen(WorldBuildContext& ctx, LotRng& rng) {
    ParkBatcher& B = ctx.batcher;
    World& W = ctx.world;
    addBrickGlassBlock(ctx, -182.0f, -296.0f, -146.0f, -274.0f, 0.0f, 18.0f, {0.88f, 0.76f, 0.70f}, rng);
    addBrickGlassBlock(ctx, -140.0f, -296.0f, -108.0f, -276.0f, 0.0f, 27.0f, {0.80f, 0.78f, 0.74f}, rng);

    // Three lawn islands, each a 0.45 m planter: 30-40 m of kerb to grind per side
    addLawnPlanter(ctx, -180.0f, -262.0f, -142.0f, -238.0f, 0.0f, 0.45f, 0, rng);
    addLawnPlanter(ctx, -134.0f, -262.0f, -104.0f, -238.0f, 0.0f, 0.45f, 0, rng);
    addLawnPlanter(ctx, -180.0f, -228.0f, -112.0f, -180.0f, 0.0f, 0.45f, 0, rng);
    const float isl[3][4] = {{-180, -262, -142, -238}, {-134, -262, -104, -238}, {-180, -228, -112, -180}};
    for (const auto& r : isl) {
        int n = (int)((r[2] - r[0]) * (r[3] - r[1]) / 110.0f);
        for (int k = 0; k < n; k++)
            addTree(ctx, {rng.r(r[0] + 3.0f, r[2] - 3.0f), 0.39f, rng.r(r[1] + 3.0f, r[3] - 3.0f)}, rng, 1.3f, 1.9f);
    }
    paveRect(ctx, -186.0f, -234.5f, -100.0f, -231.5f, 0.014f, MAT_PAVERS, {0.86f, 0.74f, 0.66f}, 0.50f);
    for (float x : {-170.0f, -150.0f, -126.0f}) {
        world_props::addSkateBench(B, W, -1, {x, 0.0f, -233.0f}, 0.0f, 2.6f, true);
        world_props::addStreetlight(B, W, -1, {x + 9.0f, 0.0f, -236.5f}, PI * 0.5f, 6.8f, false);
    }
    // Kicker-to-ledge line along the south edge
    addBankX(ctx, -150.0f, -146.5f, -174.0f, -170.0f, 0.0f, 0.55f);
    ctx.addCopingLedge(-144.0f, -172.6f, -132.0f, -171.6f, 0.0f, 0.55f, MAT_MARBLE_PLAZA);
}

// East wing: bank spine with a deck on top, mini ramp, loading-dock style ledges
void buildEastBanks(WorldBuildContext& ctx, LotRng& rng) {
    ParkBatcher& B = ctx.batcher;
    World& W = ctx.world;
    addBrickGlassBlock(ctx, 108.0f, -296.0f, 142.0f, -276.0f, 0.0f, 22.0f, {0.86f, 0.72f, 0.62f}, rng);
    addBrickGlassBlock(ctx, 148.0f, -296.0f, 182.0f, -274.0f, 0.0f, 16.0f, {0.82f, 0.80f, 0.76f}, rng);

    // Spine: bank up, 10 m deck with ledge and rail, bank down
    addBankX(ctx, 116.0f, 123.0f, -258.0f, -226.0f, 0.0f, kMidH);
    addTerrace(ctx, 123.0f, -258.0f, 133.0f, -226.0f, 0.0f, kMidH);
    addBankX(ctx, 133.0f, 140.0f, -258.0f, -226.0f, kMidH, 0.0f);
    ctx.addCopingLedge(127.4f, -252.0f, 128.6f, -240.0f, kMidH, kMidH + 0.36f, MAT_MARBLE_PLAZA);
    ctx.addDeckRail({128.0f, kMidH, -236.0f}, {128.0f, kMidH, -228.0f}, 0.40f, true);
    ctx.addEdge({{123.0f, kMidH + 0.01f, -258.0f}, {133.0f, kMidH + 0.01f, -258.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
    ctx.addEdge({{123.0f, kMidH + 0.01f, -226.0f}, {133.0f, kMidH + 0.01f, -226.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});

    // Dock: 0.9 m platform against the east edge with a bank and two step-down ledges
    addTerrace(ctx, 162.0f, -262.0f, 184.0f, -232.0f, 0.0f, 0.9f);
    addBankX(ctx, 156.0f, 162.0f, -256.0f, -244.0f, 0.0f, 0.9f);
    ctx.addEdge({{162.0f, 0.91f, -262.0f}, {162.0f, 0.91f, -256.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
    ctx.addEdge({{162.0f, 0.91f, -244.0f}, {162.0f, 0.91f, -232.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
    ctx.addEdge({{162.0f, 0.91f, -232.0f}, {184.0f, 0.91f, -232.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
    ctx.addCopingLedge(166.0f, -231.0f, 178.0f, -229.6f, 0.0f, 0.45f, MAT_MARBLE_PLAZA);

    world_props::addWoodHalfpipe(ctx, {150.0f, 0.0f, -194.0f}, PI * 0.5f, 8.0f, 2.0f, 4.0f);
    addLawnPlanter(ctx, 108.0f, -214.0f, 132.0f, -206.0f, 0.0f, 0.45f, 4, rng);
    addLawnPlanter(ctx, 166.0f, -218.0f, 182.0f, -176.0f, 0.0f, 0.45f, 5, rng);
    world_props::addSkateBench(B, W, -1, {120.0f, 0.0f, -180.0f}, 0.0f, 2.8f, true);
    world_props::addPoleJam(ctx, {112.0f, 0.0f, -190.0f}, PI * 0.5f, 1.05f);
    for (float z : {-266.0f, -222.0f, -178.0f})
        world_props::addStreetlight(B, W, -1, {144.0f, 0.0f, z}, 0.0f, 6.8f, false);
    paveRect(ctx, 100.0f, -222.5f, 186.0f, -220.0f, 0.014f, MAT_PAVERS, {0.86f, 0.74f, 0.66f}, 0.50f);
}

} // namespace

void buildNorthsideInfill(WorldBuildContext& ctx) {
    LotRng rng{4201u};
    buildCentralTerraces(ctx, rng);
    buildWestGreen(ctx, rng);
    buildEastBanks(ctx, rng);
}
