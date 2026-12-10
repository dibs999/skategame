// EA Skate 3 Camera System: Low Filmer Fisheye (default), High Tactical, and Free Orbit,
// with velocity-blended heading (no fakie whip), vert/mega air framing, Hall of Meat bail focus,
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
    void addFlash(float amt) { m_flash = std::max(m_flash, clampf(amt, 0.0f, 1.0f)); }
    float flashAlpha() const { return m_flash; }

    void update(float dt, const SkaterRenderState& sk, const InputState& in,
                const World& world, TimeOfDay tod);

    const CameraRenderState& state() const { return m_cam; }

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

    // Free orbit state
    float m_orbitYaw = 0.0f;
    float m_orbitPitch = 0.28f;
    float m_orbitDist = 4.2f;

    float m_shake = 0.0f;
    float m_flash = 0.0f;
    float m_time = 0.0f;
};
