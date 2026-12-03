// Skater physics, tricks, grinds, bail, scoring, and the articulated model.
#include "game.h"
#include "geom.h"
#include <cmath>
#include <algorithm>

static const float GRAV = 12.5f;
static const float PUSH_ACCEL = 4.2f, PUSH_CAP = 9.0f;

void Particles::emit(const Vec3& p, const Vec3& v, float life, float size,
                     const Vec3& c, int type) {
    ps.push_back({p, v, life, life, size, c, type});
    if (ps.size() > 1400) ps.pop_front();
}
void Particles::dust(const Vec3& p, int n, float spread, const Vec3& baseVel) {
    for (int i = 0; i < n; i++) {
        float a = randf(seed) * 6.28f, r = randf(seed) * spread;
        Vec3 v(std::cos(a) * r, randf(seed) * 1.2f + 0.3f, std::sin(a) * r);
        emit(p, v + baseVel * 0.4f, 0.5f + randf(seed) * 0.7f,
             0.10f + randf(seed) * 0.16f, {0.72f, 0.70f, 0.66f}, 0);
    }
}
void Particles::sparks(const Vec3& p, const Vec3& dir, int n) {
    for (int i = 0; i < n; i++) {
        Vec3 v = dir * (2.5f + randf(seed) * 4.f) +
                 Vec3(randf(seed) - 0.5f, randf(seed) * 1.5f, randf(seed) - 0.5f);
        emit(p, v, 0.25f + randf(seed) * 0.3f, 0.035f + randf(seed) * 0.04f,
             {1.0f, 0.75f + randf(seed) * 0.2f, 0.3f}, 1);
    }
}
void Particles::ring(const Vec3& p, int n, float speed) {
    for (int i = 0; i < n; i++) {
        float a = (i + randf(seed) * 0.5f) / n * 6.2831853f;
        Vec3 v(std::cos(a) * speed, 0.15f, std::sin(a) * speed);
        emit(p + Vec3(0, 0.03f, 0), v, 0.45f + randf(seed) * 0.15f, 0.09f + randf(seed) * 0.05f,
             {0.80f, 0.77f, 0.70f}, 2);
    }
}
void Particles::trail(const Vec3& p, float size) {
    emit(p, {0, 0, 0}, 0.9f, size, {0.85f, 0.83f, 0.78f}, 3);
}
void Particles::update(float dt) {
    for (auto& p : ps) {
        p.life -= dt;
        switch (p.type) {
        case 1: p.v.y -= 9.f * dt; p.v *= (1.f - 0.2f * dt); break;
        case 2: p.v *= std::max(0.f, 1.f - 4.5f * dt); p.size += dt * 0.18f; break;
        case 3: break; // trail marks stay put and fade
        default:
            p.v.y -= 2.5f * dt; p.v *= (1.f - 1.4f * dt); p.size += dt * 0.22f; break;
        }
        p.p += p.v * dt;
    }
    while (!ps.empty() && ps.front().life <= 0) ps.pop_front();
}
void Particles::fill(SpriteBatch& sb) const {
    for (auto& p : ps) {
        float k = clampf(p.life / p.maxLife, 0, 1);
        float a = k * (p.type == 1 ? 1.f : p.type == 3 ? 0.30f : p.type == 2 ? 0.45f : 0.55f);
        sb.sprite(p.p, p.size, p.col, a);
    }
}

static Vec3 twoBoneIK(const Vec3& a, const Vec3& c, float l1, float l2, const Vec3& bendDir) {
    Vec3 ac = c - a;
    float d = std::min(ac.len(), l1 + l2 - 0.001f);
    Vec3 dir = ac.normalized();
    float cosA = clampf((l1 * l1 + d * d - l2 * l2) / (2 * l1 * d), -1.f, 1.f);
    float sinA = std::sqrt(std::max(0.f, 1 - cosA * cosA));
    Vec3 perp = (bendDir - dir * dir.dot(bendDir)).normalized();
    return a + dir * (cosA * l1) + perp * (sinA * l1);
}

static Mat4 capsuleXform(const Vec3& a, const Vec3& b, float r) {
    Vec3 ax = (b - a);
    float len = std::max(ax.len(), 0.01f);
    ax = ax / len;
    Vec3 up = std::abs(ax.y) < 0.95f ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
    Vec3 rgt = ax.cross(up).normalized();
    Vec3 up2 = rgt.cross(ax);
    Mat4 basis = Mat4::fromBasis(rgt, ax, up2, (a + b) * 0.5f);
    return Mat4::mul(basis, Mat4::scale({r * 2.f, len * 0.55f, r * 2.f}));
}

