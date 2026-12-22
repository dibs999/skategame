// Camera System: Low Filmer Fisheye (default), High Tactical, and Free Orbit,
// with velocity-blended heading (no fakie whip), vert/mega air framing, Slam Clinic bail focus,
// and World::raycast() obstacle push-out.
#pragma once
#include "math3d.h"
#include "skater_pose.h"
#include "settings.h"
#include "input.h"
#include "world.h"

class CameraController {
public:
    void init(const Vec3& pos, float yaw);
    void snapBehind(const Vec3& pos, float yaw);
    void applySettings(const GameplaySettings& gs);

    void cycleMode();
    void setMode(CameraMode m) { m_mode = m; }
    CameraMode mode() const { return m_mode; }

    void addShake(float amt) {
        float scaled = amt * m_shakeScale;
        m_shake = std::max(m_shake, clampf(scaled, 0.0f, 1.5f));
    }
    void addLandingPunch(float strength);
    void addPopImpulse(float power);
    void setDropperMode(bool active) { m_dropperActive = active; }
    void addFlash(float amt) { m_flash = std::max(m_flash, clampf(amt, 0.0f, 1.0f)); }
    float flashAlpha() const { return m_flash; }

    void update(float dt, const SkaterRenderState& sk, const InputState& in,
                const World& world, TimeOfDay tod);

    const CameraRenderState& state() const { return m_cam; }
    float followYaw() const { return m_followYaw; }
    float walkBasisYaw() const {
        Vec3 d = m_cam.target - m_cam.pos;
        d.y = 0.0f;
        if (d.len2() > 1e-4f) return yawFromDir(d);
        return wrapAngle(m_followYaw + m_peekYaw);
    }

private:
    CameraMode m_mode = CAM_LOW;
    CameraRenderState m_cam;

    Vec3 m_pos{0, 1.5f, -3.5f};
    Vec3 m_target{0, 0.8f, 0};
    float m_followYaw = 0.0f;
    float m_roll = 0.0f;
    float m_fov = 82.0f;
    float m_fisheye = 0.028f;
    float m_peekYaw = 0.0f;

    // Settings-driven camera modifiers
    float m_fovOffsetDeg = 0.0f;
    float m_shakeScale   = 1.0f;
    float m_distScale    = 1.0f;
    float m_heightOffset = 0.0f;
    float m_sideSetting  = -1.0f;   // -1 = filmer on the left, 0 = centred, +1 = right
    float m_side         = -1.0f;   // smoothed
    float m_smoothY      = 0.0f;    // vertical follow with a dead zone for small hops
    bool  m_hasSmoothY   = false;

    // Free orbit state
    float m_orbitYaw = 0.0f;
    float m_orbitPitch = 0.28f;
    float m_orbitDist = 4.2f;

    // V3 landing/pop micro-punch spring & Object Dropper camera elevation
    float m_landPunch = 0.0f;
    float m_landPunchVel = 0.0f;
    bool  m_dropperActive = false;

    float m_shake = 0.0f;
    float m_flash = 0.0f;
    float m_time = 0.0f;
};
