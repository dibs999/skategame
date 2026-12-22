// Varnhaven 10-district 800m x 640m open world: analytic rideable height fields, multi-bowls,
// banked spline highways & concrete ditches, solid obstacles, chained grind edges,
// landmark gap triggers, discoverable secret spots, warp points, spatial queries, and cell-batched PBR scenery.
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
    uint8_t cellId = 0;             // 0..63 playable spatial cell, 64=CELL_SKYLINE
};

// V3 Object Dropper placeable skate obstacle descriptor
struct DynamicProp {
    int   kind = 0;                 // 0=Kicker, 1=Quarterpipe, 2=Flatbar, 3=Ledge, 4=Funbox
    Vec3  pos{0.0f, 0.0f, 0.0f};
    float yaw = 0.0f;
};

// Waypoint polyline for living-city traffic lanes and AI skater routes
struct RoadLane {
    std::vector<Vec3> waypoints;
    bool  closed = true;
    float speed = 10.0f;
};

// Observatory Hill Hill Bomb checkpoint gate
struct RaceGate {
    Vec3  pos{0.0f, 0.0f, 0.0f};
    Vec3  fwd{1.0f, 0.0f, 0.0f};
    float halfWidth = 6.0f;
};

// Spatial audio reverb zone (Quarry culvert pipe, Ditch footbridge/culvert, sea-cave, underpasses)
struct ReverbZone {
    AABB  box;
    float amount = 0.85f;           // 0..1 target reverb wet mix inside box
};

// V4 Discoverable Secret Spot (Golden Skate Deck collectible)
struct SecretSpot {
    Vec3 pos{0.0f, 0.0f, 0.0f};
    const char* name = "";
    const char* hint = "";
    int districtIdx = 0;            // 0..9 (District 1..10)
    int rewardBoards = 5000;
};

struct World {
    // Open-world envelope & 8x8 spatial render grid constants (800m x 640m playable, 100m x 80m cells)
    static constexpr float WORLD_MIN_X = -400.0f;
    static constexpr float WORLD_MAX_X =  400.0f;
    static constexpr float WORLD_MIN_Z = -320.0f;
    static constexpr float WORLD_MAX_Z =  320.0f;
    static constexpr int   CELL_COLS    = 8;
    static constexpr int   CELL_ROWS    = 8;
    static constexpr int   SPATIAL_COLS = CELL_COLS;
    static constexpr int   SPATIAL_ROWS = CELL_ROWS;
    static constexpr int   CELL_COUNT   = 64;
    static constexpr int   CELL_SKYLINE = 64;
    static constexpr int   DISTRICT_COUNT = 10;
    static constexpr int   MAX_DYNAMIC_PROPS = 16;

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

