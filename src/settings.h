// Unified Graphics, Audio & Gameplay Settings Contract, Quality Presets & Persistence.
// Header-only POD contract shared by Renderer, AudioEngine, Game, Camera, HUD, Settings Menu & main.
// Persists to browser localStorage["kantstein_settings_v1"] on Emscripten WebGL2
// and ~/.config/kantstein.cfg (key=value) on Native Linux with zero external dependencies.
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#elif defined(_WIN32)
#include <direct.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#endif

enum QualityPreset : uint8_t {
    PRESET_LOW = 0,
    PRESET_MEDIUM,
    PRESET_HIGH,
    PRESET_ULTRA,
    PRESET_CUSTOM
};

enum ShadowQuality : uint8_t {
    SHADOW_OFF = 0,     // 0 shadow maps, 0 PCF taps
    SHADOW_LOW,         // 1 cascade @ 512x512, 1-tap hardware 2x2 PCF
    SHADOW_MEDIUM,      // 1 cascade @ 1024x1024, 4-tap PCF
    SHADOW_HIGH,        // 2 cascades @ 1024 + 512, 8-tap / 4-tap PCF (lodTier<2 in far)
    SHADOW_ULTRA        // 2 cascades @ 2048 + 1024, 16-tap / 8-tap PCF
};

enum WaterQuality : uint8_t {
    WATER_LOW = 0,      // Single normal tap + Fresnel + sky reflect
    WATER_MEDIUM,       // Dual scrolling normal maps + GGX glints + foam
    WATER_HIGH          // Dual normals + close-range analytic swells + shoreline foam
};

enum CloudQuality : uint8_t {
    CLOUDS_OFF = 0,     // Analytical Rayleigh/Mie sky + HDR sun disc only
    CLOUDS_FAST,        // 1-tap baked 256x256 LUT cumulus layer
    CLOUDS_VOLUMETRIC   // 2-tap sun-shadowed LUT cumulus + cirrus wisps
};

struct GraphicsSettings {
    QualityPreset preset          = PRESET_MEDIUM; // Low/Med/High/Ultra/Custom
    float         renderScale     = 0.85f;         // 0.50 .. 1.00 (3D FBO scale; HUD always native 1.0)
    ShadowQuality shadowQuality   = SHADOW_MEDIUM; // Off / 512(1c) / 1024(1c) / 1024+512 / 2048+1024
    bool          bloomEnabled    = true;
    uint8_t       bloomMips       = 2;             // 0 (off), 2, 3, 4
    bool          fxaaEnabled     = true;
    bool          fisheyeCA       = true;          // VX1000 barrel distortion + chromatic aberration
    WaterQuality  waterQuality    = WATER_MEDIUM;
    CloudQuality  cloudQuality    = CLOUDS_FAST;
    float         drawDistance    = 260.0f;        // 120 .. 550 m
    float         particleDensity = 0.75f;         // 0.0 .. 1.0
    bool          normalMaps      = true;
    bool          ssaoEnabled     = true;          // Half-res screen-space ambient occlusion
    bool          motionBlur      = true;          // High-speed radial motion blur
    bool          decalsEnabled   = true;          // Dynamic skidmarks, grind scuffs & puddles
    bool          vsync           = true;          // Native SDL_GL_SetSwapInterval
    bool          showFps         = false;
    int           filmLook        = 1;             // 0=Clean, 1=Film, 2=Tape, 3=Mono
    float         filmGrain       = 0.5f;          // 0.0 .. 1.0
    float         maxDpr          = 1.5f;          // Web canvas DPR cap (1.0 .. 2.0)

    bool needsFboRebuild(const GraphicsSettings& prev) const {
        return std::fabs(renderScale - prev.renderScale) > 0.005f ||
               shadowQuality != prev.shadowQuality ||
               bloomEnabled != prev.bloomEnabled ||
               bloomMips != prev.bloomMips ||
               ssaoEnabled != prev.ssaoEnabled;
    }
};

