// In-game overlay implementation.
#include "hud.h"
#include "menu.h"
#include "replay.h"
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
    // 1 px = 0.5 m over the 800 x 640 m world, read from the surface the wheels roll on
    constexpr int W = 1600, H = 1280;
    constexpr float M = 0.5f;
    std::vector<float> ys((size_t)W * H);
    std::vector<uint8_t> kind((size_t)W * H); // 0 ground 1 water 2 curved 3 road 4 wood 5 roof 6 low top
    for (int j = 0; j < H; j++) {
        for (int i = 0; i < W; i++) {
            const SupportInfo s = world.supportInfo(World::WORLD_MIN_X + (i + 0.5f) * M, World::WORLD_MIN_Z + (j + 0.5f) * M, 70.0f);
            const size_t k = (size_t)j * W + i;
            ys[k] = s.y;
            uint8_t c = 0;
            if (s.y < -0.5f && !s.onBowl && !s.onRamp) c = 1;
            else if (s.onBowl || (s.onRamp && s.normal.y < 0.97f)) c = 2;
            else if (s.surf == SURF_ASPHALT) c = 3;
            else if (s.y > 5.5f && !s.onRamp) c = 5;
            else if (s.surf == SURF_WOOD) c = 4;
            kind[k] = c;
        }
    }
    auto at = [&](int i, int j) { return (size_t)std::clamp(j, 0, H - 1) * W + std::clamp(i, 0, W - 1); };
    const Vec3 base[7] = {{0.880f, 0.855f, 0.795f}, {0.205f, 0.385f, 0.425f}, {0.955f, 0.715f, 0.130f}, {0.640f, 0.625f, 0.590f},
                          {0.830f, 0.650f, 0.420f}, {0.440f, 0.425f, 0.400f}, {0.93f, 0.91f, 0.86f}};
    std::vector<unsigned char> px((size_t)W * H * 4);
    for (int j = 0; j < H; j++) {
        for (int i = 0; i < W; i++) {
            const size_t k = at(i, j);
            Vec3 c = base[kind[k]];
            // Relief lit from the north-west
            const float slope = (ys[at(i - 1, j - 1)] - ys[at(i + 1, j + 1)]);
            c = c * (1.0f - clampf(slope * (kind[k] == 2 ? 0.16f : 0.10f), -0.20f, 0.26f));
            // Things that stand up throw a short shadow and get an outline
            float shade = 0.0f;
            for (int d = 1; d <= 7; d++) {
                const float up = ys[at(i - d, j - d)] - ys[k];
                if (up > d * 0.30f && kind[at(i - d, j - d)] != 1) shade = std::max(shade, clampf(up / 5.0f, 0.15f, 0.40f));
            }
            c = c * (1.0f - shade);
            const float e = std::max(std::fabs(ys[at(i + 1, j)] - ys[k]), std::fabs(ys[at(i, j + 1)] - ys[k]));
            if (e > 0.12f && kind[k] != 2 && kind[k] != 1) c = c * (e > 2.0f ? 0.45f : 0.72f);
            // Shoreline: light rim, then depth
            if (kind[k] == 1) {
                int near = 9;
                for (int d = 1; d < 9 && near == 9; d++)
                    if (kind[at(i - d, j)] != 1 || kind[at(i + d, j)] != 1 || kind[at(i, j - d)] != 1 || kind[at(i, j + d)] != 1) near = d;
                c = (near <= 2) ? Vec3(0.62f, 0.73f, 0.73f) : c * (1.0f + (9 - near) * 0.022f);
            }
            unsigned char* p = &px[k * 4];
            p[0] = (unsigned char)(clampf(c.x, 0, 1) * 255.0f);
            p[1] = (unsigned char)(clampf(c.y, 0, 1) * 255.0f);
            p[2] = (unsigned char)(clampf(c.z, 0, 1) * 255.0f);
            p[3] = 255;
        }
    }
    // Rails, ledges and coping as fine lines
    for (const GrindEdge& e : world.edges()) {
        const float len = e.a.dist(e.b);
        const int n = std::max(1, (int)(len / 0.35f));
        const Vec3 ink = (e.type == EDGE_RAIL) ? BRICK : INK;
        for (int s = 0; s <= n; s++) {
            const Vec3 q = e.a.lerp(e.b, (float)s / n);
            const int i = (int)((q.x - World::WORLD_MIN_X) / M), j = (int)((q.z - World::WORLD_MIN_Z) / M);
            if (i < 0 || j < 0 || i >= W || j >= H) continue;
            unsigned char* p = &px[at(i, j) * 4];
            const float f = (e.type == EDGE_RAIL) ? 0.85f : 0.45f;
            p[0] = (unsigned char)lerpf(p[0], ink.x * 255.0f, f);
            p[1] = (unsigned char)lerpf(p[1], ink.y * 255.0f, f);
            p[2] = (unsigned char)lerpf(p[2], ink.z * 255.0f, f);
        }
    }
    mapTex_ = Texture::createRGBA(W, H, px.data(), true, true, false);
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
        if (settings.gameplay.showMinimap && !t.slamClinicActive) drawMiniMap(t);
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

