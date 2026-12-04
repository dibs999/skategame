// Halvern Bay meshes. Collision data, props and spots come from
// World::buildCollision() (world_layout.cpp); this file turns them into static
// geometry. Static meshes are batched per material and per 53 m map cell so the
// draw loop can cull whole chunks with the bounding sphere stored in DrawItem.
#include "world.h"
#include "world_fields.h"
#include "geom.h"
#include <cmath>
#include <vector>
#include <deque>
#include <map>
#include <algorithm>

static std::deque<Mesh> g_meshes;   // stable addresses for DrawItems

namespace {

enum MatId {
    M_GROUND, M_CONCRETE, M_BRICK, M_PAINT, M_METAL, M_WOOD, M_BARK, M_LEAF,
    M_GLASS, M_GLASS_LIT, M_PLAIN, M_SIGN, M_GLOW, M_ASPHALT, M_GRAFFITI, M_GRASS,
    M_STICKER, M_COUNT
};

struct Ctx {
    const TexSet& tex;
    World& w;
    std::map<int, MeshBuilder> cells;    // key = material * 100 + cellX * 10 + cellZ
    Ctx(const TexSet& t, World& ww) : tex(t), w(ww) {}

    Material material(int m) const {
        switch (m) {
        case M_GROUND:   return {tex.concrete, 1.f, {1,1,1}, 0.18f, 24.f, 1.f, 0.f, 0.f, 0.f};
        case M_CONCRETE: return {tex.concrete, 0.5f, {1,1,1}, 0.2f, 30.f, 1.f, 0.f, 0.f, 0.f};
        case M_BRICK:    return {tex.brick, 1.f, {1,1,1}, 0.1f, 16.f, 1.f, 0.f, 0.f, 0.5f};
        case M_PAINT:    return {tex.curbPaint, 0.6f, {1,1,1}, 0.3f, 40.f, 1.f, 0.05f, 0.f, 0.f};
        case M_METAL:    return {tex.metal, 1.f, {0.92f,0.93f,0.96f}, 1.0f, 128.f, 1.f, 0.9f, 0.f, 0.f};
        case M_WOOD:     return {tex.wood, 0.5f, {1,1,1}, 0.25f, 32.f, 1.f, 0.f, 0.f, 0.f};
        case M_BARK:     return {tex.bark, 1.f, {1,1,1}, 0.1f, 16.f, 1.f, 0.f, 0.f, 0.f};
        case M_LEAF:     return {tex.leaf, 1.f, {1,1,1}, 0.15f, 20.f, 1.f, 0.f, 0.f, 0.f};
        case M_GLASS:    return {0, 1.f, {1,1,1}, 0.9f, 90.f, 1.f, 0.5f, 0.f, 0.f};
        case M_GLASS_LIT:return {0, 1.f, {1,1,1}, 0.4f, 40.f, 1.f, 0.f, 0.55f, 0.f};
        case M_PLAIN:    return {0, 1.f, {1,1,1}, 0.15f, 20.f, 1.f, 0.f, 0.f, 0.f};
        case M_SIGN:     return {0, 1.f, {1,1,1}, 0.2f, 20.f, 1.f, 0.f, 0.45f, 0.f};
        case M_GLOW:     return {0, 1.f, {1,1,1}, 0.f, 8.f, 1.f, 0.f, 1.4f, 0.f};
        case M_ASPHALT:  return {tex.asphalt, 1.f, {1,1,1}, 0.15f, 20.f, 1.f, 0.f, 0.f, 0.f};
        case M_GRAFFITI: return {tex.graffiti, 1.f, {1,1,1}, 0.12f, 16.f, 1.f, 0.f, 0.f, 0.4f};
        case M_GRASS:    return {tex.grass, 1.f, {1,1,1}, 0.05f, 8.f, 1.f, 0.f, 0.f, 0.f};
        case M_STICKER:  return {tex.stickers, 1.f, {1,1,1}, 0.35f, 40.f, 1.f, 0.f, 0.f, 0.f};
        }
        return {};
    }
    // decals sit 1 cm off their surface, as casters they would only add shadow acne
    bool castsShadow(int m) const {
        return m != M_GROUND && m != M_ASPHALT && m != M_GRASS && m != M_STICKER;
    }

    // Builder for material m in the map cell containing (x, z).
    MeshBuilder& get(int m, float x, float z) {
        int cx = clampi((int)std::floor((x - World::WX0) / 53.f), 0, 4);
        int cz = clampi((int)std::floor((z - World::WZ0) / 53.f), 0, 2);
        return cells[m * 100 + cx * 10 + cz];
    }
    static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

    // Upload one builder as a DrawItem with a bounding sphere.
    void add(const MeshBuilder& m, const Material& mat, bool shadow = true) {
        if (m.v.empty()) return;
        Vec3 lo(1e9f, 1e9f, 1e9f), hi(-1e9f, -1e9f, -1e9f);
        for (auto& x : m.v) {
            lo = {std::min(lo.x, x.px), std::min(lo.y, x.py), std::min(lo.z, x.pz)};
            hi = {std::max(hi.x, x.px), std::max(hi.y, x.py), std::max(hi.z, x.pz)};
        }
        g_meshes.push_back(const_cast<MeshBuilder&>(m).build());
        DrawItem d{&g_meshes.back(), Mat4(), mat, shadow};
        d.center = (lo + hi) * 0.5f;
        d.radius = (hi - lo).len() * 0.5f + 0.5f;
        w.items.push_back(d);
    }
    MeshBuilder tmp;                       // scratch builder for one-off meshes
    MeshBuilder& fresh() { tmp = MeshBuilder(); return tmp; }

