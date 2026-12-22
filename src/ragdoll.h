// 15-Joint Articulated XPBD Ragdoll (hinge/cone joint limits + capsule-vs-world collision),
// Multi-Contact Tumbling Loose Skateboard & Slam Clinic Telemetry.
#pragma once
#include "math3d.h"
#include "skater_pose.h"
#include "world.h"
#include <vector>
#include <string>

struct RagdollImpactOut {
    bool hitGround = false;
    bool boneCracked = false;
    bool boardBounced = false;
    float impactStrength = 0.0f;
    Vec3 impactPos{0, 0, 0};
};

class RagdollSim {
public:
    void reset();

    // Spawn articulated 15-joint XPBD ragdoll & ballistic loose board from skater's live pose.
    void spawn(const Vec3& skaterPos, const Vec3& skaterVel, float yaw, float bodyYaw,
               float crouch, const Mat4& boardMat, const Vec3& impactDir,
               float fallStartY, const std::string& reason, unsigned seed,
               bool goofy = false, const Vec3& bodyUp = Vec3(0.0f, 1.0f, 0.0f));

    // Step XPBD particles + bone/hinge/cone constraints + capsule-vs-world collisions + loose board.
    RagdollImpactOut step(float dt, const World& world, BailPose pose,
                          const Vec2& airTorqueInput = {0.0f, 0.0f});

    static const char* poseName(BailPose pose);

    bool active() const { return m_active; }
    float elapsed() const { return m_elapsed; }
    bool settled() const { return m_settledTime > 0.80f || m_elapsed > 9.0f; }

    const RagdollPose& pose() const { return m_pose; }
    const Mat4& looseBoardMatrix() const { return m_looseBoardMat; }
    Vec3 looseBoardPos() const { return m_boardPos; }
    Vec3 pelvisPos() const { return m_pose.joints[RJ_PELVIS]; }
    Vec3 pelvisVel() const { return (m_nodes[RJ_PELVIS].pos - m_nodes[RJ_PELVIS].prev) * (1.0f / std::max(m_prevDt, 1.0e-3f)); }

    // Slam Clinic telemetry
    const std::string& reason() const { return m_reason; }
    int bailScore() const { return m_bailScore; }
    float peakGForce() const { return m_peakG; }
    float fallDistance() const { return m_fallDist; }
    int brokenBones() const { return m_brokenBones; }
    const uint8_t* boneDamage() const { return m_boneDamage; }

private:
    struct Node {
        Vec3 pos{0, 0, 0};
        Vec3 prev{0, 0, 0};
        float invMass = 1.0f;
        float radius = 0.09f;
        int zone = 1; // 0=head, 1=torso, 2=armL, 3=armR, 4=legL, 5=legR
    };
    struct Constraint {
        int a = 0, b = 0;
        float restLen = 0.25f;
        float compliance = 0.0f; // XPBD inverse stiffness (0 = rigid bone)
        bool minOnly = false;    // anti-collapse brace
    };
    struct Capsule {
        int a = 0, b = 0;
        float radius = 0.08f;
        int zone = 1;
    };

    void buildConstraints();
    void solveTorsoFrame(Vec3& outFwd, Vec3& outUp, Vec3& outRgt) const;
    void enforceConeLimit(int jointIdx, int childIdx, const Vec3& refAxis,
                          float cosMaxAngle, float strength);
    void enforceHingeLimit(int parentIdx, int hingeIdx, int childIdx,
                           const Vec3& bendDir, const Vec3& lateralAxis,
                           float maxBendCos, float strength);
    void solveJointLimits();
    void applyDamage(int zone, float impactSpeed, float zoneMul,
                     const Vec3& impactPos, RagdollImpactOut& out, float& frameMaxImpact);
    void syncPose();

    bool m_active = false;
    float m_elapsed = 0.0f;
    float m_settledTime = 0.0f;
    float m_prevDt = 1.0f / 120.0f;
    unsigned m_seed = 1;

    Node m_nodes[RJ_COUNT];
    std::vector<Constraint> m_constraints;
    std::vector<Capsule> m_capsules;
    RagdollPose m_pose;

    // Loose skateboard ballistic state
    Vec3 m_boardPos{0, 0, 0};
    Vec3 m_boardVel{0, 0, 0};
    Vec3 m_boardEuler{0, 0, 0};     // roll, yaw, pitch
    Vec3 m_boardAngVel{0, 0, 0};
    Mat4 m_looseBoardMat;

    // Slam Clinic damage state
    std::string m_reason;
    float m_fallStartY = 0.0f;
    float m_fallDist = 0.0f;
    float m_peakG = 0.0f;
    int m_bailScore = 0;
    int m_brokenBones = 0;
    float m_zoneDamageFloat[6] = {0, 0, 0, 0, 0, 0};
    uint8_t m_boneDamage[6] = {0, 0, 0, 0, 0, 0};
};
