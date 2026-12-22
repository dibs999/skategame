// Board gesture recognizer implementation.
#include "flick_input.h"
#include <cmath>
#include <algorithm>

namespace {
// All distances are in stick units (rim = 1), speeds in units / s, angles in degrees.
constexpr float kLoadDepth      = 0.60f;  // pull this far to put weight on the tail
constexpr float kManualMin      = 0.20f;
constexpr float kManualMax      = 0.56f;
constexpr float kFlickStartVel  = 4.2f;   // inward speed that separates a flick from easing off
constexpr float kFlickFullDist  = 1.05f;  // fire as soon as the flick has travelled this far
constexpr float kFlickMinDist   = 0.58f;  // shortest flick that still counts once it slows down
constexpr float kFlickTimeout   = 0.24f;
constexpr float kStraightHalfAngle = 15.0f; // +- cone around "straight" that is a clean ollie
constexpr float kScoopSide      = 0.40f;  // flick leaves the rim this far off centre = scooped
constexpr float kBigScoopSide   = 0.74f;
constexpr float kAirFlickVel    = 7.0f;
constexpr float kGrabFlickVel   = 12.0f;  // slower motion tweaks the grab instead
constexpr float kRefractory     = 0.16f;
constexpr float kLoadIdleRelease = 2.5f;  // mouse left alone while crouched: stand back up
}

void FlickInput::reset() { *this = FlickInput{}; }

FlickResult FlickInput::take() {
    FlickResult r = m_pending;
    m_pending = FlickResult{};
    return r;
}

FlipKind FlickInput::classifyKeyboardDir(int dx, int dy, bool doubleTap, bool grabbing,
                                      bool lateFlip, bool goofyEffective) {
    // Mirror X for goofy/switch stance so Left/Right stay intuitive relative to toe/heel
    int mx = goofyEffective ? -dx : dx;

    // Out of a grab: toe side flicks a Fingerflip, heel side pushes an Underflip
    if (grabbing) return (mx > 0) ? FLIP_UNDERFLIP : FLIP_FINGERFLIP;

    if (lateFlip) {
        if (mx < 0) return FLIP_LATE_KICK;
        if (mx > 0) return FLIP_LATE_HEEL;
        if (dy < 0) return FLIP_BS_SHUVIT;
        return FLIP_LATE_KICK;
    }

    // 8-way keyboard trick map:
    //   Left: Kickflip (double -> Double Kickflip)
    //   Right: Heelflip (double -> Double Heelflip)
    //   Down: BS Pop Shuvit (double -> 360 Shuvit)
    //   Up: FS Pop Shuvit (double -> Impossible)
    //   Down+Left: 360 Flip (Tre Flip)
    //   Down+Right: Laser Flip
    //   Up+Left: Hardflip (double -> 360 Hardflip)
    //   Up+Right: Inward Heelflip (double -> 360 Inward Heelflip)
    if (dy == 0) {
        if (mx < 0) return doubleTap ? FLIP_DOUBLE_KICK : FLIP_KICKFLIP;
        if (mx > 0) return doubleTap ? FLIP_DOUBLE_HEEL : FLIP_HEELFLIP;
    } else if (mx == 0) {
        if (dy < 0) return doubleTap ? FLIP_360_SHUVIT : FLIP_BS_SHUVIT;
        if (dy > 0) return doubleTap ? FLIP_IMPOSSIBLE : FLIP_FS_SHUVIT;
    } else if (dy < 0) {
        if (mx < 0) return doubleTap ? FLIP_VARIAL_KICK : FLIP_TRE_FLIP;
        if (mx > 0) return doubleTap ? FLIP_VARIAL_HEEL : FLIP_LASER_FLIP;
    } else { // dy > 0
        if (mx < 0) return doubleTap ? FLIP_360_HARDFLIP : FLIP_HARDFLIP;
        if (mx > 0) return doubleTap ? FLIP_360_INWARD_HEEL : FLIP_INWARD_HEEL;
    }
    return FLIP_KICKFLIP;
}

FlipKind FlickInput::classifyFlick(Vec2 start, Vec2 dir, float sweep) {
    // Angle from straight ahead, negative = toe side (kickflip), positive = heel side
    const float a = std::atan2(dir.x, std::max(dir.y, 1e-4f)) * RAD2DEG;
    const float side = start.x;
    const float absSide = std::fabs(side);
    const float absSweep = std::fabs(sweep);

    if (absSide < kScoopSide) {
        if (a < -kStraightHalfAngle) return FLIP_KICKFLIP;
        if (a >  kStraightHalfAngle) return FLIP_HEELFLIP;
        return FLIP_OLLIE;
    }

    const bool big = (absSide > kBigScoopSide);
    if (side > 0.0f) {
        // Backside scoop
        if (a < -20.0f) return big ? FLIP_TRE_FLIP : FLIP_VARIAL_KICK;
        if (a >  20.0f) return (absSweep > 1.2f) ? FLIP_360_INWARD_HEEL : FLIP_INWARD_HEEL;
        return big ? FLIP_360_SHUVIT : FLIP_BS_SHUVIT;
    }
    // Frontside scoop
    if (a >  20.0f) return big ? FLIP_LASER_FLIP : FLIP_VARIAL_HEEL;
    if (a < -20.0f) return (absSweep > 1.2f) ? FLIP_360_HARDFLIP : FLIP_HARDFLIP;
    return FLIP_FS_SHUVIT;
}

