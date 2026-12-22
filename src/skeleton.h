// The 22-bone skeleton shared by the rider and the people of the city: bind pose (same numbers as
// tools/blender/rig.py), limb solving and bone matrices from joint positions.
#pragma once
#include "math3d.h"
#include <algorithm>
#include <cmath>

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
inline void computeBindPose(Mat4 outBind[BONE_TOTAL]) {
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

inline void build22BoneSkeleton(const SkeletonInputs& in, Mat4 outWorld[BONE_TOTAL]) {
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
