// Title screen and pause menu implementation.
#include "menu.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace ui;

namespace {

const char* kNav[PauseMenu::PAGE_COUNT] = {
    "SESSION", "MAP", "RIDER", "RIDE FEEL", "CONTROLS", "CAMERA + HUD", "PICTURE", "SOUND", "TRICK BOOK"};

struct Place { float x, z; const char* name; const char* what; };
// Same order as the world's warp points (keys 1-9, 0)
const Place kPlaces[10] = {
    {-58, 24, "DOWNTOWN", "Civic plaza, twelve stairs, ledges everywhere"},
    {64, -132, "UNIVERSITY", "Brick banks and a long concrete ditch"},
    {22.7f, -26, "KETTLE BOWLS", "Two linked bowls and a quarterpipe deck"},
    {55, 46, "QUARRY YARD", "The giant ramp. Bring speed"},
    {-8, 104, "WATERFRONT", "Boardwalk, pier and a street lot"},
    {-162, -118, "OBSERVATORY HILL", "Long downhill switchbacks"},
    {-290, -286, "THE DAM", "A 38 metre spillway drop"},
    {206, 88, "HARBOR", "Dry dock, containers and cranes"},
    {358, -290, "SUBURBS", "Four empty backyard pools"},
    {-192, 99, "PELICAN ISLAND", "Bridge, fort and lighthouse"}};

const Gesture kGestures[] = {
    {"OLLIE", "back, forward", 3, {{0, 0}, {0, -1}, {0, .95f}}},
    {"NOLLIE", "forward, back", 3, {{0, 0}, {0, 1}, {0, -.95f}}},
    {"KICKFLIP", "flick to the left", 3, {{0, 0}, {0, -1}, {-.72f, .68f}}},
    {"HEELFLIP", "flick to the right", 3, {{0, 0}, {0, -1}, {.72f, .68f}}},
    {"BS SHUVIT", "from the right, straight", 4, {{0, 0}, {0, -1}, {.55f, -.83f}, {.55f, .75f}}},
    {"FS SHUVIT", "from the left, straight", 4, {{0, 0}, {0, -1}, {-.55f, -.83f}, {-.55f, .75f}}},
    {"VARIAL KICKFLIP", "from the right, across", 4, {{0, 0}, {0, -1}, {.55f, -.83f}, {-.6f, .72f}}},
    {"VARIAL HEELFLIP", "from the left, across", 4, {{0, 0}, {0, -1}, {-.55f, -.83f}, {.6f, .72f}}},
    {"360 FLIP", "wide right, across", 5, {{0, 0}, {0, -1}, {.62f, -.78f}, {.95f, -.3f}, {-.7f, .66f}}},
    {"LASER FLIP", "wide left, across", 5, {{0, 0}, {0, -1}, {-.62f, -.78f}, {-.95f, -.3f}, {.7f, .66f}}},
    {"HARDFLIP", "left, then further left", 4, {{0, 0}, {0, -1}, {-.5f, -.86f}, {-.95f, .35f}}},
    {"INWARD HEELFLIP", "right, then further right", 4, {{0, 0}, {0, -1}, {.5f, -.86f}, {.95f, .35f}}},
    {"IMPOSSIBLE", "half a circle", 9, {{0, 0}, {0, -1}, {.5f, -.87f}, {.87f, -.5f}, {1, 0}, {.87f, .5f}, {.5f, .87f}, {.1f, 1}}},
    {"MANUAL", "half way back, hold", 2, {{0, 0}, {0, -.45f}}},
    {"NOSE MANUAL", "half way forward, hold", 2, {{0, 0}, {0, .45f}}},
    {"LATE FLIP", "in the air, sideways", 2, {{0, 0}, {-.95f, 0}}},
};
constexpr int kGestureCount = (int)(sizeof(kGestures) / sizeof(kGestures[0]));

struct Key { const char* key; const char* what; };
const Key kKeys[] = {
    {"MOUSE", "Board: pull back, flick"},   {"W", "Push"},
    {"LEFT / RIGHT BUTTON", "Grab in the air"}, {"S", "Foot brake"},
    {"RIGHT BUTTON", "Look around on the ground"}, {"A  D", "Carve, spin in the air"},
    {"SHIFT", "Pump, tuck, sprint, hold on to cars"}, {"S + A / D", "Powerslide"},
    {"SPACE", "Simple ollie"},              {"R", "Revert, body varial"},
    {"F", "On and off the board"},          {"M  /  T", "Set marker  /  go back to it"},
    {"J", "Build a spot"},                  {"C", "Slow motion"},
    {"ENTER", "Replay of the last seconds"},  {"V", "Change camera"},                 {"BACKSPACE", "Throw yourself off"},
    {"B", "Darkcatch"},                     {"ARROWS", "Flip tricks, no mouse"},
};

} // namespace

// ---------------------------------------------------------------- state

void PauseMenu::openTitle() {
    open(PAGE_SESSION);
    title_ = true;
    sound_ = -1;
}

void PauseMenu::open(int page) {
    open_ = true;
    title_ = false;
    requestedMode_ = -1;
    drag_ = -1;
    sound_ = -1;
    gotoPage(clampf((float)page, 0.0f, PAGE_COUNT - 1.0f));
}

void PauseMenu::close() {
    open_ = title_ = false;
    drag_ = -1;
}

void PauseMenu::gotoPage(int p) {
    page_ = (p % PAGE_COUNT + PAGE_COUNT) % PAGE_COUNT;
    sel_ = 0;
    scroll_ = scrollShown_ = 0.0f;
    pageAge_ = 0.0f;
    drag_ = -1;
    rows_.clear();
}

