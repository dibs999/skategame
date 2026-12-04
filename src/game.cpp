// Skater and board drawing: mesh setup (Game::init), board matrix with the flip
// animation, articulated skater model, particle sprites. Simulation is in game_sim.cpp.
#include "game.h"
#include "geom.h"
#include <cmath>
#include <algorithm>

void Particles::fill(SpriteBatch& sb) const {
    for (auto& p : ps) {
        float k = clampf(p.life / p.maxLife, 0, 1);
        float a = k * (p.type == 1 ? 1.f : p.type == 3 ? 0.30f : p.type == 2 ? 0.45f : 0.55f);
        sb.sprite(p.p, p.size, p.col, a);
    }
}

static Vec3 twoBoneIK(const Vec3& a, const Vec3& c, float l1, float l2, const Vec3& bendDir) {
    Vec3 ac = c - a;
    float d = std::min(ac.len(), l1 + l2 - 0.001f);
    Vec3 dir = ac.normalized();
    float cosA = clampf((l1 * l1 + d * d - l2 * l2) / (2 * l1 * d), -1.f, 1.f);
    float sinA = std::sqrt(std::max(0.f, 1 - cosA * cosA));
    Vec3 perp = (bendDir - dir * dir.dot(bendDir)).normalized();
    return a + dir * (cosA * l1) + perp * (sinA * l1);
}

static Mat4 capsuleXform(const Vec3& a, const Vec3& b, float r) {
    Vec3 ax = (b - a);
    float len = std::max(ax.len(), 0.01f);
    ax = ax / len;
    Vec3 up = std::abs(ax.y) < 0.95f ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
    Vec3 rgt = ax.cross(up).normalized();
    Vec3 up2 = rgt.cross(ax);
    Mat4 basis = Mat4::fromBasis(rgt, ax, up2, (a + b) * 0.5f);
    return Mat4::mul(basis, Mat4::scale({r * 2.f, len * 0.55f, r * 2.f}));
}

// Spot Builder object meshes in the local frame of builder.h (x = facing u, z = across
// v, origin at the ground centre), matching the collision of World::applyDrops.
// main gets wood or concrete, metal the rails, copings and lips.
static void buildDropMesh(int type, MeshBuilder& main, MeshBuilder& metal) {
    const DropDef& d = dropDef(type);
    const float hu = d.hu, hv = d.hv, h = d.h;
    main.setColor({1, 1, 1});
    metal.setColor({1, 1, 1});
    auto posts = [&](float u0, float u1, float y, float r) {   // bar along x with three posts
        metal.cylinder({u0, y, 0}, {u1, y, 0}, r, 12);
        for (float u : {u0, (u0 + u1) * 0.5f, u1})
            metal.cylinder({u, 0, 0}, {u, y - r, 0}, 0.025f, 8);
    };
    switch (type) {
    case D_KICKER:
        main.bank({-hu, 0, 0}, {1, 0, 0}, 2 * hv, 2 * hu, h);
        metal.cylinder({hu, h, -hv}, {hu, h, hv}, 0.03f, 6);                     // steel lip
        break;
    case D_QUARTER: {
        const float R = QUARTER_R, lip = -hu + R;
        const int segs = 12;
        Vec3 prev[2];
        std::vector<Vec3> arc;
        for (int i = 0; i <= segs; i++) {
            float a = i / (float)segs * 1.5707963f;
            Vec3 p(-hu + R * std::sin(a), R - R * std::cos(a), 0);
            arc.push_back(p);
            Vec3 n(-std::sin(a), std::cos(a), 0);
            Vec3 cur[2] = {p + Vec3(0, 0, -hv), p + Vec3(0, 0, hv)};
            if (i > 0) {
                unsigned i0 = main.vert(prev[0], n, 0, (i - 1) / (float)segs * 3);
                unsigned i1 = main.vert(prev[1], n, 2 * hv, (i - 1) / (float)segs * 3);
                unsigned i2 = main.vert(cur[1], n, 2 * hv, i / (float)segs * 3);
                unsigned i3 = main.vert(cur[0], n, 0, i / (float)segs * 3);
                main.tri(i0, i2, i1); main.tri(i0, i3, i2);
                if (i <= 3) for (unsigned k : {i0, i1}) main.darken(k, 0.75f);   // foot AO
            }
            prev[0] = cur[0]; prev[1] = cur[1];
        }
        for (float sd : {-1.f, 1.f}) {                                           // side walls
            Vec3 n(0, 0, sd);
            Vec3 corner(lip, 0, sd * hv);
            for (int i = 0; i < segs; i++) {
                Vec3 a = arc[i] + Vec3(0, 0, sd * hv), b = arc[i + 1] + Vec3(0, 0, sd * hv);
                unsigned c0 = main.vert(corner, n, corner.x, corner.y);
                unsigned c1 = main.vert(a, n, a.x, a.y), c2 = main.vert(b, n, b.x, b.y);
                if (sd > 0) main.tri(c0, c1, c2); else main.tri(c0, c2, c1);
            }
        }
        main.box({(lip + hu) * 0.5f, R * 0.5f, 0}, {(hu - lip) * 0.5f, R * 0.5f, hv});   // deck
        metal.cylinder({lip, R, -hv}, {lip, R, hv}, 0.05f, 8);                  // coping
        break;
    }
    case D_RAIL:
        posts(-hu, hu, h, 0.04f);
        break;
    case D_LEDGE:
        main.box({0, h * 0.5f, 0}, {hu, h * 0.5f, hv});
        for (float sd : {-1.f, 1.f})                                             // angle iron
            metal.cylinder({-hu, h - 0.01f, sd * (hv - 0.01f)}, {hu, h - 0.01f, sd * (hv - 0.01f)}, 0.018f, 6);
        break;
    case D_BOXRAIL:
        main.box({0, 0.2f, 0}, {hu, 0.2f, hv});
        metal.cylinder({-hu + 0.1f, h, 0}, {hu - 0.1f, h, 0}, 0.03f, 12);
        for (float u : {-hu + 0.15f, 0.f, hu - 0.15f})
            metal.box({u, 0.43f, 0}, {0.03f, 0.04f, 0.03f});
        break;
    case D_BANK:
        main.bank({-hu, 0, 0}, {1, 0, 0}, 2 * hv, 2 * hu - BANK_DECK, h);
        main.box({hu - BANK_DECK * 0.5f, h * 0.5f, 0}, {BANK_DECK * 0.5f, h * 0.5f, hv});
        metal.cylinder({hu, h - 0.01f, -hv}, {hu, h - 0.01f, hv}, 0.02f, 6);       // deck edge
        break;
    }
    main.bakeContactAO(0.f, 0.5f, 0.35f);
}

