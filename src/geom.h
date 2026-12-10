// Procedural 3D mesh builder for Port Carverton skatepark, props, and scenery.
// Guarantees outward CCW triangle winding (GL_CULL_FACE safe), smooth/exact normals,
// world-scale UVs (zero diagonal stretching), baked vertex AO in Vertex::col.a,
// and orthogonalized Lengyel tangents in Vertex::tangent.
#pragma once
#include "glcore.h"
#include "math3d.h"
#include <vector>
#include <cmath>
#include <algorithm>
#include <functional>

// Shared centerline node for continuous banked roads (Observatory Hill Deathrace)
// and curved sloped concrete drainage ditches (University Spillway).
// Visual mesh (MeshBuilder::splineRibbonMesh) and physics collision (SplineRibbon)
// evaluate the exact same cross-section math for <1mm alignment.
struct SplineRibbonNode {
    Vec3  pos{0.0f, 0.0f, 0.0f}; // Centerline point (x, y, z)
    float halfWidth  = 5.5f;     // Half-width of flat/banked center deck
    float bankRad    = 0.0f;     // Transverse banking angle (+ raises +right side)
    float wallWidth  = 0.0f;     // >0 for curved quarter-pipe ditch walls on both sides
    float wallHeight = 0.0f;     // Vertical rise of curved ditch bank walls
    float wallK      = 0.94f;    // Circular transition curvature k in (0.1..0.99)
    float deckWidth  = 0.0f;     // Flat outer coping deck / shoulder width outside walls
};

// Analytic cross-section height & lateral slope dy/dLat for signed lateral offset `lat`
// (+lat = right, -lat = left). Returns false if outside total ribbon half-span.
inline bool evalRibbonCrossSection(const SplineRibbonNode& n, float lat,
                                   float& outYRel, float& outDydLat, bool& outOnWall) {
    float absL = std::fabs(lat);
    float tanBank = std::tan(clampf(n.bankRad, -0.48f, 0.48f));
    float maxL = n.halfWidth + n.wallWidth + n.deckWidth;
    if (absL > maxL) return false;

    if (absL <= n.halfWidth) {
        outYRel   = lat * tanBank;
        outDydLat = tanBank;
        outOnWall = (std::fabs(n.bankRad) > 0.02f);
        return true;
    }

    float signL = (lat >= 0.0f) ? 1.0f : -1.0f;
    float edgeY = signL * n.halfWidth * tanBank;
    if (n.wallWidth > 1e-3f && absL <= n.halfWidth + n.wallWidth) {
        float u = clampf((absL - n.halfWidth) / n.wallWidth, 0.0f, 1.0f);
        float k = clampf(n.wallK, 0.10f, 0.99f);
        float denom = 1.0f - std::sqrt(1.0f - k * k);
        float s = k * u;
        float rt = std::sqrt(std::max(1e-5f, 1.0f - s * s));
        outYRel   = edgeY + n.wallHeight * (1.0f - rt) / denom;
        float dydu = n.wallHeight * (k * s / rt) / denom;
        outDydLat = signL * (dydu / n.wallWidth);
        outOnWall = true;
        return true;
    }

    // Flat outer coping deck or highway shoulder
    outYRel   = edgeY + n.wallHeight;
    outDydLat = 0.0f;
    outOnWall = false;
    return true;
}

