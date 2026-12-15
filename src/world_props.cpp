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

} // namespace

// Detailed Port Carverton California coastal skyscraper:
// ground-floor retail podium (MAT_STOREFRONT_1) + striped awnings (MAT_AWNING) +
// glass/stucco/terracotta curtain-wall shaft + structural piers + recessed cornice setbacks +
// rooftop water towers, helipads, billboards & spires.
void addSkyscraperTower(ParkBatcher& b, int cell,
                        const Vec3& basePos, float wX, float wZ, float totalH,
                        const Vec3& glassTint, const Vec3& pierTint,
                        int style, unsigned& seed) {
    auto& glass = b.get(cell, MAT_GLASS_TOWER, false, LOD_MACRO);
    auto& conc  = b.get(cell, MAT_ARCH_CONCRETE, false, LOD_MACRO);
    auto& brick = b.get(cell, MAT_BRICK, false, LOD_MACRO);
    auto& steel = b.get(cell, MAT_METAL_STEEL, false, LOD_MACRO);
    auto& store = b.get(cell, MAT_STOREFRONT_1, false, LOD_MACRO);
    auto& awn   = b.get(cell, MAT_AWNING, false, LOD_MACRO);

    float retailH = clampf(totalH * 0.10f, 4.4f, 6.2f);
    float podiumH = clampf(totalH * 0.18f, retailH + 1.8f, 11.5f);
    float mainH   = totalH * (style == 0 ? 0.58f : (style == 1 ? 0.68f : 0.54f));
    float topH    = std::max(4.5f, totalH - podiumH - mainH);

    const float podHX = wX * 0.55f;
    const float podHZ = wZ * 0.55f;

    // 1) Ground-floor California Retail Podium (MAT_STOREFRONT_1 on street-facing walls + MAT_AWNING!)
    MeshBuilder& podMB = (style == 2) ? brick : conc;
    Vec3 podCol = (style == 2) ? Vec3(0.92f, 0.80f, 0.72f) : (pierTint * Vec3(1.03f, 1.00f, 0.95f));
    podMB.setColor(podCol, 1.0f);
    podMB.setUVScale(0.22f);
    podMB.bevelBox({basePos.x, basePos.y + podiumH * 0.5f, basePos.z},
                   {podHX, podiumH * 0.5f, podHZ}, 0.22f, false, 0.72f);

    // Street-level retail storefront elevation panels (V in [0,1] single-story, integer U tiles!)
    store.setColor({1.0f, 0.98f, 0.94f}, 1.0f);
    float uTilesX = std::max(2.0f, std::round((podHX * 2.0f) / 6.0f));
    float uTilesZ = std::max(2.0f, std::round((podHZ * 2.0f) / 6.0f));
    float ry0 = basePos.y + 0.15f;
    float ry1 = basePos.y + retailH;
    // South face (+Z, facing playable Port Carverton districts!)
    store.quadUV({basePos.x - podHX + 0.25f, ry0, basePos.z + podHZ + 0.04f},
                 {basePos.x + podHX - 0.25f, ry0, basePos.z + podHZ + 0.04f},
                 {basePos.x + podHX - 0.25f, ry1, basePos.z + podHZ + 0.04f},
                 {basePos.x - podHX + 0.25f, ry1, basePos.z + podHZ + 0.04f},
                 {0, 0, 1}, {0, 0}, {uTilesX, 0}, {uTilesX, 1}, {0, 1},
                 0.82f, 0.82f, 1.0f, 1.0f);
    // West face (-X, visible from East Bay / Observatory perspectives)
    store.quadUV({basePos.x - podHX - 0.04f, ry0, basePos.z - podHZ + 0.25f},
                 {basePos.x - podHX - 0.04f, ry0, basePos.z + podHZ - 0.25f},
                 {basePos.x - podHX - 0.04f, ry1, basePos.z + podHZ - 0.25f},
                 {basePos.x - podHX - 0.04f, ry1, basePos.z - podHZ + 0.25f},
                 {-1, 0, 0}, {0, 0}, {uTilesZ, 0}, {uTilesZ, 1}, {0, 1},
                 0.82f, 0.82f, 1.0f, 1.0f);
    // East face (+X)
    store.quadUV({basePos.x + podHX + 0.04f, ry0, basePos.z + podHZ - 0.25f},
                 {basePos.x + podHX + 0.04f, ry0, basePos.z - podHZ + 0.25f},
                 {basePos.x + podHX + 0.04f, ry1, basePos.z - podHZ + 0.25f},
                 {basePos.x + podHX + 0.04f, ry1, basePos.z + podHZ - 0.25f},
                 {1, 0, 0}, {0, 0}, {uTilesZ, 0}, {uTilesZ, 1}, {0, 1},
                 0.82f, 0.82f, 1.0f, 1.0f);

    // Striped coastal retail awnings overhanging the South street-facing storefront
    const Vec3 awnTints[4] = {
        {0.96f, 0.96f, 0.96f}, // crisp coastal teal/cream original
        {1.00f, 0.88f, 0.82f}, // warm terracotta sunset
        {0.86f, 0.96f, 0.98f}, // ocean-mist cyan
        {0.98f, 0.94f, 0.82f}  // golden sand
    };
    awn.setColor(awnTints[(style + (int)(randf(seed) * 4.0f)) % 4], 1.0f);
    float awnYTop = basePos.y + retailH * 0.74f;
    float awnYBot = awnYTop - 0.65f;
    float awnOut  = 1.85f;
    float awnW    = (podHX - 0.45f) * 2.0f;
    Vec3 an = Vec3(0.0f, awnOut, 0.65f).normalized();
    awn.quadUV({basePos.x - podHX + 0.45f, awnYBot, basePos.z + podHZ + awnOut},
               {basePos.x + podHX - 0.45f, awnYBot, basePos.z + podHZ + awnOut},
               {basePos.x + podHX - 0.45f, awnYTop, basePos.z + podHZ + 0.05f},
               {basePos.x - podHX + 0.45f, awnYTop, basePos.z + podHZ + 0.05f},
               an, {0.0f, 0.0f}, {awnW * 0.22f, 0.0f}, {awnW * 0.22f, 0.85f}, {0.0f, 0.85f},
               0.88f, 0.88f, 1.0f, 1.0f);

    // Projecting stepped podium cornice ledge
    conc.setColor(pierTint * 1.08f, 1.0f);
    conc.setUVScale(0.24f);
    conc.box({basePos.x, basePos.y + podiumH + 0.38f, basePos.z},
             {podHX + 0.55f, 0.38f, podHZ + 0.55f}, false, 0.88f);

    // 2) Main glass curtain-wall & coastal stucco/terracotta shaft
    float shaftY0 = basePos.y + podiumH + 0.72f;
    float shaftH  = mainH;
    glass.setColor(glassTint, 1.0f);
    glass.setUVScale(0.14f);
    glass.box({basePos.x, shaftY0 + shaftH * 0.5f, basePos.z},
              {wX * 0.48f, shaftH * 0.5f, wZ * 0.48f}, false, 0.88f);

    MeshBuilder& pierMB = (style == 2) ? brick : conc;
    pierMB.setColor(style == 2 ? Vec3(0.90f, 0.78f, 0.68f) : pierTint, 1.0f);
    pierMB.setUVScale(0.20f);
    float pierW = clampf(std::min(wX, wZ) * 0.09f, 0.70f, 1.50f);
    // Corner piers + mid-facade vertical mullions
    for (float sx : {-1.0f, 1.0f}) {
        for (float sz : {-1.0f, 1.0f}) {
            pierMB.box({basePos.x + sx * (wX * 0.47f), shaftY0 + shaftH * 0.5f, basePos.z + sz * (wZ * 0.47f)},
                       {pierW * 0.55f, shaftH * 0.5f + 0.3f, pierW * 0.55f}, false, 0.84f);
        }
    }
    if (style != 1 && wX >= 20.0f) {
        for (float sz : {-1.0f, 1.0f}) {
            pierMB.box({basePos.x, shaftY0 + shaftH * 0.5f, basePos.z + sz * (wZ * 0.485f)},
                       {pierW * 0.38f, shaftH * 0.5f, pierW * 0.32f}, false, 0.86f);
        }
    }
    // Recessed architectural spandrel & cornice floor bands
    int bands = std::max(1, (int)(shaftH / 16.0f));
    for (int k = 1; k <= bands; k++) {
        float by = shaftY0 + (shaftH * k) / (float)(bands + 1);
        conc.setColor(pierTint * 1.04f, 1.0f);
        conc.box({basePos.x, by, basePos.z}, {wX * 0.515f, 0.52f, wZ * 0.515f}, false, 0.88f);
    }

    // 3) Architectural setback upper tier + recessed crown cornice
    float tierY0 = shaftY0 + shaftH;
    float tierWX = wX * (style == 1 ? 0.78f : 0.72f);
    float tierWZ = wZ * (style == 1 ? 0.78f : 0.74f);
    glass.setColor(glassTint * 1.08f, 1.0f);
    glass.setUVScale(0.14f);
    glass.box({basePos.x, tierY0 + topH * 0.5f, basePos.z},
              {tierWX * 0.48f, topH * 0.5f, tierWZ * 0.48f}, false, 0.92f);

    // Double stepped parapet crown cornice
    conc.setColor(pierTint * 1.08f, 1.0f);
    conc.setUVScale(0.22f);
    conc.box({basePos.x, tierY0 + topH + 0.40f, basePos.z},
             {tierWX * 0.52f, 0.40f, tierWZ * 0.52f}, false, 0.90f);
    conc.box({basePos.x, tierY0 + topH + 0.95f, basePos.z},
             {tierWX * 0.46f, 0.25f, tierWZ * 0.46f}, false, 0.94f);

    // 4) Rooftop penthouse, water towers, helipads, billboards & spires!
    float roofY = tierY0 + topH + 1.20f;
    steel.setColor({0.74f, 0.78f, 0.84f}, 1.0f);
    steel.setUVScale(0.35f);
    float pentW = tierWX * 0.34f, pentD = tierWZ * 0.34f, pentH = clampf(totalH * 0.06f, 2.2f, 5.2f);
    conc.setColor(pierTint * 0.92f, 1.0f);
    conc.bevelBox({basePos.x + tierWX * 0.08f, roofY + pentH * 0.5f, basePos.z - tierWZ * 0.06f},
                  {pentW * 0.5f, pentH * 0.5f, pentD * 0.5f}, 0.15f, false, 0.82f);

    float roofRoll = randf(seed);
    if (style == 2 && totalH < 66.0f) {
        // Classic cedar-stave rooftop water tower on coastal brick/terracotta mid-rises!
        auto& wood = b.get(cell, MAT_WOOD_SLAT, false, LOD_MACRO);
        wood.setColor({0.76f, 0.64f, 0.50f}, 1.0f);
        wood.setUVScale(0.5f);
        Vec3 wtPos(basePos.x - tierWX * 0.20f, roofY, basePos.z + tierWZ * 0.16f);
        for (float lx : {-0.9f, 0.9f}) {
            for (float lz : {-0.9f, 0.9f}) {
                steel.cylinder(wtPos + Vec3(lx, 0.0f, lz), wtPos + Vec3(lx * 0.85f, 2.6f, lz * 0.85f), 0.12f, 5, false);
            }
        }
        wood.cylinder(wtPos + Vec3(0, 2.5f, 0), wtPos + Vec3(0, 6.2f, 0), 1.45f, 10, true);
        steel.setColor({0.38f, 0.42f, 0.46f}, 1.0f);
        steel.cone(wtPos + Vec3(0, 6.2f, 0), wtPos + Vec3(0, 7.6f, 0), 1.62f, 10, true);
    } else if (totalH >= 74.0f) {
        // Raised architectural rooftop helipad deck with crisp H marking + spire!
        auto& pad = b.get(cell, MAT_MARBLE_PLAZA, false, LOD_MACRO);
        Vec3 hpC(basePos.x - tierWX * 0.14f, roofY + 0.55f, basePos.z + tierWZ * 0.12f);
        float hpR = std::min(tierWX, tierWZ) * 0.26f;
        steel.setColor({0.32f, 0.36f, 0.42f}, 1.0f);
        steel.cylinder(hpC - Vec3(0, 0.55f, 0), hpC, hpR, 12, true);
        pad.setColor({0.98f, 0.92f, 0.36f}, 1.0f);
        pad.box(hpC + Vec3(-hpR * 0.32f, 0.05f, 0.0f), {0.22f, 0.04f, hpR * 0.45f}, false, 1.0f);
        pad.box(hpC + Vec3( hpR * 0.32f, 0.05f, 0.0f), {0.22f, 0.04f, hpR * 0.45f}, false, 1.0f);
        pad.box(hpC + Vec3(0.0f,         0.05f, 0.0f), {hpR * 0.32f, 0.04f, 0.20f}, false, 1.0f);
    }

    // Rooftop coastal billboard facing South (+Z) on select front-row buildings!
    if (basePos.z > -385.0f && totalH >= 36.0f && totalH <= 96.0f && roofRoll > 0.42f) {
        MatId bbMat = (roofRoll > 0.70f) ? MAT_BANNER_1 : MAT_BANNER_2;
        auto& bb = b.get(cell, bbMat, false, LOD_MACRO);
        float bbW = std::min(tierWX * 0.76f, 14.5f);
        float bbH = bbW * 0.36f;
        float bbZ = basePos.z + tierWZ * 0.40f;
        steel.setColor({0.28f, 0.31f, 0.36f}, 1.0f);
        for (float bx : {-bbW * 0.38f, 0.0f, bbW * 0.38f}) {
            steel.cylinder({basePos.x + bx, roofY, bbZ - 0.25f},
                           {basePos.x + bx, roofY + bbH + 1.2f, bbZ - 0.25f}, 0.14f, 5, false);
        }
        steel.box({basePos.x, roofY + 1.2f + bbH * 0.5f, bbZ - 0.14f}, {bbW * 0.52f, bbH * 0.54f, 0.12f}, false, 0.85f);
        bb.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        bb.quadUV({basePos.x - bbW * 0.5f, roofY + 1.2f,       bbZ},
                  {basePos.x + bbW * 0.5f, roofY + 1.2f,       bbZ},
                  {basePos.x + bbW * 0.5f, roofY + 1.2f + bbH, bbZ},
                  {basePos.x - bbW * 0.5f, roofY + 1.2f + bbH, bbZ},
                  {0, 0, 1}, {0, 0}, {1, 0}, {1, 1}, {0, 1}, 0.96f, 0.96f, 1.0f, 1.0f);
    }

    if (totalH > 54.0f || randf(seed) > 0.62f) {
        float spireH = 8.0f + randf(seed) * 16.0f;
        Vec3 spBase(basePos.x + tierWX * 0.08f, roofY + pentH, basePos.z - tierWZ * 0.06f);
        steel.setColor({0.78f, 0.82f, 0.86f}, 1.0f);
        steel.cylinderTaper(spBase, spBase + Vec3(0, spireH, 0), 0.34f, 0.05f, 7, false, true);
        auto& lamp = b.get(cell, MAT_CURB_RED, false, LOD_MACRO, true);
        lamp.setColor({1.0f, 0.25f, 0.15f}, 1.0f);
        lamp.sphere(spBase + Vec3(0, spireH + 0.15f, 0), 0.30f, 7, 5);
    }
}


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
// V3 DENSE CALIFORNIA STREETSCAPE & SKATEABLE CITY PROPS
// ============================================================================

