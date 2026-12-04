// Halvern Bay layout: every collision object (height fields, solid boxes, grind
// edges), all scenery props and the session spots. No GL calls, so the tests can
// call World::buildCollision() directly. Meshes are built from this data in world.cpp.
//
// Map (x east, z south, north = -z), spots in brackets:
//   north  : building row, skatepark band (pyramid, quarter, euro gap, spine), hill
//   centre : downtown plaza (stairs, hubbas, gap, manual pad), bowl, pool, funbox
//   west   : rooftop podium, parking lot
//   south  : main street with kerb cuts, boardwalk with rails and sea wall
//   east   : mega ramp, graffiti wall, Floodway Ditch, Kicker Wall
//   north centre: Backlot DIY (wooden quarter, kinked rail, bank to wall)
#include "world.h"
#include "world_fields.h"
#include <cmath>
#include <algorithm>

namespace {

struct L {
    World& w;
    explicit L(World& ww) : w(ww) {}

    void hf(float x0, float z0, float x1, float z1, int type, float p0, float p1) {
        g_fields.push_back({x0, z0, x1, z1, type, p0, p1});
    }
    void solid(float x0, float y0, float z0, float x1, float y1, float z1) {
        w.solids.push_back({{x0, y0, z0}, {x1, y1, z1}});
    }
    void edge(float x0, float y0, float z0, float x1, float y1, float z1, bool rail) {
        w.edges.push_back({{x0, y0, z0}, {x1, y1, z1}, rail});
    }
    void ledgeEdges(float x0, float z0, float x1, float z1, float y) {
        edge(x0, y, z0, x1, y, z0, false);
        edge(x0, y, z1, x1, y, z1, false);
        edge(x0, y, z0, x0, y, z1, false);
        edge(x1, y, z0, x1, y, z1, false);
    }
    // solid box with grindable top edges
    void ledgeBox(float x0, float z0, float x1, float z1, float h) {
        solid(x0, 0, z0, x1, h, z1);
        ledgeEdges(x0, z0, x1, z1, h);
    }
    Prop& prop(int type, float x, float z, float hx, float hy, float hz) {
        w.props.push_back({type, {x, 0, z}, {hx, hy, hz}, 2, 0, (unsigned)(w.props.size() * 977u + 13u)});
        return w.props.back();
    }
    void spot(const char* n, float x, float y, float z, float yaw) { w.spots.push_back({n, {x, y, z}, yaw}); }

