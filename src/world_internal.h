// Internal open-world builder contract shared by world.cpp, world_props.cpp,
// and the 5 parallel Varnhaven V4 district modules:
//   - src/world_downtown_uni.cpp     (Districts 1 & 2: Downtown Civic Plaza + University & Ditch)
//   - src/world_park_mega.cpp        (Districts 3 & 4: Kettle Bowls/Pools + Mega Park & Quarry)
//   - src/world_waterfront_hill.cpp  (Districts 5 & 6: Waterfront/Pier/Marina + Observatory Hill)
//   - src/world_dam_suburbs.cpp      (Districts 7 & 9: Varnhaven Dam/Spillway + Sunset Suburbs & Backyard Pools)
//   - src/world_harbor_island.cpp    (Districts 8 & 10: Industrial Harbor/Drydock + Coastal Bridge & Pelican Island)
#pragma once
#include "world.h"
#include "geom.h"
#include "texgen.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

// ============================================================================
// FROZEN 800m x 640m VARNHAVEN V4 10-DISTRICT OPEN-WORLD LAYOUT CONSTANTS
// ============================================================================
namespace WorldLayout {
    inline constexpr float MIN_X = World::WORLD_MIN_X; // -400.0f
    inline constexpr float MAX_X = World::WORLD_MAX_X; // +400.0f
    inline constexpr float MIN_Z = World::WORLD_MIN_Z; // -320.0f
    inline constexpr float MAX_Z = World::WORLD_MAX_Z; // +320.0f

    inline constexpr int   CELL_COLS    = World::CELL_COLS;    // 8
    inline constexpr int   CELL_ROWS    = World::CELL_ROWS;    // 8
    inline constexpr int   SPATIAL_COLS = World::SPATIAL_COLS; // 8 (alias of CELL_COLS)
    inline constexpr int   SPATIAL_ROWS = World::SPATIAL_ROWS; // 8 (alias of CELL_ROWS)
    inline constexpr int   CELL_COUNT   = World::CELL_COUNT;   // 64 (0..63)
    inline constexpr int   CELL_SKYLINE = World::CELL_SKYLINE; // 64
    inline constexpr float CELL_W = (MAX_X - MIN_X) / (float)CELL_COLS; // 100.0f
    inline constexpr float CELL_D = (MAX_Z - MIN_Z) / (float)CELL_ROWS; //  80.0f

    // Coastline & Ocean
    inline constexpr float OCEAN_Y       = -0.65f;
    inline constexpr float SEAWALL_Z     = 112.0f;
    inline constexpr float OCEAN_START_Z = 111.5f;

    // Seamless rideable arterial road network (y = 0.0, flush curb-cuts)
    inline constexpr float OCEANVIEW_Z0     =  78.0f, OCEANVIEW_Z1     =  92.0f; // E-W Coastal Blvd
    inline constexpr float VARNHAVEN_AVE_X0 = -98.0f, VARNHAVEN_AVE_X1 = -86.0f; // N-S West Ave
    inline constexpr float MEMORIAL_WAY_Z0  = -64.0f, MEMORIAL_WAY_Z1  = -52.0f; // E-W Mid Cross St
    inline constexpr float PARKWAY_X0       =  -2.0f, PARKWAY_X1       =  10.0f; // N-S Promenade Mall
    inline constexpr float INDUSTRIAL_DR_X0 =  82.0f, INDUSTRIAL_DR_X1 =  94.0f; // N-S Quarry Road
    // Non-overlapping Core District Bounding Boxes (Districts 1-6 inside X[-190,+190], Z[-150,+150])
    // D1: Downtown Varnhaven Plaza & Civic Center
    inline constexpr float D1_X0 = -86.0f, D1_X1 =  -2.0f, D1_Z0 =  -52.0f, D1_Z1 =  76.0f;
    // D2: University District & Concrete Spillway Ditch
    inline constexpr float D2_X0 = -86.0f, D2_X1 =  82.0f, D2_Z0 = -146.0f, D2_Z1 = -64.0f;
    // D3: Varnhaven Kettle Bowls & Pool Complex
    inline constexpr float D3_X0 =  10.0f, D3_X1 =  82.0f, D3_Z0 =  -52.0f, D3_Z1 =  32.0f;
    // D4: Industrial Quarry & Quarry Yard
    inline constexpr float D4_QUARRY_X0 =  94.0f, D4_QUARRY_X1 = 186.0f, D4_QUARRY_Z0 = -146.0f, D4_QUARRY_Z1 = 32.0f;
    inline constexpr float D4_MEGA_X0   =  52.0f, D4_MEGA_X1   = 186.0f, D4_MEGA_Z0   =   36.0f, D4_MEGA_Z1   = 76.0f;
    // D5: Waterfront Boardwalk, Pier & Marina (Pier extends over ocean Z = 112..148)
    inline constexpr float D5_X0 = -186.0f, D5_X1 = 186.0f, D5_Z0 = 78.0f, D5_Z1 = 148.0f;
    inline constexpr float PIER_X0 = -28.0f, PIER_X1 = 12.0f, PIER_Z0 = 112.0f, PIER_Z1 = 148.0f, PIER_Y = 0.55f;
    // D6: Observatory Hill Downhill Bomb ("Hill Bomb", +24m -> 0m)
    inline constexpr float D6_X0 = -186.0f, D6_X1 = -100.0f, D6_Z0 = -146.0f, D6_Z1 = 74.0f;

