// In-game overlay implementation.
#include "hud.h"
#include "menu.h"
#include "world.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace ui;

namespace {

struct Lesson {
    const char* title;
    const char* how;
    Gesture gesture;
};

const Lesson kLessons[] = {
    {"PUSH",         "Tap or hold W. A and D lean into a carve.", {"", "", 0, {}}},
    {"OLLIE",        "Pull the mouse back, then flick it straight forward.",
        {"", "", 3, {{0, 0}, {0, -1}, {0, 0.9f}}}},
    {"KICKFLIP",     "Pull back, then flick forward and to the left.",
        {"", "", 3, {{0, 0}, {0, -1}, {-0.75f, 0.65f}}}},
    {"MANUAL",       "While rolling, pull back only half way and hold it there.",
        {"", "", 2, {{0, 0}, {0, -0.42f}}}},
    {"GRAB",         "In the air, hold the left or right mouse button. Move the mouse to tweak.", {"", "", 0, {}}},
    {"GRIND",        "Ollie onto a ledge or rail. The mouse position picks the grind.", {"", "", 0, {}}},
};
constexpr int kLessonCount = (int)(sizeof(kLessons) / sizeof(kLessons[0]));

bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

float fade(float timer, float out) { return clampf(timer / out, 0.0f, 1.0f); }

void raceTime(float s, char* out, size_t cap) {
    const int m = (int)(s / 60.0f);
    std::snprintf(out, cap, "%d:%05.2f", m, s - m * 60.0f);
}

} // namespace

void Hud::init(const char* textFont, const char* displayFont) {
    qb_.init();
    fonts_.text.init(textFont, 40.0f);
    if (!fonts_.display.init(displayFont, 58.0f)) fonts_.display.init(textFont, 42.0f);
    ready_ = true;
}

void Hud::destroy() {
    if (!ready_) return;
    fonts_.text.destroy();
    fonts_.display.destroy();
    mapTex_.destroy();
    qb_.destroy();
    ready_ = false;
}

void Hud::buildMap(const World& world) {
    // 1 px = 2 m over the 800 x 640 m world
    constexpr int W = 400, H = 320;
    std::vector<unsigned char> px((size_t)W * H * 4);
    std::vector<float> ys((size_t)W * H);
    std::vector<SupportInfo> info((size_t)W * H);
    for (int j = 0; j < H; j++) {
        for (int i = 0; i < W; i++) {
            const float x = World::WORLD_MIN_X + (i + 0.5f) * 2.0f;
            const float z = World::WORLD_MIN_Z + (j + 0.5f) * 2.0f;
            info[(size_t)j * W + i] = world.supportInfo(x, z, 70.0f);
            ys[(size_t)j * W + i] = info[(size_t)j * W + i].y;
        }
    }
    auto yAt = [&](int i, int j) { return ys[(size_t)std::clamp(j, 0, H - 1) * W + std::clamp(i, 0, W - 1)]; };
    for (int j = 0; j < H; j++) {
        for (int i = 0; i < W; i++) {
            const SupportInfo& s = info[(size_t)j * W + i];
            const float y = s.y;
            Vec3 c = BONE_2;
            if (y < -0.5f && !s.onBowl && !s.onRamp) c = SEA * 0.85f;
            else if (s.onBowl || (s.onRamp && s.normal.y < 0.97f)) c = CURB;
            else if (s.surf == SURF_ASPHALT) c = {0.56f, 0.545f, 0.515f};
            else if (s.surf == SURF_GRASS)   c = {0.70f, 0.71f, 0.56f};
            else if (s.surf == SURF_WOOD)    c = {0.80f, 0.60f, 0.36f};
            // Relief from the height difference towards the light, tall solids read as buildings
            const float slope = clampf((yAt(i - 1, j - 1) - yAt(i + 1, j + 1)) * 0.05f, -0.24f, 0.24f);
            const bool building = y > 5.5f && s.normal.y > 0.99f && !s.onRamp;
            if (building) c = c * 0.62f + INK * 0.20f;
            c = c * (1.0f - slope);
            unsigned char* p = &px[((size_t)j * W + i) * 4];
            p[0] = (unsigned char)(clampf(c.x, 0, 1) * 255.0f);
            p[1] = (unsigned char)(clampf(c.y, 0, 1) * 255.0f);
            p[2] = (unsigned char)(clampf(c.z, 0, 1) * 255.0f);
            p[3] = 255;
        }
    }
    mapTex_ = Texture::createRGBA(W, H, px.data(), false, true, false);
}

