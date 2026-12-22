// Varnhaven Open-World District Builder:
//   - District 5: Waterfront Boardwalk, Pier & Marina (X[-186, +186], Z[+78, +148])
//   - District 6: Observatory Hill Downhill Bomb "Hill Bomb" (X[-186, -100], Z[-146, +74])
#include "world_internal.h"
#include "trees.h"
#include "world_props.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace {

// Distribute a continuous temporary MeshBuilder across 4x4 spatial cells by triangle centroid
// so long seamless structures (245m downhill highway, retaining walls) have 0.000m seam error
// while still benefiting from per-cell frustum & distance culling.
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

// Helper for yaw-oriented local coordinate transforms (X=fwd, Y=up, Z=right).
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

// Emit an un-mirrored double-sided overhead truss banner spanning between two world points
// along a horizontal axis `spanDir`, facing +/-`faceN`.
void addOverheadBanner(ParkBatcher& batcher, const Vec3& a, const Vec3& b,
                       float yBot, float yTop, const Vec3& faceN,
                       MatId bannerMat, BatchLod lod = LOD_OBSTACLE) {
    Vec3 mid = (a + b) * 0.5f;
    Vec3 n = Vec3(faceN.x, 0.0f, faceN.z).normalized();
    if (n.len2() < 1e-4f) n = {0.0f, 0.0f, 1.0f};
    auto& mb = batcher.get(spatialCell(mid.x, mid.z), bannerMat, false, lod);
    mb.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
    const float halfT = 0.018f;
    Vec3 fOff = n * halfT;

    // Front face (+n)
    mb.quadUV({a.x + fOff.x, yBot, a.z + fOff.z},
              {b.x + fOff.x, yBot, b.z + fOff.z},
              {b.x + fOff.x, yTop, b.z + fOff.z},
              {a.x + fOff.x, yTop, a.z + fOff.z},
              n, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f},
              0.94f, 0.94f, 1.0f, 1.0f);

    // Back face (-n), swapped horizontally so text reads left-to-right from both sides
    mb.quadUV({b.x - fOff.x, yBot, b.z - fOff.z},
              {a.x - fOff.x, yBot, a.z - fOff.z},
              {a.x - fOff.x, yTop, a.z - fOff.z},
              {b.x - fOff.x, yTop, b.z - fOff.z},
              -n, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f},
              0.94f, 0.94f, 1.0f, 1.0f);
}

// Emits a wooden pier bollard with rope wrap + warm coastal lantern globe (LOD_DETAIL).
void addPierLampBollard(ParkBatcher& batcher, const Vec3& basePos) {
    int cell = spatialCell(basePos.x, basePos.z);
    auto& wood  = batcher.get(cell, MAT_WOOD_SLAT, true, LOD_DETAIL);
    auto& steel = batcher.get(cell, MAT_METAL_STEEL, true, LOD_DETAIL);
    auto& lamp  = batcher.getLamp(cell, MAT_METAL_CHROME);

    wood.setColor({0.78f, 0.70f, 0.60f}, 1.0f);
    wood.setUVScale(0.9f);
    wood.cylinderTaper(basePos, basePos + Vec3(0.0f, 1.15f, 0.0f), 0.14f, 0.12f, 10, false, true);

    steel.setColor({0.25f, 0.28f, 0.32f}, 1.0f);
    steel.cylinder(basePos + Vec3(0.0f, 1.14f, 0.0f), basePos + Vec3(0.0f, 1.24f, 0.0f), 0.135f, 10, true);
    steel.cylinder(basePos + Vec3(0.0f, 1.48f, 0.0f), basePos + Vec3(0.0f, 1.56f, 0.0f), 0.145f, 10, true);
    steel.cone(basePos + Vec3(0.0f, 1.55f, 0.0f), basePos + Vec3(0.0f, 1.70f, 0.0f), 0.155f, 10, true);

    lamp.setColor({1.0f, 0.88f, 0.64f}, 1.0f);
    lamp.cylinder(basePos + Vec3(0.0f, 1.24f, 0.0f), basePos + Vec3(0.0f, 1.48f, 0.0f), 0.095f, 10, false);
}

// Emits a colorful beach umbrella + shadow pole (LOD_DETAIL).
void addBeachUmbrella(ParkBatcher& batcher, const Vec3& basePos, const Vec3& canopyTint, float tiltYaw) {
    int cell = spatialCell(basePos.x, basePos.z);
    auto& wood = batcher.get(cell, MAT_WOOD_SLAT, true, LOD_DETAIL);
    auto& cloth = batcher.get(cell, MAT_AWNING, true, LOD_DETAIL);

    Vec3 lean = fwdFromYaw(tiltYaw) * 0.26f;
    Vec3 top = basePos + lean + Vec3(0.0f, 2.35f, 0.0f);
    wood.setColor({0.86f, 0.78f, 0.64f}, 1.0f);
    wood.cylinder(basePos, top, 0.032f, 8, true);

    cloth.setColor(canopyTint, 1.0f);
    cloth.setUVScale(0.6f);
    const int segs = 8;
    const float rad = 1.45f;
    const float drop = 0.42f;
    Vec3 apex = top + Vec3(0.0f, 0.06f, 0.0f);
    for (int i = 0; i < segs; i++) {
        float a0 = (i / (float)segs) * TAU;
        float a1 = ((i + 1) / (float)segs) * TAU;
        Vec3 r0(std::cos(a0) * rad, -drop, std::sin(a0) * rad);
        Vec3 r1(std::cos(a1) * rad, -drop, std::sin(a1) * rad);
        Vec3 p0 = top + r0;
        Vec3 p1 = top + r1;
        // Alternate crisp white and coastal accent panels
        Vec3 col = (i % 2 == 0) ? canopyTint : Vec3(0.97f, 0.96f, 0.92f);
        cloth.setColor(col, 1.0f);
        Vec3 n = ((p0 - apex).cross(p1 - apex)).normalized();
        if (n.y < 0.0f) n = -n;
        unsigned ia = cloth.vert(apex, n, 0.5f, 1.0f, 1.0f);
        unsigned ib = cloth.vert(p0,   n, 0.0f, 0.0f, 0.85f);
        unsigned ic = cloth.vert(p1,   n, 1.0f, 0.0f, 0.85f);
        cloth.triFacing(ia, ib, ic, n);
        // Underside triangle so camera looking up sees shaded canopy
        unsigned ja = cloth.vert(apex - Vec3(0, 0.01f, 0), -n, 0.5f, 1.0f, 0.70f);
        unsigned jb = cloth.vert(p1   - Vec3(0, 0.01f, 0), -n, 1.0f, 0.0f, 0.65f);
        unsigned jc = cloth.vert(p0   - Vec3(0, 0.01f, 0), -n, 0.0f, 0.0f, 0.65f);
        cloth.triFacing(ja, jb, jc, -n);
    }
}

// Emits a California coastal highway chevron curve sign (LOD_DETAIL).
void addHighwayChevronSign(ParkBatcher& batcher, const Vec3& basePos, float faceYaw) {
    int cell = spatialCell(basePos.x, basePos.z);
    LocalFrame f(basePos, faceYaw);
    auto& steel  = batcher.get(cell, MAT_METAL_STEEL, true, LOD_DETAIL);
    auto& yellow = batcher.get(cell, MAT_CURB_YELLOW, true, LOD_DETAIL);
    auto& red    = batcher.get(cell, MAT_CURB_RED, true, LOD_DETAIL);

    steel.setColor({0.36f, 0.39f, 0.43f}, 1.0f);
    steel.cylinder(f.pt(0.0f, 0.0f, 0.0f), f.pt(0.0f, 1.75f, 0.0f), 0.035f, 6, true);

    yellow.setColor({1.0f, 0.90f, 0.20f}, 1.0f);
    yellow.orientedBox(f.pt(0.0f, 1.48f, 0.0f), f.fwd, f.up, f.right,
                       {0.025f, 0.36f, 0.30f}, true, 0.92f);
    // Bold dark/red chevron accent bars on front face (+f.fwd)
    red.setColor({0.18f, 0.16f, 0.15f}, 1.0f);
    red.orientedBox(f.pt(0.030f, 1.56f, 0.0f), f.fwd, f.up, f.right,
                    {0.008f, 0.055f, 0.20f}, false, 0.95f);
    red.orientedBox(f.pt(0.030f, 1.40f, 0.0f), f.fwd, f.up, f.right,
                    {0.008f, 0.055f, 0.20f}, false, 0.95f);
}

