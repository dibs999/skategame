// Replay implementation.
#include "replay.h"
#include <algorithm>
#include <cmath>

namespace {
constexpr float kSpeeds[] = {0.15f, 0.30f, 0.50f, 1.0f, 2.0f};
constexpr int kSpeedCount = 5;
constexpr float kSegment = 3.0f;    // a tripod shot covers this many seconds

Mat4 mixPose(const Mat4& a, const Mat4& b, float t) {
    const Vec3 p = a.transformPoint({0, 0, 0}).lerp(b.transformPoint({0, 0, 0}), t);
    Vec3 f = a.transformDir({1, 0, 0}).lerp(b.transformDir({1, 0, 0}), t);
    Vec3 u = a.transformDir({0, 1, 0}).lerp(b.transformDir({0, 1, 0}), t);
    if (f.len2() < 1e-4f || u.len2() < 1e-4f) return t < 0.5f ? a : b;
    f = f.normalized();
    const Vec3 r = f.cross(u).normalized();
    return Mat4::fromBasis(f, r.cross(f).normalized(), r, p);
}

SkaterRenderState mix(const SkaterRenderState& a, const SkaterRenderState& b, float t) {
    // Whatever is not a smooth quantity comes from the nearer frame
    SkaterRenderState s = t < 0.5f ? a : b;
    if (a.pos.dist(b.pos) > 3.0f) return s; // teleported in between
    auto L = [t](float x, float y) { return x + (y - x) * t; };
    s.pos = a.pos.lerp(b.pos, t);
    s.vel = a.vel.lerp(b.vel, t);
    s.supportNormal = a.supportNormal.lerp(b.supportNormal, t).normalized();
    s.yaw = lerpAngle(a.yaw, b.yaw, t);
    s.bodyYaw = lerpAngle(a.bodyYaw, b.bodyYaw, t);
    if (std::fabs(wrapAngle(a.yaw - b.yaw)) > 1.6f) { s.yaw = (t < 0.5f ? a : b).yaw; s.bodyYaw = (t < 0.5f ? a : b).bodyYaw; }
    s.groundHeight = L(a.groundHeight, b.groundHeight);
    s.boardMatrix = mixPose(a.boardMatrix, b.boardMatrix, t);
    s.looseBoardMatrix = mixPose(a.looseBoardMatrix, b.looseBoardMatrix, t);
    s.wheelSpin = L(a.wheelSpin, b.wheelSpin);
    s.crouch = L(a.crouch, b.crouch);
    s.lean = L(a.lean, b.lean);
    s.carveLean = L(a.carveLean, b.carveLean);
    s.airTime = L(a.airTime, b.airTime);
    s.landingSquat = L(a.landingSquat, b.landingSquat);
    s.grabBlend = L(a.grabBlend, b.grabBlend);
    s.speed = L(a.speed, b.speed);
    if (a.pushing == b.pushing && b.pushPhase >= a.pushPhase) s.pushPhase = L(a.pushPhase, b.pushPhase);
    if (a.activeFlip == b.activeFlip && b.flipPhase >= a.flipPhase) s.flipPhase = L(a.flipPhase, b.flipPhase);
    const BodyMotion &x = a.body, &y = b.body;
    s.body.legTuck = L(x.legTuck, y.legTuck);
    s.body.pitch = L(x.pitch, y.pitch);
    s.body.roll = L(x.roll, y.roll);
    s.body.twist = L(x.twist, y.twist);
    s.body.drop = L(x.drop, y.drop);
    s.body.slide = L(x.slide, y.slide);
    s.body.hipShift = L(x.hipShift, y.hipShift);
    s.body.lead = x.lead.lerp(y.lead, t);
    s.body.trail = x.trail.lerp(y.trail, t);
    if (a.ragdoll.active && b.ragdoll.active) {
        for (int j = 0; j < RJ_COUNT; j++) s.ragdoll.joints[j] = a.ragdoll.joints[j].lerp(b.ragdoll.joints[j], t);
        s.ragdoll.torsoFwd = a.ragdoll.torsoFwd.lerp(b.ragdoll.torsoFwd, t).normalized();
        s.ragdoll.torsoUp = a.ragdoll.torsoUp.lerp(b.ragdoll.torsoUp, t).normalized();
        s.ragdoll.pelvisFwd = a.ragdoll.pelvisFwd.lerp(b.ragdoll.pelvisFwd, t).normalized();
        s.ragdoll.pelvisUp = a.ragdoll.pelvisUp.lerp(b.ragdoll.pelvisUp, t).normalized();
        s.ragdoll.headFwd = a.ragdoll.headFwd.lerp(b.ragdoll.headFwd, t).normalized();
    }
    return s;
}

Vec3 bodyCentre(const SkaterRenderState& s) {
    if (s.state == S_BAIL && s.ragdoll.active) return s.ragdoll.joints[RJ_PELVIS];
    return s.pos + Vec3(0.0f, 1.0f, 0.0f).lerp(s.supportNormal, 0.8f).normalized() * 0.80f;
}
} // namespace

