// People of Varnhaven: passers-by and other skaters around the player. Everyone is simulated on
// the real surface (no fixed rails), walks with a foot-planted gait, gets out of the way, stops to
// watch and claps for a good line. Five bodies from tools/blender/people.py in three levels of
// detail, tinted per person and skinned on the CPU; one draw call per body.
#pragma once
#include "glcore.h"
#include "math3d.h"
#include "texgen.h"
#include "world.h"
#include "model_asset.h"
#include <array>
#include <vector>

struct CrowdPlayer {
    Vec3 pos{0, 0, 0};
    Vec3 vel{0, 0, 0};
    bool doingTrick = false;    // airborne or grinding
    bool cheer = false;         // something worth clapping for happened this frame
    bool down = false;          // lying on the ground
    Vec3 camPos{0, 1.5f, 0}, camDir{1, 0, 0};   // what is out of sight is not built
};

class Crowd {
public:
    void init(const World& world, unsigned seed = 2024u);
    void destroy();
    void update(float dt, const World& world, const CrowdPlayer& player, bool enabled);
    void collect(const MaterialLibrary& mats, std::vector<DrawItem>& out) const;

    // Player against people. Returns true on contact; impact is the closing speed.
    bool collide(Vec3& pos, Vec3& vel, float radius, float& impact);

    int count() const { return (int)m_people.size(); }
    Vec3 position(int i) const { return m_people[(size_t)i].pos; }
    float facing(int i) const { return m_people[(size_t)i].yaw; }
    int act(int i) const { return (int)m_people[(size_t)i].act; }
    float speed(int i) const { return std::hypot(m_people[(size_t)i].vel.x, m_people[(size_t)i].vel.z); }
    bool isSkater(int i) const { return m_people[(size_t)i].skater; }

private:
    enum Act { WALK, STAND, PHONE, WATCH, DODGE, STAGGER, SIT, CHAT };

    struct Look {
        Vec3 skin, hair, top, bottom, shoe, extra;
        float height = 1.0f;
    };
    struct Person {
        Look look;
        bool skater = false;
        bool placed = false;
        Vec3 pos{0, 0, 0}, vel{0, 0, 0}, target{0, 0, 0};
        float yaw = 0.0f, headYaw = 0.0f;
        float pace = 1.3f;
        float phase = 0.0f;         // gait or push cycle
        float moving = 0.0f;        // 0 = standing .. 1 = full stride
        Act act = STAND;
        float actTime = 0.0f, cheer = 0.0f, lean = 0.0f, dodgeSide = 1.0f, ignore = 0.0f;
        float air = 0.0f, airVel = 0.0f, nextTrick = 3.0f, crouch = 0.0f, flip = 0.0f; // skaters
        float idleSeed = 0.0f;
        int kind = 0, style = 0, lod = 2;
        int mate = -1;              // walks and talks with this one
        bool sitter = false;        // looks for a bench
        int seat = -1;
        bool table = false;         // sits at one
        // How this one moves: length of step, spring, arms, hips, shoulders, stoop, feet turned out
        float step = 1.0f, spring = 1.0f, swing = 1.0f, hips = 1.0f, twist = 1.0f, stoop = 0.0f, splay = 0.1f;
        bool woman = false, drawn = false;
        Mat4 board, held;           // held: phone in the right hand or cup on the table
        int holds = 0;              // 0 nothing, 1 phone, 2 cup
    };

    bool walkable(const World& w, float x, float z, float refY, float& y, bool skater) const;
    bool clearLine(const World& w, const Vec3& a, const Vec3& b, bool skater) const;
    bool place(const World& w, Person& p, const CrowdPlayer& pl, float minDist, float maxDist);
    void chooseTarget(const World& w, Person& p);
    static float strideOf(const Person& p, float speed) { return (0.62f + 0.62f * std::max(speed, 0.3f)) * p.step; }
    void step(float dt, const World& w, Person& p, const CrowdPlayer& pl, size_t self);
    void pose(Person& p, Mat4 bones[]) const;
    void rebuild(const CrowdPlayer& view);

    std::vector<Person> m_people;
    unsigned m_rng = 1u;
    float m_time = 0.0f;
    bool m_enabled = true;

    static constexpr int KINDS = 5;
    struct Kind {
        ModelPart parts[3];
        Material mat;
        std::vector<Vertex> verts;
        std::vector<unsigned> idx;
        Mesh mesh;
    };
    std::array<Kind, KINDS> m_kinds;
    Mat4 m_invBind[22];
    Mesh m_deck, m_truck[3], m_wheel, m_phone, m_cup;
    Material m_deckMat[4], m_truckMat, m_wheelMat, m_thingMat;
};
