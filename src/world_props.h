// Port Carverton open-world street/landmark props, coastal foliage, floodlight towers,
// expanded seawall promenade, animated Pacific Ocean, Bay Bridge, and city skyline builders.
// Uses the 16-cell + 3-LOD-tier ParkBatcher from world_internal.h.
#pragma once
#include "world_internal.h"

namespace world_props {

// ---- Skateable Street & Plaza Props ----
// Note: pass `cell = spatialCell(x, z)` (or `cell < 0` to auto-route by pos.x, pos.z).

void addSkateBench(ParkBatcher& b, World& w, int cell,
                   const Vec3& pos, float yaw, float length = 2.4f, bool addGrind = true);
inline void addBench(ParkBatcher& b, World& w, int cell,
                     const Vec3& pos, float yaw, float length = 2.4f, bool addGrind = true) {
    addSkateBench(b, w, cell, pos, yaw, length, addGrind);
}

void addWheelStop(ParkBatcher& b, World& w, int cell,
                  const Vec3& pos, float yaw, float length = 1.95f, bool yellow = true);

void addJerseyBarrier(ParkBatcher& b, World& w, int cell,
                      const Vec3& pos, float yaw, float length = 3.2f, int graffitiVariant = 0);

void addBrickPlanter(ParkBatcher& b, World& w, int cell,
                     const Vec3& center, float halfW, float halfD, float height,
                     bool withTree = true, unsigned seed = 101);
inline void addPlanter(ParkBatcher& b, World& w, int cell,
                       const Vec3& center, float halfW, float halfD, float height,
                       bool withTree = true, unsigned seed = 101) {
    addBrickPlanter(b, w, cell, center, halfW, halfD, height, withTree, seed);
}

void addDumpster(ParkBatcher& b, World& w, int cell,
                 const Vec3& pos, float yaw);

void addFireHydrant(ParkBatcher& b, World& w, int cell,
                    const Vec3& pos);
inline void addHydrant(ParkBatcher& b, World& w, int cell, const Vec3& pos) {
    addFireHydrant(b, w, cell, pos);
}

// ---- New EA Skate 3 District Streetscape & Landmark Props ----

void addBusShelter(ParkBatcher& b, World& w, int cell,
                   const Vec3& pos, float yaw, float length = 4.6f);

void addBollard(ParkBatcher& b, World& w, int cell,
                const Vec3& pos, float height = 0.88f, bool yellow = true);

void addNewsstand(ParkBatcher& b, World& w, int cell,
                  const Vec3& pos, float yaw,
                  const Vec3& accentColor = {0.86f, 0.22f, 0.18f});

void addShippingContainer(ParkBatcher& b, World& w, int cell,
                          const Vec3& pos, float yaw,
                          const Vec3& tint = {0.18f, 0.38f, 0.64f},
                          float length = 12.0f, float width = 2.5f, float height = 2.6f,
                          bool addRoofEdges = true);

void addLifeguardTower(ParkBatcher& b, World& w, int cell,
                       const Vec3& pos, float yaw);

void addBleachers(ParkBatcher& b, World& w, int cell,
                  const Vec3& pos, float yaw,
                  float length = 14.0f, int rows = 5, bool addGrind = true);

void addClocktower(ParkBatcher& b, World& w, int cell,
                   const Vec3& basePos, float height = 28.0f);

void addSkateShopFacade(ParkBatcher& b, World& w, int cell,
                        const Vec3& pos, float yaw,
                        float width = 14.0f, float height = 7.5f);

// ---- Lighting, Fencing & Un-Mirrored Double-Sided Signage ----

void addFloodlightTower(ParkBatcher& b, World& w, int cell,
                        const Vec3& basePos, float yaw, float height = 11.5f,
                        bool registerLight = true);

void addStreetlight(ParkBatcher& b, World& w, int cell,
                    const Vec3& basePos, float yaw, float height = 6.8f,
                    bool registerLight = false);

void addChainLinkFence(ParkBatcher& b, World& w, int cell,
                       const Vec3& a, const Vec3& c, float height = 2.6f,
                       bool addSolidWall = false);
inline void addChainlinkFence(ParkBatcher& b, World& w, int cell,
                              const Vec3& a, const Vec3& c, float height = 2.6f,
                              bool addSolidWall = false) {
    addChainLinkFence(b, w, cell, a, c, height, addSolidWall);
}

void addSponsorBanner(ParkBatcher& b, int cell,
                      const Vec3& basePos, float yaw,
                      float bannerW, float bannerH, float poleH,
                      MatId bannerMat);

void addPoleFlag(ParkBatcher& b, int cell,
                 const Vec3& basePos, float yaw, float poleH, MatId bannerMat);

// ---- Coastal & Park Foliage ----

void addPalmTree(ParkBatcher& b, int cell,
                 const Vec3& basePos, float height, float leanYaw, float leanAmt,
                 unsigned seed);

void addDeciduousTree(ParkBatcher& b, int cell,
                      const Vec3& basePos, float scale, unsigned seed);

// ---- Macro Environment: Expanded Seawall, Skyline, Red Bay Bridge, Hills & Ocean ----

void addSeawallPromenade(ParkBatcher& b, World& w);

void addPortCarvertonSkyline(ParkBatcher& b);

void addOceanWater(World& w, const MaterialLibrary& lib);

void buildPortCarvertonBackdrop(WorldBuildContext& ctx, const MaterialLibrary& lib);

} // namespace world_props
