// Port Carverton open-world props, Skate 3 landmarks, foliage, floodlights,
// expanded seawall promenade, city skyline, red Bay Bridge, hills, and ocean water.
#include "world_props.h"
#include <algorithm>
#include <cmath>
#include <vector>

void ParkBatcher::flush(World& world, const MaterialLibrary& lib) {
    for (auto& kv : buckets) {
        const Key& k = kv.first;
        MeshBuilder& mb = kv.second;
        if (mb.empty()) continue;

        DrawBatch batch;
        batch.matId = k.mat;
        batch.mat = lib.get(k.mat);
        batch.castShadow = k.castShadow && batch.mat.castShadow;
        batch.mat.castShadow = batch.castShadow;
        batch.cellId = (uint8_t)std::max(0, std::min(WorldLayout::CELL_SKYLINE, k.cell));
        batch.lodTier = (uint8_t)k.lod;
        batch.castShadowFar = batch.castShadow && (k.lod != LOD_DETAIL) && (k.cell != WorldLayout::CELL_SKYLINE);

        // Guarantee alpha-cutout & double-sided behavior on foliage and chainlink fences
        if (k.mat == MAT_PALM_FROND || k.mat == MAT_FOLIAGE_LEAF || k.mat == MAT_CHAINLINK) {
            batch.mat.alphaCutout = true;
            batch.mat.doubleSided = true;
        } else if (k.mat == MAT_BANNER_1 || k.mat == MAT_BANNER_2 || k.mat == MAT_SIGN_SKATESHOP) {
            // Banners & signs emit explicit front + back faces with un-mirrored UVs on both sides
            batch.mat.doubleSided = false;
        }
        if (k.emissiveLamp) {
            batch.mat.albedoTex = lib.whiteTex;
            batch.mat.normalTex = lib.flatNormTex;
            batch.mat.ormTex = 0;
            batch.mat.emissive = std::max(batch.mat.emissive, 2.8f);
            batch.mat.roughness = 0.12f;
            batch.mat.metallic = 0.0f;
            batch.mat.unlit = false;
            batch.castShadow = false;
            batch.castShadowFar = false;
            batch.mat.castShadow = false;
        }

        batch.model = Mat4::identity();
        batch.mesh = mb.build();
        batch.worldBounds = batch.mesh.bounds;
        world.addBatch(std::move(batch));
    }
    buckets.clear();
}

namespace world_props {

namespace {

inline int resolveCell(int cell, float x, float z) {
    if (cell >= 0 && cell <= WorldLayout::CELL_SKYLINE) return cell;
    return spatialCell(x, z);
}

inline void addRotatedSolid(World& w, const Vec3& center, float yaw,
                            float hx, float hy, float hz, SurfaceType surf) {
    float c = std::fabs(std::cos(yaw));
    float s = std::fabs(std::sin(yaw));
    float ex = hx * c + hz * s;
    float ez = hx * s + hz * c;
    w.addSolid({{center.x - ex, center.y - hy, center.z - ez},
                {center.x + ex, center.y + hy, center.z + ez}, surf});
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
    Vec3 dir(float x, float y, float z) const {
        return (fwd * x + up * y + right * z).normalized();
    }
};

// Detailed Port Carverton skyscraper (podium + glass curtain wall + structural piers + setbacks + spire).
void addSkyscraperTower(ParkBatcher& b, int cell,
                        const Vec3& basePos, float wX, float wZ, float totalH,
                        const Vec3& glassTint, const Vec3& pierTint,
                        int style, unsigned& seed) {
    auto& glass = b.get(cell, MAT_GLASS_TOWER, false, LOD_MACRO);
    auto& conc  = b.get(cell, MAT_ARCH_CONCRETE, false, LOD_MACRO);
    auto& brick = b.get(cell, MAT_BRICK, false, LOD_MACRO);
    auto& steel = b.get(cell, MAT_METAL_STEEL, false, LOD_MACRO);

    float podiumH = clampf(totalH * 0.16f, 4.5f, 10.5f);
    float mainH   = totalH * (style == 0 ? 0.62f : (style == 1 ? 0.72f : 0.56f));
    float topH    = std::max(4.0f, totalH - podiumH - mainH);

    // 1) Architectural podium base
    MeshBuilder& podMB = (style == 2) ? brick : conc;
    podMB.setColor(style == 2 ? Vec3(0.86f, 0.78f, 0.72f) : pierTint, 1.0f);
    podMB.setUVScale(0.22f);
    podMB.bevelBox({basePos.x, basePos.y + podiumH * 0.5f, basePos.z},
                   {wX * 0.54f, podiumH * 0.5f, wZ * 0.54f}, 0.25f, false, 0.72f);

    conc.setColor(pierTint * 1.06f, 1.0f);
    conc.setUVScale(0.25f);
    conc.box({basePos.x, basePos.y + podiumH + 0.35f, basePos.z},
             {wX * 0.56f, 0.35f, wZ * 0.56f}, false, 0.85f);

    // 2) Main glass curtain-wall shaft
    float shaftY0 = basePos.y + podiumH + 0.6f;
    float shaftH  = mainH;
    glass.setColor(glassTint, 1.0f);
    glass.setUVScale(0.14f);
    glass.box({basePos.x, shaftY0 + shaftH * 0.5f, basePos.z},
              {wX * 0.48f, shaftH * 0.5f, wZ * 0.48f}, false, 0.88f);

    conc.setColor(pierTint, 1.0f);
    conc.setUVScale(0.20f);
    float pierW = clampf(std::min(wX, wZ) * 0.085f, 0.65f, 1.4f);
    for (float sx : {-1.0f, 1.0f}) {
        for (float sz : {-1.0f, 1.0f}) {
            conc.box({basePos.x + sx * (wX * 0.47f), shaftY0 + shaftH * 0.5f, basePos.z + sz * (wZ * 0.47f)},
                     {pierW * 0.5f, shaftH * 0.5f + 0.3f, pierW * 0.5f}, false, 0.84f);
        }
    }
    int bands = std::max(1, (int)(shaftH / 18.0f));
    for (int k = 1; k <= bands; k++) {
        float by = shaftY0 + (shaftH * k) / (float)(bands + 1);
        conc.box({basePos.x, by, basePos.z}, {wX * 0.505f, 0.48f, wZ * 0.505f}, false, 0.88f);
    }

    // 3) Architectural setback upper tier
    float tierY0 = shaftY0 + shaftH;
    float tierWX = wX * (style == 1 ? 0.78f : 0.72f);
    float tierWZ = wZ * (style == 1 ? 0.78f : 0.74f);
    glass.setColor(glassTint * 1.08f, 1.0f);
    glass.setUVScale(0.14f);
    glass.box({basePos.x, tierY0 + topH * 0.5f, basePos.z},
              {tierWX * 0.48f, topH * 0.5f, tierWZ * 0.48f}, false, 0.92f);

    conc.setColor(pierTint * 1.05f, 1.0f);
    conc.setUVScale(0.22f);
    conc.box({basePos.x, tierY0 + topH + 0.45f, basePos.z},
             {tierWX * 0.51f, 0.45f, tierWZ * 0.51f}, false, 0.90f);

    // 4) Rooftop penthouse & optional spire
    float roofY = tierY0 + topH + 0.9f;
    steel.setColor({0.78f, 0.82f, 0.86f}, 1.0f);
    steel.setUVScale(0.35f);
    float pentW = tierWX * 0.32f, pentD = tierWZ * 0.32f, pentH = clampf(totalH * 0.06f, 2.2f, 4.8f);
    conc.setColor(pierTint * 0.92f, 1.0f);
    conc.bevelBox({basePos.x + tierWX * 0.08f, roofY + pentH * 0.5f, basePos.z - tierWZ * 0.06f},
                  {pentW * 0.5f, pentH * 0.5f, pentD * 0.5f}, 0.15f, false, 0.82f);

    if (totalH > 54.0f || randf(seed) > 0.62f) {
        float spireH = 8.0f + randf(seed) * 15.0f;
        Vec3 spBase(basePos.x, roofY + pentH, basePos.z);
        steel.cylinderTaper(spBase, spBase + Vec3(0, spireH, 0), 0.32f, 0.05f, 7, false, true);
        auto& lamp = b.get(cell, MAT_CURB_RED, false, LOD_MACRO, true);
        lamp.setColor({1.0f, 0.25f, 0.15f}, 1.0f);
        lamp.sphere(spBase + Vec3(0, spireH + 0.15f, 0), 0.28f, 7, 5);
    }
}

} // namespace

// ============================================================================
// SKATEABLE STREET & PLAZA PROPS
// ============================================================================

void addSkateBench(ParkBatcher& b, World& w, int cell,
                   const Vec3& pos, float yaw, float length, bool addGrind) {
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);
    auto& wood  = b.get(c, MAT_WOOD_SLAT, true, LOD_DETAIL);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_DETAIL);
    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_DETAIL);

    const float seatH = 0.44f;
    const float seatD = 0.52f;
    const float halfL = length * 0.5f;

    steel.setColor({0.26f, 0.28f, 0.31f}, 1.0f);
    steel.setUVScale(1.0f);
    const float legXs[3] = {-halfL * 0.80f, 0.0f, halfL * 0.80f};
    for (int i = 0; i < 3; i++) {
        float lx = legXs[i];
        steel.orientedBox(f.pt(lx, seatH * 0.48f, -seatD * 0.38f), f.fwd, f.up, f.right,
                          {0.032f, seatH * 0.48f, 0.032f}, false, 0.68f);
        steel.orientedBox(f.pt(lx, seatH * 0.48f,  seatD * 0.38f), f.fwd, f.up, f.right,
                          {0.032f, seatH * 0.48f, 0.032f}, false, 0.68f);
        steel.orientedBox(f.pt(lx, 0.018f, 0.0f), f.fwd, f.up, f.right,
                          {0.048f, 0.018f, seatD * 0.48f}, false, 0.65f);
        steel.orientedBox(f.pt(lx, seatH - 0.035f, 0.0f), f.fwd, f.up, f.right,
                          {0.030f, 0.025f, seatD * 0.46f}, false, 0.82f);
        steel.cylinder(f.pt(lx, seatH - 0.02f, -seatD * 0.38f),
                       f.pt(lx, seatH + 0.40f, -seatD * 0.50f), 0.022f, 7, true);
        if (i != 1) {
            steel.cylinder(f.pt(lx, seatH + 0.16f, -seatD * 0.42f),
                           f.pt(lx, seatH + 0.16f,  seatD * 0.32f), 0.018f, 7, true);
            steel.cylinder(f.pt(lx, seatH,            seatD * 0.32f),
                           f.pt(lx, seatH + 0.16f,    seatD * 0.32f), 0.018f, 7, true);
        }
    }

    wood.setUVScale(0.75f);
    for (int s = 0; s < 4; s++) {
        float tz = lerpf(-seatD * 0.36f, seatD * 0.36f, s / 3.0f);
        float shade = 0.93f + 0.07f * ((s % 2 == 0) ? 1.0f : -0.4f);
        wood.setColor({shade, shade * 0.96f, shade * 0.90f}, 1.0f);
        wood.orientedBox(f.pt(0.0f, seatH, tz), f.fwd, f.up, f.right,
                         {halfL, 0.022f, 0.052f}, true, 0.84f);
    }
    Vec3 backUp = f.dir(0.0f, 0.95f, -0.31f);
    Vec3 backN  = f.fwd.cross(backUp).normalized();
    for (int s = 0; s < 2; s++) {
        float yOff = 0.16f + s * 0.16f;
        float zOff = -seatD * 0.43f - s * 0.045f;
        wood.setColor({0.95f, 0.92f, 0.87f}, 1.0f);
        wood.orientedBox(f.pt(0.0f, seatH + yOff, zOff), f.fwd, backUp, backN,
                         {halfL, 0.058f, 0.018f}, true, 0.86f);
    }

    chrom.setColor({0.94f, 0.95f, 0.98f}, 1.0f);
    chrom.setUVScale(1.2f);
    chrom.orientedBox(f.pt(0.0f, seatH + 0.022f, seatD * 0.43f), f.fwd, f.up, f.right,
                      {halfL + 0.004f, 0.008f, 0.024f}, false, 0.95f);
    chrom.orientedBox(f.pt(0.0f, seatH - 0.004f, seatD * 0.452f), f.fwd, f.up, f.right,
                      {halfL + 0.004f, 0.024f, 0.007f}, false, 0.92f);

    addRotatedSolid(w, pos + Vec3(0, seatH * 0.5f, 0), yaw, halfL, seatH * 0.5f, seatD * 0.5f, SURF_WOOD);
    if (addGrind) {
        Vec3 ga = f.pt(-halfL, seatH + 0.03f, seatD * 0.44f);
        Vec3 gb = f.pt( halfL, seatH + 0.03f, seatD * 0.44f);
        w.addEdge({ga, gb, (f.up + f.right * 0.35f).normalized(), EDGE_LEDGE, -1, -1});
    }
}

