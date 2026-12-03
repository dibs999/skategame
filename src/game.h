// Game state: skater physics, trick/grind systems, bail, scoring, session marker,
// particles, and the animated skater + board model. Simulation lives in game_sim.cpp
// (GL-free, unit tested), drawing and mesh setup in game.cpp.
#pragma once
#include "math3d.h"
#include "world.h"
#include "glcore.h"
#include "texgen.h"
#include "flick.h"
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

enum SState { S_GROUND, S_AIR, S_GRIND, S_BAIL };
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
    // grind
    int grindEdge = -1;
    float grindT = 0;       // param along edge
    float balance = 0;      // -1..1, |1| = bail
    float grindDist = 0;
    bool grindBoardslide = false;
    // bail
    float bailT = 0;
    std::string bailText;
    Board looseBoard;
    unsigned flailSeed = 1;
    // score
    int lineScore = 0, totalScore = 0, mult = 1;
    float comboT = 0;
    std::string trickName;
    float trickT = 0;
    bool pendingLand = false;
    float speed = 0;
    float pushAnim = 0;
    float wheelSpin = 0;
    bool prevCrouchKey = false; // crouch key state of the last update (release pops)

    void resetBoardAnim() { flip = F_NONE; flipPhase = 0; boardRoll = boardSpin = boardPitch = 0; }
};

struct Game {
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
    // skater/board meshes (built once)
    Mesh mCapsule, mSphere, mBox, mDeck, mDeckTop, mTruck, mWheel, mMarker, mFlag;
    Mesh mTaper, mWheelHub, mBolts, mShoeSole, mShoeUpper;

    void init(const TexSet& t);              // GL: meshes + world.build, then resetSim(false)
    // GL-free reset of skater, marker and gesture state. buildWorld = true also runs
    // world.buildCollision() (tests use this instead of init).
    void resetSim(bool buildWorld = true);
    void update(const Input& in, float dt);
    void collectDraws(std::vector<DrawItem>& out) const;

    void doOllie(float power, bool nollie = false);
    void startFlip(Flip f);
    void tryGrind();
    void endGrind(bool popOut);
    void bail(const char* text);
    void land();
    void score(int pts, const char* name);
    void setMarkerHere();
    void teleportMarker();
    void gotoSpot(int i);

    void drawSkater(std::vector<DrawItem>& out) const;
    void drawBoard(std::vector<DrawItem>& out, const Mat4& bm, bool loose) const;
    Mat4 boardMatrix() const;
};
