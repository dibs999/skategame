// V4 Continuous 22-Bone CPU-Skinned 3D Skater, Sculpted Face (MAT_SKATER_FACE),
// Dynamic Board Flex/Wear & Bushing Squish, Analytical 2-Bone IK,
// Board-in-Hand Walking Carry, EA Skate 3 Sprint Under-Arm Tuck, On-Foot Jump Tuck,
// Running/Mid-Air Caveman Throw-Down, Clean Fakie/Ramp Rollback Posture,
// Skate 3 Wallride/Skitch/Push/Carve/Speed-Tuck/Trick/Grab/Grind/Lip Animations,
// 15-Joint XPBD Ragdoll Skinning, Lightweight AI Skater LOD Rig, and Session Marker.
#pragma once

#include <cstdint>
#include <vector>
#include "math3d.h"
#include "glcore.h"
#include "skater_pose.h"
#include "texgen.h"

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

    // Lightweight static/rigid LOD1 skater+board rig for ambient AI skaters (~7 draw items, zero CPU skinning)
    void collectAiSkaterItems(const Vec3& pos, float yaw, float speed, float airH,
                              float animPhase, int outfitIdx, int deckIdx,
                              const MaterialLibrary& mats,
                              std::vector<DrawItem>& outItems) const;

    int skateboardTriCount() const { return mBoardTriCount; }
    int skaterTriCount() const { return mSkaterTriCount; }
    const PoseSnapshot& lastPose() const { return mLastPose; }

private:
    // 2-bone Linear-Blend Skinning rest vertex (zero per-frame heap allocations)
    struct SkinnedVert {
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

    struct SkinnedPart {
        std::vector<SkinnedVert> bindVerts;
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
    SkinnedPart mSkinnedHoodie;       // Unified torso + deltoids + sleeves + elbows + ribbed cuffs + hood + pocket
    SkinnedPart mSkinnedPants;        // Unified pelvis + crotch saddle + thighs + knees + calves + stacked cuffs
    SkinnedPart mSkinnedHeadNeck;     // Continuous sculpted head (MAT_SKATER_FACE) + anatomical neck
    SkinnedPart mSkinnedHands;        // Continuous 5-finger articulated L+R hands smoothly bridged into wrists
    SkinnedPart mSkinnedTrim;         // Layered inner tee collar, peek hem & gravity-reactive drawstrings

    // ---- Rigid Bone-Driven High-Poly Accessories ----
    Mesh mHair;                       // Layered 3D stylized skater hair strands
    Mesh mCapCrown;                   // 6-panel snapback crown + top button
    Mesh mCapBrim;                    // Curved visor brim + rear snap strap
    Mesh mBeanie;                     // Slouchy ribbed skate beanie + folded cuff
    Mesh mBackpackBody;               // Street skate backpack + zippered front pouch
    Mesh mBackpackStraps;             // Padded shoulder straps + top haul loop
    Mesh mBelt;                       // Leather belt
    Mesh mBeltBuckle;                 // Beveled metallic buckle
    Mesh mShoeUpperL;                 // Puffy vulcanized skate shoe upper + padded tongue + sock bridge (Left)
    Mesh mShoeUpperR;                 // Puffy vulcanized skate shoe upper + padded tongue + sock bridge (Right)
    Mesh mShoeFoxingL;                // White vulcanized rubber foxing tape + toe bumper (Left)
    Mesh mShoeFoxingR;                // White vulcanized rubber foxing tape + toe bumper (Right)
    Mesh mShoeSoleL;                  // Textured rubber waffle outsole (Left)
    Mesh mShoeSoleR;                  // Textured rubber waffle outsole (Right)
    Mesh mShoeLacesL;                 // Crisscross skate laces (Left)
    Mesh mShoeLacesR;                 // Crisscross skate laces (Right)

    // ---- Lightweight AI Skater LOD1 Rig (~7 draw items per AI skater) ----
    Mesh mAiBoardBody;                // Merged grip + 7-ply + trucks + wheels
    Mesh mAiBoardArt;                 // Underside pro graphic deck
    Mesh mAiHoodie;                   // Baked continuous crouched skate hoodie + arms
    Mesh mAiPants;                    // Baked continuous crouched baggy jeans
    Mesh mAiHead;                     // Baked sculpted head + neck (MAT_SKATER_FACE)
    Mesh mAiHeadwear;                 // Baked headwear (MAT_CAP_FABRIC)
    Mesh mAiShoesHands;               // Merged sneakers + hands + hair (vertex RGB)

    // ---- Session Marker Beacon meshes ----
    Mesh mMarkerBase;                 // Weighted ground collar + dark vertical beacon pole
    Mesh mMarkerGlow;                 // Glowing Skate 3 orange ground ring + cap + directional pennant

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
