// Generic cars of Varnhaven (no real makes): bodies lofted from cross-sections, shared by the
// moving traffic and the parked cars. Local space: +X forward, +Y up, +Z right, wheels on y = 0.
#pragma once
#include "geom.h"

struct VehicleMesh {
    MeshBuilder body, glass, trim, chrome, extra, head, tail, axle; // axle: both wheels, centred
    float halfLen = 2.1f, halfWidth = 0.88f, height = 1.45f;
    float frontAxle = 1.28f, rearAxle = -1.30f, wheelR = 0.32f;
    float roofX0 = -1.0f, roofX1 = 0.6f, hoodY = 0.95f; // for collision
};

enum VehicleStyle { VEHICLE_HATCH = 0, VEHICLE_VAN = 1, VEHICLE_PICKUP = 2 };
void buildVehicleMesh(int style, VehicleMesh& out);
