#include "trees.h"
#include "model_asset.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <tuple>

namespace {
const std::vector<ModelPart>& hillParts() {
    static std::vector<ModelPart> p;
    if (p.empty()) models::load("hills", p);
    return p;
}

const std::vector<ModelPart>& parts() {
    static std::vector<ModelPart> p;
    static bool tried = false;
    if (!tried) {
        tried = true;
        models::load("trees", p);
    }
    return p;
}

// Brightness below this belongs to withered fronds, see tools/blender/trees.py
constexpr float WITHERED = 0.39f;

// Two crossed pictures of a whole tree: 0 round, 1 wide, 2 shrub, 3 palm crown
void picture(MeshBuilder& m, int pick, const Vec3& foot, float yaw, float tall, float slim, const Vec3& tint) {
    const float u0 = pick * 0.25f + 0.003f, u1 = u0 + 0.244f;
    m.setColor(tint, 1.0f);
    for (int k = 0; k < 2; k++) {
        const Vec3 x = fwdFromYaw(yaw + k * PI * 0.5f) * (tall * 0.5f * slim), y(0, tall, 0), q = foot - Vec3(0, tall * 0.02f, 0);
        m.quadUV(q - x, q + x, q + x + y, q - x + y, Vec3(0.0f, 1.0f, 0.0f), {u0, 0}, {u1, 0}, {u1, 1}, {u0, 1}, 0.62f, 0.62f, 1.0f, 1.0f);
    }
}

void merge(MeshBuilder& m, const ModelPart& part, const Mat4& at, const Vec3& size, const Vec3& tint, bool palm) {
    const unsigned base = (unsigned)m.v.size();
    for (const ModelVertex& v : part.verts) {
        Vertex o;
        o.pos = at.transformPoint(v.pos);
        o.norm = at.transformDir({v.norm.x / size.x, v.norm.y / size.y, v.norm.z / size.z}).normalized();
        const Vec3 t = at.transformDir(v.tangent.xyz()).normalized();
        o.tangent = {t.x, t.y, t.z, v.tangent.w};
        o.uv = v.uv;
        const float light = v.region / 255.0f;
        if (palm && light < WITHERED) o.col = {tint.x * 1.45f, tint.y * 0.82f, tint.z * 0.75f, 0.45f + light};
        else o.col = {tint.x, tint.y, tint.z, light};
        m.v.push_back(o);
    }
    for (unsigned k : part.idx) m.idx.push_back(base + k);
}
}

void trees::add(ParkBatcher& b, int cell, Kind kind, const Vec3& pos, float yaw, const Vec3& size, const Vec3& leaf) {
    static const char* const kNames[7] = {"trees_a", "trees_b", "trees_c", "trees_shrub", "trees_hedge", "trees_grass", "trees_cypress"};
    const bool grown = kind <= WIDE || kind == CYPRESS;
    const Mat4 at = Mat4::translation(pos) * Mat4::yawMatrix(yaw) * Mat4::scale(size);
    for (const char* what : {"_wood", "_leaf"}) {
        const ModelPart* p = models::find(parts(), (std::string(kNames[kind]) + what).c_str());
        if (!p) continue;
        const bool wood = what[1] == 'w';
        MeshBuilder& m = b.get(cell, wood ? MAT_BARK : MAT_FOLIAGE_LEAF, kind != GRASS, grown ? LOD_NEAR : LOD_DETAIL);
        merge(m, *p, at, size, wood ? Vec3(0.95f, 0.93f, 0.90f) : leaf, false);
    }
    if (grown) picture(b.get(cell, MAT_FAR_TREE, false, LOD_FAR), kind == WIDE || kind == CYPRESS ? 1 : 0, pos, yaw, (kind == CYPRESS ? 5.3f : 6.2f) * size.y, (kind == SLIM ? 0.80f : 1.0f) * size.x / size.y, leaf);
}

