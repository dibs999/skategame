// 15-Joint Articulated XPBD Ragdoll, Capsule-vs-World Stair Tumbling,
// Multi-Contact Cartwheeling Loose Skateboard & Hall of Meat Physics.
#include "ragdoll.h"
#include <cmath>
#include <algorithm>

static constexpr float RAG_GRAV = 15.2f;

const char* RagdollSim::poseName(BailPose pose) {
    switch (pose) {
    case BAIL_TORPEDO:      return "TORPEDO";
    case BAIL_CANNONBALL:   return "CANNONBALL";
    case BAIL_SPREAD_EAGLE: return "SPREAD EAGLE";
    case BAIL_JUDO:         return "JUDO KICK";
    default:                return "RAGDOLL";
    }
}

void RagdollSim::reset() {
    m_active = false;
    m_elapsed = 0.0f;
    m_settledTime = 0.0f;
    m_prevDt = 1.0f / 120.0f;
    m_pose = RagdollPose{};
    m_pose.active = false;
    m_reason.clear();
    m_fallStartY = 0.0f;
    m_fallDist = 0.0f;
    m_peakG = 0.0f;
    m_bailScore = 0;
    m_brokenBones = 0;
    for (int i = 0; i < 6; i++) {
        m_zoneDamageFloat[i] = 0.0f;
        m_boneDamage[i] = 0;
    }
}

void RagdollSim::buildConstraints() {
    m_constraints.clear();
    m_constraints.reserve(32);
    auto link = [&](int a, int b, float compliance = 0.0f, bool minOnly = false) {
        float d = m_nodes[a].pos.dist(m_nodes[b].pos);
        m_constraints.push_back({a, b, std::max(d, 0.06f), compliance, minOnly});
    };

    // 14 primary anatomical bone links (near-rigid XPBD compliance = 0.0)
    link(RJ_PELVIS,     RJ_SPINE,      0.0f);
    link(RJ_SPINE,      RJ_CHEST,      0.0f);
    link(RJ_CHEST,      RJ_NECK,       0.0f);
    link(RJ_NECK,       RJ_HEAD,       0.0f);
    link(RJ_CHEST,      RJ_SHOULDER_L, 0.0f);
    link(RJ_SHOULDER_L, RJ_ELBOW_L,    0.0f);
    link(RJ_ELBOW_L,    RJ_HAND_L,     0.0f);
    link(RJ_CHEST,      RJ_SHOULDER_R, 0.0f);
    link(RJ_SHOULDER_R, RJ_ELBOW_R,    0.0f);
    link(RJ_ELBOW_R,    RJ_HAND_R,     0.0f);
    link(RJ_PELVIS,     RJ_KNEE_L,     0.0f);
    link(RJ_KNEE_L,     RJ_FOOT_L,     0.0f);
    link(RJ_PELVIS,     RJ_KNEE_R,     0.0f);
    link(RJ_KNEE_R,     RJ_FOOT_R,     0.0f);

    // Rigid torso ribcage & shoulder truss (prevents pancake collapse on slams!)
    link(RJ_SHOULDER_L, RJ_SHOULDER_R, 0.00001f);
    link(RJ_PELVIS,     RJ_CHEST,      0.00005f);
    link(RJ_SPINE,      RJ_SHOULDER_L, 0.00008f);
    link(RJ_SPINE,      RJ_SHOULDER_R, 0.00008f);
    link(RJ_PELVIS,     RJ_SHOULDER_L, 0.00025f);
    link(RJ_PELVIS,     RJ_SHOULDER_R, 0.00025f);
    link(RJ_NECK,       RJ_SHOULDER_L, 0.00008f);
    link(RJ_NECK,       RJ_SHOULDER_R, 0.00008f);

    // Anti-collapse minimum-distance braces
    link(RJ_PELVIS, RJ_HEAD,   0.0002f, true);
    link(RJ_CHEST,  RJ_HEAD,   0.0001f, true);
    link(RJ_KNEE_L, RJ_KNEE_R, 0.0005f, true);
    link(RJ_FOOT_L, RJ_FOOT_R, 0.0008f, true);
    link(RJ_CHEST,  RJ_KNEE_L, 0.0006f, true);
    link(RJ_CHEST,  RJ_KNEE_R, 0.0006f, true);

    // 12 structural limb capsules for stair-step & ledge-edge collision
    m_capsules.clear();
    m_capsules.reserve(12);
    m_capsules.push_back({RJ_PELVIS,     RJ_SPINE,      0.13f, 1});
    m_capsules.push_back({RJ_SPINE,      RJ_CHEST,      0.14f, 1});
    m_capsules.push_back({RJ_CHEST,      RJ_HEAD,       0.11f, 0});
    m_capsules.push_back({RJ_SHOULDER_L, RJ_SHOULDER_R, 0.11f, 1});
    m_capsules.push_back({RJ_SHOULDER_L, RJ_ELBOW_L,    0.075f, 2});
    m_capsules.push_back({RJ_ELBOW_L,    RJ_HAND_L,     0.065f, 2});
    m_capsules.push_back({RJ_SHOULDER_R, RJ_ELBOW_R,    0.075f, 3});
    m_capsules.push_back({RJ_ELBOW_R,    RJ_HAND_R,     0.065f, 3});
    m_capsules.push_back({RJ_PELVIS,     RJ_KNEE_L,     0.095f, 4});
    m_capsules.push_back({RJ_KNEE_L,     RJ_FOOT_L,     0.080f, 4});
    m_capsules.push_back({RJ_PELVIS,     RJ_KNEE_R,     0.095f, 5});
    m_capsules.push_back({RJ_KNEE_R,     RJ_FOOT_R,     0.080f, 5});
}