    // Non-overlapping V4 Outer District Bounding Boxes (Districts 7-10 cleanly linked to D1-D6)
    // D7: Varnhaven Hydroelectric Dam & 38m Mountain Spillway (connected S->D6 Observatory, E->D2 University)
    inline constexpr float D7_X0 = -390.0f, D7_X1 = -190.0f, D7_Z0 = -310.0f, D7_Z1 = -150.0f;
    // D8: Industrial Harbor, Container Yard & Drydock Shipyard (connected W->D4 Mega Park & D5 Waterfront)
    inline constexpr float D8_X0 =  190.0f, D8_X1 =  390.0f, D8_Z0 =   60.0f, D8_Z1 =  270.0f;
    // D9: Sunset Hillside Suburbs & 4 Drained Backyard Pools ("The Burbs", W->D2 University, S->D4 Quarry)
    inline constexpr float D9_X0 =  190.0f, D9_X1 =  390.0f, D9_Z0 = -310.0f, D9_Z1 = -140.0f;
    // D10: Coastal Arch Causeway Bridge & Pelican Skate Island w/ Lighthouse & Sea-Cave (N->D6/D5 Waterfront)
    inline constexpr float D10_X0 = -390.0f, D10_X1 = -190.0f, D10_Z0 =  80.0f, D10_Z1 =  300.0f;

    // 4m-aligned recessed ground cutouts (skipped by base ground grid in world.cpp;
    // each district seals its recessed perimeter flush to these exact 4m-aligned rects!)
    // 1) Downtown Sunken Amphitheater
    inline constexpr float AMPHI_CUT_X0 = -80.0f, AMPHI_CUT_X1 = -48.0f, AMPHI_CUT_Z0 =  32.0f, AMPHI_CUT_Z1 =  64.0f;
    // 2) Memorial Park Connected Clover + Kidney Pools
    inline constexpr float POOL_CUT_X0  =  16.0f, POOL_CUT_X1  =  64.0f, POOL_CUT_Z0  = -44.0f, POOL_CUT_Z1  =  -8.0f;
    // 3) Quarry Yard Concrete Vert Bowl
    inline constexpr float MBOWL_CUT_X0 = 152.0f, MBOWL_CUT_X1 = 184.0f, MBOWL_CUT_Z0 =  56.0f, MBOWL_CUT_Z1 =  76.0f;

    // Canonical Connected Clover + Kidney Flow Bowl parameters (shared by collision, mesh & Warp #3)
    inline constexpr float CLOVER_X = 30.0f, CLOVER_Z = -26.0f, CLOVER_R = 9.8f, CLOVER_D = 2.8f, CLOVER_TW = 3.5f;
    inline constexpr float CLOVER_C3 = 1.2f; // 3 lobes: East (+X neck), NW (Oververt Cradle), SW (Deep Pocket)
    inline constexpr float KIDNEY_X = 50.0f, KIDNEY_Z = -26.0f, KIDNEY_R = 8.4f, KIDNEY_D = 2.2f, KIDNEY_TW = 3.2f;
    inline constexpr float KIDNEY_C1 = -0.4f, KIDNEY_C2 = 0.7f, KIDNEY_S2 = 0.9f;
    // Mega Concrete Vert Bowl (at end of Mega Park Line B)
    inline constexpr float MBOWL_X = 168.0f, MBOWL_Z = 66.0f, MBOWL_R = 8.4f, MBOWL_D = 3.2f, MBOWL_TW = 3.6f;
    inline constexpr float MBOWL_C2 = 2.0f; // elongated East-West vert bowl
}

// ============================================================================
// SPATIAL CULLING CELL & LOD BATCHING (64 CELLS + CELL_SKYLINE + 3 LOD TIERS)
// ============================================================================

enum BatchLod : uint8_t {
    LOD_MACRO    = 0, // Ground, roads, bowls, ditch, mega-ramp, buildings, skyline (full draw dist)
    LOD_OBSTACLE = 1, // Skate obstacles: ramps, stairs, ledges, rails, containers, bleachers (260m)
    LOD_DETAIL   = 2, // Small props: hydrants, bollards, benches, wheel-stops, lamps (150m, C0 shadow only)
    LOD_NEAR     = 3, // Full models of trees, replaced by ...
    LOD_FAR      = 4  // ... pictures of them from there on (no shadows)
};

inline int spatialCell(float x, float z) {
    int cx = (int)std::floor((x - WorldLayout::MIN_X) / WorldLayout::CELL_W);
    int cz = (int)std::floor((z - WorldLayout::MIN_Z) / WorldLayout::CELL_D);
    cx = std::max(0, std::min(WorldLayout::CELL_COLS - 1, cx));
    cz = std::max(0, std::min(WorldLayout::CELL_ROWS - 1, cz));
    return cz * WorldLayout::CELL_COLS + cx;
}

// Spatial + LOD + Material mesh batcher: partitions static geometry cleanly into
// 64 playable 100m x 80m culling cells (0..63) + CELL_SKYLINE=64 (65 total cells)
// and 3 LOD tiers so frustum, shadow-cascade, and distance culling stay fast!
struct ParkBatcher {
    static constexpr int MAX_CELLS = WorldLayout::CELL_SKYLINE + 1; // 65 (0..63 playable + 64 skyline)

    struct Key {
        int cell = 0;                   // 0..63 playable cells, 64=CELL_SKYLINE
        MatId mat = MAT_CONCRETE_PLAZA;
        bool castShadow = true;
        bool emissiveLamp = false;
        BatchLod lod = LOD_OBSTACLE;

        bool operator<(const Key& o) const {
            if (cell != o.cell) return cell < o.cell;
            if (lod != o.lod) return lod < o.lod;
            if (mat != o.mat) return mat < o.mat;
            if (castShadow != o.castShadow) return castShadow < o.castShadow;
            return emissiveLamp < o.emissiveLamp;
        }
    };

