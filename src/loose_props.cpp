#include "loose_props.h"
#include "prop_models.h"
#include "world.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
struct Placed { LooseKind kind; Vec3 pos; float yaw; };
std::vector<Placed>& placed() {
    static std::vector<Placed> p;
    return p;
}

struct Shape {
    const char* part;
    float mass, centre;      // height of the centre of mass above the base
    Vec3 inertia;            // kg m2 about the body axes
    float bounce, grip, radius;
    std::vector<Vec3> pts;   // contact points from the centre of mass
};

const Shape& shape(LooseKind k) {
    static const Shape s[LOOSE_KINDS] = {
        {"own_cone", 2.2f, 0.18f, {0.075f, 0.045f, 0.075f}, 0.32f, 0.70f, 0.30f,
         {{0.19f, -0.18f, 0.19f}, {-0.19f, -0.18f, 0.19f}, {0.19f, -0.18f, -0.19f}, {-0.19f, -0.18f, -0.19f},
          {0.19f, -0.14f, 0.19f}, {-0.19f, -0.14f, 0.19f}, {0.19f, -0.14f, -0.19f}, {-0.19f, -0.14f, -0.19f}, {0.0f, 0.51f, 0.0f}}},
        {"prop_cardboard_box_01", 0.9f, 0.17f, {0.022f, 0.030f, 0.022f}, 0.12f, 0.60f, 0.28f,
         {{0.25f, -0.17f, 0.19f}, {-0.25f, -0.17f, 0.19f}, {0.25f, -0.17f, -0.19f}, {-0.25f, -0.17f, -0.19f},
          {0.25f, 0.16f, 0.19f}, {-0.25f, 0.16f, 0.19f}, {0.25f, 0.16f, -0.19f}, {-0.25f, 0.16f, -0.19f}}},
        {"prop_trashbag", 4.0f, 0.22f, {0.10f, 0.10f, 0.10f}, 0.02f, 0.95f, 0.30f,
         {{0.18f, -0.22f, 0.0f}, {-0.18f, -0.22f, 0.0f}, {0.0f, -0.22f, 0.20f}, {0.0f, -0.22f, -0.20f},
          {0.23f, 0.0f, 0.0f}, {-0.23f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.25f}, {0.0f, 0.0f, -0.25f}, {0.0f, 0.33f, 0.0f}}},
    };
    return s[k];
}
}

void LooseProps::place(LooseKind kind, const Vec3& pos, float yaw) { placed().push_back({kind, pos, yaw}); }
void LooseProps::clearPlaced() { placed().clear(); }

void LooseProps::init(const World& world) {
    destroy();
    const std::vector<ModelPart>& parts = props::parts();
    for (int k = 0; k < LOOSE_KINDS; k++) {
        for (size_t i = 0; i < parts.size(); i++) {
            if (parts[i].name != shape((LooseKind)k).part) continue;
            mLook[k].mesh.emplace_back();
            models::toMesh(parts[i], mLook[k].mesh.back());
            mLook[k].part.push_back((int)i);
        }
    }
    for (const Placed& p : placed()) {
        Body b;
        b.kind = p.kind;
        b.home = p.pos;
        b.homeYaw = p.yaw;
        // Only where the ground is level and nothing stands in the way
        const SupportInfo at = world.supportInfo(p.pos.x, p.pos.z, p.pos.y + 0.6f);
        Vec3 probe{p.pos.x, at.y + 0.30f, p.pos.z}, v{0, 0, 0};
        const Vec3 before = probe;
        world.collideSphere(probe, v, 0.26f);
        if (at.normal.y < 0.985f || std::fabs(at.y - p.pos.y) > 0.6f || (probe - before).len2() > 1e-5f) continue;
        b.home.y = at.y;
        reset(b);
        mBodies.push_back(b);
    }
}

void LooseProps::destroy() {
    for (Look& l : mLook) {
        for (Mesh& m : l.mesh) m.destroy();
        l.mesh.clear();
        l.part.clear();
    }
    mBodies.clear();
}

