// Mesh builders: all park/skater/board geometry is generated procedurally.
#pragma once
#include "glcore.h"
#include "math3d.h"
#include <vector>
#include <cmath>
#include <algorithm>
#include <functional>

struct MeshBuilder {
    std::vector<Vertex> v;
    std::vector<unsigned> idx;
    Vec3 color = {1, 1, 1};
    float uvScale = 1.f;
    float aoMul = 1.f;

    void setColor(const Vec3& c, float ao = 1.f) { color = c; aoMul = ao; }

    unsigned vert(const Vec3& p, const Vec3& n, float u, float vv) {
        Vertex x{p.x, p.y, p.z, n.x, n.y, n.z, u, vv, color.x, color.y, color.z, aoMul};
        v.push_back(x);
        return (unsigned)v.size() - 1;
    }
    // Baked vertex AO: the alpha channel of the vertex colour multiplies ambient light.
    void darken(unsigned vi, float f) { v[vi].a *= f; }
    // Contact darkening for everything built so far: vertices within 'reach' above baseY
    // on steep faces get up to 'strength' darker. Call after building a mesh in world space.
    void bakeContactAO(float baseY, float reach, float strength) {
        for (auto& x : v) {
            if (std::abs(x.ny) > 0.6f) continue;
            float t = clampf((x.py - baseY) / reach, 0.f, 1.f);
            x.a *= 1.f - strength * (1.f - t) * (1.f - t);
        }
    }

    void tri(unsigned a, unsigned b, unsigned c) { idx.push_back(a); idx.push_back(b); idx.push_back(c); }

    void quad(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, const Vec3& n,
              float us = 1.f, float vs = 1.f) {
        unsigned i0 = vert(a, n, 0, 0), i1 = vert(b, n, us, 0),
                 i2 = vert(c, n, us, vs), i3 = vert(d, n, 0, vs);
        tri(i0, i1, i2); tri(i0, i2, i3);
    }

    // Axis-aligned box centered at c with half extents h.
    void box(const Vec3& c, const Vec3& h) {
        static const Vec3 N[6] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
        for (int f = 0; f < 6; f++) {
            Vec3 n = N[f];
            Vec3 t = (std::abs(n.y) < 0.9f) ? n.cross({0,1,0}) : Vec3(1,0,0);
            t = t.normalized();
            Vec3 b = n.cross(t);
            Vec3 cc = c + n * Vec3(std::abs(n.x)*h.x + std::abs(n.y)*h.y + std::abs(n.z)*h.z,
                                   std::abs(n.y)*h.y + std::abs(n.x)*h.x, std::abs(n.z)*h.z);
            // simpler: face center = c + n*h componentwise
            cc = c + Vec3(n.x*h.x, n.y*h.y, n.z*h.z);
            Vec3 p0 = cc - t*h - b*h, p1 = cc + t*h - b*h,
                 p2 = cc + t*h + b*h, p3 = cc - t*h + b*h;
            size_t first = v.size();
            quad(p0, p1, p2, p3, n, h.len(), h.len());
            // contact AO: side faces get darker toward their lower edge (stairs, ledges, blocks)
            if (std::abs(n.y) < 0.5f)
                for (size_t k = first; k < v.size(); k++)
                    if (v[k].py < c.y) v[k].a *= 0.72f;
        }
    }

    // Tapered limb: radius r0 at a, r1 at b (no caps; hide the ends with spheres).
    void taper(const Vec3& a, const Vec3& b, float r0, float r1, int seg = 10) {
        Vec3 ax = (b - a).normalized();
        Vec3 t = (std::abs(ax.y) < 0.9f) ? ax.cross({0,1,0}).normalized()
                                       : ax.cross({1,0,0}).normalized();
        Vec3 bb = ax.cross(t).normalized();
        unsigned base0 = (unsigned)v.size();
        float slope = (r0 - r1) / std::max((b - a).len(), 1e-4f);
        for (int i = 0; i <= seg; i++) {
            float a_ = i / (float)seg * 6.2831853f;
            Vec3 n = t * std::cos(a_) + bb * std::sin(a_);
            Vec3 nn = (n + ax * slope).normalized();
            vert(a + n * r0, nn, i / (float)seg * 2, 0);
            vert(b + n * r1, nn, i / (float)seg * 2, 1);
        }
        for (int i = 0; i < seg; i++) {
            unsigned i0 = base0 + i * 2, i1 = i0 + 1, i2 = i0 + 3, i3 = i0 + 2;
            tri(i0, i1, i2); tri(i0, i2, i3);
        }
    }