void addWheelStop(ParkBatcher& b, World& w, int cell,
                  const Vec3& pos, float yaw, float length, bool yellow) {
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);
    auto& mb = b.get(c, yellow ? MAT_CURB_YELLOW : MAT_CONCRETE_PLAZA, true, LOD_DETAIL);
    mb.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
    mb.setUVScale(0.7f);

    const float halfL = length * 0.5f;
    const float h = 0.165f;
    const float botW = 0.125f, topW = 0.068f;
    const float endInset = 0.08f;

    Vec3 bFL = f.pt(-halfL, 0.0f, -botW), bFR = f.pt(-halfL, 0.0f,  botW);
    Vec3 bBL = f.pt( halfL, 0.0f, -botW), bBR = f.pt( halfL, 0.0f,  botW);
    Vec3 tFL = f.pt(-halfL + endInset, h, -topW), tFR = f.pt(-halfL + endInset, h,  topW);
    Vec3 tBL = f.pt( halfL - endInset, h, -topW), tBR = f.pt( halfL - endInset, h,  topW);

    mb.quad(tFL, tBL, tBR, tFR, f.up, length, topW * 2.0f, 1.0f, 1.0f, 1.0f, 1.0f);
    mb.quad(bFL, bBL, tBL, tFL, (-f.right * 0.94f + f.up * 0.34f).normalized(), length, h, 0.70f, 0.70f, 1.0f, 1.0f);
    mb.quad(bBR, bFR, tFR, tBR, ( f.right * 0.94f + f.up * 0.34f).normalized(), length, h, 0.70f, 0.70f, 1.0f, 1.0f);
    mb.quad(bFR, bFL, tFL, tFR, (-f.fwd * 0.90f + f.up * 0.44f).normalized(), botW * 2.0f, h, 0.70f, 0.70f, 1.0f, 1.0f);
    mb.quad(bBL, bBR, tBR, tBL, ( f.fwd * 0.90f + f.up * 0.44f).normalized(), botW * 2.0f, h, 0.70f, 0.70f, 1.0f, 1.0f);

    auto& metal = b.get(c, MAT_METAL_STEEL, true, LOD_DETAIL);
    metal.setColor({0.45f, 0.47f, 0.50f}, 1.0f);
    for (float s : {-0.32f, 0.32f}) {
        Vec3 p = f.pt(s * length, h, 0.0f);
        metal.cylinder(p - Vec3(0, 0.01f, 0), p + Vec3(0, 0.012f, 0), 0.020f, 6, true);
    }

    addRotatedSolid(w, pos + Vec3(0, h * 0.5f, 0), yaw, halfL, h * 0.5f, botW, SURF_CONCRETE);
    w.addEdge({f.pt(-halfL + 0.06f, h + 0.01f, 0.0f), f.pt(halfL - 0.06f, h + 0.01f, 0.0f),
               {0, 1, 0}, EDGE_LEDGE, -1, -1});
}

void addJerseyBarrier(ParkBatcher& b, World& w, int cell,
                      const Vec3& pos, float yaw, float length, int graffitiVariant) {
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);
    auto& conc = b.get(c, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);
    conc.setColor({0.92f, 0.91f, 0.89f}, 1.0f);
    conc.setUVScale(0.55f);

    const float halfL = length * 0.5f;
    const Vec2 prof[5] = {
        {0.31f, 0.00f},
        {0.31f, 0.10f},
        {0.16f, 0.30f},
        {0.11f, 0.82f},
        {0.08f, 0.86f}
    };

    for (int side : {-1, 1}) {
        float s = (float)side;
        for (int k = 0; k < 4; k++) {
            Vec3 a0 = f.pt(-halfL, prof[k].y,     s * prof[k].x);
            Vec3 a1 = f.pt( halfL, prof[k].y,     s * prof[k].x);
            Vec3 b1 = f.pt( halfL, prof[k + 1].y, s * prof[k + 1].x);
            Vec3 b0 = f.pt(-halfL, prof[k + 1].y, s * prof[k + 1].x);
            float dz = (prof[k + 1].x - prof[k].x) * s;
            float dy = prof[k + 1].y - prof[k].y;
            Vec3 n = (f.right * (dy * s) + f.up * (-dz * s)).normalized();
            if (n.dot(f.right * s) < 0.0f && dy > 0.01f) n = -n;
            float segH = std::hypot(prof[k + 1].x - prof[k].x, dy);
            float aoLo = (k == 0) ? 0.68f : 0.85f;
            float aoHi = (k >= 2) ? 1.00f : 0.88f;
            if (side > 0)
                conc.quad(a0, a1, b1, b0, n, length, segH, aoLo, aoLo, aoHi, aoHi);
            else
                conc.quad(a1, a0, b0, b1, n, length, segH, aoLo, aoLo, aoHi, aoHi);
        }
    }
    conc.quad(f.pt(-halfL, 0.86f, -0.08f), f.pt(halfL, 0.86f, -0.08f),
              f.pt( halfL, 0.86f,  0.08f), f.pt(-halfL, 0.86f,  0.08f),
              f.up, length, 0.16f, 1.0f, 1.0f, 1.0f, 1.0f);

    for (float ex : {-halfL, halfL}) {
        Vec3 en = (ex < 0.0f) ? -f.fwd : f.fwd;
        for (int k = 0; k < 4; k++) {
            Vec3 p0 = f.pt(ex, prof[k].y,     -prof[k].x);
            Vec3 p1 = f.pt(ex, prof[k].y,      prof[k].x);
            Vec3 p2 = f.pt(ex, prof[k + 1].y,  prof[k + 1].x);
            Vec3 p3 = f.pt(ex, prof[k + 1].y, -prof[k + 1].x);
            float aoLo = (k == 0) ? 0.70f : 0.86f;
            conc.quad(p0, p1, p2, p3, en, prof[k].x * 2.0f, prof[k + 1].y - prof[k].y, aoLo, aoLo, 0.96f, 0.96f);
        }
    }

    if (graffitiVariant >= 0) {
        int gv = graffitiVariant % 3;
        MatId gMat = (gv == 0) ? MAT_GRAFFITI_1 : (gv == 1 ? MAT_GRAFFITI_2 : MAT_GRAFFITI_3);
        auto& graf = b.get(c, gMat, false, LOD_OBSTACLE);
        graf.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        float gl = halfL * 0.88f;
        for (int side : {-1, 1}) {
            float s = (float)side;
            Vec3 p0 = f.pt(-gl, 0.32f, s * 0.166f);
            Vec3 p1 = f.pt( gl, 0.32f, s * 0.166f);
            Vec3 p2 = f.pt( gl, 0.80f, s * 0.118f);
            Vec3 p3 = f.pt(-gl, 0.80f, s * 0.118f);
            Vec3 n  = (f.right * s * 0.99f + f.up * 0.10f).normalized();
            if (side > 0)
                graf.quadUV(p0, p1, p2, p3, n, {0, 0}, {1, 0}, {1, 1}, {0, 1}, 0.90f, 0.90f, 1.0f, 1.0f);
            else
                graf.quadUV(p1, p0, p3, p2, n, {0, 0}, {1, 0}, {1, 1}, {0, 1}, 0.90f, 0.90f, 1.0f, 1.0f);
        }
    }

    addRotatedSolid(w, pos + Vec3(0, 0.43f, 0), yaw, halfL, 0.43f, 0.28f, SURF_CONCRETE);
    w.addEdge({f.pt(-halfL, 0.87f, 0.0f), f.pt(halfL, 0.87f, 0.0f), {0, 1, 0}, EDGE_LEDGE, -1, -1});
}

