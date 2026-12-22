// Unified 3-scheme input manager implementation (Gamepad + Mouse Flick-It + Keyboard).
#include "input.h"
#include <cmath>
#include <cstring>
#include <algorithm>

static float applyRadialDeadzone(float x, float y, float dz, float& outX, float& outY) {
    float len = std::hypot(x, y);
    if (len < dz) {
        outX = 0.0f;
        outY = 0.0f;
        return 0.0f;
    }
    float scaled = clampf((len - dz) / std::max(1.0f - dz, 0.05f), 0.0f, 1.0f);
    outX = (x / len) * scaled;
    outY = (y / len) * scaled;
    return scaled;
}

void InputManager::init() {
    m_st = InputState{};
    m_latched = InputState{};
    m_pointerLocked = false;
    m_lmbDown = m_rmbDown = m_mmbDown = false;
    m_mouseDeltaAcc = {0.0f, 0.0f};
    m_wheelAcc = 0.0f;
    m_time = 0.0f;
    m_lastTrickTapTime = -10.0f;
    m_prevCrouch = false;
    m_prevPadA = m_prevPadX = m_prevPadY = false;
    m_prevPadBack = m_prevPadStart = false;
    m_prevPadDUp = m_prevPadDDown = m_prevPadR3 = false;
    m_prevPadRB = m_prevPadLT = m_prevPadRT = false;
    std::memset(m_keyHeld, 0, sizeof(m_keyHeld));
    std::memset(m_toggleCooldown, 0, sizeof(m_toggleCooldown));
    m_useSynthetic = false;
    m_synthetic = InputState{};
    openFirstController();
}

void InputManager::shutdown() {
    setPointerLock(false);
    closeController();
}

void InputManager::applySettings(const GameplaySettings& gs) {
    m_mouseSensitivity = clampf(gs.mouseSensitivity, 0.3f, 3.0f);
    m_lookSensitivity  = clampf(gs.lookSensitivity,  0.3f, 3.0f);
    m_gamepadDeadzone  = clampf(gs.gamepadDeadzone,  0.05f, 0.35f);
    m_invertOrbitY     = gs.invertOrbitY;
}

void InputManager::clearTransientState() {
    m_latched = InputState{};
    m_mouseDeltaAcc = {0.0f, 0.0f};
    m_mouseEvents.mouseSampleCount = 0;
    m_wheelAcc = 0.0f;
    m_lmbDown = m_rmbDown = m_mmbDown = false;
    m_prevCrouch = false;
    std::memset(m_keyHeld, 0, sizeof(m_keyHeld));
    consumeOneShots();
    m_st.orbitDelta = {0.0f, 0.0f};
    m_st.zoomDelta = 0.0f;
    m_st.mouseSampleCount = 0;
}

bool InputManager::consumeLatchedMenuToggle() {
    bool v = m_latched.menuTogglePressed;
    m_latched.menuTogglePressed = false;
    return v;
}

bool InputManager::consumeLatchedGuideToggle() {
    bool v = m_latched.guideTogglePressed;
    m_latched.guideTogglePressed = false;
    return v;
}

void InputManager::openFirstController() {
    if (m_pad) return;
    int n = SDL_NumJoysticks();
    for (int i = 0; i < n; i++) {
        if (SDL_IsGameController(i)) {
            m_pad = SDL_GameControllerOpen(i);
            if (m_pad) {
                SDL_Joystick* joy = SDL_GameControllerGetJoystick(m_pad);
                m_padId = joy ? SDL_JoystickInstanceID(joy) : -1;
                break;
            }
        }
    }
}

void InputManager::closeController() {
    if (m_pad) {
        SDL_GameControllerClose(m_pad);
        m_pad = nullptr;
        m_padId = -1;
    }
}

void InputManager::setPointerLock(bool lock) {
    if (lock == m_pointerLocked) return;
    m_pointerLocked = lock;
    SDL_SetRelativeMouseMode(lock ? SDL_TRUE : SDL_FALSE);
    // The mode switch can report one large bogus jump: drop whatever is pending
    SDL_GetRelativeMouseState(nullptr, nullptr);
    m_mouseDeltaAcc = {0.0f, 0.0f};
    m_mouseEvents.mouseSampleCount = 0;
}

