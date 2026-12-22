// Procedural PBR material library: albedo, tangent-space normal, and packed ORM
// (R = AO, G = Roughness, B = Metallic) maps synthesized at startup.
#pragma once
#include "glcore.h"

enum MatId {
    // Park ground, ramps & curbs
    MAT_CONCRETE_PLAZA = 0,     // weathered concrete tiles w/ joints, scuffs & wax sheen
    MAT_CONCRETE_BOWL,          // smooth troweled skatepark bowl concrete
    MAT_POOL_TILE,              // classic blue/teal pool waterline tile band
    MAT_ASPHALT,                // coarse dark asphalt w/ cracks & faded parking lines
    MAT_SKATELITE,              // layered mega-ramp Skatelite/wood sheets w/ screw grid
    MAT_WOOD_SLAT,              // weathered timber planks (benches, picnic tables)
    MAT_CURB_RED,               // chipped waxed red safety curb paint over raw concrete
    MAT_CURB_YELLOW,            // chipped waxed yellow safety curb/hubba paint

    // Metals & fencing
    MAT_METAL_CHROME,           // galvanized/grind-scratched rail & coping steel
    MAT_METAL_STEEL,            // dark painted structural I-beams, trusses & light poles
    MAT_CHAINLINK,              // alpha-cutout diamond chain-link fence

    // Varnhaven architecture & signage
    MAT_BRICK,                  // terracotta/red brick (planters & downtown walls)
    MAT_ARCH_CONCRETE,          // ribbed architectural concrete & seawall
    MAT_GLASS_TOWER,            // reflective coastal glass curtain-wall skyline
    MAT_GRAFFITI_1,             // vibrant street-art mural #1
    MAT_GRAFFITI_2,             // vibrant street-art mural #2
    MAT_BANNER_1,               // Varnhaven sponsor/event banner (orange/black)
    MAT_BANNER_2,               // Quarry Yard banner (teal/gold)

    // Skateboard materials

    // Skater apparel & character
    MAT_RUBBER,             // tyres, window seals

    // Foliage, terrain & ocean
    MAT_BARK,                   // furrowed tree/palm bark
    MAT_FOLIAGE_LEAF,           // alpha-cutout deciduous leaf cluster
    MAT_PALM_FROND,             // alpha-cutout palm frond blades
    MAT_GRASS,                  // manicured park grass & planter mulch
    MAT_OCEAN_WATER,            // ocean wave normal + deep coastal tint (isWater=true)

    // 6-District Varnhaven open-world extensions
    MAT_GRAFFITI_3,             // vibrant street-art mural #3 (Memorial Park / Quarry)
    MAT_SIGN_SKATESHOP,         // Varnhaven Skate Shop storefront signage
    MAT_MARBLE_PLAZA,           // warm travertine/granite civic plaza stone
    MAT_CORRUGATED_METAL,       // ribbed industrial steel (Quarry shipping containers/warehouses)
    MAT_SAND_BEACH,             // California coastal beach sand (Waterfront Marina)

    // V3 AAA Remaster materials (54 materials total)
    MAT_STOREFRONT_1,           // California coastal retail storefront facade (storefront_california.png)
    MAT_AWNING,                 // woven sun-faded coastal striped fabric awning (awning_stripes.png)
    MAT_CLIFF_ROCK,             // stratified California coastal sandstone cliff rock
    MAT_PIER_WOOD,              // weathered sun-bleached boardwalk timber planks
    MAT_GRAFFITI_4,             // vibrant skatepark spray-paint mural #4 (graffiti_4.png)
    MAT_ROAD_MARKED,            // California boulevard asphalt w/ double-yellow & shoulder lines (road_asphalt_markings.png)
    MAT_CAR_PAINT,              // glossy metallic car paint clearcoat ORM (vertex-tinted per vehicle)

    // Models from assets/models/props.kmd, one material each, in the order of the file
    MAT_CAR_A,              // hatchback, van, pickup: whole car in one picture
    MAT_CAR_B,
    MAT_CAR_C,
    MAT_HILL_A,             // horizon, see tools/blender/hills.py
    MAT_HILL_B,
    MAT_HILL_C,
    MAT_FAR_TREE,           // woods on the hills, pictures of whole trees
    MAT_WAX,                // rubbed into every ledge, see World::build
    MAT_PALM_TRUNK,         // rings of old leaf bases
    MAT_PAVERS,             // small red-brown paving stones
    MAT_WINDOW,             // atlas of punched windows, see facade.cpp
    MAT_GLASS,              // plain pane, opaque
    MAT_GLASS_CLEAR,        // pane you can look through
    MAT_STUCCO,             // homes: fine plaster, lap boards, gloss paint, two kinds of roof
    MAT_SIDING,
    MAT_TRIM,
    MAT_ROOF_SHINGLE,       // both roofs take their own UVs in metres, v runs up to the ridge
    MAT_ROOF_TILE,
    MAT_QUAY,               // big poured slabs of the port
    MAT_STENCIL,            // letters and arrows on the ground, see field() in world_harbor_dress.cpp
    MAT_ROAD_PAINT,         // zebra crossings and court lines, worn down to the asphalt
    MAT_PROP_0,
    MAT_PROP_LAST = MAT_PROP_0 + 95,

    MAT_COUNT
};

struct MaterialLibrary {
    Material mats[MAT_COUNT];
    GLuint wearTex = 0;     // traces of use laid over every street, see uWear
    GLuint whiteTex = 0;        // 1x1 (255, 255, 255, 255)
    GLuint flatNormTex = 0;     // 1x1 (128, 128, 255, 255) tangent +Z
    GLuint defaultOrmTex = 0;   // 1x1 (255, 178,   0, 255) AO=1, Rough=0.7, Metal=0
    bool initialized = false;

    void init(const char* assetDir = "assets/textures");
    void destroy();

    const Material& get(MatId id) const {
        int idx = (int)id;
        if (idx < 0 || idx >= MAT_COUNT) idx = MAT_CONCRETE_PLAZA;
        return mats[idx];
    }
};
