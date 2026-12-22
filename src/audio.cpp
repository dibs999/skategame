// Pure C++17 procedural skateboarding DSP synthesizer using SDL_OpenAudioDevice (AUDIO_F32SYS).
// Synthesizes urethane wheel rolling rumble + sidewalk slab clack-clack pulses, surface-specific
// acoustics (concrete, asphalt, wood Skatelite, metal, grass), rail/ledge/coping grind scrape,
// powerslide urethane screech, high-speed wind rush, moving-car Doppler engine hum, real-time
// stereo Schroeder concrete tunnel reverb, 3 original procedural radio stations with
// slow-mo/bail lowpass ducking, a bass drop when slow motion starts, and 21 one-shot SFX voices.
#include "audio.h"

#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

inline float midiToHz(float midi) {
    return 440.0f * std::pow(2.0f, (midi - 69.0f) * (1.0f / 12.0f));
}

// PolyBLEP anti-aliasing correction for crisp, warm sawtooth/pulse oscillators
inline float polyBlep(float t, float dt) {
    if (dt <= 1e-6f) return 0.0f;
    if (t < dt) {
        float x = t / dt;
        return x + x - x * x - 1.0f;
    }
    if (t > 1.0f - dt) {
        float x = (t - 1.0f) / dt;
        return x * x + x + x + 1.0f;
    }
    return 0.0f;
}

inline float flushDenorm(float v) {
    return (std::fabs(v) < 1e-18f) ? 0.0f : v;
}

// ---- Fast Deterministic PRNG + Paul Kellet 7-Pole Pink Noise ----
struct PinkNoise {
    uint32_t rng = 0x2468ACE1u;
    float b0 = 0.0f, b1 = 0.0f, b2 = 0.0f, b3 = 0.0f, b4 = 0.0f, b5 = 0.0f, b6 = 0.0f;

    void seed(uint32_t s) { rng = s ? s : 0x2468ACE1u; }

    inline float white() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return static_cast<float>(static_cast<int32_t>(rng)) * (1.0f / 2147483648.0f);
    }

    inline float pink() {
        float w = white();
        b0 = 0.99886f * b0 + w * 0.0555179f;
        b1 = 0.99332f * b1 + w * 0.0750759f;
        b2 = 0.96900f * b2 + w * 0.1538520f;
        b3 = 0.86650f * b3 + w * 0.3104856f;
        b4 = 0.55000f * b4 + w * 0.5329522f;
        b5 = -0.7616f * b5 - w * 0.0168980f;
        float out = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362f) * 0.11f;
        b6 = w * 0.115926f;
        return out;
    }
};

// ---- Cytomic TPT State-Variable Filter (unconditionally stable) ----
struct SVF {
    float ic1eq = 0.0f;
    float ic2eq = 0.0f;
    float a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, k = 1.0f;

    void reset() { ic1eq = ic2eq = 0.0f; }

    void setCoeffs(float cutoffHz, float q, float sr) {
        float fc = clampf(cutoffHz, 22.0f, sr * 0.42f);
        float g = std::tan(PI * fc / sr);
        k = 1.0f / std::max(0.5f, q);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    inline void tick(float v0, float& lp, float& bp, float& hp) {
        float v3 = v0 - ic2eq;
        float v1 = a1 * ic1eq + a2 * v3;
        float v2 = ic2eq + a2 * ic1eq + a3 * v3;
        ic1eq = flushDenorm(2.0f * v1 - ic1eq);
        ic2eq = flushDenorm(2.0f * v2 - ic2eq);
        lp = v2;
        bp = v1;
        hp = v0 - k * v1 - v2;
    }

    inline float tickLP(float v0) { float l, b, h; tick(v0, l, b, h); return l; }
    inline float tickBP(float v0) { float l, b, h; tick(v0, l, b, h); return b; }
    inline float tickHP(float v0) { float l, b, h; tick(v0, l, b, h); return h; }
};

// ---- Zero-Allocation Real-Time Stereo Schroeder Reverb Bus ----
// 4 parallel lowpass-damped comb filters + 2 series all-pass diffusers per channel.
template <int MAX_LEN>
struct DampedComb {
    float buf[MAX_LEN] = {};
    int len = 1024;
    int idx = 0;
    float lp = 0.0f;

    void init(int delaySamples) {
        std::memset(buf, 0, sizeof(buf));
        len = std::max(32, std::min(delaySamples, MAX_LEN - 1));
        idx = 0;
        lp = 0.0f;
    }

    inline float tick(float in, float feedback, float damp) {
        float y = buf[idx];
        lp = flushDenorm(y * (1.0f - damp) + lp * damp);
        buf[idx] = flushDenorm(in + lp * feedback);
        if (++idx >= len) idx = 0;
        return y;
    }
};

template <int MAX_LEN>
struct AllPassDiffuser {
    float buf[MAX_LEN] = {};
    int len = 256;
    int idx = 0;

    void init(int delaySamples) {
        std::memset(buf, 0, sizeof(buf));
        len = std::max(16, std::min(delaySamples, MAX_LEN - 1));
        idx = 0;
    }

    inline float tick(float in, float g) {
        float b = buf[idx];
        float v = flushDenorm(in + b * g);
        buf[idx] = v;
        if (++idx >= len) idx = 0;
        return b - v * g;
    }
};

struct SchroederReverb {
    DampedComb<2560>      combL[4];
    DampedComb<2560>      combR[4];
    AllPassDiffuser<768>  apL[2];
    AllPassDiffuser<768>  apR[2];
    float tailTimer = 0.0f;

    void init(float sr) {
        float scale = clampf(sr / 44100.0f, 0.5f, 1.25f);
        static constexpr int kCombL[4] = {1559, 1693, 1847, 2017};
        static constexpr int kCombR[4] = {1583, 1721, 1871, 2039};
        static constexpr int kApL[2]   = {241, 557};
        static constexpr int kApR[2]   = {251, 571};
        for (int i = 0; i < 4; ++i) {
            combL[i].init((int)(kCombL[i] * scale));
            combR[i].init((int)(kCombR[i] * scale));
        }
        for (int i = 0; i < 2; ++i) {
            apL[i].init((int)(kApL[i] * scale));
            apR[i].init((int)(kApR[i] * scale));
        }
        tailTimer = 0.0f;
    }

    inline void process(float inL, float inR, float amount, float invSr,
                        float& outWetL, float& outWetR) {
        if (amount > 0.004f) {
            tailTimer = 1.85f;
        } else if (tailTimer > 0.0f) {
            tailTimer = std::max(0.0f, tailTimer - invSr);
        }
        if (tailTimer <= 0.0f) {
            outWetL = 0.0f;
            outWetR = 0.0f;
            return;
        }

        // Cross-feed slightly for expansive concrete culvert stereo reflection image
        float sendGain = amount;
        float xL = (inL * 0.72f + inR * 0.28f) * sendGain;
        float xR = (inR * 0.72f + inL * 0.28f) * sendGain;

        float fb   = lerpf(0.75f, 0.855f, amount);
        float damp = 0.30f;

        float sumL = 0.0f, sumR = 0.0f;
        for (int i = 0; i < 4; ++i) {
            sumL += combL[i].tick(xL, fb, damp);
            sumR += combR[i].tick(xR, fb, damp);
        }
        sumL *= 0.25f;
        sumR *= 0.25f;

        sumL = apL[0].tick(sumL, 0.52f);
        sumL = apL[1].tick(sumL, 0.48f);
        sumR = apR[0].tick(sumR, 0.52f);
        sumR = apR[1].tick(sumR, 0.48f);

        float tailFade = smoothstep(0.0f, 0.25f, tailTimer);
        outWetL = sumL * tailFade;
        outWetR = sumR * tailFade;
    }
};

// ---- Damped Impulse Resonator (for sidewalk slab clacks & knocks) ----
struct ClackResonator {
    float env = 0.0f;
    float phase1 = 0.0f;
    float phase2 = 0.0f;
    float freq1 = 220.0f;
    float freq2 = 960.0f;
    float amp = 0.0f;
    float decay = 0.996f;

    void trigger(float strength, float f1, float f2, float decayMs, float sr) {
        amp = std::min(1.5f, strength);
        env = 1.0f;
        freq1 = f1;
        freq2 = f2;
        phase1 = 0.0f;
        phase2 = 0.0f;
        decay = std::exp(-1.0f / std::max(1.0f, (decayMs * 0.001f) * sr));
    }

    inline float tick(float sr, float noiseSample) {
        if (env < 1e-4f) return 0.0f;
        float invSr = 1.0f / sr;
        phase1 += freq1 * invSr;
        phase2 += freq2 * invSr;
        if (phase1 > 1.0f) phase1 -= 1.0f;
        if (phase2 > 1.0f) phase2 -= 1.0f;
        float s = std::sin(phase1 * TAU) * 0.60f
                + std::sin(phase2 * TAU) * 0.25f * env
                + noiseSample * 0.28f * env * env;
        float out = s * env * amp;
        env *= decay;
        return out;
    }
};

// ---- 3-Station Procedural Music Synthesizer (Zero External Audio Files!) ----
// Station 1: SKATE PUNK (168 BPM — palm-muted power chords, punchy punk beat, lead hook)
// Station 2: LO-FI VARNHAVEN (88 BPM — Rhodes jazz 7th/9th chords, sub-bass, swung boom-bap)
// Station 3: COASTAL SURF (136 BPM — twangy spring-reverb surf guitar, walking bass, upbeat drums)
struct SkateRadioSynth {
    int   curStation = 0;
    int   pendingStation = 0;
    float stationFade = 0.0f;

    float stepTimer = 0.0f;
    int   stepIdx = 0;
    float tremPhase = 0.0f;
    uint32_t rng = 0x5CA7E301u;

    // Drums
    float kickEnv = 0.0f, kickPhase = 0.0f, kickPitchEnv = 0.0f;
    float snareEnv = 0.0f, snareTonePhase = 0.0f;
    float hatEnv = 0.0f, hatDecay = 0.997f;
    float crashEnv = 0.0f, crashPh1 = 0.0f, crashPh2 = 0.0f;
    SVF   snareBp, hatHp, crashHp;

    // Bass
    float bassPhase = 0.0f, bassFreq = 82.4f, bassEnv = 0.0f, bassDecay = 0.9995f;
    SVF   bassLp;

    // 4-voice chord synth
    struct ChordVoice {
        float ph1 = 0.0f;
        float ph2 = 0.0f;
        float freq = 220.0f;
        float env = 0.0f;
        float decay = 0.9994f;
        float tineEnv = 0.0f;
    };
    ChordVoice chords[4];
    SVF chordLpL, chordLpR, chordHp;

    // Lead melody voice
    float leadPh1 = 0.0f, leadPh2 = 0.0f, leadFreq = 440.0f;
    float leadEnv = 0.0f, leadDecay = 0.9994f;
    SVF   leadLp;

    // Dedicated compact surf spring-reverb for Station 3
    DampedComb<1536>     surfComb1, surfComb2;
    AllPassDiffuser<320> surfAp1, surfAp2;

    // Master music slow-mo & bail lowpass ducking filters
    SVF   duckLpL, duckLpR;
    float sDuckCutoff = 14000.0f;
    float sDuckGain = 1.0f;
    float sTimeScale = 1.0f;
    int   duckUpdateCnt = 0;

    inline float white() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return static_cast<float>(static_cast<int32_t>(rng)) * (1.0f / 2147483648.0f);
    }

    void init(float sr) {
        curStation = 0;
        pendingStation = 0;
        stationFade = 0.0f;
        stepTimer = 0.0f;
        stepIdx = 0;
        tremPhase = 0.0f;
        snareBp.setCoeffs(2150.0f, 1.35f, sr);
        hatHp.setCoeffs(7400.0f, 0.80f, sr);
        crashHp.setCoeffs(4600.0f, 0.70f, sr);
        bassLp.setCoeffs(420.0f, 0.90f, sr);
        chordLpL.setCoeffs(2400.0f, 0.85f, sr);
        chordLpR.setCoeffs(2450.0f, 0.85f, sr);
        chordHp.setCoeffs(130.0f, 0.70f, sr);
        leadLp.setCoeffs(3100.0f, 1.0f, sr);

        float sc = clampf(sr / 44100.0f, 0.5f, 1.25f);
        surfComb1.init((int)(941 * sc));
        surfComb2.init((int)(1237 * sc));
        surfAp1.init((int)(137 * sc));
        surfAp2.init((int)(229 * sc));

        duckLpL.setCoeffs(14000.0f, 0.707f, sr);
        duckLpR.setCoeffs(14000.0f, 0.707f, sr);
        sDuckCutoff = 14000.0f;
        sDuckGain = 1.0f;
        sTimeScale = 1.0f;
        duckUpdateCnt = 0;
    }

