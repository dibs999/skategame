// Spot Builder: skate objects the player drops onto flat street-level ground (kicker,
// quarter pipe, flat rail, low ledge, box rail, bank). GL-free data, footprints,
// placement checks and the collision each object adds (World::applyDrops, builder.cpp).
// Meshes for the placed objects are built in game.cpp.
//
// Local frame of an object: u along its facing direction (the way the skater rides
// into it), v across, y up, origin at the ground centre. rot r (0..3) turns the facing
// to (cos r*90deg, 0, sin r*90deg), the same convention as Skater::yaw.
#pragma once
#include "math3d.h"
#include <vector>

enum DropType { D_KICKER, D_QUARTER, D_RAIL, D_LEDGE, D_BOXRAIL, D_BANK, D_COUNT };

struct DropDef {
    DropType type;
    const char* name;   // HUD name
    float hu, hv;       // footprint half extents along u (facing) and v (across)
    float h;            // top height (rail / coping / deck)
};
const DropDef& dropDef(int type);

struct DropObject {
    int type = D_KICKER;
    Vec3 pos{0, 0, 0};  // ground centre
    int rot = 0;        // 0..3, 90 degree steps
};

constexpr int MAX_DROPS = 12;
constexpr float QUARTER_R = 1.8f;      // quarter pipe radius (= coping height)
constexpr float BANK_DECK = 1.0f;      // bank: flat deck length behind the slope
constexpr float PIGEON_KEEP_R = 1.5f;  // no footprint this close to a pigeon spot

// Horizontal facing (u axis) and across (v axis) of rotation r.
Vec3 dropFacing(int rot);
Vec3 dropAcross(int rot);
// Local (u, y, v) to world.
Vec3 dropToWorld(const DropObject& o, float u, float y, float v);
// World-space footprint rectangle, grown by margin on every side.
void dropBounds(const DropObject& o, float margin, float& x0, float& z0, float& x1, float& z1);
// Outline of the object for the placement preview: pairs of points (segments).
void dropOutline(const DropObject& o, std::vector<Vec3>& segs);

struct World;
// Why o cannot be placed, or nullptr if it can: object cap (placed.size()), map bounds,
// ground not flat at street level (bowls, ditch, height fields such as banks and the
// hill road), overlap with any solid, grind edge or already placed object, a pigeon
// spot under the footprint, or the skater standing on it. Pedestrians are checked by
// Game::placeProblem on top of this.
const char* dropProblem(const World& w, const std::vector<DropObject>& placed,
                        const DropObject& o, const Vec3& skater);
