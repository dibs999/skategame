// CPU-only tests for the Spot Challenges (src/challenge.cpp), the Game event queue and
// challenge hooks (src/game_sim.cpp), the procedural synthesizer (src/audio.cpp) and the
// glyph coverage of the HUD vector font (src/vfont.h).
#undef NDEBUG
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>
#include "audio.h"
#include "challenge.h"
#include "game.h"
#include "vfont.h"
#include <cctype>

static const float DT = 1.f / 120.f;

static int findType(const ChallengeSet& cs, ChallengeType t) {
    for (int i = 0; i < (int)cs.list.size(); i++)
        if (cs.list[i].type == t) return i;
    assert(false && "challenge type missing");
    return -1;
}

static bool hasEvent(const Game& g, GameEventType t) {
    for (auto& e : g.events) if (e.type == t) return true;
    return false;
}

static void testChallengeTable() {
    World w;
    w.buildCollision();
    assert(w.spots.size() == 17);
    ChallengeSet cs;
    cs.build(w.spots);
    std::set<std::string> names;
    for (int sp = 0; sp < (int)w.spots.size(); sp++) {
        int total = 0;
        assert(cs.spotDone(sp, &total) == 0);
        if (total < 2) std::printf("FAIL spot %s has %d challenges\n", w.spots[sp].name, total);
        assert(total >= 2 && total <= 3);
    }
    const char* banned[] = {"OWN THE SPOT", "HALL OF MEAT", "FLICK-IT", "SAN VANELONA",
                            "PORT CARVERTON", "SKATE.PARK", "COASTER", "THRASHER"};
    for (auto& c : cs.list) {
        assert(c.name && c.name[0]);
        assert(names.insert(c.name).second);            // unique
        assert(c.spot >= 0 && c.spot < (int)w.spots.size());
        assert(c.target > 0 && c.timeLimit > 0);
        assert(c.state == CS_OPEN && !c.beaten);
        if (c.type == CH_TRICK_AT_SPOT) assert(c.trick && c.trick[0]);
        for (const char* b : banned) assert(std::strstr(c.name, b) == nullptr);
    }
    // every type is used, all six of them
    for (int t = CH_SCORE_IN_TIME; t <= CH_COMBO_LENGTH; t++) findType(cs, (ChallengeType)t);
    // texts
    for (int i = 0; i < (int)cs.list.size(); i++) {
        assert(!cs.goalText(i).empty());
        assert(!cs.progressText(i, 0).empty());
    }
    // nearest first
    std::vector<int> order = cs.byDistance(w.spots[3].pos);
    assert(order.size() == cs.list.size());
    assert(cs.list[order[0]].spot == 3);
    // unknown spots still get two generic challenges
    std::vector<Spot> odd{{"NOWHERE", {0, 0, 0}, 0}};
    ChallengeSet gen;
    gen.build(odd);
    assert(gen.list.size() == 2);
}

