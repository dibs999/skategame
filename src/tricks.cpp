// EA Skate 3 Trick Database, Stance Formatter, and Line/Flow Scoring implementation.
#include "tricks.h"
#include <cmath>
#include <algorithm>

static const FlipSpec kFlipSpecs[] = {
    // name,                pts,  roll,   yaw,  pitch,  dur,   lift, isFlip
    {"",                      0,  0.0f,  0.0f,  0.0f, 0.25f, 0.00f, false}, // FLIP_NONE
    {"OLLIE",               100,  0.0f,  0.0f,  0.0f, 0.24f, 0.08f, false}, // FLIP_OLLIE
    {"NOLLIE",              120,  0.0f,  0.0f,  0.0f, 0.24f, 0.08f, false}, // FLIP_NOLLIE
    {"KICKFLIP",            280,  1.0f,  0.0f,  0.0f, 0.36f, 0.14f, true},  // FLIP_KICKFLIP
    {"HEELFLIP",            290, -1.0f,  0.0f,  0.0f, 0.36f, 0.14f, true},  // FLIP_HEELFLIP
    {"FS POP SHUVIT",       230,  0.0f, -0.5f,  0.0f, 0.34f, 0.12f, true},  // FLIP_FS_SHUVIT
    {"BS POP SHUVIT",       220,  0.0f,  0.5f,  0.0f, 0.34f, 0.12f, true},  // FLIP_BS_SHUVIT
    {"360 POP SHUVIT",      360,  0.0f,  1.0f,  0.0f, 0.44f, 0.15f, true},  // FLIP_360_SHUVIT
    {"VARIAL KICKFLIP",     370,  1.0f,  0.5f,  0.0f, 0.40f, 0.16f, true},  // FLIP_VARIAL_KICK
    {"VARIAL HEELFLIP",     380, -1.0f, -0.5f,  0.0f, 0.40f, 0.16f, true},  // FLIP_VARIAL_HEEL
    {"360 FLIP",            550,  1.0f,  1.0f,  0.0f, 0.46f, 0.18f, true},  // FLIP_TRE_FLIP
    {"LASER FLIP",          580, -1.0f, -1.0f,  0.0f, 0.46f, 0.18f, true},  // FLIP_LASER_FLIP
    {"HARDFLIP",            470,  1.0f, -0.5f,  0.22f,0.44f, 0.19f, true},  // FLIP_HARDFLIP
    {"INWARD HEELFLIP",     480, -1.0f,  0.5f, -0.22f,0.44f, 0.19f, true},  // FLIP_INWARD_HEEL
    {"DOUBLE KICKFLIP",     540,  2.0f,  0.0f,  0.0f, 0.50f, 0.18f, true},  // FLIP_DOUBLE_KICK
    {"DOUBLE HEELFLIP",     560, -2.0f,  0.0f,  0.0f, 0.50f, 0.18f, true},  // FLIP_DOUBLE_HEEL
    {"360 HARDFLIP",        700,  1.0f, -1.0f,  0.25f,0.52f, 0.20f, true},  // FLIP_360_HARDFLIP
    {"360 INWARD HEEL",     720, -1.0f,  1.0f, -0.25f,0.52f, 0.20f, true},  // FLIP_360_INWARD_HEEL
    {"IMPOSSIBLE",          580,  0.0f,  0.0f, -1.0f, 0.48f, 0.22f, true},  // FLIP_IMPOSSIBLE
    {"LATE KICKFLIP",       460,  1.0f,  0.0f,  0.0f, 0.30f, 0.10f, true},  // FLIP_LATE_KICK
    {"LATE HEELFLIP",       470, -1.0f,  0.0f,  0.0f, 0.30f, 0.10f, true},  // FLIP_LATE_HEEL
    {"FINGERFLIP",          500,  1.0f,  0.0f,  0.35f,0.34f, 0.14f, true},  // FLIP_FINGERFLIP
    {"UNDERFLIP",           520, -1.0f,  0.0f, -0.35f,0.34f, 0.14f, true}   // FLIP_UNDERFLIP
};

