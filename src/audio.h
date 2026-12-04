// Procedural sound (GL-free, unit tested): a small synthesizer for the board and the UI.
// No samples, no music: noise, sine partials, one-pole filters and envelopes.
// Thread safety: Synth is not locked internally. main.cpp changes parameters and fires
// triggers only between SDL_LockAudioDevice / SDL_UnlockAudioDevice, which blocks the
// audio callback that calls mix().
#pragma once
#include <cstdint>

enum Surface { SURF_CONCRETE, SURF_WOOD, SURF_ASPHALT };

// Surface under (x, z) on the Halvern Bay map: boardwalk planks, the DIY quarter and the
// Kicker Wall kicker are wood, streets and the parking lot are asphalt, everything else
// concrete (see world_layout.cpp).
inline int surfaceAt(float x, float z) {
    if (z > 61.6f && z < 75.f) return SURF_WOOD;
    if (x >= -14.f && x <= -6.f && z >= -40.2f && z <= -37.f) return SURF_WOOD;  // DIY quarter + deck
    if (x >= 74.f && x <= 76.5f && z >= -14.f && z <= -9.f) return SURF_WOOD;    // Kicker Wall kicker
    if (z >= 52.4f && z <= 61.6f) return SURF_ASPHALT;                       // main street
    if (x >= 29.4f && x <= 38.6f && z >= 20.f && z < 52.4f) return SURF_ASPHALT; // cross street
    if (x >= -58.5f && x <= -28.f && z >= 22.f && z < 48.f) return SURF_ASPHALT; // parking lot
    return SURF_CONCRETE;
}

struct Synth {
    // ---- parameters (set per frame) ----
    void setRoll(float speed, int surface) { rollSpeed = speed; rollSurface = surface; }
    void setGrind(bool on, bool rail) { grindOn = on; grindRail = rail; }
    void setSlide(bool on) { slideOn = on; }
    void setMuted(bool m) { muted = m; }
    bool isMuted() const { return muted; }
    // ---- one-shot triggers ----
    void pop(float power = 0.5f);
    void land(float impact);            // m/s downwards
    void bail(float impact);
    void blip(float pitch = 1.f);       // UI navigation
    void jingle(bool success);          // challenge success (rising) or fail (falling)
    void cheer();                       // short crowd cheer (people nearby, big landing)
    void flutter();                     // pigeons taking off

    // Mono output, frames samples in [-1, 1] at rate Hz. Silent (exact zeros) when idle.
    void mix(float* out, int frames, int rate);

    // ---- state (public for tests) ----
    float rollSpeed = 0;
    int rollSurface = SURF_CONCRETE;
    bool grindOn = false, grindRail = false, slideOn = false, muted = false;
    float master = 0.8f;

private:
    uint32_t rng = 0x9E3779B9u;
    float noise();
    // smoothed continuous levels
    float rollAmp = 0, grindAmp = 0, scrapeAmp = 0, slideAmp = 0;
    float lpRoll = 0, lpRumble = 0, lpGrind1 = 0, lpGrind2 = 0, lpSlide = 0, lpHit = 0;
    float seamPhase = 0, seamEnv = 0;   // slab / plank seams clicking under the wheels
    float ringPh[3] = {0, 0, 0};
    // envelopes of the one-shots
    float popEnv = 0, popClick = 0, popPh = 0, popFreq = 180;
    float landEnv = 0, landNoise = 0, landPh = 0, landAmp = 0;
    float bailEnv = 0, bailNoise = 0, bailPh = 0, bailAmp = 0;
    float blipEnv = 0, blipPh = 0, blipFreq = 880;
    // crowd cheer: band passed noise with a few voices wobbling in level
    float cheerEnv = 0, cheerAtk = 0, lpCheer1 = 0, lpCheer2 = 0, cheerPh[3] = {0, 0, 0};
    // wing flutter: noise bursts at the wing beat rate
    float flutterEnv = 0, flutterPh = 0, lpFlutter = 0;
    // jingle: up to 4 notes in sequence
    float jingleT = -1, notePh = 0;
    bool jingleUp = true;
};