void Game::init(const TexSet& t) {
    tex = t;
    world.build(t);
    // skater/board meshes
    { MeshBuilder m; m.setColor({1,1,1}); m.capsule({0,-0.5f,0},{0,0.5f,0},0.5f,10); mCapsule = m.build(); }
    { MeshBuilder m; m.setColor({1,1,1}); m.sphere({0,0,0},1.f,12,8); mSphere = m.build(); }
    { MeshBuilder m; m.setColor({1,1,1}); m.box({0,0,0},{0.5f,0.5f,0.5f}); mBox = m.build(); }
    { MeshBuilder m; m.setColor({1,1,1}); m.deck(0.82f, 0.215f, 0.02f, 0.035f); mDeck = m.build(); }
    { MeshBuilder m; m.setColor({1,1,1}); m.deck(0.82f, 0.205f, 0.006f, 0.037f); mDeckTop = m.build(); }
    { // truck: baseplate, hanger, kingpin + bushings, axle along z
        MeshBuilder m; m.setColor({1,1,1});
        m.box({0, -0.015f, 0}, {0.05f, 0.012f, 0.055f});
        m.box({0, -0.045f, 0}, {0.035f, 0.02f, 0.045f});
        m.taper({0, -0.040f, -0.085f}, {0, -0.040f, 0.085f}, 0.022f, 0.022f, 8); // hanger bar
        m.cylinder({0.022f, -0.03f, 0}, {0.040f, -0.055f, 0}, 0.011f, 8);        // kingpin
        m.cylinder({0.030f, -0.040f, 0}, {0.040f, -0.052f, 0}, 0.018f, 8);       // bushing
        m.cylinder({0, -0.055f, -0.108f}, {0, -0.055f, 0.108f}, 0.010f, 8);      // axle
        mTruck = m.build();
    }
    { // wheel along z: urethane tyre + spoke marker so spin is visible
        MeshBuilder m; m.setColor({1,1,1});
        m.cylinder({0, 0, -0.021f}, {0, 0, 0.021f}, 0.027f, 16);
        m.box({0.015f, 0, 0}, {0.010f, 0.004f, 0.0225f});
        mWheel = m.build();
        MeshBuilder h; h.setColor({1,1,1});   // bearing hub / core ring
        h.cylinder({0, 0, -0.0225f}, {0, 0, 0.0225f}, 0.012f, 10);
        mWheelHub = h.build();
    }
    { // bolts on top of the deck (eight, two clusters of four)
        MeshBuilder m; m.setColor({1,1,1});
        for (int tI = -1; tI <= 1; tI += 2)
            for (int bx = -1; bx <= 1; bx += 2)
                for (int bz = -1; bz <= 1; bz += 2)
                    m.cylinder({tI * 0.26f + bx * 0.028f, 0.014f, bz * 0.030f},
                               {tI * 0.26f + bx * 0.028f, 0.020f, bz * 0.030f}, 0.005f, 6);
        mBolts = m.build();
    }
    { // tapered limb: radius 0.5 at y=-0.5 (start), 0.34 at y=+0.5 (end)
        MeshBuilder m; m.setColor({1,1,1});
        m.taper({0, -0.5f, 0}, {0, 0.5f, 0}, 0.5f, 0.34f, 12);
        mTaper = m.build();
    }
    { // shoe: sole slab + rounded upper with toe cap
        MeshBuilder so; so.setColor({1,1,1});
        so.box({0.01f, 0, 0}, {0.140f, 0.018f, 0.055f});
        mShoeSole = so.build();
        MeshBuilder up; up.setColor({1,1,1});
        up.sphere({0, 0, 0}, 1.f, 10, 6);
        mShoeUpper = up.build();
    }
    { // session marker: pole + flag
        MeshBuilder m; m.setColor({1,1,1});
        m.cylinder({0, 0, 0}, {0, 0.6f, 0}, 0.015f, 8);
        mMarker = m.build();
        MeshBuilder f; f.setColor({1,1,1});
        f.box({0.11f, 0.52f, 0}, {0.11f, 0.07f, 0.005f});
        mFlag = f.build();
    }
    s.pos = {-10, 0, 4}; s.yaw = -0.4f;
    s.state = S_GROUND;
}

Mat4 Game::boardMatrix() const {
    const Skater& s = this->s;
    if (s.state == S_BAIL) {
        Vec3 p = s.looseBoard.pos;
        Vec3 f(std::cos(s.yaw), 0, std::sin(s.yaw));
        Vec3 r = f.cross({0,1,0});
        Mat4 basis = Mat4::fromBasis(-r, {0,1,0}, f, p);
        return Mat4::mul(basis, Mat4::rotateAxis({0,0,1}, s.looseBoard.spin));
    }
    Vec3 f(std::cos(s.yaw), 0, std::sin(s.yaw));
    Vec3 n{0, 1, 0};
    if (s.state == S_GROUND) n = world.supportNormal(s.pos.x, s.pos.z, s.pos.y);
    if (s.state == S_GRIND && s.grindEdge >= 0 && !s.grindBoardslide) {
        // pitch board to the edge slope for 50-50
        auto& e = world.edges[s.grindEdge];
        Vec3 d = (e.b - e.a).normalized();
        if (d.dot(f) < 0) d = -d;
        Vec3 upG = (Vec3(0, 1, 0) - d * d.y).normalized();
        Vec3 rightG = d.cross(upG).normalized();
        Vec3 up2 = rightG.cross(d);
        float boardY = s.pos.y + 0.075f;
        Mat4 basis = Mat4::fromBasis(rightG, up2, d, {s.pos.x, boardY, s.pos.z});
        Mat4 m = basis;
        m = Mat4::mul(m, Mat4::rotateY(s.boardSpin));
        m = Mat4::mul(m, Mat4::rotateX(s.boardRoll));
        return m;
    }
    Vec3 fwd = (f - n * f.dot(n)).normalized();
    Vec3 right = fwd.cross(n).normalized();
    Vec3 up = right.cross(fwd);
    float boardY = s.pos.y + 0.075f; // wheels+trucks+deck height above surface
    Mat4 basis = Mat4::fromBasis(right, up, fwd, {s.pos.x, boardY, s.pos.z});
    // flip anims in board space
    Mat4 m = basis;
    m = Mat4::mul(m, Mat4::rotateY(s.boardSpin));
    m = Mat4::mul(m, Mat4::rotateX(s.boardRoll));
    // pop tilt
    if (s.popTimer > 0) m = Mat4::mul(m, Mat4::rotateZ(0)); // reserved
    return m;
}

void Game::score(int pts, const char* name) {
    s.lineScore += pts * s.mult;
    s.mult = std::min(s.mult + 1, 9);
    s.comboT = 3.0f;
    s.trickName = name;
    s.trickT = 2.2f;
}