    std::map<Key, MeshBuilder> buckets;

    static inline int clampCell(int cell) {
        return std::max(0, std::min(WorldLayout::CELL_SKYLINE, cell));
    }

    // 2/3/4-arg lookup (4th arg bool = emissiveLamp; backward-compatible with world_props)
    MeshBuilder& get(int cell, MatId mat, bool castShadow = true, bool emissiveLamp = false) {
        int c = clampCell(cell);
        BatchLod lod = (c == WorldLayout::CELL_SKYLINE)
                     ? LOD_MACRO
                     : (emissiveLamp ? LOD_DETAIL : LOD_OBSTACLE);
        return buckets[{c, mat, castShadow, emissiveLamp, lod}];
    }

    // Explicit LOD tier lookup (strongly typed BatchLod -> zero overload ambiguity with bool!)
    MeshBuilder& get(int cell, MatId mat, bool castShadow, BatchLod lod, bool emissiveLamp = false) {
        return buckets[{clampCell(cell), mat, castShadow, emissiveLamp, lod}];
    }

    // Auto-routed spatial cell lookup by world (x, z)
    MeshBuilder& getAt(float x, float z, MatId mat, bool castShadow = true,
                       BatchLod lod = LOD_OBSTACLE, bool emissiveLamp = false) {
        return buckets[{spatialCell(x, z), mat, castShadow, emissiveLamp, lod}];
    }

    // Far skyline / backdrop lookup (CELL_SKYLINE, no shadow, LOD_MACRO)
    MeshBuilder& getSkyline(MatId mat, bool emissiveLamp = false) {
        return buckets[{WorldLayout::CELL_SKYLINE, mat, false, emissiveLamp, LOD_MACRO}];
    }

    // Emissive stadium/street lamp lens helper
    MeshBuilder& getLamp(int cell, MatId mat = MAT_METAL_CHROME) {
        return buckets[{clampCell(cell), mat, false, true, LOD_DETAIL}];
    }

    // Implemented in world_props.cpp: uploads non-empty buckets into World::addBatch
    // setting batch.cellId (0..64), batch.lodTier, and batch.castShadowFar = (castShadow && lod != LOD_DETAIL).
    void flush(World& world, const MaterialLibrary& lib);
};

// ============================================================================
// ANALYTIC COLLISION PRIMITIVES (HEIGHT FIELDS, MULTI-BOWLS, SPLINE RIBBONS)
// ============================================================================

enum HFKind : uint8_t {
    HF_LINEAR_X = 0, // linear slope along X: p0 at x0 -> p1 at x1
    HF_LINEAR_Z,     // linear slope along Z: p0 at z0 -> p1 at z1
    HF_QP_POS_X,     // curved quarterpipe rising toward +X (baseY=p0, H=p1, k=p2)
    HF_QP_NEG_X,     // curved quarterpipe rising toward -X
    HF_QP_NEG_Z,     // curved quarterpipe rising toward -Z
    HF_QP_POS_Z,     // curved quarterpipe rising toward +Z
    HF_MEGA_ROLLIN,  // smooth C1 S-curve drop along +X: p0 at x0 -> p1 at x1
    HF_MEGA_KICKER,  // parabolic launch kicker along +X: p0 + (p1-p0)*u^2
    HF_MEGA_LANDING, // rolled entry nose (x0..p2) + smooth C1 downslope (p2..x1)
    HF_VOLCANO,      // concave 4-sided pyramid/volcano: p0=baseY, p1=H, p2=k, p3=topFrac, p4=(roundBase>0.5)
    HF_CULVERT_X,    // circular culvert trough along X (curves in Z): p0=botY, p1=wallH, p2=k=sin(arc), p3=flatHalfW
    HF_CULVERT_Z     // circular culvert trough along Z (curves in X): p0=botY, p1=wallH, p2=k=sin(arc), p3=flatHalfW
};

struct HeightField {
    float x0 = 0.0f, z0 = 0.0f, x1 = 0.0f, z1 = 0.0f;
    HFKind kind = HF_LINEAR_X;
    float p0 = 0.0f, p1 = 0.0f, p2 = 0.968f, p3 = 0.0f, p4 = 0.0f;
    SurfaceType surf = SURF_CONCRETE;
    bool steep = false; // generous step tolerance for fast vert / curved transitions

