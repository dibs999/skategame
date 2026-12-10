// V3 Living Port Carverton Ecosystem:
// - Stylized California coastal moving traffic (hatchback/sedan, surf-van, pickup)
//   with glossy clearcoat paint, spinning wheels, dynamic lights, skitching rear bumper
//   anchor, and honk/ragdoll collision response.
// - 6 ambient AI skaters cruising & popping tricks across Downtown, Memorial Park, and Waterfront.
// - 14 soaring animated seagulls circling the Wooden Pier, Pacific Ocean, and Bay Bridge.
// - Observatory Hill Deathrace glowing checkpoint gate arches (active + next preview).
// - Skate 3 Object Dropper crisp cyan hologram wireframe preview (Kicker/QP/Flatbar/Ledge/Funbox).
// - Zero per-frame heap allocations.
#pragma once

#include <vector>
#include "math3d.h"
#include "glcore.h"
#include "skater_pose.h"
#include "texgen.h"
#include "world.h"
#include "skater_model.h"

struct SkitchCarInfo {
    bool found = false;
    int carIdx = -1;
    Vec3 rearBumperPos{0, 0, 0};
    Vec3 dir{1, 0, 0};
    float speed = 0.0f;
    float dist = 999.0f;
};

class LivingWorld {
public:
    void init(const World& world, const MaterialLibrary& mats);
    void destroy();
    void update(float dt, const World& world, const Vec3& playerPos,
                bool trafficEnabled, bool aiSkatersEnabled);

    SkitchCarInfo findSkitchCar(const Vec3& pos, const Vec3& fwd, float maxDist = 4.6f) const;
    bool getCarRearBumper(int carIdx, Vec3& outPos, Vec3& outDir, float& outSpeed) const;
    bool collideCar(Vec3& pos, Vec3& vel, float radius, float& outImpactSpeed, bool& outHonk) const;
    void nearestCarInfo(const Vec3& pos, float& outDist, float& outSpeed) const;

    void setDropperPreview(bool active, int kind, Vec3 pos, float yaw);
    void setActiveRaceGate(int activeGateIdx); // -1 if not in Deathrace
    void setDiscoveredSecrets(uint32_t mask);  // bit i = world.secretSpots()[i] discovered

    void collectDrawItems(const MaterialLibrary& mats,
                          const SkaterModel& skaterModel,
                          TimeOfDay tod,
                          float timeSec,
                          std::vector<DrawItem>& outItems) const;

    void fillMinimapBlips(const World& world, const Vec3& playerPos,
                          bool hasMarker, Vec3 markerPos,
                          int activeRaceGate,
                          MinimapBlip* out, int& count, int maxCount) const;

private:
    static constexpr int MAX_CARS = 10;
    static constexpr int CAR_STYLE_COUNT = 3; // 0=Hatchback/Sedan, 1=Surf-Van, 2=Pickup Truck
    static constexpr int MAX_AI_SKATERS = 6;
    static constexpr int MAX_SEAGULLS = 14;
    static constexpr int DROPPER_KIND_COUNT = 5; // 0=Kicker, 1=Quarterpipe, 2=Flatbar, 3=Ledge, 4=Funbox

    struct LaneData {
        std::vector<Vec3> pts;
        std::vector<float> cumLen;
        float totalLen = 0.0f;
        bool closed = true;
        float speed = 10.0f;
    };

    struct VehicleArchetype {
        Mesh bodyMesh;
        Mesh glassMesh;
        Mesh trimMesh;
        Mesh chromeMesh;
        Mesh extraMesh;
        Mesh headlightMesh;
        Mesh taillightMesh;
        Mesh wheelAxleMesh;
        float halfLen = 2.15f;
        float halfWidth = 0.92f;
        float height = 1.45f;
        float rearBumperOffset = 2.28f;
        float frontAxleX = 1.32f;
        float rearAxleX = -1.28f;
        float wheelRadius = 0.34f;

        void destroy() {
            bodyMesh.destroy();
            glassMesh.destroy();
            trimMesh.destroy();
            chromeMesh.destroy();
            extraMesh.destroy();
            headlightMesh.destroy();
            taillightMesh.destroy();
            wheelAxleMesh.destroy();
        }
    };

