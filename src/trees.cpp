#include "trees.h"
#include "model_asset.h"
#include <algorithm>
#include <cmath>
#include <cstring>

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
    static const char* const kNames[6] = {"trees_a", "trees_b", "trees_c", "trees_shrub", "trees_hedge", "trees_grass"};
    const Mat4 at = Mat4::translation(pos) * Mat4::yawMatrix(yaw) * Mat4::scale(size);
    for (const char* what : {"_wood", "_leaf"}) {
        const ModelPart* p = models::find(parts(), (std::string(kNames[kind]) + what).c_str());
        if (!p) continue;
        const bool wood = what[1] == 'w';
        MeshBuilder& m = b.get(cell, wood ? MAT_BARK : MAT_FOLIAGE_LEAF, kind != GRASS, kind <= WIDE ? LOD_OBSTACLE : LOD_DETAIL);
        merge(m, *p, at, size, wood ? Vec3(0.95f, 0.93f, 0.90f) : leaf, false);
    }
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
    merge(b.get(cell, MAT_PALM_FROND, true, LOD_OBSTACLE), *crown, at, size, Vec3(1.06f, 1.02f, 0.92f).lerp({1.25f, 1.08f, 0.85f}, dry * 0.6f), true);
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
        const float u0 = pick / 3.0f + 0.004f, u1 = (pick + 1) / 3.0f - 0.004f, tall = pick == 2 ? h * 0.45f : h;
        wood.setColor(Vec3(0.92f, 0.98f, 0.84f).lerp({1.22f, 1.12f, 0.86f}, s.uv.x), 1.0f);
        for (int k = 0; k < 2; k++) {
            const Vec3 x = fwdFromYaw(a + k * PI * 0.5f) * (tall * 0.5f), y(0, tall, 0), q = p - Vec3(0, tall * 0.05f, 0);
            wood.quadUV(q - x, q + x, q + x + y, q - x + y, Vec3(0.0f, 1.0f, 0.0f), {u0, 0}, {u1, 0}, {u1, 1}, {u0, 1}, 0.62f, 0.62f, 1.0f, 1.0f);
        }
    }
}
