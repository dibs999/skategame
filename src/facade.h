// What makes a box a building: windows with frames and sills, piers, pipes, air conditioners, roof clutter.
#pragma once
#include "world_internal.h"

namespace facade {

// A flat piece of wall. `foot` is the middle of its lower edge, `along` runs to the right when you
// look at the wall from outside, `out` points away from the building.
struct Wall {
    Vec3 foot, along, out;
    float width = 4.0f, height = 3.0f;
};

struct Style {
    Vec3 stone{0.94f, 0.92f, 0.87f};    // sills, lintels, string courses
    Vec3 frame{1.0f, 1.0f, 1.0f};       // tint of the window picture
    float storey = 3.3f, pitch = 3.0f;  // floor height, distance between window axes
    float winW = 1.35f, winH = 1.80f;
    MatId trim = MAT_ARCH_CONCRETE;     // what sills and surrounds are made of
    bool office = false;                // blinds and dark panes instead of curtains
    bool lived = true;                  // air conditioners and pipes
};

// One window, centre `c` on the wall surface; wide openings become several casements side by side
void window(ParkBatcher& b, int cell, const Vec3& c, const Vec3& along, const Vec3& out, float w, float h,
            unsigned pick, const Style& s);
// Rows of windows over the whole wall, string courses between the floors
void windows(ParkBatcher& b, int cell, const Wall& w, const Style& s, unsigned seed);
// Steel service door with lamp, vent and a pipe beside it
void serviceDoor(ParkBatcher& b, int cell, const Wall& w, float at, const Vec3& tint);
// Parapet, stair hut, fans, pipes, now and then a water tank. halfL along fwd, halfW along right
void roof(ParkBatcher& b, int cell, const Vec3& centre, const Vec3& fwd, const Vec3& right, float halfL, float halfW,
          const Vec3& stone, unsigned seed);

}