void addBrickPlanter(ParkBatcher& b, World& w, int cell,
                     const Vec3& center, float halfW, float halfD, float height,
                     bool withTree, unsigned seed) {
    int c = resolveCell(cell, center.x, center.z);
    auto& brick = b.get(c, MAT_BRICK, true, LOD_OBSTACLE);
    auto& conc  = b.get(c, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_OBSTACLE);
    auto& grass = b.get(c, MAT_GRASS, false, LOD_OBSTACLE);

    float wallH = std::max(0.25f, height - 0.09f);
    brick.setColor({1.0f, 0.96f, 0.92f}, 1.0f);
    brick.setUVScale(0.65f);
    brick.bevelBox({center.x, center.y + wallH * 0.5f, center.z},
                   {halfW - 0.04f, wallH * 0.5f, halfD - 0.04f}, 0.025f, false, 0.68f);

    conc.setColor({0.98f, 0.97f, 0.94f}, 1.0f);
    conc.setUVScale(0.45f);
    const float rimT = 0.24f;
    const float rimH = 0.09f;
    const float rimY = center.y + wallH + rimH * 0.5f;
    conc.bevelBox({center.x, rimY, center.z - halfD + rimT * 0.5f},
                  {halfW, rimH * 0.5f, rimT * 0.5f}, 0.022f, true, 0.84f);
    conc.bevelBox({center.x, rimY, center.z + halfD - rimT * 0.5f},
                  {halfW, rimH * 0.5f, rimT * 0.5f}, 0.022f, true, 0.84f);
    float innerD = std::max(0.1f, halfD - rimT);
    conc.bevelBox({center.x - halfW + rimT * 0.5f, rimY, center.z},
                  {rimT * 0.5f, rimH * 0.5f, innerD}, 0.022f, true, 0.84f);
    conc.bevelBox({center.x + halfW - rimT * 0.5f, rimY, center.z},
                  {rimT * 0.5f, rimH * 0.5f, innerD}, 0.022f, true, 0.84f);

    chrom.setColor({0.95f, 0.96f, 0.98f}, 1.0f);
    chrom.setUVScale(1.0f);
    float topY = center.y + height;
    chrom.box({center.x, topY + 0.004f, center.z - halfD + 0.015f}, {halfW, 0.008f, 0.018f}, false, 0.95f);
    chrom.box({center.x, topY + 0.004f, center.z + halfD - 0.015f}, {halfW, 0.008f, 0.018f}, false, 0.95f);
    chrom.box({center.x - halfW + 0.015f, topY + 0.004f, center.z}, {0.018f, 0.008f, halfD}, false, 0.95f);
    chrom.box({center.x + halfW - 0.015f, topY + 0.004f, center.z}, {0.018f, 0.008f, halfD}, false, 0.95f);

    grass.setColor({0.72f, 0.65f, 0.52f}, 1.0f);
    grass.setUVScale(0.60f);
    float soilY = topY - 0.07f;
    float inW = std::max(0.2f, halfW - rimT + 0.02f);
    float inD = std::max(0.2f, halfD - rimT + 0.02f);
    Vec3 sc(center.x, soilY + 0.08f, center.z);
    Vec3 s0(center.x - inW, soilY, center.z - inD);
    Vec3 s1(center.x + inW, soilY, center.z - inD);
    Vec3 s2(center.x + inW, soilY, center.z + inD);
    Vec3 s3(center.x - inW, soilY, center.z + inD);
    unsigned ic = grass.vert(sc, {0, 1, 0}, sc.x * 0.6f, -sc.z * 0.6f, 0.85f);
    unsigned i0 = grass.vert(s0, {0, 1, 0}, s0.x * 0.6f, -s0.z * 0.6f, 0.65f);
    unsigned i1 = grass.vert(s1, {0, 1, 0}, s1.x * 0.6f, -s1.z * 0.6f, 0.65f);
    unsigned i2 = grass.vert(s2, {0, 1, 0}, s2.x * 0.6f, -s2.z * 0.6f, 0.65f);
    unsigned i3 = grass.vert(s3, {0, 1, 0}, s3.x * 0.6f, -s3.z * 0.6f, 0.65f);
    grass.triFacing(ic, i0, i1, {0, 1, 0});
    grass.triFacing(ic, i1, i2, {0, 1, 0});
    grass.triFacing(ic, i2, i3, {0, 1, 0});
    grass.triFacing(ic, i3, i0, {0, 1, 0});

    w.addSolid({{center.x - halfW, center.y, center.z - halfD},
                {center.x + halfW, topY,     center.z + halfD}, SURF_CONCRETE});
    w.addEdge({{center.x - halfW, topY + 0.01f, center.z - halfD},
               {center.x + halfW, topY + 0.01f, center.z - halfD}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
    w.addEdge({{center.x - halfW, topY + 0.01f, center.z + halfD},
               {center.x + halfW, topY + 0.01f, center.z + halfD}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
    w.addEdge({{center.x - halfW, topY + 0.01f, center.z - halfD},
               {center.x - halfW, topY + 0.01f, center.z + halfD}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
    w.addEdge({{center.x + halfW, topY + 0.01f, center.z - halfD},
               {center.x + halfW, topY + 0.01f, center.z + halfD}, {0, 1, 0}, EDGE_LEDGE, -1, -1});

    if (withTree) {
        addDeciduousTree(b, c, {center.x, soilY + 0.04f, center.z}, 1.0f, seed);
    }
}

void addDumpster(ParkBatcher& b, World& w, int cell,
                 const Vec3& pos, float yaw) {
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    auto& lid   = b.get(c, MAT_ASPHALT, true, LOD_OBSTACLE);

    const float halfL = 1.05f, halfD = 0.62f, bodyH = 1.16f;
    steel.setColor({0.20f, 0.48f, 0.40f}, 1.0f);
    steel.setUVScale(0.6f);
    steel.orientedBox(f.pt(0.0f, 0.12f + bodyH * 0.5f, 0.0f), f.fwd, f.up, f.right,
                      {halfL, bodyH * 0.5f, halfD}, true, 0.72f);

    steel.setColor({0.16f, 0.40f, 0.34f}, 1.0f);
    steel.orientedBox(f.pt(0.0f, 0.12f + bodyH, 0.0f), f.fwd, f.up, f.right,
                      {halfL + 0.045f, 0.045f, halfD + 0.045f}, true, 0.88f);
    for (int i = -2; i <= 2; i++) {
        float rx = i * 0.42f;
        steel.orientedBox(f.pt(rx, 0.12f + bodyH * 0.48f, halfD + 0.018f), f.fwd, f.up, f.right,
                          {0.025f, bodyH * 0.42f, 0.018f}, false, 0.78f);
        steel.orientedBox(f.pt(rx, 0.12f + bodyH * 0.48f, -halfD - 0.018f), f.fwd, f.up, f.right,
                          {0.025f, bodyH * 0.42f, 0.018f}, false, 0.78f);
    }
    for (float sx : {-1.0f, 1.0f}) {
        steel.orientedBox(f.pt(sx * (halfL + 0.055f), 0.68f, 0.0f), f.fwd, f.up, f.right,
                          {0.055f, 0.085f, halfD * 0.78f}, true, 0.82f);
    }
    lid.setColor({0.18f, 0.19f, 0.21f}, 1.0f);
    lid.setUVScale(1.0f);
    for (float sx : {-0.82f, 0.82f}) {
        for (float sz : {-0.46f, 0.46f}) {
            lid.cylinder(f.pt(sx - 0.04f, 0.06f, sz), f.pt(sx + 0.04f, 0.06f, sz), 0.06f, 7, true);
        }
    }
    Vec3 lidUp1 = f.dir(0.0f, 0.99f, 0.14f);
    Vec3 lidR1  = f.fwd.cross(lidUp1).normalized();
    lid.orientedBox(f.pt(-halfL * 0.50f, 0.12f + bodyH + 0.055f, 0.0f), f.fwd, lidUp1, lidR1,
                    {halfL * 0.47f, 0.026f, halfD + 0.02f}, true, 0.90f);

    Vec3 lidUp2 = f.dir(0.0f, 0.96f, 0.28f);
    Vec3 lidR2  = f.fwd.cross(lidUp2).normalized();
    lid.orientedBox(f.pt( halfL * 0.50f, 0.12f + bodyH + 0.105f, 0.02f), f.fwd, lidUp2, lidR2,
                    {halfL * 0.47f, 0.026f, halfD + 0.02f}, true, 0.90f);

    addRotatedSolid(w, pos + Vec3(0, 0.66f, 0), yaw, halfL + 0.05f, 0.66f, halfD + 0.05f, SURF_METAL);
    w.addEdge({f.pt(-halfL, 0.12f + bodyH + 0.05f, halfD + 0.03f),
               f.pt( halfL, 0.12f + bodyH + 0.05f, halfD + 0.03f),
               {0, 1, 0}, EDGE_LEDGE, -1, -1});
}

void addFireHydrant(ParkBatcher& b, World& w, int cell, const Vec3& pos) {
    int c = resolveCell(cell, pos.x, pos.z);
    auto& red   = b.get(c, MAT_CURB_RED, true, LOD_DETAIL);
    auto& metal = b.get(c, MAT_METAL_CHROME, true, LOD_DETAIL);

    red.setColor({0.95f, 0.22f, 0.18f}, 1.0f);
    red.setUVScale(1.2f);
    std::vector<Vec2> prof = {
        {0.185f, 0.00f}, {0.185f, 0.06f}, {0.145f, 0.09f}, {0.130f, 0.14f},
        {0.125f, 0.50f}, {0.155f, 0.54f}, {0.155f, 0.59f}, {0.122f, 0.62f},
        {0.110f, 0.69f}, {0.065f, 0.75f}, {0.030f, 0.77f}
    };
    red.lathe(pos, {0, 1, 0}, prof, 12, false, true);

    red.cylinder(pos + Vec3(-0.18f, 0.42f, 0.0f), pos + Vec3(0.18f, 0.42f, 0.0f), 0.052f, 8, true);
    red.cylinder(pos + Vec3(0.0f, 0.38f, 0.0f),   pos + Vec3(0.0f, 0.38f, 0.18f), 0.065f, 8, true);

    metal.setColor({0.92f, 0.90f, 0.84f}, 1.0f);
    metal.setUVScale(1.5f);
    metal.cylinder(pos + Vec3(-0.21f, 0.42f, 0.0f), pos + Vec3(-0.17f, 0.42f, 0.0f), 0.058f, 6, true);
    metal.cylinder(pos + Vec3( 0.17f, 0.42f, 0.0f), pos + Vec3( 0.21f, 0.42f, 0.0f), 0.058f, 6, true);
    metal.cylinder(pos + Vec3(0.0f, 0.38f, 0.17f),  pos + Vec3(0.0f, 0.38f, 0.215f), 0.072f, 6, true);
    metal.cylinder(pos + Vec3(0.0f, 0.76f, 0.0f),   pos + Vec3(0.0f, 0.83f, 0.0f),   0.032f, 5, true);

    w.addSolid({{pos.x - 0.20f, pos.y, pos.z - 0.20f},
                {pos.x + 0.20f, pos.y + 0.82f, pos.z + 0.20f}, SURF_METAL});
}

// ============================================================================
// NEW EA SKATE 3 STREETSCAPE & LANDMARK PROPS
// ============================================================================

void addBusShelter(ParkBatcher& b, World& w, int cell,
                   const Vec3& pos, float yaw, float length) {
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_OBSTACLE);
    auto& glass = b.get(c, MAT_GLASS_TOWER, false, LOD_OBSTACLE);
    auto& wood  = b.get(c, MAT_WOOD_SLAT, true, LOD_DETAIL);
    auto& lamp  = b.get(c, MAT_METAL_CHROME, false, LOD_DETAIL, true);

    const float halfL = length * 0.5f;
    const float halfD = 0.95f;
    const float roofY = 2.48f;

    steel.setColor({0.22f, 0.26f, 0.32f}, 1.0f);
    steel.setUVScale(0.8f);

    // 4 rear & side corner posts + crossbars
    for (float sx : {-halfL + 0.12f, 0.0f, halfL - 0.12f}) {
        steel.cylinder(f.pt(sx, 0.0f, -halfD), f.pt(sx, roofY, -halfD), 0.055f, 8, true);
    }
    steel.cylinder(f.pt(-halfL + 0.12f, 0.0f, halfD * 0.85f), f.pt(-halfL + 0.12f, roofY, halfD * 0.85f), 0.050f, 8, true);
    steel.cylinder(f.pt( halfL - 0.12f, 0.0f, halfD * 0.85f), f.pt( halfL - 0.12f, roofY, halfD * 0.85f), 0.050f, 8, true);
    // Horizontal bottom & top rails on back wall
    steel.cylinder(f.pt(-halfL + 0.12f, 0.18f, -halfD), f.pt(halfL - 0.12f, 0.18f, -halfD), 0.035f, 6, true);
    steel.cylinder(f.pt(-halfL + 0.12f, roofY - 0.12f, -halfD), f.pt(halfL - 0.12f, roofY - 0.12f, -halfD), 0.035f, 6, true);

    // Rear & side glass shelter windscreens
    glass.setColor({0.68f, 0.84f, 0.92f}, 1.0f);
    glass.setUVScale(0.5f);
    glass.orientedBox(f.pt(0.0f, 1.28f, -halfD), f.fwd, f.up, f.right,
                      {halfL - 0.22f, 1.05f, 0.025f}, false, 0.90f);
    glass.orientedBox(f.pt(-halfL + 0.12f, 1.28f, -0.05f), f.fwd, f.up, f.right,
                      {0.025f, 1.05f, halfD * 0.82f}, false, 0.90f);

    // Ad lightbox kiosk panel on right side
    steel.orientedBox(f.pt(halfL - 0.12f, 1.28f, -0.05f), f.fwd, f.up, f.right,
                      {0.10f, 1.08f, halfD * 0.82f}, false, 0.85f);
    lamp.setColor({0.95f, 0.94f, 0.84f}, 1.0f);
    lamp.orientedBox(f.pt(halfL + 0.00f, 1.28f, -0.05f), f.fwd, f.up, f.right,
                     {0.015f, 0.92f, halfD * 0.68f}, false, 1.0f);

    // Cantilevered skateable roof canopy + chrome angle-iron grind lips!
    steel.setColor({0.28f, 0.33f, 0.40f}, 1.0f);
    steel.orientedBox(f.pt(0.0f, roofY + 0.07f, 0.08f), f.fwd, f.up, f.right,
                      {halfL + 0.24f, 0.085f, halfD + 0.28f}, true, 0.86f);
    chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
    chrom.orientedBox(f.pt(0.0f, roofY + 0.16f, halfD + 0.34f), f.fwd, f.up, f.right,
                      {halfL + 0.24f, 0.018f, 0.028f}, false, 0.96f);
    chrom.orientedBox(f.pt(0.0f, roofY + 0.16f, -halfD - 0.18f), f.fwd, f.up, f.right,
                      {halfL + 0.24f, 0.018f, 0.028f}, false, 0.96f);

    // Interior transit bench
    wood.setColor({0.88f, 0.78f, 0.66f}, 1.0f);
    wood.setUVScale(0.75f);
    wood.orientedBox(f.pt(-0.25f, 0.46f, -halfD + 0.34f), f.fwd, f.up, f.right,
                     {halfL * 0.68f, 0.032f, 0.24f}, true, 0.84f);

    // Solid roof slab (high mn.y = 2.32 so skaters can roll underneath OR skate across the roof!)
    addRotatedSolid(w, pos + Vec3(0, roofY + 0.06f, 0), yaw, halfL + 0.24f, 0.11f, halfD + 0.28f, SURF_METAL);
    // Solid rear wall backing
    addRotatedSolid(w, f.pt(0.0f, 1.24f, -halfD), yaw, halfL, 1.24f, 0.14f, SURF_METAL);
    // Grindable roof edges (front & back!)
    w.addEdge({f.pt(-halfL - 0.20f, roofY + 0.17f, halfD + 0.34f),
               f.pt( halfL + 0.20f, roofY + 0.17f, halfD + 0.34f),
               {0, 1, 0}, EDGE_LEDGE, -1, -1});
    w.addEdge({f.pt(-halfL - 0.20f, roofY + 0.17f, -halfD - 0.18f),
               f.pt( halfL + 0.20f, roofY + 0.17f, -halfD - 0.18f),
               {0, 1, 0}, EDGE_LEDGE, -1, -1});
}

void addBollard(ParkBatcher& b, World& w, int cell,
                const Vec3& pos, float height, bool yellow) {
    int c = resolveCell(cell, pos.x, pos.z);
    auto& body  = b.get(c, yellow ? MAT_CURB_YELLOW : MAT_METAL_STEEL, true, LOD_DETAIL);
    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_DETAIL);

    body.setColor(yellow ? Vec3(1.0f, 0.96f, 0.88f) : Vec3(0.32f, 0.35f, 0.40f), 1.0f);
    body.setUVScale(1.0f);
    body.cylinder(pos, pos + Vec3(0, height - 0.08f, 0), 0.095f, 10, true);
    body.sphere(pos + Vec3(0, height - 0.08f, 0), 0.095f, 10, 6);

    chrom.setColor({0.95f, 0.96f, 0.98f}, 1.0f);
    chrom.cylinder(pos, pos + Vec3(0, 0.06f, 0), 0.125f, 10, true);
    chrom.cylinder(pos + Vec3(0, height - 0.24f, 0), pos + Vec3(0, height - 0.17f, 0), 0.100f, 10, true);

    w.addSolid({{pos.x - 0.12f, pos.y, pos.z - 0.12f},
                {pos.x + 0.12f, pos.y + height, pos.z + 0.12f}, SURF_METAL});
}

void addNewsstand(ParkBatcher& b, World& w, int cell,
                  const Vec3& pos, float yaw, const Vec3& accentColor) {
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_DETAIL);
    auto& glass = b.get(c, MAT_GLASS_TOWER, false, LOD_DETAIL);
    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_DETAIL);

    // Pedestal base
    steel.setColor({0.22f, 0.24f, 0.27f}, 1.0f);
    steel.setUVScale(1.0f);
    steel.orientedBox(f.pt(0, 0.14f, 0), f.fwd, f.up, f.right, {0.22f, 0.14f, 0.22f}, false, 0.70f);
    // Main colorful vending box
    steel.setColor(accentColor, 1.0f);
    steel.orientedBox(f.pt(0, 0.72f, 0), f.fwd, f.up, f.right, {0.28f, 0.44f, 0.24f}, true, 0.80f);
    // Front display window & chrome handle
    glass.setColor({0.88f, 0.92f, 0.96f}, 1.0f);
    glass.orientedBox(f.pt(0, 0.78f, 0.245f), f.fwd, f.up, f.right, {0.20f, 0.22f, 0.012f}, false, 0.95f);
    chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
    chrom.cylinder(f.pt(-0.16f, 0.50f, 0.26f), f.pt(0.16f, 0.50f, 0.26f), 0.016f, 6, true);

    addRotatedSolid(w, pos + Vec3(0, 0.58f, 0), yaw, 0.29f, 0.58f, 0.25f, SURF_METAL);
    w.addEdge({f.pt(-0.28f, 1.17f, 0.22f), f.pt(0.28f, 1.17f, 0.22f), {0, 1, 0}, EDGE_LEDGE, -1, -1});
}

void addShippingContainer(ParkBatcher& b, World& w, int cell,
                          const Vec3& pos, float yaw,
                          const Vec3& tint, float length, float width, float height,
                          bool addRoofEdges) {
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);
    auto& body  = b.get(c, MAT_CORRUGATED_METAL, true, LOD_OBSTACLE);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_OBSTACLE);

    const float halfL = length * 0.5f;
    const float halfW = width * 0.5f;

    // Corrugated main cargo box
    body.setColor(tint, 1.0f);
    body.setUVScale(0.42f);
    body.orientedBox(f.pt(0.0f, height * 0.5f, 0.0f), f.fwd, f.up, f.right,
                     {halfL - 0.08f, height * 0.5f - 0.04f, halfW - 0.04f}, false, 0.72f);

    // Structural perimeter frame beams & heavy ISO corner castings
    steel.setColor(tint * 0.78f, 1.0f);
    steel.setUVScale(0.55f);
    for (float sx : {-halfL + 0.09f, halfL - 0.09f}) {
        for (float sz : {-halfW + 0.08f, halfW - 0.08f}) {
            steel.orientedBox(f.pt(sx, height * 0.5f, sz), f.fwd, f.up, f.right,
                              {0.10f, height * 0.5f, 0.09f}, false, 0.74f);
        }
    }
    for (float sy : {0.09f, height - 0.09f}) {
        for (float sz : {-halfW + 0.06f, halfW - 0.06f}) {
            steel.orientedBox(f.pt(0.0f, sy, sz), f.fwd, f.up, f.right,
                              {halfL, 0.095f, 0.075f}, false, 0.80f);
        }
        for (float sx : {-halfL + 0.06f, halfL - 0.06f}) {
            steel.orientedBox(f.pt(sx, sy, 0.0f), f.fwd, f.up, f.right,
                              {0.075f, 0.095f, halfW}, false, 0.80f);
        }
    }

    // Twin cargo door vertical chrome lock bars at +fwd end
    chrom.setColor({0.88f, 0.90f, 0.94f}, 1.0f);
    for (float sz : {-0.52f, -0.20f, 0.20f, 0.52f}) {
        chrom.cylinder(f.pt(halfL + 0.01f, 0.16f, sz), f.pt(halfL + 0.01f, height - 0.16f, sz), 0.022f, 6, true);
    }

    // Solid roof + collision box
    addRotatedSolid(w, pos + Vec3(0, height * 0.5f, 0), yaw, halfL, height * 0.5f, halfW, SURF_METAL);

    if (addRoofEdges) {
        float yTop = height + 0.015f;
        Vec3 c0 = f.pt(-halfL, yTop, -halfW);
        Vec3 c1 = f.pt( halfL, yTop, -halfW);
        Vec3 c2 = f.pt( halfL, yTop,  halfW);
        Vec3 c3 = f.pt(-halfL, yTop,  halfW);
        w.addEdge({c0, c1, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        w.addEdge({c3, c2, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        w.addEdge({c0, c3, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        w.addEdge({c1, c2, {0, 1, 0}, EDGE_LEDGE, -1, -1});
    }
}

void addLifeguardTower(ParkBatcher& b, World& w, int cell,
                       const Vec3& pos, float yaw) {
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);
    auto& wood  = b.get(c, MAT_WOOD_SLAT, true, LOD_OBSTACLE);
    auto& paint = b.get(c, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);
    auto& glass = b.get(c, MAT_GLASS_TOWER, false, LOD_OBSTACLE);
    auto& red   = b.get(c, MAT_CURB_RED, true, LOD_DETAIL);

    const float deckY = 2.45f;
    const float deckHX = 2.1f, deckHZ = 2.0f;

    // 4 heavy weathered timber stilts + cross X-bracing
    wood.setColor({0.78f, 0.70f, 0.58f}, 1.0f);
    wood.setUVScale(0.65f);
    for (float sx : {-1.65f, 1.65f}) {
        for (float sz : {-1.55f, 1.55f}) {
            wood.orientedBox(f.pt(sx, deckY * 0.5f, sz), f.fwd, f.up, f.right,
                             {0.11f, deckY * 0.5f, 0.11f}, false, 0.72f);
        }
    }
    // Cross diagonal stilt braces
    wood.cylinder(f.pt(-1.65f, 0.3f, -1.55f), f.pt( 1.65f, deckY - 0.1f, -1.55f), 0.055f, 6, false);
    wood.cylinder(f.pt( 1.65f, 0.3f, -1.55f), f.pt(-1.65f, deckY - 0.1f, -1.55f), 0.055f, 6, false);
    wood.cylinder(f.pt(-1.65f, 0.3f,  1.55f), f.pt( 1.65f, deckY - 0.1f,  1.55f), 0.055f, 6, false);
    wood.cylinder(f.pt( 1.65f, 0.3f,  1.55f), f.pt(-1.65f, deckY - 0.1f,  1.55f), 0.055f, 6, false);

    // Timber observation deck & perimeter safety rails
    wood.setColor({0.88f, 0.80f, 0.68f}, 1.0f);
    wood.orientedBox(f.pt(0.0f, deckY, 0.0f), f.fwd, f.up, f.right, {deckHX, 0.11f, deckHZ}, true, 0.85f);
    // Perimeter rail beams
    paint.setColor({0.95f, 0.97f, 0.99f}, 1.0f);
    paint.setUVScale(0.5f);
    for (float sz : {-deckHZ + 0.08f, deckHZ - 0.08f}) {
        paint.orientedBox(f.pt(0.0f, deckY + 0.92f, sz), f.fwd, f.up, f.right, {deckHX, 0.045f, 0.045f}, true, 0.95f);
    }
    paint.orientedBox(f.pt(deckHX - 0.08f, deckY + 0.92f, 0.0f), f.fwd, f.up, f.right, {0.045f, 0.045f, deckHZ}, true, 0.95f);

    // Iconic California coastal blue-and-white lifeguard cabin
    paint.setColor({0.26f, 0.60f, 0.86f}, 1.0f); // Pacific lifeguard blue lower wainscot
    paint.orientedBox(f.pt(-0.25f, deckY + 0.65f, 0.0f), f.fwd, f.up, f.right, {1.25f, 0.56f, 1.25f}, false, 0.84f);
    // Wrap-around dark tinted observation windows
    glass.setColor({0.35f, 0.52f, 0.66f}, 1.0f);
    glass.setUVScale(0.4f);
    glass.orientedBox(f.pt(-0.25f, deckY + 1.62f, 0.0f), f.fwd, f.up, f.right, {1.20f, 0.48f, 1.20f}, false, 0.92f);
    // White corner posts & pitched overhanging roof
    paint.setColor({0.96f, 0.97f, 0.98f}, 1.0f);
    for (float sx : {-1.48f, 0.98f}) {
        for (float sz : {-1.23f, 1.23f}) {
            paint.orientedBox(f.pt(sx, deckY + 1.20f, sz), f.fwd, f.up, f.right, {0.08f, 1.15f, 0.08f}, false, 0.92f);
        }
    }
    paint.orientedBox(f.pt(-0.25f, deckY + 2.24f, 0.0f), f.fwd, f.up, f.right, {1.68f, 0.14f, 1.68f}, true, 0.92f);
    paint.orientedBox(f.pt(-0.25f, deckY + 2.48f, 0.0f), f.fwd, f.up, f.right, {1.10f, 0.14f, 1.10f}, true, 0.96f);

    // Red rescue buoy mounted on front deck railing
    red.setColor({0.96f, 0.18f, 0.14f}, 1.0f);
    red.capsule(f.pt(deckHX - 0.06f, deckY + 0.56f, -0.35f), f.pt(deckHX - 0.06f, deckY + 0.56f, 0.35f), 0.085f, 8);

    // Side wooden entry ramp/stairs on -fwd side
    wood.bank(f.pt(-deckHX - 3.6f, 0.0f, 0.0f), f.fwd, 1.4f, 3.6f, deckY, true, false);

    addRotatedSolid(w, pos + Vec3(0, deckY * 0.5f, 0), yaw, deckHX, deckY * 0.5f, deckHZ, SURF_WOOD);
    addRotatedSolid(w, f.pt(-0.25f, deckY + 1.2f, 0.0f), yaw, 1.28f, 1.2f, 1.28f, SURF_WOOD);
}

void addBleachers(ParkBatcher& b, World& w, int cell,
                  const Vec3& pos, float yaw, float length, int rows, bool addGrind) {
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_OBSTACLE);
    auto& conc  = b.get(c, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);

    const float halfL = length * 0.5f;
    const int nRows = std::max(2, std::min(8, rows));
    const float stepD = 0.76f;
    const float stepH = 0.44f;
    const float totalD = nRows * stepD;
    const float totalH = nRows * stepH;

    // Stepped aluminum seating tiers + solid boxes + grindable front bench lips!
    chrom.setColor({0.88f, 0.90f, 0.94f}, 1.0f);
    chrom.setUVScale(0.6f);
    steel.setColor({0.28f, 0.32f, 0.38f}, 1.0f);
    steel.setUVScale(0.6f);
    conc.setColor({0.84f, 0.84f, 0.82f}, 1.0f);
    conc.setUVScale(0.4f);

    for (int r = 0; r < nRows; r++) {
        float yTop = (r + 1) * stepH;
        float zA = r * stepD;
        float zC = zA + stepD * 0.5f;

        // Concrete / galvanized riser understructure & bright aluminum seat plank
        conc.orientedBox(f.pt(0.0f, yTop * 0.5f - 0.03f, zC), f.fwd, f.up, f.right,
                         {halfL, yTop * 0.5f - 0.03f, stepD * 0.48f}, false, 0.72f);
        chrom.orientedBox(f.pt(0.0f, yTop - 0.025f, zA + 0.24f), f.fwd, f.up, f.right,
                          {halfL + 0.02f, 0.028f, 0.20f}, true, 0.96f);

        addRotatedSolid(w, f.pt(0.0f, yTop * 0.5f, zC), yaw, halfL, yTop * 0.5f, stepD * 0.5f, SURF_METAL);
        if (addGrind) {
            w.addEdge({f.pt(-halfL, yTop + 0.015f, zA + 0.04f),
                       f.pt( halfL, yTop + 0.015f, zA + 0.04f),
                       {0, 1, 0}, EDGE_LEDGE, -1, -1});
        }
    }

    // Back & side safety tubular guardrails along top bleacher row
    float zBack = totalD - 0.06f;
    for (float ry : {totalH + 0.55f, totalH + 1.08f}) {
        steel.cylinder(f.pt(-halfL, ry, zBack), f.pt(halfL, ry, zBack), 0.032f, 7, true);
    }
    int posts = std::max(3, (int)std::round(length / 2.8f));
    for (int i = 0; i <= posts; i++) {
        float px = lerpf(-halfL, halfL, i / (float)posts);
        steel.cylinder(f.pt(px, totalH, zBack), f.pt(px, totalH + 1.12f, zBack), 0.035f, 7, true);
    }
    // Side angled stringer guardrails
    for (float sx : {-halfL, halfL}) {
        steel.cylinder(f.pt(sx, stepH + 0.85f, 0.08f), f.pt(sx, totalH + 1.08f, zBack), 0.032f, 7, true);
    }
}

void addClocktower(ParkBatcher& b, World& w, int cell,
                   const Vec3& basePos, float height) {
    int c = resolveCell(cell, basePos.x, basePos.z);
    auto& brick  = b.get(c, MAT_BRICK, true, LOD_MACRO);
    auto& marble = b.get(c, MAT_MARBLE_PLAZA, true, LOD_MACRO);
    auto& glass  = b.get(c, MAT_GLASS_TOWER, false, LOD_MACRO);
    auto& steel  = b.get(c, MAT_METAL_STEEL, true, LOD_MACRO);
    auto& lamp   = b.get(c, MAT_METAL_CHROME, false, LOD_MACRO, true);

    float h = std::max(18.0f, height);
    float baseH = 1.6f;
    float shaftH = h * 0.64f;
    float belfryH = h * 0.16f;
    float spireH = h - baseH - shaftH - belfryH;

    // 1) Stepped limestone plinth base (with grindable outer step!)
    marble.setColor({0.95f, 0.92f, 0.86f}, 1.0f);
    marble.setUVScale(0.35f);
    marble.bevelBox({basePos.x, basePos.y + 0.35f, basePos.z}, {3.5f, 0.35f, 3.5f}, 0.04f, false, 0.74f);
    marble.bevelBox({basePos.x, basePos.y + 1.15f, basePos.z}, {2.9f, 0.45f, 2.9f}, 0.04f, false, 0.80f);

    // 2) Tall warm University terracotta brick shaft + limestone corner quoins
    float yShaft = basePos.y + baseH;
    brick.setColor({0.96f, 0.90f, 0.86f}, 1.0f);
    brick.setUVScale(0.32f);
    brick.bevelBox({basePos.x, yShaft + shaftH * 0.5f, basePos.z}, {2.35f, shaftH * 0.5f, 2.35f}, 0.08f, false, 0.76f);

    // Corner limestone pilasters + tall narrow glass lancet windows
    for (float sx : {-1.0f, 1.0f}) {
        for (float sz : {-1.0f, 1.0f}) {
            marble.box({basePos.x + sx * 2.28f, yShaft + shaftH * 0.5f, basePos.z + sz * 2.28f},
                       {0.26f, shaftH * 0.5f, 0.26f}, false, 0.86f);
        }
    }
    glass.setColor({0.42f, 0.58f, 0.74f}, 1.0f);
    glass.setUVScale(0.25f);
    glass.box({basePos.x, yShaft + shaftH * 0.55f, basePos.z + 2.38f}, {0.52f, shaftH * 0.28f, 0.05f}, false, 0.90f);
    glass.box({basePos.x, yShaft + shaftH * 0.55f, basePos.z - 2.38f}, {0.52f, shaftH * 0.28f, 0.05f}, false, 0.90f);
    glass.box({basePos.x + 2.38f, yShaft + shaftH * 0.55f, basePos.z}, {0.05f, shaftH * 0.28f, 0.52f}, false, 0.90f);
    glass.box({basePos.x - 2.38f, yShaft + shaftH * 0.55f, basePos.z}, {0.05f, shaftH * 0.28f, 0.52f}, false, 0.90f);

    // 3) Belfry & 4 Glowing Clock Faces
    float yBel = yShaft + shaftH;
    marble.box({basePos.x, yBel + 0.28f, basePos.z}, {2.65f, 0.28f, 2.65f}, false, 0.88f);
    brick.bevelBox({basePos.x, yBel + 0.55f + belfryH * 0.5f, basePos.z},
                   {2.20f, belfryH * 0.5f, 2.20f}, 0.06f, false, 0.84f);
    float clkY = yBel + 0.55f + belfryH * 0.52f;
    float clkR = 1.15f;
    lamp.setColor({1.0f, 0.95f, 0.80f}, 1.0f);
    steel.setColor({0.18f, 0.20f, 0.24f}, 1.0f);
    const Vec3 dirs[4] = {{0, 0, 1}, {0, 0, -1}, {1, 0, 0}, {-1, 0, 0}};
    for (const auto& d : dirs) {
        Vec3 fc = Vec3(basePos.x, clkY, basePos.z) + d * 2.24f;
        Vec3 rt = d.cross({0, 1, 0}).normalized();
        // Glowing warm clock dial disc + dark metal clock hands
        lamp.cylinder(fc - d * 0.04f, fc + d * 0.03f, clkR, 14, true);
        steel.cylinder(fc + d * 0.05f, fc + d * 0.05f + Vec3(0, clkR * 0.72f, 0), 0.055f, 6, true);
        steel.cylinder(fc + d * 0.05f, fc + d * 0.05f + rt * (clkR * 0.54f), 0.050f, 6, true);
    }

    // 4) Cornice & Tapered Copper-Slate Spire
    float yRoof = yBel + 0.55f + belfryH;
    marble.box({basePos.x, yRoof + 0.30f, basePos.z}, {2.55f, 0.30f, 2.55f}, false, 0.90f);
    steel.setColor({0.28f, 0.44f, 0.42f}, 1.0f); // oxidized campus copper-teal spire
    steel.cone({basePos.x, yRoof + 0.60f, basePos.z}, {basePos.x, yRoof + 0.60f + spireH, basePos.z}, 2.15f, 4, true);
    steel.cylinder({basePos.x, yRoof + 0.60f + spireH, basePos.z},
                   {basePos.x, yRoof + 2.40f + spireH, basePos.z}, 0.06f, 6, true);

    // Solid plinth & tower collision + 4 perimeter grind edges on low marble step
    w.addSolid({{basePos.x - 3.5f, basePos.y, basePos.z - 3.5f},
                {basePos.x + 3.5f, basePos.y + 0.70f, basePos.z + 3.5f}, SURF_CONCRETE});
    w.addSolid({{basePos.x - 2.9f, basePos.y, basePos.z - 2.9f},
                {basePos.x + 2.9f, basePos.y + h, basePos.z + 2.9f}, SURF_CONCRETE});
    float ey = basePos.y + 0.715f;
    w.addEdge({{basePos.x - 3.5f, ey, basePos.z - 3.5f}, {basePos.x + 3.5f, ey, basePos.z - 3.5f}, {0,1,0}, EDGE_LEDGE, -1, -1});
    w.addEdge({{basePos.x - 3.5f, ey, basePos.z + 3.5f}, {basePos.x + 3.5f, ey, basePos.z + 3.5f}, {0,1,0}, EDGE_LEDGE, -1, -1});
    w.addEdge({{basePos.x - 3.5f, ey, basePos.z - 3.5f}, {basePos.x - 3.5f, ey, basePos.z + 3.5f}, {0,1,0}, EDGE_LEDGE, -1, -1});
    w.addEdge({{basePos.x + 3.5f, ey, basePos.z - 3.5f}, {basePos.x + 3.5f, ey, basePos.z + 3.5f}, {0,1,0}, EDGE_LEDGE, -1, -1});
}

void addSkateShopFacade(ParkBatcher& b, World& w, int cell,
                        const Vec3& pos, float yaw, float width, float height) {
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);
    auto& brick = b.get(c, MAT_BRICK, true, LOD_MACRO);
    auto& conc  = b.get(c, MAT_ARCH_CONCRETE, true, LOD_MACRO);
    auto& glass = b.get(c, MAT_GLASS_TOWER, false, LOD_MACRO);
    auto& sign  = b.get(c, MAT_SIGN_SKATESHOP, true, LOD_MACRO);
    auto& red   = b.get(c, MAT_CURB_RED, true, LOD_OBSTACLE);
    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_OBSTACLE);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);

    const float halfW = width * 0.5f;
    const float depth = 6.8f;
    const float halfD = depth * 0.5f;

    // Main two-story Carverton Skate Shop building volume (centered behind front facade at -right * halfD)
    brick.setColor({0.92f, 0.84f, 0.78f}, 1.0f);
    brick.setUVScale(0.35f);
    brick.orientedBox(f.pt(0.0f, height * 0.5f, -halfD), f.fwd, f.up, f.right,
                      {halfW, height * 0.5f, halfD}, false, 0.74f);

    // Architectural cornice & ground-floor concrete pilasters
    conc.setColor({0.90f, 0.88f, 0.84f}, 1.0f);
    conc.setUVScale(0.32f);
    conc.orientedBox(f.pt(0.0f, height + 0.28f, -halfD), f.fwd, f.up, f.right,
                     {halfW + 0.25f, 0.28f, halfD + 0.25f}, false, 0.88f);
    for (float sx : {-halfW + 0.35f, -1.6f, 1.6f, halfW - 0.35f}) {
        conc.orientedBox(f.pt(sx, 1.85f, 0.08f), f.fwd, f.up, f.right,
                         {0.34f, 1.85f, 0.16f}, false, 0.78f);
    }

    // Large reflective street-level skate display windows + recessed center entry
    glass.setColor({0.58f, 0.76f, 0.88f}, 1.0f);
    glass.setUVScale(0.28f);
    float winW = std::max(1.2f, (halfW - 2.2f) * 0.5f);
    glass.orientedBox(f.pt(-1.9f - winW, 1.65f, 0.04f), f.fwd, f.up, f.right, {winW, 1.30f, 0.05f}, false, 0.88f);
    glass.orientedBox(f.pt( 1.9f + winW, 1.65f, 0.04f), f.fwd, f.up, f.right, {winW, 1.30f, 0.05f}, false, 0.88f);
    // Recessed front double-door glass
    glass.setColor({0.35f, 0.46f, 0.56f}, 1.0f);
    glass.orientedBox(f.pt(0.0f, 1.35f, -0.02f), f.fwd, f.up, f.right, {1.15f, 1.32f, 0.04f}, false, 0.82f);
    // Second-story loft windows
    glass.setColor({0.50f, 0.68f, 0.82f}, 1.0f);
    for (float wx : {-halfW * 0.58f, 0.0f, halfW * 0.58f}) {
        glass.orientedBox(f.pt(wx, height - 1.55f, 0.06f), f.fwd, f.up, f.right, {1.25f, 0.95f, 0.06f}, false, 0.90f);
    }

    // Prominent un-mirrored Carverton Skate Shop Storefront Signboard (MAT_SIGN_SKATESHOP!)
    const float signW = std::min(width * 0.62f, 8.2f);
    const float signH = 1.95f;
    const float signY0 = 3.55f;
    steel.setColor({0.18f, 0.20f, 0.24f}, 1.0f);
    steel.orientedBox(f.pt(0.0f, signY0 + signH * 0.5f, 0.14f), f.fwd, f.up, f.right,
                      {signW * 0.52f, signH * 0.54f, 0.12f}, true, 0.88f);
    sign.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
    Vec3 sp0 = f.pt(-signW * 0.5f, signY0,          0.27f);
    Vec3 sp1 = f.pt( signW * 0.5f, signY0,          0.27f);
    Vec3 sp2 = f.pt( signW * 0.5f, signY0 + signH,  0.27f);
    Vec3 sp3 = f.pt(-signW * 0.5f, signY0 + signH,  0.27f);
    sign.quadUV(sp0, sp1, sp2, sp3, f.right, {0, 0}, {1, 0}, {1, 1}, {0, 1}, 0.96f, 0.96f, 1.0f, 1.0f);

    // Iconic red skateable storefront awning (+ chrome grindable front lip!)
    const float awnY = 3.10f;
    const float awnOut = 1.85f;
    red.setColor({0.90f, 0.24f, 0.18f}, 1.0f);
    red.setUVScale(0.55f);
    Vec3 awnUp = f.dir(0.0f, 0.96f, 0.28f);
    Vec3 awnR  = f.fwd.cross(awnUp).normalized();
    red.orientedBox(f.pt(0.0f, awnY + 0.12f, awnOut * 0.5f), f.fwd, awnUp, awnR,
                    {halfW - 0.15f, 0.08f, awnOut * 0.52f}, true, 0.88f);
    chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
    chrom.cylinder(f.pt(-halfW + 0.15f, awnY - 0.10f, awnOut), f.pt(halfW - 0.15f, awnY - 0.10f, awnOut), 0.032f, 8, true);

    // Solid building volume + high skateable awning slab + awning grind edge!
    addRotatedSolid(w, f.pt(0.0f, height * 0.5f, -halfD), yaw, halfW, height * 0.5f, halfD, SURF_CONCRETE);
    addRotatedSolid(w, f.pt(0.0f, awnY, awnOut * 0.5f), yaw, halfW - 0.15f, 0.14f, awnOut * 0.5f, SURF_METAL);
    w.addEdge({f.pt(-halfW + 0.15f, awnY - 0.07f, awnOut),
               f.pt( halfW - 0.15f, awnY - 0.07f, awnOut),
               {0, 1, 0}, EDGE_LEDGE, -1, -1});
}

// ============================================================================
// LIGHTING, FENCING & SIGNAGE
// ============================================================================

void addFloodlightTower(ParkBatcher& b, World& w, int cell,
                        const Vec3& basePos, float yaw, float height, bool registerLight) {
    int c = resolveCell(cell, basePos.x, basePos.z);
    LocalFrame f(basePos, yaw);
    auto& conc  = b.get(c, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    auto& lamp  = b.get(c, MAT_METAL_CHROME, false, LOD_DETAIL, true);

    conc.setColor({0.88f, 0.88f, 0.86f}, 1.0f);
    conc.setUVScale(0.6f);
    conc.cylinderTaper(basePos, basePos + Vec3(0, 0.95f, 0), 0.42f, 0.34f, 8, false, true);

    steel.setColor({0.34f, 0.37f, 0.42f}, 1.0f);
    steel.setUVScale(0.5f);
    Vec3 mastTop = basePos + Vec3(0, height, 0);
    steel.cylinderTaper(basePos + Vec3(0, 0.90f, 0), mastTop, 0.19f, 0.095f, 9, false, true);

    float barW = 1.65f;
    for (int row = 0; row < 2; row++) {
        float ry = height - 0.15f - row * 0.58f;
        Vec3 barL = f.pt(0.18f, ry, -barW * 0.5f);
        Vec3 barR = f.pt(0.18f, ry,  barW * 0.5f);
        steel.cylinder(barL, barR, 0.042f, 7, true);
        if (row == 1) {
            steel.cylinder(f.pt(0.0f, ry - 0.65f, 0.0f), f.pt(0.18f, ry, -barW * 0.38f), 0.028f, 6, false);
            steel.cylinder(f.pt(0.0f, ry - 0.65f, 0.0f), f.pt(0.18f, ry,  barW * 0.38f), 0.028f, 6, false);
        }
        Vec3 aimFwd = f.dir(0.90f, -0.44f, 0.0f);
        Vec3 aimUp  = f.right.cross(aimFwd).normalized();
        for (int k = -1; k <= 1; k++) {
            Vec3 lc = f.pt(0.28f, ry + 0.08f, k * 0.58f);
            steel.orientedBox(lc, aimFwd, aimUp, f.right, {0.13f, 0.14f, 0.21f}, true, 0.88f);
            lamp.setColor({1.0f, 0.94f, 0.80f}, 1.0f);
            Vec3 faceC = lc + aimFwd * 0.138f;
            Vec3 p0 = faceC - f.right * 0.18f - aimUp * 0.11f;
            Vec3 p1 = faceC + f.right * 0.18f - aimUp * 0.11f;
            Vec3 p2 = faceC + f.right * 0.18f + aimUp * 0.11f;
            Vec3 p3 = faceC - f.right * 0.18f + aimUp * 0.11f;
            lamp.quad(p0, p1, p2, p3, aimFwd, 0.36f, 0.22f);
        }
    }

    w.addSolid({{basePos.x - 0.38f, basePos.y, basePos.z - 0.38f},
                {basePos.x + 0.38f, basePos.y + 3.2f, basePos.z + 0.38f}, SURF_METAL});

    if (registerLight) {
        w.addFloodlight(f.pt(1.2f, height - 0.8f, 0.0f));
    }
}

void addStreetlight(ParkBatcher& b, World& w, int cell,
                    const Vec3& basePos, float yaw, float height, bool registerLight) {
    int c = resolveCell(cell, basePos.x, basePos.z);
    LocalFrame f(basePos, yaw);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_DETAIL);
    auto& lamp  = b.get(c, MAT_METAL_CHROME, false, LOD_DETAIL, true);

    steel.setColor({0.30f, 0.34f, 0.38f}, 1.0f);
    steel.setUVScale(0.7f);
    steel.cylinderTaper(basePos, basePos + Vec3(0, 0.65f, 0), 0.18f, 0.12f, 8, false, true);
    steel.cylinderTaper(basePos + Vec3(0, 0.60f, 0), basePos + Vec3(0, height - 0.7f, 0),
                        0.095f, 0.055f, 8, false, true);

    Vec3 prev = f.pt(0.0f, height - 0.7f, 0.0f);
    const int arcSegs = 4;
    for (int i = 1; i <= arcSegs; i++) {
        float t = i / (float)arcSegs;
        float a = t * (PI * 0.55f);
        Vec3 cur = f.pt(1.45f * (1.0f - std::cos(a)),
                        height - 0.7f + 0.95f * std::sin(a), 0.0f);
        steel.cylinder(prev, cur, lerpf(0.052f, 0.036f, t), 7, true);
        prev = cur;
    }
    steel.orientedBox(prev + f.fwd * 0.22f, f.fwd, f.up, f.right, {0.28f, 0.065f, 0.14f}, true, 0.90f);
    lamp.setColor({1.0f, 0.92f, 0.74f}, 1.0f);
    Vec3 lc = prev + f.fwd * 0.24f - Vec3(0, 0.072f, 0);
    lamp.quad(lc - f.fwd * 0.20f - f.right * 0.10f,
              lc + f.fwd * 0.20f - f.right * 0.10f,
              lc + f.fwd * 0.20f + f.right * 0.10f,
              lc - f.fwd * 0.20f + f.right * 0.10f, {0, -1, 0}, 0.4f, 0.2f);

    w.addSolid({{basePos.x - 0.18f, basePos.y, basePos.z - 0.18f},
                {basePos.x + 0.18f, basePos.y + 3.0f, basePos.z + 0.18f}, SURF_METAL});

    if (registerLight) {
        w.addFloodlight(lc - Vec3(0, 0.35f, 0));
    }
}

void addChainLinkFence(ParkBatcher& b, World& w, int cell,
                       const Vec3& a, const Vec3& cPos, float height, bool addSolidWall) {
    Vec3 mid = (a + cPos) * 0.5f;
    int c = resolveCell(cell, mid.x, mid.z);
    Vec3 diff = cPos - a;
    float len = diff.len();
    if (len < 0.2f) return;
    Vec3 dir = diff / len;
    Vec3 normal = dir.cross({0, 1, 0}).normalized();

    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_DETAIL);
    auto& conc  = b.get(c, MAT_ARCH_CONCRETE, true, LOD_DETAIL);
    auto& mesh  = b.get(c, MAT_CHAINLINK, false, LOD_DETAIL);

    chrom.setColor({0.84f, 0.87f, 0.90f}, 1.0f);
    chrom.setUVScale(1.0f);
    conc.setColor({0.82f, 0.82f, 0.80f}, 1.0f);

    chrom.cylinder(a + Vec3(0, height, 0),        cPos + Vec3(0, height, 0),        0.028f, 7, true);
    chrom.cylinder(a + Vec3(0, height * 0.5f, 0), cPos + Vec3(0, height * 0.5f, 0), 0.020f, 6, true);
    chrom.cylinder(a + Vec3(0, 0.08f, 0),         cPos + Vec3(0, 0.08f, 0),         0.018f, 6, true);

    int spans = std::max(1, (int)std::round(len / 3.5f));
    for (int i = 0; i <= spans; i++) {
        Vec3 p = a.lerp(cPos, i / (float)spans);
        chrom.cylinder(p, p + Vec3(0, height + 0.06f, 0), 0.036f, 7, true);
        conc.cylinder(p, p + Vec3(0, 0.10f, 0), 0.09f, 7, true);
    }

    mesh.setColor({0.90f, 0.93f, 0.96f}, 1.0f);
    mesh.setUVScale(1.25f);
    mesh.quad(a + Vec3(0, 0.08f, 0), cPos + Vec3(0, 0.08f, 0),
              cPos + Vec3(0, height, 0), a + Vec3(0, height, 0),
              normal, len, height - 0.08f, 0.85f, 0.85f, 1.0f, 1.0f);

    if (addSolidWall) {
        Vec3 mn = Vec3::vmin(a, cPos) - Vec3(0.12f, 0.0f, 0.12f);
        Vec3 mx = Vec3::vmax(a, cPos) + Vec3(0.12f, height, 0.12f);
        w.addSolid({mn, mx, SURF_METAL});
    }
}