    void cylinder(const Vec3& a, const Vec3& b, float r, int seg = 12, bool caps = true) {
        Vec3 ax = (b - a).normalized();
        Vec3 t = (std::abs(ax.y) < 0.9f) ? ax.cross({0,1,0}).normalized()
                                       : ax.cross({1,0,0}).normalized();
        Vec3 bb = ax.cross(t).normalized();
        unsigned base0 = (unsigned)v.size();
        for (int i = 0; i <= seg; i++) {
            float a_ = i / (float)seg * 6.2831853f;
            Vec3 n = t * std::cos(a_) + bb * std::sin(a_);
            vert(a + n * r, n, i / (float)seg * 4, 0);
            vert(b + n * r, n, i / (float)seg * 4, 1);
        }
        for (int i = 0; i < seg; i++) {
            unsigned i0 = base0 + i * 2, i1 = i0 + 1, i2 = i0 + 3, i3 = i0 + 2;
            tri(i0, i1, i2); tri(i0, i2, i3);
        }
        if (caps) {
            unsigned ca = vert(a, -ax, 0.5f, 0.5f), cb = vert(b, ax, 0.5f, 0.5f);
            unsigned sa = (unsigned)v.size(), sb = sa + seg + 1;
            for (int i = 0; i <= seg; i++) {
                float a_ = i / (float)seg * 6.2831853f;
                Vec3 n = t * std::cos(a_) + bb * std::sin(a_);
                vert(a + n * r, -ax, std::cos(a_)*0.5f+0.5f, std::sin(a_)*0.5f+0.5f);
                vert(b + n * r, ax, std::cos(a_)*0.5f+0.5f, std::sin(a_)*0.5f+0.5f);
            }
            for (int i = 0; i < seg; i++) {
                tri(ca, sa + i + 1, sa + i);
                tri(cb, sb + i, sb + i + 1);
            }
        }
    }

    void sphere(const Vec3& c, float r, int seg = 12, int rings = 8) {
        unsigned b0 = (unsigned)v.size();
        for (int j = 0; j <= rings; j++) {
            float ph = j / (float)rings * 3.14159265f;
            for (int i = 0; i <= seg; i++) {
                float th = i / (float)seg * 6.2831853f;
                Vec3 n(std::sin(ph)*std::cos(th), std::cos(ph), std::sin(ph)*std::sin(th));
                vert(c + n * r, n, i/(float)seg, j/(float)rings);
            }
        }
        for (int j = 0; j < rings; j++)
            for (int i = 0; i < seg; i++) {
                unsigned a0 = b0 + j*(seg+1)+i, a1 = a0+1, a2 = a0+seg+2, a3 = a0+seg+1;
                tri(a0, a3, a2); tri(a0, a2, a1);
            }
    }

    void capsule(const Vec3& a, const Vec3& b, float r, int seg = 10) {
        cylinder(a, b, r, seg, false);
        sphere(a, r, seg, 6);
        sphere(b, r, seg, 6);
    }