void addStorefrontBlock(WorldBuildContext& ctx, const Vec3& pos, float yaw,
                        float width, float depth, float height, int cell) {
    ParkBatcher& b = ctx.batcher;
    World& w = ctx.world;
    LocalFrame f(pos, yaw);

    float W = std::max(4.5f, width);
    float D = std::max(3.5f, depth);
    float H = std::max(4.2f, height);
    float halfW = W * 0.5f;
    float halfD = D * 0.5f;
    Vec3 massCenter = f.pt(0.0f, H * 0.5f, -halfD);
    int c = resolveCell(cell, massCenter.x, massCenter.z);

    // Deterministic warm coastal architectural variation by world position
    unsigned hSeed = (unsigned)(std::fabs(pos.x * 37.0f + pos.z * 73.0f) + 17.0f);
    int variant = (int)(hSeed % 4u);

    auto& store = b.get(c, MAT_STOREFRONT_1, true, LOD_MACRO);
    auto& awn   = b.get(c, MAT_AWNING, true, LOD_OBSTACLE);
    auto& conc  = b.get(c, MAT_ARCH_CONCRETE, true, LOD_MACRO);
    auto& brick = b.get(c, MAT_BRICK, true, LOD_MACRO);
    auto& glass = b.get(c, MAT_GLASS_TOWER, false, LOD_MACRO);
    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_OBSTACLE);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);

    const float retailH = std::min(H - 0.35f, 4.35f);

    // 1) Main building mass (warm California coastal stucco, terracotta brick, or travertine)
    MeshBuilder& upperMB = brick;
    const Vec3 wallPal[4] = {
        {0.92f, 0.74f, 0.66f}, // red brick
        {0.90f, 0.66f, 0.56f}, // deep terracotta brick
        {0.84f, 0.80f, 0.74f}, // pale sand brick
        {0.88f, 0.70f, 0.60f}  // warm clay brick
    };
    upperMB.setColor(wallPal[variant], 1.0f);
    upperMB.setUVScale(0.32f);
    upperMB.orientedBox(massCenter, f.fwd, f.up, f.right, {halfW, H * 0.5f, halfD}, false, 0.74f);

    // Side and rear walls: glazed bays with concrete sills so no face is a blank slab
    {
        glass.setColor({0.36f, 0.50f, 0.60f}, 1.0f);
        glass.setUVScale(0.30f);
        conc.setColor({0.90f, 0.88f, 0.84f}, 1.0f);
        const int rows = std::max(1, (int)std::floor((H - 1.2f) / 3.1f));
        auto bays = [&](float span, const Vec3& axis, const Vec3& out, const Vec3& origin) {
            int n = std::max(1, (int)std::floor((span - 1.0f) / 3.2f));
            for (int r = 0; r < rows; r++) {
                float wy = 1.9f + r * 3.1f;
                if (wy + 1.0f > H - 0.2f) break;
                for (int k = 0; k < n; k++) {
                    float u = (n == 1) ? 0.0f : lerpf(-span * 0.5f + 1.7f, span * 0.5f - 1.7f, k / (float)(n - 1));
                    Vec3 cpos = origin + axis * u + f.up * wy;
                    glass.orientedBox(cpos + out * 0.04f, axis, f.up, out, {0.80f, 0.90f, 0.05f}, false, 0.90f);
                    conc.orientedBox(cpos - f.up * 0.96f + out * 0.10f, axis, f.up, out, {0.92f, 0.08f, 0.12f}, true, 0.84f);
                }
            }
        };
        bays(W, f.fwd,   f.right * -1.0f, f.pt(0.0f, 0.0f, -D));
        bays(D, f.right, f.fwd,           f.pt(halfW, 0.0f, -halfD));
        bays(D, f.right, f.fwd * -1.0f,   f.pt(-halfW, 0.0f, -halfD));
    }

    // 2) Ground-floor Nano Banana Retail Storefront elevation (MAT_STOREFRONT_1, V in [0,1], integer U tiles!)
    store.setColor({1.0f, 0.98f, 0.95f}, 1.0f);
    float uTiles = std::max(1.0f, std::round(W / 5.4f));
    Vec3 sf0 = f.pt(-halfW + 0.08f, 0.02f,    0.035f);
    Vec3 sf1 = f.pt( halfW - 0.08f, 0.02f,    0.035f);
    Vec3 sf2 = f.pt( halfW - 0.08f, retailH,  0.035f);
    Vec3 sf3 = f.pt(-halfW + 0.08f, retailH,  0.035f);
    store.quadUV(sf0, sf1, sf2, sf3, f.right,
                 {0.0f, 0.0f}, {uTiles, 0.0f}, {uTiles, 1.0f}, {0.0f, 1.0f},
                 0.82f, 0.82f, 1.0f, 1.0f);

    // Architectural concrete end pilasters & horizontal beltline cornice above retail story
    conc.setColor({0.94f, 0.92f, 0.87f}, 1.0f);
    conc.setUVScale(0.36f);
    for (float sx : {-halfW + 0.24f, halfW - 0.24f}) {
        conc.orientedBox(f.pt(sx, retailH * 0.5f, 0.08f), f.fwd, f.up, f.right,
                         {0.26f, retailH * 0.5f, 0.12f}, false, 0.78f);
    }
    conc.orientedBox(f.pt(0.0f, retailH + 0.16f, 0.10f), f.fwd, f.up, f.right,
                     {halfW + 0.18f, 0.18f, 0.22f}, true, 0.88f);

    // 3) Striped California Coastal Fabric Awning (MAT_AWNING: width along U, slope run along V!)
    const Vec3 awnPal[4] = {
        {1.00f, 1.00f, 1.00f}, // vibrant original ocean-teal / cream / terracotta stripes
        {0.92f, 0.98f, 1.00f}, // coastal sea-breeze tint
        {1.00f, 0.90f, 0.82f}, // warm sunset terracotta tint
        {0.98f, 0.96f, 0.86f}  // golden sand canvas tint
    };
    awn.setColor(awnPal[variant], 1.0f);
    const float awnW = W - 0.65f;
    const float awnHW = awnW * 0.5f;
    const float awnYTop = std::min(retailH - 0.52f, 3.45f);
    const float awnYBot = awnYTop - 0.58f;
    const float awnOut  = 1.75f;
    const float awnU    = awnW * 0.30f;
    const float slopeL  = std::hypot(awnOut, awnYTop - awnYBot);
    const float awnV    = slopeL * 0.42f;

    Vec3 aTopL = f.pt(-awnHW, awnYTop, 0.05f);
    Vec3 aTopR = f.pt( awnHW, awnYTop, 0.05f);
    Vec3 aBotR = f.pt( awnHW, awnYBot, awnOut);
    Vec3 aBotL = f.pt(-awnHW, awnYBot, awnOut);
    Vec3 awnN  = (f.up * awnOut + f.right * (awnYTop - awnYBot)).normalized();
    // Top sloped awning fabric
    awn.quadUV(aBotL, aBotR, aTopR, aTopL, awnN,
               {0.0f, 0.0f}, {awnU, 0.0f}, {awnU, awnV}, {0.0f, awnV},
               0.88f, 0.88f, 1.0f, 1.0f);
    // Shaded underside of awning so skaters riding below see fabric, not hollow backs
    awn.quadUV(aBotR - Vec3(0, 0.015f, 0), aBotL - Vec3(0, 0.015f, 0),
               aTopL - Vec3(0, 0.015f, 0), aTopR - Vec3(0, 0.015f, 0), -awnN,
               {awnU, 0.0f}, {0.0f, 0.0f}, {0.0f, awnV}, {awnU, awnV},
               0.64f, 0.64f, 0.72f, 0.72f);
    // Front hanging valance flap (0.28m drop)
    const float valH = 0.28f;
    awn.quadUV(f.pt(-awnHW, awnYBot - valH, awnOut), f.pt(awnHW, awnYBot - valH, awnOut),
               aBotR, aBotL, f.right,
               {0.0f, 0.0f}, {awnU, 0.0f}, {awnU, 0.18f}, {0.0f, 0.18f},
               0.84f, 0.84f, 0.96f, 0.96f);
    // Triangular side gussets + dark steel diagonal support brackets
    Vec3 gBaseL = f.pt(-awnHW, awnYBot, 0.05f);
    Vec3 gBaseR = f.pt( awnHW, awnYBot, 0.05f);
    unsigned gl0 = awn.vert(gBaseL, -f.fwd, 0.0f, 0.0f, 0.78f);
    unsigned gl1 = awn.vert(aBotL,  -f.fwd, 0.5f, 0.0f, 0.84f);
    unsigned gl2 = awn.vert(aTopL,  -f.fwd, 0.0f, 0.4f, 0.94f);
    awn.triFacing(gl0, gl1, gl2, -f.fwd);
    unsigned gr0 = awn.vert(gBaseR, f.fwd, 0.0f, 0.0f, 0.78f);
    unsigned gr1 = awn.vert(aTopR,  f.fwd, 0.0f, 0.4f, 0.94f);
    unsigned gr2 = awn.vert(aBotR,  f.fwd, 0.5f, 0.0f, 0.84f);
    awn.triFacing(gr0, gr1, gr2, f.fwd);

    steel.setColor({0.22f, 0.25f, 0.29f}, 1.0f);
    int nBrk = std::max(2, (int)std::round(W / 4.2f) + 1);
    for (int i = 0; i < nBrk; i++) {
        float bx = lerpf(-awnHW + 0.15f, awnHW - 0.15f, i / (float)(nBrk - 1));
        steel.cylinder(f.pt(bx, awnYBot - 0.35f, 0.04f), f.pt(bx, awnYBot, awnOut - 0.10f), 0.022f, 6, true);
    }

    // 4) Upper story coastal apartment windows, concrete sills & parapet cornice (when H > 5.0m)
    if (H > 5.0f) {
        int upperFloors = std::max(1, (int)std::floor((H - retailH - 0.5f) / 3.1f));
        int winCols = std::max(2, (int)std::floor((W - 1.2f) / 3.0f));
        glass.setColor({0.42f, 0.60f, 0.74f}, 1.0f);
        glass.setUVScale(0.30f);
        conc.setColor({0.95f, 0.93f, 0.88f}, 1.0f);
        for (int fl = 0; fl < upperFloors; fl++) {
            float wy = retailH + 1.65f + fl * 3.0f;
            if (wy + 1.0f > H - 0.2f) break;
            for (int col = 0; col < winCols; col++) {
                float wx = (winCols == 1) ? 0.0f
                         : lerpf(-halfW + 1.65f, halfW - 1.65f, col / (float)(winCols - 1));
                glass.orientedBox(f.pt(wx, wy, 0.04f), f.fwd, f.up, f.right,
                                  {0.78f, 0.88f, 0.05f}, false, 0.90f);
                // Projecting stone window sill & header lintel
                conc.orientedBox(f.pt(wx, wy - 0.94f, 0.11f), f.fwd, f.up, f.right,
                                 {0.90f, 0.08f, 0.12f}, true, 0.84f);
                conc.orientedBox(f.pt(wx, wy + 0.94f, 0.09f), f.fwd, f.up, f.right,
                                 {0.88f, 0.07f, 0.10f}, true, 0.88f);
            }
        }
    }

    // Stepped rooftop parapet cornice + HVAC rooftop mechanical unit
    conc.setColor({0.94f, 0.91f, 0.85f}, 1.0f);
    conc.orientedBox(f.pt(0.0f, H + 0.26f, -halfD), f.fwd, f.up, f.right,
                     {halfW + 0.24f, 0.26f, halfD + 0.24f}, true, 0.88f);
    steel.setColor({0.58f, 0.62f, 0.66f}, 1.0f);
    steel.orientedBox(f.pt(-halfW * 0.25f, H + 0.95f, -halfD * 0.95f), f.fwd, f.up, f.right,
                      {1.15f, 0.48f, 0.95f}, false, 0.82f);

    // 5) Grindable Street-Front Concrete Storefront Curb / Bench Ledge (+chrome angle-iron coping!)
    const float curbH = 0.38f;
    const float curbD = 0.62f;
    const float curbHW = halfW - 0.25f;
    conc.setColor({0.95f, 0.94f, 0.90f}, 1.0f);
    conc.setUVScale(0.45f);
    conc.orientedBox(f.pt(0.0f, curbH * 0.5f, curbD * 0.5f), f.fwd, f.up, f.right,
                     {curbHW, curbH * 0.5f, curbD * 0.5f}, false, 0.74f);
    chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
    chrom.orientedBox(f.pt(0.0f, curbH + 0.008f, curbD - 0.015f), f.fwd, f.up, f.right,
                      {curbHW + 0.005f, 0.012f, 0.024f}, false, 0.96f);

    // Solids & grind edges (main building volume + skateable front curb ledge!)
    addRotatedSolid(w, massCenter, yaw, halfW, H * 0.5f, halfD, SURF_CONCRETE);
    addRotatedSolid(w, f.pt(0.0f, curbH * 0.5f, curbD * 0.5f), yaw, curbHW, curbH * 0.5f, curbD * 0.5f, SURF_CONCRETE);
    w.addEdge({f.pt(-curbHW, curbH + 0.015f, curbD),
               f.pt( curbHW, curbH + 0.015f, curbD),
               {0, 1, 0}, EDGE_LEDGE, -1, -1});
}

void addCafeUmbrella(WorldBuildContext& ctx, const Vec3& pos, float yaw,
                     const Vec3& tintCol, int cell) {
    ParkBatcher& b = ctx.batcher;
    World& w = ctx.world;
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);

    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_DETAIL);
    auto& wood  = b.get(c, MAT_WOOD_SLAT, true, LOD_DETAIL);
    auto& awn   = b.get(c, MAT_AWNING, true, LOD_DETAIL);

    // 1) Round coastal café bistro table (y = 0.75m, r = 0.55m) + cast-iron pedestal base
    steel.setColor({0.20f, 0.23f, 0.27f}, 1.0f);
    steel.setUVScale(1.0f);
    steel.cylinder(pos, pos + Vec3(0.0f, 0.055f, 0.0f), 0.30f, 10, true);
    steel.cylinder(pos + Vec3(0.0f, 0.05f, 0.0f), pos + Vec3(0.0f, 0.73f, 0.0f), 0.042f, 8, false);
    wood.setColor({0.92f, 0.84f, 0.72f}, 1.0f);
    wood.setUVScale(0.9f);
    wood.cylinder(pos + Vec3(0.0f, 0.71f, 0.0f), pos + Vec3(0.0f, 0.765f, 0.0f), 0.56f, 14, true);

    // 2) Tall wooden umbrella mast + striped coastal octagonal canopy (MAT_AWNING tinted with tintCol!)
    const float topY = 2.48f;
    const float rad  = 1.46f;
    const float drop = 0.44f;
    wood.setColor({0.84f, 0.74f, 0.58f}, 1.0f);
    wood.cylinder(pos + Vec3(0.0f, 0.76f, 0.0f), pos + Vec3(0.0f, topY + 0.08f, 0.0f), 0.028f, 8, true);

    Vec3 apex = pos + Vec3(0.0f, topY + 0.06f, 0.0f);
    // Blend tintCol softly toward crisp white so MAT_AWNING stripes shine vibrantly!
    Vec3 stripeA = tintCol * 0.78f + Vec3(0.28f, 0.28f, 0.28f);
    Vec3 stripeB = tintCol * 0.35f + Vec3(0.65f, 0.65f, 0.65f);
    const int segs = 8;
    for (int i = 0; i < segs; i++) {
        float a0 = yaw + (i / (float)segs) * TAU;
        float a1 = yaw + ((i + 1) / (float)segs) * TAU;
        Vec3 p0 = pos + Vec3(std::cos(a0) * rad, topY - drop, std::sin(a0) * rad);
        Vec3 p1 = pos + Vec3(std::cos(a1) * rad, topY - drop, std::sin(a1) * rad);
        Vec3 n  = (p0 - apex).cross(p1 - apex).normalized();
        if (n.y < 0.0f) n = -n;

        awn.setColor((i % 2 == 0) ? stripeA : stripeB, 1.0f);
        unsigned ia = awn.vert(apex, n, 0.5f, 1.0f, 1.0f);
        unsigned ib = awn.vert(p0,   n, 0.0f, 0.0f, 0.86f);
        unsigned ic = awn.vert(p1,   n, 1.0f, 0.0f, 0.86f);
        awn.triFacing(ia, ib, ic, n);

        // Shaded underside panel
        awn.setColor(((i % 2 == 0) ? stripeA : stripeB) * 0.78f, 0.82f);
        unsigned ja = awn.vert(apex - Vec3(0, 0.012f, 0), -n, 0.5f, 1.0f, 0.74f);
        unsigned jb = awn.vert(p1   - Vec3(0, 0.012f, 0), -n, 1.0f, 0.0f, 0.68f);
        unsigned jc = awn.vert(p0   - Vec3(0, 0.012f, 0), -n, 0.0f, 0.0f, 0.68f);
        awn.triFacing(ja, jb, jc, -n);
    }

    // 3) 2 Coastal Bistro Patio Chairs positioned opposite each other along +/-fwd
    for (float side : {-1.0f, 1.0f}) {
        float cx = side * 0.84f;
        steel.setColor({0.24f, 0.27f, 0.31f}, 1.0f);
        for (float lx : {-0.17f, 0.17f}) {
            for (float lz : {-0.17f, 0.17f}) {
                steel.cylinder(f.pt(cx + lx, 0.0f, lz), f.pt(cx + lx, 0.44f, lz), 0.015f, 5, false);
            }
        }
        // Backrest posts on outer side of chair
        float bx = cx + side * 0.18f;
        steel.cylinder(f.pt(bx, 0.44f, -0.17f), f.pt(bx + side * 0.05f, 0.84f, -0.17f), 0.015f, 5, true);
        steel.cylinder(f.pt(bx, 0.44f,  0.17f), f.pt(bx + side * 0.05f, 0.84f,  0.17f), 0.015f, 5, true);
        // Wooden seat & backrest slats
        wood.setColor({0.90f, 0.80f, 0.66f}, 1.0f);
        wood.orientedBox(f.pt(cx, 0.45f, 0.0f), f.fwd, f.up, f.right, {0.20f, 0.020f, 0.20f}, true, 0.86f);
        wood.orientedBox(f.pt(bx + side * 0.03f, 0.72f, 0.0f), f.fwd, f.up, f.right, {0.020f, 0.11f, 0.19f}, true, 0.90f);
    }

    // Compact table collision box so skaters can ollie/bonk the bistro table cleanly!
    w.addSolid({{pos.x - 0.56f, pos.y, pos.z - 0.56f},
                {pos.x + 0.56f, pos.y + 0.77f, pos.z + 0.56f}, SURF_WOOD});
}

