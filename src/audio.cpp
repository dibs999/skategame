// Pure C++17 procedural skateboarding DSP synthesizer using SDL_OpenAudioDevice (AUDIO_F32SYS).
// Synthesizes urethane wheel rolling rumble + sidewalk slab clack-clack pulses, surface-specific
// acoustics (concrete, asphalt, wood Skatelite, metal, grass), rail/ledge/coping grind scrape,
// powerslide urethane screech, high-speed wind rush, and 15 procedural one-shot SFX voices.
#include "audio.h"

#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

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
        ic1eq = 2.0f * v1 - ic1eq;
        ic2eq = 2.0f * v2 - ic2eq;
        lp = v2;
        bp = v1;
        hp = v0 - k * v1 - v2;
    }

    inline float tickLP(float v0) { float l, b, h; tick(v0, l, b, h); return l; }
    inline float tickBP(float v0) { float l, b, h; tick(v0, l, b, h); return b; }
    inline float tickHP(float v0) { float l, b, h; tick(v0, l, b, h); return h; }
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

// ---- Polyphonic One-Shot Procedural Voice ----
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
    float pan = 0.0f; // -1..+1
    uint32_t rng = 0xA5A51234u;
    SVF f1;
    SVF f2;

    inline float white() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return static_cast<float>(static_cast<int32_t>(rng)) * (1.0f / 2147483648.0f);
    }

    void start(const AudioEvent& ev, uint32_t seedVal, float sr) {
        active = true;
        type = ev.type;
        surf = ev.surf;
        edge = ev.edge;
        intensity = clampf(ev.intensity, 0.15f, 2.0f);
        time = 0.0f;
        phase1 = phase2 = phase3 = phase4 = 0.0f;
        rng = seedVal ? seedVal : 0x51F15EEDu;
        pan = white() * 0.22f; // Subtle natural stereo variation
        f1.reset();
        f2.reset();

        switch (type) {
            case AUD_POP:
                duration = 0.095f;
                f1.setCoeffs(2500.0f, 2.2f, sr);
                f2.setCoeffs(1150.0f, 3.0f, sr);
                break;
            case AUD_FLIP_WHOOSH:
                duration = 0.18f;
                f1.setCoeffs(650.0f, 3.5f, sr);
                break;
            case AUD_CATCH:
                duration = 0.075f;
                f1.setCoeffs(950.0f, 1.8f, sr);
                break;
            case AUD_LAND:
                duration = 0.19f;
                f1.setCoeffs(surf == SURF_WOOD ? 210.0f : (surf == SURF_GRASS ? 260.0f : 650.0f),
                             surf == SURF_WOOD ? 4.2f : 1.4f, sr);
                f2.setCoeffs(1400.0f, 1.5f, sr);
                break;
            case AUD_GRIND_LOCK:
                duration = (edge == EDGE_RAIL) ? 0.16f : 0.11f;
                f1.setCoeffs(edge == EDGE_RAIL ? 2100.0f : 820.0f,
                             edge == EDGE_RAIL ? 8.5f : 2.8f, sr);
                f2.setCoeffs(edge == EDGE_RAIL ? 3550.0f : 1650.0f,
                             edge == EDGE_RAIL ? 9.0f : 2.5f, sr);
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
            case AUD_BAIL_IMPACT:
                duration = 0.38f;
                f1.setCoeffs(360.0f, 1.1f, sr);
                f2.setCoeffs(1100.0f, 1.3f, sr);
                break;
            case AUD_BONE_CRACK:
                duration = 0.12f;
                f1.setCoeffs(1900.0f, 3.8f, sr);
                f2.setCoeffs(3650.0f, 4.5f, sr);
                break;
            case AUD_BOARD_BOUNCE:
                duration = 0.42f;
                f1.setCoeffs(640.0f, 4.5f, sr);
                f2.setCoeffs(2900.0f, 7.5f, sr);
                break;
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

        float sL = 0.0f, sR = 0.0f;
        float mono = 0.0f;
        float w = white();

        switch (type) {
            case AUD_POP: {
                // Crisp 7-ply maple tail snap on concrete + wood body knock
                float crackEnv = std::exp(-t * 145.0f);
                float bodyEnv  = std::exp(-t * 48.0f);
                float fWood = 590.0f - 260.0f * clampf(t / 0.045f, 0.0f, 1.0f);
                phase1 += fWood * invSr;
                phase2 += 1260.0f * invSr;
                float crack = f1.tickBP(w) * crackEnv * 1.45f;
                float knock = std::sin(phase1 * TAU) * bodyEnv * 0.52f
                            + std::sin(phase2 * TAU) * crackEnv * 0.30f;
                float snap  = f2.tickBP(w) * bodyEnv * 0.45f;
                mono = (crack + knock + snap) * 0.52f * intensity;
                break;
            }
            case AUD_FLIP_WHOOSH: {
                // Board spinning whoosh through the air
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
                // Tight sneaker slap onto grip tape
                float thumpEnv = std::exp(-t * 72.0f);
                float gritEnv  = std::exp(-t * 58.0f);
                phase1 += (210.0f - 90.0f * clampf(t / 0.04f, 0.0f, 1.0f)) * invSr;
                mono = (std::sin(phase1 * TAU) * thumpEnv * 0.58f
                      + f1.tickBP(w) * gritEnv * 0.45f) * 0.48f * intensity;
                break;
            }
            case AUD_LAND: {
                // Velocity-scaled 4-wheel landing impact + subtle 18ms second-truck settle
                float subEnv  = std::exp(-t * 28.0f);
                float deckEnv = std::exp(-t * 62.0f);
                float fSub = 108.0f - 66.0f * clampf(t / 0.085f, 0.0f, 1.0f);
                phase1 += fSub * invSr;
                phase2 += (surf == SURF_WOOD ? 175.0f : 360.0f) * invSr;

                float settle = 0.0f;
                if (t > 0.018f) {
                    float st = t - 0.018f;
                    settle = std::exp(-st * 85.0f) * f2.tickBP(w) * 0.32f;
                }
                float woodMul = (surf == SURF_WOOD) ? 1.35f : (surf == SURF_GRASS ? 0.55f : 1.0f);
                float body = std::sin(phase1 * TAU) * subEnv * 0.65f
                           + std::sin(phase2 * TAU) * deckEnv * 0.38f * woodMul
                           + f1.tickLP(w) * deckEnv * 0.55f
                           + settle;
                mono = body * 0.54f * std::min(1.5f, intensity);
                break;
            }
            case AUD_GRIND_LOCK: {
                float env = std::exp(-t * (edge == EDGE_RAIL ? 22.0f : 38.0f));
                float impact = std::exp(-t * 140.0f);
                float sig = f1.tickBP(w) * 0.70f + f2.tickBP(w) * 0.55f;
                if (edge == EDGE_RAIL) {
                    phase1 += 1920.0f * invSr;
                    phase2 += 3240.0f * invSr;
                    sig += (std::sin(phase1 * TAU) * 0.30f + std::sin(phase2 * TAU) * 0.22f) * env;
                } else {
                    phase1 += 420.0f * invSr;
                    sig += std::sin(phase1 * TAU) * impact * 0.45f;
                }
                mono = (sig * env + w * impact * 0.30f) * 0.46f * intensity;
                break;
            }
            case AUD_PUSH_FOOT: {
                // Vulcanized sneaker push scuff + soft heel tap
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
                // Distinct 180-degree urethane tire chirp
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
                // Heavy Hall of Meat body slam + gritty concrete slide tail
                float thudEnv = std::exp(-t * 14.0f);
                float skidEnv = std::exp(-t * 7.5f) * smoothstep(0.0f, 0.015f, t);
                phase1 += (115.0f - 85.0f * clampf(t / 0.14f, 0.0f, 1.0f)) * invSr;
                float slam = std::sin(phase1 * TAU) * thudEnv * 0.85f
                           + f1.tickLP(w) * thudEnv * 0.70f
                           + f2.tickBP(w) * skidEnv * 0.36f;
                mono = slam * 0.58f * std::min(1.5f, intensity);
                break;
            }
            case AUD_BONE_CRACK: {
                // Crisp dry double-snap bone fracture transient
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
                // Multi-bounce loose skateboard clatter (maple knocks + loose truck jingle)
                static constexpr float bTimes[4] = {0.0f, 0.095f, 0.175f, 0.245f};
                static constexpr float bAmps[4]  = {1.0f, 0.68f,  0.44f,  0.26f};
                float env = 0.0f;
                float ring = 0.0f;
                for (int i = 0; i < 4; ++i) {
                    if (t >= bTimes[i]) {
                        float bt = t - bTimes[i];
                        env += bAmps[i] * std::exp(-bt * 78.0f);
                        ring += bAmps[i] * std::exp(-bt * 42.0f);
                    }
                }
                phase1 += 490.0f * invSr;
                phase2 += 845.0f * invSr;
                float clack = (std::sin(phase1 * TAU) * 0.48f + std::sin(phase2 * TAU) * 0.32f
                             + f1.tickBP(w) * 0.55f) * env
                            + f2.tickBP(w) * ring * 0.28f;
                mono = clack * 0.44f * intensity;
                break;
            }
            case AUD_TRICK_CHIME: {
                // Crisp Skate 3 score chime (or shimmering golden gap arpeggio when intensity > 1.15)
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
                    sL = sumL * 0.24f;
                    sR = sumR * 0.24f;
                    outL += sL; outR += sR;
                    return;
                } else {
                    float env1 = smoothstep(0.0f, 0.004f, t) * std::exp(-t * 14.0f);
                    float env2 = (t > 0.035f) ? (smoothstep(0.0f, 0.004f, t - 0.035f) * std::exp(-(t - 0.035f) * 12.0f)) : 0.0f;
                    phase1 += 587.33f * invSr; // D5
                    phase2 += 880.00f * invSr; // A5
                    float t1 = (std::sin(phase1 * TAU) + 0.22f * std::sin(phase1 * TAU * 2.0f)) * env1;
                    float t2 = (std::sin(phase2 * TAU) + 0.18f * std::sin(phase2 * TAU * 2.0f)) * env2;
                    sL = (t1 * 0.60f + t2 * 0.45f) * 0.16f * intensity;
                    sR = (t1 * 0.45f + t2 * 0.60f) * 0.16f * intensity;
                    outL += sL; outR += sR;
                    return;
                }
            }
            case AUD_MULT_UP: {
                // Exciting Skate 3 multiplier-up ascending shimmer chord (G4 -> D5 -> G5)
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
            default:
                break;
        }

        float gL = 0.707f * (1.0f - pan * 0.45f);
        float gR = 0.707f * (1.0f + pan * 0.45f);
        outL += mono * gL;
        outR += mono * gR;
    }
};