    // Quarter-pipe transition: arc of radius R starting at (ox, oy) rising along +dir,
    // spanning width w along the other axis. 'segs' subdivisions.
    void quarterPipe(const Vec3& org, const Vec3& dir, float width, float R,
                     int segs = 14, bool vertWall = true) {
        Vec3 side = dir.cross({0,1,0}).normalized() * -1.f; // perpendicular, horizontal
        Vec3 prev[2];
        float arcEnd = vertWall ? 1.5707f : 1.35f;
        for (int i = 0; i <= segs; i++) {
            float t = i / (float)segs * arcEnd;
            Vec3 p = org + dir * (R * std::sin(t)) + Vec3(0, R - R * std::cos(t), 0);
            Vec3 n = (dir * (-std::sin(t)) + Vec3(0, std::cos(t), 0)).normalized();
            Vec3 cur[2] = {p - side * (width * 0.5f), p + side * (width * 0.5f)};
            if (i == 0) { prev[0] = cur[0]; prev[1] = cur[1]; continue; }
            unsigned i0 = vert(prev[0], n, 0, i/(float)segs*4);
            unsigned i1 = vert(prev[1], n, 1, i/(float)segs*4);
            unsigned i2 = vert(cur[1], n, 1, (i+1)/(float)segs*4);
            unsigned i3 = vert(cur[0], n, 0, (i+1)/(float)segs*4);
            tri(i0, i1, i2); tri(i0, i2, i3);
            // contact AO in the transition foot (rows near the flat)
            float f0 = 0.68f + 0.32f * clampf((i - 1) / (segs * 0.35f), 0.f, 1.f);
            float f1 = 0.68f + 0.32f * clampf(i / (segs * 0.35f), 0.f, 1.f);
            darken(i0, f0); darken(i1, f0); darken(i2, f1); darken(i3, f1);
            // back wall
            if (i == segs) {
                float h = p.y - org.y;
                Vec3 bp0 = cur[0] + dir*0.3f, bp1 = cur[1] + dir*0.3f;
                quad(cur[0], cur[1], bp1, bp0, -n, width, h);
                Vec3 top0 = cur[0], top1 = cur[1];
                quad(top0, top1, top1 + Vec3(0,0.4f,0) + dir*0.3f,
                     top0 + Vec3(0,0.4f,0) + dir*0.3f, {0,1,0}, width, 0.4f);
            }
            prev[0] = cur[0]; prev[1] = cur[1];
        }
        (void)side;
    }

    // Flat banked ramp: wedge from edge line, rising 'rise' over 'run' along dir.
    void bank(const Vec3& org, const Vec3& dir, float width, float run, float rise) {
        Vec3 side = Vec3(0,1,0).cross(dir).normalized();
        Vec3 a = org - side*width*0.5f, b = org + side*width*0.5f;
        Vec3 c = b + dir*run + Vec3(0,rise,0), d = a + dir*run + Vec3(0,rise,0);
        // slope normal (tilted against dir), works for banks along x and z
        Vec3 n = (dir * run + Vec3(0, rise, 0)).cross(side).normalized();
        if (n.y < 0) n = -n;
        quad(a, b, c, d, n, width, run);
        // side triangles + back
        Vec3 e = d + Vec3(0,-rise,0), f = c + Vec3(0,-rise,0);
        tri(vert(a,-side,0,0), vert(d,-side,1,1), vert(e,-side,1,0));
        tri(vert(b, side,0,0), vert(f, side,1,0), vert(c, side,1,1));
        quad(e, f, c, d, -dir, width, 1.f);
    }

    // Skate bowl: radial transition. Center c, radius R, depth D.
    void bowl(const Vec3& c, float R, float D, int segA = 48, int segR = 10) {
        // rings from flat rim into bottom
        for (int j = 0; j <= segR; j++) {
            float t = j / (float)segR;
            float r = R * (1.f - t * 0.55f);               // bottom radius ~0.45R
            float y = -D * (t * t * (3 - 2 * t));           // smoothstep depth
            for (int i = 0; i <= segA; i++) {
                float a = i / (float)segA * 6.2831853f;
                Vec3 p = c + Vec3(std::cos(a)*r, y, std::sin(a)*r);
                // normal: tilt outward
                float dydr = D * 6.f * t * (1-t) / (R*0.55f);
                Vec3 n(std::cos(a)*dydr, 1.f, std::sin(a)*dydr);
                n = n.normalized();
                unsigned vi = vert(p, n, i/(float)segA*8.f, t*4.f);
                darken(vi, 1.f - 0.30f * smoothstepf(0.55f, 1.f, t)); // darker toward the floor
            }
        }
        for (int j = 0; j < segR; j++)
            for (int i = 0; i < segA; i++) {
                unsigned a0 = j*(segA+1)+i, a1 = a0+1, a2 = a0+segA+2, a3 = a0+segA+1;
                tri(a0, a2, a1); tri(a0, a3, a2);
            }
        // flat bottom
        unsigned cb = vert(c + Vec3(0,-D,0), {0,1,0}, 0.5f, 0.5f);
        unsigned rb = (unsigned)v.size();
        float br = R * 0.45f;
        for (int i = 0; i <= segA; i++) {
            float a = i / (float)segA * 6.2831853f;
            vert(c + Vec3(std::cos(a)*br, -D, std::sin(a)*br), {0,1,0},
                 std::cos(a)*0.5f+0.5f, std::sin(a)*0.5f+0.5f);
        }
        for (int i = 0; i < segA; i++) tri(cb, rb+i, rb+i+1);
    }