struct AudioSettings {
    bool  muted         = false;
    float masterVolume  = 0.85f; // 0.0 .. 1.0
    float sfxVolume     = 0.90f; // pop, catch, land, grind, bail, chimes
    float rollVolume    = 0.85f; // continuous wheel rumble, powerslide, wind
    float ambientVolume = 0.60f; // coastal / city ambience
    float musicVolume   = 0.55f; // 0.0 .. 1.0 procedural skate radio
    int   radioStation  = 1;     // 0=OFF, 1=SKATE PUNK, 2=LO-FI VARNHAVEN, 3=COASTAL SURF
};

struct GameplaySettings {
    int   defaultStance     = 0;     // 0=Regular, 1=Goofy
    int   defaultCamera     = 0;     // 0=Low Filmer, 1=High Tactical, 2=Free Orbit
    int   timeOfDay         = 1;     // 0=Noon, 1=Golden Hour, 2=Sunset Floodlights
    float fovOffsetDeg      = 0.0f;  // -10 .. +15 deg
    float cameraShakeScale  = 1.0f;  // 0.0 .. 1.5
    float mouseSensitivity  = 1.0f;  // 0.3 .. 3.0 flick sensitivity (mouse = board control)
    float lookSensitivity   = 1.0f;  // 0.3 .. 3.0 camera look (RMB / on foot)
    bool  mouseCapture      = true;  // mouse steers the board directly (no button needed)
    bool  mirrorFlicks      = true;  // mirror flick directions for goofy / switch
    float cameraDistance    = 1.0f;  // 0.7 .. 1.6 follow-cam distance scale
    float cameraHeight      = 0.0f;  // -0.3 .. 1.2 m
    int   cameraSide        = 1;     // 0=Centered, 1=Over left shoulder, 2=Over right shoulder
    int   hudMode           = 1;     // 0=Off, 1=Minimal, 2=Full

    // Physics tuning, multiplied on top of the difficulty profile
    float popScale          = 1.0f;  // 0.6 .. 1.6
    float gravityScale      = 1.0f;  // 0.6 .. 1.4
    float spinScale         = 1.0f;  // 0.6 .. 1.5
    float flipScale         = 1.0f;  // 0.6 .. 1.5
    float pushScale         = 1.0f;  // 0.6 .. 1.5
    float truckTightness    = 0.5f;  // 0 = loose .. 1 = tight
    float grindMagnet       = 1.0f;  // 0.0 .. 1.6
    int   catchMode         = 0;     // 0=Auto, 1=Manual (pull back in the air to catch)
    int   balanceMode       = 1;     // 0=Off, 1=Light, 2=Full
    float gamepadDeadzone   = 0.14f; // 0.05 .. 0.35
    bool  invertOrbitY      = false;
    bool  showFlickAnalyzer = true;
    bool  showTrickFeed     = true;
    bool  showWhisperHints  = true;
    bool  trafficEnabled    = true;  // Living Varnhaven road traffic & skitching
    bool  aiSkatersEnabled  = true;  // Ambient AI skaters shredding districts
    bool  showMinimap       = true;  // Corner district radar / minimap
    int   speedUnit         = 0;     // 0=KM/H, 1=MPH
    int   difficulty        = 1;     // 0=Easy, 1=Normal, 2=Hardcore
    int   outfitIdx         = 0;     // 0..3
    int   deckIdx           = 0;     // 0..3
};

// Human-readable UI labels for Settings Menu
inline const char* presetName(QualityPreset p) {
    switch (p) {
    case PRESET_LOW:    return "LOW";
    case PRESET_MEDIUM: return "MEDIUM";
    case PRESET_HIGH:   return "HIGH";
    case PRESET_ULTRA:  return "ULTRA";
    case PRESET_CUSTOM: return "CUSTOM";
    default:            return "MEDIUM";
    }
}

inline const char* shadowQualityName(ShadowQuality q) {
    switch (q) {
    case SHADOW_OFF:    return "OFF";
    case SHADOW_LOW:    return "LOW";
    case SHADOW_MEDIUM: return "MEDIUM";
    case SHADOW_HIGH:   return "HIGH";
    case SHADOW_ULTRA:  return "ULTRA";
    default:            return "MEDIUM";
    }
}

