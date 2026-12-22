// People of Varnhaven: simulation and procedural bodies.
#include "crowd.h"
#include "geom.h"
#include "skeleton.h"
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
    static const Vec3 hairs[6] = {{.16f, .12f, .10f}, {.30f, .20f, .13f}, {.52f, .40f, .26f}, {.10f, .09f, .09f}, {.46f, .45f, .43f}, {.36f, .21f, .14f}};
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
        static const Vec3 bags[6] = {{.30f, .20f, .13f}, {.13f, .13f, .14f}, {.45f, .32f, .20f}, {.22f, .26f, .22f}, {.52f, .47f, .38f}, {.36f, .13f, .12f}};
        l.extra = pickc(bags, 6);
        l.height = randRange(m_rng, 0.91f, 1.07f);
        p.style = (int)(randf(m_rng) * 4.0f);
        // Skaters wear hoodie or T-shirt, everybody else anything
        static const int skaterKind[3] = {0, 1, 3};
        p.kind = p.skater ? skaterKind[(int)(randf(m_rng) * 3.0f) % 3] : (int)(i % KINDS);
        p.woman = p.kind >= 3;
        if (p.woman) l.height *= 0.955f;
        p.pace = p.skater ? randRange(m_rng, 3.6f, 5.6f) : randRange(m_rng, 1.05f, 1.65f);
        p.phase = randf(m_rng);
        p.idleSeed = randf(m_rng) * 20.0f;
        p.nextTrick = randRange(m_rng, 2.0f, 7.0f);
        p.step = randRange(m_rng, 0.90f, 1.12f);
        p.spring = randRange(m_rng, 0.6f, 1.5f);
        p.swing = randRange(m_rng, 0.55f, 1.35f);
        p.hips = randRange(m_rng, 0.7f, 1.2f) * (p.woman ? 1.5f : 0.8f);
        p.twist = randRange(m_rng, 0.6f, 1.4f);
        p.stoop = randRange(m_rng, -0.02f, 0.12f);
        p.splay = randRange(m_rng, 0.02f, 0.26f);
        // Every fourth sits down where there is a bench; of the others every third pair belongs together
        if (!p.skater) {
            p.sitter = i % 4 == 3;
            if (i % 6 == 1 || i % 12 == 5) p.mate = (int)i - 1;
            if (p.mate >= 0) {
                p.sitter = false;
                m_people[(size_t)p.mate].sitter = false;
                m_people[(size_t)p.mate].mate = (int)i;
                p.pace = m_people[(size_t)p.mate].pace;
            }
        }
    }

    std::vector<ModelPart> parts;
    models::load("people", parts);
    static const char* names[KINDS] = {"m1", "m2", "m3", "f1", "f2"};
    for (int k = 0; k < KINDS; k++) {
        for (int l = 0; l < 3; l++)
            if (const ModelPart* p = models::find(parts, (std::string(names[k]) + "_" + std::to_string(l)).c_str())) m_kinds[(size_t)k].parts[l] = *p;
        m_kinds[(size_t)k].mat = models::material(std::string("p_") + names[k], std::string("p_") + names[k]);
    }
    Mat4 bind[BONE_TOTAL];
    computeBindPose(bind);
    for (int b = 0; b < BONE_TOTAL; b++) m_invBind[b] = bind[b].inverse();
    {
        MeshBuilder b;      // phone: +X out of the back of the hand like the hand bone, +Y along the fingers
        b.setColor({0.10f, 0.10f, 0.11f}, 1.0f);
        b.box({0, 0, 0}, {0.0045f, 0.074f, 0.036f});
        b.setColor({0.55f, 0.72f, 0.85f}, 1.0f);
        b.box({-0.0042f, 0, 0}, {0.0008f, 0.068f, 0.032f});
        m_phone = b.build();
        MeshBuilder c;      // paper cup with a sleeve and lid, standing on y = 0
        c.setColor({0.93f, 0.91f, 0.86f}, 1.0f);
        c.cylinderTaper({0, 0, 0}, {0, 0.098f, 0}, 0.029f, 0.040f, 14, true);
        c.setColor({0.45f, 0.31f, 0.20f}, 1.0f);
        c.cylinderTaper({0, 0.030f, 0}, {0, 0.072f, 0}, 0.0338f, 0.0384f, 14, false);
        c.setColor({0.16f, 0.15f, 0.15f}, 1.0f);
        c.cylinderTaper({0, 0.096f, 0}, {0, 0.108f, 0}, 0.0425f, 0.038f, 14, true);
        m_cup = c.build();
        m_thingMat = Material{};
        m_thingMat.color = {1, 1, 1};
        m_thingMat.roughness = 0.42f;
        m_thingMat.metallic = 0.0f;
        m_thingMat.grain = -1;
    }
    models::load("board", parts);
    auto mesh = [&](const char* n, Mesh& m) { if (const ModelPart* p = models::find(parts, n)) models::toMesh(*p, m); };
    mesh("deck", m_deck);
    mesh("truck_base", m_truck[0]);
    mesh("truck_hanger", m_truck[1]);
    mesh("truck_bush", m_truck[2]);
    mesh("wheel", m_wheel);
    for (int d = 0; d < 4; d++) m_deckMat[d] = models::material("deck" + std::to_string(d), "deck");
    m_truckMat = models::material("truck", "truck");
    m_wheelMat = models::material("wheel0", "wheel");

    CrowdPlayer start;
    start.pos = world.spawnPos();
    for (Person& p : m_people) place(world, p, start, 8.0f, 70.0f);
}