static void testChallengeLogic() {
    World w;
    w.buildCollision();
    ChallengeSet cs;
    cs.build(w.spots);
    // hooks do nothing while no challenge runs
    cs.onLand(99999, 20);
    cs.onGrind(100);
    assert(cs.pollResult() == CR_NONE && cs.doneCount() == 0);

    // score in time: banked lines add up, success before the clock runs out
    int sc = findType(cs, CH_SCORE_IN_TIME);
    float target = cs.list[sc].target;
    cs.start(sc);
    assert(cs.running() && cs.list[sc].state == CS_ACTIVE);
    assert(std::fabs(cs.timeLeft - cs.list[sc].timeLimit) < 1e-4f);
    cs.onLand((int)(target * 0.6f), 3);
    cs.update(1.f);
    assert(cs.running() && cs.pollResult() == CR_NONE);
    cs.onGrind(50);                                     // wrong type: ignored
    assert(cs.running());
    cs.onLand((int)(target * 0.5f), 2);
    assert(!cs.running());
    assert(cs.pollResult() == CR_SUCCESS);
    assert(cs.pollResult() == CR_NONE);                 // reported once
    assert(cs.list[sc].beaten && cs.list[sc].state == CS_DONE);
    assert(cs.lastResult == CR_SUCCESS && cs.bannerT > 0);
    assert(cs.doneCount() == 1);
    assert(cs.list[sc].bestValue >= target);

    // the same kind of challenge fails after the timeout
    int sc2 = -1;
    for (int i = 0; i < (int)cs.list.size(); i++)
        if (i != sc && cs.list[i].type == CH_SCORE_IN_TIME) { sc2 = i; break; }
    assert(sc2 >= 0);
    cs.start(sc2);
    cs.onLand(100, 1);
    for (int i = 0; i < (int)(cs.list[sc2].timeLimit / 0.5f) + 2; i++) cs.update(0.5f);
    assert(!cs.running());
    assert(cs.pollResult() == CR_FAIL);
    assert(!cs.list[sc2].beaten && cs.list[sc2].state == CS_OPEN);
    assert(cs.list[sc2].bestValue == 100);
    cs.onLand(99999, 9);                                // too late
    assert(!cs.list[sc2].beaten);

    // grind distance: one grind long enough, short ones do not add up
    int gr = findType(cs, CH_GRIND_DISTANCE);
    float gt = cs.list[gr].target;
    cs.start(gr);
    cs.onGrind(gt * 0.5f);
    cs.onGrind(gt * 0.6f);
    assert(cs.running());
    cs.onGrind(gt + 0.5f);
    assert(!cs.running() && cs.pollResult() == CR_SUCCESS && cs.list[gr].beaten);

    // manual distance and slam score
    int mn = findType(cs, CH_MANUAL_DISTANCE);
    cs.start(mn);
    cs.onManual(cs.list[mn].target + 1);
    assert(cs.pollResult() == CR_SUCCESS);
    int sl = findType(cs, CH_SLAM_SCORE);
    cs.start(sl);
    cs.onSlam((int)cs.list[sl].target - 1);
    assert(cs.running());
    cs.onSlam((int)cs.list[sl].target);
    assert(cs.pollResult() == CR_SUCCESS);

    // combo length: one line with enough tricks
    int co = findType(cs, CH_COMBO_LENGTH);
    int ct = (int)cs.list[co].target;
    cs.start(co);
    cs.onLand(5000, ct - 1);
    assert(cs.running());
    cs.onLand(200, ct);
    assert(cs.pollResult() == CR_SUCCESS);

    // trick at a spot: the right trick, close enough to the spot
    int tr = findType(cs, CH_TRICK_AT_SPOT);
    const Challenge& tc = cs.list[tr];
    Vec3 at = cs.spotPos[tc.spot];
    Vec3 far = at + Vec3(ChallengeSet::SPOT_RADIUS + 5.f, 0, 0);
    cs.start(tr);
    cs.onTrick(std::string("NOLLIE ") + tc.trick, 0, far);   // too far away
    cs.onTrick("WALLRIDE", 0, at);                            // wrong trick
    assert(cs.running() && cs.progress == 0);
    for (int i = 0; i < (int)tc.target; i++) cs.onTrick(std::string("SWITCH ") + tc.trick, 0, at);
    assert(!cs.running() && cs.pollResult() == CR_SUCCESS);

    // area: riding around inside AREA_RADIUS is fine, beyond it the attempt fails
    {
        int gi = findType(cs, CH_GRIND_DISTANCE);
        Vec3 sp = cs.spotPos[cs.list[gi].spot];
        cs.start(gi);
        cs.track(sp + Vec3(ChallengeSet::AREA_RADIUS - 1.f, 0, 0));
        assert(cs.running() && cs.spotDist > ChallengeSet::AREA_WARN);
        cs.track(sp + Vec3(0, 0, ChallengeSet::AREA_RADIUS + 1.f));
        assert(!cs.running() && cs.pollResult() == CR_FAIL);
        assert(std::strcmp(cs.failReason, "LEFT THE SPOT") == 0);
        cs.onGrind(100);                                 // nothing running: ignored
        assert(cs.pollResult() == CR_NONE);
    }

    // abort: back to its previous state, no result
    int ab = sc2;
    cs.start(ab);
    cs.abort();
    assert(!cs.running() && cs.list[ab].state == CS_OPEN && cs.pollResult() == CR_NONE);
    // starting another one while one runs aborts the first
    cs.start(ab);
    cs.start(sc);
    assert(cs.active == sc && cs.list[ab].state == CS_OPEN);
    cs.abort();
    assert(cs.list[sc].state == CS_DONE);              // beaten earlier, stays beaten
}

