// Models built in Blender (tools/blender): meshes with up to four joints per vertex and their
// baked texture sets, loaded from assets/models.
#pragma once
#include "glcore.h"
#include <string>
#include <vector>

struct ModelVertex {
    Vec3 pos{0, 0, 0}, norm{0, 1, 0};
    Vec4 tangent{1, 0, 0, 1};
    Vec2 uv{0, 0};
    uint8_t bone[4] = {0, 0, 0, 0};
    float weight[4] = {1, 0, 0, 0};
    uint8_t region = 0;     // which tint colours it (people)
};
struct ModelPart {
    std::string name;
    std::vector<ModelVertex> verts;
    std::vector<unsigned> idx;
};

namespace models {
void setDirectory(const std::string& dir);              // default assets/models
bool load(const std::string& name, std::vector<ModelPart>& out);
const ModelPart* find(const std::vector<ModelPart>& parts, const char* name);
// `shaded`: the region byte is ambient light, 255 = open sky
void toMesh(const ModelPart& part, Mesh& mesh, bool dynamic = false, bool shaded = false);

// <colour>_c, <relief>_n, <relief>_o (occlusion, roughness, metal). Textures are shared and cached.
Material material(const std::string& colour, const std::string& relief, bool cutout = false);
void releaseTextures();
}
