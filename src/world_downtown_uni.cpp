// Port Carverton Districts 1 & 2 Open-World Builder:
//   - District 1: Downtown Carverton Plaza & Civic Center  (X[-86, -2], Z[-52, +76])
//   - District 2: University District & Concrete Spillway  (X[-86, +82], Z[-146, -64])
//
// Builds watertight macro terrain/architecture (LOD_MACRO), skate obstacles & chained
// rails/hubbas/coping (LOD_OBSTACLE), and streetscape details (LOD_DETAIL) routed into
// the 16-cell spatial grid via spatialCell(x, z).
#include "world_internal.h"
#include "world_props.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace {

constexpr float PLAZA_UV = 0.18f;

// Helper: emit a single sloped bank + matching linear HeightField along +/-X or +/-Z.
void addBankX(WorldBuildContext& ctx,
              float x0, float x1, float z0, float z1,
              float yAtX0, float yAtX1,
              MatId mat, const Vec3& tint = {1.0f, 1.0f, 1.0f},
              bool backWall = false, SurfaceType surf = SURF_CONCRETE,
              BatchLod lod = LOD_OBSTACLE) {
    float cx = 0.5f * (x0 + x1);
    float cz = 0.5f * (z0 + z1);
    float w  = z1 - z0;
    float run = x1 - x0;
    auto& mb = ctx.batcher.getAt(cx, cz, mat, true, lod);
    mb.setColor(tint, 1.0f);
    mb.setUVScale(0.36f);
    if (yAtX1 >= yAtX0) {
        mb.bank({x0, yAtX0, cz}, {1.0f, 0.0f, 0.0f}, w, run, yAtX1 - yAtX0, true, backWall);
        if (yAtX0 > 0.01f) {
            mb.boxMinMax({x0, 0.0f, z0}, {x1, yAtX0, z1}, false, 0.72f);
        }
    } else {
        mb.bank({x1, yAtX1, cz}, {-1.0f, 0.0f, 0.0f}, w, run, yAtX0 - yAtX1, true, backWall);
        if (yAtX1 > 0.01f) {
            mb.boxMinMax({x0, 0.0f, z0}, {x1, yAtX1, z1}, false, 0.72f);
        }
    }
    ctx.addHF(x0, z0, x1, z1, HF_LINEAR_X, yAtX0, yAtX1, 0.0f, surf, false);
}

void addBankZ(WorldBuildContext& ctx,
              float x0, float x1, float z0, float z1,
              float yAtZ0, float yAtZ1,
              MatId mat, const Vec3& tint = {1.0f, 1.0f, 1.0f},
              bool backWall = false, SurfaceType surf = SURF_CONCRETE,
              BatchLod lod = LOD_OBSTACLE) {
    float cx = 0.5f * (x0 + x1);
    float cz = 0.5f * (z0 + z1);
    float w  = x1 - x0;
    float run = z1 - z0;
    auto& mb = ctx.batcher.getAt(cx, cz, mat, true, lod);
    mb.setColor(tint, 1.0f);
    mb.setUVScale(0.36f);
    if (yAtZ1 >= yAtZ0) {
        mb.bank({cx, yAtZ0, z0}, {0.0f, 0.0f, 1.0f}, w, run, yAtZ1 - yAtZ0, true, backWall);
        if (yAtZ0 > 0.01f) {
            mb.boxMinMax({x0, 0.0f, z0}, {x1, yAtZ0, z1}, false, 0.72f);
        }
    } else {
        mb.bank({cx, yAtZ1, z1}, {0.0f, 0.0f, -1.0f}, w, run, yAtZ0 - yAtZ1, true, backWall);
        if (yAtZ1 > 0.01f) {
            mb.boxMinMax({x0, 0.0f, z0}, {x1, yAtZ1, z1}, false, 0.72f);
        }
    }
    ctx.addHF(x0, z0, x1, z1, HF_LINEAR_Z, yAtZ0, yAtZ1, 0.0f, surf, false);
}

// Helper: emit cell-partitioned Nano Banana travertine marble paving slabs (y = 0.012m, zero z-fighting).
void addMarblePlazaPatch(WorldBuildContext& ctx, float x0, float z0, float x1, float z1,
                         const Vec3& tint = {0.98f, 0.96f, 0.92f}, float uvScale = 0.24f) {
    const float chunk = 24.0f;
    const float y = 0.012f;
    for (float x = x0; x < x1 - 0.05f; x += chunk) {
        float xn = std::min(x + chunk, x1);
        for (float z = z0; z < z1 - 0.05f; z += chunk) {
            float zn = std::min(z + chunk, z1);
            auto& mb = ctx.batcher.getAt(0.5f * (x + xn), 0.5f * (z + zn),
                                         MAT_MARBLE_PLAZA, false, LOD_MACRO);
            mb.setColor(tint, 1.0f);
            mb.setUVScale(uvScale);
            mb.quadUV({x, y, z}, {x, y, zn}, {xn, y, zn}, {xn, y, z}, {0, 1, 0},
                      {x * uvScale, -z * uvScale}, {x * uvScale, -zn * uvScale},
                      {xn * uvScale, -zn * uvScale}, {xn * uvScale, -z * uvScale});
        }
    }
}

// Helper: emit a smooth curved horizontal granite/marble skate ledge with twin chrome coping & chained EDGE_LEDGE.
void addCurvedGraniteLedge(WorldBuildContext& ctx, const std::vector<Vec3>& centerPts,
                           float baseY, float topY, float halfWidth = 0.52f) {
    const int n = (int)centerPts.size();
    if (n < 2) return;
    Vec3 mid = centerPts[n / 2];
    int cell = spatialCell(mid.x, mid.z);
    auto& stone = ctx.batcher.get(cell, MAT_MARBLE_PLAZA, true, LOD_OBSTACLE);
    auto& chrom = ctx.batcher.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);
    stone.setColor({0.95f, 0.93f, 0.88f}, 1.0f);
    stone.setUVScale(0.42f);
    chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
    chrom.setUVScale(1.0f);

    std::vector<Vec3> innerPts(n), outerPts(n);
    for (int i = 0; i < n; i++) {
        Vec3 d = (i == 0) ? (centerPts[1] - centerPts[0])
               : (i == n - 1) ? (centerPts[n - 1] - centerPts[n - 2])
               : (centerPts[i + 1] - centerPts[i - 1]);
        Vec3 fwdH = Vec3(d.x, 0.0f, d.z).normalized();
        Vec3 rgtH(-fwdH.z, 0.0f, fwdH.x);
        innerPts[i] = {centerPts[i].x + rgtH.x * halfWidth, topY, centerPts[i].z + rgtH.z * halfWidth};
        outerPts[i] = {centerPts[i].x - rgtH.x * halfWidth, topY, centerPts[i].z - rgtH.z * halfWidth};
    }

    for (int i = 0; i < n - 1; i++) {
        Vec3 a0 = innerPts[i], a1 = innerPts[i + 1];
        Vec3 b0 = outerPts[i], b1 = outerPts[i + 1];
        Vec3 a0B(a0.x, baseY, a0.z), a1B(a1.x, baseY, a1.z);
        Vec3 b0B(b0.x, baseY, b0.z), b1B(b1.x, baseY, b1.z);

        stone.quad(a0, a1, b1, b0, {0, 1, 0});
        Vec3 inN = Vec3(a1.z - a0.z, 0.0f, -(a1.x - a0.x)).normalized();
        stone.quad(a0B, a1B, a1, a0, inN, -1.0f, topY - baseY, 0.72f, 0.72f, 0.96f, 0.96f);
        stone.quad(b1B, b0B, b0, b1, -inN, -1.0f, topY - baseY, 0.72f, 0.72f, 0.96f, 0.96f);

        chrom.cylinder(a0 + Vec3(0, 0.012f, 0), a1 + Vec3(0, 0.012f, 0), 0.022f, 8, true);
        chrom.cylinder(b0 + Vec3(0, 0.012f, 0), b1 + Vec3(0, 0.012f, 0), 0.022f, 8, true);

        Vec3 mn = Vec3::vmin(Vec3::vmin(a0B, a1B), Vec3::vmin(b0B, b1B));
        Vec3 mx = Vec3::vmax(Vec3::vmax(a0, a1), Vec3::vmax(b0, b1));
        ctx.addSolid({{mn.x, baseY, mn.z}, {mx.x, topY, mx.z}, SURF_CONCRETE});
    }
    // Clean end caps
    Vec3 d0 = (centerPts[1] - centerPts[0]).normalized();
    Vec3 d1 = (centerPts[n - 1] - centerPts[n - 2]).normalized();
    stone.quad({innerPts.front().x, baseY, innerPts.front().z},
               {outerPts.front().x, baseY, outerPts.front().z},
               outerPts.front(), innerPts.front(), -d0);
    stone.quad({outerPts.back().x, baseY, outerPts.back().z},
               {innerPts.back().x, baseY, innerPts.back().z},
               innerPts.back(), outerPts.back(), d1);

    for (auto& p : innerPts) p.y += 0.016f;
    for (auto& p : outerPts) p.y += 0.016f;
    ctx.addEdgeChain(innerPts, {0, 1, 0}, EDGE_LEDGE, false);
    ctx.addEdgeChain(outerPts, {0, 1, 0}, EDGE_LEDGE, false);
}

// Helper: emit an iconic collegiate terracotta-brick & limestone University Portal Archway (wide skate span!).
void addBrickCampusArch(WorldBuildContext& ctx, float cx, float cz, float baseY,
                        float clearSpanX = 7.2f, float archClearH = 4.2f, float depthZ = 1.45f) {
    int cell = spatialCell(cx, cz);
    auto& brick  = ctx.batcher.get(cell, MAT_BRICK, true, LOD_MACRO);
    auto& marble = ctx.batcher.get(cell, MAT_MARBLE_PLAZA, true, LOD_MACRO);
    auto& steel  = ctx.batcher.get(cell, MAT_METAL_STEEL, true, LOD_OBSTACLE);

    const float pierW = 1.15f;
    const float halfSpan = clearSpanX * 0.5f;
    const float halfD = depthZ * 0.5f;
    const float totalH = archClearH + 1.55f;

    brick.setColor({0.95f, 0.87f, 0.82f}, 1.0f);
    brick.setUVScale(0.34f);
    marble.setColor({0.95f, 0.92f, 0.86f}, 1.0f);
    marble.setUVScale(0.36f);
    steel.setColor({0.24f, 0.28f, 0.34f}, 1.0f);

    // Twin brick piers + limestone plinth bases + impost capitals
    for (float s : {-1.0f, 1.0f}) {
        float px0 = cx + s * (halfSpan + (s < 0.0f ? pierW : 0.0f));
        float px1 = cx + s * (halfSpan + (s < 0.0f ? 0.0f : pierW));
        marble.bevelBoxMinMax({px0 - 0.12f, baseY, cz - halfD - 0.12f},
                              {px1 + 0.12f, baseY + 0.85f, cz + halfD + 0.12f}, 0.04f, false, 0.72f);
        brick.bevelBoxMinMax({px0, baseY + 0.85f, cz - halfD},
                             {px1, baseY + totalH, cz + halfD}, 0.05f, false, 0.78f);
        marble.bevelBoxMinMax({px0 - 0.10f, baseY + archClearH - 0.85f, cz - halfD - 0.10f},
                              {px1 + 0.10f, baseY + archClearH - 0.58f, cz + halfD + 0.10f}, 0.03f, false, 0.88f);
        ctx.addSolid({{px0 - 0.12f, baseY, cz - halfD - 0.12f},
                      {px1 + 0.12f, baseY + totalH, cz + halfD + 0.12f}, SURF_CONCRETE});
    }

    // Stepped elliptical voussoir arch lintel & crowning limestone entablature (high mn.y -> skaters fly under!)
    const float lintelY0 = baseY + archClearH;
    const float lintelY1 = baseY + totalH;
    brick.bevelBoxMinMax({cx - halfSpan - pierW, lintelY0, cz - halfD},
                         {cx + halfSpan + pierW, lintelY1, cz + halfD}, 0.05f, true, 0.82f);
    marble.bevelBoxMinMax({cx - halfSpan - pierW - 0.22f, lintelY1, cz - halfD - 0.22f},
                          {cx + halfSpan + pierW + 0.22f, lintelY1 + 0.42f, cz + halfD + 0.22f}, 0.05f, true, 0.90f);
    // Decorative keystone & curved corner haunches framing the arch opening
    marble.bevelBox({cx, lintelY0 + 0.20f, cz}, {0.36f, 0.42f, halfD + 0.12f}, 0.03f, true, 0.92f);
    for (float s : {-1.0f, 1.0f}) {
        brick.bevelBox({cx + s * (halfSpan - 0.42f), lintelY0 - 0.26f, cz},
                       {0.44f, 0.28f, halfD * 0.94f}, 0.04f, true, 0.80f);
        steel.cylinder({cx + s * (halfSpan + pierW * 0.5f), lintelY1 + 0.42f, cz},
                       {cx + s * (halfSpan + pierW * 0.5f), lintelY1 + 1.05f, cz}, 0.08f, 8, true);
    }
    ctx.addSolid({{cx - halfSpan - pierW, lintelY0, cz - halfD},
                  {cx + halfSpan + pierW, lintelY1 + 0.45f, cz + halfD}, SURF_CONCRETE});
}

// Helper: emit a warm terracotta brick University Hall with limestone base, cornice & glass bays.
void addCampusHall(WorldBuildContext& ctx,
                   float x0, float z0, float x1, float z1,
                   float baseY, float height, bool frontSouth, bool frontEast) {
    float cx = 0.5f * (x0 + x1), cz = 0.5f * (z0 + z1);
    float wx = x1 - x0, wz = z1 - z0;
    int cell = spatialCell(cx, cz);

    auto& brick  = ctx.batcher.get(cell, MAT_BRICK, true, LOD_MACRO);
    auto& marble = ctx.batcher.get(cell, MAT_MARBLE_PLAZA, true, LOD_MACRO);
    auto& glass  = ctx.batcher.get(cell, MAT_GLASS_TOWER, false, LOD_MACRO);
    auto& steel  = ctx.batcher.get(cell, MAT_METAL_STEEL, true, LOD_MACRO);

    // Limestone foundation plinth
    float plinthH = 1.45f;
    marble.setColor({0.93f, 0.90f, 0.84f}, 1.0f);
    marble.setUVScale(0.32f);
    marble.bevelBoxMinMax({x0 - 0.15f, baseY, z0 - 0.15f}, {x1 + 0.15f, baseY + plinthH, z1 + 0.15f},
                          0.05f, false, 0.72f);

    // Main warm brick facade volume
    brick.setColor({0.95f, 0.88f, 0.84f}, 1.0f);
    brick.setUVScale(0.30f);
    brick.bevelBoxMinMax({x0, baseY + plinthH, z0}, {x1, baseY + height, z1}, 0.08f, false, 0.76f);

    // Upper limestone belt course & crowning parapet cornice
    marble.boxMinMax({x0 - 0.12f, baseY + height * 0.52f, z0 - 0.12f},
                     {x1 + 0.12f, baseY + height * 0.52f + 0.34f, z1 + 0.12f}, false, 0.86f);
    marble.bevelBoxMinMax({x0 - 0.28f, baseY + height, z0 - 0.28f},
                          {x1 + 0.28f, baseY + height + 0.65f, z1 + 0.28f}, 0.06f, false, 0.88f);

    // Subtle dark-copper hipped attic roof cap
    steel.setColor({0.28f, 0.36f, 0.38f}, 1.0f);
    steel.setUVScale(0.35f);
    steel.bevelBoxMinMax({x0 + 0.6f, baseY + height + 0.65f, z0 + 0.6f},
                         {x1 - 0.6f, baseY + height + 1.85f, z1 - 0.6f}, 0.25f, false, 0.88f);

    // Tall collegiate glass window bays along the visible quad-facing facades
    glass.setColor({0.46f, 0.62f, 0.76f}, 1.0f);
    glass.setUVScale(0.24f);
    int stories = std::max(2, (int)std::round((height - plinthH - 1.2f) / 3.6f));
    if (frontSouth) {
        int cols = std::max(3, (int)std::round(wx / 3.4f));
        for (int c = 0; c < cols; c++) {
            float fx = lerpf(x0 + 1.8f, x1 - 1.8f, (cols > 1) ? c / (float)(cols - 1) : 0.5f);
            for (int s = 0; s < stories; s++) {
                float fy = baseY + plinthH + 1.4f + s * ((height - plinthH - 1.6f) / (float)stories);
                glass.box({fx, fy, z1 + 0.04f}, {0.72f, 1.05f, 0.05f}, false, 0.90f);
                marble.box({fx, fy - 1.12f, z1 + 0.10f}, {0.86f, 0.09f, 0.12f}, false, 0.86f);
            }
        }
    }
    if (frontEast) {
        int cols = std::max(3, (int)std::round(wz / 3.6f));
        for (int c = 0; c < cols; c++) {
            float fz = lerpf(z0 + 2.0f, z1 - 2.0f, (cols > 1) ? c / (float)(cols - 1) : 0.5f);
            for (int s = 0; s < stories; s++) {
                float fy = baseY + plinthH + 1.4f + s * ((height - plinthH - 1.6f) / (float)stories);
                glass.box({x1 + 0.04f, fy, fz}, {0.05f, 1.05f, 0.72f}, false, 0.90f);
                marble.box({x1 + 0.10f, fy - 1.12f, fz}, {0.12f, 0.09f, 0.86f}, false, 0.86f);
            }
        }
    }

    ctx.addSolid({{x0 - 0.15f, baseY, z0 - 0.15f}, {x1 + 0.15f, baseY + height + 1.8f, z1 + 0.15f}, SURF_CONCRETE});
}

