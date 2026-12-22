// People of Varnhaven: simulation and procedural bodies.
#include "crowd.h"
#include <algorithm>
#include <cmath>

namespace {
constexpr int kWalkers = 42;
constexpr int kSkaters = 9;
constexpr float kKeepRadius = 92.0f;   // people further away move to somewhere closer

// Joint position for a two-bone chain, bent towards `pole`
Vec3 bend(const Vec3& a, const Vec3& b, float l1, float l2, const Vec3& pole, Vec3& endOut) {
    Vec3 d = b - a;
    float len = d.len();
    const float maxL = (l1 + l2) * 0.999f;
    if (len < 1e-4f) { d = {0, -1, 0}; len = 1e-4f; } else d = d / len;
    len = clampf(len, std::fabs(l1 - l2) + 0.01f, maxL);
    endOut = a + d * len;
    const float x = (l1 * l1 - l2 * l2 + len * len) / (2.0f * len);
    const float h = std::sqrt(std::max(0.0f, l1 * l1 - x * x));
    Vec3 n = pole - d * pole.dot(d);
    n = (n.len2() > 1e-6f) ? n.normalized() : Vec3(1, 0, 0);
    return a + d * x + n * h;
}
} // namespace

// ---------------------------------------------------------------- setup

void Crowd::init(const World& world, unsigned seed) {
    m_rng = seed;
    static const Vec3 skins[6] = {{.90f, .73f, .62f}, {.84f, .65f, .52f}, {.72f, .52f, .39f}, {.55f, .38f, .28f}, {.40f, .27f, .20f}, {.93f, .78f, .69f}};
    static const Vec3 hairs[6] = {{.16f, .12f, .10f}, {.30f, .20f, .13f}, {.55f, .42f, .26f}, {.10f, .09f, .09f}, {.62f, .60f, .57f}, {.45f, .20f, .12f}};
    static const Vec3 tops[12] = {{.30f, .37f, .42f}, {.72f, .30f, .20f}, {.86f, .82f, .74f}, {.22f, .24f, .26f}, {.42f, .47f, .33f}, {.88f, .68f, .22f},
                                  {.24f, .40f, .46f}, {.56f, .50f, .44f}, {.62f, .66f, .68f}, {.48f, .24f, .28f}, {.36f, .32f, .44f}, {.30f, .44f, .38f}};
    static const Vec3 bottoms[7] = {{.22f, .28f, .38f}, {.16f, .16f, .18f}, {.55f, .48f, .38f}, {.34f, .34f, .36f}, {.36f, .40f, .30f}, {.44f, .52f, .60f}, {.28f, .20f, .18f}};
    static const Vec3 shoes[4] = {{.88f, .86f, .82f}, {.14f, .13f, .13f}, {.42f, .28f, .18f}, {.62f, .20f, .16f}};
    auto pickc = [&](const Vec3* a, int n) { return a[(int)(randf(m_rng) * n) % n]; };

    m_people.assign(kWalkers + kSkaters, Person{});
    for (size_t i = 0; i < m_people.size(); i++) {
        Person& p = m_people[i];
        p.skater = i >= kWalkers;
        Look& l = p.look;
        l.skin = pickc(skins, 6);
        l.hair = pickc(hairs, 6);
        l.top = pickc(tops, 12);
        l.bottom = pickc(bottoms, 7);
        l.shoe = pickc(shoes, 4);
        l.extra = pickc(tops, 12);
        l.height = randRange(m_rng, 0.91f, 1.07f);
        l.girth = randRange(m_rng, 0.90f, 1.20f);
        l.longCoat = !p.skater && randf(m_rng) < 0.32f;
        l.hat = randf(m_rng) < (p.skater ? 0.55f : 0.22f);
        l.bag = !p.skater && randf(m_rng) < 0.40f;
        l.longHair = randf(m_rng) < 0.38f;
        p.pace = p.skater ? randRange(m_rng, 3.6f, 5.6f) : randRange(m_rng, 1.05f, 1.65f);
        p.phase = randf(m_rng);
        p.idleSeed = randf(m_rng) * 20.0f;
        p.nextTrick = randRange(m_rng, 2.0f, 7.0f);
    }

    // First body defines the topology, every other body has exactly the same layout
    m_verts.clear();
    m_index.clear();
    m_recording = true;
    buildBody(m_people[0]);
    m_recording = false;
    m_vertsPerBody = m_verts.size();
    const std::vector<unsigned> one = m_index;
    for (size_t i = 1; i < m_people.size(); i++) {
        buildBody(m_people[i]);
        for (unsigned k : one) m_index.push_back(k + (unsigned)(i * m_vertsPerBody));
    }
    m_mesh.upload(m_verts, m_index, true);

    CrowdPlayer start;
    start.pos = world.spawnPos();
    for (Person& p : m_people) place(world, p, start, 8.0f, 70.0f);
}

void Crowd::destroy() { m_mesh.destroy(); }

// ---------------------------------------------------------------- finding ground

