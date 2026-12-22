// Headless test of the mouse gesture recognizer: plays hand-like mouse strokes at several frame
// rates and checks which trick comes out. No window, no GL.
//   g++ -std=c++17 -Isrc $(sdl2-config --cflags) tests/flick_test.cpp src/flick_input.cpp -o flick_test
#include "flick_input.h"
#include <cstdio>
#include <vector>

namespace {
// Pixels at sensitivity 1 (+y = away from the player), duration. With arc != 0 the hand instead
// circles from the tail around the rim by that many degrees.
struct Stroke { float dx, dy, ms, arc = 0.0f; };

constexpr float kUnitsPerPixel = 1.0f / 210.0f;

struct Outcome { FlickResult flick; int fired = 0; float maxCrouch = 0.0f; int manual = 0; };

Outcome play(const std::vector<Stroke>& strokes, float fps, float mouseHz, FlickContext ctx, unsigned seed) {
    FlickInput f;
    f.reset();
    Outcome out;
    const float frame = 1.0f / fps;
    float total = 0.0f;
    for (const Stroke& s : strokes) total += s.ms * 0.001f;
    float t = 0.0f, emitted = 0.0f;
    size_t idx = 0;
    float inStroke = 0.0f;
    Vec2 doneInStroke{0, 0};
    unsigned rng = seed;
    auto jitter = [&] { return (randf(rng) - 0.5f) * 1.6f; };
    while (t < total + 0.25f) {
        InputState in;
        in.mouseFlickHeld = true;
        t += frame;
        while (emitted + 1.0f / mouseHz <= t) {
            emitted += 1.0f / mouseHz;
            if (idx >= strokes.size()) continue;
            const Stroke& s = strokes[idx];
            inStroke += 1.0f / mouseHz;
            const float u = clampf(inStroke / (s.ms * 0.001f), 0.0f, 1.0f);
            const float ease = u * u * (3.0f - 2.0f * u); // hands accelerate and brake
            Vec2 want{s.dx * ease, s.dy * ease};
            if (s.arc != 0.0f) {
                const float a = s.arc * DEG2RAD * ease;
                want = {std::sin(a) * 225.0f, (1.0f - std::cos(a)) * 225.0f};
            }
            Vec2 d = want - doneInStroke;
            doneInStroke = want;
            if (s.dx != 0.0f || s.dy != 0.0f || s.arc != 0.0f) { d.x += jitter(); d.y += jitter(); }
            if (d.len2() > 0.0f) in.addMouseSample(d * kUnitsPerPixel);
            if (u >= 1.0f) { idx++; inStroke = 0.0f; doneInStroke = {0, 0}; }
        }
        f.update(in, frame, ctx);
        out.maxCrouch = std::max(out.maxCrouch, f.crouchLoad());
        if (f.manualIntent() != 0) out.manual = f.manualIntent();
        FlickResult r = f.take();
        if (r.triggered) { if (out.fired == 0) out.flick = r; out.fired++; }
    }
    return out;
}

const char* name(FlipKind k) {
    static const char* n[] = {"none","ollie","nollie","kickflip","heelflip","fs shuvit","bs shuvit","360 shuvit",
        "varial kick","varial heel","360 flip","laser flip","hardflip","inward heel","double kick","double heel",
        "360 hardflip","360 inward","impossible","late kick","late heel","fingerflip","underflip"};
    return n[(int)k];
}
int g_fail = 0, g_total = 0;

void expect(const char* label, const std::vector<Stroke>& s, FlipKind want, FlickContext ctx = {}, int wantFires = 1) {
    for (float fps : {30.0f, 60.0f, 144.0f, 240.0f}) for (float hz : {125.0f, 1000.0f}) for (unsigned seed : {1u, 77u, 901u}) {
        Outcome o = play(s, fps, hz, ctx, seed);
        g_total++;
        const FlipKind got = o.fired ? o.flick.flip : FLIP_NONE;
        if (got != want || (wantFires >= 0 && o.fired != wantFires)) {
            g_fail++;
            std::printf("FAIL %-28s %3.0f fps %4.0f Hz: want %s x%d, got %s x%d\n", label, fps, hz, name(want), wantFires, name(got), o.fired);
        }
    }
}
} // namespace

