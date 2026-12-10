// EA Skate 3 Core Gameplay & Physics Simulation Orchestrator.
// Zero OpenGL mesh rendering here: emits SkaterRenderState, CameraRenderState,
// HudTelemetry, AudioFrameState (+ AudioEvent queue), and SpriteBatch particles.
#pragma once
#include <SDL.h>
#include "math3d.h"
#include "glcore.h"
#include "skater_pose.h"
#include "settings.h"
#include "world.h"
#include "input.h"
#include "flickit.h"
#include "tricks.h"
#include "ragdoll.h"
#include "camera.h"
#include <vector>

class Game {
public:
    void init(const World& world);
    void init(const World& world, const GameSettings& settings);
    void applySettings(const GameSettings& settings);
    void syncToSettings(GameSettings& settings) const;
    void warpToDistrict(int idx, const World& world);
    void setPerfStats(int drawCalls, int activeTris, float frameMs);
    void setPaused(bool paused);
    bool consumeToggleMenu();
    bool consumeToggleGuide();

    void handleEvent(const SDL_Event& ev, int winW, int winH);
    void update(float dt, const World& world);

    const SkaterRenderState& renderState() const { return m_render; }
    const CameraRenderState& cameraState() const { return m_camera.state(); }
    const HudTelemetry& hudTelemetry() const { return m_hud; }
    const AudioFrameState& audioState() const { return m_audio; }
    void drainParticles(SpriteBatch& batch);

    TimeOfDay timeOfDay() const { return m_tod; }
    float flashAlpha() const { return m_camera.flashAlpha(); }
    bool wantsQuit() const { return m_wantsQuit; }

    // Optional one-shot audio event queue accessors
    const std::vector<AudioEvent>& audioEvents() const { return m_audioEvents; }
    void drainAudioEvents(std::vector<AudioEvent>& out);

private:
    struct Particle {
        Vec3 pos, vel, col;
        float life, maxLife, size;
        ParticleKind kind;
        bool additive;
    };

    struct DifficultyParams {
        float popMul         = 1.0f;
        float grindSnapDist  = 0.56f;
        float catchPhaseMin  = 0.74f;
        float balWobbleMul   = 1.0f;
        float landCosMin     = 0.24f;
        float impactFlatMax  = 18.0f;
        float impactRampMax  = 25.0f;
        float wallBailSpeed  = 8.2f;
        float pumpMul        = 1.0f;
    };

    DifficultyParams diffParams() const;

    void stepSubstep(float dt, const World& world);
    void handleMetaInputs(const World& world);

    // State updates
    void updateGround(float dt, const World& world);
    void updateManual(float dt, const World& world);
    void updateAir(float dt, const World& world);
    void updateGrind(float dt, const World& world);
    void updateLip(float dt, const World& world);
    void updateWalk(float dt, const World& world);
    void updateBail(float dt, const World& world);

    // Actions & transitions
    void doOllie(float power, bool nollie, FlipKind immediateFlip, const World& world);
    void doHippieJump(const World& world);
    void startFlip(FlipKind fk, bool isNolliePop);
    void tryRevert();
    void tryFootplant(const World& world);
    bool tryLockGrindOrLip(const World& world);
    void exitGrind(bool popOut, float lateralSteer);
    void exitLip(bool popOut, const World& world);
    void enterManual(bool noseManual);
    void landOnGround(const SupportInfo& sup, const World& world);
    void triggerBail(const char* reason, const Vec3& impactDir, const World& world);
    void standUpFromBail(const World& world);
    void toggleOffBoard(const World& world);
    void quickWarp(int slot, const World& world);
    void setMarkerHere();
    void teleportMarker(const World& world);