    void resetVoices(int st, float sr) {
        kickEnv = snareEnv = hatEnv = crashEnv = bassEnv = leadEnv = 0.0f;
        for (int i = 0; i < 4; ++i) {
            chords[i].env = 0.0f;
            chords[i].tineEnv = 0.0f;
        }
        stepIdx = 0;
        stepTimer = 0.0f;

        if (st == 1) { // SKATE PUNK
            bassLp.setCoeffs(640.0f, 1.0f, sr);
            chordLpL.setCoeffs(2450.0f, 1.1f, sr);
            chordLpR.setCoeffs(2550.0f, 1.1f, sr);
            leadLp.setCoeffs(3200.0f, 1.2f, sr);
        } else if (st == 2) { // LO-FI VARNHAVEN
            bassLp.setCoeffs(260.0f, 0.80f, sr);
            chordLpL.setCoeffs(1750.0f, 0.75f, sr);
            chordLpR.setCoeffs(1820.0f, 0.75f, sr);
            leadLp.setCoeffs(2100.0f, 0.80f, sr);
        } else if (st == 3) { // COASTAL SURF
            bassLp.setCoeffs(520.0f, 0.90f, sr);
            chordLpL.setCoeffs(3300.0f, 1.0f, sr);
            chordLpR.setCoeffs(3420.0f, 1.0f, sr);
            leadLp.setCoeffs(3800.0f, 1.15f, sr);
        }
    }

    void triggerKick(float amp) {
        kickEnv = amp;
        kickPitchEnv = 1.0f;
        kickPhase = 0.0f;
    }

    void triggerSnare(float amp) {
        snareEnv = amp;
        snareTonePhase = 0.0f;
    }

    void triggerHat(float amp, float decayMs, float sr) {
        hatEnv = amp;
        hatDecay = std::exp(-1.0f / std::max(1.0f, (decayMs * 0.001f) * sr));
    }

    void triggerBass(int midi, float amp, float decayMs, float sr) {
        bassFreq = midiToHz((float)midi);
        bassEnv = amp;
        bassDecay = std::exp(-1.0f / std::max(1.0f, (decayMs * 0.001f) * sr));
    }

    void triggerChord(const int notes[4], float amp, float decayMs, float sr) {
        float d = std::exp(-1.0f / std::max(1.0f, (decayMs * 0.001f) * sr));
        for (int i = 0; i < 4; ++i) {
            if (notes[i] > 0) {
                chords[i].freq = midiToHz((float)notes[i]);
                chords[i].env = amp;
                chords[i].decay = d;
                chords[i].tineEnv = amp;
            }
        }
    }

    void triggerLead(int midi, float amp, float decayMs, float sr) {
        if (midi <= 0) return;
        leadFreq = midiToHz((float)midi);
        leadEnv = amp;
        leadDecay = std::exp(-1.0f / std::max(1.0f, (decayMs * 0.001f) * sr));
    }

    void triggerStep(int st, int step, float sr) {
        int bar = (step >> 4) & 7;  // 0..7 (8-bar structure)
        int s   = step & 15;        // 0..15 (16th note in bar)

        if (st == 1) {
            // ---- STATION 1: SKATE PUNK (168 BPM, Key of E minor / G major) ----
            static const int kPunkChords[8][4] = {
                {40, 47, 52, 59}, // E5
                {36, 43, 48, 55}, // C5
                {43, 50, 55, 62}, // G5
                {38, 45, 50, 57}, // D5
                {40, 47, 52, 59}, // E5
                {36, 43, 48, 55}, // C5
                {45, 52, 57, 64}, // A5
                {47, 54, 59, 66}  // B5 turnaround
            };
            static const int kPunkBass[8] = {28, 24, 31, 26, 28, 24, 33, 35}; // E1, C1, G1, D1...

            // Punk double-time drums
            if (bar == 7 && s >= 12) {
                // Rapid 16th punk snare fill into bar 0
                triggerSnare(0.75f + 0.08f * (float)(s - 12));
                if (s == 12) triggerKick(0.90f);
            } else {
                if (s == 0 || s == 6 || s == 8 || s == 14) triggerKick((s == 0 || s == 8) ? 0.95f : 0.72f);
                if (s == 4 || s == 12) triggerSnare(0.88f);
                if ((s & 1) == 0) triggerHat((s == 0 || s == 8) ? 0.36f : 0.24f, (s == 14) ? 110.0f : 32.0f, sr);
            }
            if ((bar == 0 || bar == 4) && s == 0) crashEnv = 0.65f;

            // Driving palm-muted 8th-note power-chord guitar & bass
            if ((s & 1) == 0) {
                bool accent = (s == 0 || s == 6 || s == 12);
                triggerChord(kPunkChords[bar], accent ? 0.76f : 0.44f, accent ? 195.0f : 92.0f, sr);
                int bNote = kPunkBass[bar] + ((s == 14 && bar < 7) ? 2 : 0);
                triggerBass(bNote, accent ? 0.82f : 0.56f, 150.0f, sr);
            }

            // Energetic melodic skate-punk lead hook on bars 2-3 & 6-7
            if (bar == 2 || bar == 3 || bar == 6 || bar == 7) {
                static const int kHookA[16] = {76,0,79,0, 81,0,79,0, 76,0,74,0, 76,0,0,0};
                static const int kHookB[16] = {74,0,76,0, 79,0,76,0, 74,0,71,0, 69,0,71,0};
                static const int kHookC[16] = {76,0,79,0, 83,0,81,0, 79,0,76,0, 74,0,76,0};
                static const int kHookD[16] = {78,0,79,0, 78,0,74,0, 71,0,74,0, 76,0,0,0};
                int note = (bar == 2) ? kHookA[s] : (bar == 3 ? kHookB[s] : (bar == 6 ? kHookC[s] : kHookD[s]));
                if (note > 0) triggerLead(note, 0.55f, 180.0f, sr);
            }
        } else if (st == 2) {
            // ---- STATION 2: LO-FI VARNHAVEN (88 BPM, Jazz 7th/9th Rhodes + Boom-Bap) ----
            static const int kLofiChords[8][4] = {
                {53, 57, 60, 64}, // Dm9  (F3, A3, C4, E4)
                {53, 57, 59, 64}, // G13  (F3, A3, B3, E4)
                {52, 55, 59, 62}, // Cmaj9(E3, G3, B3, D4)
                {55, 60, 64, 67}, // Am7  (G3, C4, E4, G4)
                {53, 57, 60, 64}, // Dm9
                {53, 57, 59, 65}, // G7sus/13
                {52, 55, 59, 64}, // Cmaj7
                {55, 61, 64, 69}  // A7   (G3, C#4, E4, A4)
            };
            static const int kLofiBass[8] = {38, 43, 36, 45, 38, 43, 36, 33}; // D2, G2, C2, A2...

            // Warm swung boom-bap groove
            if (s == 0 || s == 7 || s == 10 || (bar % 2 == 1 && s == 15)) {
                triggerKick((s == 0 || s == 10) ? 0.88f : 0.52f);
            }
            if (s == 4 || s == 12) triggerSnare(0.62f);
            if ((s & 1) == 0) {
                triggerHat((s % 4 == 0) ? 0.24f : 0.14f, (s == 14) ? 140.0f : 38.0f, sr);
            } else if (s == 3 || s == 11) {
                triggerHat(0.09f, 28.0f, sr); // Subtle ghost hat
            }

            // Lush syncopated Rhodes chords + mellow walking sub-bass
            if (s == 0 || s == 10) {
                triggerChord(kLofiChords[bar], (s == 0) ? 0.62f : 0.42f, 920.0f, sr);
            }
            if (s == 0 || s == 6 || s == 10) {
                int bNote = kLofiBass[bar] + ((s == 6) ? 7 : 0);
                triggerBass(bNote, (s == 0) ? 0.78f : 0.58f, 460.0f, sr);
            }

            // Smooth jazzy California top-line Rhodes melody on bars 2-3 & 6-7
            if (bar == 2 || bar == 3 || bar == 6 || bar == 7) {
                static const int kJazzLick1[16] = {76,0,0,74, 0,0,72,0, 71,0,72,0, 74,0,0,0};
                static const int kJazzLick2[16] = {72,0,0,69, 0,0,67,0, 69,0,72,0, 76,0,0,0};
                int note = (bar == 2 || bar == 6) ? kJazzLick1[s] : kJazzLick2[s];
                if (note > 0) triggerLead(note, 0.36f, 420.0f, sr);
            }
        } else if (st == 3) {
            // ---- STATION 3: COASTAL SURF (136 BPM, Spring-Reverb Twangy Surf Guitar) ----
            static const int kSurfChords[8][4] = {
                {45, 48, 52, 57}, // Am
                {45, 48, 52, 57}, // Am
                {50, 53, 57, 62}, // Dm
                {40, 44, 47, 52}, // E7
                {41, 45, 48, 53}, // F
                {43, 47, 50, 55}, // G
                {45, 48, 52, 57}, // Am
                {40, 44, 47, 50}  // E7 turnaround
            };
            static const int kSurfRoot[8] = {33, 33, 38, 28, 29, 31, 33, 28};

            // Upbeat classic surf drums (driving snare surf pattern + turnaround roll!)
            if (bar == 7 && s >= 8) {
                triggerSnare(0.62f + 0.04f * (float)(s - 8));
                if ((s & 3) == 0) triggerKick(0.85f);
            } else {
                if (s == 0 || s == 6 || s == 8) triggerKick(0.86f);
                if (s == 4 || s == 10 || s == 12) triggerSnare((s == 10) ? 0.50f : 0.78f);
                if ((s & 1) == 0) triggerHat((s % 4 == 0) ? 0.32f : 0.18f, 95.0f, sr); // Shimmery surf ride
            }
            if ((bar == 0 || bar == 4) && s == 0) crashEnv = 0.55f;

            // Walking California beach bass (quarter/eighth walk: root, 3rd, 5th, 6th, 5th, 3rd)
            if ((s & 1) == 0) {
                static const int kWalkOff[8] = {0, 0, 3, 7, 9, 7, 5, 3};
                int bNote = kSurfRoot[bar] + kWalkOff[(s >> 1) & 7];
                triggerBass(bNote, (s % 4 == 0) ? 0.76f : 0.58f, 185.0f, sr);
            }

            // Crisp offbeat surf guitar chord stabs
            if (s == 0 || s == 4 || s == 8 || s == 12) {
                triggerChord(kSurfChords[bar], (s == 0) ? 0.58f : 0.44f, 190.0f, sr);
            }

            // Iconic twangy tremolo surf guitar melody riff (A harmonic minor / Phrygian surf!)
            static const int kSurfRiff0[16] = {69,69,71,72, 76,76,77,76, 72,71,69,69, 68,69,71,72};
            static const int kSurfRiff1[16] = {74,74,76,77, 81,81,79,77, 76,74,72,71, 68,71,76,0};
            static const int kSurfRiff2[16] = {77,0,76,0,   74,0,72,0,   71,72,74,76, 79,77,76,74};
            static const int kSurfRiff3[16] = {76,76,74,72, 71,71,68,68, 69,0,72,0,   76,0,0,0};
            int note = 0;
            if (bar == 0 || bar == 1) note = kSurfRiff0[s];
            else if (bar == 2 || bar == 3) note = kSurfRiff1[s];
            else if (bar == 4 || bar == 5) note = kSurfRiff2[s];
            else note = kSurfRiff3[s];
            if (note > 0) triggerLead(note, 0.56f, 130.0f, sr);
        }
    }

