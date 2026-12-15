// V4 Continuous 22-Bone CPU-Skinned 3D Skate 3 Character, Sculpted Face (MAT_SKATER_FACE),
// Dynamic Board Flex/Wear & Bushing Squish, Analytical 2-Bone IK,
// Board-in-Hand Walking Carry, EA Skate 3 Sprint Under-Arm Tuck, On-Foot Jump Tuck,
// Running/Mid-Air Caveman Throw-Down, Clean Fakie/Ramp Rollback Posture,
// Wallride/Skitch/Push/Carve/Speed-Tuck/Trick/Grab/Grind/Lip Animations,
// 15-Joint XPBD Ragdoll Skinning, Lightweight AI Skater LOD Rig & Session Marker.
#include "skater_model.h"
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

// ---- 2-Bone Skinned Mesh Builder (supports UV-seam normal welding across torso/sleeve & pelvis/leg!) ----
struct SkinnedMeshBuilder {
    struct Vert {
        Vec3 pos{0, 0, 0};
        Vec3 norm{0, 1, 0};
        Vec2 uv{0, 0};
        Vec4 col{1, 1, 1, 1};
        Vec4 tangent{1, 0, 0, 1};
        uint8_t b0 = 0;
        uint8_t b1 = 0;
        float w0 = 1.0f;
        float w1 = 0.0f;
    };

    std::vector<Vert> verts;
    std::vector<unsigned> idx;
    std::vector<std::pair<unsigned, unsigned>> normalWeldPairs;

