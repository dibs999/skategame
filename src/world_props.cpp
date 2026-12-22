// Varnhaven open-world props, landmarks, foliage, floodlights,
// expanded seawall promenade, city skyline, red Bay Bridge, hills, and ocean water.
#include "world_props.h"
#include "vehicle_mesh.h"
#include "prop_models.h"
#include "facade.h"
#include "loose_props.h"
#include "trees.h"
#include <algorithm>
#include <cmath>
#include <vector>

void ParkBatcher::flush(World& world, const MaterialLibrary& lib) {
    // Lettering reads the right way round from whichever side it is seen
    for (auto& kv : buckets) {
        const MatId m = kv.first.mat;
        if (m != MAT_BANNER_1 && m != MAT_BANNER_2 && m != MAT_SIGN_SKATESHOP && m != MAT_GRAFFITI_1 && m != MAT_GRAFFITI_2 && m != MAT_GRAFFITI_3 && m != MAT_GRAFFITI_4) continue;
        MeshBuilder& mb = kv.second;
        std::vector<char> turned(mb.v.size(), 0);
        for (size_t t = 0; t + 2 < mb.idx.size(); t += 3) {
            const unsigned i[3] = {mb.idx[t], mb.idx[t + 1], mb.idx[t + 2]};
            const Vertex &va = mb.v[i[0]], &vb = mb.v[i[1]], &vc = mb.v[i[2]];
            if (turned[i[0]] || turned[i[1]] || turned[i[2]]) {      // second half of a quad already dealt with
                for (unsigned k : i) if (!turned[k]) { mb.v[k].uv.x = 1.0f - mb.v[k].uv.x; turned[k] = 1; }
                continue;
            }
            const float facing = (vb.pos - va.pos).cross(vc.pos - va.pos).dot(va.norm);
            const float area = (vb.uv.x - va.uv.x) * (vc.uv.y - va.uv.y) - (vc.uv.x - va.uv.x) * (vb.uv.y - va.uv.y);
            if (facing * area < 0.0f) for (unsigned k : i) { mb.v[k].uv.x = 1.0f - mb.v[k].uv.x; turned[k] = 1; }
        }
    }

    // Paving belongs on the ground: ledges, stairs and plinths are cast concrete
    for (auto it = buckets.begin(); it != buckets.end(); ++it) {
        if (it->first.mat != MAT_CONCRETE_PLAZA && it->first.mat != MAT_MARBLE_PLAZA) continue;
        MeshBuilder& from = it->second;
        Key k = it->first;
        k.mat = MAT_ARCH_CONCRETE;
        MeshBuilder& to = buckets[k];       // sorts after the key it comes from or was visited already, both fine
        std::vector<unsigned> keep;
        keep.reserve(from.idx.size());
        for (size_t t = 0; t + 2 < from.idx.size(); t += 3) {
            const Vertex &va = from.v[from.idx[t]], &vb = from.v[from.idx[t + 1]], &vc = from.v[from.idx[t + 2]];
            const Vec3 n = va.norm + vb.norm + vc.norm;        // the same for both halves of a quad
            // Narrow tops and treads are cast in one piece too, a slab joint every 60 cm would look odd there
            const float shortest = std::min({(vb.pos - va.pos).len(), (vc.pos - vb.pos).len(), (va.pos - vc.pos).len()});
            if (std::fabs(n.y) > 0.45f * n.len() && shortest > 0.95f) {
                for (int e = 0; e < 3; e++) keep.push_back(from.idx[t + e]);
                continue;
            }
            const unsigned base = (unsigned)to.v.size();
            for (const Vertex* q : {&va, &vb, &vc}) to.v.push_back(*q);
            for (unsigned e = 0; e < 3; e++) to.idx.push_back(base + e);
        }
        from.idx.swap(keep);
    }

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
        batch.castShadowFar = batch.castShadow && (k.lod != LOD_DETAIL) && k.mat < MAT_PROP_0 && (k.cell != WorldLayout::CELL_SKYLINE);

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

// Detailed Varnhaven California coastal skyscraper:
// ground-floor retail podium (MAT_STOREFRONT_1) + striped awnings (MAT_AWNING) +
// glass/stucco/terracotta curtain-wall shaft + structural piers + recessed cornice setbacks +
// rooftop water towers, helipads, billboards & spires.
void addSkyscraperTower(ParkBatcher& b, int cell,
                        const Vec3& basePos, float wX, float wZ, float totalH,
                        const Vec3& glassHue, const Vec3& pierTint,
                        int style, unsigned& seed) {
    const float grey = glassHue.dot({0.30f, 0.59f, 0.11f});
    const Vec3 glassTint = Vec3(grey, grey, grey).lerp(glassHue, 0.45f);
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
    // South face (+Z, facing playable Varnhaven districts!)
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
    const int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);
    const float seatH = 0.44f, seatD = 0.52f, halfL = length * 0.5f;
    const int n = std::max(1, (int)std::lround(length / 2.0f));     // long benches are several in a row
    for (int i = 0; i < n; i++) props::add(b, c, "own_bench", f.pt(length * ((i + 0.5f) / n - 0.5f), 0.0f, 0.0f), yaw, {length / (2.0f * n), 1.0f, 1.0f});
    for (int i = 0; i < 2 * n; i++) w.addSeat(f.pt(length * ((i + 0.5f) / (2 * n) - 0.5f), 0.0f, -0.02f), yaw + PI * 0.5f);
    addRotatedSolid(w, pos + Vec3(0, seatH * 0.5f, 0), yaw, halfL, seatH * 0.5f, seatD * 0.5f, SURF_WOOD);
    if (addGrind) {
        const Vec3 ga = f.pt(-halfL, seatH + 0.03f, seatD * 0.44f), gb = f.pt(halfL, seatH + 0.03f, seatD * 0.44f);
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
    const int n = std::max(1, (int)std::lround(length / 1.55f));
    for (int i = 0; i < n; i++) {
        const bool striped = ((int)std::fabs(pos.x + pos.z) + i) % 2 == 0 && graffitiVariant < 0;
        const Vec3 at = f.pt(length * ((i + 0.5f) / n - 0.5f), 0.0f, 0.0f);
        const float turn = yaw - PI * 0.5f + ((i & 1) ? PI : 0.0f);
        if (striped) props::add(b, c, "prop_barrier_striped", at, turn, {0.97f, 1.035f, length / (1.55f * n)}, LOD_OBSTACLE);
        else props::add(b, c, "prop_barrier_plain", at, turn, {1.35f, 0.785f, length / (1.57f * n)}, LOD_OBSTACLE);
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
    const int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);
    const float halfL = 1.05f, halfD = 0.62f, bodyH = 1.16f;
    props::add(b, c, "own_dumpster", pos, yaw, {1, 1, 1}, LOD_OBSTACLE);
    // What gathers around one: bags, boxes, a pallet leaning on it. Too light to stop a skater
    const unsigned h = (unsigned)(std::fabs(pos.x) * 11.0f + std::fabs(pos.z) * 5.0f);
    props::add(b, c, "prop_trashbag", f.pt(-1.42f, 0.0f, 0.18f), yaw + 0.8f);
    if (h & 1u) props::add(b, c, "prop_trashbag", f.pt(-1.62f, 0.0f, -0.32f), yaw + 2.6f, {1.15f, 0.85f, 1.1f});
    if (h & 2u) LooseProps::place(LOOSE_BOX, f.pt(1.48f, 0.0f, 0.05f), yaw + 0.5f);
    if (h & 8u) LooseProps::place(LOOSE_BOX, f.pt(1.60f, 0.0f, 0.75f), yaw + 1.9f);
    LooseProps::place(LOOSE_BAG, f.pt(-1.75f, 0.0f, 0.75f), yaw + 0.3f);
    if (h & 4u) props::add(b, c, "prop_metal_trash_can", f.pt(1.62f, 0.0f, -0.45f), yaw + 1.2f);

    addRotatedSolid(w, pos + Vec3(0, 0.66f, 0), yaw, halfL + 0.05f, 0.66f, halfD + 0.05f, SURF_METAL);
    w.addEdge({f.pt(-halfL, 0.12f + bodyH + 0.05f, halfD + 0.03f),
               f.pt( halfL, 0.12f + bodyH + 0.05f, halfD + 0.03f),
               {0, 1, 0}, EDGE_LEDGE, -1, -1});
}

void addFireHydrant(ParkBatcher& b, World& w, int cell, const Vec3& pos) {
    props::add(b, resolveCell(cell, pos.x, pos.z), "prop_fire_hydrant", pos, std::fmod(std::fabs(pos.x * 1.7f + pos.z), TAU), {1.05f, 1.03f, 1.05f});
    w.addSolid({{pos.x - 0.20f, pos.y, pos.z - 0.20f},
                {pos.x + 0.20f, pos.y + 0.82f, pos.z + 0.20f}, SURF_METAL});
}

// ============================================================================
// STREETSCAPE & LANDMARK PROPS
// ============================================================================

void addBusShelter(ParkBatcher& b, World& w, int cell,
                   const Vec3& pos, float yaw, float length) {
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_OBSTACLE);
    auto& glass = b.get(c, MAT_GLASS_CLEAR, false, LOD_OBSTACLE);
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
    (void)lamp;
    for (float side : {-1.0f, 1.0f}) {     // poster behind both faces of the light box
        auto& poster = b.get(c, side > 0.0f ? MAT_BANNER_1 : MAT_BANNER_2, false, LOD_DETAIL);
        poster.setColor({1, 1, 1}, 1.0f);
        const Vec3 m = f.pt(halfL - 0.12f + side * 0.104f, 1.28f, -0.05f), x = f.right * (-side * halfD * 0.70f), y = f.up * 0.94f;
        poster.quadUV(m - x - y, m + x - y, m + x + y, m - x + y, f.fwd * side, {0.36f, 0}, {0.64f, 0}, {0.64f, 1}, {0.36f, 1});
    }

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
    props::add(b, resolveCell(cell, pos.x, pos.z), yellow ? "own_bollard_y" : "own_bollard", pos, 0.0f, {1.0f, height / 0.92f, 1.0f});
    w.addSolid({{pos.x - 0.12f, pos.y, pos.z - 0.12f},
                {pos.x + 0.12f, pos.y + height, pos.z + 0.12f}, SURF_METAL});
}