void addSponsorBanner(ParkBatcher& b, int cell,
                      const Vec3& basePos, float yaw,
                      float bannerW, float bannerH, float poleH, MatId bannerMat) {
    int c = resolveCell(cell, basePos.x, basePos.z);
    LocalFrame f(basePos, yaw);
    auto& steel  = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    auto& banner = b.get(c, bannerMat, true, LOD_OBSTACLE);

    float hw = bannerW * 0.5f;
    float botY = std::max(0.4f, poleH - bannerH);

    steel.setColor({0.35f, 0.38f, 0.42f}, 1.0f);
    steel.cylinder(f.pt(-hw - 0.06f, 0.0f, 0.0f), f.pt(-hw - 0.06f, poleH + 0.15f, 0.0f), 0.048f, 7, true);
    steel.cylinder(f.pt( hw + 0.06f, 0.0f, 0.0f), f.pt( hw + 0.06f, poleH + 0.15f, 0.0f), 0.048f, 7, true);
    steel.cylinder(f.pt(-hw - 0.06f, poleH, 0.0f), f.pt( hw + 0.06f, poleH, 0.0f), 0.032f, 7, true);
    steel.cylinder(f.pt(-hw - 0.06f, botY,  0.0f), f.pt( hw + 0.06f, botY,  0.0f), 0.032f, 7, true);

    banner.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
    const int segs = 6;
    const float halfT = 0.008f;
    for (int i = 0; i < segs; i++) {
        float u0 = i / (float)segs, u1 = (i + 1) / (float)segs;
        float x0 = lerpf(-hw, hw, u0), x1 = lerpf(-hw, hw, u1);
        float w0 = std::sin(u0 * PI) * 0.10f * std::sin(u0 * TAU);
        float w1 = std::sin(u1 * PI) * 0.10f * std::sin(u1 * TAU);

        // Front face (+f.right): reads L-to-R!
        Vec3 p0 = f.pt(x0, botY,  w0 + halfT);
        Vec3 p1 = f.pt(x1, botY,  w1 + halfT);
        Vec3 p2 = f.pt(x1, poleH, w1 * 0.5f + halfT);
        Vec3 p3 = f.pt(x0, poleH, w0 * 0.5f + halfT);
        Vec3 n  = (p1 - p0).cross(p3 - p0).normalized();
        if (n.dot(f.right) < 0.0f) n = -n;
        banner.quadUV(p0, p1, p2, p3, n, {u0, 0.0f}, {u1, 0.0f}, {u1, 1.0f}, {u0, 1.0f},
                      0.92f, 0.92f, 1.0f, 1.0f);

        // Back face (-f.right): un-mirrored L-to-R!
        Vec3 q0 = f.pt(x1, botY,  w1 - halfT);
        Vec3 q1 = f.pt(x0, botY,  w0 - halfT);
        Vec3 q2 = f.pt(x0, poleH, w0 * 0.5f - halfT);
        Vec3 q3 = f.pt(x1, poleH, w1 * 0.5f - halfT);
        banner.quadUV(q0, q1, q2, q3, -n,
                      {1.0f - u1, 0.0f}, {1.0f - u0, 0.0f},
                      {1.0f - u0, 1.0f}, {1.0f - u1, 1.0f},
                      0.92f, 0.92f, 1.0f, 1.0f);
    }
}