// Helper: emit a coastal Downtown glass skyscraper rising out of a travertine marble podium.
void addGlassSkyscraperPodium(WorldBuildContext& ctx,
                              float x0, float z0, float x1, float z1,
                              float podiumH, float towerH,
                              const Vec3& glassTint) {
    float cx = 0.5f * (x0 + x1), cz = 0.5f * (z0 + z1);
    float hx = 0.5f * (x1 - x0), hz = 0.5f * (z1 - z0);
    int cell = spatialCell(cx, cz);

    auto& marble = ctx.batcher.get(cell, MAT_MARBLE_PLAZA, true, LOD_MACRO);
    auto& conc   = ctx.batcher.get(cell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
    auto& glass  = ctx.batcher.get(cell, MAT_GLASS_TOWER, true, LOD_MACRO);
    auto& steel  = ctx.batcher.get(cell, MAT_METAL_STEEL, true, LOD_MACRO);

    // Architectural travertine marble podium base
    marble.setColor({0.95f, 0.93f, 0.89f}, 1.0f);
    marble.setUVScale(0.28f);
    marble.bevelBoxMinMax({x0, 0.0f, z0}, {x1, podiumH, z1}, 0.08f, false, 0.74f);
    conc.setColor({0.84f, 0.83f, 0.80f}, 1.0f);
    conc.setUVScale(0.26f);
    conc.boxMinMax({x0 - 0.18f, podiumH, z0 - 0.18f}, {x1 + 0.18f, podiumH + 0.45f, z1 + 0.18f}, false, 0.88f);

    // Reflective glass curtain-wall office tower shaft
    float shaftY0 = podiumH + 0.45f;
    float shx = hx * 0.86f, shz = hz * 0.88f;
    glass.setColor(glassTint, 1.0f);
    glass.setUVScale(0.16f);
    glass.box({cx, shaftY0 + towerH * 0.5f, cz}, {shx, towerH * 0.5f, shz}, false, 0.88f);

    // Corner concrete piers & spandrel belt bands
    for (float sx : {-1.0f, 1.0f}) {
        for (float sz : {-1.0f, 1.0f}) {
            conc.box({cx + sx * (shx - 0.25f), shaftY0 + towerH * 0.5f, cz + sz * (shz - 0.25f)},
                     {0.42f, towerH * 0.5f + 0.2f, 0.42f}, false, 0.84f);
        }
    }
    conc.box({cx, shaftY0 + towerH * 0.50f, cz}, {shx + 0.16f, 0.36f, shz + 0.16f}, false, 0.88f);
    conc.box({cx, shaftY0 + towerH + 0.35f, cz}, {shx + 0.22f, 0.35f, shz + 0.22f}, false, 0.90f);

    // Rooftop mechanical crown
    steel.setColor({0.58f, 0.64f, 0.70f}, 1.0f);
    steel.bevelBox({cx, shaftY0 + towerH + 1.8f, cz}, {shx * 0.46f, 1.1f, shz * 0.46f}, 0.12f, false, 0.86f);

    ctx.addSolid({{x0, 0.0f, z0}, {x1, shaftY0 + towerH + 2.0f, z1}, SURF_CONCRETE});
}

// Helper: emit a chained multi-segment chrome handrail with stanchions & linked EDGE_RAILs.
void addChainedHandrail(WorldBuildContext& ctx,
                        const std::vector<Vec3>& pts,
                        const std::vector<float>& footYs,
                        float radius = 0.042f,
                        EdgeType edgeType = EDGE_RAIL) {
    if (pts.size() < 2 || pts.size() != footYs.size()) return;
    Vec3 mid = (pts.front() + pts.back()) * 0.5f;
    auto& chrom = ctx.batcher.getAt(mid.x, mid.z, MAT_METAL_CHROME, true, LOD_OBSTACLE);
    chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
    chrom.setUVScale(1.0f);

    const size_t segCount = pts.size() - 1;
    for (size_t i = 0; i < segCount; i++) {
        float segLen = (pts[i + 1] - pts[i]).len();
        int midPosts = (segLen > 3.2f) ? 1 : 0;
        bool postA = (i == 0);
        bool postB = true;
        chrom.tubeRail(pts[i], pts[i + 1], radius, footYs[i], footYs[i + 1],
                       midPosts, 10, postA, postB);
    }

    std::vector<Vec3> edgePts;
    edgePts.reserve(pts.size());
    for (const auto& p : pts) edgePts.push_back(p + Vec3(0.0f, 0.015f, 0.0f));
    ctx.addEdgeChain(edgePts, {0.0f, 1.0f, 0.0f}, edgeType, false);
}

// True when a plaza rectangle (plus margin) is flat, empty ground: no solids, heightfields,
// grind edges or gap zones reach into it. Used to drop lot dressing between existing lines.
bool lotAreaFree(const WorldBuildContext& ctx, float x0, float z0, float x1, float z1, float margin) {
    x0 -= margin; z0 -= margin; x1 += margin; z1 += margin;
    auto hit = [&](float ax0, float az0, float ax1, float az1) {
        return ax0 < x1 && ax1 > x0 && az0 < z1 && az1 > z0;
    };
    if (hit(WorldLayout::AMPHI_CUT_X0, WorldLayout::AMPHI_CUT_Z0, WorldLayout::AMPHI_CUT_X1, WorldLayout::AMPHI_CUT_Z1))
        return false;
    for (const auto& sb : ctx.world.solids())
        if (sb.mn.y < 4.0f && sb.mx.y > 0.03f && hit(sb.mn.x, sb.mn.z, sb.mx.x, sb.mx.z)) return false;
    for (const auto& hf : ctx.fields)
        if (hit(hf.x0, hf.z0, hf.x1, hf.z1)) return false;
    for (const auto& e : ctx.world.edges())
        if (std::min(e.a.y, e.b.y) < 4.0f &&
            hit(std::min(e.a.x, e.b.x), std::min(e.a.z, e.b.z), std::max(e.a.x, e.b.x), std::max(e.a.z, e.b.z)))
            return false;
    for (const auto& g : ctx.world.gaps())
        if (g.mn.y < 4.0f && hit(g.mn.x, g.mn.z, g.mx.x, g.mx.z)) return false;
    return true;
}

// Lot dressing for an existing plaza: brick paving bands across the paving and lawn planters with
// trees in the open patches between the existing obstacle lines. `keepClear` (x, z, radius) stays empty.
void dressPlazaLot(WorldBuildContext& ctx, float x0, float z0, float x1, float z1,
                   std::initializer_list<float> bandZs, std::initializer_list<float> bandXs,
                   const Vec3& keepClear, unsigned seed, int maxPlanters) {
    using namespace WorldLayout;
    const Vec3 brickTint{0.92f, 0.62f, 0.52f};
    auto band = [&](float bx0, float bz0, float bx1, float bz1) {
        // Split around the sunken amphitheater so no band floats over the pit
        const float step = 2.0f;
        const bool alongX = (bx1 - bx0) >= (bz1 - bz0);
        float a0 = alongX ? bx0 : bz0, a1 = alongX ? bx1 : bz1, run = a0;
        auto inPit = [&](float a) {
            float px0 = alongX ? a : bx0, px1 = alongX ? a + step : bx1;
            float pz0 = alongX ? bz0 : a, pz1 = alongX ? bz1 : a + step;
            return px0 < AMPHI_CUT_X1 + 0.6f && px1 > AMPHI_CUT_X0 - 0.6f &&
                   pz0 < AMPHI_CUT_Z1 + 0.6f && pz1 > AMPHI_CUT_Z0 - 0.6f;
        };
        auto flush = [&](float a, float b) {
            if (b - a < 0.5f) return;
            if (alongX) world_lot::paveRect(ctx, a, bz0, b, bz1, 0.035f, MAT_BRICK, brickTint, 0.42f);
            else        world_lot::paveRect(ctx, bx0, a, bx1, b, 0.035f, MAT_BRICK, brickTint, 0.42f);
        };
        for (float a = a0; a < a1; a += step) {
            if (inPit(a)) { flush(run, a); run = a + step; }
        }
        flush(run, a1);
    };
    for (float z : bandZs) band(x0 + 2.2f, z - 0.8f, x1 - 1.5f, z + 0.8f);
    for (float x : bandXs) band(x - 0.8f, z0 + 0.2f, x + 0.8f, z1 - 0.2f);

    LotRng rng{seed};
    int placed = 0;
    for (float z = z0 + 6.0f; z < z1 - 8.0f && placed < maxPlanters; z += 8.0f) {
        for (float x = x0 + 8.0f; x < x1 - 12.0f && placed < maxPlanters; x += 9.0f) {
            const bool alongX = rng.f() < 0.6f;
            const float w = alongX ? 6.5f : 3.2f, d = alongX ? 3.2f : 6.5f;
            const float px = x + rng.r(-2.0f, 2.0f), pz = z + rng.r(-2.0f, 2.0f);
            if (std::hypot(px + 0.5f * w - keepClear.x, pz + 0.5f * d - keepClear.y) < keepClear.z) continue;
            if (!lotAreaFree(ctx, px, pz, px + w, pz + d, 2.4f)) continue;
            world_lot::addLawnPlanter(ctx, px, pz, px + w, pz + d, 0.0f, 0.45f, 2, rng);
            placed++;
        }
    }
}

// ============================================================================
// DISTRICT 1: DOWNTOWN CARVERTON PLAZA & CIVIC CENTER (X[-86, -2], Z[-52, +76])
// ============================================================================

void buildDistrict1Downtown(WorldBuildContext& ctx) {
    World& world = ctx.world;
    ParkBatcher& batcher = ctx.batcher;

    // ------------------------------------------------------------------------
    // 1.0 CIVIC PLAZA NANO BANANA TRAVERTINE MARBLE SLAB PAVING (MAT_MARBLE_PLAZA)
    //     Replaces flat concrete desert with sunlit warm California marble tiles
    //     + dark granite architectural inlay strips (skipping recessed AMPHI_CUT!)
    // ------------------------------------------------------------------------
    {
        addMarblePlazaPatch(ctx, -83.8f, -51.8f,  -3.5f,  31.8f, {0.98f, 0.96f, 0.92f}, 0.24f);
        addMarblePlazaPatch(ctx, -47.8f,  31.8f,  -3.5f,  66.4f, {0.97f, 0.95f, 0.91f}, 0.24f);
        addMarblePlazaPatch(ctx, -83.8f,  64.2f, -47.8f,  75.8f, {0.97f, 0.95f, 0.91f}, 0.24f);

        // Subtle architectural dark-granite plaza accent bands guiding sightlines from Spawn -> Fountain -> 12-Stair!
        auto emitInlay = [&](float x0, float z0, float x1, float z1) {
            auto& g = batcher.getAt(0.5f * (x0 + x1), 0.5f * (z0 + z1), MAT_ARCH_CONCRETE, false, LOD_MACRO);
            g.setColor({0.74f, 0.72f, 0.68f}, 1.0f);
            g.setUVScale(0.32f);
            g.quad({x0, 0.015f, z0}, {x0, 0.015f, z1}, {x1, 0.015f, z1}, {x1, 0.015f, z0}, {0, 1, 0});
        };
        emitInlay(-44.0f,  2.5f, -22.0f,  3.2f);
        emitInlay(-44.0f, 20.8f, -22.0f, 21.5f);
        emitInlay(-46.5f, -12.0f, -45.8f, 31.5f);
        emitInlay(-21.2f, -12.0f, -20.5f, 31.5f);
    }

    // ------------------------------------------------------------------------
    // 1A. MULTI-TIER MARBLE CIVIC TERRACE, ICONIC 12-STAIR, 5-SEG KINKED RAIL,
    //     TWIN WAXED HUBBAS & CIVIC EURO-GAP
    // ------------------------------------------------------------------------
    {
        const float px0 = World::PLAT_X0;   // -44.0
        const float px1 = World::PLAT_X1;   // -16.0
        const float pz0 = World::PLAT_Z0;   // -34.0
        const float pz1 = World::PLAT_Z1;   // -18.0
        const float ph  = World::PLAT_H;    //  2.16

        const float sx0 = World::STAIR_X0;  // -36.0
        const float sx1 = World::STAIR_X1;  // -24.0
        const float sz0 = World::STAIR_Z0;  // -18.0
        const float sD  = World::STAIR_D;   //  5.52 (12 * 0.46)
        const float scx = 0.5f * (sx0 + sx1); // -30.0

        int cCiv = spatialCell(scx, -26.0f);
        auto& marble = batcher.get(cCiv, MAT_MARBLE_PLAZA, true, LOD_MACRO);
        auto& mObst  = batcher.get(cCiv, MAT_MARBLE_PLAZA, true, LOD_OBSTACLE);
        auto& chrom  = batcher.get(cCiv, MAT_METAL_CHROME, true, LOD_OBSTACLE);
        auto& yellow = batcher.get(cCiv, MAT_CURB_YELLOW, true, LOD_OBSTACLE);

        // Main Civic Marble Terrace slab (y = 2.16m)
        marble.setColor({0.98f, 0.96f, 0.92f}, 1.0f);
        marble.setUVScale(0.28f);
        marble.bevelBoxMinMax({px0, 0.0f, pz0}, {px1, ph, pz1}, 0.045f, false, 0.72f);
        ctx.addSolid({{px0, 0.0f, pz0}, {px1, ph, pz1}, SURF_CONCRETE});

        // Subtle decorative dark-granite inlay plaza border strips on terrace top
        auto& archC = batcher.get(cCiv, MAT_ARCH_CONCRETE, false, LOD_MACRO);
        archC.setColor({0.78f, 0.76f, 0.72f}, 1.0f);
        archC.setUVScale(0.32f);
        archC.quad({px0 + 1.2f, ph + 0.008f, pz0 + 1.2f}, {px0 + 1.2f, ph + 0.008f, pz1 - 1.2f},
                   {px0 + 1.6f, ph + 0.008f, pz1 - 1.2f}, {px0 + 1.6f, ph + 0.008f, pz0 + 1.2f}, {0, 1, 0});
        archC.quad({px1 - 1.6f, ph + 0.008f, pz0 + 1.2f}, {px1 - 1.6f, ph + 0.008f, pz1 - 1.2f},
                   {px1 - 1.2f, ph + 0.008f, pz1 - 1.2f}, {px1 - 1.2f, ph + 0.008f, pz0 + 1.2f}, {0, 1, 0});

        // Crisp chrome angle-iron coping along Civic Terrace perimeter ledges
        chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        chrom.setUVScale(1.0f);
        // South-West & South-East terrace edges flanking the 12-Stair & Hubbas
        chrom.boxMinMax({px0 - 0.004f, ph - 0.008f, pz1 - 0.03f}, {sx0 - 1.60f, ph + 0.008f, pz1 + 0.004f}, false, 0.95f);
        chrom.boxMinMax({sx1 + 1.60f, ph - 0.008f, pz1 - 0.03f}, {px1 + 0.004f, ph + 0.008f, pz1 + 0.004f}, false, 0.95f);
        ctx.addEdge({{px0, ph + 0.01f, pz1}, {sx0 - 1.60f, ph + 0.01f, pz1}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        ctx.addEdge({{sx1 + 1.60f, ph + 0.01f, pz1}, {px1, ph + 0.01f, pz1}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        // West & East terrace front ledges (south of roll-up banks)
        chrom.boxMinMax({px0 - 0.004f, ph - 0.008f, -24.0f}, {px0 + 0.03f, ph + 0.008f, pz1}, false, 0.95f);
        chrom.boxMinMax({px1 - 0.03f, ph - 0.008f, -24.0f}, {px1 + 0.004f, ph + 0.008f, pz1}, false, 0.95f);
        ctx.addEdge({{px0, ph + 0.01f, -24.0f}, {px0, ph + 0.01f, pz1}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        ctx.addEdge({{px1, ph + 0.01f, -24.0f}, {px1, ph + 0.01f, pz1}, {0, 1, 0}, EDGE_LEDGE, -1, -1});

        // Upper Second Civic Marble Tier behind main terrace (X[-42,-18], Z[-41,-34], y = 2.66m)
        const float tierH = ph + 0.50f; // 2.66m
        marble.bevelBoxMinMax({-42.0f, 0.0f, -41.0f}, {-18.0f, tierH, pz0}, 0.04f, false, 0.74f);
        ctx.addSolid({{-42.0f, 0.0f, -41.0f}, {-18.0f, tierH, pz0}, SURF_CONCRETE});
        // Coping ledge across center of upper tier (great drop-in manual/grind into 12-Stair!)
        chrom.boxMinMax({-36.8f, tierH - 0.008f, pz0 - 0.03f}, {-23.2f, tierH + 0.008f, pz0 + 0.004f}, false, 0.95f);
        ctx.addEdge({{-36.8f, tierH + 0.01f, pz0}, {-23.2f, tierH + 0.01f, pz0}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        // North grind edge on upper tier
        ctx.addEdge({{-42.0f, tierH + 0.01f, -41.0f}, {-36.0f, tierH + 0.01f, -41.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        ctx.addEdge({{-24.0f, tierH + 0.01f, -41.0f}, {-18.0f, tierH + 0.01f, -41.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});

        // Two flush step-down slopes connecting upper 2.66m tier -> 2.16m main terrace
        addBankZ(ctx, -41.2f, -37.2f, pz0, pz0 + 2.0f, tierH, ph, MAT_MARBLE_PLAZA, {0.97f, 0.95f, 0.91f}, false);
        addBankZ(ctx, -22.8f, -18.8f, pz0, pz0 + 2.0f, tierH, ph, MAT_MARBLE_PLAZA, {0.97f, 0.95f, 0.91f}, false);

        // Grand North Roll-Up Bank from Memorial Way Promenade onto 2.66m Upper Tier
        addBankZ(ctx, -36.0f, -24.0f, -48.5f, -41.0f, 0.0f, tierH, MAT_MARBLE_PLAZA, {0.97f, 0.95f, 0.91f}, false);

        // West & East Roll-Up Access Banks onto 2.16m Civic Terrace
        addBankX(ctx, -51.5f, px0, -32.0f, -24.0f, 0.0f, ph, MAT_MARBLE_PLAZA, {0.97f, 0.95f, 0.91f}, false);
        addBankX(ctx, px1, -8.5f,  -32.0f, -24.0f, ph, 0.0f, MAT_MARBLE_PLAZA, {0.97f, 0.95f, 0.91f}, false);
        // Grindable sloped bank-edge rails on North edges of the roll-up banks
        ctx.addEdge({{-51.4f, 0.05f, -32.0f}, {px0, ph + 0.02f, -32.0f}, {0, 1, 0}, EDGE_HUBBA, -1, -1});
        ctx.addEdge({{px1, ph + 0.02f, -32.0f}, {-8.6f, 0.05f, -32.0f}, {0, 1, 0}, EDGE_HUBBA, -1, -1});

        // ---- Civic Euro-Gap (West approach kicker -> 2.5m gap -> 2.16m Civic Terrace) ----
        addBankX(ctx, -50.5f, -46.5f, -22.5f, -18.2f, 0.0f, 1.35f, MAT_MARBLE_PLAZA, {0.98f, 0.96f, 0.92f}, true);
        ctx.addSolid({{-47.0f, 0.0f, -22.5f}, {-46.5f, 1.05f, -18.2f}, SURF_CONCRETE});
        yellow.setColor({1.0f, 0.98f, 0.92f}, 1.0f);
        yellow.setUVScale(0.55f);
        yellow.boxMinMax({-46.78f, 1.28f, -22.5f}, {-46.48f, 1.36f, -18.2f}, false, 0.95f);
        ctx.addGap({{-46.6f, 0.85f, -22.6f}, {-43.8f, 5.6f, -18.0f}, "CIVIC EURO GAP", 650});

        // ---- Iconic Carverton 12-Stair (12 steps x 0.18m rise x 0.46m run = 2.16m x 5.52m) ----
        const int numSteps = 12;
        const float stepRise = ph / (float)numSteps;     // 0.18m
        const float stepRun  = sD / (float)numSteps;     // 0.46m
        mObst.setColor({0.98f, 0.97f, 0.94f}, 1.0f);
        mObst.setUVScale(0.42f);
        mObst.staircase({scx, ph, sz0}, {0.0f, 0.0f, 1.0f}, sx1 - sx0, numSteps, stepRise, stepRun, true, 0.0f);
        for (int i = 0; i < numSteps; i++) {
            float za = sz0 + i * stepRun;
            float topY = ph - (i + 1) * stepRise;
            if (topY > 0.02f) {
                ctx.addSolid({{sx0, 0.0f, za}, {sx1, topY, za + stepRun}, SURF_CONCRETE});
            }
        }
        ctx.addGap({{sx0 + 0.2f, 0.35f, sz0 + 0.2f}, {sx1 - 0.2f, 5.8f, sz0 + sD - 0.1f}, "CARVERTON 12-STAIR", 900});

        // ---- 5-Segment Double-Kinked Center Handrail (X = -30.0, EDGE_RAIL chained!) ----
        {
            const float railH = 0.72f;
            const float midZ0 = sz0 + 6.0f * stepRun; // -15.24 (halfway down)
            const float midZ1 = midZ0 + 0.92f;        // -14.32 (classic Skate 3 flat mid-kink!)
            const float midY  = ph * 0.5f;            //  1.08
            std::vector<Vec3> pts = {
                {scx, ph   + railH, sz0 - 2.0f},      // flat upper approach
                {scx, ph   + railH, sz0},             // kink 1: top drop
                {scx, midY + railH, midZ0},           // kink 2: enter mid flat
                {scx, midY + railH, midZ1},           // kink 3: exit mid flat
                {scx, 0.0f + railH, sz0 + sD + 0.2f}, // kink 4: bottom level-out
                {scx, 0.0f + railH, sz0 + sD + 2.0f}  // flat run-out
            };
            std::vector<float> fy = {ph, ph, midY, midY * 0.65f, 0.0f, 0.0f};
            addChainedHandrail(ctx, pts, fy, 0.044f, EDGE_RAIL);
        }

        // Flanking Straight 3-Segment Handrails (West X=-33.2 & East X=-26.8)
        for (float rx : {-33.2f, -26.8f}) {
            const float railH = 0.68f;
            std::vector<Vec3> pts = {
                {rx, ph + railH, sz0 - 1.4f},
                {rx, ph + railH, sz0},
                {rx, railH,      sz0 + sD},
                {rx, railH,      sz0 + sD + 1.2f}
            };
            std::vector<float> fy = {ph, ph, 0.0f, 0.0f};
            addChainedHandrail(ctx, pts, fy, 0.040f, EDGE_RAIL);
        }

        // ---- Twin Waxed Sloped Hubbas Flanking the 12-Stair (EDGE_HUBBA chained!) ----
        const float hubbaRun  = sD + 0.48f; // 6.00m
        const float hubbaTopY = ph + 0.40f; // 2.56m
        const float hubbaBotY = 0.40f;
        for (int side : {-1, 1}) {
            float hx0 = (side < 0) ? (sx0 - 1.55f) : (sx1 + 0.15f);
            float hx1 = (side < 0) ? (sx0 - 0.15f) : (sx1 + 1.55f);
            float hcx = 0.5f * (hx0 + hx1);
            float hw  = hx1 - hx0;

            // Flat top entry hubba pad on Civic Terrace
            yellow.setColor({1.0f, 0.98f, 0.94f}, 1.0f);
            yellow.setUVScale(0.55f);
            yellow.bevelBoxMinMax({hx0, ph, sz0 - 1.8f}, {hx1, hubbaTopY, sz0}, 0.03f, false, 0.78f);
            ctx.addSolid({{hx0, 0.0f, sz0 - 1.8f}, {hx1, hubbaTopY, sz0}, SURF_CONCRETE});

            // Sloped hubba marble base + waxed yellow top slope
            mObst.setColor({0.95f, 0.93f, 0.89f}, 1.0f);
            mObst.bevelBoxMinMax({hx0, 0.0f, sz0}, {hx1, hubbaBotY, sz0 + hubbaRun + 1.1f}, 0.025f, false, 0.72f);
            yellow.bank({hcx, hubbaBotY, sz0 + hubbaRun}, {0.0f, 0.0f, -1.0f},
                        hw, hubbaRun, hubbaTopY - hubbaBotY, true, true);
            yellow.bevelBoxMinMax({hx0, hubbaBotY - 0.12f, sz0 + hubbaRun},
                                  {hx1, hubbaBotY, sz0 + hubbaRun + 1.1f}, 0.02f, false, 0.80f);

            // Rideable sloped hubba HeightField + stepped solid backing underneath
            ctx.addHF(hx0, sz0, hx1, sz0 + hubbaRun, HF_LINEAR_Z, hubbaTopY, hubbaBotY, 0.0f, SURF_CONCRETE, false);
            for (int k = 0; k < 6; k++) {
                float za = sz0 + (k / 6.0f) * hubbaRun;
                float zb = sz0 + ((k + 1) / 6.0f) * hubbaRun;
                float yTop = lerpf(hubbaTopY, hubbaBotY, (k + 1) / 6.0f) - 0.14f;
                ctx.addSolid({{hx0, 0.0f, za}, {hx1, std::max(0.20f, yTop), zb}, SURF_CONCRETE});
            }
            ctx.addSolid({{hx0, 0.0f, sz0 + hubbaRun}, {hx1, hubbaBotY, sz0 + hubbaRun + 1.1f}, SURF_CONCRETE});

            // Chained 3-segment EDGE_HUBBA coping on inner & outer hubba lips
            for (float edgeX : {hx0 + 0.03f, hx1 - 0.03f}) {
                std::vector<Vec3> hp = {
                    {edgeX, hubbaTopY + 0.015f, sz0 - 1.8f},
                    {edgeX, hubbaTopY + 0.015f, sz0},
                    {edgeX, hubbaBotY + 0.015f, sz0 + hubbaRun},
                    {edgeX, hubbaBotY + 0.015f, sz0 + hubbaRun + 1.1f}
                };
                for (size_t k = 0; k + 1 < hp.size(); k++) {
                    chrom.cylinder(hp[k], hp[k + 1], 0.020f, 8, true);
                }
                ctx.addEdgeChain(hp, {0, 1, 0}, EDGE_HUBBA, false);
            }
        }
    }

    // ------------------------------------------------------------------------
    // 1B. TRIPLE-SET MONSTER STAIRS (5 + 5 + 5, 2.40m -> 0.00m) + CENTRAL RAIL
    // ------------------------------------------------------------------------
    {
        const float tx0 = -70.0f, tx1 = -58.0f, tcx = -64.0f;
        const float deckZ0 = -44.0f, deckZ1 = -34.0f;
        const float deckH = 2.40f;
        const float stepRise = 0.16f; // 15 steps * 0.16 = 2.40m exact
        const float stepRun  = 0.44f; // 5 steps = 2.20m per flight
        const float flightRun = 5.0f * stepRun; // 2.20m
        const float landLen   = 2.40f;

        int cTri = spatialCell(tcx, -30.0f);
        auto& macro = batcher.get(cTri, MAT_MARBLE_PLAZA, true, LOD_MACRO);
        auto& obst  = batcher.get(cTri, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
        auto& chrom = batcher.get(cTri, MAT_METAL_CHROME, true, LOD_OBSTACLE);
        auto& red   = batcher.get(cTri, MAT_CURB_RED, true, LOD_OBSTACLE);

        // Upper Triple-Set launch deck (X[-71.5, -56.5], Z[-44.0, -34.0], y = 2.40m)
        macro.setColor({0.96f, 0.95f, 0.92f}, 1.0f);
        macro.setUVScale(0.30f);
        macro.bevelBoxMinMax({-71.5f, 0.0f, deckZ0}, {-56.5f, deckH, deckZ1}, 0.04f, false, 0.72f);
        ctx.addSolid({{-71.5f, 0.0f, deckZ0}, {-56.5f, deckH, deckZ1}, SURF_CONCRETE});

        // Smooth North Roll-Up Bank from Memorial Way + East Side Connector Bank
        addBankZ(ctx, -69.0f, -59.0f, -51.0f, deckZ0, 0.0f, deckH, MAT_CONCRETE_PLAZA, {0.95f, 0.94f, 0.91f}, false);
        addBankX(ctx, -56.5f, -52.0f, -41.5f, -35.5f, deckH, 0.0f, MAT_CONCRETE_PLAZA, {0.95f, 0.94f, 0.91f}, false);

        // 3 Flights of 5 steps separated by 2 flat landings!
        const float zF1 = deckZ1;                          // -34.00 (y: 2.40 -> 1.60)
        const float zL1 = zF1 + flightRun;                 // -31.80 (y: 1.60)
        const float zF2 = zL1 + landLen;                   // -29.40 (y: 1.60 -> 0.80)
        const float zL2 = zF2 + flightRun;                 // -27.20 (y: 0.80)
        const float zF3 = zL2 + landLen;                   // -24.80 (y: 0.80 -> 0.00)
        const float zEnd = zF3 + flightRun;                // -22.60 (y: 0.00)

        obst.setColor({0.97f, 0.96f, 0.94f}, 1.0f);
        obst.setUVScale(0.44f);
        // Flight 1 (top 2.40 -> 1.60)
        obst.staircase({tcx, 2.40f, zF1}, {0, 0, 1}, tx1 - tx0, 5, stepRise, stepRun, true, 0.0f);
        // Landing 1 (1.60m)
        obst.bevelBoxMinMax({tx0, 0.0f, zL1}, {tx1, 1.60f, zF2}, 0.025f, false, 0.72f);
        ctx.addSolid({{tx0, 0.0f, zL1}, {tx1, 1.60f, zF2}, SURF_CONCRETE});
        // Flight 2 (1.60 -> 0.80)
        obst.staircase({tcx, 1.60f, zF2}, {0, 0, 1}, tx1 - tx0, 5, stepRise, stepRun, true, 0.0f);
        // Landing 2 (0.80m)
        obst.bevelBoxMinMax({tx0, 0.0f, zL2}, {tx1, 0.80f, zF3}, 0.025f, false, 0.72f);
        ctx.addSolid({{tx0, 0.0f, zL2}, {tx1, 0.80f, zF3}, SURF_CONCRETE});
        // Flight 3 (0.80 -> 0.00)
        obst.staircase({tcx, 0.80f, zF3}, {0, 0, 1}, tx1 - tx0, 5, stepRise, stepRun, true, 0.0f);

        // Individual step solid boxes for all 15 steps (authentic ragdoll tumbling + smooth skating!)
        const float flightStarts[3] = {zF1, zF2, zF3};
        const float flightTops[3]   = {2.40f, 1.60f, 0.80f};
        for (int f = 0; f < 3; f++) {
            for (int i = 0; i < 5; i++) {
                float za = flightStarts[f] + i * stepRun;
                float topY = flightTops[f] - (i + 1) * stepRise;
                if (topY > 0.02f) {
                    ctx.addSolid({{tx0, 0.0f, za}, {tx1, topY, za + stepRun}, SURF_CONCRETE});
                }
            }
        }

        // Central 7-Segment Kinked Flatbar Handrail (follows exact 5 + flat + 5 + flat + 5 contour!)
        {
            const float rh = 0.70f;
            std::vector<Vec3> pts = {
                {tcx, 2.40f + rh, deckZ1 - 1.6f},
                {tcx, 2.40f + rh, zF1},
                {tcx, 1.60f + rh, zL1},
                {tcx, 1.60f + rh, zF2},
                {tcx, 0.80f + rh, zL2},
                {tcx, 0.80f + rh, zF3},
                {tcx, 0.00f + rh, zEnd},
                {tcx, 0.00f + rh, zEnd + 1.6f}
            };
            std::vector<float> fy = {2.40f, 2.40f, 1.60f, 1.60f, 0.80f, 0.80f, 0.0f, 0.0f};
            addChainedHandrail(ctx, pts, fy, 0.044f, EDGE_RAIL);
        }

        // Twin Waxed Red Side Ledges cascading along both sides of the Triple-Set (chained EDGE_HUBBA!)
        for (int side : {-1, 1}) {
            float lx0 = (side < 0) ? (tx0 - 1.25f) : (tx1 + 0.05f);
            float lx1 = (side < 0) ? (tx0 - 0.05f) : (tx1 + 1.25f);
            float lcx = 0.5f * (lx0 + lx1);
            float lw  = lx1 - lx0;
            const float lh = 0.38f;

            red.setColor({0.98f, 0.94f, 0.92f}, 1.0f);
            red.setUVScale(0.50f);
            // Upper flat + 3 sloped flights + 2 flat landing ledges
            red.bevelBoxMinMax({lx0, 0.0f, deckZ1 - 1.4f}, {lx1, 2.40f + lh, zF1}, 0.025f, false, 0.74f);
            red.bevelBoxMinMax({lx0, 0.0f, zL1}, {lx1, 1.60f + lh, zF2}, 0.025f, false, 0.74f);
            red.bevelBoxMinMax({lx0, 0.0f, zL2}, {lx1, 0.80f + lh, zF3}, 0.025f, false, 0.74f);
            red.bevelBoxMinMax({lx0, 0.0f, zEnd}, {lx1, lh, zEnd + 1.0f}, 0.025f, false, 0.74f);
            ctx.addSolid({{lx0, 0.0f, deckZ1 - 1.4f}, {lx1, 2.40f + lh, zF1}, SURF_CONCRETE});
            ctx.addSolid({{lx0, 0.0f, zL1}, {lx1, 1.60f + lh, zF2}, SURF_CONCRETE});
            ctx.addSolid({{lx0, 0.0f, zL2}, {lx1, 0.80f + lh, zF3}, SURF_CONCRETE});
            ctx.addSolid({{lx0, 0.0f, zEnd}, {lx1, lh, zEnd + 1.0f}, SURF_CONCRETE});

            // Sloped red hubba transitions across the 3 flights
            for (int f = 0; f < 3; f++) {
                float za = flightStarts[f], zb = za + flightRun;
                float yTop = flightTops[f] + lh, yBot = flightTops[f] - 0.80f + lh;
                red.boxMinMax({lx0, 0.0f, za}, {lx1, yBot, zb}, false, 0.72f);
                red.bank({lcx, yBot, zb}, {0, 0, -1}, lw, flightRun, 0.80f, true, false);
                ctx.addHF(lx0, za, lx1, zb, HF_LINEAR_Z, yTop, yBot, 0.0f, SURF_CONCRETE, false);
                ctx.addSolid({{lx0, 0.0f, za}, {lx1, yBot - 0.08f, zb}, SURF_CONCRETE});
            }

            // Chained inner chrome lip & EDGE_HUBBA
            float ex = (side < 0) ? (lx1 - 0.03f) : (lx0 + 0.03f);
            std::vector<Vec3> lp = {
                {ex, 2.40f + lh + 0.015f, deckZ1 - 1.4f},
                {ex, 2.40f + lh + 0.015f, zF1},
                {ex, 1.60f + lh + 0.015f, zL1},
                {ex, 1.60f + lh + 0.015f, zF2},
                {ex, 0.80f + lh + 0.015f, zL2},
                {ex, 0.80f + lh + 0.015f, zF3},
                {ex, 0.00f + lh + 0.015f, zEnd},
                {ex, 0.00f + lh + 0.015f, zEnd + 1.0f}
            };
            chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            for (size_t k = 0; k + 1 < lp.size(); k++) {
                chrom.cylinder(lp[k], lp[k + 1], 0.018f, 8, true);
            }
            ctx.addEdgeChain(lp, {0, 1, 0}, EDGE_HUBBA, false);
        }

        ctx.addGap({{tx0 + 0.2f, 0.45f, zF1 + 0.2f}, {tx1 - 0.2f, 6.4f, zEnd - 0.1f}, "TRIPLE SET MONSTER", 1200});
    }

    // ------------------------------------------------------------------------
    // 1C. DECORATIVE FOUNTAIN PLAZA & FOUNTAIN GAP (X[-42, -24], Z[+4, +20])
    // ------------------------------------------------------------------------
    {
        const float fx = -33.0f, fz = 12.0f;
        int cFnt = spatialCell(fx, fz);
        auto& marble = batcher.get(cFnt, MAT_MARBLE_PLAZA, true, LOD_OBSTACLE);
        auto& tile   = batcher.get(cFnt, MAT_POOL_TILE, false, LOD_OBSTACLE);
        auto& glass  = batcher.get(cFnt, MAT_GLASS_TOWER, false, LOD_OBSTACLE);
        auto& chrom  = batcher.get(cFnt, MAT_METAL_CHROME, true, LOD_OBSTACLE);

        // Stepped outer granite plinth (X[-41,-25], Z[+5,+19], y = 0.0 -> 0.36m)
        marble.setColor({0.94f, 0.92f, 0.88f}, 1.0f);
        marble.setUVScale(0.35f);
        marble.bevelBoxMinMax({-41.0f, 0.0f, 5.0f}, {-25.0f, 0.36f, 19.0f}, 0.032f, false, 0.74f);
        ctx.addSolid({{-41.0f, 0.0f, 5.0f}, {-25.0f, 0.36f, 19.0f}, SURF_CONCRETE});
        ctx.addLedgeBoxEdges(-41.0f, 5.0f, -25.0f, 19.0f, 0.37f, EDGE_LEDGE);

        // Raised grindable granite fountain basin walls (X[-38.5,-27.5], Z[+7.5,+16.5], y = 0.36 -> 0.88m)
        const float wallT = 0.65f;
        const float rimY  = 0.88f;
        marble.setColor({0.98f, 0.96f, 0.92f}, 1.0f);
        // 4 perimeter basin rim walls
        marble.bevelBoxMinMax({-38.5f, 0.36f,  7.5f}, {-27.5f, rimY,  7.5f + wallT}, 0.03f, false, 0.82f);
        marble.bevelBoxMinMax({-38.5f, 0.36f, 16.5f - wallT}, {-27.5f, rimY, 16.5f}, 0.03f, false, 0.82f);
        marble.bevelBoxMinMax({-38.5f, 0.36f,  7.5f + wallT}, {-38.5f + wallT, rimY, 16.5f - wallT}, 0.03f, false, 0.82f);
        marble.bevelBoxMinMax({-27.5f - wallT, 0.36f, 7.5f + wallT}, {-27.5f, rimY, 16.5f - wallT}, 0.03f, false, 0.82f);
        ctx.addSolid({{-38.5f, 0.36f, 7.5f}, {-27.5f, rimY, 16.5f}, SURF_CONCRETE});

        // Chained closed-loop chrome coping & EDGE_LEDGE all around the Fountain Basin Rim!
        std::vector<Vec3> fRim = {
            {-38.48f, rimY + 0.014f,  7.52f},
            {-27.52f, rimY + 0.014f,  7.52f},
            {-27.52f, rimY + 0.014f, 16.48f},
            {-38.48f, rimY + 0.014f, 16.48f}
        };
        chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        for (size_t i = 0; i < fRim.size(); i++) {
            chrom.cylinder(fRim[i], fRim[(i + 1) % fRim.size()], 0.022f, 8, true);
        }
        ctx.addEdgeChain(fRim, {0, 1, 0}, EDGE_LEDGE, true);

        // Submerged blue ceramic tile basin floor & shimmering turquoise fountain water plane
        tile.setColor({0.85f, 0.96f, 1.0f}, 1.0f);
        tile.setUVScale(0.85f);
        tile.quad({-37.85f, 0.42f, 8.15f}, {-37.85f, 0.42f, 15.85f},
                  {-28.15f, 0.42f, 15.85f}, {-28.15f, 0.42f, 8.15f}, {0, 1, 0});
        glass.setColor({0.26f, 0.78f, 0.92f}, 1.0f);
        glass.setUVScale(0.45f);
        glass.quad({-37.85f, 0.76f, 8.15f}, {-37.85f, 0.76f, 15.85f},
                   {-28.15f, 0.76f, 15.85f}, {-28.15f, 0.76f, 8.15f}, {0, 1, 0});

        // Sleek low 2-tier civic fountain centerpiece sculpture + sparkling foaming water jets
        // (Kept <= 1.55m height so launching across the Fountain Gap sails cleanly overhead!)
        marble.setColor({0.97f, 0.95f, 0.91f}, 1.0f);
        marble.cylinderTaper({fx, 0.42f, fz}, {fx, 1.12f, fz}, 1.45f, 1.25f, 16, false, true);
        marble.cylinderTaper({fx, 1.12f, fz}, {fx, 1.52f, fz}, 0.65f, 0.42f, 14, false, true);
        auto& foam = batcher.get(cFnt, MAT_MARBLE_PLAZA, false, LOD_DETAIL);
        foam.setColor({0.96f, 0.99f, 1.0f}, 1.0f);
        // Central gentle spray column + 4 low arching perimeter water jets
        foam.cylinderTaper({fx, 1.50f, fz}, {fx, 2.05f, fz}, 0.14f, 0.04f, 8, false, true);
        for (int j = 0; j < 4; j++) {
            float ang = j * (PI * 0.5f) + PI * 0.25f;
            Vec3 baseP(fx + std::cos(ang) * 2.6f, 0.76f, fz + std::sin(ang) * 2.1f);
            Vec3 midP(fx + std::cos(ang) * 1.4f, 1.52f, fz + std::sin(ang) * 1.2f);
            Vec3 topP(fx + std::cos(ang) * 0.5f, 1.38f, fz + std::sin(ang) * 0.5f);
            foam.cylinderTaper(baseP, midP, 0.055f, 0.042f, 6, false, false);
            foam.cylinderTaper(midP,  topP, 0.042f, 0.032f, 6, false, true);
        }

        // 4 Opposing Kicker Banks launching over the Fountain Gap (E-W & N-S mega-line!)
        addBankX(ctx, -42.0f, -38.5f,  9.5f, 14.5f, 0.0f, 0.94f, MAT_MARBLE_PLAZA, {0.96f, 0.94f, 0.90f}, true);
        addBankX(ctx, -27.5f, -24.0f,  9.5f, 14.5f, 0.94f, 0.0f, MAT_MARBLE_PLAZA, {0.96f, 0.94f, 0.90f}, true);
        addBankZ(ctx, -35.5f, -30.5f,  4.0f,  7.5f, 0.0f, 0.94f, MAT_MARBLE_PLAZA, {0.96f, 0.94f, 0.90f}, true);
        addBankZ(ctx, -35.5f, -30.5f, 16.5f, 20.0f, 0.94f, 0.0f, MAT_MARBLE_PLAZA, {0.96f, 0.94f, 0.90f}, true);

        ctx.addGap({{-38.3f, 0.85f, 7.6f}, {-27.7f, 5.8f, 16.4f}, "CIVIC FOUNTAIN GAP", 950});
    }

    // ------------------------------------------------------------------------
    // 1D. SUNKEN AMPHITHEATER (AMPHI_CUT: X[-80, -48], Z[+32, +64], y = -1.50m)
    //     100% WATERTIGHT SEAL + 3 CURVED CONCRETE LEDGE TIERS + EAST QP EXIT
    // ------------------------------------------------------------------------
    {
        const float cutX0 = WorldLayout::AMPHI_CUT_X0; // -80.0
        const float cutX1 = WorldLayout::AMPHI_CUT_X1; // -48.0
        const float cutZ0 = WorldLayout::AMPHI_CUT_Z0; //  32.0
        const float cutZ1 = WorldLayout::AMPHI_CUT_Z1; //  64.0
        const float cx = -64.0f, cz = 48.0f;
        const float pitY = -1.50f;
        const float r0 = 8.5f, r1 = 10.5f, r2 = 12.5f;
        const float eastFootX = -55.0f; // matches semicircle chord x=-64..eastFootX
        const float eastLipX  = -51.5f; // 3.5m smooth curved QP run
        const float rollX0 = -61.5f, rollX1 = -57.5f; // 4m smooth North Roll-In Bank

        int cAmp = spatialCell(cx, cz);
        auto& deck  = batcher.get(cAmp, MAT_MARBLE_PLAZA, false, LOD_MACRO);
        auto& floor = batcher.get(cAmp, MAT_MARBLE_PLAZA, false, LOD_MACRO);
        auto& tier  = batcher.get(cAmp, MAT_MARBLE_PLAZA, true, LOD_OBSTACLE);
        auto& chrom = batcher.get(cAmp, MAT_METAL_CHROME, true, LOD_OBSTACLE);

        deck.setColor({0.98f, 0.96f, 0.92f}, 1.0f);
        deck.setUVScale(0.24f);
        floor.setColor({0.95f, 0.93f, 0.89f}, 1.0f);
        floor.setUVScale(0.24f);
        tier.setColor({0.96f, 0.94f, 0.90f}, 1.0f);
        tier.setUVScale(0.38f);
        chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        chrom.setUVScale(1.0f);

        // Base pit floor SolidBox spanning the entire cutout at y = -1.50m (zero fall-through!)
        ctx.addSolid({{cutX0, -2.25f, cutZ0}, {cutX1, pitY, cutZ1}, SURF_CONCRETE});

        // Helper: emit world-UV horizontal quad on deck or floor
        auto emitFloorQuad = [](MeshBuilder& mb, float uvS,
                                const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d) {
            mb.quadUV(a, b, c, d, {0, 1, 0},
                      {a.x * uvS, -a.z * uvS}, {b.x * uvS, -b.z * uvS},
                      {c.x * uvS, -c.z * uvS}, {d.x * uvS, -d.z * uvS});
        };

        // 1) Sunken Stage Floor (y = -1.50m): West semicircle r = 8.5 + center rect [-64..-55] x [39.5..56.5]
        const int arcSegs = 16;
        unsigned fc = floor.vert({cx, pitY, cz}, {0, 1, 0}, cx * 0.24f, -cz * 0.24f, 0.86f);
        unsigned fBase = (unsigned)floor.v.size();
        for (int i = 0; i <= arcSegs; i++) {
            float a = lerpf(PI * 0.5f, PI * 1.5f, i / (float)arcSegs);
            Vec3 p(cx + std::cos(a) * r0, pitY, cz + std::sin(a) * r0);
            floor.vert(p, {0, 1, 0}, p.x * 0.24f, -p.z * 0.24f, 0.82f);
        }
        for (int i = 0; i < arcSegs; i++) {
            floor.triFacing(fc, fBase + i, fBase + i + 1, {0, 1, 0});
        }
        emitFloorQuad(floor, 0.24f,
                      {cx, pitY, cz - r0}, {cx, pitY, cz + r0},
                      {eastFootX, pitY, cz + r0}, {eastFootX, pitY, cz - r0});

        // 2) 3 Curved Concrete Ledge Tiers around West Semicircle (y = -1.00, -0.50, 0.00)
        //    plus matching straight North & South wing ledges extending East to X = -55.0!
        struct TierDef { float rIn, rOut, yBot, yTop; bool isUpperRim; };
        const TierDef tiers[3] = {
            {r0, r1, pitY,  -1.00f, false},
            {r1, r2, -1.00f, -0.50f, false},
            {r2, r2, -0.50f,  0.00f, true }
        };

        for (int t = 0; t < 3; t++) {
            const auto& td = tiers[t];
            std::vector<Vec3> rimChain;
            rimChain.reserve(12);

            // Start of South straight wing (East -> West into semicircle at theta = PI/2)
            float zSouth = cz + td.rIn;
            float zNorth = cz - td.rIn;
            rimChain.push_back({eastFootX, td.yTop + 0.014f, zSouth});

            // Curved West semicircle arc (16 visual segs; every 2nd vertex -> 8 smooth chained edges!)
            for (int i = 0; i < arcSegs; i++) {
                float a0 = lerpf(PI * 0.5f, PI * 1.5f, i / (float)arcSegs);
                float a1 = lerpf(PI * 0.5f, PI * 1.5f, (i + 1) / (float)arcSegs);
                float c0 = std::cos(a0), s0 = std::sin(a0);
                float c1 = std::cos(a1), s1 = std::sin(a1);

                Vec3 inBot0(cx + c0 * td.rIn, td.yBot, cz + s0 * td.rIn);
                Vec3 inBot1(cx + c1 * td.rIn, td.yBot, cz + s1 * td.rIn);
                Vec3 inTop0(cx + c0 * td.rIn, td.yTop, cz + s0 * td.rIn);
                Vec3 inTop1(cx + c1 * td.rIn, td.yTop, cz + s1 * td.rIn);

                // Inner riser wall facing inward toward amphitheater stage
                Vec3 inN(-0.5f * (c0 + c1), 0.0f, -0.5f * (s0 + s1));
                tier.quad(inBot0, inBot1, inTop1, inTop0, inN.normalized(), -1.0f, td.yTop - td.yBot,
                          0.72f, 0.72f, 0.96f, 0.96f);

                // Top seating tread for lower 2 tiers (tier 2 upper rim connects to watertight deck fan!)
                if (!td.isUpperRim) {
                    Vec3 outTop0(cx + c0 * td.rOut, td.yTop, cz + s0 * td.rOut);
                    Vec3 outTop1(cx + c1 * td.rOut, td.yTop, cz + s1 * td.rOut);
                    emitFloorQuad(tier, 0.35f, inTop0, outTop0, outTop1, inTop1);
                }

                // Chrome grind coping tube along curved tier lip
                chrom.cylinder(inTop0 + Vec3(0, 0.012f, 0), inTop1 + Vec3(0, 0.012f, 0), 0.022f, 8, false);
                if (i % 2 == 0) {
                    rimChain.push_back(inTop0 + Vec3(0, 0.014f, 0));
                }
            }
            // End of curved arc at North-West (cx, zNorth) -> continue along North-left wing to Roll-In Bank
            rimChain.push_back({cx, td.yTop + 0.014f, zNorth});
            rimChain.push_back({rollX0, td.yTop + 0.014f, zNorth});
            ctx.addEdgeChain(rimChain, {0, 1, 0}, EDGE_LEDGE, false);

            // Straight South wing riser + top + chrome lip
            tier.quad({cx, td.yBot, zSouth}, {eastFootX, td.yBot, zSouth},
                      {eastFootX, td.yTop, zSouth}, {cx, td.yTop, zSouth}, {0, 0, -1},
                      eastFootX - cx, td.yTop - td.yBot, 0.72f, 0.72f, 0.96f, 0.96f);
            chrom.cylinder({cx, td.yTop + 0.012f, zSouth}, {eastFootX, td.yTop + 0.012f, zSouth}, 0.022f, 8, true);
            if (!td.isUpperRim) {
                emitFloorQuad(tier, 0.35f,
                              {cx, td.yTop, zSouth}, {cx, td.yTop, cz + td.rOut},
                              {eastFootX, td.yTop, cz + td.rOut}, {eastFootX, td.yTop, zSouth});
                ctx.addSolid({{cx, td.yBot, zSouth}, {eastFootX, td.yTop, cz + td.rOut}, SURF_CONCRETE});
            }

            // Straight North wings split cleanly around the 4m North Roll-In Bank (X[-61.5, -57.5])
            auto buildNorthWing = [&](float wx0, float wx1) {
                tier.quad({wx1, td.yBot, zNorth}, {wx0, td.yBot, zNorth},
                          {wx0, td.yTop, zNorth}, {wx1, td.yTop, zNorth}, {0, 0, 1},
                          wx1 - wx0, td.yTop - td.yBot, 0.72f, 0.72f, 0.96f, 0.96f);
                chrom.cylinder({wx0, td.yTop + 0.012f, zNorth}, {wx1, td.yTop + 0.012f, zNorth}, 0.022f, 8, true);
                if (!td.isUpperRim) {
                    emitFloorQuad(tier, 0.35f,
                                  {wx0, td.yTop, cz - td.rOut}, {wx0, td.yTop, zNorth},
                                  {wx1, td.yTop, zNorth}, {wx1, td.yTop, cz - td.rOut});
                    ctx.addSolid({{wx0, td.yBot, cz - td.rOut}, {wx1, td.yTop, zNorth}, SURF_CONCRETE});
                }
            };
            buildNorthWing(cx, rollX0);
            buildNorthWing(rollX1, eastFootX);
            ctx.addEdge({{rollX1, td.yTop + 0.014f, zNorth}, {eastFootX, td.yTop + 0.014f, zNorth},
                         {0, 1, 0}, EDGE_LEDGE, -1, -1});
        }

        // 3) Stepped AABB Collision Slices for Curved West Tiers & Outer Deck (strictly outside inner arcs!)
        const int zSlices = 20;
        const float dzStep = (cutZ1 - cutZ0) / (float)zSlices;
        for (int s = 0; s < zSlices; s++) {
            float za = cutZ0 + s * dzStep;
            float zb = za + dzStep;
            // Closest distance to center Z inside [za, zb] gives maximum pit extent -> zero overhang into pit!
            float dzMin = (cz >= za && cz <= zb) ? 0.0f : std::min(std::fabs(za - cz), std::fabs(zb - cz));

            auto emitCurvedSolid = [&](float rInner, float yBot, float yTop) {
                float xMax = (dzMin < rInner) ? (cx - std::sqrt(rInner * rInner - dzMin * dzMin)) : cx;
                if (xMax > cutX0 + 0.05f) {
                    ctx.addSolid({{cutX0, yBot, za}, {std::min(xMax, cx), yTop, zb}, SURF_CONCRETE});
                }
            };
            emitCurvedSolid(r0, pitY,   -1.00f);
            emitCurvedSolid(r1, -1.00f, -0.50f);
            emitCurvedSolid(r2, -0.50f,  0.00f);
        }

        // 4) Watertight Upper Deck Sealing ALL 32m x 32m of AMPHI_CUT flush at y = 0.00m!
        //    West semicircle outer rim (r = 12.5) -> West border rect (X = -80, Z = 32, Z = 64)
        auto rectHitWest = [&](float a) -> Vec3 {
            float ca = std::cos(a), sa = std::sin(a);
            float tx = (ca < -1e-6f) ? ((cutX0 - cx) / ca) : 1e9f;
            float tz = (std::fabs(sa) > 1e-6f) ? (((sa > 0.0f ? cutZ1 : cutZ0) - cz) / sa) : 1e9f;
            float t = std::min(tx, tz);
            return {cx + ca * t, 0.0f, cz + sa * t};
        };
        auto emitDeckTri = [&](const Vec3& a, const Vec3& b, const Vec3& c) {
            unsigned ia = deck.vert(a, {0, 1, 0}, a.x * PLAZA_UV, -a.z * PLAZA_UV, 1.0f);
            unsigned ib = deck.vert(b, {0, 1, 0}, b.x * PLAZA_UV, -b.z * PLAZA_UV, 1.0f);
            unsigned ic = deck.vert(c, {0, 1, 0}, c.x * PLAZA_UV, -c.z * PLAZA_UV, 1.0f);
            deck.triFacing(ia, ib, ic, {0, 1, 0});
        };
        for (int i = 0; i < arcSegs; i++) {
            float a0 = lerpf(PI * 0.5f, PI * 1.5f, i / (float)arcSegs);
            float a1 = lerpf(PI * 0.5f, PI * 1.5f, (i + 1) / (float)arcSegs);
            Vec3 p0(cx + std::cos(a0) * r2, 0.0f, cz + std::sin(a0) * r2);
            Vec3 p1(cx + std::cos(a1) * r2, 0.0f, cz + std::sin(a1) * r2);
            Vec3 q0 = rectHitWest(a0);
            Vec3 q1 = rectHitWest(a1);
            bool sameEdge = (std::fabs(q0.x - q1.x) < 1e-3f) || (std::fabs(q0.z - q1.z) < 1e-3f);
            if (sameEdge) {
                emitDeckTri(p0, q0, q1);
                emitDeckTri(p0, q1, p1);
            } else {
                float cornerZ = (q0.z > cz || q1.z > cz) ? cutZ1 : cutZ0;
                Vec3 corner(cutX0, 0.0f, cornerZ);
                emitDeckTri(p0, q0, corner);
                emitDeckTri(p0, corner, p1);
                emitDeckTri(p1, corner, q1);
            }
        }

        // Straight Deck Panels sealing North, South & East cutout borders flush at y = 0.00m
        auto addSealDeck = [&](float x0, float z0, float x1, float z1) {
            emitFloorQuad(deck, PLAZA_UV, {x0, 0, z0}, {x0, 0, z1}, {x1, 0, z1}, {x1, 0, z0});
            ctx.addSolid({{x0, pitY, z0}, {x1, 0.0f, z1}, SURF_CONCRETE});
        };
        // North upper deck (flanking the North Roll-In Bank top at Z = 35.5)
        addSealDeck(cx, cutZ0, eastFootX, cz - r2);                       // Z[32.0, 35.5]
        // South upper deck
        addSealDeck(cx, cz + r2, eastFootX, cutZ1);                       // Z[60.5, 64.0]
        // East-North & East-South corner decks flanking the East Quarterpipe
        addSealDeck(eastFootX, cutZ0, eastLipX, cz - r0);                 // Z[32.0, 39.5]
        addSealDeck(eastFootX, cz + r0, eastLipX, cutZ1);                 // Z[56.5, 64.0]
        // Full East Deck behind the Quarterpipe lip up to cutX1 = -48.0
        addSealDeck(eastLipX, cutZ0, cutX1, cutZ1);                       // X[-51.5, -48.0]

        // 5) Smooth North Roll-In Bank descending into Sunken Amphitheater (X[-61.5,-57.5], Z[35.5,39.5])
        {
            tier.bank({0.5f * (rollX0 + rollX1), pitY, cz - r0}, {0, 0, -1},
                      rollX1 - rollX0, r2 - r0, -pitY, true, false);
            ctx.addHF(rollX0, cz - r2, rollX1, cz - r0, HF_LINEAR_Z, 0.0f, pitY, 0.0f, SURF_CONCRETE, false);
            // Side concrete curb cheeks framing the roll-in chute
            tier.quad({rollX0, pitY, cz - r0}, {rollX0, pitY, cz - r2},
                      {rollX0, 0.0f, cz - r2}, {rollX0, 0.0f, cz - r0}, {1, 0, 0});
            tier.quad({rollX1, pitY, cz - r2}, {rollX1, pitY, cz - r0},
                      {rollX1, 0.0f, cz - r0}, {rollX1, 0.0f, cz - r2}, {-1, 0, 0});
        }

        // 6) Smooth Wide East Quarterpipe Exit (X[-55.0, -51.5], Z[39.5, 56.5], y = -1.50 -> 0.00m)
        {
            const float qpRun = eastLipX - eastFootX; // 3.50m
            const float qpH   = -pitY;                // 1.50m
            const float qpK   = 0.968f;
            auto& bowlM = batcher.get(cAmp, MAT_CONCRETE_BOWL, false, LOD_OBSTACLE);
            bowlM.setColor({0.98f, 0.97f, 0.94f}, 1.0f);
            bowlM.setUVScale(0.32f);
            bowlM.quarterPipe({eastFootX, pitY, cz}, {1.0f, 0.0f, 0.0f},
                              2.0f * r0, qpRun, qpH, 16, qpK, 0.0f, true, false);
            ctx.addHF(eastFootX, cz - r0, eastLipX, cz + r0, HF_QP_POS_X, pitY, qpH, qpK, SURF_CONCRETE, true);

            // Welded galvanized chrome coping pipe along East QP lip!
            chrom.cylinder({eastLipX, 0.036f, cz - r0}, {eastLipX, 0.036f, cz + r0}, 0.045f, 10, true);
            ctx.addEdge({{eastLipX, 0.048f, cz - r0}, {eastLipX, 0.048f, cz + r0},
                         {-0.38f, 0.92f, 0.0f}, EDGE_COPING, -1, -1});
        }

        // 7) Amphitheater Center Stage Marble Manual Pad (y = -1.50 -> -1.12m)
        ctx.addCopingLedge(-66.5f, 46.0f, -61.5f, 50.0f, pitY, pitY + 0.38f, MAT_MARBLE_PLAZA, true, EDGE_LEDGE);

        ctx.addGap({{-63.5f, -1.25f, 35.0f}, {-55.5f, 3.8f, 41.2f}, "AMPHITHEATER DROP", 750});
    }

    // ------------------------------------------------------------------------
    // 1E. CARVERTON SKATE SHOP, CALIFORNIA RETAIL STOREFRONTS, GLASS SKYSCRAPER
    //     PODIUMS, RHYTHMIC STREET-FLOW COMBOS (BUMP-TO-BAR, BANK-TO-LEDGE,
    //     MANUAL PAD-TO-RAIL, POLE JAMS, PARKED CARS, CAFÉ PATIOS & GRAFFITI_4)
    //     Keeps an 8m+ clean Spawn Runway around Warp #1 (-58, 0, +24)!
    // ------------------------------------------------------------------------
    {
        // Carverton Skate Shop Storefront (MAT_SIGN_SKATESHOP) along West Downtown Promenade
        // yaw = -PI/2 -> front (+right) faces East (+X), rear clears Carverton Ave sidewalk X[-85.8,-84.2]!
        world_props::addSkateShopFacade(batcher, world, spatialCell(-79.0f, 10.0f),
                                        {-77.0f, 0.0f, 10.0f}, -PI * 0.5f, 14.0f, 7.8f);

        // ---- California Retail Storefront Rows w/ Striped Awnings (MAT_STOREFRONT_1 + MAT_AWNING) ----
        // 1) West Carverton Ave Retail Row North of Skate Shop (faces East +X into Civic Plaza)
        world_props::addStorefrontBlock(ctx, {-76.2f, 0.0f,  -6.5f}, -PI * 0.5f, 13.0f, 7.4f, 9.2f);
        // 2) West Carverton Ave Retail Row South of Skate Shop (faces East +X toward Spawn Plaza, 18m clear of Warp #1!)
        world_props::addStorefrontBlock(ctx, {-76.2f, 0.0f,  25.5f}, -PI * 0.5f, 10.5f, 7.2f, 8.4f);
        // 3) North Downtown Surf & Coffee Block along Memorial Way (faces South +Z between Triple-Set & Civic Terrace)
        world_props::addStorefrontBlock(ctx, {-49.0f, 0.0f, -43.5f},  0.0f,      10.5f, 7.0f, 9.6f);
        // 4) South-East Retail & Café Block along Parkway Promenade (faces West -X into South Plaza)
        world_props::addStorefrontBlock(ctx, {-11.2f, 0.0f,  55.5f},  PI * 0.5f, 14.0f, 7.0f, 8.8f);
        // 5) South-West Amphitheater Espresso & Board Shop (faces North -Z toward Sunken Amphitheater)
        world_props::addStorefrontBlock(ctx, {-64.0f, 0.0f,  67.8f},  PI,        15.0f, 6.8f, 8.2f);

        // Glass Skyscraper Podiums framing Downtown Civic Center & East Plaza
        // 1) Mid-East Glass Tower Podium + 2-tier skateable marble podium ledges facing Fountain!
        addGlassSkyscraperPodium(ctx, -12.5f, -10.0f, -3.5f, 16.0f, 5.2f, 34.0f, {0.54f, 0.76f, 0.92f});
        ctx.addCopingLedge(-15.5f, -8.5f, -12.5f, 14.5f, 0.0f, 0.48f, MAT_MARBLE_PLAZA, true, EDGE_LEDGE);
        ctx.addCopingLedge(-14.2f, -6.0f, -12.5f, 12.0f, 0.48f, 0.96f, MAT_MARBLE_PLAZA, true, EDGE_LEDGE);

        // Iconic Nano Banana MAT_GRAFFITI_4 Grizzly Urban Alley Mural on South facade of Mid-East Tower Podium!
        {
            auto& graf4 = batcher.getAt(-8.0f, 16.1f, MAT_GRAFFITI_4, false, LOD_OBSTACLE);
            graf4.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            graf4.quadUV({-12.1f, 0.42f, 16.06f}, {-3.9f, 0.42f, 16.06f},
                         {-3.9f,  4.88f, 16.06f}, {-12.1f, 4.88f, 16.06f},
                         {0, 0, 1}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
        }

        // 2) North-East Civic Glass Tower Podium
        addGlassSkyscraperPodium(ctx, -14.0f, -50.5f, -3.5f, -38.0f, 4.8f, 42.0f, {0.50f, 0.72f, 0.80f});
        ctx.addCopingLedge(-14.0f, -38.0f, -4.5f, -36.8f, 0.0f, 0.48f, MAT_MARBLE_PLAZA, true, EDGE_LEDGE);

        // 3) North-West Civic Office Podium flanking Triple-Set Monster Stairs (clears Carverton Ave curb)
        addGlassSkyscraperPodium(ctx, -83.8f, -50.5f, -75.0f, -34.0f, 4.6f, 32.0f, {0.76f, 0.74f, 0.68f});

        // ---- Bus Shelter with Kicker-to-Roof Gap (X[-40, -20], Z[+44, +48]) ----
        // Roof top sits at y = 2.65m with front/back grindable roof edges built by addBusShelter!
        world_props::addBusShelter(batcher, world, spatialCell(-30.0f, 46.0f),
                                   {-30.0f, 0.0f, 46.0f}, 0.0f, 5.0f);
        addBankX(ctx, -40.0f, -34.2f, 44.5f, 47.5f, 0.0f, 1.65f, MAT_MARBLE_PLAZA, {0.96f, 0.94f, 0.90f}, true);
        addBankX(ctx, -25.8f, -20.0f, 44.5f, 47.5f, 1.65f, 0.0f, MAT_MARBLE_PLAZA, {0.96f, 0.94f, 0.90f}, true);
        ctx.addSolid({{-34.6f, 0.0f, 44.5f}, {-34.2f, 1.35f, 47.5f}, SURF_CONCRETE});
        ctx.addSolid({{-25.8f, 0.0f, 44.5f}, {-25.4f, 1.35f, 47.5f}, SURF_CONCRETE});
        ctx.addGap({{-34.0f, 2.35f, 44.0f}, {-26.0f, 6.6f, 48.0f}, "BUS SHELTER ROOF GAP", 850});

        // ---- V3 Dense Skate 3 Street-Flow Obstacles (Zero 25m Flat Concrete Deserts!) ----
        // 1) Bank-to-Ledge Granite Street Combo (X[-67.5, -52.0], Z[-2.3, +2.5], linking Triple-Set -> Spawn Plaza!)
        {
            addBankX(ctx, -67.5f, -63.0f, -1.5f, 2.5f, 0.0f, 0.80f, MAT_MARBLE_PLAZA, {0.97f, 0.95f, 0.91f}, false);
            ctx.addCopingLedge(-63.0f, -1.5f, -54.5f, 2.5f, 0.0f, 0.80f, MAT_MARBLE_PLAZA, true, EDGE_LEDGE);
            // Elevated waxed yellow upper ledge rail-box running along the North spine of the combo!
            ctx.addCopingLedge(-62.5f, -2.35f, -55.0f, -1.5f, 0.0f, 1.12f, MAT_CURB_YELLOW, true, EDGE_LEDGE);
            addBankX(ctx, -54.5f, -52.0f, -1.5f, 2.5f, 0.80f, 0.0f, MAT_MARBLE_PLAZA, {0.97f, 0.95f, 0.91f}, false);
            ctx.addGap({{-63.2f, 0.65f, -2.4f}, {-54.3f, 4.8f, 2.6f}, "CIVIC BANK TO LEDGE", 600});
        }

        // 2) Bump-to-Bar Kicker-Rail (X[-63.5, -53.0], Z[+9.6, +12.6], 11.4m clear of Spawn (-58, 24)!)
        {
            addBankX(ctx, -63.5f, -60.2f, 9.6f, 12.6f, 0.0f, 0.56f, MAT_MARBLE_PLAZA, {0.97f, 0.95f, 0.91f}, true);
            ctx.addSolid({{-60.6f, 0.0f, 9.6f}, {-60.2f, 0.44f, 12.6f}, SURF_CONCRETE});
            auto& yel = batcher.getAt(-60.3f, 11.1f, MAT_CURB_YELLOW, true, LOD_OBSTACLE);
            yel.setColor({1.0f, 0.96f, 0.88f}, 1.0f);
            yel.boxMinMax({-60.45f, 0.50f, 9.6f}, {-60.18f, 0.57f, 12.6f}, false, 0.95f);

            std::vector<Vec3> btbPts = {{-59.2f, 0.72f, 11.1f}, {-53.0f, 0.72f, 11.1f}};
            addChainedHandrail(ctx, btbPts, {0.0f, 0.0f}, 0.042f, EDGE_RAIL);
            ctx.addGap({{-60.2f, 0.50f, 9.4f}, {-58.6f, 4.6f, 12.8f}, "CIVIC BUMP TO BAR", 650});
        }

        // 3) Spawn Sightline Flatbar Rail (clear of Spawn (-58, 0, +24), invites instant opening trick!)
        {
            std::vector<Vec3> fp = {{-50.5f, 0.50f, 18.2f}, {-44.2f, 0.50f, 15.8f}};
            addChainedHandrail(ctx, fp, {0.0f, 0.0f}, 0.042f, EDGE_RAIL);
        }

        // 4) Manual Pad-to-Rail Combo Line (linking Twin Marble Manual Pads straight into East Plaza Rail!)
        ctx.addCopingLedge(-43.5f, 27.0f, -36.5f, 30.2f, 0.0f, 0.34f, MAT_MARBLE_PLAZA, true, EDGE_LEDGE);
        ctx.addCopingLedge(-33.5f, 27.0f, -26.0f, 30.2f, 0.0f, 0.56f, MAT_MARBLE_PLAZA, true, EDGE_LEDGE);
        {
            std::vector<Vec3> mpRail = {{-25.0f, 0.58f, 28.6f}, {-18.5f, 0.58f, 28.6f}};
            addChainedHandrail(ctx, mpRail, {0.0f, 0.0f}, 0.042f, EDGE_RAIL);
        }
        // 2-Tier Granite Manual Pad-to-Downrail bridging between Twin Pads (Z=30) & Bus Shelter (Z=44)!
        ctx.addCopingLedge(-39.0f, 35.4f, -33.5f, 38.2f, 0.0f, 0.32f, MAT_MARBLE_PLAZA, true, EDGE_LEDGE);
        ctx.addCopingLedge(-33.5f, 35.4f, -28.0f, 38.2f, 0.0f, 0.60f, MAT_MARBLE_PLAZA, true, EDGE_LEDGE);
        {
            std::vector<Vec3> drPts = {{-27.8f, 0.96f, 36.8f}, {-21.8f, 0.44f, 36.8f}};
            addChainedHandrail(ctx, drPts, {0.0f, 0.0f}, 0.042f, EDGE_RAIL);
        }

        // 5) East Civic Slanted Bank-to-Flatbar (fills empty East apron beside 12-Stair landing; clears AI Path 1!)
        {
            addBankZ(ctx, -19.2f, -16.2f, -13.5f, -10.5f, 0.0f, 0.64f, MAT_MARBLE_PLAZA, {0.97f, 0.95f, 0.91f}, true);
            ctx.addSolid({{-19.2f, 0.0f, -10.9f}, {-16.2f, 0.50f, -10.5f}, SURF_CONCRETE});
            std::vector<Vec3> ebPts = {{-17.7f, 0.64f, -9.5f}, {-17.7f, 0.64f, -5.8f}};
            addChainedHandrail(ctx, ebPts, {0.0f, 0.0f}, 0.042f, EDGE_RAIL);
        }

        // 6) 3-Segment Gently Curved East Plaza Rail (chained EDGE_RAIL!)
        {
            std::vector<Vec3> cp = {
                {-16.5f, 0.52f, 24.0f},
                {-14.5f, 0.52f, 29.5f},
                {-14.0f, 0.52f, 35.0f},
                {-15.5f, 0.52f, 40.5f}
            };
            addChainedHandrail(ctx, cp, {0.0f, 0.0f, 0.0f, 0.0f}, 0.042f, EDGE_RAIL);
        }

        // 7) South Plaza Urban Mural Alley Wall (MAT_GRAFFITI_4) + Waxed Red Bank-Curb (clears AI Path 3 X=-16.5!)
        {
            int cMur = spatialCell(-23.0f, 55.2f);
            auto& wall  = batcher.get(cMur, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);
            auto& graf4 = batcher.get(cMur, MAT_GRAFFITI_4, false, LOD_OBSTACLE);
            wall.setColor({0.88f, 0.87f, 0.84f}, 1.0f);
            wall.setUVScale(0.35f);
            wall.bevelBoxMinMax({-27.5f, 0.0f, 54.8f}, {-18.5f, 3.6f, 55.5f}, 0.04f, false, 0.74f);
            ctx.addSolid({{-27.5f, 0.0f, 54.8f}, {-18.5f, 3.6f, 55.5f}, SURF_CONCRETE});
            graf4.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            graf4.quadUV({-18.8f, 0.45f, 54.76f}, {-27.2f, 0.45f, 54.76f},
                         {-27.2f, 3.45f, 54.76f}, {-18.8f, 3.45f, 54.76f},
                         {0, 0, -1}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
            ctx.addCopingLedge(-27.3f, 53.95f, -18.7f, 54.8f, 0.0f, 0.42f, MAT_CURB_RED, true, EDGE_LEDGE);
        }

        // Waxed Red & Yellow Street Curbs
        ctx.addCopingLedge(-44.0f, 66.5f, -10.0f, 67.25f, 0.0f, 0.24f, MAT_CURB_RED,    false, EDGE_LEDGE);
        ctx.addCopingLedge(-73.5f,  1.0f, -72.75f, 19.0f, 0.0f, 0.24f, MAT_CURB_YELLOW, false, EDGE_LEDGE);
        ctx.addCopingLedge( -6.5f, 22.0f,  -5.75f, 42.0f, 0.0f, 0.24f, MAT_CURB_RED,    false, EDGE_LEDGE);

        // ---- Angled Yellow Skate 3 Pole Jams (6 punchy lines across Downtown!) ----
        world_props::addPoleJam(ctx, {-50.2f, 0.0f,  26.2f}, -0.35f, 1.02f); // 8.1m from Spawn right sightline!
        world_props::addPoleJam(ctx, {-68.5f, 0.0f,  16.5f},  0.25f, 1.05f); // Skate Shop -> Bump-to-Bar
        world_props::addPoleJam(ctx, {-67.5f, 0.0f, -14.5f},  0.10f, 1.08f); // Triple-Set landing jam
        world_props::addPoleJam(ctx, {-23.6f, 0.0f,   3.2f}, -1.20f, 1.05f); // Fountain East jam (clears AI Path 1)
        world_props::addPoleJam(ctx, {-39.5f, 0.0f,  40.5f},  0.00f, 1.00f); // Bus Shelter approach jam (clears AI Path 3)
        world_props::addPoleJam(ctx, {-26.0f, 0.0f,  51.4f},  0.00f, 1.08f); // Mural Alley jam

        // ---- Parked Street Cars along Downtown Curb Bays (Hippie-Jump / Gapable!) ----
        // South Curbside Bay (Z = 70.6, strictly north of Oceanview Blvd traffic lane Z[78,92]!)
        world_props::addParkedCar(ctx, {-41.0f, 0.0f,  70.6f}, 0.0f,      {0.92f, 0.42f, 0.14f}); // sunset orange
        world_props::addParkedCar(ctx, {-32.0f, 0.0f,  70.6f}, 0.0f,      {0.14f, 0.58f, 0.68f}); // ocean teal
        world_props::addParkedCar(ctx, {-22.5f, 0.0f,  70.6f}, PI,        {0.86f, 0.18f, 0.18f}); // cherry red
        world_props::addParkedCar(ctx, {-13.5f, 0.0f,  70.6f}, 0.0f,      {0.92f, 0.72f, 0.16f}); // california gold
        // West Curbside Bay (X = -78.8, strictly east of Carverton Ave traffic lane X[-98,-86]!)
        world_props::addParkedCar(ctx, {-78.8f, 0.0f, -26.5f}, PI * 0.5f, {0.92f, 0.92f, 0.90f}); // pearl white
        world_props::addParkedCar(ctx, {-78.8f, 0.0f, -15.8f}, PI * 0.5f, {0.16f, 0.28f, 0.52f}); // coastal navy

        // ---- Colorful California Café Umbrellas framing Storefronts & Fountain Patios ----
        world_props::addCafeUmbrella(ctx, {-72.8f, 0.0f,  -9.5f},  0.2f, {0.16f, 0.62f, 0.76f}); // ocean teal
        world_props::addCafeUmbrella(ctx, {-72.8f, 0.0f,  -3.5f}, -0.3f, {0.88f, 0.34f, 0.24f}); // terracotta coral
        world_props::addCafeUmbrella(ctx, {-72.8f, 0.0f,  27.5f},  0.5f, {0.92f, 0.74f, 0.18f}); // sunflower gold
        world_props::addCafeUmbrella(ctx, {-18.5f, 0.0f,   6.0f},  0.0f, {0.16f, 0.62f, 0.76f}); // fountain patio teal
        world_props::addCafeUmbrella(ctx, {-18.5f, 0.0f,  11.5f},  0.7f, {0.92f, 0.44f, 0.16f}); // fountain patio orange
        world_props::addCafeUmbrella(ctx, {-73.0f, 0.0f,  65.8f},  0.4f, {0.20f, 0.46f, 0.78f}); // amphitheater espresso
        world_props::addCafeUmbrella(ctx, {-54.8f, 0.0f,  65.8f}, -0.4f, {0.88f, 0.34f, 0.24f}); // amphitheater espresso
        world_props::addCafeUmbrella(ctx, {-13.6f, 0.0f,  51.2f},  0.3f, {0.92f, 0.74f, 0.18f}); // SE café patio
        world_props::addCafeUmbrella(ctx, {-13.6f, 0.0f,  61.2f},  0.9f, {0.16f, 0.62f, 0.76f}); // SE café patio

        // ---- Grindable Chrome Bike Racks, Street Trash Bins & Electrical Boxes ----
        world_props::addBikeRack(ctx, {-73.2f, 0.0f,  13.5f}, PI * 0.5f); // outside Skate Shop
        world_props::addBikeRack(ctx, {-49.8f, 0.0f,  -4.5f}, 0.0f);      // west civic promenade (clears AI Path 1)
        world_props::addBikeRack(ctx, {-22.5f, 0.0f,  24.8f}, 0.0f);      // east plaza tech line
        world_props::addBikeRack(ctx, {-47.2f, 0.0f,  56.5f}, PI * 0.5f); // amphitheater east walk
        world_props::addBikeRack(ctx, {-13.5f, 0.0f,  64.5f}, 0.0f);      // SE storefront

        world_props::addTrashBin(ctx, {-73.0f, 0.0f,   2.0f}, 0.0f);
        world_props::addTrashBin(ctx, {-47.2f, 0.0f,  16.2f}, 0.0f);
        world_props::addTrashBin(ctx, {-22.2f, 0.0f,  16.5f}, 0.0f);
        world_props::addTrashBin(ctx, {-41.2f, 0.0f,  46.8f}, 0.0f);
        world_props::addTrashBin(ctx, {-19.0f, 0.0f,  46.8f}, 0.0f);
        world_props::addTrashBin(ctx, {-46.5f, 0.0f,  65.5f}, 0.0f);
        world_props::addTrashBin(ctx, {-13.8f, 0.0f,  45.5f}, 0.0f);
        world_props::addTrashBin(ctx, {-55.0f, 0.0f, -40.5f}, 0.0f);

        world_props::addElectricalBox(ctx, {-74.6f, 0.0f, -13.0f}, PI * 0.5f);
        world_props::addElectricalBox(ctx, {-13.8f, 0.0f, -11.5f}, 0.0f);
        world_props::addElectricalBox(ctx, { -4.8f, 0.0f,  17.5f}, 0.0f);
        world_props::addElectricalBox(ctx, {-55.0f, 0.0f,  70.5f}, 0.0f);
        world_props::addElectricalBox(ctx, {-13.5f, 0.0f,  48.0f}, PI * 0.5f);

        // ---- Crisp Painted Pedestrian Crosswalks aligned cleanly with arterial curb-cuts ----
        world_props::addCrosswalk(ctx, {-82.3f, 0.014f,  31.8f}, -PI * 0.5f,  4.8f, 2.8f); // Carverton Ave South
        world_props::addCrosswalk(ctx, {-82.3f, 0.014f, -29.6f}, -PI * 0.5f,  4.6f, 2.8f); // Carverton Ave North
        world_props::addCrosswalk(ctx, {-30.0f, 0.014f, -50.2f},  0.0f,      10.0f, 2.8f); // Memorial Way Civic
        world_props::addCrosswalk(ctx, { -4.0f, 0.014f,  24.5f}, -PI * 0.5f,  9.0f, 2.8f); // Parkway Promenade
        world_props::addCrosswalk(ctx, {-31.0f, 0.014f,  74.0f},  0.0f,      10.0f, 2.8f); // Oceanview Blvd South
        world_props::addCrosswalk(ctx, {-33.0f, 0.014f,  23.2f},  0.0f,       9.0f, 2.4f); // Interior Plaza crossing

        // ---- Newsstands (3 colorful downtown corners) ----
        world_props::addNewsstand(batcher, world, -1, {-73.0f, 0.0f, 21.2f}, -PI * 0.5f, {0.86f, 0.22f, 0.18f});
        world_props::addNewsstand(batcher, world, -1, {-38.2f, 0.0f, 52.5f},  0.0f,      {0.18f, 0.44f, 0.78f});
        world_props::addNewsstand(batcher, world, -1, { -8.5f, 0.0f, 44.5f},  PI * 0.5f, {0.90f, 0.68f, 0.16f});

        // ---- Slalom Street Bollards (Promenade slalom run + Skate Shop frontage) ----
        for (int i = 0; i < 8; i++) {
            world_props::addBollard(batcher, world, -1, {-45.2f, 0.0f, 34.0f + i * 3.2f}, 0.88f, (i % 2 == 0));
        }
        for (int i = 0; i < 5; i++) {
            world_props::addBollard(batcher, world, -1, {-71.4f, 0.0f, 4.0f + i * 3.0f}, 0.86f, true);
        }

        // ---- Skate Benches, Lush Brick Planters w/ Deciduous Trees, Hydrants & Coastal Palms ----
        world_props::addSkateBench(batcher, world, -1, {-48.5f, 0.0f,  8.5f}, -PI * 0.5f, 2.5f, true);
        world_props::addSkateBench(batcher, world, -1, {-48.5f, 0.0f, 14.5f}, -PI * 0.5f, 2.5f, true);
        world_props::addSkateBench(batcher, world, -1, {-20.5f, 0.0f, 12.0f},  PI * 0.5f, 2.5f, true);
        world_props::addSkateBench(batcher, world, -1, {-44.0f, 0.0f, 59.5f},  0.0f,      2.6f, true);
        world_props::addSkateBench(batcher, world, -1, {-36.0f, 0.0f, 59.5f},  0.0f,      2.6f, true);
        world_props::addSkateBench(batcher, world, -1, {-24.0f, 0.0f, 59.5f},  0.0f,      2.6f, true);
        world_props::addSkateBench(batcher, world, -1, {-70.0f, 0.0f, -8.5f},  0.0f,      2.4f, true);
        world_props::addSkateBench(batcher, world, -1, {-54.0f, 0.0f, -8.5f},  0.0f,      2.4f, true);

        // Brick Tree Planters (original 6 + 3 extra lush downtown planters, strictly clear of AI Paths!)
        world_props::addBrickPlanter(batcher, world, -1, {-47.5f, 0.0f,   1.5f}, 1.7f, 1.7f, 0.56f, true, 101);
        world_props::addBrickPlanter(batcher, world, -1, {-19.5f, 0.0f,   1.5f}, 1.7f, 1.7f, 0.56f, true, 102);
        world_props::addBrickPlanter(batcher, world, -1, {-19.5f, 0.0f,  21.5f}, 1.7f, 1.7f, 0.56f, true, 103);
        world_props::addBrickPlanter(batcher, world, -1, {-77.0f, 0.0f, -20.0f}, 1.8f, 1.8f, 0.58f, true, 104);
        world_props::addBrickPlanter(batcher, world, -1, {-13.8f, 0.0f,  56.2f}, 1.5f, 1.5f, 0.56f, true, 105);
        world_props::addBrickPlanter(batcher, world, -1, {-76.0f, 0.0f,  70.0f}, 1.8f, 1.8f, 0.56f, true, 106);
        world_props::addBrickPlanter(batcher, world, -1, {-47.5f, 0.0f, -12.0f}, 1.6f, 1.6f, 0.54f, true, 107);
        world_props::addBrickPlanter(batcher, world, -1, {-20.5f, 0.0f,  41.2f}, 1.5f, 1.5f, 0.54f, true, 108);
        world_props::addBrickPlanter(batcher, world, -1, {-30.0f, 0.0f,  63.2f}, 1.6f, 1.6f, 0.54f, true, 109);

        // Fire Hydrants
        world_props::addFireHydrant(batcher, world, -1, {-73.2f, 0.0f,  24.5f});
        world_props::addFireHydrant(batcher, world, -1, {-10.5f, 0.0f,  67.8f});
        world_props::addFireHydrant(batcher, world, -1, {-55.4f, 0.0f, -49.5f});

        // California Palm Trees & Civic Deciduous Trees framing Downtown (shifted cleanly off storefronts & rooftop alleys!)
        world_props::addPalmTree(batcher, -1, {-74.2f, 0.0f, -15.5f}, 10.6f, 0.5f, 1.2f, 1101);
        world_props::addPalmTree(batcher, -1, {-83.0f, 0.0f,  31.4f}, 11.2f, 0.8f, 1.3f, 1102);
        world_props::addPalmTree(batcher, -1, {-83.0f, 0.0f,  66.5f}, 10.4f, 1.2f, 1.1f, 1103);
        world_props::addPalmTree(batcher, -1, {-52.0f, 0.0f,  72.5f}, 11.5f, 1.4f, 1.4f, 1104);
        world_props::addPalmTree(batcher, -1, {-18.0f, 0.0f,  72.5f}, 10.9f, 1.7f, 1.2f, 1105);
        world_props::addPalmTree(batcher, -1, { -4.8f, 0.0f,  46.2f}, 11.0f, 2.2f, 1.1f, 1106);
        world_props::addPalmTree(batcher, -1, { -5.0f, 0.0f, -26.0f}, 10.5f, 2.5f, 1.2f, 1107);
        world_props::addPalmTree(batcher, -1, {-55.6f, 0.0f, -45.2f}, 11.4f, 0.6f, 1.0f, 1108);
        world_props::addDeciduousTree(batcher, -1, {-82.5f, 0.0f, 48.0f}, 1.15f, 1120);
        world_props::addDeciduousTree(batcher, -1, {-46.5f, 0.0f, 69.5f}, 1.10f, 1121);

        // Warm Downtown Streetlights + Colorful Event Banners & Sponsor Flags
        world_props::addStreetlight(batcher, world, -1, {-83.2f, 0.0f, -15.5f},  0.0f,      6.8f, false);
        world_props::addStreetlight(batcher, world, -1, {-83.2f, 0.0f,  38.0f},  0.0f,      6.8f, false);
        world_props::addStreetlight(batcher, world, -1, { -4.5f, 0.0f,  32.0f},  PI,        6.8f, false);
        world_props::addStreetlight(batcher, world, -1, {-22.0f, 0.0f,  72.5f}, -PI * 0.5f, 6.8f, false);
        world_props::addStreetlight(batcher, world, -1, {-49.5f, 0.0f,  29.5f},  0.0f,      6.6f, false);
        world_props::addStreetlight(batcher, world, -1, {-21.0f, 0.0f,  34.0f},  PI,        6.6f, false);
        world_props::addStreetlight(batcher, world, -1, {-64.0f, 0.0f, -15.5f},  PI * 0.5f, 6.6f, false);
        world_props::addStreetlight(batcher, world, -1, {-30.0f, 0.0f,  41.2f},  PI * 0.5f, 6.6f, false);

        world_props::addSponsorBanner(batcher, -1, {-30.0f, 2.66f, -40.5f}, 0.0f, 6.8f, 2.0f, 3.4f, MAT_BANNER_1);
        world_props::addPoleFlag(batcher, -1, {-43.2f, 2.16f, -18.8f}, 0.3f, 5.4f, MAT_BANNER_1);
        world_props::addPoleFlag(batcher, -1, {-16.8f, 2.16f, -18.8f}, 0.3f, 5.4f, MAT_BANNER_2);
        world_props::addPoleFlag(batcher, -1, {-72.0f, 0.00f,  17.8f}, 0.5f, 5.6f, MAT_BANNER_2);
        world_props::addPoleFlag(batcher, -1, {-46.0f, 0.00f,  32.5f}, 0.2f, 5.6f, MAT_BANNER_1);
        world_props::addPoleFlag(batcher, -1, {-13.5f, 0.00f,  49.5f}, 0.8f, 5.6f, MAT_BANNER_2);

        // ---- 4 Registered District 1 Floodlights (exact coordinates from #58 / #69) ----
        // Grounded visual towers placed cleanly outside skate runways; exact point-light coords registered.
        world_props::addFloodlightTower(batcher, world, -1, {-42.8f, 2.16f, -24.5f},  0.05f,  9.6f, false);
        world_props::addFloodlightTower(batcher, world, -1, {-73.0f, 0.00f, -22.0f},  0.10f, 11.2f, false);
        world_props::addFloodlightTower(batcher, world, -1, {-43.2f, 0.00f,  12.0f},  0.00f, 10.2f, false);
        world_props::addFloodlightTower(batcher, world, -1, {-78.5f, 0.00f,  34.0f},  0.78f, 10.8f, false);
        ctx.addFloodlight({-30.0f, 11.0f, -24.0f});
        ctx.addFloodlight({-64.0f, 10.5f, -22.0f});
        ctx.addFloodlight({-33.0f,  9.5f,  12.0f});
        ctx.addFloodlight({-64.0f, 10.0f,  48.0f});
    }

    // ------------------------------------------------------------------------
    // 1F. V4 WALKABLE / SKATABLE DOWNTOWN ROOFTOP ACCESS STAIRS, 3-BUILDING
    //     ROOFTOP LINE, MID-RISE SKYBRIDGE GAP & SECRET SPOT #1!
    //     Walk up on foot (F) right from the Carverton Skate Shop alley onto
    //     the rooftops, gap across the Skybridge, or Caveman drop into Plaza!
    // ------------------------------------------------------------------------
    {
        int cRoof = spatialCell(-79.5f, 12.0f);
        auto& conc  = batcher.get(cRoof, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
        auto& steel = batcher.get(cRoof, MAT_METAL_STEEL, true, LOD_OBSTACLE);
        auto& chrom = batcher.get(cRoof, MAT_METAL_CHROME, true, LOD_OBSTACLE);
        auto& skW   = batcher.get(cRoof, MAT_SKATELITE, true, LOD_OBSTACLE);
        auto& yel   = batcher.get(cRoof, MAT_CURB_YELLOW, true, LOD_OBSTACLE);

        const float yShop = 8.10f; // Carverton Skate Shop roof deck (X[-83.7, -77.0], Z[3.0, 17.0])
        const float yS2   = 8.68f; // South Storefront #2 roof deck  (X[-83.3, -76.2], Z[20.25, 30.6])
        const float yS1   = 9.48f; // North Storefront #1 roof deck  (X[-83.5, -76.2], Z[-12.8, 0.0])

        // 1) Switchback Steel & Concrete Rooftop Access Staircase inside Alley Z[17.1, 20.15]
        //    Flight 1 (Z[18.65, 20.10]): X=-74.8 -> -81.8 (y = 0.00 -> 4.20m, 14 steps x 0.30m rise!)
        //    Mid Switchback Landing (X[-83.5, -81.8], Z[17.15, 20.10], y = 4.20m)
        //    Flight 2 (Z[17.15, 18.55]): X=-81.8 -> -75.8 (y = 4.20 -> 8.10m, 13 steps x 0.30m rise!)
        const float yMid = 4.20f;
        conc.setColor({0.92f, 0.91f, 0.87f}, 1.0f);
        conc.setUVScale(0.45f);
        steel.setColor({0.26f, 0.30f, 0.36f}, 1.0f);
        steel.setUVScale(0.6f);
        chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);

        // Flight 1 climbing West (-X)
        const int nF1 = 14;
        const float f1X0 = -74.8f, f1X1 = -81.8f;
        const float f1Run = (f1X0 - f1X1) / (float)nF1; // 0.50m
        const float f1Rise = yMid / (float)nF1;         // 0.30m (< World::STEP & STEP_WALK!)
        for (int i = 0; i < nF1; i++) {
            float xa = f1X0 - (i + 1) * f1Run;
            float xb = f1X0 - i * f1Run;
            float ty = (i + 1) * f1Rise;
            conc.bevelBoxMinMax({xa, ty - 0.14f, 18.68f}, {xb + 0.04f, ty, 20.08f}, 0.015f, true, 0.82f);
            ctx.addSolid({{xa, ty - 0.24f, 18.68f}, {xb + 0.04f, ty, 20.08f}, SURF_CONCRETE});
        }
        steel.cylinder({f1X0, 0.0f, 18.70f}, {f1X1, yMid, 18.70f}, 0.055f, 6, true);
        steel.cylinder({f1X0, 0.0f, 20.06f}, {f1X1, yMid, 20.06f}, 0.055f, 6, true);
        // Sloped Flight 1 chrome handrail
        addChainedHandrail(ctx, {{f1X0, 0.82f, 18.72f}, {f1X1, yMid + 0.82f, 18.72f}}, {0.0f, yMid}, 0.036f, EDGE_RAIL);

        // Mid Switchback Landing (y = 4.20m) + 2 support columns down to ground
        conc.bevelBoxMinMax({-83.5f, yMid - 0.24f, 17.15f}, {-81.75f, yMid, 20.10f}, 0.025f, true, 0.80f);
        ctx.addSolid({{-83.5f, yMid - 0.24f, 17.15f}, {-81.75f, yMid, 20.10f}, SURF_CONCRETE});
        steel.cylinder({-83.3f, 0.0f, 17.30f}, {-83.3f, yMid - 0.20f, 17.30f}, 0.10f, 8, true);
        steel.cylinder({-83.3f, 0.0f, 19.95f}, {-83.3f, yMid - 0.20f, 19.95f}, 0.10f, 8, true);
        ctx.addDeckRail({-83.4f, yMid, 17.20f}, {-83.4f, yMid, 20.05f}, 1.02f, false, LOD_OBSTACLE);

        // Flight 2 climbing East (+X) from Mid Landing (4.20m) -> Skate Shop Roof (8.10m)
        const int nF2 = 13;
        const float f2X0 = -81.75f, f2X1 = -75.77f;
        const float f2Run = (f2X1 - f2X0) / (float)nF2; // 0.46m
        const float f2Rise = (yShop - yMid) / (float)nF2; // 0.30m!
        for (int i = 0; i < nF2; i++) {
            float xa = f2X0 + i * f2Run;
            float xb = f2X0 + (i + 1) * f2Run;
            float ty = yMid + (i + 1) * f2Rise;
            conc.bevelBoxMinMax({xa - 0.04f, ty - 0.14f, 17.18f}, {xb, ty, 18.55f}, 0.015f, true, 0.84f);
            ctx.addSolid({{xa - 0.04f, ty - 0.24f, 17.18f}, {xb, ty, 18.55f}, SURF_CONCRETE});
        }
        steel.cylinder({f2X0, yMid, 17.20f}, {f2X1, yShop, 17.20f}, 0.055f, 6, true);
        steel.cylinder({f2X0, yMid, 18.52f}, {f2X1, yShop, 18.52f}, 0.055f, 6, true);
        addChainedHandrail(ctx, {{f2X0, yMid + 0.82f, 18.48f}, {f2X1, yShop + 0.82f, 18.48f}}, {yMid, yShop}, 0.036f, EDGE_RAIL);

        // Upper Rooftop Entry Platform stepping flush past Flight 2 top step (X=-75.77) onto Skate Shop Roof (y = 8.10m)
        // L-shaped landing clears Flight 2 stairs (Z[17.18,18.55], X<-75.8) completely -> 0.30m max step everywhere!
        conc.bevelBoxMinMax({-75.82f, yShop - 0.22f, 17.16f}, {-74.50f, yShop, 18.60f}, 0.025f, true, 0.84f);
        ctx.addSolid({{-75.82f, yShop - 0.22f, 17.16f}, {-74.50f, yShop, 18.60f}, SURF_CONCRETE});
        conc.bevelBoxMinMax({-77.20f, yShop - 0.22f, 15.80f}, {-74.50f, yShop, 17.16f}, 0.025f, true, 0.84f);
        ctx.addSolid({{-77.20f, yShop - 0.22f, 15.80f}, {-74.50f, yShop, 17.16f}, SURF_CONCRETE});
        steel.cylinder({-74.65f, 0.0f, 18.45f}, {-74.65f, yShop - 0.20f, 18.45f}, 0.10f, 8, true);
        steel.cylinder({-74.65f, 0.0f, 16.00f}, {-74.65f, yShop - 0.20f, 16.00f}, 0.10f, 8, true);
        ctx.addDeckRail({-74.58f, yShop, 15.9f}, {-74.58f, yShop, 18.55f}, 1.02f, false, LOD_OBSTACLE);
        // Subtle glowing yellow/white rooftop-access beacon sign at alley mouth so players spot the stairs!
        yel.setColor({1.0f, 0.88f, 0.22f}, 1.0f);
        yel.boxMinMax({-75.0f, 2.35f, 18.55f}, {-74.75f, 2.85f, 20.15f}, true, 0.95f);

        // 2) Flush Skateable Rooftop Concrete Terrace Slabs + Grindable Parapets on All 3 Mid-Rise Roofs!
        auto addRoofTerrace = [&](float x0, float z0, float x1, float z1, float ry) {
            conc.setColor({0.90f, 0.89f, 0.85f}, 1.0f);
            conc.bevelBoxMinMax({x0, ry - 0.30f, z0}, {x1, ry, z1}, 0.03f, false, 0.86f);
            ctx.addSolid({{x0, ry - 0.35f, z0}, {x1, ry, z1}, SURF_CONCRETE});
            // Grindable East rooftop Caveman-drop coping lip overlooking Downtown Plaza!
            chrom.boxMinMax({x1 - 0.04f, ry - 0.01f, z0 + 0.4f}, {x1 + 0.02f, ry + 0.02f, z1 - 0.4f}, false, 0.96f);
            ctx.addEdge({{x1, ry + 0.02f, z0 + 0.4f}, {x1, ry + 0.02f, z1 - 0.4f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
            // West safety guardrail overlooking Carverton Ave
            ctx.addDeckRail({x0 + 0.18f, ry, z0 + 0.3f}, {x0 + 0.18f, ry, z1 - 0.3f}, 1.02f, true, LOD_OBSTACLE);
        };
        addRoofTerrace(-83.7f,   3.0f, -77.0f, 17.0f, yShop);
        addRoofTerrace(-83.3f,  20.25f, -76.2f, 30.6f, yS2);
        addRoofTerrace(-83.5f, -12.8f, -76.2f,  0.0f, yS1);

        // 3) South Rooftop Skybridge Connector (Skate Shop y=8.10 -> Storefront #2 y=8.68 across Z[17.0, 20.25])
        {
            const float sx0 = -82.2f, sx1 = -79.2f, sz0 = 16.95f, sz1 = 20.30f;
            Vec3 sSlope = Vec3(0.0f, yS2 - yShop, sz1 - sz0).normalized();
            Vec3 sUp = Vec3(1, 0, 0).cross(sSlope).normalized();
            if (sUp.y < 0.0f) sUp = -sUp;
            float sLen = std::hypot(sz1 - sz0, yS2 - yShop);
            conc.setColor({0.92f, 0.91f, 0.88f}, 1.0f);
            conc.orientedBox({0.5f * (sx0 + sx1), 0.5f * (yShop + yS2) - 0.14f, 0.5f * (sz0 + sz1)},
                             {1, 0, 0}, sUp, sSlope, {0.5f * (sx1 - sx0), 0.14f, sLen * 0.5f}, true, 0.82f);
            ctx.addHF(sx0, sz0, sx1, sz1, HF_LINEAR_Z, yShop, yS2, 0.0f, SURF_CONCRETE, false);
            steel.orientedBox({sx0 - 0.08f, 0.5f * (yShop + yS2) - 0.16f, 0.5f * (sz0 + sz1)},
                              {1, 0, 0}, sUp, sSlope, {0.08f, 0.18f, sLen * 0.5f}, true, 0.80f);
            steel.orientedBox({sx1 + 0.08f, 0.5f * (yShop + yS2) - 0.16f, 0.5f * (sz0 + sz1)},
                              {1, 0, 0}, sUp, sSlope, {0.08f, 0.18f, sLen * 0.5f}, true, 0.80f);
            addChainedHandrail(ctx, {{sx0 + 0.08f, yShop + 0.92f, sz0}, {sx0 + 0.08f, yS2 + 0.92f, sz1}},
                               {yShop, yS2}, 0.040f, EDGE_RAIL);
            addChainedHandrail(ctx, {{sx1 - 0.08f, yShop + 0.92f, sz0}, {sx1 - 0.08f, yS2 + 0.92f, sz1}},
                               {yShop, yS2}, 0.040f, EDGE_RAIL);
            // Storefront #2 South Return Quarterpipe + East Caveman Launch Kicker overlooking Spawn Plaza!
            skW.setColor({0.98f, 0.94f, 0.87f}, 1.0f);
            skW.setUVScale(0.36f);
            skW.quarterPipe({-79.8f, yS2, 27.8f}, {0.0f, 0.0f, 1.0f}, 5.8f, 2.4f, 1.35f, 14, 0.94f, 0.4f, true, true);
            ctx.addHF(-82.7f, 27.8f, -76.9f, 30.2f, HF_QP_POS_Z, yS2, 1.35f, 0.94f, SURF_WOOD, true);
            chrom.cylinder({-82.7f, yS2 + 1.38f, 30.2f}, {-76.9f, yS2 + 1.38f, 30.2f}, 0.044f, 10, true);
            ctx.addEdge({{-82.7f, yS2 + 1.39f, 30.2f}, {-76.9f, yS2 + 1.39f, 30.2f}, {0.0f, 0.92f, -0.39f}, EDGE_COPING, -1, -1});
            addBankX(ctx, -78.6f, -76.2f, 22.8f, 26.6f, yS2, yS2 + 0.72f, MAT_SKATELITE, {0.98f, 0.94f, 0.87f}, true, SURF_WOOD);
            ctx.addGap({{-76.4f, 2.5f, 21.5f}, {-69.0f, 13.5f, 28.0f}, "ROOFTOP CAVEMAN DROP", 1150});
        }

        // 4) Iconic North Mid-Rise Rooftop Skybridge & Gap (Storefront #1 y=9.48 <-> Skate Shop y=8.10 across Z[0, 3])
        {
            // West Walkable/Grindable Steel Truss Skybridge Catwalk (X[-82.8, -80.4], Z[-0.05, 3.05])
            const float bx0 = -82.8f, bx1 = -80.4f, bz0 = -0.05f, bz1 = 3.05f;
            Vec3 slopeD = Vec3(0.0f, yShop - yS1, bz1 - bz0).normalized();
            Vec3 bUp = Vec3(1, 0, 0).cross(slopeD).normalized();
            if (bUp.y < 0.0f) bUp = -bUp;
            float bLen = std::hypot(bz1 - bz0, yS1 - yShop);
            steel.orientedBox({0.5f * (bx0 + bx1), 0.5f * (yS1 + yShop) - 0.14f, 0.5f * (bz0 + bz1)},
                              {1, 0, 0}, bUp, slopeD, {0.5f * (bx1 - bx0), 0.14f, bLen * 0.5f}, true, 0.82f);
            ctx.addHF(bx0, bz0, bx1, bz1, HF_LINEAR_Z, yS1, yShop, 0.0f, SURF_METAL, false);
            // Overhead steel portal truss arch framing the iconic Downtown Skybridge!
            steel.trussSpan({bx0, yS1 + 2.4f, 1.50f}, {-76.8f, yS1 + 2.4f, 1.50f}, 0.55f, 0.65f, 5, 0.06f, 0.03f);
            addChainedHandrail(ctx, {{bx0 + 0.08f, yS1 + 0.95f, bz0}, {bx0 + 0.08f, yShop + 0.95f, bz1}},
                               {yS1, yShop}, 0.042f, EDGE_RAIL);
            addChainedHandrail(ctx, {{bx1 - 0.08f, yS1 + 0.95f, bz0}, {bx1 - 0.08f, yShop + 0.95f, bz1}},
                               {yS1, yShop}, 0.042f, EDGE_RAIL);

            // East Twin Opposing Rooftop Launch Kickers across the 3m Open Skybridge Gap (X[-79.8, -77.1])!
            addBankZ(ctx, -79.8f, -77.1f, -2.6f, 0.0f, yS1, yS1 + 0.85f, MAT_SKATELITE, {0.98f, 0.94f, 0.87f}, true, SURF_WOOD);
            addBankZ(ctx, -79.8f, -77.1f,  3.0f, 5.8f, yShop + 1.05f, yShop, MAT_SKATELITE, {0.98f, 0.94f, 0.87f}, true, SURF_WOOD);
            yel.boxMinMax({-79.8f, yS1 + 0.78f, -0.22f}, {-77.1f, yS1 + 0.87f, 0.02f}, false, 0.96f);
            yel.boxMinMax({-79.8f, yShop + 0.98f, 2.98f}, {-77.1f, yShop + 1.07f, 3.22f}, false, 0.96f);

            // North Storefront #1 Return Quarterpipe (Z[-12.6, -10.0]) so you can session the whole rooftop back-and-forth!
            skW.quarterPipe({-79.8f, yS1, -10.0f}, {0.0f, 0.0f, -1.0f}, 6.0f, 2.4f, 1.40f, 14, 0.94f, 0.4f, true, true);
            ctx.addHF(-82.8f, -12.4f, -76.8f, -10.0f, HF_QP_NEG_Z, yS1, 1.40f, 0.94f, SURF_WOOD, true);
            chrom.cylinder({-82.8f, yS1 + 1.43f, -12.4f}, {-76.8f, yS1 + 1.43f, -12.4f}, 0.044f, 10, true);
            ctx.addEdge({{-82.8f, yS1 + 1.44f, -12.4f}, {-76.8f, yS1 + 1.44f, -12.4f}, {0.0f, 0.92f, 0.39f}, EDGE_COPING, -1, -1});

            ctx.addGap({{-80.2f, 8.2f, -0.2f}, {-76.6f, 15.5f, 3.2f}, "DOWNTOWN ROOFTOP SKYBRIDGE", 1350});

            // V4 Secret Spot #1 (Golden Skate Deck perched right on the elevated Downtown Rooftop Skybridge!)
            ctx.addSecretSpot({-81.6f, 9.15f, 1.50f},
                              "DOWNTOWN ROOFTOP SKYBRIDGE",
                              "Climb the Skate Shop alley stairs on foot (F) to the mid-rise skybridge",
                              0, 5000);
        }
    }

    dressPlazaLot(ctx, WorldLayout::D1_X0, WorldLayout::D1_Z0, WorldLayout::D1_X1, WorldLayout::D1_Z1,
                  {-30.0f, -6.0f, 24.0f, 70.0f}, {-70.0f, -34.0f, -18.0f}, {-58.0f, 24.0f, 14.0f}, 9107u, 8);
}

// ============================================================================
// DISTRICT 2: UNIVERSITY DISTRICT & THE CONCRETE DITCH (X[-86, +82], Z[-146, -64])
// ============================================================================

void buildDistrict2UniversityAndDitch(WorldBuildContext& ctx) {
    World& world = ctx.world;
    ParkBatcher& batcher = ctx.batcher;

    // ------------------------------------------------------------------------
    // 2A. WEST CAMPUS QUAD (X[-86, -8], Z[-146, -64])
    //     3-Tier Terraced Limestone Quad (0 -> 1.80 -> 3.60m), 8- & 10-Stairs,
    //     Curved Granite Hubba, Warm Brick Halls & 28m Campus Clocktower
    // ------------------------------------------------------------------------
    {
        const float midH = 1.80f;
        const float topH = 3.60f;
        int cUni = spatialCell(-48.0f, -108.0f);

        auto& marble = batcher.get(cUni, MAT_MARBLE_PLAZA, true, LOD_MACRO);
        auto& obst   = batcher.get(cUni, MAT_MARBLE_PLAZA, true, LOD_OBSTACLE);
        auto& grass  = batcher.get(cUni, MAT_GRASS, false, LOD_MACRO);
        auto& chrom  = batcher.get(cUni, MAT_METAL_CHROME, true, LOD_OBSTACLE);
        auto& yellow = batcher.get(cUni, MAT_CURB_YELLOW, true, LOD_OBSTACLE);

        // Mid Campus Terrace (X[-78, -14], Z[-112, -84], y = 1.80m)
        marble.setColor({0.95f, 0.92f, 0.86f}, 1.0f);
        marble.setUVScale(0.28f);
        marble.bevelBoxMinMax({-78.0f, 0.0f, -112.0f}, {-14.0f, midH, -84.0f}, 0.045f, false, 0.72f);
        ctx.addSolid({{-78.0f, 0.0f, -112.0f}, {-14.0f, midH, -84.0f}, SURF_CONCRETE});

        // Upper Clocktower Terrace (X[-78, -14], Z[-140, -112], y = 3.60m)
        marble.bevelBoxMinMax({-78.0f, 0.0f, -140.0f}, {-14.0f, topH, -112.0f}, 0.045f, false, 0.72f);
        ctx.addSolid({{-78.0f, 0.0f, -140.0f}, {-14.0f, topH, -112.0f}, SURF_CONCRETE});

        // Iconic 28m Campus Clocktower at (-48.0, 3.60, -134.0) (exact coords from #58/#69!)
        world_props::addClocktower(batcher, world, spatialCell(-48.0f, -134.0f),
                                   {-48.0f, topH, -134.0f}, 28.0f);

        // Warm Brick University Halls framing West, North-West, North-East & East Quad
        addCampusHall(ctx, -85.5f, -138.0f, -78.0f, -86.0f, 0.0f, 13.5f, false, true);  // Founders Library (West)
        addCampusHall(ctx, -77.0f, -145.5f, -56.0f, -138.5f, topH, 12.0f, true, false); // North-West Hall
        addCampusHall(ctx, -40.0f, -145.5f, -18.0f, -138.5f, topH, 12.0f, true, false); // North-East Hall
        addCampusHall(ctx, -14.0f, -138.0f,  -7.5f, -106.0f, 0.0f, 12.5f, true, false); // East Science Hall

        // Grindable Limestone Portico Ledges along Founders Library & Upper Terrace edges
        ctx.addCopingLedge(-77.8f, -108.0f, -76.4f, -88.0f, midH, midH + 0.46f, MAT_MARBLE_PLAZA, true, EDGE_LEDGE);
        ctx.addEdge({{-78.0f, topH + 0.01f, -112.0f}, {-56.5f, topH + 0.01f, -112.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        ctx.addEdge({{-39.5f, topH + 0.01f, -112.0f}, {-27.0f, topH + 0.01f, -112.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        ctx.addEdge({{-70.0f, midH + 0.01f,  -84.0f}, {-63.0f, midH + 0.01f,  -84.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        ctx.addEdge({{-24.2f, midH + 0.01f,  -84.0f}, {-20.5f, midH + 0.01f,  -84.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});

        // ---- Wide 8-Stair Limestone Set (Upper 3.60m -> Mid 1.80m, X[-55, -41], Z[-112, -108.16]) ----
        {
            const float s8x0 = -55.0f, s8x1 = -41.0f, s8cx = -48.0f, s8z0 = -112.0f;
            const int n8 = 8;
            const float r8 = (topH - midH) / (float)n8; // 0.225m
            const float d8 = 0.48f;                     // 3.84m run
            obst.setColor({0.96f, 0.94f, 0.89f}, 1.0f);
            obst.setUVScale(0.42f);
            obst.staircase({s8cx, topH, s8z0}, {0, 0, 1}, s8x1 - s8x0, n8, r8, d8, true, midH);
            for (int i = 0; i < n8; i++) {
                float za = s8z0 + i * d8;
                float ty = topH - (i + 1) * r8;
                if (ty > midH + 0.02f) {
                    ctx.addSolid({{s8x0, midH, za}, {s8x1, ty, za + d8}, SURF_CONCRETE});
                }
            }
            // Twin 3-segment chained handrails on the 8-Stair
            for (float rx : {-51.2f, -44.8f}) {
                std::vector<Vec3> pts = {
                    {rx, topH + 0.70f, s8z0 - 1.4f},
                    {rx, topH + 0.70f, s8z0},
                    {rx, midH + 0.70f, s8z0 + n8 * d8},
                    {rx, midH + 0.70f, s8z0 + n8 * d8 + 1.2f}
                };
                addChainedHandrail(ctx, pts, {topH, topH, midH, midH}, 0.042f, EDGE_RAIL);
            }
            // Flanking sloped limestone ledges on the 8-Stair
            for (int side : {-1, 1}) {
                float hx0 = (side < 0) ? (s8x0 - 1.25f) : (s8x1 + 0.10f);
                float hx1 = (side < 0) ? (s8x0 - 0.10f) : (s8x1 + 1.25f);
                float hcx = 0.5f * (hx0 + hx1);
                float run = n8 * d8 + 0.36f;
                obst.bevelBoxMinMax({hx0, midH, s8z0 - 1.2f}, {hx1, topH + 0.36f, s8z0}, 0.025f, false, 0.76f);
                obst.boxMinMax({hx0, midH, s8z0}, {hx1, midH + 0.36f, s8z0 + run}, false, 0.74f);
                obst.bank({hcx, midH + 0.36f, s8z0 + run}, {0, 0, -1}, hx1 - hx0, run, topH - midH, true, true);
                ctx.addSolid({{hx0, midH, s8z0 - 1.2f}, {hx1, topH + 0.36f, s8z0}, SURF_CONCRETE});
                ctx.addHF(hx0, s8z0, hx1, s8z0 + run, HF_LINEAR_Z, topH + 0.36f, midH + 0.36f, 0.0f, SURF_CONCRETE, false);
                float ex = (side < 0) ? (hx1 - 0.03f) : (hx0 + 0.03f);
                std::vector<Vec3> hp = {
                    {ex, topH + 0.375f, s8z0 - 1.2f},
                    {ex, topH + 0.375f, s8z0},
                    {ex, midH + 0.375f, s8z0 + run}
                };
                chrom.cylinder(hp[0], hp[1], 0.018f, 8, true);
                chrom.cylinder(hp[1], hp[2], 0.018f, 8, true);
                ctx.addEdgeChain(hp, {0, 1, 0}, EDGE_HUBBA, false);
            }
        }

        // Smooth Upper Roll-Up Ramps (Mid 1.80m <-> Upper 3.60m)
        addBankZ(ctx, -75.5f, -69.5f, -112.0f, -104.0f, topH, midH, MAT_MARBLE_PLAZA, {0.95f, 0.92f, 0.86f}, false);
        addBankZ(ctx, -26.5f, -20.5f, -112.0f, -104.0f, topH, midH, MAT_MARBLE_PLAZA, {0.95f, 0.92f, 0.86f}, false);

        // ---- Wide 10-Stair Limestone Set (Mid 1.80m -> Lower 0.00m, X[-40, -26], Z[-84, -79.4]) ----
        {
            const float s10x0 = -40.0f, s10x1 = -26.0f, s10cx = -33.0f, s10z0 = -84.0f;
            const int n10 = 10;
            const float r10 = midH / (float)n10; // 0.18m
            const float d10 = 0.46f;             // 4.60m run
            obst.setColor({0.96f, 0.94f, 0.89f}, 1.0f);
            obst.setUVScale(0.42f);
            obst.staircase({s10cx, midH, s10z0}, {0, 0, 1}, s10x1 - s10x0, n10, r10, d10, true, 0.0f);
            for (int i = 0; i < n10; i++) {
                float za = s10z0 + i * d10;
                float ty = midH - (i + 1) * r10;
                if (ty > 0.02f) {
                    ctx.addSolid({{s10x0, 0.0f, za}, {s10x1, ty, za + d10}, SURF_CONCRETE});
                }
            }
            // 3 Chained Handrails across the 14m-wide 10-Stair
            for (float rx : {-36.8f, -33.0f, -29.2f}) {
                std::vector<Vec3> pts = {
                    {rx, midH + 0.70f, s10z0 - 1.5f},
                    {rx, midH + 0.70f, s10z0},
                    {rx, 0.70f,        s10z0 + n10 * d10},
                    {rx, 0.70f,        s10z0 + n10 * d10 + 1.4f}
                };
                addChainedHandrail(ctx, pts, {midH, midH, 0.0f, 0.0f}, 0.042f, EDGE_RAIL);
            }
            // Twin Waxed Granite Hubbas flanking the 10-Stair
            for (int side : {-1, 1}) {
                float hx0 = (side < 0) ? (s10x0 - 1.35f) : (s10x1 + 0.12f);
                float hx1 = (side < 0) ? (s10x0 - 0.12f) : (s10x1 + 1.35f);
                float hcx = 0.5f * (hx0 + hx1);
                float run = n10 * d10 + 0.40f;
                yellow.setColor({0.98f, 0.96f, 0.90f}, 1.0f);
                yellow.bevelBoxMinMax({hx0, midH, s10z0 - 1.4f}, {hx1, midH + 0.38f, s10z0}, 0.025f, false, 0.78f);
                obst.bevelBoxMinMax({hx0, 0.0f, s10z0}, {hx1, 0.38f, s10z0 + run}, 0.025f, false, 0.72f);
                yellow.bank({hcx, 0.38f, s10z0 + run}, {0, 0, -1}, hx1 - hx0, run, midH, true, true);
                ctx.addSolid({{hx0, 0.0f, s10z0 - 1.4f}, {hx1, midH + 0.38f, s10z0}, SURF_CONCRETE});
                ctx.addHF(hx0, s10z0, hx1, s10z0 + run, HF_LINEAR_Z, midH + 0.38f, 0.38f, 0.0f, SURF_CONCRETE, false);
                float ex = (side < 0) ? (hx1 - 0.03f) : (hx0 + 0.03f);
                std::vector<Vec3> hp = {
                    {ex, midH + 0.395f, s10z0 - 1.4f},
                    {ex, midH + 0.395f, s10z0},
                    {ex, 0.395f,        s10z0 + run}
                };
                chrom.cylinder(hp[0], hp[1], 0.018f, 8, true);
                chrom.cylinder(hp[1], hp[2], 0.018f, 8, true);
                ctx.addEdgeChain(hp, {0, 1, 0}, EDGE_HUBBA, false);
            }
            ctx.addGap({{s10x0 + 0.2f, 0.35f, s10z0 + 0.2f},
                        {s10x1 - 0.2f, 5.4f,  s10z0 + n10 * d10 - 0.1f}, "CAMPUS QUAD 10-STAIR", 850});
        }

        // ---- Curved Granite Hubba & Sweeping Steps Showcase (X[-63, -48], Z[-84, -76.5]) ----
        {
            const int segs = 6;
            const float topHubY = midH + 0.40f; // 2.20m
            const float botHubY = 0.40f;
            std::vector<Vec3> curveC(segs + 1);
            std::vector<Vec3> innerEdge(segs + 1), outerEdge(segs + 1);
            for (int i = 0; i <= segs; i++) {
                float u = i / (float)segs;
                // Graceful quarter-arc curving SE down from Mid Terrace (-61, -84) to Lower Quad (-51.5, -77.0)
                float ang = lerpf(0.0f, PI * 0.46f, u);
                float x = -61.0f + 9.8f * (1.0f - std::cos(ang));
                float z = -84.0f + 7.2f * std::sin(ang);
                float y = lerpf(topHubY, botHubY, u);
                curveC[i] = {x, y, z};
            }

            obst.setColor({0.93f, 0.90f, 0.85f}, 1.0f);
            obst.setUVScale(0.40f);
            chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);

            for (int i = 0; i <= segs; i++) {
                Vec3 d = (i == 0) ? (curveC[1] - curveC[0])
                       : (i == segs) ? (curveC[segs] - curveC[segs - 1])
                       : (curveC[i + 1] - curveC[i - 1]);
                Vec3 fwdH = Vec3(d.x, 0.0f, d.z).normalized();
                Vec3 rgtH(-fwdH.z, 0.0f, fwdH.x);
                innerEdge[i] = curveC[i] + rgtH * 0.56f;
                outerEdge[i] = curveC[i] - rgtH * 0.56f;
            }

            // Swept solid granite curved hubba wall + chrome coping on BOTH top edges!
            for (int i = 0; i < segs; i++) {
                Vec3 a0 = innerEdge[i], a1 = innerEdge[i + 1];
                Vec3 b0 = outerEdge[i], b1 = outerEdge[i + 1];
                Vec3 a0B(a0.x, 0.0f, a0.z), a1B(a1.x, 0.0f, a1.z);
                Vec3 b0B(b0.x, 0.0f, b0.z), b1B(b1.x, 0.0f, b1.z);

                Vec3 topN = (b0 - a0).cross(a1 - a0).normalized();
                if (topN.y < 0.0f) topN = -topN;
                obst.quad(a0, a1, b1, b0, topN);
                Vec3 inN  = Vec3(a1.z - a0.z, 0.0f, -(a1.x - a0.x)).normalized();
                obst.quad(a0B, a1B, a1, a0, inN, -1.0f, -1.0f, 0.70f, 0.70f, 0.96f, 0.96f);
                obst.quad(b1B, b0B, b0, b1, -inN, -1.0f, -1.0f, 0.70f, 0.70f, 0.96f, 0.96f);

                chrom.cylinder(a0 + Vec3(0, 0.012f, 0), a1 + Vec3(0, 0.012f, 0), 0.022f, 8, true);
                chrom.cylinder(b0 + Vec3(0, 0.012f, 0), b1 + Vec3(0, 0.012f, 0), 0.022f, 8, true);

                // Stepped granite backing SolidBox underneath each curved segment
                Vec3 mn = Vec3::vmin(Vec3::vmin(a0B, a1B), Vec3::vmin(b0B, b1B));
                Vec3 mx = Vec3::vmax(Vec3::vmax(a0, a1), Vec3::vmax(b0, b1));
                ctx.addSolid({mn, {mx.x, std::max(0.28f, std::min(a0.y, a1.y) - 0.12f), mx.z}, SURF_CONCRETE});
            }
            // End cap at bottom of curved hubba
            obst.quad({outerEdge.back().x, 0.0f, outerEdge.back().z},
                      {innerEdge.back().x, 0.0f, innerEdge.back().z},
                      innerEdge.back(), outerEdge.back(), {1, 0, 1});

            // Flanking 8-step wide stairs beside the curved granite hubba (X[-58, -48], Z[-84, -80.2])
            obst.staircase({-53.5f, midH, -84.0f}, {0, 0, 1}, 8.5f, 8, midH / 8.0f, 0.46f, true, 0.0f);
            for (int i = 0; i < 8; i++) {
                float za = -84.0f + i * 0.46f;
                float ty = midH - (i + 1) * (midH / 8.0f);
                if (ty > 0.02f) {
                    ctx.addSolid({{-57.75f, 0.0f, za}, {-49.25f, ty, za + 0.46f}, SURF_CONCRETE});
                }
            }

            // Chained 6-segment curved EDGE_HUBBA along both inner and outer edges!
            for (auto& p : innerEdge) p.y += 0.018f;
            for (auto& p : outerEdge) p.y += 0.018f;
            ctx.addEdgeChain(innerEdge, {0, 1, 0}, EDGE_HUBBA, false);
            ctx.addEdgeChain(outerEdge, {0, 1, 0}, EDGE_HUBBA, false);

            ctx.addGap({{-62.2f, 0.35f, -83.8f}, {-50.5f, 5.2f, -76.8f}, "CAMPUS CURVED HUBBA DROP", 800});
        }

        // Smooth Mid-to-Lower Campus Roll-Up Ramps (Lower 0.0m <-> Mid 1.80m)
        addBankZ(ctx, -77.0f, -70.0f, -84.0f, -75.5f, midH, 0.0f, MAT_MARBLE_PLAZA, {0.95f, 0.92f, 0.86f}, false);
        addBankZ(ctx, -20.5f, -14.5f, -84.0f, -75.5f, midH, 0.0f, MAT_MARBLE_PLAZA, {0.95f, 0.92f, 0.86f}, false);

        // ---- Manicured Campus Quad Lawns w/ Grindable Granite Curbs ----
        auto addCampusLawn = [&](float x0, float z0, float x1, float z1, float baseY) {
            ctx.addCopingLedge(x0, z0, x1, z1, baseY, baseY + 0.34f, MAT_MARBLE_PLAZA, false, EDGE_LEDGE);
            grass.setColor({0.86f, 0.94f, 0.80f}, 1.0f);
            grass.setUVScale(0.28f);
            grass.quad({x0 + 0.35f, baseY + 0.348f, z0 + 0.35f},
                       {x0 + 0.35f, baseY + 0.348f, z1 - 0.35f},
                       {x1 - 0.35f, baseY + 0.348f, z1 - 0.35f},
                       {x1 - 0.35f, baseY + 0.348f, z0 + 0.35f}, {0, 1, 0});
        };
        addCampusLawn(-74.0f, -102.0f, -60.0f, -89.0f, midH);
        addCampusLawn(-23.5f, -102.0f, -15.5f, -89.0f, midH);
        addCampusLawn(-74.0f,  -73.0f, -56.0f, -66.0f, 0.0f);

        // Lower University Quad travertine marble paving linking Mid Terrace -> Memorial Way
        addMarblePlazaPatch(ctx, -83.8f, -83.8f, -8.0f, -64.2f, {0.96f, 0.93f, 0.88f}, 0.26f);

        // ---- Iconic Collegiate Terracotta-Brick & Limestone Campus Portal Archways ----
        // 1) Grand South Campus Entrance Arch straddling the Memorial Way -> 10-Stair sightline (7.4m clear span!)
        addBrickCampusArch(ctx, -33.0f,  -67.5f, 0.0f, 7.4f, 4.3f, 1.45f);
        // 2) Upper Clocktower Walkway Arch crowning the 8-Stair approach (7.2m clear span, clears banner at Z=-121!)
        addBrickCampusArch(ctx, -48.0f, -115.6f, topH, 7.2f, 4.2f, 1.45f);

        // ---- Extra Sweeping Curved Granite Ledges on Mid & Upper Campus Quad ----
        {
            // Mid-Terrace West & East Curved Granite Ledges framing the 8-Stair -> 10-Stair skate corridor
            std::vector<Vec3> midWest, midEast;
            for (int i = 0; i <= 6; i++) {
                float u = i / 6.0f;
                float a = lerpf(-0.15f, PI * 0.48f, u);
                midWest.push_back({-51.0f + 7.5f * (1.0f - std::cos(a)), 0.0f, -99.5f + 8.0f * std::sin(a)});
                midEast.push_back({-28.0f - 7.5f * (1.0f - std::cos(a)), 0.0f, -99.5f + 8.0f * std::sin(a)});
            }
            addCurvedGraniteLedge(ctx, midWest, midH, midH + 0.46f, 0.52f);
            addCurvedGraniteLedge(ctx, midEast, midH, midH + 0.46f, 0.52f);

            // Upper Clocktower Square Curved Granite Ledges (clearing benches at X=-58/-38, Z=-124)
            std::vector<Vec3> upWest, upEast;
            for (int i = 0; i <= 5; i++) {
                float u = i / 5.0f;
                float a = lerpf(0.0f, PI * 0.42f, u);
                upWest.push_back({-64.5f + 4.2f * std::sin(a), 0.0f, -128.5f + 6.8f * u});
                upEast.push_back({-31.5f - 4.2f * std::sin(a), 0.0f, -128.5f + 6.8f * u});
            }
            addCurvedGraniteLedge(ctx, upWest, topH, topH + 0.46f, 0.50f);
            addCurvedGraniteLedge(ctx, upEast, topH, topH + 0.46f, 0.50f);
        }

        // Lower-Quad Marble Manual Pad + Flatbar Connector leading East into the Spillway Ditch exit!
        ctx.addCopingLedge(-19.0f, -73.8f, -11.0f, -70.8f, 0.0f, 0.40f, MAT_MARBLE_PLAZA, true, EDGE_LEDGE);
        {
            std::vector<Vec3> connRail = {{-9.5f, 0.50f, -72.3f}, {-2.5f, 0.50f, -72.3f}};
            addChainedHandrail(ctx, connRail, {0.0f, 0.0f}, 0.042f, EDGE_RAIL);
        }

        // ---- Campus Café Patio Umbrellas, Grindable Bike Racks, Pole Jams, Trash Bins & Electrical Boxes ----
        world_props::addCafeUmbrella(ctx, {-73.2f, midH, -106.2f},  0.2f, {0.88f, 0.34f, 0.24f}); // Student Union patio
        world_props::addCafeUmbrella(ctx, {-67.8f, midH, -106.2f}, -0.3f, {0.16f, 0.62f, 0.76f});
        world_props::addCafeUmbrella(ctx, {-18.5f, midH, -106.2f},  0.5f, {0.92f, 0.74f, 0.18f});
        world_props::addCafeUmbrella(ctx, {-18.5f, midH, -101.2f},  0.0f, {0.86f, 0.22f, 0.22f});
        world_props::addCafeUmbrella(ctx, {-16.8f, 0.0f,  -67.5f},  0.4f, {0.16f, 0.62f, 0.76f}); // Lower Quad café
        world_props::addCafeUmbrella(ctx, {-12.8f, 0.0f,  -69.2f}, -0.2f, {0.92f, 0.44f, 0.16f});

        world_props::addBikeRack(ctx, {-75.0f, midH,  -97.5f}, PI * 0.5f); // Founders Library racks
        world_props::addBikeRack(ctx, {-75.0f, midH,  -93.0f}, PI * 0.5f);
        world_props::addBikeRack(ctx, {-38.5f, topH, -131.5f}, 0.0f);      // Clocktower square rack
        world_props::addBikeRack(ctx, {-52.0f, 0.0f,  -69.5f}, 0.0f);      // Lower Quad rack
        world_props::addBikeRack(ctx, {-24.8f, 0.0f,  -73.2f}, 0.0f);      // East 10-Stair rack

        world_props::addPoleJam(ctx, {-41.2f, midH,  -91.5f}, PI * 0.5f, 1.02f); // Mid Quad -> 10-Stair jam
        world_props::addPoleJam(ctx, {-25.5f, 0.0f,  -75.5f}, 0.0f,      1.05f); // Lower Quad jam
        world_props::addPoleJam(ctx, {-60.5f, topH, -116.5f}, 0.35f,     1.02f); // Upper Terrace jam

        world_props::addTrashBin(ctx, {-56.0f, topH, -120.0f}, 0.0f);
        world_props::addTrashBin(ctx, {-40.0f, topH, -120.0f}, 0.0f);
        world_props::addTrashBin(ctx, {-57.5f, midH,  -88.0f}, 0.0f);
        world_props::addTrashBin(ctx, {-25.5f, midH,  -88.0f}, 0.0f);
        world_props::addTrashBin(ctx, {-47.2f, 0.0f,  -68.5f}, 0.0f);
        world_props::addTrashBin(ctx, {-20.5f, 0.0f,  -67.5f}, 0.0f);

        world_props::addElectricalBox(ctx, {-76.2f, topH, -136.5f}, PI * 0.5f);
        world_props::addElectricalBox(ctx, {-15.8f, topH, -135.5f}, PI * 0.5f);
        world_props::addElectricalBox(ctx, {-81.5f, 0.0f,  -82.0f}, PI * 0.5f);

        // Campus Benches, Lush Oak/Maple Trees, Planters, Streetlights & Crosswalks
        world_props::addSkateBench(batcher, world, -1, {-58.0f, topH, -124.0f}, -PI * 0.5f, 2.6f, true);
        world_props::addSkateBench(batcher, world, -1, {-38.0f, topH, -124.0f},  PI * 0.5f, 2.6f, true);
        world_props::addSkateBench(batcher, world, -1, {-56.5f, midH,  -95.5f}, -PI * 0.5f, 2.5f, true);
        world_props::addSkateBench(batcher, world, -1, {-26.0f, midH,  -95.5f},  PI * 0.5f, 2.5f, true);
        world_props::addSkateBench(batcher, world, -1, {-44.0f, 0.0f,  -70.5f},  0.0f,      2.6f, true);
        world_props::addSkateBench(batcher, world, -1, {-22.0f, 0.0f,  -70.5f},  0.0f,      2.6f, true);

        // Lush Campus Deciduous Trees on Quad Lawns & Walkways
        world_props::addDeciduousTree(batcher, -1, {-70.0f, midH + 0.34f, -98.5f}, 1.35f, 2101);
        world_props::addDeciduousTree(batcher, -1, {-63.5f, midH + 0.34f, -92.5f}, 1.25f, 2102);
        world_props::addDeciduousTree(batcher, -1, {-19.5f, midH + 0.34f, -96.0f}, 1.30f, 2103);
        world_props::addDeciduousTree(batcher, -1, {-69.0f, 0.34f, -69.5f},        1.25f, 2104);
        world_props::addDeciduousTree(batcher, -1, {-60.0f, 0.34f, -69.5f},        1.15f, 2105);
        world_props::addDeciduousTree(batcher, -1, {-68.0f, topH, -132.0f},        1.40f, 2106);
        world_props::addDeciduousTree(batcher, -1, {-28.0f, topH, -132.0f},        1.40f, 2107);
        world_props::addDeciduousTree(batcher, -1, {-66.0f, topH, -118.0f},        1.20f, 2108);
        world_props::addDeciduousTree(batcher, -1, {-30.0f, topH, -118.0f},        1.20f, 2109);
        world_props::addDeciduousTree(batcher, -1, {-83.0f, 0.0f,  -76.0f},        1.25f, 2110);
        world_props::addPalmTree(batcher, -1, {-82.5f, 0.0f, -66.5f}, 10.2f, 0.6f, 1.0f, 2120);
        world_props::addPalmTree(batcher, -1, {-12.0f, 0.0f, -66.5f}, 10.6f, 1.8f, 1.1f, 2121);

        world_props::addStreetlight(batcher, world, -1, {-58.0f, midH, -106.0f}, 0.0f, 6.8f, false);
        world_props::addStreetlight(batcher, world, -1, {-38.0f, midH, -106.0f}, PI,   6.8f, false);
        world_props::addStreetlight(batcher, world, -1, {-44.0f, 0.0f,  -66.0f}, -PI * 0.5f, 6.8f, false);
        world_props::addSponsorBanner(batcher, -1, {-48.0f, topH, -121.0f}, 0.0f, 6.0f, 1.8f, 3.3f, MAT_BANNER_1);
        world_props::addCrosswalk(ctx, {-33.0f, 0.014f, -65.5f},  0.0f,      8.2f, 2.6f);
        world_props::addCrosswalk(ctx, {-82.5f, 0.014f, -71.5f}, -PI * 0.5f, 6.4f, 2.6f);
    }

    // Campus quad dressing: brick bands and planters in the free patches (campus has no warp to keep clear)
    {
        const Vec3 brickTint{0.92f, 0.62f, 0.52f};
        const float lv[2][3] = {{-112.0f, -84.0f, 1.80f}, {-138.0f, -112.0f, 3.60f}}; // z0, z1, terrace top
        for (const auto& t : lv) {
            const float zc = 0.5f * (t[0] + t[1]);
            world_lot::paveRect(ctx, -77.0f, zc - 0.8f, -15.0f, zc + 0.8f, t[2] + 0.03f, MAT_BRICK, brickTint, 0.42f);
            for (float x : {-62.0f, -34.0f})
                world_lot::paveRect(ctx, x - 0.8f, t[0] + 0.6f, x + 0.8f, t[1] - 0.6f, t[2] + 0.03f, MAT_BRICK, brickTint, 0.42f);
        }
    }
    dressPlazaLot(ctx, -86.0f, -146.0f, -8.0f, -64.0f,
                  {-134.0f, -112.0f, -90.0f, -70.0f}, {-72.0f, -47.0f, -22.0f}, {0.0f, 0.0f, 0.0f}, 5521u, 6);

    // ------------------------------------------------------------------------
    // 2B. EAST SPILLWAY CONCRETE DITCH (X[-4, +82], Z[-146, -64])
    //     105m Sloped Curved Concrete Drainage Channel (+72, 5.2, -136) -> (+14, 0, -64)
    //     + Overhead Campus Footbridge + Spine/Hip Island + Graffiti Culvert Portal
    //     + Spatial Concrete ReverbZones (Footbridge + Upper Drain Culvert)!
    // ------------------------------------------------------------------------
    {
        // Control waypoints (interpolated EXACTLY by sampleSplineRibbon):
        //   - C1 = (64.0, 5.20, -132.0): Exact Warp #2 spawn looking SW (yaw +2.28)!
        //   - C4 = (38.0, 1.85,  -95.5): Sweeps smoothly underneath Campus Footbridge (y=4.70m)!
        //   - C5 = (23.5, 1.22,  -87.0): Widened mid-channel basin for Concrete Spine!
        //   - C6 = (17.0, 0.64,  -77.5): Sweeping lower apron for Channel Hip Island!
        //   - C8 = (14.0, 0.00,  -63.8): Merges 100% flush into Memorial Way (Z = -64, y = 0.0)!
        const std::vector<SplineRibbonNode> ctrl = {
            {{72.0f, 5.25f, -137.0f}, 2.75f, 0.0f, 3.20f, 2.60f, 0.93f, 1.60f},
            {{64.0f, 5.20f, -132.0f}, 2.75f, 0.0f, 3.20f, 2.60f, 0.93f, 1.60f},
            {{55.5f, 4.35f, -121.5f}, 2.75f, 0.0f, 3.20f, 2.60f, 0.93f, 1.60f},
            {{52.0f, 3.20f, -108.0f}, 2.85f, 0.0f, 3.20f, 2.65f, 0.93f, 1.60f},
            {{38.0f, 1.85f,  -95.5f}, 2.95f, 0.0f, 3.20f, 2.60f, 0.93f, 1.60f},
            {{23.5f, 1.22f,  -87.0f}, 3.65f, 0.0f, 3.00f, 2.55f, 0.93f, 1.60f},
            {{17.0f, 0.64f,  -77.5f}, 3.45f, 0.0f, 3.00f, 2.35f, 0.93f, 1.50f},
            {{14.2f, 0.20f,  -69.8f}, 3.30f, 0.0f, 2.40f, 1.25f, 0.90f, 1.00f},
            {{14.0f, 0.00f,  -63.8f}, 3.60f, 0.0f, 0.50f, 0.00f, 0.80f, 0.40f}
        };

        std::vector<SplineRibbonNode> nodes = sampleSplineRibbon(ctrl, 6);
        for (auto& nd : nodes) {
            nd.pos.y      = std::max(0.0f, nd.pos.y);
            nd.wallHeight = std::max(0.0f, nd.wallHeight);
            nd.wallWidth  = std::max(0.25f, nd.wallWidth);
            nd.deckWidth  = std::max(0.25f, nd.deckWidth);
        }

        // Partition visual mesh cleanly across Cell 2 (Z <= -75) and Cell 6 (Z >= -75)
        // sharing the exact boundary node for zero crack and crisp per-cell frustum culling!
        size_t splitIdx = nodes.size() - 1;
        for (size_t i = 0; i < nodes.size(); i++) {
            if (nodes[i].pos.z >= -75.0f) {
                splitIdx = i;
                break;
            }
        }
        if (splitIdx < 2) splitIdx = nodes.size() / 2;

        // Emit upper ditch ribbon (Cell 2)
        {
            std::vector<SplineRibbonNode> upper(nodes.begin(), nodes.begin() + (ptrdiff_t)splitIdx + 1);
            int cUp = spatialCell(46.0f, -110.0f);
            auto& ditchConc = batcher.get(cUp, MAT_CONCRETE_BOWL, true, LOD_MACRO);
            auto& ditchSk   = batcher.get(cUp, MAT_ARCH_CONCRETE, true, LOD_MACRO);
            ditchConc.setColor({0.94f, 0.93f, 0.90f}, 1.0f);
            ditchConc.setUVScale(0.26f);
            ditchSk.setColor({0.78f, 0.77f, 0.73f}, 1.0f);
            ditchSk.setUVScale(0.28f);
            ditchConc.splineRibbonMesh(upper, 8, true, 0.0f, 1.8f, &ditchSk, false);
        }
        // Emit lower ditch ribbon (Cell 6, seamlessly merging into Memorial Way!)
        if (splitIdx + 1 < nodes.size()) {
            std::vector<SplineRibbonNode> lower(nodes.begin() + (ptrdiff_t)splitIdx, nodes.end());
            int cLo = spatialCell(16.0f, -68.0f);
            auto& ditchConc = batcher.get(cLo, MAT_CONCRETE_BOWL, true, LOD_MACRO);
            auto& ditchSk   = batcher.get(cLo, MAT_ARCH_CONCRETE, true, LOD_MACRO);
            ditchConc.setColor({0.94f, 0.93f, 0.90f}, 1.0f);
            ditchConc.setUVScale(0.26f);
            ditchSk.setColor({0.78f, 0.77f, 0.73f}, 1.0f);
            ditchSk.setUVScale(0.28f);
            ditchConc.splineRibbonMesh(lower, 8, true, 0.0f, 1.4f, &ditchSk, false);
        }

        // ---- Continuous Bank-Top Coping Rails along BOTH curved ditch banks! ----
        // Compute exact left/right bank-lip polylines matching splineRibbonMesh frames!
        {
            const int nNodes = (int)nodes.size();
            std::vector<Vec3> leftLip, rightLip;
            leftLip.reserve(24);
            rightLip.reserve(24);

            // Stop bank-top coping right before the final taper into Memorial Way (wallHeight >= 1.2m)
            const int sampleStride = 3;
            for (int i = 0; i < nNodes; i += sampleStride) {
                const auto& nd = nodes[i];
                if (nd.wallHeight < 1.25f) break;
                int i0 = std::max(0, i - 1);
                int i1 = std::min(nNodes - 1, i + 1);
                Vec3 dp = nodes[i1].pos - nodes[i0].pos;
                float hl = std::hypot(dp.x, dp.z);
                Vec3 tangH = (hl > 1e-5f) ? Vec3(dp.x / hl, 0.0f, dp.z / hl) : Vec3(-0.7f, 0.0f, 0.7f);
                Vec3 rgtH(-tangH.z, 0.0f, tangH.x);
                float lipOff = nd.halfWidth + nd.wallWidth;
                float lipY   = nd.pos.y + nd.wallHeight + 0.035f;
                leftLip.push_back(nd.pos  - rgtH * lipOff + Vec3(0.0f, lipY - nd.pos.y, 0.0f));
                rightLip.push_back(nd.pos + rgtH * lipOff + Vec3(0.0f, lipY - nd.pos.y, 0.0f));
            }

            auto emitCopingChain = [&](const std::vector<Vec3>& pts, float inwardSign) {
                if (pts.size() < 2) return;
                for (size_t i = 0; i + 1 < pts.size(); i++) {
                    Vec3 mid = (pts[i] + pts[i + 1]) * 0.5f;
                    auto& chrom = batcher.getAt(mid.x, mid.z, MAT_METAL_CHROME, true, LOD_OBSTACLE);
                    chrom.setColor({0.94f, 0.96f, 0.99f}, 1.0f);
                    chrom.setUVScale(1.0f);
                    chrom.cylinder(pts[i], pts[i + 1], 0.046f, 8, true);
                }
                (void)inwardSign;
                ctx.addEdgeChain(pts, {0.0f, 1.0f, 0.0f}, EDGE_COPING, false);
            };
            emitCopingChain(leftLip,  1.0f);
            emitCopingChain(rightLip, -1.0f);
        }

        // Register single continuous physics SplineRibbon for <1mm seam-free collision!
        {
            SplineRibbon sr;
            sr.nodes        = std::move(nodes);
            sr.surf         = SURF_CONCRETE;
            sr.alwaysOnRamp = true;
            sr.isDitch      = true;
            ctx.addRibbon(std::move(sr));
        }

        // ---- Upper Drain Culvert Portal at C0 (+72.0, +5.25, -137.0) w/ Graffiti Murals & ReverbZone ----
        {
            const Vec3 pMouth(72.0f, 5.25f, -137.0f);
            // Facing SW along ditch exit direction (-0.84, 0, +0.54)
            const Vec3 fwd(-0.84f, 0.0f, 0.54f);
            const Vec3 right(-fwd.z, 0.0f, fwd.x); // right-handed perpendicular
            const Vec3 up(0.0f, 1.0f, 0.0f);
            int cCul = spatialCell(pMouth.x, pMouth.z);

            auto& conc  = batcher.get(cCul, MAT_ARCH_CONCRETE, true, LOD_MACRO);
            auto& steel = batcher.get(cCul, MAT_METAL_STEEL, true, LOD_OBSTACLE);
            auto& graf1 = batcher.get(cCul, MAT_GRAFFITI_1, false, LOD_OBSTACLE);
            auto& graf2 = batcher.get(cCul, MAT_GRAFFITI_2, false, LOD_OBSTACLE);
            auto& graf4 = batcher.get(cCul, MAT_GRAFFITI_4, false, LOD_OBSTACLE);

            // Massive concrete storm-drain headwall behind the tunnel mouth + earthen retaining pedestal
            conc.setColor({0.84f, 0.83f, 0.79f}, 1.0f);
            conc.setUVScale(0.28f);
            Vec3 headBack = pMouth - fwd * 2.2f;
            // Solid earthen-concrete block grounding the +5.25m culvert portal down to y = 0
            conc.orientedBox({headBack.x, 2.65f, headBack.z}, right, up, fwd, {7.6f, 2.65f, 2.8f}, false, 0.70f);
            // Left & right monumental wing pillars flanking the 5.6m culvert tunnel opening
            conc.orientedBox(headBack - right * 5.0f + Vec3(0, 2.9f, 0), right, up, fwd, {2.3f, 2.9f, 2.2f}, false, 0.76f);
            conc.orientedBox(headBack + right * 5.0f + Vec3(0, 2.9f, 0), right, up, fwd, {2.3f, 2.9f, 2.2f}, false, 0.76f);
            // Heavy concrete lintel beam & crowning parapet above the tunnel opening
            conc.orientedBox(headBack + Vec3(0, 5.2f, 0), right, up, fwd, {7.6f, 1.05f, 2.3f}, false, 0.84f);
            // Recessed dark interior culvert tunnel backwall + iron storm-drain grate bars!
            steel.setColor({0.14f, 0.16f, 0.18f}, 1.0f);
            steel.orientedBox(headBack - fwd * 1.6f + Vec3(0, 2.15f, 0), right, up, fwd, {2.9f, 2.15f, 0.3f}, false, 0.60f);
            steel.setColor({0.28f, 0.30f, 0.33f}, 1.0f);
            for (int b = -5; b <= 5; b++) {
                Vec3 bPos = headBack + fwd * 0.4f + right * (b * 0.48f);
                steel.cylinder(bPos, bPos + Vec3(0, 4.15f, 0), 0.055f, 6, true);
            }
            steel.cylinder(headBack + fwd * 0.4f - right * 2.7f + Vec3(0, 2.1f, 0),
                           headBack + fwd * 0.4f + right * 2.7f + Vec3(0, 2.1f, 0), 0.055f, 6, true);

            // Vibrant Street-Art Graffiti Murals (MAT_GRAFFITI_1, 2 & V3 Nano Banana MAT_GRAFFITI_4 crown mural!)
            auto emitMural = [&](MeshBuilder& gmb, const Vec3& center, float w, float h) {
                gmb.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
                Vec3 p0 = center - right * (w * 0.5f) - up * (h * 0.5f);
                Vec3 p1 = center + right * (w * 0.5f) - up * (h * 0.5f);
                Vec3 p2 = center + right * (w * 0.5f) + up * (h * 0.5f);
                Vec3 p3 = center - right * (w * 0.5f) + up * (h * 0.5f);
                gmb.quadUV(p0, p1, p2, p3, fwd, {0, 0}, {1, 0}, {1, 1}, {0, 1});
            };
            emitMural(graf1, headBack - right * 5.0f + fwd * 2.24f + Vec3(0, 2.85f, 0), 3.8f, 3.2f);
            emitMural(graf2, headBack + right * 5.0f + fwd * 2.24f + Vec3(0, 2.85f, 0), 3.8f, 3.2f);
            emitMural(graf4, headBack + fwd * 2.34f + Vec3(0, 5.20f, 0), 6.4f, 1.95f);

            // Solid collision backing behind the Drain Culvert mouth (prevents clipping behind C0)
            ctx.addSolid({{headBack.x - 5.5f, 0.0f, headBack.z - 4.5f},
                          {headBack.x + 5.5f, 11.8f, headBack.z + 1.2f}, SURF_CONCRETE});

            // V3 Spatial Audio ReverbZone inside & approaching the Upper Drain Culvert Portal (rich concrete echo!)
            ctx.addReverbZone({{62.0f, 4.2f, -142.0f}, {77.0f, 10.8f, -130.5f}}, 0.92f);

            // Upper Ditch NW Bankside Concrete Retaining Mural Wall (MAT_GRAFFITI_4, strictly outside ditch banks!)
            {
                Vec3 wallC(43.2f, 4.8f, -118.0f);
                Vec3 wFwd = Vec3(0.82f, 0.0f, 0.57f).normalized();
                Vec3 wRgt(-wFwd.z, 0.0f, wFwd.x);
                conc.orientedBox(wallC, wRgt, up, wFwd, {5.2f, 4.8f, 0.45f}, false, 0.74f);
                Vec3 mC = wallC + wFwd * 0.49f + Vec3(0, 1.4f, 0);
                graf4.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
                graf4.quadUV(mC - wRgt * 4.6f - up * 2.1f, mC + wRgt * 4.6f - up * 2.1f,
                             mC + wRgt * 4.6f + up * 2.1f, mC - wRgt * 4.6f + up * 2.1f,
                             wFwd, {0, 0}, {1, 0}, {1, 1}, {0, 1});
                ctx.addSolid({{wallC.x - 3.2f, 0.0f, wallC.z - 4.4f},
                              {wallC.x + 3.2f, 9.6f, wallC.z + 4.4f}, SURF_CONCRETE});
            }
        }

        // ---- Overhead Campus Footbridge (y = 4.70m, spanning over Ditch at Z[-97.8, -93.2]) ----
        // Clear 2.53m headroom underneath for skating through the channel + open South drop-in!
        {
            const float bx0 = 24.0f, bx1 = 52.0f;
            const float bz0 = -97.8f, bz1 = -93.2f;
            const float bTopY = 4.70f;
            const float bBotY = 4.38f; // 4.38 - 1.85 = 2.53m vertical clearance above channel floor!
            int cBr = spatialCell(38.0f, -95.5f);

            auto& conc  = batcher.get(cBr, MAT_ARCH_CONCRETE, true, LOD_MACRO);
            auto& deckM = batcher.get(cBr, MAT_MARBLE_PLAZA, true, LOD_MACRO);
            auto& steel = batcher.get(cBr, MAT_METAL_STEEL, true, LOD_OBSTACLE);
            auto& graf4 = batcher.get(cBr, MAT_GRAFFITI_4, false, LOD_OBSTACLE);

            // Bridge deck slab (high mn.y = 4.38 so skaters pass freely underneath AND skate on top!)
            deckM.setColor({0.95f, 0.93f, 0.88f}, 1.0f);
            deckM.setUVScale(0.32f);
            deckM.bevelBoxMinMax({bx0, bBotY, bz0}, {bx1, bTopY, bz1}, 0.04f, true, 0.80f);
            ctx.addSolid({{bx0, bBotY, bz0}, {bx1, bTopY, bz1}, SURF_CONCRETE});

            // Twin underside steel box-girders + architectural piers standing safely OUTSIDE channel banks!
            steel.setColor({0.30f, 0.34f, 0.40f}, 1.0f);
            steel.setUVScale(0.45f);
            steel.boxMinMax({bx0, bBotY - 0.14f, bz0 + 0.35f}, {bx1, bBotY, bz0 + 0.65f}, true, 0.78f);
            steel.boxMinMax({bx0, bBotY - 0.14f, bz1 - 0.65f}, {bx1, bBotY, bz1 - 0.35f}, true, 0.78f);

            conc.setColor({0.86f, 0.85f, 0.82f}, 1.0f);
            conc.setUVScale(0.32f);
            for (float px : {bx0 + 1.0f, bx1 - 1.0f}) {
                conc.bevelBoxMinMax({px - 0.65f, 0.0f, bz0 + 0.2f}, {px + 0.65f, bBotY, bz1 - 0.2f}, 0.05f, false, 0.72f);
                ctx.addSolid({{px - 0.65f, 0.0f, bz0 + 0.2f}, {px + 0.65f, bBotY, bz1 - 0.2f}, SURF_CONCRETE});
            }

            // Vibrant MAT_GRAFFITI_4 street-art murals on BOTH inner ditch-facing faces of the Footbridge piers!
            graf4.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            graf4.quadUV({bx0 + 1.69f, 1.55f, bz0 + 0.35f}, {bx0 + 1.69f, 1.55f, bz1 - 0.35f},
                         {bx0 + 1.69f, 4.25f, bz1 - 0.35f}, {bx0 + 1.69f, 4.25f, bz0 + 0.35f},
                         {1, 0, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
            graf4.quadUV({bx1 - 1.69f, 1.55f, bz1 - 0.35f}, {bx1 - 1.69f, 1.55f, bz0 + 0.35f},
                         {bx1 - 1.69f, 4.25f, bz0 + 0.35f}, {bx1 - 1.69f, 4.25f, bz1 - 0.35f},
                         {-1, 0, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});

            // V3 Spatial Audio ReverbZone directly under the Campus Footbridge (concrete underpass echo!)
            ctx.addReverbZone({{bx0 - 1.0f, 1.0f, bz0 - 1.0f}, {bx1 + 1.0f, bBotY + 0.25f, bz1 + 1.0f}}, 0.88f);

            // Grindable Chrome Bridge Handrails: continuous North rail + South rail with 7m drop-in opening!
            ctx.addDeckRail({bx0 + 0.2f, bTopY, bz0 + 0.18f}, {bx1 - 0.2f, bTopY, bz0 + 0.18f}, 0.92f, true);
            ctx.addDeckRail({bx0 + 0.2f, bTopY, bz1 - 0.18f}, {34.5f,      bTopY, bz1 - 0.18f}, 0.92f, true);
            ctx.addDeckRail({41.5f,      bTopY, bz1 - 0.18f}, {bx1 - 0.2f, bTopY, bz1 - 0.18f}, 0.92f, true);
            // Drop-in coping lip across the open South drop-in bay!
            ctx.addEdge({{34.5f, bTopY + 0.015f, bz1}, {41.5f, bTopY + 0.015f, bz1}, {0, 1, 0}, EDGE_LEDGE, -1, -1});

            // Smooth West & East Access Ramps up onto the Footbridge (zero overlap with Ditch banks!)
            addBankX(ctx, 8.0f, bx0, bz0, bz1, 0.0f, bTopY, MAT_MARBLE_PLAZA, {0.94f, 0.92f, 0.87f}, false);
            addBankX(ctx, bx1, 66.0f, bz0, bz1, bTopY, 0.0f, MAT_MARBLE_PLAZA, {0.94f, 0.92f, 0.87f}, false);
            // Low sloped safety curbs along access ramps
            ctx.addEdge({{8.2f, 0.06f, bz0 + 0.1f}, {bx0, bTopY + 0.02f, bz0 + 0.1f}, {0, 1, 0}, EDGE_HUBBA, -1, -1});
            ctx.addEdge({{bx1, bTopY + 0.02f, bz0 + 0.1f}, {65.8f, 0.06f, bz0 + 0.1f}, {0, 1, 0}, EDGE_HUBBA, -1, -1});

            ctx.addGap({{32.5f, 2.0f, -98.5f}, {44.0f, 7.6f, -91.0f}, "DITCH BRIDGE DROP", 1100});
        }

        // ---- Mid-Channel Concrete Spine Transfer (inside widened basin around C5 (23.5, 1.22, -87.0)) ----
        {
            const float spX0 = 21.5f, spX1 = 25.5f, spCX = 23.5f;
            const float spZ0 = -89.2f, spPeakZ = -87.0f, spZ1 = -84.8f;
            const float spBaseY = 1.12f; // tucked ~10cm below sloped 1.22m channel floor -> zero floating seam!
            const float spH = 1.48f;     // peak at y = 2.60m (1.38m crisp spine above ditch floor!)
            const float spK = 0.945f;
            int cSp = spatialCell(spCX, spPeakZ);

            auto& bowlM = batcher.get(cSp, MAT_CONCRETE_BOWL, true, LOD_OBSTACLE);
            auto& chrom = batcher.get(cSp, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            bowlM.setColor({0.97f, 0.96f, 0.93f}, 1.0f);
            bowlM.setUVScale(0.35f);
            chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);

            // Back-to-back curved quarterpipe faces aligned with downhill flow (+Z)
            bowlM.quarterPipe({spCX, spBaseY, spZ0}, {0.0f, 0.0f,  1.0f}, spX1 - spX0, spPeakZ - spZ0, spH, 14, spK, 0.0f, true, false);
            bowlM.quarterPipe({spCX, spBaseY, spZ1}, {0.0f, 0.0f, -1.0f}, spX1 - spX0, spZ1 - spPeakZ, spH, 14, spK, 0.0f, true, false);
            ctx.addHF(spX0, spZ0,    spX1, spPeakZ, HF_QP_POS_Z, spBaseY, spH, spK, SURF_CONCRETE, true);
            ctx.addHF(spX0, spPeakZ, spX1, spZ1,    HF_QP_NEG_Z, spBaseY, spH, spK, SURF_CONCRETE, true);

            // Welded chrome spine coping pipe at peak
            const float peakY = spBaseY + spH + 0.036f;
            chrom.cylinder({spX0, peakY, spPeakZ}, {spX1, peakY, spPeakZ}, 0.048f, 10, true);
            ctx.addEdge({{spX0, peakY + 0.014f, spPeakZ}, {spX1, peakY + 0.014f, spPeakZ},
                         {0, 1, 0}, EDGE_COPING, -1, -1});

            ctx.addGap({{spX0 - 0.4f, 2.35f, spPeakZ - 1.2f},
                        {spX1 + 0.4f, 6.4f,  spPeakZ + 1.2f}, "SPILLWAY SPINE TRANSFER", 1000});
        }

        // ---- Lower-Channel Concave Hip / Volcano Transfer Island (around C6 (17.8, 0.64, -77.5)) ----
        {
            const float hx = 17.8f, hz = -77.5f;
            const float hw = 5.4f, hd = 5.4f;
            const float hBaseY = 0.48f; // tucked cleanly into sloped 0.64m channel apron
            const float hRise  = 1.40f; // peak flat cap at y = 1.88m
            const float hTopF  = 0.28f;
            const float hK     = 0.91f;
            int cHip = spatialCell(hx, hz);

            auto& bowlM = batcher.get(cHip, MAT_CONCRETE_BOWL, true, LOD_OBSTACLE);
            auto& chrom = batcher.get(cHip, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            bowlM.setColor({0.96f, 0.95f, 0.91f}, 1.0f);
            bowlM.setUVScale(0.35f);
            bowlM.volcano({hx, hBaseY, hz}, hw, hd, hRise, hTopF, hK, false, 16, 10);
            ctx.addHF(hx - hw * 0.5f, hz - hd * 0.5f, hx + hw * 0.5f, hz + hd * 0.5f,
                      HF_VOLCANO, hBaseY, hRise, hK, SURF_CONCRETE, true, hTopF, 0.0f);

            // Grindable chrome coping around the square hip top deck
            float capHX = hw * 0.5f * hTopF, capHZ = hd * 0.5f * hTopF;
            float capY  = hBaseY + hRise + 0.02f;
            chrom.cylinder({hx - capHX, capY, hz - capHZ}, {hx + capHX, capY, hz - capHZ}, 0.032f, 8, true);
            chrom.cylinder({hx - capHX, capY, hz + capHZ}, {hx + capHX, capY, hz + capHZ}, 0.032f, 8, true);
            ctx.addEdge({{hx - capHX, capY + 0.01f, hz - capHZ}, {hx + capHX, capY + 0.01f, hz - capHZ},
                         {0, 1, 0}, EDGE_COPING, -1, -1});
            ctx.addEdge({{hx - capHX, capY + 0.01f, hz + capHZ}, {hx + capHX, capY + 0.01f, hz + capHZ},
                         {0, 1, 0}, EDGE_COPING, -1, -1});

            ctx.addGap({{hx - 2.8f, 1.40f, hz - 2.8f}, {hx + 2.8f, 5.6f, hz + 2.8f}, "DITCH CHANNEL HIP", 900});
        }

        // ---- Spillway Rim Props (Strictly Outside Channel!), Foliage, Fencing & Banners ----
        world_props::addPoleJam(ctx, { 4.2f, 0.0f, -70.5f},  0.35f, 1.05f);
        world_props::addPoleJam(ctx, {26.8f, 0.0f, -68.5f}, -0.25f, 1.05f);
        world_props::addBikeRack(ctx, { 1.2f, 0.0f, -68.0f}, 0.0f);
        world_props::addTrashBin(ctx, { 8.0f, 0.0f, -66.5f}, 0.0f);
        world_props::addTrashBin(ctx, {21.5f, 0.0f, -66.5f}, 0.0f);
        world_props::addElectricalBox(ctx, {76.2f, 0.0f, -124.0f}, PI * 0.5f);
        world_props::addElectricalBox(ctx, { 2.5f, 0.0f,  -90.0f}, 0.0f);
        world_props::addParkedCar(ctx, {69.0f, 0.0f, -96.5f}, 0.0f, {0.88f, 0.72f, 0.16f}); // ditch utility truck

        world_props::addChainLinkFence(batcher, world, -1, {79.5f, 0.0f, -144.0f}, {79.5f, 0.0f, -108.0f}, 2.6f, false);
        world_props::addSponsorBanner(batcher, -1, {38.0f, 4.70f, -97.6f}, 0.0f, 6.4f, 1.8f, 3.0f, MAT_BANNER_2);
        world_props::addDeciduousTree(batcher, -1, {74.0f, 0.0f, -112.0f}, 1.30f, 2201);
        world_props::addDeciduousTree(batcher, -1, {68.0f, 0.0f,  -84.0f}, 1.25f, 2202);
        world_props::addDeciduousTree(batcher, -1, {56.0f, 0.0f,  -72.0f}, 1.30f, 2203);
        world_props::addDeciduousTree(batcher, -1, {36.0f, 0.0f,  -70.0f}, 1.15f, 2204);
        world_props::addDeciduousTree(batcher, -1, { 4.0f, 0.0f,  -82.0f}, 1.25f, 2205);
        world_props::addDeciduousTree(batcher, -1, { 6.0f, 0.0f, -112.0f}, 1.35f, 2206);
        world_props::addDeciduousTree(batcher, -1, {32.0f, 0.0f, -132.0f}, 1.30f, 2207);
        world_props::addPalmTree(batcher, -1, {24.0f, 0.0f, -66.5f}, 10.4f, 1.4f, 1.2f, 2220);
        world_props::addPalmTree(batcher, -1, { 6.0f, 0.0f, -66.5f}, 10.8f, 0.8f, 1.1f, 2221);

        // ---- 4 Registered District 2 Floodlights (exact coordinates from #58 / #69) ----
        world_props::addFloodlightTower(batcher, world, -1, {-48.0f, 3.60f, -124.5f},  PI * 0.5f,  8.6f, false);
        world_props::addFloodlightTower(batcher, world, -1, {-22.0f, 1.80f,  -86.0f},  PI,         8.6f, false);
        world_props::addFloodlightTower(batcher, world, -1, { 62.5f, 0.00f, -116.0f},  PI * 0.85f, 12.6f, false);
        world_props::addFloodlightTower(batcher, world, -1, { 34.5f, 0.00f,  -82.0f},  PI * 0.90f, 12.0f, false);
        ctx.addFloodlight({-48.0f, 11.5f, -118.0f});
        ctx.addFloodlight({-24.0f,  9.5f,  -86.0f});
        ctx.addFloodlight({ 52.0f, 12.0f, -118.0f});
        ctx.addFloodlight({ 28.0f, 11.5f,  -84.0f});
    }

    // ------------------------------------------------------------------------
    // 2C. V4 UNIVERSITY UNDERGROUND STORM TUNNEL (X[11.4, 20.6], Z[-151, -121])
    //     Connects the University Concrete Ditch valley straight North-West out
    //     onto North Foothill Blvd toward Carverton Dam (D7) & Suburbs (D9)!
    //     Curved halfpipe culvert floor + vaulted ceiling + booming ReverbZone
    //     + Secret Spot #2 ("SPILLWAY STORM TUNNEL")!
    // ------------------------------------------------------------------------
    {
        const float tcx = 16.0f;
        const float tx0 = 11.4f, tx1 = 20.6f; // 9.2m wide curved culvert interior
        const float tz0 = -151.0f, tz1 = -121.0f; // 30m vaulted storm tunnel
        const float botY = 0.02f;
        const float wallH = 1.65f;
        const float flatHalfW = 2.40f;
        const float ceilBotY = 4.65f;
        const float ceilTopY = 5.35f;

        int cTun = spatialCell(tcx, -136.0f);
        auto& bowlM = batcher.get(cTun, MAT_CONCRETE_BOWL, true, LOD_MACRO);
        auto& conc  = batcher.get(cTun, MAT_ARCH_CONCRETE, true, LOD_MACRO);
        auto& rock  = batcher.get(cTun, MAT_CLIFF_ROCK, true, LOD_MACRO);
        auto& grass = batcher.get(cTun, MAT_GRASS, false, LOD_MACRO);
        auto& steel = batcher.get(cTun, MAT_METAL_STEEL, true, LOD_OBSTACLE);
        auto& chrom = batcher.get(cTun, MAT_METAL_CHROME, true, LOD_OBSTACLE);
        auto& graf4 = batcher.get(cTun, MAT_GRAFFITI_4, false, LOD_OBSTACLE);
        auto& graf1 = batcher.get(cTun, MAT_GRAFFITI_1, false, LOD_OBSTACLE);
        auto& lamp  = batcher.getLamp(cTun, MAT_MARBLE_PLAZA);

        // 1) Curved Skateable Concrete Storm-Drain Trough (HF_CULVERT_Z + matched splineRibbonMesh!)
        std::vector<SplineRibbonNode> tNodes = {
            {{tcx, botY, tz0 - 1.5f}, flatHalfW, 0.0f, 2.20f, wallH, 0.94f, 0.10f},
            {{tcx, botY, tz0 + 6.0f}, flatHalfW, 0.0f, 2.20f, wallH, 0.94f, 0.10f},
            {{tcx, botY, -136.0f},    flatHalfW, 0.0f, 2.20f, wallH, 0.94f, 0.10f},
            {{tcx, botY, tz1 - 6.0f}, flatHalfW, 0.0f, 2.20f, wallH, 0.94f, 0.10f},
            {{tcx, botY, tz1 + 1.5f}, flatHalfW, 0.0f, 2.20f, wallH, 0.94f, 0.10f}
        };
        bowlM.setColor({0.90f, 0.89f, 0.85f}, 1.0f);
        bowlM.setUVScale(0.28f);
        bowlM.splineRibbonMesh(tNodes, 8, false, 0.0f, 0.0f, nullptr, false);
        ctx.addHF(tx0, tz0 - 1.5f, tx1, tz1 + 1.5f, HF_CULVERT_Z, botY, wallH, 0.94f, SURF_CONCRETE, true, flatHalfW);

        // Chrome wall-top coping rails running the full 30m length of both curved culvert banks!
        chrom.setColor({0.94f, 0.96f, 0.99f}, 1.0f);
        for (float ex : {tx0 + 0.04f, tx1 - 0.04f}) {
            chrom.cylinder({ex, botY + wallH + 0.03f, tz0 - 1.2f}, {ex, botY + wallH + 0.03f, tz1 + 1.2f}, 0.044f, 8, true);
            ctx.addEdge({{ex, botY + wallH + 0.045f, tz0 - 1.2f}, {ex, botY + wallH + 0.045f, tz1 + 1.2f},
                         {0, 1, 0}, EDGE_COPING, -1, -1});
        }

        // 2) Heavy Ribbed Concrete Side Walls, Portal Arches & Vaulted Ceiling Slab (mn.y = 4.60 -> open 4.6m headroom!)
        conc.setColor({0.80f, 0.79f, 0.75f}, 1.0f);
        conc.setUVScale(0.26f);
        // Side tunnel walls flanking the curved culvert (y = 0..ceilTopY)
        conc.bevelBoxMinMax({tx0 - 2.0f, 0.0f, tz0}, {tx0, ceilTopY, tz1}, 0.06f, false, 0.72f);
        conc.bevelBoxMinMax({tx1, 0.0f, tz0}, {tx1 + 2.0f, ceilTopY, tz1}, 0.06f, false, 0.72f);
        ctx.addSolid({{tx0 - 2.0f, 0.0f, tz0}, {tx0, ceilTopY, tz1}, SURF_CONCRETE});
        ctx.addSolid({{tx1, 0.0f, tz0}, {tx1 + 2.0f, ceilTopY, tz1}, SURF_CONCRETE});

        // Overhead vaulted concrete tunnel roof slab (bottomFace = true so skaters looking up see solid concrete!)
        conc.bevelBoxMinMax({tx0 - 2.0f, ceilBotY, tz0}, {tx1 + 2.0f, ceilTopY, tz1}, 0.06f, true, 0.68f);
        ctx.addSolid({{tx0 - 2.0f, ceilBotY, tz0}, {tx1 + 2.0f, ceilTopY, tz1}, SURF_CONCRETE});
        // Interior structural concrete ceiling ribs & recessed industrial portal headwalls
        for (float rz = tz0 + 1.0f; rz <= tz1 - 0.5f; rz += 6.0f) {
            conc.boxMinMax({tx0 - 0.1f, ceilBotY - 0.32f, rz - 0.35f},
                           {tx1 + 0.1f, ceilBotY + 0.02f, rz + 0.35f}, true, 0.64f);
        }
        // Monumental Portal Entablatures at North (Foothill Blvd) & South (University Ditch) mouths
        for (float pz : {tz0, tz1}) {
            float zOff = (pz == tz0) ? -0.55f : 0.55f;
            conc.bevelBoxMinMax({tx0 - 2.6f, ceilBotY - 0.10f, std::min(pz, pz + zOff)},
                                {tx1 + 2.6f, ceilTopY + 0.95f, std::max(pz, pz + zOff)}, 0.06f, true, 0.84f);
            // Flared concrete wing-walls framing the tunnel mouth cleanly
            conc.bevelBoxMinMax({tx0 - 2.6f, 0.0f, pz - 1.4f}, {tx0 - 0.1f, 3.2f, pz + 1.4f}, 0.05f, false, 0.74f);
            conc.bevelBoxMinMax({tx1 + 0.1f, 0.0f, pz - 1.4f}, {tx1 + 2.6f, 3.2f, pz + 1.4f}, 0.05f, false, 0.74f);
        }

        // 3) Lush Grassy California Hillside Berm & Stratified Sandstone Cheeks blanketing the tunnel!
        grass.setColor({0.70f, 0.78f, 0.54f}, 1.0f);
        grass.setUVScale(0.10f);
        grass.quad({tx0 - 2.4f, ceilTopY + 0.04f, tz0 + 0.6f}, {tx0 - 2.4f, ceilTopY + 0.04f, tz1 - 0.6f},
                   {tx1 + 2.4f, ceilTopY + 0.04f, tz1 - 0.6f}, {tx1 + 2.4f, ceilTopY + 0.04f, tz0 + 0.6f}, {0, 1, 0});
        // Sloped rocky hillside banks flanking West & East exteriors of tunnel berm
        rock.setColor({0.94f, 0.90f, 0.82f}, 1.0f);
        rock.setUVScale(0.14f);
        rock.quad({tx0 - 6.8f, 0.0f, tz0 + 1.0f}, {tx0 - 6.8f, 0.0f, tz1 - 1.0f},
                  {tx0 - 2.0f, ceilTopY, tz1 - 1.0f}, {tx0 - 2.0f, ceilTopY, tz0 + 1.0f},
                  Vec3(-0.78f, 0.62f, 0.0f).normalized(), 28.0f, 7.2f, 0.70f, 0.70f, 0.96f, 0.96f);
        rock.quad({tx1 + 6.8f, 0.0f, tz1 - 1.0f}, {tx1 + 6.8f, 0.0f, tz0 + 1.0f},
                  {tx1 + 2.0f, ceilTopY, tz0 + 1.0f}, {tx1 + 2.0f, ceilTopY, tz1 - 1.0f},
                  Vec3(0.78f, 0.62f, 0.0f).normalized(), 28.0f, 7.2f, 0.70f, 0.70f, 0.96f, 0.96f);
        world_props::addDeciduousTree(batcher, cTun, {tx0 - 0.8f, ceilTopY, -130.0f}, 1.20f, 2401);
        world_props::addDeciduousTree(batcher, cTun, {tx1 + 0.8f, ceilTopY, -142.0f}, 1.25f, 2402);

        // 4) Underground Tunnel Murals (MAT_GRAFFITI_4 + MAT_GRAFFITI_1), Glowing Amber Tunnel Lamps & Pipe Rail!
        graf4.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        // Portal lintel murals facing South (University) & North (Foothill Blvd / Dam Road)
        graf4.quadUV({tx0 + 0.6f, ceilBotY + 0.05f, tz1 + 0.59f}, {tx1 - 0.6f, ceilBotY + 0.05f, tz1 + 0.59f},
                     {tx1 - 0.6f, ceilTopY + 0.85f, tz1 + 0.59f}, {tx0 + 0.6f, ceilTopY + 0.85f, tz1 + 0.59f},
                     {0, 0, 1}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
        graf4.quadUV({tx1 - 0.6f, ceilBotY + 0.05f, tz0 - 0.59f}, {tx0 + 0.6f, ceilBotY + 0.05f, tz0 - 0.59f},
                     {tx0 + 0.6f, ceilTopY + 0.85f, tz0 - 0.59f}, {tx1 - 0.6f, ceilTopY + 0.85f, tz0 - 0.59f},
                     {0, 0, -1}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
        // Interior glowing underground wall murals above curved banks
        graf4.quadUV({tx0 + 0.04f, 1.85f, -143.0f}, {tx0 + 0.04f, 1.85f, -129.0f},
                     {tx0 + 0.04f, 4.35f, -129.0f}, {tx0 + 0.04f, 4.35f, -143.0f},
                     {1, 0, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
        graf1.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        graf1.quadUV({tx1 - 0.04f, 1.85f, -129.0f}, {tx1 - 0.04f, 1.85f, -143.0f},
                     {tx1 - 0.04f, 4.35f, -143.0f}, {tx1 - 0.04f, 4.35f, -129.0f},
                     {-1, 0, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});

        // 4 Warm Caged Industrial Tunnel Ceiling Lights lighting the storm culvert!
        steel.setColor({0.22f, 0.25f, 0.29f}, 1.0f);
        lamp.setColor({1.0f, 0.86f, 0.52f}, 1.0f);
        for (float lz : {-125.0f, -132.5f, -140.0f, -147.0f}) {
            steel.box({tcx, ceilBotY - 0.08f, lz}, {0.95f, 0.08f, 0.22f}, true, 0.80f);
            lamp.box({tcx, ceilBotY - 0.17f, lz}, {0.82f, 0.05f, 0.14f}, true, 1.0f);
        }

        // Centerline low industrial storm-drain rail inside tunnel for combo lines!
        addChainedHandrail(ctx, {{tcx, 0.50f, -144.0f}, {tcx, 0.50f, -128.0f}}, {botY, botY}, 0.044f, EDGE_RAIL);

        // Booming Concrete Storm-Tunnel Spatial ReverbZone + GapZone + Secret Spot #2!
        ctx.addReverbZone({{tx0 - 0.5f, 0.0f, tz0 - 1.0f}, {tx1 + 0.5f, ceilTopY, tz1 + 1.0f}}, 0.95f);
        ctx.addGap({{tx0 + 0.5f, 0.80f, -142.0f}, {tx1 - 0.5f, 4.40f, -130.0f}, "STORM TUNNEL TRANSFER", 950});

        // V4 Secret Spot #2 (Golden Skate Deck glowing inside the heart of the Storm Tunnel!)
        ctx.addSecretSpot({tcx, 0.85f, -136.0f},
                          "SPILLWAY STORM TUNNEL",
                          "Shred the underground storm tunnel linking University Ditch to Foothill Blvd",
                          1, 5000);
    }
}

} // namespace

void buildDowntownAndUniversity(WorldBuildContext& ctx) {
    buildDistrict1Downtown(ctx);
    buildDistrict2UniversityAndDitch(ctx);
}