inline const char* waterQualityName(WaterQuality q) {
    switch (q) {
    case WATER_LOW:    return "LOW";
    case WATER_MEDIUM: return "MEDIUM";
    case WATER_HIGH:   return "HIGH";
    default:           return "MEDIUM";
    }
}

inline const char* cloudQualityName(CloudQuality q) {
    switch (q) {
    case CLOUDS_OFF:        return "OFF";
    case CLOUDS_FAST:       return "FAST";
    case CLOUDS_VOLUMETRIC: return "VOLUMETRIC";
    default:                return "FAST";
    }
}

inline const char* difficultyName(int d) {
    switch (d) {
    case 0:  return "EASY";
    case 2:  return "HARDCORE";
    default: return "NORMAL";
    }
}

inline const char* radioStationName(int s) {
    switch (s) {
    case 0:  return "OFF";
    case 1:  return "GARAGE";
    case 2:  return "TAPE DECK";
    case 3:  return "SHORELINE";
    default: return "GARAGE";
    }
}

// Detect CPU software OpenGL/WebGL2 renderers (SwiftShader, llvmpipe, softpipe)
inline bool isSoftwareGLRenderer(const char* rendererStr) {
    if (!rendererStr) return false;
    std::string s(rendererStr);
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s.find("swiftshader") != std::string::npos ||
           s.find("llvmpipe") != std::string::npos ||
           s.find("softpipe") != std::string::npos ||
           s.find("software") != std::string::npos ||
           s.find("microsoft basic") != std::string::npos;
}

struct GameSettings {
    static constexpr uint32_t VERSION = 1;
    GraphicsSettings graphics;
    AudioSettings    audio;
    GameplaySettings gameplay;
    std::string      spotScores;    // best line per street spot: "x,z,score;..." (progress, not a setting)

    void applyPreset(QualityPreset p) {
        if (p == PRESET_CUSTOM) {
            graphics.preset = PRESET_CUSTOM;
            return;
        }
        graphics.preset = p;
        switch (p) {
        case PRESET_LOW:
            graphics.renderScale     = 0.65f;
            graphics.shadowQuality   = SHADOW_LOW;
            graphics.bloomEnabled    = false;
            graphics.bloomMips       = 0;
            graphics.fxaaEnabled     = false;
            graphics.fisheyeCA       = false;
            graphics.waterQuality    = WATER_LOW;
            graphics.cloudQuality    = CLOUDS_OFF;
            graphics.drawDistance    = 170.0f;
            graphics.particleDensity = 0.35f;
            graphics.normalMaps      = false;
            graphics.ssaoEnabled     = false;
            graphics.motionBlur      = false;
            graphics.decalsEnabled   = true;
            graphics.maxDpr          = 1.0f;
            break;

        case PRESET_MEDIUM:
            graphics.renderScale     = 0.85f;
            graphics.shadowQuality   = SHADOW_MEDIUM;
            graphics.bloomEnabled    = true;
            graphics.bloomMips       = 2;
            graphics.fxaaEnabled     = true;
            graphics.fisheyeCA       = true;
            graphics.waterQuality    = WATER_MEDIUM;
            graphics.cloudQuality    = CLOUDS_FAST;
            graphics.drawDistance    = 260.0f;
            graphics.particleDensity = 0.75f;
            graphics.normalMaps      = true;
            graphics.ssaoEnabled     = true;
            graphics.motionBlur      = true;
            graphics.decalsEnabled   = true;
            graphics.maxDpr          = 1.5f;
            break;

        case PRESET_HIGH:
            graphics.renderScale     = 1.0f;
            graphics.shadowQuality   = SHADOW_HIGH;
            graphics.bloomEnabled    = true;
            graphics.bloomMips       = 3;
            graphics.fxaaEnabled     = true;
            graphics.fisheyeCA       = true;
            graphics.waterQuality    = WATER_HIGH;
            graphics.cloudQuality    = CLOUDS_VOLUMETRIC;
            graphics.drawDistance    = 380.0f;
            graphics.particleDensity = 1.0f;
            graphics.normalMaps      = true;
            graphics.ssaoEnabled     = true;
            graphics.motionBlur      = true;
            graphics.decalsEnabled   = true;
            graphics.maxDpr          = 1.5f;
            break;

        case PRESET_ULTRA:
            graphics.renderScale     = 1.0f;
            graphics.shadowQuality   = SHADOW_ULTRA;
            graphics.bloomEnabled    = true;
            graphics.bloomMips       = 4;
            graphics.fxaaEnabled     = true;
            graphics.fisheyeCA       = true;
            graphics.waterQuality    = WATER_HIGH;
            graphics.cloudQuality    = CLOUDS_VOLUMETRIC;
            graphics.drawDistance    = 550.0f;
            graphics.particleDensity = 1.0f;
            graphics.normalMaps      = true;
            graphics.ssaoEnabled     = true;
            graphics.motionBlur      = true;
            graphics.decalsEnabled   = true;
            graphics.maxDpr          = 2.0f;
            break;

        default:
            break;
        }
        clampValid();
    }

