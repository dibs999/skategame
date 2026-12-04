// Replay ring buffer, frame sampling and the Game side of the REPLAY EDITOR (see
// replay.h). No GL calls, unit tested.
#include "replay.h"
#include "game.h"
#include <algorithm>
#include <cmath>
#include <cstring>

float lerpAngle(float a, float b, float k) {
    return a + wrapAngle(b - a) * k;
}

void applyFrame(const ReplayFrame& f, Skater& o) {
    o.pos = f.pos; o.vel = f.vel;
    o.speed = std::hypot(f.vel.x, f.vel.z);
    o.yaw = f.yaw; o.dispYawOff = f.dispYawOff; o.dispPitchOff = f.dispPitchOff;
    o.bodySpin = f.bodySpin; o.revertYaw = f.revertYaw; o.slideYaw = f.slideYaw;
    o.state = f.state;
    o.crouchVis = f.crouchVis; o.lean = f.lean;
    o.flip = (Flip)f.flip;
    o.boardRoll = f.boardRoll; o.boardSpin = f.boardSpin; o.boardPitch = f.boardPitch;
    o.grab = (Grab)f.grab;
    o.grindEdge = f.grindEdge;
    o.grindType = (GrindType)f.grindType;
    o.grindSide = f.grindSide; o.balance = f.balance;
    o.manualNose = f.manualNose; o.manualPitch = f.manualPitch;
    o.powerslide = f.powerslide; o.switchStance = f.switchStance;
    o.wallN = f.wallN;
    o.bailT = f.bailT;
    o.looseBoard.pos = f.loosePos; o.looseBoard.spin = f.looseSpin;
    o.flailSeed = f.flailSeed;
    o.pushAnim = f.pushAnim; o.wheelSpin = f.wheelSpin;
    o.trickName = f.label;
    o.trickT = f.label[0] ? 1.f : 0.f;
}

void ReplayBuffer::clear() {
    head = count = 0;
    clock = simClock = due = 0;
    cutNext = false;
}

// pose fields of the skater (grind direction along the heading, flat ground)
static ReplayFrame poseFrame(const Skater& s) {
    ReplayFrame f;
    f.pos = s.pos; f.vel = s.vel;
    f.yaw = s.yaw; f.dispYawOff = s.dispYawOff; f.dispPitchOff = s.dispPitchOff;
    f.bodySpin = s.bodySpin; f.revertYaw = s.revertYaw; f.slideYaw = s.slideYaw;
    f.state = s.state;
    f.crouchVis = s.crouchVis; f.lean = s.lean;
    f.flip = s.flip;
    f.boardRoll = s.boardRoll; f.boardSpin = s.boardSpin; f.boardPitch = s.boardPitch;
    f.grab = s.grab;
    f.grindEdge = s.grindEdge;
    f.grindType = s.grindType;
    f.grindSide = s.grindSide; f.balance = s.balance;
    f.manualNose = s.manualNose; f.manualPitch = s.manualPitch;
    f.powerslide = s.powerslide; f.switchStance = s.switchStance;
    f.wallN = s.wallN;
    f.bailT = s.bailT;
    f.loosePos = s.looseBoard.pos; f.looseSpin = s.looseBoard.spin;
    f.flailSeed = s.flailSeed;
    f.pushAnim = s.pushAnim; f.wheelSpin = s.wheelSpin;
    float h = s.dispYaw();
    f.grindDir = {std::cos(h), 0, std::sin(h)};
    if (s.trickT > 0) {
        std::strncpy(f.label, s.trickName.c_str(), sizeof f.label - 1);
        f.label[sizeof f.label - 1] = 0;
    }
    return f;
}

void ReplayBuffer::record(const ReplayFrame& f) {
    if ((int)ring.size() != CAP) ring.assign(CAP, ReplayFrame());
    ring[head] = f;
    head = (head + 1) % CAP;
    count = std::min(count + 1, CAP);
}

void ReplayBuffer::record(const Skater& s, float t) {
    ReplayFrame f = poseFrame(s);
    f.t = t;
    f.simT = t;
    record(f);
}

bool ReplayBuffer::tick(ReplayFrame f, float realDt, float simDt) {
    bool rec = frameDue();
    if (rec) {
        f.t = clock;
        f.simT = simClock;
        f.cut = cutNext;
        cutNext = false;
        record(f);
        due += 1.f / RATE;
        if (due < 0) due = 0;            // long steps: at most one frame per step
    }
    advance(realDt, simDt);
    return rec;
}

void ReplayBuffer::advance(float realDt, float simDt) {
    due -= realDt;
    clock += realDt;
    simClock += simDt;
}

const ReplayFrame& ReplayBuffer::at(int i) const {
    int first = (head - count + CAP) % CAP;
    return ring[(first + i) % CAP];
}

