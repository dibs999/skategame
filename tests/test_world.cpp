// CPU-only tests for World collision queries (no GL context needed).
// Part 1 fills solids/edges/fields by hand; part 2 runs World::buildCollision()
// (the real Halvern Bay layout, no meshes) and checks the new zones.
#undef NDEBUG
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include "world.h"
#include "world_fields.h"
#include "camera.h"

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

    // ---------------- height fields along z and hip corners ----------------
    {
        World f;
        g_fields.clear();
        g_fields.push_back({0, 20, 4, 24, 3, 0.0f, 1.0f});         // slope rising with +z
        g_fields.push_back({10, 20, 14, 24, 3, 1.0f, 0.0f});       // slope falling with +z
        g_fields.push_back({0, 30, 4, 32, 4, 30.f, 2.f});          // quarter rising with +z
        g_fields.push_back({10, 28, 14, 30, 5, 30.f, 2.f});        // quarter rising with -z
        g_fields.push_back({20, 20, 24, 24, 6, 1.0f, 3});          // hip, top corner at (24, 24)
        assert(near(f.supportHeight(2, 22, 0.5f), 0.5f));
        assert(near(f.supportHeight(2, 20.5f, 0.5f), 0.125f));
        assert(near(f.supportHeight(2, 22, 0.5f), f.supportHeight(3.5f, 22, 0.5f)));   // flat across x
        Vec3 nz = f.supportNormal(2, 22, 0.5f);
        assert(nz.z < -0.1f && near(nz.x, 0.f) && nz.y > 0.9f);   // tilts against the rise
        nz = f.supportNormal(12, 22, 0.5f);
        assert(nz.z > 0.1f && near(nz.x, 0.f));
        // quarter pipes: 0 at the foot, radius at the top, circular profile in between
        const float qMid = 2.f - std::sqrt(3.f);
        assert(near(g_fields[2].eval(2, 30), 0.f) && near(g_fields[2].eval(2, 32), 2.f));
        assert(near(g_fields[2].eval(2, 31), qMid));
        assert(near(g_fields[3].eval(12, 30), 0.f) && near(g_fields[3].eval(12, 28), 2.f));
        assert(near(g_fields[3].eval(12, 29), qMid));
        assert(g_fields[2].eval(2, 29.5f) < -1e8f && g_fields[3].eval(12, 30.5f) < -1e8f);
        assert(near(f.supportHeight(2, 31, 0.3f), qMid));
        assert(f.supportNormal(2, 31, 0.3f).z < -0.2f);
        assert(f.supportNormal(12, 29, 0.3f).z > 0.2f);
        // hip: min of the two ramps, 0 on the outer edges, 1 at the inner corner
        assert(near(g_fields[4].eval(24, 24), 1.f) && near(g_fields[4].eval(20, 20), 0.f));
        assert(near(g_fields[4].eval(24, 20), 0.f) && near(g_fields[4].eval(20, 24), 0.f));
        assert(near(g_fields[4].eval(23, 22), 0.5f) && near(g_fields[4].eval(22, 23), 0.5f));
        Vec3 nh = f.supportNormal(23, 21, 1.f);                    // z part of the hip (tz < tx)
        assert(nh.z < -0.1f && near(nh.x, 0.f));
        g_fields.clear();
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
    // pyramid: four sloped sides, heights rise toward the top from every direction
    {
        const float cx = -51, cz = -50;
        const Vec3 dirs[4] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
        for (const Vec3& d : dirs) {
            float prev = -1.f;
            for (int k = 0; k <= 8; k++) {                         // outside in, across the bank
                float r = 6.4f - 0.4f * k;
                float h = m.supportHeight(cx + d.x * r, cz + d.z * r, 1.0f);
                assert(h > prev + 0.05f);
                prev = h;
            }
            assert(prev > 0.85f && prev < 1.0f);
            Vec3 n = m.supportNormal(cx + d.x * 5.f, cz + d.z * 5.f, 1.0f);
            assert(n.dot(d) > 0.15f && n.y > 0.8f);               // faces away from the top
            assert(near(m.supportHeight(cx + d.x * 2.f, cz + d.z * 2.f, 1.0f), 1.0f));
        }
        // hips: half height halfway along each diagonal, a grindable hip line on top
        const float hx[2] = {-56, -46}, hz[2] = {-54.75f, -45.25f};
        for (float x : hx)
            for (float z : hz) {
                assert(near(m.supportHeight(x, z, 1.0f), 0.5f, 0.01f));
                assert(railAt(x, 0.5f, z, false));
            }
        assert(near(m.supportHeight(-58.5f, -50, 0.5f), 0.f));   // flat ground around it
        assert(near(m.supportHeight(-51, -57, 0.5f), 0.f));
        assert(railAt(-51, 1.0f, -53, false) && railAt(-51, 1.0f, -47, false));   // top ledges
    }
    // new spots: Floodway Ditch, Backlot DIY, Kicker Wall
    {
        auto spotIdx = [&](const char* name) {
            for (size_t i = 0; i < m.spots.size(); i++)
                if (std::string(m.spots[i].name) == name) return (int)i;
            return -1;
        };
        for (const char* nm : {"FLOODWAY DITCH", "BACKLOT DIY", "KICKER WALL"}) {
            int i = spotIdx(nm);
            assert(i >= 0);
            const Spot& sp = m.spots[i];
            assert(sp.pos.x > World::WX0 + 2 && sp.pos.x < World::WX1 - 2);
            assert(sp.pos.z > World::WZ0 + 2 && sp.pos.z < World::WZ1 - 2);
            assert(near(m.supportHeight(sp.pos.x, sp.pos.z, sp.pos.y + 0.1f), sp.pos.y, 0.05f));
            assert(!m.insideSolid(sp.pos + Vec3(0, 0.5f, 0), 0.5f));            // room to start
        }
        // ditch: flat bottom at full depth, banks rising to the lip, graded ends, lips grindable
        const float dz = World::DITCH_Z;
        assert(near(m.supportHeight(84, dz, 0.f), -World::DITCH_D));
        assert(near(m.supportHeight(84, dz + 1.5f, 0.f), -World::DITCH_D));
        float bank = m.supportHeight(84, dz + 3.5f, 0.f);
        assert(bank < -0.3f && bank > -World::DITCH_D + 0.3f);
        assert(near(m.supportHeight(84, dz + World::DITCH_RW + 0.2f, 0.f), 0.f));
        assert(m.supportNormal(84, dz + 3.5f, 0.f).z < -0.2f);                 // south bank faces north
        assert(m.supportNormal(84, dz - 3.5f, 0.f).z > 0.2f);
        assert(near(m.supportHeight(World::DITCH_X0 - 0.5f, dz, 0.f), 0.f));  // roll-in starts flush
        float in1 = m.supportHeight(World::DITCH_X0 + 2, dz, 0.f), in2 = m.supportHeight(World::DITCH_X0 + 5, dz, 0.f);
        assert(in1 < 0.f && in2 < in1);
        assert(railAt(84, 0.02f, dz - World::DITCH_RW, false) && railAt(84, 0.02f, dz + World::DITCH_RW, false));
        assert(railAt(83, 0.45f, dz - World::DITCH_RW - 1.8f, false));       // ledge on top
        // DIY: wooden quarter rising to the north, kinked rail, bank up to a tall wall
        float q1 = m.supportHeight(-10, -37.5f, 2.f), q2 = m.supportHeight(-10, -38.5f, 2.f);
        assert(q1 > 0.f && q2 > q1 && q2 < 1.8f);
        assert(m.supportNormal(-10, -38.f, 2.f).z > 0.2f);                     // faces south
        assert(railAt(-10, 1.8f, -38.8f, true));                               // coping
        assert(railAt(-10, 0.9f, -28.5f, true));                               // kink: top flat
        assert(railAt(-10, 0.7f, -25.75f, true));                              //       down
        assert(railAt(-10, 0.5f, -23, true));                                  //       bottom flat
        assert(near(m.supportHeight(0.f, -28, 0.9f), 0.9f * 2.f / 3.5f));
        {
            Vec3 p(1.3f, 1.0f, -28), v(4, 0, 1);
            WallHit h;
            assert(m.collideWalls(p, v, &h) && near(h.normal.x, -1.f) && h.height > 1.2f);
        }
        // Kicker Wall: kicker rising along +x, wall taller than the wallride limit, shallow approach
        assert(near(m.supportHeight(75.25f, -11.5f, 1.f), 0.45f));
        {
            Vec3 p(84, 1.0f, -7.8f), v(8, 0, 3);
            WallHit h;
            assert(m.collideWalls(p, v, &h));
            assert(near(h.normal.z, -1.f) && h.height > 1.2f && h.top > 1.6f);
        }
        const Spot& kw = m.spots[spotIdx("KICKER WALL")];
        float fx = std::cos(kw.yaw), fz = std::sin(kw.yaw);
        float t = (74.f - kw.pos.x) / fx, zAt = kw.pos.z + fz * t;            // spot heading hits the kicker
        assert(zAt > -14.f && zAt < -9.f);
        float angle = std::atan2(fz, fx) * 57.2958f;                          // and meets the wall shallow
        assert(angle > 10.f && angle < 40.f);
    }
    // building the layout twice gives the same data (no accumulation)
    size_t ns = m.solids.size(), ne = m.edges.size(), np = m.props.size();
    m.buildCollision();
    assert(m.solids.size() == ns && m.edges.size() == ne && m.props.size() == np);

    // ---------------- camera placement (src/camera.cpp) ----------------
    {
        World c;
        g_fields.clear();
        c.solids.push_back({{0, 0, 0}, {10, 6, 1}});              // tall wall, south face at z = 1
        c.solids.push_back({{10, 0, 0}, {11, 6, 8}});             // second wall: corner at (10, 1)
        const float PI = 3.14159265f;
        auto checkFree = [&](const Vec3& cam, const Vec3& pivot) {
            assert(!c.insideSolid(cam, 0.1f));
            assert(cam.y >= c.supportHeight(cam.x, cam.z, cam.y + 2.f) + 0.3f);
            assert((cam - pivot).len() < 4.f);                     // stays near the rider
        };
        const Vec3 pivots[2] = {{5, 0.8f, 1.26f},                  // rider against the wall
                                {9.74f, 0.8f, 1.26f}};             // rider in the corner
        const Vec3 inWall(5, 1.f, 0.5f);                           // previous camera clipped in
        for (const Vec3& pivot : pivots)
            for (int k = 0; k < 16; k++) {
                float a = k / 16.f * 2.f * PI;
                Vec3 desired = pivot + Vec3(std::cos(a) * 3.2f, 0.7f, std::sin(a) * 3.2f);
                Vec3 prevFree = pivot + Vec3(0, 0.6f, 1.5f);
                Vec3 r1 = resolveCamera(c, pivot, desired, prevFree, 0.f);
                checkFree(r1, pivot);
                Vec3 r2 = resolveCamera(c, pivot, desired, inWall, 0.f);
                checkFree(r2, pivot);
                // wanted spot in the open: unchanged; pulled through the wall: in front of it
                if (desired.z > 1.6f && desired.x < 9.4f) assert(near((r1 - desired).len(), 0.f, 1e-3f));
                if (desired.z < 1.f) assert(r1.z > 1.f);
            }
        // camera straight into the wall right behind the rider: falls back, does not clip
        Vec3 pivot(5, 0.8f, 1.26f);
        Vec3 r = resolveCamera(c, pivot, pivot + Vec3(0, 0.3f, -0.2f), pivot, 0.f);
        checkFree(r, pivot);
        assert((r - pivot).len() >= CAM_MIN_DIST - 1e-3f);
        assert(!cameraBlocked(c, r, 0.f));
        // open ground: the minimum distance holds
        Vec3 op(-20, 0.8f, -20);
        Vec3 ro = resolveCamera(c, op, op + Vec3(-0.2f, 0.1f, 0), op + Vec3(-3, 1, 0), 0.f);
        assert(near((ro - op).len(), CAM_MIN_DIST, 0.01f));
        // a ramp rising behind the rider: the camera does not dig into it
        g_fields.push_back({-30, -40, -24, -30, 1, 3.0f, 0.0f});  // 3 m high at x = -30
        Vec3 rp(-24.5f, 0.8f, -35);
        Vec3 rr = resolveCamera(c, rp, rp + Vec3(-4, 0.6f, 0), rp + Vec3(-2, 1, 0), 0.f);
        assert(!cameraBlocked(c, rr, 0.f));
        assert(rr.y >= c.supportHeight(rr.x, rr.z, rr.y + 2.f) + 0.3f);
        g_fields.clear();

        // REPLAY EDITOR cameras next to the wall and in the corner: never in a solid,
        // the rider inside the view cone
        for (const Vec3& rider0 : pivots) {
            Vec3 rider = rider0 - Vec3(0, 0.8f, 0);              // board centre on the ground
            for (int k = 0; k < 16; k++) {
                float yaw = k / 16.f * 2.f * PI;
                Vec3 tripod = replayTripod(c, rider, yaw);
                assert(!c.insideSolid(tripod, 0.1f) && !cameraBlocked(c, tripod, rider.y));
                assert(tripod.z > 1.f);                          // never behind the wall
                for (int mode = 0; mode < RC_COUNT; mode++)
                    for (float clipT : {0.f, 2.f, 7.5f}) {
                        Vec3 prev = rider + Vec3(0, 1.2f, 2.f);
                        ReplayShot sh = replayCamera(c, mode, rider, yaw, clipT, tripod, prev);
                        assert(!c.insideSolid(sh.pos, 0.1f) && !cameraBlocked(c, sh.pos, rider.y));
                        assert((sh.target - rider).len() < 1.2f);   // aims at the rider
                        Vec3 look = (sh.target - sh.pos).normalized();
                        Vec3 toRider = (rider + Vec3(0, 0.5f, 0) - sh.pos).normalized();
                        assert(look.dot(toRider) > std::cos(sh.fov * 0.5f * PI / 180.f));
                        assert(sh.fov > 40.f && sh.fov < 120.f && sh.distort > 0.f);
                    }
            }
        }
        // the lens camera is low and wide with a strong fisheye, the follow camera is not
        {
            Vec3 rider(-20, 0, -20);
            ReplayShot lens = replayCamera(c, RC_LENS, rider, 0.f, 0.f, rider, rider + Vec3(-2, 1, 0));
            ReplayShot fol = replayCamera(c, RC_FOLLOW, rider, 0.f, 0.f, rider, rider + Vec3(-2, 1, 0));
            assert(lens.pos.y < fol.pos.y && lens.fov > fol.fov + 15.f && lens.distort > fol.distort * 2.f);
            assert(near(fol.pos.x, rider.x - 3.f) && near(fol.pos.y, 1.f));   // open ground: as wanted
            // tripod in the open: 6 m to the right of the clip start, 1.5 m up
            Vec3 tp = replayTripod(c, rider, 0.f);
            assert(near(tp.x, rider.x) && near(tp.z, rider.z + TRIPOD_SIDE) && near(tp.y, TRIPOD_H));
            // orbit circles the rider over time
            ReplayShot o0 = replayCamera(c, RC_ORBIT, rider, 0.f, 0.f, tp, rider);
            ReplayShot o1 = replayCamera(c, RC_ORBIT, rider, 0.f, 3.f, tp, rider);
            assert((o0.pos - o1.pos).len() > 2.f);
            assert(near(std::hypot(o0.pos.x - rider.x, o0.pos.z - rider.z), 3.6f, 0.01f));
            // names for the HUD
            for (int m = 0; m < RC_COUNT; m++) assert(replayCamName(m)[0]);
            // the tripod loses the rider beyond TRIPOD_MAX or behind a thin fence
            assert(!tripodLost(c, tp, rider));
            assert(!tripodLost(c, tp, rider + Vec3(TRIPOD_MAX - 1.f, 0, 0)));
            assert(tripodLost(c, tp, rider + Vec3(TRIPOD_MAX + 1.f, 0, 0)));
            World f = c;
            f.solids.push_back({{rider.x - 4, 0, rider.z + 3}, {rider.x + 4, 2.5f, rider.z + 3.12f}});
            assert(tripodLost(f, tp, rider));
            // set up again with that fence on the right: on the rider's side of it
            Vec3 tf = replayTripod(f, rider, 0.f);
            assert(!tripodLost(f, tf, rider) && tf.z < rider.z + 3.f);
            // a fence between the coarse camera march samples: the right-hand spot would
            // stand behind it, so the tripod goes to the left
            World f2 = c;
            f2.solids.push_back({{rider.x - 4, 0, rider.z + 3.2f}, {rider.x + 4, 2.5f, rider.z + 3.32f}});
            Vec3 tf2 = replayTripod(f2, rider, 0.f);
            assert(!tripodLost(f2, tf2, rider) && near(tf2.z, rider.z - TRIPOD_SIDE));
        }
    }

    std::printf("all world tests passed\n");
    return 0;
}