void PauseMenu::buildRows(GameSettings& s) {
    rows_.clear();
    GameplaySettings* g = &s.gameplay;
    GraphicsSettings* v = &s.graphics;
    AudioSettings* a = &s.audio;
    bool gfx = false;

    auto head = [&](const char* label) { Row r; r.label = label; rows_.push_back(r); };
    auto slider = [&](const char* label, float* p, float lo, float hi, float step, const char* fmt, float shown, const char* hint) {
        Row r; r.kind = Row::SLIDER; r.label = label; r.hint = hint; r.lo = lo; r.hi = hi; r.step = step; r.fmt = fmt; r.shown = shown; r.graphics = gfx;
        r.get = [p] { return *p; }; r.set = [p](float x) { *p = x; };
        rows_.push_back(r);
    };
    auto choice = [&](const char* label, std::vector<const char*> o, std::function<float()> get, std::function<void(float)> set, const char* hint) {
        Row r; r.kind = Row::CHOICE; r.label = label; r.hint = hint; r.options = std::move(o); r.lo = 0; r.hi = (float)r.options.size() - 1; r.step = 1;
        r.get = std::move(get); r.set = std::move(set); r.graphics = gfx;
        rows_.push_back(r);
    };
    auto pick = [&](const char* label, int* p, std::vector<const char*> o, const char* hint) {
        choice(label, std::move(o), [p] { return (float)*p; }, [p](float x) { *p = (int)(x + 0.5f); }, hint);
    };
    auto toggle = [&](const char* label, bool* p, const char* hint) {
        choice(label, {"OFF", "ON"}, [p] { return *p ? 1.0f : 0.0f; }, [p](float x) { *p = x > 0.5f; }, hint);
    };
    auto button = [&](const char* label, MenuAction act, int arg, const char* hint) {
        Row r; r.kind = Row::BUTTON; r.label = label; r.hint = hint; r.action = act; r.arg = arg;
        rows_.push_back(r);
    };

    switch (page_) {
    case PAGE_SESSION:
        button("BACK TO THE SESSION", MENU_RESUME, 0, "Keep skating where you stopped.");
        button("FREE SKATE", MENU_START_MODE, 0, "No clock, no rules.");
        button("CLAIM THE SPOT", MENU_START_MODE, 1, "Sixty seconds. Beat the target score of the spot you are at.");
        button("HILL BOMB", MENU_START_MODE, 2, "Ten gates from the observatory to the bottom, against the clock.");
        button("SLAM CLINIC", MENU_START_MODE, 3, "Fall as badly as you can. Backspace throws you off the board.");
        button("BUILD A SPOT", MENU_TOGGLE_DROPPER, 0, "Place kickers, quarters, rails, ledges and funboxes anywhere.");
        button("QUIT GAME", MENU_QUIT, 0, "Settings are saved automatically.");
        break;
    case PAGE_RIDER:
        pick("STANCE", &g->defaultStance, {"REGULAR", "GOOFY"}, "Which foot is in front.");
        pick("OUTFIT", &g->outfitIdx, {"DOCK JACKET", "NIGHT SHIFT", "RAIN GEAR", "WORKSHOP"}, "Also on key O.");
        pick("DECK", &g->deckIdx, {"KERB", "PYLON", "TIDE", "ESTATE"}, "Also on key K.");
        break;
    case PAGE_RIDE:
        pick("DIFFICULTY", &g->difficulty, {"EASY", "NORMAL", "HARDCORE"}, "Easy pops higher and forgives a lot. Hardcore is heavy, low and strict.");
        pick("CATCH", &g->catchMode, {"AUTOMATIC", "MANUAL"}, "Manual: pull back in the air to catch the board, or it keeps spinning.");
        pick("BALANCE", &g->balanceMode, {"OFF", "LIGHT", "FULL"}, "Full: grinds and manuals have to be held in balance.");
        head("FINE TUNING");
        slider("POP HEIGHT", &g->popScale, 0.6f, 1.6f, 0.05f, "%.0f %%", 100, "On top of the difficulty.");
        slider("GRAVITY", &g->gravityScale, 0.6f, 1.4f, 0.05f, "%.0f %%", 100, "Lower floats, higher slams.");
        slider("SPIN SPEED", &g->spinScale, 0.6f, 1.5f, 0.05f, "%.0f %%", 100, "How fast the body turns in the air.");
        slider("FLIP SPEED", &g->flipScale, 0.6f, 1.5f, 0.05f, "%.0f %%", 100, "How fast the board turns. A hard flick adds to it.");
        slider("PUSH POWER", &g->pushScale, 0.6f, 1.5f, 0.05f, "%.0f %%", 100, "Strength of a push and top pushing speed.");
        slider("TRUCKS", &g->truckTightness, 0.0f, 1.0f, 0.05f, "%.0f %% TIGHT", 100, "Loose turns sharper but wobbles at speed.");
        slider("GRIND MAGNET", &g->grindMagnet, 0.0f, 1.6f, 0.05f, "%.0f %%", 100, "How far edges reach for you. Zero switches grinds off.");
        break;
    case PAGE_CONTROLS:
        slider("FLICK SENSITIVITY", &g->mouseSensitivity, 0.3f, 3.0f, 0.05f, "%.2f", 1, "Higher needs less hand movement for a trick.");
        slider("LOOK SENSITIVITY", &g->lookSensitivity, 0.3f, 3.0f, 0.05f, "%.2f", 1, "Camera with the right mouse button and on foot.");
        toggle("MOUSE STEERS THE BOARD", &g->mouseCapture, "Off: flicks only while the left button is held.");
        toggle("MIRROR FLICKS IN SWITCH", &g->mirrorFlicks, "Kickflip always goes over the toes of the front foot.");
        toggle("INVERT LOOK", &g->invertOrbitY, "Up is down.");
        slider("GAMEPAD DEADZONE", &g->gamepadDeadzone, 0.05f, 0.35f, 0.01f, "%.0f %%", 100, "Raise it if the stick drifts.");
        break;
    case PAGE_CAMERA:
        pick("CAMERA", &g->defaultCamera, {"FILMER", "HIGH", "FREE"}, "Also on key V.");
        slider("DISTANCE", &g->cameraDistance, 0.7f, 1.6f, 0.05f, "%.0f %%", 100, "How far the filmer hangs back.");
        slider("HEIGHT", &g->cameraHeight, -0.3f, 1.2f, 0.05f, "%+.2f m", 1, "Lower looks faster.");
        pick("SIDE", &g->cameraSide, {"CENTRED", "LEFT", "RIGHT"}, "The filmer rides slightly beside your line.");
        slider("FIELD OF VIEW", &g->fovOffsetDeg, -10.0f, 15.0f, 1.0f, "%+.0f deg", 1, "Wider shows more and feels faster.");
        slider("HANDHELD SHAKE", &g->cameraShakeScale, 0.0f, 1.5f, 0.05f, "%.0f %%", 100, "Landings, bumps and the filmer's hand.");
        head("ON SCREEN");
        pick("HUD", &g->hudMode, {"OFF", "MINIMAL", "FULL"}, "Full adds speed and stance.");
        toggle("FLICK PAD", &g->showFlickAnalyzer, "Shows what your hand is doing.");
        toggle("TRICK LIST", &g->showTrickFeed, "Earlier tricks of the running line.");
        toggle("MINI MAP", &g->showMinimap, "Turns with you and zooms out with speed.");
        toggle("FIRST STEPS", &g->showWhisperHints, "Short lessons at the start of a session.");
        pick("SPEED IN", &g->speedUnit, {"KM/H", "MPH"}, "");
        toggle("TRAFFIC", &g->trafficEnabled, "Cars on the roads. You can hold on to them.");
        toggle("PEOPLE", &g->aiSkatersEnabled, "Passers-by and other skaters.");
        break;
    case PAGE_PICTURE: {
        gfx = true;
        choice("QUALITY", {"LOW", "MEDIUM", "HIGH", "ULTRA", "CUSTOM"}, [v] { return (float)v->preset; },
               [&s](float x) { s.applyPreset((QualityPreset)(int)(x + 0.5f)); }, "Sets everything below except the look.");
        head("LOOK");
        pick("TIME OF DAY", &g->timeOfDay, {"MIDDAY", "LATE AFTERNOON", "DUSK"}, "Also on key L.");
        pick("FILM", &v->filmLook, {"CLEAN", "35MM", "TAPE", "MONO"}, "35mm: soft print. Tape: camcorder. Mono: pushed black and white.");
        slider("GRAIN", &v->filmGrain, 0.0f, 1.0f, 0.05f, "%.0f %%", 100, "Not used by the clean look.");
        head("DETAIL");
        auto custom = [&](std::function<void(float)> f) { return [v, f](float x) { f(x); v->preset = PRESET_CUSTOM; }; };
        slider("RESOLUTION", &v->renderScale, 0.5f, 1.0f, 0.05f, "%.0f %%", 100, "The interface always stays sharp.");
        choice("SHADOWS", {"OFF", "LOW", "MEDIUM", "HIGH", "ULTRA"}, [v] { return (float)v->shadowQuality; }, custom([v](float x) { v->shadowQuality = (ShadowQuality)(int)(x + .5f); }), "The most expensive setting.");
        choice("WATER", {"LOW", "MEDIUM", "HIGH"}, [v] { return (float)v->waterQuality; }, custom([v](float x) { v->waterQuality = (WaterQuality)(int)(x + .5f); }), "");
        choice("CLOUDS", {"OFF", "SIMPLE", "LAYERED"}, [v] { return (float)v->cloudQuality; }, custom([v](float x) { v->cloudQuality = (CloudQuality)(int)(x + .5f); }), "");
        slider("VIEW DISTANCE", &v->drawDistance, 120.0f, 550.0f, 10.0f, "%.0f m", 1, "");
        slider("PARTICLES", &v->particleDensity, 0.0f, 1.0f, 0.05f, "%.0f %%", 100, "Dust, sparks and smoke.");
        toggle("CONTACT SHADING", &v->ssaoEnabled, "Darkens corners and gaps.");
        toggle("BLOOM", &v->bloomEnabled, "");
        toggle("SPEED BLUR", &v->motionBlur, "");
        toggle("SMOOTH EDGES", &v->fxaaEnabled, "");
        toggle("LENS CURVE", &v->fisheyeCA, "Slight fisheye that grows with speed.");
        toggle("SURFACE RELIEF", &v->normalMaps, "");
        toggle("SKID MARKS", &v->decalsEnabled, "");
#ifndef __EMSCRIPTEN__
        toggle("VSYNC", &v->vsync, "");
#else
        slider("SCREEN DENSITY", &v->maxDpr, 1.0f, 2.0f, 0.25f, "%.2f", 1, "");
#endif
        toggle("SHOW FPS", &v->showFps, "Part of the full HUD.");
        break;
    }
    case PAGE_SOUND:
        toggle("MUTE", &a->muted, "Also on key U.");
        pick("RADIO", &a->radioStation, {"OFF", "GARAGE", "TAPE DECK", "SHORELINE"}, "Also on key N.");
        slider("MUSIC", &a->musicVolume, 0, 1, 0.05f, "%.0f %%", 100, "");
        slider("EVERYTHING", &a->masterVolume, 0, 1, 0.05f, "%.0f %%", 100, "");
        slider("BOARD", &a->sfxVolume, 0, 1, 0.05f, "%.0f %%", 100, "Pop, catch, land, grind.");
        slider("WHEELS", &a->rollVolume, 0, 1, 0.05f, "%.0f %%", 100, "Rolling, sliding, wind.");
        slider("CITY", &a->ambientVolume, 0, 1, 0.05f, "%.0f %%", 100, "");
        break;
    default: break;
    }
}

