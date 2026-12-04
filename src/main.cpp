// Halvern Bay Sessions: a 3D skateboarding sim inspired by the feel of Skate 3.
// SDL2 + OpenGL 3.3 core, procedural everything, no external assets.
#include <SDL2/SDL.h>
#include <GL/glew.h>
#include <cstdio>
#include <cmath>
#include <vector>
#include "math3d.h"
#include "glcore.h"
#include "shaders.h"
#include "texgen.h"
#include "geom.h"
#include "world.h"
#include "game.h"
#include "vfont.h"
#include "hud.h"
#include "gfx_settings.h"
#include "audio.h"
#include "camera.h"

// Audio output: the SDL callback mixes the synth. main() changes the synth only while
// holding SDL_LockAudioDevice, so the callback never sees a half-updated state.
struct AudioOut {
    Synth synth;
    int rate = 48000;
};
static void audioCallback(void* user, Uint8* stream, int len) {
    AudioOut* a = static_cast<AudioOut*>(user);
    a->synth.mix(reinterpret_cast<float*>(stream), len / (int)sizeof(float), a->rate);
}

// View frustum from a view-projection matrix (Gribb/Hartmann), used to skip static chunks.
struct Frustum {
    float pl[6][4];
    void set(const Mat4& m) {
        auto row = [&](int r, float* o) { for (int c = 0; c < 4; c++) o[c] = m.m[c * 4 + r]; };
        float r0[4], r1[4], r2[4], r3[4];
        row(0, r0); row(1, r1); row(2, r2); row(3, r3);
        for (int i = 0; i < 6; i++) {
            const float* r = (i < 2) ? r0 : (i < 4 ? r1 : r2);
            float sg = (i % 2 == 0) ? 1.f : -1.f;
            for (int c = 0; c < 4; c++) pl[i][c] = r3[c] + sg * r[c];
            float l = std::sqrt(pl[i][0] * pl[i][0] + pl[i][1] * pl[i][1] + pl[i][2] * pl[i][2]);
            if (l > 1e-6f) for (int c = 0; c < 4; c++) pl[i][c] /= l;
        }
    }
    bool visible(const Vec3& c, float r) const {
        for (int i = 0; i < 6; i++)
            if (pl[i][0] * c.x + pl[i][1] * c.y + pl[i][2] * c.z + pl[i][3] < -r) return false;
        return true;
    }
};