    inline void tick(int targetStation, bool ducked, bool slowMo, float sr,
                     float& outL, float& outR) {
        const float invSr = 1.0f / sr;
        int wantSt = std::max(0, std::min(3, targetStation));

        // Smooth station switch / fade without clicks
        if (wantSt != pendingStation) {
            pendingStation = wantSt;
        }
        if (curStation != pendingStation) {
            stationFade = std::max(0.0f, stationFade - invSr * 12.0f);
            if (stationFade <= 0.001f) {
                curStation = pendingStation;
                if (curStation > 0) resetVoices(curStation, sr);
            }
        } else if (curStation > 0) {
            stationFade = std::min(1.0f, stationFade + invSr * 8.0f);
        } else {
            stationFade = std::max(0.0f, stationFade - invSr * 12.0f);
        }

        if (curStation == 0 && stationFade <= 0.001f) {
            outL = 0.0f;
            outR = 0.0f;
            return;
        }

        // Smooth Slow-Mo / Bail lowpass ducking + gentle vinyl speed drag
        float tgtCut   = ducked ? 560.0f : 14000.0f;
        float tgtGain  = ducked ? 0.50f : 1.0f;
        float tgtScale = slowMo ? 0.64f : 1.0f;
        float smooth   = 1.0f - std::exp(-invSr * 14.0f);
        sDuckCutoff += (tgtCut - sDuckCutoff) * smooth;
        sDuckGain   += (tgtGain - sDuckGain) * smooth;
        sTimeScale  += (tgtScale - sTimeScale) * smooth;

        if (--duckUpdateCnt <= 0) {
            duckUpdateCnt = 32;
            duckLpL.setCoeffs(sDuckCutoff, 0.72f, sr);
            duckLpR.setCoeffs(sDuckCutoff, 0.72f, sr);
        }

        // Advance step sequencer (with Lo-Fi swing on odd 16ths!)
        float bpm = (curStation == 1) ? 168.0f : ((curStation == 2) ? 88.0f : 136.0f);
        float baseStepSec = 60.0f / (bpm * 4.0f);
        float swingMul = (curStation == 2) ? (((stepIdx & 1) == 0) ? 1.14f : 0.86f) : 1.0f;
        float stepDur = baseStepSec * swingMul;

        stepTimer -= invSr * sTimeScale;
        if (stepTimer <= 0.0f && curStation > 0) {
            triggerStep(curStation, stepIdx, sr);
            stepIdx = (stepIdx + 1) & 127;
            stepTimer += stepDur;
            if (stepTimer < 0.0f) stepTimer = stepDur;
        }

        float w = white();
        float pitchMul = sTimeScale;
        tremPhase += 4.3f * invSr;
        if (tremPhase >= 1.0f) tremPhase -= 1.0f;

        // ---- 1. Drums ----
        float drumL = 0.0f, drumR = 0.0f;
        if (kickEnv > 1e-4f) {
            float kHz = (46.0f + 106.0f * kickPitchEnv * kickPitchEnv) * pitchMul;
            kickPhase += kHz * invSr;
            if (kickPhase >= 1.0f) kickPhase -= 1.0f;
            float kSig = std::tanh(std::sin(kickPhase * TAU) * 1.45f) * kickEnv;
            drumL += kSig * 0.44f;
            drumR += kSig * 0.44f;
            kickPitchEnv *= std::exp(-invSr * 48.0f);
            kickEnv *= std::exp(-invSr * (curStation == 2 ? 10.5f : 13.5f));
        }
        if (snareEnv > 1e-4f) {
            snareTonePhase += (185.0f * pitchMul) * invSr;
            if (snareTonePhase >= 1.0f) snareTonePhase -= 1.0f;
            float sBody = std::sin(snareTonePhase * TAU) * 0.34f;
            float sSnap = snareBp.tickBP(w) * 0.88f;
            float sSig  = (sBody + sSnap) * snareEnv * 0.32f;
            drumL += sSig * 0.96f;
            drumR += sSig * 1.04f;
            snareEnv *= std::exp(-invSr * (curStation == 2 ? 22.0f : 18.0f));
        }
        if (hatEnv > 1e-4f) {
            float hSig = hatHp.tickHP(w) * hatEnv * 0.22f;
            drumL += hSig * 0.85f;
            drumR += hSig * 1.15f;
            hatEnv *= hatDecay;
        }
        if (crashEnv > 1e-4f) {
            crashPh1 += 3120.0f * invSr;
            crashPh2 += 4680.0f * invSr;
            if (crashPh1 >= 1.0f) crashPh1 -= 1.0f;
            if (crashPh2 >= 1.0f) crashPh2 -= 1.0f;
            float cNoise = crashHp.tickHP(w) * 0.72f
                         + (std::sin(crashPh1 * TAU) + std::sin(crashPh2 * TAU)) * 0.10f;
            float cSig = cNoise * crashEnv * 0.20f;
            drumL += cSig * 1.15f;
            drumR += cSig * 0.85f;
            crashEnv *= std::exp(-invSr * 2.8f);
        }

        // ---- 2. Bass ----
        float bassOut = 0.0f;
        if (bassEnv > 1e-4f) {
            float dt = bassFreq * pitchMul * invSr;
            bassPhase += dt;
            if (bassPhase >= 1.0f) bassPhase -= 1.0f;
            float raw = 0.0f;
            if (curStation == 2) {
                // Warm Lo-Fi sub-bass (round sine + touch of 2nd harmonic)
                raw = std::sin(bassPhase * TAU) * 0.88f + std::sin(bassPhase * TAU * 2.0f) * 0.14f;
            } else {
                // Punchy picked electric bass (PolyBLEP saw + sine body)
                float saw = (2.0f * bassPhase - 1.0f) - polyBlep(bassPhase, dt);
                raw = saw * 0.52f + std::sin(bassPhase * TAU) * 0.56f;
            }
            bassOut = bassLp.tickLP(raw) * bassEnv * 0.34f;
            bassEnv *= bassDecay;
        }

        // ---- 3. Polyphonic Chords (4 voices) ----
        float chL = 0.0f, chR = 0.0f;
        for (int i = 0; i < 4; ++i) {
            ChordVoice& cv = chords[i];
            if (cv.env <= 1e-4f) continue;
            float dt = cv.freq * pitchMul * invSr;
            cv.ph1 += dt;
            if (cv.ph1 >= 1.0f) cv.ph1 -= 1.0f;
            cv.ph2 += dt * 1.0038f;
            if (cv.ph2 >= 1.0f) cv.ph2 -= 1.0f;

            float sig = 0.0f;
            if (curStation == 1) {
                // Overdriven Skate Punk power chord guitar
                float s1 = (2.0f * cv.ph1 - 1.0f) - polyBlep(cv.ph1, dt);
                float s2 = (2.0f * cv.ph2 - 1.0f) - polyBlep(cv.ph2, dt * 1.0038f);
                sig = std::tanh((s1 + s2) * 1.35f) * cv.env * 0.16f;
            } else if (curStation == 2) {
                // Warm Rhodes electric piano (fundamental + sparkling FM bell-tine)
                float bell = std::sin(cv.ph1 * TAU * 3.0f) * cv.tineEnv * 0.35f;
                sig = (std::sin(cv.ph1 * TAU + bell) * 0.78f
                     + std::sin(cv.ph1 * TAU * 2.0f) * 0.16f * cv.tineEnv) * cv.env * 0.16f;
                cv.tineEnv *= std::exp(-invSr * 9.5f);
            } else {
                // Bright twangy clean Fender surf guitar
                float saw = (2.0f * cv.ph1 - 1.0f) - polyBlep(cv.ph1, dt);
                float pls = (cv.ph1 < 0.28f ? 1.0f : -1.0f) + polyBlep(cv.ph1, dt);
                sig = (saw * 0.45f + pls * 0.42f) * cv.env * 0.13f;
            }
            float pan = (i - 1.5f) * 0.22f;
            chL += sig * (0.70f - pan);
            chR += sig * (0.70f + pan);
            cv.env *= cv.decay;
        }

        if (curStation == 1) {
            chL = chordHp.tickHP(chordLpL.tickLP(chL));
            chR = chordLpR.tickLP(chR);
        } else if (curStation == 2) {
            float trL = 0.88f + 0.12f * std::sin(tremPhase * TAU);
            float trR = 0.88f - 0.12f * std::sin(tremPhase * TAU);
            chL = chordLpL.tickLP(chL) * trL;
            chR = chordLpR.tickLP(chR) * trR;
        } else {
            chL = chordLpL.tickLP(chL);
            chR = chordLpR.tickLP(chR);
        }

        // ---- 4. Lead Melody Voice ----
        float leadL = 0.0f, leadR = 0.0f;
        if (leadEnv > 1e-4f) {
            float dt = leadFreq * pitchMul * invSr;
            leadPh1 += dt;
            if (leadPh1 >= 1.0f) leadPh1 -= 1.0f;
            leadPh2 += dt * 1.0045f;
            if (leadPh2 >= 1.0f) leadPh2 -= 1.0f;

            float ls = 0.0f;
            if (curStation == 1) {
                float saw = (2.0f * leadPh1 - 1.0f) - polyBlep(leadPh1, dt);
                float sq  = (leadPh2 < 0.5f ? 1.0f : -1.0f);
                ls = leadLp.tickLP(std::tanh((saw * 0.65f + sq * 0.35f) * 1.9f)) * leadEnv * 0.16f;
            } else if (curStation == 2) {
                ls = leadLp.tickLP(std::sin(leadPh1 * TAU) * 0.82f
                                 + std::sin(leadPh1 * TAU * 2.0f) * 0.18f * leadEnv) * leadEnv * 0.18f;
            } else {
                // Bright surf guitar lead + wet spring reverb!
                float pls = (leadPh1 < 0.24f ? 1.0f : -1.0f) + polyBlep(leadPh1, dt);
                float saw = (2.0f * leadPh1 - 1.0f) - polyBlep(leadPh1, dt);
                ls = leadLp.tickLP(pls * 0.55f + saw * 0.45f) * leadEnv * 0.18f;
            }
            leadL = ls * 0.92f;
            leadR = ls * 1.08f;
            leadEnv *= leadDecay;
        }

        // Surf station spring reverb bus on guitar + lead
        if (curStation == 3) {
            float sprIn = (chL + chR) * 0.28f + (leadL + leadR) * 0.48f;
            float sp1 = surfComb1.tick(sprIn, 0.72f, 0.22f);
            float sp2 = surfComb2.tick(sprIn, 0.70f, 0.26f);
            float wetL = surfAp1.tick(sp1, 0.58f);
            float wetR = surfAp2.tick(sp2, 0.58f);
            chL += wetL * 0.34f;
            chR += wetR * 0.34f;
        }

        float sumL = (drumL + bassOut + chL + leadL) * stationFade * sDuckGain;
        float sumR = (drumR + bassOut + chR + leadR) * stationFade * sDuckGain;

        outL = duckLpL.tickLP(sumL) * 0.68f;
        outR = duckLpR.tickLP(sumR) * 0.68f;
    }
};

// ---- Polyphonic One-Shot Procedural Voice (21 Event Types) ----
struct OneShotVoice {
    bool active = false;
    AudioEventType type = AUD_POP;
    SurfaceType surf = SURF_CONCRETE;
    EdgeType edge = EDGE_RAIL;
    float intensity = 1.0f;
    float time = 0.0f;
    float duration = 0.1f;
    float phase1 = 0.0f;
    float phase2 = 0.0f;
    float phase3 = 0.0f;
    float phase4 = 0.0f;
    float phase5 = 0.0f;
    float pan = 0.0f; // -1..+1
    uint32_t rng = 0xA5A51234u;
    SVF f1;
    SVF f2;
    SVF f3;

    // A struck object: a handful of ringing modes and a noise burst, hit once or several times.
    // Every hit varies a little in place and strength, so no two pops sound the same.
    struct Mode { float step, phase, amp, gain, keep; };
    struct Hit { float t, amp; };
    static constexpr int MAX_MODES = 9, MAX_HITS = 7;
    Mode modes[MAX_MODES];
    Hit hits[MAX_HITS];
    int modeCount = 0, hitCount = 0, nextHit = 0;
    float burst = 0.0f, burstKeep = 0.0f, burstLow = 0.0f, burstHigh = 0.0f;

