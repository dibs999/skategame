// Port Carverton 6-District Open World core:
//   - WorldSpatialIndex (5x 8m CSR SpatialHashGrids for O(1) collision, raycast DDA, and grind queries)
//   - Base 380m x 300m 16-cell ground slabs, 5 rideable arterial roads, sidewalks & flush curb-cuts
//   - 6 authoritative WarpPoints (1-6) & District region queries
//   - Orchestrates the 3 parallel district modules + macro coastal backdrop
#include "world.h"
#include "world_internal.h"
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
        solidsGrid.clear();
        edgesGrid.clear();
        fieldsGrid.clear();
        bowlsGrid.clear();
        ribbonsGrid.clear();
    }

    void buildIndices(const std::vector<SolidBox>& solids,
                      const std::vector<GrindEdge>& edges) {
        constexpr float kMinX = -196.0f, kMaxX = 196.0f;
        constexpr float kMinZ = -156.0f, kMaxZ = 156.0f;
        constexpr float kCell = 8.0f;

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

        bowlsGrid.configure(kMinX, kMinZ, kMaxX, kMaxZ, kCell);
        bowlsGrid.reservePending(bowls.size());
        for (size_t i = 0; i < bowls.size(); ++i) {
            float mnX, mnZ, mxX, mxZ;
            bowls[i].aabbXZ(mnX, mnZ, mxX, mxZ);
            bowlsGrid.addBox((int)i, mnX, mnZ, mxX, mxZ);
        }
        bowlsGrid.finalize();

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

    bool isInsideCutout(float x, float z) const {
        for (const auto& c : cutouts) {
            if (x > c.x0 && x < c.x1 && z > c.z0 && z < c.z1) return true;
        }
        return false;
    }
};