void addNewsstand(ParkBatcher& b, World& w, int cell,
                  const Vec3& pos, float yaw, const Vec3& accentColor) {
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_DETAIL);
    auto& glass = b.get(c, MAT_GLASS, false, LOD_DETAIL);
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
    auto& glass = b.get(c, MAT_GLASS, false, LOD_OBSTACLE);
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
    auto& glass  = b.get(c, MAT_GLASS, false, LOD_MACRO);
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
    auto& sign  = b.get(c, MAT_SIGN_SKATESHOP, true, LOD_MACRO);
    auto& red   = b.get(c, MAT_CURB_RED, true, LOD_OBSTACLE);
    auto& chrom = b.get(c, MAT_METAL_CHROME, true, LOD_OBSTACLE);
    auto& steel = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);

    const float halfW = width * 0.5f;
    const float depth = 6.8f;
    const float halfD = depth * 0.5f;

    // Main two-story Varnhaven Skate Shop building volume (centered behind front facade at -right * halfD)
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
    float winW = std::max(1.2f, (halfW - 2.2f) * 0.5f);
    // What stands in the window comes from the shop picture; a pane in front of it catches the sky
    auto& shop = b.get(c, MAT_STOREFRONT_1, false, LOD_MACRO);
    auto& pane = b.get(c, MAT_GLASS_CLEAR, false, LOD_OBSTACLE);
    shop.setColor({1.12f, 1.10f, 1.06f}, 1.0f);
    steel.setColor({0.20f, 0.20f, 0.21f}, 1.0f);
    auto display = [&](float x0, float x1, float y0, float y1, float u0, float u1, float v0, float v1) {
        shop.quadUV(f.pt(x0, y0, 0.012f), f.pt(x1, y0, 0.012f), f.pt(x1, y1, 0.012f), f.pt(x0, y1, 0.012f), f.right, {u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}, 1.0f, 1.0f, 0.9f, 0.9f);
        pane.setColor({1, 1, 1}, 1.0f);
        pane.quad(f.pt(x0, y0, 0.05f), f.pt(x1, y0, 0.05f), f.pt(x1, y1, 0.05f), f.pt(x0, y1, 0.05f), f.right);
        const float mx = 0.5f * (x0 + x1), my = 0.5f * (y0 + y1);
        for (float x : {x0, x1}) steel.orientedBox(f.pt(x, my, 0.05f), f.fwd, f.up, f.right, {0.035f, my - y0 + 0.035f, 0.055f}, false, 0.85f);
        for (float y : {y0, y1}) steel.orientedBox(f.pt(mx, y, 0.05f), f.fwd, f.up, f.right, {mx - x0, 0.035f, 0.055f}, true, 0.85f);
    };
    const int panes = std::max(1, (int)std::lround(winW * 2.0f / 1.35f));
    for (float side : {-1.0f, 1.0f})
        for (int i = 0; i < panes; i++) {
            const float a = side * (1.9f + 2.0f * winW * i / panes), z = side * (1.9f + 2.0f * winW * (i + 1) / panes);
            const bool left = (i & 1) != 0;
            display(std::min(a, z), std::max(a, z), 0.45f, 2.95f, left ? 0.112f : 0.675f, left ? 0.325f : 0.885f, 0.125f, 0.595f);
        }
    display(-0.72f, 0.72f, 0.03f, 2.67f, 0.385f, 0.612f, 0.035f, 0.56f);
    for (float side : {-1.0f, 1.0f}) display(std::min(side * 0.80f, side * 1.18f), std::max(side * 0.80f, side * 1.18f), 0.03f, 2.67f, 0.68f, 0.76f, 0.125f, 0.595f);
    // Second-story loft windows
    facade::Style loft;
    loft.office = true;
    for (float wx : {-halfW * 0.62f, halfW * 0.62f}) facade::window(b, c, f.pt(wx, height - 1.35f, 0.0f), f.fwd, f.right, 2.4f, 1.7f, 2u, loft);

    // Prominent un-mirrored Varnhaven Skate Shop Storefront Signboard (MAT_SIGN_SKATESHOP!)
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
                        float width, float depth, float height, int cell, bool rideableRoof) {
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

    // Upper floors all round, a yard side with service doors
    facade::Style look;
    look.stone = {0.92f, 0.90f, 0.84f};
    look.pitch = 2.7f + 0.3f * (hSeed % 3u);
    {
        const float upper = H - retailH - 0.35f;
        const facade::Wall front{f.pt(0.0f, retailH + 0.30f, 0.0f), f.fwd, f.right, W, upper};
        const facade::Wall back{f.pt(0.0f, 0.4f, -D), f.fwd * -1.0f, f.right * -1.0f, W, H - 0.5f};
        const facade::Wall east{f.pt(halfW, 0.4f, -halfD), f.right * -1.0f, f.fwd, D, H - 0.5f};
        const facade::Wall west{f.pt(-halfW, 0.4f, -halfD), f.right, f.fwd * -1.0f, D, H - 0.5f};
        facade::windows(b, c, front, look, hSeed);
        for (facade::Wall side : {back, east, west}) {
            facade::Wall ground = side;
            ground.foot = ground.foot - f.up * 0.4f;
            facade::serviceDoor(b, c, ground, side.width * 0.12f, (hSeed & 1u) ? Vec3(0.34f, 0.44f, 0.40f) : Vec3(0.52f, 0.36f, 0.30f));
            side.foot = side.foot + f.up * 3.3f;
            side.height -= 3.3f;
            facade::windows(b, c, side, look, hSeed + 5u);
        }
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

    // 4) Cornice with brackets, roof
    conc.setColor({0.94f, 0.91f, 0.85f}, 1.0f);
    conc.orientedBox(f.pt(0.0f, H + 0.10f, -halfD), f.fwd, f.up, f.right, {halfW + 0.24f, 0.10f, halfD + 0.24f}, true, 0.88f);
    conc.orientedBox(f.pt(0.0f, H - 0.16f, -halfD), f.fwd, f.up, f.right, {halfW + 0.08f, 0.16f, halfD + 0.08f}, true, 0.80f);
    for (float x = -halfW + 0.2f; x <= halfW - 0.2f; x += 0.62f)
        conc.orientedBox(f.pt(x, H - 0.12f, 0.15f), f.fwd, f.up, f.right, {0.07f, 0.12f, 0.09f}, true, 0.75f);
    if (!rideableRoof) facade::roof(b, c, f.pt(0.0f, H + 0.20f, -halfD), f.fwd, f.right, halfW + 0.10f, halfD + 0.10f, {0.90f, 0.88f, 0.82f}, hSeed);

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

    props::add(b, c, "prop_cafe_set", pos, yaw, {1.06f, 1.0f, 1.06f});
    for (float s : {-1.0f, 1.0f}) w.addSeat(f.pt(s * 0.64f, 0.0f, 0.0f), s > 0.0f ? yaw + PI : yaw, true);
    steel.setColor({0.24f, 0.25f, 0.27f}, 1.0f);
    steel.cylinder(pos, pos + Vec3(0.0f, 0.055f, 0.0f), 0.27f, 18, true);

    // 2) Tall wooden umbrella mast + striped coastal octagonal canopy (MAT_AWNING tinted with tintCol!)
    const float topY = 2.48f;
    const float rad  = 1.46f;
    const float drop = 0.44f;
    wood.setColor({0.84f, 0.74f, 0.58f}, 1.0f);
    wood.cylinder(pos + Vec3(0.0f, 0.76f, 0.0f), pos + Vec3(0.0f, topY + 0.08f, 0.0f), 0.028f, 8, true);

    // Eight panels sagging between the ribs, a valance and a wind vent on top
    const Vec3 cloth[2] = {tintCol * 0.70f + Vec3(0.10f, 0.10f, 0.10f), tintCol * 0.12f + Vec3(0.80f, 0.79f, 0.75f)};
    const int ribs = 8, rings = 3, split = 3;
    auto edge = [&](float a, float t, float dy) { return pos + Vec3(std::cos(a) * rad * t, topY + 0.06f - (drop + 0.06f) * std::pow(t, 0.88f) + dy, std::sin(a) * rad * t); };
    auto panel = [&](const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3, const Vec3& tint) {
        Vec3 n = (p1 - p0).cross(p3 - p0);
        n = n.len2() > 1e-9f ? n.normalized() : Vec3(0, 1, 0);
        const Vec3 away = (p0 + p2) * 0.5f - pos;
        if (n.dot(Vec3(away.x, 0.8f, away.z)) < 0.0f) n = -n;
        awn.setColor(tint, 1.0f);
        awn.quad(p0, p1, p2, p3, n, 0.5f, 0.5f);
        awn.setColor(tint * 0.62f, 0.9f);     // light through the cloth
        awn.quad(p3 - n * 0.006f, p2 - n * 0.006f, p1 - n * 0.006f, p0 - n * 0.006f, -n, 0.5f, 0.5f);
    };
    steel.setColor({0.60f, 0.60f, 0.58f}, 1.0f);
    for (int i = 0; i < ribs; i++) {
        const Vec3 tint = cloth[i & 1];
        for (int k = 0; k < split; k++) {
            const float u0 = k / (float)split, u1 = (k + 1) / (float)split;
            const float a0 = yaw + (i + u0) / ribs * TAU, a1 = yaw + (i + u1) / ribs * TAU;
            auto sag = [](float u, float t) { return -0.055f * 4.0f * u * (1.0f - u) * t; };
            for (int r = 0; r < rings; r++) {
                const float t0 = 0.10f + 0.90f * r / rings, t1 = 0.10f + 0.90f * (r + 1) / rings;
                panel(edge(a0, t1, sag(u0, t1)), edge(a1, t1, sag(u1, t1)), edge(a1, t0, sag(u1, t0)), edge(a0, t0, sag(u0, t0)), tint);
            }
            const Vec3 h0 = edge(a0, 1.0f, sag(u0, 1.0f)), h1 = edge(a1, 1.0f, sag(u1, 1.0f));
            panel(h0 - Vec3(0, 0.15f, 0), h1 - Vec3(0, 0.15f, 0), h1, h0, tint * 0.96f);
            panel(edge(a0, 0.18f, 0.07f), edge(a1, 0.18f, 0.07f), edge(a1, 0.02f, 0.10f), edge(a0, 0.02f, 0.10f), cloth[1]);
        }
        const float a = yaw + i / (float)ribs * TAU;
        steel.cylinder(edge(a, 0.05f, -0.03f), edge(a, 0.99f, -0.03f), 0.009f, 5, false);
        steel.cylinder(pos + Vec3(0, topY - 0.62f, 0), edge(a, 0.52f, -0.03f), 0.007f, 5, false);
    }

    // Compact table collision box so skaters can ollie/bonk the bistro table cleanly!
    w.addSolid({{pos.x - 0.38f, pos.y, pos.z - 0.38f},
                {pos.x + 0.38f, pos.y + 0.75f, pos.z + 0.38f}, SURF_WOOD});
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
    const int wavePts = 48;
    Vec3 prevPt = f.pt(-halfL, 0.02f, 0.0f);
    for (int i = 1; i <= wavePts; i++) {
        float t = i / (float)wavePts;
        float lx = lerpf(-halfL, halfL, t);
        // 3.5 cycles of smooth wave arches touching base & peaking at rackH
        float wave = 0.5f * (1.0f - std::cos(t * TAU * 3.5f));
        float ly = 0.03f + (rackH - 0.04f) * std::pow(wave, 0.78f);
        float lz = 0.08f * std::sin(t * TAU * 3.5f);
        Vec3 curPt = f.pt(lx, ly, lz);
        chrom.cylinder(prevPt, curPt, 0.028f, 9, false);
        prevPt = curPt;
    }
    // Continuous smooth horizontal top weld grind rail connecting all wave crests!
    Vec3 railA = f.pt(-halfL + 0.10f, rackH, 0.0f);
    Vec3 railB = f.pt( halfL - 0.10f, rackH, 0.0f);
    chrom.cylinder(railA, railB, 0.032f, 10, true);
    chrom.sphere(railA, 0.034f, 8, 5);
    chrom.sphere(railB, 0.034f, 8, 5);

    // Low unobtrusive base solid + full top EDGE_RAIL for effortless bike-rack grinds!
    addRotatedSolid(w, pos + Vec3(0, 0.14f, 0), yaw, halfL - 0.05f, 0.14f, 0.16f, SURF_METAL);
    w.addEdge({railA + Vec3(0, 0.015f, 0), railB + Vec3(0, 0.015f, 0), {0, 1, 0}, EDGE_RAIL, -1, -1});
}

void addTrashBin(WorldBuildContext& ctx, const Vec3& pos, float yaw, int cell) {
    ParkBatcher& b = ctx.batcher;
    World& w = ctx.world;
    const int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);
    props::add(b, c, "own_bin", pos, yaw);
    addRotatedSolid(w, pos + Vec3(0.0f, 0.51f, 0.0f), yaw, 0.33f, 0.51f, 0.33f, SURF_METAL);
    w.addEdge({f.pt(-0.32f, 1.04f, 0.31f), f.pt(0.32f, 1.04f, 0.31f), {0, 1, 0}, EDGE_LEDGE, -1, -1});
}

