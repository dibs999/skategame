// Replay recording for the REPLAY EDITOR: a ring of the last 30 s of skater, board and
// loose board poses, sampled at a fixed rate on real time (so slow motion stays slow in
// the replay). GL-free, unit tested in tests/test_game.cpp.
//
// A ReplayFrame holds exactly what Game::drawSkater / drawBoard / boardMatrix read, plus
// the grind board direction and the ground normal (both depend on the world, which may
// change with the Spot Builder), so a replayed pose never touches the world or the live
// skater. Game::update records one frame every 1/RATE real seconds before it steps.
#pragma once
#include "math3d.h"
#include <vector>

struct Skater;

struct ReplayFrame {
    float t = 0;            // replay clock (real seconds since the reset)
    float simT = 0;         // simulated seconds since the reset
    float timeScale = 1;    // slow motion factor of the frame
    Vec3 pos{0, 0, 0}, vel{0, 0, 0};
    float yaw = 0, dispYawOff = 0, dispPitchOff = 0;
    float bodySpin = 0, revertYaw = 0, slideYaw = 0;
    int state = 0;          // SState
    float crouchVis = 0, lean = 0;
    int flip = 0;           // Flip
    float boardRoll = 0, boardSpin = 0, boardPitch = 0;
    int grab = 0;           // Grab
    int grindEdge = -1;
    int grindType = 0;      // GrindType
    float grindSide = 1, balance = 0;
    bool grindRail = false; // grinding a rail (audio)
    bool manualNose = false;
    float manualPitch = 0;
    bool powerslide = false, switchStance = false;
    Vec3 wallN{0, 0, 0};
    float bailT = 0;
    Vec3 loosePos{0, 0, 0};
    float looseSpin = 0;
    unsigned flailSeed = 1;
    float pushAnim = 0, wheelSpin = 0;
    Vec3 grindDir{1, 0, 0}; // displayed board direction on the edge (Game::grindBoardDir)
    Vec3 groundN{0, 1, 0};  // surface normal under the board (ground and manual)
    char label[40] = {0};   // trick popup of the frame (Skater::trickName)
    bool cut = false;       // first frame after a break (Spot Builder): no blend into it
};

// Angle a + k * (b - a) along the shorter way round (handles the +pi / -pi wrap).
float lerpAngle(float a, float b, float k);

// Copies the pose fields of a frame onto a skater (other fields are left alone).
void applyFrame(const ReplayFrame& f, Skater& out);

struct ReplayBuffer {
    static constexpr float RATE = 60.f;            // frames per real second
    static constexpr float LENGTH = 30.f;          // seconds kept
    static constexpr int CAP = 1800;               // RATE * LENGTH
    // frames further apart than this are a teleport: no position blend across them
    static constexpr float CUT_DIST = 2.5f;

    std::vector<ReplayFrame> ring;  // allocated on the first record (CAP frames)
    int head = 0;                   // index of the next write
    int count = 0;
    float clock = 0;                // replay clock (real seconds)
    float simClock = 0;             // simulated seconds
    float due = 0;                  // real seconds until the next frame is due
    bool cutNext = false;           // the next frame recorded by tick is a cut

    void clear();
    // the recording is interrupted here (Spot Builder): the next frame starts a new shot,
    // sample does not blend across it
    void markCut() { if (count) cutNext = true; }
    void record(const ReplayFrame& f);
    // frame of the skater at time t (grind direction along the heading, flat ground)
    void record(const Skater& s, float t);
    // Game::update hook: records f if a frame is due, then advances both clocks.
    // Returns true if f was recorded (f.t / f.simT are set here). advance() only moves
    // the clocks (Game::update calls it when no frame is due, so it skips building f).
    bool frameDue() const { return due <= 1e-5f; }
    bool tick(ReplayFrame f, float realDt, float simDt);
    void advance(float realDt, float simDt);
    int size() const { return count; }
    const ReplayFrame& at(int i) const;            // 0 = oldest
    float startTime() const { return count ? at(0).t : 0.f; }
    float endTime() const { return count ? at(count - 1).t : 0.f; }
    float duration() const { return endTime() - startTime(); }
    // Pose at time t (clamped to the clip): positions blend linearly, angles the short
    // way round, discrete fields (state, flip, grab, grind type, label ...) come from
    // the nearer frame. No blend across a cut frame or a teleport (CUT_DIST): the whole
    // pose comes from the nearer frame. False if nothing is recorded.
    bool sample(float t, ReplayFrame& out) const;
    bool sample(float t, Skater& out) const;
};