    inline float white() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return static_cast<float>(static_cast<int32_t>(rng)) * (1.0f / 2147483648.0f);
    }

    void addMode(float hz, float gain, float decay, float sr) {
        if (modeCount >= MAX_MODES) return;
        const float f = hz * (1.0f + 0.035f * white());
        modes[modeCount++] = {f / sr, 0.0f, 0.0f, gain * (1.0f + 0.25f * white()), std::exp(-decay / sr)};
    }
    void addHit(float t, float amp) {
        if (hitCount < MAX_HITS) hits[hitCount++] = {t, amp};
    }
    void setBurst(float decay, float low, float high, float sr) {
        burstKeep = std::exp(-decay / sr);
        burstLow = low;
        burstHigh = high;
    }
    // Seven plies of maple with trucks on: bending modes, stiffer and brighter towards the tips
    void addDeck(float level, float bright, float sr) {
        addMode(196.0f, 0.55f * level, 34.0f, sr);
        addMode(418.0f, 0.62f * level, 42.0f, sr);
        addMode(790.0f, 0.44f * level * bright, 55.0f, sr);
        addMode(1330.0f, 0.34f * level * bright, 74.0f, sr);
        addMode(2150.0f, 0.22f * level * bright, 105.0f, sr);
    }
    void addTrucks(float level, float sr) { // axle nuts, kingpin, bearings
        addMode(2870.0f, 0.13f * level, 46.0f, sr);
        addMode(4420.0f, 0.09f * level, 58.0f, sr);
    }
    float strike(float t, float noise) {
        while (nextHit < hitCount && t >= hits[nextHit].t) {
            const float a = hits[nextHit++].amp;
            for (int i = 0; i < modeCount; i++) modes[i].amp += modes[i].gain * a * (1.0f + 0.3f * white());
            burst += a;
        }
        float y = 0.0f;
        for (int i = 0; i < modeCount; i++) {
            Mode& m = modes[i];
            m.phase += m.step;
            if (m.phase >= 1.0f) m.phase -= 1.0f;
            y += std::sin(m.phase * TAU) * m.amp;
            m.amp *= m.keep;
        }
        y += (f1.tickBP(noise) * burstLow + f2.tickBP(noise) * burstHigh) * burst;
        burst *= burstKeep;
        return y;
    }

    void start(const AudioEvent& ev, uint32_t seedVal, float sr) {
        active = true;
        type = ev.type;
        surf = ev.surf;
        edge = ev.edge;
        intensity = clampf(ev.intensity, 0.15f, 2.0f);
        time = 0.0f;
        phase1 = phase2 = phase3 = phase4 = phase5 = 0.0f;
        rng = seedVal ? seedVal : 0x51F15EEDu;
        pan = white() * 0.22f;
        f1.reset();
        f2.reset();
        f3.reset();
        modeCount = hitCount = nextHit = 0;
        burst = 0.0f;
        const float ground = surf == SURF_GRASS ? 0.25f : (surf == SURF_WOOD ? 0.70f : 1.0f);

        switch (type) {
            case AUD_POP:
                // Tail tip against the ground, then the wheels leaving it
                duration = 0.20f;
                f1.setCoeffs(surf == SURF_METAL ? 2300.0f : 1500.0f, 0.9f, sr);
                f2.setCoeffs(4300.0f, 0.8f, sr);
                setBurst(230.0f, 1.10f * ground, 0.95f * ground, sr);
                addDeck(0.62f, 1.25f, sr);
                addTrucks(0.7f, sr);
                addHit(0.0f, 1.0f);
                addHit(0.016f + 0.010f * std::fabs(white()), 0.16f);
                break;
            case AUD_FLIP_WHOOSH:
                duration = 0.18f;
                f1.setCoeffs(650.0f, 3.5f, sr);
                break;
            case AUD_CATCH: // two soles on grip tape
                duration = 0.13f;
                f1.setCoeffs(900.0f, 0.9f, sr);
                f2.setCoeffs(2600.0f, 0.9f, sr);
                setBurst(120.0f, 0.55f, 0.30f, sr);
                addMode(150.0f, 0.50f, 60.0f, sr);
                addDeck(0.22f, 0.7f, sr);
                addHit(0.0f, 0.75f);
                addHit(0.012f + 0.020f * std::fabs(white()), 0.60f);
                break;
            case AUD_LAND: {
                // Front and back wheels never touch down together
                duration = 0.36f;
                const float hard = clampf(intensity, 0.3f, 1.5f);
                f1.setCoeffs(surf == SURF_WOOD ? 420.0f : 900.0f, 0.8f, sr);
                f2.setCoeffs(2700.0f, 0.8f, sr);
                setBurst(surf == SURF_WOOD ? 70.0f : 95.0f, 0.95f, 0.34f * ground, sr);
                addMode(surf == SURF_WOOD ? 74.0f : 62.0f, 0.85f * hard, surf == SURF_WOOD ? 17.0f : 26.0f, sr);
                addMode(surf == SURF_WOOD ? 138.0f : 116.0f, 0.60f, surf == SURF_WOOD ? 21.0f : 34.0f, sr);
                addDeck(0.50f, 0.85f * ground, sr);
                addTrucks(1.0f * ground, sr);
                const float gap = 0.010f + 0.022f * std::fabs(white());
                addHit(0.0f, 0.85f);
                addHit(gap, 0.75f);
                if (hard > 0.7f) addHit(gap + 0.055f + 0.02f * std::fabs(white()), 0.16f * hard); // trucks settle
                break;
            }
            case AUD_GRIND_LOCK:
                duration = (edge == EDGE_RAIL) ? 0.55f : 0.28f;
                f1.setCoeffs(edge == EDGE_RAIL ? 2100.0f : 1100.0f, 0.9f, sr);
                f2.setCoeffs(3900.0f, 0.9f, sr);
                setBurst(80.0f, 0.75f, 0.70f, sr);
                if (edge == EDGE_RAIL) { // a hollow steel tube rings, and not in harmonics
                    addMode(612.0f, 0.24f, 9.0f, sr);
                    addMode(1387.0f, 0.22f, 11.0f, sr);
                    addMode(2391.0f, 0.17f, 14.0f, sr);
                    addMode(3718.0f, 0.10f, 19.0f, sr);
                } else {
                    addMode(118.0f, 0.42f, 34.0f, sr);
                    addMode(355.0f, 0.36f, 48.0f, sr);
                }
                addDeck(0.34f, 0.9f, sr);
                addHit(0.0f, 0.85f);
                addHit(0.014f + 0.018f * std::fabs(white()), 0.55f);
                break;
            case AUD_PUSH_FOOT:
                duration = 0.13f;
                f1.setCoeffs(1250.0f, 1.6f, sr);
                break;
            case AUD_POWERSLIDE_BURST:
                duration = 0.20f;
                f1.setCoeffs(1650.0f, 11.0f, sr);
                f2.setCoeffs(2750.0f, 9.0f, sr);
                break;
            case AUD_REVERT:
                duration = 0.24f;
                f1.setCoeffs(1450.0f, 9.5f, sr);
                f2.setCoeffs(2400.0f, 7.0f, sr);
                break;
            case AUD_BAIL_IMPACT: {
                // Hip, shoulder, hands: soft heavy knocks and cloth dragging over the ground
                duration = 0.62f;
                f1.setCoeffs(420.0f, 0.7f, sr);
                f2.setCoeffs(1700.0f, 0.7f, sr);
                f3.setCoeffs(1250.0f, 0.6f, sr);
                setBurst(42.0f, 1.60f, 0.85f, sr);
                addMode(66.0f, 0.42f, 17.0f, sr);
                addMode(121.0f, 0.50f, 24.0f, sr);
                addMode(214.0f, 0.46f, 36.0f, sr);
                addMode(365.0f, 0.24f, 50.0f, sr);
                addHit(0.0f, 0.95f);
                addHit(0.075f + 0.04f * std::fabs(white()), 0.55f);
                addHit(0.190f + 0.07f * std::fabs(white()), 0.34f);
                break;
            }
            case AUD_BONE_CRACK:
                duration = 0.12f;
                f1.setCoeffs(1900.0f, 3.8f, sr);
                f2.setCoeffs(3650.0f, 4.5f, sr);
                break;
            case AUD_BOARD_BOUNCE: {
                // The board clatters away: shorter and shorter hops
                duration = 1.05f;
                f1.setCoeffs(1300.0f, 0.9f, sr);
                f2.setCoeffs(3600.0f, 0.9f, sr);
                setBurst(150.0f, 0.55f, 0.45f, sr);
                addDeck(0.55f, 1.1f, sr);
                addTrucks(1.6f, sr);
                float bt = 0.0f, gap = 0.17f + 0.05f * white(), amp = 0.95f;
                for (int i = 0; i < 6; i++) {
                    addHit(bt, amp);
                    bt += gap;
                    gap *= 0.70f + 0.10f * white();
                    amp *= 0.66f + 0.10f * white();
                }
                break;
            }
            case AUD_TRICK_CHIME:
                duration = (intensity > 1.15f) ? 0.56f : 0.34f;
                pan = 0.0f;
                break;
            case AUD_MULT_UP:
                duration = 0.62f;
                pan = 0.0f;
                break;
            case AUD_MARKER_SET:
                duration = 0.14f;
                pan = 0.0f;
                break;
            case AUD_MARKER_TELEPORT:
                duration = 0.24f;
                f1.setCoeffs(1200.0f, 3.2f, sr);
                pan = 0.0f;
                break;
            case AUD_CAR_HONK:
                duration = 0.44f;
                f1.setCoeffs(980.0f, 1.4f, sr);
                pan = white() * 0.38f;
                break;
            case AUD_CROWD_CHEER:
                duration = 1.65f;
                f1.setCoeffs(680.0f, 1.5f, sr);
                f2.setCoeffs(1460.0f, 2.0f, sr);
                f3.setCoeffs(2600.0f, 1.6f, sr);
                pan = 0.0f;
                break;
            case AUD_GATE_PASS:
                duration = 0.48f;
                f1.setCoeffs(1400.0f, 2.2f, sr);
                pan = 0.0f;
                break;
            case AUD_PROP_DROP:
                duration = 0.28f;
                f1.setCoeffs(380.0f, 1.3f, sr);
                f2.setCoeffs(1850.0f, 3.2f, sr);
                pan = 0.0f;
                break;
            case AUD_MILESTONE:
                duration = 1.18f;
                pan = 0.0f;
                break;
            case AUD_KNOCK: {
                // Hollow rubber for the cone, dry cardboard for everything else, then it rolls out
                const bool rubber = surf == SURF_CONCRETE;
                duration = 0.8f;
                f1.setCoeffs(rubber ? 520.0f : 900.0f, 1.2f, sr);
                f2.setCoeffs(rubber ? 1500.0f : 2600.0f, 0.9f, sr);
                setBurst(rubber ? 60.0f : 48.0f, 0.6f, rubber ? 0.10f : 0.28f, sr);
                addMode(rubber ? 168.0f : 122.0f, 0.75f, rubber ? 24.0f : 34.0f, sr);
                addMode(rubber ? 327.0f : 241.0f, 0.42f, rubber ? 31.0f : 40.0f, sr);
                addHit(0.0f, 1.0f);
                addHit(0.21f + 0.05f * white(), 0.45f);
                addHit(0.37f + 0.05f * white(), 0.26f);
                addHit(0.49f + 0.04f * white(), 0.14f);
                break;
            }
            case AUD_SPLASH:
                // Slap on the surface, the hole closing over it, drops coming down again
                duration = 1.7f;
                f1.setCoeffs(310.0f, 0.8f, sr);
                f2.setCoeffs(1250.0f, 0.6f, sr);
                f3.setCoeffs(4200.0f, 0.7f, sr);
                pan = 0.0f;
                break;
            case AUD_WALLRIDE:
                duration = 0.26f;
                f1.setCoeffs(surf == SURF_WOOD ? 320.0f : 720.0f,
                             surf == SURF_WOOD ? 3.2f : 1.8f, sr);
                f2.setCoeffs(1680.0f, 2.6f, sr);
                break;
            default:
                duration = 0.10f;
                break;
        }
    }

    inline void render(float sr, float& outL, float& outR) {
        if (!active) return;
        float invSr = 1.0f / sr;
        float t = time;
        time += invSr;
        if (t >= duration) {
            active = false;
            return;
        }

        float mono = 0.0f;
        float w = white();

        switch (type) {
            case AUD_POP: {
                mono = strike(t, w) * 0.62f * std::min(1.4f, intensity);
                break;
            }
            case AUD_FLIP_WHOOSH: {
                float normT = t / duration;
                float env = std::sin(normT * PI);
                env *= env;
                float sweepHz = 420.0f + 1080.0f * std::sin(normT * PI);
                if (((int)(t * sr) & 31) == 0) f1.setCoeffs(sweepHz, 3.4f, sr);
                mono = f1.tickBP(w) * env * 0.34f * intensity;
                pan = lerpf(-0.45f, 0.45f, normT);
                break;
            }
            case AUD_CATCH: {
                mono = strike(t, w) * 0.42f * intensity;
                break;
            }
            case AUD_LAND: {
                mono = strike(t, w) * 0.62f * (0.45f + 0.75f * std::min(1.4f, intensity));
                break;
            }
            case AUD_KNOCK: {
                mono = strike(t, w) * 0.42f * (0.35f + 0.65f * intensity);
                break;
            }
            case AUD_SPLASH: {
                const float slap = std::exp(-t * 34.0f), plunge = smoothstep(0.03f, 0.16f, t) * std::exp(-std::max(0.0f, t - 0.16f) * 5.2f);
                const float rain = smoothstep(0.22f, 0.55f, t) * std::exp(-std::max(0.0f, t - 0.55f) * 3.6f) * (0.55f + 0.45f * std::sin(t * 61.0f) * std::sin(t * 23.0f));
                mono = (f1.tickBP(w) * (slap * 1.1f + plunge * 1.25f) + f2.tickBP(w) * (slap * 0.8f + plunge * 0.42f) + f3.tickBP(w) * (slap * 0.35f + rain * 0.30f)) * 0.85f * (0.4f + 0.6f * std::min(1.4f, intensity));
                break;
            }
            case AUD_GRIND_LOCK: {
                mono = strike(t, w) * 0.46f * intensity;
                break;
            }
            case AUD_PUSH_FOOT: {
                float normT = t / duration;
                float scrapeEnv = std::sin(normT * PI) * std::exp(-t * 12.0f);
                float heelEnv = std::exp(-t * 75.0f);
                phase1 += 130.0f * invSr;
                mono = (f1.tickBP(w) * scrapeEnv * 0.42f
                      + std::sin(phase1 * TAU) * heelEnv * 0.28f) * 0.44f * intensity;
                break;
            }
            case AUD_POWERSLIDE_BURST: {
                float normT = t / duration;
                float env = std::sin(normT * PI);
                if (((int)(t * sr) & 31) == 0) {
                    f1.setCoeffs(1550.0f + 350.0f * std::sin(normT * PI), 11.0f, sr);
                }
                mono = (f1.tickBP(w) * 0.65f + f2.tickBP(w) * 0.35f) * env * 0.32f * intensity;
                break;
            }
            case AUD_REVERT: {
                float normT = t / duration;
                float env = std::sin(normT * PI);
                if (((int)(t * sr) & 31) == 0) {
                    float chirpHz = 1280.0f + 880.0f * std::sin(normT * PI);
                    f1.setCoeffs(chirpHz, 10.5f, sr);
                    f2.setCoeffs(chirpHz * 1.62f, 7.5f, sr);
                }
                mono = (f1.tickBP(w) * 0.72f + f2.tickBP(w) * 0.34f + w * 0.08f) * env * 0.34f * intensity;
                break;
            }
            case AUD_BAIL_IMPACT: {
                mono = strike(t, w) * 0.58f * std::min(1.5f, intensity);
                mono += f3.tickBP(w) * smoothstep(0.02f, 0.10f, t) * std::exp(-t * 6.0f) * 0.26f * intensity;
                break;
            }
            case AUD_BONE_CRACK: {
                float snap1 = std::exp(-t * 210.0f);
                float snap2 = (t > 0.022f) ? std::exp(-(t - 0.022f) * 190.0f) * 0.85f : 0.0f;
                float env = snap1 + snap2;
                phase1 += 680.0f * invSr;
                float crack = f1.tickBP(w) * 0.95f + f2.tickBP(w) * 0.85f
                            + std::sin(phase1 * TAU) * 0.35f;
                mono = crack * env * 0.62f * intensity;
                break;
            }
            case AUD_BOARD_BOUNCE: {
                mono = strike(t, w) * 0.46f * intensity;
                break;
            }
            case AUD_TRICK_CHIME: {
                if (intensity > 1.15f) {
                    static constexpr float notes[4] = {523.25f, 659.25f, 783.99f, 1046.50f};
                    static constexpr float onset[4] = {0.00f,   0.045f,  0.090f,  0.140f};
                    float* ph[4] = {&phase1, &phase2, &phase3, &phase4};
                    float sumL = 0.0f, sumR = 0.0f;
                    for (int i = 0; i < 4; ++i) {
                        if (t < onset[i]) continue;
                        float nt = t - onset[i];
                        float env = smoothstep(0.0f, 0.005f, nt) * std::exp(-nt * 8.5f);
                        *ph[i] += notes[i] * invSr;
                        float tone = std::sin((*ph[i]) * TAU) * 0.72f
                                   + std::sin((*ph[i]) * TAU * 2.0f) * 0.20f * env;
                        float p = -0.30f + 0.20f * (float)i;
                        sumL += tone * env * (0.5f - p * 0.4f);
                        sumR += tone * env * (0.5f + p * 0.4f);
                    }
                    outL += sumL * 0.24f;
                    outR += sumR * 0.24f;
                    return;
                } else {
                    float env1 = smoothstep(0.0f, 0.004f, t) * std::exp(-t * 14.0f);
                    float env2 = (t > 0.035f) ? (smoothstep(0.0f, 0.004f, t - 0.035f) * std::exp(-(t - 0.035f) * 12.0f)) : 0.0f;
                    phase1 += 587.33f * invSr;
                    phase2 += 880.00f * invSr;
                    float t1 = (std::sin(phase1 * TAU) + 0.22f * std::sin(phase1 * TAU * 2.0f)) * env1;
                    float t2 = (std::sin(phase2 * TAU) + 0.18f * std::sin(phase2 * TAU * 2.0f)) * env2;
                    outL += (t1 * 0.60f + t2 * 0.45f) * 0.16f * intensity;
                    outR += (t1 * 0.45f + t2 * 0.60f) * 0.16f * intensity;
                    return;
                }
            }
            case AUD_MULT_UP: {
                static constexpr float notes[3] = {392.00f, 587.33f, 783.99f};
                static constexpr float onset[3] = {0.00f,   0.065f,  0.130f};
                float* ph[3] = {&phase1, &phase2, &phase3};
                float sumL = 0.0f, sumR = 0.0f;
                for (int i = 0; i < 3; ++i) {
                    if (t < onset[i]) continue;
                    float nt = t - onset[i];
                    float env = smoothstep(0.0f, 0.006f, nt) * std::exp(-nt * 6.8f);
                    *ph[i] += notes[i] * invSr;
                    float tone = std::sin((*ph[i]) * TAU) * 0.68f
                               + std::sin((*ph[i]) * TAU * 2.0f) * 0.24f * env
                               + std::sin((*ph[i]) * TAU * 3.0f) * 0.08f * env * env;
                    float p = (i - 1) * 0.35f;
                    sumL += tone * env * (0.55f - p * 0.4f);
                    sumR += tone * env * (0.55f + p * 0.4f);
                }
                outL += sumL * 0.26f;
                outR += sumR * 0.26f;
                return;
            }
            case AUD_MARKER_SET: {
                float f = (t < 0.055f) ? 880.0f : 1318.5f;
                float segT = (t < 0.055f) ? t : (t - 0.055f);
                float env = smoothstep(0.0f, 0.003f, segT) * std::exp(-segT * 34.0f);
                phase1 += f * invSr;
                mono = std::sin(phase1 * TAU) * env * 0.16f;
                break;
            }
            case AUD_MARKER_TELEPORT: {
                float normT = t / duration;
                float env = std::sin(normT * PI);
                float f = 380.0f + 1240.0f * normT * normT;
                phase1 += f * invSr;
                phase2 += (f * 1.5f) * invSr;
                mono = (std::sin(phase1 * TAU) * 0.55f + std::sin(phase2 * TAU) * 0.22f
                      + f1.tickBP(w) * 0.25f) * env * 0.18f;
                break;
            }
            case AUD_CAR_HONK: {
                // Authentic dual-tone California car horn (F4 349.2Hz + A4 440Hz, crisp double-beep)
                float b1 = smoothstep(0.0f, 0.012f, t) * (1.0f - smoothstep(0.145f, 0.170f, t));
                float b2 = smoothstep(0.215f, 0.228f, t) * (1.0f - smoothstep(0.405f, 0.435f, t));
                float env = b1 + b2;
                phase1 += 349.23f * invSr;
                phase2 += 440.00f * invSr;
                if (phase1 >= 1.0f) phase1 -= 1.0f;
                if (phase2 >= 1.0f) phase2 -= 1.0f;
                float h1 = std::tanh((std::sin(phase1 * TAU) + 0.55f * std::sin(phase1 * TAU * 2.0f)
                                    + 0.30f * std::sin(phase1 * TAU * 3.0f)) * 1.4f);
                float h2 = std::tanh((std::sin(phase2 * TAU) + 0.55f * std::sin(phase2 * TAU * 2.0f)
                                    + 0.30f * std::sin(phase2 * TAU * 3.0f)) * 1.4f);
                mono = f1.tickBP((h1 + h2) * 0.5f) * env * 0.36f * intensity;
                break;
            }
            case AUD_CROWD_CHEER: {
                // Stadium / skatepark bleacher crowd cheer roar (stereo formant-filtered noise + wave swell)
                float attack = smoothstep(0.0f, 0.14f, t);
                float decay  = std::exp(-std::max(0.0f, t - 0.28f) * 2.2f);
                float swell  = 0.78f + 0.22f * std::sin(t * TAU * 4.5f) * std::exp(-t * 1.4f);
                float env = attack * decay * swell;

                float w2 = white();
                float low = f1.tickBP((w + w2) * 0.5f);
                float midL = f2.tickBP(w);
                float hiR  = f3.tickBP(w2);
                // Subtle excited vocal shimmer
                phase1 += (540.0f + 160.0f * std::sin(t * 9.0f)) * invSr;
                float cheerL = (low * 0.45f + midL * 0.70f + hiR * 0.32f + std::sin(phase1 * TAU) * 0.04f) * env;
                float cheerR = (low * 0.45f + hiR * 0.52f + midL * 0.48f - std::sin(phase1 * TAU) * 0.04f) * env;
                outL += cheerL * 0.34f * intensity;
                outR += cheerR * 0.34f * intensity;
                return;
            }
            case AUD_GATE_PASS: {
                // Hill Bomb checkpoint chime (E5 -> B5 -> E6 sparkling bell + aerodynamic boost whoosh)
                static constexpr float notes[3] = {659.25f, 987.77f, 1318.51f};
                static constexpr float onset[3] = {0.00f,   0.045f,  0.095f};
                float* ph[3] = {&phase1, &phase2, &phase3};
                float sumL = 0.0f, sumR = 0.0f;
                for (int i = 0; i < 3; ++i) {
                    if (t < onset[i]) continue;
                    float nt = t - onset[i];
                    float env = smoothstep(0.0f, 0.004f, nt) * std::exp(-nt * 9.5f);
                    *ph[i] += notes[i] * invSr;
                    float tone = std::sin((*ph[i]) * TAU) * 0.70f
                               + std::sin((*ph[i]) * TAU * 2.0f) * 0.24f * env;
                    float p = (i - 1) * 0.32f;
                    sumL += tone * env * (0.55f - p * 0.4f);
                    sumR += tone * env * (0.55f + p * 0.4f);
                }
                float wNorm = clampf(t / 0.24f, 0.0f, 1.0f);
                float wEnv = std::sin(wNorm * PI) * (t < 0.24f ? 1.0f : 0.0f);
                if (((int)(t * sr) & 31) == 0) {
                    f1.setCoeffs(700.0f + 1900.0f * wNorm, 2.2f, sr);
                }
                float whoosh = f1.tickBP(w) * wEnv * 0.22f;
                outL += (sumL * 0.26f + whoosh) * intensity;
                outR += (sumR * 0.26f + whoosh) * intensity;
                return;
            }
            case AUD_PROP_DROP: {
                // Solid Object Dropper concrete/wood placement thud + crisp metallic lock click
                float subEnv = std::exp(-t * 22.0f);
                float slamEnv = std::exp(-t * 68.0f);
                float clickEnv = (t > 0.025f) ? std::exp(-(t - 0.025f) * 140.0f) : 0.0f;
                float fSub = 98.0f - 58.0f * clampf(t / 0.09f, 0.0f, 1.0f);
                phase1 += fSub * invSr;
                phase2 += 245.0f * invSr;
                phase3 += 1620.0f * invSr;
                float thud = std::sin(phase1 * TAU) * subEnv * 0.80f
                           + std::sin(phase2 * TAU) * slamEnv * 0.34f
                           + f1.tickLP(w) * slamEnv * 0.62f
                           + (f2.tickBP(w) * 0.45f + std::sin(phase3 * TAU) * 0.28f) * clickEnv;
                mono = thud * 0.56f * intensity;
                break;
            }
            case AUD_MILESTONE: {
                // Grand Rep Milestone Fanfare (C4 -> G4 -> C5 -> E5 -> G5 shimmering triad)
                static constexpr float notes[5] = {261.63f, 392.00f, 523.25f, 659.25f, 783.99f};
                static constexpr float onset[5] = {0.00f,   0.065f,  0.130f,  0.195f,  0.260f};
                float* ph[5] = {&phase1, &phase2, &phase3, &phase4, &phase5};
                float sumL = 0.0f, sumR = 0.0f;
                for (int i = 0; i < 5; ++i) {
                    if (t < onset[i]) continue;
                    float nt = t - onset[i];
                    float env = smoothstep(0.0f, 0.014f, nt) * std::exp(-nt * 3.4f);
                    *ph[i] += notes[i] * invSr;
                    float fm = std::sin((*ph[i]) * TAU * 2.0f) * 0.32f * env;
                    float tone = std::sin((*ph[i]) * TAU + fm) * 0.64f
                               + std::sin((*ph[i]) * TAU * 2.0f) * 0.22f * env
                               + std::sin((*ph[i]) * TAU * 3.0f) * 0.08f * env * env;
                    float p = ((float)i - 2.0f) * 0.24f;
                    sumL += tone * env * (0.54f - p * 0.42f);
                    sumR += tone * env * (0.54f + p * 0.42f);
                }
                outL += sumL * 0.25f * intensity;
                outR += sumR * 0.25f * intensity;
                return;
            }
            case AUD_WALLRIDE: {
                // Gritty angled wood/concrete 4-wheel wall slap + high-friction sidewall urethane scuff
                float slapEnv  = std::exp(-t * 78.0f);
                float scuffEnv = smoothstep(0.0f, 0.020f, t) * std::exp(-t * 11.5f);
                float woodHz   = (surf == SURF_WOOD) ? 185.0f : 310.0f;
                phase1 += woodHz * invSr;
                if (((int)(t * sr) & 31) == 0) {
                    float sweep = 1350.0f + 950.0f * clampf(t / duration, 0.0f, 1.0f);
                    f2.setCoeffs(sweep, 3.6f, sr);
                }
                float sig = (std::sin(phase1 * TAU) * 0.54f + f1.tickBP(w) * 0.72f) * slapEnv
                          + f2.tickBP(w) * scuffEnv * 0.58f;
                mono = sig * 0.48f * intensity;
                break;
            }
            default:
                break;
        }

        float gL = 0.707f * (1.0f - pan * 0.45f);
        float gR = 0.707f * (1.0f + pan * 0.45f);
        outL += mono * gL;
        outR += mono * gR;
    }
};