    void clampValid() {
        auto clampF = [](float v, float lo, float hi) {
            return (v < lo) ? lo : ((v > hi) ? hi : v);
        };
        auto clampI = [](int v, int lo, int hi) {
            return (v < lo) ? lo : ((v > hi) ? hi : v);
        };

        // Graphics
        if ((uint8_t)graphics.preset > (uint8_t)PRESET_CUSTOM) graphics.preset = PRESET_MEDIUM;
        graphics.renderScale = clampF(graphics.renderScale, 0.50f, 1.00f);
        if ((uint8_t)graphics.shadowQuality > (uint8_t)SHADOW_ULTRA) graphics.shadowQuality = SHADOW_MEDIUM;
        if (graphics.bloomEnabled) {
            if (graphics.bloomMips < 2) graphics.bloomMips = 2;
            if (graphics.bloomMips > 4) graphics.bloomMips = 4;
        } else {
            graphics.bloomMips = 0;
        }
        if ((uint8_t)graphics.waterQuality > (uint8_t)WATER_HIGH) graphics.waterQuality = WATER_MEDIUM;
        if ((uint8_t)graphics.cloudQuality > (uint8_t)CLOUDS_VOLUMETRIC) graphics.cloudQuality = CLOUDS_FAST;
        graphics.drawDistance    = clampF(graphics.drawDistance, 120.0f, 550.0f);
        graphics.particleDensity = clampF(graphics.particleDensity, 0.0f, 1.0f);
        graphics.maxDpr          = clampF(graphics.maxDpr, 1.0f, 2.0f);

        // Audio
        audio.masterVolume  = clampF(audio.masterVolume,  0.0f, 1.0f);
        audio.sfxVolume     = clampF(audio.sfxVolume,     0.0f, 1.0f);
        audio.rollVolume    = clampF(audio.rollVolume,    0.0f, 1.0f);
        audio.ambientVolume = clampF(audio.ambientVolume, 0.0f, 1.0f);
        audio.musicVolume   = clampF(audio.musicVolume,   0.0f, 1.0f);
        audio.radioStation  = clampI(audio.radioStation,  0, 3);

        // Gameplay
        gameplay.defaultStance    = clampI(gameplay.defaultStance, 0, 1);
        gameplay.defaultCamera    = clampI(gameplay.defaultCamera, 0, 2);
        gameplay.timeOfDay        = clampI(gameplay.timeOfDay, 0, 2);
        gameplay.fovOffsetDeg     = clampF(gameplay.fovOffsetDeg, -10.0f, 15.0f);
        gameplay.cameraShakeScale = clampF(gameplay.cameraShakeScale, 0.0f, 1.5f);
        gameplay.mouseSensitivity = clampF(gameplay.mouseSensitivity, 0.3f, 3.0f);
        gameplay.lookSensitivity  = clampF(gameplay.lookSensitivity, 0.3f, 3.0f);
        gameplay.cameraDistance   = clampF(gameplay.cameraDistance, 0.7f, 1.6f);
        gameplay.cameraHeight     = clampF(gameplay.cameraHeight, -0.3f, 1.2f);
        gameplay.cameraSide       = clampI(gameplay.cameraSide, 0, 2);
        gameplay.hudMode          = clampI(gameplay.hudMode, 0, 2);
        gameplay.popScale         = clampF(gameplay.popScale, 0.6f, 1.6f);
        gameplay.gravityScale     = clampF(gameplay.gravityScale, 0.6f, 1.4f);
        gameplay.spinScale        = clampF(gameplay.spinScale, 0.6f, 1.5f);
        gameplay.flipScale        = clampF(gameplay.flipScale, 0.6f, 1.5f);
        gameplay.pushScale        = clampF(gameplay.pushScale, 0.6f, 1.5f);
        gameplay.truckTightness   = clampF(gameplay.truckTightness, 0.0f, 1.0f);
        gameplay.grindMagnet      = clampF(gameplay.grindMagnet, 0.0f, 1.6f);
        gameplay.catchMode        = clampI(gameplay.catchMode, 0, 1);
        gameplay.balanceMode      = clampI(gameplay.balanceMode, 0, 2);
        graphics.filmLook         = clampI(graphics.filmLook, 0, 3);
        graphics.filmGrain        = clampF(graphics.filmGrain, 0.0f, 1.0f);
        gameplay.gamepadDeadzone  = clampF(gameplay.gamepadDeadzone, 0.05f, 0.35f);
        gameplay.speedUnit        = clampI(gameplay.speedUnit, 0, 1);
        gameplay.difficulty       = clampI(gameplay.difficulty, 0, 2);
        gameplay.outfitIdx        = ((gameplay.outfitIdx % 4) + 4) % 4;
        gameplay.deckIdx          = ((gameplay.deckIdx % 4) + 4) % 4;
    }