    // Skateboard deck: rounded rectangle with kicked nose/tail.
    void deck(float len, float wid, float th, float kick) {
        int seg = 20;
        // top + bottom surfaces via section profile along length
        // cross-sections at stations, plus kick bend at both ends
        auto section = [&](float t, float& x, float& ybend, float& w) {
            x = (t - 0.5f) * len;
            w = wid * (0.82f + 0.18f * std::sin(t * 3.14159f)); // taper at ends
            float bend = 0.f;
            float edge = std::fabs(t - 0.5f) * 2.f;
            if (edge > 0.72f) bend = std::pow((edge - 0.72f) / 0.28f, 1.8f) * kick;
            ybend = bend;
        };
        std::vector<unsigned> rings;
        int sides = 12;
        for (int s = 0; s <= seg; s++) {
            float t = s / (float)seg, x, yb, w;
            section(t, x, yb, w);
            for (int i = 0; i < sides; i++) {
                float a = i / (float)sides * 6.2831853f;
                // rounded rect cross-section: width w, thickness th
                float yy = std::sin(a), zz = std::cos(a);
                Vec3 p(x, yb + yy * th * 0.5f, zz * w * 0.5f * (0.75f + 0.25f*std::abs(zz)));
                Vec3 n = Vec3(0, yy * 4.f, zz * 2.f).normalized();
                rings.push_back(vert(p, n, t * 2.f, i/(float)sides));
            }
        }
        for (int s = 0; s < seg; s++)
            for (int i = 0; i < sides; i++) {
                unsigned a0 = rings[s*sides+i], a1 = rings[s*sides+(i+1)%sides];
                unsigned a2 = rings[(s+1)*sides+(i+1)%sides], a3 = rings[(s+1)*sides+i];
                tri(a0, a1, a2); tri(a0, a2, a3);
            }
        // end caps
        unsigned c0 = vert({-len*0.5f, kick, 0}, {-1,0.4f,0}, 0.5f, 0.5f);
        unsigned c1 = vert({len*0.5f, kick, 0}, {1,0.4f,0}, 0.5f, 0.5f);
        for (int i = 0; i < sides; i++) {
            tri(c0, rings[(i+1)%sides], rings[i]);
            unsigned base_ = seg*sides;
            tri(c1, rings[base_+i], rings[base_+(i+1)%sides]);
        }
    }

    // Extrude a 2D polygon (xz) vertically: top face + sides. Used for ledges/blocks.
    void prism(const std::vector<Vec2>& poly, float y0, float y1) {
        // fan top
        unsigned ctop = vert({0,y1,0}, {0,1,0}, 0.5f,0.5f);
        // compute centroid for uv
        (void)ctop;
        unsigned b0 = (unsigned)v.size();
        for (auto& p : poly) vert({p.x,y1,p.y}, {0,1,0}, p.x*0.2f, p.y*0.2f);
        for (size_t i = 1; i + 1 < poly.size(); i++) tri(b0, b0+i+1, b0+i);
        unsigned b1 = (unsigned)v.size();
        for (auto& p : poly) vert({p.x,y0,p.y}, {0,-1,0}, p.x*0.2f, p.y*0.2f);
        for (size_t i = 1; i + 1 < poly.size(); i++) tri(b1, b1+i, b1+i+1);
        for (size_t i = 0; i < poly.size(); i++) {
            Vec2 a = poly[i], b = poly[(i+1)%poly.size()];
            Vec3 n({-(b.y-a.y), 0, (b.x-a.x)});
            n = n.normalized();
            Vec3 p0(a.x,y0,a.y), p1(b.x,y0,b.y), p2(b.x,y1,b.y), p3(a.x,y1,a.y);
            quad(p0, p1, p2, p3, n, (b-a).x*0+ (b.x-a.x)*(b.x-a.x)+(b.y-a.y)*(b.y-a.y), y1-y0);
        }
    }

    // Vertical wall strip from a to b (horizontal), uv in metres * k, u shifted by uo.
    void wall(const Vec3& a, const Vec3& b, float y0, float y1, const Vec3& n,
              float k = 0.25f, float uo = 0.f) {
        float len = Vec3(b.x - a.x, 0, b.z - a.z).len();
        unsigned i0 = vert({a.x, y0, a.z}, n, uo, 0);
        unsigned i1 = vert({b.x, y0, b.z}, n, uo + len * k, 0);
        unsigned i2 = vert({b.x, y1, b.z}, n, uo + len * k, (y1 - y0) * k);
        unsigned i3 = vert({a.x, y1, a.z}, n, uo, (y1 - y0) * k);
        tri(i0, i1, i2); tri(i0, i2, i3);
    }

