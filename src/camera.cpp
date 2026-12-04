// Chase camera collision and the replay cameras (see camera.h). No GL calls, unit tested.
#include "camera.h"
#include <cmath>

bool cameraBlocked(const World& w, const Vec3& p, float riderY) {
    float g = w.supportHeight(p.x, p.z, p.y + 2.f);
    return w.insideSolid(p, 0.3f) || (p.y < g + 0.25f && g > riderY + 0.3f);
}

namespace {

// keep the camera 0.35 m above whatever surface is under it
Vec3 liftAboveGround(const World& w, Vec3 p) {
    float gy = w.supportHeight(p.x, p.z, p.y + 2.f);
    if (p.y < gy + 0.35f) p.y = gy + 0.35f;
    return p;
}

// No solid between the pivot and c (the pivot itself may touch a wall, so the
// samples use a small margin; the end point is checked with cameraBlocked).
bool visibleFromPivot(const World& w, const Vec3& pivot, const Vec3& c) {
    const int steps = 8;
    for (int i = 1; i <= steps; i++) {
        Vec3 p = pivot + (c - pivot) * (i / (float)steps);
        if (w.insideSolid(p, 0.05f)) return false;
    }
    return true;
}

bool usable(const World& w, const Vec3& pivot, const Vec3& c, float riderY) {
    return !cameraBlocked(w, c, riderY) && visibleFromPivot(w, pivot, c);
}

} // namespace

Vec3 resolveCamera(const World& w, const Vec3& pivot, const Vec3& desired,
                   const Vec3& prevCam, float riderY) {
    // horizontal "behind the rider" direction
    Vec3 back(desired.x - pivot.x, 0, desired.z - pivot.z);
    if (back.len() < 1e-3f) back = Vec3(prevCam.x - pivot.x, 0, prevCam.z - pivot.z);
    if (back.len() < 1e-3f) back = Vec3(-1, 0, 0);
    back = back.normalized();
    const Vec3 up(0, 1, 0), right(-back.z, 0, back.x);

    // 1) march from the pivot to the desired spot and stop before geometry, then back
    //    off toward the pivot until the 0.3 m clearance holds. The march itself uses a
    //    small margin, so a rider leaning on a wall does not collapse the camera.
    Vec3 cam = pivot;
    {
        const int steps = 10;
        int last = 0;
        for (int i = 1; i <= steps; i++) {
            Vec3 p = pivot + (desired - pivot) * (i / (float)steps);
            float g = w.supportHeight(p.x, p.z, p.y + 2.f);
            if (w.insideSolid(p, 0.05f) || (p.y < g + 0.25f && g > riderY + 0.3f)) break;
            last = i;
        }
        for (; last > 0; last--) {
            Vec3 p = pivot + (desired - pivot) * (last / (float)steps);
            if (!cameraBlocked(w, p, riderY)) { cam = p; break; }
        }
    }
    // 2) never end up inside the rider: keep CAM_MIN_DIST from the pivot
    Vec3 off = cam - pivot;
    float ol = off.len();
    if (ol < CAM_MIN_DIST) {
        Vec3 dir = ol > 1e-4f ? off * (1.f / ol) : (back + Vec3(0, 0.2f, 0)).normalized();
        cam = pivot + dir * CAM_MIN_DIST;
    }
    // 3) above the ground
    cam = liftAboveGround(w, cam);
    if (usable(w, pivot, cam, riderY)) return cam;

    // 4) fallbacks: straight up, left / right of the pivot, then a ring around it
    Vec3 cands[] = {
        pivot + up * 1.0f,
        pivot + right * 0.8f + up * 0.3f, pivot - right * 0.8f + up * 0.3f,
        pivot + right * 1.2f + up * 0.3f, pivot - right * 1.2f + up * 0.3f,
    };
    for (const Vec3& c0 : cands) {
        Vec3 c = liftAboveGround(w, c0);
        if (usable(w, pivot, c, riderY)) return c;
    }
    const float PI = 3.14159265f;
    float a0 = std::atan2(back.z, back.x);
    for (float r : {1.0f, 1.6f})
        for (int k = 0; k <= 6; k++)                    // 0, +-30, +-60 ... 180 degrees off "back"
            for (int sgn : {1, -1}) {
                if ((k == 0 || k == 6) && sgn < 0) continue;
                float a = a0 + sgn * k * (PI / 6.f);
                Vec3 c = liftAboveGround(w, pivot + Vec3(std::cos(a) * r, 0.35f, std::sin(a) * r));
                if (usable(w, pivot, c, riderY)) return c;
            }
    // 5) nothing free: stay where the camera was, if that is still free
    if (!cameraBlocked(w, prevCam, riderY)) return prevCam;
    return pivot;
}