bool ReplayBuffer::sample(float t, ReplayFrame& out) const {
    if (count == 0) return false;
    if (t <= startTime() || count == 1) { out = at(0); return true; }
    if (t >= endTime()) { out = at(count - 1); return true; }
    // binary search for the last frame at or before t
    int lo = 0, hi = count - 1;
    while (hi - lo > 1) {
        int mid = (lo + hi) / 2;
        if (at(mid).t <= t) lo = mid; else hi = mid;
    }
    const ReplayFrame& a = at(lo);
    const ReplayFrame& b = at(hi);
    float span = b.t - a.t;
    float k = span > 1e-6f ? clampf((t - a.t) / span, 0.f, 1.f) : 0.f;
    out = k < 0.5f ? a : b;              // discrete fields from the nearer frame
    out.t = t;
    out.simT = lerpf(a.simT, b.simT, k);
    out.timeScale = lerpf(a.timeScale, b.timeScale, k);
    if (b.cut || (b.pos - a.pos).len() > CUT_DIST) return true;   // cut or teleport: no blend
    out.pos = a.pos.lerp(b.pos, k);
    out.vel = a.vel.lerp(b.vel, k);
    out.loosePos = a.loosePos.lerp(b.loosePos, k);
    out.wallN = a.wallN.lerp(b.wallN, k);
    out.grindDir = a.grindDir.lerp(b.grindDir, k);
    out.groundN = a.groundN.lerp(b.groundN, k);
    if (out.grindDir.len() > 1e-4f) out.grindDir = out.grindDir.normalized();
    if (out.groundN.len() > 1e-4f) out.groundN = out.groundN.normalized();
    out.yaw = lerpAngle(a.yaw, b.yaw, k);
    out.dispYawOff = lerpAngle(a.dispYawOff, b.dispYawOff, k);
    out.dispPitchOff = lerpAngle(a.dispPitchOff, b.dispPitchOff, k);
    out.bodySpin = lerpAngle(a.bodySpin, b.bodySpin, k);
    out.revertYaw = lerpAngle(a.revertYaw, b.revertYaw, k);
    out.slideYaw = lerpAngle(a.slideYaw, b.slideYaw, k);
    out.boardRoll = lerpAngle(a.boardRoll, b.boardRoll, k);
    out.boardSpin = lerpAngle(a.boardSpin, b.boardSpin, k);
    out.boardPitch = lerpAngle(a.boardPitch, b.boardPitch, k);
    out.manualPitch = lerpAngle(a.manualPitch, b.manualPitch, k);
    out.looseSpin = lerpAngle(a.looseSpin, b.looseSpin, k);
    out.wheelSpin = lerpAngle(a.wheelSpin, b.wheelSpin, k);
    out.crouchVis = lerpf(a.crouchVis, b.crouchVis, k);
    out.lean = lerpf(a.lean, b.lean, k);
    out.balance = lerpf(a.balance, b.balance, k);
    out.bailT = lerpf(a.bailT, b.bailT, k);
    out.pushAnim = lerpf(a.pushAnim, b.pushAnim, k);
    return true;
}

bool ReplayBuffer::sample(float t, Skater& out) const {
    ReplayFrame f;
    if (!sample(t, f)) return false;
    applyFrame(f, out);
    return true;
}

// ---------------------------------------------------------------- Game side

ReplayFrame Game::replayFrame() const {
    ReplayFrame f = poseFrame(s);
    f.timeScale = timeScale;
    bool edge = s.grindEdge >= 0 && s.grindEdge < (int)world.edges.size();
    f.grindRail = s.state == S_GRIND && edge && world.edges[s.grindEdge].rail;
    f.grindDir = grindBoardDir();
    if (s.state == S_GROUND || s.state == S_MANUAL) f.groundN = world.supportNormal(s.pos.x, s.pos.z, s.pos.y);
    return f;
}

bool Game::enterReplay() {
    if (building || replaying || replay.size() < 2) return false;
    replaying = true;
    replayPaused = false;
    replaySpeedIdx = 2;
    replaySkater = s;
    replaySeek(replay.startTime());
    return true;
}

void Game::exitReplay() { replaying = false; }

void Game::replaySeek(float t) {
    replayT = clampf(t, replay.startTime(), replay.endTime());
    replay.sample(replayT, replayCur);
    applyFrame(replayCur, replaySkater);
}

void Game::replayAdvance(float realDt) {
    if (!replaying || replayPaused) return;
    float t = replayT + realDt * replaySpeed();
    if (t >= replay.endTime()) { t = replay.endTime(); replayPaused = true; }   // stop at the end
    replaySeek(t);
}

void Game::replayScrub(float rate, float realDt) {
    if (!replaying || rate == 0.f) return;
    replayPaused = true;                 // scrubbing holds the playback
    replaySeek(replayT + rate * REPLAY_SCRUB * realDt);
}

void Game::replayTogglePlay() {
    if (!replaying) return;
    if (replayPaused && replayT >= replay.endTime() - 1e-4f) replaySeek(replay.startTime());   // replay again
    replayPaused = !replayPaused;
}

void Game::replaySpeedStep(int d) {
    replaySpeedIdx = std::max(0, std::min(REPLAY_SPEED_COUNT - 1, replaySpeedIdx + d));
}

const Skater& Game::viewSkater() const { return replaying ? replaySkater : s; }
