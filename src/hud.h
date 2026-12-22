// In-game overlay. The picture belongs to the skating: by default only the running line is
// shown, everything else appears when it has something to say and leaves again.
#pragma once
#include "glcore.h"
#include "font.h"
#include "settings.h"
#include "skater_pose.h"
#include "ui_kit.h"

class PauseMenu;
class Replay;
struct World;

class Hud {
public:
    void init(const char* textFont, const char* displayFont);
    void destroy();
    // Renders the city map once from the real surface data (used by the menu and the mini map)
    void buildMap(const World& world);

    ui::Fonts* fonts() { return &fonts_; }
    GLuint mapTexture() const { return mapTex_.id; }

    void draw(const HudTelemetry& t, const GameSettings& settings, PauseMenu* menu, int w, int h, float dt);
    void drawReplay(const Replay& r, int w, int h, float dt);

private:
    void drawLine(const HudTelemetry& t, const GameSettings& s);
    void drawFlickPad(const HudTelemetry& t, const GameSettings& s);
    void drawPlace(const HudTelemetry& t);
    void drawMode(const HudTelemetry& t);
    void drawNotices(const HudTelemetry& t);
    void drawPrompts(const HudTelemetry& t);
    void drawLessons(const HudTelemetry& t, const GameSettings& s);
    void drawSlam(const HudTelemetry& t);
    void drawMiniMap(const HudTelemetry& t);
    void drawFullExtras(const HudTelemetry& t, const GameSettings& s);
    void drawBalance(const HudTelemetry& t);

    QuadBatch qb_;
    ui::Fonts fonts_;
    Texture mapTex_;
    bool ready_ = false;

    float w_ = 1280.0f, h_ = 720.0f, u_ = 1.0f, m_ = 28.0f;
    float time_ = 0.0f, dt_ = 0.0f;
    float shownScore_ = 0.0f;
    float lineAlpha_ = 0.0f;
    float mapYaw_ = 0.0f, mapSpan_ = 120.0f;
    bool mapInit_ = false;
    float trickAge_ = 10.0f;
    char trick_[96] = {};
    float padAlpha_ = 0.0f;
    float slamAge_ = 0.0f;
    float multPulse_ = 0.0f;
    int lastMult_ = 1;

    // First steps: one lesson at a time, ticked off by doing it
    int lesson_ = 0;
    unsigned lessonMask_ = 0;
    float lessonDone_ = -1.0f;
    float lessonAge_ = 0.0f;
};
