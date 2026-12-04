// Chase camera placement against the world and the REPLAY EDITOR cameras (GL-free, unit
// tested in tests/test_world.cpp). main.cpp computes the wanted filmer position,
// resolveCamera() makes it collision safe.
#pragma once
#include "world.h"

// True if a camera at p would clip: inside or within 0.3 m of a solid box, or below a
// raised surface (ramp, deck) that is clearly above the rider's feet at riderY.
bool cameraBlocked(const World& w, const Vec3& p, float riderY);

// Collision-safe camera position.
//   pivot   : point the camera orbits (rider chest)
//   desired : wanted camera position (behind and above the rider)
//   prevCam : camera position of the previous frame
//   riderY  : height of the rider's feet
// Steps: march from the pivot toward desired and stop before geometry; keep at least
// CAM_MIN_DIST from the pivot; lift above the ground. If that point is blocked, try
// fallback spots (straight above the pivot, left / right of it at 0.8 and 1.2 m, then a
// ring around it) and take the first one that is free and visible from the pivot.
// Otherwise keep prevCam if it is free, else the pivot.
Vec3 resolveCamera(const World& w, const Vec3& pivot, const Vec3& desired,
                   const Vec3& prevCam, float riderY);

constexpr float CAM_MIN_DIST = 0.8f;

// ---- REPLAY EDITOR cameras ----
// FOLLOW: filmer behind the rider. TRIPOD: fixed beside the rider where it was set up
// (clip start, playhead on choosing it, re-set when it loses him), turns to follow. LENS: low and close with a wide angle and a strong fisheye. ORBIT: circles the
// rider slowly.
enum ReplayCamMode { RC_FOLLOW, RC_TRIPOD, RC_LENS, RC_ORBIT, RC_COUNT };
const char* replayCamName(int mode);

struct ReplayShot {
    Vec3 pos{0, 0, 0}, target{0, 0, 0};
    float fov = 80.f;       // vertical field of view (degrees)
    float distort = 0.04f;  // barrel distortion for the composite pass (uDistort)
};

// Tripod spot for a clip that starts at `start` with heading `startYaw`: TRIPOD_SIDE m to
// the rider's right at TRIPOD_H m above the start, made collision safe by resolveCamera.
// If a solid hides the rider from there, the left side and then 3 m to either side are
// tried before falling back to the resolved right-hand spot.
constexpr float TRIPOD_SIDE = 6.f, TRIPOD_H = 1.5f;
Vec3 replayTripod(const World& w, const Vec3& start, float startYaw);
// The tripod has lost the rider: more than TRIPOD_MAX m away (horizontally) or a solid
// between the tripod and the rider's chest. The REPLAY EDITOR then sets the tripod up
// again beside the rider at the playhead (a cut).
constexpr float TRIPOD_MAX = 20.f;
bool tripodLost(const World& w, const Vec3& tripod, const Vec3& rider);

// Camera of mode for the replayed rider (board centre, displayed heading yaw). clipT is
// the playhead (orbit angle), tripod the spot from replayTripod, prevCam the camera of the
// last frame. Every mode except the tripod is placed through resolveCamera; the target
// is always on the rider.
ReplayShot replayCamera(const World& w, int mode, const Vec3& rider, float yaw, float clipT,
                        const Vec3& tripod, const Vec3& prevCam);
