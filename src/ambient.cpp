// Ambient city life: pedestrians on the walk paths and pigeon groups (see ambient.h).
// GL-free, so the tests drive it directly or through Game::update.
#include "ambient.h"
#include "world_fields.h"
#include <algorithm>
#include <cmath>

namespace {
const float TWO_PI = 6.2831853f;
const float STRIDE = 1.4f;          // metres per full leg cycle (two steps)

// Blocked by any solid, height field or low rail from the given start indices on.
// The full check (walkable) starts at 0 and also tests the terrain; the walking step
// only checks what the Spot Builder appended behind the baseline (the paths themselves
// are clear of the fixed layout, the tests make sure of that).
bool blockedFrom(const World& w, float x, float z, float y, float r,
                 size_t solid0, size_t field0, size_t edge0) {
    for (size_t i = solid0; i < w.solids.size(); i++) {
        const SolidBox& b = w.solids[i];
        if (b.mx.y <= y + 0.02f || b.mn.y >= y + Ambient::PED_H) continue;
        float cx = clampf(x, b.mn.x, b.mx.x), cz = clampf(z, b.mn.z, b.mx.z);
        if ((cx - x) * (cx - x) + (cz - z) * (cz - z) < r * r) return true;
    }
    const float off[5][2] = {{0, 0}, {r, 0}, {-r, 0}, {0, r}, {0, -r}};
    for (size_t i = field0; i < g_fields.size(); i++) {
        const HeightField& f = g_fields[i];
        for (auto& o : off) {
            float px = x + o[0], pz = z + o[1];
            if (px < f.x0 || px > f.x1 || pz < f.z0 || pz > f.z1) continue;
            if (f.eval(px, pz) > y + 0.03f) return true;
        }
    }
    for (size_t i = edge0; i < w.edges.size(); i++) {
        const GrindEdge& e = w.edges[i];
        float ey = std::max(e.a.y, e.b.y);
        if (ey <= y + 0.05f || std::min(e.a.y, e.b.y) >= y + 2.f) continue;
        float abx = e.b.x - e.a.x, abz = e.b.z - e.a.z;
        float l2 = abx * abx + abz * abz;
        float t = l2 > 1e-6f ? clampf(((x - e.a.x) * abx + (z - e.a.z) * abz) / l2, 0.f, 1.f) : 0.f;
        float dx = e.a.x + abx * t - x, dz = e.a.z + abz * t - z;
        if (dx * dx + dz * dz < r * r) return true;
    }
    return false;
}

Vec3 rightOf(const Vec3& t) { return Vec3(-t.z, 0, t.x); }
} // namespace

float pathLength(const WalkPath& p) {
    float L = 0;
    size_t n = p.pts.size();
    for (size_t i = 0; i + 1 < n; i++) L += (p.pts[i + 1] - p.pts[i]).len();
    if (p.closed && n > 1) L += (p.pts[0] - p.pts[n - 1]).len();
    return L;
}

Vec3 pathPoint(const WalkPath& p, float param, Vec3* tangent) {
    size_t n = p.pts.size();
    if (n == 0) { if (tangent) *tangent = {1, 0, 0}; return {0, 0, 0}; }
    if (n == 1) { if (tangent) *tangent = {1, 0, 0}; return p.pts[0]; }
    float L = pathLength(p);
    if (p.closed) { param = std::fmod(param, L); if (param < 0) param += L; }
    else param = clampf(param, 0.f, L);
    size_t segs = p.closed ? n : n - 1;
    for (size_t i = 0; i < segs; i++) {
        const Vec3& a = p.pts[i];
        const Vec3& b = p.pts[(i + 1) % n];
        float sl = (b - a).len();
        if (param <= sl || i + 1 == segs) {
            Vec3 t = sl > 1e-5f ? (b - a) * (1.f / sl) : Vec3(1, 0, 0);
            if (tangent) *tangent = t;
            return a + t * clampf(param, 0.f, sl);
        }
        param -= sl;
    }
    return p.pts[0];
}

