// Stick-Flick gesture recognizer: stroke state machine and the data-driven gesture
// table. See flick.h for the coordinate conventions and the full gesture list.
#include "flick.h"
#include <cmath>
#include <algorithm>

namespace {

struct GestureRule {
    GestureFamily fam;
    unsigned endMask;            // bit per StickSector the stroke may end in, 0 = any
    float sweepMin, sweepMax;    // allowed net rim sweep (degrees, + = clockwise)
    float peakCW, peakCCW;       // minimum running peak of the sweep per direction
    GestureId id;
};

constexpr unsigned bit(int s) { return 1u << s; }
constexpr float INF = 1e9f;
constexpr float HALF = 120.f;    // half circle threshold (counted from leaving the start sector)
constexpr float FULL = 300.f;    // full rotation threshold
constexpr float CURVE = 70.f;    // how far a varial stroke has to swing out first

// First matching row wins, so the longer rim strokes come first.
const GestureRule kGestureTable[] = {
    // pull back, then ...
    {FAM_BACK, 0,                     FULL,  INF,   0, 0, GS_IMPOSSIBLE},
    {FAM_BACK, 0,                     -INF,  -FULL, 0, 0, GS_IMPOSSIBLE},
    {FAM_BACK, 0,                     HALF,  FULL,  0, 0, GS_TREFLIP},
    {FAM_BACK, 0,                     -FULL, -HALF, 0, 0, GS_LASER},
    {FAM_BACK, bit(SEC_F),            -HALF, HALF,  0, 0, GS_OLLIE},
    {FAM_BACK, bit(SEC_FL) | bit(SEC_FR), -HALF, HALF, 0, 0, GS_HARDFLIP},
    {FAM_BACK, bit(SEC_L),            -HALF, HALF,  0, 0, GS_KICKFLIP},
    {FAM_BACK, bit(SEC_R),            -HALF, HALF,  0, 0, GS_HEELFLIP},
    {FAM_BACK, bit(SEC_BL),           -HALF, HALF,  CURVE, 0, GS_VARIAL_KICK},
    {FAM_BACK, bit(SEC_BR),           -HALF, HALF,  0, CURVE, GS_VARIAL_HEEL},
    {FAM_BACK, bit(SEC_BL),           -HALF, HALF,  0, 0, GS_SHOVE},
    {FAM_BACK, bit(SEC_BR),           -HALF, HALF,  0, 0, GS_FS_SHOVE},
    // push forward, then ...
    {FAM_NOSE, 0,                     FULL,  INF,   0, 0, GS_NOLLIE_IMPOSSIBLE},
    {FAM_NOSE, 0,                     -INF,  -FULL, 0, 0, GS_NOLLIE_IMPOSSIBLE},
    {FAM_NOSE, 0,                     -FULL, -HALF, 0, 0, GS_NOLLIE_TRE},
    {FAM_NOSE, 0,                     HALF,  FULL,  0, 0, GS_NOLLIE_LASER},
    {FAM_NOSE, bit(SEC_B),            -HALF, HALF,  0, 0, GS_NOLLIE},
    {FAM_NOSE, bit(SEC_L),            -HALF, HALF,  0, 0, GS_NOLLIE_KICK},
    {FAM_NOSE, bit(SEC_R),            -HALF, HALF,  0, 0, GS_NOLLIE_HEEL},
    {FAM_NOSE, bit(SEC_FL),           -HALF, HALF,  0, 0, GS_NOLLIE_SHOVE},
    {FAM_NOSE, bit(SEC_FR),           -HALF, HALF,  0, 0, GS_NOLLIE_FS_SHOVE},
    // late flick in the air (no pull back first)
    {FAM_FREE, 0,                     FULL,  INF,   0, 0, GS_IMPOSSIBLE},
    {FAM_FREE, 0,                     -INF,  -FULL, 0, 0, GS_IMPOSSIBLE},
    {FAM_FREE, 0,                     HALF,  FULL,  0, 0, GS_TREFLIP},
    {FAM_FREE, 0,                     -FULL, -HALF, 0, 0, GS_LASER},
    {FAM_FREE, bit(SEC_FL) | bit(SEC_FR), -HALF, HALF, 0, 0, GS_HARDFLIP},
    {FAM_FREE, bit(SEC_L),            -HALF, HALF,  0, 0, GS_KICKFLIP},
    {FAM_FREE, bit(SEC_R),            -HALF, HALF,  0, 0, GS_HEELFLIP},
    {FAM_FREE, bit(SEC_BL),           -HALF, HALF,  0, 0, GS_SHOVE},
    {FAM_FREE, bit(SEC_BR),           -HALF, HALF,  0, 0, GS_FS_SHOVE},
};

float wrapDeg(float a) {
    while (a > 180.f) a -= 360.f;
    while (a <= -180.f) a += 360.f;
    return a;
}

} // namespace