    void flush() {
        for (auto& kv : cells) {
            int m = kv.first / 100;
            add(kv.second, material(m), castsShadow(m));
        }
        cells.clear();
    }
};

// Rail with posts down to groundY at both ends and the middle.
void railMesh(MeshBuilder& m, const Vec3& a, const Vec3& b, float groundY, float r = 0.04f) {
    m.setColor({1, 1, 1});
    m.cylinder(a, b, r, 12);
    Vec3 mid = (a + b) * 0.5f;
    for (const Vec3& p : {a, mid, b})
        m.cylinder({p.x, groundY, p.z}, {p.x, p.y - r, p.z}, 0.03f, 8);
}

void groundQuad(MeshBuilder& m, float x0, float z0, float x1, float z1, float y, float uvs) {
    unsigned a = m.vert({x0, y, z0}, {0, 1, 0}, x0 * uvs, z0 * uvs);
    unsigned b = m.vert({x1, y, z0}, {0, 1, 0}, x1 * uvs, z0 * uvs);
    unsigned c = m.vert({x1, y, z1}, {0, 1, 0}, x1 * uvs, z1 * uvs);
    unsigned d = m.vert({x0, y, z1}, {0, 1, 0}, x0 * uvs, z1 * uvs);
    m.tri(a, c, b); m.tri(a, d, c);
}

// Ground hole of the Floodway Ditch (whole 2 m ground cells), filled by zoneDitch.
constexpr float kDitchX0 = World::DITCH_X0, kDitchX1 = World::DITCH_X1;
constexpr float kDitchZ0 = World::DITCH_Z - 6.f, kDitchZ1 = World::DITCH_Z + 6.f;

// Pyramid hip corner: planar triangles O-P-I and O-Q-I where O is the outer corner
// (height 0), I the inner corner (height H) and P, Q the other two corners (height 0).
// Matches HeightField type 6, code bit 0 = top at x1, bit 1 = top at z1.
void hipCorner(MeshBuilder& m, float x0, float z0, float x1, float z1, float H, int code) {
    float ix = (code & 1) ? x1 : x0, iz = (code & 2) ? z1 : z0;
    float ox = (code & 1) ? x0 : x1, oz = (code & 2) ? z0 : z1;
    Vec3 O(ox, 0, oz), I(ix, H, iz), P(ix, 0, oz), Q(ox, 0, iz);
    for (const Vec3& S : {P, Q}) {
        Vec3 n = (S - O).cross(I - O).normalized();
        if (n.y < 0) n = -n;
        m.tri(m.vert(O, n, O.x * 0.5f, O.z * 0.5f), m.vert(S, n, S.x * 0.5f, S.z * 0.5f),
              m.vert(I, n, I.x * 0.5f, I.z * 0.5f));
    }
}

// Sticker decal on a vertical surface: quad of half size hw x hh centred at c, facing n
// (horizontal), lifted 1 cm off the surface. cell picks one of the 4x4 atlas stickers.
void sticker(MeshBuilder& m, Vec3 c, const Vec3& n, float hw, float hh, int cell) {
    Vec3 t = Vec3(0, 1, 0).cross(n).normalized();
    c = c + n * 0.01f;
    cell &= 15;
    const float in = 0.012f;                       // inset against mip bleeding
    float u0 = (cell % 4) * 0.25f + in, v0 = (cell / 4) * 0.25f + in;
    float u1 = u0 + 0.25f - 2 * in, v1 = v0 + 0.25f - 2 * in;
    Vec3 up(0, hh, 0), sd = t * hw;
    unsigned a = m.vert(c - sd - up, n, u0, v0), b = m.vert(c + sd - up, n, u1, v0);
    unsigned d = m.vert(c + sd + up, n, u1, v1), e = m.vert(c - sd + up, n, u0, v1);
    m.tri(a, b, d); m.tri(a, d, e);
}

// ---- zones ----

void zoneGround(Ctx& cx) {
    const float st = 2.f;
    const float holeB = World::BOWL_R + 1.6f, holeP = World::POOL_R + 1.6f;
    for (float x = World::WX0; x < World::WX1; x += st)
        for (float z = World::WZ0; z < World::WZ1; z += st) {
            float mx = x + st / 2, mz = z + st / 2;
            if (std::hypot(mx - World::BOWL_X, mz - World::BOWL_Z) < holeB) continue;
            if (std::hypot(mx - World::POOL_X, mz - World::POOL_Z) < holeP) continue;
            if (x >= kDitchX0 && x + st <= kDitchX1 && z >= kDitchZ0 && z + st <= kDitchZ1) continue;
            auto& m = cx.get(M_GROUND, mx, mz);
            m.setColor({1, 1, 1});
            groundQuad(m, x, z, x + st, z + st, 0.f, 0.22f);
        }
    // apron under the horizon so the map edge does not end in the clear colour
    auto& ap = cx.fresh();
    ap.setColor({0.62f, 0.6f, 0.58f});
    groundQuad(ap, -400, -400, 400, 76, -0.05f, 0.05f);
    cx.add(ap, cx.material(M_GROUND), false);
    // ocean beyond the sea wall
    auto& oc = cx.fresh();
    oc.setColor({0.15f, 0.4f, 0.62f});
    oc.quad({-500, -0.5f, 75.5f}, {500, -0.5f, 75.5f}, {500, -0.5f, 500}, {-500, -0.5f, 500}, {0, 1, 0}, 14, 14);
    cx.add(oc, {0, 1.f, {0.15f, 0.4f, 0.62f}, 0.5f, 60.f, 1.f, 0.3f, 0.f}, false);
}

void addBowl(Ctx& cx, float bx, float bz, float R, float D) {
    auto& m = cx.fresh();   // bowl() uses indices from 0, so it needs an empty builder
    m.setColor({1, 1, 1});
    m.bowl({bx, 0, bz}, R, D, 56, 10);
    int n = 56;
    for (int i = 0; i < n; i++) {
        float a0 = i / (float)n * 6.2831853f, a1 = (i + 1) / (float)n * 6.2831853f;
        Vec3 p00(bx + std::cos(a0) * R, -0.001f, bz + std::sin(a0) * R);
        Vec3 p01(bx + std::cos(a1) * R, -0.001f, bz + std::sin(a1) * R);
        Vec3 p10(bx + std::cos(a0) * (R + 1.8f), 0.02f, bz + std::sin(a0) * (R + 1.8f));
        Vec3 p11(bx + std::cos(a1) * (R + 1.8f), 0.02f, bz + std::sin(a1) * (R + 1.8f));
        m.quad(p00, p01, p11, p10, {0, 1, 0}, 1.f, 1.f);
    }
    cx.add(m, {cx.tex.concreteBowl, 1.6f, {1,1,1}, 0.22f, 28.f, 1.f, 0.f, 0.f, 0.f});
    auto& c = cx.get(M_METAL, bx, bz);        // coping ring
    c.setColor({1, 1, 1});
    for (int i = 0; i < 48; i++) {
        float a0 = i / 48.f * 6.2831853f, a1 = (i + 1) / 48.f * 6.2831853f;
        float r = R + 0.02f;
        c.cylinder({bx + std::cos(a0) * r, 0.055f, bz + std::sin(a0) * r},
                   {bx + std::cos(a1) * r, 0.055f, bz + std::sin(a1) * r}, 0.05f, 6);
    }
}

// downtown plaza: plateau, stairs, hubbas, handrails, ledges, funbox, barriers, gap, manual pad
void zonePlaza(Ctx& cx) {
    using W = World;
    {
        auto& m = cx.get(M_CONCRETE, 20, -10);
        m.setColor({1, 1, 1});
        m.box({(W::PLAT_X0 + W::PLAT_X1) / 2, W::PLAT_H / 2, (W::PLAT_Z0 + W::PLAT_Z1) / 2},
              {(W::PLAT_X1 - W::PLAT_X0) / 2, W::PLAT_H / 2, (W::PLAT_Z1 - W::PLAT_Z0) / 2});
        for (int i = 0; i < 5; i++) {
            float zA = W::STAIR_Z0 + i * W::STAIR_D, top = W::PLAT_H - (i + 1) * 0.25f;
            m.box({(W::STAIR_X0 + W::STAIR_X1) / 2, top / 2, zA + W::STAIR_D / 2},
                  {(W::STAIR_X1 - W::STAIR_X0) / 2, top / 2, W::STAIR_D / 2});
        }
        // funbox, ledges, benches are separate boxes below
        m.box({-2.25f, 0.225f, -3.1f}, {2.25f, 0.225f, 0.9f});     // ledge 1
        m.box({33.75f, 0.25f, 6.85f}, {2.75f, 0.25f, 0.85f});      // ledge 2
        m.box({-2, 0.45f, 14}, {2, 0.45f, 2});                     // funbox
        m.bank({-6, 0, 14}, {1, 0, 0}, 4, 2, 0.9f);
        m.bank({2, 0, 14}, {-1, 0, 0}, 4, 2, 0.9f);
        // plaza gap decks, banks and manual pad
        m.box({23, 0.5f, -33}, {7, 0.5f, 3});
        m.box({45, 0.5f, -33}, {7, 0.5f, 3});
        m.bank({10, 0, -33}, {1, 0, 0}, 6, 6, 1.0f);
        m.bank({56, 0, -33}, {-1, 0, 0}, 6, 4, 1.0f);
        m.box({48, 0.1f, -3.5f}, {4, 0.1f, 2.5f});
        // street level curbs
        m.box({0, 0.07f, 18.7f}, {30, 0.07f, 0.3f});
        m.box({-10, 0.07f, -8.3f}, {20, 0.07f, 0.3f});
    }
    {   // hubbas (painted)
        auto& hb = cx.get(M_PAINT, 20, -10);
        hb.setColor({1, 1, 1});
        for (int i = 0; i < 6; i++) {
            float zA = W::STAIR_Z0 + i * W::STAIR_D, top = W::PLAT_H + 0.22f - i * 0.25f;
            hb.box({W::STAIR_X0 - 0.675f, top / 2, zA + W::STAIR_D / 2}, {0.625f, top / 2, W::STAIR_D / 2});
            hb.box({W::STAIR_X1 + 0.675f, top / 2, zA + W::STAIR_D / 2}, {0.625f, top / 2, W::STAIR_D / 2});
        }
        // barriers
        hb.box({-48, 0.4f, -8.3f}, {1.0f, 0.4f, 0.7f});
        hb.box({20, 0.4f, 36.1f}, {1.0f, 0.4f, 0.7f});
        hb.box({-20, 0.4f, 38.1f}, {1.0f, 0.4f, 0.7f});
    }
    {   // handrails and flatbar
        auto& m = cx.get(M_METAL, 20, -10);
        m.setColor({1, 1, 1});
        auto rail = [&](float x) {
            m.cylinder({x, 2.15f, -6.4f}, {x, 0.85f, 4.2f}, 0.04f, 12);
            m.cylinder({x, 0, -6.2f}, {x, 1.9f, -6.2f}, 0.03f, 8);
            m.cylinder({x, 0, 4.0f}, {x, 0.7f, 4.0f}, 0.03f, 8);
            m.cylinder({x, 0, -1.2f}, {x, 1.5f, -1.2f}, 0.03f, 8);
        };
        rail(18); rail(16.6f);
        railMesh(m, {-19, 0.55f, 6}, {-13, 0.55f, 6}, 0);
    }
}

// skatepark band, bowl, pool, rooftop podium
void zonePark(Ctx& cx) {
    addBowl(cx, World::BOWL_X, World::BOWL_Z, World::BOWL_R, World::BOWL_D);
    addBowl(cx, World::POOL_X, World::POOL_Z, World::POOL_R, World::POOL_D);
    auto& m = cx.get(M_CONCRETE, -30, -50);
    m.setColor({1, 1, 1});
    // pyramid: four banks, flat top, hip corners (matches world_layout.cpp)
    m.bank({-58, 0, -50}, {1, 0, 0}, 6, 4, 1.0f);
    m.bank({-44, 0, -50}, {-1, 0, 0}, 6, 4, 1.0f);
    m.bank({-51, 0, -56.5f}, {0, 0, 1}, 6, 3.5f, 1.0f);
    m.bank({-51, 0, -43.5f}, {0, 0, -1}, 6, 3.5f, 1.0f);
    m.box({-51, 0.5f, -50}, {3, 0.5f, 3});
    hipCorner(m, -58, -56.5f, -54, -53, 1.0f, 3);
    hipCorner(m, -48, -56.5f, -44, -53, 1.0f, 2);
    hipCorner(m, -58, -47, -54, -43.5f, 1.0f, 1);
    hipCorner(m, -48, -47, -44, -43.5f, 1.0f, 0);
    // quarter pipe + deck
    m.quarterPipe({-43, 0, -50}, {1, 0, 0}, 8, 2.2f, 14, true);
    m.box({-40.15f, 1.1f, -50}, {0.65f, 1.1f, 4});
    // euro gap
    m.bank({-34, 0, -50}, {1, 0, 0}, 8, 4, 1.1f);
    m.box({-27, 0.55f, -50}, {3, 0.55f, 4});
    m.box({-13, 0.55f, -50}, {3, 0.55f, 4});
    m.bank({-6, 0, -50}, {-1, 0, 0}, 8, 4, 1.1f);
    // spine
    m.quarterPipe({0, 0, -52}, {1, 0, 0}, 6, 1.8f, 12, true);
    m.quarterPipe({3.6f, 0, -52}, {-1, 0, 0}, 6, 1.8f, 12, true);
    // rooftop podium + access bank
    auto& r = cx.get(M_CONCRETE, -80, 7);
    r.setColor({1, 1, 1});
    r.box({-80, 1.5f, 7}, {6, 1.5f, 7});
    r.bank({-62, 0, 7}, {-1, 0, 0}, 6, 12, 3.0f);
    // coping + rails
    auto& c = cx.get(M_METAL, -30, -50);
    c.setColor({1, 1, 1});
    c.cylinder({-40.8f, 2.2f, -54}, {-40.8f, 2.2f, -46}, 0.05f, 8);
    c.cylinder({1.8f, 1.8f, -55}, {1.8f, 1.8f, -49}, 0.05f, 8);
    railMesh(c, {-84, 3.5f, 2}, {-76, 3.5f, 2}, 3.0f);
    railMesh(c, {60, 6.5f, -52}, {70, 6.5f, -52}, 6.0f);
}

// mega ramp (existing) with safety railings
void zoneMega(Ctx& cx) {
    const float zc = (World::MEGA_Z0 + World::MEGA_Z1) / 2, mw = World::MEGA_Z1 - World::MEGA_Z0;
    auto& m = cx.get(M_WOOD, 80, zc);
    m.setColor({1, 1, 1});
    m.box({53, 4, zc}, {3, 4, mw / 2});
    m.quarterPipe({64, 0, zc}, {-1, 0, 0}, mw, 8, 18);
    m.bank({World::MEGA_KX0, 0, zc}, {1, 0, 0}, mw, World::MEGA_KX1 - World::MEGA_KX0, World::MEGA_KH);
    m.bank({91, 0, zc}, {-1, 0, 0}, mw, 91 - World::MEGA_LX0, World::MEGA_LH);
    m.quarterPipe({91, 0, zc}, {1, 0, 0}, mw, 7, 18);
    m.box({102, 3.5f, zc}, {4, 3.5f, mw / 2});
    auto& r = cx.get(M_METAL, 80, zc);
    r.setColor({1, 1, 1});
    r.cylinder({50, 9.0f, World::MEGA_Z0}, {50, 9.0f, World::MEGA_Z1}, 0.05f, 8);
    r.cylinder({50, 8, World::MEGA_Z0}, {50, 9.0f, World::MEGA_Z0}, 0.04f, 8);
    r.cylinder({50, 8, World::MEGA_Z1}, {50, 9.0f, World::MEGA_Z1}, 0.04f, 8);
    r.cylinder({105.8f, 7, World::MEGA_Z0}, {105.8f, 8.2f, World::MEGA_Z0}, 0.04f, 8);
    r.cylinder({105.8f, 7, World::MEGA_Z1}, {105.8f, 8.2f, World::MEGA_Z1}, 0.04f, 8);
    r.cylinder({105.8f, 8.2f, World::MEGA_Z0}, {105.8f, 8.2f, World::MEGA_Z1}, 0.05f, 8);
}

// roads with markings, kerbs, sidewalk strips, hill road
void zoneStreets(Ctx& cx) {
    const float y = 0.015f;
    for (float x = World::WX0; x < World::WX1; x += 8) {                    // main street
        auto& m = cx.get(M_ASPHALT, x + 4, 57);
        m.setColor({1, 1, 1});
        groundQuad(m, x, 53, std::min(x + 8, World::WX1), 61, y, 0.08f);
    }
    for (float z = 20; z < 53; z += 8) {                                    // cross street
        auto& m = cx.get(M_ASPHALT, 34, z + 4);
        m.setColor({1, 1, 1});
        groundQuad(m, 30, z, 38, std::min(z + 8, 53.f), y, 0.08f);
    }
    // lane markings (plain colour, slightly above the asphalt)
    const float my = 0.03f;
    for (float x = World::WX0 + 2; x < World::WX1 - 4; x += 6) {
        if (x > 26 && x < 40) continue;
        auto& m = cx.get(M_PLAIN, x, 57);
        m.setColor({0.95f, 0.78f, 0.15f});
        groundQuad(m, x, 56.9f, x + 3, 57.1f, my, 0.f);
    }
    for (float z = 22; z < 51; z += 6) {
        auto& m = cx.get(M_PLAIN, 34, z);
        m.setColor({0.95f, 0.78f, 0.15f});
        groundQuad(m, 33.9f, z, 34.1f, z + 3, my, 0.f);
    }
    for (float x = World::WX0; x < World::WX1; x += 16) {                   // edge lines
        auto& m = cx.get(M_PLAIN, x, 57);
        m.setColor({0.9f, 0.9f, 0.88f});
        float x1 = std::min(x + 16, World::WX1);
        groundQuad(m, x, 53.3f, x1, 53.45f, my, 0.f);
        groundQuad(m, x, 60.55f, x1, 60.7f, my, 0.f);
    }
    for (float cxw : {-78.f, 24.f}) {                                       // zebra crossings
        auto& m = cx.get(M_PLAIN, cxw, 57);
        m.setColor({0.92f, 0.92f, 0.9f});
        for (int i = 0; i < 5; i++) groundQuad(m, cxw + i * 0.9f, 53.6f, cxw + i * 0.9f + 0.5f, 60.4f, my, 0.f);
    }
    // kerbs (visual match of the kerb solids)
    auto kerb = [&](float x0, float z0, float x1, float z1) {
        auto& m = cx.get(M_PAINT, (x0 + x1) / 2, (z0 + z1) / 2);
        m.setColor({1, 1, 1});
        m.box({(x0 + x1) / 2, 0.07f, (z0 + z1) / 2}, {(x1 - x0) / 2, 0.07f, (z1 - z0) / 2});
    };
    for (float x = -100; x < 112; x += 53) {
        float x1 = std::min(x + 53, 112.f);
        float a = x, b = x1;
        // split around the kerb cuts and the cross street
        auto seg = [&](float s0, float s1, float z0, float z1) {
            float lo = std::max(a, s0), hi = std::min(b, s1);
            if (hi > lo) kerb(lo, z0, hi, z1);
        };
        seg(-100, -30, 52.4f, 53); seg(-24, 29.4f, 52.4f, 53); seg(38.6f, 112, 52.4f, 53);
        seg(-100, -60, 61, 61.6f); seg(-54, 112, 61, 61.6f);
    }
    kerb(29.4f, 20, 30, 52.4f);
    kerb(38, 20, 38.6f, 52.4f);
    // hill road (sloped asphalt, 6 m drop over 36 m)
    {
        auto& m = cx.get(M_ASPHALT, 90, -43);
        m.setColor({1, 1, 1});
        Vec3 n = Vec3(1.f / 6.f, 1, 0).normalized();
        unsigned a = m.vert({72, 6.f + y, -56}, n, 72 * 0.08f, -56 * 0.08f);
        unsigned b = m.vert({108, y, -56}, n, 108 * 0.08f, -56 * 0.08f);
        unsigned c = m.vert({108, y, -30}, n, 108 * 0.08f, -30 * 0.08f);
        unsigned d = m.vert({72, 6.f + y, -30}, n, 72 * 0.08f, -30 * 0.08f);
        m.tri(a, c, b); m.tri(a, d, c);
        auto& p = cx.get(M_PLAIN, 90, -43);
        p.setColor({0.95f, 0.78f, 0.15f});
        for (float x = 73; x < 106; x += 6) {
            float h0 = 6.f - (x - 72) / 6.f + 0.035f, h1 = 6.f - (x + 3 - 72) / 6.f + 0.035f;
            p.quad({x, h0, -43.1f}, {x + 3, h1, -43.1f}, {x + 3, h1, -42.9f}, {x, h0, -42.9f}, n);
        }
        // hilltop plateau deck + retaining walls
        auto& h = cx.get(M_CONCRETE, 65, -43);
        h.setColor({1, 1, 1});
        h.box({65, 3.f, -43}, {7, 3.f, 13});
        for (int i = 0; i < 6; i++) {
            float x0 = 72 + i * 6.f, top = 6.f - i * 1.f + 0.7f;
            h.box({x0 + 3, top / 2, -56.5f}, {3, top / 2, 0.5f});
            h.box({x0 + 3, top / 2, -29.5f}, {3, top / 2, 0.5f});
        }
        // run-out quarter against the graffiti wall, side walls, wall gap filler
        const float qt = World::HILL_QH + 0.7f;
        h.quarterPipe({World::HILL_QX, 0, -43}, {1, 0, 0}, 26, World::HILL_QH, 14, true);
        h.box({110, qt / 2, -56.5f}, {2, qt / 2, 0.5f});
        h.box({110, qt / 2, -29.5f}, {2, qt / 2, 0.5f});
        h.box({111.5f, 1.5f, -55}, {0.5f, 1.5f, 1});
    }
}

// boardwalk: planks, sea wall, rails, stage, ledges
void zoneWaterfront(Ctx& cx) {
    for (float x = World::WX0; x < World::WX1; x += 8) {
        auto& m = cx.get(M_WOOD, x + 4, 68);
        m.setColor({1, 1, 1});
        groundQuad(m, x, 61.6f, std::min(x + 8, World::WX1), 75, 0.02f, 0.35f);
    }
    for (float x = World::WX0; x < World::WX1; x += 40) {
        auto& m = cx.get(M_CONCRETE, x + 20, 75.5f);
        m.setColor({1, 1, 1});
        float x1 = std::min(x + 40, World::WX1);
        m.box({(x + x1) / 2, 0.275f, 75.5f}, {(x1 - x) / 2, 0.275f, 0.5f});
    }
    for (float x = World::WX0 + 6; x < World::WX1 - 6; x += 12) {
        auto& m = cx.get(M_METAL, x + 5, 75.3f);
        m.setColor({1, 1, 1});
        m.cylinder({x, 1.1f, 75.3f}, {x + 10, 1.1f, 75.3f}, 0.04f, 8);
        m.cylinder({x, 0.75f, 75.3f}, {x + 10, 0.75f, 75.3f}, 0.025f, 6);
        for (float px : {x, x + 5, x + 10}) m.cylinder({px, 0.55f, 75.3f}, {px, 1.1f, 75.3f}, 0.03f, 6);
    }
    auto& r = cx.get(M_METAL, -55, 68);
    r.setColor({1, 1, 1});
    railMesh(r, {-60, 0.55f, 68}, {-50, 0.55f, 68}, 0);
    auto& r2 = cx.get(M_METAL, 25, 68);
    r2.setColor({1, 1, 1});
    railMesh(r2, {20, 0.55f, 68}, {30, 0.55f, 68}, 0);
    auto& r3 = cx.get(M_METAL, -43, 28);                // parking lot rail
    r3.setColor({1, 1, 1});
    railMesh(r3, {-46, 0.55f, 28}, {-40, 0.55f, 28}, 0);
    auto& c = cx.get(M_CONCRETE, 0, 68);
    c.setColor({1, 1, 1});
    c.box({46, 0.25f, 69}, {6, 0.25f, 3});          // stage
    c.box({-17, 0.225f, 67}, {3, 0.225f, 1});       // ledge row
    c.box({-9, 0.225f, 67}, {3, 0.225f, 1});
    // pocket park lawn between main street and plaza
    auto& g = cx.get(M_GRASS, 0, 45);
    g.setColor({1, 1, 1});
    groundQuad(g, -16, 41, 16, 49.5f, 0.02f, 0.3f);
    auto& g2 = cx.get(M_GRASS, 90, 63);
    g2.setColor({1, 1, 1});
    groundQuad(g2, 70, 62, 100, 66, 0.025f, 0.3f);
}

void drawProp(Ctx& cx, const Prop& p) {
    float x = p.pos.x, z = p.pos.z;
    unsigned seed = p.seed;
    switch (p.type) {
    case P_BUILDING: {
        static const Vec3 brick[3] = {{1.0f, 0.95f, 0.9f}, {0.85f, 0.7f, 0.62f}, {0.9f, 0.82f, 0.78f}};
        static const Vec3 conc[3] = {{0.9f, 0.9f, 0.92f}, {0.78f, 0.8f, 0.84f}, {0.95f, 0.93f, 0.88f}};
        static const Vec3 awn[4] = {{0.75f, 0.15f, 0.12f}, {0.12f, 0.4f, 0.55f}, {0.2f, 0.5f, 0.25f}, {0.85f, 0.65f, 0.15f}};
        static const Vec3 sg[4] = {{0.95f, 0.3f, 0.25f}, {0.25f, 0.75f, 0.95f}, {0.95f, 0.85f, 0.3f}, {0.5f, 0.9f, 0.5f}};
        bool useBrick = (p.style % 3) != 1;
        int sub = (int)(randf(seed) * 3.f) % 3;
        auto& body = cx.get(useBrick ? M_BRICK : M_CONCRETE, x, z);
        body.setColor(useBrick ? brick[sub] : conc[sub]);
        addBuildingBody(body, p.pos, p.size, seed);
        addWindows(cx.get(M_GLASS, x, z), cx.get(M_GLASS_LIT, x, z), p.pos, p.size, p.face, seed);
        addAwning(cx.get(M_PLAIN, x, z), cx.get(M_SIGN, x, z), p.pos, p.size, p.face,
                  awn[(int)(randf(seed) * 4) & 3], sg[(int)(randf(seed) * 4) & 3]);
        if (p.style % 3 == 2) {     // graffiti on the side wall of the building
            Facade f = facadeOf(p.size, p.face);
            auto& g = cx.get(M_GRAFFITI, x, z);
            g.setColor({1, 1, 1});
            Vec3 c0 = p.pos + f.n * (f.depth + 0.04f);
            Vec3 a = c0 - f.t * (f.halfW * 0.6f), b = c0 - f.t * (f.halfW * 0.1f);
            g.wall(a, b, 0.2f, 3.2f, f.n, 0.3f, 0.f);
        }
        break;
    }
    case P_TREE:    addTree(cx.get(M_BARK, x, z), cx.get(M_LEAF, x, z), x, z, seed); break;
    case P_LAMP:    addLamp(cx.get(M_METAL, x, z), cx.get(M_GLOW, x, z), x, z); break;
    case P_BENCH:   addBench(cx.get(M_WOOD, x, z), cx.get(M_METAL, x, z), x, z, p.size.x > p.size.z); break;
    case P_TRASH:   addTrash(cx.get(M_PLAIN, x, z), x, z); break;
    case P_BOLLARD: addBollard(cx.get(M_PLAIN, x, z), x, z); break;
    case P_HYDRANT: addHydrant(cx.get(M_PLAIN, x, z), x, z); break;
    case P_DUMPSTER: addDumpster(cx.get(M_PLAIN, x, z), x, z, p.size.x > p.size.z); break;
    case P_CAR:     addCar(cx.get(M_PLAIN, x, z), cx.get(M_GLASS, x, z), cx.get(M_PLAIN, x, z), x, z, p.style); break;
    case P_BILLBOARD: addBillboard(cx.get(M_METAL, x, z), cx.get(M_SIGN, x, z), x, z, p.style); break;
    case P_FENCE:   addFence(cx.get(M_METAL, x, z), x, z, p.size.x, p.size.z, p.size.y * 2.f); break;
    case P_PLANTER: addPlanter(cx.get(M_CONCRETE, x, z), cx.get(M_LEAF, x, z), cx.get(M_PLAIN, x, z),
                               x, z, p.size.x, p.size.z, seed); break;
    case P_WALL:    addGraffitiWall(cx.get(M_GRAFFITI, x, z), x, z, p.size.x, p.size.y, p.size.z, p.style,
                                    p.face != 1); break;
    }
}

// Floodway Ditch, Backlot DIY and Kicker Wall
void zoneNewSpots(Ctx& cx, const World& w) {
    {   // ditch: height-sampled grid over the ground hole, darker toward the bottom
        auto& m = cx.get(M_CONCRETE, 84, World::DITCH_Z);
        m.setColor({0.92f, 0.92f, 0.9f});
        const float st = 0.5f, e = 0.05f;
        int nx = (int)std::lround((kDitchX1 - kDitchX0) / st), nz = (int)std::lround((kDitchZ1 - kDitchZ0) / st);
        unsigned base = (unsigned)m.v.size();
        for (int j = 0; j <= nz; j++)
            for (int i = 0; i <= nx; i++) {
                float x = kDitchX0 + i * st, z = kDitchZ0 + j * st;
                float h = w.terrainHeight(x, z);
                float dx = (w.terrainHeight(x + e, z) - w.terrainHeight(x - e, z)) / (2 * e);
                float dz = (w.terrainHeight(x, z + e) - w.terrainHeight(x, z - e)) / (2 * e);
                unsigned vi = m.vert({x, h, z}, Vec3(-dx, 1, -dz).normalized(), x * 0.4f, z * 0.4f);
                m.darken(vi, 1.f - 0.25f * clampf(-h / World::DITCH_D, 0.f, 1.f));
            }
        for (int j = 0; j < nz; j++)
            for (int i = 0; i < nx; i++) {
                unsigned a = base + j * (nx + 1) + i, b = a + 1, c = a + nx + 2, d = a + nx + 1;
                m.tri(a, c, b); m.tri(a, d, c);
            }
        m.setColor({1, 1, 1});
        m.box({83, 0.225f, World::DITCH_Z - World::DITCH_RW - 1.4f}, {9, 0.225f, 0.4f});   // lip ledge
    }
    {   // Backlot DIY
        auto& wd = cx.get(M_WOOD, -10, -38);
        wd.setColor({0.85f, 0.78f, 0.7f});                          // weathered plywood
        wd.quarterPipe({-10, 0, -37}, {0, 0, -1}, 8, 1.8f, 12, true);
        wd.box({-10, 0.9f, -39.5f}, {4, 0.9f, 0.7f});
        auto& mt = cx.get(M_METAL, -10, -30);
        mt.setColor({1, 1, 1});
        mt.cylinder({-14, 1.8f, -38.8f}, {-6, 1.8f, -38.8f}, 0.05f, 8);            // coping
        const Vec3 kink[4] = {{-10, 0.9f, -30}, {-10, 0.9f, -27}, {-10, 0.5f, -24.5f}, {-10, 0.5f, -21.5f}};
        for (int i = 0; i < 3; i++) mt.cylinder(kink[i], kink[i + 1], 0.04f, 12);
        for (const Vec3& p : kink) mt.cylinder({p.x, 0, p.z}, {p.x, p.y - 0.04f, p.z}, 0.03f, 8);
        auto& cc = cx.get(M_CONCRETE, -2, -28);
        cc.setColor({0.8f, 0.79f, 0.76f});                          // rough poured concrete
        cc.bank({-2, 0, -28}, {1, 0, 0}, 8, 3.5f, 0.9f);
        cc.box({5, 0.15f, -18.5f}, {2, 0.15f, 1.5f});
    }
    {   // Kicker Wall: wooden kicker, the wall itself is a P_WALL prop
        auto& wd = cx.get(M_WOOD, 75, -11.5f);
        wd.setColor({1, 1, 1});
        wd.bank({74, 0, -11.5f}, {1, 0, 0}, 5, 2.5f, 0.9f);
        auto& mt = cx.get(M_METAL, 75, -11.5f);
        mt.setColor({1, 1, 1});
        mt.cylinder({76.5f, 0.9f, -14}, {76.5f, 0.9f, -9}, 0.03f, 6);              // steel lip
    }
}

// Sticker decals on lamp posts, billboard poles, bins, dumpsters, walls, ledge sides
// and flat rail posts. Cells come from the prop seed / edge index, so they are stable.
void zoneStickers(Ctx& cx, const World& w) {
    static const Vec3 dirs[4] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
    for (auto& p : w.props) {
        unsigned sd = p.seed * 2654435761u + 7u;
        int cell = (int)(randf(sd) * 16.f);
        const Vec3& n = dirs[(int)(randf(sd) * 4.f) & 3];
        float x = p.pos.x, z = p.pos.z;
        auto& m = cx.get(M_STICKER, x, z);
        m.setColor({1, 1, 1});
        switch (p.type) {
        case P_LAMP:
            sticker(m, Vec3(x, 1.25f + randf(sd) * 0.3f, z) + n * 0.07f, n, 0.07f, 0.09f, cell);
            break;
        case P_BILLBOARD:
            sticker(m, Vec3(x, 1.3f, z) + n * 0.16f, n, 0.12f, 0.14f, cell);
            sticker(m, Vec3(x, 1.7f, z) - n * 0.16f, -n, 0.12f, 0.12f, cell + 5);
            break;
        case P_TRASH:
            sticker(m, Vec3(x, 0.55f, z) + n * 0.28f, n, 0.1f, 0.1f, cell);
            break;
        case P_DUMPSTER: {
            bool alongX = p.size.x > p.size.z;
            Vec3 fn = alongX ? Vec3(0, 0, randf(sd) < 0.5f ? 1.f : -1.f) : Vec3(randf(sd) < 0.5f ? 1.f : -1.f, 0, 0);
            Vec3 t = alongX ? Vec3(1, 0, 0) : Vec3(0, 0, 1);
            float depth = alongX ? p.size.z : p.size.x;
            for (int k = 0; k < 2; k++) {
                Vec3 c = Vec3(x, 0.8f + 0.25f * k, z) + fn * depth + t * ((randf(sd) - 0.5f) * 1.6f);
                sticker(m, c, fn, 0.16f, 0.16f, cell + k * 3);
            }
            break;
        }
        case P_WALL: {
            bool alongX = p.size.x >= p.size.z;
            float len = alongX ? p.size.x : p.size.z;
            Vec3 t = alongX ? Vec3(1, 0, 0) : Vec3(0, 0, 1);
            Vec3 fn = alongX ? Vec3(0, 0, -1) : Vec3(-1, 0, 0);
            float depth = alongX ? p.size.z : p.size.x;
            for (int k = 0; k < 3; k++) {
                Vec3 c = Vec3(x, 0.5f + randf(sd) * 1.4f, z) + fn * depth + t * ((randf(sd) - 0.5f) * len * 1.6f);
                sticker(m, c, fn, 0.18f, 0.18f, cell + k * 5);
                if (p.face != 1 && k == 0) sticker(m, Vec3(c.x, c.y, c.z) - fn * (2 * depth), -fn, 0.18f, 0.18f, cell + 7);
            }
            break;
        }
        default: break;
        }
    }
    // ledge sides and flat rail posts, from the grind edges
    for (size_t i = 0; i < w.edges.size(); i++) {
        const GrindEdge& e = w.edges[i];
        Vec3 ab = e.b - e.a;
        float len = std::hypot(ab.x, ab.z);
        if (std::fabs(ab.y) > 0.02f || len < 1.f || len > 15.f) continue;
        float y = e.a.y;
        Vec3 mid = (e.a + e.b) * 0.5f;
        Vec3 perp = Vec3(-ab.z, 0, ab.x) * (1.f / len);
        unsigned sd = (unsigned)i * 2246822519u + 3u;
        int cell = (int)(randf(sd) * 16.f);
        auto& m = cx.get(M_STICKER, mid.x, mid.z);
        m.setColor({1, 1, 1});
        if (!e.rail) {
            if (y < 0.3f || y > 1.3f || (i % 2)) continue;
            // the ledge box lies on one side of the edge, the sticker goes on the open side
            Vec3 probe(mid.x, y * 0.5f, mid.z);
            Vec3 out;
            if (w.insideSolid(probe - perp * 0.1f, 0.f) && !w.insideSolid(probe + perp * 0.1f, 0.f)) out = perp;
            else if (w.insideSolid(probe + perp * 0.1f, 0.f) && !w.insideSolid(probe - perp * 0.1f, 0.f)) out = -perp;
            else continue;
            float hh = std::min(0.14f, y * 0.3f);
            sticker(m, Vec3(mid.x, y * 0.5f, mid.z) + ab * ((randf(sd) - 0.5f) * 0.6f), out, hh, hh, cell);
        } else {
            // every rail mesh has a post at its start point
            if (y > 1.2f) continue;
            float g = w.supportHeight(e.a.x, e.a.z, y - 0.2f);
            if (y - g < 0.35f) continue;
            sticker(m, Vec3(e.a.x, g + (y - g) * 0.5f, e.a.z) + perp * 0.03f, perp, 0.03f, 0.07f, cell);
        }
    }
}

// flag poles at every session spot so they are visible from a distance
void zoneSpots(Ctx& cx, const World& w) {
    for (auto& s : w.spots) {
        auto& m = cx.get(M_GLOW, s.pos.x, s.pos.z);
        m.setColor({1.0f, 0.55f, 0.15f});
        Vec3 p = s.pos + Vec3(0, 0, 1.2f);
        m.cylinder(p, p + Vec3(0, 2.6f, 0), 0.03f, 6);
        m.box(p + Vec3(0.25f, 2.35f, 0), {0.25f, 0.18f, 0.01f});
    }
}

// distant skyline behind the north row and across the bay
void zoneBackdrop(Ctx& cx) {
    auto& m = cx.fresh();
    unsigned sd = 42;
    for (int i = 0; i < 16; i++) {
        float bx = -140 + randf(sd) * 280, bz = -95 - randf(sd) * 50;
        float bh = 16 + randf(sd) * 36, bs = 8 + randf(sd) * 12;
        m.box({bx, bh / 2, bz}, {bs / 2, bh / 2, bs / 2});
    }
    for (int i = 0; i < 12; i++) {
        float bx = -160 + randf(sd) * 320, bz = 190 + randf(sd) * 60;
        float bh = 10 + randf(sd) * 26, bs = 8 + randf(sd) * 10;
        m.box({bx, bh / 2, bz}, {bs / 2, bh / 2, bs / 2});
    }
    m.setColor({1, 1, 1});
    cx.add(m, {0, 1.f, {0.78f, 0.8f, 0.88f}, 0.05f, 8.f, 1.f, 0.f, 0.f, 0.f}, false);
    // west boundary wall south of the building row
    auto& w = cx.get(M_CONCRETE, -100, 62);
    w.setColor({1, 1, 1});
    w.box({-100.5f, 1.0f, 62.5f}, {0.5f, 1.0f, 13.5f});
}

} // namespace

void World::build(const TexSet& tex) {
    g_meshes.clear();
    items.clear();
    buildCollision();
    Ctx cx(tex, *this);
    zoneGround(cx);
    zonePlaza(cx);
    zonePark(cx);
    zoneMega(cx);
    zoneStreets(cx);
    zoneWaterfront(cx);
    zoneNewSpots(cx, *this);
    for (auto& p : props) drawProp(cx, p);
    zoneStickers(cx, *this);
    zoneSpots(cx, *this);
    zoneBackdrop(cx);
    cx.flush();
}