namespace {

// Returns true if (x, z) lies on one of the 4 asphalt arterial roads or Waterfront asphalt lot.
inline bool isAsphaltSurface(float x, float z) {
    // Oceanview Blvd (E-W Coastal Boulevard)
    if (z >= WorldLayout::OCEANVIEW_Z0 && z <= WorldLayout::OCEANVIEW_Z1 &&
        x >= -186.0f && x <= 186.0f) return true;
    // Carverton Ave (N-S West Downtown/University Avenue)
    if (x >= WorldLayout::CARVERTON_AVE_X0 && x <= WorldLayout::CARVERTON_AVE_X1 &&
        z >= -146.0f && z <= WorldLayout::OCEANVIEW_Z1) return true;
    // Memorial Way (E-W Cross Street between University & Downtown/Park)
    if (z >= WorldLayout::MEMORIAL_WAY_Z0 && z <= WorldLayout::MEMORIAL_WAY_Z1 &&
        x >= WorldLayout::CARVERTON_AVE_X0 && x <= WorldLayout::INDUSTRIAL_DR_X1) return true;
    // Industrial Dr (N-S Quarry Access Road)
    if (x >= WorldLayout::INDUSTRIAL_DR_X0 && x <= WorldLayout::INDUSTRIAL_DR_X1 &&
        z >= -146.0f && z <= 34.0f) return true;
    // Waterfront Street Parking Lot
    if (x >= -168.0f && x <= -68.0f && z >= 92.0f && z <= 110.0f) return true;
    return false;
}

// Emits a chunked horizontal road strip with optional dashed yellow centerline & intersection crosswalks.
void emitAsphaltRoadStrip(ParkBatcher& b, float x0, float z0, float x1, float z1,
                          bool alongX, bool dashedCenter = true) {
    const float chunk = 32.0f;
    if (alongX) {
        float zMid = 0.5f * (z0 + z1);
        for (float x = x0; x < x1 - 0.05f; x += chunk) {
            float xn = std::min(x + chunk, x1);
            int cell = spatialCell(0.5f * (x + xn), zMid);
            auto& asph = b.get(cell, MAT_ASPHALT, false, LOD_MACRO);
            asph.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            asph.setUVScale(0.11f);
            asph.bevelBoxMinMax({x, -0.02f, z0}, {xn, 0.012f, z1}, 0.01f, false, 0.92f);

            if (dashedCenter) {
                auto& yel = b.get(cell, MAT_CURB_YELLOW, false, LOD_MACRO);
                yel.setColor({0.95f, 0.86f, 0.42f}, 0.90f);
                yel.setUVScale(0.4f);
                for (float dx = x + 1.5f; dx < xn - 2.0f; dx += 6.0f) {
                    float dEnd = std::min(dx + 3.0f, xn - 0.4f);
                    yel.quad({dx, 0.017f, zMid - 0.11f}, {dEnd, 0.017f, zMid - 0.11f},
                             {dEnd, 0.017f, zMid + 0.11f}, {dx, 0.017f, zMid + 0.11f},
                             {0, 1, 0}, dEnd - dx, 0.22f);
                }
            }
        }
    } else {
        float xMid = 0.5f * (x0 + x1);
        for (float z = z0; z < z1 - 0.05f; z += chunk) {
            float zn = std::min(z + chunk, z1);
            int cell = spatialCell(xMid, 0.5f * (z + zn));
            auto& asph = b.get(cell, MAT_ASPHALT, false, LOD_MACRO);
            asph.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            asph.setUVScale(0.11f);
            asph.bevelBoxMinMax({x0, -0.02f, z}, {x1, 0.012f, zn}, 0.01f, false, 0.92f);

            if (dashedCenter) {
                auto& yel = b.get(cell, MAT_CURB_YELLOW, false, LOD_MACRO);
                yel.setColor({0.95f, 0.86f, 0.42f}, 0.90f);
                yel.setUVScale(0.4f);
                for (float dz = z + 1.5f; dz < zn - 2.0f; dz += 6.0f) {
                    float dEnd = std::min(dz + 3.0f, zn - 0.4f);
                    yel.quad({xMid - 0.11f, 0.017f, dz}, {xMid + 0.11f, 0.017f, dz},
                             {xMid + 0.11f, 0.017f, dEnd}, {xMid - 0.11f, 0.017f, dEnd},
                             {0, 1, 0}, 0.22f, dEnd - dz);
                }
            }
        }
    }
}

void emitCrosswalk(ParkBatcher& b, float cx, float cz, float spanW, bool barsAlongX) {
    int cell = spatialCell(cx, cz);
    auto& paint = b.get(cell, MAT_MARBLE_PLAZA, false, LOD_DETAIL);
    paint.setColor({0.95f, 0.95f, 0.92f}, 0.94f);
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
    // 1) 4m x 4m concrete ground grid covering X[-190, +190] x Z[-150, +112] (stopping at Seawall!),
    //    bucketed per 95x75m spatial cell (Cells 0..15) so frustum culling skips distant ground!
    constexpr float PLAZA_UV = 0.18f;
    const float st = 4.0f;
    const float gx0 = WorldLayout::MIN_X;
    const float gx1 = WorldLayout::MAX_X;
    const float gz0 = WorldLayout::MIN_Z;
    const float gz1 = WorldLayout::SEAWALL_Z;

    for (float x = gx0; x < gx1 - 0.1f; x += st) {
        float xNext = std::min(x + st, gx1);
        float mx = 0.5f * (x + xNext);
        for (float z = gz0; z < gz1 - 0.1f; z += st) {
            float zNext = std::min(z + st, gz1);
            float mz = 0.5f * (z + zNext);

            // Skip recessed bowl/amphitheater cutouts registered in WorldBuildContext
            bool cut = false;
            for (const auto& c : ctx.cutouts) {
                if (mx > c.x0 && mx < c.x1 && mz > c.z0 && mz < c.z1) {
                    cut = true;
                    break;
                }
            }
            if (cut) continue;

            int cell = spatialCell(mx, mz);
            auto& gnd = ctx.batcher.get(cell, MAT_CONCRETE_PLAZA, false, LOD_MACRO);
            gnd.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            gnd.setUVScale(PLAZA_UV);
            Vec3 p0(x, 0.0f, z), p1(xNext, 0.0f, z), p2(xNext, 0.0f, zNext), p3(x, 0.0f, zNext);
            gnd.quadUV(p0, p3, p2, p1, {0, 1, 0},
                       {p0.x * PLAZA_UV, -p0.z * PLAZA_UV}, {p3.x * PLAZA_UV, -p3.z * PLAZA_UV},
                       {p2.x * PLAZA_UV, -p2.z * PLAZA_UV}, {p1.x * PLAZA_UV, -p1.z * PLAZA_UV});
        }
    }

    // 2) Five seamless arterial roads & pedestrian promenades connecting all 6 districts!
    // Oceanview Blvd (E-W Coastal Boulevard, Z = 78..92)
    emitAsphaltRoadStrip(ctx.batcher, -186.0f, WorldLayout::OCEANVIEW_Z0,
                         186.0f, WorldLayout::OCEANVIEW_Z1, true, true);
    // Carverton Ave (N-S West Downtown/University Ave, X = -98..-86)
    emitAsphaltRoadStrip(ctx.batcher, WorldLayout::CARVERTON_AVE_X0, -146.0f,
                         WorldLayout::CARVERTON_AVE_X1, WorldLayout::OCEANVIEW_Z0, false, true);
    // Memorial Way (E-W Cross Street, Z = -64..-52)
    emitAsphaltRoadStrip(ctx.batcher, WorldLayout::CARVERTON_AVE_X1, WorldLayout::MEMORIAL_WAY_Z0,
                         WorldLayout::INDUSTRIAL_DR_X0, WorldLayout::MEMORIAL_WAY_Z1, true, true);
    // Industrial Dr (N-S Quarry Road, X = 82..94)
    emitAsphaltRoadStrip(ctx.batcher, WorldLayout::INDUSTRIAL_DR_X0, -146.0f,
                         WorldLayout::INDUSTRIAL_DR_X1, 34.0f, false, true);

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
    emitCrosswalk(ctx.batcher, -92.0f,  76.0f, 11.5f, false);
    emitCrosswalk(ctx.batcher, -84.0f,  85.0f, 12.5f, true);
    emitCrosswalk(ctx.batcher,   4.0f,  85.0f, 12.5f, true);
    emitCrosswalk(ctx.batcher,  88.0f,  85.0f, 12.5f, true);
    emitCrosswalk(ctx.batcher, -92.0f, -58.0f, 11.5f, true);
    emitCrosswalk(ctx.batcher,   4.0f, -58.0f, 11.5f, true);
    emitCrosswalk(ctx.batcher,  88.0f, -58.0f, 11.5f, true);

    // Raised 0.14m sidewalks w/ flush curb-cut ramps flanking arterial corridors (skipping Deathrace merge at Z[54,78]!)
    emitSidewalkCurbLine(ctx, -84.0f, -4.0f,  76.2f,  77.8f, true);   // Downtown south curb
    emitSidewalkCurbLine(ctx,  12.0f, 48.0f,  76.2f,  77.8f, true);   // Memorial south curb
    emitSidewalkCurbLine(ctx, -84.0f, -4.0f, -53.8f, -52.2f, true);   // Downtown north curb
    emitSidewalkCurbLine(ctx,  12.0f, 80.0f, -53.8f, -52.2f, true);   // Memorial north curb
    emitSidewalkCurbLine(ctx, -85.8f, -84.2f, -48.0f, 52.0f, false);  // Downtown west curb along Carverton Ave
    emitSidewalkCurbLine(ctx,  80.2f,  81.8f, -48.0f, 30.0f, false);  // Memorial east curb along Industrial Dr

    // Low architectural concrete perimeter retaining walls along North, West & East world edges
    const float pStep = 38.0f;
    for (float x = -190.0f; x < 190.0f - 0.1f; x += pStep) {
        float xn = std::min(x + pStep, 190.0f);
        int cell = spatialCell(0.5f * (x + xn), -149.5f);
        auto& pw = ctx.batcher.get(cell, MAT_ARCH_CONCRETE, true, LOD_MACRO);
        pw.setColor({0.88f, 0.87f, 0.84f}, 1.0f);
        pw.setUVScale(0.32f);
        pw.bevelBoxMinMax({x, 0.0f, -150.8f}, {xn, 0.90f, -149.6f}, 0.04f, false, 0.72f);
    }
    for (float z = -150.0f; z < 112.0f - 0.1f; z += pStep) {
        float zn = std::min(z + pStep, 112.0f);
        float mz = 0.5f * (z + zn);
        int cW = spatialCell(-189.5f, mz);
        auto& pwW = ctx.batcher.get(cW, MAT_ARCH_CONCRETE, true, LOD_MACRO);
        pwW.setColor({0.88f, 0.87f, 0.84f}, 1.0f);
        pwW.setUVScale(0.32f);
        pwW.bevelBoxMinMax({-190.8f, 0.0f, z}, {-189.6f, 0.90f, zn}, 0.04f, false, 0.72f);

        int cE = spatialCell(189.5f, mz);
        auto& pwE = ctx.batcher.get(cE, MAT_ARCH_CONCRETE, true, LOD_MACRO);
        pwE.setColor({0.88f, 0.87f, 0.84f}, 1.0f);
        pwE.setUVScale(0.32f);
        pwE.bevelBoxMinMax({189.6f, 0.0f, z}, {190.8f, 0.90f, zn}, 0.04f, false, 0.72f);
    }
}

} // namespace

