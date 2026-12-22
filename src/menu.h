// Title screen and pause menu. Ink navigation on the left, bone paper pages next to it, the
// frozen scene stays visible on the right. Mouse, keyboard and gamepad all reach everything.
#pragma once
#include <SDL.h>
#include "glcore.h"
#include "settings.h"
#include "skater_pose.h"
#include "ui_kit.h"
#include <functional>
#include <vector>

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
    enum Page { PAGE_SESSION = 0, PAGE_MAP, PAGE_RIDER, PAGE_RIDE, PAGE_CONTROLS, PAGE_CAMERA, PAGE_PICTURE, PAGE_SOUND, PAGE_TRICKS, PAGE_COUNT };

    void init(ui::Fonts* fonts) { fonts_ = fonts; }
    void openTitle();
    void open(int page = PAGE_SESSION);
    void close();
    bool isOpen() const { return open_; }
    bool isTitle() const { return open_ && title_; }
    int requestedMode() const { return requestedMode_; }
    int consumeUiSound() { int s = sound_; sound_ = -1; return s; } // -1 none, 0 tick, 1 confirm, 2 back

    MenuAction handleEvent(const SDL_Event& ev, int w, int h, GameSettings& settings, int& outWarpDistrict);
    void draw(QuadBatch& qb, const HudTelemetry& t, const GameSettings& settings, GLuint mapTex, int w, int h, float dt);

private:
    struct Rect {
        float x = 0, y = 0, w = 0, h = 0;
        bool has(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
    };
    struct Row {
        enum Kind { HEAD, SLIDER, CHOICE, BUTTON } kind = HEAD;
        const char* label = "";
        const char* hint = "";
        std::function<float()> get;             // slider value or choice index
        std::function<void(float)> set;
        float lo = 0, hi = 1, step = 0.05f;
        std::vector<const char*> options;
        const char* fmt = "%.2f";
        float shown = 1.0f;                     // factor applied before printing
        bool graphics = false;
        MenuAction action = MENU_NONE;
        int arg = 0;
    };

    void buildRows(GameSettings& s);
    void layout(int w, int h);
    Rect rowRect(int i) const;
    void sound(int s) { sound_ = std::max(sound_, s); }
    MenuAction change(Row& r, float v);
    MenuAction activate(int row, int& warp);
    void gotoPage(int p);
    void moveSelection(int dir);
    void ensureVisible();
    bool mapPick(float mx, float my, int& out) const;
    Vec2 mapPos(float x, float z) const;

    void drawTitle(QuadBatch& qb);
    void drawRows(QuadBatch& qb);
    void drawMap(QuadBatch& qb, const HudTelemetry& t, GLuint tex);
    void drawTricks(QuadBatch& qb);
    void drawSession(QuadBatch& qb, const HudTelemetry& t);
    void drawKeys(QuadBatch& qb, float y);

    ui::Fonts* fonts_ = nullptr;
    bool open_ = false, title_ = false;
    int page_ = PAGE_SESSION;
    int sel_ = 0;
    int hoverNav_ = -1;
    int drag_ = -1;
    int mapSel_ = 0;
    int requestedMode_ = -1;
    int sound_ = -1;
    float scroll_ = 0.0f, scrollShown_ = 0.0f;
    float time_ = 0.0f, pageAge_ = 0.0f;
    float mx_ = -1, my_ = -1;

    std::vector<Row> rows_;
    float u_ = 1.0f, w_ = 1280.0f, h_ = 720.0f;
    Rect nav_, page_r_, body_, map_;
};
