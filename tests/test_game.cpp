// CPU-only tests for the Stick-Flick gesture recognizer (src/flick.cpp) and the
// GL-free skater simulation (src/game_sim.cpp). Stick samples are fed at 120 Hz,
// the same rate as the physics substeps in main.cpp.
#undef NDEBUG
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include "flick.h"
#include "game.h"
#include "world_fields.h"

static const float DT = 1.f / 120.f;
static const float DEG = 3.14159265f / 180.f;
static bool near(float a, float b, float e = 1e-3f) { return std::fabs(a - b) < e; }

// Records every gesture the detector fires.
struct Feed {
    FlickDetector d;
    std::vector<Gesture> got;
    void sample(float x, float y) {
        Gesture g = d.update(x, y, DT);
        if (g.id != GS_NONE) got.push_back(g);
    }
    void hold(float x, float y, float t) {
        for (int i = 0, n = (int)std::lround(t / DT); i < n; i++) sample(x, y);
    }
    // straight line from (x0,y0) to (x1,y1)
    void move(float x0, float y0, float x1, float y1, float t) {
        int n = std::max(1, (int)std::lround(t / DT));
        for (int i = 1; i <= n; i++) {
            float k = i / (float)n;
            sample(x0 + (x1 - x0) * k, y0 + (y1 - y0) * k);
        }
    }
    // along the rim, angles in degrees (0 forward, +90 right, clockwise positive)
    void arc(float a0, float a1, float t) {
        int n = std::max(1, (int)std::lround(t / DT));
        for (int i = 1; i <= n; i++) {
            float a = (a0 + (a1 - a0) * i / (float)n) * DEG;
            sample(std::sin(a), std::cos(a));
        }
    }
};

static float rimX(float deg) { return std::sin(deg * DEG); }
static float rimY(float deg) { return std::cos(deg * DEG); }

// pull back, hold, then move to the end direction (straight line) and snap back to centre
static Feed backThen(float endDeg, float holdT = 0.25f) {
    Feed f;
    f.hold(0, 0, 0.05f);
    f.move(0, 0, 0, -1, 0.04f);
    f.hold(0, -1, holdT);
    f.move(0, -1, rimX(endDeg), rimY(endDeg), 0.05f);
    f.move(rimX(endDeg), rimY(endDeg), 0, 0, 0.03f);
    f.hold(0, 0, 0.3f);
    return f;
}

static void expectOne(const Feed& f, GestureId id, const char* what) {
    if (f.got.size() != 1 || f.got[0].id != id) {
        std::printf("FAIL %s: got %zu gestures", what, f.got.size());
        for (auto& g : f.got) std::printf(" [%s]", gestureName(g.id));
        std::printf(", want %s\n", gestureName(id));
        assert(false);
    }
}

static void testGestures() {
    // sectors and angles
    assert(FlickDetector::sectorOf(FlickDetector::angleOf(0, 1)) == SEC_F);
    assert(FlickDetector::sectorOf(FlickDetector::angleOf(1, 0)) == SEC_R);
    assert(FlickDetector::sectorOf(FlickDetector::angleOf(0, -1)) == SEC_B);
    assert(FlickDetector::sectorOf(FlickDetector::angleOf(-1, 0)) == SEC_L);
    assert(FlickDetector::sectorOf(FlickDetector::angleOf(-0.7f, -0.7f)) == SEC_BL);

    // ollie: back, through the centre, forward, release
    {
        Feed f = backThen(0, 0.3f);
        expectOne(f, GS_OLLIE, "ollie");
        assert(f.got[0].family == FAM_BACK && f.got[0].pops());
        assert(f.got[0].charge > 0.25f && f.got[0].charge < 0.36f);
        assert(f.got[0].power > 0.5f && f.got[0].power <= 1.f);
    }
    // a longer charge pops harder
    {
        Feed shortF = backThen(0, 0.05f), longF = backThen(0, 0.6f);
        expectOne(shortF, GS_OLLIE, "short ollie");
        expectOne(longF, GS_OLLIE, "long ollie");
        assert(longF.got[0].power > shortF.got[0].power);
    }
    // keyboard style: back held, then forward held (no centre in between), fires once on dwell
    {
        Feed f;
        f.hold(0, -1, 0.2f);
        f.hold(0, 1, 0.5f);
        f.hold(0, 0, 0.3f);
        expectOne(f, GS_OLLIE, "keyboard ollie");
    }
    // keyboard style with a gap: tap back, release, tap forward
    {
        Feed f;
        f.hold(0, -1, 0.15f);
        f.hold(0, 0, 0.08f);
        f.hold(0, 1, 0.08f);
        f.hold(0, 0, 0.3f);
        expectOne(f, GS_OLLIE, "tapped ollie");
    }
    // back and release without a flick: nothing
    {
        Feed f;
        f.hold(0, -1, 0.3f);
        f.hold(0, 0, 0.6f);
        assert(f.got.empty());
    }
    // nollie: forward, then back
    {
        Feed f;
        f.move(0, 0, 0, 1, 0.04f);
        f.hold(0, 1, 0.25f);
        f.move(0, 1, 0, -1, 0.05f);
        f.move(0, -1, 0, 0, 0.03f);
        f.hold(0, 0, 0.3f);
        expectOne(f, GS_NOLLIE, "nollie");
        assert(f.got[0].family == FAM_NOSE);
    }
    expectOne(backThen(-90), GS_KICKFLIP, "kickflip");
    expectOne(backThen(90), GS_HEELFLIP, "heelflip");
    expectOne(backThen(-135), GS_SHOVE, "pop shove-it");
    expectOne(backThen(135), GS_FS_SHOVE, "fs shove-it");
    expectOne(backThen(-45), GS_HARDFLIP, "hardflip");
    // 360 flip: back, half circle clockwise through left to forward
    {
        Feed f;
        f.move(0, 0, 0, -1, 0.04f);
        f.hold(0, -1, 0.2f);
        f.arc(180, 360, 0.16f);
        f.move(0, 1, 0, 0, 0.03f);
        f.hold(0, 0, 0.3f);
        expectOne(f, GS_TREFLIP, "360 flip");
    }
    // laser flip: the other way round
    {
        Feed f;
        f.move(0, 0, 0, -1, 0.04f);
        f.hold(0, -1, 0.2f);
        f.arc(180, 0, 0.16f);
        f.move(0, 1, 0, 0, 0.03f);
        f.hold(0, 0, 0.3f);
        expectOne(f, GS_LASER, "laser flip");
    }
    // impossible: back, full rotation
    {
        Feed f;
        f.move(0, 0, 0, -1, 0.04f);
        f.hold(0, -1, 0.2f);
        f.arc(180, 540, 0.3f);
        f.move(0, -1, 0, 0, 0.03f);
        f.hold(0, 0, 0.3f);
        expectOne(f, GS_IMPOSSIBLE, "impossible");
    }
    // varial kickflip: back, out to the left, curve back to back-left
    {
        Feed f;
        f.move(0, 0, 0, -1, 0.04f);
        f.hold(0, -1, 0.2f);
        f.arc(180, 270, 0.08f);
        f.arc(270, 225, 0.05f);
        f.move(rimX(225), rimY(225), 0, 0, 0.03f);
        f.hold(0, 0, 0.3f);
        expectOne(f, GS_VARIAL_KICK, "varial kickflip");
    }
    // nollie kickflip: forward, then left
    {
        Feed f;
        f.move(0, 0, 0, 1, 0.04f);
        f.hold(0, 1, 0.2f);
        f.move(0, 1, -1, 0, 0.05f);
        f.move(-1, 0, 0, 0, 0.03f);
        f.hold(0, 0, 0.3f);
        expectOne(f, GS_NOLLIE_KICK, "nollie kickflip");
    }
    // late flick in the air: straight to the left from the centre (free family, no pop)
    {
        Feed f;
        f.move(0, 0, -1, 0, 0.03f);
        f.move(-1, 0, 0, 0, 0.03f);
        f.hold(0, 0, 0.2f);
        expectOne(f, GS_KICKFLIP, "late kickflip");
        assert(f.got[0].family == FAM_FREE && !f.got[0].pops());
    }
    // noise inside the deadzone never fires and never charges
    {
        Feed f;
        unsigned seed = 7;
        for (int i = 0; i < 240; i++) {
            float a = randf(seed) * 6.2831853f, r = randf(seed) * (FlickDetector::DEADZONE - 0.02f);
            f.sample(std::cos(a) * r, std::sin(a) * r);
            assert(!f.d.charging());
        }
        assert(f.got.empty());
    }
    // the stick wobbling at the end of a flick does not fire a second gesture
    {
        Feed f;
        f.hold(0, -1, 0.2f);
        f.move(0, -1, -1, 0, 0.05f);
        f.hold(-1, 0, 0.3f);              // dwell fires, then stays out
        f.move(-1, 0, -0.9f, 0.3f, 0.05f);
        f.move(-0.9f, 0.3f, 0, 0, 0.04f);
        f.hold(0, 0, 0.3f);
        expectOne(f, GS_KICKFLIP, "single fire");
    }
    // a free stroke held in a sector is a pose, not a flick: no dwell fire, and after
    // MAX_STROKE the release fires nothing either (grind poses, review round 2)
    for (float deg : {45.f, -45.f, 135.f, -135.f, -90.f}) {
        Feed f;
        f.move(0, 0, 0.8f * rimX(deg), 0.8f * rimY(deg), 0.03f);
        f.hold(0.8f * rimX(deg), 0.8f * rimY(deg), 0.6f);
        assert(f.got.empty());
        f.move(0.8f * rimX(deg), 0.8f * rimY(deg), 0, 0, 0.03f);
        f.hold(0, 0, 0.2f);
        assert(f.got.empty());
        assert(!f.d.charging());
    }
    // a slower late flick (0.2 s out, then released) still fires
    {
        Feed f;
        f.move(0, 0, -1, 0, 0.03f);
        f.hold(-1, 0, 0.2f);
        f.move(-1, 0, 0, 0, 0.03f);
        f.hold(0, 0, 0.2f);
        expectOne(f, GS_KICKFLIP, "slow late kickflip");
    }
}

// feeds a stick path into Game::update, one substep per sample
struct Driver {
    Game& g;
    Input in;
    explicit Driver(Game& game) : g(game) {}
    void step(float x, float y) { in.rsX = x; in.rsY = y; g.update(in, DT); }
    void hold(float x, float y, float t) { for (int i = 0, n = (int)std::lround(t / DT); i < n; i++) step(x, y); }
    void move(float x0, float y0, float x1, float y1, float t) {
        int n = std::max(1, (int)std::lround(t / DT));
        for (int i = 1; i <= n; i++) {
            float k = i / (float)n;
            step(x0 + (x1 - x0) * k, y0 + (y1 - y0) * k);
        }
    }
    // runs with a centred stick until the skater is back on the ground (max t seconds)
    bool untilGround(float t) {
        for (int i = 0, n = (int)(t / DT); i < n; i++) {
            step(0, 0);
            if (g.s.state == S_GROUND) return true;
        }
        return false;
    }
};

static void placeOnFlat(Game& g) {
    // spawn spot: flat open ground, no grind edge or wall within a few metres
    g.resetSim(true);
    const Vec3 p = g.s.pos;
    for (float dx = -2; dx <= 2; dx += 0.5f)
        for (float dz = -2; dz <= 2; dz += 0.5f) {
            assert(std::fabs(g.world.supportHeight(p.x + dx, p.z + dz, p.y + 0.3f) - p.y) < 1e-3f);
            assert(g.world.findGrindEdge({p.x + dx, p.y, p.z + dz}) < 0);
        }
}

static void testGame() {
    // ollie gesture pops, late kickflip in the air, landing banks the line
    {
        Game g;
        placeOnFlat(g);
        Driver d(g);
        d.hold(0, 0, 0.1f);
        assert(g.s.state == S_GROUND);
        d.move(0, 0, 0, -1, 0.04f);
        d.hold(0, -1, 0.3f);
        assert(g.s.crouch > 0.5f);                     // holding back loads the pop
        assert(g.s.state == S_GROUND);
        d.move(0, -1, 0, 1, 0.05f);
        d.move(0, 1, 0, 0, 0.03f);
        assert(g.s.state == S_AIR);
        assert(g.s.flip == F_NONE && !g.s.nollie);
        assert(g.s.vel.y > 2.f || g.s.pos.y > 0.05f);
        d.hold(0, 0, 0.08f);
        d.move(0, 0, -1, 0, 0.03f);
        d.move(-1, 0, 0, 0, 0.03f);
        assert(g.s.state == S_AIR);
        assert(g.s.flip == F_KICK);
        assert(g.s.trickName == "KICKFLIP");
        assert(g.s.lineScore >= 300);
        int line = g.s.lineScore;
        assert(d.untilGround(2.f));
        assert(g.s.lineScore == 0);
        assert(g.s.totalScore == line);
        assert(g.s.state == S_GROUND);
    }
    // pull back then flick left on the ground: pop and kickflip at once
    {
        Game g;
        placeOnFlat(g);
        Driver d(g);
        d.hold(0, -1, 0.25f);
        d.move(0, -1, -1, 0, 0.05f);
        d.move(-1, 0, 0, 0, 0.03f);
        assert(g.s.state == S_AIR);
        assert(g.s.flip == F_KICK);
        assert(d.untilGround(2.f));
        assert(g.s.totalScore >= 300);
    }
    // nollie heelflip gets the NOLLIE prefix
    {
        Game g;
        placeOnFlat(g);
        Driver d(g);
        d.hold(0, 1, 0.25f);
        d.move(0, 1, 1, 0, 0.05f);
        d.move(1, 0, 0, 0, 0.03f);
        assert(g.s.state == S_AIR && g.s.nollie);
        assert(g.s.flip == F_HEEL);
        assert(g.s.trickName == "NOLLIE HEELFLIP");
        assert(d.untilGround(2.f));
    }
    // a sideways flick on the ground without pulling back does nothing
    {
        Game g;
        placeOnFlat(g);
        Driver d(g);
        d.move(0, 0, -1, 0, 0.03f);
        d.move(-1, 0, 0, 0, 0.03f);
        d.hold(0, 0, 0.2f);
        assert(g.s.state == S_GROUND && g.s.flip == F_NONE);
    }
    // crouch key: hold, release pops (state lives in Skater, two games do not share it)
    {
        Game a, b;
        placeOnFlat(a);
        placeOnFlat(b);
        Input in;
        in.crouch = true;
        for (int i = 0; i < 40; i++) a.update(in, DT);
        Input none;
        b.update(none, DT);                          // other game sees no release
        assert(b.s.state == S_GROUND);
        a.update(none, DT);                          // release pops
        assert(a.s.state == S_AIR);
    }
    // every flip in the table has a name, points and finishes before a normal ollie lands
    for (int f = F_KICK; f < F_COUNT; f++) {
        const FlipDef& d = flipDef((Flip)f);
        assert(d.flip == f);
        assert(d.name[0] != 0 && d.points > 0);
        assert(1.f / d.rate < 0.55f);
    }
    // impossible: full board pitch, lands clean after the flip completes
    {
        Game g;
        placeOnFlat(g);
        Driver d(g);
        d.hold(0, -1, 0.5f);
        d.move(0, -1, 0, 1, 0.05f);
        d.move(0, 1, 0, 0, 0.03f);
        assert(g.s.state == S_AIR);
        g.startFlip(F_IMPOSSIBLE);
        assert(g.s.flip == F_IMPOSSIBLE);
        assert(d.untilGround(2.f));
        assert(g.s.totalScore >= 600);
    }
}

