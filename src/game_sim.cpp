// Skater simulation (GL-free, unit tested): particles, physics state machine,
// Stick-Flick tricks, grinds, bail, scoring, session marker and spots.
#include "game.h"
#include <cmath>
#include <algorithm>

static const float GRAV = 12.5f;
static const float PUSH_ACCEL = 4.2f, PUSH_CAP = 9.0f;
static const float PI = 3.14159265f, TAU = 6.2831853f;

// Flip table, indexed by Flip. Roll < 0 = kickflip direction, spin > 0 = backside.
static const FlipDef kFlips[] = {
    //  flip           name               pts  rate  roll   spin   pitch  bump  pivotX
    {F_NONE,        "",                  0,  2.4f,  0,     0,     0,     0,    0},
    {F_KICK,        "KICKFLIP",        300,  2.4f, -TAU,   0,     0,     0,    0},
    {F_HEEL,        "HEELFLIP",        300,  2.4f,  TAU,   0,     0,     0,    0},
    {F_SHOVE,       "POP SHOVE-IT",    250,  2.6f,  0,     PI,    0,     0,    0},
    {F_TREFLIP,     "360 FLIP",        500,  2.0f, -TAU,   TAU,   0,     0,    0},
    {F_FS_SHOVE,    "FS SHOVE-IT",     250,  2.6f,  0,    -PI,    0,     0,    0},
    {F_LASER,       "LASER FLIP",      550,  2.0f,  TAU,  -TAU,   0,     0,    0},
    {F_HARD,        "HARDFLIP",        450,  2.2f, -TAU,  -PI,    0,     0.9f, 0},
    {F_VARIAL_KICK, "VARIAL KICKFLIP", 400,  2.2f, -TAU,   PI,    0,     0,    0},
    {F_VARIAL_HEEL, "VARIAL HEELFLIP", 400,  2.2f,  TAU,  -PI,    0,     0,    0},
    {F_IMPOSSIBLE,  "IMPOSSIBLE",      600,  2.0f,  0,     0,     TAU,   0,   -0.24f},
};
static_assert(sizeof(kFlips) / sizeof(kFlips[0]) == F_COUNT, "flip table out of sync with enum Flip");

const FlipDef& flipDef(Flip f) {
    return (f > F_NONE && f < F_COUNT) ? kFlips[f] : kFlips[0];
}

Flip gestureFlip(GestureId id) {
    switch (id) {
    case GS_KICKFLIP: case GS_NOLLIE_KICK: return F_KICK;
    case GS_HEELFLIP: case GS_NOLLIE_HEEL: return F_HEEL;
    case GS_SHOVE: case GS_NOLLIE_SHOVE: return F_SHOVE;
    case GS_FS_SHOVE: case GS_NOLLIE_FS_SHOVE: return F_FS_SHOVE;
    case GS_TREFLIP: case GS_NOLLIE_TRE: return F_TREFLIP;
    case GS_LASER: case GS_NOLLIE_LASER: return F_LASER;
    case GS_HARDFLIP: return F_HARD;
    case GS_VARIAL_KICK: return F_VARIAL_KICK;
    case GS_VARIAL_HEEL: return F_VARIAL_HEEL;
    case GS_IMPOSSIBLE: case GS_NOLLIE_IMPOSSIBLE: return F_IMPOSSIBLE;
    default: return F_NONE;
    }
}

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

void Game::resetSim(bool buildWorld) {
    if (buildWorld) world.buildCollision();
    s = Skater();
    s.pos = {-10, 0, 4}; s.yaw = -0.4f;
    s.state = S_GROUND;
    fx = Particles();
    flick.reset();
    hasMarker = false;
    spotIdx = -1;
    shake = flash = fovBoost = trailT = landKick = 0;
}

void Game::score(int pts, const char* name) {
    s.lineScore += pts * s.mult;
    s.mult = std::min(s.mult + 1, 9);
    s.comboT = 3.0f;
    s.trickName = name;
    s.trickT = 2.2f;
}

void Game::doOllie(float power, bool nollie) {
    s.vel.y = 2.6f + power * 3.6f;
    s.state = S_AIR;
    s.airTime = 0;
    s.trickWindow = 0.45f;
    s.fallStart = s.pos.y;
    s.resetBoardAnim();
    s.nollie = nollie;
    s.grab = G_NONE;
    s.popTimer = 0.18f;
    fx.dust(s.pos, 4, 0.5f);
}

