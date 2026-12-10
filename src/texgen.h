// Procedural PBR material library: albedo, tangent-space normal, and packed ORM
// (R = AO, G = Roughness, B = Metallic) maps synthesized at startup.
#pragma once
#include "glcore.h"

enum MatId {
    // Park ground, ramps & curbs
    MAT_CONCRETE_PLAZA = 0,     // weathered concrete tiles w/ joints, scuffs & wax sheen
    MAT_CONCRETE_BOWL,          // smooth troweled skatepark bowl concrete
    MAT_POOL_TILE,              // classic Skate 3 blue/teal pool waterline tile band
    MAT_ASPHALT,                // coarse dark asphalt w/ cracks & faded parking lines
    MAT_SKATELITE,              // layered mega-ramp Skatelite/wood sheets w/ screw grid
    MAT_WOOD_SLAT,              // weathered timber planks (benches, picnic tables)
    MAT_CURB_RED,               // chipped waxed red safety curb paint over raw concrete
    MAT_CURB_YELLOW,            // chipped waxed yellow safety curb/hubba paint

    // Metals & fencing
    MAT_METAL_CHROME,           // galvanized/grind-scratched rail & coping steel
    MAT_METAL_STEEL,            // dark painted structural I-beams, trusses & light poles
    MAT_CHAINLINK,              // alpha-cutout diamond chain-link fence

    // Port Carverton architecture & signage
    MAT_BRICK,                  // terracotta/red brick (planters & downtown walls)
    MAT_ARCH_CONCRETE,          // ribbed architectural concrete & seawall
    MAT_GLASS_TOWER,            // reflective coastal glass curtain-wall skyline
    MAT_GRAFFITI_1,             // vibrant street-art mural #1
    MAT_GRAFFITI_2,             // vibrant street-art mural #2
    MAT_BANNER_1,               // Port Carverton sponsor/event banner (orange/black)
    MAT_BANNER_2,               // Super Ultra Mega Park banner (teal/gold)

    // Skateboard materials
    MAT_GRIPTAPE,               // gritty silicon-carbide griptape w/ bolt wear
    MAT_DECK_ART_0,             // pro deck graphic 0: Port Carverton sunset wave
    MAT_DECK_ART_1,             // pro deck graphic 1: Hall of Meat skull/bolt
    MAT_DECK_ART_2,             // pro deck graphic 2: retro diagonal stripe graphic
    MAT_DECK_ART_3,             // pro deck graphic 3: teal/gold street graphic
    MAT_DECK_PLY,               // 7-ply stained laminated maple deck edge
    MAT_WHEEL_URETHANE,         // cream urethane wheel w/ sidewall print
    MAT_TRUCK_METAL,            // cast aluminum/chrome skate truck metal

    // Skater apparel & character
    MAT_HOODIE_0,               // charcoal/crimson hoodie cotton + chest print
    MAT_HOODIE_1,               // forest green/gold hoodie
    MAT_HOODIE_2,               // navy/orange hoodie
    MAT_HOODIE_3,               // heather grey/black hoodie
    MAT_PANTS_0,                // indigo twill skate denim w/ seams & knee fades
    MAT_PANTS_1,                // khaki/tan skate chinos
    MAT_PANTS_2,                // washed black denim
    MAT_SKIN,                   // warm skin texture w/ subtle shading
    MAT_SNEAKER,                // vulcanized suede/canvas skate shoe
    MAT_CAP_FABRIC,             // twill cap / ribbed beanie fabric

    // Foliage, terrain & ocean
    MAT_BARK,                   // furrowed tree/palm bark
    MAT_FOLIAGE_LEAF,           // alpha-cutout deciduous leaf cluster
    MAT_PALM_FROND,             // alpha-cutout palm frond blades
    MAT_GRASS,                  // manicured park grass & planter mulch
    MAT_OCEAN_WATER,            // ocean wave normal + deep coastal tint (isWater=true)

    // 6-District Port Carverton open-world extensions (46 materials total)
    MAT_GRAFFITI_3,             // vibrant street-art mural #3 (Memorial Park / Quarry)
    MAT_SIGN_SKATESHOP,         // Carverton Skate Shop storefront signage
    MAT_MARBLE_PLAZA,           // warm travertine/granite civic plaza stone
    MAT_CORRUGATED_METAL,       // ribbed industrial steel (Quarry shipping containers/warehouses)
    MAT_SAND_BEACH,             // California coastal beach sand (Waterfront Marina)

    MAT_COUNT
};

struct MaterialLibrary {
    Material mats[MAT_COUNT];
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

    const Material& deckMat(int idx) const {
        int i = ((idx % 4) + 4) % 4;
        return mats[MAT_DECK_ART_0 + i];
    }

    const Material& hoodieMat(int idx) const {
        int i = ((idx % 4) + 4) % 4;
        return mats[MAT_HOODIE_0 + i];
    }

    const Material& pantsMat(int idx) const {
        int i = ((idx % 3) + 3) % 3;
        return mats[MAT_PANTS_0 + i];
    }
};