// ---------------------------------------------------------------- layout

void PauseMenu::layout(int w, int h) {
    w_ = (float)w; h_ = (float)h; u_ = scaleFor(w, h);
    nav_ = {0, 0, std::min(286.0f * u_, w_ * 0.30f), h_};
    page_r_ = {nav_.w, 0, std::min(w_ - nav_.w, (page_ == PAGE_MAP || page_ == PAGE_TRICKS) ? w_ : 690.0f * u_), h_};
    body_ = {page_r_.x + 40.0f * u_, 112.0f * u_, page_r_.w - 80.0f * u_, h_ - 112.0f * u_ - 62.0f * u_};
    // Map keeps the 800:640 shape of the world
    float mw = body_.w, mh = mw * 0.8f;
    if (mh > body_.h) { mh = body_.h; mw = mh * 1.25f; }
    map_ = {body_.x, body_.y, mw, mh};
}

PauseMenu::Rect PauseMenu::rowRect(int i) const {
    float y = body_.y - scrollShown_;
    for (int k = 0; k < (int)rows_.size(); k++) {
        const float h = (rows_[k].kind == Row::HEAD ? 50.0f : (page_ == PAGE_SESSION ? 52.0f : 40.0f)) * u_;
        if (k == i) return {body_.x, y, body_.w, h};
        y += h;
    }
    return {body_.x, y, body_.w, 0};
}

