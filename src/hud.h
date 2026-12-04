// HUD: Skate 3-style layout drawn with the vector stroke font. Trick feed bottom-left,
// line score with multiplier and combo timer bottom-centre, balance meters (horizontal
// for grinds, vertical for manuals), Spot Challenge panel top-left, minimap top-right,
// SLAM SCORE panel after a bail, the SPOT BUILDER panel, the REPLAY EDITOR timeline,
// plus the session menu, pause and help overlays.
#pragma once
#include "vfont.h"
#include "game.h"
#include "gfx_settings.h"
#include "camera.h"
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

// Overlay state (input handling in main.cpp). UI_SESSION lists the Spot Challenges,
// UI_PAUSE the pause items, UI_HELP the control reference, UI_BUILD the Spot Builder
// (Game::building, the simulation stands still), UI_REPLAY the REPLAY EDITOR
// (Game::replaying, the simulation stands still, only the timeline HUD is drawn).
enum UiMode { UI_PLAY, UI_SESSION, UI_PAUSE, UI_HELP, UI_BUILD, UI_REPLAY };
enum PauseItem { PI_RESUME, PI_REPLAY, PI_ABORT, PI_HELP, PI_QUIT };

struct UiState {
    static constexpr int ROWS = 10;     // visible rows in the session menu
    int mode = UI_PLAY;
    int sel = 0;                        // selected row (session menu or pause item)
    int scroll = 0;                     // first visible session row
    std::vector<int> order;             // challenge indices, nearest spot first
    bool muted = false;
    bool audioOk = false;
    int replayCam = RC_FOLLOW;          // REPLAY EDITOR camera (camera.h)
    Vec3 tripod{0, 0, 0};               // tripod spot (set up beside the rider at the playhead)
    float tripodAt = -1e9f;             // replay clock when the tripod was set up

    // REPLAY EDITOR: opens at the start of the clip; the tripod stands beside its start
    bool openReplay(Game& g) {
        if (!g.enterReplay()) return false;
        mode = UI_REPLAY;
        placeTripod(g);
        return true;
    }
    // beside the rider at the playhead: on opening, on choosing TRIPOD, after Home
    void placeTripod(const Game& g) {
        if (g.replay.size() == 0) return;
        const ReplayFrame& f = g.replayCur;
        tripod = replayTripod(g.world, f.pos, f.yaw + f.dispYawOff);
        tripodAt = g.replayT;
    }
    void cycleReplayCam(const Game& g) {
        replayCam = (replayCam + 1) % RC_COUNT;
        if (replayCam == RC_TRIPOD) placeTripod(g);
    }
    // TRIPOD only: rider too far away or hidden (also after scrubbing) -> set up again.
    // At most every half clip second, so a spot that cannot see him does not jitter.
    // True if the tripod moved (the camera snaps: a cut).
    bool followTripod(const Game& g) {
        if (replayCam != RC_TRIPOD || std::fabs(g.replayT - tripodAt) < 0.5f) return false;
        if (!tripodLost(g.world, tripod, g.replayCur.pos)) return false;
        placeTripod(g);
        return true;
    }

    // pause items for the current game state (ABORT only while a challenge runs)
    static std::vector<int> pauseItems(const Game& g) {
        std::vector<int> v{PI_RESUME};
        if (g.replay.size() >= 2 && !g.building) v.push_back(PI_REPLAY);
        if (g.challenges.running()) v.push_back(PI_ABORT);
        v.push_back(PI_HELP);
        v.push_back(PI_QUIT);
        return v;
    }
    static const char* pauseName(int it) {
        switch (it) {
        case PI_RESUME: return "RESUME";
        case PI_REPLAY: return "REPLAY EDITOR";
        case PI_ABORT: return "ABORT CHALLENGE";
        case PI_HELP: return "HELP";
        default: return "QUIT";
        }
    }
    void openSession(const Game& g) {
        mode = UI_SESSION;
        order = g.challenges.byDistance(g.s.pos);
        sel = 0; scroll = 0;
    }
    // moves the selection by d rows and keeps it visible
    void move(int d, int count) {
        if (count <= 0) { sel = 0; return; }
        sel = (sel + d + count) % count;
        if (sel < scroll) scroll = sel;
        if (sel >= scroll + ROWS) scroll = sel - ROWS + 1;
    }
};

struct HUD {
    VFont font;

    // filled rectangle from horizontal lines (the HUD only has a line batch)
    static void fillRect(LineBatch& lb, float x0, float y0, float x1, float y1,
                         const Vec3& c, float a, float step) {
        for (float y = y0; y <= y1; y += step) lb.line({x0, y, 0}, {x1, y, 0}, c, a);
    }
    static void frameRect(LineBatch& lb, float x0, float y0, float x1, float y1, const Vec3& c, float a) {
        lb.line({x0, y0, 0}, {x1, y0, 0}, c, a);
        lb.line({x1, y0, 0}, {x1, y1, 0}, c, a);
        lb.line({x1, y1, 0}, {x0, y1, 0}, c, a);
        lb.line({x0, y1, 0}, {x0, y0, 0}, c, a);
    }

