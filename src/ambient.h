// Ambient city life (GL-free, unit tested): pedestrians walking the World::walkPaths
// and pigeon groups at World::pigeonSpots. Pedestrians step aside when the skater comes
// at them, stop and cheer after a big landing nearby and stumble when they get hit
// (the collision and the bail are in Game::collidePedestrians). Pigeons take off when
// the skater rolls by fast or lands next to them and fly back to their spot later.
// Drawing is in game.cpp (Game::drawAmbient).
#pragma once
#include "math3d.h"
#include "world.h"
#include <vector>

enum PedState { PED_WALK, PED_FALL };

struct Pedestrian {
    int pathIdx = 0;
    float param = 0;        // metres along the path
    float dir = 1;          // +1 / -1 along the path
    float speed = 1.3f;     // walking speed (m/s)
    Vec3 pos{0, 0, 0};      // feet
    float yaw = 0;          // facing, forward = (cos yaw, 0, sin yaw)
    float dodge = 0;        // side offset from the path along its right normal (m)
    float dodgeTarget = 0;
    int look = 0;           // seeded outfit, colours and height (game.cpp)
    float cheerT = 0;       // seconds of cheering left
    float walkPhase = 0;    // leg cycle (rad)
    int state = PED_WALK;
    float fallT = 0;        // time since the hit (PED_FALL)
    Vec3 fallDir{1, 0, 0};  // horizontal direction the body falls
    bool canDodge = true;   // tests switch it off to force a collision
};

enum PigeonState { PG_SIT, PG_FLY, PG_RETURN };

struct Pigeon {
    Vec3 pos{0, 0, 0}, vel{0, 0, 0};
    Vec3 home{0, 0, 0};     // where it sits and comes back to
    int state = PG_SIT;
    float timer = 0;        // PG_SIT: next peck / turn, PG_FLY: time until it heads home
    float yaw = 0;
    float flap = 0;         // wing phase (rad)
};

// Polyline helpers: total length, point and unit tangent at a distance along the path
// (closed paths wrap, open ones clamp to their ends).
float pathLength(const WalkPath& p);
Vec3 pathPoint(const WalkPath& p, float param, Vec3* tangent = nullptr);
// True if a person of radius r can stand at (x, z) on ground height y: flat terrain and
// height fields there, no solid box and no low rail within r.
bool walkable(const World& w, float x, float z, float y, float r);

struct Ambient {
    static constexpr float PED_R = 0.35f, PED_H = 1.8f;      // collision cylinder
    static constexpr float DODGE_R = 4.f;      // skater closer than this and closing: step aside
    static constexpr float DODGE_MAX = 1.3f;   // max side offset (m)
    static constexpr float DODGE_RATE = 2.6f;  // sidestep speed (m/s)
    static constexpr float CHEER_R = 15.f, CHEER_TIME = 1.5f;
    static constexpr int CHEER_SCORE = 500;    // landed line score that makes people cheer
    static constexpr float FALL_TIME = 2.6f;   // down and back up after a hit
    static constexpr float BIRD_R = 3.f, BIRD_SPEED = 2.f;   // scatter: skater this close and fast
    static constexpr float BIRD_LAND_R = 6.f;  // a landing this close scatters them too
    static constexpr float BIRD_AWAY_MIN = 8.f, BIRD_AWAY_MAX = 12.f;

    std::vector<Pedestrian> peds;
    std::vector<Pigeon> birds;
    unsigned rng = 1;
    // since the last poll: cheering crowds and scattered flocks (Game turns them into events)
    int cheers = 0, scatters = 0;

    void clear() { peds.clear(); birds.clear(); cheers = scatters = 0; }
    // deterministic: the same seed gives the same people and birds
    void spawn(const World& w, unsigned seed);
    void update(const World& w, const Vec3& skPos, const Vec3& skVel, float dt);
    // a landing at p with the line score (before banking) of the landed line
    void onLand(const Vec3& p, int lineScore);
    void knockDown(Pedestrian& p, const Vec3& dir);
    // places one pedestrian (tests, spawn) and returns it
    Pedestrian& place(const World& w, int path, float param, float dir);

private:
    void updatePed(const World& w, Pedestrian& p, const Vec3& skPos, const Vec3& skVel, float dt);
    void updateBird(Pigeon& b, const Vec3& skPos, float skSpeed, float dt);
    void scatter(Pigeon& b, const Vec3& from);
};
