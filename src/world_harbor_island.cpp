// Varnhaven V4 Outer-District Open-World Builder:
//   - District 8:  Industrial Harbor, Cargo Docks & Drydock Shipyard (X[+190, +390], Z[+60, +270])
//   - District 10: Coastal Arch Causeway Bridge & Pelican Skate Island (X[-390, -190], Z[+80, +300])
// Strict single-file module implementing buildHarborAndPelicanIsland(WorldBuildContext&).
#include "world_internal.h"
#include "prop_models.h"
#include "trees.h"
#include "world_props.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace {

// Distribute a continuous temporary MeshBuilder across the 8x8 spatial cells by triangle centroid
// so long seamless structures (110m Coastal Arch Bridge, Hillside Chute, Ship Hull, Island Cliffs)
// have 0.000m seam error while keeping tight per-cell frustum & distance culling.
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

struct LocalFrame {
    Vec3 origin;
    Vec3 fwd;
    Vec3 up{0.0f, 1.0f, 0.0f};
    Vec3 right;

    LocalFrame(const Vec3& p, float yaw)
        : origin(p), fwd(fwdFromYaw(yaw)), right(rightFromYaw(yaw)) {}

    Vec3 pt(float x, float y, float z) const {
        return origin + fwd * x + up * y + right * z;
    }
};

// Mounts a floodlight tower anchored cleanly at groundY and registers the exact world floodlight position.
void addExactFloodlight(WorldBuildContext& ctx, const Vec3& lightPos, float groundY, float aimYaw) {
    float towerH = std::max(5.5f, lightPos.y - groundY + 0.55f);
    world_props::addFloodlightTower(ctx.batcher, ctx.world, -1,
                                    {lightPos.x, groundY, lightPos.z}, aimYaw, towerH, false);
    ctx.addFloodlight(lightPos);
}

// Emits a chunked thick concrete wharf/terrace slab (yBot..yTop) cleanly partitioned across spatial cells,
// with solid collision and optional underside ocean pilings.
void addChunkedDeckSlab(WorldBuildContext& ctx,
                        float x0, float z0, float x1, float z1,
                        float yBot, float yTop,
                        MatId topMat, const Vec3& tint, float uvScale,
                        SurfaceType surf, bool addSolid = true, float chunk = 32.0f) {
    for (float x = x0; x < x1 - 0.05f; x += chunk) {
        float xn = std::min(x + chunk, x1);
        for (float z = z0; z < z1 - 0.05f; z += chunk) {
            float zn = std::min(z + chunk, z1);
            int cell = spatialCell(0.5f * (x + xn), 0.5f * (z + zn));
            auto& mb = ctx.batcher.get(cell, topMat, true, LOD_MACRO);
            mb.setColor(tint, 1.0f);
            mb.setUVScale(uvScale);
            mb.bevelBoxMinMax({x, yBot, z}, {xn, yTop, zn}, 0.03f, false, 0.78f);
        }
    }
    if (addSolid) {
        ctx.addSolid({{x0, yBot, z0}, {x1, yTop, z1}, surf});
    }
}

// Emits a smooth axis-aligned linear skate/walk ramp (visual bank + analytic HF + optional side handrails).
void addLinearRamp(WorldBuildContext& ctx,
                   float x0, float z0, float x1, float z1,
                   float yAtMin, float yAtMax, bool alongX,
                   MatId mat, const Vec3& tint, SurfaceType surf,
                   float skirtBaseY, bool addSideRails = false,
                   bool addSideGrind = false, bool backingSolid = true) {
    float cx = 0.5f * (x0 + x1);
    float cz = 0.5f * (z0 + z1);
    float w  = alongX ? (z1 - z0) : (x1 - x0);
    float run = alongX ? (x1 - x0) : (z1 - z0);
    float yLo = std::min(yAtMin, yAtMax);
    float yHi = std::max(yAtMin, yAtMax);
    float rise = yHi - yLo;
    bool steep = (rise / std::max(run, 0.1f)) > 0.24f;

    MeshBuilder mb;
    mb.setColor(tint, 1.0f);
    mb.setUVScale(0.36f);
    if (alongX) {
        if (yAtMax >= yAtMin) {
            mb.bank({x0, yAtMin, cz}, { 1.0f, 0.0f, 0.0f}, w, run, rise, true, true);
        } else {
            mb.bank({x1, yAtMax, cz}, {-1.0f, 0.0f, 0.0f}, w, run, rise, true, true);
        }
        if (yLo > skirtBaseY + 0.05f) {
            mb.boxMinMax({x0, skirtBaseY, z0}, {x1, yLo, z1}, false, 0.72f);
        }
    } else {
        if (yAtMax >= yAtMin) {
            mb.bank({cx, yAtMin, z0}, {0.0f, 0.0f,  1.0f}, w, run, rise, true, true);
        } else {
            mb.bank({cx, yAtMax, z1}, {0.0f, 0.0f, -1.0f}, w, run, rise, true, true);
        }
        if (yLo > skirtBaseY + 0.05f) {
            mb.boxMinMax({x0, skirtBaseY, z0}, {x1, yLo, z1}, false, 0.72f);
        }
    }
    distributeMeshByCell(mb, ctx.batcher, mat, true, LOD_OBSTACLE);

    ctx.addHF(x0, z0, x1, z1, alongX ? HF_LINEAR_X : HF_LINEAR_Z,
              yAtMin, yAtMax, 0.0f, surf, steep);

    // Optional solid backing strictly >= 0.42m below the sloped surface so skaters never snag
    if (backingSolid && rise > 0.75f) {
        float midY = yLo + (yHi - yLo) * 0.48f - 0.35f;
        if (midY > skirtBaseY + 0.10f) {
            if (alongX) {
                if (yAtMax >= yAtMin) {
                    ctx.addSolid({{lerpf(x0, x1, 0.52f), skirtBaseY, z0}, {x1, midY, z1}, surf});
                } else {
                    ctx.addSolid({{x0, skirtBaseY, z0}, {lerpf(x0, x1, 0.48f), midY, z1}, surf});
                }
            } else {
                if (yAtMax >= yAtMin) {
                    ctx.addSolid({{x0, skirtBaseY, lerpf(z0, z1, 0.52f)}, {x1, midY, z1}, surf});
                } else {
                    ctx.addSolid({{x0, skirtBaseY, z0}, {x1, midY, lerpf(z0, z1, 0.48f)}, surf});
                }
            }
        }
    }

    if (addSideRails) {
        const float rh = 0.88f;
        MeshBuilder ch;
        ch.setColor({0.94f, 0.96f, 0.99f}, 1.0f);
        ch.setUVScale(1.0f);
        for (float side : {-1.0f, 1.0f}) {
            Vec3 a, b;
            float fA = yAtMin, fB = yAtMax;
            if (alongX) {
                float rz = cz + side * (w * 0.5f - 0.12f);
                a = {x0 + 0.15f, yAtMin + rh, rz};
                b = {x1 - 0.15f, yAtMax + rh, rz};
            } else {
                float rx = cx + side * (w * 0.5f - 0.12f);
                a = {rx, yAtMin + rh, z0 + 0.15f};
                b = {rx, yAtMax + rh, z1 - 0.15f};
            }
            int midPosts = std::max(1, (int)(run / 4.2f));
            ch.tubeRail(a, b, 0.040f, fA, fB, midPosts, 8, true, true);
            if (addSideGrind) {
                ctx.addEdge({a + Vec3(0, 0.015f, 0), b + Vec3(0, 0.015f, 0),
                             {0, 1, 0}, EDGE_RAIL, -1, -1});
            }
        }
        distributeMeshByCell(ch, ctx.batcher, MAT_METAL_CHROME, true, LOD_OBSTACLE);
    }
}

// Emits a walkable + grindable steel/concrete stair flight with smooth analytic ramp underneath
// so both on-foot climbing (F) and high-speed skating/grinding work seamlessly!
void addWalkableStairFlight(WorldBuildContext& ctx,
                            float x0, float z0, float x1, float z1,
                            float yAtMin, float yAtMax, bool alongX,
                            int numSteps, MatId mat, const Vec3& tint,
                            SurfaceType surf, bool addRailBothSides = true) {
    float cx = 0.5f * (x0 + x1);
    float cz = 0.5f * (z0 + z1);
    float w  = alongX ? (z1 - z0) : (x1 - x0);
    float run = alongX ? (x1 - x0) : (z1 - z0);
    float yLo = std::min(yAtMin, yAtMax);
    float yHi = std::max(yAtMin, yAtMax);
    float stepRise = (yHi - yLo) / (float)std::max(1, numSteps);
    float stepRun  = run / (float)std::max(1, numSteps);

    MeshBuilder mb;
    mb.setColor(tint, 1.0f);
    mb.setUVScale(0.45f);
    if (alongX) {
        if (yAtMax >= yAtMin) {
            mb.staircase({x1, yAtMax, cz}, {-1.0f, 0.0f, 0.0f}, w, numSteps, stepRise, stepRun, true, yLo);
        } else {
            mb.staircase({x0, yAtMin, cz}, { 1.0f, 0.0f, 0.0f}, w, numSteps, stepRise, stepRun, true, yLo);
        }
    } else {
        if (yAtMax >= yAtMin) {
            mb.staircase({cx, yAtMax, z1}, {0.0f, 0.0f, -1.0f}, w, numSteps, stepRise, stepRun, true, yLo);
        } else {
            mb.staircase({cx, yAtMin, z0}, {0.0f, 0.0f,  1.0f}, w, numSteps, stepRise, stepRun, true, yLo);
        }
    }
    distributeMeshByCell(mb, ctx.batcher, mat, true, LOD_OBSTACLE);

    // Smooth walk/skate heightfield matching stair nosing profile
    ctx.addHF(x0, z0, x1, z1, alongX ? HF_LINEAR_X : HF_LINEAR_Z,
              yAtMin, yAtMax, 0.0f, surf, true);

    if (addRailBothSides) {
        MeshBuilder ch;
        ch.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        ch.setUVScale(1.0f);
        const float rh = 0.88f;
        for (float side : {-1.0f, 1.0f}) {
            Vec3 a, b;
            if (alongX) {
                float rz = cz + side * (w * 0.5f - 0.06f);
                a = {x0 + 0.12f, yAtMin + rh, rz};
                b = {x1 - 0.12f, yAtMax + rh, rz};
            } else {
                float rx = cx + side * (w * 0.5f - 0.06f);
                a = {rx, yAtMin + rh, z0 + 0.12f};
                b = {rx, yAtMax + rh, z1 - 0.12f};
            }
            ch.tubeRail(a, b, 0.036f, yAtMin, yAtMax, std::max(1, (int)(run / 3.8f)), 8, true, true);
            ctx.addEdge({a + Vec3(0, 0.015f, 0), b + Vec3(0, 0.015f, 0),
                         {0, 1, 0}, EDGE_RAIL, -1, -1});
        }
        distributeMeshByCell(ch, ctx.batcher, MAT_METAL_CHROME, true, LOD_OBSTACLE);
    }
}

// Emits a sculpted coastal lantern bollard / cave sconce light (LOD_DETAIL).
void addCoastalLanternPost(ParkBatcher& batcher, const Vec3& basePos, float height = 1.65f,
                           const Vec3& glowCol = {1.0f, 0.86f, 0.58f}) {
    int cell = spatialCell(basePos.x, basePos.z);
    auto& steel = batcher.get(cell, MAT_METAL_STEEL, true, LOD_DETAIL);
    auto& lamp  = batcher.getLamp(cell, MAT_METAL_CHROME);

    steel.setColor({0.22f, 0.25f, 0.29f}, 1.0f);
    steel.cylinderTaper(basePos, basePos + Vec3(0.0f, height - 0.36f, 0.0f), 0.11f, 0.075f, 8, false, true);
    steel.cylinder(basePos + Vec3(0.0f, height - 0.36f, 0.0f), basePos + Vec3(0.0f, height - 0.28f, 0.0f), 0.135f, 8, true);
    steel.cylinder(basePos + Vec3(0.0f, height - 0.04f, 0.0f), basePos + Vec3(0.0f, height + 0.03f, 0.0f), 0.145f, 8, true);
    steel.cone(basePos + Vec3(0.0f, height + 0.02f, 0.0f), basePos + Vec3(0.0f, height + 0.18f, 0.0f), 0.155f, 8, true);

    lamp.setColor(glowCol, 1.0f);
    lamp.cylinder(basePos + Vec3(0.0f, height - 0.28f, 0.0f), basePos + Vec3(0.0f, height - 0.04f, 0.0f), 0.092f, 8, false);
}

// Emits a heavy cast-iron marine mooring cleat / harbor bollard (grindable / bonkable).
void addHarborMooringBollard(WorldBuildContext& ctx, const Vec3& pos) {
    props::add(ctx.batcher, spatialCell(pos.x, pos.z), "own_poller", pos, pos.x + pos.z);
    ctx.addSolid({{pos.x - 0.26f, pos.y, pos.z - 0.26f},
                  {pos.x + 0.26f, pos.y + 0.72f, pos.z + 0.26f}, SURF_METAL});
}

