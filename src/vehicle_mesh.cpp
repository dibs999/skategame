// Lofted car bodies.
#include "vehicle_mesh.h"
#include <algorithm>
#include <cmath>

namespace {

// Grid of points -> smooth shaded surface. Points run along x (i) and around the section (j).
void surface(MeshBuilder& mb, const std::vector<std::vector<Vec3>>& p, const Vec3& col, float ao = 1.0f) {
    const int n = (int)p.size(), m = (int)p[0].size();
    std::vector<Vec3> nrm((size_t)n * m, Vec3(0, 0, 0));
    for (int i = 0; i + 1 < n; i++) for (int j = 0; j + 1 < m; j++) {
        const Vec3 fn = (p[i + 1][j + 1] - p[i][j]).cross(p[i + 1][j] - p[i][j + 1]); // diagonals: never cancels
        for (int a = 0; a < 2; a++) for (int b = 0; b < 2; b++) nrm[(size_t)(i + a) * m + j + b] += fn;
    }
    const unsigned base = (unsigned)mb.v.size();
    for (int i = 0; i < n; i++) for (int j = 0; j < m; j++) {
        Vertex v;
        v.pos = p[i][j];
        const Vec3 q = nrm[(size_t)i * m + j];
        v.norm = q.len2() > 1e-12f ? q.normalized() : Vec3(0, 1, 0);
        v.uv = {p[i][j].x * 0.5f, p[i][j].z * 0.5f + p[i][j].y * 0.5f};
        const float shade = ao * lerpf(0.62f, 1.0f, smoothstep(0.15f, 0.55f, p[i][j].y));
        v.col = Vec4(col.x, col.y, col.z, shade);
        mb.v.push_back(v);
    }
    // Orient every triangle along its vertex normal so winding never matters
    auto tri = [&](unsigned a, unsigned b, unsigned c) {
        const Vec3 g = (mb.v[b].pos - mb.v[a].pos).cross(mb.v[c].pos - mb.v[a].pos);
        if (g.len2() < 1e-14f) return;
        if (g.dot(mb.v[a].norm + mb.v[b].norm + mb.v[c].norm) < 0.0f) std::swap(b, c);
        mb.idx.insert(mb.idx.end(), {a, b, c});
    };
    for (int i = 0; i + 1 < n; i++) for (int j = 0; j + 1 < m; j++) {
        const unsigned a = base + i * m + j, b = a + 1, c = a + m, d = c + 1;
        tri(a, b, d);
        tri(a, d, c);
    }
}

// Normals have to point outwards: flip a finished surface if its average looks inwards
void faceOutwards(MeshBuilder& mb, size_t firstVert, size_t firstIdx, const Vec3& centre) {
    float s = 0.0f;
    for (size_t i = firstVert; i < mb.v.size(); i++) s += mb.v[i].norm.dot(mb.v[i].pos - centre);
    if (s >= 0.0f) return;
    for (size_t i = firstVert; i < mb.v.size(); i++) mb.v[i].norm = -mb.v[i].norm;
    for (size_t i = firstIdx; i + 2 < mb.idx.size(); i += 3) std::swap(mb.idx[i + 1], mb.idx[i + 2]);
}

struct Station { float x, low, belt, crown, w; }; // sill height, shoulder height, centre height, half width

// Closed lower body: sill - flank - shoulder - over the top - down the other side
void bodyShell(MeshBuilder& mb, const std::vector<Station>& st, const Vec3& col) {
    std::vector<std::vector<Vec3>> g;
    auto section = [](const Station& s) {
        const float h = s.belt - s.low, w = s.w;
        const Vec2 half[8] = {{w * 0.80f, s.low}, {w * 0.955f, s.low + h * 0.10f}, {w, s.low + h * 0.38f}, {w * 0.985f, s.low + h * 0.72f},
                              {w * 0.955f, s.belt - 0.035f}, {w * 0.90f, s.belt}, {w * 0.60f, lerpf(s.belt, s.crown, 0.75f)}, {0.0f, s.crown}};
        std::vector<Vec3> r;
        for (int k = 0; k < 8; k++) r.push_back({s.x, half[k].y, half[k].x});
        for (int k = 6; k >= 0; k--) r.push_back({s.x, half[k].y, -half[k].x});
        return r;
    };
    // Rounded ends: shrink the first and last section on to the middle
    auto cap = [&](const Station& s, float dx) {
        std::vector<Vec3> r = section(s);
        const Vec3 c(s.x + dx, s.low, 0.0f); // on the sill line, so the fan closes the bottom too
        for (Vec3& q : r) { q = q.lerp(c, 1.0f); }
        return r;
    };
    g.push_back(cap(st.front(), 0.0f));
    for (const Station& s : st) g.push_back(section(s));
    g.push_back(cap(st.back(), 0.0f));
    const size_t v0 = mb.v.size(), i0 = mb.idx.size();
    surface(mb, g, col);
    faceOutwards(mb, v0, i0, {0.5f * (st.front().x + st.back().x), 0.6f, 0.0f});
}

struct Roof { float x, y0, y1, w0, w1; }; // belt height, roof height, half width at belt / roof

void cabin(VehicleMesh& c, const std::vector<Roof>& r, const Vec3& paint) {
    // Glass all around
    std::vector<std::vector<Vec3>> g;
    for (const Roof& s : r) {
        const float m = lerpf(s.w0, s.w1, 0.55f), ym = lerpf(s.y0, s.y1, 0.55f);
        g.push_back({{s.x, s.y0 - 0.02f, s.w0}, {s.x, ym, m}, {s.x, s.y1 - 0.02f, s.w1}, {s.x, s.y1, s.w1 * 0.6f}, {s.x, s.y1, -s.w1 * 0.6f},
                     {s.x, s.y1 - 0.02f, -s.w1}, {s.x, ym, -m}, {s.x, s.y0 - 0.02f, -s.w0}});
    }
    size_t v0 = c.glass.v.size(), i0 = c.glass.idx.size();
    surface(c.glass, g, {1, 1, 1});
    faceOutwards(c.glass, v0, i0, {0.0f, 1.0f, 0.0f});
    // Painted roof skin over the stations that carry the full height
    std::vector<std::vector<Vec3>> top;
    float yMax = 0.0f;
    for (const Roof& s : r) yMax = std::max(yMax, s.y1);
    for (const Roof& s : r) {
        if (s.y1 < yMax - 0.10f) continue;
        const float e = 0.012f;
        top.push_back({{s.x, s.y1 - 0.075f, s.w1 + e + 0.012f}, {s.x, s.y1 - 0.012f, s.w1 + e}, {s.x, s.y1 + 0.022f, s.w1 * 0.80f}, {s.x, s.y1 + 0.034f, 0.0f},
                       {s.x, s.y1 + 0.022f, -s.w1 * 0.80f}, {s.x, s.y1 - 0.012f, -s.w1 - e}, {s.x, s.y1 - 0.075f, -s.w1 - e - 0.012f}});
    }
    v0 = c.body.v.size(); i0 = c.body.idx.size();
    surface(c.body, top, paint);
    faceOutwards(c.body, v0, i0, {0.0f, 1.0f, 0.0f});
    // Pillars: along the edges of the glass
    auto pillar = [&](const Vec3& a, const Vec3& b, float t) { c.body.setColor(paint, 0.95f); c.body.cylinder(a, b, t, 6, false); };
    for (int sg = -1; sg <= 1; sg += 2) {
        const float s = (float)sg;
        for (size_t i = 0; i + 1 < r.size(); i++) {
            const Roof &a = r[i], &b = r[i + 1];
            if (std::fabs(a.y1 - b.y1) > 0.12f) pillar({a.x, a.y1 - 0.02f, s * a.w1}, {b.x, b.y1 - 0.02f, s * b.w1}, 0.034f);
        }
    }
    auto post = [&](float x, float t) { // upright pillar between two doors
        for (size_t i = 0; i + 1 < r.size(); i++) {
            const Roof &a = r[i], &b = r[i + 1];
            const float lo = std::min(a.x, b.x), hi = std::max(a.x, b.x);
            if (x < lo || x > hi) continue;
            const float u = (x - a.x) / (b.x - a.x);
            const float w0 = lerpf(a.w0, b.w0, u), w1 = lerpf(a.w1, b.w1, u), y0 = lerpf(a.y0, b.y0, u), y1 = lerpf(a.y1, b.y1, u);
            for (int sg = -1; sg <= 1; sg += 2) c.trim.cylinder({x, y0, sg * (w0 + 0.004f)}, {x + 0.04f, y1 - 0.03f, sg * (w1 + 0.004f)}, t, 6, false);
            return;
        }
    };
    c.trim.setColor({1, 1, 1}, 0.9f);
    const float x0 = r.front().x, x1 = r.back().x;
    post(lerpf(x0, x1, 0.44f), 0.030f);
    if (std::fabs(x1 - x0) > 2.6f) post(lerpf(x0, x1, 0.70f), 0.030f);
}

void wheels(VehicleMesh& c, float track) {
    c.axle.setUVScale(1.0f);
    for (int sg = -1; sg <= 1; sg += 2) {
        const float s = (float)sg, z0 = s * (track - 0.20f), z1 = s * track;
        const float R = c.wheelR;
        c.axle.setColor({0.10f, 0.10f, 0.105f}, 1.0f);
        c.axle.cylinder({0, 0, z0}, {0, 0, z1 - s * 0.02f}, R, 22, true);
        c.axle.cylinderTaper({0, 0, z1 - s * 0.02f}, {0, 0, z1}, R, R * 0.90f, 22, true);
        c.axle.setColor({0.66f, 0.67f, 0.69f}, 1.0f);
        c.axle.cylinder({0, 0, z1 - s * 0.01f}, {0, 0, z1 + s * 0.004f}, R * 0.66f, 20, true);
        c.axle.setColor({0.20f, 0.20f, 0.21f}, 1.0f);
        for (int k = 0; k < 5; k++) { // gaps between the spokes
            const float a = k / 5.0f * TAU;
            c.axle.cylinder(Vec3(std::cos(a) * R * 0.42f, std::sin(a) * R * 0.42f, z1), Vec3(std::cos(a) * R * 0.42f, std::sin(a) * R * 0.42f, z1 + s * 0.007f), R * 0.135f, 8, true);
        }
        c.axle.setColor({0.80f, 0.80f, 0.82f}, 1.0f);
        c.axle.cylinder({0, 0, z1}, {0, 0, z1 + s * 0.018f}, R * 0.14f, 10, true);
    }
}

// Dark arch behind each wheel with a slim painted lip
void arches(VehicleMesh& c, float w) {
    for (float ax : {c.frontAxle, c.rearAxle}) for (int sg = -1; sg <= 1; sg += 2) {
        const float s = (float)sg, R = c.wheelR;
        c.trim.setColor({0.22f, 0.22f, 0.24f}, 0.6f);
        c.trim.cylinder({ax, R + 0.01f, s * (w - 0.16f)}, {ax, R + 0.01f, s * (w + 0.006f)}, R * 1.17f, 24, true);
    }
}

} // namespace