void addElectricalBox(WorldBuildContext& ctx, const Vec3& pos, float yaw, int cell) {
    ParkBatcher& b = ctx.batcher;
    World& w = ctx.world;
    const int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);
    const float halfL = 0.58f, halfW = 0.31f, topY = 1.22f;
    const bool wide = ((int)std::fabs(pos.x * 3.0f + pos.z) % 3) != 0;
    if (wide) props::add(b, c, "prop_utility_box_02", pos, yaw - PI * 0.5f, {1.40f, topY / 1.12f, 1.25f}, LOD_OBSTACLE);
    else for (float s : {-1.0f, 1.0f}) props::add(b, c, "prop_utility_box_01", f.pt(s * 0.29f, 0.0f, 0.0f), yaw - PI * 0.5f, {1.40f, topY / 1.12f, 1.10f}, LOD_OBSTACLE);
    addRotatedSolid(w, pos + Vec3(0.0f, topY * 0.5f, 0.0f), yaw, halfL, topY * 0.5f, halfW, SURF_METAL);
    const float ey = topY + 0.015f;
    w.addEdge({f.pt(-halfL, ey, halfW), f.pt(halfL, ey, halfW), {0, 1, 0}, EDGE_LEDGE, -1, -1});
    w.addEdge({f.pt(-halfL, ey, -halfW), f.pt(halfL, ey, -halfW), {0, 1, 0}, EDGE_LEDGE, -1, -1});
}

