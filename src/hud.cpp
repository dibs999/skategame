// Authentic EA Skate 3 Broadcast HUD renderer.
// Design language: EA Black Box minimal skate-video broadcast — condensed italic TrueType
// typography, warm Skate 3 gold (#F7B500), electric flow cyan (#38BDF8), soft smoky gradient
// fades, zero clunky sci-fi wireframe boxes, zero per-frame heap allocations.
#include "hud.h"
#include "menu.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

// ---- EA Skate 3 Broadcast Color Palette ----
static const Vec3 C_SMOKE_DARK {0.043f, 0.055f, 0.075f}; // #0B0E13
static const Vec3 C_SMOKE_MID  {0.078f, 0.096f, 0.125f}; // #141820
static const Vec3 C_WHITE      {0.965f, 0.973f, 0.985f}; // #F6F8FB
static const Vec3 C_SUB        {0.690f, 0.735f, 0.795f};
static const Vec3 C_DIM        {0.470f, 0.520f, 0.585f};
static const Vec3 C_GOLD       {0.969f, 0.710f, 0.000f}; // #F7B500 Signature Skate 3 Gold
static const Vec3 C_GOLD_HI    {1.000f, 0.835f, 0.280f};
static const Vec3 C_AMBER      {0.984f, 0.573f, 0.235f}; // #FB923C Nollie / caution
static const Vec3 C_CYAN       {0.220f, 0.741f, 0.973f}; // #38BDF8 Flow / Flick-It / Switch
static const Vec3 C_VIOLET     {0.655f, 0.545f, 0.980f}; // #A78BFA Fakie
static const Vec3 C_GREEN      {0.133f, 0.773f, 0.369f}; // #22C55E Sweet-spot / Owned / Healthy
static const Vec3 C_RED        {0.937f, 0.267f, 0.267f}; // #EF4444 Danger / Hall of Meat

inline Vec4 rgba(const Vec3& c, float a) { return Vec4(c.x, c.y, c.z, a); }

inline Vec3 lerp3(const Vec3& a, const Vec3& b, float t) {
    return a.lerp(b, clampf(t, 0.0f, 1.0f));
}

// Horizontal gradient quad (always calls ensureSolid first!)
inline void rectGradH(QuadBatch& qb, float x, float y, float w, float h,
                      const Vec4& leftCol, const Vec4& rightCol) {
    if (w <= 0.2f || h <= 0.2f) return;
    qb.ensureSolid();
    QuadVert2D v0{x,     y,     leftCol.x,  leftCol.y,  leftCol.z,  leftCol.w,  0.0f, 0.0f};
    QuadVert2D v1{x + w, y,     rightCol.x, rightCol.y, rightCol.z, rightCol.w, 0.0f, 0.0f};
    QuadVert2D v2{x + w, y + h, rightCol.x, rightCol.y, rightCol.z, rightCol.w, 0.0f, 0.0f};
    QuadVert2D v3{x,     y + h, leftCol.x,  leftCol.y,  leftCol.z,  leftCol.w,  0.0f, 0.0f};
    qb.verts.push_back(v0); qb.verts.push_back(v1); qb.verts.push_back(v2);
    qb.verts.push_back(v0); qb.verts.push_back(v2); qb.verts.push_back(v3);
}

// Soft center-heavy horizontal banner smoke (fades cleanly to transparent on both left & right)
inline void rectSmokeCenter(QuadBatch& qb, float x, float y, float w, float h,
                            const Vec3& col, float centerAlpha) {
    float wing = std::min(w * 0.26f, 64.0f);
    float midW = std::max(0.0f, w - wing * 2.0f);
    rectGradH(qb, x, y, wing, h, rgba(col, 0.0f), rgba(col, centerAlpha));
    if (midW > 0.5f) {
        qb.rect(x + wing, y, midW, h, rgba(col, centerAlpha));
    }
    rectGradH(qb, x + wing + midW, y, wing, h, rgba(col, centerAlpha), rgba(col, 0.0f));
}

// Slanted Skate 3 parallelogram pill
inline void drawSlantPill(QuadBatch& qb, float x, float y, float w, float h,
                          float skew, const Vec4& col) {
    Vec2 p0(x + skew, y);
    Vec2 p1(x + w, y);
    Vec2 p2(x + w - skew, y + h);
    Vec2 p3(x, y + h);
    qb.tri(p0, p1, p2, col);
    qb.tri(p0, p2, p3, col);
}

inline void drawCapsule(QuadBatch& qb, const Vec2& a, const Vec2& b, float radius, const Vec4& col) {
    qb.line(a, b, radius * 2.0f, col);
    qb.circle(a, radius, col, 14);
    qb.circle(b, radius, col, 14);
}

// Zero-allocation integer formatting with thousands commas ("12,450")
void formatScoreCommas(int value, char* out, size_t cap) {
    if (cap == 0) return;
    if (value < 0) value = 0;
    char raw[24];
    int n = std::snprintf(raw, sizeof(raw), "%d", value);
    if (n <= 0) { out[0] = '0'; if (cap > 1) out[1] = '\0'; return; }
    size_t pos = 0;
    for (int i = 0; i < n && pos + 1 < cap; ++i) {
        if (i > 0 && ((n - i) % 3 == 0) && pos + 2 < cap) {
            out[pos++] = ',';
        }
        out[pos++] = raw[i];
    }
    out[pos] = '\0';
}

// Zero-allocation stance prefix parser for trick feed rows
struct ParsedTrickRef {
    const char* badge = nullptr;
    Vec3 badgeCol = C_CYAN;
    const char* namePtr = "";
};

bool startsWithCI(const char* s, const char* prefix) {
    while (*prefix) {
        if (!*s) return false;
        if (std::toupper((unsigned char)*s) != std::toupper((unsigned char)*prefix)) return false;
        ++s; ++prefix;
    }
    return true;
}

ParsedTrickRef parseTrickStanceRef(const char* raw) {
    ParsedTrickRef out;
    if (!raw || !raw[0]) return out;
    if (startsWithCI(raw, "SWITCH ")) {
        out.badge = "SW"; out.badgeCol = C_CYAN; out.namePtr = raw + 7;
    } else if (startsWithCI(raw, "SW ")) {
        out.badge = "SW"; out.badgeCol = C_CYAN; out.namePtr = raw + 3;
    } else if (startsWithCI(raw, "FAKIE ")) {
        out.badge = "FK"; out.badgeCol = C_VIOLET; out.namePtr = raw + 6;
    } else if (startsWithCI(raw, "FK ")) {
        out.badge = "FK"; out.badgeCol = C_VIOLET; out.namePtr = raw + 3;
    } else if (startsWithCI(raw, "NOLLIE ")) {
        out.badge = "NL"; out.badgeCol = C_AMBER; out.namePtr = raw + 7;
    } else if (startsWithCI(raw, "NL ")) {
        out.badge = "NL"; out.badgeCol = C_AMBER; out.namePtr = raw + 3;
    } else {
        out.namePtr = raw;
    }
    if (!out.namePtr[0]) out.namePtr = raw;
    return out;
}