void Game::drawDrops(std::vector<DrawItem>& out) const {
    const Material wood{tex.wood, 0.5f, {1, 1, 1}, 0.25f, 32.f, 1.f, 0.f, 0.f, 0.f};
    const Material concrete{tex.concrete, 0.5f, {1, 1, 1}, 0.2f, 30.f, 1.f, 0.f, 0.f, 0.f};
    const Material metal{tex.metal, 1.f, {0.92f, 0.93f, 0.96f}, 1.0f, 128.f, 1.f, 0.9f, 0.f, 0.f};
    for (const DropObject& o : drops) {
        const DropDef& d = dropDef(o.type);
        Mat4 m = Mat4::fromBasis(dropFacing(o.rot), {0, 1, 0}, dropAcross(o.rot), o.pos);
        bool stone = o.type == D_LEDGE || o.type == D_BANK;
        DrawItem a{&mDropMain[o.type], m, stone ? concrete : wood, true};
        a.center = o.pos + Vec3(0, d.h * 0.5f, 0);
        a.radius = std::sqrt(d.hu * d.hu + d.hv * d.hv + d.h * d.h) + 0.5f;
        if (mDropMain[o.type].count > 0) out.push_back(a);
        DrawItem b = a;
        b.mesh = &mDropMetal[o.type];
        b.mat = metal;
        if (mDropMetal[o.type].count > 0) out.push_back(b);
    }
}

void Game::init(const TexSet& t) {
    tex = t;
    world.build(t);
    // skater/board meshes
    { MeshBuilder m; m.setColor({1,1,1}); m.capsule({0,-0.5f,0},{0,0.5f,0},0.5f,10); mCapsule = m.build(); }
    { MeshBuilder m; m.setColor({1,1,1}); m.sphere({0,0,0},1.f,12,8); mSphere = m.build(); }
    { MeshBuilder m; m.setColor({1,1,1}); m.box({0,0,0},{0.5f,0.5f,0.5f}); mBox = m.build(); }
    { MeshBuilder m; m.setColor({1,1,1}); m.deck(0.82f, 0.215f, 0.02f, 0.035f); mDeck = m.build(); }
    { MeshBuilder m; m.setColor({1,1,1}); m.deck(0.82f, 0.205f, 0.006f, 0.037f); mDeckTop = m.build(); }
    { // truck: baseplate, hanger, kingpin + bushings, axle along z
        MeshBuilder m; m.setColor({1,1,1});
        m.box({0, -0.015f, 0}, {0.05f, 0.012f, 0.055f});
        m.box({0, -0.045f, 0}, {0.035f, 0.02f, 0.045f});
        m.taper({0, -0.040f, -0.085f}, {0, -0.040f, 0.085f}, 0.022f, 0.022f, 8); // hanger bar
        m.cylinder({0.022f, -0.03f, 0}, {0.040f, -0.055f, 0}, 0.011f, 8);        // kingpin
        m.cylinder({0.030f, -0.040f, 0}, {0.040f, -0.052f, 0}, 0.018f, 8);       // bushing
        m.cylinder({0, -0.055f, -0.108f}, {0, -0.055f, 0.108f}, 0.010f, 8);      // axle
        mTruck = m.build();
    }
    { // wheel along z: urethane tyre + spoke marker so spin is visible
        MeshBuilder m; m.setColor({1,1,1});
        m.cylinder({0, 0, -0.021f}, {0, 0, 0.021f}, 0.027f, 16);
        m.box({0.015f, 0, 0}, {0.010f, 0.004f, 0.0225f});
        mWheel = m.build();
        MeshBuilder h; h.setColor({1,1,1});   // bearing hub / core ring
        h.cylinder({0, 0, -0.0225f}, {0, 0, 0.0225f}, 0.012f, 10);
        mWheelHub = h.build();
    }
    { // bolts on top of the deck (eight, two clusters of four)
        MeshBuilder m; m.setColor({1,1,1});
        for (int tI = -1; tI <= 1; tI += 2)
            for (int bx = -1; bx <= 1; bx += 2)
                for (int bz = -1; bz <= 1; bz += 2)
                    m.cylinder({tI * 0.26f + bx * 0.028f, 0.014f, bz * 0.030f},
                               {tI * 0.26f + bx * 0.028f, 0.020f, bz * 0.030f}, 0.005f, 6);
        mBolts = m.build();
    }
    { // tapered limb: radius 0.5 at y=-0.5 (start), 0.34 at y=+0.5 (end)
        MeshBuilder m; m.setColor({1,1,1});
        m.taper({0, -0.5f, 0}, {0, 0.5f, 0}, 0.5f, 0.34f, 12);
        mTaper = m.build();
    }
    { // shoe: sole slab + rounded upper with toe cap
        MeshBuilder so; so.setColor({1,1,1});
        so.box({0.01f, 0, 0}, {0.140f, 0.018f, 0.055f});
        mShoeSole = so.build();
        MeshBuilder up; up.setColor({1,1,1});
        up.sphere({0, 0, 0}, 1.f, 10, 6);
        mShoeUpper = up.build();
    }
    { // session marker: pole + flag
        MeshBuilder m; m.setColor({1,1,1});
        m.cylinder({0, 0, 0}, {0, 0.6f, 0}, 0.015f, 8);
        mMarker = m.build();
        MeshBuilder f; f.setColor({1,1,1});
        f.box({0.11f, 0.52f, 0}, {0.11f, 0.07f, 0.005f});
        mFlag = f.build();
    }
    for (int i = 0; i < D_COUNT; i++) {   // Spot Builder objects
        MeshBuilder m, mt;
        buildDropMesh(i, m, mt);
        if (!m.v.empty()) mDropMain[i] = m.build();
        if (!mt.v.empty()) mDropMetal[i] = mt.build();
    }
    resetSim(false);
}

