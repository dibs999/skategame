// Spot Challenge table and logic (GL-free, unit tested in tests/test_game.cpp).
// All challenge names are original to Halvern Bay Sessions.
#include "challenge.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

struct ChallengeDef {
    const char* spot;       // spot name in World::spots
    const char* name;
    ChallengeType type;
    const char* trick;
    float target;
    float timeLimit;
};

const ChallengeDef kDefs[] = {
    {"PLAZA STAIRS", "STAIR SERMON",         CH_TRICK_AT_SPOT,   "KICKFLIP", 1,    90},
    {"PLAZA STAIRS", "HANDRAIL HYMN",        CH_GRIND_DISTANCE,  "",         6,    90},
    {"PLAZA STAIRS", "PLAZA RUSH HOUR",      CH_SCORE_IN_TIME,   "",         3000, 60},
    {"PLAZA GAP",    "KICKFLIP THE PLAZA GAP", CH_TRICK_AT_SPOT, "KICKFLIP", 1,    90},
    {"PLAZA GAP",    "GAP TAX",              CH_SCORE_IN_TIME,   "",         2500, 45},
    {"MANUAL PAD",   "PAD PATIENCE",         CH_MANUAL_DISTANCE, "",         8,    60},
    {"MANUAL PAD",   "TWO-WHEEL TOUR",       CH_MANUAL_DISTANCE, "",         15,   90},
    {"MANUAL PAD",   "PAD CHAIN",            CH_COMBO_LENGTH,    "",         3,    90},
    {"BOWL",         "BOWL CAROUSEL",        CH_GRIND_DISTANCE,  "",         8,    90},
    {"BOWL",         "DEEP END DIVIDENDS",   CH_SCORE_IN_TIME,   "",         4000, 60},
    {"BOWL",         "BOWL BRUISE",          CH_SLAM_SCORE,      "",         600,  60},
    {"POOL",         "COPING KISS",          CH_GRIND_DISTANCE,  "",         5,    60},
    {"POOL",         "POOL PARTY LINE",      CH_COMBO_LENGTH,    "",         4,    90},
    {"PYRAMID",      "PHARAOH FLIP",         CH_TRICK_AT_SPOT,   "HEELFLIP", 1,    90},
    {"PYRAMID",      "PYRAMID SCHEME",       CH_SCORE_IN_TIME,   "",         3000, 60},
    {"EURO GAP",     "EURO SHUFFLE",         CH_TRICK_AT_SPOT,   "SHOVE-IT", 2,    90},
    {"EURO GAP",     "BORDER CONTROL",       CH_SCORE_IN_TIME,   "",         3500, 60},
    {"SPINE",        "SPINE TINGLER",        CH_TRICK_AT_SPOT,   "180",      2,    90},
    {"SPINE",        "BACKBONE LINE",        CH_COMBO_LENGTH,    "",         3,    90},
    {"MEGA RAMP",    "SKY TAX",              CH_SCORE_IN_TIME,   "",         6000, 60},
    {"MEGA RAMP",    "TOWER FLIP",           CH_TRICK_AT_SPOT,   "FLIP",     1,    90},
    {"MEGA RAMP",    "GRAVITY BILL",         CH_SLAM_SCORE,      "",         1500, 60},
    {"ROOFTOP",      "ROOF RAIL RUMBLE",     CH_GRIND_DISTANCE,  "",         5,    90},
    {"ROOFTOP",      "SKYLINE SPLAT",        CH_SLAM_SCORE,      "",         900,  60},
    {"HILLTOP",      "DOWNHILL BOMB",        CH_SCORE_IN_TIME,   "",         2500, 40},
    {"HILLTOP",      "HILLTOP RAIL RIDE",    CH_GRIND_DISTANCE,  "",         6,    90},
    {"MAIN STREET",  "KERB APPEAL",          CH_GRIND_DISTANCE,  "",         4,    60},
    {"MAIN STREET",  "TRAFFIC JAM LINE",     CH_COMBO_LENGTH,    "",         4,    90},
    {"MAIN STREET",  "CROSSWALK CRAWL",      CH_MANUAL_DISTANCE, "",         10,   90},
    {"PARKING LOT",  "LOT RAIL LOOP",        CH_GRIND_DISTANCE,  "",         5,    90},
    {"PARKING LOT",  "VALET COMBO",          CH_COMBO_LENGTH,    "",         3,    90},
    {"BOARDWALK",    "PIER PRESSURE",        CH_SCORE_IN_TIME,   "",         3000, 60},
    {"BOARDWALK",    "SALT RAIL",            CH_GRIND_DISTANCE,  "",         8,    90},
    {"BOARDWALK",    "SEAWALL SPLASH",       CH_SLAM_SCORE,      "",         700,  60},
    {"FLOODWAY DITCH", "STORM DRAIN STROLL", CH_SCORE_IN_TIME,   "",         3000, 60},
    {"FLOODWAY DITCH", "CHANNEL SURFER",     CH_GRIND_DISTANCE,  "",         6,    90},
    {"BACKLOT DIY",  "BUILT NOT BOUGHT",     CH_COMBO_LENGTH,    "",         3,    90},
    {"BACKLOT DIY",  "KINK CRUSADE",         CH_GRIND_DISTANCE,  "",         5,    90},
    {"KICKER WALL",  "PAINT SCRAPER",        CH_TRICK_AT_SPOT,   "WALLRIDE", 1,    90},
    {"KICKER WALL",  "KICK THE BRICKS",      CH_SCORE_IN_TIME,   "",         2500, 45},
};

