// Interactive EA Skate 3 Pause & Settings Menu implementation.
// Broadcast skate-video aesthetic: crisp TrueType typography, smoky architectural charcoal,
// warm Skate 3 gold (#F7B500) accents, electric cyan (#38BDF8) flow highlights, zero heap allocs.
#include "menu.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

// ---- EA Skate 3 Broadcast Palette ----
static const Vec3 M_INK_TOP   {0.078f, 0.094f, 0.122f}; // #14181F
static const Vec3 M_INK_BOT   {0.047f, 0.059f, 0.078f}; // #0C0F14
static const Vec3 M_SURFACE   {0.105f, 0.125f, 0.160f}; // #1B2029
static const Vec3 M_SURF_HI   {0.150f, 0.178f, 0.225f}; // #262D39
static const Vec3 M_WHITE     {0.965f, 0.973f, 0.980f}; // #F6F8FA
static const Vec3 M_TEXT_SUB  {0.660f, 0.710f, 0.775f}; // #A8B5C6
static const Vec3 M_TEXT_DIM  {0.440f, 0.490f, 0.560f}; // #707D8F
static const Vec3 M_GOLD      {0.969f, 0.710f, 0.000f}; // #F7B500 Skate 3 signature gold
static const Vec3 M_GOLD_HI   {1.000f, 0.820f, 0.240f};
static const Vec3 M_CYAN      {0.220f, 0.741f, 0.973f}; // #38BDF8 Flow cyan
static const Vec3 M_GREEN     {0.133f, 0.773f, 0.369f}; // #22C55E Owned / On
static const Vec3 M_MAGENTA   {0.945f, 0.282f, 0.722f}; // #F148B8 Deathrace accent
static const Vec3 M_RED       {0.937f, 0.267f, 0.267f}; // #EF4444 Muted / Quit

inline Vec4 mRgba(const Vec3& c, float a) { return Vec4(c.x, c.y, c.z, a); }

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

inline void drawSlantPill(QuadBatch& qb, float x, float y, float w, float h,
                          float skew, const Vec4& col) {
    Vec2 p0(x + skew, y);
    Vec2 p1(x + w, y);
    Vec2 p2(x + w - skew, y + h);
    Vec2 p3(x, y + h);
    qb.tri(p0, p1, p2, col);
    qb.tri(p0, p2, p3, col);
}

inline void drawSlantOutline(QuadBatch& qb, float x, float y, float w, float h,
                             float skew, float t, const Vec4& col) {
    Vec2 p0(x + skew, y);
    Vec2 p1(x + w, y);
    Vec2 p2(x + w - skew, y + h);
    Vec2 p3(x, y + h);
    qb.line(p0, p1, t, col);
    qb.line(p1, p2, t, col);
    qb.line(p2, p3, t, col);
    qb.line(p3, p0, t, col);
}

inline void formatMenuCommas(int value, char* out, size_t cap) {
    if (cap == 0) return;
    if (value < 0) value = 0;
    char raw[24];
    int n = std::snprintf(raw, sizeof(raw), "%d", value);
    if (n <= 0) { out[0] = '0'; if (cap > 1) out[1] = '\0'; return; }
    size_t pos = 0;
    for (int i = 0; i < n && pos + 1 < cap; ++i) {
        if (i > 0 && ((n - i) % 3 == 0) && pos + 2 < cap) out[pos++] = ',';
        out[pos++] = raw[i];
    }
    out[pos] = '\0';
}

inline float fitFontSize(const FontAtlas& font, const char* txt, float baseSz, float maxW) {
    if (!txt || !txt[0] || maxW <= 4.0f) return baseSz;
    float w = font.measure(txt, baseSz);
    if (w <= maxW || w <= 1.0f) return baseSz;
    return std::max(8.5f, baseSz * (maxW / w));
}

struct DefaultDistrictInfo {
    const char* name;
    const char* spot;
    int ownTarget;
    int killTarget;
    int gapsTotal;
};

static const DefaultDistrictInfo kDefaultDistricts[10] = {
    {"DOWNTOWN CARVERTON",  "Civic 12-Stair & Plaza",       4500,  9000, 6},
    {"UNIVERSITY & DITCH",  "Spillway Concrete Ditch",      5000, 10000, 5},
    {"MEMORIAL SKATEPARK",  "Clover & Kidney Flow Bowls",   5500, 11000, 5},
    {"MEGA PARK & QUARRY",  "Super Ultra Mega Ramp",        8000, 16000, 6},
    {"WATERFRONT & PIER",   "Boardwalk Pier & Street Lot",  4500,  9000, 3},
    {"OBSERVATORY HILL",    "Deathrace Downhill Bomb",      6000, 12000, 3},
    {"CARVERTON DAM",       "38m Hydroelectric Spillway",   7500, 15000, 6},
    {"INDUSTRIAL HARBOR",   "Drydock Ship & Port Cranes",   6500, 13000, 6},
    {"SUNSET SUBURBS",      "4 Drained Backyard Pools",     6000, 12000, 6},
    {"PELICAN ISLAND",      "Coastal Bridge & Sea-Cave",    7000, 14000, 6}
};

struct ModeLaunchInfo {
    const char* title;
    const char* sub;
    const char* badge;
    Vec3 accent;
};

static const ModeLaunchInfo kModeLaunches[4] = {
    {"FREE SKATE",       "Open Port Carverton",     "FREE", M_CYAN},
    {"OWN THE SPOT 60S", "60s Spot Target Run",     "60S",  M_GOLD},
    {"DEATHRACE",        "Observatory 10-Gate",     "RACE", M_MAGENTA},
    {"OBJECT DROPPER",   "Place Ramps & Rails [J]", "TOOL", M_GREEN}
};

static const char* kTabNames[PauseMenu::TAB_COUNT] = {
    "PLAY & FAST TRAVEL",
    "GRAPHICS",
    "AUDIO",
    "GAMEPLAY & STYLE",
    "CONTROLS / SKATEPEDIA"
};

static const char* kOutfitNames[4] = {
    "1: STREET HOODIE",
    "2: CARVERTON PRO",
    "3: NIGHT TECH",
    "4: COASTAL CREW"
};

static const char* kDeckNames[4] = {
    "1: SUNSET WAVE",
    "2: HALL OF MEAT",
    "3: 90S PRO STRIPES",
    "4: COASTAL GEO"
};

static const char* kCameraNames[3] = {
    "LOW FILMER",
    "HIGH TACTICAL",
    "FREE ORBIT"
};

static const char* kTodNames[3] = {
    "NOON",
    "GOLDEN HOUR",
    "SUNSET"
};

static const char* kDiffDescs[3] = {
    "EASY: +12% pop boost, forgiving grind snap & smooth landing catch.",
    "NORMAL: Authentic EA Skate 3 street & transition physics balance.",
    "HARDCORE: Realistic low pop, strict grind lock & demanding landings."
};

inline float snapStep(float v, float step) {
    if (step <= 1e-6f) return v;
    return std::round(v / step) * step;
}

} // namespace

void PauseMenu::init(FontAtlas* font) {
    font_ = font;
    open_ = false;
    activeTab_ = TAB_FAST_TRAVEL;
    selectedIdx_ = 0;
    hoveredTab_ = -1;
    hoveredItem_ = -1;
    hoveredBtn_ = -1;
    draggingRow_ = -1;
    requestedMode_ = -1;
    pendingSound_ = -1;
}

void PauseMenu::open(int tab) {
    open_ = true;
    activeTab_ = std::max(0, std::min(tab, TAB_COUNT - 1));
    selectedIdx_ = 0;
    draggingRow_ = -1;
    hoveredItem_ = -1;
    hoveredBtn_ = -1;
    requestedMode_ = -1;
    pendingSound_ = -1;
}

void PauseMenu::close() {
    if (open_) queueSound(2);
    open_ = false;
    draggingRow_ = -1;
}

int PauseMenu::consumeUiSound() {
    int s = pendingSound_;
    pendingSound_ = -1;
    return s;
}

void PauseMenu::queueSound(int kind) {
    // Prefer higher-priority confirm/back over simple hover tick within same frame
    if (pendingSound_ < 0 || kind > pendingSound_) {
        pendingSound_ = kind;
    }
}

void PauseMenu::menuTriggerRect(int w, int h, float& outX, float& outY, float& outW, float& outH) {
    float u = clampf(std::min((float)w / 1280.0f, (float)h / 720.0f), 0.72f, 1.45f);
    float margin = 20.0f * u;
    outW = 104.0f * u;
    outH = 28.0f * u;
    outX = (float)w - margin - outW;
    outY = margin;
}

int PauseMenu::itemCountForTab(int tab) const {
    switch (tab) {
        case TAB_FAST_TRAVEL: return 14; // 4 mode launch buttons + 10 district cards
        case TAB_GRAPHICS:    return 17; // +SSAO, +Motion Blur, +Skid/Grind Decals
        case TAB_AUDIO:       return 7;  // +Radio Station, +Music Volume
        case TAB_GAMEPLAY:    return 17; // +City Traffic, +AI Skaters, +Mini-Map Radar
        case TAB_CONTROLS:    return 0;
        default:              return 0;
    }
}

PauseMenu::ItemKind PauseMenu::itemKindForRow(int tab, int row) const {
    if (tab == TAB_GRAPHICS) {
        switch (row) {
            case 0:  return ITEM_SELECTOR; // Quality Preset
            case 1:  return ITEM_SLIDER;   // Render Scale
            case 2:  return ITEM_SELECTOR; // Shadow Quality
            case 3:  return ITEM_TOGGLE;   // SSAO Contact Shadows
            case 4:  return ITEM_TOGGLE;   // Bloom Glow
            case 5:  return ITEM_TOGGLE;   // Speed Motion Blur
            case 6:  return ITEM_TOGGLE;   // FXAA
            case 7:  return ITEM_TOGGLE;   // Fisheye & CA
            case 8:  return ITEM_TOGGLE;   // Normal Maps
            case 9:  return ITEM_TOGGLE;   // Skid & Grind Decals
            case 10: return ITEM_SELECTOR; // Water Quality
            case 11: return ITEM_SELECTOR; // Cloud Quality
            case 12: return ITEM_SLIDER;   // Draw Distance
            case 13: return ITEM_SLIDER;   // Particle Density
            case 14: return ITEM_SELECTOR; // Time of Day
            case 15: return ITEM_TOGGLE;   // Show FPS
#ifdef __EMSCRIPTEN__
            case 16: return ITEM_SLIDER;   // Max Web DPR
#else
            case 16: return ITEM_TOGGLE;   // VSync
#endif
            default: return ITEM_NONE;
        }
    }
    if (tab == TAB_AUDIO) {
        if (row == 0) return ITEM_TOGGLE;   // Audio Output (Active/Muted)
        if (row == 1) return ITEM_SELECTOR; // Radio Station (OFF/Skate Punk/Lo-Fi/Coastal Surf)
        if (row >= 2 && row <= 6) return ITEM_SLIDER; // Music, Master, SFX, Roll, Ambient
        return ITEM_NONE;
    }
    if (tab == TAB_GAMEPLAY) {
        switch (row) {
            case 0:  return ITEM_SELECTOR; // Difficulty
            case 1:  return ITEM_SELECTOR; // Camera Mode
            case 2:  return ITEM_SLIDER;   // FOV Offset
            case 3:  return ITEM_SLIDER;   // Camera Shake
            case 4:  return ITEM_SLIDER;   // Mouse Sensitivity
            case 5:  return ITEM_TOGGLE;   // Invert Orbit Y
            case 6:  return ITEM_SLIDER;   // Gamepad Deadzone
            case 7:  return ITEM_SELECTOR; // Speed Unit
            case 8:  return ITEM_TOGGLE;   // Mini-Map Radar
            case 9:  return ITEM_TOGGLE;   // City Traffic
            case 10: return ITEM_TOGGLE;   // AI Skaters
            case 11: return ITEM_TOGGLE;   // Flick-It Analyzer
            case 12: return ITEM_TOGGLE;   // Trick Feed
            case 13: return ITEM_TOGGLE;   // Whisper Hints
            case 14: return ITEM_SELECTOR; // Skater Outfit
            case 15: return ITEM_SELECTOR; // Deck Graphic
            case 16: return ITEM_SELECTOR; // Stance
            default: return ITEM_NONE;
        }
    }
    return ITEM_NONE;
}