void Hud::draw(const HudTelemetry& t, const GameSettings& settings, PauseMenu* menu, int w, int h, float dt) {
    if (!ready_ || w <= 0 || h <= 0) return;
    dt_ = clampf(dt, 0.0f, 3.0f);
    time_ += dt_;
    w_ = (float)w;
    h_ = (float)h;
    u_ = scaleFor(w, h);
    m_ = 30.0f * u_;

    qb_.begin(w, h);
    if (menu && menu->isOpen()) {
        menu->draw(qb_, t, settings, mapTex_.id, w, h, dt_);
        qb_.flush();
        return;
    }

    if (settings.gameplay.hudMode > 0 || t.dropperActive || t.activeMode != 0) {
        if (settings.gameplay.hudMode == 2) drawFullExtras(t, settings);
        drawPlace(t);
        drawMode(t);
        drawNotices(t);
        if (t.slamClinicActive) {
            drawSlam(t);
        } else {
            slamAge_ = 0.0f;
            drawLine(t, settings);
            drawBalance(t);
            drawFlickPad(t, settings);
        }
        drawPrompts(t);
        if (settings.gameplay.showWhisperHints && t.activeMode == 0) drawLessons(t, settings);
    }
    qb_.flush();
}

// ---- Bottom left: the running line ----

void Hud::drawLine(const HudTelemetry& t, const GameSettings& s) {
    if (!t.currentTrick.empty() && std::strcmp(t.currentTrick.c_str(), trick_) != 0) {
        std::snprintf(trick_, sizeof(trick_), "%s", t.currentTrick.c_str());
        trickAge_ = 0.0f;
    }
    trickAge_ += dt_;
    if (t.mult > lastMult_) multPulse_ = 1.0f;
    lastMult_ = t.mult;
    multPulse_ = std::max(0.0f, multPulse_ - dt_ * 3.0f);

    const bool live = t.lineScore > 0 || t.currentTrickTimer > 0.0f;
    lineAlpha_ = dampf(lineAlpha_, live ? 1.0f : 0.0f, live ? 16.0f : 4.0f, dt_);
    if (lineAlpha_ < 0.02f) { shownScore_ = 0.0f; return; }
    shownScore_ = (t.lineScore > 0) ? dampf(shownScore_, (float)t.lineScore, 11.0f, dt_) : shownScore_;

    const float a = lineAlpha_;
    const float base = h_ - m_;
    float y = base;

    // Time left in the line: kerb paint that gets eaten up
    if (t.lineScore > 0) {
        const float full = 230.0f * u_;
        const float left = full * clampf(t.comboTimer / std::max(t.comboMax, 0.1f), 0.0f, 1.0f);
        y -= 6.0f * u_;
        qb_.rect(m_, y, full, 6.0f * u_, col(INK, 0.45f * a));
        if (left > 1.0f) curbStripes(qb_, m_, y, left, 6.0f * u_, 16.0f * u_, col(CURB, a), col(INK, a));
        y -= 8.0f * u_;

        char num[24];
        commas((int)(shownScore_ + 0.5f), num, sizeof(num));
        const float sz = 25.0f * u_;
        y -= sz;
        fonts_.text.draw(qb_, m_, y, sz, col(BONE, a), num, true);
        if (t.mult > 1) {
            char mu[16];
            std::snprintf(mu, sizeof(mu), "x%d", t.mult);
            const float ms = sz * (0.82f + 0.25f * multPulse_);
            chip(qb_, fonts_.text, m_ + fonts_.text.measure(num, sz) + 12.0f * u_, y + 1.0f * u_, ms, mu,
                 col(CURB, a), col(INK, a), 0.35f, 0.08f);
        }
        y -= 4.0f * u_;
    }

    // Trick name slides in from the edge
    if (t.currentTrickTimer > 0.0f && trick_[0]) {
        const float in = 1.0f - std::exp(-trickAge_ * 15.0f);
        const float out = fade(t.currentTrickTimer, 0.35f);
        const float sz = fit(fonts_.display, trick_, 58.0f * u_, w_ * 0.52f);
        y -= sz * 0.98f;
        const float x = m_ - (1.0f - in) * 46.0f * u_;
        fonts_.display.draw(qb_, x, y, sz, col(BONE, a * in * out), trick_, true);
        if (t.landingQualityTimer > 0.0f && !t.landingQuality.empty()) {
            const bool sketchy = t.landingQuality == "SKETCHY";
            const float qa = fade(t.landingQualityTimer, 0.3f) * a;
            chip(qb_, fonts_.text, x + fonts_.display.measure(trick_, sz) + 14.0f * u_, y + sz * 0.38f, 15.0f * u_,
                 t.landingQuality.c_str(), col(sketchy ? BRICK : CURB, qa), col(sketchy ? BONE : INK, qa));
        }
        y -= 4.0f * u_;
    }

    // What the line consists of so far
    if (s.gameplay.showTrickFeed && t.feed.size() > 1) {
        char buf[240];
        size_t o = 0;
        const size_t first = t.feed.size() > 5 ? t.feed.size() - 5 : 0;
        for (size_t i = first; i + 1 < t.feed.size() && o + 48 < sizeof(buf); i++) {
            o += (size_t)std::snprintf(buf + o, sizeof(buf) - o, "%s%s", o ? "  /  " : "", t.feed[i].name.c_str());
        }
        if (o) {
            const float sz = 15.0f * u_;
            y -= sz + 2.0f * u_;
            fonts_.text.draw(qb_, m_, y, sz, col(BONE, 0.72f * a), buf, true);
        }
    }
}