bool walkable(const World& w, float x, float z, float y, float r) {
    if (x - r < World::WX0 || x + r > World::WX1 || z - r < World::WZ0 || z + r > World::WZ1) return false;
    const float off[5][2] = {{0, 0}, {r, 0}, {-r, 0}, {0, r}, {0, -r}};
    for (auto& o : off)
        if (std::fabs(w.terrainHeight(x + o[0], z + o[1]) - y) > 0.03f) return false;
    return !blockedFrom(w, x, z, y, r, 0, 0, 0);
}

Pedestrian& Ambient::place(const World& w, int path, float param, float dir) {
    Pedestrian p;
    p.pathIdx = path;
    p.param = param;
    p.dir = dir < 0 ? -1.f : 1.f;
    p.speed = 1.1f + 0.5f * randf(rng);
    p.look = (int)(randf(rng) * 4096.f);
    p.walkPhase = randf(rng) * TWO_PI;
    Vec3 t;
    p.pos = pathPoint(w.walkPaths[path], param, &t);
    p.yaw = std::atan2(t.z * p.dir, t.x * p.dir);
    peds.push_back(p);
    return peds.back();
}

void Ambient::spawn(const World& w, unsigned seed) {
    clear();
    rng = seed * 2654435761u + 7u;
    // about 24 people, spread over the paths by length (at least two per path)
    float total = 0;
    for (const WalkPath& p : w.walkPaths) total += pathLength(p);
    for (int k = 0; k < (int)w.walkPaths.size(); k++) {
        float L = pathLength(w.walkPaths[k]);
        if (L < 1.f) continue;
        int n = std::max(2, (int)std::lround(24.f * L / std::max(total, 1.f)));
        for (int i = 0; i < n; i++) {
            float param = (i + 0.2f + 0.6f * randf(rng)) / n * L;
            place(w, k, param, randf(rng) < 0.5f ? -1.f : 1.f);
        }
    }
    // pigeon groups of 6 to 10, scattered within 1.2 m of their spot
    for (const Vec3& c : w.pigeonSpots) {
        int n = 6 + (int)(randf(rng) * 5.f);
        for (int i = 0; i < n; i++) {
            Pigeon b;
            b.home = c;
            for (int tries = 0; tries < 10; tries++) {
                float a = randf(rng) * TWO_PI, r = 0.2f + 1.0f * randf(rng);
                Vec3 h(c.x + std::cos(a) * r, c.y, c.z + std::sin(a) * r);
                if (walkable(w, h.x, h.z, h.y, 0.1f)) { b.home = h; break; }
            }
            b.pos = b.home;
            b.yaw = randf(rng) * TWO_PI;
            b.timer = 0.5f + 2.f * randf(rng);
            birds.push_back(b);
        }
    }
}

void Ambient::knockDown(Pedestrian& p, const Vec3& dir) {
    p.state = PED_FALL;
    p.fallT = 0;
    p.cheerT = 0;
    Vec3 d(dir.x, 0, dir.z);
    p.fallDir = d.len() > 1e-3f ? d.normalized() : Vec3(std::cos(p.yaw), 0, std::sin(p.yaw));
}

void Ambient::onLand(const Vec3& at, int lineScore) {
    bool cheered = false;
    if (lineScore >= CHEER_SCORE) {
        for (Pedestrian& p : peds) {
            if (p.state != PED_WALK) continue;
            if (std::hypot(p.pos.x - at.x, p.pos.z - at.z) > CHEER_R) continue;
            p.cheerT = CHEER_TIME;
            cheered = true;
        }
    }
    if (cheered) cheers++;
    bool flushed = false;
    for (Pigeon& b : birds) {
        if (b.state != PG_SIT) continue;
        if (std::hypot(b.pos.x - at.x, b.pos.z - at.z) > BIRD_LAND_R) continue;
        scatter(b, at);
        flushed = true;
    }
    if (flushed) scatters++;
}