void addBikeRack(WorldBuildContext& ctx, const Vec3& pos, float yaw, int cell) {
    ParkBatcher& b = ctx.batcher;
    World& w = ctx.world;
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);

    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_DETAIL);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_DETAIL);

    const float halfL = 1.30f;
    const float rackH = 0.78f;

    // Grounded bolted base rails
    steel.setColor({0.26f, 0.29f, 0.33f}, 1.0f);
    steel.orientedBox(f.pt(0.0f, 0.016f, -0.14f), f.fwd, f.up, f.right, {halfL + 0.06f, 0.016f, 0.045f}, false, 0.72f);
    steel.orientedBox(f.pt(0.0f, 0.016f,  0.14f), f.fwd, f.up, f.right, {halfL + 0.06f, 0.016f, 0.045f}, false, 0.72f);

    // Classic California wavy chrome serpentine bike rack loop (4 smooth arches + top grind bar!)
    chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
    chrom.setUVScale(1.0f);
    const int wavePts = 28;
    Vec3 prevPt = f.pt(-halfL, 0.02f, 0.0f);
    for (int i = 1; i <= wavePts; i++) {
        float t = i / (float)wavePts;
        float lx = lerpf(-halfL, halfL, t);
        // 3.5 cycles of smooth wave arches touching base & peaking at rackH
        float wave = 0.5f * (1.0f - std::cos(t * TAU * 3.5f));
        float ly = 0.03f + (rackH - 0.04f) * std::pow(wave, 0.78f);
        float lz = 0.08f * std::sin(t * TAU * 3.5f);
        Vec3 curPt = f.pt(lx, ly, lz);
        chrom.cylinder(prevPt, curPt, 0.028f, 8, false);
        prevPt = curPt;
    }
    // Continuous smooth horizontal top weld grind rail connecting all wave crests!
    Vec3 railA = f.pt(-halfL + 0.10f, rackH, 0.0f);
    Vec3 railB = f.pt( halfL - 0.10f, rackH, 0.0f);
    chrom.cylinder(railA, railB, 0.032f, 10, true);
    chrom.sphere(railA, 0.034f, 8, 5);
    chrom.sphere(railB, 0.034f, 8, 5);

    // Low unobtrusive base solid + full top EDGE_RAIL for effortless Skate 3 bike-rack grinds!
    addRotatedSolid(w, pos + Vec3(0, 0.14f, 0), yaw, halfL - 0.05f, 0.14f, 0.16f, SURF_METAL);
    w.addEdge({railA + Vec3(0, 0.015f, 0), railB + Vec3(0, 0.015f, 0), {0, 1, 0}, EDGE_RAIL, -1, -1});
}

void addTrashBin(WorldBuildContext& ctx, const Vec3& pos, float yaw, int cell) {
    ParkBatcher& b = ctx.batcher;
    World& w = ctx.world;
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);

    auto& conc  = b.get(c, MAT_ARCH_CONCRETE, true, LOD_DETAIL);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_DETAIL);
    auto& wood  = b.get(c, MAT_WOOD_SLAT, true, LOD_DETAIL);
    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_DETAIL);

    // Concrete architectural plinth & street bin frame (0.64m x 0.64m x 1.02m)
    conc.setColor({0.86f, 0.85f, 0.81f}, 1.0f);
    conc.setUVScale(0.9f);
    conc.orientedBox(f.pt(0.0f, 0.05f, 0.0f), f.fwd, f.up, f.right, {0.33f, 0.05f, 0.33f}, false, 0.70f);
    conc.orientedBox(f.pt(0.0f, 0.42f, 0.0f), f.fwd, f.up, f.right, {0.30f, 0.32f, 0.30f}, false, 0.78f);

    // Warm vertical timber/steel side accent slats
    wood.setColor({0.78f, 0.64f, 0.48f}, 1.0f);
    wood.setUVScale(1.1f);
    for (int s = -1; s <= 1; s++) {
        float off = s * 0.14f;
        wood.orientedBox(f.pt(off, 0.42f,  0.312f), f.fwd, f.up, f.right, {0.042f, 0.27f, 0.014f}, false, 0.84f);
        wood.orientedBox(f.pt(off, 0.42f, -0.312f), f.fwd, f.up, f.right, {0.042f, 0.27f, 0.014f}, false, 0.84f);
        wood.orientedBox(f.pt( 0.312f, 0.42f, off), f.fwd, f.up, f.right, {0.014f, 0.27f, 0.042f}, false, 0.84f);
        wood.orientedBox(f.pt(-0.312f, 0.42f, off), f.fwd, f.up, f.right, {0.014f, 0.27f, 0.042f}, false, 0.84f);
    }

    // Dark steel rain hood w/ throw-in side ports + chrome top trim
    steel.setColor({0.20f, 0.24f, 0.28f}, 1.0f);
    for (float sx : {-0.26f, 0.26f}) {
        for (float sz : {-0.26f, 0.26f}) {
            steel.orientedBox(f.pt(sx, 0.86f, sz), f.fwd, f.up, f.right, {0.036f, 0.13f, 0.036f}, false, 0.84f);
        }
    }
    steel.orientedBox(f.pt(0.0f, 0.99f, 0.0f), f.fwd, f.up, f.right, {0.33f, 0.045f, 0.33f}, true, 0.90f);
    chrom.setColor({0.92f, 0.94f, 0.97f}, 1.0f);
    chrom.orientedBox(f.pt(0.0f, 0.745f, 0.0f), f.fwd, f.up, f.right, {0.32f, 0.014f, 0.32f}, false, 0.94f);

    // Bonk/ollieable solid collision + top edge
    addRotatedSolid(w, pos + Vec3(0.0f, 0.51f, 0.0f), yaw, 0.33f, 0.51f, 0.33f, SURF_METAL);
    w.addEdge({f.pt(-0.32f, 1.04f, 0.31f), f.pt(0.32f, 1.04f, 0.31f), {0, 1, 0}, EDGE_LEDGE, -1, -1});
}

void addElectricalBox(WorldBuildContext& ctx, const Vec3& pos, float yaw, int cell) {
    ParkBatcher& b = ctx.batcher;
    World& w = ctx.world;
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);

    auto& conc  = b.get(c, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_DETAIL);
    auto& yel   = b.get(c, MAT_CURB_YELLOW, false, LOD_DETAIL);

    const float halfL = 0.725f; // 1.45m long along fwd
    const float halfW = 0.46f;  // 0.92m wide along right
    const float padH  = 0.14f;
    const float topY  = 1.22f;

    // 1) Raised beveled concrete pad base
    conc.setColor({0.90f, 0.89f, 0.85f}, 1.0f);
    conc.setUVScale(0.6f);
    conc.orientedBox(f.pt(0.0f, padH * 0.5f, 0.0f), f.fwd, f.up, f.right,
                     {halfL + 0.09f, padH * 0.5f, halfW + 0.09f}, false, 0.72f);

    // 2) Olive-slate heavy municipal utility transformer cabinet
    steel.setColor({0.34f, 0.44f, 0.38f}, 1.0f);
    steel.setUVScale(0.65f);
    steel.orientedBox(f.pt(0.0f, padH + (topY - padH - 0.06f) * 0.5f, 0.0f), f.fwd, f.up, f.right,
                      {halfL, (topY - padH - 0.06f) * 0.5f, halfW}, false, 0.76f);
    // Overhanging skateable lid cap
    steel.setColor({0.40f, 0.49f, 0.43f}, 1.0f);
    steel.orientedBox(f.pt(0.0f, topY - 0.03f, 0.0f), f.fwd, f.up, f.right,
                      {halfL + 0.035f, 0.035f, halfW + 0.035f}, true, 0.92f);

    // Louver cooling vents & door seam + high-voltage yellow warning badge on +right face
    steel.setColor({0.20f, 0.25f, 0.22f}, 1.0f);
    for (int v = 0; v < 3; v++) {
        float vy = 0.42f + v * 0.14f;
        steel.orientedBox(f.pt(-0.36f, vy, halfW + 0.012f), f.fwd, f.up, f.right, {0.22f, 0.025f, 0.012f}, false, 0.80f);
        steel.orientedBox(f.pt( 0.36f, vy, halfW + 0.012f), f.fwd, f.up, f.right, {0.22f, 0.025f, 0.012f}, false, 0.80f);
    }
    chrom.setColor({0.90f, 0.92f, 0.95f}, 1.0f);
    chrom.orientedBox(f.pt(0.0f, 0.68f, halfW + 0.020f), f.fwd, f.up, f.right, {0.025f, 0.09f, 0.016f}, false, 0.94f);
    // Bright chrome coping strip on long front/back top rims
    chrom.orientedBox(f.pt(0.0f, topY + 0.006f,  halfW + 0.022f), f.fwd, f.up, f.right, {halfL + 0.03f, 0.009f, 0.018f}, false, 0.96f);
    chrom.orientedBox(f.pt(0.0f, topY + 0.006f, -halfW - 0.022f), f.fwd, f.up, f.right, {halfL + 0.03f, 0.009f, 0.018f}, false, 0.96f);

    yel.setColor({1.0f, 0.88f, 0.18f}, 1.0f);
    yel.orientedBox(f.pt(0.36f, 0.94f, halfW + 0.010f), f.fwd, f.up, f.right, {0.14f, 0.09f, 0.008f}, false, 0.95f);

    // Skateable solid box + 4 perimeter grind edges on top!
    addRotatedSolid(w, pos + Vec3(0.0f, topY * 0.5f, 0.0f), yaw, halfL + 0.03f, topY * 0.5f, halfW + 0.03f, SURF_METAL);
    float ey = topY + 0.015f;
    w.addEdge({f.pt(-halfL, ey,  halfW), f.pt( halfL, ey,  halfW), {0, 1, 0}, EDGE_LEDGE, -1, -1});
    w.addEdge({f.pt(-halfL, ey, -halfW), f.pt( halfL, ey, -halfW), {0, 1, 0}, EDGE_LEDGE, -1, -1});
    w.addEdge({f.pt(-halfL, ey, -halfW), f.pt(-halfL, ey,  halfW), {0, 1, 0}, EDGE_LEDGE, -1, -1});
    w.addEdge({f.pt( halfL, ey, -halfW), f.pt( halfL, ey,  halfW), {0, 1, 0}, EDGE_LEDGE, -1, -1});
}

void addPoleJam(WorldBuildContext& ctx, const Vec3& pos, float yaw, float height, int cell) {
    ParkBatcher& b = ctx.batcher;
    World& w = ctx.world;
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);

    float h   = clampf(height, 0.65f, 1.65f);
    float run = h * 1.65f; // classic ~31-deg Skate 3 street pole-jam launch angle!

    auto& conc  = b.get(c, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
    auto& yel   = b.get(c, MAT_CURB_YELLOW, true, LOD_OBSTACLE);
    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_OBSTACLE);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_DETAIL);

    // Cracked concrete sidewalk anchor collar at base
    conc.setColor({0.88f, 0.87f, 0.83f}, 1.0f);
    conc.setUVScale(0.8f);
    conc.orientedBox(f.pt(0.04f, 0.045f, 0.0f), f.fwd, f.up, f.right, {0.26f, 0.045f, 0.24f}, false, 0.72f);
    steel.setColor({0.25f, 0.28f, 0.32f}, 1.0f);
    steel.cylinder(f.pt(0.0f, 0.06f, 0.0f), f.pt(0.14f, 0.14f, 0.0f), 0.088f, 10, true);

    // Bent safety-yellow steel street pole + waxed scuffed chrome top launch section!
    Vec3 pBase = f.pt(0.02f, 0.06f, 0.0f);
    Vec3 pMid  = f.pt(run * 0.56f, h * 0.56f, 0.0f);
    Vec3 pTip  = f.pt(run, h, 0.0f);

    yel.setColor({1.0f, 0.90f, 0.22f}, 1.0f);
    yel.setUVScale(0.9f);
    yel.cylinder(pBase, pMid, 0.066f, 12, true);

    chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
    chrom.setUVScale(1.0f);
    chrom.cylinder(pMid, pTip, 0.065f, 12, true);
    chrom.sphere(pTip, 0.066f, 10, 6);

    // Classic Skate 3 sloped EDGE_RAIL from near-ground up to launch tip (zero blocking wall!)
    Vec3 poleDir = (pTip - pBase).normalized();
    Vec3 poleNorm = f.right.cross(poleDir).normalized();
    if (poleNorm.y < 0.0f) poleNorm = -poleNorm;
    w.addEdge({f.pt(0.12f, 0.14f, 0.0f), pTip + Vec3(0.0f, 0.04f, 0.0f),
               poleNorm, EDGE_RAIL, -1, -1});
}

void addParkedCar(WorldBuildContext& ctx, const Vec3& pos, float yaw,
                  const Vec3& paintCol, int cell) {
    ParkBatcher& b = ctx.batcher;
    World& w = ctx.world;
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);

    auto& paint = b.get(c, MAT_CAR_PAINT, true, LOD_OBSTACLE);
    auto& glass = b.get(c, MAT_GLASS_TOWER, false, LOD_OBSTACLE);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_DETAIL);
    auto& tire  = b.get(c, MAT_ASPHALT, true, LOD_DETAIL);
    auto& red   = b.get(c, MAT_CURB_RED, false, LOD_DETAIL);
    auto& hlite = b.get(c, MAT_MARBLE_PLAZA, false, LOD_DETAIL);

    // 1) Sculpted lower California street car body (4.35m along +fwd, 1.84m wide along right)
    paint.setColor(paintCol, 1.0f);
    paint.setUVScale(0.55f);
    // Main mid-body chassis + lower sills
    paint.orientedBox(f.pt(-0.05f, 0.62f, 0.0f), f.fwd, f.up, f.right, {1.42f, 0.28f, 0.90f}, true, 0.72f);
    // Tapered front hood & nose (+fwd)
    Vec3 hoodUp = f.dir(0.08f, 0.996f, 0.0f);
    Vec3 hoodFwd = hoodUp.cross(f.right).normalized();
    paint.orientedBox(f.pt(1.48f, 0.60f, 0.0f), hoodFwd, hoodUp, f.right, {0.66f, 0.24f, 0.87f}, true, 0.76f);
    // Rear trunk deck (-fwd)
    paint.orientedBox(f.pt(-1.58f, 0.65f, 0.0f), f.fwd, f.up, f.right, {0.56f, 0.25f, 0.87f}, true, 0.76f);
    // Sculpted wheel-arch fender flares
    for (float wx : {-1.34f, 1.34f}) {
        for (float wz : {-0.90f, 0.90f}) {
            paint.orientedBox(f.pt(wx, 0.50f, wz), f.fwd, f.up, f.right, {0.42f, 0.16f, 0.045f}, false, 0.80f);
        }
    }

    // 2) Tinted greenhouse cabin + painted roof cap & side mirrors
    glass.setColor({0.20f, 0.30f, 0.40f}, 1.0f);
    glass.setUVScale(0.45f);
    // Central cabin window greenhouse
    glass.orientedBox(f.pt(-0.18f, 1.14f, 0.0f), f.fwd, f.up, f.right, {0.72f, 0.25f, 0.74f}, false, 0.90f);
    // Sloped front windshield (+fwd)
    Vec3 wsUp = f.dir(0.58f, 0.815f, 0.0f);
    Vec3 wsFwd = wsUp.cross(f.right).normalized();
    glass.orientedBox(f.pt(0.68f, 1.11f, 0.0f), wsFwd, wsUp, f.right, {0.34f, 0.045f, 0.72f}, false, 0.92f);
    // Sloped rear window (-fwd)
    Vec3 rwUp = f.dir(-0.56f, 0.828f, 0.0f);
    Vec3 rwFwd = rwUp.cross(f.right).normalized();
    glass.orientedBox(f.pt(-1.05f, 1.12f, 0.0f), rwFwd, rwUp, f.right, {0.34f, 0.045f, 0.72f}, false, 0.92f);

    // Painted glossy skateable roof panel + B-pillars + wing mirrors
    paint.setColor(paintCol * 1.04f, 1.0f);
    paint.orientedBox(f.pt(-0.18f, 1.40f, 0.0f), f.fwd, f.up, f.right, {0.74f, 0.045f, 0.75f}, true, 0.95f);
    for (float sz : {-0.75f, 0.75f}) {
        paint.orientedBox(f.pt(-0.14f, 1.14f, sz), f.fwd, f.up, f.right, {0.065f, 0.25f, 0.03f}, false, 0.86f);
        paint.orientedBox(f.pt( 0.62f, 0.96f, sz * 1.24f), f.fwd, f.up, f.right, {0.075f, 0.055f, 0.11f}, true, 0.88f);
    }

    // 3) Bumpers, radiator grille, headlights & ruby taillights
    steel.setColor({0.18f, 0.20f, 0.23f}, 1.0f);
    steel.orientedBox(f.pt( 2.13f, 0.36f, 0.0f), f.fwd, f.up, f.right, {0.10f, 0.12f, 0.88f}, true, 0.74f);
    steel.orientedBox(f.pt(-2.14f, 0.38f, 0.0f), f.fwd, f.up, f.right, {0.10f, 0.12f, 0.88f}, true, 0.74f);
    // Front dark grille & chrome trim strip
    steel.orientedBox(f.pt(2.14f, 0.56f, 0.0f), f.fwd, f.up, f.right, {0.03f, 0.09f, 0.42f}, false, 0.82f);
    chrom.setColor({0.94f, 0.95f, 0.98f}, 1.0f);
    chrom.orientedBox(f.pt( 2.21f, 0.37f, 0.0f), f.fwd, f.up, f.right, {0.02f, 0.03f, 0.86f}, false, 0.95f);
    chrom.orientedBox(f.pt(-2.22f, 0.39f, 0.0f), f.fwd, f.up, f.right, {0.02f, 0.03f, 0.86f}, false, 0.95f);
    // Headlights & Taillights
    hlite.setColor({1.0f, 0.97f, 0.86f}, 1.0f);
    red.setColor({0.95f, 0.16f, 0.14f}, 1.0f);
    for (float sz : {-0.62f, 0.62f}) {
        hlite.orientedBox(f.pt( 2.14f, 0.60f, sz), f.fwd, f.up, f.right, {0.025f, 0.085f, 0.17f}, false, 1.0f);
        red.orientedBox  (f.pt(-2.14f, 0.66f, sz), f.fwd, f.up, f.right, {0.025f, 0.085f, 0.19f}, false, 1.0f);
    }

    // 4) 4 Rubber Wheels + Brushed Alloy Rims
    tire.setColor({0.14f, 0.15f, 0.16f}, 1.0f);
    chrom.setColor({0.86f, 0.88f, 0.92f}, 1.0f);
    for (float wx : {-1.34f, 1.34f}) {
        for (float sgn : {-1.0f, 1.0f}) {
            Vec3 wIn  = f.pt(wx, 0.33f, sgn * 0.72f);
            Vec3 wOut = f.pt(wx, 0.33f, sgn * 0.94f);
            tire.cylinder(wIn, wOut, 0.33f, 12, true);
            chrom.cylinder(f.pt(wx, 0.33f, sgn * 0.925f), f.pt(wx, 0.33f, sgn * 0.955f), 0.20f, 10, true);
        }
    }

    // 5) Stepped Skateable Collision (lower hood/trunk + raised cabin roof + roof grind edges!)
    addRotatedSolid(w, pos + Vec3(0.0f, 0.44f, 0.0f), yaw, 2.15f, 0.44f, 0.90f, SURF_METAL);
    addRotatedSolid(w, f.pt(-0.18f, 1.15f, 0.0f), yaw, 0.95f, 0.29f, 0.75f, SURF_METAL);
    w.addEdge({f.pt(-0.92f, 1.455f,  0.74f), f.pt(0.56f, 1.455f,  0.74f), {0, 1, 0}, EDGE_LEDGE, -1, -1});
    w.addEdge({f.pt(-0.92f, 1.455f, -0.74f), f.pt(0.56f, 1.455f, -0.74f), {0, 1, 0}, EDGE_LEDGE, -1, -1});
}