// ---- Bottom right: what the hand is doing ----

void Hud::drawFlickPad(const HudTelemetry& t, const GameSettings& s) {
    const bool on = s.gameplay.showFlickAnalyzer && !t.onFoot && !t.dropperActive;
    const bool busy = t.flickActive && (t.flickStick.len() > 0.08f || t.flickTrailCount > 2);
    const float want = !on ? 0.0f : (busy ? 1.0f : (s.gameplay.hudMode == 2 ? 0.45f : 0.0f));
    padAlpha_ = dampf(padAlpha_, want, want > padAlpha_ ? 18.0f : 3.0f, dt_);
    if (padAlpha_ < 0.02f) return;

    const float a = padAlpha_, r = 40.0f * u_;
    const Vec2 c{w_ - m_ - r, h_ - m_ - r};
    qb_.circle(c, r, col(INK, 0.42f * a), 40);
    qb_.arc(c, r, 1.6f * u_, 0.0f, TAU, col(BONE, 0.55f * a), 40);
    qb_.line({c.x - r * 0.12f, c.y}, {c.x + r * 0.12f, c.y}, 1.2f * u_, col(BONE, 0.4f * a));
    qb_.line({c.x, c.y - r * 0.12f}, {c.x, c.y + r * 0.12f}, 1.2f * u_, col(BONE, 0.4f * a));

    // Weight on tail or nose fills the matching side of the rim
    if (t.crouchLoad > 0.02f) {
        const float mid = t.nollieLoad ? -PI * 0.5f : PI * 0.5f;
        const float half = 0.95f * t.crouchLoad;
        qb_.arc(c, r + 5.0f * u_, 4.0f * u_, mid - half, mid + half, col(CURB, a), 20);
    }
    const float k = r * 0.86f;
    for (int i = 1; i < t.flickTrailCount; i++) {
        const float f = (float)i / (float)std::max(1, t.flickTrailCount - 1);
        const Vec2 p = t.flickTrail[i - 1], q = t.flickTrail[i];
        qb_.line({c.x + p.x * k, c.y - p.y * k}, {c.x + q.x * k, c.y - q.y * k},
                 (1.5f + 3.0f * f) * u_, col(CURB, a * f));
    }
    qb_.circle({c.x + t.flickStick.x * k, c.y - t.flickStick.y * k}, 5.5f * u_, col(BONE, a), 18);
}