void Game::doOllie(float power) {
    s.vel.y = 2.6f + power * 3.6f;
    s.state = S_AIR;
    s.airTime = 0;
    s.trickWindow = 0.45f;
    s.fallStart = s.pos.y;
    s.flip = F_NONE; s.flipPhase = 0; s.boardRoll = 0; s.boardSpin = 0;
    s.grab = G_NONE;
    s.popTimer = 0.18f;
    fx.dust(s.pos, 4, 0.5f);
}

void Game::startFlip(Flip f) {
    if (s.flip != F_NONE || s.state != S_AIR) return;
    s.flip = f;
    s.flipPhase = 0;
    const char* n = "";
    switch (f) {
    case F_KICK: n = "KICKFLIP"; break;
    case F_HEEL: n = "HEELFLIP"; break;
    case F_SHOVE: n = "POP SHOVE-IT"; break;
    case F_TREFLIP: n = "360 FLIP"; break;
    default: break;
    }
    int pts = f == F_TREFLIP ? 500 : (f == F_SHOVE ? 250 : 300);
    s.lineScore += pts * s.mult;
    s.mult = std::min(s.mult + 1, 9);
    s.comboT = 3.0f;
    s.trickName = n; s.trickT = 2.2f;
}

void Game::tryGrind() {
    int e = world.findGrindEdge(s.pos);
    if (e < 0) return;
    auto& g = world.edges[e];
    Vec3 ab = (g.b - g.a);
    Vec3 dir = ab.normalized();
    Vec3 f(std::cos(s.yaw), 0, std::sin(s.yaw));
    float align = std::abs(f.dot(dir));
    s.grindBoardslide = align < 0.55f;
    s.grindEdge = e;
    s.state = S_GRIND;
    s.balance = 0;
    s.grindDist = 0;
    // travel direction along the edge, signed with current velocity
    Vec3 dirV = s.vel.dot(dir) >= 0 ? dir : -dir;
    if (!s.grindBoardslide) s.yaw = std::atan2(dirV.z, dirV.x);
    float t = clampf((s.pos - g.a).dot(ab) / std::max(ab.dot(ab), 1e-5f), 0.f, 1.f);
    s.grindT = t;
    Vec3 c = g.a + ab * t;
    s.pos = {c.x, c.y + 0.02f, c.z};
    s.vel = dirV * std::max(s.vel.len() * 0.9f, 2.f);
    s.trickName = s.grindBoardslide ? "BOARDSLIDE" : "50-50";
    s.trickT = 2.2f;
    fx.sparks(s.pos, dir * -1.f, 6);
    shake = std::max(shake, 0.25f);
}

void Game::endGrind(bool popOut) {
    int pts = 100 + (int)(s.grindDist * 45.f);
    score(pts, s.grindBoardslide ? "BOARDSLIDE" : "50-50");
    s.grindEdge = -1;
    if (popOut) {
        s.vel.y = 3.6f;
        s.state = S_AIR;
        s.airTime = 0;
        s.trickWindow = 0.35f;
        s.fallStart = s.pos.y;
        s.flip = F_NONE; s.flipPhase = 0; s.boardRoll = 0; s.boardSpin = 0;
        s.grab = G_NONE;
    } else {
        s.state = S_AIR;
        s.airTime = 0.15f;
        s.trickWindow = 0.3f;
        s.fallStart = s.pos.y;
        s.flip = F_NONE; s.flipPhase = 0; s.boardRoll = 0; s.boardSpin = 0;
    }
}

void Game::bail(const char* text) {
    if (s.state == S_BAIL) return;
    s.state = S_BAIL;
    s.bailT = 0;
    s.bailText = text;
    s.flailSeed = (unsigned)(s.pos.x * 977 + s.pos.z * 131 + s.vel.x * 7) + 1;
    s.looseBoard.pos = s.pos + Vec3(0, 0.12f, 0);
    s.looseBoard.vel = s.vel * 0.7f + Vec3(randf(s.flailSeed) * 2 - 1, 2.5f, randf(s.flailSeed) * 2 - 1);
    s.looseBoard.spin = 0;
    s.lineScore = 0;
    s.mult = 1;
    s.grindEdge = -1;
    shake = std::max(shake, 0.8f);
    flash = 0.5f;
    fx.dust(s.pos, 14, 2.5f, s.vel * 0.3f);
}

void Game::land() {
    float impact = -s.vel.y;
    bool bad = (s.flip != F_NONE && s.flipPhase < 0.8f);
    bool upsideDown = std::fmod(std::abs(s.boardRoll), 6.28f) > 2.2f &&
                      std::fmod(std::abs(s.boardRoll), 6.28f) < 4.1f;
    if (bad) { bail("UNDER-ROTATED"); return; }
    if (upsideDown) { bail("LANDED PRIMO"); return; }
    if (impact > 17.f) { bail("SLAMMED HARD"); return; }
    s.state = S_GROUND;
    s.pos.y = world.supportHeight(s.pos.x, s.pos.z, s.pos.y + 0.3f);
    s.vel.y = 0;
    s.flip = F_NONE; s.grab = G_NONE;
    landKick = clampf(impact / 14.f, 0.f, 1.f);
    if (impact > 7.f) { shake = std::max(shake, 0.55f); fx.dust(s.pos, 12, 1.6f, s.vel * 0.2f); fx.ring(s.pos, 22, 3.8f); }
    else if (impact > 2.5f) { shake = std::max(shake, 0.2f); fx.dust(s.pos, 5, 0.9f); fx.ring(s.pos, 12, 2.0f); }
    if (s.airTime > 0.5f && s.trickName.empty()) score(50, "OLLIE");
    // bank the line
    if (s.lineScore > 0) { s.totalScore += s.lineScore; s.lineScore = 0; s.mult = 1; }
}