void addCrosswalk(WorldBuildContext& ctx, const Vec3& pos, float yaw,
                  float width, float length, int cell) {
    ParkBatcher& b = ctx.batcher;
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);

    auto& paint = b.get(c, MAT_MARBLE_PLAZA, false, LOD_DETAIL);
    paint.setColor({0.96f, 0.96f, 0.94f}, 0.95f);
    paint.setUVScale(0.5f);

    float W = std::max(2.5f, width);
    float L = std::max(1.2f, length);
    int nBars = std::max(3, (int)std::round(W / 1.32f));
    const float barHalfW = 0.27f;
    const float barHalfL = L * 0.5f;
    const float yLift = 0.019f;

    for (int i = 0; i < nBars; i++) {
        float u = (nBars == 1) ? 0.0f : lerpf(-W * 0.44f, W * 0.44f, i / (float)(nBars - 1));
        Vec3 p0 = f.pt(u - barHalfW, yLift, -barHalfL);
        Vec3 p1 = f.pt(u + barHalfW, yLift, -barHalfL);
        Vec3 p2 = f.pt(u + barHalfW, yLift,  barHalfL);
        Vec3 p3 = f.pt(u - barHalfW, yLift,  barHalfL);
        paint.quad(p0, p1, p2, p3, {0, 1, 0}, barHalfW * 2.0f, L, 0.95f, 0.95f, 0.95f, 0.95f);
    }
}

// ============================================================================
// V4 OUTER-DISTRICT LANDMARKS & SUBURBAN / HARBOR / ISLAND PROPS
// ============================================================================

void addSuburbanHouse(WorldBuildContext& ctx, const Vec3& pos, float yaw,
                      const Vec3& wallCol, const Vec3& roofCol,
                      bool hasCarportDrop, int cell) {
    ParkBatcher& b = ctx.batcher;
    World& w = ctx.world;
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);

    auto& stucco = b.get(c, MAT_ARCH_CONCRETE, true, LOD_MACRO);
    auto& roof   = b.get(c, MAT_BRICK, true, LOD_MACRO);
    auto& wood   = b.get(c, MAT_WOOD_SLAT, true, LOD_OBSTACLE);
    auto& conc   = b.get(c, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
    auto& glass  = b.get(c, MAT_GLASS_TOWER, false, LOD_OBSTACLE);
    auto& steel  = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    auto& chrom  = b.get(c, MAT_METAL_CHROME, true, LOD_OBSTACLE);

    const float halfL  = 5.5f;   // 11.0m along fwd
    const float halfD  = 4.2f;   //  8.4m along right
    const float baseH  = 0.28f;
    const float wallH  = 4.02f;  // eaves at y = 4.30m
    const float eaveY  = baseH + wallH;
    const float ridgeY = 6.20f;

    // 1) Concrete foundation plinth & warm California stucco main walls
    conc.setColor({0.88f, 0.87f, 0.83f}, 1.0f);
    conc.setUVScale(0.42f);
    conc.orientedBox(f.pt(0.0f, baseH * 0.5f, 0.0f), f.fwd, f.up, f.right,
                     {halfL + 0.12f, baseH * 0.5f, halfD + 0.12f}, false, 0.72f);

    stucco.setColor(wallCol, 1.0f);
    stucco.setUVScale(0.28f);
    stucco.orientedBox(f.pt(0.0f, baseH + wallH * 0.5f, 0.0f), f.fwd, f.up, f.right,
                       {halfL, wallH * 0.5f, halfD}, false, 0.76f);

    // 2) Pitched California terracotta / shingle gabled roof + white wooden fascia eaves & chimney
    const float rHL = halfL + 0.55f;
    const float rHD = halfD + 0.60f;
    const float rRise = ridgeY - eaveY;
    roof.setColor(roofCol, 1.0f);
    roof.setUVScale(0.45f);
    Vec3 rFrontL = f.pt(-rHL, eaveY - 0.08f,  rHD);
    Vec3 rFrontR = f.pt( rHL, eaveY - 0.08f,  rHD);
    Vec3 rBackL  = f.pt(-rHL, eaveY - 0.08f, -rHD);
    Vec3 rBackR  = f.pt( rHL, eaveY - 0.08f, -rHD);
    Vec3 rTopL   = f.pt(-rHL, ridgeY, 0.0f);
    Vec3 rTopR   = f.pt( rHL, ridgeY, 0.0f);
    Vec3 nFront  = (f.up * rHD + f.right * rRise).normalized();
    Vec3 nBack   = (f.up * rHD - f.right * rRise).normalized();
    float slopeL = std::hypot(rHD, rRise);
    roof.quad(rFrontL, rFrontR, rTopR, rTopL, nFront, rHL * 2.0f, slopeL, 0.86f, 0.86f, 1.0f, 1.0f);
    roof.quad(rBackR,  rBackL,  rTopL, rTopR, nBack,  rHL * 2.0f, slopeL, 0.86f, 0.86f, 1.0f, 1.0f);
    // Shaded roof undersides so overhangs look solid from ground
    roof.quad(rFrontR, rFrontL, rTopL, rTopR, -nFront, rHL * 2.0f, slopeL, 0.65f, 0.65f, 0.72f, 0.72f);
    roof.quad(rBackL,  rBackR,  rTopR, rTopL, -nBack,  rHL * 2.0f, slopeL, 0.65f, 0.65f, 0.72f, 0.72f);

    // Stucco gable end triangles closing +/-fwd roof faces
    stucco.setColor(wallCol * 0.97f, 1.0f);
    for (float sx : {-1.0f, 1.0f}) {
        Vec3 gn = f.fwd * sx;
        Vec3 g0 = f.pt(sx * halfL, eaveY - 0.02f, -halfD);
        Vec3 g1 = f.pt(sx * halfL, eaveY - 0.02f,  halfD);
        Vec3 g2 = f.pt(sx * halfL, ridgeY - 0.05f, 0.0f);
        unsigned i0 = stucco.vert(g0, gn, 0.0f, 0.0f, 0.85f);
        unsigned i1 = stucco.vert(g1, gn, halfD * 0.56f, 0.0f, 0.85f);
        unsigned i2 = stucco.vert(g2, gn, halfD * 0.28f, rRise * 0.28f, 0.96f);
        stucco.triFacing(i0, i1, i2, gn);
    }

    // Crisp white painted wooden fascia eaves + brick chimney on rear-left roof slope
    wood.setColor({0.95f, 0.94f, 0.90f}, 1.0f);
    wood.setUVScale(0.75f);
    wood.orientedBox(f.pt(0.0f, eaveY - 0.08f,  rHD), f.fwd, f.up, f.right, {rHL, 0.11f, 0.05f}, true, 0.86f);
    wood.orientedBox(f.pt(0.0f, eaveY - 0.08f, -rHD), f.fwd, f.up, f.right, {rHL, 0.11f, 0.05f}, true, 0.86f);
    roof.setColor({0.84f, 0.44f, 0.34f}, 1.0f);
    roof.orientedBox(f.pt(-3.2f, ridgeY - 0.15f, -1.6f), f.fwd, f.up, f.right, {0.48f, 1.45f, 0.48f}, false, 0.80f);

    // 3) Front Entry Porch (+right side), wooden front door, porch canopy & residential windows
    const float porchH = 0.34f;
    conc.setColor({0.92f, 0.90f, 0.86f}, 1.0f);
    conc.orientedBox(f.pt(-0.2f, porchH * 0.5f, halfD + 0.70f), f.fwd, f.up, f.right,
                     {2.40f, porchH * 0.5f, 0.70f}, false, 0.76f);
    // Porch roof overhang & 2 white wooden posts
    wood.setColor({0.96f, 0.95f, 0.91f}, 1.0f);
    wood.orientedBox(f.pt(-0.2f, 3.35f, halfD + 0.78f), f.fwd, f.up, f.right, {2.55f, 0.12f, 0.86f}, true, 0.88f);
    for (float px : {-2.45f, 2.05f}) {
        wood.orientedBox(f.pt(px, 1.84f, halfD + 1.28f), f.fwd, f.up, f.right, {0.09f, 1.50f, 0.09f}, false, 0.82f);
    }
    // Warm cedar front entry door
    wood.setColor({0.58f, 0.36f, 0.22f}, 1.0f);
    wood.orientedBox(f.pt(-0.2f, porchH + 1.12f, halfD + 0.03f), f.fwd, f.up, f.right, {0.58f, 1.12f, 0.05f}, false, 0.86f);

    // Suburban windows with white trim sills on front (+right), back (-right), and -fwd gable wall
    glass.setColor({0.46f, 0.64f, 0.78f}, 1.0f);
    glass.setUVScale(0.35f);
    wood.setColor({0.96f, 0.95f, 0.92f}, 1.0f);
    auto addWindow = [&](const Vec3& center, const Vec3& wAxis, const Vec3& outN, float hw, float hh) {
        glass.orientedBox(center, wAxis, f.up, outN, {hw, hh, 0.04f}, false, 0.92f);
        wood.orientedBox(center - f.up * (hh + 0.06f) + outN * 0.05f, wAxis, f.up, outN, {hw + 0.10f, 0.06f, 0.08f}, true, 0.88f);
        wood.orientedBox(center + f.up * (hh + 0.06f) + outN * 0.04f, wAxis, f.up, outN, {hw + 0.08f, 0.05f, 0.07f}, true, 0.90f);
    };
    addWindow(f.pt(-3.6f, 2.15f,  halfD + 0.03f), f.fwd,  f.right, 0.92f, 0.72f);
    addWindow(f.pt( 3.4f, 2.15f,  halfD + 0.03f), f.fwd,  f.right, 0.92f, 0.72f);
    addWindow(f.pt(-3.0f, 2.15f, -halfD - 0.03f), f.fwd, -f.right, 1.05f, 0.72f);
    addWindow(f.pt( 0.4f, 2.15f, -halfD - 0.03f), f.fwd, -f.right, 1.25f, 0.72f);
    addWindow(f.pt( 3.5f, 2.15f, -halfD - 0.03f), f.fwd, -f.right, 0.85f, 0.72f);
    addWindow(f.pt(-halfL - 0.03f, 2.15f, 0.0f), f.right, -f.fwd,  0.95f, 0.72f);

    // Main house & front porch solids + grindable front porch lip
    addRotatedSolid(w, pos + Vec3(0.0f, eaveY * 0.5f, 0.0f), yaw, halfL, eaveY * 0.5f, halfD, SURF_CONCRETE);
    addRotatedSolid(w, f.pt(-0.2f, porchH * 0.5f, halfD + 0.70f), yaw, 2.40f, porchH * 0.5f, 0.70f, SURF_CONCRETE);
    w.addEdge({f.pt(-2.60f, porchH + 0.015f, halfD + 1.40f),
               f.pt( 2.20f, porchH + 0.015f, halfD + 1.40f),
               {0, 1, 0}, EDGE_LEDGE, -1, -1});

    // 4) Optional Side Carport w/ Skateable Sloped Roof Drop-In, Walkable Rear Access Steps & Driveway!
    //    Local coords: x in [+5.5, +9.9] (center +7.7), z in [-3.6, +3.6], roof slopes y=3.60 -> y=2.60m!
    if (hasCarportDrop) {
        const float cpX0 = halfL;         // +5.5
        const float cpX1 = halfL + 4.4f;  // +9.9
        const float cpCX = 0.5f * (cpX0 + cpX1); // +7.7
        const float cpHW = 0.5f * (cpX1 - cpX0); //  2.2
        const float cpZ0 = -3.6f;
        const float cpZ1 =  3.6f;
        const float yBack = 3.60f;
        const float yFront = 2.60f;

        auto& skW = b.get(c, MAT_SKATELITE, true, LOD_OBSTACLE);
        skW.setColor({0.95f, 0.91f, 0.84f}, 1.0f);
        skW.setUVScale(0.36f);

        // 4 slim steel/wood carport corner columns (leaves entire underside open to skate through!)
        steel.setColor({0.26f, 0.29f, 0.34f}, 1.0f);
        for (float px : {cpX0 + 0.16f, cpX1 - 0.16f}) {
            steel.cylinder(f.pt(px, 0.0f, cpZ0 + 0.16f), f.pt(px, yBack - 0.12f,  cpZ0 + 0.16f), 0.085f, 8, true);
            steel.cylinder(f.pt(px, 0.0f, cpZ1 - 0.16f), f.pt(px, yFront - 0.12f, cpZ1 - 0.16f), 0.085f, 8, true);
        }

        // Sloped Skateable Carport Roof Slab (top at exact y=3.60 -> y=2.60m, thickness 0.18m)
        Vec3 slopeVec = (f.right * (cpZ1 - cpZ0) + f.up * (yFront - yBack)).normalized();
        Vec3 roofUp   = slopeVec.cross(f.fwd).normalized();
        if (roofUp.y < 0.0f) roofUp = -roofUp;
        float roofLen = std::hypot(cpZ1 - cpZ0, yBack - yFront);
        Vec3 roofMid  = f.pt(cpCX, 0.5f * (yBack + yFront) - 0.09f, 0.0f);
        skW.orientedBox(roofMid, f.fwd, roofUp, slopeVec, {cpHW, 0.09f, roofLen * 0.5f}, true, 0.84f);

        // Colored fascia trim & chrome rain-gutter grind lips on front (+z) and outer (+x) roof edges
        wood.setColor(roofCol * 0.92f + Vec3(0.08f, 0.08f, 0.08f), 1.0f);
        wood.orientedBox(f.pt(cpCX, yFront - 0.11f, cpZ1 + 0.04f), f.fwd, f.up, f.right, {cpHW + 0.05f, 0.11f, 0.05f}, true, 0.88f);
        chrom.setColor({0.94f, 0.96f, 0.99f}, 1.0f);
        Vec3 gFL = f.pt(cpX0, yFront + 0.015f, cpZ1);
        Vec3 gFR = f.pt(cpX1, yFront + 0.015f, cpZ1);
        Vec3 gBR = f.pt(cpX1, yBack  + 0.015f, cpZ0);
        chrom.cylinder(gFL, gFR, 0.028f, 8, true);
        chrom.cylinder(gBR, gFR, 0.028f, 8, true);
        w.addEdge({gFL + Vec3(0, 0.01f, 0), gFR + Vec3(0, 0.01f, 0), {0, 1, 0}, EDGE_LEDGE, -1, -1});
        w.addEdge({gBR + Vec3(0, 0.01f, 0), gFR + Vec3(0, 0.01f, 0), {0, 1, 0}, EDGE_HUBBA, -1, -1});

        // Continuous rotated SplineRibbon collision matching sloped carport roof to <1mm!
        SplineRibbon cpRib;
        cpRib.surf = SURF_WOOD;
        cpRib.alwaysOnRamp = true;
        cpRib.isDitch = false;
        SplineRibbonNode n0, n1;
        n0.pos = f.pt(cpCX, yBack,  cpZ0); n0.halfWidth = cpHW;
        n1.pos = f.pt(cpCX, yFront, cpZ1); n1.halfWidth = cpHW;
        cpRib.nodes = {n0, n1};
        ctx.addRibbon(std::move(cpRib));

        // Walkable rear-corner wooden access steps (x in [8.9, 9.9], z in [-3.6, -0.4], 11 crisp 0.32m steps!)
        // Lets players walk right up onto the carport roof on foot (F) for a rooftop Caveman drop-in!
        const int nSteps = 11;
        const float stX = 9.40f;
        const float stZStart = -0.35f;
        const float stZEnd   = -3.55f;
        const float stRun    = (stZStart - stZEnd) / (float)nSteps;
        const float stRise   = yBack / (float)nSteps;
        wood.setColor({0.78f, 0.64f, 0.48f}, 1.0f);
        wood.setUVScale(0.70f);
        for (int s = 0; s < nSteps; s++) {
            float topY = (s + 1) * stRise;
            float zc   = stZStart - (s + 0.5f) * stRun;
            wood.orientedBox(f.pt(stX, topY - 0.055f, zc), f.fwd, f.up, f.right,
                             {0.50f, 0.055f, stRun * 0.56f}, true, 0.84f);
            addRotatedSolid(w, f.pt(stX, topY - 0.11f, zc), yaw, 0.48f, 0.11f, stRun * 0.56f, SURF_WOOD);
        }
        // Compact steel stringer rail framing the access steps
        steel.cylinder(f.pt(9.88f, 0.0f, stZStart), f.pt(9.88f, yBack, stZEnd), 0.045f, 6, true);
        steel.cylinder(f.pt(8.92f, 0.0f, stZStart), f.pt(8.92f, yBack, stZEnd), 0.045f, 6, true);

        // Front concrete driveway apron extending along +right (x in [5.3, 10.1], z in [3.6, 7.8])
        conc.setColor({0.93f, 0.92f, 0.88f}, 1.0f);
        conc.setUVScale(0.32f);
        conc.orientedBox(f.pt(cpCX, 0.01f, 5.7f), f.fwd, f.up, f.right, {2.40f, 0.02f, 2.10f}, false, 0.92f);
        // Subtle driveway floor slab beneath carport too
        conc.orientedBox(f.pt(cpCX, 0.01f, 0.0f), f.fwd, f.up, f.right, {2.35f, 0.02f, 3.60f}, false, 0.88f);
    }
}

