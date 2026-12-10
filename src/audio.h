// Pure C++17 procedural skateboarding DSP synthesizer (SDL2 AUDIO_F32SYS, 44.1kHz stereo).
// Works identically on Native Linux and Emscripten WebAudio with zero external audio files.
// Supports live multi-bus mixing (Master / SFX / Board-Roll / Coastal Ambient) and crisp UI ticks.
#pragma once

#include "skater_pose.h"

class AudioEngine {
public:
    enum UiSoundKind {
        UI_SOUND_TICK    = 0, // Subtle Skate 3 hover / navigation / slider step tick
        UI_SOUND_CONFIRM = 1, // Crisp confirm / toggle / fast-travel chime
        UI_SOUND_BACK    = 2  // Soft back / close tap
    };

    AudioEngine();
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool init();
    void destroy();
    void update(const AudioFrameState& state);
    void setMuted(bool muted);
    void playUiSound(int kind);

private:
    struct Impl;
    Impl* impl_ = nullptr;
};