    // Top-right minimap (north = -z at the top): streets, session spots (green when all
    // their challenges are beaten, yellow when some are), skater arrow, nearest spot name
    // with its distance and the count of beaten challenges.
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
        const Vec3 green{0.35f, 0.95f, 0.45f}, yellow{0.95f, 0.85f, 0.3f};
        fillRect(lb, x0, y0, x0 + mw, y0 + mh, {0.05f, 0.05f, 0.06f}, 0.35f, 2.f);
        frameRect(lb, x0, y0, x0 + mw, y0 + mh, dim, 0.8f);
        // streets, boardwalk edge, park outlines
        seg(Wd::WX0, 53, Wd::WX1, 53, dim, 0.45f);
        seg(Wd::WX0, 61, Wd::WX1, 61, dim, 0.45f);
        seg(30, 20, 30, 53, dim, 0.45f);
        seg(38, 20, 38, 53, dim, 0.45f);
        seg(Wd::WX0, 75, Wd::WX1, 75, dim, 0.3f);
        seg(Wd::WX0, -58, Wd::WX1, -58, dim, 0.3f);
        // Floodway Ditch lips, Kicker Wall and the DIY wall
        seg(Wd::DITCH_X0, Wd::DITCH_Z - Wd::DITCH_RW, Wd::DITCH_X1, Wd::DITCH_Z - Wd::DITCH_RW, dim, 0.4f);
        seg(Wd::DITCH_X0, Wd::DITCH_Z + Wd::DITCH_RW, Wd::DITCH_X1, Wd::DITCH_Z + Wd::DITCH_RW, dim, 0.4f);
        seg(75, -7.3f, 93, -7.3f, dim, 0.5f);
        seg(1.8f, -32, 1.8f, -24, dim, 0.5f);
        // spots
        int nearest = -1;
        float nd = 1e9f;
        const Challenge* act = g.challenges.current();
        for (size_t i = 0; i < g.world.spots.size(); i++) {
            const Spot& sp = g.world.spots[i];
            float cx = mx(sp.pos.x), cy = my(sp.pos.z), r = 3.2f * u;
            int total = 0, done = g.challenges.spotDone((int)i, &total);
            Vec3 c = accent;
            if (total > 0 && done == total) c = green;
            else if (done > 0) c = yellow;
            if ((int)i == g.spotIdx || (act && act->spot == (int)i)) { c = white; r *= 1.3f; }
            lb.line({cx - r, cy, z}, {cx, cy - r, z}, c, 0.95f);
            lb.line({cx, cy - r, z}, {cx + r, cy, z}, c, 0.95f);
            lb.line({cx + r, cy, z}, {cx, cy + r, z}, c, 0.95f);
            lb.line({cx, cy + r, z}, {cx - r, cy, z}, c, 0.95f);
            if (done > 0) lb.line({cx - r * 0.5f, cy, z}, {cx + r * 0.5f, cy, z}, c, 0.95f);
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
        // compass, nearest spot, challenge count
        font.draw(lb, "N", x0 + mw / 2 - 3 * u, y0 - 14 * u, 1.8f * u, dim);
        char b[64];
        if (nearest >= 0) {
            snprintf(b, sizeof b, "%s  %dM", g.world.spots[nearest].name, (int)(nd + 0.5f));
            float tw = font.textWidth(b, 1.8f * u);
            font.draw(lb, b, x0 + mw - tw, y0 + mh + 8 * u, 1.8f * u, white);
        }
        snprintf(b, sizeof b, "CHALLENGES %d/%d", g.challenges.doneCount(), (int)g.challenges.list.size());
        float cw = font.textWidth(b, 1.7f * u);
        font.draw(lb, b, x0 + mw - cw, y0 + mh + 26 * u, 1.7f * u, green, 0.9f);
    }