void Ambient::scatter(Pigeon& b, const Vec3& from) {
    Vec3 away(b.pos.x - from.x, 0, b.pos.z - from.z);
    float a = randf(rng) * TWO_PI;
    away = away.len() > 0.05f ? away.normalized() : Vec3(std::cos(a), 0, std::sin(a));
    away = (away + Vec3(std::cos(a), 0, std::sin(a)) * 0.45f).normalized();
    b.state = PG_FLY;
    b.timer = BIRD_AWAY_MIN + (BIRD_AWAY_MAX - BIRD_AWAY_MIN) * randf(rng);
    b.vel = away * (3.0f + 1.5f * randf(rng)) + Vec3(0, 3.0f + randf(rng), 0);
    b.flap = randf(rng) * TWO_PI;
}

void Ambient::updatePed(const World& w, Pedestrian& p, const Vec3& skPos, const Vec3& skVel, float dt) {
    if (p.state == PED_FALL) {
        p.fallT += dt;
        if (p.fallT >= FALL_TIME) { p.state = PED_WALK; p.fallT = 0; }
        return;
    }
    const WalkPath& path = w.walkPaths[p.pathIdx];
    float L = pathLength(path);
    p.cheerT = std::max(0.f, p.cheerT - dt);
    Vec3 t;
    Vec3 base = pathPoint(path, p.param, &t);
    Vec3 n = rightOf(t);
    // threat: the skater close and coming at us (or right next to us)
    Vec3 rel(p.pos.x - skPos.x, 0, p.pos.z - skPos.z);
    float dist = rel.len();
    float sp = std::hypot(skVel.x, skVel.z);
    bool level = std::fabs(skPos.y - p.pos.y) < PED_H;
    bool closing = sp > 0.5f && dist > 1e-3f && (skVel.x * rel.x + skVel.z * rel.z) / dist > 0.5f;
    bool threat = p.canDodge && level && dist < DODGE_R && (closing || dist < 1.5f);
    if (threat) {
        // step to the side of the skater's line we are already on (head on: keep the
        // side we started or pick one from the look), along the path normal
        float sgn;
        if (sp > 0.5f) {
            Vec3 lat(-skVel.z / sp, 0, skVel.x / sp);
            float side = rel.x * lat.x + rel.z * lat.z;
            float ln = lat.x * n.x + lat.z * n.z;
            if (std::fabs(ln) < 0.2f) sgn = (rel.x * n.x + rel.z * n.z) >= 0 ? 1.f : -1.f;
            else if (std::fabs(side) < 0.1f) sgn = p.dodgeTarget != 0 ? (p.dodgeTarget > 0 ? 1.f : -1.f)
                                                                       : ((p.look & 1) ? 1.f : -1.f);
            else sgn = side * ln > 0 ? 1.f : -1.f;
        } else {
            sgn = (rel.x * n.x + rel.z * n.z) >= 0 ? 1.f : -1.f;
        }
        float target = sgn * DODGE_MAX;
        Vec3 q = base + n * target;
        if (!walkable(w, q.x, q.z, base.y, PED_R)) {
            target = -target;
            q = base + n * target;
            if (!walkable(w, q.x, q.z, base.y, PED_R)) target = 0;
        }
        p.dodgeTarget = target;
    } else {
        p.dodgeTarget = 0;
    }
    float dd = p.dodgeTarget - p.dodge;
    float stepD = DODGE_RATE * dt;
    p.dodge += clampf(dd, -stepD, stepD);
    // walk on unless cheering or getting out of the way
    bool pause = p.cheerT > 0 || threat;
    float v = pause ? 0.f : p.speed;
    if (v > 0) {
        float np = p.param + p.dir * v * dt;
        float ndir = p.dir;
        if (!path.closed) {
            if (np > L) { np = 2 * L - np; ndir = -1; }
            if (np < 0) { np = -np; ndir = 1; }
        }
        Vec3 nt;
        Vec3 cand = pathPoint(path, np, &nt) + rightOf(nt) * p.dodge;
        Vec3 here = base + n * p.dodge;
        // a Spot Builder object on the path: turn round (unless we already stand in it,
        // then walk out of it); a lamp beside a dodge offset: wait until back on the path
        auto blocked = [&](const Vec3& q, bool full) {
            return full ? !walkable(w, q.x, q.z, base.y, PED_R)
                        : blockedFrom(w, q.x, q.z, base.y, PED_R, w.baseSolids, w.baseFields, w.baseEdges);
        };
        bool offPath = std::fabs(p.dodge) > 0.02f;
        if (blocked(cand, false) && !blocked(here, false)) {
            p.dir = -p.dir;
            v = 0;
        } else if (offPath && blocked(cand, true) && !blocked(here, true)) {
            v = 0;
        } else {
            p.param = path.closed ? std::fmod(np + L, L) : np;
            p.dir = ndir;
        }
    }
    if (v > 0) {
        p.walkPhase = std::fmod(p.walkPhase + v * dt * TWO_PI / STRIDE, TWO_PI * 8.f);
    } else {
        // standing: legs come together
        float rest = std::round(p.walkPhase / 3.14159265f) * 3.14159265f;
        p.walkPhase = dampf(p.walkPhase, rest, 10.f, dt);
    }
    base = pathPoint(path, p.param, &t);
    n = rightOf(t);
    p.pos = base + n * p.dodge;
    // facing: along the walk, toward the skater while cheering or dodging
    float want = std::atan2(t.z * p.dir, t.x * p.dir);
    if ((p.cheerT > 0 || threat) && dist > 0.1f) want = std::atan2(-rel.z, -rel.x);
    p.yaw = dampAngle(p.yaw, want, 8.f, dt);
}