void buildVehicleMesh(int style, VehicleMesh& c) {
    c = VehicleMesh{};
    const Vec3 P{1, 1, 1};
    float w = 0.88f, nose = 2.02f, tailX = -2.02f, beltF = 0.72f, beltR = 0.86f;
    if (style == VEHICLE_VAN) {
        w = 0.93f; nose = 2.28f; tailX = -2.32f; beltF = 0.92f; beltR = 1.04f;
        c.frontAxle = 1.46f; c.rearAxle = -1.42f; c.wheelR = 0.335f;
        bodyShell(c.body, {{tailX, 0.40f, 1.00f, 1.01f, 0.80f}, {tailX + 0.06f, 0.30f, 1.04f, 1.05f, 0.90f}, {-1.4f, 0.26f, 1.04f, 1.06f, w}, {0.6f, 0.26f, 1.03f, 1.06f, w},
                           {1.35f, 0.27f, 1.00f, 1.04f, w * 0.99f}, {1.95f, 0.30f, 0.90f, 0.93f, w * 0.95f}, {2.20f, 0.34f, 0.80f, 0.82f, w * 0.86f}, {nose, 0.42f, 0.66f, 0.67f, w * 0.72f}}, P);
        cabin(c, {{tailX + 0.05f, 1.03f, 1.12f, 0.86f, 0.84f}, {tailX + 0.14f, 1.03f, 1.90f, 0.87f, 0.76f}, {-1.0f, 1.03f, 1.96f, 0.885f, 0.77f}, {0.62f, 1.02f, 1.94f, 0.885f, 0.76f},
                  {0.95f, 1.02f, 1.86f, 0.88f, 0.73f}, {1.72f, 0.97f, 1.02f, 0.84f, 0.78f}}, P);
        c.height = 1.98f; c.roofX0 = -2.2f; c.roofX1 = 0.9f; c.hoodY = 0.98f;
        // Roof rack with a ladder
        c.extra.setColor({1, 1, 1}, 1.0f);
        for (float z : {0.12f, 0.46f}) c.extra.cylinder({-1.9f, 2.09f, z}, {0.5f, 2.09f, z}, 0.022f, 8, true);
        for (int k = 0; k < 8; k++) c.extra.cylinder({-1.8f + k * 0.31f, 2.09f, 0.12f}, {-1.8f + k * 0.31f, 2.09f, 0.46f}, 0.014f, 6, true);
        c.chrome.setColor({0.8f, 0.8f, 0.82f}, 1.0f);
        for (float x : {-1.5f, -0.2f}) { c.chrome.cylinder({x, 2.055f, -0.7f}, {x, 2.055f, 0.7f}, 0.016f, 6, true); for (float z : {-0.7f, 0.7f}) c.chrome.cylinder({x, 1.95f, z}, {x, 2.06f, z}, 0.014f, 6, true); }
    } else if (style == VEHICLE_PICKUP) {
        w = 0.93f; nose = 2.42f; tailX = -2.46f; beltF = 0.92f; beltR = 0.98f;
        c.frontAxle = 1.52f; c.rearAxle = -1.48f; c.wheelR = 0.37f;
        // The bed is open: low rear shell plus side walls and tailgate
        bodyShell(c.body, {{-0.62f, 0.38f, 1.00f, 1.00f, w * 0.99f}, {-0.50f, 0.36f, 1.03f, 1.04f, w}, {0.7f, 0.36f, 1.03f, 1.07f, w}, {1.4f, 0.38f, 1.01f, 1.08f, w},
                           {2.05f, 0.42f, 0.97f, 1.03f, w * 0.97f}, {2.32f, 0.46f, 0.88f, 0.92f, w * 0.90f}, {nose, 0.54f, 0.76f, 0.77f, w * 0.80f}}, P);
        c.body.setColor(P, 0.95f);
        c.body.bevelBoxMinMax({tailX, 0.40f, -w}, {-0.55f, 0.66f, w}, 0.05f, true, 0.6f);
        for (int s = -1; s <= 1; s += 2) c.body.bevelBoxMinMax({tailX, 0.60f, s > 0 ? w - 0.10f : -w}, {-0.55f, 1.02f, s > 0 ? w : -w + 0.10f}, 0.03f, true, 0.85f);
        c.body.bevelBoxMinMax({tailX, 0.60f, -w}, {tailX + 0.09f, 1.00f, w}, 0.03f, true, 0.85f);
        cabin(c, {{-0.60f, 1.02f, 1.10f, 0.86f, 0.84f}, {-0.46f, 1.02f, 1.68f, 0.86f, 0.74f}, {0.10f, 1.02f, 1.73f, 0.875f, 0.75f}, {0.42f, 1.02f, 1.68f, 0.87f, 0.73f}, {1.06f, 1.03f, 1.08f, 0.85f, 0.80f}}, P);
        c.height = 1.74f; c.roofX0 = -0.5f; c.roofX1 = 0.45f; c.hoodY = 1.02f;
        // Tarpaulin and a toolbox in the bed
        c.extra.setColor({1, 1, 1}, 1.0f);
        c.extra.bevelBoxMinMax({-1.15f, 0.66f, -0.72f}, {-0.68f, 1.02f, 0.72f}, 0.04f, false, 0.8f);
    } else {
        c.frontAxle = 1.28f; c.rearAxle = -1.28f; c.wheelR = 0.315f;
        bodyShell(c.body, {{tailX, 0.42f, 0.80f, 0.81f, 0.70f}, {tailX + 0.10f, 0.33f, 0.90f, 0.91f, 0.82f}, {-1.45f, 0.26f, 0.93f, 0.95f, w}, {-0.4f, 0.23f, 0.91f, 0.95f, w},
                           {0.65f, 0.23f, 0.88f, 0.94f, w}, {1.28f, 0.25f, 0.83f, 0.89f, w * 0.99f}, {1.75f, 0.28f, 0.74f, 0.79f, w * 0.94f}, {1.94f, 0.33f, 0.66f, 0.69f, w * 0.84f}, {nose, 0.42f, 0.56f, 0.57f, w * 0.70f}}, P);
        cabin(c, {{-1.80f, 0.91f, 0.97f, 0.76f, 0.70f}, {-1.42f, 0.93f, 1.34f, 0.81f, 0.62f}, {-0.85f, 0.92f, 1.43f, 0.82f, 0.64f}, {0.05f, 0.91f, 1.44f, 0.82f, 0.645f},
                  {0.34f, 0.90f, 1.39f, 0.815f, 0.62f}, {1.12f, 0.88f, 0.92f, 0.78f, 0.70f}}, P);
        c.height = 1.46f; c.roofX0 = -1.3f; c.roofX1 = 0.3f; c.hoodY = 0.88f;
    }
    c.halfLen = std::max(nose, -tailX);
    c.halfWidth = w;

    arches(c, w);
    wheels(c, w + 0.012f);

    // Bumpers, grille, plates
    c.trim.setUVScale(0.8f);
    c.trim.setColor({1, 1, 1}, 0.9f);
    const float by = style == VEHICLE_PICKUP ? 0.50f : 0.40f;
    c.trim.bevelBox({nose - 0.02f, by, 0}, {0.075f, 0.085f, w * 0.80f}, 0.03f, true, 0.8f);
    c.trim.bevelBox({tailX + 0.02f, by, 0}, {0.075f, 0.085f, w * 0.82f}, 0.03f, true, 0.8f);
    c.trim.setColor({0.45f, 0.45f, 0.48f}, 0.8f);
    c.trim.bevelBox({nose - 0.035f, by + 0.18f, 0}, {0.05f, 0.055f, w * 0.44f}, 0.02f, false, 0.9f);
    c.chrome.setColor({0.93f, 0.91f, 0.84f}, 1.0f);
    c.chrome.boxMinMax({nose + 0.050f, by - 0.05f, -0.25f}, {nose + 0.060f, by + 0.055f, 0.25f}, true, 1.0f);
    c.chrome.boxMinMax({tailX - 0.062f, by + 0.02f, -0.25f}, {tailX - 0.052f, by + 0.125f, 0.25f}, true, 1.0f);

    // Lamps follow the rounded corners
    c.head.setColor({1, 1, 1}, 1.0f);
    c.tail.setColor({1, 1, 1}, 1.0f);
    for (int sg = -1; sg <= 1; sg += 2) {
        const float s = (float)sg;
        c.head.ellipsoid({nose - (style == VEHICLE_HATCH ? 0.105f : 0.10f), beltF - 0.12f, s * w * 0.68f}, {0.075f, style == VEHICLE_PICKUP ? 0.085f : 0.065f, 0.145f}, 14, 8);
        c.tail.ellipsoid({tailX + 0.055f, beltR - (style == VEHICLE_HATCH ? 0.10f : 0.14f), s * w * (style == VEHICLE_HATCH ? 0.76f : 0.88f)}, {0.055f, style == VEHICLE_VAN ? 0.17f : 0.085f, 0.085f}, 12, 8);
        // Mirrors, door handles, shut lines
        const float mx = style == VEHICLE_HATCH ? 0.72f : (style == VEHICLE_VAN ? 1.18f : 0.74f);
        const float my = c.hoodY + 0.10f;
        c.body.setColor({1, 1, 1}, 0.95f);
        c.body.ellipsoid({mx, my, s * (w + 0.09f)}, {0.065f, 0.070f, 0.10f}, 10, 7);
        c.trim.setColor({1, 1, 1}, 0.8f);
        c.trim.cylinder({mx, my - 0.05f, s * (w - 0.06f)}, {mx, my - 0.03f, s * (w + 0.05f)}, 0.018f, 6, false);
        const float hy = c.hoodY - 0.13f;
        for (float hx : {style == VEHICLE_HATCH ? -0.42f : -0.10f, style == VEHICLE_HATCH ? -1.18f : -9.0f}) {
            if (hx < -5.0f) continue;
            c.trim.bevelBox({hx, hy, s * (w + 0.004f)}, {0.075f, 0.014f, 0.012f}, 0.006f, true, 1.0f);
        }
        c.trim.setColor({0.55f, 0.55f, 0.58f}, 0.7f);
        for (float dx : {style == VEHICLE_HATCH ? 0.62f : 0.95f, style == VEHICLE_HATCH ? -0.52f : -0.28f})
            c.trim.boxMinMax({dx - 0.005f, 0.34f, s > 0 ? w * 0.93f : -w - 0.002f}, {dx + 0.005f, c.hoodY - 0.03f, s > 0 ? w + 0.002f : -w * 0.93f}, false, 0.8f);
        // Sill
        c.trim.setColor({0.8f, 0.8f, 0.82f}, 0.6f);
        c.trim.bevelBoxMinMax({c.rearAxle + c.wheelR * 1.25f, 0.20f, s > 0 ? w * 0.80f : -w * 0.965f}, {c.frontAxle - c.wheelR * 1.25f, 0.30f, s > 0 ? w * 0.965f : -w * 0.80f}, 0.02f, true, 0.7f);
    }
}