const char* gestureName(GestureId id) {
    switch (id) {
    case GS_OLLIE: return "OLLIE";
    case GS_NOLLIE: return "NOLLIE";
    case GS_KICKFLIP: return "KICKFLIP";
    case GS_HEELFLIP: return "HEELFLIP";
    case GS_SHOVE: return "POP SHOVE-IT";
    case GS_FS_SHOVE: return "FS SHOVE-IT";
    case GS_TREFLIP: return "360 FLIP";
    case GS_LASER: return "LASER FLIP";
    case GS_HARDFLIP: return "HARDFLIP";
    case GS_VARIAL_KICK: return "VARIAL KICKFLIP";
    case GS_VARIAL_HEEL: return "VARIAL HEELFLIP";
    case GS_IMPOSSIBLE: return "IMPOSSIBLE";
    case GS_NOLLIE_KICK: return "NOLLIE KICKFLIP";
    case GS_NOLLIE_HEEL: return "NOLLIE HEELFLIP";
    case GS_NOLLIE_SHOVE: return "NOLLIE SHOVE-IT";
    case GS_NOLLIE_FS_SHOVE: return "NOLLIE FS SHOVE-IT";
    case GS_NOLLIE_TRE: return "NOLLIE 360 FLIP";
    case GS_NOLLIE_LASER: return "NOLLIE LASER FLIP";
    case GS_NOLLIE_IMPOSSIBLE: return "NOLLIE IMPOSSIBLE";
    default: return "";
    }
}

float FlickDetector::angleOf(float x, float y) {
    return std::atan2(x, y) * (180.f / 3.14159265f);
}

int FlickDetector::sectorOf(float a) {
    int s = (int)std::lround(a / 45.f);
    return ((s % 8) + 8) % 8;
}

void FlickDetector::reset() { *this = FlickDetector(); }

bool FlickDetector::charging() const {
    return st == CHARGE || st == GAP || (st == STROKE && fam != FAM_FREE);
}

void FlickDetector::beginStroke(GestureFamily f, float ang, int sec, bool rim) {
    fam = f;
    st = STROKE;
    strokeT = 0;
    sweep = peakCW = peakCCW = 0;
    startSec = sec;
    dwellSec = -1;
    dwellT = 0;
    addSample(ang, sec, rim);
}

void FlickDetector::addSample(float ang, int sec, bool rim) {
    endSec = sec;
    dwellSec = sec;                    // dwell time is counted in update()
    if (!rim) { lastValid = false; return; }   // cutting across the middle is no rim roll
    if (lastValid) {
        float d = wrapDeg(ang - lastAng);
        if (std::fabs(d) < MAX_STEP) {
            sweep += d;
            peakCW = std::max(peakCW, sweep);
            peakCCW = std::max(peakCCW, -sweep);
        }
    }
    lastAng = ang;
    lastValid = true;
}