void RagdollSim::solveTorsoFrame(Vec3& outFwd, Vec3& outUp, Vec3& outRgt) const {
    Vec3 spine = m_nodes[RJ_CHEST].pos - m_nodes[RJ_PELVIS].pos;
    outUp = (spine.len2() > 1e-5f) ? spine.normalized() : Vec3(0.0f, 1.0f, 0.0f);

    Vec3 sho = m_nodes[RJ_SHOULDER_R].pos - m_nodes[RJ_SHOULDER_L].pos;
    Vec3 rgt = (sho.len2() > 1e-5f) ? sho.normalized() : Vec3(0.0f, 0.0f, 1.0f);

    // +X = fwd, +Y = up, +Z = right => cross(+Y, +Z) = +X
    Vec3 fwd = outUp.cross(rgt);
    if (fwd.len2() < 1e-5f) {
        fwd = m_pose.torsoFwd;
        fwd = fwd - outUp * fwd.dot(outUp);
        if (fwd.len2() < 1e-5f) fwd = (std::fabs(outUp.y) < 0.9f) ? Vec3(0, 1, 0).cross(outUp) : Vec3(1, 0, 0);
    }
    outFwd = fwd.normalized();
    outRgt = outFwd.cross(outUp).normalized();
}

void RagdollSim::enforceConeLimit(int jointIdx, int childIdx, const Vec3& refAxis,
                                  float cosMaxAngle, float strength) {
    Node& nj = m_nodes[jointIdx];
    Node& nc = m_nodes[childIdx];
    Vec3 d = nc.pos - nj.pos;
    float len = d.len();
    if (len < 1e-5f) return;
    Vec3 dir = d / len;
    Vec3 ref = refAxis.normalized();
    if (ref.len2() < 1e-5f) return;

    float c = dir.dot(ref);
    if (c >= cosMaxAngle) return;

    // Project onto boundary of the allowed cone around ref
    Vec3 perp = dir - ref * c;
    float pLen = perp.len();
    if (pLen < 1e-5f) {
        Vec3 any = (std::fabs(ref.y) < 0.9f) ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
        perp = any.cross(ref).normalized();
    } else {
        perp = perp / pLen;
    }
    float sinMax = std::sqrt(std::max(0.0f, 1.0f - cosMaxAngle * cosMaxAngle));
    Vec3 targetDir = (ref * cosMaxAngle + perp * sinMax).normalized();
    Vec3 targetPos = nj.pos + targetDir * len;
    Vec3 corr = (targetPos - nc.pos) * strength;

    float wSum = nj.invMass + nc.invMass;
    if (wSum <= 0.0f) return;
    nc.pos += corr * (nc.invMass / wSum);
    nj.pos -= corr * (nj.invMass / wSum);
}

void RagdollSim::enforceHingeLimit(int parentIdx, int hingeIdx, int childIdx,
                                   const Vec3& bendDir, const Vec3& lateralAxis,
                                   float maxBendCos, float strength) {
    Node& np = m_nodes[parentIdx];
    Node& nh = m_nodes[hingeIdx];
    Node& nc = m_nodes[childIdx];

    Vec3 uRaw = nh.pos - np.pos;
    Vec3 sRaw = nc.pos - nh.pos;
    float uLen = uRaw.len();
    float sLen = sRaw.len();
    if (uLen < 1e-5f || sLen < 1e-5f) return;

    Vec3 u = uRaw / uLen; // straight extension axis (parent -> hinge)
    Vec3 s = sRaw / sLen; // current child segment direction (hinge -> child)

    // Orthonormal hinge frame: u (extension), b (allowed flexion direction), l (lateral)
    Vec3 b = bendDir - u * bendDir.dot(u);
    if (b.len2() < 1e-5f) {
        b = lateralAxis.cross(u);
    }
    if (b.len2() < 1e-5f) return;
    b = b.normalized();
    Vec3 l = u.cross(b).normalized();

    float sU = s.dot(u);
    float sB = s.dot(b);
    float sL = s.dot(l);

    bool violated = false;
    // 1. Keep limb near sagittal hinge plane (max ~18 deg sideways twist)
    constexpr float MAX_LAT = 0.30f;
    if (sL > MAX_LAT)       { sL = MAX_LAT;  violated = true; }
    else if (sL < -MAX_LAT) { sL = -MAX_LAT; violated = true; }

    // 2. Forbid hyperextension past 0 deg (knees never bend forward, elbows never bend backward!)
    if (sB < -0.02f) {
        sB = 0.0f;
        if (sU < 0.0f) sU = 0.1f;
        violated = true;
    }

    // 3. Enforce max anatomical flexion (~145 deg -> sU >= maxBendCos)
    if (sU < maxBendCos) {
        sU = maxBendCos;
        sB = std::sqrt(std::max(0.0f, 1.0f - sU * sU - sL * sL));
        violated = true;
    }

    if (!violated) return;

    Vec3 clamped = u * sU + b * sB + l * sL;
    if (clamped.len2() < 1e-6f) clamped = u;
    Vec3 targetPos = nh.pos + clamped.normalized() * sLen;
    Vec3 corr = (targetPos - nc.pos) * strength;

    float wSum = nh.invMass + nc.invMass;
    if (wSum <= 0.0f) return;
    nc.pos += corr * (nc.invMass / wSum);
    nh.pos -= corr * (nh.invMass / wSum);
}

