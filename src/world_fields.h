// Internal: analytic rideable height fields shared by World::build and the
// collision queries. Not part of the public World interface.
//
// Types along x: 0 quarter pipe rising with +x, 1 linear slope, 2 quarter pipe rising
// with -x. Types along z mirror them: 3 linear slope, 4 quarter pipe rising with +z,
// 5 quarter pipe rising with -z. Type 6 is a pyramid hip corner (see eval).
#pragma once
#include <cmath>
#include <vector>

// Rideable analytic surface patch.
struct HeightField {
    float x0, z0, x1, z1;
    int type;
    float p0, p1;

    // Quarter pipe profile: distance d from the foot, radius R; -1e9 outside the arc.
    static float qp(float d, float R) {
        if (d < 0 || d > R) return -1e9f;
        float v = R * R - d * d;
        return R - std::sqrt(v < 0 ? 0 : v);
    }
    float eval(float x, float z) const {
        switch (type) {
        case 0: return qp(x - p0, p1);              // quarter pipe rising with +x: foot p0, radius p1
        case 1: {                                   // linear slope: h=p0 at x0, h=p1 at x1
            float t = (x - x0) / (x1 - x0);
            return p0 + t * (p1 - p0);
        }
        case 2: return qp(p0 - x, p1);              // quarter pipe rising with -x: foot p0, radius p1
        case 3: {                                   // linear slope: h=p0 at z0, h=p1 at z1
            float t = (z - z0) / (z1 - z0);
            return p0 + t * (p1 - p0);
        }
        case 4: return qp(z - p0, p1);              // quarter pipe rising with +z: foot p0, radius p1
        case 5: return qp(p0 - z, p1);              // quarter pipe rising with -z: foot p0, radius p1
        case 6: {
            // pyramid hip corner: height p0 at the inner corner, 0 along both outer edges,
            // h = p0 * min(tx, tz). p1 = corner code: bit 0 set = top side at x1 (else x0),
            // bit 1 set = top side at z1 (else z0).
            int c = (int)p1;
            float tx = (x - x0) / (x1 - x0), tz = (z - z0) / (z1 - z0);
            if (!(c & 1)) tx = 1.f - tx;
            if (!(c & 2)) tz = 1.f - tz;
            return p0 * (tx < tz ? tx : tz);
        }
        }
        return -1e9f;
    }
};

inline std::vector<HeightField> g_fields;