    bool eval(float x, float z, float& outY, Vec3& outNorm) const {
        if (x < x0 || x > x1 || z < z0 || z > z1) return false;
        switch (kind) {
        case HF_LINEAR_X: {
            float span = std::max(x1 - x0, 1e-4f);
            float t = clampf((x - x0) / span, 0.0f, 1.0f);
            outY = p0 + t * (p1 - p0);
            float dydx = (p1 - p0) / span;
            outNorm = Vec3(-dydx, 1.0f, 0.0f).normalized();
            return true;
        }
        case HF_LINEAR_Z: {
            float span = std::max(z1 - z0, 1e-4f);
            float t = clampf((z - z0) / span, 0.0f, 1.0f);
            outY = p0 + t * (p1 - p0);
            float dydz = (p1 - p0) / span;
            outNorm = Vec3(0.0f, 1.0f, -dydz).normalized();
            return true;
        }
        case HF_QP_POS_X:
        case HF_QP_NEG_X: {
            float span = std::max(x1 - x0, 1e-4f);
            float u = (kind == HF_QP_POS_X) ? (x - x0) / span : (x1 - x) / span;
            u = clampf(u, 0.0f, 1.0f);
            float k = clampf(p2, 0.10f, 0.992f);
            float denom = 1.0f - std::sqrt(1.0f - k * k);
            float s = k * u;
            float rt = std::sqrt(std::max(1e-5f, 1.0f - s * s));
            outY = p0 + p1 * (1.0f - rt) / denom;
            float dydu = p1 * (k * s / rt) / denom;
            float dydx = (kind == HF_QP_POS_X ? 1.0f : -1.0f) * (dydu / span);
            outNorm = Vec3(-dydx, 1.0f, 0.0f).normalized();
            return true;
        }
        case HF_QP_POS_Z:
        case HF_QP_NEG_Z: {
            float span = std::max(z1 - z0, 1e-4f);
            float u = (kind == HF_QP_POS_Z) ? (z - z0) / span : (z1 - z) / span;
            u = clampf(u, 0.0f, 1.0f);
            float k = clampf(p2, 0.10f, 0.992f);
            float denom = 1.0f - std::sqrt(1.0f - k * k);
            float s = k * u;
            float rt = std::sqrt(std::max(1e-5f, 1.0f - s * s));
            outY = p0 + p1 * (1.0f - rt) / denom;
            float dydu = p1 * (k * s / rt) / denom;
            float dydz = (kind == HF_QP_POS_Z ? 1.0f : -1.0f) * (dydu / span);
            outNorm = Vec3(0.0f, 1.0f, -dydz).normalized();
            return true;
        }
        case HF_MEGA_ROLLIN: {
            float span = std::max(x1 - x0, 1e-4f);
            float t = clampf((x - x0) / span, 0.0f, 1.0f);
            float sm = t * t * (3.0f - 2.0f * t);
            outY = p0 + (p1 - p0) * sm;
            float dydx = ((p1 - p0) / span) * 6.0f * t * (1.0f - t);
            outNorm = Vec3(-dydx, 1.0f, 0.0f).normalized();
            return true;
        }
        case HF_MEGA_KICKER: {
            float span = std::max(x1 - x0, 1e-4f);
            float u = clampf((x - x0) / span, 0.0f, 1.0f);
            outY = p0 + (p1 - p0) * (u * u);
            float dydx = ((p1 - p0) / span) * 2.0f * u;
            outNorm = Vec3(-dydx, 1.0f, 0.0f).normalized();
            return true;
        }
        case HF_MEGA_LANDING: {
            float xApex = p2;
            if (x < xApex) {
                float lipW = std::max(xApex - x0, 0.1f);
                float u = clampf((x - x0) / lipW, 0.0f, 1.0f);
                float rem = 1.0f - u;
                outY = p0 - 0.35f * rem * rem;
                float dydx = (0.70f * rem) / lipW;
                outNorm = Vec3(-dydx, 1.0f, 0.0f).normalized();
            } else {
                float span = std::max(x1 - xApex, 0.1f);
                float t = clampf((x - xApex) / span, 0.0f, 1.0f);
                float sm = t * t * (3.0f - 2.0f * t);
                outY = p0 + (p1 - p0) * sm;
                float dydx = ((p1 - p0) / span) * 6.0f * t * (1.0f - t);
                outNorm = Vec3(-dydx, 1.0f, 0.0f).normalized();
            }
            return true;
        }
        case HF_VOLCANO: {
            float cx = 0.5f * (x0 + x1), cz = 0.5f * (z0 + z1);
            float hx = std::max(0.5f * (x1 - x0), 0.1f);
            float hz = std::max(0.5f * (z1 - z0), 0.1f);
            float tf = clampf(p3 > 0.01f ? p3 : 0.24f, 0.05f, 0.75f);
            float k  = clampf(p2, 0.10f, 0.985f);
            float denom = 1.0f - std::sqrt(1.0f - k * k);
            bool roundBase = (p4 > 0.5f);
            if (roundBase) {
                float nx = (x - cx) / hx, nz = (z - cz) / hz;
                float r = std::hypot(nx, nz);
                if (r > 1.0f) return false;
                if (r <= tf) {
                    outY = p0 + p1;
                    outNorm = {0.0f, 1.0f, 0.0f};
                    return true;
                }
                float u = clampf((1.0f - r) / std::max(1.0f - tf, 0.05f), 0.0f, 1.0f);
                float s = k * u;
                float rt = std::sqrt(std::max(1e-5f, 1.0f - s * s));
                outY = p0 + p1 * (1.0f - rt) / denom;
                float dydu = p1 * (k * s / rt) / denom;
                float invR = 1.0f / std::max(r, 1e-4f);
                float gx = (nx * invR) * dydu / (hx * std::max(1.0f - tf, 0.05f));
                float gz = (nz * invR) * dydu / (hz * std::max(1.0f - tf, 0.05f));
                outNorm = Vec3(gx, 1.0f, gz).normalized();
                return true;
            } else {
                float ax = std::fabs(x - cx) / hx;
                float az = std::fabs(z - cz) / hz;
                float r = std::max(ax, az);
                if (r <= tf) {
                    outY = p0 + p1;
                    outNorm = {0.0f, 1.0f, 0.0f};
                    return true;
                }
                float u = clampf((1.0f - r) / std::max(1.0f - tf, 0.05f), 0.0f, 1.0f);
                float s = k * u;
                float rt = std::sqrt(std::max(1e-5f, 1.0f - s * s));
                outY = p0 + p1 * (1.0f - rt) / denom;
                float dydu = p1 * (k * s / rt) / denom;
                if (ax >= az) {
                    float sgn = (x >= cx) ? 1.0f : -1.0f;
                    float slope = dydu / (hx * std::max(1.0f - tf, 0.05f));
                    outNorm = Vec3(sgn * slope, 1.0f, 0.0f).normalized();
                } else {
                    float sgn = (z >= cz) ? 1.0f : -1.0f;
                    float slope = dydu / (hz * std::max(1.0f - tf, 0.05f));
                    outNorm = Vec3(0.0f, 1.0f, sgn * slope).normalized();
                }
                return true;
            }
        }
        case HF_CULVERT_X: {
            float zc = 0.5f * (z0 + z1);
            float hz = std::max(0.5f * (z1 - z0), 0.1f);
            float dz = z - zc;
            float absD = std::fabs(dz);
            float flatH = clampf(p3, 0.0f, hz * 0.8f);
            if (absD <= flatH) {
                outY = p0;
                outNorm = {0.0f, 1.0f, 0.0f};
                return true;
            }
            float span = std::max(hz - flatH, 0.05f);
            float u = clampf((absD - flatH) / span, 0.0f, 1.0f);
            float k = clampf(p2, 0.10f, 0.990f);
            float denom = 1.0f - std::sqrt(1.0f - k * k);
            float s = k * u;
            float rt = std::sqrt(std::max(1e-5f, 1.0f - s * s));
            outY = p0 + p1 * (1.0f - rt) / denom;
            float dydu = p1 * (k * s / rt) / denom;
            float sgn = (dz >= 0.0f) ? 1.0f : -1.0f;
            float dydz = sgn * (dydu / span);
            outNorm = Vec3(0.0f, 1.0f, -dydz).normalized();
            return true;
        }
        case HF_CULVERT_Z: {
            float xc = 0.5f * (x0 + x1);
            float hx = std::max(0.5f * (x1 - x0), 0.1f);
            float dx = x - xc;
            float absD = std::fabs(dx);
            float flatH = clampf(p3, 0.0f, hx * 0.8f);
            if (absD <= flatH) {
                outY = p0;
                outNorm = {0.0f, 1.0f, 0.0f};
                return true;
            }
            float span = std::max(hx - flatH, 0.05f);
            float u = clampf((absD - flatH) / span, 0.0f, 1.0f);
            float k = clampf(p2, 0.10f, 0.990f);
            float denom = 1.0f - std::sqrt(1.0f - k * k);
            float s = k * u;
            float rt = std::sqrt(std::max(1e-5f, 1.0f - s * s));
            outY = p0 + p1 * (1.0f - rt) / denom;
            float dydu = p1 * (k * s / rt) / denom;
            float sgn = (dx >= 0.0f) ? 1.0f : -1.0f;
            float dydx = sgn * (dydu / span);
            outNorm = Vec3(-dydx, 1.0f, 0.0f).normalized();
            return true;
        }
        }
        return false;
    }
};

