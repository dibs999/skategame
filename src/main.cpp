// KANTSTEIN — a skate session in Varnhaven.
// Portable entry point for Native Windows / Linux (SDL2 + OpenGL 3.3 Core)
// and WebAssembly (Emscripten + SDL2 + WebGL2 / OpenGL ES 3.0).

#ifdef _WIN32
#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#endif

#include <SDL.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#include <GLES3/gl3.h>
#else
#include <GL/glew.h>
#endif

#ifdef _WIN32
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "math3d.h"
#include "glcore.h"
#include "settings.h"
#include "skater_pose.h"
#include "texgen.h"
#include "world.h"
#include "skater_model.h"
#include "living_world.h"
#include "renderer.h"
#include "game.h"
#include "font.h"
#include "hud.h"
#include "menu.h"
#include "audio.h"
#include "replay.h"
#include "model_asset.h"

namespace {

struct App {
    SDL_Window* win = nullptr;
    SDL_GLContext ctx = nullptr;
    int winW = 1440;
    int winH = 810;

    GameSettings settings;
    MaterialLibrary mats;
    World world;
    SkaterModel skaterModel;
    LivingWorld living;
    Renderer renderer;
    Game game;
    Hud hud;
    PauseMenu menu;
    Replay replay;
    AudioEngine audio;
    SpriteBatch particles;
    std::vector<DrawItem> dynItems;

    Uint64 lastCounter = 0;
    double perfFreq = 1.0;
    float totalTime = 0.0f;
    bool running = true;
    bool audioReady = false;
    unsigned lastSpots = 0;
    std::string wavPath;            // scripted runs can write their sound into a file
    std::vector<float> wavData;
    bool audioUnlocked = false;

    // Quick-key change tracking for persisting O/K/L/V/G/U/N cleanly
    int lastOutfit = -1;
    int lastDeck = -1;
    int lastTod = -1;
    int lastCam = -1;
    int lastStance = -1;
    int lastRadio = -1;
    bool lastMuted = false;

    // Optional headless verification flags (native):
    // --screenshot <file.ppm> --frames <N> --width <W> --height <H> --preset <0..3> --warp <1..10> --tod <0..2> --cam <x y z tx ty tz>
    std::string screenshotPath;
    int screenshotFrame = 0;
    int frameCount = 0;
    int cliPreset = -1;
    int cliWarp = 0;
    int cliTod = -1;
    // --cam <x> <y> <z> <tx> <ty> <tz>: fixed overview camera for map screenshots
    bool cliCam = false;
    Vec3 cliCamPos, cliCamTarget;

    // --script <file>: deterministic scripted playtest (fixed 60Hz step, renders only on "shot" frames)
    struct ScriptCmd { int frame; std::string op; std::vector<std::string> args; };
    std::vector<ScriptCmd> script;
    size_t scriptPos = 0;
    InputState scriptInput;
    bool scriptActive = false;
    std::string scriptShotPath;
    Vec2 scriptStroke{0.0f, 0.0f};
    int scriptStrokeLeft = 0;
    float titleTime = 0.0f;
    float hudDt = 0.0f;
    bool relCam = false, fixedCam = false, crowdCamTurned = false;
    float crowdCamHeight = 0.95f, crowdCamFov = 42.0f;
    Vec3 fixedCamAt;
    float relCamHeight = 0.85f, relCamFov = 40.0f;
    int crowdCam = -1;
    Vec3 relCamOff;
    Vec3 crowdOffset() const {
        if (!crowdCamTurned) return relCamOff;
        const float yaw = living.crowd().facing(crowdCam);
        return fwdFromYaw(yaw) * relCamOff.x + Vec3(0.0f, relCamOff.y, 0.0f) + rightFromYaw(yaw) * relCamOff.z;
    }
};

App* g_app = nullptr;

#ifndef __EMSCRIPTEN__
bool saveScreenshotPPM(const std::string& path, int w, int h) {
    if (path.empty() || w <= 0 || h <= 0) return false;
    std::vector<unsigned char> pixels((size_t)w * (size_t)h * 3u);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) {
        std::fprintf(stderr, "Failed to open screenshot output: %s\n", path.c_str());
        return false;
    }
    std::fprintf(f, "P6\n%d %d\n255\n", w, h);
    const size_t rowBytes = (size_t)w * 3u;
    for (int y = h - 1; y >= 0; --y) {
        std::fwrite(pixels.data() + (size_t)y * rowBytes, 1, rowBytes, f);
    }
    std::fclose(f);
    return true;
}
#endif

#ifdef __EMSCRIPTEN__
void resumeWebAudio() {
    EM_ASM({
        try {
            if (typeof Module !== "undefined" && Module.SDL2 && Module.SDL2.audioContext &&
                Module.SDL2.audioContext.state === "suspended") {
                Module.SDL2.audioContext.resume();
            }
            if (typeof SDL2 !== "undefined" && SDL2.audioContext &&
                SDL2.audioContext.state === "suspended") {
                SDL2.audioContext.resume();
            }
        } catch (e) {}
    });
}

void syncWebMaxDpr(float maxDpr) {
    EM_ASM({
        try {
            if (typeof window.__skategameSetMaxDpr === "function") {
                window.__skategameSetMaxDpr($0);
            }
        } catch (e) {}
    }, maxDpr);
}
#endif

void handleResize(App& app, int w, int h) {
    if (w < 64 || h < 64) return;
    if (w == app.winW && h == app.winH) return;
    app.winW = w;
    app.winH = h;
    app.renderer.resize(w, h);
}