void trees::palm(ParkBatcher& b, int cell, const Vec3& pos, float height, float leanYaw, float lean, unsigned seed) {
    auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return ((seed >> 12) & 1023u) / 1023.0f; };
    MeshBuilder& trunk = b.get(cell, MAT_PALM_TRUNK, true, LOD_OBSTACLE);
    const Vec3 dir = fwdFromYaw(leanYaw);
    const int rings = 14, sides = 12;
    trunk.setUVScale(1.0f);
    trunk.setColor({1, 1, 1}, 1.0f);
    const unsigned base = (unsigned)trunk.v.size();
    Vec3 last = pos, up{0, 1, 0};
    float run = 0.0f;
    for (int i = 0; i <= rings; i++) {
        const float t = i / (float)rings;
        const Vec3 p = pos + dir * (lean * t * t * (1.35f - 0.35f * t)) + Vec3(0.0f, height * t, 0.0f);
        if (i) up = (p - last).normalized();
        run += (p - last).len();
        last = p;
        // Swollen foot, slender shaft, slightly thicker below the crown
        const float r = 0.155f + 0.15f * std::exp(-t * height / 0.42f) - 0.035f * t + 0.045f * smoothstep(0.93f, 1.0f, t);
        const Vec3 side = up.cross(rightFromYaw(leanYaw)).normalized(), across = side.cross(up).normalized();
        for (int k = 0; k <= sides; k++) {
            const float a = k / (float)sides * TAU;
            const Vec3 n = side * std::cos(a) + across * std::sin(a);
            trunk.vert(p + n * r, n, k / (float)sides * 2.0f, run / 0.9f, i == 0 ? 0.6f : 1.0f);
        }
    }
    for (int i = 0; i < rings; i++)
        for (int k = 0; k < sides; k++) {
            const unsigned q = base + i * (sides + 1) + k;
            const Vec3 n = trunk.v[q].norm;
            trunk.triFacing(q, q + 1, q + sides + 2, n);
            trunk.triFacing(q, q + sides + 2, q + sides + 1, n);
        }
    const ModelPart* crown = models::find(parts(), rnd() < 0.6f ? "trees_palm_leaf" : "trees_palmb_leaf");
    if (!crown) return;
    const float s = clampf(height / 9.5f, 0.85f, 1.25f) * (0.95f + 0.12f * rnd()), yaw = rnd() * TAU;
    const Vec3 size{s, s * (0.94f + 0.12f * rnd()), s};
    const Mat4 at = Mat4::translation(last) * Mat4::yawMatrix(yaw) * Mat4::scale(size);
    const float dry = rnd();
    const Vec3 tint = Vec3(1.06f, 1.02f, 0.92f).lerp({1.25f, 1.08f, 0.85f}, dry * 0.6f);
    merge(b.get(cell, MAT_PALM_FROND, true, LOD_NEAR), *crown, at, size, tint, true);
    picture(b.get(cell, MAT_FAR_TREE, false, LOD_FAR), 3, last - Vec3(0.0f, 3.6f * s, 0.0f), yaw, 6.2f * s, 1.0f, tint);
}

void trees::hill(ParkBatcher& b, Hill kind, const Vec3& foot, const Vec3& half, float yaw) {
    const std::string name = std::string("hills_") + (char)('a' + kind);
    const ModelPart* land = models::find(hillParts(), name.c_str());
    const ModelPart* spots = models::find(hillParts(), (name + "_spots").c_str());
    if (!land || !spots) return;
    // The model is square, so its two sides swap with every quarter turn
    const bool turned = std::fabs(std::sin(yaw)) > 0.7f;
    const Vec3 size = turned ? Vec3(half.z, half.y, half.x) : half;
    const Mat4 at = Mat4::translation(foot) * Mat4::yawMatrix(yaw) * Mat4::scale(size);
    MeshBuilder& m = b.getSkyline((MatId)(MAT_HILL_A + kind));
    const unsigned base = (unsigned)m.v.size();
    for (const ModelVertex& v : land->verts) {
        Vertex o;
        o.pos = at.transformPoint(v.pos);
        o.norm = {0, 1, 0};     // slopes are in the relief picture
        const Vec3 t = at.transformDir({1, 0, 0}).normalized();
        o.tangent = {t.x, t.y, t.z, 1.0f};
        o.uv = v.uv;
        o.col = {1, 1, 1, 1};
        m.v.push_back(o);
    }
    for (unsigned k : land->idx) m.idx.push_back(base + k);

    MeshBuilder& wood = b.getSkyline(MAT_FAR_TREE);
    for (const ModelVertex& s : spots->verts) {
        const Vec3 p = at.transformPoint(s.pos);
        const float h = 6.5f + 7.5f * s.uv.x * s.uv.x, a = s.uv.y * PI;
        const int pick = s.uv.y < 0.45f ? 0 : (s.uv.y < 0.85f ? 1 : 2);
        picture(wood, pick, p, a, pick == 2 ? h * 0.45f : h, 1.0f, Vec3(0.92f, 0.98f, 0.84f).lerp({1.22f, 1.12f, 0.86f}, s.uv.x));
    }
}

