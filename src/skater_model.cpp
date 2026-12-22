// V4 Continuous 22-Bone CPU-Skinned 3D Character, Sculpted Face (MAT_SKATER_FACE),
// Dynamic Board Flex/Wear & Bushing Squish, Analytical 2-Bone IK,
// Board-in-Hand Walking Carry, Sprint Under-Arm Tuck, On-Foot Jump Tuck,
// Running/Mid-Air Caveman Throw-Down, Clean Fakie/Ramp Rollback Posture,
// Wallride/Skitch/Push/Carve/Speed-Tuck/Trick/Grab/Grind/Lip Animations,
// 15-Joint XPBD Ragdoll Skinning, Lightweight AI Skater LOD Rig & Session Marker.
#include "skater_model.h"
#include "model_asset.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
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
static constexpr float THIGH_LEN     =  0.43f;  // Hip -> knee
static constexpr float SHIN_LEN      =  0.42f;  // Knee -> ankle
static constexpr float UARM_LEN      =  0.29f;  // Shoulder -> elbow
static constexpr float FARM_LEN      =  0.26f;  // Elbow -> wrist
static constexpr float ANKLE_HEIGHT  =  0.085f; // Sole bottom -> ankle joint Y
static constexpr float ANKLE_X_OFF   = -0.032f; // Ankle offset behind shoe center

// ---- 22 Anatomical Bones ----
enum SkaterBone : int {
    BONE_PELVIS = 0,
    BONE_SPINE,
    BONE_CHEST,
    BONE_NECK,
    BONE_HEAD,
    BONE_CLAVICLE_L,
    BONE_CLAVICLE_R,
    BONE_UPPER_ARM_L,
    BONE_UPPER_ARM_R,
    BONE_FOREARM_L,
    BONE_FOREARM_R,
    BONE_HAND_L,
    BONE_HAND_R,
    BONE_THIGH_L,
    BONE_THIGH_R,
    BONE_SHIN_L,
    BONE_SHIN_R,
    BONE_FOOT_L,
    BONE_FOOT_R,
    BONE_HOOD_TAIL,
    BONE_BACKPACK,
    BONE_DRAWSTRING,
    BONE_TOTAL = 22
};
static_assert(BONE_TOTAL == SkaterModel::BONE_COUNT, "Bone count mismatch");

// ---- Bind-Pose Anatomical Landmarks (Character Space: Pelvis = (0,0,0), 45-deg A-Pose) ----
static const Vec3 BIND_PELVIS     { 0.000f,  0.000f,  0.000f};
static const Vec3 BIND_SPINE      { 0.000f,  0.220f,  0.000f};
static const Vec3 BIND_CHEST      { 0.000f,  SPINE_LEN, 0.000f};
static const Vec3 BIND_NECK       { 0.000f,  0.540f,  0.000f};
static const Vec3 BIND_HEAD       { 0.000f,  0.645f,  0.000f};

static const Vec3 BIND_CLAV_L     { 0.000f,  0.425f, -0.075f};
static const Vec3 BIND_CLAV_R     { 0.000f,  0.425f,  0.075f};
static const Vec3 BIND_SHO_L      { 0.000f,  0.415f, -0.195f};
static const Vec3 BIND_SHO_R      { 0.000f,  0.415f,  0.195f};
static const Vec3 BIND_ARM_DIR_L  { 0.000f, -0.70710678f, -0.70710678f};
static const Vec3 BIND_ARM_DIR_R  { 0.000f, -0.70710678f,  0.70710678f};
static const Vec3 BIND_ELB_L      = BIND_SHO_L + BIND_ARM_DIR_L * UARM_LEN;
static const Vec3 BIND_ELB_R      = BIND_SHO_R + BIND_ARM_DIR_R * UARM_LEN;
static const Vec3 BIND_WRIST_L    = BIND_ELB_L + BIND_ARM_DIR_L * FARM_LEN;
static const Vec3 BIND_WRIST_R    = BIND_ELB_R + BIND_ARM_DIR_R * FARM_LEN;

static const Vec3 BIND_HIP_L      { 0.000f, -0.025f, -0.102f};
static const Vec3 BIND_HIP_R      { 0.000f, -0.025f,  0.102f};
static const Vec3 BIND_KNEE_L     { 0.000f, -0.025f - THIGH_LEN, -0.108f};
static const Vec3 BIND_KNEE_R     { 0.000f, -0.025f - THIGH_LEN,  0.108f};
static const Vec3 BIND_ANK_L      { 0.000f, -0.025f - THIGH_LEN - SHIN_LEN, -0.112f};
static const Vec3 BIND_ANK_R      { 0.000f, -0.025f - THIGH_LEN - SHIN_LEN,  0.112f};
static const Vec3 BIND_FOOT_L     {-ANKLE_X_OFF, BIND_ANK_L.y - ANKLE_HEIGHT, BIND_ANK_L.z};
static const Vec3 BIND_FOOT_R     {-ANKLE_X_OFF, BIND_ANK_R.y - ANKLE_HEIGHT, BIND_ANK_R.z};

static const Vec3 BIND_HOOD_TAIL  {-0.075f,  0.445f,  0.000f};
static const Vec3 BIND_BACKPACK   { 0.000f,  0.240f,  0.000f};
static const Vec3 BIND_DRAWSTRING { 0.075f,  0.475f,  0.000f};

// ---- Safe Vector, Frame & IK Helpers ----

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

inline Vec3 clampBoneDist(const Vec3& parent, const Vec3& child, float refLen,
                          float minRatio = 0.80f, float maxRatio = 1.22f) {
    Vec3 d = child - parent;
    float l = d.len();
    if (l < 1e-5f || !std::isfinite(l)) {
        return parent + Vec3(0.0f, -refLen, 0.0f);
    }
    float cl = clampf(l, refLen * minRatio, refLen * maxRatio);
    return parent + d * (cl / l);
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

// Build right-handed orthonormal frame from primary up (+Y) & forward (+X) hint (det = +1)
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
    float blend = smoothstep(0.012f, 0.075f, bendMag);
    if (blend > 1e-4f && bendMag > 1e-5f) {
        Vec3 planeDir = (bendVec / bendMag) * bendSign;
        Vec3 mixed = fallbackFwd.lerp(planeDir, blend);
        if (mixed.len2() > 1e-5f) return mixed.normalized();
        return planeDir;
    }
    return safeNorm(fallbackFwd, Vec3(1.0f, 0.0f, 0.0f));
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

// ---- Compute Exact 22-Bone Bind Pose Matrices (Shared by Mesh Builders & InvBind!) ----
void computeBindPose(Mat4 outBind[BONE_TOTAL]) {
    const Vec3 fwd(1.0f, 0.0f, 0.0f);
    const Vec3 up(0.0f, 1.0f, 0.0f);
    const Vec3 rgt(0.0f, 0.0f, 1.0f);

    outBind[BONE_PELVIS]     = Mat4::fromBasis(fwd, up, rgt, BIND_PELVIS);
    outBind[BONE_SPINE]      = Mat4::fromBasis(fwd, up, rgt, BIND_SPINE);
    outBind[BONE_CHEST]      = Mat4::fromBasis(fwd, up, rgt, BIND_CHEST);
    outBind[BONE_NECK]       = Mat4::fromBasis(fwd, up, rgt, BIND_NECK);
    outBind[BONE_HEAD]       = Mat4::fromBasis(fwd, up, rgt, BIND_HEAD);

    outBind[BONE_CLAVICLE_L] = frameFromFwdUp(fwd, safeNorm(BIND_SHO_L - BIND_CLAV_L, -rgt), BIND_CLAV_L);
    outBind[BONE_CLAVICLE_R] = frameFromFwdUp(fwd, safeNorm(BIND_SHO_R - BIND_CLAV_R,  rgt), BIND_CLAV_R);

    outBind[BONE_UPPER_ARM_L] = frameFromFwdUp(fwd, BIND_ARM_DIR_L, BIND_SHO_L);
    outBind[BONE_UPPER_ARM_R] = frameFromFwdUp(fwd, BIND_ARM_DIR_R, BIND_SHO_R);
    outBind[BONE_FOREARM_L]   = frameFromFwdUp(fwd, BIND_ARM_DIR_L, BIND_ELB_L);
    outBind[BONE_FOREARM_R]   = frameFromFwdUp(fwd, BIND_ARM_DIR_R, BIND_ELB_R);

    // Hands in A-pose: dorsal (+X) faces up-outward (-rgt / +rgt perp to arm), thumbs point forward (+X)!
    outBind[BONE_HAND_L]      = frameFromFwdUp(-rgt, BIND_ARM_DIR_L, BIND_WRIST_L);
    outBind[BONE_HAND_R]      = frameFromFwdUp( rgt, BIND_ARM_DIR_R, BIND_WRIST_R);

    outBind[BONE_THIGH_L]     = frameFromFwdUp(fwd, safeNorm(BIND_KNEE_L - BIND_HIP_L, -up), BIND_HIP_L);
    outBind[BONE_THIGH_R]     = frameFromFwdUp(fwd, safeNorm(BIND_KNEE_R - BIND_HIP_R, -up), BIND_HIP_R);
    outBind[BONE_SHIN_L]      = frameFromFwdUp(fwd, safeNorm(BIND_ANK_L - BIND_KNEE_L, -up), BIND_KNEE_L);
    outBind[BONE_SHIN_R]      = frameFromFwdUp(fwd, safeNorm(BIND_ANK_R - BIND_KNEE_R, -up), BIND_KNEE_R);

    outBind[BONE_FOOT_L]      = Mat4::fromBasis(fwd, up, rgt, BIND_FOOT_L);
    outBind[BONE_FOOT_R]      = Mat4::fromBasis(fwd, up, rgt, BIND_FOOT_R);

    outBind[BONE_HOOD_TAIL]   = Mat4::fromBasis(fwd, up, rgt, BIND_HOOD_TAIL);
    outBind[BONE_BACKPACK]    = Mat4::fromBasis(fwd, up, rgt, BIND_BACKPACK);
    outBind[BONE_DRAWSTRING]  = Mat4::fromBasis(fwd, up, rgt, BIND_DRAWSTRING);
}

// ---- Parametric Concave Popsicle Deck Surface (shared by mesh, flex & IK!) ----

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

// Parabolic maple deck flex: pinned at truck mounts (|x| == TRUCK_X), bows cleanly in center
inline float deckFlexDy(float x, float flexAmt) {
    float ax = std::fabs(x);
    if (ax <= TRUCK_X) {
        float c = std::cos((ax / TRUCK_X) * (PI * 0.5f));
        return flexAmt * 0.015f * c;
    }
    float tipT = clampf((ax - TRUCK_X) / (DECK_NOSE_X - TRUCK_X), 0.0f, 1.0f);
    return -flexAmt * 0.0055f * tipT * tipT;
}

inline float deckFlexSlope(float x, float flexAmt) {
    const float eps = 0.008f;
    return (deckFlexDy(x + eps, flexAmt) - deckFlexDy(x - eps, flexAmt)) / (2.0f * eps);
}

// ============================================================================
//  Self-Contained Rigid & Skinned Mesh Builders (Zero Dependency on geom.h)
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
            Vec3 fn = e1.cross(e2);
            verts[i0].norm += fn;
            verts[i1].norm += fn;
            verts[i2].norm += fn;
        }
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

    struct LoftRing {
        Vec3 center{0, 0, 0};
        Vec3 axisU{1, 0, 0};
        Vec3 axisV{0, 0, -1}; // cross(+X, -Z) = +Y!
        float rx = 0.1f;
        float rz = 0.1f;
        float vCoord = 0.0f;
        float ao = 1.0f;
        Vec3 rgb{1.0f, 1.0f, 1.0f};
        float rippleAmp = 0.0f;
        float rippleFreq = 4.0f;
        float ripplePhase = 0.0f;
        float frontBias = 0.0f;
        float backBias = 0.0f;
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

        if (capStart) {
            const LoftRing& rg = rings.front();
            Vec3 capN = rg.axisV.cross(rg.axisU).normalized();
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
            Vec3 capN = rg.axisU.cross(rg.axisV).normalized();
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

    struct LathePt {
        float r;
        float h;
        float vCoord;
        float ao;
        Vec3 rgb{1.0f, 1.0f, 1.0f};
    };

    void addLathe(const Vec3& origin, const Vec3& axisU, const Vec3& axisV, const Vec3& axis,
                  const std::vector<LathePt>& prof, int segs, float uRepeat = 1.0f) {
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
        recomputeSmoothNormals(baseV, verts.size(), (int)prof.size(), stride);
    }

    void addCylinder(const Vec3& a, const Vec3& b, float r0, float r1, int segs,
                     bool capA = true, bool capB = true,
                     const Vec3& rgb = {1.0f, 1.0f, 1.0f}, float ao0 = 1.0f, float ao1 = 1.0f) {
        Vec3 ax = b - a;
        float len = ax.len();
        if (len < 1e-5f) return;
        ax = ax / len;
        Vec3 ref = (std::fabs(ax.y) < 0.9f) ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f);
        Vec3 u = ref.cross(ax).normalized();
        Vec3 v = ax.cross(u).normalized();
        LoftRing lo0, lo1;
        lo0.center = a; lo0.axisU = u; lo0.axisV = v; lo0.rx = r0; lo0.rz = r0; lo0.vCoord = 0.0f; lo0.ao = ao0; lo0.rgb = rgb;
        lo1.center = b; lo1.axisU = u; lo1.axisV = v; lo1.rx = r1; lo1.rz = r1; lo1.vCoord = 1.0f; lo1.ao = ao1; lo1.rgb = rgb;
        addLoft({lo0, lo1}, segs, capA, capB);
    }

    void addEllipsoid(const Vec3& center, const Vec3& radii, int slices, int stacks,
                      const Vec3& rgb = {1.0f, 1.0f, 1.0f}, float aoTop = 1.0f, float aoBot = 0.85f) {
        std::vector<LoftRing> rings;
        rings.reserve((size_t)stacks + 1);
        for (int i = 0; i <= stacks; i++) {
            float t = (float)i / (float)stacks;
            float phi = (t - 0.5f) * PI;
            float cp = std::cos(phi), sp = std::sin(phi);
            LoftRing rg;
            rg.center = center + Vec3(0.0f, sp * radii.y, 0.0f);
            rg.axisU = {1.0f, 0.0f, 0.0f};
            rg.axisV = {0.0f, 0.0f, -1.0f};
            rg.rx = std::max(0.0004f, cp * radii.x);
            rg.rz = std::max(0.0004f, cp * radii.z);
            rg.vCoord = t;
            rg.ao = lerpf(aoBot, aoTop, t);
            rg.rgb = rgb;
            rings.push_back(rg);
        }
        addLoft(rings, slices, false, false);
    }

    void addBevelBox(const Vec3& center, const Vec3& halfExt, float bevel,
                     const Vec3& rgb = {1.0f, 1.0f, 1.0f}, float ao = 1.0f,
                     const Mat4& xform = Mat4::identity()) {
        float b = std::min(bevel, std::min(halfExt.x, std::min(halfExt.y, halfExt.z)) * 0.45f);
        float ix = halfExt.x - b;
        float iy = halfExt.y - b;
        float iz = halfExt.z - b;

        auto xpt = [&](const Vec3& p) { return xform.transformPoint(center + p); };
        auto xnr = [&](const Vec3& n) { return xform.transformDir(n).normalized(); };

        auto faceQuad = [&](const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3,
                            const Vec3& n, float faceAO) {
            addOrientedQuad(xpt(p0), xpt(p1), xpt(p2), xpt(p3), xnr(n),
                            {0, 0}, {1, 0}, {1, 1}, {0, 1}, rgb, ao * faceAO);
        };

        faceQuad({ halfExt.x, -iy, -iz}, { halfExt.x,  iy, -iz}, { halfExt.x,  iy,  iz}, { halfExt.x, -iy,  iz}, { 1, 0, 0}, 1.0f);
        faceQuad({-halfExt.x, -iy,  iz}, {-halfExt.x,  iy,  iz}, {-halfExt.x,  iy, -iz}, {-halfExt.x, -iy, -iz}, {-1, 0, 0}, 0.96f);
        faceQuad({-ix,  halfExt.y, -iz}, {-ix,  halfExt.y,  iz}, { ix,  halfExt.y,  iz}, { ix,  halfExt.y, -iz}, { 0, 1, 0}, 1.0f);
        faceQuad({-ix, -halfExt.y,  iz}, {-ix, -halfExt.y, -iz}, { ix, -halfExt.y, -iz}, { ix, -halfExt.y,  iz}, { 0,-1, 0}, 0.88f);
        faceQuad({-ix, -iy,  halfExt.z}, { ix, -iy,  halfExt.z}, { ix,  iy,  halfExt.z}, {-ix,  iy,  halfExt.z}, { 0, 0, 1}, 0.98f);
        faceQuad({ ix, -iy, -halfExt.z}, {-ix, -iy, -halfExt.z}, {-ix,  iy, -halfExt.z}, { ix,  iy, -halfExt.z}, { 0, 0,-1}, 0.95f);

        if (b > 1e-5f) {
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

    void addTubePath(const std::vector<Vec3>& pts, const std::vector<float>& radii,
                     int segs, bool capEnds = true,
                     const Vec3& rgb = {1.0f, 1.0f, 1.0f}, float ao = 1.0f,
                     float rxScale = 1.0f, float rzScale = 1.0f) {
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
            Vec3 v = tang.cross(u).normalized();
            prevU = u;

            LoftRing rg;
            rg.center = pts[i];
            rg.axisU = u;
            rg.axisV = v;
            float r = (i < radii.size()) ? radii[i] : radii.back();
            rg.rx = r * rxScale;
            rg.rz = r * rzScale;
            rg.vCoord = (float)i / (float)(pts.size() - 1);
            rg.ao = ao;
            rg.rgb = rgb;
            rings.push_back(rg);
        }
        addLoft(rings, segs, capEnds, capEnds);
    }

    // Append another LocalMeshBuilder transformed by xform (great for AI LOD composite rigs!)
    void appendTransformed(const LocalMeshBuilder& src, const Mat4& xform,
                           const Vec3& colorMul = {1.0f, 1.0f, 1.0f}) {
        unsigned base = (unsigned)verts.size();
        float nMat[9];
        xform.normalMat3(nMat);
        for (const Vertex& sv : src.verts) {
            Vertex v = sv;
            v.pos = xform.transformPoint(sv.pos);
            Vec3 tn(
                nMat[0] * sv.norm.x + nMat[3] * sv.norm.y + nMat[6] * sv.norm.z,
                nMat[1] * sv.norm.x + nMat[4] * sv.norm.y + nMat[7] * sv.norm.z,
                nMat[2] * sv.norm.x + nMat[5] * sv.norm.y + nMat[8] * sv.norm.z
            );
            v.norm = safeNorm(tn, Vec3(0.0f, 1.0f, 0.0f));
            v.col = Vec4(sv.col.x * colorMul.x, sv.col.y * colorMul.y, sv.col.z * colorMul.z, sv.col.w);
            verts.push_back(v);
        }
        for (unsigned id : src.idx) {
            idx.push_back(base + id);
        }
    }

    Mesh upload(int* outTris = nullptr, bool dynamic = false) {
        computeTangents();
        Mesh m;
        m.upload(verts, idx, dynamic);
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
    MKEY_FACE_SKIN,
    MKEY_TRIM,
    MKEY_BELT,
    MKEY_PACK_BODY,
    MKEY_PACK_STRAP,
    MKEY_SHOE_UPPER,
    MKEY_SHOE_FOXING,
    MKEY_SHOE_SOLE,
    MKEY_SHOE_LACES,
    MKEY_HAIR,
    MKEY_CAP_CROWN,
    MKEY_CAP_BRIM,
    MKEY_MARKER_BASE,
    MKEY_MARKER_GLOW,
    MKEY_AI_BOARD,
    MKEY_AI_DETAILS
};

inline uint32_t makeSortKey(const Material& m, SkaterMatBucket bucket) {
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
    m.ormTex = 0;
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
//  1. Pro Skateboard Mesh Builders (Dynamic Flex + Boardslide Wear Ready)
// ============================================================================

void buildDeckGeometry(LocalMeshBuilder& outGripMb,
                       LocalMeshBuilder& outPlyMb,
                       LocalMeshBuilder& outBottomMb,
                       Mesh& outBolts, int& trisAcc) {
    std::vector<float> xs;
    xs.reserve(27);
    const int kTailN = 6;
    const int kMidN  = 10;
    const int kNoseN = 6;
    for (int i = 0; i < kTailN; i++) {
        float t = (float)i / (float)kTailN;
        float e = 1.0f - std::cos(t * PI * 0.5f);
        xs.push_back(lerpf(DECK_TAIL_X + 0.004f, -0.225f, e));
    }
    for (int i = 0; i <= kMidN; i++) {
        float t = (float)i / (float)kMidN;
        xs.push_back(lerpf(-0.225f, 0.230f, t));
    }
    for (int i = 1; i <= kNoseN; i++) {
        float t = (float)i / (float)kNoseN;
        float e = std::sin(t * PI * 0.5f);
        xs.push_back(lerpf(0.230f, DECK_NOSE_X - 0.004f, e));
    }

    const int nx = (int)xs.size();
    const int nz = 10;
    const float insetScale = 0.986f;

    // (a) Top Grip-Tape Mesh
    {
        LocalMeshBuilder& mb = outGripMb;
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
                mb.addQuad(a, b, c, d);
            }
        }
        unsigned tailTip = mb.addVert({DECK_TAIL_X + 0.001f, deckTopY(DECK_TAIL_X, 0.0f), 0.0f},
                                      deckTopNormal(DECK_TAIL_X + 0.01f, 0.0f),
                                      {0.0f, 0.35f}, {1, 1, 1}, 0.90f);
        for (int iz = 0; iz < nz; iz++) mb.addTri(tailTip, (unsigned)(iz + 1), (unsigned)iz);
        unsigned noseTip = mb.addVert({DECK_NOSE_X - 0.001f, deckTopY(DECK_NOSE_X, 0.0f), 0.0f},
                                      deckTopNormal(DECK_NOSE_X - 0.01f, 0.0f),
                                      {2.2f, 0.35f}, {1, 1, 1}, 0.90f);
        unsigned lastRow = (unsigned)((nx - 1) * stride);
        for (int iz = 0; iz < nz; iz++) mb.addTri(noseTip, lastRow + (unsigned)iz, lastRow + (unsigned)(iz + 1));
        mb.recomputeSmoothNormals(0, mb.verts.size());
        mb.computeTangents();
    }

    // (b) Bottom Pro Graphic Mesh
    {
        LocalMeshBuilder& mb = outBottomMb;
        for (int ix = 0; ix < nx; ix++) {
            float x = xs[ix];
            float hw = deckHalfWidth(x) * insetScale;
            for (int iz = 0; iz <= nz; iz++) {
                float tz = (float)iz / (float)nz;
                float z = lerpf(-hw, hw, tz);
                Vec3 pos(x, deckBotY(x, z), z);
                Vec3 n = -deckTopNormal(x, z);
                Vec2 uv(0.5f - (z / DECK_HALF_W) * 0.5f,
                        (x - DECK_TAIL_X) / (DECK_NOSE_X - DECK_TAIL_X));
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
                mb.addQuad(a, d, c, b);
            }
        }
        unsigned tailTip = mb.addVert({DECK_TAIL_X + 0.001f, deckBotY(DECK_TAIL_X, 0.0f), 0.0f},
                                      -deckTopNormal(DECK_TAIL_X + 0.01f, 0.0f),
                                      {0.5f, 0.0f}, {1, 1, 1}, 0.90f);
        for (int iz = 0; iz < nz; iz++) mb.addTri(tailTip, (unsigned)iz, (unsigned)(iz + 1));
        unsigned noseTip = mb.addVert({DECK_NOSE_X - 0.001f, deckBotY(DECK_NOSE_X, 0.0f), 0.0f},
                                      -deckTopNormal(DECK_NOSE_X - 0.01f, 0.0f),
                                      {0.5f, 1.0f}, {1, 1, 1}, 0.90f);
        unsigned lastRow = (unsigned)((nx - 1) * stride);
        for (int iz = 0; iz < nz; iz++) mb.addTri(noseTip, lastRow + (unsigned)(iz + 1), lastRow + (unsigned)iz);
        mb.recomputeSmoothNormals(0, mb.verts.size());
        mb.computeTangents();
    }

    // (c) 7-Ply Laminated Stained Maple Beveled Perimeter Rim
    {
        std::vector<Vec2> loop;
        loop.reserve(72);
        for (int ix = 0; ix < nx; ix++) loop.push_back({xs[ix], deckHalfWidth(xs[ix])});
        loop.push_back({DECK_NOSE_X, 0.0f});
        for (int ix = nx - 1; ix >= 0; ix--) loop.push_back({xs[ix], -deckHalfWidth(xs[ix])});
        loop.push_back({DECK_TAIL_X, 0.0f});

        const int nP = (int)loop.size();
        struct RimLevel { float s; float yFrac; float v; float ao; };
        const RimLevel levels[4] = {
            {insetScale, -0.50f, 0.00f, 0.84f},
            {1.000f,     -0.28f, 0.25f, 0.95f},
            {1.000f,      0.28f, 0.75f, 1.00f},
            {insetScale,  0.50f, 1.00f, 0.92f}
        };

        LocalMeshBuilder& mb = outPlyMb;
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
                Vec2 prev = loop[(i - 1 + nP) % nP];
                Vec2 next = loop[(i + 1) % nP];
                Vec2 tang = (next - prev).normalized();
                Vec3 outN = Vec3(-tang.y, levels[lv].yFrac * 0.45f, tang.x).normalized();
                mb.addVert(pos, outN, {arc[i] * 2.2f, levels[lv].v}, {1, 1, 1}, levels[lv].ao);
            }
        }

        int stride = nP + 1;
        for (int lv = 0; lv < 3; lv++) {
            unsigned r0 = (unsigned)(lv * stride);
            unsigned r1 = (unsigned)((lv + 1) * stride);
            for (int i = 0; i < nP; i++) {
                mb.addQuad(r0 + (unsigned)i, r0 + (unsigned)(i + 1),
                           r1 + (unsigned)(i + 1), r1 + (unsigned)i);
            }
        }
        mb.recomputeSmoothNormals(0, mb.verts.size(), 4, stride);
        mb.computeTangents();
    }

    // (d) 8 Countersunk Phillips Hardware Bolts (Front 2 gold-tinted nose markers)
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
                    Vec3 u = (Vec3(0.0f, 0.0f, 1.0f) - n * n.z).normalized();
                    Vec3 v = n.cross(u).normalized();
                    bool noseMarker = (ti == 0 && bx == 0);
                    Vec3 col = noseMarker ? Vec3(1.0f, 0.80f, 0.28f) : Vec3(0.86f, 0.88f, 0.92f);
                    std::vector<LocalMeshBuilder::LathePt> prof = {
                        {0.0048f, -0.0004f, 0.0f, 0.74f, col},
                        {0.0046f,  0.0014f, 0.6f, 0.96f, col},
                        {0.0004f,  0.0012f, 1.0f, 0.60f, col * 0.55f}
                    };
                    mb.addLathe({x, y, z}, u, v, n, prof, 6);
                }
            }
        }
        int t = 0;
        outBolts = mb.upload(&t);
        trisAcc += t;
    }
}

