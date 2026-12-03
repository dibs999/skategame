// CPU-only tests for the Stick-Flick gesture recognizer (src/flick.cpp) and the
// GL-free skater simulation (src/game_sim.cpp). Stick samples are fed at 120 Hz,
// the same rate as the physics substeps in main.cpp.
#undef NDEBUG
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
#include "flick.h"
#include "game.h"

static const float DT = 1.f / 120.f;
static const float DEG = 3.14159265f / 180.f;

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

int main() {
    testGestures();
    testGame();
    std::printf("all game tests passed\n");
    return 0;
}
