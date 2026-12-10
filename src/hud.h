// Authentic EA Skate 3 Broadcast HUD overlay (hardware TrueType FontAtlas + persistent QuadBatch).
// Minimalist skate-video aesthetic with zero per-frame heap allocations.
#pragma once

#include "glcore.h"
#include "font.h"
#include "settings.h"
#include "skater_pose.h"
#include <cstdint>

class PauseMenu;

class Hud {
public:
    void init(const char* fontPath = "assets/fonts/ui_bold.ttf");
    void destroy();

    FontAtlas* font() { return &font_; }
    QuadBatch& quadBatch() { return qb_; }

    void draw(const HudTelemetry& t, const GameSettings& settings, PauseMenu* menu, int w, int h);
    // Backward-compatible overload for callers not yet passing settings/menu
    void draw(const HudTelemetry& t, int w, int h);

private:
    QuadBatch qb_;
    FontAtlas font_;
    bool initialized_ = false;

    // Frame-rate independent smooth HUD animation state (zero heap allocs)
    float animTime_ = 0.0f;
    float displayedScore_ = 0.0f;
    float smoothSpeed_ = 0.0f;
    float smoothRadarYaw_ = 0.0f;
    bool hasRadarYaw_ = false;
    float multPulse_ = 0.0f;
    int lastMult_ = 1;
    float trickPop_ = 0.0f;
    char lastTrick_[96] = {};
    float gapPop_ = 0.0f;
    char lastGap_[96] = {};
    float challengePop_ = 0.0f;
    char lastChallenge_[96] = {};
    float milestonePop_ = 0.0f;
    char lastMilestone_[64] = {};
    bool hasTimeSample_ = false;
    uint64_t lastSteadyUs_ = 0;
};