void Crowd::destroy() {
    for (Kind& k : m_kinds) k.mesh.destroy();
    for (Mesh* m : {&m_deck, &m_truck[0], &m_truck[1], &m_truck[2], &m_wheel, &m_phone, &m_cup}) m->destroy();
}

// ---------------------------------------------------------------- finding ground

bool Crowd::walkable(const World& w, float x, float z, float refY, float& y, bool skater) const {
    if (x < World::WORLD_MIN_X + 6 || x > World::WORLD_MAX_X - 6 || z < World::WORLD_MIN_Z + 6 || z > World::WORLD_MAX_Z - 6) return false;
    for (const Vec4& b : w.basins()) if (x > b.x && x < b.z && z > b.y && z < b.w) return false;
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
        const float t = (float)i / n, px = a.x + d.x * t, pz = a.z + d.z * t;
        for (const Vec4& r : w.basins()) if (px > r.x && px < r.z && pz > r.y && pz < r.w) return false;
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
    p.seat = -1;
    if (p.sitter && !w.seats().empty()) {
        for (int tries = 0; tries < 40; tries++) {
            const int k = (int)(randf(m_rng) * w.seats().size()) % (int)w.seats().size();
            const World::Seat& s = w.seats()[(size_t)k];
            const float dx = s.foot.x - pl.pos.x, dz = s.foot.z - pl.pos.z, r = std::hypot(dx, dz);
            if (r < minDist || r > std::max(maxDist, 60.0f)) continue;
            if (p.placed && moving && r < 50.0f && (look.x * dx + look.z * dz) / r > 0.1f) continue;
            bool taken = false;
            for (const Person& q : m_people) taken |= &q != &p && q.placed && q.seat == k;
            if (taken) continue;
            p.pos = s.foot;
            p.table = s.table;
            p.vel = {0, 0, 0};
            p.yaw = s.yaw;
            p.placed = true;
            p.seat = k;
            p.act = SIT;
            p.actTime = 1.0e9f;
            p.air = p.airVel = 0.0f;
            return true;
        }
    }
    // The second one of a pair turns up beside the first
    if (p.mate >= 0 && &p > &m_people[(size_t)p.mate] && m_people[(size_t)p.mate].placed) {
        const Person& q = m_people[(size_t)p.mate];
        const Vec3 at = q.pos + rightFromYaw(q.yaw) * 0.75f;
        const float r = (at - pl.pos).len();
        float y;
        if (r > minDist && r < maxDist * 1.2f && walkable(w, at.x, at.z, q.pos.y + 0.6f, y, false)) {
            p.pos = {at.x, y, at.z};
            p.vel = {0, 0, 0};
            p.yaw = q.yaw;
            p.placed = true;
            p.act = STAND;
            p.actTime = 0.2f;
            return true;
        }
    }
    for (int tries = 0; tries < 10; tries++) {
        const float a = randf(m_rng) * TAU, r = randRange(m_rng, minDist, maxDist);
        const float x = pl.pos.x + std::cos(a) * r, z = pl.pos.z + std::sin(a) * r;
        // Never appear right in front of the camera
        if (p.placed && moving && r < 58.0f && look.x * std::cos(a) + look.z * std::sin(a) > 0.1f) continue;
        float y;
        if (!walkable(w, x, z, pl.pos.y + 5.0f, y, p.skater) || std::fabs(y - pl.pos.y) > 9.0f) continue;
        // Somewhere one can walk away from: not a fountain, a roof or the slot behind a wall
        int ways = 0;
        for (int k = 0; k < 8; k++) {
            const float b = k * PI * 0.25f;
            if (clearLine(w, {x, y, z}, {x + std::cos(b) * 7.0f, y, z + std::sin(b) * 7.0f}, false)) ways++;
        }
        if (ways < 3) continue;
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
    // Nobody stops with the nose against a wall
    const Vec3 eye = p.pos + Vec3(0, 1.2f, 0);
    float turn = 1.5f;
    for (int tries = 0; tries < 8; tries++, turn += 0.3f) {
        const float yaw = wrapAngle(p.yaw + randRange(m_rng, -turn, turn));
        if (tries < 7 && w.raycast(eye, eye + fwdFromYaw(yaw) * 2.6f).hit) continue;
        p.yaw = yaw;
        break;
    }
}

// ---------------------------------------------------------------- behaviour

void Crowd::update(float dt, const World& world, const CrowdPlayer& player, bool enabled) {
    m_enabled = enabled;
    if (!enabled) return;
    m_time += dt;
    for (size_t i = 0; i < m_people.size(); i++) step(dt, world, m_people[i], player, i);

    rebuild(player);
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
    if (p.act == SIT && plSpeed > 1.8f && dist < 2.6f && std::fabs(pl.pos.y - p.pos.y) < 1.6f) {
        // Somebody grinds my bench: up and away
        p.act = DODGE;
        p.actTime = 0.7f;
        p.seat = -1;
        p.vel = fwdFromYaw(p.yaw) * 2.3f;
    }
    const Person* friendly = nullptr;
    if (p.mate >= 0) {
        const Person& q = m_people[(size_t)p.mate];
        if (q.placed && (q.pos - p.pos).len2() < 12.0f * 12.0f && (q.act == WALK || q.act == STAND || q.act == PHONE || q.act == CHAT)) friendly = &q;
    }
    const bool second = p.mate >= 0 && p.mate < (int)self;
    if (p.act != SIT && p.act != DODGE && p.act != STAGGER && !p.skater && plSpeed > 2.6f && dist < 7.0f && std::fabs(pl.pos.y - p.pos.y) < 1.8f) {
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
        if ((pl.doingTrick || pl.down) && p.ignore <= 0.0f && (p.act == WALK || p.act == STAND || p.act == PHONE || p.act == CHAT)) {
            p.ignore = 6.0f;
            if (randf(m_rng) < 0.45f) { p.act = WATCH; p.actTime = randRange(m_rng, 2.5f, 6.0f); }
        }
    }

    Vec3 wish{0, 0, 0};
    if (second && friendly && (p.act == WALK || p.act == STAND || p.act == PHONE || p.act == CHAT)) {
        // Keep beside the other one; when that one stops, turn and talk
        const Person& q = *friendly;
        if (q.act == WALK) {
            const Vec3 side = rightFromYaw(q.yaw), a = q.pos + side * 0.72f, b = q.pos - side * 0.72f;
            const Vec3 to = (a - p.pos).len2() < (b - p.pos).len2() ? a : b;
            const Vec3 d{to.x - p.pos.x, 0, to.z - p.pos.z};
            p.act = WALK;
            p.actTime = 5.0f;
            wish = q.vel + d * 1.6f;
            if (wish.len() > 2.4f) wish = wish.normalized() * 2.4f;
        } else {
            const Vec3 d{q.pos.x - p.pos.x, 0, q.pos.z - p.pos.z};
            const float l = std::max(d.len(), 0.01f);
            if (l > 1.05f) { p.act = WALK; p.actTime = 5.0f; wish = d * (p.pace / l); }
            else { p.act = CHAT; p.yaw = dampAngle(p.yaw, yawFromDir(d), 5.0f, dt); }
        }
    } else
    switch (p.act) {
    case WALK: {
        Vec3 d{p.target.x - p.pos.x, 0, p.target.z - p.pos.z};
        const float l = d.len();
        if (l < (p.skater ? 2.5f : 0.5f) || p.actTime <= 0.0f) {
            if (friendly && randf(m_rng) < 0.6f) {
                p.act = CHAT;
                p.actTime = randRange(m_rng, 7.0f, 20.0f);
            } else if (!p.skater && randf(m_rng) < 0.38f) {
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
    case CHAT:
        if (friendly) p.yaw = dampAngle(p.yaw, yawFromDir({friendly->pos.x - p.pos.x, 0, friendly->pos.z - p.pos.z}), 5.0f, dt);
        if (p.actTime <= 0.0f || !friendly) chooseTarget(w, p);
        break;
    case SIT:
        p.vel = {0, 0, 0};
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
            const float l = o.len(), need = (p.skater || m_people[k].skater) ? 1.8f : ((int)k == p.mate ? 0.60f : 0.95f);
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

    if (p.act == SIT) {
        p.moving = 0.0f;
        const float gaze = dist < 11.0f ? clampf(wrapAngle(yawFromDir(toPl) - p.yaw), -1.0f, 1.0f) : 0.35f * std::sin((m_time + p.idleSeed) * 0.31f);
        p.headYaw = dampf(p.headYaw, gaze, 3.0f, dt);
        return;
    }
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
        p.phase += speed / strideOf(p, speed) * dt;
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
    (void)mats;
    if (!m_enabled) return;
    for (const Kind& k : m_kinds) {
        if (!k.mesh.valid()) continue;
        DrawItem it;
        it.mesh = &k.mesh;
        it.mat = k.mat;
        it.castShadow = it.castShadowFar = true;
        out.push_back(it);
    }
    for (const Person& p : m_people) {
        if (!p.drawn || (!p.skater && (!p.holds || p.lod == 2))) continue;
        auto put = [&](const Mesh& mesh, const Mat4& m, const Material& mat) {
            if (!mesh.valid()) return;
            DrawItem it;
            it.mesh = &mesh;
            it.model = m;
            it.mat = mat;
            it.worldBounds = mesh.bounds.transformed(m);
            it.hasBounds = true;
            it.castShadow = it.castShadowFar = p.lod < 2;
            it.lodTier = 1;
            out.push_back(it);
        };
        if (!p.skater) { put(p.holds == 1 ? m_phone : m_cup, p.held, m_thingMat); continue; }
        put(m_deck, p.board, m_deckMat[p.style % 4]);
        if (p.lod == 2) continue;
        for (int t = 0; t < 2; t++) {
            const Mat4 b = p.board * Mat4::translation({t ? -0.215f : 0.215f, 0.0f, 0.0f}) * Mat4::yawMatrix(t ? PI : 0.0f);
            put(m_truck[0], b, m_truckMat);
            put(m_truck[1], b, m_truckMat);
            put(m_truck[2], b, m_truckMat);
            for (int w = 0; w < 2; w++) put(m_wheel, b * Mat4::translation({0.0f, -0.049f, w ? 0.087f : -0.087f}) * Mat4::yawMatrix(w ? 0.0f : PI), m_wheelMat);
        }
    }
}

// ---------------------------------------------------------------- bodies

void Crowd::rebuild(const CrowdPlayer& view) {
    // Nearest first gets the full mesh; people behind the camera are not built at all
    for (Kind& k : m_kinds) { k.verts.clear(); k.idx.clear(); }
    int full = 0;
    for (Person& p : m_people) {
        const Vec3 d = p.pos + Vec3(0, 0.9f, 0) - view.camPos;
        const float dist = d.len(), ahead = d.dot(view.camDir);
        p.drawn = p.placed && (dist < 7.0f || ahead > dist * 0.42f);
        if (!p.drawn) continue;
        p.lod = dist < 7.5f && full < 4 ? 0 : (dist < 21.0f ? 1 : 2);
        if (p.lod == 0) full++;
        Kind& k = m_kinds[(size_t)p.kind];
        const ModelPart& src = k.parts[p.lod];
        if (src.verts.empty()) continue;

        Mat4 bones[BONE_TOTAL];
        pose(p, bones);
        const float H = p.look.height;
        const Mat4 toRel = Mat4::translation(-p.pos);
        for (int b = 0; b < BONE_TOTAL; b++) bones[b] = toRel * bones[b] * Mat4::scale({H, H, H}) * m_invBind[b];
        const Vec3 tint[7] = {p.look.skin, p.look.hair, p.look.top, p.look.bottom, p.look.shoe, p.look.extra, Vec3(1, 1, 1)};
        const unsigned base = (unsigned)k.verts.size();
        k.verts.resize(base + src.verts.size());
        for (size_t i = 0; i < src.verts.size(); i++) {
            const ModelVertex& v = src.verts[i];
            Vertex& o = k.verts[base + i];
            float m[12];
            const float* a = bones[v.bone[0]].m;
            for (int c = 0; c < 4; c++) for (int r = 0; r < 3; r++) m[c * 3 + r] = a[c * 4 + r] * v.weight[0];
            for (int j = 1; j < 4 && v.weight[j] > 0.0f; j++) {
                const float* q = bones[v.bone[j]].m;
                for (int c = 0; c < 4; c++) for (int r = 0; r < 3; r++) m[c * 3 + r] += q[c * 4 + r] * v.weight[j];
            }
            auto dir = [&m](float x, float y, float z) {
                const Vec3 n(m[0] * x + m[3] * y + m[6] * z, m[1] * x + m[4] * y + m[7] * z, m[2] * x + m[5] * y + m[8] * z);
                const float l = n.len2();
                return l > 1e-10f ? n * (1.0f / std::sqrt(l)) : Vec3(0, 1, 0);
            };
            o.pos = {m[0] * v.pos.x + m[3] * v.pos.y + m[6] * v.pos.z + m[9], m[1] * v.pos.x + m[4] * v.pos.y + m[7] * v.pos.z + m[10], m[2] * v.pos.x + m[5] * v.pos.y + m[8] * v.pos.z + m[11]};
            o.pos += p.pos;
            o.norm = dir(v.norm.x, v.norm.y, v.norm.z);
            const Vec3 t = dir(v.tangent.x, v.tangent.y, v.tangent.z);
            o.tangent = {t.x, t.y, t.z, v.tangent.w};
            o.uv = v.uv;
            const Vec3& c = tint[std::min<int>(v.region, 6)];
            o.col = {c.x, c.y, c.z, 1.0f};
        }
        for (unsigned i : src.idx) k.idx.push_back(base + i);
    }
    for (Kind& k : m_kinds) {
        if (k.idx.empty()) k.mesh.count = 0;
        else k.mesh.upload(k.verts, k.idx, true);
    }
}

void Crowd::pose(Person& p, Mat4 bones[]) const {
    const Look& L = p.look;
    const float H = L.height;
    const Vec3 up(0, 1, 0);
    const Vec3 F = fwdFromYaw(p.yaw), R = rightFromYaw(p.yaw);
    const float t = m_time + p.idleSeed;
    const float mv = p.moving;

    // ---- pose ----
    Vec3 pelvis, faceF = fwdFromYaw(p.yaw + p.headYaw);
    Vec3 foot[2], toe[2], hand[2], kneePole = F, elbowPole[2];
    Vec3 bodyF = F, bodyR = R;       // direction the chest points
    float hip = 0.948f * H;
    const float thigh = THIGH_LEN * H, shin = SHIN_LEN * H, uarm = UARM_LEN * H, farm = FARM_LEN * H, ankle = ANKLE_HEIGHT * H;
    float pitch = 0.04f, hipTurn = 0.0f, hipDrop = 0.0f, chestTurn = 0.0f;
    bool armFree[2] = {false, false};          // arm given by angles instead of a place for the hand
    float armTurn[2] = {0, 0}, armFlex[2] = {0.3f, 0.3f}, armOut[2] = {0.1f, 0.1f};

    if (p.skater) {
        const float deck = 0.0813f + p.air;
        const bool pushing = p.air <= 0.0f && p.crouch < 0.2f && mv > 0.5f && p.phase < 0.62f && p.nextTrick > 0.7f;
        const float side = 1.12f; // chest turned to the side
        bodyF = (F * std::cos(side) + R * std::sin(side)).normalized();
        bodyR = bodyF.cross(up).normalized();
        const float tuck = p.air > 0.0f ? clampf(p.air * 0.45f, 0.0f, 0.24f) : 0.0f;
        hip = (0.86f - p.crouch * 0.24f - tuck) * H;
        const Vec3 base = p.pos + up * deck;
        pelvis = base + up * hip + R * (p.lean * 0.35f);
        foot[0] = base + F * 0.17f + up * ankle; // front (left)
        foot[1] = base - F * 0.25f + up * ankle;
        toe[0] = (F * 0.45f + bodyF).normalized();
        toe[1] = bodyF;
        if (pushing) {
            const float u = p.phase / 0.62f;
            const float x = u < 0.35f ? lerpf(-0.22f, 0.32f, smoothstep(0, .35f, u)) : lerpf(0.32f, -0.52f, (u - 0.35f) / 0.65f);
            const float lift = u < 0.35f ? 0.12f * std::sin(u / 0.35f * PI) + 0.04f : 0.05f * smoothstep(0.85f, 1.0f, u);
            foot[1] = p.pos + F * x + R * 0.20f + up * (ankle + lift);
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
        // Walking: heel first, roll over the ball, push off, swing through with a bent knee
        const float S = strideOf(p, std::hypot(p.vel.x, p.vel.z)) * 0.60f * mv, cyc = p.phase * TAU;
        const float breath = std::sin(t * 1.6f);
        pelvis = p.pos + up * (hip - 0.026f * mv + (0.017f * p.spring) * -std::cos(cyc * 2.0f - 0.6f) * mv) + F * (0.010f * std::sin(cyc * 2.0f) * mv)
               + R * ((-0.020f * p.hips * std::sin(cyc + 0.5f)) * mv + (0.030f * std::sin(t * 0.37f) + 0.018f * p.hips) * (1.0f - mv));
        hipTurn = -0.115f * p.hips * std::cos(cyc) * mv;
        hipDrop = -0.055f * p.hips * std::sin(cyc + 0.4f) * mv + 0.045f * std::sin(t * 0.37f) * (1.0f - mv);
        chestTurn = 0.135f * p.twist * std::cos(cyc) * mv + 0.05f * std::sin(t * 0.23f) * (1.0f - mv);
        for (int k = 0; k < 2; k++) {
            const float s = k == 0 ? -1.0f : 1.0f;
            float u = p.phase + (k ? 0.5f : 0.0f);
            u -= std::floor(u);
            float x, lift = 0.0f, roll;         // roll: toe up is positive
            if (u < 0.62f) {
                x = S * (0.45f - u / 0.6f);
                roll = u < 0.10f ? lerpf(0.32f, 0.0f, u / 0.10f) : (u < 0.38f ? 0.0f : -0.88f * smoothstep(0.38f, 0.64f, u));
            } else {
                const float q = (u - 0.62f) / 0.38f;
                x = S * lerpf(-0.583f, 0.45f, smoothstep(0.0f, 1.0f, q * 0.96f + 0.04f));
                lift = 0.050f * std::sin(std::pow(q, 0.8f) * PI);
                roll = q < 0.35f ? lerpf(-0.88f, -0.25f, q / 0.35f) : lerpf(-0.25f, 0.32f, smoothstep(0.35f, 0.95f, q));
            }
            roll *= mv;
            // The foot turns about the ball when the heel rises and about the heel when the toes do
            const float up1 = roll < 0.0f ? std::sin(-roll) * 0.135f : std::sin(roll) * 0.045f;
            const float fw1 = roll < 0.0f ? (1.0f - std::cos(roll)) * 0.135f : 0.0f;
            const float stand = (1.0f - mv) * (k ? 0.05f : -0.04f);
            foot[k] = p.pos + F * (x + fw1 + stand) + R * (s * (0.082f + 0.020f * (1.0f - mv))) + up * (ankle + lift * mv + up1);
            const Vec3 out = (F + R * (s * p.splay)).normalized();
            toe[k] = (out * std::cos(roll) + up * std::sin(roll)).normalized();
            // Arms hang from the shoulder and swing against the legs, the elbow gives on the way forward
            const float sw = std::cos(cyc + (k ? 0.0f : PI)) * 0.40f * p.swing * mv;
            armTurn[k] = sw - 0.03f + 0.03f * breath * (1.0f - mv);
            armFlex[k] = 0.13f + 0.08f * p.swing + (0.10f + std::max(0.0f, sw) * 0.60f) * mv;
            armOut[k] = 0.13f + 0.03f * (1.0f - mv);
            armFree[k] = true;
            if (k == 1 && (p.kind == 2 || p.kind == 3)) {   // round the bag on that hip
                armOut[k] += 0.24f;
                armTurn[k] *= 0.6f;
            }
        }
        pitch = 0.02f + p.stoop + 0.045f * mv;
        if (p.act == SIT) {
            // Thighs level, feet on the floor, back against the rest or elbows on the knees
            const float knees = 0.10f + 0.08f * p.splay, fwd = p.table ? 0.10f : (p.style == 0 ? 0.42f : -0.13f);
            pelvis = p.pos + up * (0.45f + 0.095f * H) - F * 0.13f;
            pitch = fwd + 0.015f * breath;
            hipTurn = hipDrop = chestTurn = 0.0f;
            for (int k = 0; k < 2; k++) {
                const float s = k == 0 ? -1.0f : 1.0f;
                const bool tucked = p.style == 2 && k == 1;
                foot[k] = p.pos + F * (tucked ? 0.10f : 0.32f + 0.05f * k) + R * (s * knees) + up * ankle;
                toe[k] = (F + R * (s * p.splay) - up * (tucked ? 0.5f : 0.0f)).normalized();
                armFree[k] = false;
                hand[k] = pelvis + F * (p.style == 0 ? 0.44f : 0.30f) + R * (s * (p.style == 0 ? 0.05f : 0.15f)) + up * (p.style == 0 ? 0.14f : 0.10f);
                elbowPole[k] = R * (s * 0.8f) - F * 0.5f - up * 0.3f;
                if (p.table) {      // forearms on the table, one hand round the cup
                    hand[k] = p.pos + F * (0.31f + 0.05f * k) + R * (s * (k ? 0.17f : 0.13f)) + up * 0.778f;
                    elbowPole[k] = R * (s * 0.9f) - F * 0.6f - up * 0.2f;
                }
            }
            kneePole = F + up * 0.8f;
            if (p.style == 1) { hand[1] = pelvis + up * (0.34f * H) + F * 0.29f + R * 0.05f; elbowPole[1] = -up + R * 0.5f; armFree[1] = false; faceF = (faceF - up * 0.55f).normalized(); }
        }
        if (p.act == CHAT) {
            // Taking turns: one talks with the hands, the other nods
            const bool talks = std::sin(m_time * 0.45f + (p.mate > 0 ? std::min(p.mate, (int)(&p - &m_people[0])) : 0) * 1.7f) * (p.mate > (int)(&p - &m_people[0]) ? 1.0f : -1.0f) > 0.0f;
            if (talks) {
                const float a = std::sin(t * 2.7f) + 0.5f * std::sin(t * 4.3f + 1.0f), b = std::sin(t * 2.1f + 2.0f);
                for (int k = 0; k < 2; k++) {
                    const float s = k == 0 ? -1.0f : 1.0f, m = (k ? a : b);
                    if (!k && p.style < 2) continue;    // some only ever use one hand
                    armFree[k] = false;
                    hand[k] = pelvis + up * ((0.21f + 0.07f * m) * H) + F * (0.30f + 0.03f * b) + R * (s * (0.17f + 0.06f * a));
                    elbowPole[k] = -up + R * (s * 0.6f) - F * 0.3f;
                }
                faceF = (faceF + up * (0.05f * std::sin(t * 1.9f)) + R * (0.08f * std::sin(t * 1.1f))).normalized();
            } else faceF = (faceF - up * (0.07f * std::max(0.0f, std::sin(t * 4.0f)) * std::max(0.0f, std::sin(t * 0.8f)))).normalized();
        }
        if (p.act == PHONE) {
            armFree[1] = false;
            hand[1] = pelvis + up * (0.36f * H) + F * 0.30f + R * 0.06f;
            elbowPole[1] = -up + R * 0.5f;
            faceF = (F - up * 0.75f).normalized();
        }
        if (p.cheer > 0.0f) {
            // Clapping, the hands meet in front of the chest
            const float c = 0.5f + 0.5f * std::sin(t * 17.0f);
            for (int k = 0; k < 2; k++) {
                const float s = k == 0 ? -1.0f : 1.0f;
                armFree[k] = false;
                hand[k] = pelvis + up * (0.50f * H) + F * 0.33f + R * (s * (0.03f + 0.14f * c));
                elbowPole[k] = -up * 0.8f + R * s;
            }
        }
        if (p.act == DODGE || p.act == STAGGER) {
            const float k0 = clampf(p.actTime * 3.0f, 0.0f, 1.0f);
            pitch = -0.22f * k0;
            for (int k = 0; k < 2; k++) {
                const float s = k == 0 ? -1.0f : 1.0f;
                armFree[k] = k0 < 0.05f;
                hand[k] = pelvis + up * (lerpf(0.10f, 0.52f, k0) * H) + F * 0.28f + R * (s * 0.34f);
                elbowPole[k] = -up + R * s;
            }
        }
    }

    const Vec3 spine = (up + bodyF * pitch + R * (p.lean * 0.7f)).normalized();
    const Vec3 bR = bodyF.cross(spine).normalized();
    const Vec3 bF = spine.cross(bR).normalized();
    SkeletonInputs k;
    k.pelvisPos = pelvis;
    k.spinePos = pelvis + spine * (0.22f * H);
    k.chestPos = pelvis + spine * (SPINE_LEN * H);
    k.neckPos = pelvis + spine * (0.54f * H);
    k.headPos = k.neckPos + (spine * 0.6f + up * 0.4f).normalized() * (0.105f * H);
    // Hips and shoulders turn against each other, the hip sinks on the side of the swinging leg
    const Vec3 pR = (bR * std::cos(hipTurn) + bF * std::sin(hipTurn) + spine * hipDrop).normalized();
    const Vec3 pF = up.cross(pR).normalized(), pU = pR.cross(pF).normalized();
    const Vec3 cR = (bR * std::cos(chestTurn) + bF * std::sin(chestTurn) - spine * (hipDrop * 0.45f)).normalized();
    const Vec3 cF = spine.cross(cR).normalized();
    k.pelvisFwd = pF;
    k.pelvisUp = (pU + spine).normalized();
    k.torsoFwd = cF;
    k.torsoUp = spine;
    k.torsoRgt = cR;
    const Vec3 fF = (faceF - spine * faceF.dot(spine) * 0.3f).normalized();
    k.headFwd = fF;
    k.headUp = (up - fF * up.dot(fF)).normalized();
    k.travelFwd = F;
    const float shoulder = (p.woman ? 0.168f : 0.190f) * H, hipW = 0.098f * H;
    for (int side = 0; side < 2; side++) {
        const float s = side == 0 ? -1.0f : 1.0f;
        const Vec3 hipJ = pelvis + pR * (s * hipW) - spine * (0.025f * H);
        Vec3 ank, wr;
        const Vec3 knee = bend(hipJ, foot[side], thigh, shin, kneePole + bR * (s * 0.12f), ank);
        const Vec3 tf = toe[side], tr = tf.cross(up).normalized(), tu = tr.cross(tf).normalized();
        const Mat4 shoe = Mat4::fromBasis(tf, tu, tr, ank - tu * ankle + tf * (0.032f * H));
        const Vec3 sh = pelvis + spine * (0.415f * H) + cR * (s * shoulder);
        if (armFree[side]) {
            const float a = armTurn[side], b = a + armFlex[side];
            const Vec3 upper = (cF * std::sin(a) - spine * std::cos(a) + cR * (s * armOut[side])).normalized();
            const Vec3 fore = (cF * std::sin(b) - spine * std::cos(b) - cR * (s * 0.05f)).normalized();
            hand[side] = sh + upper * uarm + fore * farm;
            elbowPole[side] = upper * uarm - (hand[side] - sh) * 0.5f;
        }
        const Vec3 el = bend(sh, hand[side], uarm, farm, elbowPole[side], wr);
        const Mat4 palm = frameFromFwdUp(bR * s + bF * 0.25f, (wr - el).normalized(), wr);
        if (side == 0) { k.hipL = hipJ; k.kneeL = knee; k.ankL = ank; k.shoeMatL = shoe; k.shoL = sh; k.elbL = el; k.wristL = wr; k.handMatL = palm; k.elbPoleL = elbowPole[0]; }
        else { k.hipR = hipJ; k.kneeR = knee; k.ankR = ank; k.shoeMatR = shoe; k.shoR = sh; k.elbR = el; k.wristR = wr; k.handMatR = palm; k.elbPoleR = elbowPole[1]; }
    }
    build22BoneSkeleton(k, bones);
    p.holds = 0;
    if (!p.skater && p.cheer <= 0.0f && (p.act == PHONE || (p.act == SIT && p.style == 1))) {
        // Lies in the palm, screen to the face
        const Vec3 g = k.wristR + (k.handMatR * Vec4(0, 1, 0, 0)).xyz() * 0.105f - (k.handMatR * Vec4(1, 0, 0, 0)).xyz() * 0.040f;
        const Vec3 look = (k.headPos + up * 0.06f - g).normalized(), side = look.cross(up).normalized(), tall = side.cross(look).normalized();
        p.held = Mat4::fromBasis(-look, tall, (-look).cross(tall).normalized(), g);
        p.holds = 1;
    } else if (p.act == SIT && p.table) {
        p.held = Mat4::translation(p.pos + F * 0.50f + R * 0.14f + up * 0.745f);
        p.holds = 2;
    }

    if (p.skater) {
        const float roll = (p.flip > 0.5f && p.air > 0.05f) ? clampf(0.5f - p.airVel / 8.0f, 0.0f, 1.0f) * TAU : 0.0f;
        p.board = Mat4::translation(p.pos + up * (0.0755f + p.air)) * Mat4::yawMatrix(p.yaw) * Mat4::rotateX(roll);
    }
}