    void resetDefaults(bool isSoftwareRenderer = false) {
        graphics = GraphicsSettings{};
        audio    = AudioSettings{};
        gameplay = GameplaySettings{};

        if (isSoftwareRenderer) {
            applyPreset(PRESET_LOW);
            graphics.shadowQuality = SHADOW_LOW;
            graphics.cloudQuality  = CLOUDS_FAST;
        } else {
#ifdef __EMSCRIPTEN__
            applyPreset(PRESET_MEDIUM);
#else
            applyPreset(PRESET_HIGH);
#endif
        }
        graphics.vsync   = true;
        clampValid();
    }

    std::string serialize() const {
        char buf[3072];
        int n = std::snprintf(
            buf, sizeof(buf),
            "version=%u\n"
            "preset=%u\n"
            "renderScale=%.3f\n"
            "shadowQuality=%u\n"
            "bloomEnabled=%d\n"
            "bloomMips=%u\n"
            "fxaaEnabled=%d\n"
            "fisheyeCA=%d\n"
            "waterQuality=%u\n"
            "cloudQuality=%u\n"
            "drawDistance=%.1f\n"
            "particleDensity=%.3f\n"
            "normalMaps=%d\n"
            "ssaoEnabled=%d\n"
            "motionBlur=%d\n"
            "decalsEnabled=%d\n"
            "vsync=%d\n"
            "showFps=%d\n"
            "maxDpr=%.2f\n"
            "muted=%d\n"
            "masterVolume=%.3f\n"
            "sfxVolume=%.3f\n"
            "rollVolume=%.3f\n"
            "ambientVolume=%.3f\n"
            "musicVolume=%.3f\n"
            "radioStation=%d\n"
            "defaultStance=%d\n"
            "defaultCamera=%d\n"
            "timeOfDay=%d\n"
            "fovOffsetDeg=%.2f\n"
            "cameraShakeScale=%.3f\n"
            "mouseSensitivity=%.3f\n"
            "gamepadDeadzone=%.3f\n"
            "invertOrbitY=%d\n"
            "showFlickAnalyzer=%d\n"
            "showTrickFeed=%d\n"
            "showWhisperHints=%d\n"
            "trafficEnabled=%d\n"
            "aiSkatersEnabled=%d\n"
            "showMinimap=%d\n"
            "speedUnit=%d\n"
            "difficulty=%d\n"
            "outfitIdx=%d\n"
            "deckIdx=%d\n"
            "lookSensitivity=%.3f\n"
            "cameraDistance=%.3f\n"
            "cameraHeight=%.3f\n"
            "popScale=%.3f\n"
            "gravityScale=%.3f\n"
            "spinScale=%.3f\n"
            "flipScale=%.3f\n"
            "pushScale=%.3f\n"
            "truckTightness=%.3f\n"
            "grindMagnet=%.3f\n"
            "cameraSide=%d\n"
            "hudMode=%d\n"
            "catchMode=%d\n"
            "balanceMode=%d\n"
            "mouseCapture=%d\n"
            "mirrorFlicks=%d\n"
            "filmLook=%d\n"
            "filmGrain=%.3f\n",
            (unsigned)VERSION,
            (unsigned)graphics.preset,
            graphics.renderScale,
            (unsigned)graphics.shadowQuality,
            graphics.bloomEnabled ? 1 : 0,
            (unsigned)graphics.bloomMips,
            graphics.fxaaEnabled ? 1 : 0,
            graphics.fisheyeCA ? 1 : 0,
            (unsigned)graphics.waterQuality,
            (unsigned)graphics.cloudQuality,
            graphics.drawDistance,
            graphics.particleDensity,
            graphics.normalMaps ? 1 : 0,
            graphics.ssaoEnabled ? 1 : 0,
            graphics.motionBlur ? 1 : 0,
            graphics.decalsEnabled ? 1 : 0,
            graphics.vsync ? 1 : 0,
            graphics.showFps ? 1 : 0,
            graphics.maxDpr,
            audio.muted ? 1 : 0,
            audio.masterVolume,
            audio.sfxVolume,
            audio.rollVolume,
            audio.ambientVolume,
            audio.musicVolume,
            audio.radioStation,
            gameplay.defaultStance,
            gameplay.defaultCamera,
            gameplay.timeOfDay,
            gameplay.fovOffsetDeg,
            gameplay.cameraShakeScale,
            gameplay.mouseSensitivity,
            gameplay.gamepadDeadzone,
            gameplay.invertOrbitY ? 1 : 0,
            gameplay.showFlickAnalyzer ? 1 : 0,
            gameplay.showTrickFeed ? 1 : 0,
            gameplay.showWhisperHints ? 1 : 0,
            gameplay.trafficEnabled ? 1 : 0,
            gameplay.aiSkatersEnabled ? 1 : 0,
            gameplay.showMinimap ? 1 : 0,
            gameplay.speedUnit,
            gameplay.difficulty,
            gameplay.outfitIdx,
            gameplay.deckIdx,
            gameplay.lookSensitivity,
            gameplay.cameraDistance,
            gameplay.cameraHeight,
            gameplay.popScale,
            gameplay.gravityScale,
            gameplay.spinScale,
            gameplay.flipScale,
            gameplay.pushScale,
            gameplay.truckTightness,
            gameplay.grindMagnet,
            gameplay.cameraSide,
            gameplay.hudMode,
            gameplay.catchMode,
            gameplay.balanceMode,
            gameplay.mouseCapture ? 1 : 0,
            gameplay.mirrorFlicks ? 1 : 0,
            graphics.filmLook,
            graphics.filmGrain
        );
        if (n <= 0) return {};
        std::string out(buf, (size_t)std::min<int>(n, (int)sizeof(buf) - 1));
        if (!spotScores.empty()) out += "spotScores=" + spotScores + "\n";
        return out;
    }