void buildTruckMeshes(Mesh& outBase, Mesh& outBushing, Mesh& outHanger, int& trisAcc) {
    // (a) Static Truck Baseplate + 4 Locknuts + Pivot Cup + Kingpin + Washers
    {
        LocalMeshBuilder mb;
        mb.addBevelBox({0.0f, -0.0105f, 0.0f}, {0.036f, 0.0048f, 0.028f}, 0.0018f,
                       {0.92f, 0.93f, 0.96f}, 0.95f);
        const float dx[2] = {0.027f, -0.027f};
        const float dz[2] = {-0.021f, 0.021f};
        for (int i = 0; i < 2; i++) {
            for (int j = 0; j < 2; j++) {
                mb.addCylinder({dx[i], -0.015f, dz[j]}, {dx[i], -0.0205f, dz[j]},
                               0.0042f, 0.0040f, 6, false, true, {0.75f, 0.77f, 0.80f}, 0.78f, 0.92f);
            }
        }
        mb.addCylinder({0.022f, -0.014f, 0.0f}, {0.027f, -0.031f, 0.0f},
                       0.0105f, 0.0085f, 8, false, true, {0.86f, 0.88f, 0.92f}, 0.75f, 0.90f);
        mb.addCylinder({0.026f, -0.028f, 0.0f}, {0.028f, -0.033f, 0.0f},
                       0.0068f, 0.0062f, 8, false, true, {0.18f, 0.18f, 0.20f}, 0.65f, 0.80f);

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

    // (b) Colored Polyurethane Bottom Barrel & Top Cone Bushings (squished around kingpin center!)
    {
        LocalMeshBuilder mb;
        Vec3 kpBase(-0.005f, -0.014f, 0.0f);
        Vec3 kpDir = Vec3(-0.34f, -0.94f, 0.0f).normalized();
        Vec3 b0 = kpBase + kpDir * 0.0068f;
        Vec3 b1 = kpBase + kpDir * 0.0175f;
        mb.addCylinder(b0, b1, 0.0124f, 0.0120f, 10, true, true, {1.0f, 1.0f, 1.0f}, 0.82f, 0.95f);
        Vec3 c0 = kpBase + kpDir * 0.0225f;
        Vec3 c1 = kpBase + kpDir * 0.0320f;
        mb.addCylinder(c0, c1, 0.0120f, 0.0094f, 10, true, true, {1.0f, 1.0f, 1.0f}, 0.92f, 0.98f);
        int t = 0;
        outBushing = mb.upload(&t);
        trisAcc += t * 2;
    }

    // (c) Dynamic Tapered Wing Hanger + Pivot Pin + Full Axle + Hex Locknuts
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
            rg.axisV = {0.0f, 1.0f, 0.0f};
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
    const float hw = WHEEL_WIDTH * 0.5f;
    const float R  = WHEEL_RADIUS;

    {
        LocalMeshBuilder mb;
        std::vector<LocalMeshBuilder::LathePt> prof = {
            {0.0108f, -hw * 0.62f, 0.02f, 0.55f},
            {0.0112f, -hw * 0.86f, 0.10f, 0.74f},
            {0.0225f, -hw * 0.98f, 0.20f, 0.98f},
            {R * 0.97f, -hw * 0.74f, 0.30f, 1.00f},
            {R,        -hw * 0.48f, 0.42f, 0.94f},
            {R,         hw * 0.48f, 0.58f, 0.94f},
            {R * 0.97f, hw * 0.74f, 0.70f, 1.00f},
            {0.0225f,   hw * 0.98f, 0.80f, 0.98f},
            {0.0112f,   hw * 0.86f, 0.90f, 0.74f},
            {0.0108f,   hw * 0.62f, 0.98f, 0.55f}
        };
        mb.addLathe({0, 0, 0}, axU, axV, axZ, prof, 14, 1.0f);
        int t = 0;
        outTire = mb.upload(&t);
        trisAcc += t * 4;
    }
    {
        LocalMeshBuilder mb;
        for (int side = -1; side <= 1; side += 2) {
            float z0 = side * (hw * 0.58f);
            float z1 = side * (hw * 0.82f);
            mb.addCylinder({0, 0, std::min(z0, z1)}, {0, 0, std::max(z0, z1)},
                           0.0110f, 0.0110f, 10, true, true, {0.92f, 0.94f, 0.98f}, 0.85f, 0.95f);
        }
        int t = 0;
        outBearingMetal = mb.upload(&t);
        trisAcc += t * 4;
    }
    {
        LocalMeshBuilder mb;
        for (int side = -1; side <= 1; side += 2) {
            float z0 = side * (hw * 0.64f);
            float z1 = side * (hw * 0.85f);
            mb.addCylinder({0, 0, std::min(z0, z1)}, {0, 0, std::max(z0, z1)},
                           0.0094f, 0.0094f, 10, true, true, {1.0f, 1.0f, 1.0f}, 0.88f, 0.96f);
        }
        int t = 0;
        outBearingShield = mb.upload(&t);
        trisAcc += t * 4;
    }
}

void buildSessionMarker(Mesh& outBase, Mesh& outGlow) {
    {
        LocalMeshBuilder mb;
        mb.addCylinder({0, 0.002f, 0}, {0, 0.032f, 0}, 0.14f, 0.10f, 16, true, true,
                       {0.22f, 0.24f, 0.28f}, 0.78f, 0.94f);
        mb.addCylinder({0, 0.025f, 0}, {0, 1.06f, 0}, 0.017f, 0.013f, 10, false, true,
                       {0.16f, 0.18f, 0.22f}, 0.85f, 0.96f);
        outBase = mb.upload();
    }
    {
        LocalMeshBuilder mb;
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
        mb.addEllipsoid({0.0f, 1.08f, 0.0f}, {0.036f, 0.036f, 0.036f}, 12, 8);
        mb.addBevelBox({0.14f, 0.94f, 0.0f}, {0.13f, 0.062f, 0.010f}, 0.004f);
        mb.addOrientedTri({0.27f, 0.878f,  0.008f}, {0.38f, 0.94f, 0.0f}, {0.27f, 1.002f,  0.008f},
                          {0.3f, 0.0f,  1.0f}, {0, 0}, {1, 0.5f}, {0, 1});
        mb.addOrientedTri({0.27f, 1.002f, -0.008f}, {0.38f, 0.94f, 0.0f}, {0.27f, 0.878f, -0.008f},
                          {0.3f, 0.0f, -1.0f}, {0, 1}, {1, 0.5f}, {0, 0});
        mb.addOrientedTri({0.27f, 1.002f,  0.008f}, {0.38f, 0.94f, 0.0f}, {0.27f, 1.002f, -0.008f},
                          {0.3f,  1.0f, 0.0f}, {0, 0}, {1, 0.5f}, {0, 1});
        mb.addOrientedTri({0.27f, 0.878f, -0.008f}, {0.38f, 0.94f, 0.0f}, {0.27f, 0.878f,  0.008f},
                          {0.3f, -1.0f, 0.0f}, {0, 0}, {1, 0.5f}, {0, 1});
        mb.addCylinder({0, 0.52f, 0}, {0, 0.57f, 0}, 0.024f, 0.024f, 10, true, true);
        outGlow = mb.upload();
    }
}

// ============================================================================
//  4. Unified 22-Bone Skeleton Solver (Shared by Animated, Walk, Handplant,
//     Wallride, Skitching, Ragdoll AND AI Skater LOD Baking!)
// ============================================================================

struct SkeletonInputs {
    Vec3 pelvisPos, spinePos, chestPos, neckPos, headPos;
    Vec3 pelvisFwd, pelvisUp;
    Vec3 torsoFwd, torsoUp, torsoRgt;
    Vec3 headFwd, headUp;
    Vec3 hipL, kneeL, ankL;
    Vec3 hipR, kneeR, ankR;
    Mat4 shoeMatL, shoeMatR;
    Vec3 shoL, elbL, wristL;
    Vec3 shoR, elbR, wristR;
    Mat4 handMatL, handMatR;
    Vec3 elbPoleL, elbPoleR;
    float speed = 0.0f;
    float velY = 0.0f;
    float landingBounce = 0.0f;
    Vec3 travelFwd{1, 0, 0};
};

void build22BoneSkeleton(const SkeletonInputs& in, Mat4 outWorld[BONE_TOTAL]) {
    // 1. Pelvis -> Spine -> Chest -> Neck -> Head
    outWorld[BONE_PELVIS] = frameFromFwdUp(in.pelvisFwd, in.pelvisUp, in.pelvisPos);

    Vec3 spineUp  = safeNorm(in.chestPos - in.pelvisPos, in.torsoUp);
    Vec3 spineFwd = safeNorm(in.pelvisFwd.lerp(in.torsoFwd, 0.52f), in.torsoFwd);
    outWorld[BONE_SPINE] = frameFromFwdUp(spineFwd, spineUp, in.spinePos);

    outWorld[BONE_CHEST] = frameFromFwdUp(in.torsoFwd, in.torsoUp, in.chestPos);
    Vec3 chestFwd = outWorld[BONE_CHEST].transformDir({1, 0, 0}).normalized();
    Vec3 chestUp  = outWorld[BONE_CHEST].transformDir({0, 1, 0}).normalized();
    Vec3 chestRgt = outWorld[BONE_CHEST].transformDir({0, 0, 1}).normalized();

    Vec3 neckUp   = safeNorm(in.headPos - in.chestPos, chestUp);
    Vec3 neckFwd  = safeNorm(chestFwd.lerp(in.headFwd, 0.55f), in.headFwd);
    outWorld[BONE_NECK] = frameFromFwdUp(neckFwd, neckUp, in.neckPos);
    outWorld[BONE_HEAD] = frameFromFwdUp(in.headFwd, in.headUp, in.headPos);

    // 2. Clavicles (dynamically elevate/protract subtly toward shoulder sockets!)
    Vec3 clavOrigL = in.chestPos - chestRgt * 0.075f - chestUp * 0.055f;
    Vec3 clavOrigR = in.chestPos + chestRgt * 0.075f - chestUp * 0.055f;
    outWorld[BONE_CLAVICLE_L] = frameFromFwdUp(chestFwd, safeNorm(in.shoL - clavOrigL, -chestRgt), clavOrigL);
    outWorld[BONE_CLAVICLE_R] = frameFromFwdUp(chestFwd, safeNorm(in.shoR - clavOrigR,  chestRgt), clavOrigR);

    // 3. Arms: Singularity-free anatomical bend-plane orientation (works for Skitch forward reach, Grabs, Ragdoll!)
    auto solveArmBones = [&](const Vec3& sho, const Vec3& elb, const Vec3& wrist,
                             const Vec3& elbPole, const Mat4& handM,
                             int bUarm, int bFarm, int bHand) {
        Vec3 uDir = safeNorm(elb - sho, -chestUp);
        Vec3 fDir = safeNorm(wrist - elb, uDir);
        // Smooth singularity-free fallback: chestFwd normally, blends cleanly toward -elbPole when reaching straight forward!
        float alignFwd = std::fabs(chestFwd.dot(uDir));
        Vec3 antiPole = safeNorm(-elbPole, chestFwd);
        Vec3 fallback = safeNorm(chestFwd.lerp(antiPole, smoothstep(0.55f, 0.92f, alignFwd)), antiPole);
        Vec3 armFwd = computeLimbPlaneFwd(sho, elb, wrist, fallback, -1.0f);

        outWorld[bUarm] = frameFromFwdUp(armFwd, uDir, sho);
        outWorld[bFarm] = frameFromFwdUp(armFwd, fDir, elb);
        outWorld[bHand] = handM;
    };
    solveArmBones(in.shoL, in.elbL, in.wristL, in.elbPoleL, in.handMatL,
                  BONE_UPPER_ARM_L, BONE_FOREARM_L, BONE_HAND_L);
    solveArmBones(in.shoR, in.elbR, in.wristR, in.elbPoleR, in.handMatR,
                  BONE_UPPER_ARM_R, BONE_FOREARM_R, BONE_HAND_R);

    // 4. Legs & Feet
    Vec3 legFwdL = computeLimbPlaneFwd(in.hipL, in.kneeL, in.ankL, in.pelvisFwd, +1.0f);
    Vec3 legFwdR = computeLimbPlaneFwd(in.hipR, in.kneeR, in.ankR, in.pelvisFwd, +1.0f);

    outWorld[BONE_THIGH_L] = frameFromFwdUp(legFwdL, safeNorm(in.kneeL - in.hipL, -in.pelvisUp), in.hipL);
    outWorld[BONE_SHIN_L]  = frameFromFwdUp(legFwdL, safeNorm(in.ankL  - in.kneeL, -in.pelvisUp), in.kneeL);
    outWorld[BONE_FOOT_L]  = in.shoeMatL;

    outWorld[BONE_THIGH_R] = frameFromFwdUp(legFwdR, safeNorm(in.kneeR - in.hipR, -in.pelvisUp), in.hipR);
    outWorld[BONE_SHIN_R]  = frameFromFwdUp(legFwdR, safeNorm(in.ankR  - in.kneeR, -in.pelvisUp), in.kneeR);
    outWorld[BONE_FOOT_R]  = in.shoeMatR;

    // 5. Secondary Motion Bones: Resting Hood Tail, Backpack Inertia & Gravity-Reactive Drawstrings!
    float windLift = clampf(in.speed / 22.0f, 0.0f, 1.0f) * 0.24f
                   + clampf(-in.velY / 10.0f, -0.14f, 0.22f)
                   + in.landingBounce * 0.16f;
    Vec3 hoodOrig = outWorld[BONE_CHEST].transformPoint({-0.075f, -0.035f, 0.0f});
    outWorld[BONE_HOOD_TAIL] = frameFromFwdUp(chestFwd, chestUp, hoodOrig)
                             * Mat4::rotateAxis({0.0f, 0.0f, 1.0f}, windLift);

    Vec3 packOrig = in.pelvisPos.lerp(in.chestPos, 0.50f) - chestUp * (in.landingBounce * 0.015f);
    outWorld[BONE_BACKPACK] = frameFromFwdUp(chestFwd, chestUp, packOrig)
                            * Mat4::rotateAxis({0.0f, 0.0f, 1.0f}, -in.landingBounce * 0.05f);

    Vec3 dsOrig = outWorld[BONE_CHEST].transformPoint({0.075f, -0.005f, 0.0f});
    // Drawstrings hang softly toward world gravity (+Y up) + subtle wind drag back along -travelFwd!
    Vec3 dsUp = safeNorm(chestUp.lerp(Vec3(0.0f, 1.0f, 0.0f) + in.travelFwd * clampf(in.speed * 0.022f, 0.0f, 0.35f), 0.38f), chestUp);
    outWorld[BONE_DRAWSTRING] = frameFromFwdUp(chestFwd, dsUp, dsOrig);
}

} // namespace