    Mesh build() const {
        Mesh m;
        m.upload(const_cast<std::vector<Vertex>&>(v),
                 const_cast<std::vector<unsigned>&>(idx));
        return m;
    }
};

// ---------------------------------------------------------------------------
// Scenery prop helpers. Each one writes into builders chosen by the caller, so
// World::build can batch all props of one material into a single mesh.
// ---------------------------------------------------------------------------

// Facade axes for a building face: 0 +x, 1 -x, 2 +z, 3 -z.
struct Facade {
    Vec3 n, t;          // outward normal and horizontal tangent
    float halfW, depth; // half width along t, half depth along n
};
inline Facade facadeOf(const Vec3& half, int face) {
    switch (face) {
    case 0: return {{1, 0, 0}, {0, 0, 1}, half.z, half.x};
    case 1: return {{-1, 0, 0}, {0, 0, -1}, half.z, half.x};
    case 2: return {{0, 0, 1}, {-1, 0, 0}, half.x, half.z};
    default: return {{0, 0, -1}, {1, 0, 0}, half.x, half.z};
    }
}

// Building shell: four walls, flat roof, parapet and roof units. c = ground centre.
inline void addBuildingBody(MeshBuilder& m, const Vec3& c, const Vec3& half, unsigned seed) {
    float x0 = c.x - half.x, x1 = c.x + half.x, z0 = c.z - half.z, z1 = c.z + half.z;
    float h = half.y * 2.f;
    size_t first = m.v.size();
    m.wall({x0, 0, z1}, {x1, 0, z1}, 0, h, {0, 0, 1});
    m.wall({x1, 0, z0}, {x0, 0, z0}, 0, h, {0, 0, -1});
    m.wall({x1, 0, z1}, {x1, 0, z0}, 0, h, {1, 0, 0});
    m.wall({x0, 0, z0}, {x0, 0, z1}, 0, h, {-1, 0, 0});
    m.quad({x0, h, z0}, {x1, h, z0}, {x1, h, z1}, {x0, h, z1}, {0, 1, 0}, half.x * 0.5f, half.z * 0.5f);
    for (size_t i = first; i < m.v.size(); i++)            // street level soot / contact AO
        if (m.v[i].py < 2.5f && std::abs(m.v[i].ny) < 0.5f) m.v[i].a *= 0.8f;
    // parapet and rooftop units
    m.box({c.x, h + 0.4f, z1 - 0.2f}, {half.x, 0.4f, 0.2f});
    m.box({c.x, h + 0.4f, z0 + 0.2f}, {half.x, 0.4f, 0.2f});
    m.box({x1 - 0.2f, h + 0.4f, c.z}, {0.2f, 0.4f, half.z});
    m.box({x0 + 0.2f, h + 0.4f, c.z}, {0.2f, 0.4f, half.z});
    int units = 1 + (int)(randf(seed) * 3.f);
    for (int i = 0; i < units; i++) {
        float ux = c.x + (randf(seed) - 0.5f) * (half.x * 1.2f);
        float uz = c.z + (randf(seed) - 0.5f) * (half.z * 1.2f);
        m.box({ux, h + 0.8f, uz}, {0.9f, 0.8f, 0.7f});
    }
}