// ============================================================================
// LIFECYCLE
// ============================================================================

void World::destroy() {
    for (auto& b : m_batches) b.mesh.destroy();
    for (auto& b : m_waterBatches) b.mesh.destroy();
    m_batches.clear();
    m_waterBatches.clear();
    m_solids.clear();
    m_edges.clear();
    m_gaps.clear();
    m_warps.clear();
    m_floodlights.clear();
    if (m_spatial) {
        delete m_spatial;
        m_spatial = nullptr;
    }
}

// ============================================================================
// DISTRICT IDENTIFICATION (DISTRICTS 1..6)
// ============================================================================

int World::districtIndexAt(float x, float z) const {
    if (z >= 77.0f) return 4;                         // District 5: Waterfront Boardwalk, Pier & Marina
    if (x <= -96.0f) return 5;                        // District 6: Observatory Hill Downhill Deathrace
    if (z <= -58.0f && x <= 88.0f) return 1;          // District 2: University District & Concrete Ditch
    if (x >= 88.0f || (x >= 50.0f && z >= 34.0f)) return 3; // District 4: Industrial Quarry & Mega Park
    if (x >= 4.0f) return 2;                          // District 3: Carverton Memorial Skatepark & Pools
    return 0;                                         // District 1: Downtown Carverton Plaza & Civic Center
}

