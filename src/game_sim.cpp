// Skater simulation (GL-free, unit tested): particles, physics state machine,
// Stick-Flick tricks, body spins, reverts, manuals, powerslides, grinds and slides,
// wallrides, slow motion, bail with slam score, scoring, session marker and spots,
// Spot Challenge hooks and the event queue for sound. Ground velocity follows the
// surface tangent: lip launches, vert airs, drop-ins and slope landings.
#include "game.h"
#include <cmath>
#include <cstdlib>
#include <string>
#include <algorithm>

static const float GRAV = 12.5f;
// A push starts below PUSH_CAP; its thrust fades towards PUSH_TOP (the leg cannot kick
// faster than the board rolls), so pushing levels off a little above the cap.
static const float PUSH_ACCEL = 4.6f, PUSH_CAP = 9.0f, PUSH_TOP = 11.f;
static const float PI = 3.14159265f, TAU = 6.2831853f;
static const float DEG = PI / 180.f;
static const float GRIP = 10.f;              // how fast the wheels pull the velocity onto the heading
static const float SLIDE_FRICTION = 3.6f;    // extra friction while powersliding
// Rolling: constant wheel/bearing resistance plus quadratic air drag, so a push rolls
// out far (5 m/s coasts about 40 m) while high speeds still level off downhill.
static const float ROLL_RESIST = 0.25f;      // m/s^2, never reverses the velocity
static const float AIR_DRAG = 0.005f;        // 1/m, deceleration = AIR_DRAG * v^2
static const float BRAKE_FRICTION = 3.0f;    // extra linear friction while foot braking
static const float SPIN_OK = 35.f * DEG;     // landing tolerance around a multiple of 180
static const float WALL_MAX_ANGLE = 40.f * DEG;
static const float AIR_GRAZE = 3.5f;          // m/s into a wall below which an air touch does not bail
static const float WALLRIDE_TIME = 0.9f;
static const float GRIND_EXIT_R = 0.3f;      // edges this close to the last grind exit are skipped
static const float JOINT_MIN_COS = 0.82f;    // joined edge within about 35 degrees: same grind
static const float GRIND_STALL_SPEED = 0.5f; // slower than this the rider drops off the edge
static const float SLOWMO_SCALE = 0.45f, SLOWMO_TIME = 0.8f;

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

// Grind / slide table, indexed by GrindType (pose fields: see GrindDef in game.h).
static const GrindDef kGrinds[] = {
    //  type            name             pts  /m   slide  yawOff        pitch   shiftX  roll
    {GT_5050,       "50-50",          100, 45, false, 0,            0,      0,      0},
    {GT_NOSEGRIND,  "NOSEGRIND",      150, 55, false, 0,           -0.22f, -0.26f,  0},
    {GT_50,         "5-0",            140, 55, false, 0,            0.22f,  0.26f,  0},
    {GT_CROOKED,    "CROOKED GRIND",  180, 60, false, 0.35f,       -0.20f, -0.26f,  0.15f},
    {GT_SMITH,      "SMITH GRIND",    200, 60, false, 0.15f,       -0.25f,  0.26f,  0.35f},
    {GT_FEEBLE,     "FEEBLE GRIND",   200, 60, false, -0.30f,      -0.12f,  0.26f, -0.20f},
    {GT_BOARDSLIDE, "BOARDSLIDE",     120, 50, true,  PI * 0.5f,    0,      0,      0},
    {GT_NOSESLIDE,  "NOSESLIDE",      160, 55, true,  PI * 0.45f,   0.12f, -0.34f,  0},
    {GT_TAILSLIDE,  "TAILSLIDE",      160, 55, true,  PI * 0.45f,  -0.12f,  0.34f,  0},
    {GT_LIPSLIDE,   "LIPSLIDE",       170, 55, true, -PI * 0.5f,    0,      0,      0},
};
static_assert(sizeof(kGrinds) / sizeof(kGrinds[0]) == GT_COUNT, "grind table out of sync with enum GrindType");

// Procedural body part names for the slam score.
static const char* kSlamParts[] = {
    "LEFT WRIST", "RIGHT WRIST", "TAILBONE", "RIBS", "LEFT KNEE", "RIGHT KNEE",
    "LEFT ELBOW", "RIGHT ELBOW", "COLLARBONE", "LEFT ANKLE", "RIGHT ANKLE", "SHIN",
    "SHOULDER", "HIP", "CHIN", "PRIDE",
};

const FlipDef& flipDef(Flip f) {
    return (f > F_NONE && f < F_COUNT) ? kFlips[f] : kFlips[0];
}

