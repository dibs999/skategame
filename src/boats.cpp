#include "boats.h"
#include "geom.h"
#include "prop_models.h"
#include <algorithm>
#include <cmath>

namespace {
// A triangular sail between tack, head and clew, bellied out to one side
void sail(MeshBuilder& m, const Vec3& tack, const Vec3& head, const Vec3& clew, float belly) {
    const int n = 8;
    std::vector<Vec3> p;
    auto at = [&](int i, int j) {       // i up the luff, j towards the leech
        const float u = (float)i / n, v = (float)j / n;
        const Vec3 a = tack.lerp(head, u), b = clew.lerp(head, u);
        return a.lerp(b, v) + Vec3(0, 0, belly * std::sin(v * PI * 0.85f) * (1.0f - u) * (0.4f + 1.2f * u) * 1.6f);
    };
    for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) {
        const Vec3 a = at(i, j), b = at(i, j + 1), c = at(i + 1, j + 1), d = at(i + 1, j);
        const Vec3 nrm = (b - a).cross(d - a).normalized();
        const float seam = (i % 2) ? 1.0f : 0.965f;        // panels
        m.setColor(Vec3(0.97f, 0.96f, 0.93f) * seam, 1.0f);
        m.quad(a, b, c, d, nrm);
        m.quad(b, a, d, c, -nrm);
    }
}
}

void Boats::init(float seaLevel) {
    m_sea = seaLevel;
    static const char* const kNames[3] = {"own_yacht", "own_cruiser", "own_tug"};
    const std::vector<ModelPart>& all = props::parts();
    for (int k = 0; k < 3; k++)
        for (size_t i = 0; i < all.size(); i++)
            if (all[i].name == kNames[k]) { models::toMesh(all[i], m_hull[k]); m_mat[k] = MAT_PROP_0 + (int)i; }
    MeshBuilder m;
    sail(m, {0.76f, 2.75f, 0}, {0.78f, 13.0f, 0}, {-3.55f, 2.70f, 0}, 0.55f);
    sail(m, {5.02f, 1.75f, 0}, {1.10f, 12.3f, 0}, {1.15f, 1.95f, 0.75f}, 0.70f);
    m_sails = m.build();

    // Loops keep clear of pier, marina, the coaster's berth and the island
    auto add = [&](int kind, float cx, float cz, float rx, float rz, float angle, float speed, float turn, const Vec3& tint) {
        Boat b;
        b.kind = kind; b.cx = cx; b.cz = cz; b.rx = rx; b.rz = rz; b.angle = angle; b.speed = speed; b.turn = turn; b.tint = tint;
        b.seed = cx * 0.37f + cz;
        m_boats.push_back(b);
    };
    add(0, 40.0f, 205.0f, 95.0f, 34.0f, 0.6f, 2.9f, 1.0f, {1, 1, 1});
    add(0, -40.0f, 250.0f, 120.0f, 46.0f, 2.4f, 3.2f, -1.0f, {0.92f, 0.97f, 1.04f});
    add(0, 90.0f, 290.0f, 110.0f, 60.0f, 4.4f, 2.6f, 1.0f, {1.05f, 1.0f, 0.90f});
    add(1, 20.0f, 185.0f, 130.0f, 22.0f, 1.8f, 7.5f, 1.0f, {1, 1, 1});
    add(2, 60.0f, 340.0f, 190.0f, 70.0f, 3.4f, 3.6f, -1.0f, {1, 1, 1});
    update(0.0f);
}

void Boats::destroy() {
    for (Mesh& m : m_hull) m.destroy();
    m_sails.destroy();
    m_boats.clear();
    m_wakes.clear();
}

void Boats::update(float dt) {
    m_time += dt;
    m_wakes.clear();
    for (Boat& b : m_boats) {
        // Same speed over the water everywhere on the ellipse
        const float dx = -std::sin(b.angle) * b.rx * b.turn, dz = std::cos(b.angle) * b.rz * b.turn;
        const float len = std::max(std::hypot(dx, dz), 1.0f);
        b.angle += b.turn * b.speed * dt / len;
        const float t = m_time + b.seed;
        b.yaw = std::atan2(dz, dx);
        b.pos = {b.cx + std::cos(b.angle) * b.rx, m_sea + 0.05f * std::sin(t * 0.9f), b.cz + std::sin(b.angle) * b.rz};
        // Sails lean away from a wind out of the south-west; the motor boat lifts its bow
        const float wind = std::sin(b.yaw - 0.8f);
        b.heel = b.kind == 0 ? 0.20f * wind + 0.02f * std::sin(t * 0.8f) : 0.02f * std::sin(t * 1.3f);
        m_wakes.push_back({b.pos.x, b.pos.z, b.yaw, b.speed});
    }
}

void Boats::collect(const MaterialLibrary& mats, std::vector<DrawItem>& out) const {
    for (const Boat& b : m_boats) {
        if (!m_hull[b.kind].valid()) continue;
        const float pitch = (b.kind == 1 ? 0.06f : 0.0f) + 0.012f * std::sin((m_time + b.seed) * 1.1f);
        DrawItem it;
        it.mesh = &m_hull[b.kind];
        it.model = Mat4::translation(b.pos) * Mat4::yawMatrix(b.yaw) * Mat4::rotateZ(pitch) * Mat4::rotateX(b.heel);
        it.mat = mats.get((MatId)m_mat[b.kind]);
        it.mat.color = {it.mat.color.x * b.tint.x, it.mat.color.y * b.tint.y, it.mat.color.z * b.tint.z};
        it.worldBounds = it.mesh->bounds.transformed(it.model);
        it.hasBounds = true;
        it.castShadow = it.castShadowFar = false;
        it.lodTier = 0;
        out.push_back(it);
        if (b.kind != 0) continue;
        it.mesh = &m_sails;
        it.model = it.model * Mat4::scale({1.0f, 1.0f, b.heel >= 0.0f ? 1.0f : -1.0f});      // belly to leeward
        it.mat = Material{};
        it.mat.color = {1, 1, 1};
        it.mat.roughness = 0.85f;
        it.mat.metallic = 0.0f;
        it.mat.doubleSided = true;
        it.mat.grain = -1;
        it.worldBounds = it.mesh->bounds.transformed(it.model);
        out.push_back(it);
    }
}