static void placeOnFlat(Game& g) {
    g.resetSim(true);   // spawn: flat open ground (checked in test_game.cpp)
}

static void testGameEvents() {
    // ollie pushes POP, landing pushes LAND with the impact speed
    {
        Game g;
        placeOnFlat(g);
        assert(g.events.empty());
        Input in;
        in.jump = true;
        g.update(in, DT);
        assert(g.s.state == S_AIR);
        assert(hasEvent(g, EV_POP));
        g.events.clear();
        Input none;
        for (int i = 0; i < 240 && g.s.state != S_GROUND; i++) g.update(none, DT);
        assert(g.s.state == S_GROUND);
        assert(hasEvent(g, EV_LAND));
        for (auto& e : g.events) if (e.type == EV_LAND) assert(e.value > 0.5f);
    }
    // bail pushes BAIL
    {
        Game g;
        placeOnFlat(g);
        g.s.vel = {6, -3, 0};
        g.bail("TEST");
        assert(hasEvent(g, EV_BAIL));
    }
    // the queue stays small when nobody reads it
    {
        Game g;
        placeOnFlat(g);
        for (int i = 0; i < 1000; i++) g.pushEvent(EV_TRICK);
        assert(g.events.size() <= 256);
    }
    // a challenge started from the Game: teleport to its spot, banked line completes it
    {
        Game g;
        placeOnFlat(g);
        assert(g.challenges.list.size() >= 28);
        int i = findType(g.challenges, CH_SCORE_IN_TIME);
        const Challenge& c = g.challenges.list[i];
        g.startChallenge(i);
        assert(g.challenges.running());
        assert(g.spotIdx == c.spot);
        const Vec3& sp = g.world.spots[c.spot].pos;
        assert(std::hypot(g.s.pos.x - sp.x, g.s.pos.z - sp.z) < 0.5f);
        assert(g.s.trickName == c.name);
        g.events.clear();
        g.score((int)c.target, "TEST TRICK");          // mult 1: full points
        assert(g.s.lineTricks == 1);
        g.bankLine();
        g.update(Input(), DT);
        assert(hasEvent(g, EV_CHALLENGE_DONE));
        assert(g.challenges.list[i].beaten);
        assert(g.challenges.doneCount() == 1);
    }
    // combo challenge through score(): tricks of one line are counted
    {
        Game g;
        placeOnFlat(g);
        int i = findType(g.challenges, CH_COMBO_LENGTH);
        g.startChallenge(i);
        for (int k = 0; k < (int)g.challenges.list[i].target; k++) g.score(100, "T" + std::to_string(k));
        g.bankLine();
        assert(g.challenges.list[i].beaten);
    }
    // grind challenge through endGrind (grind distance set by hand)
    {
        Game g;
        placeOnFlat(g);
        int i = findType(g.challenges, CH_GRIND_DISTANCE);
        g.startChallenge(i);
        g.s.state = S_GRIND;
        g.s.grindEdge = 0;
        g.s.grindDist = g.challenges.list[i].target + 1.f;
        g.endGrind(false);
        assert(hasEvent(g, EV_GRIND_END));
        assert(g.challenges.list[i].beaten);
    }
    // slam challenge: score counts when the skater gets back up
    {
        Game g;
        placeOnFlat(g);
        int i = findType(g.challenges, CH_SLAM_SCORE);
        g.startChallenge(i);
        g.s.state = S_AIR;
        g.s.fallStart = g.s.pos.y + 6.f;
        g.s.vel = {0, -16.f, 0};
        g.bail("TEST SLAM");
        assert(g.s.slamScore >= (int)g.challenges.list[i].target);
        assert(g.challenges.running());                 // not yet: still tumbling
        Input none;
        for (int k = 0; k < 240 && g.s.state == S_BAIL; k++) g.update(none, DT);
        assert(g.s.state == S_GROUND);
        assert(g.challenges.list[i].beaten);
    }
    // timeout through Game::update pushes CHALLENGE_FAIL; abort is silent
    {
        Game g;
        placeOnFlat(g);
        int i = findType(g.challenges, CH_MANUAL_DISTANCE);
        g.startChallenge(i);
        g.challenges.timeLeft = 0.05f;
        g.events.clear();
        Input none;
        for (int k = 0; k < 20; k++) g.update(none, DT);
        assert(hasEvent(g, EV_CHALLENGE_FAIL));
        assert(!g.challenges.running());
        assert(std::strcmp(g.challenges.failReason, "TIME UP") == 0);
        g.startChallenge(i);
        g.abortChallenge();
        assert(!g.challenges.running() && g.s.trickName == "CHALLENGE ABORTED");
    }
    // every challenge type is bound to its spot: teleporting to a session marker far away
    // fails the attempt in Game::update, and a grind there no longer counts
    {
        Game g;
        placeOnFlat(g);
        g.setMarkerHere();                                  // spawn, far from the chosen spot
        const Vec3 home = g.s.pos;
        int i = -1;
        for (int k = 0; k < (int)g.challenges.list.size() && i < 0; k++) {
            const Challenge& c = g.challenges.list[k];
            const Vec3& sp = g.world.spots[c.spot].pos;
            if (c.type == CH_GRIND_DISTANCE &&
                std::hypot(sp.x - home.x, sp.z - home.z) > ChallengeSet::AREA_RADIUS + 5.f) i = k;
        }
        assert(i >= 0);
        g.startChallenge(i);
        Input none;
        for (int k = 0; k < 30; k++) g.update(none, DT);     // standing at the spot: fine
        assert(g.challenges.running() && g.challenges.spotDist < 1.f);
        g.events.clear();
        Input go;
        go.goMarker = true;
        g.update(go, DT);
        assert(!g.challenges.running());
        assert(hasEvent(g, EV_CHALLENGE_FAIL));
        assert(std::strcmp(g.challenges.failReason, "LEFT THE SPOT") == 0);
        g.s.state = S_GRIND;
        g.s.grindEdge = 0;
        g.s.grindDist = g.challenges.list[i].target + 1.f;
        g.endGrind(false);
        assert(!g.challenges.list[i].beaten);
    }
}