void PauseMenu::computeLayout(int w, int h, Layout& L) const {
    float fw = (float)std::max(320, w);
    float fh = (float)std::max(240, h);
    float u = clampf(std::min(fw / 1280.0f, fh / 720.0f), 0.62f, 1.38f);
    L.u = u;

    float pw = std::min(fw - 32.0f * u, 1020.0f * u);
    float ph = std::min(fh - 28.0f * u, 642.0f * u);
    L.panel = {(fw - pw) * 0.5f, (fh - ph) * 0.5f, pw, ph};

    float hdrH = 56.0f * u;
    float tabH = 40.0f * u;
    float ftrH = 46.0f * u;

    L.header = {L.panel.x, L.panel.y, pw, hdrH};
    L.footer = {L.panel.x, L.panel.y + ph - ftrH, pw, ftrH};

    // Header right buttons
    float btnH = 30.0f * u;
    float btnY = L.header.y + (hdrH - btnH) * 0.5f;
    float resumeW = 132.0f * u;
#ifdef __EMSCRIPTEN__
    L.quitBtn = {0, 0, 0, 0};
    L.resumeBtn = {L.panel.x + pw - 20.0f * u - resumeW, btnY, resumeW, btnH};
#else
    float quitW = 86.0f * u;
    L.quitBtn   = {L.panel.x + pw - 20.0f * u - quitW, btnY, quitW, btnH};
    L.resumeBtn = {L.quitBtn.x - 10.0f * u - resumeW, btnY, resumeW, btnH};
#endif

    // Footer reset defaults button (shown on Graphics, Audio, Gameplay)
    if (activeTab_ == TAB_GRAPHICS || activeTab_ == TAB_AUDIO || activeTab_ == TAB_GAMEPLAY) {
        float rstW = 156.0f * u;
        L.resetBtn = {L.panel.x + pw - 20.0f * u - rstW, L.footer.y + (ftrH - btnH) * 0.5f, rstW, btnH};
    } else {
        L.resetBtn = {0, 0, 0, 0};
    }

    // Horizontal tab strip
    float tabY = L.header.y + hdrH;
    float tabW = pw / (float)TAB_COUNT;
    for (int i = 0; i < TAB_COUNT; ++i) {
        L.tabRects[i] = {L.panel.x + i * tabW, tabY, tabW, tabH};
    }

    float padX = 22.0f * u;
    float padY = 12.0f * u;
    L.body = {
        L.panel.x + padX,
        tabY + tabH + padY,
        pw - padX * 2.0f,
        ph - hdrH - tabH - ftrH - padY * 2.0f
    };

    L.rowCount = itemCountForTab(activeTab_);

    if (activeTab_ == TAB_FAST_TRAVEL) {
        // Top row: 4 Skate 3 Mode Launch Buttons
        float modeH = 52.0f * u;
        float modeGapX = 10.0f * u;
        float modeW = (L.body.w - modeGapX * 3.0f) / 4.0f;
        for (int i = 0; i < 4; ++i) {
            L.modeBtns[i] = {
                L.body.x + i * (modeW + modeGapX),
                L.body.y,
                modeW,
                modeH
            };
        }

        // Middle: 2 rows x 5 columns of ALL 10 Port Carverton District Fast Travel cards
        // Stored in L.rowRects[0..9] (MAX_ROWS=20) to keep menu.h untouched!
        float cardsTop = L.body.y + modeH + 10.0f * u;
        float summaryH = 40.0f * u;
        float gridH = std::max(140.0f * u, L.body.h - modeH - summaryH - 22.0f * u);
        float gapX = 10.0f * u;
        float gapY = 10.0f * u;
        float cardW = (L.body.w - gapX * 4.0f) / 5.0f;
        float cardH = (gridH - gapY) / 2.0f;
        for (int i = 0; i < 10; ++i) {
            int col = i % 5;
            int row = i / 5;
            Rect r = {
                L.body.x + col * (cardW + gapX),
                cardsTop + row * (cardH + gapY),
                cardW,
                cardH
            };
            L.rowRects[i] = r;
            if (i < 6) L.cardRects[i] = r;
        }
    } else if (activeTab_ == TAB_GRAPHICS || activeTab_ == TAB_GAMEPLAY) {
        // 2 balanced columns x 9 rows (9 left, 8 right) + info strip at bottom
        float infoH = 36.0f * u;
        float areaH = std::max(220.0f * u, L.body.h - infoH - 10.0f * u);
        float colGap = 20.0f * u;
        float colW = (L.body.w - colGap) * 0.5f;
        int rowsPerCol = 9;
        float rowGap = 5.0f * u;
        float rowH = (areaH - rowGap * (rowsPerCol - 1)) / (float)rowsPerCol;
        int count = std::min(L.rowCount, MAX_ROWS);
        for (int i = 0; i < count; ++i) {
            int col = (i < rowsPerCol) ? 0 : 1;
            int r = (i < rowsPerCol) ? i : (i - rowsPerCol);
            float rx = L.body.x + col * (colW + colGap);
            float ry = L.body.y + r * (rowH + rowGap);
            L.rowRects[i] = {rx, ry, colW, rowH};
            float ctrlW = colW * 0.46f;
            L.ctrlRects[i] = {rx + colW - ctrlW - 10.0f * u, ry, ctrlW, rowH};
        }
    } else if (activeTab_ == TAB_AUDIO) {
        // 7 centered studio mixer rows (Output, Radio Station, Music, Master, SFX, Roll, Ambient)
        float infoH = 36.0f * u;
        float areaH = std::max(220.0f * u, L.body.h - infoH - 10.0f * u);
        float mixW = std::min(L.body.w, 780.0f * u);
        float mixX = L.body.x + (L.body.w - mixW) * 0.5f;
        int count = std::min(L.rowCount, MAX_ROWS);
        float rowGap = 8.0f * u;
        float rowH = std::min(50.0f * u, (areaH - rowGap * (count - 1)) / (float)count);
        float totalH = rowH * count + rowGap * (count - 1);
        float startY = L.body.y + std::max(4.0f * u, (areaH - totalH) * 0.5f);
        for (int i = 0; i < count; ++i) {
            float ry = startY + i * (rowH + rowGap);
            L.rowRects[i] = {mixX, ry, mixW, rowH};
            float ctrlW = mixW * 0.46f;
            L.ctrlRects[i] = {mixX + mixW - ctrlW - 14.0f * u, ry, ctrlW, rowH};
        }
    }
}

float PauseMenu::getSliderNorm(int tab, int row, const GameSettings& s) const {
    if (tab == TAB_GRAPHICS) {
        switch (row) {
            case 1:  return clampf((s.graphics.renderScale - 0.50f) / 0.50f, 0.0f, 1.0f);
            case 12: return clampf((s.graphics.drawDistance - 120.0f) / 430.0f, 0.0f, 1.0f);
            case 13: return clampf(s.graphics.particleDensity, 0.0f, 1.0f);
            case 16: return clampf((s.graphics.maxDpr - 1.0f) / 1.0f, 0.0f, 1.0f);
            default: break;
        }
    } else if (tab == TAB_AUDIO) {
        switch (row) {
            case 2: return clampf(s.audio.musicVolume, 0.0f, 1.0f);
            case 3: return clampf(s.audio.masterVolume, 0.0f, 1.0f);
            case 4: return clampf(s.audio.sfxVolume, 0.0f, 1.0f);
            case 5: return clampf(s.audio.rollVolume, 0.0f, 1.0f);
            case 6: return clampf(s.audio.ambientVolume, 0.0f, 1.0f);
            default: break;
        }
    } else if (tab == TAB_GAMEPLAY) {
        switch (row) {
            case 2: return clampf((s.gameplay.fovOffsetDeg + 10.0f) / 25.0f, 0.0f, 1.0f);
            case 3: return clampf(s.gameplay.cameraShakeScale / 1.50f, 0.0f, 1.0f);
            case 4: return clampf((s.gameplay.mouseSensitivity - 0.30f) / 2.20f, 0.0f, 1.0f);
            case 6: return clampf((s.gameplay.gamepadDeadzone - 0.05f) / 0.30f, 0.0f, 1.0f);
            default: break;
        }
    }
    return 0.0f;
}

MenuAction PauseMenu::setSliderNorm(int tab, int row, float norm, GameSettings& s) {
    float n = clampf(norm, 0.0f, 1.0f);
    if (tab == TAB_GRAPHICS) {
        switch (row) {
            case 1:
                s.graphics.renderScale = snapStep(0.50f + n * 0.50f, 0.05f);
                s.graphics.preset = PRESET_CUSTOM;
                break;
            case 12:
                s.graphics.drawDistance = snapStep(120.0f + n * 430.0f, 10.0f);
                s.graphics.preset = PRESET_CUSTOM;
                break;
            case 13:
                s.graphics.particleDensity = snapStep(n, 0.05f);
                s.graphics.preset = PRESET_CUSTOM;
                break;
            case 16:
                s.graphics.maxDpr = snapStep(1.0f + n * 1.0f, 0.25f);
                s.graphics.preset = PRESET_CUSTOM;
                break;
            default:
                return MENU_NONE;
        }
        s.clampValid();
        return MENU_GRAPHICS_CHANGED;
    } else if (tab == TAB_AUDIO) {
        float v = snapStep(n, 0.01f);
        switch (row) {
            case 2: s.audio.musicVolume   = v; break;
            case 3: s.audio.masterVolume  = v; break;
            case 4: s.audio.sfxVolume     = v; break;
            case 5: s.audio.rollVolume    = v; break;
            case 6: s.audio.ambientVolume = v; break;
            default: return MENU_NONE;
        }
        s.clampValid();
        return MENU_SETTINGS_CHANGED;
    } else if (tab == TAB_GAMEPLAY) {
        switch (row) {
            case 2: s.gameplay.fovOffsetDeg     = snapStep(-10.0f + n * 25.0f, 1.0f); break;
            case 3: s.gameplay.cameraShakeScale = snapStep(n * 1.50f, 0.05f); break;
            case 4: s.gameplay.mouseSensitivity = snapStep(0.30f + n * 2.20f, 0.05f); break;
            case 6: s.gameplay.gamepadDeadzone  = snapStep(0.05f + n * 0.30f, 0.01f); break;
            default: return MENU_NONE;
        }
        s.clampValid();
        return MENU_SETTINGS_CHANGED;
    }
    return MENU_NONE;
}

