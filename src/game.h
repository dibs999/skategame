// Core Gameplay & Physics Simulation Orchestrator.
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
#include "flick_input.h"
#include "tricks.h"
#include "ragdoll.h"
#include "camera.h"
#include <vector>

class LivingWorld;

class Game {
public:
    void init(const World& world);
    void init(const World& world, const GameSettings& settings);
    void applySettings(const GameSettings& settings);
    void syncToSettings(GameSettings& settings) const;
    unsigned spotsVersion() const { return m_spotsVersion; } // changes with every new best
    void warpToDistrict(int idx, const World& world);
    void setPerfStats(int drawCalls, int activeTris, float frameMs);
    void setPaused(bool paused);
    bool consumeToggleMenu();
    bool consumeToggleGuide();

    void handleEvent(const SDL_Event& ev, int winW, int winH);
    void update(float dt, World& world, LivingWorld* living = nullptr, const MaterialLibrary* mats = nullptr);

    // V3 Career Modes, Live Object Dropper, Decals & Procedural Radio
    const std::vector<DecalQuad>& decals() const { return m_decals; }
    void startMode(int modeIdx, World& world); // 0=FreeSkate, 1=ClaimSpot 60s, 2=ObservatoryHill Bomb, 3=SlamClinic
    void toggleObjectDropper();
    void cycleRadioStation(GameSettings& settings);

    const Vec4& splash() const { return m_splash; }
    const SkaterRenderState& renderState() const { return m_render; }
    const CameraRenderState& cameraState() const { return m_camera.state(); }
    const HudTelemetry& hudTelemetry() const { return m_hud; }
    const AudioFrameState& audioState() const { return m_audio; }
    void drainParticles(SpriteBatch& batch);

    // V4 Discoverable Secret Spots bitmask (bit i set when world.secretSpots()[i] is discovered)
    uint32_t discoveredSecretsMask() const { return m_discoveredSecretsMask; }
    float cameraFollowYaw() const { return m_camera.followYaw(); }

