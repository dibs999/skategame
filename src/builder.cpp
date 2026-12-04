// Spot Builder (GL-free, unit tested): object table, footprints, preview outline,
// placement checks and World::applyDrops, which rebuilds the collision of all dropped
// objects behind the fixed layout. Height fields use the axis-aligned types of
// world_fields.h; the facing of an object picks the x or z variant.
#include "builder.h"
#include "world.h"
#include "world_fields.h"
#include <cmath>
#include <algorithm>

// Object table, indexed by DropType.
static const DropDef kDrops[] = {
    //  type        name            hu     hv     h
    {D_KICKER,  "KICKER",        1.0f,  1.0f,  0.7f},
    {D_QUARTER, "QUARTER PIPE",  1.4f,  1.5f,  QUARTER_R},
    {D_RAIL,    "FLAT RAIL",     2.5f,  0.15f, 0.5f},
    {D_LEDGE,   "LOW LEDGE",     2.0f,  0.4f,  0.4f},
    {D_BOXRAIL, "BOX RAIL",      2.0f,  0.35f, 0.5f},
    {D_BANK,    "BANK",          1.75f, 1.5f,  0.9f},
};
static_assert(sizeof(kDrops) / sizeof(kDrops[0]) == D_COUNT, "drop table out of sync with enum DropType");

static const float BOXRAIL_BOX = 0.4f;     // box rail: height of the box under the bar

const DropDef& dropDef(int type) {
    return (type >= 0 && type < D_COUNT) ? kDrops[type] : kDrops[0];
}

Vec3 dropFacing(int rot) {
    switch (rot & 3) {
    case 1: return {0, 0, 1};
    case 2: return {-1, 0, 0};
    case 3: return {0, 0, -1};
    default: return {1, 0, 0};
    }
}

Vec3 dropAcross(int rot) {
    Vec3 f = dropFacing(rot);
    return {-f.z, 0, f.x};
}

Vec3 dropToWorld(const DropObject& o, float u, float y, float v) {
    Vec3 f = dropFacing(o.rot), a = dropAcross(o.rot);
    return {o.pos.x + f.x * u + a.x * v, o.pos.y + y, o.pos.z + f.z * u + a.z * v};
}

// World rectangle of the local rectangle [u0, u1] x [v0, v1].
static void localRect(const DropObject& o, float u0, float u1, float v0, float v1,
                      float& x0, float& z0, float& x1, float& z1) {
    Vec3 p = dropToWorld(o, u0, 0, v0), q = dropToWorld(o, u1, 0, v1);
    x0 = std::min(p.x, q.x); x1 = std::max(p.x, q.x);
    z0 = std::min(p.z, q.z); z1 = std::max(p.z, q.z);
}

void dropBounds(const DropObject& o, float margin, float& x0, float& z0, float& x1, float& z1) {
    const DropDef& d = dropDef(o.type);
    localRect(o, -d.hu, d.hu, -d.hv, d.hv, x0, z0, x1, z1);
    x0 -= margin; z0 -= margin; x1 += margin; z1 += margin;
}

// Side profile (u, y) of each object, closed polygon, used for the preview outline.
static void profile(const DropObject& o, std::vector<float>& pu, std::vector<float>& py) {
    const DropDef& d = dropDef(o.type);
    auto add = [&](float u, float y) { pu.push_back(u); py.push_back(y); };
    switch (o.type) {
    case D_KICKER:
        add(-d.hu, 0); add(d.hu, d.h); add(d.hu, 0);
        break;
    case D_QUARTER:
        for (int i = 0; i <= 6; i++) {
            float t = i / 6.f * 1.5707963f;
            add(-d.hu + QUARTER_R * std::sin(t), QUARTER_R - QUARTER_R * std::cos(t));
        }
        add(d.hu, QUARTER_R); add(d.hu, 0);
        break;
    case D_BANK:
        add(-d.hu, 0); add(d.hu - BANK_DECK, d.h); add(d.hu, d.h); add(d.hu, 0);
        break;
    default:
        add(-d.hu, 0); add(-d.hu, d.h); add(d.hu, d.h); add(d.hu, 0);
        break;
    }
}

