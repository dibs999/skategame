// Authentic EA Skate 3 Broadcast HUD renderer.
// Design language: EA Black Box minimal skate-video broadcast — condensed italic TrueType
// typography, warm Skate 3 gold (#F7B500), electric flow cyan (#38BDF8), soft smoky gradient
// fades, rotating circular Port Carverton mini-map radar, career/mode strips, zero heap allocs.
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
static const Vec3 C_AMBER      {0.984f, 0.573f, 0.235f}; // #FB923C Nollie / caution / traffic
static const Vec3 C_ORANGE     {0.988f, 0.545f, 0.145f}; // #FC8B25 Traffic car blip / skitch
static const Vec3 C_CYAN       {0.220f, 0.741f, 0.973f}; // #38BDF8 Flow / Flick-It / Switch
static const Vec3 C_VIOLET     {0.655f, 0.545f, 0.980f}; // #A78BFA Fakie
static const Vec3 C_MAGENTA    {0.955f, 0.275f, 0.745f}; // #F446BE Deathrace gate beacon
static const Vec3 C_GREEN      {0.133f, 0.773f, 0.369f}; // #22C55E Sweet-spot / Owned / AI skater
static const Vec3 C_EMERALD    {0.165f, 0.855f, 0.485f}; // #2ADA7C AI skater radar blip
static const Vec3 C_RED        {0.937f, 0.267f, 0.267f}; // #EF4444 Danger / Hall of Meat

inline Vec4 rgba(const Vec3& c, float a) { return Vec4(c.x, c.y, c.z, a); }

inline Vec3 lerp3(const Vec3& a, const Vec3& b, float t) {
    return a.lerp(b, clampf(t, 0.0f, 1.0f));
}