void LooseProps::reset(Body& b) const {
    b.pos = b.home + Vec3(0.0f, shape(b.kind).centre, 0.0f);
    b.vel = b.spin = Vec3(0, 0, 0);
    const Mat4 m = Mat4::yawMatrix(b.homeYaw);
    b.axis[0] = m.transformDir({1, 0, 0});
    b.axis[1] = {0, 1, 0};
    b.axis[2] = m.transformDir({0, 0, 1});
    b.awake = b.moved = false;
    b.quiet = 0.0f;
}

void LooseProps::step(Body& b, float dt, const World& world) const {
    const Shape& s = shape(b.kind);
    auto invInertia = [&](const Vec3& t) {
        const Vec3 l{t.dot(b.axis[0]) / s.inertia.x, t.dot(b.axis[1]) / s.inertia.y, t.dot(b.axis[2]) / s.inertia.z};
        return b.axis[0] * l.x + b.axis[1] * l.y + b.axis[2] * l.z;
    };
    b.vel.y -= 9.81f * dt;
    b.vel = b.vel * (1.0f - 0.25f * dt);
    b.spin = b.spin * (1.0f - 0.9f * dt);
    b.pos += b.vel * dt;
    const float w = b.spin.len();
    if (w > 1e-4f) {
        const Vec3 n = b.spin * (1.0f / w);
        const float c = std::cos(w * dt), si = std::sin(w * dt);
        for (Vec3& a : b.axis) a = a * c + n.cross(a) * si + n * (n.dot(a) * (1.0f - c));
        b.axis[0] = b.axis[0].normalized();
        b.axis[2] = b.axis[0].cross(b.axis[1]).normalized();
        b.axis[1] = b.axis[2].cross(b.axis[0]).normalized();
    }
    // Ground under every contact point
    float deepest = 0.0f;
    for (int pass = 0; pass < 3; pass++) {
        for (const Vec3& p : s.pts) {
            const Vec3 r = b.axis[0] * p.x + b.axis[1] * p.y + b.axis[2] * p.z, at = b.pos + r;
            const float ground = world.supportHeight(at.x, at.z, b.pos.y + 0.1f);
            const float depth = ground - at.y;
            if (depth < 0.0f) continue;
            deepest = std::max(deepest, depth);
            const Vec3 n = world.supportNormal(at.x, at.z, b.pos.y + 0.1f);
            const Vec3 v = b.vel + b.spin.cross(r);
            const float vn = v.dot(n);
            if (vn >= 0.0f) continue;
            const float kn = 1.0f / s.mass + invInertia(r.cross(n)).cross(r).dot(n);
            const float jn = -(1.0f + (vn < -0.8f ? s.bounce : 0.0f)) * vn / kn;
            b.vel += n * (jn / s.mass);
            b.spin += invInertia(r.cross(n * jn));
            Vec3 t = v - n * vn;
            const float vt = t.len();
            if (vt > 1e-4f) {
                t = t * (1.0f / vt);
                const float kt = 1.0f / s.mass + invInertia(r.cross(t)).cross(r).dot(t);
                const float jt = -std::min(vt / kt, s.grip * jn);
                b.vel += t * (jt / s.mass);
                b.spin += invInertia(r.cross(t * jt));
            }
        }
    }
    if (deepest > 0.003f) b.pos.y += (deepest - 0.003f) * 0.5f;
    Vec3 body = b.pos;
    world.collideSphere(body, b.vel, 0.22f);
    b.pos.x = body.x;
    b.pos.z = body.z;
    if (b.spin.len2() > 900.0f) b.spin = b.spin.normalized() * 30.0f;
    const bool still = b.vel.len2() < 0.012f && b.spin.len2() < 0.10f && deepest > 0.0f;
    b.quiet = still ? b.quiet + dt : 0.0f;
    if (b.quiet > 0.35f || b.pos.y < b.home.y - 60.0f) b.awake = false;
}