const char* typeWord(ChallengeType t) {
    switch (t) {
    case CH_SCORE_IN_TIME: return "SCORE";
    case CH_TRICK_AT_SPOT: return "LAND";
    case CH_GRIND_DISTANCE: return "GRIND";
    case CH_MANUAL_DISTANCE: return "MANUAL";
    case CH_SLAM_SCORE: return "SLAM";
    case CH_COMBO_LENGTH: return "COMBO";
    }
    return "";
}

} // namespace

void ChallengeSet::build(const std::vector<Spot>& spots) {
    list.clear();
    spotPos.clear();
    spotName.clear();
    active = -1; timeLeft = 0; progress = 0;
    lastIdx = -1; lastResult = CR_NONE; bannerT = 0; pending = CR_NONE;
    for (int i = 0; i < (int)spots.size(); i++) {
        spotPos.push_back(spots[i].pos);
        spotName.push_back(spots[i].name);
        int n = 0;
        for (const ChallengeDef& d : kDefs) {
            if (std::strcmp(d.spot, spots[i].name) != 0) continue;
            list.push_back({d.name, i, d.type, d.trick, d.target, d.timeLimit});
            n++;
        }
        if (n == 0) {   // unknown spot (layout changed): generic pair
            list.push_back({"SPOT SPRINT", i, CH_SCORE_IN_TIME, "", 2500, 60});
            list.push_back({"SPOT STRING", i, CH_COMBO_LENGTH, "", 3, 90});
        }
    }
}

void ChallengeSet::start(int i) {
    if (i < 0 || i >= (int)list.size()) return;
    if (active >= 0) abort();
    active = i;
    list[i].state = CS_ACTIVE;
    timeLeft = list[i].timeLimit;
    progress = 0;
    bannerT = 0;
    lastResult = CR_NONE;
    failReason = "";
    spotDist = 0;
}

void ChallengeSet::abort() {
    if (active < 0) return;
    Challenge& c = list[active];
    c.state = c.beaten ? CS_DONE : CS_OPEN;
    lastIdx = active;
    lastResult = CR_NONE;
    bannerT = 0;
    active = -1;
}

void ChallengeSet::finish(ChallengeResult r) {
    Challenge& c = list[active];
    c.bestValue = std::max(c.bestValue, progress);
    if (r == CR_SUCCESS) c.beaten = true;
    c.state = c.beaten ? CS_DONE : CS_OPEN;
    lastIdx = active;
    lastResult = r;
    bannerT = BANNER_TIME;
    pending = r;
    active = -1;
}

void ChallengeSet::update(float dt) {
    if (bannerT > 0) bannerT = std::max(0.f, bannerT - dt);
    if (active < 0) return;
    timeLeft -= dt;
    if (timeLeft <= 0) { timeLeft = 0; failReason = "TIME UP"; finish(CR_FAIL); }
}

void ChallengeSet::track(const Vec3& pos) {
    if (active < 0) return;
    const Vec3& sp = spotPos[list[active].spot];
    spotDist = std::hypot(pos.x - sp.x, pos.z - sp.z);
    if (spotDist > AREA_RADIUS) { failReason = "LEFT THE SPOT"; finish(CR_FAIL); }
}