Vec2 PauseMenu::mapPos(float x, float z) const {
    return {map_.x + (x + 400.0f) / 800.0f * map_.w, map_.y + (z + 320.0f) / 640.0f * map_.h};
}

bool PauseMenu::mapPick(float mx, float my, int& out) const {
    float best = 46.0f * u_;
    out = -1;
    for (int i = 0; i < 10; i++) {
        const float d = (mapPos(kPlaces[i].x, kPlaces[i].z) - Vec2{mx, my}).len();
        if (d < best) { best = d; out = i; }
    }
    return out >= 0;
}

void PauseMenu::ensureVisible() {
    const Rect r = rowRect(sel_);
    const float y = r.y + scrollShown_ - scroll_;
    if (y < body_.y) scroll_ -= body_.y - y;
    if (y + r.h > body_.y + body_.h) scroll_ += y + r.h - body_.y - body_.h;
}

void PauseMenu::moveSelection(int dir) {
    if (rows_.empty()) return;
    int n = (int)rows_.size(), i = sel_;
    for (int k = 0; k < n; k++) {
        i = (i + dir + n) % n;
        if (rows_[i].kind != Row::HEAD) break;
    }
    sel_ = i;
    ensureVisible();
    sound(0);
}

MenuAction PauseMenu::change(Row& r, float v) {
    v = clampf(std::round((v - r.lo) / r.step) * r.step + r.lo, r.lo, r.hi);
    if (std::fabs(v - r.get()) < r.step * 0.25f) return MENU_NONE;
    r.set(v);
    sound(0);
    return r.graphics ? MENU_GRAPHICS_CHANGED : MENU_SETTINGS_CHANGED;
}

MenuAction PauseMenu::activate(int row, int&) {
    if (row < 0 || row >= (int)rows_.size()) return MENU_NONE;
    Row& r = rows_[row];
    if (r.kind == Row::BUTTON) {
        requestedMode_ = r.arg;
        sound(r.action == MENU_RESUME ? 2 : 1);
        return r.action;
    }
    if (r.kind == Row::CHOICE) { // Enter steps through
        const float next = r.get() + 1.0f;
        return change(r, next > r.hi + 0.5f ? 0.0f : next);
    }
    return MENU_NONE;
}

// ---------------------------------------------------------------- input