    // Spot Challenge panel (top-left, under the total) and the result banner.
    void drawChallenge(LineBatch& lb, const Game& g, int W, int H, float u,
                       const Vec3& white, const Vec3& dim, const Vec3& accent) {
        const ChallengeSet& cs = g.challenges;
        char b[96];
        if (cs.running()) {
            const Challenge& c = *cs.current();
            float x = 18 * u, y = 74 * u, w = 300 * u, h = 92 * u;
            fillRect(lb, x - 6 * u, y - 8 * u, x + w, y + h, {0.04f, 0.04f, 0.05f}, 0.45f, 2.f);
            lb.line({x - 6 * u, y - 8 * u, 0}, {x - 6 * u, y + h, 0}, accent, 1.f);
            font.draw(lb, "SPOT CHALLENGE", x, y, 1.5f * u, dim);
            font.drawBold(lb, c.name, x, y + 14 * u, 2.6f * u, accent);
            font.draw(lb, cs.goalText(cs.active), x, y + 36 * u, 1.5f * u, dim);
            font.draw(lb, cs.progressText(cs.active, cs.progress), x, y + 52 * u, 2.0f * u, white);
            int t = (int)std::ceil(cs.timeLeft);
            snprintf(b, sizeof b, "%d:%02d", t / 60, t % 60);
            Vec3 tc = cs.timeLeft < 10.f ? Vec3{1, 0.3f, 0.2f} : white;
            font.drawBold(lb, b, x + w - 10 * u - font.textWidth(b, 2.6f * u), y + 14 * u, 2.6f * u, tc);
            // progress bar
            float k = clampf(cs.progress / std::max(c.target, 1e-3f), 0.f, 1.f);
            float by = y + 72 * u, bw = w - 16 * u;
            frameRect(lb, x, by, x + bw, by + 7 * u, dim, 0.7f);
            fillRect(lb, x, by, x + bw * k, by + 7 * u, accent, 0.9f, 1.5f);
            // leaving the challenge area fails the attempt: warn before that
            if (cs.spotDist > ChallengeSet::AREA_WARN)
                font.drawBold(lb, "BACK TO THE SPOT", x, y + h + 8 * u, 2.2f * u, {1, 0.3f, 0.2f});
        }
        if (cs.bannerT > 0 && cs.lastIdx >= 0 && cs.lastResult != CR_NONE) {
            bool ok = cs.lastResult == CR_SUCCESS;
            float a = clampf(cs.bannerT / 0.6f, 0.f, 1.f);
            float age = ChallengeSet::BANNER_TIME - cs.bannerT;
            float pop = 1.f + 0.3f * std::exp(-age * 8.f);
            const char* t = ok ? "CHALLENGE COMPLETE" : "CHALLENGE FAILED";
            Vec3 c = ok ? Vec3{0.35f, 0.95f, 0.45f} : Vec3{1, 0.3f, 0.2f};
            float sz = 5.0f * u * pop;
            float y = H * 0.16f;
            fillRect(lb, 0, y - 12 * u, (float)W, y + 70 * u, {0.03f, 0.03f, 0.04f}, 0.4f * a, 2.f);
            font.drawBold(lb, t, W / 2 - font.textWidth(t, sz) / 2, y, sz, c, a);
            const char* n = cs.list[cs.lastIdx].name;
            font.draw(lb, n, W / 2 - font.textWidth(n, 2.4f * u) / 2, y + 44 * u, 2.4f * u, white, a);
            if (!ok && cs.failReason[0])
                font.draw(lb, cs.failReason, W / 2 - font.textWidth(cs.failReason, 1.8f * u) / 2,
                          y + 60 * u, 1.8f * u, dim, a);
        }
    }

    // Session menu: all challenges, nearest spot first, scrollable.
    void drawSession(LineBatch& lb, const Game& g, const UiState& ui, int W, int H, float u,
                     const Vec3& white, const Vec3& dim, const Vec3& accent) {
        const ChallengeSet& cs = g.challenges;
        const Vec3 green{0.35f, 0.95f, 0.45f};
        fillRect(lb, 0, 0, (float)W, (float)H, {0.02f, 0.02f, 0.03f}, 0.55f, 2.f);
        float x = W / 2 - 330 * u, y = H * 0.14f, w = 660 * u, rowH = 30 * u;
        char b[96];
        font.drawBold(lb, "SPOT CHALLENGES", x, y, 3.6f * u, accent);
        snprintf(b, sizeof b, "BEATEN %d/%d", cs.doneCount(), (int)cs.list.size());
        font.draw(lb, b, x + w - font.textWidth(b, 2.0f * u), y + 6 * u, 2.0f * u, green);
        y += 40 * u;
        lb.line({x, y, 0}, {x + w, y, 0}, dim, 0.7f);
        y += 10 * u;
        int n = (int)ui.order.size();
        for (int r = ui.scroll; r < std::min(n, ui.scroll + UiState::ROWS); r++) {
            int i = ui.order[r];
            const Challenge& c = cs.list[i];
            bool selRow = r == ui.sel;
            if (selRow) fillRect(lb, x - 6 * u, y - 5 * u, x + w, y + rowH - 9 * u, accent, 0.18f, 2.f);
            Vec3 col = selRow ? accent : white;
            if (selRow) font.draw(lb, ">", x - 4 * u, y, 2.2f * u, accent);
            font.draw(lb, c.name, x + 14 * u, y, 2.2f * u, col);
            font.draw(lb, cs.spotName[c.spot], x + 300 * u, y + 2 * u, 1.7f * u, dim);
            const Vec3& sp = cs.spotPos[c.spot];
            snprintf(b, sizeof b, "%dM", (int)(std::hypot(sp.x - g.s.pos.x, sp.z - g.s.pos.z) + 0.5f));
            font.draw(lb, b, x + 470 * u, y + 2 * u, 1.7f * u, dim);
            const char* st = c.state == CS_ACTIVE ? "RUNNING" : (c.beaten ? "BEATEN" : "OPEN");
            Vec3 sc = c.state == CS_ACTIVE ? accent : (c.beaten ? green : dim);
            font.draw(lb, st, x + w - font.textWidth(st, 1.8f * u), y + 2 * u, 1.8f * u, sc);
            y += rowH;
        }
        if (ui.scroll > 0) font.draw(lb, "...", x + w / 2, H * 0.14f + 40 * u, 2.f * u, dim);
        if (ui.scroll + UiState::ROWS < n) font.draw(lb, "...", x + w / 2, y - 6 * u, 2.f * u, dim);
        lb.line({x, y + 4 * u, 0}, {x + w, y + 4 * u, 0}, dim, 0.7f);
        if (ui.sel >= 0 && ui.sel < n) {
            int i = ui.order[ui.sel];
            font.draw(lb, cs.goalText(i), x, y + 16 * u, 2.0f * u, white);
            if (cs.list[i].bestValue > 0) {
                std::string best = "BEST  " + cs.progressText(i, cs.list[i].bestValue);
                font.draw(lb, best, x, y + 38 * u, 1.7f * u, dim);
            }
        }
        const char* keys = cs.running()
            ? "UP/DOWN SELECT   ENTER / A START   ESC / B ABORT RUNNING CHALLENGE   TAB / BACK CLOSE"
            : "UP/DOWN SELECT   ENTER / A START   ESC / B OR TAB / BACK CLOSE";
        font.draw(lb, keys, W / 2 - font.textWidth(keys, 1.6f * u) / 2, H - 50 * u, 1.6f * u, dim);
    }

