// High-poly 3D Skate 3 skater, concave pro skateboard, analytical 2-bone IK,
// fluid push/carve/speed-tuck/landing/windmill/flip/grab/grind/lip/walk/stand-up animations,
// 15-joint articulated ragdoll visuals & session marker.
#include "skater_model.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace {

// ============================================================================
//  Exact Skateboard & Skater Anatomical Dimensions (meters, right-handed)
//  Local convention: +X = forward/nose, +Y = up, +Z = right (det = +1)
// ============================================================================

static constexpr float DECK_TAIL_X   = -0.402f;
static constexpr float DECK_NOSE_X   =  0.413f; // Slightly longer pro popsicle nose
static constexpr float DECK_HALF_W   =  0.106f; // 8.35" street deck width
static constexpr float DECK_THICK    =  0.0115f;// 7-ply maple (~11.5 mm)
static constexpr float TRUCK_X       =  0.215f; // Axle X offset from deck center
static constexpr float AXLE_Y        = -0.049f; // Axle center Y in board space
static constexpr float WHEEL_RADIUS  =  0.0265f;// 53 mm urethane street wheel (bottom = -0.0755m)
static constexpr float WHEEL_WIDTH   =  0.033f;
static constexpr float WHEEL_Z       =  0.087f; // Outer wheel face nearly flush with deck rail

static constexpr float SPINE_LEN     =  0.48f;  // Pelvis -> chest/neck base
static constexpr float NECK_LEN      =  0.13f;  // Chest top -> head base
static constexpr float THIGH_LEN     =  0.43f;  // Hip -> knee
static constexpr float SHIN_LEN      =  0.42f;  // Knee -> ankle
static constexpr float UARM_LEN      =  0.29f;  // Shoulder -> elbow
static constexpr float FARM_LEN      =  0.26f;  // Elbow -> wrist
static constexpr float ANKLE_HEIGHT  =  0.085f; // Sole bottom -> ankle joint Y
static constexpr float ANKLE_X_OFF   = -0.032f; // Ankle offset behind shoe center

// ---- Parametric Concave Popsicle Deck Surface (shared by mesh & IK!) ----

inline float deckHalfWidth(float x) {
    if (x > 0.230f) {
        float t = clampf((x - 0.230f) / (DECK_NOSE_X - 0.230f), 0.0f, 1.0f);
        float v = std::max(0.0f, 1.0f - std::pow(t, 2.08f));
        return DECK_HALF_W * std::pow(v, 1.0f / 2.08f);
    }
    if (x < -0.225f) {
        float t = clampf((-0.225f - x) / (-0.225f - DECK_TAIL_X), 0.0f, 1.0f);
        float v = std::max(0.0f, 1.0f - std::pow(t, 2.00f));
        return DECK_HALF_W * std::pow(v, 1.0f / 2.00f);
    }
    return DECK_HALF_W;
}

inline float deckCenterY(float x, float z) {
    float hw = std::max(deckHalfWidth(x), 0.012f);
    float zn = clampf(std::fabs(z) / hw, 0.0f, 1.0f);
    float tipFade = 1.0f - 0.45f * smoothstep(0.24f, 0.395f, std::fabs(x));
    float concave = 0.0095f * std::pow(zn, 2.15f) * tipFade;

    float kick = 0.0f;
    if (x > 0.215f) {
        float nt = clampf((x - 0.215f) / (DECK_NOSE_X - 0.215f), 0.0f, 1.0f);
        kick = 0.046f * (nt * nt * (1.35f - 0.35f * nt));
    } else if (x < -0.212f) {
        float tt = clampf((-0.212f - x) / (-0.212f - DECK_TAIL_X), 0.0f, 1.0f);
        kick = 0.039f * (tt * tt * (1.35f - 0.35f * tt));
    }
    return concave + kick;
}

inline float deckTopY(float x, float z) {
    return deckCenterY(x, z) + DECK_THICK * 0.5f;
}

inline float deckBotY(float x, float z) {
    return deckCenterY(x, z) - DECK_THICK * 0.5f;
}

inline Vec3 deckTopNormal(float x, float z) {
    const float eps = 0.008f;
    float x0 = clampf(x - eps, DECK_TAIL_X + 0.01f, DECK_NOSE_X - 0.01f);
    float x1 = clampf(x + eps, DECK_TAIL_X + 0.01f, DECK_NOSE_X - 0.01f);
    float hw = std::max(deckHalfWidth(x) - 0.006f, 0.01f);
    float z0 = clampf(z - eps, -hw, hw);
    float z1 = clampf(z + eps, -hw, hw);
    Vec3 tx(x1 - x0, deckTopY(x1, z) - deckTopY(x0, z), 0.0f);
    Vec3 tz(0.0f, deckTopY(x, z1) - deckTopY(x, z0), z1 - z0);
    Vec3 n = tz.cross(tx).normalized();
    return (n.len2() > 1e-6f) ? n : Vec3(0.0f, 1.0f, 0.0f);
}

// ============================================================================
//  Self-Contained High-Poly Organic Loft / Lathe / Bevel Mesh Builder
//  (Strict file ownership: zero edits or dependency on geom.h)
// ============================================================================

struct LocalMeshBuilder {
    std::vector<Vertex> verts;
    std::vector<unsigned> idx;

    unsigned addVert(const Vec3& pos, const Vec3& norm, const Vec2& uv,
                     const Vec3& rgb = {1.0f, 1.0f, 1.0f}, float ao = 1.0f) {
        Vertex v;
        v.pos = pos;
        v.norm = norm;
        v.uv = uv;
        v.col = Vec4(rgb, clampf(ao, 0.0f, 1.0f));
        v.tangent = Vec4(1.0f, 0.0f, 0.0f, 1.0f);
        verts.push_back(v);
        return (unsigned)(verts.size() - 1);
    }

    void addTri(unsigned a, unsigned b, unsigned c) {
        idx.push_back(a);
        idx.push_back(b);
        idx.push_back(c);
    }

    void addQuad(unsigned a, unsigned b, unsigned c, unsigned d) {
        addTri(a, b, c);
        addTri(a, c, d);
    }

    // Oriented triangle helper: guarantees outward CCW winding wrt expectedNormal
    void addOrientedTri(const Vec3& p0, const Vec3& p1, const Vec3& p2,
                        const Vec3& expectedN,
                        const Vec2& uv0, const Vec2& uv1, const Vec2& uv2,
                        const Vec3& rgb = {1.0f, 1.0f, 1.0f}, float ao = 1.0f) {
        Vec3 g = (p1 - p0).cross(p2 - p0);
        Vec3 n = (expectedN.len2() > 1e-8f) ? expectedN.normalized() : g.normalized();
        if (g.dot(n) < 0.0f) {
            unsigned a = addVert(p0, n, uv0, rgb, ao);
            unsigned b = addVert(p2, n, uv2, rgb, ao);
            unsigned c = addVert(p1, n, uv1, rgb, ao);
            addTri(a, b, c);
        } else {
            unsigned a = addVert(p0, n, uv0, rgb, ao);
            unsigned b = addVert(p1, n, uv1, rgb, ao);
            unsigned c = addVert(p2, n, uv2, rgb, ao);
            addTri(a, b, c);
        }
    }

    void addOrientedQuad(const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3,
                         const Vec3& expectedN,
                         const Vec2& uv0, const Vec2& uv1, const Vec2& uv2, const Vec2& uv3,
                         const Vec3& rgb = {1.0f, 1.0f, 1.0f}, float ao = 1.0f) {
        Vec3 g = (p1 - p0).cross(p2 - p0);
        Vec3 n = (expectedN.len2() > 1e-8f) ? expectedN.normalized() : g.normalized();
        if (g.dot(n) < 0.0f) {
            unsigned a = addVert(p0, n, uv0, rgb, ao);
            unsigned b = addVert(p3, n, uv3, rgb, ao);
            unsigned c = addVert(p2, n, uv2, rgb, ao);
            unsigned d = addVert(p1, n, uv1, rgb, ao);
            addQuad(a, b, c, d);
        } else {
            unsigned a = addVert(p0, n, uv0, rgb, ao);
            unsigned b = addVert(p1, n, uv1, rgb, ao);
            unsigned c = addVert(p2, n, uv2, rgb, ao);
            unsigned d = addVert(p3, n, uv3, rgb, ao);
            addQuad(a, b, c, d);
        }
    }

    // Recompute smooth area-weighted normals over vertex range [startV, endV)
    void recomputeSmoothNormals(size_t startV, size_t endV,
                                int seamRings = 0, int seamStride = 0) {
        if (endV > verts.size()) endV = verts.size();
        if (startV >= endV) return;
        for (size_t i = startV; i < endV; i++) verts[i].norm = {0.0f, 0.0f, 0.0f};
        for (size_t k = 0; k + 2 < idx.size(); k += 3) {
            unsigned i0 = idx[k], i1 = idx[k + 1], i2 = idx[k + 2];
            if (i0 < startV || i0 >= endV || i1 < startV || i1 >= endV || i2 < startV || i2 >= endV)
                continue;
            Vec3 e1 = verts[i1].pos - verts[i0].pos;
            Vec3 e2 = verts[i2].pos - verts[i0].pos;
            Vec3 fn = e1.cross(e2); // 2x area-weighted normal
            verts[i0].norm += fn;
            verts[i1].norm += fn;
            verts[i2].norm += fn;
        }
        // Weld UV seam normals on loft/lathe rings
        if (seamRings > 0 && seamStride > 1) {
            for (int r = 0; r < seamRings; r++) {
                size_t a = startV + (size_t)(r * seamStride);
                size_t b = a + (size_t)(seamStride - 1);
                if (b < endV) {
                    Vec3 sum = verts[a].norm + verts[b].norm;
                    verts[a].norm = sum;
                    verts[b].norm = sum;
                }
            }
        }
        for (size_t i = startV; i < endV; i++) {
            float l = verts[i].norm.len();
            verts[i].norm = (l > 1e-7f) ? (verts[i].norm / l) : Vec3(0.0f, 1.0f, 0.0f);
        }
    }

    // Compute orthogonalized per-vertex tangents + bitangent handedness (Lengyel method)
    void computeTangents() {
        size_t n = verts.size();
        if (n == 0) return;
        std::vector<Vec3> tan1(n, {0.0f, 0.0f, 0.0f});
        std::vector<Vec3> tan2(n, {0.0f, 0.0f, 0.0f});

        for (size_t k = 0; k + 2 < idx.size(); k += 3) {
            unsigned i0 = idx[k], i1 = idx[k + 1], i2 = idx[k + 2];
            const Vec3& p0 = verts[i0].pos;
            const Vec3& p1 = verts[i1].pos;
            const Vec3& p2 = verts[i2].pos;
            const Vec2& w0 = verts[i0].uv;
            const Vec2& w1 = verts[i1].uv;
            const Vec2& w2 = verts[i2].uv;

            Vec3 e1 = p1 - p0;
            Vec3 e2 = p2 - p0;
            float du1 = w1.x - w0.x, dv1 = w1.y - w0.y;
            float du2 = w2.x - w0.x, dv2 = w2.y - w0.y;
            float det = du1 * dv2 - du2 * dv1;
            if (std::fabs(det) < 1e-8f) continue;
            float inv = 1.0f / det;
            Vec3 sdir = (e1 * dv2 - e2 * dv1) * inv;
            Vec3 tdir = (e2 * du1 - e1 * du2) * inv;
            tan1[i0] += sdir; tan1[i1] += sdir; tan1[i2] += sdir;
            tan2[i0] += tdir; tan2[i1] += tdir; tan2[i2] += tdir;
        }

        for (size_t i = 0; i < n; i++) {
            const Vec3& N = verts[i].norm;
            Vec3 T = tan1[i] - N * N.dot(tan1[i]);
            if (T.len2() < 1e-8f) {
                Vec3 ref = (std::fabs(N.y) < 0.9f) ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f);
                T = ref.cross(N).normalized();
                verts[i].tangent = Vec4(T, 1.0f);
            } else {
                T = T.normalized();
                float w = (N.cross(T).dot(tan2[i]) < 0.0f) ? -1.0f : 1.0f;
                verts[i].tangent = Vec4(T, w);
            }
        }
    }

    // ---- General Ring Loft (right-handed cross(U,V) = Axis -> guaranteed outward CCW!) ----
    struct LoftRing {
        Vec3 center{0, 0, 0};
        Vec3 axisU{1, 0, 0};
        Vec3 axisV{0, 0, -1}; // Note: cross(+X, -Z) = +Y!
        float rx = 0.1f;
        float rz = 0.1f;
        float vCoord = 0.0f;
        float ao = 1.0f;
        Vec3 rgb{1.0f, 1.0f, 1.0f};
        float rippleAmp = 0.0f;
        float rippleFreq = 4.0f;
        float ripplePhase = 0.0f;
        float frontBias = 0.0f; // extra +axisU bulge (e.g. chest / toe)
        float backBias = 0.0f;  // extra -axisU bulge
    };

    void addLoft(const std::vector<LoftRing>& rings, int segs,
                 bool capStart = true, bool capEnd = true, float uRepeat = 1.0f) {
        if (rings.size() < 2 || segs < 3) return;
        size_t baseV = verts.size();
        int stride = segs + 1;

        for (size_t r = 0; r < rings.size(); r++) {
            const LoftRing& rg = rings[r];
            for (int j = 0; j <= segs; j++) {
                float u = (float)j / (float)segs;
                float th = u * TAU;
                float ct = std::cos(th), st = std::sin(th);
                float rip = (rg.rippleAmp != 0.0f)
                    ? (1.0f + rg.rippleAmp * std::sin(th * rg.rippleFreq + rg.ripplePhase))
                    : 1.0f;
                float radU = rg.rx * rip;
                float radV = rg.rz * rip;
                if (ct > 0.0f && rg.frontBias != 0.0f) radU += rg.frontBias * ct;
                if (ct < 0.0f && rg.backBias != 0.0f)  radU += rg.backBias * (-ct);

                Vec3 radial = rg.axisU * (ct * radU) + rg.axisV * (st * radV);
                Vec3 pos = rg.center + radial;
                Vec3 n = (rg.axisU * (ct / std::max(radU, 1e-4f)) +
                          rg.axisV * (st / std::max(radV, 1e-4f))).normalized();
                addVert(pos, n, {u * uRepeat, rg.vCoord}, rg.rgb, rg.ao);
            }
        }

        for (size_t r = 0; r + 1 < rings.size(); r++) {
            unsigned r0 = (unsigned)(baseV + r * (size_t)stride);
            unsigned r1 = (unsigned)(baseV + (r + 1) * (size_t)stride);
            for (int j = 0; j < segs; j++) {
                addQuad(r0 + (unsigned)j, r0 + (unsigned)(j + 1),
                        r1 + (unsigned)(j + 1), r1 + (unsigned)j);
            }
        }

        size_t sideEndV = verts.size();
        recomputeSmoothNormals(baseV, sideEndV, (int)rings.size(), stride);

        // Flat / slightly domed end caps (separate vertices to keep cap crisp)
        if (capStart) {
            const LoftRing& rg = rings.front();
            Vec3 capN = rg.axisV.cross(rg.axisU).normalized(); // -Axis
            unsigned ctr = addVert(rg.center, capN, {0.5f, 0.5f}, rg.rgb, rg.ao * 0.9f);
            unsigned ringBase = (unsigned)verts.size();
            for (int j = 0; j <= segs; j++) {
                const Vertex& sv = verts[baseV + (size_t)j];
                float th = (float)j / (float)segs * TAU;
                addVert(sv.pos, capN, {0.5f + 0.5f * std::cos(th), 0.5f + 0.5f * std::sin(th)},
                        rg.rgb, rg.ao * 0.9f);
            }
            for (int j = 0; j < segs; j++) {
                addTri(ctr, ringBase + (unsigned)(j + 1), ringBase + (unsigned)j);
            }
        }
        if (capEnd) {
            const LoftRing& rg = rings.back();
            Vec3 capN = rg.axisU.cross(rg.axisV).normalized(); // +Axis
            size_t lastRow = baseV + (rings.size() - 1) * (size_t)stride;
            unsigned ctr = addVert(rg.center, capN, {0.5f, 0.5f}, rg.rgb, rg.ao);
            unsigned ringBase = (unsigned)verts.size();
            for (int j = 0; j <= segs; j++) {
                const Vertex& sv = verts[lastRow + (size_t)j];
                float th = (float)j / (float)segs * TAU;
                addVert(sv.pos, capN, {0.5f + 0.5f * std::cos(th), 0.5f + 0.5f * std::sin(th)},
                        rg.rgb, rg.ao);
            }
            for (int j = 0; j < segs; j++) {
                addTri(ctr, ringBase + (unsigned)j, ringBase + (unsigned)(j + 1));
            }
        }
    }

    // ---- Lathe around arbitrary right-handed axis (cross(U, V) = Axis) ----
    struct LathePt {
        float r;      // radius >= 0
        float h;      // position along axis
        float vCoord; // texture V
        float ao;
        Vec3 rgb{1.0f, 1.0f, 1.0f};
    };

    void addLathe(const Vec3& origin, const Vec3& axisU, const Vec3& axisV, const Vec3& axis,
                  const std::vector<LathePt>& prof, int segs,
                  bool smooth = true, float uRepeat = 1.0f) {
        if (prof.size() < 2 || segs < 3) return;
        size_t baseV = verts.size();
        int stride = segs + 1;

        for (size_t i = 0; i < prof.size(); i++) {
            const LathePt& p = prof[i];
            for (int j = 0; j <= segs; j++) {
                float u = (float)j / (float)segs;
                float th = u * TAU;
                Vec3 radial = axisU * std::cos(th) + axisV * std::sin(th);
                Vec3 pos = origin + axis * p.h + radial * p.r;
                addVert(pos, radial, {u * uRepeat, p.vCoord}, p.rgb, p.ao);
            }
        }

        for (size_t i = 0; i + 1 < prof.size(); i++) {
            unsigned r0 = (unsigned)(baseV + i * (size_t)stride);
            unsigned r1 = (unsigned)(baseV + (i + 1) * (size_t)stride);
            for (int j = 0; j < segs; j++) {
                unsigned a = r0 + (unsigned)j;
                unsigned b = r0 + (unsigned)(j + 1);
                unsigned c = r1 + (unsigned)(j + 1);
                unsigned d = r1 + (unsigned)j;
                if (prof[i].r > 1e-5f) addTri(a, b, c);
                if (prof[i + 1].r > 1e-5f) addTri(a, c, d);
            }
        }

        size_t endV = verts.size();
        if (smooth) {
            recomputeSmoothNormals(baseV, endV, (int)prof.size(), stride);
        } else {
            // Compute per-ring sharp facet normals
            recomputeSmoothNormals(baseV, endV, (int)prof.size(), stride);
        }
    }

    // ---- Cylinder / Hex Rod between two 3D endpoints ----
    void addCylinder(const Vec3& a, const Vec3& b, float r0, float r1, int segs,
                     bool capA = true, bool capB = true,
                     const Vec3& rgb = {1.0f, 1.0f, 1.0f}, float ao0 = 1.0f, float ao1 = 1.0f) {
        Vec3 ax = b - a;
        float len = ax.len();
        if (len < 1e-5f) return;
        ax = ax / len;
        Vec3 ref = (std::fabs(ax.y) < 0.9f) ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f);
        Vec3 u = ref.cross(ax).normalized();
        Vec3 v = ax.cross(u).normalized(); // cross(u, v) = ax!
        LoftRing lo0, lo1;
        lo0.center = a; lo0.axisU = u; lo0.axisV = v; lo0.rx = r0; lo0.rz = r0; lo0.vCoord = 0.0f; lo0.ao = ao0; lo0.rgb = rgb;
        lo1.center = b; lo1.axisU = u; lo1.axisV = v; lo1.rx = r1; lo1.rz = r1; lo1.vCoord = 1.0f; lo1.ao = ao1; lo1.rgb = rgb;
        addLoft({lo0, lo1}, segs, capA, capB);
    }

    // ---- Smooth Ellipsoid ----
    void addEllipsoid(const Vec3& center, const Vec3& radii, int slices, int stacks,
                      const Vec3& rgb = {1.0f, 1.0f, 1.0f}, float aoTop = 1.0f, float aoBot = 0.85f) {
        std::vector<LoftRing> rings;
        rings.reserve((size_t)stacks + 1);
        for (int i = 0; i <= stacks; i++) {
            float t = (float)i / (float)stacks;
            float phi = (t - 0.5f) * PI; // -PI/2 -> +PI/2
            float cp = std::cos(phi), sp = std::sin(phi);
            LoftRing rg;
            rg.center = center + Vec3(0.0f, sp * radii.y, 0.0f);
            rg.axisU = {1.0f, 0.0f, 0.0f};
            rg.axisV = {0.0f, 0.0f, -1.0f}; // cross(+X, -Z) = +Y
            rg.rx = std::max(0.0004f, cp * radii.x);
            rg.rz = std::max(0.0004f, cp * radii.z);
            rg.vCoord = t;
            rg.ao = lerpf(aoBot, aoTop, t);
            rg.rgb = rgb;
            rings.push_back(rg);
        }
        addLoft(rings, slices, false, false);
    }

    // ---- Chamfered Beveled Box (44 tris, crisp specular edges, outward CCW) ----
    void addBevelBox(const Vec3& center, const Vec3& halfExt, float bevel,
                     const Vec3& rgb = {1.0f, 1.0f, 1.0f}, float ao = 1.0f,
                     const Mat4& xform = Mat4::identity()) {
        float b = std::min(bevel, std::min(halfExt.x, std::min(halfExt.y, halfExt.z)) * 0.45f);
        float ix = halfExt.x - b;
        float iy = halfExt.y - b;
        float iz = halfExt.z - b;

        auto xpt = [&](const Vec3& p) { return xform.transformPoint(center + p); };
        auto xnr = [&](const Vec3& n) { return xform.transformDir(n).normalized(); };

        // 6 flat faces
        auto faceQuad = [&](const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3,
                            const Vec3& n, float faceAO) {
            addOrientedQuad(xpt(p0), xpt(p1), xpt(p2), xpt(p3), xnr(n),
                            {0, 0}, {1, 0}, {1, 1}, {0, 1}, rgb, ao * faceAO);
        };

        // +X, -X, +Y, -Y, +Z, -Z
        faceQuad({ halfExt.x, -iy, -iz}, { halfExt.x,  iy, -iz}, { halfExt.x,  iy,  iz}, { halfExt.x, -iy,  iz}, { 1, 0, 0}, 1.0f);
        faceQuad({-halfExt.x, -iy,  iz}, {-halfExt.x,  iy,  iz}, {-halfExt.x,  iy, -iz}, {-halfExt.x, -iy, -iz}, {-1, 0, 0}, 0.96f);
        faceQuad({-ix,  halfExt.y, -iz}, {-ix,  halfExt.y,  iz}, { ix,  halfExt.y,  iz}, { ix,  halfExt.y, -iz}, { 0, 1, 0}, 1.0f);
        faceQuad({-ix, -halfExt.y,  iz}, {-ix, -halfExt.y, -iz}, { ix, -halfExt.y, -iz}, { ix, -halfExt.y,  iz}, { 0,-1, 0}, 0.88f);
        faceQuad({-ix, -iy,  halfExt.z}, { ix, -iy,  halfExt.z}, { ix,  iy,  halfExt.z}, {-ix,  iy,  halfExt.z}, { 0, 0, 1}, 0.98f);
        faceQuad({ ix, -iy, -halfExt.z}, {-ix, -iy, -halfExt.z}, {-ix,  iy, -halfExt.z}, { ix,  iy, -halfExt.z}, { 0, 0,-1}, 0.95f);

        if (b > 1e-5f) {
            // 12 beveled edges
            for (int sy = -1; sy <= 1; sy += 2) {
                for (int sz = -1; sz <= 1; sz += 2) {
                    Vec3 n(0.0f, (float)sy, (float)sz);
                    faceQuad({-ix, sy * halfExt.y, sz * iz}, { ix, sy * halfExt.y, sz * iz},
                             { ix, sy * iy, sz * halfExt.z}, {-ix, sy * iy, sz * halfExt.z}, n, 0.96f);
                }
            }
            for (int sx = -1; sx <= 1; sx += 2) {
                for (int sz = -1; sz <= 1; sz += 2) {
                    Vec3 n((float)sx, 0.0f, (float)sz);
                    faceQuad({sx * halfExt.x, -iy, sz * iz}, {sx * halfExt.x,  iy, sz * iz},
                             {sx * ix,  iy, sz * halfExt.z}, {sx * ix, -iy, sz * halfExt.z}, n, 0.96f);
                }
            }
            for (int sx = -1; sx <= 1; sx += 2) {
                for (int sy = -1; sy <= 1; sy += 2) {
                    Vec3 n((float)sx, (float)sy, 0.0f);
                    faceQuad({sx * halfExt.x, sy * iy, -iz}, {sx * halfExt.x, sy * iy,  iz},
                             {sx * ix, sy * halfExt.y,  iz}, {sx * ix, sy * halfExt.y, -iz}, n, 0.96f);
                }
            }
            // 8 corner triangles
            for (int sx = -1; sx <= 1; sx += 2) {
                for (int sy = -1; sy <= 1; sy += 2) {
                    for (int sz = -1; sz <= 1; sz += 2) {
                        Vec3 n((float)sx, (float)sy, (float)sz);
                        Vec3 px(sx * halfExt.x, sy * iy, sz * iz);
                        Vec3 py(sx * ix, sy * halfExt.y, sz * iz);
                        Vec3 pz(sx * ix, sy * iy, sz * halfExt.z);
                        addOrientedTri(xpt(px), xpt(py), xpt(pz), xnr(n),
                                       {0, 0}, {1, 0}, {0.5f, 1}, rgb, ao * 0.95f);
                    }
                }
            }
        }
    }

    // ---- Curved Ribbon/Tube along 3D polyline (for drawstrings, backpack straps, laces) ----
    void addTubePath(const std::vector<Vec3>& pts, const std::vector<float>& radii,
                     int segs, bool capEnds = true,
                     const Vec3& rgb = {1.0f, 1.0f, 1.0f}, float ao = 1.0f) {
        if (pts.size() < 2) return;
        std::vector<LoftRing> rings;
        rings.reserve(pts.size());
        Vec3 prevU(0.0f, 0.0f, 1.0f);
        for (size_t i = 0; i < pts.size(); i++) {
            Vec3 tang;
            if (i == 0) tang = pts[1] - pts[0];
            else if (i + 1 == pts.size()) tang = pts[i] - pts[i - 1];
            else tang = pts[i + 1] - pts[i - 1];
            tang = tang.normalized();
            if (tang.len2() < 1e-6f) tang = {0, 1, 0};

            Vec3 u = prevU - tang * tang.dot(prevU);
            if (u.len2() < 1e-5f) {
                Vec3 ref = (std::fabs(tang.y) < 0.9f) ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
                u = ref.cross(tang).normalized();
            } else {
                u = u.normalized();
            }
            Vec3 v = tang.cross(u).normalized(); // cross(u, v) = tang!
            prevU = u;

            LoftRing rg;
            rg.center = pts[i];
            rg.axisU = u;
            rg.axisV = v;
            float r = (i < radii.size()) ? radii[i] : radii.back();
            rg.rx = r;
            rg.rz = r;
            rg.vCoord = (float)i / (float)(pts.size() - 1);
            rg.ao = ao;
            rg.rgb = rgb;
            rings.push_back(rg);
        }
        addLoft(rings, segs, capEnds, capEnds);
    }

    Mesh upload(int* outTris = nullptr) {
        computeTangents();
        Mesh m;
        m.upload(verts, idx);
        if (outTris) *outTris = (int)(idx.size() / 3);
        return m;
    }
};

// ============================================================================
//  Material, Sort-Key & Draw Submission Helpers (Zero Heap Allocation)
// ============================================================================

enum SkaterMatBucket : uint32_t {
    MKEY_DECK_GRIP = 1,
    MKEY_DECK_PLY,
    MKEY_DECK_ART,
    MKEY_CHROME,
    MKEY_TRUCK,
    MKEY_BUSHING,
    MKEY_WHEEL,
    MKEY_SHIELD,
    MKEY_HOODIE,
    MKEY_PANTS,
    MKEY_SKIN,
    MKEY_TRIM,
    MKEY_BELT,
    MKEY_PACK_BODY,
    MKEY_PACK_STRAP,
    MKEY_SHOE_UPPER,
    MKEY_SHOE_FOXING,
    MKEY_SHOE_SOLE,
    MKEY_SHOE_LACES,
    MKEY_FACE_HAIR,
    MKEY_CAP_CROWN,
    MKEY_CAP_BRIM,
    MKEY_MARKER_BASE,
    MKEY_MARKER_GLOW
};