// ---- Lightweight Tactile UI Sound Voice ----
struct UiVoice {
    bool active = false;
    int kind = 0; // 0=tick, 1=confirm, 2=back
    float time = 0.0f;
    float duration = 0.04f;
    float phase1 = 0.0f;
    float phase2 = 0.0f;
    uint32_t rng = 0x71C4B321u;

    inline float white() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return static_cast<float>(static_cast<int32_t>(rng)) * (1.0f / 2147483648.0f);
    }

    void start(int k, uint32_t seedVal) {
        active = true;
        kind = k;
        time = 0.0f;
        phase1 = 0.0f;
        phase2 = 0.0f;
        rng = seedVal ? seedVal : 0x71C4B321u;
        if (k == AudioEngine::UI_SOUND_CONFIRM) {
            duration = 0.095f;
        } else if (k == AudioEngine::UI_SOUND_BACK) {
            duration = 0.068f;
        } else {
            duration = 0.028f;
        }
    }

    inline void render(float sr, float& outL, float& outR) {
        if (!active) return;
        float invSr = 1.0f / sr;
        float t = time;
        time += invSr;
        if (t >= duration) {
            active = false;
            return;
        }

        float s = 0.0f;
        if (kind == AudioEngine::UI_SOUND_CONFIRM) {
            float env1 = smoothstep(0.0f, 0.0025f, t) * std::exp(-t * 36.0f);
            float env2 = (t > 0.026f)
                         ? smoothstep(0.0f, 0.0025f, t - 0.026f) * std::exp(-(t - 0.026f) * 30.0f)
                         : 0.0f;
            phase1 += 740.0f * invSr;
            phase2 += 1110.0f * invSr;
            s = (std::sin(phase1 * TAU) * 0.55f + std::sin(phase1 * TAU * 2.0f) * 0.14f) * env1
              + (std::sin(phase2 * TAU) * 0.62f + std::sin(phase2 * TAU * 2.0f) * 0.12f) * env2;
            s *= 0.18f;
        } else if (kind == AudioEngine::UI_SOUND_BACK) {
            float env = smoothstep(0.0f, 0.002f, t) * std::exp(-t * 48.0f);
            float f = lerpf(640.0f, 410.0f, clampf(t / duration, 0.0f, 1.0f));
            phase1 += f * invSr;
            phase2 += (f * 1.5f) * invSr;
            s = (std::sin(phase1 * TAU) * 0.72f + std::sin(phase2 * TAU) * 0.16f) * env * 0.17f;
        } else {
            float env = smoothstep(0.0f, 0.0012f, t) * std::exp(-t * 145.0f);
            float clickEnv = std::exp(-t * 260.0f);
            phase1 += 1260.0f * invSr;
            phase2 += 2680.0f * invSr;
            s = (std::sin(phase1 * TAU) * 0.55f
               + std::sin(phase2 * TAU) * 0.30f * clickEnv
               + white() * 0.12f * clickEnv) * env * 0.15f;
        }
        outL += s;
        outR += s;
    }
};

} // namespace