Mat4 Game::boardMatrix(const Skater& s, const Vec3& grindDir, const Vec3& groundN) const {
    if (s.state == S_BAIL) {
        Vec3 p = s.looseBoard.pos;
        Vec3 f(std::cos(s.yaw), 0, std::sin(s.yaw));
        Vec3 r = f.cross({0,1,0});
        Mat4 basis = Mat4::fromBasis(-r, {0,1,0}, f, p);
        return Mat4::mul(basis, Mat4::rotateAxis({0,0,1}, s.looseBoard.spin));
    }
    // riding switch turns the board half way round in place (applied last, travel frame first)
    Mat4 switchRot = Mat4::rotateY(s.switchStance ? 3.14159265f : 0.f);
    if (s.state == S_GRIND && s.grindEdge >= 0) {
        // board along the edge (pitched to its slope), then the grind / slide pose
        // (smoothed over kink and coping joints)
        Vec3 d = grindDir;
        Vec3 upG = (Vec3(0, 1, 0) - d * d.y).normalized();
        Vec3 rightG = d.cross(upG).normalized();
        Vec3 up2 = rightG.cross(d);
        const GrindDef& gd = grindDef(s.grindType);
        float boardY = s.pos.y + (gd.slide ? 0.03f : 0.075f);
        Mat4 m = Mat4::fromBasis(d, up2, rightG, {s.pos.x, boardY, s.pos.z});
        m = Mat4::mul(m, Mat4::rotateY(gd.yawOff * s.grindSide));
        m = Mat4::mul(m, Mat4::rotateZ(gd.pitch));
        m = Mat4::mul(m, Mat4::translation({gd.shiftX, 0, 0}));
        m = Mat4::mul(m, Mat4::rotateX(gd.roll * s.grindSide));
        return Mat4::mul(m, switchRot);
    }
    if (s.state == S_WALLRIDE) {
        // wheels on the wall: board up = wall normal, nose along the travel direction
        Vec3 n = s.wallN;
        Vec3 f(std::cos(s.yaw), 0, std::sin(s.yaw));
        Vec3 fwd = (f - n * f.dot(n)).normalized();
        fwd = (fwd + Vec3(0, clampf(s.vel.y * 0.08f, -0.4f, 0.4f), 0)).normalized();
        Vec3 right = fwd.cross(n).normalized();
        Vec3 up = right.cross(fwd);
        Vec3 c = s.pos - n * 0.19f + Vec3(0, 0.1f, 0);
        return Mat4::mul(Mat4::fromBasis(fwd, up, right, c), switchRot);
    }
    float vy = s.visYaw();
    Vec3 f(std::cos(vy), 0, std::sin(vy));
    Vec3 n{0, 1, 0};
    if (s.state == S_GROUND || s.state == S_MANUAL) n = groundN;
    Vec3 fwd = (f - n * f.dot(n)).normalized();
    Vec3 right = fwd.cross(n).normalized();
    Vec3 up = right.cross(fwd);
    float boardY = s.pos.y + 0.075f; // wheels+trucks+deck height above surface
    // board space: x = deck length (nose), y = up, z = axles (toe side); right-handed
    Mat4 basis = Mat4::fromBasis(fwd, up, right, {s.pos.x, boardY, s.pos.z});
    Mat4 m = basis;
    if (s.manualPitch != 0.f) {
        // manual: pivot on the back wheels (nose up), nose manual on the front wheels
        float px = s.manualPitch > 0 ? -0.30f : 0.30f;
        m = Mat4::mul(m, Mat4::translation({px, -0.05f, 0}));
        m = Mat4::mul(m, Mat4::rotateZ(s.manualPitch));
        m = Mat4::mul(m, Mat4::translation({-px, 0.05f, 0}));
    }
    // flip anims in board space
    m = Mat4::mul(m, Mat4::rotateY(s.boardSpin));
    if (s.boardPitch != 0.f) {
        // end-over-end around the pivot foot (impossible wraps around the back foot)
        float px = flipDef(s.flip).pivotX;
        m = Mat4::mul(m, Mat4::translation({px, 0, 0}));
        m = Mat4::mul(m, Mat4::rotateZ(s.boardPitch));
        m = Mat4::mul(m, Mat4::translation({-px, 0, 0}));
    }
    m = Mat4::mul(m, Mat4::rotateX(s.boardRoll));
    return Mat4::mul(m, switchRot);
}


static Mat4 taperXform(const Vec3& a, const Vec3& b, float r) {
    Vec3 ax = (b - a);
    float len = std::max(ax.len(), 0.01f);
    ax = ax / len;
    Vec3 up = std::abs(ax.y) < 0.95f ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
    Vec3 rgt = ax.cross(up).normalized();
    Vec3 up2 = rgt.cross(ax);
    Mat4 basis = Mat4::fromBasis(rgt, ax, up2, (a + b) * 0.5f);
    return Mat4::mul(basis, Mat4::scale({r * 2.f, len, r * 2.f}));
}
static Mat4 ballXform(const Vec3& p, float r) {
    return Mat4::mul(Mat4::translation(p), Mat4::scale({r, r, r}));
}
// Upright frame at p with local x along the horizontal direction dir (shoes, cap).
static Mat4 faceXform(const Vec3& p, const Vec3& dir) {
    Vec3 up(0, 1, 0);
    return Mat4::fromBasis(dir, up, dir.cross(up).normalized(), p);
}