void snapshotQuickState(App& app) {
    const HudTelemetry& ht = app.game.hudTelemetry();
    app.lastOutfit = ht.outfitIdx;
    app.lastDeck   = ht.deckIdx;
    app.lastTod    = (int)ht.timeOfDay;
    app.lastCam    = (int)ht.camMode;
    app.lastStance = (int)ht.baseStance;
    app.lastRadio  = app.game.audioState().radioStation;
    app.lastMuted  = ht.muted;
    app.lastSpots  = app.game.spotsVersion();
}

void applyPlatformGraphicsSettings(App& app) {
    app.renderer.applySettings(app.settings.graphics);
#ifdef __EMSCRIPTEN__
    syncWebMaxDpr(app.settings.graphics.maxDpr);
#else
    if (app.screenshotPath.empty()) {
        SDL_GL_SetSwapInterval(app.settings.graphics.vsync ? 1 : 0);
    }
#endif
}

void toggleMenuTab(App& app, int tab) {
    if (app.menu.isOpen()) {
        app.menu.close();
        app.game.setPaused(false);
        if (app.audioReady) app.audio.playUiSound(AudioEngine::UI_SOUND_BACK);
    } else {
        app.game.syncToSettings(app.settings);
        app.settings.audio.radioStation = app.game.audioState().radioStation;
        app.menu.open(tab);
        app.game.setPaused(true);
        if (app.audioReady) app.audio.playUiSound(AudioEngine::UI_SOUND_CONFIRM);
    }
}

#ifndef __EMSCRIPTEN__
bool saveScreenshotPPM(const std::string& path, int w, int h);

bool loadScript(App& app, const std::string& path) {
    std::ifstream f(path);
    if (!f) return false;
    std::string line;
    while (std::getline(f, line)) {
        const size_t hash = line.find('#');
        if (hash != std::string::npos) line.erase(hash);
        std::istringstream ss(line);
        App::ScriptCmd c;
        if (!(ss >> c.frame >> c.op)) continue;
        std::string a;
        while (ss >> a) c.args.push_back(a);
        app.script.push_back(c);
    }
    std::stable_sort(app.script.begin(), app.script.end(),
                     [](const App::ScriptCmd& a, const App::ScriptCmd& b) { return a.frame < b.frame; });
    app.scriptActive = !app.script.empty();
    return app.scriptActive;
}