MenuAction PauseMenu::handleEvent(const SDL_Event& ev, int w, int h, GameSettings& settings, int& warp) {
    if (!open_) return MENU_NONE;
    layout(w, h);
    if (title_) {
        const bool go = ev.type == SDL_MOUSEBUTTONDOWN || ev.type == SDL_KEYDOWN || ev.type == SDL_CONTROLLERBUTTONDOWN;
        if (go) { sound(1); return MENU_RESUME; }
        return MENU_NONE;
    }
    buildRows(settings);

    // One vocabulary for keyboard and pad
    enum { NOTHING, UP, DOWN, LEFT, RIGHT, OK, BACK, PREV, NEXT } cmd = NOTHING;
    if (ev.type == SDL_KEYDOWN) {
        switch (ev.key.keysym.sym) {
        case SDLK_UP: case SDLK_w: cmd = UP; break;
        case SDLK_DOWN: case SDLK_s: cmd = DOWN; break;
        case SDLK_LEFT: case SDLK_a: cmd = LEFT; break;
        case SDLK_RIGHT: case SDLK_d: cmd = RIGHT; break;
        case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: if (!ev.key.repeat) cmd = OK; break;
        case SDLK_ESCAPE: case SDLK_p: if (!ev.key.repeat) cmd = BACK; break;
        case SDLK_TAB: cmd = (ev.key.keysym.mod & KMOD_SHIFT) ? PREV : NEXT; break;
        case SDLK_q: case SDLK_PAGEUP: cmd = PREV; break;
        case SDLK_e: case SDLK_PAGEDOWN: cmd = NEXT; break;
        default: break;
        }
    } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
        switch (ev.cbutton.button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: cmd = UP; break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: cmd = DOWN; break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: cmd = LEFT; break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: cmd = RIGHT; break;
        case SDL_CONTROLLER_BUTTON_A: cmd = OK; break;
        case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_START: cmd = BACK; break;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: cmd = PREV; break;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: cmd = NEXT; break;
        default: break;
        }
    }

    switch (cmd) {
    case BACK: sound(2); return MENU_RESUME;
    case PREV: gotoPage(page_ - 1); sound(0); return MENU_NONE;
    case NEXT: gotoPage(page_ + 1); sound(0); return MENU_NONE;
    case UP: case DOWN: case LEFT: case RIGHT:
        if (page_ == PAGE_MAP) {
            // Jump to the nearest place in that direction
            const Vec2 dir = cmd == UP ? Vec2{0, -1} : cmd == DOWN ? Vec2{0, 1} : cmd == LEFT ? Vec2{-1, 0} : Vec2{1, 0};
            const Vec2 from{kPlaces[mapSel_].x, kPlaces[mapSel_].z};
            float best = 1e9f; int bi = mapSel_;
            for (int i = 0; i < 10; i++) {
                const Vec2 d = Vec2{kPlaces[i].x, kPlaces[i].z} - from;
                const float along = d.dot(dir);
                if (i == mapSel_ || along < d.len() * 0.35f) continue;
                const float score = d.len() * 2.0f - along;
                if (score < best) { best = score; bi = i; }
            }
            if (bi != mapSel_) { mapSel_ = bi; sound(0); }
            return MENU_NONE;
        }
        if (cmd == UP || cmd == DOWN) { moveSelection(cmd == UP ? -1 : 1); return MENU_NONE; }
        if (sel_ < (int)rows_.size() && (rows_[sel_].kind == Row::SLIDER || rows_[sel_].kind == Row::CHOICE)) {
            Row& r = rows_[sel_];
            return change(r, r.get() + (cmd == RIGHT ? r.step : -r.step));
        }
        return MENU_NONE;
    case OK:
        if (page_ == PAGE_MAP) { warp = mapSel_; sound(1); return MENU_WARP_DISTRICT; }
        return activate(sel_, warp);
    default: break;
    }

    auto dragTo = [&](float x) {
        Row& r = rows_[drag_];
        const Rect b = rowRect(drag_);
        const float x0 = b.x + b.w * 0.50f, x1 = b.x + b.w - 96.0f * u_;
        return change(r, r.lo + (r.hi - r.lo) * clampf((x - x0) / (x1 - x0), 0.0f, 1.0f));
    };
    auto rowAt = [&](float x, float y) {
        if (y < body_.y || y > body_.y + body_.h) return -1;
        for (int i = 0; i < (int)rows_.size(); i++)
            if (rows_[i].kind != Row::HEAD && rowRect(i).has(x, y)) return i;
        return -1;
    };
    auto navAt = [&](float x, float y) {
        if (x > nav_.w) return -1;
        const int i = (int)std::floor((y - 128.0f * u_) / (44.0f * u_));
        return (y >= 128.0f * u_ && i >= 0 && i < PAGE_COUNT) ? i : -1;
    };

    if (ev.type == SDL_MOUSEMOTION) {
        mx_ = (float)ev.motion.x; my_ = (float)ev.motion.y;
        if (drag_ >= 0 && drag_ < (int)rows_.size()) return dragTo(mx_);
        hoverNav_ = navAt(mx_, my_);
        const int r = rowAt(mx_, my_);
        if (r >= 0 && r != sel_) { sel_ = r; sound(0); }
        int p;
        if (page_ == PAGE_MAP && map_.has(mx_, my_) && mapPick(mx_, my_, p) && p != mapSel_) { mapSel_ = p; sound(0); }
    } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
        mx_ = (float)ev.button.x; my_ = (float)ev.button.y;
        const int n = navAt(mx_, my_);
        if (n >= 0) { gotoPage(n); sound(1); return MENU_NONE; }
        int p;
        if (page_ == PAGE_MAP && map_.has(mx_, my_) && mapPick(mx_, my_, p)) { mapSel_ = warp = p; sound(1); return MENU_WARP_DISTRICT; }
        const int r = rowAt(mx_, my_);
        if (r >= 0) {
            sel_ = r;
            Row& row = rows_[r];
            const Rect b = rowRect(r);
            if (row.kind == Row::SLIDER) {
                if (mx_ > b.x + b.w * 0.46f) { drag_ = r; return dragTo(mx_); }
            } else if (row.kind == Row::CHOICE && mx_ > b.x + b.w * 0.46f) {
                // Left half of the value steps back, right half forward
                const bool fwd = mx_ > b.x + b.w * 0.75f || row.options.size() == 2;
                float v = row.get() + (fwd ? 1.0f : -1.0f);
                if (v > row.hi + 0.5f) v = 0.0f;
                if (v < -0.5f) v = row.hi;
                return change(row, v);
            } else {
                return activate(r, warp);
            }
        } else if (mx_ > page_r_.x + page_r_.w) {
            sound(2);
            return MENU_RESUME; // click into the scene goes back to it
        }
    } else if (ev.type == SDL_MOUSEBUTTONUP) {
        drag_ = -1;
    } else if (ev.type == SDL_MOUSEWHEEL && !rows_.empty()) {
        const Rect last = rowRect((int)rows_.size() - 1);
        const float content = last.y + last.h + scrollShown_ - body_.y;
        scroll_ = clampf(scroll_ - ev.wheel.y * 60.0f * u_, 0.0f, std::max(0.0f, content - body_.h));
    }
    return MENU_NONE;
}

