#include "model_asset.h"
#include "stb_image.h"
#include <cstdio>
#include <cstring>
#include <map>

namespace {
std::string gDir = "assets/models";
std::map<std::string, GLuint> gTextures;

GLuint texture(const std::string& name, bool srgb) {
    const std::string key = name + (srgb ? "#s" : "");
    auto it = gTextures.find(key);
    if (it != gTextures.end()) return it->second;
    int w = 0, h = 0, comp = 0;
    unsigned char* px = nullptr;
    stbi_set_flip_vertically_on_load(1);
    for (const char* ext : {".jpg", ".png"}) {
        px = stbi_load((gDir + "/" + name + ext).c_str(), &w, &h, &comp, 4);
        if (px) break;
    }
    GLuint id = 0;
    if (px) {
        id = Texture::createRGBA(w, h, px, true, false, srgb).id;
        stbi_image_free(px);
    } else {
        std::fprintf(stderr, "Missing texture %s/%s\n", gDir.c_str(), name.c_str());
    }
    gTextures[key] = id;
    return id;
}
} // namespace

void models::setDirectory(const std::string& dir) { gDir = dir; }

bool models::load(const std::string& name, std::vector<ModelPart>& out) {
    out.clear();
    const std::string path = gDir + "/" + name + ".kmd";
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) { std::fprintf(stderr, "Missing model %s\n", path.c_str()); return false; }
    struct Raw { float p[3]; int16_t n[4], t[4]; float uv[2]; uint8_t b[4], w[4]; };
    static_assert(sizeof(Raw) == 44, "model vertex layout");
    char magic[4];
    uint32_t count = 0;
    bool ok = std::fread(magic, 1, 4, f) == 4 && std::memcmp(magic, "KMD1", 4) == 0 && std::fread(&count, 4, 1, f) == 1 && count < 4096;
    for (uint32_t i = 0; ok && i < count; i++) {
        char nm[25] = {};
        uint32_t nv = 0, ni = 0;
        ok = std::fread(nm, 1, 24, f) == 24 && std::fread(&nv, 4, 1, f) == 1 && std::fread(&ni, 4, 1, f) == 1 && nv < 4000000 && ni < 24000000;
        if (!ok) break;
        std::vector<Raw> raw(nv);
        ModelPart part;
        part.name = nm;
        part.verts.resize(nv);
        part.idx.resize(ni);
        ok = nv == 0 || std::fread(raw.data(), sizeof(Raw), nv, f) == nv;
        if (ok && nv < 65536) {
            std::vector<uint16_t> ix(ni);
            ok = std::fread(ix.data(), 2, ni, f) == ni;
            for (uint32_t k = 0; k < ni; k++) part.idx[k] = ix[k];
        } else if (ok) {
            ok = std::fread(part.idx.data(), 4, ni, f) == ni;
        }
        for (unsigned k : part.idx) if (k >= nv) ok = false;
        const float q = 1.0f / 32767.0f;
        for (uint32_t k = 0; ok && k < nv; k++) {
            const Raw& r = raw[k];
            ModelVertex& v = part.verts[k];
            v.pos = {r.p[0], r.p[1], r.p[2]};
            v.norm = Vec3(r.n[0] * q, r.n[1] * q, r.n[2] * q).normalized();
            v.tangent = {r.t[0] * q, r.t[1] * q, r.t[2] * q, r.t[3] < 0 ? -1.0f : 1.0f};
            v.uv = {r.uv[0], r.uv[1]};
            v.region = (uint8_t)r.n[3];
            for (int j = 0; j < 4; j++) { v.bone[j] = r.b[j]; v.weight[j] = r.w[j] / 255.0f; }
        }
        out.push_back(std::move(part));
    }
    std::fclose(f);
    if (!ok) { std::fprintf(stderr, "Broken model %s\n", path.c_str()); out.clear(); }
    return ok;
}

const ModelPart* models::find(const std::vector<ModelPart>& parts, const char* name) {
    for (const ModelPart& p : parts) if (p.name == name) return &p;
    return nullptr;
}

void models::toMesh(const ModelPart& part, Mesh& mesh, bool dynamic) {
    std::vector<Vertex> v(part.verts.size());
    for (size_t i = 0; i < v.size(); i++) {
        v[i].pos = part.verts[i].pos;
        v[i].norm = part.verts[i].norm;
        v[i].uv = part.verts[i].uv;
        v[i].tangent = part.verts[i].tangent;
    }
    mesh.upload(v, part.idx, dynamic);
}

Material models::material(const std::string& colour, const std::string& relief, bool cutout) {
    Material m;
    m.albedoTex = texture(colour + "_c", true);
    if (!relief.empty()) {
        m.normalTex = texture(relief + "_n", false);
        m.ormTex = texture(relief + "_o", false);
    }
    m.grain = -1; // no world-space weathering on things that move
    m.alphaCutout = cutout;
    m.doubleSided = cutout;
    return m;
}

void models::releaseTextures() {
    for (auto& t : gTextures) if (t.second) glDeleteTextures(1, &t.second);
    gTextures.clear();
}
