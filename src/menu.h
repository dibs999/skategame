// Interactive EA Skate 3 Pause & Settings Menu (Play & Fast Travel, Graphics, Audio, Gameplay, Skatepedia).
// Supports simultaneous Mouse (hover, click, drag sliders) and Keyboard (Arrows/WASD/Tab/Enter/Esc).
#pragma once

#include <SDL.h>
#include "glcore.h"
#include "font.h"
#include "settings.h"
#include "skater_pose.h"

enum MenuAction {
    MENU_NONE = 0,
    MENU_RESUME,
    MENU_WARP_DISTRICT,
    MENU_SETTINGS_CHANGED,
    MENU_GRAPHICS_CHANGED,
    MENU_START_MODE,
    MENU_TOGGLE_DROPPER,
    MENU_QUIT
};

class PauseMenu {
public:
    static constexpr int TAB_FAST_TRAVEL = 0;
    static constexpr int TAB_GRAPHICS    = 1;
    static constexpr int TAB_AUDIO       = 2;
    static constexpr int TAB_GAMEPLAY    = 3;
    static constexpr int TAB_CONTROLS    = 4;
    static constexpr int TAB_COUNT       = 5;

    void init(FontAtlas* font);
    void open(int tab = 0);
    void close();
    bool isOpen() const { return open_; }
    int activeTab() const { return activeTab_; }
    int requestedMode() const { return requestedMode_; }

    // Optional UI audio feedback cue (-1 = none, 0 = tick, 1 = confirm, 2 = back)
    int consumeUiSound();

    // Shared top-right HUD [ESC] MENU button hit rect (matches Hud::draw)
    static void menuTriggerRect(int w, int h, float& outX, float& outY, float& outW, float& outH);

    MenuAction handleEvent(const SDL_Event& ev, int w, int h,
                           GameSettings& settings, int& outWarpDistrict);

    void draw(QuadBatch& qb, const HudTelemetry& t,
              const GameSettings& settings, int w, int h);

private:
    static constexpr int MAX_ROWS = 20;

    struct Rect {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        bool contains(float px, float py) const {
            return px >= x && px <= (x + w) && py >= y && py <= (y + h);
        }
    };

    enum ItemKind : uint8_t {
        ITEM_NONE = 0,
        ITEM_SLIDER,
        ITEM_SELECTOR,
        ITEM_TOGGLE
    };

    struct Layout {
        float u = 1.0f;
        Rect panel;
        Rect header;
        Rect resumeBtn;
        Rect quitBtn;
        Rect resetBtn;
        Rect tabRects[TAB_COUNT];
        Rect body;
        Rect footer;
        Rect modeBtns[4];           // Tab 1 top row: Free Skate, Own The Spot 60s, Deathrace, Object Dropper
        Rect cardRects[6];          // Tab 1 2x3 Port Carverton District Fast Travel cards
        Rect rowRects[MAX_ROWS];    // Settings rows (Graphics / Audio / Gameplay)
        Rect ctrlRects[MAX_ROWS];   // Control interactive area on right half of each row
        int  rowCount = 0;
    };

    FontAtlas* font_ = nullptr;
    bool open_ = false;
    int activeTab_ = 0;
    int selectedIdx_ = 0;
    int hoveredTab_ = -1;
    int hoveredItem_ = -1;
    int hoveredBtn_ = -1; // 0=resume, 1=reset, 2=quit
    int draggingRow_ = -1;
    int requestedMode_ = -1;
    float mouseX_ = -1000.0f;
    float mouseY_ = -1000.0f;
    int pendingSound_ = -1;

    void queueSound(int kind);
    void computeLayout(int w, int h, Layout& out) const;
    int itemCountForTab(int tab) const;
    ItemKind itemKindForRow(int tab, int row) const;
    float getSliderNorm(int tab, int row, const GameSettings& settings) const;
    MenuAction setSliderNorm(int tab, int row, float norm, GameSettings& settings);
    MenuAction stepRow(int tab, int row, int dir, GameSettings& settings);
    MenuAction resetCurrentTab(GameSettings& settings);
    void formatRowText(int tab, int row, const GameSettings& settings,
                       const char*& outLabel, char* outVal, size_t valCap,
                       bool& outAccentOn) const;
};