void addPoleJam(WorldBuildContext& ctx, const Vec3& pos, float yaw, float height, int cell) {
    ParkBatcher& b = ctx.batcher;
    World& w = ctx.world;
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);

    float h   = clampf(height, 0.65f, 1.65f);
    float run = h * 1.65f; // classic ~31-deg street pole-jam launch angle!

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

    // Classic sloped EDGE_RAIL from near-ground up to launch tip (zero blocking wall!)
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
    const int c = resolveCell(cell, pos.x, pos.z);

    // Same place, same car: mostly hatchbacks, a few vans and pickups
    const unsigned h = (unsigned)(std::fabs(pos.x) * 13.0f + std::fabs(pos.z) * 7.0f);
    const int style = h % 5u == 0u ? VEHICLE_VAN : (h % 5u == 1u ? VEHICLE_PICKUP : VEHICLE_HATCH);
    const VehicleModel& m = vehicleModel(style);
    const Vec3 paint = vehiclePaint(paintCol, h * 7u + 3u);
    const Mat4 at = Mat4::translation(pos) * Mat4::yawMatrix(yaw);
    if (h % 6u == 3u && style == VEHICLE_HATCH) {     // somebody looks after theirs
        props::add(b, c, "prop_covered_car", pos, yaw, {m.halfLen / 2.19f, (m.height + 0.03f) / 1.41f, m.halfWidth / 0.895f}, LOD_OBSTACLE, {1.5f, 1.5f, 1.55f});
    } else {
        auto put = [&](const ModelPart* part, const Mat4& x, BatchLod lod, bool mirror) {
            if (!part) return;
            MeshBuilder& dst = b.get(c, m.mat, true, lod);
            const unsigned base = (unsigned)dst.v.size();
            const float side = mirror ? -1.0f : 1.0f;
            for (const ModelVertex& v : part->verts) {
                Vertex o;
                o.pos = x.transformPoint({v.pos.x, v.pos.y, v.pos.z * side});
                o.norm = x.transformDir({v.norm.x, v.norm.y, v.norm.z * side}).normalized();
                const Vec3 t = x.transformDir({v.tangent.x, v.tangent.y, v.tangent.z * side});
                o.tangent = {t.x, t.y, t.z, v.tangent.w * side};
                o.uv = v.uv;
                o.col = {paint.x, paint.y, paint.z, v.region / 255.0f};
                dst.v.push_back(o);
            }
            for (size_t i = 0; i + 2 < part->idx.size(); i += 3)
                for (int e : {0, mirror ? 2 : 1, mirror ? 1 : 2}) dst.idx.push_back(base + part->idx[i + e]);
        };
        put(m.body, at, LOD_NEAR, false);
        put(m.far, at, LOD_FAR, false);
        for (float ax : {m.frontAxle, m.rearAxle})
            for (float side : {-1.0f, 1.0f}) put(m.wheel, at * Mat4::translation({ax, m.wheelR, side * m.track}), LOD_NEAR, side < 0.0f);
    }

    // Collision in two steps, roof edges can be ground
    LocalFrame f(pos, yaw);
    addRotatedSolid(w, pos + Vec3(0.0f, m.hoodY * 0.5f, 0.0f), yaw, m.halfLen, m.hoodY * 0.5f, m.halfWidth, SURF_METAL);
    const float rx = 0.5f * (m.roofX0 + m.roofX1), rl = 0.5f * (m.roofX1 - m.roofX0), rh = 0.5f * (m.height - m.hoodY);
    addRotatedSolid(w, f.pt(rx, m.hoodY + rh, 0.0f), yaw, rl, rh, m.halfWidth * 0.82f, SURF_METAL);
    for (float s : {-1.0f, 1.0f}) {
        const float z = s * m.halfWidth * 0.80f;
        w.addEdge({f.pt(m.roofX0, m.height + 0.01f, z), f.pt(m.roofX1, m.height + 0.01f, z), {0, 1, 0}, EDGE_LEDGE, -1, -1});
    }
}

