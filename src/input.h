// Unified 3-scheme input manager: Dual-Stick Gamepad (SDL_GameController),
// Mouse board control (captured pointer, flick gestures), and Keyboard.
// Cleanly separates continuous held state from one-shot edge triggers so 120Hz
// physics substeps never duplicate or drop inputs.
#pragma once
#include <SDL.h>
#include "math3d.h"
#include "settings.h"

struct InputState {
    // Continuous ground / air / walk movement
    float steer = 0.0f;             // -1 = left, +1 = right (matches math3d.h yaw+)
    float moveY = 0.0f;             // -1 = back/brake, +1 = forward/push
    bool pushHeld = false;
    bool brakeHeld = false;
    bool pumpHeld = false;
    bool sprintHeld = false;
    bool skitchHeld = false;        // Shift / E on ground (or LT/RT/RB) -> skitch behind moving car

    // Crouch / ollie / nollie
    bool crouchHeld = false;
    bool nollieMod = false;
    bool darkcatchHeld = false;

    // Grabs & manual / grind tilt
    bool grabLeftHeld = false;      // Q / LT / LMB in air
    bool grabRightHeld = false;     // E / RT / RMB in air
    Vec2 grabDir{0.0f, 0.0f};       // directional tweak for 15 Skate 3 grabs
    bool manualBackHeld = false;    // Z (tail manual / 5-0)
    bool manualFrontHeld = false;   // X (nose manual / nosegrind)
    bool powerslideHeld = false;    // S + carve, or R + steer on ground

    // Flick-It virtual stick input (-1..+1, +Y = up/nose, -Y = down/tail, +X = right)
    Vec2 rightStick{0.0f, 0.0f};
    bool rightStickActive = false;
    // Mouse board control: every motion event of the frame in stick units, so a fast flick
    // keeps its true path even at low frame rates
    static constexpr int MAX_MOUSE_SAMPLES = 32;
    struct MouseSample { Vec2 d{0.0f, 0.0f}; int events = 0; };
    MouseSample mouseSamples[MAX_MOUSE_SAMPLES];
    int  mouseSampleCount = 0;
    void addMouseSample(Vec2 d) {
        if (mouseSampleCount == MAX_MOUSE_SAMPLES) {
            // High polling rate: merge neighbours, weighted so timing stays correct
            for (int i = 0; i < MAX_MOUSE_SAMPLES / 2; i++) {
                mouseSamples[i].d = mouseSamples[2 * i].d + mouseSamples[2 * i + 1].d;
                mouseSamples[i].events = mouseSamples[2 * i].events + mouseSamples[2 * i + 1].events;
            }
            mouseSampleCount = MAX_MOUSE_SAMPLES / 2;
        }
        mouseSamples[mouseSampleCount++] = MouseSample{d, 1};
    }
    bool mouseFlickHeld = false;    // mouse currently drives the board
    bool pointerLocked = false;

    // Camera orbit (when in CAM_ORBIT or middle/right drag)
    Vec2 orbitDelta{0.0f, 0.0f};
    float zoomDelta = 0.0f;

    // Hall of Meat bail pose holds & mid-air torque
    int bailPoseSelect = 0;         // 0=none, 1=torpedo, 2=cannonball, 3=spread, 4=judo
    Vec2 bailAirTorque{0.0f, 0.0f}; // x = roll/yaw torque (A/D), y = pitch torque (W/S)

    // ---- One-shot edge triggers (consumed after 1st physics substep) ----
    bool pushTap = false;
    bool mongoPushTap = false;
    bool popPressed = false;        // Space / quick pop / exit grind / stand up
    bool crouchReleased = false;
    bool hippieJumpPressed = false;
    bool revertPressed = false;     // R on ground/landing
    bool bodyVarialPressed = false; // R in air
    bool footplantPressed = false;  // F in air near wall/lip
    bool offBoardPressed = false;   // F on ground/walk or Y on gamepad
    bool manualBailPressed = false; // Backspace or Ctrl+B -> instant Hall of Meat dive

    // Keyboard 8-way trick press (dirX in {-1,0,+1}, dirY in {-1,0,+1}, +Y = Up)
    bool kbTrickPressed = false;
    int kbTrickX = 0;
    int kbTrickY = 0;
    bool kbTrickDoubleTap = false;