float LooseProps::update(float dt, const World& world, const Vec3& skaterPos, const Vec3& skaterVel, int& kind) {
    float hit = 0.0f;
    dt = std::min(dt, 0.05f);
    const float speed = skaterVel.len();
    for (Body& b : mBodies) {
        const Vec3 d = b.pos - skaterPos;
        const float flat2 = d.x * d.x + d.z * d.z;
        if (flat2 > 70.0f * 70.0f) {
            if (b.moved) reset(b);
            continue;
        }
        const Shape& s = shape(b.kind);
        const float reach = s.radius + 0.30f;
        if (flat2 < reach * reach && d.y > -0.35f && d.y < 1.7f) {
            // The board catches it low, the shin a little higher
            Vec3 away = flat2 > 1e-5f ? Vec3(d.x, 0.0f, d.z) * (1.0f / std::sqrt(flat2)) : Vec3(1, 0, 0);
            if (speed > 1.0f) {
                // Glances off to whichever side it stands on; dead centre it picks one
                const Vec3 go = Vec3(skaterVel.x, 0.0f, skaterVel.z).normalized(), cross{-go.z, 0.0f, go.x};
                const float lateral = d.dot(cross), pick = std::fabs(lateral) > 0.03f ? lateral : std::sin(b.home.x * 5.1f + b.home.z * 3.7f);
                if (away.dot(go) > 0.0f) away = (go * 0.62f + cross * (pick > 0.0f ? 0.78f : -0.78f)).normalized();
            }
            const float closing = (skaterVel - b.vel).dot(away);
            if (closing > 0.15f) {
                const float side = std::sin(b.pos.x * 12.9f + b.pos.z * 7.7f + speed);
                const Vec3 dv = away * (closing * 1.15f) + Vec3(0.0f, std::min(2.6f, 0.30f * closing), 0.0f) + away.cross({0, 1, 0}) * (closing * 0.18f * side);
                const Vec3 r = away * -s.radius + Vec3(0.0f, -0.10f, 0.0f), j = dv * s.mass;
                b.vel += dv;
                const Vec3 t = r.cross(j) * 0.55f;
                b.spin += b.axis[0] * (t.dot(b.axis[0]) / s.inertia.x) + b.axis[1] * (t.dot(b.axis[1]) / s.inertia.y) + b.axis[2] * (t.dot(b.axis[2]) / s.inertia.z);
                b.awake = b.moved = true;
                b.quiet = 0.0f;
                const float force = clampf(closing / 7.0f, 0.1f, 1.0f);
                if (force > hit) {
                    hit = force;
                    kind = b.kind;
                }
            }
            b.pos += away * (std::max(0.0f, reach - std::sqrt(flat2)) * std::min(1.0f, dt * 14.0f));
            b.awake = b.moved = true;
        }
        if (!b.awake) continue;
        const int n = std::max(1, (int)std::ceil(dt / (1.0f / 240.0f)));
        for (int i = 0; i < n && b.awake; i++) step(b, dt / n, world);
    }
    return hit;
}

void LooseProps::collect(const MaterialLibrary& mats, const Vec3& eye, std::vector<DrawItem>& out) const {
    for (const Body& b : mBodies) {
        if ((b.pos - eye).len2() > 90.0f * 90.0f) continue;
        const Look& l = mLook[b.kind];
        const Vec3 base = b.pos - b.axis[1] * shape(b.kind).centre;
        for (size_t i = 0; i < l.mesh.size(); i++) {
            DrawItem d;
            d.mesh = &l.mesh[i];
            d.model = Mat4::fromBasis(b.axis[0], b.axis[1], b.axis[2], base);
            d.mat = mats.get((MatId)(MAT_PROP_0 + l.part[i]));
            d.worldBounds = {b.pos - Vec3(0.8f, 0.8f, 0.8f), b.pos + Vec3(0.8f, 0.8f, 0.8f)};
            d.hasBounds = true;
            d.lodTier = 2;
            d.castShadowFar = false;
            out.push_back(d);
        }
    }
}