void Replay::clear() {
    m_frames.clear();
    m_head = 0;
    m_acc = 0.0f;
    m_active = false;
    m_pendingEvents.clearEvents();
}

void Replay::record(float dt, const SkaterRenderState& s, const CameraRenderState& c, const AudioFrameState& a) {
    for (int i = 0; i < a.eventCount; i++) {
        const AudioEvent& e = a.events[i];
        m_pendingEvents.pushEvent(e.type, e.intensity, e.surf, e.edge);
    }
    m_acc += dt;
    const int due = std::min((int)(m_acc * RATE + 1e-3f), 12);
    if (due < 1) return;
    m_acc = std::max(0.0f, m_acc - (float)due / RATE);
    if (m_acc > 1.0f / RATE) m_acc = 0.0f; // a long hitch is not worth replaying

    Frame f;
    f.skater = s;
    f.cam = c;
    f.audio = a;
    f.audio.clearEvents();
    // Below 60 pictures a second several frames are due at once: fill in between, or the replay
    // would run too fast
    if (due > 1 && !m_frames.empty()) {
        const Frame before = frame((int)m_frames.size() - 1);
        for (int k = 1; k < due; k++) {
            const float t = (float)k / (float)due;
            Frame g = f;
            g.skater = mix(before.skater, s, t);
            if (before.cam.pos.dist(c.pos) < 3.0f) {
                g.cam.pos = before.cam.pos.lerp(c.pos, t);
                g.cam.target = before.cam.target.lerp(c.target, t);
                g.cam.fovDeg = lerpf(before.cam.fovDeg, c.fovDeg, t);
                g.cam.roll = lerpf(before.cam.roll, c.roll, t);
            }
            push(g);
        }
    }
    for (int i = 0; i < m_pendingEvents.eventCount; i++) {
        const AudioEvent& e = m_pendingEvents.events[i];
        f.audio.pushEvent(e.type, e.intensity, e.surf, e.edge);
    }
    m_pendingEvents.clearEvents();
    push(f);
}

void Replay::push(const Frame& f) {
    if (m_frames.size() < CAPACITY) {
        m_frames.push_back(f);
    } else {
        m_frames[m_head] = f;
        m_head = (m_head + 1) % CAPACITY;
    }
}

bool Replay::start() {
    if (m_frames.size() < 45) return false;
    m_active = true;
    m_playing = true;
    m_speed = 1.0f;
    m_holdDir = 0.0f;
    m_scrub = false;
    m_time = std::max(0.0f, length() - 8.0f); // the last trick, not the ride there
    m_lastSoundFrame = (int)(m_time * RATE);
    m_shownCam = -1;
    m_segment = -1;
    sample(m_time);
    return true;
}

void Replay::seek(float secondsBeforeEnd, int cam, float speed) {
    m_time = clampf(length() - secondsBeforeEnd, 0.0f, length());
    m_lastSoundFrame = (int)(m_time * RATE);
    m_cam = ((cam % CAM_KINDS) + CAM_KINDS) % CAM_KINDS;
    m_speed = speed;
    m_shownCam = -1;
    m_segment = -1;
}

const char* Replay::cameraName() const {
    static const char* n[CAM_KINDS] = {"FILMER", "TRIPOD", "CLOSE", "CRANE"};
    return n[m_cam];
}