// ---- Top left: where am I ----

void Hud::drawPlace(const HudTelemetry& t) {
    if (t.districtBannerTimer <= 0.0f || !t.districtName[0]) return;
    const float a = fade(t.districtBannerTimer, 0.6f);
    const float sz = 46.0f * u_;
    curbStripes(qb_, m_, m_ + 4.0f * u_, 10.0f * u_, 66.0f * u_, 18.0f * u_, col(CURB, a), col(INK, a));
    fonts_.display.draw(qb_, m_ + 22.0f * u_, m_, sz, col(BONE, a), t.districtName, true);
    fonts_.text.draw(qb_, m_ + 23.0f * u_, m_ + sz + 3.0f * u_, 16.0f * u_, col(BONE, 0.85f * a), t.districtSub, true);
}

// ---- Top centre: running challenge ----

void Hud::drawMode(const HudTelemetry& t) {
    if (t.activeMode == 0) return;
    char big[48] = "", small[80] = "";
    if (t.activeMode == 1) {
        std::snprintf(big, sizeof(big), "%d", (int)std::ceil(std::max(0.0f, t.modeTimer)));
        char a[16], b[16];
        commas(t.spotBestScore, a, sizeof(a));
        commas(t.spotOwnTarget, b, sizeof(b));
        std::snprintf(small, sizeof(small), "BEST %s   TARGET %s", a, b);
    } else if (t.activeMode == 2) {
        raceTime(t.modeTimer, big, sizeof(big));
        std::snprintf(small, sizeof(small), "GATE %d OF %d", std::min(t.raceGate + 1, t.raceGateTotal), t.raceGateTotal);
    } else {
        std::snprintf(big, sizeof(big), "SLAM CLINIC");
        std::snprintf(small, sizeof(small), "THROW YOURSELF DOWN THE BIG RAMP");
    }
    const bool hurry = t.activeMode == 1 && t.modeTimer < 10.0f;
    const float sz = 60.0f * u_;
    fonts_.display.drawAligned(qb_, w_ * 0.5f, m_ * 0.6f, sz, col(hurry ? CURB : BONE), big, 1, true);
    fonts_.text.drawAligned(qb_, w_ * 0.5f, m_ * 0.6f + sz, 16.0f * u_, col(BONE, 0.85f), small, 1, true);
}

// ---- Upper centre: gaps, finds, claims. One at a time, printed on paper ----

void Hud::drawNotices(const HudTelemetry& t) {
    const char* text = nullptr;
    float timer = 0.0f;
    Vec3 tag = CURB;
    if (t.secretBannerTimer > 0.0f && t.secretBanner[0])            { text = t.secretBanner; timer = t.secretBannerTimer; tag = SEA; }
    else if (t.challengeBannerTimer > 0.0f && t.challengeBanner[0]) { text = t.challengeBanner; timer = t.challengeBannerTimer; tag = BRICK; }
    else if (t.gapBannerTimer > 0.0f && !t.gapBanner.empty())       { text = t.gapBanner.c_str(); timer = t.gapBannerTimer; }
    else if (t.milestoneTimer > 0.0f && t.milestoneBanner[0])       { text = t.milestoneBanner; timer = t.milestoneTimer; }

    if (text) {
        const float a = fade(timer, 0.35f);
        const float sz = fit(fonts_.text, text, 22.0f * u_, w_ * 0.6f);
        const float tw = fonts_.text.measure(text, sz);
        const float bw = tw + 52.0f * u_, bh = sz + 20.0f * u_;
        const float x = (w_ - bw) * 0.5f, y = h_ * (t.activeMode ? 0.20f : 0.13f);
        qb_.rect(x + 3.0f * u_, y + 4.0f * u_, bw, bh, col(INK, 0.35f * a));
        qb_.rect(x, y, bw, bh, col(BONE, 0.97f * a));
        curbStripes(qb_, x, y, 14.0f * u_, bh, 14.0f * u_, col(tag, a), col(INK, a));
        fonts_.text.draw(qb_, x + 28.0f * u_, y + 10.0f * u_, sz, col(INK, a), text, false);
    }

    if (t.radioBannerTimer > 0.0f && t.radioTrackName[0]) {
        const float a = fade(t.radioBannerTimer, 0.5f);
        fonts_.text.drawAligned(qb_, w_ - m_, m_, 13.0f * u_, col(CURB, a), "NOW PLAYING", 2, true);
        fonts_.text.drawAligned(qb_, w_ - m_, m_ + 16.0f * u_, 18.0f * u_, col(BONE, a), t.radioTrackName, 2, true);
    }
}

