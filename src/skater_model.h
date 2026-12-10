// High-poly articulated 3D skater, pro skateboard, analytical 2-bone IK,
// Skate 3 push/carve/speed-tuck/trick/grab/grind/lip/walk/stand-up animations,
// 15-joint articulated ragdoll visuals, and session marker.
#pragma once

#include <vector>
#include "math3d.h"
#include "glcore.h"
#include "skater_pose.h"
#include "texgen.h"

class SkaterModel {
public:
    void init(const MaterialLibrary& mats);
    void destroy();
    void collectDrawItems(const SkaterRenderState& s,
                          const MaterialLibrary& mats,
                          std::vector<DrawItem>& outItems) const;

    int skateboardTriCount() const { return mBoardTriCount; }
    int skaterTriCount() const { return mSkaterTriCount; }

private:
    // ---- Pro Skateboard meshes ----
    Mesh mDeckGrip;           // Top silicon-carbide grip tape surface
    Mesh mDeckPly;            // 7-ply stained laminated maple beveled rim
    Mesh mDeckBottom;         // Bottom pro graphic concave surface (512x1024 portrait UV)
    Mesh mDeckBolts;          // 8 countersunk Phillips hardware bolt heads
    Mesh mTruckBase;          // Baseplate + 4 locknuts + pivot cup + angled kingpin + washers
    Mesh mTruckBushing;       // Top cone + bottom barrel polyurethane bushings
    Mesh mTruckHanger;        // Sculpted tapered wing hanger + pivot pin + axle + locknuts
    Mesh mWheelTire;          // Revolved conical urethane wheel
    Mesh mWheelBearingMetal;  // Recessed chrome inner/outer bearing races
    Mesh mWheelBearingShield; // Recessed colored bearing dust shields

    // ---- Articulated Skater meshes ----
    Mesh mTorsoHoodie;        // Anatomical hoodie + draped resting hood + kangaroo pocket
    Mesh mTorsoTrim;          // Layered inner tee collar/hem + hanging drawstrings
    Mesh mBackpackBody;       // Street skate backpack + zippered front pouch
    Mesh mBackpackStraps;     // Padded shoulder straps + top haul loop + buckles
    Mesh mPelvis;             // Baggy skate jeans pelvis/waistband
    Mesh mBelt;               // Leather belt + denim belt loops
    Mesh mBeltBuckle;         // Beveled metallic buckle
    Mesh mThigh;              // Baggy skate jeans thigh (y: 0 -> THIGH_LEN)
    Mesh mKneeJoint;          // Seamless denim knee joint cap
    Mesh mShin;               // Baggy skate jeans shin + turned-up cuff (y: 0 -> SHIN_LEN)
    Mesh mShoeUpperL;         // Vulcanized skate shoe upper + recessed ankle sock cuff (Left)
    Mesh mShoeUpperR;         // Vulcanized skate shoe upper + recessed ankle sock cuff (Right)
    Mesh mShoeFoxingL;        // White vulcanized rubber foxing tape + toe bumper (Left)
    Mesh mShoeFoxingR;        // White vulcanized rubber foxing tape + toe bumper (Right)
    Mesh mShoeSoleL;          // Textured rubber waffle outsole (Left)
    Mesh mShoeSoleR;          // Textured rubber waffle outsole (Right)
    Mesh mShoeLacesL;         // Crisscross skate laces (Left)
    Mesh mShoeLacesR;         // Crisscross skate laces (Right)
    Mesh mShoulderJoint;      // Seamless hoodie shoulder/deltoid joint bridge
    Mesh mUpperArm;           // Hoodie upper sleeve (y: 0 -> UARM_LEN)
    Mesh mElbowJoint;         // Seamless hoodie elbow joint cap
    Mesh mForearm;            // Hoodie forearm sleeve + ribbed cuff (y: 0 -> FARM_LEN)
    Mesh mHandL;              // Sculpted palm + opposable thumb + curled fingers (Left)
    Mesh mHandR;              // Sculpted palm + opposable thumb + curled fingers (Right)
    Mesh mNeck;               // Sculpted neck cylinder
    Mesh mHead;               // Sculpted skull + jaw/chin + nose + brow + ears
    Mesh mFaceHair;           // Eyes + eyebrows + skater hair tufts
    Mesh mCapCrown;           // 6-panel snapback crown + top button
    Mesh mCapBrim;            // Curved visor brim + rear snap strap
    Mesh mBeanie;             // Slouchy ribbed skate beanie + folded cuff

    // ---- Session Marker Beacon meshes ----
    Mesh mMarkerBase;         // Weighted ground collar + dark vertical beacon pole
    Mesh mMarkerGlow;         // Glowing Skate 3 orange ground ring + cap + directional pennant

    bool mInitialized = false;
    int mBoardTriCount = 0;
    int mSkaterTriCount = 0;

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
