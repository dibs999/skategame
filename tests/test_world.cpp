// CPU-only tests for World collision queries (no GL context needed).
// World::build is not called; the test fills solids/edges/fields by hand
// with the same numbers the park uses.
#undef NDEBUG
#include <cassert>
#include <cmath>
#include <cstdio>
#include "world.h"
#include "world_fields.h"

static bool near(float a, float b, float e = 1e-3f) { return std::fabs(a - b) < e; }

int main() {
    World w;
    g_fields.clear();
    w.solids.push_back({{-4.5f, 0, -4}, {0, 0.45f, -2.2f}});       // ledge 1
    w.solids.push_back({{12, 0, -24}, {28, World::PLAT_H, -6}});   // plateau
    g_fields.push_back({-6, 12, -4, 16, 1, 0.0f, 0.9f});           // funbox west bank
    w.edges.push_back({{-4.5f, 0.45f, -4}, {0, 0.45f, -4}, false});
    w.edges.push_back({{18, 2.15f, -6.4f}, {18, 0.85f, 4.2f}, true});

    // terrain: flat outside the bowl, full depth in the center, smooth rim
    assert(near(w.terrainHeight(0, 0), 0.f));
    assert(near(w.terrainHeight(World::BOWL_X, World::BOWL_Z), -World::BOWL_D));
    assert(near(w.terrainHeight(World::BOWL_X + World::BOWL_R + 1, World::BOWL_Z), 0.f));
    float mid = w.terrainHeight(World::BOWL_X + World::BOWL_R * 0.7f, World::BOWL_Z);
    assert(mid < 0.f && mid > -World::BOWL_D);

    // support height: ground, box top, step limit, height field
    assert(near(w.supportHeight(10, 10, 0.f), 0.f));
    assert(near(w.supportHeight(-2, -3, 0.2f), 0.45f));          // within STEP of ref
    assert(near(w.supportHeight(-2, -3, -1.f), 0.f));            // box too high to step on
    assert(near(w.supportHeight(20, -10, 2.f), World::PLAT_H));  // plateau top
    assert(near(w.supportHeight(-5, 14, 0.5f), 0.45f));          // bank midpoint (0.9 * 0.5)

    // normals: flat ground, box top, bank tilts toward -x
    Vec3 n = w.supportNormal(10, 10, 0.f);
    assert(near(n.y, 1.f) && near(n.x, 0.f));
    n = w.supportNormal(-2, -3, 0.45f);
    assert(near(n.y, 1.f));
    n = w.supportNormal(-5, 14, 0.5f);
    assert(n.y < 1.f && n.x < 0.f);

    // walls: a skater beside the plateau is pushed out sideways and loses speed
    Vec3 pos(11.9f, 0.2f, -10), vel(3, 0, 0);
    assert(w.collideWalls(pos, vel));
    assert(near(pos.x, 12.f - 0.26f) && near(vel.x, 0.f));
    // within STEP of the box top the skater rides up instead of colliding
    Vec3 hi(11.9f, 1.3f, -10), vh(1, 0, 0);
    assert(!w.collideWalls(hi, vh));
    // world bounds
    Vec3 out(-100, 0, 0), vo(-1, 0, 0);
    assert(w.collideWalls(out, vo) && near(out.x, -72.f) && near(vo.x, 0.f));

    // grind edges
    assert(w.findGrindEdge({-2, 0.5f, -4}) == 0);
    assert(w.findGrindEdge({50, 1, 50}) == -1);
    {   // point on the rail line: x=18, y interpolated between 2.15 and 0.85
        float t = 0.5f;
        Vec3 p(18, 2.15f + t * (0.85f - 2.15f) + 0.05f, -6.4f + t * (4.2f + 6.4f));
        assert(w.findGrindEdge(p) == 1);
    }

    std::printf("all world tests passed\n");
    return 0;
}