    void bench(float x, float z, bool alongX) {
        float hx = alongX ? 1.1f : 0.4f, hz = alongX ? 0.4f : 1.1f;
        prop(P_BENCH, x, z, hx, 0.21f, hz);
        ledgeBox(x - hx, z - hz, x + hx, z + hz, 0.42f);
    }
    void lamp(float x, float z) {
        prop(P_LAMP, x, z, 0.15f, 4.6f, 0.15f);
        solid(x - 0.15f, 0, z - 0.15f, x + 0.15f, 4.6f, z + 0.15f);
    }
    void trash(float x, float z) {
        prop(P_TRASH, x, z, 0.3f, 0.5f, 0.3f);
        solid(x - 0.3f, 0, z - 0.3f, x + 0.3f, 0.9f, z + 0.3f);
    }
    void bollard(float x, float z) {
        prop(P_BOLLARD, x, z, 0.12f, 0.45f, 0.12f);
        solid(x - 0.15f, 0, z - 0.15f, x + 0.15f, 0.9f, z + 0.15f);
    }
    void hydrant(float x, float z) {
        prop(P_HYDRANT, x, z, 0.2f, 0.35f, 0.2f);
        solid(x - 0.2f, 0, z - 0.2f, x + 0.2f, 0.7f, z + 0.2f);
    }
    void dumpster(float x, float z, bool alongX) {
        float hx = alongX ? 1.3f : 0.7f, hz = alongX ? 0.7f : 1.3f;
        prop(P_DUMPSTER, x, z, hx, 0.75f, hz);
        solid(x - hx, 0, z - hz, x + hx, 1.5f, z + hz);
    }
    void car(float x, float z, int style) {
        prop(P_CAR, x, z, 2.2f, 0.7f, 0.9f).style = style;
        solid(x - 2.2f, 0, z - 0.9f, x + 2.2f, 1.35f, z + 0.9f);
    }
    void tree(float x, float z) {
        prop(P_TREE, x, z, 0.3f, 3.5f, 0.3f);
        solid(x - 0.3f, 0, z - 0.3f, x + 0.3f, 3.f, z + 0.3f);
    }
    void planter(float x, float z, bool alongX) {
        float hx = alongX ? 1.0f : 0.6f, hz = alongX ? 0.6f : 1.0f;
        prop(P_PLANTER, x, z, hx, 0.25f, hz);
        ledgeBox(x - hx, z - hz, x + hx, z + hz, 0.5f);
    }
    void billboard(float x, float z, int style) {
        prop(P_BILLBOARD, x, z, 3.2f, 5.f, 0.2f).style = style;
        solid(x - 0.25f, 0, z - 0.25f, x + 0.25f, 5.f, z + 0.25f);
    }
    void fenceX(float x0, float x1, float z, float h) {   // fence along x
        prop(P_FENCE, (x0 + x1) / 2, z, (x1 - x0) / 2, h / 2, 0.06f);
        solid(x0, 0, z - 0.06f, x1, h, z + 0.06f);
    }
    void fenceZ(float x, float z0, float z1, float h) {   // fence along z
        prop(P_FENCE, x, (z0 + z1) / 2, 0.06f, h / 2, (z1 - z0) / 2);
        solid(x - 0.06f, 0, z0, x + 0.06f, h, z1);
    }
    void building(float cx, float cz, float hx, float hy, float hz, int face, int style) {
        Prop& p = prop(P_BUILDING, cx, cz, hx, hy, hz);
        p.face = face; p.style = style;
        solid(cx - hx, 0, cz - hz, cx + hx, hy * 2, cz + hz);
    }
};

// Building rows: deterministic widths and heights from a seed.
void buildingRow(L& l, bool alongX, float start, float end, float fixedC, float depthHalf,
                 int face, unsigned seed) {
    float pos = start;
    int n = 0;
    while (pos < end - 6.f) {
        float wdt = 10.f + std::floor(randf(seed) * 7.f);          // 10..16 m
        if (pos + wdt > end) wdt = end - pos;
        float hy = 7.f + std::floor(randf(seed) * 9.f);            // half height 7..15
        int style = n++ % 3;
        float c = pos + wdt / 2;
        if (alongX) l.building(c, fixedC, wdt / 2, hy, depthHalf, face, style);
        else        l.building(fixedC, c, depthHalf, hy, wdt / 2, face, style);
        pos += wdt;
    }
}

} // namespace