bool InputManager::acceptDiscreteKey(SDL_Scancode sc) {
    if (sc <= SDL_SCANCODE_UNKNOWN || sc >= SDL_NUM_SCANCODES) return false;
    if (m_keyHeld[sc] || m_toggleCooldown[sc] > 0.0f) return false;
    m_keyHeld[sc] = true;
    m_toggleCooldown[sc] = TOGGLE_DEBOUNCE_SEC;
    return true;
}

void InputManager::registerKbTrickDir(int dx, int dy) {
    m_latched.kbTrickPressed = true;
    m_latched.kbTrickX = dx;
    m_latched.kbTrickY = dy;
    bool sameDir = (dx == m_lastTrickTapX && dy == m_lastTrickTapY);
    m_latched.kbTrickDoubleTap = sameDir && ((m_time - m_lastTrickTapTime) < 0.28f);
    m_lastTrickTapTime = m_latched.kbTrickDoubleTap ? -10.0f : m_time;
    m_lastTrickTapX = dx;
    m_lastTrickTapY = dy;
}

void InputManager::handleEvent(const SDL_Event& ev, int /*winW*/, int /*winH*/) {
    switch (ev.type) {
    case SDL_QUIT:
        m_latched.quitPressed = true;
        break;
    case SDL_WINDOWEVENT:
        if (ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
            ev.window.event == SDL_WINDOWEVENT_LEAVE) {
            // Release stuck held flags on blur, but preserve m_toggleCooldown[]
            // so a blur-induced synthetic repeat cannot double-fire toggles (Bug A).
            std::memset(m_keyHeld, 0, sizeof(m_keyHeld));
            m_lmbDown = m_rmbDown = m_mmbDown = false;
        }
        if (ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST) m_focusLost = true;
        break;
    case SDL_CONTROLLERDEVICEADDED:
        openFirstController();
        break;
    case SDL_CONTROLLERDEVICEREMOVED:
        if (ev.cdevice.which == m_padId) {
            closeController();
            openFirstController();
        }
        break;
    case SDL_MOUSEBUTTONDOWN:
        if (ev.button.button == SDL_BUTTON_LEFT) {
            m_lmbDown = true;
            m_latched.lmbClickPressed = true;
        }
        if (ev.button.button == SDL_BUTTON_RIGHT) m_rmbDown = true;
        if (ev.button.button == SDL_BUTTON_MIDDLE) m_mmbDown = true;
        break;
    case SDL_MOUSEBUTTONUP:
        if (ev.button.button == SDL_BUTTON_LEFT) m_lmbDown = false;
        if (ev.button.button == SDL_BUTTON_RIGHT) m_rmbDown = false;
        if (ev.button.button == SDL_BUTTON_MIDDLE) m_mmbDown = false;
        break;
    case SDL_MOUSEMOTION: {
        Vec2 d{(float)ev.motion.xrel, (float)ev.motion.yrel};
        m_mouseDeltaAcc += d;
        m_mouseEvents.addMouseSample(d);
        break;
    }
    case SDL_MOUSEWHEEL:
        m_wheelAcc += (float)ev.wheel.y;
        break;
    case SDL_KEYUP: {
        SDL_Scancode sc = ev.key.keysym.scancode;
        if (sc == SDL_SCANCODE_UNKNOWN && ev.key.keysym.sym == SDLK_TAB) {
            sc = SDL_SCANCODE_TAB;
        } else if (sc == SDL_SCANCODE_UNKNOWN && ev.key.keysym.sym == SDLK_ESCAPE) {
            sc = SDL_SCANCODE_ESCAPE;
        }
        if (sc > SDL_SCANCODE_UNKNOWN && sc < SDL_NUM_SCANCODES) {
            m_keyHeld[sc] = false;
        }
        break;
    }
    case SDL_KEYDOWN: {
        if (ev.key.repeat) break;
        SDL_Scancode sc = ev.key.keysym.scancode;
        SDL_Keycode sym = ev.key.keysym.sym;
        // Bug C fallback: synthetic browser events where KeyboardEvent.code is empty
        if (sc == SDL_SCANCODE_UNKNOWN && sym == SDLK_TAB) {
            sc = SDL_SCANCODE_TAB;
        } else if (sc == SDL_SCANCODE_UNKNOWN && sym == SDLK_ESCAPE) {
            sc = SDL_SCANCODE_ESCAPE;
        }

        const Uint8* k = SDL_GetKeyboardState(nullptr);
        bool shift = k && (k[SDL_SCANCODE_LSHIFT] || k[SDL_SCANCODE_RSHIFT]);
        bool ctrl  = k && (k[SDL_SCANCODE_LCTRL]  || k[SDL_SCANCODE_RCTRL]);

        if (sc == SDL_SCANCODE_ESCAPE) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.menuTogglePressed = true;
            break;
        } else if (sc == SDL_SCANCODE_P) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.menuTogglePressed = true;
            break;
        } else if (sc == SDL_SCANCODE_SPACE) {
            if (m_keyHeld[sc]) break;
            m_keyHeld[sc] = true;
            if (shift) m_latched.hippieJumpPressed = true;
            else m_latched.popPressed = true;
        } else if (sc == SDL_SCANCODE_W) {
            if (m_keyHeld[sc]) break;
            m_keyHeld[sc] = true;
            m_latched.pushTap = true;
        } else if (sc == SDL_SCANCODE_R) {
            if (m_keyHeld[sc]) break;
            m_keyHeld[sc] = true;
            m_latched.revertPressed = true;
            m_latched.bodyVarialPressed = true;
        } else if (sc == SDL_SCANCODE_F) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.offBoardPressed = true;
            m_latched.footplantPressed = true;
        } else if (sc == SDL_SCANCODE_C) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.slowMoTogglePressed = true;
        } else if (sc == SDL_SCANCODE_J) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.dropperTogglePressed = true;
        } else if (sc == SDL_SCANCODE_LEFTBRACKET) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.dropperCycleDir = -1;
        } else if (sc == SDL_SCANCODE_RIGHTBRACKET) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.dropperCycleDir = 1;
        } else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.dropperPlacePressed = true;
        } else if (sc == SDL_SCANCODE_X) {
            if (acceptDiscreteKey(sc)) {
                m_latched.dropperClearPressed = true;
            }
        } else if (sc == SDL_SCANCODE_BACKSPACE) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.manualBailPressed = true;
        } else if (sc == SDL_SCANCODE_B && ctrl) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.manualBailPressed = true;
        } else if (sc == SDL_SCANCODE_M) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.setMarkerPressed = true;
        } else if (sc == SDL_SCANCODE_T) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.goMarkerPressed = true;
        } else if (sc == SDL_SCANCODE_V) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.camTogglePressed = true;
        } else if (sc == SDL_SCANCODE_O) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.outfitCyclePressed = true;
        } else if (sc == SDL_SCANCODE_K) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.deckCyclePressed = true;
        } else if (sc == SDL_SCANCODE_L) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.todCyclePressed = true;
        } else if (sc == SDL_SCANCODE_G) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.stanceTogglePressed = true;
        } else if (sc == SDL_SCANCODE_TAB || sym == SDLK_TAB || sc == SDL_SCANCODE_H) {
            SDL_Scancode keySc = (sc != SDL_SCANCODE_UNKNOWN) ? sc : SDL_SCANCODE_TAB;
            if (!acceptDiscreteKey(keySc)) break;
            m_latched.guideTogglePressed = true;
        } else if (sc == SDL_SCANCODE_U) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.muteTogglePressed = true;
        } else if (sc == SDL_SCANCODE_N) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.radioCyclePressed = true;
        } else if (sc == SDL_SCANCODE_1) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.quickWarp = 1;
        } else if (sc == SDL_SCANCODE_2) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.quickWarp = 2;
        } else if (sc == SDL_SCANCODE_3) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.quickWarp = 3;
        } else if (sc == SDL_SCANCODE_4) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.quickWarp = 4;
        } else if (sc == SDL_SCANCODE_5) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.quickWarp = 5;
        } else if (sc == SDL_SCANCODE_6) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.quickWarp = 6;
        } else if (sc == SDL_SCANCODE_7) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.quickWarp = 7;
        } else if (sc == SDL_SCANCODE_8) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.quickWarp = 8;
        } else if (sc == SDL_SCANCODE_9) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.quickWarp = 9;
        } else if (sc == SDL_SCANCODE_0) {
            if (!acceptDiscreteKey(sc)) break;
            m_latched.quickWarp = 10;
        }

        // 8-way keyboard flip trick inputs (Arrows + I — J is dedicated to Object Dropper, K/L to Deck/TOD)
        if (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_RIGHT ||
            sc == SDL_SCANCODE_UP   || sc == SDL_SCANCODE_DOWN ||
            sc == SDL_SCANCODE_I) {
            if (m_keyHeld[sc]) break;
            m_keyHeld[sc] = true;
            int dx = ((k && k[SDL_SCANCODE_RIGHT]) || sc == SDL_SCANCODE_RIGHT ? 1 : 0)
                   - ((k && k[SDL_SCANCODE_LEFT])  || sc == SDL_SCANCODE_LEFT  ? 1 : 0);
            int dy = ((k && (k[SDL_SCANCODE_UP] || k[SDL_SCANCODE_I])) || sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_I ? 1 : 0)
                   - ((k && k[SDL_SCANCODE_DOWN]) || sc == SDL_SCANCODE_DOWN ? 1 : 0);
            if (dx != 0 || dy != 0) registerKbTrickDir(dx, dy);
        }
        break;
    }
    default:
        break;
    }
}

