// Game state: skater physics, trick/grind systems, bail, scoring, session marker,
// particles, and the animated skater + board model. Simulation lives in game_sim.cpp
// (GL-free, unit tested), drawing and mesh setup in game.cpp.
#pragma once
#include "math3d.h"
#include "world.h"
#include "glcore.h"
#include "texgen.h"
#include "flick.h"
#include "challenge.h"
#include "builder.h"
#include "replay.h"
#include "ambient.h"
#include <vector>
#include <string>
#include <deque>

struct Input {
    // analog sticks, range -1..1, y = forward / up
    float lsX = 0, lsY = 0;                // left stick: carve and lean, grab variant in the air
    float rsX = 0, rsY = 0;                // right stick: Stick-Flick gestures (flick.h)
    bool push = false, brake = false;      // A or X / W, B / S
    bool grabL = false, grabR = false;     // triggers / Q, E (front hand, back hand)
    bool left = false, right = false;      // digital carve (kept for compatibility)
    bool crouch = false;                   // hold to load an ollie, release pops (Ctrl / C)
    bool jump = false;                     // quick pop / exit grind (Space)
    bool grab[4] = {false, false, false, false};  // direct grabs: indy, melon, nose (F), tail (G)
    bool setMarker = false, goMarker = false;
    bool nextSpot = false;                 // N: jump to the next session spot
};

struct Particle {
    Vec3 p, v;
    float life, maxLife, size;
    Vec3 col;
    int type; // 0 dust, 1 spark, 2 impact ring, 3 wheel trail
};
struct Particles {
    std::deque<Particle> ps;
    unsigned seed = 5;
    void emit(const Vec3& p, const Vec3& v, float life, float size, const Vec3& c, int type);
    void dust(const Vec3& p, int n, float spread, const Vec3& baseVel = {0,0,0});
    void sparks(const Vec3& p, const Vec3& dir, int n);
    void ring(const Vec3& p, int n, float speed);                 // landing impact ring
    void trail(const Vec3& p, float size);                        // wheel trail mark
    void update(float dt);
    void fill(SpriteBatch& sb) const;
};

// S_MANUAL covers manual and nose manual (Skater::manualNose). Powerslides are a flag
// (Skater::powerslide) inside S_GROUND.
enum SState { S_GROUND, S_AIR, S_GRIND, S_BAIL, S_MANUAL, S_WALLRIDE };
enum Flip { F_NONE, F_KICK, F_HEEL, F_SHOVE, F_TREFLIP, F_FS_SHOVE, F_LASER, F_HARD,
            F_VARIAL_KICK, F_VARIAL_HEEL, F_IMPOSSIBLE, F_COUNT };

// Flip animation and scoring data (table in game_sim.cpp). The board turns by roll
// (around its long axis), spin (around up) and pitch (around its width axis, pivoting
// at pivotX along the deck) over 1/rate seconds; pitchBump adds sin(phase*pi) of pitch.
struct FlipDef {
    Flip flip;
    const char* name;
    int points;
    float rate;
    float roll, spin, pitch, pitchBump, pivotX;
};
const FlipDef& flipDef(Flip f);
// Maps a Stick-Flick gesture to the flip it starts (F_NONE for a plain ollie / nollie).
Flip gestureFlip(GestureId id);
enum Grab { G_NONE, G_INDY, G_MELON, G_NOSE, G_TAIL };

// Grinds and slides, picked in Game::tryGrind from the board angle to the edge and the
// right stick at contact (table in game_sim.cpp):
//   board along the edge: neutral 50-50, forward NOSEGRIND, back 5-0, forward-diagonal
//   CROOKED, back-diagonal left SMITH / right FEEBLE
//   board across the edge: BOARDSLIDE, forward NOSESLIDE, back TAILSLIDE, on a ledge or
//   coping with the body carried over the lip LIPSLIDE
enum GrindType { GT_5050, GT_NOSEGRIND, GT_50, GT_CROOKED, GT_SMITH, GT_FEEBLE,
                 GT_BOARDSLIDE, GT_NOSESLIDE, GT_TAILSLIDE, GT_LIPSLIDE, GT_COUNT };