Gesture FlickDetector::finish() {
    Gesture g;
    g.family = fam;
    g.charge = fam == FAM_FREE ? 0.f : charge;
    for (const GestureRule& r : kGestureTable) {
        if (r.fam != fam) continue;
        if (r.endMask && !(r.endMask & bit(endSec))) continue;
        if (sweep < r.sweepMin || sweep > r.sweepMax) continue;
        if (peakCW < r.peakCW || peakCCW < r.peakCCW) continue;
        g.id = r.id;
        break;
    }
    float charge01 = std::min(g.charge / 0.6f, 1.f);
    float speed01 = std::min(peakSpeed / 30.f, 1.f);
    g.power = std::min(1.f, 0.3f + 0.45f * charge01 + 0.25f * speed01);
    charge = 0;
    peakSpeed = 0;
    lastValid = false;
    refractory = REFRACTORY;
    return g;
}

void FlickDetector::cancelFree() {
    if (st != STROKE || fam != FAM_FREE) return;
    st = WAIT_RELEASE;
    discard();
}

void FlickDetector::discard() {
    charge = 0;
    peakSpeed = 0;
    lastValid = false;
}

Gesture FlickDetector::update(float x, float y, float dt) {
    now += dt;
    hist.push_back({now, x, y});
    while (!hist.empty() && hist.front().t < now - HISTORY) hist.pop_front();
    // flick speed over the last 50 ms of history
    for (const Sample& sm : hist) {
        float span = now - sm.t;
        if (span <= 0.0505f) {
            if (span > 1e-4f)
                peakSpeed = std::max(peakSpeed, std::hypot(x - sm.x, y - sm.y) / std::max(span, 0.025f));
            break;
        }
    }
    refractory = std::max(0.f, refractory - dt);

    float mag = std::hypot(x, y);
    bool out = mag >= DEADZONE;
    bool rim = mag >= RIM;
    float ang = out ? angleOf(x, y) : 0.f;
    int sec = out ? sectorOf(ang) : -1;
    Gesture none;

    switch (st) {
    case IDLE:
        if (!out || refractory > 0) { peakSpeed = 0; return none; }
        charge = 0;
        lastValid = false;
        if (sec == SEC_B || sec == SEC_F) {
            st = CHARGE;
            fam = sec == SEC_B ? FAM_BACK : FAM_NOSE;
            lastAng = ang; lastValid = rim;
        } else {
            beginStroke(FAM_FREE, ang, sec, rim);
        }
        return none;
    case CHARGE: {
        int home = fam == FAM_BACK ? SEC_B : SEC_F;
        if (!out) { st = GAP; gapT = 0; lastValid = false; return none; }
        if (sec == home) { charge += dt; lastAng = ang; lastValid = rim; return none; }
        beginStroke(fam, ang, sec, rim);
        return none;
    }
    case GAP: {
        int home = fam == FAM_BACK ? SEC_B : SEC_F;
        gapT += dt;
        if (out) {
            if (sec == home) { st = CHARGE; lastAng = ang; lastValid = rim; }
            else beginStroke(fam, ang, sec, rim);   // came through the centre: no sweep for the jump
        } else if (gapT > GAP_TIME) {
            st = IDLE; charge = 0;
        }
        return none;
    }
    case STROKE: {
        strokeT += dt;
        if (!out) { st = IDLE; return finish(); }
        int prevSec = dwellSec;
        addSample(ang, sec, rim);
        dwellT = (sec == prevSec) ? dwellT + dt : 0.f;
        if (fam == FAM_FREE) {
            // a late flick has to be a flick: a held stick is a pose (grind selection,
            // manual band), so no dwell finish and a stroke held too long is dropped
            if (strokeT >= MAX_STROKE) { st = WAIT_RELEASE; discard(); }
            return none;
        }
        if (dwellT >= DWELL_TIME || strokeT >= MAX_STROKE) { st = WAIT_RELEASE; return finish(); }
        return none;
    }
    case WAIT_RELEASE:
        if (!out) st = IDLE;
        return none;
    }
    return none;
}