void Game::startFlip(Flip f) {
    if (f == F_NONE || s.flip != F_NONE || s.state != S_AIR) return;
    const FlipDef& d = flipDef(f);
    s.flip = f;
    s.flipPhase = 0;
    int pts = d.points + (s.nollie ? 50 : 0);
    s.lineScore += pts * s.mult;
    s.mult = std::min(s.mult + 1, 9);
    s.comboT = 3.0f;
    s.trickName = std::string(s.nollie ? "NOLLIE " : "") + d.name;
    s.trickT = 2.2f;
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
        s.resetBoardAnim();
        s.grab = G_NONE;
    } else {
        s.state = S_AIR;
        s.airTime = 0.15f;
        s.trickWindow = 0.3f;
        s.fallStart = s.pos.y;
        s.resetBoardAnim();
    }
    s.nollie = false;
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
    auto flipped = [](float a) {
        float r = std::fmod(std::abs(a), 6.28f);
        return r > 2.2f && r < 4.1f;
    };
    bool upsideDown = flipped(s.boardRoll) || flipped(s.boardPitch);
    if (bad) { bail("UNDER-ROTATED"); return; }
    if (upsideDown) { bail("LANDED PRIMO"); return; }
    if (impact > 17.f) { bail("SLAMMED HARD"); return; }
    s.state = S_GROUND;
    s.pos.y = world.supportHeight(s.pos.x, s.pos.z, s.pos.y + 0.3f);
    s.vel.y = 0;
    s.resetBoardAnim(); s.grab = G_NONE;
    landKick = clampf(impact / 14.f, 0.f, 1.f);
    if (impact > 7.f) { shake = std::max(shake, 0.55f); fx.dust(s.pos, 12, 1.6f, s.vel * 0.2f); fx.ring(s.pos, 22, 3.8f); }
    else if (impact > 2.5f) { shake = std::max(shake, 0.2f); fx.dust(s.pos, 5, 0.9f); fx.ring(s.pos, 12, 2.0f); }
    if (s.airTime > 0.5f && s.trickName.empty()) score(50, s.nollie ? "NOLLIE" : "OLLIE");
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
    s.resetBoardAnim(); s.nollie = false;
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
    // Stick-Flick: sampled every substep (120 Hz)
    Gesture gest = flick.update(in.rsX, in.rsY, dt);
    Flip gestFlip = gestureFlip(gest.id);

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
    // left stick x > 0 is right, steer > 0 turns left (yaw grows)
    float steer = clampf((in.left ? 1.f : 0.f) - (in.right ? 1.f : 0.f) - in.lsX, -1.f, 1.f);

    switch (s.state) {
    case S_GROUND: {
        // crouch: right stick held back / forward (Stick-Flick charge) or the crouch key
        bool load = in.crouch || flick.charging();
        s.crouch = dampf(s.crouch, load ? 1.f : 0.f, load ? 8.f : 14.f, dt);
        bool released = s.prevCrouchKey && !in.crouch;
        s.prevCrouchKey = in.crouch;
        if (gest.pops()) {
            // pull back + flick: pop, and start the flip right away when the stroke had one
            doOllie(gest.power, gest.family == FAM_NOSE);
            startFlip(gestFlip);
            s.crouch = 0;
            break;
        }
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
            s.resetBoardAnim(); s.nollie = false;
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
        // late flick: any flip gesture in the air starts a flip if none is running
        if (gestFlip != F_NONE) startFlip(gestFlip);
        // flip animation (curves from the flip table)
        if (s.flip != F_NONE && s.flipPhase < 1.f) {
            const FlipDef& d = flipDef(s.flip);
            s.flipPhase = std::min(1.f, s.flipPhase + dt * d.rate);
            float ph = s.flipPhase * (1.6f - 0.6f * s.flipPhase); // ease
            s.boardRoll = ph * d.roll;
            s.boardSpin = ph * d.spin;
            s.boardPitch = ph * d.pitch + d.pitchBump * std::sin(s.flipPhase * PI);
        }
        // grabs: front hand (left trigger / Q) melon, with the left stick forward nosegrab;
        // back hand (right trigger / E) indy, with the left stick back tailgrab
        s.grab = G_NONE;
        if (in.grab[0]) s.grab = G_INDY;
        else if (in.grab[1]) s.grab = G_MELON;
        else if (in.grab[2]) s.grab = G_NOSE;
        else if (in.grab[3]) s.grab = G_TAIL;
        else if (in.grabR) s.grab = in.lsY < -0.5f ? G_TAIL : G_INDY;
        else if (in.grabL) s.grab = in.lsY > 0.5f ? G_NOSE : G_MELON;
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
        if (in.jump || gest.pops() || gestFlip != F_NONE) {
            // pop out of the grind, flip out if the stroke had a flip
            bool nose = gest.family == FAM_NOSE;
            endGrind(true);
            s.nollie = nose && gest.pops();
            startFlip(gestFlip);
            break;
        }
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
