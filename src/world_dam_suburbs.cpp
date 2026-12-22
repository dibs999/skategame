// Varnhaven V4 Outer District Builder:
//   - District 7: Varnhaven Hydroelectric Dam & 38m Mountain Spillway (X[-390, -190], Z[-310, -150])
//   - District 9: Sunset Hillside Suburbs & 4 Drained Backyard Pools  (X[+190, +390], Z[-310, -140])
// Strict single-file module implementing buildDamAndSuburbs(WorldBuildContext&).
#include "facade.h"
#include "world_internal.h"
#include "trees.h"
#include "world_props.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace {

constexpr float PLAZA_UV = 0.18f;

// ============================================================================
// SHARED GEOMETRY, CELL-DISTRIBUTION, BOWL & STREET HELPERS
// ============================================================================

// Distribute a continuous MeshBuilder across 8x8 spatial cells by triangle centroid
// so long seamless structures (86m Dam Spillway, 160m Sunset Ridge Drive) have 0.000m
// seam error while still benefiting from per-cell frustum & shadow-cascade culling.
void distributeMeshByCell(const MeshBuilder& src, ParkBatcher& batcher,
                          MatId mat, bool castShadow, BatchLod lod) {
    if (src.v.empty() || src.idx.size() < 3) return;
    for (size_t i = 0; i + 2 < src.idx.size(); i += 3) {
        const Vertex& v0 = src.v[src.idx[i]];
        const Vertex& v1 = src.v[src.idx[i + 1]];
        const Vertex& v2 = src.v[src.idx[i + 2]];
        float mx = (v0.pos.x + v1.pos.x + v2.pos.x) * (1.0f / 3.0f);
        float mz = (v0.pos.z + v1.pos.z + v2.pos.z) * (1.0f / 3.0f);
        MeshBuilder& dst = batcher.get(spatialCell(mx, mz), mat, castShadow, lod);
        unsigned base = (unsigned)dst.v.size();
        dst.v.push_back(v0);
        dst.v.push_back(v1);
        dst.v.push_back(v2);
        dst.idx.push_back(base);
        dst.idx.push_back(base + 1);
        dst.idx.push_back(base + 2);
    }
}

inline Vec3 rayHitRectXZ(const Vec3& center, float angle,
                         float x0, float z0, float x1, float z1, float y = 0.0f) {
    float ca = std::cos(angle);
    float sa = std::sin(angle);
    float tx = 1e9f;
    if (ca > 1e-6f)       tx = (x1 - center.x) / ca;
    else if (ca < -1e-6f) tx = (x0 - center.x) / ca;
    float tz = 1e9f;
    if (sa > 1e-6f)       tz = (z1 - center.z) / sa;
    else if (sa < -1e-6f) tz = (z0 - center.z) / sa;
    float t = std::min(tx, tz);
    return {center.x + ca * t, y, center.z + sa * t};
}

inline void emitDeckTri(MeshBuilder& mb, const Vec3& a, const Vec3& b, const Vec3& c, float uvScale) {
    unsigned ia = mb.vert(a, {0, 1, 0}, a.x * uvScale, -a.z * uvScale, 1.0f);
    unsigned ib = mb.vert(b, {0, 1, 0}, b.x * uvScale, -b.z * uvScale, 1.0f);
    unsigned ic = mb.vert(c, {0, 1, 0}, c.x * uvScale, -c.z * uvScale, 1.0f);
    mb.triFacing(ia, ib, ic, {0, 1, 0});
}

// Triangulates a 100% watertight patio deck connecting a closed BowlDef rim to its
// exact 4m-aligned GroundCutout rectangle [x0, x1] x [z0, z1] at y = bd.center.y.
void emitClosedBowlDeckToRect(MeshBuilder& deck,
                              const BowlDef& bd,
                              int segs,
                              float x0, float z0, float x1, float z1,
                              float uvScale = PLAZA_UV) {
    std::vector<Vec3> rimP(segs + 1), rectQ(segs + 1);
    for (int i = 0; i <= segs; i++) {
        float th = (i == segs) ? 0.0f : (i / (float)segs) * TAU;
        float R = bd.rimRadius(th);
        rimP[i]  = {bd.center.x + std::cos(th) * R, bd.center.y, bd.center.z + std::sin(th) * R};
        rectQ[i] = rayHitRectXZ(bd.center, th, x0, z0, x1, z1, bd.center.y);
    }

    for (int i = 0; i < segs; i++) {
        const Vec3& p0 = rimP[i];
        const Vec3& p1 = rimP[i + 1];
        const Vec3& q0 = rectQ[i];
        const Vec3& q1 = rectQ[i + 1];
        bool sameEdge = (std::fabs(q0.x - q1.x) < 1e-3f) || (std::fabs(q0.z - q1.z) < 1e-3f);
        if (sameEdge) {
            emitDeckTri(deck, p0, q0, q1, uvScale);
            emitDeckTri(deck, p0, q1, p1, uvScale);
        } else {
            float cx = (std::fabs(q0.x - x0) < 1e-2f || std::fabs(q1.x - x0) < 1e-2f) ? x0 : x1;
            float cz = (std::fabs(q0.z - z0) < 1e-2f || std::fabs(q1.z - z0) < 1e-2f) ? z0 : z1;
            Vec3 corner(cx, bd.center.y, cz);
            emitDeckTri(deck, p0, q0, corner, uvScale);
            emitDeckTri(deck, p0, corner, p1, uvScale);
            emitDeckTri(deck, p1, corner, q1, uvScale);
        }
    }
}

// Emits a closed loop of seamlessly linked EDGE_COPING segments with inward/upward normals.
void addClosedCopingEdgeLoop(WorldBuildContext& ctx, const std::vector<Vec3>& pts) {
    const int n = (int)pts.size();
    if (n < 3) return;
    int base = (int)ctx.world.edges().size();
    for (int i = 0; i < n; i++) {
        const Vec3& a = pts[i];
        const Vec3& b = pts[(i + 1) % n];
        Vec3 tang(b.x - a.x, 0.0f, b.z - a.z);
        if (tang.len2() > 1e-8f) tang = tang.normalized();
        else tang = {1.0f, 0.0f, 0.0f};
        Vec3 inward(-tang.z, 0.0f, tang.x);
        Vec3 edgeN = (Vec3(0.0f, 1.0f, 0.0f) + inward * 0.35f).normalized();
        int prev = base + (i + n - 1) % n;
        int next = base + (i + 1) % n;
        ctx.addEdge({a, b, edgeN, EDGE_COPING, prev, next});
    }
}

// Complete watertight drained backyard/dam swimming pool builder:
// Registers 4m-aligned GroundCutout, BowlDef collision, smooth concrete basin,
// glazed MAT_POOL_TILE waterline band (u = tileStart..1.000), watertight patio deck,
// welded bullnose stone coping collar + chrome coping pipe (bowlCopingRing),
// and a closed chained EDGE_COPING loop!
void buildDrainedPool(WorldBuildContext& ctx,
                      const BowlDef& bd,
                      float cutX0, float cutZ0, float cutX1, float cutZ1,
                      int segs,
                      const Vec3& basinTint,
                      const Vec3& tileTint,
                      const Vec3& deckTint,
                      MatId deckMat = MAT_CONCRETE_PLAZA,
                      float tileStartU = 0.855f) {
    ctx.addCutout({cutX0, cutZ0, cutX1, cutZ1});
    ctx.addBowl(bd);

    auto rimR  = [&](float th) { return bd.rimRadius(th); };
    auto rimRp = [&](float th) { return bd.rimRadiusDeriv(th); };

    // Use temporary builders + distributeMeshByCell so pools straddling cell seams stay 100% crack-free
    MeshBuilder bowlConc, tileBand, deckMb, copingStone, copingPipe;

    bowlConc.setColor(basinTint, 1.0f);
    bowlConc.setUVScale(0.32f);
    bowlConc.curvedBowl(bd.center, rimR, rimRp, bd.depth, bd.transW, bd.curveK,
                        segs, 12, 0.0f, tileStartU, true, 0.0f, TAU);

    tileBand.setColor(tileTint, 1.0f);
    tileBand.setUVScale(0.95f);
    tileBand.curvedBowl(bd.center, rimR, rimRp, bd.depth, bd.transW, bd.curveK,
                        segs, 4, tileStartU, 1.000f, false, 0.0f, TAU);

    deckMb.setColor(deckTint, 1.0f);
    deckMb.setUVScale(PLAZA_UV);
    emitClosedBowlDeckToRect(deckMb, bd, segs, cutX0, cutZ0, cutX1, cutZ1, PLAZA_UV);

    copingStone.setColor({0.95f, 0.93f, 0.88f}, 1.0f);
    copingStone.setUVScale(0.65f);
    copingPipe.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
    copingPipe.setUVScale(1.0f);
    std::vector<Vec3> copingPts;
    copingStone.bowlCopingRing(bd.center, rimR, rimRp, segs,
                               &copingPipe, 0.044f, 0.44f, 0.056f,
                               0.0f, TAU, true, &copingPts);
    addClosedCopingEdgeLoop(ctx, copingPts);

    distributeMeshByCell(bowlConc,    ctx.batcher, MAT_CONCRETE_BOWL, false, LOD_MACRO);
    distributeMeshByCell(tileBand,    ctx.batcher, MAT_POOL_TILE,     false, LOD_MACRO);
    distributeMeshByCell(deckMb,      ctx.batcher, deckMat,           false, LOD_MACRO);
    distributeMeshByCell(copingStone, ctx.batcher, MAT_ARCH_CONCRETE, true,  LOD_OBSTACLE);
    distributeMeshByCell(copingPipe,  ctx.batcher, MAT_METAL_CHROME,  true,  LOD_OBSTACLE);
}

// Smooth linear concrete/asphalt bank along X (y0 at x0 -> y1 at x1) + HF_LINEAR_X collision.
void addBankX(WorldBuildContext& ctx,
              float x0, float x1, float z0, float z1,
              float y0, float y1,
              MatId mat, const Vec3& tint, bool backWall = false) {
    float cx = 0.5f * (x0 + x1), cz = 0.5f * (z0 + z1);
    int cell = spatialCell(cx, cz);
    auto& mb = ctx.batcher.get(cell, mat, true, LOD_OBSTACLE);
    mb.setColor(tint, 1.0f);
    mb.setUVScale(0.36f);
    float run = std::max(0.1f, x1 - x0);
    float w   = std::max(0.1f, z1 - z0);
    if (y1 >= y0) {
        mb.bank({x0, y0, cz}, { 1.0f, 0.0f, 0.0f}, w, run, y1 - y0, true, backWall);
    } else {
        mb.bank({x1, y1, cz}, {-1.0f, 0.0f, 0.0f}, w, run, y0 - y1, true, backWall);
    }
    ctx.addHF(x0, z0, x1, z1, HF_LINEAR_X, y0, y1, 0.0f,
              mat == MAT_ASPHALT ? SURF_ASPHALT : SURF_CONCRETE, false);
}

// Smooth linear concrete/asphalt bank along Z (y0 at z0 -> y1 at z1) + HF_LINEAR_Z collision.
void addBankZ(WorldBuildContext& ctx,
              float x0, float x1, float z0, float z1,
              float y0, float y1,
              MatId mat, const Vec3& tint, bool backWall = false) {
    float cx = 0.5f * (x0 + x1), cz = 0.5f * (z0 + z1);
    int cell = spatialCell(cx, cz);
    auto& mb = ctx.batcher.get(cell, mat, true, LOD_OBSTACLE);
    mb.setColor(tint, 1.0f);
    mb.setUVScale(0.36f);
    float run = std::max(0.1f, z1 - z0);
    float w   = std::max(0.1f, x1 - x0);
    if (y1 >= y0) {
        mb.bank({cx, y0, z0}, {0.0f, 0.0f,  1.0f}, w, run, y1 - y0, true, backWall);
    } else {
        mb.bank({cx, y1, z1}, {0.0f, 0.0f, -1.0f}, w, run, y0 - y1, true, backWall);
    }
    ctx.addHF(x0, z0, x1, z1, HF_LINEAR_Z, y0, y1, 0.0f,
              mat == MAT_ASPHALT ? SURF_ASPHALT : SURF_CONCRETE, false);
}

// Chained cylindrical chrome handrail + stanchions + linked EDGE_RAIL chain.
void addChainedHandrail(WorldBuildContext& ctx,
                        const std::vector<Vec3>& pts,
                        const std::vector<float>& footYs,
                        float radius = 0.042f,
                        EdgeType edgeType = EDGE_RAIL) {
    if (pts.size() < 2 || pts.size() != footYs.size()) return;
    for (size_t i = 0; i + 1 < pts.size(); i++) {
        Vec3 mid = (pts[i] + pts[i + 1]) * 0.5f;
        auto& chrom = ctx.batcher.getAt(mid.x, mid.z, MAT_METAL_CHROME, true, LOD_OBSTACLE);
        chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        chrom.setUVScale(1.0f);
        int midPosts = std::max(0, (int)std::floor((pts[i + 1] - pts[i]).len() / 3.8f) - 1);
        chrom.tubeRail(pts[i], pts[i + 1], radius, footYs[i], footYs[i + 1],
                       midPosts, 10, (i == 0), (i + 2 == pts.size()));
    }
    std::vector<Vec3> ePts = pts;
    for (auto& p : ePts) p.y += 0.012f;
    ctx.addEdgeChain(ePts, {0, 1, 0}, edgeType, false);
}

// Emits a chunked MAT_ROAD_MARKED asphalt boulevard strip matching world.cpp's exact UV mapping
// (U across road width, V tiled 1:1 along travel direction, flush yTop = 0.012f).
void emitMarkedRoadStrip(WorldBuildContext& ctx, float x0, float z0, float x1, float z1, bool alongX) {
    const float chunk = 32.0f;
    const float yTop  = 0.012f;
    const float yBot  = -0.02f;
    if (alongX) {
        float roadW  = std::max(1.0f, z1 - z0);
        float vScale = 1.0f / roadW;
        float zMid   = 0.5f * (z0 + z1);
        for (float x = x0; x < x1 - 0.05f; x += chunk) {
            float xn = std::min(x + chunk, x1);
            int cell = spatialCell(0.5f * (x + xn), zMid);
            auto& road = ctx.batcher.get(cell, MAT_ROAD_MARKED, false, LOD_MACRO);
            road.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            float v0 = (x - x0) * vScale;
            float v1 = (xn - x0) * vScale;
            road.quadUV({x,  yTop, z0}, {x,  yTop, z1},
                        {xn, yTop, z1}, {xn, yTop, z0},
                        {0, 1, 0}, {0.0f, v0}, {1.0f, v0}, {1.0f, v1}, {0.0f, v1},
                        0.96f, 0.96f, 0.96f, 0.96f);
            road.quadUV({x, yBot, z0}, {xn, yBot, z0}, {xn, yTop, z0}, {x, yTop, z0},
                        {0, 0, -1}, {0.0f, v0}, {0.0f, v1}, {0.02f, v1}, {0.02f, v0},
                        0.82f, 0.82f, 0.95f, 0.95f);
            road.quadUV({xn, yBot, z1}, {x, yBot, z1}, {x, yTop, z1}, {xn, yTop, z1},
                        {0, 0, 1}, {0.98f, v1}, {0.98f, v0}, {1.0f, v0}, {1.0f, v1},
                        0.82f, 0.82f, 0.95f, 0.95f);
        }
    } else {
        float roadW  = std::max(1.0f, x1 - x0);
        float vScale = 1.0f / roadW;
        float xMid   = 0.5f * (x0 + x1);
        for (float z = z0; z < z1 - 0.05f; z += chunk) {
            float zn = std::min(z + chunk, z1);
            int cell = spatialCell(xMid, 0.5f * (z + zn));
            auto& road = ctx.batcher.get(cell, MAT_ROAD_MARKED, false, LOD_MACRO);
            road.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            float v0 = (z - z0) * vScale;
            float v1 = (zn - z0) * vScale;
            road.quadUV({x0, yTop, z},  {x1, yTop, z},
                        {x1, yTop, zn}, {x0, yTop, zn},
                        {0, 1, 0}, {0.0f, v0}, {1.0f, v0}, {1.0f, v1}, {0.0f, v1},
                        0.96f, 0.96f, 0.96f, 0.96f);
            road.quadUV({x0, yBot, zn}, {x0, yBot, z}, {x0, yTop, z}, {x0, yTop, zn},
                        {-1, 0, 0}, {0.0f, v1}, {0.0f, v0}, {0.02f, v0}, {0.02f, v1},
                        0.82f, 0.82f, 0.95f, 0.95f);
            road.quadUV({x1, yBot, z}, {x1, yBot, zn}, {x1, yTop, zn}, {x1, yTop, z},
                        {1, 0, 0}, {0.98f, v0}, {0.98f, v1}, {1.0f, v1}, {1.0f, v0},
                        0.82f, 0.82f, 0.95f, 0.95f);
        }
    }
    ctx.addHF(x0, z0, x1, z1, HF_LINEAR_X, yTop, yTop, 0.0f, SURF_ASPHALT, false);
}

void emitAsphaltIntersection(WorldBuildContext& ctx, float x0, float z0, float x1, float z1) {
    int cell = spatialCell(0.5f * (x0 + x1), 0.5f * (z0 + z1));
    auto& asph = ctx.batcher.get(cell, MAT_ASPHALT, false, LOD_MACRO);
    asph.setColor({0.95f, 0.95f, 0.96f}, 1.0f);
    asph.setUVScale(0.11f);
    asph.bevelBoxMinMax({x0, -0.02f, z0}, {x1, 0.012f, z1}, 0.01f, false, 0.92f);
    ctx.addHF(x0, z0, x1, z1, HF_LINEAR_X, 0.012f, 0.012f, 0.0f, SURF_ASPHALT, false);
}