// mixes t seconds in 512-frame blocks, checks every sample, returns the RMS of the run
static float run(Synth& s, float t, int rate = 48000) {
    int total = (int)(t * rate);
    std::vector<float> buf(512);
    double acc = 0;
    for (int done = 0; done < total; done += 512) {
        int n = std::min(512, total - done);
        s.mix(buf.data(), n, rate);
        for (int i = 0; i < n; i++) {
            assert(std::isfinite(buf[i]));
            assert(buf[i] >= -1.f && buf[i] <= 1.f);
            acc += (double)buf[i] * buf[i];
        }
    }
    return (float)std::sqrt(acc / std::max(total, 1));
}

static float peakAbs(Synth& s, float t, int rate = 48000) {
    std::vector<float> buf((size_t)(t * rate));
    s.mix(buf.data(), (int)buf.size(), rate);
    float m = 0;
    for (float v : buf) m = std::max(m, std::fabs(v));
    return m;
}

static void testSynth() {
    // idle: exact silence
    {
        Synth s;
        assert(peakAbs(s, 0.2f) == 0.f);
    }
    // pop: energy right after the trigger
    {
        Synth s;
        s.pop(0.8f);
        assert(run(s, 0.1f) > 0.01f);
    }
    // rolling fast on every surface, louder than rolling slowly
    for (int surf = SURF_CONCRETE; surf <= SURF_ASPHALT; surf++) {
        Synth fast, slow;
        fast.setRoll(12.f, surf);
        slow.setRoll(1.f, surf);
        run(fast, 0.2f); run(slow, 0.2f);              // let the levels settle
        float ef = run(fast, 0.5f), es = run(slow, 0.5f);
        assert(ef > 0.005f);
        assert(ef > es);
    }
    // grind (rail ring, ledge scrape), slide, landing, bail, blip, jingle: finite, bounded, audible
    {
        Synth s;
        s.setRoll(8.f, SURF_CONCRETE);
        s.setGrind(true, true);
        assert(run(s, 0.3f) > 0.005f);
        s.setGrind(true, false);
        assert(run(s, 0.3f) > 0.005f);
        s.setGrind(false, false);
        s.setSlide(true);
        assert(run(s, 0.3f) > 0.005f);
        s.setSlide(false);
        s.setRoll(0, SURF_CONCRETE);
        s.land(14.f); s.bail(20.f); s.blip(1.5f); s.jingle(true);
        assert(run(s, 0.3f) > 0.01f);
        s.pop(1.f); s.land(30.f); s.bail(30.f); s.jingle(false);
        s.setRoll(25.f, SURF_ASPHALT); s.setGrind(true, true); s.setSlide(true);
        run(s, 0.5f);                                   // loudest mix stays in [-1, 1]
        // everything stops: back to exact silence after the tails
        s.setRoll(0, SURF_CONCRETE); s.setGrind(false, false); s.setSlide(false);
        run(s, 6.f);
        assert(peakAbs(s, 0.1f) == 0.f);
    }
    // crowd cheer and pigeon flutter: audible one-shots that die out to exact silence
    {
        Synth s;
        s.cheer();
        assert(run(s, 0.4f) > 0.01f);
        run(s, 8.f);
        assert(peakAbs(s, 0.1f) == 0.f);
        s.flutter();
        assert(run(s, 0.3f) > 0.005f);
        run(s, 6.f);
        assert(peakAbs(s, 0.1f) == 0.f);
    }
    // muted: zeros while the state keeps running
    {
        Synth s;
        s.setMuted(true);
        s.setRoll(12.f, SURF_WOOD);
        s.pop(1.f);
        assert(peakAbs(s, 0.2f) == 0.f);
        s.setMuted(false);
        assert(peakAbs(s, 0.2f) > 0.f);
    }
    // other sample rates work too
    {
        Synth s;
        s.setRoll(10.f, SURF_CONCRETE);
        s.pop();
        assert(run(s, 0.2f, 44100) > 0.005f);
    }
    // surfaces of the map
    assert(surfaceAt(-70, 68) == SURF_WOOD);       // boardwalk
    assert(surfaceAt(-60, 57) == SURF_ASPHALT);    // main street
    assert(surfaceAt(-48, 36) == SURF_ASPHALT);    // parking lot
    assert(surfaceAt(20, -22) == SURF_CONCRETE);   // plaza
    assert(surfaceAt(-10, -38) == SURF_WOOD);      // Backlot DIY wooden quarter
    assert(surfaceAt(75, -11) == SURF_WOOD);       // Kicker Wall kicker
    assert(surfaceAt(84, 14) == SURF_CONCRETE);    // Floodway Ditch
}

