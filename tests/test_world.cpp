// CPU-only tests for World collision queries (no GL context needed).
// Part 1 fills solids/edges/fields by hand; part 2 runs World::buildCollision()
// (the real Halvern Bay layout, no meshes) and checks the new zones.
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
    {   // optional hit report: normal points out of the face, top and height of the solid
        Vec3 p(11.9f, 0.2f, -10), v(3, 0, 1);
        WallHit h;
        assert(w.collideWalls(p, v, &h));
        assert(near(h.normal.x, -1.f) && near(h.normal.z, 0.f) && near(h.normal.y, 0.f));
        assert(near(h.top, World::PLAT_H) && near(h.height, World::PLAT_H));
        assert(near(v.z, 1.f));                                   // motion along the wall is kept
        Vec3 q(20, 0.2f, -5.9f), vq(0, 0, -2);                    // south face of the plateau
        assert(w.collideWalls(q, vq, &h) && near(h.normal.z, 1.f) && near(h.normal.x, 0.f));
        Vec3 o(World::WX1 + 3, 0, 0), vo2(1, 0, 0);               // boundary: inward normal, no height
        assert(w.collideWalls(o, vo2, &h) && near(h.normal.x, -1.f) && near(h.height, 0.f));
    }
    // within STEP of the box top the skater rides up instead of colliding
    Vec3 hi(11.9f, 1.3f, -10), vh(1, 0, 0);
    assert(!w.collideWalls(hi, vh));
    // world bounds
    Vec3 out(-150, 0, 0), vo(-1, 0, 0);
    assert(w.collideWalls(out, vo) && near(out.x, World::WX0) && near(vo.x, 0.f));

    // grind edges
    assert(w.findGrindEdge({-2, 0.5f, -4}) == 0);
    assert(w.findGrindEdge({50, 1, 50}) == -1);
    {   // point on the rail line: x=18, y interpolated between 2.15 and 0.85
        float t = 0.5f;
        Vec3 p(18, 2.15f + t * (0.85f - 2.15f) + 0.05f, -6.4f + t * (4.2f + 6.4f));
        assert(w.findGrindEdge(p) == 1);
    }

    // ---------------- real layout ----------------
    World m;
    m.buildCollision();

    // at least 10 named spots, all inside the map, standing on a surface, not inside a wall
    assert(m.spots.size() >= 10);
    for (auto& sp : m.spots) {
        assert(sp.name && sp.name[0]);
        assert(sp.pos.x > World::WX0 && sp.pos.x < World::WX1);
        assert(sp.pos.z > World::WZ0 && sp.pos.z < World::WZ1);
        assert(near(m.supportHeight(sp.pos.x, sp.pos.z, sp.pos.y + 0.1f), sp.pos.y, 0.05f));
        Vec3 p = sp.pos, v(0, 0, 0);
        assert(!m.collideWalls(p, v));
    }

    // banks, decks and ramps in the skatepark band, rooftop and hill
    assert(near(m.supportHeight(-56, -50, 0.5f), 0.5f));          // pyramid bank midpoint
    assert(near(m.supportHeight(-51, -50, 1.0f), 1.0f));          // pyramid top
    assert(near(m.supportHeight(-27, -50, 1.1f), 1.1f));          // euro deck
    assert(near(m.supportHeight(-20, -50, 1.1f), 0.f));           // euro gap is empty
    assert(m.supportHeight(1.7f, -52, 1.8f) > 1.0f);              // spine near the ridge
    assert(near(m.supportHeight(-80, 7, 3.0f), 3.0f));            // rooftop
    assert(near(m.supportHeight(-68, 7, 2.f), 1.5f));             // rooftop access bank midpoint
    assert(near(m.supportHeight(65, -43, 6.f), 6.0f));            // hilltop
    assert(near(m.supportHeight(90, -43, 3.2f), 3.0f));           // downhill road midpoint
    assert(near(m.supportHeight(108, -43, 0.5f), 0.f));           // bottom of the hill
    assert(near(m.terrainHeight(World::POOL_X, World::POOL_Z), -World::POOL_D));
    assert(near(m.terrainHeight(World::BOWL_X, World::BOWL_Z), -World::BOWL_D));
    assert(near(m.terrainHeight(-48, -26), 0.f));                 // between bowl and pool

    // every building blocks the skater from each side
    int buildings = 0;
    for (auto& pr : m.props) {
        if (pr.type != P_BUILDING) continue;
        buildings++;
        Vec3 c = pr.pos, h = pr.size;
        Vec3 pts[4] = {{c.x + h.x + 0.1f, 0.2f, c.z}, {c.x - h.x - 0.1f, 0.2f, c.z},
                       {c.x, 0.2f, c.z + h.z + 0.1f}, {c.x, 0.2f, c.z - h.z - 0.1f}};
        for (auto& p0 : pts) {
            Vec3 p = p0, v(0, 0, 0);
            assert(m.collideWalls(p, v));
        }
        Vec3 in(c.x, 0.2f, c.z), vi(0, 0, 0);       // inside is pushed to the outside
        assert(m.collideWalls(in, vi));
    }
    assert(buildings >= 20);
    {   // a skater riding into the north building row stops at its face
        Vec3 p(-64, 0.2f, -50), v(0, 0, -8);
        for (int i = 0; i < 400; i++) { p = p + v * 0.02f; m.collideWalls(p, v); }
        assert(p.z > -58.0f && v.z == 0.f);
    }

    // grind edges of the new zones
    auto railAt = [&](float x, float y, float z, bool rail) {
        int i = m.findGrindEdge({x, y, z});
        return i >= 0 && m.edges[i].rail == rail;
    };
    assert(railAt(0, 1.1f, 75.3f, true));                         // boardwalk handrail
    assert(railAt(-55, 0.55f, 68, true));                         // boardwalk flat rail
    assert(railAt(65, 6.5f, -52, true));                          // hilltop rail
    assert(railAt(-80, 3.5f, 2, true));                           // roof rail
    assert(railAt(1.8f, 1.8f, -52, true));                        // spine coping
    assert(railAt(23, 1.0f, -36, false));                         // plaza gap deck ledge
    assert(railAt(-27, 1.1f, -54, false));                        // euro deck ledge
    assert(railAt(48, 0.2f, -6, false));                          // manual pad
    assert(railAt(0, 0.14f, 53, false));                          // main street kerb
    assert(m.findGrindEdge({0, 30, 0}) == -1);
    for (auto& e : m.edges) {                                     // all edges lie inside the map
        for (const Vec3& p : {e.a, e.b}) {
            assert(p.x >= World::WX0 - 0.1f && p.x <= World::WX1 + 0.1f);
            assert(p.z >= World::WZ0 - 0.1f && p.z <= World::WZ1 + 0.1f);
        }
    }

    // boundary: the skater cannot leave the map, whichever side it is pushed to
    {
        Vec3 dirs[8] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1},
                        {1, 0, 1}, {-1, 0, 1}, {1, 0, -1}, {-1, 0, -1}};
        for (auto& d : dirs) {
            Vec3 p(0, 5.f, 0), v = d * 30.f;                     // airborne so solids do not interfere
            for (int i = 0; i < 2000; i++) {
                p = p + v * 0.02f;
                m.collideWalls(p, v);
                assert(p.x >= World::WX0 - 1e-3f && p.x <= World::WX1 + 1e-3f);
                assert(p.z >= World::WZ0 - 1e-3f && p.z <= World::WZ1 + 1e-3f);
            }
        }
        Vec3 far(500, 0, -500), vf(1, 0, -1);
        assert(m.collideWalls(far, vf));
        assert(near(far.x, World::WX1) && near(far.z, World::WZ0) && vf.x == 0.f && vf.z == 0.f);
    }
    // every solid lies inside the map (boundary wall pieces included)
    for (auto& b : m.solids) {
        assert(b.mn.x >= World::WX0 - 1e-3f && b.mx.x <= World::WX1 + 1e-3f);
        assert(b.mn.z >= World::WZ0 - 1e-3f && b.mx.z <= World::WZ1 + 1e-3f);
        assert(b.mn.x < b.mx.x && b.mn.z < b.mx.z && b.mn.y < b.mx.y);
    }
    // camera query: tall solids block, open air does not
    {
        const SolidBox& b = m.solids.front();
        Vec3 c = (b.mn + b.mx) * 0.5f;
        assert(m.insideSolid(c, 0.f));
        assert(!m.insideSolid({0, 40.f, 0}, 0.3f));
        for (auto& sb : m.solids)
            if (sb.mx.y - sb.mn.y > 8.f) {                        // buildings are caught at any height
                Vec3 q = (sb.mn + sb.mx) * 0.5f;
                assert(m.insideSolid(q, 0.f));
                break;
            }
    }
    // east edge is closed for z 44..76: a skater riding east is stopped by a wall
    for (float z : {46.f, 60.f, 74.f}) {
        Vec3 p(100, 0, z), v(20, 0, 0);
        for (int i = 0; i < 400; i++) { p = p + v * 0.01f; m.collideWalls(p, v); }
        assert(p.x < World::WX1 - 0.2f);
    }
    // the south kerb is grindable along its whole length
    assert(railAt(-80, 0.14f, 61, false) && railAt(80, 0.14f, 61, false));
    // building the layout twice gives the same data (no accumulation)
    size_t ns = m.solids.size(), ne = m.edges.size(), np = m.props.size();
    m.buildCollision();
    assert(m.solids.size() == ns && m.edges.size() == ne && m.props.size() == np);

    std::printf("all world tests passed\n");
    return 0;
}