// Window grid and shop front on one facade. 'lit' windows glow warm.
inline void addWindows(MeshBuilder& dark, MeshBuilder& lit, const Vec3& c, const Vec3& half,
                       int face, unsigned seed) {
    Facade f = facadeOf(half, face);
    Vec3 fc = c + f.n * (f.depth + 0.03f);
    float W = f.halfW * 2.f, H = half.y * 2.f;
    auto pane = [&](MeshBuilder& m, float u0, float u1, float y0, float y1) {
        Vec3 a = fc + f.t * u0, b = fc + f.t * u1;
        m.quad({a.x, y0, a.z}, {b.x, y0, b.z}, {b.x, y1, b.z}, {a.x, y1, a.z}, f.n);
    };
    dark.setColor({0.10f, 0.15f, 0.22f});
    pane(dark, -f.halfW + 0.8f, f.halfW - 0.8f, 0.4f, 2.9f);                  // shop front
    int rows = std::max(0, (int)((H - 4.6f) / 3.4f));
    int cols = std::max(1, (int)((W - 1.f) / 3.2f));
    float step = W / cols;
    for (int r = 0; r < rows; r++)
        for (int k = 0; k < cols; k++) {
            float u = -f.halfW + step * (k + 0.5f);
            float y0 = 4.4f + r * 3.4f;
            bool on = randf(seed) < 0.22f;
            float v = 0.75f + 0.25f * randf(seed);
            MeshBuilder& m = on ? lit : dark;
            if (on) m.setColor({1.0f * v, 0.78f * v, 0.45f * v});
            else    m.setColor({0.10f * v, 0.16f * v, 0.24f * v});
            pane(m, u - 0.75f, u + 0.75f, y0, y0 + 1.9f);
        }
}

// Awning over the shop front plus a sign band above it.
inline void addAwning(MeshBuilder& cloth, MeshBuilder& sign, const Vec3& c, const Vec3& half,
                      int face, const Vec3& col, const Vec3& signCol) {
    Facade f = facadeOf(half, face);
    float u0 = -f.halfW + 0.5f, u1 = f.halfW - 0.5f;
    Vec3 base = c + f.n * f.depth, out = base + f.n * 1.3f;
    Vec3 a = base + f.t * u0, b = base + f.t * u1, a2 = out + f.t * u0, b2 = out + f.t * u1;
    cloth.setColor(col);
    cloth.quad({a.x, 3.6f, a.z}, {b.x, 3.6f, b.z}, {b2.x, 3.05f, b2.z}, {a2.x, 3.05f, a2.z},
               (f.n + Vec3(0, 1.4f, 0)).normalized(), 4, 1);
    cloth.quad({a2.x, 3.05f, a2.z}, {b2.x, 3.05f, b2.z}, {b2.x, 2.8f, b2.z}, {a2.x, 2.8f, a2.z}, f.n, 4, 0.2f);
    sign.setColor(signCol);
    Vec3 sc = base + f.n * 0.12f;
    Vec3 he = (face < 2) ? Vec3(0.12f, 0.45f, f.halfW * 0.5f) : Vec3(f.halfW * 0.5f, 0.45f, 0.12f);
    sign.box({sc.x, 4.05f, sc.z}, he);
}

inline void addTree(MeshBuilder& trunk, MeshBuilder& leaf, float x, float z, unsigned seed) {
    trunk.setColor({1, 1, 1});
    trunk.cylinder({x, 0, z}, {x, 2.6f, z}, 0.14f, 8);
    leaf.setColor({1, 1, 1});
    float s = 0.9f + 0.3f * randf(seed);
    leaf.sphere({x, 3.6f * s, z}, 1.5f * s, 12, 8);
    leaf.sphere({x + 0.8f * (randf(seed) - 0.3f), 3.0f * s, z + 0.6f * randf(seed)}, 1.0f * s, 10, 7);
    leaf.sphere({x - 0.7f * randf(seed), 4.2f * s, z - 0.5f * randf(seed)}, 0.9f * s, 10, 7);
}

inline void addLamp(MeshBuilder& metal, MeshBuilder& glow, float x, float z) {
    metal.setColor({1, 1, 1});
    metal.cylinder({x, 0, z}, {x, 4.4f, z}, 0.07f, 8);
    metal.cylinder({x, 0, z}, {x, 0.35f, z}, 0.13f, 8);
    metal.cylinder({x, 4.4f, z}, {x + 0.8f, 4.5f, z}, 0.04f, 6);
    glow.setColor({1.0f, 0.88f, 0.62f});
    glow.box({x + 0.85f, 4.45f, z}, {0.22f, 0.05f, 0.1f});
}