void Game::setMarkerHere() {
    hasMarker = true;
    markerPos = s.pos;
    markerYaw = s.yaw;
    s.trickName = "SESSION MARKER SET"; s.trickT = 1.4f;
}
void Game::teleportMarker() {
    if (!hasMarker) { s.trickName = "NO MARKER SET"; s.trickT = 1.2f; return; }
    s.pos = markerPos;
    s.yaw = markerYaw;
    s.vel = {0, 0, 0};
    s.state = S_GROUND;
    s.flip = F_NONE; s.flipPhase = 0; s.boardRoll = 0; s.boardSpin = 0;
    s.grab = G_NONE; s.grindT = 0; s.bailT = 0; s.popTimer = 0;
    s.lineScore = 0; s.mult = 1;
    flash = 0.25f;
}

void Game::gotoSpot(int i) {
    if (world.spots.empty()) return;
    spotIdx = ((i % (int)world.spots.size()) + (int)world.spots.size()) % (int)world.spots.size();
    const Spot& sp = world.spots[spotIdx];
    s.pos = sp.pos;
    s.pos.y = std::max(sp.pos.y, world.supportHeight(sp.pos.x, sp.pos.z, sp.pos.y + 1.f)) + 0.02f;
    s.yaw = sp.yaw;
    s.vel = {0, 0, 0};
    s.state = S_GROUND;
    s.lineScore = 0; s.mult = 1;
    flash = 0.25f;
    s.trickName = sp.name; s.trickT = 1.6f;
}

