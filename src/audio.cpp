// Procedural synthesizer for the board and UI sounds (GL-free, see audio.h).
// Rolling: filtered noise plus a low rumble and seam clicks (slab joints on concrete,
// planks on wood, none on asphalt). Grind: inharmonic metal partials on rails, band
// passed scrape on ledges. Slide: high passed hiss. Pop, landing, bail, UI blip, the
// challenge jingle, the crowd cheer and the pigeon flutter are short enveloped one-shots.
#include "audio.h"
#include <algorithm>
#include <cmath>

namespace {
const float TWO_PI = 6.2831853f;

// one-pole low-pass coefficient for cutoff fc at the given rate
inline float lpCoef(float fc, float rate) { return 1.f - std::exp(-TWO_PI * fc / rate); }
// multiplier per sample for an exponential decay with time constant tau (s)
inline float decay(float tau, float rate) { return std::exp(-1.f / (tau * rate)); }
inline float clean(float v) { return v < 1e-4f ? 0.f : v; }   // let envelopes reach zero

const float kJingleUp[4] = {523.25f, 659.25f, 783.99f, 1046.5f};
const float kJingleDown[3] = {392.f, 329.63f, 261.63f};
const float NOTE_LEN = 0.11f;
} // namespace

float Synth::noise() {
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return (float)(rng & 0xFFFFFF) / (float)0x7FFFFF - 1.f;
}

void Synth::pop(float power) {
    popClick = 1.f;
    popEnv = 0.5f + 0.5f * std::min(std::max(power, 0.f), 1.f);
    popFreq = 260.f;
    popPh = 0;
}
void Synth::land(float impact) {
    landAmp = std::min(std::max(impact / 10.f, 0.15f), 1.f);
    landEnv = 1.f; landNoise = 1.f; landPh = 0;
}
void Synth::bail(float impact) {
    bailAmp = std::min(std::max(impact / 12.f, 0.3f), 1.f);
    bailEnv = 1.f; bailNoise = 1.f; bailPh = 0;
}
void Synth::blip(float pitch) {
    blipEnv = 1.f; blipPh = 0;
    blipFreq = 880.f * pitch;
}
void Synth::jingle(bool success) {
    jingleUp = success;
    jingleT = 0; notePh = 0;
}

void Synth::cheer() {
    cheerEnv = 1.f; cheerAtk = 0;
}
void Synth::flutter() {
    flutterEnv = 1.f; flutterPh = 0;
}

