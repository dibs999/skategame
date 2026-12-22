// Varnhaven 10-District 800m x 640m Open World core:
//   - WorldSpatialIndex (5x 10m CSR SpatialHashGrids for O(1) collision, raycast DDA, and grind queries)
//   - Base 800m x 640m 64-cell landmass & ocean bays, connecting arterial highways, sidewalks & curb-cuts
//   - 10 authoritative WarpPoints (1-9, 0) & District region queries
//   - Orchestrates all 5 parallel district modules + expanded coastal backdrop
#include "world.h"
#include "world_internal.h"
#include "shore.h"
#include "loose_props.h"
#include "world_props.h"
#include "spatial_grid.h"
#include <algorithm>
#include <cmath>
#include <vector>

struct WorldSpatialIndex {
    struct RibbonSegRef {
        int ribbonIdx = 0;
        int segIdx = 0;
    };

    std::vector<HeightField> fields;
    std::vector<BowlDef> bowls;
    std::vector<SplineRibbon> ribbons;
    std::vector<RibbonSegRef> ribbonSegRefs;
    std::vector<GroundCutout> cutouts;
    size_t staticRibbonCount = 0;

    SpatialHashGrid solidsGrid;
    SpatialHashGrid edgesGrid;
    SpatialHashGrid fieldsGrid;
    SpatialHashGrid bowlsGrid;
    SpatialHashGrid ribbonsGrid;

    void clear() {
        fields.clear();
        bowls.clear();
        ribbons.clear();
        ribbonSegRefs.clear();
        cutouts.clear();
        staticRibbonCount = 0;
        solidsGrid.clear();
        edgesGrid.clear();
        fieldsGrid.clear();
        bowlsGrid.clear();
        ribbonsGrid.clear();
    }

    void rebuildDynamicIndices(const std::vector<SolidBox>& solids,
                               const std::vector<GrindEdge>& edges) {
        constexpr float kMinX = SpatialHashGrid::DEFAULT_MIN_X;
        constexpr float kMaxX = SpatialHashGrid::DEFAULT_MAX_X;
        constexpr float kMinZ = SpatialHashGrid::DEFAULT_MIN_Z;
        constexpr float kMaxZ = SpatialHashGrid::DEFAULT_MAX_Z;
        constexpr float kCell = SpatialHashGrid::DEFAULT_CELL;

        solidsGrid.configure(kMinX, kMinZ, kMaxX, kMaxZ, kCell);
        solidsGrid.reservePending(solids.size());
        for (size_t i = 0; i < solids.size(); ++i) {
            const auto& s = solids[i];
            solidsGrid.addBox((int)i, s.mn.x, s.mn.z, s.mx.x, s.mx.z);
        }
        solidsGrid.finalize();

        edgesGrid.configure(kMinX, kMinZ, kMaxX, kMaxZ, kCell);
        edgesGrid.reservePending(edges.size());
        for (size_t i = 0; i < edges.size(); ++i) {
            const auto& e = edges[i];
            float mnX = std::min(e.a.x, e.b.x) - 0.1f;
            float mxX = std::max(e.a.x, e.b.x) + 0.1f;
            float mnZ = std::min(e.a.z, e.b.z) - 0.1f;
            float mxZ = std::max(e.a.z, e.b.z) + 0.1f;
            edgesGrid.addBox((int)i, mnX, mnZ, mxX, mxZ);
        }
        edgesGrid.finalize();

        fieldsGrid.configure(kMinX, kMinZ, kMaxX, kMaxZ, kCell);
        fieldsGrid.reservePending(fields.size());
        for (size_t i = 0; i < fields.size(); ++i) {
            const auto& f = fields[i];
            fieldsGrid.addBox((int)i, f.x0, f.z0, f.x1, f.z1);
        }
        fieldsGrid.finalize();

        ribbonSegRefs.clear();
        ribbonsGrid.configure(kMinX, kMinZ, kMaxX, kMaxZ, kCell);
        for (size_t r = 0; r < ribbons.size(); ++r) {
            if (ribbons[r].segs.empty() && ribbons[r].nodes.size() >= 2) {
                ribbons[r].finalize();
            }
            for (size_t s = 0; s < ribbons[r].segs.size(); ++s) {
                int refIdx = (int)ribbonSegRefs.size();
                ribbonSegRefs.push_back({(int)r, (int)s});
                const auto& sc = ribbons[r].segs[s];
                ribbonsGrid.addBox(refIdx, sc.mnX, sc.mnZ, sc.mxX, sc.mxZ);
            }
        }
        ribbonsGrid.finalize();
    }

    void buildIndices(const std::vector<SolidBox>& solids,
                      const std::vector<GrindEdge>& edges) {
        constexpr float kMinX = SpatialHashGrid::DEFAULT_MIN_X;
        constexpr float kMaxX = SpatialHashGrid::DEFAULT_MAX_X;
        constexpr float kMinZ = SpatialHashGrid::DEFAULT_MIN_Z;
        constexpr float kMaxZ = SpatialHashGrid::DEFAULT_MAX_Z;
        constexpr float kCell = SpatialHashGrid::DEFAULT_CELL;

        rebuildDynamicIndices(solids, edges);

        bowlsGrid.configure(kMinX, kMinZ, kMaxX, kMaxZ, kCell);
        bowlsGrid.reservePending(bowls.size());
        for (size_t i = 0; i < bowls.size(); ++i) {
            float mnX, mnZ, mxX, mxZ;
            bowls[i].aabbXZ(mnX, mnZ, mxX, mxZ);
            bowlsGrid.addBox((int)i, mnX, mnZ, mxX, mxZ);
        }
        bowlsGrid.finalize();
    }

    bool isInsideCutout(float x, float z) const {
        for (const auto& c : cutouts) {
            if (x > c.x0 && x < c.x1 && z > c.z0 && z < c.z1) return true;
        }
        return false;
    }
};