void FlickInput::fire(FlipKind kind, bool nollie, float peakSpeed, Vec2 dir) {
    m_pending.triggered = true;
    m_pending.flip = (kind == FLIP_OLLIE && nollie) ? FLIP_NOLLIE : kind;
    m_pending.isNollie = nollie;
    m_pending.flickSpeed = clampf((peakSpeed - 5.0f) / 17.0f, 0.0f, 1.0f);
    m_pending.popPower = clampf(0.36f + m_crouchLoad * 0.40f + m_pending.flickSpeed * 0.24f, 0.36f, 1.0f);
    m_pending.flickDir = dir.normalized();

    m_phase = PH_IDLE;
    m_crouchLoad = 0.0f;
    m_manualIntent = 0;
    m_manualHoldTimer = 0.0f;
    m_refractory = kRefractory;
}

void FlickInput::update(const InputState& in, float realDt, const FlickContext& ctx) {
    const float dt = clampf(realDt, 1e-4f, 0.05f);
    m_catchPulse = false;

    if (ctx.airborne != m_wasAirborne) {
        // Taking off or landing starts a fresh gesture; a soft pull made in the air carries over
        // so it can land in a manual.
        m_phase = PH_IDLE;
        m_crouchLoad = 0.0f;
        m_wasAirborne = ctx.airborne;
    }

    if (m_wasGrabbing && !ctx.grabbing && m_usingMouse) m_stick = {0.0f, 0.0f}; // hand lets go
    m_wasGrabbing = ctx.grabbing;

    if (in.rightStickActive) {
        m_usingMouse = false;
        m_idleTime = 0.0f;
        m_active = true;
        m_trailFade = 0.55f;
        step(in.rightStick, in.rightStick - m_stick, dt, ctx);
    } else if (in.mouseFlickHeld) {
        m_usingMouse = true;
        float moved = 0.0f;
        int events = 0;
        for (int i = 0; i < in.mouseSampleCount; i++) {
            moved += in.mouseSamples[i].d.len();
            events += std::max(1, in.mouseSamples[i].events);
        }
        m_idleTime = (moved > 0.004f) ? 0.0f : (m_idleTime + dt);

        if (m_refractory > 0.0f) {
            // Swallow the follow-through: the hand is still travelling after the flick
            m_refractory = (moved / dt > 2.5f) ? std::max(m_refractory - dt * 0.5f, 0.0f)
                                               : std::max(m_refractory - dt * 2.0f, 0.0f);
            m_stick = {0.0f, 0.0f};
            step(m_stick, {0.0f, 0.0f}, dt, ctx);
        } else if (in.mouseSampleCount > 0) {
            for (int i = 0; i < in.mouseSampleCount; i++) {
                const Vec2 d = in.mouseSamples[i].d;
                const float sub = dt * (float)std::max(1, in.mouseSamples[i].events) / (float)events;
                Vec2 t = m_stick + d;
                const float l = t.len();
                if (l > 1.0f) t = t * (1.0f / l); // round gate, like a real stick
                step(t, d, sub, ctx);
                if (m_pending.triggered) break;
            }
        } else {
            // A mouse has no spring: recentre by itself, except where resting is meaningful
            Vec2 t = m_stick;
            const bool inManualBand = std::fabs(t.y) > kManualMin && std::fabs(t.y) < kManualMax &&
                                      std::fabs(t.x) < 0.45f && (ctx.canManual || ctx.airborne);
            const bool hold = ctx.grabbing || inManualBand ||
                              (m_phase != PH_IDLE && m_idleTime < kLoadIdleRelease);
            if (!hold && m_idleTime > 0.10f) t = t * std::exp(-7.0f * dt);
            step(t, {0.0f, 0.0f}, dt, ctx);
        }
        if (m_stick.len() > 0.10f || moved > 0.004f) {
            m_active = true;
            m_trailFade = 0.55f;
        }
    } else {
        // Nothing connected to the stick: spring back
        step(m_stick * std::exp(-16.0f * dt), {0.0f, 0.0f}, dt, ctx);
    }

    m_trailFade = std::max(0.0f, m_trailFade - dt);
    if (m_trailFade <= 0.0f && m_stick.len() < 0.05f) {
        m_active = false;
        m_ringCount = 0;
    }
}