inline void addBench(MeshBuilder& wood, MeshBuilder& metal, float x, float z, bool alongX) {
    Vec3 h = alongX ? Vec3(1.1f, 0, 0.4f) : Vec3(0.4f, 0, 1.1f);
    wood.setColor({1, 1, 1});
    wood.box({x, 0.4f, z}, {h.x, 0.025f, h.z});
    Vec3 bo = alongX ? Vec3(0, 0, -0.36f) : Vec3(-0.36f, 0, 0);
    Vec3 bh = alongX ? Vec3(h.x, 0.2f, 0.025f) : Vec3(0.025f, 0.2f, h.z);
    wood.box({x + bo.x, 0.65f, z + bo.z}, bh);
    metal.setColor({1, 1, 1});
    for (float s : {-0.85f, 0.85f}) {
        Vec3 lo = alongX ? Vec3(s, 0, 0) : Vec3(0, 0, s);
        Vec3 lh = alongX ? Vec3(0.04f, 0.2f, h.z * 0.95f) : Vec3(h.x * 0.95f, 0.2f, 0.04f);
        metal.box({x + lo.x, 0.2f, z + lo.z}, lh);
    }
}

inline void addTrash(MeshBuilder& metal, float x, float z) {
    metal.setColor({0.55f, 0.6f, 0.58f});
    metal.cylinder({x, 0, z}, {x, 0.85f, z}, 0.28f, 14);
    metal.setColor({0.3f, 0.32f, 0.32f});
    metal.cylinder({x, 0.85f, z}, {x, 0.92f, z}, 0.31f, 14);
}

inline void addBollard(MeshBuilder& paint, float x, float z) {
    paint.setColor({0.95f, 0.8f, 0.15f});
    paint.cylinder({x, 0, z}, {x, 0.9f, z}, 0.1f, 10);
    paint.setColor({0.1f, 0.1f, 0.1f});
    paint.cylinder({x, 0.7f, z}, {x, 0.78f, z}, 0.105f, 10, false);
}

inline void addHydrant(MeshBuilder& paint, float x, float z) {
    paint.setColor({0.78f, 0.12f, 0.1f});
    paint.cylinder({x, 0, z}, {x, 0.55f, z}, 0.15f, 10);
    paint.sphere({x, 0.58f, z}, 0.15f, 10, 6);
    paint.cylinder({x - 0.22f, 0.38f, z}, {x + 0.22f, 0.38f, z}, 0.06f, 8);
}

inline void addDumpster(MeshBuilder& paint, float x, float z, bool alongX) {
    Vec3 h = alongX ? Vec3(1.3f, 0.7f, 0.7f) : Vec3(0.7f, 0.7f, 1.3f);
    paint.setColor({0.12f, 0.35f, 0.2f});
    paint.box({x, 0.75f, z}, {h.x, 0.7f, h.z});
    paint.setColor({0.08f, 0.1f, 0.1f});
    paint.box({x, 1.48f, z}, {h.x + 0.05f, 0.04f, h.z + 0.05f});
}

inline void addCar(MeshBuilder& body, MeshBuilder& glass, MeshBuilder& tyre, float x, float z, int style) {
    static const Vec3 cols[4] = {{0.7f, 0.12f, 0.1f}, {0.15f, 0.3f, 0.6f}, {0.85f, 0.85f, 0.82f}, {0.12f, 0.12f, 0.14f}};
    body.setColor(cols[style & 3]);
    body.box({x, 0.62f, z}, {2.2f, 0.32f, 0.9f});
    body.box({x - 0.2f, 1.07f, z}, {1.0f, 0.27f, 0.78f});
    glass.setColor({0.06f, 0.1f, 0.15f});
    glass.box({x - 0.2f, 1.05f, z}, {1.02f, 0.22f, 0.80f});
    tyre.setColor({0.05f, 0.05f, 0.05f});
    for (float dx : {-1.4f, 1.4f})
        for (float dz : {-0.8f, 0.8f})
            tyre.cylinder({x + dx, 0.32f, z + dz - 0.1f}, {x + dx, 0.32f, z + dz + 0.1f}, 0.32f, 12);
}

inline void addBillboard(MeshBuilder& metal, MeshBuilder& panel, float x, float z, int style) {
    static const Vec3 cols[3] = {{0.95f, 0.35f, 0.2f}, {0.2f, 0.65f, 0.95f}, {0.95f, 0.82f, 0.2f}};
    metal.setColor({0.6f, 0.62f, 0.66f});
    metal.cylinder({x, 0, z}, {x, 5.2f, z}, 0.16f, 10);
    metal.box({x, 6.8f, z - 0.05f}, {3.3f, 1.6f, 0.08f});
    panel.setColor(cols[style % 3]);
    panel.box({x, 6.8f, z + 0.1f}, {3.1f, 1.4f, 0.06f});
}