    unsigned addVert(const Vec3& pos, const Vec3& norm, const Vec2& uv,
                     int b0, int b1, float w0, float w1,
                     const Vec3& rgb = {1.0f, 1.0f, 1.0f}, float ao = 1.0f) {
        float sum = w0 + w1;
        if (sum > 1e-6f) {
            w0 /= sum;
            w1 /= sum;
        } else {
            w0 = 1.0f;
            w1 = 0.0f;
        }
        if (w1 < 1e-4f) {
            b1 = b0;
            w0 = 1.0f;
            w1 = 0.0f;
        }
        Vert v;
        v.pos = pos;
        v.norm = norm;
        v.uv = uv;
        v.col = Vec4(rgb, clampf(ao, 0.0f, 1.0f));
        v.tangent = Vec4(1.0f, 0.0f, 0.0f, 1.0f);
        v.b0 = (uint8_t)b0;
        v.b1 = (uint8_t)b1;
        v.w0 = w0;
        v.w1 = w1;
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

    void addWeldPair(unsigned a, unsigned b) {
        normalWeldPairs.emplace_back(a, b);
    }

    void recomputeSmoothNormalsAndWeld() {
        size_t n = verts.size();
        if (n == 0) return;
        for (size_t i = 0; i < n; i++) verts[i].norm = {0.0f, 0.0f, 0.0f};
        for (size_t k = 0; k + 2 < idx.size(); k += 3) {
            unsigned i0 = idx[k], i1 = idx[k + 1], i2 = idx[k + 2];
            Vec3 e1 = verts[i1].pos - verts[i0].pos;
            Vec3 e2 = verts[i2].pos - verts[i0].pos;
            Vec3 fn = e1.cross(e2);
            verts[i0].norm += fn;
            verts[i1].norm += fn;
            verts[i2].norm += fn;
        }
        // Accumulate normal sums across seam pairs (2 passes handles 3-way junctions cleanly)
        for (int pass = 0; pass < 2; pass++) {
            for (const auto& pr : normalWeldPairs) {
                if (pr.first < n && pr.second < n) {
                    Vec3 sum = verts[pr.first].norm + verts[pr.second].norm;
                    verts[pr.first].norm = sum;
                    verts[pr.second].norm = sum;
                }
            }
        }
        for (size_t i = 0; i < n; i++) {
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

    struct SkinnedLoftRing {
        Vec3 center{0, 0, 0};
        Vec3 axisU{1, 0, 0};
        Vec3 axisV{0, 0, -1};
        float rx = 0.1f;
        float rz = 0.1f;
        float vCoord = 0.0f;
        float ao = 1.0f;
        Vec3 rgb{1.0f, 1.0f, 1.0f};
        float rippleAmp = 0.0f;
        float rippleFreq = 4.0f;
        float ripplePhase = 0.0f;
        int b0 = 0;
        int b1 = 0;
        float w0 = 1.0f;
        float w1 = 0.0f;
    };

    void addLoft(const std::vector<SkinnedLoftRing>& rings, int segs,
                 bool capStart = true, bool capEnd = true,
                 float uMin = 0.0f, float uMax = 1.0f) {
        if (rings.size() < 2 || segs < 3) return;
        size_t baseV = verts.size();
        int stride = segs + 1;

        for (size_t r = 0; r < rings.size(); r++) {
            const SkinnedLoftRing& rg = rings[r];
            for (int j = 0; j <= segs; j++) {
                float uf = (float)j / (float)segs;
                float th = uf * TAU;
                float ct = std::cos(th), st = std::sin(th);
                float rip = (rg.rippleAmp != 0.0f)
                    ? (1.0f + rg.rippleAmp * std::sin(th * rg.rippleFreq + rg.ripplePhase))
                    : 1.0f;
                float radU = rg.rx * rip;
                float radV = rg.rz * rip;
                Vec3 pos = rg.center + rg.axisU * (ct * radU) + rg.axisV * (st * radV);
                Vec3 n = safeNorm(rg.axisU * (ct / std::max(radU, 1e-4f)) +
                                  rg.axisV * (st / std::max(radV, 1e-4f)), Vec3(0, 1, 0));
                addVert(pos, n, {lerpf(uMin, uMax, uf), rg.vCoord},
                        rg.b0, rg.b1, rg.w0, rg.w1, rg.rgb, rg.ao);
            }
            addWeldPair((unsigned)(baseV + r * (size_t)stride),
                        (unsigned)(baseV + r * (size_t)stride + (size_t)segs));
        }

        for (size_t r = 0; r + 1 < rings.size(); r++) {
            unsigned r0 = (unsigned)(baseV + r * (size_t)stride);
            unsigned r1 = (unsigned)(baseV + (r + 1) * (size_t)stride);
            for (int j = 0; j < segs; j++) {
                addQuad(r0 + (unsigned)j, r0 + (unsigned)(j + 1),
                        r1 + (unsigned)(j + 1), r1 + (unsigned)j);
            }
        }

        if (capStart) {
            const SkinnedLoftRing& rg = rings.front();
            Vec3 capN = safeNorm(rg.axisV.cross(rg.axisU), Vec3(0, -1, 0));
            unsigned ctr = addVert(rg.center, capN, {(uMin + uMax) * 0.5f, rg.vCoord},
                                   rg.b0, rg.b1, rg.w0, rg.w1, rg.rgb, rg.ao * 0.88f);
            unsigned rb = (unsigned)verts.size();
            for (int j = 0; j <= segs; j++) {
                const Vert& sv = verts[baseV + (size_t)j];
                addVert(sv.pos, capN, sv.uv, rg.b0, rg.b1, rg.w0, rg.w1, rg.rgb, rg.ao * 0.88f);
            }
            for (int j = 0; j < segs; j++) addTri(ctr, rb + (unsigned)(j + 1), rb + (unsigned)j);
        }
        if (capEnd) {
            const SkinnedLoftRing& rg = rings.back();
            Vec3 capN = safeNorm(rg.axisU.cross(rg.axisV), Vec3(0, 1, 0));
            size_t lastRow = baseV + (rings.size() - 1) * (size_t)stride;
            unsigned ctr = addVert(rg.center, capN, {(uMin + uMax) * 0.5f, rg.vCoord},
                                   rg.b0, rg.b1, rg.w0, rg.w1, rg.rgb, rg.ao);
            unsigned rb = (unsigned)verts.size();
            for (int j = 0; j <= segs; j++) {
                const Vert& sv = verts[lastRow + (size_t)j];
                addVert(sv.pos, capN, sv.uv, rg.b0, rg.b1, rg.w0, rg.w1, rg.rgb, rg.ao);
            }
            for (int j = 0; j < segs; j++) addTri(ctr, rb + (unsigned)j, rb + (unsigned)(j + 1));
        }
    }

    void addTubePath(const std::vector<Vec3>& pts, const std::vector<float>& radii,
                     const std::vector<int>& b0s, const std::vector<int>& b1s,
                     const std::vector<float>& w0s, const std::vector<float>& w1s,
                     int segs, bool capEnds,
                     const Vec3& rgb = {1.0f, 1.0f, 1.0f}, float ao = 1.0f,
                     float uMin = 0.0f, float uMax = 1.0f,
                     float vMin = 0.0f, float vMax = 1.0f) {
        if (pts.size() < 2) return;
        std::vector<SkinnedLoftRing> rings;
        rings.reserve(pts.size());
        Vec3 prevU(0.0f, 0.0f, 1.0f);
        for (size_t i = 0; i < pts.size(); i++) {
            Vec3 tang;
            if (i == 0) tang = pts[1] - pts[0];
            else if (i + 1 == pts.size()) tang = pts[i] - pts[i - 1];
            else tang = pts[i + 1] - pts[i - 1];
            tang = safeNorm(tang, Vec3(0, 1, 0));

            Vec3 u = prevU - tang * tang.dot(prevU);
            if (u.len2() < 1e-5f) {
                Vec3 ref = (std::fabs(tang.y) < 0.9f) ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
                u = safeNorm(ref.cross(tang), Vec3(1, 0, 0));
            } else {
                u = u.normalized();
            }
            Vec3 v = safeNorm(tang.cross(u), Vec3(0, 0, 1));
            prevU = u;

            SkinnedLoftRing rg;
            rg.center = pts[i];
            rg.axisU = u;
            rg.axisV = v;
            float r = (i < radii.size()) ? radii[i] : radii.back();
            rg.rx = r;
            rg.rz = r;
            float t = (float)i / (float)(pts.size() - 1);
            rg.vCoord = lerpf(vMin, vMax, t);
            rg.ao = ao;
            rg.rgb = rgb;
            rg.b0 = (i < b0s.size()) ? b0s[i] : b0s.back();
            rg.b1 = (i < b1s.size()) ? b1s[i] : b1s.back();
            rg.w0 = (i < w0s.size()) ? w0s[i] : w0s.back();
            rg.w1 = (i < w1s.size()) ? w1s[i] : w1s.back();
            rings.push_back(rg);
        }
        addLoft(rings, segs, capEnds, capEnds, uMin, uMax);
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

// ============================================================================
//  2. Continuous 22-Bone Skinned Character Mesh Builders (ZERO Joint Seams!)
// ============================================================================

// ---- (a) Unified Seamless Oversized Skate Hoodie (Torso + Branching Sleeves + Hood + Pocket) ----
void buildSkinnedHoodieGeometry(SkinnedMeshBuilder& mb, int nCirc = 28) {
    // nCirc must be a multiple of 4 (28 for hero, 16 for AI LOD1)
    const int qStep = nCirc / 4; // 7 for hero (j=7 left, j=21 right), 4 for LOD1
    const int halfHole = (nCirc >= 24) ? 2 : 1; // 4 cols wide (16-edge armhole) for hero, 2 cols (12-edge) for LOD1
    const int jLMin = qStep - halfHole;
    const int jLMax = qStep + halfHole;
    const int jRMin = 3 * qStep - halfHole;
    const int jRMax = 3 * qStep + halfHole;

    struct TorsoRingDef {
        float y, rx, rz, cx, vCoord, ao, ripAmp, frontB, backB;
        int b0, b1;
        float w0, w1;
    };
    // 16 vertical rings; armhole spans rows r = 8..12 (4 quad rows tall -> 16-edge loop!)
    const TorsoRingDef rings[] = {
        {-0.076f, 0.142f, 0.186f,  0.000f, 0.00f, 0.74f, 0.016f, 0.003f, 0.002f, BONE_PELVIS, BONE_SPINE,  0.84f, 0.16f}, // 0 ribbed hem bot
        {-0.042f, 0.148f, 0.192f,  0.002f, 0.08f, 0.88f, 0.020f, 0.006f, 0.004f, BONE_PELVIS, BONE_SPINE,  0.68f, 0.32f}, // 1 ribbed hem top
        { 0.005f, 0.149f, 0.193f,  0.003f, 0.15f, 0.95f, 0.026f, 0.010f, 0.006f, BONE_PELVIS, BONE_SPINE,  0.48f, 0.52f}, // 2 lower waist
        { 0.060f, 0.146f, 0.191f,  0.004f, 0.23f, 0.96f, 0.024f, 0.011f, 0.006f, BONE_SPINE,  BONE_PELVIS, 0.74f, 0.26f}, // 3 mid waist
        { 0.125f, 0.144f, 0.192f,  0.004f, 0.32f, 0.97f, 0.022f, 0.012f, 0.006f, BONE_SPINE,  BONE_PELVIS, 0.90f, 0.10f}, // 4 upper waist
        { 0.190f, 0.145f, 0.197f,  0.004f, 0.41f, 0.98f, 0.018f, 0.014f, 0.008f, BONE_SPINE,  BONE_CHEST,  0.84f, 0.16f}, // 5 lower ribcage
        { 0.255f, 0.148f, 0.204f,  0.003f, 0.50f, 0.99f, 0.016f, 0.016f, 0.010f, BONE_SPINE,  BONE_CHEST,  0.56f, 0.44f}, // 6 mid ribcage
        { 0.305f, 0.150f, 0.212f,  0.002f, 0.56f, 1.00f, 0.014f, 0.017f, 0.012f, BONE_CHEST,  BONE_SPINE,  0.72f, 0.28f}, // 7 lower chest
        { 0.336f, 0.149f, 0.218f,  0.001f, 0.60f, 0.99f, 0.012f, 0.016f, 0.012f, BONE_CHEST,  BONE_SPINE,  0.84f, 0.16f}, // 8 ARMHOLE BOT (armpit)
        { 0.372f, 0.146f, 0.222f,  0.001f, 0.65f, 1.00f, 0.010f, 0.014f, 0.011f, BONE_CHEST,  BONE_SPINE,  0.94f, 0.06f}, // 9 armhole low-mid
        { 0.408f, 0.139f, 0.223f,  0.000f, 0.70f, 1.00f, 0.008f, 0.011f, 0.010f, BONE_CHEST,  BONE_CHEST,  1.00f, 0.00f}, // 10 armhole center
        { 0.440f, 0.128f, 0.210f, -0.002f, 0.76f, 0.99f, 0.006f, 0.007f, 0.008f, BONE_CHEST,  BONE_CHEST,  1.00f, 0.00f}, // 11 armhole up-mid
        { 0.466f, 0.112f, 0.178f, -0.004f, 0.82f, 0.96f, 0.005f, 0.003f, 0.006f, BONE_CHEST,  BONE_CHEST,  1.00f, 0.00f}, // 12 ARMHOLE TOP
        { 0.486f, 0.092f, 0.128f, -0.005f, 0.88f, 0.90f, 0.004f, 0.001f, 0.003f, BONE_CHEST,  BONE_NECK,   0.90f, 0.10f}, // 13 trapezius taper
        { 0.502f, 0.076f, 0.088f, -0.004f, 0.94f, 0.80f, 0.003f, 0.000f, 0.001f, BONE_CHEST,  BONE_NECK,   0.82f, 0.18f}, // 14 collar rim
        { 0.506f, 0.065f, 0.068f, -0.003f, 0.98f, 0.55f, 0.000f, 0.000f, 0.000f, BONE_CHEST,  BONE_NECK,   0.74f, 0.26f}  // 15 inner collar tuck
    };
    constexpr int nR = (int)(sizeof(rings) / sizeof(rings[0]));
    constexpr int rHoleMin = 8;
    constexpr int rHoleMax = 12;

    const int stride = nCirc + 1;
    const size_t torsoBase = mb.verts.size();

    // 1. Emit Torso Grid Vertices
    for (int r = 0; r < nR; r++) {
        const auto& rg = rings[r];
        for (int j = 0; j <= nCirc; j++) {
            float uf = (float)j / (float)nCirc;
            float th = uf * TAU;
            float ct = std::cos(th), st = std::sin(th); // ct=+1 front (+X), st=+1 left (-Z)
            float rip = (rg.ripAmp != 0.0f)
                ? (1.0f + rg.ripAmp * std::sin(th * 5.0f + r * 0.55f))
                : 1.0f;
            float rx = rg.rx * rip;
            float rz = rg.rz * rip;
            if (ct > 0.0f) rx += rg.frontB * ct;
            if (ct < 0.0f) rx += rg.backB * (-ct);

            Vec3 pos(rg.cx + ct * rx, rg.y, -st * rz);
            Vec3 norm = safeNorm({ct / std::max(rx, 1e-4f), 0.0f, -st / std::max(rz, 1e-4f)}, {1, 0, 0});

            int b0 = rg.b0, b1 = rg.b1;
            float w0 = rg.w0, w1 = rg.w1;

            // Smooth anatomical clavicle & shoulder weighting around L/R armhole regions
            if (r >= rHoleMin && r <= rHoleMax) {
                float rFrac = (float)(r - rHoleMin) / (float)(rHoleMax - rHoleMin);
                int jMod = j % nCirc;
                float distL = std::fabs((float)jMod - (float)qStep) / (float)halfHole;
                float distR = std::fabs((float)jMod - (float)(3 * qStep)) / (float)halfHole;
                if (distL <= 1.35f) {
                    float prox = 1.0f - smoothstep(0.55f, 1.35f, distL);
                    float clavW = prox * lerpf(0.28f, 0.72f, rFrac);
                    b0 = BONE_CHEST;
                    b1 = BONE_CLAVICLE_L;
                    w0 = 1.0f - clavW;
                    w1 = clavW;
                    if ((r == rHoleMin || r == rHoleMax) && (jMod == jLMin || jMod == jLMax)) {
                        Vec3 holeCtr(0.0f, 0.405f, -0.214f);
                        pos = pos.lerp(holeCtr, 0.14f);
                    }
                } else if (distR <= 1.35f) {
                    float prox = 1.0f - smoothstep(0.55f, 1.35f, distR);
                    float clavW = prox * lerpf(0.28f, 0.72f, rFrac);
                    b0 = BONE_CHEST;
                    b1 = BONE_CLAVICLE_R;
                    w0 = 1.0f - clavW;
                    w1 = clavW;
                    if ((r == rHoleMin || r == rHoleMax) && (jMod == jRMin || jMod == jRMax)) {
                        Vec3 holeCtr(0.0f, 0.405f,  0.214f);
                        pos = pos.lerp(holeCtr, 0.14f);
                    }
                }
            }

            float ao = rg.ao;
            if (r == rHoleMin && (j >= jLMin && j <= jLMax)) ao *= 0.80f;
            if (r == rHoleMin && (j >= jRMin && j <= jRMax)) ao *= 0.80f;

            mb.addVert(pos, norm, {uf * 1.5f, rg.vCoord}, b0, b1, w0, w1, {1, 1, 1}, ao);
        }
        mb.addWeldPair((unsigned)(torsoBase + (size_t)(r * stride)),
                       (unsigned)(torsoBase + (size_t)(r * stride + nCirc)));
    }

    auto torsoV = [&](int r, int j) -> unsigned {
        return (unsigned)(torsoBase + (size_t)(r * stride + j));
    };

    // 2. Emit Torso Quads (skipping interior of L & R armhole sockets!)
    for (int r = 0; r + 1 < nR; r++) {
        for (int j = 0; j < nCirc; j++) {
            bool inHoleL = (r >= rHoleMin && r < rHoleMax && j >= jLMin && j < jLMax);
            bool inHoleR = (r >= rHoleMin && r < rHoleMax && j >= jRMin && j < jRMax);
            if (inHoleL || inHoleR) continue;
            mb.addQuad(torsoV(r, j), torsoV(r, j + 1), torsoV(r + 1, j + 1), torsoV(r + 1, j));
        }
    }

    // Bottom hem recessed inner closing ring (keeps hoodie solid when viewed from low skate cam!)
    {
        unsigned ctr = mb.addVert({0.0f, -0.072f, 0.0f}, {0.0f, -1.0f, 0.0f}, {0.5f, 0.02f},
                                  BONE_PELVIS, BONE_SPINE, 0.85f, 0.15f, {1, 1, 1}, 0.45f);
        unsigned rb = (unsigned)mb.verts.size();
        for (int j = 0; j <= nCirc; j++) {
            const auto& sv = mb.verts[torsoV(0, j)];
            mb.addVert(sv.pos, {0.0f, -1.0f, 0.0f}, sv.uv, sv.b0, sv.b1, sv.w0, sv.w1, {1, 1, 1}, 0.50f);
        }
        for (int j = 0; j < nCirc; j++) mb.addTri(ctr, rb + (unsigned)(j + 1), rb + (unsigned)j);
    }

    // 3. Extrude Continuous Seamless Left & Right Sleeves Directly from Armhole Boundary Loops!
    auto buildBranchingSleeve = [&](bool isRight) {
        const int jMin = isRight ? jRMin : jLMin;
        const int jMax = isRight ? jRMax : jLMax;
        const Vec3 shoPos = isRight ? BIND_SHO_R : BIND_SHO_L;
        const Vec3 armDir = isRight ? BIND_ARM_DIR_R : BIND_ARM_DIR_L;
        const int bClav   = isRight ? BONE_CLAVICLE_R : BONE_CLAVICLE_L;
        const int bUarm   = isRight ? BONE_UPPER_ARM_R : BONE_UPPER_ARM_L;
        const int bFarm   = isRight ? BONE_FOREARM_R : BONE_FOREARM_L;
        const int bHand   = isRight ? BONE_HAND_R : BONE_HAND_L;

        std::vector<unsigned> loopIdx;
        loopIdx.reserve((size_t)(2 * (jMax - jMin) + 2 * (rHoleMax - rHoleMin)));
        for (int j = jMax; j > jMin; j--) loopIdx.push_back(torsoV(rHoleMax, j));
        for (int r = rHoleMax; r > rHoleMin; r--) loopIdx.push_back(torsoV(r, jMin));
        for (int j = jMin; j < jMax; j++) loopIdx.push_back(torsoV(rHoleMin, j));
        for (int r = rHoleMin; r < rHoleMax; r++) loopIdx.push_back(torsoV(r, jMax));

        const int nLoop = (int)loopIdx.size();
        const int sStride = nLoop + 1;

        Vec3 armU = safeNorm(Vec3(0.0f, 1.0f, 0.0f) - armDir * armDir.y, Vec3(0.0f, 1.0f, 0.0f));
        Vec3 armV = safeNorm(armDir.cross(armU), Vec3(isRight ? -1.0f : 1.0f, 0.0f, 0.0f));

        Vec3 holeCtr(0.0f, 0.0f, 0.0f);
        for (int k = 0; k < nLoop; k++) holeCtr += mb.verts[loopIdx[k]].pos;
        holeCtr = holeCtr * (1.0f / (float)nLoop);

        std::vector<float> loopAng((size_t)nLoop, 0.0f);
        for (int k = 0; k < nLoop; k++) {
            Vec3 rel = mb.verts[loopIdx[k]].pos - holeCtr;
            loopAng[k] = std::atan2(rel.dot(armV), rel.dot(armU));
        }

        // Plump oversized EA Skate 3 hoodie sleeves: drop-shoulder deltoid -> baggy bicep -> 5-ring soft elbow -> baggy forearm gather -> ribbed cuff!
        struct SleeveSec {
            float dist;
            float rU, rV;
            float morphHole;
            float vCoord;
            float ao;
            float ripAmp, ripFreq;
            int b0, b1;
            float w0, w1;
            float creaseDip;
        };
        const float E = UARM_LEN;
        const float W = UARM_LEN + FARM_LEN;
        const SleeveSec secs[] = {
            { 0.000f,  0.094f, 0.086f, 1.00f, 0.48f, 0.92f, 0.000f,  4.0f, bClav, bUarm, 0.65f, 0.35f, 0.00f}, // 0 exact armhole seam
            { 0.026f,  0.092f, 0.086f, 0.42f, 0.45f, 0.96f, 0.015f,  4.0f, bClav, bUarm, 0.35f, 0.65f, 0.00f}, // 1 full deltoid cap
            { 0.068f,  0.086f, 0.082f, 0.08f, 0.41f, 0.98f, 0.022f,  4.0f, bUarm, bClav, 0.88f, 0.12f, 0.00f}, // 2 drop-shoulder drape
            { 0.122f,  0.079f, 0.077f, 0.00f, 0.36f, 0.98f, 0.026f,  4.0f, bUarm, bUarm, 1.00f, 0.00f, 0.00f}, // 3 upper bicep
            { 0.180f,  0.074f, 0.072f, 0.00f, 0.31f, 0.98f, 0.028f,  4.0f, bUarm, bUarm, 1.00f, 0.00f, 0.00f}, // 4 mid bicep
            {E-0.056f, 0.070f, 0.069f, 0.00f, 0.27f, 0.97f, 0.024f,  4.0f, bUarm, bFarm, 0.90f, 0.10f, 0.01f}, // 5 elbow proximal
            {E-0.024f, 0.068f, 0.068f, 0.00f, 0.25f, 0.96f, 0.020f,  4.0f, bUarm, bFarm, 0.72f, 0.28f, 0.04f}, // 6 elbow upper fold
            {E,        0.068f, 0.068f, 0.00f, 0.23f, 0.95f, 0.018f,  4.0f, bUarm, bFarm, 0.50f, 0.50f, 0.06f}, // 7 ELBOW CENTER
            {E+0.024f, 0.067f, 0.067f, 0.00f, 0.21f, 0.96f, 0.022f,  4.0f, bUarm, bFarm, 0.28f, 0.72f, 0.04f}, // 8 elbow lower fold
            {E+0.056f, 0.066f, 0.065f, 0.00f, 0.19f, 0.97f, 0.026f,  4.0f, bUarm, bFarm, 0.10f, 0.90f, 0.01f}, // 9 elbow distal
            {E+0.110f, 0.064f, 0.063f, 0.00f, 0.17f, 0.98f, 0.032f,  4.0f, bFarm, bFarm, 1.00f, 0.00f, 0.00f}, // 10 mid forearm
            {E+0.165f, 0.063f, 0.062f, 0.00f, 0.15f, 0.97f, 0.038f,  4.0f, bFarm, bFarm, 1.00f, 0.00f, 0.00f}, // 11 lower forearm
            {W-0.058f, 0.066f, 0.065f, 0.00f, 0.13f, 0.94f, 0.046f,  5.0f, bFarm, bFarm, 1.00f, 0.00f, 0.00f}, // 12 puffy baggy wrist gather!
            {W-0.044f, 0.045f, 0.043f, 0.00f, 0.10f, 0.68f, 0.016f,  8.0f, bFarm, bHand, 0.92f, 0.08f, 0.00f}, // 13 cuff seam crease
            {W-0.036f, 0.047f, 0.045f, 0.00f, 0.08f, 0.92f, 0.024f, 10.0f, bFarm, bHand, 0.88f, 0.12f, 0.00f}, // 14 ribbed knit cuff top
            {W-0.006f, 0.042f, 0.040f, 0.00f, 0.02f, 0.88f, 0.024f, 10.0f, bFarm, bHand, 0.82f, 0.18f, 0.00f}, // 15 ribbed knit cuff rim
            {W-0.002f, 0.031f, 0.029f, 0.00f, 0.01f, 0.45f, 0.000f,  4.0f, bFarm, bHand, 0.75f, 0.25f, 0.00f}  // 16 recessed inner cuff
        };
        constexpr int nSec = (int)(sizeof(secs) / sizeof(secs[0]));

        const size_t slBase = mb.verts.size();
        for (int s = 0; s < nSec; s++) {
            const auto& sc = secs[s];
            Vec3 c = shoPos + armDir * sc.dist;
            for (int k = 0; k <= nLoop; k++) {
                int km = k % nLoop;
                unsigned holeV = loopIdx[km];
                const auto& hv = mb.verts[holeV];
                float th = loopAng[km];
                float ct = std::cos(th), st = std::sin(th);
                float rip = (sc.ripAmp > 0.0f)
                    ? (1.0f + sc.ripAmp * std::sin(th * sc.ripFreq + s * 0.65f))
                    : 1.0f;

                float innerElb = isRight ? std::max(0.0f, -st) : std::max(0.0f, st);
                float outerElb = isRight ? std::max(0.0f,  st) : std::max(0.0f, -st);
                float creaseMod = 1.0f - sc.creaseDip * innerElb + sc.creaseDip * 0.55f * outerElb;

                Vec3 ovalPos = c + armU * (ct * sc.rU * rip) + armV * (st * sc.rV * rip * creaseMod);
                Vec3 pos = (sc.morphHole >= 0.999f) ? hv.pos : ovalPos.lerp(hv.pos, sc.morphHole);
                Vec3 norm = safeNorm(armU * ct + armV * st, armU);

                int b0 = sc.b0, b1 = sc.b1;
                float w0 = sc.w0, w1 = sc.w1;
                if (sc.morphHole >= 0.999f) {
                    b0 = hv.b0; b1 = hv.b1; w0 = hv.w0; w1 = hv.w1;
                }
                float ao = sc.ao * (1.0f - sc.creaseDip * 1.4f * innerElb);
                unsigned vi = mb.addVert(pos, norm, {(float)k / (float)nLoop, sc.vCoord},
                                         b0, b1, w0, w1, {1, 1, 1}, ao);
                if (s == 0 && k < nLoop) {
                    mb.addWeldPair(holeV, vi);
                }
            }
            mb.addWeldPair((unsigned)(slBase + (size_t)(s * sStride)),
                           (unsigned)(slBase + (size_t)(s * sStride + nLoop)));
        }

        for (int s = 0; s + 1 < nSec; s++) {
            unsigned r0 = (unsigned)(slBase + (size_t)(s * sStride));
            unsigned r1 = (unsigned)(slBase + (size_t)((s + 1) * sStride));
            for (int k = 0; k < nLoop; k++) {
                mb.addQuad(r0 + (unsigned)k, r0 + (unsigned)(k + 1),
                           r1 + (unsigned)(k + 1), r1 + (unsigned)k);
            }
        }
    };

    buildBranchingSleeve(false);
    buildBranchingSleeve(true);

    // 4. Sculpted Draped Resting Hood (reactive to BONE_HOOD_TAIL!)
    {
        const int nHood = (nCirc >= 24) ? 11 : 7;
        const int hSegs = (nCirc >= 24) ? 12 : 8;
        std::vector<SkinnedMeshBuilder::SkinnedLoftRing> hoodRings;
        hoodRings.reserve((size_t)nHood);
        for (int i = 0; i < nHood; i++) {
            float t = (float)i / (float)(nHood - 1);
            float ang = lerpf(-1.20f, 1.20f, t);
            float cw = std::cos(ang * 0.94f);
            Vec3 c(-0.058f - 0.072f * cw,
                   0.478f - 0.080f * cw * cw,
                   std::sin(ang) * 0.110f);
            Vec3 tang = safeNorm({0.072f * 0.94f * std::sin(ang * 0.94f),
                                  0.124f * std::sin(ang * 0.94f) * cw,
                                  std::cos(ang) * 0.110f}, {0, 0, 1});
            Vec3 u = safeNorm(Vec3(0.0f, 1.0f, 0.0f) - tang * tang.y, {0, 1, 0});
            Vec3 v = safeNorm(tang.cross(u), {1, 0, 0});

            SkinnedMeshBuilder::SkinnedLoftRing rg;
            rg.center = c;
            rg.axisU = u;
            rg.axisV = v;
            float thick = lerpf(0.019f, 0.042f, cw);
            rg.rx = thick * 0.96f;
            rg.rz = thick * 0.74f;
            rg.vCoord = lerpf(0.16f, 0.46f, t);
            rg.ao = lerpf(0.74f, 0.96f, cw);
            rg.rippleAmp = 0.065f;
            rg.rippleFreq = 3.0f;
            rg.ripplePhase = t * 4.2f;
            float tailW = smoothstep(0.15f, 0.85f, cw) * 0.85f;
            rg.b0 = BONE_CHEST;
            rg.b1 = BONE_HOOD_TAIL;
            rg.w0 = 1.0f - tailW;
            rg.w1 = tailW;
            hoodRings.push_back(rg);
        }
        mb.addLoft(hoodRings, hSegs, true, true, 0.0f, 1.0f);
    }

    // 5. Front Kangaroo Pocket (wide trapezoid pouch w/ recessed side entry shading!)
    {
        const int pSegs = (nCirc >= 24) ? 14 : 8;
        const float py[5]  = {-0.008f, 0.036f, 0.092f, 0.148f, 0.175f};
        const float pw[5]  = {0.130f, 0.136f, 0.118f, 0.092f, 0.078f};
        const float pd[5]  = {0.008f, 0.023f, 0.026f, 0.020f, 0.007f};
        const float pao[5] = {0.62f, 0.92f, 0.99f, 0.94f, 0.68f};
        const float pwP[5] = {0.50f, 0.34f, 0.18f, 0.08f, 0.04f};
        std::vector<SkinnedMeshBuilder::SkinnedLoftRing> prings;
        prings.reserve(5);
        for (int i = 0; i < 5; i++) {
            SkinnedMeshBuilder::SkinnedLoftRing rg;
            rg.center = {0.149f, py[i], 0.0f};
            rg.axisU = {1, 0, 0};
            rg.axisV = {0, 0, -1};
            rg.rx = pd[i];
            rg.rz = pw[i];
            rg.vCoord = lerpf(0.14f, 0.40f, (float)i / 4.0f);
            rg.ao = pao[i];
            rg.b0 = BONE_SPINE;
            rg.b1 = BONE_PELVIS;
            rg.w0 = 1.0f - pwP[i];
            rg.w1 = pwP[i];
            prings.push_back(rg);
        }
        mb.addLoft(prings, pSegs, true, true, 0.0f, 0.6f);
    }

    mb.recomputeSmoothNormalsAndWeld();
    mb.computeTangents();
}

// ---- (b) Unified Seamless Baggy Skate Jeans (Pelvis + Shared Crotch Saddle + Branching Legs + 5-Ring Knees + Cuffs) ----
void buildSkinnedPantsGeometry(SkinnedMeshBuilder& mb, int nCirc = 24) {
    // nCirc must be a multiple of 4 (24 for hero -> 16-seg legs, 16 for AI LOD1 -> 12-seg legs)
    const int halfCirc = nCirc / 2;   // 12 (Back seat)
    const int qStep    = nCirc / 4;   // 6 (Left outseam), 18 (Right outseam)
    const int nBridge  = (nCirc >= 24) ? 3 : 3; // 3 interior crotch bridge vertices -> 4 edges

    struct PelvSec {
        float y, rx, rz, cx, vCoord, ao, backB;
        float spineW, thighMix;
    };
    const PelvSec ps[] = {
        { 0.072f, 0.114f, 0.154f,  0.001f, 0.02f, 0.76f, 0.002f, 0.18f, 0.00f}, // 0 waist top tuck
        { 0.036f, 0.120f, 0.162f,  0.001f, 0.05f, 0.88f, 0.003f, 0.08f, 0.00f}, // 1 waistband
        {-0.006f, 0.125f, 0.170f,  0.000f, 0.08f, 0.94f, 0.004f, 0.00f, 0.04f}, // 2 upper hip
        {-0.048f, 0.128f, 0.174f, -0.002f, 0.11f, 0.95f, 0.007f, 0.00f, 0.10f}, // 3 full skate hip / seat
        {-0.088f, 0.125f, 0.173f, -0.003f, 0.14f, 0.92f, 0.008f, 0.00f, 0.22f}, // 4 lower hip
        {-0.124f, 0.118f, 0.168f, -0.003f, 0.17f, 0.85f, 0.006f, 0.00f, 0.34f}  // 5 relaxed baggy saddle ring
    };
    constexpr int nPR = (int)(sizeof(ps) / sizeof(ps[0]));
    const int pStride = nCirc + 1;
    const size_t pelvBase = mb.verts.size();

    for (int r = 0; r < nPR; r++) {
        const auto& s = ps[r];
        for (int j = 0; j <= nCirc; j++) {
            float uf = (float)j / (float)nCirc;
            float th = uf * TAU;
            float ct = std::cos(th), st = std::sin(th); // ct=+1 front, st=+1 left (-Z)
            float rx = s.rx + (ct < 0.0f ? s.backB * (-ct) : 0.0f);
            float rz = s.rz;
            Vec3 pos(s.cx + ct * rx, s.y, -st * rz);
            Vec3 norm = safeNorm({ct / rx, 0.0f, -st / rz}, {1, 0, 0});

            int b0 = BONE_PELVIS, b1 = BONE_PELVIS;
            float w0 = 1.0f, w1 = 0.0f;
            if (s.spineW > 0.0f) {
                b1 = BONE_SPINE;
                w1 = s.spineW;
                w0 = 1.0f - w1;
            } else if (s.thighMix > 0.0f && std::fabs(st) > 0.15f) {
                float lat = smoothstep(0.15f, 0.70f, std::fabs(st));
                b1 = (st > 0.0f) ? BONE_THIGH_L : BONE_THIGH_R;
                w1 = s.thighMix * lat;
                w0 = 1.0f - w1;
            }
            float ao = s.ao;
            if (r == 3 && ct < -0.5f && std::fabs(st) > 0.2f && std::fabs(st) < 0.65f) ao *= 0.94f;
            mb.addVert(pos, norm, {uf * 1.4f, s.vCoord}, b0, b1, w0, w1, {1, 1, 1}, ao);
        }
        mb.addWeldPair((unsigned)(pelvBase + (size_t)(r * pStride)),
                       (unsigned)(pelvBase + (size_t)(r * pStride + nCirc)));
    }

    auto pelvV = [&](int r, int j) -> unsigned {
        return (unsigned)(pelvBase + (size_t)(r * pStride + j));
    };

    for (int r = 0; r + 1 < nPR; r++) {
        for (int j = 0; j < nCirc; j++) {
            mb.addQuad(pelvV(r, j), pelvV(r + 1, j), pelvV(r + 1, j + 1), pelvV(r, j + 1));
        }
    }

    // Top waist cap tucked cleanly inside hoodie
    {
        unsigned ctr = mb.addVert({0.0f, 0.074f, 0.0f}, {0, 1, 0}, {0.5f, 0.02f},
                                  BONE_PELVIS, BONE_SPINE, 0.85f, 0.15f, {1, 1, 1}, 0.65f);
        unsigned rb = (unsigned)mb.verts.size();
        for (int j = 0; j <= nCirc; j++) {
            const auto& sv = mb.verts[pelvV(0, j)];
            mb.addVert(sv.pos, {0, 1, 0}, sv.uv, sv.b0, sv.b1, sv.w0, sv.w1, {1, 1, 1}, 0.68f);
        }
        for (int j = 0; j < nCirc; j++) mb.addTri(ctr, rb + (unsigned)j, rb + (unsigned)(j + 1));
    }

    // Shared 3-vertex crotch/inseam saddle bridge connecting Front Fly (j=0) <-> Back Seat (j=halfCirc)
    const Vec3 frontCrotch = mb.verts[pelvV(nPR - 1, 0)].pos;
    const Vec3 backCrotch  = mb.verts[pelvV(nPR - 1, halfCirc)].pos;
    unsigned bridgeIdx[3];
    for (int bi = 0; bi < nBridge; bi++) {
        float t = (float)(bi + 1) / (float)(nBridge + 1);
        Vec3 p = frontCrotch.lerp(backCrotch, t);
        p.y -= 0.020f * std::sin(t * PI);
        bridgeIdx[bi] = mb.addVert(p, {0.0f, -1.0f, 0.0f}, {0.5f, 0.18f},
                                   BONE_PELVIS, BONE_PELVIS, 1.0f, 0.0f, {1, 1, 1}, 0.70f);
    }

    // Extrude Continuous Left & Right Baggy Jeans Legs directly from Pelvis + Shared Crotch Saddle!
    auto buildBranchingLeg = [&](bool isRight) {
        const Vec3 hipPos  = isRight ? BIND_HIP_R  : BIND_HIP_L;
        const Vec3 kneePos = isRight ? BIND_KNEE_R : BIND_KNEE_L;
        const Vec3 ankPos  = isRight ? BIND_ANK_R  : BIND_ANK_L;
        const int bThigh   = isRight ? BONE_THIGH_R : BONE_THIGH_L;
        const int bShin    = isRight ? BONE_SHIN_R  : BONE_SHIN_L;
        const int bFoot    = isRight ? BONE_FOOT_R  : BONE_FOOT_L;

        std::vector<unsigned> loopIdx;
        loopIdx.reserve((size_t)(halfCirc + nBridge + 1));
        if (!isRight) {
            for (int j = qStep; j >= 0; j--) loopIdx.push_back(pelvV(nPR - 1, j));
            for (int bi = 0; bi < nBridge; bi++) loopIdx.push_back(bridgeIdx[bi]);
            for (int j = halfCirc; j > qStep; j--) loopIdx.push_back(pelvV(nPR - 1, j));
        } else {
            for (int j = 3 * qStep; j >= halfCirc; j--) loopIdx.push_back(pelvV(nPR - 1, j));
            for (int bi = nBridge - 1; bi >= 0; bi--) loopIdx.push_back(bridgeIdx[bi]);
            for (int j = nCirc; j > 3 * qStep; j--) loopIdx.push_back(pelvV(nPR - 1, j));
        }

        const int nLoop = (int)loopIdx.size();
        const int lStride = nLoop + 1;

        Vec3 topCtr(0.0f, 0.0f, 0.0f);
        for (int k = 0; k < nLoop; k++) topCtr += mb.verts[loopIdx[k]].pos;
        topCtr = topCtr * (1.0f / (float)nLoop);

        std::vector<float> loopAng((size_t)nLoop, 0.0f);
        for (int k = 0; k < nLoop; k++) {
            Vec3 rel = mb.verts[loopIdx[k]].pos - topCtr;
            loopAng[k] = std::atan2(rel.z, rel.x);
        }

        const float K = kneePos.y;
        const float A = ankPos.y;
        struct LegSec {
            float y;
            float rx, rz;
            float morph;
            float vCoord;
            float ao;
            float ripAmp;
            int b0, b1;
            float w0, w1;
            float kneeSculpt;
            Vec3 rgb;
        };
        const Vec3 W(1.0f, 1.0f, 1.0f);
        const Vec3 CUFF(1.14f, 1.14f, 1.18f);
        const LegSec secs[] = {
            {-0.124f,   0.106f, 0.098f, 1.00f, 0.17f, 0.85f, 0.000f, BONE_PELVIS, bThigh, 0.65f, 0.35f, 0.00f, W},
            {-0.168f,   0.105f, 0.099f, 0.42f, 0.22f, 0.91f, 0.016f, bThigh, BONE_PELVIS, 0.68f, 0.32f, 0.00f, W},
            {-0.225f,   0.101f, 0.096f, 0.08f, 0.28f, 0.95f, 0.024f, bThigh, BONE_PELVIS, 0.90f, 0.10f, 0.00f, W},
            {-0.288f,   0.097f, 0.093f, 0.00f, 0.34f, 0.97f, 0.026f, bThigh, bThigh,      1.00f, 0.00f, 0.00f, W},
            {-0.352f,   0.093f, 0.089f, 0.00f, 0.40f, 0.98f, 0.028f, bThigh, bThigh,      1.00f, 0.00f, 0.00f, W},
            {K+0.058f,  0.090f, 0.086f, 0.00f, 0.46f, 0.98f, 0.026f, bThigh, bShin,       0.88f, 0.12f, 0.01f, W},
            {K+0.026f,  0.089f, 0.085f, 0.00f, 0.49f, 0.99f, 0.022f, bThigh, bShin,       0.68f, 0.32f, 0.04f, W},
            {K,         0.089f, 0.085f, 0.00f, 0.52f, 0.99f, 0.020f, bThigh, bShin,       0.50f, 0.50f, 0.06f, W},
            {K-0.026f,  0.088f, 0.084f, 0.00f, 0.55f, 0.98f, 0.022f, bThigh, bShin,       0.32f, 0.68f, 0.04f, W},
            {K-0.058f,  0.087f, 0.083f, 0.00f, 0.58f, 0.98f, 0.028f, bThigh, bShin,       0.12f, 0.88f, 0.01f, W},
            {-0.580f,   0.086f, 0.082f, 0.00f, 0.65f, 0.98f, 0.032f, bShin,  bShin,       1.00f, 0.00f, 0.00f, W},
            {-0.665f,   0.082f, 0.079f, 0.00f, 0.73f, 0.98f, 0.032f, bShin,  bShin,       1.00f, 0.00f, 0.00f, W},
            {-0.745f,   0.078f, 0.076f, 0.00f, 0.80f, 0.96f, 0.036f, bShin,  bShin,       1.00f, 0.00f, 0.00f, W},
            {-0.805f,   0.081f, 0.078f, 0.00f, 0.85f, 0.93f, 0.042f, bShin,  bFoot,       0.94f, 0.06f, 0.00f, W},
            {A+0.042f,  0.071f, 0.069f, 0.00f, 0.89f, 0.66f, 0.012f, bShin,  bFoot,       0.90f, 0.10f, 0.00f, W},
            {A+0.036f,  0.078f, 0.076f, 0.00f, 0.92f, 0.96f, 0.010f, bShin,  bFoot,       0.86f, 0.14f, 0.00f, CUFF},
            {A+0.002f,  0.076f, 0.074f, 0.00f, 0.97f, 0.90f, 0.008f, bShin,  bFoot,       0.82f, 0.18f, 0.00f, CUFF},
            {A-0.002f,  0.054f, 0.052f, 0.00f, 0.99f, 0.44f, 0.000f, bShin,  bFoot,       0.78f, 0.22f, 0.00f, W}
        };
        constexpr int nSec = (int)(sizeof(secs) / sizeof(secs[0]));

        const size_t legBase = mb.verts.size();
        for (int s = 0; s < nSec; s++) {
            const auto& sc = secs[s];
            float zCtr = 0.0f;
            if (sc.y >= kneePos.y) {
                float t = clampf((hipPos.y - sc.y) / std::max(0.01f, hipPos.y - kneePos.y), 0.0f, 1.0f);
                zCtr = lerpf(hipPos.z, kneePos.z, t);
            } else {
                float t = clampf((kneePos.y - sc.y) / std::max(0.01f, kneePos.y - ankPos.y), 0.0f, 1.0f);
                zCtr = lerpf(kneePos.z, ankPos.z, t);
            }

            for (int k = 0; k <= nLoop; k++) {
                int km = k % nLoop;
                unsigned topV = loopIdx[km];
                const auto& tv = mb.verts[topV];
                float ang = loopAng[km];
                float ca = std::cos(ang), sa = std::sin(ang);
                float rip = (sc.ripAmp > 0.0f)
                    ? (1.0f + sc.ripAmp * std::sin(ang * 4.0f + s * 0.72f))
                    : 1.0f;

                float frontKnee = std::max(0.0f, ca);
                float backKnee  = std::max(0.0f, -ca);
                float kMod = 1.0f + sc.kneeSculpt * 0.65f * frontKnee - sc.kneeSculpt * 0.85f * backKnee;

                Vec3 ovalPos(ca * sc.rx * rip * kMod, sc.y, zCtr + sa * sc.rz * rip);
                Vec3 pos = (sc.morph >= 0.999f) ? tv.pos : ovalPos.lerp(tv.pos, sc.morph);
                Vec3 norm = safeNorm({ca / sc.rx, 0.0f, sa / sc.rz}, {1, 0, 0});

                int b0 = sc.b0, b1 = sc.b1;
                float w0 = sc.w0, w1 = sc.w1;
                if (sc.morph >= 0.999f) {
                    b0 = tv.b0; b1 = tv.b1; w0 = tv.w0; w1 = tv.w1;
                }
                float ao = sc.ao * (1.0f - sc.kneeSculpt * 1.5f * backKnee);
                unsigned vi = mb.addVert(pos, norm, {(float)k / (float)nLoop, sc.vCoord},
                                         b0, b1, w0, w1, sc.rgb, ao);
                if (s == 0 && k < nLoop) {
                    mb.addWeldPair(topV, vi);
                }
            }
            mb.addWeldPair((unsigned)(legBase + (size_t)(s * lStride)),
                           (unsigned)(legBase + (size_t)(s * lStride + nLoop)));
        }

        for (int s = 0; s + 1 < nSec; s++) {
            unsigned r0 = (unsigned)(legBase + (size_t)(s * lStride));
            unsigned r1 = (unsigned)(legBase + (size_t)((s + 1) * lStride));
            for (int k = 0; k < nLoop; k++) {
                mb.addQuad(r0 + (unsigned)k, r0 + (unsigned)(k + 1),
                           r1 + (unsigned)(k + 1), r1 + (unsigned)k);
            }
        }
    };

    buildBranchingLeg(false);
    buildBranchingLeg(true);

    mb.recomputeSmoothNormalsAndWeld();
    mb.computeTangents();
}

// ---- (c) Sculpted Realistic Stylized Head + Continuous Anatomical Neck (UV-mapped to MAT_SKATER_FACE!) ----
// Exact alignment with assets/textures/skater_face.png (verified #109 + pixel audit):
//   U(alpha) = 0.5 + alpha/TAU + 0.144*sin(alpha)  [alpha=0 Front(+X), -PI/2 Right(+Z), +PI/2 Left(-Z), +-PI Back(-X)]
//   V(yHead) = clamp(0.580 + yHead * 3.75, 0.01, 0.99)
//   => Eyes (alpha=+-0.384, y=+0.008) -> U=0.385/0.615, V=0.610 (0.5px exact!)
//   => Brows (y=+0.020) -> V=0.655; Nose tip (y=-0.028) -> V=0.475; Lips (y=-0.060) -> V=0.355; Chin (y=-0.100) -> V=0.205!
void buildSkinnedHeadAndNeckGeometry(SkinnedMeshBuilder& mb, int slices = 32, int stacks = 28) {
    const size_t baseV = mb.verts.size();
    const int stride = slices + 1;

    for (int i = 0; i <= stacks; i++) {
        float t = (float)i / (float)stacks;
        float y = lerpf(-0.162f, 0.118f, t);
        float vTex = clampf(0.580f + y * 3.75f, 0.010f, 0.990f);

        for (int j = 0; j <= slices; j++) {
            float uLin = (float)j / (float)slices;
            float alpha = (uLin - 0.5f) * TAU; // -PI Back -> -PI/2 Right (+Z) -> 0 Front (+X) -> +PI/2 Left (-Z) -> +PI Back
            float ca = std::cos(alpha);
            float sa = std::sin(alpha);
            float frontMask = std::max(0.0f, ca);
            float backMask  = std::max(0.0f, -ca);

            float uTex = clampf(0.5f + alpha / TAU + 0.144f * sa, 0.0f, 1.0f);

            // ---- 1. Continuous Anatomical Neck Cylinder (athletic thickness, centered cleanly into collar!) ----
            float tn = clampf((y - (-0.162f)) / 0.072f, 0.0f, 1.0f);
            float collarFlare = 1.0f + 0.15f * (1.0f - smoothstep(0.0f, 0.55f, tn));
            float neckRx = 0.059f * collarFlare;
            float neckRz = 0.057f * collarFlare;
            float neckCx = lerpf(-0.006f, -0.009f, tn);
            // Subtle sternocleidomastoid V-muscles & throat contour
            float scm = std::exp(-std::pow((std::fabs(alpha) - 0.72f) * 3.0f, 2.0f)) * std::sin(tn * PI);
            neckRx += 0.0030f * scm;
            neckRz += 0.0025f * scm;
            float throat = std::exp(-std::pow(alpha * 5.0f, 2.0f)) *
                           std::exp(-std::pow((tn - 0.50f) * 4.2f, 2.0f));
            neckRx += 0.0035f * throat;
            Vec3 neckP(neckCx + ca * neckRx, y, -sa * neckRz);

            // ---- 2. Sculpted Athletic Male Cranium + Jawline + Facial Anatomy ----
            // Skull ellipsoid runs smoothly from y=-0.106 (chin bottom) to y=+0.118 (crown)
            float sn = clampf((y - 0.006f) / 0.112f, -0.96f, 1.0f);
            float cs = std::sqrt(std::max(0.0001f, 1.0f - sn * sn));
            float skullRx = std::max(0.0005f, cs * 0.099f);
            float skullRz = std::max(0.0005f, cs * 0.080f); // sleek athletic skater face width!

            // Fuller posterior occiput (realistic skull depth in profile)
            float occ = backMask * smoothstep(-0.050f, 0.020f, y) * (1.0f - smoothstep(0.060f, 0.112f, y));
            skullRx += 0.012f * occ;

            // Masculine sculpted jawline & projecting chin (no egg taper, no chin pinch!)
            if (y < -0.012f) {
                float jT = clampf((-0.012f - y) / 0.094f, 0.0f, 1.0f); // 0 cheek -> 1 chin tip
                float chinArc = std::sin(jT * PI * 0.90f + 0.12f);
                skullRx += 0.024f * std::pow(frontMask, 1.55f) * chinArc;
                skullRz += 0.008f * std::exp(-std::pow((y + 0.064f) * 36.0f, 2.0f))
                                  * std::exp(-std::pow((std::fabs(alpha) - 1.08f) * 2.8f, 2.0f)); // gonial jaw angle
                // Keep strong masculine jaw width down to chin pad
                skullRz += 0.010f * std::pow(frontMask, 1.2f) * std::sin(jT * PI * 0.85f);
            }

            // Flattened athletic temples
            float temple = std::exp(-std::pow((y - 0.026f) * 32.0f, 2.0f)) *
                           std::exp(-std::pow((std::fabs(alpha) - 1.02f) * 3.0f, 2.0f));
            skullRz -= 0.0040f * temple;

            // Refined sculpted cheekbones (zygomatic arch)
            float cheek = std::exp(-std::pow((y + 0.014f) * 44.0f, 2.0f)) *
                          std::exp(-std::pow((std::fabs(alpha) - 0.78f) * 2.8f, 2.0f)) * frontMask;
            skullRx += 0.0048f * cheek;
            skullRz += 0.0042f * cheek;

            // Subtle under-cheek plane hollow
            float subCheek = std::exp(-std::pow((y + 0.044f) * 40.0f, 2.0f)) *
                             std::exp(-std::pow((std::fabs(alpha) - 0.78f) * 2.8f, 2.0f)) * frontMask;
            skullRx -= 0.0032f * subCheek;
            skullRz -= 0.0028f * subCheek;

            // Supraorbital Brow Ridge (y = +0.020 -> V = 0.655!)
            float brow = std::exp(-std::pow((y - 0.020f) * 70.0f, 2.0f)) *
                         std::exp(-std::pow(alpha * 2.0f, 2.0f)) * frontMask;
            skullRx += 0.0068f * brow;

            // Anatomical Eye Sockets (y = +0.008, alpha = +-0.384 -> U=0.385/0.615, V=0.610!)
            float eyeSocket = std::exp(-std::pow((y - 0.008f) * 68.0f, 2.0f)) *
                              std::exp(-std::pow((std::fabs(alpha) - 0.384f) * 5.0f, 2.0f)) * frontMask;
            float eyeBall = std::exp(-std::pow((y - 0.008f) * 105.0f, 2.0f)) *
                            std::exp(-std::pow((std::fabs(alpha) - 0.384f) * 8.0f, 2.0f)) * frontMask;
            skullRx += -0.0075f * eyeSocket + 0.0032f * eyeBall;

            // Sculpted 3D Nose Bridge, Tip & Nostrils (y = -0.028 -> V = 0.475!)
            float bridge = std::exp(-std::pow((y + 0.010f) * 42.0f, 2.0f)) *
                           std::exp(-std::pow(alpha * 10.5f, 2.0f)) * std::pow(frontMask, 4.0f);
            float noseTip = std::exp(-std::pow((y + 0.028f) * 82.0f, 2.0f)) *
                            std::exp(-std::pow(alpha * 8.8f, 2.0f)) * std::pow(frontMask, 4.0f);
            float nostrils = std::exp(-std::pow((y + 0.030f) * 105.0f, 2.0f)) *
                             std::exp(-std::pow((std::fabs(alpha) - 0.135f) * 12.5f, 2.0f)) * frontMask;
            float underNose = std::exp(-std::pow((y + 0.040f) * 115.0f, 2.0f)) *
                              std::exp(-std::pow(alpha * 8.2f, 2.0f)) * frontMask;
            skullRx += 0.0105f * bridge + 0.0145f * noseTip + 0.0052f * nostrils - 0.0035f * underNose;

            // Sculpted Upper & Lower Lips + Mouth Line (y = -0.060 -> V = 0.355!)
            float lipW = std::exp(-std::pow(alpha * 4.4f, 2.0f)) * std::pow(frontMask, 3.0f);
            float upperLip = std::exp(-std::pow((y + 0.056f) * 140.0f, 2.0f)) * lipW;
            float lowerLip = std::exp(-std::pow((y + 0.064f) * 130.0f, 2.0f)) * lipW;
            float mouthPart = std::exp(-std::pow((y + 0.060f) * 230.0f, 2.0f)) * lipW;
            float labioDip = std::exp(-std::pow((y + 0.075f) * 105.0f, 2.0f)) *
                             std::exp(-std::pow(alpha * 5.0f, 2.0f)) * frontMask;
            skullRx += 0.0046f * upperLip + 0.0052f * lowerLip - 0.0028f * mouthPart - 0.0032f * labioDip;

            // Strong Sculpted Chin Pad (y = -0.090 -> just above V=0.205!)
            float chinPad = std::exp(-std::pow((y + 0.090f) * 72.0f, 2.0f)) *
                            std::exp(-std::pow(alpha * 4.2f, 2.0f)) * frontMask;
            skullRx += 0.0065f * chinPad;

            Vec3 skullP(ca * skullRx, y, -sa * skullRz);

            // ---- 3. Smooth C^2 Anatomical Union of Neck & Jaw/Occiput (ZERO hourglass pinch!) ----
            // Front transitions smoothly from throat (-0.114) into chin/jaw (-0.088);
            // Back transitions smoothly from neck (-0.086) into occiput (-0.044)!
            float transLo = lerpf(-0.114f, -0.084f, backMask);
            float transHi = lerpf(-0.088f, -0.042f, backMask);
            float headMix = smoothstep(transLo, transHi, y);
            // At top crown (y > +0.095), headMix == 1.0; inside throat (y < -0.114), headMix == 0.0
            Vec3 localP = neckP.lerp(skullP, headMix);

            // Subtle anatomical vertex AO (collar, submental under-chin shadow, orbital & philtrum creases)
            float ao = 1.0f;
            ao *= lerpf(0.72f, 1.00f, smoothstep(-0.162f, -0.125f, y));
            float underChin = std::exp(-std::pow((y + 0.106f) * 55.0f, 2.0f)) * frontMask;
            ao *= (1.0f - 0.22f * underChin);
            ao *= (1.0f - 0.18f * eyeSocket + 0.06f * eyeBall);
            ao *= (1.0f - 0.18f * underNose - 0.14f * mouthPart - 0.08f * labioDip);

            Vec3 bindP = BIND_HEAD + localP;
            Vec3 norm = safeNorm({ca, 0.12f * y, -sa}, {1, 0, 0});

            // ---- 4. Zero-Pinch Neck-Twist Bone Weights ----
            // Keep ENTIRE jaw, chin & cranium (y >= -0.096 in front) 100% BONE_HEAD so turning the head 70 deg
            // NEVER candy-wrapper pinches the jawline! Twist cleanly down the cylindrical neck shaft!
            int b0 = BONE_HEAD, b1 = BONE_HEAD;
            float w0 = 1.0f, w1 = 0.0f;
            float yWeight = y + 0.012f * frontMask; // keeps front chin tip 100% Head!
            if (yWeight < -0.092f) {
                if (yWeight < -0.132f) {
                    float tw = smoothstep(-0.162f, -0.132f, yWeight);
                    b0 = BONE_CHEST; b1 = BONE_NECK;
                    w0 = lerpf(0.75f, 0.12f, tw); w1 = 1.0f - w0;
                } else {
                    float tw = smoothstep(-0.132f, -0.092f, yWeight);
                    b0 = BONE_NECK; b1 = BONE_HEAD;
                    w0 = lerpf(0.88f, 0.00f, tw); w1 = 1.0f - w0;
                }
            }

            mb.addVert(bindP, norm, {uTex, vTex}, b0, b1, w0, w1, {1.0f, 1.0f, 1.0f}, ao);
        }
        mb.addWeldPair((unsigned)(baseV + (size_t)(i * stride)),
                       (unsigned)(baseV + (size_t)(i * stride + slices)));
    }

    for (int i = 0; i < stacks; i++) {
        unsigned r0 = (unsigned)(baseV + (size_t)(i * stride));
        unsigned r1 = (unsigned)(baseV + (size_t)((i + 1) * stride));
        for (int j = 0; j < slices; j++) {
            unsigned a = r0 + (unsigned)j;
            unsigned b = r0 + (unsigned)(j + 1);
            unsigned c = r1 + (unsigned)(j + 1);
            unsigned d = r1 + (unsigned)j;
            if (i < stacks - 1) mb.addTri(a, b, c);
            mb.addTri(a, c, d);
        }
    }

    // Sculpted Left & Right Anatomical Ears (snug to sleek rz=0.080m skull, clean side-skin UV!)
    for (int side = -1; side <= 1; side += 2) {
        float sz = (float)side;
        const int eSegs = (slices >= 24) ? 10 : 6;
        std::vector<SkinnedMeshBuilder::SkinnedLoftRing> ear;
        const float ez[4] = {0.074f, 0.081f, 0.087f, 0.089f};
        const float rx[4] = {0.014f, 0.018f, 0.015f, 0.007f};
        const float ry[4] = {0.024f, 0.028f, 0.025f, 0.013f};
        const float ao[4] = {0.72f,  0.90f,  0.96f,  0.92f};
        for (int k = 0; k < 4; k++) {
            SkinnedMeshBuilder::SkinnedLoftRing rg;
            rg.center = BIND_HEAD + Vec3(-0.012f - 0.004f * k, -0.006f + 0.001f * k, sz * ez[k]);
            rg.axisU = {1.0f, 0.0f, 0.0f};
            rg.axisV = {0.0f, sz, 0.0f};
            rg.rx = rx[k];
            rg.rz = ry[k];
            rg.vCoord = lerpf(0.46f, 0.58f, (float)k / 3.0f);
            rg.ao = ao[k];
            rg.b0 = BONE_HEAD; rg.b1 = BONE_HEAD; rg.w0 = 1.0f; rg.w1 = 0.0f;
            ear.push_back(rg);
        }
        mb.addLoft(ear, eSegs, false, true, 0.04f, 0.12f);
    }

    mb.recomputeSmoothNormalsAndWeld();
    mb.computeTangents();
}

// ---- (d) Continuous 5-Finger Articulated Hands (L + R, Wrist Smoothly Bridged to Forearm!) ----
void buildSkinnedHandsGeometry(SkinnedMeshBuilder& mb, const Mat4 bindPose[BONE_TOTAL]) {
    // Map cleanly to MAT_SKATER_FACE's verified uniform side-skin patch U[0.03..0.13], V[0.42..0.72]!
    const float uMin = 0.03f, uMax = 0.13f, vMin = 0.42f, vMax = 0.72f;

    auto addOneHand = [&](bool isRight) {
        const Mat4& hm = bindPose[isRight ? BONE_HAND_R : BONE_HAND_L];
        const int bHand = isRight ? BONE_HAND_R : BONE_HAND_L;
        const int bFarm = isRight ? BONE_FOREARM_R : BONE_FOREARM_L;
        const float ts  = isRight ? 1.0f : -1.0f; // +Z thumb on Right hand, -Z on Left hand

        auto xpt = [&](const Vec3& p) { return hm.transformPoint(p); };
        auto xdr = [&](const Vec3& d) { return safeNorm(hm.transformDir(d), d); };

        // 1. Wrist Bridge + Sculpted Cupped Palm
        struct PalmSec { float y, cx, rx, rz, ao, farmW; };
        const PalmSec ps[] = {
            {-0.026f,  0.000f, 0.026f, 0.030f, 0.65f, 0.75f}, // tucked cleanly inside ribbed wrist cuff!
            {-0.006f,  0.000f, 0.022f, 0.029f, 0.80f, 0.45f}, // flexible wrist joint
            { 0.014f,  0.000f, 0.019f, 0.032f, 0.90f, 0.12f}, // heel of palm
            { 0.045f, -0.002f, 0.016f, 0.040f, 0.96f, 0.00f}, // mid palm
            { 0.078f, -0.004f, 0.015f, 0.042f, 0.99f, 0.00f}, // knuckle ridge
            { 0.092f, -0.006f, 0.013f, 0.038f, 0.95f, 0.00f}  // finger roots
        };
        std::vector<SkinnedMeshBuilder::SkinnedLoftRing> pr;
        pr.reserve(6);
        for (int i = 0; i < 6; i++) {
            SkinnedMeshBuilder::SkinnedLoftRing rg;
            rg.center = xpt({ps[i].cx, ps[i].y, 0.0f});
            rg.axisU = xdr({1, 0, 0});
            rg.axisV = xdr({0, 0, -1});
            rg.rx = ps[i].rx;
            rg.rz = ps[i].rz;
            rg.vCoord = lerpf(vMin, vMax, (float)i / 5.0f);
            rg.ao = ps[i].ao;
            rg.b0 = bHand; rg.b1 = bFarm;
            rg.w0 = 1.0f - ps[i].farmW; rg.w1 = ps[i].farmW;
            pr.push_back(rg);
        }
        mb.addLoft(pr, 10, true, true, uMin, uMax);

        // 2. Articulated Opposable Thumb curving naturally toward palm (-X)
        std::vector<Vec3> thumbPts = {
            xpt({-0.005f, 0.026f, ts * 0.031f}),
            xpt({-0.017f, 0.056f, ts * 0.049f}),
            xpt({-0.033f, 0.085f, ts * 0.047f}),
            xpt({-0.044f, 0.105f, ts * 0.037f})
        };
        std::vector<float> thumbRad = {0.0138f, 0.0115f, 0.0098f, 0.0076f};
        std::vector<int> bH(4, bHand);
        std::vector<float> w1(4, 1.0f), w0(4, 0.0f);
        mb.addTubePath(thumbPts, thumbRad, bH, bH, w1, w0, 6, true, {1, 1, 1}, 0.94f, uMin, uMax, vMin, vMax);

        // 3. Index, Middle, Ring & Pinky (4 distinct articulated fingers with natural relaxed grab curl!)
        const float fz[4]   = { ts * 0.027f, ts * 0.008f, -ts * 0.011f, -ts * 0.029f };
        const float flen[4] = { 0.98f,       1.06f,        0.97f,        0.78f       };
        const float frad[4] = { 0.0096f,     0.0098f,      0.0090f,      0.0076f     };
        for (int f = 0; f < 4; f++) {
            float L = flen[f];
            float curl = 1.0f + f * 0.08f;
            std::vector<Vec3> fp = {
                xpt({-0.005f,          0.087f,              fz[f]}),
                xpt({-0.014f * curl,   0.087f + 0.030f * L, fz[f]}),
                xpt({-0.033f * curl,   0.087f + 0.054f * L, fz[f]}),
                xpt({-0.052f * curl,   0.087f + 0.068f * L, fz[f]})
            };
            std::vector<float> fr = {frad[f], frad[f] * 0.90f, frad[f] * 0.80f, frad[f] * 0.64f};
            mb.addTubePath(fp, fr, bH, bH, w1, w0, 6, true, {1, 1, 1}, 0.96f - f * 0.025f, uMin, uMax, vMin, vMax);
        }
    };

    addOneHand(false);
    addOneHand(true);
    mb.recomputeSmoothNormalsAndWeld();
    mb.computeTangents();
}

// ---- (e) Continuous Skinned Inner Tee Collar, Peek Hem & Gravity-Reactive Drawstrings ----
void buildSkinnedTrimGeometry(SkinnedMeshBuilder& mb) {
    // Inner crew-neck tee collar
    {
        std::vector<SkinnedMeshBuilder::SkinnedLoftRing> collar;
        for (int i = 0; i < 4; i++) {
            float t = (float)i / 3.0f;
            SkinnedMeshBuilder::SkinnedLoftRing rg;
            rg.center = {-0.002f, lerpf(0.492f, 0.520f, t), 0.0f};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            rg.rx = lerpf(0.067f, 0.059f, t);
            rg.rz = lerpf(0.072f, 0.062f, t);
            rg.vCoord = t;
            rg.ao = lerpf(0.75f, 0.96f, t);
            rg.b0 = BONE_CHEST; rg.b1 = BONE_NECK;
            rg.w0 = lerpf(0.86f, 0.65f, t); rg.w1 = 1.0f - rg.w0;
            collar.push_back(rg);
        }
        mb.addLoft(collar, 14, false, true);
    }

    // Layered inner t-shirt hem peeking cleanly ALL AROUND below boxy hoodie hem (outside jeans waist!)
    {
        std::vector<SkinnedMeshBuilder::SkinnedLoftRing> hem;
        for (int i = 0; i < 4; i++) {
            float t = (float)i / 3.0f;
            SkinnedMeshBuilder::SkinnedLoftRing rg;
            rg.center = {0.0f, lerpf(-0.100f, -0.068f, t), 0.0f};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            rg.rx = lerpf(0.141f, 0.138f, t);
            rg.rz = lerpf(0.183f, 0.180f, t);
            rg.vCoord = t;
            rg.ao = lerpf(0.94f, 0.66f, t);
            rg.rippleAmp = 0.018f;
            rg.rippleFreq = 6.0f;
            rg.b0 = BONE_PELVIS; rg.b1 = BONE_SPINE;
            rg.w0 = lerpf(0.90f, 0.76f, t); rg.w1 = 1.0f - rg.w0;
            hem.push_back(rg);
        }
        mb.addLoft(hem, 16, true, false);
    }

    // Sleek dark cotton hoodie drawstrings (matches skater_ref.png!)
    for (int side = -1; side <= 1; side += 2) {
        float sz = (float)side;
        std::vector<Vec3> pts = {
            {0.078f, 0.484f, sz * 0.028f},
            {0.124f, 0.436f, sz * 0.036f},
            {0.153f, 0.376f, sz * 0.040f},
            {0.161f, 0.312f, sz * 0.036f},
            {0.159f, 0.268f, sz * 0.033f}
        };
        std::vector<float> rad = {0.0040f, 0.0038f, 0.0038f, 0.0038f, 0.0046f};
        std::vector<int> b0 = {BONE_CHEST, BONE_CHEST, BONE_DRAWSTRING, BONE_DRAWSTRING, BONE_DRAWSTRING};
        std::vector<int> b1 = {BONE_DRAWSTRING, BONE_DRAWSTRING, BONE_CHEST, BONE_CHEST, BONE_DRAWSTRING};
        std::vector<float> w0 = {0.90f, 0.55f, 0.72f, 0.90f, 1.00f};
        std::vector<float> w1 = {0.10f, 0.45f, 0.28f, 0.10f, 0.00f};
        mb.addTubePath(pts, rad, b0, b1, w0, w1, 6, true, {0.26f, 0.26f, 0.28f}, 0.94f);
    }

    mb.recomputeSmoothNormalsAndWeld();
    mb.computeTangents();
}

// ============================================================================
//  3. High-Poly Rigid Accessories (Hair Strands, Cap/Beanie, Sneakers, Pack, Belt)
// ============================================================================

void buildHairAndHeadwear(Mesh& outHair, Mesh& outCapCrown, Mesh& outCapBrim, Mesh& outBeanie, int& trisAcc) {
    // ---- (a) 3D Layered Stylized Skater Hair Strands (strictly tucked below beanie/cap cuff!) ----
    {
        LocalMeshBuilder mb;
        const Vec3 hairMid (0.19f, 0.135f, 0.095f);
        const Vec3 hairDark(0.13f, 0.092f, 0.066f);
        const Vec3 hairTip (0.24f, 0.172f, 0.120f);

        // Swept sideburns & layered temple/ear skater locks (snug to rz=0.080m skull!)
        for (int side = -1; side <= 1; side += 2) {
            float sz = (float)side;
            // Tapered sideburn descending cleanly in front of ear
            mb.addTubePath({
                {0.030f, 0.042f, sz * 0.072f},
                {0.022f, 0.018f, sz * 0.076f},
                {0.015f,-0.006f, sz * 0.075f},
                {0.013f,-0.024f, sz * 0.069f}
            }, {0.011f, 0.011f, 0.008f, 0.004f}, 6, true, hairDark, 0.86f, 1.1f, 0.62f);

            // Swept surfer/skater lock curving neatly above & tucked behind ear
            mb.addTubePath({
                { 0.024f, 0.044f, sz * 0.072f},
                {-0.008f, 0.032f, sz * 0.082f},
                {-0.042f, 0.008f, sz * 0.080f},
                {-0.060f,-0.022f, sz * 0.068f}
            }, {0.013f, 0.015f, 0.014f, 0.007f}, 6, true, hairMid, 0.92f, 1.0f, 0.70f);

            // Layered mid-rear skater lock
            mb.addTubePath({
                {-0.024f, 0.040f, sz * 0.074f},
                {-0.056f, 0.018f, sz * 0.072f},
                {-0.080f,-0.012f, sz * 0.062f},
                {-0.086f,-0.042f, sz * 0.046f}
            }, {0.015f, 0.017f, 0.014f, 0.008f}, 6, true, hairDark, 0.88f, 1.0f, 0.75f);
        }

        // Cohesive side-swept California skater fringe locks tucked cleanly beneath beanie/cap cuff!
        for (int k = -2; k <= 2; k++) {
            float fk = (float)k / 2.0f;
            float z0 = fk * 0.054f;
            float z1 = z0 + 0.018f;
            float x0 = 0.084f - 0.020f * (fk * fk);
            Vec3 col = (k & 1) ? hairTip : hairMid;
            mb.addTubePath({
                {x0 - 0.010f, 0.049f, z0},
                {x0 + 0.002f, 0.043f, lerpf(z0, z1, 0.55f)},
                {x0 + 0.004f, 0.036f - 0.003f * std::fabs(fk), z1}
            }, {0.011f, 0.010f, 0.0045f}, 6, true, col, 0.90f, 0.55f, 1.85f);
        }

        // Layered nape/occiput hair strands cascading smoothly down back of skull under beanie/cap
        for (int k = -3; k <= 3; k++) {
            float fk = (float)k / 3.0f;
            float z = fk * 0.054f;
            float xBack = -0.093f + 0.022f * (fk * fk);
            Vec3 col = ((k + 3) & 1) ? hairMid : hairDark;
            mb.addTubePath({
                {xBack + 0.010f, 0.038f, z},
                {xBack - 0.008f, 0.002f, z * 0.98f},
                {xBack - 0.004f,-0.034f, z * 0.90f},
                {xBack + 0.010f,-0.062f, z * 0.80f}
            }, {0.015f, 0.017f, 0.013f, 0.006f}, 6, true, col, 0.84f, 0.78f, 1.25f);
        }

        int t = 0;
        outHair = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (b) 6-Panel Snapback Cap Crown + Top Button ----
    {
        LocalMeshBuilder mb;
        const int nR = 6;
        std::vector<LocalMeshBuilder::LoftRing> rings;
        for (int i = 0; i < nR; i++) {
            float t = (float)i / (float)(nR - 1);
            float ang = lerpf(0.05f, PI * 0.495f, t);
            float cp = std::cos(ang), sp = std::sin(ang);
            LocalMeshBuilder::LoftRing rg;
            rg.center = {-0.006f, 0.042f + sp * 0.100f, 0.0f};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            rg.rx = std::max(0.003f, cp * 0.110f);
            rg.rz = std::max(0.003f, cp * 0.094f);
            rg.frontBias = 0.009f * cp * std::sin(t * PI);
            rg.vCoord = lerpf(0.30f, 0.95f, t);
            rg.ao = lerpf(0.78f, 1.0f, t);
            rings.push_back(rg);
        }
        mb.addLoft(rings, 16, true, false);
        mb.addEllipsoid({-0.006f, 0.144f, 0.0f}, {0.011f, 0.006f, 0.011f},
                        6, 4, {0.9f, 0.9f, 0.9f}, 1.0f, 0.85f);
        int t = 0;
        outCapCrown = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (c) Curved Visor Brim + Rear Snapback Strap ----
    {
        LocalMeshBuilder mb;
        const int nx = 4, nz = 8;
        auto brimPt = [&](float fx, float fz, float thickOff) -> Vec3 {
            float w = lerpf(0.091f, 0.070f, fx * fx);
            float z = fz * w;
            float archY = -0.014f * (fz * fz) * (0.4f + 0.6f * fx);
            float tipCurveX = -0.022f * (fz * fz);
            float x = lerpf(0.078f, 0.194f, fx) + tipCurveX;
            float y = 0.048f - 0.008f * fx + archY + thickOff;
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
                mb.addQuad(a, a + 1, a + (unsigned)stride + 1, a + (unsigned)stride);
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
                mb.addQuad(a, a + (unsigned)stride, a + (unsigned)stride + 1, a + 1);
            }
        }
        mb.recomputeSmoothNormals(botBase, mb.verts.size());

        for (int iz = 0; iz < nz; iz++) {
            float z0 = lerpf(-1.0f, 1.0f, (float)iz / (float)nz);
            float z1 = lerpf(-1.0f, 1.0f, (float)(iz + 1) / (float)nz);
            mb.addOrientedQuad(brimPt(1.0f, z0, -0.0032f), brimPt(1.0f, z1, -0.0032f),
                               brimPt(1.0f, z1,  0.0032f), brimPt(1.0f, z0,  0.0032f),
                               {1, 0, 0}, {0, 0.5f}, {1, 0.5f}, {1, 0.7f}, {0, 0.7f}, {1, 1, 1}, 0.90f);
        }
        for (int side = -1; side <= 1; side += 2) {
            float fz = (float)side;
            for (int ix = 0; ix < nx; ix++) {
                float fx0 = (float)ix / (float)nx, fx1 = (float)(ix + 1) / (float)nx;
                mb.addOrientedQuad(brimPt(fx0, fz, -0.0032f), brimPt(fx1, fz, -0.0032f),
                                   brimPt(fx1, fz,  0.0032f), brimPt(fx0, fz,  0.0032f),
                                   {0, 0, fz}, {0, 0.5f}, {1, 0.5f}, {1, 0.7f}, {0, 0.7f}, {1, 1, 1}, 0.90f);
            }
        }
        mb.addBevelBox({-0.112f, 0.052f, 0.0f}, {0.005f, 0.008f, 0.032f}, 0.0f,
                       {0.25f, 0.25f, 0.28f}, 0.85f);
        int t = 0;
        outCapBrim = mb.upload(&t);
        trisAcc += t;
    }

    // ---- (d) Slouchy Ribbed Skate Beanie + Folded Knit Cuff (matches skater_ref.png!) ----
    {
        LocalMeshBuilder mb;
        struct BeanSec { float y, cx, rx, rz, ao, rip; };
        const BeanSec bs[] = {
            {0.042f, -0.006f, 0.102f, 0.088f, 0.65f, 0.012f},
            {0.048f, -0.008f, 0.112f, 0.097f, 0.92f, 0.028f},
            {0.078f, -0.012f, 0.111f, 0.096f, 0.98f, 0.028f},
            {0.084f, -0.012f, 0.102f, 0.089f, 0.74f, 0.018f},
            {0.114f, -0.020f, 0.099f, 0.087f, 0.96f, 0.024f},
            {0.145f, -0.032f, 0.082f, 0.074f, 1.00f, 0.022f},
            {0.166f, -0.044f, 0.046f, 0.043f, 0.98f, 0.016f},
            {0.176f, -0.050f, 0.010f, 0.010f, 0.92f, 0.000f}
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
            rg.rippleFreq = 18.0f;
            rings.push_back(rg);
        }
        mb.addLoft(rings, 20, true, true, 1.5f);
        int t = 0;
        outBeanie = mb.upload(&t);
        trisAcc += t;
    }
}

void buildBackpackAndBelt(Mesh& outPackBody, Mesh& outPackStraps,
                          Mesh& outBelt, Mesh& outBuckle, int& trisAcc) {
    // Backpack meshes are authored in BONE_BACKPACK local space (origin = (0, 0.24, 0) in bind pose!)
    const float yOff = -BIND_BACKPACK.y;
    {
        LocalMeshBuilder mb;
        struct PackSec { float y, cx, rx, rz, ao; };
        const PackSec ps[] = {
            {0.085f + yOff, -0.178f, 0.052f, 0.118f, 0.72f},
            {0.115f + yOff, -0.188f, 0.072f, 0.136f, 0.88f},
            {0.190f + yOff, -0.192f, 0.076f, 0.138f, 0.96f},
            {0.285f + yOff, -0.186f, 0.070f, 0.132f, 0.98f},
            {0.365f + yOff, -0.172f, 0.058f, 0.116f, 0.95f},
            {0.408f + yOff, -0.158f, 0.034f, 0.084f, 0.88f}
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
        mb.addBevelBox({-0.264f, 0.175f + yOff, 0.0f}, {0.022f, 0.070f, 0.102f}, 0.009f,
                       {0.85f, 0.85f, 0.88f}, 0.92f);
        int t = 0;
        outPackBody = mb.upload(&t);
        trisAcc += t;
    }
    {
        LocalMeshBuilder mb;
        for (int side = -1; side <= 1; side += 2) {
            float sz = (float)side;
            std::vector<Vec3> strap = {
                {-0.145f, 0.380f + yOff, sz * 0.085f},
                {-0.075f, 0.452f + yOff, sz * 0.118f},
                { 0.045f, 0.448f + yOff, sz * 0.134f},
                { 0.146f, 0.355f + yOff, sz * 0.132f},
                { 0.152f, 0.235f + yOff, sz * 0.138f},
                { 0.062f, 0.145f + yOff, sz * 0.176f},
                {-0.132f, 0.110f + yOff, sz * 0.132f}
            };
            std::vector<float> rad = {0.014f, 0.018f, 0.020f, 0.020f, 0.017f, 0.012f, 0.011f};
            mb.addTubePath(strap, rad, 8, true, {1.0f, 1.0f, 1.0f}, 0.88f);
        }
        std::vector<Vec3> loop = {
            {-0.158f, 0.405f + yOff, -0.040f},
            {-0.165f, 0.446f + yOff, -0.020f},
            {-0.165f, 0.452f + yOff,  0.020f},
            {-0.158f, 0.405f + yOff,  0.040f}
        };
        mb.addTubePath(loop, {0.008f, 0.008f, 0.008f, 0.008f}, 6, false, {0.9f, 0.9f, 0.9f}, 0.92f);
        int t = 0;
        outPackStraps = mb.upload(&t);
        trisAcc += t;
    }

    // Leather belt + metallic buckle (authored in BONE_PELVIS local space)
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
}

void buildSkateSneaker(bool isRight, Mesh& outUpper, Mesh& outFoxing,
                       Mesh& outSole, Mesh& outLaces, int& trisAcc) {
    const float asym = isRight ? 1.0f : -1.0f;
    const int segs = 18;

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
                float ct = std::cos(th), st = std::sin(th);
                float len = (ct >= 0.0f) ? (0.168f * L.sx) : (0.102f * L.sx);
                float archNarrow = 1.0f - 0.14f * std::exp(-std::pow((ct + 0.15f) * 2.5f, 2.0f));
                float toeRound   = (ct > 0.4f) ? (1.0f - 0.10f * (ct - 0.4f)) : 1.0f;
                float x = ct * len;
                float z = -st * (0.052f * L.sz * archNarrow * toeRound)
                        + asym * (-0.0055f) * std::max(0.0f, ct) * std::max(0.0f, ct);

                float tFront = clampf((ct + 1.0f) * 0.5f, 0.0f, 1.0f);
                float y = (tFront < 0.5f)
                    ? lerpf(L.yHeel, L.yMid, tFront * 2.0f)
                    : lerpf(L.yMid, L.yToe, (tFront - 0.5f) * 2.0f);
                mb.addVert({x, y, z}, {ct, 0.2f, -st}, {u * 2.0f, vf}, L.rgb, L.ao);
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
            unsigned ctr = mb.addVert({0.025f, L.yMid, 0.0f}, {0, -1, 0}, {0.5f, vMin}, L.rgb, L.ao * 0.85f);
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
            unsigned ctr = mb.addVert({-0.015f, L.yMid, 0.0f}, {0, 1, 0}, {0.5f, vMax}, L.rgb, L.ao * 0.65f);
            unsigned rb = (unsigned)mb.verts.size();
            for (int j = 0; j <= segs; j++) {
                const Vertex& sv = mb.verts[lastRow + (size_t)j];
                mb.addVert(sv.pos, {0, 1, 0}, {sv.pos.x * 3.0f + 0.5f, vMax}, L.rgb, L.ao * 0.8f);
            }
            for (int j = 0; j < segs; j++) mb.addTri(ctr, rb + (unsigned)j, rb + (unsigned)(j + 1));
        }
    };

    // (a) Waffle Outsole
    {
        LocalMeshBuilder mb;
        buildShoeLoft(mb, {
            {0.000f, 0.000f, 0.003f, 0.99f, 0.99f, 0.72f, {1, 1, 1}},
            {0.009f, 0.009f, 0.012f, 1.01f, 1.01f, 0.86f, {1, 1, 1}}
        }, true, true);
        int t = 0; outSole = mb.upload(&t); trisAcc += t;
    }
    // (b) White Vulcanized Foxing Tape & Toe Bumper
    {
        LocalMeshBuilder mb;
        buildShoeLoft(mb, {
            {0.008f, 0.008f, 0.011f, 1.015f, 1.015f, 0.84f, {0.96f, 0.95f, 0.92f}},
            {0.019f, 0.019f, 0.024f, 1.024f, 1.024f, 0.98f, {0.99f, 0.98f, 0.96f}},
            {0.027f, 0.026f, 0.032f, 1.012f, 1.012f, 0.90f, {0.92f, 0.91f, 0.88f}},
            {0.029f, 0.028f, 0.034f, 0.985f, 0.985f, 0.72f, {0.22f, 0.22f, 0.24f}}
        }, false, true);
        int t = 0; outFoxing = mb.upload(&t); trisAcc += t;
    }
    // (c) Puffy Vulcanized Suede Upper + Plump Padded Tongue + Crew Sock Bridge
    {
        LocalMeshBuilder mb;
        buildShoeLoft(mb, {
            {0.026f, 0.025f, 0.030f, 0.99f, 0.99f, 0.76f, {1, 1, 1}},
            {0.045f, 0.044f, 0.043f, 0.96f, 0.98f, 0.95f, {1, 1, 1}},
            {0.066f, 0.061f, 0.046f, 0.87f, 0.92f, 1.00f, {1, 1, 1}},
            {0.086f, 0.074f, 0.047f, 0.70f, 0.84f, 0.98f, {1, 1, 1}},
            {0.094f, 0.080f, 0.047f, 0.56f, 0.74f, 0.88f, {1, 1, 1}}
        }, false, true, 0.26f, 0.96f);

        std::vector<LocalMeshBuilder::LoftRing> tongue;
        for (int i = 0; i < 4; i++) {
            float t = (float)i / 3.0f;
            LocalMeshBuilder::LoftRing rg;
            rg.center = {lerpf(0.068f, 0.010f, t), lerpf(0.053f, 0.107f, t), asym * (-0.002f)};
            rg.axisU = {0.72f, 0.69f, 0.0f};
            rg.axisV = {0.0f, 0.0f, -1.0f};
            rg.rx = lerpf(0.015f, 0.019f, t);
            rg.rz = lerpf(0.034f, 0.036f, std::sin(t * PI * 0.85f + 0.25f));
            rg.vCoord = lerpf(0.68f, 0.94f, t);
            rg.ao = lerpf(0.84f, 1.0f, t);
            tongue.push_back(rg);
        }
        mb.addLoft(tongue, 10, true, true);

        std::vector<LocalMeshBuilder::LoftRing> sock;
        for (int i = 0; i < 3; i++) {
            float t = (float)i / 2.0f;
            LocalMeshBuilder::LoftRing rg;
            rg.center = {ANKLE_X_OFF, lerpf(0.070f, 0.118f, t), 0.0f};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            rg.rx = lerpf(0.047f, 0.043f, t);
            rg.rz = lerpf(0.042f, 0.039f, t);
            rg.vCoord = lerpf(0.76f, 0.94f, t);
            rg.ao = lerpf(0.68f, 0.86f, t);
            rg.rgb = {0.42f, 0.43f, 0.46f};
            sock.push_back(rg);
        }
        mb.addLoft(sock, 10, false, true);
        int t = 0; outUpper = mb.upload(&t); trisAcc += t;
    }
    // (d) 5 Crisscross Skate Laces across Vamp
    {
        LocalMeshBuilder mb;
        for (int k = 0; k < 5; k++) {
            float f = (float)k / 4.0f;
            float x = lerpf(0.095f, 0.032f, f);
            float y = lerpf(0.054f, 0.088f, f);
            float w = lerpf(0.025f, 0.034f, f);
            mb.addBevelBox({x, y, 0.0f}, {0.0046f, 0.0026f, w}, 0.0f,
                           {0.98f, 0.98f, 0.96f}, 0.96f,
                           Mat4::rotateAxis({0, 0, 1}, -0.42f));
        }
        int t = 0; outLaces = mb.upload(&t); trisAcc += t;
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

// ============================================================================
//  5. Outfit Palette Presets (4 Authentic EA Skate 3 Styles)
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

// ============================================================================
//  6. Lightweight Baked AI Skater LOD1 Rig Builder (7 Draw Items, Zero CPU Skin!)
// ============================================================================

void bakeSkinnedToMesh(const SkinnedMeshBuilder& smb, const Mat4 skinMats[BONE_TOTAL], Mesh& outMesh) {
    std::vector<Vertex> verts(smb.verts.size());
    for (size_t i = 0; i < smb.verts.size(); i++) {
        const auto& sv = smb.verts[i];
        Vec3 p, n, t;
        if (sv.w1 <= 1e-4f || sv.b0 == sv.b1) {
            const Mat4& M = skinMats[sv.b0];
            p = M.transformPoint(sv.pos);
            n = safeNorm(M.transformDir(sv.norm), Vec3(0, 1, 0));
            t = safeNorm(M.transformDir(sv.tangent.xyz()), Vec3(1, 0, 0));
        } else {
            const Mat4& M0 = skinMats[sv.b0];
            const Mat4& M1 = skinMats[sv.b1];
            p = M0.transformPoint(sv.pos) * sv.w0 + M1.transformPoint(sv.pos) * sv.w1;
            n = safeNorm(M0.transformDir(sv.norm) * sv.w0 + M1.transformDir(sv.norm) * sv.w1, Vec3(0, 1, 0));
            t = safeNorm(M0.transformDir(sv.tangent.xyz()) * sv.w0 + M1.transformDir(sv.tangent.xyz()) * sv.w1, Vec3(1, 0, 0));
        }
        verts[i].pos = p;
        verts[i].norm = n;
        verts[i].uv = sv.uv;
        verts[i].col = sv.col;
        verts[i].tangent = Vec4(t, sv.tangent.w);
    }
    outMesh.upload(verts, smb.idx, false);
}

void buildAiSkaterLodRig(const Mat4 invBind[BONE_TOTAL],
                         Mesh& outBoardBody, Mesh& outBoardArt,
                         Mesh& outHoodie, Mesh& outPants,
                         Mesh& outHead, Mesh& outHeadwear, Mesh& outShoesHands) {
    // 1. Lightweight Board LOD (2 meshes: BoardBody = grip+ply+trucks+wheels, BoardArt = graphic bottom)
    // Authored with wheel bottoms at y = 0.0 (board center at y = +0.0755m)
    const float boardY = 0.0755f;
    {
        LocalMeshBuilder mb;
        // Dark grip top + 7-ply side slab (beveled pro popsicle)
        mb.addBevelBox({0.005f, boardY + 0.002f, 0.0f}, {0.39f, 0.007f, 0.104f}, 0.004f,
                       {0.14f, 0.14f, 0.15f}, 0.92f);
        // Subtle nose/tail kicks
        mb.addBevelBox({ 0.34f, boardY + 0.020f, 0.0f}, {0.075f, 0.006f, 0.088f}, 0.004f,
                       {0.16f, 0.16f, 0.17f}, 0.90f, Mat4::rotateZ(0.24f));
        mb.addBevelBox({-0.34f, boardY + 0.017f, 0.0f}, {0.072f, 0.006f, 0.088f}, 0.004f,
                       {0.16f, 0.16f, 0.17f}, 0.90f, Mat4::rotateZ(-0.21f));
        // 2 silver skate trucks + 4 cream urethane wheels
        for (int ti = 0; ti < 2; ti++) {
            float tx = (ti == 0) ? TRUCK_X : -TRUCK_X;
            mb.addCylinder({tx, boardY + AXLE_Y, -0.095f}, {tx, boardY + AXLE_Y, 0.095f},
                           0.010f, 0.010f, 6, true, true, {0.78f, 0.80f, 0.84f}, 0.88f, 0.88f);
            mb.addCylinder({tx, boardY - 0.008f, 0.0f}, {tx, boardY + AXLE_Y, 0.0f},
                           0.013f, 0.011f, 6, false, false, {0.72f, 0.74f, 0.78f}, 0.80f, 0.88f);
            for (int si = -1; si <= 1; si += 2) {
                float z0 = si * (WHEEL_Z - WHEEL_WIDTH * 0.48f);
                float z1 = si * (WHEEL_Z + WHEEL_WIDTH * 0.48f);
                mb.addCylinder({tx, boardY + AXLE_Y, std::min(z0, z1)},
                               {tx, boardY + AXLE_Y, std::max(z0, z1)},
                               WHEEL_RADIUS, WHEEL_RADIUS, 10, true, true,
                               {0.93f, 0.90f, 0.82f}, 0.92f, 0.92f);
            }
        }
        outBoardBody = mb.upload();
    }
    {
        LocalMeshBuilder mb;
        // Crisp underside graphic quad strip
        const int nx = 8, nz = 4;
        for (int ix = 0; ix <= nx; ix++) {
            float tx = (float)ix / (float)nx;
            float x = lerpf(DECK_TAIL_X + 0.015f, DECK_NOSE_X - 0.015f, tx);
            float hw = deckHalfWidth(x) * 0.96f;
            for (int iz = 0; iz <= nz; iz++) {
                float tz = (float)iz / (float)nz;
                float z = lerpf(-hw, hw, tz);
                Vec3 pos(x, boardY + deckBotY(x, z) - 0.001f, z);
                Vec2 uv(0.5f - (z / DECK_HALF_W) * 0.5f, tx);
                mb.addVert(pos, {0, -1, 0}, uv, {1, 1, 1}, 0.92f);
            }
        }
        int stride = nz + 1;
        for (int ix = 0; ix < nx; ix++) {
            for (int iz = 0; iz < nz; iz++) {
                unsigned a = (unsigned)(ix * stride + iz);
                mb.addQuad(a, a + (unsigned)stride, a + (unsigned)stride + 1, a + 1);
            }
        }
        outBoardArt = mb.upload();
    }

    // 2. Bake an Athletic Cruising Skate 3 Pose through our exact 22-Bone Skeleton for LOD1 AI Skaters!
    // Board travels along +X, regular stance (chest faces +Z, knees bent, arms out for balance, head looking +X!)
    SkeletonInputs sk;
    const Vec3 up(0, 1, 0), fwd(1, 0, 0), rgt(0, 0, 1);
    Vec3 fFoot( 0.195f, boardY + deckTopY( 0.195f, 0.008f),  0.008f);
    Vec3 bFoot(-0.245f, boardY + deckTopY(-0.245f,-0.006f), -0.006f);
    sk.shoeMatL = frameFromFwdUp(safeNorm(rgt * 0.92f + fwd * 0.38f, rgt), up, fFoot);
    sk.shoeMatR = frameFromFwdUp(safeNorm(rgt * 0.98f - fwd * 0.12f, rgt), up, bFoot);
    sk.ankL = sk.shoeMatL.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});
    sk.ankR = sk.shoeMatR.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});

    sk.pelvisPos = Vec3(-0.02f, boardY + 0.78f, 0.02f);
    Vec3 flatChest = safeNorm(fwd * std::cos(1.16f) + rgt * std::sin(1.16f), rgt);
    sk.torsoUp  = safeNorm(up * 0.97f + flatChest * 0.22f, up);
    sk.torsoRgt = safeNorm(flatChest.cross(sk.torsoUp), -fwd);
    sk.torsoFwd = safeNorm(sk.torsoUp.cross(sk.torsoRgt), flatChest);
    sk.pelvisFwd = sk.torsoFwd;
    sk.pelvisUp  = sk.torsoUp;
    sk.spinePos  = sk.pelvisPos + sk.torsoUp * (SPINE_LEN * 0.46f);
    sk.chestPos  = sk.pelvisPos + sk.torsoUp * SPINE_LEN;
    sk.headPos   = sk.chestPos  + sk.torsoUp * 0.165f + sk.torsoFwd * 0.02f;
    sk.neckPos   = sk.chestPos.lerp(sk.headPos, 0.36f);
    sk.headFwd   = safeNorm(fwd - up * 0.08f, fwd);
    sk.headUp    = safeNorm(up.lerp(sk.torsoUp, 0.35f), up);

    sk.hipL = sk.pelvisPos - sk.torsoRgt * 0.102f - sk.torsoUp * 0.022f;
    sk.hipR = sk.pelvisPos + sk.torsoRgt * 0.102f - sk.torsoUp * 0.022f;
    IKResult lL = solveTwoBoneIK(sk.hipL, sk.ankL, THIGH_LEN, SHIN_LEN, safeNorm(sk.torsoFwd - sk.torsoRgt * 0.22f, sk.torsoFwd));
    IKResult lR = solveTwoBoneIK(sk.hipR, sk.ankR, THIGH_LEN, SHIN_LEN, safeNorm(sk.torsoFwd + sk.torsoRgt * 0.22f, sk.torsoFwd));
    sk.kneeL = lL.mid; sk.ankL = lL.end;
    sk.kneeR = lR.mid; sk.ankR = lR.end;

    sk.shoL = sk.chestPos - sk.torsoRgt * 0.194f - sk.torsoUp * 0.062f;
    sk.shoR = sk.chestPos + sk.torsoRgt * 0.194f - sk.torsoUp * 0.062f;
    Vec3 wL = sk.shoL - sk.torsoRgt * 0.26f - up * 0.31f + sk.torsoFwd * 0.16f;
    Vec3 wR = sk.shoR + sk.torsoRgt * 0.26f - up * 0.33f + sk.torsoFwd * 0.15f;
    sk.elbPoleL = safeNorm(-sk.torsoFwd * 0.70f - sk.torsoRgt * 0.65f - up * 0.25f, -sk.torsoFwd);
    sk.elbPoleR = safeNorm(-sk.torsoFwd * 0.70f + sk.torsoRgt * 0.65f - up * 0.25f, -sk.torsoFwd);
    IKResult aL = solveTwoBoneIK(sk.shoL, wL, UARM_LEN, FARM_LEN, sk.elbPoleL);
    IKResult aR = solveTwoBoneIK(sk.shoR, wR, UARM_LEN, FARM_LEN, sk.elbPoleR);
    sk.elbL = aL.mid; sk.wristL = aL.end;
    sk.elbR = aR.mid; sk.wristR = aR.end;
    sk.handMatL = frameFromFwdUp(-sk.torsoRgt, safeNorm(aL.end - aL.mid, -up), aL.end);
    sk.handMatR = frameFromFwdUp( sk.torsoRgt, safeNorm(aR.end - aR.mid, -up), aR.end);

    Mat4 poseBones[BONE_TOTAL];
    build22BoneSkeleton(sk, poseBones);
    Mat4 skinMats[BONE_TOTAL];
    for (int b = 0; b < BONE_TOTAL; b++) skinMats[b] = poseBones[b] * invBind[b];

    // Bake lightweight LOD1 continuous hoodie, pants & sculpted face (zero cylinder seams even on AI!)
    {
        SkinnedMeshBuilder smb;
        buildSkinnedHoodieGeometry(smb, 16);
        bakeSkinnedToMesh(smb, skinMats, outHoodie);
    }
    {
        SkinnedMeshBuilder smb;
        buildSkinnedPantsGeometry(smb, 16);
        bakeSkinnedToMesh(smb, skinMats, outPants);
    }
    {
        SkinnedMeshBuilder smb;
        buildSkinnedHeadAndNeckGeometry(smb, 16, 14);
        bakeSkinnedToMesh(smb, skinMats, outHead);
    }

    // Bake headwear (ribbed skate beanie) into head pose
    {
        LocalMeshBuilder mb;
        struct BSec { float y, cx, rx, rz, ao; };
        const BSec bs[] = {
            {0.044f, -0.006f, 0.110f, 0.095f, 0.85f},
            {0.080f, -0.012f, 0.108f, 0.094f, 0.96f},
            {0.130f, -0.026f, 0.090f, 0.080f, 1.00f},
            {0.165f, -0.044f, 0.045f, 0.042f, 0.95f},
            {0.175f, -0.050f, 0.010f, 0.010f, 0.90f}
        };
        std::vector<LocalMeshBuilder::LoftRing> rings;
        for (int i = 0; i < 5; i++) {
            LocalMeshBuilder::LoftRing rg;
            rg.center = {bs[i].cx, bs[i].y, 0.0f};
            rg.axisU = {1, 0, 0}; rg.axisV = {0, 0, -1};
            rg.rx = bs[i].rx; rg.rz = bs[i].rz;
            rg.vCoord = (float)i / 4.0f;
            rg.ao = bs[i].ao;
            rings.push_back(rg);
        }
        LocalMeshBuilder raw;
        raw.addLoft(rings, 12, true, true, 1.5f);
        mb.appendTransformed(raw, poseBones[BONE_HEAD]);
        outHeadwear = mb.upload();
    }

    // Bake sneakers + hands + nape hair into 1 single vertex-colored detail mesh!
    {
        LocalMeshBuilder mb;
        // Sneakers (dark suede upper + crisp white foxing)
        auto addLodShoe = [&](const Mat4& sm) {
            LocalMeshBuilder sh;
            sh.addBevelBox({0.032f, 0.016f, 0.0f}, {0.132f, 0.014f, 0.052f}, 0.006f, {0.95f, 0.94f, 0.91f}, 0.92f);
            sh.addBevelBox({0.015f, 0.054f, 0.0f}, {0.115f, 0.030f, 0.048f}, 0.012f, {0.18f, 0.19f, 0.21f}, 0.95f);
            mb.appendTransformed(sh, sm);
        };
        addLodShoe(poseBones[BONE_FOOT_L]);
        addLodShoe(poseBones[BONE_FOOT_R]);

        // Tanned hands matching skater_face.png skin tone
        const Vec3 skinCol(0.76f, 0.56f, 0.44f);
        auto addLodHand = [&](const Mat4& hm) {
            LocalMeshBuilder hd;
            hd.addEllipsoid({-0.012f, 0.068f, 0.0f}, {0.022f, 0.072f, 0.038f}, 8, 6, skinCol, 0.96f, 0.84f);
            mb.appendTransformed(hd, hm);
        };
        addLodHand(poseBones[BONE_HAND_L]);
        addLodHand(poseBones[BONE_HAND_R]);

        // Nape & sideburn skater hair
        LocalMeshBuilder hr;
        hr.addEllipsoid({-0.078f, -0.012f, 0.0f}, {0.032f, 0.046f, 0.072f}, 8, 5, {0.17f, 0.12f, 0.085f}, 0.86f, 0.68f);
        mb.appendTransformed(hr, poseBones[BONE_HEAD]);

        outShoesHands = mb.upload();
    }
}

} // anonymous namespace

// ============================================================================
//  SkaterModel Lifecycle & Dynamic Buffer Helpers
// ============================================================================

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

    // 3. Unified 22-Bone Continuous CPU-Skinned Character Meshes (dynamic = true, zero per-frame alloc!)
    auto uploadSkinned = [&](const SkinnedMeshBuilder& smb, SkinnedPart& dst) {
        dst.bindVerts.resize(smb.verts.size());
        dst.scratchVerts.resize(smb.verts.size());
        for (size_t i = 0; i < smb.verts.size(); i++) {
            const auto& sv = smb.verts[i];
            SkinnedVert bv;
            bv.pos = sv.pos;
            bv.norm = sv.norm;
            bv.uv = sv.uv;
            bv.col = sv.col;
            bv.tangent = sv.tangent;
            bv.b0 = sv.b0;
            bv.b1 = sv.b1;
            bv.w0 = sv.w0;
            bv.w1 = sv.w1;
            dst.bindVerts[i] = bv;

            Vertex gv;
            gv.pos = sv.pos;
            gv.norm = sv.norm;
            gv.uv = sv.uv;
            gv.col = sv.col;
            gv.tangent = sv.tangent;
            dst.scratchVerts[i] = gv;
        }
        dst.mesh.upload(dst.scratchVerts, smb.idx, /*dynamic=*/true);
        dst.triCount = (int)(smb.idx.size() / 3);
        mSkaterTriCount += dst.triCount;
    };

    {
        SkinnedMeshBuilder smb;
        buildSkinnedHoodieGeometry(smb, 28);
        uploadSkinned(smb, mSkinnedHoodie);
    }
    {
        SkinnedMeshBuilder smb;
        buildSkinnedPantsGeometry(smb, 24);
        uploadSkinned(smb, mSkinnedPants);
    }
    {
        SkinnedMeshBuilder smb;
        buildSkinnedHeadAndNeckGeometry(smb, 32, 28);
        uploadSkinned(smb, mSkinnedHeadNeck);
    }
    {
        SkinnedMeshBuilder smb;
        buildSkinnedHandsGeometry(smb, bindPose);
        uploadSkinned(smb, mSkinnedHands);
    }
    {
        SkinnedMeshBuilder smb;
        buildSkinnedTrimGeometry(smb);
        uploadSkinned(smb, mSkinnedTrim);
    }

    // 4. Rigid Bone-Driven High-Poly Accessories
    buildHairAndHeadwear(mHair, mCapCrown, mCapBrim, mBeanie, mSkaterTriCount);
    buildBackpackAndBelt(mBackpackBody, mBackpackStraps, mBelt, mBeltBuckle, mSkaterTriCount);
    buildSkateSneaker(false, mShoeUpperL, mShoeFoxingL, mShoeSoleL, mShoeLacesL, mSkaterTriCount);
    buildSkateSneaker(true,  mShoeUpperR, mShoeFoxingR, mShoeSoleR, mShoeLacesR, mSkaterTriCount);

    // 5. Lightweight Baked AI Skater LOD1 Rig (7 draw items, zero CPU skinning!)
    buildAiSkaterLodRig(mInvBind, mAiBoardBody, mAiBoardArt,
                        mAiHoodie, mAiPants, mAiHead, mAiHeadwear, mAiShoesHands);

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

    mSkinnedHoodie.destroy();
    mSkinnedPants.destroy();
    mSkinnedHeadNeck.destroy();
    mSkinnedHands.destroy();
    mSkinnedTrim.destroy();

    mHair.destroy();
    mCapCrown.destroy();
    mCapBrim.destroy();
    mBeanie.destroy();
    mBackpackBody.destroy();
    mBackpackStraps.destroy();
    mBelt.destroy();
    mBeltBuckle.destroy();
    mShoeUpperL.destroy();
    mShoeUpperR.destroy();
    mShoeFoxingL.destroy();
    mShoeFoxingR.destroy();
    mShoeSoleL.destroy();
    mShoeSoleR.destroy();
    mShoeLacesL.destroy();
    mShoeLacesR.destroy();

    mAiBoardBody.destroy();
    mAiBoardArt.destroy();
    mAiHoodie.destroy();
    mAiPants.destroy();
    mAiHead.destroy();
    mAiHeadwear.destroy();
    mAiShoesHands.destroy();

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

    const SkinnedVert* src = part.bindVerts.data();
    Vertex* dst = part.scratchVerts.data();

    for (size_t i = 0; i < n; i++) {
        const SkinnedVert& sv = src[i];
        Vertex& dv = dst[i];

        if (sv.w1 <= 1e-4f || sv.b0 == sv.b1) {
            const float* m = skinMats[sv.b0].m;
            const float px = sv.pos.x, py = sv.pos.y, pz = sv.pos.z;
            dv.pos.x = m[0]*px + m[4]*py + m[8]*pz  + m[12];
            dv.pos.y = m[1]*px + m[5]*py + m[9]*pz  + m[13];
            dv.pos.z = m[2]*px + m[6]*py + m[10]*pz + m[14];

            const float nx = sv.norm.x, ny = sv.norm.y, nz = sv.norm.z;
            float rnx = m[0]*nx + m[4]*ny + m[8]*nz;
            float rny = m[1]*nx + m[5]*ny + m[9]*nz;
            float rnz = m[2]*nx + m[6]*ny + m[10]*nz;
            float nl2 = rnx*rnx + rny*rny + rnz*rnz;
            if (nl2 > 1e-8f) {
                float inv = 1.0f / std::sqrt(nl2);
                dv.norm = {rnx * inv, rny * inv, rnz * inv};
            } else {
                dv.norm = {0.0f, 1.0f, 0.0f};
            }

            const float tx = sv.tangent.x, ty = sv.tangent.y, tz = sv.tangent.z;
            float rtx = m[0]*tx + m[4]*ty + m[8]*tz;
            float rty = m[1]*tx + m[5]*ty + m[9]*tz;
            float rtz = m[2]*tx + m[6]*ty + m[10]*tz;
            float tl2 = rtx*rtx + rty*rty + rtz*rtz;
            if (tl2 > 1e-8f) {
                float inv = 1.0f / std::sqrt(tl2);
                dv.tangent = {rtx * inv, rty * inv, rtz * inv, sv.tangent.w};
            }
        } else {
            const float* m0 = skinMats[sv.b0].m;
            const float* m1 = skinMats[sv.b1].m;
            const float w0 = sv.w0, w1 = sv.w1;

            const float b00 = m0[0]*w0 + m1[0]*w1, b04 = m0[4]*w0 + m1[4]*w1, b08 = m0[8]*w0  + m1[8]*w1,  b12 = m0[12]*w0 + m1[12]*w1;
            const float b01 = m0[1]*w0 + m1[1]*w1, b05 = m0[5]*w0 + m1[5]*w1, b09 = m0[9]*w0  + m1[9]*w1,  b13 = m0[13]*w0 + m1[13]*w1;
            const float b02 = m0[2]*w0 + m1[2]*w1, b06 = m0[6]*w0 + m1[6]*w1, b10 = m0[10]*w0 + m1[10]*w1, b14 = m0[14]*w0 + m1[14]*w1;

            const float px = sv.pos.x, py = sv.pos.y, pz = sv.pos.z;
            dv.pos.x = b00*px + b04*py + b08*pz + b12;
            dv.pos.y = b01*px + b05*py + b09*pz + b13;
            dv.pos.z = b02*px + b06*py + b10*pz + b14;

            const float nx = sv.norm.x, ny = sv.norm.y, nz = sv.norm.z;
            float rnx = b00*nx + b04*ny + b08*nz;
            float rny = b01*nx + b05*ny + b09*nz;
            float rnz = b02*nx + b06*ny + b10*nz;
            float nl2 = rnx*rnx + rny*rny + rnz*rnz;
            if (nl2 > 1e-8f) {
                float inv = 1.0f / std::sqrt(nl2);
                dv.norm = {rnx * inv, rny * inv, rnz * inv};
            } else {
                dv.norm = {0.0f, 1.0f, 0.0f};
            }

            const float tx = sv.tangent.x, ty = sv.tangent.y, tz = sv.tangent.z;
            float rtx = b00*tx + b04*ty + b08*tz;
            float rty = b01*tx + b05*ty + b09*tz;
            float rtz = b02*tx + b06*ty + b10*tz;
            float tl2 = rtx*rtx + rty*rty + rtz*rtz;
            if (tl2 > 1e-8f) {
                float inv = 1.0f / std::sqrt(tl2);
                dv.tangent = {rtx * inv, rty * inv, rtz * inv, sv.tangent.w};
            }
        }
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

    // Perform zero-alloc CPU Linear-Blend Skinning & dynamic VBO upload via Mesh::updateVertices()!
    skinPart(mSkinnedHoodie,   skinMats);
    skinPart(mSkinnedPants,    skinMats);
    skinPart(mSkinnedHeadNeck, skinMats);
    skinPart(mSkinnedHands,    skinMats);
    skinPart(mSkinnedTrim,     skinMats);

    // Outfit materials & deterministic sort keys
    OutfitColors pal   = getOutfitPalette(s.outfitIdx);
    Material hoodieMat = mats.hoodieMat(s.outfitIdx);
    Material pantsMat  = mats.pantsMat(s.outfitIdx);
    Material faceMat   = mats.get(MAT_SKATER_FACE);
    if (faceMat.albedoTex == 0) faceMat = mats.get(MAT_SKIN); // safe fallback if MAT_SKATER_FACE unloaded
    Material trimMat   = solidMat(mats, pal.teeColor, 0.85f);
    Material beltMat   = solidMat(mats, {0.14f, 0.11f, 0.09f}, 0.62f);
    Material buckleMat = mats.get(MAT_METAL_CHROME);
    Material shoeUpMat = tintedMat(mats, MAT_SNEAKER, pal.sneakerTint);
    Material foxMat    = solidMat(mats, {0.96f, 0.95f, 0.92f}, 0.55f);
    Material soleMat   = solidMat(mats, pal.soleColor, 0.82f);
    Material laceMat   = solidMat(mats, {0.98f, 0.98f, 0.96f}, 0.85f);
    Material hairMat   = solidMat(mats, {1.0f, 1.0f, 1.0f}, 0.64f);
    Material capMat    = tintedMat(mats, MAT_CAP_FABRIC, pal.capColor);
    Material brimMat   = tintedMat(mats, MAT_CAP_FABRIC, pal.brimColor);

    const bool wearBeanie   = s.wearBeanie || ((s.outfitIdx & 1) == 1);
    const bool showBackpack = s.hasBackpack && (((s.outfitIdx % 4) + 4) % 4 >= 2);

    const uint32_t kHoodie = makeSortKey(hoodieMat, MKEY_HOODIE);
    const uint32_t kPants  = makeSortKey(pantsMat,  MKEY_PANTS);
    const uint32_t kFace   = makeSortKey(faceMat,   MKEY_FACE_SKIN);
    const uint32_t kTrim   = makeSortKey(trimMat,   MKEY_TRIM);
    const uint32_t kBelt   = makeSortKey(beltMat,   MKEY_BELT);
    const uint32_t kChrome = makeSortKey(buckleMat, MKEY_CHROME);
    const uint32_t kShoeUp = makeSortKey(shoeUpMat, MKEY_SHOE_UPPER);
    const uint32_t kFox    = makeSortKey(foxMat,    MKEY_SHOE_FOXING);
    const uint32_t kSole   = makeSortKey(soleMat,   MKEY_SHOE_SOLE);
    const uint32_t kLace   = makeSortKey(laceMat,   MKEY_SHOE_LACES);
    const uint32_t kHair   = makeSortKey(hairMat,   MKEY_HAIR);
    const uint32_t kCap    = makeSortKey(capMat,    MKEY_CAP_CROWN);
    const uint32_t kBrim   = makeSortKey(brimMat,   MKEY_CAP_BRIM);

    // Group 1: Continuous Unified Skinned Body (ONLY 5 draw calls for entire hoodie, jeans, face/neck, hands, trim!)
    emitDraw(outItems, mSkinnedHoodie.mesh,   rootMat, hoodieMat, kHoodie, true, true,  0);
    emitDraw(outItems, mSkinnedPants.mesh,    rootMat, pantsMat,  kPants,  true, true,  0);
    emitDraw(outItems, mSkinnedHeadNeck.mesh, rootMat, faceMat,   kFace,   true, true,  0);
    emitDraw(outItems, mSkinnedHands.mesh,    rootMat, faceMat,   kFace,   true, true,  1);
    emitDraw(outItems, mSkinnedTrim.mesh,     rootMat, trimMat,   kTrim,   true, false, 2);

    // Group 2: Puffy Vulcanized Skate Sneakers (driven by BONE_FOOT_L/R)
    const Mat4& footL = worldBones[BONE_FOOT_L];
    const Mat4& footR = worldBones[BONE_FOOT_R];
    emitDraw(outItems, mShoeUpperL,  footL, shoeUpMat, kShoeUp, true,  true,  0);
    emitDraw(outItems, mShoeUpperR,  footR, shoeUpMat, kShoeUp, true,  true,  0);
    emitDraw(outItems, mShoeFoxingL, footL, foxMat,    kFox,    false, false, 1);
    emitDraw(outItems, mShoeFoxingR, footR, foxMat,    kFox,    false, false, 1);
    emitDraw(outItems, mShoeSoleL,   footL, soleMat,   kSole,   false, false, 1);
    emitDraw(outItems, mShoeSoleR,   footR, soleMat,   kSole,   false, false, 1);
    emitDraw(outItems, mShoeLacesL,  footL, laceMat,   kLace,   false, false, 2);
    emitDraw(outItems, mShoeLacesR,  footR, laceMat,   kLace,   false, false, 2);

    // Group 3: 3D Layered Skater Hair, Headwear, Belt & Optional Backpack
    const Mat4& headM   = worldBones[BONE_HEAD];
    const Mat4& pelvisM = worldBones[BONE_PELVIS];
    emitDraw(outItems, mHair,       headM,   hairMat,   kHair,   true,  false, 1);
    emitDraw(outItems, mBelt,       pelvisM, beltMat,   kBelt,   false, false, 2);
    emitDraw(outItems, mBeltBuckle, pelvisM, buckleMat, kChrome, false, false, 2);
    if (wearBeanie) {
        emitDraw(outItems, mBeanie, headM, capMat, kCap, true, true, 0);
    } else {
        Mat4 capM = pal.backwardsCap ? (headM * Mat4::yawMatrix(PI)) : headM;
        emitDraw(outItems, mCapCrown, capM, capMat,  kCap,  true, true,  0);
        emitDraw(outItems, mCapBrim,  capM, brimMat, kBrim, true, false, 1);
    }
    if (showBackpack) {
        const Mat4& packM = worldBones[BONE_BACKPACK];
        Material packMat  = tintedMat(mats, MAT_CAP_FABRIC, pal.packColor);
        Material strapMat = solidMat(mats, pal.strapColor, 0.78f);
        emitDraw(outItems, mBackpackBody,   packM, packMat,  makeSortKey(packMat,  MKEY_PACK_BODY),  true, true,  0);
        emitDraw(outItems, mBackpackStraps, packM, strapMat, makeSortKey(strapMat, MKEY_PACK_STRAP), true, false, 2);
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
//  15-Joint XPBD Ragdoll -> Continuous 22-Bone Skinned Character (Hall of Meat)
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
//  Fluid EA Skate 3 Kinematics -> Continuous 22-Bone Skinned Character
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

        // 3. Skateboard Carry Pose: Natural Vertical/Pitched Hand Carry <-> EA Skate 3 Sprint Under-Arm Tuck!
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

        // (b) EA Skate 3 Athletic Sprint Tuck (horizontal/diagonally tucked tightly under right arm & forearm!)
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
    //  MODE B2: Coffin / Luge (lying on the board, feet first)
    // ========================================================================
    if (s.lay != LAY_NONE && s.state == S_GROUND) {
        appendBoard(bm, s, mats, outItems);
        const bool luge = (s.lay == LAY_LUGE);
        Vec3 dir = skFwd;
        Vec3 up  = bUp;

        Vec3 pelvisPos = boardPos + up * 0.115f - dir * 0.10f;
        Vec3 chestPos  = pelvisPos - dir * (SPINE_LEN * (luge ? 0.94f : 0.99f)) + up * (luge ? 0.16f : 0.03f);
        Vec3 torsoUp   = safeNorm(chestPos - pelvisPos, -dir);
        Vec3 torsoFwd  = safeNorm(up - torsoUp * up.dot(torsoUp), up);
        Vec3 torsoRgt  = safeNorm(torsoFwd.cross(torsoUp), skRight);

        Vec3 headPos = chestPos + torsoUp * 0.165f + torsoFwd * (luge ? 0.07f : 0.02f);
        Vec3 headFwd = luge ? safeNorm(dir * 0.85f + up * 0.5f, up) : safeNorm(up + dir * 0.15f, up);
        Vec3 headUp  = luge ? safeNorm(up * 0.85f - dir * 0.5f, up) : safeNorm(-dir + up * 0.15f, -dir);

        Vec3 hipL = pelvisPos - torsoRgt * 0.102f;
        Vec3 hipR = pelvisPos + torsoRgt * 0.102f;
        Vec3 toeDir  = safeNorm(up * 0.9f + dir * 0.42f, up);
        Vec3 soleOut = -dir;
        float reach = THIGH_LEN + SHIN_LEN - 0.035f;
        Mat4 shoeMatL = frameFromFwdUp(toeDir, soleOut, hipL + dir * (reach + ANKLE_HEIGHT) - torsoRgt * 0.015f + up * 0.005f);
        Mat4 shoeMatR = frameFromFwdUp(toeDir, soleOut, hipR + dir * (reach + ANKLE_HEIGHT - 0.03f) + torsoRgt * 0.015f + up * 0.03f);
        Vec3 ankL = shoeMatL.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});
        Vec3 ankR = shoeMatR.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});
        IKResult legL = solveTwoBoneIK(hipL, ankL, THIGH_LEN, SHIN_LEN, up);
        IKResult legR = solveTwoBoneIK(hipR, ankR, THIGH_LEN, SHIN_LEN, up);