void SkaterModel::init(const MaterialLibrary& mats) {
    (void)mats;
    destroy();

    mBoardTriCount = 0;
    mSkaterTriCount = 0;
    mLastBoardFlex = 0.0f;
    mLastDeckWear  = -1.0f;

    // 1. Precompute 22-bone Bind Pose & Exact Inverse-Bind Matrices
    Mat4 bindPose[BONE_COUNT];
    computeBindPose(bindPose);
    for (int b = 0; b < BONE_COUNT; b++) {
        mInvBind[b] = bindPose[b].inverse();
    }

    // 2. Pro Skateboard (Dynamic Flex/Wear Deck + Trucks + Wheels)
    auto uploadFlexDeck = [&](LocalMeshBuilder& mb, FlexDeckPart& dst) {
        dst.baseVerts = mb.verts;
        dst.scratchVerts = mb.verts;
        dst.mesh.upload(dst.scratchVerts, mb.idx, /*dynamic=*/true);
        dst.triCount = (int)(mb.idx.size() / 3);
        mBoardTriCount += dst.triCount;
    };
    {
        LocalMeshBuilder gripMb, plyMb, botMb;
        buildDeckGeometry(gripMb, plyMb, botMb, mDeckBolts, mBoardTriCount);
        uploadFlexDeck(gripMb, mDeckGrip);
        uploadFlexDeck(plyMb,  mDeckPly);
        uploadFlexDeck(botMb,  mDeckBottom);
    }
    buildTruckMeshes(mTruckBase, mTruckBushing, mTruckHanger, mBoardTriCount);
    buildWheelMeshes(mWheelTire, mWheelBearingMetal, mWheelBearingShield, mBoardTriCount);

    // 3. The rider (modelled in Blender, see tools/blender)
    std::vector<ModelPart> parts;
    models::load("rider", parts);
    auto skinned = [&](const char* name, SkinnedPart& dst) {
        const ModelPart* p = models::find(parts, name);
        if (!p) return;
        dst.bindVerts = p->verts;
        dst.scratchVerts.resize(p->verts.size());
        for (size_t i = 0; i < p->verts.size(); i++) {
            dst.scratchVerts[i].pos = p->verts[i].pos;
            dst.scratchVerts[i].norm = p->verts[i].norm;
            dst.scratchVerts[i].uv = p->verts[i].uv;
            dst.scratchVerts[i].tangent = p->verts[i].tangent;
        }
        dst.mesh.upload(dst.scratchVerts, p->idx, true);
        dst.triCount = (int)(p->idx.size() / 3);
        mSkaterTriCount += dst.triCount;
    };
    auto rigid = [&](const std::string& name, Mesh& mesh) {
        const ModelPart* p = models::find(parts, name.c_str());
        if (!p) return;
        models::toMesh(*p, mesh);
        mSkaterTriCount += (int)(p->idx.size() / 3);
    };
    skinned("skin", mSkin);
    skinned("hoodie", mHoodie);
    skinned("jeans", mJeans);
    rigid("eye", mEyes);
    rigid("cap", mCap);
    rigid("beanie", mBeanie);
    rigid("shoe_l", mShoeL);
    rigid("shoe_r", mShoeR);
    for (int k = 0; k < HAIR_SHELLS; k++) rigid("hair" + std::to_string(k + 1), mHair[k]);

    // 6. Session Marker Beacon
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
    mLastBoardFlex = 0.0f;
    mLastDeckWear  = -1.0f;




    for (SkinnedPart* p : {&mSkin, &mHoodie, &mJeans}) p->destroy();
    for (Mesh* m : {&mEyes, &mCap, &mBeanie, &mShoeL, &mShoeR}) m->destroy();
    for (Mesh& m : mHair) m.destroy();
    mMarkerBase.destroy();
    mMarkerGlow.destroy();

    mInitialized = false;
    mBoardTriCount = 0;
    mSkaterTriCount = 0;
    mLastPose = PoseSnapshot{};
}

// ============================================================================
//  Fast Zero-Allocation CPU Linear-Blend Skinning (<0.08ms / frame!)
// ============================================================================

void SkaterModel::skinPart(const SkinnedPart& part, const Mat4 skinMats[BONE_COUNT]) const {
    const size_t n = part.bindVerts.size();
    if (n == 0 || part.scratchVerts.size() != n) return;
    const ModelVertex* src = part.bindVerts.data();
    Vertex* dst = part.scratchVerts.data();
    for (size_t i = 0; i < n; i++) {
        const ModelVertex& v = src[i];
        float m[12];
        const float* a = skinMats[v.bone[0]].m;
        const float w0 = v.weight[0];
        for (int c = 0; c < 4; c++) for (int r = 0; r < 3; r++) m[c * 3 + r] = a[c * 4 + r] * w0;
        for (int k = 1; k < 4 && v.weight[k] > 0.0f; k++) {
            const float* b = skinMats[v.bone[k]].m;
            const float w = v.weight[k];
            for (int c = 0; c < 4; c++) for (int r = 0; r < 3; r++) m[c * 3 + r] += b[c * 4 + r] * w;
        }
        auto dir = [&m](float x, float y, float z) {
            const Vec3 d(m[0] * x + m[3] * y + m[6] * z, m[1] * x + m[4] * y + m[7] * z, m[2] * x + m[5] * y + m[8] * z);
            const float l = d.len2();
            return l > 1e-10f ? d * (1.0f / std::sqrt(l)) : Vec3(0, 1, 0);
        };
        Vertex& o = dst[i];
        o.pos = {m[0] * v.pos.x + m[3] * v.pos.y + m[6] * v.pos.z + m[9],
                 m[1] * v.pos.x + m[4] * v.pos.y + m[7] * v.pos.z + m[10],
                 m[2] * v.pos.x + m[5] * v.pos.y + m[8] * v.pos.z + m[11]};
        o.norm = dir(v.norm.x, v.norm.y, v.norm.z);
        const Vec3 t = dir(v.tangent.x, v.tangent.y, v.tangent.z);
        o.tangent = {t.x, t.y, t.z, v.tangent.w};
    }
    part.mesh.updateVertices(part.scratchVerts);
}

// ============================================================================
//  Live Skateboard Flex (s.boardFlex) & Boardslide Graphic Wear (s.deckWear)
// ============================================================================

void SkaterModel::updateDeckFlexAndWear(float flex, float wear) const {
    const bool flexChanged = (std::fabs(flex - mLastBoardFlex) > 0.002f);
    const bool wearChanged = (std::fabs(wear - mLastDeckWear)  > 0.008f);
    if (!flexChanged && !wearChanged) return;

    auto applyFlexOnly = [&](const FlexDeckPart& part) {
        const size_t n = part.baseVerts.size();
        if (n == 0 || part.scratchVerts.size() != n) return;
        for (size_t i = 0; i < n; i++) {
            const Vertex& bv = part.baseVerts[i];
            Vertex& dv = part.scratchVerts[i];
            dv.pos.x = bv.pos.x;
            dv.pos.y = bv.pos.y + deckFlexDy(bv.pos.x, flex);
            dv.pos.z = bv.pos.z;
            if (std::fabs(flex) > 0.001f) {
                float sl = deckFlexSlope(bv.pos.x, flex);
                float signY = (bv.norm.y >= 0.0f) ? 1.0f : -1.0f;
                dv.norm = safeNorm({bv.norm.x - signY * sl, bv.norm.y, bv.norm.z}, bv.norm);
            } else {
                dv.norm = bv.norm;
            }
        }
        part.mesh.updateVertices(part.scratchVerts);
    };

    if (flexChanged) {
        applyFlexOnly(mDeckGrip);
        applyFlexOnly(mDeckPly);
    }

    // Bottom graphic updates on EITHER flex change OR boardslide wear change!
    {
        const FlexDeckPart& part = mDeckBottom;
        const size_t n = part.baseVerts.size();
        if (n > 0 && part.scratchVerts.size() == n) {
            for (size_t i = 0; i < n; i++) {
                const Vertex& bv = part.baseVerts[i];
                Vertex& dv = part.scratchVerts[i];
                const float x = bv.pos.x;
                const float z = bv.pos.z;
                dv.pos.x = x;
                dv.pos.y = bv.pos.y + deckFlexDy(x, flex);
                dv.pos.z = z;
                if (std::fabs(flex) > 0.001f) {
                    float sl = deckFlexSlope(x, flex);
                    dv.norm = safeNorm({bv.norm.x + sl, bv.norm.y, bv.norm.z}, bv.norm);
                } else {
                    dv.norm = bv.norm;
                }

                // Authentic boardslide belly & nose/tail-slide graphic scuffing!
                if (wear > 0.01f) {
                    float bellyMask = std::exp(-std::pow(x / 0.145f, 2.0f)) *
                                      (1.0f - 0.35f * smoothstep(0.065f, 0.105f, std::fabs(z)));
                    float tipMask = smoothstep(0.265f, 0.365f, std::fabs(x)) * 0.55f;
                    // Deterministic lengthwise rail scrape streaks across maple belly
                    float streak = 0.55f + 0.45f * std::sin(z * 110.0f + x * 19.0f) * std::cos(z * 64.0f - x * 11.0f);
                    float scuff = clampf((bellyMask + tipMask) * wear * streak * 0.68f, 0.0f, 0.65f);
                    // Blend toward warm scraped natural maple / subtle dark wax rail marks
                    Vec3 mapleTint(0.95f, 0.84f, 0.68f);
                    Vec3 baseRgb = bv.col.xyz();
                    Vec3 wornRgb = baseRgb.lerp(mapleTint * 0.90f, scuff);
                    float wornAO = bv.col.w * lerpf(1.0f, 0.86f, scuff * 0.6f);
                    dv.col = Vec4(wornRgb, wornAO);
                } else {
                    dv.col = bv.col;
                }
            }
            part.mesh.updateVertices(part.scratchVerts);
        }
    }

    mLastBoardFlex = flex;
    mLastDeckWear  = wear;
}

// ============================================================================
//  Pro Skateboard Submission (Live Flex, Boardslide Wear, Bushing Squish!)
// ============================================================================

