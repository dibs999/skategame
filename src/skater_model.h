// The rider and the skateboard: pose from the game state (stance, push, flips, grabs, grinds,
// ragdoll) on a 22-bone skeleton, meshes and textures from assets/models.
#pragma once

#include <cstdint>
#include <vector>
#include "math3d.h"
#include "glcore.h"
#include "skater_pose.h"
#include "texgen.h"
#include "model_asset.h"

class SkaterModel {
public:
    static constexpr int BONE_COUNT = 22;

    // Read-only zero-alloc snapshot of the most recent animated/ragdoll pose & board transform
    // (used for headless geometric verification & collision/clipping audits).
    struct PoseSnapshot {
        bool valid = false;
        bool boardRendered = false;
        bool allMatricesValid = false;
        Mat4 worldBones[BONE_COUNT];
        Mat4 boardMatrix;
        Vec3 rootOrigin{0, 0, 0};
    };

    void init(const MaterialLibrary& mats);
    void destroy();

    void collectDrawItems(const SkaterRenderState& s,
                          const MaterialLibrary& mats,
                          std::vector<DrawItem>& outItems) const;

    int skateboardTriCount() const { return mBoardTriCount; }
    int skaterTriCount() const { return mSkaterTriCount; }
    const PoseSnapshot& lastPose() const { return mLastPose; }

private:
    struct SkinnedPart {
        std::vector<ModelVertex> bindVerts;
        mutable std::vector<Vertex> scratchVerts;
        mutable Mesh mesh;
        int triCount = 0;

        void destroy() {
            bindVerts.clear();
            scratchVerts.clear();
            mesh.destroy();
            triCount = 0;
        }
    };

    struct FlexDeckPart {
        std::vector<Vertex> baseVerts;
        mutable std::vector<Vertex> scratchVerts;
        mutable Mesh mesh;
        int triCount = 0;

        void destroy() {
            baseVerts.clear();
            scratchVerts.clear();
            mesh.destroy();
            triCount = 0;
        }
    };

    // ---- Pro Skateboard meshes (with live flex + boardslide wear) ----
    FlexDeckPart mDeckGrip;           // Top silicon-carbide grip tape surface (dynamic flex)
    FlexDeckPart mDeckPly;            // 7-ply stained laminated maple beveled rim (dynamic flex)
    FlexDeckPart mDeckBottom;         // Bottom pro graphic concave surface (dynamic flex + boardslide wear)
    Mesh mDeckBolts;                  // 8 countersunk Phillips hardware bolt heads
    Mesh mTruckBase;                  // Baseplate + 4 locknuts + pivot cup + angled kingpin + washers
    Mesh mTruckBushing;               // Top cone + bottom barrel polyurethane bushings (squishes on carve/land)
    Mesh mTruckHanger;                // Sculpted tapered wing hanger + pivot pin + axle + locknuts
    Mesh mWheelTire;                  // Revolved conical urethane wheel
    Mesh mWheelBearingMetal;          // Recessed chrome inner/outer bearing races
    Mesh mWheelBearingShield;         // Recessed colored bearing dust shields
    mutable float mLastBoardFlex = 0.0f;
    mutable float mLastDeckWear  = -1.0f;

    // ---- 22-Bone Continuous CPU-Skinned Skater Meshes ----
    Mat4 mInvBind[BONE_COUNT];
    static constexpr int HAIR_SHELLS = 9;
    SkinnedPart mSkin, mHoodie, mJeans;             // head + hands, hooded sweater, trousers
    Mesh mEyes, mCap, mBeanie, mShoeL, mShoeR;      // follow one bone
    Mesh mHair[HAIR_SHELLS];

    // ---- Session Marker Beacon meshes ----
    Mesh mMarkerBase;                 // Weighted ground collar + dark vertical beacon pole
    Mesh mMarkerGlow;                 // Glowing orange ground ring + cap + directional pennant

    bool mInitialized = false;
    int mBoardTriCount = 0;
    int mSkaterTriCount = 0;
    mutable PoseSnapshot mLastPose;

    void skinPart(const SkinnedPart& part, const Mat4 skinMats[BONE_COUNT]) const;
    void updateDeckFlexAndWear(float flex, float wear) const;
    void submitSkinnedCharacter(const Mat4 worldBones[BONE_COUNT],
                                const Vec3& rootOrigin,
                                const SkaterRenderState& s,
                                const MaterialLibrary& mats,
                                std::vector<DrawItem>& outItems) const;
    void appendBoard(const Mat4& boardMat,
                     const SkaterRenderState& s,
                     const MaterialLibrary& mats,
                     std::vector<DrawItem>& outItems) const;
    void appendMarker(const SkaterRenderState& s,
                      const MaterialLibrary& mats,
                      std::vector<DrawItem>& outItems) const;
    void appendRagdollSkater(const SkaterRenderState& s,
                             const MaterialLibrary& mats,
                             std::vector<DrawItem>& outItems) const;
    void appendAnimatedSkater(const SkaterRenderState& s,
                              const MaterialLibrary& mats,
                              std::vector<DrawItem>& outItems) const;
};
