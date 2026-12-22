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

void props::add(ParkBatcher& b, int cell, const char* name, const Vec3& pos, float yaw, const Vec3& size, BatchLod lod, const Vec3& tint) {
    const std::vector<ModelPart>& all = parts();
    const size_t n = std::strlen(name);
    const Mat4 at = Mat4::translation(pos) * Mat4::yawMatrix(yaw) * Mat4::scale(size);
    for (size_t i = 0; i < all.size(); i++) {
        const std::string& s = all[i].name;
        if (s.compare(0, n, name) != 0 || !(s.size() == n || (s.size() == n + 2 && s[n] == '_' && s[n + 1] >= '0' && s[n + 1] <= '9'))) continue;
        if (MAT_PROP_0 + (int)i > MAT_PROP_LAST) return;
        MeshBuilder& m = b.get(cell, (MatId)(MAT_PROP_0 + (int)i), true, lod);
        const unsigned base = (unsigned)m.v.size();
        for (const ModelVertex& v : all[i].verts) {
            Vertex o;
            o.pos = at.transformPoint(v.pos);
            o.norm = at.transformDir({v.norm.x / size.x, v.norm.y / size.y, v.norm.z / size.z}).normalized();
            const Vec3 t = at.transformDir(v.tangent.xyz()).normalized();
            o.tangent = {t.x, t.y, t.z, v.tangent.w};
            o.uv = v.uv;
            o.col = {tint.x, tint.y, tint.z, 1.0f};
            m.v.push_back(o);
        }
        for (unsigned k : all[i].idx) m.idx.push_back(base + k);
    }
}