// ---- Lightweight Tactile Skate 3 UI Sound Voice ----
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
            // Crisp two-tone broadcast confirm ping (F#5 -> C#6)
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
            // Soft downward woody dismiss tap
            float env = smoothstep(0.0f, 0.002f, t) * std::exp(-t * 48.0f);
            float f = lerpf(640.0f, 410.0f, clampf(t / duration, 0.0f, 1.0f));
            phase1 += f * invSr;
            phase2 += (f * 1.5f) * invSr;
            s = (std::sin(phase1 * TAU) * 0.72f + std::sin(phase2 * TAU) * 0.16f) * env * 0.17f;
        } else {
            // Ultra-crisp Skate 3 mechanical menu tick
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

    // Live smoothed mixer bus volumes (zero zipper noise when dragging sliders!)
    float sMasterGain = 0.85f;
    float sSfxVol     = 0.90f;
    float sRollVol    = 0.85f;
    float sAmbVol     = 0.60f;

    // Sidewalk slab expansion-joint & footstep distance accumulators
    float rollDist = 0.0f;
    float pendingRearClackDist = -1.0f;
    float walkDist = 0.0f;
    float lfoPhase = 0.0f;
    float grindModPhase = 0.0f;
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

    // Port Carverton coastal ocean surf & city breeze ambient filter bank
    SVF ambSurfL, ambSurfR;
    SVF ambBreezeL, ambBreezeR;
    SVF ambCityLp;

    ClackResonator clackFront;
    ClackResonator clackRear;

    // Master DC blocker
    float dcPrevInL = 0.0f, dcPrevOutL = 0.0f;
    float dcPrevInR = 0.0f, dcPrevOutR = 0.0f;

    // Polyphonic one-shot SFX pool (24 voices, zero heap allocations)
    static constexpr int MAX_VOICES = 24;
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
        // Prefer an inactive slot; otherwise steal oldest round-robin slot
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
                     + 0.03f * std::sin(lfoPhase * TAU * 1.7f);
        if (target.grindEdge == EDGE_RAIL) {
            grindF1L.setCoeffs(1520.0f * gPitch, 10.5f, sr);
            grindF1R.setCoeffs(1590.0f * gPitch, 10.5f, sr);
            grindF2L.setCoeffs(2740.0f * gPitch, 12.0f, sr);
            grindF2R.setCoeffs(2860.0f * gPitch, 12.0f, sr);
            grindF3.setCoeffs(4150.0f * gPitch, 7.5f, sr);
        } else if (target.grindEdge == EDGE_COPING) {
            grindF1L.setCoeffs(820.0f * gPitch, 3.2f, sr);
            grindF1R.setCoeffs(890.0f * gPitch, 3.2f, sr);
            grindF2L.setCoeffs(2150.0f * gPitch, 4.0f, sr);
            grindF2R.setCoeffs(2280.0f * gPitch, 4.0f, sr);
            grindF3.setCoeffs(3300.0f * gPitch, 2.5f, sr);
        } else {
            // EDGE_LEDGE / EDGE_HUBBA: gritty concrete crunch
            grindF1L.setCoeffs(540.0f * gPitch, 2.1f, sr);
            grindF1R.setCoeffs(610.0f * gPitch, 2.1f, sr);
            grindF2L.setCoeffs(1620.0f * gPitch, 2.9f, sr);
            grindF2R.setCoeffs(1740.0f * gPitch, 2.9f, sr);
            grindF3.setCoeffs(2900.0f * gPitch, 2.0f, sr);
        }

        // 3. Powerslide screech sweeping resonant formants
        float slideSweep = 1320.0f + 560.0f * clampf(sSpeed / 16.0f, 0.0f, 1.1f)
                         + 135.0f * std::sin(lfoPhase * TAU * 7.5f);
        slideF1L.setCoeffs(slideSweep, 12.5f, sr);
        slideF1R.setCoeffs(slideSweep * 1.035f, 12.5f, sr);
        slideF2.setCoeffs(slideSweep * 1.78f, 9.5f, sr);

        // 4. High-speed wind whoosh
        float windHz = 240.0f + airNorm * 820.0f + 75.0f * std::sin(lfoPhase * TAU * 0.45f);
        windF1L.setCoeffs(windHz, 1.35f, sr);
        windF1R.setCoeffs(windHz * 1.08f, 1.35f, sr);

        // 5. Port Carverton coastal ocean surf & airy breeze ambient filter bank
        float surfLHz = 250.0f + 165.0f * (0.5f + 0.5f * std::sin(ambTime * TAU * 0.115f));
        float surfRHz = 260.0f + 170.0f * (0.5f + 0.5f * std::sin(ambTime * TAU * 0.088f + 1.3f));
        ambSurfL.setCoeffs(surfLHz, 0.78f, sr);
        ambSurfR.setCoeffs(surfRHz, 0.78f, sr);

        float breezeHz = 820.0f + 220.0f * std::sin(ambTime * TAU * 0.165f + 0.7f);
        ambBreezeL.setCoeffs(breezeHz, 1.15f, sr);
        ambBreezeR.setCoeffs(breezeHz * 1.12f, 1.15f, sr);
        ambCityLp.setCoeffs(118.0f, 0.70f, sr);
    }

    void renderBlock(float* out, int frames) {
        const float sr = sampleRate;
        const float invSr = 1.0f / sr;
        const float smoothFast = 1.0f - std::exp(-invSr * 45.0f);
        const float smoothMed  = 1.0f - std::exp(-invSr * 24.0f);
        const float smoothMute = 1.0f - std::exp(-invSr * 65.0f);

        bool mutedNow = userMuted || target.muted;
        float tgtMaster = mutedNow ? 0.0f : clampf(target.masterVolume, 0.0f, 1.0f);
        float tgtSfx    = clampf(target.sfxVolume, 0.0f, 1.0f);
        float tgtRollV  = clampf(target.rollVolume, 0.0f, 1.0f);
        float tgtAmbV   = clampf(target.ambientVolume, 0.0f, 1.0f);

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

        for (int i = 0; i < frames; ++i) {
            if (--ctrlCountdown <= 0) {
                ctrlCountdown = 32;
                updateControlCoeffs();
            }

            sRollGain   += (tgtRoll   - sRollGain)   * smoothMed;
            sGrindGain  += (tgtGrind  - sGrindGain)  * smoothFast;
            sSlideGain  += (tgtSlide  - sSlideGain)  * smoothFast;
            sWindGain   += (tgtWind   - sWindGain)   * smoothMed;
            sSpeed      += (target.speed    - sSpeed)    * smoothMed;
            sAirSpeed   += (target.airSpeed - sAirSpeed) * smoothMed;
            sMasterGain += (tgtMaster - sMasterGain) * smoothMute;
            sSfxVol     += (tgtSfx    - sSfxVol)     * smoothFast;
            sRollVol    += (tgtRollV  - sRollVol)    * smoothFast;
            sAmbVol     += (tgtAmbV   - sAmbVol)     * smoothMed;

            lfoPhase += invSr;
            if (lfoPhase >= 100.0f) lfoPhase -= 100.0f;
            ambTime += invSr;
            if (ambTime >= 1000.0f) ambTime -= 1000.0f;

            float pL = pinkL.pink();
            float pR = pinkR.pink();
            float wL = pinkL.white();
            float wR = pinkR.white();

            float rollBusL = 0.0f, rollBusR = 0.0f;
            float sfxBusL  = 0.0f, sfxBusR  = 0.0f;
            float ambBusL  = 0.0f, ambBusR  = 0.0f;
            float uiBusL   = 0.0f, uiBusR   = 0.0f;

            // ---- 1. Continuous Urethane Rolling Rumble + Sidewalk Slab Clack-Clack (Roll Bus) ----
            if (sRollGain > 0.001f) {
                float stepDist = std::max(0.0f, sSpeed) * invSr;
                rollDist += stepDist;

                // Trigger sidewalk slab expansion-joint double clack (front truck, then rear truck 0.38m later)
                if (target.surface == SURF_CONCRETE || target.surface == SURF_WOOD) {
                    float slabSpacing = (target.surface == SURF_CONCRETE) ? 2.25f : 2.55f;
                    if (rollDist >= slabSpacing) {
                        rollDist -= slabSpacing;
                        float str = clampf(0.28f + sSpeed / 16.0f, 0.25f, 1.15f);
                        if (target.surface == SURF_CONCRETE) {
                            clackFront.trigger(str * 0.26f, 235.0f, 1020.0f, 18.0f, sr);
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
                                clackRear.trigger(str * 0.24f, 218.0f, 940.0f, 19.0f, sr);
                            } else {
                                clackRear.trigger(str * 0.15f, 152.0f, 580.0f, 23.0f, sr);
                            }
                        }
                    }
                } else {
                    rollDist = 0.0f;
                    pendingRearClackDist = -1.0f;
                }

                float rL = rollLpL.tickLP(pL) * 0.72f + rollBpL.tickBP(pL) * 0.42f;
                float rR = rollLpR.tickLP(pR) * 0.72f + rollBpR.tickBP(pR) * 0.42f;
                float grain = rollGrain.tickBP((wL + wR) * 0.5f) * 0.11f;

                if (target.surface == SURF_WOOD) {
                    // Hollow Skatelite / plywood ramp resonant hum
                    float h1 = rollWoodL.tickBP(pL) * 0.55f;
                    float h2 = rollWoodR.tickBP(pR) * 0.28f;
                    rL += h1 + h2 * 0.5f;
                    rR += h1 * 0.5f + h2;
                } else if (target.surface == SURF_ASPHALT) {
                    // Coarser street asphalt texture modulation
                    float gritMod = 0.78f + 0.35f * std::sin(lfoPhase * TAU * (14.0f + sSpeed * 1.4f));
                    rL = rL * gritMod * 1.22f + grain * 1.6f;
                    rR = rR * gritMod * 1.22f + grain * 1.6f;
                } else if (target.surface == SURF_GRASS) {
                    rL *= 0.42f;
                    rR *= 0.42f;
                    grain *= 0.2f;
                } else if (target.surface == SURF_METAL) {
                    rL = rL * 0.90f + grain * 1.4f;
                    rR = rR * 0.90f + grain * 1.4f;
                }

                float clack = clackFront.tick(sr, wL) + clackRear.tick(sr, wR);
                float rollAmp = sRollGain * 0.34f;
                rollBusL += (rL + grain) * rollAmp + clack * 0.92f;
                rollBusR += (rR + grain) * rollAmp + clack * 0.96f;
            } else {
                // Let any in-flight clack decay naturally
                float clack = clackFront.tick(sr, wL) + clackRear.tick(sr, wR);
                rollBusL += clack;
                rollBusR += clack;
            }

            // ---- 2. Continuous Grind Scrape (SFX Bus) ----
            if (sGrindGain > 0.001f) {
                float modRate = (target.grindEdge == EDGE_COPING)
                                ? (18.0f + sSpeed * 5.2f)
                                : (target.grindEdge == EDGE_RAIL ? 11.0f : (24.0f + sSpeed * 3.0f));
                grindModPhase += modRate * invSr;
                if (grindModPhase >= 1.0f) grindModPhase -= 1.0f;

                float gL = 0.0f, gR = 0.0f;
                if (target.grindEdge == EDGE_RAIL) {
                    // Resonant metallic rail ring + bright hiss
                    float excL = wL * 0.78f + pL * 0.35f;
                    float excR = wR * 0.78f + pR * 0.35f;
                    float hi = grindF3.tickBP((wL + wR) * 0.5f) * 0.34f;
                    gL = grindF1L.tickBP(excL) * 0.58f + grindF2L.tickBP(excL) * 0.44f + hi;
                    gR = grindF1R.tickBP(excR) * 0.58f + grindF2R.tickBP(excR) * 0.44f + hi;
                } else if (target.grindEdge == EDGE_COPING) {
                    // Pool coping ceramic tile rattle + chunky grind
                    float tileBump = 0.65f + 0.50f * std::pow(0.5f + 0.5f * std::sin(grindModPhase * TAU), 3.0f);
                    float excL = (wL * 0.65f + pL * 0.55f) * tileBump;
                    float excR = (wR * 0.65f + pR * 0.55f) * tileBump;
                    float hi = grindF3.tickBP((wL + wR) * 0.5f) * 0.25f;
                    gL = grindF1L.tickBP(excL) * 0.75f + grindF2L.tickBP(excL) * 0.45f + hi;
                    gR = grindF1R.tickBP(excR) * 0.75f + grindF2R.tickBP(excR) * 0.45f + hi;
                } else {
                    // Concrete ledge / hubba gritty crunch
                    float grit = 0.72f + 0.42f * std::sin(grindModPhase * TAU);
                    float excL = (wL * 0.55f + pL * 0.70f) * grit;
                    float excR = (wR * 0.55f + pR * 0.70f) * grit;
                    float hi = grindF3.tickBP((wL + wR) * 0.5f) * 0.24f;
                    gL = grindF1L.tickBP(excL) * 0.85f + grindF2L.tickBP(excL) * 0.52f + hi;
                    gR = grindF1R.tickBP(excR) * 0.85f + grindF2R.tickBP(excR) * 0.52f + hi;
                }
                float ga = sGrindGain * 0.30f;
                sfxBusL += gL * ga;
                sfxBusR += gR * ga;
            }

            // ---- 3. Continuous Powerslide Urethane Screech (Roll Bus) ----
            if (sSlideGain > 0.001f) {
                float flutter = 0.82f + 0.22f * std::sin(lfoPhase * TAU * 23.0f);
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

            // ---- 5. Port Carverton Coastal Ocean Surf & Warm City Breeze (Ambient Bus) ----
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

            // ---- 8. Crisp Skate 3 UI Menu Voices ----
            for (int u = 0; u < MAX_UI_VOICES; ++u) {
                if (uiVoices[u].active) {
                    uiVoices[u].render(sr, uiBusL, uiBusR);
                }
            }

            // ---- Bus Summing + Master DC Blocker + Soft-Clip Limiter + Master Volume ----
            float mixL = rollBusL * sRollVol + sfxBusL * sSfxVol + ambBusL * sAmbVol + uiBusL * sSfxVol;
            float mixR = rollBusR * sRollVol + sfxBusR * sSfxVol + ambBusR * sAmbVol + uiBusR * sSfxVol;

            float dcL = mixL - dcPrevInL + 0.9965f * dcPrevOutL;
            dcPrevInL = mixL; dcPrevOutL = dcL;
            float dcR = mixR - dcPrevInR + 0.9965f * dcPrevOutR;
            dcPrevInR = mixR; dcPrevOutR = dcR;

            float finalL = std::tanh(dcL * 1.15f) * 0.96f * sMasterGain;
            float finalR = std::tanh(dcR * 1.15f) * 0.96f * sMasterGain;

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
    im->initialized = true;
    im->updateControlCoeffs();
    impl_ = im;

    SDL_PauseAudioDevice(impl_->dev, 0);
    return true;
}

void AudioEngine::destroy() {
    if (!impl_) return;
    if (impl_->dev != 0) {
        SDL_LockAudioDevice(impl_->dev);
        impl_->initialized = false;
        SDL_UnlockAudioDevice(impl_->dev);
        SDL_CloseAudioDevice(impl_->dev);
        impl_->dev = 0;
    }
    delete impl_;
    impl_ = nullptr;
}

void AudioEngine::setMuted(bool muted) {
    if (!impl_ || !impl_->initialized || impl_->dev == 0) return;
    SDL_LockAudioDevice(impl_->dev);
    impl_->userMuted = muted;
    SDL_UnlockAudioDevice(impl_->dev);
}

void AudioEngine::playUiSound(int kind) {
    if (!impl_ || !impl_->initialized || impl_->dev == 0) return;
    SDL_LockAudioDevice(impl_->dev);
    impl_->spawnUiVoice(kind);
    SDL_UnlockAudioDevice(impl_->dev);
}

void AudioEngine::update(const AudioFrameState& state) {
    if (!impl_ || !impl_->initialized || impl_->dev == 0) return;

    SDL_LockAudioDevice(impl_->dev);

    // Track which explicit one-shot event types arrived this frame (avoids double triggers)
    bool hasExplicit[16] = {};
    int count = std::min(state.eventCount, (int)AudioFrameState::MAX_EVENTS);
    for (int i = 0; i < count; ++i) {
        const AudioEvent& ev = state.events[i];
        int tid = (int)ev.type;
        if (tid >= 0 && tid < 16) hasExplicit[tid] = true;
        impl_->spawnVoice(ev);
    }

    // Automatic state-transition fallback triggers if gameplay did not emit an explicit event
    if (impl_->hasPrevState) {
        const AudioFrameState& prev = impl_->prevState;

        if (state.airborne) {
            impl_->airAccumTime = std::min(5.0f, impl_->airAccumTime + (1.0f / 60.0f));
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
        if (!state.airborne) {
            impl_->airAccumTime = 0.0f;
        }
    }

    // Copy continuous telemetry (exclude events array from cached target)
    impl_->target = state;
    impl_->target.eventCount = 0;
    impl_->prevState = impl_->target;
    impl_->hasPrevState = true;

    SDL_UnlockAudioDevice(impl_->dev);
}
