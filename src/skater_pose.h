// Shared POD contract bridging gameplay (game.cpp), 3D skater/board (skater_model.cpp),
// HUD (hud.cpp), audio (audio.cpp), world collision (world.cpp), and renderer (renderer.cpp).
#pragma once
#include "math3d.h"
#include <cstdint>
#include <string>
#include <vector>

// ---- Core Gameplay & Environment Enums ----

enum SkaterState {
    S_GROUND = 0,
    S_AIR,
    S_GRIND,
    S_MANUAL,
    S_LIP,
    S_WALK,
    S_BAIL
};

enum Stance {
    STANCE_REGULAR = 0,
    STANCE_GOOFY
};

enum FlipKind {
    FLIP_NONE = 0,
    FLIP_OLLIE,
    FLIP_NOLLIE,
    FLIP_KICKFLIP,
    FLIP_HEELFLIP,
    FLIP_FS_SHUVIT,
    FLIP_BS_SHUVIT,
    FLIP_360_SHUVIT,
    FLIP_VARIAL_KICK,
    FLIP_VARIAL_HEEL,
    FLIP_TRE_FLIP,
    FLIP_LASER_FLIP,
    FLIP_HARDFLIP,
    FLIP_INWARD_HEEL,
    FLIP_DOUBLE_KICK,
    FLIP_DOUBLE_HEEL,
    FLIP_360_HARDFLIP,
    FLIP_360_INWARD_HEEL,
    FLIP_IMPOSSIBLE,
    FLIP_LATE_KICK,
    FLIP_LATE_HEEL,
    FLIP_FINGERFLIP,
    FLIP_UNDERFLIP
};

enum GrabKind {
    GRAB_NONE = 0,
    GRAB_INDY,
    GRAB_MELON,
    GRAB_MUTE,
    GRAB_STALEFISH,
    GRAB_NOSE,
    GRAB_TAIL,
    GRAB_METHOD,
    GRAB_JAPAN,
    GRAB_BENIHANA,
    GRAB_ROCKET,
    GRAB_SEATBELT,
    GRAB_CHRIST_AIR,
    GRAB_SUPERDUDE,
    GRAB_ONE_FOOT,
    GRAB_NO_FOOT
};

enum GrindKind {
    GRIND_NONE = 0,
    GRIND_5050,
    GRIND_50,
    GRIND_NOSEGRIND,
    GRIND_CROOKED,
    GRIND_OVERCROOK,
    GRIND_SMITH,
    GRIND_FEEBLE,
    GRIND_SALAD,
    GRIND_BOARDSLIDE,
    GRIND_LIPSLIDE,
    GRIND_NOSESLIDE,
    GRIND_TAILSLIDE,
    GRIND_BLUNTSLIDE,
    GRIND_NOSEBLUNT,
    GRIND_DARKSLIDE
};

enum LipKind {
    LIP_NONE = 0,
    LIP_ROCK_TO_FAKIE,
    LIP_AXLE_STALL,
    LIP_TAIL_STALL,
    LIP_NOSE_STALL,
    LIP_BLUNT_TO_FAKIE,
    LIP_NOSEBLUNT_STALL,
    LIP_DISASTER,
    LIP_HANDPLANT
};

enum BailPose {
    BAIL_RAGDOLL = 0,
    BAIL_TORPEDO,
    BAIL_CANNONBALL,
    BAIL_SPREAD_EAGLE,
    BAIL_JUDO
};

enum SurfaceType {
    SURF_CONCRETE = 0,
    SURF_ASPHALT,
    SURF_WOOD,
    SURF_METAL,
    SURF_GRASS,
    SURF_WATER      // the sea: nothing to stand on, see Game::updateWater
};

enum EdgeType {
    EDGE_RAIL = 0,
    EDGE_LEDGE,
    EDGE_HUBBA,
    EDGE_COPING
};

enum CameraMode {
    CAM_LOW = 0,    // signature low-angle fisheye filmer cam
    CAM_HIGH,       // High tactical line-sight cam
    CAM_ORBIT       // Free orbit inspection cam
};

enum TimeOfDay {
    TOD_NOON = 0,
    TOD_GOLDEN,     // Default Varnhaven golden hour
    TOD_SUNSET      // Dusk with glowing park floodlights
};