void World::buildCollision() {
    g_fields.clear();
    solids.clear();
    edges.clear();
    props.clear();
    spots.clear();
    walkPaths.clear();
    pigeonSpots.clear();
    L l(*this);
    const float zc = (MEGA_Z0 + MEGA_Z1) / 2;

    // ================= downtown plaza (stairs, hubbas, ledges, funbox) =================
    l.solid(PLAT_X0, 0, PLAT_Z0, PLAT_X1, PLAT_H, PLAT_Z1);                          // plateau
    for (int i = 0; i < 5; i++) {                                                    // stairs
        float zA = STAIR_Z0 + i * STAIR_D;
        l.solid(STAIR_X0, 0, zA, STAIR_X1, PLAT_H - (i + 1) * 0.25f, zA + STAIR_D);
    }
    for (int i = 0; i < 6; i++) {                                                    // hubbas
        float zA = STAIR_Z0 + i * STAIR_D, top = PLAT_H + 0.22f - i * 0.25f;
        l.solid(STAIR_X0 - 1.3f, 0, zA, STAIR_X0 - 0.05f, top, zA + STAIR_D);
        l.solid(STAIR_X1 + 0.05f, 0, zA, STAIR_X1 + 1.3f, top, zA + STAIR_D);
    }
    l.edge(18, 2.15f, -6.4f, 18, 0.85f, 4.2f, true);                                 // handrail mid
    l.edge(16.6f, 2.15f, -6.4f, 16.6f, 0.85f, 4.2f, true);                           // handrail left
    l.edge(STAIR_X0 - 0.05f, PLAT_H + 0.22f, STAIR_Z0,
           STAIR_X0 - 0.05f, PLAT_H + 0.22f - 6 * 0.25f, STAIR_Z0 + 6 * STAIR_D, false);
    l.edge(STAIR_X1 + 0.05f, PLAT_H + 0.22f, STAIR_Z0,
           STAIR_X1 + 0.05f, PLAT_H + 0.22f - 6 * 0.25f, STAIR_Z0 + 6 * STAIR_D, false);
    l.ledgeBox(-4.5f, -4, 0, -2.2f, 0.45f);                                          // ledge 1
    l.ledgeBox(31, 6, 36.5f, 7.7f, 0.5f);                                            // ledge 2
    l.ledgeBox(-4, 12, 0, 16, 0.9f);                                                 // funbox top
    l.hf(-6, 12, -4, 16, 1, 0.0f, 0.9f);                                             // funbox banks
    l.hf(0, 12, 2, 16, 1, 0.9f, 0.0f);
    l.solid(-30, 0, 18.4f, 30, 0.14f, 19.0f);                                        // plaza curbs
    l.solid(-30, 0, -8.6f, 10, 0.14f, -8.0f);
    l.edge(-19, 0.55f, 6, -13, 0.55f, 6, true);                                      // flatbar

    // plaza gap: long ledge deck, 8 m gap, second deck, entry and exit banks
    l.ledgeBox(16, -36, 30, -30, 1.0f);
    l.ledgeBox(38, -36, 52, -30, 1.0f);
    l.hf(10, -36, 16, -30, 1, 0.0f, 1.0f);
    l.hf(52, -36, 56, -30, 1, 1.0f, 0.0f);
    // manual pad
    l.ledgeBox(44, -6, 52, -1, 0.2f);
    // bollards along the plaza edge
    for (float z : {-14.f, -18.f, -22.f}) l.bollard(10, z);
    l.planter(26, -28, true);
    l.planter(40, -20, true);
    l.tree(40, -24);
    l.tree(-40, 10);
    l.planter(-40, 14, true);
    l.planter(-8, 36, true);
    l.tree(-8, 40);
    l.bench(-20.1f, 20, true);
    l.bench(8.1f, 30, true);
    l.ledgeBox(-49, -9, -47, -7.6f, 0.8f);                                           // barriers
    l.ledgeBox(19, 35.4f, 21, 36.8f, 0.8f);
    l.ledgeBox(-21, 37.4f, -19, 38.8f, 0.8f);

    // ================= skatepark: bowl + pool =================
    for (int k = 0; k < 2; k++) {
        float cxp = k ? POOL_X : BOWL_X, czp = k ? POOL_Z : BOWL_Z, R = k ? POOL_R : BOWL_R;
        int n = k ? 18 : 24;
        for (int i = 0; i < n; i++) {
            float a0 = i / (float)n * 6.2831853f, a1 = (i + 1) / (float)n * 6.2831853f;
            float r = R + 0.02f;
            l.edge(cxp + std::cos(a0) * r, 0.06f, czp + std::sin(a0) * r,
                   cxp + std::cos(a1) * r, 0.06f, czp + std::sin(a1) * r, true);
        }
    }

    // ================= skatepark band (north) =================
    // pyramid: four banks (two along x, two along z) around a flat top with ledges,
    // hip corners between them; the east bank runs out toward the quarter pipe
    {
        const float H = 1.0f, tx0 = -54, tx1 = -48, tz0 = -53, tz1 = -47;   // top
        const float bx0 = -58, bx1 = -44, bz0 = -56.5f, bz1 = -43.5f;     // base
        l.ledgeBox(tx0, tz0, tx1, tz1, H);
        l.hf(bx0, tz0, tx0, tz1, 1, 0.0f, H);                             // west bank
        l.hf(tx1, tz0, bx1, tz1, 1, H, 0.0f);                             // east bank
        l.hf(tx0, bz0, tx1, tz0, 3, 0.0f, H);                             // north bank
        l.hf(tx0, tz1, tx1, bz1, 3, H, 0.0f);                             // south bank
        l.hf(bx0, bz0, tx0, tz0, 6, H, 3);                                // hips: NW
        l.hf(tx1, bz0, bx1, tz0, 6, H, 2);                                //       NE
        l.hf(bx0, tz1, tx0, bz1, 6, H, 1);                                //       SW
        l.hf(tx1, tz1, bx1, bz1, 6, H, 0);                                //       SE
        l.edge(bx0, 0, bz0, tx0, H, tz0, false);                          // hip lines
        l.edge(bx1, 0, bz0, tx1, H, tz0, false);
        l.edge(bx0, 0, bz1, tx0, H, tz1, false);
        l.edge(bx1, 0, bz1, tx1, H, tz1, false);
    }
    // quarter pipe with deck and coping
    l.hf(-43, -54, -40.8f, -46, 0, -43, 2.2f);
    l.solid(-40.8f, 0, -54, -39.5f, 2.2f, -46);
    l.edge(-40.8f, 2.2f, -54, -40.8f, 2.2f, -46, true);
    // euro gap: bank up, deck, 8 m gap, deck, bank down
    l.ledgeBox(-30, -54, -24, -46, 1.1f);
    l.ledgeBox(-16, -54, -10, -46, 1.1f);
    l.hf(-34, -54, -30, -46, 1, 0.0f, 1.1f);
    l.hf(-10, -54, -6, -46, 1, 1.1f, 0.0f);
    // spine: two back to back quarters with a coping ridge
    l.hf(0, -55, 1.8f, -49, 0, 0, 1.8f);
    l.hf(1.8f, -55, 3.6f, -49, 2, 3.6f, 1.8f);
    l.edge(1.8f, 1.8f, -55, 1.8f, 1.8f, -49, true);

    // ================= mega ramp (existing) =================
    l.hf(56, MEGA_Z0, 64, MEGA_Z1, 2, 64, 8);
    l.hf(MEGA_KX0, MEGA_Z0, MEGA_KX1, MEGA_Z1, 1, 0.0f, MEGA_KH);                   // kicker
    l.hf(MEGA_LX0, MEGA_Z0, 91, MEGA_Z1, 1, MEGA_LH, 0.0f);                          // landing
    // closed backs (just under the ramp surface): no riding under kicker or landing
    l.solid(MEGA_KX1 - 0.3f, 0, MEGA_Z0, MEGA_KX1, MEGA_KH * (1 - 0.3f / (MEGA_KX1 - MEGA_KX0)) - 0.1f, MEGA_Z1);
    l.solid(MEGA_LX0, 0, MEGA_Z0, MEGA_LX0 + 0.4f, MEGA_LH * (1 - 0.4f / (91 - MEGA_LX0)) - 0.1f, MEGA_Z1);
    l.hf(91, MEGA_Z0, 98, MEGA_Z1, 0, 91, 7);
    l.solid(50, 0, MEGA_Z0, 56, 8, MEGA_Z1);
    l.solid(98, 0, MEGA_Z0, 106, 7, MEGA_Z1);

    // ================= rooftop podium =================
    l.solid(-86, 0, 0, -74, 3.0f, 14);
    l.ledgeEdges(-86, 0, -74, 14, 3.0f);
    l.hf(-74, 4, -62, 10, 1, 3.0f, 0.0f);                                            // access bank
    l.edge(-84, 3.5f, 2, -76, 3.5f, 2, true);                                        // roof rail

    // ================= hill with downhill road =================
    l.solid(58, 0, -56, 72, 6.0f, -30);                                              // hilltop plateau
    l.hf(72, -56, 108, -30, 1, 6.0f, 0.0f);
    for (int i = 0; i < 6; i++) {                                                    // retaining walls
        float x0 = 72 + i * 6.f, top = 6.f - i * 1.f + 0.7f;
        l.solid(x0, 0, -57, x0 + 6, top, -56);
        l.solid(x0, 0, -30, x0 + 6, top, -29);
    }
    l.edge(60, 6.5f, -52, 70, 6.5f, -52, true);                                      // hilltop rail
    // run-out at the foot of the road: a quarter pipe against the graffiti wall turns a
    // fast rider back up the road. The south end is open (lane from the street along the
    // graffiti wall onto the road), the north side wall stands above any vert air out of
    // the quarter so a sideways drift brushes it instead of flying into the alley.
    l.hf(HILL_QX, -56, 111, -29, 0, HILL_QX, HILL_QH);
    l.solid(108, 0, -57, 112, HILL_WH, -56);
    l.solid(111, 0, -56, 112, 3.f, -54);                                             // wall gap filler

    // ================= streets =================
    // main street z 53..61: kerbs with kerb cuts
    l.solid(-100, 0, 52.4f, -30, 0.14f, 53);
    l.solid(-24, 0, 52.4f, 29.4f, 0.14f, 53);
    l.solid(38.6f, 0, 52.4f, 112, 0.14f, 53);
    l.solid(-100, 0, 61, -60, 0.14f, 61.6f);
    l.solid(-54, 0, 61, 112, 0.14f, 61.6f);
    l.edge(-100, 0.14f, 53, -30, 0.14f, 53, false);
    l.edge(-24, 0.14f, 53, 29.4f, 0.14f, 53, false);
    l.edge(38.6f, 0.14f, 53, 112, 0.14f, 53, false);
    l.edge(-100, 0.14f, 61, -60, 0.14f, 61, false);
    l.edge(-54, 0.14f, 61, 112, 0.14f, 61, false);
    // cross street x 30..38
    l.solid(29.4f, 0, 20, 30, 0.14f, 52.4f);
    l.solid(38, 0, 20, 38.6f, 0.14f, 52.4f);
    l.edge(30, 0.14f, 20, 30, 0.14f, 52.4f, false);
    l.edge(38, 0.14f, 20, 38, 0.14f, 52.4f, false);

    // ================= waterfront boardwalk =================
    l.solid(WX0, 0, 75, WX1, 0.55f, WZ1);                                            // sea wall
    l.edge(WX0, 0.55f, 75, WX1, 0.55f, 75, false);
    for (float x = WX0 + 6; x < WX1 - 6; x += 12)                                    // handrail sections
        l.edge(x, 1.1f, 75.3f, x + 10, 1.1f, 75.3f, true);
    l.edge(-60, 0.55f, 68, -50, 0.55f, 68, true);                                    // flat rails
    l.edge(20, 0.55f, 68, 30, 0.55f, 68, true);
    l.ledgeBox(40, 66, 52, 72, 0.5f);                                                // stage
    l.ledgeBox(-20, 66, -14, 68, 0.45f);                                             // ledge row
    l.ledgeBox(-12, 66, -6, 68, 0.45f);
    for (float x : {-80.f, -50.f, 0.f, 70.f, 100.f}) l.bench(x, 71.5f, true);
    for (float x : {-90.f, -60.f, -30.f, 0.f, 30.f, 60.f, 90.f}) { l.lamp(x, 63.2f); l.trash(x + 4, 63.2f); }

    // ================= parking lot (existing) =================
    l.edge(-46, 0.55f, 28, -40, 0.55f, 28, true);                                    // lot rail
    l.fenceZ(-58.5f, 22, 48, 2.0f);
    l.dumpster(-55, 24.5f, true);
    l.car(-52, 44, 0); l.car(-44, 44, 1); l.car(-30, 44, 2);

    // ================= street furniture =================
    for (float x = -84; x < 106; x += 22)
        if (x < 28 || x > 40) l.lamp(x, 51.4f);
    for (float x : {-72.f, -46.f, 10.f, 70.f}) l.car(x, 54.8f, ((int)x & 3));
    l.hydrant(-20, 51.6f); l.hydrant(60, 51.6f);
    for (float x : {-64.f, -30.f, 12.f, 24.f}) l.trash(x, 50.8f);
    l.bench(-60, 50.6f, true);
    l.planter(-36, 50.4f, true);
    l.bollard(29, 51.5f); l.bollard(39, 51.5f);
    l.tree(-80, -50); l.tree(-80, 40); l.tree(-12, 46); l.tree(20, -42); l.tree(100, -20);
    l.tree(-70, 63.5f); l.tree(80, 63.5f);
    l.dumpster(-60, -57.2f, true); l.dumpster(30, -57.2f, true);
    l.billboard(96, -12, 0);
    l.billboard(-80, 24, 1);
    l.billboard(-6, 64.5f, 2);
    // east graffiti wall, 14 m segments
    for (int i = 0; i < 7; i++) {
        float z0 = -54 + i * 14.f;
        auto& p = l.prop(P_WALL, 111.5f, z0 + 7, 0.5f, 1.5f, 7.f);
        p.style = i; p.face = 1;
        l.solid(111, 0, z0, 112, 3.f, z0 + 14);
    }
    // close the east edge south of the graffiti wall (z 44..76)
    for (int i = 0; i < 2; i++) {
        float z0 = 44 + i * 16.f;
        auto& p = l.prop(P_WALL, 111.5f, z0 + 8, 0.5f, 1.5f, 8.f);
        p.style = 7 + i; p.face = 1;
        l.solid(111, 0, z0, 112, 3.f, z0 + 16);
    }

    // ================= Floodway Ditch (east, sunken channel in terrainHeight) =================
    {
        const float zN = DITCH_Z - DITCH_RW, zS = DITCH_Z + DITCH_RW;
        const float xa = DITCH_X0 + DITCH_END, xb = DITCH_X1 - DITCH_END;
        l.edge(xa, 0.02f, zN, xb, 0.02f, zN, false);                                  // concrete lips
        l.edge(xa, 0.02f, zS, xb, 0.02f, zS, false);
        l.ledgeBox(74, zN - 1.8f, 92, zN - 1.0f, 0.45f);                              // lip ledge
        l.trash(70, zN - 2.2f); l.trash(96, zS + 1.6f);
        l.lamp(66, zS + 1.8f); l.lamp(100, zN - 1.6f);
        l.fenceX(70, 98, zS + 2.6f, 1.6f);                                            // south fence
        l.planter(60, zN - 2.f, true);
    }

    // ================= Backlot DIY (north centre, between bowl and plaza) =================
    {
        // rough wooden quarter facing south with a deck and metal coping
        l.hf(-14, -38.8f, -6, -37.0f, 5, -37.0f, 1.8f);
        l.solid(-14, 0, -40.2f, -6, 1.8f, -38.8f);
        l.edge(-14, 1.8f, -38.8f, -6, 1.8f, -38.8f, true);
        // kinked rail: flat, down, flat
        l.edge(-10, 0.9f, -30, -10, 0.9f, -27, true);
        l.edge(-10, 0.9f, -27, -10, 0.5f, -24.5f, true);
        l.edge(-10, 0.5f, -24.5f, -10, 0.5f, -21.5f, true);
        // small bank up to a painted wall (wallride or bonk)
        l.hf(-2, -32, 1.5f, -24, 1, 0.0f, 0.9f);
        l.solid(1.5f, 0, -32, 2.1f, 3.0f, -24);
        l.prop(P_WALL, 1.8f, -28, 0.3f, 1.5f, 4.f).style = 3;
        // poured hump block
        l.ledgeBox(3, -20, 7, -17, 0.3f);
        l.dumpster(4, -36, false);
        l.trash(-16, -18);
        l.fenceX(-16, -2, -42, 2.0f);
    }

    // ================= Kicker Wall (east): kicker aimed at a tall painted wall =================
    {
        l.hf(74, -14, 76.5f, -9, 1, 0.0f, 0.9f);                                       // wooden kicker
        l.solid(75, 0, -7.6f, 93, 3.4f, -7.0f);                                        // wall
        l.prop(P_WALL, 84, -7.3f, 9.f, 1.7f, 0.3f).style = 5;
        l.bench(68, -4, true);
        l.trash(64, -8);
        l.lamp(94.5f, -5.5f);
    }

    // ================= building rows =================
    buildingRow(l, true, WX0, WX1, WZ0 + 6, 6, 2, 31);                               // north, face south
    buildingRow(l, false, -58, 49, WX0 + 6, 6, 0, 77);                               // west, face east

    // ================= pedestrians and pigeons (ambient.cpp) =================
    // walk paths on flat ground, clear of solids and rails (checked by the tests):
    // main street sidewalks (west of the cross street behind the planter row, east of it
    // between the mega ramp and the lamps), two boardwalk lanes (behind the lamps and
    // along the sea wall), two plaza loops (west plaza, round the tree and planter east
    // of the plateau)
    walkPaths.push_back({{{-86, 0, 49.2f}, {28.5f, 0, 49.2f}}, false});
    walkPaths.push_back({{{40, 0, 50.5f}, {108, 0, 50.5f}}, false});
    walkPaths.push_back({{{-96, 0, 65.2f}, {108, 0, 65.2f}}, false});
    walkPaths.push_back({{{-96, 0, 73.2f}, {108, 0, 73.2f}}, false});
    walkPaths.push_back({{{-30, 0, -4}, {-22, 0, -4}, {-22, 0, 16}, {-30, 0, 16}}, true});
    walkPaths.push_back({{{37, 0, -27}, {43, 0, -27}, {43, 0, -17}, {37, 0, -17}}, true});
    // pigeon groups: west plaza, beside the plateau, north of the main street, boardwalk
    pigeonSpots.push_back({-26, 0, 6});
    pigeonSpots.push_back({34, 0, -12});
    pigeonSpots.push_back({-2, 0, 30});
    pigeonSpots.push_back({10, 0, 69.5f});

    // ================= session spots =================
    const float PI = 3.14159265f;
    l.spot("PLAZA STAIRS", 20, PLAT_H, -22, PI / 2);
    l.spot("PLAZA GAP", 18, 1.0f, -33, 0);
    l.spot("MANUAL PAD", 40, 0, -3, 0);
    l.spot("BOWL", -20, 0, -26, PI);
    l.spot("POOL", -50, 0, -26, PI);
    l.spot("PYRAMID", -62, 0, -50, 0);
    l.spot("EURO GAP", -37, 0, -50, 0);
    l.spot("SPINE", -6, 0, -52, 0);
    l.spot("MEGA RAMP", 53, 8.0f, zc, 0);
    l.spot("ROOFTOP", -80, 3.0f, 7, 0);
    l.spot("HILLTOP", 64, 6.0f, -43, 0);
    l.spot("MAIN STREET", -60, 0, 57, 0);
    l.spot("PARKING LOT", -48, 0, 36, 0);
    l.spot("BOARDWALK", -70, 0, 68, 0);
    l.spot("FLOODWAY DITCH", 58, 0, DITCH_Z, 0);
    l.spot("BACKLOT DIY", -10, 0, -14, -PI / 2);
    l.spot("KICKER WALL", 56, 0, -18.8f, 0.42f);
    markBaseline();
}

void World::markBaseline() {
    baseFields = g_fields.size();
    baseSolids = solids.size();
    baseEdges = edges.size();
}