// ---------------------------------------------------------------- drawing

void PauseMenu::draw(QuadBatch& qb, const HudTelemetry& t, const GameSettings& settings, GLuint mapTex, int w, int h, float dt) {
    if (!open_ || !fonts_) return;
    layout(w, h);
    time_ += dt;
    pageAge_ += dt;
    if (title_) { drawTitle(qb); return; }

    buildRows(const_cast<GameSettings&>(settings)); // rows only read here
    if (sel_ >= (int)rows_.size()) sel_ = 0;
    if (!rows_.empty() && rows_[sel_].kind == Row::HEAD) sel_ = std::min(sel_ + 1, (int)rows_.size() - 1);
    scrollShown_ = dampf(scrollShown_, scroll_, 18.0f, dt);

    qb.rect(0, 0, w_, h_, col(INK, 0.34f));
    // Paper
    qb.rect(page_r_.x, 0, page_r_.w, h_, col(BONE, 0.985f));
    if (page_r_.x + page_r_.w < w_ - 1.0f)
        qb.rect(page_r_.x + page_r_.w, 0, 5.0f * u_, h_, col(INK, 0.30f));

    switch (page_) {
    case PAGE_MAP: drawMap(qb, t, mapTex); break;
    case PAGE_TRICKS: drawTricks(qb); break;
    default: drawRows(qb); break;
    }
    // Page head on top, so scrolled rows disappear underneath it
    qb.rect(page_r_.x, 0, page_r_.w, body_.y - 4.0f * u_, col(BONE));
    fonts_->display.draw(qb, body_.x, 34.0f * u_, 62.0f * u_, col(INK), kNav[page_], false);
    qb.rect(page_r_.x, body_.y + body_.h + 2.0f * u_, page_r_.w, h_, col(BONE));
    if (page_ == PAGE_SESSION) drawSession(qb, t);
    if (page_ == PAGE_CONTROLS && !rows_.empty()) {
        const Rect r = rowRect((int)rows_.size() - 1);
        drawKeys(qb, r.y + r.h + 18.0f * u_);
    }
    const char* hint = page_ == PAGE_MAP ? kPlaces[mapSel_].what
                     : page_ == PAGE_TRICKS ? "Mirrored when you ride switch or goofy."
                     : (sel_ < (int)rows_.size() ? rows_[sel_].hint : "");
    fonts_->text.draw(qb, body_.x, h_ - 42.0f * u_, 17.0f * u_, col(STONE), hint, false);

    // Navigation
    qb.rect(0, 0, nav_.w, h_, col(INK, 0.97f));
    const float mark = fit(fonts_->display, "KANTSTEIN", 52.0f * u_, nav_.w - 60.0f * u_);
    fonts_->display.draw(qb, 30.0f * u_, 32.0f * u_, mark, col(BONE), "KANTSTEIN", false);
    curbStripes(qb, 30.0f * u_, 34.0f * u_ + mark, fonts_->display.measure("KANTSTEIN", mark), 7.0f * u_, 18.0f * u_, col(CURB), col(INK_2));
    for (int i = 0; i < PAGE_COUNT; i++) {
        const float y = 128.0f * u_ + i * 44.0f * u_;
        const bool on = i == page_, hov = i == hoverNav_;
        if (on) qb.rect(0, y, nav_.w, 44.0f * u_, col(CURB));
        else if (hov) qb.rect(0, y, nav_.w, 44.0f * u_, col(INK_2));
        fonts_->display.draw(qb, 30.0f * u_, y + 8.0f * u_, 29.0f * u_, col(on ? INK : BONE, on || hov ? 1.0f : 0.78f), kNav[i], false);
    }
    fonts_->text.draw(qb, 30.0f * u_, h_ - 62.0f * u_, 14.0f * u_, col(BONE, 0.55f), "TAB   next page", false);
    fonts_->text.draw(qb, 30.0f * u_, h_ - 41.0f * u_, 14.0f * u_, col(BONE, 0.55f), "ESC   back to the session", false);
}

void PauseMenu::drawTitle(QuadBatch& qb) {
    const float in = 1.0f - std::exp(-pageAge_ * 3.5f);
    qb.rectGrad(0, h_ * 0.35f, w_, h_ * 0.65f, col(INK, 0.0f), col(INK, 0.80f));
    const float size = fit(fonts_->display, "KANTSTEIN", 210.0f * u_, w_ * 0.72f);
    const float x = 64.0f * u_ - (1.0f - in) * 40.0f * u_, y = h_ - size - 118.0f * u_;
    fonts_->display.draw(qb, x, y, size, col(BONE, in), "KANTSTEIN", false);
    const float tw = fonts_->display.measure("KANTSTEIN", size);
    curbStripes(qb, x, y + size + 2.0f * u_, tw * in, 16.0f * u_, 44.0f * u_, col(CURB, in), col(INK, in));
    fonts_->text.draw(qb, x, y + size + 34.0f * u_, 21.0f * u_, col(BONE, 0.9f * in), "A SKATE SESSION IN VARNHAVEN", false);
    const float pulse = 0.65f + 0.35f * std::sin(time_ * 3.0f);
    fonts_->text.drawAligned(qb, w_ - 64.0f * u_, y + size + 34.0f * u_, 21.0f * u_, col(CURB, pulse * in), "CLICK OR PRESS ANY KEY", 2, false);
}

