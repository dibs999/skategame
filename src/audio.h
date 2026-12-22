// Pure C++17 procedural skateboarding DSP synthesizer (SDL2 AUDIO_F32SYS, 44.1kHz stereo).
// Works identically on Native Linux, Windows MinGW, and Emscripten WebAudio with zero external audio files.
// Features real-time stereo Schroeder tunnel reverb, 3 original procedural radio stations,
// moving-car Doppler engine audio, multi-bus mixing,
// and 21 polyphonic procedural one-shot SFX voices.
#pragma once

#include "skater_pose.h"

class AudioEngine {
public:
    enum UiSoundKind {
        UI_SOUND_TICK    = 0, // Subtle hover / navigation / slider step tick
        UI_SOUND_CONFIRM = 1, // Crisp confirm / toggle / fast-travel chime
        UI_SOUND_BACK    = 2  // Soft back / close tap
    };

    AudioEngine();
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool init();
    bool initOffline(int rate);                     // no device: samples are fetched by hand
    void renderOffline(float* stereo, int frames);
    void destroy();
    void update(const AudioFrameState& state);
    void setMuted(bool muted);
    void playUiSound(int kind);

private:
    struct Impl;
    Impl* impl_ = nullptr;
};