void addCrosswalk(WorldBuildContext& ctx, const Vec3& pos, float yaw,
                  float width, float length, int cell) {
    ParkBatcher& b = ctx.batcher;
    int c = resolveCell(cell, pos.x, pos.z);
    LocalFrame f(pos, yaw);

    auto& paint = b.get(c, MAT_ROAD_PAINT, false, LOD_OBSTACLE);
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

    // Three kinds: plaster under clay tiles, painted lap boards, or plaster below and boards in the gables
    const unsigned pick = (unsigned)(std::fabs(pos.x) * 3.0f + std::fabs(pos.z));
    const bool mission = roofCol.x > 0.66f && roofCol.z < 0.26f, boards = !mission && (pick & 1u);
    const Vec3 trimCol = mission ? Vec3(0.36f, 0.30f, 0.245f) : Vec3(1.0f, 0.99f, 0.96f);
    static const Vec3 kPaint[6] = {{0.26f, 0.42f, 0.42f}, {0.50f, 0.27f, 0.21f}, {0.30f, 0.40f, 0.30f}, {0.27f, 0.35f, 0.48f}, {0.62f, 0.47f, 0.24f}, {0.35f, 0.32f, 0.31f}};
    const Vec3 paint = kPaint[(pick / 2u) % 6u];          // shutters and front door
    auto& wall   = b.get(c, boards ? MAT_SIDING : MAT_STUCCO, true, LOD_MACRO);
    auto& gable  = b.get(c, mission ? MAT_STUCCO : MAT_SIDING, true, LOD_MACRO);
    auto& roof   = b.get(c, mission ? MAT_ROOF_TILE : MAT_ROOF_SHINGLE, true, LOD_MACRO);
    auto& brick  = b.get(c, MAT_BRICK, true, LOD_MACRO);
    auto& trim   = b.get(c, MAT_TRIM, true, LOD_OBSTACLE);
    auto& fine   = b.get(c, MAT_TRIM, false, LOD_DETAIL);
    auto& wood   = b.get(c, MAT_WOOD_SLAT, true, LOD_OBSTACLE);
    auto& conc   = b.get(c, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
    auto& steel  = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    auto& chrom  = b.get(c, MAT_METAL_CHROME, true, LOD_OBSTACLE);
    auto& glass  = b.get(c, MAT_GLASS, false, LOD_OBSTACLE);

    const float halfL  = 5.5f;   // 11.0m along fwd
    const float halfD  = 4.2f;   //  8.4m along right
    const float baseH  = 0.28f;
    const float wallH  = 4.02f;  // eaves at y = 4.30m
    const float eaveY  = baseH + wallH;
    const float ridgeY = 6.20f;
    auto box = [&](MeshBuilder& m, const Vec3& at, const Vec3& half, bool under = true, float ao = 0.85f) { m.orientedBox(at, f.fwd, f.up, f.right, half, under, ao); };

    // Foundation and walls
    conc.setColor({0.88f, 0.87f, 0.83f}, 1.0f);
    box(conc, f.pt(0.0f, baseH * 0.5f, 0.0f), {halfL + 0.10f, baseH * 0.5f, halfD + 0.10f}, false, 0.72f);
    wall.setColor(wallCol, 1.0f);
    box(wall, f.pt(0.0f, baseH + wallH * 0.5f, 0.0f), {halfL, wallH * 0.5f, halfD}, false, 0.80f);

    // A pitched roof: `m` middle of the ridge line at eave height, ridge along `a`, slopes to both sides `s`
    const Vec3 tile = mission ? roofCol.lerp({0.86f, 0.55f, 0.41f}, 0.68f) : roofCol.lerp(Vec3(1, 1, 1) * ((roofCol.x + roofCol.y + roofCol.z) / 3.0f), 0.35f) * 1.25f;
    auto pitched = [&](const Vec3& m, const Vec3& a, const Vec3& sd, float half, float span, float rise) {
        const float slope = std::hypot(span, rise), th = 0.13f;
        roof.setColor(tile, 1.0f);
        roof.setUVScale(0.5f);
        for (float q : {-1.0f, 1.0f}) {
            const Vec3 o = sd * q, n = (f.up * span + o * rise).normalized(), down = (o * span - f.up * rise).normalized();
            const Vec3 e0 = m + o * span - a * half, e1 = m + o * span + a * half, r0 = m + f.up * rise - a * half, r1 = m + f.up * rise + a * half;
            const float u = 2.0f * half * 0.5f, v = slope * 0.5f;
            if (q > 0.0f) roof.quadUV(e0, e1, r1, r0, n, {0, 0}, {u, 0}, {u, v}, {0, v}, 0.92f, 0.92f, 1.0f, 1.0f);
            else roof.quadUV(e1, e0, r0, r1, n, {0, 0}, {u, 0}, {u, v}, {0, v}, 0.92f, 0.92f, 1.0f, 1.0f);
            trim.setColor(trimCol * (mission ? 1.0f : 0.92f), 1.0f);
            const Vec3 t = n * th;
            trim.quad(e0 - t, e1 - t, r1 - t, r0 - t, -n, 2.0f * half, slope, 0.62f, 0.62f, 0.70f, 0.70f);
            // Fascia along the eave and boards up the gable
            trim.setColor(trimCol, 1.0f);
            trim.orientedBox(e0.lerp(e1, 0.5f) - f.up * (th * 0.5f + 0.03f) - o * 0.02f, a, f.up, o, {half, th * 0.5f + 0.045f, 0.022f}, true, 0.86f);
            for (float g : {-1.0f, 1.0f})
                trim.orientedBox(m + f.up * (rise * 0.5f) + o * (span * 0.5f) + a * (g * (half - 0.015f)) - n * (th * 0.5f + 0.02f), down, n, a, {slope * 0.5f, th * 0.5f + 0.045f, 0.025f}, true, 0.86f);
        }
        // Ridge caps
        roof.setColor(tile * 0.92f, 1.0f);
        const int caps = std::max(1, (int)(2.0f * half / 0.42f));
        for (int k = 0; k < caps; k++) {
            const Vec3 p0 = m + f.up * (rise + (mission ? 0.005f : -0.045f)) + a * (half * (2.0f * k / caps - 1.0f)), p1 = p0 + a * (2.0f * half / caps + 0.03f);
            roof.cylinderTaper(p0, p1, mission ? 0.105f : 0.085f, mission ? 0.085f : 0.080f, 8, false);
        }
    };
    const float rHL = halfL + 0.55f, rHD = halfD + 0.60f, rRise = ridgeY - eaveY;
    pitched(f.pt(0.0f, eaveY - 0.08f, 0.0f), f.fwd, f.right, rHL, rHD, rRise);
    // Porch: a gable of its own in front of the door
    const float porchH = 0.34f, porchX = -0.2f, porchSpan = 2.70f, porchEave = 3.04f, porchRise = 1.02f;
    pitched(f.pt(porchX, porchEave, halfD + 0.80f), f.right, f.fwd, 0.80f, porchSpan, porchRise);

    // Gable walls
    gable.setColor(mission ? wallCol : (boards ? wallCol : wallCol * 0.80f + Vec3(0.14f, 0.14f, 0.14f)), 1.0f);
    auto gableWall = [&](const Vec3& l, const Vec3& r, const Vec3& top, const Vec3& n) {
        const unsigned a = gable.vert(l, n, 0.0f, 0.0f, 0.85f), e = gable.vert(r, n, 1.0f, 0.0f, 0.85f), t = gable.vert(top, n, 0.5f, 1.0f, 0.9f);
        gable.triFacing(a, e, t, n);
    };
    const float wallTop = eaveY - 0.08f + rRise * (rHD - halfD) / rHD - 0.13f;
    for (float sx : {-1.0f, 1.0f}) {
        const Vec3 n = f.fwd * sx;
        gableWall(f.pt(sx * (halfL + 0.012f), wallTop, -halfD), f.pt(sx * (halfL + 0.012f), wallTop, halfD), f.pt(sx * (halfL + 0.012f), ridgeY - 0.22f, 0.0f), n);
        fine.setColor(trimCol, 1.0f);
        if (!mission) trim.setColor(trimCol, 1.0f), box(trim, f.pt(sx * (halfL + 0.03f), wallTop, 0.0f), {0.035f, 0.10f, halfD + 0.02f});
        // Louvred vent under the ridge
        for (float e : {-1.0f, 1.0f}) {
            box(fine, f.pt(sx * (halfL + 0.03f), 5.18f, e * 0.30f), {0.03f, 0.32f, 0.03f});
            box(fine, f.pt(sx * (halfL + 0.03f), 5.18f + e * 0.31f, 0.0f), {0.035f, 0.03f, 0.33f});
        }
        for (int k = 0; k < 6; k++)
            fine.orientedBox(f.pt(sx * (halfL + 0.028f), 4.94f + k * 0.096f, 0.0f), f.right, (f.up * 0.75f + f.fwd * (sx * -0.65f)).normalized(), f.fwd, {0.28f, 0.045f, 0.006f}, true, 0.6f);
    }
    gableWall(f.pt(porchX - porchSpan + 0.08f, porchEave - 0.10f, halfD + 1.50f), f.pt(porchX + porchSpan - 0.08f, porchEave - 0.10f, halfD + 1.50f), f.pt(porchX, porchEave + porchRise - 0.14f, halfD + 1.50f), f.right);

    trim.setColor(trimCol, 1.0f);
    fine.setColor(trimCol, 1.0f);
    if (!mission) {
        // Corner boards and a frieze under the eaves
        for (float sx : {-1.0f, 1.0f}) for (float sz : {-1.0f, 1.0f})
            box(trim, f.pt(sx * (halfL - 0.04f), baseH + wallH * 0.5f, sz * (halfD - 0.04f)), {0.065f, wallH * 0.5f, 0.065f}, false, 0.8f);
        for (float sz : {-1.0f, 1.0f}) box(trim, f.pt(0.0f, eaveY - 0.14f, sz * (halfD + 0.01f)), {halfL, 0.12f, 0.02f});
    }
    if (!boards)       // rafter tails
        for (float sz : {-1.0f, 1.0f})
            for (int k = 0; k <= 18; k++)
                fine.orientedBox(f.pt(-5.4f + k * 0.6f, eaveY - 0.08f + rRise * 0.30f / rHD - 0.21f, sz * (rHD - 0.31f)), f.fwd, (f.up * rHD + f.right * (sz * rRise)).normalized(), f.right, {0.035f, 0.07f, 0.28f}, true, 0.75f);
    // Gutters with downpipes
    MeshBuilder& gut = b.get(c, MAT_METAL_STEEL, true, LOD_OBSTACLE);
    gut.setColor(mission ? Vec3(0.62f, 0.42f, 0.30f) : Vec3(1.45f, 1.44f, 1.40f), 1.0f);
    for (float sz : {-1.0f, 1.0f}) {
        const float z = sz * (rHD + 0.055f), y = eaveY - 0.17f;
        gut.cylinder(f.pt(-rHL, y, z), f.pt(rHL, y, z), 0.062f, 8, true);
        for (float sx : {-1.0f, 1.0f}) {
            const Vec3 top = f.pt(sx * (halfL - 0.22f), y, z), bend = f.pt(sx * (halfL - 0.22f), y - 0.42f, sz * (halfD + 0.075f));
            gut.cylinder(top, bend, 0.038f, 8, false);
            gut.cylinder(bend, f.pt(sx * (halfL - 0.22f), 0.12f, sz * (halfD + 0.075f)), 0.038f, 8, false);
        }
    }

    // Chimney with a stepped head, vents on the rear slope, sometimes solar panels
    brick.setColor({1.0f, 0.96f, 0.92f}, 1.0f);
    box(brick, f.pt(-3.2f, ridgeY - 0.35f, -1.6f), {0.46f, 1.40f, 0.40f}, false, 0.85f);
    box(brick, f.pt(-3.2f, ridgeY + 0.98f, -1.6f), {0.52f, 0.08f, 0.46f});
    conc.setColor({0.80f, 0.78f, 0.74f}, 1.0f);
    box(conc, f.pt(-3.2f, ridgeY + 1.10f, -1.6f), {0.55f, 0.045f, 0.49f});
    roof.setColor({0.72f, 0.38f, 0.26f}, 1.0f);
    for (float q : {-0.2f, 0.2f}) roof.cylinderTaper(f.pt(-3.2f + q, ridgeY + 1.12f, -1.6f), f.pt(-3.2f + q, ridgeY + 1.46f, -1.6f), 0.125f, 0.10f, 10, true);
    auto onRear = [&](float x, float up) { return f.pt(x, eaveY - 0.08f + rRise * up, -rHD * (1.0f - up)); };
    steel.setColor({0.45f, 0.45f, 0.44f}, 1.0f);
    for (float x : {1.4f, 4.3f}) steel.cylinder(onRear(x, 0.72f), onRear(x, 0.72f) + f.up * 0.46f, 0.055f, 8, true);
    if (pick % 3u != 0u) {
        const Vec3 n = (f.up * rHD - f.right * rRise).normalized(), dn = f.fwd.cross(n).normalized();
        for (int k = 0; k < 5; k++) {
            const Vec3 m = onRear(-1.6f + k * 1.04f, 0.42f) + n * 0.10f;
            steel.setColor({1.1f, 1.1f, 1.12f}, 1.0f);
            steel.orientedBox(m, f.fwd, n, dn, {0.50f, 0.022f, 0.83f}, true, 0.7f);
            glass.setColor({0.10f, 0.16f, 0.30f}, 1.0f);
            glass.orientedBox(m + n * 0.006f, f.fwd, n, dn, {0.47f, 0.022f, 0.80f}, false, 1.0f);
        }
    }

    // Porch floor, posts and front door
    conc.setColor({0.92f, 0.90f, 0.86f}, 1.0f);
    box(conc, f.pt(porchX, porchH * 0.5f, halfD + 0.70f), {2.40f, porchH * 0.5f, 0.70f}, false, 0.76f);
    for (float px : {-2.45f, 2.05f}) {
        const bool pier = !mission && !boards;
        if (pier) { brick.setColor({1.0f, 0.95f, 0.90f}, 1.0f); box(brick, f.pt(px, porchH + 0.42f, halfD + 1.24f), {0.17f, 0.42f, 0.15f}, false); }
        trim.setColor(trimCol, 1.0f);
        const float foot = porchH + (pier ? 0.84f : 0.0f), w0 = mission ? 0.085f : 0.075f;
        box(trim, f.pt(px, foot + 0.06f, halfD + 1.24f), {w0 + 0.055f, 0.06f, w0 + 0.055f}, false);
        box(trim, f.pt(px, 0.5f * (foot + porchEave - 0.12f), halfD + 1.24f), {w0, 0.5f * (porchEave - 0.12f - foot), w0}, false);
        box(trim, f.pt(px, porchEave - 0.20f, halfD + 1.24f), {w0 + 0.045f, 0.05f, w0 + 0.045f});
    }
    trim.setColor(trimCol, 1.0f);
    box(trim, f.pt(porchX, porchEave - 0.10f, halfD + 1.24f), {2.40f, 0.08f, 0.07f});
    for (float sx : {-1.0f, 1.0f}) box(trim, f.pt(porchX + sx * 2.33f, porchEave - 0.10f, halfD + 0.62f), {0.07f, 0.08f, 0.62f});

    auto door = [&](const Vec3& foot, const Vec3& along, const Vec3& out, const Vec3& col, bool lite) {
        trim.setColor(trimCol, 1.0f);
        for (float q : {-1.0f, 1.0f}) trim.orientedBox(foot + along * (q * 0.56f) + f.up * 1.10f + out * 0.03f, along, f.up, out, {0.065f, 1.10f, 0.045f}, false, 0.85f);
        trim.orientedBox(foot + f.up * 2.27f + out * 0.03f, along, f.up, out, {0.68f, 0.08f, 0.055f}, true, 0.85f);
        trim.setColor(col, 1.0f);
        trim.orientedBox(foot + f.up * 1.09f + out * 0.008f, along, f.up, out, {0.50f, 1.09f, 0.022f}, false, 0.85f);
        // Raised panels, a pane at eye level
        fine.setColor(col * 1.08f, 1.0f);
        for (float q : {-0.23f, 0.23f}) for (float y : {0.42f, 1.10f}) fine.orientedBox(foot + along * q + f.up * y + out * 0.032f, along, f.up, out, {0.175f, y < 1.0f ? 0.28f : 0.26f, 0.010f}, true, 0.8f);
        if (lite) {
            trim.orientedBox(foot + f.up * 1.78f + out * 0.030f, along, f.up, out, {0.40f, 0.24f, 0.010f}, true, 0.8f);
            glass.setColor({0.62f, 0.55f, 0.42f}, 1.0f);
            glass.orientedBox(foot + f.up * 1.78f + out * 0.037f, along, f.up, out, {0.35f, 0.19f, 0.008f}, false, 1.0f);
            for (float q : {-0.117f, 0.117f}) fine.orientedBox(foot + along * q + f.up * 1.78f + out * 0.046f, along, f.up, out, {0.012f, 0.19f, 0.006f}, false, 1.0f);
        } else for (float q : {-0.23f, 0.23f}) fine.orientedBox(foot + along * q + f.up * 1.78f + out * 0.032f, along, f.up, out, {0.175f, 0.28f, 0.010f}, true, 0.8f);
        chrom.setColor({0.95f, 0.78f, 0.45f}, 1.0f);
        chrom.sphere(foot + along * 0.42f + f.up * 1.02f + out * 0.075f, 0.032f, 8, 6);
        chrom.cylinder(foot + along * 0.42f + f.up * 1.02f + out * 0.02f, foot + along * 0.42f + f.up * 1.02f + out * 0.07f, 0.014f, 6, false);
        // Lantern
        const Vec3 l = foot + along * -0.92f + f.up * 1.92f + out * 0.12f;
        steel.setColor({0.16f, 0.16f, 0.16f}, 1.0f);
        steel.orientedBox(l + f.up * 0.15f, along, f.up, out, {0.085f, 0.018f, 0.085f}, true, 0.9f);
        steel.orientedBox(l - f.up * 0.13f, along, f.up, out, {0.065f, 0.015f, 0.065f}, true, 0.9f);
        steel.orientedBox(l + f.up * 0.05f - out * 0.09f, along, f.up, out, {0.03f, 0.09f, 0.03f}, true, 0.9f);
        fine.setColor({1.25f, 1.10f, 0.78f}, 1.0f);
        fine.orientedBox(l, along, f.up, out, {0.052f, 0.115f, 0.052f}, false, 1.0f);
    };
    door(f.pt(porchX, porchH, halfD), f.fwd, f.right, paint, true);
    wood.setColor({0.42f, 0.36f, 0.30f}, 1.0f);
    box(wood, f.pt(porchX, porchH + 0.012f, halfD + 0.42f), {0.42f, 0.012f, 0.26f}, false, 1.0f);
    // Side door towards the carport, sliding door to the garden
    door(f.pt(halfL, 0.10f, 1.5f), -f.right, f.fwd, trimCol * (mission ? 1.0f : 0.90f), false);
    {
        const Vec3 m = f.pt(0.4f, 1.28f, -halfD - 0.01f);
        glass.setColor({0.72f, 0.80f, 0.84f}, 1.0f);
        box(glass, m, {1.35f, 1.02f, 0.015f}, false, 0.9f);
        trim.setColor(trimCol, 1.0f);
        for (float x : {-1.38f, 0.0f, 1.38f}) box(trim, m + f.fwd * x - f.right * 0.02f, {x == 0.0f ? 0.045f : 0.065f, 1.06f, 0.035f}, false);
        for (float y : {-1.03f, 1.06f}) box(trim, m + f.up * y - f.right * 0.02f, {1.44f, 0.05f, 0.045f});
        conc.setColor({0.86f, 0.84f, 0.80f}, 1.0f);
        box(conc, f.pt(0.4f, 0.09f, -halfD - 0.42f), {1.55f, 0.09f, 0.40f}, false, 0.8f);
    }

    // Windows, shutters with louvres, planted boxes at the front
    facade::Style home;
    home.trim = MAT_TRIM;
    home.stone = mission ? Vec3(0.94f, 0.90f, 0.82f) : trimCol;
    unsigned homePick = pick;
    auto addWindow = [&](const Vec3& center, const Vec3& wAxis, const Vec3& outN, float hw, float hh, bool planted) {
        facade::window(b, c, center - outN * 0.03f, wAxis, outN, hw * 2.0f, hh * 2.0f, homePick += 9u, home);
        for (float s : {-1.0f, 1.0f}) {
            const Vec3 m = center + wAxis * (s * (hw + 0.32f)) + outN * 0.005f;
            trim.setColor(paint, 1.0f);
            trim.orientedBox(m, wAxis, f.up, outN, {0.20f, hh + 0.04f, 0.018f}, true, 0.85f);
            fine.setColor(paint * 1.10f, 1.0f);
            for (float e : {-1.0f, 1.0f}) fine.orientedBox(m + wAxis * (e * 0.175f) + outN * 0.024f, wAxis, f.up, outN, {0.028f, hh + 0.04f, 0.012f}, true, 0.85f);
            for (float e : {-1.0f, 0.0f, 1.0f}) fine.orientedBox(m + f.up * (e * hh) + outN * 0.024f, wAxis, f.up, outN, {0.15f, 0.04f, 0.012f}, true, 0.85f);
            const int n = (int)(2.0f * hh / 0.085f);
            for (int k = 1; k < n; k++)
                fine.orientedBox(m + f.up * (hh * (2.0f * k / n - 1.0f)) + outN * 0.022f, wAxis, (f.up * 0.8f + outN * -0.6f).normalized(), outN, {0.148f, 0.030f, 0.004f}, false, 0.7f);
        }
        if (planted) {
            const Vec3 m = center - f.up * (hh + 0.24f) + outN * 0.17f;
            trim.setColor(mission ? Vec3(0.72f, 0.40f, 0.27f) : trimCol, 1.0f);
            trim.orientedBox(m, wAxis, f.up, outN, {hw + 0.02f, 0.12f, 0.12f}, true, 0.8f);
            for (float q : {-0.7f, 0.0f, 0.7f}) trees::add(b, c, trees::SHRUB, m + wAxis * (q * hw) + f.up * 0.05f, q * 5.0f + pos.x, {0.34f, 0.30f, 0.22f}, {1.0f, 1.15f, 0.80f});
        }
    };
    addWindow(f.pt(-3.75f, 2.15f,  halfD + 0.03f), f.fwd,  f.right, 0.84f, 0.72f, true);
    addWindow(f.pt( 3.55f, 2.15f,  halfD + 0.03f), f.fwd,  f.right, 0.92f, 0.72f, true);
    addWindow(f.pt(-3.1f, 2.15f, -halfD - 0.03f), f.fwd, -f.right, 1.00f, 0.72f, false);
    addWindow(f.pt( 3.7f, 2.15f, -halfD - 0.03f), f.fwd, -f.right, 0.85f, 0.72f, false);
    addWindow(f.pt(-halfL - 0.03f, 2.15f, -1.4f), f.right, -f.fwd,  0.95f, 0.72f, false);
    props::add(b, c, "prop_aircon", f.pt(-halfL - 0.30f, 0.05f, 2.2f), std::atan2(f.fwd.z, -f.fwd.x));

    // Beds along the front, stepping stones to the pavement
    for (int k = 0; k < 9; k++) {
        const float x = k < 5 ? -5.15f + k * 0.56f : 2.75f + (k - 5) * 0.62f, q = 0.5f + 0.5f * std::sin(pos.x + k * 2.4f);
        trees::add(b, c, trees::SHRUB, f.pt(x, 0.0f, halfD + 0.42f + 0.10f * q), k * 1.9f + pos.x, {0.46f + 0.14f * q, 0.42f + 0.26f * q, 0.42f + 0.10f * q}, k % 3 == 1 ? Vec3(1.25f, 1.05f, 0.75f) : Vec3(0.92f, 1.05f, 0.85f));
    }
    if (pos.y < 0.5f) {
        conc.setColor({0.86f, 0.84f, 0.80f}, 1.0f);
        for (int k = 0; k < 3; k++) box(conc, f.pt(porchX, 0.012f, halfD + 1.78f + k * 0.62f), {0.52f, 0.014f, 0.24f}, false, 1.0f);
    }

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
        trim.setColor(trimCol, 1.0f);
        trim.orientedBox(f.pt(cpCX, yFront - 0.12f, cpZ1 + 0.03f), f.fwd, f.up, f.right, {cpHW + 0.05f, 0.11f, 0.03f}, true, 0.88f);
        for (float x : {cpX0 + 0.02f, cpX1 + 0.02f})
            trim.orientedBox(f.pt(x, 0.5f * (yBack + yFront) - 0.12f, 0.0f), f.fwd, roofUp, slopeVec, {0.03f, 0.11f, roofLen * 0.5f}, true, 0.88f);
        // Joists you see from below
        for (int k = 1; k < 7; k++) {
            const float t = k / 7.0f;
            fine.setColor(trimCol * 0.92f, 1.0f);
            fine.orientedBox(f.pt(cpCX, lerpf(yBack, yFront, t) - 0.25f, lerpf(cpZ0, cpZ1, t)), f.fwd, f.up, f.right, {cpHW, 0.07f, 0.035f}, true, 0.7f);
        }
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
    auto& glass  = b.get(c, MAT_GLASS, false, LOD_OBSTACLE);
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
    auto& glass = b.get(c, MAT_GLASS, false, LOD_OBSTACLE);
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

    // Tapered mast with base plate, bolts and inspection hatch, swept arm, flat LED head
    steel.setColor({0.42f, 0.44f, 0.45f}, 1.0f);
    steel.orientedBox(basePos + Vec3(0, 0.012f, 0), f.fwd, f.up, f.right, {0.19f, 0.012f, 0.19f}, false, 0.7f);
    for (float sx : {-0.145f, 0.145f})
        for (float sz : {-0.145f, 0.145f}) steel.cylinder(f.pt(sx, 0.02f, sz), f.pt(sx, 0.065f, sz), 0.016f, 6, true);
    steel.cylinderTaper(basePos, basePos + Vec3(0, 1.15f, 0), 0.105f, 0.100f, 16, false, false);
    steel.cylinderTaper(basePos + Vec3(0, 1.15f, 0), basePos + Vec3(0, 1.22f, 0), 0.100f, 0.078f, 16, false, false);
    steel.cylinderTaper(basePos + Vec3(0, 1.22f, 0), basePos + Vec3(0, height - 0.7f, 0), 0.078f, 0.048f, 16, false, true);
    steel.setColor({0.34f, 0.36f, 0.37f}, 1.0f);
    steel.orientedBox(f.pt(0.0f, 0.72f, 0.098f), f.fwd, f.up, f.right, {0.045f, 0.16f, 0.008f}, false, 0.9f);
    steel.setColor({0.42f, 0.44f, 0.45f}, 1.0f);
    Vec3 prev = f.pt(0.0f, height - 0.72f, 0.0f);
    const int arcSegs = 10;
    for (int i = 1; i <= arcSegs; i++) {
        float t = i / (float)arcSegs;
        float a = t * (PI * 0.52f);
        Vec3 cur = f.pt(1.45f * (1.0f - std::cos(a)), height - 0.7f + 0.95f * std::sin(a), 0.0f);
        steel.cylinder(prev, cur, lerpf(0.047f, 0.030f, t), 12, i == arcSegs);
        prev = cur;
    }
    steel.orientedBox(prev + f.fwd * 0.30f + Vec3(0, 0.005f, 0), f.fwd, f.up, f.right, {0.36f, 0.032f, 0.125f}, true, 0.92f);
    steel.orientedBox(prev + f.fwd * 0.10f + Vec3(0, 0.050f, 0), f.fwd, f.up, f.right, {0.13f, 0.030f, 0.075f}, true, 0.92f);
    for (int i = 0; i < 6; i++) steel.orientedBox(prev + f.fwd * (0.32f + i * 0.05f) + Vec3(0, 0.045f, 0), f.fwd, f.up, f.right, {0.006f, 0.018f, 0.10f}, false, 0.92f);
    lamp.setColor({1.0f, 0.92f, 0.74f}, 1.0f);
    Vec3 lc = prev + f.fwd * 0.34f - Vec3(0, 0.030f, 0);
    lamp.quad(lc - f.fwd * 0.26f - f.right * 0.09f, lc + f.fwd * 0.26f - f.right * 0.09f,
              lc + f.fwd * 0.26f + f.right * 0.09f, lc - f.fwd * 0.26f + f.right * 0.09f, {0, -1, 0}, 0.4f, 0.2f);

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
    trees::palm(b, resolveCell(cell, basePos.x, basePos.z), basePos, height, leanYaw, leanAmt, seed);
}

void addDeciduousTree(ParkBatcher& b, int cell,
                      const Vec3& basePos, float scale, unsigned seed) {
    const float yaw = randf(seed) * TAU, warm = randf(seed), tall = 0.92f + 0.18f * randf(seed);
    const trees::Kind kind = (trees::Kind)(seed / 7u % 3u);
    const float s = scale * (0.86f + 0.10f * randf(seed));
    // Fresh green to dusty late-summer yellow
    const Vec3 leaf = Vec3(1.02f, 1.10f, 0.95f).lerp({1.42f, 1.22f, 0.86f}, warm * warm);
    trees::add(b, resolveCell(cell, basePos.x, basePos.z), kind, basePos, yaw, {s, s * tall, s}, leaf);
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

void addVarnhavenSkyline(ParkBatcher& b) {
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

    // ---- 1) V4 Expanded North Varnhaven Skyline Crescent (Z = -345..-430, strictly outside [-400,+400]x[-320,+320]!) ----
    struct TowerSpec { float x, z, wx, wz, h; int style, gIdx, pIdx; };
    const TowerSpec heroTowers[] = {
        // Front high-rise skyline row (Z = -348..-376) framing D7 Dam, D2 Uni & D9 Suburbs!
        {-290, -356, 26, 22,  62, 0, 0, 0},
        {-244, -364, 28, 24,  78, 1, 1, 1},
        {-196, -352, 24, 20,  58, 2, 2, 2},
        {-148, -368, 28, 24,  92, 0, 0, 1},
        { -98, -354, 26, 22,  72, 2, 4, 0},
        { -48, -372, 30, 26, 114, 1, 0, 3}, // Varnhaven Landmark Spire Tower!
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

    // ---- 2) Iconic Red Varnhaven Suspension Bay Bridge (X = +445, Z = -40..+460, framing D8 Harbor!) ----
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

    // ---- 3) Coastal hills all round, outside the playable 800 x 640 m ----
    trees::hill(b, trees::HILL_BROAD, {-540, -1.5f, -235}, {137, 84, 160}, 0.0f);
    trees::hill(b, trees::HILL_LOW,   {-534, -1.5f,  -45}, {131, 54, 140}, PI * 0.5f);
    trees::hill(b, trees::HILL_LOW,   {-526, -1.5f,  105}, {123, 38, 115}, PI);
    trees::hill(b, trees::HILL_HIGH,  {-330, -1.5f, -478}, {215, 112, 154}, PI * 0.5f);
    trees::hill(b, trees::HILL_BROAD, { -10, -1.5f, -490}, {240, 124, 166}, PI);
    trees::hill(b, trees::HILL_HIGH,  { 310, -1.5f, -480}, {215, 112, 156}, 0.0f);
    trees::hill(b, trees::HILL_BROAD, { 544, -1.5f, -225}, {140, 74, 155}, PI * 1.5f);
    trees::hill(b, trees::HILL_LOW,   { 546, -1.5f,   45}, {142, 54, 150}, PI * 1.5f);
    trees::hill(b, trees::HILL_HIGH,  { 544, -1.5f,  335}, {140, 50, 145}, PI);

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

void buildVarnhavenBackdrop(WorldBuildContext& ctx, const MaterialLibrary& lib) {
    addSeawallPromenade(ctx.batcher, ctx.world);
    addVarnhavenSkyline(ctx.batcher);
    addOceanWater(ctx.world, lib);
}

} // namespace world_props