// Smooth Catmull-Rom subdivision of SplineRibbonNode control waypoints.
inline std::vector<SplineRibbonNode> sampleSplineRibbon(const std::vector<SplineRibbonNode>& ctrl,
                                                        int subSegsPerSpan = 6) {
    std::vector<SplineRibbonNode> out;
    if (ctrl.size() < 2) return ctrl;
    int sub = std::max(1, subSegsPerSpan);
    int nCtrl = (int)ctrl.size();
    out.reserve((size_t)((nCtrl - 1) * sub + 1));

    auto catmullF = [](float p0, float p1, float p2, float p3, float t) -> float {
        float t2 = t * t;
        float t3 = t2 * t;
        return 0.5f * ((2.0f * p1)
                     + (-p0 + p2) * t
                     + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2
                     + (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
    };
    auto catmullV = [&](const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, float t) -> Vec3 {
        return {
            catmullF(a.x, b.x, c.x, d.x, t),
            catmullF(a.y, b.y, c.y, d.y, t),
            catmullF(a.z, b.z, c.z, d.z, t)
        };
    };

    for (int i = 0; i < nCtrl - 1; i++) {
        const auto& c0 = ctrl[std::max(0, i - 1)];
        const auto& c1 = ctrl[i];
        const auto& c2 = ctrl[i + 1];
        const auto& c3 = ctrl[std::min(nCtrl - 1, i + 2)];
        int steps = (i == nCtrl - 2) ? sub : (sub - 1);
        for (int s = 0; s <= steps; s++) {
            float t = s / (float)sub;
            SplineRibbonNode nd;
            nd.pos        = catmullV(c0.pos, c1.pos, c2.pos, c3.pos, t);
            nd.halfWidth  = lerpf(c1.halfWidth,  c2.halfWidth,  t);
            nd.bankRad    = catmullF(c0.bankRad, c1.bankRad, c2.bankRad, c3.bankRad, t);
            nd.wallWidth  = lerpf(c1.wallWidth,  c2.wallWidth,  t);
            nd.wallHeight = lerpf(c1.wallHeight, c2.wallHeight, t);
            nd.wallK      = lerpf(c1.wallK,      c2.wallK,      t);
            nd.deckWidth  = lerpf(c1.deckWidth,  c2.deckWidth,  t);
            out.push_back(nd);
        }
    }
    return out;
}

struct MeshBuilder {
    std::vector<Vertex> v;
    std::vector<unsigned> idx;

    Vec3 color{1.0f, 1.0f, 1.0f};
    float aoMul = 1.0f;
    float uvScale = 1.0f;

    // Optional automatic height-based ground-contact AO darkening.
    bool groundAO = false;
    float groundAOY = 0.0f;
    float groundAOHeight = 0.45f;
    float groundAOMin = 0.72f;

    void clear() {
        v.clear();
        idx.clear();
    }
    bool empty() const { return idx.empty(); }
    size_t vertCount() const { return v.size(); }
    size_t triCount() const { return idx.size() / 3; }

    void setColor(const Vec3& c, float ao = 1.0f) {
        color = c;
        aoMul = ao;
    }
    void setUVScale(float s) { uvScale = s; }
    void setGroundAO(bool enabled, float baseY = 0.0f, float height = 0.45f, float minAO = 0.72f) {
        groundAO = enabled;
        groundAOY = baseY;
        groundAOHeight = std::max(0.05f, height);
        groundAOMin = clampf(minAO, 0.25f, 1.0f);
    }

    float evalAO(const Vec3& p, float localAO) const {
        float ao = aoMul * localAO;
        if (groundAO) {
            float t = smoothstep(0.0f, groundAOHeight, p.y - groundAOY);
            ao *= lerpf(groundAOMin, 1.0f, t);
        }
        return clampf(ao, 0.20f, 1.0f);
    }

    unsigned vert(const Vec3& p, const Vec3& n, float u, float vv, float localAO = 1.0f) {
        Vertex x;
        x.pos = p;
        Vec3 nn = n.len2() > 1e-10f ? n.normalized() : Vec3(0.0f, 1.0f, 0.0f);
        x.norm = nn;
        x.uv = {u, vv};
        x.col = {color.x, color.y, color.z, evalAO(p, localAO)};
        x.tangent = {1.0f, 0.0f, 0.0f, 1.0f};
        v.push_back(x);
        return (unsigned)v.size() - 1;
    }

    void tri(unsigned a, unsigned b, unsigned c) {
        idx.push_back(a);
        idx.push_back(b);
        idx.push_back(c);
    }

    // Emits triangle oriented outward relative to refNormal (skips degenerate triangles).
    void triFacing(unsigned a, unsigned b, unsigned c, const Vec3& refNormal) {
        Vec3 e1 = v[b].pos - v[a].pos;
        Vec3 e2 = v[c].pos - v[a].pos;
        Vec3 cr = e1.cross(e2);
        if (cr.len2() < 1e-12f) return;
        if (cr.dot(refNormal) < 0.0f) {
            idx.push_back(a); idx.push_back(c); idx.push_back(b);
        } else {
            idx.push_back(a); idx.push_back(b); idx.push_back(c);
        }
    }

    // Outward-CCW quad with explicit UVs and per-vertex local AO.
    void quadUV(const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3,
                const Vec3& n,
                const Vec2& uv0, const Vec2& uv1, const Vec2& uv2, const Vec2& uv3,
                float ao0 = 1.0f, float ao1 = 1.0f, float ao2 = 1.0f, float ao3 = 1.0f) {
        Vec3 nn = n.len2() > 1e-10f ? n.normalized() : (p1 - p0).cross(p2 - p0).normalized();
        unsigned i0 = vert(p0, nn, uv0.x, uv0.y, ao0);
        unsigned i1 = vert(p1, nn, uv1.x, uv1.y, ao1);
        unsigned i2 = vert(p2, nn, uv2.x, uv2.y, ao2);
        unsigned i3 = vert(p3, nn, uv3.x, uv3.y, ao3);
        triFacing(i0, i1, i2, nn);
        triFacing(i0, i2, i3, nn);
    }

    // Quad with world-scale UVs scaled by uvScale (or explicit uLen/vLen if > 0).
    void quad(const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3, const Vec3& n,
              float uLen = -1.0f, float vLen = -1.0f,
              float ao0 = 1.0f, float ao1 = 1.0f, float ao2 = 1.0f, float ao3 = 1.0f) {
        float us = (uLen > 0.0f ? uLen : (p1 - p0).len()) * uvScale;
        float vs = (vLen > 0.0f ? vLen : (p3 - p0).len()) * uvScale;
        quadUV(p0, p1, p2, p3, n, {0.0f, 0.0f}, {us, 0.0f}, {us, vs}, {0.0f, vs}, ao0, ao1, ao2, ao3);
    }

    // Merge another MeshBuilder into this one, optionally applying a transform.
    void merge(const MeshBuilder& other, const Mat4* xform = nullptr) {
        if (other.v.empty() || other.idx.empty()) return;
        unsigned base = (unsigned)v.size();
        v.reserve(v.size() + other.v.size());
        idx.reserve(idx.size() + other.idx.size());
        if (!xform) {
            v.insert(v.end(), other.v.begin(), other.v.end());
            for (unsigned i : other.idx) idx.push_back(base + i);
            return;
        }
        float nm[9];
        xform->normalMat3(nm);
        // Check determinant sign to keep outward CCW if mirrored (rare)
        Vec3 c0((*xform)(0,0), (*xform)(0,1), (*xform)(0,2));
        Vec3 c1((*xform)(1,0), (*xform)(1,1), (*xform)(1,2));
        Vec3 c2((*xform)(2,0), (*xform)(2,1), (*xform)(2,2));
        bool flip = c0.cross(c1).dot(c2) < 0.0f;

        for (const auto& sv : other.v) {
            Vertex dv = sv;
            dv.pos = xform->transformPoint(sv.pos);
            Vec3 n(
                nm[0]*sv.norm.x + nm[3]*sv.norm.y + nm[6]*sv.norm.z,
                nm[1]*sv.norm.x + nm[4]*sv.norm.y + nm[7]*sv.norm.z,
                nm[2]*sv.norm.x + nm[5]*sv.norm.y + nm[8]*sv.norm.z
            );
            dv.norm = n.len2() > 1e-10f ? n.normalized() : Vec3(0, 1, 0);
            Vec3 t = xform->transformDir(sv.tangent.xyz());
            if (t.len2() > 1e-10f) t = t.normalized();
            dv.tangent = Vec4(t, flip ? -sv.tangent.w : sv.tangent.w);
            v.push_back(dv);
        }
        for (size_t i = 0; i + 2 < other.idx.size(); i += 3) {
            if (!flip) {
                idx.push_back(base + other.idx[i]);
                idx.push_back(base + other.idx[i + 1]);
                idx.push_back(base + other.idx[i + 2]);
            } else {
                idx.push_back(base + other.idx[i]);
                idx.push_back(base + other.idx[i + 2]);
                idx.push_back(base + other.idx[i + 1]);
            }
        }
    }

    // ---- Axis-Aligned Box (outward CCW, world-scale upright UVs, bottom AO) ----
    void box(const Vec3& c, const Vec3& h, bool bottomFace = true, float botAO = 0.76f) {
        struct FaceDef { Vec3 n, u, v; float hu, hv, hn; bool isBot; bool isTop; };
        const FaceDef faces[6] = {
            {{ 1, 0, 0}, { 0, 0,-1}, {0, 1, 0}, h.z, h.y, h.x, false, false},
            {{-1, 0, 0}, { 0, 0, 1}, {0, 1, 0}, h.z, h.y, h.x, false, false},
            {{ 0, 1, 0}, { 1, 0, 0}, {0, 0,-1}, h.x, h.z, h.y, false, true },
            {{ 0,-1, 0}, { 1, 0, 0}, {0, 0, 1}, h.x, h.z, h.y, true,  false},
            {{ 0, 0, 1}, { 1, 0, 0}, {0, 1, 0}, h.x, h.y, h.z, false, false},
            {{ 0, 0,-1}, {-1, 0, 0}, {0, 1, 0}, h.x, h.y, h.z, false, false}
        };
        for (int f = 0; f < 6; f++) {
            const auto& fd = faces[f];
            if (fd.isBot && !bottomFace) continue;
            Vec3 fc = c + fd.n * fd.hn;
            Vec3 p0 = fc - fd.u * fd.hu - fd.v * fd.hv;
            Vec3 p1 = fc + fd.u * fd.hu - fd.v * fd.hv;
            Vec3 p2 = fc + fd.u * fd.hu + fd.v * fd.hv;
            Vec3 p3 = fc - fd.u * fd.hu + fd.v * fd.hv;
            float u0 = p0.dot(fd.u) * uvScale, v0 = p0.dot(fd.v) * uvScale;
            float u1 = p1.dot(fd.u) * uvScale, v1 = p1.dot(fd.v) * uvScale;
            float u2 = p2.dot(fd.u) * uvScale, v2 = p2.dot(fd.v) * uvScale;
            float u3 = p3.dot(fd.u) * uvScale, v3 = p3.dot(fd.v) * uvScale;
            float aBot = fd.isTop ? 1.0f : botAO;
            float aTop = fd.isBot ? botAO : 1.0f;
            quadUV(p0, p1, p2, p3, fd.n, {u0, v0}, {u1, v1}, {u2, v2}, {u3, v3},
                   aBot, aBot, aTop, aTop);
        }
    }

    void boxMinMax(const Vec3& mn, const Vec3& mx, bool bottomFace = true, float botAO = 0.76f) {
        box((mn + mx) * 0.5f, (mx - mn) * 0.5f, bottomFace, botAO);
    }

    // Oriented box with right-handed orthonormal axes (xAxis, yAxis, zAxis) and half extents h.
    void orientedBox(const Vec3& c, const Vec3& xAxis, const Vec3& yAxis, const Vec3& zAxis,
                     const Vec3& h, bool bottomFace = true, float botAO = 0.78f) {
        Vec3 X = xAxis.normalized();
        Vec3 Y = yAxis.normalized();
        Vec3 Z = X.cross(Y).normalized();
        if (Z.dot(zAxis) < 0.0f) Z = -Z;
        // Re-orthogonalize Y
        Y = Z.cross(X).normalized();
        struct FaceDef { Vec3 n, u, v; float hu, hv, hn; bool isBot; bool isTop; };
        const FaceDef faces[6] = {
            { X, -Z,  Y, h.z, h.y, h.x, false, false},
            {-X,  Z,  Y, h.z, h.y, h.x, false, false},
            { Y,  X, -Z, h.x, h.z, h.y, false, true },
            {-Y,  X,  Z, h.x, h.z, h.y, true,  false},
            { Z,  X,  Y, h.x, h.y, h.z, false, false},
            {-Z, -X,  Y, h.x, h.y, h.z, false, false}
        };
        for (int f = 0; f < 6; f++) {
            const auto& fd = faces[f];
            if (fd.isBot && !bottomFace) continue;
            Vec3 fc = c + fd.n * fd.hn;
            Vec3 p0 = fc - fd.u * fd.hu - fd.v * fd.hv;
            Vec3 p1 = fc + fd.u * fd.hu - fd.v * fd.hv;
            Vec3 p2 = fc + fd.u * fd.hu + fd.v * fd.hv;
            Vec3 p3 = fc - fd.u * fd.hu + fd.v * fd.hv;
            float us = 2.0f * fd.hu * uvScale;
            float vs = 2.0f * fd.hv * uvScale;
            float aBot = fd.isTop ? 1.0f : botAO;
            float aTop = fd.isBot ? botAO : 1.0f;
            quadUV(p0, p1, p2, p3, fd.n, {0, 0}, {us, 0}, {us, vs}, {0, vs},
                   aBot, aBot, aTop, aTop);
        }
    }

    // ---- Chamfered Bevel Box (specular catchlights on every edge!) ----
    // 6 inset faces + 12 beveled 45-degree edge strips + 8 beveled corner triangles.
    void bevelBox(const Vec3& c, const Vec3& h, float bevel = 0.035f,
                  bool bottomFace = false, float botAO = 0.72f) {
        float b = std::min(bevel, std::min(h.x, std::min(h.y, h.z)) * 0.38f);
        if (b < 0.003f) {
            box(c, h, bottomFace, botAO);
            return;
        }
        Vec3 ih(h.x - b, h.y - b, h.z - b);
        const float yBot = c.y - h.y;
        const float ySpan = std::max(2.0f * h.y, 0.05f);
        auto aoForY = [&](float y) -> float {
            float t = clampf((y - yBot) / std::min(ySpan, 0.55f), 0.0f, 1.0f);
            return lerpf(botAO, 1.0f, t);
        };

        // Helper for world-projected planar UVs given tangent/bitangent basis
        auto emitWorldQuad = [&](const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3,
                                 const Vec3& n, const Vec3& uDir, const Vec3& vDir) {
            quadUV(p0, p1, p2, p3, n,
                   {p0.dot(uDir) * uvScale, p0.dot(vDir) * uvScale},
                   {p1.dot(uDir) * uvScale, p1.dot(vDir) * uvScale},
                   {p2.dot(uDir) * uvScale, p2.dot(vDir) * uvScale},
                   {p3.dot(uDir) * uvScale, p3.dot(vDir) * uvScale},
                   aoForY(p0.y), aoForY(p1.y), aoForY(p2.y), aoForY(p3.y));
        };

        // 1) 6 inset main faces
        struct FaceDef { Vec3 n, u, v; float hu, hv, hn; bool isBot; };
        const FaceDef faces[6] = {
            {{ 1, 0, 0}, { 0, 0,-1}, {0, 1, 0}, ih.z, ih.y, h.x, false},
            {{-1, 0, 0}, { 0, 0, 1}, {0, 1, 0}, ih.z, ih.y, h.x, false},
            {{ 0, 1, 0}, { 1, 0, 0}, {0, 0,-1}, ih.x, ih.z, h.y, false},
            {{ 0,-1, 0}, { 1, 0, 0}, {0, 0, 1}, ih.x, ih.z, h.y, true },
            {{ 0, 0, 1}, { 1, 0, 0}, {0, 1, 0}, ih.x, ih.y, h.z, false},
            {{ 0, 0,-1}, {-1, 0, 0}, {0, 1, 0}, ih.x, ih.y, h.z, false}
        };
        for (int f = 0; f < 6; f++) {
            const auto& fd = faces[f];
            if (fd.isBot && !bottomFace) continue;
            Vec3 fc = c + fd.n * fd.hn;
            Vec3 p0 = fc - fd.u * fd.hu - fd.v * fd.hv;
            Vec3 p1 = fc + fd.u * fd.hu - fd.v * fd.hv;
            Vec3 p2 = fc + fd.u * fd.hu + fd.v * fd.hv;
            Vec3 p3 = fc - fd.u * fd.hu + fd.v * fd.hv;
            emitWorldQuad(p0, p1, p2, p3, fd.n, fd.u, fd.v);
        }

        // 2) 12 chamfered edge strips
        // Helper: edge along axis A (length 2*iA), between face normals N1 and N2
        auto edgeStrip = [&](int sx, int sy, int sz) {
            // Exactly one of sx, sy, sz is 0 (the axis along the edge); the other two are ±1.
            Vec3 n = Vec3((float)sx, (float)sy, (float)sz).normalized();
            Vec3 a0, a1, b0, b1;
            Vec3 uDir, vDir;
            if (sx == 0) {
                // Runs along X: faces are (0, sy, 0) and (0, 0, sz)
                Vec3 nY(0, (float)sy, 0), nZ(0, 0, (float)sz);
                // On Y-face edge: y = c.y + sy*h.y, z = c.z + sz*ih.z
                // On Z-face edge: y = c.y + sy*ih.y, z = c.z + sz*h.z
                a0 = {c.x - ih.x, c.y + sy * h.y,  c.z + sz * ih.z};
                a1 = {c.x + ih.x, c.y + sy * h.y,  c.z + sz * ih.z};
                b1 = {c.x + ih.x, c.y + sy * ih.y, c.z + sz * h.z};
                b0 = {c.x - ih.x, c.y + sy * ih.y, c.z + sz * h.z};
                uDir = {1, 0, 0};
                vDir = (b0 - a0).normalized();
            } else if (sy == 0) {
                // Runs along Y: faces are (sx, 0, 0) and (0, 0, sz)
                a0 = {c.x + sx * h.x,  c.y - ih.y, c.z + sz * ih.z};
                a1 = {c.x + sx * h.x,  c.y + ih.y, c.z + sz * ih.z};
                b1 = {c.x + sx * ih.x, c.y + ih.y, c.z + sz * h.z};
                b0 = {c.x + sx * ih.x, c.y - ih.y, c.z + sz * h.z};
                uDir = (b0 - a0).normalized();
                vDir = {0, 1, 0};
            } else {
                // Runs along Z: faces are (sx, 0, 0) and (0, sy, 0)
                a0 = {c.x + sx * h.x,  c.y + sy * ih.y, c.z - ih.z};
                a1 = {c.x + sx * h.x,  c.y + sy * ih.y, c.z + ih.z};
                b1 = {c.x + sx * ih.x, c.y + sy * h.y,  c.z + ih.z};
                b0 = {c.x + sx * ih.x, c.y + sy * h.y,  c.z - ih.z};
                uDir = {0, 0, 1};
                vDir = (b0 - a0).normalized();
            }
            emitWorldQuad(a0, a1, b1, b0, n, uDir, vDir);
        };

        // 4 X-edges, 4 Y-edges, 4 Z-edges
        for (int sy : {-1, 1}) for (int sz : {-1, 1}) {
            if (sy == -1 && !bottomFace) continue;
            edgeStrip(0, sy, sz);
        }
        for (int sx : {-1, 1}) for (int sz : {-1, 1}) {
            edgeStrip(sx, 0, sz);
        }
        for (int sx : {-1, 1}) for (int sy : {-1, 1}) {
            if (sy == -1 && !bottomFace) continue;
            edgeStrip(sx, sy, 0);
        }

        // 3) 8 beveled corner triangles
        for (int sx : {-1, 1})
        for (int sy : {-1, 1})
        for (int sz : {-1, 1}) {
            if (sy == -1 && !bottomFace) continue;
            Vec3 n = Vec3((float)sx, (float)sy, (float)sz).normalized();
            Vec3 px(c.x + sx * h.x,  c.y + sy * ih.y, c.z + sz * ih.z);
            Vec3 py(c.x + sx * ih.x, c.y + sy * h.y,  c.z + sz * ih.z);
            Vec3 pz(c.x + sx * ih.x, c.y + sy * ih.y, c.z + sz * h.z);
            Vec3 uDir = (py - px).normalized();
            Vec3 vDir = n.cross(uDir).normalized();
            unsigned i0 = vert(px, n, px.dot(uDir) * uvScale, px.dot(vDir) * uvScale, aoForY(px.y));
            unsigned i1 = vert(py, n, py.dot(uDir) * uvScale, py.dot(vDir) * uvScale, aoForY(py.y));
            unsigned i2 = vert(pz, n, pz.dot(uDir) * uvScale, pz.dot(vDir) * uvScale, aoForY(pz.y));
            triFacing(i0, i1, i2, n);
        }
    }

    void bevelBoxMinMax(const Vec3& mn, const Vec3& mx, float bevel = 0.035f,
                        bool bottomFace = false, float botAO = 0.72f) {
        bevelBox((mn + mx) * 0.5f, (mx - mn) * 0.5f, bevel, bottomFace, botAO);
    }

    // ---- Tapered Cylinder (r0 at a, r1 at b; outward CCW guaranteed) ----
    void cylinderTaper(const Vec3& a, const Vec3& b, float r0, float r1,
                       int seg = 12, bool capA = true, bool capB = true) {
        Vec3 diff = b - a;
        float len = diff.len();
        if (len < 1e-6f || seg < 3) return;
        Vec3 ax = diff / len;
        Vec3 ref = (std::fabs(ax.y) < 0.9f) ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
        Vec3 t = ax.cross(ref).normalized();
        Vec3 bb = ax.cross(t).normalized(); // right-handed (t, bb, ax): t x bb = ax

        float dr = r0 - r1;
        float slopeLen = std::hypot(len, dr);
        float cSlope = len / slopeLen;
        float sSlope = dr / slopeLen;
        float circ = PI * (r0 + r1);

        unsigned base0 = (unsigned)v.size();
        for (int i = 0; i <= seg; i++) {
            float phi = (i / (float)seg) * TAU;
            Vec3 rad = t * std::cos(phi) + bb * std::sin(phi);
            Vec3 n = (rad * cSlope + ax * sSlope).normalized();
            float u = (i / (float)seg) * circ * uvScale;
            vert(a + rad * r0, n, u, 0.0f, 0.85f);
            vert(b + rad * r1, n, u, slopeLen * uvScale, 1.0f);
        }
        // Check winding: (a, phi0)->(a, phi1) is +dn/dphi, (a, phi0)->(b, phi0) is +ax.
        // (+dn/dphi) x (+ax) = +rad (OUTWARD CCW!).
        for (int i = 0; i < seg; i++) {
            unsigned a0 = base0 + i * 2;
            unsigned b0 = a0 + 1;
            unsigned a1 = a0 + 2;
            unsigned b1 = a0 + 3;
            tri(a0, a1, b1);
            tri(a0, b1, b0);
        }
        if (capA && r0 > 1e-5f) {
            unsigned ca = vert(a, -ax, 0.0f, 0.0f, 0.85f);
            unsigned sa = (unsigned)v.size();
            for (int i = 0; i <= seg; i++) {
                float phi = (i / (float)seg) * TAU;
                Vec3 rad = t * std::cos(phi) + bb * std::sin(phi);
                vert(a + rad * r0, -ax, std::cos(phi) * r0 * uvScale, std::sin(phi) * r0 * uvScale, 0.85f);
            }
            for (int i = 0; i < seg; i++) tri(ca, sa + i + 1, sa + i);
        }
        if (capB && r1 > 1e-5f) {
            unsigned cb = vert(b, ax, 0.0f, 0.0f, 1.0f);
            unsigned sb = (unsigned)v.size();
            for (int i = 0; i <= seg; i++) {
                float phi = (i / (float)seg) * TAU;
                Vec3 rad = t * std::cos(phi) + bb * std::sin(phi);
                vert(b + rad * r1, ax, std::cos(phi) * r1 * uvScale, std::sin(phi) * r1 * uvScale, 1.0f);
            }
            for (int i = 0; i < seg; i++) tri(cb, sb + i, sb + i + 1);
        }
    }

    void cylinder(const Vec3& a, const Vec3& b, float r, int seg = 12, bool caps = true) {
        cylinderTaper(a, b, r, r, seg, caps, caps);
    }

    void cone(const Vec3& base, const Vec3& tip, float r, int seg = 12, bool capBase = true) {
        cylinderTaper(base, tip, r, 0.0005f, seg, capBase, false);
    }

    // ---- Sphere / Ellipsoid (outward CCW guaranteed) ----
    void ellipsoid(const Vec3& c, const Vec3& rad, int seg = 14, int rings = 10) {
        unsigned b0 = (unsigned)v.size();
        for (int j = 0; j <= rings; j++) {
            float ph = (j / (float)rings) * PI;
            float sp = std::sin(ph), cp = std::cos(ph);
            for (int i = 0; i <= seg; i++) {
                float th = (i / (float)seg) * TAU;
                Vec3 u(sp * std::cos(th), cp, sp * std::sin(th));
                Vec3 p(c.x + u.x * rad.x, c.y + u.y * rad.y, c.z + u.z * rad.z);
                Vec3 n(u.x / std::max(rad.x, 1e-4f),
                       u.y / std::max(rad.y, 1e-4f),
                       u.z / std::max(rad.z, 1e-4f));
                float ao = lerpf(0.75f, 1.0f, cp * 0.5f + 0.5f);
                vert(p, n.normalized(), (i / (float)seg) * 2.0f * uvScale, (j / (float)rings) * uvScale, ao);
            }
        }
        // (dn/dth) x (dn/dph) = +sin(ph) * n -> (a0, a1, a2) & (a0, a2, a3) are OUTWARD CCW!
        for (int j = 0; j < rings; j++) {
            for (int i = 0; i < seg; i++) {
                unsigned a0 = b0 + j * (seg + 1) + i;
                unsigned a1 = a0 + 1;
                unsigned a2 = a0 + seg + 2;
                unsigned a3 = a0 + seg + 1;
                if (j > 0) tri(a0, a1, a2);
                if (j + 1 < rings) tri(a0, a2, a3);
            }
        }
    }

    void sphere(const Vec3& c, float r, int seg = 14, int rings = 10) {
        ellipsoid(c, {r, r, r}, seg, rings);
    }

    void capsule(const Vec3& a, const Vec3& b, float r, int seg = 10) {
        cylinder(a, b, r, seg, false);
        sphere(a, r, seg, 6);
        sphere(b, r, seg, 6);
    }

    // ---- Lathe (surface of revolution around arbitrary axis) ----
    // profile[k] = Vec2(radius, heightAlongAxis), ordered from bottom to top.
    void lathe(const Vec3& origin, const Vec3& axis, const std::vector<Vec2>& profile,
               int seg = 16, bool capBottom = false, bool capTop = false) {
        if (profile.size() < 2 || seg < 3) return;
        Vec3 ax = axis.normalized();
        Vec3 ref = (std::fabs(ax.y) < 0.9f) ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
        Vec3 t = ax.cross(ref).normalized();
        Vec3 bb = ax.cross(t).normalized(); // t x bb = ax

        int rings = (int)profile.size();
        std::vector<float> arcV(rings, 0.0f);
        for (int j = 1; j < rings; j++) {
            arcV[j] = arcV[j - 1] + (profile[j] - profile[j - 1]).len();
        }
        float avgR = 0.0f;
        for (const auto& pr : profile) avgR += pr.x;
        avgR /= (float)rings;
        float circ = std::max(TAU * avgR, 0.1f);

        unsigned base0 = (unsigned)v.size();
        for (int j = 0; j < rings; j++) {
            // Smooth slope tangent along profile
            Vec2 d = (j == 0) ? (profile[1] - profile[0])
                   : (j == rings - 1) ? (profile[rings - 1] - profile[rings - 2])
                   : (profile[j + 1] - profile[j - 1]);
            // Outward normal in (r, h) plane is (dh, -dr)
            Vec2 nh(d.y, -d.x);
            float nl = nh.len();
            if (nl > 1e-6f) nh = nh / nl; else nh = {1.0f, 0.0f};
            float ao = lerpf(0.78f, 1.0f, j / (float)(rings - 1));
            for (int i = 0; i <= seg; i++) {
                float phi = (i / (float)seg) * TAU;
                Vec3 rad = t * std::cos(phi) + bb * std::sin(phi);
                Vec3 p = origin + ax * profile[j].y + rad * profile[j].x;
                Vec3 n = (rad * nh.x + ax * nh.y).normalized();
                vert(p, n, (i / (float)seg) * circ * uvScale, arcV[j] * uvScale, ao);
            }
        }
        for (int j = 0; j < rings - 1; j++) {
            for (int i = 0; i < seg; i++) {
                unsigned a0 = base0 + j * (seg + 1) + i;
                unsigned a1 = a0 + 1;
                unsigned b0 = a0 + (seg + 1);
                unsigned b1 = b0 + 1;
                tri(a0, a1, b1);
                tri(a0, b1, b0);
            }
        }
        if (capBottom && profile.front().x > 1e-4f) {
            Vec3 pC = origin + ax * profile.front().y;
            unsigned ca = vert(pC, -ax, 0.0f, 0.0f, 0.78f);
            unsigned sa = (unsigned)v.size();
            float r = profile.front().x;
            for (int i = 0; i <= seg; i++) {
                float phi = (i / (float)seg) * TAU;
                Vec3 rad = t * std::cos(phi) + bb * std::sin(phi);
                vert(pC + rad * r, -ax, std::cos(phi) * r * uvScale, std::sin(phi) * r * uvScale, 0.78f);
            }
            for (int i = 0; i < seg; i++) tri(ca, sa + i + 1, sa + i);
        }
        if (capTop && profile.back().x > 1e-4f) {
            Vec3 pC = origin + ax * profile.back().y;
            unsigned cb = vert(pC, ax, 0.0f, 0.0f, 1.0f);
            unsigned sb = (unsigned)v.size();
            float r = profile.back().x;
            for (int i = 0; i <= seg; i++) {
                float phi = (i / (float)seg) * TAU;
                Vec3 rad = t * std::cos(phi) + bb * std::sin(phi);
                vert(pC + rad * r, ax, std::cos(phi) * r * uvScale, std::sin(phi) * r * uvScale, 1.0f);
            }
            for (int i = 0; i < seg; i++) tri(cb, sb + i, sb + i + 1);
        }
    }

    // ---- Bank / Wedge (exact true slope normal, world-scale UVs, closed sides & back) ----
    // org = center of foot line; dir = horizontal unit direction of ascent.
    void bank(const Vec3& org, const Vec3& dir, float width, float run, float rise,
              bool sideWalls = true, bool backWall = true) {
        Vec3 d = Vec3(dir.x, 0.0f, dir.z).normalized();
        if (d.len2() < 1e-6f) d = {1, 0, 0};
        Vec3 right = d.cross({0, 1, 0}).normalized(); // d x +Y = right
        float hw = width * 0.5f;

        Vec3 p0 = org - right * hw;
        Vec3 p1 = org + right * hw;
        Vec3 p2 = p1 + d * run + Vec3(0, rise, 0);
        Vec3 p3 = p0 + d * run + Vec3(0, rise, 0);

        Vec3 slopeDir = (d * run + Vec3(0, rise, 0)).normalized();
        Vec3 slopeN = right.cross(slopeDir).normalized(); // guaranteed upward & back toward -d
        if (slopeN.y < 0.0f) slopeN = -slopeN;

        float slopeLen = std::hypot(run, rise);
        quadUV(p0, p1, p2, p3, slopeN,
               {0.0f, 0.0f}, {width * uvScale, 0.0f},
               {width * uvScale, slopeLen * uvScale}, {0.0f, slopeLen * uvScale},
               0.76f, 0.76f, 1.0f, 1.0f);

        Vec3 b0 = p0 + d * run; // left back foot
        Vec3 b1 = p1 + d * run; // right back foot

        if (sideWalls) {
            // Left side triangle (-right): p0, p3, b0
            unsigned l0 = vert(p0, -right, 0.0f, 0.0f, 0.72f);
            unsigned l1 = vert(b0, -right, run * uvScale, 0.0f, 0.72f);
            unsigned l2 = vert(p3, -right, run * uvScale, rise * uvScale, 1.0f);
            triFacing(l0, l1, l2, -right);

            // Right side triangle (+right): p1, b1, p2
            unsigned r0 = vert(p1, right, 0.0f, 0.0f, 0.72f);
            unsigned r1 = vert(p2, right, run * uvScale, rise * uvScale, 1.0f);
            unsigned r2 = vert(b1, right, run * uvScale, 0.0f, 0.72f);
            triFacing(r0, r1, r2, right);
        }
        if (backWall) {
            quadUV(b1, b0, p3, p2, d,
                   {0.0f, 0.0f}, {width * uvScale, 0.0f},
                   {width * uvScale, rise * uvScale}, {0.0f, rise * uvScale},
                   0.72f, 0.72f, 1.0f, 1.0f);
        }
    }

    void wedge(const Vec3& org, const Vec3& dir, float width, float run, float rise) {
        bank(org, dir, width, run, rise, true, true);
    }

    // ---- Custom Curved Ramp Profile (matches HeightField analytics to <1mm!) ----
    // evalFn(u in [0,1]) -> pair<yRelativeToOrg, dydxAlongDir>
    void curvedRampProfile(const Vec3& org, const Vec3& dir, float width, float length, int segs,
                           const std::function<void(float u, float& outY, float& outSlope)>& evalFn,
                           bool sideWalls = true, bool frontWall = false, bool backWall = false,
                           float skirtBaseY = 0.0f) {
        if (segs < 2) segs = 2;
        Vec3 d = Vec3(dir.x, 0.0f, dir.z).normalized();
        Vec3 right = d.cross({0, 1, 0}).normalized();
        float hw = width * 0.5f;

        std::vector<Vec3> ptsL(segs + 1), ptsR(segs + 1), norms(segs + 1);
        std::vector<float> arcV(segs + 1, 0.0f), ys(segs + 1, 0.0f);

        for (int i = 0; i <= segs; i++) {
            float u = i / (float)segs;
            float yRel = 0.0f, slope = 0.0f;
            evalFn(u, yRel, slope);
            ys[i] = org.y + yRel;
            Vec3 center = org + d * (u * length) + Vec3(0.0f, yRel, 0.0f);
            ptsL[i] = center - right * hw;
            ptsR[i] = center + right * hw;
            // Tangent along +d is d + (0, slope, 0); normal = right x tangent = (-slope*d + (0,1,0))
            norms[i] = (Vec3(0.0f, 1.0f, 0.0f) - d * slope).normalized();
            if (i > 0) {
                arcV[i] = arcV[i - 1] + (ptsL[i] - ptsL[i - 1]).len();
            }
        }

        // Rideable curved surface with smooth shared per-vertex normals!
        unsigned base0 = (unsigned)v.size();
        for (int i = 0; i <= segs; i++) {
            float ao = lerpf(0.82f, 1.0f, smoothstep(0.0f, 0.6f, ys[i] - skirtBaseY));
            vert(ptsL[i], norms[i], 0.0f, arcV[i] * uvScale, ao);
            vert(ptsR[i], norms[i], width * uvScale, arcV[i] * uvScale, ao);
        }
        for (int i = 0; i < segs; i++) {
            unsigned l0 = base0 + i * 2;
            unsigned r0 = l0 + 1;
            unsigned l1 = l0 + 2;
            unsigned r1 = l0 + 3;
            Vec3 nAvg = (norms[i] + norms[i + 1]).normalized();
            triFacing(l0, r0, r1, nAvg);
            triFacing(l0, r1, l1, nAvg);
        }

        // Solid vertical side skirts down to skirtBaseY
        if (sideWalls) {
            for (int i = 0; i < segs; i++) {
                float x0 = (i / (float)segs) * length;
                float x1 = ((i + 1) / (float)segs) * length;
                Vec3 bl0(ptsL[i].x, skirtBaseY, ptsL[i].z);
                Vec3 bl1(ptsL[i + 1].x, skirtBaseY, ptsL[i + 1].z);
                if (ptsL[i].y > skirtBaseY + 1e-4f || ptsL[i + 1].y > skirtBaseY + 1e-4f) {
                    quadUV(bl0, bl1, ptsL[i + 1], ptsL[i], -right,
                           {x0 * uvScale, 0.0f}, {x1 * uvScale, 0.0f},
                           {x1 * uvScale, (ptsL[i + 1].y - skirtBaseY) * uvScale},
                           {x0 * uvScale, (ptsL[i].y - skirtBaseY) * uvScale},
                           0.70f, 0.70f, 0.96f, 0.96f);
                }
                Vec3 br0(ptsR[i].x, skirtBaseY, ptsR[i].z);
                Vec3 br1(ptsR[i + 1].x, skirtBaseY, ptsR[i + 1].z);
                if (ptsR[i].y > skirtBaseY + 1e-4f || ptsR[i + 1].y > skirtBaseY + 1e-4f) {
                    quadUV(br1, br0, ptsR[i], ptsR[i + 1], right,
                           {x1 * uvScale, 0.0f}, {x0 * uvScale, 0.0f},
                           {x0 * uvScale, (ptsR[i].y - skirtBaseY) * uvScale},
                           {x1 * uvScale, (ptsR[i + 1].y - skirtBaseY) * uvScale},
                           0.70f, 0.70f, 0.96f, 0.96f);
                }
            }
        }
        if (frontWall && ptsL.front().y > skirtBaseY + 0.01f) {
            Vec3 fl(ptsL.front().x, skirtBaseY, ptsL.front().z);
            Vec3 fr(ptsR.front().x, skirtBaseY, ptsR.front().z);
            float fh = ptsL.front().y - skirtBaseY;
            quadUV(fl, fr, ptsR.front(), ptsL.front(), -d,
                   {0, 0}, {width * uvScale, 0}, {width * uvScale, fh * uvScale}, {0, fh * uvScale},
                   0.70f, 0.70f, 0.95f, 0.95f);
        }
        if (backWall && ptsL.back().y > skirtBaseY + 0.01f) {
            Vec3 bl(ptsL.back().x, skirtBaseY, ptsL.back().z);
            Vec3 br(ptsR.back().x, skirtBaseY, ptsR.back().z);
            float bh = ptsL.back().y - skirtBaseY;
            quadUV(br, bl, ptsL.back(), ptsR.back(), d,
                   {0, 0}, {width * uvScale, 0}, {width * uvScale, bh * uvScale}, {0, bh * uvScale},
                   0.70f, 0.70f, 0.95f, 0.95f);
        }
    }

    // ---- Smooth Quarter-Pipe Transition (analytic curve, smooth vertex normals, closed sides/deck) ----
    // Uses the exact same finite-slope circular profile as World::HeightField!
    void quarterPipe(const Vec3& org, const Vec3& dir, float width, float run, float height,
                     int segs = 18, float k = 0.968f, float deckDepth = 1.4f,
                     bool addSides = true, bool addBack = true) {
        Vec3 d = Vec3(dir.x, 0.0f, dir.z).normalized();
        Vec3 right = d.cross({0, 1, 0}).normalized();
        float denom = 1.0f - std::sqrt(1.0f - k * k);

        curvedRampProfile(org, d, width, run, segs,
            [&](float u, float& outY, float& outSlope) {
                float s = k * u;
                float rt = std::sqrt(std::max(1e-5f, 1.0f - s * s));
                outY = height * (1.0f - rt) / denom;
                float dydu = height * (k * s / rt) / denom;
                outSlope = dydu / std::max(run, 0.1f);
            },
            addSides, false, (deckDepth <= 0.01f && addBack), org.y);

        if (deckDepth > 0.01f) {
            float hw = width * 0.5f;
            Vec3 lipC = org + d * run + Vec3(0, height, 0);
            Vec3 p0 = lipC - right * hw;
            Vec3 p1 = lipC + right * hw;
            Vec3 p2 = p1 + d * deckDepth;
            Vec3 p3 = p0 + d * deckDepth;
            quadUV(p0, p1, p2, p3, {0, 1, 0},
                   {0, 0}, {width * uvScale, 0},
                   {width * uvScale, deckDepth * uvScale}, {0, deckDepth * uvScale},
                   1.0f, 1.0f, 1.0f, 1.0f);
            if (addSides) {
                Vec3 fl0(p0.x, org.y, p0.z), fl1(p3.x, org.y, p3.z);
                quadUV(fl0, fl1, p3, p0, -right,
                       {0, 0}, {deckDepth * uvScale, 0},
                       {deckDepth * uvScale, height * uvScale}, {0, height * uvScale},
                       0.70f, 0.70f, 0.96f, 0.96f);
                Vec3 fr0(p1.x, org.y, p1.z), fr1(p2.x, org.y, p2.z);
                quadUV(fr1, fr0, p1, p2, right,
                       {0, 0}, {deckDepth * uvScale, 0},
                       {deckDepth * uvScale, height * uvScale}, {0, height * uvScale},
                       0.70f, 0.70f, 0.96f, 0.96f);
            }
            if (addBack) {
                Vec3 bl(p3.x, org.y, p3.z), br(p2.x, org.y, p2.z);
                quadUV(br, bl, p3, p2, d,
                       {0, 0}, {width * uvScale, 0},
                       {width * uvScale, height * uvScale}, {0, height * uvScale},
                       0.70f, 0.70f, 0.96f, 0.96f);
            }
        }
    }

    // ---- Curved Kidney / Clover Flow Bowl ----
    // Separates concrete basin/bottom vs upper blue pool-tile band cleanly with zero z-fighting!
    // Optional [thetaStart, thetaEnd] leaves an open roll-in channel arc between connected pools.
    void curvedBowl(const Vec3& center,
                    const std::function<float(float theta)>& rimR,
                    const std::function<float(float theta)>& rimRDeriv,
                    float depth, float transW, float k,
                    int segA, int segR,
                    float uStart, float uEnd, bool includeBottom,
                    float thetaStart = 0.0f, float thetaEnd = TAU) {
        if (segA < 3 || segR < 1) return;
        float denom = 1.0f - std::sqrt(1.0f - k * k);
        std::vector<float> arcS(segA + 1, 0.0f);
        for (int i = 1; i <= segA; i++) {
            float a0 = lerpf(thetaStart, thetaEnd, (i - 1) / (float)segA);
            float a1 = lerpf(thetaStart, thetaEnd, i / (float)segA);
            float r0 = rimR(a0), r1 = rimR(a1);
            Vec2 p0(std::cos(a0) * r0, std::sin(a0) * r0);
            Vec2 p1(std::cos(a1) * r1, std::sin(a1) * r1);
            arcS[i] = arcS[i - 1] + (p1 - p0).len();
        }

        unsigned base0 = (unsigned)v.size();
        for (int j = 0; j <= segR; j++) {
            float u = lerpf(uStart, uEnd, j / (float)segR);
            float s = k * u;
            float rt = std::sqrt(std::max(1e-5f, 1.0f - s * s));
            float y = -depth + depth * (1.0f - rt) / denom;
            float dydu = depth * (k * s / rt) / denom;
            float ao = lerpf(0.78f, 1.0f, smoothstep(0.0f, 0.85f, u));
            for (int i = 0; i <= segA; i++) {
                float a = lerpf(thetaStart, thetaEnd, i / (float)segA);
                float ca = std::cos(a), sa = std::sin(a);
                float R = rimR(a);
                float Rp = rimRDeriv(a);
                float rFlat = std::max(0.5f, R - transW);
                float r = rFlat + u * transW;
                Vec3 p = center + Vec3(ca * r, y, sa * r);

                float dfdr = dydu / transW;
                float dfdth = -dydu * Rp / (transW * std::max(r, 0.5f));
                float dydx = dfdr * ca - dfdth * sa;
                float dydz = dfdr * sa + dfdth * ca;
                Vec3 n = Vec3(-dydx, 1.0f, -dydz).normalized();

                float uTex = arcS[i] * uvScale;
                float vTex = (u - uStart) * (transW + depth * 0.5f) * uvScale;
                vert(p, n, uTex, vTex, ao);
            }
        }
        for (int j = 0; j < segR; j++) {
            for (int i = 0; i < segA; i++) {
                unsigned a0 = base0 + j * (segA + 1) + i;
                unsigned a1 = a0 + 1;
                unsigned b0 = a0 + (segA + 1);
                unsigned b1 = b0 + 1;
                Vec3 nRef = (v[a0].norm + v[b1].norm).normalized();
                triFacing(a0, b1, a1, nRef);
                triFacing(a0, b0, b1, nRef);
            }
        }

        if (includeBottom) {
            // Always emit full 360-degree watertight flat basin floor so connected bowls never show gaps!
            unsigned cb = vert(center + Vec3(0, -depth, 0), {0, 1, 0},
                               center.x * uvScale, -center.z * uvScale, 0.82f);
            unsigned rb = (unsigned)v.size();
            for (int i = 0; i <= segA; i++) {
                float a = (i / (float)segA) * TAU;
                float rFlat = std::max(0.5f, rimR(a) - transW);
                Vec3 p = center + Vec3(std::cos(a) * rFlat, -depth, std::sin(a) * rFlat);
                vert(p, {0, 1, 0}, p.x * uvScale, -p.z * uvScale, 0.78f);
            }
            for (int i = 0; i < segA; i++) {
                triFacing(cb, rb + i, rb + i + 1, {0, 1, 0});
            }
        }
    }

    // ---- Cylindrical Grind Rail + Vertical Stanchions + Bolted Baseplate Flanges ----
    void tubeRail(const Vec3& a, const Vec3& b, float radius = 0.042f,
                  float footYA = 0.0f, float footYB = 0.0f,
                  int midStanchions = 1, int seg = 12,
                  bool endStanchionA = true, bool endStanchionB = true) {
        cylinder(a, b, radius, seg, true);
        // Rounded end caps
        sphere(a, radius * 1.02f, seg, 6);
        sphere(b, radius * 1.02f, seg, 6);

        auto addPost = [&](const Vec3& top, float footY) {
            if (top.y <= footY + 0.04f) return;
            Vec3 foot(top.x, footY, top.z);
            cylinder(foot, top, radius * 0.72f, std::max(8, seg - 2), false);
            // Bolted rectangular baseplate flange
            bevelBox({foot.x, footY + 0.014f, foot.z}, {0.11f, 0.014f, 0.11f}, 0.005f, false, 0.70f);
            // 4 corner anchor bolts
            for (float bx : {-0.075f, 0.075f})
            for (float bz : {-0.075f, 0.075f}) {
                cylinder({foot.x + bx, footY + 0.025f, foot.z + bz},
                         {foot.x + bx, footY + 0.042f, foot.z + bz}, 0.010f, 6, true);
            }
        };

        Vec3 dir = (b - a);
        float len = dir.len();
        Vec3 uDir = len > 1e-4f ? dir / len : Vec3(1, 0, 0);
        if (endStanchionA) addPost(a + uDir * std::min(0.18f, len * 0.15f), footYA);
        if (endStanchionB) addPost(b - uDir * std::min(0.18f, len * 0.15f), footYB);
        for (int i = 1; i <= midStanchions; i++) {
            float t = i / (float)(midStanchions + 1);
            Vec3 p = a.lerp(b, t);
            float fy = lerpf(footYA, footYB, t);
            addPost(p, fy);
        }
    }

    // ---- Architectural Staircase (individual beveled treads, recessed risers, side stringers) ----
    // org = center of TOP edge at topY; descends along dir (+dir moves downhill!).
    void staircase(const Vec3& topOrg, const Vec3& dir, float width,
                   int numSteps, float stepRise, float stepRun,
                   bool addStringers = true, float baseY = 0.0f) {
        Vec3 d = Vec3(dir.x, 0.0f, dir.z).normalized();
        Vec3 right = d.cross({0, 1, 0}).normalized();
        float totalRise = numSteps * stepRise;

        // Solid body steps + overhanging beveled tread nosing on every step
        for (int i = 0; i < numSteps; i++) {
            float stepTopY = topOrg.y - (i + 1) * stepRise;
            if (stepTopY < baseY + 0.01f) stepTopY = baseY + 0.01f;
            float zStart = i * stepRun;
            float zCenter = zStart + stepRun * 0.5f;
            float bodyH = stepTopY - baseY;

            // Main step riser block (slightly recessed back from nosing)
            Vec3 cBody = topOrg + d * zCenter;
            cBody.y = baseY + bodyH * 0.5f;
            orientedBox(cBody, right, {0, 1, 0}, d,
                        {width * 0.5f, bodyH * 0.5f, stepRun * 0.5f}, false, 0.72f);

            // Crisp beveled concrete tread slab with subtle 2.5cm nosing overhang
            float treadH = std::min(0.055f, stepRise * 0.36f);
            Vec3 cTread = topOrg + d * (zCenter + 0.012f);
            cTread.y = stepTopY - treadH * 0.5f + 0.004f;
            // Use bevelBox if axis-aligned, else orientedBox
            if (std::fabs(d.z) > 0.999f) {
                bevelBox(cTread, {width * 0.5f, treadH * 0.5f, stepRun * 0.5f + 0.015f},
                         0.016f, false, 0.80f);
            } else if (std::fabs(d.x) > 0.999f) {
                bevelBox(cTread, {stepRun * 0.5f + 0.015f, treadH * 0.5f, width * 0.5f},
                         0.016f, false, 0.80f);
            } else {
                orientedBox(cTread, right, {0, 1, 0}, d,
                            {width * 0.5f, treadH * 0.5f, stepRun * 0.5f + 0.015f}, false, 0.80f);
            }
        }

        // Angled concrete side stringers
        if (addStringers) {
            float totalRun = numSteps * stepRun;
            float sw = 0.14f;
            for (float sideSign : {-1.0f, 1.0f}) {
                Vec3 foot = topOrg + d * totalRun + right * (sideSign * (width * 0.5f + sw * 0.5f));
                foot.y = baseY;
                bank(foot, -d, sw, totalRun, totalRise, true, true);
            }
        }
    }

    // ---- Steel Lattice Truss Column (Super Ultra Mega Park scaffolding & light towers) ----
    void trussColumn(const Vec3& baseCenter, float height, float widthX, float depthZ,
                     int bays, float chordR = 0.085f, float braceR = 0.045f) {
        if (bays < 1) bays = 1;
        float hx = widthX * 0.5f;
        float hz = depthZ * 0.5f;
        Vec3 corners[4] = {
            {-hx, 0, -hz}, { hx, 0, -hz},
            { hx, 0,  hz}, {-hx, 0,  hz}
        };
        // 4 vertical corner chords + concrete/steel base plates
        for (int k = 0; k < 4; k++) {
            Vec3 p0 = baseCenter + corners[k];
            Vec3 p1 = p0 + Vec3(0, height, 0);
            cylinder(p0, p1, chordR, 8, true);
            bevelBox({p0.x, p0.y + 0.05f, p0.z}, {chordR * 2.1f, 0.05f, chordR * 2.1f}, 0.012f, false, 0.68f);
        }
        // Horizontal bay rings & diagonal X-braces
        float bayH = height / (float)bays;
        for (int b = 0; b <= bays; b++) {
            float y = baseCenter.y + b * bayH;
            for (int k = 0; k < 4; k++) {
                Vec3 a = baseCenter + corners[k]; a.y = y;
                Vec3 c = baseCenter + corners[(k + 1) % 4]; c.y = y;
                if (b > 0) cylinder(a, c, braceR * 1.1f, 6, false);
                if (b < bays) {
                    Vec3 aUp = a + Vec3(0, bayH, 0);
                    Vec3 cUp = c + Vec3(0, bayH, 0);
                    if ((b + k) % 2 == 0) cylinder(a, cUp, braceR, 6, false);
                    else                  cylinder(c, aUp, braceR, 6, false);
                }
            }
        }
    }

    // ---- Horizontal / Angled Steel Truss Span (Mega Gap Gantry & Ramp Support Beams) ----
    void trussSpan(const Vec3& a, const Vec3& b, float width, float height,
                   int bays, float chordR = 0.075f, float braceR = 0.040f) {
        Vec3 diff = b - a;
        float len = diff.len();
        if (len < 0.1f || bays < 1) return;
        Vec3 fwd = diff / len;
        Vec3 up(0, 1, 0);
        Vec3 right = fwd.cross(up);
        if (right.len2() < 1e-4f) right = {1, 0, 0};
        else right = right.normalized();
        up = right.cross(fwd).normalized();

        float hw = width * 0.5f;
        float hh = height * 0.5f;
        Vec3 offs[4] = {
            -right * hw - up * hh,
             right * hw - up * hh,
             right * hw + up * hh,
            -right * hw + up * hh
        };
        for (int k = 0; k < 4; k++) {
            cylinder(a + offs[k], b + offs[k], chordR, 8, true);
        }
        for (int i = 0; i <= bays; i++) {
            float t0 = i / (float)bays;
            Vec3 c0 = a.lerp(b, t0);
            for (int k = 0; k < 4; k++) {
                cylinder(c0 + offs[k], c0 + offs[(k + 1) % 4], braceR, 6, false);
            }
            if (i < bays) {
                float t1 = (i + 1) / (float)bays;
                Vec3 c1 = a.lerp(b, t1);
                for (int k = 0; k < 4; k++) {
                    int kn = (k + 1) % 4;
                    if ((i + k) % 2 == 0) cylinder(c0 + offs[k], c1 + offs[kn], braceR, 6, false);
                    else                  cylinder(c0 + offs[kn], c1 + offs[k], braceR, 6, false);
                }
            }
        }
    }

    // ---- Vertical Extruded Polygon Prism (CCW 2D XZ polygon) ----
    void prism(const std::vector<Vec2>& poly, float y0, float y1, bool bottomFace = false) {
        if (poly.size() < 3) return;
        // Check 2D signed area in XZ: positive area in (x, z) -> check outward normal
        float area2 = 0.0f;
        for (size_t i = 0; i < poly.size(); i++) {
            const Vec2& p = poly[i];
            const Vec2& q = poly[(i + 1) % poly.size()];
            area2 += p.x * q.y - q.x * p.y;
        }
        // Top fan (+Y)
        unsigned b0 = (unsigned)v.size();
        for (const auto& p : poly) {
            vert({p.x, y1, p.y}, {0, 1, 0}, p.x * uvScale, -p.y * uvScale, 1.0f);
        }
        for (size_t i = 1; i + 1 < poly.size(); i++) {
            triFacing(b0, b0 + (unsigned)i, b0 + (unsigned)i + 1, {0, 1, 0});
        }
        // Bottom fan (-Y)
        if (bottomFace) {
            unsigned b1 = (unsigned)v.size();
            for (const auto& p : poly) {
                vert({p.x, y0, p.y}, {0, -1, 0}, p.x * uvScale, p.y * uvScale, 0.72f);
            }
            for (size_t i = 1; i + 1 < poly.size(); i++) {
                triFacing(b1, b1 + (unsigned)i, b1 + (unsigned)i + 1, {0, -1, 0});
            }
        }
        // Side quads
        float h = y1 - y0;
        float distAcc = 0.0f;
        for (size_t i = 0; i < poly.size(); i++) {
            Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
            float segL = (b - a).len();
            // Outward normal depends on polygon winding sign
            Vec3 n = (area2 >= 0.0f)
                   ? Vec3(b.y - a.y, 0.0f, -(b.x - a.x)).normalized()
                   : Vec3(-(b.y - a.y), 0.0f, b.x - a.x).normalized();
            Vec3 p0(a.x, y0, a.y), p1(b.x, y0, b.y), p2(b.x, y1, b.y), p3(a.x, y1, a.y);
            quadUV(p0, p1, p2, p3, n,
                   {distAcc * uvScale, 0.0f}, {(distAcc + segL) * uvScale, 0.0f},
                   {(distAcc + segL) * uvScale, h * uvScale}, {distAcc * uvScale, h * uvScale},
                   0.72f, 0.72f, 1.0f, 1.0f);
            distAcc += segL;
        }
    }

    // ---- Seamless Welded Pool Coping Collar + Welded Chrome Coping Pipe (ZERO Gaps!) ----
    // Sweeps a continuous 6-point beveled bullnose stone collar along R(theta) with shared
    // vertices at every polar station (zero wedge cracks on convex OR concave lobes!).
    // When pipeMb != nullptr, also sweeps a continuous mitered 10-sided steel coping tube.
    // When outCopingPts != nullptr, appends pipe centerline stations for chained EDGE_COPING.
    void bowlCopingRing(const Vec3& center,
                        const std::function<float(float theta)>& rimR,
                        const std::function<float(float theta)>& rimRDeriv,
                        int segs,
                        MeshBuilder* pipeMb = nullptr,
                        float pipeRadius = 0.046f,
                        float collarWidth = 0.44f,
                        float collarHeight = 0.056f,
                        float thetaStart = 0.0f,
                        float thetaEnd = TAU,
                        bool closed = true,
                        std::vector<Vec3>* outCopingPts = nullptr) {
        if (segs < 3) return;
        std::vector<Vec3> rimP(segs + 1), tang(segs + 1), nOut(segs + 1);
        std::vector<float> arcS(segs + 1, 0.0f);

        for (int i = 0; i <= segs; i++) {
            float th = (closed && i == segs) ? thetaStart : lerpf(thetaStart, thetaEnd, i / (float)segs);
            float ca = std::cos(th), sa = std::sin(th);
            float R = rimR(th), Rp = rimRDeriv(th);
            rimP[i] = center + Vec3(ca * R, 0.0f, sa * R);
            Vec3 tRaw(Rp * ca - R * sa, 0.0f, Rp * sa + R * ca);
            tang[i] = (tRaw.len2() > 1e-8f) ? tRaw.normalized() : Vec3(-sa, 0.0f, ca);
            // Exact outward normal in XZ plane: cross(Up, T) = (T.z, 0, -T.x)
            nOut[i] = Vec3(tang[i].z, 0.0f, -tang[i].x).normalized();
            if (i > 0) {
                arcS[i] = arcS[i - 1] + (rimP[i] - rimP[i - 1]).len();
            }
        }

        // 6-vertex beveled bullnose pool coping cross-section: (outwardOffset, yOffset)
        // Starts tucked slightly below/inward of rim to seal 100% over MAT_POOL_TILE (u=1.0),
        // rises to rounded bullnose crest, spans flat top stone, and bevels cleanly into deck.
        const Vec2 prof[6] = {
            {-0.014f, -0.022f},
            { 0.006f,  0.032f},
            { 0.055f,  collarHeight},
            { std::max(0.10f, collarWidth - 0.035f), collarHeight},
            { collarWidth, std::max(0.010f, collarHeight - 0.026f)},
            { collarWidth + 0.012f, -0.006f}
        };
        const float profAO[6] = {0.78f, 0.92f, 1.00f, 1.00f, 0.92f, 0.74f};
        float profV[6] = {0.0f};
        for (int k = 1; k < 6; k++) profV[k] = profV[k - 1] + (prof[k] - prof[k - 1]).len();

        // Emit 5 welded quad strips (one per profile facet) with crisp facet normals & shared ring seams
        for (int k = 0; k < 5; k++) {
            Vec2 dp = prof[k + 1] - prof[k];
            // Outward 2D normal in (nOut, Up) plane: (-dy, +do)
            Vec2 fn = Vec2(-dp.y, dp.x).normalized();
            unsigned base0 = (unsigned)v.size();
            for (int i = 0; i <= segs; i++) {
                Vec3 n3 = (nOut[i] * fn.x + Vec3(0.0f, fn.y, 0.0f)).normalized();
                Vec3 pA = rimP[i] + nOut[i] * prof[k].x     + Vec3(0.0f, prof[k].y,     0.0f);
                Vec3 pB = rimP[i] + nOut[i] * prof[k + 1].x + Vec3(0.0f, prof[k + 1].y, 0.0f);
                vert(pA, n3, arcS[i] * uvScale, profV[k] * uvScale,     profAO[k]);
                vert(pB, n3, arcS[i] * uvScale, profV[k + 1] * uvScale, profAO[k + 1]);
            }
            for (int i = 0; i < segs; i++) {
                unsigned a0 = base0 + i * 2;
                unsigned b0 = a0 + 1;
                unsigned a1 = a0 + 2;
                unsigned b1 = a0 + 3;
                Vec3 nRef = (v[a0].norm + v[b1].norm).normalized();
                triFacing(a0, a1, b1, nRef);
                triFacing(a0, b1, b0, nRef);
            }
        }

        // Clean stone end-caps when coping arc opens into a connecting bowl channel
        if (!closed) {
            for (int endIdx = 0; endIdx < 2; endIdx++) {
                int st = (endIdx == 0) ? 0 : segs;
                Vec3 en = (endIdx == 0) ? -tang[st] : tang[st];
                Vec3 cPt = rimP[st] + nOut[st] * (collarWidth * 0.45f) + Vec3(0.0f, collarHeight * 0.35f, 0.0f);
                unsigned ci = vert(cPt, en, 0.0f, 0.0f, 0.90f);
                unsigned r0 = (unsigned)v.size();
                for (int k = 0; k < 6; k++) {
                    Vec3 pt = rimP[st] + nOut[st] * prof[k].x + Vec3(0.0f, prof[k].y, 0.0f);
                    vert(pt, en, prof[k].x * uvScale, prof[k].y * uvScale, profAO[k]);
                }
                for (int k = 0; k < 5; k++) triFacing(ci, r0 + k, r0 + k + 1, en);
                triFacing(ci, r0 + 5, r0, en);
            }
        }

        // Collect pipe centerline & emit welded continuous steel coping tube
        std::vector<Vec3> pipeC(segs + 1);
        for (int i = 0; i <= segs; i++) {
            pipeC[i] = rimP[i] + nOut[i] * 0.008f + Vec3(0.0f, pipeRadius + 0.006f, 0.0f);
        }
        if (outCopingPts) {
            int emitN = closed ? segs : (segs + 1);
            outCopingPts->reserve(outCopingPts->size() + (size_t)emitN);
            for (int i = 0; i < emitN; i++) outCopingPts->push_back(pipeC[i]);
        }

        if (pipeMb && pipeRadius > 1e-4f) {
            const int pSeg = 10;
            const float circ = TAU * pipeRadius;
            unsigned baseP = (unsigned)pipeMb->v.size();
            for (int i = 0; i <= segs; i++) {
                for (int j = 0; j <= pSeg; j++) {
                    float phi = (j / (float)pSeg) * TAU;
                    Vec3 rad = nOut[i] * std::cos(phi) + Vec3(0.0f, std::sin(phi), 0.0f);
                    Vec3 pt = pipeC[i] + rad * pipeRadius;
                    float ao = lerpf(0.82f, 1.0f, std::sin(phi) * 0.5f + 0.5f);
                    pipeMb->vert(pt, rad, arcS[i] * pipeMb->uvScale,
                                 (j / (float)pSeg) * circ * pipeMb->uvScale, ao);
                }
            }
            for (int i = 0; i < segs; i++) {
                for (int j = 0; j < pSeg; j++) {
                    unsigned a0 = baseP + i * (pSeg + 1) + j;
                    unsigned a1 = a0 + 1;
                    unsigned b0 = a0 + (pSeg + 1);
                    unsigned b1 = b0 + 1;
                    Vec3 nRef = (pipeMb->v[a0].norm + pipeMb->v[b1].norm).normalized();
                    pipeMb->triFacing(a0, b1, a1, nRef);
                    pipeMb->triFacing(a0, b0, b1, nRef);
                }
            }
            if (!closed) {
                pipeMb->sphere(pipeC.front(), pipeRadius * 1.01f, 8, 6);
                pipeMb->sphere(pipeC.back(),  pipeRadius * 1.01f, 8, 6);
            }
        }
    }

    // ---- Continuous Banked Highway & Sloped Concrete Drainage Ditch Ribbon ----
    // Shares exact evalRibbonCrossSection() math with SplineRibbon physics (<1mm match!).
    // Supports banked asphalt highways (wallWidth == 0) and curved concrete ditches (wallWidth > 0).
    void splineRibbonMesh(const std::vector<SplineRibbonNode>& nodes,
                          int wallSegs = 8,
                          bool addSkirt = true,
                          float skirtBaseY = 0.0f,
                          float skirtFlare = 0.0f,
                          MeshBuilder* skirtMb = nullptr,
                          bool capEnds = false) {
        const int nNodes = (int)nodes.size();
        if (nNodes < 2) return;

        bool hasWalls = false, hasDeck = false;
        for (const auto& nd : nodes) {
            if (nd.wallWidth > 1e-3f) hasWalls = true;
            if (nd.deckWidth > 1e-3f) hasDeck = true;
        }
        int ws = hasWalls ? std::max(3, wallSegs) : 0;
        int floorSegs = hasWalls ? 4 : 6;

        // Build consistent normalized cross-section columns:
        // Zone code: 0=leftDeck, 1=leftWall, 2=floor, 3=rightWall, 4=rightDeck
        struct ColSpec { int zone; float frac; };
        std::vector<ColSpec> cols;
        if (hasDeck)  { cols.push_back({0, 1.0f}); }
        if (hasWalls) {
            for (int k = ws; k >= 1; k--) cols.push_back({1, k / (float)ws});
        } else if (hasDeck) {
            cols.push_back({2, -1.0f});
        }
        for (int k = 0; k <= floorSegs; k++) {
            float f = lerpf(-1.0f, 1.0f, k / (float)floorSegs);
            if (!cols.empty() && cols.back().zone == 2 && std::fabs(cols.back().frac - f) < 1e-4f) continue;
            cols.push_back({2, f});
        }
        if (hasWalls) {
            for (int k = 1; k <= ws; k++) cols.push_back({3, k / (float)ws});
        }
        if (hasDeck)  { cols.push_back({4, 1.0f}); }
        const int nCols = (int)cols.size();

        auto colToLat = [&](const SplineRibbonNode& nd, const ColSpec& c) -> float {
            switch (c.zone) {
            case 0: return -(nd.halfWidth + nd.wallWidth + nd.deckWidth * c.frac);
            case 1: return -(nd.halfWidth + nd.wallWidth * c.frac);
            case 2: return nd.halfWidth * c.frac;
            case 3: return  (nd.halfWidth + nd.wallWidth * c.frac);
            case 4: return  (nd.halfWidth + nd.wallWidth + nd.deckWidth * c.frac);
            }
            return 0.0f;
        };

        // Compute smooth horizontal frames (T_horiz, R_horiz) and longitudinal arc/slope
        std::vector<Vec3> tangH(nNodes), rightH(nNodes);
        std::vector<float> spineS(nNodes, 0.0f), dyds(nNodes, 0.0f);
        for (int i = 0; i < nNodes; i++) {
            int i0 = std::max(0, i - 1);
            int i1 = std::min(nNodes - 1, i + 1);
            Vec3 dp = nodes[i1].pos - nodes[i0].pos;
            float hLen = std::hypot(dp.x, dp.z);
            if (hLen < 1e-5f) {
                tangH[i] = (i > 0) ? tangH[i - 1] : Vec3(1.0f, 0.0f, 0.0f);
                dyds[i] = 0.0f;
            } else {
                tangH[i] = Vec3(dp.x / hLen, 0.0f, dp.z / hLen);
                dyds[i] = dp.y / hLen;
            }
            // Right-handed: cross(fwd, +Y) = (-fz, 0, fx)
            rightH[i] = Vec3(-tangH[i].z, 0.0f, tangH[i].x).normalized();
            if (i > 0) {
                spineS[i] = spineS[i - 1] + (nodes[i].pos - nodes[i - 1].pos).len();
            }
        }

        // Emit continuous rideable surface grid with exact analytic normals!
        std::vector<Vec3> leftEdge(nNodes), rightEdge(nNodes);
        unsigned base0 = (unsigned)v.size();
        for (int i = 0; i < nNodes; i++) {
            const auto& nd = nodes[i];
            Vec3 dPds = tangH[i] + Vec3(0.0f, dyds[i], 0.0f);
            float uAcc = 0.0f;
            Vec3 prevPt{};
            for (int c = 0; c < nCols; c++) {
                float lat = colToLat(nd, cols[c]);
                float yRel = 0.0f, dydLat = 0.0f;
                bool onW = false;
                evalRibbonCrossSection(nd, lat, yRel, dydLat, onW);
                Vec3 pt = nd.pos + rightH[i] * lat + Vec3(0.0f, yRel, 0.0f);
                if (c > 0) uAcc += (pt - prevPt).len();
                prevPt = pt;

                Vec3 dPdLat = rightH[i] + Vec3(0.0f, dydLat, 0.0f);
                Vec3 n = dPdLat.cross(dPds).normalized();
                if (n.y < 0.0f) n = -n;

                float ao = hasWalls ? (cols[c].zone == 2 ? 0.84f : (cols[c].zone == 1 || cols[c].zone == 3 ? lerpf(0.84f, 1.0f, cols[c].frac) : 0.96f))
                                    : 0.96f;
                vert(pt, n, uAcc * uvScale, spineS[i] * uvScale, ao);
                if (c == 0) leftEdge[i] = pt;
                if (c == nCols - 1) rightEdge[i] = pt;
            }
        }

        for (int i = 0; i < nNodes - 1; i++) {
            for (int c = 0; c < nCols - 1; c++) {
                unsigned a0 = base0 + i * nCols + c;
                unsigned a1 = a0 + 1;
                unsigned b0 = a0 + nCols;
                unsigned b1 = b0 + 1;
                Vec3 nRef = (v[a0].norm + v[b1].norm).normalized();
                triFacing(a0, a1, b1, nRef);
                triFacing(a0, b1, b0, nRef);
            }
        }

        // Solid side skirts / hillside embankments down to skirtBaseY
        if (addSkirt) {
            MeshBuilder& sk = skirtMb ? *skirtMb : *this;
            for (int side = 0; side < 2; side++) {
                float sgn = (side == 0) ? -1.0f : 1.0f;
                const auto& topEdge = (side == 0) ? leftEdge : rightEdge;
                for (int i = 0; i < nNodes - 1; i++) {
                    Vec3 t0 = topEdge[i], t1 = topEdge[i + 1];
                    float h0 = std::max(0.0f, t0.y - skirtBaseY);
                    float h1 = std::max(0.0f, t1.y - skirtBaseY);
                    if (h0 < 0.02f && h1 < 0.02f) continue;
                    float f0 = skirtFlare * (h0 / std::max(4.0f, h0 + 2.0f));
                    float f1 = skirtFlare * (h1 / std::max(4.0f, h1 + 2.0f));
                    Vec3 b0 = Vec3(t0.x, skirtBaseY, t0.z) + rightH[i]     * (sgn * (skirtFlare > 0.01f ? f0 + skirtFlare * 0.35f : 0.0f));
                    Vec3 b1 = Vec3(t1.x, skirtBaseY, t1.z) + rightH[i + 1] * (sgn * (skirtFlare > 0.01f ? f1 + skirtFlare * 0.35f : 0.0f));
                    Vec3 outN = ((t0 - b0).cross(b1 - b0));
                    if (outN.dot(rightH[i] * sgn) < 0.0f) outN = -outN;
                    outN = outN.len2() > 1e-6f ? outN.normalized() : (rightH[i] * sgn);
                    float u0 = spineS[i] * sk.uvScale;
                    float u1 = spineS[i + 1] * sk.uvScale;
                    sk.quadUV(b0, b1, t1, t0, outN,
                              {u0, 0.0f}, {u1, 0.0f},
                              {u1, h1 * sk.uvScale}, {u0, h0 * sk.uvScale},
                              0.68f, 0.68f, 0.96f, 0.96f);
                }
            }
        }

        // Optional start & end vertical retaining skirts
        if (capEnds) {
            MeshBuilder& sk = skirtMb ? *skirtMb : *this;
            for (int endIdx = 0; endIdx < 2; endIdx++) {
                int i = (endIdx == 0) ? 0 : (nNodes - 1);
                Vec3 en = (endIdx == 0) ? -tangH[i] : tangH[i];
                for (int c = 0; c < nCols - 1; c++) {
                    Vec3 p0 = v[base0 + i * nCols + c].pos;
                    Vec3 p1 = v[base0 + i * nCols + c + 1].pos;
                    if (p0.y <= skirtBaseY + 0.02f && p1.y <= skirtBaseY + 0.02f) continue;
                    Vec3 b0(p0.x, skirtBaseY, p0.z), b1(p1.x, skirtBaseY, p1.z);
                    sk.quad(b0, b1, p1, p0, en, -1.0f, -1.0f, 0.70f, 0.70f, 0.95f, 0.95f);
                }
            }
        }
    }

    // ---- Giant Skateable Precast Concrete Culvert Pipe (Industrial Quarry!) ----
    // Interior circular arc matches HF_CULVERT_X / HF_CULVERT_Z identically (k = sin(arcHalfRad))!
    // startCenter = centerline of the BOTTOM interior trough at start of pipe (y = bottomY).
    void culvertPipe(const Vec3& startBottom, const Vec3& dir,
                     float length, float innerR, float wallThick = 0.45f,
                     float arcHalfDeg = 76.0f, int segArc = 22, int segLen = 8,
                     bool addCollarRings = true, float groundY = 0.0f) {
        if (length < 0.2f || innerR < 0.4f || segArc < 4 || segLen < 1) return;
        Vec3 d = Vec3(dir.x, 0.0f, dir.z).normalized();
        if (d.len2() < 1e-6f) d = {1.0f, 0.0f, 0.0f};
        Vec3 right = d.cross({0.0f, 1.0f, 0.0f}).normalized();
        Vec3 axisStart = startBottom + Vec3(0.0f, innerR, 0.0f);

        float halfRad = clampf(arcHalfDeg, 20.0f, 180.0f) * DEG2RAD;
        bool fullTube = (arcHalfDeg >= 179.0f);
        float outerR = innerR + std::max(0.08f, wallThick);

        auto radDir = [&](float phi) -> Vec3 {
            return right * std::sin(phi) + Vec3(0.0f, -std::cos(phi), 0.0f);
        };

        // 1) Smooth skateable circular interior surface (normals point INWARD toward pipe axis!)
        unsigned baseIn = (unsigned)v.size();
        for (int j = 0; j <= segLen; j++) {
            float s = (j / (float)segLen) * length;
            Vec3 axC = axisStart + d * s;
            for (int i = 0; i <= segArc; i++) {
                float phi = lerpf(-halfRad, halfRad, i / (float)segArc);
                Vec3 rd = radDir(phi);
                Vec3 p = axC + rd * innerR;
                Vec3 n = -rd;
                float arcU = (phi + halfRad) * innerR * uvScale;
                float ao = lerpf(0.80f, 1.0f, std::fabs(phi) / std::max(halfRad, 0.1f));
                vert(p, n, arcU, s * uvScale, ao);
            }
        }
        for (int j = 0; j < segLen; j++) {
            for (int i = 0; i < segArc; i++) {
                unsigned a0 = baseIn + j * (segArc + 1) + i;
                unsigned a1 = a0 + 1;
                unsigned b0 = a0 + (segArc + 1);
                unsigned b1 = b0 + 1;
                Vec3 nRef = (v[a0].norm + v[b1].norm).normalized();
                triFacing(a0, b1, a1, nRef);
                triFacing(a0, b0, b1, nRef);
            }
        }

        // 2) Thick exterior precast concrete cylinder shell (normals point OUTWARD)
        unsigned baseOut = (unsigned)v.size();
        for (int j = 0; j <= segLen; j++) {
            float s = (j / (float)segLen) * length;
            Vec3 axC = axisStart + d * s;
            for (int i = 0; i <= segArc; i++) {
                float phi = lerpf(-halfRad, halfRad, i / (float)segArc);
                Vec3 rd = radDir(phi);
                Vec3 p = axC + rd * outerR;
                float arcU = (phi + halfRad) * outerR * uvScale;
                float ao = lerpf(0.70f, 1.0f, smoothstep(groundY, groundY + 1.5f, p.y));
                vert(p, rd, arcU, s * uvScale, ao);
            }
        }
        for (int j = 0; j < segLen; j++) {
            for (int i = 0; i < segArc; i++) {
                unsigned a0 = baseOut + j * (segArc + 1) + i;
                unsigned a1 = a0 + 1;
                unsigned b0 = a0 + (segArc + 1);
                unsigned b1 = b0 + 1;
                Vec3 nRef = (v[a0].norm + v[b1].norm).normalized();
                triFacing(a0, a1, b1, nRef);
                triFacing(a0, b1, b0, nRef);
            }
        }

        // 3) Annular front & back concrete wall end-caps
        for (int endIdx = 0; endIdx < 2; endIdx++) {
            float s = (endIdx == 0) ? 0.0f : length;
            Vec3 axC = axisStart + d * s;
            Vec3 en = (endIdx == 0) ? -d : d;
            for (int i = 0; i < segArc; i++) {
                float p0 = lerpf(-halfRad, halfRad, i / (float)segArc);
                float p1 = lerpf(-halfRad, halfRad, (i + 1) / (float)segArc);
                Vec3 in0 = axC + radDir(p0) * innerR;
                Vec3 in1 = axC + radDir(p1) * innerR;
                Vec3 ou1 = axC + radDir(p1) * outerR;
                Vec3 ou0 = axC + radDir(p0) * outerR;
                quad(in0, in1, ou1, ou0, en, -1.0f, wallThick, 0.86f, 0.86f, 0.94f, 0.94f);
            }
        }

        // 4) Top coping rim cap strips if open-top trough
        if (!fullTube) {
            for (float sgn : {-1.0f, 1.0f}) {
                float phi = sgn * halfRad;
                Vec3 rd = radDir(phi);
                // Tangent around rim pointing upward/outward across wall thickness
                Vec3 rimN = (right * (sgn * std::cos(phi)) + Vec3(0.0f, std::sin(phi), 0.0f)).normalized();
                if (rimN.y < 0.0f) rimN = -rimN;
                Vec3 aIn = axisStart + rd * innerR;
                Vec3 bIn = axisStart + d * length + rd * innerR;
                Vec3 aOu = axisStart + rd * outerR;
                Vec3 bOu = axisStart + d * length + rd * outerR;
                quad(aIn, bIn, bOu, aOu, rimN, length, wallThick, 0.96f, 0.96f, 0.96f, 0.96f);
            }
        }

        // 5) Exterior precast segment collar ribs + concrete cradle footings anchoring pipe to groundY
        if (addCollarRings) {
            const float ribH = 0.14f;
            const float ribW = 0.36f;
            for (int j = 0; j <= segLen; j++) {
                float s = (j / (float)segLen) * length;
                float s0 = std::max(0.0f, s - ribW * 0.5f);
                float s1 = std::min(length, s + ribW * 0.5f);
                Vec3 c0 = axisStart + d * s0;
                Vec3 c1 = axisStart + d * s1;
                for (int i = 0; i < segArc; i++) {
                    float a0 = lerpf(-halfRad, halfRad, i / (float)segArc);
                    float a1 = lerpf(-halfRad, halfRad, (i + 1) / (float)segArc);
                    Vec3 r0 = radDir(a0), r1 = radDir(a1);
                    Vec3 p00 = c0 + r0 * (outerR + ribH), p01 = c0 + r1 * (outerR + ribH);
                    Vec3 p11 = c1 + r1 * (outerR + ribH), p10 = c1 + r0 * (outerR + ribH);
                    Vec3 midN = (r0 + r1).normalized();
                    quad(p00, p01, p11, p10, midN, -1.0f, s1 - s0, 0.85f, 0.85f, 0.85f, 0.85f);
                }
                // Grounded concrete cradle saddle footing under every other joint
                if (j % 2 == 0) {
                    float cradleW = outerR * std::sin(std::min(halfRad, 1.05f)) * 1.92f;
                    float cradleH = std::max(0.35f, (startBottom.y - groundY) + outerR * 0.36f);
                    Vec3 fc = startBottom + d * s;
                    fc.y = groundY + cradleH * 0.5f;
                    orientedBox(fc, right, {0.0f, 1.0f, 0.0f}, d,
                                {cradleW * 0.5f, cradleH * 0.5f, 0.52f}, false, 0.70f);
                }
            }
        }
    }

    // ---- 4-Sided Curved Concave Skatepark Volcano / Pyramid ----
    // Matches HF_VOLCANO collision identically (<1mm)!
    // roundBase = true: smooth 360-degree circular/elliptical skatepark volcano.
    // roundBase = false: crisp 4-sided hipped concave square pyramid.
    void volcano(const Vec3& center, float widthX, float depthZ, float height,
                 float topFrac = 0.24f, float k = 0.92f,
                 bool roundBase = true, int segA = 32, int segR = 12) {
        if (widthX < 0.5f || depthZ < 0.5f || height < 0.1f) return;
        float hx = widthX * 0.5f;
        float hz = depthZ * 0.5f;
        float tf = clampf(topFrac, 0.05f, 0.75f);
        float kk = clampf(k, 0.10f, 0.985f);
        float denom = 1.0f - std::sqrt(1.0f - kk * kk);

        if (roundBase) {
            int sa = std::max(12, segA);
            int sr = std::max(4, segR);
            unsigned base0 = (unsigned)v.size();
            for (int j = 0; j <= sr; j++) {
                // u = 0 at outer floor base, u = 1 at top cap rim
                float u = j / (float)sr;
                float rNorm = lerpf(1.0f, tf, u);
                float s = kk * u;
                float rt = std::sqrt(std::max(1e-5f, 1.0f - s * s));
                float y = height * (1.0f - rt) / denom;
                float dydu = height * (kk * s / rt) / denom;
                float ao = lerpf(0.76f, 1.0f, smoothstep(0.0f, 0.75f, u));
                for (int i = 0; i <= sa; i++) {
                    float a = (i / (float)sa) * TAU;
                    float ca = std::cos(a), saS = std::sin(a);
                    Vec3 p = center + Vec3(ca * hx * rNorm, y, saS * hz * rNorm);
                    // Analytic radial gradient: dr/du = -(1 - tf)
                    float dHdrX = dydu / std::max(hx * (1.0f - tf), 0.1f);
                    float dHdrZ = dydu / std::max(hz * (1.0f - tf), 0.1f);
                    Vec3 n = Vec3(ca * dHdrX, 1.0f, saS * dHdrZ).normalized();
                    vert(p, n, (i / (float)sa) * TAU * 0.5f * (hx + hz) * rNorm * uvScale,
                         u * std::hypot(hx * (1.0f - tf), height) * uvScale, ao);
                }
            }
            for (int j = 0; j < sr; j++) {
                for (int i = 0; i < sa; i++) {
                    unsigned a0 = base0 + j * (sa + 1) + i;
                    unsigned a1 = a0 + 1;
                    unsigned b0 = a0 + (sa + 1);
                    unsigned b1 = b0 + 1;
                    Vec3 nRef = (v[a0].norm + v[b1].norm).normalized();
                    triFacing(a0, a1, b1, nRef);
                    triFacing(a0, b1, b0, nRef);
                }
            }
            // Flat circular/elliptical top deck cap
            unsigned tc = vert(center + Vec3(0.0f, height, 0.0f), {0.0f, 1.0f, 0.0f},
                               center.x * uvScale, -center.z * uvScale, 1.0f);
            unsigned tr = (unsigned)v.size();
            for (int i = 0; i <= sa; i++) {
                float a = (i / (float)sa) * TAU;
                Vec3 p = center + Vec3(std::cos(a) * hx * tf, height, std::sin(a) * hz * tf);
                vert(p, {0.0f, 1.0f, 0.0f}, p.x * uvScale, -p.z * uvScale, 1.0f);
            }
            for (int i = 0; i < sa; i++) triFacing(tc, tr + i, tr + i + 1, {0.0f, 1.0f, 0.0f});
        } else {
            // Crisp 4-sided concave square pyramid with diagonal hips
            int sr = std::max(4, segR);
            const Vec2 dirs[4] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
            const Vec2 cornerA[4] = {{ 1, -1}, { 1,  1}, {-1,  1}, {-1, -1}};
            const Vec2 cornerB[4] = {{ 1,  1}, {-1,  1}, {-1, -1}, { 1, -1}};
            for (int face = 0; face < 4; face++) {
                Vec3 fOut(dirs[face].x, 0.0f, dirs[face].y);
                float run = (dirs[face].x != 0.0f) ? (hx * (1.0f - tf)) : (hz * (1.0f - tf));
                unsigned baseF = (unsigned)v.size();
                for (int j = 0; j <= sr; j++) {
                    float u = j / (float)sr;
                    float sc = lerpf(1.0f, tf, u);
                    float s = kk * u;
                    float rt = std::sqrt(std::max(1e-5f, 1.0f - s * s));
                    float y = height * (1.0f - rt) / denom;
                    float dydu = height * (kk * s / rt) / denom;
                    float slope = dydu / std::max(run, 0.1f);
                    Vec3 n = (Vec3(0.0f, 1.0f, 0.0f) + fOut * slope).normalized();
                    float ao = lerpf(0.76f, 1.0f, smoothstep(0.0f, 0.75f, u));
                    Vec3 pA = center + Vec3(cornerA[face].x * hx * sc, y, cornerA[face].y * hz * sc);
                    Vec3 pB = center + Vec3(cornerB[face].x * hx * sc, y, cornerB[face].y * hz * sc);
                    float wLen = (pB - pA).len();
                    vert(pA, n, -0.5f * wLen * uvScale, u * std::hypot(run, height) * uvScale, ao);
                    vert(pB, n,  0.5f * wLen * uvScale, u * std::hypot(run, height) * uvScale, ao);
                }
                for (int j = 0; j < sr; j++) {
                    unsigned a0 = baseF + j * 2;
                    unsigned b0 = a0 + 1;
                    unsigned a1 = a0 + 2;
                    unsigned b1 = a0 + 3;
                    Vec3 nRef = (v[a0].norm + v[b1].norm).normalized();
                    triFacing(a0, b0, b1, nRef);
                    triFacing(a0, b1, a1, nRef);
                }
            }
            // Flat rectangular top deck cap
            Vec3 q0 = center + Vec3(-hx * tf, height, -hz * tf);
            Vec3 q1 = center + Vec3( hx * tf, height, -hz * tf);
            Vec3 q2 = center + Vec3( hx * tf, height,  hz * tf);
            Vec3 q3 = center + Vec3(-hx * tf, height,  hz * tf);
            quadUV(q0, q3, q2, q1, {0.0f, 1.0f, 0.0f},
                   {q0.x * uvScale, -q0.z * uvScale}, {q3.x * uvScale, -q3.z * uvScale},
                   {q2.x * uvScale, -q2.z * uvScale}, {q1.x * uvScale, -q1.z * uvScale});
        }
    }

    // ---- Compute Tangent Space (Lengyel UV-derivative + Gram-Schmidt + Handedness) ----
    void computeTangents() {
        if (v.empty() || idx.size() < 3) return;
        std::vector<Vec3> tan1(v.size(), {0, 0, 0});
        std::vector<Vec3> tan2(v.size(), {0, 0, 0});

        for (size_t i = 0; i + 2 < idx.size(); i += 3) {
            unsigned i0 = idx[i], i1 = idx[i + 1], i2 = idx[i + 2];
            if (i0 >= v.size() || i1 >= v.size() || i2 >= v.size()) continue;
            const Vec3& p0 = v[i0].pos;
            const Vec3& p1 = v[i1].pos;
            const Vec3& p2 = v[i2].pos;
            const Vec2& w0 = v[i0].uv;
            const Vec2& w1 = v[i1].uv;
            const Vec2& w2 = v[i2].uv;

            Vec3 e1 = p1 - p0;
            Vec3 e2 = p2 - p0;
            float x1 = w1.x - w0.x, x2 = w2.x - w0.x;
            float y1 = w1.y - w0.y, y2 = w2.y - w0.y;
            float det = x1 * y2 - x2 * y1;
            if (std::fabs(det) < 1e-8f) continue;
            float r = 1.0f / det;
            Vec3 sdir = (e1 * y2 - e2 * y1) * r;
            Vec3 tdir = (e2 * x1 - e1 * x2) * r;

            tan1[i0] += sdir; tan1[i1] += sdir; tan1[i2] += sdir;
            tan2[i0] += tdir; tan2[i1] += tdir; tan2[i2] += tdir;
        }

        for (size_t i = 0; i < v.size(); i++) {
            const Vec3& n = v[i].norm;
            Vec3 t = tan1[i];
            // Gram-Schmidt orthogonalize
            t = t - n * n.dot(t);
            if (t.len2() > 1e-8f) {
                t = t.normalized();
                float w = (n.cross(t).dot(tan2[i]) < 0.0f) ? -1.0f : 1.0f;
                v[i].tangent = Vec4(t, w);
            } else {
                // Clean orthogonal fallback
                Vec3 ref = (std::fabs(n.y) < 0.9f) ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
                Vec3 fb = ref.cross(n).normalized();
                v[i].tangent = Vec4(fb, 1.0f);
            }
        }
    }

    Mesh build() {
        computeTangents();
        Mesh m;
        if (!v.empty() && !idx.empty()) {
            m.upload(v, idx);
        }
        return m;
    }

    Mesh build() const {
        MeshBuilder copy = *this;
        return copy.build();
    }
};
