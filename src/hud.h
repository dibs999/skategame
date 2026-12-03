// HUD: Skate 3-style minimal readout drawn with the vector stroke font.
#pragma once
#include "vfont.h"
#include "game.h"
#include "gfx_settings.h"
#include <cstdio>
#include <string>

struct HUD {
    VFont font;

    // Top-right minimap (north = -z at the top): streets, session spots, skater arrow,
    // plus the nearest spot name with its distance.
    void drawMinimap(LineBatch& lb, const Game& g, int W, float u,
                     const Vec3& white, const Vec3& dim, const Vec3& accent) {
        using Wd = World;
        const float mw = 190 * u, mh = mw * (Wd::WZ1 - Wd::WZ0) / (Wd::WX1 - Wd::WX0);
        const float x0 = W - 20 * u - mw, y0 = 18 * u, z = 0;
        auto mx = [&](float x) { return x0 + (x - Wd::WX0) / (Wd::WX1 - Wd::WX0) * mw; };
        auto my = [&](float zz) { return y0 + (zz - Wd::WZ0) / (Wd::WZ1 - Wd::WZ0) * mh; };
        auto seg = [&](float ax, float az, float bx, float bz, const Vec3& c, float a) {
            lb.line({mx(ax), my(az), z}, {mx(bx), my(bz), z}, c, a);
        };
        // frame
        lb.line({x0, y0, z}, {x0 + mw, y0, z}, dim, 0.8f);
        lb.line({x0, y0 + mh, z}, {x0 + mw, y0 + mh, z}, dim, 0.8f);
        lb.line({x0, y0, z}, {x0, y0 + mh, z}, dim, 0.8f);
        lb.line({x0 + mw, y0, z}, {x0 + mw, y0 + mh, z}, dim, 0.8f);
        // streets, boardwalk edge, park outlines
        seg(Wd::WX0, 53, Wd::WX1, 53, dim, 0.45f);
        seg(Wd::WX0, 61, Wd::WX1, 61, dim, 0.45f);
        seg(30, 20, 30, 53, dim, 0.45f);
        seg(38, 20, 38, 53, dim, 0.45f);
        seg(Wd::WX0, 75, Wd::WX1, 75, dim, 0.3f);
        seg(Wd::WX0, -58, Wd::WX1, -58, dim, 0.3f);
        // spots
        int nearest = -1;
        float nd = 1e9f;
        for (size_t i = 0; i < g.world.spots.size(); i++) {
            const Spot& sp = g.world.spots[i];
            float cx = mx(sp.pos.x), cy = my(sp.pos.z), r = 3.2f * u;
            bool cur = (int)i == g.spotIdx;
            Vec3 c = cur ? white : accent;
            lb.line({cx - r, cy, z}, {cx, cy - r, z}, c, 0.95f);
            lb.line({cx, cy - r, z}, {cx + r, cy, z}, c, 0.95f);
            lb.line({cx + r, cy, z}, {cx, cy + r, z}, c, 0.95f);
            lb.line({cx, cy + r, z}, {cx - r, cy, z}, c, 0.95f);
            float d = std::hypot(sp.pos.x - g.s.pos.x, sp.pos.z - g.s.pos.z);
            if (d < nd) { nd = d; nearest = (int)i; }
        }
        // skater arrow
        float px = mx(g.s.pos.x), py = my(g.s.pos.z);
        float fx = std::cos(g.s.yaw), fz = std::sin(g.s.yaw);
        float rx = -fz, rz = fx, L = 6.5f * u, Wd2 = 3.2f * u;
        Vec3 tip{px + fx * L, py + fz * L, z};
        Vec3 bl{px - fx * L * 0.6f + rx * Wd2, py - fz * L * 0.6f + rz * Wd2, z};
        Vec3 br{px - fx * L * 0.6f - rx * Wd2, py - fz * L * 0.6f - rz * Wd2, z};
        lb.line(tip, bl, white, 1.f); lb.line(bl, br, white, 1.f); lb.line(br, tip, white, 1.f);
        // compass + nearest spot
        font.draw(lb, "N", x0 + mw / 2 - 3 * u, y0 - 14 * u, 1.8f * u, dim);
        if (nearest >= 0) {
            char b[64];
            snprintf(b, sizeof b, "%s  %dM", g.world.spots[nearest].name, (int)(nd + 0.5f));
            float tw = font.textWidth(b, 1.8f * u);
            font.draw(lb, b, x0 + mw - tw, y0 + mh + 8 * u, 1.8f * u, white);
        }
    }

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
        // combo list: the last tricks of the running line, newest at the bottom, above the popup
        if ((s.lineScore > 0 || !s.trickName.empty()) && s.comboLog.size() > 1) {
            float ly = ty - 22 * u;
            for (int i = (int)s.comboLog.size() - 2; i >= 0; i--) {   // newest is the popup itself
                float a = 0.85f - 0.15f * (float)((int)s.comboLog.size() - 2 - i);
                font.draw(lb, s.comboLog[i], tx, ly, 1.8f * u, dim, a);
                ly -= 18 * u;
            }
        }
        // best slam under the total
        if (s.bestSlam > 0) {
            snprintf(buf, sizeof buf, "BEST SLAM %d", s.bestSlam);
            font.draw(lb, buf, 18 * u, 46 * u, 2.0f * u, dim, 0.8f);
        }
        // slow motion marker
        if (g.timeScale < 0.98f) {
            const char* sm = "SLOW-MO";
            float k = clampf((1.f - g.timeScale) / 0.55f, 0.f, 1.f);
            font.draw(lb, sm, W / 2 - font.textWidth(sm, 2.2f * u) / 2, 26 * u, 2.2f * u, accent, k);
        }
        // balance meter while grinding or in a manual
        if (s.state == S_GRIND || s.state == S_MANUAL) {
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
        // bail readout: slam score banner, live points, bail text and the hit body parts
        if (s.state == S_BAIL) {
            const char* t = "SLAM SCORE";
            float tw = font.textWidth(t, 6.4f * u);
            font.drawBold(lb, t, W / 2 - tw / 2, H * 0.30f, 6.4f * u, {1, 0.3f, 0.2f});
            snprintf(buf, sizeof buf, "%d", s.slamScore);
            float nw = font.textWidth(buf, 4.4f * u);
            font.drawBold(lb, buf, W / 2 - nw / 2, H * 0.30f + 50 * u, 4.4f * u, accent);
            float bw2 = font.textWidth(s.bailText, 3.2f * u);
            font.draw(lb, s.bailText, W / 2 - bw2 / 2, H * 0.30f + 92 * u, 3.2f * u, white);
            float py = H * 0.30f + 124 * u;
            for (auto& p : s.slamParts) {
                float pw = font.textWidth(p, 2.0f * u);
                font.draw(lb, p, W / 2 - pw / 2, py, 2.0f * u, dim);
                py += 20 * u;
            }
        }
        drawMinimap(lb, g, W, u, white, dim, accent);

        // controls hint (always small, bottom-center)
        const char* hint = "W PUSH  S BRAKE  A/D CARVE+SPIN  ARROWS OR RMB+MOUSE STICK-FLICK  SHIFT+ARROW MANUAL  S+A/D POWERSLIDE  SPACE POP  Q/E GRAB  M/T MARKER  N NEXT SPOT  H HELP";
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
            // Stick-Flick cheat sheet (right stick, arrows or right mouse button + mouse)
            static const char* flicks[][2] = {
                {"BACK > FORWARD", "OLLIE"},          {"FORWARD > BACK", "NOLLIE"},
                {"BACK > LEFT / RIGHT", "KICK / HEEL"}, {"BACK > BACK-LEFT / -RIGHT", "SHOVE / FS SHOVE"},
                {"BACK > FORWARD-DIAG", "HARDFLIP"},  {"BACK > SIDE > BACK-DIAG", "VARIAL KICK / HEEL"},
                {"BACK HALF CIRCLE", "360 / LASER"},   {"BACK FULL CIRCLE", "IMPOSSIBLE"},
            };
            y += ls * 0.6f;
            font.drawBold(lb, "STICK-FLICK", x, y, 2.4f * u, accent);
            y += ls * 1.2f;
            for (auto& r : flicks) {
                font.draw(lb, r[0], x, y, 1.7f * u, white);
                font.draw(lb, r[1], x + 230 * u, y, 1.7f * u, accent);
                y += ls * 0.8f;
            }
        }
    }
};