        Vec3 shoL = chestPos - torsoRgt * 0.195f - torsoUp * 0.065f;
        Vec3 shoR = chestPos + torsoRgt * 0.195f - torsoUp * 0.065f;
        Vec3 wL, wR, elbPoleL, elbPoleR;
        if (luge) {
            // Hands on the rails beside the hips
            wL = pelvisPos - torsoRgt * (DECK_HALF_W + 0.05f) - up * 0.09f - dir * 0.02f;
            wR = pelvisPos + torsoRgt * (DECK_HALF_W + 0.05f) - up * 0.09f - dir * 0.02f;
            elbPoleL = safeNorm(-torsoRgt - dir * 0.4f, -torsoRgt);
            elbPoleR = safeNorm( torsoRgt - dir * 0.4f,  torsoRgt);
        } else {
            // Arms crossed on the chest
            Vec3 c = chestPos - torsoUp * 0.13f + torsoFwd * 0.155f;
            wL = c + torsoRgt * 0.085f + torsoUp * 0.03f;
            wR = c - torsoRgt * 0.085f - torsoUp * 0.03f;
            elbPoleL = safeNorm(-torsoRgt - torsoUp * 0.5f, -torsoRgt);
            elbPoleR = safeNorm( torsoRgt - torsoUp * 0.5f,  torsoRgt);
        }
        IKResult armL = solveTwoBoneIK(shoL, wL, UARM_LEN, FARM_LEN, elbPoleL);
        IKResult armR = solveTwoBoneIK(shoR, wR, UARM_LEN, FARM_LEN, elbPoleR);
        Mat4 handMatL = frameFromFwdUp(-torsoRgt, safeNorm(armL.end - armL.mid, torsoUp), armL.end);
        Mat4 handMatR = frameFromFwdUp( torsoRgt, safeNorm(armR.end - armR.mid, torsoUp), armR.end);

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
    //  MODE C: Full EA Skate 3 Skateboarding (+ Caveman, Fakie Rollback, Wallride & Skitching!)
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
    float pushArmCycle = 0.0f;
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
            sweepX = lerpf(0.28f, -0.49f, t2 * (0.82f + 0.18f * t2));
            float toeOff = smoothstep(0.72f, 1.0f, t2);
            swingLift = 0.055f * toeOff;
            footPitch = -0.42f * toeOff;
        } else if (p < 0.82f) {
            float t3 = clampf((p - 0.58f) / 0.24f, 0.0f, 1.0f);
            float extArc = std::sin(t3 * PI);
            sweepX = lerpf(-0.49f, -0.30f, t3) - 0.08f * extArc;
            swingLift = lerpf(0.055f, 0.115f, t3) + 0.065f * extArc;
            footPitch = lerpf(-0.42f, -0.16f, t3);
        } else {
            float t4 = clampf((p - 0.82f) / 0.18f, 0.0f, 1.0f);
            sweepX = lerpf(-0.30f, s.mongoPush ? frontFootX : backFootX, t4);
            swingLift = lerpf(0.115f, 0.025f, t4);
            footPitch = lerpf(-0.16f, 0.0f, t4);
        }
        pushArmCycle = clampf(-sweepX / 0.42f, -1.0f, 1.0f);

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

    // No-Comply / Boneless: front foot stays planted heel-side on the ground, then swings back on
    if (inAir && s.popStyle != POP_NORMAL && !s.hippieJump) {
        float plantW = 1.0f - smoothstep(0.14f, 0.42f, s.pos.y - s.groundHeight);
        if (plantW > 0.001f) {
            Vec3 onBoard = frontShoeM.transformPoint({0.0f, 0.0f, 0.0f});
            Vec3 plant = s.pos + skFwd * 0.16f - skRight * (chestSign * 0.30f);
            plant.y = s.groundHeight;
            Vec3 p = onBoard.lerp(plant, plantW);
            p.y += std::sin(plantW * PI) * 0.05f;
            frontShoeM = frameFromFwdUp(safeNorm(skRight * (chestSign * 0.80f) + skFwd * 0.55f, skRight),
                                        Vec3(0.0f, 1.0f, 0.0f).lerp(skUp, 1.0f - plantW).normalized(), p);
        }
    }

    Mat4 shoeMatL = goofy ? backShoeM : frontShoeM;
    Mat4 shoeMatR = goofy ? frontShoeM : backShoeM;
    Vec3 ankL = shoeMatL.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});
    Vec3 ankR = shoeMatR.transformPoint({ANKLE_X_OFF, ANKLE_HEIGHT, 0.0f});

    // 4. Pelvis, Spine, Torso & Head Kinematics
    Vec3 feetMid = (ankL + ankR) * 0.5f;
    float airTuck = (inAir && !caveman) ? (0.14f + 0.12f * smoothstep(0.0f, 0.25f, s.airTime)) : 0.0f;
    if (flipping && !caveman) airTuck = std::max(airTuck, 0.22f);
    if (s.grab == GRAB_CHRIST_AIR && gb > 0.01f) airTuck *= (1.0f - gb);

    float hipH = 0.845f
               - ollieCrouch * 0.27f - landSq * 0.28f - slideSquat * 0.28f - extraCrouch * 0.22f
               - airTuck * 0.44f - grabHipDrop - std::fabs(carve) * 0.075f * (1.0f - tuck * 0.5f)
               - pushBlend * 0.115f - pushImp * 0.045f + std::sin(footShuf * PI) * 0.022f;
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

    Vec3 pelvisPos = pelvisOrigin + skUp * hipH + skFwd * weightX + skRight * (weightZ + carve * 0.155f);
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

    float baseSideYaw = chestSign * stanceSideAngle + torsoTwistAdd;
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

    float forwardPitch = 0.075f + ollieCrouch * 0.34f + landSq * 0.36f + slideSquat * 0.24f
                       + extraCrouch * 0.24f + grabPitchAdd + pushBlend * 0.24f
                       + pushImp * 0.10f + std::max(0.0f, toeCarve) * 0.14f;
    if (caveman)         forwardPitch += 0.28f * td + 0.14f * tdStomp;
    if (tuck > 0.01f)    forwardPitch = lerpf(forwardPitch, 1.06f, tuck);
    if (skitching)       forwardPitch = 0.72f;
    if (standUp > 0.01f) forwardPitch = lerpf(forwardPitch, 0.78f, standUp);
    if (s.grab == GRAB_CHRIST_AIR && gb > 0.01f) forwardPitch = lerpf(forwardPitch, -0.08f, gb);
    forwardPitch = clampf(forwardPitch, -0.25f, 1.18f);

    float sideRoll = carve * 0.24f + (grinding ? s.balance * 0.15f : 0.0f) + wm * 0.14f;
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
                 + (grinding || manualing || lipStall ? 0.26f : 0.0f) + (inAir ? 0.18f : 0.0f);
    float armDrop = 0.34f - (grinding || manualing ? 0.14f : 0.0f) - (inAir ? 0.12f : 0.0f)
                  - wmAbs * 0.14f - landSq * 0.06f;
    float balWave = (grinding || manualing || lipStall) ? s.balance * 0.26f : (carve * 0.14f);

    float pushSwingLead  = (pushBlend > 0.01f) ? ( pushArmCycle * 0.34f * pushBlend) : 0.0f;
    float pushSwingTrail = (pushBlend > 0.01f) ? (-pushArmCycle * 0.24f * pushBlend) : 0.0f;
    float pushLiftLead   = (pushBlend > 0.01f) ? (std::max(0.0f,  pushArmCycle) * 0.14f * pushBlend) : 0.0f;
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

    const size_t first = outItems.size();
    appendAnimatedSkater(s, mats, outItems);

    // Backflip / Frontflip: pitch board and body together around the centre of mass
    if (s.state == S_AIR && std::fabs(s.bodyFlip) > 1e-3f) {
        Vec3 pivot = s.pos + Vec3(0.0f, 0.62f, 0.0f);
        Mat4 rot = Mat4::translation(pivot) * Mat4::rotateAxis(rightFromYaw(s.yaw), s.bodyFlip)
                 * Mat4::translation(-pivot);
        for (size_t i = first; i < outItems.size(); ++i) {
            outItems[i].model = rot * outItems[i].model;
            if (outItems[i].hasBounds) {
                outItems[i].worldBounds = AABB(pivot - Vec3(1.6f, 1.6f, 1.6f), pivot + Vec3(1.6f, 1.6f, 1.6f));
            }
        }
    }
}

