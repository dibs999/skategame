// Port Carverton 6-district open world: analytic rideable height fields, multi-bowls,
// banked spline highways & concrete ditches, solid obstacles, chained grind edges,
// landmark gap triggers, warp points, spatial queries, and cell-batched PBR scenery.
#pragma once
#include "math3d.h"
#include "glcore.h"
#include "skater_pose.h"
#include "texgen.h"
#include <cstdint>
#include <vector>
#include <string>

struct WorldSpatialIndex;

struct WarpPoint {
    Vec3 pos{0.0f, 0.0f, 0.0f};
    float yaw = 0.0f;
    const char* name = "";
    const char* district = "";
};

struct GrindEdge {
    Vec3 a{0, 0, 0};
    Vec3 b{0, 0, 0};
    Vec3 normal{0, 1, 0};           // outward/upward edge normal
    EdgeType type = EDGE_LEDGE;
    int prevEdge = -1;              // chained neighbor at endpoint 'a' (-1 if none)
    int nextEdge = -1;              // chained neighbor at endpoint 'b' (-1 if none)
};

struct GapZone {
    Vec3 mn{0, 0, 0};
    Vec3 mx{0, 0, 0};
    std::string name;
    int pts = 500;
};

struct SolidBox {
    Vec3 mn{0, 0, 0};
    Vec3 mx{0, 0, 0};
    SurfaceType surf = SURF_CONCRETE;
};

struct SupportInfo {
    float y = 0.0f;
    Vec3 normal{0, 1, 0};
    SurfaceType surf = SURF_CONCRETE;
    bool onRamp = false;
    bool onBowl = false;
};

struct WallHit {
    bool hit = false;
    Vec3 pos{0, 0, 0};
    Vec3 normal{0, 1, 0};
    float dist = 0.0f;
    SurfaceType surf = SURF_CONCRETE;
};

struct DrawBatch {
    Mesh mesh;
    MatId matId = MAT_CONCRETE_PLAZA;
    Material mat;                   // resolved material (from MaterialLibrary + optional overrides)
    Mat4 model;
    AABB worldBounds;
    bool castShadow = true;
    bool castShadowFar = true;      // false for small LOD_DETAIL props (skipped in far shadow cascade)
    uint8_t lodTier = 0;            // 0=MACRO, 1=OBSTACLE, 2=DETAIL
    uint8_t cellId = 0;             // 0..15 playable spatial cell, 16=CELL_SKYLINE
};

struct World {
    // Open-world envelope & 4x4 spatial render grid constants (380m x 300m playable)
    static constexpr float WORLD_MIN_X = -190.0f;
    static constexpr float WORLD_MAX_X =  190.0f;
    static constexpr float WORLD_MIN_Z = -150.0f;
    static constexpr float WORLD_MAX_Z =  150.0f;
    static constexpr int   SPATIAL_COLS = 4;
    static constexpr int   SPATIAL_ROWS = 4;
    static constexpr int   CELL_COUNT   = 16;
    static constexpr int   CELL_SKYLINE = 16;
    static constexpr int   DISTRICT_COUNT = 6;

    // Key landmark parameters (shared across collision, props, warps, and backward compatibility)
    static constexpr float BOWL_X =  30.0f, BOWL_Z = -26.0f, BOWL_R = 9.8f, BOWL_D = 2.8f;
    static constexpr float PLAT_X0 = -44.0f, PLAT_X1 = -16.0f, PLAT_Z0 = -34.0f, PLAT_Z1 = -18.0f, PLAT_H = 2.16f;
    static constexpr float STAIR_X0 = -36.0f, STAIR_X1 = -24.0f, STAIR_Z0 = -18.0f, STAIR_D = 5.52f;
    static constexpr float MEGA_Z0 = 38.0f, MEGA_Z1 = 64.0f;
    static constexpr float STEP = 0.35f; // max rideable step-up

    // Lifecycle
    void build(const MaterialLibrary& lib);
    void destroy();