void PauseMenu::drawRows(QuadBatch& qb) {
    const bool big = page_ == PAGE_SESSION;
    for (int i = 0; i < (int)rows_.size(); i++) {
        const Row& r = rows_[i];
        const Rect b = rowRect(i);
        if (b.y + b.h < body_.y - 40.0f * u_ || b.y > body_.y + body_.h) continue;
        const float cy = b.y + b.h * 0.5f;
        if (r.kind == Row::HEAD) {
            fonts_->text.draw(qb, b.x, b.y + 24.0f * u_, 15.0f * u_, col(BRICK), r.label, false);
            continue;
        }
        const bool on = i == sel_;
        if (on) {
            qb.rect(b.x - 16.0f * u_, b.y, b.w + 32.0f * u_, b.h, col(INK));
            curbStripes(qb, b.x - 16.0f * u_, b.y, 7.0f * u_, b.h, 14.0f * u_, col(CURB), col(INK));
        } else {
            qb.rect(b.x, b.y + b.h - 1.0f, b.w, 1.0f, col(BONE_2));
        }
        const Vec3 fg = on ? BONE : INK;
        if (big) {
            fonts_->display.draw(qb, b.x + 4.0f * u_, cy - 17.0f * u_, 33.0f * u_, col(fg), r.label, false);
            continue;
        }
        const float sz = 18.0f * u_;
        fonts_->text.draw(qb, b.x + 4.0f * u_, cy - sz * 0.52f, sz, col(fg), r.label, false);
        const float x0 = b.x + b.w * 0.50f;
        if (r.kind == Row::SLIDER) {
            const float x1 = b.x + b.w - 96.0f * u_, n = clampf((r.get() - r.lo) / (r.hi - r.lo), 0.0f, 1.0f);
            const float bh = 8.0f * u_;
            qb.rect(x0, cy - bh * 0.5f, x1 - x0, bh, col(on ? STONE : BONE_2));
            if (on) curbStripes(qb, x0, cy - bh * 0.5f, (x1 - x0) * n, bh, 18.0f * u_, col(CURB), col(INK_2));
            else qb.rect(x0, cy - bh * 0.5f, (x1 - x0) * n, bh, col(INK));
            qb.rect(x0 + (x1 - x0) * n - 3.0f * u_, cy - 10.0f * u_, 6.0f * u_, 20.0f * u_, col(on ? CURB : INK));
            char v[32];
            std::snprintf(v, sizeof(v), r.fmt, r.get() * r.shown);
            fonts_->text.drawAligned(qb, b.x + b.w - 4.0f * u_, cy - 8.0f * u_, 16.0f * u_, col(fg), v, 2, false);
        } else if (r.kind == Row::CHOICE) {
            const int cur = (int)(r.get() + 0.5f), n = (int)r.options.size();
            const char* v = (cur >= 0 && cur < n) ? r.options[cur] : "?";
            const float mid = (x0 + b.x + b.w) * 0.5f;
            fonts_->text.drawAligned(qb, mid, cy - sz * 0.52f, sz, col(fg), v, 1, false);
            if (on) {
                const float a = 6.0f * u_, lx = x0 + 10.0f * u_, rx = b.x + b.w - 10.0f * u_;
                qb.tri({lx, cy}, {lx + a, cy - a}, {lx + a, cy + a}, col(CURB));
                qb.tri({rx, cy}, {rx - a, cy - a}, {rx - a, cy + a}, col(CURB));
            }
            // Position within the options
            const float dw = std::min(18.0f * u_, (b.w * 0.36f) / n);
            for (int k = 0; k < n; k++)
                qb.rect(mid - dw * n * 0.5f + k * dw + 1.5f * u_, b.y + b.h - 7.0f * u_, dw - 3.0f * u_, 2.5f * u_,
                        col(k == cur ? (on ? CURB : INK) : (on ? STONE : BONE_2)));
        }
    }
}

void PauseMenu::drawSession(QuadBatch& qb, const HudTelemetry& t) {
    // Session sheet at the lower end of the page
    const float y = std::max(body_.y + 7 * 52.0f * u_ + 26.0f * u_, h_ - 172.0f * u_);
    struct { const char* k; int v; int of; } cells[4] = {
        {"BEST LINE", t.bestLine, 0}, {"TOTAL", t.totalScore, 0}, {"GAPS", t.gapsFound, t.gapsTotal}, {"HIDDEN DECKS", t.secretsFound, t.secretsTotal}};
    const float cw = body_.w / 4.0f;
    for (int i = 0; i < 4; i++) {
        char n[24], b[48];
        commas(cells[i].v, n, sizeof(n));
        if (cells[i].of) std::snprintf(b, sizeof(b), "%s/%d", n, cells[i].of); else std::snprintf(b, sizeof(b), "%s", n);
        const float x = body_.x + i * cw;
        fonts_->text.draw(qb, x, y, 14.0f * u_, col(STONE), cells[i].k, false);
        fonts_->display.draw(qb, x, y + 18.0f * u_, 42.0f * u_, col(INK), b, false);
    }
}