void copyTruncated(char* dst, size_t dstCap, const char* src, size_t maxChars) {
    if (dstCap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t len = std::strlen(src);
    size_t lim = std::min(dstCap - 1, maxChars);
    if (len <= lim) {
        std::memcpy(dst, src, len + 1);
    } else if (lim >= 2) {
        std::memcpy(dst, src, lim - 1);
        dst[lim - 1] = '.';
        dst[lim] = '\0';
    } else {
        dst[0] = '\0';
    }
}

void copyStrBuf(char* dst, size_t cap, const char* src) {
    if (cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = std::strlen(src);
    if (n >= cap) n = cap - 1;
    std::memcpy(dst, src, n);
    dst[n] = '\0';
}

// ---- 1. Top-Left: Compact District & Own-The-Spot Pill ----
void drawTopLeftDistrict(QuadBatch& qb, const FontAtlas& font, const HudTelemetry& t,
                         float margin, float u) {
    const char* distName = t.districtName[0] ? t.districtName : "DOWNTOWN CARVERTON";
    bool hasSpot = (t.spotName[0] != '\0' && t.spotOwnTarget > 0);

    float x = margin;
    float y = margin;
    float distSz = 17.5f * u;
    float subSz  = 12.5f * u;

    char gapBuf[32];
    std::snprintf(gapBuf, sizeof(gapBuf), "GAPS  %d/%d", std::max(0, t.gapsFound), std::max(1, t.gapsTotal));

    float distW = font.measure(distName, distSz);
    float stripW = std::max(220.0f * u, distW + 58.0f * u);
    float stripH = hasSpot ? 62.0f * u : 42.0f * u;

    // Soft left-fading broadcast smoke strip (no wireframe box!)
    rectGradH(qb, x, y, stripW, stripH, rgba(C_SMOKE_DARK, 0.72f), rgba(C_SMOKE_DARK, 0.0f));
    qb.rect(x, y, 3.0f * u, stripH, rgba(C_GOLD, 0.95f));

    // District title
    font.draw(qb, x + 12.0f * u, y + 4.0f * u, distSz, rgba(C_WHITE, 0.98f), distName, true, 0.14f);

    // Gap discovery pill + Spot status row
    float row2Y = y + 23.0f * u;
    qb.circle({x + 15.0f * u, row2Y + subSz * 0.52f}, 2.8f * u, rgba(C_GOLD, 0.95f), 10);
    font.draw(qb, x + 22.0f * u, row2Y, subSz, rgba(C_GOLD_HI, 0.94f), gapBuf, true, 0.04f);

    if (hasSpot) {
        float gapTxtW = font.measure(gapBuf, subSz);
        float spotX = x + 32.0f * u + gapTxtW;

        const char* badge = t.spotKilled ? "KILLED" : (t.spotOwned ? "OWNED" : "SPOT");
        Vec3 badgeCol = t.spotKilled ? C_GOLD : (t.spotOwned ? C_GREEN : C_CYAN);
        float bSz = 11.0f * u;
        float bw = font.measure(badge, bSz) + 12.0f * u;
        drawSlantPill(qb, spotX, row2Y + 0.5f * u, bw, 14.0f * u, 3.0f * u, rgba(badgeCol, 0.90f));
        font.drawAligned(qb, spotX + bw * 0.5f, row2Y + 1.5f * u, bSz,
                         Vec4(0.04f, 0.05f, 0.07f, 1.0f), badge, 1, false, 0.08f);

        // Spot target progress bar + concise label
        float barY = y + 43.0f * u;
        float barW = std::min(190.0f * u, stripW - 32.0f * u);
        int target = t.spotOwned ? std::max(t.spotOwnTarget, t.spotKillTarget) : t.spotOwnTarget;
        int curBest = std::max(t.spotBestScore, t.lineScore);
        float prog = (target > 0) ? clampf((float)curBest / (float)target, 0.0f, 1.0f) : 0.0f;
        if (t.spotKilled) prog = 1.0f;

        char spotBuf[72];
        char shortSpot[28];
        copyTruncated(shortSpot, sizeof(shortSpot), t.spotName, 24);
        if (t.spotKilled) {
            std::snprintf(spotBuf, sizeof(spotBuf), "%s  •  KILLED", shortSpot);
        } else {
            std::snprintf(spotBuf, sizeof(spotBuf), "%s  •  %s %d",
                          shortSpot, t.spotOwned ? "KILL" : "OWN", target);
        }
        font.draw(qb, x + 12.0f * u, barY - 2.0f * u, 11.5f * u, rgba(C_SUB, 0.92f), spotBuf, true, 0.0f);

        float progY = barY + 13.0f * u;
        qb.rect(x + 12.0f * u, progY, barW, 3.0f * u, Vec4(1.0f, 1.0f, 1.0f, 0.14f));
        if (prog > 0.005f) {
            qb.rect(x + 12.0f * u, progY, barW * prog, 3.0f * u, rgba(badgeCol, 0.95f));
        }
    }
}

// ---- 2. Bottom-Left: Authentic EA Skate 3 Score, Multiplier & Stacked Trick Feed ----
void drawBottomLeftCluster(QuadBatch& qb, const FontAtlas& font, const HudTelemetry& t,
                           bool showFeed, float margin, int h, float u,
                           float animTime, float displayedScore, float multPulse) {
    const int shownMult = std::max(1, t.mult);
    const bool activeLine = (t.lineScore > 0 || t.comboTimer > 0.01f);

    Vec3 multCol = (shownMult >= 3) ? C_GOLD
                 : (shownMult == 2) ? C_GOLD_HI
                 : C_CYAN;

    const float x = margin;
    const float subRowH = 19.0f * u;
    const float scoreH  = 54.0f * u;
    const float totalBottomY = (float)h - margin;
    const float subY    = totalBottomY - subRowH;
    const float scoreY  = subY - scoreH - 8.0f * u;

    // A. Slanted Skate 3 Multiplier Badge (1X..5X)
    float badgeW = 60.0f * u;
    float badgeH = scoreH;
    float skew   = 8.0f * u;
    float breathe = (shownMult >= 3) ? (0.5f + 0.5f * std::sin(animTime * 5.2f)) : 0.0f;

    if (shownMult >= 2 || multPulse > 0.02f) {
        float halo = (2.5f + 1.8f * breathe + 4.0f * multPulse) * u;
        float hAlpha = (shownMult >= 3 ? (0.24f + 0.10f * breathe) : 0.16f) + multPulse * 0.28f;
        drawSlantPill(qb, x - halo, scoreY - halo, badgeW + halo * 2.0f, badgeH + halo * 2.0f,
                      skew, rgba(multCol, hAlpha));
    }

    Vec3 badgeBg = (shownMult >= 3) ? C_GOLD
                 : (shownMult == 2) ? Vec3{0.94f, 0.62f, 0.06f}
                 : C_SMOKE_MID;
    drawSlantPill(qb, x, scoreY, badgeW, badgeH, skew, rgba(badgeBg, shownMult >= 2 ? 0.96f : 0.86f));
    if (shownMult == 1) {
        qb.rect(x + skew * 0.5f, scoreY + badgeH - 3.0f * u, badgeW - skew * 1.1f, 3.0f * u,
                rgba(C_CYAN, 0.90f));
    }

    char multBuf[16];
    std::snprintf(multBuf, sizeof(multBuf), "%dX", shownMult);
    float mSz = (shownMult >= 10 ? 25.0f : 31.0f) * u * (1.0f + multPulse * 0.16f);
    Vec4 mCol = (shownMult >= 2) ? Vec4(0.05f, 0.05f, 0.06f, 1.0f) : rgba(C_WHITE, 0.98f);
    font.drawAligned(qb, x + badgeW * 0.5f, scoreY + (badgeH - mSz) * 0.5f, mSz,
                     mCol, multBuf, 1, shownMult < 2, 0.16f);

    // B. Smoky Horizontal Line Score Strip beside Multiplier
    float sx = x + badgeW + 2.0f * u;
    char scoreBuf[32];
    int shownScore = activeLine ? (int)(displayedScore + 0.5f) : 0;
    formatScoreCommas(shownScore, scoreBuf, sizeof(scoreBuf));

    float scoreSz = 34.0f * u;
    float scoreTextW = font.measure(scoreBuf, scoreSz);
    float stripW = std::max(206.0f * u, scoreTextW + 76.0f * u);

    rectGradH(qb, sx, scoreY, stripW, scoreH,
              rgba(C_SMOKE_DARK, 0.78f), rgba(C_SMOKE_DARK, 0.0f));

    // Line score big condensed italic numerals
    font.draw(qb, sx + 12.0f * u, scoreY + 2.0f * u, scoreSz,
              rgba(activeLine ? C_WHITE : C_DIM, activeLine ? 1.0f : 0.75f),
              scoreBuf, true, 0.16f);

    // Thin Combo Decay Timer Bar + Smooth Cyan->Gold Flow Progress Bar
    float barX = sx + 12.0f * u;
    float barW = std::min(176.0f * u, stripW - 30.0f * u);
    float timerY = scoreY + scoreH - 13.5f * u;
    float timerH = 3.5f * u;
    qb.rect(barX, timerY, barW, timerH, Vec4(1.0f, 1.0f, 1.0f, 0.12f));

    float comboFrac = (t.comboMax > 0.001f) ? clampf(t.comboTimer / t.comboMax, 0.0f, 1.0f) : 0.0f;
    if (comboFrac > 0.002f) {
        Vec3 barCol = (comboFrac < 0.22f) ? C_RED : (comboFrac < 0.48f ? C_AMBER : multCol);
        float blink = (comboFrac < 0.22f) ? (0.60f + 0.40f * std::sin(animTime * 18.0f)) : 1.0f;
        qb.rect(barX, timerY, barW * comboFrac, timerH, rgba(barCol, blink));
    }

    // Flow progress bar directly beneath combo timer
    float flowY = scoreY + scoreH - 6.5f * u;
    float flowH = 3.0f * u;
    float flowProg = (shownMult >= 5) ? 1.0f : clampf(t.flowProgress, 0.0f, 1.0f);
    qb.rect(barX, flowY, barW, flowH, Vec4(1.0f, 1.0f, 1.0f, 0.09f));
    if (flowProg > 0.005f) {
        rectGradH(qb, barX, flowY, barW * flowProg, flowH,
                  rgba(C_CYAN, 0.94f), rgba(C_GOLD, 0.98f));
    }

    // C. Compact Total & Best Line sub-line (clean text, no heavy box)
    char totStr[24], bestStr[24], subBuf[72];
    formatScoreCommas(t.totalScore, totStr, sizeof(totStr));
    formatScoreCommas(t.bestLine, bestStr, sizeof(bestStr));
    std::snprintf(subBuf, sizeof(subBuf), "TOTAL  %s   •   BEST  %s", totStr, bestStr);

    float subSz = 12.5f * u;
    float subW = font.measure(subBuf, subSz) + 34.0f * u;
    rectGradH(qb, x, subY, subW, subRowH, rgba(C_SMOKE_DARK, 0.56f), rgba(C_SMOKE_DARK, 0.0f));
    font.draw(qb, x + 8.0f * u, subY + (subRowH - subSz) * 0.5f, subSz,
              rgba(C_SUB, 0.92f), subBuf, true, 0.06f);

    // D. Stacked Smooth Trick History Feed (rising directly above bottom-left score!)
    if (!showFeed || t.feed.empty()) return;

    // Zero-allocation top-6 newest selection (smallest age first)
    static constexpr int MAX_SHOW = 6;
    int bestIdx[MAX_SHOW];
    int bestCount = 0;
    const int feedCount = (int)t.feed.size();
    for (int i = 0; i < feedCount; ++i) {
        float age = t.feed[i].age;
        int pos = bestCount;
        while (pos > 0 && age < t.feed[bestIdx[pos - 1]].age) {
            if (pos < MAX_SHOW) bestIdx[pos] = bestIdx[pos - 1];
            --pos;
        }
        if (pos < MAX_SHOW) {
            bestIdx[pos] = i;
            if (bestCount < MAX_SHOW) ++bestCount;
        }
    }

    float rowH   = 23.0f * u;
    float rowGap = 3.5f * u;
    float feedBaseY = scoreY - 10.0f * u;
    float nameSz = 15.0f * u;
    float tagSz  = 11.0f * u;

    for (int k = 0; k < bestCount; ++k) {
        const TrickFeedItem& item = t.feed[bestIdx[k]];
        float ageFade = (item.age > 4.2f) ? clampf(1.0f - (item.age - 4.2f) / 2.0f, 0.0f, 1.0f) : 1.0f;
        float rankFade = 1.0f - (float)k * 0.11f;
        float alpha = clampf(ageFade * rankFade, 0.0f, 1.0f);
        if (alpha <= 0.03f) continue;

        float ry = feedBaseY - (float)(k + 1) * rowH - (float)k * rowGap;
        ParsedTrickRef parsed = parseTrickStanceRef(item.name.c_str());

        char cleanName[40];
        copyTruncated(cleanName, sizeof(cleanName), parsed.namePtr, 28);

        char ptsBuf[24];
        if (item.points > 0) std::snprintf(ptsBuf, sizeof(ptsBuf), "+%d", item.points);
        else ptsBuf[0] = '\0';

        const char* tagTxt = item.isGap ? "GAP" : parsed.badge;
        Vec3 tagCol = item.isGap ? C_GOLD : parsed.badgeCol;
        float tagW = tagTxt ? (font.measure(tagTxt, tagSz) + 12.0f * u) : 0.0f;

        float nameW = font.measure(cleanName, nameSz);
        float ptsW  = ptsBuf[0] ? font.measure(ptsBuf, nameSz) : 0.0f;
        float rowW  = 16.0f * u + tagW + (tagW > 0.0f ? 7.0f * u : 0.0f) + nameW + 18.0f * u + ptsW + 34.0f * u;
        rowW = clampf(rowW, 175.0f * u, 370.0f * u);

        Vec3 edgeCol = item.isGap ? C_GOLD
                     : item.isStale ? C_DIM
                     : (tagTxt ? tagCol : C_GOLD);

        // Soft left-fading smoky strip + razor-thin vertical accent
        rectGradH(qb, x, ry, rowW, rowH, rgba(C_SMOKE_DARK, 0.68f * alpha), rgba(C_SMOKE_DARK, 0.0f));
        qb.rect(x, ry, 2.8f * u, rowH, rgba(edgeCol, 0.94f * alpha));

        float cx = x + 9.0f * u;
        if (tagTxt) {
            float th = rowH - 7.0f * u;
            drawSlantPill(qb, cx, ry + 3.5f * u, tagW, th, 3.0f * u, rgba(tagCol, 0.92f * alpha));
            font.drawAligned(qb, cx + tagW * 0.5f, ry + (rowH - tagSz) * 0.5f, tagSz,
                             Vec4(0.04f, 0.05f, 0.07f, alpha), tagTxt, 1, false, 0.10f);
            cx += tagW + 7.0f * u;
        }

        Vec3 nameCol = item.isGap ? C_GOLD_HI : (item.isStale ? C_SUB : C_WHITE);
        font.draw(qb, cx, ry + (rowH - nameSz) * 0.5f, nameSz,
                  rgba(nameCol, alpha), cleanName, true, 0.10f);

        if (ptsBuf[0]) {
            Vec3 pCol = item.isGap ? C_GOLD : (item.isStale ? C_DIM : C_GOLD_HI);
            font.draw(qb, cx + nameW + 12.0f * u, ry + (rowH - nameSz) * 0.5f, nameSz,
                      rgba(pCol, alpha), ptsBuf, true, 0.10f);
        }
    }
}

// ---- 3. Bottom-Right: Minimalist Flick-It Analyzer, Modern Speedometer, Stance & Air ----
void drawBottomRightTelemetry(QuadBatch& qb, const FontAtlas& font, const HudTelemetry& t,
                              bool showFlick, int speedUnit, int w, int h, float margin, float u,
                              float animTime, float smoothSpeedKmh) {
    const float speedoR = 44.0f * u;
    const float gateR   = 38.0f * u;

    const float speedoCx = (float)w - margin - speedoR;
    const float speedoCy = (float)h - margin - speedoR - 8.0f * u;

    // A. Modern Minimalist Broadcast Speedometer
    qb.circle({speedoCx, speedoCy}, speedoR + 1.0f * u, rgba(C_SMOKE_DARK, 0.62f), 32);

    const float aStart = 0.78f * PI;
    const float aSweep = 1.44f * PI;
    const float trackR = speedoR - 5.5f * u;
    const float trackT = 4.5f * u;

    // Subtle faint gauge rail
    qb.arc({speedoCx, speedoCy}, trackR, trackT, aStart, aStart + aSweep,
           Vec4(1.0f, 1.0f, 1.0f, 0.11f), 28);

    float spdFrac = clampf(smoothSpeedKmh / 95.0f, 0.0f, 1.0f);
    if (spdFrac > 0.005f) {
        Vec3 arcCol = (smoothSpeedKmh > 65.0f) ? lerp3(C_GOLD, C_RED, (smoothSpeedKmh - 65.0f) / 30.0f)
                    : (smoothSpeedKmh > 30.0f) ? lerp3(C_CYAN, C_GOLD, (smoothSpeedKmh - 30.0f) / 35.0f)
                    : C_CYAN;
        float aEnd = aStart + aSweep * spdFrac;
        qb.arc({speedoCx, speedoCy}, trackR, trackT + 2.5f * u, aStart, aEnd,
               rgba(arcCol, 0.20f), 24);
        qb.arc({speedoCx, speedoCy}, trackR, trackT, aStart, aEnd,
               rgba(arcCol, 0.96f), 24);
        Vec2 tip(speedoCx + std::cos(aEnd) * trackR, speedoCy + std::sin(aEnd) * trackR);
        qb.circle(tip, trackT * 0.65f, rgba(C_WHITE, 0.96f), 10);
    }

    float shownSpd = (speedUnit == 1) ? (smoothSpeedKmh * 0.621371f) : smoothSpeedKmh;
    char spdBuf[16];
    std::snprintf(spdBuf, sizeof(spdBuf), "%d", (int)(shownSpd + 0.5f));
    float spdSz = (shownSpd >= 100.0f ? 25.0f : 31.0f) * u;
    font.drawAligned(qb, speedoCx, speedoCy - spdSz * 0.58f, spdSz,
                     rgba(C_WHITE, 0.98f), spdBuf, 1, true, 0.16f);

    const char* unitLbl = (speedUnit == 1) ? "MPH" : "KM/H";
    font.drawAligned(qb, speedoCx, speedoCy + 14.0f * u, 11.5f * u,
                     rgba(C_SUB, 0.90f), unitLbl, 1, false, 0.06f);

    // B. Minimalist Translucent Flick-It Trick Analyzer (respects settings toggle)
    float rightEdge = speedoCx + speedoR;
    if (showFlick) {
        float gateCx = speedoCx - speedoR - gateR - 14.0f * u;
        float gateCy = speedoCy + 3.0f * u;

        // Clean circular smoky gate (NO heavy sci-fi octagon border!)
        qb.circle({gateCx, gateCy}, gateR, rgba(C_SMOKE_DARK, 0.58f), 28);
        qb.arc({gateCx, gateCy}, gateR, std::max(1.0f, 1.3f * u), 0.0f, TAU,
               rgba(t.flickActive ? C_GOLD : C_WHITE, t.flickActive ? 0.72f : 0.16f), 28);

        float innerR = gateR * 0.80f;
        qb.line({gateCx - innerR * 0.85f, gateCy}, {gateCx + innerR * 0.85f, gateCy},
                1.0f, Vec4(1.0f, 1.0f, 1.0f, 0.08f));
        qb.line({gateCx, gateCy - innerR * 0.85f}, {gateCx, gateCy + innerR * 0.85f},
                1.0f, Vec4(1.0f, 1.0f, 1.0f, 0.08f));
        for (int i = 0; i < 8; ++i) {
            float ang = i * (TAU / 8.0f);
            Vec2 p = Vec2(gateCx, gateCy) + Vec2(std::cos(ang), std::sin(ang)) * innerR;
            qb.circle(p, 1.5f * u, Vec4(1.0f, 1.0f, 1.0f, 0.24f), 8);
        }

        auto stickToScreen = [&](const Vec2& p) -> Vec2 {
            float sx = clampf(p.x, -1.0f, 1.0f);
            float sy = clampf(p.y, -1.0f, 1.0f);
            float len = std::sqrt(sx * sx + sy * sy);
            if (len > 1.0f) { sx /= len; sy /= len; }
            return {gateCx + sx * innerR, gateCy - sy * innerR};
        };

        int count = std::min(t.flickTrailCount, (int)HudTelemetry::MAX_FLICK_TRAIL);
        if (count >= 2) {
            for (int i = 0; i < count - 1; ++i) {
                float frac = (float)(i + 1) / (float)(count - 1);
                Vec2 a = stickToScreen(t.flickTrail[i]);
                Vec2 b = stickToScreen(t.flickTrail[i + 1]);
                Vec3 segCol = lerp3(C_CYAN, C_GOLD, frac);
                qb.line(a, b, (2.2f + 3.4f * frac) * u, rgba(segCol, 0.22f * frac));
                qb.line(a, b, (1.1f + 1.6f * frac) * u, rgba(lerp3(segCol, C_WHITE, 0.5f * frac), 0.94f * frac));
            }
        }

        Vec2 knobPos = stickToScreen(t.flickStick);
        if (t.flickActive || t.flickStick.len2() > 0.01f) {
            float glowR = (7.5f + 1.8f * std::sin(animTime * 12.0f)) * u;
            qb.circle(knobPos, glowR, rgba(C_GOLD, 0.30f), 14);
            qb.circle(knobPos, 4.0f * u, rgba(C_GOLD_HI, 0.98f), 12);
            qb.circle(knobPos, 2.0f * u, rgba(C_WHITE, 1.0f), 10);
        } else {
            qb.circle({gateCx, gateCy}, 2.6f * u, Vec4(1.0f, 1.0f, 1.0f, 0.26f), 10);
        }

        font.drawAligned(qb, gateCx, gateCy + gateR + 3.0f * u, 10.5f * u,
                         rgba(t.flickActive ? C_GOLD_HI : C_SUB, 0.86f), "FLICK-IT", 1, true, 0.08f);
    }

    // C. Compact Slanted Stance Pill above Speedometer
    const char* stanceText = (t.baseStance == STANCE_GOOFY) ? "GOOFY" : "REGULAR";
    Vec3 stanceCol = C_GOLD;
    if (t.offBoard || t.state == S_WALK) {
        stanceText = "ON FOOT";
        stanceCol = C_GREEN;
    } else if (t.isFakie) {
        stanceText = "FAKIE";
        stanceCol = C_VIOLET;
    } else if (t.isSwitch) {
        stanceText = "SWITCH";
        stanceCol = C_CYAN;
    }

    float stSz = 13.5f * u;
    float stW  = std::max(84.0f * u, font.measure(stanceText, stSz) + 26.0f * u);
    float stH  = 22.0f * u;
    float stX  = rightEdge - stW;
    float stY  = speedoCy - speedoR - stH - 8.0f * u;

    rectGradH(qb, stX, stY, stW, stH, rgba(C_SMOKE_DARK, 0.0f), rgba(C_SMOKE_DARK, 0.74f));
    qb.rect(rightEdge - 3.0f * u, stY, 3.0f * u, stH, rgba(stanceCol, 0.96f));
    font.drawAligned(qb, rightEdge - 11.0f * u, stY + (stH - stSz) * 0.5f, stSz,
                     rgba(C_WHITE, 0.96f), stanceText, 2, true, 0.12f);

    // D. Floating Air Time & Height Readout (when airborne)
    if (t.state == S_AIR && (t.airTime > 0.18f || t.airHeight > 0.35f)) {
        char airBuf[48];
        if (speedUnit == 1) {
            std::snprintf(airBuf, sizeof(airBuf), "AIR  %.1fS  •  %.1f FT",
                          std::max(0.0f, t.airTime), std::max(0.0f, t.airHeight) * 3.28084f);
        } else {
            std::snprintf(airBuf, sizeof(airBuf), "AIR  %.1fS  •  %.1f M",
                          std::max(0.0f, t.airTime), std::max(0.0f, t.airHeight));
        }
        float aSz = 14.0f * u;
        float aW  = font.measure(airBuf, aSz) + 30.0f * u;
        float aH  = 24.0f * u;
        float aX  = rightEdge - aW;
        float aY  = stY - aH - 5.0f * u;

        rectGradH(qb, aX, aY, aW, aH, rgba(C_SMOKE_DARK, 0.0f), rgba(C_SMOKE_DARK, 0.78f));
        qb.rect(rightEdge - 3.0f * u, aY, 3.0f * u, aH, rgba(C_CYAN, 0.96f));
        font.drawAligned(qb, rightEdge - 11.0f * u, aY + (aH - aSz) * 0.5f, aSz,
                         rgba(C_CYAN, 0.98f), airBuf, 2, true, 0.12f);
    }
}

// ---- 4. Top-Center & Lower-Center Cinematic Broadcast Banners ----
void drawBanners(QuadBatch& qb, const FontAtlas& font, const HudTelemetry& t,
                 int w, int h, float u, float trickPop, float gapPop, float challengePop,
                 bool& outGapVisible) {
    outGapVisible = false;
    const float cx = (float)w * 0.5f;

    // A. Top-Center District Arrival Banner
    if (t.districtBannerTimer > 0.01f && t.districtName[0] && !t.hallOfMeatActive) {
        float fade = clampf(t.districtBannerTimer / 0.65f, 0.0f, 1.0f);
        float titleSz = 26.0f * u;
        float subSz   = 13.0f * u;
        float tw = font.measure(t.districtName, titleSz);
        float sw = t.districtSub[0] ? font.measure(t.districtSub, subSz) : 0.0f;
        float bw = std::max(280.0f * u, std::max(tw, sw) + 110.0f * u);
        float bh = t.districtSub[0] ? 52.0f * u : 38.0f * u;
        float by = 22.0f * u;

        rectSmokeCenter(qb, cx - bw * 0.5f, by, bw, bh, C_SMOKE_DARK, 0.68f * fade);
        // Thin Skate 3 gold top hairline accent
        float ruleW = std::min(bw * 0.45f, 160.0f * u);
        qb.rect(cx - ruleW * 0.5f, by, ruleW, 2.5f * u, rgba(C_GOLD, 0.95f * fade));

        font.drawAligned(qb, cx, by + 6.0f * u, titleSz,
                         rgba(C_WHITE, fade), t.districtName, 1, true, 0.16f);
        if (t.districtSub[0]) {
            font.drawAligned(qb, cx, by + 33.0f * u, subSz,
                             rgba(C_GOLD_HI, 0.92f * fade), t.districtSub, 1, true, 0.06f);
        }
    }

    // B. Top-Center Own-The-Spot Challenge Completion Banner (Golden Broadcast Ribbon)
    bool hasChallengeBanner = (t.challengeBannerTimer > 0.01f && t.challengeBanner[0] != '\0');
    if (hasChallengeBanner && !t.hallOfMeatActive) {
        float fade = clampf(t.challengeBannerTimer / 0.45f, 0.0f, 1.0f);
        float pop = 1.0f + 0.12f * challengePop;
        float sz = 23.0f * u * pop;
        float maxW = (float)w * 0.56f;
        float tw = font.measure(t.challengeBanner, sz);
        if (tw > maxW && tw > 1.0f) { sz *= maxW / tw; tw = font.measure(t.challengeBanner, sz); }

        float bw = tw + 96.0f * u;
        float bh = sz + 16.0f * u;
        float by = (t.districtBannerTimer > 0.01f) ? 84.0f * u : 34.0f * u;

        rectSmokeCenter(qb, cx - bw * 0.5f, by, bw, bh, Vec3{0.12f, 0.09f, 0.02f}, 0.84f * fade);
        qb.rect(cx - tw * 0.5f - 18.0f * u, by, tw + 36.0f * u, 2.2f * u, rgba(C_GOLD, 0.96f * fade));
        qb.rect(cx - tw * 0.5f - 18.0f * u, by + bh - 2.2f * u, tw + 36.0f * u, 2.2f * u, rgba(C_GOLD, 0.96f * fade));

        // Flanking slanted gold marks
        drawSlantPill(qb, cx - tw * 0.5f - 22.0f * u, by + 7.0f * u, 8.0f * u, bh - 14.0f * u,
                      4.0f * u, rgba(C_GOLD, fade));
        drawSlantPill(qb, cx + tw * 0.5f + 14.0f * u, by + 7.0f * u, 8.0f * u, bh - 14.0f * u,
                      4.0f * u, rgba(C_GOLD, fade));

        font.drawAligned(qb, cx, by + (bh - sz) * 0.5f, sz,
                         rgba(C_GOLD_HI, fade), t.challengeBanner, 1, true, 0.16f);
    }

    // C. Golden Gap Discovery Banner (top-center or above active trick)
    if (!t.gapBanner.empty() && t.gapBannerTimer > 0.01f && !t.hallOfMeatActive) {
        outGapVisible = true;
        float fade = clampf(t.gapBannerTimer / 0.40f, 0.0f, 1.0f);
        float pop  = 1.0f + 0.14f * gapPop;
        float sz   = 21.0f * u * pop;
        float maxW = (float)w * 0.56f;
        float tw = font.measure(t.gapBanner.c_str(), sz);
        if (tw > maxW && tw > 1.0f) { sz *= maxW / tw; tw = font.measure(t.gapBanner.c_str(), sz); }

        float bw = tw + 84.0f * u;
        float bh = sz + 14.0f * u;
        float by = (float)h - 140.0f * u - bh * 0.5f;

        rectSmokeCenter(qb, cx - bw * 0.5f, by, bw, bh, Vec3{0.11f, 0.08f, 0.02f}, 0.80f * fade);
        qb.rect(cx - tw * 0.5f - 10.0f * u, by + bh - 2.5f * u, tw + 20.0f * u, 2.5f * u,
                rgba(C_GOLD, 0.96f * fade));
        font.drawAligned(qb, cx, by + (bh - sz) * 0.5f - 1.0f * u, sz,
                         rgba(C_GOLD, fade), t.gapBanner.c_str(), 1, true, 0.16f);
    }

    // D. Active Trick Banner (clean lower-center broadcast headline)
    bool showTrick = !t.currentTrick.empty() &&
                     (t.currentTrickTimer > 0.01f ||
                      t.state == S_AIR || t.state == S_GRIND ||
                      t.state == S_MANUAL || t.state == S_LIP);
    if (showTrick && !t.hallOfMeatActive) {
        float fade = (t.currentTrickTimer > 0.0f && t.currentTrickTimer < 0.35f)
                     ? clampf(t.currentTrickTimer / 0.35f, 0.0f, 1.0f) : 1.0f;
        float pop = 1.0f + 0.10f * trickPop;
        float sz = 25.0f * u * pop;
        float maxW = (float)w * 0.48f;
        float tw = font.measure(t.currentTrick.c_str(), sz);
        if (tw > maxW && tw > 1.0f) { sz *= maxW / tw; tw = font.measure(t.currentTrick.c_str(), sz); }

        float bw = tw + 76.0f * u;
        float bh = sz + 14.0f * u;
        float by = (float)h - 86.0f * u - bh * 0.5f;

        Vec3 accent = (t.state == S_GRIND) ? C_GOLD
                    : (t.state == S_MANUAL || t.state == S_LIP) ? C_CYAN
                    : C_GOLD_HI;

        rectSmokeCenter(qb, cx - bw * 0.5f, by, bw, bh, C_SMOKE_DARK, 0.72f * fade);
        qb.rect(cx - tw * 0.48f, by + bh - 2.5f * u, tw * 0.96f, 2.5f * u, rgba(accent, 0.94f * fade));
        font.drawAligned(qb, cx, by + (bh - sz) * 0.5f - 1.0f * u, sz,
                         rgba(C_WHITE, fade), t.currentTrick.c_str(), 1, true, 0.16f);
    }
}

// ---- 5. Top-Right: Ultra-Clean Minimal Status Strip + Clickable [ESC] MENU Pill ----
void drawTopRightStatus(QuadBatch& qb, const FontAtlas& font, const HudTelemetry& t,
                        bool showFps, int w, int h, float u) {
    float bx, by, bw, bh;
    PauseMenu::menuTriggerRect(w, h, bx, by, bw, bh);

    // Clickable [ESC] MENU Pill (far right)
    qb.rect(bx, by, bw, bh, rgba(C_SMOKE_DARK, 0.78f));
    qb.rect(bx, by, 3.0f * u, bh, rgba(C_GOLD, 0.96f));
    qb.rectOutline(bx, by, bw, bh, 1.0f, Vec4(1.0f, 1.0f, 1.0f, 0.14f));
    float menuSz = 13.0f * u;
    font.drawAligned(qb, bx + bw * 0.5f + 1.5f * u, by + (bh - menuSz) * 0.5f, menuSz,
                     rgba(C_WHITE, 0.96f), "[ESC] MENU", 1, true, 0.10f);

    // Single quiet inline telemetry strip to the left of [ESC] MENU
    const char* todTxt = (t.timeOfDay == TOD_NOON) ? "NOON"
                       : (t.timeOfDay == TOD_SUNSET) ? "SUNSET" : "GOLDEN";
    const char* camTxt = (t.camMode == CAM_HIGH) ? "HIGH"
                       : (t.camMode == CAM_ORBIT) ? "ORBIT" : "LOW";
    Vec3 todCol = (t.timeOfDay == TOD_NOON) ? C_CYAN
                : (t.timeOfDay == TOD_SUNSET) ? C_AMBER : C_GOLD;

    char infoBuf[128];
    size_t pos = 0;
    auto appendStr = [&](const char* s) {
        size_t n = std::strlen(s);
        if (pos + n < sizeof(infoBuf)) {
            std::memcpy(infoBuf + pos, s, n);
            pos += n;
            infoBuf[pos] = '\0';
        }
    };
    infoBuf[0] = '\0';

    if (showFps) {
        char fbuf[40];
        std::snprintf(fbuf, sizeof(fbuf), "%d FPS  %.1fMS   •   ",
                      (int)(clampf(t.fps, 0.0f, 999.0f) + 0.5f),
                      clampf(t.frameMs, 0.0f, 999.0f));
        appendStr(fbuf);
    }
    appendStr(todTxt);
    appendStr("   •   CAM ");
    appendStr(camTxt);
    if (t.hasMarker) appendStr("   •   MARKER");
    if (t.pointerLocked) appendStr("   •   FLICK LOCK");

    float infoSz = 12.5f * u;
    float infoW  = font.measure(infoBuf, infoSz);
    float padL   = 28.0f * u;
    float padR   = 12.0f * u;
    float stripW = infoW + padL + padR;
    float stripX = bx - 8.0f * u - stripW;

    rectGradH(qb, stripX, by, stripW, bh, rgba(C_SMOKE_DARK, 0.0f), rgba(C_SMOKE_DARK, 0.66f));
    // Subtle sun/time dot right before text
    float textStartX = bx - 8.0f * u - padR - infoW;
    qb.circle({textStartX - 9.0f * u, by + bh * 0.5f}, 3.0f * u, rgba(todCol, 0.92f), 10);
    font.draw(qb, textStartX, by + (bh - infoSz) * 0.5f, infoSz,
              rgba(C_SUB, 0.94f), infoBuf, true, 0.04f);

    // Compact MUTE indicator ONLY if audio is muted
    if (t.muted) {
        const char* mTxt = "MUTED";
        float mW = font.measure(mTxt, 11.5f * u) + 16.0f * u;
        float mX = bx + bw - mW;
        float mY = by + bh + 5.0f * u;
        drawSlantPill(qb, mX, mY, mW, 18.0f * u, 3.5f * u, rgba(C_RED, 0.88f));
        font.drawAligned(qb, mX + mW * 0.5f, mY + 3.0f * u, 11.5f * u,
                         rgba(C_WHITE, 0.98f), mTxt, 1, false, 0.08f);
    }
}

// ---- 6. Sleek Minimal Curved Balance Arcs (Grind & Manual / Lip) ----
void drawBalanceArcs(QuadBatch& qb, const FontAtlas& font, const HudTelemetry& t,
                     int w, int h, float u, float animTime, bool gapBannerVisible) {
    if (t.hallOfMeatActive) return;

    float bal = clampf(t.balance, -1.0f, 1.0f);
    bool danger = std::fabs(bal) > 0.68f;
    float dangerPulse = danger ? (0.65f + 0.35f * std::sin(animTime * 20.0f)) : 1.0f;

    // A. Horizontal Curved Grind Balance Arc
    if (t.showHorizontalBalance || t.state == S_GRIND) {
        float arcR = 205.0f * u;
        float apexY = gapBannerVisible ? ((float)h - 196.0f * u) : ((float)h - 156.0f * u);
        Vec2 center{(float)w * 0.5f, apexY + arcR};
        float halfSpan = 0.42f;
        float midAng = -PI * 0.5f;
        float trackThick = 8.5f * u;
        auto aOf = [&](float v) { return midAng + v * halfSpan; };

        qb.arc(center, arcR, trackThick + 5.0f * u, aOf(-1.04f), aOf(1.04f),
               rgba(C_SMOKE_DARK, 0.72f), 28);
        qb.arc(center, arcR, trackThick, aOf(-1.00f), aOf(-0.68f), rgba(C_RED,   0.86f), 8);
        qb.arc(center, arcR, trackThick, aOf(-0.68f), aOf(-0.32f), rgba(C_GOLD,  0.88f), 8);
        qb.arc(center, arcR, trackThick, aOf(-0.32f), aOf(+0.32f), rgba(C_GREEN, 0.88f), 12);
        qb.arc(center, arcR, trackThick, aOf(+0.32f), aOf(+0.68f), rgba(C_GOLD,  0.88f), 8);
        qb.arc(center, arcR, trackThick, aOf(+0.68f), aOf(+1.00f), rgba(C_RED,   0.86f), 8);

        // Center notch
        qb.line({center.x, apexY - trackThick * 0.75f}, {center.x, apexY + trackThick * 0.75f},
                std::max(1.5f, 2.0f * u), rgba(C_WHITE, 0.86f));

        // Pointer wedge + crisp indicator tick
        float curAng = aOf(bal);
        Vec2 radial(std::cos(curAng), std::sin(curAng));
        Vec2 tangent(-radial.y, radial.x);
        Vec2 pos = center + radial * arcR;
        Vec3 markCol = danger ? C_RED : (std::fabs(bal) > 0.32f ? C_GOLD_HI : C_WHITE);

        qb.tri(pos + radial * (trackThick * 0.55f),
               pos + radial * (trackThick * 1.55f) - tangent * (6.5f * u),
               pos + radial * (trackThick * 1.55f) + tangent * (6.5f * u),
               rgba(markCol, dangerPulse));
        qb.line(pos - radial * (trackThick * 0.75f), pos + radial * (trackThick * 0.75f),
                std::max(2.4f, 3.2f * u), rgba(C_WHITE, dangerPulse));

        font.drawAligned(qb, center.x, apexY + 12.0f * u, 13.0f * u,
                         rgba(danger ? C_RED : C_WHITE, 0.92f), "GRIND", 1, true, 0.14f);
    }

    // B. Vertical Curved Manual / Lip Balance Arc
    if (t.showVerticalBalance || t.state == S_MANUAL || t.state == S_LIP) {
        float arcR = 175.0f * u;
        float rightPeakX = (float)w * 0.5f + std::min((float)w * 0.22f, 174.0f * u);
        Vec2 center{rightPeakX - arcR, (float)h * 0.52f};
        float halfSpan = 0.42f;
        float trackThick = 8.5f * u;
        auto aOf = [&](float v) { return v * halfSpan; };

        qb.arc(center, arcR, trackThick + 5.0f * u, aOf(-1.04f), aOf(1.04f),
               rgba(C_SMOKE_DARK, 0.72f), 28);
        qb.arc(center, arcR, trackThick, aOf(-1.00f), aOf(-0.68f), rgba(C_RED,   0.86f), 8);
        qb.arc(center, arcR, trackThick, aOf(-0.68f), aOf(-0.32f), rgba(C_GOLD,  0.88f), 8);
        qb.arc(center, arcR, trackThick, aOf(-0.32f), aOf(+0.32f), rgba(C_GREEN, 0.88f), 12);
        qb.arc(center, arcR, trackThick, aOf(+0.32f), aOf(+0.68f), rgba(C_GOLD,  0.88f), 8);
        qb.arc(center, arcR, trackThick, aOf(+0.68f), aOf(+1.00f), rgba(C_RED,   0.86f), 8);

        qb.line({rightPeakX - trackThick * 0.75f, center.y}, {rightPeakX + trackThick * 0.75f, center.y},
                std::max(1.5f, 2.0f * u), rgba(C_WHITE, 0.86f));

        float curAng = aOf(bal);
        Vec2 radial(std::cos(curAng), std::sin(curAng));
        Vec2 tangent(-radial.y, radial.x);
        Vec2 pos = center + radial * arcR;
        Vec3 markCol = danger ? C_RED : (std::fabs(bal) > 0.32f ? C_GOLD_HI : C_WHITE);

        qb.tri(pos + radial * (trackThick * 0.55f),
               pos + radial * (trackThick * 1.55f) - tangent * (6.5f * u),
               pos + radial * (trackThick * 1.55f) + tangent * (6.5f * u),
               rgba(markCol, dangerPulse));
        qb.line(pos - radial * (trackThick * 0.75f), pos + radial * (trackThick * 0.75f),
                std::max(2.4f, 3.2f * u), rgba(C_WHITE, dangerPulse));

        const char* label = (t.state == S_LIP) ? "LIP" : "MANUAL";
        font.drawAligned(qb, rightPeakX, center.y + std::sin(halfSpan) * arcR + 12.0f * u,
                         13.0f * u, rgba(danger ? C_RED : C_CYAN, 0.94f), label, 1, true, 0.14f);
    }
}

// ---- 7. Hall of Meat X-Ray Crash Overlay ----
Vec3 boneColor(uint8_t dmg, float animTime) {
    if (dmg == 0) return lerp3(C_CYAN, C_GREEN, 0.45f);
    if (dmg == 1) return C_GOLD;
    float p = 0.5f + 0.5f * std::sin(animTime * 9.5f);
    return lerp3(C_RED, Vec3{1.0f, 0.42f, 0.18f}, p * 0.35f);
}

void drawHallOfMeat(QuadBatch& qb, const FontAtlas& font, const HudTelemetry& t,
                    int speedUnit, int w, int h, float u, float animTime) {
    if (!t.hallOfMeatActive) return;

    // Subtle crimson crash edge vignette
    float vig = 0.15f + 0.05f * std::sin(animTime * 5.0f);
    qb.rectGrad(0.0f, 0.0f, (float)w, (float)h * 0.15f, rgba(C_RED, vig), rgba(C_RED, 0.0f));
    qb.rectGrad(0.0f, (float)h * 0.85f, (float)w, (float)h * 0.15f, rgba(C_RED, 0.0f), rgba(C_RED, vig * 0.85f));

    float cardW = std::min((float)w - 36.0f * u, 488.0f * u);
    float cardH = 278.0f * u;
    float cx = (float)w * 0.5f;
    float x = cx - cardW * 0.5f;
    float y = std::max(64.0f * u, (float)h * 0.11f);

    // Clean dark-smoke architectural broadcast panel
    qb.rect(x + 4.0f * u, y + 6.0f * u, cardW, cardH, Vec4(0.0f, 0.0f, 0.0f, 0.55f));
    qb.rectGrad(x, y, cardW, cardH,
                Vec4(0.085f, 0.042f, 0.048f, 0.90f),
                Vec4(0.042f, 0.036f, 0.048f, 0.94f));
    qb.rectOutline(x, y, cardW, cardH, 1.2f, Vec4(1.0f, 1.0f, 1.0f, 0.10f));
    qb.rect(x, y, cardW, 3.5f * u, rgba(C_RED, 0.98f));

    // Top Header Band
    float headH = 50.0f * u;
    rectGradH(qb, x, y + 3.5f * u, cardW, headH - 3.5f * u,
              rgba(C_RED, 0.28f), rgba(C_RED, 0.04f));
    qb.rect(x, y + headH, cardW, 1.0f, Vec4(1.0f, 1.0f, 1.0f, 0.10f));

    float titleSz = 24.0f * u;
    font.draw(qb, x + 18.0f * u, y + (t.bailReason.empty() ? 13.0f : 7.0f) * u,
              titleSz, rgba(C_WHITE, 1.0f), "HALL OF MEAT", true, 0.16f);

    if (!t.bailReason.empty()) {
        font.draw(qb, x + 18.0f * u, y + 31.0f * u, 12.5f * u,
                  rgba(C_GOLD_HI, 0.96f), t.bailReason.c_str(), true, 0.06f);
    }

    // Live Mid-Air Bail Pose Pill in Header-Right
    const char* poseTxt = t.homPoseName[0] ? t.homPoseName : "RAGDOLL";
    float poseSz = 12.5f * u;
    float poseW = std::max(98.0f * u, font.measure(poseTxt, poseSz) + 24.0f * u);
    float poseX = x + cardW - 18.0f * u - poseW;
    float poseY = y + 10.0f * u;
    drawSlantPill(qb, poseX, poseY, poseW, 20.0f * u, 4.0f * u,
                  rgba(t.homPoseName[0] ? C_GOLD : C_SMOKE_MID, 0.92f));
    font.drawAligned(qb, poseX + poseW * 0.5f, poseY + 4.0f * u, poseSz,
                     t.homPoseName[0] ? Vec4(0.05f, 0.05f, 0.06f, 1.0f) : rgba(C_SUB, 0.95f),
                     poseTxt, 1, false, 0.10f);
    font.drawAligned(qb, poseX + poseW * 0.5f, poseY + 23.0f * u, 10.5f * u,
                     rgba(C_SUB, 0.85f), "[1-4] BAIL POSE", 1, false, 0.0f);

    // ---- Left Column: 6-Zone X-Ray Skater Body Diagram ----
    float boxX = x + 18.0f * u;
    float boxY = y + headH + 12.0f * u;
    float boxW = 152.0f * u;
    float boxH = 162.0f * u;
    qb.rect(boxX, boxY, boxW, boxH, Vec4(0.024f, 0.036f, 0.054f, 0.88f));
    qb.rectOutline(boxX, boxY, boxW, boxH, 1.0f, rgba(C_CYAN, 0.16f));

    for (int i = 1; i <= 5; ++i) {
        float gy = boxY + boxH * (i / 6.0f);
        qb.line({boxX + 4.0f * u, gy}, {boxX + boxW - 4.0f * u, gy}, 1.0f, rgba(C_CYAN, 0.06f));
    }

    float bx = boxX + boxW * 0.5f;
    float by = boxY + 14.0f * u;
    float s  = u;

    Vec3 cHead  = boneColor(t.boneDamage[0], animTime);
    Vec3 cTorso = boneColor(t.boneDamage[1], animTime);
    Vec3 cArmL  = boneColor(t.boneDamage[2], animTime);
    Vec3 cArmR  = boneColor(t.boneDamage[3], animTime);
    Vec3 cLegL  = boneColor(t.boneDamage[4], animTime);
    Vec3 cLegR  = boneColor(t.boneDamage[5], animTime);

    auto drawFracture = [&](const Vec2& p, uint8_t dmg) {
        if (dmg < 2) return;
        float k = 4.6f * s;
        float pulse = 0.65f + 0.35f * std::sin(animTime * 14.0f);
        qb.circle(p, 9.0f * s, rgba(C_RED, 0.32f * pulse), 14);
        qb.line({p.x - k, p.y - k}, {p.x + k, p.y + k}, std::max(1.4f, 1.8f * s), rgba(C_WHITE, pulse));
        qb.line({p.x + k, p.y - k}, {p.x - k, p.y + k}, std::max(1.4f, 1.8f * s), rgba(C_WHITE, pulse));
    };

    // Legs (4 = Left, 5 = Right)
    Vec2 hipL{bx - 10.5f * s, by + 64.0f * s};
    Vec2 kneeL{bx - 15.0f * s, by + 93.0f * s};
    Vec2 footL{bx - 18.0f * s, by + 120.0f * s};
    drawCapsule(qb, hipL, kneeL, 6.0f * s, rgba(cLegL, 0.92f));
    drawCapsule(qb, kneeL, footL, 5.0f * s, rgba(cLegL, 0.92f));
    drawCapsule(qb, footL, footL + Vec2{-7.0f * s, 2.0f * s}, 3.8f * s, rgba(cLegL, 0.92f));

    Vec2 hipR{bx + 10.5f * s, by + 64.0f * s};
    Vec2 kneeR{bx + 15.0f * s, by + 93.0f * s};
    Vec2 footR{bx + 18.0f * s, by + 120.0f * s};
    drawCapsule(qb, hipR, kneeR, 6.0f * s, rgba(cLegR, 0.92f));
    drawCapsule(qb, kneeR, footR, 5.0f * s, rgba(cLegR, 0.92f));
    drawCapsule(qb, footR, footR + Vec2{7.0f * s, 2.0f * s}, 3.8f * s, rgba(cLegR, 0.92f));

    // Arms (2 = Left, 3 = Right)
    Vec2 shL{bx - 19.0f * s, by + 31.0f * s};
    Vec2 elL{bx - 33.0f * s, by + 51.0f * s};
    Vec2 haL{bx - 38.0f * s, by + 74.0f * s};
    drawCapsule(qb, shL, elL, 4.8f * s, rgba(cArmL, 0.92f));
    drawCapsule(qb, elL, haL, 4.1f * s, rgba(cArmL, 0.92f));

    Vec2 shR{bx + 19.0f * s, by + 31.0f * s};
    Vec2 elR{bx + 33.0f * s, by + 51.0f * s};
    Vec2 haR{bx + 38.0f * s, by + 74.0f * s};
    drawCapsule(qb, shR, elR, 4.8f * s, rgba(cArmR, 0.92f));
    drawCapsule(qb, elR, haR, 4.1f * s, rgba(cArmR, 0.92f));

    // Torso (1 = Torso) + X-ray spine/ribs
    Vec2 tTL{bx - 18.0f * s, by + 27.0f * s};
    Vec2 tTR{bx + 18.0f * s, by + 27.0f * s};
    Vec2 tBR{bx + 13.5f * s, by + 66.0f * s};
    Vec2 tBL{bx - 13.5f * s, by + 66.0f * s};
    qb.tri(tTL, tTR, tBR, rgba(cTorso, 0.94f));
    qb.tri(tTL, tBR, tBL, rgba(cTorso, 0.94f));
    drawCapsule(qb, {bx - 15.0f * s, by + 29.0f * s}, {bx + 15.0f * s, by + 29.0f * s}, 4.4f * s, rgba(cTorso, 0.94f));
    qb.line({bx, by + 29.0f * s}, {bx, by + 62.0f * s}, std::max(1.2f, 1.8f * s), Vec4(0.03f, 0.05f, 0.08f, 0.55f));
    for (int r = 0; r < 3; ++r) {
        float ry = by + (35.0f + r * 7.5f) * s;
        float rw = (11.0f - r * 1.4f) * s;
        qb.line({bx - rw, ry}, {bx + rw, ry}, std::max(1.0f, 1.3f * s), Vec4(0.03f, 0.05f, 0.08f, 0.48f));
    }

    // Neck + Head (0 = Head)
    qb.rect(bx - 4.0f * s, by + 18.0f * s, 8.0f * s, 10.0f * s, rgba(cHead, 0.85f));
    Vec2 headPos{bx, by + 10.0f * s};
    qb.circle(headPos, 11.0f * s, rgba(cHead, 0.96f), 18);

    // Fracture sparks
    drawFracture(headPos, t.boneDamage[0]);
    drawFracture({bx, by + 45.0f * s}, t.boneDamage[1]);
    drawFracture(elL, t.boneDamage[2]);
    drawFracture(elR, t.boneDamage[3]);
    drawFracture(kneeL, t.boneDamage[4]);
    drawFracture(kneeR, t.boneDamage[5]);

    font.draw(qb, boxX + 8.0f * u, boxY + boxH - 16.0f * u, 11.0f * u,
              rgba(C_CYAN, 0.78f), "X-RAY SCAN", false, 0.06f);

    // ---- Right Column: Crash Telemetry ----
    float rx = boxX + boxW + 18.0f * u;
    float rw = x + cardW - rx - 18.0f * u;
    float ry = boxY + 2.0f * u;
    char buf[48];

    font.draw(qb, rx, ry, 12.0f * u, rgba(C_SUB, 0.92f), "HALL OF MEAT SCORE", false, 0.04f);
    formatScoreCommas(t.bailScore, buf, sizeof(buf));
    font.draw(qb, rx, ry + 14.0f * u, 32.0f * u, rgba(C_GOLD, 1.0f), buf, true, 0.16f);
    qb.rect(rx, ry + 51.0f * u, rw, 1.0f, Vec4(1.0f, 1.0f, 1.0f, 0.12f));

    auto drawStat = [&](float rowY, const char* lbl, const char* val, const Vec3& vCol) {
        float sc = 15.0f * u;
        font.draw(qb, rx, rowY, sc, rgba(C_SUB, 0.92f), lbl, false, 0.02f);
        font.drawAligned(qb, rx + rw, rowY, sc, rgba(vCol, 0.98f), val, 2, true, 0.12f);
    };

    std::snprintf(buf, sizeof(buf), "%.1f G", std::max(0.0f, t.peakGForce));
    drawStat(ry + 62.0f * u, "PEAK G-FORCE", buf, t.peakGForce > 12.0f ? C_RED : C_GOLD_HI);

    if (speedUnit == 1) {
        std::snprintf(buf, sizeof(buf), "%.1f FT", std::max(0.0f, t.fallDistance) * 3.28084f);
    } else {
        std::snprintf(buf, sizeof(buf), "%.1f M", std::max(0.0f, t.fallDistance));
    }
    drawStat(ry + 94.0f * u, "FALL HEIGHT", buf, C_CYAN);

    std::snprintf(buf, sizeof(buf), "%d", std::max(0, t.brokenBones));
    drawStat(ry + 126.0f * u, "BROKEN BONES", buf, t.brokenBones > 0 ? C_RED : C_GREEN);

    // ---- Bottom Stand-Up Prompt ----
    float footY = y + cardH - 36.0f * u;
    float pGlow = 0.74f + 0.26f * std::sin(animTime * 6.5f);
    const char* prompt = t.hasMarker ? "[SPACE] STAND UP    •    [T] TELEPORT MARKER" : "[SPACE] STAND UP";
    float pSz = 15.0f * u;
    float pw = font.measure(prompt, pSz) + 40.0f * u;
    qb.rect(cx - pw * 0.5f, footY, pw, 26.0f * u, rgba(C_SMOKE_MID, 0.90f));
    qb.rect(cx - pw * 0.5f, footY, 3.0f * u, 26.0f * u, rgba(C_GOLD, 0.95f));
    font.drawAligned(qb, cx, footY + (26.0f * u - pSz) * 0.5f, pSz,
                     rgba(lerp3(C_WHITE, C_GOLD_HI, 0.35f), pGlow), prompt, 1, true, 0.10f);
}

// ---- 8. Quick Skatepedia Controls Overlay ([TAB] / [H] when Pause Menu is closed) ----
void drawQuickControlsGuide(QuadBatch& qb, const FontAtlas& font, const HudTelemetry& t,
                            int w, int h, float u) {
    if (!t.showGuide) return;

    qb.rect(0.0f, 0.0f, (float)w, (float)h, Vec4(0.02f, 0.03f, 0.045f, 0.68f));

    float gu = std::min(u, std::min((float)w / 920.0f, (float)h / 580.0f));
    float mw = 840.0f * gu;
    float mh = 492.0f * gu;
    float mx = ((float)w - mw) * 0.5f;
    float my = ((float)h - mh) * 0.5f;

    qb.rect(mx + 5.0f * gu, my + 7.0f * gu, mw, mh, Vec4(0, 0, 0, 0.55f));
    qb.rectGrad(mx, my, mw, mh, rgba(C_SMOKE_MID, 0.96f), rgba(C_SMOKE_DARK, 0.98f));
    qb.rectOutline(mx, my, mw, mh, 1.0f, Vec4(1.0f, 1.0f, 1.0f, 0.10f));
    qb.rect(mx, my, mw, 3.5f * gu, rgba(C_GOLD, 0.98f));

    float hdrH = 48.0f * gu;
    rectGradH(qb, mx, my + 3.5f * gu, mw, hdrH - 3.5f * gu,
              rgba(C_GOLD, 0.12f), rgba(C_GOLD, 0.0f));
    qb.rect(mx, my + hdrH, mw, 1.0f, Vec4(1.0f, 1.0f, 1.0f, 0.10f));

    font.draw(qb, mx + 20.0f * gu, my + 12.0f * gu, 22.0f * gu,
              rgba(C_WHITE, 1.0f), "SKATEPEDIA  //  CONTROLS & TRICK GUIDE", true, 0.14f);
    font.drawAligned(qb, mx + mw - 20.0f * gu, my + 17.0f * gu, 13.5f * gu,
                     rgba(C_GOLD_HI, 0.96f), "[TAB / H] CLOSE   •   [ESC] SETTINGS", 2, true, 0.08f);

    float colGap = 24.0f * gu;
    float colW = (mw - 44.0f * gu - colGap) * 0.5f;
    float colL = mx + 22.0f * gu;
    float colR = colL + colW + colGap;

    auto drawSec = [&](float sx, float sy, const char* title, const Vec3& col) {
        qb.rect(sx, sy + 2.0f * gu, 3.0f * gu, 13.0f * gu, rgba(col, 0.96f));
        font.draw(qb, sx + 9.0f * gu, sy, 14.5f * gu, rgba(col, 0.98f), title, true, 0.10f);
        qb.rect(sx, sy + 19.0f * gu, colW, 1.0f, Vec4(1.0f, 1.0f, 1.0f, 0.10f));
    };

    auto drawRow = [&](float sx, float sy, const char* key, const char* desc, const Vec3& col) {
        float kw = 108.0f * gu;
        float kh = 21.0f * gu;
        qb.rect(sx, sy, kw, kh, Vec4(0.11f, 0.13f, 0.17f, 0.90f));
        qb.rect(sx, sy, 2.5f * gu, kh, rgba(col, 0.92f));
        font.drawAligned(qb, sx + kw * 0.5f + 1.0f * gu, sy + 4.5f * gu, 12.0f * gu,
                         rgba(col, 0.98f), key, 1, false, 0.04f);
        font.draw(qb, sx + kw + 10.0f * gu, sy + 4.0f * gu, 13.0f * gu,
                  rgba(C_WHITE, 0.92f), desc, false, 0.0f);
    };

    float ly = my + hdrH + 14.0f * gu;
    float step = 27.0f * gu;
    drawSec(colL, ly, "KEYBOARD RIDING & FLIPS", C_GOLD); ly += 26.0f * gu;
    drawRow(colL, ly, "W / S",        "Push / Brake",                      C_GOLD); ly += step;
    drawRow(colL, ly, "A / D",        "Carve / Mid-Air Spin",              C_GOLD); ly += step;
    drawRow(colL, ly, "SPACE / CTRL", "Crouch Charge & Ollie Pop",         C_GOLD); ly += step;
    drawRow(colL, ly, "ALT / N",      "Nollie Stance Pop",                 C_GOLD); ly += step;
    drawRow(colL, ly, "ARROWS / IJKL","8-Way Flips (2x=Dbl, Air=Late)",    C_GOLD); ly += step;
    drawRow(colL, ly, "Q / E",        "Grabs (+ Dir Tweak / Fingerflip)",  C_GOLD); ly += step;
    drawRow(colL, ly, "Z / X",        "Manual / Nose Manual / Grind",      C_GOLD); ly += step;
    drawRow(colL, ly, "R",            "Powerslide / Revert / Varial",      C_GOLD); ly += step;
    drawRow(colL, ly, "SHIFT",        "Pump Transition & Downhill Tuck",   C_GOLD); ly += step;
    drawRow(colL, ly, "B  |  F  |  G","Darkslide | Walk/Caveman | Stance", C_GOLD);

    float ry = my + hdrH + 14.0f * gu;
    drawSec(colR, ry, "MOUSE FLICK-IT & GAMEPAD", C_CYAN); ry += 26.0f * gu;
    drawRow(colR, ry, "LMB DRAG",     "Flick-It Stick (Ollie/Flip/Scoop)", C_CYAN); ry += step;
    drawRow(colR, ry, "RMB / P",      "Toggle Flick-It Pointer Lock",      C_CYAN); ry += step;
    drawRow(colR, ry, "L / R STICK",  "Dual-Stick Carve & Flick-It",       C_CYAN); ry += step + 8.0f * gu;

    drawSec(colR, ry, "HALL OF MEAT (RAGDOLL BAIL)", C_RED); ry += 26.0f * gu;
    drawRow(colR, ry, "CTRL + B",     "Manual Hall of Meat Bail Dive",     C_RED); ry += step;
    drawRow(colR, ry, "1 / 2 / 3 / 4","Torpedo / Cannonball / Eagle / Judo",C_RED); ry += step;
    drawRow(colR, ry, "WASD  |  SPC", "Mid-Air Spin  |  Stand Up",         C_RED); ry += step + 8.0f * gu;

    drawSec(colR, ry, "WORLD WARPS & SETTINGS", C_GOLD_HI); ry += 26.0f * gu;
    drawRow(colR, ry, "1 - 6",        "Fast Travel 6 Port Carverton Spots",C_GOLD_HI); ry += step;
    drawRow(colR, ry, "M / T",        "Set / Teleport Session Marker",     C_GOLD_HI); ry += step;
    drawRow(colR, ry, "O / K / L / V","Outfit / Deck / Time / Camera",     C_GOLD_HI);

    font.drawAligned(qb, mx + mw * 0.5f, my + mh - 26.0f * gu, 12.5f * gu,
                     rgba(C_SUB, 0.88f),
                     "TIP: Hold [SHIFT] to pump bowls & tuck downhill on Observatory Hill • Press [ESC] for Graphics, Audio & Fast Travel!",
                     1, false, 0.0f);
}

// ---- 9. Ultra-Clean Subtle Bottom-Center Whisper Hint ----
void drawWhisperHint(QuadBatch& qb, const FontAtlas& font, const HudTelemetry& t,
                     bool showHints, int w, int h, float u) {
    if (!showHints || t.showGuide || t.hallOfMeatActive) return;
    if (!t.currentTrick.empty() && t.currentTrickTimer > 0.01f) return;

    const char* hint = "WASD Ride  •  Space Ollie  •  Arrows / Mouse Flick-It  •  1-6 Districts  •  ESC Menu";
    float sz = 12.5f * u;
    float tw = font.measure(hint, sz);
    float maxW = (float)w - 520.0f * u;
    if (tw > maxW) {
        hint = "WASD Ride  •  Space Ollie  •  1-6 Warps  •  ESC Menu";
        tw = font.measure(hint, sz);
    }
    float bw = tw + 60.0f * u;
    float bh = 22.0f * u;
    float by = (float)h - bh - 12.0f * u;
    float cx = (float)w * 0.5f;

    rectSmokeCenter(qb, cx - bw * 0.5f, by, bw, bh, C_SMOKE_DARK, 0.52f);
    font.drawAligned(qb, cx, by + (bh - sz) * 0.5f, sz, rgba(C_SUB, 0.88f), hint, 1, true, 0.04f);
}

} // namespace

void Hud::init(const char* fontPath) {
    if (initialized_) return;
    initialized_ = qb_.init();
    if (initialized_) {
        font_.init(fontPath, 42.0f);
    }
    animTime_ = 0.0f;
    displayedScore_ = 0.0f;
    smoothSpeed_ = 0.0f;
    multPulse_ = 0.0f;
    lastMult_ = 1;
    trickPop_ = 0.0f;
    lastTrick_[0] = '\0';
    gapPop_ = 0.0f;
    lastGap_[0] = '\0';
    challengePop_ = 0.0f;
    lastChallenge_[0] = '\0';
    hasTimeSample_ = false;
    lastSteadyUs_ = 0;
}

void Hud::destroy() {
    if (initialized_) {
        font_.destroy();
        qb_.destroy();
        initialized_ = false;
    }
}

void Hud::draw(const HudTelemetry& t, int w, int h) {
    GameSettings fallback;
    fallback.graphics.showFps = t.showFps;
    fallback.gameplay.showFlickAnalyzer = t.showFlickAnalyzer;
    fallback.gameplay.showTrickFeed = t.showTrickFeed;
    fallback.gameplay.showWhisperHints = t.showWhisperHints;
    fallback.gameplay.speedUnit = t.speedUnit;
    draw(t, fallback, nullptr, w, h);
}

void Hud::draw(const HudTelemetry& t, const GameSettings& settings, PauseMenu* menu, int w, int h) {
    if (!initialized_ || !font_.valid() || w <= 0 || h <= 0) return;

    // Frame-rate independent smooth animation delta
    using Clock = std::chrono::steady_clock;
    uint64_t nowUs = (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(
                         Clock::now().time_since_epoch()).count();
    float dt = 1.0f / 60.0f;
    if (hasTimeSample_ && nowUs > lastSteadyUs_) {
        dt = clampf((float)(nowUs - lastSteadyUs_) * 1e-6f, 0.0001f, 0.08f);
    }
    hasTimeSample_ = true;
    lastSteadyUs_ = nowUs;
    animTime_ += dt;

    // Smooth UI counters & trigger pulses (zero heap allocs!)
    if (t.lineScore > 0) {
        displayedScore_ = damp(displayedScore_, (float)t.lineScore, 14.0f, dt);
        if (std::fabs(displayedScore_ - (float)t.lineScore) < 1.5f) {
            displayedScore_ = (float)t.lineScore;
        }
    } else {
        displayedScore_ = 0.0f;
    }

    smoothSpeed_ = damp(smoothSpeed_, std::max(0.0f, t.speedKmh), 16.0f, dt);

    if (t.mult > lastMult_) multPulse_ = 1.0f;
    lastMult_ = std::max(1, t.mult);
    multPulse_ = std::max(0.0f, multPulse_ - dt * 2.4f);

    if (!t.currentTrick.empty() && std::strcmp(t.currentTrick.c_str(), lastTrick_) != 0) {
        trickPop_ = 1.0f;
        copyStrBuf(lastTrick_, sizeof(lastTrick_), t.currentTrick.c_str());
    } else if (t.currentTrick.empty()) {
        lastTrick_[0] = '\0';
    }
    trickPop_ = std::max(0.0f, trickPop_ - dt * 5.0f);

    if (!t.gapBanner.empty() && std::strcmp(t.gapBanner.c_str(), lastGap_) != 0) {
        gapPop_ = 1.0f;
        copyStrBuf(lastGap_, sizeof(lastGap_), t.gapBanner.c_str());
    } else if (t.gapBanner.empty()) {
        lastGap_[0] = '\0';
    }
    gapPop_ = std::max(0.0f, gapPop_ - dt * 4.0f);

    if (t.challengeBanner[0] && std::strcmp(t.challengeBanner, lastChallenge_) != 0) {
        challengePop_ = 1.0f;
        copyStrBuf(lastChallenge_, sizeof(lastChallenge_), t.challengeBanner);
    } else if (!t.challengeBanner[0]) {
        lastChallenge_[0] = '\0';
    }
    challengePop_ = std::max(0.0f, challengePop_ - dt * 3.5f);

    const float u = clampf(std::min((float)w / 1280.0f, (float)h / 720.0f), 0.72f, 1.45f);
    const float margin = 20.0f * u;
    const bool menuOpen = (menu != nullptr && menu->isOpen());

    const bool showFps   = settings.graphics.showFps;
    const bool showFlick = settings.gameplay.showFlickAnalyzer;
    const bool showFeed  = settings.gameplay.showTrickFeed;
    const bool showHints = settings.gameplay.showWhisperHints;
    const int  speedUnit = settings.gameplay.speedUnit;

    qb_.begin(w, h);

    if (!menuOpen) {
        // 1. Top-Left District & Own-The-Spot Challenge Pill
        drawTopLeftDistrict(qb_, font_, t, margin, u);

        // 2. Bottom-Left Skate 3 Score, Multiplier & Stacked Trick Feed
        drawBottomLeftCluster(qb_, font_, t, showFeed, margin, h, u, animTime_, displayedScore_, multPulse_);

        // 3. Bottom-Right Minimalist Flick-It Analyzer, Speedometer, Stance & Air
        drawBottomRightTelemetry(qb_, font_, t, showFlick, speedUnit, w, h, margin, u, animTime_, smoothSpeed_);

        // 4. Cinematic Top-Center & Lower-Center Banners
        bool gapVisible = false;
        drawBanners(qb_, font_, t, w, h, u, trickPop_, gapPop_, challengePop_, gapVisible);

        // 5. Sleek Minimal Balance Arcs (Grind / Manual / Lip)
        drawBalanceArcs(qb_, font_, t, w, h, u, animTime_, gapVisible);

        // 6. Top-Right Minimal Status Strip & [ESC] MENU Pill
        drawTopRightStatus(qb_, font_, t, showFps, w, h, u);

        // 7. Quiet Bottom-Center Whisper Hint
        drawWhisperHint(qb_, font_, t, showHints, w, h, u);

        // 8. Hall of Meat X-Ray Crash Overlay
        drawHallOfMeat(qb_, font_, t, speedUnit, w, h, u, animTime_);

        // 9. Quick Skatepedia Controls Overlay (when [TAB]/[H] toggled)
        drawQuickControlsGuide(qb_, font_, t, w, h, u);
    } else {
        // Draw interactive EA Skate 3 Pause & Settings Menu cleanly over the frozen scene
        menu->draw(qb_, t, settings, w, h);
    }

    qb_.flush();
}