inline uint32_t makeSortKey(const Material& m, SkaterMatBucket bucket) {
    // High bits group identical GL texture sets for minimal texture rebinds;
    // low 8 bits deterministically group identical scalar/tint uniforms!
    return ((m.alphaCutout ? 1u : 0u) << 31)
         | (((uint32_t)m.albedoTex & 0xFFu) << 23)
         | (((uint32_t)m.normalTex & 0xFFu) << 15)
         | (((uint32_t)m.ormTex & 0x7Fu) << 8)
         | ((uint32_t)bucket & 0xFFu);
}

inline Material tintedMat(const MaterialLibrary& mats, MatId id,
                          const Vec3& tint = {1.0f, 1.0f, 1.0f}) {
    Material m = mats.get(id);
    m.color = m.color * tint;
    return m;
}

inline Material solidMat(const MaterialLibrary& mats, const Vec3& col,
                         float roughness, float metallic = 0.0f, float emissive = 0.0f) {
    Material m;
    m.albedoTex = mats.whiteTex;
    m.normalTex = mats.flatNormTex;
    m.ormTex = 0; // Renderer uses uRoughness / uMetallic scalars cleanly when ormTex == 0
    m.color = col;
    m.roughness = roughness;
    m.metallic = metallic;
    m.uvScale = 1.0f;
    m.emissive = emissive;
    m.normalStrength = 0.0f;
    m.alpha = 1.0f;
    m.castShadow = true;
    return m;
}

inline void emitDraw(std::vector<DrawItem>& out, const Mesh& mesh,
                     const Mat4& model, const Material& mat,
                     uint32_t sortKey,
                     bool castShadow = true,
                     bool castShadowFar = true,
                     uint8_t lodTier = 0) {
    if (!mesh.valid()) return;
    DrawItem d;
    d.mesh = &mesh;
    d.model = model;
    d.mat = mat;
    d.mat.castShadow = castShadow;
    d.worldBounds = mesh.bounds.transformed(model);
    d.hasBounds = true;
    d.castShadow = castShadow;
    d.castShadowFar = castShadow && castShadowFar;
    d.lodTier = lodTier;
    d.matSortKey = sortKey;
    out.push_back(d);
}

// ============================================================================
//  Analytical 2-Bone IK, Anatomical Bend-Plane & Orthonormal Frame Helpers
// ============================================================================

inline Vec3 safeNorm(const Vec3& v, const Vec3& fallback) {
    float l2 = v.len2();
    if (l2 > 1e-8f && std::isfinite(l2)) {
        return v * (1.0f / std::sqrt(l2));
    }
    return fallback;
}

inline bool isVecFinite(const Vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

inline Vec3 clampPointOffset(const Vec3& anchor, const Vec3& pt, float maxDist) {
    Vec3 d = pt - anchor;
    float l = d.len();
    if (l > maxDist && l > 1e-5f) {
        return anchor + d * (maxDist / l);
    }
    return pt;
}

struct IKResult {
    Vec3 mid;
    Vec3 end;
};

inline IKResult solveTwoBoneIK(const Vec3& root, const Vec3& target,
                               float l1, float l2, const Vec3& poleDir) {
    Vec3 delta = target - root;
    float rawDist = delta.len();
    float minD = std::fabs(l1 - l2) + 0.015f;
    float maxD = l1 + l2 - 0.004f;
    float d = clampf(rawDist, minD, maxD);
    Vec3 dir = (rawDist > 1e-5f) ? (delta / rawDist) : Vec3(0.0f, -1.0f, 0.0f);

    float cosA = clampf((l1 * l1 + d * d - l2 * l2) / (2.0f * l1 * d), -1.0f, 1.0f);
    float sinA = std::sqrt(std::max(0.0f, 1.0f - cosA * cosA));

    Vec3 perp = poleDir - dir * dir.dot(poleDir);
    if (perp.len2() < 1e-6f) {
        Vec3 fb = (std::fabs(dir.y) < 0.9f) ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f);
        perp = fb - dir * dir.dot(fb);
    }
    perp = perp.normalized();

    IKResult res;
    res.mid = root + dir * (cosA * l1) + perp * (sinA * l1);
    res.end = root + dir * d;
    return res;
}

// Build right-handed orthonormal frame from primary up & forward hint (det = +1)
inline Mat4 frameFromFwdUp(const Vec3& fwdHint, const Vec3& upHint, const Vec3& origin) {
    Vec3 up = safeNorm(upHint, Vec3(0.0f, 1.0f, 0.0f));
    Vec3 fwd = fwdHint - up * fwdHint.dot(up);
    if (fwd.len2() < 1e-6f || !isVecFinite(fwd)) {
        Vec3 fb = (std::fabs(up.x) < 0.85f) ? Vec3(1.0f, 0.0f, 0.0f) : Vec3(0.0f, 0.0f, 1.0f);
        fwd = fb - up * fb.dot(up);
    }
    fwd = safeNorm(fwd, Vec3(1.0f, 0.0f, 0.0f));
    Vec3 rgt = safeNorm(fwd.cross(up), Vec3(0.0f, 0.0f, 1.0f));
    fwd = safeNorm(up.cross(rgt), fwd);
    return Mat4::fromBasis(fwd, up, rgt, origin);
}

// Build right-handed limb matrix mapping (0,0,0)->a, (0,refLen,0)->b, +X->fwdHint (det > 0)
inline Mat4 buildLimbMatClamped(const Vec3& a, const Vec3& b, const Vec3& fwdHint,
                                float refLen, float minS = 0.65f, float maxS = 1.38f) {
    Vec3 d = b - a;
    float len = d.len();
    if (len < 1e-4f || !std::isfinite(len)) {
        return frameFromFwdUp(fwdHint, Vec3(0.0f, 1.0f, 0.0f), a);
    }
    Vec3 yAx = d / len;
    Vec3 xAx = fwdHint - yAx * fwdHint.dot(yAx);
    if (xAx.len2() < 1e-6f || !isVecFinite(xAx)) {
        Vec3 fb = (std::fabs(yAx.x) < 0.85f) ? Vec3(1.0f, 0.0f, 0.0f) : Vec3(0.0f, 0.0f, 1.0f);
        xAx = fb - yAx * fb.dot(yAx);
    }
    xAx = safeNorm(xAx, Vec3(1.0f, 0.0f, 0.0f));
    Vec3 zAx = safeNorm(xAx.cross(yAx), Vec3(0.0f, 0.0f, 1.0f));
    xAx = safeNorm(yAx.cross(zAx), xAx);
    float ys = clampf(len / refLen, minS, maxS);
    return Mat4::fromBasis(xAx, yAx, zAx, a) * Mat4::scale({1.0f, ys, 1.0f});
}

// Compute stable anatomical bend-plane forward direction for 2-bone limb (root -> mid -> end).
// bendSign = +1.0f when joint bends forward (knee), -1.0f when joint bends backward (elbow).
inline Vec3 computeLimbPlaneFwd(const Vec3& root, const Vec3& mid, const Vec3& end,
                                const Vec3& fallbackFwd, float bendSign) {
    Vec3 chord = end - root;
    float cLen = chord.len();
    Vec3 bendVec(0.0f, 0.0f, 0.0f);
    if (cLen > 1e-4f && std::isfinite(cLen)) {
        Vec3 cDir = chord / cLen;
        Vec3 relMid = mid - root;
        bendVec = relMid - cDir * relMid.dot(cDir);
    }
    float bendMag = bendVec.len();
    float blend = smoothstep(0.014f, 0.080f, bendMag);
    if (blend > 1e-4f && bendMag > 1e-5f) {
        Vec3 planeDir = (bendVec / bendMag) * bendSign;
        Vec3 mixed = fallbackFwd.lerp(planeDir, blend);
        if (mixed.len2() > 1e-5f) return mixed.normalized();
        return planeDir;
    }
    return safeNorm(fallbackFwd, Vec3(1.0f, 0.0f, 0.0f));
}

// Orient a joint cap (knee / elbow / shoulder) cleanly along the limb bisector!
inline Mat4 buildJointCapMat(const Vec3& pos, const Vec3& inVec, const Vec3& outVec, const Vec3& fwdHint) {
    Vec3 a = safeNorm(inVec, Vec3(0.0f, -1.0f, 0.0f));
    Vec3 b = safeNorm(outVec, a);
    Vec3 bis = a + b;
    Vec3 yAx = (bis.len2() > 1e-4f) ? bis.normalized() : a;
    return frameFromFwdUp(fwdHint, yAx, pos);
}

inline bool isMatrixValid(const Mat4& m) {
    for (int i = 0; i < 16; i++) {
        if (!std::isfinite(m.m[i])) return false;
    }
    Vec3 c0(m(0, 0), m(0, 1), m(0, 2));
    Vec3 c1(m(1, 0), m(1, 1), m(1, 2));
    Vec3 c2(m(2, 0), m(2, 1), m(2, 2));
    return c0.len2() > 0.05f && c1.len2() > 0.05f && c2.len2() > 0.05f;
}

// ============================================================================
//  1. Pro Skateboard Mesh Builders (~2,600 tris total)
// ============================================================================