bool Crowd::walkable(const World& w, float x, float z, float refY, float& y, bool skater) const {
    if (x < World::WORLD_MIN_X + 6 || x > World::WORLD_MAX_X - 6 || z < World::WORLD_MIN_Z + 6 || z > World::WORLD_MAX_Z - 6) return false;
    const SupportInfo s = w.supportInfo(x, z, refY);
    y = s.y;
    if (s.y < -0.30f || s.onBowl || s.normal.y < 0.982f) return false;
    if (!skater && s.surf == SURF_ASPHALT) return false;
    // Not on top of a ledge, planter or bench: the ground has to go on around the feet
    const float r = skater ? 1.0f : 0.7f;
    for (int i = 0; i < 4; i++) {
        const float a = i * PI * 0.5f;
        if (std::fabs(w.supportHeight(x + std::cos(a) * r, z + std::sin(a) * r, s.y + 0.4f) - s.y) > 0.10f) return false;
    }
    return true;
}

bool Crowd::clearLine(const World& w, const Vec3& a, const Vec3& b, bool skater) const {
    const Vec3 d = b - a;
    const float len = std::hypot(d.x, d.z);
    const int n = std::max(1, (int)(len / 0.7f));
    float y = a.y;
    for (int i = 1; i <= n; i++) {
        const float t = (float)i / n;
        const SupportInfo s = w.supportInfo(a.x + d.x * t, a.z + d.z * t, y + 0.35f);
        if (std::fabs(s.y - y) > (skater ? 0.05f : 0.17f) || s.onBowl || s.normal.y < 0.94f || s.y < -0.3f) return false;
        y = s.y;
    }
    const Vec3 up(0, 0.55f, 0);
    return !w.raycast(a + up, Vec3(b.x, y, b.z) + up).hit;
}

bool Crowd::place(const World& w, Person& p, const CrowdPlayer& pl, float minDist, float maxDist) {
    Vec3 look{pl.vel.x, 0, pl.vel.z};
    const bool moving = look.len2() > 1.0f;
    if (moving) look = look.normalized();
    for (int tries = 0; tries < 10; tries++) {
        const float a = randf(m_rng) * TAU, r = randRange(m_rng, minDist, maxDist);
        const float x = pl.pos.x + std::cos(a) * r, z = pl.pos.z + std::sin(a) * r;
        // Never appear right in front of the camera
        if (p.placed && moving && r < 58.0f && look.x * std::cos(a) + look.z * std::sin(a) > 0.1f) continue;
        float y;
        if (!walkable(w, x, z, pl.pos.y + 5.0f, y, p.skater) || std::fabs(y - pl.pos.y) > 9.0f) continue;
        p.pos = {x, y, z};
        p.vel = {0, 0, 0};
        p.yaw = randf(m_rng) * TAU;
        p.placed = true;
        p.act = STAND;
        p.actTime = randRange(m_rng, 0.0f, 1.0f);
        p.air = p.airVel = 0.0f;
        return true;
    }
    return false;
}

void Crowd::chooseTarget(const World& w, Person& p) {
    for (int tries = 0; tries < 7; tries++) {
        const float spread = (tries < 3) ? 0.8f : PI;
        const float a = p.yaw + randRange(m_rng, -spread, spread);
        const float r = p.skater ? randRange(m_rng, 14.0f, 38.0f) : randRange(m_rng, 6.0f, 24.0f);
        Vec3 t{p.pos.x + std::cos(a) * r, p.pos.y, p.pos.z + std::sin(a) * r};
        float y;
        if (!walkable(w, t.x, t.z, p.pos.y + 0.6f, y, p.skater)) continue;
        t.y = y;
        if (!clearLine(w, p.pos, t, p.skater)) continue;
        p.target = t;
        p.act = WALK;
        p.actTime = 30.0f;
        return;
    }
    p.act = (!p.skater && randf(m_rng) < 0.5f) ? PHONE : STAND;
    p.actTime = randRange(m_rng, 1.5f, 5.0f);
    p.yaw = wrapAngle(p.yaw + randRange(m_rng, -1.5f, 1.5f));
}

// ---------------------------------------------------------------- behaviour

void Crowd::update(float dt, const World& world, const CrowdPlayer& player, bool enabled) {
    m_enabled = enabled;
    if (!enabled) return;
    m_time += dt;
    for (size_t i = 0; i < m_people.size(); i++) step(dt, world, m_people[i], player, i);

    m_verts.clear();
    for (const Person& p : m_people) buildBody(p);
    m_mesh.updateVertices(m_verts);
}