void addPoleFlag(ParkBatcher& b, int cell,
                 const Vec3& basePos, float yaw, float poleH, MatId bannerMat) {
    int c = resolveCell(cell, basePos.x, basePos.z);
    LocalFrame f(basePos, yaw);
    auto& steel  = b.get(c, MAT_METAL_CHROME, true, LOD_DETAIL);
    auto& banner = b.get(c, bannerMat, false, LOD_DETAIL);

    steel.setColor({0.88f, 0.90f, 0.94f}, 1.0f);
    steel.cylinderTaper(basePos, basePos + Vec3(0, poleH, 0), 0.048f, 0.026f, 7, false, true);
    steel.sphere(basePos + Vec3(0, poleH + 0.04f, 0), 0.045f, 7, 5);
    steel.cylinder(f.pt(0, poleH - 0.10f, 0), f.pt(0.95f, poleH - 0.10f, 0), 0.020f, 6, true);

    banner.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
    const int segs = 5;
    const float halfT = 0.006f;
    float flagH = std::min(2.6f, poleH * 0.45f);
    float yTop = poleH - 0.12f;
    for (int i = 0; i < segs; i++) {
        float v0 = i / (float)segs, v1 = (i + 1) / (float)segs;
        float y0 = yTop - v0 * flagH;
        float y1 = yTop - v1 * flagH;
        float w0 = 0.92f * (1.0f - 0.22f * v0 * v0);
        float w1 = 0.92f * (1.0f - 0.22f * v1 * v1);
        float z0 = std::sin(v0 * PI * 1.5f) * 0.12f;
        float z1 = std::sin(v1 * PI * 1.5f) * 0.12f;

        Vec3 p0 = f.pt(0.05f, y1, z1 * 0.2f + halfT);
        Vec3 p1 = f.pt(w1,    y1, z1 + halfT);
        Vec3 p2 = f.pt(w0,    y0, z0 + halfT);
        Vec3 p3 = f.pt(0.05f, y0, z0 * 0.2f + halfT);
        banner.quadUV(p0, p1, p2, p3, f.right,
                      {0.0f, 1.0f - v1}, {1.0f, 1.0f - v1},
                      {1.0f, 1.0f - v0}, {0.0f, 1.0f - v0},
                      0.95f, 0.95f, 1.0f, 1.0f);

        Vec3 q0 = f.pt(w1,    y1, z1 - halfT);
        Vec3 q1 = f.pt(0.05f, y1, z1 * 0.2f - halfT);
        Vec3 q2 = f.pt(0.05f, y0, z0 * 0.2f - halfT);
        Vec3 q3 = f.pt(w0,    y0, z0 - halfT);
        banner.quadUV(q0, q1, q2, q3, -f.right,
                      {0.0f, 1.0f - v1}, {1.0f, 1.0f - v1},
                      {1.0f, 1.0f - v0}, {0.0f, 1.0f - v0},
                      0.95f, 0.95f, 1.0f, 1.0f);
    }
}

