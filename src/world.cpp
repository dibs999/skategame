// Park construction: terrain height field, solid boxes, rideable height fields,
// grind edges, and all static geometry with materials.
#include "world.h"
#include "meshload.h"
#include "geom.h"
#include <cmath>
#include <vector>
#include <deque>
#include <algorithm>

// ---- height fields (rideable analytic surfaces) ----
struct HeightField {
    float x0, z0, x1, z1;
    int type;
    float p0, p1;
    float eval(float x, float z) const {
        switch (type) {
        case 0: { // quarter pipe rising with +x: foot at p0, radius p1
            float dx = x - p0;
            if (dx < 0 || dx > p1) return -1e9f;
            float v = p1 * p1 - dx * dx;
            return p1 - std::sqrt(v < 0 ? 0 : v);
        }
        case 1: { // linear slope: h=p0 at x0, h=p1 at x1
            float t = (x - x0) / (x1 - x0);
            return p0 + t * (p1 - p0);
        }
        case 2: { // quarter pipe rising with -x: foot at p0, radius p1
            float dx = p0 - x;
            if (dx < 0 || dx > p1) return -1e9f;
            float v = p1 * p1 - dx * dx;
            return p1 - std::sqrt(v < 0 ? 0 : v);
        }
        case 3: { // quarter pipe rising with +z: foot at p0, radius p1
            float dz = z - p0;
            if (dz < 0 || dz > p1) return -1e9f;
            float v = p1 * p1 - dz * dz;
            return p1 - std::sqrt(v < 0 ? 0 : v);
        }
        case 4: { // quarter pipe rising with -z: foot at p0, radius p1
            float dz = p0 - z;
            if (dz < 0 || dz > p1) return -1e9f;
            float v = p1 * p1 - dz * dz;
            return p1 - std::sqrt(v < 0 ? 0 : v);
        }
        case 5: { // linear slope along z: h=p0 at z0, h=p1 at z1
            float t = (z - z0) / (z1 - z0);
            return p0 + t * (p1 - p0);
        }
        }
        return -1e9f;
    }
};

static std::vector<HeightField> g_fields;
static std::deque<Mesh> g_meshes;   // stable addresses for DrawItems

float World::terrainHeight(float x, float z) const {
    float h = 0.f;
    float d = std::hypot(x - BOWL_X, z - BOWL_Z);
    if (d < BOWL_R) {
        if (d < BOWL_R * 0.45f) h = -BOWL_D;
        else {
            float t = (BOWL_R - d) / (BOWL_R * 0.55f);
            h = -BOWL_D * (t * t * (3 - 2 * t));
        }
    }
    return h;
}

float World::supportHeight(float x, float z, float refY) const {
    float h = terrainHeight(x, z);
    for (auto& b : solids)
        if (x >= b.mn.x && x <= b.mx.x && z >= b.mn.z && z <= b.mx.z &&
            b.mx.y <= refY + STEP && b.mx.y > h)
            h = b.mx.y;
    for (auto& f : g_fields)
        if (x >= f.x0 && x <= f.x1 && z >= f.z0 && z <= f.z1) {
            float hh = f.eval(x, z);
            if (hh > -1e8f && hh <= refY + STEP && hh > h) h = hh;
        }
    return h;
}


Vec3 World::supportNormal(float x, float z, float refY) const {
    float h = terrainHeight(x, z);
    int win = -2; // -2 terrain, -1 box, >=0 field index
    for (auto& b : solids)
        if (x >= b.mn.x && x <= b.mx.x && z >= b.mn.z && z <= b.mx.z &&
            b.mx.y <= refY + STEP && b.mx.y > h) { h = b.mx.y; win = -1; }
    for (size_t i = 0; i < g_fields.size(); i++) {
        auto& f = g_fields[i];
        if (x >= f.x0 && x <= f.x1 && z >= f.z0 && z <= f.z1) {
            float hh = f.eval(x, z);
            if (hh > -1e8f && hh <= refY + STEP && hh > h) { h = hh; win = (int)i; }
        }
    }
    if (win == -1) return {0, 1, 0};
    float e = 0.06f;
    auto surf = [&](float X, float Z) {
        if (win >= 0) {
            float hh = g_fields[win].eval(X, Z);
            return hh > -1e8f ? hh : h;
        }
        return terrainHeight(X, Z);
    };
    float dhdx = (surf(x + e, z) - surf(x - e, z)) / (2 * e);
    float dhdz = (surf(x, z + e) - surf(x, z - e)) / (2 * e);
    return Vec3(-dhdx, 1, -dhdz).normalized();
}

bool World::collideWalls(Vec3& pos, Vec3& vel) const {
    bool hit = false;
    const float r = 0.26f;
    for (auto& b : solids) {
        if (pos.x > b.mn.x - r && pos.x < b.mx.x + r &&
            pos.z > b.mn.z - r && pos.z < b.mx.z + r &&
            pos.y + 0.05f > b.mn.y && pos.y < b.mx.y - STEP) {
            float px0 = pos.x - (b.mn.x - r), px1 = (b.mx.x + r) - pos.x;
            float pz0 = pos.z - (b.mn.z - r), pz1 = (b.mx.z + r) - pos.z;
            float m = std::min(std::min(px0, px1), std::min(pz0, pz1));
            if (m == px0) { pos.x = b.mn.x - r; if (vel.x > 0) vel.x = 0; }
            else if (m == px1) { pos.x = b.mx.x + r; if (vel.x < 0) vel.x = 0; }
            else if (m == pz0) { pos.z = b.mn.z - r; if (vel.z > 0) vel.z = 0; }
            else { pos.z = b.mx.z + r; if (vel.z < 0) vel.z = 0; }
            hit = true;
        }
    }
    // height fields whose surface is well above the skater are walls
    // (push out along the axis the field ramps on)
    for (auto& f : g_fields) {
        if (pos.x < f.x0 - r || pos.x > f.x1 + r ||
            pos.z < f.z0 - r || pos.z > f.z1 + r) continue;
        float hh = f.eval(pos.x, pos.z);
        if (hh > -1e8f && hh > pos.y + STEP + 0.05f) {
            if (f.type >= 3) {
                if (pos.z - f.z0 < f.z1 - pos.z) { pos.z = f.z0 - r; if (vel.z > 0) vel.z = 0; }
                else { pos.z = f.z1 + r; if (vel.z < 0) vel.z = 0; }
            } else {
                if (pos.x - f.x0 < f.x1 - pos.x) { pos.x = f.x0 - r; if (vel.x > 0) vel.x = 0; }
                else { pos.x = f.x1 + r; if (vel.x < 0) vel.x = 0; }
            }
            hit = true;
        }
    }
    if (pos.x < -128) { pos.x = -128; if (vel.x < 0) vel.x = 0; hit = true; }
    if (pos.x > 168) { pos.x = 168; if (vel.x > 0) vel.x = 0; hit = true; }
    if (pos.z < -106) { pos.z = -106; if (vel.z < 0) vel.z = 0; hit = true; }
    if (pos.z > 77) { pos.z = 77; if (vel.z > 0) vel.z = 0; hit = true; }
    return hit;
}

int World::findGrindEdge(const Vec3& p) const {
    int best = -1;
    float bestD = 1e9f;
    for (size_t i = 0; i < edges.size(); i++) {
        auto& e = edges[i];
        Vec3 ab = e.b - e.a;
        float t = clampf((p - e.a).dot(ab) / std::max(ab.dot(ab), 1e-5f), 0.f, 1.f);
        Vec3 c = e.a + ab * t;
        float dxz = std::hypot(p.x - c.x, p.z - c.z);
        float dy = std::abs(p.y - c.y);
        float tol = e.rail ? 0.42f : 0.5f;
        if (dxz < tol && dy < 0.5f && p.y < c.y + 0.4f && dxz + dy < bestD) {
            bestD = dxz + dy;
            best = (int)i;
        }
    }
    return best;
}

// ---- construction ----
namespace {

struct Ctx {
    const TexSet& tex;
    World& w;
    Ctx(const TexSet& t, World& ww) : tex(t), w(ww) {}
    std::vector<MeshBuilder> builders;
    struct Pending { MeshBuilder b; Material mat; bool shadow; };
    std::vector<Pending> pending;
    MeshBuilder& mb() { builders.emplace_back(); return builders.back(); }
    void add(const MeshBuilder& m, const Material& mat, bool shadow = true) {
        pending.push_back({m, mat, shadow});
    }
    // Bake hemisphere occlusion vs the solid boxes into vertex alpha, then upload.
    void finish() {
        for (auto& p : pending) {
            bakeAO(p.b);
            g_meshes.push_back(p.b.build());
            w.items.push_back({&g_meshes.back(), Mat4(), p.mat, p.shadow});
        }
    }
    static bool rayBox(const Vec3& o, const Vec3& d, const SolidBox& b, float maxT) {
        float t0 = 0.f, t1 = maxT;
        for (int ax = 0; ax < 3; ax++) {
            float oo = ax == 0 ? o.x : ax == 1 ? o.y : o.z;
            float dd = ax == 0 ? d.x : ax == 1 ? d.y : d.z;
            float mn = ax == 0 ? b.mn.x : ax == 1 ? b.mn.y : b.mn.z;
            float mx = ax == 0 ? b.mx.x : ax == 1 ? b.mx.y : b.mx.z;
            if (std::abs(dd) < 1e-8f) { if (oo < mn || oo > mx) return false; continue; }
            float ta = (mn - oo) / dd, tb = (mx - oo) / dd;
            if (ta > tb) std::swap(ta, tb);
            t0 = std::max(t0, ta); t1 = std::min(t1, tb);
            if (t0 > t1) return false;
        }
        return t1 > 0.f;
    }
    void bakeAO(MeshBuilder& mb) {
        const int K = 8;
        const float R = 2.2f;
        for (auto& vtx : mb.v) {
            Vec3 n(vtx.nx, vtx.ny, vtx.nz);
            if (n.len2() < 1e-6f) continue;
            Vec3 nn = n.normalized();
            Vec3 o(vtx.px + nn.x * 0.03f, vtx.py + nn.y * 0.03f, vtx.pz + nn.z * 0.03f);
            // tangent frame + golden-spiral hemisphere samples
            Vec3 t = (std::abs(nn.y) < 0.9f ? nn.cross(Vec3(0, 1, 0)) : nn.cross(Vec3(1, 0, 0))).normalized();
            Vec3 bb = nn.cross(t);
            int occ = 0;
            for (int i = 0; i < K; i++) {
                float u = (i + 0.5f) / K, v = std::fmod(i * 0.6180339f, 1.f);
                float cz = 1.f - u * 0.85f;            // bias toward normal
                float sz = std::sqrt(std::max(0.f, 1 - cz * cz));
                float a = v * 6.2831853f;
                Vec3 d = t * (sz * std::cos(a)) + bb * (sz * std::sin(a)) + nn * cz;
                bool hit = false;
                for (auto& sb : w.solids) {
                    Vec3 c = (sb.mn + sb.mx) * 0.5f;
                    float rr = (sb.mx - sb.mn).len() * 0.5f + R;
                    if ((c - o).len2() > rr * rr) continue;
                    // ignore the solid the sample starts inside (the prop's own collision box)
                    if (o.x > sb.mn.x - 0.02f && o.x < sb.mx.x + 0.02f &&
                        o.y > sb.mn.y - 0.02f && o.y < sb.mx.y + 0.02f &&
                        o.z > sb.mn.z - 0.02f && o.z < sb.mx.z + 0.02f) continue;
                    if (rayBox(o, d, sb, R)) { hit = true; break; }
                }
                if (hit) occ++;
            }
            float ao = 1.f - (occ / (float)K) * 0.72f;
            vtx.a *= ao;
        }
    }
    void ledgeEdges(float x0, float z0, float x1, float z1, float y) {
        w.edges.push_back({{x0, y, z0}, {x1, y, z0}, false});
        w.edges.push_back({{x0, y, z1}, {x1, y, z1}, false});
        w.edges.push_back({{x0, y, z0}, {x0, y, z1}, false});
        w.edges.push_back({{x1, y, z0}, {x1, y, z1}, false});
    }
};

void addHF(float x0, float z0, float x1, float z1, int type, float p0, float p1) {
    g_fields.push_back({x0, z0, x1, z1, type, p0, p1});
}

} // namespace