void RagdollSim::solveJointLimits() {
    Vec3 tFwd, tUp, tRgt;
    solveTorsoFrame(tFwd, tUp, tRgt);

    // 1. Spine alignment & gentle bend cone (max ~28 deg)
    enforceConeLimit(RJ_PELVIS, RJ_SPINE, tUp, 0.88f, 0.65f);
    Vec3 lowerSpine = (m_nodes[RJ_SPINE].pos - m_nodes[RJ_PELVIS].pos).normalized();
    if (lowerSpine.len2() > 0.1f) {
        enforceConeLimit(RJ_SPINE, RJ_CHEST, lowerSpine, 0.86f, 0.65f);
    }

    // 2. Neck & Head cones (no neck collapsing into ribcage!)
    enforceConeLimit(RJ_CHEST, RJ_NECK, tUp, 0.88f, 0.72f);
    Vec3 neckDir = (m_nodes[RJ_NECK].pos - m_nodes[RJ_CHEST].pos).normalized();
    enforceConeLimit(RJ_NECK, RJ_HEAD, (neckDir.len2() > 0.1f ? neckDir : tUp), 0.78f, 0.75f);

    // 3. Shoulder ball-socket cones (105 deg around natural outward-forward-down resting axis)
    Vec3 shoRefL = (-tRgt * 0.65f + tFwd * 0.42f - tUp * 0.40f).normalized();
    Vec3 shoRefR = ( tRgt * 0.65f + tFwd * 0.42f - tUp * 0.40f).normalized();
    enforceConeLimit(RJ_SHOULDER_L, RJ_ELBOW_L, shoRefL, -0.26f, 0.55f);
    enforceConeLimit(RJ_SHOULDER_R, RJ_ELBOW_R, shoRefR, -0.26f, 0.55f);

    // 4. Elbow anatomical hinge limits (0..145 deg forward/inward flexion only!)
    Vec3 elbBendL = (tFwd * 0.82f + tRgt * 0.45f + tUp * 0.25f).normalized();
    Vec3 elbBendR = (tFwd * 0.82f - tRgt * 0.45f + tUp * 0.25f).normalized();
    enforceHingeLimit(RJ_SHOULDER_L, RJ_ELBOW_L, RJ_HAND_L, elbBendL, tRgt, -0.80f, 0.82f);
    enforceHingeLimit(RJ_SHOULDER_R, RJ_ELBOW_R, RJ_HAND_R, elbBendR, tRgt, -0.80f, 0.82f);

    // 5. Hip ball-socket cones (85 deg around downward-forward-slightly-outward axis)
    Vec3 hipRefL = (-tUp * 0.82f + tFwd * 0.48f - tRgt * 0.20f).normalized();
    Vec3 hipRefR = (-tUp * 0.82f + tFwd * 0.48f + tRgt * 0.20f).normalized();
    enforceConeLimit(RJ_PELVIS, RJ_KNEE_L, hipRefL, 0.08f, 0.62f);
    enforceConeLimit(RJ_PELVIS, RJ_KNEE_R, hipRefR, 0.08f, 0.62f);

    // 6. Knee anatomical hinge limits (0..145 deg strictly backward toward -torsoFwd!)
    enforceHingeLimit(RJ_PELVIS, RJ_KNEE_L, RJ_FOOT_L, -tFwd, tRgt, -0.82f, 0.88f);
    enforceHingeLimit(RJ_PELVIS, RJ_KNEE_R, RJ_FOOT_R, -tFwd, tRgt, -0.82f, 0.88f);
}