// Applies all commands due this frame. Ops:
//   hold <push|brake|crouch|nollie|grabl|grabr|manualback|manualfront|powerslide|sprint|pump|darkcatch> <0|1>
//   axis <steer|movey> <v>      stick <x> <y>      stickoff
//   tap <pushtap|pop|crouchrelease|revert|bodyvarial|offboard|hippie|bail|footplant|cam|slowmo>
//   trick <dx> <dy> [double]    warp <1..10>       spawn <x> <z> <yaw> [vx vz y]
//   mouse <dx> <dy>             one frame of mouse motion in pixels (+y = push forward)
//   stroke <dx> <dy> <frames>   the same, spread over several frames
//   diff <0..2>                 difficulty          log <label>   print state to stdout
//   shot <file.ppm>             end
void runScriptFrame(App& app) {
    InputState& in = app.scriptInput;
    app.scriptShotPath.clear();
    auto num = [](const App::ScriptCmd& c, size_t i, float def) {
        return i < c.args.size() ? (float)std::atof(c.args[i].c_str()) : def;
    };
    while (app.scriptPos < app.script.size() && app.script[app.scriptPos].frame <= app.frameCount) {
        const App::ScriptCmd& c = app.script[app.scriptPos++];
        const std::string a0 = c.args.empty() ? std::string() : c.args[0];
        if (c.op == "hold") {
            const bool v = num(c, 1, 1.0f) != 0.0f;
            if (a0 == "push") in.pushHeld = v;
            else if (a0 == "brake") in.brakeHeld = v;
            else if (a0 == "crouch") in.crouchHeld = v;
            else if (a0 == "nollie") in.nollieMod = v;
            else if (a0 == "grabl") in.grabLeftHeld = v;
            else if (a0 == "grabr") in.grabRightHeld = v;
            else if (a0 == "manualback") in.manualBackHeld = v;
            else if (a0 == "manualfront") in.manualFrontHeld = v;
            else if (a0 == "powerslide") in.powerslideHeld = v;
            else if (a0 == "sprint") in.sprintHeld = v;
            else if (a0 == "pump") in.pumpHeld = v;
            else if (a0 == "darkcatch") in.darkcatchHeld = v;
        } else if (c.op == "axis") {
            if (a0 == "steer") in.steer = num(c, 1, 0.0f);
            else if (a0 == "movey") in.moveY = num(c, 1, 0.0f);
        } else if (c.op == "stick") {
            in.rightStick = Vec2{num(c, 0, 0.0f), num(c, 1, 0.0f)};
            in.rightStickActive = true;
        } else if (c.op == "stickoff") {
            in.rightStick = Vec2{0.0f, 0.0f};
            in.rightStickActive = false;
        } else if (c.op == "tap") {
            if (a0 == "pushtap") in.pushTap = true;
            else if (a0 == "pop") in.popPressed = true;
            else if (a0 == "crouchrelease") in.crouchReleased = true;
            else if (a0 == "revert") in.revertPressed = true;
            else if (a0 == "bodyvarial") in.bodyVarialPressed = true;
            else if (a0 == "offboard") in.offBoardPressed = true;
            else if (a0 == "hippie") in.hippieJumpPressed = true;
            else if (a0 == "bail") in.manualBailPressed = true;
            else if (a0 == "footplant") in.footplantPressed = true;
            else if (a0 == "cam") in.camTogglePressed = true;
            else if (a0 == "slowmo") in.slowMoTogglePressed = true;
        } else if (c.op == "trick") {
            in.kbTrickPressed = true;
            in.kbTrickX = (int)num(c, 0, 0.0f);
            in.kbTrickY = (int)num(c, 1, 0.0f);
            in.kbTrickDoubleTap = c.args.size() > 2 && c.args[2] == "double";
        } else if (c.op == "warp") {
            in.quickWarp = (int)num(c, 0, 1.0f);
        } else if (c.op == "spawn") {
            app.game.setTestState(Vec3{num(c, 0, 0.0f), num(c, 5, 0.0f), num(c, 1, 0.0f)},
                                  Vec3{num(c, 3, 0.0f), 0.0f, num(c, 4, 0.0f)},
                                  num(c, 2, 0.0f), app.world);
        } else if (c.op == "turn") {        // stand where you are, look elsewhere
            const SkaterRenderState& r = app.game.renderState();
            app.game.setTestState(r.pos, Vec3{0, 0, 0}, r.yaw + num(c, 0, 0.0f), app.world);
        } else if (c.op == "mouse" || c.op == "stroke") {
            const int n = (c.op == "stroke") ? std::max(1, (int)num(c, 2, 1.0f)) : 1;
            app.scriptStrokeLeft = n;
            app.scriptStroke = Vec2{num(c, 0, 0.0f), num(c, 1, 0.0f)} * (1.0f / (210.0f * (float)n));
        } else if (c.op == "menu") {
            if (a0 == "title") app.menu.openTitle(); else if (a0 == "close") app.menu.close(); else app.menu.open((int)num(c, 0, 0.0f));
        } else if (c.op == "spots") {
            for (const auto& s : app.world.streetSpots())
                std::printf("spot %-15s %7.1f %5.2f %7.1f yaw %.2f half %.1f\n", s.design, s.pos.x, s.pos.y, s.pos.z, s.yaw, s.halfLen);
        } else if (c.op == "atspot") {
            // atspot <index> <metres before the spot> <speed> [lateral]: roll at a street spot
            const auto& all = app.world.streetSpots();
            if (!all.empty()) {
                const auto& s = all[(size_t)num(c, 0, 0.0f) % all.size()];
                const Vec3 f = fwdFromYaw(s.yaw), r = rightFromYaw(s.yaw);
                const Vec3 p = s.pos - f * (s.halfLen + num(c, 1, 6.0f)) + r * num(c, 3, 0.0f);
                app.game.setTestState(p, f * num(c, 2, 6.0f), s.yaw, app.world);
            }
        } else if (c.op == "crowdcam") {
            // Close-up of person <i> from a fixed offset
            app.crowdCam = (int)num(c, 0, -1.0f);
            app.relCamOff = Vec3{num(c, 1, 2.0f), num(c, 2, 0.4f), num(c, 3, 2.0f)};
            // [turned: offset is forward/up/right of the person] [height of the target] [fov]
            app.crowdCamTurned = num(c, 4, 0.0f) > 0.5f;
            app.crowdCamHeight = num(c, 5, 0.95f);
            app.crowdCamFov = num(c, 6, 42.0f);
        } else if (c.op == "walkers") {
            // walkers <speed>: numbers of everybody moving at least that fast right now
            for (int i = 0; i < app.living.crowd().count(); i++)
                if (app.living.crowd().speed(i) >= num(c, 0, 0.8f)) {
                    const Vec3 q = app.living.crowd().position(i);
                    std::printf("walker %d %.2f act %d at %.1f %.1f %.1f\n", i, app.living.crowd().speed(i), app.living.crowd().act(i), q.x, q.y, q.z);
                }
        } else if (c.op == "camrel") {
            // camrel <dx> <dy> <dz> [height of the target above the ground] [fov]: close-ups
            app.relCam = true;
            app.relCamOff = Vec3{num(c, 0, 2.0f), num(c, 1, 0.3f), num(c, 2, 2.0f)};
            app.relCamHeight = num(c, 3, 0.85f);
            app.relCamFov = num(c, 4, 40.0f);
        } else if (c.op == "lookat") {
            // lookat <x> <y> <z> <dx> <dy> <dz> [fov]: any place in the world, seen from an offset
            app.relCam = app.fixedCam = true;
            app.fixedCamAt = Vec3{num(c, 0, 0.0f), num(c, 1, 0.5f), num(c, 2, 0.0f)};
            app.relCamOff = Vec3{num(c, 3, 3.0f), num(c, 4, 1.0f), num(c, 5, 3.0f)};
            app.relCamFov = num(c, 6, 45.0f);
        } else if (c.op == "rider") {
            // rider <outfit> <deck>
            app.settings.gameplay.outfitIdx = (int)num(c, 0, 0.0f);
            app.settings.gameplay.deckIdx = (int)num(c, 1, 0.0f);
            app.game.applySettings(app.settings);
        } else if (c.op == "replay") {
            // replay <seconds before now> <camera 0..3> [speed]      replay off
            if (a0 == "off") app.replay.stop();
            else if (app.replay.active() || app.replay.start()) app.replay.seek(num(c, 0, 3.0f), (int)num(c, 1, 0.0f), num(c, 2, 1.0f));
        } else if (c.op == "hud") {
            app.settings.gameplay.hudMode = (int)num(c, 0, 1.0f);
            app.game.applySettings(app.settings);
        } else if (c.op == "look") {
            app.settings.graphics.filmLook = (int)num(c, 0, 1.0f);
        } else if (c.op == "mix") {
            // mix <music> <ambience> : bus volumes, for listening to one thing at a time
            app.settings.audio.musicVolume = num(c, 0, 0.0f);
            app.settings.audio.ambientVolume = num(c, 1, 0.0f);
            app.game.applySettings(app.settings);
        } else if (c.op == "tod") {
            app.settings.gameplay.timeOfDay = (int)num(c, 0, 1.0f);
            app.game.applySettings(app.settings);
        } else if (c.op == "diff") {
            app.settings.gameplay.difficulty = (int)num(c, 0, 1.0f);
            app.game.applySettings(app.settings);
        } else if (c.op == "log") {
            const SkaterRenderState& r = app.game.renderState();
            const HudTelemetry& h = app.game.hudTelemetry();
            static const char* st[] = {"GROUND","AIR","GRIND","MANUAL","LIP","WALK","BAIL"};
            std::printf("%5d %-14s %-7s pos(%7.2f %6.2f %7.2f) vel(%6.2f %6.2f %6.2f) h=%.2f yaw=%.2f stick(%.2f %.2f) trick='%s' %s bail='%s' score=%d\n",
                        app.frameCount, a0.c_str(), ((int)r.state >= 0 && (int)r.state < 7) ? st[(int)r.state] : "?",
                        r.pos.x, r.pos.y, r.pos.z, r.vel.x, r.vel.y, r.vel.z, r.pos.y - r.groundHeight, r.yaw,
                        h.flickStick.x, h.flickStick.y,
                        h.currentTrick.c_str(), h.landingQualityTimer > 0.0f ? h.landingQuality.c_str() : "",
                        r.state == S_BAIL ? h.bailReason.c_str() : "", h.lineScore);
        } else if (c.op == "shot") {
            app.scriptShotPath = a0;
        } else if (c.op == "end") {
            app.running = false;
        }
    }
    in.mouseFlickHeld = !in.rightStickActive;
    if (app.scriptStrokeLeft > 0) {
        // Four events per frame, like a 240 Hz mouse
        for (int i = 0; i < 4; i++) in.addMouseSample(app.scriptStroke * 0.25f);
        app.scriptStrokeLeft--;
    }
    app.game.setSyntheticInput(in, true);
    in.mouseSampleCount = 0;
    // One-shots fire for exactly one frame
    in.pushTap = in.popPressed = in.crouchReleased = in.revertPressed = false;
    in.bodyVarialPressed = in.offBoardPressed = in.hippieJumpPressed = false;
    in.manualBailPressed = in.footplantPressed = in.camTogglePressed = false;
    in.slowMoTogglePressed = in.kbTrickPressed = false;
    in.quickWarp = 0;
    if (app.scriptPos >= app.script.size() && app.scriptShotPath.empty()) app.running = false;
}
#endif