void Crowd::step(float dt, const World& w, Person& p, const CrowdPlayer& pl, size_t self) {
    const Vec3 toPl{pl.pos.x - p.pos.x, 0, pl.pos.z - p.pos.z};
    const float dist = toPl.len();
    if (!p.placed || dist > kKeepRadius) { place(w, p, pl, 34.0f, 82.0f); return; }

    p.actTime -= dt;
    p.cheer = std::max(0.0f, p.cheer - dt);
    p.ignore = std::max(0.0f, p.ignore - dt);
    const float plSpeed = std::hypot(pl.vel.x, pl.vel.z);

    // Is the player about to run me over?
    if (p.act != DODGE && p.act != STAGGER && !p.skater && plSpeed > 2.6f && dist < 7.0f && std::fabs(pl.pos.y - p.pos.y) < 1.8f) {
        const Vec3 dir{pl.vel.x / plSpeed, 0, pl.vel.z / plSpeed};
        const Vec3 rel{-toPl.x, 0, -toPl.z};
        const float ahead = rel.dot(dir), side = rel.x * -dir.z + rel.z * dir.x;
        if (ahead > 0.0f && ahead / plSpeed < 0.85f && std::fabs(side) < 0.95f) {
            p.act = DODGE;
            p.actTime = 0.55f;
            p.dodgeSide = side >= 0.0f ? 1.0f : -1.0f;
            p.vel = Vec3(-dir.z, 0, dir.x) * (p.dodgeSide * 2.6f);
        }
    }
    // Something to see: stop and watch, clap if it was good
    if (dist < 16.0f && dist > 2.0f && !p.skater) {
        if (pl.cheer) p.cheer = randRange(m_rng, 1.2f, 2.6f);
        if ((pl.doingTrick || pl.down) && p.ignore <= 0.0f && (p.act == WALK || p.act == STAND || p.act == PHONE)) {
            p.ignore = 6.0f;
            if (randf(m_rng) < 0.45f) { p.act = WATCH; p.actTime = randRange(m_rng, 2.5f, 6.0f); }
        }
    }

    Vec3 wish{0, 0, 0};
    switch (p.act) {
    case WALK: {
        Vec3 d{p.target.x - p.pos.x, 0, p.target.z - p.pos.z};
        const float l = d.len();
        if (l < (p.skater ? 2.5f : 0.5f) || p.actTime <= 0.0f) {
            if (!p.skater && randf(m_rng) < 0.38f) {
                p.act = randf(m_rng) < 0.45f ? PHONE : STAND;
                p.actTime = randRange(m_rng, 2.0f, 9.0f);
            } else chooseTarget(w, p);
            break;
        }
        wish = d * (p.pace / l);
        break;
    }
    case STAND: case PHONE:
        if (p.actTime <= 0.0f) chooseTarget(w, p);
        break;
    case WATCH:
        p.yaw = dampAngle(p.yaw, yawFromDir(toPl), 5.0f, dt);
        if (p.actTime <= 0.0f || dist > 26.0f) chooseTarget(w, p);
        break;
    case DODGE:
        wish = p.vel;
        p.yaw = dampAngle(p.yaw, yawFromDir(toPl), 10.0f, dt);
        if (p.actTime <= 0.0f) { p.act = WATCH; p.actTime = 1.6f; p.vel = {0, 0, 0}; }
        break;
    case STAGGER:
        wish = p.vel * std::exp(-3.0f * dt);
        if (p.actTime <= 0.0f) { p.act = WATCH; p.actTime = 2.4f; }
        break;
    }

    // Personal space
    if (p.act == WALK) {
        for (size_t k = 0; k < m_people.size(); k++) {
            if (k == self) continue;
            const Vec3 o{p.pos.x - m_people[k].pos.x, 0, p.pos.z - m_people[k].pos.z};
            const float l = o.len(), need = (p.skater || m_people[k].skater) ? 1.8f : 0.95f;
            if (l < need && l > 1e-3f) wish += o * ((need - l) / l * 1.8f);
        }
        if (p.skater && dist < 2.6f && dist > 1e-3f) wish -= toPl * ((2.6f - dist) / dist * 3.0f);
    }

    const float accel = (p.act == DODGE) ? 14.0f : (p.skater ? 1.6f : 6.0f);
    p.vel.x = dampf(p.vel.x, wish.x, accel, dt);
    p.vel.z = dampf(p.vel.z, wish.z, accel, dt);
    const float speed = std::hypot(p.vel.x, p.vel.z);
    if (p.act == WALK && speed > 0.15f) {
        const float want = yawFromDir({p.vel.x, 0, p.vel.z}), before = p.yaw;
        p.yaw = dampAngle(p.yaw, want, p.skater ? 4.0f : 6.0f, dt);
        p.lean = dampf(p.lean, clampf(wrapAngle(p.yaw - before) / std::max(dt, 1e-3f) * 0.16f, -0.35f, 0.35f), 5.0f, dt);
    } else p.lean = dampf(p.lean, 0.0f, 5.0f, dt);

    Vec3 next = p.pos + Vec3(p.vel.x, 0, p.vel.z) * dt;
    Vec3 v = p.vel;
    const WallHit hit = w.collideSphere(next, v, 0.26f);
    const SupportInfo s = w.supportInfo(next.x, next.z, p.pos.y + 0.10f);
    const bool badStep = std::fabs(s.y - p.pos.y) > (p.skater ? 0.09f : 0.24f) || s.onBowl || s.normal.y < 0.90f || s.y < -0.35f;
    if (badStep) {
        p.vel = {0, 0, 0};
        p.yaw = wrapAngle(p.yaw + PI * randRange(m_rng, 0.6f, 1.4f));
        p.act = STAND;
        p.actTime = 0.1f;
    } else {
        p.pos.x = next.x;
        p.pos.z = next.z;
        p.pos.y = dampf(p.pos.y, s.y, 18.0f, dt);
        if (hit.hit && p.act == WALK) p.actTime = std::min(p.actTime, 0.15f);
    }

    p.moving = dampf(p.moving, clampf(speed / 0.9f, 0.0f, 1.0f), 8.0f, dt);
    if (p.skater) {
        p.phase += dt / 1.05f;
        if (p.phase >= 1.0f) p.phase -= 1.0f;
        p.nextTrick -= dt;
        const bool prep = p.nextTrick < 0.35f && p.air <= 0.0f && speed > 2.5f;
        p.crouch = dampf(p.crouch, prep ? 1.0f : 0.0f, 12.0f, dt);
        if (p.nextTrick <= 0.0f && p.air <= 0.0f) {
            if (speed > 2.5f) { p.airVel = randRange(m_rng, 3.4f, 4.4f); p.air = 0.001f; p.flip = randf(m_rng) < 0.5f ? 1.0f : 0.0f; }
            p.nextTrick = randRange(m_rng, 3.0f, 9.0f);
        }
        if (p.air > 0.0f) {
            p.airVel -= 11.2f * dt;
            p.air += p.airVel * dt;
            if (p.air <= 0.0f) { p.air = 0.0f; p.crouch = 0.8f; }
        }
    } else {
        // Stride length grows with speed, so the planted foot really stands still
        const float stride = 0.62f + 0.62f * std::max(speed, 0.3f);
        p.phase += speed / stride * dt;
        p.phase -= std::floor(p.phase);
    }

    // Eyes on the player if close by
    float want = 0.0f;
    if (dist < 12.0f && p.act != PHONE) want = clampf(wrapAngle(yawFromDir(toPl) - p.yaw), -1.15f, 1.15f);
    if (std::fabs(wrapAngle(yawFromDir(toPl) - p.yaw)) > 2.1f) want = 0.0f;
    p.headYaw = dampf(p.headYaw, want, 5.0f, dt);
}

