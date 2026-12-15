// EA Skate 3 Flick-It gesture recognizer implementation.
#include "flickit.h"
#include <cmath>
#include <algorithm>

void FlickIt::reset() {
    m_ringHead = 0;
    m_ringCount = 0;
    m_time = 0.0f;
    m_stick = {0.0f, 0.0f};
    m_prevStick = {0.0f, 0.0f};
    m_active = false;
    m_crouchLoad = 0.0f;
    m_nollieLoad = false;
    m_loaded = false;
    m_loadTimer = 0.0f;
    m_scoopAngle = 0.0f;
    m_peakNegX = 0.0f;
    m_peakPosX = 0.0f;
    m_manualHoldTimer = 0.0f;
    m_manualIntent = 0;
    m_cooldown = 0.0f;
    m_trailFade = 0.0f;
}

FlipKind FlickIt::classifyKeyboardDir(int dx, int dy, bool doubleTap, bool grabbing,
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

    // 8-way EA Skate 3 keyboard trick map:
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

FlickResult FlickIt::update(const InputState& in, float dt, bool airborne, bool grabbing, bool goofyEffective) {
    FlickResult res;
    m_time += dt;
    m_cooldown = std::max(0.0f, m_cooldown - dt);
    m_prevStick = m_stick;

    // 1. Acquire virtual 2D Flick-It stick position from Gamepad RS or Mouse Flick-It
    bool usingPad = in.rightStickActive;
    bool usingMouse = in.mouseFlickHeld || in.pointerLocked;

    if (usingPad) {
        m_stick = in.rightStick;
        m_active = true;
        m_trailFade = 0.55f;
    } else if (usingMouse) {
        m_stick += in.mouseFlickDelta;
        float l = m_stick.len();
        if (l > 1.0f) m_stick = m_stick * (1.0f / l);
        // Gentle centering when mouse isn't actively dragged
        if (in.mouseFlickDelta.len2() < 1e-6f && !in.mouseFlickHeld) {
            m_stick = m_stick * std::exp(-5.0f * dt);
        }
        if (in.mouseFlickDelta.len2() > 1e-5f || m_stick.len() > 0.14f) {
            m_active = true;
            m_trailFade = 0.55f;
        }
    } else {
        m_stick = m_stick * std::exp(-12.0f * dt);
        if (m_stick.len() < 0.03f) m_stick = {0.0f, 0.0f};
        m_trailFade = std::max(0.0f, m_trailFade - dt);
        if (m_trailFade <= 0.0f) {
            m_active = false;
            m_ringCount = 0;
        }
    }

    // Record ring sample when active
    if (m_active) {
        bool pushNew = (m_ringCount == 0);
        if (!pushNew) {
            int lastIdx = (m_ringHead + RING_SIZE - 1) % RING_SIZE;
            float dist = (m_stick - m_ring[lastIdx].p).len();
            float elapsed = m_time - m_ring[lastIdx].t;
            if (dist > 0.04f || elapsed > 0.025f) pushNew = true;
        }
        if (pushNew) {
            m_ring[m_ringHead] = {m_stick, m_time};
            m_ringHead = (m_ringHead + 1) % RING_SIZE;
            if (m_ringCount < RING_SIZE) m_ringCount++;
        }
    }

    Vec2 vel = (dt > 1e-5f) ? ((m_stick - m_prevStick) * (1.0f / dt)) : Vec2{0, 0};
    float speed = vel.len();
    float mag = m_stick.len();

    // 2. Manual half-hold zone (on ground only, steady hold between 0.20 and 0.62)
    m_manualIntent = 0;
    if (!airborne && !m_loaded && m_cooldown <= 0.0f) {
        if (m_stick.y < -0.18f && m_stick.y > -0.62f && std::fabs(m_stick.x) < 0.45f && speed < 1.8f) {
            m_manualHoldTimer += dt;
            if (m_manualHoldTimer > 0.07f) m_manualIntent = +1; // Tail manual
        } else if (m_stick.y > 0.18f && m_stick.y < 0.62f && std::fabs(m_stick.x) < 0.45f && speed < 1.8f) {
            m_manualHoldTimer += dt;
            if (m_manualHoldTimer > 0.07f) m_manualIntent = -1; // Nose manual
        } else {
            m_manualHoldTimer = 0.0f;
        }
    } else {
        m_manualHoldTimer = 0.0f;
    }

    // 3. Airborne flicks: Late Flips & Fingerflips
    if (airborne) {
        m_loaded = false;
        m_crouchLoad = dampf(m_crouchLoad, 0.0f, 14.0f, dt);
        if (m_cooldown <= 0.0f && speed > 5.5f && mag > 0.55f) {
            float sx = goofyEffective ? -m_stick.x : m_stick.x;
            res.triggered = true;
            res.flickDir = m_stick.normalized();
            res.popPower = 0.7f;
            if (grabbing) {
                res.flip = (sx > 0.0f && std::fabs(sx) >= std::fabs(m_stick.y)) ? FLIP_UNDERFLIP : FLIP_FINGERFLIP;
            } else if (std::fabs(sx) >= std::fabs(m_stick.y)) {
                res.flip = (sx < 0.0f) ? FLIP_LATE_KICK : FLIP_LATE_HEEL;
            } else {
                res.flip = (m_stick.y < 0.0f) ? FLIP_BS_SHUVIT : FLIP_LATE_KICK;
            }
            m_cooldown = 0.28f;
            if (!usingPad) m_stick = {0.0f, 0.0f};
        }
        return res;
    }

    // 4. Ground Flick-It: Crouch Load -> Scoop -> Snap Flick!
    if (m_cooldown > 0.0f) {
        m_crouchLoad = dampf(m_crouchLoad, 0.0f, 16.0f, dt);
        return res;
    }

    if (!m_loaded) {
        if (m_stick.y < -0.58f) {
            m_loaded = true;
            m_nollieLoad = false;
            m_loadTimer = 0.0f;
            m_scoopAngle = 0.0f;
            m_peakNegX = m_stick.x;
            m_peakPosX = m_stick.x;
        } else if (m_stick.y > 0.58f) {
            m_loaded = true;
            m_nollieLoad = true;
            m_loadTimer = 0.0f;
            m_scoopAngle = 0.0f;
            m_peakNegX = m_stick.x;
            m_peakPosX = m_stick.x;
        }
        m_crouchLoad = dampf(m_crouchLoad, 0.0f, 12.0f, dt);
    } else {
        m_loadTimer += dt;
        m_crouchLoad = clampf(m_crouchLoad + dt * 3.4f, 0.28f, 1.0f);

        // Only record lateral windup & scoop while still in the load hemisphere
        bool inLoadHemi = (!m_nollieLoad && m_stick.y < -0.10f) || (m_nollieLoad && m_stick.y > 0.10f);
        if (inLoadHemi) {
            m_peakNegX = std::min(m_peakNegX, m_stick.x);
            m_peakPosX = std::max(m_peakPosX, m_stick.x);
            if (m_prevStick.len() > 0.28f && m_stick.len() > 0.28f) {
                float a0 = std::atan2(m_prevStick.y, m_prevStick.x);
                float a1 = std::atan2(m_stick.y, m_stick.x);
                float da = wrapAngle(a1 - a0);
                if (std::fabs(da) < 1.2f) m_scoopAngle += da;
            }
        }

        // Check for snap release across center into opposite hemisphere
        bool snapped = false;
        if (!m_nollieLoad && m_stick.y > 0.30f && vel.y > 2.2f) snapped = true;
        if ( m_nollieLoad && m_stick.y < -0.30f && vel.y < -2.2f) snapped = true;

        // Also detect pure scoop-only shuvit (quarter/half circle along edge without crossing up)
        bool pureScoop = false;
        if (!snapped && std::fabs(m_scoopAngle) > 1.35f && m_loadTimer < 0.42f && speed > 2.2f) {
            if ((!m_nollieLoad && m_stick.y > -0.15f) || (m_nollieLoad && m_stick.y < 0.15f)) {
                pureScoop = true;
            }
        }

        if (snapped || pureScoop) {
            // Normalize coordinates relative to stance & nollie direction
            float signX = goofyEffective ? -1.0f : 1.0f;
            float endX = m_stick.x * signX;
            float scoop = m_scoopAngle * signX * (m_nollieLoad ? -1.0f : 1.0f);
            float startSide = (std::fabs(m_peakPosX) > std::fabs(m_peakNegX)) ? m_peakPosX : m_peakNegX;
            startSide *= signX;

            FlipKind fk = m_nollieLoad ? FLIP_NOLLIE : FLIP_OLLIE;
            float absScoop = std::fabs(scoop);
            float absEndX = std::fabs(endX);

            if (pureScoop && absEndX < 0.35f) {
                if (absScoop > 2.15f) fk = FLIP_360_SHUVIT;
                else fk = (scoop > 0.0f) ? FLIP_BS_SHUVIT : FLIP_FS_SHUVIT;
            } else if (absScoop < 0.55f && std::fabs(startSide) < 0.40f) {
                // Straight flicks: Ollie/Nollie, Kickflip, Heelflip
                if (absEndX < 0.28f) {
                    fk = m_nollieLoad ? FLIP_NOLLIE : FLIP_OLLIE;
                } else if (endX < 0.0f) {
                    fk = FLIP_KICKFLIP;
                } else {
                    fk = FLIP_HEELFLIP;
                }
            } else {
                // Scooped flicks: Shuvits, Varials, Tre Flip, Laser Flip, Hardflip, Inward Heel
                bool startedBackside = (startSide > 0.25f) || (scoop > 0.45f);
                if (absEndX < 0.26f) {
                    if (absScoop > 2.1f) fk = FLIP_360_SHUVIT;
                    else if (absScoop > 1.5f && std::fabs(startSide) < 0.55f) fk = FLIP_IMPOSSIBLE;
                    else fk = startedBackside ? FLIP_BS_SHUVIT : FLIP_FS_SHUVIT;
                } else if (endX < 0.0f) {
                    // Flicking to kickflip side
                    if (startedBackside) {
                        fk = (absScoop > 1.15f || m_peakPosX * signX > 0.52f) ? FLIP_TRE_FLIP : FLIP_VARIAL_KICK;
                    } else {
                        fk = (absScoop > 1.65f) ? FLIP_360_HARDFLIP : FLIP_HARDFLIP;
                    }
                } else {
                    // Flicking to heelflip side
                    if (!startedBackside) {
                        fk = (absScoop > 1.15f || m_peakNegX * signX < -0.52f) ? FLIP_LASER_FLIP : FLIP_VARIAL_HEEL;
                    } else {
                        fk = (absScoop > 1.65f) ? FLIP_360_INWARD_HEEL : FLIP_INWARD_HEEL;
                    }
                }
            }

            res.triggered = true;
            res.flip = fk;
            res.isNollie = m_nollieLoad;
            res.popPower = clampf(0.55f + m_crouchLoad * 0.33f + clampf(speed / 15.0f, 0.0f, 0.18f), 0.52f, 1.0f);
            res.flickDir = m_stick.normalized();

            m_loaded = false;
            m_crouchLoad = 0.0f;
            m_cooldown = 0.20f;
            if (!usingPad) m_stick = {0.0f, 0.0f};
            return res;
        }

        // Cancel load if player gently returns stick to center without snapping
        if (mag < 0.22f && speed < 1.5f && m_loadTimer > 0.25f) {
            m_loaded = false;
            m_crouchLoad = 0.0f;
        }
    }

    return res;
}

void FlickIt::fillHudTrail(Vec2* outTrail, int maxCount, int& outCount) const {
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