    // Helpers
    bool effectiveGoofy() const;
    Mat4 computeBoardMatrix(const World& world) const;
    void initDistrictSpots(const World& world);
    void updateDistrictTracking(float dt, const World& world);
    void evaluateSpotScore(int linePts);
    void checkGapZones(const World& world);
    void emitAudio(AudioEventType t, float intensity = 1.0f);
    void emitDust(const Vec3& p, int n, float spread, const Vec3& baseVel = {0, 0, 0},
                  ParticleKind kind = PART_DUST);
    void emitSparks(const Vec3& p, const Vec3& dir, int n);
    void updateParticles(float dt);
    void syncOutputs(const World& world);

    // Subsystems
    InputManager m_input;
    FlickIt m_flick;
    LineTracker m_line;
    RagdollSim m_ragdoll;
    CameraController m_camera;

    // Skater core physics state
    SkaterState m_state = S_GROUND;
    Stance m_baseStance = STANCE_REGULAR;
    bool m_isSwitch = false;
    bool m_isFakie = false;

    Vec3 m_pos{0, 0, 0};
    Vec3 m_vel{0, 0, 0};
    Vec3 m_supNormal{0, 1, 0};
    SurfaceType m_curSurf = SURF_CONCRETE;
    float m_groundY = 0.0f;
    float m_prevNormalY = 1.0f;
    bool m_onTransition = false;

    float m_yaw = 0.0f;
    float m_bodyYaw = 0.0f;
    float m_horizSpeed = 0.0f;
    float m_wheelSpin = 0.0f;
    float m_truckSteer = 0.0f;
    float m_lean = 0.0f;
    float m_deckWear = 0.22f;

    // Fluid Skate 3 motion channels (fed into SkaterRenderState!)
    float m_landingSquat = 0.0f;
    float m_landingSquatVel = 0.0f;
    float m_speedTuck = 0.0f;
    float m_windmilling = 0.0f;
    float m_pushImpulse = 0.0f;
    float m_flickAnkle = 0.0f;
    float m_footShuffle = 0.0f;
    float m_carveLean = 0.0f;
    float m_standUpBlend = 0.0f;

    // Ground / push / crouch / powerslide / revert
    float m_crouch = 0.0f;
    float m_crouchVis = 0.0f;
    float m_spinWindup = 0.0f;      // -1..+1 pre-pop spin charge
    float m_pushTimer = 0.0f;
    float m_pushDur = 0.62f;
    bool m_mongoPush = false;
    bool m_pushFootAudioFired = false;
    float m_landingImpact = 0.0f;
    float m_popTimer = 0.0f;
    bool m_powersliding = false;
    float m_slideYaw = 0.0f;
    float m_powerslideScoreTimer = 0.0f;
    bool m_reverting = false;
    float m_revertTimer = 0.0f;
    float m_revertStartYaw = 0.0f;
    float m_revertDir = 1.0f;
    float m_revertSaveWindow = 0.0f;
    float m_offBoardCooldown = 0.0f;

    // Air / tricks / grabs / hippie jump / body varial
    float m_airTime = 0.0f;
    float m_fallStartY = 0.0f;
    float m_totalAirSpin = 0.0f;
    bool m_airSpinFrontside = true;
    FlipKind m_activeFlip = FLIP_NONE;
    bool m_flipWasNollie = false;
    float m_flipPhase = 0.0f;
    bool m_flipCaught = false;
    bool m_flipScored = false;
    bool m_lateFlipDone = false;
    bool m_darkcatch = false;
    float m_boardRoll = 0.0f;
    float m_boardSpin = 0.0f;
    float m_boardPitch = 0.0f;
    float m_boardLift = 0.0f;
    bool m_bodyVarialActive = false;
    float m_bodyVarialPhase = 0.0f;
    float m_bodyVarialOffset = 0.0f;
    GrabKind m_grab = GRAB_NONE;
    GrabKind m_scoredGrab = GRAB_NONE;
    float m_grabBlend = 0.0f;
    float m_footplantCooldown = 0.0f;

    // Pre-pop keyboard trick buffer (pressing Arrow right before or right after Space!)
    FlipKind m_bufferedFlip = FLIP_NONE;
    float m_bufferedFlipTimer = 0.0f;

