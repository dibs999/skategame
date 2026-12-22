// Boats under way in the bay: sailing yachts, a motor boat and a tug on wide loops off the beach.
#pragma once
#include <vector>
#include "glcore.h"
#include "texgen.h"

class Boats {
public:
    void init(float seaLevel);
    void destroy();
    void update(float dt);
    void collect(const MaterialLibrary& mats, std::vector<DrawItem>& out) const;
    // x, z, heading, speed of every boat; the water draws the wakes
    const std::vector<Vec4>& wakes() const { return m_wakes; }

private:
    struct Boat {
        int kind = 0;           // 0 yacht under sail, 1 motor boat, 2 tug
        float cx = 0, cz = 0, rx = 60, rz = 30, angle = 0, speed = 2.5f, turn = 1.0f;
        Vec3 pos;
        float yaw = 0.0f, heel = 0.0f, seed = 0.0f;
        Vec3 tint{1, 1, 1};
    };
    std::vector<Boat> m_boats;
    std::vector<Vec4> m_wakes;
    Mesh m_hull[3], m_sails;
    int m_mat[3] = {-1, -1, -1};
    float m_time = 0.0f, m_sea = -0.65f;
};