bool Crowd::collide(Vec3& pos, Vec3& vel, float radius, float& impact) {
    impact = 0.0f;
    if (!m_enabled) return false;
    for (Person& p : m_people) {
        const Vec3 d{pos.x - p.pos.x, 0, pos.z - p.pos.z};
        const float l = d.len(), need = radius + 0.24f;
        if (l >= need || pos.y > p.pos.y + 1.55f * p.look.height || pos.y < p.pos.y - 1.2f) continue;
        const Vec3 n = l > 1e-3f ? d / l : Vec3(1, 0, 0);
        const float closing = -(vel - p.vel).dot(n);
        pos += n * (need - l);
        if (closing > 0.0f) {
            vel += n * (closing * 0.75f);
            if (closing > 1.2f) {
                p.act = STAGGER;
                p.actTime = 0.9f;
                p.vel = n * (-std::min(closing * 0.6f, 4.0f));
            }
            impact = std::max(impact, closing);
        }
        return true;
    }
    return false;
}

void Crowd::collect(const MaterialLibrary& mats, std::vector<DrawItem>& out) const {
    if (!m_enabled || !m_mesh.valid()) return;
    DrawItem it;
    it.mesh = &m_mesh;
    it.model = Mat4::identity();
    it.mat.albedoTex = mats.whiteTex;
    it.mat.normalTex = mats.flatNormTex;
    it.mat.ormTex = 0;
    it.mat.color = {1, 1, 1};
    it.mat.roughness = 0.86f;
    it.mat.metallic = 0.0f;
    it.worldBounds = m_mesh.bounds;
    it.hasBounds = false;
    it.castShadow = true;
    it.castShadowFar = true;
    out.push_back(it);
}

// ---------------------------------------------------------------- bodies

void Crowd::ring(const Vec3& c, const Vec3& u, const Vec3& v, float ru, float rv, int n, const Vec3& color, float slope, float ao) {
    const Vec3 axis = u.cross(v);
    for (int i = 0; i < n; i++) {
        const float a = (float)i / n * TAU, ca = std::cos(a), sa = std::sin(a);
        Vertex vt;
        vt.pos = c + u * (ca * ru) + v * (sa * rv);
        vt.norm = (u * (ca * std::max(rv, 0.001f)) + v * (sa * std::max(ru, 0.001f))).normalized() + axis * slope;
        vt.norm = vt.norm.normalized();
        vt.uv = {(float)i / n, 0.0f};
        vt.col = Vec4(color.x, color.y, color.z, ao);
        vt.tangent = Vec4(axis.x, axis.y, axis.z, 1.0f);
        m_verts.push_back(vt);
    }
    m_partRings++;
}