struct AudioEngine::Impl {
    SDL_AudioDeviceID dev = 0;
    float sampleRate = 44100.0f;
    int channels = 2;
    bool initialized = false;
    bool offline = false;       // rendered by hand into a file, no device
    bool userMuted = false;

    // Shared state synced from main thread under SDL_LockAudioDevice
    AudioFrameState target{};
    AudioFrameState prevState{};
    bool hasPrevState = false;
    float airAccumTime = 0.0f;

    // Smoothed continuous synthesis parameters
    float sRollGain = 0.0f;
    float sGrindGain = 0.0f;
    float sSlideGain = 0.0f;
    float sWindGain = 0.0f;
    float sSpeed = 0.0f;
    float sAirSpeed = 0.0f;
    float sReverb = 0.0f;

    // Moving-car Doppler engine hum state
    float carDistVel = 0.0f;
    float sCarDistVel = 0.0f;
    float sCarGain = 0.0f;
    float sCarSpeed = 0.0f;
    float carEngPhase = 0.0f;
    SVF   carEngLp;
    SVF   carTireBp;

    // Bass drop when slow motion starts
    float slowMoDropEnv = 0.0f;
    float slowMoDropTime = 0.0f;
    float slowMoDropPhase = 0.0f;
    float slowMoDropCooldown = 0.0f;
    float crowdCheerCooldown = 0.0f;

    // Live smoothed mixer bus volumes (zero zipper noise when dragging sliders!)
    float sMasterGain = 0.85f;
    float sSfxVol     = 0.90f;
    float sRollVol    = 0.85f;
    float sAmbVol     = 0.60f;
    float sMusicVol   = 0.55f;

    // Sidewalk slab expansion-joint & footstep distance accumulators
    float rollDist = 0.0f;
    float pendingRearClackDist = -1.0f;
    float walkDist = 0.0f;
    float lfoPhase = 0.0f;
    // Slow random movement of the contact (never a regular tremolo) and single stones under a wheel
    float chatter = 0.0f, chatterSlow = 0.0f;
    float stoneEnv = 0.0f;
    uint32_t stoneRng = 0x2C9277B5u;
    inline float stoneRand() {
        stoneRng ^= stoneRng << 13;
        stoneRng ^= stoneRng >> 17;
        stoneRng ^= stoneRng << 5;
        return (float)(stoneRng >> 8) * (1.0f / 16777216.0f);
    }
    float ambTime = 0.0f;

    // Stereo noise generators
    PinkNoise pinkL;
    PinkNoise pinkR;

    // Continuous DSP filter banks
    SVF rollLpL, rollLpR;
    SVF rollBpL, rollBpR;
    SVF rollWoodL, rollWoodR;
    SVF rollGrain;

    SVF grindF1L, grindF1R;
    SVF grindF2L, grindF2R;
    SVF grindF3;

    SVF slideF1L, slideF1R;
    SVF slideF2;

    SVF windF1L, windF1R;

    // Varnhaven coastal ocean surf & city breeze ambient filter bank
    SVF ambSurfL, ambSurfR;
    SVF ambBreezeL, ambBreezeR;
    SVF ambCityLp;

    ClackResonator clackFront;
    ClackResonator clackRear;

    // Real-time stereo Schroeder concrete tunnel reverb bus
    SchroederReverb reverb;

    // 3-station procedural soundtrack synthesizer
    SkateRadioSynth radio;

    // Master DC blocker
    float dcPrevInL = 0.0f, dcPrevOutL = 0.0f;
    float dcPrevInR = 0.0f, dcPrevOutR = 0.0f;

    // Polyphonic one-shot SFX pool (32 voices, zero heap allocations)
    static constexpr int MAX_VOICES = 32;
    OneShotVoice voices[MAX_VOICES];
    int nextVoice = 0;

    // Dedicated crisp UI feedback voice pool (6 voices)
    static constexpr int MAX_UI_VOICES = 6;
    UiVoice uiVoices[MAX_UI_VOICES];
    int nextUiVoice = 0;

    uint32_t eventSeed = 0x13579BDFu;
    int ctrlCountdown = 0;

    void spawnUiVoice(int kind) {
        int slot = -1;
        for (int i = 0; i < MAX_UI_VOICES; ++i) {
            int idx = (nextUiVoice + i) % MAX_UI_VOICES;
            if (!uiVoices[idx].active) {
                slot = idx;
                break;
            }
        }
        if (slot < 0) slot = nextUiVoice;
        nextUiVoice = (slot + 1) % MAX_UI_VOICES;
        eventSeed = hashu(eventSeed + 31u);
        uiVoices[slot].start(kind, eventSeed);
    }

    void spawnVoice(const AudioEvent& ev) {
        int slot = -1;
        for (int i = 0; i < MAX_VOICES; ++i) {
            int idx = (nextVoice + i) % MAX_VOICES;
            if (!voices[idx].active) {
                slot = idx;
                break;
            }
        }
        if (slot < 0) slot = nextVoice;
        nextVoice = (slot + 1) % MAX_VOICES;
        eventSeed = hashu(eventSeed + 17u);
        voices[slot].start(ev, eventSeed, sampleRate);
    }

    void updateControlCoeffs() {
        float sr = sampleRate;
        float spNorm = clampf(sSpeed / 18.0f, 0.0f, 1.5f);
        float airNorm = clampf(std::max(sAirSpeed, sSpeed) / 26.0f, 0.0f, 1.5f);

        // 1. Urethane rolling filters tuned per SurfaceType
        float rollLpHz = 280.0f + spNorm * 440.0f;
        float rollBpHz = 180.0f + spNorm * 360.0f;
        float rollBpQ  = 1.1f;
        float woodHz   = 155.0f + spNorm * 65.0f;
        float woodQ    = 4.2f;
        float grainHz  = 1450.0f + spNorm * 1350.0f;

        switch (target.surface) {
            case SURF_CONCRETE:
                rollLpHz = 300.0f + spNorm * 460.0f;
                rollBpHz = 210.0f + spNorm * 380.0f;
                rollBpQ  = 1.15f;
                break;
            case SURF_ASPHALT:
                rollLpHz = 420.0f + spNorm * 580.0f;
                rollBpHz = 240.0f + spNorm * 440.0f;
                rollBpQ  = 0.85f;
                grainHz  = 950.0f + spNorm * 900.0f;
                break;
            case SURF_WOOD:
                rollLpHz = 260.0f + spNorm * 320.0f;
                rollBpHz = 160.0f + spNorm * 220.0f;
                rollBpQ  = 1.6f;
                woodHz   = 148.0f + spNorm * 42.0f;
                woodQ    = 5.2f;
                break;
            case SURF_METAL:
                rollLpHz = 620.0f + spNorm * 650.0f;
                rollBpHz = 480.0f + spNorm * 520.0f;
                rollBpQ  = 4.0f;
                grainHz  = 1900.0f + spNorm * 1400.0f;
                break;
            case SURF_WATER:
            case SURF_GRASS:
                rollLpHz = 190.0f + spNorm * 140.0f;
                rollBpHz = 140.0f + spNorm * 110.0f;
                rollBpQ  = 0.75f;
                break;
        }
        rollLpL.setCoeffs(rollLpHz, 0.85f, sr);
        rollLpR.setCoeffs(rollLpHz * 1.04f, 0.85f, sr);
        rollBpL.setCoeffs(rollBpHz, rollBpQ, sr);
        rollBpR.setCoeffs(rollBpHz * 0.96f, rollBpQ, sr);
        rollWoodL.setCoeffs(woodHz, woodQ, sr);
        rollWoodR.setCoeffs(woodHz * 1.95f, woodQ * 0.85f, sr);
        rollGrain.setCoeffs(grainHz, 1.5f, sr);

        // 2. Grind filters tuned per EdgeType
        float gPitch = 1.0f + 0.14f * clampf(sSpeed / 14.0f, 0.0f, 1.2f)
                     + 0.25f * clampf(chatterSlow, -0.2f, 0.2f);
        if (target.grindEdge == EDGE_RAIL) {
            grindF1L.setCoeffs(1390.0f * gPitch, 5.0f, sr);
            grindF1R.setCoeffs(1450.0f * gPitch, 5.0f, sr);
            grindF2L.setCoeffs(2390.0f * gPitch, 6.0f, sr);
            grindF2R.setCoeffs(2510.0f * gPitch, 6.0f, sr);
            grindF3.setCoeffs(4300.0f * gPitch, 1.4f, sr);
        } else if (target.grindEdge == EDGE_COPING) {
            grindF1L.setCoeffs(820.0f * gPitch, 3.2f, sr);
            grindF1R.setCoeffs(890.0f * gPitch, 3.2f, sr);
            grindF2L.setCoeffs(2150.0f * gPitch, 4.0f, sr);
            grindF2R.setCoeffs(2280.0f * gPitch, 4.0f, sr);
            grindF3.setCoeffs(3300.0f * gPitch, 2.5f, sr);
        } else {
            grindF1L.setCoeffs(540.0f * gPitch, 2.1f, sr);
            grindF1R.setCoeffs(610.0f * gPitch, 2.1f, sr);
            grindF2L.setCoeffs(1620.0f * gPitch, 2.9f, sr);
            grindF2R.setCoeffs(1740.0f * gPitch, 2.9f, sr);
            grindF3.setCoeffs(2900.0f * gPitch, 2.0f, sr);
        }

        // 3. Powerslide screech sweeping resonant formants
        float slideSweep = 1320.0f + 560.0f * clampf(sSpeed / 16.0f, 0.0f, 1.1f)
                         + 900.0f * clampf(chatterSlow, -0.3f, 0.3f);
        slideF1L.setCoeffs(slideSweep, 12.5f, sr);
        slideF1R.setCoeffs(slideSweep * 1.035f, 12.5f, sr);
        slideF2.setCoeffs(slideSweep * 1.78f, 9.5f, sr);

        // 4. High-speed wind whoosh
        float windHz = 240.0f + airNorm * 820.0f + 75.0f * std::sin(lfoPhase * TAU * 0.45f);
        windF1L.setCoeffs(windHz, 1.35f, sr);
        windF1R.setCoeffs(windHz * 1.08f, 1.35f, sr);

        // 5. Varnhaven coastal ocean surf & airy breeze ambient filter bank
        float surfLHz = 250.0f + 165.0f * (0.5f + 0.5f * std::sin(ambTime * TAU * 0.115f));
        float surfRHz = 260.0f + 170.0f * (0.5f + 0.5f * std::sin(ambTime * TAU * 0.088f + 1.3f));
        ambSurfL.setCoeffs(surfLHz, 0.78f, sr);
        ambSurfR.setCoeffs(surfRHz, 0.78f, sr);

        float breezeHz = 820.0f + 220.0f * std::sin(ambTime * TAU * 0.165f + 0.7f);
        ambBreezeL.setCoeffs(breezeHz, 1.15f, sr);
        ambBreezeR.setCoeffs(breezeHz * 1.12f, 1.15f, sr);
        ambCityLp.setCoeffs(118.0f, 0.70f, sr);

        // 6. Moving car Doppler engine & tire filters
        float doppler = clampf(343.0f / (343.0f + sCarDistVel * 1.45f), 0.76f, 1.30f);
        carEngLp.setCoeffs(235.0f * doppler, 0.90f, sr);
        carTireBp.setCoeffs((560.0f + clampf(sCarSpeed, 0.0f, 30.0f) * 14.0f) * doppler, 1.2f, sr);
    }