// ============================================================================
// COASTAL PALM TREES & DECIDUOUS PARK TREES
// ============================================================================

void addPalmTree(ParkBatcher& b, int cell,
                 const Vec3& basePos, float height, float leanYaw, float leanAmt,
                 unsigned seed) {
    int c = resolveCell(cell, basePos.x, basePos.z);
    auto& bark  = b.get(c, MAT_BARK, true, LOD_OBSTACLE);
    auto& frond = b.get(c, MAT_PALM_FROND, true, LOD_DETAIL);

    Vec3 leanDir = fwdFromYaw(leanYaw);
    const int segs = 8;
    bark.setColor({0.95f, 0.90f, 0.84f}, 1.0f);
    bark.setUVScale(0.75f);

    Vec3 prevPos = basePos;
    float prevR  = 0.28f + 0.04f * (height / 9.0f);

    for (int i = 1; i <= segs; i++) {
        float t = i / (float)segs;
        float curve = leanAmt * (t * t * (1.35f - 0.35f * t));
        Vec3 curPos = basePos + leanDir * curve + Vec3(0.0f, t * height, 0.0f);
        float baseR = lerpf(0.27f, 0.125f, std::pow(t, 0.72f));
        float flareR = baseR * 1.10f;
        bark.cylinderTaper(prevPos, curPos, prevR, flareR, 8, (i == 1), (i == segs));
        prevPos = curPos;
        prevR = baseR;
    }

    Vec3 crownPos = prevPos + Vec3(0, 0.14f, 0);
    bark.setColor({0.54f, 0.44f, 0.30f}, 1.0f);
    bark.sphere(prevPos + Vec3(0, 0.02f, 0), 0.22f, 8, 6);
    for (int k = 0; k < 3; k++) {
        float ca = (k / 3.0f) * TAU + randf(seed) * 0.5f;
        Vec3 cp = prevPos + Vec3(std::cos(ca) * 0.19f, -0.14f, std::sin(ca) * 0.19f);
        bark.sphere(cp, 0.095f, 6, 4);
    }

    struct Whorl { int count; float pitchStart; float dropAmt; float len; float width; Vec3 tint; float ao; };
    const Whorl whorls[3] = {
        {4,  0.14f, 1.35f, 2.75f, 0.90f, {0.78f, 0.88f, 0.68f}, 0.84f},
        {5,  0.48f, 1.05f, 2.95f, 0.94f, {0.92f, 1.00f, 0.82f}, 0.94f},
        {3,  0.92f, 0.62f, 2.25f, 0.78f, {1.00f, 1.05f, 0.88f}, 1.00f}
    };

    for (int wIdx = 0; wIdx < 3; wIdx++) {
        const auto& wh = whorls[wIdx];
        float phase = randf(seed) * TAU;
        for (int k = 0; k < wh.count; k++) {
            float yaw = phase + (k / (float)wh.count) * TAU + (randf(seed) - 0.5f) * 0.28f;
            Vec3 fd = fwdFromYaw(yaw);
            Vec3 rt = rightFromYaw(yaw);
            float fLen = wh.len * (0.88f + 0.24f * randf(seed)) * clampf(height / 8.5f, 0.75f, 1.25f);
            float fWid = wh.width * (0.90f + 0.20f * randf(seed));

            frond.setColor(wh.tint, wh.ao);
            const int fSegs = 4;
            Vec3 spine[5];
            for (int s = 0; s <= fSegs; s++) {
                float u = s / (float)fSegs;
                float rDist = u * fLen;
                float yArc  = rDist * std::sin(wh.pitchStart) - wh.dropAmt * (u * u * u);
                spine[s] = crownPos + fd * (rDist * std::cos(wh.pitchStart)) + Vec3(0, yArc, 0);
            }
            for (int s = 0; s < fSegs; s++) {
                float u0 = s / (float)fSegs;
                float u1 = (s + 1) / (float)fSegs;
                float w0 = fWid * (0.28f + 0.72f * std::sin(u0 * PI * 0.88f + 0.15f));
                float w1 = fWid * (0.28f + 0.72f * std::sin(u1 * PI * 0.88f + 0.15f));
                float droop0 = w0 * 0.26f;
                float droop1 = w1 * 0.26f;

                Vec3 tanDir = (spine[s + 1] - spine[s]).normalized();
                Vec3 upF = rt.cross(tanDir).normalized();
                if (upF.y < 0.0f) upF = -upF;

                Vec3 l0 = spine[s]     - rt * (w0 * 0.5f) - upF * droop0;
                Vec3 l1 = spine[s + 1] - rt * (w1 * 0.5f) - upF * droop1;
                Vec3 nL = (upF - rt * 0.28f).normalized();
                frond.quadUV(spine[s], spine[s + 1], l1, l0, nL,
                             {0.5f, u0}, {0.5f, u1}, {0.0f, u1}, {0.0f, u0},
                             0.88f, 0.94f, 1.0f, 0.96f);

                Vec3 r0 = spine[s]     + rt * (w0 * 0.5f) - upF * droop0;
                Vec3 r1 = spine[s + 1] + rt * (w1 * 0.5f) - upF * droop1;
                Vec3 nR = (upF + rt * 0.28f).normalized();
                frond.quadUV(spine[s], r0, r1, spine[s + 1], nR,
                             {0.5f, u0}, {1.0f, u0}, {1.0f, u1}, {0.5f, u1},
                             0.88f, 0.96f, 1.0f, 0.94f);
            }
        }
    }
}