    struct TrafficCar {
        int laneIdx = 0;
        float dist = 0.0f;
        float baseSpeed = 10.5f;
        float speed = 10.5f;
        int style = 0;
        Vec3 paintColor{0.92f, 0.36f, 0.14f};
        Vec3 accentColor{0.95f, 0.85f, 0.25f};
        Vec3 pos{0.0f, 0.0f, 0.0f};
        Vec3 dir{1.0f, 0.0f, 0.0f};
        float yaw = 0.0f;
        float pitch = 0.0f;
        float wheelSpin = 0.0f;
        float brakeGlow = 0.0f;
        mutable float honkCooldown = 0.0f;
    };

    struct AiSkater {
        int pathIdx = 0;
        float dist = 0.0f;
        float baseSpeed = 6.2f;
        float speed = 6.2f;
        int outfitIdx = 0;
        int deckIdx = 0;
        Vec3 pos{0.0f, 0.0f, 0.0f};
        Vec3 dir{1.0f, 0.0f, 0.0f};
        float yaw = 0.0f;
        float airH = 0.0f;
        float airVel = 0.0f;
        float animPhase = 0.0f;
        float trickCooldown = 2.0f;
        float carvePhase = 0.0f;
        float carveWidth = 0.55f;
        float carveFreq = 1.1f;
    };

    struct Seagull {
        Vec3 center{0.0f, 15.0f, 0.0f};
        float radiusX = 20.0f;
        float radiusZ = 14.0f;
        float baseY = 15.0f;
        float bobAmp = 1.6f;
        float angle = 0.0f;
        float angularSpeed = 0.35f;
        float flapPhase = 0.0f;
        float flapFreq = 5.2f;
        float glideTimer = 0.0f;
        float scale = 1.0f;
        Vec3 pos{0.0f, 15.0f, 0.0f};
        float yaw = 0.0f;
        float bank = 0.0f;
        float wingAngle = 0.0f;
    };

    bool mInitialized = false;
    bool mTrafficEnabled = true;
    bool mAiSkatersEnabled = true;

    VehicleArchetype mCarStyles[CAR_STYLE_COUNT];
    std::vector<LaneData> mTrafficLanes;
    std::vector<LaneData> mAiPaths;
    std::vector<RaceGate> mRaceGates;
    std::vector<SecretSpot> mSecretSpots;

    TrafficCar mCars[MAX_CARS];
    int mCarCount = 0;

    AiSkater mAiSkaters[MAX_AI_SKATERS];
    int mAiSkaterCount = 0;

    Seagull mGulls[MAX_SEAGULLS];
    int mGullCount = 0;

    // Animated seagull meshes
    Mesh mGullBody;
    Mesh mGullWingL;
    Mesh mGullWingR;

    // Deathrace glowing checkpoint gate meshes
    Mesh mGatePillar;
    Mesh mGateBeacon;
    Mesh mGateBeam;
    Mesh mGateChevron;

    // Object dropper hologram preview meshes (solid translucent + crisp wireframe frame)
    Mesh mDropperSolid[DROPPER_KIND_COUNT];
    Mesh mDropperWire[DROPPER_KIND_COUNT];

    // V4 Discoverable Secret Spot collectible meshes (Golden Skate Deck + Pass 2e2 light beam aura)
    Mesh mSecretDeck;
    Mesh mSecretAura;

    // Live runtime state for dropper, Deathrace & Secret Spots
    bool mDropperActive = false;
    int mDropperKind = 0;
    Vec3 mDropperPos{0.0f, 0.0f, 0.0f};
    float mDropperYaw = 0.0f;
    int mActiveRaceGate = -1;
    uint32_t mDiscoveredSecretsMask = 0u;

    static void buildLaneData(const RoadLane& src, LaneData& dst);
    static void sampleLane(const LaneData& lane, float dist, Vec3& outPos, Vec3& outDir);

    void buildVehicleMeshes();
    void buildSeagullMeshes();
    void buildRaceGateMeshes();
    void buildDropperMeshes();
    void buildSecretCollectibleMeshes();

    void initDefaultTrafficLanes(const World& world);
    void initDefaultAiPaths(const World& world);
    void initSeagulls();

    void updateTraffic(float dt, const World& world, const Vec3& playerPos);
    void updateAiSkaters(float dt, const World& world);
    void updateSeagulls(float dt);
};