    // Surface & collision queries (O(1) accelerated via WorldSpatialIndex)
    SupportInfo supportInfo(float x, float z, float refY) const;
    float supportHeight(float x, float z, float refY) const;
    Vec3 supportNormal(float x, float z, float refY) const;
    SurfaceType supportSurface(float x, float z, float refY) const;

    // Push a sphere out of walls/park boundaries; returns hit info & modifies pos/vel.
    WallHit collideSphere(Vec3& pos, Vec3& vel, float radius = 0.28f) const;
    bool collideWalls(Vec3& pos, Vec3& vel, Vec3* outNormal = nullptr) const;

    // Segment raycast from a to b against solid world geometry (for camera & footplants).
    WallHit raycast(const Vec3& a, const Vec3& b) const;

    // Find closest grindable edge within maxDist of p (ignoring excludeEdge if >= 0).
    int findNearestGrind(const Vec3& p, float maxDist = 0.55f, int excludeEdge = -1) const;

    // District identification & quick-warp metadata (Districts 1..6)
    const std::vector<WarpPoint>& warpPoints() const { return m_warps; }
    const char* districtAt(float x, float z) const;
    int districtIndexAt(float x, float z) const; // 0..5 (District 1..6)
    void getBounds(float& minX, float& maxX, float& minZ, float& maxZ) const {
        minX = m_minX; maxX = m_maxX; minZ = m_minZ; maxZ = m_maxZ;
    }

    // Read-only accessors
    const std::vector<GrindEdge>& edges() const { return m_edges; }
    const std::vector<GapZone>& gaps() const { return m_gaps; }
    const std::vector<SolidBox>& solids() const { return m_solids; }
    const std::vector<DrawBatch>& batches() const { return m_batches; }
    const std::vector<DrawBatch>& waterBatches() const { return m_waterBatches; }
    const std::vector<Vec3>& floodlightPositions() const { return m_floodlights; }
    float oceanY() const { return m_oceanY; }
    Vec3 spawnPos() const { return m_spawnPos; }
    float spawnYaw() const { return m_spawnYaw; }

    // Construction helpers (used by world.cpp, district builders, and world_props.cpp)
    void addSolid(const SolidBox& s) { m_solids.push_back(s); }
    int addEdge(const GrindEdge& e) { m_edges.push_back(e); return (int)m_edges.size() - 1; }
    void addGap(const GapZone& g) { m_gaps.push_back(g); }
    void addFloodlight(const Vec3& p) { m_floodlights.push_back(p); }
    void addWarpPoint(const WarpPoint& wp) { m_warps.push_back(wp); }
    void setSpawn(const Vec3& pos, float yaw) { m_spawnPos = pos; m_spawnYaw = yaw; }
    void setOceanY(float y) { m_oceanY = y; }
    void addBatch(DrawBatch&& b) {
        if (!b.worldBounds.valid() && b.mesh.bounds.valid())
            b.worldBounds = b.mesh.bounds.transformed(b.model);
        m_batches.push_back(std::move(b));
    }
    void addWaterBatch(DrawBatch&& b) {
        if (!b.worldBounds.valid() && b.mesh.bounds.valid())
            b.worldBounds = b.mesh.bounds.transformed(b.model);
        m_waterBatches.push_back(std::move(b));
    }
    void setParkBounds(float minX, float maxX, float minZ, float maxZ) {
        m_minX = minX; m_maxX = maxX; m_minZ = minZ; m_maxZ = maxZ;
    }

private:
    std::vector<SolidBox> m_solids;
    std::vector<GrindEdge> m_edges;
    std::vector<GapZone> m_gaps;
    std::vector<WarpPoint> m_warps;
    std::vector<DrawBatch> m_batches;
    std::vector<DrawBatch> m_waterBatches;
    std::vector<Vec3> m_floodlights;

    WorldSpatialIndex* m_spatial = nullptr;

    float m_oceanY = -0.65f;
    Vec3 m_spawnPos{-58.0f, 0.0f, 24.0f};
    float m_spawnYaw = -0.35f;
    float m_minX = WORLD_MIN_X, m_maxX = WORLD_MAX_X;
    float m_minZ = WORLD_MIN_Z, m_maxZ = WORLD_MAX_Z;
};