    // Spatial reverb factor (0.7..1.0 inside Quarry culvert, Ditch underpass, Sea-Cave, etc.; smooth 2m portal fade)
    float reverbAt(float x, float y, float z) const {
        float best = 0.0f;
        constexpr float kFade = 2.0f;
        for (const auto& rz : m_reverbZones) {
            float dx = (x < rz.box.mn.x) ? (rz.box.mn.x - x) : ((x > rz.box.mx.x) ? (x - rz.box.mx.x) : 0.0f);
            float dy = (y < rz.box.mn.y) ? (rz.box.mn.y - y) : ((y > rz.box.mx.y) ? (y - rz.box.mx.y) : 0.0f);
            float dz = (z < rz.box.mn.z) ? (rz.box.mn.z - z) : ((z > rz.box.mx.z) ? (z - rz.box.mx.z) : 0.0f);
            float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 <= 0.0f) {
                if (rz.amount > best) best = rz.amount;
            } else if (d2 < kFade * kFade) {
                float t = 1.0f - std::sqrt(d2) / kFade;
                float amt = rz.amount * (t * t * (3.0f - 2.0f * t));
                if (amt > best) best = amt;
            }
        }
        return best;
    }

    // Object Dropper runtime props (implemented in world.cpp)
    void addDynamicProp(int kind, Vec3 pos, float yaw, const MaterialLibrary& mats);
    void clearDynamicProps();
    int dynamicPropCount() const { return (int)m_dynamicProps.size(); }
    const std::vector<DynamicProp>& dynamicProps() const { return m_dynamicProps; }
    const std::vector<DrawBatch>& dynamicPropBatches() const { return m_dynamicPropBatches; }

    // District identification & quick-warp metadata (Districts 1..10)
    const std::vector<WarpPoint>& warpPoints() const { return m_warps; }
    const char* districtAt(float x, float z) const;
    int districtIndexAt(float x, float z) const; // 0..9 (District 1..10)
    void getBounds(float& minX, float& maxX, float& minZ, float& maxZ) const {
        minX = m_minX; maxX = m_maxX; minZ = m_minZ; maxZ = m_maxZ;
    }

    // Read-only accessors
    const std::vector<GrindEdge>& edges() const { return m_edges; }
    const std::vector<GapZone>& gaps() const { return m_gaps; }
    const std::vector<SolidBox>& solids() const { return m_solids; }
    struct StreetSpot { Vec3 pos; float yaw = 0.0f; float halfLen = 0.0f; const char* design = ""; };
    const std::vector<StreetSpot>& streetSpots() const { return m_streetSpots; }
    void addStreetSpot(const StreetSpot& s) { m_streetSpots.push_back(s); }
    const std::vector<DrawBatch>& batches() const { return m_batches; }
    // Distance to the waterline, see shore.h; the water keeps it where other surfaces have roughness
    void setShoreMap(GLuint tex) { m_shoreTex = tex; for (auto& b : m_waterBatches) b.mat.ormTex = tex; }
    const std::vector<DrawBatch>& waterBatches() const { return m_waterBatches; }
    const std::vector<Vec3>& floodlightPositions() const { return m_floodlights; }
    const std::vector<RoadLane>& trafficLanes() const { return m_trafficLanes; }
    const std::vector<RoadLane>& aiSkaterPaths() const { return m_aiSkaterPaths; }
    const std::vector<RaceGate>& deathraceGates() const { return m_deathraceGates; }
    const std::vector<ReverbZone>& reverbZones() const { return m_reverbZones; }
    const std::vector<SecretSpot>& secretSpots() const { return m_secretSpots; }
    float oceanY() const { return m_oceanY; }
    Vec3 spawnPos() const { return m_spawnPos; }
    float spawnYaw() const { return m_spawnYaw; }

    // Construction helpers (used by world.cpp, district builders, and world_props.cpp)
    void addSolid(const SolidBox& s) { m_solids.push_back(s); }
    // Basins and the like: people walk round them although the ground is level (x0, z0, x1, z1)
    void addBasin(const Vec4& r) { m_basins.push_back(r); }
    const std::vector<Vec4>& basins() const { return m_basins; }
    // Places to sit: ground below the seat and the direction one looks in. All seats are 45 cm high,
    // a table in front is 74 cm
    struct Seat { Vec3 foot; float yaw; bool table; };
    void addSeat(const Vec3& foot, float yaw, bool table = false) { m_seats.push_back({foot, yaw, table}); }
    const std::vector<Seat>& seats() const { return m_seats; }
    int addEdge(const GrindEdge& e) { m_edges.push_back(e); return (int)m_edges.size() - 1; }
    void addGap(const GapZone& g) { m_gaps.push_back(g); }
    void addFloodlight(const Vec3& p) { m_floodlights.push_back(p); }
    void addWarpPoint(const WarpPoint& wp) { m_warps.push_back(wp); }
    void addTrafficLane(const RoadLane& lane) { m_trafficLanes.push_back(lane); }
    void addTrafficLane(std::vector<Vec3> waypoints, bool closed, float speed) {
        m_trafficLanes.push_back({std::move(waypoints), closed, speed});
    }
    void addAiSkaterPath(const RoadLane& path) { m_aiSkaterPaths.push_back(path); }
    void addAiSkaterPath(std::vector<Vec3> waypoints, bool closed, float speed) {
        m_aiSkaterPaths.push_back({std::move(waypoints), closed, speed});
    }
    void addRaceGate(const RaceGate& gate) { m_deathraceGates.push_back(gate); }
    void addRaceGate(const Vec3& pos, const Vec3& fwd, float halfWidth) {
        m_deathraceGates.push_back({pos, fwd, halfWidth});
    }
    void addReverbZone(const AABB& box, float amount = 0.85f) {
        m_reverbZones.push_back({box, clampf(amount, 0.0f, 1.0f)});
    }
    void addSecretSpot(const SecretSpot& s) { m_secretSpots.push_back(s); }
    void addSecretSpot(const Vec3& pos, const char* name, const char* hint,
                       int districtIdx, int rewardBoards = 5000) {
        m_secretSpots.push_back({pos, name, hint, districtIdx, rewardBoards});
    }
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
    std::vector<Vec4> m_basins;
    std::vector<Seat> m_seats;
    std::vector<GrindEdge> m_edges;
    std::vector<GapZone> m_gaps;
    std::vector<WarpPoint> m_warps;
    std::vector<DrawBatch> m_batches;
    std::vector<DrawBatch> m_waterBatches;
    GLuint m_shoreTex = 0;
    std::vector<Vec3> m_floodlights;
    std::vector<RoadLane> m_trafficLanes;
    std::vector<RoadLane> m_aiSkaterPaths;
    std::vector<StreetSpot> m_streetSpots;
    std::vector<RaceGate> m_deathraceGates;
    std::vector<ReverbZone> m_reverbZones;
    std::vector<SecretSpot> m_secretSpots;
    std::vector<DynamicProp> m_dynamicProps;
    std::vector<DrawBatch> m_dynamicPropBatches;
    size_t m_staticSolidCount = 0;
    size_t m_staticEdgeCount = 0;
    size_t m_staticFieldCount = 0;

    WorldSpatialIndex* m_spatial = nullptr;

    float m_oceanY = -0.65f;
    Vec3 m_spawnPos{-58.0f, 0.0f, 24.0f};
    float m_spawnYaw = -0.35f;
    float m_minX = WORLD_MIN_X, m_maxX = WORLD_MAX_X;
    float m_minZ = WORLD_MIN_Z, m_maxZ = WORLD_MAX_Z;
};
