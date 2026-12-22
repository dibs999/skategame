// Camera System implementation.
#include "camera.h"
#include <cmath>
#include <algorithm>

void CameraController::init(const Vec3& pos, float yaw) {
    m_mode = CAM_LOW;
    m_shake = 0.0f;
    m_flash = 0.0f;
    m_peekYaw = 0.0f;
    m_landPunch = 0.0f;
    m_landPunchVel = 0.0f;
    m_dropperActive = false;
    m_orbitYaw = yaw + PI;
    m_orbitPitch = 0.25f;
    m_orbitDist = 4.2f;
    m_time = 0.0f;
    snapBehind(pos, yaw);
}

void CameraController::addLandingPunch(float strength) {
    float sc = 0.45f + 0.55f * clampf(m_shakeScale, 0.0f, 1.5f);
    m_landPunchVel -= clampf(strength, 0.0f, 1.35f) * 3.5f * sc;
}

void CameraController::addPopImpulse(float power) {
    float sc = 0.55f + 0.45f * clampf(m_shakeScale, 0.0f, 1.5f);
    m_landPunchVel += clampf(power, 0.0f, 1.0f) * 1.05f * sc;
}

void CameraController::applySettings(const GameplaySettings& gs) {
    m_fovOffsetDeg = clampf(gs.fovOffsetDeg, -10.0f, 15.0f);
    m_shakeScale   = clampf(gs.cameraShakeScale, 0.0f, 1.5f);
    m_distScale    = gs.cameraDistance;
    m_heightOffset = gs.cameraHeight;
    m_sideSetting  = (gs.cameraSide == 0) ? 0.0f : (gs.cameraSide == 1 ? -1.0f : 1.0f);
    int cm = (int)clampf((float)gs.defaultCamera, 0.0f, 2.0f);
    CameraMode want = (cm == 1) ? CAM_HIGH : (cm == 2 ? CAM_ORBIT : CAM_LOW);
    if (want != m_mode) {
        m_mode = want;
        if (m_mode == CAM_ORBIT) {
            m_orbitYaw = m_followYaw + PI;
            m_orbitPitch = 0.26f;
            m_orbitDist = 4.2f;
        }
    }
}

void CameraController::snapBehind(const Vec3& pos, float yaw) {
    m_followYaw = yaw;
    m_orbitYaw = yaw + PI;
    m_hasSmoothY = false;
    Vec3 f = fwdFromYaw(yaw);
    float dist = (m_mode == CAM_HIGH) ? 4.4f : 3.35f;
    float h = (m_mode == CAM_HIGH) ? 2.15f : 0.80f;
    m_pos = pos - f * dist + Vec3(0.0f, h, 0.0f);
    m_target = pos + f * 1.1f + Vec3(0.0f, 0.86f, 0.0f);
    m_roll = 0.0f;
    m_peekYaw = 0.0f;
    m_landPunch = 0.0f;
    m_landPunchVel = 0.0f;

    m_cam.pos = m_pos;
    m_cam.target = m_target;
    m_fov = clampf(((m_mode == CAM_HIGH) ? 58.0f : 62.0f) + m_fovOffsetDeg, 44.0f, 114.0f);
    m_cam.fovDeg = m_fov;
    m_cam.roll = 0.0f;
    m_cam.fisheye = (m_mode == CAM_HIGH) ? 0.008f : 0.028f;
    m_cam.mode = m_mode;
}

void CameraController::cycleMode() {
    if (m_mode == CAM_LOW) {
        m_mode = CAM_HIGH;
    } else if (m_mode == CAM_HIGH) {
        m_mode = CAM_ORBIT;
        m_orbitYaw = m_followYaw + PI;
        m_orbitPitch = 0.26f;
        m_orbitDist = 4.2f;
    } else {
        m_mode = CAM_LOW;
    }
}

