#include "prop_models.h"
#include <cstring>

const std::vector<ModelPart>& props::parts() {
    static std::vector<ModelPart> p;
    static bool tried = false;
    if (!tried) {
        tried = true;
        models::load("props", p);
    }
    return p;
}

static void merge(ParkBatcher& b, int cell, const char* name, const Mat4& at, const Vec3& size, BatchLod lod, const Vec3& tint) {
    const std::vector<ModelPart>& all = props::parts();
    const size_t n = std::strlen(name);
    for (size_t i = 0; i < all.size(); i++) {
        const std::string& s = all[i].name;
        if (s.compare(0, n, name) != 0 || !(s.size() == n || (s.size() == n + 2 && s[n] == '_' && s[n + 1] >= '0' && s[n + 1] <= '9'))) continue;
        if (MAT_PROP_0 + (int)i > MAT_PROP_LAST) return;
        // With a thinned copy for the distance the full one is only drawn close by
        const ModelPart* thin = models::find(all, (s + "~").c_str());
        for (int far = 0; far < (thin ? 2 : 1); far++) {
        const ModelPart& part = far ? *thin : all[i];
        MeshBuilder& m = b.get(cell, (MatId)(MAT_PROP_0 + (int)i), !far, thin ? (far ? LOD_FAR : LOD_NEAR) : lod);
        const unsigned base = (unsigned)m.v.size();
        for (const ModelVertex& v : part.verts) {
            Vertex o;
            o.pos = at.transformPoint(v.pos);
            o.norm = at.transformDir({v.norm.x / size.x, v.norm.y / size.y, v.norm.z / size.z}).normalized();
            const Vec3 t = at.transformDir(v.tangent.xyz()).normalized();
            o.tangent = {t.x, t.y, t.z, v.tangent.w};
            o.uv = v.uv;
            o.col = {tint.x, tint.y, tint.z, 1.0f};
            m.v.push_back(o);
        }
        for (unsigned k : part.idx) m.idx.push_back(base + k);
        }
    }
}

void props::add(ParkBatcher& b, int cell, const char* name, const Vec3& pos, float yaw, const Vec3& size, BatchLod lod, const Vec3& tint) {
    merge(b, cell, name, Mat4::translation(pos) * Mat4::yawMatrix(yaw) * Mat4::scale(size), size, lod, tint);
}

void props::addTurned(ParkBatcher& b, int cell, const char* name, const Vec3& centre, float yaw, BatchLod lod) {
    const Mat4 flat = Mat4::fromBasis({0, 1, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, 0});
    merge(b, cell, name, Mat4::translation(centre) * Mat4::yawMatrix(yaw) * flat * Mat4::translation({0.0f, -0.30f, 0.0f}), {1, 1, 1}, lod, {1, 1, 1});
}