void writeWav(const std::string& path, const std::vector<float>& x, int rate) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    auto u32 = [f](unsigned v) { unsigned char b[4] = {(unsigned char)v, (unsigned char)(v >> 8), (unsigned char)(v >> 16), (unsigned char)(v >> 24)}; std::fwrite(b, 1, 4, f); };
    auto u16 = [f](unsigned v) { unsigned char b[2] = {(unsigned char)v, (unsigned char)(v >> 8)}; std::fwrite(b, 1, 2, f); };
    const unsigned bytes = (unsigned)x.size() * 2u;
    std::fwrite("RIFF", 1, 4, f); u32(36u + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32((unsigned)rate); u32((unsigned)rate * 4u); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    for (float v : x) u16((unsigned)(int)std::lround(clampf(v, -1.0f, 1.0f) * 32767.0f) & 0xffffu);
    std::fclose(f);
}

void tickFrame(void* arg) {
    App& app = *static_cast<App*>(arg);
    if (!app.running) {
#ifdef __EMSCRIPTEN__
        emscripten_cancel_main_loop();
#endif
        return;
    }

    Uint64 now = SDL_GetPerformanceCounter();
    float frameDt = (float)((now - app.lastCounter) / app.perfFreq);
    app.lastCounter = now;
    if (frameDt < 0.0f) frameDt = 1.0f / 60.0f;
    if (frameDt > 0.05f) frameDt = 0.05f;
#ifndef __EMSCRIPTEN__
    if (app.scriptActive) {
        frameDt = 1.0f / 60.0f;
        runScriptFrame(app);
    }
    const bool renderThisFrame = !app.scriptActive || !app.scriptShotPath.empty();
#else
    const bool renderThisFrame = true;
#endif
    if (!app.menu.isOpen()) {
        app.totalTime += frameDt;
    }

    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT) {
#ifndef __EMSCRIPTEN__
            app.running = false;
#endif
            continue;
        }
        if (ev.type == SDL_WINDOWEVENT &&
            (ev.window.event == SDL_WINDOWEVENT_RESIZED ||
             ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED)) {
#ifdef __EMSCRIPTEN__
            handleResize(app, ev.window.data1, ev.window.data2);
#else
            int dw = ev.window.data1, dh = ev.window.data2;
            SDL_GL_GetDrawableSize(app.win, &dw, &dh);
            handleResize(app, dw, dh);
#endif
            continue;
        }