    void drawPause(LineBatch& lb, const Game& g, const UiState& ui, int W, int H, float u,
                   const Vec3& white, const Vec3& dim, const Vec3& accent) {
        fillRect(lb, 0, 0, (float)W, (float)H, {0.02f, 0.02f, 0.03f}, 0.6f, 2.f);
        const char* t = "PAUSED";
        font.drawBold(lb, t, W / 2 - font.textWidth(t, 6.f * u) / 2, H * 0.25f, 6.f * u, accent);
        std::vector<int> items = UiState::pauseItems(g);
        float y = H * 0.25f + 80 * u;
        for (int r = 0; r < (int)items.size(); r++) {
            const char* n = UiState::pauseName(items[r]);
            bool s = r == ui.sel;
            float sz = (s ? 3.4f : 3.0f) * u;
            float tw = font.textWidth(n, sz);
            if (s) {
                fillRect(lb, W / 2 - 160 * u, y - 6 * u, W / 2 + 160 * u, y + sz * 6 + 6 * u, accent, 0.18f, 2.f);
                font.drawBold(lb, n, W / 2 - tw / 2, y, sz, accent);
            } else {
                font.draw(lb, n, W / 2 - tw / 2, y, sz, white);
            }
            y += 44 * u;
        }
        char b[64];
        snprintf(b, sizeof b, "TOTAL %d   BEST SLAM %d   CHALLENGES %d/%d", g.s.totalScore, g.s.bestSlam,
                 g.challenges.doneCount(), (int)g.challenges.list.size());
        font.draw(lb, b, W / 2 - font.textWidth(b, 1.8f * u) / 2, y + 20 * u, 1.8f * u, dim);
        const char* keys = "UP/DOWN SELECT   ENTER / A CONFIRM   ESC / P / START / B RESUME";
        font.draw(lb, keys, W / 2 - font.textWidth(keys, 1.6f * u) / 2, H - 50 * u, 1.6f * u, dim);
    }