    void renderBlock(float* out, int frames) {
        const float sr = sampleRate;
        const float invSr = 1.0f / sr;
        const float smoothFast = 1.0f - std::exp(-invSr * 45.0f);
        const float smoothMed  = 1.0f - std::exp(-invSr * 24.0f);
        const float smoothMute = 1.0f - std::exp(-invSr * 65.0f);
        const float smoothSlow = 1.0f - std::exp(-invSr * 8.0f);

        bool mutedNow = userMuted || target.muted;
        float tgtMaster = mutedNow ? 0.0f : clampf(target.masterVolume, 0.0f, 1.0f);
        float tgtSfx    = clampf(target.sfxVolume, 0.0f, 1.0f);
        float tgtRollV  = clampf(target.rollVolume, 0.0f, 1.0f);
        float tgtAmbV   = clampf(target.ambientVolume, 0.0f, 1.0f);
        float tgtMusicV = clampf(target.musicVolume, 0.0f, 1.0f);
        float tgtReverb = clampf(target.reverbAmount, 0.0f, 1.0f);

        bool rollingNow = target.onGround && !target.grinding && !target.bailed && !target.walking && target.speed > 0.15f;
        float tgtRoll  = rollingNow ? clampf((target.speed - 0.15f) / 11.0f, 0.0f, 1.15f) : 0.0f;
        float tgtGrind = (target.grinding && !target.bailed)
                         ? clampf(0.22f + target.speed / 12.0f, 0.22f, 1.25f) : 0.0f;
        float tgtSlide = (target.powersliding && target.onGround && !target.bailed && target.speed > 1.2f)
                         ? clampf((target.speed - 1.2f) / 10.0f, 0.15f, 1.15f) : 0.0f;
        float effWindSpd = std::max(target.airSpeed, target.speed * (target.airborne ? 1.15f : 0.72f));
        float tgtWind  = (effWindSpd > 6.0f)
                         ? clampf((effWindSpd - 6.0f) / 22.0f, 0.0f, 1.25f) : 0.0f;
        if (target.airborne) tgtWind *= 1.30f;

        // Nearby moving car distance attenuation (audible within 38m)
        float tgtCarGain = 0.0f;
        if (target.nearbyCarDist < 38.0f && target.nearbyCarDist >= 0.0f) {
            float g = clampf(1.0f - (target.nearbyCarDist - 3.0f) / 35.0f, 0.0f, 1.0f);
            tgtCarGain = g * g;
        }
        float tgtCarSpd = clampf(target.nearbyCarSpeed, 0.0f, 35.0f);

        const bool dramaticState = target.slowMoActive || target.bailed;

        for (int i = 0; i < frames; ++i) {
            if (--ctrlCountdown <= 0) {
                ctrlCountdown = 32;
                updateControlCoeffs();
            }

            sRollGain   += (tgtRoll    - sRollGain)   * smoothMed;
            sGrindGain  += (tgtGrind   - sGrindGain)  * smoothFast;
            sSlideGain  += (tgtSlide   - sSlideGain)  * smoothFast;
            sWindGain   += (tgtWind    - sWindGain)   * smoothMed;
            sSpeed      += (target.speed    - sSpeed)    * smoothMed;
            sAirSpeed   += (target.airSpeed - sAirSpeed) * smoothMed;
            sReverb     += (tgtReverb  - sReverb)     * smoothMed;
            sCarGain    += (tgtCarGain - sCarGain)    * smoothMed;
            sCarSpeed   += (tgtCarSpd  - sCarSpeed)   * smoothMed;
            sCarDistVel += (carDistVel - sCarDistVel) * smoothSlow;

            sMasterGain += (tgtMaster  - sMasterGain) * smoothMute;
            sSfxVol     += (tgtSfx     - sSfxVol)     * smoothFast;
            sRollVol    += (tgtRollV   - sRollVol)    * smoothFast;
            sAmbVol     += (tgtAmbV    - sAmbVol)     * smoothMed;
            sMusicVol   += (tgtMusicV  - sMusicVol)   * smoothMed;

            if (slowMoDropCooldown > 0.0f) slowMoDropCooldown = std::max(0.0f, slowMoDropCooldown - invSr);
            if (crowdCheerCooldown > 0.0f) crowdCheerCooldown = std::max(0.0f, crowdCheerCooldown - invSr);

            lfoPhase += invSr;
            if (lfoPhase >= 100.0f) lfoPhase -= 100.0f;
            ambTime += invSr;
            if (ambTime >= 1000.0f) ambTime -= 1000.0f;

            float pL = pinkL.pink();
            float pR = pinkR.pink();
            float wL = pinkL.white();
            float wR = pinkR.white();

            float rollBusL  = 0.0f, rollBusR  = 0.0f;
            float sfxBusL   = 0.0f, sfxBusR   = 0.0f;
            float ambBusL   = 0.0f, ambBusR   = 0.0f;
            float carBusL   = 0.0f, carBusR   = 0.0f;
            float musicBusL = 0.0f, musicBusR = 0.0f;
            float uiBusL    = 0.0f, uiBusR    = 0.0f;

            // Band-limited random contact force, roughly -1..1
            chatter     += (wL - chatter) * (1.0f - std::exp(-invSr * 260.0f));
            chatterSlow += (wR - chatterSlow) * (1.0f - std::exp(-invSr * 55.0f));
            const float rub = clampf(1.0f + chatter * 10.0f + chatterSlow * 14.0f, 0.15f, 2.2f);

            // ---- 1. Continuous Urethane Rolling Rumble + Sidewalk Slab Clack-Clack (Roll Bus) ----
            if (sRollGain > 0.001f) {
                float stepDist = std::max(0.0f, sSpeed) * invSr;
                rollDist += stepDist;

                if (target.surface == SURF_CONCRETE || target.surface == SURF_WOOD) {
                    float slabSpacing = (target.surface == SURF_CONCRETE) ? 2.25f : 2.55f;
                    if (rollDist >= slabSpacing) {
                        rollDist -= slabSpacing;
                        float str = clampf(0.28f + sSpeed / 16.0f, 0.25f, 1.15f);
                        if (target.surface == SURF_CONCRETE) {
                            clackFront.trigger(str * (0.17f + 0.13f * stoneRand()), 225.0f + 30.0f * stoneRand(), 960.0f + 140.0f * stoneRand(), 18.0f, sr);
                        } else {
                            clackFront.trigger(str * 0.16f, 165.0f, 620.0f, 22.0f, sr);
                        }
                        pendingRearClackDist = 0.38f;
                    }
                    if (pendingRearClackDist >= 0.0f) {
                        pendingRearClackDist -= stepDist;
                        if (pendingRearClackDist <= 0.0f) {
                            pendingRearClackDist = -1.0f;
                            float str = clampf(0.28f + sSpeed / 16.0f, 0.25f, 1.15f);
                            if (target.surface == SURF_CONCRETE) {
                                clackRear.trigger(str * (0.15f + 0.13f * stoneRand()), 208.0f + 28.0f * stoneRand(), 890.0f + 130.0f * stoneRand(), 19.0f, sr);
                            } else {
                                clackRear.trigger(str * 0.15f, 152.0f, 580.0f, 23.0f, sr);
                            }
                        }
                    }
                } else {
                    rollDist = 0.0f;
                    pendingRearClackDist = -1.0f;
                }

                // Stones and joints: single knocks whose rate follows the distance covered
                const bool rough = target.surface == SURF_ASPHALT;
                const float perMetre = rough ? 46.0f : (target.surface == SURF_CONCRETE ? 7.0f : 3.0f);
                if (stoneRand() < stepDist * perMetre) {
                    const float r = stoneRand();
                    stoneEnv = std::min(1.6f, stoneEnv + (rough ? 0.30f + 0.70f * r * r : 0.16f + 0.40f * r * r));
                }
                stoneEnv *= std::exp(-invSr * (rough ? 420.0f : 600.0f));

                float rL = rollLpL.tickLP(pL) * 0.62f + rollBpL.tickBP(pL) * 0.40f;
                float rR = rollLpR.tickLP(pR) * 0.62f + rollBpR.tickBP(pR) * 0.40f;
                const float fast = clampf(sSpeed / 9.0f, 0.0f, 1.4f);
                const float mix = rollGrain.tickBP((wL + wR) * 0.5f);
                float hiss = 0.0f; // urethane tread on the surface texture

                switch (target.surface) {
                case SURF_ASPHALT:
                    rL *= 1.15f; rR *= 1.15f;
                    hiss = mix * (0.30f + 0.42f * fast + 1.30f * stoneEnv);
                    break;
                case SURF_WOOD: {
                    const float h1 = rollWoodL.tickBP(pL) * 0.62f, h2 = rollWoodR.tickBP(pR) * 0.30f;
                    rL += h1 + h2 * 0.5f;
                    rR += h1 * 0.5f + h2;
                    hiss = mix * (0.06f + 0.07f * fast + 0.35f * stoneEnv);
                    break;
                }
                case SURF_METAL:
                    hiss = mix * (0.20f + 0.22f * fast + 0.6f * stoneEnv);
                    break;
                case SURF_GRASS:
                    rL *= 0.50f; rR *= 0.50f;
                    hiss = mix * 0.05f;
                    break;
                default:
                    hiss = mix * (0.12f + 0.20f * fast + 0.85f * stoneEnv);
                    break;
                }

                float clack = clackFront.tick(sr, wL) + clackRear.tick(sr, wR);
                const float rollAmp = sRollGain * 0.40f;
                const float sway = 0.80f + 0.20f * rub;
                rollBusL += (rL * sway + hiss) * rollAmp + clack * 0.92f;
                rollBusR += (rR * sway + hiss) * rollAmp + clack * 0.96f;
            } else {
                float clack = clackFront.tick(sr, wL) + clackRear.tick(sr, wR);
                rollBusL += clack;
                rollBusR += clack;
            }

            // ---- 2. Continuous Grind Scrape (SFX Bus) ----
            if (sGrindGain > 0.001f) {
                float gL = 0.0f, gR = 0.0f;
                const float hiN = grindF3.tickBP((wL + wR) * 0.5f);
                if (target.grindEdge == EDGE_RAIL) { // steel on steel: rings and hisses
                    const float excL = (wL * 0.75f + pL * 0.35f) * rub, excR = (wR * 0.75f + pR * 0.35f) * rub;
                    gL = grindF1L.tickBP(excL) * 0.42f + grindF2L.tickBP(excL) * 0.36f + pL * 0.10f;
                    gR = grindF1R.tickBP(excR) * 0.42f + grindF2R.tickBP(excR) * 0.36f + pR * 0.10f;
                    gL += hiN * 0.42f * rub;
                    gR += hiN * 0.42f * rub;
                } else {                             // aluminium eats into concrete or pool block
                    const float low = target.grindEdge == EDGE_COPING ? 0.95f : 0.80f;
                    const float excL = (wL * 0.62f + pL * 0.65f) * rub, excR = (wR * 0.62f + pR * 0.65f) * rub;
                    gL = grindF1L.tickBP(excL) * low + grindF2L.tickBP(excL) * 0.62f + hiN * 0.55f * rub;
                    gR = grindF1R.tickBP(excR) * low + grindF2R.tickBP(excR) * 0.62f + hiN * 0.55f * rub;
                }
                float ga = sGrindGain * 0.26f;
                sfxBusL += gL * ga;
                sfxBusR += gR * ga;
            }

            // ---- 3. Continuous Powerslide Urethane Screech (Roll Bus) ----
            if (sSlideGain > 0.001f) {
                float flutter = 0.55f + 0.45f * rub;
                float scrL = slideF1L.tickBP(wL * 0.75f + pL * 0.45f);
                float scrR = slideF1R.tickBP(wR * 0.75f + pR * 0.45f);
                float over = slideF2.tickBP((wL + wR) * 0.5f) * 0.38f;
                float scrub = (pL + pR) * 0.10f;
                float sa = sSlideGain * 0.24f * flutter;
                rollBusL += (scrL * 0.70f + over + scrub) * sa;
                rollBusR += (scrR * 0.70f + over + scrub) * sa;
            }

            // ---- 4. High-Speed Wind Whoosh (Roll Bus) ----
            if (sWindGain > 0.001f) {
                float wl = windF1L.tickBP(pL);
                float wr = windF1R.tickBP(pR);
                float wa = sWindGain * 0.26f;
                rollBusL += wl * wa;
                rollBusR += wr * wa;
            }

            // ---- 5. Varnhaven Coastal Ocean Surf & Warm City Breeze (Ambient Bus) ----
            if (sAmbVol > 0.0005f) {
                float swellL = 0.45f + 0.55f * (0.5f + 0.5f * std::sin(ambTime * TAU * 0.115f));
                float swellR = 0.45f + 0.55f * (0.5f + 0.5f * std::sin(ambTime * TAU * 0.088f + 1.3f));
                swellL *= swellL;
                swellR *= swellR;

                float surfL = ambSurfL.tickLP(pL) * (0.048f + 0.045f * swellL);
                float surfR = ambSurfR.tickLP(pR) * (0.048f + 0.045f * swellR);
                float brzL  = ambBreezeL.tickBP(pL) * 0.018f;
                float brzR  = ambBreezeR.tickBP(pR) * 0.018f;
                float city  = ambCityLp.tickLP((pL + pR) * 0.5f) * 0.032f;

                ambBusL = surfL + brzL + city;
                ambBusR = surfR + brzR + city;
            }

            // ---- 5B. Moving-Car Doppler Engine Hum & Tire Pass-By ----
            if (sCarGain > 0.0015f) {
                float doppler = clampf(343.0f / (343.0f + sCarDistVel * 1.45f), 0.76f, 1.30f);
                float engHz = (48.0f + sCarSpeed * 2.35f) * doppler;
                carEngPhase += engHz * invSr;
                if (carEngPhase >= 1.0f) carEngPhase -= 1.0f;

                float engRaw = std::sin(carEngPhase * TAU) * 0.58f
                             + std::sin(carEngPhase * TAU * 2.0f) * 0.34f
                             + std::sin(carEngPhase * TAU * 3.0f) * 0.18f;
                float eng = carEngLp.tickLP(std::tanh(engRaw * 1.45f));
                float tire = carTireBp.tickBP((pL + pR) * 0.5f) * clampf(sCarSpeed / 16.0f, 0.15f, 1.15f) * 0.52f;
                float carSig = (eng * 0.19f + tire * 0.14f) * sCarGain;
                // Subtle stereo Doppler sweep feel
                float pan = clampf(-sCarDistVel * 0.022f, -0.35f, 0.35f);
                carBusL = carSig * (0.85f - pan * 0.5f);
                carBusR = carSig * (0.85f + pan * 0.5f);
            }

            // ---- 5C. Bass drop when slow motion starts ----
            if (slowMoDropEnv > 0.001f) {
                slowMoDropTime += invSr;
                float dropHz = 32.0f + 64.0f * std::exp(-slowMoDropTime * 6.5f);
                slowMoDropPhase += dropHz * invSr;
                if (slowMoDropPhase >= 1.0f) slowMoDropPhase -= 1.0f;
                float dropSig = std::tanh(std::sin(slowMoDropPhase * TAU) * 1.55f) * slowMoDropEnv * 0.36f;
                sfxBusL += dropSig;
                sfxBusR += dropSig;
                slowMoDropEnv *= std::exp(-invSr * 4.2f);
            }
            // ---- 6. Off-Board Walking Footsteps (SFX Bus) ----
            if (target.walking && !target.bailed && target.speed > 0.35f) {
                walkDist += target.speed * invSr;
                if (walkDist >= 0.68f) {
                    walkDist -= 0.68f;
                    AudioEvent stepEv{AUD_PUSH_FOOT, 0.36f, target.surface, EDGE_RAIL};
                    spawnVoice(stepEv);
                }
            } else {
                walkDist = 0.0f;
            }

            // ---- 7. Polyphonic One-Shot Procedural SFX Voices (SFX Bus) ----
            for (int v = 0; v < MAX_VOICES; ++v) {
                if (voices[v].active) {
                    voices[v].render(sr, sfxBusL, sfxBusR);
                }
            }

            // ---- 8. Crisp UI Menu Voices ----
            for (int u = 0; u < MAX_UI_VOICES; ++u) {
                if (uiVoices[u].active) {
                    uiVoices[u].render(sr, uiBusL, uiBusR);
                }
            }

            // ---- 9. 3-Station Procedural Radio Synth (Music Bus) ----
            if (sMusicVol > 0.0005f || radio.stationFade > 0.001f) {
                radio.tick(target.radioStation, dramaticState, target.slowMoActive, sr,
                           musicBusL, musicBusR);
            }

            // ---- 10. Real-Time Stereo Schroeder Concrete Tunnel Reverb Bus ----
            float dryWorldL = rollBusL * sRollVol + sfxBusL * sSfxVol + carBusL * sAmbVol;
            float dryWorldR = rollBusR * sRollVol + sfxBusR * sSfxVol + carBusR * sAmbVol;
            float wetL = 0.0f, wetR = 0.0f;
            reverb.process(dryWorldL, dryWorldR, sReverb, invSr, wetL, wetR);

            // ---- Bus Summing + Master DC Blocker + Soft-Clip Limiter + Master Volume ----
            float mixL = dryWorldL + wetL * 0.56f + ambBusL * sAmbVol
                       + musicBusL * sMusicVol + uiBusL * sSfxVol;
            float mixR = dryWorldR + wetR * 0.56f + ambBusR * sAmbVol
                       + musicBusR * sMusicVol + uiBusR * sSfxVol;

            float dcL = flushDenorm(mixL - dcPrevInL + 0.9965f * dcPrevOutL);
            dcPrevInL = mixL; dcPrevOutL = dcL;
            float dcR = flushDenorm(mixR - dcPrevInR + 0.9965f * dcPrevOutR);
            dcPrevInR = mixR; dcPrevOutR = dcR;

            float finalL = std::tanh(dcL * 1.85f) * 0.96f * sMasterGain;
            float finalR = std::tanh(dcR * 1.85f) * 0.96f * sMasterGain;

            if (channels >= 2) {
                out[i * channels + 0] = finalL;
                out[i * channels + 1] = finalR;
                for (int c = 2; c < channels; ++c) out[i * channels + c] = 0.0f;
            } else {
                out[i] = 0.5f * (finalL + finalR);
            }
        }
    }