#ifdef __EMSCRIPTEN__
        if ((ev.type == SDL_KEYDOWN || ev.type == SDL_MOUSEBUTTONDOWN) && !app.audioUnlocked) {
            app.audioUnlocked = true;
            resumeWebAudio();
        }
#endif

        if (app.menu.isOpen()) {
            int warpDistrict = -1;
            MenuAction act = app.menu.handleEvent(ev, app.winW, app.winH, app.settings, warpDistrict);
            int uiSnd = app.menu.consumeUiSound();
            if (uiSnd >= 0 && app.audioReady) {
                app.audio.playUiSound(uiSnd);
            }
            switch (act) {
            case MENU_RESUME:
                app.menu.close();
                app.game.setPaused(false);
                if (uiSnd < 0 && app.audioReady) app.audio.playUiSound(AudioEngine::UI_SOUND_BACK);
                break;

            case MENU_WARP_DISTRICT:
                app.menu.close();
                app.game.setPaused(false);
                if (warpDistrict >= 0) {
                    app.game.warpToDistrict(warpDistrict, app.world);
                }
                if (uiSnd < 0 && app.audioReady) app.audio.playUiSound(AudioEngine::UI_SOUND_CONFIRM);
                break;

            case MENU_START_MODE: {
                int modeIdx = app.menu.requestedMode();
                app.menu.close();
                app.game.setPaused(false);
                if (modeIdx >= 0) {
                    app.game.startMode(modeIdx, app.world);
                }
                if (uiSnd < 0 && app.audioReady) app.audio.playUiSound(AudioEngine::UI_SOUND_CONFIRM);
                break;
            }

            case MENU_TOGGLE_DROPPER:
                app.menu.close();
                app.game.setPaused(false);
                app.game.toggleObjectDropper();
                if (uiSnd < 0 && app.audioReady) app.audio.playUiSound(AudioEngine::UI_SOUND_CONFIRM);
                break;

            case MENU_GRAPHICS_CHANGED:
                app.settings.clampValid();
                applyPlatformGraphicsSettings(app);
                app.game.applySettings(app.settings);
                snapshotQuickState(app);
                app.settings.save();
                break;

            case MENU_SETTINGS_CHANGED:
                app.settings.clampValid();
                app.game.applySettings(app.settings);
                if (app.audioReady) {
                    app.audio.setMuted(app.settings.audio.muted);
                }
                snapshotQuickState(app);
                app.settings.save();
                break;

            case MENU_QUIT:
#ifndef __EMSCRIPTEN__
                app.settings.save();
                app.running = false;
#else
                app.menu.close();
                app.game.setPaused(false);
                if (uiSnd < 0 && app.audioReady) app.audio.playUiSound(AudioEngine::UI_SOUND_BACK);
#endif
                break;

            case MENU_NONE:
            default:
                break;
            }
        } else {
            const bool dropper = app.game.hudTelemetry().dropperActive;
            const bool wantsReplay = !dropper &&
                ((ev.type == SDL_KEYDOWN && !ev.key.repeat && ev.key.keysym.scancode == SDL_SCANCODE_RETURN) ||
                 (ev.type == SDL_CONTROLLERBUTTONDOWN && ev.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT));
            if (app.replay.active()) app.replay.handleEvent(ev);
            else if (wantsReplay && app.replay.start()) { if (app.audioReady) app.audio.playUiSound(AudioEngine::UI_SOUND_CONFIRM); }
            else app.game.handleEvent(ev, app.winW, app.winH);
        }
    }

    // Consume Pause Menu / Trick Book Controls toggles from keyboard/gamepad
    if (app.game.consumeToggleMenu()) {
        toggleMenuTab(app, PauseMenu::PAGE_SESSION);
    } else if (app.game.consumeToggleGuide()) {
        toggleMenuTab(app, PauseMenu::PAGE_TRICKS);
    }

    app.game.setPaused(app.menu.isOpen() || app.replay.active());

#ifndef __EMSCRIPTEN__
    if (app.game.wantsQuit()) {
        app.running = false;
    }