// Parametric Multi-Bowl Descriptor (supports Clover, Kidney, Mega Vert Bowl,
// and optional open angular channel sector where two pools join cleanly!).
struct BowlDef {
    Vec3  center{0.0f, 0.0f, 0.0f}; // Deck-level (x, deckY, z)
    float baseR  = 10.0f;
    float depth  = 2.6f;
    float transW = 3.4f;
    float curveK = 0.968f;
    // Polar contour harmonics:
    // R(th) = baseR + c1*cos(th) + s1*sin(th) + c2*cos(2th) + s2*sin(2th) + c3*cos(3th) + s3*sin(3th)
    float c1 = 0.0f, s1 = 0.0f;
    float c2 = 0.0f, s2 = 0.0f;
    float c3 = 0.0f, s3 = 0.0f;
    // Optional open channel sector (omits transition wall inside [channelAngle ± channelHalfAngle]
    // so an explicit saddle/channel ramp cleanly connects Clover & Kidney bowls!)
    bool  hasChannelOpening = false;
    float channelAngle      = 0.0f;
    float channelHalfAngle  = 0.0f;
    SurfaceType surf = SURF_CONCRETE;

    float rimRadius(float th) const {
        return baseR
             + c1 * std::cos(th)        + s1 * std::sin(th)
             + c2 * std::cos(2.0f * th) + s2 * std::sin(2.0f * th)
             + c3 * std::cos(3.0f * th) + s3 * std::sin(3.0f * th);
    }

    float rimRadiusDeriv(float th) const {
        return -c1 * std::sin(th)          + s1 * std::cos(th)
             - 2.0f * c2 * std::sin(2.0f * th) + 2.0f * s2 * std::cos(2.0f * th)
             - 3.0f * c3 * std::sin(3.0f * th) + 3.0f * s3 * std::cos(3.0f * th);
    }

    float maxRimRadius() const {
        return baseR + std::fabs(c1) + std::fabs(s1)
                     + std::fabs(c2) + std::fabs(s2)
                     + std::fabs(c3) + std::fabs(s3) + 0.5f;
    }

    void aabbXZ(float& mnX, float& mnZ, float& mxX, float& mxZ) const {
        float mr = maxRimRadius();
        mnX = center.x - mr; mxX = center.x + mr;
        mnZ = center.z - mr; mxZ = center.z + mr;
    }