const GrindDef& grindDef(GrindType t) {
    return (t >= 0 && t < GT_COUNT) ? kGrinds[t] : kGrinds[0];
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

static const char* grabName(Grab g) {
    switch (g) {
    case G_INDY: return "INDY";
    case G_MELON: return "MELON";
    case G_NOSE: return "NOSEGRAB";
    case G_TAIL: return "TAILGRAB";
    default: return "";
    }
}

// Right stick inside the manual band: slightly back = manual (-1), slightly forward =
// nose manual (+1), below the ollie range so a full pull still loads a pop.
static int manualBand(float x, float y) {
    if (std::abs(x) > 0.35f) return 0;
    if (y <= -0.3f && y >= -0.7f) return -1;
    if (y >= 0.3f && y <= 0.7f) return 1;
    return 0;
}

// Clears spin, revert, slide and manual display state (teleport, spot jump, bail).
static void resetRide(Skater& s) {
    s.bodySpin = s.spinRate = s.carveRate = 0;
    s.revertYaw = s.revertTarget = 0;
    s.powerslide = false; s.slideYaw = 0; s.slideDist = 0;
    s.manualPitch = 0; s.manualHoldT = s.manualOffT = 0; s.manualDist = 0; s.manualTime = 0;
    s.balance = 0;
    s.wallT = 0; s.wallCooldown = 0;
    s.grindExitR = 0;
    s.dispYawOff = s.dispPitchOff = 0;   // bail and teleports (a landing lets them decay)
}

Vec3 Game::grindBoardDir() const {
    Vec3 f(std::cos(s.yaw), 0, std::sin(s.yaw));
    if (s.grindEdge < 0 || s.grindEdge >= (int)world.edges.size()) return f;
    const GrindEdge& e = world.edges[s.grindEdge];
    Vec3 d = (e.b - e.a).normalized();
    if (d.dot(f) < 0) d = -d;
    float slope = std::asin(clampf(d.y, -1.f, 1.f)) + s.dispPitchOff;
    float head = std::atan2(d.z, d.x) + s.dispYawOff;
    float ch = std::cos(slope);
    return {ch * std::cos(head), std::sin(slope), ch * std::sin(head)};
}

// Grind edge in reach of the skater. In the air after rolling off an edge (exit zone
// set) the edges at the exit point are skipped, and so is any edge the skater crosses
// at more than the joint angle: rolling off a ledge corner does not turn him onto the
// perpendicular edge, a hip line or a lip below.
static int grindEdgeInReach(const World& w, const Skater& s) {
    if (s.grindExitR <= 0) return w.findGrindEdge(s.pos);
    float h = std::hypot(s.vel.x, s.vel.z);
    Vec3 travel = h > 0.5f ? Vec3(s.vel.x / h, 0, s.vel.z / h) : Vec3(0, 0, 0);
    return w.findGrindEdge(s.pos, &s.grindExit, s.grindExitR, h > 0.5f ? &travel : nullptr, JOINT_MIN_COS);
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
    if (buildWorld) { world.buildCollision(); drops.clear(); }
    building = false;
    buildMsg = "";
    s = Skater();
    s.pos = {-10, 0, 4}; s.yaw = -0.4f;
    s.state = S_GROUND;
    fx = Particles();
    flick.reset();
    hasMarker = false;
    spotIdx = -1;
    shake = flash = fovBoost = trailT = landKick = 0;
    timeScale = 1.f; slowT = 0;
    cur = Input();
    challenges.build(world.spots);
    events.clear();
    replay.clear();
    replaying = false;
    ambient.spawn(world, AMBIENT_SEED);
}

void Game::pushEvent(GameEventType t, float v) {
    events.push_back({t, v});
    if (events.size() > 256) events.erase(events.begin());   // nobody reads (tests): stay small
}

void Game::startChallenge(int i) {
    if (i < 0 || i >= (int)challenges.list.size()) return;
    gotoSpot(challenges.list[i].spot);
    challenges.start(i);
    s.trickName = challenges.list[i].name; s.trickT = 2.2f;
}

void Game::abortChallenge() {
    if (!challenges.running()) return;
    challenges.abort();
    s.trickName = "CHALLENGE ABORTED"; s.trickT = 1.6f;
}

void Game::logTrick(const std::string& name) {
    if (name.empty()) return;
    if (!s.lineOpen) { s.comboLog.clear(); s.lineOpen = true; s.lineTricks = 0; }
    s.comboLog.push_back(name);
    while (s.comboLog.size() > 5) s.comboLog.pop_front();
    s.lineTricks++;
    challenges.onTrick(name, 0, s.pos);
    pushEvent(EV_TRICK);
}

void Game::score(int pts, const std::string& name) {
    s.lineScore += pts * s.mult;
    s.mult = std::min(s.mult + 1, 9);
    s.comboT = 3.0f;
    s.trickName = name;
    s.trickT = 2.2f;
    logTrick(name);
}

void Game::bankLine() {
    if (s.lineScore > 0) {
        s.totalScore += s.lineScore;
        challenges.onLand(s.lineScore, s.lineTricks);
    }
    s.lineScore = 0;
    s.mult = 1;
    s.lineOpen = false;
}

std::string Game::airTrickName() const {
    std::string n;
    auto add = [&](const std::string& p) { if (!n.empty()) n += ' '; n += p; };
    if (s.switchStance) add("SWITCH");
    if (s.nollie) add("NOLLIE");
    long k = std::lround(s.bodySpin / PI);
    if (k != 0) {
        long a = std::labs(k);
        if (a == 1) {
            bool fs = (k > 0) != s.switchStance;
            add(fs ? "FS 180" : "BS 180");
        } else {
            add(std::to_string(a * 180));
        }
    }
    if (s.flip != F_NONE) add(flipDef(s.flip).name);
    if (s.grab != G_NONE) add(grabName(s.grab));
    return n;
}

int Game::airParts() const {
    int n = 0;
    if (std::abs(s.bodySpin) > PI * 0.75f) n++;
    if (s.flip != F_NONE) n++;
    if (s.grab != G_NONE) n++;
    return n;
}

void Game::leaveGround(float trickWindow) {
    if (s.state == S_MANUAL) endManual();
    if (s.powerslide) endPowerslide();
    s.state = S_AIR;
    s.airTime = 0; s.fallStart = s.pos.y;
    s.trickWindow = trickWindow;
    s.resetBoardAnim(); s.nollie = false;
    s.grab = G_NONE;
    s.bodySpin = 0; s.spinRate = s.carveRate * 0.8f;
    s.manualPitch = 0;
    s.slowMoUsed = false;
    s.popped = false;
}

void Game::doOllie(float power, bool nollie) {
    if (s.state == S_MANUAL) endManual();
    if (s.powerslide) endPowerslide();
    // pop on top of the surface velocity when rolling up a ramp (down slopes pop as on flat)
    s.vel.y = std::max(s.vel.y, 0.f) + 2.6f + power * 3.6f;
    s.state = S_AIR;
    s.airTime = 0;
    s.trickWindow = 0.45f;
    s.fallStart = s.pos.y;
    s.resetBoardAnim();
    s.nollie = nollie;
    s.grab = G_NONE;
    s.popTimer = 0.18f;
    // carve momentum carries into the body spin
    s.bodySpin = 0; s.spinRate = s.carveRate * 0.8f;
    s.manualPitch = 0;
    s.slowMoUsed = false;
    s.popped = true;
    fx.dust(s.pos, 4, 0.5f);
    pushEvent(EV_POP, power);
}

void Game::startFlip(Flip f) {
    if (f == F_NONE || s.flip != F_NONE || s.state != S_AIR) return;
    const FlipDef& d = flipDef(f);
    s.flip = f;
    s.flipPhase = 0;
    int pts = d.points + (s.nollie ? 50 : 0) + (s.switchStance ? 50 : 0);
    s.lineScore += pts * s.mult;
    s.mult = std::min(s.mult + 1, 9);
    s.comboT = 3.0f;
    s.trickName = airTrickName();
    s.trickT = 2.2f;
}

void Game::tryGrind(float stickX, float stickY) {
    int e = grindEdgeInReach(world, s);
    if (e < 0) return;
    auto& g = world.edges[e];
    Vec3 ab = (g.b - g.a);
    Vec3 dir = ab.normalized();
    // travel direction along the edge, signed with current velocity; when the skater
    // comes in (almost) straight across, the board heading picks the direction
    float along = s.vel.x * dir.x + s.vel.z * dir.z;
    if (std::abs(along) < 0.5f) {
        float h = s.yaw + s.bodySpin;
        along = std::cos(h) * dir.x + std::sin(h) * dir.z;
    }
    Vec3 dirV = along >= 0 ? dir : -dir;
    float travelYaw = std::atan2(dirV.z, dirV.x);
    // board angle to the edge: heading plus the body spin of this air
    float rel = wrapAngle(s.yaw + s.bodySpin - travelYaw);
    float align = std::abs(std::cos(rel));
    bool slide = align < 0.55f;
    // air trick before the grind goes into the combo list
    if (s.flip != F_NONE || s.grab != G_NONE || std::abs(s.bodySpin) > PI * 0.75f) logTrick(airTrickName());

    GrindType t;
    if (!slide) {
        if (std::cos(rel) < 0) s.switchStance = !s.switchStance;   // rode onto it backwards
        if (stickY < -0.3f && std::abs(stickX) > 0.4f) t = stickX < 0 ? GT_SMITH : GT_FEEBLE;
        else if (stickY > 0.3f && std::abs(stickX) > 0.4f) t = GT_CROOKED;
        else if (stickY > 0.5f) t = GT_NOSEGRIND;
        else if (stickY < -0.5f) t = GT_50;
        else t = GT_5050;
        s.grindSide = stickX < 0 ? -1.f : 1.f;
    } else {
        Vec3 perp(-dirV.z, 0, dirV.x);
        float across = std::abs(s.vel.dot(perp));
        if (stickY > 0.5f) t = GT_NOSESLIDE;
        else if (stickY < -0.5f) t = GT_TAILSLIDE;
        else if (!g.rail && across > 2.f) t = GT_LIPSLIDE;
        else t = GT_BOARDSLIDE;
        s.grindSide = std::sin(rel) >= 0 ? 1.f : -1.f;
    }
    // the stick was read as a grind pose: a free stroke still running is no late flick
    // (on a short edge its release would come in the air after the exit)
    flick.cancelFree();
    s.grindExitR = 0;
    s.grindType = t;
    s.grindEdge = e;
    s.state = S_GRIND;
    s.balance = 0;
    s.grindDist = 0;
    s.yaw = travelYaw;
    s.dispYawOff = s.dispPitchOff = 0;
    s.bodySpin = 0; s.spinRate = 0;
    s.resetBoardAnim();
    s.grab = G_NONE;
    float tt = clampf((s.pos - g.a).dot(ab) / std::max(ab.dot(ab), 1e-5f), 0.f, 1.f);
    s.grindT = tt;
    Vec3 c = g.a + ab * tt;
    s.pos = {c.x, c.y + 0.02f, c.z};
    s.vel = dirV * std::max(s.vel.len() * 0.9f, 2.f);
    s.trickName = std::string(s.switchStance ? "SWITCH " : "") + grindDef(t).name;
    s.trickT = 2.2f;
    fx.sparks(s.pos, dir * -1.f, 6);
    shake = std::max(shake, 0.25f);
    pushEvent(EV_GRIND_START, g.rail ? 1.f : 0.f);
}

void Game::endGrind(bool popOut) {
    const GrindDef& gd = grindDef(s.grindType);
    int pts = gd.points + (int)(s.grindDist * gd.perMeter);
    score(pts, std::string(s.switchStance ? "SWITCH " : "") + gd.name);
    challenges.onGrind(s.grindDist);
    pushEvent(EV_GRIND_END, s.grindDist);
    if (popOut) {
        s.grindEdge = -1;
        pushEvent(EV_POP, 0.5f);
        s.vel.y = 3.6f;
        s.state = S_AIR;
        s.airTime = 0;
        s.trickWindow = 0.35f;
        s.fallStart = s.pos.y;
        s.resetBoardAnim();
        s.grab = G_NONE;
    } else {
        // rolled off the end (or stalled): that end stays within findGrindEdge reach for
        // a moment, and so does every edge meeting it at a ledge corner. Without the
        // exit zone the skater snaps back onto one of them and scores it again
        if (s.grindEdge >= 0 && s.grindEdge < (int)world.edges.size()) {
            const GrindEdge& ge = world.edges[s.grindEdge];
            s.grindExit = ge.a + (ge.b - ge.a) * clampf(s.grindT, 0.f, 1.f);
            s.grindExitR = GRIND_EXIT_R;
        }
        s.grindEdge = -1;
        s.state = S_AIR;
        s.airTime = 0.15f;
        s.trickWindow = 0.3f;
        s.fallStart = s.pos.y;
        s.resetBoardAnim();
    }
    s.bodySpin = 0; s.spinRate = 0;
    s.slowMoUsed = false;
    s.popped = false;
    s.nollie = false;
}

void Game::startManual(bool nose) {
    if (s.powerslide) endPowerslide();
    s.state = S_MANUAL;
    s.manualNose = nose;
    s.balance = 0;
    s.manualOffT = s.manualHoldT = 0;
    s.manualDist = 0;
    s.manualTime = 0;
    s.trickName = nose ? "NOSE MANUAL" : "MANUAL";
    s.trickT = 2.2f;
}

void Game::endManual() {
    std::string name = std::string(s.switchStance ? "SWITCH " : "") + (s.manualNose ? "NOSE MANUAL" : "MANUAL");
    if (s.manualTime >= MANUAL_MIN_TIME && s.manualDist >= MANUAL_MIN_DIST) {
        int pts = 60 + (int)(s.manualDist * 35.f);
        bool repeat = s.lineOpen && !s.comboLog.empty() &&
                      s.comboLog.back().find("MANUAL") != std::string::npos;
        if (repeat) {
            // back-to-back manual: distance points only, halved with every repeat, at
            // the current multiplier; no base, no multiplier, no new trick
            s.manualRepeats++;
            float rate = std::pow(MANUAL_REPEAT_RATE, (float)s.manualRepeats);
            int rep = (int)(s.manualDist * 35.f * rate);
            s.lineScore += rep * s.mult;
            s.comboT = 3.0f;
            s.trickName = name; s.trickT = 2.2f;
        } else {
            s.manualRepeats = 0;
            score(pts, name);
        }
    }
    challenges.onManual(s.manualDist);
    s.manualDist = 0;
    s.manualTime = 0;
    s.balance = 0;
    s.manualOffT = s.manualHoldT = 0;
}

void Game::endPowerslide() {
    if (!s.powerslide) return;
    s.powerslide = false;
    if (s.slideDist > 0.4f) score(80 + (int)(s.slideDist * 30.f), "POWERSLIDE");
    s.slideDist = 0;
}

void Game::startWallride(const WallHit& h) {
    s.state = S_WALLRIDE;
    s.wallN = h.normal;
    s.wallTop = h.top;
    s.wallT = 0;
    // collideWalls already removed the velocity into the wall: ride along it
    Vec3 along(s.vel.x, 0, s.vel.z);
    if (along.len() > 0.1f) s.yaw = std::atan2(along.z, along.x);
    s.vel.y = std::max(s.vel.y, 0.f) + 1.2f;
    s.bodySpin = 0; s.spinRate = 0;
    s.resetBoardAnim();
    s.grab = G_NONE;
    s.trickName = "WALLRIDE"; s.trickT = 2.2f;
    fx.dust(s.pos - s.wallN * 0.2f, 6, 0.8f);
    shake = std::max(shake, 0.2f);
}

void Game::endWallride(bool wallie) {
    score(120 + (int)(s.wallT * 250.f), "WALLRIDE");
    if (wallie) {
        s.vel += s.wallN * 3.0f;
        s.vel.y = std::max(s.vel.y, 0.f) + 3.8f;
        score(250, "WALLIE");
        pushEvent(EV_POP, 0.7f);
        fx.dust(s.pos - s.wallN * 0.2f, 8, 1.0f);
    } else {
        s.vel += s.wallN * 1.2f;
    }
    s.state = S_AIR;
    s.airTime = 0;
    s.trickWindow = 0.35f;
    s.fallStart = s.pos.y;
    s.resetBoardAnim();
    s.nollie = false;
    s.grab = G_NONE;
    s.slowMoUsed = false;
    s.popped = false;
    s.wallCooldown = 0.35f;
}

void Game::bail(const char* text) {
    if (s.state == S_BAIL) return;
    int prev = s.state;
    s.state = S_BAIL;
    s.bailT = 0;
    s.bailText = text;
    s.flailSeed = (unsigned)(s.pos.x * 977 + s.pos.z * 131 + s.vel.x * 7) + 1;
    // slam score: impact speed, fall height, later the tumble
    float impact = s.vel.len();
    bool airborne = prev == S_AIR || prev == S_WALLRIDE || prev == S_GRIND;
    float height = airborne ? std::max(0.f, s.fallStart - s.pos.y) : 0.f;
    s.slamScore = 50 + (int)(impact * 35.f + height * 120.f);
    s.slamAcc = 0;
    s.slamParts.clear();
    int nParts = 1 + (impact > 8.f) + (height > 2.f) + (impact > 14.f);
    const int total = (int)(sizeof(kSlamParts) / sizeof(kSlamParts[0]));
    unsigned seed = s.flailSeed * 2654435761u + 17;
    for (int i = 0; i < nParts; i++) {
        const char* p = kSlamParts[(int)(randf(seed) * total) % total];
        if (std::find(s.slamParts.begin(), s.slamParts.end(), p) == s.slamParts.end())
            s.slamParts.push_back(p);
    }
    s.looseBoard.pos = s.pos + Vec3(0, 0.12f, 0);
    s.looseBoard.vel = s.vel * 0.7f + Vec3(randf(s.flailSeed) * 2 - 1, 2.5f, randf(s.flailSeed) * 2 - 1);
    s.looseBoard.spin = 0;
    s.lineScore = 0;
    s.mult = 1;
    s.lineOpen = false;
    s.comboLog.clear();
    s.grindEdge = -1;
    resetRide(s);
    shake = std::max(shake, 0.8f);
    flash = 0.5f;
    fx.dust(s.pos, 14, 2.5f, s.vel * 0.3f);
    pushEvent(EV_BAIL, impact);
}

void Game::collidePedestrians() {
    if (s.state == S_BAIL) return;
    const float R = Ambient::PED_R + SKATER_R;
    for (Pedestrian& p : ambient.peds) {
        if (p.state != PED_WALK) continue;
        float dx = s.pos.x - p.pos.x, dz = s.pos.z - p.pos.z;
        float d = std::hypot(dx, dz);
        if (d >= R || s.pos.y > p.pos.y + Ambient::PED_H || s.pos.y < p.pos.y - 0.5f) continue;
        float hs = std::hypot(s.vel.x, s.vel.z);
        bool rolling = s.state == S_GROUND || s.state == S_MANUAL;
        if (!rolling || hs > PED_BAIL_SPEED) {
            Vec3 dir = hs > 0.1f ? Vec3(s.vel.x / hs, 0, s.vel.z / hs) : Vec3(-dx, 0, -dz);
            ambient.knockDown(p, dir);
            bail("WATCH OUT");
            s.slamScore += PED_SLAM_BONUS;
            if (std::find(s.slamParts.begin(), s.slamParts.end(), "BYSTANDER") == s.slamParts.end())
                s.slamParts.insert(s.slamParts.begin(), "BYSTANDER");
            return;
        }
        // slow: bump off the person and lose most of the speed
        Vec3 n = d > 1e-4f ? Vec3(dx / d, 0, dz / d) : Vec3(-std::cos(s.yaw), 0, -std::sin(s.yaw));
        s.pos.x = p.pos.x + n.x * R;
        s.pos.z = p.pos.z + n.z * R;
        float into = s.vel.x * n.x + s.vel.z * n.z;
        if (into < 0) { s.vel.x -= n.x * into; s.vel.z -= n.z * into; }
        s.vel.x *= 0.5f; s.vel.z *= 0.5f;
        s.speed = std::hypot(s.vel.x, s.vel.z);
    }
}

void Game::land() {
    // only the speed into the landing surface hurts, the tangent part keeps rolling
    Vec3 ln = world.supportNormal(s.pos.x, s.pos.z, s.pos.y + 0.3f);
    float vn = s.vel.dot(ln);
    float impact = std::max(0.f, -vn);
    bool bad = (s.flip != F_NONE && s.flipPhase < 0.8f);
    auto flipped = [](float a) {
        float r = std::fmod(std::abs(a), 6.28f);
        return r > 2.2f && r < 4.1f;
    };
    bool upsideDown = flipped(s.boardRoll) || flipped(s.boardPitch);
    if (bad) { bail("UNDER-ROTATED"); return; }
    if (upsideDown) { bail("LANDED PRIMO"); return; }
    if (impact > 17.f) { bail("SLAMMED HARD"); return; }
    // body spin: snap to the nearest 180, too far off bails
    long k = std::lround(s.bodySpin / PI);
    if (std::abs(s.bodySpin - k * PI) > SPIN_OK) { bail("OVER-ROTATED"); return; }
    bool hasParts = s.flip != F_NONE || s.grab != G_NONE || k != 0;
    std::string name = airTrickName();       // stance at take-off, spin already rounded
    bool halfTurn = (k % 2) != 0;
    float steer = clampf((cur.left ? 1.f : 0.f) - (cur.right ? 1.f : 0.f) - cur.lsX, -1.f, 1.f);
    bool revert = halfTurn && (cur.brake || std::abs(steer) > 0.5f);
    int band = manualBand(cur.rsX, cur.rsY);

    s.state = S_GROUND;
    s.grindExitR = 0;
    s.pos.y = world.supportHeight(s.pos.x, s.pos.z, s.pos.y + 0.3f);
    s.vel = s.vel - ln * vn;
    pushEvent(EV_LAND, impact);
    s.resetBoardAnim(); s.grab = G_NONE;
    s.bodySpin = 0; s.spinRate = 0;
    if (halfTurn && !revert) s.switchStance = !s.switchStance;
    if (revert) {
        // ground 180 that keeps turning the same way, back to the take-off stance
        s.revertYaw = k * PI;
        s.revertTarget = (k > 0 ? k + 1 : k - 1) * PI;
    }
    landKick = clampf(impact / 14.f, 0.f, 1.f);
    if (impact > 7.f) { shake = std::max(shake, 0.55f); fx.dust(s.pos, 12, 1.6f, s.vel * 0.2f); fx.ring(s.pos, 22, 3.8f); }
    else if (impact > 2.5f) { shake = std::max(shake, 0.2f); fx.dust(s.pos, 5, 0.9f); fx.ring(s.pos, 12, 2.0f); }
    if (hasParts) {
        if (k != 0) score(150 * (int)std::labs(k), name);
        else { logTrick(name); s.trickName = name; s.trickT = 2.2f; }
    } else if (s.airTime > 0.5f && s.popped) {
        score(50, std::string(s.switchStance ? "SWITCH " : "") + (s.nollie ? "NOLLIE" : "OLLIE"));
    }
    if (revert) {
        score(120, "REVERT");
        s.trickName = name.empty() ? "REVERT" : name + " REVERT";
        fx.dust(s.pos, 8, 1.2f, s.vel * 0.2f);
    }
    s.nollie = false;
    s.popped = false;
    // people nearby cheer a big line, pigeons next to the landing take off
    if (ambientEnabled) ambient.onLand(s.pos, s.lineScore);
    // landing into a manual or a revert keeps the line alive, otherwise bank it
    if (band != 0) { startManual(band > 0); return; }
    if (!revert) bankLine();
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
    s.lineScore = 0; s.mult = 1; s.lineOpen = false;
    resetRide(s);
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
    s.resetBoardAnim(); s.nollie = false; s.grab = G_NONE;
    s.lineScore = 0; s.mult = 1; s.lineOpen = false;
    resetRide(s);
    flash = 0.25f;
    s.trickName = sp.name; s.trickT = 1.6f;
}

// ---- Spot Builder ----

bool Game::enterBuilder() {
    if (building) return true;
    if (challenges.running()) { s.trickName = "FINISH THE CHALLENGE FIRST"; s.trickT = 1.6f; return false; }
    if (s.state != S_GROUND) { s.trickName = "LAND FIRST"; s.trickT = 1.2f; return false; }
    if (s.powerslide) endPowerslide();
    s.vel = {0, 0, 0};
    s.speed = 0;
    s.pushAnim = 0;
    replay.markCut();                        // stop and turn in place: a new shot in the clip
    building = true;
    clearArmed = false;
    buildMsg = "";
    return true;
}

void Game::exitBuilder() {
    building = false;
    clearArmed = false;
    buildMsg = "";
}

void Game::cycleDropType(int dir) {
    buildType = ((buildType + dir) % D_COUNT + D_COUNT) % D_COUNT;
    clearArmed = false;
    buildMsg = "";
}

void Game::rotateDrop() {
    buildRot = (buildRot + 1) & 3;
    clearArmed = false;
    buildMsg = "";
}

void Game::aimBuilder(float turn, float dist, float dt) {
    s.yaw -= turn * 1.8f * dt;               // stick right turns right, as when carving
    buildDist = clampf(buildDist + dist * 3.f * dt, BUILD_DIST_MIN, BUILD_DIST_MAX);
}

DropObject Game::buildCandidate() const {
    DropObject o;
    o.type = buildType;
    int q = (int)std::lround(s.yaw / (PI * 0.5f));
    o.rot = ((q + buildRot) % 4 + 4) % 4;
    float x = s.pos.x + std::cos(s.yaw) * buildDist, z = s.pos.z + std::sin(s.yaw) * buildDist;
    o.pos = {std::round(x * 2.f) * 0.5f, 0.f, std::round(z * 2.f) * 0.5f};
    return o;
}

const char* Game::placeProblem(const DropObject& o) const {
    if (const char* why = dropProblem(world, drops, o, s.pos)) return why;
    if (!ambientEnabled) return nullptr;
    float x0, z0, x1, z1;
    dropBounds(o, Ambient::PED_R + 0.25f, x0, z0, x1, z1);
    for (const Pedestrian& p : ambient.peds)
        if (p.pos.x > x0 && p.pos.x < x1 && p.pos.z > z0 && p.pos.z < z1) return "SOMEONE IN THE WAY";
    return nullptr;
}

bool Game::addDrop(const DropObject& o) {
    clearArmed = false;
    const char* why = placeProblem(o);
    if (why) { buildMsg = why; return false; }
    drops.push_back(o);
    rebuildDrops();
    buildMsg = "PLACED";
    return true;
}

bool Game::undoDrop() {
    clearArmed = false;
    if (drops.empty()) { buildMsg = "NOTHING TO REMOVE"; return false; }
    drops.pop_back();
    rebuildDrops();
    buildMsg = "REMOVED";
    return true;
}

bool Game::requestClear() {
    if (drops.empty()) { clearArmed = false; buildMsg = "NOTHING TO REMOVE"; return false; }
    if (!clearArmed) { clearArmed = true; buildMsg = "CLEAR ALL? PRESS AGAIN"; return false; }
    clearDrops();
    return true;
}

void Game::clearDrops() {
    clearArmed = false;
    drops.clear();
    rebuildDrops();
    buildMsg = "CLEARED";
}

void Game::rebuildDrops() {
    world.applyDrops(drops);
    // edge indices behind the baseline changed: nothing may refer to an old one
    if (s.state == S_GRIND) s.state = S_GROUND;
    s.grindEdge = -1;
    s.grindExitR = 0;
}

bool Game::rideGround(const Input& in, float dt, float steer, bool manual) {
    Vec3 f(std::cos(s.yaw), 0, std::sin(s.yaw));
    // pushing (not in a manual)
    if (!manual) {
        if (in.push && s.pushAnim <= 0 && s.speed < PUSH_CAP && !s.powerslide) s.pushAnim = 0.75f;
        if (s.pushAnim > 0) s.vel += f * (PUSH_ACCEL * std::max(0.f, 1.f - s.speed / PUSH_TOP) * dt);
    }
    // carving (a powerslide holds the heading)
    float yawRate = s.powerslide ? 0.f : steer * (1.6f + s.speed * 0.12f);
    s.yaw += yawRate * dt;
    s.carveRate = yawRate;
    s.lean = dampf(s.lean, s.powerslide ? -s.slideDir * 0.35f : steer * 0.5f, 8, dt);
    float scrub = std::abs(yawRate) * 0.05f;
    f = Vec3(std::cos(s.yaw), 0, std::sin(s.yaw));
    // gravity along the surface
    Vec3 n = world.supportNormal(s.pos.x, s.pos.z, s.pos.y);
    Vec3 g(0, -GRAV, 0);
    Vec3 a = g - n * g.dot(n);
    s.vel += a * dt;
    // wheel grip: the velocity follows the board (forward or rolling backwards);
    // a powerslide lets the board skid sideways instead
    float hsp = std::hypot(s.vel.x, s.vel.z);
    if (!s.powerslide && hsp > 0.05f) {
        float sgn = (s.vel.x * f.x + s.vel.z * f.z) >= 0 ? 1.f : -1.f;
        float k = 1.f - std::exp(-GRIP * dt);
        Vec3 tgt = f * (sgn * hsp);
        s.vel.x += (tgt.x - s.vel.x) * k;
        s.vel.z += (tgt.z - s.vel.z) * k;
    }
    // friction (horizontal part only: steep transitions keep their vertical speed)
    float rs = std::hypot(s.vel.x, s.vel.z);
    if (rs > 1e-4f) {
        float decel = ROLL_RESIST + AIR_DRAG * rs * rs;
        float keep = std::max(0.f, 1.f - decel * dt / rs);
        s.vel.x *= keep;
        s.vel.z *= keep;
    }
    float fr = scrub;                       // carving, manual, slide and brake on top
    if (manual) fr += 0.15f;
    if (s.powerslide) fr += SLIDE_FRICTION;
    else if (in.brake && !manual) fr += BRAKE_FRICTION;
    s.vel.x -= s.vel.x * fr * dt;
    s.vel.z -= s.vel.z * fr * dt;
    if (s.speed > PUSH_CAP * 1.02f && s.pushAnim > 0) {
        Vec3 hv = s.vel * (1.f / std::max(s.speed, 0.01f));
        s.vel.x = hv.x * std::min(s.speed, 22.f); s.vel.z = hv.z * std::min(s.speed, 22.f);
    }
    // move: horizontally by the tangent velocity, then snap to the surface
    Vec3 vPre = s.vel;
    float oldY = s.pos.y;
    Vec3 np = s.pos + Vec3(s.vel.x, 0, s.vel.z) * dt;
    bool wall = world.collideWalls(np, s.vel);
    s.pos.x = np.x; s.pos.z = np.z;
    float ground = world.supportHeight(s.pos.x, s.pos.z, oldY + 0.3f);
    Vec3 n2 = world.supportNormal(s.pos.x, s.pos.z, ground);
    // vert: near-vertical transition (or the deck wall at the top of one) while rolling up
    if (vPre.y > LAUNCH_VY && n2.y < 0.7f && (n2.y < VERT_NY || wall)) {
        vertLaunch(vPre, n2);
        return false;
    }
    if (wall && s.speed > 7.f) { bail("SKATED INTO A WALL"); return false; }
    // convex lip (kicker end, coping, bank top): the surface falls away below the tangent
    float pred = oldY + vPre.y * dt;
    float lipTol = 0.002f + 0.5f * GRAV * dt * dt;
    if (vPre.y > LAUNCH_VY && ground < pred - lipTol) {
        if (!wall) s.vel = vPre;
        s.pos.y = pred;
        leaveGround(0.25f);
        return false;
    }
    if (ground < oldY - 0.3f) {
        // drop-in: over a deck edge onto a steep transition falling away ahead, the
        // skater follows the ramp down instead of flying off (speed from the drop added)
        float drop = oldY - ground;
        bool ahead = n2.x * vPre.x + n2.z * vPre.z > 0.f;
        if (n2.y < 0.8f && ahead && drop < 1.2f && s.speed > 0.3f) {
            Vec3 t = vPre - n2 * vPre.dot(n2);
            float tl = t.len();
            if (tl > 1e-4f) {
                s.pos.y = ground;
                s.vel = t * (std::sqrt(vPre.dot(vPre) + 2.f * GRAV * drop) / tl);
                return true;
            }
        }
        leaveGround(0.25f);                                          // rolled off an edge
        return false;
    }
    s.pos.y = ground;
    // keep the velocity on the new tangent plane
    if (wall) {
        s.vel.y = -(n2.x * s.vel.x + n2.z * s.vel.z) / std::max(n2.y, 0.15f);
    } else {
        float sp = s.vel.len();
        Vec3 t = s.vel - n2 * s.vel.dot(n2);
        float tl = t.len();
        if (tl > 1e-4f) s.vel = t * (sp / tl);
    }
    return true;
}

void Game::vertLaunch(const Vec3& vPre, const Vec3& n) {
    Vec3 nh(n.x, 0, n.z);
    float nl = nh.len();
    s.vel = vPre;
    if (nl > 1e-4f) {
        nh = nh * (1.f / nl);                                   // points away from the ramp face
        float into = -(vPre.x * nh.x + vPre.z * nh.z);       // horizontal speed into the ramp
        // a deck or a taller wall behind the coping: straight up, drifting back over the
        // transition; nothing higher behind (spine ridge): keep the speed and transfer over
        Vec3 q = s.pos - nh * 0.45f;
        bool deck = world.insideSolid({q.x, s.pos.y + 0.1f, q.z}, 0.f) ||
                    world.supportHeight(q.x, q.z, 1e6f) > s.pos.y + 0.05f;
        if (deck && into > 0) {
            s.vel.x += nh.x * into; s.vel.z += nh.z * into;
            s.vel.y = std::hypot(s.vel.y, into);
        }
        if (deck) { s.vel.x += nh.x * VERT_DRIFT; s.vel.z += nh.z * VERT_DRIFT; }
    }
    leaveGround(0.35f);
}

void Game::update(const Input& in, float dt) {
    if (building || replaying) return;       // Spot Builder / replay: the skater stands still
    Skater& s = this->s;
    cur = in;
    // slow motion runs on real time: dt here is already scaled by timeScale
    float realDt = dt / std::max(timeScale, 0.05f);
    // replay: a frame of the pose before this step every 1/60 real second, so slow
    // motion is recorded with more frames per simulated second and replays slow
    if (replay.frameDue()) replay.tick(replayFrame(), realDt, dt);
    else replay.advance(realDt, dt);
    if (slowT > 0) slowT -= realDt;
    float tsTarget = slowT > 0 ? SLOWMO_SCALE : 1.f;
    timeScale = dampf(timeScale, tsTarget, 9.f, realDt);
    if (tsTarget == 1.f && timeScale > 0.997f) timeScale = 1.f;

    challenges.update(dt);
    if (in.setMarker) setMarkerHere();
    if (in.goMarker) teleportMarker();
    if (in.nextSpot) gotoSpot(spotIdx + 1);
    challenges.track(s.pos);                 // after the teleports: no credit elsewhere
    // Stick-Flick: sampled every substep (120 Hz) on real time
    Gesture gest = flick.update(in.rsX, in.rsY, realDt);
    Flip gestFlip = gestureFlip(gest.id);

    s.speed = std::hypot(s.vel.x, s.vel.z);
    s.wheelSpin += s.speed * dt / 0.027f;
    s.pushAnim = std::max(0.f, s.pushAnim - dt);
    s.trickT = std::max(0.f, s.trickT - dt);
    if (s.trickT <= 0) s.trickName.clear();
    s.popTimer = std::max(0.f, s.popTimer - dt);
    s.wallCooldown = std::max(0.f, s.wallCooldown - dt);
    if (s.comboT > 0) {
        s.comboT -= dt;
        bool riding = s.state == S_MANUAL || s.state == S_GRIND || s.state == S_WALLRIDE || s.powerslide;
        if (riding) s.comboT = std::max(s.comboT, 0.5f);   // the line runs while a trick is held
        if (s.comboT <= 0 && s.lineScore > 0) bankLine();
    }
    shake = dampf(shake, 0, 6, dt);
    flash = dampf(flash, 0, 7, dt);
    // joint smoothing: displayed heading and grind slope catch up with the physics
    s.dispYawOff = dampf(s.dispYawOff, 0.f, DISP_TURN_RATE, dt);
    s.dispPitchOff = dampf(s.dispPitchOff, 0.f, DISP_TURN_RATE, dt);
    // revert: ground 180 unwinds
    if (s.revertTarget != 0.f) {
        s.revertYaw = dampf(s.revertYaw, s.revertTarget, 14, dt);
        if (std::abs(s.revertYaw - s.revertTarget) < 0.02f) s.revertYaw = s.revertTarget = 0;
    }
    // wheel trail marks while rolling fast on the ground
    trailT -= dt;
    if ((s.state == S_GROUND || s.state == S_MANUAL) && s.speed > 5.f && trailT <= 0) {
        trailT = s.powerslide ? 0.02f : 0.04f;
        float ty = s.visYaw();
        Vec3 tf(std::cos(ty), 0, std::sin(ty));
        Vec3 tr(-std::sin(ty), 0, std::cos(ty));
        float wy = s.pos.y + 0.02f;
        for (int sd = -1; sd <= 1; sd += 2) {
            Vec3 wp = s.pos - tf * 0.26f + tr * (0.115f * sd);
            wp.y = wy;
            fx.trail(wp, s.powerslide ? 0.05f : 0.028f);
        }
    }
    s.crouchVis = dampf(s.crouchVis, s.crouch, 12, dt);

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
        // manual: right stick slightly back (or forward for a nose manual) for a moment
        int band = manualBand(in.rsX, in.rsY);
        if (band != 0 && s.speed > 0.5f && !s.powerslide) {
            s.manualHoldT += dt;
            if (s.manualHoldT >= 0.1f) { startManual(band > 0); break; }
        } else {
            s.manualHoldT = 0;
        }
        // powerslide: brake + hard steer at speed turns the board across
        bool wantSlide = in.brake && std::abs(steer) > 0.5f && s.speed > (s.powerslide ? 1.5f : 4.f);
        if (wantSlide && !s.powerslide) {
            s.powerslide = true;
            s.slideDir = steer > 0 ? 1.f : -1.f;
            s.slideDist = 0;
            s.trickName = "POWERSLIDE"; s.trickT = 2.2f;
        } else if (!wantSlide && s.powerslide) {
            endPowerslide();
        }
        if (s.powerslide) {
            s.slideDist += s.speed * dt;
            if (randf(fx.seed) < 0.35f) fx.dust(s.pos, 1, 0.7f, s.vel * 0.3f);
            if (randf(fx.seed) < 0.15f) fx.sparks(s.pos, s.vel.normalized(), 1);
            shake = std::max(shake, 0.08f);
        }
        s.slideYaw = dampf(s.slideYaw, s.powerslide ? s.slideDir * PI * 0.45f : 0.f, 12, dt);
        s.manualPitch = dampf(s.manualPitch, 0.f, 14, dt);
        rideGround(in, dt, steer, false);
        break;
    }
    case S_MANUAL: {
        s.prevCrouchKey = in.crouch;
        s.crouch = dampf(s.crouch, 0.25f, 8, dt);
        if (gest.pops()) {
            // ollie (or flip) out of the manual
            doOllie(gest.power, gest.family == FAM_NOSE);
            startFlip(gestFlip);
            break;
        }
        if (in.jump) { doOllie(0.55f); break; }
        float depth = s.manualNose ? in.rsY : -in.rsY;
        if (depth < 0.2f) s.manualOffT += dt; else s.manualOffT = 0;
        if (s.manualOffT > 0.12f) { endManual(); s.state = S_GROUND; break; }
        // balance: drifts and tips further when the stick is held deeper than the band centre
        s.balance += (randf(s.flailSeed) - 0.5f) * 1.0f * dt + (depth - 0.5f) * 2.4f * dt + s.balance * 0.6f * dt;
        if (std::abs(s.balance) > 1.f) { bail("CASED THE MANUAL"); break; }
        s.manualDist += s.speed * dt;
        s.manualTime += dt;
        float target = (s.manualNose ? -1.f : 1.f) * (0.22f + 0.10f * s.balance);
        s.manualPitch = dampf(s.manualPitch, target, 14, dt);
        s.slideYaw = dampf(s.slideYaw, 0.f, 12, dt);
        rideGround(in, dt, steer * 0.6f, true);
        break;
    }
    case S_AIR: {
        s.airTime += dt;
        s.trickWindow -= dt;
        s.vel.y -= GRAV * dt;
        // body spin from the left stick, with momentum
        s.spinRate = dampf(s.spinRate, steer * SPIN_MAX, SPIN_DAMP, dt);
        s.bodySpin += s.spinRate * dt;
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
        if (s.grab != G_NONE) s.lineScore += (int)(70 * dt * s.mult);
        // live trick name from its parts
        if (s.flip != F_NONE || s.grab != G_NONE || std::abs(s.bodySpin) > PI * 0.75f) {
            s.trickName = airTrickName();
            s.trickT = std::max(s.trickT, 0.6f);
        }
        // slow motion near the apex of a big line or a 3-part trick
        if (!s.slowMoUsed && s.airTime > 0.15f && std::abs(s.vel.y) < 1.5f &&
            (s.lineScore > SLOWMO_LINE || airParts() >= 3)) {
            s.slowMoUsed = true;
            slowT = SLOWMO_TIME;
        }
        // move
        Vec3 vIn = s.vel;
        Vec3 np = s.pos + s.vel * dt;
        WallHit wh;
        bool wall = world.collideWalls(np, s.vel, &wh);
        s.pos = np;
        if (wall) {
            // shallow hit on a tall wall at speed: wallride, otherwise bail
            float hs = std::hypot(vIn.x, vIn.z);
            float into = -(vIn.x * wh.normal.x + vIn.z * wh.normal.z);
            float sinA = hs > 0.01f ? into / hs : 1.f;
            bool tall = wh.height > 1.2f && wh.top > s.pos.y + 0.6f;
            if (tall && hs > 5.f && sinA < std::sin(WALL_MAX_ANGLE) && s.wallCooldown <= 0) {
                startWallride(wh);
                break;
            }
            // brushing a wall (sideways drift out of a vert air, a slow touch): collideWalls
            // has already taken the speed into the wall away, the rider slides along it
            if (into < AIR_GRAZE) break;
            bail(s.speed > 6.f ? "SLAMMED INTO A WALL" : "CLIPPED A WALL");
            break;
        }
        float ground = world.supportHeight(s.pos.x, s.pos.z, s.pos.y + 0.25f);
        if (s.vel.y <= 0) {
            // try grind first when crossing an edge lip
            if (grindEdgeInReach(world, s) >= 0 && s.pos.y < ground + 0.45f + 0.35f) {
                // the board has to be caught before it meets the rail (as on landing)
                if (s.flip != F_NONE && s.flipPhase < 0.8f) { bail("FLIPPED INTO THE RAIL"); break; }
                tryGrind(in.rsX, in.rsY);
                break;
            }
            if (s.pos.y <= ground + 0.02f) land();
        }
        break;
    }
    case S_WALLRIDE: {
        s.airTime += dt;
        s.wallT += dt;
        if (in.jump || gest.pops()) {
            // wallie: pop off the wall (only a popping gesture, a late flick does not
            // pop), flip off it if the stroke had a flip
            endWallride(true);
            startFlip(gestFlip);
            break;
        }
        s.vel.y -= GRAV * 0.35f * dt;                 // the wall carries some of the weight
        s.vel.x -= s.vel.x * 0.15f * dt;
        s.vel.z -= s.vel.z * 0.15f * dt;
        Vec3 np = s.pos + s.vel * dt - s.wallN * 0.03f; // keep pressing into the wall
        WallHit wh;
        bool touch = world.collideWalls(np, s.vel, &wh);
        s.pos = np;
        bool sameWall = touch && wh.normal.dot(s.wallN) > 0.9f;
        float ground = world.supportHeight(s.pos.x, s.pos.z, s.pos.y + 0.25f);
        if (s.vel.y <= 0 && s.pos.y <= ground + 0.02f) { endWallride(false); land(); break; }
        if (!sameWall || s.wallT > WALLRIDE_TIME || s.pos.y > s.wallTop - 0.4f) { endWallride(false); break; }
        s.lean = dampf(s.lean, 0.f, 6, dt);
        break;
    }
    case S_GRIND: {
        auto& e = world.edges[s.grindEdge];
        Vec3 ab = e.b - e.a;
        Vec3 dir = ab.normalized();
        float sp = s.vel.dot(dir);   // signed speed along edge param
        Vec3 dirV = sp >= 0 ? dir : -dir;
        sp -= sp * (s.grindIsSlide() ? 0.6f : 0.4f) * dt; // grind / slide friction
        if (in.jump || gest.pops()) {
            // pop out of the grind (pull back / push forward first), flip out if the
            // stroke had a flip; a held grind pose never ends the grind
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
        // too slow to stay on: the rider drops off where he is (no endless creeping)
        // (joined coping segments or a parallel edge stay in reach, so nothing is
        // grindable until he has landed)
        if (std::abs(sp) < GRIND_STALL_SPEED) { endGrind(false); s.grindExitR = 1e6f; break; }
        if (s.grindT >= 1.f || s.grindT <= 0.f) {
            // a joined edge that runs on in about the same direction (kink rail, bowl
            // and pool coping) continues the same grind; a ledge corner ends it
            bool atB = s.grindT >= 1.f;
            bool startsAtA = true;
            int next = world.nextGrindEdge(s.grindEdge, atB, dirV, JOINT_MIN_COS, &startsAtA);
            if (next < 0) { endGrind(false); break; }
            float over = (atB ? s.grindT - 1.f : -s.grindT) * ab.len();
            auto& ne = world.edges[next];
            Vec3 nab = ne.b - ne.a;
            float nlen = std::max(nab.len(), 0.01f);
            Vec3 ndir = nab * (1.f / nlen);
            Vec3 out = startsAtA ? ndir : -ndir;
            float k = clampf(over / nlen, 0.f, 1.f);
            s.grindEdge = next;
            s.grindT = startsAtA ? k : 1.f - k;
            s.vel = out * std::abs(sp);
            float newYaw = std::atan2(out.z, out.x);
            // the display keeps the old heading and slope and turns over smoothly
            s.dispYawOff = wrapAngle(s.dispYawOff + wrapAngle(s.yaw - newYaw));
            s.dispPitchOff += std::asin(clampf(dirV.y, -1.f, 1.f)) - std::asin(clampf(out.y, -1.f, 1.f));
            s.yaw = newYaw;
            Vec3 c = ne.a + nab * s.grindT;
            s.pos = {c.x, c.y + 0.02f, c.z};
            s.lean = dampf(s.lean, s.balance * 0.4f, 6, dt);
            break;
        }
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
        // a spinning tumble keeps adding to the slam score
        s.slamAcc += s.vel.len() * 30.f * dt;
        if (s.slamAcc >= 1.f) { s.slamScore += (int)s.slamAcc; s.slamAcc -= (int)s.slamAcc; }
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
            // stand back up where we fell, show the slam score
            s.state = S_GROUND;
            s.pos.y = world.supportHeight(s.pos.x, s.pos.z, s.pos.y + 1.f);
            s.vel = {0, 0, 0};
            s.balance = 0; s.crouch = 0; s.lean = 0;
            s.bestSlam = std::max(s.bestSlam, s.slamScore);
            s.trickName = "SLAM SCORE " + std::to_string(s.slamScore);
            s.trickT = 2.2f;
            challenges.onSlam(s.slamScore);
        }
        break;
    }
    }
    if (ambientEnabled) {
        ambient.update(world, s.pos, s.vel, dt);
        collidePedestrians();
        if (ambient.cheers > 0) pushEvent(EV_CHEER, (float)ambient.cheers);
        if (ambient.scatters > 0) pushEvent(EV_PIGEONS, (float)ambient.scatters);
    }
    ambient.cheers = ambient.scatters = 0;
    fx.update(dt);
    ChallengeResult cr = challenges.pollResult();
    if (cr == CR_SUCCESS) pushEvent(EV_CHALLENGE_DONE);
    else if (cr == CR_FAIL) pushEvent(EV_CHALLENGE_FAIL);
}
