// World collision queries: terrain height, support surfaces, wall pushout and
// grind edge lookup. Free of GL calls so it can be unit tested on the CPU.
#include "world.h"
#include "world_fields.h"
#include <cmath>
#include <algorithm>


// Depth profile of a round bowl: flat bottom inside 0.45R, smoothstep wall to the rim.
static float bowlDepth(float d, float R, float D) {
    if (d >= R) return 0.f;
    if (d < R * 0.45f) return -D;
    float t = (R - d) / (R * 0.55f);
    return -D * (t * t * (3 - 2 * t));
}

static float smooth01(float t) {
    t = t < 0 ? 0 : (t > 1 ? 1 : t);
    return t * t * (3 - 2 * t);
}

// Depth of the Floodway Ditch: smoothstep banks across, graded roll-ins at both ends.
static float ditchDepth(float x, float z) {
    using W = World;
    if (x <= W::DITCH_X0 || x >= W::DITCH_X1) return 0.f;
    float dz = std::fabs(z - W::DITCH_Z);
    if (dz >= W::DITCH_RW) return 0.f;
    float across = dz <= W::DITCH_BW ? 1.f : smooth01((W::DITCH_RW - dz) / (W::DITCH_RW - W::DITCH_BW));
    float along = smooth01(std::min(x - W::DITCH_X0, W::DITCH_X1 - x) / W::DITCH_END);
    return -W::DITCH_D * across * along;
}

float World::terrainHeight(float x, float z) const {
    float h1 = bowlDepth(std::hypot(x - BOWL_X, z - BOWL_Z), BOWL_R, BOWL_D);
    float h2 = bowlDepth(std::hypot(x - POOL_X, z - POOL_Z), POOL_R, POOL_D);
    return std::min(std::min(h1, h2), ditchDepth(x, z));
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

bool World::insideSolid(const Vec3& p, float margin) const {
    for (auto& b : solids)
        if (p.x > b.mn.x - margin && p.x < b.mx.x + margin &&
            p.y > b.mn.y - margin && p.y < b.mx.y + margin &&
            p.z > b.mn.z - margin && p.z < b.mx.z + margin) return true;
    return false;
}

bool World::collideWalls(Vec3& pos, Vec3& vel, WallHit* out) const {
    bool hit = false;
    const float r = 0.26f;
    auto report = [&](const Vec3& n, float top, float height) {
        hit = true;
        if (out) { out->normal = n; out->top = top; out->height = height; }
    };
    for (auto& b : solids) {
        if (pos.x > b.mn.x - r && pos.x < b.mx.x + r &&
            pos.z > b.mn.z - r && pos.z < b.mx.z + r &&
            pos.y + 0.05f > b.mn.y && pos.y < b.mx.y - STEP) {
            float px0 = pos.x - (b.mn.x - r), px1 = (b.mx.x + r) - pos.x;
            float pz0 = pos.z - (b.mn.z - r), pz1 = (b.mx.z + r) - pos.z;
            float m = std::min(std::min(px0, px1), std::min(pz0, pz1));
            Vec3 n;
            if (m == px0) { pos.x = b.mn.x - r; if (vel.x > 0) vel.x = 0; n = {-1, 0, 0}; }
            else if (m == px1) { pos.x = b.mx.x + r; if (vel.x < 0) vel.x = 0; n = {1, 0, 0}; }
            else if (m == pz0) { pos.z = b.mn.z - r; if (vel.z > 0) vel.z = 0; n = {0, 0, -1}; }
            else { pos.z = b.mx.z + r; if (vel.z < 0) vel.z = 0; n = {0, 0, 1}; }
            report(n, b.mx.y, b.mx.y - b.mn.y);
        }
    }
    if (pos.x < WX0) { pos.x = WX0; if (vel.x < 0) vel.x = 0; report({1, 0, 0}, 0, 0); }
    if (pos.x > WX1) { pos.x = WX1; if (vel.x > 0) vel.x = 0; report({-1, 0, 0}, 0, 0); }
    if (pos.z < WZ0) { pos.z = WZ0; if (vel.z < 0) vel.z = 0; report({0, 0, 1}, 0, 0); }
    if (pos.z > WZ1) { pos.z = WZ1; if (vel.z > 0) vel.z = 0; report({0, 0, -1}, 0, 0); }
    return hit;
}

int World::findGrindEdge(const Vec3& p, const Vec3* avoid, float avoidR,
                         const Vec3* travel, float minCos) const {
    int best = -1;
    float bestD = 1e9f;
    for (size_t i = 0; i < edges.size(); i++) {
        auto& e = edges[i];
        Vec3 ab = e.b - e.a;
        if (travel) {
            float h = std::hypot(ab.x, ab.z);
            if (h < 1e-4f || std::abs(ab.x * travel->x + ab.z * travel->z) < minCos * h) continue;
        }
        float t = clampf((p - e.a).dot(ab) / std::max(ab.dot(ab), 1e-5f), 0.f, 1.f);
        Vec3 c = e.a + ab * t;
        if (avoid && (c - *avoid).len() < avoidR) continue;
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

int World::nextGrindEdge(int cur, bool atB, const Vec3& travel, float minCos, bool* startsAtA) const {
    if (cur < 0 || cur >= (int)edges.size()) return -1;
    const Vec3 joint = atB ? edges[cur].b : edges[cur].a;
    const float JOINT_EPS = 0.05f;   // endpoints this close count as one joint
    int best = -1;
    float bestCos = minCos;
    for (size_t i = 0; i < edges.size(); i++) {
        if ((int)i == cur) continue;
        auto& e = edges[i];
        for (int end = 0; end < 2; end++) {
            const Vec3& here = end ? e.b : e.a;
            const Vec3& there = end ? e.a : e.b;
            if ((here - joint).len() > JOINT_EPS) continue;
            Vec3 out = there - here;
            if (out.len() < 1e-3f) continue;
            float c = out.normalized().dot(travel);
            if (c >= bestCos) {
                bestCos = c;
                best = (int)i;
                if (startsAtA) *startsAtA = end == 0;
            }
        }
    }
    return best;
}