void addBackyardFence(WorldBuildContext& ctx, const Vec3& a, const Vec3& b,
                      float height, int cell) {
    ParkBatcher& bat = ctx.batcher;
    World& w = ctx.world;
    Vec3 diff = b - a;
    float hLen = std::hypot(diff.x, diff.z);
    if (hLen < 0.15f) return;

    float h = clampf(height, 0.75f, 2.4f);
    Vec3 mid = (a + b) * 0.5f;
    int c = resolveCell(cell, mid.x, mid.z);

    Vec3 fwdH(diff.x / hLen, 0.0f, diff.z / hLen);
    Vec3 rgtH(-fwdH.z, 0.0f, fwdH.x);
    float yaw = yawFromDir(fwdH);

    auto& wood = bat.get(c, MAT_WOOD_SLAT, true, LOD_OBSTACLE);
    auto& post = bat.get(c, MAT_PIER_WOOD, true, LOD_OBSTACLE);

    // Vertical 4x4 fence posts every ~2.4m with beveled cap tops
    post.setColor({0.78f, 0.68f, 0.56f}, 1.0f);
    post.setUVScale(0.75f);
    int nSpans = std::max(1, (int)std::round(hLen / 2.4f));
    for (int i = 0; i <= nSpans; i++) {
        float t = i / (float)nSpans;
        Vec3 p = a.lerp(b, t);
        post.orientedBox(p + Vec3(0.0f, h * 0.5f + 0.03f, 0.0f), fwdH, {0, 1, 0}, rgtH,
                         {0.065f, h * 0.5f + 0.03f, 0.065f}, false, 0.72f);
        post.orientedBox(p + Vec3(0.0f, h + 0.075f, 0.0f), fwdH, {0, 1, 0}, rgtH,
                         {0.085f, 0.025f, 0.085f}, true, 0.92f);
    }

    // Weathered vertical cedar picket panels + top/bottom horizontal rails + continuous grind cap
    wood.setUVScale(0.70f);
    for (int i = 0; i < nSpans; i++) {
        float t0 = i / (float)nSpans;
        float t1 = (i + 1) / (float)nSpans;
        Vec3 p0 = a.lerp(b, t0);
        Vec3 p1 = a.lerp(b, t1);
        Vec3 segC = (p0 + p1) * 0.5f;
        Vec3 segD = p1 - p0;
        float sLen = segD.len();
        Vec3 sFwd = segD / std::max(sLen, 1e-4f);
        Vec3 sUp  = rgtH.cross(sFwd).normalized();
        if (sUp.y < 0.0f) sUp = -sUp;

        // Subtle warm/weathered plank tone variation per bay
        float shade = (i % 2 == 0) ? 0.92f : 0.86f;
        wood.setColor({shade, shade * 0.86f, shade * 0.74f}, 1.0f);
        wood.orientedBox(segC + Vec3(0.0f, h * 0.50f, 0.0f), sFwd, sUp, rgtH,
                         {sLen * 0.5f, h * 0.46f, 0.032f}, false, 0.74f);
        // Back horizontal stringer rails & beveled top cap rail
        post.orientedBox(segC + Vec3(0.0f, 0.24f, -0.055f), sFwd, sUp, rgtH,
                         {sLen * 0.5f, 0.045f, 0.030f}, false, 0.76f);
        post.orientedBox(segC + Vec3(0.0f, h - 0.22f, -0.055f), sFwd, sUp, rgtH,
                         {sLen * 0.5f, 0.045f, 0.030f}, false, 0.82f);
        post.orientedBox(segC + Vec3(0.0f, h + 0.018f, 0.0f), sFwd, sUp, rgtH,
                         {sLen * 0.5f, 0.025f, 0.072f}, true, 0.94f);

        // Tight per-span solid box (stays slim even for diagonal backyard fences!)
        addRotatedSolid(w, segC + Vec3(0.0f, h * 0.5f, 0.0f), yaw, sLen * 0.5f, h * 0.5f, 0.09f, SURF_WOOD);
    }

    // Grindable top cap edge (also easily jumped on foot or ollied!)
    w.addEdge({a + Vec3(0.0f, h + 0.04f, 0.0f), b + Vec3(0.0f, h + 0.04f, 0.0f),
               {0, 1, 0}, EDGE_LEDGE, -1, -1});
}

void addLighthouse(WorldBuildContext& ctx, const Vec3& pos, float height, int cell) {
    ParkBatcher& b = ctx.batcher;
    World& w = ctx.world;
    int c = resolveCell(cell, pos.x, pos.z);

    const float h     = clampf(height, 14.0f, 36.0f);
    const float deckY = h - 4.2f; // lookout gallery floor height above pos.y
    const float rBot  = 3.30f;
    const float rTop  = 2.25f;

    auto& rock   = b.get(c, MAT_CLIFF_ROCK, true, LOD_MACRO);
    auto& white  = b.get(c, MAT_MARBLE_PLAZA, true, LOD_MACRO);
    auto& red    = b.get(c, MAT_CURB_RED, true, LOD_MACRO);
    auto& conc   = b.get(c, MAT_ARCH_CONCRETE, true, LOD_MACRO);
    auto& steel  = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    auto& chrom  = b.get(c, MAT_METAL_CHROME, true, LOD_OBSTACLE);
    auto& glass  = b.get(c, MAT_GLASS_TOWER, false, LOD_OBSTACLE);
    auto& beacon = b.get(c, MAT_MARBLE_PLAZA, false, LOD_MACRO, true);

    // 1) Heavy coastal stone plinth foundation
    rock.setColor({0.88f, 0.84f, 0.78f}, 1.0f);
    rock.setUVScale(0.28f);
    rock.cylinderTaper(pos + Vec3(0, -0.35f, 0), pos + Vec3(0, 1.25f, 0), 3.95f, 3.55f, 16, false, true);

    // 2) Iconic 5-band alternating Red-and-White tapered cylindrical lighthouse tower
    const int bands = 5;
    for (int k = 0; k < bands; k++) {
        float t0 = k / (float)bands;
        float t1 = (k + 1) / (float)bands;
        float y0 = lerpf(1.15f, deckY - 0.25f, t0);
        float y1 = lerpf(1.15f, deckY - 0.25f, t1);
        float rb = lerpf(rBot, rTop, t0);
        float rt = lerpf(rBot, rTop, t1);
        MeshBuilder& mb = (k % 2 == 0) ? white : red;
        mb.setColor((k % 2 == 0) ? Vec3(0.98f, 0.97f, 0.94f) : Vec3(0.92f, 0.22f, 0.18f), 1.0f);
        mb.setUVScale(0.32f);
        mb.cylinderTaper(pos + Vec3(0, y0, 0), pos + Vec3(0, y1, 0), rb, rt, 18, false, (k == bands - 1));
    }

    // Recessed coastal timber/steel entry door at base (-Z side, opposite stair entry at +X!)
    steel.setColor({0.20f, 0.24f, 0.28f}, 1.0f);
    steel.setUVScale(0.6f);
    steel.bevelBox(pos + Vec3(0.0f, 1.35f, -rBot + 0.15f), {0.68f, 1.15f, 0.35f}, 0.04f, false, 0.75f);

    // Porthole windows rising up tower shaft
    glass.setColor({0.38f, 0.56f, 0.72f}, 1.0f);
    for (int p = 0; p < 4; p++) {
        float ty = lerpf(0.22f, 0.80f, p / 3.0f);
        float wy = lerpf(1.2f, deckY - 1.0f, ty);
        float wr = lerpf(rBot, rTop, ty);
        float wa = p * 1.45f + 0.8f;
        Vec3 wDir(std::cos(wa), 0.0f, std::sin(wa));
        steel.cylinder(pos + wDir * (wr - 0.12f) + Vec3(0, wy, 0),
                       pos + wDir * (wr + 0.08f) + Vec3(0, wy, 0), 0.44f, 10, true);
        glass.cylinder(pos + wDir * (wr - 0.04f) + Vec3(0, wy, 0),
                       pos + wDir * (wr + 0.11f) + Vec3(0, wy, 0), 0.34f, 10, true);
    }

    // Stacked inscribed core solids strictly inside tapered tower (zero interference with spiral stairs!)
    const int coreSlices = 5;
    for (int s = 0; s < coreSlices; s++) {
        float t0 = s / (float)coreSlices;
        float t1 = (s + 1) / (float)coreSlices;
        float rSafe = lerpf(rBot, rTop, t1) * 0.66f;
        w.addSolid({{pos.x - rSafe, pos.y + t0 * deckY, pos.z - rSafe},
                    {pos.x + rSafe, pos.y + t1 * deckY, pos.z + rSafe}, SURF_CONCRETE});
    }

    // 3) Climbable Exterior Spiral Staircase (1.5 turns, <=0.30m step rise -> effortless on foot & board!)
    const int nSteps = std::max(36, (int)std::ceil(deckY / 0.30f));
    const float totalSpin = 1.5f * TAU; // 540 deg wrap
    const float stairW = 1.48f;
    conc.setColor({0.90f, 0.89f, 0.86f}, 1.0f);
    conc.setUVScale(0.45f);
    chrom.setColor({0.94f, 0.96f, 0.99f}, 1.0f);
    chrom.setUVScale(1.0f);

    std::vector<Vec3> railChain;
    railChain.reserve((size_t)(nSteps / 3 + 3));
    Vec3 prevRailPt;
    bool hasPrevRail = false;

    for (int i = 1; i <= nSteps; i++) {
        float t   = i / (float)nSteps;
        float sy  = t * deckY;
        float th  = t * totalSpin;
        float rTw = lerpf(rBot, rTop, t);
        float rMid = rTw + stairW * 0.46f;
        float rOut = rTw + stairW - 0.06f;

        Vec3 rDir(std::cos(th), 0.0f, std::sin(th));
        Vec3 tDir(-rDir.z, 0.0f, rDir.x);

        Vec3 treadC = pos + rDir * rMid + Vec3(0.0f, sy - 0.06f, 0.0f);
        conc.orientedBox(treadC, rDir, {0, 1, 0}, tDir, {stairW * 0.54f, 0.06f, 0.46f}, true, 0.86f);
        // Steel cantilever bracket anchoring tread into lighthouse masonry
        steel.cylinder(pos + rDir * (rTw - 0.15f) + Vec3(0.0f, sy - 0.55f, 0.0f),
                       pos + rDir * (rOut - 0.12f) + Vec3(0.0f, sy - 0.09f, 0.0f), 0.045f, 6, false);

        // Overlapping tight solid step pad (dy <= 0.30m < World::STEP & STEP_WALK -> zero snag!)
        Vec3 sPos = pos + rDir * rMid;
        w.addSolid({{sPos.x - 0.62f, pos.y + sy - 0.24f, sPos.z - 0.62f},
                    {sPos.x + 0.62f, pos.y + sy,         sPos.z + 0.62f}, SURF_METAL});

        // Continuous outer spiral chrome safety handrail
        Vec3 railPt = pos + rDir * rOut + Vec3(0.0f, sy + 0.96f, 0.0f);
        if (hasPrevRail) {
            chrom.cylinder(prevRailPt, railPt, 0.036f, 7, false);
            chrom.cylinder(prevRailPt - Vec3(0, 0.44f, 0), railPt - Vec3(0, 0.44f, 0), 0.020f, 5, false);
        }
        if (i % 2 == 0 || i == 1 || i == nSteps) {
            steel.cylinder(pos + rDir * rOut + Vec3(0.0f, sy - 0.06f, 0.0f), railPt, 0.028f, 6, true);
        }
        if (i == 1 || i == nSteps || i % 3 == 0) {
            railChain.push_back(railPt + Vec3(0.0f, 0.015f, 0.0f));
        }
        prevRailPt = railPt;
        hasPrevRail = true;
    }
    ctx.addEdgeChain(railChain, {0, 1, 0}, EDGE_RAIL, false);

    // Ground entry landing apron at th = 0 (+X side)
    conc.bevelBox(pos + Vec3(rBot + 0.85f, 0.06f, -0.35f), {1.05f, 0.06f, 0.95f}, 0.02f, false, 0.82f);

    // 4) Top Lookout Gallery Platform (y = pos.y + deckY, radius 3.85m, 360-deg ocean vista!)
    const float galR = 3.85f;
    conc.setColor({0.92f, 0.91f, 0.88f}, 1.0f);
    conc.cylinder(pos + Vec3(0, deckY - 0.36f, 0), pos + Vec3(0, deckY, 0), galR, 20, true);
    // Decorative steel corbel brackets supporting gallery overhang
    red.setColor({0.88f, 0.22f, 0.18f}, 1.0f);
    for (int k = 0; k < 12; k++) {
        float a = (k / 12.0f) * TAU;
        Vec3 rDir(std::cos(a), 0.0f, std::sin(a));
        red.cylinder(pos + rDir * (rTop - 0.08f) + Vec3(0, deckY - 1.45f, 0),
                     pos + rDir * (galR - 0.22f) + Vec3(0, deckY - 0.32f, 0), 0.09f, 6, false);
    }

    // Rock-solid overlapping gallery deck collision (leaves zero gap at stair arrival!)
    // Full square core + 4 cardinal wing pads inscribed cleanly inside r = 3.85m
    w.addSolid({{pos.x - 2.95f, pos.y + deckY - 0.36f, pos.z - 2.95f},
                {pos.x + 2.95f, pos.y + deckY,         pos.z + 2.95f}, SURF_CONCRETE});
    w.addSolid({{pos.x - 3.70f, pos.y + deckY - 0.36f, pos.z - 1.55f},
                {pos.x + 3.70f, pos.y + deckY,         pos.z + 1.55f}, SURF_CONCRETE});
    w.addSolid({{pos.x - 1.55f, pos.y + deckY - 0.36f, pos.z - 3.70f},
                {pos.x + 1.55f, pos.y + deckY,         pos.z + 3.70f}, SURF_CONCRETE});

    // Circular gallery railing leaving a clean 2.0m entry opening at spiral arrival (thEnd = PI!)
    const int railSegs = 16;
    const float openTh = wrapAngle(totalSpin); // PI (-X side)
    std::vector<Vec3> galRailPts;
    for (int i = 0; i < railSegs; i++) {
        float a0 = (i / (float)railSegs) * TAU;
        float a1 = ((i + 1) / (float)railSegs) * TAU;
        float aMid = 0.5f * (a0 + a1);
        if (std::fabs(wrapAngle(aMid - openTh)) < 0.34f) {
            if (galRailPts.size() >= 2) ctx.addEdgeChain(galRailPts, {0, 1, 0}, EDGE_RAIL, false);
            galRailPts.clear();
            continue;
        }
        Vec3 p0 = pos + Vec3(std::cos(a0) * (galR - 0.14f), deckY, std::sin(a0) * (galR - 0.14f));
        Vec3 p1 = pos + Vec3(std::cos(a1) * (galR - 0.14f), deckY, std::sin(a1) * (galR - 0.14f));
        chrom.cylinder(p0 + Vec3(0, 1.04f, 0), p1 + Vec3(0, 1.04f, 0), 0.038f, 8, true);
        chrom.cylinder(p0 + Vec3(0, 0.52f, 0), p1 + Vec3(0, 0.52f, 0), 0.022f, 6, false);
        steel.cylinder(p0, p0 + Vec3(0, 1.06f, 0), 0.030f, 6, true);
        if (galRailPts.empty()) galRailPts.push_back(p0 + Vec3(0, 1.06f, 0));
        galRailPts.push_back(p1 + Vec3(0, 1.06f, 0));
    }
    if (galRailPts.size() >= 2) ctx.addEdgeChain(galRailPts, {0, 1, 0}, EDGE_RAIL, false);

    // 5) Lantern Room, Glowing Fresnel Beacon Core & Red Copper Dome Roof
    red.setColor({0.90f, 0.22f, 0.18f}, 1.0f);
    red.cylinder(pos + Vec3(0, deckY, 0), pos + Vec3(0, deckY + 0.95f, 0), 1.72f, 16, true);
    glass.setColor({0.78f, 0.92f, 0.98f}, 1.0f);
    glass.cylinder(pos + Vec3(0, deckY + 0.95f, 0), pos + Vec3(0, deckY + 2.85f, 0), 1.62f, 16, false);
    for (int m = 0; m < 8; m++) {
        float ma = (m / 8.0f) * TAU;
        Vec3 md(std::cos(ma) * 1.65f, 0.0f, std::sin(ma) * 1.65f);
        steel.cylinder(pos + md + Vec3(0, deckY + 0.92f, 0),
                       pos + md + Vec3(0, deckY + 2.90f, 0), 0.045f, 6, true);
    }
    // Bright glowing Fresnel lantern core + point-light registration
    beacon.setColor({1.0f, 0.92f, 0.60f}, 1.0f);
    beacon.cylinder(pos + Vec3(0, deckY + 1.25f, 0), pos + Vec3(0, deckY + 2.55f, 0), 0.92f, 12, true);
    beacon.sphere(pos + Vec3(0, deckY + 1.90f, 0), 1.08f, 12, 8);
    ctx.addFloodlight(pos + Vec3(0.0f, deckY + 2.1f, 0.0f));

    // Classic crimson dome roof + brass/chrome lightning finial spire
    red.cylinderTaper(pos + Vec3(0, deckY + 2.85f, 0), pos + Vec3(0, deckY + 3.05f, 0), 1.92f, 1.85f, 16, true, true);
    red.cone(pos + Vec3(0, deckY + 3.05f, 0), pos + Vec3(0, deckY + 4.35f, 0), 1.80f, 16, true);
    chrom.sphere(pos + Vec3(0, deckY + 4.42f, 0), 0.22f, 8, 6);
    chrom.cylinderTaper(pos + Vec3(0, deckY + 4.55f, 0), pos + Vec3(0, deckY + 5.75f, 0), 0.06f, 0.015f, 6, false, true);

    // Central lantern house solid so players walk cleanly around the 2.1m-wide lookout gallery!
    w.addSolid({{pos.x - 1.55f, pos.y + deckY, pos.z - 1.55f},
                {pos.x + 1.55f, pos.y + deckY + 4.2f, pos.z + 1.55f}, SURF_METAL});
}