// ---- 15-Joint Articulated Ragdoll Pose (Slam Clinic) ----

enum RagdollJoint {
    RJ_PELVIS = 0,
    RJ_SPINE,
    RJ_CHEST,
    RJ_NECK,
    RJ_HEAD,
    RJ_SHOULDER_L,
    RJ_ELBOW_L,
    RJ_HAND_L,
    RJ_SHOULDER_R,
    RJ_ELBOW_R,
    RJ_HAND_R,
    RJ_KNEE_L,
    RJ_FOOT_L,
    RJ_KNEE_R,
    RJ_FOOT_R,
    RJ_COUNT = 15
};

struct RagdollPose {
    bool active = false;
    Vec3 joints[RJ_COUNT];
    Vec3 pelvisFwd{1, 0, 0};
    Vec3 pelvisUp{0, 1, 0};
    Vec3 torsoFwd{1, 0, 0};
    Vec3 torsoUp{0, 1, 0};
    Vec3 headFwd{1, 0, 0};
    float impactIntensity = 0.0f;
    float impactFlash = 0.0f;
};

// ---- Full Skater + Board Visual Render State ----

// Secondary motion of the body: spring driven, so every pose change overshoots and settles
struct BodyMotion {
    float legTuck = 0.0f;           // airborne only: 0 = legs stretched, 1 = knees at the chest
    float pitch = 0.0f;             // extra forward bend of the trunk (rad)
    float roll = 0.0f;              // extra sideways bend towards +right (rad)
    float twist = 0.0f;             // shoulders turned against the hips (rad, + = right)
    float hipShift = 0.0f;          // weight towards the nose (+) or tail (-), m
    float drop = 0.0f;              // extra hip height change, m (+ = lower)
    float slide = 0.0f;             // front foot dragging up the grip during an ollie, 0..1
    Vec3 lead{0, 0, 0};             // leading / trailing hand offsets: x outward, y up, z forward (chest)
    Vec3 trail{0, 0, 0};
};

struct SkaterRenderState {
    SkaterState state = S_GROUND;
    Stance baseStance = STANCE_REGULAR;
    bool isSwitch = false;
    bool isFakie = false;
    bool offBoard = false;
    bool darkcatch = false;
    bool powersliding = false;
    bool reverting = false;
    bool hippieJump = false;

    Vec3 pos{0, 0, 0};              // skater reference position (ground / board center)
    Vec3 vel{0, 0, 0};
    Vec3 supportNormal{0, 1, 0};
    float yaw = 0.0f;               // travel/board yaw (see math3d.h convention)
    float bodyYaw = 0.0f;           // torso yaw (for body varials, slides, spins)
    float speed = 0.0f;
    float groundHeight = 0.0f;      // support surface Y directly below board (contact shadow)

    // Board transforms (local +X = nose/forward, +Y = up, +Z = right)
    Mat4 boardMatrix;
    Mat4 looseBoardMatrix;          // used during bail, hippie jump, or off-board carry
    bool boardSeparate = false;     // true when board is detached from feet
    float wheelSpin = 0.0f;         // radians
    float truckSteer = 0.0f;        // -1..+1 carving truck turn tilt
    float deckWear = 0.25f;         // 0..1 underside scuff amount

    // Procedural animation & IK parameters
    float crouch = 0.0f;            // 0..1 ollie crouch depth
    float lean = 0.0f;              // -1..+1 carve / balance lean
    float pushPhase = 0.0f;         // 0..1 push stride cycle
    bool pushing = false;
    bool mongoPush = false;
    float landingImpact = 0.0f;     // 0..1 post-landing knee absorption
    float popPhase = 0.0f;          // 0..1 tail snap animation
    float airTime = 0.0f;