#endif

    // Sync discovered secret spots mask before minimap blip generation
    app.living.setDiscoveredSecrets(app.game.discoveredSecretsMask());

    // Update living Varnhaven traffic, AI skaters & seagulls before gameplay skitch/collision
    if (!app.menu.isOpen()) {
        const float livingDt = app.replay.active() ? frameDt * app.replay.speed()
                             : (app.game.renderState().slowMo ? (frameDt * 0.35f) : frameDt);
        const SkaterRenderState& rs = app.game.renderState();
        CrowdPlayer who;
        who.pos = rs.pos;
        who.vel = (rs.state == S_BAIL) ? Vec3(0, 0, 0) : rs.vel;
        who.doingTrick = rs.state == S_GRIND || (rs.state == S_AIR && rs.airTime > 0.25f);
        who.down = rs.state == S_BAIL;
        const CameraRenderState& cs = app.game.cameraState();
        who.camPos = app.replay.active() ? app.replay.camera().pos : (app.relCam ? (app.fixedCam ? app.fixedCamAt : rs.pos) + app.relCamOff : cs.pos);
        who.camDir = ((app.replay.active() ? app.replay.camera().target : (app.relCam ? (app.fixedCam ? app.fixedCamAt : rs.pos) : cs.target)) - who.camPos).normalized();
        if (app.crowdCam >= 0 && app.crowdCam < app.living.crowd().count()) {
            const Vec3 off = app.crowdOffset();
            who.camPos = app.living.crowd().position(app.crowdCam) + Vec3(0.0f, app.crowdCamHeight, 0.0f) + off;
            who.camDir = -off.normalized();
        }
        who.cheer = app.game.audioState().crowdCheerTrigger;
        app.living.update(livingDt, app.world, who,
                          app.settings.gameplay.trafficEnabled,
                          app.settings.gameplay.aiSkatersEnabled);
    }
    app.game.update(frameDt, app.world, &app.living, &app.mats);

    if (app.replay.active()) app.replay.update(frameDt, app.world);
    else if (!app.menu.isOpen()) app.replay.record(frameDt, app.game.renderState(), app.game.cameraState(), app.game.audioState());
    const bool replaying = app.replay.active();
    const SkaterRenderState& shown = replaying ? app.replay.skater() : app.game.renderState();

    // Re-sync mask immediately after update so newly discovered Golden Skate Decks vanish on the same frame
    app.living.setDiscoveredSecrets(app.game.discoveredSecretsMask());

    // Persist in-game quick-key changes (O/K/L/V/G/U/N) without per-frame disk/storage churn
    if (!app.menu.isOpen()) {
        const HudTelemetry& ht = app.game.hudTelemetry();
        const int curRadio = app.game.audioState().radioStation;
        if (ht.outfitIdx != app.lastOutfit ||
            ht.deckIdx != app.lastDeck ||
            (int)ht.timeOfDay != app.lastTod ||
            (int)ht.camMode != app.lastCam ||
            (int)ht.baseStance != app.lastStance ||
            curRadio != app.lastRadio ||
            ht.muted != app.lastMuted ||
            app.game.spotsVersion() != app.lastSpots) {
            app.game.syncToSettings(app.settings);
            app.settings.audio.radioStation = curRadio;
            snapshotQuickState(app);
            app.settings.save();
        }
    }

    // Collect dynamic skater/skateboard/marker + living-city traffic/AI/gulls/gates/dropper/secrets geometry
    app.dynItems.clear();
    app.skaterModel.collectDrawItems(shown, app.mats, app.dynItems);
    app.living.collectDrawItems(app.mats, app.skaterModel, app.game.timeOfDay(), app.totalTime, app.dynItems);
    app.renderer.setWakes(app.living.boats().wakes());
    app.renderer.setSplash(app.game.splash());

    // Collect particle sprites for this frame
    app.particles.clear();
    if (!replaying) app.game.drainParticles(app.particles);

    // Sync procedural DSP audio (live Master/SFX/Roll/Ambient/Music/Reverb mixing)
    if (app.audioReady) {
        app.audio.setMuted(app.game.hudTelemetry().muted || app.settings.audio.muted);
        app.audio.update(replaying ? app.replay.audio() : app.game.audioState());
        if (!app.wavPath.empty()) {
            const size_t at = app.wavData.size();
            app.wavData.resize(at + 735 * 2); // one 60 Hz frame
            app.audio.renderOffline(&app.wavData[at], 735);
        }
    }

    app.hudDt += frameDt; // scripted runs skip frames, the overlay still has to keep time
    if (renderThisFrame) {
        // 3D PBR scene + CSM shadows + Half-Res SSAO + decals/puddles + LUT sky + ocean + bloom + Post-FX
        CameraRenderState camState = replaying ? app.replay.camera() : app.game.cameraState();
        if (app.cliCam) {
            camState.pos = app.cliCamPos;
            camState.target = app.cliCamTarget;
            camState.fovDeg = 70.0f;
            camState.roll = 0.0f;
        }
        if (app.relCam) {
            const SkaterRenderState& r = app.game.renderState();
            const Vec3 f = app.fixedCam ? app.fixedCamAt : (r.state == S_BAIL && r.ragdoll.active) ? r.ragdoll.joints[RJ_PELVIS] : r.pos + Vec3(0.0f, app.relCamHeight, 0.0f);
            camState.pos = f + app.relCamOff;
            camState.target = f;
            camState.fovDeg = app.relCamFov;
            camState.roll = 0.0f;
        }
        if (app.crowdCam >= 0 && app.crowdCam < app.living.crowd().count()) {
            camState.target = app.living.crowd().position(app.crowdCam) + Vec3(0.0f, app.crowdCamHeight, 0.0f);
            camState.pos = camState.target + app.crowdOffset();
            camState.fovDeg = app.crowdCamFov;
        }
        if (app.menu.isTitle()) {
            // Slow circle around the waiting skater behind the title
            const float a = app.titleTime * 0.10f + 2.3f;
            const Vec3 p = app.game.renderState().pos;
            camState.pos = p + Vec3(std::cos(a) * 4.6f, 1.05f, std::sin(a) * 4.6f);
            camState.target = p + Vec3(std::cos(a + 1.35f) * 0.9f, 1.05f, std::sin(a + 1.35f) * 0.9f);
            camState.fovDeg = 46.0f;
            camState.roll = 0.0f;
            app.titleTime += frameDt;
        }
        app.renderer.renderFrame(
            app.world,
            app.dynItems,
            shown,
            camState,
            app.game.timeOfDay(),
            app.totalTime,
            app.particles,
            replaying ? 0.0f : app.game.flashAlpha(),
            app.settings.graphics,
            &app.game.decals()
        );

        const Renderer::PerfStats ps = app.renderer.stats();
        app.game.setPerfStats(ps.drawCalls, ps.triangles, ps.frameMs);
        if (app.scriptActive) std::printf("  frame: %d draws, %d triangles\n", (int)ps.drawCalls, (int)ps.triangles);

        // Native-resolution 2D HUD + Pause/Settings Menu overlay
        FBO::bindDefault(app.winW, app.winH);
        if (replaying) app.hud.drawReplay(app.replay, app.winW, app.winH, app.hudDt);
        else app.hud.draw(app.game.hudTelemetry(), app.settings, &app.menu, app.winW, app.winH, app.hudDt);
        app.hudDt = 0.0f;

        SDL_GL_SwapWindow(app.win);
    }
    app.frameCount++;

