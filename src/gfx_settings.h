// Runtime graphics settings, toggled with F1..F4 (H shows the help overlay).
#pragma once

struct GfxSettings {
    int shadows = 1;        // 0 off, 1 medium (2048, PCF 3x3), 2 high (4096, rotated Poisson)
    bool bloom = true;
    bool fxaa = true;
    bool motionBlur = true;
    bool showHelp = false;

    int shadowMapSize() const { return shadows >= 2 ? 4096 : 2048; }
    const char* shadowName() const { return shadows == 0 ? "OFF" : shadows == 1 ? "MEDIUM" : "HIGH"; }
};