// Emits a grindable suburban street curb segment with flush roll-up aprons at both ends.
void addCurbSegment(WorldBuildContext& ctx, float x0, float z0, float x1, float z1, bool alongX,
                    MatId mat = MAT_CONCRETE_PLAZA, float h = 0.16f) {
    float cx = 0.5f * (x0 + x1), cz = 0.5f * (z0 + z1);
    int cell = spatialCell(cx, cz);
    auto& mb = ctx.batcher.get(cell, mat, true, LOD_OBSTACLE);
    mb.setColor({0.95f, 0.94f, 0.91f}, 1.0f);
    mb.setUVScale(0.45f);
    mb.bevelBoxMinMax({x0, 0.0f, z0}, {x1, h, z1}, 0.022f, false, 0.78f);
    ctx.addSolid({{x0, 0.0f, z0}, {x1, h, z1}, SURF_CONCRETE});
    if (alongX) {
        mb.bank({x0 - 0.70f, 0.0f, cz}, { 1.0f, 0.0f, 0.0f}, z1 - z0, 0.70f, h, true, false);
        mb.bank({x1 + 0.70f, 0.0f, cz}, {-1.0f, 0.0f, 0.0f}, z1 - z0, 0.70f, h, true, false);
        ctx.addHF(x0 - 0.70f, z0, x0, z1, HF_LINEAR_X, 0.0f, h, 0.0f, SURF_CONCRETE, false);
        ctx.addHF(x1, z0, x1 + 0.70f, z1, HF_LINEAR_X, h, 0.0f, 0.0f, SURF_CONCRETE, false);
        ctx.addEdge({{x0, h + 0.01f, z0}, {x1, h + 0.01f, z0}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        ctx.addEdge({{x0, h + 0.01f, z1}, {x1, h + 0.01f, z1}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
    } else {
        mb.bank({cx, 0.0f, z0 - 0.70f}, {0.0f, 0.0f,  1.0f}, x1 - x0, 0.70f, h, true, false);
        mb.bank({cx, 0.0f, z1 + 0.70f}, {0.0f, 0.0f, -1.0f}, x1 - x0, 0.70f, h, true, false);
        ctx.addHF(x0, z0 - 0.70f, x1, z0, HF_LINEAR_Z, 0.0f, h, 0.0f, SURF_CONCRETE, false);
        ctx.addHF(x0, z1, x1, z1 + 0.70f, HF_LINEAR_Z, h, 0.0f, 0.0f, SURF_CONCRETE, false);
        ctx.addEdge({{x0, h + 0.01f, z0}, {x0, h + 0.01f, z1}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        ctx.addEdge({{x1, h + 0.01f, z0}, {x1, h + 0.01f, z1}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
    }
}

// Exact floodlight placement helper (visual tower + exact point-light registration).
void addExactFloodlight(WorldBuildContext& ctx, const Vec3& towerBase,
                        const Vec3& exactLightPos, float yaw, float poleH) {
    world_props::addFloodlightTower(ctx.batcher, ctx.world, -1, towerBase, yaw, poleH, false);
    ctx.addFloodlight(exactLightPos);
}

// Classic California wooden post curbside mailbox (LOD_DETAIL).
void addSuburbanMailbox(WorldBuildContext& ctx, const Vec3& pos, float yaw, const Vec3& boxTint) {
    int cell = spatialCell(pos.x, pos.z);
    auto& wood  = ctx.batcher.get(cell, MAT_WOOD_SLAT, true, LOD_DETAIL);
    auto& steel = ctx.batcher.get(cell, MAT_METAL_STEEL, true, LOD_DETAIL);
    auto& red   = ctx.batcher.get(cell, MAT_CURB_RED, false, LOD_DETAIL);
    Vec3 fwd = fwdFromYaw(yaw), rgt = rightFromYaw(yaw), up(0, 1, 0);
    auto pt = [&](float x, float y, float z) { return pos + fwd * x + up * y + rgt * z; };

    wood.setColor({0.84f, 0.78f, 0.68f}, 1.0f);
    wood.setUVScale(1.0f);
    wood.orientedBox(pt(0.0f, 0.54f, 0.0f), fwd, up, rgt, {0.06f, 0.54f, 0.06f}, false, 0.74f);
    wood.orientedBox(pt(0.10f, 0.96f, 0.0f), fwd, up, rgt, {0.20f, 0.045f, 0.055f}, true, 0.86f);

    steel.setColor(boxTint, 1.0f);
    steel.orientedBox(pt(0.12f, 1.12f, 0.0f), fwd, up, rgt, {0.24f, 0.11f, 0.11f}, true, 0.90f);
    steel.cylinder(pt(-0.12f, 1.22f, 0.0f), pt(0.36f, 1.22f, 0.0f), 0.11f, 8, true);

    red.setColor({0.95f, 0.18f, 0.16f}, 1.0f);
    red.orientedBox(pt(0.18f, 1.22f, 0.125f), fwd, up, rgt, {0.025f, 0.09f, 0.012f}, true, 0.95f);

    ctx.addSolid({{pos.x - 0.22f, pos.y, pos.z - 0.22f},
                  {pos.x + 0.22f, pos.y + 1.25f, pos.z + 0.22f}, SURF_WOOD});
}

// Schoolyard Wooden Picnic Table (grindable tabletop AND twin benches!).
void addSchoolPicnicTable(WorldBuildContext& ctx, const Vec3& pos, float yaw) {
    int cell = spatialCell(pos.x, pos.z);
    auto& wood  = ctx.batcher.get(cell, MAT_WOOD_SLAT, true, LOD_OBSTACLE);
    auto& steel = ctx.batcher.get(cell, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    Vec3 fwd = fwdFromYaw(yaw), rgt = rightFromYaw(yaw), up(0, 1, 0);
    auto pt = [&](float x, float y, float z) { return pos + fwd * x + up * y + rgt * z; };

    const float halfL = 1.35f;
    const float topH  = 0.76f;
    const float seatH = 0.44f;

    wood.setColor({0.84f, 0.68f, 0.48f}, 1.0f);
    wood.setUVScale(0.9f);
    // Tabletop planks (y = 0.76m)
    wood.orientedBox(pt(0.0f, topH - 0.025f, 0.0f), fwd, up, rgt, {halfL, 0.025f, 0.42f}, true, 0.92f);
    // Twin side bench seats (y = 0.44m)
    for (float sz : {-0.68f, 0.68f}) {
        wood.orientedBox(pt(0.0f, seatH - 0.022f, sz), fwd, up, rgt, {halfL, 0.022f, 0.17f}, true, 0.88f);
    }

    // Galvanized steel A-frame leg brackets
    steel.setColor({0.34f, 0.37f, 0.42f}, 1.0f);
    for (float sx : {-0.92f, 0.92f}) {
        steel.cylinder(pt(sx, 0.0f, -0.78f), pt(sx, topH - 0.04f, -0.30f), 0.030f, 6, true);
        steel.cylinder(pt(sx, 0.0f,  0.78f), pt(sx, topH - 0.04f,  0.30f), 0.030f, 6, true);
        steel.cylinder(pt(sx, seatH - 0.04f, -0.78f), pt(sx, seatH - 0.04f, 0.78f), 0.028f, 6, true);
    }

    // Stepped axis-aligned solid boxes (only strictly for near-cardinal placements used below!)
    float ca = std::fabs(fwd.x), sa = std::fabs(fwd.z);
    float tx = ca * halfL + sa * 0.42f;
    float tz = sa * halfL + ca * 0.42f;
    ctx.addSolid({{pos.x - tx, pos.y, pos.z - tz}, {pos.x + tx, pos.y + topH, pos.z + tz}, SURF_WOOD});
    // Seat ledges (44cm)
    float bx = ca * halfL + sa * 0.86f;
    float bz = sa * halfL + ca * 0.86f;
    ctx.addSolid({{pos.x - bx, pos.y, pos.z - bz}, {pos.x + bx, pos.y + seatH, pos.z + bz}, SURF_WOOD});

    // 4 Crisp grind edges (2 tabletop rims + 2 outer bench edges!)
    ctx.addEdge({pt(-halfL, topH + 0.014f,  0.42f), pt(halfL, topH + 0.014f,  0.42f), up, EDGE_LEDGE, -1, -1});
    ctx.addEdge({pt(-halfL, topH + 0.014f, -0.42f), pt(halfL, topH + 0.014f, -0.42f), up, EDGE_LEDGE, -1, -1});
    ctx.addEdge({pt(-halfL, seatH + 0.014f,  0.85f), pt(halfL, seatH + 0.014f,  0.85f), up, EDGE_LEDGE, -1, -1});
    ctx.addEdge({pt(-halfL, seatH + 0.014f, -0.85f), pt(halfL, seatH + 0.014f, -0.85f), up, EDGE_LEDGE, -1, -1});
}

// Schoolyard Basketball Hoop (steel gooseneck stanchion, acrylic backboard, orange rim & net).
void addBasketballHoop(WorldBuildContext& ctx, const Vec3& basePos, float faceYaw) {
    int cell = spatialCell(basePos.x, basePos.z);
    auto& steel = ctx.batcher.get(cell, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    auto& glass = ctx.batcher.get(cell, MAT_MARBLE_PLAZA, true, LOD_OBSTACLE);
    auto& red   = ctx.batcher.get(cell, MAT_CURB_RED, true, LOD_DETAIL);
    auto& net   = ctx.batcher.get(cell, MAT_CHAINLINK, false, LOD_DETAIL);
    Vec3 fwd = fwdFromYaw(faceYaw), rgt = rightFromYaw(faceYaw), up(0, 1, 0);
    auto pt = [&](float x, float y, float z) { return basePos + fwd * x + up * y + rgt * z; };

    steel.setColor({0.26f, 0.29f, 0.34f}, 1.0f);
    steel.cylinder(pt(0.0f, 0.0f, 0.0f), pt(0.0f, 3.65f, 0.0f), 0.095f, 10, true);
    steel.cylinder(pt(0.0f, 3.60f, 0.0f), pt(1.05f, 3.40f, 0.0f), 0.075f, 8, true);
    steel.cylinder(pt(0.0f, 2.85f, 0.0f), pt(0.95f, 3.32f, 0.0f), 0.042f, 6, true);

    // Backboard
    glass.setColor({0.95f, 0.96f, 0.98f}, 1.0f);
    glass.orientedBox(pt(1.08f, 3.45f, 0.0f), fwd, up, rgt, {0.035f, 0.56f, 0.92f}, true, 0.94f);
    // Shooter square & orange hoop rim
    red.setColor({0.96f, 0.34f, 0.14f}, 1.0f);
    red.orientedBox(pt(1.12f, 3.30f, 0.0f), fwd, up, rgt, {0.010f, 0.22f, 0.30f}, false, 0.96f);
    Vec3 rimC = pt(1.36f, 3.05f, 0.0f);
    const int rimSegs = 12;
    const float rimR = 0.24f;
    for (int i = 0; i < rimSegs; i++) {
        float a0 = (i / (float)rimSegs) * TAU;
        float a1 = ((i + 1) / (float)rimSegs) * TAU;
        Vec3 p0 = rimC + fwd * (std::cos(a0) * rimR) + rgt * (std::sin(a0) * rimR);
        Vec3 p1 = rimC + fwd * (std::cos(a1) * rimR) + rgt * (std::sin(a1) * rimR);
        red.cylinder(p0, p1, 0.016f, 6, false);
    }
    net.setColor({0.96f, 0.96f, 0.96f}, 0.95f);
    net.cylinderTaper(rimC - Vec3(0, 0.42f, 0), rimC, 0.14f, 0.23f, 10, false, false);

    ctx.addSolid({{basePos.x - 0.16f, basePos.y, basePos.z - 0.16f},
                  {basePos.x + 0.16f, basePos.y + 3.65f, basePos.z + 0.16f}, SURF_METAL});
}

// Sculpted California sandstone cliff bluff mass (MAT_CLIFF_ROCK + grassy crest).
void addMountainCliffBluff(ParkBatcher& batcher, const Vec3& center,
                           float rx, float ry, float rz,
                           const Vec3& rockTint, const Vec3& capTint,
                           unsigned seed, bool solidClip = false, WorldBuildContext* ctx = nullptr) {
    int cell = spatialCell(center.x, center.z);
    auto& cliff = batcher.get(cell, MAT_CLIFF_ROCK, true, LOD_MACRO);
    auto& grass = batcher.get(cell, MAT_GRASS, false, LOD_MACRO);
    cliff.setColor(rockTint, 1.0f);
    cliff.setUVScale(0.055f);

    const int segA = 14;
    const int rings = 5;
    std::vector<float> angJit(segA);
    for (int i = 0; i < segA; i++) {
        angJit[i] = 0.86f + randf(seed) * 0.26f;
    }

    auto evalPt = [&](int i, int j) -> Vec3 {
        int ia = ((i % segA) + segA) % segA;
        float a = (ia / (float)segA) * TAU;
        float u = j / (float)rings;
        // Steep stratified cliff flanks tapering to plateau top
        float radFrac = lerpf(1.0f, 0.42f, std::pow(u, 1.35f));
        float h = ry * std::sin(u * PI * 0.5f);
        float jit = lerpf(angJit[ia], 1.0f, u * 0.45f);
        return {
            center.x + std::cos(a) * rx * radFrac * jit,
            center.y + h,
            center.z + std::sin(a) * rz * radFrac * jit
        };
    };

    const size_t firstRock = cliff.idx.size(), firstTurf = grass.idx.size();
    unsigned base0 = (unsigned)cliff.v.size();
    for (int j = 0; j <= rings; j++) {
        float u = j / (float)rings;
        float ao = lerpf(0.70f, 0.98f, u);
        for (int i = 0; i <= segA; i++) {
            Vec3 p = evalPt(i, j);
            float a = ((i % segA) / (float)segA) * TAU;
            Vec3 n = Vec3(std::cos(a) * 0.82f, 0.57f, std::sin(a) * 0.82f).normalized();
            cliff.vert(p, n, (i / (float)segA) * TAU * 0.5f * (rx + rz) * 0.055f,
                       u * ry * 0.085f, ao);
        }
    }
    for (int j = 0; j < rings; j++) {
        for (int i = 0; i < segA; i++) {
            unsigned a0 = base0 + j * (segA + 1) + i;
            unsigned a1 = a0 + 1;
            unsigned b0 = a0 + (segA + 1);
            unsigned b1 = b0 + 1;
            Vec3 nRef = (cliff.v[a0].norm + cliff.v[b1].norm).normalized();
            cliff.triFacing(a0, a1, b1, nRef);
            cliff.triFacing(a0, b1, b0, nRef);
        }
    }

    // Lush mountain grass plateau cap on top of cliff
    grass.setColor(capTint, 1.0f);
    grass.setUVScale(0.08f);
    Vec3 topC(center.x, center.y + ry + 0.15f, center.z);
    unsigned tc = grass.vert(topC, {0, 1, 0}, topC.x * 0.08f, -topC.z * 0.08f, 1.0f);
    unsigned tr = (unsigned)grass.v.size();
    for (int i = 0; i <= segA; i++) {
        Vec3 p = evalPt(i, rings);
        grass.vert(p, {0, 1, 0}, p.x * 0.08f, -p.z * 0.08f, 0.92f);
    }
    for (int i = 0; i < segA; i++) {
        grass.triFacing(tc, tr + i, tr + i + 1, {0, 1, 0});
    }
    const float rough = std::min(4.2f, 0.30f * std::min(rx, rz));
    trees::crag(cliff, firstRock, 2.2f, rough);
    trees::crag(grass, firstTurf, 2.2f, rough);

    if (solidClip && ctx) {
        ctx->addSolid({{center.x - rx * 0.65f, center.y, center.z - rz * 0.65f},
                       {center.x + rx * 0.65f, center.y + ry, center.z + rz * 0.65f}, SURF_CONCRETE});
    }
}

// ============================================================================
// DISTRICT 7: THE VARNHAVEN DAM & 38m MOUNTAIN SPILLWAY
//             Bounds: X[-390, -190], Z[-310, -150]
// ============================================================================
void buildDistrict7VarnhavenDam(WorldBuildContext& ctx) {
    ParkBatcher& B = ctx.batcher;
    World& W = ctx.world;

    // ------------------------------------------------------------------------
    // 7A. TOWERING 38m HYDROELECTRIC CONCRETE DAM WALL & CREST ROADWAY
    //     Z[-294, -278], X[-376, -204], Crest Deck at y = +38.00m
    //     Warp #7: (-290.0, 38.0, -286.0), yaw = +PI/2 (looking South down Spillway!)
    // ------------------------------------------------------------------------
    const float damCrestY = 38.0f;
    const float damX0 = -376.0f, damX1 = -204.0f;
    const float damZ0 = -294.0f, damZ1 = -278.0f;
    const float spillCX = -290.0f;
    const float spillHalfClear = 16.5f; // X[-306.5, -273.5] open for 38m curved Spillway!

    {
        // Split Dam Crest Roadway cleanly across Cell col 0 ([-400,-300]) and col 1 ([-300,-200])
        auto emitDamCrestSpan = [&](float sx0, float sx1) {
            int cell = spatialCell(0.5f * (sx0 + sx1), -286.0f);
            auto& arch  = B.get(cell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
            auto& road  = B.get(cell, MAT_ASPHALT, true, LOD_MACRO);
            auto& plaza = B.get(cell, MAT_CONCRETE_PLAZA, true, LOD_MACRO);

            // Solid monumental concrete dam wall body below the crest roadway (y = 0..37.98)
            arch.setColor({0.84f, 0.83f, 0.80f}, 1.0f);
            arch.setUVScale(0.14f);
            arch.bevelBoxMinMax({sx0, 0.0f, damZ0}, {sx1, damCrestY - 0.02f, damZ1}, 0.16f, false, 0.66f);

            // Crest road deck (Z[-291.5, -280.5]) + flanking concrete sidewalks (Z[-294,-291.5] & [-280.5,-278])
            road.setColor({0.94f, 0.94f, 0.96f}, 1.0f);
            road.setUVScale(0.12f);
            road.quad({sx0, damCrestY, -291.5f}, {sx0, damCrestY, -280.5f},
                      {sx1, damCrestY, -280.5f}, {sx1, damCrestY, -291.5f}, {0, 1, 0});

            plaza.setColor({0.93f, 0.92f, 0.89f}, 1.0f);
            plaza.setUVScale(0.28f);
            plaza.quad({sx0, damCrestY + 0.005f, damZ0},   {sx0, damCrestY + 0.005f, -291.5f},
                       {sx1, damCrestY + 0.005f, -291.5f}, {sx1, damCrestY + 0.005f, damZ0}, {0, 1, 0});
            plaza.quad({sx0, damCrestY + 0.005f, -280.5f}, {sx0, damCrestY + 0.005f, damZ1},
                       {sx1, damCrestY + 0.005f, damZ1},   {sx1, damCrestY + 0.005f, -280.5f}, {0, 1, 0});
        };
        emitDamCrestSpan(damX0, -300.0f);
        emitDamCrestSpan(-300.0f, damX1);

        // Authoritative Dam Crest SolidBox (snaps Warp #7 (-290, 38.0, -286) cleanly!)
        ctx.addSolid({{damX0, 0.0f, damZ0}, {damX1, damCrestY, damZ1}, SURF_CONCRETE});

        // Double-yellow dam crest highway stripe + concrete parapet curbs along North edge
        for (float x = damX0 + 4.0f; x < damX1 - 4.0f; x += 28.0f) {
            float xn = std::min(x + 28.0f, damX1 - 4.0f);
            int cell = spatialCell(0.5f * (x + xn), -286.0f);
            auto& yel = B.get(cell, MAT_CURB_YELLOW, false, LOD_DETAIL);
            yel.setColor({0.98f, 0.86f, 0.22f}, 0.95f);
            for (float dz : {-0.14f, 0.14f}) {
                yel.quad({x, damCrestY + 0.015f, -286.0f + dz - 0.05f},
                         {x, damCrestY + 0.015f, -286.0f + dz + 0.05f},
                         {xn, damCrestY + 0.015f, -286.0f + dz + 0.05f},
                         {xn, damCrestY + 0.015f, -286.0f + dz - 0.05f}, {0, 1, 0});
            }
        }

        // North Reservoir Parapet Concrete Wall + Scenic Grindable Chrome Dam Crest Railings
        ctx.addCopingLedge(damX0, damZ0, damX1, damZ0 + 0.85f, damCrestY, damCrestY + 0.65f,
                           MAT_ARCH_CONCRETE, true, EDGE_LEDGE, LOD_OBSTACLE);
        ctx.addDeckRail({damX0 + 1.0f, damCrestY + 0.65f, damZ0 + 0.42f},
                        {damX1 - 1.0f, damCrestY + 0.65f, damZ0 + 0.42f}, 0.72f, true, LOD_OBSTACLE);

        // South Dam Overlook Parapets & Railings flanking the wide open 32m Spillway Drop-In mouth!
        // West wing: X[-368, -307] (leaves X[-376, -368] open for West Switchback Staircase entry!)
        ctx.addCopingLedge(-368.0f, damZ1 - 0.85f, -307.0f, damZ1, damCrestY, damCrestY + 0.55f,
                           MAT_ARCH_CONCRETE, true, EDGE_LEDGE, LOD_OBSTACLE);
        ctx.addDeckRail({-367.5f, damCrestY + 0.55f, damZ1 - 0.42f},
                        {-307.5f, damCrestY + 0.55f, damZ1 - 0.42f}, 0.72f, true, LOD_OBSTACLE);
        // East wing: X[-273, -214] (leaves X[-214, -206] open for High Dam Catwalk stairs!)
        ctx.addCopingLedge(-273.0f, damZ1 - 0.85f, -214.0f, damZ1, damCrestY, damCrestY + 0.55f,
                           MAT_ARCH_CONCRETE, true, EDGE_LEDGE, LOD_OBSTACLE);
        ctx.addDeckRail({-272.5f, damCrestY + 0.55f, damZ1 - 0.42f},
                        {-214.5f, damCrestY + 0.55f, damZ1 - 0.42f}, 0.72f, true, LOD_OBSTACLE);

        // Sloped Concrete Downstream Dam Buttress Wall & Heavy Vertical Buttress Piers!
        // Strictly West (X[-376, -306.5]) and East (X[-273.5, -204]) of the Spillway channel!
        auto emitDamButtressWing = [&](float wx0, float wx1) {
            int cell = spatialCell(0.5f * (wx0 + wx1), -262.0f);
            auto& arch = B.get(cell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
            arch.setColor({0.82f, 0.81f, 0.77f}, 1.0f);
            arch.setUVScale(0.11f);
            // Sweeping 38m->0m sloped monumental dam apron (Z = -278 -> -248)
            float w = wx1 - wx0;
            float cx = 0.5f * (wx0 + wx1);
            arch.bank({cx, 0.0f, -248.0f}, {0.0f, 0.0f, -1.0f}, w, 30.0f, damCrestY, true, false);
            // Solid stepped concrete core behind sloped dam face (prevents walking through dam wall!)
            ctx.addSolid({{wx0, 0.0f, -278.0f}, {wx1, 26.0f, -264.0f}, SURF_CONCRETE});
            ctx.addSolid({{wx0, 0.0f, -264.0f}, {wx1, 12.0f, -254.0f}, SURF_CONCRETE});

            // Heavy vertical architectural buttress ribs every 14m across the dam face
            arch.setColor({0.76f, 0.75f, 0.72f}, 1.0f);
            for (float px = wx0 + 6.0f; px <= wx1 - 6.0f; px += 14.0f) {
                arch.bank({px, 0.0f, -245.5f}, {0.0f, 0.0f, -1.0f}, 2.8f, 32.5f, damCrestY, true, false);
            }
        };
        emitDamButtressWing(damX0, spillCX - spillHalfClear); // West dam wing
        emitDamButtressWing(spillCX + spillHalfClear, damX1); // East dam wing

        // Twin Monumental Art-Deco Concrete Hydroelectric Intake Towers flanking the Spillway Crest!
        // Positioned at X = -322 and X = -258, Z[-294, -287] (strictly North of the central road & Warp #7!)
        for (float tx : {-322.0f, -258.0f}) {
            int cell = spatialCell(tx, -291.0f);
            auto& arch  = B.get(cell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
            auto& glass = B.get(cell, MAT_GLASS, false, LOD_OBSTACLE);
            auto& steel = B.get(cell, MAT_METAL_STEEL, true, LOD_OBSTACLE);
            auto& lamp  = B.getLamp(cell, MAT_METAL_CHROME);

            arch.setColor({0.88f, 0.87f, 0.83f}, 1.0f);
            arch.setUVScale(0.22f);
            // Main Art-Deco concrete tower shaft (y = 38 .. 50.5m)
            arch.bevelBoxMinMax({tx - 4.2f, damCrestY, -294.2f},
                                {tx + 4.2f, damCrestY + 12.2f, -289.4f}, 0.14f, false, 0.78f);
            // Stepped crown cornice & rooftop beacon housing
            arch.bevelBoxMinMax({tx - 4.6f, damCrestY + 11.8f, -294.5f},
                                {tx + 4.6f, damCrestY + 13.0f, -289.1f}, 0.10f, true, 0.90f);
            arch.bevelBoxMinMax({tx - 2.6f, damCrestY + 13.0f, -293.4f},
                                {tx + 2.6f, damCrestY + 15.2f, -290.2f}, 0.08f, true, 0.92f);
            // Vertical fluted Art-Deco pilasters
            for (float ox : {-3.6f, -1.4f, 1.4f, 3.6f}) {
                arch.bevelBoxMinMax({tx + ox - 0.35f, damCrestY, -289.55f},
                                    {tx + ox + 0.35f, damCrestY + 12.0f, -289.15f}, 0.04f, false, 0.82f);
            }
            // Control room observation windows overlooking the Spillway!
            glass.setColor({0.38f, 0.62f, 0.78f}, 1.0f);
            glass.boxMinMax({tx - 3.1f, damCrestY + 6.4f, -289.38f},
                            {tx + 3.1f, damCrestY + 9.4f, -289.22f}, false, 0.94f);
            // Steel rooftop crane boom & warning aircraft beacon
            steel.setColor({0.28f, 0.32f, 0.36f}, 1.0f);
            steel.cylinder({tx, damCrestY + 15.2f, -291.8f}, {tx, damCrestY + 19.5f, -291.8f}, 0.12f, 8, true);
            lamp.setColor({1.0f, 0.42f, 0.22f}, 1.0f);
            lamp.sphere({tx, damCrestY + 19.6f, -291.8f}, 0.34f, 10, 8);

            ctx.addSolid({{tx - 4.2f, damCrestY, -294.2f},
                          {tx + 4.2f, damCrestY + 15.2f, -289.4f}, SURF_CONCRETE});
        }

        // Giant Overhead Steel Spillway Sluice Gate Gantry spanning X[-308, -272] at Z = -278.8!
        // Raised overhead (bottom edge at y = 45.2m -> 7.2m clear headroom for dramatic drop-in!)
        {
            int cGate = spatialCell(spillCX, -279.0f);
            auto& steel = B.get(cGate, MAT_METAL_STEEL, true, LOD_OBSTACLE);
            auto& arch  = B.get(cGate, MAT_ARCH_CONCRETE, true, LOD_MACRO);
            auto& yel   = B.get(cGate, MAT_CURB_YELLOW, true, LOD_OBSTACLE);

            // Twin concrete sluice gate piers strictly outside the 20m flat Spillway throat
            arch.setColor({0.86f, 0.85f, 0.81f}, 1.0f);
            arch.setUVScale(0.24f);
            for (float px : {-306.8f, -273.2f}) {
                arch.bevelBoxMinMax({px - 1.6f, damCrestY, -280.6f},
                                    {px + 1.6f, damCrestY + 11.2f, -277.4f}, 0.12f, false, 0.80f);
                ctx.addSolid({{px - 1.6f, damCrestY, -280.6f},
                              {px + 1.6f, damCrestY + 11.2f, -277.4f}, SURF_CONCRETE});
            }
            // Overhead steel truss bridge & raised yellow/steel radial sluice gate!
            steel.setColor({0.26f, 0.30f, 0.35f}, 1.0f);
            steel.trussSpan({-306.8f, damCrestY + 9.4f, -279.0f},
                            {-273.2f, damCrestY + 9.4f, -279.0f}, 2.6f, 2.2f, 10, 0.11f, 0.055f);
            // Raised industrial steel sluice gate leaf (y = 45.2 .. 48.2m -> 7.2m vertical clearance!)
            steel.setColor({0.34f, 0.38f, 0.42f}, 1.0f);
            steel.boxMinMax({-304.8f, damCrestY + 7.2f, -279.6f},
                            {-275.2f, damCrestY + 10.2f, -278.4f}, true, 0.84f);
            yel.setColor({1.0f, 0.88f, 0.18f}, 1.0f);
            yel.boxMinMax({-304.8f, damCrestY + 7.12f, -279.68f},
                          {-275.2f, damCrestY + 7.45f, -278.32f}, true, 0.94f);
            // Hoist steel cables
            for (float cx : {-300.0f, -290.0f, -280.0f}) {
                steel.cylinder({cx, damCrestY + 9.8f, -279.0f}, {cx, damCrestY + 11.6f, -279.0f}, 0.09f, 8, true);
            }
            // Iconic VARNHAVEN DAM overhead sponsor banner suspended across the drop-in portal
            world_props::addSponsorBanner(B, cGate, {spillCX, damCrestY + 9.4f, -277.6f},
                                          0.0f, 12.0f, 2.4f, 2.5f, MAT_BANNER_2);
        }

        // Deep Turquoise Mountain Reservoir Basin behind the North Dam Wall (Z[-310, -294], y = 34.5m)!
        {
            const float resY = 34.5f;
            auto emitReservoir = [&](float rx0, float rx1) {
                int cell = spatialCell(0.5f * (rx0 + rx1), -302.0f);
                auto& wat  = B.get(cell, MAT_OCEAN_WATER, false, LOD_MACRO);
                auto& arch = B.get(cell, MAT_ARCH_CONCRETE, false, LOD_MACRO);
                wat.setColor({0.16f, 0.56f, 0.68f}, 1.0f);
                wat.setUVScale(0.05f);
                wat.quad({rx0, resY, -310.0f}, {rx0, resY, damZ0},
                         {rx1, resY, damZ0},   {rx1, resY, -310.0f}, {0, 1, 0});
                // Submerged dark reservoir basin lip along North world boundary
                arch.setColor({0.58f, 0.60f, 0.58f}, 1.0f);
                arch.setUVScale(0.14f);
                arch.boxMinMax({rx0, 0.0f, -311.5f}, {rx1, resY + 4.5f, -309.5f}, false, 0.68f);
            };
            emitReservoir(-388.0f, -300.0f);
            emitReservoir(-300.0f, -192.0f);
            ctx.addSolid({{-388.0f, 0.0f, -311.5f}, {-192.0f, damCrestY + 2.0f, -309.2f}, SURF_CONCRETE});
        }

        // Crest amenities & warm Dam Crest floodlights (Floodlights #1 & #2 of District 7!)
        world_props::addSkateBench(B, W, -1, {-314.0f, damCrestY, -292.6f}, 0.0f, 2.8f, true);
        world_props::addSkateBench(B, W, -1, {-266.0f, damCrestY, -292.6f}, 0.0f, 2.8f, true);
        world_props::addPoleFlag(B, -1, {-306.5f, damCrestY, -281.5f}, 0.25f, 6.2f, MAT_BANNER_1);
        world_props::addPoleFlag(B, -1, {-273.5f, damCrestY, -281.5f}, 0.25f, 6.2f, MAT_BANNER_2);
        world_props::addTrashBin(ctx, {-309.5f, damCrestY, -292.5f}, 0.0f);
        world_props::addTrashBin(ctx, {-270.5f, damCrestY, -292.5f}, 0.0f);

        // District 7 Floodlights #1 & #2: flanking the Dam Crest Spillway Drop-In!
        addExactFloodlight(ctx, {-316.0f, damCrestY, -280.2f}, {-314.0f, damCrestY + 9.5f, -278.0f},  0.70f, 10.0f);
        addExactFloodlight(ctx, {-264.0f, damCrestY, -280.2f}, {-266.0f, damCrestY + 9.5f, -278.0f},  2.44f, 10.0f);
    }

    // ------------------------------------------------------------------------
    // 7B. MASSIVE SWEEPING 38m -> 2m -> 0m CURVED CONCRETE SPILLWAY DROP-IN
    //     Centerline X = -290.0, Z = -280.0 (y=38.0m) -> Z = -196.0 (y=0.0m)
    //     68 Dense Stations (~1.25m spacing) -> <1mm Visual/Physics Alignment!
    // ------------------------------------------------------------------------
    {
        const int nStations = 68;
        const float zStart  = -280.0f; // 2m flush overlap onto Dam Crest deck (Z[-294,-278])
        const float zDrop0  = -278.0f; // exact Crest lip
        const float zMid    = -212.0f; // bottom of steep 38m->2m ogee face (66m run)
        const float zEnd    = -196.0f; // smooth 2m->0m catch basin entry apron (16m run)

        std::vector<SplineRibbonNode> spNodes;
        spNodes.reserve((size_t)nStations + 1);

        for (int i = 0; i <= nStations; i++) {
            float z = lerpf(zStart, zEnd, i / (float)nStations);
            float y = 0.0f;
            float halfW  = 10.0f;
            float wallW  = 4.2f;
            float wallH  = 4.2f;
            float deckW  = 1.6f;

            if (z <= zDrop0) {
                y = damCrestY + 0.005f;
            } else if (z <= zMid) {
                // Smooth C1 cubic ogee transition from 38.005m down to 2.00m (max slope ~39 deg!)
                float u = clampf((z - zDrop0) / (zMid - zDrop0), 0.0f, 1.0f);
                float sm = u * u * (3.0f - 2.0f * u);
                y = lerpf(damCrestY + 0.005f, 2.00f, sm);
            } else {
                // Smooth parabolic-cubic catch-basin apron from 2.00m flush to 0.004m!
                // Side chute walls flare smoothly outward into the 36m-wide Catch Basin Halfpipe!
                float v = clampf((z - zMid) / (zEnd - zMid), 0.0f, 1.0f);
                float sm = v * v * (3.0f - 2.0f * v);
                y     = lerpf(2.00f, 0.004f, sm);
                halfW = lerpf(10.0f, 17.8f, sm);
                wallW = lerpf(4.2f,  0.5f,  sm);
                wallH = lerpf(4.2f,  0.0f,  sm);
                deckW = lerpf(1.6f,  0.4f,  sm);
            }

            SplineRibbonNode nd;
            nd.pos        = {spillCX, y, z};
            nd.halfWidth  = halfW;
            nd.bankRad    = 0.0f;
            nd.wallWidth  = wallW;
            nd.wallHeight = wallH;
            nd.wallK      = 0.945f;
            nd.deckWidth  = deckW;
            spNodes.push_back(nd);
        }

        // Visual spillway concrete trough + structural flared concrete side embankments down to y=0!
        MeshBuilder spSurf, spSkirt;
        spSurf.setColor({0.95f, 0.94f, 0.90f}, 1.0f);
        spSurf.setUVScale(0.22f);
        spSkirt.setColor({0.80f, 0.79f, 0.75f}, 1.0f);
        spSkirt.setUVScale(0.18f);
        spSurf.splineRibbonMesh(spNodes, 8, true, 0.0f, 1.6f, &spSkirt, false);
        distributeMeshByCell(spSurf,  B, MAT_CONCRETE_BOWL, true, LOD_MACRO);
        distributeMeshByCell(spSkirt, B, MAT_ARCH_CONCRETE, true, LOD_MACRO);

        // Bold yellow spillway warning chevrons & distance stripes painted onto the chute!
        for (int sIdx : {8, 20, 34, 48}) {
            const auto& n0 = spNodes[(size_t)sIdx];
            const auto& n1 = spNodes[(size_t)(sIdx + 1)];
            Vec3 mid = (n0.pos + n1.pos) * 0.5f;
            auto& yel = B.getAt(mid.x, mid.z, MAT_CURB_YELLOW, false, LOD_DETAIL);
            yel.setColor({1.0f, 0.88f, 0.18f}, 0.94f);
            Vec3 dp = n1.pos - n0.pos;
            Vec3 norm = Vec3(0.0f, dp.z, -dp.y).normalized();
            if (norm.y < 0.0f) norm = -norm;
            Vec3 lift = norm * 0.018f;
            yel.quad({n0.pos.x - 8.5f, n0.pos.y + lift.y, n0.pos.z + lift.z},
                     {n0.pos.x + 8.5f, n0.pos.y + lift.y, n0.pos.z + lift.z},
                     {n1.pos.x + 8.5f, n1.pos.y + lift.y, n1.pos.z + lift.z},
                     {n1.pos.x - 8.5f, n1.pos.y + lift.y, n1.pos.z + lift.z}, norm);
        }

        // Continuous Grindable Chrome Coping Pipes along BOTH towering Spillway Side Walls! (~30 chained edges!)
        {
            std::vector<Vec3> westCoping, eastCoping;
            for (int i = 2; i <= nStations - 12; i += 4) {
                const auto& nd = spNodes[(size_t)i];
                if (nd.wallHeight < 1.2f) break;
                float lipXOff = nd.halfWidth + nd.wallWidth;
                float lipY    = nd.pos.y + nd.wallHeight + 0.04f;
                westCoping.push_back({spillCX - lipXOff, lipY, nd.pos.z});
                eastCoping.push_back({spillCX + lipXOff, lipY, nd.pos.z});
            }
            auto emitCopingSide = [&](const std::vector<Vec3>& pts) {
                if (pts.size() < 2) return;
                for (size_t k = 0; k + 1 < pts.size(); k++) {
                    Vec3 mid = (pts[k] + pts[k + 1]) * 0.5f;
                    auto& chrom = B.getAt(mid.x, mid.z, MAT_METAL_CHROME, true, LOD_OBSTACLE);
                    chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
                    chrom.cylinder(pts[k], pts[k + 1], 0.052f, 8, true);
                }
                ctx.addEdgeChain(pts, {0, 1, 0}, EDGE_COPING, false);
            };
            emitCopingSide(westCoping);
            emitCopingSide(eastCoping);
        }

        // Register single continuous physics SplineRibbon for <1mm seamless 38m drop-in!
        SplineRibbon spillwayRib;
        spillwayRib.nodes        = std::move(spNodes);
        spillwayRib.surf         = SURF_CONCRETE;
        spillwayRib.alwaysOnRamp = true;
        spillwayRib.isDitch      = true;
        ctx.addRibbon(std::move(spillwayRib));

        // GapZone #1 (D7): VARNHAVEN DAM DROP (1500 pts) — blasting down the main 38m Spillway!
        ctx.addGap({{spillCX - 14.0f, 12.0f, -256.0f}, {spillCX + 14.0f, 44.0f, -234.0f},
                    "VARNHAVEN DAM DROP", 1500});
        // GapZone #7 (D7): DAM CREST GATE DROP (1300 pts) — airing straight beneath the Sluice Gate!
        ctx.addGap({{spillCX - 12.0f, 34.0f, -280.5f}, {spillCX + 12.0f, 46.0f, -271.0f},
                    "DAM CREST GATE DROP", 1300});
    }

    // ------------------------------------------------------------------------
    // 7C. CATCH-BASIN CONCRETE HALFPIPE & GIANT 7.5m QUARTERPIPE LAUNCH
    //     Valley Floor: X[-320, -260], Z[-198, -160], y = 0.0m
    // ------------------------------------------------------------------------
    {
        // Twin 5.5m-tall Concrete Halfpipe Walls flanking the Catch Basin (Z[-198, -174])!
        const float hpZ0 = -198.0f, hpZ1 = -174.0f, hpCZ = 0.5f * (hpZ0 + hpZ1), hpLen = hpZ1 - hpZ0;
        const float hpH = 5.5f, hpRun = 6.8f, hpK = 0.962f, hpDeck = 2.6f;

        // West Halfpipe Wall (rises toward -X: foot at -308.0, lip at -314.8, deck [-317.4, -314.8])
        {
            int cW = spatialCell(-312.0f, hpCZ);
            auto& bowl  = B.get(cW, MAT_CONCRETE_BOWL, true, LOD_MACRO);
            auto& chrom = B.get(cW, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            bowl.setColor({0.95f, 0.94f, 0.90f}, 1.0f);
            bowl.setUVScale(0.28f);
            bowl.quarterPipe({-308.0f, 0.0f, hpCZ}, {-1.0f, 0.0f, 0.0f}, hpLen, hpRun, hpH, 18, hpK, hpDeck, true, true);
            ctx.addHF(-308.0f - hpRun, hpZ0, -308.0f, hpZ1, HF_QP_NEG_X, 0.0f, hpH, hpK, SURF_CONCRETE, true);
            ctx.addSolid({{-308.0f - hpRun - hpDeck, 0.0f, hpZ0}, {-308.0f - hpRun, hpH, hpZ1}, SURF_CONCRETE});

            chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            Vec3 cA(-308.0f - hpRun, hpH + 0.042f, hpZ0);
            Vec3 cB(-308.0f - hpRun, hpH + 0.042f, hpZ1);
            chrom.cylinder(cA, cB, 0.052f, 10, true);
            ctx.addEdgeChain({cA, cA.lerp(cB, 0.33f), cA.lerp(cB, 0.67f), cB}, {0.38f, 0.92f, 0.0f}, EDGE_COPING, false);
            ctx.addDeckRail({-308.0f - hpRun - hpDeck + 0.25f, hpH, hpZ0 + 0.3f},
                            {-308.0f - hpRun - hpDeck + 0.25f, hpH, hpZ1 - 0.3f}, 1.05f, true);
        }

        // East Halfpipe Wall (rises toward +X: foot at -272.0, lip at -265.2, deck [-265.2, -262.6])
        {
            int cE = spatialCell(-268.0f, hpCZ);
            auto& bowl  = B.get(cE, MAT_CONCRETE_BOWL, true, LOD_MACRO);
            auto& chrom = B.get(cE, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            bowl.setColor({0.95f, 0.94f, 0.90f}, 1.0f);
            bowl.setUVScale(0.28f);
            bowl.quarterPipe({-272.0f, 0.0f, hpCZ}, {1.0f, 0.0f, 0.0f}, hpLen, hpRun, hpH, 18, hpK, hpDeck, true, true);
            ctx.addHF(-272.0f, hpZ0, -272.0f + hpRun, hpZ1, HF_QP_POS_X, 0.0f, hpH, hpK, SURF_CONCRETE, true);
            ctx.addSolid({{-272.0f + hpRun, 0.0f, hpZ0}, {-272.0f + hpRun + hpDeck, hpH, hpZ1}, SURF_CONCRETE});

            chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            Vec3 cA(-272.0f + hpRun, hpH + 0.042f, hpZ0);
            Vec3 cB(-272.0f + hpRun, hpH + 0.042f, hpZ1);
            chrom.cylinder(cA, cB, 0.052f, 10, true);
            ctx.addEdgeChain({cA, cA.lerp(cB, 0.33f), cA.lerp(cB, 0.67f), cB}, {-0.38f, 0.92f, 0.0f}, EDGE_COPING, false);
            ctx.addDeckRail({-272.0f + hpRun + hpDeck - 0.25f, hpH, hpZ0 + 0.3f},
                            {-272.0f + hpRun + hpDeck - 0.25f, hpH, hpZ1 - 0.3f}, 1.05f, true);
        }

        // Giant 7.5m Catch-Basin Quarterpipe Launch facing straight North at the Spillway!
        // X[-306, -274] (32m wide!), Z[-174.0, -164.0] curved transition + deck Z[-164.0, -161.2]
        // Leaves wide open valley exits on West (X<-306) and East (X>-274) toward roads & Powerhouse!
        {
            const float qpX0 = -306.0f, qpX1 = -274.0f, qpW = qpX1 - qpX0;
            const float qpZFoot = -174.0f, qpRun = 10.0f, qpZLip = qpZFoot + qpRun; // -164.0
            const float qpH = 7.5f, qpK = 0.960f, qpDeck = 2.8f;

            MeshBuilder qpMb, qpChrom;
            qpMb.setColor({0.96f, 0.95f, 0.91f}, 1.0f);
            qpMb.setUVScale(0.24f);
            qpMb.quarterPipe({spillCX, 0.0f, qpZFoot}, {0.0f, 0.0f, 1.0f}, qpW, qpRun, qpH, 20, qpK, qpDeck, true, true);
            distributeMeshByCell(qpMb, B, MAT_CONCRETE_BOWL, true, LOD_MACRO);

            ctx.addHF(qpX0, qpZFoot, qpX1, qpZLip, HF_QP_POS_Z, 0.0f, qpH, qpK, SURF_CONCRETE, true);
            ctx.addSolid({{qpX0, 0.0f, qpZLip}, {qpX1, qpH, qpZLip + qpDeck}, SURF_CONCRETE});

            // Welded chrome mega-coping across the 32m Quarterpipe lip + back safety rail
            qpChrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            std::vector<Vec3> lipPts;
            for (int k = 0; k <= 6; k++) {
                lipPts.push_back({lerpf(qpX0, qpX1, k / 6.0f), qpH + 0.048f, qpZLip});
            }
            qpChrom.cylinder(lipPts.front(), lipPts.back(), 0.056f, 10, true);
            distributeMeshByCell(qpChrom, B, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            ctx.addEdgeChain(lipPts, {0.0f, 0.92f, -0.39f}, EDGE_COPING, false);
            ctx.addDeckRail({qpX0 + 0.4f, qpH, qpZLip + qpDeck - 0.3f},
                            {qpX1 - 0.4f, qpH, qpZLip + qpDeck - 0.3f}, 1.15f, true);

            // Vibrant MAT_GRAFFITI_4 street-art mural across the South back wall of the Giant Quarterpipe!
            auto& graf4 = B.getAt(spillCX, qpZLip + qpDeck + 0.1f, MAT_GRAFFITI_4, false, LOD_OBSTACLE);
            graf4.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            graf4.quadUV({qpX0 + 4.0f, 0.6f, qpZLip + qpDeck + 0.05f},
                         {qpX1 - 4.0f, 0.6f, qpZLip + qpDeck + 0.05f},
                         {qpX1 - 4.0f, qpH - 0.6f, qpZLip + qpDeck + 0.05f},
                         {qpX0 + 4.0f, qpH - 0.6f, qpZLip + qpDeck + 0.05f},
                         {0, 0, 1}, {0, 0}, {1, 0}, {1, 1}, {0, 1});

            // GapZone #2 (D7): SPILLWAY CATCH TRANSFER (1200 pts) — huge vert air off Catch-Basin QP!
            ctx.addGap({{qpX0 + 1.0f, 6.2f, qpZFoot + 4.0f}, {qpX1 - 1.0f, 20.0f, qpZLip + 2.5f},
                        "SPILLWAY CATCH TRANSFER", 1200});
        }

        // Catch-Basin Valley Roads connecting cleanly to @v4-world-core tie-ins!
        // 1) D7 East -> D2 University Valley Road: X[-250, -190], Z[-164, -152], flush y = 0.012m!
        emitMarkedRoadStrip(ctx, -250.0f, -164.0f, -190.0f, -152.0f, true);
        // 2) Intersection hub at X[-264, -250], Z[-164, -152]
        emitAsphaltIntersection(ctx, -264.0f, -164.0f, -250.0f, -152.0f);
        // 3) D7 South -> D6 Observatory base road: X[-264, -250], Z[-152, -150] + North feeder Z[-214, -164]
        emitMarkedRoadStrip(ctx, -264.0f, -214.0f, -250.0f, -164.0f, false);
        emitMarkedRoadStrip(ctx, -264.0f, -152.0f, -250.0f, -150.0f, false);

        // District 7 Floodlight #3: Catch Basin West Tower illuminating Halfpipe & Quarterpipe!
        addExactFloodlight(ctx, {-320.0f, 0.0f, -184.0f}, {-316.0f, 12.5f, -184.0f}, 0.0f, 12.5f);
    }

    // ------------------------------------------------------------------------
    // 7D. WALKABLE / SKATABLE 4-FLIGHT WESTERN CLIFFSIDE SWITCHBACK STAIRCASE
    //     Climbs smoothly 0.0m -> 9.5m -> 19.0m -> 28.5m -> 38.0m right onto West Dam Crest!
    //     Players can walk all the way up on foot (F) OR shred downhill on board!
    // ------------------------------------------------------------------------
    {
        auto buildSwitchbackFlight = [&](float x0, float x1, float zLow, float zHigh,
                                         float yLow, float yHigh, int numSteps,
                                         bool addHubbaWest, bool addHubbaEast) {
            float cx = 0.5f * (x0 + x1);
            float w  = x1 - x0;
            float runTotal = std::fabs(zHigh - zLow);
            float stepRise = (yHigh - yLow) / (float)numSteps;
            float stepRun  = runTotal / (float)numSteps;
            float dirZ     = (zLow > zHigh) ? 1.0f : -1.0f; // downhill direction (+Z if zLow > zHigh)

            int cell = spatialCell(cx, 0.5f * (zLow + zHigh));
            auto& conc  = B.get(cell, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
            auto& arch  = B.get(cell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
            auto& chrom = B.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            conc.setColor({0.93f, 0.91f, 0.87f}, 1.0f);
            conc.setUVScale(0.36f);
            arch.setColor({0.80f, 0.79f, 0.75f}, 1.0f);
            arch.setUVScale(0.22f);

            // Visual crisp beveled concrete stairs + solid concrete underside support wall down to y=0!
            conc.staircase({cx, yHigh, zHigh}, {0.0f, 0.0f, dirZ}, w, numSteps, stepRise, stepRun, true, yLow);
            if (yLow > 0.2f) {
                arch.bevelBoxMinMax({x0, 0.0f, std::min(zLow, zHigh)},
                                    {x1, yLow + 0.10f, std::max(zLow, zHigh)}, 0.06f, false, 0.70f);
                ctx.addSolid({{x0, 0.0f, std::min(zLow, zHigh)},
                              {x1, yLow - 0.15f, std::max(zLow, zHigh)}, SURF_CONCRETE});
            }

            // Smooth continuous HF_LINEAR_Z collider matching the stair pitch exactly:
            // 100% snag-free walking uphill on foot (F) AND silky-smooth downhill skating!
            float zMin = std::min(zLow, zHigh);
            float zMax = std::max(zLow, zHigh);
            float yAtMin = (zMin == zLow) ? yLow : yHigh;
            float yAtMax = (zMax == zLow) ? yLow : yHigh;
            ctx.addHF(x0, zMin, x1, zMax, HF_LINEAR_Z, yAtMin, yAtMax, 0.0f, SURF_CONCRETE, true);

            // Twin chained chrome stair handrails along both sides of the flight!
            for (float rx : {x0 + 0.28f, x1 - 0.28f}) {
                std::vector<Vec3> rPts = {
                    {rx, yHigh + 0.76f, zHigh},
                    {rx, lerpf(yHigh, yLow, 0.5f) + 0.76f, lerpf(zHigh, zLow, 0.5f)},
                    {rx, yLow  + 0.76f, zLow}
                };
                addChainedHandrail(ctx, rPts, {yHigh, lerpf(yHigh, yLow, 0.5f), yLow}, 0.040f, EDGE_RAIL);
            }

            // Optional sloped grindable concrete hubba ledge flanking the stairs!
            auto emitHubba = [&](float hx0, float hx1) {
                float hcx = 0.5f * (hx0 + hx1);
                conc.bank({hcx, yLow + 0.42f, zLow}, {0.0f, 0.0f, -dirZ}, hx1 - hx0, runTotal, yHigh - yLow, true, true);
                arch.boxMinMax({hx0, 0.0f, zMin}, {hx1, yLow + 0.42f, zMax}, false, 0.72f);
                ctx.addHF(hx0, zMin, hx1, zMax, HF_LINEAR_Z, yAtMin + 0.42f, yAtMax + 0.42f, 0.0f, SURF_CONCRETE, false);
                float ex = 0.5f * (hx0 + hx1);
                Vec3 pA(ex, yHigh + 0.44f, zHigh);
                Vec3 pB(ex, yLow  + 0.44f, zLow);
                chrom.cylinder(pA, pB, 0.024f, 8, true);
                ctx.addEdge({pA, pB, {0, 1, 0}, EDGE_HUBBA, -1, -1});
            };
            if (addHubbaWest) emitHubba(x0 - 0.95f, x0 - 0.08f);
            if (addHubbaEast) emitHubba(x1 + 0.08f, x1 + 0.95f);
        };

        auto buildLanding = [&](float x0, float z0, float x1, float z1, float yTop, bool cliffDropEast) {
            int cell = spatialCell(0.5f * (x0 + x1), 0.5f * (z0 + z1));
            auto& arch  = B.get(cell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
            auto& plaza = B.get(cell, MAT_CONCRETE_PLAZA, true, LOD_MACRO);
            arch.setColor({0.80f, 0.79f, 0.75f}, 1.0f);
            arch.setUVScale(0.20f);
            arch.bevelBoxMinMax({x0, 0.0f, z0}, {x1, yTop - 0.12f, z1}, 0.08f, false, 0.68f);
            plaza.setColor({0.95f, 0.94f, 0.90f}, 1.0f);
            plaza.setUVScale(0.30f);
            plaza.bevelBoxMinMax({x0 - 0.08f, yTop - 0.14f, z0 - 0.08f},
                                 {x1 + 0.08f, yTop, z1 + 0.08f}, 0.03f, false, 0.86f);
            ctx.addSolid({{x0, 0.0f, z0}, {x1, yTop, z1}, SURF_CONCRETE});

            // Outer safety railings (leaving an exciting open East Cliff Drop launch bay on landing!)
            ctx.addDeckRail({x0 + 0.25f, yTop, z0 + 0.25f}, {x0 + 0.25f, yTop, z1 - 0.25f}, 1.02f, true);
            if (!cliffDropEast) {
                ctx.addDeckRail({x1 - 0.25f, yTop, z0 + 0.25f}, {x1 - 0.25f, yTop, z1 - 0.25f}, 1.02f, true);
            } else {
                // Grindable concrete drop-in coping lip along open East edge!
                ctx.addEdge({{x1, yTop + 0.02f, z0 + 0.4f}, {x1, yTop + 0.02f, z1 - 0.4f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
            }
        };

        // Flight 1 (Northbound): X[-342, -336], Z: -198 (y=0.0) -> -228 (y=9.5m)
        buildSwitchbackFlight(-342.0f, -336.0f, -198.0f, -228.0f, 0.0f, 9.5f, 32, false, true);
        // Landing 1: X[-356, -336], Z[-235, -228], y = 9.5m (open East cliff-drop lip!)
        buildLanding(-356.0f, -235.0f, -336.0f, -228.0f, 9.5f, true);

        // Flight 2 (Southbound): X[-356, -350], Z: -228 (y=9.5) -> -198 (y=19.0m)
        buildSwitchbackFlight(-356.0f, -350.0f, -228.0f, -198.0f, 9.5f, 19.0f, 32, false, true);
        // Landing 2: X[-368, -350], Z[-198, -191], y = 19.0m (open East Cliff Drop bay!)
        buildLanding(-368.0f, -198.0f, -350.0f, -191.0f, 19.0f, true);

        // Flight 3 (Northbound): X[-368, -362], Z: -198 (y=19.0) -> -228 (y=28.5m)
        buildSwitchbackFlight(-368.0f, -362.0f, -198.0f, -228.0f, 19.0f, 28.5f, 32, false, true);
        // Landing 3: X[-376, -362], Z[-235, -228], y = 28.5m
        buildLanding(-376.0f, -235.0f, -362.0f, -228.0f, 28.5f, false);

        // Flight 4 (Northbound Grand Cliff Ascent straight onto Dam Crest Roadway!):
        // X[-375, -369], Z: -235 (y=28.5) -> -278 (y=38.0m) -> joins Dam Crest (Z[-294,-278], y=38.0m) FLUSH!
        buildSwitchbackFlight(-375.0f, -369.0f, -235.0f, -278.0f, 28.5f, damCrestY, 34, false, true);

        // GapZone #5 (D7): DAM CLIFF DROP (1100 pts) — dropping off Landing 2 / Landing 1 toward valley!
        ctx.addGap({{-350.5f, 4.0f, -198.5f}, {-338.0f, 22.0f, -190.5f}, "DAM CLIFF DROP", 1100});
    }

    // ------------------------------------------------------------------------
    // 7E. HYDROELECTRIC POWERHOUSE TURBINE HALL, SPILLWAY TAILRACE TUNNEL
    //     (ReverbZone = 0.94f), STEEL CATWALKS, TURBINE PIPES & HIGH DAM CATWALK (SecretSpot #4)
    //     X[-258, -206], Z[-268, -208]
    // ------------------------------------------------------------------------
    {
        const int cPow = spatialCell(-234.0f, -232.0f);
        auto& conc  = B.get(cPow, MAT_ARCH_CONCRETE, true, LOD_MACRO);
        auto& corr  = B.get(cPow, MAT_CORRUGATED_METAL, true, LOD_MACRO);
        auto& steel = B.get(cPow, MAT_METAL_STEEL, true, LOD_OBSTACLE);
        auto& chrom = B.get(cPow, MAT_METAL_CHROME, true, LOD_OBSTACLE);
        auto& glass = B.get(cPow, MAT_GLASS, false, LOD_OBSTACLE);
        auto& yel   = B.get(cPow, MAT_CURB_YELLOW, true, LOD_OBSTACLE);
        auto& bowlM = B.get(cPow, MAT_CONCRETE_BOWL, true, LOD_OBSTACLE);

        // 1) Open-Through Spillway Tailrace Tunnel (West bay of Powerhouse: X[-254, -240], Z[-252, -214])
        //    Clear floor at y = 0.0, ceiling slab at y = 9.2..11.2m (9.2m headroom!), curved skateable wall banks!
        {
            const float tx0 = -254.0f, tx1 = -240.0f, tz0 = -252.0f, tz1 = -214.0f;
            conc.setColor({0.82f, 0.81f, 0.78f}, 1.0f);
            conc.setUVScale(0.24f);
            // West tunnel outer wall (X[-256.4, -254.0]) + overhead heavy concrete roof deck (y = 9.2..11.2m)
            conc.bevelBoxMinMax({tx0 - 2.4f, 0.0f, tz0}, {tx0, 11.2f, tz1}, 0.08f, false, 0.70f);
            conc.bevelBoxMinMax({tx0 - 2.4f, 9.2f, tz0}, {tx1 + 1.0f, 11.2f, tz1}, 0.08f, true, 0.82f);
            ctx.addSolid({{tx0 - 2.4f, 0.0f, tz0}, {tx0, 11.2f, tz1}, SURF_CONCRETE});
            ctx.addSolid({{tx0 - 2.4f, 9.2f, tz0}, {tx1 + 1.0f, 11.2f, tz1}, SURF_CONCRETE});

            // Smooth curved concrete tunnel wall transitions along West & East sides of Tailrace Tunnel!
            bowlM.setColor({0.92f, 0.91f, 0.88f}, 1.0f);
            bowlM.setUVScale(0.32f);
            bowlM.quarterPipe({tx0 + 2.4f, 0.0f, 0.5f * (tz0 + tz1)}, {-1.0f, 0.0f, 0.0f},
                              tz1 - tz0, 2.4f, 2.2f, 12, 0.94f, 0.0f, true, false);
            bowlM.quarterPipe({tx1 - 2.4f, 0.0f, 0.5f * (tz0 + tz1)}, { 1.0f, 0.0f, 0.0f},
                              tz1 - tz0, 2.4f, 2.2f, 12, 0.94f, 0.0f, true, false);
            ctx.addHF(tx0, tz0, tx0 + 2.4f, tz1, HF_QP_NEG_X, 0.0f, 2.2f, 0.94f, SURF_CONCRETE, true);
            ctx.addHF(tx1 - 2.4f, tz0, tx1, tz1, HF_QP_POS_X, 0.0f, 2.2f, 0.94f, SURF_CONCRETE, true);

            // Industrial portal yellow caution arches at North & South tunnel mouths + glowing ceiling strip lights!
            yel.setColor({1.0f, 0.88f, 0.18f}, 1.0f);
            yel.boxMinMax({tx0, 8.85f, tz1 - 0.35f}, {tx1, 9.22f, tz1 + 0.08f}, true, 0.94f);
            yel.boxMinMax({tx0, 8.85f, tz0 - 0.08f}, {tx1, 9.22f, tz0 + 0.35f}, true, 0.94f);
            auto& lamp = B.getLamp(cPow, MAT_METAL_CHROME);
            lamp.setColor({1.0f, 0.92f, 0.72f}, 1.0f);
            for (float lz = tz0 + 6.0f; lz <= tz1 - 6.0f; lz += 9.0f) {
                lamp.boxMinMax({-248.2f, 9.05f, lz - 1.2f}, {-245.8f, 9.20f, lz + 1.2f}, true, 1.0f);
            }

            // District 7 ReverbZone #1: Powerhouse Spillway Tailrace Tunnel (booming 0.94f concrete echo!)
            ctx.addReverbZone({{tx0 - 0.5f, -0.5f, tz0 - 1.5f}, {tx1 + 0.5f, 9.6f, tz1 + 1.5f}}, 0.94f);
        }

        // 2) Main Hydroelectric Powerhouse Turbine Hall Building (X[-240, -214], Z[-252, -214], H = 13.5m)
        {
            const float px0 = -240.0f, px1 = -214.0f, pz0 = -252.0f, pz1 = -214.0f, ph = 13.5f;
            conc.setColor({0.84f, 0.83f, 0.79f}, 1.0f);
            conc.setUVScale(0.24f);
            conc.bevelBoxMinMax({px0, 0.0f, pz0}, {px1, 3.2f, pz1}, 0.06f, false, 0.72f);

            corr.setColor({0.42f, 0.48f, 0.52f}, 1.0f);
            corr.setUVScale(0.32f);
            corr.boxMinMax({px0, 3.2f, pz0}, {px1, ph, pz1}, false, 0.78f);

            // Clerestory industrial turbine-hall windows along South & East walls
            glass.setColor({0.46f, 0.66f, 0.78f}, 1.0f);
            for (float wx = px0 + 4.0f; wx <= px1 - 4.0f; wx += 6.0f) {
                glass.boxMinMax({wx - 2.0f, 6.2f, pz1 - 0.04f}, {wx + 2.0f, 10.6f, pz1 + 0.12f}, false, 0.92f);
            }
            // Roof parapet + 3 monumental external cylindrical Hydroelectric Generator Turbine Silos!
            conc.bevelBoxMinMax({px0 - 0.4f, ph, pz0 - 0.4f}, {px1 + 0.4f, ph + 0.85f, pz1 + 0.4f}, 0.08f, true, 0.88f);
            steel.setColor({0.28f, 0.34f, 0.40f}, 1.0f);
            for (int t = 0; t < 3; t++) {
                float tx = lerpf(px0 + 4.5f, px1 - 4.5f, t / 2.0f);
                // Rooftop turbine exhaust dome
                steel.cylinderTaper({tx, ph + 0.8f, -233.0f}, {tx, ph + 4.2f, -233.0f}, 2.4f, 1.9f, 16, false, true);
                yel.setColor({0.95f, 0.76f, 0.22f}, 1.0f);
                yel.cylinder({tx, ph + 2.6f, -233.0f}, {tx, ph + 3.1f, -233.0f}, 2.22f, 16, false);

                // Giant Diagonal Steel Penstock Intake Pipe descending from Dam Buttress Wall into Powerhouse!
                Vec3 penTop(tx, 22.5f, -267.5f);
                Vec3 penBot(tx, 8.8f,  -251.8f);
                steel.setColor({0.32f, 0.36f, 0.40f}, 1.0f);
                steel.cylinder(penTop, penBot, 1.38f, 14, true);
                // Concrete penstock anchor saddle pier
                conc.bevelBoxMinMax({tx - 1.5f, 0.0f, -261.0f}, {tx + 1.5f, 14.5f, -257.5f}, 0.08f, false, 0.72f);
            }

            // Graffiti mural on South Powerhouse concrete podium wall
            auto& graf1 = B.get(cPow, MAT_GRAFFITI_1, false, LOD_OBSTACLE);
            graf1.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            graf1.quadUV({px0 + 1.5f, 0.4f, pz1 + 0.08f}, {px0 + 11.5f, 0.4f, pz1 + 0.08f},
                         {px0 + 11.5f, 3.1f, pz1 + 0.08f}, {px0 + 1.5f, 3.1f, pz1 + 0.08f},
                         {0, 0, 1}, {0, 0}, {1, 0}, {1, 1}, {0, 1});

            ctx.addSolid({{px0, 0.0f, pz0}, {px1, ph + 0.85f, pz1}, SURF_METAL});
        }

        // 3) Elevated Grindable Steel Powerhouse Catwalks (y = 5.20m) w/ Walkable Stairs, Ramp & 8m Transfer Gap!
        {
            const float catY = 5.20f;
            steel.setColor({0.34f, 0.39f, 0.44f}, 1.0f);
            steel.setUVScale(0.45f);

            // Catwalk Deck A (South-West facade of Powerhouse: X[-256, -240], Z[-214, -210])
            steel.bevelBoxMinMax({-256.0f, catY - 0.22f, -214.0f}, {-240.0f, catY, -210.0f}, 0.03f, true, 0.84f);
            ctx.addSolid({{-256.0f, catY - 0.25f, -214.0f}, {-240.0f, catY, -210.0f}, SURF_METAL});
            // Support steel columns outside the tunnel mouth
            steel.cylinder({-255.2f, 0.0f, -210.6f}, {-255.2f, catY - 0.2f, -210.6f}, 0.16f, 8, true);
            steel.cylinder({-240.8f, 0.0f, -210.6f}, {-240.8f, catY - 0.2f, -210.6f}, 0.16f, 8, true);

            // Catwalk Deck B (South-East facade of Powerhouse: X[-232, -214], Z[-214, -210]) — 8m GAP from Deck A!
            steel.bevelBoxMinMax({-232.0f, catY - 0.22f, -214.0f}, {-214.0f, catY, -210.0f}, 0.03f, true, 0.84f);
            ctx.addSolid({{-232.0f, catY - 0.25f, -214.0f}, {-214.0f, catY, -210.0f}, SURF_METAL});
            steel.cylinder({-231.2f, 0.0f, -210.6f}, {-231.2f, catY - 0.2f, -210.6f}, 0.16f, 8, true);
            steel.cylinder({-214.8f, 0.0f, -210.6f}, {-214.8f, catY - 0.2f, -210.6f}, 0.16f, 8, true);

            // Smooth concrete launch/roll-up access ramp up to Catwalk Deck A (West side: X[-264, -256], Z[-214, -210])
            addBankX(ctx, -264.0f, -256.0f, -214.0f, -210.0f, 0.0f, catY, MAT_CONCRETE_PLAZA, {0.92f, 0.91f, 0.88f}, false);
            // Walkable steel access stairs descending from Catwalk Deck B (East side: X[-214, -206], Z[-214, -210])
            conc.staircase({-214.0f, catY, -212.0f}, {1.0f, 0.0f, 0.0f}, 4.0f, 18, catY / 18.0f, 8.0f / 18.0f, true, 0.0f);
            ctx.addHF(-214.0f, -214.0f, -206.0f, -210.0f, HF_LINEAR_X, catY, 0.0f, 0.0f, SURF_METAL, true);

            // Grindable steel safety rails & lip edges along both catwalks!
            ctx.addDeckRail({-255.8f, catY, -210.18f}, {-240.2f, catY, -210.18f}, 0.90f, true);
            ctx.addDeckRail({-231.8f, catY, -210.18f}, {-214.2f, catY, -210.18f}, 0.90f, true);
            ctx.addEdge({{-240.0f, catY + 0.015f, -214.0f}, {-240.0f, catY + 0.015f, -210.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
            ctx.addEdge({{-232.0f, catY + 0.015f, -214.0f}, {-232.0f, catY + 0.015f, -210.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});

            // GapZone #3 (D7): POWERHOUSE CATWALK GAP (1000 pts) — 8m elevated gap between Deck A & Deck B!
            ctx.addGap({{-240.5f, catY - 0.5f, -214.5f}, {-231.5f, catY + 5.5f, -209.5f},
                        "POWERHOUSE CATWALK GAP", 1000});
        }

        // 4) Twin Skateable Horizontal Industrial Steel Turbine Pipes w/ Approach Banks (X[-250, -238], Z[-206, -182])!
        {
            // Pipe #1 (West): X = -246.5, Z[-203, -185], top at y = 1.45m; Pipe #2 (East): X = -241.0, top at y = 1.85m
            const float pz0 = -203.0f, pz1 = -185.0f;
            steel.setColor({0.34f, 0.42f, 0.48f}, 1.0f);
            chrom.setColor({0.94f, 0.96f, 0.99f}, 1.0f);
            for (int p = 0; p < 2; p++) {
                float px = (p == 0) ? -246.8f : -241.2f;
                float pr = (p == 0) ? 0.68f   : 0.85f;
                float cy = (p == 0) ? 0.78f   : 1.00f;
                steel.cylinder({px, cy, pz0}, {px, cy, pz1}, pr, 14, true);
                // Flanged industrial weld collars + concrete cradles
                for (float fz = pz0 + 2.0f; fz <= pz1 - 2.0f; fz += 4.5f) {
                    yel.boxMinMax({px - pr - 0.08f, 0.0f, fz - 0.25f}, {px + pr + 0.08f, cy * 0.8f, fz + 0.25f}, false, 0.74f);
                }
                // Top chrome grind bar & chained EDGE_RAIL along each massive pipe!
                float topY = cy + pr + 0.02f;
                chrom.cylinder({px, topY, pz0}, {px, topY, pz1}, 0.045f, 8, true);
                ctx.addSolid({{px - pr * 0.75f, 0.0f, pz0}, {px + pr * 0.75f, cy + pr * 0.85f, pz1}, SURF_METAL});
                ctx.addEdgeChain({{px, topY + 0.015f, pz0}, {px, topY + 0.015f, 0.5f * (pz0 + pz1)}, {px, topY + 0.015f, pz1}},
                                 {0, 1, 0}, EDGE_RAIL, false);
            }
            // Flanking concrete launch banks on West & East of the twin turbine pipes!
            addBankX(ctx, -251.5f, -248.2f, -198.0f, -190.0f, 0.0f, 1.15f, MAT_CONCRETE_PLAZA, {0.93f, 0.92f, 0.88f}, true);
            addBankX(ctx, -239.8f, -236.5f, -198.0f, -190.0f, 1.15f, 0.0f, MAT_CONCRETE_PLAZA, {0.93f, 0.92f, 0.88f}, true);

            // GapZone #4 (D7): TURBINE PIPE TRANSFER (950 pts) — airing cleanly across the twin steel pipes!
            ctx.addGap({{-247.5f, 1.35f, -201.0f}, {-240.5f, 6.8f, -187.0f}, "TURBINE PIPE TRANSFER", 950});
        }

        // 5) High Dam Maintenance Catwalk (y = +24.0m on East Dam Face: X[-258, -206], Z[-260, -254])
        //    Walkable/skatable concrete staircase descending from East Dam Crest (y=38.0 -> 24.0m) along X[-214,-206]!
        {
            const float hiY = 24.0f;
            int cHi = spatialCell(-232.0f, -257.0f);
            auto& hSteel = B.get(cHi, MAT_METAL_STEEL, true, LOD_OBSTACLE);
            auto& hConc  = B.get(cHi, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);

            // Catwalk deck spanning across East dam face overlooking the Penstocks & Powerhouse!
            hSteel.setColor({0.36f, 0.40f, 0.45f}, 1.0f);
            hSteel.bevelBoxMinMax({-258.0f, hiY - 0.35f, -260.0f}, {-206.0f, hiY, -254.0f}, 0.04f, true, 0.82f);
            ctx.addSolid({{-258.0f, hiY - 0.40f, -260.0f}, {-206.0f, hiY, -254.0f}, SURF_METAL});
            // Heavy diagonal steel bracket struts anchoring High Catwalk to the sloped Dam face
            for (float bx = -256.0f; bx <= -208.0f; bx += 8.0f) {
                hSteel.cylinder({bx, hiY - 4.5f, -263.5f}, {bx, hiY - 0.25f, -254.4f}, 0.18f, 6, true);
            }
            // Scenic grindable guardrails along the High Dam Catwalk
            ctx.addDeckRail({-257.8f, hiY, -254.2f}, {-206.2f, hiY, -254.2f}, 1.05f, true);
            ctx.addDeckRail({-257.8f, hiY, -259.8f}, {-257.8f, hiY, -254.2f}, 1.05f, true);

            // Walkable/Skatable Concrete Descent Stairs from East Dam Crest (Z=-278, y=38.0m) -> High Catwalk (Z=-260, y=24.0m)!
            // X[-213.5, -206.5] (7.0m wide!), 36 crisp concrete steps + smooth HF_LINEAR_Z collider + twin handrails!
            hConc.setColor({0.93f, 0.91f, 0.87f}, 1.0f);
            hConc.setUVScale(0.36f);
            hConc.staircase({-210.0f, damCrestY, -278.0f}, {0.0f, 0.0f, 1.0f}, 7.0f, 36, (damCrestY - hiY) / 36.0f, 18.0f / 36.0f, true, hiY);
            ctx.addHF(-213.5f, -278.0f, -206.5f, -260.0f, HF_LINEAR_Z, damCrestY, hiY, 0.0f, SURF_CONCRETE, true);
            addChainedHandrail(ctx, {{-213.2f, damCrestY + 0.78f, -278.0f}, {-213.2f, hiY + 0.78f, -260.0f}},
                               {damCrestY, hiY}, 0.042f, EDGE_RAIL);
            addChainedHandrail(ctx, {{-206.8f, damCrestY + 0.78f, -278.0f}, {-206.8f, hiY + 0.78f, -260.0f}},
                               {damCrestY, hiY}, 0.042f, EDGE_RAIL);

            // SecretSpot #4 (D7, districtIdx = 6): HIGH DAM CATWALK!
            ctx.addSecretSpot({-234.0f, hiY, -257.0f},
                              "HIGH DAM CATWALK",
                              "Descend the East Dam Crest stairs to the +24m maintenance catwalk",
                              6, 5000);
        }

        // District 7 Floodlight #4: Powerhouse Turbine Plaza
        addExactFloodlight(ctx, {-236.0f, 0.0f, -208.0f}, {-234.0f, 12.0f, -208.0f}, 1.57f, 12.0f);
    }

    // ------------------------------------------------------------------------
    // 7F. SECRET HIDDEN CONCRETE DAM POOL (TUCKED BEHIND POWERHOUSE!)
    //     4m-Aligned Cutout: X[-236, -204], Z[-204, -172] -> SecretSpot #3!
    //     + Mountain Sandstone Cliffs (MAT_CLIFF_ROCK) & Cypress/Pine Forest!
    // ------------------------------------------------------------------------
    {
        BowlDef damPool;
        damPool.center = {-220.0f, 0.0f, -188.0f};
        damPool.baseR  = 9.0f;
        damPool.depth  = 2.8f;
        damPool.transW = 3.4f;
        damPool.curveK = 0.968f;
        damPool.c2     = 1.4f;
        damPool.c3     = 0.8f;
        damPool.surf   = SURF_CONCRETE;

        buildDrainedPool(ctx, damPool,
                         -236.0f, -204.0f, -204.0f, -172.0f, 44,
                         {0.94f, 0.94f, 0.92f},  // weathered hydroelectric concrete basin
                         {0.82f, 0.94f, 0.98f},  // classic blue pool tile
                         {0.92f, 0.91f, 0.88f},  // concrete deck
                         MAT_CONCRETE_PLAZA, 0.860f);

        // Industrial concrete substation screen wall & chain-link fence concealing the Secret Pool
        // from the main road (with an open walkable/skatable 5m entrance gap on the North-West & South-East!)
        {
            int cSec = spatialCell(-220.0f, -188.0f);
            auto& wall  = B.get(cSec, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);
            auto& graf4 = B.get(cSec, MAT_GRAFFITI_4, false, LOD_OBSTACLE);
            wall.setColor({0.84f, 0.83f, 0.79f}, 1.0f);
            wall.setUVScale(0.32f);
            // West concealing substation wall (X = -236.8, Z[-196, -174]) w/ MAT_GRAFFITI_4 mural facing pool!
            wall.bevelBoxMinMax({-237.4f, 0.0f, -196.0f}, {-236.2f, 3.8f, -174.0f}, 0.04f, false, 0.74f);
            ctx.addSolid({{-237.4f, 0.0f, -196.0f}, {-236.2f, 3.8f, -174.0f}, SURF_CONCRETE});
            graf4.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            graf4.quadUV({-236.15f, 0.4f, -194.0f}, {-236.15f, 0.4f, -176.0f},
                         {-236.15f, 3.6f, -176.0f}, {-236.15f, 3.6f, -194.0f},
                         {1, 0, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});

            // South concealing chain-link fence leaving a wide 6m discovery opening on the East!
            world_props::addChainLinkFence(B, W, cSec, {-236.5f, 0.0f, -171.6f}, {-212.0f, 0.0f, -171.6f}, 2.4f, true);
            // Electrical transformer boxes & utility bench framing the secret hideout
            world_props::addElectricalBox(ctx, {-234.0f, 0.0f, -201.5f}, 0.0f);
            world_props::addSkateBench(B, W, cSec, {-206.0f, 0.0f, -188.0f}, PI * 0.5f, 2.8f, true);
        }

        // SecretSpot #3 (D7, districtIdx = 6): HIDDEN DAM RESERVOIR POOL!
        ctx.addSecretSpot({-220.0f, -2.8f, -188.0f},
                          "HIDDEN DAM RESERVOIR POOL",
                          "Explore behind the Powerhouse substation wall to find the secret drained bowl",
                          6, 5000);

        // GapZone #6 (D7): SECRET DAM POOL AIR (1150 pts)
        ctx.addGap({{-228.5f, 0.45f, -196.5f}, {-211.5f, 7.2f, -179.5f}, "SECRET DAM POOL AIR", 1150});

        // Dramatic Stratified California Mountain Sandstone Cliffs (MAT_CLIFF_ROCK) & Pine/Cypress Groves!
        // Framing the Western canyon wall (X ~ -384) and Eastern mountain flank (X ~ -196)!
        addMountainCliffBluff(B, {-384.0f, 0.0f, -296.0f}, 14.0f, 44.0f, 22.0f, {0.96f, 0.91f, 0.84f}, {0.48f, 0.62f, 0.42f}, 701, false);
        addMountainCliffBluff(B, {-384.0f, 0.0f, -252.0f}, 12.0f, 36.0f, 24.0f, {0.94f, 0.89f, 0.82f}, {0.46f, 0.60f, 0.40f}, 702, false);
        addMountainCliffBluff(B, {-384.0f, 0.0f, -206.0f}, 12.0f, 26.0f, 22.0f, {0.95f, 0.90f, 0.83f}, {0.50f, 0.64f, 0.42f}, 703, false);
        addMountainCliffBluff(B, {-380.0f, 0.0f, -166.0f}, 14.0f, 18.0f, 16.0f, {0.96f, 0.91f, 0.84f}, {0.52f, 0.66f, 0.44f}, 704, true, &ctx);
        // East mountain flanks (North of Dam Road Z=-164!)
        addMountainCliffBluff(B, {-196.0f, 0.0f, -294.0f}, 14.0f, 44.0f, 22.0f, {0.95f, 0.90f, 0.83f}, {0.48f, 0.62f, 0.42f}, 705, false);
        addMountainCliffBluff(B, {-196.0f, 0.0f, -244.0f}, 11.0f, 30.0f, 24.0f, {0.94f, 0.88f, 0.81f}, {0.46f, 0.60f, 0.40f}, 706, true, &ctx);
        addMountainCliffBluff(B, {-196.0f, 0.0f, -192.0f}, 10.0f, 18.0f, 18.0f, {0.95f, 0.90f, 0.83f}, {0.50f, 0.64f, 0.42f}, 707, true, &ctx);

        // Mountain valley pines/cypresses, parked dam maintenance trucks, streetlights & street obstacles!
        const Vec3 damTrees[] = {
            {-330.0f, 0.0f, -162.0f}, {-352.0f, 0.0f, -168.0f}, {-326.0f, 0.0f, -190.0f},
            {-334.0f, 0.0f, -212.0f}, {-320.0f, 0.0f, -158.0f}, {-268.0f, 0.0f, -162.0f},
            {-246.0f, 0.0f, -170.0f}, {-200.0f, 0.0f, -168.0f}, {-214.0f, 0.0f, -168.0f},
            {-368.0f, 38.0f, -291.5f}, {-214.0f, 38.0f, -291.5f}
        };
        unsigned tSeed = 7101;
        for (const auto& tp : damTrees) {
            world_props::addDeciduousTree(B, -1, tp, 1.15f + randf(tSeed) * 0.45f, tSeed);
        }
        // Dam Valley Streetlights, Maintenance Trucks, Jersey Barriers & Pole Jam!
        world_props::addStreetlight(B, W, -1, {-248.0f, 0.0f, -166.0f}, PI * 0.5f, 6.8f, false);
        world_props::addStreetlight(B, W, -1, {-220.0f, 0.0f, -166.0f}, PI * 0.5f, 6.8f, false);
        world_props::addStreetlight(B, W, -1, {-266.0f, 0.0f, -188.0f}, 0.0f,      6.8f, false);
        world_props::addParkedCar(ctx, {-268.0f, 0.0f, -206.0f}, PI * 0.5f, {0.92f, 0.72f, 0.16f}); // yellow dam service truck
        world_props::addParkedCar(ctx, {-228.0f, 0.0f, -167.5f}, 0.0f,      {0.88f, 0.89f, 0.91f}); // utility white truck
        world_props::addJerseyBarrier(B, W, -1, {-314.0f, 0.0f, -164.0f}, 0.25f, 3.4f, 0);
        world_props::addJerseyBarrier(B, W, -1, {-270.0f, 0.0f, -170.0f}, -0.20f, 3.4f, 1);
        world_props::addPoleJam(ctx, {-276.0f, 0.0f, -158.0f}, 0.15f, 1.05f);
        world_props::addDumpster(B, W, -1, {-262.0f, 0.0f, -211.0f}, 0.0f);
    }
}

// ============================================================================
// DISTRICT 9: SUNSET HILLSIDE SUBURBS & 4 DRAINED BACKYARD POOLS ("THE BURBS")
//             Bounds: X[+190, +390], Z[-310, -140]
// ============================================================================
void buildDistrict9SunsetSuburbs(WorldBuildContext& ctx) {
    ParkBatcher& B = ctx.batcher;
    World& W = ctx.world;

    // ------------------------------------------------------------------------
    // 9A. SUNSET RIDGE OVERLOOK (y = +8.5m, WARP #9!) & WINDING HILLSIDE STREET
    //     + VALLEY SUBURBAN STREET GRID (Palm Crest Dr, Lower Burbs Ave,
    //       Poolside St, Schoolyard Way w/ X=+190 & Z=-140 Tie-Ins!)
    // ------------------------------------------------------------------------
    const float ridgeTopY = 8.5f;

    // 1) Sunset Ridge Overlook Cul-de-Sac Plateau (X[342, 384], Z[-304, -274], y = 8.5m)
    //    Warp #9 spawns cleanly at (358.0, 8.5, -290.0), yaw = 2.82f looking WSW down Sunset Ridge Dr!
    {
        int cOver = spatialCell(362.0f, -290.0f);
        auto& asph  = B.get(cOver, MAT_ASPHALT, true, LOD_MACRO);
        auto& plaza = B.get(cOver, MAT_CONCRETE_PLAZA, true, LOD_MACRO);
        auto& cliff = B.get(cOver, MAT_CLIFF_ROCK, true, LOD_MACRO);
        auto& grass = B.get(cOver, MAT_GRASS, false, LOD_MACRO);

        // Elevated Sunset Ridge cul-de-sac deck + concrete curb ring
        asph.setColor({0.95f, 0.95f, 0.96f}, 1.0f);
        asph.setUVScale(0.11f);
        asph.bevelBoxMinMax({344.0f, ridgeTopY - 0.50f, -301.0f}, {382.0f, ridgeTopY, -277.0f}, 0.06f, false, 0.86f);
        plaza.setColor({0.95f, 0.93f, 0.89f}, 1.0f);
        plaza.setUVScale(0.28f);
        plaza.bevelBoxMinMax({343.0f, ridgeTopY - 0.55f, -304.0f}, {384.0f, ridgeTopY - 0.01f, -275.0f}, 0.08f, false, 0.80f);
        ctx.addSolid({{343.0f, 0.0f, -304.0f}, {384.0f, ridgeTopY, -275.0f}, SURF_ASPHALT});

        // Terraced sandstone & grassy hillside slopes supporting the Overlook down to y = 0!
        cliff.setColor({0.96f, 0.91f, 0.84f}, 1.0f);
        cliff.setUVScale(0.07f);
        cliff.quad({343.0f, 0.0f, -264.0f}, {388.0f, 0.0f, -264.0f},
                   {384.0f, ridgeTopY - 0.3f, -275.0f}, {343.0f, ridgeTopY - 0.3f, -275.0f},
                   {0.0f, 0.62f, 0.78f}, 45.0f, 14.0f, 0.72f, 0.72f, 0.96f, 0.96f);
        cliff.quad({389.0f, 0.0f, -309.0f}, {389.0f, 0.0f, -264.0f},
                   {384.0f, ridgeTopY - 0.3f, -275.0f}, {384.0f, ridgeTopY - 0.3f, -304.0f},
                   {0.78f, 0.62f, 0.0f}, 45.0f, 14.0f, 0.72f, 0.72f, 0.96f, 0.96f);
        grass.setColor({0.78f, 0.88f, 0.64f}, 1.0f);
        grass.setUVScale(0.12f);
        grass.quad({343.0f, ridgeTopY + 0.01f, -304.0f}, {343.0f, ridgeTopY + 0.01f, -301.2f},
                   {384.0f, ridgeTopY + 0.01f, -301.2f}, {384.0f, ridgeTopY + 0.01f, -304.0f}, {0, 1, 0});

        // Scenic Overlook Guardrail, Benches, Palms, Café Umbrella & Floodlight #1!
        ctx.addDeckRail({345.0f, ridgeTopY, -275.4f}, {383.5f, ridgeTopY, -275.4f}, 1.00f, true);
        ctx.addDeckRail({383.5f, ridgeTopY, -303.5f}, {383.5f, ridgeTopY, -275.4f}, 1.00f, true);
        ctx.addDeckRail({345.0f, ridgeTopY, -303.5f}, {383.5f, ridgeTopY, -303.5f}, 1.00f, true);
        world_props::addSkateBench(B, W, cOver, {368.0f, ridgeTopY, -277.2f}, 0.0f, 2.8f, true);
        world_props::addSkateBench(B, W, cOver, {376.0f, ridgeTopY, -277.2f}, 0.0f, 2.8f, true);
        world_props::addPalmTree(B, cOver, {381.0f, ridgeTopY, -299.5f}, 10.6f, 2.5f, 1.3f, 9001);
        world_props::addPalmTree(B, cOver, {381.0f, ridgeTopY, -280.0f}, 9.8f,  2.8f, 1.2f, 9002);
        world_props::addDeciduousTree(B, cOver, {372.0f, ridgeTopY, -302.2f}, 1.25f, 9003);
        world_props::addParkedCar(ctx, {374.0f, ridgeTopY, -296.5f}, PI, {0.94f, 0.44f, 0.16f}); // sunset cruiser!
        world_props::addTrashBin(ctx, {379.5f, ridgeTopY, -286.0f}, 0.0f);
        // District 9 Floodlight #1: Sunset Ridge Overlook
        addExactFloodlight(ctx, {356.0f, ridgeTopY, -276.4f}, {356.0f, ridgeTopY + 8.5f, -284.0f}, -PI * 0.5f, 9.0f);
    }

    // 2) Winding Gently Sloped California Hillside Street: SUNSET RIDGE DRIVE!
    //    Stays flush y = 8.512m across the Overlook deck edge (X = 354 -> 343), then sweeps
    //    with a C1 arc-length smoothstep grade down to exact flush merge (208, 0.012, -238)!
    std::vector<SplineRibbonNode> hillNodesCopy;
    {
        const std::vector<SplineRibbonNode> ctrl = {
            {{354.0f, 0.0f, -288.0f}, 5.0f,  0.00f, 0.0f, 0.0f, 0.90f, 0.90f}, // 0: Inside Overlook cul-de-sac
            {{343.0f, 0.0f, -286.2f}, 5.0f,  0.00f, 0.0f, 0.0f, 0.90f, 0.90f}, // 1: Exact Overlook West rim (X=343)
            {{324.0f, 0.0f, -282.5f}, 5.0f,  0.03f, 0.0f, 0.0f, 0.90f, 0.90f}, // 2: East ridge curve
            {{296.0f, 0.0f, -275.5f}, 5.0f,  0.04f, 0.0f, 0.0f, 0.90f, 0.90f}, // 3: Mid ridge sweep
            {{266.0f, 0.0f, -271.5f}, 5.0f, -0.03f, 0.0f, 0.0f, 0.90f, 0.90f}, // 4: West ridge bend
            {{236.0f, 0.0f, -270.0f}, 5.0f, -0.04f, 0.0f, 0.0f, 0.90f, 0.90f}, // 5: Lower curve
            {{213.0f, 0.0f, -258.5f}, 5.2f, -0.02f, 0.0f, 0.0f, 0.90f, 0.90f}, // 6: Valley approach
            {{208.0f, 0.0f, -238.0f}, 6.0f,  0.00f, 0.0f, 0.0f, 0.90f, 0.60f}  // 7: Exact flush merge into Lower Burbs Ave!
        };

        const int subPerSpan = 6;
        std::vector<SplineRibbonNode> hillNodes = sampleSplineRibbon(ctrl, subPerSpan);
        const int N = (int)hillNodes.size();
        std::vector<float> cumS((size_t)N, 0.0f);
        for (int i = 1; i < N; i++) {
            cumS[(size_t)i] = cumS[(size_t)(i - 1)] +
                std::hypot(hillNodes[(size_t)i].pos.x - hillNodes[(size_t)(i - 1)].pos.x,
                           hillNodes[(size_t)i].pos.z - hillNodes[(size_t)(i - 1)].pos.z);
        }
        const float sDropStart = cumS[(size_t)(1 * subPerSpan)];       // exact X = 343.0 rim!
        const float sDropEnd   = cumS[(size_t)(N - 1)] - 6.0f;         // 6m flat merge apron at bottom!
        const float dropSpan   = std::max(1.0f, sDropEnd - sDropStart);
        for (int i = 0; i < N; i++) {
            float s = cumS[(size_t)i];
            if (s <= sDropStart) {
                hillNodes[(size_t)i].pos.y   = ridgeTopY + 0.012f;
                hillNodes[(size_t)i].bankRad = 0.0f;
            } else if (s >= sDropEnd) {
                hillNodes[(size_t)i].pos.y   = 0.012f;
                hillNodes[(size_t)i].bankRad = 0.0f;
            } else {
                float u  = clampf((s - sDropStart) / dropSpan, 0.0f, 1.0f);
                float sm = u * u * (3.0f - 2.0f * u);
                hillNodes[(size_t)i].pos.y = lerpf(ridgeTopY + 0.012f, 0.012f, sm);
                float env = smoothstep(0.0f, 0.12f, u) * smoothstep(1.0f, 0.88f, u);
                hillNodes[(size_t)i].bankRad *= env;
            }
        }
        hillNodesCopy = hillNodes;

        // Visual hillside asphalt road + sandstone embankment skirt distributed cleanly across cells!
        MeshBuilder roadMb, embMb;
        roadMb.setColor({0.95f, 0.95f, 0.96f}, 1.0f);
        roadMb.setUVScale(0.11f);
        embMb.setColor({0.90f, 0.87f, 0.80f}, 1.0f);
        embMb.setUVScale(0.14f);
        roadMb.splineRibbonMesh(hillNodes, 4, true, 0.0f, 1.8f, &embMb, false);
        distributeMeshByCell(roadMb, B, MAT_ASPHALT, true, LOD_MACRO);
        distributeMeshByCell(embMb,  B, MAT_CLIFF_ROCK, true, LOD_MACRO);

        // Painted double-yellow centerline along Sunset Ridge Drive!
        for (size_t i = 0; i + 1 < hillNodes.size(); i++) {
            Vec3 p0 = hillNodes[i].pos, p1 = hillNodes[i + 1].pos;
            Vec3 dp = p1 - p0;
            float hl = std::hypot(dp.x, dp.z);
            if (hl < 1e-4f) continue;
            Vec3 rgt(-dp.z / hl, 0.0f, dp.x / hl);
            auto& yel = B.getAt(0.5f * (p0.x + p1.x), 0.5f * (p0.z + p1.z), MAT_CURB_YELLOW, false, LOD_DETAIL);
            yel.setColor({0.98f, 0.86f, 0.24f}, 0.95f);
            for (float cOff : {-0.13f, 0.13f}) {
                yel.quad(p0 + rgt * (cOff - 0.05f) + Vec3(0, 0.018f, 0),
                         p0 + rgt * (cOff + 0.05f) + Vec3(0, 0.018f, 0),
                         p1 + rgt * (cOff + 0.05f) + Vec3(0, 0.018f, 0),
                         p1 + rgt * (cOff - 0.05f) + Vec3(0, 0.018f, 0), {0, 1, 0});
            }
        }

        // Register continuous physics SplineRibbon for Sunset Ridge Drive!
        SplineRibbon hillRib;
        hillRib.nodes        = std::move(hillNodes);
        hillRib.surf         = SURF_ASPHALT;
        hillRib.alwaysOnRamp = true;
        hillRib.isDitch      = false;
        ctx.addRibbon(std::move(hillRib));
    }

    // 3) Valley California Suburban Streets (y = 0.012m, MAT_ROAD_MARKED + plain asphalt intersections!)
    //    - Lower Burbs Ave (N-S): X[202, 214], Z[-238, -140] -> connects South to D4 Quarry at Z = -140!
    //    - Schoolyard Way / Foothill Blvd (E-W): X[190, 384], Z[-154, -142] -> connects West to D2 Uni at X = +190!
    //    - Palm Crest Drive (E-W): X[214, 382], Z[-214, -202]
    //    - Poolside St (N-S East Cross Street): X[300, 310], Z[-258, -154]
    {
        // Lower Burbs Ave (N-S) split cleanly around Palm Crest Dr & Schoolyard Way intersections
        emitMarkedRoadStrip(ctx, 202.0f, -238.0f, 214.0f, -214.0f, false);
        emitAsphaltIntersection(ctx, 202.0f, -214.0f, 214.0f, -202.0f);
        emitMarkedRoadStrip(ctx, 202.0f, -202.0f, 214.0f, -154.0f, false);
        emitAsphaltIntersection(ctx, 202.0f, -154.0f, 214.0f, -142.0f);
        emitMarkedRoadStrip(ctx, 202.0f, -142.0f, 214.0f, -140.0f, false);

        // Schoolyard Way / Foothill Blvd (E-W)
        emitMarkedRoadStrip(ctx, 190.0f, -154.0f, 202.0f, -142.0f, true);
        emitMarkedRoadStrip(ctx, 214.0f, -154.0f, 300.0f, -142.0f, true);
        emitAsphaltIntersection(ctx, 300.0f, -154.0f, 310.0f, -142.0f);
        emitMarkedRoadStrip(ctx, 310.0f, -154.0f, 384.0f, -142.0f, true);

        // Palm Crest Drive (E-W mid-neighborhood boulevard)
        emitMarkedRoadStrip(ctx, 214.0f, -214.0f, 300.0f, -202.0f, true);
        emitAsphaltIntersection(ctx, 300.0f, -214.0f, 310.0f, -202.0f);
        emitMarkedRoadStrip(ctx, 310.0f, -214.0f, 382.0f, -202.0f, true);

        // Poolside St (N-S East residential street)
        emitMarkedRoadStrip(ctx, 300.0f, -258.0f, 310.0f, -214.0f, false);
        emitMarkedRoadStrip(ctx, 300.0f, -202.0f, 310.0f, -154.0f, false);

        // Crisp Painted Suburban Crosswalks at key intersections!
        world_props::addCrosswalk(ctx, {208.0f, 0.015f, -216.0f}, 0.0f,      10.0f, 2.6f);
        world_props::addCrosswalk(ctx, {216.0f, 0.015f, -208.0f}, PI * 0.5f, 10.0f, 2.6f);
        world_props::addCrosswalk(ctx, {208.0f, 0.015f, -156.0f}, 0.0f,      10.0f, 2.6f);
        world_props::addCrosswalk(ctx, {254.0f, 0.015f, -148.0f}, PI * 0.5f, 10.0f, 2.6f);
        world_props::addCrosswalk(ctx, {305.0f, 0.015f, -216.0f}, 0.0f,       8.4f, 2.6f);
        world_props::addCrosswalk(ctx, {305.0f, 0.015f, -200.0f}, 0.0f,       8.4f, 2.6f);

        // Grindable California Suburban Street Curbs (with wide driveway & crosswalk curb-cuts!)
        addCurbSegment(ctx, 216.5f, -214.8f, 231.0f, -214.1f, true, MAT_CONCRETE_PLAZA, 0.16f);
        addCurbSegment(ctx, 242.0f, -214.8f, 256.5f, -214.1f, true, MAT_CONCRETE_PLAZA, 0.16f);
        addCurbSegment(ctx, 267.5f, -214.8f, 282.5f, -214.1f, true, MAT_CONCRETE_PLAZA, 0.16f);
        addCurbSegment(ctx, 312.5f, -214.8f, 333.5f, -214.1f, true, MAT_CONCRETE_PLAZA, 0.16f);
        addCurbSegment(ctx, 344.5f, -214.8f, 367.5f, -214.1f, true, MAT_CONCRETE_PLAZA, 0.16f);
        addCurbSegment(ctx, 217.0f, -201.9f, 248.0f, -201.2f, true, MAT_CURB_RED,       0.18f);
        addCurbSegment(ctx, 256.0f, -201.9f, 297.0f, -201.2f, true, MAT_CONCRETE_PLAZA, 0.16f);
        addCurbSegment(ctx, 336.0f, -201.9f, 359.5f, -201.2f, true, MAT_CONCRETE_PLAZA, 0.16f);
        addCurbSegment(ctx, 218.0f, -154.8f, 248.0f, -154.1f, true, MAT_CURB_YELLOW,    0.18f);
        addCurbSegment(ctx, 260.0f, -154.8f, 297.0f, -154.1f, true, MAT_CONCRETE_PLAZA, 0.16f);
        addCurbSegment(ctx, 313.0f, -154.8f, 348.0f, -154.1f, true, MAT_CONCRETE_PLAZA, 0.16f);
        addCurbSegment(ctx, 354.0f, -154.8f, 382.0f, -154.1f, true, MAT_CONCRETE_PLAZA, 0.16f);
        addCurbSegment(ctx, 214.1f, -198.0f, 214.8f, -160.0f, false, MAT_CONCRETE_PLAZA, 0.16f);
        addCurbSegment(ctx, 310.1f, -252.0f, 310.8f, -218.0f, false, MAT_CONCRETE_PLAZA, 0.16f);
    }

    // ------------------------------------------------------------------------
    // 9B. 10 COLORFUL CALIFORNIA SUBURBAN HOUSES (addSuburbanHouse),
    //     SLOPED LAUNCH DRIVEWAYS, HERO CARPORT ROOF DROP (SecretSpot #6!),
    //     WOODEN PRIVACY FENCES (addBackyardFence), MAILBOXES & PARKED CARS!
    // ------------------------------------------------------------------------
    {
        // Helper to sample Sunset Ridge Drive's exact (zCenter, y) at a given X so every
        // upper Ridge House driveway meets the North shoulder cleanly with 0.000m step!
        auto sampleHillRoadAtX = [&](float targetX, float& outZ, float& outY) {
            outZ = -275.0f; outY = 4.0f;
            for (size_t i = 0; i + 1 < hillNodesCopy.size(); i++) {
                float x0 = hillNodesCopy[i].pos.x, x1 = hillNodesCopy[i + 1].pos.x;
                if ((targetX <= x0 && targetX >= x1) || (targetX >= x0 && targetX <= x1)) {
                    float t = clampf((targetX - x0) / std::min(-1e-4f, x1 - x0), 0.0f, 1.0f);
                    outZ = lerpf(hillNodesCopy[i].pos.z, hillNodesCopy[i + 1].pos.z, t);
                    outY = lerpf(hillNodesCopy[i].pos.y, hillNodesCopy[i + 1].pos.y, t);
                    return;
                }
            }
        };

        // --- 3 Upper Hillside Ridge Houses perched on terraced pads above Sunset Ridge Drive! ---
        auto addRidgeTerraceHouse = [&](float hx, float hz, float padY, float yaw,
                                        const Vec3& wallCol, const Vec3& roofCol) {
            int cell = spatialCell(hx, hz);
            auto& conc  = B.get(cell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
            auto& grass = B.get(cell, MAT_GRASS, false, LOD_MACRO);
            // Flat terraced hillside pad supporting house + carport
            conc.setColor({0.84f, 0.82f, 0.78f}, 1.0f);
            conc.setUVScale(0.24f);
            conc.bevelBoxMinMax({hx - 8.5f, 0.0f, hz - 6.0f}, {hx + 11.5f, padY, hz + 5.5f}, 0.08f, false, 0.72f);
            grass.setColor({0.78f, 0.88f, 0.64f}, 1.0f);
            grass.setUVScale(0.16f);
            grass.quad({hx - 8.3f, padY + 0.01f, hz - 5.8f}, {hx - 8.3f, padY + 0.01f, hz + 5.3f},
                       {hx + 11.3f, padY + 0.01f, hz + 5.3f}, {hx + 11.3f, padY + 0.01f, hz - 5.8f}, {0, 1, 0});
            ctx.addSolid({{hx - 8.5f, 0.0f, hz - 6.0f}, {hx + 11.5f, padY, hz + 5.5f}, SURF_CONCRETE});

            // Sloped concrete driveway ramp joining the ridge pad flush to Sunset Ridge Drive's North shoulder!
            float roadCZ = -275.0f, roadY = padY - 0.5f;
            sampleHillRoadAtX(hx + 7.25f, roadCZ, roadY);
            float zRoadShoulder = std::max(hz + 7.5f, roadCZ - 5.15f);
            addBankZ(ctx, hx + 4.2f, hx + 10.3f, hz + 5.5f, zRoadShoulder, padY, roadY,
                     MAT_CONCRETE_PLAZA, {0.94f, 0.93f, 0.90f}, false);

            world_props::addSuburbanHouse(ctx, {hx, padY, hz}, yaw, wallCol, roofCol, true);
        };

        // House 1 (East Ridge: warm Santa Barbara cream + terracotta tile roof)
        addRidgeTerraceHouse(320.0f, -300.0f, 8.2f, 0.14f, {0.97f, 0.92f, 0.82f}, {0.76f, 0.34f, 0.22f});
        // House 2 (Mid Ridge: pastel coastal sage + warm cedar roof)
        addRidgeTerraceHouse(280.0f, -294.0f, 5.8f, 0.12f, {0.82f, 0.90f, 0.82f}, {0.58f, 0.36f, 0.24f});
        // House 3 (West Ridge: sunlit California apricot + slate terracotta roof)
        addRidgeTerraceHouse(240.0f, -292.0f, 2.8f, -0.06f, {0.98f, 0.86f, 0.74f}, {0.68f, 0.32f, 0.24f});

        // --- 7 Lower Valley California Houses at y = 0.0m framing our 4 Secret Backyard Pools! ---
        // North side of Palm Crest Drive (Z = -222, yaw = 0.0 -> fronts & driveways face South onto Z = -214!)
        // House 4 (Hero Carport Roof Drop House! Carport X[233.5, 237.9], Z[-225.6, -218.4], y = 3.60->2.60m!)
        world_props::addSuburbanHouse(ctx, {228.0f, 0.0f, -222.0f}, 0.0f, {0.96f, 0.92f, 0.84f}, {0.74f, 0.32f, 0.22f}, true);
        // House 5 (Directly in front of Pool #1 Kidney Pool: sunny pale blue stucco!)
        world_props::addSuburbanHouse(ctx, {254.0f, 0.0f, -222.0f}, 0.0f, {0.80f, 0.89f, 0.96f}, {0.42f, 0.46f, 0.54f}, true);
        // House 5b (East NW block corner house: warm butter yellow stucco!)
        world_props::addSuburbanHouse(ctx, {281.0f, 0.0f, -222.0f}, 0.0f, {0.98f, 0.93f, 0.74f}, {0.72f, 0.38f, 0.24f}, true);

        // House 6 (In front of Pool #2 Stepped Turquoise Diving Pool: coral peach stucco!)
        world_props::addSuburbanHouse(ctx, {330.0f, 0.0f, -222.0f}, 0.0f, {0.96f, 0.82f, 0.74f}, {0.68f, 0.30f, 0.22f}, true);
        // House 7 (In front of Backyard Wooden Halfpipe: coastal mint cream stucco!)
        world_props::addSuburbanHouse(ctx, {364.0f, 0.0f, -222.0f}, 0.0f, {0.86f, 0.93f, 0.86f}, {0.52f, 0.40f, 0.30f}, true);

        // South side of Palm Crest Drive (Z = -194, yaw = PI -> fronts & driveways face North onto Z = -202!)
        // House 8 (In front of Pool #3 Backyard Clover Bowl: crisp coastal ivory stucco!)
        world_props::addSuburbanHouse(ctx, {334.0f, 0.0f, -194.0f}, PI,   {0.96f, 0.94f, 0.88f}, {0.74f, 0.36f, 0.24f}, true);
        // House 9 (In front of Pool #4 Abandoned Overgrown Pool: weathered dusty grey stucco!)
        world_props::addSuburbanHouse(ctx, {372.0f, 0.0f, -194.0f}, PI,   {0.78f, 0.78f, 0.74f}, {0.42f, 0.45f, 0.38f}, true);

        // Hero Carport Roof Drop Line on House 4 (X[233.5, 237.9], Z[-225.6, -218.4], center y = 3.10m):
        // SecretSpot #6 (D9, districtIdx = 8): Atop House 4's Skateable Carport Roof!
        ctx.addSecretSpot({235.7f, 3.10f, -222.0f},
                          "SUBURBAN CARPORT ROOF",
                          "Climb the rear carport stairs on Palm Crest Dr and drop off the roof",
                          8, 5000);
        // GapZone #1 (D9): CARPORT ROOF DROP (1000 pts) — airing off the sloped carport roof onto the driveway!
        ctx.addGap({{233.2f, 1.10f, -219.2f}, {238.2f, 6.20f, -213.4f}, "CARPORT ROOF DROP", 1000});

        // Sloped Concrete Driveway Launch Kickers (classic suburban street-to-driveway gaps!)
        // Driveway Kicker Duo across House 5's driveway apron (X[258.5, 265.0], Z[-217.5, -213.5])
        addBankX(ctx, 255.0f, 258.8f, -217.2f, -214.2f, 0.0f, 0.82f, MAT_CONCRETE_PLAZA, {0.95f, 0.94f, 0.90f}, true);
        addBankX(ctx, 264.6f, 268.4f, -217.2f, -214.2f, 0.82f, 0.0f, MAT_CONCRETE_PLAZA, {0.95f, 0.94f, 0.90f}, true);
        ctx.addSolid({{258.4f, 0.0f, -217.2f}, {258.8f, 0.62f, -214.2f}, SURF_CONCRETE});
        ctx.addSolid({{264.6f, 0.0f, -217.2f}, {265.0f, 0.62f, -214.2f}, SURF_CONCRETE});
        // GapZone #4 (D9): DRIVEWAY KICKER GAP (800 pts) — gapping cleanly over House 5's driveway & parked car!
        ctx.addGap({{258.6f, 0.70f, -217.8f}, {264.8f, 5.20f, -213.4f}, "DRIVEWAY KICKER GAP", 800});

        // Extra sloped driveway launch kicker at House 6 (X[335..340], Z[-217..-214])
        addBankZ(ctx, 335.5f, 339.8f, -214.2f, -217.2f, 0.0f, 0.78f, MAT_CONCRETE_PLAZA, {0.95f, 0.94f, 0.90f}, true);

        // --- Wooden Suburban Privacy Fences (addBackyardFence) enclosing all 4 Backyard Pools! ---
        // Every fence is 1.35m tall (hoppable on foot F+Space, ollieable/grindable on board!) with clean side gates!
        // Quadrant NW (Pool #1 Kidney Pool): X[222, 294], Z[-258, -228]
        world_props::addBackyardFence(ctx, {222.0f, 0.0f, -258.0f}, {294.0f, 0.0f, -258.0f}, 1.35f);
        world_props::addBackyardFence(ctx, {222.0f, 0.0f, -258.0f}, {222.0f, 0.0f, -228.0f}, 1.35f);
        world_props::addBackyardFence(ctx, {294.0f, 0.0f, -258.0f}, {294.0f, 0.0f, -228.0f}, 1.35f);
        // Front side-yard privacy fence between House 4 & House 5 (X[240, 248.5], Z = -229.0) — launch right over it!
        world_props::addBackyardFence(ctx, {240.2f, 0.0f, -229.0f}, {248.4f, 0.0f, -229.0f}, 1.35f);
        // Walkable side-gate opening at X[264, 270] between House 5 & House 5b (fence covers X[270, 275])
        world_props::addBackyardFence(ctx, {270.0f, 0.0f, -229.0f}, {275.4f, 0.0f, -229.0f}, 1.35f);

        // Street-side Concrete Kicker Bank launching straight over the wooden fence into Pool #1 Kidney Pool!
        addBankZ(ctx, 241.5f, 247.2f, -224.2f, -227.8f, 0.0f, 1.15f, MAT_CONCRETE_PLAZA, {0.95f, 0.94f, 0.90f}, true);
        ctx.addSolid({{241.5f, 0.0f, -227.8f}, {247.2f, 0.85f, -227.3f}, SURF_CONCRETE});
        // GapZone #3 (D9): FENCE TO KIDNEY POOL (950 pts) — ollieing over the wooden privacy fence into Pool #1!
        ctx.addGap({{241.0f, 1.10f, -234.5f}, {248.0f, 6.40f, -227.5f}, "FENCE TO KIDNEY POOL", 950});

        // Quadrant NE (Pool #2 Diving Pool + Wood Halfpipe): X[314, 386], Z[-258, -228]
        world_props::addBackyardFence(ctx, {314.0f, 0.0f, -258.0f}, {386.0f, 0.0f, -258.0f}, 1.35f);
        world_props::addBackyardFence(ctx, {314.0f, 0.0f, -258.0f}, {314.0f, 0.0f, -234.0f}, 1.35f); // 6m gate South!
        world_props::addBackyardFence(ctx, {386.0f, 0.0f, -258.0f}, {386.0f, 0.0f, -228.0f}, 1.35f);
        world_props::addBackyardFence(ctx, {340.5f, 0.0f, -229.0f}, {352.0f, 0.0f, -229.0f}, 1.35f); // gate X[352, 358]

        // Quadrant SE (Pool #3 Clover Bowl + Pool #4 Abandoned Graffiti Pool): X[314, 386], Z[-188, -155.5]
        world_props::addBackyardFence(ctx, {314.0f, 0.0f, -155.5f}, {346.0f, 0.0f, -155.5f}, 1.35f);
        world_props::addBackyardFence(ctx, {354.0f, 0.0f, -155.5f}, {386.0f, 0.0f, -155.5f}, 1.35f); // 8m opening between yards!
        world_props::addBackyardFence(ctx, {314.0f, 0.0f, -188.0f}, {314.0f, 0.0f, -155.5f}, 1.35f);
        world_props::addBackyardFence(ctx, {386.0f, 0.0f, -188.0f}, {386.0f, 0.0f, -155.5f}, 1.35f);
        // Divider privacy fence between Pool #3 and Pool #4 with a 6m broken/open transfer gap in the middle!
        world_props::addBackyardFence(ctx, {350.0f, 0.0f, -188.0f}, {350.0f, 0.0f, -175.5f}, 1.35f);
        world_props::addBackyardFence(ctx, {350.0f, 0.0f, -168.5f}, {350.0f, 0.0f, -155.5f}, 1.35f);
        // Front street-side yard fence between House 8 & House 9 (leaving walkable side gate!)
        world_props::addBackyardFence(ctx, {340.2f, 0.0f, -190.5f}, {354.0f, 0.0f, -190.5f}, 1.35f);

        // Mailboxes at every suburban driveway!
        addSuburbanMailbox(ctx, {232.2f, 0.0f, -214.8f}, PI * 0.5f, {0.18f, 0.22f, 0.28f});
        addSuburbanMailbox(ctx, {265.2f, 0.0f, -214.8f}, PI * 0.5f, {0.20f, 0.42f, 0.64f});
        addSuburbanMailbox(ctx, {285.2f, 0.0f, -214.8f}, PI * 0.5f, {0.72f, 0.22f, 0.18f});
        addSuburbanMailbox(ctx, {334.2f, 0.0f, -214.8f}, PI * 0.5f, {0.18f, 0.22f, 0.28f});
        addSuburbanMailbox(ctx, {368.2f, 0.0f, -214.8f}, PI * 0.5f, {0.22f, 0.48f, 0.36f});
        addSuburbanMailbox(ctx, {329.8f, 0.0f, -201.2f}, -PI * 0.5f, {0.18f, 0.22f, 0.28f});
        addSuburbanMailbox(ctx, {367.8f, 0.0f, -201.2f}, -PI * 0.5f, {0.42f, 0.40f, 0.36f});

        // Parked Suburban Cars along driveways & curb bays!
        world_props::addParkedCar(ctx, {261.8f, 0.02f, -216.0f}, PI * 0.5f, {0.16f, 0.54f, 0.72f}); // inside Driveway Kicker Gap!
        world_props::addParkedCar(ctx, {223.5f, 0.01f, -212.2f}, 0.0f,      {0.88f, 0.22f, 0.18f}); // red coupe curb bay
        world_props::addParkedCar(ctx, {288.0f, 0.01f, -212.2f}, PI,        {0.94f, 0.94f, 0.91f}); // white sedan
        world_props::addParkedCar(ctx, {320.0f, 0.01f, -212.2f}, 0.0f,      {0.94f, 0.74f, 0.18f}); // california gold
        world_props::addParkedCar(ctx, {352.0f, 0.01f, -203.8f}, PI,        {0.24f, 0.44f, 0.68f}); // navy station wagon
        world_props::addParkedCar(ctx, {302.2f, 0.01f, -172.0f}, PI * 0.5f, {0.72f, 0.34f, 0.22f}); // terracotta cruiser

        // Suburban Streetlights, Hydrants, Trash Bins, Lush Trees & Palms!
        world_props::addStreetlight(B, W, -1, {216.0f, 0.0f, -214.6f},  PI * 0.5f, 6.8f, false);
        world_props::addStreetlight(B, W, -1, {252.0f, 0.0f, -214.6f},  PI * 0.5f, 6.8f, false);
        world_props::addStreetlight(B, W, -1, {298.5f, 0.0f, -214.6f},  PI * 0.5f, 6.8f, false);
        world_props::addStreetlight(B, W, -1, {346.0f, 0.0f, -214.6f},  PI * 0.5f, 6.8f, false);
        world_props::addStreetlight(B, W, -1, {311.5f, 0.0f, -180.0f},  PI,        6.8f, false);
        world_props::addStreetlight(B, W, -1, {215.5f, 0.0f, -176.0f},  0.0f,      6.8f, false);
        world_props::addStreetlight(B, W, -1, {254.0f, 0.0f, -154.6f},  PI * 0.5f, 6.8f, false);
        world_props::addStreetlight(B, W, -1, {346.0f, 0.0f, -154.6f},  PI * 0.5f, 6.8f, false);

        world_props::addFireHydrant(B, W, -1, {216.5f, 0.0f, -215.5f});
        world_props::addFireHydrant(B, W, -1, {298.5f, 0.0f, -200.5f});
        world_props::addFireHydrant(B, W, -1, {312.0f, 0.0f, -155.2f});
        world_props::addTrashBin(ctx, {239.0f, 0.0f, -216.0f}, 0.0f);
        world_props::addTrashBin(ctx, {312.2f, 0.0f, -216.0f}, 0.0f);
        world_props::addTrashBin(ctx, {360.5f, 0.0f, -200.0f}, 0.0f);
        world_props::addElectricalBox(ctx, {297.2f, 0.0f, -238.0f}, PI * 0.5f);

        // California Suburban Trees & Palm Trees lining yards & streets (strictly clear of pools & roads!)
        unsigned sSeed = 9201;
        const Vec3 subTrees[] = {
            {225.0f, 0.0f, -252.0f}, {233.0f, 0.0f, -236.0f}, {288.0f, 0.0f, -252.0f},
            {288.0f, 0.0f, -236.0f}, {317.0f, 0.0f, -254.0f}, {354.5f, 0.0f, -254.0f},
            {382.5f, 0.0f, -254.0f}, {318.0f, 0.0f, -184.0f}, {382.0f, 0.0f, -184.0f},
            {382.0f, 0.0f, -160.0f}, {355.0f, 0.0f, -185.0f}, {355.0f, 0.0f, -160.0f},
            {221.0f, 0.0f, -195.0f}, {293.0f, 0.0f, -195.0f}, {222.0f, 0.0f, -158.0f},
            {294.0f, 0.0f, -158.0f}, {197.0f, 0.0f, -220.0f}, {197.0f, 0.0f, -180.0f}
        };
        for (const auto& tp : subTrees) {
            world_props::addDeciduousTree(B, -1, tp, 1.05f + randf(sSeed) * 0.40f, sSeed);
        }
        const Vec3 subPalms[] = {
            {219.5f, 0.0f, -216.2f}, {268.0f, 0.0f, -216.2f}, {317.5f, 0.0f, -216.2f},
            {378.5f, 0.0f, -216.2f}, {319.0f, 0.0f, -200.0f}, {381.0f, 0.0f, -200.0f},
            {238.0f, 0.0f, -156.2f}, {278.0f, 0.0f, -156.2f}
        };
        for (const auto& pp : subPalms) {
            world_props::addPalmTree(B, -1, pp, 9.2f + randf(sSeed) * 2.8f, randf(sSeed) * TAU, 1.1f, sSeed);
        }
    }

    // ------------------------------------------------------------------------
    // 9C. 4 DISTINCT DRAINED BACKYARD SWIMMING POOLS (ALL 4m-Aligned Cutouts!)
    //     + Welded Zero-Gap Coping (bowlCopingRing) + MAT_POOL_TILE!
    // ------------------------------------------------------------------------
    {
        // ==== POOL #1: CLASSIC CALIFORNIA KIDNEY POOL (Cutout [240, 272] x [-256, -232]) ====
        // Deep West deep-end + shallow East steps + patio umbrella & lounge deck!
        {
            BowlDef kidney;
            kidney.center = {256.0f, 0.0f, -244.0f};
            kidney.baseR  = 7.2f;
            kidney.depth  = 2.65f;
            kidney.transW = 3.1f;
            kidney.curveK = 0.968f;
            kidney.c1     = -0.50f;
            kidney.c2     =  1.35f;
            kidney.s2     =  0.85f;
            kidney.surf   = SURF_CONCRETE;

            buildDrainedPool(ctx, kidney,
                             240.0f, -256.0f, 272.0f, -232.0f, 44,
                             {0.97f, 0.98f, 0.97f}, // crisp classic California pool plaster
                             {0.96f, 0.99f, 1.00f}, // bright blue pool tiles
                             {0.96f, 0.93f, 0.87f}, // sunlit tan flagstone patio deck
                             MAT_MARBLE_PLAZA, 0.855f);

            // Shallow-end curved concrete entry steps tucked into the East shallow pocket (X ~ 260..263.5)
            int cP1 = spatialCell(256.0f, -244.0f);
            auto& stp = B.get(cP1, MAT_CONCRETE_BOWL, true, LOD_OBSTACLE);
            stp.setColor({0.95f, 0.96f, 0.94f}, 1.0f);
            stp.setUVScale(0.45f);
            for (int k = 0; k < 3; k++) {
                float sx0 = 260.4f + k * 0.55f;
                float sy  = -kidney.depth + (k + 1) * 0.34f;
                stp.bevelBoxMinMax({sx0, -kidney.depth, -245.4f + k * 0.12f},
                                   {sx0 + 0.55f, sy, -242.6f - k * 0.12f}, 0.02f, false, 0.82f);
                ctx.addSolid({{sx0, -kidney.depth, -245.4f + k * 0.12f},
                              {sx0 + 0.55f, sy, -242.6f - k * 0.12f}, SURF_CONCRETE});
            }
            // Poolside patio umbrella & wooden backyard bench
            world_props::addCafeUmbrella(ctx, {268.5f, 0.0f, -235.5f}, 0.35f, {0.16f, 0.64f, 0.80f});
            world_props::addSkateBench(B, W, cP1, {244.0f, 0.0f, -253.5f}, 0.0f, 2.6f, true);
            // District 9 Floodlight #2: Kidney Pool / Palm Crest Street
            addExactFloodlight(ctx, {270.0f, 0.0f, -233.5f}, {256.0f, 10.5f, -215.0f}, 2.40f, 10.8f);
        }

        // ==== POOL #2: STEPPED TURQUOISE DIVING POOL w/ SKATEABLE DIVING BOARD! ====
        // Cutout [320, 352] x [-256, -232], elongated 3.0m deep turquoise diving basin!
        {
            BowlDef diving;
            diving.center = {336.0f, 0.0f, -244.0f};
            diving.baseR  = 7.4f;
            diving.depth  = 3.00f;
            diving.transW = 3.3f;
            diving.curveK = 0.972f;
            diving.c2     = 2.40f; // elongated E-W diving pool (X radius 9.8m, Z radius 5.0m!)
            diving.surf   = SURF_CONCRETE;

            buildDrainedPool(ctx, diving,
                             320.0f, -256.0f, 352.0f, -232.0f, 44,
                             {0.80f, 0.96f, 0.97f}, // cool turquoise pool plaster!
                             {0.68f, 0.98f, 0.96f}, // vibrant turquoise ceramic waterline tile!
                             {0.94f, 0.92f, 0.88f}, // travertine pool deck
                             MAT_MARBLE_PLAZA, 0.820f); // taller turquoise tile band!

            int cP2 = spatialCell(336.0f, -244.0f);
            auto& conc  = B.get(cP2, MAT_CONCRETE_BOWL, true, LOD_OBSTACLE);
            auto& board = B.get(cP2, MAT_SKATELITE, true, LOD_OBSTACLE);
            auto& chrom = B.get(cP2, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            auto& tile  = B.get(cP2, MAT_POOL_TILE, false, LOD_DETAIL);

            // Painted turquoise swimming lane lines on the deep pool floor (-2.99m)
            tile.setColor({0.14f, 0.46f, 0.62f}, 1.0f);
            tile.quad({330.0f, -2.990f, -244.18f}, {330.0f, -2.990f, -243.82f},
                      {341.0f, -2.990f, -243.82f}, {341.0f, -2.990f, -244.18f}, {0, 1, 0});

            // Stepped Concrete Shallow-End Pool Steps on the East floor (X = 340.6..342.4)
            conc.setColor({0.84f, 0.96f, 0.96f}, 1.0f);
            for (int k = 0; k < 3; k++) {
                float sx0 = 340.6f + k * 0.55f;
                float sy  = -3.00f + (k + 1) * 0.36f;
                conc.bevelBoxMinMax({sx0, -3.00f, -245.3f}, {sx0 + 0.55f, sy, -242.7f}, 0.02f, false, 0.82f);
                ctx.addSolid({{sx0, -3.00f, -245.3f}, {sx0 + 0.55f, sy, -242.7f}, SURF_CONCRETE});
            }

            // Iconic SKATEABLE SPRINGBOARD DIVING BOARD jutting out over the 3.0m deep West end!
            // Smooth entry bank on West patio (X[321.5, 325.8], y=0.0->0.82m) + cantilevered springboard (X[325.8, 329.2])!
            // Elevated mn.y = 0.66m over the overhang so skaters carving underneath inside the pool NEVER collide!
            addBankX(ctx, 321.5f, 325.8f, -244.65f, -243.35f, 0.0f, 0.82f, MAT_MARBLE_PLAZA, {0.96f, 0.95f, 0.92f}, true);
            ctx.addSolid({{325.0f, 0.0f, -244.65f}, {325.9f, 0.82f, -243.35f}, SURF_CONCRETE});

            board.setColor({0.97f, 0.98f, 1.00f}, 1.0f);
            board.setUVScale(0.6f);
            board.bevelBoxMinMax({325.5f, 0.72f, -244.45f}, {329.2f, 0.84f, -243.55f}, 0.02f, true, 0.94f);
            // Elevated overhang SolidBox (mn.y = 0.68m -> clear of bowl wall & floor below!)
            ctx.addSolid({{325.5f, 0.68f, -244.45f}, {329.2f, 0.84f, -243.55f}, SURF_WOOD});
            // Chrome springboard fulcrum stand & twin side handrails
            chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            chrom.cylinder({326.1f, 0.0f, -244.30f}, {326.1f, 0.74f, -244.30f}, 0.045f, 8, true);
            chrom.cylinder({326.1f, 0.0f, -243.70f}, {326.1f, 0.74f, -243.70f}, 0.045f, 8, true);
            chrom.tubeRail({325.6f, 1.48f, -244.48f}, {327.2f, 1.48f, -244.48f}, 0.028f, 0.84f, 0.84f, 0, 8, true, true);
            chrom.tubeRail({325.6f, 1.48f, -243.52f}, {327.2f, 1.48f, -243.52f}, 0.028f, 0.84f, 0.84f, 0, 8, true, true);
            // Grindable diving board edges!
            ctx.addEdge({{325.5f, 0.86f, -244.45f}, {329.2f, 0.86f, -244.45f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
            ctx.addEdge({{325.5f, 0.86f, -243.55f}, {329.2f, 0.86f, -243.55f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});

            // GapZone #2 (D9): DIVING BOARD TRANSFER (1100 pts) — airing off the diving board into the 3m pool!
            ctx.addGap({{327.8f, 0.30f, -246.2f}, {333.8f, 6.20f, -241.8f}, "DIVING BOARD TRANSFER", 1100});
        }

        // ==== POOL #3: BACKYARD CLOVER BOWL (Cutout [316, 348] x [-188, -156]) ====
        // Tight, snappy 3-lobe California backyard skate bowl w/ full welded coping loop!
        {
            BowlDef clover;
            clover.center = {332.0f, 0.0f, -172.0f};
            clover.baseR  = 8.2f;
            clover.depth  = 2.55f;
            clover.transW = 3.0f;
            clover.curveK = 0.970f;
            clover.c3     = 1.55f; // crisp 3-lobe clover contour!
            clover.surf   = SURF_CONCRETE;

            buildDrainedPool(ctx, clover,
                             316.0f, -188.0f, 348.0f, -156.0f, 48,
                             {0.98f, 0.96f, 0.92f}, // warm smooth troweled cream bowl concrete
                             {0.94f, 0.98f, 1.00f}, // classic glazed pool tile
                             {0.95f, 0.93f, 0.89f}, // sunlit concrete backyard patio
                             MAT_CONCRETE_PLAZA, 0.860f);

            world_props::addCafeUmbrella(ctx, {320.0f, 0.0f, -160.5f}, -0.25f, {0.94f, 0.44f, 0.22f});
            world_props::addSkateBench(B, W, -1, {343.5f, 0.0f, -184.5f}, 0.0f, 2.6f, true);
        }

        // ==== POOL #4: ABANDONED OVERGROWN GRAFFITI POOL (Cutout [352, 384] x [-188, -156]) ====
        // Giant MAT_GRAFFITI_4 mural on the pool bottom + brick patio ledges + SecretSpot #5!
        {
            BowlDef aband;
            aband.center = {368.0f, 0.0f, -172.0f};
            aband.baseR  = 8.0f;
            aband.depth  = 2.45f;
            aband.transW = 3.0f;
            aband.curveK = 0.962f;
            aband.c1     =  0.45f;
            aband.c2     =  1.15f;
            aband.s2     = -0.85f;
            aband.surf   = SURF_CONCRETE;

            buildDrainedPool(ctx, aband,
                             352.0f, -188.0f, 384.0f, -156.0f, 44,
                             {0.88f, 0.89f, 0.84f}, // aged weathered concrete floor
                             {0.82f, 0.90f, 0.86f}, // faded teal pool waterline tile
                             {0.89f, 0.85f, 0.79f}, // weathered backyard patio
                             MAT_CONCRETE_PLAZA, 0.855f);

            int cP4 = spatialCell(368.0f, -172.0f);
            // Vibrant Nano Banana MAT_GRAFFITI_4 spray-paint mural across the flat bottom of Pool #4!
            auto& graf4 = B.get(cP4, MAT_GRAFFITI_4, false, LOD_OBSTACLE);
            graf4.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            graf4.quadUV({364.2f, -aband.depth + 0.012f, -175.4f},
                         {371.8f, -aband.depth + 0.012f, -175.4f},
                         {371.8f, -aband.depth + 0.012f, -168.6f},
                         {364.2f, -aband.depth + 0.012f, -168.6f},
                         {0, 1, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});

            // Weathered Terracotta Brick Patio Ledges (grindable!) framing the abandoned pool deck!
            ctx.addCopingLedge(355.0f, -186.2f, 378.0f, -184.6f, 0.0f, 0.52f, MAT_BRICK, true, EDGE_LEDGE);
            ctx.addCopingLedge(380.2f, -182.0f, 381.8f, -162.0f, 0.0f, 0.52f, MAT_BRICK, true, EDGE_LEDGE);
            // Overgrown backyard brick planter & cracked patio dumpsters/crates
            world_props::addBrickPlanter(B, W, cP4, {356.5f, 0.0f, -160.5f}, 1.6f, 1.6f, 0.54f, true, 9401);
            world_props::addBrickPlanter(B, W, cP4, {379.5f, 0.0f, -159.5f}, 1.5f, 1.5f, 0.54f, true, 9402);

            // SecretSpot #5 (D9, districtIdx = 8): ABANDONED GRAFFITI POOL!
            ctx.addSecretSpot({368.0f, -aband.depth, -172.0f},
                              "ABANDONED GRAFFITI POOL",
                              "Find the overgrown backyard behind the grey house on Palm Crest Dr",
                              8, 5000);

            // GapZone #7 (D9): CLOVER TO GRAFFITI POOL (1050 pts) — transferring through the broken divider fence!
            ctx.addGap({{346.0f, 0.35f, -175.5f}, {354.5f, 6.20f, -168.5f}, "CLOVER TO GRAFFITI POOL", 1050});
        }
    }

    // ------------------------------------------------------------------------
    // 9D. BACKYARD WOODEN HALFPIPE (addWoodHalfpipe in NE Backyard!)
    //     Center: (370.0, 0.0, -244.0), skates N-S inside House 7's spacious yard!
    // ------------------------------------------------------------------------
    {
        world_props::addWoodHalfpipe(ctx, {370.0f, 0.0f, -244.0f}, PI * 0.5f, 8.4f, 2.4f, 4.2f);
        // Sponsor banner & patio bench beside the backyard DIY vert ramp
        world_props::addSponsorBanner(B, -1, {383.5f, 0.0f, -244.0f}, -PI * 0.5f, 5.2f, 1.6f, 3.0f, MAT_BANNER_1);
        world_props::addSkateBench(B, W, -1, {357.5f, 0.0f, -244.0f}, PI * 0.5f, 2.6f, true);

        // GapZone #6 (D9): BACKYARD VERT LAUNCH (900 pts) — boosting high above the wooden halfpipe!
        ctx.addGap({{365.5f, 2.50f, -250.5f}, {374.5f, 7.80f, -237.5f}, "BACKYARD VERT LAUNCH", 900});

        // District 9 Floodlight #3: Illuminating Diving Pool & Backyard Halfpipe!
        addExactFloodlight(ctx, {354.5f, 0.0f, -231.0f}, {354.5f, 10.5f, -234.0f}, -PI * 0.5f, 10.6f);
    }

    // ------------------------------------------------------------------------
    // 9E. NEIGHBORHOOD SCHOOLYARD SKATE PLAZA (X[218, 296], Z[-198, -156])
    //     Brick School Building + Echoing Covered Concrete Breezeway (ReverbZone = 0.88f
    //     + SecretSpot #7!) + Schoolyard 6-Stair Handrail + Basketball Court + Brick Bleachers
    //     + 2-Tier Manual Pads + 3 Wooden Picnic Tables + Flatbar & Pole Jam!
    // ------------------------------------------------------------------------
    {
        const int cSch = spatialCell(256.0f, -176.0f);
        auto& brick = B.get(cSch, MAT_BRICK, true, LOD_MACRO);
        auto& conc  = B.get(cSch, MAT_ARCH_CONCRETE, true, LOD_MACRO);
        auto& plaza = B.get(cSch, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
        auto& asph  = B.get(cSch, MAT_ASPHALT, false, LOD_MACRO);
        auto& paint = B.get(cSch, MAT_MARBLE_PLAZA, false, LOD_DETAIL);
        auto& chrom = B.get(cSch, MAT_METAL_CHROME, true, LOD_OBSTACLE);

        // 1) Varnhaven Neighborhood School Brick Building (X[239, 290], Z[-198, -188], H = 8.4m)
        //    + Echoing Covered Concrete Breezeway Tunnel (X[224, 239], Z[-198, -188], open underneath y=0..4.4m!)
        {
            // Main school building wing (East of Breezeway)
            brick.setColor({0.92f, 0.78f, 0.68f}, 1.0f);
            brick.setUVScale(0.32f);
            brick.bevelBoxMinMax({239.0f, 0.0f, -198.0f}, {290.0f, 8.2f, -188.0f}, 0.06f, false, 0.74f);
            // West Breezeway flanking brick pier wing
            brick.bevelBoxMinMax({218.5f, 0.0f, -198.0f}, {224.0f, 8.2f, -188.0f}, 0.06f, false, 0.74f);
            // Overhead 2nd-story classroom bridge spanning cleanly across the Covered Breezeway Tunnel!
            // Bottom at y = 4.40m -> 4.40m clear headroom for skating straight from Palm Crest Dr into the Schoolyard!
            brick.bevelBoxMinMax({224.0f, 4.40f, -198.0f}, {239.0f, 8.2f, -188.0f}, 0.06f, true, 0.80f);

            // Limestone roof parapet cornice & classroom windows
            conc.setColor({0.94f, 0.92f, 0.87f}, 1.0f);
            conc.setUVScale(0.32f);
            conc.bevelBoxMinMax({218.2f, 8.2f, -198.3f}, {290.3f, 8.85f, -187.7f}, 0.05f, true, 0.90f);
            facade::Style look;
            look.office = true;
            for (float wx = 228.0f; wx <= 284.0f; wx += 7.0f) {
                facade::window(B, cSch, {wx, 6.2f, -188.0f}, {1, 0, 0}, {0, 0, 1}, 4.4f, 2.0f, (unsigned)wx, look);
                facade::window(B, cSch, {wx, 6.2f, -198.0f}, {-1, 0, 0}, {0, 0, -1}, 4.4f, 2.0f, (unsigned)wx + 3u, look);
                if (wx >= 242.0f) facade::window(B, cSch, {wx, 3.15f, -188.0f}, {1, 0, 0}, {0, 0, 1}, 4.4f, 1.9f, (unsigned)wx + 1u, look);
            }
            facade::windows(B, cSch, {{290.0f, 1.2f, -193.0f}, {0, 0, -1}, {1, 0, 0}, 10.0f, 6.8f}, look, 9u);
            facade::roof(B, cSch, {268.0f, 8.85f, -193.0f}, {1, 0, 0}, {0, 0, 1}, 21.0f, 4.9f, {0.92f, 0.90f, 0.85f}, 7u);
            // Schoolyard banner & vibrant graffiti mural on West Breezeway inner wall!
            world_props::addSponsorBanner(B, cSch, {258.0f, 4.4f, -187.8f}, 0.0f, 8.0f, 1.8f, 1.8f, MAT_BANNER_1);
            auto& graf3 = B.get(cSch, MAT_GRAFFITI_3, false, LOD_OBSTACLE);
            graf3.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            graf3.quadUV({224.06f, 0.35f, -197.0f}, {224.06f, 0.35f, -189.0f},
                         {224.06f, 3.85f, -189.0f}, {224.06f, 3.85f, -197.0f},
                         {1, 0, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});

            // Solids for School building (keeping Breezeway X[224,239], y[0,4.4] 100% open to skate through!)
            ctx.addSolid({{239.0f, 0.0f, -198.0f}, {290.0f, 8.85f, -188.0f}, SURF_CONCRETE});
            ctx.addSolid({{218.5f, 0.0f, -198.0f}, {224.0f, 8.85f, -188.0f}, SURF_CONCRETE});
            ctx.addSolid({{224.0f, 4.40f, -198.0f}, {239.0f, 8.85f, -188.0f}, SURF_CONCRETE});

            // District 9 ReverbZone #1: Schoolyard Covered Breezeway Tunnel (0.88f crisp hallway echo!)
            ctx.addReverbZone({{223.5f, -0.5f, -198.8f}, {239.5f, 4.6f, -187.2f}}, 0.88f);

            // SecretSpot #7 (D9, districtIdx = 8): Inside the Echoing Schoolyard Breezeway!
            ctx.addSecretSpot({231.5f, 0.0f, -193.0f},
                              "SCHOOLYARD BREEZEWAY",
                              "Skate through the covered brick breezeway beneath Varnhaven School",
                              8, 5000);
        }

        // 2) Elevated Schoolyard Entry Terrace (y = 1.26m) + Iconic SCHOOLYARD 6-STAIR HANDRAIL & HUBBAS!
        {
            const float terH = 1.26f;
            plaza.setColor({0.95f, 0.94f, 0.90f}, 1.0f);
            plaza.setUVScale(0.32f);
            // Main School Terrace deck: X[242, 276], Z[-188, -181.5]
            plaza.bevelBoxMinMax({242.0f, 0.0f, -188.0f}, {276.0f, terH, -181.5f}, 0.035f, false, 0.76f);
            ctx.addSolid({{242.0f, 0.0f, -188.0f}, {276.0f, terH, -181.5f}, SURF_CONCRETE});
            // Smooth ADA Roll-Up Ramp on East side (X[276, 286], Z[-188, -184]) + West side (X[234, 242], Z[-185.5, -181.5])
            addBankX(ctx, 276.0f, 286.0f, -188.0f, -184.0f, terH, 0.0f, MAT_CONCRETE_PLAZA, {0.95f, 0.94f, 0.90f}, false);
            addBankX(ctx, 234.0f, 242.0f, -185.5f, -181.5f, 0.0f, terH, MAT_CONCRETE_PLAZA, {0.95f, 0.94f, 0.90f}, false);

            // Iconic 6-Stair Set descending South: X[249, 263], Z[-181.5, -178.98] (6 steps, rise=0.21m, run=0.42m)
            const float sx0 = 249.0f, sx1 = 263.0f, scx = 256.0f, sz0 = -181.5f;
            const int n6 = 6;
            const float r6 = terH / (float)n6; // 0.21m
            const float d6 = 0.42f;            // 2.52m run
            plaza.staircase({scx, terH, sz0}, {0.0f, 0.0f, 1.0f}, sx1 - sx0, n6, r6, d6, true, 0.0f);
            for (int i = 0; i < n6; i++) {
                float ty = terH - (i + 1) * r6;
                if (ty > 0.02f) {
                    ctx.addSolid({{sx0, 0.0f, sz0 + i * d6}, {sx1, ty, sz0 + (i + 1) * d6}, SURF_CONCRETE});
                }
            }
            // Twin 3-segment chained chrome Schoolyard 6-Stair Handrails!
            for (float rx : {252.8f, 259.2f}) {
                addChainedHandrail(ctx, {
                    {rx, terH + 0.68f, sz0 - 1.3f},
                    {rx, terH + 0.68f, sz0},
                    {rx, 0.68f,        sz0 + n6 * d6},
                    {rx, 0.68f,        sz0 + n6 * d6 + 1.1f}
                }, {terH, terH, 0.0f, 0.0f}, 0.042f, EDGE_RAIL);
            }
            // Twin Brick & Chrome-Coping Schoolyard Hubba Ledges flanking the 6-Stair!
            for (int side : {-1, 1}) {
                float hx0 = (side < 0) ? (sx0 - 1.25f) : (sx1 + 0.12f);
                float hx1 = (side < 0) ? (sx0 - 0.12f) : (sx1 + 1.25f);
                float hcx = 0.5f * (hx0 + hx1);
                float run = n6 * d6 + 0.35f;
                brick.bevelBoxMinMax({hx0, 0.0f, sz0 - 1.2f}, {hx1, terH + 0.36f, sz0}, 0.025f, false, 0.78f);
                brick.boxMinMax({hx0, 0.0f, sz0}, {hx1, 0.36f, sz0 + run}, false, 0.72f);
                brick.bank({hcx, 0.36f, sz0 + run}, {0.0f, 0.0f, -1.0f}, hx1 - hx0, run, terH, true, true);
                ctx.addSolid({{hx0, 0.0f, sz0 - 1.2f}, {hx1, terH + 0.36f, sz0}, SURF_CONCRETE});
                ctx.addHF(hx0, sz0, hx1, sz0 + run, HF_LINEAR_Z, terH + 0.36f, 0.36f, 0.0f, SURF_CONCRETE, false);
                float ex = (side < 0) ? (hx1 - 0.04f) : (hx0 + 0.04f);
                std::vector<Vec3> hp = {{ex, terH + 0.375f, sz0 - 1.2f}, {ex, terH + 0.375f, sz0}, {ex, 0.375f, sz0 + run}};
                chrom.cylinder(hp[0], hp[1], 0.020f, 8, true);
                chrom.cylinder(hp[1], hp[2], 0.020f, 8, true);
                ctx.addEdgeChain(hp, {0, 1, 0}, EDGE_HUBBA, false);
            }
            // Terrace coping edges along open West/East wings
            ctx.addEdge({{242.0f, terH + 0.015f, -181.5f}, {247.5f, terH + 0.015f, -181.5f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
            ctx.addEdge({{264.5f, terH + 0.015f, -181.5f}, {276.0f, terH + 0.015f, -181.5f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});

            // GapZone #5 (D9): SCHOOLYARD 6-STAIR (900 pts)
            ctx.addGap({{sx0 + 0.2f, 0.25f, sz0 + 0.1f}, {sx1 - 0.2f, 4.8f, sz0 + n6 * d6 + 0.2f},
                        "SCHOOLYARD 6-STAIR", 900});
        }

        // 3) Painted Schoolyard Basketball Court (X[260, 290], Z[-175, -158]) + Twin Hoops + Brick Bleachers!
        {
            const float cx0 = 260.0f, cx1 = 290.0f, cz0 = -175.0f, cz1 = -158.0f;
            const float cmx = 0.5f * (cx0 + cx1), cmz = 0.5f * (cz0 + cz1);
            const float cy  = 0.014f;

            // Deep coastal slate-teal basketball court asphalt surface
            asph.setColor({0.46f, 0.64f, 0.72f}, 1.0f);
            asph.setUVScale(0.14f);
            asph.bevelBoxMinMax({cx0, -0.02f, cz0}, {cx1, cy, cz1}, 0.01f, false, 0.92f);
            ctx.addHF(cx0, cz0, cx1, cz1, HF_LINEAR_X, cy, cy, 0.0f, SURF_ASPHALT, false);

            // Crisp white painted basketball court perimeter, half-court line, center circle & twin keys!
            paint.setColor({0.96f, 0.96f, 0.94f}, 1.0f);
            const float ly = cy + 0.008f;
            auto drawLine = [&](float a0, float b0, float a1, float b1, float t = 0.065f) {
                if (std::fabs(a1 - a0) > std::fabs(b1 - b0)) {
                    paint.quad({a0, ly, b0 - t}, {a0, ly, b0 + t}, {a1, ly, b1 + t}, {a1, ly, b1 - t}, {0, 1, 0});
                } else {
                    paint.quad({a0 - t, ly, b0}, {a0 + t, ly, b0}, {a1 + t, ly, b1}, {a1 - t, ly, b1}, {0, 1, 0});
                }
            };
            // Court outer boundary + half-court divider
            drawLine(cx0 + 1.0f, cz0 + 0.8f, cx1 - 1.0f, cz0 + 0.8f);
            drawLine(cx0 + 1.0f, cz1 - 0.8f, cx1 - 1.0f, cz1 - 0.8f);
            drawLine(cx0 + 1.0f, cz0 + 0.8f, cx0 + 1.0f, cz1 - 0.8f);
            drawLine(cx1 - 1.0f, cz0 + 0.8f, cx1 - 1.0f, cz1 - 0.8f);
            drawLine(cmx,        cz0 + 0.8f, cmx,        cz1 - 0.8f);
            // West & East Free-Throw Keys
            drawLine(cx0 + 1.0f, cmz - 2.4f, cx0 + 6.4f, cmz - 2.4f);
            drawLine(cx0 + 1.0f, cmz + 2.4f, cx0 + 6.4f, cmz + 2.4f);
            drawLine(cx0 + 6.4f, cmz - 2.4f, cx0 + 6.4f, cmz + 2.4f);
            drawLine(cx1 - 6.4f, cmz - 2.4f, cx1 - 1.0f, cmz - 2.4f);
            drawLine(cx1 - 6.4f, cmz + 2.4f, cx1 - 1.0f, cmz + 2.4f);
            drawLine(cx1 - 6.4f, cmz - 2.4f, cx1 - 6.4f, cmz + 2.4f);
            // Center jump circle (16-segment painted ring!)
            for (int k = 0; k < 16; k++) {
                float a0 = (k / 16.0f) * TAU, a1 = ((k + 1) / 16.0f) * TAU;
                float rIn = 1.95f, rOut = 2.09f;
                paint.quad({cmx + std::cos(a0) * rIn,  ly, cmz + std::sin(a0) * rIn},
                           {cmx + std::cos(a0) * rOut, ly, cmz + std::sin(a0) * rOut},
                           {cmx + std::cos(a1) * rOut, ly, cmz + std::sin(a1) * rOut},
                           {cmx + std::cos(a1) * rIn,  ly, cmz + std::sin(a1) * rIn}, {0, 1, 0});
            }

            // Twin Basketball Hoops at West & East baselines!
            addBasketballHoop(ctx, {cx0 + 0.6f, cy, cmz}, 0.0f);
            addBasketballHoop(ctx, {cx1 - 0.6f, cy, cmz}, PI);

            // Classic Schoolyard Bleachers framing the North touchline of the Basketball Court (facing South +Z!)
            world_props::addBleachers(B, W, cSch, {278.0f, 0.0f, -177.2f}, 0.0f, 13.0f, 4, true);
        }

        // 4) Schoolyard Street-Tech Courtyard (X[220, 256], Z[-176, -158]):
        //    2-Tier Manual Pads, 3 Wooden Picnic Tables, Flatbar Rail, Pole Jam & Bike Rack!
        {
            // 2-Tier Schoolyard Manual Pad Combo (y = 0.34m & y = 0.64m w/ chrome coping!)
            ctx.addCopingLedge(224.0f, -172.5f, 232.0f, -169.5f, 0.0f, 0.34f, MAT_CONCRETE_PLAZA, true, EDGE_LEDGE);
            ctx.addCopingLedge(232.0f, -172.5f, 239.0f, -169.5f, 0.0f, 0.64f, MAT_CURB_YELLOW,    true, EDGE_LEDGE);

            // Schoolyard Flatbar Rail running parallel to the Manual Pads
            addChainedHandrail(ctx, {{225.5f, 0.48f, -164.0f}, {235.5f, 0.48f, -164.0f}}, {0.0f, 0.0f}, 0.042f, EDGE_RAIL);

            // 3 Classic Wooden Schoolyard Picnic Tables (all 4 top/seat edges grindable!)
            addSchoolPicnicTable(ctx, {245.5f, 0.0f, -172.0f}, 0.0f);
            addSchoolPicnicTable(ctx, {245.5f, 0.0f, -166.0f}, 0.0f);
            addSchoolPicnicTable(ctx, {245.5f, 0.0f, -160.2f}, 0.0f);

            // Schoolyard Pole Jam, Bike Rack & Trash Bins
            world_props::addPoleJam(ctx, {237.8f, 0.0f, -164.0f}, 0.08f, 1.04f);
            world_props::addBikeRack(ctx, {222.5f, 0.0f, -182.5f}, PI * 0.5f);
            world_props::addBikeRack(ctx, {222.5f, 0.0f, -177.5f}, PI * 0.5f);
            world_props::addTrashBin(ctx, {240.5f, 0.0f, -180.5f}, 0.0f);
            world_props::addTrashBin(ctx, {261.0f, 0.0f, -178.5f}, 0.0f);

            // Chain-Link Schoolyard Fence along South & East boundaries (leaving wide skateable entrances!)
            world_props::addChainLinkFence(B, W, cSch, {218.5f, 0.0f, -155.8f}, {244.0f, 0.0f, -155.8f}, 2.5f, true);
            world_props::addChainLinkFence(B, W, cSch, {262.0f, 0.0f, -155.8f}, {296.0f, 0.0f, -155.8f}, 2.5f, true);
            world_props::addChainLinkFence(B, W, cSch, {296.0f, 0.0f, -184.0f}, {296.0f, 0.0f, -155.8f}, 2.5f, true);

            // District 9 Floodlight #4: Schoolyard Basketball & 6-Stair Plaza!
            addExactFloodlight(ctx, {258.5f, 0.0f, -157.5f}, {274.0f, 11.0f, -168.0f}, -0.65f, 11.2f);
        }
    }
}

} // namespace

void buildDamAndSuburbs(WorldBuildContext& ctx) {
    buildDistrict7VarnhavenDam(ctx);
    buildDistrict9SunsetSuburbs(ctx);
}