    bool eval(float x, float z, float& outY, Vec3& outNorm, bool& outOnWall) const {
        float dx = x - center.x;
        float dz = z - center.z;
        float r  = std::hypot(dx, dz);
        float theta = (r > 1e-5f) ? std::atan2(dz, dx) : 0.0f;
        float R = rimRadius(theta);
        if (r >= R) return false;

        float rFlat = std::max(0.5f, R - transW);
        if (r <= rFlat) {
            outY = center.y - depth;
            outNorm = {0.0f, 1.0f, 0.0f};
            outOnWall = false;
            return true;
        }

        // Inside open channel neck -> yield to connecting channel saddle ramp
        if (hasChannelOpening && std::fabs(wrapAngle(theta - channelAngle)) < channelHalfAngle) {
            return false;
        }

        float u = clampf((r - rFlat) / std::max(transW, 0.1f), 0.0f, 1.0f);
        float k = clampf(curveK, 0.10f, 0.992f);
        float denom = 1.0f - std::sqrt(1.0f - k * k);
        float s = k * u;
        float rt = std::sqrt(std::max(1e-5f, 1.0f - s * s));
        outY = (center.y - depth) + depth * (1.0f - rt) / denom;

        float dydu = depth * (k * s / rt) / denom;
        float dfdr = dydu / std::max(transW, 0.1f);
        float Rp = rimRadiusDeriv(theta);
        float dfdthOverR = -dydu * Rp / (std::max(transW, 0.1f) * std::max(r, 0.5f));
        float ca = dx / r, sa = dz / r;
        float dydx = dfdr * ca - dfdthOverR * sa;
        float dydz = dfdr * sa + dfdthOverR * ca;
        outNorm = Vec3(-dydx, 1.0f, -dydz).normalized();
        outOnWall = true;
        return true;
    }
};

// Continuous Banked Highway & Curved Concrete Drainage Ditch Collision Primitive.
// Evaluates the exact same SplineRibbonNode + evalRibbonCrossSection() math as geom.h!
struct SplineRibbon {
    struct SegCache {
        float ax = 0.0f, az = 0.0f;
        float dirX = 1.0f, dirZ = 0.0f;
        float rgtX = 0.0f, rgtZ = 1.0f;
        float horizLen = 1.0f;
        float dyds = 0.0f;
        float mnX = 0.0f, mnZ = 0.0f, mxX = 0.0f, mxZ = 0.0f;
    };

    std::vector<SplineRibbonNode> nodes;
    std::vector<SegCache> segs;
    SurfaceType surf = SURF_CONCRETE;
    bool alwaysOnRamp = true; // enables downhill speed tuck & transition energy conservation
    bool isDitch      = false;

    void finalize() {
        segs.clear();
        if (nodes.size() < 2) return;
        segs.reserve(nodes.size() - 1);
        for (size_t i = 0; i + 1 < nodes.size(); i++) {
            const auto& a = nodes[i];
            const auto& b = nodes[i + 1];
            float dx = b.pos.x - a.pos.x;
            float dz = b.pos.z - a.pos.z;
            float hLen = std::hypot(dx, dz);
            SegCache sc;
            sc.ax = a.pos.x;
            sc.az = a.pos.z;
            sc.horizLen = std::max(hLen, 1e-4f);
            sc.dirX = (hLen > 1e-5f) ? (dx / hLen) : 1.0f;
            sc.dirZ = (hLen > 1e-5f) ? (dz / hLen) : 0.0f;
            // Right-handed right vector = (-dirZ, 0, dirX)
            sc.rgtX = -sc.dirZ;
            sc.rgtZ =  sc.dirX;
            sc.dyds = (b.pos.y - a.pos.y) / sc.horizLen;

            float maxW = std::max(a.halfWidth + a.wallWidth + a.deckWidth,
                                  b.halfWidth + b.wallWidth + b.deckWidth) + 0.75f;
            sc.mnX = std::min(a.pos.x, b.pos.x) - maxW;
            sc.mxX = std::max(a.pos.x, b.pos.x) + maxW;
            sc.mnZ = std::min(a.pos.z, b.pos.z) - maxW;
            sc.mxZ = std::max(a.pos.z, b.pos.z) + maxW;
            segs.push_back(sc);
        }
    }

    bool evalSegment(int segIdx, float x, float z,
                     float& outY, Vec3& outNorm, bool& outOnWall, float& outAbsLat) const {
        if (segIdx < 0 || segIdx >= (int)segs.size()) return false;
        const auto& sc = segs[segIdx];
        if (x < sc.mnX || x > sc.mxX || z < sc.mnZ || z > sc.mxZ) return false;

        float rx = x - sc.ax;
        float rz = z - sc.az;
        float proj = rx * sc.dirX + rz * sc.dirZ;
        float tRaw = proj / sc.horizLen;
        // Slight longitudinal overlap margin prevents hairline seams on banked S-curve bends
        if (tRaw < -0.05f || tRaw > 1.05f) return false;

        float t = clampf(tRaw, 0.0f, 1.0f);
        const auto& na = nodes[segIdx];
        const auto& nb = nodes[segIdx + 1];

        SplineRibbonNode nd;
        nd.pos        = na.pos.lerp(nb.pos, t);
        nd.halfWidth  = lerpf(na.halfWidth,  nb.halfWidth,  t);
        nd.bankRad    = lerpf(na.bankRad,    nb.bankRad,    t);
        nd.wallWidth  = lerpf(na.wallWidth,  nb.wallWidth,  t);
        nd.wallHeight = lerpf(na.wallHeight, nb.wallHeight, t);
        nd.wallK      = lerpf(na.wallK,      nb.wallK,      t);
        nd.deckWidth  = lerpf(na.deckWidth,  nb.deckWidth,  t);

        float lat = rx * sc.rgtX + rz * sc.rgtZ;
        float yRel = 0.0f, dydLat = 0.0f;
        if (!evalRibbonCrossSection(nd, lat, yRel, dydLat, outOnWall)) return false;

        outY = nd.pos.y + yRel;
        outAbsLat = std::fabs(lat);
        Vec3 dPds(sc.dirX, sc.dyds, sc.dirZ);
        Vec3 dPdLat(sc.rgtX, dydLat, sc.rgtZ);
        Vec3 n = dPdLat.cross(dPds).normalized();
        if (n.y < 0.0f) n = -n;
        outNorm = n;
        if (alwaysOnRamp) outOnWall = true;
        return true;
    }
};