    // Enhanced motion & dynamic animation parameters
    BodyMotion body;
    float landingSquat = 0.0f;      // 0..1 elastic shock-absorption knee squat
    float speedTuck = 0.0f;         // 0..1 downhill / mega-ramp aerodynamic speed tuck
    float windmilling = 0.0f;       // -1..+1 reactive balance arm windmilling intensity
    float pushImpulse = 0.0f;       // 0..1 peak foot-strike weight transfer pulse
    float flickAnkle = 0.0f;        // -1..+1 kickflip/heelflip front-foot ankle roll
    float footShuffle = 0.0f;       // 0..1 subtle stance setup / foot shift blend
    float carveLean = 0.0f;         // -1..+1 smooth weight-transfer carving body lean
    float standUpBlend = 0.0f;      // 0..1 smooth ragdoll-to-standing recovery blend

    FlipKind activeFlip = FLIP_NONE;
    float flipPhase = 0.0f;         // 0..1 flip completion
    GrabKind grab = GRAB_NONE;
    float grabBlend = 0.0f;         // 0..1 smooth IK grab reach
    GrindKind grind = GRIND_NONE;
    LipKind lip = LIP_NONE;
    float balance = 0.0f;           // -1..+1 grind / manual / lip balance
    float manualPitch = 0.0f;       // -1 = nose manual, +1 = tail manual
    float walkPhase = 0.0f;         // radians for off-board walking stride
    float walkSpeed = 0.0f;

    BailPose bailPose = BAIL_RAGDOLL;
    RagdollPose ragdoll;

    // Session marker
    bool hasMarker = false;
    Vec3 markerPos{0, 0, 0};
    float markerYaw = 0.0f;

    // Visual customization presets
    int outfitIdx = 0;              // 0..3 hoodie / pants / headwear presets
    int deckIdx = 0;                // 0..3 deck graphic presets
    bool hasBackpack = true;
    bool wearBeanie = false;

    // V3 AAA gameplay & animation extensions
    bool skitching = false;
    bool wallriding = false;
    float wallrideSide = 0.0f;      // -1 = wall on left, +1 = wall on right
    bool slowMo = false;
    float boardFlex = 0.0f;         // -1..+1 dynamic maple deck flex on pop/landing

    // V4 On-Foot carry, sprint & running Caveman throw-down
    bool holdingBoardInHand = false; // true while carrying skateboard in hand on foot
    bool sprintingOnFoot = false;    // true while sprinting off-board
    float throwDownBlend = 0.0f;     // 0..1 running Caveman board throw-down blend
};

// ---- Camera Render State ----

struct CameraRenderState {
    Vec3 pos{0.0f, 1.5f, -3.5f};
    Vec3 target{0.0f, 0.75f, 0.0f};
    float fovDeg = 82.0f;
    float roll = 0.0f;
    float fisheye = 0.028f;
    float shake = 0.0f;
    float flash = 0.0f;
    float speedNorm = 0.0f;         // 0..1 normalized speed for radial FX / vignette
    CameraMode mode = CAM_LOW;
    TimeOfDay timeOfDay = TOD_GOLDEN;
};

// ---- HUD Telemetry ----

struct TrickFeedItem {
    std::string name;
    int points = 0;
    float age = 0.0f;
    bool isGap = false;
    bool isStale = false;
};

struct DistrictStatus {
    char name[40] = {};
    char spotName[48] = {};
    int ownTarget = 0;
    int killTarget = 0;
    int bestScore = 0;
    bool owned = false;
    bool killed = false;
    int gapsFound = 0;
    int gapsTotal = 0;
};

struct MinimapBlip {
    float x = 0.0f, z = 0.0f;
    uint8_t kind = 0;               // 0=car, 1=aiSkater, 2=gap, 3=marker, 4=gate, 5=prop, 6=undiscovered SecretSpot (golden star)
};

struct HudTelemetry {
    using DistrictStatus = ::DistrictStatus;
    using MinimapBlip = ::MinimapBlip;

    SkaterState state = S_GROUND;
    Stance baseStance = STANCE_REGULAR;
    bool isSwitch = false;
    bool isFakie = false;
    bool offBoard = false;

    int lineScore = 0;
    int totalScore = 0;
    int bestLine = 0;
    int mult = 1;                   // 1..3 (flow multiplier) or higher
    float comboTimer = 0.0f;
    float comboMax = 4.5f;
    float flowProgress = 0.0f;      // 0..1 gauge toward next multiplier

    float speedKmh = 0.0f;
    float airTime = 0.0f;
    float airHeight = 0.0f;