void Synth::mix(float* out, int frames, int rate) {
    if (rate <= 0) rate = 48000;
    const float fr = (float)rate, dt = 1.f / fr;
    // targets of the continuous layers
    float spd = rollSpeed > 0.3f ? rollSpeed : 0.f;
    float rollT = spd > 0 ? 0.32f * std::pow(std::min(spd / 12.f, 1.f), 0.8f) : 0.f;
    float grindT = grindOn && grindRail ? 0.30f * std::min(0.4f + spd / 10.f, 1.f) : 0.f;
    float scrapeT = grindOn && !grindRail ? 0.38f * std::min(0.4f + spd / 10.f, 1.f) : 0.f;
    float slideT = slideOn ? 0.30f * std::min(0.3f + spd / 10.f, 1.f) : 0.f;
    if (grindOn) rollT = 0;
    // surface colour
    float rollFc = 300.f + spd * 120.f, rollGain = 1.f, rumbleGain = 5.f, seamLen = 2.0f;
    if (rollSurface == SURF_WOOD) { rollFc *= 0.6f; rumbleGain = 9.f; seamLen = 0.6f; }
    else if (rollSurface == SURF_ASPHALT) { rollFc *= 1.8f; rollGain = 1.4f; seamLen = 0.f; }
    const float aRoll = lpCoef(rollFc, fr), aRumble = lpCoef(90.f, fr);
    const float aG1 = lpCoef(2500.f, fr), aG2 = lpCoef(600.f, fr), aSlide = lpCoef(1500.f, fr);
    const float aHit = lpCoef(400.f, fr);
    const float smooth = lpCoef(8.f, fr);           // parameter smoothing (~20 ms)
    const float dClick = decay(0.004f, fr), dPop = decay(0.05f, fr), dPopF = decay(0.12f, fr);
    const float dLand = decay(0.12f, fr), dLandN = decay(0.03f, fr);
    const float dBail = decay(0.35f, fr), dBailN = decay(0.15f, fr);
    const float dBlip = decay(0.05f, fr), dSeam = decay(0.012f, fr);
    const float ringF[3] = {820.f, 1365.f, 2240.f}, ringA[3] = {0.5f, 0.3f, 0.2f};
    const float aCheer1 = lpCoef(2500.f, fr), aCheer2 = lpCoef(300.f, fr), dCheer = decay(0.45f, fr);
    const float cheerF[3] = {3.1f, 4.7f, 6.9f};
    const float aFlutter = lpCoef(1200.f, fr), dFlutter = decay(0.25f, fr);

    for (int i = 0; i < frames; i++) {
        rollAmp += (rollT - rollAmp) * smooth;
        grindAmp += (grindT - grindAmp) * smooth;
        scrapeAmp += (scrapeT - scrapeAmp) * smooth;
        slideAmp += (slideT - slideAmp) * smooth;
        if (rollT == 0 && rollAmp < 1e-5f) rollAmp = 0;
        if (grindT == 0 && grindAmp < 1e-5f) grindAmp = 0;
        if (scrapeT == 0 && scrapeAmp < 1e-5f) scrapeAmp = 0;
        if (slideT == 0 && slideAmp < 1e-5f) slideAmp = 0;

        float n = noise();
        float x = 0;
        // rolling
        if (rollAmp > 0) {
            lpRoll += (n - lpRoll) * aRoll;
            lpRumble += (n - lpRumble) * aRumble;
            float r = lpRoll * rollGain + lpRumble * rumbleGain;
            if (seamLen > 0 && spd > 0) {
                seamPhase += spd / seamLen * dt;
                if (seamPhase >= 1.f) { seamPhase -= 1.f; seamEnv = 1.f; }
            }
            if (seamEnv > 0) {
                lpHit += (n - lpHit) * aHit;
                r += seamEnv * lpHit * 6.f;
                seamEnv = clean(seamEnv * dSeam);
            }
            x += r * rollAmp;
        }
        // rail grind: metallic ring, roughened by the noise
        if (grindAmp > 0) {
            float ring = 0;
            for (int p = 0; p < 3; p++) {
                ringPh[p] += TWO_PI * ringF[p] * dt;
                if (ringPh[p] > TWO_PI) ringPh[p] -= TWO_PI;
                ring += ringA[p] * std::sin(ringPh[p]);
            }
            lpGrind1 += (n - lpGrind1) * aG1;
            x += grindAmp * (ring * (0.7f + 0.3f * lpGrind1) + 0.35f * lpGrind1);
        }
        // ledge scrape: band passed noise
        if (scrapeAmp > 0) {
            lpGrind1 += (n - lpGrind1) * aG1;
            lpGrind2 += (n - lpGrind2) * aG2;
            x += scrapeAmp * (lpGrind1 - lpGrind2) * 2.5f;
        }
        // powerslide hiss: high passed noise
        if (slideAmp > 0) {
            lpSlide += (n - lpSlide) * aSlide;
            x += slideAmp * (n - lpSlide);
        }
        // pop: tail click plus a short falling wooden tone
        if (popEnv > 0 || popClick > 0) {
            popPh += TWO_PI * popFreq * dt;
            x += popClick * n * 0.6f + popEnv * std::sin(popPh) * 0.5f;
            popClick = clean(popClick * dClick);
            popEnv = clean(popEnv * dPop);
            popFreq = 90.f + (popFreq - 90.f) * dPopF;
        }
        // landing thump
        if (landEnv > 0 || landNoise > 0) {
            landPh += TWO_PI * (55.f + 40.f * landEnv) * dt;
            lpHit += (n - lpHit) * aHit;
            x += landAmp * (landEnv * std::sin(landPh) * 0.8f + landNoise * lpHit * 3.f);
            landEnv = clean(landEnv * dLand);
            landNoise = clean(landNoise * dLandN);
        }
        // bail thud
        if (bailEnv > 0 || bailNoise > 0) {
            bailPh += TWO_PI * (40.f + 25.f * bailEnv) * dt;
            lpHit += (n - lpHit) * aHit;
            x += bailAmp * (bailEnv * std::sin(bailPh) * 0.9f + bailNoise * lpHit * 4.f);
            bailEnv = clean(bailEnv * dBail);
            bailNoise = clean(bailNoise * dBailN);
        }
        // crowd cheer: 300 Hz to 2.5 kHz band of noise, three voices at 3 to 7 Hz
        if (cheerEnv > 0) {
            lpCheer1 += (n - lpCheer1) * aCheer1;
            lpCheer2 += (n - lpCheer2) * aCheer2;
            float voices = 0;
            for (int p = 0; p < 3; p++) {
                cheerPh[p] += TWO_PI * cheerF[p] * dt;
                if (cheerPh[p] > TWO_PI) cheerPh[p] -= TWO_PI;
                voices += 0.5f + 0.5f * std::sin(cheerPh[p]);
            }
            cheerAtk = std::min(1.f, cheerAtk + dt * 12.f);
            x += cheerEnv * cheerAtk * (lpCheer1 - lpCheer2) * voices * 0.9f;
            cheerEnv = clean(cheerEnv * dCheer);
        }
        // wing flutter: low passed noise gated at about 18 beats per second
        if (flutterEnv > 0) {
            lpFlutter += (n - lpFlutter) * aFlutter;
            flutterPh += 18.f * dt;
            if (flutterPh > 1.f) flutterPh -= 1.f;
            float gate = flutterPh < 0.35f ? std::sin(flutterPh / 0.35f * 3.14159265f) : 0.f;
            x += flutterEnv * gate * lpFlutter * 1.6f;
            flutterEnv = clean(flutterEnv * dFlutter);
        }
        // UI blip
        if (blipEnv > 0) {
            blipPh += TWO_PI * blipFreq * dt;
            x += blipEnv * std::sin(blipPh) * 0.22f;
            blipEnv = clean(blipEnv * dBlip);
        }
        // challenge jingle
        if (jingleT >= 0) {
            const float* notes = jingleUp ? kJingleUp : kJingleDown;
            int count = jingleUp ? 4 : 3;
            int idx = (int)(jingleT / NOTE_LEN);
            if (idx >= count) {
                jingleT = -1;
            } else {
                float t = jingleT - idx * NOTE_LEN;
                float env = std::exp(-t * 14.f) * std::min(t * 400.f, 1.f);
                notePh += TWO_PI * notes[idx] * dt;
                if (notePh > TWO_PI * 64.f) notePh -= TWO_PI * 64.f;
                x += env * (std::sin(notePh) + 0.3f * std::sin(2.f * notePh)) * 0.2f;
                jingleT += dt;
            }
        }
        // soft clip into [-1, 1]
        x = std::tanh(x * master);
        x = std::min(1.f, std::max(-1.f, x));
        out[i] = muted ? 0.f : x;
    }
}