// ---- Centre bottom: things that need an answer ----

void Hud::drawPrompts(const HudTelemetry& t) {
    auto keyLine = [&](const char* key, const char* text, float y) {
        const float sz = 19.0f * u_;
        const float kw = fonts_.text.measure(key, sz) + sz * 0.9f;
        const float total = kw + 12.0f * u_ + fonts_.text.measure(text, sz);
        float x = (w_ - total) * 0.5f;
        chip(qb_, fonts_.text, x, y, sz, key, col(BONE), col(INK));
        fonts_.text.draw(qb_, x + kw + 12.0f * u_, y + sz * 0.18f, sz, col(BONE), text, true);
    };
    if (t.dropperActive) {
        char b[96];
        std::snprintf(b, sizeof(b), "%s   (%d PLACED)", t.dropperKindName, t.droppedPropCount);
        fonts_.display.drawAligned(qb_, w_ * 0.5f, h_ - m_ - 104.0f * u_, 44.0f * u_, col(BONE), b, 1, true);
        fonts_.text.drawAligned(qb_, w_ * 0.5f, h_ - m_ - 50.0f * u_, 17.0f * u_, col(BONE, 0.9f),
                                "[ ]  CHANGE     A D  TURN     ENTER  PLACE     X  CLEAR ALL     J  DONE", 1, true);
        return;
    }
    if (t.skitching)           keyLine("LET GO", "SLINGSHOT PAST", h_ - m_ - 60.0f * u_);
    else if (t.skitchPrompt)   keyLine("HOLD SHIFT", "GRAB THE BUMPER", h_ - m_ - 60.0f * u_);
    else if (t.slamClinicActive && slamAge_ > 1.2f) keyLine("SPACE", "GET UP", h_ - m_ - 34.0f * u_);
}

// ---- First steps ----

void Hud::drawLessons(const HudTelemetry& t, const GameSettings&) {
    if (lesson_ >= kLessonCount || t.dropperActive || t.onFoot || t.slamClinicActive) return;
    lessonAge_ += dt_;
    bool done = false;
    switch (lesson_) {
    case 0: done = t.speedKmh > 13.0f; break;
    case 1: done = has(t.currentTrick, "OLLIE") || (t.state == S_AIR && t.airHeight > 0.35f); break;
    case 2: done = has(t.currentTrick, "KICKFLIP") || has(t.currentTrick, "HEELFLIP"); break;
    case 3: done = t.state == S_MANUAL; break;
    case 4: for (const auto& f : t.feed) for (const char* g : {"INDY", "MELON", "GRAB", "METHOD", "MUTE", "STALE", "JAPAN"}) done |= has(f.name, g); break;
    case 5: done = t.state == S_GRIND; break;
    default: break;
    }
    if (done && lessonDone_ < 0.0f) lessonDone_ = 0.0f;
    if (lessonDone_ >= 0.0f) {
        lessonDone_ += dt_;
        if (lessonDone_ > 1.1f) {
            lesson_++;
            lessonDone_ = -1.0f;
            lessonAge_ = 0.0f;
            return;
        }
    }
    const Lesson& l = kLessons[lesson_];
    const float a = std::min(fade(lessonAge_ - 0.3f, 0.4f), lessonDone_ >= 0.0f ? fade(1.1f - lessonDone_, 0.4f) : 1.0f);
    if (a <= 0.01f) return;

    const bool pad = l.gesture.count > 0;
    const float hSz = 30.0f * u_, tSz = 16.0f * u_;
    const float textW = std::max(fonts_.display.measure(l.title, hSz), fonts_.text.measure(l.how, tSz));
    const float padW = pad ? 72.0f * u_ : 0.0f;
    const float bw = textW + padW + 44.0f * u_, bh = 74.0f * u_;
    const float x = w_ - m_ - bw, y = m_ + 44.0f * u_;
    qb_.rect(x, y, bw, bh, col(INK, 0.80f * a));
    curbStripes(qb_, x, y, 8.0f * u_, bh, 14.0f * u_, col(CURB, a), col(INK, a));
    if (pad) {
        const float cyc = std::fmod(time_, 1.6f);
        // The hand pulls back slowly and flicks fast
        const float pt = cyc < 0.7f ? 0.36f * smoothstep(0.0f, 0.7f, cyc)
                                    : 0.36f + 0.64f * smoothstep(0.80f, 0.98f, cyc);
        gesturePad(qb_, {x + 46.0f * u_, y + bh * 0.5f}, 27.0f * u_, l.gesture, pt,
                   col(BONE, 0.5f * a), col(CURB, 0.85f * a), col(BONE, a));
    }
    const float tx = x + 24.0f * u_ + padW;
    fonts_.display.draw(qb_, tx, y + 9.0f * u_, hSz, col(BONE, a), l.title, false);
    if (lessonDone_ >= 0.0f)
        chip(qb_, fonts_.text, tx + fonts_.display.measure(l.title, hSz) + 10.0f * u_, y + 15.0f * u_, 13.0f * u_, "GOT IT", col(CURB, a), col(INK, a));
    fonts_.text.draw(qb_, tx, y + 44.0f * u_, tSz, col(BONE, 0.88f * a), l.how, false);
}