    // Control reference for keyboard, mouse and gamepad.
    void drawHelp(LineBatch& lb, int W, int H, float u,
                  const Vec3& white, const Vec3& dim, const Vec3& accent) {
        fillRect(lb, 0, 0, (float)W, (float)H, {0.02f, 0.02f, 0.03f}, 0.7f, 2.f);
        const char* t = "CONTROLS";
        font.drawBold(lb, t, W / 2 - font.textWidth(t, 4.4f * u) / 2, H * 0.08f, 4.4f * u, accent);
        static const char* kb[][2] = {
            {"W / S", "PUSH / BRAKE"},          {"A / D", "CARVE, SPIN IN THE AIR"},
            {"ARROWS", "STICK-FLICK"},          {"SHIFT+DOWN / UP", "MANUAL / NOSE MANUAL"},
            {"S + A / D", "POWERSLIDE"},        {"SPACE", "QUICK POP, LEAVE GRIND"},
            {"CTRL / C", "HOLD AND RELEASE: OLLIE"}, {"Q / E", "GRAB FRONT / BACK HAND"},
            {"F / G", "NOSEGRAB / TAILGRAB"},   {"M / T", "SET / GO TO MARKER"},
            {"N", "NEXT SPOT"},                 {"TAB", "SPOT CHALLENGES"},
            {"B", "SPOT BUILDER"},              {"R", "REPLAY EDITOR"},
            {"ESC / P", "PAUSE"},               {"K", "SOUND ON / OFF"},
            {"H", "GRAPHICS + FLICK SHEET"},    {"F1 - F4", "SHADOWS BLOOM FXAA BLUR"},
        };
        static const char* pad[][2] = {
            {"LEFT STICK", "CARVE, SPIN, GRAB VARIANT"}, {"RIGHT STICK", "STICK-FLICK"},
            {"A / X", "PUSH"},                  {"B", "BRAKE, B + STICK POWERSLIDE"},
            {"LT / RT", "GRAB FRONT / BACK HAND"}, {"Y", "GO TO MARKER"},
            {"DPAD DOWN", "SET MARKER"},        {"DPAD RIGHT", "NEXT SPOT"},
            {"BACK", "SPOT CHALLENGES"},        {"START", "PAUSE"},
            {"DPAD LEFT", "SPOT BUILDER"},      {"LB", "REPLAY EDITOR"},
            {"MENUS", "DPAD MOVE  A OK  B BACK"},
        };
        static const char* mouse[][2] = {
            {"HOLD RMB + MOVE", "VIRTUAL RIGHT STICK"}, {"PULL TOWARD YOU", "STICK BACK"},
        };
        float x1 = W / 2 - 400 * u, x2 = W / 2 + 20 * u, y = H * 0.08f + 50 * u, ls = 22 * u;
        float yk = y, yp = y;
        font.drawBold(lb, "KEYBOARD", x1, yk, 2.4f * u, accent); yk += ls * 1.3f;
        for (auto& r : kb) {
            font.draw(lb, r[0], x1, yk, 1.6f * u, white);
            font.draw(lb, r[1], x1 + 150 * u, yk, 1.6f * u, dim);
            yk += ls;
        }
        font.drawBold(lb, "GAMEPAD", x2, yp, 2.4f * u, accent); yp += ls * 1.3f;
        for (auto& r : pad) {
            font.draw(lb, r[0], x2, yp, 1.6f * u, white);
            font.draw(lb, r[1], x2 + 150 * u, yp, 1.6f * u, dim);
            yp += ls;
        }
        yp += ls * 0.6f;
        font.drawBold(lb, "MOUSE", x2, yp, 2.4f * u, accent); yp += ls * 1.3f;
        for (auto& r : mouse) {
            font.draw(lb, r[0], x2, yp, 1.6f * u, white);
            font.draw(lb, r[1], x2 + 150 * u, yp, 1.6f * u, dim);
            yp += ls;
        }
        const char* keys = "ESC / B / ENTER BACK";
        font.draw(lb, keys, W / 2 - font.textWidth(keys, 1.6f * u) / 2, H - 40 * u, 1.6f * u, dim);
    }

    // SPOT BUILDER panel (top-left): object, count, rotation, live placement check,
    // result of the last action and the keys.
    void drawBuilder(LineBatch& lb, const Game& g, int W, int H, float u,
                     const Vec3& white, const Vec3& dim, const Vec3& accent) {
        const Vec3 green{0.35f, 0.95f, 0.45f}, red{1, 0.3f, 0.2f};
        char b[96];
        float x = 18 * u, y = 74 * u, w = 330 * u, h = 112 * u;
        fillRect(lb, x - 6 * u, y - 8 * u, x + w, y + h, {0.04f, 0.04f, 0.05f}, 0.5f, 2.f);
        lb.line({x - 6 * u, y - 8 * u, 0}, {x - 6 * u, y + h, 0}, accent, 1.f);
        font.draw(lb, "SPOT BUILDER", x, y, 1.5f * u, dim);
        DropObject c = g.buildCandidate();
        font.drawBold(lb, dropDef(c.type).name, x, y + 14 * u, 2.6f * u, accent);
        snprintf(b, sizeof b, "%d/%d", (int)g.drops.size(), MAX_DROPS);
        font.drawBold(lb, b, x + w - 10 * u - font.textWidth(b, 2.6f * u), y + 14 * u, 2.6f * u, white);
        snprintf(b, sizeof b, "FACING %d DEG", c.rot * 90);
        font.draw(lb, b, x, y + 40 * u, 1.6f * u, dim);
        const char* why = g.buildProblem();
        font.drawBold(lb, why ? why : "READY TO PLACE", x, y + 58 * u, 2.0f * u, why ? red : green);
        if (g.buildMsg[0]) font.draw(lb, g.buildMsg, x, y + 80 * u, 1.7f * u, white);
        const char* kb = "LEFT/RIGHT OBJECT  R ROTATE  ENTER PLACE  BACKSPACE UNDO  DEL/X TWICE CLEAR  A/D AIM  W/S DISTANCE  B/ESC DONE";
        const char* pad = "LB/RB OBJECT  Y ROTATE  A PLACE  X UNDO  BACK TWICE CLEAR  LEFT STICK AIM  B DONE";
        font.draw(lb, kb, W / 2 - font.textWidth(kb, 1.6f * u) / 2, H - 62 * u, 1.6f * u, dim);
        font.draw(lb, pad, W / 2 - font.textWidth(pad, 1.6f * u) / 2, H - 44 * u, 1.6f * u, dim);
    }

