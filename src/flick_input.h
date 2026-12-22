// Board gesture recognizer. One virtual 2D stick, fed by the mouse (relative motion) or the
// gamepad right stick, is turned into pops, flips, shuvits, manuals, late flips and grab tweaks.
//
//   pull back            -> crouch, weight on the tail (push forward = nose, for nollies)
//   flick across centre  -> pop; the flick angle picks kickflip / ollie / heelflip
//   sweep to a side first -> scoop: shuvits, varials, 360 flips, hardflips ...
//   half pull, held      -> manual / nose manual
//
// Runs once per rendered frame in real time (never per physics substep), so a gesture feels the
// same at every frame rate and in slow motion.
#pragma once
#include "math3d.h"
#include "skater_pose.h"
#include "input.h"

struct FlickResult {
    bool triggered = false;
    FlipKind flip = FLIP_NONE;
    bool isNollie = false;
    float popPower = 0.7f;          // 0.35..1.0
    float flickSpeed = 0.5f;        // 0..1, how hard the flick was (drives flip speed)
    Vec2 flickDir{0.0f, 1.0f};
};

struct FlickContext {
    bool airborne = false;
    bool grabbing = false;
    bool mirrored = false;          // goofy / switch: front foot is the right one
    bool canManual = false;         // rolling: a resting half pull is a manual, not hand drift
};

class FlickInput {
public:
    void reset();

    // Advance by one frame. A recognized gesture is latched until take() is called.
    void update(const InputState& in, float realDt, const FlickContext& ctx);
    FlickResult take();

    Vec2 stickPos() const { return m_stick; }
    bool active() const { return m_active; }
    bool usingMouse() const { return m_usingMouse; }
    float crouchLoad() const { return m_crouchLoad; }     // 0..1 while weight is on tail / nose
    bool loaded() const { return m_phase != PH_IDLE; }
    bool isNollieLoad() const { return m_nollieLoad; }
    int manualIntent() const { return m_manualIntent; }   // +1 = manual, -1 = nose manual, 0 = none
    bool catchPressed() const { return m_catchPulse; }    // quick pull back in the air

    // Copy up to HudTelemetry::MAX_FLICK_TRAIL normalized points for HUD display
    void fillHudTrail(Vec2* outTrail, int maxCount, int& outCount) const;

    static FlipKind classifyKeyboardDir(int dx, int dy, bool doubleTap, bool grabbing,
                                        bool lateFlip, bool goofyEffective);

    // Pure classification, exposed for unit tests. `start` is where the flick left the rim,
    // `dir` its travel, `sweep` the signed rim angle covered while loaded. Tail-pop frame:
    // +Y = nose, +X = heel side; nollies and mirrored stances are flipped before the call.
    static FlipKind classifyFlick(Vec2 start, Vec2 dir, float sweep);

private:
    enum Phase { PH_IDLE = 0, PH_LOADED, PH_FLICKING };

    void step(Vec2 target, Vec2 delta, float dt, const FlickContext& ctx);
    void stepGround(float dt, float speed, const FlickContext& ctx);
    void stepAir(float speed, const FlickContext& ctx);
    void fire(FlipKind kind, bool nollie, float peakSpeed, Vec2 dir);
    void pushTrail();

    struct Sample {
        Vec2 p{0.0f, 0.0f};
        float t = 0.0f;
    };
    static constexpr int RING_SIZE = 64;
    Sample m_ring[RING_SIZE];
    int m_ringHead = 0;
    int m_ringCount = 0;
    float m_time = 0.0f;

    Vec2 m_stick{0.0f, 0.0f};
    Vec2 m_prevStick{0.0f, 0.0f};
    Vec2 m_vel{0.0f, 0.0f};         // smoothed stick velocity, units / s
    Vec2 m_handVel{0.0f, 0.0f};     // same for the hand itself (not stopped by the rim)
    bool m_active = false;
    bool m_usingMouse = false;
    float m_idleTime = 0.0f;        // time since the mouse last moved

    Phase m_phase = PH_IDLE;
    bool m_nollieLoad = false;
    float m_crouchLoad = 0.0f;
    float m_loadTimer = 0.0f;
    float m_sweep = 0.0f;           // signed rim angle since loading

    Vec2 m_delta{0.0f, 0.0f};       // motion of this step before the rim clamps it
    Vec2 m_flickStart{0.0f, 0.0f};
    Vec2 m_flickPath{0.0f, 0.0f};   // hand travel of the running flick (unclamped)
    Vec2 m_flickHeading{0.0f, 1.0f}; // hand direction when the flick started
    bool m_flickOnRim = false;
    float m_flickTimer = 0.0f;
    float m_flickPeak = 0.0f;
    float m_flickSweep = 0.0f;

    float m_manualHoldTimer = 0.0f;
    int m_manualIntent = 0;
    bool m_catchPulse = false;
    bool m_wasAirborne = false;
    bool m_wasGrabbing = false;

    float m_refractory = 0.0f;      // swallow the hand's follow-through after a flick
    float m_trailFade = 0.0f;

    FlickResult m_pending;
};