void dropOutline(const DropObject& o, std::vector<Vec3>& segs) {
    const DropDef& d = dropDef(o.type);
    std::vector<float> pu, py;
    profile(o, pu, py);
    const float lift = 0.02f;
    size_t n = pu.size();
    for (size_t i = 0; i < n; i++) {
        size_t j = (i + 1) % n;
        for (float v : {-d.hv, d.hv}) {
            segs.push_back(dropToWorld(o, pu[i], py[i] + lift, v));
            segs.push_back(dropToWorld(o, pu[j], py[j] + lift, v));
        }
        segs.push_back(dropToWorld(o, pu[i], py[i] + lift, -d.hv));
        segs.push_back(dropToWorld(o, pu[i], py[i] + lift, d.hv));
    }
}

static bool rectsOverlap(float ax0, float az0, float ax1, float az1,
                         float bx0, float bz0, float bx1, float bz1) {
    return ax0 < bx1 && bx0 < ax1 && az0 < bz1 && bz0 < az1;
}

const char* dropProblem(const World& w, const std::vector<DropObject>& placed,
                        const DropObject& o, const Vec3& skater) {
    if ((int)placed.size() >= MAX_DROPS) return "LIMIT REACHED";
    float x0, z0, x1, z1;
    dropBounds(o, 0.f, x0, z0, x1, z1);
    if (x0 < World::WX0 + 1 || x1 > World::WX1 - 1 || z0 < World::WZ0 + 1 || z1 > World::WZ1 - 1)
        return "OUT OF BOUNDS";
    const float M = 0.25f;                      // clearance around the footprint
    float mx0 = x0 - M, mz0 = z0 - M, mx1 = x1 + M, mz1 = z1 + M;
    if (skater.x > x0 - 0.6f && skater.x < x1 + 0.6f && skater.z > z0 - 0.6f && skater.z < z1 + 0.6f)
        return "TOO CLOSE";
    for (const DropObject& p : placed) {
        float px0, pz0, px1, pz1;
        dropBounds(p, M, px0, pz0, px1, pz1);
        if (rectsOverlap(mx0, mz0, mx1, mz1, px0, pz0, px1, pz1)) return "OVERLAPS OBJECT";
    }
    for (const SolidBox& b : w.solids)
        if (b.mx.y > 0.02f && rectsOverlap(mx0, mz0, mx1, mz1, b.mn.x, b.mn.z, b.mx.x, b.mx.z))
            return "BLOCKED";
    for (const GrindEdge& e : w.edges) {
        Vec3 ab = e.b - e.a;
        int n = std::max(1, (int)std::ceil(std::hypot(ab.x, ab.z) / 0.2f));
        for (int i = 0; i <= n; i++) {
            Vec3 p = e.a + ab * (i / (float)n);
            if (p.x > mx0 && p.x < mx1 && p.z > mz0 && p.z < mz1) return "BLOCKED";
        }
    }
    for (const HeightField& f : g_fields)
        if (rectsOverlap(mx0, mz0, mx1, mz1, f.x0, f.z0, f.x1, f.z1)) return "NOT FLAT";
    // pigeon groups sit within 1.2 m of their spot and always fly back to it
    for (const Vec3& c : w.pigeonSpots) {
        float cx = clampf(c.x, mx0, mx1), cz = clampf(c.z, mz0, mz1);
        if (std::hypot(cx - c.x, cz - c.z) < PIGEON_KEEP_R) return "PIGEON SPOT";
    }
    const float st = 0.25f;
    for (float x = mx0; x <= mx1 + 1e-3f; x += st)
        for (float z = mz0; z <= mz1 + 1e-3f; z += st)
            if (std::fabs(w.terrainHeight(x, z)) > 0.05f) return "NOT FLAT";
    return nullptr;
}