static Vec3 heading(const Game& g) { return {std::cos(g.s.yaw), 0, std::sin(g.s.yaw)}; }
static bool logged(const Game& g, const char* name) {
    for (auto& n : g.s.comboLog) if (n == name) return true;
    return false;
}
static bool contains(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

// pull back, hold, flick forward: ollie with a high pop
static void ollieGesture(Driver& d) {
    d.move(0, 0, 0, -1, 0.04f);
    d.hold(0, -1, 0.3f);
    d.move(0, -1, 0, 1, 0.05f);
    d.move(0, 1, 0, 0, 0.03f);
}

// spins with the left stick until the spin coasts out at about `target` rad, then lets go
static void spinTo(Driver& d, float target) {
    d.in.lsX = 1.f;                                   // steer right: bodySpin goes negative
    for (int i = 0; i < 240 && d.g.s.state == S_AIR; i++) {
        float coast = d.g.s.bodySpin + d.g.s.spinRate / Game::SPIN_DAMP;
        if (std::fabs(coast) >= target) break;
        d.step(0, 0);
    }
    d.in.lsX = 0.f;
}

// world with nothing but what the test adds (height fields are global: cleared too)
static void emptyWorld(Game& g) {
    g.resetSim(false);
    g_fields.clear();
    g.world.solids.clear();
    g.world.edges.clear();
}

static void testTricks() {
    const float PI = 3.14159265f;
    // manual: stick slightly back tips onto the tail, letting go scores it and keeps the line
    {
        Game g;
        placeOnFlat(g);
        g.s.vel = heading(g) * 3.f;
        Driver d(g);
        d.move(0, 0, 0, -0.5f, 0.03f);
        d.hold(0, -0.5f, 0.2f);
        assert(g.s.state == S_MANUAL && !g.s.manualNose);
        d.hold(0, -0.5f, 0.3f);
        assert(g.s.state == S_MANUAL);
        assert(g.s.manualPitch > 0.1f);              // nose up
        d.move(0, -0.5f, 0, 0, 0.03f);
        d.hold(0, 0, 0.3f);
        assert(g.s.state == S_GROUND);
        assert(g.s.lineScore > 0 && g.s.totalScore == 0);
        assert(logged(g, "MANUAL"));
    }
    // nose manual: slightly forward
    {
        Game g;
        placeOnFlat(g);
        g.s.vel = heading(g) * 3.f;
        Driver d(g);
        d.move(0, 0, 0, 0.5f, 0.03f);
        d.hold(0, 0.5f, 0.2f);
        assert(g.s.state == S_MANUAL && g.s.manualNose);
        d.hold(0, 0.5f, 0.2f);
        assert(g.s.manualPitch < -0.1f);             // nose down
    }
    // holding the manual too deep tips it over: balance bail
    {
        Game g;
        placeOnFlat(g);
        g.s.vel = heading(g) * 3.f;
        Driver d(g);
        d.move(0, 0, 0, -0.5f, 0.03f);
        d.hold(0, -0.5f, 0.2f);
        assert(g.s.state == S_MANUAL);
        for (int i = 0; i < 600 && g.s.state == S_MANUAL; i++) d.step(0, -0.75f);
        assert(g.s.state == S_BAIL);
        assert(g.s.bailText == "CASED THE MANUAL");
    }
    // landing a kickflip into a manual keeps the line open (not banked)
    {
        Game g;
        placeOnFlat(g);
        g.s.vel = heading(g) * 2.f;
        Driver d(g);
        ollieGesture(d);
        assert(g.s.state == S_AIR);
        d.hold(0, 0, 0.08f);
        d.move(0, 0, -1, 0, 0.03f);
        d.move(-1, 0, 0, 0, 0.03f);
        assert(g.s.flip == F_KICK);
        int line = g.s.lineScore;
        d.move(0, 0, 0, -0.5f, 0.03f);
        for (int i = 0; i < 240 && g.s.state == S_AIR; i++) d.step(0, -0.5f);
        assert(g.s.state == S_MANUAL);
        assert(g.s.lineScore >= line && g.s.totalScore == 0);
        assert(logged(g, "KICKFLIP"));
    }
    // powerslide: brake + hard steer at speed scrubs speed much faster than rolling
    {
        Game a, b;
        placeOnFlat(a);
        placeOnFlat(b);
        a.s.vel = heading(a) * 8.f;
        b.s.vel = heading(b) * 8.f;
        Input slide, roll;
        slide.brake = true;
        slide.lsX = 1.f;
        bool saw = false;
        for (int i = 0; i < 60; i++) {
            a.update(slide, DT);
            b.update(roll, DT);
            saw = saw || a.s.powerslide;
            if (a.s.powerslide) assert(std::fabs(a.s.slideYaw) < 1.6f);
        }
        assert(saw);
        assert(a.s.state == S_GROUND && b.s.state == S_GROUND);
        float va = std::hypot(a.s.vel.x, a.s.vel.z), vb = std::hypot(b.s.vel.x, b.s.vel.z);
        assert(va < vb * 0.5f);
        assert(logged(a, "POWERSLIDE"));
        // slow roll with brake + steer: no powerslide below 4 m/s
        Game c;
        placeOnFlat(c);
        c.s.vel = heading(c) * 3.f;
        c.update(slide, DT);
        assert(!c.s.powerslide);
    }
    // body spin: 180 lands, names the spin and rides away switch
    {
        Game g;
        placeOnFlat(g);
        Driver d(g);
        ollieGesture(d);
        assert(g.s.state == S_AIR);
        spinTo(d, PI);
        assert(std::fabs(g.s.bodySpin) > 1.f && g.s.state == S_AIR);
        assert(d.untilGround(2.f));
        assert(g.s.state == S_GROUND);
        assert(g.s.switchStance);
        assert(contains(g.s.trickName, "180"));
        assert(g.s.totalScore >= 150);
        assert(g.s.bodySpin == 0.f);
        // next plain ollie is a switch ollie
        d.hold(0, 0, 0.3f);
        d.in.jump = true; d.step(0, 0); d.in.jump = false;
        assert(g.s.state == S_AIR);
        assert(d.untilGround(2.f));
        assert(g.s.trickName == "SWITCH OLLIE");
    }
    // revert: land the 180 with the brake held, back to the old stance, line stays open
    {
        Game g;
        placeOnFlat(g);
        Driver d(g);
        ollieGesture(d);
        spinTo(d, PI);
        d.in.brake = true;
        assert(d.untilGround(2.f));
        assert(!g.s.switchStance);
        assert(contains(g.s.trickName, "REVERT"));
        assert(g.s.lineScore > 0 && g.s.totalScore == 0);
        d.in.brake = false;
        d.hold(0, 0, 0.5f);
        assert(g.s.revertYaw == 0.f);                // ground 180 has unwound
    }
    // badly aligned spin (90 degrees) bails
    {
        Game g;
        placeOnFlat(g);
        Driver d(g);
        ollieGesture(d);
        spinTo(d, PI * 0.5f);
        assert(!d.untilGround(2.f));
        assert(g.s.state == S_BAIL);
        assert(g.s.bailText == "OVER-ROTATED");
    }
    // trick names from parts
    {
        Game g;
        placeOnFlat(g);
        g.s.state = S_AIR;
        g.s.nollie = true;
        g.s.bodySpin = 2 * PI;
        g.startFlip(F_KICK);
        g.s.grab = G_INDY;
        assert(g.airTrickName() == "NOLLIE 360 KICKFLIP INDY");
        assert(g.airParts() == 3);
        g.s.resetBoardAnim();
        g.s.nollie = false; g.s.grab = G_NONE;
        g.s.switchStance = true;
        g.s.bodySpin = -PI;
        g.startFlip(F_HEEL);
        assert(g.airTrickName() == "SWITCH FS 180 HEELFLIP");
        // combo list keeps the last five
        for (int i = 0; i < 7; i++) g.score(10, "T" + std::to_string(i));
        assert(g.s.comboLog.size() == 5 && g.s.comboLog.back() == "T6");
    }
    // grind variety from the board angle and the right stick at contact
    {
        Game g;
        emptyWorld(g);
        g.world.edges.push_back({{0, 1, 0}, {10, 1, 0}, true});
        auto setup = [&](float yaw, float spin) {
            g.s = Skater();
            g.s.state = S_AIR;
            g.s.pos = {5, 1.1f, 0.05f};
            g.s.vel = {5, -1, 0};
            g.s.yaw = yaw;
            g.s.bodySpin = spin;
        };
        setup(0, 0); g.tryGrind(0, 0);
        assert(g.s.state == S_GRIND && g.s.grindType == GT_5050);
        setup(0, 0); g.tryGrind(0, 1);
        assert(g.s.grindType == GT_NOSEGRIND && g.s.trickName == "NOSEGRIND");
        setup(0, 0); g.tryGrind(0, -1);
        assert(g.s.grindType == GT_50);
        setup(0, 0); g.tryGrind(0.7f, 0.7f);
        assert(g.s.grindType == GT_CROOKED);
        setup(0, 0); g.tryGrind(-0.7f, -0.7f);
        assert(g.s.grindType == GT_SMITH);
        setup(0, 0); g.tryGrind(0.7f, -0.7f);
        assert(g.s.grindType == GT_FEEBLE);
        setup(PI * 0.5f, 0); g.tryGrind(0, 0);
        assert(g.s.grindType == GT_BOARDSLIDE && g.s.grindIsSlide());
        setup(PI * 0.5f, 0); g.tryGrind(0, 1);
        assert(g.s.grindType == GT_NOSESLIDE);
        setup(PI * 0.5f, 0); g.tryGrind(0, -1);
        assert(g.s.grindType == GT_TAILSLIDE);
        setup(0, PI * 0.5f); g.tryGrind(0, 0);          // spun 90 degrees onto the rail
        assert(g.s.grindType == GT_BOARDSLIDE);
        setup(PI, 0); g.tryGrind(0, 0);                 // rode onto it backwards
        assert(g.s.grindType == GT_5050 && g.s.switchStance);
        assert(std::fabs(g.s.yaw) < 1e-4f);             // heading follows the edge
        // a ledge crossed with the body carried over the lip: lipslide
        g.world.edges[0].rail = false;
        setup(PI * 0.5f, 0); g.s.vel = {5, -1, 3}; g.tryGrind(0, 0);
        assert(g.s.grindType == GT_LIPSLIDE);
        // per-type points when the grind ends
        g.world.edges[0].rail = true;
        setup(0, 0); g.tryGrind(0, 1);
        g.s.grindDist = 2.f;
        g.endGrind(false);
        assert(g.s.trickName == "NOSEGRIND");
        assert(g.s.lineScore == grindDef(GT_NOSEGRIND).points + (int)(2.f * grindDef(GT_NOSEGRIND).perMeter));
        // every grind type has a name and points
        for (int t = 0; t < GT_COUNT; t++) {
            const GrindDef& gd = grindDef((GrindType)t);
            assert(gd.type == t && gd.name[0] && gd.points > 0);
        }
    }
    // wallride: shallow hit on a tall wall at speed rides it, then drops off
    {
        Game g;
        emptyWorld(g);
        g.world.solids.push_back({{0, 0, 0}, {10, 3, 1}});
        g.s.state = S_AIR;
        g.s.pos = {2, 1.0f, -0.5f};
        g.s.vel = {7, 1, 1.5f};
        g.s.fallStart = 1.f;
        Input none;
        for (int i = 0; i < 60 && g.s.state == S_AIR; i++) g.update(none, DT);
        assert(g.s.state == S_WALLRIDE);
        assert(std::fabs(g.s.wallN.z + 1.f) < 1e-4f);
        assert(g.s.vel.z == 0.f && g.s.vel.x > 5.f);
        for (int i = 0; i < 240 && g.s.state == S_WALLRIDE; i++) g.update(none, DT);
        assert(g.s.state == S_AIR || g.s.state == S_GROUND);
        assert(g.s.wallT <= 0.95f);
        assert(logged(g, "WALLRIDE"));
        assert(g.s.vel.z < 0.f);                        // pushed off the wall
    }
    // wallie: pop off the wall
    {
        Game g;
        emptyWorld(g);
        g.world.solids.push_back({{0, 0, 0}, {10, 3, 1}});
        g.s.state = S_AIR;
        g.s.pos = {2, 1.0f, -0.5f};
        g.s.vel = {7, 1, 1.5f};
        Input none, pop;
        pop.jump = true;
        for (int i = 0; i < 60 && g.s.state == S_AIR; i++) g.update(none, DT);
        assert(g.s.state == S_WALLRIDE);
        g.update(none, DT);
        g.update(pop, DT);
        assert(g.s.state == S_AIR);
        assert(logged(g, "WALLIE"));
        assert(g.s.vel.y > 3.f && g.s.vel.z < -2.f);
    }
    // head-on into the same wall bails
    {
        Game g;
        emptyWorld(g);
        g.world.solids.push_back({{0, 0, 0}, {10, 3, 1}});
        g.s.state = S_AIR;
        g.s.pos = {5, 1.0f, -0.6f};
        g.s.vel = {0, 1, 7};
        Input none;
        for (int i = 0; i < 60 && g.s.state == S_AIR; i++) g.update(none, DT);
        assert(g.s.state == S_BAIL);
    }
    // a slow sideways drift into it in the air (as out of a vert air) only brushes the wall:
    // the speed into it is taken away, the rider falls down beside it and lands
    {
        Game g;
        emptyWorld(g);
        g.world.solids.push_back({{0, 0, 0}, {10, 3, 1}});
        g.s.state = S_AIR;
        g.s.pos = {5, 2.0f, -0.6f};
        g.s.vel = {0, 2, 2.5f};
        g.s.fallStart = 2.f;
        Input none;
        bool touched = false;
        for (int i = 0; i < 240 && g.s.state == S_AIR; i++) {
            g.update(none, DT);
            touched = touched || g.s.pos.z > -0.27f;
        }
        assert(touched && g.s.state == S_GROUND);
        assert(g.s.pos.z < -0.25f && std::fabs(g.s.vel.z) < 1e-4f);
    }
    // slow motion: a big line near the apex eases time down, then back to normal
    {
        Game g;
        placeOnFlat(g);
        g.s.lineScore = 6000;
        Input pop, none;
        pop.jump = true;
        g.update(pop, DT);
        assert(g.s.state == S_AIR && g.timeScale == 1.f);
        float minTs = 1.f;
        for (int i = 0; i < 240; i++) { g.update(none, DT * g.timeScale); minTs = std::min(minTs, g.timeScale); }
        assert(minTs < 0.7f);
        for (int i = 0; i < 480; i++) g.update(none, DT * g.timeScale);
        assert(g.timeScale == 1.f);
        // a normal ollie with a small line stays at full speed
        Game h;
        placeOnFlat(h);
        h.update(pop, DT);
        for (int i = 0; i < 240; i++) { h.update(none, DT); assert(h.timeScale == 1.f); }
    }
    // slam score: a bail from height scores, names body parts, shows the score on getting up
    {
        Game g;
        placeOnFlat(g);
        g.s.state = S_AIR;
        g.s.pos.y = 13.f;
        g.s.fallStart = 13.f;
        Input none;
        for (int i = 0; i < 480 && g.s.state == S_AIR; i++) g.update(none, DT);
        assert(g.s.state == S_BAIL);
        assert(g.s.bailText == "SLAMMED HARD");
        assert(g.s.slamScore > 0 && !g.s.slamParts.empty());
        int s0 = g.s.slamScore;
        for (int i = 0; i < 480 && g.s.state == S_BAIL; i++) g.update(none, DT);
        assert(g.s.state == S_GROUND);
        assert(g.s.slamScore >= s0);
        assert(g.s.trickName == "SLAM SCORE " + std::to_string(g.s.slamScore));
        assert(g.s.bestSlam == g.s.slamScore);
        // a small slam afterwards does not lower the best
        int best = g.s.bestSlam;
        g.bail("CLIPPED A WALL");
        assert(g.s.slamScore < best);
        for (int i = 0; i < 480 && g.s.state == S_BAIL; i++) g.update(none, DT);
        assert(g.s.bestSlam == best);
    }
}

// The Kicker Wall spot on the real map: push from the spot, ollie off the kicker lip
// and the skater meets the painted wall shallow enough for a wallride (FEAT-003 rules).
static void testKickerWall() {
    for (float popX : {75.5f, 76.0f, 76.3f}) {
        Game g;
        g.resetSim(true);
        int idx = -1;
        for (size_t i = 0; i < g.world.spots.size(); i++)
            if (std::strcmp(g.world.spots[i].name, "KICKER WALL") == 0) idx = (int)i;
        assert(idx >= 0);
        g.gotoSpot(idx);
        Input ride;
        ride.push = true;
        bool popped = false, walled = false;
        for (int i = 0; i < 900 && !walled; i++) {
            Input in = ride;
            if (!popped && g.s.state == S_GROUND && g.s.pos.x > popX) { in.jump = true; popped = true; }
            g.update(in, DT);
            assert(g.s.state != S_BAIL);
            walled = g.s.state == S_WALLRIDE;
        }
        assert(popped && walled);
        assert(g.s.pos.x > 75.f && g.s.pos.x < 93.f);              // on the painted wall
        assert(std::fabs(g.s.wallN.z + 1.f) < 1e-4f);
    }
}

// Transition physics (FEAT-006): ground velocity follows the surface tangent, convex lips
// launch, near-vertical quarters give vert air, landings keep the tangent speed.
static void rollFrom(Game& g, Vec3 pos, float vx) {
    g.s.state = S_GROUND;
    g.s.pos = pos;
    g.s.yaw = 0;
    g.s.vel = {vx, 0, 0};
}

static void testTransitions() {
    Input none;
    // (a) rolling over a kicker lip without any input launches along the tangent
    {
        Game g;
        emptyWorld(g);
        g_fields.push_back({10, -5, 12.5f, 5, 1, 0.f, 0.9f});
        rollFrom(g, {9.5f, 0, 0}, 8.f);                    // 8 m/s at the kicker
        for (int i = 0; i < 240 && g.s.state == S_GROUND; i++) g.update(none, DT);
        assert(g.s.state == S_AIR);
        assert(g.s.vel.y > 1.f);
        assert(g.s.pos.x > 12.3f && g.s.pos.y > 0.8f);
        assert(!g.s.popped);
        for (int i = 0; i < 240 && g.s.state == S_AIR; i++) g.update(none, DT);
        assert(g.s.state == S_GROUND && g.s.vel.x > 4.f);   // lands rolling, no bail
    }
    // quarter pipe (foot x 10, radius 3) with a deck and a metal coping at x 13
    auto quarter = [](Game& g) {
        emptyWorld(g);
        g_fields.push_back({10, -5, 13, 5, 0, 10.f, 3.f});
        g.world.solids.push_back({{13, 0, -5}, {15, 3, 5}});
        g.world.edges.push_back({{13, 3, -5}, {13, 3, 5}, true});
    };
    // (b) high speed: vert air above the coping, back down onto the transition, fakie
    {
        Game g;
        quarter(g);
        rollFrom(g, {8, 0, 0}, 12.f);
        bool air = false;
        float apex = 0;
        for (int i = 0; i < 600; i++) {
            g.update(none, DT);
            assert(g.s.state != S_BAIL && g.s.state != S_GRIND);
            if (g.s.state == S_AIR) {
                air = true;
                apex = std::max(apex, g.s.pos.y);
                assert(g.s.pos.x < 13.f);                       // never over the deck
            }
            if (air && g.s.state == S_GROUND) break;
        }
        assert(air && g.s.state == S_GROUND);
        assert(apex > 3.3f);
        assert(g.s.vel.x < 0.f && g.s.pos.x < 13.f);           // rolling away from the coping
        assert(std::cos(g.s.yaw) > 0.9f);                       // heading still to the wall: fakie
        for (int i = 0; i < 120; i++) { g.update(none, DT); assert(g.s.state == S_GROUND); }
        assert(g.s.vel.x < -3.f);                               // speed back from the drop
    }
    // vert air allows a spin: a full stick held turns the body
    {
        Game g;
        quarter(g);
        rollFrom(g, {8, 0, 0}, 12.f);
        for (int i = 0; i < 600 && g.s.state != S_AIR; i++) g.update(none, DT);
        assert(g.s.state == S_AIR);
        Input spin;
        spin.lsX = 1.f;
        for (int i = 0; i < 20; i++) g.update(spin, DT);
        assert(std::fabs(g.s.bodySpin) > 0.5f);
    }
    // (c) low speed: rolls up part of the way and back down without launching
    {
        Game g;
        quarter(g);
        rollFrom(g, {9.5f, 0, 0}, 5.f);
        float top = 0;
        bool back = false;
        for (int i = 0; i < 360; i++) {
            g.update(none, DT);
            assert(g.s.state == S_GROUND);
            top = std::max(top, g.s.pos.y);
            if (g.s.vel.x < -1.f) back = true;
        }
        assert(top > 0.4f && top < 1.5f);
        assert(back);
        // energy: the climb costs about g*h (no more than the friction can explain)
        assert(top > 5.f * 5.f / (2 * 12.5f) * 0.6f);
    }
    // (d) rolling off a flat ledge still drops with no vertical speed
    {
        Game g;
        emptyWorld(g);
        g.world.solids.push_back({{10, 0, -5}, {14, 0.5f, 5}});
        rollFrom(g, {12, 0.5f, 0}, 6.f);
        for (int i = 0; i < 120 && g.s.state == S_GROUND; i++) g.update(none, DT);
        assert(g.s.state == S_AIR);
        assert(std::fabs(g.s.vel.y) < 0.1f);
        assert(g.s.pos.x > 14.f);
    }
    // landing on a slope keeps the tangent speed, impact is the normal part only
    {
        Game g;
        emptyWorld(g);
        g_fields.push_back({0, -5, 10, 5, 1, 3.f, 0.f});        // landing ramp falling with +x
        g.s.state = S_AIR;
        g.s.pos = {4, 2.5f, 0};
        g.s.fallStart = 3.f;
        g.s.vel = {7, -3, 0};
        for (int i = 0; i < 120 && g.s.state == S_AIR; i++) g.update(none, DT);
        assert(g.s.state == S_GROUND);
        assert(g.s.vel.len() > 7.f && g.s.vel.y < -1.f);        // rolling down the slope
    }
    // spine: two back to back quarters without a deck, a fast climb transfers over the ridge
    {
        Game g;
        emptyWorld(g);
        g_fields.push_back({0, -5, 1.8f, 5, 0, 0.f, 1.8f});
        g_fields.push_back({1.8f, -5, 3.6f, 5, 2, 3.6f, 1.8f});
        rollFrom(g, {-4, 0, 0}, 9.f);
        bool air = false;
        for (int i = 0; i < 600; i++) {
            g.update(none, DT);
            assert(g.s.state != S_BAIL);
            if (g.s.state == S_AIR) air = true;
            if (air && g.s.state == S_GROUND) break;
        }
        assert(air && g.s.state == S_GROUND);
        assert(g.s.pos.x > 1.8f && g.s.vel.x > 0.f);            // came down the far side
    }
    // drop-in: rolling over the deck edge of a quarter follows the transition down
    {
        Game g;
        quarter(g);
        g.world.edges.clear();
        g.s.state = S_GROUND;
        g.s.pos = {14, 3, 0};
        g.s.yaw = 3.14159265f;
        g.s.vel = {-3, 0, 0};
        float minX = 14;
        for (int i = 0; i < 240; i++) {
            g.update(none, DT);
            assert(g.s.state != S_BAIL);
            minX = std::min(minX, g.s.pos.x);
        }
        assert(minX < 9.f && g.s.vel.x < -5.f);                 // down and away at speed
    }
    // (e) mega ramp: drop in from the deck, the kicker launches without an ollie and the
    // skater lands on the landing ramp past the knuckle
    {
        Game g;
        g.resetSim(true);
        int idx = -1;
        for (size_t i = 0; i < g.world.spots.size(); i++)
            if (std::strcmp(g.world.spots[i].name, "MEGA RAMP") == 0) idx = (int)i;
        assert(idx >= 0);
        g.gotoSpot(idx);
        Input ride;
        ride.push = true;
        bool launched = false, landed = false;
        float apex = 0;
        for (int i = 0; i < 1200 && !landed; i++) {
            g.update(ride, DT);
            assert(g.s.state != S_BAIL);
            if (g.s.state == S_AIR && g.s.pos.x > World::MEGA_KX1 - 0.2f && g.s.pos.x < World::MEGA_KX1 + 0.5f &&
                g.s.vel.y > 2.f) launched = true;
            if (launched && g.s.state == S_AIR) apex = std::max(apex, g.s.pos.y);
            if (launched && g.s.state == S_GROUND) landed = true;
        }
        assert(launched && landed);
        assert(!g.s.popped && g.s.totalScore == 0);              // no ollie was done
        assert(apex > World::MEGA_KH + 1.f);
        assert(g.s.pos.x > World::MEGA_LX0 && g.s.pos.x < 91.f);
        assert(g.s.pos.y > 0.3f && g.s.vel.x > 4.f);             // on the landing, still rolling
    }
}

// Review round 2: the right stick drives grind selection, manual scoring and slow motion
// through Game::update (the earlier tests called tryGrind / endManual directly).
// Rolling out (round 3 FEAT-006): constant rolling resistance plus quadratic air drag
// instead of a linear brake. A push coasts far, braking still stops quickly, pushing
// levels off near the cap and a long downhill reaches a finite terminal speed.
static void testCoasting() {
    Input none;
    // (a) 5 m/s on flat ground, no input: still >= 3.5 m/s after 7 m, >= 25 m roll-out
    {
        Game g;
        emptyWorld(g);
        rollFrom(g, {0, 0, 0}, 5.f);
        float at7 = -1, outX = -1;
        for (int i = 0; i < 120 * 60 && outX < 0; i++) {
            g.update(none, DT);
            assert(g.s.state == S_GROUND);
            if (at7 < 0 && g.s.pos.x >= 7.f) at7 = g.s.speed;
            if (g.s.speed < 1.f) outX = g.s.pos.x;
        }
        assert(at7 >= 3.5f);
        assert(outX >= 25.f);
        for (int i = 0; i < 120 * 10; i++) g.update(none, DT);
        assert(g.s.speed < 0.05f);                          // comes to rest, no creeping
    }
    // (b) 10 m/s: between 7.5 and 9.5 m/s after 2 s
    {
        Game g;
        emptyWorld(g);
        rollFrom(g, {0, 0, 0}, 10.f);
        for (int i = 0; i < 240; i++) g.update(none, DT);
        assert(g.s.state == S_GROUND);
        assert(g.s.speed > 7.5f && g.s.speed < 9.5f);
    }
    // (c) foot brake from 8 m/s stops within about 4 m
    {
        Game g;
        emptyWorld(g);
        rollFrom(g, {0, 0, 0}, 8.f);
        Input brake;
        brake.brake = true;
        for (int i = 0; i < 120 * 4; i++) {
            g.update(brake, DT);
            assert(g.s.state == S_GROUND && !g.s.powerslide);
            if (g.s.speed <= 0.05f) break;
        }
        assert(g.s.speed <= 0.05f);
        assert(g.s.pos.x < 4.2f);
    }
    // (d) holding push from rest reaches the cap in a few pushes and does not overshoot it
    {
        Game g;
        emptyWorld(g);
        rollFrom(g, {0, 0, 0}, 0.f);
        Input push;
        push.push = true;
        float reach = -1, top = 0;
        for (int i = 0; i < 120 * 10; i++) {
            g.update(push, DT);
            top = std::max(top, g.s.speed);
            if (reach < 0 && g.s.speed >= 8.5f) reach = i * DT;
        }
        assert(reach > 0 && reach < 6.f);
        assert(top < 9.6f);
        // let go at the cap: the board rolls on for a long way (moved back from the map edge)
        g.s.pos.x = -100.f;
        float x0 = g.s.pos.x;
        while (g.s.speed > 1.f) g.update(none, DT);
        assert(g.s.pos.x - x0 > 50.f);
    }
    // (e) steady downhill with the hill road grade (1 in 6): finite terminal speed below 22 m/s.
    // The map is about 224 m wide, so the rider is shifted back up the same slope
    // ("treadmill") whenever he nears the far end.
    {
        Game g;
        emptyWorld(g);
        g_fields.push_back({-110, -5, 110, 5, 1, 40.f, 40.f - 220.f / 6.f});
        rollFrom(g, {-100, 40.f - 10.f / 6.f, 0}, 2.f);
        float prev = 0;
        for (int t = 0; t < 40; t++) {
            prev = g.s.speed;
            for (int i = 0; i < 120; i++) {
                g.update(none, DT);
                assert(g.s.state == S_GROUND);
                assert(std::isfinite(g.s.speed) && g.s.speed < 22.f);
                if (g.s.pos.x > 90.f) { g.s.pos.x -= 180.f; g.s.pos.y += 30.f; }
            }
        }
        assert(g.s.speed > 15.f);                           // faster than any push
        assert(std::fabs(g.s.speed - prev) < 0.3f);         // levelled off
    }
    // (f) the real hill road with no input: the run-out quarter at its foot sends the rider
    // back up the road instead of into the graffiti wall (no bail at any start speed)
    for (float v0 : {0.5f, 3.f, 9.f}) {
        Game g;
        g.resetSim(true);
        rollFrom(g, {72.2f, 6.f, -43.f}, v0);
        g.s.pos.y = g.world.supportHeight(72.2f, -43.f, 6.3f);
        float vmax = 0, back = 1e9f;
        bool turned = false;
        for (int i = 0; i < 120 * 30; i++) {
            g.update(none, DT);
            assert(g.s.state != S_BAIL);
            assert(g.s.pos.x < 111.f);
            vmax = std::max(vmax, g.s.speed);
            if (g.s.pos.x > 108.f) turned = true;
            if (turned) back = std::min(back, g.s.pos.x);
        }
        assert(vmax > 10.f);                                // the road is fast now
        assert(turned && back < 106.f);                     // rolled back up the road
        assert(g.s.state == S_GROUND);
    }
    // (f2) angled runs down the road (up to about 18 degrees off straight, with and without
    // pushing): the vert air out of the run-out quarter keeps its sideways drift. North it
    // brushes the tall side wall and falls back into the run-out (never into the alley
    // behind it), south it flies out of the open end onto the street. No bail either way.
    for (float hd : {-0.32f, -0.28f, -0.24f, 0.24f, 0.28f, 0.32f})
        for (int pushT : {0, 4}) {
            Game g;
            g.resetSim(true);
            rollFrom(g, {72.2f, 6.f, -43.f}, pushT ? 9.f : 0.5f);
            g.s.pos.y = g.world.supportHeight(72.2f, -43.f, 6.3f);
            g.s.yaw = hd;
            g.s.vel = {g.s.vel.x * std::cos(hd), 0, g.s.vel.x * std::sin(hd)};
            Input push;
            push.push = true;
            float peak = 0;
            for (int i = 0; i < 120 * 30; i++) {
                g.update(i < pushT * 120 ? push : none, DT);
                assert(g.s.state != S_BAIL);
                assert(g.s.pos.x < 111.f && g.s.pos.z > -56.f);
                if (g.s.pos.x > 108.f) peak = std::max(peak, g.s.pos.y);
            }
            assert(peak > 3.f);                             // it did go up the quarter
            assert(g.s.state == S_GROUND && g.s.pos.y < 0.3f);
        }
    // (g) the road foot is open from the street: push north along the graffiti wall, turn
    // west at the foot and push up the road onto the plateau
    for (float x0 : {108.3f, 109.8f}) {
        const float PI = 3.14159265f;
        Game g;
        g.resetSim(true);
        rollFrom(g, {x0, 0, -18}, 0.f);
        g.s.yaw = -PI / 2;
        int phase = 0;
        bool top = false;
        for (int i = 0; i < 120 * 40 && !top; i++) {
            Input in;
            in.push = true;
            if (phase == 0 && g.s.pos.z < -43.f) {
                assert(g.s.pos.y < 0.5f);                   // at the foot, not on top of something
                phase = 1;
            }
            if (phase == 1) {
                in.right = true;
                if (std::cos(g.s.yaw) < -0.99f) phase = 2;
            }
            g.update(in, DT);
            assert(g.s.state != S_BAIL);
            top = g.s.pos.y > 5.9f && g.s.pos.x < 72.f;
        }
        assert(phase == 2 && top);
    }
}

static void testStickInterplay() {
    const float PI = 3.14159265f;
    // a 12 m rail at 0.6 m on empty ground, skater falling onto it moving +x
    auto railSetup = [](Game& g) {
        emptyWorld(g);
        g.world.edges.push_back({{0, 0.6f, 0}, {12, 0.6f, 0}, true});
        g.s = Skater();
        g.s.state = S_AIR;
        g.s.pos = {1, 1.4f, 0};
        g.s.vel = {6, 0, 0};
        g.s.yaw = 0;
        g.s.fallStart = 1.4f;
    };
    struct Pose { float x, y; GrindType t; };
    const Pose poses[] = {{0.7f, 0.7f, GT_CROOKED}, {-0.7f, -0.7f, GT_SMITH}, {0.7f, -0.7f, GT_FEEBLE}};
    for (const Pose& p : poses) {
        // pose held from the start of the air: no free flip, the grind is held
        {
            Game g;
            railSetup(g);
            Driver d(g);
            for (int i = 0; i < 240 && g.s.state == S_AIR; i++) {
                d.step(p.x, p.y);
                assert(g.s.flip == F_NONE && g.s.lineScore == 0);
            }
            assert(g.s.state == S_GRIND && g.s.grindType == p.t);
            for (int i = 0; i < 72; i++) { d.step(p.x, p.y); assert(g.s.state == S_GRIND); }
        }
        // pose taken a few frames before contact: same grind, no forced flip-out
        {
            Game g;
            railSetup(g);
            Driver d(g);
            for (int i = 0; i < 240 && g.s.state == S_AIR && g.s.pos.y > 0.9f; i++) d.step(0, 0);
            assert(g.s.state == S_AIR);
            for (int i = 0; i < 240 && g.s.state == S_AIR; i++) d.step(p.x, p.y);
            assert(g.s.state == S_GRIND && g.s.grindType == p.t);
            for (int i = 0; i < 72; i++) { d.step(p.x, p.y); assert(g.s.state == S_GRIND); }
            assert(g.s.flip == F_NONE);
        }
    }
    // a quick free flick in the grind does not pop out; pull back + flick left does,
    // with a kickflip, and the grind is scored
    {
        Game g;
        railSetup(g);
        Driver d(g);
        for (int i = 0; i < 240 && g.s.state == S_AIR; i++) d.step(0, 0);
        assert(g.s.state == S_GRIND && g.s.grindType == GT_5050);
        d.move(0, 0, -1, 0, 0.03f);
        d.move(-1, 0, 0, 0, 0.03f);
        d.hold(0, 0, 0.1f);
        assert(g.s.state == S_GRIND);
        d.move(0, 0, 0, -1, 0.04f);
        d.hold(0, -1, 0.15f);
        assert(g.s.state == S_GRIND);
        d.move(0, -1, -1, 0, 0.05f);
        d.move(-1, 0, 0, 0, 0.03f);
        assert(g.s.state == S_AIR && g.s.flip == F_KICK);
        assert(logged(g, "50-50"));
    }
    // a late flick right before the rail: the board is not caught in time, bail
    {
        Game g;
        railSetup(g);
        Driver d(g);
        for (int i = 0; i < 240 && g.s.state == S_AIR && g.s.pos.y > 1.2f; i++) d.step(0, 0);
        d.move(0, 0, -1, 0, 0.03f);
        d.move(-1, 0, 0, 0, 0.03f);
        assert(g.s.state == S_AIR && g.s.flip == F_KICK);
        for (int i = 0; i < 240 && g.s.state == S_AIR; i++) d.step(0, 0);
        assert(g.s.state == S_BAIL && g.s.bailText == "FLIPPED INTO THE RAIL");
    }
    // review v2: a grind pose taken just before contact on a short edge and released
    // right after the exit (within MAX_STROKE) fires no late flip, the rider lands clean
    for (float len : {1.0f, 1.5f, 2.0f})
        for (const Pose& p : poses) {
            Game g;
            emptyWorld(g);
            g.world.edges.push_back({{0, 0.6f, 0}, {len, 0.6f, 0}, true});
            g.s = Skater();
            g.s.state = S_AIR;
            g.s.pos = {-2.3f, 1.4f, 0};
            g.s.vel = {6, 0, 0};
            g.s.yaw = 0;
            g.s.fallStart = 1.4f;
            Driver d(g);
            for (int i = 0; i < 240 && g.s.state == S_AIR && g.s.pos.y > 0.9f; i++) d.step(0, 0);
            assert(g.s.state == S_AIR);
            float poseT = 0;
            for (int i = 0; i < 240 && g.s.state == S_AIR; i++) { d.step(p.x, p.y); poseT += DT; }
            assert(g.s.state == S_GRIND && g.s.grindType == p.t);
            for (int i = 0; i < 240 && g.s.state == S_GRIND; i++) { d.step(p.x, p.y); poseT += DT; }
            assert(g.s.state == S_AIR);                    // rolled off the end
            for (int i = 0; i < 4; i++) { d.step(p.x, p.y); poseT += DT; }
            assert(poseT < FlickDetector::MAX_STROKE);     // the release would still fire
            d.move(p.x, p.y, 0, 0, 0.03f);
            for (int i = 0; i < 240 && g.s.state == S_AIR; i++) {
                d.step(0, 0);
                assert(g.s.flip == F_NONE);
            }
            assert(g.s.flip == F_NONE);
            assert(g.s.state == S_GROUND);
            assert(g.s.totalScore > 0);                    // the grind was banked
        }
    // joined segments, review v3: a joint that runs on (collinear or a non-collinear kink
    // of 25 degrees) continues the same grind, one trick for the whole run; a 90 degree
    // joint ends it and the rider lands past the end instead of turning onto the next edge
    struct Joint { Vec3 b; bool continues; };
    const Joint joints[] = {{{6, 0.6f, 0}, true}, {{5.5f, 0.6f, 1.2f}, true}, {{3, 0.6f, 3}, false}};
    for (const Joint& jt : joints) {
        Game g;
        emptyWorld(g);
        g.world.edges.push_back({{0, 0.6f, 0}, {3, 0.6f, 0}, true});
        g.world.edges.push_back({{3, 0.6f, 0}, jt.b, true});
        g.s = Skater();
        g.s.state = S_AIR;
        g.s.pos = {-2.3f, 1.4f, 0};
        g.s.vel = {6, 0, 0};
        g.s.fallStart = 1.4f;
        Driver d(g);
        bool second = false;
        int grinds = 0;
        int prev = g.s.state;
        for (int i = 0; i < 1200; i++) {
            d.step(0, 0);
            if (g.s.state == S_GRIND && prev != S_GRIND) grinds++;
            if (g.s.state == S_GRIND && g.s.grindEdge == 1) second = true;
            prev = g.s.state;
        }
        assert(grinds == 1);
        assert(second == jt.continues);
        assert(g.s.state == S_GROUND);
        assert(g.s.comboLog.size() == 1 && g.s.lineScore == 0 && g.s.totalScore > 0);   // one trick, banked
        if (jt.continues) assert(g.s.pos.x > jt.b.x - 0.01f && g.s.pos.z >= jt.b.z - 0.01f);
        else assert(g.s.pos.x > 3.2f && std::fabs(g.s.pos.z) < 0.05f);         // straight on
    }
    // review v3: no-input ride off a corner of a four-edge ledge box (ledgeBox: solid
    // plus four top edges sharing their corner points). It used to ping-pong between the
    // edge just left and the perpendicular edge from that corner forever (546 grinds and
    // a line of 587 295 in 10 s at the real bench). Every edge, both directions
    {
        auto boxSetup = [](Game& g) {
            emptyWorld(g);
            const float x0 = 0, z0 = 0, x1 = 2.2f, z1 = 0.8f, h = 0.42f;
            g.world.solids.push_back({{x0, 0, z0}, {x1, h, z1}});
            g.world.edges.push_back({{x0, h, z0}, {x1, h, z0}, false});
            g.world.edges.push_back({{x0, h, z1}, {x1, h, z1}, false});
            g.world.edges.push_back({{x0, h, z0}, {x0, h, z1}, false});
            g.world.edges.push_back({{x1, h, z0}, {x1, h, z1}, false});
        };
        for (int e = 0; e < 4; e++)
            for (int dir = 0; dir < 2; dir++) {
                Game g;
                boxSetup(g);
                GrindEdge ed = g.world.edges[e];
                Vec3 a = dir ? ed.b : ed.a, b = dir ? ed.a : ed.b;
                Vec3 u = (b - a).normalized();
                Vec3 p = a + (b - a) * 0.3f;
                g.s = Skater();
                g.s.state = S_AIR;
                g.s.pos = {p.x, p.y + 0.3f, p.z};
                g.s.vel = u * 5.f;
                g.s.yaw = std::atan2(u.z, u.x);
                g.s.fallStart = g.s.pos.y;
                Driver d(g);
                int grinds = 0, prev = g.s.state;
                for (int i = 0; i < 1200; i++) {          // 10 s, no input
                    d.step(0, 0);
                    if (g.s.state == S_GRIND && prev != S_GRIND) grinds++;
                    prev = g.s.state;
                }
                assert(grinds == 1);
                assert(g.s.state == S_GROUND && g.s.mult == 1 && g.s.lineScore == 0);
                assert(g.s.totalScore > 0 && g.s.totalScore < 400);
                assert((g.s.pos - b).dot(u) > 0.5f);     // rode on past the corner
            }
    }
    // the same on real ledge corners of Halvern Bay: bench, ledge 1, hump block,
    // pyramid top (hip lines meet its corners), lip ledge, funbox top
    {
        struct Box { float x0, z0, x1, z1, h; };
        const Box boxes[] = {{7.0f, 29.6f, 9.2f, 30.4f, 0.42f}, {-4.5f, -4, 0, -2.2f, 0.45f},
                             {3, -20, 7, -17, 0.3f}, {-54, -53, -48, -47, 1.0f},
                             {74, World::DITCH_Z - World::DITCH_RW - 1.8f, 92, World::DITCH_Z - World::DITCH_RW - 1.0f, 0.45f},
                             {-4, 12, 0, 16, 0.9f}};
        Game base;
        base.resetSim(true);
        for (const Box& bx : boxes) {
            int found = 0;
            for (size_t e = 0; e < base.world.edges.size(); e++) {
                const GrindEdge& ed = base.world.edges[e];
                auto onBox = [&bx](const Vec3& q) {
                    return std::fabs(q.y - bx.h) < 1e-3f &&
                           (std::fabs(q.x - bx.x0) < 1e-3f || std::fabs(q.x - bx.x1) < 1e-3f) &&
                           (std::fabs(q.z - bx.z0) < 1e-3f || std::fabs(q.z - bx.z1) < 1e-3f);
                };
                if (!onBox(ed.a) || !onBox(ed.b)) continue;
                found++;
                for (int dir = 0; dir < 2; dir++) {
                    Game g;
                    g.resetSim(true);
                    Vec3 a = dir ? ed.b : ed.a, b = dir ? ed.a : ed.b;
                    Vec3 u = (b - a).normalized();
                    Vec3 p = b - u * std::min(1.2f, (b - a).len() * 0.7f);
                    g.s = Skater();
                    g.s.state = S_AIR;
                    g.s.pos = {p.x, p.y + 0.3f, p.z};
                    g.s.vel = u * 5.f;
                    g.s.yaw = std::atan2(u.z, u.x);
                    g.s.fallStart = g.s.pos.y;
                    Driver d(g);
                    int grinds = 0, prev = g.s.state;
                    for (int i = 0; i < 1200; i++) {
                        d.step(0, 0);
                        if (g.s.state == S_GRIND && prev != S_GRIND) grinds++;
                        prev = g.s.state;
                    }
                    assert(grinds == 1);
                    assert(g.s.state == S_GROUND && g.s.mult == 1 && g.s.lineScore == 0);
                    assert(g.s.totalScore > 0 && g.s.totalScore < 400);
                }
            }
            assert(found == 4);
        }
    }
    // the Backlot DIY kink rail (flat, down, flat): one grind over all three segments
    {
        Game g;
        g.resetSim(true);
        g.s = Skater();
        g.s.state = S_AIR;
        g.s.pos = {-10, 1.2f, -29.6f};
        g.s.vel = {0, 0, 5};
        g.s.yaw = PI * 0.5f;
        g.s.fallStart = 1.2f;
        Driver d(g);
        int grinds = 0, prev = g.s.state;
        std::vector<int> visited;
        for (int i = 0; i < 1200; i++) {
            d.step(0, 0);
            if (g.s.state == S_GRIND && prev != S_GRIND) grinds++;
            if (g.s.state == S_GRIND && (visited.empty() || visited.back() != g.s.grindEdge))
                visited.push_back(g.s.grindEdge);
            prev = g.s.state;
        }
        assert(grinds == 1 && visited.size() == 3 && g.s.comboLog.size() == 1);
        assert(g.s.state == S_GROUND && g.s.pos.z > -21.5f);
        assert(g.s.totalScore > 0);
    }
    // bowl and pool coping (24 and 18 segments, 15 and 20 degree joints): one grind
    // around the rim until it gets too slow, then the rider drops off and lands
    for (int k = 0; k < 2; k++) {
        Game g;
        g.resetSim(true);
        float cx = k ? World::POOL_X : World::BOWL_X, cz = k ? World::POOL_Z : World::BOWL_Z;
        float r = (k ? World::POOL_R : World::BOWL_R) + 0.02f;
        g.s = Skater();
        g.s.state = S_AIR;
        g.s.pos = {cx + r, 0.35f, cz + 0.2f};          // just past the first joint at angle 0
        g.s.vel = {0, 0, 6};                           // along the rim (counterclockwise in x-z)
        g.s.yaw = PI * 0.5f;
        g.s.fallStart = 0.35f;
        Driver d(g);
        int grinds = 0, prev = g.s.state;
        std::vector<int> visited;
        for (int i = 0; i < 1800; i++) {
            d.step(0, 0);
            if (g.s.state == S_GRIND && prev != S_GRIND) grinds++;
            if (g.s.state == S_GRIND && (visited.empty() || visited.back() != g.s.grindEdge))
                visited.push_back(g.s.grindEdge);
            prev = g.s.state;
        }
        assert(grinds == 1 && visited.size() >= 4);
        assert(g.s.state == S_GROUND || g.s.state == S_BAIL);
        assert(g.s.state == S_BAIL || g.s.totalScore > 0);
    }
    // round 3: the joints set yaw / slope in one step, the display turns over smoothly.
    // Bowl and pool coping (heading) and the kink rail (slope): the displayed board
    // direction changes by less than 3 degrees per substep while the physical one
    // jumps, and the offset is under 1 degree 0.3 s after a joint
    for (int k = 0; k < 3; k++) {
        Game g;
        g.resetSim(true);
        g.s = Skater();
        g.s.state = S_AIR;
        if (k < 2) {
            float cx = k ? World::POOL_X : World::BOWL_X, cz = k ? World::POOL_Z : World::BOWL_Z;
            float r = (k ? World::POOL_R : World::BOWL_R) + 0.02f;
            g.s.pos = {cx + r, 0.35f, cz + 0.2f};
            g.s.vel = {0, 0, 6};
        } else {
            g.s.pos = {-10, 1.2f, -29.6f};         // Backlot DIY kink rail
            g.s.vel = {0, 0, 5};
        }
        g.s.yaw = PI * 0.5f;
        g.s.fallStart = g.s.pos.y;
        Driver d(g);
        const float stepMax = 3.f * PI / 180.f, oneDeg = PI / 180.f;
        auto angleOf = [](const Vec3& a, const Vec3& b) {
            return std::acos(clampf(a.normalized().dot(b.normalized()), -1.f, 1.f));
        };
        Vec3 prevDisp, prevPhys;
        int prevEdge = -1, joints = 0, decayChecks = 0, lastJoint = -1000;
        float maxDisp = 0, maxPhys = 0, maxYawStep = 0;
        float prevYaw = g.s.dispYaw();
        for (int i = 0; i < 1800; i++) {
            d.step(0, 0);
            if (i == lastJoint + 36 && g.s.state != S_BAIL) {   // 0.3 s after the latest joint
                assert(std::fabs(g.s.dispYawOff) < oneDeg && std::fabs(g.s.dispPitchOff) < oneDeg);
                decayChecks++;
            }
            if (g.s.state != S_GRIND) { prevEdge = -1; continue; }
            Vec3 disp = g.grindBoardDir();
            const GrindEdge& e = g.world.edges[g.s.grindEdge];
            Vec3 phys = (e.b - e.a).normalized();
            if (phys.dot(g.s.vel) < 0) phys = -phys;
            if (prevEdge >= 0) {
                maxDisp = std::max(maxDisp, angleOf(disp, prevDisp));
                maxPhys = std::max(maxPhys, angleOf(phys, prevPhys));
                maxYawStep = std::max(maxYawStep, std::fabs(wrapAngle(g.s.dispYaw() - prevYaw)));
                if (g.s.grindEdge != prevEdge) { joints++; lastJoint = i; }
            }
            prevDisp = disp; prevPhys = phys; prevEdge = g.s.grindEdge;
            prevYaw = g.s.dispYaw();
        }
        assert(joints >= 2);
        assert(maxPhys > 5.f * oneDeg);                 // the edges themselves jump
        assert(maxDisp < stepMax && maxYawStep < stepMax);
        assert(decayChecks >= 1);
    }
    // a slow grind on a long rail stalls: the rider drops off before the end and lands
    {
        Game g;
        railSetup(g);
        g.s.vel = {2.5f, 0, 0};
        Driver d(g);
        int grinds = 0, prev = g.s.state;
        float maxX = 0;
        for (int i = 0; i < 1800; i++) {
            d.step(0, 0);
            if (g.s.state == S_GRIND && prev != S_GRIND) grinds++;
            if (g.s.state == S_GRIND) maxX = std::max(maxX, g.s.pos.x);
            prev = g.s.state;
        }
        assert(grinds == 1 && maxX < 11.f);
        assert(g.s.state == S_GROUND && g.s.totalScore > 0);
    }
    // after a grind exit a real late flick (a new stroke) still works
    {
        Game g;
        emptyWorld(g);
        g.world.edges.push_back({{0, 0.6f, 0}, {1.5f, 0.6f, 0}, true});
        g.s = Skater();
        g.s.state = S_AIR;
        g.s.pos = {-2.3f, 1.4f, 0};
        g.s.vel = {6, 0, 0};
        g.s.fallStart = 1.4f;
        Driver d(g);
        for (int i = 0; i < 240 && g.s.state == S_AIR; i++) d.step(0.7f, 0.7f);
        assert(g.s.state == S_GRIND);
        d.move(0.7f, 0.7f, 0, 0, 0.03f);                 // pose released in the grind
        for (int i = 0; i < 240 && g.s.state == S_GRIND; i++) d.step(0, 0);
        assert(g.s.state == S_AIR && g.s.flip == F_NONE);
        d.move(0, 0, -1, 0, 0.03f);
        d.move(-1, 0, 0, 0, 0.03f);
        assert(g.s.flip == F_KICK);
    }
    // a free flick during a wallride keeps riding the wall
    {
        Game g;
        emptyWorld(g);
        g.world.solids.push_back({{0, 0, 0}, {10, 3, 1}});
        g.s.state = S_AIR;
        g.s.pos = {2, 1.0f, -0.5f};
        g.s.vel = {7, 1, 1.5f};
        Driver d(g);
        for (int i = 0; i < 60 && g.s.state == S_AIR; i++) d.step(0, 0);
        assert(g.s.state == S_WALLRIDE);
        d.move(0, 0, 0.7f, 0.7f, 0.03f);
        d.move(0.7f, 0.7f, 0, 0, 0.03f);
        assert(g.s.state == S_WALLRIDE);
    }
    // manual wiggling: 20 short passes in and out of the band score nothing
    {
        Game g;
        placeOnFlat(g);
        g.s.vel = heading(g) * 5.f;
        Driver d(g);
        int manuals = 0;
        for (int k = 0; k < 20; k++) {
            for (int i = 0; i < 14; i++) d.step(0, -0.5f);
            manuals += g.s.state == S_MANUAL;
            for (int i = 0; i < 18; i++) d.step(0, 0);
            g.s.vel = heading(g) * 5.f;          // keep rolling like the pushing probe
        }
        assert(manuals >= 15);                   // the passes really entered the manual
        assert(g.s.mult == 1 && g.s.lineScore == 0 && g.s.totalScore == 0);
        assert(!logged(g, "MANUAL"));
    }
    // long manuals back to back: points each time, the multiplier rises once
    {
        Game g;
        placeOnFlat(g);
        g.s.vel = heading(g) * 5.f;
        Driver d(g);
        int prev = 0;
        for (int k = 0; k < 4; k++) {
            d.hold(0, -0.5f, 0.8f);
            assert(g.s.state == S_MANUAL);
            d.hold(0, 0, 0.2f);
            assert(g.s.state == S_GROUND);
            assert(g.s.lineScore > prev);
            prev = g.s.lineScore;
            g.s.vel = heading(g) * 5.f;
        }
        assert(g.s.mult == 2 && g.s.lineTricks == 1);
    }
    // review v2: from an open x9 line, chaining short manuals (pushing in between) pays
    // no more than holding one manual for the same time, whether the line already ends
    // in a manual (every pass is a repeat) or in a flip (the first pass scores in full)
    for (const char* last : {"MANUAL", "KICKFLIP"}) {
        auto openLine = [last](Game& g) {
            placeOnFlat(g);
            g.s.vel = heading(g) * 5.f;
            g.s.lineOpen = true;
            g.s.comboLog.push_back(last);
            g.s.lineTricks = 1;
            g.s.mult = 9;
            g.s.comboT = 3.f;
        };
        Game held;
        openLine(held);
        Driver dh(held);
        dh.hold(0, -0.5f, 4.0f);
        assert(held.s.state == S_MANUAL);
        dh.hold(0, 0, 0.14f);
        assert(held.s.state == S_GROUND);
        int heldScore = held.s.lineScore;
        Game chain;
        openLine(chain);
        Driver dc(chain);
        int passes = 0;
        for (float t = 0; t + 0.62f <= 4.0f + 1e-3f; t += 0.76f) {
            dc.in.push = false;
            dc.hold(0, -0.5f, 0.62f);
            passes += chain.s.state == S_MANUAL;
            dc.in.push = true;
            dc.hold(0, 0, 0.14f);
            assert(chain.s.state == S_GROUND);
        }
        int chainScore = chain.s.lineScore;
        assert(passes >= 5);
        assert(heldScore > 0 && chainScore > 0);
        assert(chainScore <= heldScore);
        assert(chain.s.mult == 9 && chain.s.lineTricks == held.s.lineTricks);
    }
    // slow motion compares the (already multiplied) line score, not line times mult
    {
        Game g;
        placeOnFlat(g);
        g.s.lineScore = 2000;
        g.s.mult = 9;
        Input pop, none;
        pop.jump = true;
        g.update(pop, DT);
        assert(g.s.state == S_AIR);
        for (int i = 0; i < 240 && g.s.state == S_AIR; i++) { g.update(none, DT); assert(g.timeScale == 1.f); }
    }
}

// Spot Builder (src/builder.cpp): dropped objects are real collision on the map.
// Main street lane: z 57..60 between the kerbs, open along x. Cross street: x 30..38.
static const float LANE_Z = 58.5f;

// the rectangle is flat street-level ground with no solid, field or grind edge
static void assertOpen(const Game& g, float x0, float z0, float x1, float z1) {
    for (float x = x0; x <= x1; x += 0.25f)
        for (float z = z0; z <= z1; z += 0.25f)
            assert(std::fabs(g.world.supportHeight(x, z, 20.f)) < 1e-3f);
    for (const GrindEdge& e : g.world.edges)
        for (int i = 0; i <= 100; i++) {
            Vec3 p = e.a + (e.b - e.a) * (i / 100.f);
            assert(!(p.x > x0 && p.x < x1 && p.z > z0 && p.z < z1));
        }
}

static DropObject drop(int type, float x, float z, int rot) {
    DropObject o;
    o.type = type; o.pos = {x, 0, z}; o.rot = rot;
    return o;
}

// rolls with no input from `from` along heading yaw at speed v
static void rollAt(Game& g, Vec3 from, float yaw, float v) {
    g.s.state = S_GROUND;
    g.s.pos = from;
    g.s.yaw = yaw;
    g.s.vel = {std::cos(yaw) * v, 0, std::sin(yaw) * v};
}

static void testSpotBuilder() {
    const float PI = 3.14159265f;
    Input none;
    // (1) + (4) a kicker in each of the 4 rotations launches the skater rolling into it
    struct KCase { float x, z; int rot; };
    const KCase kc[4] = {{0, LANE_Z, 0}, {34, 36, 1}, {0, LANE_Z, 2}, {34, 36, 3}};
    for (const KCase& c : kc) {
        Game g;
        g.resetSim(true);
        Vec3 f = dropFacing(c.rot);
        // run-up and landing zone on open ground
        float ax = c.x - f.x * 8, az = c.z - f.z * 8, bx = c.x + f.x * 12, bz = c.z + f.z * 12;
        assertOpen(g, std::min(ax, bx) - 1, std::min(az, bz) - 1, std::max(ax, bx) + 1, std::max(az, bz) + 1);
        assert(g.addDrop(drop(D_KICKER, c.x, c.z, c.rot)));
        rollAt(g, {c.x - f.x * 3, 0, c.z - f.z * 3}, c.rot * PI * 0.5f, 7.f);   // 2 m before it
        bool air = false, landed = false;
        for (int i = 0; i < 480 && !landed; i++) {
            g.update(none, DT);
            assert(g.s.state != S_BAIL);
            if (g.s.state == S_AIR && g.s.pos.y > 0.3f) air = true;
            if (air && g.s.state == S_GROUND) landed = true;
        }
        assert(air && landed);
        float along = (g.s.pos.x - c.x) * f.x + (g.s.pos.z - c.z) * f.z;
        assert(along > dropDef(D_KICKER).hu + 0.5f);             // landed past the kicker
        assert(g.s.vel.x * f.x + g.s.vel.z * f.z > 2.f);        // still rolling forward
    }
    // (2) a dropped flat rail: ollie onto it, the grind runs on the new edge
    {
        Game g;
        g.resetSim(true);
        assertOpen(g, -10, LANE_Z - 1, 6, LANE_Z + 1);
        const size_t base = g.world.edges.size();
        assert(g.addDrop(drop(D_RAIL, 0, LANE_Z, 0)));
        assert(g.world.edges.size() == base + 1 && g.world.edges.back().rail);
        rollAt(g, {-9, 0, LANE_Z}, 0, 6.f);
        Driver d(g);
        while (g.s.pos.x < -5.6f) d.step(0, 0);
        ollieGesture(d);
        bool grind = false;
        for (int i = 0; i < 240 && !grind; i++) {
            d.step(0, 0);
            assert(g.s.state != S_BAIL);
            if (g.s.state == S_GRIND) {
                grind = true;
                assert(g.s.grindEdge >= (int)g.world.baseEdges);
            }
        }
        assert(grind);
    }
    // (3) a dropped quarter pipe: the skater climbs the transition and comes back down
    {
        Game g;
        g.resetSim(true);
        assertOpen(g, -10, LANE_Z - 2, 3, LANE_Z + 2);
        assert(g.addDrop(drop(D_QUARTER, 0, LANE_Z, 0)));
        rollAt(g, {-3.5f, 0, LANE_Z}, 0, 7.f);                 // 2 m before the foot
        float top = 0;
        bool back = false;
        for (int i = 0; i < 600 && !back; i++) {
            g.update(none, DT);
            assert(g.s.state != S_BAIL);
            top = std::max(top, g.s.pos.y);
            if (g.s.state == S_GROUND && g.s.vel.x < -2.f) back = true;
        }
        assert(top > 1.0f && back);
        assert(g.s.pos.x < 0.4f);                                // never over the deck
    }
    // (3b) a bank facing +z on the cross street: ride up the slope onto the deck
    {
        Game g;
        g.resetSim(true);
        assertOpen(g, 32, 28, 36, 44);
        assert(g.addDrop(drop(D_BANK, 34, 36, 1)));
        rollAt(g, {34, 0, 31.f}, PI * 0.5f, 6.f);                // 3.25 m before the foot
        bool deck = false;
        for (int i = 0; i < 480 && !deck; i++) {
            g.update(none, DT);
            assert(g.s.state != S_BAIL);
            float u = g.s.pos.z - 36;                            // along the facing
            if (g.s.state == S_GROUND && u > 0.75f && u < 1.75f && near(g.s.pos.y, 0.9f, 0.02f)) deck = true;
        }
        assert(deck);
    }
    // (3c) a low ledge (facing -z) and a box rail (facing +z): ollie onto the side edge of
    // the ledge and onto the bar, both grind on the new edges along the object
    for (int type : {D_LEDGE, D_BOXRAIL}) {
        Game g;
        g.resetSim(true);
        assertOpen(g, 32, 28, 36, 44);
        const int rot = type == D_LEDGE ? 3 : 1;
        const size_t base = g.world.edges.size();
        assert(g.addDrop(drop(type, 34, 36, rot)));
        Vec3 f = dropFacing(rot);
        float lineX = type == D_LEDGE ? 34 - dropDef(D_LEDGE).hv : 34;   // ledge: west edge
        float yaw = rot * PI * 0.5f;
        rollAt(g, {lineX, 0, 36 - f.z * 6.f}, yaw, 6.f);
        Driver d(g);
        while ((g.s.pos.z - 36) * f.z < -5.1f) d.step(0, 0);
        ollieGesture(d);
        bool grind = false;
        for (int i = 0; i < 240 && !grind; i++) {
            d.step(0, 0);
            assert(g.s.state != S_BAIL);
            if (g.s.state == S_GRIND) {
                grind = true;
                assert(g.s.grindEdge >= (int)base);
                const GrindEdge& e = g.world.edges[g.s.grindEdge];
                assert(std::fabs(e.a.x - e.b.x) < 1e-4f && near(e.a.x, lineX));   // along z
                assert(e.rail == (type == D_BOXRAIL));
                assert(near(g.s.pos.y, dropDef(type).h, 0.05f));
            }
        }
        assert(grind);
    }
    // (5) undo and clear restore the baseline collision exactly
    {
        Game g;
        g.resetSim(true);
        const size_t nf = g_fields.size(), ns = g.world.solids.size(), ne = g.world.edges.size();
        assert(nf == g.world.baseFields && ns == g.world.baseSolids && ne == g.world.baseEdges);
        const GrindEdge lastEdge = g.world.edges.back();
        const SolidBox lastSolid = g.world.solids.back();
        for (int t = 0; t < D_COUNT; t++) assert(g.addDrop(drop(t, -90 + t * 9.f, LANE_Z, t & 3)));
        assert(g.drops.size() == D_COUNT);
        assert(g_fields.size() > nf && g.world.solids.size() > ns && g.world.edges.size() > ne);
        size_t f5 = 0, s5 = 0, e5 = 0;
        {   // collision of the first five objects alone
            Game h;
            h.resetSim(true);
            for (int t = 0; t < D_COUNT - 1; t++) assert(h.addDrop(drop(t, -90 + t * 9.f, LANE_Z, t & 3)));
            f5 = g_fields.size(); s5 = h.world.solids.size(); e5 = h.world.edges.size();
            g.rebuildDrops();                                    // g_fields is shared: rebuild g's
        }
        assert(g.undoDrop());
        assert(g_fields.size() == f5 && g.world.solids.size() == s5 && g.world.edges.size() == e5);
        // clear needs two presses in a row: the first only arms, any other action disarms
        assert(!g.requestClear() && g.clearArmed && g.drops.size() == D_COUNT - 1);
        g.rotateDrop();
        assert(!g.clearArmed);
        assert(!g.requestClear() && g.drops.size() == D_COUNT - 1);
        assert(g.requestClear());
        assert(g.drops.empty() && !g.clearArmed);
        assert(g_fields.size() == nf && g.world.solids.size() == ns && g.world.edges.size() == ne);
        const GrindEdge& le = g.world.edges.back();
        assert(le.a.x == lastEdge.a.x && le.b.z == lastEdge.b.z && le.rail == lastEdge.rail);
        assert(g.world.solids.back().mx.y == lastSolid.mx.y && g.world.solids.back().mn.x == lastSolid.mn.x);
        assert(!g.undoDrop());
    }
    // (6) invalid placements are rejected, the cap is enforced
    {
        Game g;
        g.resetSim(true);
        auto why = [&](const DropObject& o) { return dropProblem(g.world, g.drops, o, g.s.pos); };
        auto is = [](const char* a, const char* b) { return a && std::strcmp(a, b) == 0; };
        assert(is(why(drop(D_KICKER, 0, -64, 0)), "BLOCKED"));                // building row
        assert(is(why(drop(D_KICKER, 90, -43, 0)), "NOT FLAT"));              // hill road
        assert(is(why(drop(D_LEDGE, -2, 14, 0)), "BLOCKED"));                 // plaza funbox
        assert(is(why(drop(D_RAIL, World::BOWL_X, World::BOWL_Z, 0)), "NOT FLAT"));
        assert(is(why(drop(D_KICKER, World::WX1 - 1, 0, 0)), "OUT OF BOUNDS"));
        for (const Vec3& c : g.world.pigeonSpots) {                          // pigeon homes
            assert(is(why(drop(D_KICKER, c.x, c.z, 0)), "PIGEON SPOT"));
            assert(is(why(drop(D_RAIL, c.x + 1.5f, c.z, 1)), "PIGEON SPOT"));
        }
        {   // a pedestrian standing on the footprint (they stand still while building)
            DropObject k = drop(D_KICKER, -50, 49, 0);
            g.ambient.peds.clear();
            assert(!g.placeProblem(k));
            Pedestrian& p = g.ambient.place(g.world, 0, 36.f, 1.f);         // path 0 starts at x -86
            assert(near(p.pos.x, -50.f) && near(p.pos.z, 49.2f));
            assert(is(g.placeProblem(k), "SOMEONE IN THE WAY") && !g.addDrop(k));
            assert(is(g.buildMsg, "SOMEONE IN THE WAY") && g.drops.empty());
            p.pos.x = -46.f;                                                  // walked on
            assert(!g.placeProblem(k));
            g.ambient.peds.clear();
        }
        g.s.pos = {0, 0, LANE_Z};
        assert(is(why(drop(D_KICKER, 0, LANE_Z, 0)), "TOO CLOSE"));
        g.s.pos = {-20, 0, LANE_Z};
        assert(g.addDrop(drop(D_KICKER, 0, LANE_Z, 0)));
        size_t nf = g_fields.size();
        assert(!g.addDrop(drop(D_KICKER, 2, LANE_Z, 1)));                     // overlaps the first
        assert(is(g.buildMsg, "OVERLAPS OBJECT"));
        assert(!g.addDrop(drop(D_BANK, 3, LANE_Z, 0)));                       // within the clearance
        assert(g.drops.size() == 1 && g_fields.size() == nf);
        assert(!why(drop(D_BANK, 3.5f, LANE_Z, 0)));                          // just clear of it
        g.clearDrops();
        g.s.pos = {-10, 0, 4};                                                // away from the lane
        for (int i = 0; i < MAX_DROPS; i++) assert(g.addDrop(drop(D_RAIL, -90 + i * 8.f, LANE_Z, 0)));
        DropObject extra = drop(D_RAIL, 6, LANE_Z, 0);
        assert(is(why(extra), "LIMIT REACHED") && !g.addDrop(extra));
        assert(g.undoDrop());
        assert(g.addDrop(extra) && (int)g.drops.size() == MAX_DROPS);
    }
    // builder mode: only on the ground, the skater stands still, preview in front of him
    {
        Game g;
        placeOnFlat(g);
        g.s.vel = {4, 0, 0};
        g.s.state = S_AIR;
        assert(!g.enterBuilder() && !g.building);
        g.s.state = S_GROUND;
        assert(g.enterBuilder() && g.building);
        assert(g.s.vel.len() == 0.f);
        Vec3 p = g.s.pos;
        Input push;
        push.push = true;
        for (int i = 0; i < 120; i++) g.update(push, DT);
        assert((g.s.pos - p).len() == 0.f && g.s.state == S_GROUND);
        g.s.yaw = 0;
        g.s.pos = {-10.2f, 0, 4.1f};
        DropObject c = g.buildCandidate();
        assert(c.rot == 0 && c.type == D_KICKER && c.pos.x == -6.f && c.pos.z == 4.f);
        g.s.yaw = PI * 0.5f;
        c = g.buildCandidate();
        assert(c.rot == 1 && std::fabs(c.pos.x + 10.f) < 1e-4f && c.pos.z == 8.f);
        g.rotateDrop();
        g.cycleDropType(-1);
        c = g.buildCandidate();
        assert(c.rot == 2 && c.type == D_COUNT - 1);
        g.aimBuilder(0, 1.f, 10.f);                              // distance clamps
        assert(g.buildDist == Game::BUILD_DIST_MAX);
        g.exitBuilder();
        for (int i = 0; i < 120; i++) g.update(push, DT);
        assert((g.s.pos - p).len() > 0.5f);                      // rides again
    }
}

// REPLAY EDITOR recording (src/replay.cpp): the replay matches the live run, the ring
// keeps 30 s, angles blend the short way, slow motion gets more frames per sim second,
// and playing a replay leaves the live simulation untouched
static void testReplay() {
    const float PI = 3.14159265f;
    // (1) ollie + kickflip for 5 s: frames and samples match the live values
    {
        Game g;
        placeOnFlat(g);
        Driver d(g);
        struct Snap { float t; Vec3 pos; int flip; float roll; int state; };
        std::vector<Snap> live;
        auto snap = [&] { live.push_back({g.replay.clock, g.s.pos, g.s.flip, g.s.boardRoll, g.s.state}); };
        auto hold = [&](float x, float y, float t) {
            for (int i = 0, n = (int)std::lround(t / DT); i < n; i++) { d.step(x, y); snap(); }
        };
        auto move = [&](float x0, float y0, float x1, float y1, float t) {
            int n = std::max(1, (int)std::lround(t / DT));
            for (int i = 1; i <= n; i++) {
                float k = i / (float)n;
                d.step(x0 + (x1 - x0) * k, y0 + (y1 - y0) * k);
                snap();
            }
        };
        d.in.push = true;
        hold(0, 0, 0.6f);
        d.in.push = false;
        move(0, 0, 0, -1, 0.04f);              // ollie
        hold(0, -1, 0.3f);
        move(0, -1, 0, 1, 0.05f);
        move(0, 1, 0, 0, 0.03f);
        assert(g.s.state == S_AIR);
        hold(0, 0, 0.08f);
        move(0, 0, -1, 0, 0.03f);              // late kickflip
        move(-1, 0, 0, 0, 0.03f);
        assert(g.s.flip == F_KICK);
        hold(0, 0, 5.f - live.size() * DT);
        assert(g.s.state == S_GROUND);
        const ReplayBuffer& r = g.replay;
        assert(near(r.clock, 5.f, 0.01f));
        assert(r.size() >= 295 && r.size() <= 302);            // 60 Hz on real time
        // every frame equals the live state at its time
        int exact = 0, flipFrames = 0;
        for (int j = 0; j < r.size(); j++) {
            const ReplayFrame& f = r.at(j);
            for (const Snap& sn : live) {
                if (std::fabs(sn.t - f.t) > 1e-6f) continue;
                assert((f.pos - sn.pos).len() < 1e-5f);
                assert(f.flip == sn.flip && f.state == sn.state && near(f.boardRoll, sn.roll, 1e-5f));
                ReplayFrame smp;
                assert(r.sample(sn.t, smp));
                assert((smp.pos - sn.pos).len() < 1e-4f && smp.flip == sn.flip);
                exact++;
                if (sn.flip == F_KICK) flipFrames++;
            }
        }
        assert(exact >= 290 && flipFrames >= 8);
        // samples between frames stay within the interpolation tolerance
        int mids = 0;
        for (size_t i = 1; i < live.size(); i += 3) {
            const Snap& sn = live[i];
            if (sn.t > r.endTime()) break;
            Skater out;
            assert(r.sample(sn.t, out));
            assert((out.pos - sn.pos).len() < 0.05f);
            assert(std::fabs(wrapAngle(out.boardRoll - sn.roll)) < 0.35f);
            mids++;
        }
        assert(mids > 150);
        // the replayed skater mid flip shows the flip
        float tFlip = -1;
        for (const Snap& sn : live) if (sn.flip == F_KICK && std::fabs(sn.roll) > 1.f) { tFlip = sn.t; break; }
        assert(tFlip > 0);
        // playing the replay leaves the live skater untouched
        Skater before = g.s;
        float ts = g.timeScale, clock = r.clock;
        int frames = r.size();
        assert(g.enterReplay());
        assert(g.replaying && !g.replayPaused && near(g.replaySpeed(), 1.f));
        assert((g.replaySkater.pos - r.at(0).pos).len() < 1e-5f);
        g.replaySeek(tFlip);
        assert(g.viewSkater().flip == F_KICK && std::fabs(g.replaySkater.boardRoll) > 0.5f);
        assert(&g.viewSkater() == &g.replaySkater);
        Input push;
        push.push = true; push.jump = true;
        for (int i = 0; i < 120; i++) g.update(push, DT);      // the simulation stands still
        assert(r.size() == frames && r.clock == clock);
        g.replaySpeedStep(-1);
        assert(near(g.replaySpeed(), 0.5f));
        float t0 = g.replayT;
        g.replayAdvance(0.5f);
        assert(near(g.replayT, t0 + 0.25f, 1e-4f));
        g.replayScrub(-1.f, 0.25f);                            // back 1 s, pauses
        assert(g.replayPaused && near(g.replayT, std::max(r.startTime(), t0 - 0.75f), 1e-3f));
        g.replayTogglePlay();
        for (int i = 0; i < 2000; i++) g.replayAdvance(DT);   // runs to the end and stops
        assert(g.replayPaused && near(g.replayT, r.endTime(), 1e-5f));
        g.replayTogglePlay();                                  // at the end: from the start
        assert(!g.replayPaused && near(g.replayT, r.startTime(), 1e-5f));
        g.exitReplay();
        assert(!g.replaying && &g.viewSkater() == &g.s);
        assert(g.s.pos.x == before.pos.x && g.s.pos.y == before.pos.y && g.s.pos.z == before.pos.z);
        assert(g.s.vel.x == before.vel.x && g.s.yaw == before.yaw && g.s.state == before.state);
        assert(g.s.wheelSpin == before.wheelSpin && g.s.totalScore == before.totalScore);
        assert(g.timeScale == ts);
        g.update(push, DT);                                    // and resumes recording
        assert(r.clock > clock);
    }
    // (2) the ring keeps the last 30 s
    {
        Game g;
        placeOnFlat(g);
        Input none;
        for (int i = 0; i < 40 * 120; i++) g.update(none, DT);
        const ReplayBuffer& r = g.replay;
        assert(r.size() == ReplayBuffer::CAP);
        assert(r.duration() <= ReplayBuffer::LENGTH + 1e-3f && r.duration() > ReplayBuffer::LENGTH - 0.05f);
        assert(near(r.startTime(), 10.f, 0.05f));
        assert(near(r.endTime(), 40.f, 0.02f));
        for (int j = 1; j < r.size(); j++) assert(r.at(j).t > r.at(j - 1).t);
        g.resetSim(true);
        assert(g.replay.size() == 0 && !g.enterReplay());      // nothing to replay
    }
    // (3) angles blend the short way across +-pi; a teleport is not smeared
    {
        assert(std::fabs(std::fabs(lerpAngle(3.0f, -3.0f, 0.5f)) - PI) < 1e-3f);
        assert(near(lerpAngle(-3.0f, 3.0f, 0.25f), -3.0f - (2 * PI - 6.f) * 0.25f, 1e-3f));
        ReplayBuffer r;
        Skater a, b;
        a.yaw = 3.0f; b.yaw = -3.0f;
        a.boardRoll = 6.2f; b.boardRoll = 0.f;                 // flip end snaps to 0
        a.pos = {0, 0, 0}; b.pos = {1, 0, 0};
        a.flip = F_KICK; b.flip = F_NONE;
        r.record(a, 0.f);
        r.record(b, 1.f);
        ReplayFrame f;
        assert(r.sample(0.5f, f));
        assert(std::fabs(std::fabs(wrapAngle(f.yaw)) - PI) < 0.01f);
        assert(std::fabs(wrapAngle(f.boardRoll)) < 0.1f);
        assert(near(f.pos.x, 0.5f));
        assert(r.sample(0.4f, f) && f.flip == F_KICK);         // discrete: the nearer frame
        assert(r.sample(0.6f, f) && f.flip == F_NONE);
        assert(r.sample(-1.f, f) && near(f.pos.x, 0.f));       // clamped to the clip
        Skater c = b;
        c.pos = {30, 0, 0};
        r.record(c, 2.f);
        assert(r.sample(1.4f, f) && near(f.pos.x, 1.f));       // teleport: nearer frame
    }
    // (3b) a Spot Builder session (stop and turn in place) is a cut: one frame marked,
    // no heading or speed blend across it, the clip goes on afterwards
    {
        Game g;
        placeOnFlat(g);
        Input push, none;
        push.push = true;
        for (int i = 0; i < 120; i++) g.update(push, DT);
        assert(g.s.speed > 2.f);
        float yaw0 = g.s.yaw;
        assert(g.enterBuilder());
        g.aimBuilder(1.f, 0.f, 0.8f);                          // turn about 80 degrees
        g.exitBuilder();
        for (int i = 0; i < 60; i++) g.update(none, DT);
        const ReplayBuffer& r = g.replay;
        int cut = -1, cuts = 0;
        for (int j = 0; j < r.size(); j++) if (r.at(j).cut) { cut = j; cuts++; }
        assert(cuts == 1 && cut > 0 && cut < r.size() - 1);
        const ReplayFrame& a = r.at(cut - 1);
        const ReplayFrame& b = r.at(cut);
        assert(std::fabs(wrapAngle(a.yaw - yaw0)) < 0.05f && std::fabs(wrapAngle(b.yaw - a.yaw)) > 1.f);
        assert((b.pos - a.pos).len() < ReplayBuffer::CUT_DIST);   // not a teleport
        ReplayFrame f;
        for (float k : {0.25f, 0.45f, 0.55f, 0.75f}) {
            assert(r.sample(lerpf(a.t, b.t, k), f));
            const ReplayFrame& n = k < 0.5f ? a : b;
            assert(f.yaw == n.yaw && f.vel.x == n.vel.x && f.pos.x == n.pos.x);
        }
        g.resetSim(true);
        assert(!g.replay.cutNext);
    }
    // (4) slow motion: frames stay 1/60 s apart in real time, so there are more of them
    // per simulated second and the replay plays the slow motion slow
    {
        Game g;
        placeOnFlat(g);
        g.s.lineScore = 6000;
        Input pop, none;
        pop.jump = true;
        g.update(pop, DT);
        for (int i = 0; i < 720; i++) g.update(none, DT * g.timeScale);
        const ReplayBuffer& r = g.replay;
        int slow = 0;
        for (int j = 1; j < r.size(); j++) {
            const ReplayFrame& a = r.at(j - 1);
            const ReplayFrame& b = r.at(j);
            assert(near(b.t - a.t, 1.f / 60.f, 1e-4f));
            if (a.timeScale < 0.7f) {
                assert(b.simT - a.simT < 0.7f / 60.f);
                slow++;
            } else if (a.timeScale == 1.f) {
                assert(near(b.simT - a.simT, 1.f / 60.f, 1e-4f));
            }
        }
        assert(slow > 20);
        assert(r.clock > r.simClock + 0.2f);
    }
}

// horizontal distance from p to the polyline of a walk path
static float distToPath(const WalkPath& w, const Vec3& p) {
    float best = 1e9f;
    size_t n = w.pts.size(), segs = w.closed ? n : n - 1;
    for (size_t i = 0; i < segs; i++) {
        Vec3 a = w.pts[i], b = w.pts[(i + 1) % n];
        Vec3 ab(b.x - a.x, 0, b.z - a.z);
        float t = clampf(((p.x - a.x) * ab.x + (p.z - a.z) * ab.z) / std::max(ab.dot(ab), 1e-6f), 0.f, 1.f);
        best = std::min(best, std::hypot(a.x + ab.x * t - p.x, a.z + ab.z * t - p.z));
    }
    return best;
}

// empty city except for the pedestrians and birds the test places itself
static void emptyAmbient(Game& g) {
    g.resetSim(true);
    g.ambient.peds.clear();
    g.ambient.birds.clear();
}

static bool hasEvent(const Game& g, GameEventType t) {
    for (const GameEvent& e : g.events) if (e.type == t) return true;
    return false;
}

static void testAmbient() {
    Input none;
    // (1) walk paths and pigeon spots: flat street level ground, clear of solids and rails
    {
        Game g;
        g.resetSim(true);
        const World& w = g.world;
        assert(w.walkPaths.size() >= 5 && w.pigeonSpots.size() >= 3);
        for (const WalkPath& p : w.walkPaths) {
            float L = pathLength(p);
            assert(L > 20.f);
            for (float d = 0; d <= L; d += 0.25f) {
                Vec3 q = pathPoint(p, d);
                assert(near(q.y, 0.f));
                assert(near(w.supportHeight(q.x, q.z, 0.3f), 0.f));
                assert(!w.insideSolid(q + Vec3(0, 0.5f, 0), Ambient::PED_R));
                if (!walkable(w, q.x, q.z, 0.f, Ambient::PED_R)) {
                    std::printf("FAIL walk path blocked at %.2f %.2f\n", q.x, q.z);
                    assert(false);
                }
            }
        }
        for (const Pigeon& b : g.ambient.birds) assert(walkable(w, b.home.x, b.home.z, 0.f, 0.1f));
        // 20 to 30 people with walking speeds 1.1 to 1.6 m/s, 3 to 4 groups of 6 to 10 birds
        assert(g.ambient.peds.size() >= 20 && g.ambient.peds.size() <= 30);
        for (const Pedestrian& p : g.ambient.peds) assert(p.speed >= 1.1f && p.speed <= 1.6f);
        for (const Vec3& c : w.pigeonSpots) {
            int n = 0;
            for (const Pigeon& b : g.ambient.birds) if ((b.home - c).len() < 1.5f) n++;
            assert(n >= 6 && n <= 10);
        }
        // determinism: same seed, same people and birds, also after a while
        Game h;
        h.resetSim(true);
        assert(h.ambient.peds.size() == g.ambient.peds.size());
        for (int i = 0; i < 600; i++) { g.update(none, DT); h.update(none, DT); }
        for (size_t i = 0; i < g.ambient.peds.size(); i++) {
            assert(g.ambient.peds[i].pos.x == h.ambient.peds[i].pos.x);
            assert(g.ambient.peds[i].pos.z == h.ambient.peds[i].pos.z);
            assert(g.ambient.peds[i].look == h.ambient.peds[i].look);
        }
        for (size_t i = 0; i < g.ambient.birds.size(); i++) assert(g.ambient.birds[i].pos.x == h.ambient.birds[i].pos.x);
    }
    // (2) 60 s of walking: everybody moves and stays on the path
    {
        Game g;
        g.resetSim(true);
        std::vector<float> walked(g.ambient.peds.size(), 0.f);
        for (int i = 0; i < 60 * 120; i++) {
            std::vector<Vec3> before;
            for (const Pedestrian& p : g.ambient.peds) before.push_back(p.pos);
            g.update(none, DT);
            for (size_t k = 0; k < g.ambient.peds.size(); k++) {
                const Pedestrian& p = g.ambient.peds[k];
                walked[k] += (p.pos - before[k]).len();
                assert(near(p.pos.y, 0.f));
                assert(distToPath(g.world.walkPaths[p.pathIdx], p.pos) < 0.01f + std::fabs(p.dodge));
            }
        }
        for (size_t k = 0; k < walked.size(); k++)
            assert(walked[k] > 0.9f * g.ambient.peds[k].speed * 60.f);
        // the open paths are walked back and forth, never past their ends
        for (const Pedestrian& p : g.ambient.peds) {
            const WalkPath& w = g.world.walkPaths[p.pathIdx];
            assert(p.param >= 0.f && p.param <= pathLength(w) + 1e-3f);
        }
    }
    // (3) a skater coming at 5 m/s head on: the pedestrian steps aside, no bail
    {
        Game g;
        emptyAmbient(g);
        const int lane = 3;                               // boardwalk along the sea wall
        assert(near(g.world.walkPaths[lane].pts[0].z, 73.2f));
        Pedestrian& p = g.ambient.place(g.world, lane, 20.f + 96.f, -1.f);
        assert(near(p.pos.x, 20.f) && near(p.pos.z, 73.2f));
        rollAt(g, {15, 0, 73.2f}, 0.f, 5.f);
        float maxDodge = 0, minDist = 1e9f;
        for (int i = 0; i < 480; i++) {
            g.update(none, DT);
            const Pedestrian& q = g.ambient.peds[0];
            maxDodge = std::max(maxDodge, std::fabs(q.dodge));
            minDist = std::min(minDist, std::hypot(g.s.pos.x - q.pos.x, g.s.pos.z - q.pos.z));
            assert(g.s.state != S_BAIL);
        }
        assert(maxDodge > 0.8f);
        assert(minDist > Ambient::PED_R + Game::SKATER_R);
        assert(g.s.pos.x > g.ambient.peds[0].pos.x + 2.f);  // rolled past
        // once the skater is gone the pedestrian walks back onto the path
        for (int i = 0; i < 240; i++) g.update(none, DT);
        assert(std::fabs(g.ambient.peds[0].dodge) < 0.01f);
    }
    // (4) a fast hit bails with WATCH OUT and slam points, the pedestrian goes down
    {
        Game g;
        emptyAmbient(g);
        Pedestrian& p = g.ambient.place(g.world, 3, 20.f + 96.f, -1.f);
        p.canDodge = false;
        p.speed = 0;
        rollAt(g, {17, 0, 73.2f}, 0.f, 6.f);
        bool bailed = false;
        for (int i = 0; i < 240 && !bailed; i++) {
            g.update(none, DT);
            bailed = g.s.state == S_BAIL;
        }
        assert(bailed && g.s.bailText == "WATCH OUT");
        assert(g.s.slamScore >= 50 + Game::PED_SLAM_BONUS);
        assert(!g.s.slamParts.empty() && g.s.slamParts[0] == "BYSTANDER");
        assert(hasEvent(g, EV_BAIL));
        assert(g.ambient.peds[0].state == PED_FALL);
        for (int i = 0; i < (int)((Ambient::FALL_TIME + 0.2f) * 120); i++) g.update(none, DT);
        assert(g.ambient.peds[0].state == PED_WALK);                    // back on his feet
        // a slow bump does not bail: the skater bounces off and stops
        Game h;
        emptyAmbient(h);
        Pedestrian& q = h.ambient.place(h.world, 3, 20.f + 96.f, -1.f);
        q.canDodge = false;
        q.speed = 0;
        rollAt(h, {17, 0, 73.2f}, 0.f, 2.f);
        bool touched = false;
        for (int i = 0; i < 360; i++) {
            h.update(none, DT);
            float d = std::hypot(h.s.pos.x - h.ambient.peds[0].pos.x, h.s.pos.z - h.ambient.peds[0].pos.z);
            assert(d > Ambient::PED_R + Game::SKATER_R - 0.01f);
            if (d < Ambient::PED_R + Game::SKATER_R + 0.02f) touched = true;
            assert(h.s.state == S_GROUND);
        }
        assert(touched && h.s.speed < 0.3f);
        assert(h.ambient.peds[0].state == PED_WALK);
        // in the air below head height it bails at any speed
        Game a;
        emptyAmbient(a);
        Pedestrian& r = a.ambient.place(a.world, 3, 20.f + 96.f, -1.f);
        r.canDodge = false;
        r.speed = 0;
        rollAt(a, {19.f, 1.0f, 73.2f}, 0.f, 2.f);
        a.s.state = S_AIR;
        a.s.fallStart = 1.0f;
        for (int i = 0; i < 60 && a.s.state != S_BAIL; i++) a.update(none, DT);
        assert(a.s.state == S_BAIL && a.s.bailText == "WATCH OUT");
        // switched off: nobody to hit
        Game off;
        emptyAmbient(off);
        off.ambientEnabled = false;
        Pedestrian& o = off.ambient.place(off.world, 3, 20.f + 96.f, -1.f);
        o.canDodge = false;
        o.speed = 0;
        rollAt(off, {17, 0, 73.2f}, 0.f, 6.f);
        for (int i = 0; i < 240; i++) { off.update(none, DT); assert(off.s.state != S_BAIL); }
    }
    // (5) pigeons take off when the skater rolls through the group and come back later
    {
        Game g;
        g.resetSim(true);
        g.ambient.peds.clear();
        const Vec3 c = g.world.pigeonSpots[0];
        std::vector<int> group, others;
        for (int i = 0; i < (int)g.ambient.birds.size(); i++)
            ((g.ambient.birds[i].home - c).len() < 1.5f ? group : others).push_back(i);
        assert(group.size() >= 6);
        rollAt(g, {c.x - 7, 0, c.z}, 0.f, 4.f);
        bool event = false;
        for (int i = 0; i < 300; i++) { g.update(none, DT); event = event || hasEvent(g, EV_PIGEONS); g.events.clear(); }
        assert(event);
        float maxY = 0;
        for (int i : group) {
            assert(g.ambient.birds[i].state == PG_FLY);
            maxY = std::max(maxY, g.ambient.birds[i].pos.y);
        }
        assert(maxY > 2.f);
        for (int i : others) assert(g.ambient.birds[i].state == PG_SIT);
        // the skater leaves; after 8 to 12 s away and the flight home they sit again
        rollAt(g, {-10, 0, 4}, 0.f, 0.f);
        for (int i = 0; i < 30 * 120; i++) g.update(none, DT);
        for (int i : group) {
            const Pigeon& b = g.ambient.birds[i];
            assert(b.state == PG_SIT && (b.pos - b.home).len() < 1e-3f);
        }
        // a slow roll by does not scare them
        rollAt(g, {c.x - 7, 0, c.z}, 0.f, 1.5f);
        for (int i = 0; i < 600; i++) g.update(none, DT);
        for (int i : group) assert(g.ambient.birds[i].state == PG_SIT);
    }
    // (6) a big landed line makes the people nearby stop and cheer
    {
        Game g;
        emptyAmbient(g);
        g.ambient.place(g.world, 0, -50.f + 86.f, 1.f);                    // north sidewalk
        g.ambient.place(g.world, 0, 0.f + 86.f, 1.f);                      // 50 m away
        assert(near(g.ambient.peds[0].pos.x, -50.f) && near(g.ambient.peds[1].pos.x, 0.f));
        rollAt(g, {-48, 0, 57}, 0.f, 0.f);
        g.s.lineScore = 600;
        Driver d(g);
        d.in.jump = true;
        d.step(0, 0);
        d.in.jump = false;
        assert(g.s.state == S_AIR);
        assert(d.untilGround(3.f));
        assert(g.ambient.peds[0].cheerT > 1.f);
        assert(g.ambient.peds[1].cheerT == 0.f);
        assert(hasEvent(g, EV_CHEER));
        float param = g.ambient.peds[0].param;
        for (int i = 0; i < 60; i++) g.update(none, DT);
        assert(g.ambient.peds[0].param == param);                        // stands and cheers
        for (int i = 0; i < 240; i++) g.update(none, DT);
        assert(g.ambient.peds[0].cheerT == 0.f && g.ambient.peds[0].param != param);
        // a plain landing without a line: nothing
        g.events.clear();
        g.s.lineScore = 0;
        d.in.jump = true;
        d.step(0, 0);
        d.in.jump = false;
        assert(d.untilGround(3.f));
        assert(g.ambient.peds[0].cheerT == 0.f && !hasEvent(g, EV_CHEER));
    }
    // (7) a Spot Builder ledge across a plaza loop: the people there turn round at it,
    // never walk into it and keep walking
    {
        Game g;
        g.resetSim(true);
        const int loop = 4;
        assert(g.world.walkPaths[loop].closed && near(g.world.walkPaths[loop].pts[0].z, -4.f));
        g.s.pos = {-26, 0, -1};
        DropObject o;
        o.type = D_LEDGE;
        o.pos = {-26, 0, -4};
        o.rot = 1;
        assert(g.addDrop(o));
        float x0, z0, x1, z1;
        dropBounds(o, 0.f, x0, z0, x1, z1);
        std::vector<float> walked(g.ambient.peds.size(), 0.f);
        g.s.pos = {-10, 0, 4};
        for (int i = 0; i < 60 * 120; i++) {
            std::vector<Vec3> before;
            for (const Pedestrian& p : g.ambient.peds) before.push_back(p.pos);
            g.update(none, DT);
            for (size_t k = 0; k < g.ambient.peds.size(); k++) {
                const Pedestrian& p = g.ambient.peds[k];
                walked[k] += (p.pos - before[k]).len();
                bool inside = p.pos.x > x0 - 0.2f && p.pos.x < x1 + 0.2f && p.pos.z > z0 - 0.2f && p.pos.z < z1 + 0.2f;
                assert(!inside);
            }
        }
        int onLoop = 0;
        for (size_t k = 0; k < walked.size(); k++) {
            if (g.ambient.peds[k].pathIdx == loop) onLoop++;
            assert(walked[k] > 20.f);
        }
        assert(onLoop >= 2);
    }
}

int main() {
    testGestures();
    testGame();
    testTricks();
    testStickInterplay();
    testKickerWall();
    testTransitions();
    testCoasting();
    testSpotBuilder();
    testReplay();
    testAmbient();
    std::printf("all game tests passed\n");
    return 0;
}