void Replay::handleEvent(const SDL_Event& ev) {
    auto stepSpeed = [&](int d) {
        int i = 0;
        for (int k = 0; k < kSpeedCount; k++) if (std::fabs(kSpeeds[k] - m_speed) < std::fabs(kSpeeds[i] - m_speed)) i = k;
        m_speed = kSpeeds[std::clamp(i + d, 0, kSpeedCount - 1)];
        m_playing = true;
    };
    if (ev.type == SDL_KEYDOWN) {
        switch (ev.key.keysym.scancode) {
        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_KP_ENTER: if (!ev.key.repeat) stop(); break;
        case SDL_SCANCODE_SPACE: if (!ev.key.repeat) m_playing = !m_playing; break;
        case SDL_SCANCODE_A: case SDL_SCANCODE_LEFT: m_holdDir = -1.0f; break;
        case SDL_SCANCODE_D: case SDL_SCANCODE_RIGHT: m_holdDir = 1.0f; break;
        case SDL_SCANCODE_W: case SDL_SCANCODE_UP: stepSpeed(1); break;
        case SDL_SCANCODE_S: case SDL_SCANCODE_DOWN: stepSpeed(-1); break;
        case SDL_SCANCODE_C: case SDL_SCANCODE_V: if (!ev.key.repeat) m_cam = (m_cam + 1) % CAM_KINDS; break;
        default: break;
        }
    } else if (ev.type == SDL_KEYUP) {
        const SDL_Scancode k = ev.key.keysym.scancode;
        if (k == SDL_SCANCODE_A || k == SDL_SCANCODE_LEFT || k == SDL_SCANCODE_D || k == SDL_SCANCODE_RIGHT) m_holdDir = 0.0f;
    } else if (ev.type == SDL_MOUSEBUTTONDOWN) {
        if (ev.button.button == SDL_BUTTON_LEFT) m_scrub = true;
        if (ev.button.button == SDL_BUTTON_RIGHT) m_cam = (m_cam + 1) % CAM_KINDS;
    } else if (ev.type == SDL_MOUSEBUTTONUP) {
        if (ev.button.button == SDL_BUTTON_LEFT) m_scrub = false;
    } else if (ev.type == SDL_MOUSEMOTION && m_scrub) {
        m_time = clampf(m_time + ev.motion.xrel * 0.008f, 0.0f, length());
        m_lastSoundFrame = (int)(m_time * RATE);
    } else if (ev.type == SDL_MOUSEWHEEL) {
        stepSpeed(ev.wheel.y > 0 ? 1 : -1);
    } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
        switch (ev.cbutton.button) {
        case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_START: stop(); break;
        case SDL_CONTROLLER_BUTTON_A: m_playing = !m_playing; break;
        case SDL_CONTROLLER_BUTTON_X: m_cam = (m_cam + 1) % CAM_KINDS; break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: m_holdDir = -1.0f; break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: m_holdDir = 1.0f; break;
        case SDL_CONTROLLER_BUTTON_DPAD_UP: stepSpeed(1); break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: stepSpeed(-1); break;
        default: break;
        }
    } else if (ev.type == SDL_CONTROLLERBUTTONUP) {
        if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_LEFT || ev.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) m_holdDir = 0.0f;
    }
}

void Replay::sample(float t) {
    const int n = (int)m_frames.size();
    const float f = clampf(t * RATE, 0.0f, (float)(n - 1));
    const int i = std::min((int)f, n - 2);
    const float u = f - (float)i;
    const Frame &a = frame(i), &b = frame(i + 1);
    m_skater = mix(a.skater, b.skater, u);
    m_view = u < 0.5f ? a.cam : b.cam;
    if (a.cam.pos.dist(b.cam.pos) < 3.0f) {
        m_view.pos = a.cam.pos.lerp(b.cam.pos, u);
        m_view.target = a.cam.target.lerp(b.cam.target, u);
        m_view.fovDeg = lerpf(a.cam.fovDeg, b.cam.fovDeg, u);
        m_view.roll = lerpf(a.cam.roll, b.cam.roll, u);
    }
    m_view.flash = 0.0f;
}

void Replay::update(float dt, const World& world) {
    if (!m_active) return;
    const float len = length();
    if (m_holdDir != 0.0f) {
        m_time = clampf(m_time + m_holdDir * dt * 2.4f, 0.0f, len);
        m_lastSoundFrame = (int)(m_time * RATE);
    } else if (m_playing && !m_scrub) {
        m_time += dt * m_speed;
        if (m_time >= len) { // run it again
            m_time = std::max(0.0f, len - 8.0f);
            m_lastSoundFrame = (int)(m_time * RATE);
            m_segment = -1;
        }
    }
    sample(m_time);

    // Sound follows the picture forwards; paused and rewinding is silent
    const int now = std::min((int)(m_time * RATE), (int)m_frames.size() - 1);
    m_audio = frame(now).audio;
    m_audio.clearEvents();
    const bool audible = m_playing && !m_scrub && m_holdDir == 0.0f;
    if (audible) {
        for (int i = m_lastSoundFrame + 1; i <= now; i++) {
            const AudioFrameState& a = frame(i).audio;
            for (int k = 0; k < a.eventCount; k++) m_audio.pushEvent(a.events[k].type, a.events[k].intensity, a.events[k].surf, a.events[k].edge);
        }
    } else {
        m_audio.speed = m_audio.airSpeed = 0.0f;
        m_audio.grinding = m_audio.powersliding = false;
    }
    m_audio.slowMoActive = m_speed < 0.9f;
    m_lastSoundFrame = now;

    aim(dt, world);
}

