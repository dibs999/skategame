// Port Carverton open-world street/landmark props, coastal foliage, floodlight towers,
// expanded seawall promenade, animated Pacific Ocean, Bay Bridge, and city skyline builders.
// Uses the 64-cell + 3-LOD-tier ParkBatcher from world_internal.h.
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

// Visual-only tower centred on basePos (podium half-extent = 0.55 * wX/wZ); callers add collision.
void addSkyscraperTower(ParkBatcher& b, int cell,
                        const Vec3& basePos, float wX, float wZ, float totalH,
                        const Vec3& glassTint, const Vec3& pierTint,
                        int style, unsigned& seed);

// ---- V3 Dense California Streetscape & Skateable City Props ----
// All take WorldBuildContext& ctx, ground position `pos`, `yaw`, and optional `cell = -1` (auto-routed).
// Orientation matches LocalFrame(pos, yaw): fwd = fwdFromYaw(yaw), right = rightFromYaw(yaw).

// California coastal retail storefront block (MAT_STOREFRONT_1 + MAT_AWNING + upper stucco/brick
// stories + grindable front curb/ledge). Facade spans `width` along fwd, faces +right, extends `depth` along -right.
void addStorefrontBlock(WorldBuildContext& ctx, const Vec3& pos, float yaw,
                        float width = 14.0f, float depth = 8.0f, float height = 9.0f,
                        int cell = -1);

// Colorful coastal patio umbrella (MAT_AWNING tinted by tintCol) + round table + 2 chairs along fwd.
void addCafeUmbrella(WorldBuildContext& ctx, const Vec3& pos, float yaw,
                     const Vec3& tintCol = {0.16f, 0.62f, 0.76f}, int cell = -1);

// Grindable wavy chrome serpentine bike rack (2.6m long along fwd) w/ EDGE_RAIL at y = 0.78m.
void addBikeRack(WorldBuildContext& ctx, const Vec3& pos, float yaw, int cell = -1);

// Concrete & steel street trash bin (0.64m x 0.64m x 1.02m) you can bonk/ollie/gap.
void addTrashBin(WorldBuildContext& ctx, const Vec3& pos, float yaw, int cell = -1);

// Utility transformer electrical box (1.45m along fwd x 0.92m along right x 1.22m tall) w/ skateable top.
void addElectricalBox(WorldBuildContext& ctx, const Vec3& pos, float yaw, int cell = -1);

// Classic Skate 3 angled yellow/steel pole jam rising from `pos` forward along +fwd to height `height`, w/ sloped EDGE_RAIL.
void addPoleJam(WorldBuildContext& ctx, const Vec3& pos, float yaw,
                float height = 1.05f, int cell = -1);

// Sculpted parked street car (4.35m along +fwd, 1.84m wide, MAT_CAR_PAINT tinted by paintCol) you can gap/bonk/hippie-jump.
void addParkedCar(WorldBuildContext& ctx, const Vec3& pos, float yaw,
                  const Vec3& paintCol = {0.88f, 0.24f, 0.18f}, int cell = -1);

// Crisp painted white zebra crosswalk bars: bars spaced across `width` along fwd, each bar `length` along right.
void addCrosswalk(WorldBuildContext& ctx, const Vec3& pos, float yaw,
                  float width = 10.0f, float length = 3.0f, int cell = -1);

// ---- V4 Outer-District Landmarks & Suburban/Harbor/Island Props ----
// All take WorldBuildContext& ctx and optional `cell = -1` (auto-routed via spatialCell).
// Orientation matches LocalFrame(pos, yaw): fwd = fwdFromYaw(yaw), right = rightFromYaw(yaw).

// California residential suburban house: stucco walls (wallCol), pitched roof (roofCol),
// front porch & windows, optional side carport w/ skateable sloped roof drop-in & concrete driveway.
// Main body ~11.0m along fwd x 8.4m along right; carport extends +4.4m on +fwd side, driveway faces +right.
void addSuburbanHouse(WorldBuildContext& ctx, const Vec3& pos, float yaw,
                      const Vec3& wallCol = {0.96f, 0.91f, 0.82f},
                      const Vec3& roofCol = {0.74f, 0.34f, 0.24f},
                      bool hasCarportDrop = true, int cell = -1);

// Weathered wooden suburban privacy fence from `a` to `b` (posts, crossbars, cedar pickets + grindable top rail).
// Hoppable on foot (F + Space) or ollieable/grindable on board!
void addBackyardFence(WorldBuildContext& ctx, const Vec3& a, const Vec3& b,
                      float height = 1.35f, int cell = -1);

// Iconic red-and-white coastal lighthouse at `pos`: tapered striped tower, walkable/climbable exterior
// spiral concrete/steel stairs wrapping up to a top lookout gallery deck (r ~3.8m) & glowing lantern beacon!
void addLighthouse(WorldBuildContext& ctx, const Vec3& pos,
                   float height = 22.0f, int cell = -1);

// Towering blue industrial harbor gantry crane straddling cargo container rows:
// 4 portal legs (clear inner span 15.0m along right, 10.5m along fwd), operator cab, cantilevered truss boom
// along +fwd, and hanging container spreader trolley.
void addPortCrane(WorldBuildContext& ctx, const Vec3& pos, float yaw,
                  float height = 30.0f, int cell = -1);

// Classic backyard/sea-cave wooden mini-ramp/halfpipe centered at `pos`:
// skating axis runs along +/-fwd (flat bottom `flatLen`, dual curved transitions of height `height` + 1.5m decks),
// ramp width `width` along right, welded chrome coping rails & continuous SplineRibbon collision!
void addWoodHalfpipe(WorldBuildContext& ctx, const Vec3& pos, float yaw,
                     float width = 8.0f, float height = 2.4f, float flatLen = 4.0f,
                     int cell = -1);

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