void trees::crag(MeshBuilder& m, size_t first, float edge, float rough) {
    auto lattice = [](int x, int y, int z, unsigned s) {
        unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + (unsigned)z * 2147483647u + s * 1274126177u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return (float)((h ^ (h >> 16)) & 0xffffu) / 32767.5f - 1.0f;
    };
    auto noise = [&](const Vec3& p, unsigned s) {
        const int ix = (int)std::floor(p.x), iy = (int)std::floor(p.y), iz = (int)std::floor(p.z);
        const float fx = smoothstep(0.0f, 1.0f, p.x - ix), fy = smoothstep(0.0f, 1.0f, p.y - iy), fz = smoothstep(0.0f, 1.0f, p.z - iz);
        float v[2];
        for (int k = 0; k < 2; k++)
            v[k] = lerpf(lerpf(lattice(ix, iy + k, iz, s), lattice(ix + 1, iy + k, iz, s), fx), lerpf(lattice(ix, iy + k, iz + 1, s), lattice(ix + 1, iy + k, iz + 1, s), fx), fz);
        return lerpf(v[0], v[1], fy);
    };
    auto push = [&](const Vec3& p) {
        // Large bays, then blocks, both flatter than wide like real beds of rock
        const Vec3 a{p.x * 0.085f, p.y * 0.12f, p.z * 0.085f}, b{p.x * 0.31f, p.y * 0.62f, p.z * 0.31f}, c{p.x * 0.8f, p.y * 1.3f, p.z * 0.8f};
        return Vec3(noise(a, 1) * 0.75f + noise(b, 2) * 0.36f + noise(c, 3) * 0.12f, (noise(a, 4) * 0.35f + noise(b, 5) * 0.22f),
                    noise(a, 6) * 0.75f + noise(b, 7) * 0.36f + noise(c, 8) * 0.12f) * rough;
    };
    struct Tri { Vertex v[3]; };
    std::vector<Tri> todo, done;
    for (size_t t = first; t + 2 < m.idx.size(); t += 3) {
        Tri q{{m.v[m.idx[t]], m.v[m.idx[t + 1]], m.v[m.idx[t + 2]]}};
        // One winding for all, front towards the old normal; it survives folds and overhangs
        if ((q.v[1].pos - q.v[0].pos).cross(q.v[2].pos - q.v[0].pos).dot(q.v[0].norm + q.v[1].norm + q.v[2].norm) < 0.0f) std::swap(q.v[1], q.v[2]);
        todo.push_back(q);
    }
    m.idx.resize(first);
    while (!todo.empty()) {
        Tri t = todo.back();
        todo.pop_back();
        int k = 0;
        float longest = 0.0f;
        for (int e = 0; e < 3; e++) {
            const float l = (t.v[(e + 1) % 3].pos - t.v[e].pos).len2();
            if (l > longest) { longest = l; k = e; }
        }
        if (longest <= edge * edge) { done.push_back(t); continue; }
        const Vertex &a = t.v[k], &b = t.v[(k + 1) % 3], &c = t.v[(k + 2) % 3];
        Vertex mid = a;
        mid.pos = (a.pos + b.pos) * 0.5f;
        mid.norm = (a.norm + b.norm).normalized();
        mid.uv = {(a.uv.x + b.uv.x) * 0.5f, (a.uv.y + b.uv.y) * 0.5f};
        mid.col = {(a.col.x + b.col.x) * 0.5f, (a.col.y + b.col.y) * 0.5f, (a.col.z + b.col.z) * 0.5f, (a.col.w + b.col.w) * 0.5f};
        todo.push_back({{a, mid, c}});
        todo.push_back({{mid, b, c}});
    }
    typedef std::tuple<int, int, int> Key;
    auto key = [](const Vec3& p) { return Key((int)std::lround(p.x * 200.0f), (int)std::lround(p.y * 200.0f), (int)std::lround(p.z * 200.0f)); };
    std::map<Key, Vec3> smooth;
    for (Tri& t : done) {
        Vec3 q[3];
        for (int e = 0; e < 3; e++) q[e] = t.v[e].pos + push(t.v[e].pos);
        const Vec3 n = (q[1] - q[0]).cross(q[2] - q[0]);
        for (int e = 0; e < 3; e++) smooth[key(t.v[e].pos)] += n;
    }
    for (Tri& t : done) {
        Vec3 q[3];
        for (int e = 0; e < 3; e++) q[e] = t.v[e].pos + push(t.v[e].pos);
        Vec3 n = (q[1] - q[0]).cross(q[2] - q[0]);
        n = n.len2() > 1e-10f ? n.normalized() : t.v[0].norm;
        const unsigned base = (unsigned)m.v.size();
        for (int e = 0; e < 3; e++) {
            Vertex o = t.v[e];
            const Vec3 s = smooth[key(o.pos)];
            o.pos = q[e];
            o.norm = (n * 0.4f + (s.len2() > 1e-10f ? s.normalized() : n) * 0.6f).normalized();
            m.v.push_back(o);
        }
        for (unsigned e = 0; e < 3; e++) m.idx.push_back(base + e);
    }
}