MenuAction PauseMenu::stepRow(int tab, int row, int dir, GameSettings& s) {
    if (dir == 0) dir = 1;
    if (tab == TAB_GRAPHICS) {
        switch (row) {
            case 0: { // Quality Preset (cycles LOW -> MEDIUM -> HIGH -> ULTRA)
                int p = (int)s.graphics.preset;
                if (p >= (int)PRESET_CUSTOM) p = (dir > 0) ? (int)PRESET_LOW : (int)PRESET_ULTRA;
                else p = (p + dir + 4) % 4;
                s.applyPreset((QualityPreset)p);
                queueSound(1);
                return MENU_GRAPHICS_CHANGED;
            }
            case 1:
                s.graphics.renderScale = snapStep(s.graphics.renderScale + dir * 0.05f, 0.05f);
                s.graphics.preset = PRESET_CUSTOM;
                break;
            case 2: {
                int q = ((int)s.graphics.shadowQuality + dir + 5) % 5;
                s.graphics.shadowQuality = (ShadowQuality)q;
                s.graphics.preset = PRESET_CUSTOM;
                break;
            }
            case 3:
                s.graphics.ssaoEnabled = !s.graphics.ssaoEnabled;
                s.graphics.preset = PRESET_CUSTOM;
                break;
            case 4:
                s.graphics.bloomEnabled = !s.graphics.bloomEnabled;
                s.graphics.bloomMips = s.graphics.bloomEnabled ? std::max<uint8_t>(2, s.graphics.bloomMips) : 0;
                s.graphics.preset = PRESET_CUSTOM;
                break;
            case 5:
                s.graphics.motionBlur = !s.graphics.motionBlur;
                s.graphics.preset = PRESET_CUSTOM;
                break;
            case 6:
                s.graphics.fxaaEnabled = !s.graphics.fxaaEnabled;
                s.graphics.preset = PRESET_CUSTOM;
                break;
            case 7:
                s.graphics.fisheyeCA = !s.graphics.fisheyeCA;
                s.graphics.preset = PRESET_CUSTOM;
                break;
            case 8:
                s.graphics.normalMaps = !s.graphics.normalMaps;
                s.graphics.preset = PRESET_CUSTOM;
                break;
            case 9:
                s.graphics.decalsEnabled = !s.graphics.decalsEnabled;
                s.graphics.preset = PRESET_CUSTOM;
                break;
            case 10: {
                int q = ((int)s.graphics.waterQuality + dir + 3) % 3;
                s.graphics.waterQuality = (WaterQuality)q;
                s.graphics.preset = PRESET_CUSTOM;
                break;
            }
            case 11: {
                int q = ((int)s.graphics.cloudQuality + dir + 3) % 3;
                s.graphics.cloudQuality = (CloudQuality)q;
                s.graphics.preset = PRESET_CUSTOM;
                break;
            }
            case 12:
                s.graphics.drawDistance = snapStep(s.graphics.drawDistance + dir * 20.0f, 10.0f);
                s.graphics.preset = PRESET_CUSTOM;
                break;
            case 13:
                s.graphics.particleDensity = snapStep(s.graphics.particleDensity + dir * 0.05f, 0.05f);
                s.graphics.preset = PRESET_CUSTOM;
                break;
            case 14:
                s.gameplay.timeOfDay = (s.gameplay.timeOfDay + dir + 3) % 3;
                break;
            case 15:
                s.graphics.showFps = !s.graphics.showFps;
                break;
            case 16:
#ifdef __EMSCRIPTEN__
                s.graphics.maxDpr = snapStep(s.graphics.maxDpr + dir * 0.25f, 0.25f);
                s.graphics.preset = PRESET_CUSTOM;
#else
                s.graphics.vsync = !s.graphics.vsync;
#endif
                break;
            default:
                return MENU_NONE;
        }
        s.clampValid();
        queueSound(0);
        return MENU_GRAPHICS_CHANGED;
    }

    if (tab == TAB_AUDIO) {
        switch (row) {
            case 0: s.audio.muted = !s.audio.muted; queueSound(1); break;
            case 1: s.audio.radioStation  = (s.audio.radioStation + dir + 4) % 4; queueSound(1); break;
            case 2: s.audio.musicVolume   = snapStep(s.audio.musicVolume   + dir * 0.05f, 0.05f); queueSound(0); break;
            case 3: s.audio.masterVolume  = snapStep(s.audio.masterVolume  + dir * 0.05f, 0.05f); queueSound(0); break;
            case 4: s.audio.sfxVolume     = snapStep(s.audio.sfxVolume     + dir * 0.05f, 0.05f); queueSound(0); break;
            case 5: s.audio.rollVolume    = snapStep(s.audio.rollVolume    + dir * 0.05f, 0.05f); queueSound(0); break;
            case 6: s.audio.ambientVolume = snapStep(s.audio.ambientVolume + dir * 0.05f, 0.05f); queueSound(0); break;
            default: return MENU_NONE;
        }
        s.clampValid();
        return MENU_SETTINGS_CHANGED;
    }

    if (tab == TAB_GAMEPLAY) {
        switch (row) {
            case 0:  s.gameplay.difficulty = (s.gameplay.difficulty + dir + 3) % 3; break;
            case 1:  s.gameplay.defaultCamera = (s.gameplay.defaultCamera + dir + 3) % 3; break;
            case 2:  s.gameplay.fovOffsetDeg = snapStep(s.gameplay.fovOffsetDeg + dir * 1.0f, 1.0f); break;
            case 3:  s.gameplay.cameraShakeScale = snapStep(s.gameplay.cameraShakeScale + dir * 0.10f, 0.05f); break;
            case 4:  s.gameplay.mouseSensitivity = snapStep(s.gameplay.mouseSensitivity + dir * 0.10f, 0.05f); break;
            case 5:  s.gameplay.invertOrbitY = !s.gameplay.invertOrbitY; break;
            case 6:  s.gameplay.gamepadDeadzone = snapStep(s.gameplay.gamepadDeadzone + dir * 0.02f, 0.01f); break;
            case 7:  s.gameplay.speedUnit = (s.gameplay.speedUnit + dir + 2) % 2; break;
            case 8:  s.gameplay.showMinimap = !s.gameplay.showMinimap; break;
            case 9:  s.gameplay.trafficEnabled = !s.gameplay.trafficEnabled; break;
            case 10: s.gameplay.aiSkatersEnabled = !s.gameplay.aiSkatersEnabled; break;
            case 11: s.gameplay.showFlickAnalyzer = !s.gameplay.showFlickAnalyzer; break;
            case 12: s.gameplay.showTrickFeed = !s.gameplay.showTrickFeed; break;
            case 13: s.gameplay.showWhisperHints = !s.gameplay.showWhisperHints; break;
            case 14: s.gameplay.outfitIdx = (s.gameplay.outfitIdx + dir + 4) % 4; break;
            case 15: s.gameplay.deckIdx = (s.gameplay.deckIdx + dir + 4) % 4; break;
            case 16: s.gameplay.defaultStance = (s.gameplay.defaultStance + dir + 2) % 2; break;
            default: return MENU_NONE;
        }
        s.clampValid();
        queueSound(0);
        return MENU_SETTINGS_CHANGED;
    }
    return MENU_NONE;
}

MenuAction PauseMenu::resetCurrentTab(GameSettings& s) {
    queueSound(1);
    if (activeTab_ == TAB_GRAPHICS) {
        GraphicsSettings defG;
        s.graphics = defG;
#ifdef __EMSCRIPTEN__
        s.applyPreset(PRESET_MEDIUM);
#else
        s.applyPreset(PRESET_HIGH);
#endif
        s.gameplay.timeOfDay = 1;
        s.clampValid();
        return MENU_GRAPHICS_CHANGED;
    }
    if (activeTab_ == TAB_AUDIO) {
        s.audio = AudioSettings{};
        s.clampValid();
        return MENU_SETTINGS_CHANGED;
    }
    if (activeTab_ == TAB_GAMEPLAY) {
        int keepTod = s.gameplay.timeOfDay;
        s.gameplay = GameplaySettings{};
        s.gameplay.timeOfDay = keepTod;
        s.clampValid();
        return MENU_SETTINGS_CHANGED;
    }
    return MENU_NONE;
}

