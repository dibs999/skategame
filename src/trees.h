// Trees, palms, shrubs and grass from assets/models/trees.kmd, merged into the static batches.
#pragma once
#include "world_internal.h"

namespace trees {
enum Kind { ROUND = 0, SLIM, WIDE, SHRUB, HEDGE, GRASS, CYPRESS };     // the cypress leans forward

// `size` stretches along forward, up and right; `leaf` tints the foliage
void add(ParkBatcher& b, int cell, Kind kind, const Vec3& pos, float yaw, const Vec3& size, const Vec3& leaf = {1, 1, 1});
// Trunk bent towards `leanYaw`, its top `lean` metres off the foot
void palm(ParkBatcher& b, int cell, const Vec3& pos, float height, float leanYaw, float lean, unsigned seed);

// Breaks up smooth rock: everything in `m` from index `first` on is cut into pieces of at most `edge`
// metres and pushed about by up to `rough` metres. The push depends on the place alone, so neighbours
// and the turf on top stay joined when they get the same `rough`.
void crag(MeshBuilder& m, size_t first, float edge, float rough);

enum Hill { HILL_BROAD = 0, HILL_LOW, HILL_HIGH };
// Mountain on the horizon with its woods. `half` is half the footprint, half.y the height of the summit
void hill(ParkBatcher& b, Hill kind, const Vec3& foot, const Vec3& half, float yaw);
}