void Game::update(const Input& in, float dt) {
    Skater& s = this->s;
    if (in.setMarker) setMarkerHere();
    if (in.goMarker) teleportMarker();
    if (in.nextSpot) gotoSpot(spotIdx + 1);

    s.speed = std::hypot(s.vel.x, s.vel.z);
    s.wheelSpin += s.speed * dt / 0.027f;
    s.pushAnim = std::max(0.f, s.pushAnim - dt);
    s.trickT = std::max(0.f, s.trickT - dt);
    if (s.trickT <= 0) s.trickName.clear();
    s.popTimer = std::max(0.f, s.popTimer - dt);
    if (s.comboT > 0) { s.comboT -= dt; if (s.comboT <= 0 && s.lineScore > 0) { s.totalScore += s.lineScore; s.lineScore = 0; s.mult = 1; } }
    shake = dampf(shake, 0, 6, dt);
    flash = dampf(flash, 0, 7, dt);
    // wheel trail marks while rolling fast on the ground
    trailT -= dt;
    if (s.state == S_GROUND && s.speed > 5.f && trailT <= 0) {
        trailT = 0.04f;
        Vec3 tf(std::cos(s.yaw), 0, std::sin(s.yaw));
        Vec3 tr(-std::sin(s.yaw), 0, std::cos(s.yaw));
        float wy = s.pos.y + 0.02f;
        for (int sd = -1; sd <= 1; sd += 2) {
            Vec3 wp = s.pos - tf * 0.26f + tr * (0.115f * sd);
            wp.y = wy;
            fx.trail(wp, 0.028f);
        }
    }
    s.crouchVis = dampf(s.crouchVis, s.crouch, 12, dt);

    Vec3 f(std::cos(s.yaw), 0, std::sin(s.yaw));
    float steer = (in.left ? 1.f : 0.f) - (in.right ? 1.f : 0.f);

    switch (s.state) {
    case S_GROUND: {
        // crouch charge
        s.crouch = dampf(s.crouch, in.crouch ? 1.f : 0.f, in.crouch ? 8.f : 14.f, dt);
        static float prevCrouchKey = 0;
        bool released = prevCrouchKey > 0.5f && !in.crouch;
        prevCrouchKey = in.crouch ? 1 : 0;
        if ((released && s.crouch > 0.15f) || in.jump) {
            doOllie(in.jump ? 0.55f : s.crouch);
            s.crouch = 0;
            break;
        }
        // pushing
        if (in.push && s.pushAnim <= 0 && s.speed < PUSH_CAP) s.pushAnim = 0.75f;
        if (s.pushAnim > 0) s.vel += f * (PUSH_ACCEL * dt);
        // carving
        float yawRate = steer * (1.6f + s.speed * 0.12f);
        s.yaw += yawRate * dt;
        s.lean = dampf(s.lean, steer * 0.5f, 8, dt);
        float scrub = std::abs(yawRate) * 0.05f;
        // friction + slope
        Vec3 n = world.supportNormal(s.pos.x, s.pos.z, s.pos.y);
        Vec3 g(0, -GRAV, 0);
        Vec3 a = g - n * g.dot(n);           // gravity along surface
        s.vel += a * dt;
        float fr = 0.4f + scrub;
        if (in.brake) fr += 3.0f;
        s.vel.x -= s.vel.x * fr * dt;
        s.vel.z -= s.vel.z * fr * dt;
        if (s.speed > PUSH_CAP * 1.02f && s.pushAnim > 0) {
            Vec3 hv = s.vel * (1.f / std::max(s.speed, 0.01f));
            s.vel.x = hv.x * std::min(s.speed, 22.f); s.vel.z = hv.z * std::min(s.speed, 22.f);
        }
        s.vel.y = 0;
        // move
        Vec3 np = s.pos + Vec3(s.vel.x, 0, s.vel.z) * dt;
        bool wall = world.collideWalls(np, s.vel);
        s.pos.x = np.x; s.pos.z = np.z;
        float ground = world.supportHeight(s.pos.x, s.pos.z, s.pos.y + 0.3f);
        if (wall && s.speed > 7.f) { bail("SKATED INTO A WALL"); break; }
        if (ground < s.pos.y - 0.3f) {
            // rolled off an edge
            s.state = S_AIR;
            s.airTime = 0; s.fallStart = s.pos.y;
            s.trickWindow = 0.25f;
            s.flip = F_NONE; s.flipPhase = 0; s.boardRoll = 0; s.boardSpin = 0;
            s.grab = G_NONE;
        } else {
            s.pos.y = ground;
        }
        break;
    }
    case S_AIR: {
        s.airTime += dt;
        s.trickWindow -= dt;
        s.vel.y -= GRAV * dt;
        // trick input
        if (s.flip == F_NONE) {
            if (in.trick[0]) startFlip(F_KICK);
            else if (in.trick[1]) startFlip(F_HEEL);
            else if (in.trick[2]) startFlip(F_SHOVE);
            else if (in.trick[3]) startFlip(F_TREFLIP);
        }
        // flip animation
        if (s.flip != F_NONE && s.flipPhase < 1.f) {
            s.flipPhase = std::min(1.f, s.flipPhase + dt * 2.4f);
            float ph = s.flipPhase * (1.6f - 0.6f * s.flipPhase); // ease
            switch (s.flip) {
            case F_KICK:    s.boardRoll = -ph * 6.283f; break;
            case F_HEEL:    s.boardRoll = ph * 6.283f; break;
            case F_SHOVE:   s.boardSpin = ph * 3.1416f; break;
            case F_TREFLIP: s.boardRoll = -ph * 6.283f; s.boardSpin = ph * 6.283f; break;
            default: break;
            }
        }
        // grabs
        s.grab = G_NONE;
        if (in.grab[0]) s.grab = G_INDY;
        else if (in.grab[1]) s.grab = G_MELON;
        else if (in.grab[2]) s.grab = G_NOSE;
        else if (in.grab[3]) s.grab = G_TAIL;
        if (s.grab != G_NONE) {
            const char* gn = s.grab == G_INDY ? "INDY" : s.grab == G_MELON ? "MELON" :
                             s.grab == G_NOSE ? "NOSEGRAB" : "TAILGRAB";
            s.trickName = gn; s.trickT = 0.4f;
            s.lineScore += (int)(70 * dt * s.mult);
        }
        // move
        Vec3 np = s.pos + s.vel * dt;
        bool wall = world.collideWalls(np, s.vel);
        s.pos = np;
        if (wall) { bail(s.speed > 6.f ? "SLAMMED INTO A WALL" : "CLIPPED A WALL"); break; }
        float ground = world.supportHeight(s.pos.x, s.pos.z, s.pos.y + 0.25f);
        if (s.vel.y <= 0) {
            // try grind first when crossing an edge lip
            if (world.findGrindEdge(s.pos) >= 0 && s.pos.y < ground + 0.45f + 0.35f) {
                tryGrind();
                break;
            }
            if (s.pos.y <= ground + 0.02f) land();
        }
        break;
    }
    case S_GRIND: {
        auto& e = world.edges[s.grindEdge];
        Vec3 ab = e.b - e.a;
        Vec3 dir = ab.normalized();
        float sp = s.vel.dot(dir);   // signed speed along edge param
        Vec3 dirV = sp >= 0 ? dir : -dir;
        sp -= sp * 0.4f * dt; // grind friction
        if (in.jump) { endGrind(true); break; }
        s.vel = dir * sp;
        s.grindT += sp * dt / std::max(ab.len(), 0.01f);
        s.grindDist += std::abs(sp) * dt;
        // balance: drifts, corrected by steer input
        s.balance += (randf(s.flailSeed) - 0.5f) * 1.6f * dt + steer * 1.4f * dt;
        if (std::abs(s.balance) > 1.f) { bail("SLIPPED OUT"); break; }
        if (s.grindT >= 1.f || s.grindT <= 0.f) { endGrind(false); break; }
        Vec3 c = e.a + ab * s.grindT;
        s.pos = {c.x, c.y + 0.02f, c.z};
        if (e.rail && s.speed > 1.f) fx.sparks(s.pos - dirV * 0.1f, dirV * -1.f, 2);
        s.lean = dampf(s.lean, s.balance * 0.4f, 6, dt);
        break;
    }
    case S_BAIL: {
        s.bailT += dt;
        // body tumbles
        s.vel.y -= GRAV * dt;
        s.vel *= (1.f - 1.2f * dt);
        Vec3 np = s.pos + s.vel * dt;
        world.collideWalls(np, s.vel);
        s.pos = np;
        float ground = world.supportHeight(s.pos.x, s.pos.z, s.pos.y + 0.5f);
        if (s.pos.y < ground + 0.05f) {
            s.pos.y = ground + 0.05f;
            s.vel.y = std::abs(s.vel.y) > 2.f ? -s.vel.y * 0.3f : 0;
            s.vel.x *= 0.6f; s.vel.z *= 0.6f;
            if (randf(s.flailSeed) < 0.3f) fx.dust(s.pos, 2, 0.8f);
        }
        // loose board ballistic
        Board& b = s.looseBoard;
        b.vel.y -= GRAV * dt;
        b.pos += b.vel * dt;
        b.spin += dt * 9.f;
        float bg = world.supportHeight(b.pos.x, b.pos.z, b.pos.y + 0.3f);
        if (b.pos.y < bg + 0.03f) {
            b.pos.y = bg + 0.03f;
            b.vel.y = std::abs(b.vel.y) > 1.5f ? -b.vel.y * 0.35f : 0;
            b.vel.x *= 0.7f; b.vel.z *= 0.7f;
        }
        if (s.bailT > 1.5f) {
            // stand back up where we fell
            s.state = S_GROUND;
            s.pos.y = world.supportHeight(s.pos.x, s.pos.z, s.pos.y + 1.f);
            s.vel = {0, 0, 0};
            s.balance = 0; s.crouch = 0; s.lean = 0;
        }
        break;
    }
    }
    fx.update(dt);
}

