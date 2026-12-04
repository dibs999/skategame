// Stick-Flick: right-stick gesture recognizer for flip tricks (GL-free, unit tested).
//
// Stick coordinates: x = right (+1), y = forward (+1). Pulling the stick toward the
// player is "back" (y = -1). Angle = atan2(x, y) in degrees: 0 forward, +90 right,
// +-180 back, -90 left. Eight 45 degree sectors: F, FR, R, BR, B, BL, L, FL.
// Sweep is the signed angle travelled along the rim, positive = clockwise seen from
// above with forward at the top (F -> R -> B -> L).
//
// A gesture is one stroke:
//  1. The stroke starts where the stick first leaves the deadzone (0.25).
//     Back sector    -> BACK family: holding it loads the pop (crouch, charge time).
//     Forward sector -> NOSE family: same for nollies.
//     Other sector   -> FREE family: late flicks in the air, ignored on the ground.
//  2. Letting the stick return to the centre while charging keeps the charge for
//     GAP_TIME (0.2 s). "Back, centre, forward" (a real flick, or two arrow-key taps)
//     is therefore one stroke.
//  3. Moving along the rim (deflection >= RIM, 0.6) accumulates the sweep. Samples
//     closer to the centre and jumps of more than 120 degrees between two samples
//     (straight across the middle) add nothing.
//  4. The stroke ends when the stick returns to the deadzone, rests in one sector for
//     DWELL_TIME (0.15 s) or after MAX_STROKE (0.45 s). It is matched against
//     kGestureTable (flick.cpp) top to bottom, the first row that fits wins. After a
//     gesture fired the stick has to come back to the centre before the next one.
//     FREE strokes only end by returning to the deadzone within MAX_STROKE: a free
//     stroke held longer is a pose (grind selection, manual band) and fires nothing.
//     A free stroke that is still running when a grind starts is a grind pose too and
//     is dropped (cancelFree), so its release after a short edge fires no flip.
//  Power (0..1) of the pop = charge time (up to 0.6 s) plus peak flick speed measured
//  over a HISTORY (0.4 s) ring of samples.
//
// Gesture table (regular stance):
//  family  stroke                                     trick
//  BACK    full rotation (|sweep| >= 300)             IMPOSSIBLE
//  BACK    half circle clockwise (B -> L -> F)        360 FLIP     (|sweep| >= 120)
//  BACK    half circle counter-clockwise (B -> R -> F) LASER FLIP
//  BACK    -> forward                                 OLLIE
//  BACK    -> forward-left / forward-right            HARDFLIP
//  BACK    -> left                                    KICKFLIP
//  BACK    -> right                                   HEELFLIP
//  BACK    -> left, curve back to back-left           VARIAL KICKFLIP
//  BACK    -> right, curve back to back-right         VARIAL HEELFLIP
//  BACK    -> back-left                               POP SHOVE-IT
//  BACK    -> back-right                              FS SHOVE-IT
//  NOSE    full rotation                              NOLLIE IMPOSSIBLE
//  NOSE    half circle counter-clockwise (F -> L -> B) NOLLIE 360 FLIP
//  NOSE    half circle clockwise (F -> R -> B)        NOLLIE LASER FLIP
//  NOSE    -> back                                    NOLLIE
//  NOSE    -> left / right                            NOLLIE KICKFLIP / HEELFLIP
//  NOSE    -> forward-left / forward-right            NOLLIE SHOVE-IT / FS SHOVE-IT
//  FREE    same end directions as BACK (no pop)       late flip in the air
#pragma once
#include <deque>

enum GestureId {
    GS_NONE,
    GS_OLLIE, GS_NOLLIE,
    GS_KICKFLIP, GS_HEELFLIP, GS_SHOVE, GS_FS_SHOVE,
    GS_TREFLIP, GS_LASER, GS_HARDFLIP, GS_VARIAL_KICK, GS_VARIAL_HEEL, GS_IMPOSSIBLE,
    GS_NOLLIE_KICK, GS_NOLLIE_HEEL, GS_NOLLIE_SHOVE, GS_NOLLIE_FS_SHOVE,
    GS_NOLLIE_TRE, GS_NOLLIE_LASER, GS_NOLLIE_IMPOSSIBLE,
    GS_COUNT
};

enum GestureFamily { FAM_BACK, FAM_NOSE, FAM_FREE };

// Stick sectors, clockwise from forward.
enum StickSector { SEC_F, SEC_FR, SEC_R, SEC_BR, SEC_B, SEC_BL, SEC_L, SEC_FL };

struct Gesture {
    GestureId id = GS_NONE;
    GestureFamily family = FAM_FREE;
    float charge = 0;   // seconds the start direction was held (BACK / NOSE)
    float power = 0;    // 0..1 pop strength
    bool pops() const { return id != GS_NONE && family != FAM_FREE; }
};

const char* gestureName(GestureId id);

struct FlickDetector {
    static constexpr float DEADZONE = 0.25f;
    static constexpr float HISTORY = 0.4f;
    static constexpr float GAP_TIME = 0.2f;
    static constexpr float DWELL_TIME = 0.15f;
    static constexpr float MAX_STROKE = 0.45f;
    static constexpr float REFRACTORY = 0.06f;
    static constexpr float MAX_STEP = 120.f;   // larger angle jumps do not count as sweep
    static constexpr float RIM = 0.6f;         // only samples this far out count as rim roll

    // Feed one right-stick sample. Returns the recognized gesture (id GS_NONE if none).
    Gesture update(float x, float y, float dt);
    void reset();
    // True while the stick loads a pop (held back or forward, or mid-stroke of that).
    bool charging() const;
    float chargeTime() const { return charge; }
    // Drops a running FREE stroke without a gesture (it was a pose, e.g. the grind
    // selection at rail contact). The stick has to return to the centre before the
    // next stroke. BACK / NOSE strokes and charges are kept (pop out of the grind).
    void cancelFree();

    // Helpers, also used by the tests.
    static float angleOf(float x, float y);       // degrees, 0 forward, +90 right
    static int sectorOf(float angleDeg);          // StickSector

private:
    enum St { IDLE, CHARGE, GAP, STROKE, WAIT_RELEASE };
    struct Sample { float t, x, y; };
    St st = IDLE;
    GestureFamily fam = FAM_FREE;
    std::deque<Sample> hist;
    float now = 0;
    float charge = 0;
    float gapT = 0, strokeT = 0, dwellT = 0, refractory = 0;
    float lastAng = 0;
    bool lastValid = false;
    float sweep = 0, peakCW = 0, peakCCW = 0;
    float peakSpeed = 0;
    int startSec = 0, endSec = 0, dwellSec = -1;

    void beginStroke(GestureFamily f, float ang, int sec, bool rim);
    void addSample(float ang, int sec, bool rim);
    Gesture finish();
    void discard();                  // drops a stroke without a gesture
};