#ifndef __EMSCRIPTEN__
    if (!app.scriptShotPath.empty()) {
        saveScreenshotPPM(app.scriptShotPath, app.winW, app.winH);
    }
    if (!app.screenshotPath.empty() && app.screenshotFrame > 0 && app.frameCount >= app.screenshotFrame) {
        saveScreenshotPPM(app.screenshotPath, app.winW, app.winH);
        app.running = false;
    }
#endif
}

} // namespace

#ifdef __EMSCRIPTEN__
extern "C" {
EMSCRIPTEN_KEEPALIVE void skategame_resize(int w, int h) {
    if (!g_app || w < 64 || h < 64) return;
    if (w == g_app->winW && h == g_app->winH) return;
    if (g_app->win) SDL_SetWindowSize(g_app->win, w, h);
    handleResize(*g_app, w, h);
}

EMSCRIPTEN_KEEPALIVE void skategame_toggle_menu() {
    if (!g_app) return;
    toggleMenuTab(*g_app, PauseMenu::PAGE_SESSION);
}

EMSCRIPTEN_KEEPALIVE void skategame_toggle_guide() {
    if (!g_app) return;
    toggleMenuTab(*g_app, PauseMenu::PAGE_TRICKS);
}
}
#endif

int main(int argc, char** argv) {
    static App app;
    g_app = &app;

    bool fullscreen = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--fullscreen") == 0) {
            fullscreen = true;
        } else if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) {
            app.screenshotPath = argv[++i];
            if (app.screenshotFrame <= 0) app.screenshotFrame = 3;
#ifndef __EMSCRIPTEN__
        } else if (std::strcmp(argv[i], "--wav") == 0 && i + 1 < argc) {
            app.wavPath = argv[++i];
        } else if (std::strcmp(argv[i], "--script") == 0 && i + 1 < argc) {
            if (!loadScript(app, argv[++i])) std::fprintf(stderr, "Could not load script %s\n", argv[i]);
#endif
        } else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            app.screenshotFrame = std::max(1, std::atoi(argv[++i]));
        } else if (std::strcmp(argv[i], "--width") == 0 && i + 1 < argc) {
            app.winW = std::max(320, std::atoi(argv[++i]));
        } else if (std::strcmp(argv[i], "--height") == 0 && i + 1 < argc) {
            app.winH = std::max(240, std::atoi(argv[++i]));
        } else if (std::strcmp(argv[i], "--preset") == 0 && i + 1 < argc) {
            app.cliPreset = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--warp") == 0 && i + 1 < argc) {
            app.cliWarp = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--tod") == 0 && i + 1 < argc) {
            app.cliTod = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--cam") == 0 && i + 6 < argc) {
            float v[6];
            for (float& f : v) f = (float)std::atof(argv[++i]);
            app.cliCam = true;
            app.cliCamPos = {v[0], v[1], v[2]};
            app.cliCamTarget = {v[3], v[4], v[5]};
        }
    }

    // Initialize SDL2 (gracefully fall back without audio in headless environments)
#ifdef _WIN32
    SDL_SetMainReady();
    SDL_SetHint("SDL_WINDOWS_DPI_AWARENESS", "permonitorv2");
    SDL_SetHint("SDL_WINDOWS_DPI_SCALING", "0");
#endif
    bool sdlHasAudio = true;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL full init failed (%s); retrying without audio\n", SDL_GetError());
        sdlHasAudio = false;
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
            std::fprintf(stderr, "SDL init failed: %s\n", SDL_GetError());
#ifdef _WIN32
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "KANTSTEIN",
                                     "Failed to initialize SDL2 video subsystem.", nullptr);
#endif
            return 1;
        }
    }

#ifdef __EMSCRIPTEN__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    int cw = 0, ch = 0;
    if (emscripten_get_canvas_element_size("#canvas", &cw, &ch) == EMSCRIPTEN_RESULT_SUCCESS &&
        cw >= 320 && ch >= 240) {
        app.winW = cw;
        app.winH = ch;
    } else {
        app.winW = 1280;
        app.winH = 720;
    }
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
#endif
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    Uint32 winFlags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE;
#ifndef __EMSCRIPTEN__
    if (fullscreen) winFlags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
#else
    (void)fullscreen;
#endif

    app.win = SDL_CreateWindow(
        "KANTSTEIN",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        app.winW, app.winH, winFlags
    );
    if (!app.win) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
#ifdef _WIN32
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "KANTSTEIN",
                                 "Failed to create OpenGL 3.3 window. Please update your graphics driver.", nullptr);
#endif
        SDL_Quit();
        return 1;
    }

    // Bug A fix (#60): disable SDL text input so Emscripten/SDL2 cleanly prevents default & stops duplicate key dispatch
    SDL_StopTextInput();

    app.ctx = SDL_GL_CreateContext(app.win);
    if (!app.ctx) {
        std::fprintf(stderr, "SDL_GL_CreateContext failed: %s\n", SDL_GetError());
#ifdef _WIN32
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "KANTSTEIN",
                                 "OpenGL 3.3 Core context creation failed. Please update your GPU driver.", app.win);
