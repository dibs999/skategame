// People of Varnhaven: passers-by and other skaters around the player. Everyone is simulated on
// the real surface (no fixed rails), walks with a foot-planted gait, gets out of the way, stops to
// watch and claps for a good line. Bodies are generated per frame into one vertex buffer, so the
// whole crowd is a single draw call.
#pragma once
#include "glcore.h"
#include "math3d.h"
#include "texgen.h"
#include "world.h"
#include <vector>

struct CrowdPlayer {
    Vec3 pos{0, 0, 0};
    Vec3 vel{0, 0, 0};
    bool doingTrick = false;    // airborne or grinding
    bool cheer = false;         // something worth clapping for happened this frame
    bool down = false;          // lying on the ground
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
    bool isSkater(int i) const { return m_people[(size_t)i].skater; }

private:
    enum Act { WALK, STAND, PHONE, WATCH, DODGE, STAGGER };

    struct Look {
        Vec3 skin, hair, top, bottom, shoe, extra;
        float height = 1.0f, girth = 1.0f;
        bool longCoat = false, hat = false, bag = false, longHair = false;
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
    };

    bool walkable(const World& w, float x, float z, float refY, float& y, bool skater) const;
    bool clearLine(const World& w, const Vec3& a, const Vec3& b, bool skater) const;
    bool place(const World& w, Person& p, const CrowdPlayer& pl, float minDist, float maxDist);
    void chooseTarget(const World& w, Person& p);
    void step(float dt, const World& w, Person& p, const CrowdPlayer& pl, size_t self);
    void buildBody(const Person& p);

    // geometry helpers (append to m_verts, record topology on the first body)
    void beginPart() { m_partStart = (int)m_verts.size(); m_partRings = 0; }
    void ring(const Vec3& c, const Vec3& u, const Vec3& v, float ru, float rv, int n, const Vec3& color,
              float slope = 0.0f, float ao = 1.0f);
    void endPart(int n);
    void tube(const Vec3& a, const Vec3& b, float ra, float rb, int n, const Vec3& c, const Vec3& hint);
    void limb(const Vec3& a, const Vec3& mid, const Vec3& b, float ra, float rm, float rb, int n,
              const Vec3& cA, const Vec3& cB, const Vec3& hint);

    std::vector<Person> m_people;
    unsigned m_rng = 1u;
    float m_time = 0.0f;
    bool m_enabled = true;

    std::vector<Vertex> m_verts;
    std::vector<unsigned> m_index;
    size_t m_vertsPerBody = 0;
    bool m_recording = false;
    int m_partStart = 0, m_partRings = 0;
    Mesh m_mesh;
};