    bool deserialize(const std::string& text) {
        if (text.empty()) return false;
        bool parsedAny = false;
        size_t pos = 0;
        while (pos < text.size()) {
            size_t end = text.find('\n', pos);
            if (end == std::string::npos) end = text.size();
            size_t len = end - pos;
            while (len > 0 && (text[pos + len - 1] == '\r' || text[pos + len - 1] == ' ')) --len;
            if (len > 0) {
                size_t eq = text.find('=', pos);
                if (eq != std::string::npos && eq < pos + len) {
                    std::string k = text.substr(pos, eq - pos);
                    std::string v = text.substr(eq + 1, pos + len - (eq + 1));
                    const char* vs = v.c_str();
                    if (k == "preset")            { graphics.preset = (QualityPreset)std::atoi(vs); parsedAny = true; }
                    else if (k == "renderScale")  { graphics.renderScale = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "shadowQuality"){ graphics.shadowQuality = (ShadowQuality)std::atoi(vs); parsedAny = true; }
                    else if (k == "bloomEnabled") { graphics.bloomEnabled = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "bloomMips")    { graphics.bloomMips = (uint8_t)std::atoi(vs); parsedAny = true; }
                    else if (k == "fxaaEnabled")  { graphics.fxaaEnabled = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "fisheyeCA")    { graphics.fisheyeCA = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "waterQuality") { graphics.waterQuality = (WaterQuality)std::atoi(vs); parsedAny = true; }
                    else if (k == "cloudQuality") { graphics.cloudQuality = (CloudQuality)std::atoi(vs); parsedAny = true; }
                    else if (k == "drawDistance") { graphics.drawDistance = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "particleDensity") { graphics.particleDensity = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "normalMaps")   { graphics.normalMaps = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "ssaoEnabled")  { graphics.ssaoEnabled = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "motionBlur")   { graphics.motionBlur = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "decalsEnabled"){ graphics.decalsEnabled = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "vsync")        { graphics.vsync = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "showFps")      { graphics.showFps = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "maxDpr")       { graphics.maxDpr = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "muted")        { audio.muted = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "masterVolume") { audio.masterVolume = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "sfxVolume")    { audio.sfxVolume = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "rollVolume")   { audio.rollVolume = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "ambientVolume"){ audio.ambientVolume = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "musicVolume")  { audio.musicVolume = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "radioStation") { audio.radioStation = std::atoi(vs); parsedAny = true; }
                    else if (k == "defaultStance"){ gameplay.defaultStance = std::atoi(vs); parsedAny = true; }
                    else if (k == "defaultCamera"){ gameplay.defaultCamera = std::atoi(vs); parsedAny = true; }
                    else if (k == "timeOfDay")    { gameplay.timeOfDay = std::atoi(vs); parsedAny = true; }
                    else if (k == "fovOffsetDeg") { gameplay.fovOffsetDeg = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "cameraShakeScale") { gameplay.cameraShakeScale = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "mouseSensitivity") { gameplay.mouseSensitivity = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "gamepadDeadzone")  { gameplay.gamepadDeadzone = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "invertOrbitY")     { gameplay.invertOrbitY = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "showFlickAnalyzer"){ gameplay.showFlickAnalyzer = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "showTrickFeed")    { gameplay.showTrickFeed = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "showWhisperHints") { gameplay.showWhisperHints = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "trafficEnabled")   { gameplay.trafficEnabled = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "aiSkatersEnabled") { gameplay.aiSkatersEnabled = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "showMinimap")      { gameplay.showMinimap = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "speedUnit")    { gameplay.speedUnit = std::atoi(vs); parsedAny = true; }
                    else if (k == "difficulty")   { gameplay.difficulty = std::atoi(vs); parsedAny = true; }
                    else if (k == "outfitIdx")    { gameplay.outfitIdx = std::atoi(vs); parsedAny = true; }
                    else if (k == "deckIdx")      { gameplay.deckIdx = std::atoi(vs); parsedAny = true; }
                    else if (k == "lookSensitivity") { gameplay.lookSensitivity = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "cameraDistance") { gameplay.cameraDistance = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "cameraHeight") { gameplay.cameraHeight = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "popScale") { gameplay.popScale = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "gravityScale") { gameplay.gravityScale = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "spinScale") { gameplay.spinScale = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "flipScale") { gameplay.flipScale = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "pushScale") { gameplay.pushScale = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "truckTightness") { gameplay.truckTightness = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "grindMagnet") { gameplay.grindMagnet = (float)std::atof(vs); parsedAny = true; }
                    else if (k == "cameraSide") { gameplay.cameraSide = std::atoi(vs); parsedAny = true; }
                    else if (k == "hudMode") { gameplay.hudMode = std::atoi(vs); parsedAny = true; }
                    else if (k == "catchMode") { gameplay.catchMode = std::atoi(vs); parsedAny = true; }
                    else if (k == "balanceMode") { gameplay.balanceMode = std::atoi(vs); parsedAny = true; }
                    else if (k == "mouseCapture") { gameplay.mouseCapture = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "mirrorFlicks") { gameplay.mirrorFlicks = std::atoi(vs) != 0; parsedAny = true; }
                    else if (k == "spotScores") { spotScores = vs; }
                    else if (k == "filmLook") { graphics.filmLook = std::atoi(vs); parsedAny = true; }
                    else if (k == "filmGrain") { graphics.filmGrain = (float)std::atof(vs); parsedAny = true; }
                }
            }
            pos = end + 1;
        }
        if (parsedAny) clampValid();
        return parsedAny;
    }