void addDeciduousTree(ParkBatcher& b, int cell,
                      const Vec3& basePos, float scale, unsigned seed) {
    int c = resolveCell(cell, basePos.x, basePos.z);
    auto& bark = b.get(c, MAT_BARK, true, LOD_OBSTACLE);
    auto& leaf = b.get(c, MAT_FOLIAGE_LEAF, true, LOD_DETAIL);

    bark.setColor({0.90f, 0.86f, 0.80f}, 1.0f);
    bark.setUVScale(0.9f);

    float trunkH = 2.15f * scale;
    Vec3 bendOff((randf(seed) - 0.5f) * 0.16f * scale, 0.0f, (randf(seed) - 0.5f) * 0.16f * scale);
    Vec3 midPos  = basePos + Vec3(0, trunkH * 0.52f, 0) + bendOff * 0.5f;
    Vec3 forkPos = basePos + Vec3(0, trunkH, 0) + bendOff;

    bark.cylinderTaper(basePos, midPos,  0.22f * scale, 0.15f * scale, 8, false, false);
    bark.cylinderTaper(midPos,  forkPos, 0.15f * scale, 0.12f * scale, 8, false, true);

    std::vector<Vec3> crownNodes;
    crownNodes.push_back(forkPos + Vec3(0, 1.45f * scale, 0));

    const int nBranches = 5;
    float baseYaw = randf(seed) * TAU;
    for (int i = 0; i < nBranches; i++) {
        float yaw = baseYaw + (i / (float)nBranches) * TAU + (randf(seed) - 0.5f) * 0.35f;
        float pitch = 0.55f + randf(seed) * 0.42f;
        float bLen  = (1.15f + randf(seed) * 0.55f) * scale;
        Vec3 bDir(std::cos(yaw) * std::cos(pitch), std::sin(pitch), std::sin(yaw) * std::cos(pitch));
        Vec3 bStart = midPos.lerp(forkPos, 0.72f + 0.28f * (i % 2));
        Vec3 bEnd   = bStart + bDir * bLen;
        bark.cylinderTaper(bStart, bEnd, 0.085f * scale, 0.042f * scale, 6, false, true);
        crownNodes.push_back(bEnd);

        float yaw2 = yaw + (i % 2 == 0 ? 0.55f : -0.55f);
        Vec3 bDir2(std::cos(yaw2) * 0.65f, 0.76f, std::sin(yaw2) * 0.65f);
        Vec3 bEnd2 = bStart.lerp(bEnd, 0.55f) + bDir2 * (bLen * 0.68f);
        bark.cylinderTaper(bStart.lerp(bEnd, 0.55f), bEnd2, 0.052f * scale, 0.024f * scale, 5, false, true);
        crownNodes.push_back(bEnd2);
    }

    for (size_t k = 0; k < crownNodes.size(); k++) {
        const Vec3& cn = crownNodes[k];
        float hFrac = clampf((cn.y - (basePos.y + trunkH * 0.8f)) / (2.4f * scale), 0.0f, 1.0f);
        float cardR = ((k == 0) ? 1.18f : (0.82f + randf(seed) * 0.35f)) * scale;
        Vec3 tint(lerpf(0.76f, 1.04f, hFrac), lerpf(0.84f, 1.06f, hFrac), lerpf(0.70f, 0.90f, hFrac));
        float aoC = lerpf(0.72f, 1.0f, hFrac);
        leaf.setColor(tint, aoC);

        float aOff = randf(seed) * TAU;
        for (int p = 0; p < 3; p++) {
            float ang = aOff + p * (PI / 3.0f);
            float tilt = (p == 2) ? 0.55f : 0.25f;
            Vec3 rAxis(std::cos(ang), 0.0f, std::sin(ang));
            Vec3 fAxis(-std::sin(ang), 0.0f, std::cos(ang));
            Vec3 uAxis = (Vec3(0, 1, 0) * std::cos(tilt) + fAxis * std::sin(tilt)).normalized();
            Vec3 norm  = rAxis.cross(uAxis).normalized();
            if (norm.y < 0.0f) norm = (norm + Vec3(0, 0.65f, 0)).normalized();

            Vec3 p0 = cn - rAxis * cardR - uAxis * cardR;
            Vec3 p1 = cn + rAxis * cardR - uAxis * cardR;
            Vec3 p2 = cn + rAxis * cardR + uAxis * cardR;
            Vec3 p3 = cn - rAxis * cardR + uAxis * cardR;
            leaf.quadUV(p0, p1, p2, p3, norm, {0, 0}, {1, 0}, {1, 1}, {0, 1},
                        0.76f, 0.76f, 1.0f, 1.0f);
        }
    }
}

// ============================================================================
// MACRO ENVIRONMENT: EXPANDED SEAWALL, SKYLINE, RED BAY BRIDGE, HILLS & OCEAN
// ============================================================================

