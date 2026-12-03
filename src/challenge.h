// Spot Challenges (GL-free, unit tested): two or three goals per session spot, built
// from World::spots. Game owns a ChallengeSet and feeds it through event hooks from the
// simulation (trick logged, line banked, grind / manual finished, slam score); main.cpp
// opens the session menu that starts them. Only the active challenge listens.
// Location: every attempt fails once the skater leaves AREA_RADIUS around the spot
// (Game calls track() each step after teleports), trick challenges additionally only
// count tricks landed within SPOT_RADIUS.
#pragma once
#include "math3d.h"
#include "world.h"
#include <string>
#include <vector>

enum ChallengeType {
    CH_SCORE_IN_TIME,   // bank target points before the clock runs out
    CH_TRICK_AT_SPOT,   // land a trick whose name contains `trick` near the spot, target times
    CH_GRIND_DISTANCE,  // one grind or slide of at least target metres
    CH_MANUAL_DISTANCE, // one manual of at least target metres
    CH_SLAM_SCORE,      // a bail with a slam score of at least target
    CH_COMBO_LENGTH,    // bank a line with at least target tricks
};
// CS_OPEN = not beaten yet (startable), CS_ACTIVE = running, CS_DONE = beaten once
// (can be replayed for a better value).
enum ChallengeState { CS_OPEN, CS_ACTIVE, CS_DONE };
enum ChallengeResult { CR_NONE, CR_SUCCESS, CR_FAIL };

struct Challenge {
    const char* name;
    int spot;               // index into World::spots
    ChallengeType type;
    const char* trick;      // CH_TRICK_AT_SPOT: part of the trick name, otherwise ""
    float target;
    float timeLimit;        // seconds
    ChallengeState state = CS_OPEN;
    bool beaten = false;    // completed at least once
    float bestValue = 0;    // best progress reached in any attempt
};

struct ChallengeSet {
    static constexpr float SPOT_RADIUS = 28.f;   // CH_TRICK_AT_SPOT: metres around the spot
    // Every challenge type: the attempt fails when the skater is farther than this from
    // the spot (riding away, session marker or spot teleport elsewhere). Large enough for
    // the run-outs of the mega ramp and the hill road.
    static constexpr float AREA_RADIUS = 65.f;
    static constexpr float AREA_WARN = 50.f;     // HUD warning "BACK TO THE SPOT" from here
    static constexpr float BANNER_TIME = 3.f;

    std::vector<Challenge> list;
    std::vector<Vec3> spotPos;          // copy of the spot positions (radius checks)
    std::vector<const char*> spotName;
    int active = -1;                    // running challenge, -1 = none
    float timeLeft = 0;
    float progress = 0;                 // value of the running attempt
    // result banner of the last finished attempt
    int lastIdx = -1;
    ChallengeResult lastResult = CR_NONE;
    float bannerT = 0;
    ChallengeResult pending = CR_NONE;  // not yet polled by Game
    const char* failReason = "";        // "TIME UP" / "LEFT THE SPOT" for the banner
    float spotDist = 0;                 // distance of the skater from the running spot

    // Fills the list from the spots: a hand-written table for the Halvern Bay spots,
    // two generic challenges for any spot the table does not know.
    void build(const std::vector<Spot>& spots);
    void start(int i);
    void abort();
    void update(float dt);              // clock and banner
    void track(const Vec3& pos);        // skater position each step: fails outside AREA_RADIUS
    bool running() const { return active >= 0; }
    const Challenge* current() const { return active >= 0 ? &list[active] : nullptr; }

    // hooks called by Game (game_sim.cpp)
    void onTrick(const std::string& name, int pts, const Vec3& pos);
    void onLand(int linePoints, int lineTricks);  // a line was banked
    void onGrind(float dist);
    void onManual(float dist);
    void onSlam(int score);

    // returns the result of an attempt that finished since the last call (once)
    ChallengeResult pollResult() { ChallengeResult r = pending; pending = CR_NONE; return r; }
    int doneCount() const;
    int spotDone(int spot, int* total = nullptr) const;   // beaten challenges at a spot
    // indices sorted by distance of their spot from pos (nearest first)
    std::vector<int> byDistance(const Vec3& pos) const;
    // "GRIND 3.2 / 6.0 M" style text for challenge i with value v
    std::string progressText(int i, float v) const;
    std::string goalText(int i) const;  // one line description of the goal

private:
    void finish(ChallengeResult r);
    void raise(float v);                // progress = max(progress, v), completes at target
};