inline void addFence(MeshBuilder& metal, float x, float z, float hx, float hz, float h) {
    metal.setColor({0.55f, 0.58f, 0.6f});
    bool alongX = hx > hz;
    float len = (alongX ? hx : hz) * 2.f;
    int posts = std::max(2, (int)(len / 2.5f) + 1);
    for (int i = 0; i < posts; i++) {
        float t = -len / 2 + len * i / (posts - 1);
        Vec3 p = alongX ? Vec3(x + t, 0, z) : Vec3(x, 0, z + t);
        metal.cylinder(p, p + Vec3(0, h, 0), 0.04f, 6);
    }
    Vec3 a = alongX ? Vec3(x - len / 2, h, z) : Vec3(x, h, z - len / 2);
    Vec3 b = alongX ? Vec3(x + len / 2, h, z) : Vec3(x, h, z + len / 2);
    metal.cylinder(a, b, 0.035f, 6);
    metal.cylinder(a - Vec3(0, h - 0.1f, 0), b - Vec3(0, h - 0.1f, 0), 0.03f, 6);
    metal.setColor({0.4f, 0.43f, 0.45f});                   // chain link panel
    metal.box({x, h * 0.5f, z}, alongX ? Vec3(hx, h * 0.45f, 0.01f) : Vec3(0.01f, h * 0.45f, hz));
}

inline void addPlanter(MeshBuilder& conc, MeshBuilder& leaf, MeshBuilder& flowers,
                       float x, float z, float hx, float hz, unsigned seed) {
    conc.setColor({1, 1, 1});
    conc.box({x, 0.25f, z}, {hx, 0.25f, hz});
    leaf.setColor({1, 1, 1});
    leaf.sphere({x, 0.6f, z}, std::min(hx, hz) * 0.9f, 10, 6);
    static const Vec3 cols[4] = {{0.95f, 0.4f, 0.55f}, {0.98f, 0.85f, 0.25f}, {0.95f, 0.95f, 0.92f}, {0.7f, 0.35f, 0.85f}};
    for (int i = 0; i < 6; i++) {
        flowers.setColor(cols[(int)(randf(seed) * 4) & 3]);
        float fx = x + (randf(seed) - 0.5f) * hx * 1.6f, fz = z + (randf(seed) - 0.5f) * hz * 1.6f;
        flowers.sphere({fx, 0.72f + 0.15f * randf(seed), fz}, 0.09f, 6, 4);
    }
}

// Graffiti wall. Boundary walls (freestanding = false) only show the painted -x face;
// freestanding walls are painted on both long faces and closed at the ends.
inline void addGraffitiWall(MeshBuilder& m, float x, float z, float hx, float hy, float hz, int style,
                            bool freestanding = false) {
    m.setColor({1, 1, 1});
    float h = hy * 2.f;
    float uo = style * 0.37f;
    if (!freestanding) {
        m.wall({x - hx, 0, z - hz}, {x - hx, 0, z + hz}, 0, h, {-1, 0, 0}, 0.2f, uo);
    } else if (hx >= hz) {          // runs along x
        m.wall({x + hx, 0, z - hz}, {x - hx, 0, z - hz}, 0, h, {0, 0, -1}, 0.2f, uo);
        m.wall({x - hx, 0, z + hz}, {x + hx, 0, z + hz}, 0, h, {0, 0, 1}, 0.2f, uo + 0.5f);
        m.wall({x - hx, 0, z - hz}, {x - hx, 0, z + hz}, 0, h, {-1, 0, 0}, 0.2f, 0.f);
        m.wall({x + hx, 0, z + hz}, {x + hx, 0, z - hz}, 0, h, {1, 0, 0}, 0.2f, 0.f);
    } else {                        // runs along z
        m.wall({x - hx, 0, z - hz}, {x - hx, 0, z + hz}, 0, h, {-1, 0, 0}, 0.2f, uo);
        m.wall({x + hx, 0, z + hz}, {x + hx, 0, z - hz}, 0, h, {1, 0, 0}, 0.2f, uo + 0.5f);
        m.wall({x + hx, 0, z - hz}, {x - hx, 0, z - hz}, 0, h, {0, 0, -1}, 0.2f, 0.f);
        m.wall({x - hx, 0, z + hz}, {x + hx, 0, z + hz}, 0, h, {0, 0, 1}, 0.2f, 0.f);
    }
    m.box({x, h - 0.04f, z}, {hx, 0.04f, hz});
}