void PauseMenu::drawMap(QuadBatch& qb, const HudTelemetry& t, GLuint tex) {
    if (tex) {
        qb.setTexture(tex, false);
        qb.texturedRect(map_.x, map_.y, map_.w, map_.h, 0, 0, 1, 1, Vec4(1, 1, 1, 1));
    }
    qb.rectOutline(map_.x, map_.y, map_.w, map_.h, 2.0f * u_, col(INK));
    const Vec2 me = mapPos(t.playerX, t.playerZ);
    const Vec2 f{std::cos(t.playerYaw), std::sin(t.playerYaw)}, r{-f.y, f.x};

    for (const auto& m : t.spotMarks) {
        const Vec2 p = mapPos(m.x, m.z);
        const float e = 4.0f * u_;
        qb.rect(p.x - e, p.y - e, 2 * e, 2 * e, col(INK));
        qb.rect(p.x - e * 0.62f, p.y - e * 0.62f, 1.24f * e, 1.24f * e, col(m.claimed ? BRICK : BONE_2));
    }
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < 10; i++) {
        const bool on = i == mapSel_;
        if (on != (pass == 1)) continue;
        const Vec2 p = mapPos(kPlaces[i].x, kPlaces[i].z);
        const float sz = (on ? 26.0f : 17.0f) * u_;
        const float tw = fonts_->display.measure(kPlaces[i].name, sz), bw = tw + sz * 0.9f, bh = sz * 1.32f;
        const float x = clampf(p.x - bw * 0.5f, map_.x + 4, map_.x + map_.w - bw - 4), y = clampf(p.y - bh - 10.0f * u_, map_.y + 4, map_.y + map_.h - bh);
        qb.tri({p.x - 5 * u_, y + bh - 1}, {p.x + 5 * u_, y + bh - 1}, p, col(on ? CURB : INK));
        qb.rect(x, y, bw, bh, col(on ? CURB : INK));
        fonts_->display.draw(qb, x + sz * 0.45f, y + sz * 0.18f, sz, col(on ? INK : BONE), kPlaces[i].name, false);
        const auto& d = t.districts[i];
        if (d.owned) qb.rect(x, y + bh, bw, 3.0f * u_, col(BRICK));
    }
    qb.circle(me, 11.0f * u_ + 3.0f * u_ * std::sin(time_ * 4.0f), col(BRICK, 0.30f), 24);
    qb.tri(me + f * 11.0f * u_, me - f * 7.0f * u_ + r * 7.0f * u_, me - f * 7.0f * u_ - r * 7.0f * u_, col(BRICK));

    // Side sheet for the selected place
    const float sx = map_.x + map_.w + 28.0f * u_, sw = page_r_.x + page_r_.w - sx - 24.0f * u_;
    if (sw > 120.0f * u_) {
        const auto& d = t.districts[mapSel_];
        float y = map_.y;
        const float ts = fit(fonts_->display, kPlaces[mapSel_].name, 40.0f * u_, sw);
        fonts_->display.draw(qb, sx, y, ts, col(INK), kPlaces[mapSel_].name, false);
        y += ts + 16.0f * u_;
        auto line = [&](const char* k, int v, int of) {
            char a[24], b[24], o[56];
            commas(v, a, sizeof(a)); commas(of, b, sizeof(b));
            if (of) std::snprintf(o, sizeof(o), "%s / %s", a, b); else std::snprintf(o, sizeof(o), "%s", a);
            fonts_->text.draw(qb, sx, y, 14.0f * u_, col(STONE), k, false);
            fonts_->display.draw(qb, sx, y + 16.0f * u_, 30.0f * u_, col(INK), o, false);
            y += 60.0f * u_;
        };
        line("BEST LINE HERE", d.bestScore, 0);
        line("TARGET", d.ownTarget, 0);
        line("GAPS", d.gapsFound, d.gapsTotal);
        line("SPOTS CLAIMED", t.spotsClaimed, (int)t.spotMarks.size());
        fonts_->text.draw(qb, sx, y + 6.0f * u_, 16.0f * u_, col(BRICK), "CLICK TO GO THERE", false);
    }
}

void PauseMenu::drawTricks(QuadBatch& qb) {
    const int cols = std::max(4, std::min(6, (int)(body_.w / (108.0f * u_))));
    const int rows = (kGestureCount + cols - 1) / cols;
    const float cw = body_.w / cols, ch = std::min(body_.h / rows, 190.0f * u_);
    const float r = std::min(cw * 0.32f, ch * 0.31f);
    for (int i = 0; i < kGestureCount; i++) {
        const Gesture& g = kGestures[i];
        const float cx = body_.x + (i % cols + 0.5f) * cw, top = body_.y + (i / cols) * ch;
        const float cyc = std::fmod(time_ + i * 0.13f, 1.9f);
        const float t = smoothstep(0.15f, 1.15f, cyc);
        gesturePad(qb, {cx, top + r + 6.0f * u_}, r, g, t, col(INK, 0.35f), col(INK, 0.85f), col(BRICK));
        const float sz = fit(fonts_->display, g.name, 23.0f * u_, cw - 10.0f * u_);
        fonts_->display.drawAligned(qb, cx, top + 2 * r + 17.0f * u_, sz, col(INK), g.name, 1, false);
        fonts_->text.drawAligned(qb, cx, top + 2 * r + 42.0f * u_, fit(fonts_->text, g.note, 13.0f * u_, cw - 8.0f * u_), col(STONE), g.note, 1, false);
    }
}

void PauseMenu::drawKeys(QuadBatch& qb, float y) {
    const int n = (int)(sizeof(kKeys) / sizeof(kKeys[0]));
    const float cw = body_.w * 0.5f, lh = 27.0f * u_;
    for (int i = 0; i < n; i++) {
        const float x = body_.x + (i % 2) * cw, ry = y + (i / 2) * lh;
        const float sz = 13.0f * u_;
        const float kw = chip(qb, fonts_->text, x, ry, sz, kKeys[i].key, col(INK), col(BONE), 0.5f, 0.22f);
        fonts_->text.draw(qb, x + kw + 9.0f * u_, ry + sz * 0.18f, fit(fonts_->text, kKeys[i].what, 14.0f * u_, cw - kw - 16.0f * u_), col(INK), kKeys[i].what, false);
    }
}