void World::applyDrops(const std::vector<DropObject>& drops) {
    if (g_fields.size() > baseFields) g_fields.resize(baseFields);
    if (solids.size() > baseSolids) solids.resize(baseSolids);
    if (edges.size() > baseEdges) edges.resize(baseEdges);
    for (const DropObject& o : drops) {
        const DropDef& d = dropDef(o.type);
        const bool alongX = (o.rot & 1) == 0;
        const float fs = alongX ? dropFacing(o.rot).x : dropFacing(o.rot).z;   // +1 / -1
        // linear slope from height h0 at u0 to h1 at u1 across the full width
        auto slope = [&](float u0, float u1, float h0, float h1) {
            float x0, z0, x1, z1;
            localRect(o, u0, u1, -d.hv, d.hv, x0, z0, x1, z1);
            float lo = fs > 0 ? h0 : h1, hi = fs > 0 ? h1 : h0;   // at x0 / z0, at x1 / z1
            g_fields.push_back({x0, z0, x1, z1, alongX ? 1 : 3, lo, hi});
        };
        // quarter pipe rising along the facing from its foot at u0
        auto quarter = [&](float u0, float R) {
            float x0, z0, x1, z1;
            localRect(o, u0, u0 + R, -d.hv, d.hv, x0, z0, x1, z1);
            float foot = alongX ? o.pos.x + fs * u0 : o.pos.z + fs * u0;
            int type = alongX ? (fs > 0 ? 0 : 2) : (fs > 0 ? 4 : 5);
            g_fields.push_back({x0, z0, x1, z1, type, foot, R});
        };
        auto box = [&](float u0, float u1, float v0, float v1, float top) {
            float x0, z0, x1, z1;
            localRect(o, u0, u1, v0, v1, x0, z0, x1, z1);
            solids.push_back({{x0, 0, z0}, {x1, top, z1}});
        };
        auto edge = [&](float u0, float v0, float u1, float v1, float y, bool rail) {
            edges.push_back({dropToWorld(o, u0, y, v0), dropToWorld(o, u1, y, v1), rail});
        };
        auto ledge = [&](float u0, float u1, float v0, float v1, float top) {
            box(u0, u1, v0, v1, top);
            edge(u0, v0, u1, v0, top, false);
            edge(u0, v1, u1, v1, top, false);
            edge(u0, v0, u0, v1, top, false);
            edge(u1, v0, u1, v1, top, false);
        };
        switch (o.type) {
        case D_KICKER: {
            slope(-d.hu, d.hu, 0.f, d.h);
            // closed back just under the ramp surface (as the mega ramp kicker)
            const float back = 0.3f;
            box(d.hu - back, d.hu, -d.hv, d.hv, d.h * (1 - back / (2 * d.hu)) - 0.1f);
            break;
        }
        case D_QUARTER: {
            const float lip = -d.hu + QUARTER_R;
            quarter(-d.hu, QUARTER_R);
            box(lip, d.hu, -d.hv, d.hv, QUARTER_R);                 // deck
            edge(lip, -d.hv, lip, d.hv, QUARTER_R, true);           // metal coping
            break;
        }
        case D_RAIL:
            edge(-d.hu, 0, d.hu, 0, d.h, true);
            break;
        case D_LEDGE:
            ledge(-d.hu, d.hu, -d.hv, d.hv, d.h);
            break;
        case D_BOXRAIL:
            box(-d.hu, d.hu, -d.hv, d.hv, BOXRAIL_BOX);
            edge(-d.hu + 0.1f, 0, d.hu - 0.1f, 0, d.h, true);
            break;
        case D_BANK:
            slope(-d.hu, d.hu - BANK_DECK, 0.f, d.h);
            ledge(d.hu - BANK_DECK, d.hu, -d.hv, d.hv, d.h);
            break;
        }
    }
}