void ChallengeSet::raise(float v) {
    if (active < 0) return;
    progress = std::max(progress, v);
    if (progress >= list[active].target) finish(CR_SUCCESS);
}

void ChallengeSet::onTrick(const std::string& name, int pts, const Vec3& pos) {
    (void)pts;
    if (active < 0) return;
    const Challenge& c = list[active];
    if (c.type != CH_TRICK_AT_SPOT || name.find(c.trick) == std::string::npos) return;
    const Vec3& sp = spotPos[c.spot];
    if (std::hypot(pos.x - sp.x, pos.z - sp.z) > SPOT_RADIUS) return;
    raise(progress + 1);
}

void ChallengeSet::onLand(int linePoints, int lineTricks) {
    if (active < 0) return;
    const Challenge& c = list[active];
    if (c.type == CH_SCORE_IN_TIME) raise(progress + (float)linePoints);
    else if (c.type == CH_COMBO_LENGTH) raise((float)lineTricks);
}

void ChallengeSet::onGrind(float dist) {
    if (active >= 0 && list[active].type == CH_GRIND_DISTANCE) raise(dist);
}

void ChallengeSet::onManual(float dist) {
    if (active >= 0 && list[active].type == CH_MANUAL_DISTANCE) raise(dist);
}

void ChallengeSet::onSlam(int score) {
    if (active >= 0 && list[active].type == CH_SLAM_SCORE) raise((float)score);
}

int ChallengeSet::doneCount() const {
    int n = 0;
    for (auto& c : list) n += c.beaten ? 1 : 0;
    return n;
}

int ChallengeSet::spotDone(int spot, int* total) const {
    int n = 0, t = 0;
    for (auto& c : list) {
        if (c.spot != spot) continue;
        t++;
        n += c.beaten ? 1 : 0;
    }
    if (total) *total = t;
    return n;
}

std::vector<int> ChallengeSet::byDistance(const Vec3& pos) const {
    std::vector<int> idx(list.size());
    for (size_t i = 0; i < idx.size(); i++) idx[i] = (int)i;
    auto dist = [&](int i) {
        const Vec3& p = spotPos[list[i].spot];
        return std::hypot(p.x - pos.x, p.z - pos.z);
    };
    std::stable_sort(idx.begin(), idx.end(), [&](int a, int b) { return dist(a) < dist(b); });
    return idx;
}

std::string ChallengeSet::progressText(int i, float v) const {
    char b[96];
    const Challenge& c = list[i];
    switch (c.type) {
    case CH_GRIND_DISTANCE:
    case CH_MANUAL_DISTANCE:
        std::snprintf(b, sizeof b, "%s %.1f / %.0f M", typeWord(c.type), v, c.target);
        break;
    case CH_TRICK_AT_SPOT:
        std::snprintf(b, sizeof b, "%s %s %d / %d", typeWord(c.type), c.trick, (int)v, (int)c.target);
        break;
    case CH_COMBO_LENGTH:
        std::snprintf(b, sizeof b, "%s %d / %d TRICKS", typeWord(c.type), (int)v, (int)c.target);
        break;
    default:
        std::snprintf(b, sizeof b, "%s %d / %d", typeWord(c.type), (int)v, (int)c.target);
        break;
    }
    return b;
}

std::string ChallengeSet::goalText(int i) const {
    char b[128];
    const Challenge& c = list[i];
    int t = (int)c.timeLimit;
    switch (c.type) {
    case CH_SCORE_IN_TIME:
        std::snprintf(b, sizeof b, "BANK %d POINTS IN %d S", (int)c.target, t); break;
    case CH_TRICK_AT_SPOT:
        std::snprintf(b, sizeof b, "LAND A %s HERE %dX IN %d S", c.trick, (int)c.target, t); break;
    case CH_GRIND_DISTANCE:
        std::snprintf(b, sizeof b, "GRIND OR SLIDE %.0f M IN ONE GO", c.target); break;
    case CH_MANUAL_DISTANCE:
        std::snprintf(b, sizeof b, "MANUAL %.0f M IN ONE GO", c.target); break;
    case CH_SLAM_SCORE:
        std::snprintf(b, sizeof b, "TAKE A SLAM OF %d OR MORE", (int)c.target); break;
    case CH_COMBO_LENGTH:
        std::snprintf(b, sizeof b, "LAND A LINE OF %d TRICKS", (int)c.target); break;
    }
    return b;
}