    float crouchLoad = 0.0f;        // 0..1 weight on the tail / nose
    bool nollieLoad = false;
    int hudMode = 1;                // 0=Off, 1=Minimal, 2=Full

    float balance = 0.0f;           // -1..+1
    bool showHorizontalBalance = false; // grind
    bool showVerticalBalance = false;   // manual / lip

    std::string currentTrick;
    float currentTrickTimer = 0.0f;
    std::string landingQuality;
    float landingQualityTimer = 0.0f;
    std::string gapBanner;
    float gapBannerTimer = 0.0f;
    std::vector<TrickFeedItem> feed;

    // Flick Trick Analyzer (normalized -1..1 stick/mouse space)
    static constexpr int MAX_FLICK_TRAIL = 24;
    Vec2 flickTrail[MAX_FLICK_TRAIL];
    int flickTrailCount = 0;
    Vec2 flickStick{0, 0};
    bool flickActive = false;

    // Slam Clinic telemetry
    bool slamClinicActive = false;
    std::string bailReason;
    int bailScore = 0;
    float peakGForce = 0.0f;
    float fallDistance = 0.0f;
    int brokenBones = 0;
    uint8_t boneDamage[6] = {0, 0, 0, 0, 0, 0}; // 0=head,1=torso,2=armL,3=armR,4=legL,5=legR (0=ok,1=bruised,2=broken)
    char homPoseName[24] = {};

    // District banner & compass
    char districtName[48] = {};
    char districtSub[64] = {};
    float districtBannerTimer = 0.0f;
    int activeDistrictIdx = 0;
    float compassYaw = 0.0f;

    // Gap & Claim the Spot challenge progress (10 districts)
    static constexpr int MAX_DISTRICTS = 10;
    int gapsFound = 0;
    int gapsTotal = 28;
    char spotName[64] = {};
    int spotOwnTarget = 0;
    int spotKillTarget = 0;
    int spotBestScore = 0;
    bool spotOwned = false;
    bool spotKilled = false;
    // Street spots: every ramp, ledge and rail set in the city can be claimed with a good line
    struct SpotMark { float x = 0.0f, z = 0.0f; bool claimed = false; };
    std::vector<SpotMark> spotMarks;
    int spotsClaimed = 0;
    char streetSpot[32] = {};       // the one being skated, empty = none
    int streetSpotBest = 0;
    int streetSpotTarget = 0;
    float streetSpotFade = 0.0f;    // 0..1
    char challengeBanner[80] = {};
    float challengeBannerTimer = 0.0f;
    DistrictStatus districts[10] = {};
    int districtCount = 10;

    // V4 Discoverable Secret Spots (12 Golden Skate Decks)
    int secretsFound = 0;
    int secretsTotal = 12;
    char secretBanner[72] = "";
    float secretBannerTimer = 0.0f;

    // V4 On-Foot / Sprint / Ramp Fakie Rollback HUD state
    bool onFoot = false;
    bool sprinting = false;
    bool fakieRollbackFlash = false;

    // System / toggle states
    CameraMode camMode = CAM_LOW;
    TimeOfDay timeOfDay = TOD_GOLDEN;
    bool muted = false;
    bool showGuide = false;
    bool pointerLocked = false;
    bool hasMarker = false;
    int outfitIdx = 0;
    int deckIdx = 0;
    float fps = 60.0f;

    // Settings / HUD reflection & performance overlay
    bool pauseMenuOpen = false;
    int difficulty = 1;             // 0=Easy, 1=Normal, 2=Hardcore
    int speedUnit = 0;              // 0=KM/H, 1=MPH
    bool showFlickAnalyzer = true;
    bool showTrickFeed = true;
    bool showWhisperHints = true;
    bool showFps = true;
    float frameMs = 16.6f;
    int drawCalls = 0;
    int activeTris = 0;

    // Career & Modes
    int boardSales = 0;
    char milestoneBanner[64] = "";
    float milestoneTimer = 0.0f;

    // Active Challenge / Hill Bomb
    int activeMode = 0;             // 0=FreeSkate, 1=ClaimSpot, 2=Hill Bomb, 3=SlamClinic
    float modeTimer = 0.0f;
    int raceGate = 0;
    int raceGateTotal = 0;
    float bestRaceTime = 0.0f;
    float lastRaceTime = 0.0f;