void PauseMenu::formatRowText(int tab, int row, const GameSettings& s,
                              const char*& outLabel, char* outVal, size_t valCap,
                              bool& outAccentOn) const {
    outLabel = "";
    outVal[0] = '\0';
    outAccentOn = false;

    if (tab == TAB_GRAPHICS) {
        switch (row) {
            case 0:
                outLabel = "QUALITY PRESET";
                std::snprintf(outVal, valCap, "%s", presetName(s.graphics.preset));
                outAccentOn = true;
                break;
            case 1:
                outLabel = "RENDER SCALE";
                std::snprintf(outVal, valCap, "%d%%", (int)std::round(s.graphics.renderScale * 100.0f));
                break;
            case 2:
                outLabel = "SHADOW QUALITY";
                std::snprintf(outVal, valCap, "%s", shadowQualityName(s.graphics.shadowQuality));
                outAccentOn = (s.graphics.shadowQuality != SHADOW_OFF);
                break;
            case 3:
                outLabel = "SSAO CONTACT SHADOWS";
                std::snprintf(outVal, valCap, "%s", s.graphics.ssaoEnabled ? "ON" : "OFF");
                outAccentOn = s.graphics.ssaoEnabled;
                break;
            case 4:
                outLabel = "BLOOM GLOW";
                std::snprintf(outVal, valCap, "%s", s.graphics.bloomEnabled ? "ON" : "OFF");
                outAccentOn = s.graphics.bloomEnabled;
                break;
            case 5:
                outLabel = "SPEED MOTION BLUR";
                std::snprintf(outVal, valCap, "%s", s.graphics.motionBlur ? "ON" : "OFF");
                outAccentOn = s.graphics.motionBlur;
                break;
            case 6:
                outLabel = "FXAA ANTI-ALIASING";
                std::snprintf(outVal, valCap, "%s", s.graphics.fxaaEnabled ? "ON" : "OFF");
                outAccentOn = s.graphics.fxaaEnabled;
                break;
            case 7:
                outLabel = "VX1000 FISHEYE & CA";
                std::snprintf(outVal, valCap, "%s", s.graphics.fisheyeCA ? "ON" : "OFF");
                outAccentOn = s.graphics.fisheyeCA;
                break;
            case 8:
                outLabel = "NORMAL MAPS";
                std::snprintf(outVal, valCap, "%s", s.graphics.normalMaps ? "ON" : "OFF");
                outAccentOn = s.graphics.normalMaps;
                break;
            case 9:
                outLabel = "SKID & GRIND DECALS";
                std::snprintf(outVal, valCap, "%s", s.graphics.decalsEnabled ? "ON" : "OFF");
                outAccentOn = s.graphics.decalsEnabled;
                break;
            case 10:
                outLabel = "WATER QUALITY";
                std::snprintf(outVal, valCap, "%s", waterQualityName(s.graphics.waterQuality));
                outAccentOn = true;
                break;
            case 11:
                outLabel = "SKY & CLOUDS";
                std::snprintf(outVal, valCap, "%s", cloudQualityName(s.graphics.cloudQuality));
                outAccentOn = (s.graphics.cloudQuality != CLOUDS_OFF);
                break;
            case 12:
                outLabel = "DRAW DISTANCE";
                std::snprintf(outVal, valCap, "%d M", (int)std::round(s.graphics.drawDistance));
                break;
            case 13:
                outLabel = "PARTICLE DENSITY";
                std::snprintf(outVal, valCap, "%d%%", (int)std::round(s.graphics.particleDensity * 100.0f));
                break;
            case 14:
                outLabel = "TIME OF DAY";
                std::snprintf(outVal, valCap, "%s",
                              kTodNames[std::max(0, std::min(2, s.gameplay.timeOfDay))]);
                outAccentOn = true;
                break;
            case 15:
                outLabel = "SHOW FPS & MS";
                std::snprintf(outVal, valCap, "%s", s.graphics.showFps ? "ON" : "OFF");
                outAccentOn = s.graphics.showFps;
                break;
            case 16:
#ifdef __EMSCRIPTEN__
                outLabel = "CANVAS DPR CAP";
                std::snprintf(outVal, valCap, "%.2fX", s.graphics.maxDpr);
#else
                outLabel = "VSYNC";
                std::snprintf(outVal, valCap, "%s", s.graphics.vsync ? "ON" : "OFF");
                outAccentOn = s.graphics.vsync;
#endif
                break;
            default: break;
        }
    } else if (tab == TAB_AUDIO) {
        switch (row) {
            case 0:
                outLabel = "AUDIO OUTPUT";
                std::snprintf(outVal, valCap, "%s", s.audio.muted ? "MUTED" : "ACTIVE");
                outAccentOn = !s.audio.muted;
                break;
            case 1:
                outLabel = "RADIO STATION";
                std::snprintf(outVal, valCap, "%s", radioStationName(s.audio.radioStation));
                outAccentOn = (s.audio.radioStation != 0);
                break;
            case 2:
                outLabel = "MUSIC VOLUME  (SKATE 3 RADIO)";
                std::snprintf(outVal, valCap, "%d%%", (int)std::round(s.audio.musicVolume * 100.0f));
                break;
            case 3:
                outLabel = "MASTER VOLUME";
                std::snprintf(outVal, valCap, "%d%%", (int)std::round(s.audio.masterVolume * 100.0f));
                break;
            case 4:
                outLabel = "SFX VOLUME  (POP / GRIND / LAND)";
                std::snprintf(outVal, valCap, "%d%%", (int)std::round(s.audio.sfxVolume * 100.0f));
                break;
            case 5:
                outLabel = "BOARD & ROLL  (WHEELS / SLIDE)";
                std::snprintf(outVal, valCap, "%d%%", (int)std::round(s.audio.rollVolume * 100.0f));
                break;
            case 6:
                outLabel = "AMBIENT  (SURF / TRAFFIC / REVERB)";
                std::snprintf(outVal, valCap, "%d%%", (int)std::round(s.audio.ambientVolume * 100.0f));
                break;
            default: break;
        }
    } else if (tab == TAB_GAMEPLAY) {
        switch (row) {
            case 0:
                outLabel = "DIFFICULTY";
                std::snprintf(outVal, valCap, "%s", difficultyName(s.gameplay.difficulty));
                outAccentOn = true;
                break;
            case 1:
                outLabel = "CAMERA MODE";
                std::snprintf(outVal, valCap, "%s", kCameraNames[std::max(0, std::min(2, s.gameplay.defaultCamera))]);
                outAccentOn = true;
                break;
            case 2:
                outLabel = "CAMERA FOV OFFSET";
                std::snprintf(outVal, valCap, "%+d°", (int)std::round(s.gameplay.fovOffsetDeg));
                break;
            case 3:
                outLabel = "CAMERA SHAKE";
                std::snprintf(outVal, valCap, "%d%%", (int)std::round(s.gameplay.cameraShakeScale * 100.0f));
                break;
            case 4:
                outLabel = "MOUSE SENSITIVITY";
                std::snprintf(outVal, valCap, "%.2fX", s.gameplay.mouseSensitivity);
                break;
            case 5:
                outLabel = "INVERT ORBIT Y";
                std::snprintf(outVal, valCap, "%s", s.gameplay.invertOrbitY ? "ON" : "OFF");
                outAccentOn = s.gameplay.invertOrbitY;
                break;
            case 6:
                outLabel = "GAMEPAD DEADZONE";
                std::snprintf(outVal, valCap, "%d%%", (int)std::round(s.gameplay.gamepadDeadzone * 100.0f));
                break;
            case 7:
                outLabel = "SPEED UNIT";
                std::snprintf(outVal, valCap, "%s", s.gameplay.speedUnit == 1 ? "MPH" : "KM/H");
                outAccentOn = true;
                break;
            case 8:
                outLabel = "MINI-MAP RADAR";
                std::snprintf(outVal, valCap, "%s", s.gameplay.showMinimap ? "ON" : "OFF");
                outAccentOn = s.gameplay.showMinimap;
                break;
            case 9:
                outLabel = "CITY TRAFFIC";
                std::snprintf(outVal, valCap, "%s", s.gameplay.trafficEnabled ? "ON" : "OFF");
                outAccentOn = s.gameplay.trafficEnabled;
                break;
            case 10:
                outLabel = "AI SKATERS";
                std::snprintf(outVal, valCap, "%s", s.gameplay.aiSkatersEnabled ? "ON" : "OFF");
                outAccentOn = s.gameplay.aiSkatersEnabled;
                break;
            case 11:
                outLabel = "FLICK-IT ANALYZER";
                std::snprintf(outVal, valCap, "%s", s.gameplay.showFlickAnalyzer ? "ON" : "OFF");
                outAccentOn = s.gameplay.showFlickAnalyzer;
                break;
            case 12:
                outLabel = "TRICK FEED";
                std::snprintf(outVal, valCap, "%s", s.gameplay.showTrickFeed ? "ON" : "OFF");
                outAccentOn = s.gameplay.showTrickFeed;
                break;
            case 13:
                outLabel = "CONTROL HINTS";
                std::snprintf(outVal, valCap, "%s", s.gameplay.showWhisperHints ? "ON" : "OFF");
                outAccentOn = s.gameplay.showWhisperHints;
                break;
            case 14:
                outLabel = "SKATER OUTFIT";
                std::snprintf(outVal, valCap, "%s", kOutfitNames[std::max(0, std::min(3, s.gameplay.outfitIdx))]);
                outAccentOn = true;
                break;
            case 15:
                outLabel = "PRO DECK GRAPHIC";
                std::snprintf(outVal, valCap, "%s", kDeckNames[std::max(0, std::min(3, s.gameplay.deckIdx))]);
                outAccentOn = true;
                break;
            case 16:
                outLabel = "SKATER STANCE";
                std::snprintf(outVal, valCap, "%s", s.gameplay.defaultStance == 1 ? "GOOFY" : "REGULAR");
                outAccentOn = true;
                break;
            default: break;
        }
    }
}