// ============================================================================
// SHARED WORLD BUILD CONTEXT & PARALLEL DISTRICT BUILDER PROTOTYPES
// ============================================================================

struct GroundCutout {
    float x0 = 0.0f, z0 = 0.0f, x1 = 0.0f, z1 = 0.0f;
};

struct WorldBuildContext {
    World& world;
    ParkBatcher& batcher;
    std::vector<HeightField>& fields;
    std::vector<BowlDef>& bowls;
    std::vector<SplineRibbon>& ribbons;
    std::vector<GroundCutout>& cutouts;

    // Core primitive registration
    void addSolid(const SolidBox& s)      { world.addSolid(s); }
    int  addEdge(const GrindEdge& e)      { return world.addEdge(e); }
    void addGap(const GapZone& g)         { world.addGap(g); }
    void addFloodlight(const Vec3& p)     { world.addFloodlight(p); }
    void addField(const HeightField& hf)  { fields.push_back(hf); }
    void addBowl(const BowlDef& bd)       { bowls.push_back(bd); }
    void addCutout(const GroundCutout& c) { cutouts.push_back(c); }
    void addRibbon(SplineRibbon&& sr) {
        sr.finalize();
        ribbons.push_back(std::move(sr));
    }

    // Living-city traffic, AI skater routes, Hill Bomb gates & spatial reverb zones
    void addTrafficLane(const RoadLane& lane) { world.addTrafficLane(lane); }
    void addTrafficLane(std::vector<Vec3> waypoints, bool closed, float speed) {
        world.addTrafficLane(std::move(waypoints), closed, speed);
    }
    void addAiSkaterPath(const RoadLane& path) { world.addAiSkaterPath(path); }
    void addAiSkaterPath(std::vector<Vec3> waypoints, bool closed, float speed) {
        world.addAiSkaterPath(std::move(waypoints), closed, speed);
    }
    void addRaceGate(const RaceGate& g) { world.addRaceGate(g); }
    void addRaceGate(const Vec3& pos, const Vec3& fwd, float halfWidth) {
        world.addRaceGate(pos, fwd, halfWidth);
    }
    void addReverbZone(const AABB& box, float amount = 0.85f) {
        world.addReverbZone(box, amount);
    }
    void addSecretSpot(const SecretSpot& s) { world.addSecretSpot(s); }
    void addSecretSpot(const Vec3& pos, const char* name, const char* hint,
                       int districtIdx, int rewardBoards = 5000) {
        world.addSecretSpot(pos, name, hint, districtIdx, rewardBoards);
    }

    // Convenience analytic heightfield helper
    void addHF(float x0, float z0, float x1, float z1, HFKind kind,
               float p0, float p1, float p2 = 0.968f,
               SurfaceType surf = SURF_CONCRETE, bool steep = false,
               float p3 = 0.0f, float p4 = 0.0f) {
        fields.push_back({x0, z0, x1, z1, kind, p0, p1, p2, p3, p4, surf, steep});
    }

    // Chained polyline of GrindEdges linked via prevEdge / nextEdge
    void addEdgeChain(const std::vector<Vec3>& pts, const Vec3& normal,
                      EdgeType type, bool closedLoop = false) {
        if (pts.size() < 2) return;
        int count = closedLoop ? (int)pts.size() : (int)pts.size() - 1;
        int base = (int)world.edges().size();
        for (int i = 0; i < count; i++) {
            Vec3 a = pts[i];
            Vec3 b = pts[(i + 1) % pts.size()];
            int prev = (i > 0) ? (base + i - 1) : (closedLoop ? (base + count - 1) : -1);
            int next = (i + 1 < count) ? (base + i + 1) : (closedLoop ? base : -1);
            world.addEdge({a, b, normal, type, prev, next});
        }
    }

    // 4 perimeter grind edges around a rectangular ledge top
    void addLedgeBoxEdges(float x0, float z0, float x1, float z1, float y,
                          EdgeType type = EDGE_LEDGE) {
        world.addEdge({{x0, y, z0}, {x1, y, z0}, {0, 1, 0}, type, -1, -1});
        world.addEdge({{x0, y, z1}, {x1, y, z1}, {0, 1, 0}, type, -1, -1});
        world.addEdge({{x0, y, z0}, {x0, y, z1}, {0, 1, 0}, type, -1, -1});
        world.addEdge({{x1, y, z0}, {x1, y, z1}, {0, 1, 0}, type, -1, -1});
    }