void addSeawallPromenade(ParkBatcher& b, World& w) {
    // Spans the entire 380m coast along Z = SEAWALL_Z (112.0), partitioned per spatial cell!
    // Leaves clean cutouts at:
    //   1) Wooden Boardwalk Pier entrance: X in [PIER_X0, PIER_X1] = [-28, +12]
    //   2) Sandy Beach & Lifeguard Tower:  X in [+26, +156] (low coastal steps instead of high wall)
    const float zWalk0 = WorldLayout::SEAWALL_Z;       // 112.0
    const float zWalk1 = WorldLayout::SEAWALL_Z + 3.4f;// 115.4
    const float zRail  = zWalk1 - 0.18f;

    struct Span { float x0, x1; bool hasRailing; bool hasWallDrop; };
    const Span spans[] = {
        {-194.0f, WorldLayout::PIER_X0, true,  true },  // West seawall & Waterfront Lot coast
        {WorldLayout::PIER_X0, WorldLayout::PIER_X1, false, true}, // Pier mouth (open deck entry!)
        {WorldLayout::PIER_X1,  26.0f, true,  true },  // Mid-coast seawall between Pier & Beach
        { 26.0f, 156.0f, false, false},                // Sandy Beach coast (low promenade curb!)
        {156.0f, 194.0f, true,  true }                 // East Bay Mega Park seawall overlook
    };

    for (const auto& sp : spans) {
        // Chunk by ~32m so every seawall piece lives in its own tight 95x75m spatial cell!
        const float step = 32.0f;
        for (float x = sp.x0; x < sp.x1 - 0.05f; x += step) {
            float xNext = std::min(x + step, sp.x1);
            float mx = 0.5f * (x + xNext);
            int cell = spatialCell(mx, zWalk0);

            auto& walk  = b.get(cell, MAT_CONCRETE_PLAZA, false, LOD_MACRO);
            auto& wall  = b.get(cell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
            walk.setColor({0.97f, 0.95f, 0.90f}, 1.0f);
            walk.setUVScale(0.20f);
            walk.bevelBoxMinMax({x, -0.15f, zWalk0}, {xNext, 0.08f, zWalk1}, 0.03f, false, 0.85f);

            if (sp.hasWallDrop) {
                wall.setColor({0.88f, 0.86f, 0.82f}, 1.0f);
                wall.setUVScale(0.32f);
                wall.boxMinMax({x, -2.2f, zWalk1 - 0.15f}, {xNext, 0.06f, zWalk1 + 0.55f}, false, 0.70f);
                for (float px = x + 4.0f; px <= xNext - 2.0f; px += 8.0f) {
                    wall.bevelBox({px, -1.05f, zWalk1 + 0.58f}, {0.42f, 1.15f, 0.28f}, 0.04f, false, 0.70f);
                }
            }

            if (sp.hasRailing) {
                auto& steel = b.get(cell, MAT_METAL_STEEL, true, LOD_DETAIL);
                auto& wood  = b.get(cell, MAT_WOOD_SLAT, true, LOD_DETAIL);
                auto& chrom = b.get(cell, MAT_METAL_CHROME, true, LOD_DETAIL);
                steel.setColor({0.28f, 0.32f, 0.36f}, 1.0f);
                wood.setColor({0.92f, 0.86f, 0.78f}, 1.0f);
                wood.setUVScale(0.6f);
                chrom.setColor({0.90f, 0.92f, 0.95f}, 1.0f);

                wood.bevelBoxMinMax({x, 1.04f, zRail - 0.055f}, {xNext, 1.11f, zRail + 0.055f}, 0.015f, true, 0.92f);
                for (float cy : {0.32f, 0.56f, 0.80f}) {
                    chrom.cylinder({x, cy, zRail}, {xNext, cy, zRail}, 0.012f, 6, false);
                }
                for (float px = x; px <= xNext + 0.01f; px += 4.0f) {
                    steel.bevelBox({px, 0.56f, zRail}, {0.045f, 0.48f, 0.045f}, 0.008f, false, 0.76f);
                }
                // Solid seawall safety rail keeps skaters from falling off non-pier seawall!
                w.addSolid({{x, 0.0f, zRail - 0.16f}, {xNext, 1.15f, zRail + 0.25f}, SURF_WOOD});
            }
        }
    }

    // Coastal palm tree avenue & decorative streetlamps along the seawall promenade
    unsigned sd = 777;
    int idx = 0;
    for (float px = -180.0f; px <= 184.0f; px += 18.0f, idx++) {
        // Keep the Pier entrance crystal-clear!
        if (px >= WorldLayout::PIER_X0 - 3.0f && px <= WorldLayout::PIER_X1 + 3.0f) continue;
        int cell = spatialCell(px, zWalk0);
        float h = 8.4f + randf(sd) * 3.8f;
        float leanYaw = 1.25f + (randf(sd) - 0.5f) * 1.0f;
        float leanAmt = 0.9f + randf(sd) * 1.1f;
        addPalmTree(b, cell, {px, 0.08f, zWalk0 + 1.55f}, h, leanYaw, leanAmt, sd + (unsigned)(idx * 17));
        if (idx % 2 == 0) {
            addStreetlight(b, w, cell, {px + 8.5f, 0.08f, zWalk0 + 0.65f}, -PI * 0.5f, 6.8f, false);
        }
    }
}

void addPortCarvertonSkyline(ParkBatcher& b) {
    const int cell = WorldLayout::CELL_SKYLINE;
    unsigned sd = 2026;

    const Vec3 glassPal[5] = {
        {0.58f, 0.76f, 0.92f},
        {0.52f, 0.72f, 0.78f},
        {0.82f, 0.76f, 0.68f},
        {0.46f, 0.58f, 0.74f},
        {0.72f, 0.80f, 0.86f}
    };
    const Vec3 pierPal[4] = {
        {0.86f, 0.83f, 0.78f},
        {0.74f, 0.76f, 0.80f},
        {0.84f, 0.78f, 0.70f},
        {0.62f, 0.66f, 0.72f}
    };

    // ---- 1) Expanded North Port Carverton Skyline Crescent (Z = -172..-262, cleanly outside [-190..190]x[-150..150]!) ----
    struct TowerSpec { float x, z, wx, wz, h; int style, gIdx, pIdx; };
    const TowerSpec heroTowers[] = {
        // Front downtown-north mid-to-high-rise skyline (Z = -175..-205)
        {-165, -184, 22, 18, 48, 0, 0, 0},
        {-132, -196, 24, 20, 66, 1, 1, 1},
        { -98, -180, 20, 18, 46, 2, 2, 2},
        { -64, -198, 24, 22, 82, 0, 0, 1},
        { -30, -186, 22, 18, 58, 2, 4, 0},
        {   4, -206, 26, 24, 102, 1, 0, 3}, // Port Carverton Landmark Spire Tower!
        {  38, -192, 22, 20, 76, 0, 1, 0},
        {  72, -204, 24, 22, 88, 1, 3, 1},
        { 106, -188, 22, 18, 62, 2, 2, 2},
        { 140, -198, 24, 20, 74, 0, 4, 0},
        { 176, -186, 22, 18, 54, 1, 1, 2},
        // Rear towering financial-district backdrop layer (Z = -225..-258)
        {-148, -236, 26, 22, 68, 1, 3, 1},
        {-112, -242, 26, 22, 84, 0, 0, 0},
        { -78, -246, 24, 22, 74, 2, 1, 3},
        { -42, -238, 28, 24, 96, 1, 4, 1},
        {  22, -252, 28, 24, 108, 0, 0, 1},
        {  56, -246, 26, 22, 86, 2, 2, 0},
        {  92, -240, 26, 22, 72, 1, 3, 3},
        { 128, -244, 24, 20, 66, 0, 1, 0},
        { 164, -234, 24, 20, 58, 2, 4, 2},
        // Foreground civic/campus low-rise urban transition (Z = -162..-168)
        {-114, -166, 20, 13, 22, 2, 2, 2},
        { -50, -166, 22, 14, 26, 2, 4, 0},
        {  18, -168, 24, 14, 28, 0, 1, 0},
        {  88, -166, 22, 14, 24, 2, 2, 2},
        { 152, -166, 20, 13, 22, 0, 0, 1},
        // Northeast Harbor Peninsula Skyline (East of Quarry, X = +215..+258)
        { 216, -126, 20, 18, 58, 0, 0, 0},
        { 238,  -94, 22, 20, 74, 1, 1, 1},
        { 256,  -56, 20, 18, 52, 2, 4, 2},
        { 222,  -48, 18, 16, 38, 0, 2, 0}
    };
    for (const auto& t : heroTowers) {
        addSkyscraperTower(b, cell, {t.x, -0.5f, t.z}, t.wx, t.wz, t.h,
                           glassPal[t.gIdx % 5], pierPal[t.pIdx % 4], t.style, sd);
    }

    // ---- 2) Iconic Red Port Carverton Suspension Bay Bridge (X = +248, Z = +10..+320!) ----
    auto& red   = b.getSkyline(MAT_CURB_RED);
    auto& steel = b.getSkyline(MAT_METAL_STEEL);
    auto& conc  = b.getSkyline(MAT_ARCH_CONCRETE);

    const float brX = 248.0f;
    const float brZ0 = 10.0f, brZ1 = 320.0f;
    const float deckY = 19.0f;
    const float pylonZs[2] = {105.0f, 228.0f};
    const float pylonH = 64.0f;

    conc.setColor({0.80f, 0.80f, 0.78f}, 1.0f);
    conc.setUVScale(0.12f);
    conc.boxMinMax({brX - 5.8f, deckY - 1.5f, brZ0}, {brX + 5.8f, deckY, brZ1}, false, 0.85f);
    steel.setColor({0.78f, 0.30f, 0.22f}, 1.0f);
    steel.boxMinMax({brX - 6.2f, deckY - 1.7f, brZ0}, {brX - 5.5f, deckY + 1.0f, brZ1}, false, 0.88f);
    steel.boxMinMax({brX + 5.5f, deckY - 1.7f, brZ0}, {brX + 6.2f, deckY + 1.0f, brZ1}, false, 0.88f);

    red.setColor({0.92f, 0.32f, 0.22f}, 1.0f);
    red.setUVScale(0.20f);
    for (float pz : pylonZs) {
        conc.box({brX, 0.5f, pz}, {9.5f, 3.2f, 4.8f}, false, 0.75f);
        for (float lx : {-6.5f, 6.5f}) {
            red.bevelBox({brX + lx, pylonH * 0.5f, pz}, {1.45f, pylonH * 0.5f, 1.85f}, 0.18f, false, 0.82f);
        }
        for (float sy : {16.5f, 34.0f, 49.0f, 61.5f}) {
            red.box({brX, sy, pz}, {6.5f, 1.45f, 1.35f}, false, 0.88f);
        }
    }

    steel.setColor({0.68f, 0.70f, 0.74f}, 1.0f);
    auto addCableSpan = [&](float zA, float yA, float zB, float yB, float sag, int segs) {
        for (float lx : {-6.5f, 6.5f}) {
            Vec3 prev(brX + lx, yA, zA);
            for (int i = 1; i <= segs; i++) {
                float t = i / (float)segs;
                float z = lerpf(zA, zB, t);
                float y = lerpf(yA, yB, t) - sag * 4.0f * t * (1.0f - t);
                Vec3 cur(brX + lx, y, z);
                steel.cylinder(prev, cur, 0.32f, 6, false);
                if (i < segs && (i % 2 == 0)) {
                    steel.cylinder({brX + lx, deckY, z}, cur, 0.11f, 5, false);
                }
                prev = cur;
            }
        }
    };
    addCableSpan(brZ0, deckY + 1.0f, pylonZs[0], pylonH - 1.5f, 13.0f, 10);
    addCableSpan(pylonZs[0], pylonH - 1.5f, pylonZs[1], pylonH - 1.5f, 36.0f, 14);
    addCableSpan(pylonZs[1], pylonH - 1.5f, brZ1, deckY + 1.0f, 13.0f, 10);

    // ---- 3) Distant California Coastal Headland Hills & Mountain Ridge ----
    auto& hills = b.getSkyline(MAT_GRASS);
    hills.setUVScale(0.035f);

    auto addHill = [&](const Vec3& center, float rx, float ry, float rz, const Vec3& tint) {
        hills.setColor(tint, 1.0f);
        const int segA = 14, segR = 4;
        unsigned base0 = (unsigned)hills.v.size();
        for (int j = 0; j <= segR; j++) {
            float u = j / (float)segR;
            float h = std::cos(u * PI * 0.5f);
            h = h * h * (1.5f - 0.5f * h);
            float rad = std::sin(u * PI * 0.5f);
            float ao = lerpf(1.0f, 0.78f, u);
            for (int i = 0; i <= segA; i++) {
                float a = (i / (float)segA) * TAU;
                float ridge = 1.0f + 0.14f * std::sin(2.0f * a + center.x * 0.05f)
                                   + 0.08f * std::cos(3.0f * a + center.z * 0.04f);
                float ca = std::cos(a), sa = std::sin(a);
                Vec3 p(center.x + ca * rx * rad * ridge,
                       center.y + h * ry,
                       center.z + sa * rz * rad * ridge);
                Vec3 n = Vec3(ca * rad / std::max(rx, 1.0f),
                              1.4f / std::max(ry, 1.0f),
                              sa * rad / std::max(rz, 1.0f)).normalized();
                hills.vert(p, n, p.x * 0.03f, -p.z * 0.03f, ao);
            }
        }
        for (int j = 0; j < segR; j++) {
            for (int i = 0; i < segA; i++) {
                unsigned a0 = base0 + j * (segA + 1) + i;
                unsigned a1 = a0 + 1;
                unsigned b0 = a0 + (segA + 1);
                unsigned b1 = b0 + 1;
                hills.triFacing(a0, a1, b1, {0, 1, 0});
                hills.triFacing(a0, b1, b0, {0, 1, 0});
            }
        }
    };

    // West coastal mountain ridge framing Observatory Hill (X = -255..-310)
    addHill({-268, -1.5f, -120}, 95, 64, 105, {0.62f, 0.70f, 0.52f});
    addHill({-282, -1.5f,  -15}, 90, 52,  98, {0.68f, 0.72f, 0.54f});
    addHill({-274, -1.5f,   76}, 85, 34,  74, {0.72f, 0.74f, 0.56f});
    // Far-north rolling Port Carverton foothills behind skyline (Z = -310)
    addHill({ -95, -1.5f, -312}, 165, 76, 86, {0.58f, 0.68f, 0.56f});
    addHill({  95, -1.5f, -318}, 180, 82, 92, {0.60f, 0.69f, 0.58f});
    // Distant East Bay coastal headlands across the red Suspension Bridge
    addHill({ 340, -1.5f,  60}, 105, 48, 125, {0.68f, 0.73f, 0.56f});
    addHill({ 350, -1.5f, 290}, 110, 42, 105, {0.62f, 0.68f, 0.58f});

    // Outer ground apron seamlessly framing North & West playable bounds (zero horizon void!)
    auto& apron = b.getSkyline(MAT_GRASS);
    apron.setColor({0.76f, 0.80f, 0.68f}, 1.0f);
    apron.setUVScale(0.06f);
    apron.quad({-320, -0.45f, -310}, {285, -0.45f, -310},
               { 285, -0.45f, -149.5f}, {-320, -0.45f, -149.5f}, {0, 1, 0}, 605, 160.5f);
    apron.quad({-320, -0.45f, -150}, {-189.5f, -0.45f, -150},
               {-189.5f, -0.45f, 114}, {-320, -0.45f, 114}, {0, 1, 0}, 130.5f, 264);
}

void addOceanWater(World& w, const MaterialLibrary& lib) {
    auto buildOceanPatch = [&](float x0, float x1, float z0, float z1, int nx, int nz) {
        MeshBuilder mb;
        mb.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        float y = w.oceanY();
        const float uvS = 0.045f;
        for (int j = 0; j <= nz; j++) {
            float z = lerpf(z0, z1, j / (float)nz);
            for (int i = 0; i <= nx; i++) {
                float x = lerpf(x0, x1, i / (float)nx);
                mb.vert({x, y, z}, {0, 1, 0}, x * uvS, z * uvS, 1.0f);
            }
        }
        for (int j = 0; j < nz; j++) {
            for (int i = 0; i < nx; i++) {
                unsigned a0 = j * (nx + 1) + i;
                unsigned a1 = a0 + 1;
                unsigned b0 = a0 + (nx + 1);
                unsigned b1 = b0 + 1;
                mb.triFacing(a0, a1, b1, {0, 1, 0});
                mb.triFacing(a0, b1, b0, {0, 1, 0});
            }
        }
        DrawBatch batch;
        batch.matId = MAT_OCEAN_WATER;
        batch.mat = lib.get(MAT_OCEAN_WATER);
        batch.mat.isWater = true;
        batch.mat.castShadow = false;
        batch.castShadow = false;
        batch.castShadowFar = false;
        batch.lodTier = (uint8_t)LOD_MACRO;
        batch.cellId = (uint8_t)WorldLayout::CELL_SKYLINE;
        batch.model = Mat4::identity();
        batch.mesh = mb.build();
        batch.worldBounds = batch.mesh.bounds;
        w.addWaterBatch(std::move(batch));
    };

    // Split Pacific Ocean into 3 frustum-cullable coastal sectors + East Bay wrap!
    const float zStart = WorldLayout::OCEAN_START_Z; // 111.5
    buildOceanPatch(-460.0f,  -40.0f, zStart, 560.0f, 20, 20);
    buildOceanPatch( -40.0f,  220.0f, zStart, 560.0f, 20, 20);
    buildOceanPatch( 220.0f,  560.0f, zStart, 560.0f, 16, 20);
    // East Bay wrap east of Industrial Quarry & Super Ultra Mega Park
    buildOceanPatch( 190.0f,  560.0f, -170.0f, zStart, 16, 16);
}

void buildPortCarvertonBackdrop(WorldBuildContext& ctx, const MaterialLibrary& lib) {
    addSeawallPromenade(ctx.batcher, ctx.world);
    addPortCarvertonSkyline(ctx.batcher);
    addOceanWater(ctx.world, lib);
}

} // namespace world_props