// Board pose on the edge, in the travel frame (x forward along the edge, y up):
// rotateY(yawOff * side), rotateZ(pitch, nose up > 0), translate shiftX (which truck
// or end sits on the edge), rotateX(roll * side).
struct GrindDef {
    GrindType type;
    const char* name;
    int points;         // base points
    float perMeter;     // points per meter
    bool slide;         // board across the edge
    float yawOff, pitch, shiftX, roll;
};
const GrindDef& grindDef(GrindType t);

// Simulation events for sound and UI, appended by Game::update and the trick code.
// main.cpp reads and clears Game::events once per frame (tests read them directly).
enum GameEventType { EV_POP, EV_LAND, EV_GRIND_START, EV_GRIND_END, EV_BAIL, EV_TRICK,
                     EV_CHALLENGE_DONE, EV_CHALLENGE_FAIL, EV_CHEER, EV_PIGEONS };
struct GameEvent {
    GameEventType type;
    float value = 0;    // EV_POP power, EV_LAND / EV_BAIL impact (m/s), EV_GRIND_START 1 = rail
                        // EV_CHEER / EV_PIGEONS: cheering crowds / scattered birds
};

struct Board {
    Vec3 pos, vel;          // only used ballistically during bail
    float spin = 0;
};

struct Skater {
    Vec3 pos{0, 0, 0};      // board center
    Vec3 vel{0, 0, 0};
    float yaw = 0;          // heading (rad, forward = +x at yaw 0? we use -z? see below)
    int state = S_GROUND;
    float crouch = 0;       // 0..1 ollie charge
    float crouchVis = 0;    // smoothed for pose
    float lean = 0;         // carve lean
    // air/trick
    float airTime = 0;
    float trickWindow = 0;  // time after pop to register a flip
    Flip flip = F_NONE;
    float flipPhase = 0;    // 0..1 progress of flip anim
    float boardRoll = 0, boardSpin = 0; // displayed flip angles
    float boardPitch = 0;   // end-over-end angle (impossible, hardflip)
    bool nollie = false;    // popped off the nose: NOLLIE prefix on the trick name
    Grab grab = G_NONE;
    float popTimer = 0;
    float fallStart = 0;    // y at leaving ground
    // body spin (air): visual rotation on top of the heading yaw, snapped to 180s on landing
    float bodySpin = 0;     // rad, > 0 in the steer-left sense
    float spinRate = 0;     // rad/s
    float carveRate = 0;    // last ground yaw rate, carried into the spin at the pop
    bool switchStance = false;
    float revertYaw = 0, revertTarget = 0; // ground 180 after a revert, unwinds to the target
    bool slowMoUsed = false; // one slow motion per air
    bool popped = false;    // this air started with an ollie / nollie (plain OLLIE credit)
    // grind
    int grindEdge = -1;
    float grindT = 0;       // param along edge
    float balance = 0;      // -1..1, |1| = bail (grinds and manuals)
    float grindDist = 0;
    GrindType grindType = GT_5050;
    float grindSide = 1;    // +1 / -1: which way slides and angled grinds turn
    // displayed minus physical heading / grind slope (rad). A joint of a kink rail or a
    // coping sets yaw and the edge slope in one step; these offsets take up the jump and
    // decay with Game::DISP_TURN_RATE, so body, board and camera turn smoothly
    float dispYawOff = 0, dispPitchOff = 0;
    // manual
    bool manualNose = false;
    float manualHoldT = 0;  // time the stick sat in the manual band on the ground
    float manualOffT = 0;   // time the stick was released while in a manual
    float manualDist = 0;
    float manualTime = 0;   // seconds in the current manual
    int manualRepeats = 0;  // back-to-back manuals since the last scored trick of the line
    float manualPitch = 0;  // displayed board pitch (nose up > 0)
    // powerslide
    bool powerslide = false;
    float slideDir = 1;     // +1 / -1
    float slideDist = 0;
    float slideYaw = 0;     // displayed board turn
    // wallride
    Vec3 wallN{0, 0, 0};    // outward wall normal
    float wallT = 0, wallTop = 0;
    float wallCooldown = 0;
    // point where the last grind ended without a pop: until the next landing no edge is
    // grinded whose nearest point lies within grindExitR of it (0 = no exit zone). At an
    // edge end this keeps the edge just left and every edge meeting it at a ledge corner
    // from pulling the skater back; after a stall the radius covers every edge
    float grindExitR = 0;
    Vec3 grindExit{0, 0, 0};
    // bail
    float bailT = 0;
    std::string bailText;
    Board looseBoard;
    unsigned flailSeed = 1;
    // slam score (bail scoring)
    int slamScore = 0, bestSlam = 0;
    float slamAcc = 0;      // fractional tumble points
    std::vector<std::string> slamParts;
    // score
    int lineScore = 0, totalScore = 0, mult = 1;
    float comboT = 0;
    std::string trickName;
    float trickT = 0;
    std::deque<std::string> comboLog; // last tricks of the current line, newest at the back
    bool lineOpen = false;  // a line is running (comboLog belongs to it)
    int lineTricks = 0;     // tricks logged in the running line (combo challenges)
    bool pendingLand = false;
    float speed = 0;
    float pushAnim = 0;
    float wheelSpin = 0;
    bool prevCrouchKey = false; // crouch key state of the last update (release pops)