static const GrabSpec kGrabSpecs[] = {
    {"",                0,   0.0f,  0.00f,  0.00f, { 0.00f, 0.00f,  0.00f}}, // GRAB_NONE
    {"INDY",          120, 220.0f,  0.22f,  0.08f, { 0.00f, 0.10f,  0.04f}}, // GRAB_INDY
    {"MELON",         130, 230.0f, -0.28f,  0.06f, { 0.00f, 0.12f, -0.05f}}, // GRAB_MELON
    {"MUTE",          140, 240.0f,  0.26f, -0.10f, { 0.04f, 0.10f,  0.04f}}, // GRAB_MUTE
    {"STALEFISH",     150, 250.0f, -0.32f,  0.12f, {-0.04f, 0.12f, -0.06f}}, // GRAB_STALEFISH
    {"NOSEGRAB",      130, 225.0f,  0.05f, -0.30f, { 0.06f, 0.10f,  0.00f}}, // GRAB_NOSE
    {"TAILGRAB",      130, 225.0f, -0.05f,  0.32f, {-0.06f, 0.10f,  0.00f}}, // GRAB_TAIL
    {"METHOD",        220, 310.0f, -0.68f,  0.24f, {-0.06f, 0.18f, -0.14f}}, // GRAB_METHOD
    {"JAPAN",         210, 300.0f,  0.65f, -0.22f, { 0.05f, 0.16f,  0.14f}}, // GRAB_JAPAN
    {"BENIHANA",      220, 310.0f,  0.18f,  0.48f, {-0.12f, 0.08f,  0.08f}}, // GRAB_BENIHANA
    {"ROCKET AIR",    200, 280.0f,  0.00f,  0.58f, { 0.08f, 0.15f,  0.00f}}, // GRAB_ROCKET
    {"SEATBELT",      210, 290.0f, -0.25f, -0.36f, { 0.08f, 0.12f, -0.06f}}, // GRAB_SEATBELT
    {"CHRIST AIR",    320, 380.0f,  0.15f, -0.20f, { 0.00f, 0.24f,  0.38f}}, // GRAB_CHRIST_AIR
    {"SUPERDUDE",     340, 400.0f,  0.00f,  0.25f, {-0.28f, 0.22f,  0.00f}}, // GRAB_SUPERDUDE
    {"ONE-FOOT AIR",  240, 320.0f,  0.20f,  0.18f, { 0.00f, 0.12f,  0.05f}}, // GRAB_ONE_FOOT
    {"NO-FOOT AIR",   280, 350.0f,  0.00f,  0.10f, { 0.00f, 0.20f,  0.00f}}  // GRAB_NO_FOOT
};

static const GrindSpec kGrindSpecs[] = {
    // name,             lock, pts/m,   yaw,    pitch,   roll,  along, diff, fric, isSlide
    {"",                   0,   0.0f,  0.00f,   0.00f,  0.00f,  0.00f, 1.00f, 1.0f, false}, // GRIND_NONE
    {"50-50",            140,  55.0f,  0.00f,   0.00f,  0.00f,  0.00f, 0.78f, 0.90f, false}, // GRIND_5050
    {"5-0",              175,  68.0f,  0.00f,   0.26f,  0.00f, -0.22f, 0.96f, 0.88f, false}, // GRIND_50
    {"NOSEGRIND",        185,  70.0f,  0.00f,  -0.25f,  0.00f,  0.22f, 1.00f, 0.90f, false}, // GRIND_NOSEGRIND
    {"CROOKED GRIND",    220,  82.0f,  0.42f,  -0.22f,  0.20f,  0.24f, 1.12f, 0.95f, false}, // GRIND_CROOKED
    {"OVERCROOK",        235,  86.0f, -0.42f,  -0.22f, -0.20f,  0.24f, 1.18f, 0.96f, false}, // GRIND_OVERCROOK
    {"SMITH GRIND",      225,  84.0f,  0.34f,  -0.18f,  0.26f, -0.22f, 1.15f, 0.95f, false}, // GRIND_SMITH
    {"FEEBLE GRIND",     220,  80.0f, -0.34f,  -0.16f, -0.24f, -0.22f, 1.12f, 0.95f, false}, // GRIND_FEEBLE
    {"SALAD GRIND",      230,  84.0f, -0.38f,   0.26f, -0.18f, -0.22f, 1.18f, 0.94f, false}, // GRIND_SALAD
    {"BOARDSLIDE",       170,  66.0f,  1.52f,   0.00f,  0.05f,  0.00f, 0.92f, 1.00f, true},  // GRIND_BOARDSLIDE
    {"LIPSLIDE",         210,  78.0f, -1.52f,   0.00f, -0.05f,  0.00f, 1.08f, 1.02f, true},  // GRIND_LIPSLIDE
    {"NOSESLIDE",        200,  75.0f,  1.50f,  -0.12f,  0.10f,  0.28f, 1.06f, 1.05f, true},  // GRIND_NOSESLIDE
    {"TAILSLIDE",        205,  76.0f,  1.50f,   0.14f, -0.10f, -0.28f, 1.08f, 1.05f, true},  // GRIND_TAILSLIDE
    {"BLUNTSLIDE",       280,  98.0f,  1.48f,   0.64f,  0.00f, -0.26f, 1.32f, 1.08f, true},  // GRIND_BLUNTSLIDE
    {"NOSEBLUNT SLIDE",  295, 102.0f,  1.48f,  -0.64f,  0.00f,  0.26f, 1.36f, 1.08f, true},  // GRIND_NOSEBLUNT
    {"DARKSLIDE",        350, 120.0f,  0.12f,   0.00f,  PI,     0.00f, 1.44f, 1.12f, true}   // GRIND_DARKSLIDE
};

