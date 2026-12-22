#include "vehicle_mesh.h"

const VehicleModel& vehicleModel(int style) {
    static std::vector<ModelPart> parts;
    static VehicleModel m[3];
    static bool ready = false;
    if (!ready) {
        ready = true;
        models::load("cars", parts);
        // Sizes as in tools/blender/cars.py
        const float size[3][10] = {
            {2.08f, 0.865f, 1.43f, 1.27f, -1.27f, 0.312f, 0.730f, -1.55f, 0.25f, 0.92f},
            {2.26f, 0.925f, 1.93f, 1.45f, -1.30f, 0.325f, 0.795f, -2.10f, 0.95f, 1.06f},
            {2.47f, 0.885f, 1.62f, 1.50f, -1.42f, 0.345f, 0.750f, -0.74f, 0.45f, 1.00f},
        };
        for (int k = 0; k < 3; k++) {
            const std::string n = std::string("cars_") + (char)('a' + k);
            VehicleModel& v = m[k];
            v.body = models::find(parts, n.c_str());
            v.far = models::find(parts, (n + "_far").c_str());
            v.wheel = models::find(parts, (n + "_wheel").c_str());
            v.head = models::find(parts, (n + "_head").c_str());
            v.tail = models::find(parts, (n + "_tail").c_str());
            v.mat = (MatId)(MAT_CAR_A + k);
            const float* s = size[k];
            v.halfLen = s[0]; v.halfWidth = s[1]; v.height = s[2]; v.frontAxle = s[3]; v.rearAxle = s[4];
            v.wheelR = s[5]; v.track = s[6]; v.roofX0 = s[7]; v.roofX1 = s[8]; v.hoodY = s[9];
        }
    }
    return m[style < 0 || style > 2 ? 0 : style];
}

Vec3 vehiclePaint(const Vec3& wish, unsigned seed) {
    static const Vec3 plain[8] = {{0.90f, 0.90f, 0.88f}, {0.62f, 0.64f, 0.65f}, {0.30f, 0.32f, 0.34f}, {0.10f, 0.105f, 0.115f},
                                  {0.86f, 0.85f, 0.80f}, {0.46f, 0.48f, 0.50f}, {0.13f, 0.17f, 0.25f}, {0.52f, 0.47f, 0.39f}};
    if (seed % 20u < 11u) return plain[(seed / 20u) % 8u];
    const float grey = wish.dot({0.30f, 0.59f, 0.11f});
    return (Vec3(grey, grey, grey).lerp(wish, 0.72f)) * 0.78f;
}