    // Beveled skateable concrete/marble ledge + metallic angle-iron coping + solid + edges
    void addCopingLedge(float x0, float z0, float x1, float z1, float y0, float y1,
                        MatId bodyMat = MAT_CONCRETE_PLAZA, bool metalTrim = true,
                        EdgeType edgeType = EDGE_LEDGE, BatchLod lod = LOD_OBSTACLE) {
        float cx = 0.5f * (x0 + x1), cz = 0.5f * (z0 + z1);
        int cell = spatialCell(cx, cz);
        auto& body = batcher.get(cell, bodyMat, true, lod);
        body.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        body.setUVScale(0.45f);
        body.bevelBoxMinMax({x0, y0, z0}, {x1, y1, z1}, 0.032f, false, 0.72f);

        if (metalTrim) {
            auto& chrom = batcher.get(cell, MAT_METAL_CHROME, true, lod);
            chrom.setColor({0.95f, 0.96f, 0.99f}, 1.0f);
            chrom.setUVScale(1.0f);
            float t = 0.022f;
            chrom.boxMinMax({x0 - 0.003f, y1 - 0.008f, z0 - 0.003f}, {x1 + 0.003f, y1 + 0.007f, z0 + t}, false, 0.95f);
            chrom.boxMinMax({x0 - 0.003f, y1 - 0.008f, z1 - t},      {x1 + 0.003f, y1 + 0.007f, z1 + 0.003f}, false, 0.95f);
            chrom.boxMinMax({x0 - 0.003f, y1 - 0.008f, z0},          {x0 + t,      y1 + 0.007f, z1}, false, 0.95f);
            chrom.boxMinMax({x1 - t,      y1 - 0.008f, z0},          {x1 + 0.003f, y1 + 0.007f, z1}, false, 0.95f);
        }

        world.addSolid({{x0, y0, z0}, {x1, y1, z1}, SURF_CONCRETE});
        addLedgeBoxEdges(x0, z0, x1, z1, y1 + 0.01f, edgeType);
    }

    // Elevated deck safety guardrail (visual posts + top/mid rails; optionally grindable)
    void addDeckRail(const Vec3& a, const Vec3& b, float railH = 1.15f,
                     bool addGrind = false, BatchLod lod = LOD_OBSTACLE) {
        Vec3 mid = (a + b) * 0.5f;
        auto& chrom = batcher.getAt(mid.x, mid.z, MAT_METAL_CHROME, true, lod);
        chrom.setColor({0.94f, 0.95f, 0.98f}, 1.0f);
        chrom.setUVScale(1.0f);
        chrom.cylinder(a + Vec3(0, railH, 0),        b + Vec3(0, railH, 0),        0.040f, 8, true);
        chrom.cylinder(a + Vec3(0, railH * 0.5f, 0), b + Vec3(0, railH * 0.5f, 0), 0.026f, 6, true);
        int posts = std::max(2, (int)std::round((b - a).len() / 2.5f));
        for (int i = 0; i <= posts; i++) {
            Vec3 p = a.lerp(b, i / (float)posts);
            chrom.cylinder(p, p + Vec3(0, railH + 0.03f, 0), 0.030f, 8, true);
        }
        if (addGrind) {
            world.addEdge({a + Vec3(0, railH + 0.02f, 0), b + Vec3(0, railH + 0.02f, 0),
                           {0, 1, 0}, EDGE_RAIL, -1, -1});
        }
    }
};

// Parallel district builders (5 independent .cpp translation units, zero conflicts!)
// Core Districts 1-6:
void buildDowntownAndUniversity(WorldBuildContext& ctx);
void buildMemorialParkAndMegaQuarry(WorldBuildContext& ctx);
void buildWaterfrontAndObservatoryHill(WorldBuildContext& ctx);
// V4 Outer Districts 7-10:
void buildDamAndSuburbs(WorldBuildContext& ctx);
void buildHarborAndPelicanIsland(WorldBuildContext& ctx);
// Shared building blocks for pedestrian skate lots (defined in world_northside.cpp)
struct LotRng {
    unsigned s;
    float f() { s = s * 1664525u + 1013904223u; return (float)((s >> 8) & 0xFFFFu) / 65535.0f; }
    float r(float a, float b) { return a + (b - a) * f(); }
    int i(int n) { return std::min(n - 1, (int)(f() * (float)n)); }
};
namespace world_lot {
void paveRect(WorldBuildContext& ctx, float x0, float z0, float x1, float z1, float y,
              MatId mat, const Vec3& tint, float uv);
void grassRect(WorldBuildContext& ctx, float x0, float z0, float x1, float z1, float y = 0.02f);
void addTerrace(WorldBuildContext& ctx, float x0, float z0, float x1, float z1, float y0, float y1);
void addBankZ(WorldBuildContext& ctx, float x0, float x1, float z0, float z1, float yAtZ0, float yAtZ1);
void addBankX(WorldBuildContext& ctx, float x0, float x1, float z0, float z1, float yAtX0, float yAtX1);
void addStairSet(WorldBuildContext& ctx, float x0, float x1, float zTop, float yTop, float yBot,
                 const char* gapName, int gapScore);
void addTree(WorldBuildContext& ctx, const Vec3& p, LotRng& rng, float lo = 1.2f, float hi = 1.7f);
void addLawnPlanter(WorldBuildContext& ctx, float x0, float z0, float x1, float z1, float y, float h,
                    int trees, LotRng& rng);
void addBrickGlassBlock(WorldBuildContext& ctx, float x0, float z0, float x1, float z1, float baseY,
                        float height, const Vec3& brickTint, LotRng& rng);
void addGlassTower(WorldBuildContext& ctx, float cx, float cz, float w, float h, LotRng& rng);
} // namespace world_lot

// Northside Terraces skate lot north of Foothill Blvd:
void buildNorthsideInfill(WorldBuildContext& ctx);

// Street spots on every open area of the finished city (world_spots.cpp)
struct WorldGroundQuery {
    bool (*road)(float x, float z);
    bool (*water)(float x, float z);
    std::vector<Vec2> keepClear;    // warp points
};
void buildStreetSpots(WorldBuildContext& ctx, const WorldGroundQuery& ground);
// Port and seafront furniture, see world_harbor_dress.cpp; after the street spots, it changes no random numbers
void dressHarbor(WorldBuildContext& ctx);
void dressPromenade(WorldBuildContext& ctx);