void SkaterModel::appendBoard(const Mat4& boardMat,
                              const SkaterRenderState& s,
                              const MaterialLibrary& mats,
                              std::vector<DrawItem>& outItems) const {
    mLastPose.boardMatrix = boardMat;
    mLastPose.boardRendered = true;

    const float wear = clampf(s.deckWear, 0.0f, 1.0f);
    const float effFlex = clampf(s.boardFlex - s.landingImpact * 0.22f, -1.0f, 1.0f);
    updateDeckFlexAndWear(effFlex, wear);

    Material gripMat = mats.get(MAT_GRIPTAPE);
    Material plyMat  = mats.get(MAT_DECK_PLY);
    Material artMat  = mats.deckMat(s.deckIdx);
    artMat.color = artMat.color * lerpf(1.0f, 0.92f, wear);
    artMat.roughness = clampf(artMat.roughness + wear * 0.22f, 0.16f, 0.72f);
    Material chromeMat = mats.get(MAT_METAL_CHROME);
    Material truckMat  = mats.get(MAT_TRUCK_METAL);
    Material wheelMat  = mats.get(MAT_WHEEL_URETHANE);

    static const Vec3 kBushingCols[4] = {
        {0.92f, 0.24f, 0.14f},
        {0.95f, 0.72f, 0.12f},
        {0.14f, 0.68f, 0.78f},
        {0.82f, 0.16f, 0.34f}
    };
    Vec3 bushCol = kBushingCols[((s.deckIdx % 4) + 4) % 4];
    Material bushingMat = solidMat(mats, bushCol, 0.36f, 0.0f);
    Material shieldMat  = solidMat(mats, {0.86f, 0.12f, 0.14f}, 0.28f, 0.35f);

    const uint32_t kGrip    = makeSortKey(gripMat,    MKEY_DECK_GRIP);
    const uint32_t kPly     = makeSortKey(plyMat,     MKEY_DECK_PLY);
    const uint32_t kArt     = makeSortKey(artMat,     MKEY_DECK_ART);
    const uint32_t kChrome  = makeSortKey(chromeMat,  MKEY_CHROME);
    const uint32_t kTruck   = makeSortKey(truckMat,   MKEY_TRUCK);
    const uint32_t kBushing = makeSortKey(bushingMat, MKEY_BUSHING);
    const uint32_t kWheel   = makeSortKey(wheelMat,   MKEY_WHEEL);
    const uint32_t kShield  = makeSortKey(shieldMat,  MKEY_SHIELD);

    emitDraw(outItems, mDeckGrip.mesh,   boardMat, gripMat,   kGrip,   true,  true,  1);
    emitDraw(outItems, mDeckPly.mesh,    boardMat, plyMat,    kPly,    true,  false, 1);
    emitDraw(outItems, mDeckBottom.mesh, boardMat, artMat,    kArt,    true,  false, 1);
    emitDraw(outItems, mDeckBolts,       boardMat, chromeMat, kChrome, false, false, 2);

    // 2. Front & Rear Trucks + Dynamic Carving Hangers + Squishing Polyurethane Bushings + 4 Wheels
    const float steer = clampf(s.truckSteer, -1.0f, 1.0f);
    const float loadCompress = clampf(std::max(0.0f, -effFlex) + s.landingSquat * 0.45f, 0.0f, 1.0f);
    const float squish = clampf(std::fabs(steer) * 0.65f + loadCompress * 0.70f, 0.0f, 1.0f);

    const Vec3 pivotPt(0.0f, -0.032f, 0.0f);
    const Vec3 pivotAxis = Vec3(0.68f, 0.73f, 0.0f).normalized();
    const Vec3 bushPivot(-0.011f, -0.032f, 0.0f);

    Mat4 truckBaseMats[2];
    Mat4 bushingMats[2];
    Mat4 hangerMats[2];
    Mat4 wheelMats[4];

    for (int ti = 0; ti < 2; ti++) {
        Mat4 tb = boardMat * Mat4::translation({ti == 0 ? TRUCK_X : -TRUCK_X, 0.0f, 0.0f});
        if (ti == 1) tb = tb * Mat4::yawMatrix(PI);
        truckBaseMats[ti] = tb;

        float tiltAngle = (ti == 0 ? -steer : steer) * 0.26f;
        // Dynamic polyurethane bushing compression, radial bulge & carve lean!
        float bSy = 1.0f - 0.18f * squish;
        float bSr = 1.0f + 0.11f * squish;
        bushingMats[ti] = tb
                        * Mat4::translation(bushPivot)
                        * Mat4::rotateX(tiltAngle * 0.35f)
                        * Mat4::scale({bSr, bSy, bSr})
                        * Mat4::translation(-bushPivot);

        // Hanger pivots around angled pivot-cup axis + compresses slightly into bushing under heavy landings!
        Mat4 hm = tb
                * Mat4::translation({0.0f, 0.0028f * loadCompress, 0.0f})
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

    for (int ti = 0; ti < 2; ti++) {
        emitDraw(outItems, mTruckBase,   truckBaseMats[ti], truckMat, kTruck, true, false, 1);
        emitDraw(outItems, mTruckHanger, hangerMats[ti],    truckMat, kTruck, true, true,  1);
    }
    for (int ti = 0; ti < 2; ti++) {
        emitDraw(outItems, mTruckBushing, bushingMats[ti], bushingMat, kBushing, false, false, 2);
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
//  Unified 22-Bone Continuous Character Skinning & Batched Submission
// ============================================================================

void SkaterModel::submitSkinnedCharacter(const Mat4 worldBones[BONE_COUNT],
                                         const Vec3& rootOrigin,
                                         const SkaterRenderState& s,
                                         const MaterialLibrary& mats,
                                         std::vector<DrawItem>& outItems) const {
    // Skin in root-relative space (around 0,0,0) for maximum float32 precision & tight AABBs anywhere on the map!
    const Vec3 safeRoot = isVecFinite(rootOrigin) ? rootOrigin : Vec3(0.0f, 0.0f, 0.0f);
    const Mat4 toRel   = Mat4::translation(-safeRoot);
    const Mat4 rootMat = Mat4::translation(safeRoot);

    Mat4 skinMats[BONE_COUNT];
    bool allValid = true;
    for (int b = 0; b < BONE_COUNT; b++) {
        const bool ok = isMatrixValid(worldBones[b]);
        if (!ok) allValid = false;
        const Mat4 safeBone = ok ? worldBones[b] : rootMat;
        mLastPose.worldBones[b] = safeBone;
        skinMats[b] = toRel * safeBone * mInvBind[b];
    }
    mLastPose.rootOrigin = safeRoot;
    mLastPose.allMatricesValid = allValid && (!mLastPose.boardRendered || isMatrixValid(mLastPose.boardMatrix));
    mLastPose.valid = true;

    skinPart(mSkin, skinMats);
    skinPart(mHoodie, skinMats);
    skinPart(mJeans, skinMats);

    const int way = ((s.outfitIdx % 4) + 4) % 4;
    const std::string w = std::to_string(way);
    Material skin = models::material("skin", "skin");
    skin.grain = 3; // light scatters under the surface
    const Material hoodie = models::material("hoodie" + w, "hoodie"), jeans = models::material("jeans" + w, "jeans"), shoe = models::material("shoe" + w, "shoe");
    const Mat4 head = worldBones[BONE_HEAD] * mInvBind[BONE_HEAD];
    emitDraw(outItems, mSkin.mesh, rootMat, skin, makeSortKey(skin, MKEY_FACE_SKIN), true, true, 0);
    emitDraw(outItems, mHoodie.mesh, rootMat, hoodie, makeSortKey(hoodie, MKEY_HOODIE), true, true, 0);
    emitDraw(outItems, mJeans.mesh, rootMat, jeans, makeSortKey(jeans, MKEY_PANTS), true, true, 0);
    emitDraw(outItems, mShoeL, worldBones[BONE_FOOT_L] * mInvBind[BONE_FOOT_L], shoe, makeSortKey(shoe, MKEY_SHOE_UPPER), true, true, 0);
    emitDraw(outItems, mShoeR, worldBones[BONE_FOOT_R] * mInvBind[BONE_FOOT_R], shoe, makeSortKey(shoe, MKEY_SHOE_UPPER), true, true, 0);
    const Material eye = models::material("eye", "eye");
    emitDraw(outItems, mEyes, head, eye, makeSortKey(eye, MKEY_SHOE_LACES), false, false, 1);

    const bool beanie = s.wearBeanie || (way & 1) == 1;
    const Material hat = beanie ? models::material("beanie" + w, "beanie") : models::material("cap" + w, "cap");
    Mat4 hatM = head;
    if (!beanie && way == 2) { // worn backwards
        const Mat4 turn = Mat4::translation(BIND_HEAD + Vec3(0.004f, 0.0f, 0.0f)) * Mat4::yawMatrix(PI) * Mat4::translation(-(BIND_HEAD + Vec3(0.004f, 0.0f, 0.0f)));
        hatM = head * turn;
    }
    emitDraw(outItems, beanie ? mBeanie : mCap, hatM, hat, makeSortKey(hat, MKEY_CAP_CROWN), true, true, 0);

    // Short hair: shells further and further out, each keeps only the strands that are long enough
    Material hair = models::material("hair", "", true);
    hair.roughness = 0.62f;
    for (int k = 0; k < HAIR_SHELLS; k++) {
        hair.alpha = 0.45f / ((k + 1) / (float)HAIR_SHELLS * 0.96f);
        emitDraw(outItems, mHair[k], head, hair, makeSortKey(hair, MKEY_HAIR), false, false, 1);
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
//  15-Joint XPBD Ragdoll -> Continuous 22-Bone Skinned Character (Slam Clinic)
// ============================================================================

void SkaterModel::appendRagdollSkater(const SkaterRenderState& s,
                                      const MaterialLibrary& mats,
                                      std::vector<DrawItem>& outItems) const {
    const Vec3* J = s.ragdoll.joints;
    const Vec3 pelvis   = isVecFinite(J[RJ_PELVIS])     ? J[RJ_PELVIS]     : s.pos + Vec3(0, 0.5f, 0);
    const Vec3 rawChest = isVecFinite(J[RJ_CHEST])      ? J[RJ_CHEST]      : pelvis + Vec3(0, SPINE_LEN, 0);
    const Vec3 chest    = clampBoneDist(pelvis, rawChest, SPINE_LEN, 0.84f, 1.16f);

    Vec3 rawSpine = J[RJ_SPINE];
    if (!isVecFinite(rawSpine) || (rawSpine.dist2(pelvis) < 1e-4f && rawSpine.dist2(chest) < 1e-4f)) {
        rawSpine = pelvis.lerp(chest, 0.46f);
    }
    Vec3 spineArch = rawSpine - pelvis.lerp(chest, 0.46f);
    if (spineArch.len() > 0.055f) spineArch = spineArch.normalized() * 0.055f;
    const Vec3 spine = pelvis.lerp(chest, 0.46f) + spineArch;

    const Vec3 rawHead = isVecFinite(J[RJ_HEAD]) ? J[RJ_HEAD] : chest + Vec3(0, 0.165f, 0);
    const Vec3 headPos = clampBoneDist(chest, rawHead, 0.165f, 0.82f, 1.24f);
    Vec3 neckPos = J[RJ_NECK];
    if (!isVecFinite(neckPos) || (neckPos.dist2(chest) < 1e-4f && neckPos.dist2(headPos) < 1e-4f)) {
        neckPos = chest.lerp(headPos, 0.36f);
    } else {
        neckPos = clampPointOffset(chest.lerp(headPos, 0.36f), neckPos, 0.032f);
    }

    const Vec3 rawShoL = isVecFinite(J[RJ_SHOULDER_L]) ? J[RJ_SHOULDER_L] : chest - Vec3(0, 0.06f, 0.19f);
    const Vec3 rawShoR = isVecFinite(J[RJ_SHOULDER_R]) ? J[RJ_SHOULDER_R] : chest + Vec3(0, -0.06f, 0.19f);

    // 1. Orthonormal Torso & Pelvis Frames
    Vec3 rawTorsoUp = safeNorm(s.ragdoll.torsoUp, safeNorm(s.ragdoll.pelvisUp, Vec3(0, 1, 0)));
    Vec3 chordUp    = safeNorm(chest - pelvis, rawTorsoUp);
    Vec3 lowerUp    = safeNorm(spine - pelvis, chordUp);
    Vec3 shoSpan    = rawShoR - rawShoL;

    Vec3 torsoFwdHint = (s.ragdoll.torsoFwd.len2() > 1e-4f && isVecFinite(s.ragdoll.torsoFwd))
                      ? s.ragdoll.torsoFwd.normalized()
                      : ((shoSpan.len2() > 1e-4f) ? safeNorm(chordUp.cross(shoSpan), Vec3(1, 0, 0))
                                                  : safeNorm(s.ragdoll.pelvisFwd, Vec3(1, 0, 0)));
    if (shoSpan.len2() > 1e-4f) {
        Vec3 shoDerivedFwd = safeNorm(chordUp.cross(shoSpan), torsoFwdHint);
        if (torsoFwdHint.dot(shoDerivedFwd) < -0.25f) torsoFwdHint = shoDerivedFwd;
    }
    Mat4 chestFrame = frameFromFwdUp(torsoFwdHint, chordUp, chest);
    Vec3 torsoFwd   = chestFrame.transformDir({1, 0, 0}).normalized();
    Vec3 torsoUp    = chestFrame.transformDir({0, 1, 0}).normalized();
    Vec3 torsoRgt   = chestFrame.transformDir({0, 0, 1}).normalized();

    Vec3 pelvisUp = safeNorm(lowerUp.lerp(safeNorm(s.ragdoll.pelvisUp, lowerUp), 0.30f), chordUp);
    Vec3 pelvisFwdHint = (s.ragdoll.pelvisFwd.len2() > 1e-4f && isVecFinite(s.ragdoll.pelvisFwd))
                       ? s.ragdoll.pelvisFwd.normalized() : torsoFwd;
    Mat4 pelvisFrame = frameFromFwdUp(pelvisFwdHint, pelvisUp, pelvis);
    Vec3 pelvisFwd   = pelvisFrame.transformDir({1, 0, 0}).normalized();
    Vec3 pelvisUpO   = pelvisFrame.transformDir({0, 1, 0}).normalized();

    // 2. Head Frame
    Vec3 headUp = safeNorm(headPos - neckPos, safeNorm(headPos - chest, chordUp));
    Vec3 headFwdHint = (s.ragdoll.headFwd.len2() > 1e-4f && isVecFinite(s.ragdoll.headFwd))
                     ? s.ragdoll.headFwd.normalized() : torsoFwd;
    if (std::fabs(headFwdHint.dot(headUp)) > 0.95f) headFwdHint = torsoFwd;

    // 3. Anatomically Clamped Limb Joint Chains (ZERO floating detached sleeves or rubber stretch!)
    Vec3 hipL = pelvisFrame.transformPoint({0.0f, -0.025f, -0.102f});
    Vec3 hipR = pelvisFrame.transformPoint({0.0f, -0.025f,  0.102f});
    Vec3 kneeL = clampBoneDist(hipL,  isVecFinite(J[RJ_KNEE_L]) ? J[RJ_KNEE_L] : hipL - pelvisUpO * THIGH_LEN, THIGH_LEN, 0.80f, 1.18f);
    Vec3 kneeR = clampBoneDist(hipR,  isVecFinite(J[RJ_KNEE_R]) ? J[RJ_KNEE_R] : hipR - pelvisUpO * THIGH_LEN, THIGH_LEN, 0.80f, 1.18f);
    Vec3 ankL  = clampBoneDist(kneeL, isVecFinite(J[RJ_FOOT_L]) ? J[RJ_FOOT_L] : kneeL - pelvisUpO * SHIN_LEN, SHIN_LEN,  0.80f, 1.18f);
    Vec3 ankR  = clampBoneDist(kneeR, isVecFinite(J[RJ_FOOT_R]) ? J[RJ_FOOT_R] : kneeR - pelvisUpO * SHIN_LEN, SHIN_LEN,  0.80f, 1.18f);

    Vec3 baseShoL = chestFrame.transformPoint({0.0f, -0.065f, -0.195f});
    Vec3 baseShoR = chestFrame.transformPoint({0.0f, -0.065f,  0.195f});
    Vec3 shoL = clampPointOffset(baseShoL, rawShoL, 0.032f);
    Vec3 shoR = clampPointOffset(baseShoR, rawShoR, 0.032f);
    Vec3 elbL = clampBoneDist(shoL, isVecFinite(J[RJ_ELBOW_L]) ? J[RJ_ELBOW_L] : shoL - torsoUp * UARM_LEN, UARM_LEN, 0.80f, 1.18f);
    Vec3 elbR = clampBoneDist(shoR, isVecFinite(J[RJ_ELBOW_R]) ? J[RJ_ELBOW_R] : shoR - torsoUp * UARM_LEN, UARM_LEN, 0.80f, 1.18f);
    Vec3 wriL = clampBoneDist(elbL, isVecFinite(J[RJ_HAND_L])  ? J[RJ_HAND_L]  : elbL - torsoUp * FARM_LEN, FARM_LEN, 0.80f, 1.18f);
    Vec3 wriR = clampBoneDist(elbR, isVecFinite(J[RJ_HAND_R])  ? J[RJ_HAND_R]  : elbR - torsoUp * FARM_LEN, FARM_LEN, 0.80f, 1.18f);

    Vec3 legFwdL = computeLimbPlaneFwd(hipL, kneeL, ankL, pelvisFwd, +1.0f);
    Vec3 legFwdR = computeLimbPlaneFwd(hipR, kneeR, ankR, pelvisFwd, +1.0f);

    auto buildRagdollShoe = [&](const Vec3& knee, const Vec3& ank, const Vec3& legFwd) -> Mat4 {
        Vec3 shinUp = safeNorm(knee - ank, pelvisUpO);
        return frameFromFwdUp(legFwd, shinUp, ank)
             * Mat4::rotateZ(-0.16f)
             * Mat4::translation({-ANKLE_X_OFF, -ANKLE_HEIGHT, 0.0f});
    };

    Vec3 armFwdL = computeLimbPlaneFwd(shoL, elbL, wriL, torsoFwd, -1.0f);
    Vec3 armFwdR = computeLimbPlaneFwd(shoR, elbR, wriR, torsoFwd, -1.0f);
    Vec3 hDirL = safeNorm(wriL - elbL, -torsoUp);
    Vec3 hDirR = safeNorm(wriR - elbR, -torsoUp);
    Mat4 handMatL = frameFromFwdUp(safeNorm((-torsoRgt).lerp(-armFwdL, 0.25f), -torsoRgt), hDirL, wriL);
    Mat4 handMatR = frameFromFwdUp(safeNorm(( torsoRgt).lerp(-armFwdR, 0.25f),  torsoRgt), hDirR, wriR);

    SkeletonInputs sk;
    sk.pelvisPos = pelvis;
    sk.spinePos  = spine;
    sk.chestPos  = chest;
    sk.neckPos   = neckPos;
    sk.headPos   = headPos;
    sk.pelvisFwd = pelvisFwd;
    sk.pelvisUp  = pelvisUpO;
    sk.torsoFwd  = torsoFwd;
    sk.torsoUp   = torsoUp;
    sk.torsoRgt  = torsoRgt;
    sk.headFwd   = headFwdHint;
    sk.headUp    = headUp;
    sk.hipL      = hipL; sk.kneeL = kneeL; sk.ankL = ankL;
    sk.hipR      = hipR; sk.kneeR = kneeR; sk.ankR = ankR;
    sk.shoeMatL  = buildRagdollShoe(kneeL, ankL, legFwdL);
    sk.shoeMatR  = buildRagdollShoe(kneeR, ankR, legFwdR);
    sk.shoL      = shoL; sk.elbL  = elbL;  sk.wristL = wriL;
    sk.shoR      = shoR; sk.elbR  = elbR;  sk.wristR = wriR;
    sk.handMatL  = handMatL;
    sk.handMatR  = handMatR;
    sk.elbPoleL  = safeNorm(-torsoFwd - torsoRgt * 0.6f, -torsoFwd);
    sk.elbPoleR  = safeNorm(-torsoFwd + torsoRgt * 0.6f, -torsoFwd);
    sk.speed     = s.speed;
    sk.velY      = s.vel.y;
    sk.landingBounce = clampf(s.ragdoll.impactIntensity, 0.0f, 1.0f);
    sk.travelFwd = safeNorm(s.vel, torsoFwd);

    Mat4 worldBones[BONE_COUNT];
    build22BoneSkeleton(sk, worldBones);
    submitSkinnedCharacter(worldBones, pelvis, s, mats, outItems);
}

// ============================================================================
//  Fluid Kinematics -> Continuous 22-Bone Skinned Character
//  (Walk, Handplant, Wallride, Skitching, Push, Carve, Speed Tuck, Grabs, Flips, Grinds!)
// ============================================================================

void SkaterModel::appendAnimatedSkater(const SkaterRenderState& s,
                                       const MaterialLibrary& mats,
                                       std::vector<DrawItem>& outItems) const {
    // 1. Resolve Board Matrix & Effective Stance
    bool boardValid = isMatrixValid(s.boardMatrix);
    Mat4 bm = boardValid
            ? s.boardMatrix
            : (Mat4::translation(s.pos + Vec3(0.0f, 0.0755f, 0.0f)) * Mat4::yawMatrix(s.yaw));

    Vec3 boardPos = bm.transformPoint({0.0f, 0.0f, 0.0f});
    Vec3 bFwd     = safeNorm(bm.transformDir({1.0f, 0.0f, 0.0f}), fwdFromYaw(s.yaw));
    Vec3 bUp      = safeNorm(bm.transformDir({0.0f, 1.0f, 0.0f}), Vec3(0, 1, 0));
    Vec3 bRight   = safeNorm(bm.transformDir({0.0f, 0.0f, 1.0f}), rightFromYaw(s.yaw));
    bool upsideDown = (bUp.y < -0.25f);

    bool goofy = (s.baseStance == STANCE_GOOFY) ^ s.isSwitch;
    float chestSign = goofy ? -1.0f : 1.0f;

    Vec3 skUp(0.0f, 1.0f, 0.0f);
    if (s.state == S_GROUND || s.state == S_MANUAL || s.state == S_LIP) {
        Vec3 sn = safeNorm(s.supportNormal, Vec3(0, 1, 0));
        skUp = Vec3(0.0f, 1.0f, 0.0f).lerp(sn, 0.65f).normalized();
    } else if (s.state == S_GRIND) {
        Vec3 sn = safeNorm(s.supportNormal, Vec3(0, 1, 0));
        skUp = Vec3(0.0f, 1.0f, 0.0f).lerp(sn, 0.35f).normalized();
    } else if (s.state == S_AIR && !s.wallriding) {
        // The rider stays over the board: laid back out of a quarterpipe, upright over flat ground
        Vec3 sn = safeNorm(s.supportNormal, Vec3(0, 1, 0));
        skUp = safeNorm(Vec3(0.0f, 1.0f, 0.0f).lerp(sn, 0.80f), Vec3(0, 1, 0));
    }

    Vec3 travelFwd = fwdFromYaw(s.bodyYaw);
    Vec3 skFwd = (travelFwd - skUp * travelFwd.dot(skUp));
    if (skFwd.len2() < 1e-5f) skFwd = fwdFromYaw(s.yaw);
    skFwd = safeNorm(skFwd, Vec3(1, 0, 0));
    Vec3 skRight = safeNorm(skFwd.cross(skUp), Vec3(0, 0, 1));
    skUp = safeNorm(skRight.cross(skFwd), Vec3(0, 1, 0));

    // V3 Wallride dynamic body lean perpendicular to wall!
    const bool wallriding = s.wallriding && (std::fabs(s.wallrideSide) > 0.1f);
    const float wallSide  = (s.wallrideSide >= 0.0f) ? 1.0f : -1.0f; // +1 wall on right, -1 wall on left
    if (wallriding) {
        Vec3 wallNormal = -skRight * wallSide; // points away from wall into the park!
        skUp    = safeNorm(skUp * 0.56f + wallNormal * 0.83f, skUp);
        skRight = safeNorm(skFwd.cross(skUp), skRight);
        skUp    = safeNorm(skRight.cross(skFwd), skUp);
    }

    auto submitFromAnimPose = [&](const Vec3& pelvisPos, const Vec3& chestPos,
                                  const Vec3& torsoFwd, const Vec3& torsoUp, const Vec3& torsoRgt,
                                  const Vec3& headPos, const Vec3& headFwd, const Vec3& headUp,
                                  const Vec3& hipL, const Vec3& kneeL, const Vec3& ankL, const Mat4& shoeMatL,
                                  const Vec3& hipR, const Vec3& kneeR, const Vec3& ankR, const Mat4& shoeMatR,
                                  const Vec3& shoL, const Vec3& elbL, const Vec3& wristL, const Mat4& handMatL,
                                  const Vec3& shoR, const Vec3& elbR, const Vec3& wristR, const Mat4& handMatR,
                                  const Vec3& elbPoleL, const Vec3& elbPoleR,
                                  float spineCurve = 0.0f, float landBounce = 0.0f) {
        SkeletonInputs sk;
        sk.pelvisPos = pelvisPos;
        sk.spinePos  = pelvisPos.lerp(chestPos, 0.46f) - torsoFwd * (spineCurve * 0.025f);
        sk.chestPos  = chestPos;
        sk.neckPos   = chestPos.lerp(headPos, 0.36f);
        sk.headPos   = headPos;
        sk.pelvisFwd = torsoFwd;
        sk.pelvisUp  = torsoUp;
        sk.torsoFwd  = torsoFwd;
        sk.torsoUp   = torsoUp;
        sk.torsoRgt  = torsoRgt;
        sk.headFwd   = headFwd;
        sk.headUp    = headUp;
        sk.hipL      = hipL; sk.kneeL = kneeL; sk.ankL = ankL;
        sk.hipR      = hipR; sk.kneeR = kneeR; sk.ankR = ankR;
        sk.shoeMatL  = shoeMatL;
        sk.shoeMatR  = shoeMatR;
        sk.shoL      = shoL; sk.elbL  = elbL;  sk.wristL = wristL;
        sk.shoR      = shoR; sk.elbR  = elbR;  sk.wristR = wristR;
        sk.handMatL  = handMatL;
        sk.handMatR  = handMatR;
        sk.elbPoleL  = elbPoleL;
        sk.elbPoleR  = elbPoleR;
        sk.speed     = s.speed;
        sk.velY      = s.vel.y;
        sk.landingBounce = landBounce;
        sk.travelFwd = skFwd;

        Mat4 worldBones[BONE_COUNT];
        build22BoneSkeleton(sk, worldBones);
        submitSkinnedCharacter(worldBones, pelvisPos, s, mats, outItems);
    };

    // ========================================================================
    //  MODE A: Off-Board Walking, Sprint Tuck & Jump (S_WALK / s.offBoard)
    //  - Walking Carry (!s.sprintingOnFoot): Right hand grips nose/upper rail
    //    beside right thigh/hip (grip inward, Nano Banana graphic outward, 0 clip!)
    //  - Sprint Carry (s.sprintingOnFoot): Forward athletic lean, pumping knees &
    //    left arm, board tucked horizontally/diagonally tightly under right arm!
    // ========================================================================
    if (s.state == S_WALK || s.offBoard) {
        const float spdAbs  = std::fabs(s.walkSpeed);
        const float dirSign = (s.walkSpeed >= -0.05f) ? 1.0f : -1.0f;
        const float walkAmp = clampf(spdAbs / 3.6f, 0.0f, 1.0f);
        const float runAmp  = clampf(spdAbs / 6.2f, 0.0f, 1.0f);
        const float sprintBlend = s.sprintingOnFoot
                                ? ((spdAbs > 0.05f) ? lerpf(0.72f, 1.0f, smoothstep(1.8f, 4.8f, spdAbs)) : 1.0f)
                                : 0.0f;

        // On-foot jump detection (handles both explicit s.airTime > 0 and vertical clearance)
        const float walkAirH = std::max(0.0f, s.pos.y - s.groundHeight);
        const bool walkInAir = (s.airTime > 0.02f) || (walkAirH > 0.10f) ||
                               (std::fabs(s.vel.y) > 0.85f && walkAirH > 0.04f);
        float walkAirEnv = 0.0f;
        if (walkInAir) {
            float tAir = (s.airTime > 0.02f) ? smoothstep(0.0f, 0.12f, s.airTime) : 0.0f;
            float hAir = smoothstep(0.05f, 0.26f, walkAirH);
            walkAirEnv = clampf(std::max(tAir, hAir), 0.0f, 1.0f);
        }

        const float moveAmp = lerpf(walkAmp, runAmp, sprintBlend);
        const float ph = s.walkPhase;
        const float sinP = std::sin(ph), cosP = std::cos(ph);

        // 1. Pelvis, Torso & Head (relaxed upright walk -> athletic forward sprint lean / jump tuck)
        const float groundedFactor = 1.0f - walkAirEnv;
        const float bob = std::fabs(sinP) * lerpf(0.032f * walkAmp, 0.054f * runAmp, sprintBlend) * groundedFactor;
        const float walkLatShift = cosP * lerpf(0.022f * walkAmp, 0.028f * runAmp, sprintBlend) * groundedFactor;

        float pelvisH = lerpf(0.905f, 0.845f, sprintBlend) + bob;
        pelvisH = lerpf(pelvisH, 0.865f, walkAirEnv);

        Vec3 base = s.pos;
        Vec3 pelvisPos = base + skUp * pelvisH
                       + skFwd * (lerpf(0.022f * walkAmp, 0.055f * (0.45f + 0.55f * runAmp), sprintBlend) * dirSign)
                       + skRight * walkLatShift;

        const float hipTwist = sinP * lerpf(0.11f * walkAmp, 0.18f * runAmp, sprintBlend) * groundedFactor * dirSign;
        const float fwdLean  = lerpf(0.065f * walkAmp, 0.36f * (0.45f + 0.55f * runAmp), sprintBlend) * dirSign
                             + 0.20f * walkAirEnv;
        const float bankLean = s.lean * lerpf(0.08f, 0.15f, sprintBlend);

        Vec3 flatFwd  = safeNorm(skFwd * std::cos(hipTwist) + skRight * std::sin(hipTwist), skFwd);
        Vec3 torsoUp  = safeNorm(skUp + skFwd * fwdLean + skRight * bankLean, skUp);
        Vec3 torsoRgt = safeNorm(flatFwd.cross(torsoUp), skRight);
        Vec3 torsoFwd = safeNorm(torsoUp.cross(torsoRgt), flatFwd);

        Vec3 chestPos = pelvisPos + torsoUp * SPINE_LEN;
        Vec3 headPos  = chestPos + torsoUp * 0.165f + skFwd * (0.015f + 0.012f * sprintBlend);
        Vec3 headFwd  = safeNorm(skFwd + skRight * (s.lean * 0.28f) - skUp * (0.04f + 0.06f * walkAirEnv), skFwd);
        Vec3 headUp   = safeNorm(skUp.lerp(torsoUp, 0.24f), skUp);

        // 2. Authentic 4-Phase Heel-to-Toe Walking / Running Stride + Airborne Jump Tuck
        const Vec3 groundNorm = safeNorm(s.supportNormal, Vec3(0.0f, 1.0f, 0.0f));
        const float strideLen = lerpf(0.36f * walkAmp, 0.54f * runAmp, sprintBlend) * dirSign;
        const float stepLift  = lerpf(0.115f * walkAmp, 0.225f * runAmp, sprintBlend);
        const float idleStance = 1.0f - smoothstep(0.02f, 0.20f, moveAmp);

        auto buildWalkShoe = [&](float fPh, float latSign, bool isLeadJump) -> Mat4 {
            const float cF = std::cos(fPh), sF = std::sin(fPh);
            float fx = -cF * strideLen + (isLeadJump ? 0.028f : -0.022f) * idleStance;
            float swing = std::max(0.0f, sF);
            float rearKick = std::max(0.0f, cF) * smoothstep(-0.35f, 0.45f, sF) * 0.11f * runAmp * sprintBlend;
            float fy = std::pow(swing, 0.85f) * stepLift + rearKick;

            // Heel-to-toe ankle articulation: heel strike toe-up (+) -> flat stance (0) -> toe-off push (-)!
            float heelStrike = std::max(0.0f, -cF) * smoothstep(-0.25f, 0.35f, sF) * 0.30f * (walkAmp + 0.25f * sprintBlend);
            float toeOff     = std::max(0.0f,  cF) * smoothstep(-0.55f, 0.55f, sF) * lerpf(0.38f, 0.62f, sprintBlend) * moveAmp;
            float fPitch     = (heelStrike - toeOff) * dirSign;

            // Compensate pivot around shoe mid-sole so tilted heel/toe never dips below ground plane!
            float pitchClearY = (std::max(0.0f,  std::sin(fPitch)) * 0.028f
                              +  std::max(0.0f, -std::sin(fPitch)) * 0.042f) * groundedFactor;

            // Subtle slope alignment while foot is planted in stance phase
            float stanceWeight = smoothstep(0.15f, -0.20f, sF) * groundedFactor;
            Vec3 soleUp = safeNorm(skUp.lerp(groundNorm, 0.42f * stanceWeight), skUp);
            Vec3 footP  = base + skRight * (latSign * 0.112f) + skFwd * fx + skUp * (fy + pitchClearY);

            if (walkAirEnv > 0.005f) {
                Vec3 jumpP = base + skRight * (latSign * 0.115f)
                           + skFwd * (isLeadJump ? (0.17f + 0.04f * sprintBlend) : (-0.14f - 0.04f * sprintBlend))
                           + skUp  * (isLeadJump ? 0.27f : 0.23f);
                float jumpPitch = isLeadJump ? -0.26f : -0.34f;
                footP  = footP.lerp(jumpP, walkAirEnv);
                fPitch = lerpf(fPitch, jumpPitch, walkAirEnv);
                soleUp = safeNorm(soleUp.lerp(skUp, walkAirEnv), skUp);
            }
            return frameFromFwdUp(skFwd, soleUp, footP) * Mat4::rotateZ(fPitch);
        };

        Mat4 shoeMatL = buildWalkShoe(ph,      -1.0f, true);
        Mat4 shoeMatR = buildWalkShoe(ph + PI, +1.0f, false);
        Vec3 ankL = shoeMatL.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});
        Vec3 ankR = shoeMatR.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});

        Vec3 hipL = pelvisPos - torsoRgt * 0.102f - torsoUp * 0.025f;
        Vec3 hipR = pelvisPos + torsoRgt * 0.102f - torsoUp * 0.025f;
        Vec3 kneePoleL = safeNorm(skFwd - skRight * 0.075f + skUp * (0.28f * walkAirEnv + 0.16f * sprintBlend), skFwd);
        Vec3 kneePoleR = safeNorm(skFwd + skRight * 0.075f + skUp * (0.24f * walkAirEnv + 0.16f * sprintBlend), skFwd);
        IKResult legL = solveTwoBoneIK(hipL, ankL, THIGH_LEN, SHIN_LEN, kneePoleL);
        IKResult legR = solveTwoBoneIK(hipR, ankR, THIGH_LEN, SHIN_LEN, kneePoleR);

        // 3. Skateboard Carry Pose: Natural Vertical/Pitched Hand Carry <-> Sprint Under-Arm Tuck!
        // Both poses keep grip tape (+Y_board) inward toward thigh/ribs and Nano Banana bottom graphic (-Y_board) outward!
        const float carrySwing = -cosP * walkAmp * dirSign;

        // (a) Natural Walking Board-in-Hand Carry (vertical/slightly pitched beside right thigh/hip, >=4.5cm leg clearance!)
        Vec3 walkBoardFwd = safeNorm(torsoFwd * (0.52f + carrySwing * 0.09f) + torsoUp * 0.85f, torsoUp);
        Vec3 walkBoardUp  = safeNorm(-torsoRgt * 0.99f - torsoUp * 0.09f, -torsoRgt);
        Vec3 walkBoardRgt = safeNorm(walkBoardFwd.cross(walkBoardUp), torsoUp);
        walkBoardUp       = safeNorm(walkBoardRgt.cross(walkBoardFwd), walkBoardUp);

        Vec3 walkGripAnchor  = pelvisPos + torsoRgt * 0.305f
                             + torsoFwd * (0.095f + carrySwing * 0.075f * groundedFactor)
                             - torsoUp  * (0.075f - 0.065f * walkAirEnv);
        Vec3 walkBoardCenter = walkGripAnchor - walkBoardFwd * 0.17f - walkBoardRgt * DECK_HALF_W;

        // (b) Athletic Sprint Tuck (horizontal/diagonally tucked tightly under right arm & forearm!)
        Vec3 sprintBoardFwd    = safeNorm(torsoFwd * 0.96f + torsoUp * 0.27f - torsoRgt * 0.05f, torsoFwd);
        Vec3 sprintBoardUp     = safeNorm(-torsoRgt * 0.94f + torsoUp * 0.34f, -torsoRgt);
        Vec3 sprintBoardRgt    = safeNorm(sprintBoardFwd.cross(sprintBoardUp), torsoUp);
        sprintBoardUp          = safeNorm(sprintBoardRgt.cross(sprintBoardFwd), sprintBoardUp);
        Vec3 sprintBoardCenter = pelvisPos + torsoRgt * 0.270f
                               + torsoUp  * (0.185f + 0.035f * walkAirEnv)
                               + torsoFwd * (0.045f - cosP * 0.045f * runAmp * dirSign * groundedFactor);

        // Smooth singularity-free blend between Walking Carry and Sprint Under-Arm Tuck
        Vec3 carryFwd    = safeNorm(walkBoardFwd.lerp(sprintBoardFwd, sprintBlend), sprintBoardFwd);
        Vec3 carryUp     = safeNorm(walkBoardUp.lerp(sprintBoardUp, sprintBlend), sprintBoardUp);
        Vec3 carryRgt    = safeNorm(carryFwd.cross(carryUp), torsoUp);
        carryUp          = safeNorm(carryRgt.cross(carryFwd), carryUp);
        Vec3 carryCenter = walkBoardCenter.lerp(sprintBoardCenter, sprintBlend);

        Mat4 carriedBoardMat = Mat4::fromBasis(carryFwd, carryUp, carryRgt, carryCenter);
        appendBoard(carriedBoardMat, s, mats, outItems);

        // 4. Arms & Sculpted 5-Finger Hand Grip on Skateboard Rail + Opposite Walking/Sprinter Left Arm!
        Vec3 baseShoL = chestPos - torsoRgt * 0.195f - torsoUp * 0.065f;
        Vec3 baseShoR = chestPos + torsoRgt * 0.195f - torsoUp * 0.065f;

        // Left arm: relaxed natural counter-swing during walk <-> aggressive 90-deg pump during sprint <-> jump flare!
        const float swingL = cosP * walkAmp * dirSign * groundedFactor;
        const float pumpL  = cosP * runAmp  * dirSign * groundedFactor;
        Vec3 walkWristL   = baseShoL - torsoRgt * 0.068f
                          - torsoUp * (0.455f - std::fabs(swingL) * 0.035f)
                          + torsoFwd * (0.040f + swingL * 0.26f);
        Vec3 sprintWristL = baseShoL - torsoRgt * 0.045f
                          - torsoUp * (0.285f - pumpL * 0.115f)
                          + torsoFwd * (0.220f + pumpL * 0.24f);
        Vec3 wristTargetL = walkWristL.lerp(sprintWristL, sprintBlend);
        if (walkAirEnv > 0.005f) {
            Vec3 jumpWristL = baseShoL - torsoRgt * 0.27f - torsoUp * 0.22f + torsoFwd * 0.20f;
            wristTargetL = wristTargetL.lerp(jumpWristL, walkAirEnv);
        }

        // Right hand locked cleanly onto the skateboard nose/rail (upper rail in walk carry -> lower rail cradle in sprint!)
        Vec3 localWristWalk  { 0.17f, -0.036f,  DECK_HALF_W + 0.094f };
        Vec3 localWristSprint{ 0.07f, -0.056f, -DECK_HALF_W - 0.020f };
        Vec3 localWristR = localWristWalk.lerp(localWristSprint, sprintBlend);
        localWristR.y -= 0.022f * std::sin(sprintBlend * PI); // arch outward along graphic side during grip shift
        Vec3 wristTargetR = carriedBoardMat.transformPoint(localWristR);

        auto applyWalkClavicle = [&](const Vec3& baseSho, const Vec3& targetW) -> Vec3 {
            Vec3 toW = targetW - baseSho;
            float upLift  = clampf(toW.dot(torsoUp)  * 0.055f, -0.012f, 0.022f);
            float fwdProt = clampf(toW.dot(torsoFwd) * 0.040f, -0.012f, 0.020f);
            return baseSho + torsoUp * upLift + torsoFwd * fwdProt;
        };
        Vec3 shoL = applyWalkClavicle(baseShoL, wristTargetL);
        Vec3 shoR = applyWalkClavicle(baseShoR, wristTargetR);

        Vec3 elbPoleL = safeNorm(-torsoFwd * lerpf(0.75f, 0.88f, sprintBlend)
                                 - torsoRgt * lerpf(0.45f, 0.42f, sprintBlend)
                                 - torsoUp * 0.20f, -torsoFwd);
        Vec3 elbPoleR = safeNorm(-torsoFwd * lerpf(0.85f, 0.80f, sprintBlend)
                                 + torsoRgt * lerpf(0.50f, 0.58f, sprintBlend)
                                 - torsoUp * 0.16f, -torsoFwd);

        IKResult armL = solveTwoBoneIK(shoL, wristTargetL, UARM_LEN, FARM_LEN, elbPoleL);
        IKResult armR = solveTwoBoneIK(shoR, wristTargetR, UARM_LEN, FARM_LEN, elbPoleR);

        // Sculpted 5-finger hand frames (dorsal +X outward, fingers +Y wrapping rail cleanly with zero wood clipping!)
        Mat4 handMatL = frameFromFwdUp(safeNorm(-torsoRgt + torsoUp * (0.18f * sprintBlend), -torsoRgt),
                                       safeNorm(armL.end - armL.mid, -torsoUp), armL.end);

        Vec3 walkHandDorsal    = safeNorm(-carryUp  * 0.985f + carryRgt * 0.174f, -carryUp);
        Vec3 walkHandFingers   = safeNorm(-carryRgt * 0.985f - carryUp  * 0.174f, -carryRgt);
        Vec3 sprintHandDorsal  = safeNorm(-carryUp  * 0.860f - carryRgt * 0.500f, -carryUp);
        Vec3 sprintHandFingers = safeNorm( carryFwd * 0.900f + carryRgt * 0.420f,  carryFwd);

        Vec3 handDorsalR  = safeNorm(walkHandDorsal.lerp(sprintHandDorsal, sprintBlend), -carryUp);
        Vec3 handFingersR = safeNorm(walkHandFingers.lerp(sprintHandFingers, sprintBlend)
                                     + carryFwd * (0.45f * std::sin(sprintBlend * PI)), sprintHandFingers);
        Mat4 handMatR = frameFromFwdUp(handDorsalR, handFingersR, armR.end);

        submitFromAnimPose(pelvisPos, chestPos, torsoFwd, torsoUp, torsoRgt,
                           headPos, headFwd, headUp,
                           hipL, legL.mid, legL.end, shoeMatL,
                           hipR, legR.mid, legR.end, shoeMatR,
                           shoL, armL.mid, armL.end, handMatL,
                           shoR, armR.mid, armR.end, handMatR,
                           elbPoleL, elbPoleR, 0.22f * sprintBlend, 0.0f);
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
        Mat4 frontShoeM = frameFromFwdUp(safeNorm(bRight * (chestSign * 0.92f) + bFwd * 0.36f, bRight), bUp, fSurf);
        Mat4 backShoeM  = frameFromFwdUp(safeNorm(bRight * chestSign, bRight), bUp, bSurf);

        Mat4 shoeMatL = goofy ? backShoeM : frontShoeM;
        Mat4 shoeMatR = goofy ? frontShoeM : backShoeM;
        Vec3 ankL = shoeMatL.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});
        Vec3 ankR = shoeMatR.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});

        Vec3 hipL = pelvisPos - torsoRgt * 0.102f;
        Vec3 hipR = pelvisPos + torsoRgt * 0.102f;
        IKResult legL = solveTwoBoneIK(hipL, ankL, THIGH_LEN, SHIN_LEN, safeNorm(torsoFwd - torsoRgt * 0.2f, torsoFwd));
        IKResult legR = solveTwoBoneIK(hipR, ankR, THIGH_LEN, SHIN_LEN, safeNorm(torsoFwd + torsoRgt * 0.2f, torsoFwd));

        Vec3 shoL = chestPos - torsoRgt * 0.195f - torsoUp * 0.065f;
        Vec3 shoR = chestPos + torsoRgt * 0.195f - torsoUp * 0.065f;

        Vec3 grabPt = bm.transformPoint({0.02f, 0.010f, DECK_HALF_W * chestSign});
        Vec3 wL = goofy ? (grabPt - torsoUp * 0.055f + torsoFwd * 0.03f) : (plantHandPos + skUp * 0.05f);
        Vec3 wR = goofy ? (plantHandPos + skUp * 0.05f) : (grabPt - torsoUp * 0.055f + torsoFwd * 0.03f);
        Vec3 elbPoleL = safeNorm(-torsoFwd - torsoRgt * 0.35f, -torsoFwd);
        Vec3 elbPoleR = safeNorm(-torsoFwd + torsoRgt * 0.35f, -torsoFwd);
        IKResult armL = solveTwoBoneIK(shoL, wL, UARM_LEN, FARM_LEN, elbPoleL);
        IKResult armR = solveTwoBoneIK(shoR, wR, UARM_LEN, FARM_LEN, elbPoleR);

        Mat4 handMatL = frameFromFwdUp(-torsoRgt, safeNorm(armL.end - armL.mid, -skUp), armL.end);
        Mat4 handMatR = frameFromFwdUp( torsoRgt, safeNorm(armR.end - armR.mid, -skUp), armR.end);

        submitFromAnimPose(pelvisPos, chestPos, torsoFwd, torsoUp, torsoRgt,
                           headPos, headFwd, headUp,
                           hipL, legL.mid, legL.end, shoeMatL,
                           hipR, legR.mid, legR.end, shoeMatR,
                           shoL, armL.mid, armL.end, handMatL,
                           shoR, armR.mid, armR.end, handMatR,
                           elbPoleL, elbPoleR, 0.0f, 0.0f);
        return;
    }

    // ========================================================================
    //  MODE C: Full Skateboarding (+ Caveman, Fakie Rollback, Wallride & Skitching!)
    // ========================================================================
    const bool inAir      = (s.state == S_AIR) && !wallriding;
    const bool grinding   = (s.state == S_GRIND);
    const bool manualing  = (s.state == S_MANUAL);
    const bool lipStall   = (s.state == S_LIP);
    const bool onGround   = (s.state == S_GROUND);
    const bool flipping   = inAir && (s.activeFlip != FLIP_NONE) && (s.flipPhase < 0.94f);
    const bool nollieFlip = (s.activeFlip == FLIP_NOLLIE);
    const bool skitching  = s.skitching && onGround && !wallriding;

    float gb = (s.grab != GRAB_NONE) ? clampf(s.grabBlend, 0.0f, 1.0f) : 0.0f;
    float td = clampf(s.throwDownBlend, 0.0f, 1.0f);
    const bool caveman = (td > 0.005f) && (onGround || inAir) && !wallriding && !skitching &&
                         !s.boardSeparate && (gb < 0.05f);
    float tdBoardRel = caveman ? smoothstep(0.26f, 0.92f, td) : 0.0f;

    Mat4 renderBoardMat = bm;
    if (s.boardSeparate && isMatrixValid(s.looseBoardMatrix)) {
        renderBoardMat = s.looseBoardMatrix;
    } else if (caveman && tdBoardRel > 0.001f) {
        // Smooth Caveman / throw-down arc: swings swiftly downward from right-hand carry flat beneath both feet!
        float arcLift = tdBoardRel * 0.48f + std::sin(tdBoardRel * PI) * 0.05f;
        Vec3 tdOffset = skUp * arcLift
                      + skRight * (0.25f * tdBoardRel)
                      + skFwd * (0.14f * tdBoardRel);
        Mat4 tdRot = Mat4::rotateAxis(skFwd, -1.32f * tdBoardRel)
                   * Mat4::rotateAxis(skRight, 0.38f * tdBoardRel);
        renderBoardMat = Mat4::translation(boardPos + tdOffset) * tdRot
                       * Mat4::translation(-boardPos) * bm;
    } else if (s.grab == GRAB_CHRIST_AIR && gb > 0.01f) {
        Vec3 christOffset = skFwd * (0.68f * gb) + skUp * (0.86f * gb) + skRight * (chestSign * 0.14f * gb);
        Mat4 tilt = Mat4::rotateAxis(skRight, -0.35f * gb) * Mat4::rotateAxis(skFwd, chestSign * 1.15f * gb);
        renderBoardMat = Mat4::translation(boardPos + christOffset) * tilt
                       * Mat4::translation(-boardPos) * bm;
    }
    appendBoard(renderBoardMat, s, mats, outItems);

    float ollieCrouch = clampf(s.crouch, 0.0f, 1.0f);
    float landSq      = clampf(std::max(s.landingSquat, s.landingImpact * 0.85f), 0.0f, 1.0f);
    float slideSquat  = s.powersliding ? 0.56f : 0.0f;

    float carve = (std::fabs(s.carveLean) > 1e-4f)
                ? clampf(s.carveLean, -1.0f, 1.0f)
                : clampf(s.lean, -1.0f, 1.0f);
    float toeCarve = carve * chestSign;

    float pushP   = clampf(s.pushPhase, 0.0f, 1.0f);
    float pushImp = clampf(s.pushImpulse, 0.0f, 1.0f);
    float pushBlend = 0.0f;
    if (onGround && s.pushing && !skitching && !caveman) {
        float rampIn  = smoothstep(0.0f, 0.13f, pushP);
        float rampOut = 1.0f - smoothstep(0.84f, 1.0f, pushP);
        pushBlend = clampf(rampIn * rampOut, 0.0f, 1.0f);
    } else if (onGround && pushImp > 0.02f && !skitching && !caveman) {
        pushBlend = pushImp * 0.35f;
    }

    float standUp = (onGround && !s.pushing && !skitching && !caveman)
                  ? smoothstep(0.0f, 1.0f, clampf(s.standUpBlend, 0.0f, 1.0f)) : 0.0f;

    float tuck = clampf(s.speedTuck, 0.0f, 1.0f);
    if (grinding || manualing || lipStall || s.powersliding || flipping || wallriding || skitching || caveman) tuck = 0.0f;
    else if (inAir) tuck *= 0.40f;
    tuck *= (1.0f - pushBlend) * (1.0f - gb) * (1.0f - standUp);

    float wm = clampf(s.windmilling, -1.0f, 1.0f);
    if ((grinding || manualing || lipStall) && std::fabs(s.balance) > 0.50f) {
        float sketch = (std::fabs(s.balance) - 0.50f) * 1.6f;
        float signedSketch = (s.balance >= 0.0f ? 1.0f : -1.0f) * clampf(sketch, 0.0f, 0.85f);
        if (std::fabs(signedSketch) > std::fabs(wm)) wm = signedSketch;
    }
    wm *= (1.0f - tuck) * (1.0f - gb) * (1.0f - standUp) * (skitching ? 0.0f : 1.0f) * (caveman ? (1.0f - td) : 1.0f);
    float wmAbs = std::fabs(wm);

    float footShuf = (onGround && pushBlend < 0.2f && tuck < 0.2f && standUp < 0.1f && !skitching && !caveman)
                   ? clampf(s.footShuffle, 0.0f, 1.0f) : 0.0f;

    // Caveman leg tuck (while board sweeps underneath) -> crisp stomp knee absorption onto grip tape!
    float tdTuck  = 0.0f;
    float tdStomp = 0.0f;
    if (caveman) {
        tdTuck  = smoothstep(0.22f, 0.66f, td) * (0.76f + 0.24f * std::sin(td * PI));
        tdStomp = std::sin(clampf(td / 0.40f, 0.0f, 1.0f) * PI) * (1.0f - smoothstep(0.30f, 0.54f, td));
    }

    float weightX = 0.0f, weightZ = 0.0f, extraCrouch = 0.0f, torsoTwistAdd = 0.0f, shoulderDip = 0.0f;

    if (wallriding) {
        extraCrouch = 0.32f;
        weightX = 0.04f;
        torsoTwistAdd = -wallSide * 0.22f;
    } else if (skitching) {
        extraCrouch = 0.42f;
        weightX = 0.14f;
        shoulderDip = 0.18f;
    } else if (grinding) {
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

    if (caveman) {
        extraCrouch += 0.22f * td + 0.30f * tdStomp;
        weightX     += 0.055f * td;
        shoulderDip += 0.10f * td;
    } else if (s.isFakie && onGround && pushBlend < 0.1f && tuck < 0.1f) {
        // Subtle athletic weight lead down the new Fakie downhill direction
        weightX += 0.025f;
    }

    if (pushBlend > 0.005f || pushImp > 0.01f) {
        float pushDir = s.mongoPush ? -1.0f : 1.0f;
        weightX += pushDir * (0.135f * pushBlend + 0.045f * pushImp);
        weightZ -= chestSign * (0.045f * pushBlend);
        torsoTwistAdd += -chestSign * 0.18f * std::sin(pushP * TAU) * pushBlend;
    }
    if (tuck > 0.01f) {
        weightX = lerpf(weightX, -0.095f, tuck);
        shoulderDip = lerpf(shoulderDip, 0.14f, tuck);
    }
    weightZ -= wm * 0.048f;

    float grabHipDrop = 0.0f, grabPitchAdd = 0.0f;
    if (gb > 0.01f) {
        switch (s.grab) {
        case GRAB_CHRIST_AIR: grabHipDrop = -0.18f * gb; break;
        case GRAB_SUPERDUDE:  grabHipDrop =  0.22f * gb; grabPitchAdd = 0.65f * gb; weightX -= 0.18f * gb; break;
        case GRAB_NOSE:
        case GRAB_ROCKET:     grabHipDrop =  0.34f * gb; grabPitchAdd = 0.48f * gb; weightX += 0.15f * gb; break;
        case GRAB_TAIL:
        case GRAB_BENIHANA:   grabHipDrop =  0.32f * gb; grabPitchAdd = 0.42f * gb; weightX -= 0.14f * gb; break;
        case GRAB_METHOD:     grabHipDrop =  0.36f * gb; grabPitchAdd = 0.22f * gb; weightZ -= 0.10f * chestSign * gb; break;
        default:              grabHipDrop =  0.36f * gb; grabPitchAdd = 0.46f * gb; break;
        }
    }

    // 3. Sneaker Placement (authentic Fakie tail-lead stance keeps feet <1cm across 180-deg ramp rollback!)
    float frontFootX = s.isFakie ? 0.238f : 0.195f;
    float backFootX  = s.isFakie ? -0.205f : -0.250f;
    if (pushBlend > 0.01f && !s.mongoPush) frontFootX = lerpf(frontFootX, 0.145f, pushBlend);
    if (tuck > 0.01f) { frontFootX = lerpf(frontFootX, 0.205f, tuck); backFootX = lerpf(backFootX, -0.275f, tuck); }
    if (skitching)    { frontFootX = 0.225f; backFootX = -0.265f; }
    if (manualing) {
        if (s.manualPitch > 0.0f) { frontFootX = 0.21f; backFootX = -0.305f; }
        else                      { frontFootX = 0.305f; backFootX = -0.21f; }
    } else if (grinding) {
        if (s.grind == GRIND_NOSESLIDE || s.grind == GRIND_NOSEBLUNT) frontFootX = 0.28f;
        if (s.grind == GRIND_TAILSLIDE || s.grind == GRIND_BLUNTSLIDE) backFootX = -0.29f;
    }

    float shufLiftF = 0.0f, shufLiftB = 0.0f, shufAngF = 0.0f, shufAngB = 0.0f;
    if (footShuf > 0.01f) {
        float beatF = std::max(0.0f,  std::sin(footShuf * TAU));
        float beatB = std::max(0.0f, -std::sin(footShuf * TAU));
        frontFootX += 0.022f * beatF; backFootX -= 0.022f * beatB;
        shufLiftF = 0.028f * beatF; shufLiftB = 0.028f * beatB;
        shufAngF  =  0.18f * beatF; shufAngB  = -0.16f * beatB;
    }

    // During Caveman throw-down, anchor target feet over bm (not the board swinging out of right hand!)
    const Mat4& footBoardMat = caveman ? bm : renderBoardMat;
    auto shoeOnDeck = [&](float fx, float fz, float yawOffset, float liftOff) -> Mat4 {
        float y = upsideDown ? (deckBotY(fx, fz) - 0.004f) : deckTopY(fx, fz);
        Vec3 nLocal = upsideDown ? -deckTopNormal(fx, fz) : deckTopNormal(fx, fz);
        Vec3 pWorld = footBoardMat.transformPoint({fx, y, fz});
        Vec3 nWorld = safeNorm(footBoardMat.transformDir(nLocal), skUp);
        if (nWorld.dot(skUp) < 0.0f) nWorld = -nWorld;
        pWorld += nWorld * liftOff;
        Vec3 fLocal = Vec3(std::sin(yawOffset), 0.0f, chestSign * std::cos(yawOffset)).normalized();
        Vec3 fWorld = safeNorm(footBoardMat.transformDir(fLocal), skRight * chestSign);
        return frameFromFwdUp(fWorld, nWorld, pWorld);
    };

    float frontAngle = (s.isFakie ? 0.24f : 0.36f) + shufAngF;
    float backAngle  = (s.isFakie ? -0.18f : -0.10f) + shufAngB;
    if (pushBlend > 0.01f && !s.mongoPush) frontAngle = lerpf(frontAngle, 1.38f, pushBlend);
    if (pushBlend > 0.01f &&  s.mongoPush) backAngle  = lerpf(backAngle,  1.32f, pushBlend);
    if (tuck > 0.01f) { frontAngle = lerpf(frontAngle, 0.88f, tuck); backAngle = lerpf(backAngle, 0.52f, tuck); }
    if (skitching)    { frontAngle = 0.92f; backAngle = 0.55f; }

    Mat4 frontShoeM = shoeOnDeck(frontFootX,  0.008f * chestSign, frontAngle, shufLiftF);
    Mat4 backShoeM  = shoeOnDeck(backFootX,  -0.006f * chestSign, backAngle,  shufLiftB);

    if (tuck > 0.02f) {
        backShoeM = backShoeM * Mat4::translation({0.0f, 0.014f * tuck, 0.0f}) * Mat4::rotateZ(-0.24f * tuck);
    }
    if (s.popPhase > 0.01f && !inAir && !wallriding && !caveman) {
        float pp = std::sin(clampf(s.popPhase, 0.0f, 1.0f) * PI);
        frontShoeM = shoeOnDeck(frontFootX + 0.045f * pp, 0.008f * chestSign, frontAngle + 0.16f * pp, 0.028f * pp)
                   * Mat4::rotateX(chestSign * 0.18f * pp);
        backShoeM  = shoeOnDeck(backFootX - 0.020f * pp, -0.006f * chestSign, backAngle, 0.0f)
                   * Mat4::rotateZ(-0.22f * pp);
    }

    // 3a. 4-Phase Authentic Push Stride
    float pushArmCycle = 0.0f, pushReach = 0.0f;
    if (pushBlend > 0.005f && s.pushing && !skitching) {
        float p = pushP;
        float sweepX = 0.0f, swingLift = 0.0f, footPitch = 0.0f;
        if (p < 0.22f) {
            float t1 = smoothstep(0.0f, 0.22f, p);
            sweepX = lerpf(-0.22f, 0.28f, t1);
            swingLift = std::sin(t1 * PI) * 0.115f;
            footPitch = std::sin(t1 * PI) * 0.16f;
        } else if (p < 0.58f) {
            float t2 = clampf((p - 0.22f) / 0.36f, 0.0f, 1.0f);
            sweepX = lerpf(0.28f, -0.56f, t2 * (0.82f + 0.18f * t2));
            float toeOff = smoothstep(0.72f, 1.0f, t2);
            swingLift = 0.060f * toeOff;
            footPitch = -0.70f * toeOff; // rolls off over the toes
        } else if (p < 0.82f) {
            float t3 = clampf((p - 0.58f) / 0.24f, 0.0f, 1.0f);
            float extArc = std::sin(t3 * PI);
            sweepX = lerpf(-0.56f, -0.32f, t3) - 0.06f * extArc;
            swingLift = lerpf(0.060f, 0.125f, t3) + 0.120f * extArc;
            footPitch = lerpf(-0.70f, -0.16f, t3) - 0.25f * extArc;
        } else {
            float t4 = clampf((p - 0.82f) / 0.18f, 0.0f, 1.0f);
            sweepX = lerpf(-0.32f, s.mongoPush ? frontFootX : backFootX, t4);
            swingLift = lerpf(0.125f, 0.025f, t4);
            footPitch = lerpf(-0.16f, 0.0f, t4);
        }
        pushArmCycle = clampf(-sweepX / 0.50f, -1.0f, 1.0f);
        pushReach = clampf(-sweepX / 0.56f, 0.0f, 1.0f) * pushBlend;

        Vec3 groundAnchor(s.pos.x, s.groundHeight, s.pos.z);
        Vec3 pushWorldPos = groundAnchor + skFwd * sweepX + skRight * (chestSign * 0.245f) + skUp * (swingLift + 0.003f);
        Vec3 pushFwd = safeNorm(skFwd + skUp * footPitch, skFwd);
        Mat4& targetFoot = s.mongoPush ? frontShoeM : backShoeM;
        Vec3 origP = targetFoot.transformPoint({0, 0, 0});
        Vec3 origF = safeNorm(targetFoot.transformDir({1, 0, 0}), skFwd);
        targetFoot = frameFromFwdUp(safeNorm(origF.lerp(pushFwd, pushBlend), pushFwd), skUp, origP.lerp(pushWorldPos, pushBlend));
    }

    // 3b. Procedural Get-Up Recovery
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

    // 3b2. V4 Caveman Throw-Down Leg Tuck -> Crisp Stomp onto Grip Tape!
    if (caveman && tdTuck > 0.005f) {
        Vec3 fBaseP = frontShoeM.transformPoint({0, 0, 0});
        Vec3 bBaseP = backShoeM.transformPoint({0, 0, 0});
        // Tuck both sneakers cleanly clear above & slightly left of the board swinging down from the right hand!
        Vec3 fTuckP = fBaseP + skUp * (0.24f * tdTuck) + skFwd * (0.06f * tdTuck) - skRight * (0.045f * tdTuck);
        Vec3 bTuckP = bBaseP + skUp * (0.22f * tdTuck) - skFwd * (0.05f * tdTuck) - skRight * (0.025f * tdTuck);
        Vec3 fBaseDir = safeNorm(frontShoeM.transformDir({1, 0, 0}), skRight * chestSign);
        Vec3 bBaseDir = safeNorm(backShoeM.transformDir({1, 0, 0}), skRight * chestSign);
        Vec3 fTuckDir = safeNorm(fBaseDir.lerp(skFwd, tdTuck * 0.58f), fBaseDir);
        Vec3 bTuckDir = safeNorm(bBaseDir.lerp(skFwd, tdTuck * 0.48f), bBaseDir);
        frontShoeM = frameFromFwdUp(fTuckDir, skUp, fTuckP) * Mat4::rotateZ(-0.24f * tdTuck);
        backShoeM  = frameFromFwdUp(bTuckDir, skUp, bTuckP) * Mat4::rotateZ(-0.30f * tdTuck);
    }

    // 3c. Mid-Air Flips & Grabs
    float flipKneeLift = 0.0f;
    if (inAir && !caveman) {
        if (s.hippieJump) {
            Vec3 fAir = s.pos + skFwd * 0.19f + skUp * 0.16f;
            Vec3 bAir = s.pos - skFwd * 0.21f + skUp * 0.14f;
            frontShoeM = frameFromFwdUp(safeNorm(skRight * (chestSign * 0.85f) + skFwd * 0.50f, skRight), skUp, fAir);
            backShoeM  = frameFromFwdUp(safeNorm(skRight * (chestSign * 0.95f) - skFwd * 0.15f, skRight), skUp, bAir);
        } else if (flipping) {
            float fp = clampf(s.flipPhase, 0.0f, 1.0f);
            float detachEnv  = std::sin(clampf(fp / 0.88f, 0.0f, 1.0f) * PI);
            float catchBlend = smoothstep(0.68f, 0.93f, fp);
            float flickPulse = std::sin(clampf(fp / 0.44f, 0.0f, 1.0f) * PI);
            float popSnap    = 1.0f - smoothstep(0.0f, 0.22f, fp);
            flipKneeLift     = flickPulse * (1.0f - catchBlend);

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

            Vec3 fBase = boardPos + skFwd * (frontFootX + (nollieFlip ? -0.05f : 0.125f * flickPulse))
                       + skRight * (flickZ * flickPulse) + skUp * (0.225f * detachEnv + 0.055f);
            Vec3 bBase = boardPos + skFwd * (backFootX - (nollieFlip ? 0.11f * flickPulse : 0.045f * flickPulse))
                       + skUp * (0.175f * detachEnv + 0.040f - 0.055f * popSnap);
            Vec3 fP = fBase.lerp(frontShoeM.transformPoint({0, 0, 0}), catchBlend);
            Vec3 bP = bBase.lerp(backShoeM.transformPoint({0, 0, 0}),  catchBlend);

            Vec3 fDir = safeNorm(skRight * (chestSign * 0.82f) + skFwd * (0.52f + 0.24f * flickPulse) - skUp * (0.34f * flickPulse), skRight * chestSign);
            Vec3 bDir = safeNorm(skRight * (chestSign * 0.94f) - skFwd * 0.18f - skUp * (0.26f * detachEnv + 0.24f * popSnap), skRight * chestSign);
            frontShoeM = frameFromFwdUp(fDir, skUp, fP) * Mat4::rotateX(chestSign * activeFlick * 0.65f) * Mat4::rotateZ(-std::fabs(activeFlick) * 0.36f);
            backShoeM  = frameFromFwdUp(bDir, skUp, bP) * Mat4::rotateZ(-0.22f * popSnap);
        } else if (s.body.slide > 0.02f && gb < 0.05f) {
            // The front foot rolls over and drags towards the nose, the back foot leaves the tail
            const float k = s.body.slide;
            const bool nose = (s.activeFlip == FLIP_NOLLIE);
            Mat4& drag = nose ? backShoeM : frontShoeM;
            const float x = nose ? backFootX - 0.085f * k : frontFootX + 0.085f * k;
            drag = shoeOnDeck(x, 0.0f, (nose ? backAngle : frontAngle) + (nose ? -0.20f : 0.25f) * k, 0.010f * k)
                 * Mat4::rotateX(chestSign * 0.42f * k);
            Mat4& pop = nose ? frontShoeM : backShoeM;
            pop = Mat4::translation(skUp * (0.045f * k)) * pop * Mat4::rotateZ(-0.30f * k);
        } else if (std::fabs(s.flickAnkle) > 0.03f && gb < 0.05f) {
            float fa = clampf(s.flickAnkle, -1.0f, 1.0f);
            frontShoeM = frontShoeM * Mat4::rotateX(chestSign * fa * 0.45f) * Mat4::rotateZ(-std::fabs(fa) * 0.22f);
        }

        if (gb > 0.01f) {
            if (s.grab == GRAB_BENIHANA || s.grab == GRAB_ONE_FOOT) {
                Vec3 kickPos = boardPos - skFwd * 0.34f - skUp * 0.24f + skRight * (chestSign * 0.22f);
                backShoeM = frameFromFwdUp(safeNorm(skRight * (chestSign * 0.6f) - skFwd * 0.4f - skUp * 0.65f, skRight),
                                           skUp, backShoeM.transformPoint({0, 0, 0}).lerp(kickPos, gb));
            } else if (s.grab == GRAB_NO_FOOT) {
                Vec3 fKick = boardPos + skFwd * 0.32f - skUp * 0.16f + skRight * (chestSign * 0.24f);
                Vec3 bKick = boardPos - skFwd * 0.32f - skUp * 0.16f - skRight * (chestSign * 0.24f);
                Vec3 dir = safeNorm(skRight * chestSign - skUp * 0.5f, skRight);
                frontShoeM = frameFromFwdUp(dir, skUp, frontShoeM.transformPoint({0, 0, 0}).lerp(fKick, gb));
                backShoeM  = frameFromFwdUp(dir, skUp, backShoeM.transformPoint({0, 0, 0}).lerp(bKick, gb));
            } else if (s.grab == GRAB_CHRIST_AIR) {
                Vec3 fHang = boardPos + skFwd * 0.06f - skUp * 0.05f;
                Vec3 bHang = boardPos - skFwd * 0.06f - skUp * 0.05f;
                Vec3 toeDown = safeNorm(skRight * (chestSign * 0.6f) - skUp * 0.78f, -skUp);
                frontShoeM = frameFromFwdUp(toeDown, skUp, frontShoeM.transformPoint({0, 0, 0}).lerp(fHang, gb));
                backShoeM  = frameFromFwdUp(toeDown, skUp, backShoeM.transformPoint({0, 0, 0}).lerp(bHang, gb));
            } else if (s.grab == GRAB_SUPERDUDE) {
                Vec3 fSup = boardPos - skFwd * 0.62f + skUp * 0.48f + skRight * (chestSign * 0.12f);
                Vec3 bSup = boardPos - skFwd * 0.68f + skUp * 0.46f - skRight * (chestSign * 0.12f);
                Vec3 toeBack = safeNorm(-skFwd * 0.90f - skUp * 0.35f, -skFwd);
                frontShoeM = frameFromFwdUp(toeBack, skUp, frontShoeM.transformPoint({0, 0, 0}).lerp(fSup, gb));
                backShoeM  = frameFromFwdUp(toeBack, skUp, backShoeM.transformPoint({0, 0, 0}).lerp(bSup, gb));
            }
        }
    }

    Mat4 shoeMatL = goofy ? backShoeM : frontShoeM;
    Mat4 shoeMatR = goofy ? frontShoeM : backShoeM;
    Vec3 ankL = shoeMatL.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});
    Vec3 ankR = shoeMatR.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});

    // 4. Pelvis, Spine, Torso & Head Kinematics
    Vec3 feetMid = (ankL + ankR) * 0.5f;
    const bool airBody = inAir && !caveman && !s.hippieJump;
    float airTuck = (inAir && !airBody) ? 0.24f : 0.0f;
    if (s.grab == GRAB_CHRIST_AIR && gb > 0.01f) airTuck *= (1.0f - gb);

    float hipH = 0.845f
               - ollieCrouch * 0.37f - landSq * 0.40f - slideSquat * 0.28f - extraCrouch * 0.22f
               - airTuck * 0.44f - grabHipDrop - std::fabs(carve) * 0.075f * (1.0f - tuck * 0.5f)
               - pushBlend * 0.055f - pushReach * 0.050f - pushImp * 0.020f + std::sin(footShuf * PI) * 0.022f;
    // Airborne the hips follow their own arc while the board is pulled up to them
    if (airBody && gb < 0.99f) {
        const float legs = lerpf(0.875f, 0.545f, s.body.legTuck);
        hipH = lerpf(std::min(hipH + 0.03f, legs), hipH, gb);
    }
    hipH -= s.body.drop;
    if (tuck > 0.01f)    hipH = lerpf(hipH, 0.43f, tuck);
    if (skitching)       hipH = 0.50f;
    if (standUp > 0.01f) hipH = lerpf(hipH, 0.40f, standUp);
    hipH = clampf(hipH, 0.36f, 0.88f);
    if (s.grab == GRAB_CHRIST_AIR && gb > 0.01f) hipH = lerpf(hipH, 0.86f, gb);

    Vec3 pelvisOrigin = (inAir && !s.hippieJump) ? boardPos : (feetMid - skUp * ANKLE_HEIGHT);
    if (s.hippieJump) pelvisOrigin = s.pos + skUp * 0.12f;
    if (caveman && tdTuck > 0.005f) {
        // Keep pelvis anchored over deck (+ gentle hop-on lift) so knees visibly tuck up while board sweeps under!
        Vec3 deckBase = boardPos - skUp * (inAir ? 0.0f : 0.0755f);
        pelvisOrigin = pelvisOrigin.lerp(deckBase + skUp * (0.10f * tdTuck), tdTuck);
    }

    Vec3 pelvisPos = pelvisOrigin + skUp * hipH + skFwd * (weightX + s.body.hipShift) + skRight * (weightZ + carve * 0.155f);
    if (s.powersliding) pelvisPos -= skRight * (chestSign * 0.11f);

    // Smooth Fakie / Ramp Rollback torso stance orientation:
    // Near zero speed on a ramp/transition, gently square the torso toward pure sideways so
    // flipping 180-deg into Fakie/Switch on rollback mirrors seamlessly without a world-space body snap!
    float slopeAmt = smoothstep(0.992f, 0.935f, safeNorm(s.supportNormal, Vec3(0, 1, 0)).y);
    float rampApexFactor = (onGround && !caveman && !s.powersliding && !s.reverting)
                         ? ((1.0f - smoothstep(0.45f, 2.4f, s.speed)) * slopeAmt) : 0.0f;
    float stanceSideAngle = s.isFakie ? 1.10f : 1.18f;
    stanceSideAngle = lerpf(stanceSideAngle, 1.44f, rampApexFactor);
    if (footShuf > 0.01f) {
        stanceSideAngle = lerpf(stanceSideAngle, 1.32f, std::sin(footShuf * PI) * 0.55f);
    }

    float baseSideYaw = chestSign * stanceSideAngle + torsoTwistAdd + s.body.twist * (1.0f - 0.6f * gb);
    if (s.reverting)    baseSideYaw += chestSign * 0.42f;
    if (s.powersliding) baseSideYaw -= chestSign * 0.34f;
    if (toeCarve < -0.15f) baseSideYaw += toeCarve * 0.16f;
    if (pushBlend > 0.01f) baseSideYaw = lerpf(baseSideYaw, chestSign * 0.28f, pushBlend);
    if (tuck > 0.01f)      baseSideYaw = lerpf(baseSideYaw, chestSign * 0.20f, tuck);
    if (skitching)         baseSideYaw = chestSign * 0.34f; // open chest toward rear bumper!
    if (standUp > 0.01f)   baseSideYaw = lerpf(baseSideYaw, chestSign * 0.52f, standUp);
    if (caveman)           baseSideYaw = lerpf(baseSideYaw, chestSign * 0.24f, smoothstep(0.14f, 0.95f, td));
    if (s.grab == GRAB_SUPERDUDE && gb > 0.01f) baseSideYaw = lerpf(baseSideYaw, 0.0f, gb);

    Vec3 flatChestFwd = safeNorm(skFwd * std::cos(baseSideYaw) + skRight * std::sin(baseSideYaw), skFwd);

    float forwardPitch = 0.075f + s.body.pitch + ollieCrouch * 0.50f + landSq * 0.46f + slideSquat * 0.24f
                       + extraCrouch * 0.24f + grabPitchAdd + pushBlend * 0.24f
                       + pushImp * 0.10f + std::max(0.0f, toeCarve) * 0.14f;
    if (caveman)         forwardPitch += 0.28f * td + 0.14f * tdStomp;
    if (tuck > 0.01f)    forwardPitch = lerpf(forwardPitch, 1.06f, tuck);
    if (skitching)       forwardPitch = 0.72f;
    if (standUp > 0.01f) forwardPitch = lerpf(forwardPitch, 0.78f, standUp);
    if (s.grab == GRAB_CHRIST_AIR && gb > 0.01f) forwardPitch = lerpf(forwardPitch, -0.08f, gb);
    forwardPitch = clampf(forwardPitch, -0.25f, 1.18f);

    float sideRoll = s.body.roll + carve * 0.24f + (grinding ? s.balance * 0.15f : 0.0f) + wm * 0.14f;
    Vec3 torsoUp = safeNorm(skUp * std::cos(forwardPitch * 0.75f) + flatChestFwd * std::sin(forwardPitch)
                          + skRight * sideRoll + skFwd * shoulderDip, skUp);
    Vec3 torsoRgt = safeNorm(flatChestFwd.cross(torsoUp), skRight);
    Vec3 torsoFwd = safeNorm(torsoUp.cross(torsoRgt), flatChestFwd);

    Vec3 chestPos = pelvisPos + torsoUp * SPINE_LEN;

    // Clean over-the-lead-shoulder head gaze down the travel direction (incl. Fakie / ramp rollback!)
    float leadHeadShift = (s.isFakie || s.isSwitch) ? 0.015f : 0.008f;
    Vec3 headPos = chestPos + torsoUp * 0.165f + torsoFwd * 0.012f + skFwd * leadHeadShift;
    float lookPitchDown = flipping ? 0.36f : (grinding ? 0.24f : (standUp > 0.1f ? 0.35f * standUp : (caveman ? 0.26f * td : 0.08f)));
    Vec3 lookDir = skFwd;
    // Defensive fallback: if rolling rapidly backward in Fakie before yaw has flipped, look down actual travel vector
    Vec3 horizVel(s.vel.x, 0.0f, s.vel.z);
    if (s.isFakie && !s.powersliding && !s.reverting && horizVel.len2() > 1.44f) {
        Vec3 hDir = horizVel.normalized();
        if (hDir.dot(skFwd) < -0.55f) {
            lookDir = safeNorm(hDir - skUp * hDir.dot(skUp), -skFwd);
        }
    }
    Vec3 lookTarget = lookDir + skRight * (carve * 0.42f) - skUp * lookPitchDown;
    if (tuck > 0.01f) {
        lookTarget = lookTarget.lerp(skFwd + skRight * (carve * 0.38f) + skUp * 0.06f, tuck);
    }
    if (skitching) lookTarget = skFwd + skUp * 0.14f + skRight * (carve * 0.28f);
    if (gb > 0.2f && s.grab != GRAB_CHRIST_AIR) lookTarget -= skUp * (0.28f * gb);
    Vec3 headFwd = safeNorm(lookTarget, skFwd);
    Vec3 headUp  = safeNorm(skUp.lerp(torsoUp, lerpf(0.45f, 0.12f, std::max(tuck, skitching ? 0.8f : 0.0f))), skUp);

    // 5. Analytical 2-Bone Leg IK
    Vec3 hipL = pelvisPos - torsoRgt * 0.102f - torsoUp * 0.025f;
    Vec3 hipR = pelvisPos + torsoRgt * 0.102f - torsoUp * 0.025f;
    Vec3 kneePoleL = safeNorm(torsoFwd - torsoRgt * 0.24f, torsoFwd);
    Vec3 kneePoleR = safeNorm(torsoFwd + torsoRgt * 0.24f, torsoFwd);
    if (pushBlend > 0.01f) {
        kneePoleL = safeNorm(kneePoleL.lerp(skFwd - skRight * (0.12f * chestSign), pushBlend * 0.85f), skFwd);
        kneePoleR = safeNorm(kneePoleR.lerp(skFwd + skRight * (0.12f * chestSign), pushBlend * 0.85f), skFwd);
    }
    if (caveman && tdTuck > 0.01f) {
        Vec3 cavKnee = safeNorm(skFwd + skUp * 0.34f, skFwd);
        kneePoleL = safeNorm(kneePoleL.lerp(cavKnee - skRight * 0.10f, tdTuck * 0.78f), cavKnee);
        kneePoleR = safeNorm(kneePoleR.lerp(cavKnee + skRight * 0.10f, tdTuck * 0.78f), cavKnee);
    }
    if (tuck > 0.01f || skitching) {
        float kb = skitching ? 0.88f : (tuck * 0.85f);
        Vec3 tuckKnee = safeNorm(skFwd + skUp * 0.22f, skFwd);
        kneePoleL = safeNorm(kneePoleL.lerp(tuckKnee - skRight * 0.08f, kb), tuckKnee);
        kneePoleR = safeNorm(kneePoleR.lerp(tuckKnee + skRight * 0.08f, kb), tuckKnee);
    }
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

    // 6. Dynamic Arms, Clavicle Protraction, Caveman Throw-Down Release, Skitching, Wallride & Exact Grab IK!
    Vec3 baseShoL = chestPos - torsoRgt * 0.195f - torsoUp * 0.065f;
    Vec3 baseShoR = chestPos + torsoRgt * 0.195f - torsoUp * 0.065f;

    float spread = 0.23f + std::fabs(carve) * 0.22f + landSq * 0.24f + wmAbs * 0.26f
                 + (grinding || manualing || lipStall ? 0.12f : 0.0f) + (inAir ? 0.05f : 0.0f);
    float armDrop = 0.36f - (grinding || manualing ? 0.05f : 0.0f) - (inAir ? 0.04f : 0.0f)
                  - wmAbs * 0.14f - landSq * 0.06f;
    float balWave = (grinding || manualing || lipStall) ? s.balance * 0.26f : (carve * 0.14f);

    float pushSwingLead  = (pushBlend > 0.01f) ? ( pushArmCycle * 0.17f * pushBlend) : 0.0f;
    float pushSwingTrail = (pushBlend > 0.01f) ? (-pushArmCycle * 0.22f * pushBlend) : 0.0f;
    float pushLiftLead   = (pushBlend > 0.01f) ? (std::max(0.0f,  pushArmCycle) * 0.05f * pushBlend) : 0.0f;
    float pushLiftTrail  = (pushBlend > 0.01f) ? (std::max(0.0f, -pushArmCycle) * 0.10f * pushBlend) : 0.0f;
    if (s.mongoPush) { std::swap(pushSwingLead, pushSwingTrail); std::swap(pushLiftLead, pushLiftTrail); }

    float pSwingL = goofy ? pushSwingTrail : pushSwingLead;
    float pSwingR = goofy ? pushSwingLead  : pushSwingTrail;
    float pLiftL  = goofy ? pushLiftTrail  : pushLiftLead;
    float pLiftR  = goofy ? pushLiftLead   : pushLiftTrail;

    Vec3 wmOffL(0, 0, 0), wmOffR(0, 0, 0);
    if (wmAbs > 0.01f) {
        float wmPhase = wm * 5.2f + s.balance * 4.2f + s.airTime * 7.2f + s.wheelSpin * 0.22f;
        float sW = std::sin(wmPhase), cW = std::cos(wmPhase);
        wmOffL = skUp * ( sW * 0.22f * wmAbs + wm * 0.20f) + torsoFwd * ( cW * 0.19f * wmAbs);
        wmOffR = skUp * (-sW * 0.22f * wmAbs - wm * 0.20f) + torsoFwd * (-cW * 0.19f * wmAbs);
    }

    Vec3 freeWristL = baseShoL - torsoRgt * spread - skUp * (armDrop - balWave - pLiftL)
                    + torsoFwd * (0.14f + ollieCrouch * 0.14f + landSq * 0.08f) + skFwd * pSwingL + wmOffL;
    Vec3 freeWristR = baseShoR + torsoRgt * spread - skUp * (armDrop + balWave - pLiftR)
                    + torsoFwd * (0.14f + ollieCrouch * 0.14f + landSq * 0.08f) + skFwd * pSwingR + wmOffR;

    // Spring offsets: x away from the body, y up, z where the chest points
    if (!skitching && !caveman) {
        const float w = (1.0f - tuck) * (1.0f - gb) * (1.0f - 0.55f * pushBlend) * (1.0f - standUp);
        const Vec3& hl = goofy ? s.body.trail : s.body.lead;
        const Vec3& hr = goofy ? s.body.lead : s.body.trail;
        freeWristL += (-torsoRgt * hl.x + skUp * hl.y + torsoFwd * hl.z) * w;
        freeWristR += ( torsoRgt * hr.x + skUp * hr.y + torsoFwd * hr.z) * w;
    }

    if (toeCarve > 0.35f && tuck < 0.2f && !grinding && !manualing && !skitching && !caveman) {
        float tc = smoothstep(0.35f, 1.0f, toeCarve);
        Vec3& trailW = goofy ? freeWristL : freeWristR;
        trailW = trailW - skUp * (0.12f * tc) + skRight * (chestSign * 0.10f * tc);
    }
    if (s.powersliding) {
        Vec3& trailW = goofy ? freeWristL : freeWristR;
        trailW = pelvisPos - skFwd * 0.22f - skUp * 0.32f - skRight * (chestSign * 0.25f);
    }
    if (ollieCrouch > 0.32f && landSq < 0.35f && !grinding && !manualing && gb < 0.1f && tuck < 0.1f && !skitching && !caveman) {
        float cBlend = smoothstep(0.32f, 0.95f, ollieCrouch) * 0.55f * (1.0f - landSq);
        freeWristL = freeWristL.lerp(legL.mid + torsoFwd * 0.10f + skUp * 0.08f, cBlend);
        freeWristR = freeWristR.lerp(legR.mid + torsoFwd * 0.10f + skUp * 0.08f, cBlend);
    }
    if (s.popPhase > 0.05f && !inAir && !wallriding && !caveman) {
        float pp = std::sin(clampf(s.popPhase, 0.0f, 1.0f) * PI);
        freeWristL += skUp * (0.26f * pp) - torsoRgt * (0.13f * pp);
        freeWristR += skUp * (0.26f * pp) + torsoRgt * (0.13f * pp);
    }
    if (standUp > 0.01f) {
        Vec3& leadW  = goofy ? freeWristR : freeWristL;
        Vec3& trailW = goofy ? freeWristL : freeWristR;
        Vec3 frontKnee = goofy ? legR.mid : legL.mid;
        Vec3 pushGround = Vec3(s.pos.x, s.groundHeight + 0.08f, s.pos.z) - skFwd * 0.08f + skRight * (chestSign * 0.36f);
        leadW  = leadW.lerp(frontKnee + torsoFwd * 0.06f + skUp * 0.05f, smoothstep(0.15f, 0.85f, standUp) * 0.85f);
        trailW = trailW.lerp(pushGround, smoothstep(0.35f, 1.0f, standUp) * 0.80f);
    }

    // V3 Wallride Arms: wall-side hand reaches subtly toward wall surface while outside arm flares for balance!
    if (wallriding) {
        Vec3 wallDir = skRight * wallSide;
        bool leftNearWall = (torsoRgt.dot(wallDir) < 0.0f);
        if (leftNearWall) {
            freeWristL = baseShoL + wallDir * 0.34f + skFwd * 0.22f - skUp * 0.16f;
            freeWristR = baseShoR - wallDir * 0.44f - skFwd * 0.12f + skUp * 0.18f;
        } else {
            freeWristR = baseShoR + wallDir * 0.34f + skFwd * 0.22f - skUp * 0.16f;
            freeWristL = baseShoL - wallDir * 0.44f - skFwd * 0.12f + skUp * 0.18f;
        }
    }

    // V3 Skitching Arms: BOTH hands reach straight forward to grip the moving car's rear bumper!
    if (skitching) {
        Vec3 bumperAnchor = chestPos + skFwd * 0.50f - skUp * 0.14f;
        freeWristL = bumperAnchor - skRight * 0.17f;
        freeWristR = bumperAnchor + skRight * 0.17f;
    }

    // Downhill Speed Tuck behind-back arms
    const bool showBackpack = s.hasBackpack && (((s.outfitIdx % 4) + 4) % 4 >= 2);
    if (tuck > 0.01f) {
        float backOffset = showBackpack ? -0.01f : 0.07f;
        Vec3 tuckWristL = pelvisPos - torsoFwd * 0.165f + torsoUp * backOffset - torsoRgt * 0.095f;
        Vec3 tuckWristR = pelvisPos - torsoFwd * 0.165f + torsoUp * backOffset + torsoRgt * 0.095f;
        freeWristL = freeWristL.lerp(tuckWristL, tuck);
        freeWristR = freeWristR.lerp(tuckWristR, tuck);
    }

    // Exact Grab Hand-IK (all 15 GrabKind values)
    bool grabLead = false, grabTrail = false;
    Vec3 leadDeckPt(0, 0, 0), trailDeckPt(0, 0, 0), offArmStyle(0, 0, 0);
    float toeZ = DECK_HALF_W * chestSign, heelZ = -DECK_HALF_W * chestSign;

    if (gb > 0.01f) {
        switch (s.grab) {
        case GRAB_INDY:      grabTrail = true; trailDeckPt = {0.03f, deckTopY(0.03f, toeZ), toeZ}; offArmStyle = skUp * 0.34f + skFwd * 0.25f; break;
        case GRAB_MELON:     grabLead  = true; leadDeckPt  = {-0.02f, deckTopY(-0.02f, heelZ), heelZ}; offArmStyle = skUp * 0.36f - skFwd * 0.28f; break;
        case GRAB_MUTE:      grabLead  = true; leadDeckPt  = {0.09f, deckTopY(0.09f, toeZ), toeZ}; offArmStyle = skUp * 0.38f - skFwd * 0.24f; break;
        case GRAB_STALEFISH: grabTrail = true; trailDeckPt = {-0.06f, deckTopY(-0.06f, heelZ), heelZ}; offArmStyle = skUp * 0.34f + skFwd * 0.30f; break;
        case GRAB_NOSE:      grabLead  = true; leadDeckPt  = {DECK_NOSE_X - 0.01f, deckTopY(DECK_NOSE_X - 0.01f, 0.0f), 0.0f}; offArmStyle = skUp * 0.32f - skFwd * 0.32f; break;
        case GRAB_TAIL:
        case GRAB_BENIHANA:  grabTrail = true; trailDeckPt = {DECK_TAIL_X + 0.01f, deckTopY(DECK_TAIL_X + 0.01f, 0.0f), 0.0f}; offArmStyle = skUp * 0.38f + skFwd * 0.30f; break;
        case GRAB_METHOD:    grabLead  = true; leadDeckPt  = {-0.04f, deckTopY(-0.04f, heelZ), heelZ}; offArmStyle = skUp * 0.48f - skFwd * 0.26f - skRight * (chestSign * 0.18f); break;
        case GRAB_JAPAN:     grabLead  = true; leadDeckPt  = {0.06f, deckTopY(0.06f, toeZ), toeZ}; offArmStyle = skUp * 0.44f - skFwd * 0.22f; break;
        case GRAB_ROCKET:    grabLead = grabTrail = true;
                             leadDeckPt  = {DECK_NOSE_X - 0.03f, deckTopY(DECK_NOSE_X - 0.03f,  0.055f * chestSign),  0.055f * chestSign};
                             trailDeckPt = {DECK_NOSE_X - 0.03f, deckTopY(DECK_NOSE_X - 0.03f, -0.055f * chestSign), -0.055f * chestSign}; break;
        case GRAB_SEATBELT:  grabLead  = true; leadDeckPt  = {-0.34f, deckTopY(-0.34f, toeZ * 0.5f), toeZ * 0.5f}; offArmStyle = skUp * 0.36f - skFwd * 0.24f; break;
        case GRAB_CHRIST_AIR:grabLead  = true; leadDeckPt  = {0.0f, deckTopY(0.0f, 0.0f), 0.0f}; break;
        case GRAB_SUPERDUDE: grabLead = grabTrail = true;
                             leadDeckPt  = {0.22f, deckTopY(0.22f, toeZ), toeZ};
                             trailDeckPt = {0.22f, deckTopY(0.22f, heelZ), heelZ}; break;
        case GRAB_ONE_FOOT:  grabLead  = true; leadDeckPt  = {0.08f, deckTopY(0.08f, toeZ), toeZ}; offArmStyle = skUp * 0.36f - skFwd * 0.26f; break;
        case GRAB_NO_FOOT:   grabLead = grabTrail = true;
                             leadDeckPt  = { 0.15f, deckTopY( 0.15f, toeZ), toeZ};
                             trailDeckPt = {-0.15f, deckTopY(-0.15f, toeZ), toeZ}; break;
        default: break;
        }
    }

    bool grabL = goofy ? grabTrail : grabLead;
    bool grabR = goofy ? grabLead  : grabTrail;
    Vec3 deckPtL = renderBoardMat.transformPoint(goofy ? trailDeckPt : leadDeckPt);
    Vec3 deckPtR = renderBoardMat.transformPoint(goofy ? leadDeckPt  : trailDeckPt);
    Vec3 wristL = freeWristL, wristR = freeWristR;

    if (gb > 0.01f) {
        if (s.grab == GRAB_CHRIST_AIR) {
            Vec3 tPoseL = baseShoL - torsoRgt * 0.50f + skUp * 0.04f;
            Vec3 tPoseR = baseShoR + torsoRgt * 0.50f + skUp * 0.04f;
            wristL = freeWristL.lerp(grabL ? (deckPtL + torsoRgt * 0.05f) : tPoseL, gb);
            wristR = freeWristR.lerp(grabR ? (deckPtR - torsoRgt * 0.05f) : tPoseR, gb);
        } else {
            wristL = grabL ? freeWristL.lerp(deckPtL + safeNorm(baseShoL - deckPtL, skUp) * 0.068f, gb)
                           : freeWristL.lerp(baseShoL - torsoRgt * 0.38f + offArmStyle, gb);
            wristR = grabR ? freeWristR.lerp(deckPtR + safeNorm(baseShoR - deckPtR, skUp) * 0.068f, gb)
                           : freeWristR.lerp(baseShoR + torsoRgt * 0.38f + offArmStyle, gb);
        }
    }

    // V4 Caveman Throw-Down Arm Swing: right hand guides deck downward from carry -> release -> recoil!
    float tdArmOnDeck = 0.0f;
    if (caveman) {
        tdArmOnDeck = smoothstep(0.38f, 0.84f, td);
        float tdArmFollow = smoothstep(0.08f, 0.48f, td) * (1.0f - tdArmOnDeck);
        float tdArmBlend  = clampf(tdArmOnDeck + tdArmFollow, 0.0f, 1.0f);
        Vec3 releaseWristR = renderBoardMat.transformPoint({0.18f, -0.032f, DECK_HALF_W + 0.088f});
        Vec3 followWristR  = pelvisPos + skRight * 0.28f + skFwd * 0.24f - skUp * 0.16f;
        Vec3 cavemanWristR = followWristR.lerp(releaseWristR, tdArmOnDeck);
        wristR = freeWristR.lerp(cavemanWristR, tdArmBlend);

        Vec3 cavemanWristL = baseShoL - torsoRgt * 0.34f + skUp * 0.12f - skFwd * 0.12f;
        wristL = freeWristL.lerp(cavemanWristL, smoothstep(0.08f, 0.65f, td) * 0.82f);
    }

    // Dynamic Clavicle Elevation & Reach Protraction (makes shoulders & deltoids feel genuinely organic!)
    auto applyClavicleLift = [&](const Vec3& baseSho, const Vec3& targetW) -> Vec3 {
        Vec3 toW = targetW - baseSho;
        float upLift  = clampf(toW.dot(torsoUp)  * 0.065f, -0.014f, 0.026f);
        float fwdProt = clampf(toW.dot(torsoFwd) * 0.045f, -0.014f, 0.022f);
        return baseSho + torsoUp * upLift + torsoFwd * fwdProt;
    };
    Vec3 shoL = applyClavicleLift(baseShoL, wristL);
    Vec3 shoR = applyClavicleLift(baseShoR, wristR);

    Vec3 elbPoleL = safeNorm(-torsoFwd * 0.70f - torsoRgt * 0.65f - skUp * 0.25f, -torsoFwd);
    Vec3 elbPoleR = safeNorm(-torsoFwd * 0.70f + torsoRgt * 0.65f - skUp * 0.25f, -torsoFwd);
    if (caveman) {
        Vec3 cavElbR = safeNorm(-skFwd * 0.75f + skRight * 0.62f - skUp * 0.18f, -skFwd);
        elbPoleR = safeNorm(elbPoleR.lerp(cavElbR, smoothstep(0.10f, 0.75f, td)), cavElbR);
    }
    if (skitching) {
        elbPoleL = safeNorm(-skUp * 0.75f - skRight * 0.55f - skFwd * 0.20f, -skUp);
        elbPoleR = safeNorm(-skUp * 0.75f + skRight * 0.55f - skFwd * 0.20f, -skUp);
    } else if (tuck > 0.01f) {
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
        if (skitching) {
            dorsalHint = skUp; // knuckles up gripping car bumper!
        } else if (tuck > 0.1f) {
            dorsalHint = safeNorm(dorsalHint.lerp(-torsoFwd, tuck * 0.75f), -torsoFwd);
        }
        if (isRight && caveman && tdArmOnDeck > 0.02f) {
            Vec3 rbUp  = safeNorm(renderBoardMat.transformDir({0.0f, 1.0f, 0.0f}), skUp);
            Vec3 rbRgt = safeNorm(renderBoardMat.transformDir({0.0f, 0.0f, 1.0f}), skRight);
            Vec3 tdDorsal  = safeNorm(-rbUp * 0.985f + rbRgt * 0.174f, -rbUp);
            Vec3 tdFingers = safeNorm(-rbRgt * 0.985f - rbUp * 0.174f, -rbRgt);
            dorsalHint = safeNorm(dorsalHint.lerp(tdDorsal, tdArmOnDeck), tdDorsal);
            yAx        = safeNorm(yAx.lerp(tdFingers, tdArmOnDeck), tdFingers);
        }
        if (isGrabbing && gb > 0.2f) {
            Vec3 palmIn = safeNorm(renderBoardMat.transformPoint({0, 0, 0}) - grabWorldPt, -torsoFwd);
            Vec3 toGrab = grabWorldPt - wrist;
            if (toGrab.len2() > 1e-5f) yAx = safeNorm(yAx.lerp(toGrab.normalized(), gb), yAx);
            dorsalHint = safeNorm(dorsalHint.lerp(-palmIn, gb), dorsalHint);
        }
        return frameFromFwdUp(dorsalHint, yAx, wrist);
    };

    Mat4 handMatL = buildHandMat(armL.mid, armL.end, grabL, deckPtL, false);
    Mat4 handMatR = buildHandMat(armR.mid, armR.end, grabR, deckPtR, true);

    float spineCurve = clampf(ollieCrouch * 0.5f + tuck * 0.8f + (skitching ? 0.7f : 0.0f) + (caveman ? 0.45f * td : 0.0f), 0.0f, 1.0f);
    submitFromAnimPose(pelvisPos, chestPos, torsoFwd, torsoUp, torsoRgt,
                       headPos, headFwd, headUp,
                       hipL, legL.mid, legL.end, shoeMatL,
                       hipR, legR.mid, legR.end, shoeMatR,
                       shoL, armL.mid, armL.end, handMatL,
                       shoR, armR.mid, armR.end, handMatR,
                       elbPoleL, elbPoleR, spineCurve, std::max(landSq, tdStomp * 0.85f));
}

// ============================================================================
//  Public Entry Points (Zero Per-Frame Heap Allocations!)
// ============================================================================

void SkaterModel::collectDrawItems(const SkaterRenderState& s,
                                   const MaterialLibrary& mats,
                                   std::vector<DrawItem>& outItems) const {
    if (!mInitialized) return;

    mLastPose.valid = false;
    mLastPose.boardRendered = false;
    mLastPose.allMatricesValid = false;

    appendMarker(s, mats, outItems);

    if (s.ragdoll.active) {
        Mat4 looseM = isMatrixValid(s.looseBoardMatrix) ? s.looseBoardMatrix : s.boardMatrix;
        if (isMatrixValid(looseM)) appendBoard(looseM, s, mats, outItems);
        appendRagdollSkater(s, mats, outItems);
        return;
    }

    if (s.state == S_BAIL) {
        Mat4 looseM = isMatrixValid(s.looseBoardMatrix) ? s.looseBoardMatrix : s.boardMatrix;
        if (isMatrixValid(looseM)) appendBoard(looseM, s, mats, outItems);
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

    appendAnimatedSkater(s, mats, outItems);
}

