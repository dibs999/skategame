// Street furniture from assets/models/props.kmd, merged into the static batches of the city.
#pragma once
#include "model_asset.h"
#include "world_internal.h"

namespace props {
const std::vector<ModelPart>& parts();      // loaded on first use

// Every part whose name starts with `name` ("prop_covered_car" has two). `size` stretches along
// forward, up and right.
void add(ParkBatcher& b, int cell, const char* name, const Vec3& pos, float yaw, const Vec3& size = {1, 1, 1},
         BatchLod lod = LOD_DETAIL, const Vec3& tint = {1, 1, 1});
// A wheel-like part laid flat, `centre` is its middle
void addTurned(ParkBatcher& b, int cell, const char* name, const Vec3& centre, float yaw, BatchLod lod = LOD_DETAIL);
}
