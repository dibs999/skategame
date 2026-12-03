// HUD: Skate 3-style minimal readout drawn with the vector stroke font.
#pragma once
#include "vfont.h"
#include "game.h"
#include "gfx_settings.h"
#include <cstdio>
#include <string>

struct HUD {
    VFont font;

    void draw(LineBatch& lb, const Game& g, int W, int H, const GfxSettings& gfx) {
        const Skater& s = g.s;
        float u = H / 540.f; // ui scale unit
        Vec3 white{0.95f, 0.95f, 0.92f};
        Vec3 dim{0.6f, 0.62f, 0.65f};
        Vec3 accent{1.0f, 0.55f, 0.15f};
        float z = 0;

        // trick name popup bottom-left: pops in with a short scale-up, fades out at the end
        float tx = 18 * u, ty = H - 100 * u;
        char buf[64];
        if (!s.trickName.empty()) {
            float age = 2.2f - s.trickT;                       // seconds since the popup started
            float pop = 1.f + 0.35f * std::exp(-age * 9.f);    // overshoot, settles to 1
            float fade = clampf(s.trickT / 0.5f, 0.f, 1.f);
            float sz = 3.4f * u * pop;
            // dark underline accent bar
            float tw = font.textWidth(s.trickName, sz);
            lb.line({tx, ty + 34 * u, z}, {tx + tw, ty + 34 * u, z}, accent, 0.8f * fade);
            lb.line({tx, ty + 36 * u, z}, {tx + tw * 0.6f, ty + 36 * u, z}, accent, 0.5f * fade);
            font.drawBold(lb, s.trickName, tx, ty - (pop - 1.f) * 14 * u, sz, white, fade);
        }
        // line score + multiplier under it, plus a combo timer bar
        if (s.lineScore > 0) {
            snprintf(buf, sizeof buf, "%d", s.lineScore);
            font.draw(lb, buf, tx, ty + 44 * u, 3.0f * u, accent);
            snprintf(buf, sizeof buf, "X%d", s.mult);
            font.draw(lb, buf, tx + 150 * u, ty + 44 * u, 3.0f * u, accent);
            float bw = 170 * u, by = ty + 76 * u;
            float k = clampf(s.comboT / 3.0f, 0.f, 1.f);
            Vec3 bc = k < 0.25f ? Vec3{1, 0.3f, 0.2f} : accent;
            lb.line({tx, by, z}, {tx + bw, by, z}, dim, 0.5f);
            lb.line({tx, by + 5 * u, z}, {tx + bw, by + 5 * u, z}, dim, 0.5f);
            for (int i = 0; i < 6; i++) {
                float yy = by + i * u;
                lb.line({tx, yy, z}, {tx + bw * k, yy, z}, bc, 0.9f);
            }
        }
        // total score top-left
        snprintf(buf, sizeof buf, "TOTAL %d", s.totalScore + s.lineScore);
        font.draw(lb, buf, 18 * u, 20 * u, 2.6f * u, dim);

        // speedometer bottom-right
        float kph = s.speed * 3.6f;
        snprintf(buf, sizeof buf, "%d KM/H", (int)(kph + 0.5f));
        float sw = font.textWidth(buf, 2.6f * u);
        font.draw(lb, buf, W - 20 * u - sw, H - 40 * u, 2.6f * u, white);
        // speed bar
        float bw = 150 * u, bx = W - 20 * u - bw, by = H - 60 * u;
        lb.line({bx, by, z}, {bx + bw, by, z}, dim, 0.8f);
        lb.line({bx, by + 8 * u, z}, {bx + bw, by + 8 * u, z}, dim, 0.8f);
        float fill = clampf(s.speed / 25.f, 0, 1) * bw;
        lb.line({bx, by, z}, {bx + fill, by, z}, accent, 0.9f);
        lb.line({bx, by + 8 * u, z}, {bx + fill, by + 8 * u, z}, accent, 0.9f);
        lb.line({bx + fill, by, z}, {bx + fill, by + 8 * u, z}, accent, 0.9f);

        // air-time indicator
        if (s.state == S_AIR && s.airTime > 0.45f) {
            snprintf(buf, sizeof buf, "AIR %.1f", s.airTime);
            float aw = font.textWidth(buf, 2.4f * u);
            font.draw(lb, buf, W - 20 * u - aw, H - 80 * u, 2.4f * u, white);
        }
        // balance meter while grinding
        if (s.state == S_GRIND) {
            float mw = 140 * u, mx = W / 2 - mw / 2, my = H - 70 * u;
            lb.line({mx, my, z}, {mx + mw, my, z}, dim, 0.9f);
            lb.line({mx, my + 10 * u, z}, {mx + mw, my + 10 * u, z}, dim, 0.9f);
            lb.line({mx, my, z}, {mx, my + 10 * u, z}, dim, 0.9f);
            lb.line({mx + mw, my, z}, {mx + mw, my + 10 * u, z}, dim, 0.9f);
            float c = mx + mw / 2 + s.balance * mw / 2;
            Vec3 mc = std::abs(s.balance) > 0.6f ? Vec3{1, 0.25f, 0.2f} : accent;
            lb.line({c - 4 * u, my - 2 * u, z}, {c - 4 * u, my + 12 * u, z}, mc, 1.f);
            lb.line({c + 4 * u, my - 2 * u, z}, {c + 4 * u, my + 12 * u, z}, mc, 1.f);
            lb.line({c - 4 * u, my - 2 * u, z}, {c + 4 * u, my - 2 * u, z}, mc, 1.f);
            lb.line({c - 4 * u, my + 12 * u, z}, {c + 4 * u, my + 12 * u, z}, mc, 1.f);
        }
        // bail readout — Hall of Meat
        if (s.state == S_BAIL) {
            const char* t = "HALL OF MEAT";
            float tw = font.textWidth(t, 6.4f * u);
            font.drawBold(lb, t, W / 2 - tw / 2, H * 0.30f, 6.4f * u, {1, 0.3f, 0.2f});
            float bw2 = font.textWidth(s.bailText, 3.2f * u);
            font.draw(lb, s.bailText, W / 2 - bw2 / 2, H * 0.30f + 52 * u, 3.2f * u, white);
        }
        // controls hint (always small, bottom-center)
        const char* hint = "W PUSH  A/D CARVE  CTRL OLLIE  ARROWS TRICKS  Q/E/F/G GRAB  SPACE POP  M MARKER  T TELEPORT  H HELP";
        font.draw(lb, hint, W / 2 - font.textWidth(hint, 1.6f * u) / 2, H - 22 * u, 1.6f * u, dim, 0.75f);

        // graphics settings overlay
        if (gfx.showHelp) {
            float x = W / 2 - 150 * u, y = H * 0.28f, ls = 24 * u;
            font.drawBold(lb, "GRAPHICS", x, y - 34 * u, 3.0f * u, accent);
            auto row = [&](const char* key, const char* name, const char* val, bool on) {
                snprintf(buf, sizeof buf, "%s  %s", key, name);
                font.draw(lb, buf, x, y, 2.0f * u, white);
                font.draw(lb, val, x + 230 * u, y, 2.0f * u, on ? accent : dim);
                y += ls;
            };
            row("F1", "SHADOWS", gfx.shadowName(), gfx.shadows > 0);
            row("F2", "BLOOM", gfx.bloom ? "ON" : "OFF", gfx.bloom);
            row("F3", "FXAA", gfx.fxaa ? "ON" : "OFF", gfx.fxaa);
            row("F4", "MOTION BLUR", gfx.motionBlur ? "ON" : "OFF", gfx.motionBlur);
            row("H", "THIS PANEL", "ON", true);
        }
    }
};