void InputManager::pollFrame(float dt, MouseMode mouseMode) {
    m_time += dt;
    for (int i = 0; i < SDL_NUM_SCANCODES; ++i) {
        if (m_toggleCooldown[i] > 0.0f) {
            m_toggleCooldown[i] = std::max(0.0f, m_toggleCooldown[i] - dt);
        }
    }

    if (m_useSynthetic) {
        m_st = m_synthetic;
        // Clear one-shot flags on synthetic template after latching into m_st so edge triggers fire once
        m_synthetic.pushTap = false;
        m_synthetic.mongoPushTap = false;
        m_synthetic.popPressed = false;
        m_synthetic.crouchReleased = false;
        m_synthetic.hippieJumpPressed = false;
        m_synthetic.revertPressed = false;
        m_synthetic.bodyVarialPressed = false;
        m_synthetic.footplantPressed = false;
        m_synthetic.offBoardPressed = false;
        m_synthetic.manualBailPressed = false;
        m_synthetic.kbTrickPressed = false;
        m_synthetic.quickWarp = 0;
        m_synthetic.mouseSampleCount = 0;
        return;
    }

    const Uint8* k = SDL_GetKeyboardState(nullptr);
    auto key = [&](SDL_Scancode sc) { return k && k[sc] != 0; };

    // Start from latched event one-shots
    m_st = m_latched;
    m_latched = InputState{};

    // ---- Keyboard continuous state ----
    float kbSteer = (key(SDL_SCANCODE_D) ? 1.0f : 0.0f) - (key(SDL_SCANCODE_A) ? 1.0f : 0.0f);
    float kbMoveY = (key(SDL_SCANCODE_W) ? 1.0f : 0.0f) - (key(SDL_SCANCODE_S) ? 1.0f : 0.0f);
    bool kbShift  = key(SDL_SCANCODE_LSHIFT) || key(SDL_SCANCODE_RSHIFT);
    bool kbCrouch = key(SDL_SCANCODE_LCTRL) || key(SDL_SCANCODE_RCTRL) || key(SDL_SCANCODE_SPACE);
    bool kbNollie = key(SDL_SCANCODE_LALT) || key(SDL_SCANCODE_RALT);

    m_st.steer = kbSteer;
    m_st.moveY = kbMoveY;
    m_st.pushHeld = key(SDL_SCANCODE_W);
    m_st.brakeHeld = key(SDL_SCANCODE_S);
    m_st.pumpHeld = kbShift;
    m_st.sprintHeld = kbShift;
    m_st.skitchHeld = kbShift || key(SDL_SCANCODE_E);
    m_st.crouchHeld = kbCrouch;
    m_st.nollieMod = kbNollie;
    m_st.darkcatchHeld = key(SDL_SCANCODE_B);

    m_st.grabLeftHeld = key(SDL_SCANCODE_Q);
    m_st.grabRightHeld = key(SDL_SCANCODE_E);
    m_st.manualBackHeld = key(SDL_SCANCODE_Z);
    m_st.manualFrontHeld = key(SDL_SCANCODE_X);

    // Powerslide: S + hard steer, or R held while steering
    m_st.powerslideHeld = (m_st.brakeHeld && std::fabs(kbSteer) > 0.5f) ||
                          (key(SDL_SCANCODE_R) && std::fabs(kbSteer) > 0.5f);

    // Grab tweaks come from the arrow keys (or right stick / mouse); A/D stays free for spinning
    Vec2 gdir{0.0f, 0.0f};
    gdir.x = (key(SDL_SCANCODE_RIGHT) ? 1.0f : 0.0f) - (key(SDL_SCANCODE_LEFT) ? 1.0f : 0.0f);
    gdir.y = (key(SDL_SCANCODE_UP)    ? 1.0f : 0.0f) - (key(SDL_SCANCODE_DOWN) ? 1.0f : 0.0f);
    m_st.grabDir = gdir;

    // Hall of Meat bail pose holds (Q/E/Z/X or Arrows) + WASD mid-air torque
    m_st.bailPoseSelect = 0;
    if (key(SDL_SCANCODE_Q) || key(SDL_SCANCODE_UP))         m_st.bailPoseSelect = 1; // Torpedo
    else if (key(SDL_SCANCODE_E) || key(SDL_SCANCODE_DOWN))  m_st.bailPoseSelect = 2; // Cannonball
    else if (key(SDL_SCANCODE_Z) || key(SDL_SCANCODE_R) || key(SDL_SCANCODE_LEFT))  m_st.bailPoseSelect = 3; // Spread Eagle
    else if (key(SDL_SCANCODE_X) || key(SDL_SCANCODE_F) || key(SDL_SCANCODE_RIGHT)) m_st.bailPoseSelect = 4; // Judo Kick
    m_st.bailAirTorque = {kbSteer, kbMoveY};

    // ---- Mouse: the board on wheels and in the air, the camera on foot ----
    m_st.pointerLocked = m_pointerLocked;
    m_st.zoomDelta = m_wheelAcc;
    m_wheelAcc = 0.0f;

    const float orbitYSign = m_invertOrbitY ? -1.0f : 1.0f;
    const bool airborne = (mouseMode == MOUSE_AIR);
    const bool look = (mouseMode == MOUSE_LOOK) ? (m_pointerLocked || m_lmbDown || m_rmbDown || m_mmbDown)
                                                : (m_mmbDown || (m_rmbDown && !airborne));
    if (look) {
        m_st.orbitDelta = {m_mouseDeltaAcc.x * m_lookSensitivity,
                           m_mouseDeltaAcc.y * m_lookSensitivity * orbitYSign};
    } else if (mouseMode != MOUSE_LOOK && (m_pointerLocked || m_lmbDown)) {
        // Pixels -> virtual stick units (+Y = nose). About 3 cm of travel on an 800 dpi mouse
        // covers pull-back plus flick at sensitivity 1.
        const float unitsPerPixel = m_mouseSensitivity / 210.0f;
        m_st.mouseFlickHeld = true;
        m_st.mouseSampleCount = m_mouseEvents.mouseSampleCount;
        for (int i = 0; i < m_st.mouseSampleCount; i++) {
            m_st.mouseSamples[i] = m_mouseEvents.mouseSamples[i];
            m_st.mouseSamples[i].d = {m_st.mouseSamples[i].d.x * unitsPerPixel,
                                      -m_st.mouseSamples[i].d.y * unitsPerPixel};
        }
    }
    if (m_pointerLocked && mouseMode != MOUSE_LOOK) {
        // The two buttons are the two hands: grab in the air, pump / hold on to cars on the ground
        if (m_lmbDown) {
            m_st.grabLeftHeld = true;
            if (!airborne) { m_st.pumpHeld = true; m_st.skitchHeld = true; }
        }
        if (m_rmbDown) m_st.grabRightHeld = true;
    }
    m_mouseDeltaAcc = {0.0f, 0.0f};
    m_mouseEvents.mouseSampleCount = 0;

    // ---- Gamepad (SDL_GameController — 1:1 EA Skate 3 layout) ----
    if (m_pad) {
        auto axis = [&](SDL_GameControllerAxis a) -> float {
            return clampf(SDL_GameControllerGetAxis(m_pad, a) / 32767.0f, -1.0f, 1.0f);
        };
        auto btn = [&](SDL_GameControllerButton b) -> bool {
            return SDL_GameControllerGetButton(m_pad, b) != 0;
        };

        float lx = 0, ly = 0, rx = 0, ry = 0;
        float lm = applyRadialDeadzone(axis(SDL_CONTROLLER_AXIS_LEFTX),
                                       -axis(SDL_CONTROLLER_AXIS_LEFTY), m_gamepadDeadzone, lx, ly);
        float rm = applyRadialDeadzone(axis(SDL_CONTROLLER_AXIS_RIGHTX),
                                       -axis(SDL_CONTROLLER_AXIS_RIGHTY), m_gamepadDeadzone, rx, ry);
        float lt = axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT);
        float rt = axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT);

        if (lm > 0.01f) {
            m_st.steer = clampf(m_st.steer + lx, -1.0f, 1.0f);
            m_st.moveY = clampf(m_st.moveY + ly, -1.0f, 1.0f);
            m_st.bailAirTorque = {clampf(m_st.bailAirTorque.x + lx, -1.0f, 1.0f),
                                  clampf(m_st.bailAirTorque.y + ly, -1.0f, 1.0f)};
            if (m_st.grabDir.len2() < 0.01f) m_st.grabDir = {lx, ly};
        }
        if (rm > 0.01f) {
            m_st.rightStick = {rx, ry};
            m_st.rightStickActive = true;
            m_st.grabDir = {rx, ry};
        }

        bool padA = btn(SDL_CONTROLLER_BUTTON_A);
        bool padB = btn(SDL_CONTROLLER_BUTTON_B);
        bool padX = btn(SDL_CONTROLLER_BUTTON_X);
        bool padY = btn(SDL_CONTROLLER_BUTTON_Y);
        bool padLB = btn(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
        bool padRB = btn(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
        bool padBack = btn(SDL_CONTROLLER_BUTTON_BACK);
        bool padStart = btn(SDL_CONTROLLER_BUTTON_START);
        bool padDUp = btn(SDL_CONTROLLER_BUTTON_DPAD_UP);
        bool padDDown = btn(SDL_CONTROLLER_BUTTON_DPAD_DOWN);
        bool padL3 = btn(SDL_CONTROLLER_BUTTON_LEFTSTICK);
        bool padR3 = btn(SDL_CONTROLLER_BUTTON_RIGHTSTICK);
        bool padLT = lt > 0.35f;
        bool padRT = rt > 0.35f;

        if (padA) m_st.pushHeld = true;
        if (padA && !m_prevPadA) m_st.pushTap = true;
        if (padX && !m_prevPadX) m_st.mongoPushTap = true;
        if (padA && padX && (!m_prevPadA || !m_prevPadX)) m_st.hippieJumpPressed = true;
        if (padB) m_st.brakeHeld = true;
        if (padB && std::fabs(lx) > 0.55f) m_st.powerslideHeld = true;
        if (padY && !m_prevPadY) m_st.offBoardPressed = true;

        if (padLT) { m_st.grabLeftHeld = true; m_st.pumpHeld = true; m_st.skitchHeld = true; }
        if (padRT) { m_st.grabRightHeld = true; m_st.pumpHeld = true; m_st.skitchHeld = true; }
        if (padRB) { m_st.skitchHeld = true; }
        if ((padLT && !m_prevPadLT) || (padRT && !m_prevPadRT)) {
            m_st.revertPressed = true;
        }
        if (padLB) {
            m_st.darkcatchHeld = true;
            m_st.footplantPressed = true;
        }
        if (padRB && !m_prevPadRB) m_st.bodyVarialPressed = true;
        // Classic Skate 3 manual Hall of Meat launch: LT + RT + L3 + R3
        if (padLT && padRT && padL3 && padR3 && !m_prevPadR3) {
            m_st.manualBailPressed = true;
        }
        if (padBack && !m_prevPadBack) m_st.camTogglePressed = true;
        if (padStart && !m_prevPadStart) m_st.menuTogglePressed = true;
        if (padDUp && !m_prevPadDUp) m_st.setMarkerPressed = true;
        if (padDDown && !m_prevPadDDown) m_st.goMarkerPressed = true;
        if (padR3 && !m_prevPadR3 && !(padLT && padRT && padL3)) m_st.stanceTogglePressed = true;

        if (padY) m_st.bailPoseSelect = 1;
        else if (padA) m_st.bailPoseSelect = 2;
        else if (padB) m_st.bailPoseSelect = 3;
        else if (padX) m_st.bailPoseSelect = 4;

        m_prevPadA = padA;
        m_prevPadX = padX;
        m_prevPadY = padY;
        m_prevPadBack = padBack;
        m_prevPadStart = padStart;
        m_prevPadDUp = padDUp;
        m_prevPadDDown = padDDown;
        m_prevPadR3 = padR3;
        m_prevPadRB = padRB;
        m_prevPadLT = padLT;
        m_prevPadRT = padRT;
    }

    // Crouch release detection (keyboard crouch)
    if (m_prevCrouch && !m_st.crouchHeld) {
        m_st.crouchReleased = true;
    }
    m_prevCrouch = m_st.crouchHeld;
}