void World::build(const TexSet& tex) {
    g_fields.clear();
    g_meshes.clear();
    solids.clear();
    edges.clear();
    items.clear();
    Ctx cx(tex, *this);
    const float zc = (MEGA_Z0 + MEGA_Z1) / 2, mw = MEGA_Z1 - MEGA_Z0;

    // ---- height fields ----
    addHF(-6, 12, -4, 16, 1, 0.0f, 0.9f);        // funbox west bank
    addHF(0, 12, 2, 16, 1, 0.9f, 0.0f);          // funbox east bank
    addHF(56, MEGA_Z0, 64, MEGA_Z1, 2, 64, 8);   // mega roll-in (rises toward -x)
    addHF(69, MEGA_Z0, 73, MEGA_Z1, 0, 69, 5.5f); // kicker (46 deg lip)
    addHF(77, MEGA_Z0, 91, MEGA_Z1, 1, 3.0f, 0.0f); // landing
    addHF(91, MEGA_Z0, 98, MEGA_Z1, 0, 91, 7);   // big quarter (rises toward +x)
    addHF(42, -38, 44.5f, -30, 2, 44.5f, 2.5f);  // mini ramp west transition
    addHF(49.5f, -38, 52, -30, 0, 49.5f, 2.5f);  // mini ramp east transition
    addHF(-20, -45, 35, -42, 4, -42, 2.8f);      // north wall quarter pipe
    addHF(-66, 55, -26, 58, 3, 55, 2.4f);        // waterfront quarter pipe
    addHF(-58, -4, -54, 12, 1, 0.7f, 0.0f);      // loading-dock access bank
    // Outer-district rideable terrain: the map now continues into a western
    // industrial yard, a northern schoolyard/terrace and an eastern downtown
    // extension instead of ending at the original plaza walls.
    addHF(-126, -20, -122, 20, 2, -122, 4.0f);   // west wall quarter pipe
    addHF(-124, 30, -110, 44, 1, 0.0f, 1.0f);    // dock access bank west
    addHF(-60, -106, 70, -102, 4, -102, 4.0f);   // north wall quarter pipe
    addHF(-20, -92, 36, -72, 5, 1.2f, 0.0f);     // schoolyard terrace bank
    addHF(162, -10, 167, 42, 0, 162, 5.0f);      // east wall quarter pipe
    addHF(120, 18, 138, 34, 1, 1.4f, 0.0f);      // downtown bank

    // ---- solids ----
    solids.push_back({{PLAT_X0, 0, PLAT_Z0}, {PLAT_X1, PLAT_H, PLAT_Z1}}); // plateau
    for (int i = 0; i < 5; i++) {                                          // stairs
        float zA = STAIR_Z0 + i * STAIR_D;
        solids.push_back({{STAIR_X0, 0, zA}, {STAIR_X1, PLAT_H - (i + 1) * 0.25f, zA + STAIR_D}});
    }
    for (int i = 0; i < 6; i++) {                                          // hubbas
        float zA = STAIR_Z0 + i * STAIR_D, top = PLAT_H + 0.22f - i * 0.25f;
        solids.push_back({{STAIR_X0 - 1.3f, 0, zA}, {STAIR_X0 - 0.05f, top, zA + STAIR_D}});
        solids.push_back({{STAIR_X1 + 0.05f, 0, zA}, {STAIR_X1 + 1.3f, top, zA + STAIR_D}});
    }
    solids.push_back({{-4.5f, 0, -4}, {0, 0.45f, -2.2f}});                 // ledge 1
    solids.push_back({{31, 0, 6}, {36.5f, 0.5f, 7.7f}});                   // ledge 2
    solids.push_back({{-4, 0, 12}, {0, 0.9f, 16}});                        // funbox
    solids.push_back({{-21.2f, 0, 19.6f}, {-19, 0.42f, 20.4f}});           // bench
    solids.push_back({{7, 0, 29.6f}, {9.2f, 0.42f, 30.4f}});               // bench
    solids.push_back({{7.2f, 0, -22.6f}, {8.8f, 0.72f, -21.4f}});          // picnic tabletop
    solids.push_back({{7.2f, 0, -23.3f}, {8.8f, 0.42f, -22.8f}});          // picnic seat S
    solids.push_back({{7.2f, 0, -21.2f}, {8.8f, 0.42f, -20.7f}});          // picnic seat N
    solids.push_back({{-41.1f, 0, 8.9f}, {-38.9f, 0.55f, 11.1f}});         // planter
    solids.push_back({{38.9f, 0, -21.1f}, {41.1f, 0.55f, -18.9f}});        // planter
    solids.push_back({{-9.1f, 0, 34.9f}, {-6.9f, 0.55f, 37.1f}});          // planter
    solids.push_back({{-29.1f, 0, -3.1f}, {-26.9f, 0.55f, -0.9f}});        // plaza planter
    solids.push_back({{22.9f, 0, 12.9f}, {25.1f, 0.55f, 15.1f}});          // plaza planter
    solids.push_back({{-49, 0, -9}, {-47, 0.8f, -7.6f}});                  // barrier
    solids.push_back({{19, 0, 35.4f}, {21, 0.8f, 36.8f}});                 // barrier
    solids.push_back({{-21, 0, 37.4f}, {-19, 0.8f, 38.8f}});               // barrier
    solids.push_back({{-69, 0, -4}, {-58, 0.7f, 12}});                     // loading dock platform
    solids.push_back({{-5, 0, 42}, {15, 0.45f, 44}});                      // south promenade ledge
    solids.push_back({{44, 0, -4}, {56, 0.45f, -2}});                      // east street ledge
    solids.push_back({{-44, 0, -15}, {-34, 0.42f, -13}});                  // industrial ledge
    solids.push_back({{-6.4f, 0, 20.95f}, {0.4f, 2.4f, 21.35f}});          // plaza mural wallride
    solids.push_back({{-14.35f, 0, 6.8f}, {-13.95f, 2.5f, 13.2f}});        // west mural wallride
    solids.push_back({{50, 0, MEGA_Z0}, {56, 8, MEGA_Z1}});                // mega tower
    solids.push_back({{98, 0, MEGA_Z0}, {106, 7, MEGA_Z1}});               // mega deck
    solids.push_back({{39, 0, -38}, {42, 2.5f, -30}});                     // mini ramp west deck
    solids.push_back({{52, 0, -38}, {55, 2.5f, -30}});                     // mini ramp east deck
    solids.push_back({{-30, 0, 18.4f}, {30, 0.14f, 19.0f}});               // curb
    solids.push_back({{-30, 0, -8.6f}, {10, 0.14f, -8.0f}});               // curb
    solids.push_back({{-129.5f, 0, -108}, {-128.5f, 1, 78}});               // west perimeter wall
    solids.push_back({{168.5f, 0, -108}, {169.5f, 1, 78}});                 // east perimeter wall
    solids.push_back({{-130, 0, -108.5f}, {170, 1, -107.5f}});              // north perimeter wall
    solids.push_back({{-130, 0, 77.5f}, {170, 1, 78.5f}});                  // south promenade rail line
    // West industrial yard obstacles.
    solids.push_back({{-118, 0, 30}, {-104, 0.55f, 31.6f}});
    solids.push_back({{-96, 0, -24}, {-82, 0.5f, -22.4f}});
    solids.push_back({{-112, 0, 10}, {-109, 4.7f, 20}});                   // shipping container stack
    solids.push_back({{-126, 0, 32}, {-110, 1.0f, 44}});                    // outer loading dock
    // North schoolyard terrace, stair set and furniture.
    solids.push_back({{-20, 0, -106}, {36, 1.2f, -92}});                    // terrace platform
    for (int i = 0; i < 5; i++) {
        float zA = -92 + i * 3.6f;
        solids.push_back({{40, 0, zA}, {52, 1.2f - (i + 1) * 0.24f, zA + 3.6f}});
    }
    solids.push_back({{-8, 0, -82}, {8, 0.5f, -80.4f}});
    solids.push_back({{18, 0, -64}, {30, 0.45f, -62.4f}});
    // East downtown extension obstacles.
    solids.push_back({{118, 0, -4}, {132, 0.5f, -2.4f}});
    solids.push_back({{138, 0, -4}, {152, 0.5f, -2.4f}});
    solids.push_back({{122, 0, 38}, {134, 0.55f, 39.6f}});
    solids.push_back({{146, 0, 16}, {158, 0.55f, 17.6f}});

    // ---- grind edges ----
    edges.push_back({{18, 2.15f, -6.4f}, {18, 0.85f, 4.2f}, true});        // handrail mid
    edges.push_back({{16.6f, 2.15f, -6.4f}, {16.6f, 0.85f, 4.2f}, true});  // handrail left
    edges.push_back({{STAIR_X0 - 0.05f, PLAT_H + 0.22f, STAIR_Z0},
                     {STAIR_X0 - 0.05f, PLAT_H + 0.22f - 6 * 0.25f, STAIR_Z0 + 6 * STAIR_D}, false});
    edges.push_back({{STAIR_X1 + 0.05f, PLAT_H + 0.22f, STAIR_Z0},
                     {STAIR_X1 + 0.05f, PLAT_H + 0.22f - 6 * 0.25f, STAIR_Z0 + 6 * STAIR_D}, false});
    cx.ledgeEdges(-4.5f, -4, 0, -2.2f, 0.45f);
    cx.ledgeEdges(31, 6, 36.5f, 7.7f, 0.5f);
    cx.ledgeEdges(-4, 12, 0, 16, 0.9f);
    cx.ledgeEdges(-21.2f, 19.6f, -19, 20.4f, 0.42f);
    cx.ledgeEdges(-18.6f, -15.2f, -13.4f, -12.8f, 0.24f);
    cx.ledgeEdges(11.4f, -25.2f, 16.6f, -22.8f, 0.24f);
    cx.ledgeEdges(-26.6f, 28.8f, -21.4f, 31.2f, 0.24f);
    cx.ledgeEdges(19.4f, 20.8f, 24.6f, 23.2f, 0.24f);
    for (auto& mp : {Vec4(-18.6f, -15.2f, -13.4f, -12.8f), Vec4(11.4f, -25.2f, 16.6f, -22.8f),
                     Vec4(-26.6f, 28.8f, -21.4f, 31.2f), Vec4(19.4f, 20.8f, 24.6f, 23.2f)})
        solids.push_back({{mp.x, 0, mp.y}, {mp.z, 0.24f, mp.w}});
    cx.ledgeEdges(7, 29.6f, 9.2f, 30.4f, 0.42f);
    cx.ledgeEdges(7.2f, -22.6f, 8.8f, -21.4f, 0.72f);
    cx.ledgeEdges(-49, -9, -47, -7.6f, 0.8f);
    cx.ledgeEdges(19, 35.4f, 21, 36.8f, 0.8f);
    cx.ledgeEdges(-69, -4, -58, 12, 0.7f);
    cx.ledgeEdges(-5, 42, 15, 44, 0.45f);
    cx.ledgeEdges(44, -4, 56, -2, 0.45f);
    cx.ledgeEdges(-44, -15, -34, -13, 0.42f);
    edges.push_back({{-19, 0.55f, 6}, {-13, 0.55f, 6}, true});             // flatbar
    edges.push_back({{2, 0.55f, -14}, {2, 0.55f, -8}, true});              // north flatbar
    edges.push_back({{-46, 0.55f, 28}, {-40, 0.55f, 28}, true});           // lot rail
    edges.push_back({{-56, 0.55f, 20}, {-50, 0.55f, 20}, true});           // dock rail
    edges.push_back({{32, 0.55f, 34}, {38, 0.55f, 34}, true});             // promenade rail
    edges.push_back({{62, 0.55f, -16}, {68, 0.55f, -16}, true});           // downtown rail
    cx.ledgeEdges(-118, 30, -104, 31.6f, 0.55f);
    cx.ledgeEdges(-96, -24, -82, -22.4f, 0.5f);
    cx.ledgeEdges(-126, 32, -110, 44, 1.0f);
    cx.ledgeEdges(-20, -106, 36, -92, 1.2f);
    cx.ledgeEdges(-8, -82, 8, -80.4f, 0.5f);
    cx.ledgeEdges(18, -64, 30, -62.4f, 0.45f);
    cx.ledgeEdges(118, -4, 132, -2.4f, 0.5f);
    cx.ledgeEdges(138, -4, 152, -2.4f, 0.5f);
    cx.ledgeEdges(122, 38, 134, 39.6f, 0.55f);
    cx.ledgeEdges(146, 16, 158, 17.6f, 0.55f);
    edges.push_back({{-124, 4.04f, -20}, {-124, 4.04f, 20}, false});       // west QP coping
    edges.push_back({{-60, 4.04f, -104}, {70, 4.04f, -104}, false});       // north QP coping
    edges.push_back({{166.2f, 5.04f, -10}, {166.2f, 5.04f, 42}, false});   // east QP coping
    edges.push_back({{-104, 0.55f, 12}, {-96, 0.55f, 12}, true});          // industrial flatbar
    edges.push_back({{12, 0.55f, -76}, {22, 0.55f, -76}, true});           // schoolyard flatbar
    edges.push_back({{136, 0.55f, 8}, {146, 0.55f, 8}, true});             // downtown flatbar
    edges.push_back({{40, 1.45f, -92}, {40, 0.25f, -74}, true});           // school handrail
    edges.push_back({{52, 1.45f, -92}, {52, 0.25f, -74}, true});
    addHF(-26, -14, -22, -10, 1, 0.f, 0.8f);                               // kicker ramp
    // mini ramp coping (grindable lips)
    edges.push_back({{42, 2.52f, -38}, {42, 2.52f, -30}, false});
    edges.push_back({{52, 2.52f, -38}, {52, 2.52f, -30}, false});
    edges.push_back({{-20, 2.82f, -44.8f}, {35, 2.82f, -44.8f}, false});   // north QP coping
    edges.push_back({{-66, 2.42f, 57.4f}, {-26, 2.42f, 57.4f}, false});    // waterfront QP coping
    {   // bowl coping ring
        for (int i = 0; i < 24; i++) {
            float a0 = i / 24.f * 6.2831853f, a1 = (i + 1) / 24.f * 6.2831853f;
            float r = BOWL_R + 0.02f;
            edges.push_back({{BOWL_X + std::cos(a0) * r, 0.06f, BOWL_Z + std::sin(a0) * r},
                             {BOWL_X + std::cos(a1) * r, 0.06f, BOWL_Z + std::sin(a1) * r}, true});
        }
    }

    // ---- ground + asphalt lot ----
    {
        auto& m = cx.mb();
        const float x0 = -130, x1 = 170, z0 = -108, z1 = 78, st = 3.f;
        const float holeR = BOWL_R + 1.6f;
        for (float x = x0; x < x1; x += st)
            for (float z = z0; z < z1; z += st) {
                float mx = x + st / 2, mz = z + st / 2;
                if (std::hypot(mx - BOWL_X, mz - BOWL_Z) < holeR) continue;
                // large-scale patchwork tinting: big soft tonal zones so the plain
                // does not read as one uniform sheet from any distance
                float pn = std::sin(mx * 0.061f + 2.0f) * std::sin(mz * 0.053f + 0.7f)
                         + 0.6f * std::sin(mx * 0.021f + mz * 0.017f + 4.0f);
                float tone = 0.92f + 0.08f * clampf(pn * 0.5f + 0.5f, 0.f, 1.f);
                float warm = 1.f + 0.03f * std::sin(mx * 0.013f - mz * 0.011f);
                m.setColor({tone * warm, tone, tone * (2 - warm) * 0.995f});
                unsigned a = m.vert({x, 0, z}, {0, 1, 0}, x * 0.22f, z * 0.22f);
                unsigned b = m.vert({x + st, 0, z}, {0, 1, 0}, (x + st) * 0.22f, z * 0.22f);
                unsigned c = m.vert({x + st, 0, z + st}, {0, 1, 0}, (x + st) * 0.22f, (z + st) * 0.22f);
                unsigned d = m.vert({x, 0, z + st}, {0, 1, 0}, x * 0.22f, (z + st) * 0.22f);
                m.tri(a, c, b); m.tri(a, d, c);
            }
        cx.add(m, {tex.concrete, 1.f, {1,1,1}, 0.18f, 24.f, 1.f, 0.f, 0.f}, false);
    }
    {
        auto& m = cx.mb();
        m.setColor({1, 1, 1});
        const float st = 2.f;
        for (float x = -58; x < -20; x += st)
            for (float z = 22; z < 48; z += st) {
                unsigned a = m.vert({x, 0.015f, z}, {0, 1, 0}, x * 0.08f, z * 0.08f);
                unsigned b = m.vert({x + st, 0.015f, z}, {0, 1, 0}, (x + st) * 0.08f, z * 0.08f);
                unsigned c = m.vert({x + st, 0.015f, z + st}, {0, 1, 0}, (x + st) * 0.08f, (z + st) * 0.08f);
                unsigned d = m.vert({x, 0.015f, z + st}, {0, 1, 0}, x * 0.08f, (z + st) * 0.08f);
                m.tri(a, c, b); m.tri(a, d, c);
            }
        cx.add(m, {tex.asphalt, 1.f, {1,1,1}, 0.15f, 20.f, 1.f, 0.f, 0.f}, false);
    }
    // east downtown street: a dark asphalt band cutting through the concrete plaza
    {
        auto& m = cx.mb();
        m.setColor({0.9f, 0.92f, 0.95f});
        const float st = 2.f;
        for (float x = 56; x < 102; x += st)
            for (float z = -10; z < 10; z += st) {
                unsigned a = m.vert({x, 0.018f, z}, {0, 1, 0}, x * 0.07f, z * 0.07f);
                unsigned b = m.vert({x + st, 0.018f, z}, {0, 1, 0}, (x + st) * 0.07f, z * 0.07f);
                unsigned c = m.vert({x + st, 0.018f, z + st}, {0, 1, 0}, (x + st) * 0.07f, (z + st) * 0.07f);
                unsigned d = m.vert({x, 0.018f, z + st}, {0, 1, 0}, x * 0.07f, (z + st) * 0.07f);
                m.tri(a, c, b); m.tri(a, d, c);
            }
        cx.add(m, {tex.asphalt, 1.1f, {0.48f,0.52f,0.58f}, 0.16f, 22.f, 1.f, 0.f, 0.f}, false);
    }
    // Blender bowl asset replaces the procedural shell when present
    std::map<std::string, Mesh> bowlParts;
    bool hasBowl = loadObjParts("assets/bowl.obj", bowlParts) ||
                   loadObjParts("../assets/bowl.obj", bowlParts);
    static std::map<std::string, Mesh> bowlStore;
    if (hasBowl) bowlStore = std::move(bowlParts);

    // bowl + rim flange
    if (!hasBowl) {
        auto& m = cx.mb();
        m.setColor({1, 1, 1});
        m.bowl({BOWL_X, 0, BOWL_Z}, BOWL_R, BOWL_D, 56, 10);
        int n = 56;
        for (int i = 0; i < n; i++) {
            float a0 = i / (float)n * 6.2831853f, a1 = (i + 1) / (float)n * 6.2831853f;
            Vec3 p00(BOWL_X + std::cos(a0) * BOWL_R, -0.001f, BOWL_Z + std::sin(a0) * BOWL_R);
            Vec3 p01(BOWL_X + std::cos(a1) * BOWL_R, -0.001f, BOWL_Z + std::sin(a1) * BOWL_R);
            Vec3 p10(BOWL_X + std::cos(a0) * (BOWL_R + 1.8f), 0.02f, BOWL_Z + std::sin(a0) * (BOWL_R + 1.8f));
            Vec3 p11(BOWL_X + std::cos(a1) * (BOWL_R + 1.8f), 0.02f, BOWL_Z + std::sin(a1) * (BOWL_R + 1.8f));
            m.quad(p00, p01, p11, p10, {0, 1, 0}, 1.f, 1.f);
        }
        cx.add(m, {tex.concreteBowl, 1.6f, {1,1,1}, 0.22f, 28.f, 1.f, 0.f, 0.f});
        // coping
        auto& c = cx.mb();
        c.setColor({1, 1, 1});
        for (int i = 0; i < 48; i++) {
            float a0 = i / 48.f * 6.2831853f, a1 = (i + 1) / 48.f * 6.2831853f;
            float r = BOWL_R + 0.02f;
            c.cylinder({BOWL_X + std::cos(a0) * r, 0.055f, BOWL_Z + std::sin(a0) * r},
                       {BOWL_X + std::cos(a1) * r, 0.055f, BOWL_Z + std::sin(a1) * r}, 0.05f, 6);
        }
        cx.add(c, {tex.metal, 1.f, {0.9f,0.92f,0.95f}, 0.9f, 90.f, 1.f, 0.8f, 0.f});
    }
    if (hasBowl) {
        for (auto& kv : bowlStore) {
            Material mm = kv.first.rfind("concrete", 0) == 0
                ? Material{tex.concreteBowl, 1.6f, {1,1,1}, 0.22f, 28.f, 1.f, 0.f, 0.f}
                : kv.first == "tile_band"
                    ? Material{0, 1.f, {0.55f, 0.72f, 0.85f}, 0.35f, 40.f, 1.f, 0.2f, 0.f}
                    : Material{tex.metal, 1.f, {0.9f,0.92f,0.95f}, 0.9f, 90.f, 1.f, 0.8f, 0.f};
            items.push_back({&kv.second, Mat4(), mm, true});
        }
    }
    // Blender stair set asset replaces the procedural shells when present
    std::map<std::string, Mesh> stairParts;
    bool hasStairs = loadObjParts("assets/stairs.obj", stairParts) ||
                     loadObjParts("../assets/stairs.obj", stairParts);
    static std::map<std::string, Mesh> stairStore;
    if (hasStairs) stairStore = std::move(stairParts);
    // plateau + stairs (concrete)
    {
        auto& m = cx.mb();
        m.setColor({1, 1, 1});
        m.box({(PLAT_X0 + PLAT_X1) / 2, PLAT_H / 2, (PLAT_Z0 + PLAT_Z1) / 2},
              {(PLAT_X1 - PLAT_X0) / 2, PLAT_H / 2, (PLAT_Z1 - PLAT_Z0) / 2});
        if (!hasStairs) for (int i = 0; i < 5; i++) {
            float zA = STAIR_Z0 + i * STAIR_D, top = PLAT_H - (i + 1) * 0.25f;
            m.box({(STAIR_X0 + STAIR_X1) / 2, top / 2, zA + STAIR_D / 2},
                  {(STAIR_X1 - STAIR_X0) / 2, top / 2, STAIR_D / 2});
        }
        cx.add(m, {tex.concrete, 0.4f, {1,1,1}, 0.18f, 24.f, 1.f, 0.f, 0.f});
    }
    // hubbas (painted)
    {
        auto& hb = cx.mb();
        hb.setColor({1, 1, 1});
        if (!hasStairs) for (int i = 0; i < 6; i++) {
            float zA = STAIR_Z0 + i * STAIR_D, top = PLAT_H + 0.22f - i * 0.25f;
            hb.box({STAIR_X0 - 0.675f, top / 2, zA + STAIR_D / 2}, {0.625f, top / 2, STAIR_D / 2});
            hb.box({STAIR_X1 + 0.675f, top / 2, zA + STAIR_D / 2}, {0.625f, top / 2, STAIR_D / 2});
        }
        cx.add(hb, {tex.curbPaint, 0.6f, {1,1,1}, 0.3f, 40.f, 1.f, 0.05f, 0.f});
    }
    if (hasStairs) {
        for (auto& kv : stairStore) {
            Material mm{tex.concrete, 0.4f, {1,1,1}, 0.18f, 24.f, 1.f, 0.f, 0.f};
            // concrete-tinted hubbas + darker steel: raw white read as PVC plastic
            if (kv.first == "paint_hubba") mm = Material{tex.concrete, 0.6f, {0.72f, 0.68f, 0.62f}, 0.18f, 22.f, 1.f, 0.f, 0.f};
            else if (kv.first == "metal_rail") mm = Material{tex.metal, 1.f, {0.55f,0.58f,0.62f}, 0.8f, 90.f, 1.f, 0.7f, 0.f};
            else if (kv.first == "concrete_nosing") mm.color = {0.7f, 0.7f, 0.68f};
            items.push_back({&kv.second, Mat4(), mm, true});
        }
    }
    // rails (metal)
    {
        auto& m = cx.mb();
        m.setColor({1, 1, 1});
        auto rail = [&](float x) {
            m.cylinder({x, 2.15f, -6.4f}, {x, 0.85f, 4.2f}, 0.04f, 12);
            m.cylinder({x, 0, -6.2f}, {x, 1.9f, -6.2f}, 0.03f, 8);
            m.cylinder({x, 0, 4.0f}, {x, 0.7f, 4.0f}, 0.03f, 8);
            m.cylinder({x, 0, -1.2f}, {x, 1.5f, -1.2f}, 0.03f, 8);
        };
        if (!hasStairs) { rail(18); rail(16.6f); }
        m.cylinder({-19, 0.55f, 6}, {-13, 0.55f, 6}, 0.04f, 12);
        m.cylinder({-19, 0, 6}, {-19, 0.55f, 6}, 0.03f, 8);
        m.cylinder({-13, 0, 6}, {-13, 0.55f, 6}, 0.03f, 8);
        m.cylinder({-16, 0, 6}, {-16, 0.55f, 6}, 0.03f, 8);
        m.cylinder({2, 0.55f, -14}, {2, 0.55f, -8}, 0.04f, 12);
        m.cylinder({2, 0, -14}, {2, 0.55f, -14}, 0.03f, 8);
        m.cylinder({2, 0, -8}, {2, 0.55f, -8}, 0.03f, 8);
        m.cylinder({2, 0, -11}, {2, 0.55f, -11}, 0.03f, 8);
        m.cylinder({-46, 0.55f, 28}, {-40, 0.55f, 28}, 0.04f, 12);
        m.cylinder({-46, 0, 28}, {-46, 0.55f, 28}, 0.03f, 8);
        m.cylinder({-40, 0, 28}, {-40, 0.55f, 28}, 0.03f, 8);
        m.cylinder({-43, 0, 28}, {-43, 0.55f, 28}, 0.03f, 8);
        auto flatbar = [&](float x0, float z0, float x1, float z1) {
            m.cylinder({x0, 0.55f, z0}, {x1, 0.55f, z1}, 0.04f, 12);
            m.cylinder({x0, 0, z0}, {x0, 0.55f, z0}, 0.03f, 8);
            m.cylinder({x1, 0, z1}, {x1, 0.55f, z1}, 0.03f, 8);
            m.cylinder({(x0 + x1) * 0.5f, 0, (z0 + z1) * 0.5f}, {(x0 + x1) * 0.5f, 0.55f, (z0 + z1) * 0.5f}, 0.03f, 8);
        };
        flatbar(-56, 20, -50, 20);
        flatbar(32, 34, 38, 34);
        flatbar(62, -16, 68, -16);
        // coping on the two new perimeter quarter pipes
        m.cylinder({-20, 2.82f, -44.8f}, {35, 2.82f, -44.8f}, 0.05f, 12);
        m.cylinder({-66, 2.42f, 57.4f}, {-26, 2.42f, 57.4f}, 0.05f, 12);
        cx.add(m, {tex.metal, 1.f, {0.92f,0.93f,0.96f}, 1.0f, 128.f, 1.f, 0.9f, 0.f});
    }
    // benches — Blender asset when present
    std::map<std::string, Mesh> benchParts;
    bool hasBench = loadObjParts("assets/bench.obj", benchParts) ||
                    loadObjParts("../assets/bench.obj", benchParts);
    static std::map<std::string, Mesh> benchStore;
    if (hasBench) benchStore = std::move(benchParts);
    if (hasBench) {
        for (auto& kv : benchStore) {
            Material mm = kv.first.rfind("wood", 0) == 0
                ? Material{tex.wood, 0.6f, {1,1,1}, 0.25f, 40.f, 1.f, 0.f, 0.f}
                : Material{tex.metal, 1.f, {0.3f, 0.32f, 0.35f}, 0.6f, 70.f, 1.f, 0.4f, 0.f};
            items.push_back({&kv.second, Mat4(), mm, true});
        }
    }
    // ledges, benches, funbox top, planters (concrete)
    {
        auto& m = cx.mb();
        m.setColor({1, 1, 1});
        m.box({-2.25f, 0.225f, -3.1f}, {2.25f, 0.225f, 0.9f});
        m.box({33.75f, 0.25f, 6.85f}, {2.75f, 0.25f, 0.85f});
        m.box({-2, 0.45f, 14}, {2, 0.45f, 2});
        if (!hasBench) {
            m.box({-20.1f, 0.21f, 20}, {1.1f, 0.21f, 0.4f});
            m.box({8.1f, 0.21f, 30}, {1.1f, 0.21f, 0.4f});
        }
        // mural wallrides: real concrete backing for the large plaza tags
        m.box({-3, 1.2f, 21.15f}, {3.4f, 1.2f, 0.20f});
        m.box({-14.15f, 1.25f, 10}, {0.20f, 1.25f, 3.2f});
        // manual pads: low wide platforms filling the empty midfield
        m.box({-16, 0.12f, -14}, {2.6f, 0.12f, 1.2f});
        m.box({14, 0.12f, -24}, {2.6f, 0.12f, 1.2f});
        m.box({-24, 0.12f, 30}, {2.6f, 0.12f, 1.2f});
        m.box({22, 0.12f, 22}, {2.6f, 0.12f, 1.2f});
        // dense street lines: loading dock plus long grind ledges in the once-empty quadrants
        m.box({-63.5f, 0.35f, 4}, {5.5f, 0.35f, 8});
        m.box({5, 0.225f, 43}, {10, 0.225f, 1});
        m.box({50, 0.225f, -3}, {6, 0.225f, 1});
        m.box({-39, 0.21f, -14}, {5, 0.21f, 1});
        cx.add(m, {tex.concrete, 0.5f, {1,1,1}, 0.2f, 30.f, 1.f, 0.f, 0.f});
        // terracotta planters: warm color accents against the grey concrete
        auto& pl = cx.mb();
        pl.setColor({1, 1, 1});
        for (auto& p : {Vec2(-40, 10), Vec2(40, -20), Vec2(-8, 36), Vec2(36, 26), Vec2(62, 4), Vec2(78, 20), Vec2(-28, -2), Vec2(24, 14)})
            pl.cylinder({p.x, 0, p.y}, {p.x, 0.55f, p.y}, 1.1f, 20);
        cx.add(pl, {tex.concrete, 0.5f, {0.72f, 0.38f, 0.25f}, 0.15f, 24.f, 1.f, 0.f, 0.f});
        // metal coping strips on ledge + manual pad edges — the defining Skate 3
        // ledge detail, and the visual anchor for where grinds lock
        auto& cp = cx.mb();
        cp.setColor({1, 1, 1});
        auto strip = [&](float x0, float z0, float x1, float z1, float y) {
            // thin metal strip along the edge segment
            float cx2 = (x0 + x1) / 2, cz2 = (z0 + z1) / 2;
            float hx = std::abs(x1 - x0) / 2 + 0.02f, hz = std::abs(z1 - z0) / 2 + 0.02f;
            cp.box({cx2, y - 0.015f, cz2}, {std::max(hx, 0.025f), 0.015f, std::max(hz, 0.025f)});
        };
        strip(-4.5f, -4, 0, -4, 0.45f); strip(-4.5f, -2.2f, 0, -2.2f, 0.45f);
        strip(31, 6, 36.5f, 6, 0.5f); strip(31, 7.7f, 36.5f, 7.7f, 0.5f);
        strip(-4, 12, 0, 12, 0.9f); strip(-4, 16, 0, 16, 0.9f);
        strip(-18.6f, -15.2f, -13.4f, -15.2f, 0.24f); strip(-18.6f, -12.8f, -13.4f, -12.8f, 0.24f);
        strip(11.4f, -25.2f, 16.6f, -25.2f, 0.24f); strip(11.4f, -22.8f, 16.6f, -22.8f, 0.24f);
        strip(-26.6f, 28.8f, -21.4f, 28.8f, 0.24f); strip(-26.6f, 31.2f, -21.4f, 31.2f, 0.24f);
        strip(19.4f, 20.8f, 24.6f, 20.8f, 0.24f); strip(19.4f, 23.2f, 24.6f, 23.2f, 0.24f);
        strip(-5, 42, 15, 42, 0.45f); strip(-5, 44, 15, 44, 0.45f);
        strip(44, -4, 56, -4, 0.45f); strip(44, -2, 56, -2, 0.45f);
        strip(-44, -15, -34, -15, 0.42f); strip(-44, -13, -34, -13, 0.42f);
        strip(-69, -4, -69, 12, 0.7f);
        cx.add(cp, {tex.metal, 0.8f, {0.88f,0.9f,0.94f}, 1.0f, 110.f, 1.f, 0.85f, 0.f});
    }
    // parked cars on the asphalt lot — Blender car asset when present
    std::map<std::string, Mesh> carParts;
    bool hasCar = loadObjParts("assets/car.obj", carParts) ||
                  loadObjParts("../assets/car.obj", carParts);
    static std::map<std::string, Mesh> carStore;
    if (hasCar) carStore = std::move(carParts);
    {
        auto addCarAsset = [&](float cx0, float cz0, const Vec3& paint) {
            Mat4 t = Mat4::translation({cx0, 0, cz0});
            for (auto& kv : carStore) {
                Material mm{0, 1.f, {1,1,1}, 0.9f, 140.f, 0.9f, 0.35f, 0.f};
                if (kv.first == "paint_body") mm.color = paint;
                else if (kv.first == "glass_cabin") { mm.color = {0.10f, 0.13f, 0.17f}; mm.specular = 0.95f; mm.shininess = 160.f; }
                else if (kv.first == "rubber_wheel") { mm.color = {0.03f, 0.03f, 0.03f}; mm.specular = 0.1f; mm.shininess = 8.f; mm.metal = 0.f; }
                else if (kv.first == "metal_hub") { mm.color = {0.75f, 0.77f, 0.8f}; mm.metal = 1.f; }
                items.push_back({&kv.second, t, mm, true});
            }
            solids.push_back({{cx0 - 0.86f, 0, cz0 - 2.05f}, {cx0 + 0.86f, 1.05f, cz0 + 2.05f}});
        };
        auto addCar = [&](float cx0, float cz0, const Vec3& paint) {
            if (hasCar) { addCarAsset(cx0, cz0, paint); return; }
            MeshBuilder m;
            // stepped body: low hood + trunk, high mid belt, sunken glasshouse
            m.setColor(paint);
            m.box({cx0, 0.42f, cz0}, {0.84f, 0.26f, 2.0f});                   // main tub
            m.box({cx0, 0.60f, cz0 - 1.45f}, {0.80f, 0.10f, 0.55f});          // hood
            m.box({cx0, 0.58f, cz0 + 1.5f}, {0.80f, 0.12f, 0.5f});            // trunk deck
            m.box({cx0, 0.68f, cz0}, {0.78f, 0.10f, 1.35f});                  // cabin floor/sill
            m.setColor(paint * 0.45f + Vec3{0.04f, 0.06f, 0.08f});
            m.box({cx0, 0.82f, cz0 + 0.05f}, {0.70f, 0.16f, 1.05f});          // glasshouse
            m.setColor(paint);
            m.box({cx0, 0.82f, cz0 - 1.02f}, {0.74f, 0.16f, 0.07f});          // windshield frame top
            m.box({cx0, 0.86f, cz0 + 0.05f}, {0.72f, 0.06f, 0.9f});           // roof
            m.setColor({0.02f, 0.02f, 0.02f});
            for (int wsi = 0; wsi < 4; wsi++) {
                float wx = cx0 + (wsi < 2 ? -0.78f : 0.78f);
                float wz = cz0 + (wsi % 2 ? -1.35f : 1.35f);
                m.cylinder({wx, 0.26f, wz - 0.14f}, {wx, 0.26f, wz + 0.14f}, 0.27f, 14);
            }
            m.setColor({0.9f, 0.9f, 0.95f});
            m.box({cx0, 0.45f, cz0 - 2.02f}, {0.75f, 0.05f, 0.02f});          // headlights strip
            m.setColor({0.5f, 0.06f, 0.04f});
            m.box({cx0, 0.48f, cz0 + 2.02f}, {0.75f, 0.05f, 0.02f});          // taillights strip
            cx.add(m, {0, 1.f, {1, 1, 1}, 0.9f, 140.f, 0.9f, 0.35f, 0.f}, true);
            solids.push_back({{cx0 - 0.86f, 0, cz0 - 2.05f}, {cx0 + 0.86f, 1.05f, cz0 + 2.05f}});
        };
        addCar(-52, 38, {0.55f, 0.08f, 0.06f});
        addCar(-44, 40, {0.10f, 0.14f, 0.30f});
        addCar(-27, 45, {0.72f, 0.72f, 0.74f});
        // nose-in parking along the east downtown street
        addCar(63, -14, {0.08f, 0.10f, 0.12f});
        addCar(75, -14, {0.62f, 0.10f, 0.05f});
        addCar(88, 14, {0.78f, 0.78f, 0.76f});
    }
    // kneeling filmer filming the ledge line
    {
        MeshBuilder fm;
        Vec3 bp{-2.2f, 0, -6.4f};                       // base, faces the ledge
        fm.setColor({0.30f, 0.32f, 0.36f});             // hoodie
        fm.capsule(bp + Vec3{0, 0.72f, 0}, bp + Vec3{0, 1.18f, 0}, 0.16f, 10);   // torso
        fm.setColor({0.16f, 0.20f, 0.28f});             // jeans
        fm.capsule(bp + Vec3{-0.10f, 0.55f, 0.02f}, bp + Vec3{-0.10f, 0.28f, 0.34f}, 0.09f, 8); // kneel thigh L
        fm.capsule(bp + Vec3{-0.10f, 0.28f, 0.34f}, bp + Vec3{-0.10f, 0.10f, 0.36f}, 0.07f, 8); // shin L down
        fm.capsule(bp + Vec3{0.12f, 0.55f, -0.04f}, bp + Vec3{0.30f, 0.28f, -0.20f}, 0.09f, 8); // leg R bent
        fm.capsule(bp + Vec3{0.30f, 0.28f, -0.20f}, bp + Vec3{0.36f, 0.06f, -0.42f}, 0.07f, 8); // shin R
        fm.setColor({0.85f, 0.68f, 0.58f});             // skin
        fm.sphere(bp + Vec3{0, 1.38f, 0}, 0.13f, 10, 8);
        fm.capsule(bp + Vec3{-0.16f, 1.05f, 0.02f}, bp + Vec3{-0.06f, 1.20f, 0.42f}, 0.055f, 8); // arm L to cam
        fm.capsule(bp + Vec3{0.16f, 1.05f, 0.02f}, bp + Vec3{0.10f, 1.20f, 0.42f}, 0.055f, 8);  // arm R
        fm.setColor({0.05f, 0.05f, 0.07f});             // camera
        fm.box(bp + Vec3{0.085f, 1.325f, 0.55f}, {0.065f, 0.045f, 0.11f});
        cx.add(fm, {0, 1.f, {1, 1, 1}, 0.05f, 24.f, 1.f, 0.f, 0.f}, true);
        solids.push_back({{bp.x - 0.3f, 0, bp.z - 0.3f}, {bp.x + 0.4f, 1.5f, bp.z + 0.5f}});
    }
    // barriers + curbs (painted)
    {
        auto& pb = cx.mb();
        pb.setColor({1, 1, 1});
        pb.box({-48, 0.4f, -8.3f}, {1.0f, 0.4f, 0.7f});
        pb.box({20, 0.4f, 36.1f}, {1.0f, 0.4f, 0.7f});
        pb.box({-20, 0.4f, 38.1f}, {1.0f, 0.4f, 0.7f});
        pb.box({0, 0.07f, 18.7f}, {30, 0.07f, 0.3f});
        pb.box({-10, 0.07f, -8.3f}, {20, 0.07f, 0.3f});
        cx.add(pb, {tex.curbPaint, 0.6f, {1,1,1}, 0.3f, 40.f, 1.f, 0.05f, 0.f});
    }
    // trees — Blender asset when present
    std::map<std::string, Mesh> treeParts;
    bool hasTrees = loadObjParts("assets/trees.obj", treeParts) ||
                    loadObjParts("../assets/trees.obj", treeParts);
    static std::map<std::string, Mesh> treeStore;
    if (hasTrees) treeStore = std::move(treeParts);
    if (hasTrees) {
        for (auto& kv : treeStore) {
            Material mm = kv.first.rfind("bark", 0) == 0
                ? Material{tex.bark, 1.f, {1,1,1}, 0.1f, 16.f, 1.f, 0.f, 0.f}
                : Material{tex.leaf, 1.35f, {0.72f,0.92f,0.62f}, 0.10f, 18.f, 1.f, 0.f, 0.f};
            items.push_back({&kv.second, Mat4(), mm, true});
        }
    }
    // trees
    if (!hasTrees) {
        auto& tr = cx.mb();
        tr.setColor({1, 1, 1});
        for (auto& p : {Vec2(-40, 10), Vec2(40, -20), Vec2(-8, 36)})
            tr.cylinder({p.x, 0.55f, p.y}, {p.x, 2.6f, p.y}, 0.14f, 8);
        cx.add(tr, {tex.bark, 1.f, {1,1,1}, 0.1f, 16.f, 1.f, 0.f, 0.f});
        auto& lf = cx.mb();
        lf.setColor({1, 1, 1});
        unsigned sd = 9;
        for (auto& p : {Vec2(-40, 10), Vec2(40, -20), Vec2(-8, 36)}) {
            // irregular canopy cluster: several offset blobs at varied heights/sizes
            lf.sphere({p.x, 3.7f, p.y}, 1.35f, 14, 10);
            for (int b = 0; b < 6; b++) {
                float ang = randf(sd) * 6.28f, rr = 0.5f + randf(sd) * 0.85f;
                float bx = p.x + std::cos(ang) * rr, bz = p.y + std::sin(ang) * rr;
                float by = 3.1f + randf(sd) * 1.5f;
                float br = 0.55f + randf(sd) * 0.6f;
                lf.sphere({bx, by, bz}, br, 10, 7);
            }
        }
        cx.add(lf, {tex.leaf, 1.f, {1,1,1}, 0.15f, 20.f, 1.f, 0.f, 0.f});
        // extra free-standing trees softening the lot edges
        auto& tr2 = cx.mb();
        tr2.setColor({1, 1, 1});
        auto& lf2 = cx.mb();
        lf2.setColor({1, 1, 1});
        for (auto& p : {Vec2(-60, 30), Vec2(-58, -18), Vec2(60, 10), Vec2(56, -30), Vec2(-30, 50), Vec2(20, 48),
                        Vec2(38, 34), Vec2(52, 44), Vec2(70, 22), Vec2(80, 8), Vec2(64, -12), Vec2(44, 40)}) {
            tr2.cylinder({p.x, 0, p.y}, {p.x, 2.9f, p.y}, 0.16f, 8);
            lf2.sphere({p.x, 3.9f, p.y}, 1.5f, 14, 10);
            for (int b = 0; b < 6; b++) {
                float ang = randf(sd) * 6.28f, rr = 0.5f + randf(sd) * 0.9f;
                float bx = p.x + std::cos(ang) * rr, bz = p.y + std::sin(ang) * rr;
                float by = 3.2f + randf(sd) * 1.6f;
                float br = 0.6f + randf(sd) * 0.65f;
                lf2.sphere({bx, by, bz}, br, 10, 7);
            }
        }
        cx.add(tr2, {tex.bark, 1.f, {1,1,1}, 0.1f, 16.f, 1.f, 0.f, 0.f});
        cx.add(lf2, {tex.leaf, 1.f, {1,1,1}, 0.15f, 20.f, 1.f, 0.f, 0.f});
        // leafy tufts inside the east planters
        auto& tf = cx.mb();
        tf.setColor({1, 1, 1});
        for (auto& p : {Vec2(36, 26), Vec2(62, 4), Vec2(78, 20)}) {
            for (int b = 0; b < 4; b++) {
                float ang = randf(sd) * 6.28f, rr = 0.2f + randf(sd) * 0.5f;
                tf.sphere({p.x + std::cos(ang) * rr, 0.9f + randf(sd) * 0.5f, p.y + std::sin(ang) * rr},
                          0.45f + randf(sd) * 0.3f, 10, 7);
            }
        }
        cx.add(tf, {tex.leaf, 1.f, {1,1,1}, 0.15f, 20.f, 1.f, 0.f, 0.f});
    }
    // funbox banks + perimeter transition lines
    {
        auto& m = cx.mb();
        m.setColor({1, 1, 1});
        m.bank({-6, 0, 14}, {1, 0, 0}, 4, 2, 0.9f);
        m.bank({2, 0, 14}, {-1, 0, 0}, 4, 2, 0.9f);
        m.bank({-26, 0, -12}, {1, 0, 0}, 4, 4, 0.8f);   // kicker
        m.bank({-54, 0, 4}, {-1, 0, 0}, 16, 4, 0.7f);   // loading-dock access bank
        m.quarterPipe({7.5f, 0, -42}, {0, 0, -1}, 55, 2.8f, 18);  // north wall line
        m.quarterPipe({-46, 0, 55}, {0, 0, 1}, 40, 2.4f, 16);     // waterfront line
        cx.add(m, {tex.concrete, 0.5f, {1,1,1}, 0.2f, 30.f, 1.f, 0.f, 0.f});
    }
    // picnic table — Blender asset when present
    std::map<std::string, Mesh> picParts;
    bool hasPicnic = loadObjParts("assets/picnic.obj", picParts) ||
                     loadObjParts("../assets/picnic.obj", picParts);
    static std::map<std::string, Mesh> picStore;
    if (hasPicnic) picStore = std::move(picParts);
    if (hasPicnic) {
        for (auto& kv : picStore) {
            Material mm = kv.first.rfind("wood", 0) == 0
                ? Material{tex.wood, 0.6f, {1,1,1}, 0.25f, 40.f, 1.f, 0.f, 0.f}
                : Material{tex.metal, 0.4f, {0.7f,0.72f,0.75f}, 0.5f, 90.f, 1.f, 0.4f, 0.f};
            items.push_back({&kv.second, Mat4(), mm, true});
        }
    }
    // picnic table (wooden top + seats, metal legs)
    if (!hasPicnic) {
        auto& m = cx.mb();
        m.setColor({1, 1, 1});
        m.box({8, 0.72f, -22}, {0.85f, 0.035f, 0.65f});
        m.box({8, 0.42f, -23.05f}, {0.85f, 0.03f, 0.14f});
        m.box({8, 0.42f, -20.95f}, {0.85f, 0.03f, 0.14f});
        cx.add(m, {tex.wood, 0.6f, {1,1,1}, 0.25f, 40.f, 1.f, 0.f, 0.f});
        auto& lg = cx.mb();
        lg.setColor({1, 1, 1});
        for (float sx : {-1.f, 1.f}) {
            lg.cylinder({8 + 0.55f * sx, 0, -22.45f}, {8 + 0.75f * sx, 0.7f, -21.7f}, 0.035f, 8);
            lg.cylinder({8 + 0.55f * sx, 0, -21.55f}, {8 + 0.75f * sx, 0.7f, -22.3f}, 0.035f, 8);
        }
        lg.cylinder({7.3f, 0.5f, -22}, {8.7f, 0.5f, -22}, 0.03f, 8);        // brace
        cx.add(lg, {tex.metal, 0.4f, {0.7f,0.72f,0.75f}, 0.5f, 90.f, 1.f, 0.4f, 0.f});
    }
    // Blender mini ramp asset replaces the procedural shell when present
    std::map<std::string, Mesh> miniParts;
    bool hasMini = loadObjParts("assets/miniramp.obj", miniParts) ||
                   loadObjParts("../assets/miniramp.obj", miniParts);
    static std::map<std::string, Mesh> miniStore;
    if (hasMini) miniStore = std::move(miniParts);
    // mini ramp (plywood transitions + decks + coping)
    if (!hasMini) {
        auto& m = cx.mb();
        m.setColor({1, 1, 1});
        m.quarterPipe({44.5f, 0, -34}, {-1, 0, 0}, 8, 2.5f, 12);  // west pipe
        m.quarterPipe({49.5f, 0, -34}, {1, 0, 0}, 8, 2.5f, 12);   // east pipe
        m.box({40.5f, 1.25f, -34}, {1.5f, 1.25f, 4});             // west deck
        m.box({53.5f, 1.25f, -34}, {1.5f, 1.25f, 4});             // east deck
        m.box({47, 0.06f, -34}, {2.6f, 0.06f, 4});                // flat bottom
        cx.add(m, {tex.wood, 0.8f, {1,1,1}, 0.22f, 30.f, 1.f, 0.f, 0.f});
        auto& cp = cx.mb();
        cp.setColor({1, 1, 1});
        cp.cylinder({42, 2.52f, -38}, {42, 2.52f, -30}, 0.045f, 10);
        cp.cylinder({52, 2.52f, -38}, {52, 2.52f, -30}, 0.045f, 10);
        cx.add(cp, {tex.metal, 1.f, {0.9f,0.92f,0.95f}, 0.9f, 90.f, 1.f, 0.8f, 0.f});
    }
    if (hasMini) {
        for (auto& kv : miniStore) {
            Material mm = kv.first.rfind("wood", 0) == 0
                ? Material{tex.wood, 0.8f, {1,1,1}, 0.22f, 30.f, 1.f, 0.f, 0.f}
                : Material{tex.metal, 1.f, {0.9f,0.92f,0.95f}, 0.9f, 90.f, 1.f, 0.8f, 0.f};
            items.push_back({&kv.second, Mat4(), mm, true});
        }
    }
    // Blender mega ramp asset replaces the procedural shells when present
    std::map<std::string, Mesh> megaParts;
    bool hasMega = loadObjParts("assets/megaramp.obj", megaParts) ||
                   loadObjParts("../assets/megaramp.obj", megaParts);
    static std::map<std::string, Mesh> megaStore;
    if (hasMega) megaStore = std::move(megaParts);

    // mega ramp (wooden surfaces)
    if (!hasMega) {
        auto& m = cx.mb();
        m.setColor({1, 1, 1});
        m.box({53, 4, zc}, {3, 4, mw / 2});                    // tower
        m.quarterPipe({64, 0, zc}, {-1, 0, 0}, mw, 8, 18);     // roll-in
        m.quarterPipe({69, 0, zc}, {1, 0, 0}, mw, 5.5f, 10, true, 0.81f); // kicker
        m.bank({91, 0, zc}, {-1, 0, 0}, mw, 14, 3.0f);         // landing
        m.quarterPipe({91, 0, zc}, {1, 0, 0}, mw, 7, 18);      // big quarter
        m.box({102, 3.5f, zc}, {4, 3.5f, mw / 2});             // deck
        cx.add(m, {tex.wood, 0.5f, {1,1,1}, 0.25f, 32.f, 1.f, 0.f, 0.f});
        // safety railings
        auto& r = cx.mb();
        r.setColor({1, 1, 1});
        r.cylinder({50, 9.0f, MEGA_Z0}, {50, 9.0f, MEGA_Z1}, 0.05f, 8);
        r.cylinder({50, 8, MEGA_Z0}, {50, 9.0f, MEGA_Z0}, 0.04f, 8);
        r.cylinder({50, 8, MEGA_Z1}, {50, 9.0f, MEGA_Z1}, 0.04f, 8);
        r.cylinder({105.8f, 7, MEGA_Z0}, {105.8f, 8.2f, MEGA_Z0}, 0.04f, 8);
        r.cylinder({105.8f, 7, MEGA_Z1}, {105.8f, 8.2f, MEGA_Z1}, 0.04f, 8);
        r.cylinder({105.8f, 8.2f, MEGA_Z0}, {105.8f, 8.2f, MEGA_Z1}, 0.05f, 8);
        cx.add(r, {tex.metal, 1.f, {0.9f,0.9f,0.92f}, 0.9f, 90.f, 1.f, 0.8f, 0.f});
    }
    // mega ramp scaffolding: vertical posts + cross beams under the wooden
    // surfaces — real mega ramps read as massive timber structures, not
    // floating shells
    {
        auto& sc = cx.mb();
        sc.setColor({1, 1, 1});
        auto posts = [&](float x0, float x1, float step, float) {
            for (float x = x0; x <= x1 + 0.01f; x += step) {
                for (float z : {MEGA_Z0 + 0.8f, MEGA_Z1 - 0.8f}) {
                    // height follows the ramp surface so posts never poke through
                    float top = supportHeight(x, z, 100.f) - 0.06f;
                    if (top > 0.4f) sc.cylinder({x, 0, z}, {x, top, z}, 0.09f, 8);
                }
            }
        };
        posts(57, 63, 3, 5.0f);     // under the roll-in
        posts(69.5f, 72.5f, 3, 1.6f); // under the kicker
        posts(79, 90, 3.5f, 2.6f);  // under the landing
        posts(92, 97, 2.5f, 5.0f);  // under the big quarter
        // (posts sit at the outer edges only — see z loop below)
        cx.add(sc, {tex.wood, 1.5f, {0.55f, 0.42f, 0.3f}, 0.1f, 16.f, 1.f, 0.f, 0.f});
    if (hasMega) {
        for (auto& kv : megaStore) {
            Material mm = kv.first.rfind("wood", 0) == 0
                ? Material{tex.wood, 0.5f, {1,1,1}, 0.25f, 32.f, 1.f, 0.f, 0.f}
                : Material{tex.metal, 1.f, {0.9f,0.9f,0.92f}, 0.9f, 90.f, 1.f, 0.8f, 0.f};
            items.push_back({&kv.second, Mat4(), mm, true});
        }
    }
    }
    // ---- outer districts: rideable city fabric instead of empty boundary ----
    {
        auto sheet = [](MeshBuilder& m, float x0, float z0, float x1, float z1, float y, float sc) {
            unsigned a = m.vert({x0, y, z0}, {0, 1, 0}, x0 * sc, z0 * sc);
            unsigned b = m.vert({x1, y, z0}, {0, 1, 0}, x1 * sc, z0 * sc);
            unsigned c = m.vert({x1, y, z1}, {0, 1, 0}, x1 * sc, z1 * sc);
            unsigned d = m.vert({x0, y, z1}, {0, 1, 0}, x0 * sc, z1 * sc);
            m.tri(a, c, b); m.tri(a, d, c);
        };
        // Asphalt roads/yards overlay the continuous concrete terrain. They are
        // flat visual sheets; the physics ground is already the enlarged terrain.
        auto& asphalt = cx.mb();
        asphalt.setColor({0.72f, 0.76f, 0.82f});
        sheet(asphalt, -128, -36, -74, 44, 0.022f, 0.07f);   // industrial yard
        sheet(asphalt, -64, -106, 70, -48, 0.021f, 0.07f);   // north schoolyard
        sheet(asphalt, 106, -8, 168, 8, 0.024f, 0.07f);      // east through-street
        sheet(asphalt, 142, 8, 168, 48, 0.022f, 0.07f);      // downtown side lot
        cx.add(asphalt, {tex.asphalt, 1.15f, {0.55f,0.58f,0.64f}, 0.14f, 20.f, 1.f, 0.f, 0.f}, false);

        // Transition surfaces matching the analytic height fields exactly enough
        // that what the player sees is what the wheels ride on.
        auto& tr = cx.mb();
        tr.setColor({1, 1, 1});
        tr.quarterPipe({-122, 0, 0}, {-1, 0, 0}, 40, 4.0f, 16);
        tr.bank({-124, 0, 37}, {1, 0, 0}, 14, 14, 1.0f);
        tr.quarterPipe({5, 0, -102}, {0, 0, -1}, 130, 4.0f, 18);
        tr.bank({8, 0, -72}, {0, 0, -1}, 56, 20, 1.2f);
        tr.quarterPipe({162, 0, 16}, {1, 0, 0}, 52, 5.0f, 16);
        tr.bank({120, 0, 26}, {1, 0, 0}, 16, 18, 1.4f);
        cx.add(tr, {tex.concreteBowl, 1.25f, {0.92f,0.92f,0.90f}, 0.19f, 26.f, 1.f, 0.f, 0.f});

        // Concrete platforms, ledges and stair masses in the new districts.
        auto& conc = cx.mb();
        conc.setColor({1, 1, 1});
        auto solidBox = [&](float x0, float z0, float x1, float z1, float h) {
            conc.box({(x0+x1)/2, h/2, (z0+z1)/2}, {(x1-x0)/2, h/2, (z1-z0)/2});
        };
        solidBox(-118, 30, -104, 31.6f, 0.55f);
        solidBox(-96, -24, -82, -22.4f, 0.5f);
        solidBox(-126, 32, -110, 44, 1.0f);
        solidBox(-20, -106, 36, -92, 1.2f);
        for (int i = 0; i < 5; i++) {
            float zA = -92 + i * 3.6f, h = 1.2f - (i + 1) * 0.24f;
            solidBox(40, zA, 52, zA + 3.6f, h);
        }
        solidBox(-8, -82, 8, -80.4f, 0.5f);
        solidBox(18, -64, 30, -62.4f, 0.45f);
        solidBox(118, -4, 132, -2.4f, 0.5f);
        solidBox(138, -4, 152, -2.4f, 0.5f);
        solidBox(122, 38, 134, 39.6f, 0.55f);
        solidBox(146, 16, 158, 17.6f, 0.55f);
        cx.add(conc, {tex.concrete, 0.8f, {0.86f,0.85f,0.82f}, 0.16f, 22.f, 1.f, 0.f, 0.f});

        // Shipping containers and industrial massing: large colorful obstacles
        // that make the west yard feel like a working harbor district.
        auto& cont = cx.mb();
        cont.setColor({1, 1, 1});
        cont.box({-110.5f, 1.175f, 15}, {1.5f, 1.175f, 5});
        cont.box({-110.5f, 3.55f, 15}, {1.5f, 1.175f, 5});
        for (float x : {-111.8f, -109.2f})
            for (float z : {10.3f, 19.7f}) cont.box({x, 1.2f, z}, {0.12f, 1.2f, 0.16f});
        cx.add(cont, {tex.metal, 0.7f, {0.55f,0.12f,0.07f}, 0.38f, 42.f, 1.f, 0.2f, 0.f});

        // Rails in the new areas, matching the grind edges.
        auto& rm = cx.mb();
        rm.setColor({1, 1, 1});
        auto flatbar = [&](float x0, float z0, float x1, float z1) {
            rm.cylinder({x0, 0.55f, z0}, {x1, 0.55f, z1}, 0.04f, 12);
            rm.cylinder({x0, 0, z0}, {x0, 0.55f, z0}, 0.03f, 8);
            rm.cylinder({x1, 0, z1}, {x1, 0.55f, z1}, 0.03f, 8);
        };
        flatbar(-104, 12, -96, 12);
        flatbar(12, -76, 22, -76);
        flatbar(136, 8, 146, 8);
        rm.cylinder({40, 1.45f, -92}, {40, 0.25f, -74}, 0.04f, 12);
        rm.cylinder({52, 1.45f, -92}, {52, 0.25f, -74}, 0.04f, 12);
        for (float z : {-90.f, -82.f, -76.f}) {
            rm.cylinder({40, 0, z}, {40, 1.1f, z}, 0.03f, 8);
            rm.cylinder({52, 0, z}, {52, 1.1f, z}, 0.03f, 8);
        }
        cx.add(rm, {tex.metal, 1.f, {0.42f,0.46f,0.50f}, 0.75f, 85.f, 1.f, 0.6f, 0.f});

        // Painted flat detail: road centerlines, crosswalks, schoolyard court
        // markings and industrial safety stripes. These cost almost nothing but
        // make the added areas read as distinct city districts at speed.
        auto& paint = cx.mb();
        paint.setColor({1, 1, 1});
        auto stripe = [&](float x0, float z0, float x1, float z1) {
            sheet(paint, x0, z0, x1, z1, 0.060f, 0.5f);
        };
        for (float x = 108; x < 166; x += 8) stripe(x, -0.12f, x + 4, 0.12f);
        for (int i = 0; i < 7; i++) stripe(104.5f, -7 + i * 2.0f, 107.0f, -6.1f + i * 2.0f);
        stripe(-126, 21, -76, 21.45f);
        stripe(-126, 22.2f, -76, 22.65f);
        stripe(-18, -76, 34, -75.55f);
        stripe(-18, -58, 34, -57.55f);
        stripe(-18, -76, -17.55f, -58);
        stripe(34, -76, 34.45f, -58);
        stripe(7.8f, -76, 8.25f, -58);
        cx.add(paint, {0, 1.f, {1.15f,1.12f,0.82f}, 0.03f, 8.f, 1.f, 0.f, 0.f}, false);

        // School facade beyond the north perimeter and small pieces of street
        // furniture in the extension. Large background masses sit outside the
        // collision boundary, while flat/low furniture is placed out of lines.
        auto& school = cx.mb();
        school.setColor({1, 1, 1});
        school.box({8, 4.2f, -115}, {46, 4.2f, 4});
        for (float x = -28; x <= 44; x += 9) school.box({x, 2.2f, -110.8f}, {2.6f, 1.1f, 0.10f});
        school.box({8, 7.7f, -115}, {47, 0.35f, 4.3f});
        cx.add(school, {tex.brick, 0.9f, {0.92f,0.72f,0.55f}, 0.09f, 16.f, 1.f, 0.f, 0.f}, false);
    }
    // backdrop: distant city blocks + ocean
    {
        // backdrop towers in three material groups for skyline variety
        unsigned sd = 42;
        MeshBuilder groups[3];
        for (int i = 0; i < 3; i++) groups[i].setColor({1, 1, 1});
        auto addTower = [&](float bx, float bz, float bh, float bs, int grp) {
            // stepped silhouette: base slab, setback mid, slim crown + rooftop cap —
            // real skylines read as stacked masses, not single cuboids
            float h1 = bh * 0.45f, h2 = bh * 0.8f;
            float s1 = bs, s2 = bs * 0.82f, s3 = bs * 0.62f;
            groups[grp].box({bx, h1 / 2, bz}, {s1 / 2, h1 / 2, s1 / 2});
            groups[grp].box({bx, h1 + (h2 - h1) / 2, bz}, {s2 / 2, (h2 - h1) / 2, s2 / 2});
            groups[grp].box({bx, h2 + (bh - h2) / 2, bz}, {s3 / 2, (bh - h2) / 2, s3 / 2});
            groups[grp].box({bx, bh + 0.35f, bz}, {s3 * 0.3f, 0.35f, s3 * 0.3f});  // penthouse cap
        };
        for (int i = 0; i < 14; i++) {
            float bx = -110 + randf(sd) * 260, bz = -150 - randf(sd) * 55;
            float bh = 12 + randf(sd) * 30, bs = 8 + randf(sd) * 10;
            addTower(bx, bz, bh, bs, i % 3);
        }
        // southern skyline belongs across the harbor: keep it distant so the
        // beach, pier and open water remain visible instead of plugging the horizon
        for (int i = 0; i < 8; i++) {
            float bx = -110 + randf(sd) * 220, bz = 235 + randf(sd) * 55;
            float bh = 8 + randf(sd) * 20, bs = 8 + randf(sd) * 10;
            addTower(bx, bz, bh, bs, (i + 1) % 3);
        }
        // east + west flanks: close the ring so no horizon direction is empty
        for (int i = 0; i < 8; i++) {
            float bz = -60 + randf(sd) * 120;
            float bh = 11 + randf(sd) * 24, bs = 9 + randf(sd) * 9;
            addTower(-195 - randf(sd) * 45, bz, bh, bs, i % 3);
            addTower(195 + randf(sd) * 45, bz, bh * (0.8f + randf(sd) * 0.5f), bs, (i + 2) % 3);
        }
        cx.add(groups[0], {tex.building, 0.10f, {0.75f,0.82f,0.95f}, 0.15f, 24.f, 1.f, 0.25f, 0.f}, false); // glass towers
        cx.add(groups[1], {tex.building, 0.085f, {1.0f,0.92f,0.80f}, 0.08f, 16.f, 1.f, 0.f, 0.f}, false);   // warm concrete
        cx.add(groups[2], {tex.building, 0.12f, {0.72f,0.74f,0.80f}, 0.05f, 8.f, 1.f, 0.f, 0.f}, false);   // plain massing
        auto& oc = cx.mb();
        oc.setColor({0.15f, 0.4f, 0.62f});
        oc.quad({-200, -0.5f, 96}, {200, -0.5f, 96}, {200, -0.5f, 300}, {-200, -0.5f, 300}, {0, 1, 0}, 10, 10);
        cx.add(oc, {tex.water, 14.f, {1.15f,1.25f,1.45f}, 0.85f, 120.f, 1.f, 0.6f, 0.f}, false);
        // Built edges instead of blank boundary walls: a parking-garage north edge,
        // brick warehouse west edge, downtown storefronts east, and an open harbor
        // railing south. Collision walls stay invisible; the visible boundary is architecture.
        {
            // north parking garage: concrete frame with deep dark deck openings
            auto& pg = cx.mb();
            pg.setColor({1, 1, 1});
            for (float x = -126; x <= 166; x += 12)
                pg.box({x, 4.1f, -112}, {0.55f, 4.1f, 3.2f});
            for (float y : {0.25f, 3.05f, 5.85f, 8.35f})
                pg.box({20, y, -112}, {150, 0.22f, 3.2f});
            pg.box({20, 8.85f, -112}, {150, 0.45f, 3.2f});       // parapet
            cx.add(pg, {tex.concrete, 0.7f, {0.78f,0.77f,0.74f}, 0.14f, 22.f, 1.f, 0.f, 0.f}, false);
            auto& openings = cx.mb();
            openings.setColor({1, 1, 1});
            for (float y : {1.55f, 4.35f, 7.15f})
                for (float x = -120; x <= 160; x += 12)
                    openings.box({x, y, -108.73f}, {4.8f, 1.08f, 0.08f});
            cx.add(openings, {0, 1.f, {0.025f,0.035f,0.045f}, 0.02f, 8.f, 0.65f, 0.f, 0.f}, false);
            // stair/elevator towers break the long garage slab
            auto& stairwell = cx.mb();
            stairwell.setColor({1, 1, 1});
            stairwell.box({-52, 5.3f, -113.5f}, {5, 5.3f, 4});
            stairwell.box({82, 5.8f, -113.5f}, {6, 5.8f, 4});
            cx.add(stairwell, {tex.building, 1.0f, {0.62f,0.66f,0.72f}, 0.10f, 18.f, 1.f, 0.1f, 0.f}, false);
        }
        {
            // west brick warehouse: pilasters, roll-up doors, high windows, metal awnings
            auto& wh = cx.mb();
            wh.setColor({1, 1, 1});
            wh.box({-131.8f, 4.0f, -8}, {2.2f, 4.0f, 82});
            for (float z = -82; z <= 66; z += 12.5f)
                wh.box({-129.65f, 4.15f, z}, {0.34f, 4.15f, 0.55f});
            wh.box({-131.8f, 8.25f, -8}, {2.35f, 0.32f, 82.5f});  // parapet cap
            cx.add(wh, {tex.brick, 1.1f, {1,1,1}, 0.08f, 14.f, 1.f, 0.f, 0.f}, false);
            auto& doors = cx.mb();
            doors.setColor({1, 1, 1});
            for (float z : {-34.f, -8.f, 18.f, 44.f}) {
                doors.box({-129.48f, 1.55f, z}, {0.09f, 1.55f, 2.35f});
                doors.box({-129.38f, 3.25f, z}, {0.35f, 0.12f, 2.65f});      // awning lip
                doors.box({-129.47f, 5.9f, z}, {0.08f, 0.65f, 1.8f});        // high window
            }
            cx.add(doors, {tex.metal, 0.9f, {0.20f,0.23f,0.26f}, 0.42f, 55.f, 1.f, 0.35f, 0.f}, false);
        }
        {
            // east downtown storefront massing behind the street/mega-ramp corridor
            auto& shops = cx.mb();
            shops.setColor({1, 1, 1});
            for (int i = 0; i < 5; i++) {
                float z = -36 + i * 22;
                float h = 5.5f + (i % 3) * 1.8f;
                shops.box({174, h / 2, z}, {4.5f, h / 2, 8.5f});
                shops.box({169.35f, 2.1f, z}, {0.20f, 1.3f, 6.6f});          // glass shopfront band
                shops.box({169.0f, 3.15f, z}, {0.65f, 0.16f, 7.2f});         // awning
            }
            cx.add(shops, {tex.building, 0.9f, {0.72f,0.68f,0.60f}, 0.13f, 20.f, 1.f, 0.1f, 0.f}, false);
        }
        {
            // south promenade, sand and pier: opening the wall reveals the harbor instead
            // of ending the world at a concrete stripe.
            auto& prom = cx.mb();
            prom.setColor({1, 1, 1});
            auto strip = [&](float x0, float z0, float x1, float z1, float y) {
                unsigned a = prom.vert({x0, y, z0}, {0, 1, 0}, x0 * 0.25f, z0 * 0.25f);
                unsigned b = prom.vert({x1, y, z0}, {0, 1, 0}, x1 * 0.25f, z0 * 0.25f);
                unsigned c = prom.vert({x1, y, z1}, {0, 1, 0}, x1 * 0.25f, z1 * 0.25f);
                unsigned d = prom.vert({x0, y, z1}, {0, 1, 0}, x0 * 0.25f, z1 * 0.25f);
                prom.tri(a, c, b); prom.tri(a, d, c);
            };
            strip(-130, 64, 170, 78, 0.0f);       // pale concrete promenade
            cx.add(prom, {tex.concrete, 1.2f, {0.82f,0.80f,0.74f}, 0.12f, 18.f, 1.f, 0.f, 0.f}, false);
            auto& sand = cx.mb();
            sand.setColor({1, 1, 1});
            unsigned sa = sand.vert({-74, -0.04f, 78}, {0, 1, 0}, -74 * 0.25f, 78 * 0.25f);
            unsigned sb = sand.vert({106, -0.04f, 78}, {0, 1, 0}, 106 * 0.25f, 78 * 0.25f);
            unsigned sc = sand.vert({106, -0.04f, 98}, {0, 1, 0}, 106 * 0.25f, 98 * 0.25f);
            unsigned sdq = sand.vert({-74, -0.04f, 98}, {0, 1, 0}, -74 * 0.25f, 98 * 0.25f);
            sand.tri(sa, sc, sb); sand.tri(sa, sdq, sc);
            cx.add(sand, {tex.concrete, 1.5f, {1.16f,1.00f,0.70f}, 0.08f, 14.f, 1.f, 0.f, 0.f}, false);

            auto& boards = cx.mb();
            boards.setColor({1, 1, 1});
            for (float x = -74; x < 48; x += 2.f)
                for (float z = 58.2f; z < 63.2f; z += 1.0f) {
                    unsigned a = boards.vert({x, 0.028f, z}, {0, 1, 0}, x * 0.6f, z * 1.4f);
                    unsigned b = boards.vert({x + 2, 0.028f, z}, {0, 1, 0}, (x + 2) * 0.6f, z * 1.4f);
                    unsigned c = boards.vert({x + 2, 0.028f, z + 1}, {0, 1, 0}, (x + 2) * 0.6f, (z + 1) * 1.4f);
                    unsigned d = boards.vert({x, 0.028f, z + 1}, {0, 1, 0}, x * 0.6f, (z + 1) * 1.4f);
                    boards.tri(a, c, b); boards.tri(a, d, c);
                }
            // pier running out toward the water
            boards.box({-12, 0.10f, 93}, {3.4f, 0.12f, 25});
            cx.add(boards, {tex.wood, 0.9f, {0.82f,0.68f,0.50f}, 0.16f, 26.f, 1.f, 0.f, 0.f}, false);

            auto& railm = cx.mb();
            railm.setColor({1, 1, 1});
            railm.cylinder({-128, 0.55f, 77.2f}, {168, 0.55f, 77.2f}, 0.035f, 8);
            railm.cylinder({-128, 1.02f, 77.2f}, {168, 1.02f, 77.2f}, 0.045f, 10);
            for (float x = -128; x <= 168; x += 4)
                railm.cylinder({x, 0, 77.2f}, {x, 1.05f, 77.2f}, 0.035f, 8);
            // pier posts + railings
            for (float z = 70; z <= 116; z += 7.5f) {
                railm.cylinder({-15.2f, -0.8f, z}, {-15.2f, 0.2f, z}, 0.09f, 8);
                railm.cylinder({-8.8f, -0.8f, z}, {-8.8f, 0.2f, z}, 0.09f, 8);
            }
            railm.cylinder({-15.2f, 0.85f, 68}, {-15.2f, 0.85f, 118}, 0.04f, 8);
            railm.cylinder({-8.8f, 0.85f, 68}, {-8.8f, 0.85f, 118}, 0.04f, 8);
            cx.add(railm, {tex.metal, 1.f, {0.20f,0.24f,0.27f}, 0.55f, 70.f, 1.f, 0.45f, 0.f}, false);
        }
    }
    // lamp posts: vertical rhythm against the sky, classic plaza furniture
    {
        auto& lp = cx.mb();
        lp.setColor({1, 1, 1});
        auto lamp = [&](float x, float z) {
            lp.cylinder({x, 0, z}, {x, 5.6f, z}, 0.07f, 10);                  // pole
            lp.cylinder({x, 5.6f, z}, {x + 0.9f, 5.9f, z}, 0.045f, 8);       // arm
            lp.box({x + 1.0f, 5.85f, z}, {0.28f, 0.08f, 0.14f});             // head
        };
        lamp(-20, -14); lamp(-20, 18); lamp(6, -18); lamp(6, 20);
        lamp(28, -14); lamp(28, 18); lamp(-44, 0); lamp(48, 24);
        lamp(-102, -24); lamp(-88, 34); lamp(-34, -78); lamp(24, -58);
        lamp(118, 12); lamp(152, -12); lamp(142, 36);
        cx.add(lp, {tex.metal, 1.f, {0.28f, 0.30f, 0.33f}, 0.7f, 70.f, 1.f, 0.5f, 0.f});
    }
    // grass verges beyond the boundary walls: green contrast that frames the concrete
    {
        auto& g = cx.mb();
        g.setColor({1, 1, 1});
        // north verge (beyond z=-48 wall) and south verge (beyond z=64 wall)
        for (auto& seg : {Vec2(-48.5f - 7.f, 0), Vec2(64.5f, 1)}) (void)seg;
        auto strip = [&](float x0, float z0, float x1, float z1) {
            float y = 0.02f;
            unsigned a = g.vert({x0, y, z0}, {0, 1, 0}, x0 * 0.8f, z0 * 0.8f);
            unsigned b = g.vert({x1, y, z0}, {0, 1, 0}, x1 * 0.8f, z0 * 0.8f);
            unsigned cc = g.vert({x1, y, z1}, {0, 1, 0}, x1 * 0.8f, z1 * 0.8f);
            unsigned d = g.vert({x0, y, z1}, {0, 1, 0}, x0 * 0.8f, z1 * 0.8f);
            g.tri(a, cc, b); g.tri(a, d, cc);
        };
        strip(-74, -58, 106, -55.5f);   // narrow green fringe behind the garage
        strip(106, -48, 116, 64);       // east verge outside the downtown street
        strip(-84, -48, -78.4f, 64);    // narrow fringe behind the warehouse
        cx.add(g, {tex.leaf, 1.f, {0.75f, 0.95f, 0.55f}, 0.05f, 8.f, 1.f, 0.f, 0.f}, false);
    }
    // trash cans near the benches: dark ribbed cylinders, skate-plaza furniture
    {
        auto& tc = cx.mb();
        tc.setColor({1, 1, 1});
        for (auto& p : {Vec2(-18.5f, 20.5f), Vec2(9.8f, 29.2f), Vec2(-7, -8)}) {
            tc.cylinder({p.x, 0, p.y}, {p.x, 0.78f, p.y}, 0.30f, 14);
            tc.cylinder({p.x, 0.78f, p.y}, {p.x, 0.82f, p.y}, 0.34f, 14);   // rim
        }
        cx.add(tc, {tex.metal, 1.f, {0.16f, 0.20f, 0.18f}, 0.4f, 40.f, 1.f, 0.3f, 0.f});
    }
    // sponsor-style banners on the lamp posts: color rectangles at height
    {
        auto& bn = cx.mb();
        auto banner = [&](float x, float z, const Vec3& col) {
            bn.setColor(col);
            bn.box({x, 3.6f, z}, {0.02f, 0.9f, 0.5f});
        };
        banner(-20, -14, {0.85f, 0.15f, 0.2f}); banner(-20, 18, {0.1f, 0.45f, 0.85f});
        banner(6, -18, {0.95f, 0.75f, 0.1f});   banner(6, 20, {0.15f, 0.7f, 0.3f});
        banner(28, -14, {0.85f, 0.15f, 0.2f});  banner(28, 18, {0.1f, 0.45f, 0.85f});
        banner(-44, 0, {0.95f, 0.75f, 0.1f});   banner(48, 24, {0.15f, 0.7f, 0.3f});
        bn.setColor({1, 1, 1});
        cx.add(bn, {0, 1.f, {1,1,1}, 0.1f, 12.f, 1.f, 0.f, 0.f});
    }
    // weathered plaza compass rings: a subtle ground graphic rather than a bright target
    {
        auto& md = cx.mb();
        // flat ring strips at one height, non-overlapping radii — no z-fight
        auto ring = [&](float r0, float r1, const Vec3& col) {
            md.setColor(col);
            int seg = 40;
            for (int i = 0; i < seg; i++) {
                float a0 = i / (float)seg * 6.2831853f, a1 = (i + 1) / (float)seg * 6.2831853f;
                Vec3 p0{-6 + std::cos(a0) * r0, 0.03f, 4 + std::sin(a0) * r0};
                Vec3 p1{-6 + std::cos(a1) * r0, 0.03f, 4 + std::sin(a1) * r0};
                Vec3 p2{-6 + std::cos(a1) * r1, 0.03f, 4 + std::sin(a1) * r1};
                Vec3 p3{-6 + std::cos(a0) * r1, 0.03f, 4 + std::sin(a0) * r1};
                md.quad(p0, p1, p2, p3, {0, 1, 0}, 1.f, 1.f);
            }
        };
        ring(3.05f, 3.25f, {0.24f, 0.37f, 0.46f});
        ring(1.55f, 1.68f, {0.62f, 0.61f, 0.56f});
        ring(0.32f, 0.44f, {0.48f, 0.30f, 0.22f});
        cx.add(md, {0, 1.f, {1,1,1}, 0.05f, 8.f, 1.f, 0.f, 0.f}, false);
    }
    // painted lane stripes: bold color bands crossing the plaza like skate-park art
    {
        auto& ps = cx.mb();
        auto band = [&](float x0, float z0, float x1, float z1, float wdt, const Vec3& col) {
            ps.setColor(col);
            float dx = x1 - x0, dz = z1 - z0, L = std::sqrt(dx * dx + dz * dz);
            float nx = -dz / L * wdt / 2, nz = dx / L * wdt / 2;
            Vec3 p0{x0 + nx, 0.025f, z0 + nz}, p1{x0 - nx, 0.025f, z0 - nz};
            Vec3 p2{x1 - nx, 0.025f, z1 - nz}, p3{x1 + nx, 0.025f, z1 + nz};
            ps.quad(p0, p1, p2, p3, {0, 1, 0}, 1.f, 1.f);
        };
        band(-30, -6, -8, -18, 1.1f, {0.58f, 0.42f, 0.16f});  // worn ochre diagonal
        band(-30, -4, -8, -16, 0.32f, {0.72f, 0.72f, 0.69f}); // thin white companion
        band(20, 12, 44, 30, 1.2f, {0.18f, 0.34f, 0.43f});    // faded blue east lane
        band(20, 14, 44, 32, 0.32f, {0.72f, 0.72f, 0.69f});
        // downtown road markings: dashed centerline + crosswalk bars at the plaza entrance
        for (float x = 58; x < 99; x += 7)
            band(x, 0, x + 3.2f, 0, 0.16f, {0.78f, 0.78f, 0.72f});
        for (float z = -8; z <= 8; z += 2.4f)
            band(57.2f, z, 59.4f, z, 0.72f, {0.80f, 0.80f, 0.75f});
        cx.add(ps, {0, 1.f, {1,1,1}, 0.05f, 8.f, 1.f, 0.f, 0.f}, false);
    }
    // traffic cones: bright orange color pops scattered as skate obstacles
    {
        auto& cn = cx.mb();
        cn.setColor({1, 1, 1});
        auto cone = [&](float x, float z) {
            cn.box({x, 0.02f, z}, {0.14f, 0.02f, 0.14f});                    // base
            // stacked segments of decreasing radius approximate the cone taper
            cn.cylinder({x, 0.03f, z}, {x, 0.12f, z}, 0.105f, 10);
            cn.cylinder({x, 0.12f, z}, {x, 0.20f, z}, 0.075f, 10);
            cn.cylinder({x, 0.20f, z}, {x, 0.27f, z}, 0.048f, 10);
            cn.cylinder({x, 0.27f, z}, {x, 0.33f, z}, 0.026f, 10);
        };
        cone(-8, -2); cone(-4.5f, 3); cone(2, -6); cone(9, 8);
        cone(20, -3); cone(-18, -7); cone(33, 6); cone(-30, 14);
        cx.add(cn, {0, 1.f, {0.95f, 0.35f, 0.08f}, 0.25f, 30.f, 1.f, 0.f, 0.f});
    }
    // graffiti decals: spray-painted tags layered on the big flat concrete/
    // wood walls — the Port Carverton vibe lives on these
    {
        auto& gq = cx.mb();
        gq.setColor({1, 1, 1});
        // quad centered at ct, spanning w x h, in the plane perpendicular to n
        auto decal = [&](const Vec3& ct, float wdt, float hgt, const Vec3& n) {
            // u must run along the viewer's right (-n x up) or every tag reads mirrored
            Vec3 t = (std::abs(n.y) < 0.9f ? Vec3(0,1,0).cross(n) : Vec3(1,0,0).cross(n)).normalized();
            Vec3 b = n.cross(t).normalized();
            Vec3 p0 = ct - t * (wdt/2) - b * (hgt/2), p1 = ct + t * (wdt/2) - b * (hgt/2);
            Vec3 p2 = ct + t * (wdt/2) + b * (hgt/2), p3 = ct - t * (wdt/2) + b * (hgt/2);
            // GL treats the first generated texture row as v=0 even though the
            // text painter writes row 0 as the visual top; flip v here rather
            // than vertically flipping every procedural texture in texgen.
            unsigned i0 = gq.vert(p0, n, 0, 1), i1 = gq.vert(p1, n, 1, 1);
            unsigned i2 = gq.vert(p2, n, 1, 0), i3 = gq.vert(p3, n, 0, 0);
            gq.tri(i0, i1, i2); gq.tri(i0, i2, i3);
        };
        decal({49.97f, 3.4f, 40}, 9.f, 5.f, {-1, 0, 0});      // mega tower west face
        decal({53, 3.2f, 50.03f}, 5.f, 4.5f, {0, 0, 1});      // tower south face
        decal({97.97f, 3.0f, 40}, 8.f, 4.5f, {-1, 0, 0});     // mega deck west face
        decal({-3, 1.2f, 20.93f}, 6.6f, 2.35f, {0, 0, -1});   // plaza mural wallride
        decal({-13.93f, 1.25f, 10}, 6.2f, 2.45f, {1, 0, 0});  // west mural wallride
        decal({-73.36f, 2.2f, -20}, 8.f, 3.4f, {1, 0, 0});    // warehouse brick tag
        decal({-73.36f, 2.0f, 34}, 7.f, 3.0f, {1, 0, 0});     // warehouse south tag
        decal({20, 2.3f, -48.62f}, 9.f, 3.4f, {0, 0, 1});     // parking garage throw-up
        cx.add(gq, {tex.graffiti, 1.f, {1,1,1}, 0.1f, 12.f, 1.f, 0.f, 0.f}, false);
    }
    cx.finish();
}