int main() {
    const Stroke pull{0, -230, 130}, rest{0, 0, 110};
    expect("ollie",           {pull, rest, {0, 260, 90}}, FLIP_OLLIE);
    expect("ollie, sloppy",   {pull, rest, {35, 260, 90}}, FLIP_OLLIE);
    expect("ollie, no pause", {{0, -260, 110}, {0, 280, 90}}, FLIP_OLLIE);
    expect("kickflip",        {pull, rest, {-150, 240, 90}}, FLIP_KICKFLIP);
    expect("heelflip",        {pull, rest, {150, 240, 90}}, FLIP_HEELFLIP);
    expect("kickflip, slow",  {pull, rest, {-150, 240, 150}}, FLIP_KICKFLIP);
    expect("bs shuvit",       {pull, {120, 0, 90}, {0, 250, 90}}, FLIP_BS_SHUVIT);
    expect("fs shuvit",       {pull, {-120, 0, 90}, {0, 250, 90}}, FLIP_FS_SHUVIT);
    expect("varial kickflip", {pull, {120, 0, 90}, {-220, 230, 100}}, FLIP_VARIAL_KICK);
    expect("varial heelflip", {pull, {-120, 0, 90}, {220, 230, 100}}, FLIP_VARIAL_HEEL);
    expect("360 flip",        {pull, {330, 60, 130}, {-330, 200, 100}}, FLIP_TRE_FLIP);
    expect("laser flip",      {pull, {-330, 60, 130}, {330, 200, 100}}, FLIP_LASER_FLIP);
    expect("hardflip",        {pull, {-130, 0, 90}, {-130, 240, 90}}, FLIP_HARDFLIP);
    expect("inward heelflip", {pull, {130, 0, 90}, {130, 240, 90}}, FLIP_INWARD_HEEL);
    expect("nollie",          {{0, 230, 130}, rest, {0, -260, 90}}, FLIP_NOLLIE);
    expect("nollie kickflip", {{0, 230, 130}, rest, {-150, -240, 90}}, FLIP_KICKFLIP);
    // Half circle around the rim
    expect("impossible",      {pull, {0, 0, 200, 170}}, FLIP_IMPOSSIBLE);
    expect("360 flip, curved", {pull, {0, 0, 130, 80}, {-330, 180, 100}}, FLIP_TRE_FLIP);
    expect("laser, curved",    {pull, {0, 0, 130, -80}, {330, 180, 100}}, FLIP_LASER_FLIP);
    FlickContext sw; sw.mirrored = true;
    expect("goofy kickflip",  {pull, rest, {150, 240, 90}}, FLIP_KICKFLIP, sw);

    // A long follow-through and moving the hand back must not pop a second time
    expect("follow-through",  {pull, rest, {-220, 420, 130}, {0, 0, 60}, {120, -330, 260}}, FLIP_KICKFLIP);
    // Crouching and slowly standing up again is not a trick
    expect("stand up slowly", {pull, rest, {0, 230, 700}}, FLIP_NONE, {}, 0);
    expect("hand drift",      {{40, 30, 400}, {-50, 20, 400}, {20, -45, 400}}, FLIP_NONE, {}, 0);

    FlickContext air; air.airborne = true;
    expect("late kickflip",   {{0, 0, 150}, {-230, 20, 80}}, FLIP_LATE_KICK, air);
    expect("late heelflip",   {{0, 0, 150}, {230, 20, 80}}, FLIP_LATE_HEEL, air);
    FlickContext grab = air; grab.grabbing = true;
    expect("grab tweak",      {{0, 0, 80}, {-180, -60, 320}}, FLIP_NONE, grab, 0);

    // A held half pull while rolling is a manual, and stays one while the hand rests
    FlickContext roll; roll.canManual = true;
    for (float fps : {30.0f, 60.0f, 144.0f}) {
        Outcome o = play({{0, -80, 260}, {0, 0, 900}}, fps, 500.0f, roll, 5u);
        g_total++;
        if (o.manual != 1 || o.fired) { g_fail++; std::printf("FAIL manual at %.0f fps (intent %d)\n", fps, o.manual); }
    }
    std::printf("%d / %d gesture checks passed\n", g_total - g_fail, g_total);
    return g_fail ? 1 : 0;
}