void FlickInput::step(Vec2 target, Vec2 delta, float dt, const FlickContext& ctx) {
    m_time += dt;
    m_delta = delta;
    m_prevStick = m_stick;
    m_stick = target;
    if (!m_usingMouse) m_refractory = std::max(0.0f, m_refractory - dt);

    // ~12 ms velocity filter: rejects single-event spikes, still follows a 60 ms flick
    const Vec2 raw = (m_stick - m_prevStick) * (1.0f / std::max(dt, 1e-4f));
    const float k = 1.0f - std::exp(-dt / 0.012f);
    m_vel = m_vel + (raw - m_vel) * k;
    m_handVel = m_handVel + (m_delta * (1.0f / std::max(dt, 1e-4f)) - m_handVel) * k;

    pushTrail();
    if (m_pending.triggered) return;
    if (ctx.airborne) stepAir(m_vel.len(), ctx);
    else              stepGround(dt, m_vel.len(), ctx);
}

void FlickInput::stepAir(float speed, const FlickContext& ctx) {
    m_phase = PH_IDLE;
    m_crouchLoad = 0.0f;

    // Slow half pull in the air = set up a manual / 5-0 / nosegrind for the landing
    m_manualIntent = 0;
    if (!ctx.grabbing && speed < 3.0f && std::fabs(m_stick.x) < 0.5f) {
        if (m_stick.y < -kManualMin)     m_manualIntent = +1;
        else if (m_stick.y > kManualMin) m_manualIntent = -1;
    }

    if (m_refractory > 0.0f) return;
    const float needSpeed = ctx.grabbing ? kGrabFlickVel : kAirFlickVel;
    if (speed < needSpeed || m_stick.len() < 0.62f) return;

    float sx = ctx.mirrored ? -m_stick.x : m_stick.x;
    FlipKind kind;
    if (ctx.grabbing) {
        kind = (sx > 0.0f && std::fabs(sx) >= std::fabs(m_stick.y)) ? FLIP_UNDERFLIP : FLIP_FINGERFLIP;
    } else if (std::fabs(sx) >= std::fabs(m_stick.y) * 0.7f) {
        kind = (sx < 0.0f) ? FLIP_LATE_KICK : FLIP_LATE_HEEL;
    } else {
        if (m_stick.y < 0.0f) m_catchPulse = true;
        kind = (m_stick.y < 0.0f) ? FLIP_BS_SHUVIT : FLIP_FS_SHUVIT;
    }
    fire(kind, false, speed, m_stick);
    m_pending.popPower = 0.7f;
}

