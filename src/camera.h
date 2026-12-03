// Chase camera placement against the world (GL-free, unit tested in tests/test_world.cpp).
// main.cpp computes the wanted filmer position, resolveCamera() makes it collision safe.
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