void Crowd::endPart(int n) {
    if (!m_recording) return;
    for (int r = 0; r + 1 < m_partRings; r++) {
        for (int i = 0; i < n; i++) {
            const unsigned a = m_partStart + r * n + i, b = m_partStart + r * n + (i + 1) % n;
            const unsigned c = b + n, d = a + n;
            m_index.insert(m_index.end(), {a, b, c, a, c, d});
        }
    }
}

void Crowd::limb(const Vec3& a, const Vec3& mid, const Vec3& b, float ra, float rm, float rb, int n,
                 const Vec3& cA, const Vec3& cB, const Vec3& hint) {
    beginPart();
    auto frame = [&](Vec3 d, Vec3& u, Vec3& v) {
        d = d.normalized();
        v = d.cross(hint);
        v = (v.len2() > 1e-6f) ? v.normalized() : Vec3(0, 0, 1);
        u = v.cross(d).normalized();
        // u x v has to point along d
        if (u.cross(v).dot(d) < 0.0f) v = -v;
    };
    Vec3 u, v;
    const Vec3 d1 = mid - a, d2 = b - mid;
    frame(d1, u, v);
    ring(a - d1.normalized() * ra * 0.5f, u, v, ra * 0.45f, ra * 0.45f, n, cA, -0.7f);
    ring(a, u, v, ra, ra, n, cA);
    ring(a.lerp(mid, 0.55f), u, v, lerpf(ra, rm, 0.5f), lerpf(ra, rm, 0.5f), n, cA);
    frame(d1.normalized() + d2.normalized(), u, v);
    ring(mid, u, v, rm, rm, n, cB);
    frame(d2, u, v);
    ring(mid.lerp(b, 0.45f), u, v, lerpf(rm, rb, 0.35f), lerpf(rm, rb, 0.35f), n, cB);
    ring(b, u, v, rb, rb, n, cB, 0.0f, 0.85f);
    ring(b + d2.normalized() * 0.012f, u, v, rb * 0.3f, rb * 0.3f, n, cB, 0.8f, 0.7f);
    endPart(n);
}