MenuAction PauseMenu::handleEvent(const SDL_Event& ev, int w, int h,
                                  GameSettings& settings, int& outWarpDistrict) {
    outWarpDistrict = -1;

    // Allow clicking the top-right [ESC] MENU HUD button when menu is closed & pointer unlocked
    if (!open_) {
        if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT &&
            SDL_GetRelativeMouseMode() == SDL_FALSE) {
            float bx, by, bw, bh;
            menuTriggerRect(w, h, bx, by, bw, bh);
            float mx = (float)ev.button.x;
            float my = (float)ev.button.y;
            if (mx >= bx && mx <= bx + bw && my >= by && my <= by + bh) {
                open(TAB_FAST_TRAVEL);
            }
        }
        return MENU_NONE;
    }

    Layout L{};
    computeLayout(w, h, L);

    // ---- Keyboard Navigation ----
    if (ev.type == SDL_KEYDOWN) {
        SDL_Keycode sym = ev.key.keysym.sym;
        SDL_Scancode sc = ev.key.keysym.scancode;
        bool shift = (ev.key.keysym.mod & KMOD_SHIFT) != 0;

        if (sym == SDLK_ESCAPE || sc == SDL_SCANCODE_ESCAPE) {
            close();
            return MENU_RESUME;
        }

        if (sym == SDLK_TAB || sc == SDL_SCANCODE_TAB) {
            activeTab_ = (activeTab_ + (shift ? (TAB_COUNT - 1) : 1)) % TAB_COUNT;
            selectedIdx_ = 0;
            draggingRow_ = -1;
            queueSound(0);
            return MENU_NONE;
        }

        if (sym == SDLK_q && activeTab_ != TAB_FAST_TRAVEL) {
            activeTab_ = (activeTab_ + TAB_COUNT - 1) % TAB_COUNT;
            selectedIdx_ = 0;
            draggingRow_ = -1;
            queueSound(0);
            return MENU_NONE;
        }
        if (sym == SDLK_e && activeTab_ != TAB_FAST_TRAVEL) {
            activeTab_ = (activeTab_ + 1) % TAB_COUNT;
            selectedIdx_ = 0;
            draggingRow_ = -1;
            queueSound(0);
            return MENU_NONE;
        }

        // Direct 1-9, 0 Fast Travel keys while on Play & Fast Travel tab
        if (activeTab_ == TAB_FAST_TRAVEL) {
            int digit = -1;
            if (sym >= SDLK_1 && sym <= SDLK_9) digit = (int)(sym - SDLK_1);
            else if (sym == SDLK_0) digit = 9;
            if (digit >= 0 && digit < 10) {
                outWarpDistrict = digit;
                open_ = false;
                draggingRow_ = -1;
                queueSound(1);
                return MENU_WARP_DISTRICT;
            }
        }

        int count = L.rowCount;
        if (sym == SDLK_UP || sym == SDLK_w) {
            if (activeTab_ == TAB_FAST_TRAVEL) {
                if (selectedIdx_ < 4) {
                    static const int kUpFromMode[4] = {9, 10, 12, 13};
                    selectedIdx_ = kUpFromMode[selectedIdx_];
                } else if (selectedIdx_ < 9) {
                    static const int kUpFromRow1[5] = {0, 1, 1, 2, 3};
                    selectedIdx_ = kUpFromRow1[selectedIdx_ - 4];
                } else {
                    selectedIdx_ -= 5;
                }
            } else if (count > 0) {
                selectedIdx_ = (selectedIdx_ + count - 1) % count;
            }
            queueSound(0);
            return MENU_NONE;
        }
        if (sym == SDLK_DOWN || sym == SDLK_s) {
            if (activeTab_ == TAB_FAST_TRAVEL) {
                if (selectedIdx_ < 4) {
                    static const int kDownFromMode[4] = {4, 5, 7, 8};
                    selectedIdx_ = kDownFromMode[selectedIdx_];
                } else if (selectedIdx_ < 9) {
                    selectedIdx_ += 5;
                } else {
                    static const int kDownFromRow2[5] = {0, 1, 2, 2, 3};
                    selectedIdx_ = kDownFromRow2[selectedIdx_ - 9];
                }
            } else if (count > 0) {
                selectedIdx_ = (selectedIdx_ + 1) % count;
            }
            queueSound(0);
            return MENU_NONE;
        }

        if (sym == SDLK_LEFT || sym == SDLK_a) {
            if (activeTab_ == TAB_FAST_TRAVEL) {
                if (selectedIdx_ < 4) {
                    selectedIdx_ = (selectedIdx_ + 3) % 4;
                } else {
                    int card = selectedIdx_ - 4;
                    int row = card / 5;
                    int col = (card % 5 + 4) % 5;
                    selectedIdx_ = 4 + row * 5 + col;
                }
                queueSound(0);
                return MENU_NONE;
            }
            if (activeTab_ == TAB_CONTROLS) {
                activeTab_ = (activeTab_ + TAB_COUNT - 1) % TAB_COUNT;
                selectedIdx_ = 0;
                queueSound(0);
                return MENU_NONE;
            }
            if (count > 0) {
                return stepRow(activeTab_, selectedIdx_, -1, settings);
            }
        }
        if (sym == SDLK_RIGHT || sym == SDLK_d) {
            if (activeTab_ == TAB_FAST_TRAVEL) {
                if (selectedIdx_ < 4) {
                    selectedIdx_ = (selectedIdx_ + 1) % 4;
                } else {
                    int card = selectedIdx_ - 4;
                    int row = card / 5;
                    int col = (card % 5 + 1) % 5;
                    selectedIdx_ = 4 + row * 5 + col;
                }
                queueSound(0);
                return MENU_NONE;
            }
            if (activeTab_ == TAB_CONTROLS) {
                activeTab_ = (activeTab_ + 1) % TAB_COUNT;
                selectedIdx_ = 0;
                queueSound(0);
                return MENU_NONE;
            }
            if (count > 0) {
                return stepRow(activeTab_, selectedIdx_, +1, settings);
            }
        }

        if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER || sym == SDLK_SPACE) {
            if (activeTab_ == TAB_FAST_TRAVEL) {
                if (selectedIdx_ >= 0 && selectedIdx_ < 3) {
                    requestedMode_ = selectedIdx_;
                    open_ = false;
                    draggingRow_ = -1;
                    queueSound(1);
                    return MENU_START_MODE;
                }
                if (selectedIdx_ == 3) {
                    open_ = false;
                    draggingRow_ = -1;
                    queueSound(1);
                    return MENU_TOGGLE_DROPPER;
                }
                outWarpDistrict = std::max(0, std::min(9, selectedIdx_ - 4));
                open_ = false;
                draggingRow_ = -1;
                queueSound(1);
                return MENU_WARP_DISTRICT;
            }
            if (count > 0) {
                return stepRow(activeTab_, selectedIdx_, +1, settings);
            }
        }
        return MENU_NONE;
    }

    // ---- Mouse Motion (Hover + Active Slider Drag) ----
    if (ev.type == SDL_MOUSEMOTION) {
        mouseX_ = (float)ev.motion.x;
        mouseY_ = (float)ev.motion.y;

        if (draggingRow_ >= 0 && draggingRow_ < L.rowCount &&
            itemKindForRow(activeTab_, draggingRow_) == ITEM_SLIDER) {
            const Rect& cr = L.ctrlRects[draggingRow_];
            float trackX = cr.x + 4.0f * L.u;
            float trackW = std::max(20.0f, cr.w - 64.0f * L.u);
            float norm = (mouseX_ - trackX) / trackW;
            return setSliderNorm(activeTab_, draggingRow_, norm, settings);
        }

        int prevHoverTab = hoveredTab_;
        int prevHoverItem = hoveredItem_;
        hoveredTab_ = -1;
        hoveredItem_ = -1;
        hoveredBtn_ = -1;

        if (L.resumeBtn.contains(mouseX_, mouseY_)) hoveredBtn_ = 0;
        else if (L.resetBtn.w > 1.0f && L.resetBtn.contains(mouseX_, mouseY_)) hoveredBtn_ = 1;
        else if (L.quitBtn.w > 1.0f && L.quitBtn.contains(mouseX_, mouseY_)) hoveredBtn_ = 2;

        for (int i = 0; i < TAB_COUNT; ++i) {
            if (L.tabRects[i].contains(mouseX_, mouseY_)) {
                hoveredTab_ = i;
                break;
            }
        }

        if (activeTab_ == TAB_FAST_TRAVEL) {
            for (int i = 0; i < 4; ++i) {
                if (L.modeBtns[i].contains(mouseX_, mouseY_)) {
                    hoveredItem_ = i;
                    selectedIdx_ = i;
                    break;
                }
            }
            if (hoveredItem_ < 0) {
                for (int i = 0; i < 10; ++i) {
                    if (L.rowRects[i].contains(mouseX_, mouseY_)) {
                        hoveredItem_ = 4 + i;
                        selectedIdx_ = 4 + i;
                        break;
                    }
                }
            }
        } else if (L.rowCount > 0) {
            for (int i = 0; i < L.rowCount; ++i) {
                if (L.rowRects[i].contains(mouseX_, mouseY_)) {
                    hoveredItem_ = i;
                    selectedIdx_ = i;
                    break;
                }
            }
        }

        if ((hoveredTab_ >= 0 && hoveredTab_ != prevHoverTab) ||
            (hoveredItem_ >= 0 && hoveredItem_ != prevHoverItem)) {
            queueSound(0);
        }
        return MENU_NONE;
    }

    // ---- Mouse Button Up ----
    if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
        draggingRow_ = -1;
        return MENU_NONE;
    }

    // ---- Mouse Button Down ----
    if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
        mouseX_ = (float)ev.button.x;
        mouseY_ = (float)ev.button.y;

        // Clicking outside modal resumes cleanly
        if (!L.panel.contains(mouseX_, mouseY_)) {
            close();
            return MENU_RESUME;
        }

        if (L.resumeBtn.contains(mouseX_, mouseY_)) {
            close();
            return MENU_RESUME;
        }
        if (L.quitBtn.w > 1.0f && L.quitBtn.contains(mouseX_, mouseY_)) {
            queueSound(2);
            return MENU_QUIT;
        }
        if (L.resetBtn.w > 1.0f && L.resetBtn.contains(mouseX_, mouseY_)) {
            return resetCurrentTab(settings);
        }

        for (int i = 0; i < TAB_COUNT; ++i) {
            if (L.tabRects[i].contains(mouseX_, mouseY_)) {
                if (activeTab_ != i) {
                    activeTab_ = i;
                    selectedIdx_ = 0;
                    draggingRow_ = -1;
                    queueSound(0);
                }
                return MENU_NONE;
            }
        }

        if (activeTab_ == TAB_FAST_TRAVEL) {
            for (int i = 0; i < 4; ++i) {
                if (L.modeBtns[i].contains(mouseX_, mouseY_)) {
                    open_ = false;
                    draggingRow_ = -1;
                    queueSound(1);
                    if (i < 3) {
                        requestedMode_ = i;
                        return MENU_START_MODE;
                    }
                    return MENU_TOGGLE_DROPPER;
                }
            }
            for (int i = 0; i < 10; ++i) {
                if (L.rowRects[i].contains(mouseX_, mouseY_)) {
                    outWarpDistrict = i;
                    open_ = false;
                    draggingRow_ = -1;
                    queueSound(1);
                    return MENU_WARP_DISTRICT;
                }
            }
            return MENU_NONE;
        }

        for (int i = 0; i < L.rowCount; ++i) {
            if (!L.rowRects[i].contains(mouseX_, mouseY_)) continue;
            selectedIdx_ = i;
            ItemKind kind = itemKindForRow(activeTab_, i);
            const Rect& cr = L.ctrlRects[i];

            if (kind == ITEM_SLIDER) {
                float trackX = cr.x + 4.0f * L.u;
                float trackW = std::max(20.0f, cr.w - 64.0f * L.u);
                // Allow clicking anywhere on the slider control area to jump & drag
                if (mouseX_ >= cr.x - 10.0f * L.u) {
                    draggingRow_ = i;
                    float norm = (mouseX_ - trackX) / trackW;
                    queueSound(0);
                    return setSliderNorm(activeTab_, i, norm, settings);
                }
                return stepRow(activeTab_, i, +1, settings);
            }

            if (kind == ITEM_SELECTOR) {
                float midX = cr.x + cr.w * 0.5f;
                int dir = (mouseX_ >= cr.x && mouseX_ < midX) ? -1 : +1;
                return stepRow(activeTab_, i, dir, settings);
            }

            if (kind == ITEM_TOGGLE) {
                return stepRow(activeTab_, i, +1, settings);
            }
        }
    }

    return MENU_NONE;
}

