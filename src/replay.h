// Replay of the last seconds: always recording, watched with a choice of filming cameras,
// freely scrubbed and slowed down. Frames are stored at 60 Hz and interpolated, so slow motion
// stays smooth. Sound events are recorded too and play back with the picture.
#pragma once
#include "math3d.h"
#include "skater_pose.h"
#include "world.h"
#include <SDL.h>
#include <vector>

class Replay {
public:
    enum Cam { CAM_FILMER = 0, CAM_TRIPOD, CAM_CLOSE, CAM_CRANE, CAM_KINDS };

    void clear();
    void record(float dt, const SkaterRenderState& s, const CameraRenderState& c, const AudioFrameState& a);

    bool start();                       // false while there is nothing worth watching yet
    void stop() { m_active = false; }
    void seek(float secondsBeforeEnd, int cam, float speed);
    bool active() const { return m_active; }

    void handleEvent(const SDL_Event& ev);
    void update(float dt, const World& world);

    const SkaterRenderState& skater() const { return m_skater; }
    const CameraRenderState& camera() const { return m_view; }
    const AudioFrameState& audio() const { return m_audio; }

    // For the overlay
    float position() const { return length() > 0.0f ? m_time / length() : 0.0f; }
    float seconds() const { return m_time; }
    float length() const { return m_frames.empty() ? 0.0f : (float)(m_frames.size() - 1) / RATE; }
    float speed() const { return m_playing ? m_speed : 0.0f; }
    const char* cameraName() const;

private:
    static constexpr float RATE = 60.0f;
    static constexpr size_t CAPACITY = 60 * 24;

    struct Frame {
        SkaterRenderState skater;
        CameraRenderState cam;
        AudioFrameState audio;
    };
    const Frame& frame(int i) const { return m_frames[(m_head + (size_t)i) % m_frames.size()]; }
    void push(const Frame& f);
    void sample(float t);
    void aim(float dt, const World& world);

    std::vector<Frame> m_frames;        // ring once full
    size_t m_head = 0;
    float m_acc = 0.0f;
    AudioFrameState m_pendingEvents;

    bool m_active = false, m_playing = true, m_scrub = false;
    float m_time = 0.0f, m_speed = 1.0f;
    float m_holdDir = 0.0f;
    int m_lastSoundFrame = -1;
    int m_cam = CAM_FILMER, m_shownCam = -1;
    Vec3 m_camPos{0, 0, 0}, m_camTarget{0, 0, 0};
    int m_segment = -1;
    float m_side = 1.0f;

    SkaterRenderState m_skater;
    CameraRenderState m_view;
    AudioFrameState m_audio;
};