void addPortCrane(WorldBuildContext& ctx, const Vec3& pos, float yaw,
                  float height, int cell) {
    ParkBatcher& b = ctx.batcher;
    World& w = ctx.world;
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);

    const float h = clampf(height, 18.0f, 44.0f);
    const float legX = 5.8f;    // 11.6m portal clear along fwd
    const float legZ = 8.2f;    // 16.4m clear span along right (straddles 3-4 container rows!)
    const float portalY = h * 0.56f;
    const float boomY   = h * 0.64f;
    const float boomBack = -14.0f;
    const float boomFront = 26.0f;

    auto& blue  = b.get(c, MAT_METAL_STEEL, true, LOD_MACRO);
    auto& dark  = b.get(c, MAT_CORRUGATED_METAL, true, LOD_MACRO);
    auto& yel   = b.get(c, MAT_CURB_YELLOW, true, LOD_OBSTACLE);
    auto& glass = b.get(c, MAT_GLASS_TOWER, false, LOD_OBSTACLE);
    auto& lamp  = b.get(c, MAT_CURB_RED, false, LOD_DETAIL, true);

    const Vec3 portBlue{0.16f, 0.44f, 0.76f};
    const Vec3 deepBlue{0.11f, 0.31f, 0.56f};

    // 1) Ground crane rails & heavy bogie wheel trucks at 4 portal corners
    dark.setColor({0.26f, 0.29f, 0.33f}, 1.0f);
    dark.setUVScale(0.45f);
    yel.setColor({0.98f, 0.84f, 0.16f}, 1.0f);
    for (float sz : {-legZ, legZ}) {
        // Steel crane track rail beneath bogies along +/-fwd
        dark.orientedBox(f.pt(0.0f, 0.08f, sz), f.fwd, f.up, f.right, {legX + 3.2f, 0.08f, 0.24f}, false, 0.72f);
        for (float sx : {-legX, legX}) {
            // Bogie wheel beam + safety yellow bumper ends
            dark.orientedBox(f.pt(sx, 0.72f, sz), f.fwd, f.up, f.right, {1.25f, 0.62f, 0.75f}, false, 0.70f);
            yel.orientedBox(f.pt(sx, 0.42f, sz), f.fwd, f.up, f.right, {1.32f, 0.18f, 0.80f}, false, 0.84f);
            // Solid collision around each bogie leg base (middle container span stays 100% open!)
            addRotatedSolid(w, f.pt(sx, portalY * 0.5f, sz), yaw, 1.05f, portalY * 0.5f, 0.82f, SURF_METAL);
        }
        // Lower sill beam tying the 2 bogies along fwd on each side
        blue.setColor(deepBlue, 1.0f);
        blue.setUVScale(0.32f);
        blue.orientedBox(f.pt(0.0f, 1.35f, sz), f.fwd, f.up, f.right, {legX - 0.5f, 0.45f, 0.55f}, true, 0.76f);
    }

    // 2) Towering Blue Industrial A-Frame Portal Legs & Cross-Portal Box Girders
    blue.setColor(portBlue, 1.0f);
    blue.setUVScale(0.28f);
    for (float sz : {-legZ, legZ}) {
        float topZ = sz * 0.88f;
        // Twin angled A-frame main leg columns rising to crane apex
        blue.cylinder(f.pt(-legX, 1.2f, sz), f.pt(-1.35f, h, topZ), 0.56f, 8, true);
        blue.cylinder(f.pt( legX, 1.2f, sz), f.pt( 1.35f, h, topZ), 0.56f, 8, true);
        // Horizontal portal brace & mid cross-strut on each leg frame
        blue.cylinder(f.pt(-legX * 0.58f, portalY, sz * 0.94f),
                      f.pt( legX * 0.58f, portalY, sz * 0.94f), 0.44f, 8, true);
        blue.cylinder(f.pt(-legX * 0.78f, portalY * 0.52f, sz * 0.97f),
                      f.pt( legX * 0.78f, portalY * 0.52f, sz * 0.97f), 0.30f, 6, true);
    }
    // Overhead portal cross-girders spanning across container lanes at portalY and apex y=h
    blue.setColor(portBlue * 1.06f, 1.0f);
    blue.orientedBox(f.pt(-3.2f, portalY, 0.0f), f.fwd, f.up, f.right, {0.65f, 0.75f, legZ * 0.96f}, true, 0.82f);
    blue.orientedBox(f.pt( 3.2f, portalY, 0.0f), f.fwd, f.up, f.right, {0.65f, 0.75f, legZ * 0.96f}, true, 0.82f);
    blue.orientedBox(f.pt( 0.0f, h - 0.55f, 0.0f), f.fwd, f.up, f.right, {1.55f, 0.65f, legZ * 0.90f}, true, 0.88f);

    // 3) Elevated Cantilevered Horizontal Lattice Boom (boomBack -> boomFront along +fwd!)
    blue.setColor(portBlue, 1.0f);
    for (float bz : {-3.6f, 3.6f}) {
        blue.trussSpan(f.pt(boomBack, boomY, bz), f.pt(boomFront, boomY, bz),
                       1.15f, 1.45f, 14, 0.14f, 0.065f);
        // Diagonal forestay & backstay tension cables from crane apex down to boom!
        dark.setColor({0.22f, 0.25f, 0.30f}, 1.0f);
        dark.cylinder(f.pt(0.0f, h - 0.4f, bz * 1.65f), f.pt(boomFront - 2.5f, boomY + 0.7f, bz), 0.11f, 6, false);
        dark.cylinder(f.pt(0.0f, h - 0.4f, bz * 1.65f), f.pt(boomFront * 0.55f, boomY + 0.7f, bz), 0.10f, 6, false);
        dark.cylinder(f.pt(0.0f, h - 0.4f, bz * 1.65f), f.pt(boomBack + 1.5f,  boomY + 0.7f, bz), 0.11f, 6, false);
    }
    // Transverse tie struts linking twin boom girders
    for (float bx = boomBack + 1.0f; bx <= boomFront - 0.5f; bx += 5.5f) {
        blue.cylinder(f.pt(bx, boomY + 0.65f, -3.6f), f.pt(bx, boomY + 0.65f, 3.6f), 0.15f, 6, true);
    }

    // 4) Machinery House, Glass Operator Cab & Suspended Yellow Container Spreader Trolley
    dark.setColor({0.90f, 0.92f, 0.94f}, 1.0f);
    dark.orientedBox(f.pt(-5.5f, boomY + 2.15f, 0.0f), f.fwd, f.up, f.right, {3.8f, 1.45f, 3.4f}, true, 0.86f);
    // Suspended glass operator cab under forward boom
    blue.setColor(deepBlue, 1.0f);
    blue.orientedBox(f.pt(7.2f, boomY - 2.1f, 0.0f), f.fwd, f.up, f.right, {1.75f, 1.15f, 1.45f}, true, 0.84f);
    glass.setColor({0.46f, 0.68f, 0.82f}, 1.0f);
    glass.orientedBox(f.pt(8.98f, boomY - 2.15f, 0.0f), f.fwd, f.up, f.right, {0.06f, 0.82f, 1.22f}, false, 0.94f);

    // Trolley & yellow spreader bar hanging by 4 steel hoist ropes at x = +14.5m
    const float trX = 14.5f;
    const float sprY = h * 0.38f;
    dark.setColor({0.20f, 0.22f, 0.26f}, 1.0f);
    dark.orientedBox(f.pt(trX, boomY - 0.55f, 0.0f), f.fwd, f.up, f.right, {1.6f, 0.35f, 3.7f}, true, 0.82f);
    yel.setColor({0.98f, 0.82f, 0.16f}, 1.0f);
    yel.orientedBox(f.pt(trX, sprY, 0.0f), f.fwd, f.up, f.right, {1.35f, 0.28f, 4.8f}, true, 0.90f);
    for (float rx : {-1.1f, 1.1f}) {
        for (float rz : {-2.8f, 2.8f}) {
            dark.cylinder(f.pt(trX + rx, boomY - 0.75f, rz), f.pt(trX + rx, sprY + 0.22f, rz), 0.045f, 5, false);
        }
    }

    // Glowing red aviation warning lights on crane apex
    lamp.setColor({1.0f, 0.22f, 0.14f}, 1.0f);
    lamp.sphere(f.pt(0.0f, h + 0.45f, -legZ * 0.82f), 0.34f, 8, 6);
    lamp.sphere(f.pt(0.0f, h + 0.45f,  legZ * 0.82f), 0.34f, 8, 6);
}