    // Prompts & Object Dropper
    bool skitchPrompt = false;
    bool skitching = false;
    bool slowMoActive = false;
    bool dropperActive = false;
    int dropperKind = 0;
    char dropperKindName[32] = "";
    int droppedPropCount = 0;
    bool showMinimap = true;
    float playerX = 0.0f, playerZ = 0.0f, playerYaw = 0.0f;

    // Minimap blips (0=car, 1=aiSkater, 2=gap, 3=marker, 4=gate, 5=prop, 6=undiscovered SecretSpot golden star)
    static constexpr int MAX_MINIMAP_BLIPS = 64;
    MinimapBlip blips[64] = {};
    int blipCount = 0;

    // Radio & Audio
    char radioTrackName[40] = "";
    float radioBannerTimer = 0.0f;
};

// ---- Procedural Audio Contract ----

enum AudioEventType {
    AUD_POP = 0,
    AUD_FLIP_WHOOSH,
    AUD_CATCH,
    AUD_LAND,
    AUD_GRIND_LOCK,
    AUD_PUSH_FOOT,
    AUD_POWERSLIDE_BURST,
    AUD_REVERT,
    AUD_BAIL_IMPACT,
    AUD_BONE_CRACK,
    AUD_BOARD_BOUNCE,
    AUD_TRICK_CHIME,
    AUD_MULT_UP,
    AUD_MARKER_SET,
    AUD_MARKER_TELEPORT,
    AUD_CAR_HONK,
    AUD_CROWD_CHEER,
    AUD_GATE_PASS,
    AUD_PROP_DROP,
    AUD_MILESTONE,
    AUD_WALLRIDE,
    AUD_KNOCK,                      // cone or cardboard box ridden over
    AUD_SPLASH                      // fell into the sea
};

struct AudioEvent {
    AudioEventType type = AUD_POP;
    float intensity = 1.0f;         // 0..1+
    SurfaceType surf = SURF_CONCRETE;
    EdgeType edge = EDGE_RAIL;
};

struct AudioFrameState {
    bool onGround = false;
    bool grinding = false;
    bool powersliding = false;
    bool airborne = false;
    bool bailed = false;
    bool walking = false;
    float speed = 0.0f;             // m/s ground/grind speed
    float airSpeed = 0.0f;          // m/s wind rush
    SurfaceType surface = SURF_CONCRETE;
    EdgeType grindEdge = EDGE_RAIL;
    bool muted = false;
    float masterVolume = 0.85f;
    float sfxVolume = 0.90f;
    float rollVolume = 0.85f;
    float ambientVolume = 0.60f;
    float musicVolume = 0.55f;
    int radioStation = 1;
    float reverbAmount = 0.0f;      // 0..1 inside culvert/ditch/underpass
    float nearbyCarSpeed = 0.0f;
    float nearbyCarDist = 999.0f;
    bool crowdCheerTrigger = false;
    bool slowMoActive = false;

    static constexpr int MAX_EVENTS = 16;
    AudioEvent events[MAX_EVENTS];
    int eventCount = 0;

    void clearEvents() { eventCount = 0; }
    void pushEvent(AudioEventType type, float intensity = 1.0f,
                   SurfaceType surf = SURF_CONCRETE, EdgeType edge = EDGE_RAIL) {
        if (eventCount < MAX_EVENTS) {
            events[eventCount++] = AudioEvent{type, intensity, surf, edge};
        }
    }
};

// ---- Particle Emission Contract ----

enum ParticleKind {
    PART_DUST = 0,
    PART_SPARK,
    PART_WAX_CHIP,
    PART_WOOD_CHIP,
    PART_SKID_SMOKE,
    PART_LEAF,
    PART_SPRAY
};

struct ParticleEmit {
    Vec3 pos{0, 0, 0};
    Vec3 vel{0, 0, 0};
    Vec3 col{1, 1, 1};
    float life = 0.5f;
    float size = 0.12f;
    ParticleKind kind = PART_DUST;
    bool additive = false;
};
