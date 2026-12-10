// V3 Living Port Carverton Ecosystem implementation:
// - 10 Stylized California Coastal Vehicles (Hatchback/Sedan, Surf-Van w/ Roof Surfboard,
//   Pickup Truck w/ Chrome Rollbar) with MAT_CAR_PAINT clearcoat, tinted glass, spinning
//   alloy wheel axles, glowing headlights/taillights, lane-following, spacing, Skitching,
//   and honk/bounce collision.
// - 6 Ambient AI Skaters cruising & popping tricks across Port Carverton via SkaterModel.
// - 14 Animated Soaring Seagulls circling the Wooden Pier, Pacific Ocean, and Bay Bridge.
// - Observatory Hill Deathrace Glowing Checkpoint Gate Arches (active + next preview).
// - Skate 3 Object Dropper Hologram Preview (Kicker, Quarterpipe, Flatbar, Ledge, Funbox).
// - Zero per-frame heap allocations!
#include "living_world.h"
#include "geom.h"
#include <algorithm>
#include <cmath>

namespace {

// ============================================================================
// Procedural Automotive, Avian & Hologram Geometry Helpers (init-time only)
// ============================================================================

// Watertight 6-face tapered prism (ideal for sculpted car hoods, cabins, noses, fenders).
void addTaperedHull(MeshBuilder& mb,
                    float xBot0, float xBot1,
                    float xTop0, float xTop1,
                    float y0, float y1,
                    float hwBot, float hwTop,
                    bool bottomFace = false,
                    float botAO = 0.76f) {
    Vec3 b00(xBot0, y0, -hwBot), b10(xBot1, y0, -hwBot);
    Vec3 b11(xBot1, y0,  hwBot), b01(xBot0, y0,  hwBot);
    Vec3 t00(xTop0, y1, -hwTop), t10(xTop1, y1, -hwTop);
    Vec3 t11(xTop1, y1,  hwTop), t01(xTop0, y1,  hwTop);

    auto emitFace = [&](const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3,
                        const Vec3& hintOut, float a0, float a1, float a2, float a3) {
        Vec3 n = (p1 - p0).cross(p2 - p0);
        if (n.len2() < 1e-10f) n = (p2 - p0).cross(p3 - p0);
        if (n.len2() < 1e-10f) return;
        n = n.normalized();
        if (n.dot(hintOut) < 0.0f) n = -n;
        float uLen = std::max(0.05f, (p1 - p0).len());
        float vLen = std::max(0.05f, (p3 - p0).len());
        mb.quadUV(p0, p1, p2, p3, n,
                  {0.0f, 0.0f}, {uLen * mb.uvScale, 0.0f},
                  {uLen * mb.uvScale, vLen * mb.uvScale}, {0.0f, vLen * mb.uvScale},
                  a0, a1, a2, a3);
    };

    // Top (+Y)
    emitFace(t00, t10, t11, t01, {0, 1, 0}, 1.0f, 1.0f, 1.0f, 1.0f);
    // Bottom (-Y)
    if (bottomFace) {
        emitFace(b00, b01, b11, b10, {0, -1, 0}, botAO, botAO, botAO, botAO);
    }
    // Front (+X)
    emitFace(b11, b10, t10, t11, {1, 0.15f, 0}, botAO, botAO, 1.0f, 1.0f);
    // Rear (-X)
    emitFace(b00, b01, t01, t00, {-1, 0.15f, 0}, botAO, botAO, 1.0f, 1.0f);
    // Left (-Z)
    emitFace(b00, b10, t10, t00, {0, 0.15f, -1}, botAO, botAO, 1.0f, 1.0f);
    // Right (+Z)
    emitFace(b11, b01, t01, t11, {0, 0.15f, 1}, botAO, botAO, 1.0f, 1.0f);
}

// Builds a single spinning wheel-axle pair (left + right sculpted tires, silver alloy rims,
// 5 visible spokes per wheel, and connecting steel axle shaft) centered at local (0,0,0).
Mesh buildWheelAxleMesh(float halfTrack, float wheelR, float tireW) {
    MeshBuilder mb;
    mb.setUVScale(1.0f);

    // Connecting dark underbody axle shaft
    mb.setColor({0.20f, 0.21f, 0.24f}, 0.85f);
    mb.cylinder({0.0f, 0.0f, -halfTrack + tireW * 0.35f},
                {0.0f, 0.0f,  halfTrack - tireW * 0.35f}, 0.042f, 8, false);

    const float rimR = wheelR * 0.62f;
    const float hw = tireW * 0.5f;

    for (float side : {-1.0f, 1.0f}) {
        Vec3 center(0.0f, 0.0f, side * halfTrack);
        Vec3 outAxis(0.0f, 0.0f, side);

        // Dark sculpted rubber tire profile (inner sidewall -> rounded tread -> outer sidewall)
        mb.setColor({0.14f, 0.14f, 0.16f}, 0.90f);
        std::vector<Vec2> tireProf = {
            {rimR * 0.94f, -hw * 0.82f},
            {wheelR * 0.92f, -hw * 0.96f},
            {wheelR,         -hw * 0.72f},
            {wheelR,          hw * 0.72f},
            {wheelR * 0.92f,  hw * 0.96f},
            {rimR * 0.98f,    hw * 0.84f}
        };
        mb.lathe(center, outAxis, tireProf, 16, true, false);

        // Bright silver alloy rim lip + recessed dish
        mb.setColor({0.84f, 0.87f, 0.92f}, 1.0f);
        std::vector<Vec2> rimProf = {
            {rimR * 0.98f,  hw * 0.84f},
            {rimR * 0.88f,  hw * 0.90f},
            {rimR * 0.80f,  hw * 0.60f},
            {rimR * 0.26f,  hw * 0.68f}
        };
        mb.lathe(center, outAxis, rimProf, 14, false, true);

        // 5 bright alloy spokes so wheel rotation reads unmistakably on screen!
        mb.setColor({0.90f, 0.93f, 0.97f}, 1.0f);
        for (int s = 0; s < 5; ++s) {
            float ang = (s / 5.0f) * TAU;
            Vec3 radial(std::cos(ang), std::sin(ang), 0.0f);
            Vec3 pIn  = center + outAxis * (hw * 0.74f) + radial * (rimR * 0.18f);
            Vec3 pOut = center + outAxis * (hw * 0.78f) + radial * (rimR * 0.85f);
            mb.cylinder(pIn, pOut, wheelR * 0.068f, 6, true);
        }

        // Center hubcap dome
        mb.setColor({0.24f, 0.26f, 0.30f}, 1.0f);
        mb.cylinder(center + outAxis * (hw * 0.64f),
                    center + outAxis * (hw * 0.90f), rimR * 0.22f, 8, true);
    }

    return mb.build();
}

// Helper for crisp wireframe holographic struts (used by Object Dropper preview).
void addWireEdge(MeshBuilder& mb, const Vec3& a, const Vec3& b, float r = 0.022f) {
    if ((b - a).len2() < 1e-6f) return;
    mb.cylinder(a, b, r, 6, true);
}

void addWireBox(MeshBuilder& mb, const Vec3& mn, const Vec3& mx, float r = 0.022f, bool diagCross = true) {
    Vec3 c000(mn.x, mn.y, mn.z), c100(mx.x, mn.y, mn.z);
    Vec3 c101(mx.x, mn.y, mx.z), c001(mn.x, mn.y, mx.z);
    Vec3 c010(mn.x, mx.y, mn.z), c110(mx.x, mx.y, mn.z);
    Vec3 c111(mx.x, mx.y, mx.z), c011(mn.x, mx.y, mx.z);
    // Bottom loop
    addWireEdge(mb, c000, c100, r); addWireEdge(mb, c100, c101, r);
    addWireEdge(mb, c101, c001, r); addWireEdge(mb, c001, c000, r);
    // Top loop
    addWireEdge(mb, c010, c110, r); addWireEdge(mb, c110, c111, r);
    addWireEdge(mb, c111, c011, r); addWireEdge(mb, c011, c010, r);
    // Vertical posts
    addWireEdge(mb, c000, c010, r); addWireEdge(mb, c100, c110, r);
    addWireEdge(mb, c101, c111, r); addWireEdge(mb, c001, c011, r);
    if (diagCross) {
        addWireEdge(mb, c010, c111, r * 0.65f);
        addWireEdge(mb, c110, c011, r * 0.65f);
    }
}

// Ground direction indicator chevron pointing along +X (shows ramp ascent / placement facing).
void addGroundDirectionArrow(MeshBuilder& mb, float halfX, float halfZ) {
    float y = 0.045f;
    float pad = 0.24f;
    float x0 = -halfX - pad, x1 = halfX + pad;
    float z0 = -halfZ - pad, z1 = halfZ + pad;
    float corner = 0.45f;
    // Corner alignment brackets on the ground
    addWireEdge(mb, {x0, y, z0}, {x0 + corner, y, z0}, 0.020f);
    addWireEdge(mb, {x0, y, z0}, {x0, y, z0 + corner}, 0.020f);
    addWireEdge(mb, {x1, y, z0}, {x1 - corner, y, z0}, 0.020f);
    addWireEdge(mb, {x1, y, z0}, {x1, y, z0 + corner}, 0.020f);
    addWireEdge(mb, {x1, y, z1}, {x1 - corner, y, z1}, 0.020f);
    addWireEdge(mb, {x1, y, z1}, {x1, y, z1 - corner}, 0.020f);
    addWireEdge(mb, {x0, y, z1}, {x0 + corner, y, z1}, 0.020f);
    addWireEdge(mb, {x0, y, z1}, {x0, y, z1 - corner}, 0.020f);
    // Forward directional chevron just ahead of +X edge
    float ax = x1 + 0.38f;
    addWireEdge(mb, {ax - 0.30f, y, -0.34f}, {ax, y, 0.0f}, 0.026f);
    addWireEdge(mb, {ax - 0.30f, y,  0.34f}, {ax, y, 0.0f}, 0.026f);
}

// Helper to push a fully bounded DrawItem cleanly (zero allocation).
inline void pushItem(std::vector<DrawItem>& outItems,
                     const Mesh& mesh,
                     const Mat4& model,
                     const Material& mat,
                     bool castShadow,
                     bool castShadowFar,
                     uint8_t lodTier) {
    if (!mesh.valid()) return;
    DrawItem item;
    item.mesh = &mesh;
    item.model = model;
    item.mat = mat;
    item.worldBounds = mesh.bounds.transformed(model);
    item.hasBounds = item.worldBounds.valid();
    item.castShadow = castShadow;
    item.castShadowFar = castShadowFar;
    item.lodTier = lodTier;
    outItems.push_back(item);
}

// Evaluate raw polyline point at wrapped/clamped arc-length distance `dist`.
Vec3 evalPolylineRaw(const std::vector<Vec3>& pts,
                     const std::vector<float>& cumLen,
                     float totalLen,
                     bool closed,
                     float dist) {
    const int n = (int)pts.size();
    if (n <= 0) return {0.0f, 0.0f, 0.0f};
    if (n == 1 || totalLen <= 1e-4f) return pts[0];

    float d = dist;
    if (closed) {
        d = std::fmod(d, totalLen);
        if (d < 0.0f) d += totalLen;
    } else {
        d = clampf(d, 0.0f, totalLen);
    }

    const int segCount = closed ? n : (n - 1);
    int lo = 0, hi = segCount - 1;
    while (lo < hi) {
        int mid = (lo + hi) >> 1;
        if (cumLen[(size_t)(mid + 1)] < d) lo = mid + 1;
        else hi = mid;
    }
    int i0 = lo;
    int i1 = (lo + 1) % n;
    float s0 = cumLen[(size_t)i0];
    float s1 = cumLen[(size_t)(i0 + 1)];
    float span = std::max(1e-5f, s1 - s0);
    float t = clampf((d - s0) / span, 0.0f, 1.0f);
    return pts[(size_t)i0].lerp(pts[(size_t)i1], t);
}

} // namespace

// ============================================================================
// Lane Polyline Helpers
// ============================================================================

void LivingWorld::buildLaneData(const RoadLane& src, LaneData& dst) {
    dst.pts = src.waypoints;
    dst.closed = src.closed;
    dst.speed = std::max(2.5f, src.speed);
    dst.cumLen.clear();
    dst.totalLen = 0.0f;

    const int n = (int)dst.pts.size();
    if (n < 2) return;

    const int segCount = dst.closed ? n : (n - 1);
    dst.cumLen.reserve((size_t)(segCount + 1));
    dst.cumLen.push_back(0.0f);
    for (int i = 0; i < segCount; ++i) {
        const Vec3& a = dst.pts[(size_t)i];
        const Vec3& b = dst.pts[(size_t)((i + 1) % n)];
        float segLen = std::hypot(b.x - a.x, b.z - a.z);
        dst.totalLen += std::max(segLen, 0.01f);
        dst.cumLen.push_back(dst.totalLen);
    }
}

void LivingWorld::sampleLane(const LaneData& lane, float dist, Vec3& outPos, Vec3& outDir) {
    if (lane.pts.size() < 2 || lane.totalLen < 1e-3f) {
        outPos = lane.pts.empty() ? Vec3(0.0f, 0.0f, 0.0f) : lane.pts[0];
        outDir = {1.0f, 0.0f, 0.0f};
        return;
    }
    // 3-point look-ahead smoothing gives 0.000m error on straightaways while rounding
    // intersection corners smoothly so cars & AI skaters steer organically!
    const float h = std::min(1.8f, lane.totalLen * 0.08f);
    Vec3 pBack  = evalPolylineRaw(lane.pts, lane.cumLen, lane.totalLen, lane.closed, dist - h);
    Vec3 pMid   = evalPolylineRaw(lane.pts, lane.cumLen, lane.totalLen, lane.closed, dist);
    Vec3 pAhead = evalPolylineRaw(lane.pts, lane.cumLen, lane.totalLen, lane.closed, dist + h);

    outPos = pMid * 0.56f + (pBack + pAhead) * 0.22f;
    Vec3 tangent(pAhead.x - pBack.x, 0.0f, pAhead.z - pBack.z);
    if (tangent.len2() < 1e-6f) {
        tangent = Vec3(pAhead.x - pMid.x, 0.0f, pAhead.z - pMid.z);
    }
    outDir = tangent.len2() > 1e-6f ? tangent.normalized() : Vec3(1.0f, 0.0f, 0.0f);
}

// ============================================================================
// 1. Stylized California Vehicle Mesh Builders (3 Distinct Archetypes)
// ============================================================================