inline float fitTextPx(const FontAtlas& font, const char* txt, float basePx, float maxW) {
    if (!txt || !txt[0] || maxW <= 4.0f) return basePx;
    float w = font.measure(txt, basePx);
    if (w <= maxW || w <= 1.0f) return basePx;
    return std::max(8.5f, basePx * (maxW / w));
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

inline void drawDiamond(QuadBatch& qb, const Vec2& c, float r, const Vec4& col) {
    Vec2 t(c.x, c.y - r);
    Vec2 ri(c.x + r, c.y);
    Vec2 b(c.x, c.y + r);
    Vec2 l(c.x - r, c.y);
    qb.tri(t, ri, b, col);
    qb.tri(t, b, l, col);
}

inline void drawStar4(QuadBatch& qb, const Vec2& c, float outerR, float innerR, const Vec4& col) {
    Vec2 n(c.x, c.y - outerR), e(c.x + outerR, c.y), s(c.x, c.y + outerR), w(c.x - outerR, c.y);
    Vec2 ne(c.x + innerR, c.y - innerR), se(c.x + innerR, c.y + innerR);
    Vec2 sw(c.x - innerR, c.y + innerR), nw(c.x - innerR, c.y - innerR);
    qb.tri(c, nw, n, col); qb.tri(c, n, ne, col);
    qb.tri(c, ne, e, col); qb.tri(c, e, se, col);
    qb.tri(c, se, s, col); qb.tri(c, s, sw, col);
    qb.tri(c, sw, w, col); qb.tri(c, w, nw, col);
}

// Analytic line-segment clip to circle |p| <= r, drawn offset from `center`
inline void drawClippedRadarLine(QuadBatch& qb, const Vec2& center, float r,
                                 const Vec2& a, const Vec2& b,
                                 float thickness, const Vec4& col) {
    Vec2 d = b - a;
    float A = d.dot(d);
    if (A < 1e-5f) return;
    float B = 2.0f * a.dot(d);
    float C = a.dot(a) - r * r;
    float disc = B * B - 4.0f * A * C;
    if (disc <= 0.0f) return;
    float sq = std::sqrt(disc);
    float inv2A = 0.5f / A;
    float t0 = std::max(0.0f, (-B - sq) * inv2A);
    float t1 = std::min(1.0f, (-B + sq) * inv2A);
    if (t1 <= t0 + 1e-4f) return;
    qb.line(center + a + d * t0, center + a + d * t1, thickness, col);
}

// Zero-allocation integer formatting with thousands commas ("42,500")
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

// Zero-allocation broadcast stopwatch formatting ("00:24.8")
void formatRaceTime(float sec, char* out, size_t cap) {
    if (cap == 0) return;
    if (sec < 0.0f) sec = 0.0f;
    int totalTenths = (int)(sec * 10.0f + 0.5f);
    int mins = totalTenths / 600;
    int secs = (totalTenths / 10) % 60;
    int tenths = totalTenths % 10;
    std::snprintf(out, cap, "%02d:%02d.%d", mins, secs, tenths);
}

const char* fallbackDropperKindName(int kind) {
    switch (kind) {
        case 0:  return "KICKER";
        case 1:  return "QUARTERPIPE";
        case 2:  return "FLATBAR RAIL";
        case 3:  return "WAXED LEDGE";
        case 4:  return "A-FRAME FUNBOX";
        default: return "KICKER";
    }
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

// ---- 1. Top-Left: District, Board Sales Career, Gaps, Secrets & Own-The-Spot Pill ----
// Returns bottom Y so the Circular Mini-Map Radar stacks cleanly below with zero overlap.
float drawTopLeftDistrict(QuadBatch& qb, const FontAtlas& font, const HudTelemetry& t,
                          float margin, float u) {
    const char* distName = t.districtName[0] ? t.districtName : "DOWNTOWN CARVERTON";
    bool hasSpot = (t.spotName[0] != '\0' && t.spotOwnTarget > 0);

    float x = margin;
    float y = margin;
    float distSz = 17.5f * u;
    float subSz  = 12.2f * u;

    char salesNum[24];
    formatScoreCommas(t.boardSales, salesNum, sizeof(salesNum));
    char salesBuf[40];
    std::snprintf(salesBuf, sizeof(salesBuf), "BOARDS: %s", salesNum);

    char gapBuf[32];
    std::snprintf(gapBuf, sizeof(gapBuf), "GAPS %d/%d", std::max(0, t.gapsFound), std::max(1, t.gapsTotal));

    int secFound = std::max(0, t.secretsFound);
    int secTotal = std::max(1, t.secretsTotal);
    char secretBuf[32];
    std::snprintf(secretBuf, sizeof(secretBuf), "SECRETS %d/%d", secFound, secTotal);

    float distW   = font.measure(distName, distSz);
    float salesW  = font.measure(salesBuf, subSz);
    float gapW    = font.measure(gapBuf, subSz);
    float secretW = font.measure(secretBuf, subSz);
    float row2W   = 22.0f * u + salesW + 14.0f * u + gapW + 14.0f * u + secretW + 26.0f * u;

    char spotBuf[72];
    spotBuf[0] = '\0';
    float row3W = 0.0f;
    const char* badge = nullptr;
    Vec3 badgeCol = C_CYAN;
    float badgeW = 0.0f;
    int target = 0;
    float prog = 0.0f;

    if (hasSpot) {
        badge = t.spotKilled ? "KILLED" : (t.spotOwned ? "OWNED" : "SPOT");
        badgeCol = t.spotKilled ? C_GOLD : (t.spotOwned ? C_GREEN : C_CYAN);
        badgeW = font.measure(badge, 10.5f * u) + 12.0f * u;

        target = t.spotOwned ? std::max(t.spotOwnTarget, t.spotKillTarget) : t.spotOwnTarget;
        int curBest = std::max(t.spotBestScore, t.lineScore);
        prog = (target > 0) ? clampf((float)curBest / (float)target, 0.0f, 1.0f) : 0.0f;
        if (t.spotKilled) prog = 1.0f;

        char shortSpot[28];
        copyTruncated(shortSpot, sizeof(shortSpot), t.spotName, 24);
        if (t.spotKilled) {
            std::snprintf(spotBuf, sizeof(spotBuf), "%s  •  KILLED", shortSpot);
        } else {
            char tgtStr[24];
            formatScoreCommas(target, tgtStr, sizeof(tgtStr));
            std::snprintf(spotBuf, sizeof(spotBuf), "%s  •  %s %s",
                          shortSpot, t.spotOwned ? "KILL" : "OWN", tgtStr);
        }
        row3W = 12.0f * u + badgeW + 8.0f * u + font.measure(spotBuf, 11.2f * u) + 28.0f * u;
    }

    float stripW = std::max({270.0f * u, distW + 58.0f * u, row2W, row3W});
    float stripH = hasSpot ? 68.0f * u : 44.0f * u;

    // Soft left-fading broadcast smoke strip
    rectGradH(qb, x, y, stripW, stripH, rgba(C_SMOKE_DARK, 0.74f), rgba(C_SMOKE_DARK, 0.0f));
    qb.rect(x, y, 3.0f * u, stripH, rgba(C_GOLD, 0.96f));

    // Row 1: District Title
    font.draw(qb, x + 12.0f * u, y + 4.0f * u, distSz, rgba(C_WHITE, 0.98f), distName, true, 0.14f);

    // Row 2: Board Sales Career Counter + Gap Discovery Counter + Secret Spots Counter
    float row2Y = y + 24.0f * u;
    qb.circle({x + 15.0f * u, row2Y + subSz * 0.50f}, 2.7f * u, rgba(C_GOLD, 0.96f), 10);
    font.draw(qb, x + 22.0f * u, row2Y, subSz, rgba(C_GOLD_HI, 0.98f), salesBuf, true, 0.08f);

    float sepX = x + 22.0f * u + salesW + 7.0f * u;
    qb.circle({sepX, row2Y + subSz * 0.50f}, 1.5f * u, rgba(C_SUB, 0.55f), 8);
    font.draw(qb, sepX + 7.0f * u, row2Y, subSz, rgba(C_SUB, 0.94f), gapBuf, true, 0.04f);

    float sep2X = sepX + 7.0f * u + gapW + 7.0f * u;
    qb.circle({sep2X, row2Y + subSz * 0.50f}, 1.5f * u, rgba(C_GOLD, 0.65f), 8);
    Vec3 secCol = (secFound >= secTotal) ? C_GREEN : C_GOLD_HI;
    font.draw(qb, sep2X + 7.0f * u, row2Y, subSz, rgba(secCol, 0.96f), secretBuf, true, 0.06f);

    // Row 3: Compact Own-The-Spot badge + progress bar
    if (hasSpot && badge) {
        float row3Y = y + 43.0f * u;
        float bSz = 10.5f * u;
        drawSlantPill(qb, x + 12.0f * u, row3Y, badgeW, 13.5f * u, 3.0f * u, rgba(badgeCol, 0.92f));
        font.drawAligned(qb, x + 12.0f * u + badgeW * 0.5f, row3Y + 1.2f * u, bSz,
                         Vec4(0.04f, 0.05f, 0.07f, 1.0f), badge, 1, false, 0.08f);

        font.draw(qb, x + 12.0f * u + badgeW + 7.0f * u, row3Y + 0.5f * u, 11.2f * u,
                  rgba(C_SUB, 0.92f), spotBuf, true, 0.0f);

        float progY = y + 60.5f * u;
        float barW = std::min(228.0f * u, stripW - 32.0f * u);
        qb.rect(x + 12.0f * u, progY, barW, 3.0f * u, Vec4(1.0f, 1.0f, 1.0f, 0.14f));
        if (prog > 0.005f) {
            qb.rect(x + 12.0f * u, progY, barW * prog, 3.0f * u, rgba(badgeCol, 0.95f));
        }
    }

    return y + stripH;
}

// ---- 1B. Sleek Circular EA Skate 3 Mini-Map Radar (Mid-Left below District Pill) ----
void drawMinimapRadar(QuadBatch& qb, const FontAtlas& font, const HudTelemetry& t,
                      bool showMinimap, float topLeftBottomY, float margin, int h,
                      float u, float animTime, float radarYaw) {
    if (!showMinimap || t.hallOfMeatActive || t.showGuide) return;

    const float R = 54.0f * u;
    const float cx = margin + R + 4.0f * u;
    const float cy = topLeftBottomY + 18.0f * u + R;

    // Safety guard for ultra-short windows so radar never touches bottom-left score cluster
    const float scoreTopApprox = (float)h - margin - 92.0f * u;
    if (cy + R + 12.0f * u > scoreTopApprox) return;

    const Vec2 center{cx, cy};
    const float innerR = R - 2.5f * u;
    const float radarRange = 92.0f; // meters from center to outer rim
    const float invRange = 1.0f / radarRange;

    // World basis for player heading (math3d.h: fwd=(cos yaw, sin yaw), right=(-sin yaw, cos yaw))
    const float cosY = std::cos(radarYaw);
    const float sinY = std::sin(radarYaw);

    auto worldDeltaToRadar = [&](float dx, float dz) -> Vec2 {
        float localFwd   =  dx * cosY + dz * sinY; // +fwd -> UP (-screenY)
        float localRight = -dx * sinY + dz * cosY; // +right -> RIGHT (+screenX)
        return Vec2{localRight * invRange * innerR, -localFwd * invRange * innerR};
    };

    // 1. Dark-translucent circular base + subtle outer halo
    qb.circle(center, R + 3.5f * u, rgba(C_SMOKE_DARK, 0.34f), 40);
    qb.circle(center, R, rgba(C_SMOKE_DARK, 0.74f), 40);

    // 2. Subtle rotating & scrolling world road grid crosshairs (35m world spacing)
    const float gridStep = 35.0f;
    const float baseGx = std::floor(t.playerX / gridStep) * gridStep;
    const float baseGz = std::floor(t.playerZ / gridStep) * gridStep;
    const Vec4 gridCol(1.0f, 1.0f, 1.0f, 0.075f);
    for (int g = -3; g <= 3; ++g) {
        float wx = baseGx + (float)g * gridStep;
        Vec2 a = worldDeltaToRadar(wx - t.playerX, -radarRange * 1.45f);
        Vec2 b = worldDeltaToRadar(wx - t.playerX,  radarRange * 1.45f);
        drawClippedRadarLine(qb, center, innerR - 1.0f * u, a, b, 1.0f, gridCol);

        float wz = baseGz + (float)g * gridStep;
        Vec2 c = worldDeltaToRadar(-radarRange * 1.45f, wz - t.playerZ);
        Vec2 d = worldDeltaToRadar( radarRange * 1.45f, wz - t.playerZ);
        drawClippedRadarLine(qb, center, innerR - 1.0f * u, c, d, 1.0f, gridCol);
    }

    // 3. Subtle concentric distance ring + crosshair ticks
    qb.arc(center, innerR * 0.54f, 1.0f, 0.0f, TAU, Vec4(1.0f, 1.0f, 1.0f, 0.07f), 32);
    qb.line({cx - 9.0f * u, cy}, {cx + 9.0f * u, cy}, 1.0f, Vec4(1.0f, 1.0f, 1.0f, 0.09f));
    qb.line({cx, cy - 9.0f * u}, {cx, cy + 9.0f * u}, 1.0f, Vec4(1.0f, 1.0f, 1.0f, 0.09f));

    // 4. Subtle forward field-of-view cone pointing UP
    {
        float coneR = innerR * 0.66f;
        float coneHalf = 0.44f;
        Vec2 tipL(cx - std::sin(coneHalf) * coneR, cy - std::cos(coneHalf) * coneR);
        Vec2 tipR(cx + std::sin(coneHalf) * coneR, cy - std::cos(coneHalf) * coneR);
        qb.ensureSolid();
        QuadVert2D vc{cx, cy, C_GOLD.x, C_GOLD.y, C_GOLD.z, 0.14f, 0.0f, 0.0f};
        QuadVert2D vl{tipL.x, tipL.y, C_GOLD.x, C_GOLD.y, C_GOLD.z, 0.0f, 0.0f, 0.0f};
        QuadVert2D vr{tipR.x, tipR.y, C_GOLD.x, C_GOLD.y, C_GOLD.z, 0.0f, 0.0f, 0.0f};
        qb.verts.push_back(vc); qb.verts.push_back(vl); qb.verts.push_back(vr);
    }

    // 5. Outer radar rim + Skate 3 gold top heading accent arc
    qb.arc(center, R, std::max(1.2f, 1.6f * u), 0.0f, TAU, Vec4(1.0f, 1.0f, 1.0f, 0.22f), 40);
    qb.arc(center, R, std::max(1.8f, 2.2f * u), -PI * 0.5f - 0.36f, -PI * 0.5f + 0.36f,
           rgba(C_GOLD, 0.90f), 12);

    // 6. Cardinal ticks (E/S/W) + Rotating North ('N') Compass Badge on Rim
    // World North = (0, -1): localFwd = -sinY, localRight = -cosY
    auto drawRimTick = [&](float dx, float dz, float len, const Vec4& col) {
        float lf =  dx * cosY + dz * sinY;
        float lr = -dx * sinY + dz * cosY;
        Vec2 dir(lr, -lf);
        qb.line(center + dir * (R - len), center + dir * (R + 1.0f * u), std::max(1.2f, 1.5f * u), col);
    };
    drawRimTick( 1.0f,  0.0f, 4.0f * u, Vec4(1.0f, 1.0f, 1.0f, 0.28f)); // E
    drawRimTick( 0.0f,  1.0f, 4.0f * u, Vec4(1.0f, 1.0f, 1.0f, 0.28f)); // S
    drawRimTick(-1.0f,  0.0f, 4.0f * u, Vec4(1.0f, 1.0f, 1.0f, 0.28f)); // W

    // 7. Color-Coded World Blips (0=car, 1=aiSkater, 2=gap, 3=marker, 4=gate, 5=prop, 6=SecretSpot star)
    int blipN = std::max(0, std::min(t.blipCount, (int)HudTelemetry::MAX_MINIMAP_BLIPS));
    for (int i = 0; i < blipN; ++i) {
        const MinimapBlip& b = t.blips[i];
        Vec2 rel = worldDeltaToRadar(b.x - t.playerX, b.z - t.playerZ);
        float dPx = rel.len();
        bool isBeacon = (b.kind == 3 || b.kind == 4); // Session marker & Deathrace gate stay pinned on rim!
        float maxR = innerR - 4.0f * u;

        float edgeAlpha = 1.0f;
        if (dPx > maxR) {
            if (!isBeacon) {
                if (dPx > innerR * 1.08f) continue;
                edgeAlpha = clampf(1.0f - (dPx - maxR) / (innerR * 0.14f), 0.0f, 1.0f);
                if (edgeAlpha <= 0.05f) continue;
            }
            rel = rel * (maxR / std::max(1e-4f, dPx));
        }

        Vec2 p = center + rel;
        switch (b.kind) {
            case 0: { // Orange moving car
                float r = 3.2f * u;
                qb.circle(p, r + 1.0f * u, rgba(C_SMOKE_DARK, 0.80f * edgeAlpha), 10);
                qb.circle(p, r, rgba(C_ORANGE, 0.96f * edgeAlpha), 10);
                break;
            }
            case 1: { // Emerald AI skater
                float r = 2.9f * u;
                qb.circle(p, r + 1.0f * u, rgba(C_SMOKE_DARK, 0.78f * edgeAlpha), 10);
                qb.circle(p, r, rgba(C_EMERALD, 0.96f * edgeAlpha), 10);
                break;
            }
            case 2: { // Cyan gap
                float r = 3.2f * u;
                drawDiamond(qb, p, r + 0.9f * u, rgba(C_SMOKE_DARK, 0.72f * edgeAlpha));
                drawDiamond(qb, p, r, rgba(C_CYAN, 0.94f * edgeAlpha));
                break;
            }
            case 3: { // Gold session marker
                float pulse = 0.65f + 0.35f * std::sin(animTime * 5.0f);
                qb.circle(p, 6.2f * u, rgba(C_GOLD, 0.25f * pulse), 12);
                drawDiamond(qb, p, 4.2f * u, rgba(C_SMOKE_DARK, 0.85f));
                drawDiamond(qb, p, 3.4f * u, rgba(C_GOLD, 1.0f));
                break;
            }
            case 4: { // Magenta Deathrace checkpoint gate
                float pulse = 0.55f + 0.45f * std::sin(animTime * 8.0f);
                qb.circle(p, (6.5f + 2.0f * pulse) * u, rgba(C_MAGENTA, 0.32f * pulse), 14);
                qb.circle(p, 4.2f * u, rgba(C_MAGENTA, 0.98f), 12);
                qb.circle(p, 1.9f * u, rgba(C_WHITE, 1.0f), 10);
                break;
            }
            case 5: { // White dropped prop
                float s = 2.6f * u;
                qb.rect(p.x - s - 0.8f * u, p.y - s - 0.8f * u, (s + 0.8f * u) * 2.0f, (s + 0.8f * u) * 2.0f,
                        rgba(C_SMOKE_DARK, 0.78f * edgeAlpha));
                qb.rect(p.x - s, p.y - s, s * 2.0f, s * 2.0f, rgba(C_WHITE, 0.94f * edgeAlpha));
                break;
            }
            case 6: { // Glowing golden star for undiscovered Secret Spot!
                float pulse = 0.65f + 0.35f * std::sin(animTime * 6.5f + (float)i * 0.9f);
                qb.circle(p, (6.4f + 1.8f * pulse) * u, rgba(C_GOLD, 0.30f * pulse * edgeAlpha), 14);
                drawStar4(qb, p, 6.4f * u, 2.3f * u, rgba(C_SMOKE_DARK, 0.86f * edgeAlpha));
                drawStar4(qb, p, 5.4f * u, 1.8f * u, rgba(C_GOLD_HI, 0.98f * edgeAlpha));
                qb.circle(p, 1.6f * u, rgba(C_WHITE, 0.96f * edgeAlpha), 8);
                break;
            }
            default:
                qb.circle(p, 2.5f * u, rgba(C_WHITE, 0.85f * edgeAlpha), 8);
                break;
        }
    }

    // 8. Center Player Directional Arrow (always points UP = forward travel direction)
    {
        float aw = 5.4f * u;
        float ah = 7.2f * u;
        Vec2 tip(cx, cy - ah);
        Vec2 lft(cx - aw, cy + ah * 0.68f);
        Vec2 rgt(cx + aw, cy + ah * 0.68f);
        Vec2 notch(cx, cy + ah * 0.26f);

        // Crisp dark outline backing
        qb.tri(tip + Vec2(0.0f, -1.6f * u), lft + Vec2(-1.4f * u, 1.2f * u), notch + Vec2(0.0f, 1.2f * u),
               rgba(C_SMOKE_DARK, 0.92f));
        qb.tri(tip + Vec2(0.0f, -1.6f * u), notch + Vec2(0.0f, 1.2f * u), rgt + Vec2(1.4f * u, 1.2f * u),
               rgba(C_SMOKE_DARK, 0.92f));
        // Two-tone gold & bright white directional chevron
        qb.tri(tip, lft, notch, rgba(C_GOLD, 1.0f));
        qb.tri(tip, notch, rgt, rgba(C_WHITE, 0.98f));
    }

    // 9. North ('N') Compass Pill drawn last on rim so it stays ultra-legible over blips
    {
        Vec2 northDir(-cosY, sinY); // world (0, -1) in radar screen space
        Vec2 nPos = center + northDir * R;
        float nR = 8.2f * u;
        qb.circle(nPos, nR, rgba(C_SMOKE_DARK, 0.95f), 14);
        qb.arc(nPos, nR, 1.1f * u, 0.0f, TAU, rgba(C_GOLD, 0.90f), 14);
        float nSz = 10.5f * u;
        font.drawAligned(qb, nPos.x, nPos.y - nSz * 0.50f, nSz,
                         rgba(C_GOLD_HI, 1.0f), "N", 1, false, 0.06f);
    }
}

// ---- 1C. Top-Center Active Mode Live Timer + Gate Split Strip ----
// Returns bottom Y (or 0 if inactive) so top-center banners stack cleanly underneath.
float drawActiveModeStrip(QuadBatch& qb, const FontAtlas& font, const HudTelemetry& t,
                          int w, float margin, float u, float animTime) {
    if ((t.activeMode != 1 && t.activeMode != 2) || t.hallOfMeatActive) return 0.0f;

    const float cx = (float)w * 0.5f;
    const float y = margin;
    const float bh = 38.0f * u;

    char timeBuf[24];
    formatRaceTime(t.modeTimer, timeBuf, sizeof(timeBuf));

    if (t.activeMode == 1) {
        // OWN THE SPOT 60S LIVE BROADCAST STRIP
        bool lowTime = (t.modeTimer > 0.0f && t.modeTimer < 10.0f);
        float pulse = lowTime ? (0.65f + 0.35f * std::sin(animTime * 14.0f)) : 1.0f;

        int target = t.spotOwned ? std::max(t.spotOwnTarget, t.spotKillTarget) : t.spotOwnTarget;
        int curBest = std::max(t.spotBestScore, t.lineScore);
        char curStr[24], tgtStr[24], splitBuf[64];
        formatScoreCommas(curBest, curStr, sizeof(curStr));
        formatScoreCommas(target, tgtStr, sizeof(tgtStr));
        if (target > 0) {
            std::snprintf(splitBuf, sizeof(splitBuf), "%s %s / %s",
                          t.spotOwned ? "KILL" : "OWN", curStr, tgtStr);
        } else {
            std::snprintf(splitBuf, sizeof(splitBuf), "SCORE %s", curStr);
        }

        const char* tag = "OWN THE SPOT";
        float tagSz   = 12.0f * u;
        float timerSz = 22.0f * u;
        float splitSz = 13.5f * u;
        float tagW    = font.measure(tag, tagSz) + 20.0f * u;
        float timerW  = font.measure(timeBuf, timerSz);
        float splitW  = font.measure(splitBuf, splitSz);
        float innerW  = tagW + 16.0f * u + timerW + 18.0f * u + splitW;
        float bw      = innerW + 74.0f * u;

        rectSmokeCenter(qb, cx - bw * 0.5f, y, bw, bh, C_SMOKE_DARK, 0.80f);
        qb.rect(cx - innerW * 0.5f, y, innerW, 2.4f * u, rgba(lowTime ? C_RED : C_GOLD, 0.96f));

        float curX = cx - innerW * 0.5f;
        drawSlantPill(qb, curX, y + 8.0f * u, tagW, 22.0f * u, 4.5f * u, rgba(C_GOLD, 0.94f));
        font.drawAligned(qb, curX + tagW * 0.5f, y + 12.5f * u, tagSz,
                         Vec4(0.04f, 0.05f, 0.07f, 1.0f), tag, 1, false, 0.10f);
        curX += tagW + 16.0f * u;

        font.draw(qb, curX, y + (bh - timerSz) * 0.5f, timerSz,
                  rgba(lowTime ? C_RED : C_WHITE, pulse), timeBuf, true, 0.14f);
        curX += timerW + 18.0f * u;

        font.draw(qb, curX, y + (bh - splitSz) * 0.5f + 1.0f * u, splitSz,
                  rgba(t.spotKilled ? C_GOLD : (t.spotOwned ? C_GREEN : C_GOLD_HI), 0.96f),
                  splitBuf, true, 0.08f);
        return y + bh;
    }

    // DEATHRACE LIVE TIMER + GATE SPLIT BROADCAST STRIP
    int gTot = std::max(1, t.raceGateTotal);
    int gCur = clampf((float)t.raceGate, 0.0f, (float)gTot);
    char gateBuf[28];
    std::snprintf(gateBuf, sizeof(gateBuf), "GATE %d/%d", gCur, gTot);

    char bestBuf[32];
    if (t.bestRaceTime > 0.01f) {
        char bt[20];
        formatRaceTime(t.bestRaceTime, bt, sizeof(bt));
        std::snprintf(bestBuf, sizeof(bestBuf), "BEST %s", bt);
    } else {
        std::snprintf(bestBuf, sizeof(bestBuf), "BEST --:--.-");
    }

    const char* tag = "DEATHRACE";
    float tagSz   = 12.0f * u;
    float gateSz  = 14.5f * u;
    float timerSz = 22.0f * u;
    float bestSz  = 13.0f * u;

    float tagW   = font.measure(tag, tagSz) + 20.0f * u;
    float gateW  = font.measure(gateBuf, gateSz);
    float timerW = font.measure(timeBuf, timerSz);
    float bestW  = font.measure(bestBuf, bestSz);
    float innerW = tagW + 14.0f * u + gateW + 16.0f * u + timerW + 16.0f * u + bestW;
    float bw     = innerW + 76.0f * u;

    rectSmokeCenter(qb, cx - bw * 0.5f, y, bw, bh, C_SMOKE_DARK, 0.82f);
    qb.rect(cx - innerW * 0.5f, y, innerW, 2.4f * u, rgba(C_MAGENTA, 0.96f));

    float curX = cx - innerW * 0.5f;
    drawSlantPill(qb, curX, y + 8.0f * u, tagW, 22.0f * u, 4.5f * u, rgba(C_MAGENTA, 0.94f));
    font.drawAligned(qb, curX + tagW * 0.5f, y + 12.5f * u, tagSz,
                     rgba(C_WHITE, 1.0f), tag, 1, false, 0.10f);
    curX += tagW + 14.0f * u;

    font.draw(qb, curX, y + (bh - gateSz) * 0.5f + 0.5f * u, gateSz,
              rgba(C_GOLD_HI, 0.98f), gateBuf, true, 0.12f);
    curX += gateW + 16.0f * u;

    font.draw(qb, curX, y + (bh - timerSz) * 0.5f, timerSz,
              rgba(C_WHITE, 1.0f), timeBuf, true, 0.14f);
    curX += timerW + 16.0f * u;

    font.draw(qb, curX, y + (bh - bestSz) * 0.5f + 1.0f * u, bestSz,
              rgba(C_CYAN, 0.94f), bestBuf, true, 0.08f);

    return y + bh;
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

    float flowY = scoreY + scoreH - 6.5f * u;
    float flowH = 3.0f * u;
    float flowProg = (shownMult >= 5) ? 1.0f : clampf(t.flowProgress, 0.0f, 1.0f);
    qb.rect(barX, flowY, barW, flowH, Vec4(1.0f, 1.0f, 1.0f, 0.09f));
    if (flowProg > 0.005f) {
        rectGradH(qb, barX, flowY, barW * flowProg, flowH,
                  rgba(C_CYAN, 0.94f), rgba(C_GOLD, 0.98f));
    }

    // C. Compact Total & Best Line sub-line
    char totStr[24], bestStr[24], subBuf[72];
    formatScoreCommas(t.totalScore, totStr, sizeof(totStr));
    formatScoreCommas(t.bestLine, bestStr, sizeof(bestStr));
    std::snprintf(subBuf, sizeof(subBuf), "TOTAL  %s   •   BEST  %s", totStr, bestStr);

    float subSz = 12.5f * u;
    float subW = font.measure(subBuf, subSz) + 34.0f * u;
    rectGradH(qb, x, subY, subW, subRowH, rgba(C_SMOKE_DARK, 0.56f), rgba(C_SMOKE_DARK, 0.0f));
    font.draw(qb, x + 8.0f * u, subY + (subRowH - subSz) * 0.5f, subSz,
              rgba(C_SUB, 0.92f), subBuf, true, 0.06f);

    // D. Stacked Smooth Trick History Feed
    if (!showFeed || t.feed.empty()) return;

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

    // B. Minimalist Translucent Flick-It Trick Analyzer
    float rightEdge = speedoCx + speedoR;
    if (showFlick) {
        float gateCx = speedoCx - speedoR - gateR - 14.0f * u;
        float gateCy = speedoCy + 3.0f * u;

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

    // C. Compact Slanted Stance Pill above Speedometer (+ Fakie Rollback Flash highlight)
    const bool isOnFoot = (t.onFoot || t.offBoard || t.state == S_WALK);
    const char* stanceText = (t.baseStance == STANCE_GOOFY) ? "GOOFY" : "REGULAR";
    Vec3 stanceCol = C_GOLD;
    if (isOnFoot) {
        stanceText = t.sprinting ? "SPRINTING" : "ON FOOT";
        stanceCol = t.sprinting ? C_GOLD_HI : C_EMERALD;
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

    if (t.fakieRollbackFlash && !isOnFoot) {
        float flashPulse = 0.65f + 0.35f * std::sin(animTime * 18.0f);
        rectGradH(qb, stX - 8.0f * u, stY - 1.5f * u, stW + 8.0f * u, stH + 3.0f * u,
                  rgba(stanceCol, 0.0f), rgba(stanceCol, 0.36f * flashPulse));
    }
    rectGradH(qb, stX, stY, stW, stH, rgba(C_SMOKE_DARK, 0.0f), rgba(C_SMOKE_DARK, 0.74f));
    qb.rect(rightEdge - 3.0f * u, stY, 3.0f * u, stH, rgba(stanceCol, 0.96f));
    font.drawAligned(qb, rightEdge - 11.0f * u, stY + (stH - stSz) * 0.5f, stSz,
                     rgba(t.fakieRollbackFlash && !isOnFoot ? C_GOLD_HI : C_WHITE, 0.98f),
                     stanceText, 2, true, 0.12f);

    // C2. Prominent On-Foot / Skate Switch Interactive Pill right above the Stance Badge
    float modePillH = 22.0f * u;
    float modePillY = stY - modePillH - 5.0f * u;
    if (isOnFoot) {
        const char* modeTxt = t.sprinting
            ? "SPRINTING  •  [F] SKATE  •  [SPACE] JUMP"
            : "ON FOOT  •  [F] SKATE  •  [SHIFT] SPRINT  •  [SPACE] JUMP";
        float mSz = fitTextPx(font, modeTxt, 11.8f * u, std::max(200.0f * u, (float)w * 0.42f));
        float mW  = font.measure(modeTxt, mSz) + 28.0f * u;
        float mX  = rightEdge - mW;
        float pulse = t.sprinting ? (0.76f + 0.24f * std::sin(animTime * 10.0f)) : 0.92f;
        Vec3 accent = t.sprinting ? C_GOLD_HI : C_EMERALD;

        rectGradH(qb, mX, modePillY, mW, modePillH,
                  rgba(C_SMOKE_DARK, 0.68f), rgba(C_SMOKE_DARK, 0.88f));
        rectGradH(qb, mX, modePillY, mW, modePillH,
                  rgba(accent, 0.22f * pulse), rgba(accent, 0.08f * pulse));
        qb.rect(mX, modePillY, 3.0f * u, modePillH, rgba(accent, 0.98f));
        qb.rect(rightEdge - 3.0f * u, modePillY, 3.0f * u, modePillH, rgba(accent, 0.98f));
        qb.rectOutline(mX, modePillY, mW, modePillH, 1.0f, rgba(accent, 0.48f * pulse));
        font.drawAligned(qb, rightEdge - 11.0f * u, modePillY + (modePillH - mSz) * 0.5f, mSz,
                         rgba(t.sprinting ? C_GOLD_HI : C_WHITE, 0.98f), modeTxt, 2, true, 0.08f);
    } else {
        const char* walkPrompt = "[F] WALK";
        float mSz = 12.2f * u;
        float mW  = std::max(84.0f * u, font.measure(walkPrompt, mSz) + 26.0f * u);
        float mX  = rightEdge - mW;

        rectGradH(qb, mX, modePillY, mW, modePillH,
                  rgba(C_SMOKE_DARK, 0.14f), rgba(C_SMOKE_DARK, 0.72f));
        qb.rect(rightEdge - 3.0f * u, modePillY, 3.0f * u, modePillH, rgba(C_EMERALD, 0.88f));
        qb.rectOutline(mX, modePillY, mW, modePillH, 1.0f, Vec4(1.0f, 1.0f, 1.0f, 0.12f));
        font.drawAligned(qb, rightEdge - 11.0f * u, modePillY + (modePillH - mSz) * 0.5f, mSz,
                         rgba(C_SUB, 0.96f), walkPrompt, 2, true, 0.10f);
    }

    // D. Floating Air Time & Height Readout (when airborne; stacked cleanly above Walk pill)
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
        float aY  = modePillY - aH - 5.0f * u;

        rectGradH(qb, aX, aY, aW, aH, rgba(C_SMOKE_DARK, 0.0f), rgba(C_SMOKE_DARK, 0.78f));
        qb.rect(rightEdge - 3.0f * u, aY, 3.0f * u, aH, rgba(C_CYAN, 0.96f));
        font.drawAligned(qb, rightEdge - 11.0f * u, aY + (aH - aSz) * 0.5f, aSz,
                         rgba(C_CYAN, 0.98f), airBuf, 2, true, 0.12f);
    }
}

// ---- 4. Top-Center & Lower-Center Cinematic Broadcast Banners ----
void drawBanners(QuadBatch& qb, const FontAtlas& font, const HudTelemetry& t,
                 int w, int h, float u, float animTime, float activeModeBottomY,
                 float trickPop, float gapPop, float challengePop, float milestonePop,
                 bool& outGapVisible) {
    outGapVisible = false;
    const float cx = (float)w * 0.5f;
    float topY = (activeModeBottomY > 1.0f) ? (activeModeBottomY + 10.0f * u) : (22.0f * u);

    // A. Top-Center District Arrival Banner
    if (t.districtBannerTimer > 0.01f && t.districtName[0] && !t.hallOfMeatActive) {
        float fade = clampf(t.districtBannerTimer / 0.65f, 0.0f, 1.0f);
        float titleSz = 26.0f * u;
        float subSz   = 13.0f * u;
        float tw = font.measure(t.districtName, titleSz);
        float sw = t.districtSub[0] ? font.measure(t.districtSub, subSz) : 0.0f;
        float bw = std::max(280.0f * u, std::max(tw, sw) + 110.0f * u);
        float bh = t.districtSub[0] ? 52.0f * u : 38.0f * u;

        rectSmokeCenter(qb, cx - bw * 0.5f, topY, bw, bh, C_SMOKE_DARK, 0.68f * fade);
        float ruleW = std::min(bw * 0.45f, 160.0f * u);
        qb.rect(cx - ruleW * 0.5f, topY, ruleW, 2.5f * u, rgba(C_GOLD, 0.95f * fade));

        font.drawAligned(qb, cx, topY + 6.0f * u, titleSz,
                         rgba(C_WHITE, fade), t.districtName, 1, true, 0.16f);
        if (t.districtSub[0]) {
            font.drawAligned(qb, cx, topY + 33.0f * u, subSz,
                             rgba(C_GOLD_HI, 0.92f * fade), t.districtSub, 1, true, 0.06f);
        }
        topY += bh + 8.0f * u;
    }

    // A2. Dazzling Golden Secret Spot Discovery Banner!
    if (t.secretBannerTimer > 0.01f && !t.hallOfMeatActive) {
        const char* secretTxt = t.secretBanner[0] ? t.secretBanner : "GOLDEN SKATE DECK FOUND!";
        float fade = clampf(t.secretBannerTimer / 0.55f, 0.0f, 1.0f);
        float shimmer = 0.72f + 0.28f * std::sin(animTime * 9.0f);
        float sz = 23.0f * u;
        float maxW = (float)w * 0.58f;
        float tw = font.measure(secretTxt, sz);
        if (tw > maxW && tw > 1.0f) { sz *= maxW / tw; tw = font.measure(secretTxt, sz); }

        float bw = std::max(340.0f * u, tw + 136.0f * u);
        float bh = sz + 30.0f * u;

        rectSmokeCenter(qb, cx - bw * 0.5f, topY, bw, bh, Vec3{0.16f, 0.115f, 0.015f}, 0.90f * fade);
        float barW = std::max(tw + 66.0f * u, 244.0f * u);
        qb.rect(cx - barW * 0.5f, topY, barW, 2.8f * u, rgba(C_GOLD_HI, (0.85f + 0.15f * shimmer) * fade));
        qb.rect(cx - barW * 0.5f, topY + bh - 2.8f * u, barW, 2.8f * u, rgba(C_GOLD, 0.98f * fade));

        // Flanking glowing 4-point golden stars + slanted chevrons
        float starCy = topY + bh * 0.5f;
        float starOff = barW * 0.5f - 14.0f * u;
        qb.circle({cx - starOff, starCy}, (10.0f + 2.5f * shimmer) * u, rgba(C_GOLD, 0.28f * shimmer * fade), 14);
        qb.circle({cx + starOff, starCy}, (10.0f + 2.5f * shimmer) * u, rgba(C_GOLD, 0.28f * shimmer * fade), 14);
        drawStar4(qb, {cx - starOff, starCy}, 9.5f * u, 3.2f * u, rgba(C_GOLD_HI, fade));
        drawStar4(qb, {cx + starOff, starCy}, 9.5f * u, 3.2f * u, rgba(C_GOLD_HI, fade));
        qb.circle({cx - starOff, starCy}, 2.4f * u, rgba(C_WHITE, fade), 8);
        qb.circle({cx + starOff, starCy}, 2.4f * u, rgba(C_WHITE, fade), 8);

        font.drawAligned(qb, cx, topY + 5.0f * u, 11.0f * u,
                         rgba(C_WHITE, 0.96f * fade), "SECRET SPOT DISCOVERED!", 1, true, 0.14f);
        font.drawAligned(qb, cx, topY + 19.0f * u, sz,
                         rgba(lerp3(C_GOLD, C_GOLD_HI, shimmer), fade), secretTxt, 1, true, 0.16f);
        topY += bh + 8.0f * u;
    }

    // B. Dramatic Golden Board Sales Career Milestone Banner
    if (t.milestoneTimer > 0.01f && t.milestoneBanner[0] && !t.hallOfMeatActive) {
        float fade = clampf(t.milestoneTimer / 0.50f, 0.0f, 1.0f);
        float pop = 1.0f + 0.14f * milestonePop;
        float sz = 25.0f * u * pop;
        float maxW = (float)w * 0.58f;
        float tw = font.measure(t.milestoneBanner, sz);
        if (tw > maxW && tw > 1.0f) { sz *= maxW / tw; tw = font.measure(t.milestoneBanner, sz); }

        float bw = std::max(320.0f * u, tw + 112.0f * u);
        float bh = sz + 28.0f * u;

        rectSmokeCenter(qb, cx - bw * 0.5f, topY, bw, bh, Vec3{0.14f, 0.10f, 0.015f}, 0.88f * fade);
        float barW = std::max(tw + 44.0f * u, 220.0f * u);
        qb.rect(cx - barW * 0.5f, topY, barW, 2.6f * u, rgba(C_GOLD, 0.98f * fade));
        qb.rect(cx - barW * 0.5f, topY + bh - 2.6f * u, barW, 2.6f * u, rgba(C_GOLD, 0.98f * fade));

        // Flanking double slanted Skate 3 gold chevrons
        drawSlantPill(qb, cx - barW * 0.5f - 6.0f * u, topY + 8.0f * u, 9.0f * u, bh - 16.0f * u,
                      4.5f * u, rgba(C_GOLD, fade));
        drawSlantPill(qb, cx + barW * 0.5f - 3.0f * u, topY + 8.0f * u, 9.0f * u, bh - 16.0f * u,
                      4.5f * u, rgba(C_GOLD, fade));

        font.drawAligned(qb, cx, topY + 5.0f * u, 10.5f * u,
                         rgba(C_WHITE, 0.90f * fade), "BOARD SALES MILESTONE", 1, true, 0.12f);
        font.drawAligned(qb, cx, topY + 18.0f * u, sz,
                         rgba(C_GOLD_HI, fade), t.milestoneBanner, 1, true, 0.16f);
        topY += bh + 8.0f * u;
    }

    // C. Top-Center Own-The-Spot Challenge Completion Banner
    bool hasChallengeBanner = (t.challengeBannerTimer > 0.01f && t.challengeBanner[0] != '\0');
    if (hasChallengeBanner && !t.hallOfMeatActive) {
        float fade = clampf(t.challengeBannerTimer / 0.45f, 0.0f, 1.0f);
        float pop = 1.0f + 0.12f * challengePop;
        float sz = 22.0f * u * pop;
        float maxW = (float)w * 0.56f;
        float tw = font.measure(t.challengeBanner, sz);
        if (tw > maxW && tw > 1.0f) { sz *= maxW / tw; tw = font.measure(t.challengeBanner, sz); }

        float bw = tw + 96.0f * u;
        float bh = sz + 16.0f * u;

        rectSmokeCenter(qb, cx - bw * 0.5f, topY, bw, bh, Vec3{0.12f, 0.09f, 0.02f}, 0.84f * fade);
        qb.rect(cx - tw * 0.5f - 18.0f * u, topY, tw + 36.0f * u, 2.2f * u, rgba(C_GOLD, 0.96f * fade));
        qb.rect(cx - tw * 0.5f - 18.0f * u, topY + bh - 2.2f * u, tw + 36.0f * u, 2.2f * u, rgba(C_GOLD, 0.96f * fade));

        drawSlantPill(qb, cx - tw * 0.5f - 22.0f * u, topY + 7.0f * u, 8.0f * u, bh - 14.0f * u,
                      4.0f * u, rgba(C_GOLD, fade));
        drawSlantPill(qb, cx + tw * 0.5f + 14.0f * u, topY + 7.0f * u, 8.0f * u, bh - 14.0f * u,
                      4.0f * u, rgba(C_GOLD, fade));

        font.drawAligned(qb, cx, topY + (bh - sz) * 0.5f, sz,
                         rgba(C_GOLD_HI, fade), t.challengeBanner, 1, true, 0.16f);
    }

    float dropperLift = t.dropperActive ? (26.0f * u) : 0.0f;

    // D. Golden Gap Discovery Banner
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
        float by = (float)h - 140.0f * u - dropperLift - bh * 0.5f;

        rectSmokeCenter(qb, cx - bw * 0.5f, by, bw, bh, Vec3{0.11f, 0.08f, 0.02f}, 0.80f * fade);
        qb.rect(cx - tw * 0.5f - 10.0f * u, by + bh - 2.5f * u, tw + 20.0f * u, 2.5f * u,
                rgba(C_GOLD, 0.96f * fade));
        font.drawAligned(qb, cx, by + (bh - sz) * 0.5f - 1.0f * u, sz,
                         rgba(C_GOLD, fade), t.gapBanner.c_str(), 1, true, 0.16f);
    }

    // E. Active Trick Banner (clean lower-center broadcast headline)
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
        float by = (float)h - 86.0f * u - dropperLift - bh * 0.5f;

        Vec3 accent = (t.state == S_GRIND) ? C_GOLD
                    : (t.state == S_MANUAL || t.state == S_LIP) ? C_CYAN
                    : C_GOLD_HI;

        rectSmokeCenter(qb, cx - bw * 0.5f, by, bw, bh, C_SMOKE_DARK, 0.72f * fade);
        qb.rect(cx - tw * 0.48f, by + bh - 2.5f * u, tw * 0.96f, 2.5f * u, rgba(accent, 0.94f * fade));
        font.drawAligned(qb, cx, by + (bh - sz) * 0.5f - 1.0f * u, sz,
                         rgba(C_WHITE, fade), t.currentTrick.c_str(), 1, true, 0.16f);
    }
}

// ---- 4B. Contextual Gameplay Prompts (Skitch Prompt/Active & Object Dropper Toolbar) ----
void drawContextualPrompts(QuadBatch& qb, const FontAtlas& font, const HudTelemetry& t,
                           int w, int h, float u, float animTime, bool gapVisible) {
    if (t.hallOfMeatActive || t.showGuide) return;
    const float cx = (float)w * 0.5f;

    // A. Skitch Prompt & Active Skitching Broadcast Badge
    if (t.skitching) {
        float pulse = 0.78f + 0.22f * std::sin(animTime * 11.0f);
        const char* mainTxt = "SKITCHING!";
        const char* subTxt  = "RELEASE [SHIFT] FOR SLINGSHOT BOOST";
        float mainSz = 20.0f * u;
        float subSz  = 11.0f * u;
        float mw = font.measure(mainTxt, mainSz);
        float sw = font.measure(subTxt, subSz);
        float bw = std::max(mw + 44.0f * u, sw + 44.0f * u);
        float bh = 42.0f * u;
        float by = (float)h - (gapVisible ? 204.0f : 178.0f) * u - bh * 0.5f;

        drawSlantPill(qb, cx - bw * 0.5f, by, bw, bh, 7.0f * u, rgba(C_SMOKE_DARK, 0.84f));
        drawSlantPill(qb, cx - bw * 0.5f, by, 7.0f * u, bh, 2.5f * u, rgba(C_ORANGE, pulse));
        qb.rect(cx - bw * 0.44f, by + bh - 2.5f * u, bw * 0.88f, 2.5f * u, rgba(C_GOLD, pulse));

        font.drawAligned(qb, cx, by + 4.0f * u, mainSz,
                         rgba(C_GOLD_HI, 1.0f), mainTxt, 1, true, 0.16f);
        font.drawAligned(qb, cx, by + 25.0f * u, subSz,
                         rgba(C_WHITE, 0.90f), subTxt, 1, false, 0.06f);
    } else if (t.skitchPrompt && !t.dropperActive) {
        float pulse = 0.72f + 0.28f * std::sin(animTime * 8.5f);
        const char* prompt = "[HOLD SHIFT] SKITCH";
        float sz = 16.0f * u;
        float tw = font.measure(prompt, sz);
        float bw = tw + 38.0f * u;
        float bh = 28.0f * u;
        float by = (float)h - (gapVisible ? 196.0f : 172.0f) * u - bh * 0.5f;

        drawSlantPill(qb, cx - bw * 0.5f, by, bw, bh, 6.0f * u, rgba(C_SMOKE_DARK, 0.84f));
        drawSlantPill(qb, cx - bw * 0.5f, by, 6.0f * u, bh, 2.0f * u, rgba(C_ORANGE, 0.96f));
        qb.rect(cx - bw * 0.42f, by + bh - 2.2f * u, bw * 0.84f, 2.2f * u, rgba(C_ORANGE, pulse));

        font.drawAligned(qb, cx + 2.0f * u, by + (bh - sz) * 0.5f, sz,
                         rgba(lerp3(C_WHITE, C_GOLD_HI, 0.45f * pulse), 0.98f), prompt, 1, true, 0.12f);
    }

    // B. Bottom Skate 3 Object Dropper Toolbar
    if (t.dropperActive) {
        const char* propName = t.dropperKindName[0] ? t.dropperKindName : fallbackDropperKindName(t.dropperKind);
        char line1[80];
        if (t.droppedPropCount > 0) {
            std::snprintf(line1, sizeof(line1), "OBJECT DROPPER: %s   (%d PLACED)", propName, t.droppedPropCount);
        } else {
            std::snprintf(line1, sizeof(line1), "OBJECT DROPPER: %s", propName);
        }
        const char* line2 = "[WHEEL/[]] CHANGE  •  [Q/E] ROTATE  •  [CLICK/ENTER] DROP  •  [X] CLEAR  •  [J] EXIT";

        // Fit cleanly between bottom-left score & bottom-right speedo
        float maxBarW = std::max(340.0f * u, (float)w - 500.0f * u);
        float sz1 = fitTextPx(font, line1, 14.5f * u, maxBarW - 36.0f * u);
        float sz2 = fitTextPx(font, line2, 11.5f * u, maxBarW - 32.0f * u);
        float w1 = font.measure(line1, sz1);
        float w2 = font.measure(line2, sz2);
        float bw = std::min(maxBarW, std::max(w1, w2) + 40.0f * u);
        float bh = 44.0f * u;
        float bx = cx - bw * 0.5f;
        float by = (float)h - bh - 12.0f * u;

        qb.rect(bx + 2.0f * u, by + 3.0f * u, bw, bh, Vec4(0.0f, 0.0f, 0.0f, 0.45f));
        qb.rectGrad(bx, by, bw, bh, rgba(C_SMOKE_MID, 0.90f), rgba(C_SMOKE_DARK, 0.94f));
        qb.rectOutline(bx, by, bw, bh, 1.0f, rgba(C_CYAN, 0.28f));
        qb.rect(bx, by, bw, 2.8f * u, rgba(C_CYAN, 0.96f));

        font.drawAligned(qb, cx, by + 6.0f * u, sz1, rgba(C_GOLD_HI, 0.98f), line1, 1, true, 0.12f);
        font.drawAligned(qb, cx, by + 24.5f * u, sz2, rgba(C_WHITE, 0.92f), line2, 1, false, 0.04f);
    }
}

// ---- 5. Top-Right: Status Strip, [ESC] MENU Pill, Slow-Mo Camcorder Badge & Radio Toast ----
void drawTopRightStatus(QuadBatch& qb, const FontAtlas& font, const HudTelemetry& t,
                        bool showFps, int w, int h, float u, float animTime) {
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
    float textStartX = bx - 8.0f * u - padR - infoW;
    qb.circle({textStartX - 9.0f * u, by + bh * 0.5f}, 3.0f * u, rgba(todCol, 0.92f), 10);
    font.draw(qb, textStartX, by + (bh - infoSz) * 0.5f, infoSz,
              rgba(C_SUB, 0.94f), infoBuf, true, 0.04f);

    // Stacked right-edge badges (zero vertical overlap!)
    float rightEdge = bx + bw;
    float stackY = by + bh + 6.0f * u;

    // 1. Compact MUTE indicator ONLY if audio is muted
    if (t.muted) {
        const char* mTxt = "MUTED";
        float mW = font.measure(mTxt, 11.5f * u) + 16.0f * u;
        float mX = rightEdge - mW;
        drawSlantPill(qb, mX, stackY, mW, 18.0f * u, 3.5f * u, rgba(C_RED, 0.88f));
        font.drawAligned(qb, mX + mW * 0.5f, stackY + 3.0f * u, 11.5f * u,
                         rgba(C_WHITE, 0.98f), mTxt, 1, false, 0.08f);
        stackY += 23.0f * u;
    }

    // 2. Sleek VX1000 Camcorder SLOW-MO 0.35X Badge + Subtle Viewfinder Corner Brackets
    if (t.slowMoActive) {
        float blink = (std::sin(animTime * 8.0f) > -0.15f) ? 1.0f : 0.25f;
        const char* smTxt = "SLOW-MO 0.35X";
        float smSz = 13.0f * u;
        float smTextW = font.measure(smTxt, smSz);
        float smW = smTextW + 34.0f * u;
        float smH = 24.0f * u;
        float smX = rightEdge - smW;

        qb.rect(smX, stackY, smW, smH, rgba(C_SMOKE_DARK, 0.84f));
        qb.rect(rightEdge - 3.0f * u, stackY, 3.0f * u, smH, rgba(C_CYAN, 0.96f));
        qb.rectOutline(smX, stackY, smW, smH, 1.0f, rgba(C_CYAN, 0.32f));

        // Blinking VX1000 camcorder REC dot
        qb.circle({smX + 12.0f * u, stackY + smH * 0.5f}, 4.5f * u, rgba(C_RED, 0.26f * blink), 12);
        qb.circle({smX + 12.0f * u, stackY + smH * 0.5f}, 3.0f * u, rgba(C_RED, 0.98f * blink), 10);

        font.draw(qb, smX + 21.0f * u, stackY + (smH - smSz) * 0.5f, smSz,
                  rgba(C_WHITE, 0.98f), smTxt, true, 0.12f);
        stackY += smH + 6.0f * u;

        // Subtle VX1000 camcorder corner viewfinder brackets
        float pad = 11.0f * u;
        float arm = 22.0f * u;
        float th  = std::max(1.2f, 1.8f * u);
        Vec4 vfCol = rgba(C_WHITE, 0.24f);
        // Top-left
        qb.rect(pad, pad, arm, th, vfCol);
        qb.rect(pad, pad, th, arm, vfCol);
        // Top-right
        qb.rect((float)w - pad - arm, pad, arm, th, vfCol);
        qb.rect((float)w - pad - th, pad, th, arm, vfCol);
        // Bottom-left
        qb.rect(pad, (float)h - pad - th, arm, th, vfCol);
        qb.rect(pad, (float)h - pad - arm, th, arm, vfCol);
        // Bottom-right
        qb.rect((float)w - pad - arm, (float)h - pad - th, arm, th, vfCol);
        qb.rect((float)w - pad - th, (float)h - pad - arm, th, arm, vfCol);
    }

    // 3. Subtle Fading Skate 3 Radio Track Toast (with animated vector EQ bars)
    if (t.radioBannerTimer > 0.01f && t.radioTrackName[0]) {
        float fade = clampf(t.radioBannerTimer / 0.55f, 0.0f, 1.0f);
        float slideX = (1.0f - fade) * 18.0f * u;

        float trSz = 13.0f * u;
        float lblSz = 9.8f * u;
        float trW = font.measure(t.radioTrackName, trSz);
        float rW = std::max(150.0f * u, trW + 56.0f * u);
        float rH = 34.0f * u;
        float rX = rightEdge - rW + slideX;

        rectGradH(qb, rX, stackY, rW, rH, rgba(C_SMOKE_DARK, 0.0f), rgba(C_SMOKE_DARK, 0.78f * fade));
        qb.rect(rightEdge - 3.0f * u + slideX, stackY, 3.0f * u, rH, rgba(C_GOLD, 0.96f * fade));

        // 3 crisp animated vector equalizer bars on right inside edge
        float eqBaseX = rightEdge - 24.0f * u + slideX;
        float eqBotY  = stackY + rH - 8.0f * u;
        for (int b = 0; b < 3; ++b) {
            float barFrac = 0.28f + 0.72f * (0.5f + 0.5f * std::sin(animTime * (8.5f + b * 2.7f) + b * 1.4f));
            float barH = 14.0f * u * barFrac;
            qb.rect(eqBaseX + b * 4.5f * u, eqBotY - barH, 3.0f * u, barH,
                    rgba(b == 1 ? C_CYAN : C_GOLD, 0.94f * fade));
        }

        float txtRight = eqBaseX - 8.0f * u;
        font.drawAligned(qb, txtRight, stackY + 4.0f * u, lblSz,
                         rgba(C_GOLD_HI, 0.88f * fade), "NOW PLAYING", 2, false, 0.08f);
        font.drawAligned(qb, txtRight, stackY + 15.5f * u, trSz,
                         rgba(C_WHITE, 0.98f * fade), t.radioTrackName, 2, true, 0.10f);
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

        qb.line({center.x, apexY - trackThick * 0.75f}, {center.x, apexY + trackThick * 0.75f},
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

    float vig = 0.15f + 0.05f * std::sin(animTime * 5.0f);
    qb.rectGrad(0.0f, 0.0f, (float)w, (float)h * 0.15f, rgba(C_RED, vig), rgba(C_RED, 0.0f));
    qb.rectGrad(0.0f, (float)h * 0.85f, (float)w, (float)h * 0.15f, rgba(C_RED, 0.0f), rgba(C_RED, vig * 0.85f));

    float cardW = std::min((float)w - 36.0f * u, 488.0f * u);
    float cardH = 278.0f * u;
    float cx = (float)w * 0.5f;
    float x = cx - cardW * 0.5f;
    float y = std::max(64.0f * u, (float)h * 0.11f);

    qb.rect(x + 4.0f * u, y + 6.0f * u, cardW, cardH, Vec4(0.0f, 0.0f, 0.0f, 0.55f));
    qb.rectGrad(x, y, cardW, cardH,
                Vec4(0.085f, 0.042f, 0.048f, 0.90f),
                Vec4(0.042f, 0.036f, 0.048f, 0.94f));
    qb.rectOutline(x, y, cardW, cardH, 1.2f, Vec4(1.0f, 1.0f, 1.0f, 0.10f));
    qb.rect(x, y, cardW, 3.5f * u, rgba(C_RED, 0.98f));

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

    qb.rect(bx - 4.0f * s, by + 18.0f * s, 8.0f * s, 10.0f * s, rgba(cHead, 0.85f));
    Vec2 headPos{bx, by + 10.0f * s};
    qb.circle(headPos, 11.0f * s, rgba(cHead, 0.96f), 18);

    drawFracture(headPos, t.boneDamage[0]);
    drawFracture({bx, by + 45.0f * s}, t.boneDamage[1]);
    drawFracture(elL, t.boneDamage[2]);
    drawFracture(elR, t.boneDamage[3]);
    drawFracture(kneeL, t.boneDamage[4]);
    drawFracture(kneeR, t.boneDamage[5]);

    font.draw(qb, boxX + 8.0f * u, boxY + boxH - 16.0f * u, 11.0f * u,
              rgba(C_CYAN, 0.78f), "X-RAY SCAN", false, 0.06f);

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

    float gu = std::min(u, std::min((float)w / 920.0f, (float)h / 600.0f));
    float mw = 860.0f * gu;
    float mh = 528.0f * gu;
    float mx = ((float)w - mw) * 0.5f;
    float my = ((float)h - mh) * 0.5f;

    qb.rect(mx + 5.0f * gu, my + 7.0f * gu, mw, mh, Vec4(0, 0, 0, 0.55f));
    qb.rectGrad(mx, my, mw, mh, rgba(C_SMOKE_MID, 0.96f), rgba(C_SMOKE_DARK, 0.98f));
    qb.rectOutline(mx, my, mw, mh, 1.0f, Vec4(1.0f, 1.0f, 1.0f, 0.10f));
    qb.rect(mx, my, mw, 3.5f * gu, rgba(C_GOLD, 0.98f));

    float hdrH = 46.0f * gu;
    rectGradH(qb, mx, my + 3.5f * gu, mw, hdrH - 3.5f * gu,
              rgba(C_GOLD, 0.12f), rgba(C_GOLD, 0.0f));
    qb.rect(mx, my + hdrH, mw, 1.0f, Vec4(1.0f, 1.0f, 1.0f, 0.10f));

    font.draw(qb, mx + 20.0f * gu, my + 11.0f * gu, 21.0f * gu,
              rgba(C_WHITE, 1.0f), "SKATEPEDIA  //  CONTROLS & TRICK GUIDE", true, 0.14f);
    font.drawAligned(qb, mx + mw - 20.0f * gu, my + 16.0f * gu, 13.0f * gu,
                     rgba(C_GOLD_HI, 0.96f), "[TAB / H] CLOSE   •   [ESC] SETTINGS", 2, true, 0.08f);

    float colGap = 24.0f * gu;
    float colW = (mw - 44.0f * gu - colGap) * 0.5f;
    float colL = mx + 22.0f * gu;
    float colR = colL + colW + colGap;

    auto drawSec = [&](float sx, float sy, const char* title, const Vec3& col) {
        qb.rect(sx, sy + 2.0f * gu, 3.0f * gu, 12.5f * gu, rgba(col, 0.96f));
        font.draw(qb, sx + 9.0f * gu, sy, 14.0f * gu, rgba(col, 0.98f), title, true, 0.10f);
        qb.rect(sx, sy + 18.0f * gu, colW, 1.0f, Vec4(1.0f, 1.0f, 1.0f, 0.10f));
    };

    auto drawRow = [&](float sx, float sy, const char* key, const char* desc, const Vec3& col) {
        float kw = 104.0f * gu;
        float kh = 19.5f * gu;
        qb.rect(sx, sy, kw, kh, Vec4(0.11f, 0.13f, 0.17f, 0.90f));
        qb.rect(sx, sy, 2.5f * gu, kh, rgba(col, 0.92f));
        float kSz = fitTextPx(font, key, 11.5f * gu, kw - 10.0f * gu);
        font.drawAligned(qb, sx + kw * 0.5f + 1.0f * gu, sy + (kh - kSz) * 0.5f, kSz,
                         rgba(col, 0.98f), key, 1, false, 0.04f);
        float dSz = fitTextPx(font, desc, 12.5f * gu, colW - kw - 12.0f * gu);
        font.draw(qb, sx + kw + 10.0f * gu, sy + (kh - dSz) * 0.5f, dSz,
                  rgba(C_WHITE, 0.92f), desc, false, 0.0f);
    };

    float ly = my + hdrH + 12.0f * gu;
    float step = 24.0f * gu;
    drawSec(colL, ly, "KEYBOARD RIDING, ON-FOOT & SKITCH", C_GOLD); ly += 23.0f * gu;
    drawRow(colL, ly, "W / S",        "Push / Brake (Walk / Back On Foot)",     C_GOLD); ly += step;
    drawRow(colL, ly, "A / D",        "Carve / Mid-Air Spin / Strafe",          C_GOLD); ly += step;
    drawRow(colL, ly, "SPACE / CTRL", "Ollie Pop  |  Jump On Foot",             C_GOLD); ly += step;
    drawRow(colL, ly, "F / PAD Y",    "Walk (Board in Hand) / Caveman Throw",   C_EMERALD); ly += step;
    drawRow(colL, ly, "SHIFT",        "Sprint On Foot / Pump / Tuck / Skitch",  C_GOLD); ly += step;
    drawRow(colL, ly, "ALT / N",      "Nollie Stance Pop",                      C_GOLD); ly += step;
    drawRow(colL, ly, "ARROWS / IJKL","8-Way Flips (2x=Dbl, Air=Late)",         C_GOLD); ly += step;
    drawRow(colL, ly, "Q / E",        "Grabs (+ Dir: Fingerflip / Underflip)",       C_GOLD); ly += step;
    drawRow(colL, ly, "Z / X",        "Manual / Nose Manual / Grind",           C_GOLD); ly += step;
    drawRow(colL, ly, "R  |  B  |  G","Powerslide/Revert | Darkslide | Stance", C_GOLD); ly += step;
    drawRow(colL, ly, "AIR + WALL",   "Wallride Walls (SPACE = Wallie!)",       C_GOLD); ly += step + 8.0f * gu;

    drawSec(colL, ly, "SKATE 3 RADIO & AUDIO", C_GREEN); ly += 23.0f * gu;
    drawRow(colL, ly, "AUDIO MENU",   "3 Radio Stations (Punk / Lo-Fi / Surf)", C_GREEN); ly += step;
    drawRow(colL, ly, "U",            "Quick Mute / Unmute Audio",              C_GREEN);

    float ry = my + hdrH + 12.0f * gu;
    drawSec(colR, ry, "MOUSE FLICK-IT & GAMEPAD", C_CYAN); ry += 23.0f * gu;
    drawRow(colR, ry, "LMB DRAG",     "Flick-It Stick (Ollie/Flip/Scoop)",      C_CYAN); ry += step;
    drawRow(colR, ry, "RMB / P",      "Toggle Flick-It Pointer Lock",           C_CYAN); ry += step;
    drawRow(colR, ry, "L / R STICK",  "Dual-Stick Carve & Flick-It",            C_CYAN); ry += step + 8.0f * gu;

    drawSec(colR, ry, "OBJECT DROPPER, SLOW-MO & BAILS", C_RED); ry += 23.0f * gu;
    drawRow(colR, ry, "J",            "Object Dropper (Wheel/[] Q/E Click X)",  C_GREEN); ry += step;
    drawRow(colR, ry, "C",            "Toggle Slow-Mo Filmer Cam (0.35X)",      C_CYAN);  ry += step;
    drawRow(colR, ry, "CTRL + B",     "Manual Hall of Meat Bail Dive",          C_RED);   ry += step;
    drawRow(colR, ry, "1 / 2 / 3 / 4","Torpedo / Cannonball / Eagle / Judo",    C_RED);   ry += step;
    drawRow(colR, ry, "WASD  |  SPC", "Mid-Air Spin  |  Stand Up",              C_RED);   ry += step + 8.0f * gu;

    drawSec(colR, ry, "10-DISTRICT WARPS & SECRETS", C_GOLD_HI); ry += 23.0f * gu;
    drawRow(colR, ry, "1 - 9, 0",     "Fast Travel All 10 Districts (800x640m)",C_GOLD_HI); ry += step;
    drawRow(colR, ry, "M / T",        "Set / Teleport Session Marker",          C_GOLD_HI); ry += step;
    drawRow(colR, ry, "O / K / L / V","Outfit / Deck / Time / Camera",          C_GOLD_HI);

    const char* tip = "TIP: Press [F] to walk carrying your board & sprint [SHIFT] + [F] for Running Caveman • Find all 12 Golden Secret Decks!";
    float tipSz = fitTextPx(font, tip, 12.0f * gu, mw - 40.0f * gu);
    font.drawAligned(qb, mx + mw * 0.5f, my + mh - 24.0f * gu, tipSz,
                     rgba(C_SUB, 0.90f), tip, 1, false, 0.0f);
}

// ---- 9. Ultra-Clean Subtle Bottom-Center Whisper Hint ----
void drawWhisperHint(QuadBatch& qb, const FontAtlas& font, const HudTelemetry& t,
                     bool showHints, int w, int h, float u) {
    if (!showHints || t.showGuide || t.hallOfMeatActive || t.dropperActive) return;
    if (!t.currentTrick.empty() && t.currentTrickTimer > 0.01f) return;

    const char* hint = "WASD Ride  •  Space Ollie  •  F Walk/Skate  •  1-0 Districts  •  J Dropper  •  ESC Menu";
    float sz = 12.2f * u;
    float tw = font.measure(hint, sz);
    float maxW = (float)w - 520.0f * u;
    if (tw > maxW) {
        hint = "WASD Ride  •  Space Ollie  •  F Walk/Skate  •  1-0 Districts  •  ESC Menu";
        tw = font.measure(hint, sz);
    }
    if (tw > maxW) {
        hint = "WASD Ride  •  F Walk/Skate  •  1-0 Districts  •  ESC Menu";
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
    smoothRadarYaw_ = 0.0f;
    hasRadarYaw_ = false;
    multPulse_ = 0.0f;
    lastMult_ = 1;
    trickPop_ = 0.0f;
    lastTrick_[0] = '\0';
    gapPop_ = 0.0f;
    lastGap_[0] = '\0';
    challengePop_ = 0.0f;
    lastChallenge_[0] = '\0';
    milestonePop_ = 0.0f;
    lastMilestone_[0] = '\0';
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
    fallback.gameplay.showMinimap = t.showMinimap;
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

    if (!hasRadarYaw_) {
        smoothRadarYaw_ = t.playerYaw;
        hasRadarYaw_ = true;
    } else {
        smoothRadarYaw_ = dampAngle(smoothRadarYaw_, t.playerYaw, 14.0f, dt);
    }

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

    if (t.milestoneBanner[0] && std::strcmp(t.milestoneBanner, lastMilestone_) != 0) {
        milestonePop_ = 1.0f;
        copyStrBuf(lastMilestone_, sizeof(lastMilestone_), t.milestoneBanner);
    } else if (!t.milestoneBanner[0]) {
        lastMilestone_[0] = '\0';
    }
    milestonePop_ = std::max(0.0f, milestonePop_ - dt * 3.2f);

    const float u = clampf(std::min((float)w / 1280.0f, (float)h / 720.0f), 0.72f, 1.45f);
    const float margin = 20.0f * u;
    const bool menuOpen = (menu != nullptr && menu->isOpen());

    const bool showFps     = settings.graphics.showFps;
    const bool showFlick   = settings.gameplay.showFlickAnalyzer;
    const bool showFeed    = settings.gameplay.showTrickFeed;
    const bool showHints   = settings.gameplay.showWhisperHints;
    const bool showMinimap = settings.gameplay.showMinimap && t.showMinimap;
    const int  speedUnit   = settings.gameplay.speedUnit;

    qb_.begin(w, h);

    if (!menuOpen) {
        // 1. Top-Left District, Board Sales Career, Gaps, Secrets & Own-The-Spot Pill
        float topLeftBottomY = drawTopLeftDistrict(qb_, font_, t, margin, u);

        // 1B. Mid-Left Circular Rotating Mini-Map Radar
        drawMinimapRadar(qb_, font_, t, showMinimap, topLeftBottomY, margin, h, u, animTime_, smoothRadarYaw_);

        // 1C. Top-Center Active Mode Timer & Deathrace Gate Split Strip
        float activeModeBottomY = drawActiveModeStrip(qb_, font_, t, w, margin, u, animTime_);

        // 2. Bottom-Left Skate 3 Score, Multiplier & Stacked Trick Feed
        drawBottomLeftCluster(qb_, font_, t, showFeed, margin, h, u, animTime_, displayedScore_, multPulse_);

        // 3. Bottom-Right Minimalist Flick-It Analyzer, Speedometer, Stance, On-Foot Pill & Air
        drawBottomRightTelemetry(qb_, font_, t, showFlick, speedUnit, w, h, margin, u, animTime_, smoothSpeed_);

        // 4. Cinematic Top-Center & Lower-Center Banners (District, Secret Spot, Milestone, Challenge, Gap, Trick)
        bool gapVisible = false;
        drawBanners(qb_, font_, t, w, h, u, animTime_, activeModeBottomY,
                    trickPop_, gapPop_, challengePop_, milestonePop_, gapVisible);

        // 4B. Contextual Skitch Prompts & Object Dropper Toolbar
        drawContextualPrompts(qb_, font_, t, w, h, u, animTime_, gapVisible);

        // 5. Sleek Minimal Balance Arcs (Grind / Manual / Lip)
        drawBalanceArcs(qb_, font_, t, w, h, u, animTime_, gapVisible);

        // 6. Top-Right Status Strip, [ESC] MENU Pill, Slow-Mo Camcorder Badge & Radio Toast
        drawTopRightStatus(qb_, font_, t, showFps, w, h, u, animTime_);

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