// every character the HUD can draw has a glyph (VFont::draw uppercases, skips spaces)
static void checkGlyphs(const VFont& f, const std::string& s, const char* where) {
    for (char cc : s) {
        char c = (char)std::toupper((unsigned char)cc);
        if (c == ' ') continue;
        if (!f.g.count(c)) {
            std::printf("missing glyph '%c' in \"%s\" (%s)\n", c, s.c_str(), where);
            assert(false && "missing font glyph");
        }
    }
}

// string literals of a source file (comments, #include lines and printf-style escapes
// skipped): every HUD, trick, bail and challenge text comes from these files
static std::vector<std::string> sourceStrings(const std::string& path) {
    std::FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) std::printf("cannot open %s\n", path.c_str());
    assert(fp);
    std::string src;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, fp)) > 0) src.append(buf, n);
    std::fclose(fp);
    std::vector<std::string> out;
    size_t i = 0;
    while (i < src.size()) {
        char c = src[i];
        if (c == '/' && i + 1 < src.size() && src[i + 1] == '/') {
            while (i < src.size() && src[i] != '\n') i++;
        } else if (c == '/' && i + 1 < src.size() && src[i + 1] == '*') {
            size_t e = src.find("*/", i + 2);
            i = e == std::string::npos ? src.size() : e + 2;
        } else if (c == '#' && src.compare(i, 8, "#include") == 0) {
            while (i < src.size() && src[i] != '\n') i++;
        } else if (c == '\'') {                     // char literal ('"', '\'')
            i++;
            if (i < src.size() && src[i] == '\\') i++;
            i += 2;
        } else if (c == '"') {
            std::string s;
            i++;
            while (i < src.size() && src[i] != '"') {
                if (src[i] == '\\') { i += 2; continue; }   // \n, \" etc. are not drawn
                s += src[i++];
            }
            i++;
            out.push_back(s);
        } else {
            i++;
        }
    }
    return out;
}