void Game::drawBoard(std::vector<DrawItem>& out, const Mat4& bm, float wheelSpin) const {
    Mat4 truckOff[2] = {
        Mat4::mul(bm, Mat4::translation({0.26f, 0, 0})),
        Mat4::mul(bm, Mat4::translation({-0.26f, 0, 0})),
    };
    Material deckMat{tex.deckArt, 1.f, {1,1,1}, 0.4f, 40.f, 1.f, 0.1f, 0.f};
    Material gripMat{tex.grip, 1.4f, {1,1,1}, 0.12f, 20.f, 1.f, 0.f, 0.f};
    Material truckMat{tex.metal, 1.f, {0.85f,0.86f,0.9f}, 1.1f, 120.f, 1.f, 0.9f, 0.f};
    Material boltMat{0, 1.f, {0.55f,0.56f,0.6f}, 1.0f, 90.f, 1.f, 0.8f, 0.f};
    Material wheelMat{0, 1.f, {0.93f,0.88f,0.75f}, 0.5f, 60.f, 1.f, 0.15f, 0.f};
    Material hubMat{0, 1.f, {0.30f,0.31f,0.34f}, 0.9f, 80.f, 1.f, 0.7f, 0.f};
    out.push_back({&mDeck, bm, deckMat});
    out.push_back({&mDeckTop, Mat4::mul(bm, Mat4::translation({0, 0.012f, 0})), gripMat});
    out.push_back({&mBolts, bm, boltMat});
    for (int tI = 0; tI < 2; tI++) {
        out.push_back({&mTruck, truckOff[tI], truckMat});
        for (int wS = -1; wS <= 1; wS += 2) {
            Mat4 wm = Mat4::mul(truckOff[tI], Mat4::translation({0, -0.055f, 0.115f * wS}));
            Mat4 wh = wm; // hub does not need the spoke spin but keeps the same pivot
            wm = Mat4::mul(wm, Mat4::rotateAxis({0, 0, 1}, wheelSpin + tI * 1.7f + wS));
            out.push_back({&mWheel, wm, wheelMat});
            out.push_back({&mWheelHub, wh, hubMat});
        }
    }
}