const char* World::districtAt(float x, float z) const {
    static const char* kNames[6] = {
        "DOWNTOWN CARVERTON",
        "UNIVERSITY & THE DITCH",
        "MEMORIAL SKATEPARK",
        "QUARRY & MEGA PARK",
        "WATERFRONT & PIER",
        "OBSERVATORY HILL"
    };
    int idx = districtIndexAt(x, z);
    if (idx < 0 || idx >= 6) idx = 0;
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
    } else if (z > WorldLayout::SEAWALL_Z + 3.4f) {
        // South of seawall: ocean surface unless supported above by Pier deck / Beach slope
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
            constexpr float tol = 1.55f;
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
        info.onRamp = bestRibbonWall || true;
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
// PORT CARVERTON 6-DISTRICT OPEN WORLD BUILD ORCHESTRATOR
// ============================================================================

void World::build(const MaterialLibrary& lib) {
    destroy();

    setParkBounds(WorldLayout::MIN_X, WorldLayout::MAX_X, WorldLayout::MIN_Z, WorldLayout::MAX_Z);
    setOceanY(WorldLayout::OCEAN_Y);
    setSpawn({-58.0f, 0.0f, 24.0f}, -0.35f);

    m_spatial = new WorldSpatialIndex();

    // Register canonical 4m-aligned recessed cutouts (Sunken Amphitheater, Clover+Kidney Pools, Mega Bowl)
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

    // 1) Build all 6 Port Carverton districts in modular builders (may also add custom cutouts!)
    buildDowntownAndUniversity(ctx);
    buildMemorialParkAndMegaQuarry(ctx);
    buildWaterfrontAndObservatoryHill(ctx);

    // 2) Emit 16-cell base concrete ground slabs, 5 arterial roads, crosswalks, sidewalks & perimeter walls
    buildBaseGroundAndArterialRoads(ctx);

    // 3) Build expanded coastal seawall promenade, North Skyline, Red Bay Bridge, hills & Pacific Ocean
    world_props::buildPortCarvertonBackdrop(ctx, lib);

    // 4) Build all 5 O(1) CSR spatial hash grids over solids, edges, heightfields, bowls & spline ribbons!
    m_spatial->buildIndices(m_solids, m_edges);

    // 5) Register all 6 authoritative Quick-Warp points (snapping Y cleanly to built support geometry!)
    auto makeWarp = [&](float x, float z, float refY, float yaw,
                        const char* name, const char* district) -> WarpPoint {
        float y = supportHeight(x, z, refY);
        return {{x, y, z}, yaw, name, district};
    };

    m_warps.clear();
    m_warps.reserve(6);
    // Warp 1: Downtown Carverton Plaza & Civic Center (Default Hero Spawn!)
    m_warps.push_back(makeWarp(-58.0f,   24.0f,  4.0f, -0.35f, "CARVERTON CIVIC PLAZA",     "DOWNTOWN CARVERTON"));
    // Warp 2: University District & The Concrete Spillway Ditch (top of spillway looking SW down channel!)
    m_warps.push_back(makeWarp( 64.0f, -132.0f, 12.0f,  2.28f, "UNIVERSITY SPILLWAY DITCH", "UNIVERSITY & THE DITCH"));
    // Warp 3: Carverton Memorial Skatepark & Pool Complex (Bug D Fix: direct drop-in inside Clover transition!)
    m_warps.push_back(makeWarp( 22.7f,  -26.0f,  4.0f,  0.00f, "CLOVER & KIDNEY BOWLS",     "MEMORIAL SKATEPARK"));
    // Warp 4: Industrial Quarry & Super Ultra Mega Park (15m Skatelite Roll-In Tower facing both launch lines!)
    m_warps.push_back(makeWarp( 55.0f,   46.0f, 25.0f,  0.00f, "SUPER ULTRA MEGA RAMP",     "QUARRY & MEGA PARK"));
    // Warp 5: Waterfront Boardwalk, Pier & Marina (facing South directly out onto the Wooden Ocean Pier!)
    m_warps.push_back(makeWarp( -8.0f,  104.0f,  4.0f,  PI * 0.5f, "PACIFIC BOARDWALK PIER", "WATERFRONT & PIER"));
    // Warp 6: Observatory Hill Downhill Bomb ("Deathrace", +24m summit facing SE down the banked S-curves!)
    m_warps.push_back(makeWarp(-162.0f, -118.0f, 32.0f, 0.78f, "OBSERVATORY DEATHRACE",     "OBSERVATORY HILL"));

    setSpawn(m_warps[0].pos, m_warps[0].yaw);

    // 6) Upload all 16-cell + 3-LOD-tier static meshes into OpenGL!
    batcher.flush(*this, lib);
}