// ---- Replay: letterbox, timeline made of kerb paint, keys ----

void Hud::drawReplay(const Replay& r, int w, int h, float dt) {
    if (!ready_ || w <= 0 || h <= 0) return;
    time_ += dt;
    w_ = (float)w; h_ = (float)h; u_ = scaleFor(w, h); m_ = 30.0f * u_;
    qb_.begin(w, h);
    const float bar = 58.0f * u_;
    qb_.rect(0, 0, w_, bar * 0.72f, col(INK));
    qb_.rect(0, h_ - bar, w_, bar, col(INK));

    const float x = m_, y = h_ - bar + 14.0f * u_, bw = w_ - m_ * 2.0f, bh = 8.0f * u_;
    qb_.rect(x, y, bw, bh, col(INK_2));
    if (r.position() > 0.002f) curbStripes(qb_, x, y, bw * r.position(), bh, 18.0f * u_, col(CURB), col(BONE_2 * 0.25f));
    qb_.rect(x + bw * r.position() - 2.0f * u_, y - 5.0f * u_, 4.0f * u_, bh + 10.0f * u_, col(BONE));

    char b[64];
    const float ty = y + bh + 9.0f * u_, sz = 15.0f * u_;
    std::snprintf(b, sizeof(b), "%.1f / %.1f s", r.seconds(), r.length());
    fonts_.text.draw(qb_, x, ty, sz, col(BONE, 0.85f), b, false);
    fonts_.text.drawAligned(qb_, w_ * 0.5f, ty, sz, col(BONE, 0.62f),
        "A D  WIND     W S  SPEED     C  CAMERA     SPACE  PAUSE     ENTER  BACK", 1, false);
    if (r.speed() <= 0.0f) std::snprintf(b, sizeof(b), "PAUSED");
    else std::snprintf(b, sizeof(b), "%.0f %%", r.speed() * 100.0f);
    fonts_.text.drawAligned(qb_, x + bw, ty, sz, col(CURB), b, 2, false);

    fonts_.display.draw(qb_, x, 9.0f * u_, 26.0f * u_, col(BONE), "REPLAY", false);
    fonts_.display.drawAligned(qb_, x + bw, 9.0f * u_, 26.0f * u_, col(CURB), r.cameraName(), 2, false);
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
    if (t.districtBannerTimer <= 0.0f || !t.districtName[0]) {
        // The spot being skated: what it is, best line so far, what claims it
        if (t.streetSpotFade <= 0.01f || !t.streetSpot[0] || t.activeMode != 0 || t.slamClinicActive) return;
        const float a = t.streetSpotFade;
        const bool mine = t.streetSpotBest >= t.streetSpotTarget;
        const float x = m_ + 172.0f * u_, bw = 190.0f * u_;
        fonts_.display.draw(qb_, x, m_, 27.0f * u_, col(BONE, a), t.streetSpot, true);
        char b[24], g[24], line[80];
        commas(t.streetSpotBest, b, sizeof(b));
        commas(t.streetSpotTarget, g, sizeof(g));
        if (mine) std::snprintf(line, sizeof(line), "YOURS   BEST %s", b);
        else std::snprintf(line, sizeof(line), "BEST %s   CLAIM IT WITH %s", b, g);
        const float y = m_ + 33.0f * u_;
        qb_.rect(x, y, bw, 6.0f * u_, col(INK, 0.55f * a));
        const float done = clampf((float)std::max(t.streetSpotBest, t.lineScore) / (float)std::max(1, t.streetSpotTarget), 0.0f, 1.0f);
        if (done > 0.01f) curbStripes(qb_, x, y, bw * done, 6.0f * u_, 14.0f * u_, col(CURB, a), mine ? col(BRICK, a) : col(INK, a));
        fonts_.text.draw(qb_, x, y + 11.0f * u_, 14.0f * u_, col(BONE, 0.85f * a), line, true);
        return;
    }
    const float a = fade(t.districtBannerTimer, 0.6f);
    const float sz = 46.0f * u_;
    const float x = m_ + 172.0f * u_;
    curbStripes(qb_, x, m_ + 4.0f * u_, 10.0f * u_, 66.0f * u_, 18.0f * u_, col(CURB, a), col(INK, a));
    fonts_.display.draw(qb_, x + 22.0f * u_, m_, sz, col(BONE, a), t.districtName, true);
    fonts_.text.draw(qb_, x + 23.0f * u_, m_ + sz + 3.0f * u_, 16.0f * u_, col(BONE, 0.85f * a), t.districtSub, true);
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
    // Whatever the player already does counts, also out of order
    auto mark = [&](int n, bool ok) { if (ok) lessonMask_ |= 1u << n; };
    mark(0, t.speedKmh > 9.0f);
    mark(1, has(t.currentTrick, "OLLIE") || (t.state == S_AIR && t.airHeight > 0.35f));
    mark(2, has(t.currentTrick, "FLIP"));
    mark(3, t.state == S_MANUAL);
    for (const char* g : {"INDY", "MELON", "GRAB", "METHOD", "MUTE", "STALE", "JAPAN"}) mark(4, has(t.currentTrick, g));
    mark(5, t.state == S_GRIND);
    if ((lessonMask_ >> lesson_ & 1u) && lessonDone_ < 0.0f) {
        if (lessonAge_ < 0.8f) { lesson_++; return; } // never shown, no need to praise it
        lessonDone_ = 0.0f;
    }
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

// ---- Mini map: round, heading up, zooms out with speed ----

void Hud::drawMiniMap(const HudTelemetry& t) {
    if (!mapTex_.id) return;
    if (!mapInit_) { mapYaw_ = t.playerYaw; mapInit_ = true; }
    mapYaw_ = dampAngle(mapYaw_, t.playerYaw, 5.0f, dt_);
    mapSpan_ = dampf(mapSpan_, 78.0f + clampf(t.speedKmh * 1.5f, 0.0f, 90.0f), 1.6f, dt_); // metres across

    const float r = 72.0f * u_;
    const Vec2 c{m_ + r + 4.0f * u_, m_ + r + 4.0f * u_};
    const float cy = std::cos(mapYaw_), sy = std::sin(mapYaw_), scale = 2.0f * r / mapSpan_;
    // Screen offset <-> world offset: up on the map is where the skater is heading
    auto toScreen = [&](float dx, float dz) { return Vec2{(-dx * sy + dz * cy) * scale, -(dx * cy + dz * sy) * scale}; };
    auto uvAt = [&](Vec2 o) {
        const float right = o.x / scale, fwd = -o.y / scale;
        return Vec2{(t.playerX + fwd * cy - right * sy - World::WORLD_MIN_X) / 800.0f, (t.playerZ + fwd * sy + right * cy - World::WORLD_MIN_Z) / 640.0f};
    };

    qb_.circle({c.x + 2.0f * u_, c.y + 4.0f * u_}, r + 5.0f * u_, col(INK, 0.35f), 56);
    qb_.circle(c, r + 4.0f * u_, col(INK), 56);
    qb_.setTexture(mapTex_.id, false);
    constexpr int SEG = 56;
    const Vec2 uc = uvAt({0, 0});
    auto vert = [&](Vec2 o, Vec2 uv) { qb_.verts.push_back({c.x + o.x, c.y + o.y, 1, 1, 1, 1, uv.x, uv.y}); };
    for (int i = 0; i < SEG; i++) {
        const float a0 = (float)i / SEG * TAU, a1 = (float)(i + 1) / SEG * TAU;
        const Vec2 o0{std::cos(a0) * r, std::sin(a0) * r}, o1{std::cos(a1) * r, std::sin(a1) * r};
        vert({0, 0}, uc);
        vert(o0, uvAt(o0));
        vert(o1, uvAt(o1));
    }

    // What is around: skaters, cars, hidden decks. Marker and race gate stay pinned to the rim.
    for (const auto& s : t.spotMarks) { // small kerb squares, filled once claimed
        const Vec2 o = toScreen(s.x - t.playerX, s.z - t.playerZ);
        if (o.len() > r - 7.0f * u_) continue;
        const Vec2 p = c + o;
        const float k = 3.6f * u_;
        qb_.rect(p.x - k, p.y - k, 2 * k, 2 * k, col(INK));
        qb_.rect(p.x - k * 0.62f, p.y - k * 0.62f, 1.24f * k, 1.24f * k, col(s.claimed ? BRICK : BONE_2));
    }
    for (int i = 0; i < t.blipCount; i++) {
        const MinimapBlip& b = t.blips[i];
        Vec2 o = toScreen(b.x - t.playerX, b.z - t.playerZ);
        const float d = o.len();
        const bool pin = b.kind == 3 || b.kind == 4;
        if (d > r - 5.0f * u_) {
            if (!pin) continue;
            o = o * ((r - 5.0f * u_) / d);
        }
        const Vec2 p = c + o;
        switch (b.kind) {
        case 0: qb_.circle(p, 3.6f * u_, col(INK), 12); qb_.circle(p, 2.4f * u_, col(BONE), 12); break;
        case 1: qb_.circle(p, 3.8f * u_, col(INK), 12); qb_.circle(p, 2.7f * u_, col(SEA), 12); break;
        case 2: break; // gaps are for finding
        case 6: {
            const float k = (5.0f + 1.2f * std::sin(time_ * 4.0f)) * u_;
            for (int q = 0; q < 2; q++) {
                const float s = q ? k * 0.68f : k;
                const Vec4 cc = q ? col(CURB) : col(INK);
                qb_.tri({p.x, p.y - s}, {p.x + s, p.y}, {p.x, p.y + s}, cc);
                qb_.tri({p.x, p.y - s}, {p.x, p.y + s}, {p.x - s, p.y}, cc);
            }
            break;
        }
        default: qb_.circle(p, 6.0f * u_, col(INK), 16); qb_.circle(p, 4.4f * u_, col(b.kind == 4 ? BRICK : CURB), 16); break;
        }
    }

    // Kerb-painted rim with a north mark
    for (int i = 0; i < 36; i++) {
        const float a0 = (float)i / 36 * TAU - mapYaw_, a1 = a0 + TAU / 72.0f;
        qb_.arc(c, r + 1.6f * u_, 3.6f * u_, a0, a1, col(CURB), 3);
    }
    const Vec2 n = toScreen(0.0f, -1.0f).normalized();
    const Vec2 np = c + n * (r + 2.0f * u_);
    qb_.circle(np, 9.5f * u_, col(INK), 20);
    fonts_.text.drawAligned(qb_, np.x, np.y - 6.6f * u_, 13.0f * u_, col(BONE), "N", 1, false);

    const float k = 1.0f * u_;
    qb_.tri({c.x, c.y - 11 * k}, {c.x + 8 * k, c.y + 8 * k}, {c.x - 8 * k, c.y + 8 * k}, col(INK));
    qb_.tri({c.x, c.y - 8 * k}, {c.x + 5.4f * k, c.y + 5.8f * k}, {c.x - 5.4f * k, c.y + 5.8f * k}, col(BRICK));
}

// ---- Full HUD: speed, stance ----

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

    if (s.graphics.showFps) {
        std::snprintf(b, sizeof(b), "%d FPS", (int)(t.fps + 0.5f));
        fonts_.text.drawAligned(qb_, w_ * 0.5f, 6.0f * u_, 13.0f * u_, col(BONE, 0.7f), b, 1, true);
    }
}