void Game::drawSkater(std::vector<DrawItem>& out, const Skater& s, const Vec3& grindDir,
                      const Vec3& groundN) const {
    Mat4 bm = boardMatrix(s, grindDir, groundN);
    if (s.state != S_BAIL) drawBoard(out, bm, s.wheelSpin);

    // ---- pose ----
    // Heading frame (f = board nose / travel, rgt = toe side) and the sideways body frame:
    // the rider faces the toe side (bF) with the left shoulder toward the nose (bR = -f);
    // switch stance turns the body round. Spins, reverts, powerslides and slides turn the
    // whole frame (visYaw plus a share of the slide angle).
    bool grind = s.state == S_GRIND && s.grindEdge >= 0;
    bool manual = s.state == S_MANUAL;
    bool wallride = s.state == S_WALLRIDE;
    const GrindDef& gd = grindDef(s.grindType);
    float yawB = s.visYaw() + (grind ? gd.yawOff * s.grindSide * 0.85f : 0.f);
    Vec3 f(std::cos(yawB), 0, std::sin(yawB));
    Vec3 rgt(-std::sin(yawB), 0, std::cos(yawB));
    float yawBody = yawB + (s.switchStance ? 3.14159265f : 0.f);
    Vec3 bF(-std::sin(yawBody), 0, std::cos(yawBody));     // chest / toes
    Vec3 bR(-std::cos(yawBody), 0, -std::sin(yawBody));    // body right (toward the tail)
    Vec3 travel(std::cos(s.dispYaw()), 0, std::sin(s.dispYaw()));
    float cr = s.crouchVis;
    bool air = (s.state == S_AIR);
    bool bail_ = (s.state == S_BAIL);
    bool push = s.pushAnim > 0;
    if (s.powerslide) cr = std::max(cr, 0.55f);              // low and braced
    if (grind && (s.grindType == GT_SMITH || s.grindType == GT_FEEBLE)) cr = std::max(cr, 0.4f);
    float hipH = (0.95f - cr * 0.32f) + (air ? 0.15f : 0.f);
    Vec3 hipPos = s.pos + Vec3(0, bail_ ? 0.35f : hipH, 0);
    // weight shift along the board: manuals over the wheels on the ground, grinds over
    // the truck on the edge
    float shift = 0;
    if (manual) shift = s.manualNose ? 0.10f : -0.10f;
    if (grind) {
        switch (s.grindType) {
        case GT_NOSEGRIND: case GT_CROOKED: case GT_NOSESLIDE: shift = 0.09f; break;
        case GT_50: case GT_SMITH: case GT_FEEBLE: case GT_TAILSLIDE: shift = -0.09f; break;
        default: break;
        }
    }
    hipPos = hipPos + travel * shift;
    Vec3 bodyUp(0, 1, 0);
    if (wallride) {
        // body leans off the wall, standing on the board that sits on the wall
        bodyUp = (Vec3(0, 0.65f, 0) + s.wallN * 0.75f).normalized();
        hipPos = bm.transformPoint({0, 0.03f, 0}) + bodyUp * (0.80f - cr * 0.2f);
    }
    // bail: body topples over in about half a second, then flops on the ground
    float fall = bail_ ? smoothstepf(0.f, 0.45f, s.bailT) : 0.f;
    float flop = bail_ ? s.bailT * 7.f : 0.f;
    if (bail_) hipPos = s.pos + Vec3(0, lerpf(0.75f, 0.22f, fall) + 0.04f * std::sin(flop * 1.7f), 0);
    if (bail_) bodyUp = (Vec3(0, 1, 0).lerp(f * 0.85f + rgt * 0.35f + Vec3(0, 0.15f, 0), fall)).normalized();
    Vec3 leanF = bF * (cr * 0.10f + (air ? 0.02f : 0.f) + (push ? 0.05f : 0.f)) + rgt * (s.lean * 0.12f);
    if (grind) leanF = leanF + rgt * (s.balance * 0.1f);
    if (manual) leanF = leanF + travel * (shift * 0.9f + s.balance * 0.05f * (s.manualNose ? 1.f : -1.f));
    if (s.powerslide) leanF = leanF - travel * 0.14f;        // lean back against the slide
    Vec3 neck = hipPos + bodyUp * 0.46f + (bail_ ? Vec3(0, 0, 0) : leanF);
    Vec3 head = neck + bodyUp * 0.17f + (bail_ ? Vec3(0, 0, 0) : bF * (cr * 0.03f));

    // feet on board (or flailing)
    Vec3 footL, footR;
    if (bail_) {
        footL = hipPos + Vec3(std::sin(flop * 1.3f) * 0.35f + 0.25f, -0.15f + 0.25f * std::sin(flop * 2.1f), std::cos(flop * 0.9f) * 0.35f);
        footR = hipPos + Vec3(std::sin(flop * 1.1f + 2.f) * 0.4f - 0.2f, -0.18f + 0.25f * std::cos(flop * 1.7f), std::sin(flop * 1.4f) * 0.35f);
        footL = footL + f * 0.15f; footR = footR - f * 0.15f;
        if (footL.y < s.pos.y + 0.05f) footL.y = s.pos.y + 0.05f;
        if (footR.y < s.pos.y + 0.05f) footR.y = s.pos.y + 0.05f;
    } else {
        // feet on the bolts, lifted off the grip along the board's up axis
        Vec3 up = bm.transformDir({0, 1, 0}).normalized();
        footL = bm.transformPoint({0.24f, 0.028f, 0.025f});
        footR = bm.transformPoint({-0.24f, 0.028f, -0.025f});
        footL = footL + up * 0.02f; footR = footR + up * 0.02f;
        if (push) {
            // back foot pushes off behind
            float ph = s.pushAnim / 0.75f;
            footR = s.pos - travel * (0.35f + 0.5f * (1 - ph)) + Vec3(0, 0.03f + 0.15f * ph, 0) + bF * 0.10f;
        }
        if (s.grab == G_NOSE) footL = footL - f * 0.06f;
    }

    // legs via IK, knees toward the toes and slightly out
    Vec3 hipL = hipPos - bR * 0.10f, hipR = hipPos + bR * 0.10f;
    Vec3 ankL = footL + Vec3(0, 0.085f, 0), ankR = footR + Vec3(0, 0.085f, 0);
    if (wallride) { ankL = footL + bodyUp * 0.085f; ankR = footR + bodyUp * 0.085f; }
    Vec3 kneeL = twoBoneIK(hipL, ankL, 0.42f, 0.42f, bF * 0.7f - bR * 0.15f);
    Vec3 kneeR = twoBoneIK(hipR, ankR, 0.42f, 0.42f, bF * 0.7f + bR * 0.15f);

    // clothing: warm red tee, dark denim, white/red sneakers, navy cap, brown hair
    Material shirt{tex.fabric, 1.f, {1,1,1}, 0.12f, 16.f, 0.9f, 0.f, 0.f};
    Material denim{tex.denim, 1.f, {1,1,1}, 0.1f, 14.f, 0.9f, 0.f, 0.f};
    Material skin{0, 1.f, {0.78f, 0.58f, 0.44f}, 0.15f, 20.f, 0.9f, 0.f, 0.f};
    Material sole{0, 1.f, {0.93f, 0.92f, 0.88f}, 0.2f, 20.f, 0.9f, 0.f, 0.f};
    Material upper{0, 1.f, {0.78f, 0.16f, 0.14f}, 0.3f, 40.f, 0.9f, 0.05f, 0.f};
    Material cap{0, 1.f, {0.08f, 0.10f, 0.20f}, 0.2f, 30.f, 0.9f, 0.f, 0.f};
    Material hair{0, 1.f, {0.20f, 0.13f, 0.08f}, 0.25f, 30.f, 0.9f, 0.f, 0.f};
    Material belt{0, 1.f, {0.10f, 0.09f, 0.08f}, 0.3f, 30.f, 0.9f, 0.f, 0.f};

    // thighs + shins (tapered), knee caps, shoes
    out.push_back({&mTaper, taperXform(hipL, kneeL, 0.085f), denim});
    out.push_back({&mTaper, taperXform(kneeL, ankL, 0.064f), denim});
    out.push_back({&mTaper, taperXform(hipR, kneeR, 0.085f), denim});
    out.push_back({&mTaper, taperXform(kneeR, ankR, 0.064f), denim});
    out.push_back({&mSphere, ballXform(kneeL, 0.060f), denim});
    out.push_back({&mSphere, ballXform(kneeR, 0.060f), denim});
    out.push_back({&mSphere, ballXform(hipL, 0.088f), denim});
    out.push_back({&mSphere, ballXform(hipR, 0.088f), denim});
    for (int ft = 0; ft < 2; ft++) {
        Vec3 fp = ft == 0 ? footL : footR;
        // shoes point to the toe side across the deck, splayed a little toward the ends
        Vec3 toe = (bF - bR * (ft == 0 ? 0.15f : -0.15f)).normalized();
        Mat4 sm = faceXform(fp + Vec3(0, 0.020f, 0), toe);
        out.push_back({&mShoeSole, sm, sole});
        out.push_back({&mShoeUpper, Mat4::mul(Mat4::mul(sm, Mat4::translation({0.01f, 0.045f, 0})),
                       Mat4::scale({0.115f, 0.050f, 0.050f})), upper});
        // ankle cuff blends the shin into the shoe
        Vec3 ank = ft == 0 ? ankL : ankR;
        out.push_back({&mSphere, ballXform(ank, 0.056f), upper});
    }
    // torso: hips -> chest (wider at the shoulders), hem + belt
    Vec3 chest = neck - bodyUp * 0.04f;
    out.push_back({&mTaper, taperXform(hipPos - bodyUp * 0.02f, chest, 0.125f), shirt});
    out.push_back({&mSphere, Mat4::mul(Mat4::translation(chest - bodyUp * 0.06f),
                   Mat4::scale({0.150f, 0.115f, 0.140f})), shirt});             // shoulders / chest
    out.push_back({&mSphere, Mat4::mul(Mat4::translation(hipPos + Vec3(0, -0.03f, 0)),
                   Mat4::scale({0.130f, 0.100f, 0.120f})), denim});             // pelvis
    out.push_back({&mTaper, taperXform(hipPos + bodyUp * 0.05f, hipPos + bodyUp * 0.09f, 0.126f), belt});
    // neck, head, hair, cap
    out.push_back({&mTaper, taperXform(neck - bodyUp * 0.02f, head - bodyUp * 0.04f, 0.045f), skin});
    out.push_back({&mSphere, Mat4::mul(Mat4::translation(head),
                   Mat4::scale({0.108f, 0.125f, 0.105f})), skin});
    out.push_back({&mSphere, Mat4::mul(Mat4::translation(head - bF * 0.035f + Vec3(0, 0.01f, 0)),
                   Mat4::scale({0.112f, 0.11f, 0.108f})), hair});               // hair mass behind the cap
    // the head looks along the travel direction a bit (riders watch where they go)
    Vec3 look = (bF + f * 0.6f).normalized();
    Vec3 lookR = look.cross({0, 1, 0}).normalized();
    Mat4 capm = faceXform(head + Vec3(0, 0.07f, 0), look);
    out.push_back({&mSphere, Mat4::mul(capm, Mat4::scale({0.122f, 0.085f, 0.120f})), cap});
    out.push_back({&mBox, Mat4::mul(faceXform(head + look * 0.12f + Vec3(0, 0.060f, 0), look),
                   Mat4::scale({0.16f, 0.018f, 0.12f})), cap});
    out.push_back({&mSphere, ballXform(head + look * 0.095f - lookR * 0.035f + Vec3(0, 0.005f, 0), 0.012f), hair}); // eye L
    out.push_back({&mSphere, ballXform(head + look * 0.095f + lookR * 0.035f + Vec3(0, 0.005f, 0), 0.012f), hair}); // eye R

    // arms: counter-rotate shoulders with the carve
    Vec3 shTwist = bF * (s.lean * 0.05f);
    Vec3 shoL = neck - bR * 0.20f + Vec3(0, -0.04f, 0) - shTwist;
    Vec3 shoR = neck + bR * 0.20f + Vec3(0, -0.04f, 0) + shTwist;
    Vec3 handL, handR;
    if (bail_) {
        handL = shoL + Vec3(std::sin(flop * 1.6f), -0.25f + 0.5f * std::sin(flop * 2.3f), std::cos(flop * 1.2f)) * 0.55f;
        handR = shoR + Vec3(std::sin(flop * 1.4f + 1.f), -0.25f + 0.5f * std::cos(flop * 2.0f), std::sin(flop * 1.7f)) * 0.55f;
        if (handL.y < s.pos.y + 0.04f) handL.y = s.pos.y + 0.04f;
        if (handR.y < s.pos.y + 0.04f) handR.y = s.pos.y + 0.04f;
    } else if (s.grab != G_NONE) {
        Vec3 gp;
        switch (s.grab) {
        case G_INDY:  gp = bm.transformPoint({0.10f, 0.0f, -0.11f}); break;
        case G_MELON: gp = bm.transformPoint({-0.05f, 0.0f, 0.11f}); break;
        case G_NOSE:  gp = bm.transformPoint({0.40f, 0.0f, 0.0f}); break;
        default:      gp = bm.transformPoint({-0.40f, 0.0f, 0.0f}); break;
        }
        handR = gp; // trailing hand grabs
        handL = shoL - bR * 0.25f + Vec3(0, -0.28f, 0) + bF * 0.1f;
    } else {
        float swing = push ? std::sin((1 - s.pushAnim / 0.75f) * 6.28f) * 0.3f : 0;
        float outAmt = 0.22f + std::abs(s.lean) * 0.35f + (grind ? 0.15f : 0) + (air ? 0.10f : 0.f)
                     + (manual ? 0.28f : 0.f) + (wallride ? 0.18f : 0.f);
        float handY = -0.30f + cr * -0.05f + (air ? 0.12f : 0.f) + (manual ? 0.20f : 0.f);
        handL = shoL - bR * outAmt + Vec3(0, handY, 0) + bF * (0.08f + swing);
        handR = shoR + bR * outAmt + Vec3(0, handY, 0) + bF * (0.05f - swing);
        if (grind || manual) {
            // arms work the balance
            float wb = s.balance * 0.35f;
            handL = handL + Vec3(0, wb, 0) + bF * 0.12f;
            handR = handR + Vec3(0, -wb, 0) + bF * -0.05f;
        }
        if (s.powerslide) {
            // trailing hand reaches down toward the ground, lead arm out for balance
            Vec3 down = s.pos - travel * 0.25f + bF * 0.25f + Vec3(0, 0.25f, 0);
            handR = handR.lerp(down, 0.6f);
            handL = handL - travel * 0.15f;
        }
        if (wallride) {
            // inside hand pushes off the wall
            handR = handR.lerp(s.pos - s.wallN * 0.15f + Vec3(0, 0.55f, 0), 0.5f);
        }
        if (cr > 0.5f && !s.powerslide) { // hands toward knees when crouched
            handL = handL.lerp(kneeL + Vec3(0, 0.05f, 0), 0.35f);
            handR = handR.lerp(kneeR + Vec3(0, 0.05f, 0), 0.35f);
        }
    }
    Vec3 elbL = twoBoneIK(shoL, handL, 0.30f, 0.27f, Vec3(0, -1, 0) - bF * 0.4f - bR * 0.4f);
    Vec3 elbR = twoBoneIK(shoR, handR, 0.30f, 0.27f, Vec3(0, -1, 0) - bF * 0.4f + bR * 0.4f);
    out.push_back({&mSphere, ballXform(shoL, 0.068f), shirt});
    out.push_back({&mSphere, ballXform(shoR, 0.068f), shirt});
    out.push_back({&mTaper, taperXform(shoL, elbL, 0.058f), shirt});   // short sleeve covers the upper arm
    out.push_back({&mTaper, taperXform(elbL, handL, 0.044f), skin});
    out.push_back({&mTaper, taperXform(shoR, elbR, 0.058f), shirt});
    out.push_back({&mTaper, taperXform(elbR, handR, 0.044f), skin});
    out.push_back({&mSphere, ballXform(elbL, 0.046f), skin});
    out.push_back({&mSphere, ballXform(elbR, 0.046f), skin});
    out.push_back({&mSphere, ballXform(handL, 0.048f), skin});
    out.push_back({&mSphere, ballXform(handR, 0.048f), skin});

    // bail: draw loose board separately
    if (s.state == S_BAIL) drawBoard(out, bm, s.wheelSpin);
}