void PauseMenu::draw(QuadBatch& qb, const HudTelemetry& t,
                     const GameSettings& settings, int w, int h) {
    if (!open_ || !font_ || !font_->valid() || w <= 0 || h <= 0) return;

    Layout L{};
    computeLayout(w, h, L);
    const float u = L.u;

    // 1. Cinematic smoky backdrop scrim
    qb.rectGrad(0.0f, 0.0f, (float)w, (float)h,
                Vec4(0.025f, 0.032f, 0.045f, 0.76f),
                Vec4(0.015f, 0.020f, 0.030f, 0.84f));

    // 2. Main Architectural Modal Panel
    const Rect& P = L.panel;
    qb.rect(P.x + 6.0f * u, P.y + 8.0f * u, P.w, P.h, Vec4(0.0f, 0.0f, 0.0f, 0.52f));
    qb.rectGrad(P.x, P.y, P.w, P.h, mRgba(M_INK_TOP, 0.96f), mRgba(M_INK_BOT, 0.98f));
    qb.rectOutline(P.x, P.y, P.w, P.h, std::max(1.0f, 1.2f * u), Vec4(1.0f, 1.0f, 1.0f, 0.10f));
    qb.rect(P.x, P.y, P.w, 3.5f * u, mRgba(M_GOLD, 0.98f));

    // 3. Header Bar
    rectGradH(qb, L.header.x, L.header.y + 3.5f * u, L.header.w, L.header.h - 3.5f * u,
              Vec4(0.969f, 0.710f, 0.0f, 0.10f), Vec4(0.0f, 0.0f, 0.0f, 0.0f));
    qb.rect(P.x, L.header.y + L.header.h, P.w, std::max(1.0f, 1.0f * u), Vec4(1.0f, 1.0f, 1.0f, 0.09f));

    // Brand Title
    float titleSz = 25.0f * u;
    float subSz   = 13.5f * u;
    float titleX  = P.x + 22.0f * u;
    float titleY  = L.header.y + (L.header.h - titleSz) * 0.5f;
    font_->draw(qb, titleX, titleY, titleSz, mRgba(M_WHITE, 1.0f), "PORT CARVERTON", true, 0.16f);
    float brandW = font_->measure("PORT CARVERTON", titleSz);
    font_->draw(qb, titleX + brandW + 14.0f * u, L.header.y + (L.header.h - subSz) * 0.5f + 2.0f * u,
                subSz, mRgba(M_GOLD, 0.96f), "// PAUSE & SETTINGS", true, 0.12f);

    // Header Buttons (RESUME & native QUIT)
    auto drawActionBtn = [&](const Rect& r, const char* label, const Vec3& accent, bool hovered, bool filled) {
        if (r.w <= 1.0f) return;
        if (filled) {
            qb.rect(r.x, r.y, r.w, r.h, mRgba(hovered ? M_GOLD_HI : accent, hovered ? 0.98f : 0.90f));
            float sz = 14.0f * u;
            font_->drawAligned(qb, r.x + r.w * 0.5f, r.y + (r.h - sz) * 0.5f, sz,
                               Vec4(0.04f, 0.05f, 0.07f, 1.0f), label, 1, false, 0.10f);
        } else {
            qb.rect(r.x, r.y, r.w, r.h, mRgba(hovered ? M_SURF_HI : M_SURFACE, hovered ? 0.95f : 0.78f));
            qb.rectOutline(r.x, r.y, r.w, r.h, std::max(1.0f, 1.2f * u),
                           mRgba(hovered ? accent : M_TEXT_DIM, hovered ? 0.85f : 0.35f));
            float sz = 13.5f * u;
            font_->drawAligned(qb, r.x + r.w * 0.5f, r.y + (r.h - sz) * 0.5f, sz,
                               mRgba(hovered ? M_WHITE : M_TEXT_SUB, 0.96f), label, 1, true, 0.08f);
        }
    };

    drawActionBtn(L.resumeBtn, "RESUME [ESC]", M_GOLD, hoveredBtn_ == 0, true);
    drawActionBtn(L.quitBtn, "QUIT", M_RED, hoveredBtn_ == 2, false);

    // 4. 5-Tab Navigation Bar
    for (int i = 0; i < TAB_COUNT; ++i) {
        const Rect& tr = L.tabRects[i];
        bool active = (i == activeTab_);
        bool hov    = (i == hoveredTab_);

        if (active) {
            qb.rectGrad(tr.x, tr.y, tr.w, tr.h,
                        Vec4(0.969f, 0.710f, 0.0f, 0.16f),
                        Vec4(0.969f, 0.710f, 0.0f, 0.05f));
            qb.rect(tr.x, tr.y + tr.h - 3.0f * u, tr.w, 3.0f * u, mRgba(M_GOLD, 1.0f));
        } else if (hov) {
            qb.rect(tr.x, tr.y, tr.w, tr.h, Vec4(1.0f, 1.0f, 1.0f, 0.05f));
            qb.rect(tr.x, tr.y + tr.h - 2.0f * u, tr.w, 2.0f * u, mRgba(M_WHITE, 0.25f));
        } else {
            qb.rect(tr.x, tr.y, tr.w, tr.h, Vec4(0.0f, 0.0f, 0.0f, 0.16f));
        }

        if (i > 0) {
            qb.rect(tr.x, tr.y + 8.0f * u, std::max(1.0f, 1.0f * u), tr.h - 16.0f * u,
                    Vec4(1.0f, 1.0f, 1.0f, 0.07f));
        }

        float tSz = fitFontSize(*font_, kTabNames[i], 14.5f * u, tr.w - 14.0f * u);
        Vec3 col = active ? M_WHITE : (hov ? M_GOLD_HI : M_TEXT_SUB);
        font_->drawAligned(qb, tr.x + tr.w * 0.5f, tr.y + (tr.h - tSz) * 0.5f, tSz,
                           mRgba(col, active ? 1.0f : 0.88f), kTabNames[i], 1, active, active ? 0.12f : 0.06f);
    }
    qb.rect(P.x, L.tabRects[0].y + L.tabRects[0].h, P.w, std::max(1.0f, 1.0f * u),
            Vec4(1.0f, 1.0f, 1.0f, 0.09f));

    // 5. Tab Content Body
    char buf[128];

    if (activeTab_ == TAB_FAST_TRAVEL) {
        // A. Top Row: 4 Skate 3 Mode Launch Buttons
        for (int i = 0; i < 4; ++i) {
            const Rect& mr = L.modeBtns[i];
            const ModeLaunchInfo& mi = kModeLaunches[i];
            bool isActiveMode = (i < 3) ? (t.activeMode == i && !t.dropperActive) : t.dropperActive;
            bool sel = (selectedIdx_ == i || hoveredItem_ == i);

            qb.rectGrad(mr.x, mr.y, mr.w, mr.h,
                        mRgba(sel ? M_SURF_HI : M_SURFACE, sel ? 0.96f : 0.82f),
                        mRgba(sel ? M_SURFACE : M_INK_BOT, 0.94f));
            if (sel || isActiveMode) {
                rectGradH(qb, mr.x, mr.y, mr.w * 0.72f, mr.h,
                          mRgba(mi.accent, sel ? 0.20f : 0.10f),
                          mRgba(mi.accent, 0.0f));
            }
            qb.rect(mr.x, mr.y, 4.0f * u, mr.h, mRgba(mi.accent, (sel || isActiveMode) ? 1.0f : 0.75f));
            qb.rectOutline(mr.x, mr.y, mr.w, mr.h, std::max(1.0f, (sel ? 1.6f : 1.0f) * u),
                           mRgba(sel ? mi.accent : (isActiveMode ? mi.accent : M_WHITE),
                                 sel ? 0.92f : (isActiveMode ? 0.55f : 0.12f)));

            float pad = 11.0f * u;
            // Badge pill on top-right
            const char* tag = isActiveMode ? "ACTIVE" : mi.badge;
            float bSz = 10.5f * u;
            float bw = font_->measure(tag, bSz) + 12.0f * u;
            float bx = mr.x + mr.w - pad - bw;
            float by = mr.y + 8.0f * u;
            drawSlantPill(qb, bx, by, bw, 16.0f * u, 3.0f * u,
                          mRgba(mi.accent, isActiveMode ? 0.94f : 0.22f));
            font_->drawAligned(qb, bx + bw * 0.5f, by + 2.5f * u, bSz,
                               isActiveMode ? Vec4(0.04f, 0.05f, 0.07f, 1.0f) : mRgba(mi.accent, 0.98f),
                               tag, 1, false, 0.08f);

            float maxTitleW = std::max(40.0f * u, bx - (mr.x + pad) - 6.0f * u);
            float tSz = fitFontSize(*font_, mi.title, 15.0f * u, maxTitleW);
            font_->draw(qb, mr.x + pad, mr.y + 9.0f * u, tSz,
                        mRgba(sel ? M_WHITE : M_WHITE, 0.98f), mi.title, true, 0.14f);

            float sSz = fitFontSize(*font_, mi.sub, 11.5f * u, mr.w - pad * 2.0f);
            font_->draw(qb, mr.x + pad, mr.y + mr.h - 20.0f * u, sSz,
                        mRgba(sel ? M_GOLD_HI : M_TEXT_SUB, 0.92f), mi.sub, false, 0.0f);
        }

        // B. Middle 2x5 Port Carverton 10-District Fast Travel Cards (1-9, 0)
        int ownedCount = 0;
        int killedCount = 0;

        for (int i = 0; i < 10; ++i) {
            const Rect& cr = L.rowRects[i];
            const DistrictStatus& ds = t.districts[i];
            const DefaultDistrictInfo& def = kDefaultDistricts[i];

            const char* dName = ds.name[0] ? ds.name : def.name;
            const char* sName = ds.spotName[0] ? ds.spotName : def.spot;
            int ownTgt  = ds.ownTarget > 0 ? ds.ownTarget : def.ownTarget;
            int killTgt = ds.killTarget > 0 ? ds.killTarget : def.killTarget;
            int bestSc  = std::max(0, ds.bestScore);
            int gFound  = std::max(0, ds.gapsFound);
            int gTotal  = ds.gapsTotal > 0 ? ds.gapsTotal : def.gapsTotal;
            bool isCurr = (i == t.activeDistrictIdx);
            bool sel    = (selectedIdx_ == 4 + i || hoveredItem_ == 4 + i);
            if (ds.owned) ++ownedCount;
            if (ds.killed) ++killedCount;

            // Card surface
            qb.rectGrad(cr.x, cr.y, cr.w, cr.h,
                        mRgba(sel ? M_SURF_HI : M_SURFACE, sel ? 0.96f : 0.78f),
                        mRgba(sel ? M_SURFACE : M_INK_BOT, 0.94f));
            Vec3 stripeCol = sel ? M_GOLD : (isCurr ? M_CYAN : M_TEXT_DIM);
            qb.rect(cr.x, cr.y, 3.5f * u, cr.h, mRgba(stripeCol, sel ? 1.0f : 0.70f));
            qb.rectOutline(cr.x, cr.y, cr.w, cr.h, std::max(1.0f, (sel ? 1.6f : 1.0f) * u),
                           mRgba(sel ? M_GOLD : M_WHITE, sel ? 0.85f : 0.10f));

            // Top row: District warp key slant badge (1-9, 0) + CURRENT / status pill
            float pad = 9.0f * u;
            float numW = 24.0f * u;
            float numH = 18.5f * u;
            drawSlantPill(qb, cr.x + pad, cr.y + pad, numW, numH, 3.5f * u,
                          mRgba(sel ? M_GOLD : M_CYAN, 0.95f));
            std::snprintf(buf, sizeof(buf), "%d", (i == 9) ? 0 : (i + 1));
            font_->drawAligned(qb, cr.x + pad + numW * 0.5f, cr.y + pad + 2.2f * u, 13.0f * u,
                               Vec4(0.04f, 0.05f, 0.07f, 1.0f), buf, 1, false, 0.10f);

            if (ds.killed || ds.owned || isCurr) {
                const char* badgeTxt = ds.killed ? "KILLED" : (ds.owned ? "OWNED" : "HERE");
                Vec3 badgeCol = ds.killed ? M_GOLD : (ds.owned ? M_GREEN : M_CYAN);
                float bSz = 10.5f * u;
                float bw = font_->measure(badgeTxt, bSz) + 12.0f * u;
                float bx = cr.x + cr.w - pad - bw;
                drawSlantPill(qb, bx, cr.y + pad + 0.5f * u, bw, 17.5f * u, 3.5f * u,
                              mRgba(badgeCol, 0.22f));
                font_->drawAligned(qb, bx + bw * 0.5f, cr.y + pad + 3.5f * u, bSz,
                                   mRgba(badgeCol, 0.98f), badgeTxt, 1, false, 0.08f);
            }

            // District Name & Spot Name (fitted cleanly to 5-col card width)
            float innerW = cr.w - pad * 2.0f;
            float nameSz = fitFontSize(*font_, dName, 14.2f * u, innerW);
            font_->draw(qb, cr.x + pad, cr.y + pad + 25.0f * u, nameSz,
                        mRgba(M_WHITE, 0.98f), dName, true, 0.12f);

            float spotSz = fitFontSize(*font_, sName, 11.2f * u, innerW);
            font_->draw(qb, cr.x + pad, cr.y + pad + 44.0f * u, spotSz,
                        mRgba(M_TEXT_SUB, 0.92f), sName, false, 0.0f);

            // Own-The-Spot target progress bar
            float barY = cr.y + cr.h - 35.0f * u;
            float barW = innerW;
            float barH = 4.5f * u;
            int activeTarget = ds.owned ? killTgt : ownTgt;
            float prog = (activeTarget > 0) ? clampf((float)bestSc / (float)activeTarget, 0.0f, 1.0f) : 0.0f;
            if (ds.killed) prog = 1.0f;

            qb.rect(cr.x + pad, barY, barW, barH, Vec4(1.0f, 1.0f, 1.0f, 0.10f));
            if (prog > 0.005f) {
                Vec3 pCol = ds.killed ? M_GOLD : (ds.owned ? M_GREEN : M_CYAN);
                qb.rect(cr.x + pad, barY, barW * prog, barH, mRgba(pCol, 0.92f));
            }

            // Bottom meta row: Gaps + Target / Fast Travel CTA
            float metaY = cr.y + cr.h - 23.0f * u;
            float metaSz = 10.8f * u;
            std::snprintf(buf, sizeof(buf), "GAPS %d/%d", gFound, gTotal);
            float gSz = fitFontSize(*font_, buf, metaSz, innerW * 0.48f);
            font_->draw(qb, cr.x + pad, metaY, gSz, mRgba(M_GOLD_HI, 0.92f), buf, false, 0.0f);

            if (sel) {
                const char* cta = "WARP >>";
                float cSz = fitFontSize(*font_, cta, metaSz, innerW * 0.48f);
                font_->drawAligned(qb, cr.x + cr.w - pad, metaY, cSz,
                                   mRgba(M_GOLD, 1.0f), cta, 2, true, 0.10f);
            } else {
                char numBuf[24];
                formatMenuCommas(activeTarget, numBuf, sizeof(numBuf));
                std::snprintf(buf, sizeof(buf), "%s %s", ds.owned ? "KILL" : "OWN", numBuf);
                float tSz = fitFontSize(*font_, buf, metaSz, innerW * 0.50f);
                font_->drawAligned(qb, cr.x + cr.w - pad, metaY, tSz,
                                   mRgba(M_TEXT_DIM, 0.95f), buf, 2, false, 0.0f);
            }
        }

        // C. Bottom Port Carverton Career, Secrets & Board Sales Summary Bar
        float sumY = L.body.y + L.body.h - 38.0f * u;
        float sumH = 36.0f * u;
        qb.rect(L.body.x, sumY, L.body.w, sumH, mRgba(M_SURFACE, 0.65f));
        qb.rect(L.body.x, sumY, 3.5f * u, sumH, mRgba(M_GOLD, 0.95f));

        float sSz = 13.0f * u;
        float ty = sumY + (sumH - sSz) * 0.5f;
        char salesStr[24];
        formatMenuCommas(t.boardSales, salesStr, sizeof(salesStr));
        std::snprintf(buf, sizeof(buf), "BOARDS SOLD  %s", salesStr);
        font_->draw(qb, L.body.x + 14.0f * u, ty, sSz, mRgba(M_GOLD, 0.98f), buf, true, 0.10f);

        int secFound = std::max(0, t.secretsFound);
        int secTotal = std::max(1, t.secretsTotal);
        std::snprintf(buf, sizeof(buf), "SECRETS %d/%d   •   GAPS %d/%d   •   OWNED %d/10   •   KILLED %d/10",
                      secFound, secTotal, t.gapsFound, std::max(1, t.gapsTotal), ownedCount, killedCount);
        float midSz = fitFontSize(*font_, buf, sSz, L.body.w * 0.54f);
        font_->drawAligned(qb, L.body.x + L.body.w * 0.52f, sumY + (sumH - midSz) * 0.5f, midSz,
                           mRgba(M_WHITE, 0.94f), buf, 1, false, 0.0f);

        char bestStr[24];
        formatMenuCommas(t.bestLine, bestStr, sizeof(bestStr));
        std::snprintf(buf, sizeof(buf), "BEST LINE  %s", bestStr);
        font_->drawAligned(qb, L.body.x + L.body.w - 14.0f * u, ty, sSz,
                           mRgba(M_CYAN, 0.96f), buf, 2, true, 0.08f);
    } else if (activeTab_ == TAB_GRAPHICS || activeTab_ == TAB_AUDIO || activeTab_ == TAB_GAMEPLAY) {
        // Draw Interactive Settings Rows
        for (int i = 0; i < L.rowCount; ++i) {
            const Rect& rr = L.rowRects[i];
            const Rect& cr = L.ctrlRects[i];
            bool sel = (i == selectedIdx_ || i == hoveredItem_ || i == draggingRow_);
            ItemKind kind = itemKindForRow(activeTab_, i);

            // Row background
            if (sel) {
                rectGradH(qb, rr.x, rr.y, rr.w, rr.h,
                          Vec4(0.969f, 0.710f, 0.0f, 0.14f),
                          Vec4(0.16f, 0.19f, 0.25f, 0.72f));
                qb.rect(rr.x, rr.y, 3.5f * u, rr.h, mRgba(M_GOLD, 1.0f));
            } else {
                qb.rect(rr.x, rr.y, rr.w, rr.h, mRgba(M_SURFACE, 0.48f));
            }
            qb.rect(rr.x, rr.y + rr.h - 1.0f, rr.w, 1.0f, Vec4(1.0f, 1.0f, 1.0f, 0.05f));

            const char* label = "";
            bool accentOn = false;
            formatRowText(activeTab_, i, settings, label, buf, sizeof(buf), accentOn);

            float maxLblW = std::max(60.0f * u, cr.x - rr.x - 22.0f * u);
            float baseLblSz = (activeTab_ == TAB_AUDIO ? 14.5f : 13.5f) * u;
            float lblSz = fitFontSize(*font_, label, baseLblSz, maxLblW);
            font_->draw(qb, rr.x + 12.0f * u, rr.y + (rr.h - lblSz) * 0.5f, lblSz,
                        mRgba(sel ? M_WHITE : M_TEXT_SUB, sel ? 1.0f : 0.92f), label, sel, 0.04f);

            // Control Widget (Slider / Selector / Toggle)
            if (kind == ITEM_SLIDER) {
                float norm = getSliderNorm(activeTab_, i, settings);
                float valW = 54.0f * u;
                float trackX = cr.x + 4.0f * u;
                float trackW = std::max(24.0f * u, cr.w - valW - 8.0f * u);
                float trackH = 5.5f * u;
                float trackY = cr.y + (cr.h - trackH) * 0.5f;

                bool dimmedMusic = (activeTab_ == TAB_AUDIO && i == 2 && settings.audio.radioStation == 0);
                bool dimmedAudio = (activeTab_ == TAB_AUDIO && (settings.audio.muted || dimmedMusic));

                qb.rect(trackX, trackY, trackW, trackH, Vec4(1.0f, 1.0f, 1.0f, 0.14f));
                Vec3 fillCol = dimmedAudio ? M_TEXT_DIM : (sel ? M_GOLD : M_CYAN);
                if (norm > 0.002f) {
                    qb.rect(trackX, trackY, trackW * norm, trackH, mRgba(fillCol, 0.95f));
                }

                float thumbX = trackX + trackW * norm;
                float thumbR = (sel || draggingRow_ == i) ? 6.5f * u : 5.0f * u;
                qb.circle({thumbX, trackY + trackH * 0.5f}, thumbR, mRgba(M_WHITE, dimmedAudio ? 0.65f : 1.0f), 14);
                if (sel || draggingRow_ == i) {
                    qb.circle({thumbX, trackY + trackH * 0.5f}, thumbR + 2.8f * u,
                              mRgba(M_GOLD, 0.32f), 14);
                }

                float vSz = 13.5f * u;
                font_->drawAligned(qb, cr.x + cr.w, cr.y + (cr.h - vSz) * 0.5f, vSz,
                                   mRgba(sel ? M_GOLD_HI : (dimmedAudio ? M_TEXT_DIM : M_WHITE), 0.96f),
                                   buf, 2, sel, 0.06f);
            } else if (kind == ITEM_SELECTOR) {
                float arrowSz = 14.0f * u;
                float valSz = fitFontSize(*font_, buf, 13.5f * u, cr.w - 30.0f * u);
                Vec3 arrowCol = sel ? M_GOLD : M_TEXT_DIM;
                font_->draw(qb, cr.x + 4.0f * u, cr.y + (cr.h - arrowSz) * 0.5f, arrowSz,
                            mRgba(arrowCol, 0.95f), "<", false, 0.0f);
                font_->drawAligned(qb, cr.x + cr.w - 4.0f * u, cr.y + (cr.h - arrowSz) * 0.5f, arrowSz,
                                   mRgba(arrowCol, 0.95f), ">", 2, false, 0.0f);
                Vec3 vCol = sel ? M_WHITE : (accentOn ? M_GOLD_HI : M_TEXT_SUB);
                font_->drawAligned(qb, cr.x + cr.w * 0.5f, cr.y + (cr.h - valSz) * 0.5f, valSz,
                                   mRgba(vCol, 0.98f), buf, 1, sel, 0.08f);
            } else if (kind == ITEM_TOGGLE) {
                float pillW = 74.0f * u;
                float pillH = std::min(cr.h - 8.0f * u, 22.0f * u);
                float px = cr.x + cr.w - pillW;
                float py = cr.y + (cr.h - pillH) * 0.5f;
                bool isMutedAudio = (activeTab_ == TAB_AUDIO && i == 0 && settings.audio.muted);
                Vec3 bgCol = isMutedAudio ? M_RED : (accentOn ? M_GOLD : M_SURFACE);
                drawSlantPill(qb, px, py, pillW, pillH, 4.0f * u,
                              mRgba(bgCol, (accentOn || isMutedAudio) ? 0.92f : 0.85f));
                if (!accentOn && !isMutedAudio) {
                    drawSlantOutline(qb, px, py, pillW, pillH, 4.0f * u, 1.0f,
                                     Vec4(1.0f, 1.0f, 1.0f, 0.16f));
                }
                float vSz = 13.0f * u;
                Vec4 txtCol = (accentOn && !isMutedAudio)
                              ? Vec4(0.04f, 0.05f, 0.07f, 1.0f)
                              : mRgba(isMutedAudio ? M_WHITE : M_TEXT_SUB, 0.96f);
                font_->drawAligned(qb, px + pillW * 0.5f, py + (pillH - vSz) * 0.5f, vSz,
                                   txtCol, buf, 1, false, 0.08f);
            }
        }

        // Bottom contextual telemetry / hint strip inside body
        float stripY = L.body.y + L.body.h - 34.0f * u;
        float stripH = 32.0f * u;
        qb.rect(L.body.x, stripY, L.body.w, stripH, mRgba(M_SURFACE, 0.58f));
        qb.rect(L.body.x, stripY, 3.0f * u, stripH, mRgba(M_GOLD, 0.88f));
        float iSz = 13.0f * u;
        float iy = stripY + (stripH - iSz) * 0.5f;

        if (activeTab_ == TAB_GRAPHICS) {
            std::snprintf(buf, sizeof(buf),
                          "LIVE PERF:  %d FPS  •  %.1f MS  •  %d DRAW CALLS  •  %.1fK TRIS  •  INSTANT APPLY",
                          (int)std::round(clampf(t.fps, 0.0f, 999.0f)),
                          clampf(t.frameMs, 0.0f, 999.0f),
                          std::max(0, t.drawCalls),
                          std::max(0, t.activeTris) / 1000.0f);
            float sz = fitFontSize(*font_, buf, iSz, L.body.w - 28.0f * u);
            font_->draw(qb, L.body.x + 14.0f * u, stripY + (stripH - sz) * 0.5f, sz,
                        mRgba(M_CYAN, 0.95f), buf, false, 0.04f);
        } else if (activeTab_ == TAB_AUDIO) {
            const char* note = settings.audio.muted
                ? "AUDIO MUTED — Toggle AUDIO OUTPUT or press [U] in-game to unmute procedural DSP & Radio."
                : "44.1KHZ PROCEDURAL DSP — 3 Skate 3 Radio Stations, Real-Time Tunnel Reverb & Car Doppler Audio.";
            float sz = fitFontSize(*font_, note, iSz, L.body.w - 28.0f * u);
            font_->draw(qb, L.body.x + 14.0f * u, iy, sz, mRgba(M_TEXT_SUB, 0.95f), note, false, 0.0f);
        } else if (activeTab_ == TAB_GAMEPLAY) {
            int d = std::max(0, std::min(2, settings.gameplay.difficulty));
            float sz = fitFontSize(*font_, kDiffDescs[d], iSz, L.body.w - 28.0f * u);
            font_->draw(qb, L.body.x + 14.0f * u, iy, sz, mRgba(M_GOLD_HI, 0.95f), kDiffDescs[d], false, 0.04f);
        }
    } else if (activeTab_ == TAB_CONTROLS) {
        // Skatepedia 2-Column Controls & Trick Guide (V3 Complete)
        float colGap = 24.0f * u;
        float colW = (L.body.w - colGap) * 0.5f;
        float colL = L.body.x;
        float colR = L.body.x + colW + colGap;

        auto drawSec = [&](float sx, float sy, const char* title, const Vec3& col) {
            qb.rect(sx, sy + 2.0f * u, 3.5f * u, 13.0f * u, mRgba(col, 0.96f));
            font_->draw(qb, sx + 10.0f * u, sy, 14.5f * u, mRgba(col, 0.98f), title, true, 0.10f);
            qb.rect(sx, sy + 19.0f * u, colW, 1.0f, Vec4(1.0f, 1.0f, 1.0f, 0.10f));
        };

        auto drawBind = [&](float sx, float sy, const char* key, const char* desc, const Vec3& keyCol) {
            float kh = 20.5f * u;
            float kw = 110.0f * u;
            qb.rect(sx, sy, kw, kh, mRgba(M_SURFACE, 0.90f));
            qb.rect(sx, sy, 2.5f * u, kh, mRgba(keyCol, 0.90f));
            float kSz = fitFontSize(*font_, key, 11.5f * u, kw - 10.0f * u);
            font_->drawAligned(qb, sx + kw * 0.5f + 1.0f * u, sy + (kh - kSz) * 0.5f, kSz,
                               mRgba(keyCol, 0.98f), key, 1, false, 0.04f);
            float dSz = fitFontSize(*font_, desc, 13.0f * u, colW - kw - 12.0f * u);
            font_->draw(qb, sx + kw + 10.0f * u, sy + (kh - dSz) * 0.5f, dSz,
                        mRgba(M_WHITE, 0.92f), desc, false, 0.0f);
        };

        float ly = L.body.y + 2.0f * u;
        float step = 24.5f * u;
        drawSec(colL, ly, "KEYBOARD RIDING, ON-FOOT & SKITCHING", M_GOLD);
        ly += 24.0f * u;
        drawBind(colL, ly, "W / S",        "Push / Brake  (Walk / Back On Foot)",     M_GOLD);  ly += step;
        drawBind(colL, ly, "A / D",        "Carve / Mid-Air Spin / On-Foot Strafe",   M_GOLD);  ly += step;
        drawBind(colL, ly, "SPACE / CTRL", "Crouch & Ollie Pop  |  Jump On Foot",     M_GOLD);  ly += step;
        drawBind(colL, ly, "F / PAD Y",    "Walk (Board in Hand) / Running Caveman",  M_GREEN); ly += step;
        drawBind(colL, ly, "SHIFT",        "Sprint On Foot / Pump / Tuck / Skitch",   M_GOLD);  ly += step;
        drawBind(colL, ly, "ALT / N",      "Nollie Stance Pop",                       M_GOLD);  ly += step;
        drawBind(colL, ly, "ARROWS / IJKL","8-Way Flips (2x=Double, Air=Late)",       M_GOLD);  ly += step;
        drawBind(colL, ly, "Q / E",        "Grabs (+ Dir: Fingerflip / Underflip)",        M_GOLD);  ly += step;
        drawBind(colL, ly, "Z / X",        "Manual / Nose Manual / Grind Lock",       M_GOLD);  ly += step;
        drawBind(colL, ly, "R  |  B  |  G","Powerslide/Revert | Darkslide | Stance",  M_GOLD);  ly += step;
        drawBind(colL, ly, "AIR + WALL",   "Wallride Along Walls (SPACE = Wallie!)",  M_GOLD);  ly += step + 8.0f * u;

        drawSec(colL, ly, "SKATE 3 RADIO & AUDIO", M_GREEN);
        ly += 24.0f * u;
        drawBind(colL, ly, "AUDIO MENU",   "Radio Stations (Punk / Lo-Fi / Surf)",    M_GREEN); ly += step;
        drawBind(colL, ly, "U",            "Quick Mute / Unmute Audio",               M_GREEN);

        float ry = L.body.y + 2.0f * u;
        drawSec(colR, ry, "MOUSE FLICK-IT & GAMEPAD", M_CYAN);
        ry += 24.0f * u;
        drawBind(colR, ry, "LMB DRAG",     "Flick-It Stick (Ollie / Flip / Scoop)",   M_CYAN); ry += step;
        drawBind(colR, ry, "RMB / P",      "Toggle Flick-It Pointer Lock",            M_CYAN); ry += step;
        drawBind(colR, ry, "L / R STICK",  "Gamepad Carve + Flick-It Tricks",         M_CYAN); ry += step + 8.0f * u;

        drawSec(colR, ry, "OBJECT DROPPER, SLOW-MO & HALL OF MEAT", M_RED);
        ry += 24.0f * u;
        drawBind(colR, ry, "J",            "Object Dropper (Wheel/[] Q/E Click X)",   M_GREEN); ry += step;
        drawBind(colR, ry, "C",            "Toggle Slow-Mo Filmer Cam (0.35X)",       M_CYAN);  ry += step;
        drawBind(colR, ry, "CTRL + B",     "Manual Hall of Meat Dive Launch",         M_RED);   ry += step;
        drawBind(colR, ry, "1 / 2 / 3 / 4","Torpedo / Cannonball / Eagle / Judo",     M_RED);   ry += step;
        drawBind(colR, ry, "WASD  |  SPC", "Mid-Air Bail Spin  |  Stand Up",          M_RED);   ry += step + 8.0f * u;

        drawSec(colR, ry, "10-DISTRICT WARPS & SECRETS", M_GOLD_HI);
        ry += 24.0f * u;
        drawBind(colR, ry, "1 - 9, 0",     "Warp All 10 Port Carverton Districts",    M_GOLD_HI); ry += step;
        drawBind(colR, ry, "M / T",        "Set / Teleport Session Marker",           M_GOLD_HI); ry += step;
        drawBind(colR, ry, "O / K / L / V","Outfit / Deck / Time / Camera",           M_GOLD_HI);

        // Matching bottom tip strip
        float stripY = L.body.y + L.body.h - 34.0f * u;
        float stripH = 32.0f * u;
        qb.rect(L.body.x, stripY, L.body.w, stripH, mRgba(M_SURFACE, 0.58f));
        qb.rect(L.body.x, stripY, 3.0f * u, stripH, mRgba(M_CYAN, 0.88f));
        const char* tip = "PRO TIP: Press [F] to walk w/ board in hand • Hold [SHIFT] Sprint + [F] for Running Caveman • Explore all 10 Districts for 12 Golden Secret Decks!";
        float iSz = fitFontSize(*font_, tip, 13.0f * u, L.body.w - 28.0f * u);
        font_->draw(qb, L.body.x + 14.0f * u, stripY + (stripH - iSz) * 0.5f, iSz,
                    mRgba(M_TEXT_SUB, 0.95f), tip, false, 0.0f);
    }

    // 6. Footer Bar
    qb.rect(P.x, L.footer.y, P.w, std::max(1.0f, 1.0f * u), Vec4(1.0f, 1.0f, 1.0f, 0.09f));
    float fSz = 12.5f * u;
    const char* navHint = (activeTab_ == TAB_FAST_TRAVEL)
        ? "ARROWS / WASD Select Mode or District  •  ENTER / CLICK Launch  •  1-9, 0 Instant Warp  •  TAB Switch Tab"
        : (activeTab_ == TAB_CONTROLS
           ? "TAB / LEFT / RIGHT Switch Tab  •  ESC Resume Session"
           : "UP / DOWN Select  •  LEFT / RIGHT or DRAG Adjust  •  TAB Switch Tab  •  Auto-Saved Immediately");
    float maxHintW = (L.resetBtn.w > 1.0f) ? (L.resetBtn.x - P.x - 36.0f * u) : (P.w - 44.0f * u);
    fSz = fitFontSize(*font_, navHint, fSz, maxHintW);
    font_->draw(qb, P.x + 22.0f * u, L.footer.y + (L.footer.h - fSz) * 0.5f, fSz,
                mRgba(M_TEXT_DIM, 0.95f), navHint, false, 0.0f);

    if (L.resetBtn.w > 1.0f) {
        drawActionBtn(L.resetBtn, "RESET DEFAULTS", M_GOLD, hoveredBtn_ == 1, false);
    }
}
