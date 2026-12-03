// Internal: analytic rideable height fields shared by World::build and the
// collision queries. Not part of the public World interface.
#pragma once
#include <cmath>
#include <vector>

// Rideable analytic surface patch.
struct HeightField {
    float x0, z0, x1, z1;
    int type;
    float p0, p1;
    float eval(float x, float z) const {
        (void)z;
        switch (type) {
        case 0: { // quarter pipe rising with +x: foot at p0, radius p1
            float dx = x - p0;
            if (dx < 0 || dx > p1) return -1e9f;
            float v = p1 * p1 - dx * dx;
            return p1 - std::sqrt(v < 0 ? 0 : v);
        }
        case 1: { // linear slope: h=p0 at x0, h=p1 at x1
            float t = (x - x0) / (x1 - x0);
            return p0 + t * (p1 - p0);
        }
        case 2: { // quarter pipe rising with -x: foot at p0, radius p1
            float dx = p0 - x;
            if (dx < 0 || dx > p1) return -1e9f;
            float v = p1 * p1 - dx * dx;
            return p1 - std::sqrt(v < 0 ? 0 : v);
        }
        }
        return -1e9f;
    }
};

inline std::vector<HeightField> g_fields;