void InputManager::consumeOneShots() {
    m_st.pushTap = false;
    m_st.mongoPushTap = false;
    m_st.popPressed = false;
    m_st.crouchReleased = false;
    m_st.hippieJumpPressed = false;
    m_st.revertPressed = false;
    m_st.bodyVarialPressed = false;
    m_st.footplantPressed = false;
    m_st.offBoardPressed = false;
    m_st.manualBailPressed = false;
    m_st.kbTrickPressed = false;
    m_st.kbTrickX = 0;
    m_st.kbTrickY = 0;
    m_st.kbTrickDoubleTap = false;
    m_st.slowMoTogglePressed = false;
    m_st.dropperTogglePressed = false;
    m_st.dropperPlacePressed = false;
    m_st.dropperClearPressed = false;
    m_st.lmbClickPressed = false;
    m_st.dropperCycleDir = 0;
    m_st.setMarkerPressed = false;
    m_st.goMarkerPressed = false;
    m_st.camTogglePressed = false;
    m_st.outfitCyclePressed = false;
    m_st.deckCyclePressed = false;
    m_st.todCyclePressed = false;
    m_st.stanceTogglePressed = false;
    m_st.guideTogglePressed = false;
    m_st.menuTogglePressed = false;
    m_st.muteTogglePressed = false;
    m_st.radioCyclePressed = false;
    m_st.quickWarp = 0;
    m_st.quitPressed = false;
    m_st.mouseSampleCount = 0;
    // Note: orbitDelta and zoomDelta are per-frame values read by CameraController::update()
    // AFTER the physics substep loop, and are reset on the next pollFrame().
}