void RagdollSim::applyDamage(int zone, float impactSpeed, float zoneMul,
                             const Vec3& impactPos, RagdollImpactOut& out,
                             float& frameMaxImpact) {
    if (zone < 0 || zone >= 6) zone = 1;
    out.hitGround = true;
    if (impactSpeed > frameMaxImpact) {
        frameMaxImpact = impactSpeed;
        out.impactPos = impactPos;
    }
    float gForce = impactSpeed * 3.25f;
    if (gForce > m_peakG) m_peakG = gForce;
    m_zoneDamageFloat[zone] += impactSpeed * zoneMul;
    m_bailScore += (int)(impactSpeed * 38.0f);

    uint8_t prevTier = m_boneDamage[zone];
    uint8_t newTier = prevTier;
    if (m_zoneDamageFloat[zone] > 36.0f) newTier = 2;
    else if (m_zoneDamageFloat[zone] > 15.0f) newTier = std::max<uint8_t>(newTier, 1);

    if (newTier > prevTier) {
        m_boneDamage[zone] = newTier;
        if (newTier == 2) {
            m_brokenBones++;
            m_bailScore += 650;
            out.boneCracked = true;
            m_pose.impactFlash = 1.0f;
        }
    }
}

void RagdollSim::spawn(const Vec3& skaterPos, const Vec3& skaterVel, float yaw, float bodyYaw,
                       float crouch, const Mat4& boardMat, const Vec3& impactDir,
                       float fallStartY, const std::string& reason, unsigned seed) {
    reset();
    m_active = true;
    m_pose.active = true;
    m_seed = seed ? seed : 1337u;
    m_reason = reason;
    m_fallStartY = std::max(fallStartY, skaterPos.y);
    m_fallDist = std::max(0.0f, m_fallStartY - skaterPos.y);

    Vec3 fwd = fwdFromYaw(bodyYaw);
    Vec3 rgt = rightFromYaw(bodyYaw);
    Vec3 up{0.0f, 1.0f, 0.0f};

    float hipH = 0.88f - crouch * 0.24f;
    Vec3 pelvis = skaterPos + up * hipH;
    Vec3 spine  = pelvis + up * 0.21f + fwd * 0.02f;
    Vec3 chest  = spine  + up * 0.22f + fwd * 0.02f;
    Vec3 neck   = chest  + up * 0.10f + fwd * 0.01f;
    Vec3 head   = neck   + up * 0.14f;
    Vec3 shoL   = chest - rgt * 0.20f - up * 0.02f;
    Vec3 elbL   = shoL  - rgt * 0.14f - up * 0.24f + fwd * 0.05f;
    Vec3 handL  = elbL  - rgt * 0.08f - up * 0.21f + fwd * 0.13f;
    Vec3 shoR   = chest + rgt * 0.20f - up * 0.02f;
    Vec3 elbR   = shoR  + rgt * 0.14f - up * 0.24f + fwd * 0.05f;
    Vec3 handR  = elbR  + rgt * 0.08f - up * 0.21f + fwd * 0.13f;
    Vec3 kneeL  = pelvis - rgt * 0.11f - up * 0.40f + fwd * 0.10f;
    Vec3 footL  = skaterPos + fwd * 0.20f - rgt * 0.08f + up * 0.08f;
    Vec3 kneeR  = pelvis + rgt * 0.11f - up * 0.40f - fwd * 0.05f;
    Vec3 footR  = skaterPos - fwd * 0.20f + rgt * 0.08f + up * 0.08f;

    // Exact enum order of RagdollJoint (15 joints)
    Vec3 initPos[RJ_COUNT] = {
        pelvis, spine, chest, neck, head,
        shoL, elbL, handL,
        shoR, elbR, handR,
        kneeL, footL,
        kneeR, footR
    };
    float radii[RJ_COUNT] = {
        0.13f, 0.13f, 0.14f, 0.08f, 0.12f,
        0.09f, 0.07f, 0.06f,
        0.09f, 0.07f, 0.06f,
        0.09f, 0.08f,
        0.09f, 0.08f
    };
    float invMasses[RJ_COUNT] = {
        0.55f, 0.65f, 0.60f, 0.90f, 0.85f,
        0.95f, 1.15f, 1.35f,
        0.95f, 1.15f, 1.35f,
        0.95f, 1.15f,
        0.95f, 1.15f
    };
    int zones[RJ_COUNT] = {
        1, 1, 1, 0, 0,
        2, 2, 2,
        3, 3, 3,
        4, 4,
        5, 5
    };

    // Realistic forward-pitch tumble angular kick around COM
    float initDt = 1.0f / 120.0f;
    Vec3 tumbleAxis = rgt * randRange(m_seed, 0.8f, 1.45f) + fwd * randRange(m_seed, -0.45f, 0.45f);
    float tumbleRate = clampf(skaterVel.len() * 0.46f + 2.4f, 2.4f, 9.0f);

    for (int i = 0; i < RJ_COUNT; i++) {
        m_nodes[i].pos = initPos[i];
        m_nodes[i].radius = radii[i];
        m_nodes[i].invMass = invMasses[i];
        m_nodes[i].zone = zones[i];

        Vec3 rel = initPos[i] - pelvis;
        Vec3 angV = tumbleAxis.cross(rel) * tumbleRate;
        Vec3 kick = impactDir * randRange(m_seed, 0.9f, 2.3f);
        Vec3 jitter(randRange(m_seed, -0.55f, 0.55f),
                    randRange(m_seed, 0.45f, 1.65f),
                    randRange(m_seed, -0.55f, 0.55f));
        Vec3 v0 = skaterVel * 0.94f + angV + kick + jitter;
        m_nodes[i].prev = initPos[i] - v0 * initDt;
    }

    buildConstraints();
    syncPose();

    // Launch loose skateboard ballistically with realistic cartwheel spin
    m_boardPos = boardMat.transformPoint({0.0f, 0.05f, 0.0f});
    m_boardVel = skaterVel * 0.88f + fwdFromYaw(yaw) * randRange(m_seed, 1.4f, 3.6f)
               + Vec3(randRange(m_seed, -1.9f, 1.9f), randRange(m_seed, 2.4f, 4.4f), randRange(m_seed, -1.9f, 1.9f));
    m_boardEuler = {randRange(m_seed, -0.4f, 0.4f), yaw, randRange(m_seed, -0.3f, 0.3f)};
    m_boardAngVel = {randRange(m_seed, 7.0f, 14.5f), randRange(m_seed, -9.0f, 9.0f), randRange(m_seed, -6.5f, 6.5f)};
    m_looseBoardMat = boardMat;

    m_bailScore = 150 + (int)(skaterVel.len() * 28.0f);
    m_pose.impactIntensity = 1.0f;
    m_pose.impactFlash = 0.65f;
}

