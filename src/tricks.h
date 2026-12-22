// EA Skate 3 Trick Database (64+ named flip/stance combos, 15 grabs, 15 grinds/slides,
// 8 lip tricks), board kinematics specs, stance prefix formatter, and Line/Flow scoring tracker.
#pragma once
#include "math3d.h"
#include "skater_pose.h"
#include <string>
#include <vector>
#include <unordered_map>

struct FlipSpec {
    const char* name = "";
    int basePoints = 100;
    float rollTurns = 0.0f;     // full rotations around local +X (kick/heel flip)
    float yawTurns = 0.0f;      // full rotations around local +Y (shuvit spin)
    float pitchTurns = 0.0f;    // vertical wrap around local +Z (impossible / hardflip flair)
    float duration = 0.40f;     // seconds to complete flip
    float popLift = 0.14f;      // visual peak height lift above feet during flip
    bool isFlip = true;         // false for pure Ollie/Nollie
};

struct GrabSpec {
    const char* name = "";
    int initBonus = 120;
    float pointsPerSec = 240.0f;
    float boardRoll = 0.0f;     // radians tweak in board local space
    float boardPitch = 0.0f;    // radians tweak around Z
    Vec3 boardOffset{0, 0, 0};  // subtle deck pull toward skater during grab
};

struct GrindSpec {
    const char* name = "";
    int lockBonus = 150;
    float pointsPerMeter = 65.0f;
    float yawOffset = 0.0f;     // board yaw relative to edge dir (rad)
    float pitchOffset = 0.0f;   // + = nose up (5-0, blunt), - = tail up (nosegrind, noseblunt)
    float rollOffset = 0.0f;    // roll around local X (PI for Darkslide!)
    float alongOffset = 0.0f;   // longitudinal offset along board (+X nose, -X tail locked to rail)
    float balanceDiff = 1.0f;   // inverted-pendulum instability multiplier
    float frictionScale = 1.0f;
    bool isSlide = false;       // true for deck slides (boardslide/lip/blunt/nose/tail/dark)
};

struct LipSpec {
    const char* name = "";
    int lockBonus = 220;
    float pointsPerSec = 190.0f;
    float yawOffset = 0.0f;
    float pitchOffset = 0.0f;
    float balanceDiff = 1.15f;
};

const FlipSpec& getFlipSpec(FlipKind k);
const GrabSpec& getGrabSpec(GrabKind k);
const GrindSpec& getGrindSpec(GrindKind k);
const LipSpec& getLipSpec(LipKind k);

// Classify grab from left/right grab holds + 2D tweak direction
GrabKind classifyGrab(bool grabL, bool grabR, const Vec2& dir);

// Classify grind/slide from approach alignment, frontside/backside side, stick/tilt, and darkcatch
GrindKind classifyGrind(float absAlign, bool frontside, const Vec2& tilt, bool darkcatch, bool crossedEdge);

// Classify lip trick on coping from grab/tilt/spin
LipKind classifyLip(bool grabbing, const Vec2& tilt, float airSpinDeg);

// Format authentic Skate 3 callout (e.g. "FS 360 SWITCH KICKFLIP", "FAKIE 360 FLIP", "BS NOSEBLUNT SLIDE")
std::string formatFlipCallout(FlipKind k, bool isSwitch, bool isFakie, bool isNollie,
                              int spinDeg, bool frontside, bool darkcatch);
std::string formatGrindCallout(GrindKind k, bool isSwitch, bool frontside);
std::string formatGrabCallout(GrabKind k, int spinDeg, bool frontside);
std::string formatManualCallout(bool noseManual, bool isSwitch, bool isFakie);

// Skate 3 Line, Flow Multiplier (1X -> 2X -> 3X -> 4X -> 5X), Repetition Decay & Trick Feed
class LineTracker {
public:
    void resetAll();

    // Register a trick in the current active sequence (awards points with repetition decay).
    // Returns true if multiplier increased.
    bool recordTrick(const std::string& fullName, const std::string& baseKey, int rawPoints, bool isGap = false);

    // Accumulate continuous fractional points (grabs, manuals, grinds, lip stalls, powerslides).
    void addLivePoints(float pts);

    // Call on clean landing: locks sequence into active line & refreshes 4.5s line timer.
    // Returns true if multiplier increased.
    bool onCleanLanding(bool landBonus = false);

    // Call every substep; keepAlive = true while airborne/grinding/manualing/lip-stalling.
    // Returns true when a completed line finishes banking into totalScore.
    bool update(float dt, bool keepAlive);

    // Call on bail: wipes active unbanked line & resets multiplier.
    void onBail();

    // Immediately banks any active unbanked line score into totalScore/bestLine (Bug E fix!).
    // Returns the banked score (0 if no unbanked points).
    int bankNow();

    // Set temporary banner text without scoring (e.g., "SESSION MARKER SET", "PLAZA WARP")
    void setNotice(const std::string& msg, float duration = 1.4f);

    // How the last landing felt ("BOLTS", "SKETCHY"), shown next to the trick name
    void setLandingQuality(const char* q) { m_landingQuality = q; m_landingQualityTimer = 1.6f; }
    const std::string& landingQuality() const { return m_landingQuality; }
    float landingQualityTimer() const { return m_landingQualityTimer; }

    int lineScore() const { return m_lineScore + (int)m_livePtsAcc; }
    int totalScore() const { return m_totalScore; }
    int bestLine() const { return m_bestLine; }
    int lastBankedScore() const { return m_lastBanked; }
    int multiplier() const { return m_mult; }
    float comboTimer() const { return m_comboTimer; }
    float comboMax() const { return COMBO_MAX; }
    float flowProgress() const { return m_flowProgress; }

    const std::string& currentTrick() const { return m_currentTrick; }
    float currentTrickTimer() const { return m_currentTrickTimer; }
    const std::string& gapBanner() const { return m_gapBanner; }
    float gapBannerTimer() const { return m_gapBannerTimer; }
    const std::vector<TrickFeedItem>& feed() const { return m_feed; }

private:
    static constexpr float COMBO_MAX = 4.5f;
    static constexpr int MAX_FEED = 6;

    bool advanceFlow(float amount);

    int m_lineScore = 0;
    float m_livePtsAcc = 0.0f;
    int m_totalScore = 0;
    int m_bestLine = 0;
    int m_lastBanked = 0;
    int m_mult = 1;
    float m_flowProgress = 0.0f;    // 0..1 towards next multiplier tier
    float m_comboTimer = 0.0f;

    std::string m_currentTrick;
    float m_currentTrickTimer = 0.0f;
    std::string m_landingQuality;
    float m_landingQualityTimer = 0.0f;
    std::string m_gapBanner;
    float m_gapBannerTimer = 0.0f;

    std::vector<TrickFeedItem> m_feed;
    std::unordered_map<std::string, int> m_repCounts;
};