// Emits a sculpted industrial harbor flatbed semi-truck with skateable flatbed trailer & grindable rails!
void addPortCargoTruck(WorldBuildContext& ctx, const Vec3& pos, float yaw, const Vec3& cabCol) {
    LocalFrame f(pos, yaw);
    int cell = spatialCell(pos.x, pos.z);
    auto& paint = ctx.batcher.get(cell, MAT_CAR_PAINT, true, LOD_OBSTACLE);
    auto& steel = ctx.batcher.get(cell, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    auto& wood  = ctx.batcher.get(cell, MAT_PIER_WOOD, true, LOD_OBSTACLE);
    auto& glass = ctx.batcher.get(cell, MAT_GLASS, false, LOD_OBSTACLE);
    auto& chrom = ctx.batcher.get(cell, MAT_METAL_CHROME, true, LOD_DETAIL);
    auto& tire  = ctx.batcher.get(cell, MAT_ASPHALT, true, LOD_DETAIL);

    // Tractor cab (+fwd: x in [+2.4, +5.8])
    paint.setColor(cabCol, 1.0f);
    paint.setUVScale(0.5f);
    paint.orientedBox(f.pt(3.55f, 1.85f, 0.0f), f.fwd, f.up, f.right, {0.95f, 1.05f, 1.12f}, true, 0.78f);
    paint.orientedBox(f.pt(5.05f, 1.25f, 0.0f), f.fwd, f.up, f.right, {0.68f, 0.56f, 1.04f}, true, 0.76f);
    glass.setColor({0.22f, 0.34f, 0.44f}, 1.0f);
    glass.orientedBox(f.pt(4.52f, 2.20f, 0.0f), f.fwd, f.up, f.right, {0.06f, 0.44f, 0.96f}, false, 0.94f);
    chrom.setColor({0.94f, 0.95f, 0.98f}, 1.0f);
    chrom.orientedBox(f.pt(5.76f, 1.15f, 0.0f), f.fwd, f.up, f.right, {0.04f, 0.42f, 0.68f}, false, 0.96f);
    // Twin vertical chrome exhaust stacks behind cab
    for (float sz : {-1.16f, 1.16f}) {
        chrom.cylinder(f.pt(2.55f, 1.10f, sz), f.pt(2.55f, 3.35f, sz), 0.065f, 8, true);
    }

    // Long skateable flatbed trailer (x in [-5.6, +2.3], top deck y = 1.32m!)
    steel.setColor({0.25f, 0.28f, 0.32f}, 1.0f);
    steel.orientedBox(f.pt(-1.65f, 1.16f, 0.0f), f.fwd, f.up, f.right, {3.95f, 0.14f, 1.22f}, true, 0.75f);
    wood.setColor({0.82f, 0.74f, 0.62f}, 1.0f);
    wood.setUVScale(0.45f);
    wood.orientedBox(f.pt(-1.65f, 1.31f, 0.0f), f.fwd, f.up, f.right, {3.90f, 0.03f, 1.14f}, false, 0.92f);

    // Chrome rub-rails along both flatbed sides (grindable!)
    for (float sz : {-1.24f, 1.24f}) {
        chrom.orientedBox(f.pt(-1.65f, 1.32f, sz), f.fwd, f.up, f.right, {3.95f, 0.04f, 0.03f}, false, 0.96f);
    }

    // 10 heavy truck tires
    tire.setColor({0.14f, 0.15f, 0.16f}, 1.0f);
    for (float wx : {-4.5f, -3.2f, 1.6f, 2.8f, 4.9f}) {
        for (float sgn : {-1.0f, 1.0f}) {
            tire.cylinder(f.pt(wx, 0.50f, sgn * 0.85f), f.pt(wx, 0.50f, sgn * 1.20f), 0.50f, 10, true);
            chrom.cylinder(f.pt(wx, 0.50f, sgn * 1.19f), f.pt(wx, 0.50f, sgn * 1.22f), 0.26f, 8, true);
        }
    }

    // Axis-aligned collision bounds (designed for cardinal yaw = 0, PI/2, PI, -PI/2)
    float ca = std::fabs(std::cos(yaw)), sa = std::fabs(std::sin(yaw));
    auto addSubBox = [&](const Vec3& lc, float hx, float hy, float hz) {
        Vec3 wc = f.pt(lc.x, lc.y, lc.z);
        float rx = hx * ca + hz * sa;
        float rz = hx * sa + hz * ca;
        ctx.addSolid({{wc.x - rx, wc.y - hy, wc.z - rz},
                      {wc.x + rx, wc.y + hy, wc.z + rz}, SURF_METAL});
    };
    addSubBox({-1.65f, 0.67f, 0.0f}, 3.95f, 0.67f, 1.22f);
    addSubBox({ 4.05f, 1.45f, 0.0f}, 1.65f, 1.45f, 1.12f);

    // Grindable flatbed side edges
    ctx.addEdge({f.pt(-5.55f, 1.36f,  1.22f), f.pt(2.25f, 1.36f,  1.22f), {0, 1, 0}, EDGE_LEDGE, -1, -1});
    ctx.addEdge({f.pt(-5.55f, 1.36f, -1.22f), f.pt(2.25f, 1.36f, -1.22f), {0, 1, 0}, EDGE_LEDGE, -1, -1});
}

// Emits a stratified California coastal sandstone cliff mound / bluff (MAT_CLIFF_ROCK + optional grass cap).
// Purely visual coastal geology hugging/underpinning playable rock-solid terraces and trails!
void emitSandstoneCliffSkirt(ParkBatcher& batcher,
                             const Vec3& center, float rx, float rz,
                             float yBase, float yTop,
                             const Vec3& rockTint, const Vec3& grassTint,
                             bool addGrassCap, unsigned seed, int segA = 20) {
    MeshBuilder cliff, cap;
    cliff.setColor(rockTint, 1.0f);
    cap.setColor(grassTint, 1.0f);

    const float profR[5]  = { 1.18f, 1.04f, 0.94f, 0.85f, 0.78f };
    const float profH[5]  = { 0.00f, 0.26f, 0.52f, 0.80f, 1.00f };
    const float profAO[5] = { 0.66f, 0.78f, 0.84f, 0.92f, 0.98f };

    float ph1 = randf(seed) * TAU;
    float ph2 = randf(seed) * TAU;
    auto ridge = [&](float a, int tier) -> float {
        return clampf(1.0f + 0.11f * std::sin(2.0f * a + ph1)
                           + 0.08f * std::cos(3.0f * a + ph2)
                           + 0.04f * std::sin(5.0f * a + tier * 0.7f),
                      0.78f, 1.24f);
    };

    std::vector<std::vector<Vec3>> rings(5, std::vector<Vec3>(segA + 1));
    std::vector<std::vector<float>> arcU(5, std::vector<float>(segA + 1, 0.0f));

    for (int j = 0; j < 5; j++) {
        for (int i = 0; i <= segA; i++) {
            float a = (i / (float)segA) * TAU;
            float rf = ridge(a, j);
            float px = center.x + std::cos(a) * rx * profR[j] * rf;
            float pz = center.z + std::sin(a) * rz * profR[j] * rf;
            float py = lerpf(yBase, yTop, profH[j]);
            if (j > 0 && j < 4) py += (yTop - yBase) * 0.025f * std::sin(3.0f * a + j);
            rings[j][i] = {px, py, pz};
            if (i > 0) {
                arcU[j][i] = arcU[j][i - 1]
                           + std::hypot(px - rings[j][i - 1].x, pz - rings[j][i - 1].z);
            }
        }
    }

    const float uS = 0.065f;
    const float vS = 0.090f;
    for (int j = 0; j < 4; j++) {
        for (int i = 0; i < segA; i++) {
            const Vec3& p00 = rings[j][i];
            const Vec3& p10 = rings[j][i + 1];
            const Vec3& p11 = rings[j + 1][i + 1];
            const Vec3& p01 = rings[j + 1][i];
            Vec3 mid = (p00 + p10 + p11 + p01) * 0.25f - center;
            Vec3 outRef = Vec3(mid.x, 0.25f, mid.z).normalized();
            Vec3 fn = (p10 - p00).cross(p01 - p00);
            fn = (fn.len2() > 1e-6f) ? fn.normalized() : outRef;
            if (fn.dot(outRef) < 0.0f) fn = -fn;
            cliff.quadUV(p00, p10, p11, p01, fn,
                         {arcU[j][i] * uS,         (p00.y - yBase) * vS},
                         {arcU[j][i + 1] * uS,     (p10.y - yBase) * vS},
                         {arcU[j + 1][i + 1] * uS, (p11.y - yBase) * vS},
                         {arcU[j + 1][i] * uS,     (p01.y - yBase) * vS},
                         profAO[j], profAO[j], profAO[j + 1], profAO[j + 1]);
        }
    }
    const float rough = clampf(0.055f * std::min(rx, rz), 0.35f, 1.5f);
    trees::crag(cliff, 0, 1.9f, rough);
    for (Vertex& q : cliff.v) q.pos.y = std::min(q.pos.y, yTop);      // never through the terrace on top
    distributeMeshByCell(cliff, batcher, MAT_CLIFF_ROCK, true, LOD_MACRO);

    if (addGrassCap) {
        Vec3 peak(center.x, yTop + 0.15f, center.z);
        unsigned cIdx = cap.vert(peak, {0, 1, 0}, peak.x * 0.08f, -peak.z * 0.08f, 1.0f);
        unsigned rBase = (unsigned)cap.v.size();
        for (int i = 0; i <= segA; i++) {
            const Vec3& rp = rings[4][i];
            cap.vert(rp, {0, 1, 0}, rp.x * 0.08f, -rp.z * 0.08f, 0.90f);
        }
        for (int i = 0; i < segA; i++) {
            cap.triFacing(cIdx, rBase + i, rBase + i + 1, {0, 1, 0});
        }
        trees::crag(cap, 0, 1.9f, rough);
        for (Vertex& q : cap.v) q.pos.y = std::min(q.pos.y, yTop + 0.12f);
        distributeMeshByCell(cap, batcher, MAT_GRASS, false, LOD_MACRO);
    }
}

// Emits a historic cast-iron coastal fort cannon on a weathered timber gun carriage (LOD_DETAIL).
void addHistoricCannon(ParkBatcher& batcher, const Vec3& basePos, float yaw) {
    LocalFrame f(basePos, yaw);
    int cell = spatialCell(basePos.x, basePos.z);
    auto& iron = batcher.get(cell, MAT_METAL_STEEL, true, LOD_DETAIL);
    auto& wood = batcher.get(cell, MAT_WOOD_SLAT, true, LOD_DETAIL);

    // Timber naval carriage cheeks + 4 small wooden carriage wheels
    wood.setColor({0.64f, 0.50f, 0.36f}, 1.0f);
    wood.setUVScale(0.9f);
    for (float sz : {-0.34f, 0.34f}) {
        wood.orientedBox(f.pt(-0.10f, 0.34f, sz), f.fwd, f.up, f.right, {0.72f, 0.24f, 0.065f}, false, 0.76f);
        for (float wx : {-0.48f, 0.34f}) {
            wood.cylinder(f.pt(wx, 0.16f, sz - 0.08f), f.pt(wx, 0.16f, sz + 0.08f), 0.16f, 8, true);
        }
    }
    wood.orientedBox(f.pt(-0.10f, 0.18f, 0.0f), f.fwd, f.up, f.right, {0.62f, 0.06f, 0.34f}, false, 0.72f);

    // Tapered weathered black cast-iron cannon barrel + muzzle reinforcement ring + cascabel knob
    iron.setColor({0.18f, 0.20f, 0.23f}, 1.0f);
    Vec3 breech = f.pt(-0.82f, 0.64f, 0.0f);
    Vec3 muzzle = f.pt( 1.28f, 0.78f, 0.0f);
    iron.cylinderTaper(breech, muzzle, 0.20f, 0.135f, 12, true, true);
    iron.sphere(breech - f.fwd * 0.14f, 0.11f, 8, 6);
    iron.cylinder(muzzle - f.fwd * 0.10f, muzzle, 0.165f, 12, true);
    // Trunnion pins resting on carriage
    iron.cylinder(f.pt(0.05f, 0.68f, -0.44f), f.pt(0.05f, 0.68f, 0.44f), 0.065f, 8, true);
}

// Emits a sculpted Monterey coastal cypress tree (gnarled trunk + tiered sunlit wind-swept canopy!).
void addCoastalCypress(ParkBatcher& batcher, const Vec3& basePos, float scale, float windYaw, unsigned seed) {
    const float s = 1.2f * scale, turn = windYaw + (randf(seed) - 0.5f) * 0.4f;
    trees::add(batcher, spatialCell(basePos.x, basePos.z), trees::CYPRESS, basePos, -turn, {s, s * (0.95f + 0.15f * randf(seed)), s}, {0.92f, 1.0f, 0.86f});
}

// ============================================================================
// DISTRICT 8: INDUSTRIAL HARBOR, CARGO DOCKS & DRYDOCK SHIPYARD
//             X[+190, +390], Z[+60, +270]
// ============================================================================
void buildDistrict8IndustrialHarbor(WorldBuildContext& ctx) {
    ParkBatcher& B = ctx.batcher;
    World& W = ctx.world;

    constexpr float WHARF_Y      =  0.55f;
    constexpr float DOCK_FLOOR_Y = -0.42f; // 0.23m above OCEAN_Y (-0.65m): 100% dry recessed graving dock!
    constexpr float SHIP_DECK_Y  =  3.85f;
    constexpr float HOLD_FLOOR_Y =  0.35f;

    // ------------------------------------------------------------------------
    // 8A. CONCRETE SHIPPING WHARF DECK, FLUSH X=+190 ENTRY RAMPS & SEAWALLS
    // ------------------------------------------------------------------------
    {
        // 4 watertight concrete wharf deck slabs framing the recessed Drydock Basin X[252,324], Z[126,206]:
        //   1) West Wharf & Container Yard:  X[196, 252], Z[62, 224]
        //   2) North Cargo Wharf:            X[252, 384], Z[62, 126]
        //   3) East Quay & Harbor Point:     X[324, 384], Z[126, 224]
        //   4) South Drydock Caisson Apron:  X[252, 324], Z[206, 224]
        addChunkedDeckSlab(ctx, 196.0f,  62.0f, 252.0f, 224.0f, -2.20f, WHARF_Y,
                           MAT_QUAY, {0.93f, 0.92f, 0.89f}, 0.16f, SURF_CONCRETE, true, 32.0f);
        addChunkedDeckSlab(ctx, 252.0f,  62.0f, 384.0f, 126.0f, -2.20f, WHARF_Y,
                           MAT_QUAY, {0.93f, 0.92f, 0.89f}, 0.16f, SURF_CONCRETE, true, 32.0f);
        addChunkedDeckSlab(ctx, 324.0f, 126.0f, 384.0f, 224.0f, -2.20f, WHARF_Y,
                           MAT_QUAY, {0.93f, 0.92f, 0.89f}, 0.16f, SURF_CONCRETE, true, 32.0f);
        addChunkedDeckSlab(ctx, 252.0f, 206.0f, 324.0f, 224.0f, -2.20f, WHARF_Y,
                           MAT_QUAY, {0.91f, 0.90f, 0.87f}, 0.16f, SURF_CONCRETE, true, 32.0f);

        // Asphalt Harbor Avenue spine running East from Oceanview Blvd entry (Z[78,94], X[196,356])
        // Warp #8 spawns cleanly at (206.0, 0.55, 88.0), yaw=0.38 -> 10m+ wide-open concrete/asphalt!
        for (float x = 196.0f; x < 356.0f - 0.1f; x += 32.0f) {
            float xn = std::min(x + 32.0f, 356.0f);
            int cell = spatialCell(0.5f * (x + xn), 86.0f);
            auto& road = B.get(cell, MAT_ASPHALT, false, LOD_MACRO);
            road.setColor({0.94f, 0.94f, 0.95f}, 1.0f);
            road.setUVScale(0.11f);
            road.quad({x, WHARF_Y + 0.008f, 80.0f}, {xn, WHARF_Y + 0.008f, 80.0f},
                      {xn, WHARF_Y + 0.008f, 94.0f}, {x,  WHARF_Y + 0.008f, 94.0f},
                      {0, 1, 0}, xn - x, 14.0f);
        }

        // 3 Flush Concrete Entry Ramps along X = +190 -> +196 (0.00m -> +0.55m, silky 9% grade!)
        //   Ramp #1: Mega Park East entry (Z[62, 74])
        addLinearRamp(ctx, 190.0f, 62.0f, 196.0f, 74.0f, 0.0f, WHARF_Y, true,
                      MAT_CONCRETE_PLAZA, {0.94f, 0.93f, 0.90f}, SURF_CONCRETE, -1.6f, false, false, false);
        //   Ramp #2: Main Oceanview Blvd Harbor Causeway Entry (Z[76, 96])
        addLinearRamp(ctx, 190.0f, 76.0f, 196.0f, 96.0f, 0.0f, WHARF_Y, true,
                      MAT_ASPHALT, {0.92f, 0.92f, 0.94f}, SURF_ASPHALT, -1.6f, false, false, false);
        //   Ramp #3: Waterfront Seawall South Promenade Entry (Z[98, 112])
        addLinearRamp(ctx, 190.0f, 98.0f, 196.0f, 112.0f, 0.0f, WHARF_Y, true,
                      MAT_CONCRETE_PLAZA, {0.94f, 0.93f, 0.90f}, SURF_CONCRETE, -1.6f, false, false, false);

        // Industrial Harbor Entry Overhead Steel Truss Sign Gantry at X = 198.5 spanning Main Entry!
        {
            int cell = spatialCell(198.5f, 86.0f);
            auto& st = B.get(cell, MAT_METAL_STEEL, true, LOD_OBSTACLE);
            st.setColor({0.18f, 0.36f, 0.56f}, 1.0f); // Port blue steel gantry
            st.trussColumn({198.5f, WHARF_Y, 75.0f}, 9.5f, 1.0f, 1.0f, 5, 0.075f, 0.036f);
            st.trussColumn({198.5f, WHARF_Y, 97.0f}, 9.5f, 1.0f, 1.0f, 5, 0.075f, 0.036f);
            st.trussSpan({198.5f, WHARF_Y + 9.0f, 75.0f}, {198.5f, WHARF_Y + 9.0f, 97.0f},
                         1.0f, 1.1f, 8, 0.075f, 0.036f);
            ctx.addSolid({{197.9f, WHARF_Y, 74.4f}, {199.1f, WHARF_Y + 4.0f, 75.6f}, SURF_METAL});
            ctx.addSolid({{197.9f, WHARF_Y, 96.4f}, {199.1f, WHARF_Y + 4.0f, 97.6f}, SURF_METAL});

            // Double-sided Varnhaven Harbor banner hanging cleanly overhead (y = 7.4..9.4m!)
            auto& ban = B.get(cell, MAT_BANNER_1, false, LOD_OBSTACLE);
            ban.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            ban.quadUV({197.9f, WHARF_Y + 6.8f, 79.0f}, {197.9f, WHARF_Y + 6.8f, 93.0f},
                       {197.9f, WHARF_Y + 8.8f, 93.0f}, {197.9f, WHARF_Y + 8.8f, 79.0f},
                       {-1, 0, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
            ban.quadUV({199.1f, WHARF_Y + 6.8f, 93.0f}, {199.1f, WHARF_Y + 6.8f, 79.0f},
                       {199.1f, WHARF_Y + 8.8f, 79.0f}, {199.1f, WHARF_Y + 8.8f, 93.0f},
                       { 1, 0, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
        }

        // Heavy Ocean-Facing Harbor Seawall Curb Ledges (0.48m tall waxed concrete coping curbs!)
        // Protects all ocean-facing quay rims while providing epic long grindable seawall ledges!
        auto addQuaySeawallCurb = [&](float x0, float z0, float x1, float z1) {
            // Chunk in ~24m segments so cells stay crisp
            bool alongX = (x1 - x0) >= (z1 - z0);
            float step = 24.0f;
            if (alongX) {
                for (float x = x0; x < x1 - 0.1f; x += step) {
                    float xn = std::min(x + step, x1);
                    ctx.addCopingLedge(x, z0, xn, z1, WHARF_Y, WHARF_Y + 0.48f,
                                       MAT_ARCH_CONCRETE, true, EDGE_LEDGE, LOD_OBSTACLE);
                }
            } else {
                for (float z = z0; z < z1 - 0.1f; z += step) {
                    float zn = std::min(z + step, z1);
                    ctx.addCopingLedge(x0, z, x1, zn, WHARF_Y, WHARF_Y + 0.48f,
                                       MAT_ARCH_CONCRETE, true, EDGE_LEDGE, LOD_OBSTACLE);
                }
            }
        };
        // North Wharf seawall curb (X[196.5, 383.5], Z[62.0, 62.9])
        addQuaySeawallCurb(196.5f, 62.0f, 383.5f, 62.9f);
        // East Bay Harbor Point seawall curb (X[383.0, 384.0], Z[63.0, 223.5])
        addQuaySeawallCurb(383.0f, 63.0f, 384.0f, 223.5f);
        // West Ocean Wharf seawall curb south of Waterfront entry (X[196.0, 196.9], Z[114.0, 223.5])
        addQuaySeawallCurb(196.0f, 114.0f, 196.9f, 223.5f);
        // South Quay seawall curbs (leaving clean open channels for Mooring Catwalk X[302.5,306],
        // Barge Launch Kicker X[312,324], and Barge Return Bank X[332,344]!)
        addQuaySeawallCurb(196.9f, 223.0f, 302.2f, 224.0f);
        addQuaySeawallCurb(306.4f, 223.0f, 311.6f, 224.0f);
        addQuaySeawallCurb(324.4f, 223.0f, 331.6f, 224.0f);
        addQuaySeawallCurb(344.4f, 223.0f, 383.0f, 224.0f);

        // Heavy Rubber Ocean Wharf Bumper Fenders + Cast-Iron Mooring Bollards around Quay Perimeter
        for (float x = 204.0f; x <= 376.0f; x += 24.0f) {
            addHarborMooringBollard(ctx, {x, WHARF_Y, 63.6f});
            if (x < 300.0f || x > 348.0f) addHarborMooringBollard(ctx, {x, WHARF_Y, 222.2f});
            // Rubber dock bumper cylinders hanging on outer ocean face
            auto& rub = B.getAt(x, 62.0f, MAT_ASPHALT, false, LOD_DETAIL);
            rub.setColor({0.14f, 0.15f, 0.16f}, 1.0f);
            rub.cylinder({x, -0.55f, 61.75f}, {x, WHARF_Y - 0.08f, 61.75f}, 0.24f, 7, true);
        }
        for (float z = 76.0f; z <= 214.0f; z += 22.0f) {
            addHarborMooringBollard(ctx, {382.2f, WHARF_Y, z});
            auto& rub = B.getAt(384.0f, z, MAT_ASPHALT, false, LOD_DETAIL);
            rub.setColor({0.14f, 0.15f, 0.16f}, 1.0f);
            rub.cylinder({384.25f, -0.55f, z}, {384.25f, WHARF_Y - 0.08f, z}, 0.24f, 7, true);
            if (z > 120.0f) {
                addHarborMooringBollard(ctx, {197.8f, WHARF_Y, z});
            }
        }
    }

    // ------------------------------------------------------------------------
    // 8B. 3 TOWERING BLUE GANTRY PORT CRANES & MULTI-LEVEL CARGO CONTAINERS
    // ------------------------------------------------------------------------
    {
        // 3 Towering Blue Industrial Gantry Port Cranes (`addPortCrane`, height = 30m!):
        //   Crane #1 & #2 straddle the West Container Line (cantilevering East over the Drydock Ship!)
        //   Crane #3 straddles the North Container Terminal (cantilevering South over the Ship Bow!)
        world_props::addPortCrane(ctx, {223.4f, WHARF_Y, 134.0f}, 0.0f,      30.0f);
        world_props::addPortCrane(ctx, {223.4f, WHARF_Y, 174.0f}, 0.0f,      30.0f);
        world_props::addPortCrane(ctx, {288.0f, WHARF_Y,  92.0f}, PI * 0.5f, 30.0f);

        // Maritime container palette
        const Vec3 cBlue  {0.16f, 0.44f, 0.72f};
        const Vec3 cRed   {0.78f, 0.24f, 0.18f};
        const Vec3 cTeal  {0.14f, 0.56f, 0.58f};
        const Vec3 cOchre {0.86f, 0.64f, 0.18f};
        const Vec3 cGreen {0.22f, 0.52f, 0.30f};
        const Vec3 cOrange{0.88f, 0.40f, 0.16f};
        const Vec3 cSlate {0.34f, 0.40f, 0.46f};

        // ---- WEST MULTI-LEVEL STACKED CONTAINER LINE (X[220.75, 226.05], Z[116, 200]) ----
        // Stack 1 under Crane #1 (Z[128, 140], 2 side-by-side Tier-1 + 1 Tier-2 on West half!)
        world_props::addShippingContainer(B, W, -1, {222.0f, WHARF_Y,         134.0f}, PI * 0.5f, cBlue,   12.0f, 2.5f, 2.6f, true);
        world_props::addShippingContainer(B, W, -1, {224.8f, WHARF_Y,         134.0f}, PI * 0.5f, cRed,    12.0f, 2.5f, 2.6f, true);
        world_props::addShippingContainer(B, W, -1, {222.0f, WHARF_Y + 2.60f, 134.0f}, PI * 0.5f, cOchre,  12.0f, 2.5f, 2.6f, true);

        // North Steel Loading Ramp from Wharf (y=0.55) onto Stack 1 Tier-1 Roof (y=3.15)!
        addLinearRamp(ctx, 220.75f, 116.0f, 226.05f, 128.0f, WHARF_Y, WHARF_Y + 2.60f, false,
                      MAT_METAL_STEEL, {0.42f, 0.46f, 0.50f}, SURF_METAL, WHARF_Y, true, true, true);

        // Stack 2 Mid-Line (Z[145.5, 157.5], creating a 5.5m ROOF-TO-ROOF CONTAINER GAP Z[140, 145.5]!)
        world_props::addShippingContainer(B, W, -1, {222.0f, WHARF_Y, 151.5f}, PI * 0.5f, cTeal,   12.0f, 2.5f, 2.6f, true);
        world_props::addShippingContainer(B, W, -1, {224.8f, WHARF_Y, 151.5f}, PI * 0.5f, cOrange, 12.0f, 2.5f, 2.6f, true);

        // Twin Steel Gangway Grind Rails spanning the 5.5m roof-to-roof container gap (y = 3.55m)!
        {
            auto& ch = B.getAt(223.4f, 142.8f, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            ch.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            for (float rx : {223.55f, 225.85f}) {
                Vec3 a(rx, WHARF_Y + 3.02f, 139.6f);
                Vec3 b(rx, WHARF_Y + 3.02f, 145.9f);
                ch.tubeRail(a, b, 0.044f, WHARF_Y + 2.60f, WHARF_Y + 2.60f, 0, 10, true, true);
                ctx.addEdge({a + Vec3(0, 0.015f, 0), b + Vec3(0, 0.015f, 0), {0, 1, 0}, EDGE_RAIL, -1, -1});
            }
            // GapZone #1 (D8): CONTAINER STACK GAP (1100 pts)
            ctx.addGap({{220.2f, WHARF_Y + 2.2f, 140.2f}, {226.8f, WHARF_Y + 10.5f, 145.3f},
                        "CONTAINER STACK GAP", 1100});
        }

        // Stack 3 Double-Tier under Crane #2 (Z[168, 180], rising to Tier-2 Roof y = 5.75m!)
        world_props::addShippingContainer(B, W, -1, {222.0f, WHARF_Y,         174.0f}, PI * 0.5f, cGreen, 12.0f, 2.5f, 2.6f, false);
        world_props::addShippingContainer(B, W, -1, {224.8f, WHARF_Y,         174.0f}, PI * 0.5f, cBlue,  12.0f, 2.5f, 2.6f, false);
        world_props::addShippingContainer(B, W, -1, {222.0f, WHARF_Y + 2.60f, 174.0f}, PI * 0.5f, cRed,   12.0f, 2.5f, 2.6f, true);
        world_props::addShippingContainer(B, W, -1, {224.8f, WHARF_Y + 2.60f, 174.0f}, PI * 0.5f, cOchre, 12.0f, 2.5f, 2.6f, true);

        // Mid Steel Loading Ramp connecting Stack 2 Tier-1 (y=3.15) UP to Stack 3 Tier-2 (y=5.75)!
        addLinearRamp(ctx, 220.75f, 157.5f, 226.05f, 168.0f, WHARF_Y + 2.60f, WHARF_Y + 5.20f, false,
                      MAT_SKATELITE, {0.95f, 0.92f, 0.86f}, SURF_WOOD, WHARF_Y, true, true, true);

        // Dramatic 20m South Descent Steel Ramp dropping from Stack 3 Tier-2 (y=5.75) down to Wharf (y=0.55)!
        addLinearRamp(ctx, 220.75f, 180.0f, 226.05f, 200.0f, WHARF_Y + 5.20f, WHARF_Y, false,
                      MAT_SKATELITE, {0.95f, 0.92f, 0.86f}, SURF_WOOD, WHARF_Y, true, true, true);

        // West Yard Concrete Quarterpipe Facing Container Alley (X[202, 207.5], Z[136, 156], H=2.1m)
        {
            const float qx0 = 202.0f, qxLip = 204.0f, qxFoot = 207.4f;
            const float qz0 = 136.0f, qz1 = 156.0f, qH = 2.10f, qK = 0.95f;
            auto& conc = B.getAt(204.5f, 146.0f, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
            auto& ch   = B.getAt(204.0f, 146.0f, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            conc.setColor({0.94f, 0.93f, 0.90f}, 1.0f);
            conc.setUVScale(0.35f);
            conc.quarterPipe({qxFoot, WHARF_Y, 146.0f}, {-1.0f, 0.0f, 0.0f},
                             qz1 - qz0, qxFoot - qxLip, qH, 16, qK, qxLip - qx0, true, true);
            ctx.addHF(qxLip, qz0, qxFoot, qz1, HF_QP_NEG_X, WHARF_Y, qH, qK, SURF_CONCRETE, true);
            ctx.addSolid({{qx0, WHARF_Y + qH - 0.30f, qz0}, {qxLip, WHARF_Y + qH, qz1}, SURF_CONCRETE});
            ctx.addSolid({{qx0, WHARF_Y, qz0}, {qxLip - 0.32f, WHARF_Y + qH - 0.30f, qz1}, SURF_CONCRETE});
            ch.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            ch.cylinder({qxLip, WHARF_Y + qH + 0.04f, qz0}, {qxLip, WHARF_Y + qH + 0.04f, qz1}, 0.046f, 10, true);
            ctx.addEdge({{qxLip, WHARF_Y + qH + 0.05f, qz0}, {qxLip, WHARF_Y + qH + 0.05f, qz1},
                         {0.38f, 0.92f, 0.0f}, EDGE_COPING, -1, -1});
        }

        // ---- NORTH CONTAINER TERMINAL & GANTRY CRANE LINE (X[250, 324], Z[68, 80]) ----
        // North-West Approach Ramp up to Row N1/N2 (y = 0.55 -> 3.15m)
        addLinearRamp(ctx, 250.0f, 71.75f, 262.0f, 77.05f, WHARF_Y, WHARF_Y + 2.60f, true,
                      MAT_METAL_STEEL, {0.42f, 0.46f, 0.50f}, SURF_METAL, WHARF_Y, true, true, true);

        world_props::addShippingContainer(B, W, -1, {268.0f, WHARF_Y, 73.0f}, 0.0f, cSlate,  12.0f, 2.5f, 2.6f, true);
        world_props::addShippingContainer(B, W, -1, {268.0f, WHARF_Y, 75.8f}, 0.0f, cTeal,   12.0f, 2.5f, 2.6f, true);

        // Gangway rail bridge X[274, 279] -> Stack N3/N4 (X[279, 291])
        world_props::addShippingContainer(B, W, -1, {285.0f, WHARF_Y, 73.0f}, 0.0f, cRed,    12.0f, 2.5f, 2.6f, true);
        world_props::addShippingContainer(B, W, -1, {285.0f, WHARF_Y, 75.8f}, 0.0f, cOchre,  12.0f, 2.5f, 2.6f, true);
        {
            auto& ch = B.getAt(276.5f, 74.4f, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            ch.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            Vec3 rA(273.8f, WHARF_Y + 3.00f, 74.4f);
            Vec3 rB(279.2f, WHARF_Y + 3.00f, 74.4f);
            ch.tubeRail(rA, rB, 0.044f, WHARF_Y + 2.60f, WHARF_Y + 2.60f, 0, 10, true, true);
            ctx.addEdge({rA + Vec3(0, 0.015f, 0), rB + Vec3(0, 0.015f, 0), {0, 1, 0}, EDGE_RAIL, -1, -1});
        }

        // Launch kicker on East end of N3/N4 (X[287.5, 291.0]) across 6.5m GANTRY CRANE LINE gap to N5/N6 (X[297.5, 309.5])!
        addLinearRamp(ctx, 287.5f, 71.75f, 291.0f, 77.05f, WHARF_Y + 2.60f, WHARF_Y + 3.55f, true,
                      MAT_SKATELITE, {0.98f, 0.92f, 0.80f}, SURF_WOOD, WHARF_Y + 2.60f, false, false, false);
        world_props::addShippingContainer(B, W, -1, {303.5f, WHARF_Y, 73.0f}, 0.0f, cBlue,   12.0f, 2.5f, 2.6f, true);
        world_props::addShippingContainer(B, W, -1, {303.5f, WHARF_Y, 75.8f}, 0.0f, cGreen,  12.0f, 2.5f, 2.6f, true);
        addLinearRamp(ctx, 297.5f, 71.75f, 301.0f, 77.05f, WHARF_Y + 3.40f, WHARF_Y + 2.60f, true,
                      MAT_SKATELITE, {0.98f, 0.92f, 0.80f}, SURF_WOOD, WHARF_Y + 2.60f, false, false, false);
        // East Steel Exit Ramp from N5/N6 down to North Wharf (X[309.5, 321.5])
        addLinearRamp(ctx, 309.5f, 71.75f, 321.5f, 77.05f, WHARF_Y + 2.60f, WHARF_Y, true,
                      MAT_METAL_STEEL, {0.42f, 0.46f, 0.50f}, SURF_METAL, WHARF_Y, true, true, true);

        // GapZone #2 (D8): GANTRY CRANE LINE (1200 pts)
        ctx.addGap({{291.0f, WHARF_Y + 2.6f, 71.4f}, {297.5f, WHARF_Y + 11.5f, 77.4f},
                    "GANTRY CRANE LINE", 1200});

        // Scenic stacked North Seawall Backdrop Containers (Z = 66.2, clear of road Z[80,94])
        const Vec3 bgCols[5] = { cOrange, cBlue, cRed, cTeal, cOchre };
        for (int i = 0; i < 5; i++) {
            float bx = 266.0f + i * 22.0f;
            world_props::addShippingContainer(B, W, -1, {bx, WHARF_Y, 66.2f}, 0.0f, bgCols[i], 12.0f, 2.5f, 2.6f, true);
            if (i % 2 == 0) {
                world_props::addShippingContainer(B, W, -1, {bx, WHARF_Y + 2.60f, 66.2f}, 0.0f, bgCols[(i + 2) % 5],
                                                  12.0f, 2.5f, 2.6f, true);
            }
        }
    }

    // ------------------------------------------------------------------------
    // 8C. RECESSED CONCRETE DRYDOCK BASIN & 56m SKATABLE CARGO SHIP HULL
    //     Basin X[252, 324], Z[126, 206]; Ship Z[138, 194], Center X = 288.0!
    // ------------------------------------------------------------------------
    {
        // 1) Recessed Concrete Graving-Dock Basin Floor (y = -0.42m, dry & above -0.65m ocean!)
        addChunkedDeckSlab(ctx, 252.0f, 126.0f, 324.0f, 206.0f, -2.00f, DOCK_FLOOR_Y,
                           MAT_ARCH_CONCRETE, {0.82f, 0.81f, 0.78f}, 0.20f, SURF_CONCRETE, true, 36.0f);

        // Stepped concrete drydock altar ledges (+0.10m intermediate bench around all 4 basin walls, grindable!)
        ctx.addCopingLedge(252.0f, 136.0f, 254.2f, 196.0f, DOCK_FLOOR_Y, 0.10f, MAT_ARCH_CONCRETE, true, EDGE_LEDGE);
        ctx.addCopingLedge(321.8f, 128.0f, 324.0f, 204.0f, DOCK_FLOOR_Y, 0.10f, MAT_ARCH_CONCRETE, true, EDGE_LEDGE);
        ctx.addCopingLedge(265.0f, 126.0f, 321.8f, 128.2f, DOCK_FLOOR_Y, 0.10f, MAT_ARCH_CONCRETE, true, EDGE_LEDGE);
        ctx.addCopingLedge(265.0f, 203.8f, 321.8f, 206.0f, DOCK_FLOOR_Y, 0.10f, MAT_ARCH_CONCRETE, true, EDGE_LEDGE);

        // 2 Smooth Drydock Concrete Roll-In Ramps (Wharf +0.55m <-> Drydock Floor -0.42m!)
        addLinearRamp(ctx, 253.0f, 126.0f, 263.0f, 136.0f, WHARF_Y, DOCK_FLOOR_Y, false,
                      MAT_CONCRETE_PLAZA, {0.90f, 0.89f, 0.86f}, SURF_CONCRETE, DOCK_FLOOR_Y, false, false, false);
        addLinearRamp(ctx, 253.0f, 196.0f, 263.0f, 206.0f, DOCK_FLOOR_Y, WHARF_Y, false,
                      MAT_CONCRETE_PLAZA, {0.90f, 0.89f, 0.86f}, SURF_CONCRETE, DOCK_FLOOR_Y, false, false, false);

        // Heavy Yellow-and-Steel Drydock Caisson Floodgate sealing South Basin Mouth (Z[205.0, 207.4])
        {
            auto& st = B.getAt(288.0f, 206.2f, MAT_METAL_STEEL, true, LOD_OBSTACLE);
            auto& yl = B.getAt(288.0f, 206.2f, MAT_CURB_YELLOW, true, LOD_OBSTACLE);
            st.setColor({0.26f, 0.30f, 0.34f}, 1.0f);
            st.bevelBoxMinMax({266.0f, DOCK_FLOOR_Y, 205.2f}, {310.0f, WHARF_Y + 0.01f, 207.2f}, 0.04f, false, 0.72f);
            yl.setColor({0.98f, 0.84f, 0.22f}, 1.0f);
            yl.boxMinMax({266.0f, WHARF_Y - 0.14f, 205.14f}, {310.0f, WHARF_Y + 0.01f, 205.26f}, false, 0.94f);
            // Vertical stiffener ribs on caisson gate
            for (float rx = 268.0f; rx <= 308.0f; rx += 5.0f) {
                st.box({rx, 0.06f, 205.12f}, {0.16f, 0.48f, 0.14f}, false, 0.76f);
            }
        }

        // 2) Heavy Timber & Concrete Ship Keel Blocks along Drydock Floor (y = -0.42 -> +0.35m)
        {
            MeshBuilder kb;
            kb.setColor({0.62f, 0.56f, 0.48f}, 1.0f);
            kb.setUVScale(0.45f);
            for (float kz = 144.0f; kz <= 190.0f; kz += 5.5f) {
                kb.bevelBox({288.0f, -0.04f, kz}, {6.4f, 0.38f, 0.85f}, 0.03f, false, 0.70f);
            }
            distributeMeshByCell(kb, B, MAT_WOOD_SLAT, true, LOD_OBSTACLE);
        }

        // 3) 56m-LONG WEATHERED STEEL CARGO SHIP HULL (X[275.5, 300.5], Z[136.0, 194.0])
        const float shipCX   = 288.0f;
        const float portOutX = 275.5f, portLipX = 278.5f, portFlatX = 284.0f;
        const float stbdFlatX = 292.0f, stbdLipX = 297.5f, stbdOutX = 300.5f;
        const float holdZ0   = 148.0f, holdZ1   = 180.0f, holdZC    = 164.0f, holdLen = holdZ1 - holdZ0;
        const float qpRun    = 5.5f, qpH = SHIP_DECK_Y - HOLD_FLOOR_Y; // 3.50m tall ship hull halfpipe!
        const float qpK      = 0.955f;

        {
            MeshBuilder hullRed, hullNavy, holdDeck, holdSteel, chromeCop;
            hullRed.setColor({0.60f, 0.21f, 0.16f}, 1.0f);  // weathered maritime oxide-red lower hull
            hullRed.setUVScale(0.24f);
            hullNavy.setColor({0.23f, 0.28f, 0.34f}, 1.0f); // weathered dark steel upper freeboard
            hullNavy.setUVScale(0.26f);
            holdDeck.setColor({0.78f, 0.75f, 0.70f}, 1.0f); // skatelite-gripped inner cargo hold walls
            holdDeck.setUVScale(0.28f);
            holdSteel.setColor({0.34f, 0.38f, 0.43f}, 1.0f);
            holdSteel.setUVScale(0.32f);
            chromeCop.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            chromeCop.setUVScale(1.0f);

            // Outer mid-ship freeboard & oxide-red antifouling lower hull sides (Z[148, 194])
            // Lower red hull slightly inset at keel (X[276.6, 299.4]) flaring cleanly to main beam
            hullRed.boxMinMax({276.4f, -0.25f, 148.0f}, {299.6f, 1.65f, 194.0f}, true, 0.70f);
            // Upper dark navy-steel outer port & starboard bulkheads (leaving inner cargo hold open!)
            hullNavy.bevelBoxMinMax({portOutX, 1.60f, holdZ0}, {portLipX + 0.08f, SHIP_DECK_Y, 194.0f}, 0.04f, false, 0.76f);
            hullNavy.bevelBoxMinMax({stbdLipX - 0.08f, 1.60f, holdZ0}, {stbdOutX, SHIP_DECK_Y, 194.0f}, 0.04f, false, 0.76f);
            // Stern transom bulkhead (Z[180, 194])
            hullNavy.bevelBoxMinMax({portOutX, 1.60f, holdZ1}, {stbdOutX, SHIP_DECK_Y, 194.0f}, 0.04f, false, 0.76f);

            // White Plimsoll waterline accent stripe along both ship flanks
            auto& stripe = B.getAt(shipCX, holdZC, MAT_MARBLE_PLAZA, false, LOD_OBSTACLE);
            stripe.setColor({0.95f, 0.95f, 0.92f}, 1.0f);
            stripe.boxMinMax({portOutX - 0.04f, 1.56f, 147.8f}, {portOutX + 0.02f, 1.74f, 194.0f}, false, 0.95f);
            stripe.boxMinMax({stbdOutX - 0.02f, 1.56f, 147.8f}, {stbdOutX + 0.04f, 1.74f, 194.0f}, false, 0.95f);

            // Sculpted Tapered Pointed Ship Bow (Z[136.0, 148.0]) via clean multi-station hull prisms!
            std::vector<Vec2> bowLowerPoly = {
                {276.4f, 148.0f}, {299.6f, 148.0f},
                {295.5f, 142.0f}, {288.0f, 136.8f}, {280.5f, 142.0f}
            };
            std::vector<Vec2> bowUpperPoly = {
                {portOutX, 148.0f}, {stbdOutX, 148.0f},
                {297.2f, 141.5f}, {288.0f, 135.5f}, {278.8f, 141.5f}
            };
            hullRed.prism(bowLowerPoly, -0.25f, 1.65f, true);
            hullNavy.prism(bowUpperPoly, 1.60f, SHIP_DECK_Y, false);
            // Twin heavy steel ship anchors hanging on bow cheeks!
            for (float sgn : {-1.0f, 1.0f}) {
                Vec3 aPos(shipCX + sgn * 7.6f, 2.45f, 140.4f);
                holdSteel.cylinder(aPos + Vec3(0, 0.75f, 0), aPos - Vec3(0, 0.75f, 0), 0.14f, 8, true);
                holdSteel.box(aPos - Vec3(0, 0.65f, 0), {0.42f, 0.18f, 0.55f}, true, 0.80f);
            }

            // COLOSSAL INNER CARGO-HOLD HALFPIPE / QUARTERPIPE DECK (Z[148, 180], 32m long!)
            // Flat steel cargo hold floor (X[284.0, 292.0], y = 0.35m)
            holdSteel.bevelBoxMinMax({portFlatX - 0.1f, -0.10f, holdZ0}, {stbdFlatX + 0.1f, HOLD_FLOOR_Y, holdZ1},
                                     0.02f, false, 0.82f);
            // Port Curved Hull Quarterpipe Wall (rising toward -X: X[278.5, 284.0], H=3.50m!)
            holdDeck.quarterPipe({portFlatX, HOLD_FLOOR_Y, holdZC}, {-1.0f, 0.0f, 0.0f},
                                 holdLen, qpRun, qpH, 20, qpK, portLipX - portOutX, true, true);
            // Starboard Curved Hull Quarterpipe Wall (rising toward +X: X[292.0, 297.5], H=3.50m!)
            holdDeck.quarterPipe({stbdFlatX, HOLD_FLOOR_Y, holdZC}, { 1.0f, 0.0f, 0.0f},
                                 holdLen, qpRun, qpH, 20, qpK, stbdOutX - stbdLipX, true, true);

            // Welded 32m Brushed-Chrome Ship Gunwale Coping Pipes along BOTH Cargo-Hold Lips!
            chromeCop.cylinder({portLipX, SHIP_DECK_Y + 0.045f, holdZ0},
                               {portLipX, SHIP_DECK_Y + 0.045f, holdZ1}, 0.062f, 12, true);
            chromeCop.cylinder({stbdLipX, SHIP_DECK_Y + 0.045f, holdZ0},
                               {stbdLipX, SHIP_DECK_Y + 0.045f, holdZ1}, 0.062f, 12, true);

            distributeMeshByCell(hullRed,   B, MAT_CORRUGATED_METAL, true, LOD_MACRO);
            distributeMeshByCell(hullNavy,  B, MAT_METAL_STEEL,      true, LOD_MACRO);
            distributeMeshByCell(holdDeck,  B, MAT_SKATELITE,        true, LOD_MACRO);
            distributeMeshByCell(holdSteel, B, MAT_METAL_STEEL,      true, LOD_MACRO);
            distributeMeshByCell(chromeCop, B, MAT_METAL_CHROME,     true, LOD_OBSTACLE);
        }

        // Exact Analytic Collision for Cargo Ship Hull, Halfpipe Transitions & Gunwale Decks!
        //   - Cargo-hold bottom solid slab (y = -0.42..0.35m)
        ctx.addSolid({{portLipX, DOCK_FLOOR_Y, holdZ0}, {stbdLipX, HOLD_FLOOR_Y, holdZ1}, SURF_METAL});
        //   - Port & Starboard curved ship-hull quarterpipe transitions (<1mm match to quarterPipe!)
        ctx.addHF(portLipX,  holdZ0, portFlatX, holdZ1, HF_QP_NEG_X, HOLD_FLOOR_Y, qpH, qpK, SURF_METAL, true);
        ctx.addHF(stbdFlatX, holdZ0, stbdLipX,  holdZ1, HF_QP_POS_X, HOLD_FLOOR_Y, qpH, qpK, SURF_METAL, true);
        //   - Under-curve solid hull backing (strictly below steep upper curve, zero snag!)
        ctx.addSolid({{portLipX,  DOCK_FLOOR_Y, holdZ0}, {portLipX + 1.3f,  1.50f, holdZ1}, SURF_METAL});
        ctx.addSolid({{stbdLipX - 1.3f, DOCK_FLOOR_Y, holdZ0}, {stbdLipX,   1.50f, holdZ1}, SURF_METAL});
        //   - Port & Starboard main gunwale decks (y = 3.85m): thin 0.30m lip plate (< STEP) + 0.32m-inset lower hull!
        ctx.addSolid({{portOutX, SHIP_DECK_Y - 0.30f, holdZ0}, {portLipX, SHIP_DECK_Y, 194.0f}, SURF_METAL});
        ctx.addSolid({{portOutX, DOCK_FLOOR_Y, holdZ0}, {portLipX - 0.32f, SHIP_DECK_Y - 0.30f, 194.0f}, SURF_METAL});
        ctx.addSolid({{stbdLipX, SHIP_DECK_Y - 0.30f, holdZ0}, {stbdOutX, SHIP_DECK_Y, 194.0f}, SURF_METAL});
        ctx.addSolid({{stbdLipX + 0.32f, DOCK_FLOOR_Y, holdZ0}, {stbdOutX, SHIP_DECK_Y - 0.30f, 194.0f}, SURF_METAL});
        //   - Stern main deck solid (Z[180, 194])
        ctx.addSolid({{portLipX, DOCK_FLOOR_Y, holdZ1}, {stbdLipX, SHIP_DECK_Y, 194.0f}, SURF_METAL});
        //   - Forecastle Bow Deck solids (leaving center bow roll-in chute X[284.5, 291.5], Z[143, 150] open!)
        ctx.addSolid({{278.5f, DOCK_FLOOR_Y, 141.5f}, {284.5f, SHIP_DECK_Y, holdZ0}, SURF_METAL});
        ctx.addSolid({{291.5f, DOCK_FLOOR_Y, 141.5f}, {297.5f, SHIP_DECK_Y, holdZ0}, SURF_METAL});
        ctx.addSolid({{282.5f, DOCK_FLOOR_Y, 137.0f}, {293.5f, SHIP_DECK_Y, 143.0f}, SURF_METAL});

        // Chained 32m Gunwale Coping Edges (4 segments per side!)
        std::vector<Vec3> portCopPts, stbdCopPts;
        for (int i = 0; i <= 4; i++) {
            float z = lerpf(holdZ0, holdZ1, i / 4.0f);
            portCopPts.push_back({portLipX, SHIP_DECK_Y + 0.055f, z});
            stbdCopPts.push_back({stbdLipX, SHIP_DECK_Y + 0.055f, z});
        }
        ctx.addEdgeChain(portCopPts, { 0.38f, 0.92f, 0.0f}, EDGE_COPING, false);
        ctx.addEdgeChain(stbdCopPts, {-0.38f, 0.92f, 0.0f}, EDGE_COPING, false);

        // Grindable Outer Ship Deck Handrails (with wide 8m gangway openings at Z[158, 166]!)
        ctx.addDeckRail({portOutX + 0.18f, SHIP_DECK_Y, 142.5f}, {portOutX + 0.18f, SHIP_DECK_Y, 157.8f}, 1.05f, true);
        ctx.addDeckRail({portOutX + 0.18f, SHIP_DECK_Y, 166.2f}, {portOutX + 0.18f, SHIP_DECK_Y, 179.8f}, 1.05f, true);
        ctx.addDeckRail({stbdOutX - 0.18f, SHIP_DECK_Y, 142.5f}, {stbdOutX - 0.18f, SHIP_DECK_Y, 157.8f}, 1.05f, true);
        ctx.addDeckRail({stbdOutX - 0.18f, SHIP_DECK_Y, 166.2f}, {stbdOutX - 0.18f, SHIP_DECK_Y, 179.8f}, 1.05f, true);

        // 4) Cargo-Hold Center Hatch Coaming Spine & Transfer Gap (Z[161.6, 166.4])!
        {
            const float spH = 1.15f;
            addLinearRamp(ctx, 284.2f, 161.6f, 291.8f, 164.0f, HOLD_FLOOR_Y, HOLD_FLOOR_Y + spH, false,
                          MAT_METAL_STEEL, {0.42f, 0.45f, 0.50f}, SURF_METAL, HOLD_FLOOR_Y, false, false, false);
            addLinearRamp(ctx, 284.2f, 164.0f, 291.8f, 166.4f, HOLD_FLOOR_Y + spH, HOLD_FLOOR_Y, false,
                          MAT_METAL_STEEL, {0.42f, 0.45f, 0.50f}, SURF_METAL, HOLD_FLOOR_Y, false, false, false);
            // Welded steel hatch-beam apex coping rail spanning X[284.2, 291.8]
            auto& ch = B.getAt(shipCX, 164.0f, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            ch.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            ch.cylinder({284.2f, HOLD_FLOOR_Y + spH + 0.04f, 164.0f},
                        {291.8f, HOLD_FLOOR_Y + spH + 0.04f, 164.0f}, 0.048f, 10, true);
            ctx.addEdge({{284.2f, HOLD_FLOOR_Y + spH + 0.05f, 164.0f},
                         {291.8f, HOLD_FLOOR_Y + spH + 0.05f, 164.0f}, {0, 1, 0}, EDGE_COPING, -1, -1});

            // GapZone #3 (D8): DRYDOCK SHIP HULL TRANSFER (1250 pts)
            ctx.addGap({{281.0f, HOLD_FLOOR_Y + 1.2f, 161.2f}, {295.0f, SHIP_DECK_Y + 6.5f, 166.8f},
                        "DRYDOCK SHIP HULL TRANSFER", 1250});
        }

        // 5) North Bow Roll-In Chute (into Cargo Hold) + Ship-Bow Launch Kicker (pointing North!)
        addLinearRamp(ctx, 284.5f, 143.0f, 291.5f, 150.2f, SHIP_DECK_Y, HOLD_FLOOR_Y, false,
                      MAT_SKATELITE, {0.92f, 0.88f, 0.80f}, SURF_WOOD, HOLD_FLOOR_Y, false, false, true);
        // Parabolic Ship-Bow Launch Kicker rising North (-Z) from Z=143.0 -> 137.4 (y=3.85 -> 5.35m!)
        {
            MeshBuilder sk, yl;
            sk.setColor({0.96f, 0.92f, 0.84f}, 1.0f);
            sk.setUVScale(0.35f);
            sk.quarterPipe({shipCX, SHIP_DECK_Y, 143.0f}, {0.0f, 0.0f, -1.0f},
                           6.8f, 5.6f, 1.50f, 14, 0.72f, 0.0f, true, true);
            yl.setColor({1.0f, 0.90f, 0.22f}, 1.0f);
            yl.boxMinMax({284.6f, SHIP_DECK_Y + 1.42f, 137.38f}, {291.4f, SHIP_DECK_Y + 1.52f, 137.65f}, false, 0.96f);
            distributeMeshByCell(sk, B, MAT_SKATELITE, true, LOD_OBSTACLE);
            distributeMeshByCell(yl, B, MAT_CURB_YELLOW, true, LOD_OBSTACLE);
            ctx.addHF(284.6f, 137.4f, 291.4f, 143.0f, HF_QP_NEG_Z, SHIP_DECK_Y, 1.50f, 0.72f, SURF_WOOD, true);

            // GapZone #4 (D8): SHIP BOW LAUNCH GAP (1200 pts)
            ctx.addGap({{282.5f, SHIP_DECK_Y + 1.2f, 128.0f}, {293.5f, SHIP_DECK_Y + 11.5f, 138.0f},
                        "SHIP BOW LAUNCH GAP", 1200});
        }

        // 6) Wide West & East Steel Boarding Gangway Bridges connecting Wharf (+0.55m) <-> Ship Deck (+3.85m)!
        //    Built as truss-supported elevated steel ramps so skaters on Drydock Floor pass cleanly underneath!
        auto addBoardingGangway = [&](float x0, float x1, float yAtX0, float yAtX1) {
            const float gz0 = 158.0f, gz1 = 166.0f, gzc = 162.0f, gw = gz1 - gz0;
            const float span = x1 - x0;
            // Elevated thin deck plate (0.28m thick) + steel truss girders underneath
            MeshBuilder st, deck, ch;
            st.setColor({0.28f, 0.33f, 0.39f}, 1.0f);
            st.setUVScale(0.45f);
            deck.setColor({0.88f, 0.85f, 0.80f}, 1.0f);
            deck.setUVScale(0.35f);
            ch.setColor({0.95f, 0.96f, 0.99f}, 1.0f);

            const int segs = 12;
            for (int i = 0; i < segs; i++) {
                float u0 = i / (float)segs, u1 = (i + 1) / (float)segs;
                float xa = lerpf(x0, x1, u0), xb = lerpf(x0, x1, u1);
                float ya = lerpf(yAtX0, yAtX1, u0), yb = lerpf(yAtX0, yAtX1, u1);
                Vec3 n = Vec3(-(yb - ya) / (xb - xa), 1.0f, 0.0f).normalized();
                deck.quad({xa, ya, gz0}, {xa, ya, gz1}, {xb, yb, gz1}, {xb, yb, gz0}, n, gw, xb - xa);
                // Underside truss deck thickness
                st.quad({xa, ya - 0.28f, gz0}, {xb, yb - 0.28f, gz0}, {xb, yb, gz0}, {xa, ya, gz0}, {0, 0, -1});
                st.quad({xb, yb - 0.28f, gz1}, {xa, ya - 0.28f, gz1}, {xa, ya, gz1}, {xb, yb, gz1}, {0, 0,  1});
                st.quad({xa, ya - 0.28f, gz1}, {xa, ya - 0.28f, gz0}, {xb, yb - 0.28f, gz0}, {xb, yb - 0.28f, gz1}, {0, -1, 0});
            }
            // Twin side steel trusses & vertical support piers anchored on drydock floor
            st.trussSpan({x0, yAtX0 - 0.65f, gz0 + 0.25f}, {x1, yAtX1 - 0.65f, gz0 + 0.25f}, 0.50f, 0.72f, 10, 0.055f, 0.030f);
            st.trussSpan({x0, yAtX0 - 0.65f, gz1 - 0.25f}, {x1, yAtX1 - 0.65f, gz1 - 0.25f}, 0.50f, 0.72f, 10, 0.055f, 0.030f);
            float midX = 0.5f * (x0 + x1);
            float midY = 0.5f * (yAtX0 + yAtX1);
            st.trussColumn({midX, DOCK_FLOOR_Y, gz0 + 0.35f}, midY - 0.30f - DOCK_FLOOR_Y, 0.75f, 0.75f, 3, 0.062f, 0.032f);
            st.trussColumn({midX, DOCK_FLOOR_Y, gz1 - 0.35f}, midY - 0.30f - DOCK_FLOOR_Y, 0.75f, 0.75f, 3, 0.062f, 0.032f);

            // Grindable chrome gangway handrails on both sides
            for (float rz : {gz0 + 0.14f, gz1 - 0.14f}) {
                Vec3 a(x0 + 0.2f, yAtX0 + 0.90f, rz);
                Vec3 b(x1 - 0.2f, yAtX1 + 0.90f, rz);
                ch.tubeRail(a, b, 0.040f, yAtX0, yAtX1, 5, 8, true, true);
                ctx.addEdge({a + Vec3(0, 0.015f, 0), b + Vec3(0, 0.015f, 0), {0, 1, 0}, EDGE_RAIL, -1, -1});
            }

            distributeMeshByCell(deck, B, MAT_SKATELITE,    true, LOD_MACRO);
            distributeMeshByCell(st,   B, MAT_METAL_STEEL,  true, LOD_OBSTACLE);
            distributeMeshByCell(ch,   B, MAT_METAL_CHROME, true, LOD_OBSTACLE);

            ctx.addHF(x0, gz0, x1, gz1, HF_LINEAR_X, yAtX0, yAtX1, 0.0f, SURF_WOOD, false);
            (void)gzc;
            (void)span;
        };
        addBoardingGangway(248.0f, portOutX + 0.2f, WHARF_Y,     SHIP_DECK_Y);
        addBoardingGangway(stbdOutX - 0.2f, 328.0f, SHIP_DECK_Y, WHARF_Y);

        // 7) CLIMBABLE SHIP BRIDGE SUPERSTRUCTURE (X[276.5, 299.5], Z[180.0, 194.0], rising to +11.65m!)
        const float midBridgeY = 7.75f;
        const float topBridgeY = 11.65f;
        {
            int bCell = spatialCell(shipCX, 187.0f);
            auto& white = B.get(bCell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
            auto& steel = B.get(bCell, MAT_METAL_STEEL, true, LOD_OBSTACLE);
            auto& glass = B.get(bCell, MAT_GLASS, false, LOD_OBSTACLE);
            auto& red   = B.get(bCell, MAT_CURB_RED, true, LOD_OBSTACLE);
            auto& yl    = B.get(bCell, MAT_CURB_YELLOW, true, LOD_OBSTACLE);

            // Tier 1 Ship Cabin House (y = 3.85..7.75m)
            white.setColor({0.94f, 0.93f, 0.90f}, 1.0f);
            white.setUVScale(0.30f);
            white.bevelBoxMinMax({278.0f, SHIP_DECK_Y, 182.2f}, {298.0f, midBridgeY, 191.5f}, 0.06f, false, 0.78f);
            ctx.addSolid({{278.0f, SHIP_DECK_Y, 182.2f}, {298.0f, midBridgeY, 191.5f}, SURF_METAL});

            // Mid Bridge Rear Landing Deck (X[275.5, 300.5], Z[191.5, 194.0], y = 7.75m) for switchback climb!
            steel.setColor({0.38f, 0.42f, 0.46f}, 1.0f);
            steel.bevelBoxMinMax({portOutX, midBridgeY - 0.24f, 191.5f}, {stbdOutX, midBridgeY, 194.0f}, 0.03f, true, 0.82f);
            ctx.addSolid({{portOutX, midBridgeY - 0.30f, 191.5f}, {stbdOutX, midBridgeY, 194.0f}, SURF_METAL});
            ctx.addDeckRail({portOutX + 0.15f, midBridgeY, 193.85f}, {stbdOutX - 0.15f, midBridgeY, 193.85f}, 1.05f, true);

            // Tier 2 Pilot House & Bridge Wing Platform (y = 7.75..11.65m)
            white.bevelBoxMinMax({278.2f, midBridgeY, 184.0f}, {297.8f, topBridgeY, 191.2f}, 0.06f, false, 0.80f);
            // Forward cantilevered Upper Bridge Overlook Deck + Starboard Flight 2 Landing (y = 11.65m!)
            steel.bevelBoxMinMax({276.8f, topBridgeY - 0.30f, 180.4f}, {298.0f,   topBridgeY, 191.4f}, 0.04f, true, 0.84f);
            steel.bevelBoxMinMax({298.0f, topBridgeY - 0.30f, 180.4f}, {stbdOutX, topBridgeY, 182.5f}, 0.04f, true, 0.84f);
            // Pilot House solid strictly inside X[278.2, 297.8] -> 100% clear of Port Flight 1 & Stbd Flight 2!
            ctx.addSolid({{278.2f, midBridgeY, 184.0f}, {297.8f, topBridgeY - 0.30f, 191.2f}, SURF_METAL});
            ctx.addSolid({{276.8f, topBridgeY - 0.30f, 180.4f}, {298.0f,   topBridgeY, 191.4f}, SURF_METAL});
            ctx.addSolid({{298.0f, topBridgeY - 0.30f, 180.4f}, {stbdOutX, topBridgeY, 182.5f}, SURF_METAL});

            // Panoramic wrap-around dark maritime bridge windows + circular cabin portholes
            glass.setColor({0.20f, 0.34f, 0.46f}, 1.0f);
            glass.boxMinMax({279.0f, midBridgeY + 1.85f, 183.92f}, {297.0f, midBridgeY + 3.25f, 184.06f}, false, 0.94f);
            for (float px = 280.5f; px <= 295.5f; px += 3.0f) {
                glass.cylinder({px, SHIP_DECK_Y + 2.15f, 182.12f}, {px, SHIP_DECK_Y + 2.15f, 182.26f}, 0.38f, 10, true);
            }

            // Iconic Towering Maritime Orange-and-Black Smokestack Funnel + Radar Mast atop Stern!
            red.setColor({0.90f, 0.34f, 0.14f}, 1.0f);
            red.cylinderTaper({shipCX, topBridgeY, 189.2f}, {shipCX, topBridgeY + 5.2f, 189.8f}, 1.95f, 1.55f, 14, false, true);
            steel.setColor({0.16f, 0.18f, 0.21f}, 1.0f);
            steel.cylinderTaper({shipCX, topBridgeY + 4.4f, 189.7f}, {shipCX, topBridgeY + 5.9f, 189.9f}, 1.62f, 1.48f, 14, false, true);
            // Navigation radar mast & spinning cross-arm
            steel.cylinderTaper({shipCX, topBridgeY, 186.6f}, {shipCX, topBridgeY + 6.4f, 186.6f}, 0.22f, 0.08f, 8, false, true);
            steel.cylinder({shipCX - 2.6f, topBridgeY + 4.4f, 186.6f}, {shipCX + 2.6f, topBridgeY + 4.4f, 186.6f}, 0.07f, 6, true);
            ctx.addSolid({{shipCX - 2.0f, topBridgeY, 187.2f}, {shipCX + 2.0f, topBridgeY + 5.8f, 191.2f}, SURF_METAL});

            // Upper Bridge Perimeter Guardrails (OPEN 7m CENTER DROP-IN GAP X[284.5, 291.5] at Z=180.5!)
            ctx.addDeckRail({277.0f, topBridgeY, 180.55f}, {284.4f, topBridgeY, 180.55f}, 1.05f, true);
            ctx.addDeckRail({291.6f, topBridgeY, 180.55f}, {stbdOutX - 0.15f, topBridgeY, 180.55f}, 1.05f, true);
            ctx.addDeckRail({277.0f, topBridgeY, 180.55f}, {277.0f, topBridgeY, 191.2f},  1.05f, true);
            ctx.addDeckRail({297.8f, topBridgeY, 184.2f},  {297.8f, topBridgeY, 191.2f},  1.05f, true);
            ctx.addDeckRail({277.0f, topBridgeY, 191.2f},  {297.8f, topBridgeY, 191.2f},  1.05f, true);

            // Bright yellow Caveman Drop-In Launch Threshold Stripe on Upper Bridge front lip!
            yl.setColor({1.0f, 0.88f, 0.18f}, 1.0f);
            yl.boxMinMax({284.4f, topBridgeY - 0.04f, 180.38f}, {291.6f, topBridgeY + 0.02f, 180.95f}, false, 0.98f);

            // Walkable Exterior Steel Switchback Companionway Stairs (climbable on foot F all the way to +11.65m!):
            //   Flight 1 (Port Side): Z[180.0, 191.5], y = 3.85 -> 7.75m
            addWalkableStairFlight(ctx, portOutX, 180.0f, 278.0f, 191.5f, SHIP_DECK_Y, midBridgeY, false,
                                   16, MAT_METAL_STEEL, {0.42f, 0.46f, 0.52f}, SURF_METAL, true);
            //   Flight 2 (Starboard Side): Z[182.5, 191.5], y = 11.65 -> 7.75m (climbs North up to Upper Bridge Landing!)
            addWalkableStairFlight(ctx, 298.0f, 182.5f, stbdOutX, 191.5f, topBridgeY, midBridgeY, false,
                                   16, MAT_METAL_STEEL, {0.42f, 0.46f, 0.52f}, SURF_METAL, true);

            // Steep Curved Catch-Transition Wall at South end of Cargo Hold (Z[174.5, 180.0]) catching the Caveman drop!
            MeshBuilder catchSk;
            catchSk.setColor({0.95f, 0.91f, 0.84f}, 1.0f);
            catchSk.setUVScale(0.32f);
            catchSk.quarterPipe({shipCX, HOLD_FLOOR_Y, 174.5f}, {0.0f, 0.0f, 1.0f},
                                8.0f, 5.5f, 3.50f, 18, 0.95f, 0.0f, true, false);
            distributeMeshByCell(catchSk, B, MAT_SKATELITE, true, LOD_OBSTACLE);
            ctx.addHF(284.0f, 174.5f, 292.0f, 180.0f, HF_QP_POS_Z, HOLD_FLOOR_Y, 3.50f, 0.95f, SURF_WOOD, true);

            // GapZone #5 (D8): SHIP BRIDGE CAVEMAN DROP (1800 pts!)
            ctx.addGap({{283.0f, SHIP_DECK_Y + 0.8f, 173.0f}, {293.0f, topBridgeY + 4.0f, 181.8f},
                        "SHIP BRIDGE CAVEMAN DROP", 1800});

            // Secret Spot #1 of D8: DRYDOCK BRIDGE CROW'S NEST (atop the +11.65m Ship Bridge!)
            ctx.addSecretSpot({shipCX, topBridgeY + 0.65f, 183.4f},
                              "DRYDOCK BRIDGE CROW'S NEST",
                              "Climb the cargo ship companionway stairs on foot [F] to the top bridge",
                              7, 5000);

            // Hollow Metallic Steel-Hull Acoustic ReverbZone inside the Drydock Cargo Hold!
            ctx.addReverbZone(AABB({portLipX - 1.5f, -0.5f, holdZ0 - 1.0f},
                                   {stbdLipX + 1.5f, SHIP_DECK_Y + 1.6f, holdZ1 + 1.0f}),
                              0.88f);
        }
    }

    // ------------------------------------------------------------------------
    // 8D. EAST BAY HARBOR POINT: SHIPPING SHEDS, QUAY SKATE PLAZA & PORT TRUCKS
    //     X[324, 384], Z[126, 224]
    // ------------------------------------------------------------------------
    {
        // 2 Industrial Customs Shipping Sheds / Warehouses with raised skateable loading docks!
        auto addShippingShed = [&](float z0, float z1, const Vec3& wallTint, MatId muralMat) {
            const float x0 = 355.0f, x1 = 379.0f;
            const float dockX0 = 351.2f;
            const float dockY  = WHARF_Y + 1.05f; // 1.60m
            const float roofY  = WHARF_Y + 5.85f; // 6.40m
            int cell = spatialCell(367.0f, 0.5f * (z0 + z1));

            auto& metal = B.get(cell, MAT_CORRUGATED_METAL, true, LOD_MACRO);
            auto& steel = B.get(cell, MAT_METAL_STEEL, true, LOD_OBSTACLE);
            auto& mural = B.get(cell, muralMat, false, LOD_OBSTACLE);

            // Raised concrete loading dock with chrome coping & 4 grindable edges!
            ctx.addCopingLedge(dockX0, z0, x0, z1, WHARF_Y, dockY, MAT_CONCRETE_PLAZA, true, EDGE_LEDGE);

            // Smooth steel dock ramps at North & South ends of loading dock!
            addLinearRamp(ctx, dockX0, z0 - 5.2f, x0, z0, WHARF_Y, dockY, false,
                          MAT_METAL_STEEL, {0.42f, 0.45f, 0.49f}, SURF_METAL, WHARF_Y, false, false, false);
            addLinearRamp(ctx, dockX0, z1, x0, z1 + 5.2f, dockY, WHARF_Y, false,
                          MAT_METAL_STEEL, {0.42f, 0.45f, 0.49f}, SURF_METAL, WHARF_Y, false, false, false);

            // Main corrugated warehouse structure + pitched industrial skylight roof
            metal.setColor(wallTint, 1.0f);
            metal.setUVScale(0.32f);
            metal.bevelBoxMinMax({x0, WHARF_Y, z0}, {x1, roofY, z1}, 0.05f, false, 0.74f);
            ctx.addSolid({{x0, WHARF_Y, z0}, {x1, roofY, z1}, SURF_METAL});

            // Overhanging steel rain canopy over West loading dock + 3 roll-up bay doors
            steel.setColor({0.24f, 0.28f, 0.33f}, 1.0f);
            steel.bevelBoxMinMax({dockX0 - 0.4f, dockY + 3.25f, z0 - 0.3f}, {x0 + 0.1f, dockY + 3.55f, z1 + 0.3f},
                                 0.03f, true, 0.84f);
            const Vec3 up(0, 1, 0), out(-1, 0, 0), along(0, 0, 1);
            auto& paint = B.get(cell, MAT_TRIM, true, LOD_OBSTACLE);
            auto& edge  = B.get(cell, MAT_CURB_YELLOW, true, LOD_OBSTACLE);
            auto& glass = B.get(cell, MAT_GLASS, false, LOD_OBSTACLE);
            auto& roller = B.get(cell, MAT_SIDING, true, LOD_OBSTACLE);      // its boards read as shutter slats
            const Vec3 gate = (muralMat == MAT_GRAFFITI_4) ? Vec3(0.24f, 0.44f, 0.58f) : Vec3(0.66f, 0.32f, 0.22f);
            static const char* const kSheet = "ABCD1234567890^x";
            for (int b = 0; b < 3; b++) {
                const float bz = lerpf(z0 + 4.8f, z1 - 4.8f, b / 2.0f);
                const bool open = b == 1;
                // Shutter, the middle one half up with the dark hall behind it
                steel.setColor({0.07f, 0.07f, 0.08f}, 1.0f);
                steel.box({x0 - 0.01f, dockY + 1.45f, bz}, {0.03f, 1.45f, 2.1f}, false, 0.8f);
                roller.setColor(gate, 1.0f);
                roller.box({x0 - 0.05f, dockY + (open ? 2.25f : 1.45f), bz}, {0.04f, open ? 0.65f : 1.45f, 2.08f}, true, 0.86f);
                for (float q : {-1.0f, 1.0f}) edge.box({x0 - 0.09f, dockY + 1.5f, bz + q * 2.22f}, {0.09f, 1.5f, 0.13f}, false, 0.84f);
                steel.setColor({0.40f, 0.42f, 0.44f}, 1.0f);
                steel.box({x0 - 0.16f, dockY + 3.05f, bz}, {0.18f, 0.16f, 2.35f}, true, 0.84f);
                // Rubber buffers on the dock, number plate, lamp
                for (float q : {-1.0f, 1.0f}) { steel.setColor({0.10f, 0.10f, 0.11f}, 1.0f); steel.box({dockX0 - 0.07f, dockY - 0.42f, bz + q * 1.2f}, {0.07f, 0.24f, 0.16f}, true, 0.8f); }
                paint.setColor({0.96f, 0.95f, 0.91f}, 1.0f);
                paint.box({x0 - 0.05f, dockY + 2.45f, bz + 3.05f}, {0.03f, 0.46f, 0.46f}, true, 0.9f);
                const int k = (muralMat == MAT_GRAFFITI_4 ? 4 : 7) + b;
                auto& num = B.get(cell, MAT_STENCIL, false, LOD_DETAIL);
                num.setColor(kSheet[k] ? Vec3(0.20f, 0.22f, 0.24f) : Vec3(1, 1, 1), 1.0f);
                const Vec3 c(x0 - 0.09f, dockY + 2.45f, bz + 3.05f), h = up * 0.42f, w = along * 0.42f;
                const float u0 = (k % 4) * 0.25f, v1 = 1.0f - (k / 4) * 0.25f;
                num.quadUV(c - h - w, c - h + w, c + h + w, c + h - w, out, {u0, v1 - 0.25f}, {u0 + 0.25f, v1 - 0.25f}, {u0 + 0.25f, v1}, {u0, v1});
                steel.setColor({0.18f, 0.20f, 0.22f}, 1.0f);
                steel.cylinder({x0 - 0.05f, dockY + 3.02f, bz + 3.05f}, {x0 - 0.42f, dockY + 3.14f, bz + 3.05f}, 0.022f, 6, true);
                steel.cone({x0 - 0.44f, dockY + 2.98f, bz + 3.05f}, {x0 - 0.44f, dockY + 3.20f, bz + 3.05f}, 0.17f, 12, true);
            }
            // Strip of factory glass above the canopy, corner posts, gutter and downpipes
            const int panes = 12;
            for (int i = 0; i < panes; i++) {
                const float z = lerpf(z0 + 1.6f, z1 - 1.6f, (i + 0.5f) / panes);
                glass.setColor((i * 7) % 5 == 0 ? Vec3(0.95f, 0.90f, 0.70f) : Vec3(0.55f, 0.62f, 0.64f), 1.0f);
                glass.box({x0 - 0.02f, roofY - 0.62f, z}, {0.03f, 0.34f, 0.88f}, false, 1.0f);
                paint.setColor({0.62f, 0.64f, 0.64f}, 1.0f);
                paint.box({x0 - 0.05f, roofY - 0.62f, z + 0.93f}, {0.04f, 0.38f, 0.04f}, false, 0.9f);
            }
            for (float h : {-1.0f, 1.0f}) paint.box({x0 - 0.05f, roofY - 0.62f + h * 0.38f, 0.5f * (z0 + z1)}, {0.05f, 0.04f, 0.5f * (z1 - z0) - 1.5f}, true, 0.9f);
            steel.setColor({0.50f, 0.52f, 0.54f}, 1.0f);
            steel.cylinder({x0 - 0.14f, roofY - 0.08f, z0}, {x0 - 0.14f, roofY - 0.08f, z1}, 0.10f, 8, true);
            for (float z : {z0 + 0.35f, z1 - 0.35f}) steel.cylinder({x0 - 0.12f, dockY, z}, {x0 - 0.12f, roofY - 0.1f, z}, 0.055f, 8, false);
            // Shallow gable roof with light ridge
            metal.setColor(wallTint * 0.92f, 1.0f);
            const float mx = 0.5f * (x0 + x1), rise = 1.5f;
            metal.quad({x0 - 0.3f, roofY, z0 - 0.3f}, {x0 - 0.3f, roofY, z1 + 0.3f}, {mx, roofY + rise, z1 + 0.3f}, {mx, roofY + rise, z0 - 0.3f}, Vec3(-rise, mx - x0, 0).normalized());
            metal.quad({x1 + 0.3f, roofY, z0 - 0.3f}, {x1 + 0.3f, roofY, z1 + 0.3f}, {mx, roofY + rise, z1 + 0.3f}, {mx, roofY + rise, z0 - 0.3f}, Vec3(rise, mx - x0, 0).normalized());
            for (float z : {z0 - 0.02f, z1 + 0.02f}) {
                const Vec3 n(0, 0, z < 0.5f * (z0 + z1) ? -1.0f : 1.0f);
                const unsigned a = metal.vert({x0, roofY, z}, n, 0, 0, 0.9f), b = metal.vert({x1, roofY, z}, n, 1, 0, 0.9f), c = metal.vert({mx, roofY + rise, z}, n, 0.5f, 1, 0.95f);
                metal.triFacing(a, b, c, n);
            }
            glass.setColor({0.62f, 0.70f, 0.72f}, 1.0f);
            glass.box({mx, roofY + rise + 0.22f, 0.5f * (z0 + z1)}, {0.9f, 0.24f, 0.5f * (z1 - z0) - 3.0f}, false, 1.0f);

            // Bold Varnhaven harbor street-art mural on West/South gable wall!
            mural.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            mural.quadUV({x0 + 2.0f, WHARF_Y + 0.4f, z1 + 0.05f}, {x1 - 2.0f, WHARF_Y + 0.4f, z1 + 0.05f},
                         {x1 - 2.0f, roofY - 0.6f,   z1 + 0.05f}, {x0 + 2.0f, roofY - 0.6f,   z1 + 0.05f},
                         {0, 0, 1}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
        };
        addShippingShed(132.0f, 158.0f, {0.72f, 0.76f, 0.80f}, MAT_GRAFFITI_4);
        addShippingShed(174.0f, 200.0f, {0.76f, 0.70f, 0.64f}, MAT_GRAFFITI_3);

        // Quay Alley Rail & Bank Transfer between the two warehouses (Z[160, 172])
        {
            auto& ch = B.getAt(353.0f, 166.0f, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            ch.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            Vec3 rA(352.6f, WHARF_Y + 1.40f, 161.5f);
            Vec3 rB(352.6f, WHARF_Y + 1.40f, 170.5f);
            ch.tubeRail(rA, rB, 0.042f, WHARF_Y, WHARF_Y, 1, 10, true, true);
            ctx.addEdge({rA + Vec3(0, 0.015f, 0), rB + Vec3(0, 0.015f, 0), {0, 1, 0}, EDGE_RAIL, -1, -1});
        }

        // East Quay Skate Plaza (X[330, 347], Z[136, 194]): Launch Kicker + Spine + Coping Manny Pad + WHARF QUAY LAUNCH!
        {
            // Concrete A-Frame Quay Spine (X[333, 345], Z[144, 154])
            addLinearRamp(ctx, 333.0f, 144.0f, 345.0f, 148.5f, WHARF_Y, WHARF_Y + 1.45f, false,
                          MAT_CONCRETE_PLAZA, {0.95f, 0.94f, 0.91f}, SURF_CONCRETE, WHARF_Y, false, false, true);
            addLinearRamp(ctx, 333.0f, 149.5f, 345.0f, 154.0f, WHARF_Y + 1.45f, WHARF_Y, false,
                          MAT_CONCRETE_PLAZA, {0.95f, 0.94f, 0.91f}, SURF_CONCRETE, WHARF_Y, false, false, true);
            ctx.addCopingLedge(333.0f, 148.5f, 345.0f, 149.5f, WHARF_Y, WHARF_Y + 1.45f,
                               MAT_CONCRETE_PLAZA, true, EDGE_COPING);

            // GapZone #6 (D8): WHARF QUAY LAUNCH (1050 pts)
            ctx.addGap({{332.5f, WHARF_Y + 1.4f, 147.0f}, {345.5f, WHARF_Y + 9.0f, 151.0f},
                        "WHARF QUAY LAUNCH", 1050});

            // Stepped Waxed Harbor Manual Pad & Flatbar Combo (Z[174, 192])
            ctx.addCopingLedge(335.0f, 175.0f, 342.0f, 183.0f, WHARF_Y, WHARF_Y + 0.44f,
                               MAT_MARBLE_PLAZA, true, EDGE_LEDGE);
            ctx.addCopingLedge(336.5f, 177.0f, 340.5f, 181.0f, WHARF_Y + 0.44f, WHARF_Y + 0.92f,
                               MAT_CURB_YELLOW, true, EDGE_LEDGE);
            auto& ch = B.getAt(338.5f, 188.0f, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            ch.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            ch.tubeRail({334.0f, WHARF_Y + 0.52f, 188.5f}, {344.0f, WHARF_Y + 0.52f, 188.5f},
                        0.042f, WHARF_Y, WHARF_Y, 1, 10, true, true);
            ctx.addEdge({{334.0f, WHARF_Y + 0.535f, 188.5f}, {344.0f, WHARF_Y + 0.535f, 188.5f},
                         {0, 1, 0}, EDGE_RAIL, -1, -1});
        }

        // Parked Port Semi-Trucks, Utility Vehicles, Pole Jams, Jersey Barriers & Street Props!
        addPortCargoTruck(ctx, {346.0f, WHARF_Y, 108.0f}, 0.0f, {0.16f, 0.44f, 0.72f}); // Harbor Blue Semi
        addPortCargoTruck(ctx, {368.0f, WHARF_Y, 212.0f}, PI,   {0.86f, 0.30f, 0.16f}); // Maritime Rust Semi
        world_props::addParkedCar(ctx, {236.0f, WHARF_Y,  70.0f}, 0.0f, {0.94f, 0.82f, 0.20f}); // Port Safety Cruiser
        world_props::addParkedCar(ctx, {332.0f, WHARF_Y, 100.5f}, PI,   {0.92f, 0.92f, 0.90f}); // Customs Inspector Van
        world_props::addParkedCar(ctx, {206.0f, WHARF_Y, 118.0f}, PI * 0.5f, {0.18f, 0.56f, 0.64f});

        world_props::addPoleJam(ctx, {212.0f, WHARF_Y, 104.0f}, 0.10f, 1.05f);
        world_props::addPoleJam(ctx, {332.0f, WHARF_Y, 134.0f}, 1.50f, 1.05f);
        world_props::addPoleJam(ctx, {274.0f, WHARF_Y, 214.0f}, 0.00f, 1.02f);

        world_props::addJerseyBarrier(B, W, -1, {244.0f, WHARF_Y, 106.0f}, 0.0f, 3.4f, 0);
        world_props::addJerseyBarrier(B, W, -1, {248.5f, WHARF_Y, 106.0f}, 0.0f, 3.4f, 1);
        world_props::addJerseyBarrier(B, W, -1, {336.0f, WHARF_Y, 120.0f}, 0.2f, 3.4f, 2);
        world_props::addDumpster(B, W, -1, {352.5f, WHARF_Y, 126.5f}, 0.0f);
        world_props::addDumpster(B, W, -1, {352.5f, WHARF_Y, 206.0f}, 0.0f);
        world_props::addElectricalBox(ctx, {234.0f, WHARF_Y, 102.0f}, 0.0f);
        world_props::addElectricalBox(ctx, {326.5f, WHARF_Y, 118.0f}, PI * 0.5f);
        world_props::addTrashBin(ctx, {202.0f, WHARF_Y,  76.5f}, 0.0f);
        world_props::addTrashBin(ctx, {214.0f, WHARF_Y,  97.5f}, 0.0f);
        world_props::addTrashBin(ctx, {348.0f, WHARF_Y, 166.0f}, 0.0f);
        world_props::addSkateBench(B, W, -1, {205.0f, WHARF_Y, 102.0f}, 0.0f, 2.8f, true);
        world_props::addSkateBench(B, W, -1, {376.0f, WHARF_Y, 120.0f}, PI * 0.5f, 2.8f, true);

        // Coastal palms framing the West Harbor entry plaza
        unsigned hSeed = 8001;
        for (float pz : {66.0f, 74.0f, 99.0f, 108.0f}) {
            world_props::addPalmTree(B, -1, {200.5f, WHARF_Y, pz}, 9.2f + randf(hSeed) * 2.4f, 0.35f, 1.1f, hSeed);
        }
    }

    // ------------------------------------------------------------------------
    // 8E. SECRET FLOATING STEEL BARGE RAMP (X[302, 354], Z[234, 258], y=+0.60m!)
    //     Anchored across an open 10m Pacific Ocean Water Channel Z[224, 234]!
    // ------------------------------------------------------------------------
    {
        constexpr float BARGE_Y = 0.60f;
        const float bX0 = 302.0f, bX1 = 354.0f;
        const float bZ0 = 234.0f, bZ1 = 258.0f;

        // 1) South Quay Water-Channel Launch Kicker (X[312, 324], Z[214, 224], y=0.55 -> 3.15m pointing South!)
        {
            MeshBuilder sk, yl;
            sk.setColor({0.97f, 0.94f, 0.88f}, 1.0f);
            sk.setUVScale(0.32f);
            sk.quarterPipe({318.0f, WHARF_Y, 214.0f}, {0.0f, 0.0f, 1.0f},
                           12.0f, 10.0f, 2.60f, 18, 0.72f, 0.0f, true, true);
            yl.setColor({1.0f, 0.90f, 0.22f}, 1.0f);
            yl.boxMinMax({312.0f, WHARF_Y + 2.52f, 223.72f}, {324.0f, WHARF_Y + 2.62f, 224.02f}, false, 0.96f);
            distributeMeshByCell(sk, B, MAT_SKATELITE, true, LOD_OBSTACLE);
            distributeMeshByCell(yl, B, MAT_CURB_YELLOW, true, LOD_OBSTACLE);
            ctx.addHF(312.0f, 214.0f, 324.0f, 224.0f, HF_QP_POS_Z, WHARF_Y, 2.60f, 0.72f, SURF_WOOD, true);
            ctx.addSolid({{312.0f, WHARF_Y, 220.6f}, {324.0f, WHARF_Y + 1.20f, 224.0f}, SURF_WOOD});
        }

        // 2) South Quay Return Catch Landing Bank (X[332, 344], Z[214, 224], y=2.65 -> 0.55m!)
        addLinearRamp(ctx, 332.0f, 214.0f, 344.0f, 224.0f, WHARF_Y, WHARF_Y + 2.10f, false,
                      MAT_SKATELITE, {0.95f, 0.92f, 0.86f}, SURF_WOOD, WHARF_Y, false, false, true);

        // 3) Floating Steel Barge Hull Pontoon sitting directly in turquoise ocean water!
        {
            addChunkedDeckSlab(ctx, bX0, bZ0, bX1, bZ1, -1.75f, BARGE_Y,
                               MAT_METAL_STEEL, {0.34f, 0.38f, 0.42f}, 0.22f, SURF_METAL, true, 28.0f);
            // Weathered rust-red pontoon freeboard coaming skirt + heavy black rubber tire fenders
            int bCell = spatialCell(328.0f, 246.0f);
            auto& red = B.get(bCell, MAT_CORRUGATED_METAL, true, LOD_MACRO);
            auto& rub = B.get(bCell, MAT_ASPHALT, true, LOD_DETAIL);
            auto& ch  = B.get(bCell, MAT_METAL_CHROME, true, LOD_DETAIL);
            red.setColor({0.64f, 0.24f, 0.18f}, 1.0f);
            red.setUVScale(0.32f);
            red.boxMinMax({bX0 - 0.12f, -1.65f, bZ0 - 0.12f}, {bX1 + 0.12f, 0.18f, bZ1 + 0.12f}, false, 0.72f);

            rub.setColor({0.14f, 0.15f, 0.16f}, 1.0f);
            for (float rx = bX0 + 4.0f; rx <= bX1 - 4.0f; rx += 8.0f) {
                rub.cylinder({rx, -0.35f, bZ0 - 0.26f}, {rx, BARGE_Y - 0.05f, bZ0 - 0.26f}, 0.25f, 8, true);
                rub.cylinder({rx, -0.35f, bZ1 + 0.26f}, {rx, BARGE_Y - 0.05f, bZ1 + 0.26f}, 0.25f, 8, true);
            }
            // Angled heavy steel mooring anchor chains plunging into the ocean at all 4 barge corners!
            ch.setColor({0.58f, 0.60f, 0.64f}, 1.0f);
            ch.cylinder({bX0 + 0.5f, BARGE_Y, bZ0 + 0.5f}, {bX0 - 4.5f, -2.2f, bZ0 - 3.5f}, 0.065f, 6, false);
            ch.cylinder({bX1 - 0.5f, BARGE_Y, bZ0 + 0.5f}, {bX1 + 4.5f, -2.2f, bZ0 - 3.5f}, 0.065f, 6, false);
            ch.cylinder({bX0 + 0.5f, BARGE_Y, bZ1 - 0.5f}, {bX0 - 4.5f, -2.2f, bZ1 + 3.5f}, 0.065f, 6, false);
            ch.cylinder({bX1 - 0.5f, BARGE_Y, bZ1 - 0.5f}, {bX1 + 4.5f, -2.2f, bZ1 + 3.5f}, 0.065f, 6, false);

            // Warm maritime navigation beacon lanterns at the 4 corners of the Floating Barge!
            addCoastalLanternPost(B, {bX0 + 0.8f, BARGE_Y, bZ0 + 0.8f}, 1.85f, {1.0f, 0.72f, 0.32f});
            addCoastalLanternPost(B, {bX1 - 0.8f, BARGE_Y, bZ0 + 0.8f}, 1.85f, {1.0f, 0.72f, 0.32f});
            addCoastalLanternPost(B, {bX0 + 0.8f, BARGE_Y, bZ1 - 0.8f}, 1.85f, {1.0f, 0.72f, 0.32f});
            addCoastalLanternPost(B, {bX1 - 0.8f, BARGE_Y, bZ1 - 0.8f}, 1.85f, {1.0f, 0.72f, 0.32f});
        }

        // Barge Receiving Landing Bank (X[312, 324], Z[234, 243.5], y = 2.65 -> 0.60m!)
        addLinearRamp(ctx, 312.0f, 234.0f, 324.0f, 243.5f, BARGE_Y + 2.05f, BARGE_Y, false,
                      MAT_SKATELITE, {0.95f, 0.92f, 0.86f}, SURF_WOOD, BARGE_Y, false, false, true);

        // Barge Return Water-Channel Launch Kicker (X[332, 344], Z[234, 244], y = 0.60 -> 3.30m pointing North!)
        {
            MeshBuilder sk, yl;
            sk.setColor({0.97f, 0.94f, 0.88f}, 1.0f);
            sk.setUVScale(0.32f);
            sk.quarterPipe({338.0f, BARGE_Y, 244.0f}, {0.0f, 0.0f, -1.0f},
                           12.0f, 10.0f, 2.70f, 18, 0.72f, 0.0f, true, true);
            yl.setColor({1.0f, 0.90f, 0.22f}, 1.0f);
            yl.boxMinMax({332.0f, BARGE_Y + 2.62f, 233.98f}, {344.0f, BARGE_Y + 2.72f, 234.28f}, false, 0.96f);
            distributeMeshByCell(sk, B, MAT_SKATELITE, true, LOD_OBSTACLE);
            distributeMeshByCell(yl, B, MAT_CURB_YELLOW, true, LOD_OBSTACLE);
            ctx.addHF(332.0f, 234.0f, 344.0f, 244.0f, HF_QP_NEG_Z, BARGE_Y, 2.70f, 0.72f, SURF_WOOD, true);
            ctx.addSolid({{332.0f, BARGE_Y, 234.0f}, {344.0f, BARGE_Y + 1.25f, 237.4f}, SURF_WOOD});
        }

        // Barge South Turnaround Quarterpipe (X[308, 348], Z[251.5, 257.5], H = 2.25m, welded coping!)
        {
            const float qx0 = 308.0f, qx1 = 348.0f, qzFoot = 251.5f, qzLip = 255.2f, qzBack = 257.6f;
            const float qH = 2.25f, qK = 0.955f;
            MeshBuilder sk, ch;
            sk.setColor({0.96f, 0.93f, 0.88f}, 1.0f);
            sk.setUVScale(0.32f);
            sk.quarterPipe({328.0f, BARGE_Y, qzFoot}, {0.0f, 0.0f, 1.0f},
                           qx1 - qx0, qzLip - qzFoot, qH, 18, qK, qzBack - qzLip, true, true);
            ch.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            ch.cylinder({qx0, BARGE_Y + qH + 0.04f, qzLip}, {qx1, BARGE_Y + qH + 0.04f, qzLip}, 0.048f, 10, true);
            distributeMeshByCell(sk, B, MAT_SKATELITE, true, LOD_OBSTACLE);
            distributeMeshByCell(ch, B, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            ctx.addHF(qx0, qzFoot, qx1, qzLip, HF_QP_POS_Z, BARGE_Y, qH, qK, SURF_WOOD, true);
            ctx.addSolid({{qx0, BARGE_Y + qH - 0.30f, qzLip}, {qx1, BARGE_Y + qH, qzBack}, SURF_WOOD});
            ctx.addSolid({{qx0, BARGE_Y, qzLip + 0.32f}, {qx1, BARGE_Y + qH - 0.30f, qzBack}, SURF_WOOD});
            ctx.addEdge({{qx0, BARGE_Y + qH + 0.05f, qzLip}, {qx1, BARGE_Y + qH + 0.05f, qzLip},
                         {0.0f, 0.92f, -0.39f}, EDGE_COPING, -1, -1});
            ctx.addDeckRail({qx0 + 0.2f, BARGE_Y + qH, qzBack - 0.12f},
                            {qx1 - 0.2f, BARGE_Y + qH, qzBack - 0.12f}, 1.05f, true);
        }

        // Barge Perimeter Safety Coaming Curbs + Deck Ledge + Mooring Walk/Grind Catwalk (X[303, 305.8], Z[224, 234])!
        ctx.addCopingLedge(bX0, bZ0 + 0.2f, bX0 + 0.65f, bZ1 - 0.2f, BARGE_Y, BARGE_Y + 0.46f, MAT_METAL_STEEL, true, EDGE_LEDGE);
        ctx.addCopingLedge(bX1 - 0.65f, bZ0 + 0.2f, bX1, bZ1 - 0.2f, BARGE_Y, BARGE_Y + 0.46f, MAT_METAL_STEEL, true, EDGE_LEDGE);
        ctx.addCopingLedge(306.0f, 245.5f, 311.5f, 248.5f, BARGE_Y, BARGE_Y + 0.48f, MAT_CURB_YELLOW, true, EDGE_LEDGE);

        // Walkable/Grindable Steel Mooring Gangplank Catwalk spanning the West channel edge (so on-foot explorers can also walk across!)
        {
            auto& st = B.getAt(304.4f, 229.0f, MAT_METAL_STEEL, true, LOD_OBSTACLE);
            st.setColor({0.38f, 0.42f, 0.46f}, 1.0f);
            st.bevelBoxMinMax({303.0f, BARGE_Y - 0.22f, 223.8f}, {305.8f, BARGE_Y, 234.2f}, 0.02f, true, 0.80f);
            ctx.addSolid({{303.0f, BARGE_Y - 0.25f, 223.8f}, {305.8f, BARGE_Y, 234.2f}, SURF_METAL});
            ctx.addDeckRail({303.15f, BARGE_Y, 224.0f}, {303.15f, BARGE_Y, 234.0f}, 0.92f, true);
            ctx.addDeckRail({305.65f, BARGE_Y, 224.0f}, {305.65f, BARGE_Y, 234.0f}, 0.92f, true);
        }

        // GapZone #7 (D8): HARBOR BARGE WATER GAP (1600 pts!)
        ctx.addGap({{310.0f, BARGE_Y + 0.6f, 224.3f}, {346.0f, BARGE_Y + 15.0f, 233.7f},
                    "HARBOR BARGE WATER GAP", 1600});

        // Secret Spot #2 of D8: FLOATING HARBOR BARGE!
        ctx.addSecretSpot({348.5f, BARGE_Y + 0.72f, 246.5f},
                          "FLOATING HARBOR BARGE",
                          "Launch across the SE harbor water channel onto the moored steel barge",
                          7, 5000);
    }

    // ------------------------------------------------------------------------
    // 8F. EXACT 4 DISTRICT 8 FLOODLIGHTS
    // ------------------------------------------------------------------------
    addExactFloodlight(ctx, {212.0f, 12.8f, 114.0f}, WHARF_Y,  0.65f); // #1 West Container Terminal & Crane #1
    addExactFloodlight(ctx, {270.0f, 13.5f, 122.0f}, WHARF_Y,  1.25f); // #2 North Drydock Overlooking Ship Bow
    addExactFloodlight(ctx, {346.0f, 12.8f, 166.0f}, WHARF_Y, -2.80f); // #3 East Quay & Shipping Sheds
    addExactFloodlight(ctx, {328.0f, 12.4f, 221.0f}, WHARF_Y,  1.57f); // #4 SE Quay Illuminating Barge Water Gap
}

// ============================================================================
// DISTRICT 10: COASTAL ARCH BRIDGE & PELICAN SKATE ISLAND
//              X[-390, -190], Z[+80, +300]
// ============================================================================
void buildDistrict10PelicanIsland(WorldBuildContext& ctx) {
    ParkBatcher& B = ctx.batcher;
    World& W = ctx.world;

    // ------------------------------------------------------------------------
    // 10A. SCENIC 110m COASTAL ARCH CAUSEWAY BRIDGE OVER TURQUOISE PACIFIC
    //      West Waterfront (-188, 0.0, +96) -> Pelican Island (-276, +2.4, +162)
    // ------------------------------------------------------------------------
    {
        const Vec3 brStart(-188.0f, 0.0f, 96.0f);
        const Vec3 brFwd(-0.80f, 0.0f, 0.60f);   // unit SW vector (length 110.0m -> (-276, +162)!)
        const Vec3 brRight(-0.60f, 0.0f, -0.80f); // cross(brFwd, +Y) = (-dirZ, 0, dirX) -> NW side
        const float brSpan = 110.0f;
        const float brHalfRoad = 4.20f;
        const float brDeckSide = 0.90f; // raised stone sidewalk shoulder -> total width 10.2m!

        auto evalBridgeY = [&](float s) -> float {
            if (s <= 0.0f) return 0.0f;
            if (s >= brSpan) return 2.40f;
            float u = s / brSpan;
            float baseRise = 2.40f * (u * u * (3.0f - 2.0f * u));
            float archBell = 5.20f * std::sin(u * PI) * std::sin(u * PI);
            return baseRise + archBell;
        };

        // 1) Continuous 1:1 SplineRibbon roadway from s = -3.0m (flush West Waterfront apron)
        //    to s = +114.0m (flush Pelican Island NE Landing Plaza at y = +2.40m)!
        const int nSegs = 46;
        SplineRibbon brRib;
        brRib.surf = SURF_ASPHALT;
        brRib.alwaysOnRamp = true;
        brRib.isDitch = false;
        brRib.nodes.reserve(nSegs + 1);
        for (int i = 0; i <= nSegs; i++) {
            float s = lerpf(-3.0f, brSpan + 4.0f, i / (float)nSegs);
            SplineRibbonNode nd;
            nd.pos = brStart + brFwd * s;
            nd.pos.y = evalBridgeY(s);
            nd.halfWidth = brHalfRoad;
            nd.deckWidth = brDeckSide;
            brRib.nodes.push_back(nd);
        }

        // Visual smooth arched asphalt/stone roadway + side masonry fascia beam
        {
            MeshBuilder roadMb, skirtMb;
            roadMb.setColor({0.95f, 0.95f, 0.96f}, 1.0f);
            roadMb.setUVScale(0.11f);
            skirtMb.setColor({0.88f, 0.84f, 0.77f}, 1.0f);
            skirtMb.setUVScale(0.24f);
            roadMb.splineRibbonMesh(brRib.nodes, 4, false, -3.0f, 0.0f, nullptr, false);
            for (Vertex& q : roadMb.v) q.pos.y += 0.012f;   // lies on the aprons at both ends
            distributeMeshByCell(roadMb, B, MAT_ASPHALT, true, LOD_MACRO);

            // Solid bridge deck girder slab (0.95m thick sandstone deck beam underneath roadway!)
            const float halfTot = brHalfRoad + brDeckSide;
            for (int i = 0; i < nSegs; i++) {
                const Vec3& p0 = brRib.nodes[i].pos;
                const Vec3& p1 = brRib.nodes[i + 1].pos;
                for (float side : {-1.0f, 1.0f}) {
                    Vec3 t0 = p0 + brRight * (side * halfTot);
                    Vec3 t1 = p1 + brRight * (side * halfTot);
                    Vec3 b0 = t0 - Vec3(0, 0.95f, 0);
                    Vec3 b1 = t1 - Vec3(0, 0.95f, 0);
                    Vec3 outN = brRight * side;
                    skirtMb.quad(b0, b1, t1, t0, outN, -1.0f, 0.95f, 0.74f, 0.74f, 0.96f, 0.96f);
                }
                // Underside soffit
                Vec3 uL0 = p0 - brRight * halfTot - Vec3(0, 0.95f, 0);
                Vec3 uR0 = p0 + brRight * halfTot - Vec3(0, 0.95f, 0);
                Vec3 uR1 = p1 + brRight * halfTot - Vec3(0, 0.95f, 0);
                Vec3 uL1 = p1 - brRight * halfTot - Vec3(0, 0.95f, 0);
                skirtMb.quad(uL0, uR0, uR1, uL1, {0, -1, 0}, halfTot * 2.0f, -1.0f, 0.65f, 0.65f, 0.65f, 0.65f);
            }
            distributeMeshByCell(skirtMb, B, MAT_ARCH_CONCRETE, true, LOD_MACRO);
        }
        ctx.addRibbon(std::move(brRib));

        // 2) 5 Monumental Tapered Sandstone Ocean Piers + 4 Vaulted Stone Arch Spans!
        {
            const float pierS[5] = { 6.0f, 30.5f, 55.0f, 79.5f, 104.0f };
            MeshBuilder stone, rock;
            stone.setColor({0.90f, 0.85f, 0.76f}, 1.0f);
            stone.setUVScale(0.22f);
            rock.setColor({0.88f, 0.82f, 0.72f}, 1.0f);
            rock.setUVScale(0.18f);

            for (int p = 0; p < 5; p++) {
                float s = pierS[p];
                float yDeck = evalBridgeY(s);
                float yMinPier = std::min(yDeck, std::min(evalBridgeY(s - 2.35f), evalBridgeY(s + 2.35f)));
                Vec3 c = brStart + brFwd * s;
                // Wide ocean-bed masonry footing + tapered pier column strictly BELOW deck underside (<= yMinPier - 0.50m!)
                float footBot = -3.40f;
                float footTop = std::min(0.45f, yMinPier - 0.65f);
                if (footTop > footBot + 0.20f) {
                    float fMid = 0.5f * (footBot + footTop);
                    float fHalf = 0.5f * (footTop - footBot);
                    rock.orientedBox({c.x, fMid, c.z}, brFwd, {0, 1, 0}, brRight,
                                     {2.35f, fHalf, 5.85f}, false, 0.68f);
                }
                float colBot = footTop - 0.15f;
                float colTop = yMinPier - 0.50f;
                if (colTop > colBot + 0.10f) {
                    float cMid = 0.5f * (colBot + colTop);
                    float cHalf = 0.5f * (colTop - colBot);
                    stone.orientedBox({c.x, cMid, c.z}, brFwd, {0, 1, 0}, brRight,
                                      {1.55f, cHalf, 5.25f}, false, 0.76f);
                }

                // Warm coastal bridge lanterns perched atop both outer pier pilasters!
                for (float side : {-1.0f, 1.0f}) {
                    Vec3 pilTop = c + brRight * (side * 5.05f) + Vec3(0, yDeck + 0.52f, 0);
                    stone.orientedBox(pilTop - Vec3(0, 0.25f, 0), brFwd, {0, 1, 0}, brRight,
                                      {0.48f, 0.55f, 0.42f}, false, 0.86f);
                    addCoastalLanternPost(B, pilTop + Vec3(0, 0.28f, 0), 1.85f, {1.0f, 0.88f, 0.62f});
                }
            }

            // 4 Sweeping Vaulted Sandstone Arch Spans connecting consecutive piers (strictly <= yDeck - 0.55m!)
            const int archSegs = 10;
            for (int b = 0; b < 4; b++) {
                float sA = pierS[b] + 1.35f;
                float sB = pierS[b + 1] - 1.35f;
                for (int i = 0; i < archSegs; i++) {
                    float t0 = i / (float)archSegs, t1 = (i + 1) / (float)archSegs;
                    float s0 = lerpf(sA, sB, t0), s1 = lerpf(sA, sB, t1);
                    float yD0 = evalBridgeY(s0) - 0.55f;
                    float yD1 = evalBridgeY(s1) - 0.55f;
                    float yCrown0 = evalBridgeY(s0) - 1.15f;
                    float yCrown1 = evalBridgeY(s1) - 1.15f;
                    float ySpr0 = std::min(-0.65f, yCrown0 - 0.35f);
                    float ySpr1 = std::min(-0.65f, yCrown1 - 0.35f);
                    float yArch0 = lerpf(ySpr0, yCrown0, std::sin(t0 * PI));
                    float yArch1 = lerpf(ySpr1, yCrown1, std::sin(t1 * PI));
                    Vec3 c0 = brStart + brFwd * s0;
                    Vec3 c1 = brStart + brFwd * s1;
                    // Twin sculpted outer spandrel stone arch faces + underside barrel vault!
                    for (float side : {-1.0f, 1.0f}) {
                        Vec3 off = brRight * (side * 4.85f);
                        stone.quad({c0.x + off.x, yArch0, c0.z + off.z},
                                   {c1.x + off.x, yArch1, c1.z + off.z},
                                   {c1.x + off.x, yD1,    c1.z + off.z},
                                   {c0.x + off.x, yD0,    c0.z + off.z},
                                   brRight * side, -1.0f, -1.0f, 0.74f, 0.74f, 0.94f, 0.94f);
                    }
                    // Curved arch soffit vault spanning full bridge width
                    Vec3 vL0 = c0 - brRight * 4.85f + Vec3(0, yArch0, 0);
                    Vec3 vR0 = c0 + brRight * 4.85f + Vec3(0, yArch0, 0);
                    Vec3 vR1 = c1 + brRight * 4.85f + Vec3(0, yArch1, 0);
                    Vec3 vL1 = c1 - brRight * 4.85f + Vec3(0, yArch1, 0);
                    rock.quad(vL0, vR0, vR1, vL1, {0, -1, 0}, 9.7f, -1.0f, 0.68f, 0.68f, 0.68f, 0.68f);
                }
            }
            distributeMeshByCell(stone, B, MAT_ARCH_CONCRETE, true, LOD_MACRO);
            distributeMeshByCell(rock,  B, MAT_CLIFF_ROCK,    true, LOD_MACRO);
        }

        // 3) Grindable Stone Parapet Curbs + Continuous 110m Chained Chrome Parapet Rails (BOTH Sides!)
        {
            MeshBuilder curbMb, railMb;
            curbMb.setColor({0.94f, 0.90f, 0.82f}, 1.0f);
            curbMb.setUVScale(0.38f);
            railMb.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            railMb.setUVScale(1.0f);

            const int railSegs = 22; // 5m per chained segment -> 44 bridge parapet grind edges!
            for (float side : {-1.0f, 1.0f}) {
                std::vector<Vec3> railPts;
                railPts.reserve(railSegs + 1);
                for (int i = 0; i <= railSegs; i++) {
                    float s = lerpf(1.0f, brSpan - 1.0f, i / (float)railSegs);
                    float y = evalBridgeY(s);
                    Vec3 p = brStart + brFwd * s + brRight * (side * 4.72f);
                    railPts.push_back({p.x, y + 0.86f, p.z});
                }
                for (int i = 0; i < railSegs; i++) {
                    float s0 = lerpf(1.0f, brSpan - 1.0f, i / (float)railSegs);
                    float s1 = lerpf(1.0f, brSpan - 1.0f, (i + 1) / (float)railSegs);
                    float y0 = evalBridgeY(s0), y1 = evalBridgeY(s1);
                    Vec3 cMid = brStart + brFwd * (0.5f * (s0 + s1)) + brRight * (side * 4.82f);
                    curbMb.orientedBox({cMid.x, 0.5f * (y0 + y1) + 0.24f, cMid.z},
                                       brFwd, {0, 1, 0}, brRight,
                                       {0.5f * (s1 - s0) + 0.04f, 0.24f, 0.24f}, false, 0.78f);
                    railMb.tubeRail(railPts[i], railPts[i + 1], 0.040f, y0 + 0.45f, y1 + 0.45f,
                                    0, 8, (i == 0), true);
                }
                ctx.addEdgeChain(railPts, {0, 1, 0}, EDGE_RAIL, false);

                // Compact overlapping safety solid posts along outer parapet edge (lat = ±5.02m, clear of road!)
                for (float s = 1.5f; s <= brSpan - 1.5f; s += 1.05f) {
                    float y = evalBridgeY(s);
                    Vec3 p = brStart + brFwd * s + brRight * (side * 5.04f);
                    ctx.addSolid({{p.x - 0.30f, y - 0.1f, p.z - 0.30f},
                                  {p.x + 0.30f, y + 0.72f, p.z + 0.30f}, SURF_CONCRETE});
                }
            }
            distributeMeshByCell(curbMb, B, MAT_MARBLE_PLAZA, true, LOD_OBSTACLE);
            distributeMeshByCell(railMb, B, MAT_METAL_CHROME, true, LOD_OBSTACLE);
        }

        // 4) Bridge Arch Crown Side Kicker-to-Kicker Feature & COASTAL BRIDGE ARCH GAP (1300 pts!)
        //    Sits cleanly on the SE ocean-facing lane (lat in [-4.0, -1.8]), leaving 5.8m main lane open!
        {
            const float sMid = 55.0f;
            float yCrown = evalBridgeY(sMid);
            SplineRibbon kickRib;
            kickRib.surf = SURF_CONCRETE;
            kickRib.alwaysOnRamp = true;
            const float ks[5] = { 48.0f, 52.2f, 55.0f, 57.8f, 62.0f };
            const float kh[5] = {  0.0f,  0.92f, 0.95f, 0.92f, 0.0f };
            for (int i = 0; i < 5; i++) {
                SplineRibbonNode nd;
                nd.pos = brStart + brFwd * ks[i] + brRight * (-2.95f);
                nd.pos.y = evalBridgeY(ks[i]) + kh[i];
                nd.halfWidth = 1.15f;
                kickRib.nodes.push_back(nd);
            }
            MeshBuilder kMb;
            kMb.setColor({0.95f, 0.92f, 0.84f}, 1.0f);
            kMb.setUVScale(0.40f);
            kMb.splineRibbonMesh(kickRib.nodes, 2, true, yCrown - 0.6f, 0.0f, nullptr, true);
            distributeMeshByCell(kMb, B, MAT_MARBLE_PLAZA, true, LOD_OBSTACLE);
            ctx.addRibbon(std::move(kickRib));

            // Center Bridge Arch Keystone Grind Rail
            Vec3 rA = brStart + brFwd * 51.8f + brRight * (-2.95f) + Vec3(0, evalBridgeY(51.8f) + 1.24f, 0);
            Vec3 rB = brStart + brFwd * 58.2f + brRight * (-2.95f) + Vec3(0, evalBridgeY(58.2f) + 1.24f, 0);
            auto& ch = B.getAt(rA.x, rA.z, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            ch.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            ch.tubeRail(rA, rB, 0.042f, yCrown + 0.85f, yCrown + 0.85f, 0, 10, true, true);
            ctx.addEdge({rA + Vec3(0, 0.015f, 0), rB + Vec3(0, 0.015f, 0), {0, 1, 0}, EDGE_RAIL, -1, -1});

            // GapZone #1 (D10): COASTAL BRIDGE ARCH GAP (1300 pts)
            Vec3 gC = brStart + brFwd * sMid;
            ctx.addGap({{gC.x - 5.5f, yCrown + 0.8f, gC.z - 5.5f},
                        {gC.x + 5.5f, yCrown + 10.5f, gC.z + 5.5f},
                        "COASTAL BRIDGE ARCH GAP", 1300});
        }
    }

    // ------------------------------------------------------------------------
    // 10B. PELICAN ISLAND SCULPTED SANDSTONE LANDMASS, NE PLAZA & COVE PIER
    //      X[-382, -212], Z[+148, +294]
    // ------------------------------------------------------------------------
    {
        // Sculpted stratified California coastal sandstone sea-cliffs framing the entire island base!
        emitSandstoneCliffSkirt(B, {-358.0f, 0.0f, 192.0f}, 24.0f, 26.0f, -3.2f, 15.85f,
                                {0.96f, 0.89f, 0.78f}, {0.52f, 0.66f, 0.40f}, false, 1001, 22);
        emitSandstoneCliffSkirt(B, {-362.0f, 0.0f, 222.0f}, 22.0f, 22.0f, -3.2f,  9.50f,
                                {0.94f, 0.87f, 0.75f}, {0.56f, 0.68f, 0.42f}, true,  1002, 18);
        emitSandstoneCliffSkirt(B, {-310.0f, 0.0f, 174.0f}, 30.0f, 24.0f, -3.2f,  2.05f,
                                {0.95f, 0.88f, 0.77f}, {0.58f, 0.70f, 0.44f}, false, 1003, 18);
        emitSandstoneCliffSkirt(B, {-268.0f, 0.0f, 178.0f}, 30.0f, 24.0f, -3.2f,  2.05f,
                                {0.96f, 0.90f, 0.79f}, {0.58f, 0.70f, 0.44f}, false, 1004, 18);
        emitSandstoneCliffSkirt(B, {-306.0f, 0.0f, 224.0f}, 34.0f, 30.0f, -3.2f,  1.85f,
                                {0.93f, 0.86f, 0.75f}, {0.54f, 0.66f, 0.40f}, false, 1005, 20);
        emitSandstoneCliffSkirt(B, {-256.0f, 0.0f, 234.0f}, 24.0f, 26.0f, -3.2f,  4.80f,
                                {0.94f, 0.87f, 0.76f}, {0.56f, 0.68f, 0.42f}, true,  1006, 18);

        // NE Island Bridge Landing Plaza (X[-296, -244], Z[156, 196], y = +2.40m!)
        constexpr float PLAZA_Y = 2.40f;
        addChunkedDeckSlab(ctx, -296.0f, 156.0f, -244.0f, 196.0f, -2.2f, PLAZA_Y,
                           MAT_MARBLE_PLAZA, {0.97f, 0.94f, 0.88f}, 0.22f, SURF_CONCRETE, true, 28.0f);

        // Sandstone Plaza Welcome Ledges, Seawall Coping Curbs & Coastal Amenities
        // (Keep diagonal Bridge arrival X[-284,-258.5], Z=156 & Chute exit (-290,182) 100% open!)
        ctx.addCopingLedge(-295.5f, 156.0f, -284.0f, 157.0f, PLAZA_Y, PLAZA_Y + 0.50f, MAT_CLIFF_ROCK, true, EDGE_LEDGE);
        ctx.addCopingLedge(-258.5f, 156.0f, -244.5f, 157.0f, PLAZA_Y, PLAZA_Y + 0.50f, MAT_CLIFF_ROCK, true, EDGE_LEDGE);
        ctx.addCopingLedge(-245.0f, 157.0f, -244.0f, 176.2f, PLAZA_Y, PLAZA_Y + 0.50f, MAT_CLIFF_ROCK, true, EDGE_LEDGE);
        ctx.addCopingLedge(-245.0f, 187.8f, -244.0f, 196.0f, PLAZA_Y, PLAZA_Y + 0.50f, MAT_CLIFF_ROCK, true, EDGE_LEDGE);
        // Central NE Plaza Waxed Sandstone Ledge Box & Curved Chrome Rail!
        ctx.addCopingLedge(-269.0f, 172.0f, -261.0f, 175.0f, PLAZA_Y, PLAZA_Y + 0.48f, MAT_MARBLE_PLAZA, true, EDGE_LEDGE);
        {
            auto& ch = B.getAt(-262.0f, 184.0f, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            ch.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            Vec3 r0(-268.0f, PLAZA_Y + 0.52f, 183.0f);
            Vec3 r1(-262.0f, PLAZA_Y + 0.52f, 185.0f);
            Vec3 r2(-255.0f, PLAZA_Y + 0.52f, 183.5f);
            ch.tubeRail(r0, r1, 0.042f, PLAZA_Y, PLAZA_Y, 0, 10, true, false);
            ch.tubeRail(r1, r2, 0.042f, PLAZA_Y, PLAZA_Y, 0, 10, true, true);
            ctx.addEdgeChain({r0, r1, r2}, {0, 1, 0}, EDGE_RAIL, false);
        }

        // Coastal Plaza Benches, Café Umbrellas, Bike Rack, Trash Bins & Palms
        world_props::addSkateBench(B, W, -1, {-256.0f, PLAZA_Y, 162.0f}, 0.0f, 2.8f, true);
        world_props::addSkateBench(B, W, -1, {-252.0f, PLAZA_Y, 191.0f}, 0.0f, 2.8f, true);
        world_props::addCafeUmbrella(ctx, {-252.0f, PLAZA_Y, 165.0f},  0.30f, {0.16f, 0.64f, 0.78f});
        world_props::addCafeUmbrella(ctx, {-250.0f, PLAZA_Y, 171.0f}, -0.40f, {0.94f, 0.44f, 0.22f});
        world_props::addBikeRack(ctx, {-285.0f, PLAZA_Y, 160.5f}, 0.0f);
        world_props::addTrashBin(ctx, {-281.5f, PLAZA_Y, 160.5f}, 0.0f);
        world_props::addPoleJam(ctx,  {-274.0f, PLAZA_Y, 188.0f}, 0.15f, 1.05f);

        unsigned pSeed = 1010;
        for (const Vec2& pp : std::vector<Vec2>{
                {-292.0f, 160.0f}, {-258.0f, 159.0f}, {-247.5f, 160.0f}, {-247.5f, 193.0f}}) {
            world_props::addPalmTree(B, -1, {pp.x, PLAZA_Y, pp.y}, 9.5f + randf(pSeed) * 2.8f, 0.8f, 1.25f, pSeed);
        }

        // Smooth Broad Ramp descending South from NE Plaza (+2.40m) into Sunken Historic Fort (+2.00m)
        addLinearRamp(ctx, -296.0f, 194.0f, -276.0f, 198.0f, PLAZA_Y, 2.00f, false,
                      MAT_MARBLE_PLAZA, {0.96f, 0.93f, 0.87f}, SURF_CONCRETE, 1.60f, false, false, false);

        // ---- PELICAN COVE WOODEN PIER (X[-244, -214], Z[174, 190], y = +1.10m!) ----
        {
            constexpr float COVE_PIER_Y = 1.10f;
            // Smooth timber ramp descending East from NE Plaza (+2.40m) onto Pelican Cove Pier (+1.10m)!
            addLinearRamp(ctx, -244.5f, 176.5f, -236.5f, 187.5f, PLAZA_Y, COVE_PIER_Y, true,
                          MAT_PIER_WOOD, {0.98f, 0.95f, 0.90f}, SURF_WOOD, -1.6f, true, true, true);

            // Timber-Planked Pier Deck over turquoise water + heavy ocean pilings!
            addChunkedDeckSlab(ctx, -236.5f, 174.0f, -214.0f, 190.0f, COVE_PIER_Y - 0.30f, COVE_PIER_Y,
                               MAT_PIER_WOOD, {1.0f, 0.98f, 0.94f}, 0.40f, SURF_WOOD, true, 24.0f);
            {
                auto& bark = B.getAt(-225.0f, 182.0f, MAT_BARK, true, LOD_MACRO);
                bark.setColor({0.58f, 0.52f, 0.44f}, 1.0f);
                for (float px = -235.5f; px <= -214.5f; px += 5.2f) {
                    for (float pz : {174.5f, 179.5f, 184.5f, 189.5f}) {
                        bool edge = (pz < 175.0f || pz > 189.0f || px > -215.5f);
                        bark.cylinderTaper({px, -2.6f, pz}, {px, edge ? COVE_PIER_Y + 0.68f : COVE_PIER_Y - 0.30f, pz},
                                           0.22f, 0.19f, 6, false, true);
                    }
                }
            }
            // Grindable Pier-Edge Guardrails & Safety Curbs
            ctx.addCopingLedge(-236.5f, 174.0f, -214.0f, 174.45f, COVE_PIER_Y, COVE_PIER_Y + 0.42f, MAT_WOOD_SLAT, false, EDGE_LEDGE);
            ctx.addCopingLedge(-236.5f, 189.55f, -214.0f, 190.0f, COVE_PIER_Y, COVE_PIER_Y + 0.42f, MAT_WOOD_SLAT, false, EDGE_LEDGE);
            ctx.addDeckRail({-236.0f, COVE_PIER_Y, 174.35f}, {-214.5f, COVE_PIER_Y, 174.35f}, 0.85f, true);
            ctx.addDeckRail({-236.0f, COVE_PIER_Y, 189.65f}, {-214.5f, COVE_PIER_Y, 189.65f}, 0.85f, true);
            addCoastalLanternPost(B, {-231.0f, COVE_PIER_Y, 174.8f});
            addCoastalLanternPost(B, {-231.0f, COVE_PIER_Y, 189.2f});
            addCoastalLanternPost(B, {-220.0f, COVE_PIER_Y, 174.8f});
            addCoastalLanternPost(B, {-220.0f, COVE_PIER_Y, 189.2f});

            // Mid-Pier Kicker-to-Kicker Gap + Transfer Rail -> PELICAN COVE PIER JUMP (1050 pts)!
            addLinearRamp(ctx, -233.5f, 179.0f, -229.8f, 185.0f, COVE_PIER_Y, COVE_PIER_Y + 0.98f, true,
                          MAT_SKATELITE, {0.98f, 0.94f, 0.88f}, SURF_WOOD, COVE_PIER_Y, false, false, true);
            addLinearRamp(ctx, -226.4f, 179.0f, -222.7f, 185.0f, COVE_PIER_Y + 0.98f, COVE_PIER_Y, true,
                          MAT_SKATELITE, {0.98f, 0.94f, 0.88f}, SURF_WOOD, COVE_PIER_Y, false, false, true);
            {
                auto& ch = B.getAt(-228.1f, 182.0f, MAT_METAL_CHROME, true, LOD_OBSTACLE);
                ch.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
                Vec3 rA(-230.0f, COVE_PIER_Y + 1.12f, 182.0f);
                Vec3 rB(-226.2f, COVE_PIER_Y + 1.12f, 182.0f);
                ch.tubeRail(rA, rB, 0.042f, COVE_PIER_Y + 0.85f, COVE_PIER_Y + 0.85f, 0, 10, true, true);
                ctx.addEdge({rA + Vec3(0, 0.015f, 0), rB + Vec3(0, 0.015f, 0), {0, 1, 0}, EDGE_RAIL, -1, -1});
            }
            // GapZone #2 (D10): PELICAN COVE PIER JUMP (1050 pts)
            ctx.addGap({{-230.0f, COVE_PIER_Y + 0.9f, 178.5f}, {-226.2f, COVE_PIER_Y + 7.5f, 185.5f},
                        "PELICAN COVE PIER JUMP", 1050});

            // Ocean-End Wooden Pier Quarterpipe overlooking Varnhaven Bay (X[-219.2, -214.2], H = 1.95m!)
            {
                const float qH = 1.95f, qK = 0.95f, qxFoot = -219.2f, qxLip = -216.0f, qxBack = -214.2f;
                MeshBuilder sk, ch;
                sk.setColor({0.98f, 0.95f, 0.89f}, 1.0f);
                sk.setUVScale(0.35f);
                sk.quarterPipe({qxFoot, COVE_PIER_Y, 182.0f}, {1.0f, 0.0f, 0.0f},
                               14.2f, qxLip - qxFoot, qH, 16, qK, qxBack - qxLip, true, true);
                ch.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
                ch.cylinder({qxLip, COVE_PIER_Y + qH + 0.04f, 174.9f},
                            {qxLip, COVE_PIER_Y + qH + 0.04f, 189.1f}, 0.046f, 10, true);
                distributeMeshByCell(sk, B, MAT_SKATELITE, true, LOD_OBSTACLE);
                distributeMeshByCell(ch, B, MAT_METAL_CHROME, true, LOD_OBSTACLE);
                ctx.addHF(qxFoot, 174.9f, qxLip, 189.1f, HF_QP_POS_X, COVE_PIER_Y, qH, qK, SURF_WOOD, true);
                ctx.addSolid({{qxLip, COVE_PIER_Y + qH - 0.30f, 174.9f}, {qxBack, COVE_PIER_Y + qH, 189.1f}, SURF_WOOD});
                ctx.addSolid({{qxLip + 0.32f, COVE_PIER_Y, 174.9f}, {qxBack, COVE_PIER_Y + qH - 0.30f, 189.1f}, SURF_WOOD});
                ctx.addEdge({{qxLip, COVE_PIER_Y + qH + 0.05f, 174.9f},
                             {qxLip, COVE_PIER_Y + qH + 0.05f, 189.1f}, {-0.38f, 0.92f, 0.0f}, EDGE_COPING, -1, -1});
            }
        }
    }

    // ------------------------------------------------------------------------
    // 10C. SUNKEN HISTORIC STONE FORT SKATE PLAZA (X[-336, -276], Z[196, 248])
    //      Outer Fort Deck y = +2.00m, Sunken Inner Courtyard y = +1.10m!
    // ------------------------------------------------------------------------
    {
        constexpr float FORT_DECK_Y  = 2.00f;
        constexpr float FORT_ARENA_Y = 1.10f;
        constexpr float BASTION_Y    = 3.60f;
        constexpr float COLONNADE_Y  = 4.60f;

        // Outer Fort Perimeter Ring Slabs (y = +2.00m) cleanly surrounding Sunken Arena X[-324,-288], Z[206,238]!
        addChunkedDeckSlab(ctx, -334.0f, 196.0f, -278.0f, 206.0f, -2.0f, FORT_DECK_Y,
                           MAT_MARBLE_PLAZA, {0.95f, 0.91f, 0.83f}, 0.24f, SURF_CONCRETE, true, 30.0f);
        addChunkedDeckSlab(ctx, -334.0f, 238.0f, -278.0f, 248.0f, -2.0f, FORT_DECK_Y,
                           MAT_MARBLE_PLAZA, {0.95f, 0.91f, 0.83f}, 0.24f, SURF_CONCRETE, true, 30.0f);
        addChunkedDeckSlab(ctx, -334.0f, 206.0f, -324.0f, 238.0f, -2.0f, FORT_DECK_Y,
                           MAT_MARBLE_PLAZA, {0.95f, 0.91f, 0.83f}, 0.24f, SURF_CONCRETE, true, 30.0f);
        addChunkedDeckSlab(ctx, -288.0f, 206.0f, -278.0f, 238.0f, -2.0f, FORT_DECK_Y,
                           MAT_MARBLE_PLAZA, {0.95f, 0.91f, 0.83f}, 0.24f, SURF_CONCRETE, true, 30.0f);

        // Sunken Inner Stone Fort Courtyard Floor (X[-324, -288], Z[206, 238], y = +1.10m!)
        addChunkedDeckSlab(ctx, -324.0f, 206.0f, -288.0f, 238.0f, -1.8f, FORT_ARENA_Y,
                           MAT_CONCRETE_PLAZA, {0.94f, 0.90f, 0.82f}, 0.22f, SURF_CONCRETE, true, 36.0f);

        // Grindable Coping Perimeter around Sunken Arena Rim (leaving North stair & East roll-in open!)
        ctx.addEdge({{-324.0f, FORT_DECK_Y + 0.015f, 206.0f}, {-312.0f, FORT_DECK_Y + 0.015f, 206.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        ctx.addEdge({{-300.0f, FORT_DECK_Y + 0.015f, 206.0f}, {-288.0f, FORT_DECK_Y + 0.015f, 206.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        ctx.addEdge({{-324.0f, FORT_DECK_Y + 0.015f, 206.0f}, {-324.0f, FORT_DECK_Y + 0.015f, 238.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        ctx.addEdge({{-288.0f, FORT_DECK_Y + 0.015f, 206.0f}, {-288.0f, FORT_DECK_Y + 0.015f, 217.5f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        ctx.addEdge({{-288.0f, FORT_DECK_Y + 0.015f, 226.5f}, {-288.0f, FORT_DECK_Y + 0.015f, 238.0f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});

        // 1) Grand North Fort 4-Step Sandstone Staircase + Twin Hubba Ledges + Center Downrail (X[-312, -300], Z[206, 210])
        {
            addWalkableStairFlight(ctx, -310.8f, 206.0f, -301.2f, 209.6f, FORT_DECK_Y, FORT_ARENA_Y, false,
                                   5, MAT_MARBLE_PLAZA, {0.96f, 0.92f, 0.84f}, SURF_CONCRETE, false);
            // Center stair downrail
            auto& ch = B.getAt(-306.0f, 207.8f, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            ch.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            Vec3 rTop(-306.0f, FORT_DECK_Y  + 0.72f, 206.1f);
            Vec3 rBot(-306.0f, FORT_ARENA_Y + 0.72f, 209.6f);
            ch.tubeRail(rTop, rBot, 0.042f, FORT_DECK_Y, FORT_ARENA_Y, 1, 10, true, true);
            ctx.addEdge({rTop + Vec3(0, 0.015f, 0), rBot + Vec3(0, 0.015f, 0), {0, 1, 0}, EDGE_RAIL, -1, -1});

            // Flanking sloped sandstone Hubba Ledges (grindable!)
            for (float hx0 : {-312.0f, -301.2f}) {
                float hx1 = hx0 + 1.2f;
                addLinearRamp(ctx, hx0, 206.0f, hx1, 209.6f, FORT_DECK_Y + 0.56f, FORT_ARENA_Y + 0.56f, false,
                              MAT_CLIFF_ROCK, {0.95f, 0.89f, 0.78f}, SURF_CONCRETE, FORT_ARENA_Y, false, false, false);
                ctx.addEdge({{0.5f * (hx0 + hx1), FORT_DECK_Y + 0.58f, 206.0f},
                             {0.5f * (hx0 + hx1), FORT_ARENA_Y + 0.58f, 209.6f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
            }
        }

        // East Wide Roll-In Ramp descending smoothly into Sunken Fort Arena (X[-292.5, -288.0], Z[218, 226])
        addLinearRamp(ctx, -292.5f, 218.0f, -288.0f, 226.0f, FORT_ARENA_Y, FORT_DECK_Y, true,
                      MAT_MARBLE_PLAZA, {0.96f, 0.92f, 0.84f}, SURF_CONCRETE, FORT_ARENA_Y, false, false, false);

        // 2) Central 4-Sided Concave Sandstone Fort Pyramid / Volcano (`HF_VOLCANO`)!
        {
            const Vec3 pyrC(-306.0f, FORT_ARENA_Y, 222.0f);
            const float pW = 11.2f, pD = 11.2f, pH = 1.42f;
            auto& stone = B.getAt(pyrC.x, pyrC.z, MAT_MARBLE_PLAZA, true, LOD_OBSTACLE);
            stone.setColor({0.97f, 0.93f, 0.85f}, 1.0f);
            stone.setUVScale(0.32f);
            stone.volcano(pyrC, pW, pD, pH, 0.28f, 0.88f, false, 24, 10);
            ctx.addHF(pyrC.x - pW * 0.5f, pyrC.z - pD * 0.5f,
                      pyrC.x + pW * 0.5f, pyrC.z + pD * 0.5f,
                      HF_VOLCANO, FORT_ARENA_Y, pH, 0.88f, SURF_CONCRETE, true, 0.28f, 0.0f);
            // Crown pyramid top flat cap with grindable square stone coping ledge!
            ctx.addLedgeBoxEdges(pyrC.x - 1.56f, pyrC.z - 1.56f, pyrC.x + 1.56f, pyrC.z + 1.56f,
                                 FORT_ARENA_Y + pH + 0.015f, EDGE_LEDGE);
        }

        // 3) Twin Sweeping Curved Sandstone Step-Up Ledges flanking the Central Pyramid (West & East!)
        auto addCurvedStoneLedge = [&](float cx, float cz, float rIn, float rOut, float thA, float thB, float h) {
            const int segs = 4;
            int cell = spatialCell(cx, cz);
            auto& st = B.get(cell, MAT_CLIFF_ROCK, true, LOD_OBSTACLE);
            auto& ch = B.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            st.setColor({0.95f, 0.89f, 0.78f}, 1.0f);
            st.setUVScale(0.38f);
            ch.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            std::vector<Vec3> inPts, outPts;
            for (int i = 0; i <= segs; i++) {
                float th = lerpf(thA, thB, i / (float)segs);
                inPts.push_back({cx + std::cos(th) * rIn,  FORT_ARENA_Y + h + 0.015f, cz + std::sin(th) * rIn});
                outPts.push_back({cx + std::cos(th) * rOut, FORT_ARENA_Y + h + 0.015f, cz + std::sin(th) * rOut});
            }
            for (int i = 0; i < segs; i++) {
                float t0 = lerpf(thA, thB, i / (float)segs);
                float t1 = lerpf(thA, thB, (i + 1) / (float)segs);
                Vec2 p0(cx + std::cos(t0) * rIn,  cz + std::sin(t0) * rIn);
                Vec2 p1(cx + std::cos(t1) * rIn,  cz + std::sin(t1) * rIn);
                Vec2 p2(cx + std::cos(t1) * rOut, cz + std::sin(t1) * rOut);
                Vec2 p3(cx + std::cos(t0) * rOut, cz + std::sin(t0) * rOut);
                st.prism({p0, p1, p2, p3}, FORT_ARENA_Y, FORT_ARENA_Y + h, false);
                ch.cylinder(inPts[i], inPts[i + 1], 0.024f, 8, true);
                ch.cylinder(outPts[i], outPts[i + 1], 0.024f, 8, true);
                float tm = 0.5f * (t0 + t1), rm = 0.5f * (rIn + rOut);
                float mx = cx + std::cos(tm) * rm, mz = cz + std::sin(tm) * rm;
                ctx.addSolid({{mx - 0.72f, FORT_ARENA_Y, mz - 0.72f},
                              {mx + 0.72f, FORT_ARENA_Y + h, mz + 0.72f}, SURF_CONCRETE});
            }
            ctx.addEdgeChain(inPts,  {0, 1, 0}, EDGE_LEDGE, false);
            ctx.addEdgeChain(outPts, {0, 1, 0}, EDGE_LEDGE, false);
        };
        addCurvedStoneLedge(-306.0f, 222.0f, 9.2f, 10.6f, PI * 0.72f, PI * 1.28f, 0.52f); // West curved ledge
        addCurvedStoneLedge(-306.0f, 222.0f, 9.2f, 10.6f, -PI * 0.28f, PI * 0.28f, 0.52f); // East curved ledge

        // 4) South Sunken Fort Quarterpipe Wall (X[-320, -292], Z[234.6, 238.0], H = 1.65m!)
        {
            const float qH = 1.65f, qK = 0.945f;
            auto& conc = B.getAt(-306.0f, 236.5f, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
            auto& ch   = B.getAt(-306.0f, 238.0f, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            conc.setColor({0.95f, 0.91f, 0.83f}, 1.0f);
            conc.setUVScale(0.35f);
            conc.quarterPipe({-306.0f, FORT_ARENA_Y, 234.6f}, {0.0f, 0.0f, 1.0f},
                             28.0f, 3.4f, qH, 16, qK, 0.0f, true, false);
            ctx.addHF(-320.0f, 234.6f, -292.0f, 238.0f, HF_QP_POS_Z, FORT_ARENA_Y, qH, qK, SURF_CONCRETE, true);
            ch.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            ch.cylinder({-320.0f, FORT_ARENA_Y + qH + 0.04f, 238.0f},
                        {-292.0f, FORT_ARENA_Y + qH + 0.04f, 238.0f}, 0.046f, 10, true);
            ctx.addEdge({{-320.0f, FORT_ARENA_Y + qH + 0.05f, 238.0f},
                         {-292.0f, FORT_ARENA_Y + qH + 0.05f, 238.0f}, {0.0f, 0.92f, -0.39f}, EDGE_COPING, -1, -1});
        }

        // 5) 4 Corner Sandstone Bastion Ramparts (y = +3.60m), Cannon-Wall Parapets & Historic Cannons!
        {
            auto addBastionCorner = [&](float x0, float z0, float x1, float z1, float cannonYaw) {
                addChunkedDeckSlab(ctx, x0, z0, x1, z1, -1.8f, BASTION_Y,
                                   MAT_CLIFF_ROCK, {0.94f, 0.88f, 0.77f}, 0.24f, SURF_CONCRETE, true, 16.0f);
                // Grindable sandstone parapet wall ledges around outer bastion perimeter!
                ctx.addCopingLedge(x0, z0, x1, z0 + 0.75f, BASTION_Y, BASTION_Y + 0.65f, MAT_ARCH_CONCRETE, true, EDGE_LEDGE);
                ctx.addCopingLedge(x0, z1 - 0.75f, x1, z1, BASTION_Y, BASTION_Y + 0.65f, MAT_ARCH_CONCRETE, true, EDGE_LEDGE);
                addHistoricCannon(B, {0.5f * (x0 + x1), BASTION_Y, 0.5f * (z0 + z1)}, cannonYaw);
            };
            // NE, SE, SW Corner Bastions (NW corner houses the hollow arched SUNKEN FORT VAULT!)
            addBastionCorner(-284.0f, 196.0f, -275.0f, 205.0f, -0.45f);
            addBastionCorner(-284.0f, 239.0f, -275.0f, 248.0f,  0.65f);
            addBastionCorner(-336.0f, 239.0f, -327.0f, 248.0f,  2.35f);

            // NW Bastion Open Vault Chamber (X[-335, -325], Z[196, 206]) housing SECRET SPOT #1!
            // Open vaulted archway facing East & South so players walk/skate right inside the fort vault!
            {
                int vCell = spatialCell(-330.0f, 201.0f);
                auto& rock = B.get(vCell, MAT_CLIFF_ROCK, true, LOD_OBSTACLE);
                rock.setColor({0.92f, 0.86f, 0.75f}, 1.0f);
                rock.setUVScale(0.28f);
                // North & West thick bastion walls + vaulted stone roof slab (y = 4.6..5.2m, clear inside!)
                rock.bevelBoxMinMax({-335.0f, FORT_DECK_Y, 196.0f}, {-325.0f, 5.10f, 197.6f}, 0.06f, false, 0.74f);
                rock.bevelBoxMinMax({-335.0f, FORT_DECK_Y, 197.6f}, {-333.4f, 5.10f, 206.0f}, 0.06f, false, 0.74f);
                rock.bevelBoxMinMax({-335.0f, 4.55f,       196.0f}, {-325.0f, 5.15f, 206.0f}, 0.06f, true,  0.80f);
                // Corner pier supporting roof
                rock.bevelBoxMinMax({-326.6f, FORT_DECK_Y, 204.4f}, {-325.0f, 4.55f, 206.0f}, 0.04f, false, 0.76f);
                ctx.addSolid({{-335.0f, FORT_DECK_Y, 196.0f}, {-325.0f, 5.10f, 197.6f}, SURF_CONCRETE});
                ctx.addSolid({{-335.0f, FORT_DECK_Y, 197.6f}, {-333.4f, 5.10f, 206.0f}, SURF_CONCRETE});
                ctx.addSolid({{-335.0f, 4.55f,       196.0f}, {-325.0f, 5.15f, 206.0f}, SURF_CONCRETE});
                addCoastalLanternPost(B, {-332.4f, FORT_DECK_Y, 198.6f}, 1.65f, {1.0f, 0.84f, 0.48f});

                // Secret Spot #1 of D10: SUNKEN FORT VAULT!
                ctx.addSecretSpot({-329.5f, FORT_DECK_Y + 0.70f, 201.0f},
                                  "SUNKEN FORT VAULT",
                                  "Explore inside the arched NW sandstone bastion vault at Pelican Fort",
                                  9, 5000);
            }

            // Grindable East & South Cannon-Wall Curtain Parapets (y = 2.00 -> 2.75m, open 10m South beach portal X[-306.5,-295.5]!)
            ctx.addCopingLedge(-279.0f, 205.5f, -278.0f, 238.5f, FORT_DECK_Y, FORT_DECK_Y + 0.75f, MAT_ARCH_CONCRETE, true, EDGE_LEDGE);
            ctx.addCopingLedge(-326.5f, 247.0f, -306.5f, 248.0f, FORT_DECK_Y, FORT_DECK_Y + 0.75f, MAT_ARCH_CONCRETE, true, EDGE_LEDGE);
            ctx.addCopingLedge(-295.5f, 247.0f, -284.5f, 248.0f, FORT_DECK_Y, FORT_DECK_Y + 0.75f, MAT_ARCH_CONCRETE, true, EDGE_LEDGE);
            addHistoricCannon(B, {-280.6f, FORT_DECK_Y, 222.0f}, 0.0f);

            // Smooth Sandstone Ramp connecting NE Bastion (+3.60m) <-> East Fort Deck (+2.00m) + FORT BASTION TRANSFER!
            addLinearRamp(ctx, -284.0f, 205.0f, -279.2f, 213.0f, BASTION_Y, FORT_DECK_Y, false,
                          MAT_MARBLE_PLAZA, {0.95f, 0.90f, 0.81f}, SURF_CONCRETE, FORT_DECK_Y, false, false, true);
            addLinearRamp(ctx, -284.0f, 231.0f, -279.2f, 239.0f, FORT_DECK_Y, BASTION_Y, false,
                          MAT_MARBLE_PLAZA, {0.95f, 0.90f, 0.81f}, SURF_CONCRETE, FORT_DECK_Y, false, false, true);
            // GapZone #3 (D10): FORT BASTION TRANSFER (1150 pts)
            ctx.addGap({{-286.0f, FORT_DECK_Y + 1.2f, 211.0f}, {-277.0f, BASTION_Y + 7.0f, 233.0f},
                        "FORT BASTION TRANSFER", 1150});

            // 6) Arched Sandstone Colonnades along West Fort Gallery (X[-333.5, -326.0], Z[206, 238])
            //    5 vaulted stone arches topped with a walkable/skateable Colonnade Roof Deck (y = +4.60m!)
            {
                MeshBuilder col;
                col.setColor({0.95f, 0.90f, 0.80f}, 1.0f);
                col.setUVScale(0.30f);
                // 6 heavy colonnade stone piers spaced every 6.4m (5 clear 5.0m-wide arched bays!)
                for (int i = 0; i <= 5; i++) {
                    float pz = lerpf(206.5f, 237.5f, i / 5.0f);
                    col.bevelBoxMinMax({-333.5f, FORT_DECK_Y, pz - 0.65f}, {-332.1f, COLONNADE_Y - 0.40f, pz + 0.65f}, 0.04f, false, 0.74f);
                    col.bevelBoxMinMax({-327.4f, FORT_DECK_Y, pz - 0.65f}, {-326.0f, COLONNADE_Y - 0.40f, pz + 0.65f}, 0.04f, false, 0.74f);
                    ctx.addSolid({{-333.5f, FORT_DECK_Y, pz - 0.65f}, {-332.1f, COLONNADE_Y - 0.30f, pz + 0.65f}, SURF_CONCRETE});
                    ctx.addSolid({{-327.4f, FORT_DECK_Y, pz - 0.65f}, {-326.0f, COLONNADE_Y - 0.30f, pz + 0.65f}, SURF_CONCRETE});
                    // Curved arch spandrel lintels between consecutive piers
                    if (i < 5) {
                        float nz = lerpf(206.5f, 237.5f, (i + 1) / 5.0f);
                        float mz = 0.5f * (pz + nz);
                        col.bevelBox({-326.7f, COLONNADE_Y - 0.62f, mz}, {0.65f, 0.28f, 2.55f}, 0.04f, true, 0.84f);
                    }
                }
                // Walkable/Skateable Colonnade Roof Deck (y = 4.20..4.60m!)
                col.bevelBoxMinMax({-333.8f, COLONNADE_Y - 0.40f, 205.8f}, {-325.7f, COLONNADE_Y, 238.2f}, 0.05f, true, 0.86f);
                distributeMeshByCell(col, B, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);
                ctx.addSolid({{-333.8f, COLONNADE_Y - 0.42f, 205.8f}, {-325.7f, COLONNADE_Y, 238.2f}, SURF_CONCRETE});
                ctx.addLedgeBoxEdges(-333.8f, 205.8f, -325.7f, 238.2f, COLONNADE_Y + 0.015f, EDGE_LEDGE);

                // Walkable/Skateable Sandstone Steps climbing from SW Bastion (+3.60m) onto Colonnade Roof (+4.60m!)
                addWalkableStairFlight(ctx, -333.0f, 238.0f, -327.5f, 241.0f, COLONNADE_Y, BASTION_Y, false,
                                       5, MAT_MARBLE_PLAZA, {0.95f, 0.90f, 0.81f}, SURF_CONCRETE, true);
                // South-West Access Ramp from Fort Deck (+2.00m) up to SW Bastion (+3.60m)
                addLinearRamp(ctx, -327.0f, 239.2f, -319.0f, 246.0f, BASTION_Y, FORT_DECK_Y, true,
                              MAT_MARBLE_PLAZA, {0.95f, 0.90f, 0.81f}, SURF_CONCRETE, FORT_DECK_Y, false, false, true);
            }
        }
    }

    // ------------------------------------------------------------------------
    // 10D. WESTERN ROCKY HEADLAND (+16.0m), CLIMBABLE COASTAL LIGHTHOUSE (+33.8m)
    //      & SWEEPING BANKED HILLSIDE CONCRETE CHUTE (X[-380, -290], Z[166, 212])
    // ------------------------------------------------------------------------
    {
        constexpr float HEADLAND_Y = 16.0f;

        // 1) Headland Summit Plateau Deck (X[-374, -342], Z[176, 208], y = +16.0m!)
        //    Crowned with sandstone paving & lush coastal chaparral rim; supported by cliff skirts down to -3.2m!
        addChunkedDeckSlab(ctx, -374.0f, 176.0f, -342.0f, 208.0f, 14.5f, HEADLAND_Y,
                           MAT_MARBLE_PLAZA, {0.95f, 0.91f, 0.83f}, 0.24f, SURF_CONCRETE, true, 32.0f);
        // Solid headland rock core beneath summit plateau
        ctx.addSolid({{-374.0f, -2.0f, 176.0f}, {-342.0f, 14.6f, 208.0f}, SURF_CONCRETE});

        // Scenic Overlook Timber & Chrome Safety Rails around West & North cliff edges of Headland Summit
        // (Leaving East Hillside Chute entrance Z[185, 195] & South Cliffside Trail X[-358,-348] 100% open!)
        ctx.addDeckRail({-373.5f, HEADLAND_Y, 176.5f}, {-342.5f, HEADLAND_Y, 176.5f}, 1.05f, true);
        ctx.addDeckRail({-373.5f, HEADLAND_Y, 176.5f}, {-373.5f, HEADLAND_Y, 207.5f}, 1.05f, true);
        ctx.addDeckRail({-373.5f, HEADLAND_Y, 207.5f}, {-358.5f, HEADLAND_Y, 207.5f}, 1.05f, true);
        ctx.addDeckRail({-349.5f, HEADLAND_Y, 207.5f}, {-342.5f, HEADLAND_Y, 207.5f}, 1.05f, true);
        ctx.addSolid({{-374.0f, HEADLAND_Y, 176.0f}, {-342.0f, HEADLAND_Y + 0.55f, 176.8f}, SURF_CONCRETE});
        ctx.addSolid({{-374.0f, HEADLAND_Y, 176.0f}, {-373.2f, HEADLAND_Y + 0.55f, 208.0f}, SURF_CONCRETE});

        // 2) ICONIC CLIMBABLE SPIRAL-STAIR COASTAL LIGHTHOUSE (`addLighthouse`, height = 22.0m!)
        //    Base perched at (-361, +16.0, 192); lookout gallery rises to y = 16.0 + 22.0 - 4.2 = +33.8m!
        world_props::addLighthouse(ctx, {-361.0f, HEADLAND_Y, 192.0f}, 22.0f);

        // Secret Spot #2 of D10: PELICAN LIGHTHOUSE SUMMIT (right on the +33.8m Lookout Gallery!)
        ctx.addSecretSpot({-357.8f, HEADLAND_Y + 22.0f - 4.2f + 0.65f, 192.0f},
                          "PELICAN LIGHTHOUSE SUMMIT",
                          "Walk up the exterior lighthouse spiral stairs on foot [F] to the 360-deg gallery",
                          9, 5000);

        // Headland Summit Coastal Cypress Trees, Benches & Overlook Ledge
        addCoastalCypress(B, {-370.0f, HEADLAND_Y, 180.5f}, 1.15f, 0.35f, 1041);
        addCoastalCypress(B, {-369.5f, HEADLAND_Y, 203.0f}, 1.05f, 0.50f, 1042);
        addCoastalCypress(B, {-346.5f, HEADLAND_Y, 179.5f}, 1.10f, 0.25f, 1043);
        ctx.addCopingLedge(-353.0f, 178.0f, -346.0f, 180.2f, HEADLAND_Y, HEADLAND_Y + 0.46f, MAT_MARBLE_PLAZA, true, EDGE_LEDGE);
        world_props::addSkateBench(B, W, -1, {-348.0f, HEADLAND_Y, 202.0f}, 0.0f, 2.8f, true);

        // 3) SWEEPING BANKED HILLSIDE CONCRETE CHUTE: Headland Summit (+16.0m) -> NE Plaza (+2.40m)!
        {
            const Vec3 chCtrlPos[] = {
                {-344.5f, HEADLAND_Y, 190.0f}, // 0: Flush inside East rim of Headland Summit
                {-336.0f, 15.20f,     189.2f}, // 1: Dramatic drop-in lip crest (LIGHTHOUSE CLIFF DROP!)
                {-324.0f, 11.40f,     187.0f}, // 2: Fast banked mid-chute sweeping ENE
                {-311.0f,  7.10f,     184.5f}, // 3: Sweeping lower S-chute
                {-299.0f,  3.60f,     183.2f}, // 4: Smooth runout transition
                {-288.0f,  2.40f,     183.0f}  // 5: Flush merge onto NE Landing Plaza (+2.40m!)
            };
            std::vector<SplineRibbonNode> ctrl;
            for (int i = 0; i < 6; i++) {
                SplineRibbonNode nd;
                nd.pos        = chCtrlPos[i];
                nd.halfWidth  = 3.40f; // 6.8m wide concrete chute floor
                nd.bankRad    = (i == 2 || i == 3) ? -0.08f : 0.0f;
                nd.wallWidth  = (i >= 1 && i <= 4) ? 1.50f : 0.45f; // curved quarterpipe side berms!
                nd.wallHeight = (i >= 1 && i <= 4) ? 0.95f : 0.15f;
                nd.wallK      = 0.90f;
                nd.deckWidth  = 0.45f;
                ctrl.push_back(nd);
            }
            auto chuteNodes = sampleSplineRibbon(ctrl, 6);
            // Clamp start & end exact elevations for <1mm flush tie-in!
            chuteNodes.front().pos.y = HEADLAND_Y;
            chuteNodes.back().pos.y  = 2.40f;

            MeshBuilder chuteMb, skirtMb;
            chuteMb.setColor({0.95f, 0.93f, 0.89f}, 1.0f);
            chuteMb.setUVScale(0.28f);
            skirtMb.setColor({0.92f, 0.86f, 0.76f}, 1.0f);
            skirtMb.setUVScale(0.14f);
            chuteMb.splineRibbonMesh(chuteNodes, 6, true, -2.0f, 3.2f, &skirtMb, true);
            distributeMeshByCell(chuteMb, B, MAT_CONCRETE_BOWL, true, LOD_MACRO);
            distributeMeshByCell(skirtMb, B, MAT_CLIFF_ROCK,    true, LOD_MACRO);

            // Chained chrome coping rails along BOTH side-berm lips of the Hillside Chute!
            std::vector<Vec3> leftLip, rightLip;
            for (size_t i = 2; i + 2 < chuteNodes.size(); i += 3) {
                const auto& nd = chuteNodes[i];
                Vec3 dp = chuteNodes[std::min(chuteNodes.size() - 1, i + 1)].pos - chuteNodes[i - 1].pos;
                Vec3 dirH = Vec3(dp.x, 0.0f, dp.z).normalized();
                Vec3 rgtH(-dirH.z, 0.0f, dirH.x);
                float lat = nd.halfWidth + nd.wallWidth;
                leftLip.push_back(nd.pos  - rgtH * lat + Vec3(0, nd.wallHeight + 0.04f, 0));
                rightLip.push_back(nd.pos + rgtH * lat + Vec3(0, nd.wallHeight + 0.04f, 0));
            }
            ctx.addEdgeChain(leftLip,  {0, 1, 0}, EDGE_COPING, false);
            ctx.addEdgeChain(rightLip, {0, 1, 0}, EDGE_COPING, false);

            SplineRibbon chuteRib;
            chuteRib.nodes = std::move(chuteNodes);
            chuteRib.surf = SURF_CONCRETE;
            chuteRib.alwaysOnRamp = true;
            chuteRib.isDitch = true;
            ctx.addRibbon(std::move(chuteRib));

            // GapZone #4 (D10): LIGHTHOUSE CLIFF DROP (1500 pts!)
            ctx.addGap({{-342.0f, 13.5f, 185.0f}, {-331.0f, 22.5f, 194.0f},
                        "LIGHTHOUSE CLIFF DROP", 1500});
        }
    }

    // ------------------------------------------------------------------------
    // 10E. NATURAL SANDSTONE SEA-ARCH & SCENIC CLIFFSIDE TRAIL
    //      Lighthouse Summit South (-354, 16.0, 206) -> Sea-Arch (-344, 7.6, 246) -> Cove Beach (-300, 0.8, 270)
    // ------------------------------------------------------------------------
    {
        // 1) Continuous Scenic Cliffside Sandstone Trail (SplineRibbon!) descending over the Natural Sea-Arch!
        const Vec3 trCtrlPos[] = {
            {-354.0f, 16.00f, 206.0f}, // 0: Flush with South rim of Lighthouse Summit (+16.0m)
            {-354.5f, 15.96f, 209.5f}, // 1: Smooth crest rollout past Z=208 cliff lip (0 wall snag!)
            {-356.0f, 13.40f, 220.5f}, // 2: Western bluff cliffside switchback
            {-351.0f,  9.80f, 232.5f}, // 3: Sea-Arch North approach cliff ledge
            {-344.0f,  7.60f, 245.5f}, // 4: CROWN OF NATURAL SANDSTONE SEA-ARCH (+7.60m!)
            {-334.0f,  4.80f, 257.5f}, // 5: South Sea-Arch descent ramp
            {-320.0f,  2.00f, 266.5f}, // 6: Lower sandy cliff cove approach
            {-302.0f,  0.45f, 269.0f}, // 7: Flush merge into West Sea-Cave Plaza & Sandy Beach (0.43m)!
            {-292.0f,  0.40f, 267.5f}  // 8: Directly feeds into West Underground Sea-Cave Portal (+0.40m!)
        };
        std::vector<SplineRibbonNode> ctrl;
        for (int i = 0; i < 9; i++) {
            SplineRibbonNode nd;
            nd.pos       = trCtrlPos[i];
            nd.halfWidth = 2.75f; // 5.5m wide smooth coastal stone trail
            nd.deckWidth = 0.35f;
            ctrl.push_back(nd);
        }
        auto trailNodes = sampleSplineRibbon(ctrl, 5);
        trailNodes.front().pos.y = 16.00f;
        trailNodes.back().pos.y  =  0.40f;

        // Visual trail surface (weathered coastal sandstone/concrete) — NO skirt beneath the Sea-Arch span!
        {
            MeshBuilder surfMb, rockSkirt, railMb;
            surfMb.setColor({0.95f, 0.89f, 0.78f}, 1.0f);
            surfMb.setUVScale(0.28f);
            rockSkirt.setColor({0.91f, 0.84f, 0.72f}, 1.0f);
            rockSkirt.setUVScale(0.14f);
            railMb.setColor({0.78f, 0.68f, 0.56f}, 1.0f);

            surfMb.splineRibbonMesh(trailNodes, 2, false, -2.0f, 0.0f, nullptr, false);
            distributeMeshByCell(surfMb, B, MAT_MARBLE_PLAZA, true, LOD_MACRO);

            // Emit sculpted sandstone underside + cliff embankments everywhere EXCEPT under the open Sea-Arch chasm (Z[239, 252])!
            std::vector<Vec3> outerRailPts;
            for (size_t i = 0; i + 1 < trailNodes.size(); i++) {
                const Vec3& p0 = trailNodes[i].pos;
                const Vec3& p1 = trailNodes[i + 1].pos;
                Vec3 dp = p1 - p0;
                Vec3 dH = Vec3(dp.x, 0.0f, dp.z).normalized();
                Vec3 rH(-dH.z, 0.0f, dH.x);
                float hw = trailNodes[i].halfWidth + trailNodes[i].deckWidth;
                bool isSeaArchSpan = (p0.z >= 238.5f && p0.z <= 252.5f);

                // Thick sandstone bridge arch deck slab (1.25m thick over the chasm!)
                for (float side : {-1.0f, 1.0f}) {
                    Vec3 t0 = p0 + rH * (side * hw);
                    Vec3 t1 = p1 + rH * (side * hw);
                    float yBot0 = isSeaArchSpan ? (p0.y - 1.35f) : -2.2f;
                    float yBot1 = isSeaArchSpan ? (p1.y - 1.35f) : -2.2f;
                    float flare = isSeaArchSpan ? 0.0f : 2.2f;
                    Vec3 b0 = Vec3(t0.x, yBot0, t0.z) + rH * (side * flare);
                    Vec3 b1 = Vec3(t1.x, yBot1, t1.z) + rH * (side * flare);
                    Vec3 outN = ((t0 - b0).cross(b1 - b0));
                    if (outN.dot(rH * side) < 0.0f) outN = -outN;
                    outN = (outN.len2() > 1e-6f) ? outN.normalized() : (rH * side);
                    rockSkirt.quad(b0, b1, t1, t0, outN, -1.0f, -1.0f, 0.70f, 0.70f, 0.95f, 0.95f);
                }
                if (isSeaArchSpan) {
                    // Natural sandstone underside arch soffit ceiling!
                    Vec3 uL0 = p0 - rH * hw - Vec3(0, 1.35f, 0);
                    Vec3 uR0 = p0 + rH * hw - Vec3(0, 1.35f, 0);
                    Vec3 uR1 = p1 + rH * hw - Vec3(0, 1.35f, 0);
                    Vec3 uL1 = p1 - rH * hw - Vec3(0, 1.35f, 0);
                    rockSkirt.quad(uL0, uR0, uR1, uL1, {0, -1, 0}, hw * 2.0f, -1.0f, 0.65f, 0.65f, 0.65f, 0.65f);
                }
                // Grindable outer cliffside timber/steel trail rail along ocean side (+rH = West cliff drop!)
                if (i % 2 == 0) {
                    outerRailPts.push_back(p0 + rH * (hw - 0.16f) + Vec3(0, 0.82f, 0));
                }
            }
            for (size_t i = 0; i + 1 < outerRailPts.size(); i++) {
                railMb.tubeRail(outerRailPts[i], outerRailPts[i + 1], 0.044f,
                                outerRailPts[i].y - 0.82f, outerRailPts[i + 1].y - 0.82f, 0, 8, (i == 0), true);
            }
            ctx.addEdgeChain(outerRailPts, {0, 1, 0}, EDGE_RAIL, false);

            // Dramatic Sculpted Natural Sandstone Sea-Arch Buttress Pillars framing the 12m ocean chasm!
            // North Pillar at (-349, Z=236) & South Pillar at (-338, Z=255) leaving Z[240, 251] wide open beneath!
            emitSandstoneCliffSkirt(B, {-350.0f, 0.0f, 235.5f}, 6.2f, 5.2f, -2.5f, 9.0f,
                                    {0.94f, 0.86f, 0.74f}, {0.56f, 0.68f, 0.42f}, false, 1051, 14);
            emitSandstoneCliffSkirt(B, {-337.5f, 0.0f, 255.0f}, 6.2f, 5.2f, -2.5f, 5.4f,
                                    {0.94f, 0.86f, 0.74f}, {0.56f, 0.68f, 0.42f}, false, 1052, 14);

            distributeMeshByCell(rockSkirt, B, MAT_CLIFF_ROCK, true, LOD_MACRO);
            distributeMeshByCell(railMb,    B, MAT_WOOD_SLAT,  true, LOD_OBSTACLE);

            // GapZone #5 (D10): SEA-ARCH CANYON GAP (1350 pts!) right over the iconic sandstone arch crown!
            ctx.addGap({{-349.5f, 7.2f, 240.0f}, {-338.5f, 16.5f, 251.0f},
                        "SEA-ARCH CANYON GAP", 1350});
        }

        SplineRibbon trailRib;
        trailRib.nodes = std::move(trailNodes);
        trailRib.surf = SURF_CONCRETE;
        trailRib.alwaysOnRamp = true;
        ctx.addRibbon(std::move(trailRib));
    }

    // ------------------------------------------------------------------------
    // 10F. SOUTHERN SANDY COVE BEACH & UNDERGROUND SEA-CAVE MINI-RAMP
    //      Beach X[-346, -242], Z[256, 292]; Sea-Cave Cavern X[-292, -256], Z[253, 279]!
    // ------------------------------------------------------------------------
    {
        constexpr float CAVE_Y = 0.40f;

        // 1) Golden Sandy Cove Beach sloping gently into Pacific Surf (-0.65m)!
        {
            MeshBuilder sand;
            sand.setColor({1.0f, 0.97f, 0.90f}, 1.0f);
            const float uvS = 0.085f;
            const float x0 = -346.0f, x1 = -242.0f;
            const float zs[5] = { 256.0f, 268.0f, 279.0f, 286.0f, 296.0f };
            const float ys[5] = {  0.55f,  0.42f,  0.34f, -0.35f, -1.45f };
            const int nx = 18;
            for (int j = 0; j < 5; j++) {
                float dz = (j == 0) ? (zs[1] - zs[0]) : (j == 4 ? (zs[4] - zs[3]) : (zs[j + 1] - zs[j - 1]));
                float dy = (j == 0) ? (ys[1] - ys[0]) : (j == 4 ? (ys[4] - ys[3]) : (ys[j + 1] - ys[j - 1]));
                Vec3 n = Vec3(0.0f, 1.0f, -(dy / std::max(dz, 0.1f))).normalized();
                for (int i = 0; i <= nx; i++) {
                    float x = lerpf(x0, x1, i / (float)nx);
                    float dune = (j == 1) ? (0.04f * std::sin(x * 0.11f)) : 0.0f;
                    sand.vert({x, ys[j] + dune, zs[j]}, n, x * uvS, zs[j] * uvS, j >= 3 ? 0.84f : 1.0f);
                }
            }
            for (int j = 0; j < 4; j++) {
                for (int i = 0; i < nx; i++) {
                    unsigned a0 = j * (nx + 1) + i;
                    unsigned a1 = a0 + 1;
                    unsigned b0 = a0 + (nx + 1);
                    unsigned b1 = b0 + 1;
                    sand.triFacing(a0, b0, b1, {0, 1, 0});
                    sand.triFacing(a0, b1, a1, {0, 1, 0});
                }
            }
            distributeMeshByCell(sand, B, MAT_SAND_BEACH, false, LOD_MACRO);

            // Rideable sandy beach heightfields (avoiding Sea-Cave solid concrete floor X[-292,-256], Z[253,279])
            ctx.addHF(-346.0f, 256.0f, -292.0f, 279.0f, HF_LINEAR_Z, 0.55f,  0.34f, 0.0f, SURF_GRASS, false);
            ctx.addHF(-346.0f, 279.0f, -242.0f, 286.0f, HF_LINEAR_Z, 0.34f, -0.35f, 0.0f, SURF_GRASS, false);
            ctx.addHF(-346.0f, 286.0f, -242.0f, 289.0f, HF_LINEAR_Z, -0.35f, -0.68f, 0.0f, SURF_GRASS, false);
            ctx.addHF(-256.0f, 256.0f, -242.0f, 279.0f, HF_LINEAR_Z, 0.55f,  0.34f, 0.0f, SURF_GRASS, false);

            // Broad Coastal Boardwalk Ramp connecting South Fort Deck (+2.00m) down to Sandy Beach Cove (+0.54m)
            // positioned cleanly at X[-306,-296] west of the Sea-Cave wall for a 100% continuous 360-deg island loop!
            addLinearRamp(ctx, -306.0f, 247.8f, -296.0f, 257.5f, 2.00f, 0.54f, false,
                          MAT_PIER_WOOD, {0.98f, 0.95f, 0.90f}, SURF_WOOD, 0.30f, true, true, false);

            // Leaning Coastal Palms, Driftwood Grind Logs & Beach Umbrellas along Pelican Cove Beach!
            unsigned cSeed = 1077;
            for (const Vec2& cp : std::vector<Vec2>{
                    {-332.0f, 274.0f}, {-314.0f, 278.0f}, {-299.0f, 280.0f}, {-250.0f, 276.0f}}) {
                world_props::addPalmTree(B, -1, {cp.x, 0.36f, cp.y}, 8.8f + randf(cSeed) * 2.8f, 1.5f, 1.35f, cSeed);
            }
            world_props::addCafeUmbrella(ctx, {-322.0f, 0.38f, 276.0f},  0.4f, {0.94f, 0.38f, 0.24f});
            world_props::addCafeUmbrella(ctx, {-306.0f, 0.36f, 279.0f}, -0.3f, {0.16f, 0.66f, 0.78f});

            // 2 Weathered Coastal Driftwood Grind Logs on dry cove sand!
            auto addDriftwoodRail = [&](const Vec3& a, const Vec3& b) {
                auto& bark = B.getAt(0.5f * (a.x + b.x), 0.5f * (a.z + b.z), MAT_BARK, true, LOD_OBSTACLE);
                bark.setColor({0.78f, 0.72f, 0.64f}, 1.0f);
                bark.cylinderTaper(a, b, 0.22f, 0.17f, 8, true, true);
                ctx.addEdge({a + Vec3(0, 0.22f, 0), b + Vec3(0, 0.20f, 0), {0, 1, 0}, EDGE_RAIL, -1, -1});
            };
            addDriftwoodRail({-326.0f, 0.50f, 272.0f}, {-318.0f, 0.48f, 275.0f});
            addDriftwoodRail({-312.0f, 0.48f, 275.5f}, {-304.0f, 0.46f, 273.5f});
        }

        // 2) UNDERGROUND SEA-CAVE CAVERN (X[-292, -256], Z[253, 279], Floor y = +0.40m, Ceiling ~9.5m!)
        //    Two wide camera-friendly arched portals:
        //      - South Beach Portal: X[-282, -266], Z = 279 (16m wide x 6.8m tall!)
        //      - West Sea-Arch Portal: Z[261, 273], X = -292 (12m wide x 5.8m tall!)
        {
            // Dry weathered stone cavern floor slab (X[-292, -256], Z[253, 279], y = +0.40m!)
            addChunkedDeckSlab(ctx, -292.0f, 253.0f, -256.0f, 279.0f, -1.6f, CAVE_Y,
                               MAT_CONCRETE_PLAZA, {0.84f, 0.80f, 0.74f}, 0.24f, SURF_CONCRETE, true, 36.0f);

            // Sculpted Stratified Sandstone Cavern Walls & Vaulted Arch Ceiling (MAT_CLIFF_ROCK + MAT_GRASS bluff top!)
            MeshBuilder caveRock, caveTop;
            caveRock.setColor({0.86f, 0.79f, 0.68f}, 1.0f);
            caveRock.setUVScale(0.16f);
            caveTop.setColor({0.52f, 0.66f, 0.40f}, 1.0f);
            caveTop.setUVScale(0.08f);

            // Thick North back cavern wall (Z[250, 253.6], X[-294, -253])
            caveRock.bevelBoxMinMax({-294.0f, -1.0f, 250.0f}, {-253.0f, 9.2f, 253.6f}, 0.35f, false, 0.65f);
            ctx.addSolid({{-294.0f, 0.0f, 250.0f}, {-253.0f, 9.2f, 253.6f}, SURF_CONCRETE});
            // Thick East cavern wall (X[-256.4, -252.0], Z[253, 281])
            caveRock.bevelBoxMinMax({-256.4f, -1.0f, 253.0f}, {-252.0f, 9.2f, 281.0f}, 0.35f, false, 0.65f);
            ctx.addSolid({{-256.4f, 0.0f, 253.0f}, {-252.0f, 9.2f, 281.0f}, SURF_CONCRETE});
            // West cavern flanking piers (leaving West Portal Z[261, 273] wide open!)
            caveRock.bevelBoxMinMax({-294.5f, -1.0f, 252.5f}, {-291.5f, 9.2f, 261.0f}, 0.30f, false, 0.66f);
            caveRock.bevelBoxMinMax({-294.5f, -1.0f, 273.0f}, {-291.5f, 9.2f, 280.5f}, 0.30f, false, 0.66f);
            ctx.addSolid({{-294.5f, 0.0f, 252.5f}, {-291.5f, 9.2f, 261.0f}, SURF_CONCRETE});
            ctx.addSolid({{-294.5f, 0.0f, 273.0f}, {-291.5f, 9.2f, 280.5f}, SURF_CONCRETE});
            // South cavern flanking rock buttresses (leaving South Beach Portal X[-282, -266] 16m wide open!)
            caveRock.bevelBoxMinMax({-294.0f, -1.0f, 278.4f}, {-282.0f, 9.2f, 281.2f}, 0.30f, false, 0.66f);
            caveRock.bevelBoxMinMax({-266.0f, -1.0f, 278.4f}, {-252.5f, 9.2f, 281.2f}, 0.30f, false, 0.66f);
            ctx.addSolid({{-294.0f, 0.0f, 278.4f}, {-282.0f, 9.2f, 281.2f}, SURF_CONCRETE});
            ctx.addSolid({{-266.0f, 0.0f, 278.4f}, {-252.5f, 9.2f, 281.2f}, SURF_CONCRETE});

            // Vaulted Arched Natural Sandstone Cavern Ceiling Canopy (y = 7.4..10.4m, open high archways!)
            const int vSegs = 10;
            for (int i = 0; i < vSegs; i++) {
                float u0 = i / (float)vSegs, u1 = (i + 1) / (float)vSegs;
                float x0 = lerpf(-294.5f, -252.0f, u0);
                float x1 = lerpf(-294.5f, -252.0f, u1);
                float yIn0  = 6.9f + 2.8f * std::sin(u0 * PI);
                float yIn1  = 6.9f + 2.8f * std::sin(u1 * PI);
                float yOut0 = yIn0 + 1.6f;
                float yOut1 = yIn1 + 1.6f;
                // Underside vaulted cavern ceiling (normals pointing DOWN into the glowing cave!)
                caveRock.quad({x0, yIn0, 279.8f}, {x1, yIn1, 279.8f},
                              {x1, yIn1, 251.5f}, {x0, yIn0, 251.5f},
                              {0, -1, 0}, x1 - x0, 28.3f, 0.68f, 0.68f, 0.68f, 0.68f);
                // South Portal arch face above the 16m oceanfront cave mouth
                caveRock.quad({x0, yIn0, 280.6f}, {x1, yIn1, 280.6f},
                              {x1, yOut1, 280.6f}, {x0, yOut0, 280.6f},
                              {0, 0, 1}, x1 - x0, 1.6f, 0.78f, 0.78f, 0.94f, 0.94f);
                // Exterior grassy coastal bluff roof crowning the Sea-Cave!
                caveTop.quad({x0, yOut0, 251.0f}, {x0, yOut0, 280.6f},
                             {x1, yOut1, 280.6f}, {x1, yOut1, 251.0f},
                             {0, 1, 0}, 29.6f, x1 - x0, 0.90f, 0.90f, 0.96f, 0.96f);
            }
            // Sculpted rock stalactite ribs hanging cleanly along upper corners (>6.4m above floor!)
            for (const Vec3& stPos : std::vector<Vec3>{
                    {-288.0f, 8.2f, 255.0f}, {-274.0f, 9.5f, 255.0f}, {-260.0f, 8.2f, 255.0f},
                    {-285.0f, 8.0f, 276.0f}, {-263.0f, 8.0f, 276.0f}}) {
                caveRock.cone(stPos, stPos - Vec3(0, 1.65f, 0), 0.58f, 7, false);
            }
            distributeMeshByCell(caveRock, B, MAT_CLIFF_ROCK, true, LOD_MACRO);
            distributeMeshByCell(caveTop,  B, MAT_GRASS,      true, LOD_MACRO);

            // Coastal cypress grove atop the grassy Sea-Cave bluff roof!
            addCoastalCypress(B, {-284.0f, 9.8f, 266.0f}, 1.05f, 0.45f, 1081);
            addCoastalCypress(B, {-264.0f, 9.8f, 264.0f}, 0.95f, 0.60f, 1082);

            // SLICK WOODEN SEA-CAVE MINI-RAMP / HALFPIPE (`world_props::addWoodHalfpipe`!)
            // Centered at (-274.0, 0.40, 266.0), yaw=0 (skates E-W along X[-281,-267], width=9.6m along Z[261.2,270.8]!)
            world_props::addWoodHalfpipe(ctx, {-274.0f, CAVE_Y, 266.0f}, 0.0f, 9.6f, 2.35f, 4.6f);

            // North Cavern Wall Waxed Stone Bench Ledge (X[-281, -267], Z[254.2, 256.2], y = 0.40 -> 0.90m!)
            ctx.addCopingLedge(-281.0f, 254.2f, -267.0f, 256.2f, CAVE_Y, CAVE_Y + 0.50f,
                               MAT_MARBLE_PLAZA, true, EDGE_LEDGE);

            // 8 Warm Glowing Sea-Cave Lanterns illuminating the Halfpipe & Both Cavern Portals!
            const Vec3 warmGlow{1.0f, 0.80f, 0.44f};
            addCoastalLanternPost(B, {-283.5f, CAVE_Y, 260.0f}, 1.85f, warmGlow);
            addCoastalLanternPost(B, {-264.5f, CAVE_Y, 260.0f}, 1.85f, warmGlow);
            addCoastalLanternPost(B, {-283.5f, CAVE_Y, 272.5f}, 1.85f, warmGlow);
            addCoastalLanternPost(B, {-264.5f, CAVE_Y, 272.5f}, 1.85f, warmGlow);
            addCoastalLanternPost(B, {-281.2f, CAVE_Y, 278.5f}, 1.95f, warmGlow);
            addCoastalLanternPost(B, {-266.8f, CAVE_Y, 278.5f}, 1.95f, warmGlow);
            addCoastalLanternPost(B, {-291.2f, CAVE_Y, 261.8f}, 1.95f, warmGlow);
            addCoastalLanternPost(B, {-291.2f, CAVE_Y, 272.2f}, 1.95f, warmGlow);

            // GapZone #6 (D10): SEA-CAVE MINI TRANSFER (1200 pts!)
            ctx.addGap({{-279.0f, CAVE_Y + 2.2f, 261.0f}, {-269.0f, CAVE_Y + 7.5f, 271.0f},
                        "SEA-CAVE MINI TRANSFER", 1200});

            // Booming Sea-Cave Echo Acoustic ReverbZone (`0.95f` wet cave reverb!)
            ctx.addReverbZone(AABB({-293.0f, 0.0f, 252.0f}, {-255.0f, 10.5f, 280.0f}), 0.95f);

            // Secret Spot #3 of D10: SEA-CAVE HIDDEN HALFPIPE (right atop the East Halfpipe Deck!)
            ctx.addSecretSpot({-266.8f, CAVE_Y + 2.35f + 0.65f, 266.0f},
                              "SEA-CAVE HIDDEN HALFPIPE",
                              "Discover the lantern-lit underground wooden halfpipe inside Pelican Island's south cliff",
                              9, 5000);
        }
    }

    // ------------------------------------------------------------------------
    // 10G. EXACT 4 DISTRICT 10 FLOODLIGHTS
    // ------------------------------------------------------------------------
    // #1 Coastal Arch Bridge Mid-Span Crown Light (anchored on center stone pier pilaster!)
    ctx.addFloodlight({-232.0f, 11.5f, 129.0f});
    // #2 Sunken Historic Stone Fort Courtyard Floodlight
    addExactFloodlight(ctx, {-291.0f, 12.0f, 200.5f}, 2.00f,  2.20f);
    // #3 Lighthouse Headland Summit & Hillside Concrete Chute Floodlight
    addExactFloodlight(ctx, {-347.0f, 24.5f, 184.0f}, 16.0f,  0.35f);
    // #4 Underground Sea-Cave Warm Subterranean Cavern Light (suspended high in the vaulted cave ceiling!)
    {
        auto& lamp = B.getLamp(spatialCell(-274.0f, 266.0f), MAT_METAL_CHROME);
        lamp.setColor({1.0f, 0.84f, 0.50f}, 1.0f);
        lamp.sphere({-274.0f, 8.6f, 266.0f}, 0.42f, 10, 8);
        ctx.addFloodlight({-274.0f, 7.6f, 266.0f});
    }
}

} // namespace

void buildHarborAndPelicanIsland(WorldBuildContext& ctx) {
    buildDistrict8IndustrialHarbor(ctx);
    buildDistrict10PelicanIsland(ctx);
}