void buildDeckMeshes(Mesh& outGrip, Mesh& outPly, Mesh& outBottom, Mesh& outBolts, int& trisAcc) {
    // Non-uniform X sampling: denser near curved nose/tail tips for silky rounded silhouette
    std::vector<float> xs;
    xs.reserve(27);
    const int kTailN = 6;
    const int kMidN  = 10;
    const int kNoseN = 6;
    for (int i = 0; i < kTailN; i++) {
        float t = (float)i / (float)kTailN; // 0 (tip) -> 1 (flat start)
        float e = 1.0f - std::cos(t * PI * 0.5f); // clustered near tip
        xs.push_back(lerpf(DECK_TAIL_X + 0.004f, -0.225f, e));
    }
    for (int i = 0; i <= kMidN; i++) {
        float t = (float)i / (float)kMidN;
        xs.push_back(lerpf(-0.225f, 0.230f, t));
    }
    for (int i = 1; i <= kNoseN; i++) {
        float t = (float)i / (float)kNoseN;
        float e = std::sin(t * PI * 0.5f); // clustered near nose tip
        xs.push_back(lerpf(0.230f, DECK_NOSE_X - 0.004f, e));
    }

    const int nx = (int)xs.size();
    const int nz = 10;
    const float insetScale = 0.986f; // Ply rim seamlessly bridges outer 1.4% -> zero z-fighting

    // ---- (a) Top Grip-Tape Mesh ----
    {
        LocalMeshBuilder mb;
        for (int ix = 0; ix < nx; ix++) {
            float x = xs[ix];
            float hw = deckHalfWidth(x) * insetScale;
            for (int iz = 0; iz <= nz; iz++) {
                float tz = (float)iz / (float)nz;
                float z = lerpf(-hw, hw, tz);
                Vec3 pos(x, deckTopY(x, z), z);
                Vec3 n = deckTopNormal(x, z);
                Vec2 uv((x - DECK_TAIL_X) / (DECK_NOSE_X - DECK_TAIL_X) * 2.2f,
                        (z / DECK_HALF_W * 0.5f + 0.5f) * 0.7f);
                // Subtle grip wear AO near bolts & edge rails
                float dF = std::hypot(x - TRUCK_X, z);
                float dR = std::hypot(x + TRUCK_X, z);
                float boltAO = 1.0f - 0.14f * std::exp(-std::min(dF, dR) * 18.0f);
                float edgeAO = 1.0f - 0.10f * std::pow(std::fabs(tz * 2.0f - 1.0f), 3.0f);
                mb.addVert(pos, n, uv, {1.0f, 1.0f, 1.0f}, boltAO * edgeAO);
            }
        }
        int stride = nz + 1;
        for (int ix = 0; ix < nx - 1; ix++) {
            for (int iz = 0; iz < nz; iz++) {
                unsigned a = (unsigned)(ix * stride + iz);
                unsigned b = (unsigned)(ix * stride + iz + 1);
                unsigned c = (unsigned)((ix + 1) * stride + iz + 1);
                unsigned d = (unsigned)((ix + 1) * stride + iz);
                // cross(+Z, +X) = +Y (outward UP)
                mb.addQuad(a, b, c, d);
            }
        }
        // Rounded nose & tail cap fans to exact tips
        unsigned tailTip = mb.addVert({DECK_TAIL_X + 0.001f, deckTopY(DECK_TAIL_X, 0.0f), 0.0f},
                                      deckTopNormal(DECK_TAIL_X + 0.01f, 0.0f),
                                      {0.0f, 0.35f}, {1, 1, 1}, 0.90f);
        for (int iz = 0; iz < nz; iz++) {
            mb.addTri(tailTip, (unsigned)(iz + 1), (unsigned)iz);
        }
        unsigned noseTip = mb.addVert({DECK_NOSE_X - 0.001f, deckTopY(DECK_NOSE_X, 0.0f), 0.0f},
                                      deckTopNormal(DECK_NOSE_X - 0.01f, 0.0f),
                                      {2.2f, 0.35f}, {1, 1, 1}, 0.90f);
        unsigned lastRow = (unsigned)((nx - 1) * stride);
        for (int iz = 0; iz < nz; iz++) {
            mb.addTri(noseTip, lastRow + (unsigned)iz, lastRow + (unsigned)(iz + 1));
        }
        mb.recomputeSmoothNormals(0, mb.verts.size());
        int t = 0;
        outGrip = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (b) Bottom Pro Graphic Mesh ----
    {
        LocalMeshBuilder mb;
        for (int ix = 0; ix < nx; ix++) {
            float x = xs[ix];
            float hw = deckHalfWidth(x) * insetScale;
            for (int iz = 0; iz <= nz; iz++) {
                float tz = (float)iz / (float)nz;
                float z = lerpf(-hw, hw, tz);
                Vec3 pos(x, deckBotY(x, z), z);
                Vec3 n = -deckTopNormal(x, z);
                // Native 512x1024 portrait UV for Nano Banana deck art (un-mirrored looking at -Y w/ nose up:
                // U=0 at +Z left rail -> U=1 at -Z right rail; V=0 tail -> V=1 nose!)
                Vec2 uv(0.5f - (z / DECK_HALF_W) * 0.5f,
                        (x - DECK_TAIL_X) / (DECK_NOSE_X - DECK_TAIL_X));
                // Darkened contact AO directly under truck baseplates
                float dF = std::max(std::fabs(x - TRUCK_X) / 0.040f, std::fabs(z) / 0.032f);
                float dR = std::max(std::fabs(x + TRUCK_X) / 0.040f, std::fabs(z) / 0.032f);
                float truckAO = 1.0f - 0.42f * (1.0f - smoothstep(0.85f, 1.45f, std::min(dF, dR)));
                mb.addVert(pos, n, uv, {1.0f, 1.0f, 1.0f}, truckAO);
            }
        }
        int stride = nz + 1;
        for (int ix = 0; ix < nx - 1; ix++) {
            for (int iz = 0; iz < nz; iz++) {
                unsigned a = (unsigned)(ix * stride + iz);
                unsigned b = (unsigned)(ix * stride + iz + 1);
                unsigned c = (unsigned)((ix + 1) * stride + iz + 1);
                unsigned d = (unsigned)((ix + 1) * stride + iz);
                // Reverse winding -> outward DOWN (-Y)
                mb.addQuad(a, d, c, b);
            }
        }
        unsigned tailTip = mb.addVert({DECK_TAIL_X + 0.001f, deckBotY(DECK_TAIL_X, 0.0f), 0.0f},
                                      -deckTopNormal(DECK_TAIL_X + 0.01f, 0.0f),
                                      {0.5f, 0.0f}, {1, 1, 1}, 0.90f);
        for (int iz = 0; iz < nz; iz++) {
            mb.addTri(tailTip, (unsigned)iz, (unsigned)(iz + 1));
        }
        unsigned noseTip = mb.addVert({DECK_NOSE_X - 0.001f, deckBotY(DECK_NOSE_X, 0.0f), 0.0f},
                                      -deckTopNormal(DECK_NOSE_X - 0.01f, 0.0f),
                                      {0.5f, 1.0f}, {1, 1, 1}, 0.90f);
        unsigned lastRow = (unsigned)((nx - 1) * stride);
        for (int iz = 0; iz < nz; iz++) {
            mb.addTri(noseTip, lastRow + (unsigned)(iz + 1), lastRow + (unsigned)iz);
        }
        mb.recomputeSmoothNormals(0, mb.verts.size());
        int t = 0;
        outBottom = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (c) 7-Ply Laminated Stained Maple Beveled Perimeter Rim ----
    {
        // Build closed perimeter loop clockwise viewed from +Y:
        // cross(tangent, +Y) points OUTWARD!
        std::vector<Vec2> loop;
        loop.reserve(72);
        // +Z rail going from tail toward nose (+X)
        for (int ix = 0; ix < nx; ix++) {
            loop.push_back({xs[ix], deckHalfWidth(xs[ix])});
        }
        // Nose tip
        loop.push_back({DECK_NOSE_X, 0.0f});
        // -Z rail going from nose back toward tail (-X)
        for (int ix = nx - 1; ix >= 0; ix--) {
            loop.push_back({xs[ix], -deckHalfWidth(xs[ix])});
        }
        // Tail tip
        loop.push_back({DECK_TAIL_X, 0.0f});

        const int nP = (int)loop.size();
        // 4 vertical bevel levels across the 7-ply edge (bottom lip -> lower -> upper -> top lip)
        struct RimLevel { float s; float yFrac; float v; float ao; };
        const RimLevel levels[4] = {
            {insetScale, -0.50f, 0.00f, 0.84f},
            {1.000f,     -0.28f, 0.25f, 0.95f},
            {1.000f,      0.28f, 0.75f, 1.00f},
            {insetScale,  0.50f, 1.00f, 0.92f}
        };

        LocalMeshBuilder mb;
        float arcLen = 0.0f;
        std::vector<float> arc(nP + 1, 0.0f);
        for (int i = 0; i < nP; i++) {
            Vec2 d = loop[(i + 1) % nP] - loop[i];
            arcLen += d.len();
            arc[i + 1] = arcLen;
        }

        for (int lv = 0; lv < 4; lv++) {
            for (int i = 0; i <= nP; i++) {
                Vec2 p = loop[i % nP];
                float x = p.x * (levels[lv].s < 1.0f ? 0.996f : 1.0f);
                float z = p.y * levels[lv].s;
                float cy = deckCenterY(p.x, p.y);
                Vec3 pos(x, cy + levels[lv].yFrac * DECK_THICK, z);

                // Outward normal estimate
                Vec2 prev = loop[(i - 1 + nP) % nP];
                Vec2 next = loop[(i + 1) % nP];
                Vec2 tang = (next - prev).normalized();
                // CW loop in XZ (viewed from +Y): tangent (tx, tz) -> outward normal (-tz, tx)?
                // Check +Z rail going +X: tang=(+1, 0), outward=(0, +1) -> ( -tang.y, tang.x )!
                Vec3 outN(-tang.y, levels[lv].yFrac * 0.45f, tang.x);
                outN = outN.normalized();

                mb.addVert(pos, outN, {arc[i] * 2.2f, levels[lv].v}, {1, 1, 1}, levels[lv].ao);
            }
        }

        int stride = nP + 1;
        for (int lv = 0; lv < 3; lv++) {
            unsigned r0 = (unsigned)(lv * stride);
            unsigned r1 = (unsigned)((lv + 1) * stride);
            for (int i = 0; i < nP; i++) {
                // e1 = +tang, e2 = +Y -> cross(+tang, +Y) = outward!
                mb.addQuad(r0 + (unsigned)i, r0 + (unsigned)(i + 1),
                           r1 + (unsigned)(i + 1), r1 + (unsigned)i);
            }
        }
        mb.recomputeSmoothNormals(0, mb.verts.size(), 4, stride);
        int t = 0;
        outPly = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (d) 8 Countersunk Phillips Hardware Bolts (Front 2 gold-tinted nose markers!) ----
    {
        LocalMeshBuilder mb;
        const float truckXs[2] = {TRUCK_X, -TRUCK_X};
        const float boltDx[2]  = {0.027f, -0.027f};
        const float boltDz[2]  = {-0.021f, 0.021f};
        for (int ti = 0; ti < 2; ti++) {
            for (int bx = 0; bx < 2; bx++) {
                for (int bz = 0; bz < 2; bz++) {
                    float x = truckXs[ti] + boltDx[bx];
                    float z = boltDz[bz];
                    float y = deckTopY(x, z);
                    Vec3 n = deckTopNormal(x, z);
                    Vec3 u = Vec3(0.0f, 0.0f, 1.0f) - n * n.z;
                    u = u.normalized();
                    Vec3 v = n.cross(u).normalized(); // cross(u, v) = n!

                    // Front-most 2 bolts get classic skater gold hardware tint
                    bool noseMarker = (ti == 0 && bx == 0);
                    Vec3 col = noseMarker ? Vec3(1.0f, 0.80f, 0.28f) : Vec3(0.86f, 0.88f, 0.92f);

                    std::vector<LocalMeshBuilder::LathePt> prof = {
                        {0.0048f, -0.0004f, 0.0f, 0.74f, col},
                        {0.0046f,  0.0014f, 0.6f, 0.96f, col},
                        {0.0004f,  0.0012f, 1.0f, 0.60f, col * 0.55f} // recessed Phillips dimple
                    };
                    mb.addLathe({x, y, z}, u, v, n, prof, 6, true);
                }
            }
        }
        int t = 0;
        outBolts = mb.upload(&t);
        trisAcc += t;
    }
}

void buildTruckMeshes(Mesh& outBase, Mesh& outBushing, Mesh& outHanger, int& trisAcc) {
    // Truck local space: mounted at front truck (+X = nose, +Y = up, +Z = right).
    // Deck underside is at y = -0.0058m; axle center is at y = AXLE_Y (-0.049m).
    // Rear truck simply rotates this assembly 180 deg around Y!

    // ---- (a) Static Truck Baseplate + 4 Locknuts + Pivot Cup + Kingpin + Washers ----
    {
        LocalMeshBuilder mb;
        // Beveled cast aluminum baseplate
        mb.addBevelBox({0.0f, -0.0105f, 0.0f}, {0.036f, 0.0048f, 0.028f}, 0.0018f,
                       {0.92f, 0.93f, 0.96f}, 0.95f);

        // 4 mounting hex nuts underneath baseplate
        const float dx[2] = {0.027f, -0.027f};
        const float dz[2] = {-0.021f, 0.021f};
        for (int i = 0; i < 2; i++) {
            for (int j = 0; j < 2; j++) {
                mb.addCylinder({dx[i], -0.015f, dz[j]}, {dx[i], -0.0205f, dz[j]},
                               0.0042f, 0.0040f, 6, false, true, {0.75f, 0.77f, 0.80f}, 0.78f, 0.92f);
            }
        }

        // Pivot cup boss near nose end (+X) of baseplate
        mb.addCylinder({0.022f, -0.014f, 0.0f}, {0.027f, -0.031f, 0.0f},
                       0.0105f, 0.0085f, 8, false, true, {0.86f, 0.88f, 0.92f}, 0.75f, 0.90f);
        // Dark urethane pivot cup rim
        mb.addCylinder({0.026f, -0.028f, 0.0f}, {0.028f, -0.033f, 0.0f},
                       0.0068f, 0.0062f, 8, false, true, {0.18f, 0.18f, 0.20f}, 0.65f, 0.80f);

        // Angled kingpin shaft + top/bottom steel cup washers + kingpin hex locknut
        Vec3 kpBase(-0.005f, -0.014f, 0.0f);
        Vec3 kpDir = Vec3(-0.34f, -0.94f, 0.0f).normalized();
        Vec3 kpTip = kpBase + kpDir * 0.044f;

        mb.addCylinder(kpBase, kpTip, 0.0048f, 0.0048f, 6, false, true,
                       {0.78f, 0.80f, 0.84f}, 0.75f, 0.95f);
        Vec3 w0 = kpBase + kpDir * 0.004f;
        Vec3 w1 = kpBase + kpDir * 0.032f;
        mb.addCylinder(w0, w0 + kpDir * 0.0028f, 0.0128f, 0.0128f, 8, true, true,
                       {0.92f, 0.94f, 0.98f}, 0.85f, 0.96f);
        mb.addCylinder(w1, w1 + kpDir * 0.0028f, 0.0112f, 0.0112f, 8, true, true,
                       {0.92f, 0.94f, 0.98f}, 0.85f, 0.96f);
        Vec3 kn0 = kpBase + kpDir * 0.0348f;
        mb.addCylinder(kn0, kn0 + kpDir * 0.0072f, 0.0085f, 0.0082f, 6, true, true,
                       {0.94f, 0.95f, 0.98f}, 0.88f, 1.0f);

        int t = 0;
        outBase = mb.upload(&t);
        trisAcc += t * 2;
    }

    // ---- (b) Colored Polyurethane Bottom Barrel & Top Cone Bushings ----
    {
        LocalMeshBuilder mb;
        Vec3 kpBase(-0.005f, -0.014f, 0.0f);
        Vec3 kpDir = Vec3(-0.34f, -0.94f, 0.0f).normalized();
        Vec3 b0 = kpBase + kpDir * 0.0068f;
        Vec3 b1 = kpBase + kpDir * 0.0175f;
        mb.addCylinder(b0, b1, 0.0122f, 0.0118f, 10, true, true, {1.0f, 1.0f, 1.0f}, 0.82f, 0.95f);
        Vec3 c0 = kpBase + kpDir * 0.0225f;
        Vec3 c1 = kpBase + kpDir * 0.0320f;
        mb.addCylinder(c0, c1, 0.0118f, 0.0092f, 10, true, true, {1.0f, 1.0f, 1.0f}, 0.92f, 0.98f);

        int t = 0;
        outBushing = mb.upload(&t);
        trisAcc += t * 2;
    }

    // ---- (c) Dynamic Tapered Wing Hanger + Pivot Pin + Full Axle + Hex Locknuts ----
    {
        LocalMeshBuilder mb;
        const int nStations = 9;
        std::vector<LocalMeshBuilder::LoftRing> rings;
        rings.reserve(nStations);
        for (int i = 0; i < nStations; i++) {
            float tz = lerpf(-1.0f, 1.0f, (float)i / (float)(nStations - 1));
            float az = std::fabs(tz);
            float wing = 1.0f - 0.58f * smoothstep(0.18f, 0.92f, az);
            float z = tz * 0.068f;
            float cy = lerpf(-0.0445f, AXLE_Y, smoothstep(0.20f, 0.78f, az));
            float cx = lerpf(0.002f, 0.0f, smoothstep(0.15f, 0.75f, az));

            LocalMeshBuilder::LoftRing rg;
            rg.center = {cx, cy, z};
            rg.axisU = {1.0f, 0.0f, 0.0f};
            rg.axisV = {0.0f, 1.0f, 0.0f}; // cross(+X, +Y) = +Z!
            rg.rx = 0.0135f * wing + 0.0045f;
            rg.rz = 0.0125f * wing + 0.0045f;
            rg.vCoord = tz * 0.5f + 0.5f;
            rg.ao = lerpf(0.84f, 0.98f, az);
            rg.rgb = {0.93f, 0.94f, 0.97f};
            rings.push_back(rg);
        }
        mb.addLoft(rings, 8, true, true);

        mb.addCylinder({-0.011f, -0.036f, 0.0f}, {0.025f, -0.029f, 0.0f},
                       0.0115f, 0.0052f, 8, true, true, {0.88f, 0.90f, 0.93f}, 0.78f, 0.88f);
        mb.addCylinder({0.0f, AXLE_Y, -0.105f}, {0.0f, AXLE_Y, 0.105f},
                       0.0054f, 0.0054f, 8, true, true, {0.80f, 0.82f, 0.86f}, 0.85f, 0.85f);

        for (int s = -1; s <= 1; s += 2) {
            float zInner = s * (WHEEL_Z + WHEEL_WIDTH * 0.5f + 0.001f);
            float zOuter = s * (WHEEL_Z + WHEEL_WIDTH * 0.5f + 0.0068f);
            mb.addCylinder({0.0f, AXLE_Y, std::min(zInner, zOuter)},
                           {0.0f, AXLE_Y, std::max(zInner, zOuter)},
                           0.0076f, 0.0076f, 6, true, true,
                           {0.94f, 0.95f, 0.98f}, 0.92f, 0.98f);
        }

        int t = 0;
        outHanger = mb.upload(&t);
        trisAcc += t * 2;
    }
}

void buildWheelMeshes(Mesh& outTire, Mesh& outBearingMetal, Mesh& outBearingShield, int& trisAcc) {
    const Vec3 axU(1.0f, 0.0f, 0.0f);
    const Vec3 axV(0.0f, 1.0f, 0.0f);
    const Vec3 axZ(0.0f, 0.0f, 1.0f);
    const float hw = WHEEL_WIDTH * 0.5f;   // 0.0165
    const float R  = WHEEL_RADIUS;         // 0.0265

    // ---- (a) Lathed Conical Urethane Skate Wheel (smooth 14-seg conical profile) ----
    {
        LocalMeshBuilder mb;
        std::vector<LocalMeshBuilder::LathePt> prof = {
            {0.0108f, -hw * 0.62f, 0.02f, 0.55f}, // inner bearing pocket seat
            {0.0112f, -hw * 0.86f, 0.10f, 0.74f}, // inner pocket wall
            {0.0225f, -hw * 0.98f, 0.20f, 0.98f}, // inner conical sidewall (stripe zone!)
            {R * 0.97f, -hw * 0.74f, 0.30f, 1.00f}, // inner shoulder
            {R,        -hw * 0.48f, 0.42f, 0.94f}, // contact patch inner edge
            {R,         hw * 0.48f, 0.58f, 0.94f}, // contact patch outer edge
            {R * 0.97f, hw * 0.74f, 0.70f, 1.00f}, // outer shoulder
            {0.0225f,   hw * 0.98f, 0.80f, 0.98f}, // outer conical sidewall (stripe zone!)
            {0.0112f,   hw * 0.86f, 0.90f, 0.74f}, // outer pocket wall
            {0.0108f,   hw * 0.62f, 0.98f, 0.55f}  // outer bearing pocket seat
        };
        mb.addLathe({0, 0, 0}, axU, axV, axZ, prof, 14, true, 1.0f);
        int t = 0;
        outTire = mb.upload(&t);
        trisAcc += t * 4;
    }

    // ---- (b) Recessed Chrome Metal Bearing Races ----
    {
        LocalMeshBuilder mb;
        for (int side = -1; side <= 1; side += 2) {
            float z0 = side * (hw * 0.58f);
            float z1 = side * (hw * 0.82f);
            float za = std::min(z0, z1), zb = std::max(z0, z1);
            mb.addCylinder({0, 0, za}, {0, 0, zb}, 0.0110f, 0.0110f, 10, true, true,
                           {0.92f, 0.94f, 0.98f}, 0.85f, 0.95f);
        }
        int t = 0;
        outBearingMetal = mb.upload(&t);
        trisAcc += t * 4;
    }

    // ---- (c) Recessed Red Skate Bearing Shield ----
    {
        LocalMeshBuilder mb;
        for (int side = -1; side <= 1; side += 2) {
            float z0 = side * (hw * 0.64f);
            float z1 = side * (hw * 0.85f);
            float za = std::min(z0, z1), zb = std::max(z0, z1);
            mb.addCylinder({0, 0, za}, {0, 0, zb}, 0.0094f, 0.0094f, 10, true, true,
                           {1.0f, 1.0f, 1.0f}, 0.88f, 0.96f);
        }
        int t = 0;
        outBearingShield = mb.upload(&t);
        trisAcc += t * 4;
    }
}

// ============================================================================
//  2. Articulated High-Poly Skater Mesh Builders (~7,100 tris total)
//  Local space for all body parts: +X = front, +Y = up/distal, +Z = right
// ============================================================================

void buildTorsoAndBackpack(Mesh& outHoodie, Mesh& outTrim,
                           Mesh& outPackBody, Mesh& outPackStraps, int& trisAcc) {
    // ---- (a) Oversized Skate Hoodie Torso + Draped Resting Hood + Kangaroo Pocket ----
    {
        LocalMeshBuilder mb;
        struct TorsoSec {
            float y, rx, rz, cx, ao, ripAmp, frontB, backB;
        };
        const TorsoSec secs[] = {
            {-0.092f, 0.134f, 0.178f, 0.000f, 0.72f, 0.018f, 0.002f, 0.002f}, // boxy oversized ribbed hem
            {-0.056f, 0.140f, 0.184f, 0.001f, 0.85f, 0.022f, 0.006f, 0.004f}, // hem top fold
            { 0.005f, 0.142f, 0.186f, 0.003f, 0.94f, 0.028f, 0.009f, 0.006f}, // relaxed straight skate waist
            { 0.085f, 0.140f, 0.184f, 0.004f, 0.96f, 0.026f, 0.010f, 0.006f}, // mid waist
            { 0.165f, 0.138f, 0.188f, 0.004f, 0.97f, 0.022f, 0.012f, 0.006f}, // lower ribcage
            { 0.245f, 0.141f, 0.196f, 0.003f, 0.98f, 0.018f, 0.015f, 0.009f}, // lower chest
            { 0.325f, 0.143f, 0.205f, 0.002f, 1.00f, 0.016f, 0.016f, 0.012f}, // full chest & shoulder blades
            { 0.395f, 0.134f, 0.214f, 0.000f, 1.00f, 0.014f, 0.010f, 0.010f}, // broad skate hoodie shoulders
            { 0.445f, 0.114f, 0.182f,-0.004f, 0.96f, 0.012f, 0.004f, 0.006f}, // trapezius taper
            { 0.482f, 0.088f, 0.118f,-0.006f, 0.88f, 0.008f, 0.000f, 0.003f}, // collar base
            { 0.505f, 0.072f, 0.078f,-0.004f, 0.74f, 0.004f, 0.000f, 0.000f}  // neck opening
        };
        const int nSec = (int)(sizeof(secs) / sizeof(secs[0]));
        std::vector<LocalMeshBuilder::LoftRing> rings;
        rings.reserve(nSec);
        for (int i = 0; i < nSec; i++) {
            LocalMeshBuilder::LoftRing rg;
            rg.center = {secs[i].cx, secs[i].y, 0.0f};
            rg.axisU = {1.0f, 0.0f, 0.0f};
            rg.axisV = {0.0f, 0.0f, -1.0f}; // cross(+X, -Z) = +Y
            rg.rx = secs[i].rx;
            rg.rz = secs[i].rz;
            rg.vCoord = (float)i / (float)(nSec - 1) * 0.98f; // 0..0.09 ribbed hem, 0.54..0.69 chest stripe!
            rg.ao = secs[i].ao;
            rg.rippleAmp = secs[i].ripAmp;
            rg.rippleFreq = 5.0f;
            rg.ripplePhase = i * 0.55f;
            rg.frontBias = secs[i].frontB;
            rg.backBias = secs[i].backB;
            rings.push_back(rg);
        }
        mb.addLoft(rings, 20, true, true, 1.5f);

        // ---- Draped Resting Hood tucked snugly around collar & upper shoulder slope ----
        const int nHood = 9;
        std::vector<LocalMeshBuilder::LoftRing> hoodRings;
        hoodRings.reserve(nHood);
        for (int i = 0; i < nHood; i++) {
            float t = (float)i / (float)(nHood - 1); // 0 = left collar -> 0.5 = back nape -> 1 = right collar
            float ang = lerpf(-1.18f, 1.18f, t);
            float centerWeight = std::cos(ang * 0.95f); // 1 at back center, ~0.43 at collar sides
            // Nestled flush against upper back & trapezius slope (never juts rearward like a shelf!)
            Vec3 c(-0.056f - 0.062f * centerWeight,
                   0.474f - 0.072f * centerWeight * centerWeight,
                   std::sin(ang) * 0.104f);
            Vec3 tang(0.062f * 0.95f * std::sin(ang * 0.95f),
                      0.11f * std::sin(ang * 0.95f) * centerWeight,
                      std::cos(ang) * 0.104f);
            tang = tang.normalized();
            Vec3 u = Vec3(0.0f, 1.0f, 0.0f) - tang * tang.y;
            u = u.normalized();
            Vec3 v = tang.cross(u).normalized(); // cross(u, v) = tang

            LocalMeshBuilder::LoftRing rg;
            rg.center = c;
            rg.axisU = u;
            rg.axisV = v;
            float thick = lerpf(0.018f, 0.036f, centerWeight);
            rg.rx = thick * 0.92f; // vertical drape fullness
            rg.rz = thick * 0.68f; // slim front-to-back fold hugging shoulder blades
            rg.vCoord = lerpf(0.16f, 0.46f, t); // clean French-terry knit zone (no chest stripe!)
            rg.ao = lerpf(0.76f, 0.94f, centerWeight);
            rg.rippleAmp = 0.06f;
            rg.rippleFreq = 3.0f;
            rg.ripplePhase = t * 4.0f;
            hoodRings.push_back(rg);
        }
        mb.addLoft(hoodRings, 12, true, true, 1.0f);

        // ---- Front Kangaroo Pocket (+X lower belly) ----
        std::vector<LocalMeshBuilder::LoftRing> pocketRings;
        const float py[5] = {-0.012f, 0.028f, 0.082f, 0.138f, 0.162f};
        const float pw[5] = {0.118f, 0.122f, 0.106f, 0.084f, 0.072f};
        const float pd[5] = {0.008f, 0.020f, 0.022f, 0.018f, 0.007f};
        const float pao[5] = {0.68f, 0.92f, 0.98f, 0.94f, 0.72f};
        for (int i = 0; i < 5; i++) {
            LocalMeshBuilder::LoftRing rg;
            rg.center = {0.142f, py[i], 0.0f};
            rg.axisU = {1.0f, 0.0f, 0.0f};
            rg.axisV = {0.0f, 0.0f, -1.0f};
            rg.rx = pd[i];
            rg.rz = pw[i];
            rg.vCoord = lerpf(0.14f, 0.40f, (float)i / 4.0f);
            rg.ao = pao[i];
            pocketRings.push_back(rg);
        }
        mb.addLoft(pocketRings, 12, true, true, 0.6f);

        int t = 0;
        outHoodie = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (b) Inner Layered T-Shirt Collar, Bottom Tee Peek Hem & Hanging Drawstrings ----
    {
        LocalMeshBuilder mb;
        // Inner tee crew-neck collar peeking above hoodie neck
        std::vector<LocalMeshBuilder::LoftRing> collar;
        for (int i = 0; i < 4; i++) {
            float t = (float)i / 3.0f;
            LocalMeshBuilder::LoftRing rg;
            rg.center = {-0.002f, lerpf(0.490f, 0.522f, t), 0.0f};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            rg.rx = lerpf(0.068f, 0.060f, t);
            rg.rz = lerpf(0.074f, 0.064f, t);
            rg.vCoord = t;
            rg.ao = lerpf(0.75f, 0.96f, t);
            collar.push_back(rg);
        }
        mb.addLoft(collar, 14, false, true);

        // Layered inner tee tail peeking 2cm below the oversized boxy hoodie hem
        std::vector<LocalMeshBuilder::LoftRing> hem;
        for (int i = 0; i < 4; i++) {
            float t = (float)i / 3.0f;
            LocalMeshBuilder::LoftRing rg;
            rg.center = {0.0f, lerpf(-0.114f, -0.082f, t), 0.0f};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            rg.rx = lerpf(0.132f, 0.128f, t);
            rg.rz = lerpf(0.174f, 0.170f, t);
            rg.vCoord = t;
            rg.ao = lerpf(0.92f, 0.68f, t); // shaded right under hoodie hem
            rg.rippleAmp = 0.020f;
            rg.rippleFreq = 6.0f;
            hem.push_back(rg);
        }
        mb.addLoft(hem, 16, true, false);

        // Two natural hanging hoodie drawstrings with metal/plastic aglets
        for (int side = -1; side <= 1; side += 2) {
            float sz = (float)side;
            std::vector<Vec3> pts = {
                {0.074f, 0.482f, sz * 0.028f},
                {0.118f, 0.435f, sz * 0.036f},
                {0.146f, 0.375f, sz * 0.040f},
                {0.153f, 0.315f, sz * 0.036f},
                {0.151f, 0.275f, sz * 0.033f}
            };
            std::vector<float> rad = {0.0042f, 0.0040f, 0.0040f, 0.0040f, 0.0048f};
            mb.addTubePath(pts, rad, 6, true, {0.95f, 0.94f, 0.90f}, 0.94f);
        }

        int t = 0;
        outTrim = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (c) Optional Street Skate Backpack (Outfits 2 & 3, flush against hoodie back) ----
    {
        LocalMeshBuilder mb;
        struct PackSec { float y, cx, rx, rz, ao; };
        const PackSec ps[] = {
            {0.085f, -0.178f, 0.052f, 0.118f, 0.72f},
            {0.115f, -0.188f, 0.072f, 0.136f, 0.88f},
            {0.190f, -0.192f, 0.076f, 0.138f, 0.96f},
            {0.285f, -0.186f, 0.070f, 0.132f, 0.98f},
            {0.365f, -0.172f, 0.058f, 0.116f, 0.95f},
            {0.408f, -0.158f, 0.034f, 0.084f, 0.88f}
        };
        std::vector<LocalMeshBuilder::LoftRing> prings;
        for (int i = 0; i < 6; i++) {
            LocalMeshBuilder::LoftRing rg;
            rg.center = {ps[i].cx, ps[i].y, 0.0f};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            rg.rx = ps[i].rx; rg.rz = ps[i].rz;
            rg.vCoord = lerpf(0.32f, 0.92f, (float)i / 5.0f);
            rg.ao = ps[i].ao;
            prings.push_back(rg);
        }
        mb.addLoft(prings, 14, true, true);

        // Lower zippered organizer pocket protruding on outer back of pack
        mb.addBevelBox({-0.264f, 0.175f, 0.0f}, {0.022f, 0.070f, 0.102f}, 0.009f,
                       {0.85f, 0.85f, 0.88f}, 0.92f);
        int t = 0;
        outPackBody = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (d) Backpack Padded Shoulder Straps + Top Carry Loop ----
    {
        LocalMeshBuilder mb;
        for (int side = -1; side <= 1; side += 2) {
            float sz = (float)side;
            std::vector<Vec3> strap = {
                {-0.145f, 0.380f, sz * 0.085f},
                {-0.075f, 0.452f, sz * 0.118f},
                { 0.045f, 0.448f, sz * 0.134f},
                { 0.146f, 0.355f, sz * 0.132f},
                { 0.152f, 0.235f, sz * 0.138f},
                { 0.062f, 0.145f, sz * 0.176f},
                {-0.132f, 0.110f, sz * 0.132f}
            };
            std::vector<float> rad = {0.014f, 0.018f, 0.020f, 0.020f, 0.017f, 0.012f, 0.011f};
            mb.addTubePath(strap, rad, 8, true, {1.0f, 1.0f, 1.0f}, 0.88f);
        }
        // Top webbing haul loop
        std::vector<Vec3> loop = {
            {-0.158f, 0.405f, -0.040f},
            {-0.165f, 0.446f, -0.020f},
            {-0.165f, 0.452f,  0.020f},
            {-0.158f, 0.405f,  0.040f}
        };
        std::vector<float> lrad = {0.008f, 0.008f, 0.008f, 0.008f};
        mb.addTubePath(loop, lrad, 6, false, {0.9f, 0.9f, 0.9f}, 0.92f);

        int t = 0;
        outPackStraps = mb.upload(&t);
        trisAcc += t;
    }
}

void buildPelvisAndLegs(Mesh& outPelvis, Mesh& outBelt, Mesh& outBuckle,
                        Mesh& outThigh, Mesh& outKnee, Mesh& outShin, int& trisAcc) {
    // ---- (a) Baggy Skate Jeans Pelvis / Seat (tucks cleanly under boxy hoodie hem!) ----
    {
        LocalMeshBuilder mb;
        struct PelvSec { float y, rx, rz, cx, ao; };
        const PelvSec ps[] = {
            {-0.126f, 0.104f, 0.158f, -0.003f, 0.72f}, // seat / inseam base
            {-0.068f, 0.118f, 0.168f, -0.002f, 0.88f}, // relaxed hip
            {-0.012f, 0.119f, 0.166f,  0.000f, 0.94f}, // upper hip (inside hoodie hem)
            { 0.045f, 0.114f, 0.156f,  0.001f, 0.86f}, // waistband
            { 0.074f, 0.108f, 0.148f,  0.001f, 0.76f}  // top tuck inside hoodie
        };
        std::vector<LocalMeshBuilder::LoftRing> rings;
        for (int i = 0; i < 5; i++) {
            LocalMeshBuilder::LoftRing rg;
            rg.center = {ps[i].cx, ps[i].y, 0.0f};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            rg.rx = ps[i].rx; rg.rz = ps[i].rz;
            rg.vCoord = lerpf(0.02f, 0.18f, (float)i / 4.0f);
            rg.ao = ps[i].ao;
            rg.backBias = (i <= 1) ? 0.005f : 0.002f;
            rings.push_back(rg);
        }
        mb.addLoft(rings, 16, true, true, 1.4f);
        int t = 0;
        outPelvis = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (b) Leather Belt + Beveled Chrome Buckle ----
    {
        LocalMeshBuilder mb;
        std::vector<LocalMeshBuilder::LoftRing> rings;
        for (int i = 0; i < 3; i++) {
            float y = lerpf(0.022f, 0.056f, (float)i / 2.0f);
            LocalMeshBuilder::LoftRing rg;
            rg.center = {0.002f, y, 0.0f};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            rg.rx = 0.128f; rg.rz = 0.168f;
            rg.vCoord = (float)i / 2.0f;
            rg.ao = (i == 1) ? 0.95f : 0.78f;
            rings.push_back(rg);
        }
        mb.addLoft(rings, 18, false, false);
        int t = 0;
        outBelt = mb.upload(&t);
        trisAcc += t;
    }
    {
        LocalMeshBuilder mb;
        mb.addBevelBox({0.132f, 0.039f, 0.0f}, {0.006f, 0.021f, 0.028f}, 0.0025f,
                       {0.92f, 0.94f, 0.98f}, 0.96f);
        int t = 0;
        outBuckle = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (c) Baggy Skate Jeans Thigh (y: 0 hip -> THIGH_LEN knee) ----
    // axisU=+Z, axisV=+X (cross(+Z,+X)=+Y outward CCW!) aligns UV seam cleanly along lateral jeans outseam!
    {
        LocalMeshBuilder mb;
        const int nR = 11;
        std::vector<LocalMeshBuilder::LoftRing> rings;
        rings.reserve(nR);
        for (int i = 0; i < nR; i++) {
            float t = (float)i / (float)(nR - 1);
            float y = lerpf(-0.054f, THIGH_LEN + 0.028f, t);
            float capFade = smoothstep(0.0f, 0.12f, t) * (1.0f - 0.10f * smoothstep(0.90f, 1.0f, t));
            float baseR = lerpf(0.106f, 0.085f, t) * (0.76f + 0.24f * capFade);
            LocalMeshBuilder::LoftRing rg;
            rg.center = {0.0f, y, 0.0f};
            rg.axisU = {0, 0, 1}; rg.axisV = {1, 0, 0}; // cross(+Z, +X) = +Y!
            rg.rx = baseR * 0.96f; // lateral (+Z)
            rg.rz = baseR * 1.04f; // front-back (+X)
            rg.vCoord = lerpf(0.10f, 0.50f, t); // flows right into denim knee fade at v=0.52!
            rg.ao = lerpf(0.76f, 0.96f, smoothstep(0.0f, 0.25f, t));
            rg.rippleAmp = 0.028f * smoothstep(0.45f, 0.90f, t); // natural baggy denim folds
            rg.rippleFreq = 4.0f;
            rg.ripplePhase = t * 5.0f;
            rings.push_back(rg);
        }
        mb.addLoft(rings, 14, true, true, 1.0f);
        int t = 0;
        outThigh = mb.upload(&t);
        trisAcc += t * 2;
    }

    // ---- (d) Seamless Denim Knee Joint Cap (bisector-oriented at runtime!) ----
    {
        LocalMeshBuilder mb;
        mb.addEllipsoid({0.0f, 0.0f, 0.0f}, {0.086f, 0.083f, 0.081f}, 10, 6,
                        {1.0f, 1.0f, 1.0f}, 0.96f, 0.88f);
        for (auto& vt : mb.verts) vt.uv.y = lerpf(0.46f, 0.58f, vt.uv.y); // denim knee fade band!
        int t = 0;
        outKnee = mb.upload(&t);
        trisAcc += t * 2;
    }

    // ---- (e) Baggy Skate Jeans Shin + Turned-Up Denim Cuff (y: 0 knee -> SHIN_LEN ankle) ----
    {
        LocalMeshBuilder mb;
        struct ShinSec { float y, rx, rz, ao, rip; };
        const ShinSec ss[] = {
            {-0.026f, 0.083f, 0.080f, 0.90f, 0.015f}, // seamless knee overlap
            { 0.040f, 0.085f, 0.081f, 0.96f, 0.028f}, // calf baggy drape
            { 0.130f, 0.082f, 0.078f, 0.98f, 0.032f},
            { 0.220f, 0.078f, 0.075f, 0.98f, 0.030f},
            { 0.305f, 0.075f, 0.072f, 0.95f, 0.036f}, // stacking folds above cuff
            { 0.355f, 0.078f, 0.075f, 0.92f, 0.040f},
            { 0.372f, 0.071f, 0.068f, 0.65f, 0.010f}, // crease line above turned-up cuff
            { 0.378f, 0.077f, 0.075f, 0.96f, 0.010f}, // turned-up denim cuff outer lip
            { 0.412f, 0.075f, 0.073f, 0.90f, 0.008f}, // cuff bottom edge
            { 0.416f, 0.056f, 0.054f, 0.48f, 0.000f}  // recessed cuff inner opening
        };
        const int nS = (int)(sizeof(ss) / sizeof(ss[0]));
        std::vector<LocalMeshBuilder::LoftRing> rings;
        rings.reserve(nS);
        for (int i = 0; i < nS; i++) {
            LocalMeshBuilder::LoftRing rg;
            rg.center = {0.0f, ss[i].y, 0.0f};
            rg.axisU = {0, 0, 1}; rg.axisV = {1, 0, 0}; // lateral jeans outseam alignment!
            rg.rx = ss[i].rz; // lateral (+Z)
            rg.rz = ss[i].rx; // front-back (+X)
            rg.vCoord = lerpf(0.54f, 0.98f, (float)i / (float)(nS - 1));
            rg.ao = ss[i].ao;
            // Subtle lighter inside-out denim cuff tint on rows 7..8 (matches skater_ref.png!)
            if (i == 7 || i == 8) rg.rgb = {1.14f, 1.14f, 1.18f};
            rg.rippleAmp = ss[i].rip;
            rg.rippleFreq = 4.0f;
            rg.ripplePhase = i * 0.7f;
            rings.push_back(rg);
        }
        mb.addLoft(rings, 14, true, true, 1.0f);
        int t = 0;
        outShin = mb.upload(&t);
        trisAcc += t * 2;
    }
}

void buildSkateSneaker(bool isRight, Mesh& outUpper, Mesh& outFoxing,
                       Mesh& outSole, Mesh& outLaces, int& trisAcc) {
    // Origin (0,0,0) = center of flat rubber outsole bottom (flush with grip tape!).
    // +X = toe (+0.168m), -X = heel (-0.102m), +Y = up (collar ~0.095m), +Z = right.
    const float asym = isRight ? 1.0f : -1.0f;

    // Anatomical shoe outline helper in XZ (angle theta: 0=+X toe, PI=-X heel)
    auto shoeOutline = [&](float th, float scaleX, float scaleZ, float toeLift, float& outX, float& outZ) {
        float ct = std::cos(th), st = std::sin(th);
        float len = (ct >= 0.0f) ? (0.168f * scaleX) : (0.102f * scaleX);
        // Slightly fuller forefoot, narrower midfoot arch, snug rounded heel
        float archNarrow = 1.0f - 0.14f * std::exp(-std::pow((ct + 0.15f) * 2.5f, 2.0f));
        float toeRound   = (ct > 0.4f) ? (1.0f - 0.10f * (ct - 0.4f)) : 1.0f;
        float w = 0.051f * scaleZ * archNarrow * toeRound;
        // Subtle big-toe anatomical offset toward medial side
        float medialShift = asym * (-0.0055f) * std::max(0.0f, ct) * std::max(0.0f, ct);
        outX = ct * len;
        outZ = st * w + medialShift;
        (void)toeLift;
    };

    const int segs = 18;
    // Helper to build a shoe loft with arbitrary per-ring height & shape profile
    struct ShoeLayer {
        float yHeel, yMid, yToe;
        float sx, sz;
        float ao;
        Vec3 rgb;
    };
    auto buildShoeLoft = [&](LocalMeshBuilder& mb, const std::vector<ShoeLayer>& layers,
                             bool capBot, bool capTop, float vMin = 0.0f, float vMax = 1.0f) {
        size_t baseV = mb.verts.size();
        int stride = segs + 1;
        for (size_t r = 0; r < layers.size(); r++) {
            const ShoeLayer& L = layers[r];
            float vf = lerpf(vMin, vMax, (float)r / (float)(layers.size() - 1));
            for (int j = 0; j <= segs; j++) {
                float u = (float)j / (float)segs;
                float th = u * TAU;
                float x, zRaw;
                shoeOutline(th, L.sx, L.sz, 0.0f, x, zRaw);
                float ct = std::cos(th);
                float z = -std::sin(th) * (0.051f * L.sz *
                    (1.0f - 0.14f * std::exp(-std::pow((ct + 0.15f) * 2.5f, 2.0f))) *
                    ((ct > 0.4f) ? (1.0f - 0.10f * (ct - 0.4f)) : 1.0f))
                    + asym * (-0.0055f) * std::max(0.0f, ct) * std::max(0.0f, ct);
                (void)zRaw;

                float tFront = clampf((ct + 1.0f) * 0.5f, 0.0f, 1.0f);
                float y = (tFront < 0.5f)
                    ? lerpf(L.yHeel, L.yMid, tFront * 2.0f)
                    : lerpf(L.yMid, L.yToe, (tFront - 0.5f) * 2.0f);
                mb.addVert({x, y, z}, {ct, 0.2f, -std::sin(th)},
                           {u * 2.0f, vf}, L.rgb, L.ao);
            }
        }
        for (size_t r = 0; r + 1 < layers.size(); r++) {
            unsigned r0 = (unsigned)(baseV + r * (size_t)stride);
            unsigned r1 = (unsigned)(baseV + (r + 1) * (size_t)stride);
            for (int j = 0; j < segs; j++) {
                mb.addQuad(r0 + (unsigned)j, r0 + (unsigned)(j + 1),
                           r1 + (unsigned)(j + 1), r1 + (unsigned)j);
            }
        }
        mb.recomputeSmoothNormals(baseV, mb.verts.size(), (int)layers.size(), stride);

        if (capBot) {
            const ShoeLayer& L = layers.front();
            Vec3 ctrPos(0.025f, L.yMid, 0.0f);
            unsigned ctr = mb.addVert(ctrPos, {0, -1, 0}, {0.5f, vMin}, L.rgb, L.ao * 0.85f);
            unsigned rb = (unsigned)mb.verts.size();
            for (int j = 0; j <= segs; j++) {
                const Vertex& sv = mb.verts[baseV + (size_t)j];
                mb.addVert(sv.pos, {0, -1, 0}, {sv.pos.x * 3.0f + 0.5f, vMin}, L.rgb, L.ao * 0.85f);
            }
            for (int j = 0; j < segs; j++) mb.addTri(ctr, rb + (unsigned)(j + 1), rb + (unsigned)j);
        }
        if (capTop) {
            const ShoeLayer& L = layers.back();
            size_t lastRow = baseV + (layers.size() - 1) * (size_t)stride;
            Vec3 ctrPos(-0.015f, L.yMid, 0.0f);
            unsigned ctr = mb.addVert(ctrPos, {0, 1, 0}, {0.5f, vMax}, L.rgb, L.ao * 0.65f);
            unsigned rb = (unsigned)mb.verts.size();
            for (int j = 0; j <= segs; j++) {
                const Vertex& sv = mb.verts[lastRow + (size_t)j];
                mb.addVert(sv.pos, {0, 1, 0}, {sv.pos.x * 3.0f + 0.5f, vMax}, L.rgb, L.ao * 0.8f);
            }
            for (int j = 0; j < segs; j++) mb.addTri(ctr, rb + (unsigned)j, rb + (unsigned)(j + 1));
        }
    };

    // ---- (a) Gum/Waffle Outsole (y = 0.000 .. 0.009) ----
    {
        LocalMeshBuilder mb;
        buildShoeLoft(mb, {
            {0.000f, 0.000f, 0.003f, 0.99f, 0.99f, 0.72f, {1, 1, 1}},
            {0.009f, 0.009f, 0.012f, 1.01f, 1.01f, 0.86f, {1, 1, 1}}
        }, true, true);
        int t = 0;
        outSole = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (b) Thick White Vulcanized Foxing Tape & Front Toe Bumper (y = 0.008 .. 0.029) ----
    {
        LocalMeshBuilder mb;
        buildShoeLoft(mb, {
            {0.008f, 0.008f, 0.011f, 1.015f, 1.015f, 0.84f, {0.96f, 0.95f, 0.92f}},
            {0.019f, 0.019f, 0.024f, 1.022f, 1.022f, 0.98f, {0.99f, 0.98f, 0.96f}},
            {0.027f, 0.026f, 0.032f, 1.010f, 1.010f, 0.90f, {0.92f, 0.91f, 0.88f}}, // pinstripe groove
            {0.029f, 0.028f, 0.034f, 0.985f, 0.985f, 0.72f, {0.22f, 0.22f, 0.24f}}  // crisp dark foxing line!
        }, false, true);
        int t = 0;
        outFoxing = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (c) Sculpted Suede/Canvas Skate Shoe Upper + Padded Tongue + Crew Sock Cuff ----
    {
        LocalMeshBuilder mb;
        // Map v to [0.26..0.96]: shows stitched suede + Nano Banana curved white side stripe above foxing!
        buildShoeLoft(mb, {
            {0.026f, 0.025f, 0.030f, 0.98f, 0.98f, 0.76f, {1, 1, 1}},
            {0.044f, 0.043f, 0.042f, 0.95f, 0.96f, 0.95f, {1, 1, 1}}, // sleek toe box height
            {0.064f, 0.059f, 0.045f, 0.86f, 0.90f, 1.00f, {1, 1, 1}}, // vamp slope
            {0.084f, 0.072f, 0.046f, 0.68f, 0.82f, 0.98f, {1, 1, 1}}, // heel counter & midfoot
            {0.092f, 0.078f, 0.046f, 0.54f, 0.72f, 0.88f, {1, 1, 1}}  // padded ankle collar top
        }, false, true, 0.26f, 0.96f);

        // Plump angled padded skate tongue protruding over upper instep!
        std::vector<LocalMeshBuilder::LoftRing> tongue;
        for (int i = 0; i < 4; i++) {
            float t = (float)i / 3.0f;
            LocalMeshBuilder::LoftRing rg;
            rg.center = {lerpf(0.068f, 0.012f, t), lerpf(0.052f, 0.104f, t), asym * (-0.002f)};
            rg.axisU = {0.72f, 0.69f, 0.0f};
            rg.axisV = {0.0f, 0.0f, -1.0f};
            rg.rx = lerpf(0.014f, 0.017f, t);
            rg.rz = lerpf(0.033f, 0.035f, std::sin(t * PI * 0.85f + 0.25f));
            rg.vCoord = lerpf(0.68f, 0.94f, t); // clean suede zone on tongue!
            rg.ao = lerpf(0.84f, 1.0f, t);
            tongue.push_back(rg);
        }
        mb.addLoft(tongue, 10, true, true);

        // Recessed dark crew-sock ankle bridge inside collar (eliminates gaps on flicks/pushes/ragdoll!)
        std::vector<LocalMeshBuilder::LoftRing> sock;
        for (int i = 0; i < 3; i++) {
            float t = (float)i / 2.0f;
            LocalMeshBuilder::LoftRing rg;
            rg.center = {ANKLE_X_OFF, lerpf(0.070f, 0.114f, t), 0.0f};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            rg.rx = lerpf(0.046f, 0.042f, t);
            rg.rz = lerpf(0.041f, 0.038f, t);
            rg.vCoord = lerpf(0.76f, 0.94f, t);
            rg.ao = lerpf(0.68f, 0.86f, t);
            rg.rgb = {0.42f, 0.43f, 0.46f};
            sock.push_back(rg);
        }
        mb.addLoft(sock, 10, false, true);

        int t = 0;
        outUpper = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (d) 5 Crisscross Skate Laces across the Vamp ----
    {
        LocalMeshBuilder mb;
        for (int k = 0; k < 5; k++) {
            float f = (float)k / 4.0f;
            float x = lerpf(0.095f, 0.032f, f);
            float y = lerpf(0.053f, 0.086f, f);
            float w = lerpf(0.025f, 0.033f, f);
            mb.addBevelBox({x, y, 0.0f}, {0.0045f, 0.0025f, w}, 0.0f,
                           {0.98f, 0.98f, 0.96f}, 0.96f,
                           Mat4::rotateAxis({0, 0, 1}, -0.42f));
        }
        int t = 0;
        outLaces = mb.upload(&t);
        trisAcc += t;
    }
}

void buildArmsAndHands(Mesh& outShoulder, Mesh& outUpperArm, Mesh& outElbow, Mesh& outForearm,
                       Mesh& outHandL, Mesh& outHandR, int& trisAcc) {
    // ---- (a0) Seamless Hoodie Shoulder / Deltoid Joint Bridge ----
    {
        LocalMeshBuilder mb;
        mb.addEllipsoid({0.0f, 0.0f, 0.0f}, {0.080f, 0.078f, 0.078f}, 10, 6,
                        {1.0f, 1.0f, 1.0f}, 0.98f, 0.78f);
        for (auto& vt : mb.verts) vt.uv.y = lerpf(0.16f, 0.44f, vt.uv.y); // clean hoodie knit!
        int t = 0;
        outShoulder = mb.upload(&t);
        trisAcc += t * 2;
    }

    // ---- (a) Hoodie Upper Sleeve (y: 0 shoulder -> UARM_LEN elbow) ----
    {
        LocalMeshBuilder mb;
        const int nR = 9;
        std::vector<LocalMeshBuilder::LoftRing> rings;
        for (int i = 0; i < nR; i++) {
            float t = (float)i / (float)(nR - 1);
            float y = lerpf(-0.048f, UARM_LEN + 0.022f, t);
            float cap = smoothstep(0.0f, 0.14f, t);
            float r = lerpf(0.076f, 0.058f, t) * (0.74f + 0.26f * cap);
            LocalMeshBuilder::LoftRing rg;
            rg.center = {0, y, 0};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            rg.rx = r * 1.03f; rg.rz = r * 0.97f;
            rg.vCoord = lerpf(0.14f, 0.48f, t); // pure hoodie knit (clean with hoodie_knit.png & fallback!)
            rg.ao = lerpf(0.76f, 0.96f, cap);
            rg.rippleAmp = 0.030f * smoothstep(0.25f, 0.85f, t);
            rg.rippleFreq = 4.0f;
            rg.ripplePhase = t * 4.2f;
            rings.push_back(rg);
        }
        mb.addLoft(rings, 12, true, true);
        int t = 0;
        outUpperArm = mb.upload(&t);
        trisAcc += t * 2;
    }

    // ---- (b) Hoodie Elbow Joint Bridge ----
    {
        LocalMeshBuilder mb;
        mb.addEllipsoid({0, 0, 0}, {0.059f, 0.057f, 0.057f}, 10, 6, {1, 1, 1}, 0.96f, 0.88f);
        for (auto& vt : mb.verts) vt.uv.y = lerpf(0.20f, 0.44f, vt.uv.y); // pure hoodie knit!
        int t = 0;
        outElbow = mb.upload(&t);
        trisAcc += t * 2;
    }

    // ---- (c) Hoodie Forearm Sleeve + Ribbed Wrist Cuff (y: 0 elbow -> FARM_LEN wrist) ----
    {
        LocalMeshBuilder mb;
        struct FarmSec { float y, r, ao, rip; };
        const FarmSec fs[] = {
            {-0.022f, 0.058f, 0.90f, 0.015f},
            { 0.045f, 0.059f, 0.96f, 0.030f},
            { 0.125f, 0.055f, 0.98f, 0.035f},
            { 0.190f, 0.056f, 0.94f, 0.045f}, // loose hoodie sleeve gather above cuff
            { 0.212f, 0.042f, 0.72f, 0.020f}, // cuff seam crease
            { 0.222f, 0.043f, 0.92f, 0.025f}, // ribbed knit wrist cuff
            { 0.254f, 0.039f, 0.88f, 0.025f},
            { 0.258f, 0.030f, 0.50f, 0.000f}  // inner cuff opening shadow
        };
        const int nF = (int)(sizeof(fs) / sizeof(fs[0]));
        std::vector<LocalMeshBuilder::LoftRing> rings;
        for (int i = 0; i < nF; i++) {
            LocalMeshBuilder::LoftRing rg;
            rg.center = {0, fs[i].y, 0};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            rg.rx = fs[i].r; rg.rz = fs[i].r * 0.96f;
            rg.vCoord = (i < 5) ? lerpf(0.46f, 0.14f, (float)i / 4.0f)
                                : lerpf(0.08f, 0.01f, (float)(i - 5) / 2.0f);
            rg.ao = fs[i].ao;
            rg.rippleAmp = fs[i].rip;
            rg.rippleFreq = (i >= 5) ? 8.0f : 4.0f; // fine knit ribs on wrist cuff
            rings.push_back(rg);
        }
        mb.addLoft(rings, 12, true, true);
        int t = 0;
        outForearm = mb.upload(&t);
        trisAcc += t * 2;
    }

    // ---- (d) True-Handed Sculpted Palms, Opposable Thumbs & Curled Fingers (L & R) ----
    // Local space: +Y wrist->fingertips, -X palm interior / grip curl, +X knuckles,
    // +Z thumb side on RIGHT hand, -Z thumb side on LEFT hand!
    auto buildHand = [&](bool isRight, Mesh& outHand) {
        LocalMeshBuilder mb;
        const float ts = isRight ? 1.0f : -1.0f; // thumb Z sign

        // Wrist + sculpted cupped palm
        struct PalmSec { float y, cx, rx, rz, ao; };
        const PalmSec ps[] = {
            {-0.018f,  0.000f, 0.023f, 0.028f, 0.72f}, // wrist inside cuff
            { 0.010f,  0.000f, 0.019f, 0.030f, 0.86f}, // wrist heel
            { 0.042f, -0.002f, 0.016f, 0.039f, 0.96f}, // mid palm
            { 0.076f, -0.004f, 0.015f, 0.041f, 0.98f}, // knuckle ridge
            { 0.090f, -0.006f, 0.013f, 0.037f, 0.94f}  // finger roots
        };
        std::vector<LocalMeshBuilder::LoftRing> pr;
        for (int i = 0; i < 5; i++) {
            LocalMeshBuilder::LoftRing rg;
            rg.center = {ps[i].cx, ps[i].y, 0.0f};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            rg.rx = ps[i].rx; rg.rz = ps[i].rz;
            rg.vCoord = (float)i / 4.0f;
            rg.ao = ps[i].ao;
            pr.push_back(rg);
        }
        mb.addLoft(pr, 8, true, true);

        // Articulated opposable thumb curving inward toward palm (-X)
        std::vector<Vec3> thumbPts = {
            {-0.005f, 0.028f, ts * 0.032f},
            {-0.016f, 0.056f, ts * 0.050f},
            {-0.032f, 0.084f, ts * 0.048f},
            {-0.042f, 0.104f, ts * 0.038f}
        };
        std::vector<float> thumbRad = {0.0135f, 0.0115f, 0.0098f, 0.0078f};
        mb.addTubePath(thumbPts, thumbRad, 6, true, {1, 1, 1}, 0.94f);

        // Distinct Index Finger with natural 38-deg grab curl toward -X
        std::vector<Vec3> idxPts = {
            {-0.005f, 0.086f, ts * 0.025f},
            {-0.014f, 0.114f, ts * 0.026f},
            {-0.032f, 0.138f, ts * 0.024f},
            {-0.050f, 0.151f, ts * 0.021f}
        };
        std::vector<float> idxRad = {0.0098f, 0.0088f, 0.0078f, 0.0064f};
        mb.addTubePath(idxPts, idxRad, 5, true, {1, 1, 1}, 0.96f);

        // Middle, Ring & Pinky fingers (individually sculpted curved tubes for realistic grab wrap!)
        const float fz[3]  = { ts * 0.006f, -ts * 0.012f, -ts * 0.029f };
        const float flen[3]= { 1.04f,        0.96f,        0.78f       };
        const float frad[3]= { 0.0096f,      0.0090f,      0.0076f     };
        for (int f = 0; f < 3; f++) {
            float L = flen[f];
            std::vector<Vec3> fp = {
                {-0.005f, 0.086f,                 fz[f]},
                {-0.015f, 0.086f + 0.030f * L,    fz[f]},
                {-0.035f, 0.086f + 0.054f * L,    fz[f]},
                {-0.054f, 0.086f + 0.067f * L,    fz[f]}
            };
            std::vector<float> fr = {frad[f], frad[f] * 0.90f, frad[f] * 0.80f, frad[f] * 0.65f};
            mb.addTubePath(fp, fr, 5, true, {1, 1, 1}, 0.94f - f * 0.03f);
        }

        int t = 0;
        outHand = mb.upload(&t);
        trisAcc += t;
    };

    buildHand(false, outHandL);
    buildHand(true,  outHandR);
}

void buildHeadAndHeadwear(Mesh& outNeck, Mesh& outHead, Mesh& outFaceHair,
                          Mesh& outCapCrown, Mesh& outCapBrim, Mesh& outBeanie, int& trisAcc) {
    // ---- (a) Anatomical Neck (y: 0 chest top -> NECK_LEN head base) ----
    {
        LocalMeshBuilder mb;
        std::vector<LocalMeshBuilder::LoftRing> rings;
        for (int i = 0; i < 5; i++) {
            float t = (float)i / 4.0f;
            LocalMeshBuilder::LoftRing rg;
            rg.center = {lerpf(-0.004f, 0.004f, t), lerpf(-0.024f, NECK_LEN + 0.024f, t), 0.0f};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            float r = lerpf(0.058f, 0.050f, std::sin(t * PI * 0.8f));
            rg.rx = r * 1.04f; rg.rz = r * 0.94f;
            rg.vCoord = t;
            rg.ao = lerpf(0.74f, 0.84f, t); // shaded under jaw & at collar
            rings.push_back(rg);
        }
        mb.addLoft(rings, 12, true, true);
        int t = 0;
        outNeck = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (b) Sculpted Anatomical Head (Skull + Jaw/Chin + Brow + Nose + Lips + Ears + Facial Shading) ----
    // Local space: origin at head center, +X = face forward, +Y = up, +Z = right ear
    {
        LocalMeshBuilder mb;
        const int slices = 20;
        const int stacks = 14;
        size_t baseV = mb.verts.size();
        int stride = slices + 1;

        for (int i = 0; i <= stacks; i++) {
            float v = (float)i / (float)stacks;
            float phi = (v - 0.5f) * PI; // -PI/2 (chin/jaw base) -> +PI/2 (crown)
            float cp = std::cos(phi), sp = std::sin(phi);

            for (int j = 0; j <= slices; j++) {
                float u = (float)j / (float)slices;
                float th = u * TAU;
                float ct = std::cos(th), st = std::sin(th); // ct=+1 front, st=-1 right (+Z)

                // Base cranial ellipsoid (slightly elongated front-to-back, realistic athletic skater head)
                float x = cp * ct * 0.102f;
                float y = sp * 0.118f;
                float z = -cp * st * 0.088f; // matches cross(+X, -Z) = +Y outward winding!

                float ao = 1.0f;
                Vec3 faceTint(1.0f, 1.0f, 1.0f);

                // Jaw & chin sculpting (clean athletic jawline + subtle warm shadow under jaw)
                if (sp < 0.0f) {
                    float low = -sp;
                    float chinMask = std::max(0.0f, ct);
                    z *= lerpf(1.0f, 0.65f, low * (0.65f + 0.35f * chinMask));
                    x += 0.017f * std::pow(chinMask, 2.0f) * std::sin(low * PI);
                    float jawShade = smoothstep(0.32f, 0.88f, low);
                    ao *= lerpf(1.0f, 0.70f, jawShade);
                    // Subtle warm-cool lower jaw / light stubble shadow for facial readability
                    float stubble = smoothstep(0.36f, 0.78f, low) * smoothstep(0.25f, 0.85f, ct);
                    faceTint = faceTint.lerp({0.90f, 0.86f, 0.84f}, stubble * 0.38f);
                }
                if (ct < 0.0f && sp > -0.15f) {
                    x -= 0.012f * (-ct) * std::cos(phi * 1.1f);
                }

                // Cheekbone & warm cheek blush
                float cheek = std::exp(-std::pow((sp + 0.07f) * 4.5f, 2.0f)) *
                              std::exp(-std::pow((std::fabs(st) - 0.56f) * 3.2f, 2.0f)) *
                              std::max(0.0f, ct);
                x += 0.0065f * cheek;
                z += (z >= 0.0f ? 1.0f : -1.0f) * 0.0055f * cheek;
                faceTint = faceTint.lerp({1.04f, 0.93f, 0.90f}, cheek * 0.45f);

                // Brow ridge & subtle forehead highlight
                float brow = std::exp(-std::pow((sp - 0.27f) * 7.2f, 2.0f)) *
                             std::pow(std::max(0.0f, ct), 2.8f);
                x += 0.0080f * brow;

                // Eye sockets (recessed with natural brow-shadow AO)
                float eyeOrbit = std::exp(-std::pow((sp - 0.10f) * 8.2f, 2.0f)) *
                                 std::exp(-std::pow((std::fabs(st) - 0.33f) * 6.5f, 2.0f)) *
                                 std::max(0.0f, ct);
                x -= 0.0085f * eyeOrbit;
                ao *= (1.0f - 0.28f * eyeOrbit);

                // Sculpted nose bridge, tip & under-nose philtrum shadow
                float noseProfile = std::exp(-std::pow((sp + 0.035f) * 6.4f, 2.0f)) *
                                    std::exp(-std::pow(st * 8.8f, 2.0f)) *
                                    std::pow(std::max(0.0f, ct), 4.0f);
                float noseShape = noseProfile * (sp < -0.10f ? 0.42f : 1.0f);
                x += 0.0235f * noseShape;
                faceTint = faceTint.lerp({1.04f, 0.94f, 0.91f}, noseShape * 0.40f);
                if (sp < -0.10f && sp > -0.23f && std::fabs(st) < 0.17f && ct > 0.68f) {
                    ao *= 0.76f;
                }

                // Defined lips with subtle vermilion tone & mouth parting shadow
                float lips = std::exp(-std::pow((sp + 0.33f) * 11.5f, 2.0f)) *
                             std::exp(-std::pow(st * 4.8f, 2.0f)) *
                             std::pow(std::max(0.0f, ct), 3.0f);
                x += 0.0058f * lips;
                faceTint = faceTint.lerp({0.84f, 0.64f, 0.61f}, lips * 0.75f);
                float mouthLine = std::exp(-std::pow((sp + 0.34f) * 26.0f, 2.0f)) *
                                  std::exp(-std::pow(st * 5.2f, 2.0f)) *
                                  std::pow(std::max(0.0f, ct), 3.0f);
                ao *= (1.0f - 0.30f * mouthLine);

                mb.addVert({x, y, z}, Vec3(x, y, z).normalized(), {u, v}, faceTint, ao);
            }
        }
        for (int i = 0; i < stacks; i++) {
            unsigned r0 = (unsigned)(baseV + (size_t)(i * stride));
            unsigned r1 = (unsigned)(baseV + (size_t)((i + 1) * stride));
            for (int j = 0; j < slices; j++) {
                unsigned a = r0 + (unsigned)j;
                unsigned b = r0 + (unsigned)(j + 1);
                unsigned c = r1 + (unsigned)(j + 1);
                unsigned d = r1 + (unsigned)j;
                if (i > 0) mb.addTri(a, b, c);
                if (i < stacks - 1) mb.addTri(a, c, d);
            }
        }
        mb.recomputeSmoothNormals(baseV, mb.verts.size(), stacks + 1, stride);

        // Sculpted Left & Right Ears with warm ear-cartilage tint
        for (int side = -1; side <= 1; side += 2) {
            float sz = (float)side;
            mb.addEllipsoid({-0.012f, 0.002f, sz * 0.088f}, {0.018f, 0.027f, 0.011f},
                            6, 4, {0.98f, 0.89f, 0.86f}, 0.95f, 0.76f);
        }

        int t = 0;
        outHead = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (c) Crisp Multi-Tone Eyes (Sclera + Iris + Lash), Brows & Layered Skater Hair ----
    // Rendered with neutral white solidMat so exact vertex RGBs shine cleanly in 1 draw call!
    {
        LocalMeshBuilder mb;
        const Vec3 scleraCol(0.88f, 0.86f, 0.83f);
        const Vec3 irisCol  (0.10f, 0.08f, 0.065f);
        const Vec3 lashCol  (0.14f, 0.10f, 0.08f);
        const Vec3 browCol  (0.16f, 0.115f, 0.082f);
        const Vec3 hairCol  (0.19f, 0.135f, 0.095f);
        const Vec3 hairDark (0.14f, 0.10f, 0.072f);

        for (int side = -1; side <= 1; side += 2) {
            float sz = (float)side;
            // Subtle off-white sclera seated cleanly inside eye orbit
            mb.addEllipsoid({0.0865f, 0.0125f, sz * 0.0305f}, {0.0070f, 0.0062f, 0.0115f},
                            6, 4, scleraCol, 0.95f, 0.82f);
            // Dark expressive iris & pupil centered in sclera
            mb.addEllipsoid({0.0915f, 0.0125f, sz * 0.0300f}, {0.0042f, 0.0052f, 0.0058f},
                            6, 4, irisCol, 1.0f, 0.92f);
            // Crisp upper eyelid/lash contour
            mb.addBevelBox({0.0905f, 0.0185f, sz * 0.0305f}, {0.0045f, 0.0020f, 0.0125f}, 0.0f,
                           lashCol, 0.88f, Mat4::rotateAxis({1, 0, 0}, sz * 0.08f));
            // Sculpted expressive eyebrow arch following brow ridge
            mb.addBevelBox({0.0940f, 0.0325f, sz * 0.0315f}, {0.0048f, 0.0038f, 0.0165f}, 0.0f,
                           browCol, 0.92f, Mat4::rotateAxis({1, 0, 0}, sz * 0.13f));
        }

        // Layered Skater Hair (sideburns, temple locks, rear-ear volume, nape hair under cap/beanie)
        for (int side = -1; side <= 1; side += 2) {
            float sz = (float)side;
            // Sideburn & temple sweep
            mb.addEllipsoid({0.024f, 0.012f, sz * 0.080f}, {0.022f, 0.031f, 0.013f},
                            6, 4, hairCol, 0.92f, 0.72f);
            // Mid-side layered lock above/behind ear
            mb.addEllipsoid({-0.044f, 0.004f, sz * 0.069f}, {0.036f, 0.035f, 0.021f},
                            6, 4, hairCol, 0.90f, 0.68f);
        }
        // Subtle front hairline tufts peeking beneath beanie/cap brow
        mb.addEllipsoid({0.072f, 0.052f, 0.0f}, {0.026f, 0.015f, 0.064f},
                        8, 4, hairDark, 0.85f, 0.70f);
        // Full nape/back hair volume
        mb.addEllipsoid({-0.072f, -0.010f, 0.0f}, {0.033f, 0.042f, 0.070f},
                        8, 4, hairDark, 0.86f, 0.66f);

        int t = 0;
        outFaceHair = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (d) 6-Panel Snapback Cap Crown + Top Button ----
    {
        LocalMeshBuilder mb;
        const int nR = 6;
        std::vector<LocalMeshBuilder::LoftRing> rings;
        for (int i = 0; i < nR; i++) {
            float t = (float)i / (float)(nR - 1);
            float ang = lerpf(0.04f, PI * 0.495f, t);
            float cp = std::cos(ang), sp = std::sin(ang);
            LocalMeshBuilder::LoftRing rg;
            rg.center = {-0.006f, 0.022f + sp * 0.106f, 0.0f};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            rg.rx = std::max(0.003f, cp * 0.111f);
            rg.rz = std::max(0.003f, cp * 0.098f);
            rg.frontBias = 0.008f * cp * std::sin(t * PI);
            rg.vCoord = lerpf(0.30f, 0.95f, t);
            rg.ao = lerpf(0.78f, 1.0f, t);
            rings.push_back(rg);
        }
        mb.addLoft(rings, 14, true, false);
        mb.addEllipsoid({-0.006f, 0.130f, 0.0f}, {0.011f, 0.006f, 0.011f},
                        6, 4, {0.9f, 0.9f, 0.9f}, 1.0f, 0.85f);
        int t = 0;
        outCapCrown = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (e) Curved Visor Brim + Rear Snapback Strap ----
    {
        LocalMeshBuilder mb;
        const int nx = 4, nz = 8;
        auto brimPt = [&](float fx, float fz, float thickOff) -> Vec3 {
            float w = lerpf(0.095f, 0.072f, fx * fx);
            float z = fz * w;
            float archY = -0.014f * (fz * fz) * (0.4f + 0.6f * fx);
            float tipCurveX = -0.022f * (fz * fz);
            float x = lerpf(0.078f, 0.194f, fx) + tipCurveX;
            float y = 0.029f - 0.008f * fx + archY + thickOff;
            return {x, y, z};
        };

        size_t topBase = mb.verts.size();
        for (int ix = 0; ix <= nx; ix++) {
            float fx = (float)ix / (float)nx;
            for (int iz = 0; iz <= nz; iz++) {
                float fz = lerpf(-1.0f, 1.0f, (float)iz / (float)nz);
                Vec3 p = brimPt(fx, fz, 0.0032f);
                mb.addVert(p, {0.05f, 0.98f, fz * 0.25f}, {fx, lerpf(0.32f, 0.92f, fz * 0.5f + 0.5f)},
                           {1, 1, 1}, lerpf(0.84f, 1.0f, fx));
            }
        }
        int stride = nz + 1;
        for (int ix = 0; ix < nx; ix++) {
            for (int iz = 0; iz < nz; iz++) {
                unsigned a = (unsigned)(topBase + (size_t)(ix * stride + iz));
                unsigned b = a + 1;
                unsigned c = a + (unsigned)stride + 1;
                unsigned d = a + (unsigned)stride;
                mb.addQuad(a, b, c, d);
            }
        }
        mb.recomputeSmoothNormals(topBase, mb.verts.size());

        size_t botBase = mb.verts.size();
        for (int ix = 0; ix <= nx; ix++) {
            float fx = (float)ix / (float)nx;
            for (int iz = 0; iz <= nz; iz++) {
                float fz = lerpf(-1.0f, 1.0f, (float)iz / (float)nz);
                Vec3 p = brimPt(fx, fz, -0.0032f);
                mb.addVert(p, {0.0f, -1.0f, 0.0f}, {fx, lerpf(0.32f, 0.92f, fz * 0.5f + 0.5f)},
                           {0.78f, 0.78f, 0.80f}, 0.72f);
            }
        }
        for (int ix = 0; ix < nx; ix++) {
            for (int iz = 0; iz < nz; iz++) {
                unsigned a = (unsigned)(botBase + (size_t)(ix * stride + iz));
                unsigned b = a + 1;
                unsigned c = a + (unsigned)stride + 1;
                unsigned d = a + (unsigned)stride;
                mb.addQuad(a, d, c, b);
            }
        }
        mb.recomputeSmoothNormals(botBase, mb.verts.size());

        for (int iz = 0; iz < nz; iz++) {
            Vec3 t0 = brimPt(1.0f, lerpf(-1.0f, 1.0f, (float)iz / (float)nz), 0.0032f);
            Vec3 t1 = brimPt(1.0f, lerpf(-1.0f, 1.0f, (float)(iz + 1) / (float)nz), 0.0032f);
            Vec3 b0 = brimPt(1.0f, lerpf(-1.0f, 1.0f, (float)iz / (float)nz), -0.0032f);
            Vec3 b1 = brimPt(1.0f, lerpf(-1.0f, 1.0f, (float)(iz + 1) / (float)nz), -0.0032f);
            mb.addOrientedQuad(b0, b1, t1, t0, {1, 0, 0}, {0, 0.5f}, {1, 0.5f}, {1, 0.7f}, {0, 0.7f}, {1, 1, 1}, 0.90f);
        }
        for (int side = -1; side <= 1; side += 2) {
            float fz = (float)side;
            for (int ix = 0; ix < nx; ix++) {
                float fx0 = (float)ix / (float)nx;
                float fx1 = (float)(ix + 1) / (float)nx;
                Vec3 t0 = brimPt(fx0, fz, 0.0032f), t1 = brimPt(fx1, fz, 0.0032f);
                Vec3 b0 = brimPt(fx0, fz, -0.0032f), b1 = brimPt(fx1, fz, -0.0032f);
                mb.addOrientedQuad(b0, b1, t1, t0, {0, 0, fz}, {0, 0.5f}, {1, 0.5f}, {1, 0.7f}, {0, 0.7f}, {1, 1, 1}, 0.90f);
            }
        }
        mb.addBevelBox({-0.112f, 0.036f, 0.0f}, {0.005f, 0.008f, 0.034f}, 0.0f,
                       {0.25f, 0.25f, 0.28f}, 0.85f);

        int t = 0;
        outCapBrim = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (f) Slouchy Ribbed Skate Beanie + Folded Knit Cuff ----
    {
        LocalMeshBuilder mb;
        struct BeanSec { float y, cx, rx, rz, ao, rip; };
        const BeanSec bs[] = {
            {0.015f, -0.006f, 0.105f, 0.094f, 0.65f, 0.012f},
            {0.025f, -0.008f, 0.115f, 0.103f, 0.92f, 0.028f},
            {0.056f, -0.012f, 0.114f, 0.102f, 0.98f, 0.028f},
            {0.062f, -0.012f, 0.105f, 0.094f, 0.74f, 0.018f},
            {0.095f, -0.020f, 0.103f, 0.093f, 0.96f, 0.024f},
            {0.130f, -0.032f, 0.086f, 0.079f, 1.00f, 0.022f},
            {0.154f, -0.044f, 0.048f, 0.046f, 0.98f, 0.016f},
            {0.164f, -0.050f, 0.010f, 0.010f, 0.92f, 0.000f}
        };
        const int nB = (int)(sizeof(bs) / sizeof(bs[0]));
        std::vector<LocalMeshBuilder::LoftRing> rings;
        for (int i = 0; i < nB; i++) {
            LocalMeshBuilder::LoftRing rg;
            rg.center = {bs[i].cx, bs[i].y, 0.0f};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            rg.rx = bs[i].rx; rg.rz = bs[i].rz;
            rg.vCoord = (float)i / (float)(nB - 1) * 0.96f;
            rg.ao = bs[i].ao;
            rg.rippleAmp = bs[i].rip;
            rg.rippleFreq = 16.0f;
            rings.push_back(rg);
        }
        mb.addLoft(rings, 18, true, true, 1.5f);
        int t = 0;
        outBeanie = mb.upload(&t);
        trisAcc += t;
    }
}

void buildSessionMarker(Mesh& outBase, Mesh& outGlow) {
    // Sleek Skate 3 holographic/orange session marker beacon at s.markerPos
    {
        LocalMeshBuilder mb;
        // Weighted chamfered metallic anchor pad
        mb.addCylinder({0, 0.002f, 0}, {0, 0.032f, 0}, 0.14f, 0.10f, 16, true, true,
                       {0.22f, 0.24f, 0.28f}, 0.78f, 0.94f);
        // Matte-black vertical beacon pole (1.05m tall)
        mb.addCylinder({0, 0.025f, 0}, {0, 1.06f, 0}, 0.017f, 0.013f, 10, false, true,
                       {0.16f, 0.18f, 0.22f}, 0.85f, 0.96f);
        outBase = mb.upload();
    }
    {
        LocalMeshBuilder mb;
        // Glowing circular Skate 3 holographic ground ring (R = 0.44m, floating 2.5cm off concrete)
        const int segs = 28;
        const float R0 = 0.39f, R1 = 0.45f;
        const float y0 = 0.018f, y1 = 0.036f;
        for (int i = 0; i < segs; i++) {
            float a0 = (float)i / (float)segs * TAU;
            float a1 = (float)(i + 1) / (float)segs * TAU;
            Vec3 c0(std::cos(a0), 0.0f, std::sin(a0));
            Vec3 c1(std::cos(a1), 0.0f, std::sin(a1));
            Vec3 i0t = c0 * R0 + Vec3(0, y1, 0), i1t = c1 * R0 + Vec3(0, y1, 0);
            Vec3 o0t = c0 * R1 + Vec3(0, y1, 0), o1t = c1 * R1 + Vec3(0, y1, 0);
            Vec3 o0b = c0 * R1 + Vec3(0, y0, 0), o1b = c1 * R1 + Vec3(0, y0, 0);
            Vec3 i0b = c0 * R0 + Vec3(0, y0, 0), i1b = c1 * R0 + Vec3(0, y0, 0);
            Vec3 mid = (c0 + c1).normalized();
            mb.addOrientedQuad(i0t, o0t, o1t, i1t, {0, 1, 0}, {0, 0}, {1, 0}, {1, 1}, {0, 1});
            mb.addOrientedQuad(o0b, o1b, o1t, o0t, mid,       {0, 0}, {1, 0}, {1, 1}, {0, 1});
            mb.addOrientedQuad(i1b, i0b, i0t, i1t, -mid,      {0, 0}, {1, 0}, {1, 1}, {0, 1});
        }

        // Glowing top beacon finial orb + directional Skate 3 chevron pennant pointing +X (markerYaw)
        mb.addEllipsoid({0.0f, 1.08f, 0.0f}, {0.036f, 0.036f, 0.036f}, 12, 8);
        // Floating glowing directional arrow/pennant showing spawn heading (+X)
        mb.addBevelBox({0.14f, 0.94f, 0.0f}, {0.13f, 0.062f, 0.010f}, 0.004f);
        // Pointed arrow tip at +X
        mb.addOrientedTri({0.27f, 0.878f,  0.008f}, {0.38f, 0.94f, 0.0f}, {0.27f, 1.002f,  0.008f},
                          {0.3f, 0.0f,  1.0f}, {0, 0}, {1, 0.5f}, {0, 1});
        mb.addOrientedTri({0.27f, 1.002f, -0.008f}, {0.38f, 0.94f, 0.0f}, {0.27f, 0.878f, -0.008f},
                          {0.3f, 0.0f, -1.0f}, {0, 1}, {1, 0.5f}, {0, 0});
        mb.addOrientedTri({0.27f, 1.002f,  0.008f}, {0.38f, 0.94f, 0.0f}, {0.27f, 1.002f, -0.008f},
                          {0.3f,  1.0f, 0.0f}, {0, 0}, {1, 0.5f}, {0, 1});
        mb.addOrientedTri({0.27f, 0.878f, -0.008f}, {0.38f, 0.94f, 0.0f}, {0.27f, 0.878f,  0.008f},
                          {0.3f, -1.0f, 0.0f}, {0, 0}, {1, 0.5f}, {0, 1});
        // Glowing accent collar ring around mid-pole
        mb.addCylinder({0, 0.52f, 0}, {0, 0.57f, 0}, 0.024f, 0.024f, 10, true, true);
        outGlow = mb.upload();
    }
}

// ============================================================================
//  Outfit Palette Presets (4 Selectable EA Skate 3 Outfits)
// ============================================================================

struct OutfitColors {
    Vec3 sneakerTint;
    Vec3 soleColor;
    Vec3 capColor;
    Vec3 brimColor;
    Vec3 teeColor;
    Vec3 packColor;
    Vec3 strapColor;
    bool backwardsCap;
};

inline OutfitColors getOutfitPalette(int outfitIdx) {
    // Note: MAT_SNEAKER & MAT_CAP_FABRIC already have rich dark charcoal/navy base albedos,
    // so multipliers ~1.0..2.2 keep suede, white side-stripes & knit caps vibrant (never crushed black!).
    int i = ((outfitIdx % 4) + 4) % 4;
    switch (i) {
    case 0: // Port Carverton Street: charcoal/crimson hoodie, indigo denim, classic black/white skate shoes + crimson-brim cap
        return {{1.05f, 1.05f, 1.08f}, {0.62f, 0.38f, 0.22f},
                {0.92f, 0.96f, 1.05f}, {2.20f, 0.52f, 0.48f},
                {0.94f, 0.93f, 0.90f}, {0.95f, 0.98f, 1.02f},
                {0.14f, 0.14f, 0.16f}, false};
    case 1: // Forest Park Flow: forest/gold hoodie, khaki chinos, olive/gum skate shoes + ribbed charcoal beanie
        return {{0.95f, 1.38f, 0.95f}, {0.68f, 0.46f, 0.24f},
                {1.05f, 1.08f, 1.02f}, {1.05f, 1.08f, 1.02f},
                {0.92f, 0.88f, 0.78f}, {1.15f, 1.25f, 0.95f},
                {0.16f, 0.16f, 0.15f}, false};
    case 2: // Mega Park Pro: navy/orange hoodie, black denim, royal-navy skate shoes + backwards orange-brim cap + backpack
        return {{0.88f, 1.12f, 1.65f}, {0.26f, 0.26f, 0.28f},
                {0.82f, 1.08f, 1.55f}, {2.30f, 1.15f, 0.35f},
                {0.95f, 0.95f, 0.95f}, {0.90f, 1.00f, 1.20f},
                {0.88f, 0.42f, 0.12f}, true};
    default: // Waterfront Tech: heather grey/black hoodie, indigo denim, crimson skate shoes + crimson beanie + olive pack
        return {{2.10f, 0.72f, 0.72f}, {0.64f, 0.42f, 0.24f},
                {1.95f, 0.62f, 0.62f}, {1.95f, 0.62f, 0.62f},
                {0.18f, 0.18f, 0.20f}, {1.08f, 1.22f, 0.92f},
                {0.15f, 0.16f, 0.15f}, false};
    }
}

} // anonymous namespace

// ============================================================================
//  SkaterModel Lifecycle
// ============================================================================

void SkaterModel::init(const MaterialLibrary& mats) {
    (void)mats;
    destroy();

    mBoardTriCount = 0;
    mSkaterTriCount = 0;

    buildDeckMeshes(mDeckGrip, mDeckPly, mDeckBottom, mDeckBolts, mBoardTriCount);
    buildTruckMeshes(mTruckBase, mTruckBushing, mTruckHanger, mBoardTriCount);
    buildWheelMeshes(mWheelTire, mWheelBearingMetal, mWheelBearingShield, mBoardTriCount);

    buildTorsoAndBackpack(mTorsoHoodie, mTorsoTrim, mBackpackBody, mBackpackStraps, mSkaterTriCount);
    buildPelvisAndLegs(mPelvis, mBelt, mBeltBuckle, mThigh, mKneeJoint, mShin, mSkaterTriCount);
    buildSkateSneaker(false, mShoeUpperL, mShoeFoxingL, mShoeSoleL, mShoeLacesL, mSkaterTriCount);
    buildSkateSneaker(true,  mShoeUpperR, mShoeFoxingR, mShoeSoleR, mShoeLacesR, mSkaterTriCount);
    buildArmsAndHands(mShoulderJoint, mUpperArm, mElbowJoint, mForearm, mHandL, mHandR, mSkaterTriCount);
    buildHeadAndHeadwear(mNeck, mHead, mFaceHair, mCapCrown, mCapBrim, mBeanie, mSkaterTriCount);
    buildSessionMarker(mMarkerBase, mMarkerGlow);

    mInitialized = true;
}

void SkaterModel::destroy() {
    mDeckGrip.destroy();
    mDeckPly.destroy();
    mDeckBottom.destroy();
    mDeckBolts.destroy();
    mTruckBase.destroy();
    mTruckBushing.destroy();
    mTruckHanger.destroy();
    mWheelTire.destroy();
    mWheelBearingMetal.destroy();
    mWheelBearingShield.destroy();

    mTorsoHoodie.destroy();
    mTorsoTrim.destroy();
    mBackpackBody.destroy();
    mBackpackStraps.destroy();
    mPelvis.destroy();
    mBelt.destroy();
    mBeltBuckle.destroy();
    mThigh.destroy();
    mKneeJoint.destroy();
    mShin.destroy();
    mShoeUpperL.destroy();
    mShoeUpperR.destroy();
    mShoeFoxingL.destroy();
    mShoeFoxingR.destroy();
    mShoeSoleL.destroy();
    mShoeSoleR.destroy();
    mShoeLacesL.destroy();
    mShoeLacesR.destroy();
    mShoulderJoint.destroy();
    mUpperArm.destroy();
    mElbowJoint.destroy();
    mForearm.destroy();
    mHandL.destroy();
    mHandR.destroy();
    mNeck.destroy();
    mHead.destroy();
    mFaceHair.destroy();
    mCapCrown.destroy();
    mCapBrim.destroy();
    mBeanie.destroy();

    mMarkerBase.destroy();
    mMarkerGlow.destroy();

    mInitialized = false;
    mBoardTriCount = 0;
    mSkaterTriCount = 0;
}

// ============================================================================
//  Pro Skateboard Submission (Dynamic Truck Lean, Spinning Wheels, LOD/SortKey)
// ============================================================================

void SkaterModel::appendBoard(const Mat4& boardMat,
                              const SkaterRenderState& s,
                              const MaterialLibrary& mats,
                              std::vector<DrawItem>& outItems) const {
    // 1. 3-material Concave Popsicle Deck + 8 Hardware Bolts (zero heap alloc!)
    Material gripMat = mats.get(MAT_GRIPTAPE);
    Material plyMat  = mats.get(MAT_DECK_PLY);
    Material artMat  = mats.deckMat(s.deckIdx);
    float wear = clampf(s.deckWear, 0.0f, 1.0f);
    artMat.color = artMat.color * lerpf(1.0f, 0.88f, wear);
    Material chromeMat = mats.get(MAT_METAL_CHROME);
    Material truckMat  = mats.get(MAT_TRUCK_METAL);
    Material wheelMat  = mats.get(MAT_WHEEL_URETHANE);

    static const Vec3 kBushingCols[4] = {
        {0.92f, 0.24f, 0.14f}, // classic red/orange urethane bushings
        {0.95f, 0.72f, 0.12f}, // golden yellow bushings
        {0.14f, 0.68f, 0.78f}, // teal bushings
        {0.82f, 0.16f, 0.34f}  // crimson bushings
    };
    Vec3 bushCol = kBushingCols[((s.deckIdx % 4) + 4) % 4];
    Material bushingMat = solidMat(mats, bushCol, 0.38f, 0.0f);
    Material shieldMat  = solidMat(mats, {0.86f, 0.12f, 0.14f}, 0.28f, 0.35f);

    const uint32_t kGrip    = makeSortKey(gripMat,    MKEY_DECK_GRIP);
    const uint32_t kPly     = makeSortKey(plyMat,     MKEY_DECK_PLY);
    const uint32_t kArt     = makeSortKey(artMat,     MKEY_DECK_ART);
    const uint32_t kChrome  = makeSortKey(chromeMat,  MKEY_CHROME);
    const uint32_t kTruck   = makeSortKey(truckMat,   MKEY_TRUCK);
    const uint32_t kBushing = makeSortKey(bushingMat, MKEY_BUSHING);
    const uint32_t kWheel   = makeSortKey(wheelMat,   MKEY_WHEEL);
    const uint32_t kShield  = makeSortKey(shieldMat,  MKEY_SHIELD);

    // Primary deck silhouette casts both near & far shadow; underside/ply skip far cascade; bolts are micro-parts!
    emitDraw(outItems, mDeckGrip,   boardMat, gripMat,   kGrip,   true,  true,  1);
    emitDraw(outItems, mDeckPly,    boardMat, plyMat,    kPly,    true,  false, 1);
    emitDraw(outItems, mDeckBottom, boardMat, artMat,    kArt,    true,  false, 1);
    emitDraw(outItems, mDeckBolts,  boardMat, chromeMat, kChrome, false, false, 2);

    // 2. Front & Rear Skate Trucks + Articulated Carving Hangers + 4 Conical Wheels
    float steer = clampf(s.truckSteer, -1.0f, 1.0f);
    const Vec3 pivotPt(0.0f, -0.032f, 0.0f);
    const Vec3 pivotAxis = Vec3(0.68f, 0.73f, 0.0f).normalized();

    Mat4 truckBaseMats[2];
    Mat4 hangerMats[2];
    Mat4 wheelMats[4];

    for (int ti = 0; ti < 2; ti++) {
        Mat4 tb = boardMat * Mat4::translation({ti == 0 ? TRUCK_X : -TRUCK_X, 0.0f, 0.0f});
        if (ti == 1) tb = tb * Mat4::yawMatrix(PI);
        truckBaseMats[ti] = tb;

        float tiltAngle = (ti == 0 ? -steer : steer) * 0.24f;
        Mat4 hm = tb
                * Mat4::translation(pivotPt)
                * Mat4::rotateAxis(pivotAxis, tiltAngle)
                * Mat4::translation(-pivotPt);
        hangerMats[ti] = hm;

        float spinAngle = (ti == 0) ? -s.wheelSpin : s.wheelSpin;
        for (int si = 0; si < 2; si++) {
            float side = (si == 0) ? -1.0f : 1.0f;
            float phase = spinAngle + (float)ti * 1.1f + side * 0.65f;
            wheelMats[ti * 2 + si] = hm
                                   * Mat4::translation({0.0f, AXLE_Y, side * WHEEL_Z})
                                   * Mat4::rotateAxis({0.0f, 0.0f, 1.0f}, phase);
        }
    }

    // Grouped material emission (minimizes GL texture/uniform churn even before renderer sort!)
    for (int ti = 0; ti < 2; ti++) {
        emitDraw(outItems, mTruckBase,   truckBaseMats[ti], truckMat, kTruck, true, false, 1);
        emitDraw(outItems, mTruckHanger, hangerMats[ti],    truckMat, kTruck, true, true,  1);
    }
    for (int ti = 0; ti < 2; ti++) {
        emitDraw(outItems, mTruckBushing, truckBaseMats[ti], bushingMat, kBushing, false, false, 2);
    }
    for (int wi = 0; wi < 4; wi++) {
        emitDraw(outItems, mWheelTire, wheelMats[wi], wheelMat, kWheel, true, true, 1);
    }
    for (int wi = 0; wi < 4; wi++) {
        emitDraw(outItems, mWheelBearingMetal, wheelMats[wi], chromeMat, kChrome, false, false, 2);
    }
    for (int wi = 0; wi < 4; wi++) {
        emitDraw(outItems, mWheelBearingShield, wheelMats[wi], shieldMat, kShield, false, false, 2);
    }
}

// ============================================================================
//  Session Marker Beacon Submission
// ============================================================================

void SkaterModel::appendMarker(const SkaterRenderState& s,
                               const MaterialLibrary& mats,
                               std::vector<DrawItem>& outItems) const {
    if (!s.hasMarker) return;
    Mat4 m = Mat4::translation(s.markerPos) * Mat4::yawMatrix(s.markerYaw);
    Material baseMat = tintedMat(mats, MAT_METAL_STEEL, {0.35f, 0.37f, 0.42f});
    Material glowMat = solidMat(mats, {1.0f, 0.46f, 0.06f}, 0.25f, 0.0f, 1.65f);
    emitDraw(outItems, mMarkerBase, m, baseMat, makeSortKey(baseMat, MKEY_MARKER_BASE), true,  false, 1);
    emitDraw(outItems, mMarkerGlow, m, glowMat, makeSortKey(glowMat, MKEY_MARKER_GLOW), false, false, 1);
}

// ============================================================================
//  15-Joint Articulated Ragdoll Renderer (Hall of Meat)
// ============================================================================

void SkaterModel::appendRagdollSkater(const SkaterRenderState& s,
                                      const MaterialLibrary& mats,
                                      std::vector<DrawItem>& outItems) const {
    const Vec3* J = s.ragdoll.joints;
    const Vec3 pelvis   = isVecFinite(J[RJ_PELVIS])     ? J[RJ_PELVIS]     : s.pos + Vec3(0, 0.5f, 0);
    const Vec3 chest    = isVecFinite(J[RJ_CHEST])      ? J[RJ_CHEST]      : pelvis + Vec3(0, SPINE_LEN, 0);
    const Vec3 headPos  = isVecFinite(J[RJ_HEAD])       ? J[RJ_HEAD]       : chest + Vec3(0, 0.22f, 0);
    const Vec3 shoL     = isVecFinite(J[RJ_SHOULDER_L]) ? J[RJ_SHOULDER_L] : chest - Vec3(0, 0.05f, 0.19f);
    const Vec3 shoR     = isVecFinite(J[RJ_SHOULDER_R]) ? J[RJ_SHOULDER_R] : chest + Vec3(0, -0.05f, 0.19f);
    const Vec3 elbL     = isVecFinite(J[RJ_ELBOW_L])    ? J[RJ_ELBOW_L]    : shoL - Vec3(0, UARM_LEN, 0.05f);
    const Vec3 elbR     = isVecFinite(J[RJ_ELBOW_R])    ? J[RJ_ELBOW_R]    : shoR - Vec3(0, UARM_LEN, -0.05f);
    const Vec3 handL    = isVecFinite(J[RJ_HAND_L])     ? J[RJ_HAND_L]     : elbL - Vec3(0, FARM_LEN, 0);
    const Vec3 handR    = isVecFinite(J[RJ_HAND_R])     ? J[RJ_HAND_R]     : elbR - Vec3(0, FARM_LEN, 0);
    const Vec3 kneeL    = isVecFinite(J[RJ_KNEE_L])     ? J[RJ_KNEE_L]     : pelvis - Vec3(0, THIGH_LEN, 0.11f);
    const Vec3 kneeR    = isVecFinite(J[RJ_KNEE_R])     ? J[RJ_KNEE_R]     : pelvis + Vec3(0, -THIGH_LEN, 0.11f);
    const Vec3 footL    = isVecFinite(J[RJ_FOOT_L])     ? J[RJ_FOOT_L]     : kneeL - Vec3(0, SHIN_LEN, 0);
    const Vec3 footR    = isVecFinite(J[RJ_FOOT_R])     ? J[RJ_FOOT_R]     : kneeR - Vec3(0, SHIN_LEN, 0);

    // Explicitly consume intermediate 15-joint spine & neck nodes (w/ clean synthesis if unpopulated)
    Vec3 spine = J[RJ_SPINE];
    if (!isVecFinite(spine) || (spine.dist2(pelvis) < 1e-4f && spine.dist2(chest) < 1e-4f)) {
        spine = pelvis.lerp(chest, 0.50f);
    }
    Vec3 neck = J[RJ_NECK];
    if (!isVecFinite(neck) || (neck.dist2(chest) < 1e-4f && neck.dist2(headPos) < 1e-4f)) {
        neck = chest.lerp(headPos, 0.52f);
    }

    // ---- 1. Orthonormal Pelvis -> Spine -> Chest Torso Frame ----
    Vec3 rawTorsoUp = safeNorm(s.ragdoll.torsoUp, safeNorm(s.ragdoll.pelvisUp, Vec3(0, 1, 0)));
    Vec3 chordUp    = safeNorm(chest - pelvis, rawTorsoUp);
    Vec3 lowerUp    = safeNorm(spine - pelvis, chordUp);
    Vec3 shoSpan    = shoR - shoL;

    // Prioritize physics-supplied s.ragdoll.torsoFwd, cross-checked against shoulder span so torso never twists!
    Vec3 torsoFwdHint = (s.ragdoll.torsoFwd.len2() > 1e-4f && isVecFinite(s.ragdoll.torsoFwd))
                      ? s.ragdoll.torsoFwd.normalized()
                      : ((shoSpan.len2() > 1e-4f) ? safeNorm(chordUp.cross(shoSpan), Vec3(1, 0, 0))
                                                  : safeNorm(s.ragdoll.pelvisFwd, Vec3(1, 0, 0)));
    if (shoSpan.len2() > 1e-4f) {
        Vec3 shoDerivedFwd = safeNorm(chordUp.cross(shoSpan), torsoFwdHint);
        if (torsoFwdHint.dot(shoDerivedFwd) < -0.25f) {
            torsoFwdHint = shoDerivedFwd;
        }
    }
    Vec3 torsoFwd = torsoFwdHint - chordUp * torsoFwdHint.dot(chordUp);
    if (torsoFwd.len2() < 1e-5f) {
        Vec3 fb = (std::fabs(chordUp.x) < 0.85f) ? Vec3(1, 0, 0) : Vec3(0, 0, 1);
        torsoFwd = fb - chordUp * fb.dot(chordUp);
    }
    torsoFwd = safeNorm(torsoFwd, Vec3(1, 0, 0));
    Vec3 torsoRgt = safeNorm(torsoFwd.cross(chordUp), Vec3(0, 0, 1));
    torsoFwd = safeNorm(chordUp.cross(torsoRgt), torsoFwd);

    // Subtle spinal arch/curl displacement guided by RJ_SPINE (clamped so hoodie never detaches!)
    Vec3 spineArch = spine - (pelvis + chest) * 0.5f;
    float archLen = spineArch.len();
    if (archLen > 0.045f) spineArch = spineArch * (0.045f / archLen);

    // Pelvis orthonormal frame along pelvis -> spine using s.ragdoll.pelvisFwd & pelvisUp
    Vec3 pelvisUp = safeNorm(lowerUp.lerp(safeNorm(s.ragdoll.pelvisUp, lowerUp), 0.30f), chordUp);
    Vec3 pelvisFwdHint = (s.ragdoll.pelvisFwd.len2() > 1e-4f && isVecFinite(s.ragdoll.pelvisFwd))
                       ? s.ragdoll.pelvisFwd.normalized() : torsoFwd;
    Mat4 pelvisMat = frameFromFwdUp(pelvisFwdHint, pelvisUp, pelvis);
    Vec3 pelvisFwd = pelvisMat.transformDir({1, 0, 0}).normalized();

    // Hoodie torso bridges pelvis -> spine -> chest seamlessly (clamped scale prevents pancakes!)
    Vec3 torsoBase = pelvis + spineArch * 0.28f;
    Vec3 torsoTop  = chest  + spineArch * 0.14f;
    Mat4 torsoMat  = buildLimbMatClamped(torsoBase, torsoTop, torsoFwd, SPINE_LEN, 0.82f, 1.18f);

    // ---- 2. Neck & Head Frame along chest -> neck -> head using s.ragdoll.headFwd ----
    Vec3 headUp = safeNorm(headPos - neck, safeNorm(headPos - chest, chordUp));
    Vec3 headFwdHint = (s.ragdoll.headFwd.len2() > 1e-4f && isVecFinite(s.ragdoll.headFwd))
                     ? s.ragdoll.headFwd.normalized() : torsoFwd;
    // Prevent head twist inversion when head pitches steeply
    if (std::fabs(headFwdHint.dot(headUp)) > 0.96f) headFwdHint = torsoFwd;
    Mat4 headMat = frameFromFwdUp(headFwdHint, headUp, headPos);
    Vec3 headFwd = headMat.transformDir({1, 0, 0}).normalized();

    Vec3 neckStart = torsoMat.transformPoint({0.0f, 0.455f, 0.0f});
    Vec3 neckEnd   = headPos - headUp * 0.042f;
    // Gently pull neck root toward RJ_NECK midpoint while keeping collar & jaw watertight
    Vec3 neckMidBias = (neck - (neckStart + neckEnd) * 0.5f);
    if (neckMidBias.len() > 0.03f) neckMidBias = neckMidBias.normalized() * 0.03f;
    Mat4 neckMat = buildLimbMatClamped(neckStart + neckMidBias * 0.35f, neckEnd, headFwd, NECK_LEN, 0.65f, 1.32f);

    // ---- 3. Clamped Anatomical Hip & Shoulder Sockets (Zero Detached Gaps!) ----
    Vec3 hipL = pelvisMat.transformPoint({0.0f, -0.024f, -0.100f});
    Vec3 hipR = pelvisMat.transformPoint({0.0f, -0.024f,  0.100f});

    Vec3 torsoShoL = torsoMat.transformPoint({0.0f, 0.415f, -0.192f});
    Vec3 torsoShoR = torsoMat.transformPoint({0.0f, 0.415f,  0.192f});
    Vec3 sL = clampPointOffset(torsoShoL, shoL, 0.032f);
    Vec3 sR = clampPointOffset(torsoShoR, shoR, 0.032f);

    // Anatomical bend-plane forward hints (knees bend +fwd, elbows bend -fwd -> zero limb twists!)
    Vec3 legFwdL = computeLimbPlaneFwd(hipL, kneeL, footL, pelvisFwd, +1.0f);
    Vec3 legFwdR = computeLimbPlaneFwd(hipR, kneeR, footR, pelvisFwd, +1.0f);
    Vec3 armFwdL = computeLimbPlaneFwd(sL, elbL, handL, torsoFwd, -1.0f);
    Vec3 armFwdR = computeLimbPlaneFwd(sR, elbR, handR, torsoFwd, -1.0f);

    // Limb matrices (tightly clamped scale prevents flat pancakes or stretched limbs!)
    Mat4 thighMatL = buildLimbMatClamped(hipL, kneeL, legFwdL, THIGH_LEN, 0.72f, 1.30f);
    Mat4 kneeMatL  = buildJointCapMat(kneeL, kneeL - hipL, footL - kneeL, legFwdL);
    Mat4 shinMatL  = buildLimbMatClamped(kneeL, footL, legFwdL, SHIN_LEN, 0.72f, 1.30f);

    Mat4 thighMatR = buildLimbMatClamped(hipR, kneeR, legFwdR, THIGH_LEN, 0.72f, 1.30f);
    Mat4 kneeMatR  = buildJointCapMat(kneeR, kneeR - hipR, footR - kneeR, legFwdR);
    Mat4 shinMatR  = buildLimbMatClamped(kneeR, footR, legFwdR, SHIN_LEN, 0.72f, 1.30f);

    auto buildRagdollShoeMat = [&](const Vec3& knee, const Vec3& foot, const Vec3& legFwd) -> Mat4 {
        Vec3 shinUp = safeNorm(knee - foot, pelvisUp);
        Mat4 footFrame = frameFromFwdUp(legFwd, shinUp, foot);
        // Natural slight relaxed ankle plantarflexion (~10 deg) + exact ankle offset
        return footFrame
             * Mat4::rotateZ(-0.16f)
             * Mat4::translation({-ANKLE_X_OFF, -ANKLE_HEIGHT, 0.0f});
    };
    Mat4 shoeMatL = buildRagdollShoeMat(kneeL, footL, legFwdL);
    Mat4 shoeMatR = buildRagdollShoeMat(kneeR, footR, legFwdR);

    Mat4 shoCapL   = buildJointCapMat(sL, chordUp, elbL - sL, torsoFwd);
    Mat4 uArmMatL  = buildLimbMatClamped(sL, elbL, armFwdL, UARM_LEN, 0.72f, 1.30f);
    Mat4 elbCapL   = buildJointCapMat(elbL, elbL - sL, handL - elbL, armFwdL);
    Mat4 fArmMatL  = buildLimbMatClamped(elbL, handL, armFwdL, FARM_LEN, 0.72f, 1.30f);

    Mat4 shoCapR   = buildJointCapMat(sR, chordUp, elbR - sR, torsoFwd);
    Mat4 uArmMatR  = buildLimbMatClamped(sR, elbR, armFwdR, UARM_LEN, 0.72f, 1.30f);
    Mat4 elbCapR   = buildJointCapMat(elbR, elbR - sR, handR - elbR, armFwdR);
    Mat4 fArmMatR  = buildLimbMatClamped(elbR, handR, armFwdR, FARM_LEN, 0.72f, 1.30f);

    Vec3 handDirL = safeNorm(handL - elbL, -chordUp);
    Vec3 handDirR = safeNorm(handR - elbR, -chordUp);
    Vec3 dorsalL  = safeNorm((-torsoRgt).lerp(-armFwdL, 0.25f), -torsoRgt);
    Vec3 dorsalR  = safeNorm(( torsoRgt).lerp(-armFwdR, 0.25f),  torsoRgt);
    Mat4 handMatL = frameFromFwdUp(dorsalL, handDirL, handL);
    Mat4 handMatR = frameFromFwdUp(dorsalR, handDirR, handR);

    // ---- 4. Outfit Materials & Deterministic Material-Batched Emission ----
    OutfitColors pal = getOutfitPalette(s.outfitIdx);
    Material hoodieMat = mats.hoodieMat(s.outfitIdx);
    Material pantsMat  = mats.pantsMat(s.outfitIdx);
    Material skinMat   = mats.get(MAT_SKIN);
    Material trimMat   = solidMat(mats, pal.teeColor, 0.85f);
    Material beltMat   = solidMat(mats, {0.14f, 0.11f, 0.09f}, 0.62f);
    Material buckleMat = mats.get(MAT_METAL_CHROME);
    Material shoeUpMat = tintedMat(mats, MAT_SNEAKER, pal.sneakerTint);
    Material foxMat    = solidMat(mats, {0.96f, 0.95f, 0.92f}, 0.55f);
    Material soleMat   = solidMat(mats, pal.soleColor, 0.82f);
    Material laceMat   = solidMat(mats, {0.98f, 0.98f, 0.96f}, 0.85f);
    Material hairMat   = solidMat(mats, {1.0f, 1.0f, 1.0f}, 0.66f); // exact multi-tone vertex RGB on eyes/brows/hair!
    Material capMat    = tintedMat(mats, MAT_CAP_FABRIC, pal.capColor);
    Material brimMat   = tintedMat(mats, MAT_CAP_FABRIC, pal.brimColor);
    bool wearBeanie    = s.wearBeanie || ((s.outfitIdx & 1) == 1);
    bool showBackpack  = s.hasBackpack && (((s.outfitIdx % 4) + 4) % 4 >= 2);

    const uint32_t kHoodie  = makeSortKey(hoodieMat, MKEY_HOODIE);
    const uint32_t kPants   = makeSortKey(pantsMat,  MKEY_PANTS);
    const uint32_t kSkin    = makeSortKey(skinMat,   MKEY_SKIN);
    const uint32_t kTrim    = makeSortKey(trimMat,   MKEY_TRIM);
    const uint32_t kBelt    = makeSortKey(beltMat,   MKEY_BELT);
    const uint32_t kChrome  = makeSortKey(buckleMat, MKEY_CHROME);
    const uint32_t kShoeUp  = makeSortKey(shoeUpMat, MKEY_SHOE_UPPER);
    const uint32_t kFox     = makeSortKey(foxMat,    MKEY_SHOE_FOXING);
    const uint32_t kSole    = makeSortKey(soleMat,   MKEY_SHOE_SOLE);
    const uint32_t kLace    = makeSortKey(laceMat,   MKEY_SHOE_LACES);
    const uint32_t kHair    = makeSortKey(hairMat,   MKEY_FACE_HAIR);
    const uint32_t kCap     = makeSortKey(capMat,    MKEY_CAP_CROWN);
    const uint32_t kBrim    = makeSortKey(brimMat,   MKEY_CAP_BRIM);

    // Group 1: Hoodie torso + seamless shoulders + sleeves + elbows
    emitDraw(outItems, mTorsoHoodie,   torsoMat, hoodieMat, kHoodie, true, true,  0);
    emitDraw(outItems, mShoulderJoint, shoCapL,  hoodieMat, kHoodie, true, false, 1);
    emitDraw(outItems, mUpperArm,      uArmMatL, hoodieMat, kHoodie, true, true,  0);
    emitDraw(outItems, mElbowJoint,    elbCapL,  hoodieMat, kHoodie, true, false, 1);
    emitDraw(outItems, mForearm,       fArmMatL, hoodieMat, kHoodie, true, true,  0);
    emitDraw(outItems, mShoulderJoint, shoCapR,  hoodieMat, kHoodie, true, false, 1);
    emitDraw(outItems, mUpperArm,      uArmMatR, hoodieMat, kHoodie, true, true,  0);
    emitDraw(outItems, mElbowJoint,    elbCapR,  hoodieMat, kHoodie, true, false, 1);
    emitDraw(outItems, mForearm,       fArmMatR, hoodieMat, kHoodie, true, true,  0);

    // Group 2: Baggy skate jeans (pelvis + thighs + bisector knees + shins)
    emitDraw(outItems, mPelvis,    pelvisMat, pantsMat, kPants, true, true,  0);
    emitDraw(outItems, mThigh,     thighMatL, pantsMat, kPants, true, true,  0);
    emitDraw(outItems, mKneeJoint, kneeMatL,  pantsMat, kPants, true, false, 1);
    emitDraw(outItems, mShin,      shinMatL,  pantsMat, kPants, true, true,  0);
    emitDraw(outItems, mThigh,     thighMatR, pantsMat, kPants, true, true,  0);
    emitDraw(outItems, mKneeJoint, kneeMatR,  pantsMat, kPants, true, false, 1);
    emitDraw(outItems, mShin,      shinMatR,  pantsMat, kPants, true, true,  0);

    // Group 3: Skin (head + neck + hands)
    emitDraw(outItems, mHead,  headMat,  skinMat, kSkin, true, true,  0);
    emitDraw(outItems, mNeck,  neckMat,  skinMat, kSkin, true, false, 1);
    emitDraw(outItems, mHandL, handMatL, skinMat, kSkin, true, true,  1);
    emitDraw(outItems, mHandR, handMatR, skinMat, kSkin, true, true,  1);

    // Group 4: Sneakers
    emitDraw(outItems, mShoeUpperL,  shoeMatL, shoeUpMat, kShoeUp, true,  true,  0);
    emitDraw(outItems, mShoeUpperR,  shoeMatR, shoeUpMat, kShoeUp, true,  true,  0);
    emitDraw(outItems, mShoeFoxingL, shoeMatL, foxMat,    kFox,    false, false, 1);
    emitDraw(outItems, mShoeFoxingR, shoeMatR, foxMat,    kFox,    false, false, 1);
    emitDraw(outItems, mShoeSoleL,   shoeMatL, soleMat,   kSole,   false, false, 1);
    emitDraw(outItems, mShoeSoleR,   shoeMatR, soleMat,   kSole,   false, false, 1);
    emitDraw(outItems, mShoeLacesL,  shoeMatL, laceMat,   kLace,   false, false, 2);
    emitDraw(outItems, mShoeLacesR,  shoeMatR, laceMat,   kLace,   false, false, 2);

    // Group 5: Headwear, face hair, trim, belt & optional backpack
    emitDraw(outItems, mFaceHair,   headMat,   hairMat,   kHair,   false, false, 2);
    emitDraw(outItems, mTorsoTrim,  torsoMat,  trimMat,   kTrim,   true,  false, 2);
    emitDraw(outItems, mBelt,       pelvisMat, beltMat,   kBelt,   false, false, 2);
    emitDraw(outItems, mBeltBuckle, pelvisMat, buckleMat, kChrome, false, false, 2);
    if (wearBeanie) {
        emitDraw(outItems, mBeanie, headMat, capMat, kCap, true, true, 0);
    } else {
        Mat4 capM = pal.backwardsCap ? (headMat * Mat4::yawMatrix(PI)) : headMat;
        emitDraw(outItems, mCapCrown, capM, capMat,  kCap,  true, true,  0);
        emitDraw(outItems, mCapBrim,  capM, brimMat, kBrim, true, false, 1);
    }
    if (showBackpack) {
        Material packMat  = tintedMat(mats, MAT_CAP_FABRIC, pal.packColor);
        Material strapMat = solidMat(mats, pal.strapColor, 0.78f);
        emitDraw(outItems, mBackpackBody,   torsoMat, packMat,  makeSortKey(packMat,  MKEY_PACK_BODY),  true, true,  0);
        emitDraw(outItems, mBackpackStraps, torsoMat, strapMat, makeSortKey(strapMat, MKEY_PACK_STRAP), true, false, 2);
    }
}

// ============================================================================
//  Fluid EA Skate 3 Kinematics: Multi-Phase Push, Deep Carve, Speed Tuck,
//  Elastic Landing, Balance Windmilling, Flip Ankle Roll, Foot Shuffle & Stand-Up
// ============================================================================

void SkaterModel::appendAnimatedSkater(const SkaterRenderState& s,
                                       const MaterialLibrary& mats,
                                       std::vector<DrawItem>& outItems) const {
    // ---- 1. Resolve Board Matrix & Effective Stance ----
    bool boardValid = isMatrixValid(s.boardMatrix);
    Mat4 bm = boardValid
            ? s.boardMatrix
            : (Mat4::translation(s.pos + Vec3(0.0f, 0.0755f, 0.0f)) * Mat4::yawMatrix(s.yaw));

    Vec3 boardPos = bm.transformPoint({0.0f, 0.0f, 0.0f});
    Vec3 bFwd     = safeNorm(bm.transformDir({1.0f, 0.0f, 0.0f}), fwdFromYaw(s.yaw));
    Vec3 bUp      = safeNorm(bm.transformDir({0.0f, 1.0f, 0.0f}), Vec3(0, 1, 0));
    Vec3 bRight   = safeNorm(bm.transformDir({0.0f, 0.0f, 1.0f}), rightFromYaw(s.yaw));
    bool upsideDown = (bUp.y < -0.25f);

    // Effective stance: Regular = left foot forward (chest faces +Z); Goofy = right foot forward (chest faces -Z)
    bool goofy = (s.baseStance == STANCE_GOOFY) ^ s.isSwitch;
    float chestSign = goofy ? -1.0f : 1.0f;

    // Skater world reference frame (independent of deck flip spin!)
    Vec3 skUp(0.0f, 1.0f, 0.0f);
    if (s.state == S_GROUND || s.state == S_MANUAL || s.state == S_LIP) {
        Vec3 sn = safeNorm(s.supportNormal, Vec3(0, 1, 0));
        skUp = Vec3(0.0f, 1.0f, 0.0f).lerp(sn, 0.65f).normalized();
    } else if (s.state == S_GRIND) {
        Vec3 sn = safeNorm(s.supportNormal, Vec3(0, 1, 0));
        skUp = Vec3(0.0f, 1.0f, 0.0f).lerp(sn, 0.35f).normalized();
    }

    Vec3 travelFwd = fwdFromYaw(s.bodyYaw);
    Vec3 skFwd = (travelFwd - skUp * travelFwd.dot(skUp));
    if (skFwd.len2() < 1e-5f) skFwd = fwdFromYaw(s.yaw);
    skFwd = safeNorm(skFwd, Vec3(1, 0, 0));
    Vec3 skRight = safeNorm(skFwd.cross(skUp), Vec3(0, 0, 1));
    skUp = safeNorm(skRight.cross(skFwd), Vec3(0, 1, 0));

    // Outfit materials & deterministic sort keys
    OutfitColors pal = getOutfitPalette(s.outfitIdx);
    Material hoodieMat = mats.hoodieMat(s.outfitIdx);
    Material pantsMat  = mats.pantsMat(s.outfitIdx);
    Material skinMat   = mats.get(MAT_SKIN);
    Material trimMat   = solidMat(mats, pal.teeColor, 0.85f);
    Material beltMat   = solidMat(mats, {0.14f, 0.11f, 0.09f}, 0.62f);
    Material buckleMat = mats.get(MAT_METAL_CHROME);
    Material shoeUpMat = tintedMat(mats, MAT_SNEAKER, pal.sneakerTint);
    Material foxMat    = solidMat(mats, {0.96f, 0.95f, 0.92f}, 0.55f);
    Material soleMat   = solidMat(mats, pal.soleColor, 0.82f);
    Material laceMat   = solidMat(mats, {0.98f, 0.98f, 0.96f}, 0.85f);
    Material hairMat   = solidMat(mats, {1.0f, 1.0f, 1.0f}, 0.66f); // exact multi-tone vertex RGB!
    Material capMat    = tintedMat(mats, MAT_CAP_FABRIC, pal.capColor);
    Material brimMat   = tintedMat(mats, MAT_CAP_FABRIC, pal.brimColor);
    bool wearBeanie    = s.wearBeanie || ((s.outfitIdx & 1) == 1);
    bool showBackpack  = s.hasBackpack && (((s.outfitIdx % 4) + 4) % 4 >= 2);

    const uint32_t kHoodie  = makeSortKey(hoodieMat, MKEY_HOODIE);
    const uint32_t kPants   = makeSortKey(pantsMat,  MKEY_PANTS);
    const uint32_t kSkin    = makeSortKey(skinMat,   MKEY_SKIN);
    const uint32_t kTrim    = makeSortKey(trimMat,   MKEY_TRIM);
    const uint32_t kBelt    = makeSortKey(beltMat,   MKEY_BELT);
    const uint32_t kChrome  = makeSortKey(buckleMat, MKEY_CHROME);
    const uint32_t kShoeUp  = makeSortKey(shoeUpMat, MKEY_SHOE_UPPER);
    const uint32_t kFox     = makeSortKey(foxMat,    MKEY_SHOE_FOXING);
    const uint32_t kSole    = makeSortKey(soleMat,   MKEY_SHOE_SOLE);
    const uint32_t kLace    = makeSortKey(laceMat,   MKEY_SHOE_LACES);
    const uint32_t kHair    = makeSortKey(hairMat,   MKEY_FACE_HAIR);
    const uint32_t kCap     = makeSortKey(capMat,    MKEY_CAP_CROWN);
    const uint32_t kBrim    = makeSortKey(brimMat,   MKEY_CAP_BRIM);

    // Helper: emit full assembled skater body grouped cleanly by material (zero heap alloc!)
    auto drawSkaterBody = [&](const Vec3& pelvisPos, const Vec3& chestPos,
                              const Vec3& torsoFwd, const Vec3& torsoUp, const Vec3& torsoRgt,
                              const Vec3& headPos, const Vec3& headFwd, const Vec3& headUp,
                              const Vec3& hipL, const Vec3& kneeL, const Vec3& ankL, const Mat4& shoeMatL,
                              const Vec3& hipR, const Vec3& kneeR, const Vec3& ankR, const Mat4& shoeMatR,
                              const Vec3& shoL, const Vec3& elbL, const Vec3& wristL, const Mat4& handMatL,
                              const Vec3& shoR, const Vec3& elbR, const Vec3& wristR, const Mat4& handMatR) {
        Mat4 pelvisMat = Mat4::fromBasis(torsoFwd, torsoUp, torsoRgt, pelvisPos);
        Mat4 torsoMat  = buildLimbMatClamped(pelvisPos, chestPos, torsoFwd, SPINE_LEN, 0.85f, 1.15f);
        Mat4 neckMat   = buildLimbMatClamped(chestPos - torsoUp * 0.02f, headPos - headUp * 0.045f, headFwd, NECK_LEN, 0.72f, 1.25f);
        Mat4 headMat   = frameFromFwdUp(headFwd, headUp, headPos);

        // Anatomical bend-plane orientation for legs & arms -> seamless knee/elbow/shoulder joints!
        Vec3 legFwdL = computeLimbPlaneFwd(hipL, kneeL, ankL, torsoFwd, +1.0f);
        Vec3 legFwdR = computeLimbPlaneFwd(hipR, kneeR, ankR, torsoFwd, +1.0f);
        Vec3 armFwdL = computeLimbPlaneFwd(shoL, elbL, wristL, torsoFwd, -1.0f);
        Vec3 armFwdR = computeLimbPlaneFwd(shoR, elbR, wristR, torsoFwd, -1.0f);

        Mat4 thighMatL = buildLimbMatClamped(hipL, kneeL, legFwdL, THIGH_LEN, 0.72f, 1.28f);
        Mat4 kneeCapL  = buildJointCapMat(kneeL, kneeL - hipL, ankL - kneeL, legFwdL);
        Mat4 shinMatL  = buildLimbMatClamped(kneeL, ankL, legFwdL, SHIN_LEN, 0.72f, 1.28f);

        Mat4 thighMatR = buildLimbMatClamped(hipR, kneeR, legFwdR, THIGH_LEN, 0.72f, 1.28f);
        Mat4 kneeCapR  = buildJointCapMat(kneeR, kneeR - hipR, ankR - kneeR, legFwdR);
        Mat4 shinMatR  = buildLimbMatClamped(kneeR, ankR, legFwdR, SHIN_LEN, 0.72f, 1.28f);

        Mat4 shoCapL   = buildJointCapMat(shoL, torsoUp, elbL - shoL, torsoFwd);
        Mat4 uArmMatL  = buildLimbMatClamped(shoL, elbL, armFwdL, UARM_LEN, 0.74f, 1.28f);
        Mat4 elbCapL   = buildJointCapMat(elbL, elbL - shoL, wristL - elbL, armFwdL);
        Mat4 fArmMatL  = buildLimbMatClamped(elbL, wristL, armFwdL, FARM_LEN, 0.74f, 1.28f);

        Mat4 shoCapR   = buildJointCapMat(shoR, torsoUp, elbR - shoR, torsoFwd);
        Mat4 uArmMatR  = buildLimbMatClamped(shoR, elbR, armFwdR, UARM_LEN, 0.74f, 1.28f);
        Mat4 elbCapR   = buildJointCapMat(elbR, elbR - shoR, wristR - elbR, armFwdR);
        Mat4 fArmMatR  = buildLimbMatClamped(elbR, wristR, armFwdR, FARM_LEN, 0.74f, 1.28f);

        // Group 1: Hoodie
        emitDraw(outItems, mTorsoHoodie,   torsoMat, hoodieMat, kHoodie, true, true,  0);
        emitDraw(outItems, mShoulderJoint, shoCapL,  hoodieMat, kHoodie, true, false, 1);
        emitDraw(outItems, mUpperArm,      uArmMatL, hoodieMat, kHoodie, true, true,  0);
        emitDraw(outItems, mElbowJoint,    elbCapL,  hoodieMat, kHoodie, true, false, 1);
        emitDraw(outItems, mForearm,       fArmMatL, hoodieMat, kHoodie, true, true,  0);
        emitDraw(outItems, mShoulderJoint, shoCapR,  hoodieMat, kHoodie, true, false, 1);
        emitDraw(outItems, mUpperArm,      uArmMatR, hoodieMat, kHoodie, true, true,  0);
        emitDraw(outItems, mElbowJoint,    elbCapR,  hoodieMat, kHoodie, true, false, 1);
        emitDraw(outItems, mForearm,       fArmMatR, hoodieMat, kHoodie, true, true,  0);

        // Group 2: Jeans
        emitDraw(outItems, mPelvis,    pelvisMat, pantsMat, kPants, true, true,  0);
        emitDraw(outItems, mThigh,     thighMatL, pantsMat, kPants, true, true,  0);
        emitDraw(outItems, mKneeJoint, kneeCapL,  pantsMat, kPants, true, false, 1);
        emitDraw(outItems, mShin,      shinMatL,  pantsMat, kPants, true, true,  0);
        emitDraw(outItems, mThigh,     thighMatR, pantsMat, kPants, true, true,  0);
        emitDraw(outItems, mKneeJoint, kneeCapR,  pantsMat, kPants, true, false, 1);
        emitDraw(outItems, mShin,      shinMatR,  pantsMat, kPants, true, true,  0);

        // Group 3: Skin
        emitDraw(outItems, mHead,  headMat,  skinMat, kSkin, true, true,  0);
        emitDraw(outItems, mNeck,  neckMat,  skinMat, kSkin, true, false, 1);
        emitDraw(outItems, mHandL, handMatL, skinMat, kSkin, true, true,  1);
        emitDraw(outItems, mHandR, handMatR, skinMat, kSkin, true, true,  1);

        // Group 4: Sneakers
        emitDraw(outItems, mShoeUpperL,  shoeMatL, shoeUpMat, kShoeUp, true,  true,  0);
        emitDraw(outItems, mShoeUpperR,  shoeMatR, shoeUpMat, kShoeUp, true,  true,  0);
        emitDraw(outItems, mShoeFoxingL, shoeMatL, foxMat,    kFox,    false, false, 1);
        emitDraw(outItems, mShoeFoxingR, shoeMatR, foxMat,    kFox,    false, false, 1);
        emitDraw(outItems, mShoeSoleL,   shoeMatL, soleMat,   kSole,   false, false, 1);
        emitDraw(outItems, mShoeSoleR,   shoeMatR, soleMat,   kSole,   false, false, 1);
        emitDraw(outItems, mShoeLacesL,  shoeMatL, laceMat,   kLace,   false, false, 2);
        emitDraw(outItems, mShoeLacesR,  shoeMatR, laceMat,   kLace,   false, false, 2);

        // Group 5: Micro-details, Headwear & Backpack
        emitDraw(outItems, mFaceHair,   headMat,   hairMat,   kHair,   false, false, 2);
        emitDraw(outItems, mTorsoTrim,  torsoMat,  trimMat,   kTrim,   true,  false, 2);
        emitDraw(outItems, mBelt,       pelvisMat, beltMat,   kBelt,   false, false, 2);
        emitDraw(outItems, mBeltBuckle, pelvisMat, buckleMat, kChrome, false, false, 2);
        if (wearBeanie) {
            emitDraw(outItems, mBeanie, headMat, capMat, kCap, true, true, 0);
        } else {
            Mat4 capM = pal.backwardsCap ? (headMat * Mat4::yawMatrix(PI)) : headMat;
            emitDraw(outItems, mCapCrown, capM, capMat,  kCap,  true, true,  0);
            emitDraw(outItems, mCapBrim,  capM, brimMat, kBrim, true, false, 1);
        }
        if (showBackpack) {
            Material packMat  = tintedMat(mats, MAT_CAP_FABRIC, pal.packColor);
            Material strapMat = solidMat(mats, pal.strapColor, 0.78f);
            emitDraw(outItems, mBackpackBody,   torsoMat, packMat,  makeSortKey(packMat,  MKEY_PACK_BODY),  true, true,  0);
            emitDraw(outItems, mBackpackStraps, torsoMat, strapMat, makeSortKey(strapMat, MKEY_PACK_STRAP), true, false, 2);
        }
    };

    // ========================================================================
    //  MODE A: Off-Board Walking (S_WALK / s.offBoard) — Board Tucked Under Arm!
    // ========================================================================
    if (s.state == S_WALK || s.offBoard) {
        float amp = clampf(std::fabs(s.walkSpeed) / 3.4f, 0.0f, 1.0f);
        float ph = s.walkPhase;
        float sinP = std::sin(ph), cosP = std::cos(ph);
        float bob = std::fabs(sinP) * 0.036f * amp;
        float walkLatShift = cosP * 0.024f * amp;

        Vec3 base = s.pos;
        Vec3 pelvisPos = base + skUp * (0.905f + bob) + skFwd * (0.025f * amp) + skRight * walkLatShift;
        float hipTwist = sinP * 0.12f * amp;
        Vec3 torsoFwd = (skFwd * std::cos(hipTwist) + skRight * std::sin(hipTwist)).normalized();
        Vec3 torsoUp  = (skUp + skFwd * (0.07f * amp) + skRight * (s.lean * 0.08f)).normalized();
        Vec3 torsoRgt = torsoFwd.cross(torsoUp).normalized();
        torsoFwd = torsoUp.cross(torsoRgt).normalized();

        Vec3 chestPos = pelvisPos + torsoUp * SPINE_LEN;
        Vec3 headPos  = chestPos + torsoUp * 0.165f + skFwd * 0.015f;
        Vec3 headFwd  = (skFwd + skRight * (s.lean * 0.25f)).normalized();
        Vec3 headUp   = skUp;

        // Walking footsteps with realistic heel-strike & toe-off roll
        float stride = 0.36f * amp;
        float liftL = std::max(0.0f,  sinP) * 0.11f * amp;
        float liftR = std::max(0.0f, -sinP) * 0.11f * amp;
        Vec3 footPosL = base - skRight * 0.112f + skFwd * (-cosP * stride) + skUp * liftL;
        Vec3 footPosR = base + skRight * 0.112f + skFwd * ( cosP * stride) + skUp * liftR;

        float pitchL = sinP * 0.26f * amp;
        float pitchR = -sinP * 0.26f * amp;
        Mat4 shoeMatL = frameFromFwdUp((skFwd + skUp * pitchL).normalized(), skUp, footPosL);
        Mat4 shoeMatR = frameFromFwdUp((skFwd + skUp * pitchR).normalized(), skUp, footPosR);

        Vec3 ankL = shoeMatL.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});
        Vec3 ankR = shoeMatR.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});
        Vec3 hipL = pelvisPos - torsoRgt * 0.102f - torsoUp * 0.02f;
        Vec3 hipR = pelvisPos + torsoRgt * 0.102f - torsoUp * 0.02f;
        IKResult legL = solveTwoBoneIK(hipL, ankL, THIGH_LEN, SHIN_LEN, skFwd - skRight * 0.08f);
        IKResult legR = solveTwoBoneIK(hipR, ankR, THIGH_LEN, SHIN_LEN, skFwd + skRight * 0.08f);

        Vec3 shoL = chestPos - torsoRgt * 0.194f - torsoUp * 0.062f;
        Vec3 shoR = chestPos + torsoRgt * 0.194f - torsoUp * 0.062f;

        Vec3 wristTargetL = shoL - torsoRgt * 0.055f - torsoUp * 0.44f + skFwd * (cosP * 0.30f * amp);
        IKResult armL = solveTwoBoneIK(shoL, wristTargetL, UARM_LEN, FARM_LEN, -skFwd - torsoRgt * 0.4f);

        // Board carried tucked under right arm: grip tape against right hip, graphic facing out!
        Vec3 carryCenter = pelvisPos + torsoRgt * 0.215f + torsoUp * 0.08f + skFwd * 0.04f;
        Vec3 carryFwd = (skFwd + torsoUp * 0.20f).normalized();
        Vec3 carryUp  = (-torsoRgt - torsoUp * 0.12f).normalized();
        Vec3 carryRgt = carryFwd.cross(carryUp).normalized();
        carryUp = carryRgt.cross(carryFwd).normalized();
        Mat4 carriedBoardMat = Mat4::fromBasis(carryFwd, carryUp, carryRgt, carryCenter);
        appendBoard(carriedBoardMat, s, mats, outItems);

        Vec3 gripRailPt = carriedBoardMat.transformPoint({0.06f, 0.006f, -DECK_HALF_W});
        Vec3 wristTargetR = gripRailPt + torsoUp * 0.055f + torsoRgt * 0.035f;
        IKResult armR = solveTwoBoneIK(shoR, wristTargetR, UARM_LEN, FARM_LEN, -skFwd + torsoRgt * 0.9f);

        Vec3 fDirL = safeNorm(armL.end - armL.mid, -skUp);
        Mat4 handMatL = frameFromFwdUp(-torsoRgt, fDirL, armL.end);
        Vec3 hDirR = safeNorm(gripRailPt - armR.end, -skUp);
        Mat4 handMatR = frameFromFwdUp(torsoRgt, hDirR, armR.end);

        drawSkaterBody(pelvisPos, chestPos, torsoFwd, torsoUp, torsoRgt,
                       headPos, headFwd, headUp,
                       hipL, legL.mid, legL.end, shoeMatL,
                       hipR, legR.mid, legR.end, shoeMatR,
                       shoL, armL.mid, armL.end, handMatL,
                       shoR, armR.mid, armR.end, handMatR);
        return;
    }

    // ========================================================================
    //  MODE B: Inverted Coping Handplant (S_LIP && s.lip == LIP_HANDPLANT)
    // ========================================================================
    if (s.state == S_LIP && s.lip == LIP_HANDPLANT) {
        appendBoard(bm, s, mats, outItems);

        Vec3 plantHandPos = s.pos + skRight * (chestSign * 0.34f) + skUp * 0.03f;
        Vec3 chestPos     = plantHandPos + skUp * 0.56f - skRight * (chestSign * 0.14f);
        Vec3 pelvisPos    = chestPos + skUp * (SPINE_LEN * 0.95f) - skRight * (chestSign * 0.08f);

        Vec3 torsoUp  = safeNorm(chestPos - pelvisPos, -skUp);
        Vec3 torsoFwd = safeNorm(skRight * chestSign - torsoUp * (skRight * chestSign).dot(torsoUp), skFwd);
        Vec3 torsoRgt = safeNorm(torsoFwd.cross(torsoUp), skRight);

        Vec3 headPos  = chestPos + torsoUp * 0.165f + torsoFwd * 0.05f;
        Vec3 headFwd  = safeNorm(plantHandPos - headPos, -skUp);
        Vec3 headUp   = torsoUp;

        float fX = 0.20f, bX = -0.24f;
        Vec3 fSurf = bm.transformPoint({fX, deckTopY(fX, 0.0f), 0.0f});
        Vec3 bSurf = bm.transformPoint({bX, deckTopY(bX, 0.0f), 0.0f});
        Vec3 shoeFwd = (bRight * (chestSign * 0.92f) + bFwd * 0.36f).normalized();
        Mat4 frontShoeM = frameFromFwdUp(shoeFwd, bUp, fSurf);
        Mat4 backShoeM  = frameFromFwdUp((bRight * chestSign).normalized(), bUp, bSurf);

        Mat4 shoeMatL = goofy ? backShoeM : frontShoeM;
        Mat4 shoeMatR = goofy ? frontShoeM : backShoeM;
        Vec3 ankL = shoeMatL.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});
        Vec3 ankR = shoeMatR.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});

        Vec3 hipL = pelvisPos - torsoRgt * 0.102f;
        Vec3 hipR = pelvisPos + torsoRgt * 0.102f;
        IKResult legL = solveTwoBoneIK(hipL, ankL, THIGH_LEN, SHIN_LEN, torsoFwd - torsoRgt * 0.2f);
        IKResult legR = solveTwoBoneIK(hipR, ankR, THIGH_LEN, SHIN_LEN, torsoFwd + torsoRgt * 0.2f);

        Vec3 shoL = chestPos - torsoRgt * 0.194f - torsoUp * 0.062f;
        Vec3 shoR = chestPos + torsoRgt * 0.194f - torsoUp * 0.062f;

        Vec3 grabPt = bm.transformPoint({0.02f, 0.010f, DECK_HALF_W * chestSign});
        Vec3 wristPlant = plantHandPos + skUp * 0.05f;
        Vec3 wristGrab  = grabPt - torsoUp * 0.055f + torsoFwd * 0.03f;

        Vec3 wL = goofy ? wristGrab : wristPlant;
        Vec3 wR = goofy ? wristPlant : wristGrab;
        IKResult armL = solveTwoBoneIK(shoL, wL, UARM_LEN, FARM_LEN, -torsoFwd - torsoRgt * 0.35f);
        IKResult armR = solveTwoBoneIK(shoR, wR, UARM_LEN, FARM_LEN, -torsoFwd + torsoRgt * 0.35f);

        Mat4 handMatL = frameFromFwdUp(-torsoRgt, safeNorm(armL.end - armL.mid, -skUp), armL.end);
        Mat4 handMatR = frameFromFwdUp( torsoRgt, safeNorm(armR.end - armR.mid, -skUp), armR.end);

        drawSkaterBody(pelvisPos, chestPos, torsoFwd, torsoUp, torsoRgt,
                       headPos, headFwd, headUp,
                       hipL, legL.mid, legL.end, shoeMatL,
                       hipR, legR.mid, legR.end, shoeMatR,
                       shoL, armL.mid, armL.end, handMatL,
                       shoR, armR.mid, armR.end, handMatR);
        return;
    }

    // ========================================================================
    //  MODE C: Full EA Skate 3 Skateboarding Kinematics
    // ========================================================================
    Mat4 renderBoardMat = bm;
    float gb = (s.grab != GRAB_NONE) ? clampf(s.grabBlend, 0.0f, 1.0f) : 0.0f;
    if (s.boardSeparate && isMatrixValid(s.looseBoardMatrix)) {
        renderBoardMat = s.looseBoardMatrix;
    } else if (s.grab == GRAB_CHRIST_AIR && gb > 0.01f) {
        Vec3 christOffset = skFwd * (0.68f * gb) + skUp * (0.86f * gb) + skRight * (chestSign * 0.14f * gb);
        Mat4 tilt = Mat4::rotateAxis(skRight, -0.35f * gb) * Mat4::rotateAxis(skFwd, chestSign * 1.15f * gb);
        renderBoardMat = Mat4::translation(boardPos + christOffset) * tilt
                       * Mat4::translation(-boardPos) * bm;
    }
    appendBoard(renderBoardMat, s, mats, outItems);

    // ---- 2. Resolve All Dynamic Skate 3 Motion Channels ----
    bool inAir      = (s.state == S_AIR);
    bool grinding   = (s.state == S_GRIND);
    bool manualing  = (s.state == S_MANUAL);
    bool lipStall   = (s.state == S_LIP);
    bool onGround   = (s.state == S_GROUND);
    bool flipping   = inAir && (s.activeFlip != FLIP_NONE) && (s.flipPhase < 0.94f);
    bool nollieFlip = (s.activeFlip == FLIP_NOLLIE);

    // Elastic landing compression vs intentional ollie crouch vs powerslide squat
    float ollieCrouch = clampf(s.crouch, 0.0f, 1.0f);
    float landSq      = clampf(std::max(s.landingSquat, s.landingImpact * 0.85f), 0.0f, 1.0f);
    float slideSquat  = s.powersliding ? 0.56f : 0.0f;

    // Smooth weight-transfer carve lean (prefer smooth carveLean channel, fallback to lean)
    float carve = (std::fabs(s.carveLean) > 1e-4f)
                ? clampf(s.carveLean, -1.0f, 1.0f)
                : clampf(s.lean, -1.0f, 1.0f);
    float toeCarve = carve * chestSign; // + = toeside carve, - = heelside carve

    // Multi-phase push envelope + foot-strike impulse
    float pushP   = clampf(s.pushPhase, 0.0f, 1.0f);
    float pushImp = clampf(s.pushImpulse, 0.0f, 1.0f);
    float pushBlend = 0.0f;
    if (onGround && s.pushing) {
        float rampIn  = smoothstep(0.0f, 0.13f, pushP);
        float rampOut = 1.0f - smoothstep(0.84f, 1.0f, pushP);
        pushBlend = clampf(rampIn * rampOut, 0.0f, 1.0f);
    } else if (onGround && pushImp > 0.02f) {
        pushBlend = pushImp * 0.35f;
    }

    // Procedural get-up recovery blend (1.0 -> 0.0 decaying right after bail stand-up)
    float standUp = (onGround && !s.pushing) ? smoothstep(0.0f, 1.0f, clampf(s.standUpBlend, 0.0f, 1.0f)) : 0.0f;

    // Iconic Skate 3 Downhill Deathrace Speed Tuck (suppress cleanly during grabs, flips, push, grinds, stand-up)
    float tuck = clampf(s.speedTuck, 0.0f, 1.0f);
    if (grinding || manualing || lipStall || s.powersliding || flipping) tuck = 0.0f;
    else if (inAir) tuck *= 0.40f;
    tuck *= (1.0f - pushBlend) * (1.0f - gb) * (1.0f - standUp);

    // Reactive balance arm windmilling (boost organically when riding sketchy on grinds/manuals/lips!)
    float wm = clampf(s.windmilling, -1.0f, 1.0f);
    if ((grinding || manualing || lipStall) && std::fabs(s.balance) > 0.50f) {
        float sketch = (std::fabs(s.balance) - 0.50f) * 1.6f;
        float signedSketch = (s.balance >= 0.0f ? 1.0f : -1.0f) * clampf(sketch, 0.0f, 0.85f);
        if (std::fabs(signedSketch) > std::fabs(wm)) wm = signedSketch;
    }
    wm *= (1.0f - tuck) * (1.0f - gb) * (1.0f - standUp);
    float wmAbs = std::fabs(wm);

    // Subtle stance setup / revert foot shuffle
    float footShuf = (onGround && pushBlend < 0.2f && tuck < 0.2f && standUp < 0.1f)
                   ? clampf(s.footShuffle, 0.0f, 1.0f) : 0.0f;

    // Grind / manual / lip weight shifts
    float weightX = 0.0f;
    float weightZ = 0.0f;
    float extraCrouch = 0.0f;
    float torsoTwistAdd = 0.0f;
    float shoulderDip = 0.0f;

    if (grinding) {
        switch (s.grind) {
        case GRIND_5050:       weightX =  0.00f; extraCrouch = 0.18f; break;
        case GRIND_50:         weightX = -0.14f; extraCrouch = 0.24f; shoulderDip = -0.10f; break;
        case GRIND_NOSEGRIND:  weightX =  0.15f; extraCrouch = 0.24f; shoulderDip =  0.10f; break;
        case GRIND_CROOKED:    weightX =  0.17f; extraCrouch = 0.30f; torsoTwistAdd =  0.22f * chestSign; shoulderDip =  0.14f; break;
        case GRIND_OVERCROOK:  weightX =  0.16f; extraCrouch = 0.28f; torsoTwistAdd = -0.22f * chestSign; shoulderDip =  0.12f; break;
        case GRIND_SMITH:      weightX = -0.14f; extraCrouch = 0.36f; shoulderDip = -0.18f; weightZ =  0.05f * chestSign; break;
        case GRIND_FEEBLE:     weightX = -0.14f; extraCrouch = 0.34f; shoulderDip = -0.16f; weightZ = -0.05f * chestSign; break;
        case GRIND_SALAD:      weightX = -0.15f; extraCrouch = 0.28f; torsoTwistAdd = -0.18f * chestSign; break;
        case GRIND_BOARDSLIDE: weightX =  0.00f; extraCrouch = 0.34f; torsoTwistAdd =  0.55f * chestSign; break;
        case GRIND_LIPSLIDE:   weightX =  0.00f; extraCrouch = 0.36f; torsoTwistAdd = -0.45f * chestSign; break;
        case GRIND_NOSESLIDE:  weightX =  0.22f; extraCrouch = 0.38f; torsoTwistAdd =  0.35f * chestSign; break;
        case GRIND_TAILSLIDE:  weightX = -0.22f; extraCrouch = 0.38f; torsoTwistAdd = -0.35f * chestSign; break;
        case GRIND_BLUNTSLIDE: weightX = -0.20f; extraCrouch = 0.44f; shoulderDip = -0.18f; break;
        case GRIND_NOSEBLUNT:  weightX =  0.20f; extraCrouch = 0.44f; shoulderDip =  0.18f; break;
        case GRIND_DARKSLIDE:  weightX =  0.00f; extraCrouch = 0.40f; break;
        default: break;
        }
        weightZ += s.balance * 0.085f;
    } else if (manualing) {
        weightX = -s.manualPitch * 0.14f + s.balance * 0.06f;
        extraCrouch = 0.16f;
        shoulderDip = -s.manualPitch * 0.12f;
    } else if (lipStall) {
        switch (s.lip) {
        case LIP_TAIL_STALL:
        case LIP_BLUNT_TO_FAKIE:  weightX = -0.18f; extraCrouch = 0.30f; break;
        case LIP_NOSE_STALL:
        case LIP_NOSEBLUNT_STALL: weightX =  0.18f; extraCrouch = 0.30f; break;
        default:                  weightX =  0.00f; extraCrouch = 0.26f; break;
        }
        weightZ += s.balance * 0.085f;
    }

    // Push stride forward weight transfer over front truck (+ subtle stance rail centering)
    if (pushBlend > 0.005f || pushImp > 0.01f) {
        float pushDir = s.mongoPush ? -1.0f : 1.0f;
        weightX += pushDir * (0.135f * pushBlend + 0.045f * pushImp);
        weightZ -= chestSign * (0.045f * pushBlend);
        torsoTwistAdd += -chestSign * 0.18f * std::sin(pushP * TAU) * pushBlend;
    }

    // Speed tuck shifts hips low & subtly back over rear bolts
    if (tuck > 0.01f) {
        weightX = lerpf(weightX, -0.095f, tuck);
        shoulderDip = lerpf(shoulderDip, 0.14f, tuck);
    }

    // Reactive balance windmilling hip counter-shift
    weightZ -= wm * 0.048f;

    // Grab posture tweaks
    float grabHipDrop = 0.0f;
    float grabPitchAdd = 0.0f;
    if (gb > 0.01f) {
        switch (s.grab) {
        case GRAB_CHRIST_AIR:
            grabHipDrop = -0.18f * gb;
            break;
        case GRAB_SUPERDUDE:
            grabHipDrop = 0.22f * gb;
            grabPitchAdd = 0.65f * gb;
            weightX += -0.18f * gb;
            break;
        case GRAB_NOSE:
        case GRAB_ROCKET:
            grabHipDrop = 0.34f * gb;
            grabPitchAdd = 0.48f * gb;
            weightX += 0.15f * gb;
            break;
        case GRAB_TAIL:
        case GRAB_BENIHANA:
            grabHipDrop = 0.32f * gb;
            grabPitchAdd = 0.42f * gb;
            weightX -= 0.14f * gb;
            break;
        case GRAB_METHOD:
            grabHipDrop = 0.36f * gb;
            grabPitchAdd = 0.22f * gb;
            weightZ -= 0.10f * chestSign * gb;
            break;
        default:
            grabHipDrop = 0.36f * gb;
            grabPitchAdd = 0.46f * gb;
            break;
        }
    }

    // ---- 3. Place Left & Right Sneakers ----
    float frontFootX = 0.195f;
    float backFootX  = -0.250f;
    if (pushBlend > 0.01f && !s.mongoPush) frontFootX = lerpf(0.195f, 0.145f, pushBlend);
    if (tuck > 0.01f) {
        frontFootX = lerpf(frontFootX, 0.205f, tuck);
        backFootX  = lerpf(backFootX, -0.275f, tuck);
    }
    if (manualing) {
        if (s.manualPitch > 0.0f) { frontFootX = 0.21f; backFootX = -0.28f; }
        else                      { frontFootX = 0.27f; backFootX = -0.18f; }
    } else if (grinding) {
        if (s.grind == GRIND_NOSESLIDE || s.grind == GRIND_NOSEBLUNT) frontFootX = 0.28f;
        if (s.grind == GRIND_TAILSLIDE || s.grind == GRIND_BLUNTSLIDE) backFootX = -0.29f;
    }

    // Two-beat subtle stance foot-shuffle micro-adjustment
    float shufLiftF = 0.0f, shufLiftB = 0.0f;
    float shufAngF  = 0.0f, shufAngB  = 0.0f;
    if (footShuf > 0.01f) {
        float beatF = std::max(0.0f,  std::sin(footShuf * TAU));
        float beatB = std::max(0.0f, -std::sin(footShuf * TAU));
        frontFootX += 0.022f * beatF;
        backFootX  -= 0.022f * beatB;
        shufLiftF   = 0.028f * beatF;
        shufLiftB   = 0.028f * beatB;
        shufAngF    =  0.18f * beatF;
        shufAngB    = -0.16f * beatB;
    }

    auto shoeOnDeck = [&](float fx, float fz, float yawOffset, float liftOff) -> Mat4 {
        float y = upsideDown ? (deckBotY(fx, fz) - 0.004f) : deckTopY(fx, fz);
        Vec3 nLocal = upsideDown ? -deckTopNormal(fx, fz) : deckTopNormal(fx, fz);
        Vec3 pWorld = renderBoardMat.transformPoint({fx, y, fz});
        Vec3 nWorld = safeNorm(renderBoardMat.transformDir(nLocal), skUp);
        if (nWorld.dot(skUp) < 0.0f) nWorld = -nWorld;
        pWorld += nWorld * liftOff;

        Vec3 fLocal = Vec3(std::sin(yawOffset), 0.0f, chestSign * std::cos(yawOffset)).normalized();
        Vec3 fWorld = safeNorm(renderBoardMat.transformDir(fLocal), skRight * chestSign);
        return frameFromFwdUp(fWorld, nWorld, pWorld);
    };

    // Planted stance feet: pivot front foot cleanly forward during push or downhill speed tuck!
    float frontAngle = 0.36f + shufAngF;
    float backAngle  = -0.10f + shufAngB;
    if (pushBlend > 0.01f && !s.mongoPush) frontAngle = lerpf(frontAngle, 1.38f, pushBlend);
    if (pushBlend > 0.01f &&  s.mongoPush) backAngle  = lerpf(backAngle,  1.32f, pushBlend);
    if (tuck > 0.01f) {
        frontAngle = lerpf(frontAngle, 0.88f, tuck);
        backAngle  = lerpf(backAngle,  0.52f, tuck);
    }

    Mat4 frontShoeM = shoeOnDeck(frontFootX,  0.008f * chestSign, frontAngle, shufLiftF);
    Mat4 backShoeM  = shoeOnDeck(backFootX,  -0.006f * chestSign, backAngle,  shufLiftB);

    // Downhill Speed Tuck subtle rear heel lift (skater rides on ball of rear foot for aerodynamic stability!)
    if (tuck > 0.02f) {
        backShoeM = backShoeM * Mat4::translation({0.0f, 0.014f * tuck, 0.0f})
                  * Mat4::rotateZ(-0.24f * tuck);
    }

    // Pop snap foot anticipation (back heel loads down toward tail as front foot slides up!)
    if (s.popPhase > 0.01f && !inAir) {
        float pp = std::sin(clampf(s.popPhase, 0.0f, 1.0f) * PI);
        frontShoeM = shoeOnDeck(frontFootX + 0.045f * pp, 0.008f * chestSign, frontAngle + 0.16f * pp, 0.028f * pp)
                   * Mat4::rotateX(chestSign * 0.18f * pp);
        backShoeM  = shoeOnDeck(backFootX - 0.020f * pp, -0.006f * chestSign, backAngle, 0.0f)
                   * Mat4::rotateZ(-0.22f * pp);
    }

    // ---- 3a. Authentic 4-Phase Push Stride (Flat Pavement Plant -> Toe-Off -> Glide Back!) ----
    float pushArmCycle = 0.0f;
    if (pushBlend > 0.005f && s.pushing) {
        float p = pushP;
        float sweepX = 0.0f;
        float swingLift = 0.0f;
        float footPitch = 0.0f;

        if (p < 0.22f) {
            // Phase 1: Unweight from tail & reach cleanly forward ahead of front truck
            float t1 = smoothstep(0.0f, 0.22f, p);
            sweepX    = lerpf(-0.22f, 0.28f, t1);
            swingLift = std::sin(t1 * PI) * 0.115f;
            footPitch = std::sin(t1 * PI) * 0.16f; // subtle toe-up anticipation before plant
        } else if (p < 0.58f) {
            // Phase 2: Plant sneaker sole FLAT on pavement & power push backward!
            float t2 = clampf((p - 0.22f) / 0.36f, 0.0f, 1.0f);
            float accelCurve = t2 * (0.82f + 0.18f * t2);
            sweepX    = lerpf(0.28f, -0.49f, accelCurve);
            // Sole stays flat on pavement during [0..0.76], then rolls smoothly up onto toe-off!
            float toeOff = smoothstep(0.72f, 1.0f, t2);
            swingLift = 0.055f * toeOff;
            footPitch = -0.42f * toeOff;
        } else if (p < 0.82f) {
            // Phase 3: Rear leg follow-through & natural pendulum recovery swing
            float t3 = clampf((p - 0.58f) / 0.24f, 0.0f, 1.0f);
            float extArc = std::sin(t3 * PI);
            sweepX    = lerpf(-0.49f, -0.30f, t3) - 0.08f * extArc;
            swingLift = lerpf(0.055f, 0.115f, t3) + 0.065f * extArc;
            footPitch = lerpf(-0.42f, -0.16f, t3);
        } else {
            // Phase 4: Smooth glide back onto tail bolts
            float t4 = clampf((p - 0.82f) / 0.18f, 0.0f, 1.0f);
            sweepX    = lerpf(-0.30f, s.mongoPush ? frontFootX : backFootX, t4);
            swingLift = lerpf(0.115f, 0.025f, t4);
            footPitch = lerpf(-0.16f, 0.0f, t4);
        }

        // Smooth opposite-arm swing factor (-1 at forward foot reach, +1 during strong rear push-off!)
        pushArmCycle = clampf(-sweepX / 0.42f, -1.0f, 1.0f);

        // Place pushing sneaker cleanly flush with pavement along slope tangent!
        Vec3 groundAnchor(s.pos.x, s.groundHeight, s.pos.z);
        Vec3 pushWorldPos = groundAnchor
                          + skFwd * sweepX
                          + skRight * (chestSign * 0.245f)
                          + skUp * (swingLift + 0.003f);
        Vec3 pushFwd = safeNorm(skFwd + skUp * footPitch, skFwd);

        Mat4& targetFoot = s.mongoPush ? frontShoeM : backShoeM;
        Vec3 origP = targetFoot.transformPoint({0, 0, 0});
        Vec3 blendedP = origP.lerp(pushWorldPos, pushBlend);
        Vec3 origF = safeNorm(targetFoot.transformDir({1, 0, 0}), skFwd);
        Vec3 blendedF = safeNorm(origF.lerp(pushFwd, pushBlend), pushFwd);
        targetFoot = frameFromFwdUp(blendedF, skUp, blendedP);
    }

    // ---- 3b. Smooth Procedural Get-Up Recovery Foot Placement (standUp: 1 -> 0) ----
    if (standUp > 0.01f) {
        float stepBlend = smoothstep(0.20f, 0.95f, standUp);
        if (stepBlend > 0.01f) {
            Vec3 groundAnchor(s.pos.x, s.groundHeight, s.pos.z);
            Vec3 stepGroundPos = groundAnchor - skFwd * 0.28f + skRight * (chestSign * 0.25f) + skUp * 0.005f;
            Vec3 origP = backShoeM.transformPoint({0, 0, 0});
            Vec3 p = origP.lerp(stepGroundPos, stepBlend) + skUp * (std::sin(stepBlend * PI) * 0.07f);
            Vec3 origF = safeNorm(backShoeM.transformDir({1, 0, 0}), skRight * chestSign);
            Vec3 stepF = safeNorm(skFwd * 0.65f + skRight * (chestSign * 0.75f), origF);
            backShoeM = frameFromFwdUp(safeNorm(origF.lerp(stepF, stepBlend), stepF), skUp, p);
        }
    }

    // ---- 3c. Mid-Air Flips (Ankle Roll + Knee Tuck Flick + Stomp Catch) & Off-Board Grabs ----
    float flipKneeLift = 0.0f;
    if (inAir) {
        if (s.hippieJump) {
            Vec3 fAir = s.pos + skFwd * 0.19f + skUp * 0.16f;
            Vec3 bAir = s.pos - skFwd * 0.21f + skUp * 0.14f;
            frontShoeM = frameFromFwdUp((skRight * (chestSign * 0.85f) + skFwd * 0.50f).normalized(), skUp, fAir);
            backShoeM  = frameFromFwdUp((skRight * (chestSign * 0.95f) - skFwd * 0.15f).normalized(), skUp, bAir);
        } else if (flipping) {
            float fp = clampf(s.flipPhase, 0.0f, 1.0f);
            float detachEnv  = std::sin(clampf(fp / 0.88f, 0.0f, 1.0f) * PI);
            float catchBlend = smoothstep(0.68f, 0.93f, fp);
            float flickPulse = std::sin(clampf(fp / 0.44f, 0.0f, 1.0f) * PI);
            float popSnap    = 1.0f - smoothstep(0.0f, 0.22f, fp);
            flipKneeLift     = flickPulse * (1.0f - catchBlend);

            // Resolve crisp flick ankle roll from live s.flickAnkle channel (with named-flip fallback!)
            float flickRoll = clampf(s.flickAnkle, -1.0f, 1.0f);
            float flickZ = 0.0f;
            if (s.activeFlip == FLIP_KICKFLIP || s.activeFlip == FLIP_VARIAL_KICK ||
                s.activeFlip == FLIP_TRE_FLIP || s.activeFlip == FLIP_DOUBLE_KICK ||
                s.activeFlip == FLIP_HARDFLIP || s.activeFlip == FLIP_360_HARDFLIP ||
                s.activeFlip == FLIP_LATE_KICK) {
                flickZ = 0.115f * chestSign;
                if (std::fabs(flickRoll) < 0.04f) flickRoll = flickPulse;
            } else if (s.activeFlip == FLIP_HEELFLIP || s.activeFlip == FLIP_VARIAL_HEEL ||
                       s.activeFlip == FLIP_LASER_FLIP || s.activeFlip == FLIP_DOUBLE_HEEL ||
                       s.activeFlip == FLIP_INWARD_HEEL || s.activeFlip == FLIP_360_INWARD_HEEL ||
                       s.activeFlip == FLIP_LATE_HEEL) {
                flickZ = -0.120f * chestSign;
                if (std::fabs(flickRoll) < 0.04f) flickRoll = -flickPulse;
            } else {
                flickZ = flickRoll * 0.10f * chestSign;
            }
            float activeFlick = flickRoll * (1.0f - catchBlend);

            Vec3 fBase = boardPos
                       + skFwd * (frontFootX + (nollieFlip ? -0.05f : 0.125f * flickPulse))
                       + skRight * (flickZ * flickPulse)
                       + skUp * (0.225f * detachEnv + 0.055f);
            Vec3 bBase = boardPos
                       + skFwd * (backFootX - (nollieFlip ? 0.11f * flickPulse : 0.045f * flickPulse))
                       + skUp * (0.175f * detachEnv + 0.040f - 0.055f * popSnap);

            Vec3 fDeck = frontShoeM.transformPoint({0, 0, 0});
            Vec3 bDeck = backShoeM.transformPoint({0, 0, 0});
            Vec3 fP = fBase.lerp(fDeck, catchBlend);
            Vec3 bP = bBase.lerp(bDeck, catchBlend);

            // Crisp karate-flick sneaker orientation + visible ankle roll along shoe axis!
            Vec3 fDir = safeNorm(skRight * (chestSign * 0.82f) + skFwd * (0.52f + 0.24f * flickPulse)
                                 - skUp * (0.34f * flickPulse), skRight * chestSign);
            Vec3 bDir = safeNorm(skRight * (chestSign * 0.94f) - skFwd * 0.18f
                                 - skUp * (0.26f * detachEnv + 0.24f * popSnap), skRight * chestSign);
            frontShoeM = frameFromFwdUp(fDir, skUp, fP)
                       * Mat4::rotateX(chestSign * activeFlick * 0.65f)
                       * Mat4::rotateZ(-std::fabs(activeFlick) * 0.36f);
            backShoeM  = frameFromFwdUp(bDir, skUp, bP)
                       * Mat4::rotateZ(-0.22f * popSnap);
        } else if (std::fabs(s.flickAnkle) > 0.03f && gb < 0.05f) {
            // Subtle residual flick ankle roll even right after flipPhase completes!
            float fa = clampf(s.flickAnkle, -1.0f, 1.0f);
            frontShoeM = frontShoeM * Mat4::rotateX(chestSign * fa * 0.45f)
                       * Mat4::rotateZ(-std::fabs(fa) * 0.22f);
        }

        // Special Off-Board Leg Grabs (smoothly blended by gb)
        if (gb > 0.01f) {
            if (s.grab == GRAB_BENIHANA || s.grab == GRAB_ONE_FOOT) {
                Vec3 kickPos = boardPos - skFwd * 0.34f - skUp * 0.24f + skRight * (chestSign * 0.22f);
                Vec3 origP = backShoeM.transformPoint({0, 0, 0});
                Vec3 p = origP.lerp(kickPos, gb);
                Vec3 fDir = (skRight * (chestSign * 0.6f) - skFwd * 0.4f - skUp * 0.65f).normalized();
                backShoeM = frameFromFwdUp(fDir, skUp, p);
            } else if (s.grab == GRAB_NO_FOOT) {
                Vec3 fKick = boardPos + skFwd * 0.32f - skUp * 0.16f + skRight * (chestSign * 0.24f);
                Vec3 bKick = boardPos - skFwd * 0.32f - skUp * 0.16f - skRight * (chestSign * 0.24f);
                frontShoeM = frameFromFwdUp((skRight * chestSign - skUp * 0.5f).normalized(), skUp,
                                            frontShoeM.transformPoint({0, 0, 0}).lerp(fKick, gb));
                backShoeM  = frameFromFwdUp((skRight * chestSign - skUp * 0.5f).normalized(), skUp,
                                            backShoeM.transformPoint({0, 0, 0}).lerp(bKick, gb));
            } else if (s.grab == GRAB_CHRIST_AIR) {
                Vec3 fHang = boardPos + skFwd * 0.06f - skUp * 0.05f;
                Vec3 bHang = boardPos - skFwd * 0.06f - skUp * 0.05f;
                Vec3 toeDown = (skRight * (chestSign * 0.6f) - skUp * 0.78f).normalized();
                frontShoeM = frameFromFwdUp(toeDown, skUp, frontShoeM.transformPoint({0, 0, 0}).lerp(fHang, gb));
                backShoeM  = frameFromFwdUp(toeDown, skUp, backShoeM.transformPoint({0, 0, 0}).lerp(bHang, gb));
            } else if (s.grab == GRAB_SUPERDUDE) {
                Vec3 fSup = boardPos - skFwd * 0.62f + skUp * 0.48f + skRight * (chestSign * 0.12f);
                Vec3 bSup = boardPos - skFwd * 0.68f + skUp * 0.46f - skRight * (chestSign * 0.12f);
                Vec3 toeBack = (-skFwd * 0.90f - skUp * 0.35f).normalized();
                frontShoeM = frameFromFwdUp(toeBack, skUp, frontShoeM.transformPoint({0, 0, 0}).lerp(fSup, gb));
                backShoeM  = frameFromFwdUp(toeBack, skUp, backShoeM.transformPoint({0, 0, 0}).lerp(bSup, gb));
            }
        }
    }

    // Map front/back shoes to anatomical Left/Right legs
    Mat4 shoeMatL = goofy ? backShoeM : frontShoeM;
    Mat4 shoeMatR = goofy ? frontShoeM : backShoeM;
    Vec3 ankL = shoeMatL.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});
    Vec3 ankR = shoeMatR.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});

    // ---- 4. Pelvis, Spine, Torso & Head Kinematics ----
    Vec3 feetMid = (ankL + ankR) * 0.5f;
    float airTuck = inAir ? (0.14f + 0.12f * smoothstep(0.0f, 0.25f, s.airTime)) : 0.0f;
    if (flipping) airTuck = std::max(airTuck, 0.22f);
    if (s.grab == GRAB_CHRIST_AIR && gb > 0.01f) airTuck *= (1.0f - gb);

    float hipH = 0.845f
               - ollieCrouch * 0.27f
               - landSq * 0.28f
               - slideSquat * 0.28f
               - extraCrouch * 0.22f
               - airTuck * 0.44f
               - grabHipDrop
               - std::fabs(carve) * 0.075f * (1.0f - tuck * 0.5f)
               - pushBlend * 0.115f
               - pushImp * 0.045f
               + std::sin(footShuf * PI) * 0.022f;
    if (tuck > 0.01f)    hipH = lerpf(hipH, 0.43f, tuck);
    if (standUp > 0.01f) hipH = lerpf(hipH, 0.40f, standUp);
    hipH = clampf(hipH, 0.36f, 0.88f);
    if (s.grab == GRAB_CHRIST_AIR && gb > 0.01f) hipH = lerpf(hipH, 0.86f, gb);

    Vec3 pelvisOrigin = (inAir && !s.hippieJump) ? boardPos : (feetMid - skUp * ANKLE_HEIGHT);
    if (s.hippieJump) pelvisOrigin = s.pos + skUp * 0.12f;

    Vec3 pelvisPos = pelvisOrigin
                   + skUp * hipH
                   + skFwd * weightX
                   + skRight * (weightZ + carve * 0.155f);
    if (s.powersliding) pelvisPos -= skRight * (chestSign * 0.11f);

    // Sideways Skate 3 torso orientation (~68 deg sideways, opening cleanly for push, speed tuck & stand-up!)
    float baseSideYaw = chestSign * 1.18f + torsoTwistAdd;
    if (s.reverting)    baseSideYaw += chestSign * 0.42f;
    if (s.powersliding) baseSideYaw -= chestSign * 0.34f;
    if (toeCarve < -0.15f) baseSideYaw += toeCarve * 0.16f; // subtle heelside open shoulders
    if (pushBlend > 0.01f) baseSideYaw = lerpf(baseSideYaw, chestSign * 0.28f, pushBlend);
    if (tuck > 0.01f)      baseSideYaw = lerpf(baseSideYaw, chestSign * 0.20f, tuck);
    if (standUp > 0.01f)   baseSideYaw = lerpf(baseSideYaw, chestSign * 0.52f, standUp);
    if (s.grab == GRAB_SUPERDUDE && gb > 0.01f) baseSideYaw = lerpf(baseSideYaw, 0.0f, gb);

    Vec3 flatChestFwd = safeNorm(skFwd * std::cos(baseSideYaw) + skRight * std::sin(baseSideYaw), skFwd);

    // Expressive forward torso pitch (cruising -> ollie coil -> landing squat -> push -> speed tuck -> stand-up!)
    float forwardPitch = 0.075f
                       + ollieCrouch * 0.34f
                       + landSq * 0.36f
                       + slideSquat * 0.24f
                       + extraCrouch * 0.24f
                       + grabPitchAdd
                       + pushBlend * 0.24f
                       + pushImp * 0.10f
                       + std::max(0.0f, toeCarve) * 0.14f;
    if (tuck > 0.01f)    forwardPitch = lerpf(forwardPitch, 1.06f, tuck);
    if (standUp > 0.01f) forwardPitch = lerpf(forwardPitch, 0.78f, standUp);
    if (s.grab == GRAB_CHRIST_AIR && gb > 0.01f) forwardPitch = lerpf(forwardPitch, -0.08f, gb);
    forwardPitch = clampf(forwardPitch, -0.25f, 1.18f);

    float sideRoll = carve * 0.24f
                   + (grinding ? s.balance * 0.15f : 0.0f)
                   + wm * 0.14f;

    Vec3 torsoUp = safeNorm(skUp * std::cos(forwardPitch * 0.75f)
                          + flatChestFwd * std::sin(forwardPitch)
                          + skRight * sideRoll
                          + skFwd * shoulderDip, skUp);
    Vec3 torsoRgt = safeNorm(flatChestFwd.cross(torsoUp), skRight);
    Vec3 torsoFwd = safeNorm(torsoUp.cross(torsoRgt), flatChestFwd);

    Vec3 chestPos = pelvisPos + torsoUp * SPINE_LEN;

    // Head tracks smoothly down the travel line / carve apex / downhill speed-tuck sightline!
    Vec3 headPos = chestPos + torsoUp * 0.165f + torsoFwd * 0.025f;
    float lookPitchDown = flipping ? 0.36f : (grinding ? 0.24f : (standUp > 0.1f ? 0.35f * standUp : 0.08f));
    Vec3 lookTarget = skFwd + skRight * (carve * 0.42f) - skUp * lookPitchDown;
    if (tuck > 0.01f) {
        // Sight straight down the Deathrace highway over the nose!
        Vec3 tuckLook = skFwd + skRight * (carve * 0.38f) + skUp * 0.06f;
        lookTarget = lookTarget.lerp(tuckLook, tuck);
    }
    if (gb > 0.2f && s.grab != GRAB_CHRIST_AIR) lookTarget -= skUp * (0.28f * gb);
    Vec3 headFwd = safeNorm(lookTarget, skFwd);
    Vec3 headUp  = safeNorm(skUp.lerp(torsoUp, lerpf(0.45f, 0.12f, tuck)), skUp);

    // ---- 5. Analytical 2-Bone Leg IK ----
    Vec3 hipL = pelvisPos - torsoRgt * 0.102f - torsoUp * 0.022f;
    Vec3 hipR = pelvisPos + torsoRgt * 0.102f - torsoUp * 0.022f;

    Vec3 kneePoleBase = torsoFwd;
    Vec3 kneePoleL = safeNorm(kneePoleBase - torsoRgt * 0.24f, torsoFwd);
    Vec3 kneePoleR = safeNorm(kneePoleBase + torsoRgt * 0.24f, torsoFwd);

    // Push stride: stance knee tracks cleanly forward along board nose, pushing knee aligns along skFwd!
    if (pushBlend > 0.01f) {
        kneePoleL = safeNorm(kneePoleL.lerp(skFwd - skRight * (0.12f * chestSign), pushBlend * 0.85f), skFwd);
        kneePoleR = safeNorm(kneePoleR.lerp(skFwd + skRight * (0.12f * chestSign), pushBlend * 0.85f), skFwd);
    }
    // Downhill Speed Tuck: tuck knees tightly forward along skFwd for aerodynamic silhouette!
    if (tuck > 0.01f) {
        Vec3 tuckKnee = safeNorm(skFwd + skUp * 0.22f, skFwd);
        kneePoleL = safeNorm(kneePoleL.lerp(tuckKnee - skRight * 0.08f, tuck * 0.85f), tuckKnee);
        kneePoleR = safeNorm(kneePoleR.lerp(tuckKnee + skRight * 0.08f, tuck * 0.85f), tuckKnee);
    }
    // Flip trick: crisp front-knee tuck lift!
    if (flipKneeLift > 0.01f) {
        Vec3& frontKneePole = goofy ? kneePoleR : kneePoleL;
        frontKneePole = safeNorm(frontKneePole + skUp * (0.35f * flipKneeLift) + skFwd * (0.25f * flipKneeLift), frontKneePole);
    }
    if (s.grab == GRAB_JAPAN && gb > 0.1f) {
        if (!goofy) kneePoleL = safeNorm(kneePoleL + torsoRgt * (0.8f * gb) - skUp * (0.3f * gb), kneePoleL);
        else        kneePoleR = safeNorm(kneePoleR - torsoRgt * (0.8f * gb) - skUp * (0.3f * gb), kneePoleR);
    }

    IKResult legL = solveTwoBoneIK(hipL, ankL, THIGH_LEN, SHIN_LEN, kneePoleL);
    IKResult legR = solveTwoBoneIK(hipR, ankR, THIGH_LEN, SHIN_LEN, kneePoleR);

    // ---- 6. Dynamic Balance Arms, Windmilling, Speed Tuck Behind-Back & Exact Grab Hand-IK ----
    Vec3 shoL = chestPos - torsoRgt * 0.194f - torsoUp * 0.062f;
    Vec3 shoR = chestPos + torsoRgt * 0.194f - torsoUp * 0.062f;

    float spread = 0.23f
                 + std::fabs(carve) * 0.22f
                 + landSq * 0.24f                 // wide athletic landing compression flare!
                 + wmAbs * 0.26f                  // wide expressive windmilling reach!
                 + (grinding || manualing || lipStall ? 0.26f : 0.0f)
                 + (inAir ? 0.18f : 0.0f);
    float armDrop = 0.34f
                  - (grinding || manualing ? 0.14f : 0.0f)
                  - (inAir ? 0.12f : 0.0f)
                  - wmAbs * 0.14f
                  - landSq * 0.06f;
    float balWave = (grinding || manualing || lipStall) ? s.balance * 0.26f : (carve * 0.14f);

    // Natural opposite-arm counterbalance during push stride!
    float pushSwingLead  = (pushBlend > 0.01f) ? ( pushArmCycle * 0.34f * pushBlend) : 0.0f;
    float pushSwingTrail = (pushBlend > 0.01f) ? (-pushArmCycle * 0.24f * pushBlend) : 0.0f;
    float pushLiftLead   = (pushBlend > 0.01f) ? (std::max(0.0f, pushArmCycle) * 0.14f * pushBlend) : 0.0f;
    float pushLiftTrail  = (pushBlend > 0.01f) ? (std::max(0.0f, -pushArmCycle) * 0.10f * pushBlend) : 0.0f;
    if (s.mongoPush) {
        std::swap(pushSwingLead, pushSwingTrail);
        std::swap(pushLiftLead, pushLiftTrail);
    }

    // Lead arm = L in regular, R in goofy; Trailing arm = R in regular, L in goofy
    float pSwingL = goofy ? pushSwingTrail : pushSwingLead;
    float pSwingR = goofy ? pushSwingLead  : pushSwingTrail;
    float pLiftL  = goofy ? pushLiftTrail  : pushLiftLead;
    float pLiftR  = goofy ? pushLiftLead   : pushLiftTrail;

    // Expressive counter-phase circular arm windmilling when sketchy / balancing!
    Vec3 wmOffL(0, 0, 0), wmOffR(0, 0, 0);
    if (wmAbs > 0.01f) {
        float wmPhase = wm * 5.2f + s.balance * 4.2f + s.airTime * 7.2f + s.wheelSpin * 0.22f;
        float sW = std::sin(wmPhase), cW = std::cos(wmPhase);
        wmOffL = skUp * ( sW * 0.22f * wmAbs + wm * 0.20f) + torsoFwd * ( cW * 0.19f * wmAbs);
        wmOffR = skUp * (-sW * 0.22f * wmAbs - wm * 0.20f) + torsoFwd * (-cW * 0.19f * wmAbs);
    }

    Vec3 freeWristL = shoL - torsoRgt * spread - skUp * (armDrop - balWave - pLiftL)
                    + torsoFwd * (0.14f + ollieCrouch * 0.14f + landSq * 0.08f)
                    + skFwd * pSwingL
                    + wmOffL;
    Vec3 freeWristR = shoR + torsoRgt * spread - skUp * (armDrop + balWave - pLiftR)
                    + torsoFwd * (0.14f + ollieCrouch * 0.14f + landSq * 0.08f)
                    + skFwd * pSwingR
                    + wmOffR;

    // Deep toeside carve style: inside trailing hand dips subtly toward turn apex!
    if (toeCarve > 0.35f && tuck < 0.2f && !grinding && !manualing) {
        float tc = smoothstep(0.35f, 1.0f, toeCarve);
        Vec3& trailW = goofy ? freeWristL : freeWristR;
        trailW = trailW - skUp * (0.12f * tc) + skRight * (chestSign * 0.10f * tc);
    }

    // Powerslide: trailing hand skims low near ground for style!
    if (s.powersliding) {
        Vec3& trailW = goofy ? freeWristL : freeWristR;
        trailW = pelvisPos - skFwd * 0.22f - skUp * 0.32f - skRight * (chestSign * 0.25f);
    }

    // Ollie crouch-to-pop arm coil (only when intentionally loading ollie, NOT during landing flare!)
    if (ollieCrouch > 0.32f && landSq < 0.35f && !grinding && !manualing && gb < 0.1f && tuck < 0.1f) {
        float cBlend = smoothstep(0.32f, 0.95f, ollieCrouch) * 0.55f * (1.0f - landSq);
        freeWristL = freeWristL.lerp(legL.mid + torsoFwd * 0.10f + skUp * 0.08f, cBlend);
        freeWristR = freeWristR.lerp(legR.mid + torsoFwd * 0.10f + skUp * 0.08f, cBlend);
    }
    if (s.popPhase > 0.05f && !inAir) {
        float pp = std::sin(clampf(s.popPhase, 0.0f, 1.0f) * PI);
        freeWristL += skUp * (0.26f * pp) - torsoRgt * (0.13f * pp);
        freeWristR += skUp * (0.26f * pp) + torsoRgt * (0.13f * pp);
    }

    // Procedural get-up recovery arm push-off (lead hand braces off knee, trailing hand pushes off pavement!)
    if (standUp > 0.01f) {
        Vec3& leadW  = goofy ? freeWristR : freeWristL;
        Vec3& trailW = goofy ? freeWristL : freeWristR;
        Vec3 frontKnee = goofy ? legR.mid : legL.mid;
        Vec3 braceKnee = frontKnee + torsoFwd * 0.06f + skUp * 0.05f;
        Vec3 pushGround = Vec3(s.pos.x, s.groundHeight + 0.08f, s.pos.z) - skFwd * 0.08f + skRight * (chestSign * 0.36f);
        float handPush = smoothstep(0.15f, 0.85f, standUp);
        leadW  = leadW.lerp(braceKnee, handPush * 0.85f);
        trailW = trailW.lerp(pushGround, smoothstep(0.35f, 1.0f, standUp) * 0.80f);
    }

    // Iconic Downhill Deathrace Speed Tuck: arms tucked cleanly behind the lower back!
    if (tuck > 0.01f) {
        float backOffset = showBackpack ? -0.01f : 0.07f; // clears backpack cleanly!
        Vec3 tuckWristL = pelvisPos - torsoFwd * 0.165f + torsoUp * backOffset - torsoRgt * 0.095f;
        Vec3 tuckWristR = pelvisPos - torsoFwd * 0.165f + torsoUp * backOffset + torsoRgt * 0.095f;
        freeWristL = freeWristL.lerp(tuckWristL, tuck);
        freeWristR = freeWristR.lerp(tuckWristR, tuck);
    }

    // Grab Hand-IK targeting exact board-local deck points for ALL 15 GrabKind values!
    bool grabLead = false, grabTrail = false;
    Vec3 leadDeckPt(0, 0, 0), trailDeckPt(0, 0, 0);
    Vec3 offArmStyle(0, 0, 0);
    float toeZ  =  DECK_HALF_W * chestSign;
    float heelZ = -DECK_HALF_W * chestSign;

    if (gb > 0.01f) {
        switch (s.grab) {
        case GRAB_INDY:
            grabTrail = true;
            trailDeckPt = {0.03f, deckTopY(0.03f, toeZ), toeZ};
            offArmStyle = skUp * 0.34f + skFwd * 0.25f;
            break;
        case GRAB_MELON:
            grabLead = true;
            leadDeckPt = {-0.02f, deckTopY(-0.02f, heelZ), heelZ};
            offArmStyle = skUp * 0.36f - skFwd * 0.28f;
            break;
        case GRAB_MUTE:
            grabLead = true;
            leadDeckPt = {0.09f, deckTopY(0.09f, toeZ), toeZ};
            offArmStyle = skUp * 0.38f - skFwd * 0.24f;
            break;
        case GRAB_STALEFISH:
            grabTrail = true;
            trailDeckPt = {-0.06f, deckTopY(-0.06f, heelZ), heelZ};
            offArmStyle = skUp * 0.34f + skFwd * 0.30f;
            break;
        case GRAB_NOSE:
            grabLead = true;
            leadDeckPt = {DECK_NOSE_X - 0.01f, deckTopY(DECK_NOSE_X - 0.01f, 0.0f), 0.0f};
            offArmStyle = skUp * 0.32f - skFwd * 0.32f;
            break;
        case GRAB_TAIL:
        case GRAB_BENIHANA:
            grabTrail = true;
            trailDeckPt = {DECK_TAIL_X + 0.01f, deckTopY(DECK_TAIL_X + 0.01f, 0.0f), 0.0f};
            offArmStyle = skUp * 0.38f + skFwd * 0.30f;
            break;
        case GRAB_METHOD:
            grabLead = true;
            leadDeckPt = {-0.04f, deckTopY(-0.04f, heelZ), heelZ};
            offArmStyle = skUp * 0.48f - skFwd * 0.26f - skRight * (chestSign * 0.18f);
            break;
        case GRAB_JAPAN:
            grabLead = true;
            leadDeckPt = {0.06f, deckTopY(0.06f, toeZ), toeZ};
            offArmStyle = skUp * 0.44f - skFwd * 0.22f;
            break;
        case GRAB_ROCKET:
            grabLead = true;
            grabTrail = true;
            leadDeckPt  = {DECK_NOSE_X - 0.03f, deckTopY(DECK_NOSE_X - 0.03f,  0.055f * chestSign),  0.055f * chestSign};
            trailDeckPt = {DECK_NOSE_X - 0.03f, deckTopY(DECK_NOSE_X - 0.03f, -0.055f * chestSign), -0.055f * chestSign};
            break;
        case GRAB_SEATBELT:
            grabLead = true;
            leadDeckPt = {-0.34f, deckTopY(-0.34f, toeZ * 0.5f), toeZ * 0.5f};
            offArmStyle = skUp * 0.36f - skFwd * 0.24f;
            break;
        case GRAB_CHRIST_AIR:
            grabLead = true;
            leadDeckPt = {0.0f, deckTopY(0.0f, 0.0f), 0.0f};
            break;
        case GRAB_SUPERDUDE:
            grabLead = true;
            grabTrail = true;
            leadDeckPt  = {0.22f, deckTopY(0.22f,  toeZ),  toeZ};
            trailDeckPt = {0.22f, deckTopY(0.22f,  heelZ), heelZ};
            break;
        case GRAB_ONE_FOOT:
            grabLead = true;
            leadDeckPt = {0.08f, deckTopY(0.08f, toeZ), toeZ};
            offArmStyle = skUp * 0.36f - skFwd * 0.26f;
            break;
        case GRAB_NO_FOOT:
            grabLead = true;
            grabTrail = true;
            leadDeckPt  = { 0.15f, deckTopY( 0.15f, toeZ), toeZ};
            trailDeckPt = {-0.15f, deckTopY(-0.15f, toeZ), toeZ};
            break;
        default: break;
        }
    }

    bool grabL = goofy ? grabTrail : grabLead;
    bool grabR = goofy ? grabLead  : grabTrail;
    Vec3 deckPtL = renderBoardMat.transformPoint(goofy ? trailDeckPt : leadDeckPt);
    Vec3 deckPtR = renderBoardMat.transformPoint(goofy ? leadDeckPt  : trailDeckPt);

    Vec3 wristL = freeWristL;
    Vec3 wristR = freeWristR;

    if (gb > 0.01f) {
        if (s.grab == GRAB_CHRIST_AIR) {
            Vec3 tPoseL = shoL - torsoRgt * 0.50f + skUp * 0.04f;
            Vec3 tPoseR = shoR + torsoRgt * 0.50f + skUp * 0.04f;
            wristL = freeWristL.lerp(grabL ? (deckPtL + torsoRgt * 0.05f) : tPoseL, gb);
            wristR = freeWristR.lerp(grabR ? (deckPtR - torsoRgt * 0.05f) : tPoseR, gb);
        } else {
            if (grabL) {
                Vec3 outDir = safeNorm(shoL - deckPtL, skUp);
                wristL = freeWristL.lerp(deckPtL + outDir * 0.068f, gb);
            } else {
                wristL = freeWristL.lerp(shoL - torsoRgt * 0.38f + offArmStyle, gb);
            }
            if (grabR) {
                Vec3 outDir = safeNorm(shoR - deckPtR, skUp);
                wristR = freeWristR.lerp(deckPtR + outDir * 0.068f, gb);
            } else {
                wristR = freeWristR.lerp(shoR + torsoRgt * 0.38f + offArmStyle, gb);
            }
        }
    }

    // Solve 2-Bone Arm IK with natural elbow pole hints (sleek rear-tuck poles during Speed Tuck!)
    Vec3 elbPoleL = safeNorm(-torsoFwd * 0.70f - torsoRgt * 0.65f - skUp * 0.25f, -torsoFwd);
    Vec3 elbPoleR = safeNorm(-torsoFwd * 0.70f + torsoRgt * 0.65f - skUp * 0.25f, -torsoFwd);
    if (tuck > 0.01f) {
        Vec3 tuckElbL = safeNorm(-torsoFwd * 0.85f - torsoRgt * 0.38f + skUp * 0.25f, -torsoFwd);
        Vec3 tuckElbR = safeNorm(-torsoFwd * 0.85f + torsoRgt * 0.38f + skUp * 0.25f, -torsoFwd);
        elbPoleL = safeNorm(elbPoleL.lerp(tuckElbL, tuck), tuckElbL);
        elbPoleR = safeNorm(elbPoleR.lerp(tuckElbR, tuck), tuckElbR);
    }
    IKResult armL = solveTwoBoneIK(shoL, wristL, UARM_LEN, FARM_LEN, elbPoleL);
    IKResult armR = solveTwoBoneIK(shoR, wristR, UARM_LEN, FARM_LEN, elbPoleR);

    auto buildHandMat = [&](const Vec3& elb, const Vec3& wrist, bool isGrabbing,
                            const Vec3& grabWorldPt, bool isRight) -> Mat4 {
        Vec3 yAx = safeNorm(wrist - elb, -skUp);
        Vec3 dorsalHint = isRight ? torsoRgt : -torsoRgt;
        if (tuck > 0.1f) {
            dorsalHint = safeNorm(dorsalHint.lerp(-torsoFwd, tuck * 0.75f), -torsoFwd);
        }
        if (isGrabbing && gb > 0.2f) {
            Vec3 toBoard = renderBoardMat.transformPoint({0, 0, 0}) - grabWorldPt;
            Vec3 palmIn = safeNorm(toBoard, -torsoFwd);
            Vec3 toGrab = grabWorldPt - wrist;
            if (toGrab.len2() > 1e-5f) yAx = safeNorm(yAx.lerp(toGrab.normalized(), gb), yAx);
            dorsalHint = safeNorm(dorsalHint.lerp(-palmIn, gb), dorsalHint);
        }
        return frameFromFwdUp(dorsalHint, yAx, wrist);
    };

    Mat4 handMatL = buildHandMat(armL.mid, armL.end, grabL, deckPtL, false);
    Mat4 handMatR = buildHandMat(armR.mid, armR.end, grabR, deckPtR, true);

    drawSkaterBody(pelvisPos, chestPos, torsoFwd, torsoUp, torsoRgt,
                   headPos, headFwd, headUp,
                   hipL, legL.mid, legL.end, shoeMatL,
                   hipR, legR.mid, legR.end, shoeMatR,
                   shoL, armL.mid, armL.end, handMatL,
                   shoR, armR.mid, armR.end, handMatR);
}

// ============================================================================
//  Public Entry Point (Zero Heap Allocations!)
// ============================================================================

void SkaterModel::collectDrawItems(const SkaterRenderState& s,
                                   const MaterialLibrary& mats,
                                   std::vector<DrawItem>& outItems) const {
    if (!mInitialized) return;

    // 1. Session Marker Beacon (if placed anywhere in Port Carverton)
    appendMarker(s, mats, outItems);

    // 2. Active 15-Joint Articulated Ragdoll Bail (Hall of Meat) + Loose Tumbling Skateboard
    if (s.ragdoll.active) {
        Mat4 looseM = isMatrixValid(s.looseBoardMatrix) ? s.looseBoardMatrix : s.boardMatrix;
        if (isMatrixValid(looseM)) {
            appendBoard(looseM, s, mats, outItems);
        }
        appendRagdollSkater(s, mats, outItems);
        return;
    }

    // 3. Fallback static 15-joint bail pose if S_BAIL ever enters without active ragdoll joints
    if (s.state == S_BAIL) {
        Mat4 looseM = isMatrixValid(s.looseBoardMatrix) ? s.looseBoardMatrix : s.boardMatrix;
        if (isMatrixValid(looseM)) {
            appendBoard(looseM, s, mats, outItems);
        }
        SkaterRenderState fallback = s;
        fallback.ragdoll.active = true;
        Vec3 f = fwdFromYaw(s.yaw), r = rightFromYaw(s.yaw);
        Vec3 c = s.pos + Vec3(0.0f, 0.22f, 0.0f);
        Vec3 tUp = safeNorm(f + Vec3(0.0f, 0.22f, 0.0f), f);
        Vec3 tFwd = safeNorm(tUp.cross(r), Vec3(0, 1, 0));
        fallback.ragdoll.pelvisFwd = tFwd;
        fallback.ragdoll.pelvisUp  = tUp;
        fallback.ragdoll.torsoFwd  = tFwd;
        fallback.ragdoll.torsoUp   = tUp;
        fallback.ragdoll.headFwd   = tFwd;
        fallback.ragdoll.joints[RJ_PELVIS]     = c;
        fallback.ragdoll.joints[RJ_SPINE]      = c + f * 0.24f + Vec3(0, 0.06f, 0);
        fallback.ragdoll.joints[RJ_CHEST]      = c + f * 0.46f + Vec3(0, 0.11f, 0);
        fallback.ragdoll.joints[RJ_NECK]       = c + f * 0.56f + Vec3(0, 0.15f, 0);
        fallback.ragdoll.joints[RJ_HEAD]       = c + f * 0.65f + Vec3(0, 0.18f, 0);
        fallback.ragdoll.joints[RJ_SHOULDER_L] = c + f * 0.42f - r * 0.19f + Vec3(0, 0.12f, 0);
        fallback.ragdoll.joints[RJ_SHOULDER_R] = c + f * 0.42f + r * 0.19f + Vec3(0, 0.12f, 0);
        fallback.ragdoll.joints[RJ_ELBOW_L]    = c + f * 0.56f - r * 0.42f + Vec3(0, 0.09f, 0);
        fallback.ragdoll.joints[RJ_ELBOW_R]    = c + f * 0.56f + r * 0.42f + Vec3(0, 0.09f, 0);
        fallback.ragdoll.joints[RJ_HAND_L]     = c + f * 0.72f - r * 0.56f + Vec3(0, 0.04f, 0);
        fallback.ragdoll.joints[RJ_HAND_R]     = c + f * 0.72f + r * 0.56f + Vec3(0, 0.04f, 0);
        fallback.ragdoll.joints[RJ_KNEE_L]     = c - f * 0.36f - r * 0.16f + Vec3(0, 0.09f, 0);
        fallback.ragdoll.joints[RJ_KNEE_R]     = c - f * 0.34f + r * 0.18f + Vec3(0, 0.08f, 0);
        fallback.ragdoll.joints[RJ_FOOT_L]     = c - f * 0.74f - r * 0.24f + Vec3(0, 0.04f, 0);
        fallback.ragdoll.joints[RJ_FOOT_R]     = c - f * 0.72f + r * 0.26f + Vec3(0, 0.04f, 0);
        appendRagdollSkater(fallback, mats, outItems);
        return;
    }

    // 4. Live Articulated Skate 3 Skater + Skateboard
    appendAnimatedSkater(s, mats, outItems);
}