void RagdollSim::syncPose() {
    for (int i = 0; i < RJ_COUNT; i++) {
        m_pose.joints[i] = m_nodes[i].pos;
    }
    Vec3 tFwd, tUp, tRgt;
    solveTorsoFrame(tFwd, tUp, tRgt);
    m_pose.pelvisUp  = tUp;
    m_pose.pelvisFwd = tFwd;
    m_pose.torsoUp   = tUp;
    m_pose.torsoFwd  = tFwd;

    Vec3 headUp = m_nodes[RJ_HEAD].pos - m_nodes[RJ_NECK].pos;
    headUp = (headUp.len2() > 1e-5f) ? headUp.normalized() : tUp;
    Vec3 hFwd = tFwd - headUp * tFwd.dot(headUp);
    m_pose.headFwd = (hFwd.len2() > 1e-5f) ? hFwd.normalized() : tFwd;
}

RagdollImpactOut RagdollSim::step(float dt, const World& world, BailPose pose,
                                  const Vec2& airTorqueInput) {
    RagdollImpactOut out;
    if (!m_active || dt <= 1e-6f) return out;

    m_elapsed += dt;
    m_pose.impactIntensity = dampf(m_pose.impactIntensity, 0.0f, 3.5f, dt);
    m_pose.impactFlash     = dampf(m_pose.impactFlash,     0.0f, 6.5f, dt);

    // Bail pose aerodynamic drag & bounce tuning
    float airDrag = 0.14f;
    float bounceBase = 0.24f;
    if (pose == BAIL_TORPEDO)           { airDrag = 0.04f; bounceBase = 0.20f; }
    else if (pose == BAIL_SPREAD_EAGLE) { airDrag = 0.48f; bounceBase = 0.18f; }
    else if (pose == BAIL_CANNONBALL)   { airDrag = 0.09f; bounceBase = 0.44f; }
    else if (pose == BAIL_JUDO)         { airDrag = 0.16f; bounceBase = 0.28f; }

    Vec3 tFwd, tUp, tRgt;
    solveTorsoFrame(tFwd, tUp, tRgt);

    // Compute approximate COM & check whether airborne for Hall of Meat mid-air torque!
    Vec3 com = (m_nodes[RJ_PELVIS].pos + m_nodes[RJ_SPINE].pos + m_nodes[RJ_CHEST].pos) * (1.0f / 3.0f);
    SupportInfo comSup = world.supportInfo(com.x, com.z, com.y + 0.6f);
    bool airborne = (com.y - comSup.y) > 0.42f;

    // 1. XPBD Symplectic Predict Step (Time-Corrected Verlet for silky 0.35x Slow-Mo + Pose Muscles + Mid-Air Torque)
    float prevDt = (m_prevDt > 1e-5f) ? m_prevDt : dt;
    float dtRatio = clampf(dt / prevDt, 0.20f, 4.0f);
    float totalSpeed = 0.0f;
    Vec3 pelvis = m_nodes[RJ_PELVIS].pos;
    Vec3 chest  = m_nodes[RJ_CHEST].pos;
    Vec3 comVel = (m_nodes[RJ_PELVIS].pos - m_nodes[RJ_PELVIS].prev) * (1.0f / prevDt);

    for (int i = 0; i < RJ_COUNT; i++) {
        Node& n = m_nodes[i];
        Vec3 vel = (n.pos - n.prev) * (1.0f / prevDt);
        totalSpeed += vel.len();

        Vec3 poseForce{0.0f, 0.0f, 0.0f};
        if (pose == BAIL_CANNONBALL) {
            if (i != RJ_PELVIS && i != RJ_SPINE && i != RJ_CHEST) {
                poseForce = (pelvis + tFwd * 0.12f - n.pos) * 24.0f;
            }
        } else if (pose == BAIL_SPREAD_EAGLE) {
            if (i == RJ_HAND_L || i == RJ_ELBOW_L)      poseForce = (-tRgt * 16.0f + tUp * 6.0f);
            else if (i == RJ_HAND_R || i == RJ_ELBOW_R) poseForce = ( tRgt * 16.0f + tUp * 6.0f);
            else if (i == RJ_FOOT_L || i == RJ_KNEE_L)  poseForce = (-tRgt * 12.0f - tUp * 10.0f);
            else if (i == RJ_FOOT_R || i == RJ_KNEE_R)  poseForce = ( tRgt * 12.0f - tUp * 10.0f);
        } else if (pose == BAIL_TORPEDO) {
            // Streamline straight along flight direction, arms pinned to hips!
            Vec3 diveDir = (comVel.len2() > 4.0f) ? comVel.normalized() : tFwd;
            if (i == RJ_HEAD || i == RJ_NECK)           poseForce = diveDir * 14.0f;
            else if (i == RJ_FOOT_L || i == RJ_FOOT_R)  poseForce = -diveDir * 14.0f;
            else if (i == RJ_HAND_L || i == RJ_HAND_R)  poseForce = (pelvis - n.pos) * 14.0f;
        } else if (pose == BAIL_JUDO) {
            if (i == RJ_FOOT_L || i == RJ_KNEE_L)       poseForce = tFwd * 22.0f + tUp * 8.0f;
            else if (i == RJ_FOOT_R)                    poseForce = -tUp * 12.0f + tRgt * 8.0f;
            else if (i == RJ_HAND_L || i == RJ_HAND_R)  poseForce = -tFwd * 10.0f + tUp * 10.0f;
        }

        // Interactive mid-air spin torque (WASD / left stick lets player flip & aim slams!)
        if (airborne && airTorqueInput.len2() > 0.02f) {
            Vec3 rel = n.pos - com;
            Vec3 spinAxis = tRgt * (airTorqueInput.y * 16.0f) + tUp * (airTorqueInput.x * 16.0f);
            poseForce += spinAxis.cross(rel);
            // Small aerial nudge so player can steer onto stairs/rails in Hall of Meat
            if (i == RJ_PELVIS || i == RJ_CHEST) {
                poseForce += Vec3(tRgt.x, 0.0f, tRgt.z) * (airTorqueInput.x * 3.5f);
            }
        }

        Vec3 acc(0.0f, -RAG_GRAV, 0.0f);
        acc += poseForce;

        float dampFactor = std::max(0.0f, 1.0f - airDrag * dt);
        Vec3 next = n.pos + (n.pos - n.prev) * (dtRatio * dampFactor) + acc * (dt * dt);
        n.prev = n.pos;
        n.pos = next;
    }

    // 2. XPBD Constraint & Anatomical Joint-Limit Relaxation (6 iterations)
    const int kIters = 6;
    const float invDt2 = 1.0f / (dt * dt);
    for (int iter = 0; iter < kIters; iter++) {
        // Distance & torso-truss constraints (XPBD alpha = compliance / dt^2)
        for (const auto& c : m_constraints) {
            Node& na = m_nodes[c.a];
            Node& nb = m_nodes[c.b];
            Vec3 delta = nb.pos - na.pos;
            float dist = delta.len();
            if (dist < 1e-6f) continue;
            if (c.minOnly && dist >= c.restLen) continue;
            float C = dist - c.restLen;
            float wSum = na.invMass + nb.invMass;
            if (wSum <= 0.0f) continue;
            float alpha = c.compliance * invDt2;
            float lambda = -C / (wSum + alpha);
            Vec3 corr = (delta / dist) * lambda;
            na.pos -= corr * na.invMass;
            nb.pos += corr * nb.invMass;
        }

        // Anatomical hinge (knees/elbows) & ball-socket cone (spine/neck/shoulders/hips) limits
        solveJointLimits();
    }

    // 3. Joint Sphere Collisions + 12 Limb Capsule-vs-World Collisions (Stair/Ledge Tumbling!)
    float frameMaxImpact = 0.0f;

    // 3a. Joint sphere collisions
    for (int i = 0; i < RJ_COUNT; i++) {
        Node& n = m_nodes[i];
        Vec3 vel = (n.pos - n.prev) * (1.0f / dt);

        // Ground / ramp / stair / bowl / culvert support
        SupportInfo sup = world.supportInfo(n.pos.x, n.pos.z, n.pos.y + 0.55f);
        float minY = sup.y + n.radius;
        if (n.pos.y < minY) {
            float vn = -vel.dot(sup.normal);
            n.pos.y = minY;
            if (vn > 0.45f) {
                Vec3 vnVec = sup.normal * vn;
                Vec3 vtVec = vel + vnVec;
                // Surface-tuned sliding friction (grass/asphalt catch harder than smooth concrete)
                float fric = (sup.surf == SURF_GRASS) ? 0.62f : (sup.surf == SURF_ASPHALT ? 0.72f : 0.78f);
                Vec3 newVel = vtVec * fric + sup.normal * (vn * bounceBase);
                n.prev = n.pos - newVel * dt;

                if (vn > 2.6f) {
                    float zMul = (n.zone == 0) ? 3.4f : (n.zone == 1 ? 2.6f : 2.3f);
                    applyDamage(n.zone, vn, zMul, n.pos, out, frameMaxImpact);
                }
            } else {
                // Sliding & rolling friction on ground / sloped stairs
                Vec3 newVel = vel * (sup.normal.y < 0.92f ? 0.92f : 0.84f);
                newVel.y = std::max(0.0f, newVel.y);
                n.prev = n.pos - newVel * dt;
            }
        }

        // Wall / solid box / stair riser collision
        Vec3 preV = (n.pos - n.prev) * (1.0f / dt);
        Vec3 hitV = preV;
        WallHit wh = world.collideSphere(n.pos, hitV, n.radius);
        if (wh.hit) {
            float impactV = std::max(0.0f, -preV.dot(wh.normal));
            Vec3 bounced = hitV * 0.68f + wh.normal * (impactV * (bounceBase + 0.06f));
            n.prev = n.pos - bounced * dt;
            if (impactV > 3.0f) {
                float zMul = (n.zone == 0) ? 3.6f : 2.9f;
                applyDamage(n.zone, impactV, zMul, n.pos, out, frameMaxImpact);
            }
        }
    }

    // 3b. Limb capsule interior collisions (prevents bones clipping through stair nosings & rails!)
    const float sampleTs[2] = {0.35f, 0.65f};
    for (const auto& cap : m_capsules) {
        Node& na = m_nodes[cap.a];
        Node& nb = m_nodes[cap.b];
        for (int s = 0; s < 2; s++) {
            float t = sampleTs[s];
            float wa = 1.0f - t;
            float wb = t;
            Vec3 p = na.pos.lerp(nb.pos, t);
            Vec3 pPrev = na.prev.lerp(nb.prev, t);
            Vec3 pVel = (p - pPrev) * (1.0f / dt);

            // Heightfield / stair-step support check
            SupportInfo sup = world.supportInfo(p.x, p.z, p.y + 0.45f);
            float penY = (sup.y + cap.radius) - p.y;
            if (penY > 0.002f) {
                float denom = wa * wa + wb * wb;
                na.pos.y += penY * (wa / denom);
                nb.pos.y += penY * (wb / denom);
                float vn = -pVel.dot(sup.normal);
                if (vn > 0.6f) {
                    // Impart realistic angular tumble kick + friction along bone endpoints!
                    Vec3 impulse = sup.normal * (vn * (1.0f + bounceBase) * 0.55f)
                                 - (pVel + sup.normal * vn) * 0.18f;
                    na.prev -= impulse * (wa * dt);
                    nb.prev -= impulse * (wb * dt);
                    if (vn > 3.4f) {
                        applyDamage(cap.zone, vn * 0.85f, 2.0f, p, out, frameMaxImpact);
                    }
                }
            }

            // Solid wall / stair-edge box collision on capsule midpoint
            Vec3 testPos = na.pos.lerp(nb.pos, t);
            Vec3 testVel = pVel;
            WallHit cwh = world.collideSphere(testPos, testVel, cap.radius);
            if (cwh.hit) {
                Vec3 push = testPos - na.pos.lerp(nb.pos, t);
                float denom = wa * wa + wb * wb;
                na.pos += push * (wa / denom);
                nb.pos += push * (wb / denom);
                float impactV = std::max(0.0f, -pVel.dot(cwh.normal));
                if (impactV > 1.2f) {
                    Vec3 imp = cwh.normal * (impactV * 0.45f);
                    na.prev -= imp * (wa * dt);
                    nb.prev -= imp * (wb * dt);
                    if (impactV > 3.6f) {
                        applyDamage(cap.zone, impactV * 0.85f, 2.2f, testPos, out, frameMaxImpact);
                    }
                }
            }
        }
    }

    // One final light bone-length restoration pass after collisions so limbs never stretch
    for (int i = 0; i < 14 && i < (int)m_constraints.size(); i++) {
        const auto& c = m_constraints[i];
        Node& na = m_nodes[c.a];
        Node& nb = m_nodes[c.b];
        Vec3 delta = nb.pos - na.pos;
        float dist = delta.len();
        if (dist < 1e-6f) continue;
        float wSum = na.invMass + nb.invMass;
        if (wSum <= 0.0f) continue;
        Vec3 corr = delta * ((dist - c.restLen) / (dist * wSum)) * 0.65f;
        na.pos += corr * na.invMass;
        nb.pos -= corr * nb.invMass;
    }

    if (frameMaxImpact > 2.6f) {
        out.impactStrength = clampf(frameMaxImpact / 14.0f, 0.2f, 1.0f);
        m_pose.impactIntensity = std::max(m_pose.impactIntensity, out.impactStrength);
    }

    // Track drop distance from true air apex to lowest pelvis point reached
    float drop = m_fallStartY - (m_nodes[RJ_PELVIS].pos.y - 0.13f);
    if (drop > m_fallDist) m_fallDist = drop;

    // 4. Multi-Contact Cartwheeling Loose Skateboard Simulation
    m_boardVel.y -= RAG_GRAV * dt;
    m_boardVel *= (1.0f - 0.14f * dt);
    m_boardPos += m_boardVel * dt;
    m_boardEuler += m_boardAngVel * dt;
    m_boardAngVel *= (1.0f - 0.72f * dt);

    WallHit bwh = world.collideSphere(m_boardPos, m_boardVel, 0.20f);
    if (bwh.hit) {
        m_boardVel = m_boardVel.reflect(bwh.normal) * 0.48f;
        m_boardAngVel += Vec3(randRange(m_seed, -5.0f, 5.0f),
                              randRange(m_seed, -6.0f, 6.0f),
                              randRange(m_seed, -5.0f, 5.0f));
        out.boardBounced = true;
    }

    m_looseBoardMat = Mat4::translation(m_boardPos)
                    * Mat4::yawMatrix(m_boardEuler.y)
                    * Mat4::rotateZ(m_boardEuler.z)
                    * Mat4::rotateX(m_boardEuler.x);

    // Multi-point contact check (nose, tail, center) imparts real cartwheel torque!
    Vec3 boardAxisX = m_looseBoardMat.transformDir({1.0f, 0.0f, 0.0f}).normalized();
    const float endOffs[3] = {0.0f, 0.38f, -0.38f};
    bool anyBoardContact = false;
    float maxPen = 0.0f;
    for (int k = 0; k < 3; k++) {
        Vec3 pt = m_boardPos + boardAxisX * endOffs[k];
        SupportInfo bsup = world.supportInfo(pt.x, pt.z, pt.y + 0.45f);
        float pen = (bsup.y + 0.055f) - pt.y;
        if (pen > 0.0f) {
            anyBoardContact = true;
            if (pen > maxPen) maxPen = pen;
            if (k != 0 && std::fabs(m_boardVel.y) > 1.0f) {
                // Nose/tail strike kicks pitch & flip spin!
                float sign = (k == 1) ? -1.0f : 1.0f;
                m_boardAngVel.z += sign * std::fabs(m_boardVel.y) * 1.4f;
                m_boardAngVel.x += randRange(m_seed, -2.5f, 2.5f);
            }
        }
    }
    if (anyBoardContact) {
        m_boardPos.y += maxPen;
        if (m_boardVel.y < -1.5f) {
            m_boardVel.y = -m_boardVel.y * 0.40f;
            m_boardVel.x *= 0.78f;
            m_boardVel.z *= 0.78f;
            m_boardAngVel.x *= 0.72f;
            m_boardAngVel.z *= 0.72f;
            out.boardBounced = true;
        } else {
            m_boardVel.y = std::max(0.0f, m_boardVel.y);
            m_boardVel.x *= std::max(0.0f, 1.0f - 4.2f * dt);
            m_boardVel.z *= std::max(0.0f, 1.0f - 4.2f * dt);
            float nearestFlip = (std::fabs(wrapAngle(m_boardEuler.x)) > PI * 0.5f) ? PI : 0.0f;
            m_boardEuler.x = dampAngle(m_boardEuler.x, nearestFlip, 9.0f, dt);
            m_boardEuler.z = dampAngle(m_boardEuler.z, 0.0f, 9.0f, dt);
            m_boardAngVel *= std::max(0.0f, 1.0f - 7.5f * dt);
        }
        m_looseBoardMat = Mat4::translation(m_boardPos)
                        * Mat4::yawMatrix(m_boardEuler.y)
                        * Mat4::rotateZ(m_boardEuler.z)
                        * Mat4::rotateX(m_boardEuler.x);
    }

    // Track settle timer
    float avgSpd = totalSpeed / (float)RJ_COUNT;
    if (avgSpd < 0.85f && m_elapsed > 0.75f) m_settledTime += dt;
    else m_settledTime = 0.0f;

    (void)chest;
    m_prevDt = dt;
    syncPose();
    return out;
}