void LivingWorld::buildVehicleMeshes() {
    // ------------------------------------------------------------------------
    // Style 0: California Coastal Hatchback / Sport Sedan
    // ------------------------------------------------------------------------
    {
        auto& a = mCarStyles[0];
        a.halfLen = 2.18f;
        a.halfWidth = 0.92f;
        a.height = 1.44f;
        a.rearBumperOffset = 2.74f;
        a.frontAxleX = 1.32f;
        a.rearAxleX = -1.28f;
        a.wheelRadius = 0.34f;

        MeshBuilder body, glass, trim, chrome, extra, head, tail;
        body.setUVScale(0.55f);
        glass.setUVScale(0.6f);
        trim.setUVScale(0.8f);
        chrome.setUVScale(1.0f);

        // Main sculpted lower body hull (beltline crease + tapered nose & rear)
        body.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        addTaperedHull(body, -2.06f, 2.08f, -1.96f, 1.98f, 0.32f, 0.78f, 0.91f, 0.87f, true, 0.72f);
        // Aerodynamic sloped hood & cowl
        addTaperedHull(body, 0.58f, 2.02f, 0.56f, 1.88f, 0.75f, 0.89f, 0.86f, 0.78f, false, 0.90f);
        // Rear hatchback deck shoulder + subtle sporty ducktail lip
        addTaperedHull(body, -1.98f, -1.35f, -1.92f, -1.42f, 0.76f, 0.92f, 0.86f, 0.80f, false, 0.90f);
        body.bevelBox({-1.92f, 0.96f, 0.0f}, {0.10f, 0.045f, 0.76f}, 0.015f, true, 0.92f);
        // Sculpted cabin roof crown
        addTaperedHull(body, -1.26f, 0.42f, -1.14f, 0.30f, 1.34f, 1.44f, 0.74f, 0.68f, false, 0.96f);
        // A-pillars, B-pillars, C-pillars framing cabin glazing
        for (float sz : {-1.0f, 1.0f}) {
            body.cylinder({ 0.60f, 0.86f, sz * 0.80f}, { 0.30f, 1.36f, sz * 0.71f}, 0.045f, 6, true);
            body.cylinder({-0.30f, 0.84f, sz * 0.81f}, {-0.32f, 1.36f, sz * 0.72f}, 0.048f, 6, true);
            body.cylinder({-1.56f, 0.88f, sz * 0.79f}, {-1.16f, 1.36f, sz * 0.71f}, 0.058f, 6, true);
            // Subtle flared fender brows over front & rear wheels
            body.bevelBox({a.frontAxleX, 0.68f, sz * 0.90f}, {0.42f, 0.11f, 0.05f}, 0.02f, false, 0.88f);
            body.bevelBox({a.rearAxleX,  0.68f, sz * 0.90f}, {0.42f, 0.11f, 0.05f}, 0.02f, false, 0.88f);
            // Painted mirror shells
            body.bevelBox({0.46f, 0.96f, sz * 0.95f}, {0.08f, 0.055f, 0.10f}, 0.02f, true, 0.90f);
        }

        // Tinted reflective cabin greenhouse glass
        glass.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        addTaperedHull(glass, -1.52f, 0.60f, -1.14f, 0.28f, 0.86f, 1.35f, 0.79f, 0.70f, false, 0.92f);

        // Matte dark bumpers, rocker sills, front grille, dark wheel wells & undertray
        trim.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        trim.bevelBox({ 2.08f, 0.44f, 0.0f}, {0.11f, 0.14f, 0.89f}, 0.03f, true, 0.72f);
        trim.bevelBox({-2.08f, 0.45f, 0.0f}, {0.11f, 0.14f, 0.89f}, 0.03f, true, 0.72f);
        trim.bevelBox({ 2.11f, 0.62f, 0.0f}, {0.04f, 0.10f, 0.48f}, 0.015f, false, 0.76f); // Front grille
        trim.box({0.0f, 0.28f, 0.0f}, {1.92f, 0.05f, 0.78f}, true, 0.60f); // Underbody pan
        for (float sz : {-1.0f, 1.0f}) {
            trim.box({0.0f, 0.30f, sz * 0.89f}, {1.02f, 0.06f, 0.04f}, false, 0.70f); // Side skirt
            trim.cylinder({0.46f, 0.90f, sz * 0.83f}, {0.46f, 0.95f, sz * 0.91f}, 0.022f, 6, false);
        }

        // Chrome accents (grille bar, door handles, dual exhausts)
        chrome.setColor({0.95f, 0.97f, 1.0f}, 1.0f);
        chrome.bevelBox({ 2.14f, 0.64f, 0.0f}, {0.02f, 0.025f, 0.42f}, 0.008f, false, 1.0f);
        chrome.bevelBox({-2.15f, 0.56f, 0.0f}, {0.02f, 0.022f, 0.64f}, 0.008f, false, 1.0f);
        for (float sz : {-1.0f, 1.0f}) {
            chrome.bevelBox({0.02f, 0.78f, sz * 0.90f}, {0.10f, 0.022f, 0.022f}, 0.008f, false, 1.0f);
            chrome.cylinder({-2.06f, 0.30f, sz * 0.46f}, {-2.20f, 0.30f, sz * 0.46f}, 0.036f, 8, true);
        }

        // Front headlights + warm corner markers
        head.setColor({1.0f, 0.98f, 0.90f}, 1.0f);
        for (float sz : {-1.0f, 1.0f}) {
            head.bevelBox({2.09f, 0.67f, sz * 0.65f}, {0.055f, 0.075f, 0.17f}, 0.018f, false, 1.0f);
        }

        // Rear crimson taillights + high-mount brake light strip
        tail.setColor({1.0f, 0.18f, 0.14f}, 1.0f);
        for (float sz : {-1.0f, 1.0f}) {
            tail.bevelBox({-2.09f, 0.72f, sz * 0.63f}, {0.055f, 0.085f, 0.21f}, 0.018f, false, 1.0f);
        }
        tail.bevelBox({-1.22f, 1.32f, 0.0f}, {0.03f, 0.022f, 0.28f}, 0.008f, false, 1.0f);

        a.bodyMesh      = body.build();
        a.glassMesh     = glass.build();
        a.trimMesh      = trim.build();
        a.chromeMesh    = chrome.build();
        a.extraMesh     = extra.build();
        a.headlightMesh = head.build();
        a.taillightMesh = tail.build();
        a.wheelAxleMesh = buildWheelAxleMesh(a.halfWidth - 0.11f, a.wheelRadius, 0.24f);
    }

    // ------------------------------------------------------------------------
    // Style 1: California Coastal Surf-Van / Kombi Wagon w/ Surfboard on Roof
    // ------------------------------------------------------------------------
    {
        auto& a = mCarStyles[1];
        a.halfLen = 2.42f;
        a.halfWidth = 0.96f;
        a.height = 1.92f;
        a.rearBumperOffset = 2.98f;
        a.frontAxleX = 1.44f;
        a.rearAxleX = -1.42f;
        a.wheelRadius = 0.36f;

        MeshBuilder body, glass, trim, chrome, extra, head, tail;
        body.setUVScale(0.55f);
        glass.setUVScale(0.6f);
        trim.setUVScale(0.8f);
        chrome.setUVScale(1.0f);
        extra.setUVScale(0.7f);

        // Two-tone California Surf Bus body: vibrant lower belt + crisp cream upper roof
        body.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        addTaperedHull(body, -2.34f, 2.34f, -2.30f, 2.26f, 0.34f, 1.04f, 0.95f, 0.93f, true, 0.72f);
        // Sculpted upper roof crown (bright sunlit cream-tinted white vertex color)
        body.setColor({0.98f, 0.97f, 0.94f}, 1.0f);
        addTaperedHull(body, -2.18f, 2.02f, -2.02f, 1.84f, 1.66f, 1.88f, 0.87f, 0.78f, false, 0.96f);
        // Vertical window mullions / corner pillars (4 per side)
        for (float sz : {-1.0f, 1.0f}) {
            body.setColor({0.98f, 0.97f, 0.94f}, 1.0f);
            body.cylinder({ 2.24f, 1.02f, sz * 0.90f}, { 1.96f, 1.68f, sz * 0.84f}, 0.052f, 6, true);
            body.cylinder({ 0.72f, 1.02f, sz * 0.91f}, { 0.70f, 1.68f, sz * 0.85f}, 0.046f, 6, true);
            body.cylinder({-0.68f, 1.02f, sz * 0.91f}, {-0.68f, 1.68f, sz * 0.85f}, 0.046f, 6, true);
            body.cylinder({-2.26f, 1.02f, sz * 0.90f}, {-2.14f, 1.68f, sz * 0.84f}, 0.056f, 6, true);
            // Wheel arch eyebrows
            body.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            body.bevelBox({a.frontAxleX, 0.72f, sz * 0.94f}, {0.44f, 0.11f, 0.05f}, 0.02f, false, 0.88f);
            body.bevelBox({a.rearAxleX,  0.72f, sz * 0.94f}, {0.44f, 0.11f, 0.05f}, 0.02f, false, 0.88f);
        }

        // Panoramic wraparound dark cabin glass
        glass.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        addTaperedHull(glass, -2.24f, 2.20f, -2.12f, 1.96f, 1.04f, 1.67f, 0.89f, 0.84f, false, 0.94f);

        // Bumpers, front vent grille, roof rack bars & side mirrors
        trim.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        trim.bevelBox({ 2.36f, 0.44f, 0.0f}, {0.11f, 0.14f, 0.95f}, 0.03f, true, 0.72f);
        trim.bevelBox({-2.36f, 0.44f, 0.0f}, {0.11f, 0.14f, 0.95f}, 0.03f, true, 0.72f);
        trim.bevelBox({ 2.32f, 0.90f, 0.0f}, {0.04f, 0.08f, 0.56f}, 0.012f, false, 0.78f);
        trim.box({0.0f, 0.30f, 0.0f}, {2.16f, 0.05f, 0.84f}, true, 0.60f);
        // Roof rack crossbars + mounting feet
        for (float rx : {-1.10f, 0.85f}) {
            trim.cylinder({rx, 1.91f, -0.78f}, {rx, 1.91f, 0.78f}, 0.024f, 6, true);
            for (float sz : {-1.0f, 1.0f}) {
                trim.cylinder({rx, 1.84f, sz * 0.74f}, {rx, 1.91f, sz * 0.74f}, 0.022f, 6, true);
            }
        }
        for (float sz : {-1.0f, 1.0f}) {
            trim.bevelBox({1.80f, 1.16f, sz * 1.01f}, {0.06f, 0.10f, 0.04f}, 0.015f, true, 0.85f);
            trim.cylinder({1.80f, 1.06f, sz * 0.92f}, {1.80f, 1.14f, sz * 0.99f}, 0.018f, 6, false);
        }

        // Chrome vintage bumper guards, front emblem ring & headlight bezels
        chrome.setColor({0.96f, 0.98f, 1.0f}, 1.0f);
        chrome.bevelBox({ 2.41f, 0.46f, 0.0f}, {0.03f, 0.05f, 0.92f}, 0.012f, false, 1.0f);
        chrome.bevelBox({-2.41f, 0.46f, 0.0f}, {0.03f, 0.05f, 0.92f}, 0.012f, false, 1.0f);
        chrome.cylinder({2.30f, 0.78f, 0.0f}, {2.38f, 0.78f, 0.0f}, 0.13f, 12, true); // Iconic front emblem
        for (float sz : {-1.0f, 1.0f}) {
            chrome.cylinder({2.28f, 0.72f, sz * 0.64f}, {2.37f, 0.72f, sz * 0.64f}, 0.145f, 12, true);
        }

        // Sculpted California Longboard Surfboard strapped onto roof rack!
        {
            // Slightly angled longboard with curved rocker nose, tapered pin tail, racing stripe & skeg fin
            extra.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
            const int segs = 12;
            const float boardLen = 2.75f;
            const float maxHW = 0.29f;
            const float baseY = 1.96f;
            const float zOff = 0.12f;
            for (int i = 0; i < segs; ++i) {
                float u0 = i / (float)segs;
                float u1 = (i + 1) / (float)segs;
                float x0 = lerpf(-boardLen * 0.52f, boardLen * 0.48f, u0);
                float x1 = lerpf(-boardLen * 0.52f, boardLen * 0.48f, u1);
                // Smooth classic longboard planform width (tapered pin tail -> wide mid -> rounded nose)
                float w0 = maxHW * std::pow(std::sin(clampf(u0 * PI, 0.04f, PI - 0.04f)), 0.58f);
                float w1 = maxHW * std::pow(std::sin(clampf(u1 * PI, 0.04f, PI - 0.04f)), 0.58f);
                // Subtle upward nose rocker
                float r0 = (u0 > 0.75f) ? (u0 - 0.75f) * (u0 - 0.75f) * 1.25f : 0.0f;
                float r1 = (u1 > 0.75f) ? (u1 - 0.75f) * (u1 - 0.75f) * 1.25f : 0.0f;
                float thick = 0.042f;
                // Top & bottom beveled slabs per longitudinal slice
                Vec3 a0(x0, baseY + r0 + thick, zOff - w0), a1(x0, baseY + r0 + thick, zOff + w0);
                Vec3 b0(x1, baseY + r1 + thick, zOff - w1), b1(x1, baseY + r1 + thick, zOff + w1);
                Vec3 c0(x0, baseY + r0,         zOff - w0), c1(x0, baseY + r0,         zOff + w0);
                Vec3 d0(x1, baseY + r1,         zOff - w1), d1(x1, baseY + r1,         zOff + w1);
                extra.quad(a0, b0, b1, a1, {0, 1, 0});
                extra.quad(c1, d1, d0, c0, {0, -1, 0});
                extra.quad(c0, d0, b0, a0, {0, 0, -1});
                extra.quad(d1, c1, a1, b1, {0, 0, 1});
            }
            // Crisp white center stringer stripe + upright tail fin
            extra.setColor({0.98f, 0.98f, 0.98f}, 1.0f);
            extra.bevelBox({-0.06f, baseY + 0.052f, zOff}, {1.10f, 0.012f, 0.048f}, 0.004f, false, 1.0f);
            extra.bevelBox({-1.15f, baseY + 0.13f,  zOff}, {0.14f, 0.10f,  0.012f}, 0.004f, false, 0.95f);
        }

        // Iconic round coastal headlights & vertical red van taillights
        head.setColor({1.0f, 0.96f, 0.86f}, 1.0f);
        for (float sz : {-1.0f, 1.0f}) {
            head.cylinder({2.33f, 0.72f, sz * 0.64f}, {2.39f, 0.72f, sz * 0.64f}, 0.12f, 12, true);
        }
        tail.setColor({1.0f, 0.16f, 0.12f}, 1.0f);
        for (float sz : {-1.0f, 1.0f}) {
            tail.bevelBox({-2.36f, 0.80f, sz * 0.76f}, {0.045f, 0.19f, 0.09f}, 0.015f, false, 1.0f);
        }

        a.bodyMesh      = body.build();
        a.glassMesh     = glass.build();
        a.trimMesh      = trim.build();
        a.chromeMesh    = chrome.build();
        a.extraMesh     = extra.build();
        a.headlightMesh = head.build();
        a.taillightMesh = tail.build();
        a.wheelAxleMesh = buildWheelAxleMesh(a.halfWidth - 0.11f, a.wheelRadius, 0.25f);
    }

    // ------------------------------------------------------------------------
    // Style 2: California Coastal Pickup Truck (Open Bed + Chrome Rollbar + Cooler)
    // ------------------------------------------------------------------------
    {
        auto& a = mCarStyles[2];
        a.halfLen = 2.52f;
        a.halfWidth = 0.99f;
        a.height = 1.72f;
        a.rearBumperOffset = 3.08f;
        a.frontAxleX = 1.54f;
        a.rearAxleX = -1.46f;
        a.wheelRadius = 0.40f;

        MeshBuilder body, glass, trim, chrome, extra, head, tail;
        body.setUVScale(0.55f);
        glass.setUVScale(0.6f);
        trim.setUVScale(0.8f);
        chrome.setUVScale(1.0f);
        extra.setUVScale(0.7f);

        body.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        // Front hood + engine bay + cab lower body
        addTaperedHull(body, -0.36f, 2.40f, -0.36f, 2.34f, 0.42f, 1.06f, 0.98f, 0.94f, true, 0.72f);
        // Sculpted cab roof
        addTaperedHull(body, -0.34f, 0.82f, -0.26f, 0.68f, 1.60f, 1.72f, 0.84f, 0.78f, false, 0.96f);
        // Open pickup bed side walls + closed rear tailgate!
        for (float sz : {-1.0f, 1.0f}) {
            body.bevelBox({-1.40f, 0.74f, sz * 0.91f}, {1.06f, 0.32f, 0.08f}, 0.025f, true, 0.76f);
            // Muscular flared fender arches
            body.bevelBox({a.frontAxleX, 0.82f, sz * 0.98f}, {0.48f, 0.12f, 0.06f}, 0.025f, false, 0.88f);
            body.bevelBox({a.rearAxleX,  0.82f, sz * 0.98f}, {0.48f, 0.12f, 0.06f}, 0.025f, false, 0.88f);
            // Cab A-pillars & B-pillars
            body.cylinder({ 0.94f, 1.05f, sz * 0.88f}, { 0.74f, 1.62f, sz * 0.82f}, 0.048f, 6, true);
            body.cylinder({-0.30f, 1.05f, sz * 0.88f}, {-0.28f, 1.62f, sz * 0.82f}, 0.056f, 6, true);
        }
        // Rear tailgate
        body.bevelBox({-2.38f, 0.74f, 0.0f}, {0.075f, 0.32f, 0.89f}, 0.025f, true, 0.76f);

        // Cab glass (windshield, side windows, rear cab slider window)
        glass.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        addTaperedHull(glass, -0.32f, 0.94f, -0.26f, 0.72f, 1.05f, 1.61f, 0.88f, 0.81f, false, 0.92f);

        // Heavy-duty bumpers, dark bed-liner floor, grille, running boards & mirrors
        trim.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        trim.bevelBox({ 2.42f, 0.50f, 0.0f}, {0.12f, 0.15f, 0.98f}, 0.03f, true, 0.72f);
        trim.bevelBox({-2.44f, 0.50f, 0.0f}, {0.12f, 0.14f, 0.98f}, 0.03f, true, 0.72f);
        trim.bevelBox({ 2.41f, 0.82f, 0.0f}, {0.04f, 0.16f, 0.62f}, 0.015f, false, 0.75f); // Truck grille
        trim.box({-1.40f, 0.50f, 0.0f}, {0.98f, 0.08f, 0.84f}, true, 0.66f); // Sprayed dark bed liner
        trim.box({0.0f, 0.36f, 0.0f}, {2.24f, 0.06f, 0.84f}, true, 0.60f);   // Chassis frame
        for (float sz : {-1.0f, 1.0f}) {
            trim.bevelBox({0.24f, 0.38f, sz * 0.96f}, {0.72f, 0.04f, 0.09f}, 0.012f, true, 0.75f); // Side step
            trim.bevelBox({0.80f, 1.24f, sz * 1.04f}, {0.06f, 0.12f, 0.045f}, 0.015f, true, 0.85f);
            trim.cylinder({0.80f, 1.14f, sz * 0.92f}, {0.80f, 1.22f, sz * 1.02f}, 0.020f, 6, false);
        }

        // Polished Chrome Rollbar behind cab + grille bars + step bumper chrome!
        chrome.setColor({0.96f, 0.98f, 1.0f}, 1.0f);
        chrome.cylinder({-0.46f, 1.05f, -0.82f}, {-0.46f, 1.66f, -0.74f}, 0.048f, 8, true);
        chrome.cylinder({-0.46f, 1.05f,  0.82f}, {-0.46f, 1.66f,  0.74f}, 0.048f, 8, true);
        chrome.cylinder({-0.46f, 1.66f, -0.74f}, {-0.46f, 1.66f,  0.74f}, 0.048f, 8, true);
        // Rear diagonal rollbar braces into truck bed
        chrome.cylinder({-0.46f, 1.60f, -0.74f}, {-1.26f, 1.04f, -0.82f}, 0.040f, 8, true);
        chrome.cylinder({-0.46f, 1.60f,  0.74f}, {-1.26f, 1.04f,  0.82f}, 0.040f, 8, true);
        // Chrome grille slats & rear bumper top
        chrome.bevelBox({ 2.45f, 0.86f, 0.0f}, {0.02f, 0.025f, 0.58f}, 0.008f, false, 1.0f);
        chrome.bevelBox({ 2.45f, 0.78f, 0.0f}, {0.02f, 0.025f, 0.58f}, 0.008f, false, 1.0f);
        chrome.bevelBox({-2.50f, 0.56f, 0.0f}, {0.04f, 0.03f, 0.90f}, 0.01f, false, 1.0f);

        // Beach gear in open truck bed (cooler + strapped gear box)
        extra.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        extra.bevelBox({-0.96f, 0.78f, -0.34f}, {0.32f, 0.22f, 0.26f}, 0.03f, false, 0.88f);
        extra.setColor({0.98f, 0.98f, 0.98f}, 1.0f);
        extra.bevelBox({-0.96f, 1.01f, -0.34f}, {0.33f, 0.035f, 0.27f}, 0.012f, false, 1.0f); // White cooler lid
        extra.setColor({0.95f, 0.78f, 0.22f}, 1.0f);
        extra.bevelBox({-1.66f, 0.72f,  0.28f}, {0.42f, 0.16f, 0.30f}, 0.025f, false, 0.86f); // Gear crate

        // Bold wide truck headlights + auxiliary rollbar lamps + tall red taillights
        head.setColor({1.0f, 0.97f, 0.88f}, 1.0f);
        for (float sz : {-1.0f, 1.0f}) {
            head.bevelBox({2.41f, 0.83f, sz * 0.76f}, {0.055f, 0.11f, 0.16f}, 0.018f, false, 1.0f);
            head.cylinder({-0.46f, 1.76f, sz * 0.36f}, {-0.38f, 1.76f, sz * 0.36f}, 0.075f, 10, true);
        }
        tail.setColor({1.0f, 0.16f, 0.12f}, 1.0f);
        for (float sz : {-1.0f, 1.0f}) {
            tail.bevelBox({-2.44f, 0.82f, sz * 0.84f}, {0.05f, 0.20f, 0.09f}, 0.015f, false, 1.0f);
        }

        a.bodyMesh      = body.build();
        a.glassMesh     = glass.build();
        a.trimMesh      = trim.build();
        a.chromeMesh    = chrome.build();
        a.extraMesh     = extra.build();
        a.headlightMesh = head.build();
        a.taillightMesh = tail.build();
        a.wheelAxleMesh = buildWheelAxleMesh(a.halfWidth - 0.11f, a.wheelRadius, 0.28f);
    }
}