void Ambient::updateBird(Pigeon& b, const Vec3& skPos, float skSpeed, float dt) {
    switch (b.state) {
    case PG_SIT: {
        b.vel = {0, 0, 0};
        b.flap = 0;
        b.timer -= dt;
        if (b.timer <= 0) {                  // peck around: small turn
            b.timer = 0.8f + 2.2f * randf(rng);
            b.yaw += (randf(rng) - 0.5f) * 2.f;
        }
        float d = std::hypot(b.pos.x - skPos.x, b.pos.z - skPos.z);
        if (d < BIRD_R && skSpeed > BIRD_SPEED && std::fabs(skPos.y - b.pos.y) < 3.f) {
            scatter(b, skPos);
            scatters++;
        }
        break;
    }
    case PG_FLY:
        b.timer -= dt;
        b.vel.y = dampf(b.vel.y, 0.6f, 0.8f, dt);
        b.pos += b.vel * dt;
        b.flap += dt * 20.f;
        b.yaw = std::atan2(b.vel.z, b.vel.x);
        if (b.timer <= 0) b.state = PG_RETURN;
        break;
    case PG_RETURN: {
        Vec3 to = b.home - b.pos;
        float d = to.len();
        float step = std::min(4.5f, d * 2.f + 0.5f) * dt;
        if (d <= step || d < 0.05f) {
            b.pos = b.home;
            b.vel = {0, 0, 0};
            b.state = PG_SIT;
            b.timer = 1.f + randf(rng);
            break;
        }
        b.vel = to * (step / dt / d);
        b.pos += b.vel * dt;
        b.flap += dt * (d < 1.5f ? 10.f : 16.f);   // glide in
        b.yaw = std::atan2(to.z, to.x);
        break;
    }
    }
}

void Ambient::update(const World& w, const Vec3& skPos, const Vec3& skVel, float dt) {
    for (Pedestrian& p : peds)
        if (p.pathIdx >= 0 && p.pathIdx < (int)w.walkPaths.size()) updatePed(w, p, skPos, skVel, dt);
    // birds react to the pass through the group, so the speed check uses the full speed
    float sp = skVel.len();
    for (Pigeon& b : birds) updateBird(b, skPos, sp, dt);
}