static const LipSpec kLipSpecs[] = {
    {"",                  0,   0.0f,  0.00f,  0.00f, 1.00f}, // LIP_NONE
    {"ROCK TO FAKIE",   210, 175.0f,  0.00f,  0.10f, 0.95f}, // LIP_ROCK_TO_FAKIE
    {"AXLE STALL",      220, 185.0f,  1.57f,  0.00f, 0.92f}, // LIP_AXLE_STALL
    {"TAIL STALL",      230, 195.0f,  0.00f,  0.55f, 1.05f}, // LIP_TAIL_STALL
    {"NOSE STALL",      240, 200.0f,  0.00f, -0.55f, 1.08f}, // LIP_NOSE_STALL
    {"BLUNT TO FAKIE",  300, 240.0f,  0.00f,  0.75f, 1.25f}, // LIP_BLUNT_TO_FAKIE
    {"NOSEBLUNT STALL", 310, 245.0f,  0.00f, -0.75f, 1.28f}, // LIP_NOSEBLUNT_STALL
    {"DISASTER",        280, 225.0f,  3.14f,  0.12f, 1.15f}, // LIP_DISASTER
    {"INVERT HANDPLANT",380, 290.0f,  1.57f,  0.30f, 1.20f}  // LIP_HANDPLANT
};

const FlipSpec& getFlipSpec(FlipKind k) {
    int i = (int)k;
    if (i < 0 || i >= (int)(sizeof(kFlipSpecs) / sizeof(kFlipSpecs[0]))) return kFlipSpecs[0];
    return kFlipSpecs[i];
}

const GrabSpec& getGrabSpec(GrabKind k) {
    int i = (int)k;
    if (i < 0 || i >= (int)(sizeof(kGrabSpecs) / sizeof(kGrabSpecs[0]))) return kGrabSpecs[0];
    return kGrabSpecs[i];
}

const GrindSpec& getGrindSpec(GrindKind k) {
    int i = (int)k;
    if (i < 0 || i >= (int)(sizeof(kGrindSpecs) / sizeof(kGrindSpecs[0]))) return kGrindSpecs[0];
    return kGrindSpecs[i];
}

const LipSpec& getLipSpec(LipKind k) {
    int i = (int)k;
    if (i < 0 || i >= (int)(sizeof(kLipSpecs) / sizeof(kLipSpecs[0]))) return kLipSpecs[0];
    return kLipSpecs[i];
}

GrabKind classifyGrab(bool grabL, bool grabR, const Vec2& dir) {
    if (!grabL && !grabR) return GRAB_NONE;
    bool up    = dir.y >  0.45f;
    bool down  = dir.y < -0.45f;
    bool left  = dir.x < -0.45f;
    bool right = dir.x >  0.45f;

    if (grabL && grabR) {
        if (up)    return GRAB_CHRIST_AIR;
        if (down)  return GRAB_SUPERDUDE;
        if (left)  return GRAB_ONE_FOOT;
        if (right) return GRAB_NO_FOOT;
        return GRAB_ROCKET;
    }
    if (grabR) {
        if (up)    return GRAB_NOSE;
        if (down)  return GRAB_TAIL;
        if (left)  return GRAB_STALEFISH;
        if (right) return GRAB_BENIHANA;
        return GRAB_INDY;
    }
    // grabL
    if (up)    return GRAB_MUTE;
    if (down)  return GRAB_JAPAN;
    if (left)  return GRAB_METHOD;
    if (right) return GRAB_SEATBELT;
    return GRAB_MELON;
}