    // REPLAY EDITOR: title and camera top-left, trick label of the frame bottom-left,
    // timeline with the playhead (slow motion stretches marked) and the keys at the bottom.
    void drawReplay(LineBatch& lb, const Game& g, const UiState& ui, int W, int H, float u,
                    const Vec3& white, const Vec3& dim, const Vec3& accent) {
        const ReplayBuffer& r = g.replay;
        char b[96];
        // letterbox bars: the replay looks like a clip
        fillRect(lb, 0, 0, (float)W, 30 * u, {0, 0, 0}, 0.85f, 2.f);
        fillRect(lb, 0, H - 112 * u, (float)W, (float)H, {0, 0, 0}, 0.7f, 2.f);
        font.drawBold(lb, "REPLAY EDITOR", 18 * u, 46 * u, 3.0f * u, accent);
        snprintf(b, sizeof b, "CAM  %s", replayCamName(ui.replayCam));
        font.draw(lb, b, 18 * u, 74 * u, 2.0f * u, white);
        const char* st = g.replayPaused ? "PAUSED" : "PLAYING";
        font.drawBold(lb, st, W - 18 * u - font.textWidth(st, 2.6f * u), 46 * u, 2.6f * u,
                      g.replayPaused ? dim : accent);
        snprintf(b, sizeof b, "SPEED %gX", g.replaySpeed());
        font.draw(lb, b, W - 18 * u - font.textWidth(b, 2.0f * u), 74 * u, 2.0f * u, white);
        if (g.replayCur.timeScale < 0.98f)
            font.draw(lb, "SLOW-MO", W / 2 - font.textWidth("SLOW-MO", 2.2f * u) / 2, 46 * u, 2.2f * u, accent);
        if (g.replayCur.label[0])
            font.drawBold(lb, g.replayCur.label, 18 * u, H - 150 * u, 3.4f * u, white);
        // timeline
        float x0 = 60 * u, x1 = W - 60 * u, y = H - 92 * u, h = 10 * u;
        float t0 = r.startTime(), len = std::max(r.duration(), 1e-3f);
        frameRect(lb, x0, y, x1, y + h, dim, 0.9f);
        float k = clampf((g.replayT - t0) / len, 0.f, 1.f);
        fillRect(lb, x0, y + 2 * u, x0 + (x1 - x0) * k, y + h - 2 * u, accent, 0.75f, 1.5f);
        for (int i = 0; i < r.size(); i += 6) {           // slow motion stretches
            const ReplayFrame& f = r.at(i);
            if (f.timeScale >= 0.98f) continue;
            float fx = x0 + (x1 - x0) * (f.t - t0) / len;
            lb.line({fx, y + h + 2 * u, 0}, {fx, y + h + 6 * u, 0}, {0.45f, 0.75f, 1.f}, 0.9f);
        }
        for (int i = 1; i < r.size(); i++) {               // cuts (Spot Builder sessions)
            const ReplayFrame& f = r.at(i);
            if (!f.cut) continue;
            float fx = x0 + (x1 - x0) * (f.t - t0) / len;
            lb.line({fx, y - 4 * u, 0}, {fx, y + h + 4 * u, 0}, {1.f, 0.55f, 0.2f}, 1.f);
        }
        float px = x0 + (x1 - x0) * k;
        lb.line({px, y - 6 * u, 0}, {px, y + h + 6 * u, 0}, white, 1.f);
        lb.line({px - 5 * u, y - 10 * u, 0}, {px + 5 * u, y - 10 * u, 0}, white, 1.f);
        lb.line({px - 5 * u, y - 10 * u, 0}, {px, y - 5 * u, 0}, white, 1.f);
        lb.line({px + 5 * u, y - 10 * u, 0}, {px, y - 5 * u, 0}, white, 1.f);
        snprintf(b, sizeof b, "%.1f / %.1f S", g.replayT - t0, r.duration());
        font.draw(lb, b, x0, y + 18 * u, 1.8f * u, white);
        const char* kb = "SPACE PLAY/PAUSE  LEFT/RIGHT SCRUB  UP/DOWN SPEED  C CAMERA  HOME START  R/ESC BACK";
        const char* pad = "A PLAY/PAUSE  LEFT STICK SCRUB  DPAD UP/DOWN SPEED  Y CAMERA  X START  B BACK";
        font.draw(lb, kb, W / 2 - font.textWidth(kb, 1.6f * u) / 2, H - 44 * u, 1.6f * u, dim);
        font.draw(lb, pad, W / 2 - font.textWidth(pad, 1.6f * u) / 2, H - 24 * u, 1.6f * u, dim);
    }