void Crowd::buildBody(const Person& p) {
    const Look& L = p.look;
    const float H = L.height, G = L.girth;
    const Vec3 up(0, 1, 0);
    const Vec3 F = fwdFromYaw(p.yaw), R = rightFromYaw(p.yaw);
    const float t = m_time + p.idleSeed;
    const float mv = p.moving;

    // ---- pose ----
    Vec3 pelvis, chest, head, faceF = fwdFromYaw(p.yaw + p.headYaw);
    Vec3 foot[2], toe[2], hand[2], kneePole = F, elbowPole[2];
    Vec3 bodyF = F, bodyR = R;       // direction the chest points
    float hip = 0.90f * H;
    const float thigh = 0.445f * H, shin = 0.435f * H, uarm = 0.285f * H, farm = 0.255f * H;
    float pitch = 0.04f;

    if (p.skater) {
        const float deck = 0.12f + p.air;
        const bool pushing = p.air <= 0.0f && p.crouch < 0.2f && mv > 0.5f && p.phase < 0.62f && p.nextTrick > 0.7f;
        const float side = 1.12f; // chest turned to the side
        bodyF = (F * std::cos(side) + R * std::sin(side)).normalized();
        bodyR = bodyF.cross(up).normalized();
        const float tuck = p.air > 0.0f ? clampf(p.air * 0.45f, 0.0f, 0.24f) : 0.0f;
        hip = (0.80f - p.crouch * 0.24f - tuck) * H;
        const Vec3 base = p.pos + up * deck;
        pelvis = base + up * hip + R * (p.lean * 0.35f);
        foot[0] = base + F * 0.20f;              // front (left)
        foot[1] = base - F * 0.22f;
        toe[0] = (F * 0.45f + bodyF).normalized();
        toe[1] = bodyF;
        if (pushing) {
            const float u = p.phase / 0.62f;
            const float x = u < 0.35f ? lerpf(-0.22f, 0.32f, smoothstep(0, .35f, u)) : lerpf(0.32f, -0.52f, (u - 0.35f) / 0.65f);
            const float lift = u < 0.35f ? 0.12f * std::sin(u / 0.35f * PI) + 0.04f : 0.05f * smoothstep(0.85f, 1.0f, u);
            foot[1] = p.pos + F * x + R * 0.20f + up * (0.07f + lift);
            toe[1] = F;
            toe[0] = (F * 1.2f + bodyF * 0.3f).normalized();
            bodyF = (bodyF + F * 1.6f).normalized();
            bodyR = bodyF.cross(up).normalized();
            pelvis += F * 0.10f - up * 0.05f;
            pitch = 0.32f;
        } else pitch = 0.14f + p.crouch * 0.35f;
        kneePole = bodyF;
        const float flail = p.air > 0.0f ? 0.18f : 0.0f;
        for (int k = 0; k < 2; k++) {
            const float s = k == 0 ? -1.0f : 1.0f;
            hand[k] = pelvis + bodyR * (s * (0.42f + flail)) + up * (0.03f + flail * 1.6f + 0.05f * std::sin(t * 1.7f + k * 2.0f)) + bodyF * 0.12f;
            elbowPole[k] = up * 0.5f + bodyR * s - bodyF * 0.5f;
        }
    } else {
        const float stride = 0.62f + 0.62f * std::max(std::hypot(p.vel.x, p.vel.z), 0.3f);
        const float S = stride * 0.60f * mv;
        const float bob = 0.022f * std::cos(p.phase * TAU * 2.0f) * mv;
        const float sway = 0.018f * std::sin(p.phase * TAU) * mv + 0.012f * std::sin(t * 0.7f) * (1.0f - mv);
        pelvis = p.pos + up * (hip - 0.015f * mv + bob) + R * sway;
        for (int k = 0; k < 2; k++) {
            const float s = k == 0 ? -1.0f : 1.0f;
            float u = p.phase + (k ? 0.5f : 0.0f);
            u -= std::floor(u);
            float x, lift = 0.0f, pt = 0.0f;
            if (u < 0.6f) {
                x = S * (0.5f - u / 0.6f);
                pt = -0.35f * smoothstep(0.42f, 0.6f, u);
            } else {
                const float q = (u - 0.6f) / 0.4f;
                x = S * (-0.5f + smoothstep(0, 1, q));
                lift = 0.10f * std::sin(q * PI);
                pt = lerpf(-0.35f, 0.28f, q);
            }
            const float stand = (1.0f - mv) * (k ? 0.04f : -0.03f);
            foot[k] = p.pos + F * (x + stand) + R * (s * 0.088f) + up * (0.078f * H + lift * mv);
            toe[k] = (F + up * (pt * mv)).normalized();
            const float sw = -std::sin(p.phase * TAU + (k ? PI : 0.0f) + 1.0f) * 0.26f * mv;
            hand[k] = pelvis + R * (s * (0.245f + 0.02f * G)) - up * (0.10f - std::fabs(sw) * 0.12f) + F * (sw + 0.045f);
            elbowPole[k] = -F + R * (s * 0.35f);
        }
        pitch = 0.03f + 0.05f * mv;
        if (p.act == PHONE) {
            hand[1] = pelvis + up * (0.36f * H) + F * 0.30f + R * 0.06f;
            elbowPole[1] = -up + R * 0.5f;
            faceF = (F - up * 0.75f).normalized();
        }
        if (p.cheer > 0.0f) {
            // Clapping, the hands meet in front of the chest
            const float c = 0.5f + 0.5f * std::sin(t * 17.0f);
            for (int k = 0; k < 2; k++) {
                const float s = k == 0 ? -1.0f : 1.0f;
                hand[k] = pelvis + up * (0.50f * H) + F * 0.33f + R * (s * (0.03f + 0.14f * c));
                elbowPole[k] = -up * 0.8f + R * s;
            }
        }
        if (p.act == DODGE || p.act == STAGGER) {
            const float k0 = clampf(p.actTime * 3.0f, 0.0f, 1.0f);
            pitch = -0.22f * k0;
            for (int k = 0; k < 2; k++) {
                const float s = k == 0 ? -1.0f : 1.0f;
                hand[k] = hand[k].lerp(pelvis + up * (0.52f * H) + F * 0.28f + R * (s * 0.34f), k0);
                elbowPole[k] = -up + R * s;
            }
        }
    }

    const Vec3 spine = (up + bodyF * pitch + R * (p.lean * 0.7f)).normalized();
    const Vec3 bR = bodyF.cross(spine).normalized();
    const Vec3 bF = spine.cross(bR).normalized();
    chest = pelvis + spine * (0.40f * H);
    const Vec3 neck = pelvis + spine * (0.555f * H);
    head = neck + (spine * 0.6f + up * 0.4f).normalized() * (0.125f * H) + bF * 0.012f;

    // ---- legs, shoes ----
    for (int k = 0; k < 2; k++) {
        const float s = k == 0 ? -1.0f : 1.0f;
        const Vec3 hipJ = pelvis + bR * (s * 0.088f * G) - spine * 0.02f;
        Vec3 ank;
        const Vec3 knee = bend(hipJ, foot[k], thigh, shin, kneePole + bR * (s * 0.12f), ank);
        limb(hipJ, knee, ank, 0.083f * G, 0.060f * G, 0.054f, 8, L.bottom, L.bottom, bF);

        const Vec3 tf = toe[k];
        Vec3 tr = tf.cross(up).normalized();
        const Vec3 tu = tr.cross(tf).normalized();
        beginPart(); // shoe: heel to toe
        const Vec3 h0 = ank - tu * 0.035f - tf * 0.060f;
        ring(h0, tu, tr, 0.012f, 0.012f, 8, L.shoe, -0.8f, 0.8f);
        ring(h0 + tf * 0.012f, tu, tr, 0.042f, 0.036f, 8, L.shoe, -0.2f, 0.9f);
        ring(h0 + tf * 0.110f, tu, tr, 0.040f, 0.042f, 8, L.shoe);
        ring(h0 + tf * 0.195f - tu * 0.010f, tu, tr, 0.027f, 0.043f, 8, L.shoe, 0.2f);
        ring(h0 + tf * 0.235f - tu * 0.016f, tu, tr, 0.010f, 0.020f, 8, L.shoe, 0.8f);
        endPart(8);
    }

    // ---- trunk ----
    const Vec3 topDark = L.top * 0.92f;
    beginPart();
    const float hem = L.longCoat ? 0.40f * H : 0.07f;
    const Vec3 sR = bR * -1.0f; // bF x sR = spine
    // A coat opens as far as the legs swing under it
    Vec3 kneeMid = (foot[0] + foot[1]) * 0.5f;
    const float spread = L.longCoat ? std::min(std::fabs((foot[0] - foot[1]).dot(bF)) * 0.34f, 0.16f) : 0.0f;
    const Vec3 hemC = pelvis - spine * hem + bF * ((kneeMid - pelvis).dot(bF) * (L.longCoat ? 0.3f : 0.0f));
    ring(hemC, bF, sR, 0.01f, 0.01f, 10, L.bottom, 0, 0.5f);
    ring(hemC, bF, sR, (L.longCoat ? 0.165f : 0.118f) * G + spread, (L.longCoat ? 0.200f : 0.166f) * G, 10, topDark, 0, 0.8f);
    ring(pelvis + spine * 0.02f, bF, sR, 0.124f * G + spread * 0.35f, 0.170f * G, 10, L.top);
    ring(pelvis + spine * (0.19f * H), bF, sR, 0.103f * G, 0.148f * G, 10, L.top);
    ring(chest - spine * 0.03f, bF, sR, 0.118f * G, 0.170f * G, 10, L.top);
    ring(chest + spine * (0.066f * H), bF, sR, 0.104f * G, 0.176f * G, 10, L.top, 0.35f);
    ring(neck - spine * 0.034f, bF, sR, 0.074f, 0.098f, 10, topDark, 0.7f);
    ring(neck, bF, sR, 0.046f, 0.048f, 10, L.skin, 0.1f, 0.75f);
    ring(neck + spine * 0.07f, bF, sR, 0.044f, 0.045f, 10, L.skin, 0.0f, 0.85f);
    endPart(10);

    // ---- arms, hands ----
    for (int k = 0; k < 2; k++) {
        const float s = k == 0 ? -1.0f : 1.0f;
        const Vec3 sh = chest + spine * (0.052f * H) + bR * (s * 0.160f * G);
        Vec3 wr;
        const Vec3 el = bend(sh, hand[k], uarm, farm, elbowPole[k], wr);
        limb(sh, el, wr, 0.064f * G, 0.047f * G, 0.036f, 7, L.top, L.top, bF);
        beginPart();
        const Vec3 hd = (wr - el).normalized();
        Vec3 hu = hd.cross(bR);
        hu = hu.len2() > 1e-5f ? hu.normalized() : bF;
        const Vec3 hv = hd.cross(hu).normalized();
        ring(wr, hu, hv, 0.024f, 0.020f, 6, L.skin, -0.1f);
        ring(wr + hd * 0.055f, hu, hv, 0.036f, 0.018f, 6, L.skin);
        ring(wr + hd * 0.115f, hu, hv, 0.024f, 0.014f, 6, L.skin, 0.2f);
        ring(wr + hd * 0.145f, hu, hv, 0.006f, 0.005f, 6, L.skin, 0.8f);
        endPart(6);
    }

    // ---- head and hair ----
    const Vec3 fF = (faceF - spine * faceF.dot(spine) * 0.3f).normalized();
    const Vec3 fR = fF.cross(up).normalized() * -1.0f;
    const Vec3 fU = fF.cross(fR).normalized();
    const float hr = 0.105f * (0.95f + 0.05f * H);
    beginPart();
    static const float hy[8] = {-1.12f, -1.02f, -0.72f, -0.30f, 0.15f, 0.58f, 0.90f, 1.05f};
    static const float hx[8] = {0.05f, 0.42f, 0.72f, 0.88f, 0.94f, 0.78f, 0.45f, 0.05f};
    for (int i = 0; i < 8; i++) {
        const Vec3 jaw = fF * (i < 3 ? 0.020f : 0.0f);
        ring(head + fU * (hy[i] * hr * 1.18f) + jaw, fF, fR, hx[i] * hr, hx[i] * hr * 0.82f, 10, L.skin, hy[i] * 0.7f, i < 2 ? 0.75f : 1.0f);
    }
    endPart(10);
    beginPart(); // nose
    ring(head + fF * hr * 0.86f + fU * 0.022f, fU, fR * -1.0f, 0.006f, 0.006f, 6, L.skin);
    ring(head + fF * hr * 0.98f - fU * 0.012f, fU, fR * -1.0f, 0.013f, 0.012f, 6, L.skin, 0.3f);
    ring(head + fF * hr * 1.10f - fU * 0.018f, fU, fR * -1.0f, 0.003f, 0.004f, 6, L.skin, 0.9f);
    endPart(6);
    for (int e = 0; e < 2; e++) { // eyes
        const Vec3 ec = head + fU * 0.016f + fF * (hr * 0.845f) + fR * ((e ? 1.0f : -1.0f) * hr * 0.34f);
        beginPart();
        ring(ec, fU, fR * -1.0f, 0.0085f, 0.0125f, 6, Vec3(0.17f, 0.13f, 0.12f));
        ring(ec + fF * 0.011f, fU, fR * -1.0f, 0.0070f, 0.0105f, 6, Vec3(0.12f, 0.09f, 0.09f), 0.5f);
        ring(ec + fF * 0.013f, fU, fR * -1.0f, 0.001f, 0.001f, 6, Vec3(0.12f, 0.09f, 0.09f), 1.0f);
        endPart(6);
    }
    beginPart(); // hair, or a cap
    const Vec3 hc = L.hat ? L.extra : L.hair;
    const float drop = (L.longHair && !L.hat) ? 0.19f : 0.045f;
    const Vec3 back = fF * -0.020f;
    ring(head + back * 2.2f - fU * drop, fF, fR, hr * 0.55f, hr * 0.78f, 10, L.hair * 0.8f, -0.3f, 0.8f);
    ring(head + back * 1.7f + fU * 0.010f, fF, fR, hr * 0.92f, hr * 0.92f, 10, L.hair);
    ring(head + back * 0.6f + fU * (hr * 0.62f), fF, fR, hr * (L.hat ? 1.06f : 0.98f), hr * 0.92f, 10, hc, 0.2f);
    ring(head + back * 0.5f + fU * (hr * 1.02f), fF, fR, hr * 0.74f, hr * 0.68f, 10, hc, 0.9f);
    ring(head + back * 0.5f + fU * (hr * 1.26f), fF, fR, hr * 0.08f, hr * 0.08f, 10, hc, 2.5f);
    endPart(10);
    beginPart(); // brim
    const float bz = L.hat ? 1.0f : 0.0f;
    ring(head + fF * hr * 0.55f + fU * hr * 0.66f, fU, fR * -1.0f, 0.010f * bz, hr * 0.80f * bz, 6, L.extra * 0.8f);
    ring(head + fF * hr * 1.55f + fU * hr * 0.58f, fU, fR * -1.0f, 0.007f * bz, hr * 0.62f * bz, 6, L.extra * 0.8f);
    ring(head + fF * hr * 1.62f + fU * hr * 0.58f, fU, fR * -1.0f, 0.001f * bz, hr * 0.4f * bz, 6, L.extra * 0.8f, 0.8f);
    endPart(6);

    // ---- bag on the back, or the phone, or the board ----
    beginPart();
    const float bg = L.bag ? 1.0f : 0.0f;
    const Vec3 bc = chest - bF * (0.165f * G) - spine * 0.13f;
    ring(bc - spine * 0.17f, bF, sR, 0.012f * bg, 0.02f * bg, 8, L.extra, -0.8f);
    ring(bc - spine * 0.15f, bF, sR, 0.070f * bg, 0.125f * bg, 8, L.extra);
    ring(bc + spine * 0.12f, bF, sR, 0.062f * bg, 0.118f * bg, 8, L.extra);
    ring(bc + spine * 0.18f, bF, sR, 0.012f * bg, 0.04f * bg, 8, L.extra, 0.8f);
    endPart(8);

    const float bd = p.skater ? 1.0f : 0.0f;
    const Vec3 deckC = p.pos + up * (0.105f + p.air);
    const float roll = (p.flip > 0.5f && p.air > 0.05f) ? clampf(0.5f - p.airVel / 8.0f, 0.0f, 1.0f) * TAU : 0.0f;
    const Vec3 dU = up * std::cos(roll) + R * std::sin(roll), dR = F.cross(dU).normalized();
    beginPart();
    const float dx[6] = {-0.41f, -0.40f, -0.27f, 0.27f, 0.40f, 0.41f}, dw[6] = {0.02f, 0.075f, 0.100f, 0.100f, 0.075f, 0.02f}, dy[6] = {0.045f, 0.042f, 0.0f, 0.0f, 0.042f, 0.045f};
    for (int i = 0; i < 6; i++)
        ring(deckC + F * (dx[i] * bd) + dU * (dy[i] * bd), dU, dR, 0.008f * bd, dw[i] * bd, 8, Vec3(0.16f, 0.15f, 0.15f));
    endPart(8);
    for (int a = 0; a < 2; a++) {
        const Vec3 ax = deckC + F * ((a ? -0.18f : 0.18f) * bd) - dU * (0.052f * bd);
        beginPart();
        const float wx[4] = {-0.105f, -0.070f, 0.070f, 0.105f};
        for (int i = 0; i < 4; i++) {
            const float r = ((i == 0 || i == 3) ? 0.026f : 0.026f) * bd;
            ring(ax + dR * (wx[i] * bd), F, dU, r, r, 8, Vec3(0.86f, 0.83f, 0.76f));
        }
        endPart(8);
    }
}
