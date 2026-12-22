// Where the sea meets anything: every triangle of the finished city is cut with the water plane, the
// cuts are the waterline. The map holds the distance to it and whether that shore is sand.
#pragma once
#include "world_internal.h"

namespace shore {

constexpr int SIZE = 2048;          // texels along each side
constexpr float HALF = 480.0f;      // metres from the middle to the border of the map
constexpr float REACH = 32.0f;      // distance that reads as 1

// Red distance / REACH, green sand. Call once everything stands, before the batches are uploaded
GLuint buildMap(const ParkBatcher& b, float seaLevel);

}