    void draw(LineBatch& lb, const Game& g, int W, int H, const GfxSettings& gfx, const UiState& ui) {
        const Skater& s = g.s;
        float u = H / 540.f; // ui scale unit
        Vec3 white{0.95f, 0.95f, 0.92f};
        Vec3 dim{0.6f, 0.62f, 0.65f};
        Vec3 accent{1.0f, 0.55f, 0.15f};
        if (ui.mode == UI_REPLAY) {           // the normal HUD is hidden in the replay
            drawReplay(lb, g, ui, W, H, u, white, dim, accent);
            return;
        }
        float z = 0;
        char buf[64];

        // ---- trick feed bottom-left: current trick pops in, the line's earlier tricks
        // stack above it and fade out upward ----
        float tx = 18 * u, ty = H - 92 * u;
        if (!s.trickName.empty()) {
            float age = 2.2f - s.trickT;                       // seconds since the popup started
            float pop = 1.f + 0.35f * std::exp(-age * 9.f);    // overshoot, settles to 1
            float fade = clampf(s.trickT / 0.5f, 0.f, 1.f);
            float sz = 3.4f * u * pop;
            float tw = font.textWidth(s.trickName, sz);
            lb.line({tx, ty + 26 * u, z}, {tx + tw, ty + 26 * u, z}, accent, 0.8f * fade);
            lb.line({tx, ty + 28 * u, z}, {tx + tw * 0.6f, ty + 28 * u, z}, accent, 0.5f * fade);
            font.drawBold(lb, s.trickName, tx, ty - (pop - 1.f) * 14 * u, sz, white, fade);
        }
        if ((s.lineScore > 0 || !s.trickName.empty()) && s.comboLog.size() > 1) {
            float ly = ty - 24 * u;
            for (int i = (int)s.comboLog.size() - 2; i >= 0; i--) {   // newest is the popup itself
                int up = (int)s.comboLog.size() - 2 - i;
                float a = 0.9f - 0.18f * (float)up;
                font.draw(lb, s.comboLog[i], tx, ly, (2.0f - 0.1f * up) * u, dim, a);
                ly -= 19 * u;
            }
        }
        // ---- line score x multiplier with the combo timer, bottom-centre ----
        if (s.lineScore > 0) {
            snprintf(buf, sizeof buf, "%d", s.lineScore);
            std::string m = "X" + std::to_string(s.mult);
            float sw = font.textWidth(buf, 3.2f * u), mw = font.textWidth(m, 2.6f * u);
            float total = sw + 14 * u + mw, lx = W / 2 - total / 2, ly = H - 118 * u;
            font.drawBold(lb, buf, lx, ly, 3.2f * u, white);
            font.drawBold(lb, m, lx + sw + 14 * u, ly + 4 * u, 2.6f * u, accent);
            float bw = 200 * u, bx = W / 2 - bw / 2, by = ly + 26 * u;
            float k = clampf(s.comboT / 3.0f, 0.f, 1.f);
            Vec3 bc = k < 0.25f ? Vec3{1, 0.3f, 0.2f} : accent;
            frameRect(lb, bx, by, bx + bw, by + 5 * u, dim, 0.5f);
            fillRect(lb, W / 2 - bw * k / 2, by, W / 2 + bw * k / 2, by + 5 * u, bc, 0.9f, 1.f);
        }
        // ---- total score top-left ----
        snprintf(buf, sizeof buf, "TOTAL %d", s.totalScore + s.lineScore);
        font.draw(lb, buf, 18 * u, 20 * u, 2.6f * u, dim);
        if (s.bestSlam > 0) {
            snprintf(buf, sizeof buf, "BEST SLAM %d", s.bestSlam);
            font.draw(lb, buf, 18 * u, 46 * u, 2.0f * u, dim, 0.8f);
        }

        // ---- speedometer bottom-right ----
        float kph = s.speed * 3.6f;
        snprintf(buf, sizeof buf, "%d KM/H", (int)(kph + 0.5f));
        float sw = font.textWidth(buf, 2.6f * u);
        font.draw(lb, buf, W - 20 * u - sw, H - 40 * u, 2.6f * u, white);
        float bw = 150 * u, bx = W - 20 * u - bw, by = H - 60 * u;
        lb.line({bx, by, z}, {bx + bw, by, z}, dim, 0.8f);
        lb.line({bx, by + 8 * u, z}, {bx + bw, by + 8 * u, z}, dim, 0.8f);
        float fill = clampf(s.speed / 25.f, 0, 1) * bw;
        lb.line({bx, by, z}, {bx + fill, by, z}, accent, 0.9f);
        lb.line({bx, by + 8 * u, z}, {bx + fill, by + 8 * u, z}, accent, 0.9f);
        lb.line({bx + fill, by, z}, {bx + fill, by + 8 * u, z}, accent, 0.9f);
        if (s.state == S_AIR && s.airTime > 0.45f) {
            snprintf(buf, sizeof buf, "AIR %.1f", s.airTime);
            float aw = font.textWidth(buf, 2.4f * u);
            font.draw(lb, buf, W - 20 * u - aw, H - 80 * u, 2.4f * u, white);
        }
        if (ui.muted) {
            const char* m = "SOUND OFF (K)";
            font.draw(lb, m, W - 20 * u - font.textWidth(m, 1.6f * u), H - 98 * u, 1.6f * u, dim, 0.8f);
        }
        // ---- slow motion marker ----
        if (g.timeScale < 0.98f) {
            const char* sm = "SLOW-MO";
            float k = clampf((1.f - g.timeScale) / 0.55f, 0.f, 1.f);
            font.draw(lb, sm, W / 2 - font.textWidth(sm, 2.2f * u) / 2, 26 * u, 2.2f * u, accent, k);
        }
        // ---- balance meters: horizontal on grinds, vertical in manuals ----
        Vec3 mc = std::abs(s.balance) > 0.6f ? Vec3{1, 0.25f, 0.2f} : accent;
        if (s.state == S_GRIND) {
            float mw = 160 * u, mx = W / 2 - mw / 2, my = H * 0.62f;
            frameRect(lb, mx, my, mx + mw, my + 10 * u, dim, 0.9f);
            lb.line({W / 2.f, my - 3 * u, z}, {W / 2.f, my + 13 * u, z}, dim, 0.6f);
            float c = mx + mw / 2 + s.balance * mw / 2;
            fillRect(lb, c - 4 * u, my - 2 * u, c + 4 * u, my + 12 * u, mc, 1.f, 1.5f);
        } else if (s.state == S_MANUAL) {
            float mh = 120 * u, mx = W / 2 + 90 * u, my = H * 0.42f;
            frameRect(lb, mx, my, mx + 10 * u, my + mh, dim, 0.9f);
            lb.line({mx - 3 * u, my + mh / 2, z}, {mx + 13 * u, my + mh / 2, z}, dim, 0.6f);
            float c = my + mh / 2 - s.balance * mh / 2;      // tipping back moves the marker up
            fillRect(lb, mx - 2 * u, c - 4 * u, mx + 12 * u, c + 4 * u, mc, 1.f, 1.5f);
        }
        // ---- SLAM SCORE panel: banner, live points, bail text and the hit body parts ----
        if (s.state == S_BAIL) {
            float py0 = H * 0.30f;
            fillRect(lb, W / 2 - 220 * u, py0 - 14 * u, W / 2 + 220 * u,
                     py0 + 132 * u + 20 * u * (float)s.slamParts.size(), {0.04f, 0.02f, 0.02f}, 0.45f, 2.f);
            const char* t = "SLAM SCORE";
            float tw = font.textWidth(t, 6.4f * u);
            font.drawBold(lb, t, W / 2 - tw / 2, py0, 6.4f * u, {1, 0.3f, 0.2f});
            snprintf(buf, sizeof buf, "%d", s.slamScore);
            float nw = font.textWidth(buf, 4.4f * u);
            font.drawBold(lb, buf, W / 2 - nw / 2, py0 + 50 * u, 4.4f * u, accent);
            float bw2 = font.textWidth(s.bailText, 3.2f * u);
            font.draw(lb, s.bailText, W / 2 - bw2 / 2, py0 + 92 * u, 3.2f * u, white);
            float py = py0 + 124 * u;
            for (auto& p : s.slamParts) {
                float pw = font.textWidth(p, 2.0f * u);
                font.draw(lb, p, W / 2 - pw / 2, py, 2.0f * u, dim);
                py += 20 * u;
            }
        }
        if (ui.mode == UI_BUILD) drawBuilder(lb, g, W, H, u, white, dim, accent);
        else drawChallenge(lb, g, W, H, u, white, dim, accent);
        drawMinimap(lb, g, W, u, white, dim, accent);

        // controls hint (small, bottom-center; the builder panel shows its own keys)
        const char* hint = "W PUSH  S BRAKE  A/D CARVE+SPIN  ARROWS OR RMB+MOUSE STICK-FLICK  SPACE POP  Q/E GRAB  M/T MARKER  N NEXT SPOT  B BUILDER  R REPLAY  TAB CHALLENGES  ESC PAUSE  K SOUND  H GRAPHICS";
        if (ui.mode != UI_BUILD)
            font.draw(lb, hint, W / 2 - font.textWidth(hint, 1.6f * u) / 2, H - 22 * u, 1.6f * u, dim, 0.75f);

        // graphics settings overlay
        if (gfx.showHelp && ui.mode == UI_PLAY) {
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
        // overlays on top of everything
        if (ui.mode == UI_SESSION) drawSession(lb, g, ui, W, H, u, white, dim, accent);
        else if (ui.mode == UI_PAUSE) drawPause(lb, g, ui, W, H, u, white, dim, accent);
        else if (ui.mode == UI_HELP) drawHelp(lb, W, H, u, white, dim, accent);
    }
};