void addWoodHalfpipe(WorldBuildContext& ctx, const Vec3& pos, float yaw,
                     float width, float height, float flatLen, int cell) {
    ParkBatcher& b = ctx.batcher;
    World& w = ctx.world;
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);

    const float W     = clampf(width,   4.0f, 20.0f);
    const float H     = clampf(height,  1.2f,  4.5f);
    const float F     = clampf(flatLen, 2.0f, 12.0f);
    const float halfW = W * 0.5f;
    const float halfF = F * 0.5f;
    const float trRun = H * 1.48f;
    const float k     = 0.945f;
    const float deckD = 1.55f;
    const float baseLift = 0.04f; // slight timber baseplate lift prevents ground z-fighting!

    auto& skW   = b.get(c, MAT_SKATELITE, true, LOD_OBSTACLE);
    auto& wood  = b.get(c, MAT_PIER_WOOD, true, LOD_OBSTACLE);
    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_OBSTACLE);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);

    // 1) Flush Skatelite flat bottom + twin smooth quarterpipe transitions + top decks
    skW.setColor({0.98f, 0.94f, 0.87f}, 1.0f);
    skW.setUVScale(0.36f);
    // Flat bottom deck
    skW.orientedBox(f.pt(0.0f, baseLift * 0.5f, 0.0f), f.fwd, f.up, f.right,
                    {halfF + 0.04f, baseLift * 0.5f, halfW}, false, 0.86f);
    // +fwd & -fwd curved wooden transitions + 1.55m top decks
    skW.quarterPipe(f.pt( halfF, baseLift, 0.0f),  f.fwd, W, trRun, H, 16, k, deckD, true, true);
    skW.quarterPipe(f.pt(-halfF, baseLift, 0.0f), -f.fwd, W, trRun, H, 16, k, deckD, true, true);

    // Warm timber framing fascia strips along outer rear deck edges + side stud trim
    wood.setColor({0.84f, 0.74f, 0.60f}, 1.0f);
    wood.setUVScale(0.50f);
    const float xLip  = halfF + trRun;
    const float xBack = xLip + deckD;
    for (float sgn : {-1.0f, 1.0f}) {
        wood.orientedBox(f.pt(sgn * (xBack + 0.04f), (baseLift + H) * 0.5f, 0.0f),
                         f.fwd, f.up, f.right, {0.06f, (baseLift + H) * 0.5f, halfW + 0.04f}, false, 0.74f);
        // Rear top-deck safety guardrail on both platforms
        Vec3 rA = f.pt(sgn * (xBack - 0.12f), baseLift + H, -halfW + 0.15f);
        Vec3 rB = f.pt(sgn * (xBack - 0.12f), baseLift + H,  halfW - 0.15f);
        steel.setColor({0.26f, 0.29f, 0.34f}, 1.0f);
        steel.cylinder(rA + Vec3(0, 0.98f, 0), rB + Vec3(0, 0.98f, 0), 0.036f, 8, true);
        steel.cylinder(rA + Vec3(0, 0.48f, 0), rB + Vec3(0, 0.48f, 0), 0.024f, 6, true);
        int posts = std::max(2, (int)std::round(W / 2.6f));
        for (int p = 0; p <= posts; p++) {
            Vec3 pp = rA.lerp(rB, p / (float)posts);
            steel.cylinder(pp, pp + Vec3(0, 1.02f, 0), 0.030f, 6, true);
        }
    }

    // 2) Welded Galvanized Chrome Coping Pipes & EDGE_COPING on BOTH lips!
    chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
    chrom.setUVScale(1.0f);
    const float copY = baseLift + H + 0.036f;
    for (float sgn : {-1.0f, 1.0f}) {
        Vec3 cA = f.pt(sgn * xLip, copY, -halfW);
        Vec3 cB = f.pt(sgn * xLip, copY,  halfW);
        chrom.cylinder(cA, cB, 0.046f, 10, true);
        Vec3 copN = (f.up * 0.92f - f.fwd * (sgn * 0.39f)).normalized();
        w.addEdge({cA + Vec3(0, 0.012f, 0), cB + Vec3(0, 0.012f, 0), copN, EDGE_COPING, -1, -1});
    }

    // 3) Single Continuous Rotated SplineRibbon Collision matching both transitions + flat + decks to <1mm!
    SplineRibbon rib;
    rib.surf = SURF_WOOD;
    rib.alwaysOnRamp = true;
    rib.isDitch = false;
    const int trSegs = 12;
    const float denom = 1.0f - std::sqrt(1.0f - k * k);
    auto evalQP = [&](float u) -> float {
        float s = k * clampf(u, 0.0f, 1.0f);
        float rt = std::sqrt(std::max(1e-5f, 1.0f - s * s));
        return baseLift + H * (1.0f - rt) / denom;
    };
    rib.nodes.reserve((size_t)(trSegs * 2 + 6));
    // -fwd rear deck -> -fwd lip
    rib.nodes.push_back({f.pt(-xBack, baseLift + H, 0.0f), halfW, 0, 0, 0, 0.94f, 0});
    rib.nodes.push_back({f.pt(-0.5f * (xLip + xBack), baseLift + H, 0.0f), halfW, 0, 0, 0, 0.94f, 0});
    // -fwd curved transition down to -halfF
    for (int i = 0; i <= trSegs; i++) {
        float u = 1.0f - i / (float)trSegs; // 1 -> 0
        float lx = -halfF - u * trRun;
        rib.nodes.push_back({f.pt(lx, evalQP(u), 0.0f), halfW, 0, 0, 0, 0.94f, 0});
    }
    // +fwd curved transition from +halfF up to +lip
    for (int i = 0; i <= trSegs; i++) {
        float u = i / (float)trSegs; // 0 -> 1
        float lx = halfF + u * trRun;
        rib.nodes.push_back({f.pt(lx, evalQP(u), 0.0f), halfW, 0, 0, 0, 0.94f, 0});
    }
    // +fwd lip -> +fwd rear deck
    rib.nodes.push_back({f.pt(0.5f * (xLip + xBack), baseLift + H, 0.0f), halfW, 0, 0, 0, 0.94f, 0});
    rib.nodes.push_back({f.pt(xBack, baseLift + H, 0.0f), halfW, 0, 0, 0, 0.94f, 0});
    ctx.addRibbon(std::move(rib));

    // 4) Structural backing solids strictly beneath both outer top decks (prevents clipping from outside!)
    int nBack = std::max(2, (int)std::ceil(W / 2.2f));
    for (float sgn : {-1.0f, 1.0f}) {
        float bx = sgn * (xLip + deckD * 0.54f);
        for (int i = 0; i < nBack; i++) {
            float lz = lerpf(-halfW + 0.65f, halfW - 0.65f, (nBack > 1) ? (i / (float)(nBack - 1)) : 0.5f);
            addRotatedSolid(w, f.pt(bx, (baseLift + H - 0.16f) * 0.5f, lz), yaw,
                            deckD * 0.44f, (baseLift + H - 0.16f) * 0.5f, 0.62f, SURF_WOOD);
        }
    }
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

    bark.setColor({0.88f, 0.82f, 0.74f}, 1.0f);
    bark.setUVScale(0.95f);

    // Subtle organic trunk curve + flared root buttress base
    float trunkH = 2.30f * scale;
    float leanX = (randf(seed) - 0.5f) * 0.24f * scale;
    float leanZ = (randf(seed) - 0.5f) * 0.24f * scale;
    Vec3 pRoot = basePos + Vec3(0.0f, 0.38f * scale, 0.0f);
    Vec3 pMid  = basePos + Vec3(leanX * 0.45f, trunkH * 0.54f, leanZ * 0.45f);
    Vec3 pFork = basePos + Vec3(leanX, trunkH, leanZ);

    bark.cylinderTaper(basePos, pRoot, 0.30f * scale, 0.20f * scale, 8, false, false);
    bark.cylinderTaper(pRoot,   pMid,  0.20f * scale, 0.155f * scale, 8, false, false);
    bark.cylinderTaper(pMid,    pFork, 0.155f * scale, 0.125f * scale, 8, false, true);

    struct CanopyNode { Vec3 pos; float radius; float tier; }; // tier: 0=lower, 0.5=mid, 1=crown
    std::vector<CanopyNode> nodes;
    nodes.reserve(18);

    // Central high sunlit leader bough
    Vec3 leaderTip = pFork + Vec3(-leanX * 0.3f, 1.55f * scale, -leanZ * 0.3f);
    bark.cylinderTaper(pFork, leaderTip, 0.090f * scale, 0.036f * scale, 6, false, true);
    nodes.push_back({leaderTip + Vec3(0.0f, 0.25f * scale, 0.0f), 1.30f * scale, 1.0f});
    nodes.push_back({pFork.lerp(leaderTip, 0.52f), 1.05f * scale, 0.45f});

    // 5 primary arching boughs + forked secondary upper & outer spreading limbs
    const int nBranches = 5;
    float baseYaw = randf(seed) * TAU;
    for (int i = 0; i < nBranches; i++) {
        float yaw = baseYaw + (i / (float)nBranches) * TAU + (randf(seed) - 0.5f) * 0.34f;
        float pitch = 0.46f + randf(seed) * 0.36f;
        float bLen  = (1.30f + randf(seed) * 0.55f) * scale;
        Vec3 bDir(std::cos(yaw) * std::cos(pitch), std::sin(pitch), std::sin(yaw) * std::cos(pitch));
        Vec3 bStart = pMid.lerp(pFork, 0.68f + 0.32f * (i % 2));
        Vec3 bMid   = bStart + bDir * (bLen * 0.56f);
        Vec3 bEnd   = bStart + bDir * bLen;
        bark.cylinderTaper(bStart, bMid, 0.092f * scale, 0.060f * scale, 6, false, false);
        bark.cylinderTaper(bMid,   bEnd, 0.060f * scale, 0.030f * scale, 5, false, true);

        // Lower-outer spreading foliage pad
        nodes.push_back({bEnd, (0.94f + randf(seed) * 0.28f) * scale, 0.22f + 0.20f * randf(seed)});

        // Secondary upward-reaching sunlit sub-limb
        float yawUp = yaw + ((i % 2 == 0) ? 0.48f : -0.48f);
        Vec3 dirUp(std::cos(yawUp) * 0.52f, 0.85f, std::sin(yawUp) * 0.52f);
        Vec3 tipUp = bMid + dirUp * (bLen * 0.78f);
        bark.cylinderTaper(bMid, tipUp, 0.052f * scale, 0.022f * scale, 5, false, true);
        nodes.push_back({tipUp, (0.86f + randf(seed) * 0.28f) * scale, 0.72f + 0.26f * randf(seed)});

        // Secondary lateral sub-twig filling gaps between primary boughs
        if (i % 2 == 0) {
            float yawLat = yaw - 0.62f;
            Vec3 dirLat(std::cos(yawLat) * 0.80f, 0.60f, std::sin(yawLat) * 0.80f);
            Vec3 tipLat = bMid + dirLat * (bLen * 0.58f);
            bark.cylinderTaper(bMid, tipLat, 0.042f * scale, 0.018f * scale, 5, false, true);
            nodes.push_back({tipLat, (0.78f + randf(seed) * 0.22f) * scale, 0.48f});
        }
    }

    // Subtle warm sunlit California foliage variety per tree (coastal olive-green -> warm golden sycamore)
    float warmth = randf(seed);
    Vec3 lowCol  = Vec3(lerpf(0.56f, 0.68f, warmth), lerpf(0.70f, 0.78f, warmth), lerpf(0.42f, 0.44f, warmth));
    Vec3 midCol  = Vec3(lerpf(0.76f, 0.90f, warmth), lerpf(0.90f, 0.96f, warmth), lerpf(0.54f, 0.56f, warmth));
    Vec3 topCol  = Vec3(lerpf(0.96f, 1.06f, warmth), lerpf(1.04f, 1.06f, warmth), lerpf(0.68f, 0.66f, warmth));

    // Spherical canopy center for smooth AAA transferred foliage normals (catches golden-hour rim light!)
    Vec3 canopyCenter = pFork + Vec3(0.0f, 1.05f * scale, 0.0f);

    for (const auto& cn : nodes) {
        float t = clampf(cn.tier, 0.0f, 1.0f);
        Vec3 tint = (t < 0.5f) ? lowCol.lerp(midCol, t * 2.0f) : midCol.lerp(topCol, (t - 0.5f) * 2.0f);
        float aoC = lerpf(0.66f, 1.00f, t);
        leaf.setColor(tint, aoC);

        // Smooth outward canopy normal for this foliage sub-crown
        Vec3 outN = cn.pos - canopyCenter;
        outN = (outN.len2() > 1e-4f) ? (outN.normalized() * 0.68f + Vec3(0.0f, 0.74f, 0.0f)).normalized()
                                     : Vec3(0.0f, 1.0f, 0.0f);

        // Many small cards scattered through the sub-crown: reads as a dense rounded canopy
        // instead of a few oversized leaf planes
        const int nCards = 16;
        for (int p = 0; p < nCards; p++) {
            float ang  = randf(seed) * TAU;
            float tilt = 0.15f + randf(seed) * 1.10f;
            float cardR = cn.radius * (0.56f + randf(seed) * 0.18f);
            Vec3 rAxis(std::cos(ang), 0.0f, std::sin(ang));
            Vec3 fAxis(-std::sin(ang), 0.0f, std::cos(ang));
            Vec3 uAxis = (Vec3(0.0f, 1.0f, 0.0f) * std::cos(tilt) + fAxis * std::sin(tilt)).normalized();

            float oy = randf(seed) * 2.0f - 1.0f;
            float oa = randf(seed) * TAU;
            float orad = std::sqrt(std::max(0.0f, 1.0f - oy * oy)) * 0.80f * cn.radius;
            Vec3 cpos = cn.pos + Vec3(std::cos(oa) * orad, oy * 0.62f * cn.radius, std::sin(oa) * orad);

            Vec3 p0 = cpos - rAxis * cardR - uAxis * cardR;
            Vec3 p1 = cpos + rAxis * cardR - uAxis * cardR;
            Vec3 p2 = cpos + rAxis * cardR + uAxis * cardR;
            Vec3 p3 = cpos - rAxis * cardR + uAxis * cardR;

            // Cards deep inside or low in the crown sit in shade
            float depth = clampf(0.5f + 0.5f * oy, 0.0f, 1.0f);
            float aoBot = lerpf(0.72f, 0.92f, t) * lerpf(0.86f, 1.0f, depth);
            float aoTop = lerpf(0.86f, 1.00f, t) * lerpf(0.90f, 1.0f, depth);
            leaf.quadUV(p0, p1, p2, p3, outN, {0.0f, 0.0f}, {2.0f, 0.0f}, {2.0f, 2.0f}, {0.0f, 2.0f},
                        aoBot, aoBot, aoTop, aoTop);
        }
    }
}

// ============================================================================
// MACRO ENVIRONMENT: EXPANDED SEAWALL, SKYLINE, RED BAY BRIDGE, HILLS & OCEAN
// ============================================================================