static Mat4 taperXform(const Vec3& a, const Vec3& b, float r) {
    Vec3 ax = (b - a);
    float len = std::max(ax.len(), 0.01f);
    ax = ax / len;
    Vec3 up = std::abs(ax.y) < 0.95f ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
    Vec3 rgt = ax.cross(up).normalized();
    Vec3 up2 = rgt.cross(ax);
    Mat4 basis = Mat4::fromBasis(rgt, ax, up2, (a + b) * 0.5f);
    return Mat4::mul(basis, Mat4::scale({r * 2.f, len, r * 2.f}));
}
static Mat4 ballXform(const Vec3& p, float r) {
    return Mat4::mul(Mat4::translation(p), Mat4::scale({r, r, r}));
}

void Game::drawBoard(std::vector<DrawItem>& out, const Mat4& bm, bool loose) const {
    Mat4 truckOff[2] = {
        Mat4::mul(bm, Mat4::translation({0.26f, 0, 0})),
        Mat4::mul(bm, Mat4::translation({-0.26f, 0, 0})),
    };
    Material deckMat{tex.deckArt, 1.f, {1,1,1}, 0.4f, 40.f, 1.f, 0.1f, 0.f};
    Material gripMat{tex.grip, 1.4f, {1,1,1}, 0.12f, 20.f, 1.f, 0.f, 0.f};
    Material truckMat{tex.metal, 1.f, {0.85f,0.86f,0.9f}, 1.1f, 120.f, 1.f, 0.9f, 0.f};
    Material boltMat{0, 1.f, {0.55f,0.56f,0.6f}, 1.0f, 90.f, 1.f, 0.8f, 0.f};
    Material wheelMat{0, 1.f, {0.93f,0.88f,0.75f}, 0.5f, 60.f, 1.f, 0.15f, 0.f};
    Material hubMat{0, 1.f, {0.30f,0.31f,0.34f}, 0.9f, 80.f, 1.f, 0.7f, 0.f};
    out.push_back({&mDeck, bm, deckMat});
    out.push_back({&mDeckTop, Mat4::mul(bm, Mat4::translation({0, 0.012f, 0})), gripMat});
    out.push_back({&mBolts, bm, boltMat});
    for (int tI = 0; tI < 2; tI++) {
        out.push_back({&mTruck, truckOff[tI], truckMat});
        for (int wS = -1; wS <= 1; wS += 2) {
            Mat4 wm = Mat4::mul(truckOff[tI], Mat4::translation({0, -0.055f, 0.115f * wS}));
            Mat4 wh = wm; // hub does not need the spoke spin but keeps the same pivot
            wm = Mat4::mul(wm, Mat4::rotateAxis({0, 0, 1}, s.wheelSpin + tI * 1.7f + wS));
            out.push_back({&mWheel, wm, wheelMat});
            out.push_back({&mWheelHub, wh, hubMat});
        }
    }
    (void)loose;
}