    // Hippie jump detached board
    bool m_hippieJump = false;
    Vec3 m_hippieBoardPos{0, 0, 0};
    Vec3 m_hippieBoardVel{0, 0, 0};
    float m_hippieBoardYaw = 0.0f;

    // Manual state
    bool m_noseManual = false;
    float m_manualPitch = 0.0f;
    float m_manualTime = 0.0f;

    // Grind state
    int m_grindEdge = -1;
    int m_grindLockoutEdge = -1;
    float m_grindLockoutTimer = 0.0f;
    float m_grindT = 0.0f;
    float m_grindSpeed = 0.0f;      // signed speed along edge a->b
    float m_grindDist = 0.0f;
    GrindKind m_grindKind = GRIND_NONE;
    bool m_grindFrontside = true;
    EdgeType m_grindEdgeType = EDGE_RAIL;
    float m_sparkAcc = 0.0f;

    // Lip trick state
    int m_lipEdge = -1;
    Vec3 m_lipPos{0, 0, 0};
    Vec3 m_lipInward{1, 0, 0};
    LipKind m_lipKind = LIP_NONE;
    float m_lipTimer = 0.0f;

    // Shared inverted-pendulum balance (grind, manual, lip)
    float m_balance = 0.0f;
    float m_balVel = 0.0f;
    float m_balNoise = 0.0f;

    // Off-board walking state
    float m_walkPhase = 0.0f;
    float m_walkSpeed = 0.0f;
    bool m_walkGrounded = true;

    // Bail / Hall of Meat slow-mo
    BailPose m_bailPose = BAIL_RAGDOLL;
    float m_slowMoTimer = 0.0f;
    float m_timeScale = 1.0f;

    // District progression, Own The Spot challenges & 28-Gap Discovery Checklist
    DistrictStatus m_districts[6] = {};
    int m_activeDistrictIdx = 0;
    float m_districtBannerTimer = 0.0f;
    char m_districtName[48] = {};
    char m_districtSub[64] = {};
    char m_challengeBanner[80] = {};
    float m_challengeBannerTimer = 0.0f;
    std::vector<bool> m_gapVisited;     // active sequence gap hits
    std::vector<bool> m_gapDiscovered;  // session-persistent discovered gaps
    std::vector<int>  m_gapDistrictIdx; // cached district index per gap
    int m_totalGapsFound = 0;

    // Session marker
    bool m_hasMarker = false;
    Vec3 m_markerPos{0, 0, 0};
    float m_markerYaw = 0.0f;

    // Cosmetics, settings reflection & menu/pause toggles
    int m_outfitIdx = 0;
    int m_deckIdx = 0;
    TimeOfDay m_tod = TOD_GOLDEN;
    bool m_muted = false;
    bool m_showGuide = false;
    bool m_paused = false;
    bool m_pendingMenuToggle = false;
    bool m_pendingGuideToggle = false;
    bool m_wantsQuit = false;
    int m_difficulty = 1;           // 0=Easy, 1=Normal, 2=Hardcore
    int m_speedUnit = 0;            // 0=KM/H, 1=MPH
    bool m_showFlickAnalyzer = true;
    bool m_showTrickFeed = true;
    bool m_showWhisperHints = true;
    bool m_showFps = true;
    float m_particleDensity = 0.75f;
    float m_masterVolume = 0.85f;
    float m_sfxVolume = 0.90f;
    float m_rollVolume = 0.85f;
    float m_ambientVolume = 0.60f;
    float m_fpsSmoothed = 60.0f;
    float m_perfFrameMs = 16.6f;
    int m_perfDrawCalls = 0;
    int m_perfActiveTris = 0;
    unsigned m_rng = 42u;

    // Zero-alloc particle pool (swap-erase vector) & cached output structs
    std::vector<Particle> m_particles;
    SkaterRenderState m_render;
    HudTelemetry m_hud;
    AudioFrameState m_audio;
    std::vector<AudioEvent> m_audioEvents;
};