    // V3 Skate 3 cinematic Slow-Mo & Live Object Dropper one-shots
    bool slowMoTogglePressed = false;  // C -> 0.35x cinematic slow-mo toggle
    bool dropperTogglePressed = false; // J -> toggle Skate 3 Object Dropper
    bool dropperPlacePressed = false;  // Enter -> place previewed prop
    bool dropperClearPressed = false;  // X (in dropper) -> clear dropped props
    bool lmbClickPressed = false;      // LMB press -> place prop when dropper active
    int  dropperCycleDir = 0;          // [ (-1) / ] (+1) -> cycle dropper prop kind

    // System / meta one-shots
    bool setMarkerPressed = false;  // M / D-Pad Up
    bool goMarkerPressed = false;   // T / D-Pad Down
    bool camTogglePressed = false;  // V / Back
    bool outfitCyclePressed = false;// O
    bool deckCyclePressed = false;  // K
    bool todCyclePressed = false;   // L
    bool stanceTogglePressed = false;// G / R3
    bool guideTogglePressed = false;// Tab / H
    bool menuTogglePressed = false; // Esc / P (when unlocked) / Gamepad Start
    bool muteTogglePressed = false; // U
    bool radioCyclePressed = false; // N -> cycle Skate 3 radio stations
    int quickWarp = 0;              // 0=none, 1..10 = Port Carverton Districts 1..10 (keys 1-9, 0)
    bool quitPressed = false;
};

enum MouseMode {
    MOUSE_BOARD = 0,   // mouse = board / flicks, RMB = look
    MOUSE_AIR,         // mouse = board, LMB / RMB = left / right hand grab
    MOUSE_LOOK         // mouse = camera (on foot, bail, orbit camera)
};

class InputManager {
public:
    void init();
    void shutdown();

    void applySettings(const GameplaySettings& gs);
    void clearTransientState();
    bool consumeLatchedMenuToggle();
    bool consumeLatchedGuideToggle();

    void handleEvent(const SDL_Event& ev, int winW, int winH);
    // Call once per render frame before physics substeps.
    void pollFrame(float dt, MouseMode mouseMode);
    // Call right after the first physics substep to clear edge triggers.
    void consumeOneShots();

    // Optional deterministic override for automated headless physics tests
    void setSyntheticInput(const InputState& st, bool enabled) {
        m_useSynthetic = enabled;
        m_synthetic = st;
    }

    const InputState& state() const { return m_st; }
    bool isPointerLocked() const { return m_pointerLocked; }
    void setPointerLock(bool lock);
    bool synthetic() const { return m_useSynthetic; }
    bool consumeFocusLost() { bool v = m_focusLost; m_focusLost = false; return v; }

private:
    static constexpr float TOGGLE_DEBOUNCE_SEC = 0.18f;

    void openFirstController();
    void closeController();
    void registerKbTrickDir(int dx, int dy);
    bool acceptDiscreteKey(SDL_Scancode sc);

    InputState m_st;
    SDL_GameController* m_pad = nullptr;
    SDL_JoystickID m_padId = -1;

    // Settings-driven sensitivity & deadzone
    float m_mouseSensitivity = 1.0f;
    float m_lookSensitivity  = 1.0f;
    float m_gamepadDeadzone  = 0.14f;
    bool  m_invertOrbitY     = false;

    bool m_pointerLocked = false;
    bool m_lmbDown = false;
    bool m_rmbDown = false;
    bool m_mmbDown = false;
    bool m_focusLost = false;
    InputState m_mouseEvents;       // only its sample list is used
    Vec2 m_mouseDeltaAcc{0.0f, 0.0f};
    float m_wheelAcc = 0.0f;

    // Per-key release latching & debounce timers (eliminates Emscripten/OS double-fire Bug A!)
    bool  m_keyHeld[SDL_NUM_SCANCODES] = {};
    float m_toggleCooldown[SDL_NUM_SCANCODES] = {};

    // Edge tracking
    bool m_prevCrouch = false;
    bool m_prevPadA = false;
    bool m_prevPadX = false;
    bool m_prevPadY = false;
    bool m_prevPadBack = false;
    bool m_prevPadStart = false;
    bool m_prevPadDUp = false;
    bool m_prevPadDDown = false;
    bool m_prevPadR3 = false;
    bool m_prevPadRB = false;
    bool m_prevPadLT = false;
    bool m_prevPadRT = false;

    // Double-tap tracker for keyboard double flips (kick/heel/shuvit)
    float m_time = 0.0f;
    float m_lastTrickTapTime = -10.0f;
    int m_lastTrickTapX = 0;
    int m_lastTrickTapY = 0;

    // Pending event-driven one-shots latched between pollFrame calls
    InputState m_latched;

    // Optional deterministic override for automated physics verification
    bool m_useSynthetic = false;
    InputState m_synthetic;
};