void FlickInput::stepGround(float dt, float speed, const FlickContext& ctx) {
    // Manual zone: a held half pull while rolling
    m_manualIntent = 0;
    if (m_phase == PH_IDLE && std::fabs(m_stick.x) < 0.45f && speed < 2.2f &&
        std::fabs(m_stick.y) > kManualMin && std::fabs(m_stick.y) < kManualMax) {
        m_manualHoldTimer += dt;
        if (m_manualHoldTimer > 0.09f && ctx.canManual) m_manualIntent = (m_stick.y < 0.0f) ? +1 : -1;
    } else {
        m_manualHoldTimer = 0.0f;
    }

    if (m_refractory > 0.0f) {
        m_crouchLoad = dampf(m_crouchLoad, 0.0f, 16.0f, dt);
        return;
    }

    if (m_phase == PH_IDLE) {
        m_crouchLoad = dampf(m_crouchLoad, 0.0f, 10.0f, dt);
        if (std::fabs(m_stick.y) > kLoadDepth) {
            m_phase = PH_LOADED;
            m_nollieLoad = (m_stick.y > 0.0f);
            m_loadTimer = 0.0f;
            m_sweep = 0.0f;
        }
        return;
    }

    // Crouch depth follows how long and how far the board is loaded
    m_loadTimer += dt;
    if (m_prevStick.len() > 0.35f && m_stick.len() > 0.35f) {
        const float da = wrapAngle(std::atan2(m_stick.y, m_stick.x) -
                                   std::atan2(m_prevStick.y, m_prevStick.x));
        if (std::fabs(da) < 1.2f) m_sweep += da;
    }
    if (m_phase == PH_LOADED) {
        m_crouchLoad = clampf(m_crouchLoad + dt * 4.2f, 0.22f, clampf(m_stick.len(), 0.4f, 1.0f));

        // Half a turn around the rim without ever cutting across: the board wraps the back foot
        const bool opposite = m_nollieLoad ? (m_stick.y < -0.45f) : (m_stick.y > 0.45f);
        if (opposite && std::fabs(m_sweep) > 1.9f && m_stick.len() > 0.72f) {
            if (m_loadTimer < 0.9f || speed > 4.0f) fire(FLIP_IMPOSSIBLE, m_nollieLoad, std::max(speed, 8.0f), m_stick);
            else m_phase = PH_IDLE;
            return;
        }

        const Vec2 rim = m_prevStick.normalized();
        const float inward = -m_handVel.dot(rim);
        const float along = m_nollieLoad ? -m_handVel.y : m_handVel.y; // towards the far end of the board
        // Leaving the rim inwards is a flick. So is a fast stroke straight up the board from a
        // scooped position (hardflip, inward heel), even though the gate makes it slide along the rim.
        const bool leaving = (inward > kFlickStartVel && along > 1.5f);
        const bool upBoard = (along > kFlickStartVel * 1.25f && std::fabs(m_handVel.x) < along * 0.85f);
        if (leaving || upBoard) {
            m_phase = PH_FLICKING;
            m_flickHeading = m_handVel.normalized();
            m_flickOnRim = !leaving;
            m_flickStart = m_prevStick;
            m_flickPath = m_delta;
            m_flickTimer = 0.0f;
            m_flickPeak = m_handVel.len();
            m_flickSweep = m_sweep;
        } else if (m_stick.len() < 0.30f) {
            // Eased back to the middle: stand up without popping
            m_phase = PH_IDLE;
        }
        return;
    }

    // PH_FLICKING
    m_flickTimer += dt;
    speed = m_handVel.len();
    m_flickPeak = std::max(m_flickPeak, speed);
    m_flickPath += m_delta;
    const Vec2 d = m_flickPath;
    const float dist = d.len();
    const bool slowed = speed < m_flickPeak * 0.55f;
    if (dist >= kFlickFullDist || (dist >= kFlickMinDist && slowed) ||
        (dist >= kFlickMinDist && m_flickTimer > 0.14f)) {
        const float mx = ctx.mirrored ? -1.0f : 1.0f;
        const float my = m_nollieLoad ? -1.0f : 1.0f;
        const FlipKind kind = classifyFlick({m_flickStart.x * mx, m_flickStart.y * my},
                                            {d.x * mx, d.y * my}, m_flickSweep);
        fire(kind, m_nollieLoad, m_flickPeak, d);
    } else if (m_flickOnRim && dist > 0.3f && m_handVel.normalized().dot(m_flickHeading) < 0.87f) {
        // The hand is curving around the rim, not flicking: keep scooping
        m_phase = PH_LOADED;
    } else if (slowed || m_flickTimer > kFlickTimeout) {
        // Never became a flick: fall back to crouching or standing
        const bool stillLoaded = m_stick.len() > 0.70f ||
                                 (m_nollieLoad ? (m_stick.y > 0.30f) : (m_stick.y < -0.30f));
        m_phase = stillLoaded ? PH_LOADED : PH_IDLE;
    }
}

void FlickInput::pushTrail() {
    if (!m_active && m_stick.len() < 0.05f) return;
    bool pushNew = (m_ringCount == 0);
    if (!pushNew) {
        const Sample& last = m_ring[(m_ringHead + RING_SIZE - 1) % RING_SIZE];
        pushNew = (m_stick - last.p).len() > 0.03f || (m_time - last.t) > 0.025f;
    }
    if (pushNew) {
        m_ring[m_ringHead] = {m_stick, m_time};
        m_ringHead = (m_ringHead + 1) % RING_SIZE;
        if (m_ringCount < RING_SIZE) m_ringCount++;
    }
}

void FlickInput::fillHudTrail(Vec2* outTrail, int maxCount, int& outCount) const {
    outCount = 0;
    if (!outTrail || maxCount <= 0 || m_ringCount == 0 || !m_active) return;

    // Collect recent samples within 0.38s window
    int start = (m_ringHead + RING_SIZE - m_ringCount) % RING_SIZE;
    int validStart = 0;
    for (int i = 0; i < m_ringCount; i++) {
        int idx = (start + i) % RING_SIZE;
        if (m_time - m_ring[idx].t <= 0.38f) {
            validStart = i;
            break;
        }
        validStart = m_ringCount;
    }
    int avail = m_ringCount - validStart;
    if (avail <= 0) return;

    int step = std::max(1, avail / maxCount);
    for (int i = validStart; i < m_ringCount && outCount < maxCount; i += step) {
        int idx = (start + i) % RING_SIZE;
        outTrail[outCount++] = m_ring[idx].p;
    }
    // Ensure the newest point is always included
    int newest = (m_ringHead + RING_SIZE - 1) % RING_SIZE;
    if (outCount > 0 && (outTrail[outCount - 1] - m_ring[newest].p).len2() > 1e-5f) {
        if (outCount < maxCount) outTrail[outCount++] = m_ring[newest].p;
        else outTrail[outCount - 1] = m_ring[newest].p;
    }
}
