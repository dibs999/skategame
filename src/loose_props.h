// Light things that can be ridden over: cones, cardboard boxes, bin bags. Small rigid bodies resting
// on contact points; they tumble when hit, come to rest and are back in place once you are far away.
#pragma once
#include <vector>
#include "glcore.h"
#include "math3d.h"
#include "texgen.h"

class World;

enum LooseKind { LOOSE_CONE = 0, LOOSE_BOX, LOOSE_BAG, LOOSE_KINDS };

class LooseProps {
public:
    // Filled while the world is built
    static void place(LooseKind kind, const Vec3& pos, float yaw);
    static void clearPlaced();

    void init(const World& world);
    void destroy();
    // Returns how hard something was hit this frame, 0..1; `kind` tells what it was
    float update(float dt, const World& world, const Vec3& skaterPos, const Vec3& skaterVel, int& kind);
    void collect(const MaterialLibrary& mats, const Vec3& eye, std::vector<DrawItem>& out) const;

private:
    struct Body {
        LooseKind kind;
        Vec3 home, pos, vel, spin;
        Vec3 axis[3];
        float homeYaw = 0.0f, quiet = 0.0f;
        bool awake = false, moved = false;
    };
    void reset(Body& b) const;
    void step(Body& b, float dt, const World& world) const;
    std::vector<Body> mBodies;
    struct Look { std::vector<Mesh> mesh; std::vector<int> part; };
    Look mLook[LOOSE_KINDS];
};