// ---- Slam slip ----

void Hud::drawSlam(const HudTelemetry& t) {
    slamAge_ += dt_;
    const float in = 1.0f - std::exp(-std::max(0.0f, slamAge_ - 0.25f) * 9.0f);
    if (in <= 0.01f) return;
    const float bw = 268.0f * u_, bh = 218.0f * u_;
    const float x = w_ - (bw + m_) * in, y = h_ - m_ - bh;
    qb_.rect(x + 4.0f * u_, y + 5.0f * u_, bw, bh, col(INK, 0.35f));
    qb_.rect(x, y, bw, bh, col(BONE, 0.97f));
    curbStripes(qb_, x, y, bw, 10.0f * u_, 20.0f * u_, col(BRICK), col(INK));
    const char* reason = t.bailReason.empty() ? "SLAM" : t.bailReason.c_str();
    const float pad = 18.0f * u_;
    fonts_.display.draw(qb_, x + pad, y + 22.0f * u_, fit(fonts_.display, reason, 36.0f * u_, bw - pad * 2), col(INK), reason, false);

    float ry = y + 72.0f * u_;
    auto row = [&](const char* k, const char* v) {
        const float sz = 16.0f * u_;
        fonts_.text.draw(qb_, x + pad, ry, sz, col(STONE), k, false);
        fonts_.text.drawAligned(qb_, x + bw - pad, ry, sz, col(INK), v, 2, false);
        qb_.rect(x + pad, ry + sz + 4.0f * u_, bw - pad * 2, 1.0f, col(BONE_2));
        ry += 27.0f * u_;
    };
    char b[32];
    std::snprintf(b, sizeof(b), "%.1f m", t.fallDistance);   row("Drop", b);
    std::snprintf(b, sizeof(b), "%.0f g", t.peakGForce);     row("Hardest hit", b);
    std::snprintf(b, sizeof(b), "%d", t.brokenBones);        row("Breaks", b);
    commas(t.bailScore, b, sizeof(b));
    fonts_.display.draw(qb_, x + pad, ry + 6.0f * u_, 40.0f * u_, col(BRICK), b, false);
    fonts_.text.drawAligned(qb_, x + bw - pad, ry + 22.0f * u_, 14.0f * u_, col(STONE), t.homPoseName, 2, false);
}

// ---- Balance (only when "Full" balance is switched on) ----