#endif
        SDL_DestroyWindow(app.win);
        SDL_Quit();
        return 1;
    }

#ifdef __EMSCRIPTEN__
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE webglCtx = emscripten_webgl_get_current_context();
    if (webglCtx > 0) {
        emscripten_webgl_enable_extension(webglCtx, "EXT_color_buffer_float");
        emscripten_webgl_enable_extension(webglCtx, "EXT_color_buffer_half_float");
        emscripten_webgl_enable_extension(webglCtx, "OES_texture_float_linear");
        emscripten_webgl_enable_extension(webglCtx, "EXT_texture_filter_anisotropic");
    }
#else
    glewExperimental = GL_TRUE;
    if (glewInit() != GLEW_OK) {
        std::fprintf(stderr, "GLEW init failed\n");
#ifdef _WIN32
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "KANTSTEIN",
                                 "Failed to initialize OpenGL extensions (GLEW).", app.win);
#endif
        SDL_GL_DeleteContext(app.ctx);
        SDL_DestroyWindow(app.win);
        SDL_Quit();
        return 1;
    }
    glGetError(); // clear benign GL_INVALID_ENUM from glewExperimental
    int dw = app.winW, dh = app.winH;
    SDL_GL_GetDrawableSize(app.win, &dw, &dh);
    if (dw >= 64 && dh >= 64) {
        app.winW = dw;
        app.winH = dh;
    }
#endif

    // Load persisted settings (auto-detect software GL for optimal first-run preset)
    const char* glRenderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    app.settings.resetDefaults(isSoftwareGLRenderer(glRenderer));
    app.settings.load();
    if (app.cliPreset >= 0 && app.cliPreset <= 3) {
        app.settings.applyPreset((QualityPreset)app.cliPreset);
    }
    if (app.cliTod >= 0 && app.cliTod <= 2) {
        app.settings.gameplay.timeOfDay = app.cliTod;
    }
    app.settings.clampValid();

#ifdef __EMSCRIPTEN__
    syncWebMaxDpr(app.settings.graphics.maxDpr);
#else
    SDL_GL_SetSwapInterval((app.screenshotPath.empty() && app.settings.graphics.vsync) ? 1 : 0);
#endif

    // Resolve EXE-relative asset paths on desktop (works regardless of launch working directory)
    std::string texDir = "assets/textures";
    std::string fontFile = "assets/fonts/ui_bold.ttf";
    std::string displayFontFile = "assets/fonts/ui_display.otf";
#ifndef __EMSCRIPTEN__
    if (char* basePath = SDL_GetBasePath()) {
        std::string base(basePath);
        SDL_free(basePath);
        std::string probeTex = base + "assets/textures/ph_clean_asphalt_c.jpg";
        if (FILE* f = std::fopen(probeTex.c_str(), "rb")) {
            std::fclose(f);
            texDir = base + "assets/textures";
        }
        std::string probeFont = base + "assets/fonts/ui_bold.ttf";
        if (FILE* f = std::fopen(probeFont.c_str(), "rb")) {
            std::fclose(f);
            fontFile = probeFont;
            displayFontFile = base + "assets/fonts/ui_display.otf";
        }
    }
#endif

    // Initialize subsystems
    models::setDirectory(texDir.substr(0, texDir.rfind("textures")) + "models");
    app.mats.init(texDir.c_str());
    app.world.build(app.mats);
    app.living.init(app.world, app.mats);
    app.skaterModel.init(app.mats);
    if (!app.renderer.init(app.winW, app.winH, app.settings.graphics)) {
        std::fprintf(stderr, "Renderer init failed\n");
#ifdef _WIN32
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "KANTSTEIN",
                                 "3D Renderer initialization failed.", app.win);
#endif
        return 1;
    }
    app.particles.init();
    app.hud.init(fontFile.c_str(), displayFontFile.c_str());
    app.hud.buildMap(app.world);
    app.menu.init(app.hud.fonts());
    app.game.init(app.world, app.settings);
    if (app.cliWarp >= 1 && app.cliWarp <= 10) {
        app.game.warpToDistrict(app.cliWarp - 1, app.world);
    }
    if (sdlHasAudio) {
        app.audioReady = app.wavPath.empty() ? app.audio.init() : app.audio.initOffline(44100);
        if (app.audioReady) {
            app.audio.setMuted(app.settings.audio.muted);
        }
    }

    app.renderer.setRoadSurface(app.mats.get(MAT_ASPHALT));
    app.renderer.setWear(app.mats.wearTex);
    if (!app.scriptActive && app.screenshotPath.empty()) {
        app.menu.openTitle();
        app.game.setPaused(true);
    }

    snapshotQuickState(app);
    app.dynItems.reserve(320);
    app.lastCounter = SDL_GetPerformanceCounter();
    app.perfFreq = (double)SDL_GetPerformanceFrequency();

#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop_arg(tickFrame, &app, 0, 1);
#else
    while (app.running) {
        tickFrame(&app);
    }

    if (!app.wavPath.empty()) writeWav(app.wavPath, app.wavData, 44100);
    if (app.audioReady) app.audio.destroy();
    app.hud.destroy();
    app.particles.destroy();
    app.renderer.destroy();
    app.skaterModel.destroy();
    app.living.destroy();
    app.world.destroy();
    models::releaseTextures();
    app.mats.destroy();
    SDL_GL_DeleteContext(app.ctx);
    SDL_DestroyWindow(app.win);
    SDL_Quit();
#endif

    return 0;
}