void Game::drawSkater(std::vector<DrawItem>& out) const {
    const Skater& s = this->s;
    Mat4 bm = boardMatrix();
    if (s.state != S_BAIL) drawBoard(out, bm, false);

    // ---- pose ----
    Vec3 f(std::cos(s.yaw), 0, std::sin(s.yaw));
    Vec3 rgt(-std::sin(s.yaw), 0, std::cos(s.yaw));
    float cr = s.crouchVis;
    bool air = (s.state == S_AIR);
    bool bail_ = (s.state == S_BAIL);
    bool push = s.pushAnim > 0;
    float hipH = (0.95f - cr * 0.32f) + (air ? 0.15f : 0.f);
    Vec3 hipPos = s.pos + Vec3(0, bail_ ? 0.35f : hipH, 0);
    // bail: body topples over in about half a second, then flops on the ground
    float fall = bail_ ? smoothstepf(0.f, 0.45f, s.bailT) : 0.f;
    float flop = bail_ ? s.bailT * 7.f : 0.f;
    if (bail_) hipPos = s.pos + Vec3(0, lerpf(0.75f, 0.22f, fall) + 0.04f * std::sin(flop * 1.7f), 0);
    Vec3 bodyUp(0, 1, 0);
    if (bail_) bodyUp = (Vec3(0, 1, 0).lerp(f * 0.85f + rgt * 0.35f + Vec3(0, 0.15f, 0), fall)).normalized();
    Vec3 leanF = f * (cr * 0.10f + (air ? 0.02f : 0.f) + (push ? 0.05f : 0.f)) + rgt * (s.lean * 0.12f);
    if (s.state == S_GRIND) leanF = leanF + rgt * (s.balance * 0.1f);
    Vec3 neck = hipPos + bodyUp * 0.46f + (bail_ ? Vec3(0, 0, 0) : leanF);
    Vec3 head = neck + bodyUp * 0.17f + (bail_ ? Vec3(0, 0, 0) : f * (cr * 0.03f));

    // feet on board (or flailing)
    Vec3 footL, footR;
    if (bail_) {
        footL = hipPos + Vec3(std::sin(flop * 1.3f) * 0.35f + 0.25f, -0.15f + 0.25f * std::sin(flop * 2.1f), std::cos(flop * 0.9f) * 0.35f);
        footR = hipPos + Vec3(std::sin(flop * 1.1f + 2.f) * 0.4f - 0.2f, -0.18f + 0.25f * std::cos(flop * 1.7f), std::sin(flop * 1.4f) * 0.35f);
        footL = footL + f * 0.15f; footR = footR - f * 0.15f;
        if (footL.y < s.pos.y + 0.05f) footL.y = s.pos.y + 0.05f;
        if (footR.y < s.pos.y + 0.05f) footR.y = s.pos.y + 0.05f;
    } else {
        Vec3 up(0, 1, 0);
        footL = bm.transformPoint({0.24f, 0.028f, 0.025f});
        footR = bm.transformPoint({-0.24f, 0.028f, -0.025f});
        footL = footL + up * 0.02f; footR = footR + up * 0.02f;
        if (push) {
            // back foot pushes off behind
            float ph = s.pushAnim / 0.75f;
            footR = s.pos - f * (0.35f + 0.5f * (1 - ph)) + Vec3(0, 0.03f + 0.15f * ph, 0) - rgt * 0.12f;
        }
        if (s.grab == G_NOSE) footL = footL + f * -0.06f;
    }

    // legs via IK
    Vec3 hipL = hipPos - rgt * 0.10f, hipR = hipPos + rgt * 0.10f;
    Vec3 ankL = footL + Vec3(0, 0.085f, 0), ankR = footR + Vec3(0, 0.085f, 0);
    Vec3 kneeL = twoBoneIK(hipL, ankL, 0.42f, 0.42f, f * 0.7f - rgt * 0.15f);
    Vec3 kneeR = twoBoneIK(hipR, ankR, 0.42f, 0.42f, f * 0.7f + rgt * 0.15f);

    // clothing: warm red tee, dark denim, white/red sneakers, navy cap, brown hair
    Material shirt{tex.fabric, 1.f, {1,1,1}, 0.12f, 16.f, 0.9f, 0.f, 0.f};
    Material denim{tex.denim, 1.f, {1,1,1}, 0.1f, 14.f, 0.9f, 0.f, 0.f};
    Material skin{0, 1.f, {0.78f, 0.58f, 0.44f}, 0.15f, 20.f, 0.9f, 0.f, 0.f};
    Material sole{0, 1.f, {0.93f, 0.92f, 0.88f}, 0.2f, 20.f, 0.9f, 0.f, 0.f};
    Material upper{0, 1.f, {0.78f, 0.16f, 0.14f}, 0.3f, 40.f, 0.9f, 0.05f, 0.f};
    Material cap{0, 1.f, {0.08f, 0.10f, 0.20f}, 0.2f, 30.f, 0.9f, 0.f, 0.f};
    Material hair{0, 1.f, {0.20f, 0.13f, 0.08f}, 0.25f, 30.f, 0.9f, 0.f, 0.f};
    Material belt{0, 1.f, {0.10f, 0.09f, 0.08f}, 0.3f, 30.f, 0.9f, 0.f, 0.f};

    // thighs + shins (tapered), knee caps, shoes
    out.push_back({&mTaper, taperXform(hipL, kneeL, 0.085f), denim});
    out.push_back({&mTaper, taperXform(kneeL, ankL, 0.064f), denim});
    out.push_back({&mTaper, taperXform(hipR, kneeR, 0.085f), denim});
    out.push_back({&mTaper, taperXform(kneeR, ankR, 0.064f), denim});
    out.push_back({&mSphere, ballXform(kneeL, 0.060f), denim});
    out.push_back({&mSphere, ballXform(kneeR, 0.060f), denim});
    out.push_back({&mSphere, ballXform(hipL, 0.088f), denim});
    out.push_back({&mSphere, ballXform(hipR, 0.088f), denim});
    for (int ft = 0; ft < 2; ft++) {
        Vec3 fp = ft == 0 ? footL : footR;
        float yaw = s.yaw + (ft == 0 ? 0.15f : -0.15f);
        // mesh length lies along local x; rotateY convention matches the old shoe box
        Mat4 sm = Mat4::translation(fp + Vec3(0, 0.020f, 0)) * Mat4::rotateY(yaw);
        out.push_back({&mShoeSole, sm, sole});
        out.push_back({&mShoeUpper, Mat4::mul(Mat4::mul(sm, Mat4::translation({0.01f, 0.045f, 0})),
                       Mat4::scale({0.115f, 0.050f, 0.050f})), upper});
        // ankle cuff blends the shin into the shoe
        Vec3 ank = ft == 0 ? ankL : ankR;
        out.push_back({&mSphere, ballXform(ank, 0.056f), upper});
    }
    // torso: hips -> chest (wider at the shoulders), hem + belt
    Vec3 chest = neck - bodyUp * 0.04f;
    out.push_back({&mTaper, taperXform(hipPos - bodyUp * 0.02f, chest, 0.125f), shirt});
    out.push_back({&mSphere, Mat4::mul(Mat4::translation(chest - bodyUp * 0.06f),
                   Mat4::scale({0.150f, 0.115f, 0.140f})), shirt});             // shoulders / chest
    out.push_back({&mSphere, Mat4::mul(Mat4::translation(hipPos + Vec3(0, -0.03f, 0)),
                   Mat4::scale({0.130f, 0.100f, 0.120f})), denim});             // pelvis
    out.push_back({&mTaper, taperXform(hipPos + bodyUp * 0.05f, hipPos + bodyUp * 0.09f, 0.126f), belt});
    // neck, head, hair, cap
    out.push_back({&mTaper, taperXform(neck - bodyUp * 0.02f, head - bodyUp * 0.04f, 0.045f), skin});
    out.push_back({&mSphere, Mat4::mul(Mat4::translation(head),
                   Mat4::scale({0.108f, 0.125f, 0.105f})), skin});
    out.push_back({&mSphere, Mat4::mul(Mat4::translation(head - f * 0.035f + Vec3(0, 0.01f, 0)),
                   Mat4::scale({0.112f, 0.11f, 0.108f})), hair});               // hair mass behind the cap
    Mat4 capm = Mat4::translation(head + Vec3(0, 0.07f, 0)) * Mat4::rotateY(s.yaw);
    out.push_back({&mSphere, Mat4::mul(capm, Mat4::scale({0.122f, 0.085f, 0.120f})), cap});
    out.push_back({&mBox, Mat4::mul(Mat4::translation(head + f * 0.12f + Vec3(0, 0.060f, 0)),
                   Mat4::rotateY(s.yaw) * Mat4::scale({0.16f, 0.018f, 0.12f})), cap});
    out.push_back({&mSphere, ballXform(head + f * 0.095f + rgt * 0.035f + Vec3(0, 0.005f, 0), 0.012f), hair}); // eye L
    out.push_back({&mSphere, ballXform(head + f * 0.095f - rgt * 0.035f + Vec3(0, 0.005f, 0), 0.012f), hair}); // eye R

    // arms: counter-rotate shoulders with the carve
    Vec3 shTwist = f * (s.lean * 0.05f);
    Vec3 shoL = neck - rgt * 0.20f + Vec3(0, -0.04f, 0) - shTwist;
    Vec3 shoR = neck + rgt * 0.20f + Vec3(0, -0.04f, 0) + shTwist;
    Vec3 handL, handR;
    if (bail_) {
        handL = shoL + Vec3(std::sin(flop * 1.6f), -0.25f + 0.5f * std::sin(flop * 2.3f), std::cos(flop * 1.2f)) * 0.55f;
        handR = shoR + Vec3(std::sin(flop * 1.4f + 1.f), -0.25f + 0.5f * std::cos(flop * 2.0f), std::sin(flop * 1.7f)) * 0.55f;
        if (handL.y < s.pos.y + 0.04f) handL.y = s.pos.y + 0.04f;
        if (handR.y < s.pos.y + 0.04f) handR.y = s.pos.y + 0.04f;
    } else if (s.grab != G_NONE) {
        Vec3 gp;
        switch (s.grab) {
        case G_INDY:  gp = bm.transformPoint({0.10f, 0.0f, -0.11f}); break;
        case G_MELON: gp = bm.transformPoint({-0.05f, 0.0f, 0.11f}); break;
        case G_NOSE:  gp = bm.transformPoint({0.40f, 0.0f, 0.0f}); break;
        default:      gp = bm.transformPoint({-0.40f, 0.0f, 0.0f}); break;
        }
        handR = gp; // trailing hand grabs
        handL = shoL + Vec3(-0.25f, -0.28f, 0.15f) + f * 0.1f;
    } else {
        float swing = push ? std::sin((1 - s.pushAnim / 0.75f) * 6.28f) * 0.3f : 0;
        float outAmt = 0.22f + std::abs(s.lean) * 0.35f + (s.state == S_GRIND ? 0.15f : 0) + (air ? 0.10f : 0.f);
        handL = shoL + (rgt * -outAmt) + Vec3(0, -0.30f + cr * -0.05f + (air ? 0.12f : 0.f), 0) + f * (0.08f + swing);
        handR = shoR + (rgt * outAmt) + Vec3(0, -0.30f + cr * -0.05f + (air ? 0.12f : 0.f), 0) + f * (0.05f - swing);
        if (s.state == S_GRIND) {
            float wb = s.balance * 0.35f;
            handL = handL + Vec3(0, wb, 0) + f * 0.12f;
            handR = handR + Vec3(0, -wb, 0) + f * -0.05f;
        }
        if (cr > 0.5f) { // hands toward knees when crouched
            handL = handL.lerp(kneeL + Vec3(0, 0.05f, 0), 0.35f);
            handR = handR.lerp(kneeR + Vec3(0, 0.05f, 0), 0.35f);
        }
    }
    Vec3 elbL = twoBoneIK(shoL, handL, 0.30f, 0.27f, Vec3(0, -1, 0) - f * 0.4f - rgt * 0.4f);
    Vec3 elbR = twoBoneIK(shoR, handR, 0.30f, 0.27f, Vec3(0, -1, 0) - f * 0.4f + rgt * 0.4f);
    out.push_back({&mSphere, ballXform(shoL, 0.068f), shirt});
    out.push_back({&mSphere, ballXform(shoR, 0.068f), shirt});
    out.push_back({&mTaper, taperXform(shoL, elbL, 0.058f), shirt});   // short sleeve covers the upper arm
    out.push_back({&mTaper, taperXform(elbL, handL, 0.044f), skin});
    out.push_back({&mTaper, taperXform(shoR, elbR, 0.058f), shirt});
    out.push_back({&mTaper, taperXform(elbR, handR, 0.044f), skin});
    out.push_back({&mSphere, ballXform(elbL, 0.046f), skin});
    out.push_back({&mSphere, ballXform(elbR, 0.046f), skin});
    out.push_back({&mSphere, ballXform(handL, 0.048f), skin});
    out.push_back({&mSphere, ballXform(handR, 0.048f), skin});

    // bail: draw loose board separately
    if (s.state == S_BAIL) drawBoard(out, bm, true);

    // session marker
    if (hasMarker) {
        Mat4 mm = Mat4::translation(markerPos + Vec3(0, 0.02f, 0));
        out.push_back({&mMarker, mm, {0, 1.f, {0.2f, 0.2f, 0.2f}, 0.4f, 30.f, 1.f, 0.3f, 0.f}});
        Mat4 fm = Mat4::mul(Mat4::translation(markerPos), Mat4::rotateY(markerYaw));
        out.push_back({&mFlag, fm, {0, 1.f, {1.0f, 0.45f, 0.1f}, 0.3f, 30.f, 1.f, 0.f, 0.6f}});
    }
}

void Game::collectDraws(std::vector<DrawItem>& out) const {
    drawSkater(out);
}
