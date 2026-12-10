// District 3 (Carverton Memorial Skatepark & Pool Complex) and
// District 4 (Super Ultra Mega Park & Industrial Quarry) world builder.
// Strict single-file module implementing buildMemorialParkAndMegaQuarry(WorldBuildContext&).
#include "world_internal.h"
#include "world_props.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace {

constexpr float PLAZA_UV = 0.18f;

// ============================================================================
// SHARED GEOMETRY & BOWL DECK HELPERS
// ============================================================================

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

inline void emitDeckTri(MeshBuilder& mb, const Vec3& a, const Vec3& b, const Vec3& c) {
    unsigned ia = mb.vert(a, {0, 1, 0}, a.x * PLAZA_UV, -a.z * PLAZA_UV, 1.0f);
    unsigned ib = mb.vert(b, {0, 1, 0}, b.x * PLAZA_UV, -b.z * PLAZA_UV, 1.0f);
    unsigned ic = mb.vert(c, {0, 1, 0}, c.x * PLAZA_UV, -c.z * PLAZA_UV, 1.0f);
    mb.triFacing(ia, ib, ic, {0, 1, 0});
}

// Triangulates a watertight deck connecting polar rim stations [thetaStart, thetaEnd]
// to an exact axis-aligned outer rectangle [x0, x1] x [z0, z1] (handles corners cleanly).
void emitBowlDeckToRect(MeshBuilder& deck,
                        const BowlDef& bd,
                        int segs,
                        float thetaStart, float thetaEnd,
                        float x0, float z0, float x1, float z1,
                        const Vec3* overrideQFirst = nullptr,
                        const Vec3* overrideQLast  = nullptr) {
    std::vector<Vec3> rimP(segs + 1), rectQ(segs + 1);
    for (int i = 0; i <= segs; i++) {
        float th = lerpf(thetaStart, thetaEnd, i / (float)segs);
        float R = bd.rimRadius(th);
        rimP[i] = {bd.center.x + std::cos(th) * R, bd.center.y, bd.center.z + std::sin(th) * R};
        rectQ[i] = rayHitRectXZ(bd.center, th, x0, z0, x1, z1, bd.center.y);
    }
    if (overrideQFirst) rectQ.front() = *overrideQFirst;
    if (overrideQLast)  rectQ.back()  = *overrideQLast;

    for (int i = 0; i < segs; i++) {
        const Vec3& p0 = rimP[i];
        const Vec3& p1 = rimP[i + 1];
        const Vec3& q0 = rectQ[i];
        const Vec3& q1 = rectQ[i + 1];
        bool sameEdge = (std::fabs(q0.x - q1.x) < 1e-3f) || (std::fabs(q0.z - q1.z) < 1e-3f);
        if (sameEdge) {
            emitDeckTri(deck, p0, q0, q1);
            emitDeckTri(deck, p0, q1, p1);
        } else {
            float cx = (std::fabs(q0.x - x0) < 1e-2f || std::fabs(q1.x - x0) < 1e-2f) ? x0 : x1;
            float cz = (std::fabs(q0.z - z0) < 1e-2f || std::fabs(q1.z - z0) < 1e-2f) ? z0 : z1;
            Vec3 corner(cx, bd.center.y, cz);
            emitDeckTri(deck, p0, q0, corner);
            emitDeckTri(deck, p0, corner, p1);
            emitDeckTri(deck, p1, corner, q1);
        }
    }
}

// Computes exact rim point and outward XZ normal for a BowlDef at angle theta
// (matches MeshBuilder::bowlCopingRing identically!).
inline void evalBowlRimFrame(const BowlDef& bd, float th, Vec3& outRimP, Vec3& outNOut) {
    float ca = std::cos(th), sa = std::sin(th);
    float R = bd.rimRadius(th), Rp = bd.rimRadiusDeriv(th);
    outRimP = bd.center + Vec3(ca * R, 0.0f, sa * R);
    Vec3 tRaw(Rp * ca - R * sa, 0.0f, Rp * sa + R * ca);
    Vec3 tang = (tRaw.len2() > 1e-8f) ? tRaw.normalized() : Vec3(-sa, 0.0f, ca);
    outNOut = Vec3(tang.z, 0.0f, -tang.x).normalized();
}

// Welds a smooth bullnose stone coping collar + 10-sided chrome coping pipe bridging
// two open coping endpoints (pA, nA) -> (pB, nB), matching MeshBuilder::bowlCopingRing!
void emitWeldedCopingBridge(MeshBuilder& stoneMb, MeshBuilder& pipeMb,
                            const Vec3& pA, const Vec3& nA,
                            const Vec3& pB, const Vec3& nB,
                            int segs = 6,
                            float pipeRadius = 0.046f,
                            float collarWidth = 0.44f,
                            float collarHeight = 0.056f,
                            std::vector<Vec3>* outBridgePts = nullptr) {
    std::vector<Vec3> rimP(segs + 1), nOut(segs + 1);
    std::vector<float> arcS(segs + 1, 0.0f);
    for (int i = 0; i <= segs; i++) {
        float t = i / (float)segs;
        rimP[i] = pA.lerp(pB, t);
        Vec3 nLerp = nA.lerp(nB, t);
        nOut[i] = (nLerp.len2() > 1e-6f) ? nLerp.normalized() : nA;
        if (i > 0) arcS[i] = arcS[i - 1] + (rimP[i] - rimP[i - 1]).len();
    }

    const Vec2 prof[6] = {
        {-0.014f, -0.022f},
        { 0.006f,  0.032f},
        { 0.055f,  collarHeight},
        { std::max(0.10f, collarWidth - 0.035f), collarHeight},
        { collarWidth, std::max(0.010f, collarHeight - 0.026f)},
        { collarWidth + 0.012f, -0.006f}
    };
    const float profAO[6] = {0.78f, 0.92f, 1.00f, 1.00f, 0.92f, 0.74f};
    float profV[6] = {0.0f};
    for (int k = 1; k < 6; k++) profV[k] = profV[k - 1] + (prof[k] - prof[k - 1]).len();

    for (int k = 0; k < 5; k++) {
        Vec2 dp = prof[k + 1] - prof[k];
        Vec2 fn = Vec2(-dp.y, dp.x).normalized();
        unsigned base0 = (unsigned)stoneMb.v.size();
        for (int i = 0; i <= segs; i++) {
            Vec3 n3 = (nOut[i] * fn.x + Vec3(0.0f, fn.y, 0.0f)).normalized();
            Vec3 pt0 = rimP[i] + nOut[i] * prof[k].x     + Vec3(0.0f, prof[k].y,     0.0f);
            Vec3 pt1 = rimP[i] + nOut[i] * prof[k + 1].x + Vec3(0.0f, prof[k + 1].y, 0.0f);
            stoneMb.vert(pt0, n3, arcS[i] * stoneMb.uvScale, profV[k] * stoneMb.uvScale,     profAO[k]);
            stoneMb.vert(pt1, n3, arcS[i] * stoneMb.uvScale, profV[k + 1] * stoneMb.uvScale, profAO[k + 1]);
        }
        for (int i = 0; i < segs; i++) {
            unsigned a0 = base0 + i * 2;
            unsigned b0 = a0 + 1;
            unsigned a1 = a0 + 2;
            unsigned b1 = a0 + 3;
            Vec3 nRef = (stoneMb.v[a0].norm + stoneMb.v[b1].norm).normalized();
            stoneMb.triFacing(a0, a1, b1, nRef);
            stoneMb.triFacing(a0, b1, b0, nRef);
        }
    }

    std::vector<Vec3> pipeC(segs + 1);
    for (int i = 0; i <= segs; i++) {
        pipeC[i] = rimP[i] + nOut[i] * 0.008f + Vec3(0.0f, pipeRadius + 0.006f, 0.0f);
    }
    if (outBridgePts) {
        // Skip first and last endpoints since caller already has adjacent ring endpoints
        for (int i = 1; i < segs; i++) outBridgePts->push_back(pipeC[i]);
    }

    const int pSeg = 10;
    const float circ = TAU * pipeRadius;
    unsigned baseP = (unsigned)pipeMb.v.size();
    for (int i = 0; i <= segs; i++) {
        for (int j = 0; j <= pSeg; j++) {
            float phi = (j / (float)pSeg) * TAU;
            Vec3 rad = nOut[i] * std::cos(phi) + Vec3(0.0f, std::sin(phi), 0.0f);
            Vec3 pt = pipeC[i] + rad * pipeRadius;
            float ao = lerpf(0.82f, 1.0f, std::sin(phi) * 0.5f + 0.5f);
            pipeMb.vert(pt, rad, arcS[i] * pipeMb.uvScale,
                        (j / (float)pSeg) * circ * pipeMb.uvScale, ao);
        }
    }
    for (int i = 0; i < segs; i++) {
        for (int j = 0; j < pSeg; j++) {
            unsigned a0 = baseP + i * (pSeg + 1) + j;
            unsigned a1 = a0 + 1;
            unsigned b0 = a0 + (pSeg + 1);
            unsigned b1 = b0 + 1;
            Vec3 nRef = (pipeMb.v[a0].norm + pipeMb.v[b1].norm).normalized();
            pipeMb.triFacing(a0, b1, a1, nRef);
            pipeMb.triFacing(a0, b0, b1, nRef);
        }
    }
}

// Emits a closed loop of seamlessly linked EDGE_COPING segments with exact inward/upward normals.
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
        // Loop runs in increasing polar angle (+X -> +Z -> -X -> -Z), so inward = (-tang.z, 0, +tang.x)
        Vec3 inward(-tang.z, 0.0f, tang.x);
        Vec3 edgeN = (Vec3(0.0f, 1.0f, 0.0f) + inward * 0.35f).normalized();
        int prev = base + (i + n - 1) % n;
        int next = base + (i + 1) % n;
        ctx.addEdge({a, b, edgeN, EDGE_COPING, prev, next});
    }
}

// Places a floodlight tower so its lamp fixture matches the exact target (x, lightY, z)
// and registers that exact light position cleanly without double-registration.
void addExactFloodlight(WorldBuildContext& ctx, const Vec3& exactLightPos,
                        float baseY, float yaw) {
    float poleH = std::max(4.0f, exactLightPos.y - baseY + 0.45f);
    Vec3 basePos(exactLightPos.x, baseY, exactLightPos.z);
    world_props::addFloodlightTower(ctx.batcher, ctx.world, -1, basePos, yaw, poleH, false);
    ctx.addFloodlight(exactLightPos);
}

// Emits a smooth curved concrete/marble skate ledge with twin chrome coping & chained EDGE_LEDGE.
void addParkCurvedLedge(WorldBuildContext& ctx, const std::vector<Vec3>& centerPts,
                        float baseY, float topY, float halfWidth = 0.56f,
                        MatId bodyMat = MAT_MARBLE_PLAZA) {
    const int n = (int)centerPts.size();
    if (n < 2) return;
    Vec3 mid = centerPts[n / 2];
    int cell = spatialCell(mid.x, mid.z);
    auto& body  = ctx.batcher.get(cell, bodyMat, true, LOD_OBSTACLE);
    auto& chrom = ctx.batcher.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);
    body.setColor({0.96f, 0.94f, 0.90f}, 1.0f);
    body.setUVScale(0.42f);
    chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
    chrom.setUVScale(1.0f);

    std::vector<Vec3> inPts(n), outPts(n);
    for (int i = 0; i < n; i++) {
        Vec3 d = (i == 0) ? (centerPts[1] - centerPts[0])
               : (i == n - 1) ? (centerPts[n - 1] - centerPts[n - 2])
               : (centerPts[i + 1] - centerPts[i - 1]);
        Vec3 fwdH = Vec3(d.x, 0.0f, d.z).normalized();
        Vec3 rgtH(-fwdH.z, 0.0f, fwdH.x);
        inPts[i]  = {centerPts[i].x + rgtH.x * halfWidth, topY, centerPts[i].z + rgtH.z * halfWidth};
        outPts[i] = {centerPts[i].x - rgtH.x * halfWidth, topY, centerPts[i].z - rgtH.z * halfWidth};
    }

    for (int i = 0; i < n - 1; i++) {
        Vec3 a0 = inPts[i], a1 = inPts[i + 1];
        Vec3 b0 = outPts[i], b1 = outPts[i + 1];
        Vec3 a0B(a0.x, baseY, a0.z), a1B(a1.x, baseY, a1.z);
        Vec3 b0B(b0.x, baseY, b0.z), b1B(b1.x, baseY, b1.z);

        body.quad(a0, a1, b1, b0, {0, 1, 0});
        Vec3 inN = Vec3(a1.z - a0.z, 0.0f, -(a1.x - a0.x)).normalized();
        body.quad(a0B, a1B, a1, a0, inN, -1.0f, topY - baseY, 0.72f, 0.72f, 0.96f, 0.96f);
        body.quad(b1B, b0B, b0, b1, -inN, -1.0f, topY - baseY, 0.72f, 0.72f, 0.96f, 0.96f);

        chrom.cylinder(a0 + Vec3(0, 0.014f, 0), a1 + Vec3(0, 0.014f, 0), 0.022f, 8, true);
        chrom.cylinder(b0 + Vec3(0, 0.014f, 0), b1 + Vec3(0, 0.014f, 0), 0.022f, 8, true);

        Vec3 mn = Vec3::vmin(Vec3::vmin(a0B, a1B), Vec3::vmin(b0B, b1B));
        Vec3 mx = Vec3::vmax(Vec3::vmax(a0, a1), Vec3::vmax(b0, b1));
        ctx.addSolid({{mn.x, baseY, mn.z}, {mx.x, topY, mx.z}, SURF_CONCRETE});
    }
    Vec3 d0 = (centerPts[1] - centerPts[0]).normalized();
    Vec3 d1 = (centerPts[n - 1] - centerPts[n - 2]).normalized();
    body.quad({inPts.front().x, baseY, inPts.front().z},
              {outPts.front().x, baseY, outPts.front().z},
              outPts.front(), inPts.front(), -d0);
    body.quad({outPts.back().x, baseY, outPts.back().z},
              {inPts.back().x, baseY, inPts.back().z},
              inPts.back(), outPts.back(), d1);

    for (auto& p : inPts)  p.y += 0.016f;
    for (auto& p : outPts) p.y += 0.016f;
    ctx.addEdgeChain(inPts,  {0, 1, 0}, EDGE_LEDGE, false);
    ctx.addEdgeChain(outPts, {0, 1, 0}, EDGE_LEDGE, false);
}

// Emits a stack of weathered timber industrial shipping pallets (skateable top + grind edges).
void addStackedPallets(WorldBuildContext& ctx, const Vec3& pos, float yaw, int layers = 4) {
    int cell = spatialCell(pos.x, pos.z);
    auto& wood  = ctx.batcher.get(cell, MAT_WOOD_SLAT, true, LOD_DETAIL);
    auto& steel = ctx.batcher.get(cell, MAT_METAL_STEEL, true, LOD_DETAIL);
    const Vec3 fwd = fwdFromYaw(yaw);
    const Vec3 rgt = rightFromYaw(yaw);
    const Vec3 up{0.0f, 1.0f, 0.0f};
    const float hx = 0.72f, hz = 0.56f, layerH = 0.16f;
    const int n = std::max(1, layers);

    wood.setColor({0.84f, 0.74f, 0.58f}, 1.0f);
    wood.setUVScale(0.9f);
    steel.setColor({0.28f, 0.30f, 0.34f}, 1.0f);
    for (int i = 0; i < n; i++) {
        float y0 = pos.y + i * layerH;
        float twist = (i % 2 == 1) ? 0.04f : -0.02f;
        Vec3 lf = fwdFromYaw(yaw + twist);
        Vec3 lr = rightFromYaw(yaw + twist);
        // Bottom runner skids + top deck plank slab
        wood.orientedBox(pos + Vec3(0, y0 + 0.04f, 0) - lr * (hz - 0.10f), lf, up, lr, {hx, 0.04f, 0.08f}, false, 0.70f);
        wood.orientedBox(pos + Vec3(0, y0 + 0.04f, 0),                     lf, up, lr, {hx, 0.04f, 0.08f}, false, 0.70f);
        wood.orientedBox(pos + Vec3(0, y0 + 0.04f, 0) + lr * (hz - 0.10f), lf, up, lr, {hx, 0.04f, 0.08f}, false, 0.70f);
        wood.orientedBox(pos + Vec3(0, y0 + 0.12f, 0),                     lf, up, lr, {hx, 0.04f, hz},    true,  0.84f);
    }
    const float totalH = n * layerH;
    // Industrial steel banding straps
    steel.orientedBox(pos + Vec3(0, totalH * 0.5f, 0) - fwd * (hx * 0.55f), fwd, up, rgt, {0.025f, totalH * 0.51f, hz + 0.01f}, false, 0.80f);
    steel.orientedBox(pos + Vec3(0, totalH * 0.5f, 0) + fwd * (hx * 0.55f), fwd, up, rgt, {0.025f, totalH * 0.51f, hz + 0.01f}, false, 0.80f);

    float ca = std::fabs(fwd.x), sa = std::fabs(fwd.z);
    float ex = ca * hx + sa * hz;
    float ez = sa * hx + ca * hz;
    ctx.addSolid({{pos.x - ex, pos.y, pos.z - ez}, {pos.x + ex, pos.y + totalH, pos.z + ez}, SURF_WOOD});
    ctx.addEdge({pos - fwd * hx + rgt * hz + Vec3(0, totalH + 0.012f, 0),
                 pos + fwd * hx + rgt * hz + Vec3(0, totalH + 0.012f, 0),
                 {0, 1, 0}, EDGE_LEDGE, -1, -1});
    ctx.addEdge({pos - fwd * hx - rgt * hz + Vec3(0, totalH + 0.012f, 0),
                 pos + fwd * hx - rgt * hz + Vec3(0, totalH + 0.012f, 0),
                 {0, 1, 0}, EDGE_LEDGE, -1, -1});
}