void addSeawallPromenade(ParkBatcher& b, World& w) {
    // Core Waterfront seawall promenade along Z = SEAWALL_Z (112.0), partitioned per 64-cell spatial grid!
    // Leaves clean cutouts at:
    //   1) West Coastal Arch Bridge Approach: X < -180.0 open to D10 Pelican Island Bridge (-188, 0, +96)!
    //   2) Wooden Boardwalk Pier entrance:    X in [PIER_X0, PIER_X1] = [-28, +12]
    //   3) Sandy Beach & Lifeguard Tower:     X in [+26, +156] (low coastal steps instead of high wall)
    //   4) East Harbor Quay Entry:            terminates cleanly at X = +188.0 so X = +190 opens into D8 Harbor!
    const float zWalk0 = WorldLayout::SEAWALL_Z;       // 112.0
    const float zWalk1 = WorldLayout::SEAWALL_Z + 3.4f;// 115.4
    const float zRail  = zWalk1 - 0.18f;

    struct Span { float x0, x1; bool hasRailing; bool hasWallDrop; };
    const Span spans[] = {
        {-180.0f, WorldLayout::PIER_X0, true,  true },  // West seawall & Waterfront Lot coast (open West for D10!)
        {WorldLayout::PIER_X0, WorldLayout::PIER_X1, false, true}, // Pier mouth (open deck entry!)
        {WorldLayout::PIER_X1,  26.0f, true,  true },  // Mid-coast seawall between Pier & Beach
        { 26.0f, 156.0f, false, false},                // Sandy Beach coast (low promenade curb!)
        {156.0f, 188.0f, true,  true }                 // East Bay Mega Park seawall (terminates cleanly at D8!)
    };

    for (const auto& sp : spans) {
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

    // West Coast Benchland Seawall along Z = +78..+80 (X[-396, -206]) framing Pelican Island Bay cleanly
    // while leaving X[-206, -180] wide open for the D10 Coastal Arch Bridge Approach & West Dam Road merge!
    for (float x = -396.0f; x < -206.0f - 0.05f; x += 38.0f) {
        float xNext = std::min(x + 38.0f, -206.0f);
        int cell = spatialCell(0.5f * (x + xNext), 79.0f);
        auto& wall = b.get(cell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
        wall.setColor({0.88f, 0.86f, 0.82f}, 1.0f);
        wall.setUVScale(0.32f);
        wall.boxMinMax({x, -2.0f, 78.8f}, {xNext, 0.35f, 80.2f}, false, 0.72f);
        w.addSolid({{x, 0.0f, 79.0f}, {xNext, 0.65f, 80.2f}, SURF_CONCRETE});
    }

    // Coastal palm tree avenue & decorative streetlamps along the core seawall promenade
    unsigned sd = 777;
    int idx = 0;
    for (float px = -174.0f; px <= 180.0f; px += 18.0f, idx++) {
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
        {0.54f, 0.78f, 0.94f}, // Pacific sky sapphire glass
        {0.48f, 0.76f, 0.82f}, // California coastal teal glass
        {0.86f, 0.74f, 0.62f}, // golden-hour warm bronze glass
        {0.44f, 0.60f, 0.78f}, // deep marina slate glass
        {0.76f, 0.84f, 0.88f}  // silver-mist curtain wall
    };
    const Vec3 pierPal[4] = {
        {0.92f, 0.87f, 0.78f}, // warm Santa Barbara limestone/stucco
        {0.82f, 0.83f, 0.85f}, // sunlit coastal concrete
        {0.92f, 0.78f, 0.68f}, // warm terracotta sandstone
        {0.70f, 0.73f, 0.77f}  // architectural granite
    };

    // ---- 1) V4 Expanded North Port Carverton Skyline Crescent (Z = -345..-430, strictly outside [-400,+400]x[-320,+320]!) ----
    struct TowerSpec { float x, z, wx, wz, h; int style, gIdx, pIdx; };
    const TowerSpec heroTowers[] = {
        // Front high-rise skyline row (Z = -348..-376) framing D7 Dam, D2 Uni & D9 Suburbs!
        {-290, -356, 26, 22,  62, 0, 0, 0},
        {-244, -364, 28, 24,  78, 1, 1, 1},
        {-196, -352, 24, 20,  58, 2, 2, 2},
        {-148, -368, 28, 24,  92, 0, 0, 1},
        { -98, -354, 26, 22,  72, 2, 4, 0},
        { -48, -372, 30, 26, 114, 1, 0, 3}, // Port Carverton Landmark Spire Tower!
        {   6, -360, 28, 24,  94, 0, 1, 0},
        {  58, -374, 30, 26, 108, 1, 3, 1},
        { 112, -358, 26, 22,  78, 2, 2, 2},
        { 164, -368, 28, 24,  88, 0, 4, 0},
        { 218, -354, 26, 22,  68, 1, 1, 2},
        { 272, -362, 26, 22,  64, 2, 0, 0},
        { 326, -356, 24, 20,  54, 0, 4, 1},
        // Rear towering financial-district backdrop layer (Z = -396..-428)
        {-260, -406, 30, 24,  86, 1, 3, 1},
        {-206, -414, 30, 24, 102, 0, 0, 0},
        {-152, -418, 28, 24,  92, 2, 1, 3},
        { -96, -410, 32, 26, 118, 1, 4, 1},
        { -22, -424, 34, 26, 132, 0, 0, 1},
        {  38, -420, 32, 26, 112, 2, 2, 0},
        {  96, -412, 30, 24,  96, 1, 3, 3},
        { 154, -416, 28, 24,  86, 0, 1, 0},
        { 214, -408, 28, 22,  78, 2, 4, 2},
        { 276, -404, 26, 22,  70, 0, 2, 1}
    };
    for (const auto& t : heroTowers) {
        addSkyscraperTower(b, cell, {t.x, -0.5f, t.z}, t.wx, t.wz, t.h,
                           glassPal[t.gIdx % 5], pierPal[t.pIdx % 4], t.style, sd);
    }

    // ---- 2) Iconic Red Port Carverton Suspension Bay Bridge (X = +445, Z = -40..+460, framing D8 Harbor!) ----
    auto& red   = b.getSkyline(MAT_CURB_RED);
    auto& steel = b.getSkyline(MAT_METAL_STEEL);
    auto& conc  = b.getSkyline(MAT_ARCH_CONCRETE);

    const float brX = 445.0f;
    const float brZ0 = -40.0f, brZ1 = 460.0f;
    const float deckY = 24.0f;
    const float pylonZs[2] = {110.0f, 285.0f};
    const float pylonH = 78.0f;

    conc.setColor({0.80f, 0.80f, 0.78f}, 1.0f);
    conc.setUVScale(0.10f);
    conc.boxMinMax({brX - 6.4f, deckY - 1.8f, brZ0}, {brX + 6.4f, deckY, brZ1}, false, 0.85f);
    steel.setColor({0.78f, 0.30f, 0.22f}, 1.0f);
    steel.boxMinMax({brX - 6.8f, deckY - 2.0f, brZ0}, {brX - 6.0f, deckY + 1.2f, brZ1}, false, 0.88f);
    steel.boxMinMax({brX + 6.0f, deckY - 2.0f, brZ0}, {brX + 6.8f, deckY + 1.2f, brZ1}, false, 0.88f);

    red.setColor({0.92f, 0.32f, 0.22f}, 1.0f);
    red.setUVScale(0.18f);
    for (float pz : pylonZs) {
        conc.box({brX, 0.5f, pz}, {10.5f, 3.6f, 5.4f}, false, 0.75f);
        for (float lx : {-7.2f, 7.2f}) {
            red.bevelBox({brX + lx, pylonH * 0.5f, pz}, {1.65f, pylonH * 0.5f, 2.15f}, 0.20f, false, 0.82f);
        }
        for (float sy : {20.5f, 40.0f, 58.0f, 74.5f}) {
            red.box({brX, sy, pz}, {7.2f, 1.65f, 1.55f}, false, 0.88f);
        }
    }

    steel.setColor({0.68f, 0.70f, 0.74f}, 1.0f);
    auto addCableSpan = [&](float zA, float yA, float zB, float yB, float sag, int segs) {
        for (float lx : {-7.2f, 7.2f}) {
            Vec3 prev(brX + lx, yA, zA);
            for (int i = 1; i <= segs; i++) {
                float t = i / (float)segs;
                float z = lerpf(zA, zB, t);
                float y = lerpf(yA, yB, t) - sag * 4.0f * t * (1.0f - t);
                Vec3 cur(brX + lx, y, z);
                steel.cylinder(prev, cur, 0.36f, 6, false);
                if (i < segs && (i % 2 == 0)) {
                    steel.cylinder({brX + lx, deckY, z}, cur, 0.13f, 5, false);
                }
                prev = cur;
            }
        }
    };
    addCableSpan(brZ0, deckY + 1.2f, pylonZs[0], pylonH - 1.8f, 16.0f, 10);
    addCableSpan(pylonZs[0], pylonH - 1.8f, pylonZs[1], pylonH - 1.8f, 44.0f, 14);
    addCableSpan(pylonZs[1], pylonH - 1.8f, brZ1, deckY + 1.2f, 16.0f, 10);

    // ---- 3) Dramatic Stratified California Coastal Cliffs (MAT_CLIFF_ROCK) cleanly outside [-400,+400]x[-320,+320] ----
    auto& cliff = b.getSkyline(MAT_CLIFF_ROCK);
    auto& cap   = b.getSkyline(MAT_GRASS);
    auto& bark  = b.getSkyline(MAT_BARK);
    auto& frond = b.getSkyline(MAT_PALM_FROND);
    cliff.setUVScale(1.0f);
    cap.setUVScale(0.032f);

    auto addCoastalCliffHeadland = [&](const Vec3& center, float rx, float ry, float rz,
                                       const Vec3& rockTint, const Vec3& grassTint, int groveTrees) {
        const int segA = 20;
        const float profR[6]  = { 1.00f, 0.86f, 0.80f, 0.67f, 0.61f, 0.54f };
        const float profH[6]  = { 0.00f, 0.28f, 0.40f, 0.76f, 0.87f, 0.94f };
        const float profAO[6] = { 0.68f, 0.82f, 0.76f, 0.92f, 0.86f, 0.96f };

        auto ridgeFactor = [&](float a, int tier) -> float {
            float r = 1.0f
                    + 0.15f * std::sin(2.0f * a + center.x * 0.043f)
                    + 0.11f * std::cos(3.0f * a + center.z * 0.037f)
                    + 0.06f * std::sin(5.0f * a + tier * 0.65f + center.x * 0.02f);
            return clampf(r, 0.72f, 1.32f);
        };

        Vec3 rings[6][21];
        float arcU[6][21];
        for (int j = 0; j < 6; j++) {
            for (int i = 0; i <= segA; i++) {
                float a = (i / (float)segA) * TAU;
                float rf = ridgeFactor(a, j);
                float px = center.x + std::cos(a) * rx * profR[j] * rf;
                float pz = center.z + std::sin(a) * rz * profR[j] * rf;
                // Guarantee ZERO skyline cliff intrusion inside 800m x 640m playable Port Carverton!
                if (center.x < -405.0f && px > -404.0f) px = -404.0f;
                if (center.x >  405.0f && px <  406.0f) px =  406.0f;
                if (center.z < -325.0f && pz > -324.0f) pz = -324.0f;
                float shelfJitter = (j > 0 && j < 5) ? (0.035f * ry * std::sin(3.0f * a + j * 1.7f)) : 0.0f;
                float py = center.y + profH[j] * ry + shelfJitter;
                rings[j][i] = {px, py, pz};
                if (i == 0) arcU[j][i] = 0.0f;
                else arcU[j][i] = arcU[j][i - 1] + std::hypot(px - rings[j][i - 1].x, pz - rings[j][i - 1].z);
            }
        }

        cliff.setColor(rockTint, 1.0f);
        const float uTileScale = 0.032f;
        const float vTileScale = 0.048f;
        for (int j = 0; j < 5; j++) {
            for (int i = 0; i < segA; i++) {
                const Vec3& p00 = rings[j][i];
                const Vec3& p10 = rings[j][i + 1];
                const Vec3& p11 = rings[j + 1][i + 1];
                const Vec3& p01 = rings[j + 1][i];

                Vec3 midXZ = ((p00 + p10 + p11 + p01) * 0.25f) - center;
                Vec3 outRef = Vec3(midXZ.x, 0.25f, midXZ.z).normalized();
                Vec3 fn = (p10 - p00).cross(p01 - p00);
                if (fn.len2() < 1e-6f) fn = outRef;
                else fn = fn.normalized();
                if (fn.dot(outRef) < 0.0f) fn = -fn;

                cliff.quadUV(p00, p10, p11, p01, fn,
                             {arcU[j][i] * uTileScale,         (p00.y - center.y) * vTileScale},
                             {arcU[j][i + 1] * uTileScale,     (p10.y - center.y) * vTileScale},
                             {arcU[j + 1][i + 1] * uTileScale, (p11.y - center.y) * vTileScale},
                             {arcU[j + 1][i] * uTileScale,     (p01.y - center.y) * vTileScale},
                             profAO[j], profAO[j], profAO[j + 1], profAO[j + 1]);
            }
        }

        cap.setColor(grassTint, 1.0f);
        Vec3 peakPos(center.x, center.y + ry * 1.03f, center.z);
        unsigned iPeak = cap.vert(peakPos, {0, 1, 0}, peakPos.x * 0.03f, -peakPos.z * 0.03f, 1.0f);
        unsigned iMidRing = (unsigned)cap.v.size();
        for (int i = 0; i <= segA; i++) {
            Vec3 pRim = rings[5][i];
            Vec3 pMid = pRim.lerp(peakPos, 0.48f);
            pMid.y += ry * 0.025f;
            Vec3 nMid = (Vec3(pMid.x - center.x, ry * 1.2f, pMid.z - center.z)).normalized();
            cap.vert(pMid, nMid, pMid.x * 0.03f, -pMid.z * 0.03f, 0.96f);
        }
        unsigned iRimRing = (unsigned)cap.v.size();
        for (int i = 0; i <= segA; i++) {
            Vec3 pRim = rings[5][i];
            Vec3 nRim = (Vec3(pRim.x - center.x, ry * 0.9f, pRim.z - center.z)).normalized();
            cap.vert(pRim, nRim, pRim.x * 0.03f, -pRim.z * 0.03f, 0.88f);
        }
        for (int i = 0; i < segA; i++) {
            cap.triFacing(iPeak, iMidRing + i, iMidRing + i + 1, {0, 1, 0});
            cap.triFacing(iMidRing + i, iRimRing + i, iRimRing + i + 1, {0, 1, 0});
            cap.triFacing(iMidRing + i, iRimRing + i + 1, iMidRing + i + 1, {0, 1, 0});
        }

        for (int g = 0; g < groveTrees; g++) {
            float ga = randf(sd) * TAU;
            float gr = 0.14f + randf(sd) * 0.34f;
            float tx = center.x + std::cos(ga) * rx * gr;
            float tz = center.z + std::sin(ga) * rz * gr;
            if (center.x < -405.0f && tx > -408.0f) tx = -408.0f;
            if (center.x >  405.0f && tx <  408.0f) tx =  408.0f;
            if (center.z < -325.0f && tz > -328.0f) tz = -328.0f;
            float ty = center.y + ry * lerpf(1.01f, 0.94f, gr / 0.50f);

            if (g % 3 == 0) {
                float pH = 12.5f + randf(sd) * 4.5f;
                float lYaw = randf(sd) * TAU;
                Vec3 lDir = fwdFromYaw(lYaw);
                Vec3 pBase(tx, ty - 0.6f, tz);
                Vec3 pMid  = pBase + lDir * 0.8f + Vec3(0, pH * 0.55f, 0);
                Vec3 pTop  = pBase + lDir * 2.1f + Vec3(0, pH, 0);
                bark.setColor({0.78f, 0.72f, 0.64f}, 1.0f);
                bark.cylinderTaper(pBase, pMid, 0.42f, 0.28f, 5, false, false);
                bark.cylinderTaper(pMid,  pTop, 0.28f, 0.18f, 5, false, true);
                frond.setColor({0.74f, 0.86f, 0.62f}, 0.94f);
                for (int fIdx = 0; fIdx < 6; fIdx++) {
                    float fa = lYaw + (fIdx / 6.0f) * TAU;
                    Vec3 fd = fwdFromYaw(fa);
                    Vec3 rt = rightFromYaw(fa);
                    Vec3 tip = pTop + fd * 3.8f - Vec3(0, 1.3f, 0);
                    Vec3 midF = pTop + fd * 1.9f + Vec3(0, 0.45f, 0);
                    frond.quadUV(pTop - rt * 0.55f, pTop + rt * 0.55f,
                                 midF + rt * 0.85f, midF - rt * 0.85f,
                                 {0, 1, 0}, {0, 0}, {1, 0}, {1, 0.5f}, {0, 0.5f});
                    frond.quadUV(midF - rt * 0.85f, midF + rt * 0.85f,
                                 tip + rt * 0.25f, tip - rt * 0.25f,
                                 (fd * 0.4f + Vec3(0, 0.92f, 0)).normalized(),
                                 {0, 0.5f}, {1, 0.5f}, {1, 1}, {0, 1});
                }
            } else {
                float hCyp = 8.5f + randf(sd) * 5.2f;
                float rCyp = 2.8f + randf(sd) * 1.5f;
                bark.setColor({0.56f, 0.46f, 0.36f}, 1.0f);
                bark.cylinderTaper({tx, ty - 0.8f, tz}, {tx, ty + hCyp * 0.55f, tz},
                                   0.48f, 0.24f, 5, false, false);
                cap.setColor(grassTint * Vec3(0.56f, 0.68f, 0.52f), 0.86f);
                cap.ellipsoid({tx, ty + hCyp * 0.68f, tz}, {rCyp, hCyp * 0.34f, rCyp}, 7, 5);
                cap.setColor(grassTint * Vec3(0.76f, 0.88f, 0.62f), 0.98f);
                cap.ellipsoid({tx + 0.6f, ty + hCyp * 0.94f, tz - 0.5f}, {rCyp * 0.78f, hCyp * 0.24f, rCyp * 0.78f}, 7, 5);
            }
        }
    };

    // Far West Coastal Headlands framing D7 Dam & D10 Pelican Bay (X = -465..-505)
    addCoastalCliffHeadland({-472, -1.5f, -260}, 105, 86, 120, {0.96f, 0.92f, 0.86f}, {0.56f, 0.68f, 0.44f}, 7);
    addCoastalCliffHeadland({-495, -1.5f,  -85}, 110, 68, 130, {1.00f, 0.95f, 0.86f}, {0.62f, 0.72f, 0.46f}, 6);
    addCoastalCliffHeadland({-485, -1.5f,   70},  95, 48,  95, {0.96f, 0.90f, 0.82f}, {0.66f, 0.74f, 0.48f}, 5);
    // Far-North Sierra-Coastal mountain ridges behind the expanded North Skyline (Z = -465..-485)
    addCoastalCliffHeadland({-280, -1.5f, -468}, 195, 108, 105, {0.88f, 0.86f, 0.83f}, {0.52f, 0.64f, 0.46f}, 5);
    addCoastalCliffHeadland({   0, -1.5f, -482}, 220, 124, 112, {0.90f, 0.88f, 0.84f}, {0.54f, 0.66f, 0.48f}, 5);
    addCoastalCliffHeadland({ 280, -1.5f, -472}, 205, 112, 108, {0.92f, 0.89f, 0.85f}, {0.56f, 0.68f, 0.50f}, 5);
    // Far East Bay Sea Cliffs & Peninsula across the Red Suspension Bay Bridge (X = +535..+565)
    addCoastalCliffHeadland({ 535, -1.5f, -220}, 120, 74, 135, {0.96f, 0.91f, 0.84f}, {0.60f, 0.70f, 0.48f}, 6);
    addCoastalCliffHeadland({ 555, -1.5f,   40}, 125, 62, 145, {0.98f, 0.92f, 0.84f}, {0.64f, 0.72f, 0.48f}, 6);
    addCoastalCliffHeadland({ 550, -1.5f,  340}, 130, 56, 135, {0.94f, 0.88f, 0.82f}, {0.58f, 0.67f, 0.48f}, 5);

    // Outer horizon ground apron strictly outside playable [-400,+400] x [-320,+320] (zero horizon void, zero z-fighting!)
    auto& apron = b.getSkyline(MAT_GRASS);
    apron.setColor({0.74f, 0.78f, 0.62f}, 1.0f);
    apron.setUVScale(0.045f);
    // North mountain foothills apron (Z = -580 .. -320)
    apron.quad({-640, -0.45f, -580}, {640, -0.45f, -580},
               { 640, -0.45f, -320}, {-640, -0.45f, -320}, {0, 1, 0}, 1280, 260);
    // Far West coastal headland apron (X = -640 .. -400, Z = -320 .. +80)
    apron.quad({-640, -0.45f, -320}, {-400, -0.45f, -320},
               {-400, -0.45f,   80}, {-640, -0.45f,   80}, {0, 1, 0}, 240, 400);
    // Far East Suburbs foothill apron (X = +400 .. +640, Z = -320 .. -140)
    apron.quad({ 400, -0.45f, -320}, {640, -0.45f, -320},
               { 640, -0.45f, -140}, {400, -0.45f, -140}, {0, 1, 0}, 240, 180);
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

    // V4 Expanded Pacific Ocean stretching cleanly to X = +/-780 and Z = +780 with ZERO z-fighting:
    //   - South-West Pelican Island & Coastal Bridge Bay: X[-780, -189], Z[+79.5, +780]
    //   - Core South Pacific Ocean (Waterfront Pier & Beach): X[-190, +190], Z[+111.5, +780]
    //   - South-East Industrial Harbor, Drydock (-0.42m > -0.65m ocean) & Barge Bay: X[+189, +780], Z[+59.5, +780]
    //   - East Bay Wrap (east of Bayshore Road & south of Sunset Suburbs): X[+222, +780], Z[-141.0, +60.0]
    const float zCore = WorldLayout::OCEAN_START_Z; // 111.5
    // West sector (under D10 Bridge & all around Pelican Skate Island)
    buildOceanPatch(-780.0f, -189.0f,  79.5f, 380.0f, 22, 18);
    buildOceanPatch(-780.0f, -189.0f, 380.0f, 780.0f, 16, 16);
    // Central Pacific sector (south of Waterfront seawall, Pier & Beach)
    buildOceanPatch(-190.0f,  190.0f, zCore,  420.0f, 20, 18);
    buildOceanPatch(-190.0f,  190.0f, 420.0f, 780.0f, 14, 14);
    // East Harbor & Bay Bridge sector (surrounding D8 Harbor Wharf, Drydock & Floating Barge!)
    buildOceanPatch( 189.0f,  780.0f,  59.5f, 380.0f, 22, 18);
    buildOceanPatch( 189.0f,  780.0f, 380.0f, 780.0f, 16, 16);
    // East Bay northern wrap (east of East Bay Coastal Blvd X=+222, south of D9 Suburbs Z=-140!)
    buildOceanPatch( 222.0f,  780.0f, -141.0f, 60.0f, 18, 14);
}

void buildPortCarvertonBackdrop(WorldBuildContext& ctx, const MaterialLibrary& lib) {
    addSeawallPromenade(ctx.batcher, ctx.world);
    addPortCarvertonSkyline(ctx.batcher);
    addOceanWater(ctx.world, lib);
}

} // namespace world_props
