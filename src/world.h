// Halvern Bay: a skate city district (plaza, skatepark, streets, boardwalk,
// rooftop, hill). Terrain is an analytic height field plus solid boxes; grind
// edges are explicit segments. buildCollision() fills all collision data without
// GL so it can be unit tested; build() adds the meshes on top.
#pragma once
#include "math3d.h"
#include "glcore.h"
#include "texgen.h"
#include <vector>

struct GrindEdge {
    Vec3 a, b;      // lip endpoints in world space
    bool rail;      // true = metal rail/handrail, false = ledge/hubba/coping
};

struct SolidBox {
    Vec3 mn, mx;
};

// Optional result of World::collideWalls: outward wall normal (horizontal) of the last
// face hit, plus top y and height of that solid (both 0 for the map boundary).
struct WallHit {
    Vec3 normal{0, 0, 0};
    float top = 0, height = 0;
};

// Scenery prop placed by the layout, turned into meshes by World::build.
enum PropType { P_BUILDING, P_TREE, P_LAMP, P_BENCH, P_TRASH, P_BOLLARD, P_HYDRANT,
                P_DUMPSTER, P_CAR, P_BILLBOARD, P_FENCE, P_PLANTER, P_WALL };
struct Prop {
    int type;
    Vec3 pos;       // ground center
    Vec3 size;      // half extents (meaning depends on type)
    int face = 2;   // building facade direction: 0 +x, 1 -x, 2 +z, 3 -z
                    // P_WALL: 1 = boundary wall painted on its -x face only, else freestanding
    int style = 0;  // building material / car colour / billboard art
    unsigned seed = 1;
};

// Named session spot (spawn point, minimap marker, teleport target).
struct Spot {
    const char* name;
    Vec3 pos;
    float yaw;      // heading, forward = (cos yaw, 0, sin yaw)
};

// Pedestrian walk path on flat ground (sidewalks, plaza, boardwalk): a polyline that is
// either a closed loop or walked back and forth between its ends (ambient.h).
struct WalkPath {
    std::vector<Vec3> pts;
    bool closed = false;
};

struct DropObject;   // Spot Builder object (builder.h)

struct World {
    std::vector<DrawItem> items;        // static scenery
    std::vector<GrindEdge> edges;       // grindable lips
    std::vector<SolidBox> solids;       // boxes for side collision + tops
    std::vector<Prop> props;            // scenery placed by buildCollision
    std::vector<Spot> spots;            // session spots
    std::vector<WalkPath> walkPaths;    // pedestrian paths (flat ground, outside solids)
    std::vector<Vec3> pigeonSpots;      // centres of the pigeon groups

    // Park parameters (shared between collision + meshes)
    static constexpr float BOWL_X = -34, BOWL_Z = -26, BOWL_R = 10, BOWL_D = 2.6f;
    static constexpr float PLAT_X0 = 12, PLAT_X1 = 28, PLAT_Z0 = -24, PLAT_Z1 = -6, PLAT_H = 1.5f;
    static constexpr float STAIR_X0 = 15.5f, STAIR_X1 = 24.5f, STAIR_Z0 = -6, STAIR_D = 2.0f;
    static constexpr float POOL_X = -64, POOL_Z = -26, POOL_R = 7, POOL_D = 2.2f;
    // Playable area (the skater is clamped inside, buildings and walls close it visually)
    static constexpr float WX0 = -100, WX1 = 112, WZ0 = -70, WZ1 = 76;
    static constexpr float MEGA_Z0 = 30, MEGA_Z1 = 50;
    // mega ramp kicker (linear, x KX0..KX1 up to KH) and landing (from LH at LX0 down to 0 at x 91)
    static constexpr float MEGA_KX0 = 70, MEGA_KX1 = 73, MEGA_KH = 2.6f;
    static constexpr float MEGA_LX0 = 78, MEGA_LH = 2.2f;
    // hill road run-out: quarter pipe from foot HILL_QX up to the graffiti wall at x 111
    static constexpr float HILL_QX = 108.8f, HILL_QH = 111 - HILL_QX;
    // north side wall of the run-out (x 108..112), taller than a vert air out of the quarter;
    // the south end stays open as the lane between the road foot and the street
    static constexpr float HILL_WH = 8.f;
    // Floodway Ditch: sunken concrete channel along x (analytic, in terrainHeight).
    // Flat bottom within DITCH_BW of the centre line, smooth banks up to the lip at
    // DITCH_RW, graded roll-ins over DITCH_END at both ends.
    static constexpr float DITCH_X0 = 64, DITCH_X1 = 104, DITCH_Z = 14;
    static constexpr float DITCH_BW = 2.0f, DITCH_RW = 5.0f, DITCH_D = 2.0f, DITCH_END = 7.0f;
    static constexpr float STEP = 0.35f;  // max step-up while riding

    float terrainHeight(float x, float z) const;
    // Highest support surface at (x,z) not above refY+STEP.
    float supportHeight(float x, float z, float refY) const;
    Vec3 supportNormal(float x, float z, float refY) const;
    // True if p is inside any solid box, whatever its height (used by the camera).
    bool insideSolid(const Vec3& p, float margin) const;
    // Push a position out of solid box walls horizontally; returns true if collided.
    // If hit is given it receives the wall normal and the solid's top and height.
    bool collideWalls(Vec3& pos, Vec3& vel, WallHit* hit = nullptr) const;
    // Find grind edge near point; returns edge index or -1. If `avoid` is given, edges
    // whose nearest point to p lies within avoidR of it are ignored (the exit point of
    // the edge just rolled off: that edge and every edge meeting it there). If `travel`
    // is given (horizontal unit vector), edges whose horizontal direction is further
    // than acos(minCos) from it either way are ignored (edges the skater crosses).
    int findGrindEdge(const Vec3& p, const Vec3* avoid = nullptr, float avoidR = 0,
                      const Vec3* travel = nullptr, float minCos = 0) const;
    // Edge joined to edge `cur` at its end `atB ? b : a` that runs on in about the same
    // direction as `travel` (unit vector, cosine of the turn >= minCos), or -1. The best
    // aligned one wins. `startsAtA` tells which end of the result touches the joint.
    int nextGrindEdge(int cur, bool atB, const Vec3& travel, float minCos, bool* startsAtA) const;

    // GL-free: fills solids, edges, height fields, props and spots, then markBaseline().
    void buildCollision();
    // Collision of the fixed layout: g_fields, solids and edges up to these sizes.
    // Spot Builder objects are appended behind them.
    size_t baseFields = 0, baseSolids = 0, baseEdges = 0;
    void markBaseline();
    // Truncates g_fields, solids and edges back to the baseline and appends the collision
    // of every dropped object (builder.cpp). Edge indices behind the baseline change.
    void applyDrops(const std::vector<DropObject>& drops);
    // Calls buildCollision() and creates all static meshes.
    void build(const TexSet& tex);
};