void CameraController::update(float dt, const SkaterRenderState& sk, const InputState& in,
                              const World& world, TimeOfDay tod) {
    if (dt <= 1e-6f) return;
    m_time += dt;
    m_shake = dampf(m_shake, 0.0f, 6.5f, dt);
    m_flash = dampf(m_flash, 0.0f, 5.5f, dt);

    // Crisp damped-harmonic vertical landing punch & pop anticipation spring
    float punchAcc = -148.0f * m_landPunch - 18.5f * m_landPunchVel;
    m_landPunchVel += punchAcc * dt;
    m_landPunch = clampf(m_landPunch + m_landPunchVel * dt, -0.26f, 0.14f);
    if (std::fabs(m_landPunch) < 0.0004f && std::fabs(m_landPunchVel) < 0.004f) {
        m_landPunch = 0.0f;
        m_landPunchVel = 0.0f;
    }

    float spd = sk.speed;
    float speedNorm = clampf(spd / 25.0f, 0.0f, 1.0f);
    if (sk.skitching) speedNorm = std::max(speedNorm, clampf(spd / 21.0f, 0.55f, 1.0f));

    Vec3 focusPos = sk.pos;
    if (sk.state == S_BAIL && sk.ragdoll.active) {
        focusPos = sk.ragdoll.joints[RJ_PELVIS].lerp(sk.ragdoll.joints[RJ_CHEST], 0.45f);
        // Whoever sinks is watched from above the surface
        if (world.supportInfo(focusPos.x, focusPos.z, focusPos.y).surf == SURF_WATER) focusPos.y = std::max(focusPos.y, world.oceanY() + 0.45f);
    }
    // The filmer stays level through an ollie and only follows bigger height changes: the skater
    // visibly leaves the ground instead of being glued to the middle of the picture
    if (!m_hasSmoothY || std::fabs(focusPos.y - m_smoothY) > 8.0f) {
        m_smoothY = focusPos.y;
        m_hasSmoothY = true;
    }
    {
        const bool air = (sk.state == S_AIR);
        const float height = std::max(0.0f, sk.pos.y - sk.groundHeight);
        // Small hops leave the frame alone, real airs are followed tightly enough that the
        // skater never gets out of the picture
        const float slack = air ? lerpf(0.55f, 0.18f, clampf((height - 1.0f) / 1.5f, 0.0f, 1.0f)) : 0.0f;
        const float rate = air ? 9.0f + clampf(std::fabs(sk.vel.y) - 3.0f, 0.0f, 9.0f) * 1.6f : 10.0f;
        const float dy = focusPos.y - m_smoothY;
        const float excess = (std::fabs(dy) > slack) ? (dy - (dy > 0.0f ? slack : -slack)) : 0.0f;
        m_smoothY += excess * (1.0f - std::exp(-rate * dt));
        if (!air) m_smoothY = dampf(m_smoothY, focusPos.y, 7.0f, dt);
        m_smoothY = clampf(m_smoothY, focusPos.y - 0.85f, focusPos.y + 0.60f);
        focusPos.y = m_smoothY;
    }

    // Desired follow heading: blend velocity direction when moving so fakie/reverts/air spins stay silky!
    float horizSpd = std::hypot(sk.vel.x, sk.vel.z);
    float desiredYaw = m_followYaw;
    float yawRate = 5.0f;

    if (m_dropperActive) {
        desiredYaw = sk.yaw;
        yawRate = 8.0f;
    } else if (sk.state == S_BAIL) {
        // Gentle scenic pan around tumbling ragdoll
        desiredYaw = m_followYaw + (sk.slowMo ? 0.36f : 0.22f) * dt;
        yawRate = 2.0f;
    } else if (sk.state == S_WALK) {
        // Camera-relative on-foot exploration: gently follow forward/diagonal travel & spiral stairs,
        // hold steady when walking toward the camera (S), and allow free RMB look steering!
        if (in.moveY > 0.12f) {
            desiredYaw = sk.yaw;
            yawRate = sk.sprintingOnFoot ? 3.4f : 2.4f;
        } else if (std::fabs(in.steer) > 0.22f && in.moveY >= -0.20f) {
            desiredYaw = sk.yaw;
            yawRate = 1.65f;
        } else {
            desiredYaw = m_followYaw;
            yawRate = 1.0f;
        }
    } else if (sk.wallriding) {
        desiredYaw = sk.yaw;
        yawRate = 8.5f;
    } else if (sk.skitching) {
        desiredYaw = sk.yaw;
        yawRate = 10.0f;
    } else if (sk.state == S_AIR) {
        if (horizSpd > 2.2f) {
            desiredYaw = yawFromDir({sk.vel.x, 0.0f, sk.vel.z});
            yawRate = 3.2f;
        }
    } else if (sk.state == S_GRIND) {
        if (horizSpd > 1.2f) {
            desiredYaw = yawFromDir({sk.vel.x, 0.0f, sk.vel.z});
            yawRate = 7.5f;
        }
    } else if (sk.state == S_LIP) {
        yawRate = 2.5f;
    } else {
        // S_GROUND or S_MANUAL — smooth crisp 5.2-5.6 rad/s swing on 180° ramp rollback & fakie vert landing!
        if (horizSpd > 0.45f) {
            float velYaw = yawFromDir({sk.vel.x, 0.0f, sk.vel.z});
            float diff = std::fabs(wrapAngle(velYaw - sk.yaw));
            if (diff < 1.1f && !sk.powersliding && !sk.reverting) {
                desiredYaw = lerpAngle(velYaw, sk.yaw, 0.35f);
                float camErr = std::fabs(wrapAngle(desiredYaw - m_followYaw));
                yawRate = (camErr > 1.25f) ? 5.5f : 6.8f;
            } else {
                desiredYaw = velYaw;
                yawRate = 4.8f;
            }
        } else {
            desiredYaw = sk.yaw;
            float camErr = std::fabs(wrapAngle(desiredYaw - m_followYaw));
            yawRate = (camErr > 1.25f) ? 5.2f : 5.5f;
        }
    }

    // Choose a clean deterministic swing arc at exact 180° opposition (zero ±PI branch jitter!)
    float angDelta = wrapAngle(desiredYaw - m_followYaw);
    if (std::fabs(angDelta) > 2.95f) {
        bool goofy = (sk.baseStance == STANCE_GOOFY) ^ sk.isSwitch;
        float swingSign = goofy ? -1.0f : 1.0f;
        m_followYaw = wrapAngle(m_followYaw + swingSign * PI * (1.0f - std::exp(-yawRate * dt)));
    } else {
        m_followYaw = wrapAngle(dampAngle(m_followYaw, desiredYaw, yawRate, dt));
    }

    // Mouse peek / orbit controls (sensitivity & invertY already applied in InputManager)
    if (m_mode == CAM_ORBIT) {
        m_orbitYaw += in.orbitDelta.x * 0.008f;
        m_orbitPitch = clampf(m_orbitPitch + in.orbitDelta.y * 0.006f, -0.08f, 1.20f);
        if (!m_dropperActive) {
            m_orbitDist = clampf(m_orbitDist - in.zoomDelta * 0.55f, 1.5f, 12.0f);
        }
    } else if (sk.state == S_WALK && in.orbitDelta.len2() > 1e-4f) {
        m_followYaw = wrapAngle(m_followYaw + in.orbitDelta.x * 0.006f);
        m_peekYaw = dampf(m_peekYaw, 0.0f, 8.0f, dt);
    } else {
        if (in.orbitDelta.len2() > 1e-4f) {
            m_peekYaw = clampf(m_peekYaw + in.orbitDelta.x * 0.006f, -1.6f, 1.6f);
        } else {
            m_peekYaw = dampf(m_peekYaw, 0.0f, 4.0f, dt);
        }
    }

    Vec3 desiredPos = m_pos;
    Vec3 desiredTarget = m_target;
    float targetFov = 82.0f;
    float targetFisheye = 0.028f;
    float targetRoll = 0.0f;

    if (m_mode == CAM_ORBIT) {
        Vec3 offset(
            std::cos(m_orbitPitch) * std::cos(m_orbitYaw) * m_orbitDist,
            std::sin(m_orbitPitch) * m_orbitDist + 0.9f,
            std::cos(m_orbitPitch) * std::sin(m_orbitYaw) * m_orbitDist
        );
        desiredTarget = focusPos + Vec3(0.0f, 0.85f, 0.0f);
        desiredPos = focusPos + offset;
        targetFov = 70.0f;
        targetFisheye = 0.006f;
        targetRoll = 0.0f;
    } else {
        float camYaw = m_followYaw + m_peekYaw;
        Vec3 fwd = fwdFromYaw(camYaw);
        Vec3 rgt = rightFromYaw(camYaw);

        float airHeight = std::max(0.0f, sk.pos.y - sk.groundHeight);
        float bigAirFactor = (sk.state == S_AIR) ? clampf((airHeight - 1.8f) / 6.0f, 0.0f, 1.0f) : 0.0f;
        float tuck = clampf(sk.speedTuck, 0.0f, 1.0f);

        if (m_mode == CAM_LOW) {
            // Iconic low-angle fisheye filmer cam (+ Hill Bomb speed-tuck & Skitch pull!)
            float dist = (3.25f + speedNorm * 1.20f + bigAirFactor * 1.6f + tuck * 0.30f) * m_distScale;
            float camH = 0.78f - sk.crouch * 0.12f - tuck * 0.12f + speedNorm * 0.15f + bigAirFactor * 0.45f + m_heightOffset;
            float lookH = 0.80f - sk.crouch * 0.06f - tuck * 0.15f - bigAirFactor * 0.20f;
            if (sk.state == S_BAIL) {
                float hitZoom = sk.ragdoll.impactFlash * 0.45f;
                dist = 3.85f - hitZoom;
                camH = 1.60f;
                lookH = 0.25f;
            } else if (sk.state == S_WALK) {
                dist = sk.sprintingOnFoot ? 3.15f : 2.85f;
                camH = sk.sprintingOnFoot ? 1.38f : 1.48f;
                lookH = 1.12f;
            }
            // Filmed from slightly beside the line, so board and feet stay readable
            m_side = dampf(m_side, m_sideSetting, 2.0f, dt);
            float lateralBias = m_side * 0.62f + ((sk.state == S_GRIND) ? (sk.balance * 0.20f) : (sk.carveLean * 0.38f));
            if (sk.state == S_WALK) lateralBias = 0.0f;
            if (sk.wallriding) {
                // Pull slightly away from wall so skater riding sideways on the wall is heroically framed
                lateralBias -= sk.wallrideSide * 0.62f;
                camH += 0.22f;
            }
            if (sk.skitching) {
                dist += 0.35f;
                camH -= 0.08f;
            }
            if (m_dropperActive) {
                dist += 1.65f;
                camH += 1.75f;
                lookH = 0.65f;
            }

            desiredPos = focusPos - fwd * dist + Vec3(0.0f, camH + m_landPunch, 0.0f) + rgt * lateralBias;
            float lookAhead = m_dropperActive ? 3.8f : (1.05f + speedNorm * 0.75f + tuck * 0.40f);
            desiredTarget = focusPos + fwd * lookAhead + Vec3(0.0f, lookH + m_landPunch * 0.55f, 0.0f);

            if (bigAirFactor > 0.01f && !m_dropperActive) {
                float groundLookY = lerpf(focusPos.y + lookH, sk.groundHeight + 0.8f, bigAirFactor * 0.32f);
                desiredTarget.y = groundLookY;
            }
            targetFov = 61.0f + speedNorm * 17.0f + bigAirFactor * 5.0f + tuck * 4.0f
                      + (sk.skitching ? 5.5f : 0.0f)
                      + (sk.sprintingOnFoot ? 4.5f : 0.0f)
                      - (sk.slowMo ? 5.5f : 0.0f);
            targetFisheye = 0.022f + speedNorm * 0.030f + tuck * 0.010f + (sk.skitching ? 0.010f : 0.0f);
            targetRoll = (sk.state == S_GRIND) ? (sk.balance * 0.035f) : (sk.carveLean * 0.034f);
            if (sk.state == S_WALK) targetRoll = 0.0f;
            if (sk.wallriding) targetRoll -= sk.wallrideSide * 0.13f;
        } else {
            // CAM_HIGH: Elevated tactical line-sight cam
            float dist = (4.35f + speedNorm * 1.45f + bigAirFactor * 1.2f + tuck * 0.40f) * m_distScale;
            float camH = m_heightOffset + 2.05f + speedNorm * 0.35f + bigAirFactor * 0.70f - tuck * 0.18f;
            float lookH = 0.95f - bigAirFactor * 0.30f;
            if (sk.state == S_BAIL) {
                dist = 4.45f;
                camH = 2.35f;
                lookH = 0.25f;
            } else if (sk.state == S_WALK) {
                dist = sk.sprintingOnFoot ? 3.80f : 3.55f;
                camH = 2.05f;
                lookH = 1.12f;
            }
            float lateralBias = (sk.state == S_WALK) ? 0.0f : (sk.carveLean * 0.30f);
            if (sk.wallriding) lateralBias -= sk.wallrideSide * 0.55f;
            if (m_dropperActive) {
                dist += 1.45f;
                camH += 1.35f;
                lookH = 0.65f;
            }
            desiredPos = focusPos - fwd * dist + Vec3(0.0f, camH + m_landPunch * 0.8f, 0.0f) + rgt * lateralBias;
            float lookAhead = m_dropperActive ? 3.8f : (1.35f + speedNorm * 0.85f);
            desiredTarget = focusPos + fwd * lookAhead + Vec3(0.0f, lookH + m_landPunch * 0.45f, 0.0f);
            if (bigAirFactor > 0.01f && !m_dropperActive) {
                desiredTarget.y = lerpf(focusPos.y + lookH, sk.groundHeight + 0.8f, bigAirFactor * 0.35f);
            }
            targetFov = 57.0f + speedNorm * 12.0f + tuck * 4.0f
                      + (sk.skitching ? 4.5f : 0.0f)
                      + (sk.sprintingOnFoot ? 3.5f : 0.0f)
                      - (sk.slowMo ? 4.5f : 0.0f);
            targetFisheye = 0.008f + speedNorm * 0.006f;
            targetRoll = (sk.state == S_WALK) ? 0.0f : (sk.carveLean * 0.025f - (sk.wallriding ? sk.wallrideSide * 0.08f : 0.0f));
        }
    }

    // Handheld: a slow drift, a little more of it at speed
    if (m_mode == CAM_LOW && !m_dropperActive) {
        const float hand = (0.010f + 0.018f * speedNorm) * clampf(m_shakeScale, 0.0f, 1.5f);
        const float tm = m_time;
        desiredPos.y += (std::sin(tm * 1.9f) * 0.6f + std::sin(tm * 3.7f + 1.3f) * 0.4f) * hand;
        desiredTarget.x += std::sin(tm * 1.3f + 0.7f) * hand;
        desiredTarget.y += std::sin(tm * 2.3f + 2.1f) * hand * 0.8f;
        targetRoll += std::sin(tm * 1.1f) * hand * 0.25f;
    }

    targetFov = clampf(targetFov + m_fovOffsetDeg, 44.0f, 118.0f);

    // Enforce terrain, bowl-wall, culvert, and solid-box clearance along the entire sightline.
    // Use tight +1.45m vertical probe outside bowls so overhead bridges/culverts/gantries
    // never hijack the camera upward, while keeping full +4.5m rim clearance inside bowls!
    Vec3 rayOrigin = focusPos + Vec3(0.0f, 0.85f, 0.0f);
    bool inBowl = world.supportInfo(focusPos.x, focusPos.z, focusPos.y + 0.5f).onBowl;
    float refHeadroom = inBowl ? 4.5f : 1.45f;
    auto clampToWorld = [&](Vec3& p) {
        WallHit hit = world.raycast(rayOrigin, p);
        if (hit.hit) {
            Vec3 dir = (p - rayOrigin).normalized();
            float safeDist = std::max(0.75f, hit.dist - 0.34f);
            p = rayOrigin + dir * safeDist;
        }
        float camRefY = std::max(p.y, focusPos.y) + refHeadroom;
        float surfY = world.supportHeight(p.x, p.z, camRefY);
        if (p.y < surfY + 0.42f) {
            p.y = surfY + 0.42f;
        }
        const float sampleT[3] = {0.35f, 0.65f, 0.85f};
        for (int i = 0; i < 3; i++) {
            float t = sampleT[i];
            Vec3 sp = rayOrigin.lerp(p, t);
            float sRefY = std::max(sp.y, focusPos.y) + refHeadroom;
            float sSurf = world.supportHeight(sp.x, sp.z, sRefY);
            if (sp.y < sSurf + 0.30f) {
                float neededY = rayOrigin.y + (sSurf + 0.32f - rayOrigin.y) / t;
                if (p.y < neededY) p.y = neededY;
            }
        }
    };

    clampToWorld(desiredPos);

    // Smooth exponential damping (slightly silkier in Slow-Mo highlight reel)
    float posRate = (m_mode == CAM_ORBIT) ? 14.0f : (sk.slowMo ? 6.8f : 8.8f);
    float tgtRate = (m_mode == CAM_ORBIT) ? 16.0f : (sk.slowMo ? 9.5f : 12.5f);
    if (sk.state == S_AIR && m_mode != CAM_ORBIT) {
        const float fast = clampf((std::fabs(sk.vel.y) - 3.0f) / 5.0f, 0.0f, 1.0f);
        posRate += 5.0f * fast;
        tgtRate += 12.0f * fast;
    }
    m_pos = dampv(m_pos, desiredPos, posRate, dt);
    clampToWorld(m_pos);

    m_target = dampv(m_target, desiredTarget, tgtRate, dt);
    m_roll = dampf(m_roll, targetRoll, 7.5f, dt);
    m_fov = dampf(m_fov, targetFov, 6.2f, dt);
    m_fisheye = dampf(m_fisheye, targetFisheye, 6.0f, dt);

    // Camera shake offset (respecting cameraShakeScale) + subtle skitch pavement buzz
    Vec3 shakeOff{0, 0, 0};
    float effShake = m_shake + (sk.skitching ? 0.045f * clampf(m_shakeScale, 0.0f, 1.5f) : 0.0f);
    if (effShake > 0.002f && m_shakeScale > 0.001f) {
        unsigned sd = (unsigned)(m_time * 1337.0f) + 7u;
        shakeOff.x = (randf(sd) - 0.5f) * effShake * 0.26f;
        shakeOff.y = (randf(sd) - 0.5f) * effShake * 0.20f;
        shakeOff.z = (randf(sd) - 0.5f) * effShake * 0.26f;
    }

    m_cam.pos = m_pos + shakeOff;
    clampToWorld(m_cam.pos);
    m_cam.target = m_target;
    m_cam.fovDeg = m_fov;
    m_cam.roll = m_roll;
    m_cam.fisheye = m_fisheye;
    m_cam.shake = m_shake;
    m_cam.flash = m_flash;
    m_cam.speedNorm = speedNorm;
    m_cam.mode = m_mode;
    m_cam.timeOfDay = tod;
}