void Game::drawMarker(std::vector<DrawItem>& out) const {
    if (hasMarker) {
        Mat4 mm = Mat4::translation(markerPos + Vec3(0, 0.02f, 0));
        out.push_back({&mMarker, mm, {0, 1.f, {0.2f, 0.2f, 0.2f}, 0.4f, 30.f, 1.f, 0.3f, 0.f}});
        Mat4 fm = Mat4::mul(Mat4::translation(markerPos), Mat4::rotateY(markerYaw));
        out.push_back({&mFlag, fm, {0, 1.f, {1.0f, 0.45f, 0.1f}, 0.3f, 30.f, 1.f, 0.f, 0.6f}});
    }
}

// Pedestrians: the same tapered limbs and spheres as the skater, colours and height from
// Pedestrian::look, legs and arms swing with walkPhase, raised arms while cheering, the
// body tips over along fallDir after a hit and gets back up. Pigeons: small grey bodies,
// wings flap in flight.
void Game::drawAmbient(std::vector<DrawItem>& out, const Vec3& camPos) const {
    if (!ambientEnabled) return;
    static const Vec3 kJacket[] = {{0.20f, 0.30f, 0.55f}, {0.55f, 0.15f, 0.12f}, {0.18f, 0.40f, 0.25f},
                                   {0.80f, 0.65f, 0.20f}, {0.30f, 0.30f, 0.32f}, {0.85f, 0.85f, 0.80f},
                                   {0.45f, 0.25f, 0.50f}, {0.15f, 0.55f, 0.60f}};
    static const Vec3 kPants[] = {{0.15f, 0.17f, 0.25f}, {0.25f, 0.22f, 0.18f}, {0.10f, 0.10f, 0.10f},
                                  {0.45f, 0.42f, 0.35f}};
    static const Vec3 kSkin[] = {{0.86f, 0.68f, 0.55f}, {0.72f, 0.52f, 0.38f}, {0.52f, 0.36f, 0.25f},
                                 {0.36f, 0.24f, 0.16f}};
    static const Vec3 kHair[] = {{0.10f, 0.08f, 0.06f}, {0.35f, 0.22f, 0.12f}, {0.70f, 0.55f, 0.30f},
                                 {0.50f, 0.50f, 0.50f}};
    auto mat = [](const Vec3& c, float spec) { return Material{0, 1.f, c, spec, 20.f, 0.9f, 0.f, 0.f, 0.f}; };
    for (const Pedestrian& p : ambient.peds) {
        if ((p.pos - camPos).len() > PED_DRAW_DIST) continue;
        const int lk = p.look;
        const float k = 0.92f + 0.16f * ((lk >> 9) & 7) / 7.f;          // height scale
        Material jacket = mat(kJacket[lk & 7], 0.12f);
        Material pants = mat(kPants[(lk >> 3) & 3], 0.1f);
        Material skin = mat(kSkin[(lk >> 5) & 3], 0.15f);
        Material hair = mat(kHair[(lk >> 7) & 3], 0.25f);
        Material shoe = mat(((lk >> 12) & 1) ? Vec3(0.9f, 0.9f, 0.88f) : Vec3(0.12f, 0.1f, 0.09f), 0.3f);
        // body frame, tipped over toward fallDir after a hit
        Vec3 F(std::cos(p.yaw), 0, std::sin(p.yaw)), U(0, 1, 0);
        Vec3 origin = p.pos;
        if (p.state == PED_FALL) {
            float a = 1.45f * smoothstepf(0.f, 0.35f, p.fallT) * (1.f - smoothstepf(1.8f, Ambient::FALL_TIME, p.fallT));
            Vec3 D = p.fallDir;
            U = U * std::cos(a) + D * std::sin(a);
            Vec3 f2 = F - U * F.dot(U);
            F = f2.len() > 0.05f ? f2.normalized() : Vec3(0, 1, 0);
            origin = origin + Vec3(0, 0.12f * std::sin(a), 0);
        }
        Vec3 R = F.cross(U);
        // cheering: little hops
        bool cheer = p.cheerT > 0 && p.state == PED_WALK;
        if (cheer) origin = origin + Vec3(0, 0.05f * std::fabs(std::sin(p.cheerT * 9.f)), 0);
        auto P = [&](float x, float y, float z) { return origin + F * (x * k) + U * (y * k) + R * (z * k); };
        Vec3 center = p.pos + Vec3(0, 0.9f, 0);
        auto put = [&](const Mesh* m, const Mat4& xf, const Material& mt) {
            DrawItem d{m, xf, mt};
            d.center = center;
            d.radius = 1.3f;
            out.push_back(d);
        };
        // legs: swing around the hips, the forward leg lifts its foot
        float ph = p.walkPhase;
        for (int side = 0; side < 2; side++) {
            float sgn = side ? 1.f : -1.f;
            float phase = ph + (side ? 3.14159265f : 0.f);
            float swing = std::sin(phase) * 0.42f;
            float lift = 0.07f * std::max(0.f, std::cos(phase));
            Vec3 hip = P(0, 0.92f, 0.10f * sgn);
            Vec3 foot = P(std::sin(swing) * 0.86f, 0.92f - std::cos(swing) * 0.86f + lift, 0.11f * sgn);
            if (p.state == PED_FALL) foot = P(0.05f, 0.08f, 0.16f * sgn);
            Vec3 knee = (hip + foot) * 0.5f + F * (k * (0.03f + 0.06f * std::max(0.f, std::cos(phase))));
            put(&mTaper, taperXform(hip, knee, 0.075f * k), pants);
            put(&mTaper, taperXform(knee, foot + U * (0.06f * k), 0.058f * k), pants);
            put(&mBox, Mat4::mul(Mat4::fromBasis(F, U, R, foot + F * (0.05f * k) + U * (0.03f * k)),
                                 Mat4::scale({0.25f * k, 0.07f * k, 0.10f * k})), shoe);
        }
        // torso, head, hair
        Vec3 hips = P(0, 0.95f, 0), chest = P(0.02f, 1.40f, 0);
        put(&mSphere, Mat4::mul(Mat4::fromBasis(F, U, R, P(0, 0.97f, 0)),
                                Mat4::scale({0.12f * k, 0.10f * k, 0.17f * k})), pants);
        put(&mTaper, taperXform(hips, chest, 0.16f * k), jacket);
        put(&mSphere, Mat4::mul(Mat4::fromBasis(F, U, R, P(0.01f, 1.36f, 0)),
                                Mat4::scale({0.13f * k, 0.12f * k, 0.20f * k})), jacket);
        Vec3 head = P(0.02f, 1.64f, 0);
        put(&mTaper, taperXform(P(0.01f, 1.46f, 0), head, 0.05f * k), skin);
        put(&mSphere, ballXform(head, 0.11f * k), skin);
        put(&mSphere, Mat4::mul(Mat4::fromBasis(F, U, R, head - F * (0.025f * k) + U * (0.035f * k)),
                                Mat4::scale({0.112f * k, 0.10f * k, 0.115f * k})), hair);
        // arms: swing against the legs, up while cheering, out while falling
        for (int side = 0; side < 2; side++) {
            float sgn = side ? 1.f : -1.f;
            Vec3 sho = P(0, 1.43f, 0.20f * sgn);
            Vec3 hand;
            if (cheer) {
                float wave = std::sin(p.cheerT * 14.f + side) * 0.06f;
                hand = P(0.08f, 2.02f + wave, 0.30f * sgn);
            } else if (p.state == PED_FALL) {
                hand = P(0.25f, 1.25f, 0.55f * sgn);
            } else {
                float swing = -std::sin(ph + (side ? 3.14159265f : 0.f)) * 0.35f;
                hand = P(std::sin(swing) * 0.6f, 1.43f - std::cos(swing) * 0.6f, 0.25f * sgn);
            }
            Vec3 elb = (sho + hand) * 0.5f + (cheer ? R * (0.08f * k * sgn) : F * (-0.03f * k));
            put(&mTaper, taperXform(sho, elb, 0.055f * k), jacket);
            put(&mTaper, taperXform(elb, hand, 0.045f * k), jacket);
            put(&mSphere, ballXform(hand, 0.045f * k), skin);
            put(&mSphere, ballXform(sho, 0.065f * k), jacket);
        }
    }
    const Material grey = mat({0.52f, 0.53f, 0.58f}, 0.2f);
    const Material dark = mat({0.30f, 0.32f, 0.38f}, 0.35f);
    const Material wingM = mat({0.44f, 0.45f, 0.50f}, 0.15f);
    for (const Pigeon& b : ambient.birds) {
        if ((b.pos - camPos).len() > PED_DRAW_DIST) continue;
        Vec3 F(std::cos(b.yaw), 0, std::sin(b.yaw)), U(0, 1, 0);
        Vec3 R = F.cross(U);
        bool flying = b.state != PG_SIT;
        // sitting: pecking bob of the head
        float peck = flying ? 0.f : std::max(0.f, std::sin(b.timer * 9.f)) * 0.03f;
        Vec3 body = b.pos + Vec3(0, 0.09f, 0);
        auto put = [&](const Mesh* m, const Mat4& xf, const Material& mt) {
            DrawItem d{m, xf, mt, false};
            d.center = body;
            d.radius = 0.4f;
            out.push_back(d);
        };
        put(&mSphere, Mat4::mul(Mat4::fromBasis(F, U, R, body), Mat4::scale({0.13f, 0.075f, 0.07f})), grey);
        put(&mSphere, ballXform(body + F * 0.11f + Vec3(0, 0.07f - peck, 0), 0.042f), dark);
        put(&mBox, Mat4::mul(Mat4::fromBasis(F, U, R, body - F * 0.15f + Vec3(0, 0.01f, 0)),
                             Mat4::scale({0.10f, 0.015f, 0.08f})), dark);                         // tail
        if (flying) {
            for (int side = 0; side < 2; side++) {
                float sgn = side ? 1.f : -1.f;
                float w = std::sin(b.flap) * 0.9f;
                Vec3 outDir = (R * (std::cos(w) * sgn) + U * std::sin(w)).normalized();
                Vec3 up2 = outDir.cross(F);
                put(&mBox, Mat4::mul(Mat4::fromBasis(F, up2, outDir, body + outDir * 0.13f),
                                     Mat4::scale({0.12f, 0.012f, 0.22f})), wingM);
            }
        }
    }
}

void Game::collectDraws(std::vector<DrawItem>& out) const {
    drawDrops(out);
    drawMarker(out);
    if (replaying) {
        drawSkater(out, replaySkater, replayCur.grindDir, replayCur.groundN);
    } else {
        ReplayFrame live = replayFrame();
        drawSkater(out, s, live.grindDir, live.groundN);
    }
}