    static std::string nativeConfigPath() {
#ifdef _WIN32
        const char* appdata = std::getenv("APPDATA");
        if (appdata && appdata[0] != '\0') {
            return std::string(appdata) + "\\Kantstein\\kantstein.cfg";
        }
        return "kantstein.cfg";
#else
        const char* home = std::getenv("HOME");
        if (home && home[0] != '\0') {
            return std::string(home) + "/.config/kantstein.cfg";
        }
        return "kantstein.cfg";
#endif
    }

    bool load() {
#ifdef __EMSCRIPTEN__
        char buf[4096];
        int len = EM_ASM_INT({
            try {
                var s = window.localStorage.getItem("kantstein_settings_v1");
                if (!s) return 0;
                var n = Math.min(s.length, $1 - 1);
                for (var i = 0; i < n; i++) {
                    HEAPU8[$0 + i] = s.charCodeAt(i) & 0x7F;
                }
                HEAPU8[$0 + n] = 0;
                return n;
            } catch (e) {
                return 0;
            }
        }, buf, (int)sizeof(buf));
        if (len <= 0) return false;
        return deserialize(std::string(buf, (size_t)len));
#else
        std::string path = nativeConfigPath();
        FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) return false;
        std::string data;
        char chunk[512];
        size_t n = 0;
        while ((n = std::fread(chunk, 1, sizeof(chunk), f)) > 0) {
            data.append(chunk, n);
            if (data.size() > 16384) break;
        }
        std::fclose(f);
        return deserialize(data);
#endif
    }

    bool save() const {
        std::string data = serialize();
        if (data.empty()) return false;
#ifdef __EMSCRIPTEN__
        int ok = EM_ASM_INT({
            try {
                var s = "";
                for (var i = 0; i < $1; i++) {
                    s += String.fromCharCode(HEAPU8[$0 + i]);
                }
                window.localStorage.setItem("kantstein_settings_v1", s);
                return 1;
            } catch (e) {
                return 0;
            }
        }, data.data(), (int)data.size());
        return ok != 0;
#else
#ifdef _WIN32
        const char* appdata = std::getenv("APPDATA");
        if (appdata && appdata[0] != '\0') {
            std::string dir = std::string(appdata) + "\\Kantstein";
            ::_mkdir(dir.c_str());
        }
#else
        const char* home = std::getenv("HOME");
        if (home && home[0] != '\0') {
            std::string dir = std::string(home) + "/.config";
            ::mkdir(dir.c_str(), 0755);
        }
#endif
        std::string path = nativeConfigPath();
        FILE* f = std::fopen(path.c_str(), "wb");
        if (!f) return false;
        size_t written = std::fwrite(data.data(), 1, data.size(), f);
        std::fclose(f);
        return written == data.size();
#endif
    }
};