// Helper for corrugated industrial warehouse with pitched gable roof, concrete plinth,
// recessed loading bay doors, and a 1.25m skateable loading dock with coping & rails.
void buildIndustrialWarehouse(WorldBuildContext& ctx,
                              float x0, float z0, float x1, float z1,
                              float wallH, float ridgeAdd,
                              const Vec3& wallTint,
                              bool dockOnSouth, // true = South frontage (Z=z1), false = West frontage (X=x0)
                              MatId muralMat) {
    float cx = 0.5f * (x0 + x1), cz = 0.5f * (z0 + z1);
    float wX = x1 - x0, wZ = z1 - z0;
    int cell = spatialCell(cx, cz);

    auto& corr  = ctx.batcher.get(cell, MAT_CORRUGATED_METAL, true, LOD_MACRO);
    auto& conc  = ctx.batcher.get(cell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
    auto& steel = ctx.batcher.get(cell, MAT_METAL_STEEL, true, LOD_MACRO);
    auto& glass = ctx.batcher.get(cell, MAT_GLASS_TOWER, false, LOD_MACRO);
    auto& yellow = ctx.batcher.get(cell, MAT_CURB_YELLOW, true, LOD_OBSTACLE);
    auto& chrom  = ctx.batcher.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);

    // 1) Concrete lower foundation stem wall (0..1.4m) + corrugated steel warehouse body
    conc.setColor({0.84f, 0.83f, 0.80f}, 1.0f);
    conc.setUVScale(0.32f);
    conc.bevelBoxMinMax({x0 - 0.12f, 0.0f, z0 - 0.12f}, {x1 + 0.12f, 1.40f, z1 + 0.12f}, 0.04f, false, 0.72f);

    corr.setColor(wallTint, 1.0f);
    corr.setUVScale(0.36f);
    corr.boxMinMax({x0, 1.40f, z0}, {x1, wallH, z1}, false, 0.78f);

    // Pitched industrial gable roof (2 sloped corrugated panels + steel ridge beam + eaves)
    steel.setColor({0.26f, 0.30f, 0.35f}, 1.0f);
    steel.setUVScale(0.45f);
    corr.setColor(wallTint * 0.84f, 1.0f);
    if (dockOnSouth) {
        // Ridge runs along X
        Vec3 rA(x0 - 0.45f, wallH + ridgeAdd, cz);
        Vec3 rB(x1 + 0.45f, wallH + ridgeAdd, cz);
        Vec3 eN0(x0 - 0.45f, wallH - 0.12f, z0 - 0.50f), eN1(x1 + 0.45f, wallH - 0.12f, z0 - 0.50f);
        Vec3 eS0(x0 - 0.45f, wallH - 0.12f, z1 + 0.50f), eS1(x1 + 0.45f, wallH - 0.12f, z1 + 0.50f);
        Vec3 nN = Vec3(0.0f, wZ * 0.5f, -(ridgeAdd + 0.12f)).normalized();
        Vec3 nS = Vec3(0.0f, wZ * 0.5f,  (ridgeAdd + 0.12f)).normalized();
        corr.quad(eN0, eN1, rB, rA, nN);
        corr.quad(eS1, eS0, rA, rB, nS);
        // Gable end triangles (West & East)
        Vec3 gW0(x0, wallH, z0), gW1(x0, wallH, z1), gWT(x0, wallH + ridgeAdd, cz);
        unsigned iw0 = corr.vert(gW0, {-1,0,0}, 0, 0, 0.90f);
        unsigned iw1 = corr.vert(gW1, {-1,0,0}, wZ * 0.36f, 0, 0.90f);
        unsigned iwt = corr.vert(gWT, {-1,0,0}, wZ * 0.18f, ridgeAdd * 0.36f, 0.98f);
        corr.triFacing(iw0, iw1, iwt, {-1, 0, 0});
        Vec3 gE0(x1, wallH, z0), gE1(x1, wallH, z1), gET(x1, wallH + ridgeAdd, cz);
        unsigned ie0 = corr.vert(gE0, {1,0,0}, 0, 0, 0.90f);
        unsigned ie1 = corr.vert(gE1, {1,0,0}, wZ * 0.36f, 0, 0.90f);
        unsigned iet = corr.vert(gET, {1,0,0}, wZ * 0.18f, ridgeAdd * 0.36f, 0.98f);
        corr.triFacing(ie0, ie1, iet, {1, 0, 0});
        steel.boxMinMax({x0 - 0.50f, wallH + ridgeAdd - 0.12f, cz - 0.20f},
                        {x1 + 0.50f, wallH + ridgeAdd + 0.18f, cz + 0.20f}, false, 0.92f);
    } else {
        // Ridge runs along Z
        Vec3 rA(cx, wallH + ridgeAdd, z0 - 0.45f);
        Vec3 rB(cx, wallH + ridgeAdd, z1 + 0.45f);
        Vec3 eW0(x0 - 0.50f, wallH - 0.12f, z0 - 0.45f), eW1(x0 - 0.50f, wallH - 0.12f, z1 + 0.45f);
        Vec3 eE0(x1 + 0.50f, wallH - 0.12f, z0 - 0.45f), eE1(x1 + 0.50f, wallH - 0.12f, z1 + 0.45f);
        Vec3 nW = Vec3(-(ridgeAdd + 0.12f), wX * 0.5f, 0.0f).normalized();
        Vec3 nE = Vec3( (ridgeAdd + 0.12f), wX * 0.5f, 0.0f).normalized();
        corr.quad(eW1, eW0, rA, rB, nW);
        corr.quad(eE0, eE1, rB, rA, nE);
        Vec3 gN0(x0, wallH, z0), gN1(x1, wallH, z0), gNT(cx, wallH + ridgeAdd, z0);
        unsigned in0 = corr.vert(gN0, {0,0,-1}, 0, 0, 0.90f);
        unsigned in1 = corr.vert(gN1, {0,0,-1}, wX * 0.36f, 0, 0.90f);
        unsigned int_ = corr.vert(gNT, {0,0,-1}, wX * 0.18f, ridgeAdd * 0.36f, 0.98f);
        corr.triFacing(in0, in1, int_, {0, 0, -1});
        Vec3 gS0(x0, wallH, z1), gS1(x1, wallH, z1), gST(cx, wallH + ridgeAdd, z1);
        unsigned is0 = corr.vert(gS0, {0,0,1}, 0, 0, 0.90f);
        unsigned is1 = corr.vert(gS1, {0,0,1}, wX * 0.36f, 0, 0.90f);
        unsigned ist = corr.vert(gST, {0,0,1}, wX * 0.18f, ridgeAdd * 0.36f, 0.98f);
        corr.triFacing(is0, is1, ist, {0, 0, 1});
        steel.boxMinMax({cx - 0.20f, wallH + ridgeAdd - 0.12f, z0 - 0.50f},
                        {cx + 0.20f, wallH + ridgeAdd + 0.18f, z1 + 0.50f}, false, 0.92f);
    }

    // Structural vertical steel pilasters + high clerestory factory windows
    glass.setColor({0.46f, 0.60f, 0.72f}, 1.0f);
    glass.setUVScale(0.32f);
    if (dockOnSouth) {
        int bays = 4;
        for (int i = 0; i <= bays; i++) {
            float px = lerpf(x0 + 0.2f, x1 - 0.2f, i / (float)bays);
            steel.boxMinMax({px - 0.20f, 0.0f, z1 - 0.10f}, {px + 0.20f, wallH, z1 + 0.18f}, false, 0.78f);
            if (i < bays) {
                float mx = lerpf(x0 + 0.2f, x1 - 0.2f, (i + 0.5f) / (float)bays);
                // Clerestory window strip
                glass.boxMinMax({mx - 2.6f, wallH - 2.2f, z1 - 0.04f}, {mx + 2.6f, wallH - 0.9f, z1 + 0.08f}, false, 0.92f);
                // Recessed steel roll-up loading bay doors (3 main bays)
                if (i < 3) {
                    steel.setColor({0.42f, 0.46f, 0.52f}, 1.0f);
                    steel.boxMinMax({mx - 2.2f, 1.25f, z1 - 0.04f}, {mx + 2.2f, 4.95f, z1 + 0.10f}, false, 0.82f);
                    yellow.setColor({0.98f, 0.84f, 0.18f}, 1.0f);
                    yellow.boxMinMax({mx - 2.45f, 1.25f, z1 + 0.02f}, {mx - 2.20f, 5.10f, z1 + 0.18f}, false, 0.90f);
                    yellow.boxMinMax({mx + 2.20f, 1.25f, z1 + 0.02f}, {mx + 2.45f, 5.10f, z1 + 0.18f}, false, 0.90f);
                    steel.setColor({0.26f, 0.30f, 0.35f}, 1.0f);
                }
            }
        }
        // Rooftop industrial HVAC units
        steel.boxMinMax({cx - 5.5f, wallH + 1.4f, cz - 1.5f}, {cx - 2.5f, wallH + 2.8f, cz + 1.5f}, false, 0.84f);
        steel.boxMinMax({cx + 3.0f, wallH + 1.4f, cz - 1.4f}, {cx + 5.8f, wallH + 2.7f, cz + 1.4f}, false, 0.84f);

        // Industrial graffiti mural on East bay wall
        auto& graf = ctx.batcher.get(cell, muralMat, false, LOD_OBSTACLE);
        graf.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        float gx0 = x1 - 7.6f, gx1 = x1 - 1.0f;
        graf.quadUV({gx0, 1.45f, z1 + 0.14f}, {gx1, 1.45f, z1 + 0.14f},
                    {gx1, 5.15f, z1 + 0.14f}, {gx0, 5.15f, z1 + 0.14f},
                    {0, 0, 1}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
    } else {
        int bays = 4;
        for (int i = 0; i <= bays; i++) {
            float pz = lerpf(z0 + 0.2f, z1 - 0.2f, i / (float)bays);
            steel.boxMinMax({x0 - 0.18f, 0.0f, pz - 0.20f}, {x0 + 0.10f, wallH, pz + 0.20f}, false, 0.78f);
            if (i < bays) {
                float mz = lerpf(z0 + 0.2f, z1 - 0.2f, (i + 0.5f) / (float)bays);
                glass.boxMinMax({x0 - 0.08f, wallH - 2.2f, mz - 2.8f}, {x0 + 0.04f, wallH - 0.9f, mz + 2.8f}, false, 0.92f);
                if (i < 3) {
                    steel.setColor({0.42f, 0.46f, 0.52f}, 1.0f);
                    steel.boxMinMax({x0 - 0.10f, 1.25f, mz - 2.2f}, {x0 + 0.04f, 4.95f, mz + 2.2f}, false, 0.82f);
                    yellow.setColor({0.98f, 0.84f, 0.18f}, 1.0f);
                    yellow.boxMinMax({x0 - 0.18f, 1.25f, mz - 2.45f}, {x0 - 0.02f, 5.10f, mz - 2.20f}, false, 0.90f);
                    yellow.boxMinMax({x0 - 0.18f, 1.25f, mz + 2.20f}, {x0 - 0.02f, 5.10f, mz + 2.45f}, false, 0.90f);
                    steel.setColor({0.26f, 0.30f, 0.35f}, 1.0f);
                }
            }
        }
        // Graffiti mural on South bay facing West into Quarry Yard
        auto& graf = ctx.batcher.get(cell, muralMat, false, LOD_OBSTACLE);
        graf.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        float gz0 = z1 - 7.8f, gz1 = z1 - 1.2f;
        graf.quadUV({x0 - 0.14f, 1.45f, gz1}, {x0 - 0.14f, 1.45f, gz0},
                    {x0 - 0.14f, 5.15f, gz0}, {x0 - 0.14f, 5.15f, gz1},
                    {-1, 0, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
    }

    // Solid building collision volume
    ctx.addSolid({{x0, 0.0f, z0}, {x1, wallH + ridgeAdd, z1}, SURF_METAL});

    // 2) 1.25m Skateable Concrete Loading Dock + Steel Coping + Forklift Ramp + Dock Stairs & Rails!
    const float dockH = 1.25f;
    const float dockW = 4.6f;
    auto& dockConc = ctx.batcher.get(cell, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
    dockConc.setColor({0.94f, 0.93f, 0.90f}, 1.0f);
    dockConc.setUVScale(0.38f);
    chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
    chrom.setUVScale(1.0f);
    yellow.setColor({1.0f, 0.92f, 0.25f}, 1.0f);

    if (dockOnSouth) {
        float dz0 = z1, dz1 = z1 + dockW;
        // Main dock concrete platform
        ctx.addCopingLedge(x0, dz0, x1, dz1, 0.0f, dockH, MAT_CONCRETE_PLAZA, true, EDGE_LEDGE, LOD_OBSTACLE);
        // Rubber/yellow dock truck bumpers along the front face
        for (float bx = x0 + 3.0f; bx <= x1 - 3.0f; bx += 4.5f) {
            steel.boxMinMax({bx - 0.22f, 0.65f, dz1 - 0.02f}, {bx + 0.22f, 1.18f, dz1 + 0.16f}, false, 0.72f);
            yellow.boxMinMax({bx - 0.30f, dockH - 0.10f, dz1 - 0.02f}, {bx + 0.30f, dockH, dz1 + 0.05f}, false, 0.92f);
        }
        // Overhead industrial steel canopy awning sheltering loading bays
        steel.boxMinMax({x0 + 0.5f, 5.15f, dz0}, {x1 - 0.5f, 5.40f, dz0 + 3.2f}, true, 0.85f);
        // West Concrete Forklift Roll-Up Ramp (runs East->West, descending South->North? Run along +X on West side!)
        float rampX0 = x0, rampX1 = x0 + 5.8f, rampZ0 = dz1, rampZ1 = dz1 + 3.2f;
        dockConc.bank({rampX0, 0.0f, 0.5f * (rampZ0 + rampZ1)}, {1.0f, 0.0f, 0.0f},
                      rampZ1 - rampZ0, rampX1 - rampX0, dockH, true, true);
        ctx.addHF(rampX0, rampZ0, rampX1, rampZ1, HF_LINEAR_X, 0.0f, dockH, 0.0f, SURF_CONCRETE, false);
        // Top turning landing pad connecting forklift ramp into dock
        ctx.addCopingLedge(rampX1, rampZ0, rampX1 + 3.0f, rampZ1, 0.0f, dockH, MAT_CONCRETE_PLAZA, true, EDGE_LEDGE, LOD_OBSTACLE);

        // East 6-Stair Dock Access Steps + Chrome Dock Handrail!
        const int nSteps = 6;
        const float stepRise = dockH / (float)nSteps;
        const float stepRun  = 0.42f;
        float stX0 = x1 - 4.2f, stX1 = x1 - 0.6f, stCX = 0.5f * (stX0 + stX1);
        dockConc.staircase({stCX, dockH, dz1}, {0.0f, 0.0f, 1.0f}, stX1 - stX0, nSteps, stepRise, stepRun, true, 0.0f);
        for (int i = 0; i < nSteps; i++) {
            float topY = dockH - (i + 1) * stepRise;
            if (topY > 0.02f) {
                ctx.addSolid({{stX0, 0.0f, dz1 + i * stepRun}, {stX1, topY, dz1 + (i + 1) * stepRun}, SURF_CONCRETE});
            }
        }
        // Chained down-stair dock handrail (flat top -> down stairs -> flat bottom)
        Vec3 r0(stCX, dockH + 0.68f, dz1 - 1.2f);
        Vec3 r1(stCX, dockH + 0.68f, dz1);
        Vec3 r2(stCX, 0.68f,         dz1 + nSteps * stepRun + 0.25f);
        chrom.tubeRail(r0, r1, 0.040f, dockH, dockH, 0, 10, true, false);
        chrom.tubeRail(r1, r2, 0.040f, dockH, 0.0f,  1, 10, true, true);
        ctx.addEdgeChain({r0, r1, r2}, {0, 1, 0}, EDGE_RAIL, false);

        // Elevated Dock-Edge Flatbar Grind Rail on the dock surface!
        Vec3 f0(x0 + 10.5f, dockH + 0.50f, dz1 - 1.35f);
        Vec3 f1(x0 + 22.0f, dockH + 0.50f, dz1 - 1.35f);
        chrom.tubeRail(f0, f1, 0.042f, dockH, dockH, 2, 10, true, true);
        ctx.addEdge({f0, f1, {0, 1, 0}, EDGE_RAIL, -1, -1});
    } else {
        // Loading Dock on West frontage (X = x0 - dockW .. x0)
        float dx0 = x0 - dockW, dx1 = x0;
        ctx.addCopingLedge(dx0, z0 + 2.0f, dx1, z1 - 2.0f, 0.0f, dockH, MAT_CONCRETE_PLAZA, true, EDGE_LEDGE, LOD_OBSTACLE);
        for (float bz = z0 + 5.0f; bz <= z1 - 5.0f; bz += 5.5f) {
            steel.boxMinMax({dx0 - 0.16f, 0.65f, bz - 0.22f}, {dx0 + 0.02f, 1.18f, bz + 0.22f}, false, 0.72f);
            yellow.boxMinMax({dx0 - 0.05f, dockH - 0.10f, bz - 0.30f}, {dx0 + 0.02f, dockH, bz + 0.30f}, false, 0.92f);
        }
        steel.boxMinMax({dx1 - 3.2f, 5.15f, z0 + 2.5f}, {dx1, 5.40f, z1 - 2.5f}, true, 0.85f);

        // South & North Forklift Roll-Up Ramps aligned smoothly along Z at ends of dock!
        dockConc.bank({0.5f * (dx0 + dx1), 0.0f, z1 + 3.8f}, {0.0f, 0.0f, -1.0f},
                      dockW, 5.8f, dockH, true, false);
        ctx.addHF(dx0, z1 - 2.0f, dx1, z1 + 3.8f, HF_LINEAR_Z, dockH, 0.0f, 0.0f, SURF_CONCRETE, false);

        dockConc.bank({0.5f * (dx0 + dx1), 0.0f, z0 - 3.8f}, {0.0f, 0.0f, 1.0f},
                      dockW, 5.8f, dockH, true, false);
        ctx.addHF(dx0, z0 - 3.8f, dx1, z0 + 2.0f, HF_LINEAR_Z, 0.0f, dockH, 0.0f, SURF_CONCRETE, false);

        // Long Dock Flatbar Rail along the 40m West Loading Dock!
        Vec3 f0(dx0 + 1.35f, dockH + 0.50f, z0 + 9.0f);
        Vec3 f1(dx0 + 1.35f, dockH + 0.50f, z1 - 9.0f);
        chrom.tubeRail(f0, f1, 0.042f, dockH, dockH, 3, 10, true, true);
        ctx.addEdge({f0, f1, {0, 1, 0}, EDGE_RAIL, -1, -1});

        // Yellow safety dock bollards flanking ramp entries
        world_props::addBollard(ctx.batcher, ctx.world, -1, {dx0 - 0.45f, 0.0f, z1 + 4.2f}, 0.88f, true);
        world_props::addBollard(ctx.batcher, ctx.world, -1, {dx0 - 0.45f, 0.0f, z0 - 4.2f}, 0.88f, true);
    }
}

// ============================================================================
// DISTRICT 3: CARVERTON MEMORIAL SKATEPARK & POOL COMPLEX (X[10,82], Z[-52,32])
// ============================================================================

void buildMemorialSkatepark(WorldBuildContext& ctx) {
    using namespace WorldLayout;

    // ------------------------------------------------------------------------
    // 3A. CONNECTED CLOVER + KIDNEY FLOW BOWLS + 5.5m ROLL-THROUGH CHANNEL
    //     + WELDED ZERO-GAP COPING + NW OVERVERT CRADLE (X[16,64], Z[-44,-8])
    // ------------------------------------------------------------------------
    {
        const int poolCell = spatialCell(40.0f, -26.0f); // Cell 6

        // Canonical Clover & Kidney BowlDefs (sharing WorldLayout constants with Warp #3!)
        BowlDef clover;
        clover.center = {CLOVER_X, 0.0f, CLOVER_Z};
        clover.baseR  = CLOVER_R;
        clover.depth  = CLOVER_D;
        clover.transW = CLOVER_TW;
        clover.curveK = 0.968f;
        clover.c3     = CLOVER_C3;
        clover.hasChannelOpening = true;
        clover.channelAngle      = 0.0f;
        clover.channelHalfAngle  = 0.30f;
        clover.surf   = SURF_CONCRETE;

        BowlDef kidney;
        kidney.center = {KIDNEY_X, 0.0f, KIDNEY_Z};
        kidney.baseR  = KIDNEY_R;
        kidney.depth  = KIDNEY_D;
        kidney.transW = KIDNEY_TW;
        kidney.curveK = 0.968f;
        kidney.c1     = KIDNEY_C1;
        kidney.c2     = KIDNEY_C2;
        kidney.s2     = KIDNEY_S2;
        kidney.hasChannelOpening = true;
        kidney.channelAngle      = PI;
        kidney.channelHalfAngle  = 0.34f;
        kidney.surf   = SURF_CONCRETE;

        ctx.addBowl(clover);
        ctx.addBowl(kidney);

        auto cloverR  = [&](float th) { return clover.rimRadius(th); };
        auto cloverRp = [&](float th) { return clover.rimRadiusDeriv(th); };
        auto kidneyR  = [&](float th) { return kidney.rimRadius(th); };
        auto kidneyRp = [&](float th) { return kidney.rimRadiusDeriv(th); };

        const float thC_start = clover.channelHalfAngle;
        const float thC_end   = TAU - clover.channelHalfAngle;
        const float thK_start = PI + kidney.channelHalfAngle;
        const float thK_end   = PI + TAU - kidney.channelHalfAngle;
        const int   segsC     = 52;
        const int   segsK     = 42;

        // 1) Smooth troweled concrete lower basins + watertight floors (u = 0.000 .. 0.865)
        auto& bowlConc = ctx.batcher.get(poolCell, MAT_CONCRETE_BOWL, false, LOD_MACRO);
        bowlConc.setColor({1.0f, 0.99f, 0.97f}, 1.0f);
        bowlConc.setUVScale(0.32f);
        bowlConc.curvedBowl(clover.center, cloverR, cloverRp,
                            clover.depth, clover.transW, clover.curveK,
                            segsC, 12, 0.0f, 0.865f, true, thC_start, thC_end);
        bowlConc.curvedBowl(kidney.center, kidneyR, kidneyRp,
                            kidney.depth, kidney.transW, kidney.curveK,
                            segsK, 12, 0.0f, 0.865f, true, thK_start, thK_end);

        // 2) Glazed Skate 3 blue pool tile upper band extending FLUSH to u = 1.000 (Bug D Fix: ZERO sliver!)
        auto& tileBand = ctx.batcher.get(poolCell, MAT_POOL_TILE, false, LOD_MACRO);
        tileBand.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        tileBand.setUVScale(0.95f);
        tileBand.curvedBowl(clover.center, cloverR, cloverRp,
                            clover.depth, clover.transW, clover.curveK,
                            segsC, 4, 0.865f, 1.000f, false, thC_start, thC_end);
        tileBand.curvedBowl(kidney.center, kidneyR, kidneyRp,
                            kidney.depth, kidney.transW, kidney.curveK,
                            segsK, 4, 0.865f, 1.000f, false, thK_start, thK_end);

        // 3) Smooth 5.5m Carved Concrete Roll-Through Channel Saddle connecting Clover (-2.8m) <-> Kidney (-2.2m)!
        // Visual loft shares exact endpoints with Clover & Kidney walls + splits cleanly at u = 0.865!
        {
            const float denom = 1.0f - std::sqrt(1.0f - clover.curveK * clover.curveK);
            auto evalBowlWallPt = [&](const BowlDef& bd, float th, float u) -> Vec3 {
                float R = bd.rimRadius(th);
                float rFlat = std::max(0.5f, R - bd.transW);
                float r = rFlat + u * bd.transW;
                float s = bd.curveK * u;
                float rt = std::sqrt(std::max(1e-5f, 1.0f - s * s));
                float y = -bd.depth + bd.depth * (1.0f - rt) / denom;
                return bd.center + Vec3(std::cos(th) * r, y, std::sin(th) * r);
            };

            // 3a) Smooth S-curve Channel Floor Saddle linking Clover flat floor (-2.8m) -> Kidney flat floor (-2.2m)
            const int nU = 10, nT = 12;
            unsigned baseF = (unsigned)bowlConc.v.size();
            for (int iv = 0; iv <= nU; iv++) {
                float vf = iv / (float)nU; // 0 = North side, 1 = South side
                float thC = lerpf(-clover.channelHalfAngle, clover.channelHalfAngle, vf);
                float thK = lerpf(PI + kidney.channelHalfAngle, PI - kidney.channelHalfAngle, vf);
                Vec3 pA = evalBowlWallPt(clover, thC, 0.0f);
                Vec3 pB = evalBowlWallPt(kidney, thK, 0.0f);
                float spanX = std::max(pB.x - pA.x, 0.2f);
                for (int it = 0; it <= nT; it++) {
                    float t = it / (float)nT;
                    float sm = t * t * (3.0f - 2.0f * t);
                    Vec3 pt(lerpf(pA.x, pB.x, t), lerpf(pA.y, pB.y, sm), lerpf(pA.z, pB.z, t));
                    float dydx = ((pB.y - pA.y) / spanX) * 6.0f * t * (1.0f - t);
                    Vec3 n = Vec3(-dydx, 1.0f, 0.0f).normalized();
                    bowlConc.vert(pt, n, pt.x * bowlConc.uvScale, -pt.z * bowlConc.uvScale, 0.80f);
                }
            }
            for (int iv = 0; iv < nU; iv++) {
                for (int it = 0; it < nT; it++) {
                    unsigned a0 = baseF + iv * (nT + 1) + it;
                    unsigned a1 = a0 + 1;
                    unsigned b0 = a0 + (nT + 1);
                    unsigned b1 = b0 + 1;
                    bowlConc.triFacing(a0, b1, a1, {0, 1, 0});
                    bowlConc.triFacing(a0, b0, b1, {0, 1, 0});
                }
            }

            // 3b) North & South Curved Channel Hip Walls (lower concrete u=0..0.865 + tile band u=0.865..1.000!)
            auto emitChannelWall = [&](MeshBuilder& target, float thC, float thK,
                                       float u0, float u1, int segU, int segT, bool isNorth) {
                std::vector<Vec3> grid((size_t)(segU + 1) * (size_t)(segT + 1));
                for (int ju = 0; ju <= segU; ju++) {
                    float u = lerpf(u0, u1, ju / (float)segU);
                    Vec3 pC = evalBowlWallPt(clover, thC, u);
                    Vec3 pK = evalBowlWallPt(kidney, thK, u);
                    for (int it = 0; it <= segT; it++) {
                        float t = it / (float)segT;
                        float sm = t * t * (3.0f - 2.0f * t);
                        grid[(size_t)ju * (segT + 1) + it] = {
                            lerpf(pC.x, pK.x, t),
                            lerpf(pC.y, pK.y, sm),
                            lerpf(pC.z, pK.z, t)
                        };
                    }
                }
                Vec3 inwardHint(0.0f, 0.35f, isNorth ? 1.0f : -1.0f);
                unsigned baseW = (unsigned)target.v.size();
                for (int ju = 0; ju <= segU; ju++) {
                    float u = lerpf(u0, u1, ju / (float)segU);
                    float ao = lerpf(0.78f, 1.0f, smoothstep(0.0f, 0.85f, u));
                    for (int it = 0; it <= segT; it++) {
                        int ju0 = std::max(0, ju - 1), ju1 = std::min(segU, ju + 1);
                        int it0 = std::max(0, it - 1), it1 = std::min(segT, it + 1);
                        Vec3 dU = grid[(size_t)ju1 * (segT + 1) + it] - grid[(size_t)ju0 * (segT + 1) + it];
                        Vec3 dT = grid[(size_t)ju * (segT + 1) + it1] - grid[(size_t)ju * (segT + 1) + it0];
                        Vec3 n = dT.cross(dU);
                        if (n.dot(inwardHint) < 0.0f) n = -n;
                        n = (n.len2() > 1e-8f) ? n.normalized() : inwardHint.normalized();
                        const Vec3& p = grid[(size_t)ju * (segT + 1) + it];
                        float uTex = (it / (float)segT) * 2.2f * target.uvScale;
                        float vTex = (u - u0) * (CLOVER_TW + CLOVER_D * 0.5f) * target.uvScale;
                        target.vert(p, n, uTex, vTex, ao);
                    }
                }
                for (int ju = 0; ju < segU; ju++) {
                    for (int it = 0; it < segT; it++) {
                        unsigned a0 = baseW + ju * (segT + 1) + it;
                        unsigned a1 = a0 + 1;
                        unsigned b0 = a0 + (segT + 1);
                        unsigned b1 = b0 + 1;
                        Vec3 nRef = (target.v[a0].norm + target.v[b1].norm).normalized();
                        target.triFacing(a0, a1, b1, nRef);
                        target.triFacing(a0, b1, b0, nRef);
                    }
                }
            };
            // North wall (Clover -0.30 <-> Kidney PI+0.34)
            emitChannelWall(bowlConc, -clover.channelHalfAngle, PI + kidney.channelHalfAngle, 0.0f,   0.865f, 10, 8, true);
            emitChannelWall(tileBand, -clover.channelHalfAngle, PI + kidney.channelHalfAngle, 0.865f, 1.000f,  4, 8, true);
            // South wall (Clover +0.30 <-> Kidney PI-0.34)
            emitChannelWall(bowlConc,  clover.channelHalfAngle, PI - kidney.channelHalfAngle, 0.0f,   0.865f, 10, 8, false);
            emitChannelWall(tileBand,  clover.channelHalfAngle, PI - kidney.channelHalfAngle, 0.865f, 1.000f,  4, 8, false);

            // 3c) Physics SplineRibbon for the 5.5m Carved Concrete Channel Saddle!
            // Matches Clover floor (-2.8m) at x=36.8 -> smooth S-curve -> Kidney floor (-2.2m) at x=44.2
            // with curved concrete side walls rising flush to y = 0.0 along the channel hips!
            SplineRibbon chanRibbon;
            chanRibbon.surf = SURF_CONCRETE;
            chanRibbon.alwaysOnRamp = false;
            chanRibbon.isDitch = true;
            const int rNodes = 10;
            for (int i = 0; i <= rNodes; i++) {
                float t = i / (float)rNodes;
                float sm = t * t * (3.0f - 2.0f * t);
                float x = lerpf(36.7f, 44.3f, t);
                float yFloor = lerpf(-CLOVER_D, -KIDNEY_D, sm);
                SplineRibbonNode nd;
                nd.pos        = {x, yFloor, CLOVER_Z};
                nd.halfWidth  = 2.02f;          // 4.04m wide flat roll-through channel floor
                nd.bankRad    = 0.0f;
                nd.wallWidth  = 1.08f;          // total channel width = 6.20m rim-to-rim
                nd.wallHeight = -yFloor;        // rises flush to y = 0.000m coping deck!
                nd.wallK      = 0.968f;
                nd.deckWidth  = 0.0f;
                chanRibbon.nodes.push_back(nd);
            }
            ctx.addRibbon(std::move(chanRibbon));
        }

        // 4) Watertight Deck Sealing exact 4m-aligned POOL_CUT [16, 64] x [-44, -8] at y = 0.0!
        {
            auto& deck = ctx.batcher.get(poolCell, MAT_CONCRETE_PLAZA, false, LOD_MACRO);
            deck.setColor({0.98f, 0.97f, 0.95f}, 1.0f);
            deck.setUVScale(PLAZA_UV);

            const float splitX = 40.40f;
            Vec3 pCS, nCS, pCN, nCN, pKN, nKN, pKS, nKS;
            evalBowlRimFrame(clover, thC_start, pCS, nCS);
            evalBowlRimFrame(clover, thC_end,   pCN, nCN);
            evalBowlRimFrame(kidney, thK_start, pKN, nKN);
            evalBowlRimFrame(kidney, thK_end,   pKS, nKS);

            Vec3 qCN = rayHitRectXZ(clover.center, thC_end,   POOL_CUT_X0, POOL_CUT_Z0, splitX, POOL_CUT_Z1, 0.0f);
            Vec3 qKN = rayHitRectXZ(kidney.center, thK_start, splitX, POOL_CUT_Z0, POOL_CUT_X1, POOL_CUT_Z1, 0.0f);
            Vec3 qN(splitX, 0.0f, std::min(qCN.z, qKN.z));

            Vec3 qCS = rayHitRectXZ(clover.center, thC_start, POOL_CUT_X0, POOL_CUT_Z0, splitX, POOL_CUT_Z1, 0.0f);
            Vec3 qKS = rayHitRectXZ(kidney.center, thK_end,   splitX, POOL_CUT_Z0, POOL_CUT_X1, POOL_CUT_Z1, 0.0f);
            Vec3 qS(splitX, 0.0f, std::max(qCS.z, qKS.z));

            emitBowlDeckToRect(deck, clover, segsC, thC_start, thC_end,
                               POOL_CUT_X0, POOL_CUT_Z0, splitX, POOL_CUT_Z1, &qS, &qN);
            emitBowlDeckToRect(deck, kidney, segsK, thK_start, thK_end,
                               splitX, POOL_CUT_Z0, POOL_CUT_X1, POOL_CUT_Z1, &qN, &qS);
            // Seal the 2 exact channel-neck bridge triangles cleanly (zero overlap, zero gap!)
            emitDeckTri(deck, pCN, pKN, qN);
            emitDeckTri(deck, pCS, qS,  pKS);

            // 5) Bug D Permanent Fix: 100% Welded, Zero-Gap Bullnose Coping Stones + Welded 10-Sided Chrome Pipe!
            auto& copingStone = ctx.batcher.get(poolCell, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);
            auto& copingPipe  = ctx.batcher.get(poolCell, MAT_METAL_CHROME,  true, LOD_OBSTACLE);
            copingStone.setColor({0.95f, 0.93f, 0.88f}, 1.0f);
            copingStone.setUVScale(0.65f);
            copingPipe.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            copingPipe.setUVScale(1.0f);

            std::vector<Vec3> cloverPts, kidneyPts, northBridgePts, southBridgePts;
            copingStone.bowlCopingRing(clover.center, cloverR, cloverRp, segsC,
                                       &copingPipe, 0.046f, 0.44f, 0.056f,
                                       thC_start, thC_end, false, &cloverPts);
            copingStone.bowlCopingRing(kidney.center, kidneyR, kidneyRp, segsK,
                                       &copingPipe, 0.046f, 0.44f, 0.056f,
                                       thK_start, thK_end, false, &kidneyPts);

            // Weld coping collars & pipes seamlessly across North (pCN->pKN) & South (pKS->pCS) channel bridges!
            emitWeldedCopingBridge(copingStone, copingPipe, pCN, nCN, pKN, nKN, 4, 0.046f, 0.44f, 0.056f, &northBridgePts);
            emitWeldedCopingBridge(copingStone, copingPipe, pKS, nKS, pCS, nCS, 4, 0.046f, 0.44f, 0.056f, &southBridgePts);

            // Assemble ONE unbroken closed Figure-8 EDGE_COPING loop (~98 smoothly chained edges!)
            std::vector<Vec3> fig8Loop;
            fig8Loop.reserve(cloverPts.size() + kidneyPts.size() + 4);
            for (const auto& p : cloverPts) fig8Loop.push_back(p);
            if (!northBridgePts.empty()) fig8Loop.push_back(northBridgePts[northBridgePts.size() / 2]);
            for (const auto& p : kidneyPts) fig8Loop.push_back(p);
            if (!southBridgePts.empty()) fig8Loop.push_back(southBridgePts[southBridgePts.size() / 2]);
            addClosedCopingEdgeLoop(ctx, fig8Loop);
        }

        // Painted pool-deck depth markers & tile drain accents
        auto& depthStripe = ctx.batcher.get(poolCell, MAT_CURB_RED, false, LOD_DETAIL);
        depthStripe.setColor({0.95f, 0.86f, 0.80f}, 1.0f);
        for (float ang : {2.15f, -2.65f}) {
            float rm = clover.rimRadius(ang);
            Vec3 dir(std::cos(ang), 0.0f, std::sin(ang));
            Vec3 tang(-dir.z, 0.0f, dir.x);
            Vec3 sc(CLOVER_X + dir.x * (rm + 0.72f), 0.009f, CLOVER_Z + dir.z * (rm + 0.72f));
            depthStripe.orientedBox(sc, tang, {0, 1, 0}, dir, {0.70f, 0.008f, 0.12f}, false, 0.95f);
        }

        // GapZone #1 (D3): CLOVER TO KIDNEY TRANSFER (1100 pts)
        ctx.addGap({{38.4f, -1.6f, -30.2f}, {42.8f, 6.8f, -21.8f}, "CLOVER TO KIDNEY TRANSFER", 1100});

        // --------------------------------------------------------------------
        // 3B. NW OVERVERT CRADLE / POCKET EXTENSION (Crowning Clover's NW Lobe!)
        // --------------------------------------------------------------------
        {
            // Clover NW lobe apex is at theta = -2*PI/3 (~24.5, -35.53).
            // Place a dramatic curved concrete Oververt Tombstone/Cradle Pocket directly behind it!
            const float cx0 = 21.0f, cx1 = 28.0f, cw = cx1 - cx0, ccx = 0.5f * (cx0 + cx1);
            const float czFoot = -35.6f, czLip = -37.6f, cRun = 2.0f, cH = 1.85f, cK = 0.978f;

            auto& cradleConc = ctx.batcher.get(poolCell, MAT_CONCRETE_BOWL, true, LOD_OBSTACLE);
            auto& archConc   = ctx.batcher.get(poolCell, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);
            auto& chrom      = ctx.batcher.get(poolCell, MAT_METAL_CHROME,  true, LOD_OBSTACLE);
            auto& graf1      = ctx.batcher.get(poolCell, MAT_GRAFFITI_1,    false, LOD_OBSTACLE);

            // Lower curved vertical-transition pocket wall (rideable up to +1.85m!)
            cradleConc.setColor({0.98f, 0.97f, 0.94f}, 1.0f);
            cradleConc.setUVScale(0.35f);
            cradleConc.quarterPipe({ccx, 0.0f, czFoot}, {0.0f, 0.0f, -1.0f}, cw, cRun, cH, 14, cK, 1.4f, true, true);
            ctx.addHF(cx0, czLip, cx1, czFoot, HF_QP_NEG_Z, 0.0f, cH, cK, SURF_CONCRETE, true);
            ctx.addSolid({{cx0, 0.0f, czLip - 1.4f}, {cx1, cH, czLip}, SURF_CONCRETE});

            // Sculpted Curved Concrete Oververt Cradle Hood arching forward from y = 1.85m -> 3.45m!
            const int arcSegs = 12;
            const float hoodR = 1.60f;
            const float thick = 0.42f;
            Vec3 hoodCenter(ccx, cH, czLip + hoodR);
            for (int i = 0; i < arcSegs; i++) {
                float a0 = lerpf(0.0f, PI * 0.58f, i / (float)arcSegs);
                float a1 = lerpf(0.0f, PI * 0.58f, (i + 1) / (float)arcSegs);
                // Inner curve curves up & forward (+Z) over the pocket!
                Vec3 rIn0(0.0f, std::sin(a0), -std::cos(a0));
                Vec3 rIn1(0.0f, std::sin(a1), -std::cos(a1));
                Vec3 pIn0 = hoodCenter + rIn0 * hoodR;
                Vec3 pIn1 = hoodCenter + rIn1 * hoodR;
                Vec3 pOu0 = hoodCenter + rIn0 * (hoodR + thick);
                Vec3 pOu1 = hoodCenter + rIn1 * (hoodR + thick);

                Vec3 inN = (-rIn0 - rIn1).normalized();
                Vec3 ouN = ( rIn0 + rIn1).normalized();
                float hw = cw * 0.5f;
                // Inner curved oververt concrete shell
                cradleConc.quad({ccx - hw, pIn0.y, pIn0.z}, {ccx + hw, pIn0.y, pIn0.z},
                                {ccx + hw, pIn1.y, pIn1.z}, {ccx - hw, pIn1.y, pIn1.z}, inN);
                // Outer concrete dome shell
                archConc.setColor({0.88f, 0.87f, 0.84f}, 1.0f);
                archConc.setUVScale(0.35f);
                archConc.quad({ccx + hw, pOu0.y, pOu0.z}, {ccx - hw, pOu0.y, pOu0.z},
                              {ccx - hw, pOu1.y, pOu1.z}, {ccx + hw, pOu1.y, pOu1.z}, ouN);
                // Side cheek caps
                archConc.quad({ccx - hw, pOu0.y, pOu0.z}, {ccx - hw, pIn0.y, pIn0.z},
                              {ccx - hw, pIn1.y, pIn1.z}, {ccx - hw, pOu1.y, pOu1.z}, {-1, 0, 0});
                archConc.quad({ccx + hw, pIn0.y, pIn0.z}, {ccx + hw, pOu0.y, pOu0.z},
                              {ccx + hw, pOu1.y, pOu1.z}, {ccx + hw, pIn1.y, pIn1.z}, { 1, 0, 0});
            }
            // Side concrete wing buttresses anchoring the cradle to the deck
            for (float sx : {cx0 - 0.35f, cx1 + 0.35f}) {
                archConc.bevelBoxMinMax({sx - 0.35f, 0.0f, czLip - 1.4f},
                                        {sx + 0.35f, cH + 0.65f, czFoot + 0.2f}, 0.04f, false, 0.72f);
            }
            // Graffiti artwork wrapping the back of the Oververt Cradle!
            graf1.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            graf1.quadUV({cx1 - 0.2f, 0.25f, czLip - 1.43f}, {cx0 + 0.2f, 0.25f, czLip - 1.43f},
                         {cx0 + 0.2f, cH + 1.15f, czLip - 1.43f}, {cx1 - 0.2f, cH + 1.15f, czLip - 1.43f},
                         {0, 0, -1}, {0, 0}, {1, 0}, {1, 1}, {0, 1});

            // Elevated Cradle Chrome Coping Pipe + Chained EDGE_COPING along lip!
            chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            std::vector<Vec3> cradlePts;
            for (int i = 0; i <= 4; i++) {
                float px = lerpf(cx0, cx1, i / 4.0f);
                cradlePts.push_back({px, cH + 0.04f, czLip + 0.03f});
            }
            chrom.cylinder(cradlePts.front(), cradlePts.back(), 0.048f, 10, true);
            ctx.addEdgeChain(cradlePts, {0.0f, 0.92f, 0.39f}, EDGE_COPING, false);

            // GapZone #2 (D3): OVERVERT CRADLE AIR (1250 pts)
            ctx.addGap({{cx0 - 0.5f, 0.95f, czLip - 0.8f}, {cx1 + 0.5f, 8.8f, czFoot + 2.8f},
                        "OVERVERT CRADLE AIR", 1250});
        }
    }

    // ------------------------------------------------------------------------
    // 3C. NORTH GRAFFITI ART WALLS (MAT_GRAFFITI_1/2/3) & EAST POOL QUARTERPIPE
    // ------------------------------------------------------------------------
    {
        const int cNorth = spatialCell(42.0f, -49.0f);
        auto& wall  = ctx.batcher.get(cNorth, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);
        auto& graf1 = ctx.batcher.get(cNorth, MAT_GRAFFITI_1, false, LOD_OBSTACLE);
        auto& graf2 = ctx.batcher.get(cNorth, MAT_GRAFFITI_2, false, LOD_OBSTACLE);
        auto& graf3 = ctx.batcher.get(cNorth, MAT_GRAFFITI_3, false, LOD_OBSTACLE);
        auto& graf4 = ctx.batcher.get(cNorth, MAT_GRAFFITI_4, false, LOD_OBSTACLE);

        // 4 Architectural Concrete Graffiti Mural Bays along Z = -49.5 facing South (+Z) over the pools!
        // Extended East to X = 79.4 to showcase the vibrant V3 Nano Banana MAT_GRAFFITI_4 Grizzly feature wall!
        const float wz0 = -50.2f, wz1 = -49.4f, wallH = 3.4f;
        wall.setColor({0.88f, 0.87f, 0.84f}, 1.0f);
        wall.setUVScale(0.35f);
        wall.bevelBoxMinMax({14.0f, 0.0f, wz0}, {79.4f, wallH, wz1}, 0.05f, false, 0.72f);
        ctx.addSolid({{14.0f, 0.0f, wz0}, {79.4f, wallH, wz1}, SURF_CONCRETE});

        // Concrete frame pilasters dividing all 4 giant graffiti murals
        for (float px : {14.2f, 32.0f, 50.0f, 67.8f, 79.2f}) {
            wall.bevelBoxMinMax({px - 0.45f, 0.0f, wz0 - 0.15f}, {px + 0.45f, wallH + 0.35f, wz1 + 0.18f}, 0.04f, false, 0.74f);
        }
        // Low skateable kicker/grind curb running flush in front of all 4 graffiti mural bays!
        ctx.addCopingLedge(15.0f, wz1, 78.6f, wz1 + 0.85f, 0.0f, 0.42f, MAT_CONCRETE_PLAZA, true, EDGE_LEDGE, LOD_OBSTACLE);

        // Vibrant Graffiti Murals 1, 2, 3 & V3 Nano Banana Feature Mural #4!
        graf1.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        graf1.quadUV({15.0f, 0.48f, wz1 + 0.04f}, {31.2f, 0.48f, wz1 + 0.04f},
                     {31.2f, wallH - 0.15f, wz1 + 0.04f}, {15.0f, wallH - 0.15f, wz1 + 0.04f},
                     {0, 0, 1}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
        graf2.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        graf2.quadUV({32.8f, 0.48f, wz1 + 0.04f}, {49.2f, 0.48f, wz1 + 0.04f},
                     {49.2f, wallH - 0.15f, wz1 + 0.04f}, {32.8f, wallH - 0.15f, wz1 + 0.04f},
                     {0, 0, 1}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
        graf3.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        graf3.quadUV({50.8f, 0.48f, wz1 + 0.04f}, {67.0f, 0.48f, wz1 + 0.04f},
                     {67.0f, wallH - 0.15f, wz1 + 0.04f}, {50.8f, wallH - 0.15f, wz1 + 0.04f},
                     {0, 0, 1}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
        graf4.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        graf4.quadUV({68.6f, 0.48f, wz1 + 0.04f}, {78.5f, 0.48f, wz1 + 0.04f},
                     {78.5f, wallH - 0.15f, wz1 + 0.04f}, {68.6f, wallH - 0.15f, wz1 + 0.04f},
                     {0, 0, 1}, {0, 0}, {1, 0}, {1, 1}, {0, 1});

        // Sponsor Banners & Pole Flags flanking the Memorial Park Graffiti Wall
        world_props::addSponsorBanner(ctx.batcher, -1, {24.0f, wallH, wz0 + 0.4f}, 0.0f, 7.2f, 2.0f, 3.0f, MAT_BANNER_1);
        world_props::addSponsorBanner(ctx.batcher, -1, {56.0f, wallH, wz0 + 0.4f}, 0.0f, 7.2f, 2.0f, 3.0f, MAT_BANNER_2);
        world_props::addPoleFlag(ctx.batcher, -1, {12.5f, 0.0f, -49.0f}, 0.2f, 6.4f, MAT_BANNER_1);
        world_props::addPoleFlag(ctx.batcher, -1, {80.2f, 0.0f, -49.0f}, 0.2f, 6.4f, MAT_BANNER_2);

        // East Pool-Deck Return Quarterpipe (X[73.5, 79.0], Z[-36, -16], facing -X back toward Kidney!)
        const float qpXFoot = 73.5f, qpXLip = 76.7f, qpDeckX1 = 79.2f, qpH = 2.4f, qpK = 0.968f;
        const float qpZ0 = -36.0f, qpZ1 = -16.0f, qpZC = 0.5f * (qpZ0 + qpZ1);
        auto& qpConc = ctx.batcher.getAt(qpXLip, qpZC, MAT_CONCRETE_BOWL, true, LOD_OBSTACLE);
        auto& qpChrom = ctx.batcher.getAt(qpXLip, qpZC, MAT_METAL_CHROME, true, LOD_OBSTACLE);
        qpConc.setColor({0.97f, 0.96f, 0.94f}, 1.0f);
        qpConc.setUVScale(0.36f);
        qpConc.quarterPipe({qpXFoot, 0.0f, qpZC}, {1.0f, 0.0f, 0.0f}, qpZ1 - qpZ0, qpXLip - qpXFoot, qpH, 16, qpK, qpDeckX1 - qpXLip, true, true);
        ctx.addHF(qpXFoot, qpZ0, qpXLip, qpZ1, HF_QP_POS_X, 0.0f, qpH, qpK, SURF_CONCRETE, true);
        ctx.addSolid({{qpXLip, 0.0f, qpZ0}, {qpDeckX1, qpH, qpZ1}, SURF_CONCRETE});
        qpChrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        qpChrom.cylinder({qpXLip, qpH + 0.04f, qpZ0}, {qpXLip, qpH + 0.04f, qpZ1}, 0.046f, 10, true);
        ctx.addEdge({{qpXLip, qpH + 0.05f, qpZ0}, {qpXLip, qpH + 0.05f, qpZ1}, {-0.38f, 0.92f, 0.0f}, EDGE_COPING, -1, -1});
        ctx.addDeckRail({qpDeckX1 - 0.15f, qpH, qpZ0 + 0.15f}, {qpDeckX1 - 0.15f, qpH, qpZ1 - 0.15f}, 1.1f, false, LOD_OBSTACLE);
    }

    // ------------------------------------------------------------------------
    // 3D. 4-SIDED CURVED CONCRETE VOLCANO AT (+36, +6)
    // ------------------------------------------------------------------------
    {
        const float vx = 36.0f, vz = 6.0f;
        const float vW = 11.0f, vD = 11.0f, vH = 1.75f, vTopFrac = 0.24f, vK = 0.90f;
        const int vCell = spatialCell(vx, vz); // Cell 10

        auto& conc  = ctx.batcher.get(vCell, MAT_CONCRETE_BOWL, true, LOD_OBSTACLE);
        auto& chrom = ctx.batcher.get(vCell, MAT_METAL_CHROME,  true, LOD_OBSTACLE);
        conc.setColor({0.97f, 0.96f, 0.93f}, 1.0f);
        conc.setUVScale(0.38f);
        conc.volcano({vx, 0.0f, vz}, vW, vD, vH, vTopFrac, vK, false, 32, 12);

        // Exact matching HF_VOLCANO collision (p0=0, p1=H, p2=k, p3=topFrac, p4=0.0 square 4-sided!)
        ctx.addHF(vx - vW * 0.5f, vz - vD * 0.5f, vx + vW * 0.5f, vz + vD * 0.5f,
                  HF_VOLCANO, 0.0f, vH, vK, SURF_CONCRETE, true, vTopFrac, 0.0f);

        // Brushed chrome coping rim around the 2.64m x 2.64m square Volcano top cap!
        float tx = (vW * 0.5f) * vTopFrac;
        float tz = (vD * 0.5f) * vTopFrac;
        std::vector<Vec3> capPts = {
            {vx - tx, vH + 0.032f, vz - tz},
            {vx + tx, vH + 0.032f, vz - tz},
            {vx + tx, vH + 0.032f, vz + tz},
            {vx - tx, vH + 0.032f, vz + tz}
        };
        chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        for (int i = 0; i < 4; i++) {
            chrom.cylinder(capPts[i], capPts[(i + 1) % 4], 0.038f, 8, true);
        }
        ctx.addEdgeChain(capPts, {0, 1, 0}, EDGE_COPING, true);

        // GapZone #3 (D3): VOLCANO LAUNCH (800 pts)
        ctx.addGap({{vx - 4.2f, vH + 0.15f, vz - 4.2f}, {vx + 4.2f, 8.0f, vz + 4.2f}, "VOLCANO LAUNCH", 800});
    }

    // ------------------------------------------------------------------------
    // 3E. 2.3m CONCRETE SPINE TRANSFER (X = +60, Z[-2, +14]) + RETURN QUARTERPIPE
    //     + CURVED GRANITE LEDGE FLOW LINKING VOLCANO <-> SPINE!
    // ------------------------------------------------------------------------
    {
        const float spX = 60.0f, spZ0 = -2.0f, spZ1 = 14.0f, spZC = 0.5f * (spZ0 + spZ1);
        const float spW = spZ1 - spZ0, spRun = 2.8f, spH = 2.30f, spK = 0.968f;
        const int spCell = spatialCell(spX, spZC);

        auto& conc  = ctx.batcher.get(spCell, MAT_CONCRETE_BOWL, true, LOD_OBSTACLE);
        auto& chrom = ctx.batcher.get(spCell, MAT_METAL_CHROME,  true, LOD_OBSTACLE);
        conc.setColor({0.97f, 0.96f, 0.94f}, 1.0f);
        conc.setUVScale(0.36f);

        // Back-to-back curved transitions meeting cleanly at X = 60.0!
        conc.quarterPipe({spX - spRun, 0.0f, spZC}, { 1.0f, 0.0f, 0.0f}, spW, spRun, spH, 16, spK, 0.0f, true, false);
        conc.quarterPipe({spX + spRun, 0.0f, spZC}, {-1.0f, 0.0f, 0.0f}, spW, spRun, spH, 16, spK, 0.0f, true, false);
        ctx.addHF(spX - spRun, spZ0, spX,         spZ1, HF_QP_POS_X, 0.0f, spH, spK, SURF_CONCRETE, true);
        ctx.addHF(spX,         spZ0, spX + spRun, spZ1, HF_QP_NEG_X, 0.0f, spH, spK, SURF_CONCRETE, true);

        // Internal concrete core strictly below both curves (at ±0.5m, y = 1.44m > 1.25m)
        ctx.addSolid({{spX - 0.45f, 0.0f, spZ0}, {spX + 0.45f, 1.25f, spZ1}, SURF_CONCRETE});

        // Heavy welded chrome spine coping tube crowning X = 60.0 + EDGE_COPING!
        chrom.setColor({0.96f, 0.97f, 1.00f}, 1.0f);
        chrom.cylinder({spX, spH + 0.045f, spZ0}, {spX, spH + 0.045f, spZ1}, 0.056f, 12, true);
        ctx.addEdge({{spX, spH + 0.055f, spZ0}, {spX, spH + 0.055f, spZ1}, {0, 1, 0}, EDGE_COPING, -1, -1});

        // GapZone #4 (D3): MEMORIAL SPINE TRANSFER (950 pts)
        ctx.addGap({{spX - 1.3f, spH + 0.05f, spZ0}, {spX + 1.3f, 9.2f, spZ1}, "MEMORIAL SPINE TRANSFER", 950});

        // Sweeping Curved Marble/Granite Skate Ledge connecting Volcano (X=41.5) <-> Spine (X=57.2)!
        // Stays strictly inside X[43.2, 49.8] to keep AI Skater Path 4 (X=51.5) 100% unobstructed!
        {
            std::vector<Vec3> arcPts;
            const int arcSegs = 6;
            for (int i = 0; i <= arcSegs; i++) {
                float u = i / (float)arcSegs;
                float ang = lerpf(PI * 0.92f, PI * 0.25f, u);
                float px = 46.8f + 3.4f * std::cos(ang);
                float pz = 11.2f - 7.8f * std::sin(ang);
                arcPts.push_back({px, 0.0f, pz});
            }
            addParkCurvedLedge(ctx, arcPts, 0.0f, 0.56f, 0.54f, MAT_MARBLE_PLAZA);
        }

        // East Return Quarterpipe (X[73.5, 79.2], Z[-2, +15], facing -X back across the Spine!)
        const float rqFoot = 73.5f, rqLip = 76.7f, rqDeckX1 = 79.2f, rqH = 2.45f;
        conc.quarterPipe({rqFoot, 0.0f, 6.5f}, {1.0f, 0.0f, 0.0f}, 17.0f, rqLip - rqFoot, rqH, 16, spK, rqDeckX1 - rqLip, true, true);
        ctx.addHF(rqFoot, -2.0f, rqLip, 15.0f, HF_QP_POS_X, 0.0f, rqH, spK, SURF_CONCRETE, true);
        ctx.addSolid({{rqLip, 0.0f, -2.0f}, {rqDeckX1, rqH, 15.0f}, SURF_CONCRETE});
        chrom.cylinder({rqLip, rqH + 0.04f, -2.0f}, {rqLip, rqH + 0.04f, 15.0f}, 0.048f, 10, true);
        ctx.addEdge({{rqLip, rqH + 0.05f, -2.0f}, {rqLip, rqH + 0.05f, 15.0f}, {-0.38f, 0.92f, 0.0f}, EDGE_COPING, -1, -1});
        ctx.addDeckRail({rqDeckX1 - 0.15f, rqH, -1.85f}, {rqDeckX1 - 0.15f, rqH, 14.85f}, 1.1f, false, LOD_OBSTACLE);
    }

    // ------------------------------------------------------------------------
    // 3F. STREET PLAZA SECTION (A-Frame Funbox, Rainbow Rail, Bump-to-Trash/Bar,
    //     Manny Pad, Ledges & Skate Shop Kiosk)
    // ------------------------------------------------------------------------
    {
        const int stCell = spatialCell(26.0f, 14.0f); // Cell 10
        auto& conc   = ctx.batcher.get(stCell, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
        auto& chrom  = ctx.batcher.get(stCell, MAT_METAL_CHROME,   true, LOD_OBSTACLE);
        auto& red    = ctx.batcher.get(stCell, MAT_CURB_RED,       true, LOD_OBSTACLE);

        // 1) A-Frame Funbox (X[14.5, 27.5], Z[+3.0, +9.0], H = 0.94m) with Kinked Rail & Waxed Red Hubba!
        const float fbZ0 = 3.0f, fbZ1 = 9.0f, fbZC = 6.0f, fbW = 6.0f, fbH = 0.94f;
        conc.setColor({0.98f, 0.97f, 0.95f}, 1.0f);
        conc.setUVScale(0.42f);
        conc.bevelBoxMinMax({18.5f, 0.0f, fbZ0}, {23.5f, fbH, fbZ1}, 0.032f, false, 0.72f);
        ctx.addSolid({{18.5f, 0.0f, fbZ0}, {23.5f, fbH, fbZ1}, SURF_CONCRETE});
        ctx.addLedgeBoxEdges(18.5f, fbZ0, 23.5f, fbZ1, fbH + 0.01f, EDGE_LEDGE);

        conc.bank({14.5f, 0.0f, fbZC}, { 1.0f, 0.0f, 0.0f}, fbW, 4.0f, fbH, true, false);
        conc.bank({27.5f, 0.0f, fbZC}, {-1.0f, 0.0f, 0.0f}, fbW, 4.0f, fbH, true, false);
        ctx.addHF(14.5f, fbZ0, 18.5f, fbZ1, HF_LINEAR_X, 0.0f, fbH, 0.0f, SURF_CONCRETE, false);
        ctx.addHF(23.5f, fbZ0, 27.5f, fbZ1, HF_LINEAR_X, fbH, 0.0f, 0.0f, SURF_CONCRETE, false);

        // Center Kinked A-Frame Rail (3 seamlessly chained EDGE_RAILs!)
        chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        chrom.setUVScale(1.0f);
        {
            Vec3 r0(14.9f, 0.56f,        fbZC);
            Vec3 r1(18.5f, fbH + 0.52f,  fbZC);
            Vec3 r2(23.5f, fbH + 0.52f,  fbZC);
            Vec3 r3(27.1f, 0.56f,        fbZC);
            chrom.tubeRail(r0, r1, 0.042f, 0.08f, fbH,   1, 10, true,  false);
            chrom.tubeRail(r1, r2, 0.042f, fbH,   fbH,   1, 10, true,  true);
            chrom.tubeRail(r2, r3, 0.042f, fbH,   0.08f, 1, 10, false, true);
            ctx.addEdgeChain({r0, r1, r2, r3}, {0, 1, 0}, EDGE_RAIL, false);
        }

        // North Waxed Red A-Frame Hubba Ledge (3 chained EDGE_HUBBAs!)
        {
            const float hz0 = 2.15f, hz1 = 2.98f, hzc = 0.5f * (hz0 + hz1), hw = hz1 - hz0;
            red.setColor({1.0f, 0.98f, 0.95f}, 1.0f);
            red.setUVScale(0.55f);
            red.bevelBoxMinMax({18.5f, 0.0f, hz0}, {23.5f, fbH + 0.34f, hz1}, 0.028f, false, 0.72f);
            red.bank({14.5f, 0.34f, hzc}, { 1.0f, 0.0f, 0.0f}, hw, 4.0f, fbH, true, false);
            red.bank({27.5f, 0.34f, hzc}, {-1.0f, 0.0f, 0.0f}, hw, 4.0f, fbH, true, false);
            red.bevelBoxMinMax({14.5f, 0.0f, hz0}, {18.5f, 0.34f, hz1}, 0.02f, false, 0.72f);
            red.bevelBoxMinMax({23.5f, 0.0f, hz0}, {27.5f, 0.34f, hz1}, 0.02f, false, 0.72f);
            ctx.addSolid({{18.5f, 0.0f, hz0}, {23.5f, fbH + 0.34f, hz1}, SURF_CONCRETE});
            ctx.addHF(14.5f, hz0, 18.5f, hz1, HF_LINEAR_X, 0.34f, fbH + 0.34f, 0.0f, SURF_CONCRETE, false);
            ctx.addHF(23.5f, hz0, 27.5f, hz1, HF_LINEAR_X, fbH + 0.34f, 0.34f, 0.0f, SURF_CONCRETE, false);

            Vec3 h0(14.6f, 0.36f, hz0 + 0.04f);
            Vec3 h1(18.5f, fbH + 0.36f, hz0 + 0.04f);
            Vec3 h2(23.5f, fbH + 0.36f, hz0 + 0.04f);
            Vec3 h3(27.4f, 0.36f, hz0 + 0.04f);
            chrom.cylinder(h0, h1, 0.018f, 8, true);
            chrom.cylinder(h1, h2, 0.018f, 8, true);
            chrom.cylinder(h2, h3, 0.018f, 8, true);
            ctx.addEdgeChain({h0, h1, h2, h3}, {0, 1, 0}, EDGE_HUBBA, false);
        }

        // 2) Iconic 6-Segment Arched Rainbow Grind Rail (X[32.0, 42.0], Z = +18.5, peak y = 1.08m!)
        {
            const int rSegs = 6;
            std::vector<Vec3> rbPts;
            rbPts.reserve(rSegs + 1);
            for (int i = 0; i <= rSegs; i++) {
                float u = i / (float)rSegs; // 0..1
                float s = 2.0f * u - 1.0f;  // -1..+1
                float rx = lerpf(32.0f, 42.0f, u);
                float ry = 0.42f + 0.66f * (1.0f - s * s);
                rbPts.push_back({rx, ry, 18.5f});
            }
            for (int i = 0; i < rSegs; i++) {
                bool endA = (i == 0 || i == 2 || i == 4);
                bool endB = (i == rSegs - 1);
                chrom.tubeRail(rbPts[i], rbPts[i + 1], 0.044f, 0.0f, 0.0f, 0, 10, endA, endB);
            }
            ctx.addEdgeChain(rbPts, {0, 1, 0}, EDGE_RAIL, false);
        }

        // 3) Classic Skate 3 Bump-to-Trashcan / Bar Combo Line (X[32.5, 44.2], Z[+22.0, +24.2], clears AI Path 4!)
        {
            conc.setColor({0.97f, 0.96f, 0.93f}, 1.0f);
            conc.setUVScale(0.42f);
            conc.bank({32.5f, 0.0f, 23.1f}, {1.0f, 0.0f, 0.0f}, 2.2f, 3.0f, 0.54f, true, true);
            ctx.addHF(32.5f, 22.0f, 35.5f, 24.2f, HF_LINEAR_X, 0.0f, 0.54f, 0.0f, SURF_CONCRETE, false);
            ctx.addSolid({{35.1f, 0.0f, 22.0f}, {35.5f, 0.42f, 24.2f}, SURF_CONCRETE});

            // Bonkable / ollieable street trash can directly after launch bump!
            world_props::addTrashBin(ctx, {36.6f, 0.0f, 23.1f}, 0.0f);

            // Sleek 5.8m Chrome Flatbar Rail catching skaters clearing the trash bin!
            chrom.tubeRail({38.0f, 0.64f, 23.1f}, {43.8f, 0.64f, 23.1f}, 0.042f, 0.0f, 0.0f, 1, 10, true, true);
            ctx.addEdge({{38.0f, 0.65f, 23.1f}, {43.8f, 0.65f, 23.1f}, {0, 1, 0}, EDGE_RAIL, -1, -1});
            ctx.addGap({{35.6f, 0.45f, 21.8f}, {38.4f, 4.5f, 24.4f}, "MEMORIAL BUMP TO TRASH", 700});
        }

        // 4) Manny Pad, Waxed Yellow Ledge, Long Waxed Red Street Curb & Flatbar Rail!
        // (Carefully placed to keep Floodlight #3 at (26, 11.5, 16) completely clear!)
        ctx.addCopingLedge(13.5f, 16.5f, 21.5f, 19.6f, 0.0f, 0.34f, MAT_MARBLE_PLAZA, true,  EDGE_LEDGE, LOD_OBSTACLE);
        ctx.addCopingLedge(13.5f, 22.0f, 22.5f, 24.0f, 0.0f, 0.62f, MAT_CURB_YELLOW,  true,  EDGE_LEDGE, LOD_OBSTACLE);
        ctx.addCopingLedge(29.0f, 25.0f, 45.0f, 26.0f, 0.0f, 0.24f, MAT_CURB_RED,     false, EDGE_LEDGE, LOD_OBSTACLE);

        // Street Flatbar Rail east of the Rainbow Rail
        chrom.tubeRail({45.5f, 0.50f, 18.5f}, {53.0f, 0.50f, 18.5f}, 0.042f, 0.0f, 0.0f, 1, 10, true, true);
        ctx.addEdge({{45.5f, 0.51f, 18.5f}, {53.0f, 0.51f, 18.5f}, {0, 1, 0}, EDGE_RAIL, -1, -1});

        // Memorial Park Skate Shop Kiosk facing North (-Z) along South Park Promenade (X[17.75, 27.25], Z[28.2, 32.0])
        world_props::addStorefrontBlock(ctx, {22.5f, 0.0f, 28.2f}, PI, 9.5f, 3.8f, 5.2f);
    }

    // ------------------------------------------------------------------------
    // 3G. SPECTATOR BLEACHERS + SHADE CANOPY + BLEACHER ROOF TRANSFER GAP!
    // ------------------------------------------------------------------------
    {
        // Bleachers at (62.0, 0.0, 25.4), yaw = 0 -> X[55.0, 69.0], Z[25.4, 29.2], facing North (-Z)!
        world_props::addBleachers(ctx.batcher, ctx.world, -1, {62.0f, 0.0f, 25.4f}, 0.0f, 14.0f, 5, true);

        const int bCell = spatialCell(62.0f, 27.0f);
        auto& steel = ctx.batcher.get(bCell, MAT_METAL_STEEL,      true, LOD_OBSTACLE);
        auto& corr  = ctx.batcher.get(bCell, MAT_CORRUGATED_METAL, true, LOD_OBSTACLE);
        auto& conc  = ctx.batcher.get(bCell, MAT_CONCRETE_PLAZA,   true, LOD_OBSTACLE);
        auto& chrom = ctx.batcher.get(bCell, MAT_METAL_CHROME,     true, LOD_OBSTACLE);

        // Cantilevered Spectator Shade Canopy Roof over the bleachers (y = 3.55m, skateable metal roof!)
        const float roofY = 3.55f;
        steel.setColor({0.25f, 0.30f, 0.36f}, 1.0f);
        steel.setUVScale(0.6f);
        for (float px : {55.4f, 62.0f, 68.6f}) {
            steel.cylinder({px, 0.0f, 29.35f}, {px, roofY, 29.35f}, 0.095f, 8, true);
            steel.cylinder({px, roofY - 0.10f, 29.35f}, {px, roofY - 0.10f, 25.3f}, 0.075f, 8, true);
            steel.cylinder({px, roofY - 1.10f, 29.35f}, {px, roofY - 0.12f, 27.0f}, 0.055f, 6, false);
        }
        corr.setColor({0.22f, 0.44f, 0.64f}, 1.0f); // Port Carverton coastal blue canopy
        corr.setUVScale(0.55f);
        corr.bevelBoxMinMax({54.8f, roofY - 0.14f, 25.2f}, {69.2f, roofY + 0.06f, 29.5f}, 0.03f, true, 0.86f);
        // Solid roof slab strictly at canopy level so skaters can ride across the roof or drop in!
        ctx.addSolid({{54.8f, roofY - 0.18f, 25.2f}, {69.2f, roofY + 0.06f, 29.5f}, SURF_METAL});
        // Chrome front roof grind edge!
        chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        chrom.cylinder({54.8f, roofY + 0.08f, 25.22f}, {69.2f, roofY + 0.08f, 25.22f}, 0.036f, 8, true);
        ctx.addEdge({{54.8f, roofY + 0.09f, 25.22f}, {69.2f, roofY + 0.09f, 25.22f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});

        // Flanking Curved Concrete Launch & Landing Transfer Banks (X[48.5..54.5] & X[69.5..75.5])
        // so skaters can launch cleanly onto & over the Bleacher Roof!
        conc.setColor({0.96f, 0.95f, 0.92f}, 1.0f);
        conc.setUVScale(0.38f);
        conc.curvedRampProfile({48.5f, 0.0f, 27.2f}, {1.0f, 0.0f, 0.0f}, 4.2f, 6.0f, 12,
            [](float u, float& outY, float& outSlope) {
                outY = 2.65f * u * u;
                outSlope = (2.65f / 6.0f) * 2.0f * u;
            }, true, false, true, 0.0f);
        ctx.addHF(48.5f, 25.1f, 54.5f, 29.3f, HF_MEGA_KICKER, 0.0f, 2.65f, 0.0f, SURF_CONCRETE, true);
        ctx.addSolid({{52.6f, 0.0f, 25.1f}, {54.5f, 1.10f, 29.3f}, SURF_CONCRETE});

        conc.bank({75.5f, 0.0f, 27.2f}, {-1.0f, 0.0f, 0.0f}, 4.2f, 6.0f, 2.65f, true, true);
        ctx.addHF(69.5f, 25.1f, 75.5f, 29.3f, HF_LINEAR_X, 2.65f, 0.0f, 0.0f, SURF_CONCRETE, true);
        ctx.addSolid({{69.5f, 0.0f, 25.1f}, {71.2f, 1.45f, 29.3f}, SURF_CONCRETE});

        // GapZone #5 (D3): BLEACHER ROOF TRANSFER (850 pts)
        ctx.addGap({{54.5f, 2.60f, 24.5f}, {69.5f, 10.5f, 29.8f}, "BLEACHER ROOF TRANSFER", 850});
    }

    // ------------------------------------------------------------------------
    // 3H. MEMORIAL PARK PROPS, SPECTATOR UMBRELLAS, POLE JAMS, FENCING, TREES
    //     & 4 REQUIRED FLOODLIGHTS (ZERO OBSTRUCTION TO POOL_CUT OR WARP #3!)
    // ------------------------------------------------------------------------
    {
        // Exact 4 District 3 Floodlights from Masterplan #58/#70!
        addExactFloodlight(ctx, {16.0f, 12.0f, -40.0f}, 0.0f,  0.65f);
        addExactFloodlight(ctx, {58.0f, 12.0f, -40.0f}, 0.0f,  2.35f);
        addExactFloodlight(ctx, {26.0f, 11.5f,  16.0f}, 0.0f, -0.75f);
        addExactFloodlight(ctx, {66.0f, 11.5f,  10.0f}, 0.0f, -2.55f);

        // Colorful Spectator Café Umbrellas around Bleachers, Skate Shop Kiosk & Outer Pool Deck
        // (Strictly outside POOL_CUT X[16,64], Z[-44,-8], AI Path 4, and Warp #3 (22.7, -26.0)!)
        world_props::addCafeUmbrella(ctx, {45.8f, 0.0f,  26.8f}, 0.2f,  {0.92f, 0.44f, 0.16f}); // sunset orange
        world_props::addCafeUmbrella(ctx, {48.2f, 0.0f,  23.4f}, 0.8f,  {0.16f, 0.62f, 0.76f}); // ocean teal
        world_props::addCafeUmbrella(ctx, {29.0f, 0.0f,  29.5f}, -0.3f, {0.92f, 0.74f, 0.18f}); // california gold
        world_props::addCafeUmbrella(ctx, {15.8f, 0.0f,  26.0f}, 0.5f,  {0.88f, 0.28f, 0.24f}); // coral red
        world_props::addCafeUmbrella(ctx, {12.8f, 0.0f, -15.5f}, 0.0f,  {0.16f, 0.62f, 0.76f}); // poolside west lounge
        world_props::addCafeUmbrella(ctx, {73.8f, 0.0f, -45.2f}, 1.1f,  {0.92f, 0.74f, 0.18f}); // poolside NE lounge

        // Angled Yellow Skate 3 Pole Jams connecting Pool Deck, Spine & Street Plaza
        world_props::addPoleJam(ctx, {29.5f, 0.0f, -3.5f},  0.00f, 1.05f);
        world_props::addPoleJam(ctx, {54.0f, 0.0f, 15.5f}, -0.35f, 1.05f);
        world_props::addPoleJam(ctx, {67.5f, 0.0f, 19.5f},  0.25f, 1.02f);

        // Grindable Chrome Bike Racks, Street Trash Bins & Electrical Boxes
        world_props::addBikeRack(ctx, {11.6f, 0.0f,  10.5f}, PI * 0.5f);
        world_props::addBikeRack(ctx, {37.5f, 0.0f,  29.5f}, 0.0f);
        world_props::addBikeRack(ctx, {68.5f, 0.0f,  -6.0f}, 0.0f);

        world_props::addTrashBin(ctx, {53.5f, 0.0f,  24.0f}, 0.0f);
        world_props::addTrashBin(ctx, {13.2f, 0.0f,  -3.5f}, 0.0f);
        world_props::addTrashBin(ctx, {70.5f, 0.0f, -41.5f}, 0.0f);
        world_props::addTrashBin(ctx, {28.2f, 0.0f,  26.6f}, 0.0f);

        world_props::addElectricalBox(ctx, {12.2f, 0.0f, -34.0f}, PI * 0.5f);
        world_props::addElectricalBox(ctx, {78.8f, 0.0f, -47.5f}, 0.0f);
        world_props::addElectricalBox(ctx, {78.8f, 0.0f,  17.5f}, PI * 0.5f);

        // Crisp Painted Park Entry Crosswalks
        world_props::addCrosswalk(ctx, {11.2f, 0.0f,  -5.0f}, -PI * 0.5f, 8.0f, 2.4f);
        world_props::addCrosswalk(ctx, {41.0f, 0.0f, -51.6f},  0.0f,      8.0f, 2.4f);

        // Skate benches, brick planters with trees, palms, fire hydrant & perimeter fencing
        world_props::addSkateBench(ctx.batcher, ctx.world, -1, {14.0f, 0.0f, -4.5f}, 0.0f, 2.6f, true);
        world_props::addSkateBench(ctx.batcher, ctx.world, -1, {47.0f, 0.0f, -4.5f}, 0.0f, 2.6f, true);
        world_props::addSkateBench(ctx.batcher, ctx.world, -1, {33.0f, 0.0f, 29.0f}, 0.0f, 2.6f, true);

        world_props::addBrickPlanter(ctx.batcher, ctx.world, -1, {13.5f, 0.0f, -45.5f}, 1.7f, 1.7f, 0.56f, true, 311);
        world_props::addBrickPlanter(ctx.batcher, ctx.world, -1, {68.5f, 0.0f, -44.0f}, 1.7f, 1.7f, 0.56f, true, 312);
        world_props::addBrickPlanter(ctx.batcher, ctx.world, -1, {13.8f, 0.0f,  28.5f}, 1.6f, 1.6f, 0.54f, true, 313);
        world_props::addFireHydrant(ctx.batcher, ctx.world, -1, {79.5f, 0.0f, 22.0f});

        // California Palm Trees framing Memorial Park
        world_props::addPalmTree(ctx.batcher, -1, {12.5f, 0.0f, -24.0f}, 10.8f, 0.6f, 1.2f, 321);
        world_props::addPalmTree(ctx.batcher, -1, {78.5f, 0.0f, -44.0f}, 11.4f, 2.1f, 1.3f, 322);
        world_props::addPalmTree(ctx.batcher, -1, {79.5f, 0.0f,  28.5f}, 10.2f, 2.7f, 1.1f, 323);
        world_props::addPalmTree(ctx.batcher, -1, {45.0f, 0.0f,  30.2f}, 10.6f, 1.2f, 1.0f, 324);

        // Perimeter chain-link fencing along East Industrial Dr edge (keeping wide open roll-in entrances!)
        world_props::addChainLinkFence(ctx.batcher, ctx.world, -1, {81.2f, 0.0f, -50.5f}, {81.2f, 0.0f, -14.0f}, 2.7f, false);
        world_props::addChainLinkFence(ctx.batcher, ctx.world, -1, {81.2f, 0.0f,  -4.0f}, {81.2f, 0.0f,  18.0f}, 2.7f, false);
    }
}

// ============================================================================
// DISTRICT 4A: SUPER ULTRA MEGA PARK (X[52, 186], Z[36, 76])
// ============================================================================

void buildSuperUltraMegaPark(WorldBuildContext& ctx) {
    using namespace WorldLayout;

    // Line A: Z[38, 52] (14m wide Pro Mega Gap -> 33.5m Landing -> 10.0m Vert QP)
    // Line B: Z[54, 64] (10m wide Step-Up -> 4.2m Deck w/ Rail & Hip Transfer -> Mega Vert Bowl!)
    const float zAll0 = 38.0f, zAll1 = 64.0f, zAllC = 0.5f * (zAll0 + zAll1), wAll = zAll1 - zAll0;
    const float zA0 = 38.0f, zA1 = 52.0f, zAC = 0.5f * (zA0 + zA1), wA = zA1 - zA0;
    const float zB0 = 54.0f, zB1 = 64.0f, zBC = 0.5f * (zB0 + zB1), wB = zB1 - zB0;

    const float towerX0 = 52.0f, towerX1 = 62.0f, towerH = 15.0f;
    const float rollEndX = 87.0f; // 25.0m smooth C1 parabolic drop-in!
    const float kickX0 = 92.0f, kickX1 = 102.5f;
    const float kickHA = 3.40f, kickHB = 3.80f;

    // Line A landing & 10m Vert Quarterpipe
    const float landX0 = 117.5f, landApexX = 119.0f, landX1 = 151.0f, landH = 3.05f; // 33.5m landing!
    const float qpX0 = 161.0f, qpX1 = 171.0f, qpH = 10.0f, qpK = 0.985f, qpDeckX1 = 179.0f;

    // Line B elevated Step-Up Deck & Chute into Mega Bowl
    const float stepNoseX0 = 114.5f, stepDeckX0 = 116.5f, stepDeckX1 = 138.0f, stepH = 4.20f;
    const float chuteEndX = 155.8f;

    auto getSk = [&](float mx, float mz, BatchLod lod = LOD_MACRO) -> MeshBuilder& {
        auto& mb = ctx.batcher.getAt(mx, mz, MAT_SKATELITE, true, lod);
        mb.setColor({1.0f, 0.98f, 0.95f}, 1.0f);
        mb.setUVScale(0.30f);
        return mb;
    };
    auto getSteel = [&](float mx, float mz, BatchLod lod = LOD_MACRO) -> MeshBuilder& {
        auto& mb = ctx.batcher.getAt(mx, mz, MAT_METAL_STEEL, true, lod);
        mb.setColor({0.34f, 0.38f, 0.44f}, 1.0f);
        mb.setUVScale(0.48f);
        return mb;
    };
    auto getConc = [&](float mx, float mz, BatchLod lod = LOD_OBSTACLE) -> MeshBuilder& {
        auto& mb = ctx.batcher.getAt(mx, mz, MAT_ARCH_CONCRETE, true, lod);
        mb.setColor({0.85f, 0.85f, 0.83f}, 1.0f);
        mb.setUVScale(0.35f);
        return mb;
    };
    auto getChrom = [&](float mx, float mz, BatchLod lod = LOD_OBSTACLE) -> MeshBuilder& {
        auto& mb = ctx.batcher.getAt(mx, mz, MAT_METAL_CHROME, true, lod);
        mb.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        mb.setUVScale(1.0f);
        return mb;
    };
    auto getYellow = [&](float mx, float mz, BatchLod lod = LOD_OBSTACLE) -> MeshBuilder& {
        auto& mb = ctx.batcher.getAt(mx, mz, MAT_CURB_YELLOW, true, lod);
        mb.setColor({1.0f, 0.92f, 0.28f}, 1.0f);
        mb.setUVScale(0.50f);
        return mb;
    };

    // ------------------------------------------------------------------------
    // 4A-1. TOWERING 15.0m SKATELITE ROLL-IN TOWER + STAIRS + TRUSSES + BANNERS
    // ------------------------------------------------------------------------
    {
        auto& skWood = getSk(57.0f, zAllC, LOD_MACRO);
        auto& steel  = getSteel(57.0f, zAllC, LOD_MACRO);
        auto& conc   = getConc(57.0f, zAllC, LOD_MACRO);

        // Thick elevated Skatelite start platform (y = 14.30..15.00m) + full solid column underneath
        skWood.bevelBoxMinMax({towerX0, towerH - 0.70f, zAll0}, {towerX1, towerH, zAll1}, 0.05f, true, 0.82f);
        ctx.addSolid({{towerX0, 0.0f, zAll0}, {towerX1, towerH, zAll1}, SURF_WOOD});

        // 8 heavy steel lattice truss columns + beveled concrete footings + multi-tier cross-girders
        for (float tx : {towerX0 + 1.2f, towerX1 - 1.2f}) {
            for (float tz : {zAll0 + 1.4f, zA1 - 1.2f, zB0 + 1.2f, zAll1 - 1.4f}) {
                conc.bevelBox({tx, 0.38f, tz}, {1.05f, 0.38f, 1.05f}, 0.04f, false, 0.70f);
                steel.trussColumn({tx, 0.72f, tz}, towerH - 1.42f, 1.45f, 1.45f, 7, 0.095f, 0.048f);
            }
            steel.trussSpan({tx,  5.2f, zAll0 + 1.4f}, {tx,  5.2f, zAll1 - 1.4f}, 0.8f, 1.0f, 10, 0.072f, 0.040f);
            steel.trussSpan({tx, 10.0f, zAll0 + 1.4f}, {tx, 10.0f, zAll1 - 1.4f}, 0.8f, 1.0f, 10, 0.072f, 0.040f);
            steel.trussSpan({tx, towerH - 1.2f, zAll0 + 1.4f}, {tx, towerH - 1.2f, zAll1 - 1.4f}, 0.95f, 1.15f, 10, 0.082f, 0.044f);
        }
        for (float tz : {zAll0 + 1.4f, zAll1 - 1.4f}) {
            steel.trussSpan({towerX0 + 1.2f,  5.2f, tz}, {towerX1 - 1.2f,  5.2f, tz}, 0.75f, 1.0f, 4, 0.072f, 0.040f);
            steel.trussSpan({towerX0 + 1.2f, 10.0f, tz}, {towerX1 - 1.2f, 10.0f, tz}, 0.75f, 1.0f, 4, 0.072f, 0.040f);
        }

        // Architectural 3-flight Switchback Steel Access Stairway along North tower flank (Z[36.2, 38.0])!
        const float stZ0 = 36.2f, stZ1 = 38.0f, stZC = 0.5f * (stZ0 + stZ1), stW = stZ1 - stZ0;
        for (int fl = 0; fl < 3; fl++) {
            float yBot = fl * 5.0f;
            float yTop = (fl + 1) * 5.0f;
            bool eastUp = (fl % 2 == 0);
            float sx0 = towerX0 + 1.2f, sx1 = towerX1 - 1.2f;
            // Landing platforms
            steel.bevelBoxMinMax({towerX0, yTop - 0.16f, stZ0}, {sx0 + 0.1f, yTop, stZ1}, 0.02f, true, 0.82f);
            steel.bevelBoxMinMax({sx1 - 0.1f, yTop - 0.16f, stZ0}, {towerX1, yTop, stZ1}, 0.02f, true, 0.82f);
            // Sloped stringer stair flight
            Vec3 topOrg(eastUp ? sx1 : sx0, yTop, stZC);
            Vec3 descDir(eastUp ? -1.0f : 1.0f, 0.0f, 0.0f);
            steel.staircase(topOrg, descDir, stW - 0.15f, 16, 5.0f / 16.0f, (sx1 - sx0) / 16.0f, true, yBot);
            // Flight handrail
            auto& ch = getChrom(57.0f, stZC, LOD_DETAIL);
            ch.cylinder({sx0, (eastUp ? yBot : yTop) + 0.95f, stZ0 + 0.08f},
                        {sx1, (eastUp ? yTop : yBot) + 0.95f, stZ0 + 0.08f}, 0.032f, 6, true);
        }
        // Vertical stair corner posts
        for (float px : {towerX0 + 0.1f, towerX1 - 0.1f}) {
            steel.cylinder({px, 0.0f, stZ0 + 0.08f}, {px, towerH + 1.15f, stZ0 + 0.08f}, 0.06f, 8, true);
        }

        // Top deck safety guardrails (West, North, South)
        ctx.addDeckRail({towerX0 + 0.15f, towerH, zAll0 + 0.15f}, {towerX0 + 0.15f, towerH, zAll1 - 0.15f}, 1.15f, false, LOD_OBSTACLE);
        ctx.addDeckRail({towerX0 + 0.15f, towerH, zAll0 + 0.15f}, {towerX1,         towerH, zAll0 + 0.15f}, 1.15f, false, LOD_OBSTACLE);
        ctx.addDeckRail({towerX0 + 0.15f, towerH, zAll1 - 0.15f}, {towerX1,         towerH, zAll1 - 0.15f}, 1.15f, false, LOD_OBSTACLE);

        // Un-mirrored Sponsor Banners & Pole Flags crowning the 15m Roll-In Tower!
        world_props::addSponsorBanner(ctx.batcher, -1, {towerX0 + 5.0f, towerH, zAll0 + 0.28f}, 0.0f, 8.6f, 2.4f, 3.8f, MAT_BANNER_2);
        world_props::addSponsorBanner(ctx.batcher, -1, {towerX0 + 5.0f, towerH, zAll1 - 0.28f}, PI,   8.6f, 2.4f, 3.8f, MAT_BANNER_1);
        world_props::addPoleFlag(ctx.batcher, -1, {towerX1 - 0.4f, towerH, zAll0 + 0.4f}, 0.0f, 4.8f, MAT_BANNER_1);
        world_props::addPoleFlag(ctx.batcher, -1, {towerX1 - 0.4f, towerH, zAll1 - 0.4f}, 0.0f, 4.8f, MAT_BANNER_2);

        // Exact D4 Floodlight #1: (56, 23, 40) mounted cleanly atop the 15.0m Tower Deck!
        addExactFloodlight(ctx, {56.0f, 23.0f, 40.0f}, towerH, 0.35f);
    }

    // ------------------------------------------------------------------------
    // 4A-2. SMOOTH 25.0m C1 PARABOLIC DROP-IN CHUTE (X[62, 87], y = 15 -> 0m)
    // ------------------------------------------------------------------------
    {
        auto& skWood = getSk(74.5f, zAllC, LOD_MACRO);
        auto& steel  = getSteel(74.5f, zAllC, LOD_MACRO);

        skWood.curvedRampProfile({towerX1, 0.0f, zAllC}, {1.0f, 0.0f, 0.0f}, wAll, rollEndX - towerX1, 32,
            [&](float u, float& outY, float& outSlope) {
                float sm = u * u * (3.0f - 2.0f * u);
                outY = towerH * (1.0f - sm);
                outSlope = -(towerH / (rollEndX - towerX1)) * 6.0f * u * (1.0f - u);
            },
            true, false, false, 0.0f);
        ctx.addHF(towerX1, zAll0, rollEndX, zAll1, HF_MEGA_ROLLIN, towerH, 0.0f, 0.0f, SURF_WOOD, true);

        // Exposed steel truss support bents along both sides of the drop-in chute
        for (float bx : {66.5f, 72.5f, 78.5f}) {
            float u = (bx - towerX1) / (rollEndX - towerX1);
            float h = towerH * (1.0f - u * u * (3.0f - 2.0f * u));
            if (h > 1.8f) {
                for (float bz : {zAll0 - 0.50f, zAll1 + 0.50f}) {
                    steel.trussColumn({bx, 0.0f, bz}, h, 0.90f, 0.90f, std::max(2, (int)(h / 2.2f)), 0.072f, 0.036f);
                }
            }
        }
        // Stepped undercarriage solids STRICTLY >= 1.0m below the C1 drop-in surface (zero clip, zero walk-under!)
        ctx.addSolid({{62.0f, 0.0f, zAll0}, {67.0f, 11.8f, zAll1}, SURF_WOOD});
        ctx.addSolid({{67.0f, 0.0f, zAll0}, {72.0f,  8.2f, zAll1}, SURF_WOOD});
        ctx.addSolid({{72.0f, 0.0f, zAll0}, {77.0f,  3.9f, zAll1}, SURF_WOOD});
        ctx.addSolid({{77.0f, 0.0f, zAll0}, {81.0f,  1.2f, zAll1}, SURF_WOOD});

        // Flat Speed Approach Apron (X[87, 92], Z[38, 64]) + Line A / Line B Lane Splitter Curb!
        skWood.bevelBoxMinMax({rollEndX, -0.02f, zAll0}, {kickX0, 0.012f, zAll1}, 0.01f, false, 0.92f);
        auto& yel = getYellow(89.5f, 53.0f, LOD_OBSTACLE);
        yel.bevelBoxMinMax({90.0f, 0.0f, 52.35f}, {kickX1, 0.32f, 53.65f}, 0.03f, false, 0.78f);
        ctx.addSolid({{90.0f, 0.0f, 52.35f}, {kickX1, 0.32f, 53.65f}, SURF_CONCRETE});
    }

    // ------------------------------------------------------------------------
    // 4A-3. LINE A (Z[38, 52]): 3.4m KICKER -> 55ft PRO MEGA GAP -> 16m GANTRY
    //       -> 33.5m LANDING RAMP -> 10.0m GIANT VERT QUARTERPIPE!
    // ------------------------------------------------------------------------
    {
        // Line A Launch Kicker (X[92, 102.5], H = 3.40m)
        auto& skKick = getSk(97.2f, zAC, LOD_MACRO);
        auto& stKick = getSteel(97.2f, zAC, LOD_MACRO);
        auto& ylKick = getYellow(102.4f, zAC, LOD_OBSTACLE);

        skKick.curvedRampProfile({kickX0, 0.0f, zAC}, {1.0f, 0.0f, 0.0f}, wA, kickX1 - kickX0, 18,
            [&](float u, float& outY, float& outSlope) {
                outY = kickHA * u * u;
                outSlope = (kickHA / (kickX1 - kickX0)) * 2.0f * u;
            },
            true, false, true, 0.0f);
        ctx.addHF(kickX0, zA0, kickX1, zA1, HF_MEGA_KICKER, 0.0f, kickHA, 0.0f, SURF_WOOD, true);
        // Solid backing strictly below curve (at x=99.5, u=0.714 -> y=1.73m > 1.35m)
        ctx.addSolid({{99.5f, 0.0f, zA0}, {kickX1, 1.35f, zA1}, SURF_WOOD});
        ylKick.boxMinMax({kickX1 - 0.18f, kickHA - 0.08f, zA0}, {kickX1 + 0.02f, kickHA + 0.02f, zA1}, false, 0.96f);
        stKick.trussColumn({kickX1 - 0.5f, 0.0f, zA0 - 0.45f}, kickHA, 0.85f, 0.85f, 2, 0.068f, 0.036f);

        // Towering 16.0m Overhead Steel Truss Gantry Arch spanning BOTH lines at X = 110.5!
        const float gantryX = 110.5f, gantryH = 16.0f;
        auto& stG = getSteel(gantryX, zAllC, LOD_MACRO);
        stG.trussColumn({gantryX, 0.0f, zAll0 - 1.2f}, gantryH, 1.25f, 1.25f, 7, 0.090f, 0.044f);
        stG.trussColumn({gantryX, 0.0f, 53.0f},        gantryH, 1.05f, 1.05f, 7, 0.080f, 0.040f);
        stG.trussColumn({gantryX, 0.0f, zAll1 + 1.2f}, gantryH, 1.25f, 1.25f, 7, 0.090f, 0.044f);
        stG.trussSpan({gantryX, gantryH - 0.6f, zAll0 - 1.2f}, {gantryX, gantryH - 0.6f, zAll1 + 1.2f},
                      1.25f, 1.25f, 12, 0.090f, 0.044f);

        // Giant double-sided UN-MIRRORED SUPER ULTRA MEGA PARK banner hung high across Line A!
        auto& gBan = ctx.batcher.getAt(gantryX, zAC, MAT_BANNER_2, false, LOD_MACRO);
        gBan.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        gBan.quadUV({gantryX - 0.65f, 12.6f, zA0 + 0.6f}, {gantryX - 0.65f, 12.6f, zA1 - 0.6f},
                    {gantryX - 0.65f, 15.2f, zA1 - 0.6f}, {gantryX - 0.65f, 15.2f, zA0 + 0.6f},
                    {-1, 0, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
        gBan.quadUV({gantryX + 0.65f, 12.6f, zA1 - 0.6f}, {gantryX + 0.65f, 12.6f, zA0 + 0.6f},
                    {gantryX + 0.65f, 15.2f, zA0 + 0.6f}, {gantryX + 0.65f, 15.2f, zA1 - 0.6f},
                    { 1, 0, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
        // Secondary Port Carverton banner spanning Line B on the same gantry!
        auto& gBanB = ctx.batcher.getAt(gantryX, zBC, MAT_BANNER_1, false, LOD_MACRO);
        gBanB.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        gBanB.quadUV({gantryX - 0.65f, 12.6f, zB0 + 0.5f}, {gantryX - 0.65f, 12.6f, zB1 - 0.5f},
                     {gantryX - 0.65f, 15.0f, zB1 - 0.5f}, {gantryX - 0.65f, 15.0f, zB0 + 0.5f},
                     {-1, 0, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
        gBanB.quadUV({gantryX + 0.65f, 12.6f, zB1 - 0.5f}, {gantryX + 0.65f, 12.6f, zB0 + 0.5f},
                     {gantryX + 0.65f, 15.0f, zB0 + 0.5f}, {gantryX + 0.65f, 15.0f, zB1 - 0.5f},
                     { 1, 0, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});

        // Exact D4 Floodlight #2: (112, 16.5, 46) mounted on top of the 16m Overhead Truss Gantry!
        {
            stG.cylinder({gantryX, gantryH, 46.0f}, {112.0f, 16.5f, 46.0f}, 0.08f, 8, true);
            stG.box({112.0f, 16.55f, 46.0f}, {0.22f, 0.16f, 0.85f}, true, 0.90f);
            auto& lamp = ctx.batcher.getLamp(spatialCell(112.0f, 46.0f), MAT_METAL_CHROME);
            lamp.setColor({1.0f, 0.95f, 0.82f}, 1.0f);
            lamp.quad({112.18f, 16.38f, 45.2f}, {112.18f, 16.38f, 46.8f},
                      {111.82f, 16.38f, 46.8f}, {111.82f, 16.38f, 45.2f}, {0, -1, 0}, 1.6f, 0.36f);
            ctx.addFloodlight({112.0f, 16.5f, 46.0f});
        }

        // GapZone #1 (D4): SUPER ULTRA MEGA GAP (2500 pts!)
        ctx.addGap({{kickX1 + 0.5f, 1.5f, zA0}, {landApexX + 1.0f, 32.0f, zA1}, "SUPER ULTRA MEGA GAP", 2500});

        // Wide 33.5m Sweeping Landing Ramp (X[117.5, 151.0], apex at X=119.0, y=3.05m -> 0.0m!)
        auto& skLand = getSk(134.0f, zAC, LOD_MACRO);
        auto& stLand = getSteel(134.0f, zAC, LOD_MACRO);
        auto& ylLand = getYellow(landApexX, zAC, LOD_OBSTACLE);
        skLand.curvedRampProfile({landX0, 0.0f, zAC}, {1.0f, 0.0f, 0.0f}, wA, landX1 - landX0, 34,
            [&](float u, float& outY, float& outSlope) {
                float x = lerpf(landX0, landX1, u);
                if (x < landApexX) {
                    float lipW = landApexX - landX0;
                    float lu = clampf((x - landX0) / lipW, 0.0f, 1.0f);
                    float rem = 1.0f - lu;
                    outY = landH - 0.35f * rem * rem;
                    outSlope = (0.70f * rem) / lipW;
                } else {
                    float span = landX1 - landApexX;
                    float t = clampf((x - landApexX) / span, 0.0f, 1.0f);
                    float sm = t * t * (3.0f - 2.0f * t);
                    outY = landH * (1.0f - sm);
                    outSlope = -(landH / span) * 6.0f * t * (1.0f - t);
                }
            },
            true, true, false, 0.0f);
        ctx.addHF(landX0, zA0, landX1, zA1, HF_MEGA_LANDING, landH, 0.0f, landApexX, SURF_WOOD, true);

        // Rock-solid stepped undercarriage strictly below HF_MEGA_LANDING (ZERO fall-through, ZERO pop-out!)
        // Curve check: y(126)=2.67>2.25, y(133)=1.81>1.40, y(139)=0.96>0.60, y(144)=0.37>0.16
        ctx.addSolid({{landX0, 0.0f, zA0}, {126.0f, 2.25f, zA1}, SURF_WOOD});
        ctx.addSolid({{126.0f, 0.0f, zA0}, {133.0f, 1.40f, zA1}, SURF_WOOD});
        ctx.addSolid({{133.0f, 0.0f, zA0}, {139.0f, 0.60f, zA1}, SURF_WOOD});
        ctx.addSolid({{139.0f, 0.0f, zA0}, {144.0f, 0.16f, zA1}, SURF_WOOD});

        // Side steel truss ribs + yellow sweet-spot landing target stripe
        for (float lx : {landApexX + 0.8f, landApexX + 10.0f, landApexX + 19.5f}) {
            float t = clampf((lx - landApexX) / (landX1 - landApexX), 0.0f, 1.0f);
            float lh = landH * (1.0f - t * t * (3.0f - 2.0f * t));
            if (lh > 0.65f) {
                stLand.trussColumn({lx, 0.0f, zA0 - 0.45f}, lh, 0.78f, 0.78f, 2, 0.062f, 0.032f);
            }
        }
        ylLand.boxMinMax({landApexX - 0.10f, landH - 0.04f, zA0}, {landApexX + 0.25f, landH + 0.015f, zA1}, false, 0.95f);

        // Flat Speed Runout Apron (X[151, 161], Z[38, 52])
        auto& skRun = getSk(156.0f, zAC, LOD_MACRO);
        skRun.bevelBoxMinMax({landX1, -0.02f, zA0}, {qpX0, 0.012f, zA1}, 0.01f, false, 0.92f);

        // 10.0m Giant Vert Quarterpipe (X[161, 171], Deck X[171, 179], Z[38, 52]) + Coping!
        auto& skQP = getSk(169.0f, zAC, LOD_MACRO);
        auto& stQP = getSteel(172.0f, zAC, LOD_MACRO);
        auto& chQP = getChrom(qpX1, zAC, LOD_OBSTACLE);
        skQP.quarterPipe({qpX0, 0.0f, zAC}, {1.0f, 0.0f, 0.0f}, wA, qpX1 - qpX0, qpH,
                         26, qpK, qpDeckX1 - qpX1, true, true);
        ctx.addHF(qpX0, zA0, qpX1, zA1, HF_QP_POS_X, 0.0f, qpH, qpK, SURF_WOOD, true);
        ctx.addSolid({{qpX1, 0.0f, zA0}, {qpDeckX1, qpH, zA1}, SURF_WOOD});
        // Solid lower backing strictly below upper vert wall (y(168)=3.33m > 2.40m)
        ctx.addSolid({{168.0f, 0.0f, zA0}, {qpX1, 2.40f, zA1}, SURF_WOOD});

        // Heavy welded brushed-chrome coping pipe along 10.0m vert lip + EDGE_COPING!
        chQP.cylinder({qpX1, qpH + 0.060f, zA0}, {qpX1, qpH + 0.060f, zA1}, 0.072f, 12, true);
        ctx.addEdge({{qpX1, qpH + 0.070f, zA0}, {qpX1, qpH + 0.070f, zA1}, {-0.38f, 0.92f, 0.0f}, EDGE_COPING, -1, -1});

        // Supporting steel lattice columns & safety deck rails on the 10.0m vert deck
        for (float bz : {zA0 - 0.55f, zA1 + 0.55f}) {
            stQP.trussColumn({qpX1 + 0.6f,    0.0f, bz}, qpH, 1.05f, 1.05f, 5, 0.082f, 0.042f);
            stQP.trussColumn({qpDeckX1 - 0.8f, 0.0f, bz}, qpH, 1.05f, 1.05f, 5, 0.082f, 0.042f);
        }
        ctx.addDeckRail({qpDeckX1 - 0.15f, qpH, zA0 + 0.15f}, {qpDeckX1 - 0.15f, qpH, zA1 - 0.15f}, 1.15f, false, LOD_OBSTACLE);
        ctx.addDeckRail({qpX1 + 0.15f,     qpH, zA0 + 0.15f}, {qpDeckX1 - 0.15f, qpH, zA0 + 0.15f}, 1.15f, false, LOD_OBSTACLE);
        ctx.addDeckRail({qpX1 + 0.15f,     qpH, zA1 - 0.15f}, {qpDeckX1 - 0.15f, qpH, zA1 - 0.15f}, 1.15f, false, LOD_OBSTACLE);
        world_props::addSponsorBanner(ctx.batcher, -1, {qpDeckX1 - 0.5f, qpH, zAC}, PI * 0.5f, 12.6f, 3.0f, 4.6f, MAT_BANNER_2);

        // GapZone #4 (D4): MEGA 10M VERT LAUNCH (1500 pts!)
        ctx.addGap({{qpX1 - 5.0f, qpH + 0.4f, zA0}, {qpDeckX1, 34.0f, zA1}, "MEGA 10M VERT LAUNCH", 1500});
    }

    // ------------------------------------------------------------------------
    // 4A-4. LINE B (Z[54, 64]): 3.8m STEP-UP KICKER -> 4.2m STEP-UP DECK
    //       (RAIL + HIP TRANSFER TO LINE A) -> ROLL-IN CHUTE -> MEGA VERT BOWL!
    // ------------------------------------------------------------------------
    {
        // Line B 3.8m Step-Up Kicker (X[92, 102.5], Z[54, 64])
        auto& skB = getSk(97.2f, zBC, LOD_MACRO);
        auto& stB = getSteel(97.2f, zBC, LOD_MACRO);
        auto& ylB = getYellow(102.4f, zBC, LOD_OBSTACLE);
        skB.curvedRampProfile({kickX0, 0.0f, zBC}, {1.0f, 0.0f, 0.0f}, wB, kickX1 - kickX0, 18,
            [&](float u, float& outY, float& outSlope) {
                outY = kickHB * u * u;
                outSlope = (kickHB / (kickX1 - kickX0)) * 2.0f * u;
            },
            true, false, true, 0.0f);
        ctx.addHF(kickX0, zB0, kickX1, zB1, HF_MEGA_KICKER, 0.0f, kickHB, 0.0f, SURF_WOOD, true);
        // Solid backing strictly below curve (y(99.5) = 1.94m > 1.50m)
        ctx.addSolid({{99.5f, 0.0f, zB0}, {kickX1, 1.50f, zB1}, SURF_WOOD});
        ylB.boxMinMax({kickX1 - 0.18f, kickHB - 0.08f, zB0}, {kickX1 + 0.02f, kickHB + 0.02f, zB1}, false, 0.96f);
        stB.trussColumn({kickX1 - 0.5f, 0.0f, zB1 + 0.45f}, kickHB, 0.85f, 0.85f, 2, 0.068f, 0.036f);

        // GapZone #2 (D4): MEGA STEP-UP GAP (1800 pts!)
        ctx.addGap({{kickX1 + 0.5f, 2.4f, zB0}, {stepDeckX0 + 0.5f, 28.0f, zB1}, "MEGA STEP-UP GAP", 1800});

        // Elevated 4.2m Step-Up Deck (X[116.5, 138.0], Z[54, 64], expanding south to Z=70.0 at X[128, 138] for Bowl Chute!)
        auto& skD = getSk(127.0f, 60.0f, LOD_MACRO);
        auto& stD = getSteel(127.0f, 60.0f, LOD_MACRO);
        auto& chD = getChrom(127.0f, 61.5f, LOD_OBSTACLE);

        // Forgiving rolled entry lip (X[114.5, 116.5], rising 3.70m -> 4.20m) so short landings still roll on!
        skD.curvedRampProfile({stepNoseX0, 0.0f, zBC}, {1.0f, 0.0f, 0.0f}, wB, stepDeckX0 - stepNoseX0, 8,
            [&](float u, float& outY, float& outSlope) {
                float rem = 1.0f - u;
                outY = stepH - 0.50f * rem * rem;
                outSlope = (1.00f * rem) / (stepDeckX0 - stepNoseX0);
            },
            true, true, false, 0.0f);
        ctx.addHF(stepNoseX0, zB0, stepDeckX0, zB1, HF_LINEAR_X, stepH - 0.50f, stepH, 0.0f, SURF_WOOD, true);
        ctx.addSolid({{stepNoseX0, 0.0f, zB0}, {stepDeckX0, stepH - 0.65f, zB1}, SURF_WOOD});

        // Main Elevated 4.2m Deck Slab + Steel Truss Scaffolding
        skD.bevelBoxMinMax({stepDeckX0, stepH - 0.55f, zB0}, {stepDeckX1, stepH, zB1}, 0.04f, true, 0.84f);
        ctx.addSolid({{stepDeckX0, 0.0f, zB0}, {stepDeckX1, stepH, zB1}, SURF_WOOD});
        // South deck apron widening smoothly at X[128, 138], Z[64, 70] to align with Mega Bowl center Z = 66!
        skD.bevelBoxMinMax({128.0f, stepH - 0.55f, zB1}, {stepDeckX1, stepH, 70.0f}, 0.04f, true, 0.84f);
        ctx.addSolid({{128.0f, 0.0f, zB1}, {stepDeckX1, stepH, 70.0f}, SURF_WOOD});

        for (float tx : {118.0f, 127.5f, 136.8f}) {
            stD.trussColumn({tx, 0.0f, zB0 + 0.6f}, stepH - 0.55f, 0.85f, 0.85f, 2, 0.068f, 0.036f);
            stD.trussColumn({tx, 0.0f, (tx >= 127.0f ? 69.2f : zB1 - 0.6f)}, stepH - 0.55f, 0.85f, 0.85f, 2, 0.068f, 0.036f);
        }

        // Elevated 16m Grind Rail along the Step-Up Deck!
        Vec3 sr0(119.0f, stepH + 0.55f, 61.5f);
        Vec3 sr1(135.0f, stepH + 0.55f, 61.5f);
        chD.tubeRail(sr0, sr1, 0.044f, stepH, stepH, 3, 10, true, true);
        ctx.addEdge({sr0, sr1, {0, 1, 0}, EDGE_RAIL, -1, -1});
        // South deck guardrail (grindable top rail!)
        ctx.addDeckRail({stepDeckX0 + 0.2f, stepH, zB1 - 0.15f}, {128.0f, stepH, zB1 - 0.15f}, 1.05f, true, LOD_OBSTACLE);
        ctx.addDeckRail({128.0f, stepH, 69.85f}, {stepDeckX1, stepH, 69.85f}, 1.05f, true, LOD_OBSTACLE);

        // Hip Transfer Ramp connecting Line B 4.2m Deck (Z=54) down onto Line A Landing Ramp (Z=52)!
        {
            const float hx0 = 120.0f, hx1 = 135.0f, hxc = 0.5f * (hx0 + hx1), hw = hx1 - hx0;
            // Smooth sloped hip transfer chute across Z[52, 54] (y = 2.40m at Z=52 -> 4.20m at Z=54)
            skD.bank({hxc, 2.40f, zA1}, {0.0f, 0.0f, 1.0f}, hw, zB0 - zA1, stepH - 2.40f, true, false);
            skD.boxMinMax({hx0, 0.0f, zA1}, {hx1, 2.40f, zB0}, false, 0.72f);
            ctx.addHF(hx0, zA1, hx1, zB0, HF_LINEAR_Z, 2.40f, stepH, 0.0f, SURF_WOOD, true);
            ctx.addSolid({{hx0, 0.0f, zA1}, {hx1, 2.15f, zB0}, SURF_WOOD});
            // Subtle yellow hip-lip kicker bar along North edge of Step-Up Deck!
            auto& ylH = getYellow(hxc, zB0, LOD_OBSTACLE);
            ylH.boxMinMax({hx0, stepH - 0.04f, zB0 - 0.04f}, {hx1, stepH + 0.02f, zB0 + 0.22f}, false, 0.96f);

            // GapZone #3 (D4): MEGA HIP TRANSFER (1400 pts!)
            ctx.addGap({{hx0 - 1.5f, 2.2f, zA1 - 1.5f}, {hx1 + 1.5f, 22.0f, zB0 + 1.5f}, "MEGA HIP TRANSFER", 1400});
        }

        // Steep Roll-In Chute (X[138.0, 155.8], Z[62.0, 70.0], centered on MBOWL_Z = 66.0, y = 4.2m -> 0.0m!)
        {
            const float cz0 = 62.0f, cz1 = 70.0f, czC = 0.5f * (cz0 + cz1), cW = cz1 - cz0;
            auto& skCh = getSk(147.0f, czC, LOD_MACRO);
            auto& stCh = getSteel(147.0f, czC, LOD_MACRO);
            skCh.curvedRampProfile({stepDeckX1, 0.0f, czC}, {1.0f, 0.0f, 0.0f}, cW, chuteEndX - stepDeckX1, 22,
                [&](float u, float& outY, float& outSlope) {
                    float sm = u * u * (3.0f - 2.0f * u);
                    outY = stepH * (1.0f - sm);
                    outSlope = -(stepH / (chuteEndX - stepDeckX1)) * 6.0f * u * (1.0f - u);
                },
                true, false, false, 0.0f);
            ctx.addHF(stepDeckX1, cz0, chuteEndX, cz1, HF_MEGA_ROLLIN, stepH, 0.0f, 0.0f, SURF_WOOD, true);
            // Stepped undercarriage strictly below chute curve (y(143)=3.41>2.80, y(148)=1.74>1.15, y(152)=0.48>0.22)
            ctx.addSolid({{stepDeckX1, 0.0f, cz0}, {143.0f, 2.80f, cz1}, SURF_WOOD});
            ctx.addSolid({{143.0f,     0.0f, cz0}, {148.0f, 1.15f, cz1}, SURF_WOOD});
            ctx.addSolid({{148.0f,     0.0f, cz0}, {152.0f, 0.22f, cz1}, SURF_WOOD});
            // Flanking guide truss columns
            for (float bx : {142.5f, 148.5f}) {
                float u = (bx - stepDeckX1) / (chuteEndX - stepDeckX1);
                float h = stepH * (1.0f - u * u * (3.0f - 2.0f * u));
                if (h > 1.0f) {
                    stCh.trussColumn({bx, 0.0f, cz0 - 0.4f}, h, 0.65f, 0.65f, 2, 0.055f, 0.030f);
                    stCh.trussColumn({bx, 0.0f, cz1 + 0.4f}, h, 0.65f, 0.65f, 2, 0.055f, 0.030f);
                }
            }
        }
    }

    // ------------------------------------------------------------------------
    // 4A-5. MEGA CONCRETE VERT BOWL (MBOWL_CUT: X[152, 184], Z[56, 76])
    //       100% Welded Zero-Gap Coping + Flush Pool Tile + 36 Chained Coping Edges!
    // ------------------------------------------------------------------------
    {
        const int mbCell = spatialCell(MBOWL_X, MBOWL_Z); // Cell 11

        BowlDef mbowl;
        mbowl.center = {MBOWL_X, 0.0f, MBOWL_Z};
        mbowl.baseR  = MBOWL_R;
        mbowl.depth  = MBOWL_D;
        mbowl.transW = MBOWL_TW;
        mbowl.curveK = 0.978f;
        mbowl.c2     = MBOWL_C2;
        mbowl.surf   = SURF_CONCRETE;
        ctx.addBowl(mbowl);

        auto mbR  = [&](float th) { return mbowl.rimRadius(th); };
        auto mbRp = [&](float th) { return mbowl.rimRadiusDeriv(th); };
        const int mbSegs = 36;

        // Concrete lower basin + watertight floor (u = 0.000 .. 0.865)
        auto& bowlConc = ctx.batcher.get(mbCell, MAT_CONCRETE_BOWL, false, LOD_MACRO);
        bowlConc.setColor({0.99f, 0.98f, 0.96f}, 1.0f);
        bowlConc.setUVScale(0.32f);
        bowlConc.curvedBowl(mbowl.center, mbR, mbRp, mbowl.depth, mbowl.transW, mbowl.curveK,
                            mbSegs, 14, 0.0f, 0.865f, true);

        // Glazed blue pool tile band extending flush to u = 1.000 (ZERO sliver below coping!)
        auto& tileBand = ctx.batcher.get(mbCell, MAT_POOL_TILE, false, LOD_MACRO);
        tileBand.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        tileBand.setUVScale(0.95f);
        tileBand.curvedBowl(mbowl.center, mbR, mbRp, mbowl.depth, mbowl.transW, mbowl.curveK,
                            mbSegs, 4, 0.865f, 1.000f, false);

        // Watertight Deck sealing exact 4m-aligned MBOWL_CUT [152, 184] x [56, 76] at y = 0.0!
        auto& deck = ctx.batcher.get(mbCell, MAT_CONCRETE_PLAZA, false, LOD_MACRO);
        deck.setColor({0.98f, 0.97f, 0.95f}, 1.0f);
        deck.setUVScale(PLAZA_UV);
        emitBowlDeckToRect(deck, mbowl, mbSegs, 0.0f, TAU,
                           MBOWL_CUT_X0, MBOWL_CUT_Z0, MBOWL_CUT_X1, MBOWL_CUT_Z1);

        // 100% Welded 360-degree Bullnose Coping Collar + Chrome Pipe + 36 Chained EDGE_COPINGs!
        auto& copingStone = ctx.batcher.get(mbCell, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);
        auto& copingPipe  = ctx.batcher.get(mbCell, MAT_METAL_CHROME,  true, LOD_OBSTACLE);
        copingStone.setColor({0.95f, 0.93f, 0.88f}, 1.0f);
        copingStone.setUVScale(0.65f);
        copingPipe.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        copingPipe.setUVScale(1.0f);

        std::vector<Vec3> mbPts;
        copingStone.bowlCopingRing(mbowl.center, mbR, mbRp, mbSegs,
                                   &copingPipe, 0.048f, 0.46f, 0.058f,
                                   0.0f, TAU, true, &mbPts);
        addClosedCopingEdgeLoop(ctx, mbPts);

        // Exact D4 Floodlight #3: (176, 18.5, 56) lighting both 10m Vert QP & Mega Concrete Vert Bowl!
        addExactFloodlight(ctx, {176.0f, 18.5f, 56.0f}, 0.0f, -2.25f);

        // Perimeter fencing & flags framing the Mega Park East/South boundary
        world_props::addChainLinkFence(ctx.batcher, ctx.world, -1, {184.8f, 0.0f, 38.0f}, {184.8f, 0.0f, 75.0f}, 2.8f, false);
        world_props::addChainLinkFence(ctx.batcher, ctx.world, -1, {152.0f, 0.0f, 75.2f}, {184.8f, 0.0f, 75.2f}, 2.8f, false);
        world_props::addPoleFlag(ctx.batcher, -1, {183.5f, 0.0f, 58.0f}, 1.4f, 6.8f, MAT_BANNER_2);
        world_props::addPoleFlag(ctx.batcher, -1, {183.5f, 0.0f, 73.5f}, 1.6f, 6.8f, MAT_BANNER_1);
    }

    // Subtle concrete guide curbs bordering Mega-Ramp flat runouts
    auto& curb = getConc(120.0f, zA0, LOD_DETAIL);
    curb.bevelBoxMinMax({rollEndX, 0.0f, zAll0 - 0.45f}, {kickX0, 0.28f, zAll0 - 0.05f}, 0.025f, false, 0.72f);
    curb.bevelBoxMinMax({rollEndX, 0.0f, zAll1 + 0.05f}, {kickX0, 0.28f, zAll1 + 0.45f}, 0.025f, false, 0.72f);
    curb.bevelBoxMinMax({landX1,   0.0f, zA0   - 0.45f}, {qpX0,   0.28f, zA0   - 0.05f}, 0.025f, false, 0.72f);

    // Mega Park North Spectator Viewing Apron (strictly Z <= 34.0, 4m+ NORTH of Line A Z=38.0 -> ZERO obstruction!)
    world_props::addCafeUmbrella(ctx, {73.0f, 0.0f, 33.8f}, 0.2f, {0.16f, 0.62f, 0.76f});
    world_props::addCafeUmbrella(ctx, {78.2f, 0.0f, 33.8f}, 0.9f, {0.92f, 0.44f, 0.16f});
    world_props::addBikeRack(ctx, {100.0f, 0.0f, 33.8f}, 0.0f);
    world_props::addTrashBin(ctx, { 95.5f, 0.0f, 33.8f}, 0.0f);
    world_props::addCrosswalk(ctx, { 88.0f, 0.0f, 34.5f}, 0.0f, 8.0f, 2.4f);
}

// ============================================================================
// DISTRICT 4B: INDUSTRIAL QUARRY (X[94, 186], Z[-146, +32])
// ============================================================================

void buildIndustrialQuarry(WorldBuildContext& ctx) {
    // ------------------------------------------------------------------------
    // 4B-1. GIANT 34m SKATEABLE PRECAST CONCRETE CULVERT PIPE (X[134, 168], Z=-64)
    //       Matches HF_CULVERT_X to <0.4mm + 16 Chained Coping Rims + Transfer Banks
    //       + Deep 0.95 ReverbZone + MAT_GRAFFITI_4 Portal Headwall Wings!
    // ------------------------------------------------------------------------
    {
        const float culX0 = 134.0f, culLen = 34.0f, culX1 = culX0 + culLen; // 134..168
        const float culZC = -64.0f; // keeps Floodlight #4 at (148, 13, -54) 5.5m strictly clear!
        const float botY  = 0.35f;
        const float innerR = 4.20f;
        const float wallThick = 0.48f;
        const float arcHalfDeg = 76.0f;
        const float halfRad = arcHalfDeg * DEG2RAD;
        const float kSin = std::sin(halfRad);
        const float halfZ = innerR * kSin;                      // 4.07524m
        const float wallH = innerR * (1.0f - std::cos(halfRad)); // 3.18393m
        const float rimY  = botY + wallH;                        // 3.53393m
        const float zIn0  = culZC - halfZ, zIn1 = culZC + halfZ; // [-68.075, -59.925]

        const int culCell = spatialCell(151.0f, culZC); // Cell 7
        auto& conc  = ctx.batcher.get(culCell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
        auto& bowl  = ctx.batcher.get(culCell, MAT_CONCRETE_BOWL, true, LOD_OBSTACLE);
        auto& chrom = ctx.batcher.get(culCell, MAT_METAL_CHROME,  true, LOD_OBSTACLE);
        auto& graf4 = ctx.batcher.get(culCell, MAT_GRAFFITI_4,    false, LOD_OBSTACLE);

        // Precast concrete culvert pipe mesh (interior, exterior shell, collar ribs & cradle footings!)
        conc.setColor({0.89f, 0.88f, 0.84f}, 1.0f);
        conc.setUVScale(0.32f);
        conc.culvertPipe({culX0, botY, culZC}, {1.0f, 0.0f, 0.0f},
                         culLen, innerR, wallThick, arcHalfDeg, 24, 10, true, 0.0f);

        // Exact matching HF_CULVERT_X collision (0.0004m precision!)
        ctx.addHF(culX0, zIn0, culX1, zIn1, HF_CULVERT_X,
                  botY, wallH, kSin, SURF_CONCRETE, true, 0.0f, 0.0f);

        // Deep V3 Spatial Audio ReverbZone through the entire 34m Culvert Pipe (0.95f concrete tunnel echo!)
        ctx.addReverbZone({{culX0 - 1.0f, 0.0f, zIn0 - 0.45f},
                           {culX1 + 1.0f, rimY + 2.2f, zIn1 + 0.45f}}, 0.95f);

        // Smooth 3.4m concrete roll-in entry/exit aprons at West (130.6..134) & East (168..171.4) ends!
        const float apronRun = 3.4f, apronW = 5.4f;
        bowl.setColor({0.92f, 0.91f, 0.88f}, 1.0f);
        bowl.setUVScale(0.38f);
        bowl.bank({culX0 - apronRun, 0.0f, culZC}, { 1.0f, 0.0f, 0.0f}, apronW, apronRun, botY, true, false);
        bowl.bank({culX1 + apronRun, 0.0f, culZC}, {-1.0f, 0.0f, 0.0f}, apronW, apronRun, botY, true, false);
        ctx.addHF(culX0 - apronRun, culZC - apronW * 0.5f, culX0, culZC + apronW * 0.5f,
                  HF_LINEAR_X, 0.0f, botY, 0.0f, SURF_CONCRETE, false);
        ctx.addHF(culX1, culZC - apronW * 0.5f, culX1 + apronRun, culZC + apronW * 0.5f,
                  HF_LINEAR_X, botY, 0.0f, 0.0f, SURF_CONCRETE, false);

        // Iconic Concrete Portal Headwall Wings w/ Vibrant MAT_GRAFFITI_4 Murals flanking BOTH Pipe Ends!
        // Placed strictly outside the culvert shell & entry aprons (Z[-73.0, -68.8] & Z[-59.2, -55.0])!
        const float zOutN = culZC - (innerR + wallThick) * kSin; // -68.54
        const float zOutS = culZC + (innerR + wallThick) * kSin; // -59.46
        graf4.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        for (int end = 0; end < 2; end++) {
            float wx0 = (end == 0) ? (culX0 - 0.55f) : (culX1 - 0.10f);
            float wx1 = (end == 0) ? (culX0 + 0.10f) : (culX1 + 0.55f);
            float faceX = (end == 0) ? (wx0 - 0.04f) : (wx1 + 0.04f);
            Vec3 nFace  = (end == 0) ? Vec3(-1, 0, 0) : Vec3(1, 0, 0);
            for (int wing = 0; wing < 2; wing++) {
                float wz0 = (wing == 0) ? (zOutN - 4.4f) : (zOutS + 0.25f);
                float wz1 = (wing == 0) ? (zOutN - 0.25f) : (zOutS + 4.4f);
                conc.bevelBoxMinMax({wx0, 0.0f, wz0}, {wx1, rimY + 0.35f, wz1}, 0.04f, false, 0.74f);
                ctx.addSolid({{wx0, 0.0f, wz0}, {wx1, rimY + 0.35f, wz1}, SURF_CONCRETE});
                if (end == 0) {
                    graf4.quadUV({faceX, 0.35f, wz1 - 0.25f}, {faceX, 0.35f, wz0 + 0.25f},
                                 {faceX, rimY + 0.10f, wz0 + 0.25f}, {faceX, rimY + 0.10f, wz1 - 0.25f},
                                 nFace, {0, 0}, {1, 0}, {1, 1}, {0, 1});
                } else {
                    graf4.quadUV({faceX, 0.35f, wz0 + 0.25f}, {faceX, 0.35f, wz1 - 0.25f},
                                 {faceX, rimY + 0.10f, wz1 - 0.25f}, {faceX, rimY + 0.10f, wz0 + 0.25f},
                                 nFace, {0, 0}, {1, 0}, {1, 1}, {0, 1});
                }
            }
        }

        // 16 Chained Chrome Culvert Rim Coping Segments (8 North + 8 South!)
        chrom.setColor({0.94f, 0.95f, 0.98f}, 1.0f);
        chrom.setUVScale(1.0f);
        for (int side = 0; side < 2; side++) {
            float rz = (side == 0) ? (zIn0 - 0.04f) : (zIn1 + 0.04f);
            Vec3 n = (side == 0) ? Vec3(0.0f, 0.92f, 0.39f) : Vec3(0.0f, 0.92f, -0.39f);
            std::vector<Vec3> rimPts;
            rimPts.reserve(9);
            for (int i = 0; i <= 8; i++) {
                rimPts.push_back({lerpf(culX0, culX1, i / 8.0f), rimY + 0.03f, rz});
            }
            chrom.cylinder(rimPts.front(), rimPts.back(), 0.044f, 8, true);
            ctx.addEdgeChain(rimPts, n, EDGE_COPING, false);
        }

        // Flanking Quarry Concrete Launch & Landing Transfer Banks across the Culvert Pipe (X[154, 163])!
        // Lets skaters blast cleanly over the 9m-wide Culvert Pipe for QUARRY CULVERT PIPE GAP!
        const float tx0 = 154.0f, tx1 = 163.0f, txc = 0.5f * (tx0 + tx1), tw = tx1 - tx0;
        const float bankRun = 5.6f;

        bowl.bank({txc, 0.0f, zOutS + bankRun}, {0.0f, 0.0f, -1.0f}, tw, bankRun, rimY, true, true);
        ctx.addHF(tx0, zOutS, tx1, zOutS + bankRun, HF_LINEAR_Z, rimY, 0.0f, 0.0f, SURF_CONCRETE, true);
        ctx.addSolid({{tx0, 0.0f, zOutS}, {tx1, rimY - 1.0f, zOutS + 1.8f}, SURF_CONCRETE});

        bowl.bank({txc, 0.0f, zOutN - bankRun}, {0.0f, 0.0f,  1.0f}, tw, bankRun, rimY, true, true);
        ctx.addHF(tx0, zOutN - bankRun, tx1, zOutN, HF_LINEAR_Z, 0.0f, rimY, 0.0f, SURF_CONCRETE, true);
        ctx.addSolid({{tx0, 0.0f, zOutN - 1.8f}, {tx1, rimY - 1.0f, zOutN}, SURF_CONCRETE});

        // GapZone #5 (D4): QUARRY CULVERT PIPE GAP (1100 pts!)
        ctx.addGap({{culX0 + 2.0f, rimY - 0.1f, zIn0}, {culX1 - 2.0f, 16.5f, zIn1},
                    "QUARRY CULVERT PIPE GAP", 1100});
    }

    // ------------------------------------------------------------------------
    // 4B-2. 9 COLORFUL 40ft SHIPPING CONTAINERS + BANK TRANSFERS + ROOF GAP
    //       + WEST CULVERT FEEDER PYRAMID & SOUTH QUARRY LOADING DOCK TRANSFER!
    // ------------------------------------------------------------------------
    {
        const Vec3 COL_RED    = {0.76f, 0.20f, 0.18f};
        const Vec3 COL_BLUE   = {0.18f, 0.38f, 0.68f};
        const Vec3 COL_RUST   = {0.78f, 0.40f, 0.16f};
        const Vec3 COL_TEAL   = {0.16f, 0.54f, 0.56f};
        const Vec3 COL_YELLOW = {0.86f, 0.72f, 0.18f};

        const float cLen = 12.0f, cWid = 2.50f, cH = 2.60f;

        // Container #1 (Crimson Red) & Container #2 (Cobalt Blue): Hero Roof-to-Roof Container Gap Line!
        // #1: X[110, 122], Z[-17.25, -14.75]; 4.5m Roof Gap; #2: X[126.5, 138.5], Z[-17.25, -14.75]
        world_props::addShippingContainer(ctx.batcher, ctx.world, -1, {116.0f, 0.0f, -16.0f}, 0.0f, COL_RED,  cLen, cWid, cH, true);
        world_props::addShippingContainer(ctx.batcher, ctx.world, -1, {132.5f, 0.0f, -16.0f}, 0.0f, COL_BLUE, cLen, cWid, cH, true);

        {
            const int cyCell = spatialCell(124.0f, -16.0f);
            auto& conc  = ctx.batcher.get(cyCell, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
            auto& wood  = ctx.batcher.get(cyCell, MAT_SKATELITE,      true, LOD_OBSTACLE);
            auto& chrom = ctx.batcher.get(cyCell, MAT_METAL_CHROME,   true, LOD_OBSTACLE);
            conc.setColor({0.94f, 0.93f, 0.90f}, 1.0f);
            conc.setUVScale(0.38f);
            wood.setColor({0.95f, 0.90f, 0.82f}, 1.0f);
            wood.setUVScale(0.42f);

            // West roll-up bank climbing straight onto Container #1's roof (X[102.0, 110.0])
            conc.bank({102.0f, 0.0f, -16.0f}, {1.0f, 0.0f, 0.0f}, cWid, 8.0f, cH, true, false);
            ctx.addHF(102.0f, -17.25f, 110.0f, -14.75f, HF_LINEAR_X, 0.0f, cH, 0.0f, SURF_CONCRETE, true);

            // Rooftop wooden launch kicker at East lip of Container #1 (X[119.2, 122.0], y = 2.60 -> 3.05m)
            wood.bank({119.2f, cH, -16.0f}, {1.0f, 0.0f, 0.0f}, cWid - 0.12f, 2.8f, 0.45f, true, true);
            ctx.addHF(119.2f, -17.20f, 122.0f, -14.80f, HF_LINEAR_X, cH, cH + 0.45f, 0.0f, SURF_WOOD, false);

            // East roll-down exit bank off Container #2 (X[138.5, 146.5])
            conc.bank({146.5f, 0.0f, -16.0f}, {-1.0f, 0.0f, 0.0f}, cWid, 8.0f, cH, true, false);
            ctx.addHF(138.5f, -17.25f, 146.5f, -14.75f, HF_LINEAR_X, cH, 0.0f, 0.0f, SURF_CONCRETE, true);

            // GapZone #6 (D4): CONTAINER ROOF GAP (950 pts!)
            ctx.addGap({{122.0f, cH - 0.1f, -17.6f}, {126.5f, 10.5f, -14.4f}, "CONTAINER ROOF GAP", 950});

            // Container #3 (Rust Orange): Parallel transfer container at (124.25, 0, -21.5) + diagonal roof bridge rail!
            world_props::addShippingContainer(ctx.batcher, ctx.world, -1, {124.25f, 0.0f, -21.5f}, 0.0f, COL_RUST, cLen, cWid, cH, true);
            chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            Vec3 brA(121.2f, cH + 0.38f, -17.3f);
            Vec3 brB(127.2f, cH + 0.38f, -20.2f);
            chrom.tubeRail(brA, brB, 0.044f, cH, cH, 0, 10, true, true);
            ctx.addEdge({brA, brB, {0, 1, 0}, EDGE_RAIL, -1, -1});
        }

        // Container #4 (Teal, N-S at 156, -24) with curved concrete quarterpipe built flush against its West side!
        world_props::addShippingContainer(ctx.batcher, ctx.world, -1, {156.0f, 0.0f, -24.0f}, PI * 0.5f, COL_TEAL, cLen, cWid, cH, true);
        {
            auto& qpC = ctx.batcher.getAt(153.2f, -24.0f, MAT_CONCRETE_BOWL, true, LOD_OBSTACLE);
            qpC.setColor({0.95f, 0.94f, 0.91f}, 1.0f);
            qpC.setUVScale(0.36f);
            qpC.quarterPipe({151.6f, 0.0f, -24.0f}, {1.0f, 0.0f, 0.0f}, 11.4f, 3.15f, cH, 14, 0.962f, 0.0f, true, false);
            ctx.addHF(151.6f, -29.7f, 154.75f, -18.3f, HF_QP_POS_X, 0.0f, cH, 0.962f, SURF_CONCRETE, true);
        }

        // Containers #5 (Safety Yellow) & #6 (Crimson Red stacked double-high!) at (174, 0 / 2.6, -20)
        world_props::addShippingContainer(ctx.batcher, ctx.world, -1, {174.0f, 0.0f, -20.0f}, PI * 0.5f, COL_YELLOW, cLen, cWid, cH, false);
        world_props::addShippingContainer(ctx.batcher, ctx.world, -1, {174.0f, cH,   -20.0f}, PI * 0.5f, COL_RED,    cLen, cWid, cH, true);

        // Container #7 (Cobalt Blue, South Yard at 114, +14) with South kicker bank!
        world_props::addShippingContainer(ctx.batcher, ctx.world, -1, {114.0f, 0.0f, 14.0f}, 0.0f, COL_BLUE, cLen, cWid, cH, true);
        {
            auto& bankC = ctx.batcher.getAt(114.0f, 18.0f, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
            bankC.setColor({0.94f, 0.93f, 0.90f}, 1.0f);
            bankC.setUVScale(0.38f);
            bankC.bank({114.0f, 0.0f, 20.8f}, {0.0f, 0.0f, -1.0f}, 7.6f, 5.55f, cH, true, false);
            ctx.addHF(110.2f, 15.25f, 117.8f, 20.8f, HF_LINEAR_Z, cH, 0.0f, 0.0f, SURF_CONCRETE, true);
        }

        // Container #8 (Teal-Green, North Quarry Yard at 138, -86) with West kicker bank!
        world_props::addShippingContainer(ctx.batcher, ctx.world, -1, {138.0f, 0.0f, -86.0f}, 0.0f, COL_TEAL, cLen, cWid, cH, true);
        {
            auto& bankN = ctx.batcher.getAt(128.0f, -86.0f, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
            bankN.setColor({0.94f, 0.93f, 0.90f}, 1.0f);
            bankN.setUVScale(0.38f);
            bankN.bank({126.2f, 0.0f, -86.0f}, {1.0f, 0.0f, 0.0f}, cWid, 5.8f, cH, true, false);
            ctx.addHF(126.2f, -87.25f, 132.0f, -84.75f, HF_LINEAR_X, 0.0f, cH, 0.0f, SURF_CONCRETE, true);
        }

        // Container #9 (Safety Yellow, North Warehouse Yard Transfer at 143.5, -116) w/ Twin Opposing Banks!
        // Breaks up the 25m x 50m central yard between Warehouse A & Warehouse B!
        world_props::addShippingContainer(ctx.batcher, ctx.world, -1, {143.5f, 0.0f, -116.0f}, PI * 0.5f, COL_YELLOW, 10.0f, cWid, cH, true);
        {
            auto& bankNY = ctx.batcher.getAt(143.5f, -116.0f, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
            bankNY.setColor({0.94f, 0.93f, 0.90f}, 1.0f);
            bankNY.setUVScale(0.38f);
            bankNY.bank({136.5f, 0.0f, -116.0f}, { 1.0f, 0.0f, 0.0f}, 8.8f, 5.75f, cH, true, false);
            bankNY.bank({150.5f, 0.0f, -116.0f}, {-1.0f, 0.0f, 0.0f}, 8.8f, 5.75f, cH, true, false);
            ctx.addHF(136.5f, -120.4f, 142.25f, -111.6f, HF_LINEAR_X, 0.0f, cH, 0.0f, SURF_CONCRETE, true);
            ctx.addHF(144.75f, -120.4f, 150.5f, -111.6f, HF_LINEAR_X, cH, 0.0f, 0.0f, SURF_CONCRETE, true);
            ctx.addGap({{141.5f, cH - 0.1f, -121.0f}, {145.5f, 11.0f, -111.0f}, "QUARRY YARD CONTAINER TRANSFER", 900});
        }

        // West Quarry Industrial Pyramid & Rail (X[112, 122], Z[-67, -59], feeding straight into the 34m Culvert!)
        {
            auto& pConc  = ctx.batcher.getAt(117.0f, -63.0f, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
            auto& pChrom = ctx.batcher.getAt(117.0f, -63.0f, MAT_METAL_CHROME,   true, LOD_OBSTACLE);
            pConc.setColor({0.93f, 0.92f, 0.89f}, 1.0f);
            pConc.setUVScale(0.38f);
            pConc.bevelBoxMinMax({115.2f, 0.0f, -65.4f}, {118.8f, 1.25f, -60.6f}, 0.03f, false, 0.72f);
            ctx.addSolid({{115.2f, 0.0f, -65.4f}, {118.8f, 1.25f, -60.6f}, SURF_CONCRETE});
            pConc.bank({111.4f, 0.0f, -63.0f}, { 1.0f, 0.0f, 0.0f}, 4.8f, 3.8f, 1.25f, true, false);
            pConc.bank({122.6f, 0.0f, -63.0f}, {-1.0f, 0.0f, 0.0f}, 4.8f, 3.8f, 1.25f, true, false);
            pConc.bank({117.0f, 0.0f, -68.4f}, { 0.0f, 0.0f, 1.0f}, 3.6f, 3.0f, 1.25f, true, false);
            pConc.bank({117.0f, 0.0f, -57.6f}, { 0.0f, 0.0f,-1.0f}, 3.6f, 3.0f, 1.25f, true, false);
            ctx.addHF(111.4f, -65.4f, 115.2f, -60.6f, HF_LINEAR_X, 0.0f, 1.25f, 0.0f, SURF_CONCRETE, false);
            ctx.addHF(118.8f, -65.4f, 122.6f, -60.6f, HF_LINEAR_X, 1.25f, 0.0f, 0.0f, SURF_CONCRETE, false);
            ctx.addHF(115.2f, -68.4f, 118.8f, -65.4f, HF_LINEAR_Z, 0.0f, 1.25f, 0.0f, SURF_CONCRETE, false);
            ctx.addHF(115.2f, -60.6f, 118.8f, -57.6f, HF_LINEAR_Z, 1.25f, 0.0f, 0.0f, SURF_CONCRETE, false);

            // Chained 3-segment pyramid rail leading into the echoing Culvert Pipe!
            pChrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            Vec3 r0(111.8f, 0.56f, -63.0f), r1(115.2f, 1.77f, -63.0f);
            Vec3 r2(118.8f, 1.77f, -63.0f), r3(122.2f, 0.56f, -63.0f);
            pChrom.tubeRail(r0, r1, 0.042f, 0.12f, 1.25f, 1, 10, true, false);
            pChrom.tubeRail(r1, r2, 0.042f, 1.25f, 1.25f, 0, 10, true, true);
            pChrom.tubeRail(r2, r3, 0.042f, 1.25f, 0.12f, 1, 10, false, true);
            ctx.addEdgeChain({r0, r1, r2, r3}, {0, 1, 0}, EDGE_RAIL, false);
        }

        // South-Central Quarry Loading Dock & Bank-to-Bank Transfer (X[133, 152], Z[+14, +19])
        // Links Container #7 (114, +14) straight into the SE Aggregate Bunker Quarterpipe (162, +17)!
        {
            auto& dConc  = ctx.batcher.getAt(142.5f, 16.5f, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
            auto& dChrom = ctx.batcher.getAt(142.5f, 16.5f, MAT_METAL_CHROME,   true, LOD_OBSTACLE);
            dConc.setColor({0.93f, 0.92f, 0.89f}, 1.0f);
            dConc.setUVScale(0.38f);
            dConc.bank({133.0f, 0.0f, 16.5f}, { 1.0f, 0.0f, 0.0f}, 5.0f, 4.0f, 1.15f, true, false);
            ctx.addHF(133.0f, 14.0f, 137.0f, 19.0f, HF_LINEAR_X, 0.0f, 1.15f, 0.0f, SURF_CONCRETE, false);
            ctx.addCopingLedge(137.0f, 14.0f, 147.0f, 19.0f, 0.0f, 1.15f, MAT_CURB_YELLOW, true, EDGE_LEDGE, LOD_OBSTACLE);
            dConc.bank({151.0f, 0.0f, 16.5f}, {-1.0f, 0.0f, 0.0f}, 5.0f, 4.0f, 1.15f, true, false);
            ctx.addHF(147.0f, 14.0f, 151.0f, 19.0f, HF_LINEAR_X, 1.15f, 0.0f, 0.0f, SURF_CONCRETE, false);
            dChrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            dChrom.tubeRail({138.0f, 1.68f, 16.5f}, {146.0f, 1.68f, 16.5f}, 0.044f, 1.15f, 1.15f, 1, 10, true, true);
            ctx.addEdge({{138.0f, 1.69f, 16.5f}, {146.0f, 1.69f, 16.5f}, {0, 1, 0}, EDGE_RAIL, -1, -1});
            ctx.addGap({{136.8f, 1.05f, 13.8f}, {147.2f, 6.2f, 19.2f}, "QUARRY DOCK TRANSFER", 850});
        }
    }

    // ------------------------------------------------------------------------
    // 4B-3. CORRUGATED INDUSTRIAL WAREHOUSES WITH 1.25m LOADING DOCKS & RAILS
    //       + BOLD V3 MAT_GRAFFITI_4 WAREHOUSE MURALS!
    // ------------------------------------------------------------------------
    // Warehouse A (NW Quarry: X[98, 130], Z[-142, -114], South 1.25m Loading Dock at Z[-114, -109.4])
    buildIndustrialWarehouse(ctx, 98.0f, -142.0f, 130.0f, -114.0f,
                             10.8f, 2.8f, {0.62f, 0.66f, 0.72f}, true, MAT_GRAFFITI_4);

    // Warehouse B (East Quarry: X[162, 184], Z[-136, -92], West 1.25m Loading Dock at X[157.4, 162])
    buildIndustrialWarehouse(ctx, 162.0f, -136.0f, 184.0f, -92.0f,
                             10.2f, 2.6f, {0.72f, 0.67f, 0.60f}, false, MAT_GRAFFITI_1);

    // Extra bold MAT_GRAFFITI_4 mural stamped on Warehouse B's South yard-facing wall (facing Culvert Pipe!)
    {
        auto& whGraf4 = ctx.batcher.getAt(173.0f, -91.8f, MAT_GRAFFITI_4, false, LOD_OBSTACLE);
        whGraf4.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        whGraf4.quadUV({165.0f, 1.55f, -91.84f}, {179.0f, 1.55f, -91.84f},
                       {179.0f, 6.25f, -91.84f}, {165.0f, 6.25f, -91.84f},
                       {0, 0, 1}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
    }

    // South-East Quarry Aggregate Bunker + 3.0m Industrial Return Quarterpipe (X[162, 182], Z[+8, +26])
    {
        const float qxFoot = 162.0f, qxLip = 166.2f, qxDeck1 = 179.0f, qz0 = 8.0f, qz1 = 26.0f, qzC = 17.0f, qH = 3.0f;
        const int qCell = spatialCell(170.0f, qzC);
        auto& conc  = ctx.batcher.get(qCell, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);
        auto& chrom = ctx.batcher.get(qCell, MAT_METAL_CHROME,  true, LOD_OBSTACLE);
        auto& graf2 = ctx.batcher.get(qCell, MAT_GRAFFITI_2,    false, LOD_OBSTACLE);

        conc.setColor({0.88f, 0.87f, 0.83f}, 1.0f);
        conc.setUVScale(0.35f);
        conc.quarterPipe({qxFoot, 0.0f, qzC}, {1.0f, 0.0f, 0.0f}, qz1 - qz0, qxLip - qxFoot, qH, 16, 0.968f, qxDeck1 - qxLip, true, true);
        ctx.addHF(qxFoot, qz0, qxLip, qz1, HF_QP_POS_X, 0.0f, qH, 0.968f, SURF_CONCRETE, true);
        ctx.addSolid({{qxLip, 0.0f, qz0}, {qxDeck1, qH, qz1}, SURF_CONCRETE});

        chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        chrom.cylinder({qxLip, qH + 0.045f, qz0}, {qxLip, qH + 0.045f, qz1}, 0.050f, 10, true);
        ctx.addEdge({{qxLip, qH + 0.055f, qz0}, {qxLip, qH + 0.055f, qz1}, {-0.38f, 0.92f, 0.0f}, EDGE_COPING, -1, -1});

        // Graffiti parapet wall crowning the quarry bunker deck
        conc.bevelBoxMinMax({qxDeck1 - 0.8f, qH, qz0}, {qxDeck1, qH + 3.0f, qz1}, 0.04f, false, 0.78f);
        ctx.addSolid({{qxDeck1 - 0.8f, qH, qz0}, {qxDeck1, qH + 3.0f, qz1}, SURF_CONCRETE});
        graf2.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        graf2.quadUV({qxDeck1 - 0.84f, qH + 0.2f, qz1 - 1.0f}, {qxDeck1 - 0.84f, qH + 0.2f, qz0 + 1.0f},
                     {qxDeck1 - 0.84f, qH + 2.8f, qz0 + 1.0f}, {qxDeck1 - 0.84f, qH + 2.8f, qz1 - 1.0f},
                     {-1, 0, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
    }

    // ------------------------------------------------------------------------
    // 4B-4. TOWERING 36.0m STEEL LATTICE QUARRY CRANE LANDMARK AT (116, -82)
    // ------------------------------------------------------------------------
    {
        const float cx = 116.0f, cz = -82.0f;
        const int crCell = spatialCell(cx, cz); // Cell 3
        auto& craneSteel = ctx.batcher.get(crCell, MAT_METAL_STEEL,   true,  LOD_MACRO);
        auto& craneConc  = ctx.batcher.get(crCell, MAT_ARCH_CONCRETE, true,  LOD_MACRO);
        auto& craneGlass = ctx.batcher.get(crCell, MAT_GLASS_TOWER,   false, LOD_MACRO);
        auto& craneLamp  = ctx.batcher.getLamp(crCell, MAT_CURB_RED);

        // Heavy beveled concrete crane counterweight plinth (skateable 1.2m perimeter ledge!)
        ctx.addCopingLedge(cx - 3.4f, cz - 3.4f, cx + 3.4f, cz + 3.4f, 0.0f, 1.20f,
                           MAT_ARCH_CONCRETE, true, EDGE_LEDGE, LOD_MACRO);

        // 36.0m Industrial Safety-Yellow Steel Lattice Mast (y = 1.2m -> 36.0m, 14 braced bays!)
        craneSteel.setColor({0.90f, 0.64f, 0.14f}, 1.0f);
        craneSteel.setUVScale(0.45f);
        craneSteel.trussColumn({cx, 1.2f, cz}, 34.8f, 3.2f, 3.2f, 14, 0.13f, 0.065f);

        // Slewing ring & Operator Cab at y = 29.0..32.2m
        craneSteel.setColor({0.26f, 0.30f, 0.34f}, 1.0f);
        craneSteel.cylinder({cx, 32.0f, cz}, {cx, 32.8f, cz}, 1.85f, 12, true);
        craneSteel.setColor({0.90f, 0.64f, 0.14f}, 1.0f);
        craneSteel.bevelBoxMinMax({cx + 1.4f, 29.0f, cz - 1.3f}, {cx + 4.1f, 32.1f, cz + 1.3f}, 0.05f, true, 0.85f);
        craneGlass.setColor({0.55f, 0.74f, 0.86f}, 1.0f);
        craneGlass.setUVScale(0.4f);
        craneGlass.boxMinMax({cx + 1.9f, 29.9f, cz - 1.34f}, {cx + 4.15f, 31.6f, cz + 1.34f}, false, 0.94f);

        // 34m Horizontal Cantilever Jib Boom pointing ESE toward the Culvert & Containers + 14m Counter-Jib!
        const float jibY = 33.8f;
        const Vec3 jibDir = Vec3(0.88f, 0.0f, 0.475f).normalized();
        Vec3 jibTip  = Vec3(cx, jibY, cz) + jibDir * 34.0f;
        Vec3 jibRear = Vec3(cx, jibY, cz) - jibDir * 14.5f;
        craneSteel.trussSpan({cx, jibY, cz}, jibTip,  2.1f, 2.2f, 14, 0.11f, 0.055f);
        craneSteel.trussSpan({cx, jibY, cz}, jibRear, 2.1f, 1.8f,  6, 0.11f, 0.055f);

        // Counterweight concrete blocks at rear of counter-jib
        craneConc.setColor({0.78f, 0.77f, 0.74f}, 1.0f);
        Vec3 cwCenter = jibRear + jibDir * 2.2f + Vec3(0.0f, -0.4f, 0.0f);
        Vec3 jibRight = jibDir.cross({0, 1, 0}).normalized();
        craneConc.orientedBox(cwCenter, jibDir, {0, 1, 0}, jibRight, {2.1f, 1.35f, 1.45f}, true, 0.84f);

        // A-Frame Cathead Apex Tower rising to y = 39.8m + taut suspension pendant tie-rods!
        Vec3 apex(cx, 39.8f, cz);
        craneSteel.cylinder({cx - 1.3f, 34.8f, cz - 1.3f}, apex, 0.11f, 8, true);
        craneSteel.cylinder({cx + 1.3f, 34.8f, cz - 1.3f}, apex, 0.11f, 8, true);
        craneSteel.cylinder({cx + 1.3f, 34.8f, cz + 1.3f}, apex, 0.11f, 8, true);
        craneSteel.cylinder({cx - 1.3f, 34.8f, cz + 1.3f}, apex, 0.11f, 8, true);

        craneSteel.setColor({0.22f, 0.24f, 0.28f}, 1.0f);
        craneSteel.cylinder(apex, Vec3(cx, jibY + 1.0f, cz) + jibDir * 24.0f, 0.055f, 6, false);
        craneSteel.cylinder(apex, Vec3(cx, jibY + 1.0f, cz) + jibDir * 33.2f, 0.050f, 6, false);
        craneSteel.cylinder(apex, jibRear + Vec3(0.0f, 0.9f, 0.0f),           0.060f, 6, false);

        // Suspended Steel Trolley + Dual Hoist Cables + Yellow Industrial Hook Block over Quarry Yard!
        Vec3 trolley = Vec3(cx, jibY - 1.25f, cz) + jibDir * 21.0f;
        craneSteel.setColor({0.28f, 0.30f, 0.34f}, 1.0f);
        craneSteel.orientedBox(trolley, jibDir, {0, 1, 0}, jibRight, {0.85f, 0.32f, 1.15f}, true, 0.86f);
        Vec3 hookPos = trolley - Vec3(0.0f, 12.5f, 0.0f);
        craneSteel.cylinder(trolley + jibRight * 0.25f, hookPos + jibRight * 0.20f, 0.028f, 6, false);
        craneSteel.cylinder(trolley - jibRight * 0.25f, hookPos - jibRight * 0.20f, 0.028f, 6, false);
        craneSteel.setColor({0.95f, 0.72f, 0.14f}, 1.0f);
        craneSteel.bevelBox(hookPos, {0.42f, 0.55f, 0.32f}, 0.05f, true, 0.86f);

        // Glowing red aviation warning beacon atop 39.8m crane peak!
        craneLamp.setColor({1.0f, 0.22f, 0.14f}, 1.0f);
        craneLamp.sphere(apex + Vec3(0.0f, 0.35f, 0.0f), 0.30f, 10, 6);
    }

    // ------------------------------------------------------------------------
    // 4B-5. QUARRY STREET OBSTACLES, STACKED PALLETS, WORK TRUCKS, POLE JAMS,
    //       ELECTRICAL BOXES, BARRIERS, DUMPSTERS & FLOODLIGHT #4
    // ------------------------------------------------------------------------
    {
        // Exact D4 Floodlight #4: (148, 13, -54) lighting the Culvert Pipe & Container Yard!
        addExactFloodlight(ctx, {148.0f, 13.0f, -54.0f}, 0.0f, -1.55f);

        // Stacked Industrial Wood Shipping Pallets (skateable tops & grindable edges!)
        addStackedPallets(ctx, {104.5f, 0.0f, -104.0f},  0.12f, 4);
        addStackedPallets(ctx, {106.4f, 0.0f, -103.6f}, -0.08f, 3);
        addStackedPallets(ctx, {154.0f, 0.0f, -102.0f},  0.22f, 5);
        addStackedPallets(ctx, {131.0f, 0.0f,  -75.5f},  0.00f, 4);
        addStackedPallets(ctx, {171.0f, 0.0f,   -6.0f},  0.35f, 4);
        addStackedPallets(ctx, {126.0f, 0.0f,   24.0f}, -0.15f, 3);

        // Industrial Electrical Transformer Boxes (skateable tops!)
        world_props::addElectricalBox(ctx, {132.5f, 0.0f, -135.0f}, 0.0f);
        world_props::addElectricalBox(ctx, {155.5f, 0.0f, -124.0f}, PI * 0.5f);
        world_props::addElectricalBox(ctx, {101.0f, 0.0f,  -72.0f}, PI * 0.5f);
        world_props::addElectricalBox(ctx, {174.5f, 0.0f,  -56.0f}, 0.0f);
        world_props::addElectricalBox(ctx, {160.5f, 0.0f,    6.5f}, 0.0f);
        world_props::addElectricalBox(ctx, {105.0f, 0.0f,   28.5f}, 0.0f);

        // Parked Quarry Utility & Work Vehicles (strictly inside Quarry loading bays, zero runway conflict!)
        world_props::addParkedCar(ctx, {118.0f, 0.0f, -100.5f}, 0.0f,      {0.88f, 0.89f, 0.86f}); // utility white
        world_props::addParkedCar(ctx, {151.5f, 0.0f, -129.0f}, PI * 0.5f, {0.92f, 0.72f, 0.14f}); // safety yellow
        world_props::addParkedCar(ctx, {103.5f, 0.0f,  -32.0f}, PI * 0.5f, {0.82f, 0.36f, 0.16f}); // rusty orange
        world_props::addParkedCar(ctx, {148.0f, 0.0f,   26.5f}, 0.0f,      {0.24f, 0.42f, 0.62f}); // slate work blue

        // Angled Yellow Industrial Pole Jams (4 rugged Quarry street hits!)
        world_props::addPoleJam(ctx, {126.5f, 0.0f, -58.0f},  0.00f, 1.10f);
        world_props::addPoleJam(ctx, {140.0f, 0.0f, -46.0f},  0.35f, 1.08f);
        world_props::addPoleJam(ctx, {125.0f, 0.0f,  -8.0f}, -0.25f, 1.08f);
        world_props::addPoleJam(ctx, {156.5f, 0.0f,  17.0f},  0.00f, 1.12f);

        // Industrial Trash Bins & Quarry Road Entry Crosswalk
        world_props::addTrashBin(ctx, {131.5f, 0.0f, -110.0f}, 0.0f);
        world_props::addTrashBin(ctx, {155.0f, 0.0f,  -88.0f}, 0.0f);
        world_props::addTrashBin(ctx, {108.0f, 0.0f,    8.0f}, 0.0f);
        world_props::addTrashBin(ctx, {176.0f, 0.0f,    2.0f}, 0.0f);
        world_props::addCrosswalk(ctx, {95.5f, 0.0f,  -36.0f}, -PI * 0.5f, 9.0f, 2.6f);

        // Graffiti-tagged Quarry Jersey Barriers (using all 3 graffiti variants!)
        world_props::addJerseyBarrier(ctx.batcher, ctx.world, -1, {104.0f, 0.0f, -44.0f}, 0.10f, 3.6f, 0);
        world_props::addJerseyBarrier(ctx.batcher, ctx.world, -1, {110.0f, 0.0f, -43.5f}, -0.12f, 3.6f, 1);
        world_props::addJerseyBarrier(ctx.batcher, ctx.world, -1, {136.0f, 0.0f,   4.0f}, 0.0f,  3.8f, 2);
        world_props::addJerseyBarrier(ctx.batcher, ctx.world, -1, {144.0f, 0.0f,   4.0f}, 0.0f,  3.8f, 0);

        // Industrial Dumpsters & Quarry Flatbar Rail
        world_props::addDumpster(ctx.batcher, ctx.world, -1, {101.0f, 0.0f, -96.0f}, 0.0f);
        world_props::addDumpster(ctx.batcher, ctx.world, -1, {178.0f, 0.0f, -46.0f}, PI * 0.5f);
        world_props::addDumpster(ctx.batcher, ctx.world, -1, {102.0f, 0.0f,  24.0f}, 0.0f);

        auto& qChrom = ctx.batcher.getAt(134.0f, -40.0f, MAT_METAL_CHROME, true, LOD_OBSTACLE);
        qChrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        qChrom.tubeRail({126.0f, 0.52f, -38.0f}, {136.0f, 0.52f, -38.0f}, 0.044f, 0.0f, 0.0f, 1, 10, true, true);
        ctx.addEdge({{126.0f, 0.53f, -38.0f}, {136.0f, 0.53f, -38.0f}, {0, 1, 0}, EDGE_RAIL, -1, -1});

        // Perimeter Chain-Link Security Fencing & Industrial Banners along North/East Quarry borders
        world_props::addChainLinkFence(ctx.batcher, ctx.world, -1, { 95.0f, 0.0f, -145.0f}, {185.0f, 0.0f, -145.0f}, 3.0f, false);
        world_props::addChainLinkFence(ctx.batcher, ctx.world, -1, {185.0f, 0.0f, -145.0f}, {185.0f, 0.0f,   30.0f}, 3.0f, false);
        world_props::addSponsorBanner(ctx.batcher, -1, {145.0f, 0.0f, -143.5f}, 0.0f, 9.0f, 2.4f, 4.0f, MAT_BANNER_1);
        world_props::addFireHydrant(ctx.batcher, ctx.world, -1, {96.5f, 0.0f, -26.0f});
        world_props::addBollard(ctx.batcher, ctx.world, -1, {96.5f, 0.0f, -12.0f}, 0.90f, true);
        world_props::addBollard(ctx.batcher, ctx.world, -1, {96.5f, 0.0f,  -8.0f}, 0.90f, true);
    }
}

} // namespace

// ============================================================================
// PUBLIC DISTRICT 3 & 4 BUILDER ENTRY POINT
// ============================================================================

void buildMemorialParkAndMegaQuarry(WorldBuildContext& ctx) {
    buildMemorialSkatepark(ctx);
    buildSuperUltraMegaPark(ctx);
    buildIndustrialQuarry(ctx);
}
