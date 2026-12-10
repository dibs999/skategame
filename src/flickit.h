// EA Skate 3 Flick-It gesture recognizer: 2D ring buffer over Gamepad Right Stick
// or Mouse Flick-It drag, classifying Ollie/Nollie/Flips/Scoops/Manuals/Late Flips
// and exporting a live normalized trail for the HUD Trick Analyzer.
#pragma once
#include "math3d.h"
#include "skater_pose.h"
#include "input.h"

struct FlickResult {
    bool triggered = false;
    FlipKind flip = FLIP_NONE;
    bool isNollie = false;
    float popPower = 0.7f;          // 0.45..1.0
    Vec2 flickDir{0.0f, 1.0f};
};

class FlickIt {
public:
    void reset();

    // Update gesture recognizer each substep/frame.
    // goofyEffective: true when skater's effective front foot is right (Goofy normal or Regular switch).
    FlickResult update(const InputState& in, float dt, bool airborne, bool grabbing, bool goofyEffective);

    // Current stick state for HUD Trick Analyzer & grind/manual tilt
    Vec2 stickPos() const { return m_stick; }
    bool active() const { return m_active; }
    float crouchLoad() const { return m_crouchLoad; }     // 0..1 when loading tail/nose
    bool isNollieLoad() const { return m_nollieLoad; }
    int manualIntent() const { return m_manualIntent; }   // +1 = tail manual, -1 = nose manual, 0 = none

    // Copy up to HudTelemetry::MAX_FLICK_TRAIL normalized points for HUD display
    void fillHudTrail(Vec2* outTrail, int maxCount, int& outCount) const;

    // Also classify a keyboard 8-way direction into the matching Skate 3 FlipKind
    static FlipKind classifyKeyboardDir(int dx, int dy, bool doubleTap, bool grabbing,
                                        bool lateFlip, bool goofyEffective);

private:
    struct Sample {
        Vec2 p{0.0f, 0.0f};
        float t = 0.0f;
    };

    static constexpr int RING_SIZE = 48;
    Sample m_ring[RING_SIZE];
    int m_ringHead = 0;
    int m_ringCount = 0;
    float m_time = 0.0f;

    Vec2 m_stick{0.0f, 0.0f};
    Vec2 m_prevStick{0.0f, 0.0f};
    bool m_active = false;

    // Load tracking
    float m_crouchLoad = 0.0f;
    bool m_nollieLoad = false;
    bool m_loaded = false;
    float m_loadTimer = 0.0f;
    float m_scoopAngle = 0.0f;      // signed angular sweep while loaded
    float m_peakNegX = 0.0f;
    float m_peakPosX = 0.0f;

    // Manual zone hold tracking
    float m_manualHoldTimer = 0.0f;
    int m_manualIntent = 0;

    // Cooldown after a flick fires
    float m_cooldown = 0.0f;
    float m_trailFade = 0.0f;
};