void Hud::drawBalance(const HudTelemetry& t) {
    if (!t.showHorizontalBalance && !t.showVerticalBalance) return;
    const float bw = 190.0f * u_, y = h_ * 0.70f, x = (w_ - bw) * 0.5f;
    const float b = clampf(t.balance, -1.0f, 1.0f);
    qb_.rect(x, y, bw, 5.0f * u_, col(INK, 0.55f));
    qb_.rect(w_ * 0.5f - 1.0f * u_, y - 4.0f * u_, 2.0f * u_, 13.0f * u_, col(BONE, 0.8f));
    qb_.rect(w_ * 0.5f + b * bw * 0.5f - 4.0f * u_, y - 6.0f * u_, 8.0f * u_, 17.0f * u_, col(std::fabs(b) > 0.7f ? BRICK : CURB));
}

// ---- Full HUD: speed, stance, map ----

void Hud::drawFullExtras(const HudTelemetry& t, const GameSettings& s) {
    char b[48];
    const bool mph = s.gameplay.speedUnit == 1;
    std::snprintf(b, sizeof(b), "%d", (int)(t.speedKmh * (mph ? 0.6214f : 1.0f) + 0.5f));
    const float right = w_ - m_ - 98.0f * u_;
    if (!t.slamClinicActive) {
        fonts_.display.drawAligned(qb_, right, h_ - m_ - 56.0f * u_, 46.0f * u_, col(BONE), b, 2, true);
        const char* st = t.isFakie ? "FAKIE" : (t.isSwitch ? "SWITCH" : (t.baseStance == STANCE_GOOFY ? "GOOFY" : "REGULAR"));
        std::snprintf(b, sizeof(b), "%s   %s", mph ? "MPH" : "KM/H", st);
        fonts_.text.drawAligned(qb_, right, h_ - m_ - 13.0f * u_, 13.0f * u_, col(BONE, 0.8f), b, 2, true);
    }

    if (s.gameplay.showMinimap && mapTex_.id && t.districtBannerTimer <= 0.0f) {
        // North-up cut-out of the city map
        const float sz = 132.0f * u_, span = 180.0f; // metres across
        const float x = m_, y = m_;
        const float uC = (t.playerX - World::WORLD_MIN_X) / 800.0f, vC = (t.playerZ - World::WORLD_MIN_Z) / 640.0f;
        const float du = span * 0.5f / 800.0f, dv = span * 0.5f / 640.0f;
        qb_.rect(x - 3.0f * u_, y - 3.0f * u_, sz + 6.0f * u_, sz + 6.0f * u_, col(INK, 0.85f));
        qb_.setTexture(mapTex_.id, false);
        qb_.texturedRect(x, y, sz, sz, uC - du, vC - dv, uC + du, vC + dv, Vec4(1, 1, 1, 0.92f));
        const Vec2 c{x + sz * 0.5f, y + sz * 0.5f};
        for (int i = 0; i < t.blipCount; i++) {
            const MinimapBlip& bl = t.blips[i];
            const float px = (bl.x - t.playerX) / span * sz, py = (bl.z - t.playerZ) / span * sz;
            if (std::fabs(px) > sz * 0.48f || std::fabs(py) > sz * 0.48f) continue;
            const Vec3 k = bl.kind == 0 ? STONE : bl.kind == 1 ? SEA : bl.kind == 6 ? CURB : bl.kind == 4 ? BRICK : INK;
            qb_.circle({c.x + px, c.y + py}, (bl.kind == 2 ? 1.8f : 3.2f) * u_, col(k), 10);
        }
        const Vec2 f{std::cos(t.playerYaw), std::sin(t.playerYaw)}, r{-f.y, f.x};
        qb_.tri(c + f * 9.0f * u_, c - f * 6.0f * u_ + r * 6.0f * u_, c - f * 6.0f * u_ - r * 6.0f * u_, col(INK));
        qb_.tri(c + f * 6.5f * u_, c - f * 4.2f * u_ + r * 4.0f * u_, c - f * 4.2f * u_ - r * 4.0f * u_, col(BRICK));
    }
    if (s.graphics.showFps) {
        std::snprintf(b, sizeof(b), "%d FPS", (int)(t.fps + 0.5f));
        fonts_.text.drawAligned(qb_, w_ * 0.5f, 6.0f * u_, 13.0f * u_, col(BONE, 0.7f), b, 1, true);
    }
}
