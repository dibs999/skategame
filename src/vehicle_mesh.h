// Cars of Varnhaven (no real makes) from assets/models/cars.kmd, shared by the moving traffic and the
// parked cars. Local space: +X forward, +Y up, +Z right, wheels on y = 0.
#pragma once
#include "model_asset.h"
#include "texgen.h"

enum VehicleStyle { VEHICLE_HATCH = 0, VEHICLE_VAN = 1, VEHICLE_PICKUP = 2 };

struct VehicleModel {
    // body and wheels share one picture; `wheel` is the right-hand one, centred on its hub
    const ModelPart *body = nullptr, *far = nullptr, *wheel = nullptr, *head = nullptr, *tail = nullptr;
    MatId mat = MAT_CAR_A;
    float halfLen, halfWidth, height;
    float frontAxle, rearAxle, wheelR, track;       // track: middle of the car to the middle of the tyre
    float roofX0, roofX1, hoodY;                    // for collision
};
const VehicleModel& vehicleModel(int style);
// What people really drive: every other car white, silver, grey or black, the rest calmer than `wish`
Vec3 vehiclePaint(const Vec3& wish, unsigned seed);