    void resetBoardAnim() { flip = F_NONE; flipPhase = 0; boardRoll = boardSpin = boardPitch = 0; }
    bool grindIsSlide() const { return grindDef(grindType).slide; }
    // heading plus the visual body spin and revert (without the switch half turn)
    float visYaw() const { return dispYaw() + bodySpin + revertYaw + slideYaw; }
    // smoothed heading (body, board and camera), physics uses yaw
    float dispYaw() const { return yaw + dispYawOff; }
};

struct Game {
    // body spin in the air: full left stick spins at SPIN_MAX rad/s (2.5 turns/s),
    // the spin rate follows the stick with rate SPIN_DAMP (1/s)
    static constexpr float SPIN_MAX = 2.5f * 6.2831853f, SPIN_DAMP = 7.f;
    // decay rate (1/s) of Skater::dispYawOff / dispPitchOff after a grind joint
    static constexpr float DISP_TURN_RATE = 12.f;
    World world;
    TexSet tex;
    Skater s;
    Particles fx;
    FlickDetector flick;    // right-stick gestures
    // marker
    bool hasMarker = false;
    Vec3 markerPos;
    float markerYaw = 0;
    int spotIdx = -1;       // last session spot visited (N key), -1 = none
    // camera fx
    float shake = 0, flash = 0;
    float fovBoost = 0;
    float trailT = 0;       // wheel trail emit timer
    float landKick = 0;     // set on landing, consumed by the camera (0..1)
    // slow motion: main.cpp multiplies the physics dt by timeScale
    float timeScale = 1.f;
    float slowT = 0;        // real seconds of slow motion left
    Input cur;              // input of the current substep (landing reads stick and brake)
    ChallengeSet challenges; // Spot Challenges, built from world.spots in resetSim
    std::vector<GameEvent> events; // cleared by the reader (main.cpp each frame), capped
    void pushEvent(GameEventType t, float v = 0);
    // Spot Builder (builder.h): dropped objects, rebuilt into the world collision by
    // rebuildDrops. While building the skater stands still and Game::update does nothing.
    std::vector<DropObject> drops;
    bool building = false;
    int buildType = D_KICKER;
    int buildRot = 0;           // quarter turns on top of the skater heading
    float buildDist = 4.f;      // preview distance ahead of the skater (m)
    const char* buildMsg = "";  // result of the last builder action (HUD)
    static constexpr float BUILD_DIST_MIN = 2.5f, BUILD_DIST_MAX = 8.f;
    bool enterBuilder();        // only standing or rolling on the ground, no challenge
    void exitBuilder();
    void cycleDropType(int dir);
    void rotateDrop();
    // turns the skater in place (left stick x) and moves the preview (stick y)
    void aimBuilder(float turn, float dist, float dt);
    // preview: buildDist ahead along the heading, snapped to 0.5 m, facing the heading
    // (snapped to 90 degrees) plus buildRot
    DropObject buildCandidate() const;
    // dropProblem plus the pedestrians (they stand still while building, so nobody can
    // end up inside a new object): SOMEONE IN THE WAY
    const char* placeProblem(const DropObject& o) const;
    const char* buildProblem() const { return placeProblem(buildCandidate()); }
    bool addDrop(const DropObject& o);   // checks placeProblem, appends, rebuilds
    bool placeDrop() { return addDrop(buildCandidate()); }
    bool undoDrop();
    // clear key: the first press only arms (HUD asks to press again), a second press in a
    // row clears everything; any other builder action disarms it
    bool requestClear();
    bool clearArmed = false;
    void clearDrops();          // immediate, no confirmation
    void rebuildDrops();
    // REPLAY EDITOR (replay.h, replay.cpp): Game::update records the last 30 s. While
    // replaying the simulation stands still (update does nothing) and the pose at the
    // playhead is drawn from replaySkater; the live skater is never touched.
    ReplayBuffer replay;
    bool replaying = false;
    bool replayPaused = false;
    float replayT = 0;          // playhead on the replay clock
    int replaySpeedIdx = 2;     // into REPLAY_SPEEDS
    ReplayFrame replayCur;      // frame at the playhead
    Skater replaySkater;        // replayCur applied to a copy of the live skater
    static constexpr int REPLAY_SPEED_COUNT = 4;
    static constexpr float REPLAY_SPEEDS[REPLAY_SPEED_COUNT] = {0.25f, 0.5f, 1.f, 2.f};
    static constexpr float REPLAY_SCRUB = 4.f;   // clip seconds per real second at full stick
    ReplayFrame replayFrame() const;             // live pose (with world-dependent fields)
    bool enterReplay();         // needs two recorded frames, not while building
    void exitReplay();          // live play resumes exactly where it stopped
    void replaySeek(float t);   // clamped to the clip
    void replayAdvance(float realDt);            // plays at replaySpeed(), pauses at the end
    void replayScrub(float rate, float realDt);  // rate -1..1, pauses the playback
    void replayTogglePlay();    // at the end: starts again from the beginning
    void replaySpeedStep(int d);
    float replaySpeed() const { return REPLAY_SPEEDS[replaySpeedIdx]; }
    const Skater& viewSkater() const;            // replayed skater while replaying, else s
    // Ambient life (ambient.h): pedestrians and pigeons, spawned by resetSim with a fixed
    // seed and updated every substep. ambientEnabled = false (tests that need an empty
    // city) skips the update, the collision and the drawing. While replaying they stand
    // still like everything else (Game::update returns early): they are not recorded.
    Ambient ambient;
    bool ambientEnabled = true;
    static constexpr unsigned AMBIENT_SEED = 1234;
    static constexpr float SKATER_R = 0.25f;        // skater radius against pedestrians
    static constexpr float PED_BAIL_SPEED = 3.5f;   // hitting someone faster than this bails
    static constexpr int PED_SLAM_BONUS = 150;      // slam points for taking someone down
    // Skater against the pedestrians: fast (or in the air below head height) bails with
    // WATCH OUT and knocks the pedestrian down, slow pushes the skater out and slows him.
    void collidePedestrians();
    // pedestrians within PED_DRAW_DIST of the camera and all flying or nearby pigeons
    static constexpr float PED_DRAW_DIST = 70.f;
    void drawAmbient(std::vector<DrawItem>& out, const Vec3& camPos) const;
    // skater/board meshes (built once)
    Mesh mCapsule, mSphere, mBox, mDeck, mDeckTop, mTruck, mWheel, mMarker, mFlag;
    Mesh mTaper, mWheelHub, mBolts, mShoeSole, mShoeUpper;
    Mesh mDropMain[D_COUNT], mDropMetal[D_COUNT];   // Spot Builder objects, local frame
    void drawDrops(std::vector<DrawItem>& out) const;