GrindKind classifyGrind(float absAlign, bool frontside, const Vec2& tilt, bool darkcatch, bool crossedEdge) {
    if (darkcatch) return GRIND_DARKSLIDE;

    // Perpendicular deck slides
    if (absAlign < 0.56f) {
        if (tilt.y > 0.55f)  return GRIND_NOSEBLUNT;
        if (tilt.y < -0.55f) return GRIND_BLUNTSLIDE;
        if (tilt.y > 0.25f)  return GRIND_NOSESLIDE;
        if (tilt.y < -0.25f) return GRIND_TAILSLIDE;
        return crossedEdge ? GRIND_LIPSLIDE : GRIND_BOARDSLIDE;
    }

    // Parallel truck grinds
    bool noseTilt = tilt.y >  0.30f;
    bool tailTilt = tilt.y < -0.30f;
    bool sideTilt = std::fabs(tilt.x) > 0.35f;

    if (noseTilt && sideTilt) {
        return (frontside ? (tilt.x > 0.0f) : (tilt.x < 0.0f)) ? GRIND_OVERCROOK : GRIND_CROOKED;
    }
    if (tailTilt && sideTilt) {
        if (std::fabs(tilt.x) > 0.72f) return GRIND_SALAD;
        return (frontside ? (tilt.x < 0.0f) : (tilt.x > 0.0f)) ? GRIND_SMITH : GRIND_FEEBLE;
    }
    if (tailTilt) return GRIND_50;
    if (noseTilt) return GRIND_NOSEGRIND;
    if (std::fabs(tilt.x) > 0.65f) return frontside ? GRIND_CROOKED : GRIND_SMITH;
    return GRIND_5050;
}

LipKind classifyLip(bool grabbing, const Vec2& tilt, float airSpinDeg) {
    if (grabbing) return LIP_HANDPLANT;
    if (std::fabs(airSpinDeg) >= 135.0f) return LIP_DISASTER;
    if (tilt.y < -0.55f) return LIP_BLUNT_TO_FAKIE;
    if (tilt.y >  0.55f) return LIP_NOSEBLUNT_STALL;
    if (tilt.y < -0.25f) return LIP_TAIL_STALL;
    if (tilt.y >  0.25f) return LIP_NOSE_STALL;
    if (std::fabs(tilt.x) > 0.45f) return LIP_AXLE_STALL;
    return LIP_ROCK_TO_FAKIE;
}

std::string formatFlipCallout(FlipKind k, bool isSwitch, bool isFakie, bool isNollie,
                              int spinDeg, bool frontside, bool darkcatch) {
    std::string out;
    if (spinDeg >= 180) {
        out += frontside ? "FS " : "BS ";
        out += std::to_string(spinDeg) + " ";
    }
    if (k == FLIP_OLLIE) {
        if (isFakie) out += "FAKIE OLLIE";
        else if (isSwitch) out += "SWITCH OLLIE";
        else out += "OLLIE";
    } else if (k == FLIP_NOLLIE) {
        if (isFakie) out += "FAKIE OLLIE";
        else if (isSwitch) out += "SWITCH NOLLIE";
        else out += "NOLLIE";
    } else {
        if (isFakie) out += "FAKIE ";
        else if (isNollie && isSwitch) out += "SWITCH NOLLIE ";
        else if (isNollie) out += "NOLLIE ";
        else if (isSwitch) out += "SWITCH ";
        out += getFlipSpec(k).name;
    }
    if (darkcatch) out += " DARKCATCH";
    return out;
}

std::string formatGrindCallout(GrindKind k, bool isSwitch, bool frontside) {
    if (k == GRIND_NONE) return {};
    if (k == GRIND_DARKSLIDE) return isSwitch ? "SWITCH DARKSLIDE" : "DARKSLIDE";
    std::string out = frontside ? "FS " : "BS ";
    if (isSwitch) out += "SWITCH ";
    out += getGrindSpec(k).name;
    return out;
}

std::string formatGrabCallout(GrabKind k, int spinDeg, bool frontside) {
    if (k == GRAB_NONE) return {};
    std::string out;
    if (spinDeg >= 180) {
        out += frontside ? "FS " : "BS ";
        out += std::to_string(spinDeg) + " ";
    }
    out += getGrabSpec(k).name;
    return out;
}

std::string formatManualCallout(bool noseManual, bool isSwitch, bool isFakie) {
    std::string out;
    if (isFakie) out += "FAKIE ";
    else if (isSwitch) out += "SWITCH ";
    out += noseManual ? "NOSE MANUAL" : "MANUAL";
    return out;
}

// ---- LineTracker ----

void LineTracker::resetAll() {
    m_lineScore = 0;
    m_livePtsAcc = 0.0f;
    m_totalScore = 0;
    m_bestLine = 0;
    m_lastBanked = 0;
    m_mult = 1;
    m_flowProgress = 0.0f;
    m_comboTimer = 0.0f;
    m_currentTrick.clear();
    m_currentTrickTimer = 0.0f;
    m_gapBanner.clear();
    m_gapBannerTimer = 0.0f;
    m_feed.clear();
    m_repCounts.clear();
}