// ---- Lightweight AI Skater Shared Renderer (7 draw items, lodTier=1, castShadowFar=false!) ----
void SkaterModel::collectAiSkaterItems(const Vec3& pos, float yaw, float speed, float airH,
                                       float animPhase, int outfitIdx, int deckIdx,
                                       const MaterialLibrary& mats,
                                       std::vector<DrawItem>& outItems) const {
    if (!mInitialized) return;

    const float spdNorm = clampf(speed / 9.0f, 0.0f, 1.0f);
    const float air     = std::max(0.0f, airH);
    const bool inAir    = (air > 0.04f);

    // Subtle organic cruising carve sway, pump bob & crisp ollie/flip pitch when airborne!
    const float carveRoll = std::sin(animPhase * 1.4f) * (0.11f * spdNorm) * (inAir ? 0.4f : 1.0f);
    const float pumpBob   = inAir ? (0.045f * clampf(air / 0.55f, 0.0f, 1.0f))
                                  : (std::sin(animPhase * 2.8f) * 0.022f * spdNorm);
    const float olliePitch = inAir ? (std::sin(clampf(air / 0.85f, 0.0f, 1.0f) * PI) * 0.28f) : 0.0f;
    const float flipSpin   = (air > 0.22f) ? (std::sin((air - 0.22f) * 6.5f) * 0.55f) : 0.0f;

    Mat4 root = Mat4::translation({pos.x, pos.y + air, pos.z}) * Mat4::yawMatrix(yaw);
    Mat4 boardMat = root
                  * Mat4::rotateZ(olliePitch)
                  * Mat4::rotateX(carveRoll * 0.75f + flipSpin);
    Mat4 bodyMat  = root
                  * Mat4::translation({0.0f, pumpBob, 0.0f})
                  * Mat4::rotateX(carveRoll)
                  * Mat4::rotateZ(olliePitch * 0.35f);

    OutfitColors pal   = getOutfitPalette(outfitIdx);
    Material boardBodyM = solidMat(mats, {1.0f, 1.0f, 1.0f}, 0.62f, 0.15f);
    Material boardArtM  = mats.deckMat(deckIdx);
    Material hoodieMat  = mats.hoodieMat(outfitIdx);
    Material pantsMat   = mats.pantsMat(outfitIdx);
    Material faceMat    = mats.get(MAT_SKATER_FACE);
    if (faceMat.albedoTex == 0) faceMat = mats.get(MAT_SKIN);
    Material headwMat   = tintedMat(mats, MAT_CAP_FABRIC, pal.capColor);
    Material detailMat  = solidMat(mats, {1.0f, 1.0f, 1.0f}, 0.72f, 0.0f);

    // Exactly 7 lightweight LOD1 draw items (castShadowFar = false -> zero far-cascade shadow overhead!)
    emitDraw(outItems, mAiBoardBody,  boardMat, boardBodyM, makeSortKey(boardBodyM, MKEY_AI_BOARD),   true, false, 1);
    emitDraw(outItems, mAiBoardArt,   boardMat, boardArtM,  makeSortKey(boardArtM,  MKEY_DECK_ART),   false,false, 1);
    emitDraw(outItems, mAiHoodie,     bodyMat,  hoodieMat,  makeSortKey(hoodieMat,  MKEY_HOODIE),     true, false, 1);
    emitDraw(outItems, mAiPants,      bodyMat,  pantsMat,   makeSortKey(pantsMat,   MKEY_PANTS),      true, false, 1);
    emitDraw(outItems, mAiHead,       bodyMat,  faceMat,    makeSortKey(faceMat,    MKEY_FACE_SKIN),  true, false, 1);
    emitDraw(outItems, mAiHeadwear,   bodyMat,  headwMat,   makeSortKey(headwMat,   MKEY_CAP_CROWN),  true, false, 1);
    emitDraw(outItems, mAiShoesHands, bodyMat,  detailMat,  makeSortKey(detailMat,  MKEY_AI_DETAILS), true, false, 1);
}