static void testFontCoverage() {
    VFont f;
    // new glyphs of round 3
    assert(f.g.count(',') && f.g.count('\'') && f.g.count('?'));
    // string literals of the HUD, the sim (trick, grind, bail and slam texts), the
    // challenge table, the map (spot names) and the Spot Builder (object names, checks)
    std::string root(__FILE__);
    root = root.substr(0, root.rfind('/') + 1) + "../src/";
    const char* files[] = {"hud.h", "game_sim.cpp", "challenge.cpp", "world_layout.cpp", "gfx_settings.h",
                           "builder.cpp", "camera.cpp"};
    for (const char* fn : files) {
        std::vector<std::string> lits = sourceStrings(root + fn);
        assert(!lits.empty());
        for (const std::string& s : lits) checkGlyphs(f, s, fn);
    }
    // built names at runtime
    for (int i = 0; i < F_COUNT; i++) checkGlyphs(f, flipDef((Flip)i).name, "flipDef");
    for (int i = 0; i < GT_COUNT; i++) checkGlyphs(f, grindDef((GrindType)i).name, "grindDef");
    for (int i = 0; i < D_COUNT; i++) checkGlyphs(f, dropDef(i).name, "dropDef");
    Game g;
    g.resetSim(true);
    for (const Spot& sp : g.world.spots) checkGlyphs(f, sp.name, "spot");
    const ChallengeSet& cs = g.challenges;
    assert(!cs.list.empty());
    for (int i = 0; i < (int)cs.list.size(); i++) {
        checkGlyphs(f, cs.list[i].name, "challenge");
        checkGlyphs(f, cs.goalText(i), "goalText");
        checkGlyphs(f, cs.progressText(i, cs.list[i].target * 0.5f), "progressText");
    }
    const float pi = 3.14159265f;
    const float spins[] = {0.f, pi, -pi * 2.f, pi * 3.f};
    for (int fl = 0; fl < F_COUNT; fl++)
        for (int gr = G_NONE; gr <= G_TAIL; gr++)
            for (float sp : spins)
                for (int sw = 0; sw < 2; sw++) {
                    g.s.flip = (Flip)fl;
                    g.s.grab = (Grab)gr;
                    g.s.bodySpin = sp;
                    g.s.switchStance = sw;
                    g.s.nollie = sw;
                    checkGlyphs(f, g.airTrickName(), "airTrickName");
                }
}

int main() {
    testChallengeTable();
    testChallengeLogic();
    testGameEvents();
    testSynth();
    testFontCoverage();
    std::printf("all systems tests passed\n");
    return 0;
}