namespace {

// Returns true where the base terrain envelope is open Pacific Ocean water (y = -0.65m):
//   - Core south coast:  X[-190, +190], Z > SEAWALL_Z + 3.4 (115.4)
//   - West Pelican Bay:  X < -190.0, Z >= +80.0 (D10 Bridge & Pelican Island sit over open water!)
//   - East Harbor Bay:   X > +190.0, Z >= +60.0 (D8 Harbor Wharf +0.55m, Drydock -0.42m & Barge sit over water!)
//   - East Bay Wrap:     X > +224.0, Z > -140.0 (east of East Bay Coastal Blvd, south of D9 Suburbs!)
inline bool isOpenOceanRegion(float x, float z) {
    if (x < -190.0f && z >= 80.0f) return true;
    if (x >  190.0f && z >= 60.0f) return true;
    if (x >  224.0f && z > -140.0f) return true;
    if (x >= -190.0f && x <= 190.0f && z > WorldLayout::SEAWALL_Z + 3.4f) return true;
    return false;
}

// Visual ground-grid ocean cutout (stops core ground flush at SEAWALL_Z = 112.0 so seawall deck doesn't z-fight!)
inline bool isOceanGroundSkip(float x, float z) {
    if (x < -190.0f && z >= 80.0f) return true;
    if (x >  190.0f && z >= 60.0f) return true;
    if (x >  224.0f && z >= -140.0f) return true;
    if (x >= -190.0f && x <= 190.0f && z >= WorldLayout::SEAWALL_Z) return true;
    return false;
}

// Returns true if (x, z) lies on any core or V4 connecting asphalt arterial road or Waterfront asphalt lot.
inline bool isAsphaltSurface(float x, float z) {
    // Oceanview Blvd (E-W Coastal Boulevard extended flush to X = +/-190 for D10 Bridge & D8 Harbor!)
    if (z >= WorldLayout::OCEANVIEW_Z0 && z <= WorldLayout::OCEANVIEW_Z1 &&
        x >= -190.0f && x <= 190.0f) return true;
    // Varnhaven Ave (N-S West Downtown/University Avenue extended north to Foothill Blvd Z = -152)
    if (x >= WorldLayout::VARNHAVEN_AVE_X0 && x <= WorldLayout::VARNHAVEN_AVE_X1 &&
        z >= -152.0f && z <= WorldLayout::OCEANVIEW_Z1) return true;
    // Memorial Way (E-W Cross Street between University & Downtown/Park + East Quarry Bayshore spur)
    if (z >= WorldLayout::MEMORIAL_WAY_Z0 && z <= WorldLayout::MEMORIAL_WAY_Z1 &&
        x >= WorldLayout::VARNHAVEN_AVE_X0 && x <= WorldLayout::INDUSTRIAL_DR_X1) return true;
    if (z >= WorldLayout::MEMORIAL_WAY_Z0 && z <= WorldLayout::MEMORIAL_WAY_Z1 &&
        x >= 184.0f && x <= 214.0f) return true;
    // Industrial Dr (N-S Quarry Access Road extended north to Foothill Blvd Z = -152)
    if (x >= WorldLayout::INDUSTRIAL_DR_X0 && x <= WorldLayout::INDUSTRIAL_DR_X1 &&
        z >= -152.0f && z <= 34.0f) return true;
    // Waterfront Street Parking Lot
    if (x >= -168.0f && x <= -68.0f && z >= 92.0f && z <= 110.0f) return true;
    // V4 North Foothill Blvd (E-W Beltway linking D7 Varnhaven Dam <-> D2 University <-> D9 Sunset Suburbs!)
    if (z >= -164.0f && z <= -152.0f && x >= -190.0f && x <= 190.0f) return true;
    if (z >= -164.0f && z <= -142.0f && x >= 176.0f && x <= 190.0f) return true; // D9 West tie-in flare
    // V4 West Coastal Dam Road (D7 South X[-264,-250], Z=-150 -> Oceanview Blvd & D10 Bridge!)
    if (x >= -264.0f && x <= -250.0f && z >= -150.0f && z <= 78.0f) return true;
    if (z >= 64.0f && z <= 78.0f && x >= -264.0f && x <= -190.0f) return true;
    if (x >= -204.0f && x <= -186.0f && z >= 64.0f && z <= 92.0f) return true;
    // V4 East Bay Coastal Blvd (D9 South X[202,214], Z=-140 -> D4 Quarry -> D8 Harbor Wharf!)
    if (x >= 202.0f && x <= 214.0f && z >= -140.0f && z <= 58.0f) return true;
    if (z >= 46.0f && z <= 58.0f && x >= 186.0f && x <= 214.0f) return true;
    if (x >= 186.0f && x <= 190.0f && z >= 46.0f && z <= 92.0f) return true;
    return false;
}

// Emits a chunked Nano Banana MAT_ROAD_MARKED boulevard strip with exact lane alignment:
// U spans [0, 1] across the full road width (double-yellow centerline at u=0.50, white shoulders
// at u=0.08 & u=0.92), and V tiles seamlessly along the road travel direction at 1:1 texel scale!
void emitMarkedRoadSegment(ParkBatcher& b, float x0, float z0, float x1, float z1, bool alongX) {
    const float chunk = 32.0f;
    const float yTop = 0.012f;
    const float yBot = -0.02f;
    if (alongX) {
        float roadW = std::max(1.0f, z1 - z0);
        float vScale = 1.0f / roadW;
        float zMid = 0.5f * (z0 + z1);
        for (float x = x0; x < x1 - 0.05f; x += chunk) {
            float xn = std::min(x + chunk, x1);
            int cell = spatialCell(0.5f * (x + xn), zMid);
            auto& road = b.get(cell, MAT_ROAD_MARKED, false, LOD_MACRO);
            road.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            float v0 = (x - x0) * vScale;
            float v1 = (xn - x0) * vScale;
            // Top road deck: U across Z (z0 -> 0.0, z1 -> 1.0), V along X travel direction!
            road.quadUV({x,  yTop, z0}, {x,  yTop, z1},
                        {xn, yTop, z1}, {xn, yTop, z0},
                        {0, 1, 0}, {0.0f, v0}, {1.0f, v0}, {1.0f, v1}, {0.0f, v1},
                        0.96f, 0.96f, 0.96f, 0.96f);
            // Flush tapered asphalt edge bevels down to yBot
            road.quadUV({x, yBot, z0}, {xn, yBot, z0}, {xn, yTop, z0}, {x, yTop, z0},
                        {0, 0, -1}, {0.0f, v0}, {0.0f, v1}, {0.02f, v1}, {0.02f, v0},
                        0.82f, 0.82f, 0.95f, 0.95f);
            road.quadUV({xn, yBot, z1}, {x, yBot, z1}, {x, yTop, z1}, {xn, yTop, z1},
                        {0, 0, 1}, {0.98f, v1}, {0.98f, v0}, {1.0f, v0}, {1.0f, v1},
                        0.82f, 0.82f, 0.95f, 0.95f);
        }
    } else {
        float roadW = std::max(1.0f, x1 - x0);
        float vScale = 1.0f / roadW;
        float xMid = 0.5f * (x0 + x1);
        for (float z = z0; z < z1 - 0.05f; z += chunk) {
            float zn = std::min(z + chunk, z1);
            int cell = spatialCell(xMid, 0.5f * (z + zn));
            auto& road = b.get(cell, MAT_ROAD_MARKED, false, LOD_MACRO);
            road.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            float v0 = (z - z0) * vScale;
            float v1 = (zn - z0) * vScale;
            // Top road deck: U across X (x0 -> 0.0, x1 -> 1.0), V along Z travel direction!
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
}

// Clean plain dark asphalt intersection box connecting marked arterial segments without crossing lines!
void emitIntersectionBox(ParkBatcher& b, float x0, float z0, float x1, float z1) {
    int cell = spatialCell(0.5f * (x0 + x1), 0.5f * (z0 + z1));
    auto& asph = b.get(cell, MAT_ASPHALT, false, LOD_MACRO);
    asph.setColor({0.95f, 0.95f, 0.96f}, 1.0f);
    asph.setUVScale(0.11f);
    asph.bevelBoxMinMax({x0, -0.02f, z0}, {x1, 0.012f, z1}, 0.01f, false, 0.92f);
}

void emitCrosswalk(ParkBatcher& b, float cx, float cz, float spanW, bool barsAlongX) {
    int cell = spatialCell(cx, cz);
    auto& paint = b.get(cell, MAT_ROAD_PAINT, false, LOD_OBSTACLE);
    paint.setColor({1.0f, 1.0f, 0.98f}, 0.94f);
    paint.setUVScale(0.5f);
    const int nBars = std::max(4, (int)(spanW / 1.35f));
    const float barLen = 2.6f;
    const float barW = 0.50f;
    for (int i = 0; i < nBars; ++i) {
        float off = lerpf(-spanW * 0.44f, spanW * 0.44f, i / (float)(nBars - 1));
        if (barsAlongX) {
            paint.quad({cx - barLen * 0.5f, 0.019f, cz + off - barW * 0.5f},
                       {cx + barLen * 0.5f, 0.019f, cz + off - barW * 0.5f},
                       {cx + barLen * 0.5f, 0.019f, cz + off + barW * 0.5f},
                       {cx - barLen * 0.5f, 0.019f, cz + off + barW * 0.5f},
                       {0, 1, 0}, barLen, barW);
        } else {
            paint.quad({cx + off - barW * 0.5f, 0.019f, cz - barLen * 0.5f},
                       {cx + off + barW * 0.5f, 0.019f, cz - barLen * 0.5f},
                       {cx + off + barW * 0.5f, 0.019f, cz + barLen * 0.5f},
                       {cx + off - barW * 0.5f, 0.019f, cz + barLen * 0.5f},
                       {0, 1, 0}, barW, barLen);
        }
    }
}

// Emits segmented 0.14m sidewalks with flush 4m curb-cut gaps every ~20m so skating across
// arterial streets never hits an artificial wall!
void emitSidewalkCurbLine(WorldBuildContext& ctx, float x0, float x1, float z0, float z1, bool alongX) {
    const float h = 0.14f;
    if (alongX) {
        const float segLen = 16.0f;
        const float gapLen = 4.5f;
        for (float x = x0; x < x1 - 2.0f; x += segLen + gapLen) {
            float xn = std::min(x + segLen, x1);
            if (xn - x < 3.0f) continue;
            float mx = 0.5f * (x + xn), mz = 0.5f * (z0 + z1);
            int cell = spatialCell(mx, mz);
            auto& conc = ctx.batcher.get(cell, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
            conc.setColor({0.95f, 0.94f, 0.91f}, 1.0f);
            conc.setUVScale(0.35f);
            conc.bevelBoxMinMax({x, 0.0f, z0}, {xn, h, z1}, 0.025f, false, 0.78f);
            ctx.addSolid({{x, 0.0f, z0}, {xn, h, z1}, SURF_CONCRETE});
            // Smooth roll-up apron ramps at both ends of each curb segment
            conc.bank({x - 0.85f, 0.0f, mz}, { 1.0f, 0.0f, 0.0f}, z1 - z0, 0.85f, h, true, false);
            conc.bank({xn + 0.85f, 0.0f, mz}, {-1.0f, 0.0f, 0.0f}, z1 - z0, 0.85f, h, true, false);
            ctx.addHF(x - 0.85f, z0, x, z1, HF_LINEAR_X, 0.0f, h, 0.0f, SURF_CONCRETE, false);
            ctx.addHF(xn, z0, xn + 0.85f, z1, HF_LINEAR_X, h, 0.0f, 0.0f, SURF_CONCRETE, false);
            // Road-facing grindable curb edge
            ctx.addEdge({{x, h + 0.01f, z0}, {xn, h + 0.01f, z0}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
            ctx.addEdge({{x, h + 0.01f, z1}, {xn, h + 0.01f, z1}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        }
    } else {
        const float segLen = 16.0f;
        const float gapLen = 4.5f;
        for (float z = z0; z < z1 - 2.0f; z += segLen + gapLen) {
            float zn = std::min(z + segLen, z1);
            if (zn - z < 3.0f) continue;
            float mx = 0.5f * (x0 + x1), mz = 0.5f * (z + zn);
            int cell = spatialCell(mx, mz);
            auto& conc = ctx.batcher.get(cell, MAT_CONCRETE_PLAZA, true, LOD_OBSTACLE);
            conc.setColor({0.95f, 0.94f, 0.91f}, 1.0f);
            conc.setUVScale(0.35f);
            conc.bevelBoxMinMax({x0, 0.0f, z}, {x1, h, zn}, 0.025f, false, 0.78f);
            ctx.addSolid({{x0, 0.0f, z}, {x1, h, zn}, SURF_CONCRETE});
            conc.bank({mx, 0.0f, z - 0.85f},  {0.0f, 0.0f,  1.0f}, x1 - x0, 0.85f, h, true, false);
            conc.bank({mx, 0.0f, zn + 0.85f}, {0.0f, 0.0f, -1.0f}, x1 - x0, 0.85f, h, true, false);
            ctx.addHF(x0, z - 0.85f, x1, z, HF_LINEAR_Z, 0.0f, h, 0.0f, SURF_CONCRETE, false);
            ctx.addHF(x0, zn, x1, zn + 0.85f, HF_LINEAR_Z, h, 0.0f, 0.0f, SURF_CONCRETE, false);
            ctx.addEdge({{x0, h + 0.01f, z}, {x0, h + 0.01f, zn}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
            ctx.addEdge({{x1, h + 0.01f, z}, {x1, h + 0.01f, zn}, {0, 1, 0}, EDGE_LEDGE, -1, -1});
        }
    }
}

void buildBaseGroundAndArterialRoads(WorldBuildContext& ctx) {
    // 1) 4m x 4m 64-cell landmass ground grid covering all non-ocean land across X[-400,+400] x Z[-320,+112]:
    //    - Core Varnhaven (X[-190,+190], Z[-150,+112]): MAT_CONCRETE_PLAZA
    //    - Outer Dam Valley, Foothills, Suburbs Yards & Coastal Benchlands: lush sunlit MAT_GRASS
    //    Skips ALL registered GroundCutouts (3 Core + 5 D7/D9 Pools) AND open ocean bays (D8 Harbor / D10 Bay)!
    constexpr float PLAZA_UV = 0.18f;
    constexpr float GRASS_UV = 0.32f;
    const float st = 4.0f;
    const float gx0 = World::WORLD_MIN_X; // -400.0
    const float gx1 = World::WORLD_MAX_X; // +400.0
    const float gz0 = World::WORLD_MIN_Z; // -320.0
    const float gz1 = WorldLayout::SEAWALL_Z;   // +112.0

    for (float x = gx0; x < gx1 - 0.1f; x += st) {
        float xNext = std::min(x + st, gx1);
        float mx = 0.5f * (x + xNext);
        for (float z = gz0; z < gz1 - 0.1f; z += st) {
            float zNext = std::min(z + st, gz1);
            float mz = 0.5f * (z + zNext);

            if (isOceanGroundSkip(mx, mz)) continue;

            // Skip recessed bowl/amphitheater/backyard-pool cutouts registered in WorldBuildContext
            bool cut = false;
            for (const auto& c : ctx.cutouts) {
                if (mx > c.x0 && mx < c.x1 && mz > c.z0 && mz < c.z1) {
                    cut = true;
                    break;
                }
            }
            if (cut) continue;

            const bool isNorthside = (mx >= -190.0f && mx <= 190.0f && mz >= -300.0f && mz <= -164.0f);
            const bool isCoreUrban = isNorthside ||
                (mx >= -190.0f && mx <= 190.0f && mz >= -150.0f && mz <= WorldLayout::SEAWALL_Z);
            int cell = spatialCell(mx, mz);
            // Quarry yard: worn, dusty asphalt instead of clean plaza concrete
            const bool isIndustrial =
                (mx >= WorldLayout::D4_QUARRY_X0 && mx <= WorldLayout::D4_QUARRY_X1 &&
                 mz >= WorldLayout::D4_QUARRY_Z0 && mz <= WorldLayout::D4_QUARRY_Z1);
            if (isCoreUrban) {
                auto& gnd = ctx.batcher.get(cell, isIndustrial ? MAT_ASPHALT : MAT_CONCRETE_PLAZA, false, LOD_MACRO);
                gnd.setColor(isIndustrial ? Vec3{1.45f, 1.36f, 1.22f} : Vec3{1.0f, 1.0f, 1.0f}, 1.0f);
                gnd.setUVScale(PLAZA_UV);
                Vec3 p0(x, 0.0f, z), p1(xNext, 0.0f, z), p2(xNext, 0.0f, zNext), p3(x, 0.0f, zNext);
                gnd.quadUV(p0, p3, p2, p1, {0, 1, 0},
                           {p0.x * PLAZA_UV, -p0.z * PLAZA_UV}, {p3.x * PLAZA_UV, -p3.z * PLAZA_UV},
                           {p2.x * PLAZA_UV, -p2.z * PLAZA_UV}, {p1.x * PLAZA_UV, -p1.z * PLAZA_UV});
            } else {
                auto& gnd = ctx.batcher.get(cell, MAT_GRASS, false, LOD_MACRO);
                gnd.setColor({0.80f, 0.85f, 0.68f}, 1.0f);
                gnd.setUVScale(GRASS_UV);
                Vec3 p0(x, 0.0f, z), p1(xNext, 0.0f, z), p2(xNext, 0.0f, zNext), p3(x, 0.0f, zNext);
                gnd.quadUV(p0, p3, p2, p1, {0, 1, 0},
                           {p0.x * GRASS_UV, -p0.z * GRASS_UV}, {p3.x * GRASS_UV, -p3.z * GRASS_UV},
                           {p2.x * GRASS_UV, -p2.z * GRASS_UV}, {p1.x * GRASS_UV, -p1.z * GRASS_UV});
            }
        }
    }

    // 2) Core & V4 Connecting Arterial Highways linking ALL 10 Varnhaven Districts seamlessly!
    //    Nano Banana MAT_ROAD_MARKED split cleanly around plain MAT_ASPHALT intersection boxes!

    // Oceanview Blvd (E-W Coastal Boulevard, Z = 78..92, extended flush to X = -190..+190 for D10 & D8!)
    emitMarkedRoadSegment(ctx.batcher, -190.0f, WorldLayout::OCEANVIEW_Z0,
                          WorldLayout::VARNHAVEN_AVE_X0, WorldLayout::OCEANVIEW_Z1, true);
    emitIntersectionBox(ctx.batcher, WorldLayout::VARNHAVEN_AVE_X0, WorldLayout::OCEANVIEW_Z0,
                        WorldLayout::VARNHAVEN_AVE_X1, WorldLayout::OCEANVIEW_Z1);
    emitMarkedRoadSegment(ctx.batcher, WorldLayout::VARNHAVEN_AVE_X1, WorldLayout::OCEANVIEW_Z0,
                          190.0f, WorldLayout::OCEANVIEW_Z1, true);

    // Varnhaven Ave (N-S West Downtown/University Ave, extended north to Foothill Blvd Z = -152!)
    emitMarkedRoadSegment(ctx.batcher, WorldLayout::VARNHAVEN_AVE_X0, -152.0f,
                          WorldLayout::VARNHAVEN_AVE_X1, WorldLayout::MEMORIAL_WAY_Z0, false);
    emitIntersectionBox(ctx.batcher, WorldLayout::VARNHAVEN_AVE_X0, WorldLayout::MEMORIAL_WAY_Z0,
                        WorldLayout::VARNHAVEN_AVE_X1, WorldLayout::MEMORIAL_WAY_Z1);
    emitMarkedRoadSegment(ctx.batcher, WorldLayout::VARNHAVEN_AVE_X0, WorldLayout::MEMORIAL_WAY_Z1,
                          WorldLayout::VARNHAVEN_AVE_X1, WorldLayout::OCEANVIEW_Z0, false);

    // Memorial Way (E-W Cross Street, Z = -64..-52)
    emitMarkedRoadSegment(ctx.batcher, WorldLayout::VARNHAVEN_AVE_X1, WorldLayout::MEMORIAL_WAY_Z0,
                          WorldLayout::INDUSTRIAL_DR_X0, WorldLayout::MEMORIAL_WAY_Z1, true);

    // Industrial Dr (N-S Quarry Road, extended north to Foothill Blvd Z = -152!)
    emitMarkedRoadSegment(ctx.batcher, WorldLayout::INDUSTRIAL_DR_X0, -152.0f,
                          WorldLayout::INDUSTRIAL_DR_X1, WorldLayout::MEMORIAL_WAY_Z0, false);
    emitIntersectionBox(ctx.batcher, WorldLayout::INDUSTRIAL_DR_X0, WorldLayout::MEMORIAL_WAY_Z0,
                        WorldLayout::INDUSTRIAL_DR_X1, WorldLayout::MEMORIAL_WAY_Z1);
    emitMarkedRoadSegment(ctx.batcher, WorldLayout::INDUSTRIAL_DR_X0, WorldLayout::MEMORIAL_WAY_Z1,
                          WorldLayout::INDUSTRIAL_DR_X1, 34.0f, false);

    // ---- V4 NEW CONNECTING HIGHWAYS (D7 Dam, D8 Harbor, D9 Suburbs & D10 Pelican Bridge!) ----
    // A) North Foothill Blvd (Z[-164, -152], X[-190, +190]): links D7 Dam East <-> D2 Uni <-> D9 Suburbs West!
    emitMarkedRoadSegment(ctx.batcher, -190.0f, -164.0f, WorldLayout::VARNHAVEN_AVE_X0, -152.0f, true);
    emitIntersectionBox(ctx.batcher, WorldLayout::VARNHAVEN_AVE_X0, -164.0f,
                        WorldLayout::VARNHAVEN_AVE_X1, -152.0f);
    emitMarkedRoadSegment(ctx.batcher, WorldLayout::VARNHAVEN_AVE_X1, -164.0f,
                          WorldLayout::INDUSTRIAL_DR_X0, -152.0f, true);
    emitIntersectionBox(ctx.batcher, WorldLayout::INDUSTRIAL_DR_X0, -164.0f,
                        WorldLayout::INDUSTRIAL_DR_X1, -152.0f);
    emitMarkedRoadSegment(ctx.batcher, WorldLayout::INDUSTRIAL_DR_X1, -164.0f, 176.0f, -152.0f, true);
    // Smooth flare intersection plaza tying Foothill Blvd (Z[-164,-152]) into D9 West (X=+190, Z[-154,-142])!
    emitIntersectionBox(ctx.batcher, 176.0f, -164.0f, 190.0f, -142.0f);

    // B) West Coastal Dam Road (D7 South X[-264,-250], Z=-150 -> Oceanview Blvd & D10 Pelican Bridge!)
    emitMarkedRoadSegment(ctx.batcher, -264.0f, -150.0f, -250.0f, 64.0f, false);
    emitIntersectionBox(ctx.batcher, -264.0f, 64.0f, -250.0f, 78.0f);
    emitMarkedRoadSegment(ctx.batcher, -250.0f, 64.0f, -204.0f, 78.0f, true);
    emitIntersectionBox(ctx.batcher, -204.0f, 64.0f, -186.0f, 92.0f);

    // C) East Bay Coastal Blvd (D9 South X[202,214], Z=-140 -> D4 Quarry -> D8 Industrial Harbor Wharf!)
    emitMarkedRoadSegment(ctx.batcher, 202.0f, -140.0f, 214.0f, WorldLayout::MEMORIAL_WAY_Z0, false);
    emitIntersectionBox(ctx.batcher, 202.0f, WorldLayout::MEMORIAL_WAY_Z0, 214.0f, WorldLayout::MEMORIAL_WAY_Z1);
    emitMarkedRoadSegment(ctx.batcher, 184.0f, WorldLayout::MEMORIAL_WAY_Z0, 202.0f, WorldLayout::MEMORIAL_WAY_Z1, true);
    emitMarkedRoadSegment(ctx.batcher, 202.0f, WorldLayout::MEMORIAL_WAY_Z1, 214.0f, 46.0f, false);
    emitIntersectionBox(ctx.batcher, 202.0f, 46.0f, 214.0f, 58.0f);
    emitMarkedRoadSegment(ctx.batcher, 186.0f, 46.0f, 202.0f, 58.0f, true);
    // Flush coastal quay apron tying East Bay Blvd & Oceanview Blvd directly into D8's 3 Wharf Entry Ramps at X=+190!
    emitIntersectionBox(ctx.batcher, 186.0f, 58.0f, 190.0f, 92.0f);

    // Scenic California coastal trees & streetlights lining the new V4 connecting highways (100% clear of D7-D10!)
    unsigned hSeed = 4040;
    for (float fx = -132.0f; fx <= 162.0f; fx += 28.0f) {
        if (std::fabs(fx + 92.0f) < 12.0f || std::fabs(fx - 88.0f) < 12.0f || std::fabs(fx - 16.0f) < 14.0f) continue;
        world_props::addDeciduousTree(ctx.batcher, -1, {fx, 0.0f, -171.0f}, 1.25f + randf(hSeed) * 0.35f, hSeed);
        world_props::addStreetlight(ctx.batcher, ctx.world, -1, {fx + 10.0f, 0.0f, -165.4f}, PI * 0.5f, 6.8f, false);
    }
    for (float wz = -134.0f; wz <= 50.0f; wz += 26.0f) {
        world_props::addDeciduousTree(ctx.batcher, -1, {-274.0f, 0.0f, wz}, 1.30f + randf(hSeed) * 0.35f, hSeed);
        world_props::addPalmTree(ctx.batcher, -1, {-243.5f, 0.0f, wz + 8.0f}, 10.2f + randf(hSeed) * 2.5f, 0.4f, 1.0f, hSeed);
    }
    for (float ez = -124.0f; ez <= 32.0f; ez += 26.0f) {
        if (std::fabs(ez + 58.0f) < 12.0f) continue;
        world_props::addPalmTree(ctx.batcher, -1, {218.5f, 0.0f, ez}, 10.5f + randf(hSeed) * 2.5f, 1.5f, 1.1f, hSeed);
    }

    // Parkway Promenade (pedestrian marble/travertine skate mall linking Downtown <-> Memorial Park!)
    for (float z = -52.0f; z < 78.0f - 0.1f; z += 26.0f) {
        float zn = std::min(z + 26.0f, 78.0f);
        int cell = spatialCell(4.0f, 0.5f * (z + zn));
        auto& mall = ctx.batcher.get(cell, MAT_MARBLE_PLAZA, false, LOD_MACRO);
        mall.setColor({0.98f, 0.96f, 0.92f}, 1.0f);
        mall.setUVScale(0.22f);
        mall.bevelBoxMinMax({WorldLayout::PARKWAY_X0, -0.02f, z},
                            {WorldLayout::PARKWAY_X1,  0.015f, zn}, 0.01f, false, 0.94f);
    }

    // Crisp painted crosswalks at every arterial intersection
    emitCrosswalk(ctx.batcher, -92.0f,   76.0f, 11.5f, false);
    emitCrosswalk(ctx.batcher, -84.0f,   85.0f, 12.5f, true);
    emitCrosswalk(ctx.batcher,   4.0f,   85.0f, 12.5f, true);
    emitCrosswalk(ctx.batcher,  88.0f,   85.0f, 12.5f, true);
    emitCrosswalk(ctx.batcher, -92.0f,  -58.0f, 11.5f, true);
    emitCrosswalk(ctx.batcher,   4.0f,  -58.0f, 11.5f, true);
    emitCrosswalk(ctx.batcher,  88.0f,  -58.0f, 11.5f, true);
    emitCrosswalk(ctx.batcher, -92.0f, -158.0f, 11.5f, true);
    emitCrosswalk(ctx.batcher,  88.0f, -158.0f, 11.5f, true);

    // Raised 0.14m sidewalks w/ flush curb-cut ramps flanking core arterial corridors (skipping Hill Bomb merge at Z[54,78]!)
    emitSidewalkCurbLine(ctx, -84.0f, -4.0f,  76.2f,  77.8f, true);   // Downtown south curb
    emitSidewalkCurbLine(ctx,  12.0f, 48.0f,  76.2f,  77.8f, true);   // Memorial south curb
    emitSidewalkCurbLine(ctx, -84.0f, -4.0f, -53.8f, -52.2f, true);   // Downtown north curb
    emitSidewalkCurbLine(ctx,  12.0f, 80.0f, -53.8f, -52.2f, true);   // Memorial north curb
    emitSidewalkCurbLine(ctx, -85.8f, -84.2f, -48.0f, 52.0f, false);  // Downtown west curb along Varnhaven Ave
    emitSidewalkCurbLine(ctx,  80.2f,  81.8f, -48.0f, 30.0f, false);  // Memorial east curb along Industrial Dr

    // Low architectural concrete perimeter retaining curbs ONLY along the true outer 800m x 640m land edges
    // (ALL inner borders between Core D1-D6 and outer D7-D10 remain 100% open & rideable!)
    const float pStep = 40.0f;
    for (float x = -400.0f; x < 400.0f - 0.1f; x += pStep) {
        float xn = std::min(x + pStep, 400.0f);
        int cell = spatialCell(0.5f * (x + xn), -319.5f);
        auto& pw = ctx.batcher.get(cell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
        pw.setColor({0.88f, 0.87f, 0.84f}, 1.0f);
        pw.setUVScale(0.32f);
        pw.bevelBoxMinMax({x, 0.0f, -320.8f}, {xn, 0.90f, -319.6f}, 0.04f, false, 0.72f);
    }
    for (float z = -320.0f; z < 80.0f - 0.1f; z += pStep) {
        float zn = std::min(z + pStep, 80.0f);
        int cW = spatialCell(-399.5f, 0.5f * (z + zn));
        auto& pwW = ctx.batcher.get(cW, MAT_ARCH_CONCRETE, true, LOD_MACRO);
        pwW.setColor({0.88f, 0.87f, 0.84f}, 1.0f);
        pwW.setUVScale(0.32f);
        pwW.bevelBoxMinMax({-400.8f, 0.0f, z}, {-399.6f, 0.90f, zn}, 0.04f, false, 0.72f);
    }
    for (float z = -320.0f; z < -140.0f - 0.1f; z += pStep) {
        float zn = std::min(z + pStep, -140.0f);
        int cE = spatialCell(399.5f, 0.5f * (z + zn));
        auto& pwE = ctx.batcher.get(cE, MAT_ARCH_CONCRETE, true, LOD_MACRO);
        pwE.setColor({0.88f, 0.87f, 0.84f}, 1.0f);
        pwE.setUVScale(0.32f);
        pwE.bevelBoxMinMax({399.6f, 0.0f, z}, {400.8f, 0.90f, zn}, 0.04f, false, 0.72f);
    }
}

} // namespace

// ============================================================================
// LIFECYCLE
// ============================================================================

void World::destroy() {
    for (auto& b : m_batches) b.mesh.destroy();
    for (auto& b : m_waterBatches) b.mesh.destroy();
    for (auto& b : m_dynamicPropBatches) b.mesh.destroy();
    if (m_shoreTex) glDeleteTextures(1, &m_shoreTex);
    m_shoreTex = 0;
    m_batches.clear();
    m_waterBatches.clear();
    m_dynamicPropBatches.clear();
    m_dynamicProps.clear();
    m_solids.clear();
    m_basins.clear();
    m_seats.clear();
    m_edges.clear();
    m_gaps.clear();
    m_streetSpots.clear();
    m_warps.clear();
    m_floodlights.clear();
    m_trafficLanes.clear();
    m_aiSkaterPaths.clear();
    m_deathraceGates.clear();
    m_reverbZones.clear();
    m_secretSpots.clear();
    m_staticSolidCount = 0;
    m_staticEdgeCount = 0;
    m_staticFieldCount = 0;
    if (m_spatial) {
        delete m_spatial;
        m_spatial = nullptr;
    }
}

// ============================================================================
// DISTRICT IDENTIFICATION (DISTRICTS 1..10)
// ============================================================================

int World::districtIndexAt(float x, float z) const {
    // Outer V4 Districts 7..10 cleanly outside Core X[-190,+190], Z[-150,+150]
    if (x < -190.0f && z >= 78.0f) return 9;          // District 10: Coastal Bridge & Pelican Skate Island
    if (x < -190.0f && z <= -148.0f) return 6;        // District 7:  Varnhaven Dam & 38m Spillway
    if (x >  190.0f && z >= 58.0f) return 7;          // District 8:  Industrial Harbor & Drydock
    if (x >  190.0f && z <= -138.0f) return 8;        // District 9:  Sunset Suburbs & Backyard Pools
    // Connecting highway corridors bridging Core <-> Outer Districts
    if (z < -152.0f) {
        if (x < -80.0f) return 6;                     // West Foothill Blvd -> Varnhaven Dam
        if (x >  80.0f) return 8;                     // East Foothill Blvd -> Sunset Suburbs
        return 1;                                     // North-center Storm Tunnel / University hills
    }
    if (x < -190.0f) return (z < -40.0f) ? 6 : 5;     // West Coastal Dam Road -> Dam / Observatory
    if (x >  190.0f) return (z < -40.0f) ? 8 : 7;     // East Bay Coastal Blvd -> Suburbs / Harbor

    // Core Districts 1..6 (exact preserved boundaries!)
    if (z >= 77.0f) return 4;                         // District 5: Waterfront Boardwalk, Pier & Marina
    if (x <= -96.0f) return 5;                        // District 6: Observatory Hill Downhill Hill Bomb
    if (z <= -58.0f && x <= 88.0f) return 1;          // District 2: University District & Concrete Ditch
    if (x >= 88.0f || (x >= 50.0f && z >= 34.0f)) return 3; // District 4: Industrial Quarry & Mega Park
    if (x >= 4.0f) return 2;                          // District 3: Varnhaven Kettle Bowls & Pools
    return 0;                                         // District 1: Downtown Varnhaven Plaza & Civic Center
}

const char* World::districtAt(float x, float z) const {
    static const char* kNames[World::DISTRICT_COUNT] = {
        "DOWNTOWN VARNHAVEN",
        "UNIVERSITY & THE DITCH",
        "KETTLE BOWLS",
        "QUARRY YARD",
        "WATERFRONT & PIER",
        "OBSERVATORY HILL",
        "VARNHAVEN DAM",
        "HARBOR & DRYDOCK",
        "SUNSET SUBURBS",
        "PELICAN SKATE ISLAND"
    };
    int idx = districtIndexAt(x, z);
    if (idx < 0 || idx >= World::DISTRICT_COUNT) idx = 0;
    return kNames[idx];
}

// ============================================================================
// O(1) SPATIAL SURFACE, COLLISION, RAYCAST & GRIND QUERIES
// ============================================================================

SupportInfo World::supportInfo(float x, float z, float refY) const {
    SupportInfo info;
    info.normal = {0.0f, 1.0f, 0.0f};
    info.onRamp = false;
    info.onBowl = false;

    const bool inCutout = (m_spatial != nullptr) && m_spatial->isInsideCutout(x, z);
    bool hitRecessed = false;

    if (inCutout) {
        // Recessed basin/pool/amphitheater region: allow sub-zero bowls, ramps & steps to win!
        info.y = -16.0f;
        info.surf = SURF_CONCRETE;
    } else if (isOpenOceanRegion(x, z)) {
        // Open Pacific Ocean bays: ocean surface (-0.65m) unless supported above by Pier, Beach, D8 Wharf/Drydock, or D10 Bridge/Island!
        info.y = m_oceanY;
        info.surf = SURF_CONCRETE;
    } else if (isAsphaltSurface(x, z)) {
        info.y = 0.012f;
        info.surf = SURF_ASPHALT;
    } else {
        info.y = 0.0f;
        info.surf = SURF_CONCRETE;
    }

    if (!m_spatial) return info;

    // 1) Multi-Bowl analytic surfaces (O(1) spatial lookup)
    m_spatial->bowlsGrid.queryPoint(x, z, [&](int bIdx) {
        const auto& bowl = m_spatial->bowls[(size_t)bIdx];
        float by = 0.0f;
        Vec3 bn{0, 1, 0};
        bool onWall = false;
        if (bowl.eval(x, z, by, bn, onWall)) {
            if (!hitRecessed || by > info.y) {
                info.y = by;
                info.normal = bn;
                info.surf = bowl.surf;
                info.onBowl = true;
                info.onRamp = onWall;
                hitRecessed = true;
            }
        }
    });

    // 2) Solid boxes (allow riding on top when <= refY + STEP; enables overpasses & bridges!)
    m_spatial->solidsGrid.queryPoint(x, z, [&](int sIdx) {
        const auto& b = m_solids[(size_t)sIdx];
        if (x >= b.mn.x && x <= b.mx.x && z >= b.mn.z && z <= b.mx.z) {
            if (b.mx.y <= refY + STEP && b.mx.y > info.y) {
                info.y = b.mx.y;
                info.normal = {0.0f, 1.0f, 0.0f};
                info.surf = b.surf;
                info.onRamp = false;
                info.onBowl = false;
                hitRecessed = true;
            }
        }
    });

    // 3) Analytic height fields (ramps, kickers, mega-ramp, volcanos, culverts, channel saddles)
    m_spatial->fieldsGrid.queryPoint(x, z, [&](int fIdx) {
        const auto& f = m_spatial->fields[(size_t)fIdx];
        float fy = -1e9f;
        Vec3 fn{0, 1, 0};
        if (f.eval(x, z, fy, fn)) {
            float tol = f.steep ? 1.35f : (STEP + 0.15f);
            if (fy <= refY + tol && fy > info.y) {
                info.y = fy;
                info.normal = fn;
                info.surf = f.surf;
                info.onRamp = true;
                info.onBowl = false;
                hitRecessed = true;
            }
        }
    });

    // 4) Continuous banked spline highways (Observatory Hill) & curved concrete ditch (Spillway)
    float bestRibbonY = -1e9f;
    float bestRibbonLat = 1e9f;
    Vec3 bestRibbonN{0, 1, 0};
    SurfaceType bestRibbonSurf = SURF_CONCRETE;
    bool bestRibbonWall = false;
    bool bestRibbonDitch = false;
    bool foundRibbon = false;

    m_spatial->ribbonsGrid.queryPoint(x, z, [&](int refIdx) {
        const auto& ref = m_spatial->ribbonSegRefs[(size_t)refIdx];
        const auto& rib = m_spatial->ribbons[(size_t)ref.ribbonIdx];
        float ry = 0.0f, absLat = 0.0f;
        Vec3 rn{0, 1, 0};
        bool onW = false;
        if (rib.evalSegment(ref.segIdx, x, z, ry, rn, onW, absLat)) {
            const float tol = rib.alwaysOnRamp ? 1.55f : STEP;
            if (ry <= refY + tol) {
                // Prefer higher ribbon surface when distinct, or closest-to-centerline on tight curve overlap
                if (!foundRibbon || ry > bestRibbonY + 0.25f ||
                    (std::fabs(ry - bestRibbonY) <= 0.25f && absLat < bestRibbonLat)) {
                    foundRibbon = true;
                    bestRibbonY = ry;
                    bestRibbonLat = absLat;
                    bestRibbonN = rn;
                    bestRibbonSurf = rib.surf;
                    bestRibbonWall = onW;
                    bestRibbonDitch = rib.isDitch;
                }
            }
        }
    });

    if (foundRibbon && bestRibbonY > info.y) {
        info.y = bestRibbonY;
        info.normal = bestRibbonN;
        info.surf = bestRibbonSurf;
        info.onRamp = bestRibbonWall;
        info.onBowl = bestRibbonDitch && (bestRibbonN.y < 0.94f);
        hitRecessed = true;
    }

    // Cutout perimeter surround deck (flat concrete between bowl rim and 4m cutout box)
    if (inCutout && !hitRecessed) {
        info.y = 0.0f;
        info.normal = {0.0f, 1.0f, 0.0f};
        info.surf = SURF_CONCRETE;
        info.onRamp = false;
        info.onBowl = false;
    }

    return info;
}

float World::supportHeight(float x, float z, float refY) const {
    return supportInfo(x, z, refY).y;
}

Vec3 World::supportNormal(float x, float z, float refY) const {
    return supportInfo(x, z, refY).normal;
}

SurfaceType World::supportSurface(float x, float z, float refY) const {
    return supportInfo(x, z, refY).surf;
}

WallHit World::collideSphere(Vec3& pos, Vec3& vel, float radius) const {
    WallHit best;
    const float r = std::max(radius, 0.05f);

    auto testSolid = [&](const SolidBox& b) {
        if (pos.y + r * 0.6f <= b.mn.y || pos.y >= b.mx.y - STEP) return;

        float cx = clampf(pos.x, b.mn.x, b.mx.x);
        float cz = clampf(pos.z, b.mn.z, b.mx.z);
        float dx = pos.x - cx;
        float dz = pos.z - cz;
        float d2 = dx * dx + dz * dz;
        if (d2 >= r * r) return;

        Vec3 n{0, 0, 0};
        float pen = 0.0f;
        if (d2 > 1e-8f) {
            float d = std::sqrt(d2);
            n = {dx / d, 0.0f, dz / d};
            pen = r - d;
            pos.x += n.x * pen;
            pos.z += n.z * pen;
        } else {
            float px0 = pos.x - (b.mn.x - r);
            float px1 = (b.mx.x + r) - pos.x;
            float pz0 = pos.z - (b.mn.z - r);
            float pz1 = (b.mx.z + r) - pos.z;
            float m = std::min(std::min(px0, px1), std::min(pz0, pz1));
            if (m == px0)      { pos.x = b.mn.x - r; n = {-1, 0, 0}; }
            else if (m == px1) { pos.x = b.mx.x + r; n = { 1, 0, 0}; }
            else if (m == pz0) { pos.z = b.mn.z - r; n = { 0, 0,-1}; }
            else               { pos.z = b.mx.z + r; n = { 0, 0, 1}; }
            pen = m;
        }

        float vn = vel.dot(n);
        if (vn < 0.0f) vel -= n * vn;

        if (!best.hit || pen > best.dist) {
            best.hit = true;
            best.pos = {cx, pos.y, cz};
            best.normal = n;
            best.dist = pen;
            best.surf = b.surf;
        }
    };

    if (m_spatial) {
        m_spatial->solidsGrid.queryAABB(pos.x - r - 0.1f, pos.z - r - 0.1f,
                                        pos.x + r + 0.1f, pos.z + r + 0.1f,
                                        [&](int sIdx) { testSolid(m_solids[(size_t)sIdx]); });
    } else {
        for (const auto& b : m_solids) testSolid(b);
    }

    auto clampBound = [&](float val, float limit, bool isMin, const Vec3& n) {
        if ((isMin && val < limit) || (!isMin && val > limit)) {
            float pen = std::fabs(limit - val);
            if (n.x != 0.0f) pos.x = limit;
            if (n.z != 0.0f) pos.z = limit;
            float vn = vel.dot(n);
            if (vn < 0.0f) vel -= n * vn;
            if (!best.hit || pen > best.dist) {
                best.hit = true;
                best.pos = pos;
                best.normal = n;
                best.dist = pen;
                best.surf = SURF_CONCRETE;
            }
        }
    };
    clampBound(pos.x, m_minX + r, true,  { 1, 0, 0});
    clampBound(pos.x, m_maxX - r, false, {-1, 0, 0});
    clampBound(pos.z, m_minZ + r, true,  { 0, 0, 1});
    clampBound(pos.z, m_maxZ - r, false, { 0, 0,-1});

    return best;
}

bool World::collideWalls(Vec3& pos, Vec3& vel, Vec3* outNormal) const {
    WallHit h = collideSphere(pos, vel, 0.28f);
    if (h.hit && outNormal) *outNormal = h.normal;
    return h.hit;
}

WallHit World::raycast(const Vec3& a, const Vec3& b) const {
    WallHit best;
    Vec3 d = b - a;
    float len = d.len();
    if (len < 1e-6f) return best;
    Vec3 dir = d / len;
    float bestT = len;

    // 1) O(1) 2D Amanatides-Woo DDA raycast against solid boxes
    auto testSolidRay = [&](const SolidBox& s) {
        float t = 0.0f;
        Vec3 n{0, 1, 0};
        if (rayAABB(a, dir, AABB(s.mn, s.mx), bestT, t, n)) {
            if (t >= 0.0f && t < bestT) {
                bestT = t;
                best.hit = true;
                best.dist = t;
                best.pos = a + dir * t;
                best.normal = n;
                best.surf = s.surf;
            }
        }
    };

    if (m_spatial) {
        m_spatial->solidsGrid.queryRay(a, dir, len, [&](int sIdx) {
            testSolidRay(m_solids[(size_t)sIdx]);
        });
    } else {
        for (const auto& s : m_solids) testSolidRay(s);
    }

    // 2) World boundary planes
    auto testPlane = [&](float o, float rd, float planeVal, const Vec3& n) {
        if (std::fabs(rd) < 1e-6f) return;
        float t = (planeVal - o) / rd;
        if (t > 1e-4f && t < bestT) {
            bestT = t;
            best.hit = true;
            best.dist = t;
            best.pos = a + dir * t;
            best.normal = n;
            best.surf = SURF_CONCRETE;
        }
    };
    testPlane(a.x, dir.x, m_minX, { 1, 0, 0});
    testPlane(a.x, dir.x, m_maxX, {-1, 0, 0});
    testPlane(a.z, dir.z, m_minZ, { 0, 0, 1});
    testPlane(a.z, dir.z, m_maxZ, { 0, 0,-1});

    // 3) Sampled analytic ground/bowl/ribbon check with 4-step bisection
    const int steps = 16;
    float prevT = 0.0f;
    for (int i = 1; i <= steps; ++i) {
        float t = (i / (float)steps) * bestT;
        Vec3 p = a + dir * t;
        SupportInfo si = supportInfo(p.x, p.z, p.y + 0.6f);
        if (p.y < si.y) {
            float lo = prevT, hi = t;
            for (int k = 0; k < 4; ++k) {
                float mid = 0.5f * (lo + hi);
                Vec3 pm = a + dir * mid;
                if (pm.y < supportInfo(pm.x, pm.z, pm.y + 0.6f).y) hi = mid;
                else lo = mid;
            }
            Vec3 ph = a + dir * hi;
            SupportInfo sih = supportInfo(ph.x, ph.z, ph.y + 0.6f);
            bestT = hi;
            best.hit = true;
            best.dist = hi;
            best.pos = {ph.x, sih.y, ph.z};
            best.normal = sih.normal;
            best.surf = sih.surf;
            break;
        }
        prevT = t;
    }

    return best;
}

int World::findNearestGrind(const Vec3& p, float maxDist, int excludeEdge) const {
    int best = -1;
    float bestScore = 1e9f;

    auto testEdge = [&](int idx) {
        if (idx == excludeEdge) return;
        const auto& e = m_edges[(size_t)idx];
        Vec3 ab = e.b - e.a;
        float ab2 = ab.len2();
        float t = (ab2 > 1e-6f) ? clampf((p - e.a).dot(ab) / ab2, 0.0f, 1.0f) : 0.0f;
        Vec3 c = e.a + ab * t;
        float dxz = std::hypot(p.x - c.x, p.z - c.z);
        float dy  = p.y - c.y;
        float absDy = std::fabs(dy);
        float dist = std::hypot(dxz, absDy);

        float lim = (e.type == EDGE_COPING) ? (maxDist * 1.15f) : maxDist;
        if (dist <= lim && dy >= -0.50f && dy <= lim + 0.15f) {
            float score = dxz + absDy * 0.85f;
            if (score < bestScore) {
                bestScore = score;
                best = idx;
            }
        }
    };

    if (m_spatial) {
        float reach = maxDist * 1.25f + 0.25f;
        m_spatial->edgesGrid.queryAABB(p.x - reach, p.z - reach, p.x + reach, p.z + reach, testEdge);
    } else {
        for (size_t i = 0; i < m_edges.size(); ++i) testEdge((int)i);
    }

    return best;
}

// ============================================================================
// V3 LIVE KANTSTEIN OBJECT DROPPER (addDynamicProp / clearDynamicProps)
// ============================================================================

void World::addDynamicProp(int kind, Vec3 pos, float yaw, const MaterialLibrary& mats) {
    if (!m_spatial) return;
    if ((int)m_dynamicProps.size() >= MAX_DYNAMIC_PROPS) return;

    kind = ((kind % 5) + 5) % 5;

    const Vec3 fwd   = fwdFromYaw(yaw);
    const Vec3 right = rightFromYaw(yaw);
    const Vec3 up(0.0f, 1.0f, 0.0f);
    auto pt = [&](float lx, float ly, float lz) -> Vec3 {
        return pos + fwd * lx + up * ly + right * lz;
    };

    const uint8_t cellId = (uint8_t)spatialCell(pos.x, pos.z);
    auto emitBatch = [&](MeshBuilder& mb, MatId matId) {
        if (mb.empty()) return;
        DrawBatch batch;
        batch.matId = matId;
        batch.mat = mats.get(matId);
        batch.castShadow = true;
        batch.castShadowFar = true;
        batch.mat.castShadow = true;
        batch.lodTier = (uint8_t)LOD_OBSTACLE;
        batch.cellId = cellId;
        batch.model = Mat4::identity();
        batch.mesh = mb.build();
        batch.worldBounds = batch.mesh.bounds;
        m_dynamicPropBatches.push_back(std::move(batch));
    };

    auto addDynamicEdgeChain = [&](const std::vector<Vec3>& pts, const Vec3& norm, EdgeType type) {
        if (pts.size() < 2) return;
        int base = (int)m_edges.size();
        int cnt  = (int)pts.size() - 1;
        for (int i = 0; i < cnt; i++) {
            int prev = (i > 0) ? (base + i - 1) : -1;
            int next = (i + 1 < cnt) ? (base + i + 1) : -1;
            addEdge({pts[(size_t)i], pts[(size_t)(i + 1)], norm, type, prev, next});
        }
    };

    switch (kind) {
    case 0: {
        // 0 = Kicker: L=3.40m (x in [-1.70, +1.70]), W=3.20m (z in [-1.60, +1.60]), H=0.95m
        constexpr float L = 3.40f, W = 3.20f, H = 0.95f;
        MeshBuilder skW, yel, chrom;
        skW.setColor({0.98f, 0.95f, 0.89f}, 1.0f);
        skW.setUVScale(0.40f);
        skW.curvedRampProfile(pt(-L * 0.5f, 0.0f, 0.0f), fwd, W, L, 12,
            [&](float u, float& outY, float& outSlope) {
                outY = H * (0.35f * u + 0.65f * u * u);
                outSlope = H * (0.35f + 1.30f * u) / L;
            }, true, false, true, pos.y);

        // Bright yellow launch lip stripe & brushed entry coping plate
        yel.setColor({1.0f, 0.90f, 0.22f}, 1.0f);
        Vec3 lipA = pt(L * 0.5f - 0.20f, H * (0.35f * 0.94f + 0.65f * 0.94f * 0.94f) + 0.012f, -W * 0.5f);
        Vec3 lipB = pt(L * 0.5f - 0.20f, H * (0.35f * 0.94f + 0.65f * 0.94f * 0.94f) + 0.012f,  W * 0.5f);
        Vec3 lipC = pt(L * 0.5f,         H + 0.012f,                                            W * 0.5f);
        Vec3 lipD = pt(L * 0.5f,         H + 0.012f,                                           -W * 0.5f);
        yel.quad(lipA, lipB, lipC, lipD, (up - fwd * 0.45f).normalized());

        chrom.setColor({0.92f, 0.94f, 0.97f}, 1.0f);
        chrom.orientedBox(pt(-L * 0.5f + 0.09f, 0.014f, 0.0f), fwd, up, right,
                          {0.10f, 0.012f, W * 0.495f}, false, 0.92f);

        emitBatch(skW, MAT_SKATELITE);
        emitBatch(yel, MAT_CURB_YELLOW);
        emitBatch(chrom, MAT_METAL_CHROME);

        // Rotated analytic SplineRibbon collision matching curvedRampProfile to <1mm!
        SplineRibbon rib;
        rib.surf = SURF_WOOD;
        rib.alwaysOnRamp = true;
        rib.isDitch = false;
        const int nNodes = 11;
        rib.nodes.reserve(nNodes);
        for (int i = 0; i < nNodes; i++) {
            float u = i / (float)(nNodes - 1);
            SplineRibbonNode nd;
            nd.pos = pt(lerpf(-L * 0.5f, L * 0.5f, u), H * (0.35f * u + 0.65f * u * u), 0.0f);
            nd.halfWidth = W * 0.5f;
            rib.nodes.push_back(nd);
        }
        rib.finalize();
        m_spatial->ribbons.push_back(std::move(rib));

        // Compact backing solids strictly beneath rear wall (prevents clipping from behind!)
        for (float sz : {-0.85f, 0.0f, 0.85f}) {
            Vec3 bp = pt(L * 0.5f - 0.48f, 0.0f, sz);
            addSolid({{bp.x - 0.44f, pos.y, bp.z - 0.44f},
                      {bp.x + 0.44f, pos.y + 0.56f, bp.z + 0.44f}, SURF_WOOD});
        }
        break;
    }
    case 1: {
        // 1 = Quarterpipe: x in [-1.85, +1.85], run=2.60m (k=0.945), deck=1.10m, W=4.20m, H=1.75m
        constexpr float run = 2.60f, deckD = 1.10f, W = 4.20f, H = 1.75f, k = 0.945f;
        constexpr float xFoot = -1.85f, xLip = 0.75f, xBack = 1.85f;
        MeshBuilder skW, chrom;
        skW.setColor({0.98f, 0.95f, 0.89f}, 1.0f);
        skW.setUVScale(0.36f);
        skW.quarterPipe(pt(xFoot, 0.0f, 0.0f), fwd, W, run, H, 16, k, deckD, true, true);

        chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        chrom.setUVScale(1.0f);
        Vec3 copA = pt(xLip, H + 0.035f, -W * 0.5f);
        Vec3 copB = pt(xLip, H + 0.035f,  W * 0.5f);
        chrom.cylinder(copA, copB, 0.045f, 10, true);

        emitBatch(skW, MAT_SKATELITE);
        emitBatch(chrom, MAT_METAL_CHROME);

        // Continuous rotated SplineRibbon for curved transition + flat top deck!
        SplineRibbon rib;
        rib.surf = SURF_WOOD;
        rib.alwaysOnRamp = true;
        rib.isDitch = false;
        const int trSegs = 12;
        const float denom = 1.0f - std::sqrt(1.0f - k * k);
        rib.nodes.reserve(trSegs + 3);
        for (int i = 0; i <= trSegs; i++) {
            float u = i / (float)trSegs;
            float s = k * u;
            float rt = std::sqrt(std::max(1e-5f, 1.0f - s * s));
            float y = H * (1.0f - rt) / denom;
            SplineRibbonNode nd;
            nd.pos = pt(lerpf(xFoot, xLip, u), y, 0.0f);
            nd.halfWidth = W * 0.5f;
            rib.nodes.push_back(nd);
        }
        {
            SplineRibbonNode ndMid, ndBack;
            ndMid.pos = pt(0.5f * (xLip + xBack), H, 0.0f);
            ndMid.halfWidth = W * 0.5f;
            ndBack.pos = pt(xBack, H, 0.0f);
            ndBack.halfWidth = W * 0.5f;
            rib.nodes.push_back(ndMid);
            rib.nodes.push_back(ndBack);
        }
        rib.finalize();
        m_spatial->ribbons.push_back(std::move(rib));

        // Coping grind edge + rear deck blocking solids strictly inside deck footprint
        addEdge({copA + Vec3(0, 0.01f, 0), copB + Vec3(0, 0.01f, 0),
                 (up * 0.92f - fwd * 0.39f).normalized(), EDGE_COPING, -1, -1});
        for (float sz : {-1.45f, -0.48f, 0.48f, 1.45f}) {
            Vec3 bp = pt(xLip + deckD * 0.52f, 0.0f, sz);
            addSolid({{bp.x - 0.48f, pos.y, bp.z - 0.48f},
                      {bp.x + 0.48f, pos.y + H - 0.15f, bp.z + 0.48f}, SURF_WOOD});
        }
        break;
    }
    case 2: {
        // 2 = Flatbar Rail: L=4.80m (x in [-2.40, +2.40]), rail at y=0.48m
        constexpr float halfL = 2.40f, H = 0.48f;
        MeshBuilder chrom;
        chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        chrom.setUVScale(1.0f);
        Vec3 rA = pt(-halfL, H, 0.0f);
        Vec3 rB = pt( halfL, H, 0.0f);
        chrom.tubeRail(rA, rB, 0.042f, pos.y, pos.y, 1, 12, true, true);
        emitBatch(chrom, MAT_METAL_CHROME);

        addEdge({rA + Vec3(0, 0.01f, 0), rB + Vec3(0, 0.01f, 0), up, EDGE_RAIL, -1, -1});
        break;
    }
    case 3: {
        // 3 = Waxed Ledge: L=4.40m (x in [-2.20, +2.20]), W=1.20m (z in [-0.60, +0.60]), H=0.50m
        constexpr float halfL = 2.20f, halfW = 0.60f, H = 0.50f;
        MeshBuilder conc, chrom, yel;
        conc.setColor({0.96f, 0.95f, 0.92f}, 1.0f);
        conc.setUVScale(0.45f);
        conc.orientedBox(pt(0.0f, H * 0.5f, 0.0f), fwd, up, right, {halfL, H * 0.5f, halfW}, false, 0.72f);

        // Chrome angle-iron coping on all 4 top rims + yellow skate-wax highlight stripe
        chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        chrom.orientedBox(pt(0.0f, H + 0.004f,  halfW - 0.012f), fwd, up, right, {halfL + 0.005f, 0.010f, 0.022f}, false, 0.96f);
        chrom.orientedBox(pt(0.0f, H + 0.004f, -halfW + 0.012f), fwd, up, right, {halfL + 0.005f, 0.010f, 0.022f}, false, 0.96f);
        chrom.orientedBox(pt(-halfL + 0.012f, H + 0.004f, 0.0f), fwd, up, right, {0.022f, 0.010f, halfW}, false, 0.96f);
        chrom.orientedBox(pt( halfL - 0.012f, H + 0.004f, 0.0f), fwd, up, right, {0.022f, 0.010f, halfW}, false, 0.96f);

        yel.setColor({0.98f, 0.88f, 0.26f}, 1.0f);
        yel.orientedBox(pt(0.0f, H - 0.055f,  halfW + 0.004f), fwd, up, right, {halfL, 0.045f, 0.006f}, false, 0.92f);
        yel.orientedBox(pt(0.0f, H - 0.055f, -halfW - 0.004f), fwd, up, right, {halfL, 0.045f, 0.006f}, false, 0.92f);

        emitBatch(conc, MAT_CONCRETE_PLAZA);
        emitBatch(chrom, MAT_METAL_CHROME);
        emitBatch(yel, MAT_CURB_YELLOW);

        // Exact rotated flat top deck via non-ramp SplineRibbon (uses STEP tolerance -> must ollie onto!)
        SplineRibbon deck;
        deck.surf = SURF_CONCRETE;
        deck.alwaysOnRamp = false;
        deck.isDitch = false;
        SplineRibbonNode n0, n1;
        n0.pos = pt(-halfL, H, 0.0f); n0.halfWidth = halfW;
        n1.pos = pt( halfL, H, 0.0f); n1.halfWidth = halfW;
        deck.nodes = {n0, n1};
        deck.finalize();
        m_spatial->ribbons.push_back(std::move(deck));

        // 4 tight overlapping centerline solids strictly inside rotated box for crisp side wall bumps
        for (int i = 0; i < 4; i++) {
            float sx = lerpf(-halfL + 0.55f, halfL - 0.55f, i / 3.0f);
            Vec3 bp = pt(sx, 0.0f, 0.0f);
            addSolid({{bp.x - 0.52f, pos.y, bp.z - 0.52f},
                      {bp.x + 0.52f, pos.y + H - 0.01f, bp.z + 0.52f}, SURF_CONCRETE});
        }
        // 4 perimeter grind edges
        float ey = H + 0.012f;
        addEdge({pt(-halfL, ey,  halfW), pt( halfL, ey,  halfW), up, EDGE_LEDGE, -1, -1});
        addEdge({pt(-halfL, ey, -halfW), pt( halfL, ey, -halfW), up, EDGE_LEDGE, -1, -1});
        addEdge({pt(-halfL, ey, -halfW), pt(-halfL, ey,  halfW), up, EDGE_LEDGE, -1, -1});
        addEdge({pt( halfL, ey, -halfW), pt( halfL, ey,  halfW), up, EDGE_LEDGE, -1, -1});
        break;
    }
    case 4: {
        // 4 = A-Frame Funbox: L=6.80m ([-3.40,-1.20] ramp, [-1.20,+1.20] deck, [+1.20,+3.40] ramp),
        //     W=3.40m (z in [-1.70,+1.70]), H=0.85m + up-flat-down side rail at z=+1.45!
        constexpr float xOut = 3.40f, xDeck = 1.20f, halfW = 1.70f, H = 0.85f;
        constexpr float railZ = 1.45f, railLift = 0.34f;
        MeshBuilder skW, chrom;
        skW.setColor({0.98f, 0.95f, 0.89f}, 1.0f);
        skW.setUVScale(0.38f);
        // Opposing smooth approach banks + flat center deck box
        skW.bank(pt(-xOut, 0.0f, 0.0f),  fwd, halfW * 2.0f, xOut - xDeck, H, true, false);
        skW.bank(pt( xOut, 0.0f, 0.0f), -fwd, halfW * 2.0f, xOut - xDeck, H, true, false);
        skW.orientedBox(pt(0.0f, H * 0.5f, 0.0f), fwd, up, right, {xDeck, H * 0.5f, halfW}, false, 0.74f);

        // Chrome flat deck coping along -Z side + 3-segment up-flat-down hubba rail along +Z side!
        chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
        chrom.setUVScale(1.0f);
        chrom.orientedBox(pt(0.0f, H + 0.005f, -halfW + 0.015f), fwd, up, right,
                          {xDeck + 0.01f, 0.012f, 0.025f}, false, 0.96f);

        Vec3 r0 = pt(-xOut + 0.25f, H * (0.25f / (xOut - xDeck)) + railLift, railZ);
        Vec3 r1 = pt(-xDeck,        H + railLift,                            railZ);
        Vec3 r2 = pt( xDeck,        H + railLift,                            railZ);
        Vec3 r3 = pt( xOut - 0.25f, H * (0.25f / (xOut - xDeck)) + railLift, railZ);
        float footEnd = pos.y + H * (0.25f / (xOut - xDeck));
        chrom.tubeRail(r0, r1, 0.040f, footEnd, pos.y + H, 0, 10, true, false);
        chrom.tubeRail(r1, r2, 0.040f, pos.y + H, pos.y + H, 0, 10, true, true);
        chrom.tubeRail(r2, r3, 0.040f, pos.y + H, footEnd, 0, 10, false, true);

        emitBatch(skW, MAT_SKATELITE);
        emitBatch(chrom, MAT_METAL_CHROME);

        // Exact 4-node rotated SplineRibbon collision across ramp -> flat top -> ramp!
        SplineRibbon rib;
        rib.surf = SURF_WOOD;
        rib.alwaysOnRamp = true;
        rib.isDitch = false;
        SplineRibbonNode na, nb, nc, nd;
        na.pos = pt(-xOut,  0.0f, 0.0f); na.halfWidth = halfW;
        nb.pos = pt(-xDeck, H,    0.0f); nb.halfWidth = halfW;
        nc.pos = pt( xDeck, H,    0.0f); nc.halfWidth = halfW;
        nd.pos = pt( xOut,  0.0f, 0.0f); nd.halfWidth = halfW;
        rib.nodes = {na, nb, nc, nd};
        rib.finalize();
        m_spatial->ribbons.push_back(std::move(rib));

        // Chained 3-segment up-flat-down hubba rail + opposite flat top ledge edge!
        addDynamicEdgeChain({r0 + Vec3(0, 0.01f, 0), r1 + Vec3(0, 0.01f, 0),
                             r2 + Vec3(0, 0.01f, 0), r3 + Vec3(0, 0.01f, 0)}, up, EDGE_RAIL);
        addEdge({pt(-xDeck, H + 0.015f, -halfW), pt(xDeck, H + 0.015f, -halfW), up, EDGE_LEDGE, -1, -1});
        break;
    }
    }

    m_dynamicProps.push_back({kind, pos, yaw});
    m_spatial->rebuildDynamicIndices(m_solids, m_edges);
}

void World::clearDynamicProps() {
    for (auto& b : m_dynamicPropBatches) b.mesh.destroy();
    m_dynamicPropBatches.clear();
    m_dynamicProps.clear();

    if (m_solids.size() > m_staticSolidCount) m_solids.resize(m_staticSolidCount);
    if (m_edges.size()  > m_staticEdgeCount)  m_edges.resize(m_staticEdgeCount);

    if (m_spatial) {
        if (m_spatial->fields.size()  > m_staticFieldCount)          m_spatial->fields.resize(m_staticFieldCount);
        if (m_spatial->ribbons.size() > m_spatial->staticRibbonCount) m_spatial->ribbons.resize(m_spatial->staticRibbonCount);
        m_spatial->rebuildDynamicIndices(m_solids, m_edges);
    }
}

// ============================================================================
// VARNHAVEN 10-DISTRICT 800m x 640m OPEN WORLD BUILD ORCHESTRATOR
// ============================================================================

void World::build(const MaterialLibrary& lib) {
    destroy();
    LooseProps::clearPlaced();

    setParkBounds(World::WORLD_MIN_X, World::WORLD_MAX_X,
                  World::WORLD_MIN_Z, World::WORLD_MAX_Z);
    setOceanY(WorldLayout::OCEAN_Y);
    setSpawn({-58.0f, 0.0f, 24.0f}, -0.35f);

    m_spatial = new WorldSpatialIndex();

    // Register canonical 4m-aligned recessed cutouts (Sunken Amphitheater, Clover+Kidney Pools, Mega Bowl);
    // buildDamAndSuburbs(ctx) registers 5 additional 4m-aligned pool cutouts for D7 & D9!
    m_spatial->cutouts.push_back({WorldLayout::AMPHI_CUT_X0, WorldLayout::AMPHI_CUT_Z0,
                                  WorldLayout::AMPHI_CUT_X1, WorldLayout::AMPHI_CUT_Z1});
    m_spatial->cutouts.push_back({WorldLayout::POOL_CUT_X0, WorldLayout::POOL_CUT_Z0,
                                  WorldLayout::POOL_CUT_X1, WorldLayout::POOL_CUT_Z1});
    m_spatial->cutouts.push_back({WorldLayout::MBOWL_CUT_X0, WorldLayout::MBOWL_CUT_Z0,
                                  WorldLayout::MBOWL_CUT_X1, WorldLayout::MBOWL_CUT_Z1});

    ParkBatcher batcher;
    WorldBuildContext ctx{
        *this,
        batcher,
        m_spatial->fields,
        m_spatial->bowls,
        m_spatial->ribbons,
        m_spatial->cutouts
    };

    // 1) Build ALL 10 Varnhaven districts across all 5 modular builders (registers all cutouts & 12 SecretSpots!)
    buildDowntownAndUniversity(ctx);
    buildMemorialParkAndMegaQuarry(ctx);
    buildWaterfrontAndObservatoryHill(ctx);
    buildDamAndSuburbs(ctx);
    buildHarborAndPelicanIsland(ctx);
    buildNorthsideInfill(ctx);

    // 2) Emit 64-cell base landmass ground slabs, all connecting arterial highways, crosswalks & outer border curbs
    buildBaseGroundAndArterialRoads(ctx);

    // 3) Build expanded coastal seawall promenade, North Skyline, Red Bay Bridge, coastal cliffs & Pacific Ocean
    world_props::buildVarnhavenBackdrop(ctx, lib);

    // 3b) Fill the open areas with street spots, clear of roads, water and the warp points
    {
        WorldGroundQuery q{isAsphaltSurface, isOpenOceanRegion,
            {{-58, 24}, {64, -132}, {22.7f, -26}, {55, 46}, {-8, 104}, {-162, -118}, {-290, -286}, {206, 88}, {358, -290}, {-192, 99}}};
        buildStreetSpots(ctx, q);
        dressHarbor(ctx);
        dressPromenade(ctx);
    }

    // 4) Record static primitive rollback counts (for O(1) Object Dropper clearDynamicProps!)
    //    and build all 5 O(1) CSR spatial hash grids (84x68 10m cells across 800m x 640m)!
    m_staticSolidCount = m_solids.size();
    m_staticEdgeCount  = m_edges.size();
    m_staticFieldCount = m_spatial->fields.size();
    m_spatial->staticRibbonCount = m_spatial->ribbons.size();
    m_spatial->buildIndices(m_solids, m_edges);

    // Every ledge people grind is black with wax: a strip on top and one down the front
    {
        unsigned n = 0;
        for (const GrindEdge& e : m_edges) {
            n++;
            if (e.type != EDGE_LEDGE && e.type != EDGE_HUBBA) continue;
            const Vec3 d = e.b - e.a;
            const float len = d.len();
            if (len < 0.7f) continue;
            const Vec3 dir = d * (1.0f / len), side = Vec3(-dir.z, 0.0f, dir.x).normalized(), mid = (e.a + e.b) * 0.5f;
            // The ledge is on the side where the ground is as high as the edge
            float in = 0.0f, top = 0.0f;
            for (float s : {-1.0f, 1.0f}) {
                const Vec3 q = mid + side * (0.10f * s);
                const float h = supportHeight(q.x, q.z, mid.y + 0.25f);
                if (std::fabs(h - mid.y) < 0.07f) { top = h - mid.y; in += s; }
            }
            if (in == 0.0f) continue;       // neither or both: a rail, or the middle of a surface
            const int pieces = std::max(1, (int)std::ceil(len / 6.0f));
            for (int i = 0; i < pieces; i++) {
                const Vec3 a = e.a + d * (i / (float)pieces) + Vec3(0, top + 0.004f, 0), b = e.a + d * ((i + 1) / (float)pieces) + Vec3(0, top + 0.004f, 0);
                const Vec3 back = side * (in * 0.13f), front = side * (-in * 0.004f), down(0.0f, -0.085f, 0.0f);
                const float u0 = (n * 37u % 100u) * 0.01f + i * 3.0f, u1 = u0 + len / pieces * 0.5f;
                MeshBuilder& m = batcher.getAt(a.x, a.z, MAT_WAX, false, LOD_DETAIL);
                m.setColor({1, 1, 1}, 1.0f);
                m.quadUV(a, b, b + back, a + back, {0, 1, 0}, {u0, 1}, {u1, 1}, {u1, 0}, {u0, 0});
                m.quadUV(a + front, b + front, b + front + down, a + front + down, side * -in, {u0, 1}, {u1, 1}, {u1, 0.25f}, {u0, 0.25f});
            }
        }
    }

    // 5) Register 4 Clean Living-City Traffic RoadLanes (California right-hand drive loops!)
    //    Lane 1: Oceanview Blvd E-W Coastal Corridor (Eastbound Z=88.5, Westbound Z=81.5)
    addTrafficLane({
        {-176.0f, 0.012f, 88.5f}, {-92.0f, 0.012f, 88.5f}, {  0.0f, 0.012f, 88.5f},
        {  92.0f, 0.012f, 88.5f}, {176.0f, 0.012f, 88.5f},
        { 181.5f, 0.012f, 87.2f}, {182.8f, 0.012f, 85.0f}, {181.5f, 0.012f, 82.8f},
        { 176.0f, 0.012f, 81.5f}, { 92.0f, 0.012f, 81.5f}, {  0.0f, 0.012f, 81.5f},
        { -92.0f, 0.012f, 81.5f}, {-176.0f, 0.012f, 81.5f},
        {-181.5f, 0.012f, 82.8f}, {-182.8f, 0.012f, 85.0f}, {-181.5f, 0.012f, 87.2f}
    }, true, 13.5f);

    //    Lane 2: Varnhaven Ave N-S Corridor (Southbound X=-95.0, Northbound X=-89.0)
    addTrafficLane({
        {-95.0f, 0.012f, -138.0f}, {-95.0f, 0.012f, -58.0f}, {-95.0f, 0.012f,  16.0f},
        {-95.0f, 0.012f,   76.0f}, {-94.0f, 0.012f,  81.5f}, {-92.0f, 0.012f,  83.0f},
        {-90.0f, 0.012f,   81.5f}, {-89.0f, 0.012f,  76.0f}, {-89.0f, 0.012f,  16.0f},
        {-89.0f, 0.012f,  -58.0f}, {-89.0f, 0.012f, -138.0f},
        {-90.0f, 0.012f, -142.5f}, {-92.0f, 0.012f, -144.0f}, {-94.0f, 0.012f, -142.5f}
    }, true, 11.8f);

    //    Lane 3: Memorial Way E-W Loop (Eastbound Z=-55.0, Westbound Z=-61.0)
    addTrafficLane({
        {-86.0f, 0.012f, -55.0f}, {-24.0f, 0.012f, -55.0f}, { 36.0f, 0.012f, -55.0f},
        { 84.0f, 0.012f, -55.0f}, { 88.5f, 0.012f, -56.2f}, { 90.0f, 0.012f, -58.0f},
        { 88.5f, 0.012f, -59.8f}, { 84.0f, 0.012f, -61.0f}, { 36.0f, 0.012f, -61.0f},
        {-24.0f, 0.012f, -61.0f}, {-86.0f, 0.012f, -61.0f},
        {-90.5f, 0.012f, -59.8f}, {-92.0f, 0.012f, -58.0f}, {-90.5f, 0.012f, -56.2f}
    }, true, 11.2f);

    //    Lane 4: V4 North Foothill Blvd Corridor (linking D7 Dam East <-> D2 Uni <-> D9 Suburbs West!)
    addTrafficLane({
        {-174.0f, 0.012f, -155.0f}, { -92.0f, 0.012f, -155.0f}, {   0.0f, 0.012f, -155.0f},
        {  88.0f, 0.012f, -155.0f}, { 172.0f, 0.012f, -155.0f},
        { 176.5f, 0.012f, -156.2f}, { 178.0f, 0.012f, -158.0f}, { 176.5f, 0.012f, -159.8f},
        { 172.0f, 0.012f, -161.0f}, {  88.0f, 0.012f, -161.0f}, {   0.0f, 0.012f, -161.0f},
        { -92.0f, 0.012f, -161.0f}, {-174.0f, 0.012f, -161.0f},
        {-178.5f, 0.012f, -159.8f}, {-180.0f, 0.012f, -158.0f}, {-178.5f, 0.012f, -156.2f}
    }, true, 13.8f);

    // 6) Register 6 Ambient AI Skater Cruise Paths across Downtown, Memorial Park & Waterfront!
    //    Path 1: Downtown Civic Plaza & Fountain Perimeter Loop
    addAiSkaterPath({
        {-46.5f, 0.0f, 22.5f}, {-21.0f, 0.0f, 22.5f},
        {-20.5f, 0.0f, -4.5f}, {-45.5f, 0.0f, -4.5f}
    }, true, 7.2f);

    //    Path 2: Parkway Promenade Travertine Mall Cruiser
    addAiSkaterPath({
        {2.2f, 0.015f, -46.0f}, {6.2f, 0.015f, -46.0f},
        {6.2f, 0.015f,  70.0f}, {2.2f, 0.015f,  70.0f}
    }, true, 7.8f);

    //    Path 3: Downtown South Plaza Loop (clear of Sunken Amphitheater)
    addAiSkaterPath({
        {-43.0f, 0.0f, 29.0f}, {-16.5f, 0.0f, 29.0f},
        {-16.5f, 0.0f, 67.5f}, {-43.0f, 0.0f, 67.5f}
    }, true, 6.9f);

    //    Path 4: Kettle Bowls Flow Circuit (framing Bowls, Volcano & Spine!)
    addAiSkaterPath({
        {13.5f, 0.0f, -5.5f}, {51.5f, 0.0f, -5.5f},
        {51.5f, 0.0f, 21.5f}, {13.5f, 0.0f, 21.5f}
    }, true, 7.5f);

    //    Path 5: Waterfront Pier Plaza Promenade Cruise
    addAiSkaterPath({
        {-52.0f, 0.0f, 100.2f}, {14.0f, 0.0f, 100.2f},
        { 14.0f, 0.0f, 106.8f}, {-52.0f, 0.0f, 106.8f}
    }, true, 7.3f);

    //    Path 6: Waterfront East Beach Boardwalk Cruise
    addAiSkaterPath({
        { 76.0f, 0.0f, 108.5f}, {144.0f, 0.0f, 108.5f},
        {144.0f, 0.0f, 111.0f}, { 76.0f, 0.0f, 111.0f}
    }, true, 7.1f);

    // 7) Safety fallback: ensure 10 Observatory Hill Hill Bomb gates exist if not already registered
    if (m_deathraceGates.empty()) {
        const Vec3 kFallbackPts[10] = {
            {-147.5f, 24.0f, -103.5f}, {-133.0f, 21.5f, -89.0f}, {-116.5f, 18.8f, -68.0f},
            {-116.5f, 16.0f,  -48.0f}, {-138.0f, 13.2f, -30.5f}, {-163.5f, 10.4f, -14.0f},
            {-171.5f,  7.6f,    6.0f}, {-158.0f,  4.8f,  25.5f}, {-124.0f,  2.2f,  39.5f},
            {-102.0f,  0.02f,  68.0f}
        };
        for (int i = 0; i < 10; i++) {
            Vec3 d = (i < 9) ? (kFallbackPts[i + 1] - kFallbackPts[i]) : (kFallbackPts[9] - kFallbackPts[8]);
            d.y = 0.0f;
            Vec3 fwd = (d.len2() > 1e-4f) ? d.normalized() : Vec3(0.0f, 0.0f, 1.0f);
            float y = supportHeight(kFallbackPts[i].x, kFallbackPts[i].z, kFallbackPts[i].y + 4.0f);
            addRaceGate({kFallbackPts[i].x, y, kFallbackPts[i].z}, fwd, 6.2f);
        }
    }

    // 8) Register ALL 10 authoritative Quick-Warp points (1-9, 0 — snapping Y cleanly to built support geometry!)
    auto makeWarp = [&](float x, float z, float refY, float yaw,
                        const char* name, const char* district) -> WarpPoint {
        float y = supportHeight(x, z, refY);
        return {{x, y, z}, yaw, name, district};
    };

    m_warps.clear();
    m_warps.reserve(World::DISTRICT_COUNT);
    // Warp 1: Downtown Varnhaven Plaza & Civic Center (Default Hero Spawn!)
    m_warps.push_back(makeWarp( -58.0f,   24.0f,  4.0f, -0.35f,    "VARNHAVEN CIVIC PLAZA",     "DOWNTOWN VARNHAVEN"));
    // Warp 2: University District & The Concrete Spillway Ditch (top of spillway looking SW down channel!)
    m_warps.push_back(makeWarp(  64.0f, -132.0f, 12.0f,  2.28f,    "UNIVERSITY SPILLWAY DITCH", "UNIVERSITY & THE DITCH"));
    // Warp 3: Varnhaven Kettle Bowls & Pool Complex (direct drop-in inside Clover transition!)
    m_warps.push_back(makeWarp(  22.7f,  -26.0f,  4.0f,  0.00f,    "CLOVER & KIDNEY BOWLS",     "KETTLE BOWLS"));
    // Warp 4: Industrial Quarry & Quarry Yard (15m Skatelite Roll-In Tower facing both launch lines!)
    m_warps.push_back(makeWarp(  55.0f,   46.0f, 25.0f,  0.00f,    "QUARRY GIANT RAMP",     "QUARRY YARD"));
    // Warp 5: Waterfront Boardwalk, Pier & Marina (facing South directly out onto the Wooden Ocean Pier!)
    m_warps.push_back(makeWarp(  -8.0f,  104.0f,  4.0f,  PI * 0.5f,"PACIFIC BOARDWALK PIER",    "WATERFRONT & PIER"));
    // Warp 6: Observatory Hill Downhill Bomb ("Hill Bomb", +24m summit facing SE down the banked S-curves!)
    m_warps.push_back(makeWarp(-162.0f, -118.0f, 32.0f,  0.78f,    "OBSERVATORY HILL BOMB",     "OBSERVATORY HILL"));
    // Warp 7: Varnhaven Hydroelectric Dam & 38m Spillway (flat +38m Dam Crest looking South down Spillway!)
    m_warps.push_back(makeWarp(-290.0f, -286.0f, 44.0f,  PI * 0.5f,"VARNHAVEN DAM SPILLWAY",    "VARNHAVEN DAM"));
    // Warp 8: Industrial Harbor, Cargo Docks & Drydock Shipyard (+0.55m Wharf Entry Promenade facing Cranes & Ship!)
    m_warps.push_back(makeWarp( 206.0f,   88.0f,  1.5f,  0.38f,    "INDUSTRIAL HARBOR",         "HARBOR & DRYDOCK"));
    // Warp 9: Sunset Hillside Suburbs & Backyard Pools (in the middle of Palm Crest Drive, houses to the right)
    m_warps.push_back(makeWarp( 296.0f, -206.5f,  2.0f,  PI,       "PALM CREST DRIVE",          "SUNSET SUBURBS"));
    // Warp 10 (Key 0): Coastal Arch Bridge & Pelican Skate Island (Bridge Entry facing SW toward Pelican Island!)
    m_warps.push_back(makeWarp(-192.0f,   99.0f,  2.0f,  2.498f,   "PELICAN ISLAND BRIDGE",     "PELICAN SKATE ISLAND"));

    setSpawn(m_warps[0].pos, m_warps[0].yaw);

    // 9) Upload all 64-cell + 3-LOD-tier static meshes into OpenGL!
    setShoreMap(shore::buildMap(batcher, oceanY()));
    batcher.flush(*this, lib);
}