bool LineTracker::advanceFlow(float amount) {
    if (m_mult >= 5) {
        m_flowProgress = 1.0f;
        return false;
    }
    m_flowProgress += amount;
    if (m_flowProgress >= 1.0f) {
        m_flowProgress -= 1.0f;
        m_mult = std::min(m_mult + 1, 5);
        return true;
    }
    return false;
}

bool LineTracker::recordTrick(const std::string& fullName, const std::string& baseKey, int rawPoints, bool isGap) {
    if (rawPoints <= 0) return false;

    int& rep = m_repCounts[baseKey];
    rep++;
    float decay = 1.0f;
    bool stale = false;
    if (!isGap) {
        if (rep == 2) decay = 0.75f;
        else if (rep == 3) { decay = 0.50f; stale = true; }
        else if (rep >= 4) { decay = 0.25f; stale = true; }
    }

    int awarded = std::max(25, (int)std::round(rawPoints * decay) * m_mult);
    m_lineScore += awarded;
    m_comboTimer = COMBO_MAX;

    if (isGap) {
        m_gapBanner = fullName + " +" + std::to_string(awarded);
        m_gapBannerTimer = 2.6f;
    } else {
        m_currentTrick = fullName;
        m_currentTrickTimer = 2.2f;
    }

    TrickFeedItem item;
    item.name = fullName;
    item.points = awarded;
    item.age = 0.0f;
    item.isGap = isGap;
    item.isStale = stale;
    m_feed.push_back(item);
    while ((int)m_feed.size() > MAX_FEED) {
        m_feed.erase(m_feed.begin());
    }

    float flowGain = isGap ? 0.55f : (stale ? 0.08f : clampf(rawPoints / 950.0f, 0.16f, 0.55f));
    return advanceFlow(flowGain);
}

void LineTracker::addLivePoints(float pts) {
    if (pts <= 0.0f) return;
    m_livePtsAcc += pts * (float)m_mult;
    if (m_livePtsAcc >= 10.0f) {
        int whole = (int)m_livePtsAcc;
        m_lineScore += whole;
        m_livePtsAcc -= (float)whole;
    }
    m_comboTimer = COMBO_MAX;
}

bool LineTracker::onCleanLanding(bool landBonus) {
    if (m_livePtsAcc >= 1.0f) {
        int whole = (int)m_livePtsAcc;
        m_lineScore += whole;
        m_livePtsAcc -= (float)whole;
    }
    if (m_lineScore > 0) {
        m_comboTimer = COMBO_MAX;
        if (landBonus) return advanceFlow(0.18f);
    }
    return false;
}

bool LineTracker::update(float dt, bool keepAlive) {
    if (m_currentTrickTimer > 0.0f) {
        m_currentTrickTimer = std::max(0.0f, m_currentTrickTimer - dt);
        if (m_currentTrickTimer <= 0.0f) m_currentTrick.clear();
    }
    m_landingQualityTimer = std::max(0.0f, m_landingQualityTimer - dt);
    if (m_gapBannerTimer > 0.0f) {
        m_gapBannerTimer = std::max(0.0f, m_gapBannerTimer - dt);
        if (m_gapBannerTimer <= 0.0f) m_gapBanner.clear();
    }
    for (auto& f : m_feed) f.age += dt;
    while (!m_feed.empty() && m_feed.front().age > 6.5f) {
        m_feed.erase(m_feed.begin());
    }

    bool banked = false;
    if (m_lineScore > 0 || m_livePtsAcc >= 1.0f) {
        if (keepAlive) {
            m_comboTimer = COMBO_MAX;
        } else {
            m_comboTimer -= dt;
            if (m_comboTimer <= 0.0f) {
                banked = (bankNow() > 0);
            }
        }
    }
    return banked;
}

int LineTracker::bankNow() {
    int finalLine = m_lineScore + (int)m_livePtsAcc;
    if (finalLine <= 0) return 0;
    m_totalScore += finalLine;
    if (finalLine > m_bestLine) m_bestLine = finalLine;
    m_lastBanked = finalLine;
    m_lineScore = 0;
    m_livePtsAcc = 0.0f;
    m_mult = 1;
    m_flowProgress = 0.0f;
    m_comboTimer = 0.0f;
    m_repCounts.clear();
    return finalLine;
}

void LineTracker::onBail() {
    m_lineScore = 0;
    m_livePtsAcc = 0.0f;
    m_mult = 1;
    m_flowProgress = 0.0f;
    m_comboTimer = 0.0f;
    m_repCounts.clear();
    m_feed.clear();
}

void LineTracker::setNotice(const std::string& msg, float duration) {
    m_currentTrick = msg;
    m_currentTrickTimer = duration;
}