int main(int argc, char** argv) {
    bool fullscreen = false;
    for (int i = 1; i < argc; i++)
        if (std::string(argv[i]) == "--fullscreen") fullscreen = true;

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    int W = 1440, H = 810;
    SDL_Window* win = SDL_CreateWindow("Halvern Bay Sessions",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, W, H,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | (fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
    if (!win) { fprintf(stderr, "window: %s\n", SDL_GetError()); return 1; }
    SDL_GLContext ctx = SDL_GL_CreateContext(win);
    SDL_GL_SetSwapInterval(1);
    glewExperimental = GL_TRUE;
    if (glewInit() != GLEW_OK) { fprintf(stderr, "glew init failed\n"); return 1; }
    glGetError();

    // sound: 48 kHz mono float, 512 frames; without a device the game runs silently
    AudioOut audio;
    SDL_AudioDeviceID audioDev = 0;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
        SDL_AudioSpec want{}, have{};
        want.freq = 48000;
        want.format = AUDIO_F32SYS;
        want.channels = 1;
        want.samples = 512;
        want.callback = audioCallback;
        want.userdata = &audio;
        audioDev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
        if (audioDev) {
            audio.rate = have.freq;
            SDL_PauseAudioDevice(audioDev, 0);
        }
    }
    if (!audioDev) fprintf(stderr, "warning: no audio device (%s), continuing without sound\n", SDL_GetError());

    Shader lit, depth, sky, bright, blur, comp, fxaaSh, line, point;
    if (!lit.compile(LIT_VS, LIT_FS)) return 1;
    if (!depth.compile(DEPTH_VS, DEPTH_FS)) return 1;
    if (!sky.compile(SKY_VS, SKY_FS)) return 1;
    if (!bright.compile(FSQ_VS, BRIGHT_FS)) return 1;
    if (!blur.compile(FSQ_VS, BLUR_FS)) return 1;
    if (!comp.compile(FSQ_VS, COMPOSITE_FS)) return 1;
    if (!fxaaSh.compile(FSQ_VS, FXAA_FS)) return 1;
    if (!line.compile(LINE_VS, LINE_FS)) return 1;
    if (!point.compile(POINT_VS, POINT_FS)) return 1;

    TexSet tex;
    generateAllTextures(tex);
    Game game;
    game.init(tex);

    // skybox cube
    Mesh skyCube;
    {
        MeshBuilder m;
        m.setColor({1, 1, 1});
        m.box({0, 0, 0}, {1, 1, 1});
        skyCube = m.build();
    }
    // fullscreen triangle
    GLuint fsqVao, fsqVbo;
    {
        float tri[] = {-1, -1, 3, -1, -1, 3};
        glGenVertexArrays(1, &fsqVao);
        glGenBuffers(1, &fsqVbo);
        glBindVertexArray(fsqVao);
        glBindBuffer(GL_ARRAY_BUFFER, fsqVbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(tri), tri, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glBindVertexArray(0);
    }
    auto drawFSQ = [&] {
        glBindVertexArray(fsqVao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindVertexArray(0);
    };

    GfxSettings gfx;
    FBO shadowFbo, sceneFbo, bloomA, bloomB, bloomC, bloomD, ldrFbo;
    int shadowSize = gfx.shadowMapSize();
    shadowFbo.create(shadowSize, shadowSize, true, false);
    auto makeTargets = [&] {
        sceneFbo.create(W, H, false, true);
        ldrFbo.create(W, H, false, false);
        bloomA.create(std::max(W / 4, 1), std::max(H / 4, 1), false, true);
        bloomB.create(std::max(W / 4, 1), std::max(H / 4, 1), false, true);
        bloomC.create(std::max(W / 16, 1), std::max(H / 16, 1), false, true);
        bloomD.create(std::max(W / 16, 1), std::max(H / 16, 1), false, true);
    };
    makeTargets();

    LineBatch lb; lb.init();
    SpriteBatch sb; sb.init();
    HUD hud;
    UiState ui;
    ui.audioOk = audioDev != 0;

    // golden hour: sun about 22 degrees above the horizon, warm light, long shadows
    Vec3 sunDir = Vec3(0.72f, 0.38f, 0.46f).normalized(); // direction TO the sun
    const Vec3 sunColor(2.05f, 1.55f, 1.02f);
    const Vec3 fogColor(0.78f, 0.70f, 0.62f);
    const Vec3 fogSun(1.00f, 0.74f, 0.48f);
    const float shadowExtent = 40.f;                       // half size of the shadow box (m)
    Vec3 camPos = game.s.pos + Vec3(-3, 1, 0);
    Vec3 camTarget = game.s.pos;
    float camRoll = 0;
    float camYaw = game.s.yaw;
    float camFov = 82.f;
    float camDip = 0;
    bool prevF[4] = {false, false, false, false}, prevH = false;

    Input in;
    bool prevJump = false, prevSet = false, prevGo = false, prevNext = false;
    // gamepad buttons for the menus (edge triggered)
    bool prevPadA = false, prevPadB = false, prevPadBack = false, prevPadStart = false;
    bool prevPadUp = false, prevPadDown = false;
    // Spot Builder keys and pad buttons (edge triggered): B toggle, R rotate, X / Delete
    // clear, Backspace undo, Left / Right object; pad DPAD LEFT toggle, LB / RB object,
    // Y rotate, X undo (A place, B leave and BACK clear use the menu edges)
    const SDL_Scancode buildKey[7] = {SDL_SCANCODE_B, SDL_SCANCODE_R, SDL_SCANCODE_X, SDL_SCANCODE_DELETE,
                                      SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT};
    bool prevBuildKey[7] = {false, false, false, false, false, false, false};
    bool prevPadDLeft = false, prevPadLB = false, prevPadRB = false, prevPadX = false, prevPadY = false;
    // REPLAY EDITOR keys (edge triggered): C camera, Home start (R / Esc leave, Space play)
    bool prevReplayC = false, prevReplayHome = false;
    // replay camera (the live camera above stays untouched, so play resumes with it)
    Vec3 rcPos = camPos, rcTarget = camTarget;
    float rcFov = 82.f, rcDistort = 0.04f;
    bool rcSnap = true;                      // jump to the new camera spot (clip start, camera change)
    // gamepad: first connected controller, reopened on hot-plug
    SDL_GameController* pad = nullptr;
    auto openPad = [&] {
        if (pad) return;
        for (int i = 0; i < SDL_NumJoysticks(); i++)
            if (SDL_IsGameController(i) && (pad = SDL_GameControllerOpen(i)) != nullptr) break;
    };
    openPad();
    // mouse virtual right stick (right mouse button held, relative motion)
    float mouseX = 0, mouseY = 0;
    bool prevRmb = false;
    // keyboard virtual right stick: arrows, the most recently pressed key wins,
    // two keys pressed within 80 ms of each other make a diagonal
    const SDL_Scancode arrowKey[4] = {SDL_SCANCODE_UP, SDL_SCANCODE_RIGHT, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT};
    const float arrowDir[4][2] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}};
    float arrowAge[4] = {1e9f, 1e9f, 1e9f, 1e9f};
    bool arrowPrev[4] = {false, false, false, false};
    bool running = true;
    Uint64 last = SDL_GetPerformanceCounter();
    double perfFreq = (double)SDL_GetPerformanceFrequency();
    float timeAcc = 0;

    while (running) {
        Uint64 now = SDL_GetPerformanceCounter();
        float frameDt = (float)((now - last) / perfFreq);
        last = now;
        if (frameDt > 0.05f) frameDt = 0.05f;
        timeAcc += frameDt;

        SDL_Event ev;
        // menu keys of this frame (key-down events; arrows may auto-repeat for scrolling)
        bool kEsc = false, kTab = false, kEnter = false, kUp = false, kDown = false;
        bool kPause = false, kMute = false;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) running = false;
            if (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_RESIZED) {
                W = ev.window.data1; H = ev.window.data2;
                makeTargets();
            }
            if (ev.type == SDL_KEYDOWN) {
                int sym = ev.key.keysym.sym;
                bool first = ev.key.repeat == 0;
                if (sym == SDLK_ESCAPE && first) kEsc = true;
                if (sym == SDLK_TAB && first) kTab = true;
                if ((sym == SDLK_RETURN || sym == SDLK_KP_ENTER) && first) kEnter = true;
                if (sym == SDLK_p && first) kPause = true;
                if (sym == SDLK_k && first) kMute = true;
                if (sym == SDLK_UP) kUp = true;
                if (sym == SDLK_DOWN) kDown = true;
            }
            if (ev.type == SDL_CONTROLLERDEVICEADDED) openPad();
            if (ev.type == SDL_CONTROLLERDEVICEREMOVED && pad && !SDL_GameControllerGetAttached(pad)) {
                SDL_GameControllerClose(pad);
                pad = nullptr;
                openPad();
            }
        }
        const Uint8* k = SDL_GetKeyboardState(nullptr);
        // ---- sticks: keyboard, mouse and gamepad, the source with the largest deflection wins ----
        auto pick = [](float& x, float& y, float cx, float cy) {
            if (cx * cx + cy * cy > x * x + y * y) { x = cx; y = cy; }
        };
        float lsX = (k[SDL_SCANCODE_D] ? 1.f : 0.f) - (k[SDL_SCANCODE_A] ? 1.f : 0.f);
        float lsY = (k[SDL_SCANCODE_W] ? 1.f : 0.f) - (k[SDL_SCANCODE_S] ? 1.f : 0.f);
        float rsX = 0, rsY = 0;
        {
            int newest = -1;
            for (int a = 0; a < 4; a++) {
                bool down = k[arrowKey[a]] != 0;
                arrowAge[a] = down ? (arrowPrev[a] ? arrowAge[a] + frameDt : 0.f) : 1e9f;
                arrowPrev[a] = down;
                if (down && (newest < 0 || arrowAge[a] < arrowAge[newest])) newest = a;
            }
            if (newest >= 0) {
                rsX = arrowDir[newest][0]; rsY = arrowDir[newest][1];
                for (int a = 0; a < 4; a++) {
                    bool perpendicular = (a % 2) != (newest % 2);
                    if (a != newest && perpendicular && arrowAge[a] < 1e8f &&
                        std::abs(arrowAge[a] - arrowAge[newest]) < 0.08f) {
                        rsX += arrowDir[a][0]; rsY += arrowDir[a][1];
                    }
                }
                float l = std::sqrt(rsX * rsX + rsY * rsY);
                rsX /= l; rsY /= l;
                // Shift: half deflection, so Shift + Down holds a manual, Shift + Up a nose manual
                if (k[SDL_SCANCODE_LSHIFT] || k[SDL_SCANCODE_RSHIFT]) { rsX *= 0.5f; rsY *= 0.5f; }
            }
        }
        {
            int mdx = 0, mdy = 0;
            bool rmb = (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_RMASK) != 0;
            if (rmb != prevRmb) SDL_SetRelativeMouseMode(rmb ? SDL_TRUE : SDL_FALSE);
            prevRmb = rmb;
            SDL_GetRelativeMouseState(&mdx, &mdy);   // always read so motion does not pile up
            if (rmb) {
                mouseX += mdx * 0.012f;
                mouseY -= mdy * 0.012f;                // mouse toward you = stick back
                float l = std::sqrt(mouseX * mouseX + mouseY * mouseY);
                if (l > 1.f) { mouseX /= l; mouseY /= l; }
            }
            // spring back to the centre: slowly while dragging, fast once released
            float spring = !rmb ? 30.f : (mdx == 0 && mdy == 0 ? 6.f : 0.f);
            float decay = std::exp(-spring * frameDt);
            mouseX *= decay; mouseY *= decay;
            pick(rsX, rsY, mouseX, mouseY);
        }
        bool padPush = false, padBrake = false, padGrabL = false, padGrabR = false;
        bool padSet = false, padGo = false, padNext = false;
        bool padA = false, padB = false, padBack = false, padStart = false, padUp = false, padDown = false;
        bool padDLeft = false, padLB = false, padRB = false, padX = false, padY = false;
        if (pad) {
            auto axis = [&](SDL_GameControllerAxis a) { return SDL_GameControllerGetAxis(pad, a) / 32767.f; };
            auto btn = [&](SDL_GameControllerButton b) { return SDL_GameControllerGetButton(pad, b) != 0; };
            float px = axis(SDL_CONTROLLER_AXIS_LEFTX), py = -axis(SDL_CONTROLLER_AXIS_LEFTY);
            if (px * px + py * py < 0.15f * 0.15f) px = py = 0;     // left stick deadzone
            pick(lsX, lsY, px, py);
            pick(rsX, rsY, axis(SDL_CONTROLLER_AXIS_RIGHTX), -axis(SDL_CONTROLLER_AXIS_RIGHTY));
            padGrabL = axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 0.5f;
            padGrabR = axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 0.5f;
            padPush = btn(SDL_CONTROLLER_BUTTON_A) || btn(SDL_CONTROLLER_BUTTON_X);
            padBrake = btn(SDL_CONTROLLER_BUTTON_B);
            padGo = btn(SDL_CONTROLLER_BUTTON_Y);
            padSet = btn(SDL_CONTROLLER_BUTTON_DPAD_DOWN);
            padNext = btn(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
            padA = btn(SDL_CONTROLLER_BUTTON_A);
            padB = btn(SDL_CONTROLLER_BUTTON_B);
            padBack = btn(SDL_CONTROLLER_BUTTON_BACK);
            padStart = btn(SDL_CONTROLLER_BUTTON_START);
            padUp = btn(SDL_CONTROLLER_BUTTON_DPAD_UP);
            padDown = padSet;
            padDLeft = btn(SDL_CONTROLLER_BUTTON_DPAD_LEFT);
            padLB = btn(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
            padRB = btn(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
            padX = btn(SDL_CONTROLLER_BUTTON_X);
            padY = padGo;
        }
        in.lsX = clampf(lsX, -1.f, 1.f); in.lsY = clampf(lsY, -1.f, 1.f);
        in.rsX = clampf(rsX, -1.f, 1.f); in.rsY = clampf(rsY, -1.f, 1.f);
        in.push = k[SDL_SCANCODE_W] || padPush;
        in.brake = k[SDL_SCANCODE_S] || padBrake;
        in.left = in.right = false;                    // carve comes from lsX
        in.crouch = k[SDL_SCANCODE_LCTRL] || k[SDL_SCANCODE_RCTRL] || k[SDL_SCANCODE_C];
        in.jump = k[SDL_SCANCODE_SPACE];
        in.grabL = k[SDL_SCANCODE_Q] || padGrabL;
        in.grabR = k[SDL_SCANCODE_E] || padGrabR;
        in.grab[0] = in.grab[1] = false;
        in.grab[2] = k[SDL_SCANCODE_F];
        in.grab[3] = k[SDL_SCANCODE_G];
        bool setNow = k[SDL_SCANCODE_M] || padSet;
        bool goNow = k[SDL_SCANCODE_T] || padGo;
        bool nextNow = k[SDL_SCANCODE_N] || padNext;
        in.setMarker = setNow && !prevSet;
        in.goMarker = goNow && !prevGo;
        in.nextSpot = nextNow && !prevNext;
        prevSet = setNow; prevGo = goNow; prevNext = nextNow;
        bool jumpNow = in.jump;
        in.jump = in.jump && !prevJump;
        prevJump = jumpNow;

        // graphics toggles (edge triggered): F1 shadows, F2 bloom, F3 FXAA, F4 motion blur, H help
        {
            bool nowF[4] = {k[SDL_SCANCODE_F1] != 0, k[SDL_SCANCODE_F2] != 0,
                            k[SDL_SCANCODE_F3] != 0, k[SDL_SCANCODE_F4] != 0};
            bool nowH = k[SDL_SCANCODE_H] != 0;
            if (nowF[0] && !prevF[0]) {
                gfx.shadows = (gfx.shadows + 1) % 3;
                int ns = gfx.shadowMapSize();
                if (ns != shadowSize) { shadowSize = ns; shadowFbo.create(ns, ns, true, false); }
            }
            if (nowF[1] && !prevF[1]) gfx.bloom = !gfx.bloom;
            if (nowF[2] && !prevF[2]) gfx.fxaa = !gfx.fxaa;
            if (nowF[3] && !prevF[3]) gfx.motionBlur = !gfx.motionBlur;
            if (nowH && !prevH) gfx.showHelp = !gfx.showHelp;
            for (int i = 0; i < 4; i++) prevF[i] = nowF[i];
            prevH = nowH;
        }

        // ---- menus: Tab / Back session menu, Esc / P / Start pause, K mute ----
        float blipPitch = 0;                     // UI sound of this frame, 0 = none
        {
            bool eA = padA && !prevPadA, eB = padB && !prevPadB;
            bool eBack = padBack && !prevPadBack, eStart = padStart && !prevPadStart;
            bool eUp = padUp && !prevPadUp, eDown = padDown && !prevPadDown;
            prevPadA = padA; prevPadB = padB; prevPadBack = padBack; prevPadStart = padStart;
            prevPadUp = padUp; prevPadDown = padDown;
            bool up = kUp || eUp, down = kDown || eDown, ok = kEnter || eA, back = kEsc || eB;
            bool session = kTab || eBack, pauseKey = kPause || eStart;
            bool eKey[7];
            for (int i = 0; i < 7; i++) {
                bool now = k[buildKey[i]] != 0;
                eKey[i] = now && !prevBuildKey[i];
                prevBuildKey[i] = now;
            }
            bool eDLeft = padDLeft && !prevPadDLeft, eLB = padLB && !prevPadLB, eRB = padRB && !prevPadRB;
            bool eX = padX && !prevPadX, eY = padY && !prevPadY;
            prevPadDLeft = padDLeft; prevPadLB = padLB; prevPadRB = padRB; prevPadX = padX; prevPadY = padY;
            bool buildToggle = eKey[0] || eDLeft;
            bool nowC = k[SDL_SCANCODE_C] != 0, nowHome = k[SDL_SCANCODE_HOME] != 0;
            bool eC = nowC && !prevReplayC, eHome = nowHome && !prevReplayHome;
            prevReplayC = nowC; prevReplayHome = nowHome;
            if (kMute) { ui.muted = !ui.muted; blipPitch = 1.f; }
            switch (ui.mode) {
            case UI_PLAY:
                if (kEsc || pauseKey) { ui.mode = UI_PAUSE; ui.sel = 0; blipPitch = 1.f; }
                else if (session) { ui.openSession(game); blipPitch = 1.f; }
                else if (buildToggle) {
                    if (game.enterBuilder()) { ui.mode = UI_BUILD; blipPitch = 1.f; }
                    else blipPitch = 0.75f;
                }
                else if (eKey[1] || eLB) {                // R / LB: REPLAY EDITOR
                    if (ui.openReplay(game)) { rcSnap = true; blipPitch = 1.f; }
                    else blipPitch = 0.75f;
                }
                break;
            case UI_REPLAY:
                if (eKey[1] || back) { game.exitReplay(); ui.mode = UI_PLAY; blipPitch = 0.75f; }
                else if (pauseKey) { game.exitReplay(); ui.mode = UI_PAUSE; ui.sel = 0; blipPitch = 1.f; }
                else {
                    if (in.jump || ok) { game.replayTogglePlay(); blipPitch = 1.f; }
                    if (up) { game.replaySpeedStep(1); blipPitch = 1.f; }
                    if (down) { game.replaySpeedStep(-1); blipPitch = 1.f; }
                    if (eC || eY) { ui.cycleReplayCam(game); rcSnap = true; blipPitch = 1.f; }
                    if (eHome || eX) {
                        game.replaySeek(game.replay.startTime());
                        if (ui.replayCam == RC_TRIPOD) ui.placeTripod(game);
                        rcSnap = true; blipPitch = 1.f;
                    }
                }
                break;
            case UI_BUILD:
                if (buildToggle || back) { game.exitBuilder(); ui.mode = UI_PLAY; blipPitch = 0.75f; }
                else if (pauseKey) { game.exitBuilder(); ui.mode = UI_PAUSE; ui.sel = 0; blipPitch = 1.f; }
                else {
                    if (eKey[5] || eLB) { game.cycleDropType(-1); blipPitch = 1.f; }
                    if (eKey[6] || eRB) { game.cycleDropType(1); blipPitch = 1.f; }
                    if (eKey[1] || eY) { game.rotateDrop(); blipPitch = 1.f; }
                    if (ok) blipPitch = game.placeDrop() ? 1.5f : 0.6f;
                    if (eKey[4] || eX) blipPitch = game.undoDrop() ? 0.9f : 0.6f;
                    if (eKey[2] || eKey[3] || eBack) blipPitch = game.requestClear() ? 0.75f : 1.f;
                }
                break;
            case UI_SESSION: {
                int n = (int)ui.order.size();
                if (up) { ui.move(-1, n); blipPitch = 1.f; }
                if (down) { ui.move(1, n); blipPitch = 1.f; }
                if (ok && ui.sel < n) {
                    game.startChallenge(ui.order[ui.sel]);
                    ui.mode = UI_PLAY;
                    blipPitch = 1.5f;
                } else if (back) {
                    // Esc / B aborts a running challenge first, otherwise closes the menu
                    if (game.challenges.running()) game.abortChallenge();
                    else ui.mode = UI_PLAY;
                    blipPitch = 0.75f;
                } else if (session) {
                    ui.mode = UI_PLAY; blipPitch = 0.75f;
                } else if (pauseKey) {
                    ui.mode = UI_PAUSE; ui.sel = 0; blipPitch = 1.f;
                }
                break;
            }
            case UI_PAUSE: {
                std::vector<int> items = UiState::pauseItems(game);
                int n = (int)items.size();
                if (ui.sel >= n) ui.sel = 0;
                if (up) { ui.sel = (ui.sel + n - 1) % n; blipPitch = 1.f; }
                if (down) { ui.sel = (ui.sel + 1) % n; blipPitch = 1.f; }
                if (ok) {
                    blipPitch = 1.5f;
                    switch (items[ui.sel]) {
                    case PI_RESUME: ui.mode = UI_PLAY; break;
                    case PI_REPLAY:
                        if (ui.openReplay(game)) rcSnap = true;
                        else { ui.mode = UI_PLAY; blipPitch = 0.75f; }
                        break;
                    case PI_ABORT: game.abortChallenge(); ui.mode = UI_PLAY; break;
                    case PI_HELP: ui.mode = UI_HELP; break;
                    default: running = false; break;          // QUIT
                    }
                } else if (back || pauseKey) {
                    ui.mode = UI_PLAY; blipPitch = 0.75f;
                }
                break;
            }
            case UI_HELP:
                if (back || ok || pauseKey) { ui.mode = UI_PAUSE; blipPitch = 0.75f; }
                break;
            }
        }

        // physics substeps; slow motion scales the simulated time (camera stays on real time).
        // Menus and the pause screen stop the simulation.
        float rem = ui.mode == UI_PLAY ? frameDt * game.timeScale : 0.f;
        if (ui.mode == UI_BUILD) game.aimBuilder(in.lsX, in.lsY, frameDt);   // turn in place, move the preview
        while (rem > 0) {
            float dt = std::min(rem, 1.f / 120.f);
            game.update(in, dt);
            rem -= dt;
        }
        in.setMarker = in.goMarker = in.nextSpot = in.jump = false; // edge triggers consumed
        // REPLAY EDITOR: arrows / left stick scrub (pauses), otherwise the clip plays on
        // real time at the chosen speed
        const bool replayMode = ui.mode == UI_REPLAY;
        if (replayMode) {
            float scrub = (k[SDL_SCANCODE_RIGHT] ? 1.f : 0.f) - (k[SDL_SCANCODE_LEFT] ? 1.f : 0.f);
            if (std::abs(in.lsX) > std::abs(scrub)) scrub = in.lsX;
            if (std::abs(scrub) > 0.15f) game.replayScrub(scrub, frameDt);
            else game.replayAdvance(frameDt);
        }
        // the skater the camera, shadows and effects follow (the replayed one in the replay)
        const Skater& view = game.viewSkater();

        // ---- sound: continuous layers from the skater state, one-shots from the events ----
        if (audioDev) {
            SDL_LockAudioDevice(audioDev);
            Synth& sy = audio.synth;
            // the replay feeds the continuous layers from the replayed skater while it plays
            const Skater& sk = view;
            bool live = ui.mode == UI_PLAY || (replayMode && !game.replayPaused);
            bool rolling = live && (sk.state == S_GROUND || sk.state == S_MANUAL || sk.state == S_WALLRIDE);
            sy.setRoll(rolling ? sk.speed : 0.f, surfaceAt(sk.pos.x, sk.pos.z));
            bool grinding = live && sk.state == S_GRIND && sk.grindEdge >= 0;
            bool rail = replayMode ? game.replayCur.grindRail
                                   : grinding && game.world.edges[sk.grindEdge].rail;
            sy.setGrind(grinding, grinding && rail);
            sy.setSlide(live && sk.state == S_GROUND && sk.powerslide);
            sy.setMuted(ui.muted);
            for (const GameEvent& e : game.events) {
                switch (e.type) {
                case EV_POP: sy.pop(e.value); break;
                case EV_LAND: sy.land(e.value); break;
                case EV_BAIL: sy.bail(e.value); break;
                case EV_GRIND_START: sy.land(3.f); break;          // trucks hit the edge
                case EV_CHALLENGE_DONE: sy.jingle(true); break;
                case EV_CHALLENGE_FAIL: sy.jingle(false); break;
                case EV_CHEER: sy.cheer(); break;
                case EV_PIGEONS: sy.flutter(); break;
                default: break;
                }
            }
            if (blipPitch > 0) sy.blip(blipPitch);
            SDL_UnlockAudioDevice(audioDev);
        }
        game.events.clear();
        if (game.landKick > 0) {                 // landing: camera dips, then recovers
            camDip = std::max(camDip, game.landKick * 0.28f);
            game.landKick = 0;
        }

        // ---------- camera: low "filmer" cam ----------
        camDip = dampf(camDip, 0, 7, frameDt);
        if (!replayMode) {
            // heading lags the skater a bit so carves feel weighty; bail keeps the last heading
            if (game.s.state != S_BAIL) camYaw = dampAngle(camYaw, game.s.dispYaw(), 5.5f, frameDt);
            Vec3 f(std::cos(camYaw), 0, std::sin(camYaw));
            Vec3 rgt(-std::sin(camYaw), 0, std::cos(camYaw));
            float sp = game.s.speed;
            float dist = 2.6f + sp * 0.17f;
            Vec3 pivot = game.s.pos + Vec3(0, 0.8f, 0);
            Vec3 desired = game.s.pos - f * dist + Vec3(0, 0.62f + sp * 0.012f, 0)
                         + rgt * (game.s.lean * 0.5f);
            if (game.s.state == S_AIR) desired.y += 0.12f;
            if (game.s.state == S_WALLRIDE) desired = desired + game.s.wallN * 0.8f + Vec3(0, 0.25f, 0); // step off the wall
            if (game.s.state == S_MANUAL || game.s.powerslide) desired.y -= 0.12f;               // lower filmer angle
            // collision-safe placement (src/camera.cpp): pull in before geometry, keep the
            // minimum distance, stay above ground, fall back to free spots around the pivot
            desired = resolveCamera(game.world, pivot, desired, camPos, game.s.pos.y);
            desired.y -= camDip;
            camPos = dampv(camPos, desired, 7.5f, frameDt);
            // look ahead along the velocity so the camera anticipates the line
            Vec3 ahead(game.s.vel.x, 0, game.s.vel.z);
            Vec3 look = game.s.pos + f * 1.0f + ahead * 0.10f + Vec3(0, 0.68f, 0);
            camTarget = dampv(camTarget, look, 10.f, frameDt);
            camRoll = dampf(camRoll, game.s.lean * 0.05f, 6, frameDt);
        }
        // replay cameras (src/camera.cpp): collision safe, snap on a cut, then smoothed
        if (replayMode) {
            if (ui.followTripod(game)) rcSnap = true;
            ReplayShot shot = replayCamera(game.world, ui.replayCam, view.pos, view.dispYaw(),
                                           game.replayT, ui.tripod, rcPos);
            float rate = ui.replayCam == RC_TRIPOD ? 1e4f : 8.f;
            rcPos = rcSnap ? shot.pos : dampv(rcPos, shot.pos, rate, frameDt);
            rcTarget = rcSnap ? shot.target : dampv(rcTarget, shot.target, 12.f, frameDt);
            rcFov = rcSnap ? shot.fov : dampf(rcFov, shot.fov, 6.f, frameDt);
            rcDistort = shot.distort;
            rcSnap = false;
        } else {
            rcSnap = true;
        }
        // camera shake (frozen sim values: none in the replay)
        float sh = replayMode ? 0.f : game.shake;
        unsigned seedT = (unsigned)(timeAcc * 997) + 1;
        Vec3 shakeOff((randf(seedT) - 0.5f) * sh * 0.25f,
                      (randf(seedT) - 0.5f) * sh * 0.2f,
                      (randf(seedT) - 0.5f) * sh * 0.25f);
        Vec3 camFinal = replayMode ? rcPos : camPos + shakeOff;
        Vec3 camLook = replayMode ? rcTarget : camTarget;

        // matricies
        float fovTarget = 80.f + std::min(game.s.speed * 0.85f, 22.f) + game.fovBoost + camDip * 12.f;
        camFov = dampf(camFov, fovTarget, 4.f, frameDt);
        float fov = (replayMode ? rcFov : camFov) * 3.14159f / 180.f;
        float aspect = (float)W / (float)H;
        Mat4 proj = Mat4::perspective(fov, aspect, 0.08f, 700.f);
        Mat4 viewM = Mat4::lookAt(camFinal, camLook, {0, 1, 0});
        if (!replayMode && std::abs(camRoll) > 0.001f) {
            Vec3 fdir = (camLook - camFinal).normalized();
            viewM = Mat4::rotateAxis(fdir, camRoll) * viewM;
        }
        Mat4 vp = Mat4::mul(proj, viewM);

        // shadow camera: ortho box following the player, snapped to shadow texels so
        // shadow edges do not shimmer while moving
        Mat4 shadowVP;
        Vec3 shLr, shLu, shCs;                 // light-space axes and centre for caster culling
        float texelWorld = 2.f * shadowExtent / (float)shadowSize;
        {
            Vec3 c = view.pos;
            Vec3 lz = sunDir;
            Vec3 lr = Vec3(0, 1, 0).cross(lz).normalized();
            Vec3 lu = lz.cross(lr);
            float cr = std::floor(c.dot(lr) / texelWorld) * texelWorld;
            float cu = std::floor(c.dot(lu) / texelWorld) * texelWorld;
            Vec3 cs = lr * cr + lu * cu + lz * c.dot(lz);
            shLr = lr; shLu = lu; shCs = cs;
            Vec3 eye = cs + sunDir * 70.f;
            Mat4 lv = Mat4::lookAt(eye, cs, {0, 1, 0});
            Mat4 lp = Mat4::ortho(-shadowExtent, shadowExtent, -shadowExtent, shadowExtent, 5, 150);
            shadowVP = Mat4::mul(lp, lv);
        }

        Frustum frustum;
        frustum.set(vp);

        // collect draws
        std::vector<DrawItem> draws;
        for (auto& d : game.world.items) draws.push_back(d);
        game.collectDraws(draws);
        game.drawAmbient(draws, camFinal);       // pedestrians and pigeons near the camera

        // ---------- shadow pass ----------
        glEnable(GL_PROGRAM_POINT_SIZE);
        glEnable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        shadowFbo.bind();
        glClear(GL_DEPTH_BUFFER_BIT);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(2.f, 4.f);
        depth.use();
        for (auto& d : draws) {
            if (gfx.shadows == 0) break;
            if (!d.castShadow) continue;
            if (d.radius > 0.f) {   // only casters that overlap the shadow box (light space xy)
                Vec3 rel = d.center - shCs;
                if (std::abs(rel.dot(shLr)) > shadowExtent + d.radius ||
                    std::abs(rel.dot(shLu)) > shadowExtent + d.radius) continue;
            }
            Mat4 mvp = Mat4::mul(shadowVP, d.model);
            depth.setMat4("uMVP", mvp);
            d.mesh->draw();
        }
        glDisable(GL_POLYGON_OFFSET_FILL);

        // ---------- scene pass ----------
        sceneFbo.bind();
        glClearColor(fogColor.x, fogColor.y, fogColor.z, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        // sky
        glDepthMask(GL_FALSE);
        glDepthFunc(GL_LEQUAL);
        sky.use();
        Mat4 skyM = Mat4::mul(Mat4::translation(camFinal), Mat4::scale({600, 600, 600}));
        sky.setMat4("uMVP", Mat4::mul(vp, skyM));
        sky.setVec3("uSunDir", sunDir);
        sky.setF("uTime", timeAcc);
        sky.setVec3("uFogColor", fogColor);
        sky.setVec3("uFogSun", fogSun);
        skyCube.draw();
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        // lit scene
        lit.use();
        lit.setVec3("uSunDir", sunDir);
        lit.setVec3("uSunColor", sunColor);
        lit.setVec3("uCamPos", camFinal);
        lit.setVec3("uAmbientTop", {0.30f, 0.36f, 0.50f});      // cool sky fill
        lit.setVec3("uAmbientBottom", {0.26f, 0.20f, 0.15f});   // warm ground bounce
        lit.setVec3("uFogColor", fogColor);
        lit.setVec3("uFogSun", fogSun);
        lit.setF("uFogDensity", 0.0035f);   // larger map: see further
        lit.setF("uHeightFog", 0.35f);
        lit.setF("uRim", 0.35f);
        lit.setF("uShadowQuality", (float)gfx.shadows);
        lit.setF("uShadowTexel", 1.f / (float)shadowSize);
        lit.setF("uNormalOffset", texelWorld * 1.5f);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, shadowFbo.tex);
        lit.setI("uShadowMap", 1);
        glActiveTexture(GL_TEXTURE0);
        for (auto& d : draws) {
            if (d.radius > 0.f && !frustum.visible(d.center, d.radius)) continue;
            Mat4 mvp = Mat4::mul(vp, d.model);
            lit.setMat4("uMVP", mvp);
            lit.setMat4("uModel", d.model);
            float nm[9]; d.model.normalMat3(nm);
            lit.setMat3("uNormalMat", nm);
            lit.setMat4("uShadowVP", shadowVP);
            lit.setF("uTexScale", d.mat.texScale);
            lit.setF("uSpecular", d.mat.specular);
            lit.setF("uShininess", d.mat.shininess);
            lit.setF("uAO", d.mat.ao);
            lit.setF("uMetal", d.mat.metal);
            lit.setF("uEmissive", d.mat.emissive);
            bool grimy = d.mat.tex && (d.mat.tex == game.tex.concrete || d.mat.tex == game.tex.concreteBowl ||
                                       d.mat.tex == game.tex.asphalt);
            lit.setF("uGrime", (grimy || d.mat.grime > 0.f) ? 1.f : 0.f);
            if (d.mat.tex) {
                glBindTexture(GL_TEXTURE_2D, d.mat.tex);
                lit.setI("uTex", 0);
                lit.setF("uUseTex", 1.f);
            } else {
                lit.setF("uUseTex", 0.f);
            }
            d.mesh->draw();
        }
        // Spot Builder preview: outline of the candidate, green when it can be placed
        if (ui.mode == UI_BUILD) {
            std::vector<Vec3> segs;
            DropObject cand = game.buildCandidate();
            dropOutline(cand, segs);
            Vec3 c = game.buildProblem() ? Vec3(1.0f, 0.25f, 0.2f) : Vec3(0.3f, 1.0f, 0.45f);
            for (size_t i = 0; i + 1 < segs.size(); i += 2) lb.line(segs[i], segs[i + 1], c, 0.95f);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            line.use();
            line.setMat4("uMVP", vp);
            glLineWidth(2.5f);
            lb.flush();
            glDisable(GL_BLEND);
        }
        // speed lines: streaks around the camera that fade in above ~11 m/s
        {
            float sl = replayMode ? 0.f : smoothstepf(11.f, 22.f, game.s.speed) * 0.35f;
            if (sl > 0.01f) {
                Vec3 cf = (camLook - camFinal).normalized();
                Vec3 cr = cf.cross({0, 1, 0}).normalized();
                Vec3 cu = cr.cross(cf);
                unsigned sd = (unsigned)(timeAcc * 60.f) * 2654435761u + 7u;
                for (int i = 0; i < 26; i++) {
                    float ox = (randf(sd) - 0.5f) * 8.f, oy = (randf(sd) - 0.5f) * 4.5f, oz = 2.5f + randf(sd) * 7.f;
                    if (std::abs(ox) < 1.3f && std::abs(oy) < 0.9f) continue; // keep the centre clear
                    Vec3 p = camFinal + cf * oz + cr * ox + cu * oy;
                    float len = 0.8f + game.s.speed * 0.12f;
                    lb.line(p, p - cf * len, {1.0f, 0.95f, 0.85f}, sl);
                }
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                glDepthMask(GL_FALSE);
                line.use();
                line.setMat4("uMVP", vp);
                glLineWidth(1.5f);
                lb.flush();
                glDepthMask(GL_TRUE);
                glDisable(GL_BLEND);
            }
        }
        // particles
        sb.data.clear();
        if (!replayMode) game.fx.fill(sb);       // live particles do not belong to the clip
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        point.use();
        point.setMat4("uVP", vp);
        sb.flush();
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);

        // ---------- bloom: bright pass, 1/4 res blur, then a 1/16 res wide blur ----------
        glDisable(GL_DEPTH_TEST);
        if (gfx.bloom) {
            bloomA.bind();
            bright.use();
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, sceneFbo.tex);
            bright.setI("uTex", 0);
            drawFSQ();
            for (int i = 0; i < 2; i++) {
                bloomB.bind();
                blur.use();
                glBindTexture(GL_TEXTURE_2D, bloomA.tex);
                blur.setI("uTex", 0);
                blur.setVec2("uDir", 1.f / bloomA.w, 0.f);
                drawFSQ();
                bloomA.bind();
                glBindTexture(GL_TEXTURE_2D, bloomB.tex);
                blur.setVec2("uDir", 0.f, 1.f / bloomB.h);
                drawFSQ();
            }
            // downsample into the wide chain (bilinear fetch from the 1/4 res result)
            bloomC.bind();
            glBindTexture(GL_TEXTURE_2D, bloomA.tex);
            blur.setVec2("uDir", 1.f / bloomA.w, 0.f);
            drawFSQ();
            for (int i = 0; i < 3; i++) {
                bloomD.bind();
                glBindTexture(GL_TEXTURE_2D, bloomC.tex);
                blur.setVec2("uDir", 1.f / bloomC.w, 0.f);
                drawFSQ();
                bloomC.bind();
                glBindTexture(GL_TEXTURE_2D, bloomD.tex);
                blur.setVec2("uDir", 0.f, 1.f / bloomD.h);
                drawFSQ();
            }
        } else {
            bloomA.bind(); glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
            bloomC.bind(); glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
        }

        // ---------- composite (to LDR target when FXAA is on, otherwise straight to screen) ----------
        if (gfx.fxaa) ldrFbo.bind();
        else { glBindFramebuffer(GL_FRAMEBUFFER, 0); glViewport(0, 0, W, H); }
        comp.use();
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, sceneFbo.tex);
        comp.setI("uScene", 0);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, bloomA.tex);
        comp.setI("uBloom", 1);
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, bloomC.tex);
        comp.setI("uBloom2", 2);
        glActiveTexture(GL_TEXTURE0);
        float spN = smoothstepf(6.f, 22.f, view.speed);
        comp.setF("uBloomAmt", gfx.bloom ? 0.55f : 0.f);
        // fisheye feel, more at speed; the replay lens camera raises it to a real fisheye
        comp.setF("uDistort", replayMode ? rcDistort + view.speed * 0.002f : 0.030f + game.s.speed * 0.0025f);
        comp.setF("uVignette", 0.30f + spN * 0.15f);
        comp.setF("uExposure", 1.20f);
        comp.setF("uFlash", replayMode ? 0.f : game.flash * 0.4f);
        comp.setF("uTime", timeAcc);
        comp.setF("uMotionBlur", gfx.motionBlur ? spN * 0.10f : 0.f);
        comp.setF("uCA", 0.0015f + spN * 0.004f + sh * 0.002f);
        comp.setF("uGrain", 0.035f);
        comp.setF("uGrade", 1.0f);
        float tsView = replayMode ? game.replayCur.timeScale : game.timeScale;
        comp.setF("uSlowMo", clampf((1.f - tsView) / 0.55f, 0.f, 1.f));
        drawFSQ();
        if (gfx.fxaa) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, W, H);
            fxaaSh.use();
            glBindTexture(GL_TEXTURE_2D, ldrFbo.tex);
            fxaaSh.setI("uTex", 0);
            fxaaSh.setVec2("uTexel", 1.f / W, 1.f / H);
            drawFSQ();
        }
        glEnable(GL_DEPTH_TEST);

        // ---------- HUD ----------
        Mat4 ortho = Mat4::ortho(0, (float)W, (float)H, 0, -1, 1);
        glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        line.use();
        line.setMat4("uMVP", ortho);
        glLineWidth(2.f);
        hud.draw(lb, game, W, H, gfx, ui);
        lb.flush();
        glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);

        SDL_GL_SwapWindow(win);
    }

    if (audioDev) SDL_CloseAudioDevice(audioDev);
    if (pad) SDL_GameControllerClose(pad);
    SDL_GL_DeleteContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