    static void SDLCALL audioCallback(void* userdata, Uint8* stream, int len) {
        auto* self = static_cast<Impl*>(userdata);
        int totalFloats = len / (int)sizeof(float);
        float* out = reinterpret_cast<float*>(stream);
        if (!self || self->channels <= 0) {
            std::memset(stream, 0, (size_t)len);
            return;
        }
        int frames = totalFloats / self->channels;
        self->renderBlock(out, frames);
    }
};

AudioEngine::AudioEngine() = default;

AudioEngine::~AudioEngine() {
    destroy();
}

bool AudioEngine::init() {
    if (impl_ && impl_->initialized) return true;
    destroy();

    if (!(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO)) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            return false; // Headless / no audio hardware: fail gracefully
        }
    }

    Impl* im = new Impl();
    im->pinkL.seed(0x19A4C731u);
    im->pinkR.seed(0x8F23B61Du);

    SDL_AudioSpec want{};
    SDL_AudioSpec have{};
    want.freq = 44100;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = &Impl::audioCallback;
    want.userdata = im;

    im->dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (im->dev == 0) {
        delete im;
        return false; // Gracefully disable audio without crashing
    }

    im->sampleRate = (have.freq > 8000) ? (float)have.freq : 44100.0f;
    im->channels   = (have.channels >= 1) ? (int)have.channels : 2;
    im->reverb.init(im->sampleRate);
    im->radio.init(im->sampleRate);
    im->initialized = true;
    im->updateControlCoeffs();
    impl_ = im;

    SDL_PauseAudioDevice(impl_->dev, 0);
    return true;
}

bool AudioEngine::initOffline(int rate) {
    destroy();
    Impl* im = new Impl();
    im->pinkL.seed(0x19A4C731u);
    im->pinkR.seed(0x8F23B61Du);
    im->sampleRate = (float)rate;
    im->reverb.init(im->sampleRate);
    im->radio.init(im->sampleRate);
    im->initialized = true;
    im->offline = true;
    im->updateControlCoeffs();
    impl_ = im;
    return true;
}

void AudioEngine::renderOffline(float* stereo, int frames) {
    if (impl_ && impl_->offline) impl_->renderBlock(stereo, frames);
}

void AudioEngine::destroy() {
    if (!impl_) return;
    if (impl_->dev != 0) {
        if (impl_->dev) SDL_LockAudioDevice(impl_->dev);
        impl_->initialized = false;
        if (impl_->dev) SDL_UnlockAudioDevice(impl_->dev);
        SDL_CloseAudioDevice(impl_->dev);
        impl_->dev = 0;
    }
    delete impl_;
    impl_ = nullptr;
}

void AudioEngine::setMuted(bool muted) {
    if (!impl_ || !impl_->initialized || (impl_->dev == 0 && !impl_->offline)) return;
    if (impl_->dev) SDL_LockAudioDevice(impl_->dev);
    impl_->userMuted = muted;
    if (impl_->dev) SDL_UnlockAudioDevice(impl_->dev);
}

void AudioEngine::playUiSound(int kind) {
    if (!impl_ || !impl_->initialized || (impl_->dev == 0 && !impl_->offline)) return;
    if (impl_->dev) SDL_LockAudioDevice(impl_->dev);
    impl_->spawnUiVoice(kind);
    if (impl_->dev) SDL_UnlockAudioDevice(impl_->dev);
}

void AudioEngine::update(const AudioFrameState& state) {
    if (!impl_ || !impl_->initialized || (impl_->dev == 0 && !impl_->offline)) return;

    if (impl_->dev) SDL_LockAudioDevice(impl_->dev);

    // Track which explicit one-shot event types arrived this frame (avoids double triggers)
    bool hasExplicit[32] = {};
    int count = std::min(state.eventCount, (int)AudioFrameState::MAX_EVENTS);
    for (int i = 0; i < count; ++i) {
        const AudioEvent& ev = state.events[i];
        int tid = (int)ev.type;
        if (tid >= 0 && tid < 32) hasExplicit[tid] = true;
        impl_->spawnVoice(ev);
    }

    // Automatic state-transition triggers & Doppler velocity estimation
    if (impl_->hasPrevState) {
        const AudioFrameState& prev = impl_->prevState;

        if (state.airborne) {
            impl_->airAccumTime = std::min(5.0f, impl_->airAccumTime + (1.0f / 60.0f));
        }

        // Moving car radial closing/receding speed for Doppler shift
        if (state.nearbyCarDist < 42.0f && prev.nearbyCarDist < 42.0f) {
            float dd = state.nearbyCarDist - prev.nearbyCarDist;
            if (std::fabs(dd) < 6.0f) {
                impl_->carDistVel = clampf(dd * 60.0f, -24.0f, 24.0f);
            } else {
                impl_->carDistVel = 0.0f; // Switched nearest car
            }
        } else {
            impl_->carDistVel = 0.0f;
        }

        // Ground -> Air pop fallback
        if (prev.onGround && !prev.bailed && state.airborne && !state.bailed && !hasExplicit[AUD_POP]) {
            impl_->spawnVoice(AudioEvent{AUD_POP, 0.85f, prev.surface, EDGE_RAIL});
        }
        // Air -> Ground landing thud fallback
        if (prev.airborne && state.onGround && !state.bailed && !hasExplicit[AUD_LAND]) {
            float landInt = clampf(0.45f + impl_->airAccumTime * 0.70f, 0.45f, 1.45f);
            impl_->spawnVoice(AudioEvent{AUD_LAND, landInt, state.surface, EDGE_RAIL});
        }
        // Entering grind fallback
        if (!prev.grinding && state.grinding && !hasExplicit[AUD_GRIND_LOCK]) {
            impl_->spawnVoice(AudioEvent{AUD_GRIND_LOCK, 0.90f, state.surface, state.grindEdge});
        }
        // Entering powerslide fallback
        if (!prev.powersliding && state.powersliding && state.speed > 2.5f && !hasExplicit[AUD_POWERSLIDE_BURST]) {
            impl_->spawnVoice(AudioEvent{AUD_POWERSLIDE_BURST, 0.75f, state.surface, EDGE_RAIL});
        }
        // Entering bail fallback
        if (!prev.bailed && state.bailed) {
            if (!hasExplicit[AUD_BAIL_IMPACT]) {
                float imp = clampf(0.60f + prev.speed / 14.0f, 0.60f, 1.45f);
                impl_->spawnVoice(AudioEvent{AUD_BAIL_IMPACT, imp, state.surface, EDGE_RAIL});
            }
            if (!hasExplicit[AUD_BOARD_BOUNCE]) {
                impl_->spawnVoice(AudioEvent{AUD_BOARD_BOUNCE, 0.85f, state.surface, EDGE_RAIL});
            }
        }

        // Stadium / bleacher crowd cheer trigger
        if (!prev.crowdCheerTrigger && state.crowdCheerTrigger &&
            !hasExplicit[AUD_CROWD_CHEER] && impl_->crowdCheerCooldown <= 0.0f) {
            impl_->spawnVoice(AudioEvent{AUD_CROWD_CHEER, 1.0f, state.surface, EDGE_RAIL});
            impl_->crowdCheerCooldown = 1.8f;
        }

        // Dramatic Slam Clinic / Slow-Mo Sub-Bass Drop on rising edge
        bool enteringDramatic = !prev.slowMoActive && state.slowMoActive;
        if (enteringDramatic && impl_->slowMoDropCooldown <= 0.0f) {
            impl_->slowMoDropEnv = 1.0f;
            impl_->slowMoDropTime = 0.0f;
            impl_->slowMoDropPhase = 0.0f;
            impl_->slowMoDropCooldown = 0.45f;
        }

        if (!state.airborne) {
            impl_->airAccumTime = 0.0f;
        }
    }

    // Copy continuous telemetry (exclude events array from cached target)
    impl_->target = state;
    impl_->target.eventCount = 0;
    impl_->prevState = impl_->target;
    impl_->hasPrevState = true;

    if (impl_->dev) SDL_UnlockAudioDevice(impl_->dev);
}