// ============================================================================
// 2. Animated Waterfront Seagull Meshes (Body + Flapping Left/Right Wings)
// ============================================================================

void LivingWorld::buildSeagullMeshes() {
    // Sleek Western Gull body (snow-white breast, soft gull-grey mantle, fanned tail, yellow-orange beak)
    {
        MeshBuilder mb;
        mb.setUVScale(1.0f);
        mb.setColor({0.96f, 0.96f, 0.95f}, 1.0f);
        std::vector<Vec2> bodyProf = {
            {0.010f, -0.26f},
            {0.055f, -0.14f},
            {0.095f,  0.00f},
            {0.092f,  0.11f},
            {0.058f,  0.20f},
            {0.018f,  0.25f}
        };
        mb.lathe({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, bodyProf, 10, true, true);

        // Head
        mb.setColor({0.98f, 0.98f, 0.97f}, 1.0f);
        mb.sphere({0.25f, 0.055f, 0.0f}, 0.058f, 10, 8);
        // Dark gull eyes
        mb.setColor({0.10f, 0.10f, 0.12f}, 1.0f);
        mb.sphere({0.285f, 0.072f, -0.040f}, 0.013f, 6, 4);
        mb.sphere({0.285f, 0.072f,  0.040f}, 0.013f, 6, 4);
        // Golden-orange beak
        mb.setColor({0.96f, 0.66f, 0.14f}, 1.0f);
        mb.cone({0.295f, 0.045f, 0.0f}, {0.435f, 0.030f, 0.0f}, 0.022f, 8, true);
        // Fanned white tail feathers
        mb.setColor({0.95f, 0.96f, 0.97f}, 1.0f);
        addTaperedHull(mb, -0.42f, -0.18f, -0.42f, -0.18f, -0.014f, 0.014f, 0.11f, 0.11f, true, 0.92f);

        mGullBody = mb.build();
    }

    // Cambered 2-segment swept gull wings (white/gull-grey inner arm + charcoal primary wingtips!)
    auto buildWing = [](float sideSign) -> Mesh {
        MeshBuilder mb;
        mb.setUVScale(1.0f);

        // 4 spanwise cross-section stations from shoulder (z=0) -> wrist -> outer primary -> tip
        struct Station {
            float z, xLead, xTrail, yArch, thick;
            Vec3 col;
        };
        const Station st[4] = {
            {0.00f * sideSign,  0.11f, -0.12f,  0.00f, 0.024f, {0.82f, 0.85f, 0.89f}},
            {0.28f * sideSign,  0.14f, -0.08f,  0.05f, 0.018f, {0.72f, 0.76f, 0.82f}},
            {0.56f * sideSign,  0.05f, -0.14f, -0.01f, 0.012f, {0.26f, 0.28f, 0.32f}},
            {0.76f * sideSign, -0.07f, -0.16f, -0.05f, 0.006f, {0.16f, 0.18f, 0.21f}}
        };

        for (int i = 0; i < 3; ++i) {
            const auto& a = st[i];
            const auto& b = st[i + 1];
            mb.setColor(b.col, 1.0f);

            Vec3 aLT(a.xLead,  a.yArch + a.thick, a.z), aTT(a.xTrail, a.yArch + a.thick * 0.4f, a.z);
            Vec3 bLT(b.xLead,  b.yArch + b.thick, b.z), bTT(b.xTrail, b.yArch + b.thick * 0.4f, b.z);
            Vec3 aLB(a.xLead,  a.yArch - a.thick * 0.5f, a.z), aTB(a.xTrail, a.yArch - a.thick * 0.2f, a.z);
            Vec3 bLB(b.xLead,  b.yArch - b.thick * 0.5f, b.z), bTB(b.xTrail, b.yArch - b.thick * 0.2f, b.z);

            // Top surface (+Y), Bottom surface (-Y), Leading edge (+X), Trailing edge (-X)
            mb.quad(aLT, bLT, bTT, aTT, {0,  1, 0});
            mb.quad(aTB, bTB, bLB, aLB, {0, -1, 0});
            mb.quad(aLB, bLB, bLT, aLT, {1,  0, 0});
            mb.quad(aTT, bTT, bTB, aTB, {-1, 0, 0});
        }
        return mb.build();
    };

    mGullWingL = buildWing(-1.0f);
    mGullWingR = buildWing( 1.0f);
}

// ============================================================================
// 3. Observatory Hill Deathrace Glowing Checkpoint Gate Arches
// ============================================================================

void LivingWorld::buildRaceGateMeshes() {
    // Racing truss pylon (placed at left & right sides of each gate)
    {
        MeshBuilder mb;
        mb.setUVScale(0.6f);
        // Heavy chamfered plinth base extended into banked mountain shoulders (zero floating!)
        mb.setColor({0.22f, 0.24f, 0.28f}, 1.0f);
        mb.bevelBox({0.0f, -0.25f, 0.0f}, {0.36f, 0.61f, 0.36f}, 0.04f, false, 0.72f);
        // Twin steel vertical truss masts
        mb.setColor({0.34f, 0.38f, 0.44f}, 1.0f);
        mb.cylinder({-0.16f, 0.30f, 0.0f}, {-0.14f, 5.40f, 0.0f}, 0.075f, 8, true);
        mb.cylinder({ 0.16f, 0.30f, 0.0f}, { 0.14f, 5.40f, 0.0f}, 0.075f, 8, true);
        // Diagonal racing truss lattice
        for (int i = 0; i < 6; ++i) {
            float y0 = 0.45f + i * 0.80f;
            float y1 = y0 + 0.80f;
            mb.cylinder({-0.15f, y0, 0.0f}, { 0.15f, y1, 0.0f}, 0.032f, 6, false);
            mb.cylinder({ 0.15f, y0, 0.0f}, {-0.15f, y1, 0.0f}, 0.032f, 6, false);
        }
        // Stylized top beacon housing cap
        mb.bevelBox({0.0f, 5.48f, 0.0f}, {0.26f, 0.14f, 0.24f}, 0.03f, true, 0.90f);
        mGatePillar = mb.build();
    }

    // Vertical luminous LED energy beacon strips & top rings mounted on each pylon
    {
        MeshBuilder mb;
        mb.setUVScale(1.0f);
        mb.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        mb.bevelBox({0.0f, 2.85f, 0.0f}, {0.065f, 2.40f, 0.14f}, 0.015f, false, 1.0f);
        // Glowing beacon rings at top of pylon
        mb.cylinder({0.0f, 5.62f, 0.0f}, {0.0f, 5.95f, 0.0f}, 0.18f, 12, true);
        mb.cylinder({0.0f, 4.90f, 0.0f}, {0.0f, 5.05f, 0.0f}, 0.23f, 12, true);
        mGateBeacon = mb.build();
    }

    // Unit-width (Z in [-0.5, +0.5]) glowing overhead arch header + road threshold strip
    {
        MeshBuilder mb;
        mb.setUVScale(1.0f);
        mb.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        // Main luminous overhead gate beam at y = 5.25m
        mb.bevelBox({0.0f, 5.25f, 0.0f}, {0.14f, 0.22f, 0.50f}, 0.03f, true, 1.0f);
        // Slim secondary accent rail underneath
        mb.bevelBox({0.0f, 4.82f, 0.0f}, {0.06f, 0.055f, 0.48f}, 0.015f, true, 1.0f);
        // Ground luminous finish/split threshold bar spanning the highway cleanly
        mb.bevelBox({0.0f, 0.05f, 0.0f}, {0.20f, 0.028f, 0.49f}, 0.008f, false, 1.0f);
        mGateBeam = mb.build();
    }

    // Floating directional chevron indicator hovering above gate center (points +X!)
    {
        MeshBuilder mb;
        mb.setUVScale(1.0f);
        mb.setColor({1.0f, 1.0f, 1.0f}, 1.0f);
        for (float ox : {-0.45f, 0.35f}) {
            Vec3 tip(ox + 0.42f, 6.20f, 0.0f);
            Vec3 wL (ox - 0.18f, 6.20f, -0.58f);
            Vec3 wR (ox - 0.18f, 6.20f,  0.58f);
            mb.cylinder(wL, tip, 0.085f, 8, true);
            mb.cylinder(wR, tip, 0.085f, 8, true);
        }
        mGateChevron = mb.build();
    }
}

// ============================================================================
// 4. Skate 3 Object Dropper Hologram Preview Meshes (5 Obstacles)
//    0=Kicker, 1=Quarterpipe, 2=Flatbar, 3=Ledge, 4=Funbox
// ============================================================================

void LivingWorld::buildDropperMeshes() {
    // 0: Kicker Ramp — x in [-1.70, +1.70] (L=3.40m, y(u)=0.95*(0.35u+0.65u^2)), z in [-1.60, +1.60], H=0.95m
    {
        const float run = 3.40f, w = 3.20f, h = 0.95f;
        const float hx = run * 0.5f, hz = w * 0.5f;
        auto kickerY = [h](float u) -> float {
            return h * (0.35f * u + 0.65f * u * u);
        };

        MeshBuilder solid, wire;
        solid.setColor({0.20f, 0.90f, 1.0f}, 1.0f);
        solid.curvedRampProfile({-hx, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, w, run, 10,
            [&](float u, float& outY, float& outSlope) {
                outY = kickerY(u);
                outSlope = h * (0.35f + 1.30f * u) / run;
            },
            true, false, true, 0.0f);

        wire.setColor({0.35f, 0.98f, 1.0f}, 1.0f);
        const int segs = 8;
        Vec3 prevL(-hx, 0.03f, -hz), prevR(-hx, 0.03f, hz);
        addWireEdge(wire, prevL, prevR);
        for (int i = 1; i <= segs; ++i) {
            float u = i / (float)segs;
            float rx = lerpf(-hx, hx, u);
            float ry = std::max(0.03f, kickerY(u));
            Vec3 curL(rx, ry, -hz), curR(rx, ry, hz);
            addWireEdge(wire, prevL, curL);
            addWireEdge(wire, prevR, curR);
            if (i % 2 == 0 && i < segs) {
                addWireEdge(wire, curL, curR, 0.015f);
            }
            prevL = curL; prevR = curR;
        }
        // Highlighted launch lip, back wall & bottom footprint
        addWireEdge(wire, { hx, h, -hz}, { hx, h, hz}, 0.034f);
        addWireEdge(wire, { hx, 0.03f, -hz}, { hx, h, -hz});
        addWireEdge(wire, { hx, 0.03f,  hz}, { hx, h,  hz});
        addWireEdge(wire, {-hx, 0.03f, -hz}, { hx, 0.03f, -hz});
        addWireEdge(wire, {-hx, 0.03f,  hz}, { hx, 0.03f,  hz});
        addWireEdge(wire, { hx, 0.03f, -hz}, { hx, 0.03f,  hz});
        addGroundDirectionArrow(wire, hx, hz);

        mDropperSolid[0] = solid.build();
        mDropperWire[0]  = wire.build();
    }

    // 1: Quarterpipe — x in [-1.85, +1.85] (run=2.60m k=0.945 -> lip x=+0.75, deck=1.10m), z in [-2.10, +2.10], H=1.75m
    {
        const float run = 2.60f, deck = 1.10f, w = 4.20f, h = 1.75f;
        const float totalX = run + deck; // 3.70m
        const float x0 = -totalX * 0.5f; // -1.85m
        const float xLip = x0 + run;     // +0.75m
        const float xBack = x0 + totalX; // +1.85m
        const float hz = w * 0.5f;       //  2.10m
        const float k = 0.945f;
        const float denom = 1.0f - std::sqrt(1.0f - k * k);

        MeshBuilder solid, wire;
        solid.setColor({0.20f, 0.90f, 1.0f}, 1.0f);
        solid.quarterPipe({x0, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, w, run, h, 12, k, deck, true, true);

        wire.setColor({0.35f, 0.98f, 1.0f}, 1.0f);
        const int segs = 10;
        Vec3 prevL(x0, 0.03f, -hz), prevR(x0, 0.03f, hz);
        addWireEdge(wire, prevL, prevR);
        for (int i = 1; i <= segs; ++i) {
            float u = i / (float)segs;
            float s = k * u;
            float y = std::max(0.03f, h * (1.0f - std::sqrt(std::max(1e-5f, 1.0f - s * s))) / denom);
            float x = x0 + u * run;
            Vec3 curL(x, y, -hz), curR(x, y, hz);
            addWireEdge(wire, prevL, curL);
            addWireEdge(wire, prevR, curR);
            if (i % 2 == 0 && i < segs) addWireEdge(wire, curL, curR, 0.016f);
            prevL = curL; prevR = curR;
        }
        // Highlighted coping bar at x=+0.75, y=1.785 + top deck frame
        addWireEdge(wire, {xLip, 1.785f, -hz}, {xLip, 1.785f, hz}, 0.042f);
        addWireEdge(wire, {xLip, h, -hz}, {xBack, h, -hz});
        addWireEdge(wire, {xLip, h,  hz}, {xBack, h,  hz});
        addWireEdge(wire, {xBack, h, -hz}, {xBack, h, hz});
        addWireEdge(wire, {xBack, 0.03f, -hz}, {xBack, h, -hz});
        addWireEdge(wire, {xBack, 0.03f,  hz}, {xBack, h,  hz});
        addWireEdge(wire, {x0, 0.03f, -hz}, {xBack, 0.03f, -hz});
        addWireEdge(wire, {x0, 0.03f,  hz}, {xBack, 0.03f,  hz});
        addWireEdge(wire, {xBack, 0.03f, -hz}, {xBack, 0.03f, hz});
        addGroundDirectionArrow(wire, totalX * 0.5f, hz);

        mDropperSolid[1] = solid.build();
        mDropperWire[1]  = wire.build();
    }

    // 2: Flatbar Grind Rail — x in [-2.40, +2.40] (L=4.80m), z in [-0.14, +0.14], rail at y=0.48m (r=0.042m)
    {
        const float hx = 2.40f, h = 0.48f, rRail = 0.042f;
        MeshBuilder solid, wire;
        solid.setColor({0.25f, 0.92f, 1.0f}, 1.0f);
        solid.tubeRail({-hx, h, 0.0f}, {hx, h, 0.0f}, rRail, 0.0f, 0.0f, 1, 10, true, true);

        wire.setColor({0.35f, 0.98f, 1.0f}, 1.0f);
        addWireEdge(wire, {-hx, h, 0.0f}, {hx, h, 0.0f}, rRail);
        for (float px : {-hx + 0.16f, 0.0f, hx - 0.16f}) {
            addWireEdge(wire, {px, 0.03f, 0.0f}, {px, h, 0.0f}, 0.026f);
            addWireEdge(wire, {px, 0.04f, -0.14f}, {px, 0.04f, 0.14f}, 0.022f);
        }
        addGroundDirectionArrow(wire, hx, 0.30f);

        mDropperSolid[2] = solid.build();
        mDropperWire[2]  = wire.build();
    }

    // 3: Waxed Street Ledge — x in [-2.20, +2.20] (L=4.40m), z in [-0.60, +0.60] (W=1.20m), H=0.50m
    {
        const float hx = 2.20f, hz = 0.60f, h = 0.50f;
        MeshBuilder solid, wire;
        solid.setColor({0.20f, 0.90f, 1.0f}, 1.0f);
        solid.bevelBox({0.0f, h * 0.5f, 0.0f}, {hx, h * 0.5f, hz}, 0.035f, false, 0.85f);

        wire.setColor({0.35f, 0.98f, 1.0f}, 1.0f);
        addWireBox(wire, {-hx, 0.03f, -hz}, {hx, h, hz}, 0.024f, true);
        // Highlight both waxed coping edges!
        addWireEdge(wire, {-hx, h, -hz}, {hx, h, -hz}, 0.034f);
        addWireEdge(wire, {-hx, h,  hz}, {hx, h,  hz}, 0.034f);
        addGroundDirectionArrow(wire, hx, hz);

        mDropperSolid[3] = solid.build();
        mDropperWire[3]  = wire.build();
    }

    // 4: A-Frame Funbox — x in [-3.40, +3.40] (ramps 2.20m, flat deck [-1.20,+1.20]), z in [-1.70,+1.70], H=0.85m
    //    + up-flat-down side rail at z=+1.45 (+0.34m above ramp/deck, peak y=1.19m)!
    {
        const float slopeRun = 2.20f, hDeck = 1.20f, w = 3.40f, h = 0.85f;
        const float hx = hDeck + slopeRun; // 3.40m
        const float hz = w * 0.5f;         // 1.70m
        const float railZ = 1.45f;
        const float railOff = 0.34f;
        const float railPeak = h + railOff; // 1.19m

        MeshBuilder solid, wire;
        solid.setColor({0.20f, 0.90f, 1.0f}, 1.0f);
        solid.bevelBox({0.0f, h * 0.5f, 0.0f}, {hDeck, h * 0.5f, hz}, 0.025f, false, 0.85f);
        solid.bank({-hx, 0.0f, 0.0f}, { 1.0f, 0.0f, 0.0f}, w, slopeRun, h, true, false);
        solid.bank({ hx, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, w, slopeRun, h, true, false);
        // Up-flat-down side rail at z = +1.45
        solid.tubeRail({-hx, railOff, railZ}, {-hDeck, railPeak, railZ}, 0.036f, 0.0f, h, 0, 8, true, true);
        solid.tubeRail({-hDeck, railPeak, railZ}, { hDeck, railPeak, railZ}, 0.036f, h, h, 0, 8, false, true);
        solid.tubeRail({ hDeck, railPeak, railZ}, { hx, railOff, railZ}, 0.036f, h, 0.0f, 0, 8, false, true);

        wire.setColor({0.35f, 0.98f, 1.0f}, 1.0f);
        // Flat top deck wireframe
        addWireBox(wire, {-hDeck, 0.03f, -hz}, {hDeck, h, hz}, 0.022f, true);
        // Entry & exit bank wireframe edges + scanlines
        for (float sz : {-hz, hz}) {
            addWireEdge(wire, {-hx, 0.03f, sz}, {-hDeck, h, sz});
            addWireEdge(wire, { hx, 0.03f, sz}, { hDeck, h, sz});
            addWireEdge(wire, {-hx, 0.03f, sz}, {-hDeck, 0.03f, sz});
            addWireEdge(wire, { hx, 0.03f, sz}, { hDeck, 0.03f, sz});
        }
        addWireEdge(wire, {-hx, 0.03f, -hz}, {-hx, 0.03f, hz});
        addWireEdge(wire, { hx, 0.03f, -hz}, { hx, 0.03f, hz});
        addWireEdge(wire, {-hx + slopeRun * 0.5f, h * 0.5f, -hz}, {-hx + slopeRun * 0.5f, h * 0.5f, hz}, 0.015f);
        addWireEdge(wire, { hx - slopeRun * 0.5f, h * 0.5f, -hz}, { hx - slopeRun * 0.5f, h * 0.5f, hz}, 0.015f);
        // Up-flat-down side rail highlight at z = +1.45!
        addWireEdge(wire, {-hx,    railOff,  railZ}, {-hDeck, railPeak, railZ}, 0.036f);
        addWireEdge(wire, {-hDeck, railPeak, railZ}, { hDeck, railPeak, railZ}, 0.036f);
        addWireEdge(wire, { hDeck, railPeak, railZ}, { hx,    railOff,  railZ}, 0.036f);
        addWireEdge(wire, {-hx,    0.03f,    railZ}, {-hx,    railOff,  railZ}, 0.022f);
        addWireEdge(wire, {-hDeck, h,        railZ}, {-hDeck, railPeak, railZ}, 0.022f);
        addWireEdge(wire, { hDeck, h,        railZ}, { hDeck, railPeak, railZ}, 0.022f);
        addWireEdge(wire, { hx,    0.03f,    railZ}, { hx,    railOff,  railZ}, 0.022f);
        addGroundDirectionArrow(wire, hx, hz);

        mDropperSolid[4] = solid.build();
        mDropperWire[4]  = wire.build();
    }
}

void LivingWorld::buildSecretCollectibleMeshes() {
    // 1) Sculpted Golden Skate Deck (oversized 1.35x collectible scale so it gleams unmistakably!)
    //    Local frame: +X = nose, -X = tail, +Y = grip/top, +Z = right side.
    {
        MeshBuilder mb;
        mb.setUVScale(1.0f);

        // Main flat-concave golden maple deck waist
        mb.setColor({1.00f, 0.84f, 0.24f}, 1.0f);
        mb.bevelBox({0.0f, 0.0f, 0.0f}, {0.32f, 0.015f, 0.145f}, 0.008f, true, 0.92f);

        // Upturned nose (+X) and tail (-X) kick panels (tapered rounded silhouette)
        mb.setColor({1.00f, 0.90f, 0.36f}, 1.0f);
        addTaperedHull(mb,  0.30f,  0.54f,  0.31f,  0.53f, -0.014f, 0.058f, 0.140f, 0.095f, true, 0.92f);
        addTaperedHull(mb, -0.54f, -0.30f, -0.53f, -0.31f, -0.014f, 0.058f, 0.095f, 0.140f, true, 0.92f);

        // Rounded nose/tail crown tips
        mb.setColor({1.00f, 0.93f, 0.45f}, 1.0f);
        mb.cylinder({ 0.51f, 0.044f, 0.0f}, { 0.51f, 0.068f, 0.0f}, 0.088f, 12, true);
        mb.cylinder({-0.51f, 0.044f, 0.0f}, {-0.51f, 0.068f, 0.0f}, 0.088f, 12, true);

        // Subtle dark-gold top grip strip with golden center stripe
        mb.setColor({0.36f, 0.28f, 0.06f}, 0.95f);
        mb.bevelBox({0.0f, 0.018f, 0.0f}, {0.29f, 0.004f, 0.125f}, 0.002f, false, 0.96f);
        mb.setColor({1.00f, 0.95f, 0.62f}, 1.0f);
        mb.bevelBox({0.0f, 0.022f, 0.0f}, {0.26f, 0.003f, 0.026f}, 0.001f, false, 1.0f);

        // Bright champagne-gold metallic trucks & axles underneath (-Y)
        for (float tx : {-0.23f, 0.23f}) {
            mb.setColor({0.98f, 0.88f, 0.52f}, 1.0f);
            // Baseplate + hanger
            mb.bevelBox({tx, -0.032f, 0.0f}, {0.038f, 0.018f, 0.044f}, 0.005f, true, 0.90f);
            mb.cylinder({tx, -0.072f, -0.135f}, {tx, -0.072f, 0.135f}, 0.014f, 8, true);
            // 2 glowing ivory-gold urethane wheels per truck
            mb.setColor({1.00f, 0.97f, 0.82f}, 1.0f);
            mb.cylinder({tx, -0.072f, -0.145f}, {tx, -0.072f, -0.095f}, 0.040f, 12, true);
            mb.cylinder({tx, -0.072f,  0.095f}, {tx, -0.072f,  0.145f}, 0.040f, 12, true);
        }

        mSecretDeck = mb.build();
    }

    // 2) Translucent Golden Beacon Light Column + Concentric Halo Rings (rendered in Pass 2e2!)
    {
        MeshBuilder mb;
        mb.setUVScale(1.0f);

        // Open vertical tapered octagonal golden beam rising from y=0 to y=11.0m
        constexpr int SEGS = 12;
        const float rBot = 0.52f;
        const float rMid = 0.26f;
        const float rTop = 0.07f;
        const float yBot = 0.0f;
        const float yMid = 3.2f;
        const float yTop = 11.5f;

        auto emitRingBand = [&](float y0, float r0, float y1, float r1,
                                const Vec3& col0, const Vec3& col1) {
            for (int i = 0; i < SEGS; ++i) {
                float a0 = (i / (float)SEGS) * TAU;
                float a1 = ((i + 1) / (float)SEGS) * TAU;
                float c0 = std::cos(a0), s0 = std::sin(a0);
                float c1 = std::cos(a1), s1 = std::sin(a1);
                Vec3 p00(c0 * r0, y0, s0 * r0);
                Vec3 p10(c1 * r0, y0, s1 * r0);
                Vec3 p11(c1 * r1, y1, s1 * r1);
                Vec3 p01(c0 * r1, y1, s0 * r1);
                Vec3 n((c0 + c1) * 0.5f, 0.0f, (s0 + s1) * 0.5f);
                n = n.normalized();
                mb.setColor((col0 + col1) * 0.5f, 1.0f);
                mb.quadUV(p00, p10, p11, p01, n,
                          {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f});
            }
        };

        emitRingBand(yBot, rBot, yMid, rMid, {1.00f, 0.86f, 0.26f}, {1.00f, 0.78f, 0.16f});
        emitRingBand(yMid, rMid, yTop, rTop, {1.00f, 0.78f, 0.16f}, {0.95f, 0.65f, 0.10f});

        // Glowing golden base ring & mid hovering halo ring around the floating deck
        auto emitHaloRing = [&](float yRing, float rIn, float rOut, const Vec3& col) {
            mb.setColor(col, 1.0f);
            for (int i = 0; i < 16; ++i) {
                float a0 = (i / 16.0f) * TAU;
                float a1 = ((i + 1) / 16.0f) * TAU;
                float c0 = std::cos(a0), s0 = std::sin(a0);
                float c1 = std::cos(a1), s1 = std::sin(a1);
                Vec3 i0(c0 * rIn,  yRing, s0 * rIn);
                Vec3 o0(c0 * rOut, yRing, s0 * rOut);
                Vec3 o1(c1 * rOut, yRing, s1 * rOut);
                Vec3 i1(c1 * rIn,  yRing, s1 * rIn);
                mb.quadUV(i0, o0, o1, i1, {0.0f, 1.0f, 0.0f},
                          {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f});
            }
        };

        emitHaloRing(0.06f, 0.55f, 0.92f, {1.00f, 0.85f, 0.22f});
        emitHaloRing(1.05f, 0.66f, 0.78f, {1.00f, 0.94f, 0.48f});

        mSecretAura = mb.build();
    }
}

// ============================================================================
// Default Fallback Traffic Lanes, AI Skater Paths & Seagulls
// ============================================================================

void LivingWorld::initDefaultTrafficLanes(const World& world) {
    (void)world;
    mTrafficLanes.clear();

    // Lane 0: Oceanview Blvd E-W Coastal Boulevard closed coastal loop (Z=88.2 east, Z=81.8 west)
    {
        RoadLane lane;
        lane.closed = true;
        lane.speed = 12.2f;
        lane.waypoints = {
            {-166.0f, 0.0f, 88.2f},
            { -90.0f, 0.0f, 88.2f},
            {   0.0f, 0.0f, 88.2f},
            {  90.0f, 0.0f, 88.2f},
            { 166.0f, 0.0f, 88.2f},
            { 170.0f, 0.0f, 85.0f},
            { 166.0f, 0.0f, 81.8f},
            {  90.0f, 0.0f, 81.8f},
            {   0.0f, 0.0f, 81.8f},
            { -90.0f, 0.0f, 81.8f},
            {-166.0f, 0.0f, 81.8f},
            {-170.0f, 0.0f, 85.0f}
        };
        LaneData ld;
        buildLaneData(lane, ld);
        mTrafficLanes.push_back(std::move(ld));
    }

    // Lane 1: Carverton Ave N-S Arterial Loop (X=-88.8 north, X=-95.2 south)
    {
        RoadLane lane;
        lane.closed = true;
        lane.speed = 10.6f;
        lane.waypoints = {
            {-88.8f, 0.0f,   76.0f},
            {-88.8f, 0.0f,    0.0f},
            {-88.8f, 0.0f,  -60.0f},
            {-88.8f, 0.0f, -134.0f},
            {-92.0f, 0.0f, -138.0f},
            {-95.2f, 0.0f, -134.0f},
            {-95.2f, 0.0f,  -60.0f},
            {-95.2f, 0.0f,    0.0f},
            {-95.2f, 0.0f,   76.0f},
            {-92.0f, 0.0f,   80.0f}
        };
        LaneData ld;
        buildLaneData(lane, ld);
        mTrafficLanes.push_back(std::move(ld));
    }

    // Lane 2: Memorial Way E-W Mid-City Loop (Z=-54.8 east, Z=-61.2 west)
    {
        RoadLane lane;
        lane.closed = true;
        lane.speed = 10.2f;
        lane.waypoints = {
            {-82.0f, 0.0f, -54.8f},
            {  0.0f, 0.0f, -54.8f},
            { 82.0f, 0.0f, -54.8f},
            { 86.0f, 0.0f, -58.0f},
            { 82.0f, 0.0f, -61.2f},
            {  0.0f, 0.0f, -61.2f},
            {-82.0f, 0.0f, -61.2f},
            {-86.0f, 0.0f, -58.0f}
        };
        LaneData ld;
        buildLaneData(lane, ld);
        mTrafficLanes.push_back(std::move(ld));
    }
}

void LivingWorld::initDefaultAiPaths(const World& world) {
    (void)world;
    mAiPaths.clear();

    auto addPath = [&](std::vector<Vec3> pts, float spd) {
        RoadLane src;
        src.waypoints = std::move(pts);
        src.closed = true;
        src.speed = spd;
        LaneData ld;
        buildLaneData(src, ld);
        mAiPaths.push_back(std::move(ld));
    };

    // 1. Downtown Plaza Mid-North Flow Loop
    addPath({
        {-74.0f, 0.0f,  -6.0f}, {-22.0f, 0.0f,  -6.0f},
        {-16.0f, 0.0f,  14.0f}, {-42.0f, 0.0f,  16.0f},
        {-74.0f, 0.0f,  12.0f}
    }, 6.4f);

    // 2. Downtown East Promenade Loop
    addPath({
        {-40.0f, 0.0f,  28.0f}, {-10.0f, 0.0f,  28.0f},
        { -8.0f, 0.0f,  64.0f}, {-40.0f, 0.0f,  64.0f}
    }, 6.8f);

    // 3. Memorial Skatepark Street Plaza Cruise
    addPath({
        { 16.0f, 0.0f,   8.0f}, { 72.0f, 0.0f,   8.0f},
        { 72.0f, 0.0f,  24.0f}, { 16.0f, 0.0f,  24.0f}
    }, 6.6f);

    // 4. Memorial Park Perimeter Cruise
    addPath({
        { 14.0f, 0.0f, -46.0f}, { 70.0f, 0.0f, -46.0f},
        { 70.0f, 0.0f,  -4.0f}, { 14.0f, 0.0f,  -4.0f}
    }, 6.0f);

    // 5. Waterfront Promenade West-Pier Loop
    addPath({
        {-60.0f, 0.0f,  97.0f}, { 22.0f, 0.0f,  97.0f},
        { 22.0f, 0.0f, 107.0f}, {-60.0f, 0.0f, 107.0f}
    }, 7.1f);

    // 6. Waterfront Marina East Beachfront Loop
    addPath({
        { 32.0f, 0.0f,  96.0f}, {132.0f, 0.0f,  96.0f},
        {132.0f, 0.0f, 104.0f}, { 32.0f, 0.0f, 104.0f}
    }, 6.9f);
}

void LivingWorld::initSeagulls() {
    struct GullDef {
        float cx, cz, rx, rz, y, bob, ang, spd, sc;
    };
    // 14 coastal gulls soaring over Wooden Pier, Pacific Ocean, Beach Marina, Bay Bridge & Oceanview!
    static const GullDef kDefs[MAX_SEAGULLS] = {
        // Wooden Pier & Pier Plaza flock (visible immediately at Warp #5!)
        { -10.0f, 130.0f, 22.0f, 16.0f, 11.5f, 1.4f, 0.2f,  0.42f, 1.08f},
        {  -6.0f, 138.0f, 26.0f, 19.0f, 14.2f, 1.8f, 2.3f, -0.36f, 1.02f},
        { -18.0f, 122.0f, 19.0f, 14.0f,  9.8f, 1.2f, 4.1f,  0.46f, 0.96f},
        {   4.0f, 126.0f, 24.0f, 15.0f, 13.0f, 1.5f, 5.4f,  0.39f, 1.05f},
        {  -8.0f, 152.0f, 32.0f, 20.0f, 16.5f, 2.1f, 1.1f, -0.33f, 1.12f},
        // Pacific Ocean & Beachfront Marina soaring gulls
        { -78.0f, 142.0f, 34.0f, 22.0f, 14.8f, 1.9f, 0.8f,  0.34f, 1.10f},
        { -52.0f, 168.0f, 40.0f, 24.0f, 18.0f, 2.3f, 3.0f, -0.29f, 1.15f},
        {  58.0f, 138.0f, 32.0f, 20.0f, 13.5f, 1.7f, 1.9f,  0.38f, 1.04f},
        {  96.0f, 152.0f, 36.0f, 24.0f, 16.2f, 2.0f, 4.7f, -0.32f, 1.08f},
        { 130.0f, 172.0f, 44.0f, 28.0f, 20.5f, 2.4f, 2.6f,  0.28f, 1.16f},
        // Iconic Red Bay Bridge & East Bay headlands gulls
        { 195.0f, 140.0f, 38.0f, 32.0f, 24.0f, 2.8f, 0.5f,  0.30f, 1.22f},
        { 218.0f, 190.0f, 42.0f, 36.0f, 29.0f, 3.2f, 3.6f, -0.26f, 1.25f},
        // High coastal thermal gulls gliding over Waterfront Blvd / Downtown edge
        { -34.0f,  92.0f, 36.0f, 22.0f, 21.0f, 2.0f, 1.5f,  0.31f, 1.05f},
        {  44.0f,  86.0f, 38.0f, 24.0f, 23.5f, 2.2f, 4.9f, -0.28f, 1.08f}
    };

    mGullCount = MAX_SEAGULLS;
    for (int i = 0; i < MAX_SEAGULLS; ++i) {
        const auto& d = kDefs[i];
        Seagull& g = mGulls[i];
        g.center = {d.cx, d.y, d.cz};
        g.radiusX = d.rx;
        g.radiusZ = d.rz;
        g.baseY = d.y;
        g.bobAmp = d.bob;
        g.angle = d.ang;
        g.angularSpeed = d.spd;
        g.flapPhase = i * 1.37f;
        g.flapFreq = 5.4f + (i % 4) * 0.45f;
        g.glideTimer = (i % 5) * 1.15f;
        g.scale = d.sc;
    }
    updateSeagulls(0.0f);
}

// ============================================================================
// Lifecycle: init() / destroy()
// ============================================================================

void LivingWorld::init(const World& world, const MaterialLibrary& mats) {
    (void)mats;
    destroy();

    buildVehicleMeshes();
    buildSeagullMeshes();
    buildRaceGateMeshes();
    buildDropperMeshes();
    buildSecretCollectibleMeshes();

    // 1) Traffic Lanes (from World or coastal arterial fallbacks)
    mTrafficLanes.clear();
    for (const auto& lane : world.trafficLanes()) {
        if (lane.waypoints.size() >= 2) {
            LaneData ld;
            buildLaneData(lane, ld);
            if (ld.totalLen > 4.0f) mTrafficLanes.push_back(std::move(ld));
        }
    }
    if (mTrafficLanes.empty()) {
        initDefaultTrafficLanes(world);
    }

    // Vibrant California Coastal Paint & Surfboard Accent Palettes
    static const Vec3 kPaintColors[MAX_CARS] = {
        {0.94f, 0.36f, 0.12f}, // Sunset Orange (Sedan)
        {0.10f, 0.62f, 0.68f}, // Ocean Teal (Surf-Van)
        {0.96f, 0.76f, 0.12f}, // California Taxi Yellow (Sedan)
        {0.86f, 0.16f, 0.18f}, // Cherry Red (Pickup)
        {0.93f, 0.94f, 0.92f}, // Pearl White (Surf-Van)
        {0.14f, 0.24f, 0.52f}, // Coastal Navy (Sedan)
        {0.22f, 0.74f, 0.58f}, // Surf Mint (Surf-Van)
        {0.20f, 0.52f, 0.88f}, // Pacific Sky Blue (Pickup)
        {0.95f, 0.44f, 0.28f}, // Coral Sunset (Sedan)
        {0.24f, 0.28f, 0.36f}  // Slate Charcoal (Pickup)
    };
    static const Vec3 kAccentColors[MAX_CARS] = {
        {0.98f, 0.86f, 0.22f},
        {0.98f, 0.82f, 0.18f}, // Sunny Yellow Surfboard
        {0.20f, 0.78f, 0.92f},
        {0.20f, 0.70f, 0.88f}, // Turquoise Cooler
        {0.96f, 0.36f, 0.42f}, // Coral Pink Surfboard
        {0.96f, 0.62f, 0.18f},
        {0.96f, 0.48f, 0.14f}, // Sunset Orange Surfboard
        {0.96f, 0.32f, 0.22f}, // Red Cooler
        {0.26f, 0.86f, 0.72f},
        {0.24f, 0.78f, 0.62f}  // Mint Cooler
    };
    static const int kStyles[MAX_CARS] = { 0, 1, 0, 2, 1, 0, 1, 2, 0, 2 };

    mCarCount = 0;
    if (!mTrafficLanes.empty()) {
        const int nLanes = (int)mTrafficLanes.size();
        // Distribute 10 cars evenly across lanes with generous initial spacing
        int laneCounts[16] = {};
        for (int i = 0; i < MAX_CARS; ++i) {
            laneCounts[i % nLanes]++;
        }
        int laneCursor[16] = {};

        mCarCount = MAX_CARS;
        for (int i = 0; i < MAX_CARS; ++i) {
            int lIdx = i % nLanes;
            const auto& lane = mTrafficLanes[(size_t)lIdx];
            int slot = laneCursor[lIdx]++;
            int slotsOnLane = std::max(1, laneCounts[lIdx]);

            TrafficCar& c = mCars[i];
            c.laneIdx = lIdx;
            c.dist = ((slot + 0.18f) / (float)slotsOnLane) * lane.totalLen;
            c.baseSpeed = clampf(lane.speed * (0.90f + 0.05f * (float)(i % 5)), 8.0f, 15.5f);
            c.speed = c.baseSpeed;
            c.style = kStyles[i];
            c.paintColor = kPaintColors[i];
            c.accentColor = kAccentColors[i];
            c.wheelSpin = (float)i * 1.1f;
            c.brakeGlow = 0.0f;
            c.honkCooldown = 0.0f;

            sampleLane(lane, c.dist, c.pos, c.dir);
            float gy = world.supportHeight(c.pos.x, c.pos.z, c.pos.y + 1.5f);
            c.pos.y = clampf(gy, -0.05f, 30.0f);
            c.yaw = yawFromDir(c.dir);
            c.pitch = 0.0f;
        }
    }

    // 2) AI Skater Paths (from World or default Downtown / Memorial / Waterfront paths)
    mAiPaths.clear();
    for (const auto& path : world.aiSkaterPaths()) {
        if (path.waypoints.size() >= 2) {
            LaneData ld;
            buildLaneData(path, ld);
            if (ld.totalLen > 4.0f) mAiPaths.push_back(std::move(ld));
        }
    }
    if (mAiPaths.empty()) {
        initDefaultAiPaths(world);
    }

    mAiSkaterCount = 0;
    if (!mAiPaths.empty()) {
        const int nPaths = (int)mAiPaths.size();
        mAiSkaterCount = MAX_AI_SKATERS;
        for (int i = 0; i < MAX_AI_SKATERS; ++i) {
            int pIdx = i % nPaths;
            const auto& path = mAiPaths[(size_t)pIdx];
            AiSkater& ai = mAiSkaters[i];
            ai.pathIdx = pIdx;
            ai.dist = ((float)((i / nPaths) * 2 + 1) / (float)(2 * std::max(1, (MAX_AI_SKATERS + nPaths - 1) / nPaths))) * path.totalLen;
            ai.baseSpeed = clampf(path.speed * (0.88f + 0.06f * (float)(i % 4)), 5.0f, 8.2f);
            ai.speed = ai.baseSpeed;
            ai.outfitIdx = i % 4;
            ai.deckIdx = (i * 3 + 1) % 4;
            ai.airH = 0.0f;
            ai.airVel = 0.0f;
            ai.animPhase = i * 1.7f;
            ai.trickCooldown = 1.6f + (float)i * 0.85f;
            ai.carvePhase = i * 1.25f;
            ai.carveWidth = 0.36f + 0.08f * (float)(i % 3);
            ai.carveFreq = 0.95f + 0.16f * (float)(i % 4);

            sampleLane(path, ai.dist, ai.pos, ai.dir);
            float gy = world.supportHeight(ai.pos.x, ai.pos.z, ai.pos.y + 1.5f);
            ai.pos.y = clampf(gy, -0.05f, 30.0f);
            ai.yaw = yawFromDir(ai.dir);
        }
    }

    // 3) Cache Observatory Hill Deathrace Gates & V4 Discoverable Secret Spots
    mRaceGates = world.deathraceGates();
    mSecretSpots = world.secretSpots();
    mDiscoveredSecretsMask = 0u;

    // 4) Initialize 14 Soaring Coastal Seagulls
    initSeagulls();

    mTrafficEnabled = true;
    mAiSkatersEnabled = true;
    mDropperActive = false;
    mDropperKind = 0;
    mActiveRaceGate = -1;
    mInitialized = true;
}

void LivingWorld::destroy() {
    for (int i = 0; i < CAR_STYLE_COUNT; ++i) mCarStyles[i].destroy();
    mGullBody.destroy();
    mGullWingL.destroy();
    mGullWingR.destroy();
    mGatePillar.destroy();
    mGateBeacon.destroy();
    mGateBeam.destroy();
    mGateChevron.destroy();
    for (int i = 0; i < DROPPER_KIND_COUNT; ++i) {
        mDropperSolid[i].destroy();
        mDropperWire[i].destroy();
    }
    mSecretDeck.destroy();
    mSecretAura.destroy();
    mTrafficLanes.clear();
    mAiPaths.clear();
    mRaceGates.clear();
    mSecretSpots.clear();
    mCarCount = 0;
    mAiSkaterCount = 0;
    mGullCount = 0;
    mDropperActive = false;
    mActiveRaceGate = -1;
    mDiscoveredSecretsMask = 0u;
    mInitialized = false;
}

// ============================================================================
// Runtime Simulation Update (Zero Heap Allocations!)
// ============================================================================

void LivingWorld::update(float dt, const World& world, const Vec3& playerPos,
                         bool trafficEnabled, bool aiSkatersEnabled) {
    if (!mInitialized) return;
    dt = clampf(dt, 0.0f, 0.05f);

    mTrafficEnabled = trafficEnabled;
    mAiSkatersEnabled = aiSkatersEnabled;

    if (trafficEnabled) {
        updateTraffic(dt, world, playerPos);
    }
    if (aiSkatersEnabled) {
        updateAiSkaters(dt, world);
    }
    updateSeagulls(dt);
}

void LivingWorld::updateTraffic(float dt, const World& world, const Vec3& playerPos) {
    if (mCarCount <= 0 || mTrafficLanes.empty()) return;

    // 1) Evaluate target speed with gentle car-following spacing & mild player caution
    float targetSpeeds[MAX_CARS];
    for (int i = 0; i < mCarCount; ++i) {
        const TrafficCar& c = mCars[i];
        if (c.honkCooldown > 0.0f) {
            c.honkCooldown = std::max(0.0f, c.honkCooldown - dt);
        }

        float tgt = c.baseSpeed;
        Vec3 fwd(c.dir.x, 0.0f, c.dir.z);
        if (fwd.len2() < 1e-6f) fwd = {1.0f, 0.0f, 0.0f};
        Vec3 right(-fwd.z, 0.0f, fwd.x);

        // Yield smoothly if another car is directly ahead (same lane or crossing intersection!)
        for (int j = 0; j < mCarCount; ++j) {
            if (j == i) continue;
            const TrafficCar& o = mCars[j];
            float dx = o.pos.x - c.pos.x;
            float dz = o.pos.z - c.pos.z;
            float fwdDot = dx * fwd.x + dz * fwd.z;
            if (fwdDot <= 0.4f || fwdDot >= 16.5f) continue;
            float lat = std::fabs(dx * right.x + dz * right.z);
            if (lat < 2.7f) {
                float gapFactor = clampf((fwdDot - 5.8f) / 8.5f, 0.0f, 1.0f);
                float followSpd = o.speed * gapFactor;
                if (fwdDot < 6.4f) followSpd = 0.0f;
                tgt = std::min(tgt, followSpd);
            }
        }

        // Mild caution if the player is standing right in front of the hood (still allows fun slams!)
        {
            float dx = playerPos.x - c.pos.x;
            float dz = playerPos.z - c.pos.z;
            float fwdDot = dx * fwd.x + dz * fwd.z;
            float lat = std::fabs(dx * right.x + dz * right.z);
            if (fwdDot > 2.2f && fwdDot < 9.5f && lat < 1.35f &&
                std::fabs(playerPos.y - c.pos.y) < 1.6f) {
                tgt = std::min(tgt, c.baseSpeed * 0.62f);
            }
        }

        targetSpeeds[i] = tgt;
    }

    // 2) Integrate car motion along lanes, road height, pitch & wheel spin
    for (int i = 0; i < mCarCount; ++i) {
        TrafficCar& c = mCars[i];
        const LaneData& lane = mTrafficLanes[(size_t)c.laneIdx];
        const VehicleArchetype& arch = mCarStyles[c.style];

        float accelRate = (targetSpeeds[i] < c.speed) ? 5.5f : 2.6f;
        c.speed = damp(c.speed, targetSpeeds[i], accelRate, dt);
        float braking = (targetSpeeds[i] < c.baseSpeed * 0.80f || c.speed < 1.5f) ? 1.0f : 0.0f;
        c.brakeGlow = damp(c.brakeGlow, braking, 8.0f, dt);

        bool wrappedOpen = false;
        c.dist += c.speed * dt;
        if (lane.totalLen > 1e-3f) {
            if (lane.closed) {
                c.dist = std::fmod(c.dist, lane.totalLen);
                if (c.dist < 0.0f) c.dist += lane.totalLen;
            } else if (c.dist >= lane.totalLen) {
                c.dist = std::fmod(c.dist, lane.totalLen);
                wrappedOpen = true;
            }
        }

        Vec3 nextPos, nextDir;
        sampleLane(lane, c.dist, nextPos, nextDir);

        // Smooth heading so vehicles track curves gracefully (snap cleanly on open-lane wrap)
        float targetYaw = yawFromDir(nextDir);
        c.yaw = (dt > 0.0f && !wrappedOpen) ? dampAngle(c.yaw, targetYaw, 8.5f, dt) : targetYaw;
        c.dir = fwdFromYaw(c.yaw);

        // Follow asphalt elevation & slope cleanly
        float refY = wrappedOpen ? (nextPos.y + 1.5f) : (c.pos.y + 1.5f);
        float yF = world.supportHeight(nextPos.x + c.dir.x * 1.4f, nextPos.z + c.dir.z * 1.4f, refY);
        float yB = world.supportHeight(nextPos.x - c.dir.x * 1.4f, nextPos.z - c.dir.z * 1.4f, refY);
        yF = clampf(yF, -0.08f, 30.0f);
        yB = clampf(yB, -0.08f, 30.0f);
        float targetY = 0.5f * (yF + yB);
        float targetPitch = clampf(std::atan2(yF - yB, 2.8f), -0.32f, 0.32f);

        c.pos.x = nextPos.x;
        c.pos.z = nextPos.z;
        c.pos.y = (dt > 0.0f && !wrappedOpen) ? damp(c.pos.y, targetY, 14.0f, dt) : targetY;
        c.pitch = (dt > 0.0f && !wrappedOpen) ? damp(c.pitch, targetPitch, 10.0f, dt) : targetPitch;

        c.wheelSpin += (c.speed / std::max(0.15f, arch.wheelRadius)) * dt;
        if (c.wheelSpin > TAU * 100.0f) c.wheelSpin -= TAU * 100.0f;
    }
}

void LivingWorld::updateAiSkaters(float dt, const World& world) {
    if (mAiSkaterCount <= 0 || mAiPaths.empty()) return;

    for (int i = 0; i < mAiSkaterCount; ++i) {
        AiSkater& ai = mAiSkaters[i];
        const LaneData& path = mAiPaths[(size_t)ai.pathIdx];

        // Gentle cruise speed oscillation (simulating periodic pushes & coasts!)
        ai.carvePhase += dt * ai.carveFreq;
        float pushPulse = 0.90f + 0.14f * std::sin(ai.carvePhase * 0.7f + (float)i);
        ai.speed = damp(ai.speed, ai.baseSpeed * pushPulse, 3.0f, dt);

        ai.dist += ai.speed * dt;
        if (path.totalLen > 1e-3f) {
            if (path.closed) {
                ai.dist = std::fmod(ai.dist, path.totalLen);
                if (ai.dist < 0.0f) ai.dist += path.totalLen;
            } else if (ai.dist >= path.totalLen) {
                ai.dist -= path.totalLen;
            }
        }

        Vec3 basePos, baseDir;
        sampleLane(path, ai.dist, basePos, baseDir);
        Vec3 right(-baseDir.z, 0.0f, baseDir.x);

        // Smooth skate carving offset across the plaza/promenade
        float carveOff = std::sin(ai.carvePhase) * ai.carveWidth;
        float carveSlope = std::cos(ai.carvePhase) * ai.carveWidth * ai.carveFreq / std::max(2.0f, ai.speed);
        Vec3 targetPos = basePos + right * carveOff;

        // Ground height tracking
        float gy = world.supportHeight(targetPos.x, targetPos.z, ai.pos.y + 1.5f);
        gy = clampf(gy, -0.05f, 30.0f);

        ai.pos.x = targetPos.x;
        ai.pos.z = targetPos.z;
        ai.pos.y = (dt > 0.0f) ? damp(ai.pos.y, gy, 16.0f, dt) : gy;

        Vec3 travelDir = (baseDir + right * clampf(carveSlope, -0.35f, 0.35f)).normalized();
        ai.dir = travelDir;
        float targetYaw = yawFromDir(travelDir);
        ai.yaw = (dt > 0.0f) ? dampAngle(ai.yaw, targetYaw, 10.0f, dt) : targetYaw;

        // Periodic smooth flatground ollies / kickflips!
        if (ai.airH <= 0.001f && ai.airVel <= 0.0f) {
            ai.trickCooldown -= dt;
            if (ai.trickCooldown <= 0.0f) {
                ai.airVel = 3.55f + 0.35f * (float)((i * 7 + (int)ai.animPhase) % 3);
                ai.trickCooldown = 2.8f + 0.9f * (float)((i * 5 + (int)(ai.carvePhase * 2.0f)) % 5);
            }
        } else {
            ai.airVel -= 14.8f * dt;
            ai.airH += ai.airVel * dt;
            if (ai.airH <= 0.0f) {
                ai.airH = 0.0f;
                ai.airVel = 0.0f;
            }
        }

        // Advance push / trick animation phase
        ai.animPhase += dt * (ai.speed * 0.48f + (ai.airH > 0.02f ? 3.2f : 0.0f));
        if (ai.animPhase > 10000.0f) ai.animPhase -= 10000.0f;
    }
}

void LivingWorld::updateSeagulls(float dt) {
    for (int i = 0; i < mGullCount; ++i) {
        Seagull& g = mGulls[i];
        g.angle += g.angularSpeed * dt;
        if (g.angle > TAU)  g.angle -= TAU;
        if (g.angle < -TAU) g.angle += TAU;

        float ca = std::cos(g.angle);
        float sa = std::sin(g.angle);

        g.pos.x = g.center.x + ca * g.radiusX;
        g.pos.z = g.center.z + sa * g.radiusZ;
        g.pos.y = g.baseY + std::sin(g.angle * 2.0f + (float)i * 0.7f) * g.bobAmp;

        // Exact orbital velocity tangent -> facing yaw & natural inward banking!
        float vx = -sa * g.radiusX * g.angularSpeed;
        float vz =  ca * g.radiusZ * g.angularSpeed;
        g.yaw = std::atan2(vz, vx);
        g.bank = clampf(g.angularSpeed * 0.78f, -0.38f, 0.38f);

        // Realistic coastal gull rhythm: 2.2s rhythmic wingbeats alternating with 3.0s thermal glides
        g.glideTimer += dt;
        float cycle = std::fmod(g.glideTimer, 5.2f);
        float targetWing = 0.14f;
        if (cycle < 2.2f) {
            g.flapPhase += dt * g.flapFreq;
            float env = smoothstep(0.0f, 0.35f, cycle) * smoothstep(2.2f, 1.85f, cycle);
            targetWing = lerpf(0.14f, std::sin(g.flapPhase) * 0.56f, env);
        } else {
            // Gentle thermal soaring wingtip flex
            targetWing = 0.13f + 0.05f * std::sin(g.angle * 3.0f);
        }
        g.wingAngle = (dt > 0.0f) ? damp(g.wingAngle, targetWing, 14.0f, dt) : targetWing;
    }
}

// ============================================================================
// Gameplay Queries: Skitching, Collision, Audio & Dropper / Race State
// ============================================================================

bool LivingWorld::getCarRearBumper(int carIdx, Vec3& outPos, Vec3& outDir, float& outSpeed) const {
    if (!mInitialized || !mTrafficEnabled || carIdx < 0 || carIdx >= mCarCount) {
        return false;
    }
    const TrafficCar& c = mCars[carIdx];
    const VehicleArchetype& arch = mCarStyles[c.style];
    Vec3 dirXZ(c.dir.x, 0.0f, c.dir.z);
    dirXZ = (dirXZ.len2() > 1e-6f) ? dirXZ.normalized() : Vec3(1.0f, 0.0f, 0.0f);

    outDir = dirXZ;
    outPos = {
        c.pos.x - dirXZ.x * arch.rearBumperOffset,
        c.pos.y,
        c.pos.z - dirXZ.z * arch.rearBumperOffset
    };
    outSpeed = c.speed;
    return true;
}

SkitchCarInfo LivingWorld::findSkitchCar(const Vec3& pos, const Vec3& fwd, float maxDist) const {
    SkitchCarInfo best;
    if (!mInitialized || !mTrafficEnabled || mCarCount <= 0) return best;

    Vec3 fwdXZ(fwd.x, 0.0f, fwd.z);
    fwdXZ = (fwdXZ.len2() > 1e-6f) ? fwdXZ.normalized() : Vec3(1.0f, 0.0f, 0.0f);

    for (int i = 0; i < mCarCount; ++i) {
        const TrafficCar& c = mCars[i];
        if (c.speed < 1.8f) continue;

        Vec3 bumperPos, carDir;
        float carSpeed = 0.0f;
        if (!getCarRearBumper(i, bumperPos, carDir, carSpeed)) continue;

        if (std::fabs(pos.y - bumperPos.y) > 1.85f) continue;

        float dx = pos.x - bumperPos.x;
        float dz = pos.z - bumperPos.z;
        float dist = std::hypot(dx, dz);
        if (dist > maxDist || dist >= best.dist) continue;

        // Require skater to be behind or alongside the rear half of the car (never in front of hood!)
        const VehicleArchetype& arch = mCarStyles[c.style];
        float relX = pos.x - c.pos.x;
        float relZ = pos.z - c.pos.z;
        float along = relX * carDir.x + relZ * carDir.z;
        float lat = std::fabs(relX * (-carDir.z) + relZ * carDir.x);
        if (along > 0.35f || lat > arch.halfWidth + 2.5f) continue;

        // Generous facing check: either traveling roughly with the car OR aiming toward rear bumper
        Vec3 toBumper(bumperPos.x - pos.x, 0.0f, bumperPos.z - pos.z);
        float toLen = toBumper.len();
        float alignMove = fwdXZ.dot(carDir);
        float alignTarget = (toLen > 0.1f) ? fwdXZ.dot(toBumper / toLen) : 1.0f;
        if (alignMove < -0.25f && alignTarget < 0.20f) continue;

        best.found = true;
        best.carIdx = i;
        best.rearBumperPos = bumperPos;
        best.dir = carDir;
        best.speed = carSpeed;
        best.dist = dist;
    }

    return best;
}

bool LivingWorld::collideCar(Vec3& pos, Vec3& vel, float radius,
                             float& outImpactSpeed, bool& outHonk) const {
    outImpactSpeed = 0.0f;
    outHonk = false;
    if (!mInitialized || !mTrafficEnabled || mCarCount <= 0) return false;

    bool hitAny = false;
    const float r = std::max(0.15f, radius);

    for (int i = 0; i < mCarCount; ++i) {
        const TrafficCar& c = mCars[i];
        const VehicleArchetype& arch = mCarStyles[c.style];

        // Vertical clearance (allows ollieing cleanly over the roof or hood!)
        float localY = pos.y - c.pos.y;
        if (localY > arch.height + 0.04f || localY + 1.45f < 0.0f) continue;

        Vec3 fwd(c.dir.x, 0.0f, c.dir.z);
        fwd = (fwd.len2() > 1e-6f) ? fwd.normalized() : Vec3(1.0f, 0.0f, 0.0f);
        Vec3 right(-fwd.z, 0.0f, fwd.x);

        Vec3 rel = pos - c.pos;
        float lx = rel.x * fwd.x + rel.z * fwd.z;
        float lz = rel.x * right.x + rel.z * right.z;

        // Quick broad-phase rejection
        if (std::fabs(lx) > arch.halfLen + r + 0.2f ||
            std::fabs(lz) > arch.halfWidth + r + 0.2f) {
            continue;
        }
        // Allow clean hippie-jump / ollie over lower front hood on sedan & pickup!
        if (c.style != 1 && lx > arch.halfLen * 0.38f && localY > 0.96f) {
            continue;
        }

        // Closest point on car OBB footprint in local XZ
        float cx = clampf(lx, -arch.halfLen, arch.halfLen);
        float cz = clampf(lz, -arch.halfWidth, arch.halfWidth);
        float dx = lx - cx;
        float dz = lz - cz;
        float d2 = dx * dx + dz * dz;
        if (d2 >= r * r) continue;

        Vec3 localN(0.0f, 0.0f, 0.0f);
        float pen = 0.0f;
        if (d2 > 1e-6f) {
            float d = std::sqrt(d2);
            localN = {dx / d, 0.0f, dz / d};
            pen = r - d;
        } else {
            // Inside footprint: push out along shallowest axis
            float penX = arch.halfLen - std::fabs(lx);
            float penZ = arch.halfWidth - std::fabs(lz);
            if (penX < penZ) {
                localN = {(lx >= 0.0f ? 1.0f : -1.0f), 0.0f, 0.0f};
                pen = penX + r;
            } else {
                localN = {0.0f, 0.0f, (lz >= 0.0f ? 1.0f : -1.0f)};
                pen = penZ + r;
            }
        }

        Vec3 worldN = (fwd * localN.x + right * localN.z).normalized();
        pos.x += worldN.x * (pen + 0.025f);
        pos.z += worldN.z * (pen + 0.025f);

        Vec3 carVel = fwd * c.speed;
        Vec3 relVel = vel - carVel;
        float closing = -(relVel.x * worldN.x + relVel.z * worldN.z);
        if (closing > 0.0f) {
            float bounce = (closing > 6.5f) ? 1.32f : 1.15f;
            vel.x += worldN.x * closing * bounce;
            vel.z += worldN.z * closing * bounce;
            // Subtle upward pop on hard car impacts for dramatic Hall of Meat ragdolls
            if (closing > 6.0f && vel.y < 2.2f) {
                vel.y = std::max(vel.y, clampf(closing * 0.24f, 1.0f, 3.8f));
            }
        }

        outImpactSpeed = std::max(outImpactSpeed, std::max(0.0f, closing));
        if (closing > 3.0f && c.honkCooldown <= 0.0f) {
            outHonk = true;
            c.honkCooldown = 1.65f;
        }
        hitAny = true;
    }

    return hitAny;
}

void LivingWorld::nearestCarInfo(const Vec3& pos, float& outDist, float& outSpeed) const {
    outDist = 999.0f;
    outSpeed = 0.0f;
    if (!mInitialized || !mTrafficEnabled || mCarCount <= 0) return;

    float bestD2 = 999.0f * 999.0f;
    for (int i = 0; i < mCarCount; ++i) {
        const TrafficCar& c = mCars[i];
        float dx = c.pos.x - pos.x;
        float dy = c.pos.y - pos.y;
        float dz = c.pos.z - pos.z;
        float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < bestD2) {
            bestD2 = d2;
            outSpeed = c.speed;
        }
    }
    outDist = std::sqrt(bestD2);
}

void LivingWorld::setDropperPreview(bool active, int kind, Vec3 pos, float yaw) {
    mDropperActive = active;
    mDropperKind = ((kind % DROPPER_KIND_COUNT) + DROPPER_KIND_COUNT) % DROPPER_KIND_COUNT;
    mDropperPos = pos;
    mDropperYaw = yaw;
}

void LivingWorld::setActiveRaceGate(int activeGateIdx) {
    mActiveRaceGate = activeGateIdx;
}

void LivingWorld::setDiscoveredSecrets(uint32_t mask) {
    mDiscoveredSecretsMask = mask;
}

// ============================================================================
// Dynamic Draw Submission (Zero Per-Frame Heap Allocations!)
// ============================================================================

void LivingWorld::collectDrawItems(const MaterialLibrary& mats,
                                   const SkaterModel& skaterModel,
                                   TimeOfDay tod,
                                   float timeSec,
                                   std::vector<DrawItem>& outItems) const {
    if (!mInitialized) return;

    // ------------------------------------------------------------------------
    // 1. Coastal Moving Traffic (10 Vehicles)
    // ------------------------------------------------------------------------
    if (mTrafficEnabled && mCarCount > 0) {
        const Material paintBase = mats.get(MAT_CAR_PAINT);
        const Material chromeMat = mats.get(MAT_METAL_CHROME);

        // Dark reflective tinted coastal cabin glass
        Material glassMat;
        glassMat.albedoTex = mats.whiteTex;
        glassMat.normalTex = mats.flatNormTex;
        glassMat.ormTex = 0;
        glassMat.color = {0.11f, 0.16f, 0.22f};
        glassMat.roughness = 0.08f;
        glassMat.metallic = 0.22f;

        // Matte dark bumper / grille / undertray polymer
        Material trimMat;
        trimMat.albedoTex = mats.whiteTex;
        trimMat.normalTex = mats.flatNormTex;
        trimMat.ormTex = 0;
        trimMat.color = {0.17f, 0.18f, 0.20f};
        trimMat.roughness = 0.74f;
        trimMat.metallic = 0.08f;

        // Wheel tire + silver alloy spokes (vertex-colored!)
        Material wheelMat;
        wheelMat.albedoTex = mats.whiteTex;
        wheelMat.normalTex = mats.flatNormTex;
        wheelMat.ormTex = 0;
        wheelMat.color = {1.0f, 1.0f, 1.0f};
        wheelMat.roughness = 0.44f;
        wheelMat.metallic = 0.26f;

        // Surfboard / beach gear satin glossy plastic
        Material extraMat;
        extraMat.albedoTex = mats.whiteTex;
        extraMat.normalTex = mats.flatNormTex;
        extraMat.ormTex = 0;
        extraMat.roughness = 0.22f;
        extraMat.metallic = 0.04f;

        // Time-of-day dynamic headlight & taillight glow (blazes brightly at Sunset!)
        float headEmissive = (tod == TOD_SUNSET) ? 3.4f : ((tod == TOD_GOLDEN) ? 1.35f : 0.40f);
        float tailBaseEmissive = (tod == TOD_SUNSET) ? 2.4f : ((tod == TOD_GOLDEN) ? 1.05f : 0.45f);

        Material headMat;
        headMat.albedoTex = mats.whiteTex;
        headMat.normalTex = mats.flatNormTex;
        headMat.ormTex = 0;
        headMat.color = (tod == TOD_SUNSET) ? Vec3(1.0f, 0.96f, 0.84f) : Vec3(0.98f, 0.97f, 0.92f);
        headMat.emissive = headEmissive;
        headMat.unlit = (tod != TOD_NOON);
        headMat.roughness = 0.12f;

        Material tailMat;
        tailMat.albedoTex = mats.whiteTex;
        tailMat.normalTex = mats.flatNormTex;
        tailMat.ormTex = 0;
        tailMat.color = {1.0f, 0.16f, 0.12f};
        tailMat.unlit = true;

        for (int i = 0; i < mCarCount; ++i) {
            const TrafficCar& c = mCars[i];
            const VehicleArchetype& arch = mCarStyles[c.style];

            Mat4 carModel = Mat4::translation(c.pos)
                          * Mat4::yawMatrix(c.yaw)
                          * Mat4::rotateZ(c.pitch);

            Material bodyMat = paintBase;
            bodyMat.color = c.paintColor;

            pushItem(outItems, arch.bodyMesh, carModel, bodyMat, true, true, 1);
            pushItem(outItems, arch.glassMesh, carModel, glassMat, true, false, 1);
            pushItem(outItems, arch.trimMesh, carModel, trimMat, true, false, 1);
            pushItem(outItems, arch.chromeMesh, carModel, chromeMat, false, false, 2);

            if (arch.extraMesh.valid()) {
                extraMat.color = c.accentColor;
                pushItem(outItems, arch.extraMesh, carModel, extraMat, true, false, 1);
            }

            // Headlights & dynamic braking taillights
            pushItem(outItems, arch.headlightMesh, carModel, headMat, false, false, 2);
            tailMat.emissive = tailBaseEmissive + c.brakeGlow * 2.2f;
            pushItem(outItems, arch.taillightMesh, carModel, tailMat, false, false, 2);

            // Spinning front & rear wheel axles (rotateZ(-wheelSpin) rolls forward along +X!)
            Mat4 spinMat = Mat4::rotateZ(-c.wheelSpin);
            Mat4 frontAxle = carModel * Mat4::translation({arch.frontAxleX, arch.wheelRadius, 0.0f}) * spinMat;
            Mat4 rearAxle  = carModel * Mat4::translation({arch.rearAxleX,  arch.wheelRadius, 0.0f}) * spinMat;
            pushItem(outItems, arch.wheelAxleMesh, frontAxle, wheelMat, true, false, 1);
            pushItem(outItems, arch.wheelAxleMesh, rearAxle,  wheelMat, true, false, 1);
        }
    }

    // ------------------------------------------------------------------------
    // 2. Ambient AI Skaters (6 Skaters via lightweight SkaterModel LOD rig)
    // ------------------------------------------------------------------------
    if (mAiSkatersEnabled && mAiSkaterCount > 0) {
        for (int i = 0; i < mAiSkaterCount; ++i) {
            const AiSkater& ai = mAiSkaters[i];
            skaterModel.collectAiSkaterItems(ai.pos, ai.yaw, ai.speed, ai.airH,
                                             ai.animPhase, ai.outfitIdx, ai.deckIdx,
                                             mats, outItems);
        }
    }

    // ------------------------------------------------------------------------
    // 3. Soaring Waterfront Seagulls (14 Animated Flapping Gulls)
    // ------------------------------------------------------------------------
    if (mGullCount > 0) {
        Material gullMat;
        gullMat.albedoTex = mats.whiteTex;
        gullMat.normalTex = mats.flatNormTex;
        gullMat.ormTex = 0;
        gullMat.color = {1.0f, 1.0f, 1.0f};
        gullMat.roughness = 0.78f;
        gullMat.metallic = 0.0f;

        for (int i = 0; i < mGullCount; ++i) {
            const Seagull& g = mGulls[i];
            Mat4 bodyModel = Mat4::translation(g.pos)
                           * Mat4::yawMatrix(g.yaw)
                           * Mat4::rotateX(g.bank)
                           * Mat4::scale(g.scale);
            // Left wing (-Z): rotateX(+wingAngle) lifts wingtip UP; Right wing (+Z): rotateX(-wingAngle) lifts UP!
            Mat4 wingL = bodyModel * Mat4::translation({0.03f, 0.03f, -0.055f}) * Mat4::rotateX( g.wingAngle);
            Mat4 wingR = bodyModel * Mat4::translation({0.03f, 0.03f,  0.055f}) * Mat4::rotateX(-g.wingAngle);

            pushItem(outItems, mGullBody,  bodyModel, gullMat, false, false, 1);
            pushItem(outItems, mGullWingL, wingL,     gullMat, false, false, 1);
            pushItem(outItems, mGullWingR, wingR,     gullMat, false, false, 1);
        }
    }

    // ------------------------------------------------------------------------
    // 4. Observatory Hill Deathrace Glowing Checkpoint Gate Arches
    // ------------------------------------------------------------------------
    if (mActiveRaceGate >= 0 && !mRaceGates.empty()) {
        const Material steelMat = mats.get(MAT_METAL_STEEL);
        const float pulse = 0.5f + 0.5f * std::sin(timeSec * 5.2f);
        const float bobY = std::sin(timeSec * 3.8f) * 0.24f;

        auto drawGate = [&](int gateIdx, bool isActive) {
            if (gateIdx < 0 || gateIdx >= (int)mRaceGates.size()) return;
            const RaceGate& gate = mRaceGates[(size_t)gateIdx];
            const bool isFinish = (gateIdx == (int)mRaceGates.size() - 1);

            Vec3 fwd(gate.fwd.x, 0.0f, gate.fwd.z);
            fwd = (fwd.len2() > 1e-6f) ? fwd.normalized() : Vec3(1.0f, 0.0f, 0.0f);
            Vec3 right(-fwd.z, 0.0f, fwd.x);
            float yaw = yawFromDir(fwd);
            float hw = std::max(2.5f, gate.halfWidth);

            Mat4 gateRot = Mat4::yawMatrix(yaw);
            Mat4 leftM  = Mat4::translation(gate.pos - right * hw) * gateRot;
            Mat4 rightM = Mat4::translation(gate.pos + right * hw) * gateRot;
            Mat4 beamM  = Mat4::translation(gate.pos) * gateRot * Mat4::scale({1.0f, 1.0f, hw * 2.0f});

            // Structural truss pylons
            pushItem(outItems, mGatePillar, leftM,  steelMat, true, false, 0);
            pushItem(outItems, mGatePillar, rightM, steelMat, true, false, 0);

            // Glowing amber (active) / gold-white (finish) / cyan (next preview) energy beacons
            Material glowMat;
            glowMat.albedoTex = mats.whiteTex;
            glowMat.normalTex = mats.flatNormTex;
            glowMat.ormTex = 0;
            glowMat.unlit = true;
            if (isActive) {
                glowMat.color = isFinish ? Vec3(1.0f, 0.90f, 0.28f) : Vec3(1.0f, 0.62f, 0.12f);
                glowMat.emissive = 1.65f + pulse * 1.15f;
                glowMat.alpha = 1.0f;
            } else {
                glowMat.color = Vec3(0.18f, 0.88f, 1.0f);
                glowMat.emissive = 1.05f + pulse * 0.45f;
                glowMat.alpha = 0.54f;
                glowMat.doubleSided = true;
            }

            pushItem(outItems, mGateBeacon, leftM,  glowMat, false, false, 0);
            pushItem(outItems, mGateBeacon, rightM, glowMat, false, false, 0);
            pushItem(outItems, mGateBeam,   beamM,  glowMat, false, false, 0);

            // Floating directional cyan/amber chevron above active gate!
            if (isActive) {
                Material chevMat = glowMat;
                chevMat.color = isFinish ? Vec3(1.0f, 0.98f, 0.85f) : Vec3(0.22f, 0.95f, 1.0f);
                chevMat.emissive = 2.1f + pulse * 0.9f;
                chevMat.alpha = 1.0f;
                Mat4 chevM = Mat4::translation(gate.pos + Vec3(0.0f, bobY, 0.0f)) * gateRot;
                pushItem(outItems, mGateChevron, chevM, chevMat, false, false, 0);
            }
        };

        drawGate(mActiveRaceGate, true);
        if (mActiveRaceGate + 1 < (int)mRaceGates.size()) {
            drawGate(mActiveRaceGate + 1, false);
        }
    }

    // ------------------------------------------------------------------------
    // 5. Skate 3 Object Dropper Hologram Preview (Floating Cyan Wireframe)
    // ------------------------------------------------------------------------
    if (mDropperActive) {
        const float hover = 0.05f + 0.035f * std::sin(timeSec * 4.2f);
        const float pulse = 0.5f + 0.5f * std::sin(timeSec * 6.0f);
        Mat4 dropM = Mat4::translation(mDropperPos + Vec3(0.0f, hover, 0.0f))
                   * Mat4::yawMatrix(mDropperYaw);

        // Crisp glowing neon-cyan 3D wireframe hologram cage (reads cleanly in all lighting!)
        Material wireMat;
        wireMat.albedoTex = mats.whiteTex;
        wireMat.normalTex = mats.flatNormTex;
        wireMat.ormTex = 0;
        wireMat.color = {0.16f, 0.94f, 1.0f};
        wireMat.emissive = 1.55f + pulse * 0.85f;
        wireMat.unlit = true;
        wireMat.castShadow = false;
        pushItem(outItems, mDropperWire[mDropperKind], dropM, wireMat, false, false, 0);

        // Translucent cyan holographic inner volume (Pass 2e2 blended cleanly over sky & water!)
        Material holoMat;
        holoMat.albedoTex = mats.whiteTex;
        holoMat.normalTex = mats.flatNormTex;
        holoMat.ormTex = 0;
        holoMat.color = {0.10f, 0.82f, 1.0f};
        holoMat.emissive = 0.80f + pulse * 0.35f;
        holoMat.alpha = 0.36f;
        holoMat.doubleSided = true;
        holoMat.unlit = true;
        holoMat.castShadow = false;
        pushItem(outItems, mDropperSolid[mDropperKind], dropM, holoMat, false, false, 0);
    }

    // ------------------------------------------------------------------------
    // 6. V4 Discoverable Secret Spots (Bobbing Spinning Golden Skate Decks + Light Beams)
    // ------------------------------------------------------------------------
    if (!mSecretSpots.empty() && mSecretDeck.valid()) {
        Material goldDeckMat;
        goldDeckMat.albedoTex = mats.whiteTex;
        goldDeckMat.normalTex = mats.flatNormTex;
        goldDeckMat.ormTex = 0;
        goldDeckMat.color = {1.00f, 0.88f, 0.28f};
        goldDeckMat.roughness = 0.18f;
        goldDeckMat.metallic = 0.88f;
        goldDeckMat.castShadow = false;

        Material auraMat;
        auraMat.albedoTex = mats.whiteTex;
        auraMat.normalTex = mats.flatNormTex;
        auraMat.ormTex = 0;
        auraMat.color = {1.00f, 0.82f, 0.20f};
        auraMat.doubleSided = true;
        auraMat.unlit = true;
        auraMat.castShadow = false;

        const size_t nSpots = mSecretSpots.size();
        for (size_t i = 0; i < nSpots; ++i) {
            if (i < 32u && (mDiscoveredSecretsMask & (1u << i)) != 0u) continue;
            const SecretSpot& sp = mSecretSpots[i];
            const float phase = (float)i * 1.13f;
            const float pulse = 0.5f + 0.5f * std::sin(timeSec * 4.4f + phase);
            const float bobY  = 1.18f + 0.22f * std::sin(timeSec * 2.7f + phase);
            const float spinYaw = timeSec * 1.65f + (float)i * 0.72f;
            const float wobbleX = 0.22f * std::sin(timeSec * 2.1f + phase);

            goldDeckMat.emissive = 1.25f + pulse * 0.65f;
            Mat4 deckM = Mat4::translation(sp.pos + Vec3(0.0f, bobY, 0.0f))
                       * Mat4::yawMatrix(spinYaw)
                       * Mat4::rotateZ(0.42f)
                       * Mat4::rotateX(wobbleX);
            pushItem(outItems, mSecretDeck, deckM, goldDeckMat, false, false, 0);

            if (mSecretAura.valid()) {
                auraMat.emissive = 1.45f + pulse * 0.75f;
                auraMat.alpha = 0.24f + pulse * 0.10f; // Routed to Pass 2e2 translucent golden aura!
                Mat4 beamM = Mat4::translation(sp.pos)
                           * Mat4::yawMatrix(-spinYaw * 0.45f);
                pushItem(outItems, mSecretAura, beamM, auraMat, false, false, 0);
            }
        }
    }
}

// ============================================================================
// EA Skate 3 Circular Mini-Map Blip Filler (Zero Heap Allocations!)
// ============================================================================

void LivingWorld::fillMinimapBlips(const World& world, const Vec3& playerPos,
                                   bool hasMarker, Vec3 markerPos,
                                   int activeRaceGate,
                                   MinimapBlip* out, int& count, int maxCount) const {
    count = 0;
    if (!out || maxCount <= 0) return;

    auto pushBlip = [&](float x, float z, uint8_t kind) {
        if (count < maxCount) {
            out[count++] = MinimapBlip{x, z, kind};
        }
    };

    // Priority 1: Active Deathrace Checkpoint Gate (+ next preview gate) -> kind = 4
    {
        const auto& gates = !world.deathraceGates().empty() ? world.deathraceGates() : mRaceGates;
        if (activeRaceGate >= 0 && activeRaceGate < (int)gates.size()) {
            const auto& g0 = gates[(size_t)activeRaceGate];
            pushBlip(g0.pos.x, g0.pos.z, 4);
            if (activeRaceGate + 1 < (int)gates.size()) {
                const auto& g1 = gates[(size_t)(activeRaceGate + 1)];
                pushBlip(g1.pos.x, g1.pos.z, 4);
            }
        }
    }

    // Priority 2: Session Marker -> kind = 3
    if (hasMarker) {
        pushBlip(markerPos.x, markerPos.z, 3);
    }

    // Priority 2.5: Nearby Undiscovered Secret Spots (Golden Stars!) -> kind = 6
    {
        const auto& spots = !world.secretSpots().empty() ? world.secretSpots() : mSecretSpots;
        const float maxSecretR2 = 165.0f * 165.0f;
        for (size_t i = 0; i < spots.size(); ++i) {
            if (i < 32u && (mDiscoveredSecretsMask & (1u << i)) != 0u) continue;
            const SecretSpot& sp = spots[i];
            float dx = sp.pos.x - playerPos.x;
            float dz = sp.pos.z - playerPos.z;
            if (dx * dx + dz * dz <= maxSecretR2) {
                pushBlip(sp.pos.x, sp.pos.z, 6);
            }
        }
    }

    // Priority 3: Object Dropper Placed Props -> kind = 5
    for (const auto& prop : world.dynamicProps()) {
        pushBlip(prop.pos.x, prop.pos.z, 5);
    }

    // Priority 4: Moving Traffic Cars -> kind = 0
    if (mTrafficEnabled) {
        for (int i = 0; i < mCarCount; ++i) {
            const TrafficCar& c = mCars[i];
            float dx = c.pos.x - playerPos.x;
            float dz = c.pos.z - playerPos.z;
            if (dx * dx + dz * dz <= 170.0f * 170.0f) {
                pushBlip(c.pos.x, c.pos.z, 0);
            }
        }
    }

    // Priority 5: Ambient AI Skaters -> kind = 1
    if (mAiSkatersEnabled) {
        for (int i = 0; i < mAiSkaterCount; ++i) {
            const AiSkater& ai = mAiSkaters[i];
            float dx = ai.pos.x - playerPos.x;
            float dz = ai.pos.z - playerPos.z;
            if (dx * dx + dz * dz <= 170.0f * 170.0f) {
                pushBlip(ai.pos.x, ai.pos.z, 1);
            }
        }
    }

    // Priority 6: Nearest Landmark Gaps (stack-sorted, zero heap allocation!) -> kind = 2
    if (count < maxCount) {
        struct GapCand { float x, z, d2; };
        constexpr int MAX_CAND = 64;
        GapCand cands[MAX_CAND];
        int candCount = 0;
        const float maxGapR2 = 150.0f * 150.0f;

        for (const auto& gap : world.gaps()) {
            if (candCount >= MAX_CAND) break;
            float gx = 0.5f * (gap.mn.x + gap.mx.x);
            float gz = 0.5f * (gap.mn.z + gap.mx.z);
            float dx = gx - playerPos.x;
            float dz = gz - playerPos.z;
            float d2 = dx * dx + dz * dz;
            if (d2 <= maxGapR2) {
                cands[candCount++] = {gx, gz, d2};
            }
        }

        int rem = maxCount - count;
        int take = std::min(candCount, rem);
        if (take > 0) {
            std::partial_sort(cands, cands + take, cands + candCount,
                [](const GapCand& a, const GapCand& b) { return a.d2 < b.d2; });
            for (int i = 0; i < take; ++i) {
                pushBlip(cands[i].x, cands[i].z, 2);
            }
        }
    }
}