// ============================================================================
// DISTRICT 5: WATERFRONT BOARDWALK, PIER & MARINA (X[-186, +186], Z[+78, +148])
// ============================================================================
void buildDistrict5Waterfront(WorldBuildContext& ctx) {
    using namespace WorldLayout;
    ParkBatcher& B = ctx.batcher;
    World& W = ctx.world;

    // ------------------------------------------------------------------------
    // 5A. PALM-LINED OCEANVIEW BLVD WATERFRONT PROMENADE (Z[78, 94] & Z~110)
    // ------------------------------------------------------------------------
    {
        // Keep Oceanview Blvd roadway (Z[79.5, 90.5]) and Observatory Hill Hill Bomb exit
        // corridor (X[-118, -86], Z[74, 94]) completely open for 100 km/h runouts!
        unsigned palmSeed = 5001;
        const float southPalmXs[] = {
            -173.0f,                            // West coastal corner (open X<-174 for D10 Coastal Arch Bridge!)
            -63.0f, -52.0f, -40.0f, -31.0f,     // Mid-West promenade (between Lot & Pier)
            16.0f, 25.0f,                       // East Pier Plaza framing
            76.0f, 92.0f, 108.0f, 126.0f, 144.0f, 162.0f, 178.0f // Beachfront Palm Avenue
        };
        for (float px : southPalmXs) {
            float h = 8.6f + randf(palmSeed) * 3.4f;
            float leanYaw = 1.25f + (randf(palmSeed) - 0.5f) * 0.9f;
            float leanAmt = 0.85f + randf(palmSeed) * 1.05f;
            world_props::addPalmTree(B, spatialCell(px, 92.9f), {px, 0.0f, 92.9f}, h, leanYaw, leanAmt, palmSeed);
        }

        // Coastal gooseneck streetlights along Oceanview Blvd south promenade
        // (addSeawallPromenade already places coastal lamps along Z=112.65; registerLight=false here
        // so District 5 registers only its exact 4 canonical floodlights!)
        const float lampXs[] = { -170.0f, -148.0f, -124.0f, -74.0f, -46.0f, 20.0f, 84.0f, 118.0f, 154.0f };
        for (float lx : lampXs) {
            world_props::addStreetlight(B, W, spatialCell(lx, 92.3f), {lx, 0.0f, 92.3f}, -PI * 0.5f, 6.8f, false);
        }

        // V4 Outer-District Gateway Truss Arches straddling Oceanview Blvd (Z[78, 92]):
        //   1) West Gateway at X=-178 -> welcomes skaters onto D10 Coastal Arch Bridge (-188, 0, +96)!
        //   2) East Gateway at X=+184 -> welcomes skaters onto D8 Industrial Harbor Wharf (X=+190)!
        auto addBoulevardGatewayArch = [&](float gx, MatId bannerMat) {
            int cG = spatialCell(gx, 85.0f);
            auto& steel = B.get(cG, MAT_METAL_STEEL, true, LOD_OBSTACLE);
            steel.setColor({0.30f, 0.35f, 0.42f}, 1.0f);
            steel.setUVScale(0.45f);
            const float zN = 76.6f, zS = 93.4f, archH = 7.4f;
            steel.trussColumn({gx, 0.0f, zN}, archH, 0.90f, 0.90f, 4, 0.08f, 0.04f);
            steel.trussColumn({gx, 0.0f, zS}, archH, 0.90f, 0.90f, 4, 0.08f, 0.04f);
            steel.trussSpan({gx, archH - 0.45f, zN}, {gx, archH - 0.45f, zS}, 0.90f, 0.90f, 10, 0.08f, 0.04f);
            addOverheadBanner(B, {gx, 0.0f, zN + 0.9f}, {gx, 0.0f, zS - 0.9f},
                              5.1f, 6.95f, {1.0f, 0.0f, 0.0f}, bannerMat, LOD_OBSTACLE);
            world_props::addPoleFlag(B, cG, {gx, 0.0f, zN - 0.55f}, 0.0f, 8.2f, bannerMat);
            world_props::addPoleFlag(B, cG, {gx, 0.0f, zS + 0.55f}, 0.0f, 8.2f, bannerMat);
        };
        addBoulevardGatewayArch(-178.0f, MAT_BANNER_1);
        addBoulevardGatewayArch( 184.0f, MAT_BANNER_2);

        // Waxed red & yellow street curbs along Oceanview Blvd south promenade (grindable!)
        // West-Mid red curb (between Street Lot & Pier Plaza)
        {
            float cx0 = -64.0f, cx1 = -34.0f, cz0 = 93.2f, cz1 = 93.85f, ch = 0.22f;
            int cell = spatialCell(-49.0f, 93.5f);
            auto& red = B.get(cell, MAT_CURB_RED, true, LOD_OBSTACLE);
            red.setColor({1.0f, 0.98f, 0.96f}, 1.0f);
            red.setUVScale(0.65f);
            red.bevelBoxMinMax({cx0, 0.0f, cz0}, {cx1, ch, cz1}, 0.025f, false, 0.74f);
            ctx.addSolid({{cx0, 0.0f, cz0}, {cx1, ch, cz1}, SURF_CONCRETE});
            ctx.addEdge({{cx0, ch + 0.01f, cz0}, {cx1, ch + 0.01f, cz0}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
            ctx.addEdge({{cx0, ch + 0.01f, cz1}, {cx1, ch + 0.01f, cz1}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        }
        // Yellow promenade curb between Pier & Beach Amphitheater
        {
            float cx0 = 14.5f, cx1 = 26.5f, cz0 = 93.2f, cz1 = 93.85f, ch = 0.22f;
            int cell = spatialCell(20.5f, 93.5f);
            auto& yel = B.get(cell, MAT_CURB_YELLOW, true, LOD_OBSTACLE);
            yel.setColor({1.0f, 0.98f, 0.94f}, 1.0f);
            yel.setUVScale(0.65f);
            yel.bevelBoxMinMax({cx0, 0.0f, cz0}, {cx1, ch, cz1}, 0.025f, false, 0.74f);
            ctx.addSolid({{cx0, 0.0f, cz0}, {cx1, ch, cz1}, SURF_CONCRETE});
            ctx.addEdge({{cx0, ch + 0.01f, cz0}, {cx1, ch + 0.01f, cz0}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
            ctx.addEdge({{cx0, ch + 0.01f, cz1}, {cx1, ch + 0.01f, cz1}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        }

        // Coastal Seawall Coping Grind Rails along the West & Mid-West seawall promenade
        // (cleanly clear of Pier cutout X[-28,+12] and Beach cutout X[+26,+156])
        auto addSeawallGrindRail = [&](float x0, float x1, float zPos) {
            int cell = spatialCell(0.5f * (x0 + x1), zPos);
            auto& chrom = B.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            chrom.setColor({0.94f, 0.96f, 0.99f}, 1.0f);
            chrom.setUVScale(1.0f);
            Vec3 a(x0, 0.56f, zPos), b(x1, 0.56f, zPos);
            chrom.tubeRail(a, b, 0.042f, 0.0f, 0.0f, 2, 10, true, true);
            ctx.addEdge({a + Vec3(0, 0.01f, 0), b + Vec3(0, 0.01f, 0), {0, 1, 0}, EDGE_RAIL, -1, -1});
        };
        addSeawallGrindRail(-60.0f, -44.0f, 109.6f);
        addSeawallGrindRail( 15.0f,  24.5f, 109.6f);

        // Pier Approach Plaza benches, slalom bollards & coastal signage (Warp #5 at (-8, 0, +104) kept 100% open!)
        world_props::addSkateBench(B, W, spatialCell(-36.0f, 104.0f), {-36.0f, 0.0f, 104.0f}, 0.0f, 2.8f, true);
        world_props::addSkateBench(B, W, spatialCell(-46.0f, 104.0f), {-46.0f, 0.0f, 104.0f}, 0.0f, 2.8f, true);
        world_props::addSkateBench(B, W, spatialCell( 18.0f, 104.0f), { 18.0f, 0.0f, 104.0f}, 0.0f, 2.8f, true);
        world_props::addSkateBench(B, W, spatialCell(-56.0f,  98.0f), {-56.0f, 0.0f,  98.0f}, 0.0f, 2.6f, true);

        // Coastal bollards framing Pier Plaza entrance (wide 4m spacing so you can slalom straight through!)
        for (float bx : {-24.0f, -19.5f, 3.5f, 8.0f}) {
            world_props::addBollard(B, W, spatialCell(bx, 94.5f), {bx, 0.0f, 94.5f}, 0.85f, true);
        }
        // Coastal newsstand & bus shelter along Oceanview Blvd south promenade (yaw=PI -> faces North toward Blvd!)
        world_props::addBusShelter(B, W, spatialCell(-39.0f, 95.8f), {-39.0f, 0.0f, 95.8f}, PI, 4.8f);
        world_props::addNewsstand(B, W, spatialCell( 18.5f, 96.2f), { 18.5f, 0.0f, 96.2f}, PI, {0.16f, 0.56f, 0.72f});

        // Pier entrance sponsor banners & waving flags flanking the Pier sightline
        world_props::addPoleFlag(B, spatialCell(-26.0f, 108.5f), {-26.0f, 0.0f, 108.5f}, 0.15f, 6.2f, MAT_BANNER_1);
        world_props::addPoleFlag(B, spatialCell( 10.0f, 108.5f), { 10.0f, 0.0f, 108.5f}, 0.15f, 6.2f, MAT_BANNER_2);

        // V3 Waterfront Promenade Street-Density Props (all clear of Warp #5 (-8,0,104), Pier ramp & AI Path 5!)
        // Crisp painted coastal crosswalks across Oceanview Blvd connecting Downtown/Memorial/Beach/Pier!
        world_props::addCrosswalk(ctx, {-126.0f, 0.0f, 85.0f}, PI * 0.5f, 13.0f, 3.0f);
        world_props::addCrosswalk(ctx, {  -8.0f, 0.0f, 85.0f}, PI * 0.5f, 13.0f, 3.0f);
        world_props::addCrosswalk(ctx, {  50.0f, 0.0f, 85.0f}, PI * 0.5f, 13.0f, 3.0f);
        world_props::addCrosswalk(ctx, { 115.0f, 0.0f, 85.0f}, PI * 0.5f, 13.0f, 3.0f);

        // Grindable chrome bike racks flanking Pier Approach Plaza
        world_props::addBikeRack(ctx, {-28.5f, 0.0f, 96.4f}, 0.0f);
        world_props::addBikeRack(ctx, { 13.8f, 0.0f, 96.4f}, 0.0f);

        // Colorful coastal café umbrellas along West Pier Promenade terrace
        world_props::addCafeUmbrella(ctx, {-49.5f, 0.0f, 97.2f},  0.35f, {0.16f, 0.64f, 0.78f});
        world_props::addCafeUmbrella(ctx, {-33.5f, 0.0f, 97.2f}, -0.40f, {0.94f, 0.42f, 0.24f});

        // Street trash bins & skateable utility electrical box along promenade edge
        world_props::addTrashBin(ctx, {-42.5f, 0.0f, 95.6f}, 0.0f);
        world_props::addTrashBin(ctx, {-25.8f, 0.0f, 95.6f}, 0.0f);
        world_props::addTrashBin(ctx, { 11.8f, 0.0f, 95.6f}, 0.0f);
        world_props::addTrashBin(ctx, { 22.2f, 0.0f, 96.2f}, 0.0f);
        world_props::addElectricalBox(ctx, {-61.8f, 0.0f, 95.4f}, 0.0f);

        // Classic angled yellow street pole jam launching East along West Promenade!
        world_props::addPoleJam(ctx, {-60.0f, 0.0f, 104.2f}, 0.08f, 1.05f);
    }

    // ------------------------------------------------------------------------
    // 5B. WATERFRONT ASPHALT STREET LOT (X[-168, -68], Z[92, 110])
    // ------------------------------------------------------------------------
    {
        const float lotX0 = -168.0f, lotX1 = -68.0f;
        const float lotZ0 =   92.0f, lotZ1 = 110.0f;
        const float lotY  =   0.015f;

        // Split asphalt slab cleanly at spatial cell boundary X = -95 (Cell 12 vs Cell 13)
        auto emitLotSlab = [&](float x0, float x1) {
            int cell = spatialCell(0.5f * (x0 + x1), 101.0f);
            auto& asph = B.get(cell, MAT_ASPHALT, false, LOD_MACRO);
            asph.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            asph.setUVScale(0.11f);
            asph.bevelBoxMinMax({x0, -0.02f, lotZ0}, {x1, lotY, lotZ1}, 0.01f, false, 0.90f);
        };
        emitLotSlab(lotX0, -95.0f);
        emitLotSlab(-95.0f, lotX1);
        // Asphalt rolling audio & smooth heightfield surface across entire lot
        ctx.addHF(lotX0, lotZ0, lotX1, lotZ1, HF_LINEAR_X, lotY, lotY, 0.0f, SURF_ASPHALT, false);

        // Faded painted parking bay stripes (North & South rows, LOD_DETAIL)
        for (float px = -164.0f; px <= -72.0f; px += 4.6f) {
            int cell = spatialCell(px, 101.0f);
            auto& lines = B.get(cell, MAT_CURB_YELLOW, false, LOD_DETAIL);
            lines.setColor({0.88f, 0.84f, 0.70f}, 0.85f);
            lines.setUVScale(0.5f);
            lines.quad({px - 0.065f, lotY + 0.004f, 92.6f}, {px + 0.065f, lotY + 0.004f, 92.6f},
                       {px + 0.065f, lotY + 0.004f, 97.0f}, {px - 0.065f, lotY + 0.004f, 97.0f},
                       {0, 1, 0}, 0.13f, 4.4f);
            lines.quad({px - 0.065f, lotY + 0.004f, 105.0f}, {px + 0.065f, lotY + 0.004f, 105.0f},
                       {px + 0.065f, lotY + 0.004f, 109.4f}, {px - 0.065f, lotY + 0.004f, 109.4f},
                       {0, 1, 0}, 0.13f, 4.4f);
        }

        // 12 Concrete Wheel-Stops (ALL grindable! 6 North row + 6 South row)
        const float wsNorthXs[6] = { -160.0f, -150.0f, -140.0f, -124.0f, -110.0f, -84.0f };
        const float wsSouthXs[6] = { -156.0f, -144.0f, -132.0f, -104.0f,  -88.0f, -76.0f };
        for (int i = 0; i < 6; i++) {
            world_props::addWheelStop(B, W, spatialCell(wsNorthXs[i], 96.6f),
                                      {wsNorthXs[i], lotY, 96.6f}, 0.0f, 2.0f, (i % 2 == 0));
            world_props::addWheelStop(B, W, spatialCell(wsSouthXs[i], 105.4f),
                                      {wsSouthXs[i], lotY, 105.4f}, 0.0f, 2.0f, (i % 2 == 1));
        }

        // 6 Graffiti-Tagged Jersey Barriers (variants 0, 1, 2 -> MAT_GRAFFITI_1/2/3, ALL grindable!)
        // Barriers #1 & #2: Hero Waterfront Gap Barrier Duo (N-S at x = -114.0)
        world_props::addJerseyBarrier(B, W, spatialCell(-114.0f,  99.3f), {-114.0f, lotY,  99.3f}, PI * 0.5f, 3.4f, 0);
        world_props::addJerseyBarrier(B, W, spatialCell(-114.0f, 102.9f), {-114.0f, lotY, 102.9f}, PI * 0.5f, 3.4f, 1);
        // Barrier #3: West angled street tech barrier
        world_props::addJerseyBarrier(B, W, spatialCell(-142.2f, 101.0f), {-142.2f, lotY, 101.0f},  0.22f,    3.4f, 2);
        // Barriers #4 & #5: East lot parallel angled hip/alley barriers
        world_props::addJerseyBarrier(B, W, spatialCell( -88.2f,  99.2f), { -88.2f, lotY,  99.2f}, -0.15f,    3.4f, 0);
        world_props::addJerseyBarrier(B, W, spatialCell( -87.2f, 103.2f), { -87.2f, lotY, 103.2f},  0.18f,    3.4f, 1);
        // Barrier #6: NE corner slappy/wallride barrier
        world_props::addJerseyBarrier(B, W, spatialCell( -75.5f,  96.5f), { -75.5f, lotY,  96.5f},  0.28f,    3.4f, 2);

        // Bank-to-Barrier WATERFRONT BARRIER GAP (850 pts)!
        // Smooth concrete launch bank (X[-122.0, -117.4]) -> twin barriers (x=-114) -> landing bank (X[-111.5, -107.2])
        {
            const float gz0 = 98.6f, gz1 = 103.6f, gzc = 101.1f, gw = gz1 - gz0;
            const float kH = 1.04f, lH = 0.88f;
            int cell = spatialCell(-114.0f, gzc);
            auto& conc = B.get(cell, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
            auto& yel  = B.get(cell, MAT_CURB_YELLOW, true, LOD_OBSTACLE);

            conc.setColor({0.95f, 0.94f, 0.91f}, 1.0f);
            conc.setUVScale(0.45f);
            conc.bank({-122.0f, lotY, gzc}, { 1.0f, 0.0f, 0.0f}, gw, 4.6f, kH, true, true);
            conc.bank({-107.2f, lotY, gzc}, {-1.0f, 0.0f, 0.0f}, gw, 4.3f, lH, true, true);

            // Launch & landing analytic heightfields + backing solids strictly below ramp surfaces
            ctx.addHF(-122.0f, gz0, -117.4f, gz1, HF_LINEAR_X, lotY, lotY + kH, 0.0f, SURF_CONCRETE, false);
            ctx.addSolid({{-118.2f, lotY, gz0}, {-117.4f, lotY + 0.68f, gz1}, SURF_CONCRETE});

            ctx.addHF(-111.5f, gz0, -107.2f, gz1, HF_LINEAR_X, lotY + lH, lotY, 0.0f, SURF_CONCRETE, false);
            ctx.addSolid({{-111.5f, lotY, gz0}, {-110.8f, lotY + 0.56f, gz1}, SURF_CONCRETE});

            // High-visibility painted launch lip stripe
            yel.setColor({1.0f, 0.92f, 0.30f}, 1.0f);
            yel.boxMinMax({-117.62f, lotY + kH - 0.07f, gz0}, {-117.38f, lotY + kH + 0.01f, gz1}, false, 0.95f);

            // GapZone #1 (District 5): WATERFRONT BARRIER GAP (850)
            ctx.addGap({{-117.2f, 0.70f, 98.2f}, {-111.2f, 5.50f, 104.0f}, "WATERFRONT BARRIER GAP", 850});
        }

        // 3 Industrial Dumpsters (ALL grindable!) + Dumpster #3 kicker bank
        world_props::addDumpster(B, W, spatialCell(-164.5f,  96.0f), {-164.5f, lotY,  96.0f},  PI * 0.5f);
        world_props::addDumpster(B, W, spatialCell(-164.5f, 105.5f), {-164.5f, lotY, 105.5f},  PI * 0.5f);
        world_props::addDumpster(B, W, spatialCell( -71.2f, 106.2f), { -71.2f, lotY, 106.2f}, -PI * 0.5f);
        {
            // Small street bank leading into East Dumpster #3 for wallrides/transfers
            auto& conc = B.get(spatialCell(-74.6f, 106.2f), MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
            conc.setColor({0.93f, 0.92f, 0.89f}, 1.0f);
            conc.setUVScale(0.45f);
            conc.bank({-76.4f, lotY, 106.2f}, {1.0f, 0.0f, 0.0f}, 2.4f, 3.0f, 0.72f, true, true);
            ctx.addHF(-76.4f, 105.0f, -73.4f, 107.4f, HF_LINEAR_X, lotY, lotY + 0.72f, 0.0f, SURF_CONCRETE, false);
        }

        // Street Lot Flatbar Rails (3 rails, incl. 2-segment kinked center bar!) & Manny Pad
        {
            auto& ch12 = B.get(spatialCell(-153.5f, 101.0f), MAT_METAL_CHROME, true, LOD_OBSTACLE);
            ch12.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            ch12.setUVScale(1.0f);
            // Flatbar #1 (West)
            ch12.tubeRail({-158.0f, lotY + 0.49f, 101.0f}, {-149.0f, lotY + 0.49f, 101.0f},
                          0.042f, lotY, lotY, 1, 12, true, true);
            ctx.addEdge({{-158.0f, lotY + 0.50f, 101.0f}, {-149.0f, lotY + 0.50f, 101.0f},
                         {0, 1, 0}, EDGE_RAIL, -1, -1});

            // Center-West Coping Manny Pad (4 grindable edges!)
            ctx.addCopingLedge(-135.0f, 99.6f, -126.0f, 102.2f, lotY, lotY + 0.38f,
                               MAT_CONCRETE_PLAZA, true, EDGE_LEDGE, LOD_OBSTACLE);

            // Flatbar #2 (Mid-East 2-segment kinked rail, chained!)
            Vec3 k0(-102.0f, lotY + 0.47f, 101.0f);
            Vec3 k1( -98.0f, lotY + 0.59f, 101.0f);
            Vec3 k2( -94.0f, lotY + 0.47f, 101.0f);
            auto& chMid = B.get(spatialCell(-98.0f, 101.0f), MAT_METAL_CHROME, true, LOD_OBSTACLE);
            chMid.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            chMid.tubeRail(k0, k1, 0.042f, lotY, lotY, 0, 12, true, false);
            chMid.tubeRail(k1, k2, 0.042f, lotY, lotY, 0, 12, true, true);
            ctx.addEdgeChain({k0, k1, k2}, {0, 1, 0}, EDGE_RAIL, false);

            // Flatbar #3 (East)
            auto& ch13 = B.get(spatialCell(-79.0f, 100.8f), MAT_METAL_CHROME, true, LOD_OBSTACLE);
            ch13.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            ch13.tubeRail({-82.0f, lotY + 0.46f, 100.8f}, {-76.0f, lotY + 0.46f, 100.8f},
                          0.042f, lotY, lotY, 1, 12, true, true);
            ctx.addEdge({{-82.0f, lotY + 0.47f, 100.8f}, {-76.0f, lotY + 0.47f, 100.8f},
                         {0, 1, 0}, EDGE_RAIL, -1, -1});
        }

        // Fire Hydrants along the Street Lot perimeter curbs
        world_props::addFireHydrant(B, W, spatialCell(-166.5f, 92.6f), {-166.5f, lotY, 92.6f});
        world_props::addFireHydrant(B, W, spatialCell(-126.0f, 92.6f), {-126.0f, lotY, 92.6f});
        world_props::addFireHydrant(B, W, spatialCell( -69.5f, 93.0f), { -69.5f, lotY, 93.0f});

        // Chain-Link Perimeter Fences (with wide skateable drive-in entrances from Oceanview Blvd!)
        world_props::addChainLinkFence(B, W, spatialCell(-168.5f, 101.2f),
                                       {-168.5f, 0.0f, 92.2f}, {-168.5f, 0.0f, 110.2f}, 2.7f, true);
        world_props::addChainLinkFence(B, W, spatialCell(-161.2f, 92.2f),
                                       {-168.5f, 0.0f, 92.2f}, {-154.0f, 0.0f, 92.2f}, 2.6f, true);
        world_props::addChainLinkFence(B, W, spatialCell(-127.0f, 92.2f),
                                       {-142.0f, 0.0f, 92.2f}, {-112.0f, 0.0f, 92.2f}, 2.6f, true);
        world_props::addChainLinkFence(B, W, spatialCell( -90.0f, 92.2f),
                                       { -96.0f, 0.0f, 92.2f}, { -84.0f, 0.0f, 92.2f}, 2.6f, true);
        world_props::addChainLinkFence(B, W, spatialCell( -68.0f, 106.1f),
                                       { -68.0f, 0.0f, 102.0f}, { -68.0f, 0.0f, 110.2f}, 2.6f, true);

        // Street-lot sponsor banner on West fence
        world_props::addSponsorBanner(B, spatialCell(-167.8f, 101.0f),
                                      {-167.8f, 0.0f, 101.0f}, PI * 0.5f, 6.4f, 1.9f, 3.2f, MAT_BANNER_1);

        // V3 Waterfront Street Lot Parked Coastal Cars, Pole Jam & Street Props
        // Cars sit cleanly inside outer north (Z=94.6) & south (Z=107.6) parking bays, keeping
        // the entire Z[97, 105] barrier-gap/rail/manny-pad corridor 100% open to shred!
        world_props::addParkedCar(ctx, {-154.0f, lotY,  94.6f}, 0.0f, {0.92f, 0.34f, 0.22f}); // sunset coral
        world_props::addParkedCar(ctx, {-133.0f, lotY,  94.6f}, PI,   {0.14f, 0.62f, 0.70f}); // surf teal
        world_props::addParkedCar(ctx, {-148.0f, lotY, 107.6f}, 0.0f, {0.94f, 0.74f, 0.20f}); // California gold
        world_props::addParkedCar(ctx, { -96.0f, lotY, 107.6f}, PI,   {0.94f, 0.94f, 0.91f}); // pearl white

        // Street-lot launch pole jam aimed into Manny Pad & Barrier Gap + utility box & trash bin
        world_props::addPoleJam(ctx, {-138.0f, lotY, 104.2f}, 0.12f, 1.02f);
        world_props::addTrashBin(ctx, {-166.2f, lotY, 100.8f}, 0.0f);
        world_props::addElectricalBox(ctx, {-69.8f, lotY, 96.8f}, PI * 0.5f);

        // District 5 Floodlight #1: (-120, 9, 100) — tower anchored on North fence line aiming South
        world_props::addFloodlightTower(B, W, spatialCell(-120.0f, 92.8f),
                                        {-120.0f, 0.0f, 92.8f}, PI * 0.5f, 9.8f, false);
        ctx.addFloodlight({-120.0f, 9.0f, 100.0f});
    }

    // ------------------------------------------------------------------------
    // 5C. WOODEN BOARDWALK PIER OVER THE PACIFIC OCEAN (X[-28,+12], Z[112,148], y=+0.55m)
    // ------------------------------------------------------------------------
    {
        const float px0 = PIER_X0, px1 = PIER_X1; // -28..+12 (40m wide)
        const float pz0 = PIER_Z0, pz1 = PIER_Z1; // 112..148 (36m out over Pacific!)
        const float py  = PIER_Y;                 // +0.55m

        // 1) Main Timber-Planked Pier Deck (Nano Banana MAT_PIER_WOOD, split at X = 0 across Cell 13 & Cell 14!)
        //    U runs along X (plank length), V runs along Z (pier walk direction -> authentic cross-planks!)
        auto emitPierDeck = [&](float x0, float x1) {
            int cell = spatialCell(0.5f * (x0 + x1), 130.0f);
            auto& pier = B.get(cell, MAT_PIER_WOOD, true, LOD_MACRO);
            pier.setColor({1.0f, 0.99f, 0.96f}, 1.0f);
            pier.setUVScale(0.38f);
            pier.bevelBoxMinMax({x0, py - 0.28f, pz0}, {x1, py, pz1}, 0.03f, true, 0.78f);

            // Perimeter heavy timber deck fascia beam
            auto& beam = B.get(cell, MAT_WOOD_SLAT, true, LOD_MACRO);
            beam.setColor({0.78f, 0.70f, 0.60f}, 1.0f);
            beam.setUVScale(0.35f);
            beam.boxMinMax({x0, py - 0.52f, pz1 - 0.35f}, {x1, py - 0.26f, pz1 + 0.04f}, true, 0.70f);
        };
        emitPierDeck(px0, 0.0f);
        emitPierDeck(0.0f, px1);
        ctx.addSolid({{px0, 0.0f, pz0}, {px1, py, pz1}, SURF_WOOD});

        // 2) Heavy Weathered Ocean Pilings, Under-Deck Timber Girders & Mooring Bollards (LOD_MACRO)
        const float pilingXs[] = { -27.4f, -21.0f, -14.5f, -8.0f, -1.5f, 5.0f, 11.4f };
        const float pilingZs[] = { 114.5f, 121.0f, 127.5f, 134.0f, 140.5f, 147.5f };
        for (int iz = 0; iz < 6; iz++) {
            float pz = pilingZs[iz];
            // Transverse timber cross-beam tying each bent of pilings beneath the deck
            for (int half = 0; half < 2; half++) {
                float gx0 = (half == 0) ? px0 : 0.0f;
                float gx1 = (half == 0) ? 0.0f : px1;
                auto& wood = B.get(spatialCell(0.5f * (gx0 + gx1), pz), MAT_WOOD_SLAT, true, LOD_MACRO);
                wood.setColor({0.68f, 0.60f, 0.50f}, 1.0f);
                wood.setUVScale(0.35f);
                wood.boxMinMax({gx0 + 0.2f, py - 0.56f, pz - 0.16f}, {gx1 - 0.2f, py - 0.28f, pz + 0.16f}, true, 0.65f);
            }
            for (int ix = 0; ix < 7; ix++) {
                float px = pilingXs[ix];
                bool isEdge = (ix == 0 || ix == 6 || iz == 5);
                int cell = spatialCell(px, pz);
                auto& bark = B.get(cell, MAT_BARK, true, LOD_MACRO);
                bark.setColor({0.58f, 0.52f, 0.44f}, 1.0f);
                bark.setUVScale(0.60f);
                float topY = isEdge ? (py + 0.72f) : (py - 0.30f);
                float rad  = isEdge ? 0.22f : 0.20f;
                // Extends deep beneath ocean surface (y = -2.4m) so pilings stand solid in the water
                bark.cylinderTaper({px, -2.4f, pz}, {px, topY, pz}, rad * 1.12f, rad, 6, false, true);

                // Diagonal timber cross-bracing between adjacent outer pilings
                if (isEdge && iz + 1 < 6 && (ix == 0 || ix == 6)) {
                    float nz = pilingZs[iz + 1];
                    auto& wood = B.get(cell, MAT_WOOD_SLAT, true, LOD_MACRO);
                    wood.setColor({0.62f, 0.54f, 0.44f}, 1.0f);
                    wood.cylinder({px, -0.55f, pz}, {px, py - 0.35f, nz}, 0.09f, 5, false);
                    wood.cylinder({px, py - 0.35f, pz}, {px, -0.55f, nz}, 0.09f, 5, false);
                }
            }
        }

        // 3) Smooth Seawall-to-Pier Entry Ramps (Warp #5 at (-8, 0, +104) shoots straight onto Pier!)
        {
            const float rampX0 = -20.0f, rampX1 = 4.0f, rampZ0 = 108.2f, rampZ1 = pz0 + 0.04f;
            // Split entry ramp cleanly at X = 0 across Cell 13 & Cell 14
            auto emitEntryRamp = [&](float x0, float x1) {
                float rcx = 0.5f * (x0 + x1);
                auto& pier = B.get(spatialCell(rcx, 110.0f), MAT_PIER_WOOD, true, LOD_OBSTACLE);
                pier.setColor({1.0f, 0.98f, 0.95f}, 1.0f);
                pier.setUVScale(0.38f);
                pier.bank({rcx, 0.0f, rampZ0}, {0.0f, 0.0f, 1.0f}, x1 - x0, rampZ1 - rampZ0, py, true, false);
            };
            emitEntryRamp(rampX0, 0.0f);
            emitEntryRamp(0.0f, rampX1);
            ctx.addHF(rampX0, rampZ0, rampX1, rampZ1, HF_LINEAR_Z, 0.0f, py, 0.0f, SURF_WOOD, false);

            // Flanking 3-step timber boardwalk staircases + sloped chrome entry handrails
            auto addPierEntrySteps = [&](float sx0, float sx1, float railX) {
                float scx = 0.5f * (sx0 + sx1);
                int cell = spatialCell(scx, 110.6f);
                auto& pier = B.get(cell, MAT_PIER_WOOD, true, LOD_OBSTACLE);
                pier.setColor({0.98f, 0.96f, 0.92f}, 1.0f);
                pier.setUVScale(0.42f);
                const int steps = 3;
                const float sRise = py / (float)steps;
                const float sRun  = 0.75f;
                pier.staircase({scx, py, pz0}, {0.0f, 0.0f, -1.0f}, sx1 - sx0, steps, sRise, sRun, true, 0.0f);
                for (int i = 0; i < steps; i++) {
                    float zHi = pz0 - i * sRun;
                    float zLo = zHi - sRun;
                    float topY = py - (i + 1) * sRise;
                    if (topY > 0.02f) {
                        ctx.addSolid({{sx0, 0.0f, zLo}, {sx1, topY, zHi}, SURF_WOOD});
                    }
                }
                // Sloped chrome entry handrail flanking the main ramp
                auto& chrom = B.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);
                chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
                Vec3 ra(railX, 0.62f, rampZ0 + 0.2f);
                Vec3 rb(railX, py + 0.62f, pz0 + 0.4f);
                chrom.tubeRail(ra, rb, 0.042f, 0.0f, py, 1, 10, true, true);
                ctx.addEdge({ra + Vec3(0, 0.01f, 0), rb + Vec3(0, 0.01f, 0), {0, 1, 0}, EDGE_RAIL, -1, -1});
            };
            addPierEntrySteps(px0 + 0.4f, rampX0 - 0.3f, rampX0 - 0.15f);
            addPierEntrySteps(rampX1 + 0.3f, px1 - 0.4f, rampX1 + 0.15f);
        }

        // 4) Chrome Pier-Edge Handrails (chained EDGE_RAIL + safety timber toe-curbs preventing ocean roll-off!)
        auto addPierEdgeGuard = [&](float railX, float curbX0, float curbX1) {
            int cell = spatialCell(railX, 130.0f);
            auto& wood  = B.get(cell, MAT_WOOD_SLAT, true, LOD_OBSTACLE);
            auto& chrom = B.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);

            // Timber bumper curb (0.48m tall solid -> blocks rolling off into water, easily ollied onto rail!)
            wood.setColor({0.78f, 0.70f, 0.60f}, 1.0f);
            wood.setUVScale(0.55f);
            wood.bevelBoxMinMax({curbX0, py, pz0 + 0.2f}, {curbX1, py + 0.32f, pz1 - 0.2f}, 0.02f, false, 0.78f);
            ctx.addSolid({{curbX0, py, pz0 + 0.2f}, {curbX1, py + 0.48f, pz1 - 0.2f}, SURF_WOOD});

            // 3 chained segments of gleaming coastal chrome pier-edge handrail at y = py + 0.78m
            chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            chrom.setUVScale(1.0f);
            const float rz[4] = { 112.4f, 124.0f, 136.0f, 147.2f };
            std::vector<Vec3> pts;
            for (int i = 0; i < 4; i++) {
                pts.push_back({railX, py + 0.78f, rz[i]});
            }
            for (int i = 0; i < 3; i++) {
                chrom.tubeRail(pts[i], pts[i + 1], 0.042f, py + 0.30f, py + 0.30f, 2, 10, (i == 0), true);
                // Mid tension cable bar
                chrom.cylinder(pts[i] - Vec3(0, 0.28f, 0), pts[i + 1] - Vec3(0, 0.28f, 0), 0.016f, 6, false);
            }
            ctx.addEdgeChain(pts, {0, 1, 0}, EDGE_RAIL, false);
        };
        addPierEdgeGuard(px0 + 0.42f, px0, px0 + 0.35f);
        addPierEdgeGuard(px1 - 0.42f, px1 - 0.35f, px1);

        // Warm coastal pier lantern bollards along both pier edges (LOD_DETAIL)
        for (float lz : { 116.0f, 126.0f, 136.0f }) {
            addPierLampBollard(B, {px0 + 0.65f, py, lz});
            addPierLampBollard(B, {px1 - 0.65f, py, lz});
        }

        // 5) Wooden A-Frame Spine + Pier Kicker Gap (BOARDWALK PIER GAP, 900 pts!)
        {
            // West Half (X[-14.5, -8.5]): Back-to-back wooden spine with chrome coping apex
            const float spX0 = -14.5f, spX1 = -8.5f, spCX = 0.5f * (spX0 + spX1), spW = spX1 - spX0;
            const float spZ0 = 119.5f, spZM = 123.75f, spZ1 = 128.0f, spH = 1.40f, spK = 0.90f;
            int cell = spatialCell(spCX, spZM);
            auto& skW   = B.get(cell, MAT_SKATELITE, true, LOD_OBSTACLE);
            auto& chrom = B.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);

            skW.setColor({0.98f, 0.94f, 0.88f}, 1.0f);
            skW.setUVScale(0.36f);
            skW.quarterPipe({spCX, py, spZ0}, {0.0f, 0.0f,  1.0f}, spW, spZM - spZ0, spH, 14, spK, 0.0f, true, false);
            skW.quarterPipe({spCX, py, spZ1}, {0.0f, 0.0f, -1.0f}, spW, spZ1 - spZM, spH, 14, spK, 0.0f, true, false);
            ctx.addHF(spX0, spZ0, spX1, spZM, HF_QP_POS_Z, py, spH, spK, SURF_WOOD, true);
            ctx.addHF(spX0, spZM, spX1, spZ1, HF_QP_NEG_Z, py, spH, spK, SURF_WOOD, true);
            ctx.addSolid({{spX0, py, spZM - 0.65f}, {spX1, py + 0.72f, spZM + 0.65f}, SURF_WOOD});

            chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            chrom.cylinder({spX0, py + spH + 0.03f, spZM}, {spX1, py + spH + 0.03f, spZM}, 0.048f, 10, true);
            ctx.addEdge({{spX0, py + spH + 0.04f, spZM}, {spX1, py + spH + 0.04f, spZM},
                         {0, 1, 0}, EDGE_COPING, -1, -1});

            // East Half (X[-7.5, -1.5]): A-Frame Kicker-to-Kicker Gap + Center Grind Bridge Rail!
            const float gapX0 = -7.5f, gapX1 = -1.5f, gapCX = 0.5f * (gapX0 + gapX1), gapW = gapX1 - gapX0;
            const float gK0 = 118.8f, gK1 = 122.3f, gL0 = 125.5f, gL1 = 129.0f, gH = 1.02f;
            skW.bank({gapCX, py, gK0}, {0.0f, 0.0f,  1.0f}, gapW, gK1 - gK0, gH, true, true);
            skW.bank({gapCX, py, gL1}, {0.0f, 0.0f, -1.0f}, gapW, gL1 - gL0, gH, true, true);
            ctx.addHF(gapX0, gK0, gapX1, gK1, HF_LINEAR_Z, py, py + gH, 0.0f, SURF_WOOD, false);
            ctx.addHF(gapX0, gL0, gapX1, gL1, HF_LINEAR_Z, py + gH, py, 0.0f, SURF_WOOD, false);
            ctx.addSolid({{gapX0, py, gK1 - 0.65f}, {gapX1, py + 0.62f, gK1}, SURF_WOOD});
            ctx.addSolid({{gapX0, py, gL0}, {gapX1, py + 0.62f, gL0 + 0.65f}, SURF_WOOD});

            // Grindable bridge rail spanning the open 3.2m pier gap!
            Vec3 brA(gapCX, py + gH + 0.14f, gK1 - 0.15f);
            Vec3 brB(gapCX, py + gH + 0.14f, gL0 + 0.15f);
            chrom.tubeRail(brA, brB, 0.044f, py + gH - 0.10f, py + gH - 0.10f, 0, 10, true, true);
            ctx.addEdge({brA + Vec3(0, 0.01f, 0), brB + Vec3(0, 0.01f, 0), {0, 1, 0}, EDGE_RAIL, -1, -1});

            // GapZone #2 (District 5): BOARDWALK PIER GAP (900)
            ctx.addGap({{spX0, py + 1.10f, 122.0f}, {gapX1, py + 6.50f, 125.8f}, "BOARDWALK PIER GAP", 900});
        }

        // 6) Coastal Bait Shop Pavilion (West Pier Side: X[-26.2, -16.2], Z[121.5, 134.5])
        //    Includes grindable wrap-around porch + North roof launch kicker + skateable roof!
        {
            const float porchY = py + 0.42f; // 0.97m
            const float roofY  = 3.95f;
            int cell = spatialCell(-21.5f, 128.0f);
            auto& pier  = B.get(cell, MAT_PIER_WOOD, true, LOD_OBSTACLE);
            auto& wood  = B.get(cell, MAT_WOOD_SLAT, true, LOD_OBSTACLE);
            auto& store = B.get(cell, MAT_STOREFRONT_1, true, LOD_OBSTACLE);
            auto& awn   = B.get(cell, MAT_AWNING, true, LOD_OBSTACLE);
            auto& metal = B.get(cell, MAT_CORRUGATED_METAL, true, LOD_OBSTACLE);
            auto& chrom = B.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            auto& ban   = B.get(cell, MAT_BANNER_1, false, LOD_OBSTACLE);
            auto& skW   = B.get(cell, MAT_SKATELITE, true, LOD_OBSTACLE);

            // Wrap-around grindable timber porch platform (y = 0.55..0.97m, Nano Banana MAT_PIER_WOOD!)
            pier.setColor({0.95f, 0.92f, 0.86f}, 1.0f);
            pier.setUVScale(0.45f);
            pier.bevelBoxMinMax({-26.2f, py, 121.5f}, {-16.2f, porchY, 134.5f}, 0.025f, false, 0.78f);
            ctx.addSolid({{-26.2f, py, 121.5f}, {-16.2f, porchY, 134.5f}, SURF_WOOD});

            // Chrome angle-iron coping + chained grind edges on East & South porch perimeter!
            chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            chrom.boxMinMax({-16.23f, porchY - 0.01f, 121.5f}, {-16.19f, porchY + 0.012f, 134.5f}, false, 0.95f);
            chrom.boxMinMax({-26.2f,  porchY - 0.01f, 134.47f}, {-16.2f, porchY + 0.012f, 134.52f}, false, 0.95f);
            ctx.addEdgeChain({{-16.2f, porchY + 0.015f, 121.5f},
                              {-16.2f, porchY + 0.015f, 134.5f},
                              {-26.2f, porchY + 0.015f, 134.5f}}, {0, 1, 0}, EDGE_LEDGE, false);

            // Main weathered timber Bait Shop cabin (X[-25.6, -18.2], Z[123.0, 132.5], y = 0.97..3.95m)
            wood.setColor({0.82f, 0.87f, 0.88f}, 1.0f); // bleached coastal seafoam-grey clapboard
            wood.setUVScale(0.42f);
            wood.bevelBoxMinMax({-25.6f, porchY, 123.0f}, {-18.2f, roofY - 0.25f, 132.5f}, 0.04f, false, 0.76f);
            ctx.addSolid({{-25.6f, porchY, 123.0f}, {-18.2f, roofY, 132.5f}, SURF_WOOD});

            // California boardwalk retail storefront elevation facing East onto the pier boardwalk
            store.setColor({1.0f, 0.98f, 0.94f}, 1.0f);
            store.quadUV({-18.14f, porchY + 0.04f, 132.2f}, {-18.14f, porchY + 0.04f, 123.3f},
                         {-18.14f, roofY - 0.28f,  123.3f}, {-18.14f, roofY - 0.28f,  132.2f},
                         {1, 0, 0}, {0.0f, 0.0f}, {2.0f, 0.0f}, {2.0f, 1.0f}, {0.0f, 1.0f},
                         0.85f, 0.85f, 1.0f, 1.0f);

            // Colorful striped coastal boardwalk shop awning overhanging the East pier porch!
            awn.setColor({1.0f, 0.98f, 0.94f}, 1.0f);
            Vec3 awnN = Vec3(0.45f, 1.35f, 0.0f).normalized();
            awn.quadUV({-14.65f, 3.16f, 133.2f}, {-14.65f, 3.16f, 122.3f},
                       {-16.12f, 3.68f, 122.3f}, {-16.12f, 3.68f, 133.2f},
                       awnN, {0.0f, 0.0f}, {3.2f, 0.0f}, {3.2f, 0.75f}, {0.0f, 0.75f},
                       0.88f, 0.88f, 1.0f, 1.0f);
            awn.quadUV({-14.65f, 3.14f, 122.3f}, {-14.65f, 3.14f, 133.2f},
                       {-16.12f, 3.66f, 133.2f}, {-16.12f, 3.66f, 122.3f},
                       -awnN, {3.2f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.75f}, {3.2f, 0.75f},
                       0.68f, 0.68f, 0.76f, 0.76f);
            // Striped front valance flap along x = -14.65
            awn.quadUV({-14.65f, 2.90f, 133.2f}, {-14.65f, 2.90f, 122.3f},
                       {-14.65f, 3.16f, 122.3f}, {-14.65f, 3.16f, 133.2f},
                       {1, 0, 0}, {0.0f, 0.0f}, {3.2f, 0.0f}, {3.2f, 0.20f}, {0.0f, 0.20f},
                       0.85f, 0.85f, 0.96f, 0.96f);

            // Porch roof support posts (4 timber columns along x = -16.55)
            wood.setColor({0.92f, 0.88f, 0.80f}, 1.0f);
            for (float cz : { 122.0f, 126.0f, 130.0f, 134.0f }) {
                wood.bevelBox({-16.55f, 0.5f * (porchY + roofY - 0.22f), cz},
                              {0.10f, 0.5f * (roofY - 0.22f - porchY), 0.10f}, 0.012f, false, 0.82f);
            }

            // Corrugated coastal-teal skateable pavilion roof deck (y = 3.70..3.95m)
            metal.setColor({0.22f, 0.56f, 0.62f}, 1.0f);
            metal.setUVScale(0.45f);
            metal.bevelBoxMinMax({-26.0f, roofY - 0.25f, 122.2f}, {-16.1f, roofY, 133.4f}, 0.03f, true, 0.84f);
            ctx.addSolid({{-26.0f, roofY - 0.25f, 122.2f}, {-16.1f, roofY, 133.4f}, SURF_METAL});
            // Grindable East & West roof eave rails!
            ctx.addEdge({{-16.1f, roofY + 0.02f, 122.4f}, {-16.1f, roofY + 0.02f, 133.2f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
            ctx.addEdge({{-26.0f, roofY + 0.02f, 122.4f}, {-26.0f, roofY + 0.02f, 133.2f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});

            // Bait Shop Fascia Signboard (double-sided un-mirrored: reads L-to-R from Pier +X AND Roof -X!)
            ban.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            // East face (+X facing Pier deck: viewed facing -X, +Z is LEFT (u=0) and -Z is RIGHT (u=1)!)
            ban.quadUV({-16.05f, roofY + 0.04f, 132.0f}, {-16.05f, roofY + 0.04f, 123.6f},
                       {-16.05f, roofY + 1.35f, 123.6f}, {-16.05f, roofY + 1.35f, 132.0f},
                       { 1, 0, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
            // West face (-X facing Bait Shop roof/West ocean: viewed facing +X, -Z is LEFT (u=0) and +Z is RIGHT (u=1)!)
            ban.quadUV({-16.09f, roofY + 0.04f, 123.6f}, {-16.09f, roofY + 0.04f, 132.0f},
                       {-16.09f, roofY + 1.35f, 132.0f}, {-16.09f, roofY + 1.35f, 123.6f},
                       {-1, 0, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});

            // North Roof Kicker Ramp (X[-24.4, -18.8], Z[115.2, 122.4], y = 0.55 -> 3.92m, ~25 deg!)
            skW.setColor({0.96f, 0.92f, 0.84f}, 1.0f);
            skW.setUVScale(0.35f);
            skW.bank({-21.6f, py, 115.2f}, {0.0f, 0.0f, 1.0f}, 5.6f, 7.2f, roofY - py, true, true);
            ctx.addHF(-24.4f, 115.2f, -18.8f, 122.4f, HF_LINEAR_Z, py, roofY, 0.0f, SURF_WOOD, true);
            ctx.addSolid({{-24.4f, py, 119.5f}, {-18.8f, py + 1.55f, 122.4f}, SURF_WOOD});

            // South Roof Drop-Off / Transfer Ramp (X[-24.4, -18.8], Z[133.4, 137.4], y = 3.95 -> 2.15m)
            skW.bank({-21.6f, 2.15f, 137.4f}, {0.0f, 0.0f, -1.0f}, 5.6f, 4.0f, roofY - 2.15f, true, true);
            ctx.addHF(-24.4f, 133.4f, -18.8f, 137.4f, HF_LINEAR_Z, roofY, 2.15f, 0.0f, SURF_WOOD, true);
        }

        // 7) East Pier Box Ledge, Curved Marina Rail & Coastal Benches (X[+2, +10])
        {
            ctx.addCopingLedge(2.8f, 122.0f, 6.2f, 131.0f, py, py + 0.50f,
                               MAT_PIER_WOOD, true, EDGE_LEDGE, LOD_OBSTACLE);

            // Curved 3-segment Marina Rail (chained!)
            int cell = spatialCell(8.6f, 128.0f);
            auto& chrom = B.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            Vec3 m0(8.4f, py + 0.52f, 120.5f);
            Vec3 m1(9.2f, py + 0.52f, 125.5f);
            Vec3 m2(8.6f, py + 0.52f, 130.5f);
            Vec3 m3(7.2f, py + 0.52f, 135.0f);
            chrom.tubeRail(m0, m1, 0.042f, py, py, 0, 10, true, false);
            chrom.tubeRail(m1, m2, 0.042f, py, py, 0, 10, true, false);
            chrom.tubeRail(m2, m3, 0.042f, py, py, 0, 10, true, true);
            ctx.addEdgeChain({m0, m1, m2, m3}, {0, 1, 0}, EDGE_RAIL, false);

            // Coastal pier benches, oceanfront café umbrellas & boardwalk trash bins (clear of pier skate runway!)
            world_props::addSkateBench(B, W, spatialCell(-22.0f, 114.4f), {-22.0f, py, 114.4f}, 0.0f, 2.6f, true);
            world_props::addSkateBench(B, W, spatialCell(  6.0f, 114.8f), {  6.0f, py, 114.8f}, 0.0f, 2.6f, true);
            world_props::addTrashBin(ctx, {-24.8f, py, 114.2f}, 0.0f);
            world_props::addTrashBin(ctx, {  8.8f, py, 114.6f}, 0.0f);
            world_props::addCafeUmbrella(ctx, {8.6f, py, 117.8f},  0.30f, {0.14f, 0.62f, 0.78f});
            world_props::addCafeUmbrella(ctx, {8.8f, py, 138.0f}, -0.45f, {0.95f, 0.50f, 0.22f});
        }

        // 8) Dramatic 2.4m Ocean-End Quarterpipe (X[-24.0, +8.0], Z[141.5, 147.8], lip y = 2.95m!)
        {
            const float qx0 = -24.0f, qx1 = 8.0f;
            const float qzFoot = 141.5f, qzLip = 145.0f, qzBack = 147.6f;
            const float qH = 2.40f, qRun = qzLip - qzFoot, qK = 0.968f;
            const float lipY = py + qH; // 2.95m

            // Split visual quarterpipe at X = 0 across Cell 13 & Cell 14
            auto emitOceanQP = [&](float x0, float x1) {
                float qcx = 0.5f * (x0 + x1);
                int cell = spatialCell(qcx, 144.5f);
                auto& skW = B.get(cell, MAT_SKATELITE, true, LOD_OBSTACLE);
                skW.setColor({1.0f, 0.97f, 0.92f}, 1.0f);
                skW.setUVScale(0.32f);
                skW.quarterPipe({qcx, py, qzFoot}, {0.0f, 0.0f, 1.0f}, x1 - x0, qRun, qH,
                                20, qK, qzBack - qzLip, true, true);
                auto& chrom = B.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);
                chrom.setColor({0.96f, 0.97f, 1.0f}, 1.0f);
                chrom.cylinder({x0, lipY + 0.035f, qzLip}, {x1, lipY + 0.035f, qzLip}, 0.048f, 10, true);
            };
            emitOceanQP(qx0, 0.0f);
            emitOceanQP(0.0f, qx1);

            ctx.addHF(qx0, qzFoot, qx1, qzLip, HF_QP_POS_Z, py, qH, qK, SURF_WOOD, true);
            ctx.addSolid({{qx0, py, qzLip}, {qx1, lipY, qzBack}, SURF_WOOD});
            // Solid backing strictly below steep upper transition curve
            ctx.addSolid({{qx0, py, qzFoot + 2.2f}, {qx1, py + 1.25f, qzLip}, SURF_WOOD});

            // 4 chained coping segments spanning all 32m overlooking the Pacific Ocean!
            std::vector<Vec3> qpCoping;
            for (int i = 0; i <= 4; i++) {
                qpCoping.push_back({lerpf(qx0, qx1, i / 4.0f), lipY + 0.045f, qzLip});
            }
            ctx.addEdgeChain(qpCoping, {0.0f, 0.92f, -0.39f}, EDGE_COPING, false);

            // Rear safety railing along Ocean-End QP top deck (overlooking the ocean!)
            ctx.addDeckRail({qx0 + 0.2f, lipY, qzBack - 0.15f}, {0.0f, lipY, qzBack - 0.15f}, 1.08f, false, LOD_OBSTACLE);
            ctx.addDeckRail({0.0f, lipY, qzBack - 0.15f}, {qx1 - 0.2f, lipY, qzBack - 0.15f}, 1.08f, false, LOD_OBSTACLE);

            // GapZone #3 (District 5): PIER QUARTER LAUNCH (1000)
            ctx.addGap({{qx0, lipY + 0.35f, qzLip - 2.5f}, {qx1, lipY + 11.0f, qzBack + 0.5f}, "PIER QUARTER LAUNCH", 1000});
        }

        // District 5 Floodlights #2 & #3: (-14, 7.5, 116) & (-6, 7.5, 142)
        world_props::addFloodlightTower(B, W, spatialCell(-26.5f, 116.0f),
                                        {-26.5f, py, 116.0f}, 0.0f, 7.6f, false);
        ctx.addFloodlight({-14.0f, 7.5f, 116.0f});

        world_props::addFloodlightTower(B, W, spatialCell(10.3f, 141.5f),
                                        {10.3f, py, 141.5f}, PI, 7.6f, false);
        ctx.addFloodlight({-6.0f, 7.5f, 142.0f});
    }

    // ------------------------------------------------------------------------
    // 5D. BEACH AMPHITHEATER (X[28, 72], Z[94, 110]), SANDY BEACH & LIFEGUARD TOWER (+92, +118)
    // ------------------------------------------------------------------------
    {
        // 1) Curved Stepped Concrete Beach Amphitheater centered at (50, 0, 109.5) facing South over Bay!
        const Vec3 ampC(50.0f, 0.0f, 109.5f);
        const int ampCell = spatialCell(ampC.x, 102.0f);
        auto& marble = B.get(ampCell, MAT_MARBLE_PLAZA, false, LOD_MACRO);
        auto& conc   = B.get(ampCell, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
        auto& chrom  = B.get(ampCell, MAT_METAL_CHROME, true, LOD_OBSTACLE);

        // Semicircular travertine stage apron floor (R = 8.4m, y = 0.012m)
        marble.setColor({0.98f, 0.96f, 0.91f}, 1.0f);
        marble.setUVScale(0.24f);
        const int stageSegs = 12;
        const float thStart = PI + 0.14f;
        const float thEnd   = TAU - 0.14f;
        unsigned scIdx = marble.vert({ampC.x, 0.012f, ampC.z}, {0, 1, 0}, ampC.x * 0.24f, -ampC.z * 0.24f, 1.0f);
        unsigned srBase = (unsigned)marble.v.size();
        for (int i = 0; i <= stageSegs; i++) {
            float th = lerpf(thStart, thEnd, i / (float)stageSegs);
            Vec3 p(ampC.x + std::cos(th) * 8.6f, 0.012f, ampC.z + std::sin(th) * 8.6f);
            marble.vert(p, {0, 1, 0}, p.x * 0.24f, -p.z * 0.24f, 0.95f);
        }
        for (int i = 0; i < stageSegs; i++) {
            marble.triFacing(scIdx, srBase + i, srBase + i + 1, {0, 1, 0});
        }

        // Stage center low coping manual pad
        ctx.addCopingLedge(46.5f, 104.8f, 53.5f, 107.4f, 0.012f, 0.36f,
                           MAT_MARBLE_PLAZA, true, EDGE_LEDGE, LOD_OBSTACLE);

        // 3 Curved Stepped Concrete Ledge Tiers (y = 0.45m, 0.90m, 1.35m), each 4 chained segments!
        const int tierSegs = 4;
        const float tierInR[3]  = {  8.5f, 10.8f, 13.1f };
        const float tierOutR[3] = { 10.8f, 13.1f, 15.4f };
        const float tierH[3]    = { 0.45f, 0.90f, 1.35f };
        conc.setColor({0.96f, 0.95f, 0.91f}, 1.0f);
        conc.setUVScale(0.38f);
        chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);

        for (int t = 0; t < 3; t++) {
            float rIn = tierInR[t], rOut = tierOutR[t], h = tierH[t];
            std::vector<Vec3> lipPts;
            lipPts.reserve(tierSegs + 1);
            for (int i = 0; i <= tierSegs; i++) {
                float th = lerpf(thStart, thEnd, i / (float)tierSegs);
                lipPts.push_back({ampC.x + std::cos(th) * rIn, h + 0.015f, ampC.z + std::sin(th) * rIn});
            }
            for (int i = 0; i < tierSegs; i++) {
                float th0 = lerpf(thStart, thEnd, i / (float)tierSegs);
                float th1 = lerpf(thStart, thEnd, (i + 1) / (float)tierSegs);
                Vec2 p0(ampC.x + std::cos(th0) * rIn,  ampC.z + std::sin(th0) * rIn);
                Vec2 p1(ampC.x + std::cos(th1) * rIn,  ampC.z + std::sin(th1) * rIn);
                Vec2 p2(ampC.x + std::cos(th1) * rOut, ampC.z + std::sin(th1) * rOut);
                Vec2 p3(ampC.x + std::cos(th0) * rOut, ampC.z + std::sin(th0) * rOut);
                conc.prism({p0, p1, p2, p3}, 0.0f, h, false);

                // Brushed chrome coping rod along the inner skateable rim of each tier
                chrom.cylinder(lipPts[i], lipPts[i + 1], 0.022f, 8, true);

                // Clean inset solid box for each curved segment so skaters ride on top of every tier!
                float thM = 0.5f * (th0 + th1);
                float rM  = 0.5f * (rIn + rOut);
                float cx = ampC.x + std::cos(thM) * rM;
                float cz = ampC.z + std::sin(thM) * rM;
                float segHalf = 0.45f * (p1 - p0).len();
                float radHalf = 0.46f * (rOut - rIn);
                float ca = std::fabs(std::cos(thM)), sa = std::fabs(std::sin(thM));
                float hx = radHalf * ca + segHalf * sa;
                float hz = radHalf * sa + segHalf * ca;
                ctx.addSolid({{cx - hx, 0.0f, cz - hz}, {cx + hx, h, cz + hz}, SURF_CONCRETE});
            }
            ctx.addEdgeChain(lipPts, {0, 1, 0}, EDGE_LEDGE, false);
        }

        // Flanking West & East Concrete Roll-Up Entry Banks onto Amphitheater Top Tier + East Side QP
        conc.bank({28.5f, 0.0f, 105.0f}, { 1.0f, 0.0f, 0.0f}, 5.5f, 6.4f, 1.35f, true, true);
        ctx.addHF(28.5f, 102.25f, 34.9f, 107.75f, HF_LINEAR_X, 0.0f, 1.35f, 0.0f, SURF_CONCRETE, false);

        conc.bank({71.5f, 0.0f, 105.0f}, {-1.0f, 0.0f, 0.0f}, 5.5f, 6.4f, 1.35f, true, true);
        ctx.addHF(65.1f, 102.25f, 71.5f, 107.75f, HF_LINEAR_X, 1.35f, 0.0f, 0.0f, SURF_CONCRETE, false);

        // East Amphitheater Quarterpipe (X[66.2, 71.5], Z[94.5, 100.5], H = 1.65m, rising toward +X)
        conc.quarterPipe({66.2f, 0.0f, 97.5f}, {1.0f, 0.0f, 0.0f}, 6.0f, 3.0f, 1.65f, 14, 0.94f, 1.6f, true, true);
        ctx.addHF(66.2f, 94.5f, 69.2f, 100.5f, HF_QP_POS_X, 0.0f, 1.65f, 0.94f, SURF_CONCRETE, true);
        ctx.addSolid({{69.2f, 0.0f, 94.5f}, {70.8f, 1.65f, 100.5f}, SURF_CONCRETE});
        chrom.cylinder({69.2f, 1.68f, 94.5f}, {69.2f, 1.68f, 100.5f}, 0.044f, 10, true);
        ctx.addEdge({{69.2f, 1.69f, 94.5f}, {69.2f, 1.69f, 100.5f}, {-0.38f, 0.92f, 0.0f}, EDGE_COPING, -1, -1});

        // District 5 Floodlight #4: (54, 9.5, 102) — coastal amphitheater tower on NE rim
        world_props::addFloodlightTower(B, W, spatialCell(68.2f, 93.8f),
                                        {68.2f, 0.0f, 93.8f}, 2.35f, 10.2f, false);
        ctx.addFloodlight({54.0f, 9.5f, 102.0f});

        // 2) Sandy California Beach (X[26, 156], Z[115.35, 144]) & Lifeguard Tower (+92, +118)!
        //    Matches addSeawallPromenade's exact open beach cutout X[+26, +156] flush at Z=115.35!
        //    Gently slopes from upper dry sand (+0.06m -> +0.03m at Z=122) into Pacific surf (-0.65m at Z=132.5 -> -1.45m seabed).
        auto emitBeachSection = [&](float x0, float x1) {
            int cell = spatialCell(0.5f * (x0 + x1), 124.0f);
            auto& sand = B.get(cell, MAT_SAND_BEACH, false, LOD_MACRO);
            sand.setColor({1.0f, 0.98f, 0.93f}, 1.0f);
            const float uvS = 0.09f;
            const float zs[5] = { 115.35f, 118.8f, 122.2f, 132.5f, 144.0f };
            const float ys[5] = {   0.06f,  0.045f,  0.03f, -0.65f, -1.45f };
            const int nx = std::max(4, (int)std::round((x1 - x0) / 8.0f));
            unsigned base = (unsigned)sand.v.size();
            for (int j = 0; j < 5; j++) {
                float dz = (j == 0) ? (zs[1] - zs[0]) : (j == 4 ? (zs[4] - zs[3]) : (zs[j + 1] - zs[j - 1]));
                float dy = (j == 0) ? (ys[1] - ys[0]) : (j == 4 ? (ys[4] - ys[3]) : (ys[j + 1] - ys[j - 1]));
                Vec3 n = Vec3(0.0f, 1.0f, -(dy / std::max(dz, 0.1f))).normalized();
                float ao = (j >= 3) ? 0.84f : 1.0f;
                for (int i = 0; i <= nx; i++) {
                    float x = lerpf(x0, x1, i / (float)nx);
                    float dune = (j == 1 || j == 2) ? (0.03f * std::sin(x * 0.09f)) : 0.0f;
                    sand.vert({x, ys[j] + dune, zs[j]}, n, x * uvS, zs[j] * uvS, ao);
                }
            }
            for (int j = 0; j < 4; j++) {
                for (int i = 0; i < nx; i++) {
                    unsigned a0 = base + j * (nx + 1) + i;
                    unsigned a1 = a0 + 1;
                    unsigned b0 = a0 + (nx + 1);
                    unsigned b1 = b0 + 1;
                    sand.triFacing(a0, b0, b1, {0, 1, 0});
                    sand.triFacing(a0, b1, a1, {0, 1, 0});
                }
            }
        };
        // Split beach cleanly at X = 95 across Cell 14 ([26, 95]) & Cell 15 ([95, 156])
        emitBeachSection(26.0f, 95.0f);
        emitBeachSection(95.0f, 156.0f);

        // Both ends run out into the water instead of stopping like a cut cake
        for (float side : {-1.0f, 1.0f}) {
            const float xEnd = side < 0.0f ? 26.0f : 156.0f;
            MeshBuilder& sand = B.get(spatialCell(xEnd, 124.0f), MAT_SAND_BEACH, false, LOD_MACRO);
            sand.setColor({1.0f, 0.98f, 0.93f}, 1.0f);
            const float zs[5] = { 115.35f, 118.8f, 122.2f, 132.5f, 144.0f }, ys[5] = { 0.06f, 0.045f, 0.03f, -0.65f, -1.45f };
            const int n = 6;
            const unsigned base = (unsigned)sand.v.size();
            for (int j = 0; j < 5; j++) for (int i = 0; i <= n; i++) {
                const float t = (float)i / n, dune = (j == 1 || j == 2) ? 0.03f * std::sin(xEnd * 0.09f) * (1.0f - t) : 0.0f;
                const float x = xEnd + side * (9.0f - 0.9f * j) * t, y = lerpf(ys[j] + dune, -1.7f, t * t * (1.6f - 0.6f * t));
                const Vec3 nrm = Vec3(side * (0.05f + 0.34f * t), 1.0f, j >= 2 ? 0.06f : 0.0f).normalized();
                sand.vert({x, y, zs[j]}, nrm, x * 0.09f, zs[j] * 0.09f, 1.0f);
            }
            for (int j = 0; j < 4; j++) for (int i = 0; i < n; i++) {
                const unsigned a0 = base + j * (n + 1) + i, a1 = a0 + 1, b0 = a0 + (n + 1), b1 = b0 + 1;
                sand.triFacing(a0, b0, b1, {0, 1, 0});
                sand.triFacing(a0, b1, a1, {0, 1, 0});
            }
            // To walk on, down to the waterline
            const float w = 5.4f;
            if (side < 0.0f) ctx.addHF(xEnd - w, 115.95f, xEnd, 122.2f, HF_LINEAR_X, -0.72f, 0.04f, 0.0f, SURF_GRASS, false);
            else ctx.addHF(xEnd, 115.95f, xEnd + w, 122.2f, HF_LINEAR_X, 0.04f, -0.72f, 0.0f, SURF_GRASS, false);
        }

        // Rideable sandy beach heightfields (dry upper beach + gentle surf slope into Pacific)
        ctx.addHF(26.0f, 115.35f, 156.0f, 122.2f, HF_LINEAR_Z, 0.06f,  0.03f, 0.0f, SURF_GRASS, false);
        ctx.addHF(26.0f, 122.2f,  156.0f, 130.5f, HF_LINEAR_Z, 0.03f, -0.52f, 0.0f, SURF_GRASS, false);
        ctx.addHF(26.0f, 130.5f,  156.0f, 134.0f, HF_LINEAR_Z, -0.52f, -0.745f, 0.0f, SURF_GRASS, false);

        // Low concrete coastal curb bordering East beach promenade (Z = 104.2..104.8), leaving wide openings
        auto addBeachCurb = [&](float x0, float x1) {
            int cell = spatialCell(0.5f * (x0 + x1), 104.5f);
            auto& wall = B.get(cell, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);
            wall.setColor({0.90f, 0.89f, 0.85f}, 1.0f);
            wall.setUVScale(0.40f);
            wall.bevelBoxMinMax({x0, 0.0f, 104.2f}, {x1, 0.30f, 104.8f}, 0.025f, false, 0.78f);
            ctx.addSolid({{x0, 0.0f, 104.2f}, {x1, 0.30f, 104.8f}, SURF_CONCRETE});
        };
        addBeachCurb(76.0f, 88.0f);
        addBeachCurb(104.0f, 154.0f);

        // Weathered wooden beach duckboard walkway (Nano Banana MAT_PIER_WOOD, X[94.2, 99.6])
        // Bridges smoothly over seawall promenade deck (y=0.08 -> 0.11m) onto golden dry sand!
        {
            int cell = spatialCell(96.9f, 111.0f);
            auto& pier  = B.get(cell, MAT_PIER_WOOD, true, LOD_OBSTACLE);
            auto& chrom = B.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            pier.setColor({0.98f, 0.96f, 0.92f}, 1.0f);
            pier.setUVScale(0.45f);
            pier.bevelBoxMinMax({94.2f, 0.0f, 104.5f}, {99.6f, 0.11f, 116.8f}, 0.015f, false, 0.86f);
            ctx.addSolid({{94.2f, 0.0f, 104.5f}, {99.6f, 0.11f, 116.8f}, SURF_WOOD});
            // Smooth roll-on/off aprons at both ends of duckboard
            pier.bank({96.9f, 0.0f, 103.6f}, {0.0f, 0.0f,  1.0f}, 5.4f, 0.9f, 0.11f, true, false);
            pier.bank({96.9f, 0.04f, 117.7f}, {0.0f, 0.0f, -1.0f}, 5.4f, 0.9f, 0.07f, true, false);
            ctx.addHF(94.2f, 103.6f, 99.6f, 104.5f, HF_LINEAR_Z, 0.0f,  0.11f, 0.0f, SURF_WOOD, false);
            ctx.addHF(94.2f, 116.8f, 99.6f, 117.7f, HF_LINEAR_Z, 0.11f, 0.04f, 0.0f, SURF_WOOD, false);

            // Grindable beach walkway rail leading toward Lifeguard Tower
            chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            chrom.tubeRail({99.2f, 0.59f, 105.2f}, {99.2f, 0.59f, 116.2f}, 0.042f, 0.11f, 0.11f, 2, 10, true, true);
            ctx.addEdge({{99.2f, 0.60f, 105.2f}, {99.2f, 0.60f, 116.2f}, {0, 1, 0}, EDGE_RAIL, -1, -1});
        }

        // Iconic California Lifeguard Tower at (+92, +118) facing South (+Z) over the Pacific!
        world_props::addLifeguardTower(B, W, spatialCell(92.0f, 118.0f), {92.0f, 0.045f, 118.0f}, PI * 0.5f);
        // Make the Lifeguard Tower's north wooden entry ramp skateable right onto the 2.45m observation deck!
        ctx.addHF(91.3f, 112.3f, 92.7f, 115.9f, HF_LINEAR_Z, 0.045f, 2.495f, 0.0f, SURF_WOOD, true);

        // Waxed red beach boardwalk curb + Beachfront Mini-Quarterpipe along Z = 94..99
        {
            int cCurb = spatialCell(95.0f, 94.5f);
            auto& rCurb = B.get(cCurb, MAT_CURB_RED, true, LOD_OBSTACLE);
            rCurb.setColor({1.0f, 0.98f, 0.96f}, 1.0f);
            rCurb.setUVScale(0.65f);
            rCurb.bevelBoxMinMax({78.0f, 0.0f, 94.2f}, {112.0f, 0.24f, 94.85f}, 0.025f, false, 0.74f);
            ctx.addSolid({{78.0f, 0.0f, 94.2f}, {112.0f, 0.24f, 94.85f}, SURF_CONCRETE});
            ctx.addEdge({{78.0f, 0.25f, 94.2f}, {112.0f, 0.25f, 94.2f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
            ctx.addEdge({{78.0f, 0.25f, 94.85f}, {112.0f, 0.25f, 94.85f}, {0, 1, 0}, EDGE_LEDGE, -1, -1});

            const float qx0 = 122.0f, qx1 = 138.0f, qcx = 130.0f;
            int cell = spatialCell(qcx, 97.0f);
            auto& cqp = B.get(cell, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
            auto& chp = B.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            cqp.setColor({0.96f, 0.95f, 0.92f}, 1.0f);
            cqp.setUVScale(0.36f);
            // Faces South (+Z approach -> rises toward -Z north back)
            cqp.quarterPipe({qcx, 0.0f, 99.0f}, {0.0f, 0.0f, -1.0f}, qx1 - qx0, 2.8f, 1.65f, 16, 0.95f, 1.4f, true, true);
            ctx.addHF(qx0, 96.2f, qx1, 99.0f, HF_QP_NEG_Z, 0.0f, 1.65f, 0.95f, SURF_CONCRETE, true);
            ctx.addSolid({{qx0, 0.0f, 94.8f}, {qx1, 1.65f, 96.2f}, SURF_CONCRETE});
            chp.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            chp.cylinder({qx0, 1.68f, 96.2f}, {qx1, 1.68f, 96.2f}, 0.044f, 10, true);
            ctx.addEdge({{qx0, 1.69f, 96.2f}, {qx1, 1.69f, 96.2f}, {0.0f, 0.92f, 0.39f}, EDGE_COPING, -1, -1});

            // Beach promenade skate benches
            world_props::addSkateBench(B, W, spatialCell(108.0f, 101.2f), {108.0f, 0.0f, 101.2f}, 0.0f, 2.6f, true);
            world_props::addSkateBench(B, W, spatialCell(148.0f, 101.2f), {148.0f, 0.0f, 101.2f}, 0.0f, 2.6f, true);

            // V3 Beach Amphitheater & East Beach Boardwalk Props (all clear of AI Path 6 Z[108.5,111.0]!)
            // Colorful Café Patio Umbrellas flanking the Beach Amphitheater terraces
            world_props::addCafeUmbrella(ctx, {24.8f, 0.0f,  98.8f},  0.25f, {0.95f, 0.36f, 0.24f});
            world_props::addCafeUmbrella(ctx, {25.2f, 0.0f, 105.0f}, -0.35f, {0.16f, 0.66f, 0.80f});
            world_props::addCafeUmbrella(ctx, {74.4f, 0.0f,  97.2f},  0.40f, {0.96f, 0.72f, 0.20f});
            world_props::addCafeUmbrella(ctx, {74.4f, 0.0f, 101.6f}, -0.20f, {0.20f, 0.72f, 0.60f});

            // Grindable chrome bike racks, street bins, utility box & beach promenade pole jam!
            world_props::addBikeRack(ctx, { 42.0f, 0.0f, 94.6f}, 0.0f);
            world_props::addBikeRack(ctx, { 58.0f, 0.0f, 94.6f}, 0.0f);
            world_props::addBikeRack(ctx, {103.5f, 0.0f, 97.6f}, 0.0f);
            world_props::addTrashBin(ctx, { 34.5f, 0.0f, 95.4f}, 0.0f);
            world_props::addTrashBin(ctx, { 65.5f, 0.0f, 95.4f}, 0.0f);
            world_props::addTrashBin(ctx, {101.5f, 0.0f, 102.5f}, 0.0f);
            world_props::addElectricalBox(ctx, {116.5f, 0.0f, 95.6f}, 0.0f);
            world_props::addPoleJam(ctx, {86.5f, 0.0f, 98.2f}, 0.05f, 1.04f);

            // Parked coastal surf cruisers along East Beach promenade bays (south of Oceanview Blvd!)
            world_props::addParkedCar(ctx, {154.0f, 0.0f, 95.6f}, 0.0f, {0.18f, 0.48f, 0.84f}); // Pacific blue
            world_props::addParkedCar(ctx, {161.5f, 0.0f, 95.6f}, PI,   {0.94f, 0.44f, 0.16f}); // sunset orange

            // East Beach Boardwalk Surf & Coffee Storefront Pavilion w/ Striped Awning (faces West onto Beach Plaza!)
            world_props::addStorefrontBlock(ctx, {179.0f, 0.0f, 100.0f}, PI * 0.5f, 10.4f, 5.6f, 5.4f);
        }

        // California Beach Atmosphere: Umbrellas & Volleyball Net cleanly on dry golden sand (Z = 118..121)!
        addBeachUmbrella(B, { 38.0f, 0.04f, 119.5f}, {0.92f, 0.28f, 0.22f},  0.3f);
        addBeachUmbrella(B, { 64.0f, 0.04f, 118.8f}, {0.18f, 0.62f, 0.82f}, -0.4f);
        addBeachUmbrella(B, { 79.0f, 0.04f, 120.2f}, {0.96f, 0.72f, 0.18f},  0.6f);
        addBeachUmbrella(B, {106.5f, 0.04f, 119.2f}, {0.22f, 0.72f, 0.62f}, -0.2f);
        addBeachUmbrella(B, {116.5f, 0.04f, 120.4f}, {0.94f, 0.36f, 0.28f},  0.5f);
        addBeachUmbrella(B, {146.5f, 0.04f, 119.4f}, {0.18f, 0.54f, 0.86f}, -0.3f);

        // Beach Volleyball Court Net on dry sand at X[126.5, 136.5], Z = 119.2
        {
            int cell = spatialCell(131.5f, 119.2f);
            auto& wood = B.get(cell, MAT_WOOD_SLAT, true, LOD_DETAIL);
            auto& net  = B.get(cell, MAT_CHAINLINK, false, LOD_DETAIL);
            wood.setColor({0.84f, 0.76f, 0.62f}, 1.0f);
            wood.cylinder({127.0f, 0.0f, 119.2f}, {127.0f, 2.45f, 119.2f}, 0.06f, 8, true);
            wood.cylinder({136.0f, 0.0f, 119.2f}, {136.0f, 2.45f, 119.2f}, 0.06f, 8, true);
            net.setColor({0.96f, 0.96f, 0.94f}, 1.0f);
            net.setUVScale(1.4f);
            net.quad({127.05f, 1.42f, 119.2f}, {135.95f, 1.42f, 119.2f},
                     {135.95f, 2.38f, 119.2f}, {127.05f, 2.38f, 119.2f}, {0, 0, 1}, 8.9f, 0.96f);
        }

        // Marina East Beach leaning coastal palms framing the upper beach promenade
        unsigned bSeed = 5432;
        for (float px : { 82.0f, 148.0f, 164.0f, 178.0f }) {
            world_props::addPalmTree(B, spatialCell(px, 106.5f), {px, 0.0f, 106.5f},
                                     9.2f + randf(bSeed) * 2.8f, 1.4f + randf(bSeed) * 0.5f, 1.35f, bSeed);
        }
    }
}

// ============================================================================
// DISTRICT 6: OBSERVATORY HILL DOWNHILL BOMB "HILL BOMB" (X[-186,-100], Z[-146,+74])
// ============================================================================
void buildDistrict6ObservatoryHill(WorldBuildContext& ctx) {
    using namespace WorldLayout;
    ParkBatcher& B = ctx.batcher;
    World& W = ctx.world;

    // ------------------------------------------------------------------------
    // 6A. +24.0m OBSERVATORY OVERLOOK SUMMIT PLAZA (X[-178,-146], Z[-136,-104])
    // ------------------------------------------------------------------------
    const float sumX0 = -178.0f, sumX1 = -146.0f;
    const float sumZ0 = -136.0f, sumZ1 = -104.0f;
    const float sumY  = 24.0f;
    const int sumCell = spatialCell(-162.0f, -120.0f); // Cell 0

    {
        auto& marble = B.get(sumCell, MAT_MARBLE_PLAZA, true, LOD_MACRO);
        auto& wall   = B.get(sumCell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
        auto& cliff  = B.get(sumCell, MAT_CLIFF_ROCK, false, LOD_MACRO);

        // Scenic paved travertine hilltop plaza deck (32m x 32m at y = +24.0m)
        // Warp #6 lands at (-162, 24.0, -118), yaw = +0.78 facing SE toward roll-in arch!
        marble.setColor({0.98f, 0.96f, 0.92f}, 1.0f);
        marble.setUVScale(0.22f);
        marble.bevelBoxMinMax({sumX0, sumY - 0.65f, sumZ0}, {sumX1, sumY, sumZ1}, 0.06f, false, 0.85f);
        ctx.addSolid({{sumX0, 0.0f, sumZ0}, {sumX1, sumY, sumZ1}, SURF_CONCRETE});

        // Stepped coastal hillside concrete retaining terraces supporting the +24m summit
        wall.setColor({0.88f, 0.86f, 0.82f}, 1.0f);
        wall.setUVScale(0.18f);
        wall.bevelBoxMinMax({sumX0 - 0.6f, 16.0f, sumZ0 - 0.6f}, {sumX1 + 0.6f, sumY - 0.60f, sumZ1 + 0.6f}, 0.12f, false, 0.78f);
        wall.bevelBoxMinMax({sumX0 - 2.2f,  8.0f, sumZ0 - 2.2f}, {sumX1 + 2.2f, 16.05f,       sumZ1 + 2.2f}, 0.18f, false, 0.74f);
        wall.bevelBoxMinMax({sumX0 - 4.2f,  0.0f, sumZ0 - 4.2f}, {sumX1 + 4.2f,  8.05f,       sumZ1 + 4.2f}, 0.22f, false, 0.70f);

        // Dramatic stratified California sandstone cliff bluffs sloping from summit terrace down to y = 0
        // (horizontal sandstone strata along U, stacked vertically along V; SE roll-in quadrant 100% clear!)
        cliff.setColor({0.98f, 0.94f, 0.88f}, 1.0f);
        cliff.setUVScale(0.065f);
        // West cliff bluff slope (X[-186, -178])
        cliff.quad({-186.0f, 0.0f, -144.0f}, {-186.0f, 0.0f, -96.0f},
                   {sumX0, sumY - 1.2f, sumZ1}, {sumX0, sumY - 1.2f, sumZ0},
                   {-0.85f, 0.52f, 0.0f}, 48.0f, 26.0f, 0.72f, 0.72f, 0.96f, 0.96f);
        // North cliff bluff slope (Z[-146, -136])
        cliff.quad({-186.0f, 0.0f, -146.0f}, {-138.0f, 0.0f, -146.0f},
                   {sumX1, sumY - 1.2f, sumZ0}, {sumX0, sumY - 1.2f, sumZ0},
                   {0.0f, 0.45f, -0.89f}, 48.0f, 26.0f, 0.72f, 0.72f, 0.96f, 0.96f);
        // East overlook cliff bluff slope (north of highway chute, Z[-136, -114])
        cliff.quad({-136.0f, 0.0f, -144.0f}, {-136.0f, 0.0f, -116.0f},
                   {sumX1, sumY - 1.2f, -116.0f}, {sumX1, sumY - 1.2f, sumZ0},
                   {0.85f, 0.52f, 0.0f}, 28.0f, 26.0f, 0.72f, 0.72f, 0.96f, 0.96f);
        // South cliff bluff slope (west of highway chute, X[-178, -158])
        cliff.quad({-184.0f, 0.0f, -94.0f}, {-160.0f, 0.0f, -94.0f},
                   {-158.0f, sumY - 1.2f, sumZ1}, {sumX0, sumY - 1.2f, sumZ1},
                   {0.0f, 0.45f, 0.89f}, 24.0f, 26.0f, 0.72f, 0.72f, 0.96f, 0.96f);

        // ---- Classic White/Stone Domed Coastal Observatory Pavilion (-169, 24.0, -128) ----
        // Positioned in NW quadrant so Warp #6 (-162, 24, -118) & SE roll-in chute stay wide open!
        const Vec3 obsC(-169.0f, sumY, -128.0f);
        auto& stone = B.get(sumCell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
        auto& domeM = B.get(sumCell, MAT_MARBLE_PLAZA, true, LOD_MACRO);
        auto& glass = B.get(sumCell, MAT_GLASS, false, LOD_OBSTACLE);
        auto& steel = B.get(sumCell, MAT_METAL_STEEL, true, LOD_OBSTACLE);
        auto& chrom = B.get(sumCell, MAT_METAL_CHROME, true, LOD_OBSTACLE);

        // Tiered circular travertine plinth (skateable step rim!)
        domeM.setColor({0.96f, 0.94f, 0.89f}, 1.0f);
        domeM.setUVScale(0.35f);
        domeM.cylinder(obsC, obsC + Vec3(0.0f, 0.44f, 0.0f), 7.2f, 20, true);

        // Main classical white-stone rotunda drum (r = 5.9m, y = 24.44 .. 29.8m)
        stone.setColor({0.96f, 0.95f, 0.91f}, 1.0f);
        stone.setUVScale(0.28f);
        stone.cylinder(obsC + Vec3(0.0f, 0.44f, 0.0f), obsC + Vec3(0.0f, 5.80f, 0.0f), 5.85f, 20, true);

        // 12 fluted classical pilasters around the rotunda + recessed arched clerestory windows
        for (int k = 0; k < 12; k++) {
            float a = (k / 12.0f) * TAU;
            Vec3 rDir(std::cos(a), 0.0f, std::sin(a));
            Vec3 tDir(-rDir.z, 0.0f, rDir.x);
            stone.orientedBox(obsC + rDir * 5.88f + Vec3(0.0f, 3.12f, 0.0f),
                              rDir, {0, 1, 0}, tDir, {0.22f, 2.68f, 0.24f}, false, 0.84f);

            // Tall Art-Deco dark reflective window pane between pilasters
            float wa = a + TAU / 24.0f;
            Vec3 wDir(std::cos(wa), 0.0f, std::sin(wa));
            Vec3 wtDir(-wDir.z, 0.0f, wDir.x);
            glass.setColor({0.42f, 0.58f, 0.72f}, 1.0f);
            glass.orientedBox(obsC + wDir * 5.82f + Vec3(0.0f, 3.35f, 0.0f),
                              wDir, {0, 1, 0}, wtDir, {0.06f, 1.35f, 0.52f}, false, 0.92f);
        }

        // Classical overhanging entablature cornice ring (y = 5.75 .. 6.45m)
        domeM.setColor({0.98f, 0.96f, 0.92f}, 1.0f);
        domeM.cylinderTaper(obsC + Vec3(0.0f, 5.75f, 0.0f), obsC + Vec3(0.0f, 6.42f, 0.0f), 6.28f, 6.18f, 24, true, true);

        // Iconic Hemispherical Ribbed White/Ivory Observatory Dome (lathe profile!)
        std::vector<Vec2> domeProf;
        const int domeRings = 10;
        for (int j = 0; j <= domeRings; j++) {
            float ph = (j / (float)domeRings) * (PI * 0.5f);
            float r  = std::max(0.08f, 5.75f * std::cos(ph));
            float h  = 6.40f + 5.55f * std::sin(ph);
            domeProf.push_back({r, h});
        }
        domeM.setColor({0.99f, 0.98f, 0.95f}, 1.0f);
        domeM.setUVScale(0.22f);
        domeM.lathe(obsC, {0, 1, 0}, domeProf, 24, false, true);

        // Metallic Telescope Dome Shutter Slit arching SE toward Varnhaven & Pacific!
        steel.setColor({0.34f, 0.39f, 0.45f}, 1.0f);
        Vec3 seDir = fwdFromYaw(0.78f);
        Vec3 seRgt = rightFromYaw(0.78f);
        for (int s = 0; s < 6; s++) {
            float ph = lerpf(0.08f, 1.38f, s / 5.0f);
            Vec3 p = obsC + seDir * (5.84f * std::cos(ph)) + Vec3(0.0f, 6.40f + 5.62f * std::sin(ph), 0.0f);
            Vec3 upS = (seDir * std::cos(ph) + Vec3(0.0f, std::sin(ph), 0.0f)).normalized();
            Vec3 fwdS = seRgt.cross(upS).normalized();
            steel.orientedBox(p, fwdS, upS, seRgt, {0.58f, 0.14f, 0.72f}, false, 0.90f);
        }
        // Brass/chrome Observatory Finial Weathervane Spire
        chrom.setColor({0.95f, 0.88f, 0.68f}, 1.0f);
        chrom.cylinderTaper(obsC + Vec3(0.0f, 11.9f, 0.0f), obsC + Vec3(0.0f, 14.3f, 0.0f), 0.16f, 0.03f, 8, false, true);
        chrom.sphere(obsC + Vec3(0.0f, 12.6f, 0.0f), 0.32f, 10, 8);

        // Twin Classical Observatory Wings (West & North-East) + SE Entrance Portico
        stone.bevelBoxMinMax({obsC.x - 8.2f, sumY, obsC.z - 2.6f}, {obsC.x - 4.5f, sumY + 4.4f, obsC.z + 2.6f}, 0.08f, false, 0.78f);
        stone.bevelBoxMinMax({obsC.x - 2.6f, sumY, obsC.z - 7.6f}, {obsC.x + 2.6f, sumY + 4.4f, obsC.z - 4.5f}, 0.08f, false, 0.78f);
        // Solid collision bounding the Observatory Rotunda & Wings
        ctx.addSolid({{obsC.x - 7.6f, sumY, obsC.z - 7.4f}, {obsC.x + 6.0f, sumY + 12.0f, obsC.z + 6.0f}, SURF_CONCRETE});

        // ---- Summit Plaza Panoramic Vista Railings (grindable!) & Overlook Ledge ----
        // North rim (Z = -135.5) leaves an 8m scenic trailhead opening X[-159.0, -151.0] down toward Varnhaven Dam!
        ctx.addDeckRail({sumX0 + 0.4f, sumY, sumZ0 + 0.4f}, {-159.0f,      sumY, sumZ0 + 0.4f}, 1.02f, true, LOD_OBSTACLE);
        ctx.addDeckRail({-151.0f,      sumY, sumZ0 + 0.4f}, {sumX1 - 0.4f, sumY, sumZ0 + 0.4f}, 1.02f, true, LOD_OBSTACLE);
        ctx.addDeckRail({sumX0 + 0.4f, sumY, sumZ0 + 0.4f}, {sumX0 + 0.4f, sumY, sumZ1 - 0.4f}, 1.02f, true, LOD_OBSTACLE);
        ctx.addDeckRail({sumX1 - 0.4f, sumY, sumZ0 + 0.4f}, {sumX1 - 0.4f, sumY, -114.5f},      1.02f, true, LOD_OBSTACLE);
        ctx.addDeckRail({sumX0 + 0.4f, sumY, sumZ1 - 0.4f}, {-156.5f,      sumY, sumZ1 - 0.4f}, 1.02f, true, LOD_OBSTACLE);
        // Low safety curb solids along summit overlook edges (open across X[-159.0, -151.0] for North Dam Trail!)
        ctx.addSolid({{sumX0, sumY, sumZ0}, {-159.0f, sumY + 0.55f, sumZ0 + 0.5f}, SURF_CONCRETE});
        ctx.addSolid({{-151.0f, sumY, sumZ0}, {sumX1, sumY + 0.55f, sumZ0 + 0.5f}, SURF_CONCRETE});
        ctx.addSolid({{sumX0, sumY, sumZ0}, {sumX0 + 0.5f, sumY + 0.55f, sumZ1}, SURF_CONCRETE});
        ctx.addSolid({{sumX1 - 0.5f, sumY, sumZ0}, {sumX1, sumY + 0.55f, -114.5f}, SURF_CONCRETE});
        ctx.addSolid({{sumX0, sumY, sumZ1 - 0.5f}, {-156.5f, sumY + 0.55f, sumZ1}, SURF_CONCRETE});

        // Summit Plaza Waxed Marble Overlook Ledge (4 grind edges!) & Panoramic Benches (clear of North Trailhead!)
        ctx.addCopingLedge(-154.0f, -117.8f, -147.8f, -116.0f, sumY, sumY + 0.48f,
                           MAT_MARBLE_PLAZA, true, EDGE_LEDGE, LOD_OBSTACLE);
        world_props::addSkateBench(B, W, sumCell, {-150.5f, sumY, -124.0f}, PI * 0.5f, 2.8f, true);
        world_props::addSkateBench(B, W, sumCell, {-172.0f, sumY, -108.5f}, 0.0f,      2.8f, true);

        // Coastal hilltop cypress/deciduous trees framing Observatory Plaza
        world_props::addDeciduousTree(B, sumCell, {-175.0f, sumY, -133.5f}, 1.15f, 601);
        world_props::addDeciduousTree(B, sumCell, {-175.0f, sumY, -115.0f}, 1.05f, 602);
        world_props::addPalmTree(B, sumCell, {-149.0f, sumY, -134.0f}, 9.5f, 0.6f, 1.0f, 603);

        // V3 Observatory Summit Overlook Amenities (100% clear of Warp #6 (-162,24,-118) & SE roll-in chute!)
        world_props::addCafeUmbrella(ctx, {-173.5f, sumY, -111.5f},  0.40f, {0.18f, 0.60f, 0.78f}, sumCell);
        world_props::addCafeUmbrella(ctx, {-166.5f, sumY, -107.2f}, -0.35f, {0.94f, 0.48f, 0.22f}, sumCell);
        world_props::addBikeRack(ctx, {-148.2f, sumY, -120.0f}, PI * 0.5f, sumCell);
        world_props::addTrashBin(ctx, {-148.5f, sumY, -127.5f}, 0.0f, sumCell);
        world_props::addTrashBin(ctx, {-174.5f, sumY, -107.5f}, 0.0f, sumCell);

        // District 6 Floodlight #1: (-160, 31.5, -120) — Summit Plaza Observatory light tower
        world_props::addFloodlightTower(B, W, sumCell, {-157.5f, sumY, -126.5f}, 0.78f, 8.2f, false);
        ctx.addFloodlight({-160.0f, 31.5f, -120.0f});
    }

    // ------------------------------------------------------------------------
    // 6B. 245m CONTINUOUS BANKED S-CURVE ASPHALT DOWNHILL HIGHWAY ("HILL BOMB")
    //     +24.0m Summit Plaza -> 8-14 deg Superelevated Hairpins -> Flush Merge (-102, 0.0, +68)!
    // ------------------------------------------------------------------------
    std::vector<SplineRibbonNode> roadNodes;
    std::vector<Vec3> tangH;
    std::vector<Vec3> rightH;
    std::vector<float> cumS;
    float sDropStart = 0.0f, sDropEnd = 245.0f;

    {
        // Control centerline waypoints from Summit Plaza SE roll-in down through sweeping S-curves
        // to exact flush merge at (-102, 0.0, +68) -> (-102, 0.0, +76.0).
        // Uniform waypoint spacing guarantees smooth turn radius >= 15m everywhere (zero inner-edge folding!).
        const Vec2 ctrlXZ[] = {
            { -156.0f, -112.0f }, // 0: Inside Summit Plaza (aligned straight ahead of Warp #6!)
            { -147.5f, -103.5f }, // 1: Summit Roll-In Starting Arch (s = sDropStart, y = 24.00m)
            { -135.5f,  -91.5f }, // 2: Summit launch chute accelerating SE
            { -121.0f,  -78.0f }, // 3: Hairpin 1 entry (curving right)
            { -113.5f,  -59.0f }, // 4: Hairpin 1 apex (East Cliff Sweeper, ~13 deg banked!)
            { -122.0f,  -41.5f }, // 5: Hairpin 1 exit heading SW
            { -141.0f,  -29.0f }, // 6: Mid-course fast SW straight (Kicker #1)
            { -161.5f,  -16.5f }, // 7: Hairpin 2 entry (curving left)
            { -172.0f,    3.5f }, // 8: Hairpin 2 apex (West Canyon Hairpin, ~14 deg banked!)
            { -162.5f,   22.5f }, // 9: Hairpin 2 exit heading SE (Kicker #2: CANYON HAIRPIN LAUNCH)
            { -143.0f,   33.0f }, // 10: Lower S-curve sweeping SE
            { -121.0f,   40.5f }, // 11: Final bend entry (curving right toward South)
            { -105.0f,   53.5f }, // 12: Final straightaway (Kicker #3: HILL BOMB FINISHER GAP)
            { -102.0f,   68.0f }, // 13: Exact flush merge point (-102, 0.0, +68)!
            { -101.0f,   74.0f }  // 14: Flat 6m runout apron merging flush into Downtown & Waterfront
        };
        const int nCtrl = (int)(sizeof(ctrlXZ) / sizeof(ctrlXZ[0]));
        std::vector<SplineRibbonNode> ctrl;
        ctrl.reserve((size_t)nCtrl);
        for (int i = 0; i < nCtrl; i++) {
            SplineRibbonNode nd;
            nd.pos        = {ctrlXZ[i].x, 0.0f, ctrlXZ[i].y};
            nd.halfWidth  = 5.5f;  // 11.0m wide banked asphalt racing highway!
            nd.bankRad    = 0.0f;  // computed analytically from smoothed horizontal curvature below
            nd.wallWidth  = 0.0f;
            nd.wallHeight = 0.0f;
            nd.deckWidth  = 0.75f; // paved shoulder for W-beam guardrail posts
            ctrl.push_back(nd);
        }

        // Dense Catmull-Rom horizontal subdivision (6 sub-segments per span -> 85 smooth stations, ~3m spacing)
        const int subPerSpan = 6;
        roadNodes = sampleSplineRibbon(ctrl, subPerSpan);
        const int N = (int)roadNodes.size();

        // Compute horizontal arc length s[i], tangent tangH[i], and right vector rightH[i]
        cumS.assign(N, 0.0f);
        tangH.resize(N);
        rightH.resize(N);
        for (int i = 1; i < N; i++) {
            cumS[i] = cumS[i - 1] + std::hypot(roadNodes[i].pos.x - roadNodes[i - 1].pos.x,
                                               roadNodes[i].pos.z - roadNodes[i - 1].pos.z);
        }
        for (int i = 0; i < N; i++) {
            int i0 = std::max(0, i - 1);
            int i1 = std::min(N - 1, i + 1);
            float dx = roadNodes[i1].pos.x - roadNodes[i0].pos.x;
            float dz = roadNodes[i1].pos.z - roadNodes[i0].pos.z;
            float hl = std::max(1e-5f, std::hypot(dx, dz));
            tangH[i]  = {dx / hl, 0.0f, dz / hl};
            rightH[i] = {-tangH[i].z, 0.0f, tangH[i].x};
        }

        // Exact C1 strictly-monotonic elevation profile y(s):
        //   - Flat y = 24.000m on summit approach (0 .. ctrl[1])
        //   - C1 trapezoidal-slope descent (8% ease-in -> steady ~10.6% grade -> 10% ease-out)
        //   - Completely flush y = 0.012m -> 0.004m from ctrl[13] (-102, +68) to ctrl[14] (-102, +74.5)
        const int idxArch  = 1 * subPerSpan;        // ctrl[1]: (-147.5, -103.5)
        const int idxMerge = (nCtrl - 2) * subPerSpan; // ctrl[13]: (-102.0, +68.0)
        sDropStart = cumS[idxArch];
        sDropEnd   = cumS[idxMerge];
        const float dropSpan = std::max(1.0f, sDropEnd - sDropStart);
        const float e0 = 0.08f, e1 = 0.10f;
        const float G  = 1.0f / (1.0f - 0.5f * (e0 + e1));

        for (int i = 0; i < N; i++) {
            float s = cumS[i];
            float y = 0.0f;
            if (s <= sDropStart) {
                // Slightly raised by +0.012m over Summit Plaza deck to avoid coplanar z-fighting
                y = sumY + 0.012f;
            } else if (s >= sDropEnd) {
                float tOut = clampf((s - sDropEnd) / std::max(0.5f, cumS.back() - sDropEnd), 0.0f, 1.0f);
                y = lerpf(0.014f, 0.004f, tOut);
            } else {
                float u = clampf((s - sDropStart) / dropSpan, 0.0f, 1.0f);
                float F = 0.0f;
                if (u <= e0) {
                    F = G * 0.5f * u * u / e0;
                } else if (u < 1.0f - e1) {
                    F = G * (0.5f * e0 + (u - e0));
                } else {
                    float r = 1.0f - u;
                    F = 1.0f - G * 0.5f * r * r / e1;
                }
                y = lerpf(sumY + 0.012f, 0.014f, F);
            }
            roadNodes[i].pos.y = y;
        }

        // Compute exact inward superelevated banking directly from smoothed signed curvature!
        // Right turn (turnToRight > 0) -> outside is LEFT (-lat) -> bankRad < 0 (raises left edge!).
        // Left turn  (turnToRight < 0) -> outside is RIGHT (+lat) -> bankRad > 0 (raises right edge!).
        std::vector<float> rawKappa(N, 0.0f);
        for (int i = 1; i < N - 1; i++) {
            float ds = std::max(0.5f, 0.5f * (cumS[i + 1] - cumS[i - 1]));
            Vec3 df = tangH[i + 1] - tangH[i - 1];
            float turnToRight = (df.x * rightH[i].x + df.z * rightH[i].z) / (2.0f * ds);
            rawKappa[i] = turnToRight;
        }
        // Smooth curvature twice with a 5-tap kernel so bank transitions feel buttery smooth!
        std::vector<float> smoothK = rawKappa;
        for (int pass = 0; pass < 3; pass++) {
            std::vector<float> nextK(N, 0.0f);
            for (int i = 1; i < N - 1; i++) {
                float kM2 = smoothK[std::max(0, i - 2)];
                float kM1 = smoothK[i - 1];
                float k0  = smoothK[i];
                float kP1 = smoothK[i + 1];
                float kP2 = smoothK[std::min(N - 1, i + 2)];
                nextK[i] = 0.10f * kM2 + 0.22f * kM1 + 0.36f * k0 + 0.22f * kP1 + 0.10f * kP2;
            }
            smoothK.swap(nextK);
        }
        // Scale curvature into authentic 8 deg .. 14 deg (0.14 .. 0.244 rad) superelevation,
        // fading smoothly to exact 0.0 deg at Summit Plaza and Downtown/Waterfront merge!
        for (int i = 0; i < N; i++) {
            float u = clampf((cumS[i] - sDropStart) / dropSpan, 0.0f, 1.0f);
            float env = smoothstep(0.02f, 0.12f, u) * smoothstep(0.98f, 0.86f, u);
            // Typical hairpin curvature ~ 0.032..0.048 rad/m -> * 5.8 gives 10.6..14.0 deg!
            float targetBank = clampf(-smoothK[i] * 5.8f, -0.244f, 0.244f) * env;
            // Ensure bank never dips outer/inner edge below y = 0.01m near bottom merge
            float maxSafeBank = (roadNodes[i].pos.y > 1.8f)
                              ? 0.244f
                              : std::atan(std::max(0.0f, (roadNodes[i].pos.y - 0.02f) / 6.3f));
            roadNodes[i].bankRad = clampf(targetBank, -maxSafeBank, maxSafeBank);
        }

        // Register unified continuous physics SplineRibbon (alwaysOnRamp = true for 90-110 km/h speed-tuck!)
        SplineRibbon highway;
        highway.nodes = roadNodes;
        highway.surf = SURF_ASPHALT;
        highway.alwaysOnRamp = true;
        highway.isDitch = false;
        ctx.addRibbon(std::move(highway));

        // Register 10 Observatory Hill Hill Bomb RaceGates evenly spaced by arc-length along
        // the 246m S-curve highway from Summit Roll-In Arch (+24m) down to Finish (-102, 0.014, +68)!
        {
            constexpr int kGateCount = 10;
            for (int g = 0; g < kGateCount; g++) {
                float u = g / (float)(kGateCount - 1);
                float targetS = lerpf(sDropStart + 1.5f, sDropEnd, u);
                int seg = idxArch;
                while (seg + 1 < N - 1 && cumS[seg + 1] < targetS) seg++;
                float ds = std::max(1e-4f, cumS[seg + 1] - cumS[seg]);
                float t  = clampf((targetS - cumS[seg]) / ds, 0.0f, 1.0f);
                Vec3 gPos = roadNodes[seg].pos.lerp(roadNodes[seg + 1].pos, t);
                Vec3 gFwd = tangH[seg].lerp(tangH[seg + 1], t);
                gFwd.y = 0.0f;
                if (gFwd.len2() > 1e-6f) gFwd = gFwd.normalized();
                else gFwd = {0.0f, 0.0f, 1.0f};
                ctx.addRaceGate(gPos, gFwd, 6.2f);
            }
        }

        // Build seamless visual highway mesh & concrete retaining viaduct wall via splineRibbonMesh(),
        // then distribute cleanly across spatial cells 0, 4, 8 with 0.000m seam error!
        MeshBuilder tmpRoad, tmpRetain;
        tmpRoad.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        tmpRoad.setUVScale(0.11f);
        tmpRetain.setColor({0.84f, 0.83f, 0.79f}, 1.0f);
        tmpRetain.setUVScale(0.18f);
        tmpRoad.splineRibbonMesh(roadNodes, 4, true, 0.0f, 0.65f, &tmpRetain, false);
        distributeMeshByCell(tmpRoad,   B, MAT_ASPHALT,       true, LOD_MACRO);
        distributeMeshByCell(tmpRetain, B, MAT_ARCH_CONCRETE, true, LOD_MACRO);

        // Painted double-yellow highway centerline & crisp white shoulder stripes (LOD_DETAIL)
        auto evalRoadPt = [&](int i, float lat, float yLift) -> Vec3 {
            float yRel = 0.0f, dydL = 0.0f;
            bool onW = false;
            evalRibbonCrossSection(roadNodes[i], lat, yRel, dydL, onW);
            return roadNodes[i].pos + rightH[i] * lat + Vec3(0.0f, yRel + yLift, 0.0f);
        };
        for (int i = 0; i < N - 1; i++) {
            Vec3 mid = (roadNodes[i].pos + roadNodes[i + 1].pos) * 0.5f;
            int cell = spatialCell(mid.x, mid.z);
            auto& yel = B.get(cell, MAT_CURB_YELLOW, false, LOD_DETAIL);
            yel.setColor({0.98f, 0.86f, 0.24f}, 0.95f);
            yel.setUVScale(0.5f);
            // Twin double-yellow centerlines
            for (float cLat : {-0.14f, 0.14f}) {
                Vec3 a0 = evalRoadPt(i,     cLat - 0.055f, 0.018f);
                Vec3 a1 = evalRoadPt(i,     cLat + 0.055f, 0.018f);
                Vec3 b1 = evalRoadPt(i + 1, cLat + 0.055f, 0.018f);
                Vec3 b0 = evalRoadPt(i + 1, cLat - 0.055f, 0.018f);
                yel.quad(a0, a1, b1, b0, {0, 1, 0}, 0.11f, (b0 - a0).len());
            }
            // Crisp white outer fog-line stripes
            auto& wht = B.get(cell, MAT_MARBLE_PLAZA, false, LOD_DETAIL);
            wht.setColor({0.94f, 0.94f, 0.92f}, 0.92f);
            for (float eLat : {-5.25f, 5.25f}) {
                Vec3 a0 = evalRoadPt(i,     eLat - 0.06f, 0.018f);
                Vec3 a1 = evalRoadPt(i,     eLat + 0.06f, 0.018f);
                Vec3 b1 = evalRoadPt(i + 1, eLat + 0.06f, 0.018f);
                Vec3 b0 = evalRoadPt(i + 1, eLat - 0.06f, 0.018f);
                wht.quad(a0, a1, b1, b0, {0, 1, 0}, 0.12f, (b0 - a0).len());
            }
        }

        // ---- 6C. Continuous Grindable W-Beam Steel Highway Guardrails (~36 chained GrindEdges!) ----
        // Runs along both shoulders from roll-in arch (idxArch) down to final merge flare (N - 10)
        {
            const int gStart = idxArch;
            const int gEnd   = N - 9; // Opens wide near (-104, +60) for smooth merge into Downtown/Waterfront
            const float railLat = 5.85f;

            for (int side : {-1, 1}) {
                float sLat = side * railLat;
                std::vector<Vec3> grindPts;
                int stepEvery = 4; // ~12m per chained GrindEdge -> ~17 segments per side (~34 total)!

                for (int i = gStart; i < gEnd; i++) {
                    Vec3 p0 = evalRoadPt(i,     sLat, 0.0f);
                    Vec3 p1 = evalRoadPt(i + 1, sLat, 0.0f);
                    Vec3 mid = (p0 + p1) * 0.5f;
                    int cell = spatialCell(mid.x, mid.z);

                    auto& chrom = B.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);
                    auto& steel = B.get(cell, MAT_METAL_STEEL, true, LOD_OBSTACLE);
                    chrom.setColor({0.86f, 0.89f, 0.93f}, 1.0f);
                    chrom.setUVScale(0.8f);
                    steel.setColor({0.34f, 0.37f, 0.42f}, 1.0f);

                    // Corrugated W-beam double-rib steel guardrail profile (y = +0.44..0.78m) + concrete curb toe
                    Vec3 segDir = (p1 - p0);
                    float segLen = segDir.len();
                    if (segLen > 1e-4f) {
                        Vec3 fwdS = segDir / segLen;
                        Vec3 rgtS = Vec3(-fwdS.z, 0.0f, fwdS.x).normalized();
                        Vec3 upS  = rgtS.cross(fwdS).normalized();
                        if (upS.y < 0.0f) upS = -upS;
                        Vec3 beamC = mid + Vec3(0.0f, 0.62f, 0.0f);
                        // Main galvanized W-beam rail plate + top tubular grind lip
                        chrom.orientedBox(beamC, fwdS, upS, rgtS,
                                          {segLen * 0.51f, 0.16f, 0.055f}, true, 0.88f);
                        chrom.cylinder(p0 + Vec3(0.0f, 0.78f, 0.0f), p1 + Vec3(0.0f, 0.78f, 0.0f),
                                       0.036f, 8, false);

                        // Subtle concrete guardrail toe-curb & solid safety barrier on elevated cliff sections (y > 1.2m):
                        // Keeps 70-100 km/h downhill bombers safely on the banked S-curve while leaving the
                        // +0.80m W-beam top rail 100% grindable (0.80 >= 0.85 - STEP) and ollieable!
                        if (mid.y > 1.2f) {
                            auto& curb = B.get(cell, MAT_ARCH_CONCRETE, true, LOD_OBSTACLE);
                            curb.setColor({0.84f, 0.83f, 0.79f}, 1.0f);
                            curb.setUVScale(0.45f);
                            curb.orientedBox(mid + Vec3(0.0f, 0.13f, 0.0f), fwdS, upS, rgtS,
                                             {segLen * 0.51f, 0.14f, 0.12f}, false, 0.74f);

                            // Overlapping compact AABBs along outer guardrail shoulder (center at |lat|=6.22m,
                            // half-extent 0.34m -> inner corner >= 5.74m > 5.50m racing lane; zero diagonal gaps!)
                            Vec3 c0 = evalRoadPt(i,     side * 6.22f, 0.0f);
                            Vec3 c1 = evalRoadPt(i + 1, side * 6.22f, 0.0f);
                            int subCol = std::max(2, (int)std::ceil(segLen / 0.88f));
                            const float hXZ = 0.34f;
                            for (int k = 0; k < subCol; k++) {
                                float t = (k + 0.5f) / (float)subCol;
                                Vec3 cp = c0.lerp(c1, t);
                                if (cp.y > 1.2f) {
                                    ctx.addSolid({{cp.x - hXZ, cp.y - 0.35f, cp.z - hXZ},
                                                  {cp.x + hXZ, cp.y + 0.85f, cp.z + hXZ}, SURF_METAL});
                                }
                            }
                        }
                    }

                    // Dark steel I-beam support post every 2 stations (~6m)
                    if ((i - gStart) % 2 == 0) {
                        Vec3 postOut = rightH[i] * (side * 0.09f);
                        steel.bevelBox(p0 + postOut + Vec3(0.0f, 0.38f, 0.0f),
                                       {0.065f, 0.40f, 0.065f}, 0.01f, false, 0.72f);
                    }

                    if ((i - gStart) % stepEvery == 0) {
                        grindPts.push_back(p0 + Vec3(0.0f, 0.80f, 0.0f));
                    }
                }
                grindPts.push_back(evalRoadPt(gEnd, sLat, 0.80f));
                ctx.addEdgeChain(grindPts, {0, 1, 0}, EDGE_RAIL, false);
            }
        }

        // ---- 6D. Summit Roll-In Arch & Finish Line Arch + 3 Mid-Course Speed-Launch Kickers ----
        // Helper to build a road-aligned parabolic speed-launch kicker sitting cleanly on one lane
        // (4.2m wide, leaving 6.8m clear asphalt bypass beside it!) using matched SplineRibbon + mesh.
        auto addHighwayKicker = [&](int idxStart, int spanNodes, float latCenter, float halfW,
                                    float peakH, const char* gapName, int gapPts) {
            int i0 = clampf((float)idxStart, 2.0f, (float)(N - spanNodes - 2));
            int i1 = i0 + spanNodes;
            std::vector<SplineRibbonNode> kNodes;
            kNodes.reserve((size_t)(spanNodes + 1));

            for (int k = 0; k <= spanNodes; k++) {
                int idx = i0 + k;
                float u = k / (float)spanNodes;
                float yRel = 0.0f, dydL = 0.0f;
                bool onW = false;
                evalRibbonCrossSection(roadNodes[idx], latCenter, yRel, dydL, onW);
                SplineRibbonNode kn;
                kn.pos = roadNodes[idx].pos
                       + rightH[idx] * latCenter
                       + Vec3(0.0f, yRel + 0.008f + peakH * (u * u), 0.0f);
                kn.halfWidth  = halfW;
                kn.bankRad    = roadNodes[idx].bankRad; // matches highway bank angle identically!
                kn.wallWidth  = 0.0f;
                kn.wallHeight = 0.0f;
                kn.deckWidth  = 0.0f;
                kNodes.push_back(kn);
            }

            // Register analytic kicker SplineRibbon collision
            SplineRibbon kr;
            kr.nodes = kNodes;
            kr.surf = SURF_WOOD;
            kr.alwaysOnRamp = true;
            kr.isDitch = false;
            ctx.addRibbon(std::move(kr));

            // Emit top curved ramp surface (addSkirt = false so nothing hangs below highway!)
            Vec3 midP = kNodes[spanNodes / 2].pos;
            int cell = spatialCell(midP.x, midP.z);
            auto& skW = B.get(cell, MAT_SKATELITE, true, LOD_OBSTACLE);
            auto& yel = B.get(cell, MAT_CURB_YELLOW, true, LOD_OBSTACLE);
            skW.setColor({1.0f, 0.96f, 0.90f}, 1.0f);
            skW.setUVScale(0.35f);
            skW.splineRibbonMesh(kNodes, 2, false, 0.0f, 0.0f, nullptr, false);

            // Road-hugging side panels & back vertical wall strictly between road asphalt and kicker surface!
            auto roadSurfacePt = [&](int idx, float lat) -> Vec3 {
                float yRel = 0.0f, dydL = 0.0f;
                bool onW = false;
                evalRibbonCrossSection(roadNodes[idx], lat, yRel, dydL, onW);
                return roadNodes[idx].pos + rightH[idx] * lat + Vec3(0.0f, yRel, 0.0f);
            };
            auto kickerTopPt = [&](int k, float sideSgn) -> Vec3 {
                int idx = i0 + k;
                float u = k / (float)spanNodes;
                float lat = latCenter + sideSgn * halfW;
                return roadSurfacePt(idx, lat) + Vec3(0.0f, 0.008f + peakH * (u * u), 0.0f);
            };
            for (int k = 0; k < spanNodes; k++) {
                int idxA = i0 + k, idxB = i0 + k + 1;
                for (float sgn : {-1.0f, 1.0f}) {
                    Vec3 b0 = roadSurfacePt(idxA, latCenter + sgn * halfW);
                    Vec3 b1 = roadSurfacePt(idxB, latCenter + sgn * halfW);
                    Vec3 t0 = kickerTopPt(k, sgn);
                    Vec3 t1 = kickerTopPt(k + 1, sgn);
                    Vec3 outN = rightH[idxA] * sgn;
                    if (sgn > 0.0f) skW.quad(b1, b0, t0, t1, outN);
                    else            skW.quad(b0, b1, t1, t0, outN);
                }
            }
            // Closed back wall at launch lip + bright yellow launch warning lip stripe
            Vec3 blL = roadSurfacePt(i1, latCenter - halfW);
            Vec3 blR = roadSurfacePt(i1, latCenter + halfW);
            Vec3 tlL = kickerTopPt(spanNodes, -1.0f);
            Vec3 tlR = kickerTopPt(spanNodes,  1.0f);
            skW.quad(blR, blL, tlL, tlR, tangH[i1]);

            yel.setColor({1.0f, 0.90f, 0.22f}, 1.0f);
            Vec3 lipBackL = kickerTopPt(spanNodes - 1, -1.0f).lerp(tlL, 0.84f) + Vec3(0, 0.015f, 0);
            Vec3 lipBackR = kickerTopPt(spanNodes - 1,  1.0f).lerp(tlR, 0.84f) + Vec3(0, 0.015f, 0);
            yel.quad(lipBackL, lipBackR, tlR + Vec3(0, 0.015f, 0), tlL + Vec3(0, 0.015f, 0), {0, 1, 0});

            // Optional named GapZone positioned in the air zone right beyond the launch lip!
            if (gapName && gapPts > 0) {
                int iLand = std::min(N - 2, i1 + 5);
                Vec3 launchC = kNodes.back().pos;
                Vec3 landC   = roadSurfacePt(iLand, latCenter);
                Vec3 mn = Vec3::vmin(launchC, landC) - Vec3(3.2f, 0.0f, 3.2f);
                Vec3 mx = Vec3::vmax(launchC, landC) + Vec3(3.2f, 0.0f, 3.2f);
                mn.y = std::min(launchC.y, landC.y) + 0.55f;
                mx.y = std::max(launchC.y, landC.y) + 9.0f;
                ctx.addGap({mn, mx, gapName, gapPts});
            }
        };

        // 1) Summit Roll-In Starting Arch & Banners (at ctrl[1]: (-147.5, 24.0, -103.5))
        //    + GapZone #1 (District 6): OBSERVATORY SUMMIT DROP (1000)
        {
            Vec3 archC = roadNodes[idxArch].pos;
            Vec3 rH = rightH[idxArch];
            Vec3 tH = tangH[idxArch];
            Vec3 colL = archC - rH * 6.35f;
            Vec3 colR = archC + rH * 6.35f;
            int cell = spatialCell(archC.x, archC.z);
            auto& steel = B.get(cell, MAT_METAL_STEEL, true, LOD_OBSTACLE);
            steel.setColor({0.34f, 0.38f, 0.44f}, 1.0f);
            steel.setUVScale(0.45f);
            const float archH = 6.2f;
            steel.trussColumn(colL, archH, 0.90f, 0.90f, 4, 0.075f, 0.038f);
            steel.trussColumn(colR, archH, 0.90f, 0.90f, 4, 0.075f, 0.038f);
            steel.trussSpan(colL + Vec3(0, archH - 0.4f, 0), colR + Vec3(0, archH - 0.4f, 0),
                            0.90f, 0.90f, 8, 0.075f, 0.038f);
            addOverheadBanner(B, colL + rH * 0.8f, colR - rH * 0.8f,
                              archC.y + 4.1f, archC.y + 5.75f, -tH, MAT_BANNER_1, LOD_OBSTACLE);
            world_props::addPoleFlag(B, cell, colL - rH * 0.35f, yawFromDir(tH), 7.4f, MAT_BANNER_1);
            world_props::addPoleFlag(B, cell, colR + rH * 0.35f, yawFromDir(tH), 7.4f, MAT_BANNER_2);

            // Painted bright yellow/white starting line bar across the summit roll-in threshold
            auto& yel = B.get(cell, MAT_CURB_YELLOW, false, LOD_DETAIL);
            yel.setColor({1.0f, 0.90f, 0.25f}, 1.0f);
            Vec3 sL = archC - rH * 5.2f + Vec3(0, 0.025f, 0);
            Vec3 sR = archC + rH * 5.2f + Vec3(0, 0.025f, 0);
            yel.quad(sL - tH * 0.45f, sR - tH * 0.45f, sR + tH * 0.45f, sL + tH * 0.45f, {0, 1, 0}, 10.4f, 0.9f);

            // Summit Drop-In Side Launch Kicker on outer-left lane right at the arch drop!
            addHighwayKicker(idxArch + 1, 3, -3.0f, 2.05f, 0.95f, nullptr, 0);
            // GapZone #1 (District 6): OBSERVATORY SUMMIT DROP (1000) spanning drop right beyond arch!
            ctx.addGap({{-149.5f, 21.8f, -104.5f}, {-135.0f, 31.0f, -90.5f}, "OBSERVATORY SUMMIT DROP", 1000});
        }

        // 2) Mid-Course Launch Kicker #1: Upper Ridge Speed Booster (after Hairpin 1, ctrl[5..6])
        addHighwayKicker(5 * subPerSpan + 3, 3, 2.9f, 2.05f, 1.15f, nullptr, 0);

        // 3) Mid-Course Launch Kicker #2: CANYON HAIRPIN LAUNCH (1300 pts, exiting Hairpin 2!)
        addHighwayKicker(8 * subPerSpan + 3, 3, -2.9f, 2.10f, 1.35f, "CANYON HAIRPIN LAUNCH", 1300);

        // 4) Mid-Course Launch Kicker #3: HILL BOMB FINISHER GAP (1500 pts) + Finish Line Truss Arch!
        {
            const int kFinIdx = 11 * subPerSpan + 2;
            addHighwayKicker(kFinIdx, 3, 2.7f, 2.15f, 1.45f, "HILL BOMB FINISHER GAP", 1500);

            // Dramatic Overhead Hill Bomb Finish Line Truss Gantry Arch right past Kicker #3!
            const int finArchIdx = 12 * subPerSpan + 2;
            Vec3 fC = roadNodes[finArchIdx].pos;
            Vec3 rH = rightH[finArchIdx];
            Vec3 tH = tangH[finArchIdx];
            Vec3 fL = fC - rH * 6.45f;
            Vec3 fR = fC + rH * 6.45f;
            int cell = spatialCell(fC.x, fC.z);
            auto& steel = B.get(cell, MAT_METAL_STEEL, true, LOD_OBSTACLE);
            steel.setColor({0.34f, 0.38f, 0.44f}, 1.0f);
            const float fH = 7.4f;
            steel.trussColumn(fL, fH, 0.95f, 0.95f, 4, 0.080f, 0.040f);
            steel.trussColumn(fR, fH, 0.95f, 0.95f, 4, 0.080f, 0.040f);
            steel.trussSpan(fL + Vec3(0, fH - 0.45f, 0), fR + Vec3(0, fH - 0.45f, 0),
                            0.95f, 0.95f, 8, 0.080f, 0.040f);
            addOverheadBanner(B, fL + rH * 0.85f, fR - rH * 0.85f,
                              fC.y + 4.9f, fC.y + 6.85f, -tH, MAT_BANNER_2, LOD_OBSTACLE);
            world_props::addPoleFlag(B, cell, fL - rH * 0.35f, yawFromDir(tH), 8.2f, MAT_BANNER_2);
            world_props::addPoleFlag(B, cell, fR + rH * 0.35f, yawFromDir(tH), 8.2f, MAT_BANNER_1);
        }

        // ---- 6E. Hillside Grassy Bluffs, Highway Streetlights, Chevron Curve Signs & Floodlights ----
        // Helper returns minimum clearance from any highway node so no bluff/tree ever pokes through asphalt!
        auto roadClearance = [&](float x, float z, float& outNearestRoadY) -> float {
            float bestD2 = 1e12f;
            outNearestRoadY = 0.0f;
            for (const auto& nd : roadNodes) {
                float dx = x - nd.pos.x, dz = z - nd.pos.z;
                float d2 = dx * dx + dz * dz;
                if (d2 < bestD2) {
                    bestD2 = d2;
                    outNearestRoadY = nd.pos.y;
                }
            }
            return std::sqrt(bestD2);
        };

        // Sculpt dramatic stratified California sandstone cliff bluffs (MAT_CLIFF_ROCK) crowned with
        // lush coastal chaparral grass (MAT_GRASS) framing the S-curve switchbacks!
        // Every vertex is strictly clamped inside District 6 (X <= -101.2, Z <= 63.5) and >= 0.90m
        // below any nearby highway asphalt surface so ZERO rock/grass ever pokes onto the racing lane!
        auto addSafeCliffBluff = [&](const Vec3& center, float rx, float ry, float rz,
                                     const Vec3& rockTint, const Vec3& grassTint) {
            int cell = spatialCell(center.x, center.z);
            auto& cliff = B.get(cell, MAT_CLIFF_ROCK, true, LOD_MACRO);
            auto& cap   = B.get(cell, MAT_GRASS, false, LOD_MACRO);

            const int segA = 18;
            // 5 vertical strata profile steps: rocky cliff walls (0..3) -> grass rim (4)
            const float profR[5]  = { 1.00f, 0.86f, 0.78f, 0.62f, 0.50f };
            const float profH[5]  = { 0.00f, 0.30f, 0.48f, 0.84f, 0.94f };
            const float profAO[5] = { 0.70f, 0.82f, 0.78f, 0.92f, 0.96f };

            const size_t firstRock = cliff.idx.size(), firstTurf = cap.idx.size();
            Vec3 rings[5][19];
            float arcU[5][19];
            for (int j = 0; j < 5; j++) {
                for (int i = 0; i <= segA; i++) {
                    float a = (i / (float)segA) * TAU;
                    float ridge = 1.0f
                                + 0.14f * std::sin(2.0f * a + center.x * 0.07f)
                                + 0.09f * std::cos(3.0f * a + center.z * 0.05f + j * 0.4f);
                    float px = clampf(center.x + std::cos(a) * rx * profR[j] * ridge, -187.5f, -101.2f);
                    float pz = clampf(center.z + std::sin(a) * rz * profR[j] * ridge, -147.0f,   63.5f);
                    float py = center.y + profH[j] * ry;

                    // Clamp cleanly beneath highway corridor if close to roadbed
                    float nearRoadY = 0.0f;
                    float dist = roadClearance(px, pz, nearRoadY);
                    if (dist < 8.8f) {
                        float tBlend = smoothstep(6.2f, 8.8f, dist);
                        float maxAllowedY = std::max(0.0f, nearRoadY - 0.95f);
                        py = std::min(py, lerpf(maxAllowedY, py, tBlend));
                    }
                    rings[j][i] = {px, py, pz};
                    if (i == 0) arcU[j][i] = 0.0f;
                    else arcU[j][i] = arcU[j][i - 1] + std::hypot(px - rings[j][i - 1].x, pz - rings[j][i - 1].z);
                }
            }

            // Faceted stratified sandstone cliff wall strips (U = perimeter strata, V = elevation!)
            cliff.setColor(rockTint, 1.0f);
            const float uScale = 0.075f;
            const float vScale = 0.095f;
            for (int j = 0; j < 4; j++) {
                for (int i = 0; i < segA; i++) {
                    const Vec3& p00 = rings[j][i];
                    const Vec3& p10 = rings[j][i + 1];
                    const Vec3& p11 = rings[j + 1][i + 1];
                    const Vec3& p01 = rings[j + 1][i];
                    Vec3 midXZ = ((p00 + p10 + p11 + p01) * 0.25f) - center;
                    Vec3 outRef = Vec3(midXZ.x, 0.25f, midXZ.z).normalized();
                    Vec3 fn = (p10 - p00).cross(p01 - p00);
                    fn = (fn.len2() > 1e-6f) ? fn.normalized() : outRef;
                    if (fn.dot(outRef) < 0.0f) fn = -fn;
                    cliff.quadUV(p00, p10, p11, p01, fn,
                                 {arcU[j][i] * uScale,         (p00.y - center.y) * vScale},
                                 {arcU[j][i + 1] * uScale,     (p10.y - center.y) * vScale},
                                 {arcU[j + 1][i + 1] * uScale, (p11.y - center.y) * vScale},
                                 {arcU[j + 1][i] * uScale,     (p01.y - center.y) * vScale},
                                 profAO[j], profAO[j], profAO[j + 1], profAO[j + 1]);
                }
            }

            // Lush coastal chaparral grass top cap sealing the mesa crest
            cap.setColor(grassTint, 1.0f);
            float peakY = center.y + ry;
            {
                float nearRoadY = 0.0f;
                float dC = roadClearance(center.x, center.z, nearRoadY);
                if (dC < 8.8f) {
                    float tBlend = smoothstep(6.2f, 8.8f, dC);
                    peakY = std::min(peakY, lerpf(std::max(0.0f, nearRoadY - 0.95f), peakY, tBlend));
                }
            }
            Vec3 peak(clampf(center.x, -187.0f, -101.5f), peakY, clampf(center.z, -146.5f, 63.0f));
            unsigned iPeak = cap.vert(peak, {0, 1, 0}, peak.x * 0.055f, -peak.z * 0.055f, 1.0f);
            unsigned iRing = (unsigned)cap.v.size();
            for (int i = 0; i <= segA; i++) {
                const Vec3& rp = rings[4][i];
                Vec3 rn = Vec3(rp.x - center.x, ry * 1.1f, rp.z - center.z).normalized();
                cap.vert(rp, rn, rp.x * 0.055f, -rp.z * 0.055f, 0.90f);
            }
            for (int i = 0; i < segA; i++) {
                cap.triFacing(iPeak, iRing + i, iRing + i + 1, {0, 1, 0});
            }
            trees::crag(cliff, firstRock, 2.0f, 0.75f);
            trees::crag(cap, firstTurf, 2.0f, 0.75f);
        };

        // Sculpted rocky MAT_CLIFF_ROCK canyon boulder outcrop (strictly outside highway clearance >= 9.2m!)
        auto addSafeRockOutcrop = [&](const Vec3& basePos, float radX, float hY, float radZ, unsigned seed) {
            float nearY = 0.0f;
            if (roadClearance(basePos.x, basePos.z, nearY) < 9.2f) return;
            int cell = spatialCell(basePos.x, basePos.z);
            auto& rock = B.get(cell, MAT_CLIFF_ROCK, true, LOD_OBSTACLE);
            rock.setColor({0.98f, 0.93f, 0.85f}, 1.0f);
            const int seg = 8;
            Vec3 bot[9], mid[9], top[9];
            float uAcc[9] = {0};
            for (int i = 0; i <= seg; i++) {
                float a = (i / (float)seg) * TAU;
                float j0 = 0.82f + 0.34f * std::sin(2.0f * a + (float)seed * 0.37f);
                float j1 = 0.72f + 0.28f * std::cos(3.0f * a + (float)seed * 0.51f);
                float ca = std::cos(a), sa = std::sin(a);
                bot[i] = {basePos.x + ca * radX * j0,        basePos.y - 0.15f,        basePos.z + sa * radZ * j0};
                mid[i] = {basePos.x + ca * radX * 0.78f * j1, basePos.y + hY * 0.58f,   basePos.z + sa * radZ * 0.78f * j1};
                top[i] = {basePos.x + ca * radX * 0.42f * j0, basePos.y + hY * 0.94f,   basePos.z + sa * radZ * 0.42f * j0};
                if (i > 0) uAcc[i] = uAcc[i - 1] + (bot[i] - bot[i - 1]).len();
            }
            for (int i = 0; i < seg; i++) {
                Vec3 outD = ((bot[i] + bot[i + 1]) * 0.5f) - basePos;
                Vec3 outN = Vec3(outD.x, 0.35f, outD.z).normalized();
                rock.quadUV(bot[i], bot[i + 1], mid[i + 1], mid[i], outN,
                            {uAcc[i] * 0.16f, 0.0f}, {uAcc[i + 1] * 0.16f, 0.0f},
                            {uAcc[i + 1] * 0.16f, hY * 0.12f}, {uAcc[i] * 0.16f, hY * 0.12f},
                            0.72f, 0.72f, 0.90f, 0.90f);
                rock.quadUV(mid[i], mid[i + 1], top[i + 1], top[i], (outN + Vec3(0, 0.45f, 0)).normalized(),
                            {uAcc[i] * 0.16f, hY * 0.12f}, {uAcc[i + 1] * 0.16f, hY * 0.12f},
                            {uAcc[i + 1] * 0.16f, hY * 0.22f}, {uAcc[i] * 0.16f, hY * 0.22f},
                            0.88f, 0.88f, 0.98f, 0.98f);
            }
            Vec3 apex = basePos + Vec3(0.0f, hY, 0.0f);
            unsigned iA = rock.vert(apex, {0, 1, 0}, 0.5f, 0.5f, 1.0f);
            unsigned iT = (unsigned)rock.v.size();
            for (int i = 0; i <= seg; i++) {
                rock.vert(top[i], {0, 1, 0}, top[i].x * 0.15f, -top[i].z * 0.15f, 0.96f);
            }
            for (int i = 0; i < seg; i++) rock.triFacing(iA, iT + i, iT + i + 1, {0, 1, 0});
        };

        // Stratified sandstone cliff bluffs nestled under Hairpin 1, inside West Canyon switchback, & along West Ridge
        addSafeCliffBluff({-176.0f, -0.2f,  -72.0f}, 22.0f, 18.5f, 28.0f, {0.98f, 0.93f, 0.85f}, {0.56f, 0.70f, 0.44f});
        addSafeCliffBluff({-144.0f, -0.2f,  -62.0f}, 20.0f, 14.5f, 20.0f, {0.96f, 0.90f, 0.82f}, {0.60f, 0.72f, 0.46f});
        addSafeCliffBluff({-116.0f, -0.2f,  -12.0f}, 16.0f,  9.5f, 22.0f, {1.00f, 0.94f, 0.86f}, {0.62f, 0.73f, 0.46f});
        addSafeCliffBluff({-144.0f, -0.2f,    8.0f}, 18.0f,  7.2f, 18.0f, {0.95f, 0.90f, 0.82f}, {0.58f, 0.70f, 0.44f});
        addSafeCliffBluff({-178.0f, -0.2f,   46.0f}, 16.0f,  6.8f, 22.0f, {0.98f, 0.92f, 0.84f}, {0.64f, 0.74f, 0.48f});

        // Dramatic roadside MAT_CLIFF_ROCK canyon outcrops flanking the banked S-curve highway!
        addSafeRockOutcrop({-128.0f, 0.0f, -104.0f}, 5.5f, 11.5f, 4.8f, 11);
        addSafeRockOutcrop({-104.0f, 0.0f,  -84.0f}, 4.8f,  9.2f, 5.2f, 17);
        addSafeRockOutcrop({-134.0f, 0.0f,  -56.0f}, 6.2f, 12.8f, 5.5f, 23);
        addSafeRockOutcrop({-156.0f, 0.0f,  -42.0f}, 5.4f,  9.6f, 4.6f, 31);
        addSafeRockOutcrop({-182.0f, 0.0f,  -16.0f}, 5.2f,  8.8f, 6.0f, 43);
        addSafeRockOutcrop({-152.0f, 0.0f,    4.0f}, 5.8f,  7.6f, 5.0f, 53);
        addSafeRockOutcrop({-126.0f, 0.0f,   16.0f}, 5.0f,  6.4f, 5.2f, 61);
        addSafeRockOutcrop({-176.0f, 0.0f,   32.0f}, 4.8f,  6.0f, 4.4f, 71);
        addSafeRockOutcrop({-132.0f, 0.0f,   56.0f}, 4.6f,  4.4f, 4.2f, 83);

        // Highway cobra-head coastal streetlights & yellow chevron warning signs along Hairpins 1 & 2
        for (int i = idxArch + 6; i < N - 10; i += 9) {
            float side = (roadNodes[i].bankRad <= 0.0f) ? -1.0f : 1.0f; // place on outer elevated shoulder
            float lat = side * 6.55f;
            float yRel = 0.0f, dydL = 0.0f;
            bool onW = false;
            evalRibbonCrossSection(roadNodes[i], side * 6.15f, yRel, dydL, onW);
            Vec3 lp = roadNodes[i].pos + rightH[i] * lat + Vec3(0.0f, yRel, 0.0f);
            float aimYaw = yawFromDir(rightH[i] * (-side));
            world_props::addStreetlight(B, W, spatialCell(lp.x, lp.z), lp, aimYaw, 6.6f, false);
        }

        // Chevron curve warning signs around Hairpin 1 (ctrl[3..5]) & Hairpin 2 (ctrl[7..9])
        for (int i = 3 * subPerSpan + 2; i <= 5 * subPerSpan - 1; i += 3) {
            // Hairpin 1 outer edge is LEFT (-lat)
            float yRel = 0.0f, dydL = 0.0f; bool onW = false;
            evalRibbonCrossSection(roadNodes[i], -6.10f, yRel, dydL, onW);
            Vec3 sp = roadNodes[i].pos - rightH[i] * 6.35f + Vec3(0.0f, yRel, 0.0f);
            addHighwayChevronSign(B, sp, yawFromDir(-tangH[i] + rightH[i] * 0.45f));
        }
        for (int i = 7 * subPerSpan + 2; i <= 9 * subPerSpan - 1; i += 3) {
            // Hairpin 2 outer edge is RIGHT (+lat)
            float yRel = 0.0f, dydL = 0.0f; bool onW = false;
            evalRibbonCrossSection(roadNodes[i], 6.10f, yRel, dydL, onW);
            Vec3 sp = roadNodes[i].pos + rightH[i] * 6.35f + Vec3(0.0f, yRel, 0.0f);
            addHighwayChevronSign(B, sp, yawFromDir(-tangH[i] - rightH[i] * 0.45f));
        }

        // Coastal hillside trees placed safely outside road clearance (>= 9.5m from centerline)
        const Vec3 hillTrees[] = {
            {-178.0f, 12.0f, -80.0f}, {-172.0f, 10.5f, -58.0f}, {-142.0f, 11.0f, -64.0f},
            {-112.0f,  5.5f, -20.0f}, {-116.0f,  4.8f,   2.0f}, {-142.0f,  5.2f,  12.0f},
            {-178.0f,  4.5f,  44.0f}, {-168.0f,  2.2f,  56.0f}, {-136.0f,  1.2f,  60.0f}
        };
        unsigned tSeed = 6601;
        for (const Vec3& tp : hillTrees) {
            float nearY = 0.0f;
            if (roadClearance(tp.x, tp.z, nearY) >= 9.0f) {
                world_props::addDeciduousTree(B, spatialCell(tp.x, tp.z), {tp.x, 0.0f, tp.z},
                                              1.15f + randf(tSeed) * 0.35f, tSeed);
            }
        }

        // District 6 Floodlights #2, #3, #4 (exact canonical coordinates from #58/#71!):
        // #2: (-120, 23, -56) — Hairpin 1 Cliff Overlook Floodlight
        {
            int idxH1 = 4 * subPerSpan;
            float yRel = 0.0f, dydL = 0.0f; bool onW = false;
            evalRibbonCrossSection(roadNodes[idxH1], -6.1f, yRel, dydL, onW);
            Vec3 base = roadNodes[idxH1].pos - rightH[idxH1] * 6.7f + Vec3(0.0f, yRel, 0.0f);
            world_props::addFloodlightTower(B, W, spatialCell(base.x, base.z),
                                            base, yawFromDir(rightH[idxH1]), 7.6f, false);
            ctx.addFloodlight({-120.0f, 23.0f, -56.0f});
        }
        // #3: (-162, 15.5, 8) — Hairpin 2 Canyon Apex Floodlight
        {
            int idxH2 = 8 * subPerSpan;
            float yRel = 0.0f, dydL = 0.0f; bool onW = false;
            evalRibbonCrossSection(roadNodes[idxH2], 6.1f, yRel, dydL, onW);
            Vec3 base = roadNodes[idxH2].pos + rightH[idxH2] * 6.7f + Vec3(0.0f, yRel, 0.0f);
            world_props::addFloodlightTower(B, W, spatialCell(base.x, base.z),
                                            base, yawFromDir(-rightH[idxH2]), 7.8f, false);
            ctx.addFloodlight({-162.0f, 15.5f, 8.0f});
        }
        // #4: (-116, 8.5, 58) — Hill Bomb Finisher Arch Floodlight
        {
            world_props::addFloodlightTower(B, W, spatialCell(-115.5f, 59.5f),
                                            {-115.5f, 0.0f, 59.5f}, 0.25f, 9.2f, false);
            ctx.addFloodlight({-116.0f, 8.5f, 58.0f});
        }
    }

    // ------------------------------------------------------------------------
    // 6F. V4 SCENIC NORTHERN OBSERVATORY-TO-VARNHAVEN-DAM CONNECTION TRAIL
    //     Leaves Observatory Summit North Gateway (-155, 24.0, -136), crosses
    //     dramatically overhead above Foothill Blvd (Z[-164,-152]) as an arched
    //     mountain concrete viaduct, and sweeps down onto Foothill Blvd right at
    //     the D7 Varnhaven Dam East Gateway (-184.5, 0.012, -162)!
    // ------------------------------------------------------------------------
    {
        const Vec3 ctrlPts[] = {
            { -155.0f, 24.01f, -133.5f }, // 0: Flush inside Observatory Summit Plaza
            { -155.0f, 24.01f, -137.0f }, // 1: Summit North Trailhead Gate
            { -147.0f, 20.60f, -158.0f }, // 2: High viaduct span cleanly 20m OVER Foothill Blvd!
            { -146.5f, 16.50f, -181.0f }, // 3: North canyon scenic overlook
            { -156.0f, 12.20f, -199.5f }, // 4: Ridge hairpin bend heading West
            { -173.5f,  8.00f, -201.5f }, // 5: West vista facing the 38m Varnhaven Dam!
            { -184.0f,  3.80f, -184.0f }, // 6: Lower switchback descent chute
            { -184.5f,  0.02f, -162.5f }, // 7: Flush merge onto Foothill Blvd at D7 East Gate!
            { -184.5f,  0.01f, -158.0f }  // 8: Short flat runout apron onto Foothill Blvd
        };
        const int nCtrl = (int)(sizeof(ctrlPts) / sizeof(ctrlPts[0]));
        std::vector<SplineRibbonNode> ctrl;
        ctrl.reserve((size_t)nCtrl);
        for (int i = 0; i < nCtrl; i++) {
            SplineRibbonNode nd;
            nd.pos = ctrlPts[i];
            nd.halfWidth = 3.8f; // 7.6m wide scenic paved mountain trail
            nd.deckWidth = 0.45f;
            ctrl.push_back(nd);
        }
        std::vector<SplineRibbonNode> trailNodes = sampleSplineRibbon(ctrl, 6);
        const int TN = (int)trailNodes.size();
        for (auto& nd : trailNodes) {
            nd.pos.y = std::max(0.01f, nd.pos.y);
        }

        // Smooth continuous physics SplineRibbon (rideable BOTH downhill to Dam AND uphill/on-foot!)
        SplineRibbon trailRib;
        trailRib.nodes = trailNodes;
        trailRib.surf = SURF_ASPHALT;
        trailRib.alwaysOnRamp = true;
        trailRib.isDitch = false;
        ctx.addRibbon(std::move(trailRib));

        // Visual paved viaduct deck (addSkirt=false so Foothill Blvd underneath stays 100% open!)
        MeshBuilder tmpDeck;
        tmpDeck.setColor({0.95f, 0.94f, 0.91f}, 1.0f);
        tmpDeck.setUVScale(0.14f);
        tmpDeck.splineRibbonMesh(trailNodes, 3, false, 0.0f, 0.0f, nullptr, false);
        distributeMeshByCell(tmpDeck, B, MAT_ASPHALT, true, LOD_MACRO);

        // Compute frames for viaduct girder underside, piers & twin grindable chrome guardrails!
        std::vector<Vec3> tFwd(TN), tRgt(TN);
        for (int i = 0; i < TN; i++) {
            int i0 = std::max(0, i - 1), i1 = std::min(TN - 1, i + 1);
            Vec3 dp = trailNodes[i1].pos - trailNodes[i0].pos;
            float hl = std::max(1e-4f, std::hypot(dp.x, dp.z));
            tFwd[i] = {dp.x / hl, 0.0f, dp.z / hl};
            tRgt[i] = {-tFwd[i].z, 0.0f, tFwd[i].x};
        }

        std::vector<Vec3> railL, railR;
        for (int i = 4; i < TN - 5; i++) {
            const Vec3& p0 = trailNodes[i].pos;
            const Vec3& p1 = trailNodes[i + 1].pos;
            Vec3 mid = (p0 + p1) * 0.5f;
            int cell = spatialCell(mid.x, mid.z);

            // Slim 0.72m concrete viaduct deck soffit/edge beam underneath the asphalt deck
            Vec3 segD = p1 - p0;
            float segL = segD.len();
            if (segL > 1e-4f && mid.y > 0.45f) {
                Vec3 fS = segD / segL;
                Vec3 rS = Vec3(-fS.z, 0.0f, fS.x).normalized();
                Vec3 uS = rS.cross(fS).normalized();
                if (uS.y < 0.0f) uS = -uS;
                auto& conc = B.get(cell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
                conc.setColor({0.86f, 0.85f, 0.81f}, 1.0f);
                conc.setUVScale(0.24f);
                conc.orientedBox(mid - Vec3(0.0f, 0.50f, 0.0f), fS, uS, rS,   // clear of the asphalt where the slope changes
                                 {segL * 0.52f, 0.38f, 4.15f}, true, 0.76f);
            }

            // Twin grindable chrome trail guardrails
            auto& chrom = B.get(cell, MAT_METAL_CHROME, true, LOD_OBSTACLE);
            auto& steel = B.get(cell, MAT_METAL_STEEL, true, LOD_OBSTACLE);
            chrom.setColor({0.92f, 0.94f, 0.97f}, 1.0f);
            steel.setColor({0.30f, 0.34f, 0.39f}, 1.0f);
            for (int side : {-1, 1}) {
                Vec3 a = p0 + tRgt[i]     * (side * 4.05f) + Vec3(0.0f, 0.86f, 0.0f);
                Vec3 b = p1 + tRgt[i + 1] * (side * 4.05f) + Vec3(0.0f, 0.86f, 0.0f);
                chrom.cylinder(a, b, 0.038f, 7, false);
                if (i % 2 == 0) {
                    steel.cylinder(a - Vec3(0, 0.86f, 0), a, 0.036f, 6, true);
                }
            }
            if ((i - 4) % 3 == 0) {
                railL.push_back(p0 - tRgt[i] * 4.05f + Vec3(0.0f, 0.88f, 0.0f));
                railR.push_back(p0 + tRgt[i] * 4.05f + Vec3(0.0f, 0.88f, 0.0f));
            }

            // Tall architectural concrete viaduct support columns (strictly skipping Foothill Blvd Z[-166,-150]!)
            if (i % 7 == 0 && p0.y > 2.2f && (p0.z > -150.0f || p0.z < -166.0f)) {
                auto& pier = B.get(cell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
                pier.setColor({0.84f, 0.83f, 0.79f}, 1.0f);
                pier.setUVScale(0.22f);
                pier.cylinderTaper({p0.x, 0.0f, p0.z}, {p0.x, p0.y - 0.65f, p0.z}, 1.25f, 0.95f, 10, false, true);
                ctx.addSolid({{p0.x - 1.15f, 0.0f, p0.z - 1.15f}, {p0.x + 1.15f, p0.y - 0.65f, p0.z + 1.15f}, SURF_CONCRETE});
            }
        }
        ctx.addEdgeChain(railL, {0, 1, 0}, EDGE_RAIL, false);
        ctx.addEdgeChain(railR, {0, 1, 0}, EDGE_RAIL, false);

        // North Trailhead Wooden/Steel Welcome Portal & GapZone at (-155, 24.0, -137)
        {
            int cTr = spatialCell(-155.0f, -137.0f);
            auto& steel = B.get(cTr, MAT_METAL_STEEL, true, LOD_OBSTACLE);
            steel.setColor({0.32f, 0.36f, 0.42f}, 1.0f);
            steel.trussColumn({-159.2f, sumY, -136.5f}, 5.4f, 0.65f, 0.65f, 4, 0.06f, 0.03f);
            steel.trussColumn({-150.8f, sumY, -136.5f}, 5.4f, 0.65f, 0.65f, 4, 0.06f, 0.03f);
            steel.trussSpan({-159.2f, sumY + 5.0f, -136.5f}, {-150.8f, sumY + 5.0f, -136.5f}, 0.65f, 0.65f, 6, 0.06f, 0.03f);
            addOverheadBanner(B, {-158.4f, sumY, -136.5f}, {-151.6f, sumY, -136.5f},
                              sumY + 3.4f, sumY + 4.7f, {0, 0, 1}, MAT_BANNER_2, LOD_OBSTACLE);
            ctx.addGap({{-159.0f, 20.0f, -154.0f}, {-145.0f, 30.0f, -136.0f}, "OBSERVATORY DAM TRAIL DROP", 900});
        }
    }
}

} // namespace

void buildWaterfrontAndObservatoryHill(WorldBuildContext& ctx) {
    buildDistrict5Waterfront(ctx);
    buildDistrict6ObservatoryHill(ctx);
}