void Replay::aim(float dt, const World& world) {
    const Vec3 body = bodyCentre(m_skater);
    const bool cut = m_shownCam != m_cam;
    m_shownCam = m_cam;
    if (m_cam == CAM_FILMER) return; // as recorded

    Vec3 go{m_skater.vel.x, 0.0f, m_skater.vel.z};
    go = go.len2() > 0.5f ? go.normalized() : fwdFromYaw(m_skater.yaw);
    const Vec3 side{-go.z, 0.0f, go.x};

    if (m_cam == CAM_TRIPOD) {
        // Stands where the skater will pass in the middle of the shot and pans with a long lens
        const int seg = (int)(m_time / kSegment);
        if (cut || seg != m_segment) {
            m_segment = seg;
            const int mid = std::min((int)((seg + 0.55f) * kSegment * RATE), (int)m_frames.size() - 1);
            const SkaterRenderState& s = frame(mid).skater;
            const Vec3 c = bodyCentre(s);
            Vec3 d{s.vel.x, 0.0f, s.vel.z};
            d = d.len2() > 0.5f ? d.normalized() : fwdFromYaw(s.yaw);
            const Vec3 r{-d.z, 0.0f, d.x};
            float best = -1.0f;
            for (int k = 0; k < 6; k++) {
                const float sgn = (k & 1) ? -1.0f : 1.0f;
                const Vec3 off = r * (sgn * (4.4f - (k / 2) * 1.0f)) + d * (1.5f - (k / 2) * 1.2f);
                Vec3 p = c + off;
                const WallHit h = world.raycast(c, p);
                const float free = h.hit ? h.dist : off.len();
                if (h.hit) p = c + off.normalized() * std::max(1.2f, h.dist - 0.4f);
                p.y = std::max(world.supportHeight(p.x, p.z, c.y + 0.6f) + 0.45f, s.groundHeight + 0.45f);
                if (free > best + 0.6f) { best = free; m_camPos = p; }
            }
            m_camTarget = body;
        }
        m_camTarget = cut ? body : dampv(m_camTarget, body, 9.0f, dt);
        m_view.pos = m_camPos;
        const float dist = (body - m_camPos).len();
        m_view.fovDeg = clampf(2.0f * std::atan(1.75f / std::max(dist, 1.0f)) * RAD2DEG, 18.0f, 74.0f);
        m_view.fisheye = 0.0f;
    } else if (m_cam == CAM_CLOSE) {
        // Knee-high and right beside the board with a wide lens
        if (cut) m_side = 1.0f;
        Vec3 want = body - go * 0.55f + side * (m_side * 1.45f) + Vec3(0.0f, -0.42f, 0.0f);
        const WallHit h = world.raycast(body, want);
        if (h.hit) want = body + (want - body).normalized() * std::max(0.8f, h.dist - 0.25f);
        want.y = std::max(want.y, world.supportHeight(want.x, want.z, body.y) + 0.18f);
        m_camPos = cut ? want : dampv(m_camPos, want, 11.0f, dt);
        m_camTarget = cut ? body : dampv(m_camTarget, body + go * 0.25f - Vec3(0.0f, 0.18f, 0.0f), 16.0f, dt);
        m_view.pos = m_camPos;
        m_view.fovDeg = 88.0f;
        m_view.fisheye = 0.085f;
    } else {
        // Slow circle from above
        const float a = m_time * 0.22f + 0.8f;
        Vec3 want = body + Vec3(std::cos(a) * 5.4f, 3.4f, std::sin(a) * 5.4f);
        const WallHit h = world.raycast(body, want);
        if (h.hit) want = body + (want - body).normalized() * std::max(1.4f, h.dist - 0.4f);
        m_camPos = cut ? want : dampv(m_camPos, want, 4.0f, dt);
        m_camTarget = cut ? body : dampv(m_camTarget, body, 8.0f, dt);
        m_view.pos = m_camPos;
        m_view.fovDeg = 46.0f;
        m_view.fisheye = 0.0f;
    }
    m_view.target = m_camTarget;
    m_view.roll = 0.0f;
    m_view.shake = 0.0f;
}