    void init(const TexSet& t);              // GL: meshes + world.build, then resetSim(false)
    // GL-free reset of skater, marker and gesture state. buildWorld = true also runs
    // world.buildCollision() (tests use this instead of init).
    void resetSim(bool buildWorld = true);
    void update(const Input& in, float dt);
    void collectDraws(std::vector<DrawItem>& out) const;

    void doOllie(float power, bool nollie = false);
    void startFlip(Flip f);
    // Picks the grind or slide from the board angle and the right stick (stickX, stickY).
    void tryGrind(float stickX = 0, float stickY = 0);
    void endGrind(bool popOut);
    void startManual(bool nose);
    // Scores the manual if it lasted MANUAL_MIN_TIME and MANUAL_MIN_DIST. A manual right
    // after another manual of the same line (nothing in between) adds no multiplier and
    // no extra trick, so wiggling the stick in and out builds no combo. It also gets no
    // 60-point base, and its per-metre points shrink by MANUAL_REPEAT_RATE with every
    // repeat (x0.5, x0.25, ...): the pushes between two passes win back speed, so
    // chaining short manuals must not pay more than holding one.
    void endManual();
    static constexpr float MANUAL_MIN_TIME = 0.5f, MANUAL_MIN_DIST = 1.0f;
    static constexpr float MANUAL_REPEAT_RATE = 0.5f;
    static constexpr int SLOWMO_LINE = 5000;  // line score (already multiplied) for slow motion
    void endPowerslide();
    void startWallride(const WallHit& h);
    void endWallride(bool wallie);
    void bail(const char* text);
    void land();
    void score(int pts, const std::string& name);
    void logTrick(const std::string& name);
    // Trick name built from parts: SWITCH, NOLLIE, spin, flip, grab.
    std::string airTrickName() const;
    int airParts() const;   // spin + flip + grab parts of the current air trick
    // Shared rolling physics for S_GROUND and S_MANUAL (push, carve, grip, friction,
    // slope, walls, edges). On the ground Skater::vel is the surface tangent velocity
    // (vel.y follows the slope), so convex lips launch the skater along the tangent.
    // Returns false if the state changed (bail, rolled off, launched).
    bool rideGround(const Input& in, float dt, float steer, bool manual);
    void leaveGround(float trickWindow); // S_GROUND / S_MANUAL to S_AIR without a pop
    // Launch off a near-vertical transition: straight up (drifting back over the ramp) when a
    // deck or wall is behind the coping, otherwise keep the speed (spine transfer).
    void vertLaunch(const Vec3& vPre, const Vec3& n);
    static constexpr float LAUNCH_VY = 0.5f;  // min upward surface speed for a lip launch
    static constexpr float VERT_NY = 0.3f;    // normal.y below which a climb turns into vert air
    static constexpr float VERT_DRIFT = 0.6f; // m/s back over the transition on a vert air
    void setMarkerHere();
    void teleportMarker();
    void gotoSpot(int i);
    void startChallenge(int i);              // teleports to the spot and starts the clock
    void abortChallenge();
    void bankLine();                         // moves the running line into the total

    // Skater and board of any pose: the live skater (grindDir = grindBoardDir(), groundN
    // the support normal) or a replayed one (ReplayFrame::grindDir / groundN).
    void drawSkater(std::vector<DrawItem>& out, const Skater& s, const Vec3& grindDir, const Vec3& groundN) const;
    void drawBoard(std::vector<DrawItem>& out, const Mat4& bm, float wheelSpin) const;
    Mat4 boardMatrix(const Skater& s, const Vec3& grindDir, const Vec3& groundN) const;
    void drawMarker(std::vector<DrawItem>& out) const;
    // S_GRIND: displayed board direction (unit, along travel, pitched to the edge slope)
    // with the joint smoothing offsets applied. GL-free (game_sim.cpp).
    Vec3 grindBoardDir() const;
};