    // Deterministic headless test helpers (unused in normal interactive gameplay)
    void setSyntheticInput(const InputState& st, bool enabled) { m_input.setSyntheticInput(st, enabled); }
    void setTestState(const Vec3& pos, const Vec3& vel, float yaw, const World& world, SkaterState state = S_GROUND);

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
        float gravity        = 11.2f;   // m/s^2, a touch heavier than earth so airs feel weighty
        float popMul         = 1.0f;
        float grindSnapDist  = 0.56f;
        float catchPhaseMin  = 0.74f;
        float balWobbleMul   = 1.0f;
        float landCosMin     = 0.24f;
        float impactFlatMax  = 18.0f;
        float impactRampMax  = 25.0f;
        float wallBailSpeed  = 8.2f;
        float pumpMul        = 1.0f;
        float landAssist     = 0.5f;    // turns the board straight just before touchdown
        float curbBump       = 0.20f;   // tallest step the wheels roll over
    };

    static constexpr int MAX_DYN_DECALS = 180;
    static const char* dropperKindName(int kind);

    DifficultyParams diffParams() const;

    void stepSubstep(float dt, World& world, LivingWorld* living);
    void handleMetaInputs(const World& world);
    void updateObjectDropper(float rawDt, World& world, LivingWorld* living, const MaterialLibrary* mats);
    void updateActiveMode(float rawDt, const World& world);

    // State updates
    void updateGround(float dt, const World& world, LivingWorld* living);
    void updateManual(float dt, const World& world, LivingWorld* living);
    void updateAir(float dt, const World& world, LivingWorld* living);
    void updateGrind(float dt, const World& world);
    void updateLip(float dt, const World& world);
    void updateWalk(float dt, const World& world, LivingWorld* living);
    void updateBail(float dt, const World& world);

    // Actions & transitions
    void doOllie(float power, bool nollie, FlipKind immediateFlip, const World& world);
    void doHippieJump(const World& world);
    void startFlip(FlipKind fk, bool isNolliePop);
    void tryRevert();
    void tryFootplant(const World& world);
    bool tryStartWallride(const World& world, const WallHit* hitHint = nullptr);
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

    // V3 Helpers (Rep, Decals, Crowd Cheer, Radio, Traffic Collision)
    void awardBoardSales(int boards);
    void initScenicPuddles(const World& world);
    void emitDecal(const DecalQuad& q);
    void updateDecals(float dt);
    void checkCrowdCheer(int trickPts, float airTime);
    void setRadioStation(int station, bool showBanner);
    bool checkTrafficCollision(const World& world, LivingWorld* living);

    // Helpers
    bool effectiveGoofy() const;
    float gravity() const { return diffParams().gravity; }
    void beginAir(bool popped);
    void updateAirOrientation(float dt, float dYaw, const World& world);
    void predictLanding(const World& world);
    static WallHit collideBody(const World& world, Vec3& pos, Vec3& vel, const Vec3& up, float radius);
    void updateBodyMotion(float dt);
    void loadStreetSpots(const World& world, const std::string& saved);
    void updateStreetSpots(float dt);
    void scoreStreetSpots(int linePts, bool lineOver);
    void updatePump(float dt, const SupportInfo& sup, bool onSlope);
    void updateBalance(float dt, float difficulty, float control);
    static float yawFromSurfaceDir(const Vec3& dir, const Vec3& normal, float fallback);
    Mat4 computeBoardMatrix(const World& world) const;
    void initDistrictSpots(const World& world);
    void updateDistrictTracking(float dt, const World& world);
    void evaluateSpotScore(int linePts);
    void checkGapZones(const World& world);
    void checkSecretSpots(const World& world);
    void emitAudio(AudioEventType t, float intensity = 1.0f);
    void emitDust(const Vec3& p, int n, float spread, const Vec3& baseVel = {0, 0, 0},
                  ParticleKind kind = PART_DUST);
    void emitSparks(const Vec3& p, const Vec3& dir, int n);
    void updateParticles(float dt);
    void syncOutputs(const World& world, LivingWorld* living = nullptr);

    // Subsystems
    InputManager m_input;
    FlickInput m_flick;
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

    // Fluid motion channels (fed into SkaterRenderState!)
    float m_landingSquat = 0.0f;
    float m_landingSquatVel = 0.0f;
    float m_boardFlex = 0.0f;
    float m_boardFlexVel = 0.0f;
    float m_pumpSquat = 0.0f;
    float m_speedTuck = 0.0f;
    float m_windmilling = 0.0f;
    float m_pushImpulse = 0.0f;
    float m_flickAnkle = 0.0f;
    float m_footShuffle = 0.0f;
    float m_carveLean = 0.0f;
    float m_standUpBlend = 0.0f;
    // Falling into the sea: how long the skater has been in it, and the last dry place to go back to
    bool m_inWater = false;
    float m_waterTime = 0.0f, m_dryCheck = 0.0f, m_dryYaw = 0.0f;
    Vec3 m_dryPos{0, 0, 0};
    bool m_dryKnown = false;
    Vec4 m_splash{0, 0, 99.0f, 0};     // x, z, age, force of the last plunge
    void updateWater(float dt, const World& world);

    // Air orientation: the board keeps its own up / forward instead of always lying flat, so
    // quarterpipe airs stay on the wall plane and come back in on the transition
    Vec3 m_airUp{0, 1, 0};
    Vec3 m_airFwd{1, 0, 0};
    Vec3 m_landNormal{0, 1, 0};
    float m_landTime = 1.0f;        // predicted seconds until touchdown
    Vec3 m_landVel{0, 0, 0};
    int m_predictTick = 0;
    float m_spinVel = 0.0f;
    bool m_fromLip = false;         // airborne out of a steep transition
    bool m_popped = false;          // left the ground with a pop (not by rolling off)

    // Street spots
    struct SpotState { Vec3 pos; float yaw = 0.0f, halfLen = 0.0f; const char* design = ""; int target = 0, best = 0; bool inLine = false; };
    std::vector<SpotState> m_spots;
    int m_nearSpot = -1;
    int m_spotsClaimed = 0;
    float m_nearSpotFade = 0.0f;
    unsigned m_spotsVersion = 0;

    // Secondary body motion (springs)
    BodyMotion m_body;
    Vec3 m_leadVel{0, 0, 0}, m_trailVel{0, 0, 0};
    float m_bodyPitchVel = 0.0f, m_bodyRollVel = 0.0f, m_bodyTwistVel = 0.0f, m_bodyDropVel = 0.0f;
    Vec3 m_prevVel{0, 0, 0};
    float m_bodyClock = 0.0f;
    float m_popAge = 10.0f, m_landAge = 10.0f;

    // Pumping & curbs
    float m_centripetal = 0.0f;     // smoothed normal acceleration of the surface curve
    Vec3 m_prevSupNormal{0, 1, 0};
    float m_legExt = 1.0f;          // 0 = compressed, 1 = standing
    float m_curbTimer = 0.0f;
    float m_kickTurn = 0.0f;        // -1..1 low speed kickturn (lifts the nose)

    // Grind entry smoothing & in-grind weight shifts
    Vec3 m_grindSnapOff{0, 0, 0};
    float m_grindBlend = 1.0f;
    float m_grindShiftTimer = 0.0f;

    // Physics sliders (settings)
    float m_popScale = 1.0f, m_gravityScale = 1.0f, m_spinScale = 1.0f, m_flipScale = 1.0f;
    float m_pushScale = 1.0f, m_truckTightness = 0.5f, m_grindMagnet = 1.0f;
    int m_catchMode = 0, m_balanceMode = 1, m_hudMode = 1;
    bool m_mouseCapture = true, m_mirrorFlicks = true;
    float m_flipSpeedMul = 1.0f;    // from how hard the flick was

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
    float m_rollbackCooldown = 0.0f;
    float m_fakieRollbackTimer = 0.0f;

    // V3 Wallride state
    bool m_wallriding = false;
    float m_wallrideTimer = 0.0f;
    float m_wallrideCooldown = 0.0f;
    Vec3 m_wallrideNormal{1, 0, 0};
    float m_wallrideSide = 0.0f;    // -1 = wall on left, +1 = wall on right

    // V3 Skitching state (rear-bumper tow behind LivingWorld traffic)
    bool m_skitchPrompt = false;
    bool m_skitching = false;
    int m_skitchCarIdx = -1;
    float m_skitchTime = 0.0f;
    float m_skitchSpeed = 0.0f;
    float m_skitchCooldown = 0.0f;
    float m_skitchImmunityTimer = 0.0f;
    float m_skitchLateralOff = 0.0f;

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

    // Off-board walking, sprint & Caveman throw-down state
    float m_walkPhase = 0.0f;
    float m_walkSpeed = 0.0f;
    bool m_walkGrounded = true;
    bool m_sprintingOnFoot = false;
    float m_throwDownBlend = 0.0f;

    // Bail / Slam Clinic slow-mo & V3 instant manual Slow-Mo
    BailPose m_bailPose = BAIL_RAGDOLL;
    float m_slowMoTimer = 0.0f;
    bool m_manualSlowMo = false;
    float m_timeScale = 1.0f;

    // V3 Rep Career, Active Modes & Observatory Hill Bomb
    int m_boardSales = 0;
    int m_nextMilestoneIdx = 0;
    char m_milestoneBanner[64] = {};
    float m_milestoneTimer = 0.0f;

    int m_activeMode = 0;           // 0=FreeSkate, 1=ClaimSpot 60s, 2=Hill Bomb, 3=SlamClinic
    float m_modeTimer = 0.0f;
    int m_raceGate = 0;
    int m_raceGateTotal = 0;
    float m_bestRaceTime = 0.0f;
    float m_lastRaceTime = 0.0f;

    // V3 Live Object Dropper
    bool m_dropperActive = false;
    int m_dropperKind = 0;          // 0=Kicker, 1=Quarterpipe, 2=Flatbar, 3=Ledge, 4=Funbox
    float m_dropperYaw = 0.0f;
    Vec3 m_dropperPos{0, 0, 0};

    // V3 Dynamic Ground Decals (permanent scenic puddles + 180-slot zero-alloc skid/grind ring buffer)
    std::vector<DecalQuad> m_decals;
    size_t m_puddleCount = 0;
    size_t m_decalWriteIdx = 0;
    float m_skidDecalAcc = 0.0f;
    float m_grindDecalAcc = 0.0f;

    // V3 Living Audio & Radio
    float m_musicVolume = 0.55f;
    int m_radioStation = 1;
    char m_radioTrackName[40] = {};
    float m_radioBannerTimer = 0.0f;
    bool m_crowdCheerTrigger = false;
    float m_crowdCheerCooldown = 0.0f;

    // 10-District progression, Claim the Spot challenges, Gap Discovery & 12 Secret Spots
    DistrictStatus m_districts[HudTelemetry::MAX_DISTRICTS] = {};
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

    // V4 12 Discoverable Secret Spots (Golden Skate Decks)
    uint32_t m_discoveredSecretsMask = 0u;
    int m_secretsFound = 0;
    char m_secretBanner[72] = {};
    float m_secretBannerTimer = 0.0f;

    // Session marker
    bool m_hasMarker = false;
    Vec3 m_markerPos{0, 0, 0};
    float m_markerYaw = 0.0f;

    // Cosmetics, settings reflection & menu/pause toggles
    int m_outfitIdx = 0;
    int m_deckIdx = 0;
    TimeOfDay m_tod = TOD_NOON;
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
    bool m_decalsEnabled = true;
    bool m_trafficEnabled = true;
    bool m_aiSkatersEnabled = true;
    bool m_showMinimap = true;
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