const char* replayCamName(int mode) {
    switch (mode) {
    case RC_FOLLOW: return "FOLLOW CAM";
    case RC_TRIPOD: return "TRIPOD";
    case RC_LENS: return "FISHEYE LENS";
    default: return "ORBIT";
    }
}

// Line of sight from the tripod to the rider's chest in 0.2 m steps (fine enough for
// fences and thin walls); the last 0.3 m at the rider are skipped (wallride, ledges).
static bool tripodSees(const World& w, const Vec3& tripod, const Vec3& rider) {
    Vec3 chest = rider + Vec3(0, 0.7f, 0);
    Vec3 d = chest - tripod;
    float L = d.len();
    if (L < 1e-3f) return true;
    int n = (int)std::ceil(L / 0.2f);
    for (int i = 1; i < n; i++) {
        float s = i / (float)n;
        if (L * (1.f - s) < 0.3f) break;
        if (w.insideSolid(tripod + d * s, 0.02f)) return false;
    }
    return true;
}

Vec3 replayTripod(const World& w, const Vec3& start, float startYaw) {
    Vec3 right(-std::sin(startYaw), 0, std::cos(startYaw));
    Vec3 pivot = start + Vec3(0, 0.8f, 0);
    Vec3 first;
    const float sides[] = {TRIPOD_SIDE, -TRIPOD_SIDE, 3.f, -3.f};
    for (int i = 0; i < 4; i++) {
        Vec3 desired = start + right * sides[i] + Vec3(0, TRIPOD_H, 0);
        Vec3 c = resolveCamera(w, pivot, desired, desired, start.y);
        if (i == 0) first = c;
        if (tripodSees(w, c, start)) return c;
    }
    return first;
}

bool tripodLost(const World& w, const Vec3& tripod, const Vec3& rider) {
    if (std::hypot(rider.x - tripod.x, rider.z - tripod.z) > TRIPOD_MAX) return true;
    return !tripodSees(w, tripod, rider);
}

ReplayShot replayCamera(const World& w, int mode, const Vec3& rider, float yaw, float clipT,
                        const Vec3& tripod, const Vec3& prevCam) {
    Vec3 f(std::cos(yaw), 0, std::sin(yaw));
    Vec3 right(-f.z, 0, f.x);
    Vec3 pivot = rider + Vec3(0, 0.8f, 0);
    ReplayShot sh;
    Vec3 desired;
    switch (mode) {
    case RC_TRIPOD:
        sh.pos = tripod;
        sh.target = rider + Vec3(0, 0.7f, 0);
        sh.fov = 62.f;
        sh.distort = 0.03f;
        return sh;
    case RC_LENS:   // low beside the tail, looking up at the board
        desired = rider - f * 1.3f + right * 0.8f + Vec3(0, 0.30f, 0);
        sh.target = rider + f * 0.3f + Vec3(0, 0.55f, 0);
        sh.fov = 104.f;
        sh.distort = 0.16f;
        break;
    case RC_ORBIT: {
        float a = yaw + 3.14159265f + clipT * 0.45f;
        desired = rider + Vec3(std::cos(a) * 3.6f, 1.3f, std::sin(a) * 3.6f);
        sh.target = rider + Vec3(0, 0.7f, 0);
        sh.fov = 72.f;
        sh.distort = 0.03f;
        break;
    }
    default:        // follow: the filmer a few metres behind
        desired = rider - f * 3.0f + Vec3(0, 1.0f, 0);
        sh.target = rider + f * 0.8f + Vec3(0, 0.7f, 0);
        sh.fov = 82.f;
        sh.distort = 0.04f;
        break;
    }
    sh.pos = resolveCamera(w, pivot, desired, prevCam, rider.y);
    // pulled in by a wall: the look-ahead shrinks with the distance, so a close camera
    // still frames the rider instead of the space beside him
    Vec3 core = rider + Vec3(0, 0.6f, 0);
    float want = (desired - pivot).len();
    float k = want > 1e-3f ? clampf((sh.pos - pivot).len() / want, 0.f, 1.f) : 1.f;
    sh.target = core + (sh.target - core) * k;
    return sh;
}
