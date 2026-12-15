// EA Skate 3 Core Gameplay & Physics Simulation Orchestrator.
// Implements 3-scheme controls + Flick-It, 4-stance skating, wheel-aligned carving,
// powerslides, reverts, 3D transition/bowl/mega-ramp/downhill physics & pumping, 64+ flip/stance
// combos, late flips, fingerflips, darkcatch/darkslide, body varials, hippie jumps,
// footplants, 15 grabs, 15 grinds/slides w/ slope gravity & chained edges, manuals,
// coping lip tricks, 15-joint articulated XPBD ragdoll Hall of Meat, off-board walk + Caveman,
// 6-district Own-The-Spot challenges, 28-gap discovery checklist, Easy/Normal/Hardcore modes,
// GameSettings integration, camera, zero-alloc particles, and audio telemetry.
#include "game.h"
#include "living_world.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>

static constexpr float GRAV = 14.8f;
static constexpr float PUSH_ACCEL = 7.4f;
static constexpr float PUSH_CAP = 10.6f;
static constexpr float SPRINT_PUSH_CAP = 12.6f;
static constexpr float MAX_SPEED = 38.0f; // allows 100+ km/h Observatory Hill Deathrace & Dam Spillway!
static constexpr float BOARD_RIDE_H = 0.088f;
static constexpr float WALK_SPEED = 3.6f;
static constexpr float SPRINT_WALK_SPEED = 6.8f;
static constexpr float WALK_JUMP_VEL = 5.8f;
static constexpr float STEP_WALK = 0.72f;
static constexpr float THROW_DOWN_DUR = 0.35f;
static constexpr int   NUM_DISTRICTS = HudTelemetry::MAX_DISTRICTS;

const char* Game::dropperKindName(int kind) {
    switch (((kind % 5) + 5) % 5) {
    case 0:  return "KICKER";
    case 1:  return "QUARTERPIPE";
    case 2:  return "FLATBAR";
    case 3:  return "LEDGE";
    case 4:  return "FUNBOX";
    default: return "KICKER";
    }
}

Game::DifficultyParams Game::diffParams() const {
    DifficultyParams d;
    if (m_difficulty == 0) {
        // EASY: forgiving Skate 3 arcade feel
        d.popMul        = 1.12f;
        d.grindSnapDist = 0.68f;
        d.catchPhaseMin = 0.62f;
        d.balWobbleMul  = 0.72f;
        d.landCosMin    = 0.14f;
        d.impactFlatMax = 21.5f;
        d.impactRampMax = 29.0f;
        d.wallBailSpeed = 10.8f;
        d.pumpMul       = 1.22f;
    } else if (m_difficulty == 2) {
        // HARDCORE: authentic Skate 3 simulation realism
        d.popMul        = 0.88f;
        d.grindSnapDist = 0.38f;
        d.catchPhaseMin = 0.84f;
        d.balWobbleMul  = 1.38f;
        d.landCosMin    = 0.42f;
        d.impactFlatMax = 14.2f;
        d.impactRampMax = 21.0f;
        d.wallBailSpeed = 6.8f;
        d.pumpMul       = 0.96f;
    } else {
        // NORMAL: classic Skate 3 balance
        d.popMul        = 1.00f;
        d.grindSnapDist = 0.56f;
        d.catchPhaseMin = 0.74f;
        d.balWobbleMul  = 1.00f;
        d.landCosMin    = 0.24f;
        d.impactFlatMax = 18.0f;
        d.impactRampMax = 25.0f;
        d.wallBailSpeed = 8.2f;
        d.pumpMul       = 1.08f;
    }
    return d;
}

void Game::initDistrictSpots(const World& world) {
    struct SpotDef {
        const char* name;
        const char* spot;
        int own;
        int kill;
    };
    static const SpotDef kSpots[NUM_DISTRICTS] = {
        {"DOWNTOWN CARVERTON", "CIVIC 12-STAIR & PLAZA",     1500, 4000},
        {"UNIVERSITY & DITCH", "SPILLWAY CONCRETE DITCH",    2000, 5000},
        {"MEMORIAL SKATEPARK", "CLOVER & KIDNEY BOWLS",      2500, 6000},
        {"MEGA PARK & QUARRY", "SUPER ULTRA MEGA GAP",       3500, 8000},
        {"WATERFRONT & PIER",  "BOARDWALK PIER & LOT",       1800, 4500},
        {"OBSERVATORY HILL",   "OBSERVATORY DEATHRACE",      2500, 6500},
        {"CARVERTON DAM",      "38M HYDRO SPILLWAY DROP",    3200, 7500},
        {"INDUSTRIAL HARBOR",  "DRYDOCK SHIP & BARGE",       2600, 6500},
        {"SUNSET SUBURBS",     "BACKYARD POOLS & THE BURBS", 2200, 5500},
        {"PELICAN ISLAND",     "LIGHTHOUSE & SEA-CAVE",      2400, 6000}
    };
    for (int i = 0; i < NUM_DISTRICTS; i++) {
        m_districts[i] = DistrictStatus{};
        std::snprintf(m_districts[i].name, sizeof(m_districts[i].name), "%s", kSpots[i].name);
        std::snprintf(m_districts[i].spotName, sizeof(m_districts[i].spotName), "%s", kSpots[i].spot);
        m_districts[i].ownTarget  = kSpots[i].own;
        m_districts[i].killTarget = kSpots[i].kill;
        m_districts[i].bestScore  = 0;
        m_districts[i].owned      = false;
        m_districts[i].killed     = false;
        m_districts[i].gapsFound  = 0;
        m_districts[i].gapsTotal  = 0;
    }

    const auto& gaps = world.gaps();
    m_gapVisited.assign(gaps.size(), false);
    m_gapDiscovered.assign(gaps.size(), false);
    m_gapDistrictIdx.assign(gaps.size(), 0);
    m_totalGapsFound = 0;

    for (size_t i = 0; i < gaps.size(); i++) {
        Vec3 mid = (gaps[i].mn + gaps[i].mx) * 0.5f;
        int dIdx = world.districtIndexAt(mid.x, mid.z);
        if (dIdx < 0 || dIdx >= NUM_DISTRICTS) dIdx = 0;
        m_gapDistrictIdx[i] = dIdx;
        m_districts[dIdx].gapsTotal++;
    }

    m_activeDistrictIdx = world.districtIndexAt(m_pos.x, m_pos.z);
    if (m_activeDistrictIdx < 0 || m_activeDistrictIdx >= NUM_DISTRICTS) m_activeDistrictIdx = 0;
    std::snprintf(m_districtName, sizeof(m_districtName), "%s", m_districts[m_activeDistrictIdx].name);
    std::snprintf(m_districtSub,  sizeof(m_districtSub),  "%s", m_districts[m_activeDistrictIdx].spotName);
    m_districtBannerTimer = 2.6f;
    m_challengeBanner[0] = '\0';
    m_challengeBannerTimer = 0.0f;
}

void Game::updateDistrictTracking(float dt, const World& world) {
    if (m_districtBannerTimer > 0.0f) {
        m_districtBannerTimer = std::max(0.0f, m_districtBannerTimer - dt);
    }
    if (m_challengeBannerTimer > 0.0f) {
        m_challengeBannerTimer = std::max(0.0f, m_challengeBannerTimer - dt);
    }

    int dIdx = world.districtIndexAt(m_pos.x, m_pos.z);
    if (dIdx < 0 || dIdx >= NUM_DISTRICTS) dIdx = 0;
    if (dIdx != m_activeDistrictIdx) {
        m_activeDistrictIdx = dIdx;
        std::snprintf(m_districtName, sizeof(m_districtName), "%s", m_districts[dIdx].name);
        std::snprintf(m_districtSub,  sizeof(m_districtSub),  "%s", m_districts[dIdx].spotName);
        m_districtBannerTimer = 2.8f;
    }
}

void Game::awardBoardSales(int boards) {
    if (boards <= 0) return;
    m_boardSales += boards;
    static const int kMilestones[4] = {10000, 50000, 250000, 1000000};
    static const char* kLabels[4] = {
        "10,000 BOARDS SOLD!",
        "50,000 BOARDS SOLD!",
        "250,000 BOARDS SOLD!",
        "1,000,000 BOARDS SOLD!"
    };
    while (m_nextMilestoneIdx < 4 && m_boardSales >= kMilestones[m_nextMilestoneIdx]) {
        std::snprintf(m_milestoneBanner, sizeof(m_milestoneBanner), "%s", kLabels[m_nextMilestoneIdx]);
        m_milestoneTimer = 4.2f;
        emitAudio(AUD_MILESTONE, 1.2f);
        m_camera.addFlash(0.32f);
        m_nextMilestoneIdx++;
    }
}

void Game::initScenicPuddles(const World& world) {
    m_decals.clear();
    m_decals.reserve((size_t)(MAX_DYN_DECALS + 8));

    // ~6 scenic coastal & Civic Fountain reflective wet puddles (permanent slots 0..m_puddleCount-1)
    struct PuddleDef {
        float x, z, refY, halfW, halfL, yaw;
    };
    static const PuddleDef kPuddles[6] = {
        { -40.5f,  12.0f, 3.0f, 1.85f, 2.35f,  0.22f }, // Downtown Civic Fountain West splash
        { -25.2f,  11.5f, 3.0f, 1.70f, 2.15f, -0.35f }, // Downtown Civic Fountain East splash
        { -48.5f,  20.5f, 3.0f, 1.55f, 2.10f,  0.55f }, // Downtown Spawn Plaza reflective puddle
        { -14.5f,  96.0f, 3.0f, 2.25f, 2.75f,  0.10f }, // Waterfront Boardwalk coastal spray #1
        {  18.5f,  94.5f, 3.0f, 2.05f, 2.55f, -0.20f }, // Waterfront Boardwalk coastal spray #2
        {  46.0f,   8.0f, 3.0f, 1.75f, 2.20f,  0.40f }  // Memorial Skatepark Plaza puddle
    };

    for (const auto& pd : kPuddles) {
        SupportInfo sup = world.supportInfo(pd.x, pd.z, pd.refY);
        if (sup.normal.y < 0.92f) continue; // only place puddles on flat ground/plazas
        DecalQuad q;
        q.pos    = {pd.x, sup.y + 0.012f, pd.z};
        q.normal = sup.normal;
        q.fwd    = fwdFromYaw(pd.yaw).projectOnPlane(sup.normal).normalized();
        if (q.fwd.len2() < 0.01f) q.fwd = {1.0f, 0.0f, 0.0f};
        q.halfW  = pd.halfW;
        q.halfL  = pd.halfL;
        q.color  = {0.72f, 0.84f, 0.96f, 0.72f};
        q.kind   = 2; // reflective wet puddle
        q.age    = 0.0f;
        m_decals.push_back(q);
    }
    m_puddleCount = m_decals.size();
    m_decalWriteIdx = 0;
}

void Game::emitDecal(const DecalQuad& q) {
    if (!m_decalsEnabled) return;
    size_t maxTotal = m_puddleCount + (size_t)MAX_DYN_DECALS;
    if (m_decals.size() < maxTotal) {
        m_decals.push_back(q);
    } else {
        m_decals[m_puddleCount + m_decalWriteIdx] = q;
        m_decalWriteIdx = (m_decalWriteIdx + 1u) % (size_t)MAX_DYN_DECALS;
    }
}

void Game::updateDecals(float dt) {
    for (size_t i = m_puddleCount; i < m_decals.size(); ++i) {
        m_decals[i].age += dt;
    }
}

void Game::checkCrowdCheer(int trickPts, float airTime) {
    if (m_crowdCheerCooldown > 0.0f) return;
    // Near Memorial Skatepark bleachers (62, 25.4) or inside Memorial / Super Ultra Mega Park!
    float dxB = m_pos.x - 62.0f;
    float dzB = m_pos.z - 25.4f;
    bool nearBleachers = (dxB * dxB + dzB * dzB) < (52.0f * 52.0f);
    bool inEventPark = nearBleachers || (m_activeDistrictIdx == 2) || (m_activeDistrictIdx == 3);
    if (inEventPark && (trickPts >= 650 || airTime >= 0.72f)) {
        m_crowdCheerTrigger = true;
        m_crowdCheerCooldown = 3.6f;
        emitAudio(AUD_CROWD_CHEER, clampf(0.70f + (float)trickPts / 3000.0f, 0.70f, 1.25f));
    }
}

void Game::setRadioStation(int station, bool showBanner) {
    int clamped = ((station % 4) + 4) % 4;
    m_radioStation = clamped;
    static const char* kTrackLabels[4] = {
        "RADIO: OFF",
        "RADIO: SKATE PUNK",
        "RADIO: LO-FI CARVERTON",
        "RADIO: COASTAL SURF"
    };
    std::snprintf(m_radioTrackName, sizeof(m_radioTrackName), "%s", kTrackLabels[clamped]);
    if (showBanner) {
        m_radioBannerTimer = 3.0f;
    }
}

void Game::cycleRadioStation(GameSettings& settings) {
    int nextStation = (m_radioStation + 1) % 4;
    setRadioStation(nextStation, true);
    settings.audio.radioStation = m_radioStation;
}

void Game::toggleObjectDropper() {
    m_dropperActive = !m_dropperActive;
    if (m_dropperActive) {
        m_dropperYaw = m_yaw;
        m_powersliding = false;
        m_reverting = false;
        m_skitching = false;
        m_skitchPrompt = false;
        m_skitchCarIdx = -1;
        m_wallriding = false;
        m_crouch = 0.0f;
        m_speedTuck = 0.0f;
        if (m_state == S_MANUAL) {
            m_state = S_GROUND;
            m_manualPitch = 0.0f;
            m_balance = m_balVel = 0.0f;
        }
        m_camera.setDropperMode(true);
        m_line.setNotice(std::string("OBJECT DROPPER: ") + dropperKindName(m_dropperKind), 1.6f);
    } else {
        m_camera.setDropperMode(false);
        m_line.setNotice("OBJECT DROPPER CLOSED", 1.1f);
    }
}

void Game::startMode(int modeIdx, World& world) {
    int mode = (modeIdx < 0) ? 0 : (modeIdx > 3 ? 3 : modeIdx);
    m_dropperActive = false;
    m_camera.setDropperMode(false);
    m_manualSlowMo = false;
    m_skitching = false;
    m_skitchPrompt = false;
    m_skitchCarIdx = -1;
    m_wallriding = false;

    if (mode == 0) {
        m_activeMode = 0;
        m_modeTimer = 0.0f;
        m_raceGate = 0;
        m_raceGateTotal = 0;
        m_line.setNotice("FREE SKATE", 1.5f);
        return;
    }

    if (mode == 1) {
        // Timed Own-The-Spot 60s in active district!
        int d = (m_activeDistrictIdx >= 0 && m_activeDistrictIdx < NUM_DISTRICTS) ? m_activeDistrictIdx : 0;
        warpToDistrict(d, world);
        m_activeMode = 1;
        m_modeTimer = 60.0f;
        m_raceGate = 0;
        m_raceGateTotal = 0;
        std::snprintf(m_challengeBanner, sizeof(m_challengeBanner),
                      "OWN THE SPOT (60S): %s", m_districts[d].spotName);
        m_challengeBannerTimer = 3.2f;
        emitAudio(AUD_GATE_PASS, 0.95f);
        return;
    }

    if (mode == 2) {
        // Observatory Hill Timed Deathrace (Warp #6 = index 5)
        warpToDistrict(5, world);
        m_activeMode = 2;
        m_modeTimer = 0.0f;
        m_raceGate = 0;
        m_raceGateTotal = (int)world.deathraceGates().size();
        Vec3 launchDir = fwdFromYaw(m_yaw).projectOnPlane(m_supNormal).normalized();
        if (launchDir.len2() < 0.01f) launchDir = fwdFromYaw(m_yaw);
        m_vel = launchDir * 6.5f;
        std::snprintf(m_challengeBanner, sizeof(m_challengeBanner),
                      "OBSERVATORY DEATHRACE — GO!");
        m_challengeBannerTimer = 2.8f;
        emitAudio(AUD_GATE_PASS, 1.0f);
        return;
    }

    // Mode 3: Hall of Meat Challenge (Mega Park 15m roll-in = Warp #4 / index 3)
    warpToDistrict(3, world);
    m_activeMode = 3;
    m_modeTimer = 0.0f;
    m_raceGate = 0;
    m_raceGateTotal = 0;
    Vec3 rollDir = fwdFromYaw(m_yaw).projectOnPlane(m_supNormal).normalized();
    if (rollDir.len2() < 0.01f) rollDir = fwdFromYaw(m_yaw);
    m_vel = rollDir * 7.2f;
    std::snprintf(m_challengeBanner, sizeof(m_challengeBanner),
                  "HALL OF MEAT — LAUNCH & SLAM [BACKSPACE]!");
    m_challengeBannerTimer = 3.2f;
    emitAudio(AUD_MULT_UP, 0.95f);
}

void Game::updateObjectDropper(float rawDt, World& world, LivingWorld* living, const MaterialLibrary* mats) {
    const InputState& in = m_input.state();
    if (!m_dropperActive) {
        if (living) {
            living->setDropperPreview(false, m_dropperKind, m_dropperPos, m_dropperYaw);
        }
        m_camera.setDropperMode(false);
        return;
    }

    m_camera.setDropperMode(true);

    // Cycle prop via [ / ] or Mouse Wheel
    int cycle = in.dropperCycleDir;
    if (in.zoomDelta > 0.1f) cycle += 1;
    else if (in.zoomDelta < -0.1f) cycle -= 1;
    if (cycle != 0) {
        m_dropperKind = (((m_dropperKind + cycle) % 5) + 5) % 5;
        m_line.setNotice(std::string("DROPPER: ") + dropperKindName(m_dropperKind), 1.2f);
    }

    // Rotate preview yaw smoothly via Q / E
    if (in.grabLeftHeld)  m_dropperYaw = wrapAngle(m_dropperYaw - 1.95f * rawDt);
    if (in.grabRightHeld) m_dropperYaw = wrapAngle(m_dropperYaw + 1.95f * rawDt);

    // Anchor preview 4.5m ahead of skater snapped onto world support surface
    Vec3 ahead = m_pos + fwdFromYaw(m_yaw) * 4.5f;
    ahead.y = world.supportHeight(ahead.x, ahead.z, m_pos.y + 3.0f);
    m_dropperPos = ahead;

    // Place prop via Enter or LMB click
    if (in.dropperPlacePressed || in.lmbClickPressed) {
        if (mats != nullptr) {
            if (world.dynamicPropCount() < World::MAX_DYNAMIC_PROPS) {
                world.addDynamicProp(m_dropperKind, m_dropperPos, m_dropperYaw, *mats);
                emitAudio(AUD_PROP_DROP, 1.0f);
                emitDust(m_dropperPos + Vec3(0.0f, 0.10f, 0.0f), 10, 1.4f);
                m_camera.addShake(0.22f);
                m_line.setNotice(std::string("DROPPED ") + dropperKindName(m_dropperKind) + "!", 1.3f);
            } else {
                m_line.setNotice("MAX 16 PROPS [X TO CLEAR]", 1.4f);
            }
        }
    }

    // Clear all dropped props via X or Backspace
    if (in.dropperClearPressed || in.manualBailPressed) {
        if (world.dynamicPropCount() > 0) {
            world.clearDynamicProps();
            emitAudio(AUD_MARKER_TELEPORT, 0.75f);
            m_line.setNotice("CLEARED DROPPED PROPS", 1.3f);
        }
    }

    if (living) {
        living->setDropperPreview(true, m_dropperKind, m_dropperPos, m_dropperYaw);
    }
}

void Game::updateActiveMode(float rawDt, const World& world) {
    if (m_activeMode == 1) {
        // Timed Own-The-Spot 60s countdown
        m_modeTimer -= rawDt;
        if (m_modeTimer <= 0.0f) {
            m_modeTimer = 0.0f;
            if (m_state != S_BAIL) {
                int banked = m_line.bankNow();
                if (banked > 0) {
                    evaluateSpotScore(banked);
                    awardBoardSales(banked * 3);
                }
            }
            int d = (m_activeDistrictIdx >= 0 && m_activeDistrictIdx < NUM_DISTRICTS) ? m_activeDistrictIdx : 0;
            if (m_districts[d].killed) {
                std::snprintf(m_challengeBanner, sizeof(m_challengeBanner),
                              "TIME UP — SPOT KILLED: %s!", m_districts[d].spotName);
                emitAudio(AUD_MILESTONE, 1.15f);
            } else if (m_districts[d].owned) {
                std::snprintf(m_challengeBanner, sizeof(m_challengeBanner),
                              "TIME UP — SPOT OWNED: %s!", m_districts[d].spotName);
                emitAudio(AUD_MILESTONE, 1.0f);
            } else {
                std::snprintf(m_challengeBanner, sizeof(m_challengeBanner),
                              "TIME UP — OWN TARGET: %d PTS", m_districts[d].ownTarget);
                emitAudio(AUD_TRICK_CHIME, 0.85f);
            }
            m_challengeBannerTimer = 3.8f;
            m_activeMode = 0;
        }
    } else if (m_activeMode == 2) {
        // Observatory Hill Timed Deathrace
        m_modeTimer += rawDt;
        const auto& gates = world.deathraceGates();
        m_raceGateTotal = (int)gates.size();
        if (m_raceGate >= 0 && m_raceGate < m_raceGateTotal) {
            const RaceGate& g = gates[(size_t)m_raceGate];
            Vec3 gf{g.fwd.x, 0.0f, g.fwd.z};
            if (gf.len2() < 1e-4f) gf = {1.0f, 0.0f, 0.0f};
            else gf = gf.normalized();
            Vec3 gr{-gf.z, 0.0f, gf.x};
            Vec3 d = m_pos - g.pos;
            float along = d.x * gf.x + d.z * gf.z;
            float lat   = std::fabs(d.x * gr.x + d.z * gr.z);
            float maxLat = std::max(g.halfWidth + 2.6f, 7.8f);

            if (std::fabs(d.y) < 6.0f && lat <= maxLat && std::fabs(along) <= 5.2f) {
                m_raceGate++;
                emitAudio(AUD_GATE_PASS, 1.05f);
                m_camera.addFlash(0.16f);

                // Gate pass speed boost along racing line!
                float curSpd = m_vel.len();
                float boosted = clampf(std::max(curSpd + 3.4f, 16.0f), 16.0f, MAX_SPEED);
                Vec3 boostDir = (m_vel.len2() > 1.0f)
                              ? (m_vel.normalized() * 0.65f + gf * 0.35f).normalized()
                              : gf;
                if (m_state == S_GROUND) {
                    boostDir = boostDir.projectOnPlane(m_supNormal).normalized();
                }
                m_vel = boostDir * boosted;

                if (m_raceGate >= m_raceGateTotal) {
                    // DEATHRACE COMPLETE!
                    m_lastRaceTime = m_modeTimer;
                    bool newBest = (m_bestRaceTime <= 0.0f || m_modeTimer < m_bestRaceTime);
                    if (newBest) m_bestRaceTime = m_modeTimer;

                    int bonusBoards = 40000 + (newBest ? 25000 : 0) + (m_modeTimer < 42.0f ? 20000 : 0);
                    awardBoardSales(bonusBoards);
                    if (m_line.recordTrick("DEATHRACE FINISH", "DEATHRACE_FINISH", 2500, true)) {
                        emitAudio(AUD_MULT_UP, 1.1f);
                    }
                    std::snprintf(m_challengeBanner, sizeof(m_challengeBanner),
                                  newBest ? "DEATHRACE NEW BEST: %.2fS!" : "DEATHRACE FINISH: %.2fS!",
                                  m_modeTimer);
                    m_challengeBannerTimer = 4.2f;
                    emitAudio(AUD_MILESTONE, 1.25f);
                    emitAudio(AUD_CROWD_CHEER, 1.15f);
                    m_crowdCheerTrigger = true;
                    m_activeMode = 0;
                } else {
                    std::string gn = "GATE " + std::to_string(m_raceGate) + "/" + std::to_string(m_raceGateTotal);
                    m_line.recordTrick(gn, "RACE_GATE", 400, false);
                    m_line.setNotice(gn + " — BOOST!", 1.2f);
                }
            }
        }
    }
}

bool Game::checkTrafficCollision(const World& world, LivingWorld* living) {
    if (!living || !m_trafficEnabled || m_skitching || m_skitchImmunityTimer > 0.0f || m_dropperActive) {
        return false;
    }
    float impactSpd = 0.0f;
    bool honk = false;
    if (living->collideCar(m_pos, m_vel, 0.42f, impactSpd, honk)) {
        if (honk) emitAudio(AUD_CAR_HONK, 1.0f);
        if (impactSpd > 5.2f) {
            emitAudio(AUD_CAR_HONK, 1.2f);
            Vec3 hitDir = (m_vel.len2() > 0.04f) ? m_vel.normalized() : -fwdFromYaw(m_yaw);
            triggerBail("HIT BY TRAFFIC!", hitDir, world);
            return true;
        }
        m_camera.addShake(0.28f);
    }
    return false;
}

void Game::evaluateSpotScore(int linePts) {
    if (linePts <= 0) return;
    int d = (m_activeDistrictIdx >= 0 && m_activeDistrictIdx < NUM_DISTRICTS) ? m_activeDistrictIdx : 0;
    DistrictStatus& ds = m_districts[d];
    if (linePts > ds.bestScore) ds.bestScore = linePts;

    if (!ds.owned && ds.bestScore >= ds.ownTarget) {
        ds.owned = true;
        std::snprintf(m_challengeBanner, sizeof(m_challengeBanner),
                      "SPOT OWNED: %s", ds.spotName);
        m_challengeBannerTimer = 3.2f;
        emitAudio(AUD_MULT_UP, 1.1f);
        awardBoardSales(15000);
        checkCrowdCheer(2000, 1.0f);
    }
    if (!ds.killed && ds.bestScore >= ds.killTarget) {
        ds.killed = true;
        std::snprintf(m_challengeBanner, sizeof(m_challengeBanner),
                      "SPOT KILLED: %s!", ds.spotName);
        m_challengeBannerTimer = 3.8f;
        emitAudio(AUD_MILESTONE, 1.25f);
        awardBoardSales(35000);
        checkCrowdCheer(4000, 1.2f);
    }
}

void Game::init(const World& world) {
    GameSettings defaults;
    init(world, defaults);
}

void Game::init(const World& world, const GameSettings& settings) {
    m_input.init();
    m_flick.reset();
    m_line.resetAll();
    m_ragdoll.reset();

    m_pos = world.spawnPos();
    m_yaw = world.spawnYaw();
    m_bodyYaw = m_yaw;
    SupportInfo sup = world.supportInfo(m_pos.x, m_pos.z, m_pos.y + 1.5f);
    m_pos.y = sup.y;
    m_groundY = sup.y;
    m_supNormal = sup.normal;
    m_prevNormalY = sup.normal.y;
    m_curSurf = sup.surf;
    m_onTransition = sup.onRamp || sup.onBowl || sup.normal.y < 0.92f;

    m_vel = {0, 0, 0};
    m_horizSpeed = 0.0f;
    m_state = S_GROUND;
    m_baseStance = STANCE_REGULAR;
    m_isSwitch = false;
    m_isFakie = false;

    m_wheelSpin = 0.0f;
    m_truckSteer = 0.0f;
    m_lean = 0.0f;
    m_landingSquat = 0.0f;
    m_landingSquatVel = 0.0f;
    m_boardFlex = 0.0f;
    m_boardFlexVel = 0.0f;
    m_pumpSquat = 0.0f;
    m_speedTuck = 0.0f;
    m_windmilling = 0.0f;
    m_pushImpulse = 0.0f;
    m_flickAnkle = 0.0f;
    m_footShuffle = 0.0f;
    m_carveLean = 0.0f;
    m_standUpBlend = 0.0f;

    m_crouch = 0.0f;
    m_crouchVis = 0.0f;
    m_spinWindup = 0.0f;
    m_pushTimer = 0.0f;
    m_mongoPush = false;
    m_landingImpact = 0.0f;
    m_popTimer = 0.0f;
    m_powersliding = false;
    m_slideYaw = 0.0f;
    m_reverting = false;
    m_revertTimer = 0.0f;
    m_revertSaveWindow = 0.0f;
    m_offBoardCooldown = 0.0f;
    m_rollbackCooldown = 0.0f;
    m_fakieRollbackTimer = 0.0f;

    m_wallriding = false;
    m_wallrideTimer = 0.0f;
    m_wallrideCooldown = 0.0f;
    m_wallrideNormal = {1.0f, 0.0f, 0.0f};
    m_wallrideSide = 0.0f;

    m_skitchPrompt = false;
    m_skitching = false;
    m_skitchCarIdx = -1;
    m_skitchTime = 0.0f;
    m_skitchSpeed = 0.0f;
    m_skitchCooldown = 0.0f;
    m_skitchImmunityTimer = 0.0f;
    m_skitchLateralOff = 0.0f;

    m_airTime = 0.0f;
    m_fallStartY = m_pos.y;
    m_totalAirSpin = 0.0f;
    m_activeFlip = FLIP_NONE;
    m_flipPhase = 0.0f;
    m_flipCaught = false;
    m_flipScored = false;
    m_lateFlipDone = false;
    m_darkcatch = false;
    m_boardRoll = m_boardSpin = m_boardPitch = m_boardLift = 0.0f;
    m_bodyVarialActive = false;
    m_bodyVarialPhase = 0.0f;
    m_bodyVarialOffset = 0.0f;
    m_grab = GRAB_NONE;
    m_scoredGrab = GRAB_NONE;
    m_grabBlend = 0.0f;
    m_footplantCooldown = 0.0f;
    m_bufferedFlip = FLIP_NONE;
    m_bufferedFlipTimer = 0.0f;
    m_hippieJump = false;

    m_noseManual = false;
    m_manualPitch = 0.0f;
    m_manualTime = 0.0f;

    m_grindEdge = -1;
    m_grindLockoutEdge = -1;
    m_grindLockoutTimer = 0.0f;
    m_grindKind = GRIND_NONE;
    m_lipEdge = -1;
    m_lipKind = LIP_NONE;
    m_balance = 0.0f;
    m_balVel = 0.0f;

    m_walkPhase = 0.0f;
    m_walkSpeed = 0.0f;
    m_walkGrounded = true;
    m_sprintingOnFoot = false;
    m_throwDownBlend = 0.0f;

    m_bailPose = BAIL_RAGDOLL;
    m_slowMoTimer = 0.0f;
    m_manualSlowMo = false;
    m_timeScale = 1.0f;

    m_boardSales = 0;
    m_nextMilestoneIdx = 0;
    m_milestoneBanner[0] = '\0';
    m_milestoneTimer = 0.0f;

    m_discoveredSecretsMask = 0u;
    m_secretsFound = 0;
    m_secretBanner[0] = '\0';
    m_secretBannerTimer = 0.0f;

    m_activeMode = 0;
    m_modeTimer = 0.0f;
    m_raceGate = 0;
    m_raceGateTotal = (int)world.deathraceGates().size();
    m_bestRaceTime = 0.0f;
    m_lastRaceTime = 0.0f;

    m_dropperActive = false;
    m_dropperKind = 0;
    m_dropperYaw = m_yaw;
    m_dropperPos = m_pos + fwdFromYaw(m_yaw) * 4.5f;

    m_skidDecalAcc = 0.0f;
    m_grindDecalAcc = 0.0f;
    m_crowdCheerTrigger = false;
    m_crowdCheerCooldown = 0.0f;
    m_radioTrackName[0] = '\0';
    m_radioBannerTimer = 0.0f;

    m_hasMarker = false;
    m_markerPos = m_pos;
    m_markerYaw = m_yaw;

    m_showGuide = false;
    m_paused = false;
    m_pendingMenuToggle = false;
    m_pendingGuideToggle = false;
    m_wantsQuit = false;
    m_fpsSmoothed = 60.0f;

    m_particles.clear();
    m_particles.reserve(256);
    m_audioEvents.clear();
    m_audioEvents.reserve(32);

    m_camera.init(m_pos, m_yaw);
    m_radioStation = -1; // force initial radio track label sync in applySettings
    applySettings(settings);
    m_camera.snapBehind(m_pos, m_yaw);
    initDistrictSpots(world);
    initScenicPuddles(world);
    syncOutputs(world, nullptr);
}

void Game::setTestState(const Vec3& pos, const Vec3& vel, float yaw, const World& world, SkaterState state) {
    m_pos = pos;
    m_vel = vel;
    m_yaw = wrapAngle(yaw);
    m_bodyYaw = m_yaw;
    m_state = state;
    SupportInfo sup = world.supportInfo(m_pos.x, m_pos.z, m_pos.y + 1.5f);
    if (state == S_GROUND || state == S_WALK) {
        m_pos.y = sup.y;
        m_walkGrounded = true;
    }
    m_groundY = sup.y;
    m_supNormal = sup.normal;
    m_prevNormalY = sup.normal.y;
    m_curSurf = sup.surf;
    m_onTransition = sup.onRamp || sup.onBowl || sup.normal.y < 0.96f;
    m_horizSpeed = std::hypot(m_vel.x, m_vel.z);
    m_isSwitch = false;
    m_isFakie = false;
    m_rollbackCooldown = 0.0f;
    m_fakieRollbackTimer = 0.0f;
    m_offBoardCooldown = 0.0f;
    m_sprintingOnFoot = false;
    m_throwDownBlend = 0.0f;
    m_airTime = (state == S_AIR) ? 0.25f : 0.0f;
    m_fallStartY = m_pos.y;
    m_totalAirSpin = 0.0f;
    m_activeFlip = FLIP_NONE;
    m_flipCaught = true;
    m_grab = GRAB_NONE;
    m_darkcatch = false;
    m_powersliding = false;
    m_reverting = false;
    m_camera.snapBehind(m_pos, m_yaw);
    syncOutputs(world, nullptr);
}

void Game::applySettings(const GameSettings& settings) {
    m_input.applySettings(settings.gameplay);
    m_camera.applySettings(settings.gameplay);

    m_baseStance        = (settings.gameplay.defaultStance == 1) ? STANCE_GOOFY : STANCE_REGULAR;
    int td              = settings.gameplay.timeOfDay;
    m_tod               = (td == 0) ? TOD_NOON : (td == 2 ? TOD_SUNSET : TOD_GOLDEN);
    m_outfitIdx         = ((settings.gameplay.outfitIdx % 4) + 4) % 4;
    m_deckIdx           = ((settings.gameplay.deckIdx % 4) + 4) % 4;
    m_difficulty        = (settings.gameplay.difficulty < 0) ? 0 : (settings.gameplay.difficulty > 2 ? 2 : settings.gameplay.difficulty);
    m_speedUnit         = (settings.gameplay.speedUnit == 1) ? 1 : 0;
    m_showFlickAnalyzer = settings.gameplay.showFlickAnalyzer;
    m_showTrickFeed     = settings.gameplay.showTrickFeed;
    m_showWhisperHints  = settings.gameplay.showWhisperHints;
    m_trafficEnabled    = settings.gameplay.trafficEnabled;
    m_aiSkatersEnabled  = settings.gameplay.aiSkatersEnabled;
    m_showMinimap       = settings.gameplay.showMinimap;
    m_showFps           = settings.graphics.showFps;
    m_decalsEnabled     = settings.graphics.decalsEnabled;
    m_particleDensity   = clampf(settings.graphics.particleDensity, 0.0f, 1.0f);

    if (!m_trafficEnabled && m_skitching) {
        m_skitching = false;
        m_skitchPrompt = false;
        m_skitchCarIdx = -1;
    }

    m_muted         = settings.audio.muted;
    m_masterVolume  = clampf(settings.audio.masterVolume,  0.0f, 1.0f);
    m_sfxVolume     = clampf(settings.audio.sfxVolume,     0.0f, 1.0f);
    m_rollVolume    = clampf(settings.audio.rollVolume,    0.0f, 1.0f);
    m_ambientVolume = clampf(settings.audio.ambientVolume, 0.0f, 1.0f);
    m_musicVolume   = clampf(settings.audio.musicVolume,   0.0f, 1.0f);

    int wantRadio = ((settings.audio.radioStation % 4) + 4) % 4;
    bool wasUnset = (m_radioStation < 0);
    if (wantRadio != m_radioStation) {
        setRadioStation(wantRadio, !wasUnset || wantRadio > 0);
    }
}

void Game::syncToSettings(GameSettings& settings) const {
    settings.gameplay.defaultStance    = (m_baseStance == STANCE_GOOFY) ? 1 : 0;
    settings.gameplay.defaultCamera    = (int)m_camera.mode();
    settings.gameplay.timeOfDay        = (int)m_tod;
    settings.gameplay.outfitIdx        = m_outfitIdx;
    settings.gameplay.deckIdx          = m_deckIdx;
    settings.gameplay.difficulty       = m_difficulty;
    settings.gameplay.speedUnit        = m_speedUnit;
    settings.gameplay.trafficEnabled   = m_trafficEnabled;
    settings.gameplay.aiSkatersEnabled = m_aiSkatersEnabled;
    settings.gameplay.showMinimap      = m_showMinimap;
    settings.audio.muted               = m_muted;
    settings.audio.radioStation        = (m_radioStation >= 0 && m_radioStation <= 3) ? m_radioStation : 1;
}

void Game::setPerfStats(int drawCalls, int activeTris, float frameMs) {
    m_perfDrawCalls  = drawCalls;
    m_perfActiveTris = activeTris;
    m_perfFrameMs    = frameMs;
}

void Game::setPaused(bool paused) {
    if (m_paused == paused) return;
    m_paused = paused;
    if (m_paused && m_input.isPointerLocked()) {
        m_input.setPointerLock(false);
    }
    m_input.clearTransientState();
}

bool Game::consumeToggleMenu() {
    bool v = m_pendingMenuToggle || m_input.consumeLatchedMenuToggle();
    m_pendingMenuToggle = false;
    // Pressing Esc while Object Dropper is active cleanly exits the dropper instead of pausing!
    if (v && m_dropperActive) {
        m_dropperActive = false;
        m_camera.setDropperMode(false);
        m_line.setNotice("OBJECT DROPPER CLOSED", 1.1f);
        return false;
    }
    return v;
}

bool Game::consumeToggleGuide() {
    bool v = m_pendingGuideToggle || m_input.consumeLatchedGuideToggle();
    m_pendingGuideToggle = false;
    return v;
}

void Game::handleEvent(const SDL_Event& ev, int winW, int winH) {
    m_input.handleEvent(ev, winW, winH);
}

bool Game::effectiveGoofy() const {
    bool baseGoofy = (m_baseStance == STANCE_GOOFY);
    return m_isSwitch ? !baseGoofy : baseGoofy;
}

void Game::emitAudio(AudioEventType t, float intensity) {
    float clamped = clampf(intensity, 0.0f, 1.5f);
    m_audio.pushEvent(t, clamped, m_curSurf, m_grindEdgeType);
    if (m_audioEvents.size() < 32) {
        m_audioEvents.push_back({t, clamped, m_curSurf, m_grindEdgeType});
    }
}

void Game::drainAudioEvents(std::vector<AudioEvent>& out) {
    out.insert(out.end(), m_audioEvents.begin(), m_audioEvents.end());
    m_audioEvents.clear();
}

void Game::emitDust(const Vec3& p, int n, float spread, const Vec3& baseVel, ParticleKind kind) {
    if (m_particleDensity <= 0.01f) return;
    int count = std::max(1, (int)std::round((float)n * m_particleDensity));
    constexpr size_t MAX_PARTICLES = 360;
    for (int i = 0; i < count; i++) {
        if (m_particles.size() >= MAX_PARTICLES) break;
        float a = randf(m_rng) * TAU;
        float r = randf(m_rng) * spread;
        Vec3 v(std::cos(a) * r, randRange(m_rng, 0.25f, 1.35f), std::sin(a) * r);
        Vec3 col{0.76f, 0.74f, 0.70f};
        float size = randRange(m_rng, 0.09f, 0.18f);
        float life = randRange(m_rng, 0.35f, 0.70f);
        if (kind == PART_WAX_CHIP) {
            col = {0.92f, 0.90f, 0.84f};
            size = randRange(m_rng, 0.04f, 0.075f);
            life = randRange(m_rng, 0.25f, 0.45f);
            v.y += 0.8f;
        } else if (kind == PART_SKID_SMOKE) {
            col = {0.86f, 0.86f, 0.84f};
            size = randRange(m_rng, 0.12f, 0.22f);
            life = randRange(m_rng, 0.30f, 0.55f);
        }
        m_particles.push_back({p, v + baseVel * 0.35f, col, life, life, size, kind, false});
    }
}

void Game::emitSparks(const Vec3& p, const Vec3& dir, int n) {
    if (m_particleDensity <= 0.01f) return;
    int count = std::max(1, (int)std::round((float)n * m_particleDensity));
    constexpr size_t MAX_PARTICLES = 360;
    for (int i = 0; i < count; i++) {
        if (m_particles.size() >= MAX_PARTICLES) break;
        Vec3 v = dir * randRange(m_rng, 2.2f, 5.2f)
               + Vec3(randRange(m_rng, -1.0f, 1.0f), randRange(m_rng, 0.5f, 2.2f), randRange(m_rng, -1.0f, 1.0f));
        Vec3 col(1.0f, randRange(m_rng, 0.58f, 0.92f), randRange(m_rng, 0.16f, 0.45f));
        float life = randRange(m_rng, 0.20f, 0.45f);
        float size = randRange(m_rng, 0.045f, 0.085f);
        m_particles.push_back({p, v, col, life, life, size, PART_SPARK, true});
    }
}

void Game::updateParticles(float dt) {
    // O(1) swap-with-back removal -> zero allocations & cache-contiguous iteration!
    for (size_t i = 0; i < m_particles.size(); ) {
        Particle& p = m_particles[i];
        p.life -= dt;
        if (p.life <= 0.0f) {
            m_particles[i] = m_particles.back();
            m_particles.pop_back();
            continue;
        }
        float g = (p.kind == PART_SPARK || p.kind == PART_WAX_CHIP) ? 11.5f : 2.2f;
        float drag = (p.kind == PART_SPARK) ? 0.35f : 1.8f;
        p.vel.y -= g * dt;
        p.vel *= std::max(0.0f, 1.0f - drag * dt);
        p.pos += p.vel * dt;
        if (p.kind == PART_DUST || p.kind == PART_SKID_SMOKE) {
            p.size += dt * 0.24f;
        }
        ++i;
    }
}

void Game::drainParticles(SpriteBatch& batch) {
    for (const auto& p : m_particles) {
        float t = clampf(p.life / std::max(p.maxLife, 1e-4f), 0.0f, 1.0f);
        float alpha = p.additive ? (t * 0.95f) : (t * 0.50f);
        batch.sprite(p.pos, p.size, p.col, alpha, p.additive);
    }
}

// ---- Meta / Session / Warp Actions ----

void Game::setMarkerHere() {
    m_hasMarker = true;
    m_markerPos = m_pos;
    m_markerYaw = m_yaw;
    m_line.setNotice("SESSION MARKER SET", 1.5f);
    emitAudio(AUD_MARKER_SET, 1.0f);
}

void Game::teleportMarker(const World& world) {
    if (!m_hasMarker) {
        m_line.setNotice("NO MARKER SET [M]", 1.4f);
        return;
    }
    // Bug E fix: bank any clean unbanked lineScore instead of discarding it!
    if (m_state != S_BAIL) {
        int banked = m_line.bankNow();
        if (banked > 0) {
            evaluateSpotScore(banked);
            awardBoardSales(banked * 3);
        }
    } else {
        m_line.onBail();
    }

    m_pos = m_markerPos;
    m_yaw = m_markerYaw;
    m_bodyYaw = m_yaw;
    SupportInfo sup = world.supportInfo(m_pos.x, m_pos.z, m_pos.y + 1.5f);
    m_pos.y = sup.y;
    m_groundY = sup.y;
    m_supNormal = sup.normal;
    m_curSurf = sup.surf;
    m_onTransition = sup.onRamp || sup.onBowl || sup.normal.y < 0.92f;
    m_vel = {0, 0, 0};
    m_state = S_GROUND;
    m_isFakie = false;
    m_rollbackCooldown = 0.0f;
    m_fakieRollbackTimer = 0.0f;
    m_sprintingOnFoot = false;
    m_throwDownBlend = 0.0f;
    m_ragdoll.reset();
    m_grindEdge = -1;
    m_lipEdge = -1;
    m_hippieJump = false;
    m_darkcatch = false;
    m_powersliding = false;
    m_reverting = false;
    m_wallriding = false;
    m_skitching = false;
    m_skitchPrompt = false;
    m_skitchCarIdx = -1;
    m_crouch = 0.0f;
    m_speedTuck = 0.0f;
    m_balance = m_balVel = 0.0f;
    m_slowMoTimer = 0.0f;
    m_manualSlowMo = false;
    m_timeScale = 1.0f;
    m_camera.snapBehind(m_pos, m_yaw);
    m_camera.addFlash(0.28f);
    m_line.setNotice("SESSION MARKER", 1.1f);
    emitAudio(AUD_MARKER_TELEPORT, 1.0f);
}

void Game::warpToDistrict(int idx, const World& world) {
    const auto& warps = world.warpPoints();
    Vec3 targetPos = world.spawnPos();
    float targetYaw = world.spawnYaw();
    const char* warpLabel = "DOWNTOWN CARVERTON";

    if (!warps.empty()) {
        int clamped = (idx < 0) ? 0 : (idx >= (int)warps.size() ? (int)warps.size() - 1 : idx);
        const WarpPoint& wp = warps[(size_t)clamped];
        targetPos = wp.pos;
        targetYaw = wp.yaw;
        warpLabel = (wp.name && wp.name[0]) ? wp.name : ((wp.district && wp.district[0]) ? wp.district : "PORT CARVERTON");
    }

    // Bug E permanent fix: cleanly bank any active unbanked line score (e.g. SUPER ULTRA MEGA GAP +2000)!
    if (m_state != S_BAIL) {
        int banked = m_line.bankNow();
        if (banked > 0) {
            evaluateSpotScore(banked);
            awardBoardSales(banked * 3);
        }
    } else {
        m_line.onBail();
    }

    m_pos = targetPos;
    m_yaw = targetYaw;
    m_bodyYaw = targetYaw;
    SupportInfo sup = world.supportInfo(m_pos.x, m_pos.z, m_pos.y + 3.0f);
    m_pos.y = sup.y;
    m_groundY = sup.y;
    m_supNormal = sup.normal;
    m_prevNormalY = sup.normal.y;
    m_curSurf = sup.surf;
    m_onTransition = sup.onRamp || sup.onBowl || sup.normal.y < 0.96f;

    // Bug D permanent fix: when warping onto a curved bowl/ramp drop-in transition
    // (e.g., Clover Bowl Warp #3), give a smooth initial tangent drop-in roll!
    if (sup.onBowl || (sup.onRamp && sup.normal.y < 0.96f)) {
        Vec3 dropDir = fwdFromYaw(m_yaw).projectOnPlane(sup.normal).normalized();
        if (dropDir.len2() < 0.01f) dropDir = fwdFromYaw(m_yaw);
        m_vel = dropDir * 4.2f;
    } else {
        m_vel = {0, 0, 0};
    }

    m_state = S_GROUND;
    m_isFakie = false;
    m_rollbackCooldown = 0.0f;
    m_fakieRollbackTimer = 0.0f;
    m_sprintingOnFoot = false;
    m_throwDownBlend = 0.0f;
    m_ragdoll.reset();
    m_grindEdge = -1;
    m_lipEdge = -1;
    m_hippieJump = false;
    m_darkcatch = false;
    m_powersliding = false;
    m_reverting = false;
    m_wallriding = false;
    m_skitching = false;
    m_skitchPrompt = false;
    m_skitchCarIdx = -1;
    m_crouch = m_crouchVis = 0.0f;
    m_speedTuck = 0.0f;
    m_balance = m_balVel = 0.0f;
    m_slowMoTimer = 0.0f;
    m_manualSlowMo = false;
    m_timeScale = 1.0f;

    int dIdx = world.districtIndexAt(m_pos.x, m_pos.z);
    if (dIdx < 0 || dIdx >= NUM_DISTRICTS) dIdx = (idx >= 0 && idx < NUM_DISTRICTS) ? idx : 0;
    if (m_activeMode == 2 && dIdx != 5) {
        m_activeMode = 0; // cancel active Deathrace if player warps away from Observatory Hill
    }
    m_activeDistrictIdx = dIdx;
    std::snprintf(m_districtName, sizeof(m_districtName), "%s", m_districts[dIdx].name);
    std::snprintf(m_districtSub,  sizeof(m_districtSub),  "%s", m_districts[dIdx].spotName);
    m_districtBannerTimer = 2.8f;

    m_camera.snapBehind(m_pos, m_yaw);
    m_camera.addFlash(0.24f);
    m_line.setNotice(std::string("WARP: ") + warpLabel, 1.8f);
    emitAudio(AUD_MARKER_TELEPORT, 0.9f);
}

void Game::quickWarp(int slot, const World& world) {
    if (slot < 1) return;
    warpToDistrict(slot - 1, world);
}

void Game::handleMetaInputs(const World& world) {
    const InputState& in = m_input.state();
    if (in.dropperTogglePressed) {
        toggleObjectDropper();
    }
    if (in.slowMoTogglePressed && !m_dropperActive) {
        m_manualSlowMo = !m_manualSlowMo;
        m_line.setNotice(m_manualSlowMo ? "SLOW-MO 0.35X" : "NORMAL SPEED", 1.2f);
    }
    if (in.setMarkerPressed) setMarkerHere();
    if (in.goMarkerPressed) teleportMarker(world);
    if (in.quickWarp > 0) quickWarp(in.quickWarp, world);
    if (in.camTogglePressed) {
        m_camera.cycleMode();
        const char* cn = m_camera.mode() == CAM_LOW ? "CAMERA: LOW FILMER" :
                         m_camera.mode() == CAM_HIGH ? "CAMERA: HIGH TACTICAL" : "CAMERA: FREE ORBIT";
        m_line.setNotice(cn, 1.3f);
    }
    if (in.outfitCyclePressed) {
        m_outfitIdx = (m_outfitIdx + 1) % 4;
        m_line.setNotice("OUTFIT " + std::to_string(m_outfitIdx + 1), 1.1f);
    }
    if (in.deckCyclePressed && m_state != S_AIR) {
        m_deckIdx = (m_deckIdx + 1) % 4;
        m_line.setNotice("DECK GRAPHIC " + std::to_string(m_deckIdx + 1), 1.1f);
    }
    if (in.todCyclePressed && m_state != S_AIR) {
        m_tod = (TimeOfDay)(((int)m_tod + 1) % 3);
        const char* tn = m_tod == TOD_NOON ? "TIME: HIGH NOON" :
                         m_tod == TOD_GOLDEN ? "TIME: GOLDEN HOUR" : "TIME: SUNSET FLOODLIGHTS";
        m_line.setNotice(tn, 1.5f);
    }
    if (in.stanceTogglePressed) {
        m_baseStance = (m_baseStance == STANCE_REGULAR) ? STANCE_GOOFY : STANCE_REGULAR;
        m_footShuffle = 0.75f;
        m_line.setNotice(m_baseStance == STANCE_REGULAR ? "STANCE: REGULAR" : "STANCE: GOOFY", 1.3f);
    }
    if (in.muteTogglePressed) m_muted = !m_muted;
    if (in.radioCyclePressed) {
        setRadioStation((m_radioStation + 1) % 4, true);
    }
}

// ---- Core Tricks, Pops, Grinds, Manuals, Bails ----

void Game::doOllie(float power, bool nollie, FlipKind immediateFlip, const World& world) {
    (void)world;
    float p = clampf(power, 0.38f, 1.0f);
    float vy = (4.50f + p * 2.65f) * diffParams().popMul;
    // Preserve any existing upward ramp velocity and boost along surface normal slightly
    Vec3 popVec = m_supNormal * (vy * 0.22f) + Vec3(0.0f, vy * 0.78f, 0.0f);
    if (m_vel.y > 0.0f) m_vel.y = std::max(m_vel.y, 0.0f) + vy * 0.70f;
    else m_vel += popVec;

    m_state = S_AIR;
    m_popStyle = POP_NORMAL;
    m_popGrabLock = false;
    m_airTime = 0.0f;
    m_fallStartY = m_pos.y;
    m_totalAirSpin = 0.0f;
    m_activeFlip = FLIP_NONE;
    m_flipWasNollie = nollie;
    m_flipPhase = 0.0f;
    m_flipCaught = false;
    m_flipScored = false;
    m_lateFlipDone = false;
    m_darkcatch = false;
    m_wallriding = false;
    m_skitching = false;
    m_skitchPrompt = false;
    m_skitchCarIdx = -1;
    m_boardRoll = m_boardSpin = m_boardPitch = m_boardLift = 0.0f;
    m_bodyVarialActive = false;
    m_bodyVarialPhase = 0.0f;
    m_bodyVarialOffset = 0.0f;
    m_grab = GRAB_NONE;
    m_scoredGrab = GRAB_NONE;
    m_grabBlend = 0.0f;
    m_powersliding = false;
    m_slideYaw = 0.0f;
    m_reverting = false;
    m_manualPitch = 0.0f;
    m_popTimer = 0.22f;
    m_crouch = 0.0f;
    m_speedTuck = 0.0f;
    // Crisp Skate 3 maple deck snap flex + subtle upward pop lens follow!
    m_boardFlexVel += 11.5f + p * 4.5f;
    m_camera.addPopImpulse(p);

    std::fill(m_gapVisited.begin(), m_gapVisited.end(), false);

    emitAudio(AUD_POP, 0.68f + p * 0.35f);
    emitDust(m_pos, 5, 0.65f, m_vel * 0.2f);

    if (immediateFlip != FLIP_NONE && immediateFlip != FLIP_OLLIE && immediateFlip != FLIP_NOLLIE) {
        startFlip(immediateFlip, nollie);
    } else if (m_bufferedFlip != FLIP_NONE && m_bufferedFlipTimer > 0.0f) {
        startFlip(m_bufferedFlip, nollie);
        m_bufferedFlip = FLIP_NONE;
        m_bufferedFlipTimer = 0.0f;
    } else {
        m_activeFlip = nollie ? FLIP_NOLLIE : FLIP_OLLIE;
        m_flipPhase = 0.0f;
        m_flipCaught = true;
    }
}

void Game::doHippieJump(const World& world) {
    (void)world;
    m_state = S_AIR;
    m_popStyle = POP_NORMAL;
    m_hippieJump = true;
    m_airTime = 0.0f;
    m_fallStartY = m_pos.y;
    m_totalAirSpin = 0.0f;
    m_activeFlip = FLIP_NONE;
    m_grab = GRAB_NONE;
    m_darkcatch = false;
    m_crouch = 0.0f;

    m_hippieBoardPos = m_pos;
    m_hippieBoardVel = {m_vel.x, 0.0f, m_vel.z};
    m_hippieBoardYaw = m_yaw;

    m_vel.y = 4.9f * diffParams().popMul;
    emitAudio(AUD_POP, 0.55f);
    m_line.setNotice("HIPPIE JUMP", 1.1f);
}

void Game::startFlip(FlipKind fk, bool isNolliePop) {
    if (fk == FLIP_NONE) return;
    m_activeFlip = fk;
    m_flipWasNollie = isNolliePop;
    m_flipPhase = 0.0f;
    m_flipCaught = false;
    m_flipScored = false;
    m_darkcatch = false;
    emitAudio(AUD_FLIP_WHOOSH, 0.9f);
}

void Game::tryRevert() {
    if (m_reverting || m_horizSpeed < 1.8f) return;
    m_reverting = true;
    m_revertTimer = 0.24f;
    m_revertStartYaw = m_yaw;
    m_revertDir = (m_input.state().steer < -0.1f) ? -1.0f : 1.0f;
    m_isSwitch = !m_isSwitch;
    m_isFakie = false;
    m_revertSaveWindow = 0.0f;
    m_footShuffle = 0.85f;

    bool fs = effectiveGoofy() ? (m_revertDir > 0.0f) : (m_revertDir < 0.0f);
    std::string nm = fs ? "FS REVERT" : "BS REVERT";
    if (m_line.recordTrick(nm, "REVERT", 140)) emitAudio(AUD_MULT_UP, 0.8f);
    emitAudio(AUD_REVERT, 0.9f);
    emitDust(m_pos, 8, 1.1f, m_vel * 0.3f, PART_SKID_SMOKE);
}

void Game::tryFootplant(const World& world) {
    if (m_footplantCooldown > 0.0f) return;
    // Probe 4 horizontal directions + slightly down for a wall or steep lip within 0.95m
    Vec3 fwd = fwdFromYaw(m_yaw);
    Vec3 rgt = rightFromYaw(m_yaw);
    Vec3 dirs[4] = {fwd, -fwd, rgt, -rgt};
    Vec3 origin = m_pos + Vec3(0, 0.45f, 0);
    for (int i = 0; i < 4; i++) {
        WallHit h = world.raycast(origin, origin + dirs[i] * 0.95f);
        if (h.hit) {
            m_vel = m_vel * 0.65f + h.normal * 3.8f;
            m_vel.y = std::max(m_vel.y, 0.0f) + 5.2f;
            m_footplantCooldown = 0.65f;
            m_fallStartY = std::max(m_fallStartY, m_pos.y);
            if (m_line.recordTrick("WALLPLANT", "WALLPLANT", 420)) emitAudio(AUD_MULT_UP, 0.9f);
            emitAudio(AUD_POP, 1.0f);
            emitDust(h.pos, 9, 1.2f, h.normal * 2.0f);
            m_camera.addShake(0.28f);
            return;
        }
    }
}

bool Game::tryStartWallride(const World& world, const WallHit* hitHint) {
    if (m_wallriding || m_wallrideCooldown > 0.0f || m_hippieJump || m_grab != GRAB_NONE) return false;
    if (m_airTime < 0.05f || m_pos.y < m_groundY + 0.16f || m_vel.y < -6.0f) return false;
    // Don't interrupt an unfinished flip trick early
    if (m_activeFlip != FLIP_NONE && getFlipSpec(m_activeFlip).isFlip && !m_flipCaught && m_flipPhase < 0.65f) {
        return false;
    }

    Vec3 hVel{m_vel.x, 0.0f, m_vel.z};
    float hSpd = hVel.len();
    if (hSpd <= 5.0f) return false;
    Vec3 hVelDir = hVel * (1.0f / hSpd);

    bool found = false;
    Vec3 wallN{1.0f, 0.0f, 0.0f};
    Vec3 hitPos = m_pos;

    auto acceptHit = [&](const WallHit& wh) -> bool {
        if (!wh.hit) return false;
        if (std::fabs(wh.normal.y) > 0.35f) return false; // must be a vertical solid wall
        Vec3 wn{wh.normal.x, 0.0f, wh.normal.z};
        if (wn.len2() < 0.25f) return false;
        wn = wn.normalized();
        if (std::fabs(hVelDir.dot(wn)) >= 0.65f) return false; // shallow approach angle required!
        wallN = wn;
        hitPos = wh.pos;
        found = true;
        return true;
    };

    if (hitHint && acceptHit(*hitHint)) {
        // Accepted from direct sphere wall contact
    } else {
        Vec3 fwd = hVelDir;
        Vec3 rgt{-fwd.z, 0.0f, fwd.x};
        Vec3 origin = m_pos + Vec3(0.0f, 0.48f, 0.0f);
        Vec3 probes[4] = {
            rgt,
            -rgt,
            (fwd * 0.55f + rgt * 0.85f).normalized(),
            (fwd * 0.55f - rgt * 0.85f).normalized()
        };
        for (int i = 0; i < 4; ++i) {
            WallHit h = world.raycast(origin, origin + probes[i] * 0.72f);
            if (acceptHit(h)) break;
        }
    }

    if (!found) return false;

    Vec3 tang = hVel.projectOnPlane(wallN);
    if (tang.len2() < 1e-4f) tang = wallN.cross({0.0f, 1.0f, 0.0f});
    tang = tang.normalized();

    float rideSpd = clampf(hSpd * 0.96f, 5.5f, 22.0f);
    m_wallriding = true;
    m_wallrideTimer = 0.0f;
    m_wallrideNormal = wallN;
    m_vel.x = tang.x * rideSpd;
    m_vel.z = tang.z * rideSpd;
    m_vel.y = clampf(std::max(m_vel.y, 1.85f), 1.65f, 3.8f);
    m_yaw = yawFromDir(tang);
    m_bodyYaw = m_yaw;
    Vec3 rideRgt = rightFromYaw(m_yaw);
    // Wall is in direction -wallN; +1 = wall on right, -1 = wall on left
    m_wallrideSide = ((-wallN).dot(rideRgt) >= 0.0f) ? 1.0f : -1.0f;

    m_activeFlip = FLIP_NONE;
    m_flipCaught = true;
    m_grab = GRAB_NONE;
    m_grabBlend = 0.0f;
    m_darkcatch = false;
    m_boardRoll = m_boardSpin = m_boardPitch = m_boardLift = 0.0f;

    if (m_line.recordTrick("WALLRIDE", "WALLRIDE", 450)) emitAudio(AUD_MULT_UP, 0.95f);
    emitAudio(AUD_WALLRIDE, 1.0f);
    emitDust(hitPos, 8, 1.1f, wallN * 1.8f, PART_SKID_SMOKE);
    m_camera.addShake(0.22f);
    return true;
}

void Game::enterManual(bool noseManual) {
    m_state = S_MANUAL;
    m_noseManual = noseManual;
    m_manualPitch = noseManual ? -1.0f : 1.0f;
    m_manualTime = 0.0f;
    m_balance = 0.0f;
    m_balVel = 0.0f;
    m_powersliding = false;
    m_slideYaw = 0.0f;
    std::string nm = formatManualCallout(noseManual, m_isSwitch, m_isFakie);
    m_line.setNotice(nm, 0.9f);
}

bool Game::tryLockGrindOrLip(const World& world) {
    DifficultyParams dp = diffParams();
    int exclude = (m_grindLockoutTimer > 0.0f) ? m_grindLockoutEdge : -1;
    int eIdx = world.findNearestGrind(m_pos, dp.grindSnapDist, exclude);
    if (eIdx < 0 || eIdx >= (int)world.edges().size()) return false;

    const GrindEdge& e = world.edges()[eIdx];
    Vec3 ab = e.b - e.a;
    float abLen = ab.len();
    if (abLen < 0.05f) return false;
    Vec3 edgeDir = ab * (1.0f / abLen);
    float t = clampf((m_pos - e.a).dot(ab) / (abLen * abLen), 0.0f, 1.0f);
    Vec3 closest = e.a + ab * t;

    // Must be descending onto or grazing the lip (not climbing up from far below)
    if (m_pos.y < closest.y - 0.35f) return false;

    const InputState& in = m_input.state();
    Vec3 fwd = fwdFromYaw(m_yaw);
    float align = std::fabs(fwd.dot(edgeDir));
    float tangSpd = std::fabs(m_vel.dot(edgeDir));
    bool grabbing = (m_grab != GRAB_NONE) || in.grabLeftHeld || in.grabRightHeld;

    // Check for Coping Lip Trick / Stall on bowl / quarterpipe coping!
    Vec2 tilt = m_flick.active() ? m_flick.stickPos() : Vec2{in.steer, (in.manualFrontHeld ? 0.7f : 0.0f) - (in.manualBackHeld ? 0.7f : 0.0f)};
    if (e.type == EDGE_COPING && tangSpd < 2.8f && std::fabs(m_vel.y) < 4.0f &&
        (grabbing || align < 0.45f || in.manualBackHeld || in.manualFrontHeld)) {
        m_state = S_LIP;
        m_wallriding = false;
        m_lipEdge = eIdx;
        m_lipPos = closest;
        Vec3 inw = {e.normal.x, 0.0f, e.normal.z};
        if (inw.len2() < 0.04f) inw = -fwd;
        m_lipInward = inw.normalized();
        m_lipKind = classifyLip(grabbing, tilt, m_totalAirSpin * RAD2DEG);
        m_lipTimer = 0.0f;
        m_pos = closest + Vec3(0.0f, 0.04f, 0.0f);
        m_vel = {0, 0, 0};
        m_balance = 0.0f;
        m_balVel = 0.0f;
        m_activeFlip = FLIP_NONE;
        m_grab = GRAB_NONE;
        m_darkcatch = false;
        m_boardRoll = m_boardSpin = m_boardPitch = m_boardLift = 0.0f;

        const LipSpec& ls = getLipSpec(m_lipKind);
        if (m_line.recordTrick(ls.name, ls.name, ls.lockBonus)) emitAudio(AUD_MULT_UP, 0.9f);
        emitAudio(AUD_GRIND_LOCK, 0.9f);
        m_camera.addShake(0.24f);
        return true;
    }

    // Otherwise lock onto Grind / Slide!
    float railCatchMin = clampf(dp.catchPhaseMin - 0.06f, 0.56f, 0.80f);
    if (m_activeFlip != FLIP_NONE && getFlipSpec(m_activeFlip).isFlip && !m_darkcatch && m_flipPhase < railCatchMin) {
        triggerBail("CREDIT CARD ON RAIL", -edgeDir, world);
        return true;
    }

    // Determine Frontside vs Backside approach
    Vec3 toEdge = (closest - m_pos);
    toEdge.y = 0.0f;
    Vec3 chestDir = effectiveGoofy() ? -rightFromYaw(m_yaw) : rightFromYaw(m_yaw);
    m_grindFrontside = (toEdge.dot(chestDir) >= 0.0f);

    bool crossedEdge = (m_vel.dot(e.normal) < -0.5f);
    m_grindKind = classifyGrind(align, m_grindFrontside, tilt, m_darkcatch, crossedEdge);
    m_grindEdge = eIdx;
    m_grindEdgeType = e.type;
    m_grindT = t;
    m_grindDist = 0.0f;
    m_grindDecalAcc = 0.0f;
    m_wallriding = false;
    m_state = S_GRIND;

    // Preserve travel direction along edge, minimum smooth lock speed
    float signedSpd = m_vel.dot(edgeDir);
    if (std::fabs(signedSpd) < 2.6f) {
        float dirSign = (fwd.dot(edgeDir) >= 0.0f) ? 1.0f : -1.0f;
        signedSpd = dirSign * std::max(2.8f, m_horizSpeed * 0.85f);
    }
    m_grindSpeed = signedSpd;
    Vec3 travelDir = (m_grindSpeed >= 0.0f) ? edgeDir : -edgeDir;
    m_yaw = yawFromDir({travelDir.x, 0.0f, travelDir.z});
    m_bodyYaw = m_yaw;
    m_pos = closest + Vec3(0.0f, 0.025f, 0.0f);
    m_vel = edgeDir * m_grindSpeed;

    m_balance = clampf(in.steer * 0.12f, -0.25f, 0.25f);
    m_balVel = 0.0f;
    m_activeFlip = FLIP_NONE;
    m_grab = GRAB_NONE;
    m_grabBlend = 0.0f;
    m_boardRoll = m_boardSpin = m_boardPitch = m_boardLift = 0.0f;
    m_hippieJump = false;

    const GrindSpec& gs = getGrindSpec(m_grindKind);
    std::string nm = formatGrindCallout(m_grindKind, m_isSwitch, m_grindFrontside);
    if (m_line.recordTrick(nm, gs.name, gs.lockBonus)) emitAudio(AUD_MULT_UP, 0.95f);
    emitAudio(AUD_GRIND_LOCK, 1.0f);

    if (e.type == EDGE_RAIL || e.type == EDGE_COPING) {
        emitSparks(m_pos, -travelDir, 10);
    } else {
        emitDust(m_pos, 7, 0.9f, -travelDir * 1.5f, PART_WAX_CHIP);
    }
    m_camera.addShake(0.28f);
    return true;
}

void Game::exitGrind(bool popOut, float lateralSteer) {
    int oldEdge = m_grindEdge;
    m_grindEdge = -1;
    m_grindLockoutEdge = oldEdge;
    m_grindLockoutTimer = 0.20f;
    m_grindKind = GRIND_NONE;
    m_darkcatch = false;
    m_balance = m_balVel = 0.0f;

    m_state = S_AIR;
    m_airTime = popOut ? 0.0f : 0.12f;
    m_fallStartY = m_pos.y;
    m_totalAirSpin = 0.0f;
    m_activeFlip = FLIP_NONE;
    m_flipPhase = 0.0f;
    m_flipCaught = true;
    m_flipScored = false;
    m_lateFlipDone = false;
    m_grab = GRAB_NONE;
    m_scoredGrab = GRAB_NONE;
    m_boardRoll = m_boardSpin = m_boardPitch = m_boardLift = 0.0f;

    if (popOut) {
        Vec3 rgt = rightFromYaw(m_yaw);
        m_vel.y = 4.65f;
        m_vel += rgt * (lateralSteer * 2.4f); // lateral grind-to-grind transfer!
        m_popTimer = 0.20f;
        m_boardFlexVel += 10.5f;
        m_camera.addPopImpulse(0.75f);
        emitAudio(AUD_POP, 0.95f);
    } else {
        m_vel.y = std::max(m_vel.y, 0.65f);
    }
}

void Game::exitLip(bool popOut, const World& world) {
    (void)world;
    m_grindLockoutEdge = m_lipEdge;
    m_grindLockoutTimer = 0.30f;
    m_lipEdge = -1;
    m_lipKind = LIP_NONE;
    m_balance = m_balVel = 0.0f;

    // Drop cleanly back into the bowl/quarterpipe transition!
    m_state = S_AIR;
    m_airTime = 0.05f;
    m_fallStartY = m_pos.y;
    m_totalAirSpin = 0.0f;
    m_activeFlip = FLIP_NONE;
    m_flipCaught = true;
    m_grab = GRAB_NONE;
    m_yaw = yawFromDir(m_lipInward);
    m_bodyYaw = m_yaw;
    m_pos += m_lipInward * 0.45f + Vec3(0.0f, 0.15f, 0.0f);
    m_vel = m_lipInward * 4.4f + Vec3(0.0f, popOut ? 4.2f : 0.8f, 0.0f);
    emitAudio(AUD_POP, 0.85f);
}

void Game::landOnGround(const SupportInfo& sup, const World& world) {
    DifficultyParams dp = diffParams();
    float landedAirTime = m_airTime;
    m_wallriding = false;

    // 1. Check bail conditions
    if (m_hippieJump) {
        float boardDist = m_pos.dist(m_hippieBoardPos);
        m_hippieJump = false;
        if (boardDist > 2.4f) {
            triggerBail("MISSED BOARD", -fwdFromYaw(m_yaw), world);
            return;
        }
        m_pos.x = lerpf(m_pos.x, m_hippieBoardPos.x, 0.4f);
        m_pos.z = lerpf(m_pos.z, m_hippieBoardPos.z, 0.4f);
        if (m_line.recordTrick("HIPPIE JUMP", "HIPPIE JUMP", 360)) emitAudio(AUD_MULT_UP, 0.9f);
    }

    if (m_bodyFlipDir != 0) {
        float turns = std::fabs(m_bodyFlip) / (2.0f * PI);
        int n = (int)std::round(turns);
        if (n < 1 || std::fabs(turns - (float)n) * 2.0f * PI > 0.7f) {
            triggerBail(turns < (float)n ? "UNDER-ROTATED" : "OVER-ROTATED", fwdFromYaw(m_yaw) * (float)(-m_bodyFlipDir), world);
            return;
        }
        std::string nm = (m_bodyFlipDir > 0) ? "BACKFLIP" : "FRONTFLIP";
        if (n == 2) nm = "DOUBLE " + nm;
        else if (n > 2) nm = std::to_string(n) + "X " + nm;
        if (m_line.recordTrick(nm, (m_bodyFlipDir > 0) ? "BACKFLIP" : "FRONTFLIP", 900 * n)) emitAudio(AUD_MULT_UP, 1.0f);
    }

    if (m_activeFlip != FLIP_NONE && getFlipSpec(m_activeFlip).isFlip) {
        if (m_darkcatch) {
            triggerBail("LANDED PRIMO", Vec3(0, 1, 0), world);
            return;
        }
        if (!m_flipCaught && m_flipPhase < dp.catchPhaseMin) {
            triggerBail("UNDER-ROTATED", Vec3(0, 1, 0), world);
            return;
        }
    }
    if (m_grab != GRAB_NONE) {
        triggerBail("HELD GRAB", Vec3(0, 1, 0), world);
        return;
    }

    // Normal impact velocity (landing on sloped Mega-Ramp landing absorbs huge drops smoothly!)
    float normImpact = std::max(0.0f, -m_vel.dot(sup.normal));
    float impactLimit = (sup.onRamp || sup.onBowl) ? dp.impactRampMax : dp.impactFlatMax;
    if (normImpact > impactLimit) {
        triggerBail("SLAMMED HARD", sup.normal, world);
        return;
    }

    // Compute tangent velocity on landing surface
    Vec3 tangVel = m_vel.projectOnPlane(sup.normal);
    float tangSpd = tangVel.len();
    Vec3 downHoriz{sup.normal.x, 0.0f, sup.normal.z};
    bool hasDownDir = (sup.normal.y < 0.96f) && (downHoriz.len2() > 1e-4f);
    Vec3 downDir = hasDownDir ? downHoriz.normalized() : Vec3{0.0f, 0.0f, 0.0f};

    // Update switch stance if skater spun an odd multiple of 180 degrees in air
    // (on a vert/quarterpipe, spinning 180° aligns you downhill in your original stance!)
    int spin180 = (int)std::round(std::fabs(m_totalAirSpin) / PI);
    int spinDeg = spin180 * 180;
    if (spin180 % 2 == 1) {
        bool vertAlignedDownhill = hasDownDir && (fwdFromYaw(m_yaw).dot(downDir) > 0.35f);
        if (!vertAlignedDownhill) {
            m_isSwitch = !m_isSwitch;
        }
        m_isFakie = false;
    }
    if (m_popStyle != POP_NORMAL && !m_flipScored) {
        const bool boneless = (m_popStyle == POP_BONELESS);
        std::string nm = boneless ? "BONELESS" : "NO COMPLY";
        if (spinDeg >= 180) nm = (m_airSpinFrontside ? "FS " : "BS ") + std::to_string(spinDeg) + " " + nm;
        if (m_line.recordTrick(nm, boneless ? "BONELESS" : "NO_COMPLY", (boneless ? 220 : 200) + spin180 * 120))
            emitAudio(AUD_MULT_UP, 0.8f);
    } else if (spinDeg >= 180 && !m_flipScored && m_scoredGrab == GRAB_NONE) {
        std::string nm = (m_airSpinFrontside ? "FS " : "BS ") + std::to_string(spinDeg) + " OLLIE";
        if (m_line.recordTrick(nm, "SPIN_OLLIE", 140 + spin180 * 140)) emitAudio(AUD_MULT_UP, 0.9f);
    } else if (m_activeFlip == FLIP_OLLIE || m_activeFlip == FLIP_NOLLIE) {
        if (m_airTime > 0.38f && !m_flipScored) {
            std::string nm = formatFlipCallout(m_activeFlip, m_isSwitch, m_isFakie, m_flipWasNollie,
                                               spinDeg, m_airSpinFrontside, false);
            int pts = getFlipSpec(m_activeFlip).basePoints + spin180 * 120;
            if (m_line.recordTrick(nm, getFlipSpec(m_activeFlip).name, pts)) emitAudio(AUD_MULT_UP, 0.8f);
        }
    }

    // V4 Clean Vert Air -> Ramp Landing Auto-Alignment:
    // Airing straight up a quarterpipe/halfpipe/bowl/spillway and dropping back down facing uphill
    // automatically aligns m_yaw downhill and toggles Fakie/Switch with full transition speed!
    bool didVertFakieFlip = false;
    if (hasDownDir && fwdFromYaw(m_yaw).dot(downDir) < -0.35f) {
        m_yaw = wrapAngle(yawFromDir(downDir));
        m_bodyYaw = m_yaw;
        m_isFakie = !m_isFakie;
        m_isSwitch = !m_isSwitch;
        m_rollbackCooldown = 0.25f;
        m_fakieRollbackTimer = 0.85f;
        m_footShuffle = std::max(m_footShuffle, 0.65f);
        didVertFakieFlip = true;

        Vec3 downTang = downDir.projectOnPlane(sup.normal).normalized();
        if (downTang.len2() > 0.01f) {
            float dropSpd = std::max(tangSpd, std::fabs(m_vel.y) * 0.72f);
            if (tangVel.dot(downTang) < dropSpd * 0.65f) {
                tangVel = downTang * dropSpd;
                tangSpd = tangVel.len();
            }
        }
    }

    // Check board-vs-velocity yaw alignment on landing (prevent unfair backwards lock or flat 180 fight)
    if (!didVertFakieFlip && tangSpd > 0.5f) {
        Vec3 hV{tangVel.x, 0.0f, tangVel.z};
        float hSpd = hV.len();
        if (hSpd > 0.45f) {
            Vec3 fwd = fwdFromYaw(m_yaw);
            Vec3 hDir = hV * (1.0f / hSpd);
            float signedAlign = fwd.dot(hDir);
            float cosA = std::fabs(signedAlign);
            if (tangSpd > 11.5f && cosA < dp.landCosMin && !m_input.state().revertPressed &&
                !(sup.onRamp || sup.onBowl || sup.normal.y < 0.96f)) {
                triggerBail("CAUGHT AN EDGE", -hDir, world);
                return;
            }
            if (signedAlign < -0.35f) {
                m_yaw = wrapAngle(yawFromDir(hDir));
                m_bodyYaw = m_yaw;
                if (spin180 % 2 == 0) {
                    m_isFakie = !m_isFakie;
                    m_isSwitch = !m_isSwitch;
                    m_rollbackCooldown = 0.25f;
                    m_fakieRollbackTimer = 0.85f;
                    m_footShuffle = std::max(m_footShuffle, 0.55f);
                }
            } else if (tangSpd > 6.5f && cosA < 0.72f) {
                m_revertSaveWindow = 0.40f;
                m_windmilling = (fwd.cross(hDir).y >= 0.0f) ? 0.65f : -0.65f;
            }
        }
    }

    // Land into Manual if holding Z/X or Flick-It manual zone!
    const InputState& in = m_input.state();
    int manIntent = m_flick.manualIntent();
    bool wantTailMan = in.manualBackHeld || manIntent > 0;
    bool wantNoseMan = in.manualFrontHeld || manIntent < 0;

    m_pos.y = sup.y;
    m_vel = tangVel;
    m_supNormal = sup.normal;
    m_curSurf = sup.surf;
    m_onTransition = sup.onRamp || sup.onBowl || sup.normal.y < 0.96f;
    m_activeFlip = FLIP_NONE;
    m_grab = GRAB_NONE;
    m_grabBlend = 0.0f;
    m_darkcatch = false;
    m_boardRoll = m_boardSpin = m_boardPitch = m_boardLift = 0.0f;
    m_bodyVarialActive = false;
    m_bodyVarialOffset = 0.0f;
    m_bodyYaw = m_yaw;
    m_landingImpact = clampf(normImpact / 12.0f, 0.15f, 1.0f);
    // Elastic shock-absorption knee squat + maple deck flex + crisp vertical camera landing punch!
    m_landingSquatVel += clampf(normImpact / 8.0f, 0.25f, 1.35f) * 8.2f;
    m_boardFlexVel -= clampf(normImpact / 8.5f, 0.35f, 1.45f) * 14.5f;
    m_camera.addLandingPunch(clampf(normImpact / 9.5f, 0.22f, 1.20f));
    m_footShuffle = std::max(m_footShuffle, clampf(normImpact / 14.0f, 0.15f, 0.55f));

    if (m_line.onCleanLanding(landedAirTime > 0.35f)) {
        emitAudio(AUD_MULT_UP, 0.9f);
    }
    checkCrowdCheer(m_line.lineScore(), landedAirTime);

    emitAudio(AUD_LAND, clampf(normImpact / 11.0f, 0.25f, 1.2f));
    if (normImpact > 7.5f) {
        m_camera.addShake(clampf(normImpact / 18.0f, 0.25f, 0.65f));
        emitDust(m_pos, 12, 1.7f, m_vel * 0.25f);
    } else if (normImpact > 2.2f) {
        m_camera.addShake(0.16f);
        emitDust(m_pos, 5, 0.9f, m_vel * 0.15f);
    }

    if ((wantTailMan || wantNoseMan) && tangSpd > 1.8f && normImpact < 12.5f) {
        enterManual(wantNoseMan);
    } else {
        m_state = S_GROUND;
    }
}

void Game::triggerBail(const char* reason, const Vec3& impactDir, const World& world) {
    if (m_state == S_BAIL) return;
    Mat4 bm = computeBoardMatrix(world);
    m_state = S_BAIL;
    m_bailPose = BAIL_RAGDOLL;
    m_ragdoll.spawn(m_pos, m_vel, m_yaw, m_bodyYaw, m_crouchVis, bm,
                    impactDir, m_fallStartY, reason, m_rng);
    m_line.onBail();

    m_grindEdge = -1;
    m_lipEdge = -1;
    m_hippieJump = false;
    m_powersliding = false;
    m_reverting = false;
    m_wallriding = false;
    m_skitching = false;
    m_skitchPrompt = false;
    m_skitchCarIdx = -1;
    m_activeFlip = FLIP_NONE;
    m_grab = GRAB_NONE;
    m_darkcatch = false;
    m_crouch = 0.0f;
    m_speedTuck = 0.0f;
    m_balance = m_balVel = 0.0f;

    float slamPower = clampf(m_vel.len() / 14.0f, 0.45f, 1.2f);
    m_camera.addShake(0.65f + slamPower * 0.45f);
    m_camera.addFlash(0.45f);
    emitDust(m_pos, 14, 2.4f, m_vel * 0.25f);
    emitAudio(AUD_BAIL_IMPACT, slamPower);

    // Brief dramatic Hall of Meat slow-mo on big slams!
    if (m_vel.len() > 11.0f || (m_fallStartY - m_pos.y) > 3.2f) {
        m_slowMoTimer = 0.42f;
    }
}

void Game::standUpFromBail(const World& world) {
    // Award Skate 3 Hall of Meat viral Board Sales for big slams!
    int slamScore = m_ragdoll.bailScore();
    if (slamScore >= 1000) {
        int mul = (m_activeMode == 3) ? 4 : 2;
        awardBoardSales(slamScore * mul);
    }

    Vec3 standPos = m_ragdoll.pelvisPos();
    SupportInfo sup = world.supportInfo(standPos.x, standPos.z, standPos.y + 1.5f);
    m_pos = {standPos.x, sup.y, standPos.z};
    m_groundY = sup.y;
    m_supNormal = sup.normal;
    m_curSurf = sup.surf;
    m_vel = {0, 0, 0};
    m_state = S_GROUND;
    m_isFakie = false;
    m_rollbackCooldown = 0.0f;
    m_fakieRollbackTimer = 0.0f;
    m_sprintingOnFoot = false;
    m_throwDownBlend = 0.0f;
    m_ragdoll.reset();
    m_crouch = m_crouchVis = 0.0f;
    m_lean = m_carveLean = 0.0f;
    m_balance = m_balVel = 0.0f;
    m_slowMoTimer = 0.0f;
    m_timeScale = m_manualSlowMo ? 0.35f : 1.0f;
    m_bodyYaw = m_yaw;
    m_standUpBlend = 1.0f; // smooth procedural get-up recovery blend!
}

void Game::toggleOffBoard(const World& world) {
    // Crisp 0.22s debounce — responsive switching anytime, never double-fires!
    if (m_offBoardCooldown > 0.0f) return;
    m_offBoardCooldown = 0.22f;

    if (m_state == S_GROUND || m_state == S_MANUAL) {
        m_state = S_WALK;
        m_walkGrounded = true;
        m_airTime = 0.0f;
        m_walkSpeed = clampf(m_horizSpeed, 0.0f, WALK_SPEED);
        Vec3 fwd = fwdFromYaw(m_yaw);
        m_vel = {fwd.x * m_walkSpeed, 0.0f, fwd.z * m_walkSpeed};
        m_sprintingOnFoot = false;
        m_throwDownBlend = 0.0f;
        m_isFakie = false;
        m_powersliding = false;
        m_reverting = false;
        m_pushTimer = 0.0f;
        m_skitching = false;
        m_skitchPrompt = false;
        m_skitchCarIdx = -1;
        m_wallriding = false;
        m_manualPitch = 0.0f;
        m_balance = m_balVel = 0.0f;
        m_crouch = 0.0f;
        m_speedTuck = 0.0f;

        m_render.holdingBoardInHand = true;
        m_render.offBoard = true;
        m_hud.onFoot = true;
        m_hud.offBoard = true;
        emitAudio(AUD_CATCH, 0.65f);
        m_line.setNotice("ON FOOT — [F] SKATE", 1.3f);
    } else if (m_state == S_WALK) {
        Vec3 hVel{m_vel.x, 0.0f, m_vel.z};
        float hSpd = hVel.len();
        Vec3 fwd = (hSpd > 0.35f) ? (hVel * (1.0f / hSpd)) : fwdFromYaw(m_yaw);
        if (hSpd > 0.35f) {
            m_yaw = wrapAngle(yawFromDir(fwd));
            m_bodyYaw = m_yaw;
        }

        if (!m_walkGrounded) {
            // MID-AIR CAVEMAN! Preserve full sprint & jump momentum cleanly onto the board!
            m_state = S_AIR;
            m_sprintingOnFoot = false;
            m_throwDownBlend = 1.0f;
            m_isFakie = false;
            m_airTime = std::max(m_airTime, 0.06f);
            m_fallStartY = std::max(m_fallStartY, m_pos.y);
            m_totalAirSpin = 0.0f;
            m_activeFlip = FLIP_NONE;
            m_flipCaught = true;
            m_flipScored = false;
            m_lateFlipDone = false;
            m_grab = GRAB_NONE;
            m_scoredGrab = GRAB_NONE;
            m_darkcatch = false;
            // Preserve horizontal sprint speed + crisp forward Caveman launch snap
            float boostSpd = (hSpd > 0.4f) ? (hSpd + 1.15f) : 2.2f;
            m_vel.x = fwd.x * boostSpd;
            m_vel.z = fwd.z * boostSpd;
            m_boardFlexVel -= 8.5f;
            std::fill(m_gapVisited.begin(), m_gapVisited.end(), false);
            if (m_line.recordTrick("CAVEMAN", "CAVEMAN", 300)) emitAudio(AUD_MULT_UP, 0.9f);
            emitAudio(AUD_LAND, 0.85f);
            emitAudio(AUD_POP, 0.60f);
        } else if (hSpd > 3.5f) {
            // RUNNING CAVEMAN THROW-DOWN! Preserves full sprint momentum!
            m_state = S_GROUND;
            m_sprintingOnFoot = false;
            m_throwDownBlend = 1.0f;
            m_isFakie = false;
            SupportInfo sup = world.supportInfo(m_pos.x, m_pos.z, m_pos.y + 0.6f);
            m_pos.y = sup.y;
            m_groundY = sup.y;
            m_supNormal = sup.normal;
            m_curSurf = sup.surf;
            m_onTransition = sup.onRamp || sup.onBowl || sup.normal.y < 0.96f;
            Vec3 tangFwd = fwd.projectOnPlane(sup.normal).normalized();
            if (tangFwd.len2() < 0.01f) tangFwd = fwd;
            m_vel = tangFwd * std::max(hSpd, 4.6f);
            m_landingSquatVel += 4.2f;
            m_boardFlexVel -= 9.0f;
            m_camera.addLandingPunch(0.35f);
            if (m_line.recordTrick("CAVEMAN", "CAVEMAN", 300)) emitAudio(AUD_MULT_UP, 0.9f);
            emitAudio(AUD_LAND, 0.85f);
            emitDust(m_pos, 6, 0.9f, m_vel * 0.2f);
        } else {
            // Smooth standing / jog throw-down onto board under feet!
            m_state = S_GROUND;
            m_sprintingOnFoot = false;
            m_throwDownBlend = 0.7f;
            m_isFakie = false;
            SupportInfo sup = world.supportInfo(m_pos.x, m_pos.z, m_pos.y + 0.6f);
            m_pos.y = sup.y;
            m_groundY = sup.y;
            m_supNormal = sup.normal;
            m_curSurf = sup.surf;
            m_onTransition = sup.onRamp || sup.onBowl || sup.normal.y < 0.96f;
            Vec3 tangFwd = fwd.projectOnPlane(sup.normal).normalized();
            if (tangFwd.len2() < 0.01f) tangFwd = fwd;
            float rollSpd = (hSpd < 0.30f) ? 0.0f : std::max(hSpd, 2.6f);
            m_vel = tangFwd * rollSpd;
            m_landingSquatVel += 2.6f;
            m_boardFlexVel -= 5.8f;
            emitAudio(AUD_LAND, 0.60f);
            m_line.setNotice("THROW DOWN", 1.0f);
        }
    }
}

// ---- Gap & Secret Spot Detection ----

void Game::checkGapZones(const World& world) {
    const auto& gaps = world.gaps();
    if (m_gapVisited.size() != gaps.size()) m_gapVisited.assign(gaps.size(), false);
    for (size_t i = 0; i < gaps.size(); i++) {
        if (m_gapVisited[i]) continue;
        const auto& g = gaps[i];
        if (m_pos.x >= g.mn.x && m_pos.x <= g.mx.x &&
            m_pos.y >= g.mn.y && m_pos.y <= g.mx.y &&
            m_pos.z >= g.mn.z && m_pos.z <= g.mx.z) {
            m_gapVisited[i] = true;
        }
    }
}

void Game::checkSecretSpots(const World& world) {
    const auto& spots = world.secretSpots();
    if (spots.empty()) return;
    constexpr float kTriggerR2 = 3.2f * 3.2f;
    const Vec3 bodyCenter = m_pos + Vec3(0.0f, 0.85f, 0.0f);
    const int total = (int)spots.size();

    for (size_t i = 0; i < spots.size() && i < 32u; ++i) {
        const uint32_t bit = 1u << (uint32_t)i;
        if ((m_discoveredSecretsMask & bit) != 0u) continue;
        const SecretSpot& s = spots[i];
        float d2 = std::min(m_pos.dist2(s.pos), bodyCenter.dist2(s.pos));
        if (d2 < kTriggerR2) {
            m_discoveredSecretsMask |= bit;
            m_secretsFound++;
            const char* sName = (s.name && s.name[0]) ? s.name : "HIDDEN DECK";
            std::snprintf(m_secretBanner, sizeof(m_secretBanner),
                          "SECRET SPOT: %s (%d/%d)", sName, m_secretsFound, total);
            m_secretBannerTimer = 4.2f;
            int reward = (s.rewardBoards > 0) ? s.rewardBoards : 5000;
            awardBoardSales(reward);
            emitAudio(AUD_MILESTONE, 1.2f);
            m_camera.addFlash(0.32f);
            emitSparks(s.pos + Vec3(0.0f, 0.65f, 0.0f), {0.0f, 1.0f, 0.0f}, 14);
        }
    }
}

// ---- State-by-State Substep Physics ----

void Game::updateGround(float dt, const World& world, LivingWorld* living) {
    const InputState& in = m_input.state();
    DifficultyParams dp = diffParams();

    // When Object Dropper is active, pause tricks/bails and allow gentle steering/aiming
    if (m_dropperActive) {
        m_skitchPrompt = false;
        m_skitching = false;
        m_powersliding = false;
        m_crouch = dampf(m_crouch, 0.0f, 12.0f, dt);
        m_pumpSquat = dampf(m_pumpSquat, 0.0f, 12.0f, dt);
        m_yaw = wrapAngle(m_yaw + in.steer * 2.2f * dt);
        m_bodyYaw = m_yaw;
        Vec3 fwd = fwdFromYaw(m_yaw);
        float wantSpd = in.moveY * 5.2f;
        Vec3 wantVel = fwd * wantSpd;
        m_vel = dampv(m_vel, wantVel, 8.0f, dt);
        Vec3 nextPos = m_pos + m_vel * dt;
        WallHit wh = world.collideSphere(nextPos, m_vel, 0.30f);
        (void)wh;
        SupportInfo sup = world.supportInfo(nextPos.x, nextPos.z, nextPos.y + 0.65f);
        m_pos = {nextPos.x, sup.y, nextPos.z};
        m_groundY = sup.y;
        m_supNormal = sup.normal;
        m_curSurf = sup.surf;
        return;
    }

    if (in.offBoardPressed) {
        toggleOffBoard(world);
        return;
    }

    // On-demand Hall of Meat dive launch from ground (Backspace / Ctrl+B / LT+RT+L3+R3)!
    if (in.manualBailPressed) {
        m_vel += fwdFromYaw(m_yaw) * 3.2f + Vec3(0.0f, 3.8f, 0.0f);
        m_fallStartY = m_pos.y + 0.8f;
        triggerBail("HALL OF MEAT DIVE", fwdFromYaw(m_yaw), world);
        m_bailPose = BAIL_TORPEDO;
        return;
    }

    // Flick-It recognition on ground
    FlickResult fr = m_flick.update(in, dt, false, false, effectiveGoofy());

    // ---- Skate 3 Skitching Behind Moving Traffic Cars ----
    if (living && m_trafficEnabled) {
        if (!m_skitching) {
            SkitchCarInfo sci = living->findSkitchCar(m_pos, fwdFromYaw(m_yaw), 4.6f);
            m_skitchPrompt = sci.found && (m_skitchCooldown <= 0.0f) && !m_powersliding && !m_reverting;
            if (m_skitchPrompt && in.skitchHeld) {
                m_skitching = true;
                m_skitchPrompt = false;
                m_skitchCarIdx = sci.carIdx;
                m_skitchTime = 0.0f;
                m_skitchSpeed = std::max(m_horizSpeed, sci.speed);
                m_skitchLateralOff = 0.0f;
                m_powersliding = false;
                m_reverting = false;
                m_pushTimer = 0.0f;
                m_line.setNotice("SKITCHING!", 1.3f);
                emitAudio(AUD_CATCH, 0.85f);
            }
        }
        if (m_skitching) {
            Vec3 bumperPos{0, 0, 0}, carDir{1, 0, 0};
            float carSpd = 0.0f;
            bool validCar = living->getCarRearBumper(m_skitchCarIdx, bumperPos, carDir, carSpd);
            if (!validCar) {
                m_skitching = false;
                m_skitchCarIdx = -1;
                m_skitchCooldown = 0.5f;
            } else {
                Vec3 hDir{carDir.x, 0.0f, carDir.z};
                if (hDir.len2() < 1e-4f) hDir = fwdFromYaw(m_yaw);
                else hDir = hDir.normalized();
                Vec3 carRgt{-hDir.z, 0.0f, hDir.x};

                m_skitchTime += dt;
                float targetTowSpd = clampf(std::max(carSpd * 1.85f, 21.0f), 16.0f, 21.5f);
                m_skitchSpeed = dampf(m_skitchSpeed, targetTowSpd, 1.35f, dt);
                m_skitchLateralOff = clampf(m_skitchLateralOff + in.steer * dt * 1.35f, -0.52f, 0.52f);

                Vec3 targetPos = bumperPos - hDir * 0.58f + carRgt * m_skitchLateralOff;
                m_pos = dampv(m_pos, targetPos, 15.0f, dt);
                SupportInfo sup = world.supportInfo(m_pos.x, m_pos.z, m_pos.y + 1.2f);
                m_pos.y = sup.y;
                m_groundY = sup.y;
                m_supNormal = sup.normal;
                m_curSurf = sup.surf;
                m_yaw = dampAngle(m_yaw, yawFromDir(hDir), 12.0f, dt);
                m_bodyYaw = m_yaw;
                m_vel = hDir * m_skitchSpeed;
                m_speedTuck = dampf(m_speedTuck, 0.65f, 6.0f, dt);
                m_carveLean = dampf(m_carveLean, in.steer * 0.45f, 8.0f, dt);
                m_truckSteer = dampf(m_truckSteer, in.steer * 0.6f, 10.0f, dt);
                m_line.addLivePoints(110.0f * dt);

                bool wantRelease = !in.skitchHeld || in.popPressed || fr.triggered;
                if (wantRelease) {
                    m_skitching = false;
                    m_skitchCarIdx = -1;
                    m_skitchCooldown = 0.70f;
                    m_skitchImmunityTimer = 0.90f; // clean grace while whipping past the car!

                    float sideSign = (std::fabs(in.steer) > 0.1f)
                                   ? (in.steer > 0.0f ? 1.0f : -1.0f)
                                   : (m_skitchLateralOff >= 0.0f ? 1.0f : -1.0f);
                    Vec3 slingDir = (hDir + carRgt * (sideSign * 0.30f)).normalized();
                    float slingSpd = clampf(m_skitchSpeed + 2.6f, 15.0f, 23.5f);
                    m_vel = slingDir.projectOnPlane(sup.normal).normalized() * slingSpd;
                    m_yaw = yawFromDir(slingDir);
                    m_bodyYaw = m_yaw;

                    if (m_skitchTime > 0.28f) {
                        if (m_line.recordTrick("SKITCH BOOST", "SKITCH_BOOST", 300)) {
                            emitAudio(AUD_MULT_UP, 1.0f);
                        }
                        m_line.setNotice("SKITCH BOOST!", 1.5f);
                        emitAudio(AUD_FLIP_WHOOSH, 1.0f);
                        m_camera.addFlash(0.14f);
                    }
                    if (fr.triggered) {
                        doOllie(fr.popPower, fr.isNollie || in.nollieMod, fr.flip, world);
                    } else if (in.popPressed) {
                        doOllie(0.88f, in.nollieMod, FLIP_NONE, world);
                    }
                    return;
                }
                return;
            }
        }
    } else {
        m_skitchPrompt = false;
        m_skitching = false;
        m_skitchCarIdx = -1;
    }

    // Coffin / Luge: hold both grabs while rolling to lie down, add push (W / A) for the luge
    {
        bool wantLay = in.grabLeftHeld && in.grabRightHeld && !m_reverting && !m_powersliding;
        if (m_lay == LAY_NONE) {
            if (wantLay && m_horizSpeed > 2.2f) {
                m_lay = LAY_COFFIN;
                m_pushTimer = 0.0f;
                if (m_line.recordTrick("COFFIN", "COFFIN", 150)) emitAudio(AUD_MULT_UP, 0.9f);
            }
        } else if (!wantLay || m_horizSpeed < 0.9f) {
            m_lay = LAY_NONE;
            m_footShuffle = std::max(m_footShuffle, 0.6f);
        } else if (in.pushHeld && m_lay != LAY_LUGE) {
            m_lay = LAY_LUGE;
            if (m_line.recordTrick("LUGE", "LUGE", 200)) emitAudio(AUD_MULT_UP, 0.9f);
        } else if (!in.pushHeld && m_lay != LAY_COFFIN) {
            m_lay = LAY_COFFIN;
        }
    }
    const bool lying = (m_lay != LAY_NONE);
    if (lying) m_line.addLivePoints((m_lay == LAY_LUGE ? 60.0f : 40.0f) * clampf(m_horizSpeed / 8.0f, 0.0f, 1.5f) * dt);

    // Pre-pop keyboard trick buffer (if player taps Arrow while holding crouch)
    if (in.kbTrickPressed && !in.deckCyclePressed && !in.todCyclePressed) {
        m_bufferedFlip = FlickIt::classifyKeyboardDir(in.kbTrickX, in.kbTrickY, in.kbTrickDoubleTap,
                                                      false, false, effectiveGoofy());
        m_bufferedFlipTimer = 0.28f;
    }

    // Snappier Skate 3 crouch-to-pop anticipation (keyboard crouch OR Flick-It load)
    float targetCrouch = lying ? 0.0f : std::max(in.crouchHeld ? 1.0f : 0.0f, m_flick.crouchLoad());
    m_crouch = dampf(m_crouch, targetCrouch, targetCrouch > m_crouch ? 12.5f : 18.0f, dt);

    // Pre-pop spin windup while crouched (hold A/D before pop for fast 360/540/720!)
    if (m_crouch > 0.25f && std::fabs(in.steer) > 0.15f) {
        m_spinWindup = clampf(m_spinWindup + in.steer * dt * 2.8f, -1.0f, 1.0f);
    } else if (m_crouch < 0.15f) {
        m_spinWindup = dampf(m_spinWindup, 0.0f, 8.0f, dt);
    }

    // Hippie Jump on flat ground only; on ramps/bowls, Shift(pump)+Space pops a clean ollie!
    if (in.hippieJumpPressed && !lying) {
        if (m_onTransition || m_supNormal.y < 0.92f) {
            doOllie(clampf(0.80f + m_crouch * 0.20f, 0.80f, 1.0f), in.nollieMod, FLIP_NONE, world);
        } else {
            doHippieJump(world);
        }
        return;
    }

    // No-Comply (left grab + pop) / Boneless (right grab + pop): front foot pushes off the ground
    auto applyPopStyle = [&]() {
        if (m_onTransition || in.grabLeftHeld == in.grabRightHeld) return;
        if (m_activeFlip != FLIP_OLLIE && m_activeFlip != FLIP_NOLLIE) return;
        m_popStyle = in.grabLeftHeld ? POP_NO_COMPLY : POP_BONELESS;
        m_popGrabLock = (m_popStyle == POP_NO_COMPLY);
        m_activeFlip = FLIP_OLLIE;
        m_flipWasNollie = false;
        m_vel.y += (m_popStyle == POP_BONELESS ? 0.75f : 0.35f);
        m_line.setNotice(m_popStyle == POP_BONELESS ? "BONELESS" : "NO COMPLY", 1.1f);
    };

    // Flick-It pop!
    if (fr.triggered && !lying) {
        doOllie(fr.popPower, fr.isNollie || in.nollieMod, fr.flip, world);
        applyPopStyle();
        return;
    }
    // Keyboard crouch-release (even 1-frame Space tap!) or Space press while already crouched!
    if (!lying && in.crouchReleased && m_crouch > 0.01f) {
        doOllie(clampf(0.56f + m_crouch * 0.44f, 0.56f, 1.0f), in.nollieMod, FLIP_NONE, world);
        applyPopStyle();
        return;
    }
    if (!lying && in.popPressed && (!in.crouchHeld || m_crouch > 0.25f)) {
        doOllie(clampf(0.64f + m_crouch * 0.36f, 0.64f, 1.0f), in.nollieMod, FLIP_NONE, world);
        applyPopStyle();
        return;
    }

    // Enter Manual / Nose Manual from ground
    int manIntent = m_flick.manualIntent();
    if (!lying && (in.manualBackHeld || in.manualFrontHeld || manIntent != 0) && m_horizSpeed > 1.6f) {
        bool nose = in.manualFrontHeld || (manIntent < 0);
        enterManual(nose);
        return;
    }

    // Revert on ground (or landing save!)
    if (!lying && in.revertPressed && !m_powersliding && (m_revertSaveWindow > 0.0f || std::fabs(in.steer) < 0.45f)) {
        tryRevert();
    }
    if (m_reverting) {
        m_revertTimer -= dt;
        float t = clampf(1.0f - m_revertTimer / 0.24f, 0.0f, 1.0f);
        float ease = t * t * (3.0f - 2.0f * t);
        m_yaw = wrapAngle(m_revertStartYaw + m_revertDir * PI * ease);
        if (m_revertTimer <= 0.0f) {
            m_reverting = false;
            m_yaw = wrapAngle(m_revertStartYaw + m_revertDir * PI);
            m_footShuffle = 0.65f;
        }
    }

    // 1. Surface query & 3D slope tangent projection FIRST (before rollback check, push & lateral grip!)
    SupportInfo sup = world.supportInfo(m_pos.x, m_pos.z, m_pos.y + World::STEP);
    m_supNormal = sup.normal;
    m_curSurf = sup.surf;
    bool onSlope = m_onTransition || sup.onRamp || sup.onBowl || (sup.normal.y < 0.985f);

    // Project 3D velocity onto surface tangent while preserving kinetic energy on curved transitions!
    float preLen = m_vel.len();
    Vec3 tangVel = m_vel.projectOnPlane(sup.normal);
    if ((sup.onRamp || sup.onBowl) && preLen > 0.5f && tangVel.len() > 0.1f) {
        tangVel = tangVel.normalized() * lerpf(tangVel.len(), preLen, 0.96f);
    }
    m_vel = tangVel;

    // Downhill Speed Tuck (Observatory Hill Deathrace, 38m Dam Spillway & Mega-Ramp):
    // Hold Shift/Ctrl at > 52 km/h (14.4 m/s) on slopes -> streamlined aero tuck hitting 90-110 km/h!
    bool goingDownhill = (m_vel.y < -0.45f) && (sup.normal.y < 0.992f);
    float speedKmh = preLen * 3.6f;
    float wantTuck = 0.0f;
    if (!m_powersliding && !m_reverting && m_pushTimer <= 0.0f) {
        if ((in.pumpHeld || in.crouchHeld) && speedKmh > 50.0f && (goingDownhill || sup.onRamp || speedKmh > 66.0f)) {
            wantTuck = clampf((speedKmh - 46.0f) / 26.0f, 0.25f, 1.0f);
        } else if (goingDownhill && speedKmh > 70.0f) {
            // Automatic aerodynamic tuck lean on blazing fast downhill runs
            wantTuck = clampf((speedKmh - 68.0f) / 28.0f, 0.0f, 0.72f);
        }
    }
    m_speedTuck = dampf(m_speedTuck, wantTuck, 6.5f, dt);

    // 2. Apply 3D slope gravity tangent FIRST (decelerates smoothly going UP, accelerates back DOWN!)
    Vec3 slopeGrav = Vec3(0.0f, -GRAV, 0.0f).projectOnPlane(sup.normal);
    float downhillBoost = (goingDownhill && m_speedTuck > 0.1f) ? (1.0f + m_speedTuck * 0.24f) : 1.0f;
    m_vel += slopeGrav * (downhillBoost * dt);

    // 3. V4 AUTOMATIC 180° RAMP ROLLBACK / FAKIE AUTO-DIRECTION FLIP (BEFORE push & wheel grip!)
    {
        Vec3 hVel{m_vel.x, 0.0f, m_vel.z};
        float hSpd = hVel.len();
        float fwdDot = hVel.dot(fwdFromYaw(m_yaw));
        bool brakingToDeadStop = in.brakeHeld && !onSlope && hSpd < 1.2f;
        if (!m_reverting && !m_powersliding && !brakingToDeadStop && m_rollbackCooldown <= 0.0f) {
            bool slopeRollback = onSlope && (fwdDot < -0.22f) && (hSpd > 0.24f);
            bool anyRollback   = (fwdDot < -0.35f) && (hSpd > 0.45f);
            if (slopeRollback || anyRollback) {
                m_yaw = wrapAngle(yawFromDir(hVel));
                m_bodyYaw = m_yaw;
                m_isFakie = !m_isFakie;
                m_isSwitch = !m_isSwitch;
                m_rollbackCooldown = 0.25f;
                m_fakieRollbackTimer = 0.85f;
                m_footShuffle = std::max(m_footShuffle, 0.60f);
                m_pushTimer = 0.0f; // clear any uphill push so W immediately accelerates downhill!
                if (m_line.currentTrickTimer() <= 0.01f) {
                    m_line.setNotice(m_isFakie ? "FAKIE" : (m_isSwitch ? "SWITCH" : "REGULAR"), 0.85f);
                }
            }
        }
    }

    // 4. Pushing (Regular or Mongo) along the CURRENT (or just-flipped downhill!) travel heading!
    // Smoothly taper uphill kick-pushes on steep transitions (>=24 deg) so holding W up a quarterpipe
    // rolls over cleanly and then IMMEDIATELY pushes 100% downhill after auto-flip!
    float curHorizSpd = std::hypot(m_vel.x, m_vel.z);
    Vec3 pushFwd = fwdFromYaw(m_yaw).projectOnPlane(sup.normal).normalized();
    if (pushFwd.len2() < 0.01f) pushFwd = fwdFromYaw(m_yaw);
    bool facingSteepUphill = onSlope && (pushFwd.dot(slopeGrav) < -0.5f);
    float uphillPushScale = facingSteepUphill
                          ? clampf((sup.normal.y - 0.88f) / 0.08f, 0.0f, 1.0f)
                          : 1.0f;

    float cap = in.sprintHeld ? SPRINT_PUSH_CAP : PUSH_CAP;
    if ((in.pushTap || in.mongoPushTap || (in.pushHeld && m_pushTimer <= 0.0f)) &&
        curHorizSpd < cap && !m_powersliding && !lying && uphillPushScale > 0.05f) {
        if (m_pushTimer <= 0.0f) {
            m_pushTimer = m_pushDur;
            m_mongoPush = in.mongoPushTap || m_isSwitch;
            m_pushFootAudioFired = false;
        }
    }
    float targetPushImp = 0.0f;
    if (m_pushTimer > 0.0f) {
        float prevPhase = 1.0f - m_pushTimer / m_pushDur;
        m_pushTimer = std::max(0.0f, m_pushTimer - dt);
        float phase = 1.0f - m_pushTimer / m_pushDur;
        if (!m_pushFootAudioFired && prevPhase < 0.28f && phase >= 0.28f) {
            m_pushFootAudioFired = true;
            emitAudio(AUD_PUSH_FOOT, 0.7f);
        }
        // Push impulse peaks smoothly during foot pavement strike (0.16..0.68)
        if (phase > 0.16f && phase < 0.68f && curHorizSpd < cap && uphillPushScale > 0.05f) {
            float strike = std::sin(clampf((phase - 0.16f) / 0.52f, 0.0f, 1.0f) * PI);
            targetPushImp = strike * uphillPushScale;
            float boost = (in.pushTap || in.sprintHeld) ? 1.25f : 1.0f;
            m_vel += pushFwd * (PUSH_ACCEL * boost * uphillPushScale * (0.65f + 0.65f * strike) * dt);
        }
        if (m_pushTimer <= 0.0f) {
            m_footShuffle = std::max(m_footShuffle, 0.45f);
        }
    }
    m_pushImpulse = dampf(m_pushImpulse, targetPushImp, 18.0f, dt);

    // 5. Smooth, generous Skate 3 Bowl/Transition/Downhill Pumping! (Shift or LT/RT builds real vert height!)
    float wantPumpSquat = 0.0f;
    if ((sup.onRamp || sup.onBowl || sup.normal.y < 0.96f) && in.pumpHeld && preLen > 1.4f) {
        float slopeChange = std::fabs(sup.normal.y - m_prevNormalY) / std::max(dt, 1e-4f);
        bool onCurve = (slopeChange > 0.03f || sup.normal.y < 0.96f);
        float pumpStrength = (onCurve ? 6.8f : (sup.onBowl ? 3.8f : 2.6f)) * dp.pumpMul;
        if (onCurve && std::fabs(m_vel.y) > 0.45f) pumpStrength += 2.2f * dp.pumpMul;
        if (goingDownhill && m_speedTuck > 0.2f) pumpStrength += 1.8f * m_speedTuck;
        Vec3 dir = m_vel.normalized();
        if (dir.len2() > 0.01f && m_vel.len() < 32.5f) {
            m_vel += dir * (pumpStrength * dt);
        }
        wantPumpSquat = onCurve ? 0.42f : 0.24f;
    }
    m_pumpSquat = dampf(m_pumpSquat, wantPumpSquat, 10.0f, dt);
    m_prevNormalY = sup.normal.y;

    // 6. Carving & Wheel-Aligned Lateral Grip along the NEW m_yaw!
    curHorizSpd = std::hypot(m_vel.x, m_vel.z);
    bool wantPowerslide = in.powerslideHeld && curHorizSpd > 3.6f && !m_reverting && !lying;
    if (wantPowerslide && !m_powersliding) {
        emitAudio(AUD_POWERSLIDE_BURST, clampf(curHorizSpd / 12.0f, 0.4f, 1.0f));
        m_powerslideScoreTimer = 0.0f;
    }
    m_powersliding = wantPowerslide;

    float steer = in.steer;
    float yawRate = steer * (2.35f - clampf(curHorizSpd * 0.042f, 0.0f, 0.92f));
    if (m_powersliding) yawRate *= 0.45f;
    if (lying) yawRate *= 0.5f;
    if (!m_reverting) m_yaw = wrapAngle(m_yaw + yawRate * dt);
    m_bodyYaw = m_yaw;

    m_truckSteer = dampf(m_truckSteer, steer, 12.0f, dt);
    m_lean = dampf(m_lean, steer * (m_powersliding ? 0.85f : 0.62f), 9.0f, dt);
    // Centrifugal carve bank increases smoothly with speed & turn rate for authentic bowl/hairpin carving!
    float centriCarve = clampf(steer * (0.45f + clampf(curHorizSpd / 22.0f, 0.0f, 0.55f)), -1.0f, 1.0f);
    if (m_powersliding) centriCarve = steer * 0.95f;
    m_carveLean = dampf(m_carveLean, centriCarve, 8.0f, dt);
    m_slideYaw = dampf(m_slideYaw, m_powersliding ? (steer >= 0.0f ? 1.32f : -1.32f) : 0.0f, 12.0f, dt);

    // Decompose tangent velocity into board-aligned forward & lateral components
    Vec3 boardFwd = fwdFromYaw(m_yaw).projectOnPlane(sup.normal).normalized();
    if (boardFwd.len2() < 0.01f) boardFwd = fwdFromYaw(m_yaw);
    Vec3 boardRgt = boardFwd.cross(sup.normal).normalized();
    float vFwd = m_vel.dot(boardFwd);
    float vLat = m_vel.dot(boardRgt);

    if (m_powersliding) {
        // Low lateral grip + strong braking drag + urethane smoke + score!
        float drag = 3.2f;
        m_vel -= m_vel * (drag * dt);
        m_powerslideScoreTimer += dt;
        m_line.addLivePoints(130.0f * dt);
        if (m_powerslideScoreTimer > 0.35f) {
            m_line.setNotice("POWERSLIDE", 0.5f);
        }
        if (randf(m_rng) < 22.0f * dt) {
            emitDust(m_pos + Vec3(0, 0.05f, 0), 1, 0.45f, -m_vel * 0.15f, PART_SKID_SMOKE);
        }
    } else if (!m_reverting) {
        // Authentic urethane tire carving: strong lateral grip redirects momentum into forward arc,
        // without artificially yanking velocity back uphill right at ramp apex reversal!
        float latGrip = (sup.surf == SURF_GRASS) ? 5.0f : 15.0f;
        if (onSlope && vFwd < 0.45f) {
            float apexGrip = clampf(vFwd / 0.45f, 0.0f, 1.0f);
            float softLat = vLat * std::exp(-(latGrip * (0.15f + 0.85f * apexGrip)) * dt);
            m_vel = boardFwd * vFwd + boardRgt * softLat;
        } else {
            float latTransfer = vLat * (1.0f - std::exp(-latGrip * dt));
            float newLat = vLat - latTransfer;
            float signF = (vFwd >= 0.0f) ? 1.0f : -1.0f;
            float speedPreserved = std::hypot(vFwd, vLat) * (1.0f - std::fabs(steer) * 0.055f * dt);
            float newFwd = lerpf(vFwd, signF * speedPreserved, 1.0f - std::exp(-latGrip * 0.85f * dt));
            m_vel = boardFwd * newFwd + boardRgt * newLat;
        }
    }

    // Emit persistent black urethane skid marks (kind=0) during powerslides & reverts!
    if ((m_powersliding || m_reverting) && curHorizSpd > 2.2f && sup.surf != SURF_GRASS) {
        m_skidDecalAcc += curHorizSpd * dt;
        if (m_skidDecalAcc >= 0.38f) {
            m_skidDecalAcc = 0.0f;
            Vec3 vDir = m_vel.projectOnPlane(sup.normal).normalized();
            if (vDir.len2() < 0.01f) vDir = boardFwd;
            DecalQuad dq;
            dq.pos    = m_pos + sup.normal * 0.014f;
            dq.normal = sup.normal;
            dq.fwd    = vDir;
            dq.halfW  = m_powersliding ? 0.17f : 0.14f;
            dq.halfL  = 0.26f;
            dq.color  = {0.07f, 0.07f, 0.08f, m_powersliding ? 0.68f : 0.52f};
            dq.kind   = 0; // urethane skid mark
            dq.age    = 0.0f;
            emitDecal(dq);
        }
    } else {
        m_skidDecalAcc = 0.0f;
    }

    // Surface rolling resistance, speed-tuck aero drag reduction & foot brake
    float rollFric = 0.21f;
    if (sup.surf == SURF_ASPHALT) rollFric = goingDownhill ? 0.11f : 0.28f;
    else if (sup.surf == SURF_WOOD) rollFric = 0.13f; // fast Skatelite mega-ramp!
    else if (sup.surf == SURF_GRASS) rollFric = 2.60f;
    rollFric *= lerpf(1.0f, 0.36f, m_speedTuck); // aerodynamic speed tuck cuts drag sharply!
    if (m_lay == LAY_LUGE) rollFric *= 0.45f;
    else if (m_lay == LAY_COFFIN) rollFric *= 0.7f;
    if (in.brakeHeld && !m_powersliding) rollFric += 3.2f;
    m_vel -= m_vel * (rollFric * dt);

    float spd = m_vel.len();
    if (spd > MAX_SPEED) m_vel *= (MAX_SPEED / spd);

    // Integrate 3D position!
    Vec3 nextPos = m_pos + m_vel * dt;
    WallHit wh = world.collideSphere(nextPos, m_vel, 0.28f);
    if (wh.hit) {
        float headOn = -m_vel.dot(wh.normal);
        if (headOn > dp.wallBailSpeed) {
            m_pos = nextPos;
            triggerBail("SKATED INTO A WALL", wh.normal, world);
            return;
        }
        // Glancing deflection along wall (protects high-speed guardrail grazes on Observatory Hill)
        m_vel = m_vel.projectOnPlane(wh.normal) * 0.78f;
    }

    // Check ground continuity vs Ramp / Bowl / Vert Lip Launch!
    SupportInfo nextSup = world.supportInfo(nextPos.x, nextPos.z, nextPos.y + World::STEP);
    float drop = nextPos.y - nextSup.y;

    bool steepTransitionLaunch = (sup.onRamp || sup.onBowl) && sup.normal.y < 0.62f && m_vel.y > 2.2f && drop > 0.14f;
    bool normalDropOff = (drop > 0.26f) || (m_vel.y > 1.8f && drop > 0.14f);

    if (steepTransitionLaunch || normalDropOff) {
        m_pos = nextPos;
        if (steepTransitionLaunch) {
            float launchSpd = m_vel.len();
            float pumpLift = in.pumpHeld ? 1.12f : 1.0f;
            Vec3 inward = Vec3(sup.normal.x, 0.0f, sup.normal.z).normalized();
            m_vel = inward * (launchSpd * 0.14f) + Vec3(0.0f, std::max(m_vel.y, launchSpd * 0.92f) * pumpLift, 0.0f);
        }
        if (!steepTransitionLaunch) {
            // Rolling off a lip without popping must not snap into a grind on that same lip
            m_grindLockoutEdge = world.findNearestGrind(m_pos, dp.grindSnapDist * 1.5f, -1);
            m_grindLockoutTimer = 0.35f;
        }
        m_state = S_AIR;
        m_airTime = 0.0f;
        m_fallStartY = m_pos.y;
        m_totalAirSpin = 0.0f;
        m_activeFlip = FLIP_NONE;
        m_flipCaught = true;
        m_flipScored = false;
        m_lateFlipDone = false;
        m_grab = GRAB_NONE;
        m_scoredGrab = GRAB_NONE;
        m_powersliding = false;
        m_slideYaw = 0.0f;
        m_wallriding = false;
        std::fill(m_gapVisited.begin(), m_gapVisited.end(), false);
    } else {
        m_pos = {nextPos.x, nextSup.y, nextPos.z};
        m_groundY = nextSup.y;
        m_supNormal = nextSup.normal;
        m_curSurf = nextSup.surf;
        m_onTransition = nextSup.onRamp || nextSup.onBowl || nextSup.normal.y < 0.985f;
    }

    // Living traffic collision check on streets
    checkTrafficCollision(world, living);
}

void Game::updateManual(float dt, const World& world, LivingWorld* living) {
    const InputState& in = m_input.state();

    if (m_dropperActive) {
        m_state = S_GROUND;
        m_manualPitch = 0.0f;
        m_balance = m_balVel = 0.0f;
        return;
    }

    if (in.offBoardPressed) {
        toggleOffBoard(world);
        return;
    }

    // Flick-It out of manual!
    FlickResult fr = m_flick.update(in, dt, false, false, effectiveGoofy());
    if (fr.triggered) {
        m_line.recordTrick(formatManualCallout(m_noseManual, m_isSwitch, m_isFakie), "MANUAL",
                           120 + (int)(m_manualTime * 160.0f));
        doOllie(fr.popPower, m_noseManual || fr.isNollie || in.nollieMod, fr.flip, world);
        return;
    }
    if (in.popPressed) {
        m_line.recordTrick(formatManualCallout(m_noseManual, m_isSwitch, m_isFakie), "MANUAL",
                           120 + (int)(m_manualTime * 160.0f));
        doOllie(0.68f, m_noseManual || in.nollieMod, FLIP_NONE, world);
        return;
    }

    // Exit manual cleanly if player stops holding manual keys/stick or slows down too much
    int manIntent = m_flick.manualIntent();
    bool stillHeld = (m_noseManual ? (in.manualFrontHeld || manIntent < 0)
                                   : (in.manualBackHeld  || manIntent > 0));
    if (!stillHeld || m_horizSpeed < 1.1f) {
        if (m_manualTime > 0.35f) {
            if (m_line.recordTrick(formatManualCallout(m_noseManual, m_isSwitch, m_isFakie), "MANUAL",
                                   100 + (int)(m_manualTime * 160.0f))) {
                emitAudio(AUD_MULT_UP, 0.85f);
            }
        }
        m_state = S_GROUND;
        m_manualPitch = 0.0f;
        m_balance = m_balVel = 0.0f;
        return;
    }

    m_manualTime += dt;
    m_line.addLivePoints(175.0f * dt);

    // Inverted-pendulum vertical balance (scaled by Easy/Normal/Hardcore difficulty)
    float wMul = diffParams().balWobbleMul;
    m_balNoise = dampf(m_balNoise, randRange(m_rng, -1.8f, 1.8f) * wMul, 4.0f, dt);
    float balCtrl = in.moveY * 5.8f;
    float balAcc = m_balance * (3.1f * wMul) + m_balNoise + balCtrl;
    m_balVel = dampf(m_balVel + balAcc * dt, 0.0f, 3.2f, dt);
    m_balance += m_balVel * dt;
    if (std::fabs(m_balance) > 1.0f) {
        triggerBail(m_noseManual ? "NOSE MANUAL SCRAPE" : "LOOPED OUT", -fwdFromYaw(m_yaw), world);
        return;
    }
    m_manualPitch = (m_noseManual ? -1.0f : 1.0f) * (0.75f + m_balance * 0.25f);
    m_windmilling = dampf(m_windmilling, clampf(m_balance * 1.15f + m_balVel * 0.22f, -1.0f, 1.0f), 10.0f, dt);

    // Gentle steering & rolling physics while manualing
    SupportInfo sup = world.supportInfo(m_pos.x, m_pos.z, m_pos.y + World::STEP);
    m_supNormal = sup.normal;
    m_curSurf = sup.surf;
    m_vel = m_vel.projectOnPlane(sup.normal);
    m_vel += Vec3(0, -GRAV, 0).projectOnPlane(sup.normal) * dt;

    float steer = in.steer;
    m_yaw = wrapAngle(m_yaw + steer * 1.45f * dt);
    m_bodyYaw = m_yaw;
    m_truckSteer = dampf(m_truckSteer, steer, 10.0f, dt);
    m_lean = dampf(m_lean, steer * 0.45f, 8.0f, dt);
    m_carveLean = dampf(m_carveLean, m_lean, 8.0f, dt);

    Vec3 fwd = fwdFromYaw(m_yaw).projectOnPlane(sup.normal).normalized();
    float spd = m_vel.len();
    float signF = (m_vel.dot(fwd) >= 0.0f) ? 1.0f : -1.0f;
    m_vel = fwd * (signF * spd * (1.0f - 0.34f * dt));

    Vec3 nextPos = m_pos + m_vel * dt;
    WallHit wh = world.collideSphere(nextPos, m_vel, 0.28f);
    if (wh.hit && -m_vel.dot(wh.normal) > 6.5f) {
        m_pos = nextPos;
        triggerBail("SLAMMED MANUAL", wh.normal, world);
        return;
    }

    SupportInfo nextSup = world.supportInfo(nextPos.x, nextPos.z, nextPos.y + World::STEP);
    if (nextPos.y - nextSup.y > 0.25f) {
        // Rolled off a Manny Pad while manualing!
        m_pos = nextPos;
        m_state = S_AIR;
        m_airTime = 0.05f;
        m_fallStartY = m_pos.y;
        m_totalAirSpin = 0.0f;
        m_activeFlip = FLIP_NONE;
        m_flipCaught = true;
        m_manualPitch = 0.0f;
        m_balance = m_balVel = 0.0f;
    } else {
        m_pos = {nextPos.x, nextSup.y, nextPos.z};
        m_groundY = nextSup.y;
    }

    checkTrafficCollision(world, living);
}

void Game::updateAir(float dt, const World& world, LivingWorld* living) {
    const InputState& in = m_input.state();

    // On-demand Hall of Meat dive launch in mid-air (Backspace / Ctrl+B / LT+RT+L3+R3)!
    if (!m_dropperActive && in.manualBailPressed) {
        m_vel += fwdFromYaw(m_yaw) * 2.4f + Vec3(0.0f, 1.4f, 0.0f);
        triggerBail("HALL OF MEAT DIVE", fwdFromYaw(m_yaw), world);
        m_bailPose = BAIL_TORPEDO;
        return;
    }

    m_airTime += dt;
    if (m_pos.y > m_fallStartY) m_fallStartY = m_pos.y;

    // ---- Active Skate 3 Wallride & Wallie Pop-Off ----
    if (m_wallriding) {
        m_wallrideTimer += dt;
        m_vel.y -= GRAV * 0.35f * dt;
        Vec3 hVel = Vec3(m_vel.x, 0.0f, m_vel.z).projectOnPlane(m_wallrideNormal);
        hVel *= std::max(0.0f, 1.0f - 0.30f * dt);
        m_vel.x = hVel.x;
        m_vel.z = hVel.z;
        if (hVel.len2() > 0.25f) {
            m_yaw = yawFromDir(hVel);
            m_bodyYaw = m_yaw;
        }
        m_lean = dampf(m_lean, m_wallrideSide * 0.65f, 10.0f, dt);
        m_carveLean = dampf(m_carveLean, m_wallrideSide * 0.65f, 10.0f, dt);
        m_line.addLivePoints(180.0f * dt);

        FlickResult wallFlick = m_flick.update(in, dt, true, false, effectiveGoofy());
        if (!m_dropperActive && (in.popPressed || wallFlick.triggered || in.kbTrickPressed)) {
            // WALLIE POP-OFF! Launches outward & upward cleanly (chains into flip tricks if flicked!)
            m_wallriding = false;
            m_wallrideCooldown = 0.45f;
            m_vel += m_wallrideNormal * 3.8f;
            m_vel.y = std::max(m_vel.y, 0.0f) + 5.2f * diffParams().popMul;
            m_popTimer = 0.22f;
            m_boardFlexVel += 12.0f;
            m_camera.addPopImpulse(0.85f);
            m_fallStartY = std::max(m_fallStartY, m_pos.y);

            if (m_line.recordTrick("WALLIE", "WALLIE", 350)) emitAudio(AUD_MULT_UP, 0.95f);
            emitAudio(AUD_POP, 1.0f);
            emitAudio(AUD_WALLRIDE, 0.85f);
            emitDust(m_pos - m_wallrideNormal * 0.25f, 10, 1.3f, m_wallrideNormal * 2.2f);
            m_camera.addShake(0.24f);

            if (wallFlick.triggered && wallFlick.flip != FLIP_NONE &&
                wallFlick.flip != FLIP_OLLIE && wallFlick.flip != FLIP_NOLLIE) {
                startFlip(wallFlick.flip, wallFlick.isNollie);
            } else if (in.kbTrickPressed) {
                FlipKind fk = FlickIt::classifyKeyboardDir(in.kbTrickX, in.kbTrickY, in.kbTrickDoubleTap,
                                                           false, false, effectiveGoofy());
                startFlip(fk, false);
            }
            return;
        }

        Vec3 nextPos = m_pos + m_vel * dt;
        WallHit wh = world.collideSphere(nextPos, m_vel, 0.30f);
        (void)wh;
        m_pos = nextPos;

        // Verify the wall still supports the skater; peel off cleanly at wall end or 0.65s max
        Vec3 probeOrig = m_pos + Vec3(0.0f, 0.45f, 0.0f);
        WallHit stillWall = world.raycast(probeOrig, probeOrig - m_wallrideNormal * 0.95f);
        if (stillWall.hit && stillWall.dist < 0.34f) {
            m_pos += m_wallrideNormal * (0.34f - stillWall.dist);
        }
        if (randf(m_rng) < 16.0f * dt) {
            emitDust(m_pos - m_wallrideNormal * 0.28f, 1, 0.45f, m_wallrideNormal * 1.1f, PART_SKID_SMOKE);
        }

        checkGapZones(world);
        SupportInfo sup = world.supportInfo(m_pos.x, m_pos.z, m_pos.y + 0.32f);
        m_groundY = sup.y;

        if (!stillWall.hit || m_wallrideTimer >= 0.65f || hVel.len() < 3.2f) {
            m_wallriding = false;
            m_wallrideCooldown = 0.45f;
            m_vel += m_wallrideNormal * 2.2f;
        }
        if (m_vel.y <= 0.0f && m_pos.y <= sup.y + 0.04f) {
            landOnGround(sup, world);
        }
        return;
    }

    m_vel.y -= GRAV * dt;

    // Backflip (S / stick back) and Frontflip (W / stick forward): needs real air, and the stick
    // must have been neutral since takeoff so holding push through an ollie never flips
    if (!m_hippieJump && !m_dropperActive) {
        if (std::fabs(in.moveY) < 0.3f) m_bodyFlipArmed = true;
        if (m_bodyFlipDir == 0) {
            bool want = m_bodyFlipArmed && std::fabs(in.moveY) > 0.7f && m_pos.y - m_groundY > 1.2f;
            m_bodyFlipHold = want ? m_bodyFlipHold + dt : 0.0f;
            if (m_bodyFlipHold > 0.10f) m_bodyFlipDir = (in.moveY > 0.0f) ? -1 : 1;
        } else {
            bool held = in.moveY * (float)(-m_bodyFlipDir) > 0.5f;
            float a = std::fabs(m_bodyFlip);
            if (held) {
                a += 7.6f * dt;
            } else {
                // Released: finish the rotation that is under way
                float target = 2.0f * PI * std::max(1.0f, std::ceil(a / (2.0f * PI) - 0.05f));
                a = std::min(target, a + 6.4f * dt);
            }
            m_bodyFlip = a * (float)m_bodyFlipDir;
        }
    }

    // 1. Mid-air spins (FS/BS 180..1080) boosted by pre-pop windup!
    float spinBoost = 1.0f + std::fabs(m_spinWindup) * 0.72f;
    float spinRate = in.steer * 5.2f * spinBoost;
    if (std::fabs(in.steer) < 0.08f && std::fabs(m_spinWindup) > 0.1f) {
        // Carry a touch of pre-windup impulse at start of jump
        spinRate = m_spinWindup * 2.2f * clampf(1.0f - m_airTime * 3.0f, 0.0f, 1.0f);
    }
    float dYaw = spinRate * dt;
    m_yaw = wrapAngle(m_yaw + dYaw);
    m_totalAirSpin += dYaw;
    m_airSpinFrontside = effectiveGoofy() ? (m_totalAirSpin >= 0.0f) : (m_totalAirSpin <= 0.0f);
    m_lean = dampf(m_lean, in.steer * 0.45f, 8.0f, dt);

    // Subtle mid-air balance windmilling during high-air floats or fast spins (when not grabbing)
    float airMill = (m_grab == GRAB_NONE)
                  ? clampf(spinRate * 0.14f + (m_airTime > 0.75f ? std::sin(m_airTime * 8.5f) * 0.35f : 0.0f), -1.0f, 1.0f)
                  : 0.0f;
    m_windmilling = dampf(m_windmilling, airMill, 9.0f, dt);

    // 2. Body Varial (R in air -> torso spins 180 independent of board!)
    if (!m_dropperActive && in.bodyVarialPressed && !m_bodyVarialActive && !m_hippieJump) {
        m_bodyVarialActive = true;
        m_bodyVarialPhase = 0.0f;
        m_isSwitch = !m_isSwitch;
        bool isSexChange = (m_activeFlip == FLIP_KICKFLIP || m_activeFlip == FLIP_HEELFLIP);
        const char* nm = isSexChange ? "SEX CHANGE" : "BODY VARIAL";
        if (m_line.recordTrick(nm, nm, isSexChange ? 480 : 340)) emitAudio(AUD_MULT_UP, 0.9f);
        emitAudio(AUD_FLIP_WHOOSH, 0.7f);
    }
    if (m_bodyVarialActive) {
        m_bodyVarialPhase = std::min(1.0f, m_bodyVarialPhase + dt / 0.30f);
        float ease = m_bodyVarialPhase * (2.0f - m_bodyVarialPhase);
        m_bodyVarialOffset = ease * PI;
        if (m_bodyVarialPhase >= 1.0f) {
            m_bodyVarialActive = false;
            m_bodyVarialOffset = 0.0f;
        }
    }
    m_bodyYaw = wrapAngle(m_yaw + m_bodyVarialOffset);

    // 3. Wall Footplant (F in air near a wall!)
    if (!m_dropperActive && in.footplantPressed) {
        tryFootplant(world);
    }

    // 4. Grabs (15 Skate 3 grabs with float score accumulator!)
    GrabKind wantGrab = m_dropperActive ? GRAB_NONE : classifyGrab(in.grabLeftHeld, in.grabRightHeld, in.grabDir);
    if (m_popGrabLock) {
        if (!in.grabLeftHeld && !in.grabRightHeld) m_popGrabLock = false;
        else wantGrab = GRAB_NONE;
    }
    if (!m_hippieJump && (m_activeFlip == FLIP_NONE || m_flipCaught || !getFlipSpec(m_activeFlip).isFlip)) {
        if (wantGrab != GRAB_NONE && m_grab == GRAB_NONE) {
            const GrabSpec& gs = getGrabSpec(wantGrab);
            int spinDeg = (int)std::round(std::fabs(m_totalAirSpin) / PI) * 180;
            std::string nm = formatGrabCallout(wantGrab, spinDeg, m_airSpinFrontside);
            if (m_scoredGrab != wantGrab) {
                if (m_line.recordTrick(nm, gs.name, gs.initBonus)) emitAudio(AUD_MULT_UP, 0.85f);
                m_scoredGrab = wantGrab;
            }
        }
        m_grab = wantGrab;
    } else {
        m_grab = GRAB_NONE;
    }
    m_grabBlend = dampf(m_grabBlend, (m_grab != GRAB_NONE) ? 1.0f : 0.0f, 16.0f, dt);
    if (m_grab != GRAB_NONE) {
        const GrabSpec& gs = getGrabSpec(m_grab);
        m_line.addLivePoints(gs.pointsPerSec * dt);
    }

    // 5. Air Flip / Double Flip / Late Flip / Fingerflip / Darkcatch!
    FlickResult airFlick = m_flick.update(in, dt, true, m_grab != GRAB_NONE, effectiveGoofy());
    if (!m_hippieJump && !m_dropperActive) {
        bool canInitialFlip = (m_activeFlip == FLIP_NONE || !getFlipSpec(m_activeFlip).isFlip);
        bool canLateFlip = (!m_lateFlipDone && m_flipCaught && m_airTime > 0.24f);

        if (in.kbTrickPressed) {
            if (m_grab != GRAB_NONE) {
                m_grab = GRAB_NONE;
                startFlip(FlickIt::classifyKeyboardDir(in.kbTrickX, in.kbTrickY, false, true, false,
                                                       effectiveGoofy()), false);
                m_lateFlipDone = true;
            } else if (canInitialFlip) {
                FlipKind fk = FlickIt::classifyKeyboardDir(in.kbTrickX, in.kbTrickY, in.kbTrickDoubleTap,
                                                           false, false, effectiveGoofy());
                startFlip(fk, m_flipWasNollie);
            } else if (!m_flipCaught && m_flipPhase < 0.65f && in.kbTrickDoubleTap) {
                // Upgrade Kickflip -> Double Kickflip, Heelflip -> Double Heelflip mid-flip!
                if (m_activeFlip == FLIP_KICKFLIP) m_activeFlip = FLIP_DOUBLE_KICK;
                else if (m_activeFlip == FLIP_HEELFLIP) m_activeFlip = FLIP_DOUBLE_HEEL;
                else if (m_activeFlip == FLIP_BS_SHUVIT || m_activeFlip == FLIP_FS_SHUVIT) m_activeFlip = FLIP_360_SHUVIT;
            } else if (canLateFlip) {
                FlipKind fk = FlickIt::classifyKeyboardDir(in.kbTrickX, in.kbTrickY, false,
                                                           false, true, effectiveGoofy());
                startFlip(fk, false);
                m_lateFlipDone = true;
            }
        } else if (airFlick.triggered) {
            if (m_grab != GRAB_NONE) {
                m_grab = GRAB_NONE;
                startFlip(airFlick.flip, false);
                m_lateFlipDone = true;
            } else if (canInitialFlip) {
                startFlip(airFlick.flip, m_flipWasNollie);
            } else if (canLateFlip) {
                startFlip(airFlick.flip, false);
                m_lateFlipDone = true;
            }
        }
    }

    // Advance flip animation, front-foot ankle roll & catch mechanic
    if (m_activeFlip != FLIP_NONE && getFlipSpec(m_activeFlip).isFlip) {
        const FlipSpec& fs = getFlipSpec(m_activeFlip);

        if (!m_flipCaught) {
            m_flipPhase += dt / std::max(fs.duration, 0.12f);
            if (in.darkcatchHeld && m_flipPhase >= 0.48f && std::fabs(fs.rollTurns) >= 0.9f) {
                m_flipPhase = 0.50f;
                m_darkcatch = true;
                m_flipCaught = true;
                emitAudio(AUD_CATCH, 0.85f);
            } else if (m_flipPhase >= 1.0f) {
                m_flipPhase = 1.0f;
                m_flipCaught = true;
                emitAudio(AUD_CATCH, 0.85f);
            }
        } else if (m_darkcatch && !in.darkcatchHeld) {
            // Releasing Darkcatch finishes the second half of the flip cleanly!
            m_darkcatch = false;
            m_flipCaught = false;
        }

        float ph = m_flipPhase;
        float ease = ph * (1.35f - 0.35f * ph);
        float stanceSign = effectiveGoofy() ? -1.0f : 1.0f;
        m_boardRoll  = ease * fs.rollTurns  * TAU * stanceSign;
        m_boardSpin  = ease * fs.yawTurns   * TAU * stanceSign;
        m_boardPitch = ease * fs.pitchTurns * TAU;
        m_boardLift  = std::sin(clampf(ph, 0.0f, 1.0f) * PI) * fs.popLift;

        // Crisp front-foot ankle flick impulse during first 48% of flip
        float flickEnv = (ph < 0.48f) ? std::sin((ph / 0.48f) * PI) : 0.0f;
        float flickDir = (fs.rollTurns > 0.1f) ? 1.0f : (fs.rollTurns < -0.1f ? -1.0f : 0.0f);
        m_flickAnkle = dampf(m_flickAnkle, flickDir * flickEnv, 24.0f, dt);

        if (m_flipCaught && !m_flipScored) {
            m_flipScored = true;
            int spinDeg = (int)std::round(std::fabs(m_totalAirSpin) / PI) * 180;
            std::string nm = formatFlipCallout(m_activeFlip, m_isSwitch, m_isFakie, m_flipWasNollie,
                                               spinDeg, m_airSpinFrontside, m_darkcatch);
            int pts = fs.basePoints + (spinDeg / 180) * 160 + (m_darkcatch ? 180 : 0);
            if (m_line.recordTrick(nm, fs.name, pts)) emitAudio(AUD_MULT_UP, 0.95f);
        }
    } else {
        m_boardRoll = dampf(m_boardRoll, 0.0f, 14.0f, dt);
        m_boardSpin = dampf(m_boardSpin, 0.0f, 14.0f, dt);
        m_boardPitch = dampf(m_boardPitch, 0.0f, 14.0f, dt);
        m_boardLift = dampf(m_boardLift, 0.0f, 14.0f, dt);
        m_flickAnkle = dampf(m_flickAnkle, 0.0f, 14.0f, dt);
    }

    // 6. Update detached board if in Hippie Jump
    if (m_hippieJump) {
        m_hippieBoardPos += m_hippieBoardVel * dt;
        WallHit bwh = world.collideSphere(m_hippieBoardPos, m_hippieBoardVel, 0.22f);
        if (bwh.hit) m_hippieBoardVel = m_hippieBoardVel.reflect(bwh.normal) * 0.4f;
        m_hippieBoardPos.y = world.supportHeight(m_hippieBoardPos.x, m_hippieBoardPos.z, m_hippieBoardPos.y + 0.4f);
    }

    // 7. Integrate air motion, Wallride detection & wall collisions
    Vec3 nextPos = m_pos + m_vel * dt;
    WallHit wh = world.collideSphere(nextPos, m_vel, 0.30f);
    m_pos = nextPos;
    if (wh.hit) {
        if (!m_dropperActive && tryStartWallride(world, &wh)) return;
        float wallImpact = -m_vel.dot(wh.normal);
        if (!m_dropperActive && wallImpact > diffParams().wallBailSpeed * 0.92f) {
            triggerBail("SLAMMED INTO A WALL", wh.normal, world);
            return;
        }
        m_vel = m_vel.projectOnPlane(wh.normal) * 0.70f;
    } else if (!m_dropperActive && tryStartWallride(world, nullptr)) {
        return;
    }

    if (checkTrafficCollision(world, living)) return;

    // Check park GapZones while airborne!
    checkGapZones(world);

    // Track current ground beneath skater for contact shadow & air height HUD
    SupportInfo sup = world.supportInfo(m_pos.x, m_pos.z, m_pos.y + 0.32f);
    m_groundY = sup.y;

    // 8. Check Grind / Lip lock when descending or near apex!
    if (m_vel.y <= 1.1f && !m_hippieJump && !m_dropperActive) {
        if (tryLockGrindOrLip(world)) return;
    }

    // 9. Touchdown check
    if (m_vel.y <= 0.0f && m_pos.y <= sup.y + 0.04f) {
        landOnGround(sup, world);
    }
}

void Game::updateGrind(float dt, const World& world) {
    const InputState& in = m_input.state();
    const auto& edges = world.edges();
    if (m_grindEdge < 0 || m_grindEdge >= (int)edges.size()) {
        exitGrind(false, 0.0f);
        return;
    }

    const GrindEdge& e = edges[m_grindEdge];
    const GrindSpec& gs = getGrindSpec(m_grindKind);
    Vec3 ab = e.b - e.a;
    float abLen = std::max(ab.len(), 0.05f);
    Vec3 edgeDir = ab * (1.0f / abLen);

    // Flick-It pop-out (allows kicking straight into Kickflip / 360 Flip out of any grind!)
    FlickResult fr = m_flick.update(in, dt, false, false, effectiveGoofy());
    if (fr.triggered) {
        exitGrind(true, in.steer);
        if (fr.flip != FLIP_NONE && fr.flip != FLIP_OLLIE && fr.flip != FLIP_NOLLIE) {
            startFlip(fr.flip, fr.isNollie);
        }
        return;
    }
    if (in.popPressed) {
        exitGrind(true, in.steer);
        return;
    }

    // Downhill slope gravity acceleration along sloped handrails & hubbas!
    float slopeAccel = Vec3(0.0f, -GRAV, 0.0f).dot(edgeDir);
    m_grindSpeed += slopeAccel * dt;

    // Surface-specific grind friction (chrome rails slick, concrete ledges slightly rougher)
    float fric = (e.type == EDGE_RAIL || e.type == EDGE_COPING) ? 0.22f : 0.44f;
    fric *= gs.frictionScale;
    m_grindSpeed -= m_grindSpeed * fric * dt;

    // Maintain smooth minimum speed unless climbing steeply uphill
    if (std::fabs(m_grindSpeed) < 0.75f && slopeAccel * (m_grindSpeed >= 0 ? 1.0f : -1.0f) <= 0.0f) {
        exitGrind(false, in.steer);
        return;
    }

    float stepDist = std::fabs(m_grindSpeed) * dt;
    m_grindDist += stepDist;
    m_grindT += (m_grindSpeed * dt) / abLen;
    m_line.addLivePoints(stepDist * gs.pointsPerMeter);
    // Live maple deck boardslide graphic wear!
    m_deckWear = clampf(m_deckWear + stepDist * (gs.isSlide ? 0.012f : 0.004f), 0.15f, 1.0f);

    // Seamless edge chaining across curved bowl coping & kinked handrails!
    if (m_grindT > 1.0f || m_grindT < 0.0f) {
        bool atB = (m_grindT > 1.0f);
        int nextIdx = atB ? e.nextEdge : e.prevEdge;
        Vec3 exitPt = atB ? e.b : e.a;

        // Geometric fallback if prevEdge/nextEdge wasn't linked explicitly
        if (nextIdx < 0) {
            float bestD = 0.22f;
            for (int i = 0; i < (int)edges.size(); i++) {
                if (i == m_grindEdge) continue;
                float da = edges[i].a.dist(exitPt);
                float db = edges[i].b.dist(exitPt);
                float d = std::min(da, db);
                if (d < bestD) { bestD = d; nextIdx = i; }
            }
        }

        if (nextIdx >= 0 && nextIdx < (int)edges.size()) {
            const GrindEdge& ne = edges[nextIdx];
            Vec3 nab = ne.b - ne.a;
            float nLen = std::max(nab.len(), 0.05f);
            Vec3 nDir = nab * (1.0f / nLen);
            float distA = ne.a.dist(exitPt);
            float distB = ne.b.dist(exitPt);
            float speedMag = std::fabs(m_grindSpeed);
            m_grindEdge = nextIdx;
            m_grindEdgeType = ne.type;
            if (distA <= distB) {
                m_grindT = 0.02f;
                m_grindSpeed = speedMag;
            } else {
                m_grindT = 0.98f;
                m_grindSpeed = -speedMag;
            }
            edgeDir = nDir;
            ab = nab;
        } else {
            exitGrind(false, in.steer);
            return;
        }
    }

    // Inverted-pendulum balance physics (scaled by Easy/Normal/Hardcore difficulty)!
    DifficultyParams dp = diffParams();
    float wMul = gs.balanceDiff * dp.balWobbleMul;
    m_balNoise = dampf(m_balNoise, randRange(m_rng, -2.0f, 2.0f) * wMul, 4.5f, dt);
    float balAcc = m_balance * (3.1f * wMul) + m_balNoise + in.steer * 6.8f;
    m_balVel = dampf(m_balVel + balAcc * dt, 0.0f, 3.0f, dt);
    m_balance += m_balVel * dt;
    if (std::fabs(m_balance) > 1.0f) {
        Vec3 slipDir = rightFromYaw(m_yaw) * (m_balance >= 0.0f ? 1.0f : -1.0f);
        m_vel += slipDir * 2.5f;
        triggerBail("SLIPPED OUT", slipDir, world);
        return;
    }

    // Reactive Skate 3 balance arm windmilling when skating near edge of balance!
    float targetMill = clampf(m_balance * 1.15f + m_balVel * 0.25f, -1.0f, 1.0f);
    m_windmilling = dampf(m_windmilling, targetMill, 10.0f, dt);

    // Position & heading along active edge
    const GrindEdge& curE = edges[m_grindEdge];
    Vec3 curAB = curE.b - curE.a;
    Vec3 curDir = curAB.normalized();
    Vec3 travelDir = (m_grindSpeed >= 0.0f) ? curDir : -curDir;
    Vec3 c = curE.a + curAB * clampf(m_grindT, 0.0f, 1.0f);
    m_pos = {c.x, c.y + 0.025f, c.z};
    m_vel = curDir * m_grindSpeed;
    m_yaw = yawFromDir({travelDir.x, 0.0f, travelDir.z});
    m_bodyYaw = m_yaw;
    m_lean = dampf(m_lean, m_balance * 0.65f, 8.0f, dt);
    m_groundY = world.supportHeight(m_pos.x, m_pos.z, m_pos.y + 0.25f);

    checkGapZones(world);

    // Emit persistent silvery-wax grind scrape marks (kind=1) along ledges, hubbas & rails!
    m_grindDecalAcc += stepDist;
    if (m_grindDecalAcc >= 0.44f) {
        m_grindDecalAcc = 0.0f;
        Vec3 dN = (curE.normal.len2() > 0.04f && curE.normal.y > 0.4f) ? curE.normal.normalized() : Vec3(0.0f, 1.0f, 0.0f);
        Vec3 dFwd = travelDir.projectOnPlane(dN).normalized();
        if (dFwd.len2() < 0.01f) dFwd = {1.0f, 0.0f, 0.0f};
        DecalQuad dq;
        dq.pos    = c + dN * 0.012f;
        dq.normal = dN;
        dq.fwd    = dFwd;
        dq.halfW  = 0.075f;
        dq.halfL  = 0.25f;
        dq.color  = (curE.type == EDGE_RAIL || curE.type == EDGE_COPING)
                  ? Vec4(0.86f, 0.89f, 0.94f, 0.60f)
                  : Vec4(0.76f, 0.74f, 0.68f, 0.56f);
        dq.kind   = 1; // grind/wax scrape mark
        dq.age    = 0.0f;
        emitDecal(dq);
    }

    // Sparks on metal rails/coping, wax chips on concrete ledges/hubbas
    m_sparkAcc += std::fabs(m_grindSpeed) * dt * 11.0f;
    while (m_sparkAcc >= 1.0f) {
        m_sparkAcc -= 1.0f;
        if (curE.type == EDGE_RAIL || curE.type == EDGE_COPING) {
            emitSparks(m_pos - travelDir * 0.08f, -travelDir, 2);
        } else {
            emitDust(m_pos - travelDir * 0.08f, 1, 0.55f, -travelDir * 1.2f, PART_WAX_CHIP);
        }
    }
}

void Game::updateLip(float dt, const World& world) {
    const InputState& in = m_input.state();
    const LipSpec& ls = getLipSpec(m_lipKind);

    m_lipTimer += dt;
    m_line.addLivePoints(ls.pointsPerSec * dt);
    m_groundY = m_lipPos.y;

    // Pop or lean back in to drop cleanly back into bowl/quarterpipe
    if (in.popPressed || (m_lipTimer > 0.25f && (in.pushTap || in.moveY > 0.65f))) {
        exitLip(in.popPressed, world);
        return;
    }
    if (m_lipKind == LIP_HANDPLANT && !in.grabLeftHeld && !in.grabRightHeld && m_lipTimer > 0.25f) {
        exitLip(false, world);
        return;
    }

    // Inverted-pendulum stall balance (scaled by difficulty)
    float wMul = ls.balanceDiff * diffParams().balWobbleMul;
    m_balNoise = dampf(m_balNoise, randRange(m_rng, -1.9f, 1.9f) * wMul, 4.0f, dt);
    float balAcc = m_balance * (3.0f * wMul) + m_balNoise + in.steer * 6.4f;
    m_balVel = dampf(m_balVel + balAcc * dt, 0.0f, 3.0f, dt);
    m_balance += m_balVel * dt;
    if (std::fabs(m_balance) > 1.0f) {
        triggerBail("HUNG UP ON COPING", m_lipInward, world);
        return;
    }
    m_lean = dampf(m_lean, m_balance * 0.55f, 8.0f, dt);
    m_windmilling = dampf(m_windmilling, clampf(m_balance * 1.2f, -1.0f, 1.0f), 10.0f, dt);
}

void Game::updateWalk(float dt, const World& world, LivingWorld* living) {
    const InputState& in = m_input.state();

    if (!m_dropperActive && in.offBoardPressed) {
        toggleOffBoard(world);
        return;
    }

    // Camera-relative WASD walking & steering (natural rooftop, lighthouse, cave & trail exploration!)
    float camYaw = m_camera.walkBasisYaw();
    Vec3 camFwd = fwdFromYaw(camYaw);
    Vec3 camRgt = rightFromYaw(camYaw);
    Vec3 wishDir = camFwd * in.moveY + camRgt * in.steer;
    float wishMag = wishDir.len();
    bool moving = (wishMag > 0.08f);
    float maxWalk = in.sprintHeld ? SPRINT_WALK_SPEED : WALK_SPEED;
    m_sprintingOnFoot = in.sprintHeld && moving;

    if (moving) {
        wishDir = wishDir * (1.0f / wishMag);
        float targetYaw = yawFromDir(wishDir);
        float turnRate = m_walkGrounded ? 13.0f : 5.5f;
        m_yaw = wrapAngle(dampAngle(m_yaw, targetYaw, turnRate, dt));
        m_bodyYaw = m_yaw;
        float targetSpd = clampf(wishMag, 0.0f, 1.0f) * maxWalk;
        float accelRate = m_walkGrounded ? 14.0f : 3.5f;
        Vec3 targetHVel = wishDir * targetSpd;
        m_vel.x = dampf(m_vel.x, targetHVel.x, accelRate, dt);
        m_vel.z = dampf(m_vel.z, targetHVel.z, accelRate, dt);
    } else if (m_walkGrounded) {
        m_vel.x = dampf(m_vel.x, 0.0f, 14.0f, dt);
        m_vel.z = dampf(m_vel.z, 0.0f, 14.0f, dt);
    }
    m_walkSpeed = std::hypot(m_vel.x, m_vel.z);

    if (m_walkGrounded) {
        m_airTime = 0.0f;
        m_fallStartY = m_pos.y;
        // Space jumps on foot (also handles Shift+Space sprint-jump which latches hippieJumpPressed!)
        if (!m_dropperActive && (in.popPressed || in.hippieJumpPressed)) {
            m_vel.y = WALK_JUMP_VEL;
            m_walkGrounded = false;
            emitAudio(AUD_PUSH_FOOT, 0.85f);
        }
    } else {
        m_vel.y -= GRAV * dt;
        m_airTime += dt;
        if (m_pos.y > m_fallStartY) m_fallStartY = m_pos.y;
    }

    // Generous On-Foot Climbing (STEP_WALK = 0.72m): probe both center & leading edge so
    // steep stairs, bleachers, Dam switchbacks & Lighthouse spiral stairs climb cleanly without snagging!
    Vec3 nextPos = m_pos + m_vel * dt;
    constexpr float kWalkStepRefOff = STEP_WALK - World::STEP;
    bool steppedUp = false;
    if (m_walkGrounded && m_vel.y <= 0.0f) {
        Vec3 hMove{m_vel.x, 0.0f, m_vel.z};
        float hLen = hMove.len();
        Vec3 probeDir = (hLen > 0.05f) ? (hMove * (1.0f / hLen)) : fwdFromYaw(m_yaw);
        Vec3 frontProbe = nextPos + probeDir * 0.30f;

        SupportInfo centerSup = world.supportInfo(nextPos.x, nextPos.z, m_pos.y + kWalkStepRefOff);
        SupportInfo frontSup  = world.supportInfo(frontProbe.x, frontProbe.z, m_pos.y + kWalkStepRefOff);
        float bestStepY = centerSup.y;
        if (frontSup.y > bestStepY && (frontSup.y - m_pos.y) <= STEP_WALK + 0.01f) {
            bestStepY = frontSup.y;
        }
        float climbDy = bestStepY - m_pos.y;
        if (climbDy > 0.02f && climbDy <= STEP_WALK + 0.01f) {
            Vec3 tryPos{nextPos.x, bestStepY, nextPos.z};
            Vec3 tryVel = m_vel;
            WallHit upperWall = world.collideSphere(tryPos, tryVel, 0.28f);
            Vec3 chestA = m_pos + Vec3(0.0f, std::max(0.85f, climbDy + 0.35f), 0.0f);
            Vec3 chestB = tryPos + Vec3(0.0f, 0.35f, 0.0f);
            WallHit chestRay = world.raycast(chestA, chestB);
            if (!chestRay.hit && (!upperWall.hit || upperWall.dist < 0.04f)) {
                nextPos = tryPos;
                m_vel.x = tryVel.x;
                m_vel.z = tryVel.z;
                m_vel.y = 0.0f;
                steppedUp = true;
            }
        }
    }
    if (!steppedUp) {
        WallHit wh = world.collideSphere(nextPos, m_vel, 0.28f);
        (void)wh;
    }

    float supRefY = m_walkGrounded ? (std::max(m_pos.y, nextPos.y) + kWalkStepRefOff) : (nextPos.y + 0.08f);
    SupportInfo sup = world.supportInfo(nextPos.x, nextPos.z, supRefY);
    float drop = nextPos.y - sup.y;
    if (steppedUp) {
        // Already placed cleanly atop the climbed stair riser
        m_vel.y = 0.0f;
        m_walkGrounded = true;
    } else if (m_walkGrounded && m_vel.y <= 0.0f && drop >= -STEP_WALK - 0.02f && drop <= 0.45f) {
        nextPos.y = sup.y;
        m_vel.y = 0.0f;
        m_walkGrounded = true;
    } else if (nextPos.y <= sup.y + 0.06f && m_vel.y <= 0.0f) {
        float landImpact = -m_vel.y;
        nextPos.y = sup.y;
        m_vel.y = 0.0f;
        if (!m_walkGrounded && landImpact > 2.2f) {
            m_landingSquatVel += clampf(landImpact / 9.0f, 0.18f, 0.95f) * 4.8f;
            emitAudio(AUD_PUSH_FOOT, clampf(landImpact / 8.0f, 0.40f, 0.95f));
        }
        m_walkGrounded = true;
    } else if (drop > 0.12f) {
        m_walkGrounded = false;
    }

    m_pos = nextPos;
    m_groundY = sup.y;
    m_supNormal = sup.normal;
    m_curSurf = sup.surf;
    m_walkSpeed = std::hypot(m_vel.x, m_vel.z);
    if (m_walkGrounded && m_walkSpeed > 0.20f) {
        m_walkPhase += m_walkSpeed * dt * (m_sprintingOnFoot ? 2.35f : 2.65f);
    }

    checkTrafficCollision(world, living);
}

void Game::updateBail(float dt, const World& world) {
    const InputState& in = m_input.state();

    // Hall of Meat mid-bail pose controls (Q/E/Z/X or Arrows or Gamepad face buttons)!
    if (in.bailPoseSelect == 1) m_bailPose = BAIL_TORPEDO;
    else if (in.bailPoseSelect == 2) m_bailPose = BAIL_CANNONBALL;
    else if (in.bailPoseSelect == 3) m_bailPose = BAIL_SPREAD_EAGLE;
    else if (in.bailPoseSelect == 4) m_bailPose = BAIL_JUDO;
    else m_bailPose = BAIL_RAGDOLL;

    RagdollImpactOut imp = m_ragdoll.step(dt, world, m_bailPose, in.bailAirTorque);
    if (imp.hitGround) {
        emitAudio(AUD_BAIL_IMPACT, imp.impactStrength);
        emitDust(imp.impactPos, 6, 1.4f);
        m_camera.addShake(imp.impactStrength * 0.45f);
    }
    if (imp.boneCracked) {
        emitAudio(AUD_BONE_CRACK, 1.0f);
        m_camera.addFlash(0.28f);
        if (m_slowMoTimer < 0.15f) m_slowMoTimer = 0.28f;
    }
    if (imp.boardBounced) {
        emitAudio(AUD_BOARD_BOUNCE, 0.75f);
    }

    m_pos = m_ragdoll.pelvisPos();
    m_groundY = world.supportHeight(m_pos.x, m_pos.z, m_pos.y + 0.6f);

    // Instant recovery via Space (after 0.35s) or auto-standup once ragdoll settles
    if ((in.popPressed && m_ragdoll.elapsed() > 0.35f) || m_ragdoll.settled()) {
        standUpFromBail(world);
    }
}

// ---- Board Transform (Right-Handed, det = +1, +X fwd, +Y up, +Z right) ----

Mat4 Game::computeBoardMatrix(const World& world) const {
    if (m_state == S_BAIL) {
        return m_ragdoll.looseBoardMatrix();
    }
    if (m_state == S_WALK) {
        Vec3 fwd = fwdFromYaw(m_yaw);
        Vec3 rgt = rightFromYaw(m_yaw);
        if (m_sprintingOnFoot) {
            // Athletic EA Skate 3 sprint tuck horizontally/diagonally under right arm!
            Vec3 carryPos = m_pos + Vec3(0.0f, 0.98f, 0.0f) + rgt * 0.27f + fwd * 0.08f;
            return Mat4::translation(carryPos)
                 * Mat4::yawMatrix(m_yaw)
                 * Mat4::rotateZ(0.24f)
                 * Mat4::rotateX(1.42f);
        }
        // Natural hanging right-hand carry beside right thigh/hip (swinging gently with walkPhase!)
        float swing = std::sin(m_walkPhase) * clampf(m_walkSpeed / WALK_SPEED, 0.0f, 1.0f) * 0.14f;
        Vec3 carryPos = m_pos + Vec3(0.0f, 0.66f, 0.0f) + rgt * 0.32f + fwd * (0.04f + swing * 0.18f);
        return Mat4::translation(carryPos)
             * Mat4::yawMatrix(m_yaw)
             * Mat4::rotateZ(-1.22f + swing)
             * Mat4::rotateX(1.48f);
    }
    if (m_hippieJump) {
        Vec3 n = world.supportNormal(m_hippieBoardPos.x, m_hippieBoardPos.z, m_hippieBoardPos.y + 0.3f);
        Vec3 f = fwdFromYaw(m_hippieBoardYaw).projectOnPlane(n).normalized();
        if (f.len2() < 0.01f) f = fwdFromYaw(m_hippieBoardYaw);
        Vec3 r = f.cross(n).normalized();
        Vec3 u = r.cross(f).normalized();
        return Mat4::fromBasis(f, u, r, m_hippieBoardPos + u * BOARD_RIDE_H);
    }

    if (m_state == S_GRIND && m_grindEdge >= 0 && m_grindEdge < (int)world.edges().size()) {
        const GrindEdge& e = world.edges()[m_grindEdge];
        const GrindSpec& gs = getGrindSpec(m_grindKind);
        Vec3 edgeDir = (e.b - e.a).normalized();
        if (m_grindSpeed < 0.0f) edgeDir = -edgeDir;
        Vec3 up = Vec3(0, 1, 0).projectOnPlane(edgeDir).normalized();
        if (up.len2() < 0.01f) up = {0, 1, 0};
        Vec3 rgt = edgeDir.cross(up).normalized();
        up = rgt.cross(edgeDir).normalized();

        float fsSign = m_grindFrontside ? 1.0f : -1.0f;
        Vec3 center = m_pos + up * (gs.isSlide ? 0.045f : BOARD_RIDE_H);
        Mat4 basis = Mat4::fromBasis(edgeDir, up, rgt, center);
        Mat4 m = basis
               * Mat4::yawMatrix(gs.yawOffset * fsSign)
               * Mat4::rotateZ(gs.pitchOffset)
               * Mat4::rotateX(gs.rollOffset * fsSign + m_balance * 0.16f)
               * Mat4::translation({-gs.alongOffset, 0.0f, 0.0f});
        return m;
    }

    if (m_state == S_LIP) {
        const LipSpec& ls = getLipSpec(m_lipKind);
        Vec3 fwd = m_lipInward;
        Vec3 up{0, 1, 0};
        Vec3 rgt = fwd.cross(up).normalized();
        Mat4 basis = Mat4::fromBasis(fwd, up, rgt, m_lipPos + up * BOARD_RIDE_H);
        return basis * Mat4::yawMatrix(ls.yawOffset) * Mat4::rotateZ(ls.pitchOffset + m_balance * 0.25f);
    }

    // Ground, Manual, Air
    Vec3 up = (m_state == S_AIR) ? Vec3(0, 1, 0) : m_supNormal;
    Vec3 fwd = fwdFromYaw(m_yaw).projectOnPlane(up).normalized();
    if (fwd.len2() < 0.01f) fwd = fwdFromYaw(m_yaw);
    Vec3 rgt = fwd.cross(up).normalized();
    up = rgt.cross(fwd).normalized();

    float lift = (m_state == S_AIR) ? m_boardLift : 0.0f;
    Vec3 center = m_pos + up * (BOARD_RIDE_H + lift);
    Mat4 m = Mat4::fromBasis(fwd, up, rgt, center);

    if (m_powersliding || std::fabs(m_slideYaw) > 0.01f) {
        m = m * Mat4::yawMatrix(m_slideYaw);
    }
    if (m_state == S_MANUAL) {
        m = m * Mat4::rotateZ(m_manualPitch * 0.30f);
    }
    if (m_state == S_GROUND) {
        m = m * Mat4::rotateX(m_truckSteer * 0.13f);
    }
    if (m_state == S_AIR) {
        if (m_wallriding) {
            // Board tilted ~65 deg onto vertical wall (+ slight upward velocity arc pitch)
            float wallTilt = -1.134f * m_wallrideSide;
            float wallPitch = clampf(m_vel.y * 0.075f, -0.25f, 0.35f);
            m = m * Mat4::rotateZ(wallPitch)
                  * Mat4::rotateX(wallTilt);
        } else {
            float popAngle = (m_popTimer > 0.0f) ? (std::sin((m_popTimer / 0.22f) * PI) * (m_flipWasNollie ? -0.34f : 0.34f)) : 0.0f;
            m = m * Mat4::yawMatrix(m_boardSpin)
                  * Mat4::rotateZ(m_boardPitch + popAngle)
                  * Mat4::rotateX(m_boardRoll);
            if (m_grab != GRAB_NONE && m_grabBlend > 0.01f) {
                const GrabSpec& gs = getGrabSpec(m_grab);
                m = m * Mat4::translation(gs.boardOffset * m_grabBlend)
                      * Mat4::rotateZ(gs.boardPitch * m_grabBlend)
                      * Mat4::rotateX(gs.boardRoll * m_grabBlend);
            }
        }
    }
    return m;
}

// ---- Main Frame Update & Output Synchronization ----

void Game::stepSubstep(float dt, World& world, LivingWorld* living) {
    // Cooldowns & timers
    m_horizSpeed = std::hypot(m_vel.x, m_vel.z);
    if (m_state == S_GROUND || m_state == S_MANUAL) {
        m_wheelSpin += m_horizSpeed * dt / 0.028f;
    } else if (m_state == S_AIR) {
        m_wheelSpin += m_horizSpeed * dt * (m_wallriding ? 0.90f : 0.25f) / 0.028f;
    }
    m_landingImpact = dampf(m_landingImpact, 0.0f, 8.0f, dt);
    m_popTimer = std::max(0.0f, m_popTimer - dt);
    m_revertSaveWindow = std::max(0.0f, m_revertSaveWindow - dt);
    m_grindLockoutTimer = std::max(0.0f, m_grindLockoutTimer - dt);
    m_footplantCooldown = std::max(0.0f, m_footplantCooldown - dt);
    m_offBoardCooldown = std::max(0.0f, m_offBoardCooldown - dt);
    m_rollbackCooldown = std::max(0.0f, m_rollbackCooldown - dt);
    m_fakieRollbackTimer = std::max(0.0f, m_fakieRollbackTimer - dt);
    m_wallrideCooldown = std::max(0.0f, m_wallrideCooldown - dt);
    m_skitchCooldown = std::max(0.0f, m_skitchCooldown - dt);
    m_skitchImmunityTimer = std::max(0.0f, m_skitchImmunityTimer - dt);
    m_crowdCheerCooldown = std::max(0.0f, m_crowdCheerCooldown - dt);
    m_bufferedFlipTimer = std::max(0.0f, m_bufferedFlipTimer - dt);
    if (m_bufferedFlipTimer <= 0.0f) m_bufferedFlip = FLIP_NONE;
    if (m_throwDownBlend > 0.0f) {
        m_throwDownBlend = std::max(0.0f, m_throwDownBlend - dt / THROW_DOWN_DUR);
    }

    // Elastic shock-absorption landing squat spring (damped harmonic spring!)
    float squatAcc = -95.0f * m_landingSquat - 15.5f * m_landingSquatVel;
    m_landingSquatVel += squatAcc * dt;
    m_landingSquat = clampf(m_landingSquat + m_landingSquatVel * dt, 0.0f, 1.0f);
    if (m_landingSquat < 0.002f && std::fabs(m_landingSquatVel) < 0.02f) {
        m_landingSquat = 0.0f;
        m_landingSquatVel = 0.0f;
    }

    // Dynamic maple deck flex spring (bows down on heavy landings & crouch, snaps up on ollie pop!)
    float flexTarget = (m_state == S_GROUND) ? (-0.20f * m_crouch) : 0.0f;
    float flexAcc = -165.0f * (m_boardFlex - flexTarget) - 18.5f * m_boardFlexVel;
    m_boardFlexVel += flexAcc * dt;
    m_boardFlex = clampf(m_boardFlex + m_boardFlexVel * dt, -1.0f, 1.0f);
    if (std::fabs(m_boardFlex - flexTarget) < 0.001f && std::fabs(m_boardFlexVel) < 0.01f) {
        m_boardFlex = flexTarget;
        m_boardFlexVel = 0.0f;
    }

    // Smooth decay of dynamic animation channels
    m_standUpBlend = std::max(0.0f, m_standUpBlend - dt * 2.2f);
    m_footShuffle  = dampf(m_footShuffle, 0.0f, 7.5f, dt);
    if (m_state != S_AIR) {
        m_flickAnkle = dampf(m_flickAnkle, 0.0f, 14.0f, dt);
        m_wallriding = false;
    }
    if (m_state != S_GROUND) {
        m_speedTuck = dampf(m_speedTuck, 0.0f, 10.0f, dt);
        m_pushImpulse = dampf(m_pushImpulse, 0.0f, 12.0f, dt);
        m_pumpSquat = dampf(m_pumpSquat, 0.0f, 12.0f, dt);
        m_skitchPrompt = false;
        m_skitching = false;
        m_skitchCarIdx = -1;
    }
    if (m_state != S_WALK) {
        m_sprintingOnFoot = false;
    }
    if (m_state != S_GRIND && m_state != S_MANUAL && m_state != S_LIP && m_state != S_AIR) {
        m_windmilling = dampf(m_windmilling, 0.0f, 8.0f, dt);
    }
    if (m_state != S_GROUND && m_state != S_MANUAL) {
        m_carveLean = dampf(m_carveLean, m_lean, 7.0f, dt);
    }
    if (m_state != S_GROUND || m_skitching || m_dropperActive) m_lay = LAY_NONE;
    if (m_state != S_AIR) {
        m_popStyle = POP_NORMAL;
        m_popGrabLock = false;
        m_bodyFlip = 0.0f;
        m_bodyFlipDir = 0;
        m_bodyFlipArmed = false;
        m_bodyFlipHold = 0.0f;
    }

    m_crouchVis = dampf(m_crouchVis, std::max(m_crouch, m_pumpSquat), 16.0f, dt);

    switch (m_state) {
    case S_GROUND: updateGround(dt, world, living); break;
    case S_MANUAL: updateManual(dt, world, living); break;
    case S_AIR:    updateAir(dt, world, living); break;
    case S_GRIND:  updateGrind(dt, world); break;
    case S_LIP:    updateLip(dt, world); break;
    case S_WALK:   updateWalk(dt, world, living); break;
    case S_BAIL:   updateBail(dt, world); break;
    }

    m_horizSpeed = std::hypot(m_vel.x, m_vel.z);

    // Check 12 Discoverable Secret Spots (works BOTH on board AND on foot!)
    checkSecretSpots(world);

    // Award any gap triggers crossed during a grind/air once landed + update Gap Checklist & Board Sales!
    if (m_state == S_GROUND || m_state == S_MANUAL) {
        const auto& gaps = world.gaps();
        for (size_t i = 0; i < m_gapVisited.size() && i < gaps.size(); i++) {
            if (m_gapVisited[i]) {
                m_gapVisited[i] = false;
                bool isNewDiscovery = false;
                if (i < m_gapDiscovered.size() && !m_gapDiscovered[i]) {
                    m_gapDiscovered[i] = true;
                    isNewDiscovery = true;
                    m_totalGapsFound++;
                    int dIdx = (i < m_gapDistrictIdx.size()) ? m_gapDistrictIdx[i] : m_activeDistrictIdx;
                    if (dIdx >= 0 && dIdx < NUM_DISTRICTS) {
                        m_districts[dIdx].gapsFound++;
                    }
                }
                awardBoardSales(isNewDiscovery ? 4000 : 1000);
                checkCrowdCheer(gaps[i].pts, 0.85f);
                if (m_line.recordTrick(gaps[i].name, "GAP_" + gaps[i].name, gaps[i].pts, true)) {
                    emitAudio(AUD_MULT_UP, 1.0f);
                } else {
                    emitAudio(AUD_TRICK_CHIME, 1.0f);
                }
            }
        }
    }

    // Update live Own-The-Spot challenge score & Board Sales on clean bank
    bool keepLineAlive = (m_state == S_AIR || m_state == S_GRIND || m_state == S_MANUAL || m_state == S_LIP || m_skitching || m_lay != LAY_NONE);
    if (m_line.update(dt, keepLineAlive)) {
        int banked = m_line.lastBankedScore();
        evaluateSpotScore(banked);
        awardBoardSales(banked * 3);
        emitAudio(AUD_TRICK_CHIME, 1.0f);
    } else if (m_state == S_GROUND && m_line.lineScore() > 0) {
        evaluateSpotScore(m_line.lineScore());
    }

    updateDistrictTracking(dt, world);
    updateDecals(dt);
    updateParticles(dt);
}

void Game::update(float dt, World& world, LivingWorld* living, const MaterialLibrary* mats) {
    m_audio.clearEvents();
    m_audioEvents.clear();
    m_crowdCheerTrigger = false;
    float rawDt = clampf(dt, 0.0001f, 0.05f);
    m_fpsSmoothed = dampf(m_fpsSmoothed, 1.0f / std::max(rawDt, 0.001f), 4.0f, rawDt);

    // Real-time UI banner timers (stay crisp even during 0.35x Slow-Mo!)
    if (m_milestoneTimer > 0.0f) {
        m_milestoneTimer = std::max(0.0f, m_milestoneTimer - rawDt);
    }
    if (m_radioBannerTimer > 0.0f) {
        m_radioBannerTimer = std::max(0.0f, m_radioBannerTimer - rawDt);
    }
    if (m_secretBannerTimer > 0.0f) {
        m_secretBannerTimer = std::max(0.0f, m_secretBannerTimer - rawDt);
    }

    // Poll frame inputs ONCE before substeps
    m_input.pollFrame(rawDt, m_camera.mode() == CAM_ORBIT);

    const InputState& in = m_input.state();
    if (in.quitPressed) m_wantsQuit = true;
    if (in.menuTogglePressed) m_pendingMenuToggle = true;
    if (in.guideTogglePressed) m_pendingGuideToggle = true;

    // While Pause Menu is open, freeze physics & mute continuous rolling audio cleanly
    if (m_paused) {
        m_input.consumeOneShots();
        syncOutputs(world, living);
        m_audio.speed = 0.0f;
        m_audio.airSpeed = 0.0f;
        m_audio.grinding = false;
        m_audio.powersliding = false;
        return;
    }

    handleMetaInputs(world);
    updateObjectDropper(rawDt, world, living, mats);
    updateActiveMode(rawDt, world);
    if (living) {
        living->setActiveRaceGate((m_activeMode == 2) ? m_raceGate : -1);
    }

    // Instant Cinematic Slow-Mo (C key -> 0.35x) & Hall of Meat slam slow-mo
    float targetScale = 1.0f;
    if (m_slowMoTimer > 0.0f) {
        m_slowMoTimer = std::max(0.0f, m_slowMoTimer - rawDt);
        targetScale = 0.40f;
    }
    if (m_manualSlowMo) {
        targetScale = 0.35f;
    }
    m_timeScale = dampf(m_timeScale, targetScale, (targetScale < 0.99f) ? 16.0f : 10.0f, rawDt);

    // Fixed 120Hz physics substeps; consume one-shot edge triggers right after substep 1!
    float simDt = rawDt * m_timeScale;
    float rem = simDt;
    bool firstStep = true;
    int maxSteps = 8;
    while (rem > 1e-6f && maxSteps-- > 0) {
        float step = std::min(rem, 1.0f / 120.0f);
        stepSubstep(step, world, living);
        if (firstStep) {
            m_input.consumeOneShots();
            firstStep = false;
        }
        rem -= step;
    }

    // Populate SkaterRenderState BEFORE camera so camera reads up-to-date pose/ragdoll
    syncOutputs(world, living);
    m_camera.update(rawDt, m_render, m_input.state(), world, m_tod);
}

void Game::syncOutputs(const World& world, LivingWorld* living) {
    // ---- 1. SkaterRenderState ----
    m_render.state = m_state;
    m_render.baseStance = m_baseStance;
    m_render.isSwitch = m_isSwitch;
    m_render.isFakie = m_isFakie;
    m_render.offBoard = (m_state == S_WALK);
    m_render.darkcatch = m_darkcatch || (m_state == S_GRIND && m_grindKind == GRIND_DARKSLIDE);
    m_render.powersliding = m_powersliding;
    m_render.reverting = m_reverting;
    m_render.hippieJump = m_hippieJump;
    m_render.popStyle = (m_state == S_AIR) ? m_popStyle : POP_NORMAL;
    m_render.bodyFlip = (m_state == S_AIR) ? m_bodyFlip : 0.0f;

    m_render.pos = m_pos;
    m_render.vel = m_vel;
    m_render.supportNormal = m_supNormal;
    m_render.yaw = m_yaw;
    m_render.bodyYaw = m_bodyYaw;
    m_render.speed = (m_state == S_GRIND) ? std::fabs(m_grindSpeed) : m_horizSpeed;
    m_render.groundHeight = m_groundY;

    Mat4 bm = computeBoardMatrix(world);
    m_render.boardMatrix = bm;
    m_render.looseBoardMatrix = (m_state == S_BAIL) ? m_ragdoll.looseBoardMatrix() : bm;
    m_render.boardSeparate = (m_state == S_BAIL || m_state == S_WALK || m_hippieJump);
    m_render.wheelSpin = m_wheelSpin;
    m_render.truckSteer = m_truckSteer;
    m_render.deckWear = m_deckWear;

    m_render.crouch = m_crouchVis;
    m_render.lean = m_lean;
    m_render.pushing = (m_pushTimer > 0.0f && m_state == S_GROUND);
    m_render.pushPhase = m_render.pushing ? clampf(1.0f - m_pushTimer / m_pushDur, 0.0f, 1.0f) : 0.0f;
    m_render.mongoPush = m_mongoPush;
    m_render.landingImpact = m_landingImpact;
    m_render.popPhase = clampf(m_popTimer / 0.22f, 0.0f, 1.0f);
    m_render.airTime = m_airTime;

    // Fluid Skate 3 animation channels
    m_render.landingSquat = m_landingSquat;
    m_render.speedTuck    = m_speedTuck;
    m_render.windmilling  = m_windmilling;
    m_render.pushImpulse  = m_pushImpulse;
    m_render.flickAnkle   = m_flickAnkle;
    m_render.footShuffle  = m_footShuffle;
    m_render.carveLean    = m_carveLean;
    m_render.standUpBlend = m_standUpBlend;

    m_render.activeFlip = m_activeFlip;
    m_render.flipPhase = m_flipPhase;
    m_render.grab = m_grab;
    m_render.grabBlend = m_grabBlend;
    m_render.grind = m_grindKind;
    m_render.lip = m_lipKind;
    m_render.balance = m_balance;
    m_render.manualPitch = m_manualPitch;
    m_render.walkPhase = m_walkPhase;
    m_render.walkSpeed = m_walkSpeed;

    m_render.bailPose = m_bailPose;
    m_render.ragdoll = m_ragdoll.pose();

    m_render.hasMarker = m_hasMarker;
    m_render.markerPos = m_markerPos;
    m_render.markerYaw = m_markerYaw;

    m_render.outfitIdx = m_outfitIdx;
    m_render.deckIdx = m_deckIdx;
    m_render.hasBackpack = (m_outfitIdx == 2 || m_outfitIdx == 3);
    m_render.wearBeanie = (m_outfitIdx == 1 || m_outfitIdx == 3);

    // V3 AAA gameplay & animation extensions
    m_render.skitching    = m_skitching;
    m_render.lay          = m_lay;
    m_render.wallriding   = m_wallriding;
    m_render.wallrideSide = m_wallrideSide;
    m_render.slowMo       = m_manualSlowMo || (m_slowMoTimer > 0.0f);
    m_render.boardFlex    = m_boardFlex;

    // V4 On-Foot carry, sprint & running Caveman throw-down
    m_render.holdingBoardInHand = (m_state == S_WALK);
    m_render.sprintingOnFoot    = (m_state == S_WALK && m_sprintingOnFoot);
    m_render.throwDownBlend     = m_throwDownBlend;

    // ---- 2. HudTelemetry ----
    m_hud.state = m_state;
    m_hud.baseStance = m_baseStance;
    m_hud.isSwitch = m_isSwitch;
    m_hud.isFakie = m_isFakie;
    m_hud.offBoard = (m_state == S_WALK);
    m_hud.onFoot = (m_state == S_WALK);
    m_hud.sprinting = (m_state == S_WALK && m_sprintingOnFoot);
    m_hud.fakieRollbackFlash = (m_fakieRollbackTimer > 0.0f);

    m_hud.lineScore = m_line.lineScore();
    m_hud.totalScore = m_line.totalScore();
    m_hud.bestLine = m_line.bestLine();
    m_hud.mult = m_line.multiplier();
    m_hud.comboTimer = m_line.comboTimer();
    m_hud.comboMax = m_line.comboMax();
    m_hud.flowProgress = m_line.flowProgress();

    m_hud.speedKmh = m_render.speed * 3.6f;
    m_hud.airTime = (m_state == S_AIR) ? m_airTime : 0.0f;
    m_hud.airHeight = (m_state == S_AIR) ? std::max(0.0f, m_pos.y - m_groundY) : 0.0f;

    m_hud.balance = m_balance;
    m_hud.showHorizontalBalance = (m_state == S_GRIND);
    m_hud.showVerticalBalance = (m_state == S_MANUAL || m_state == S_LIP);

    m_hud.currentTrick = m_line.currentTrick();
    m_hud.currentTrickTimer = m_line.currentTrickTimer();
    m_hud.gapBanner = m_line.gapBanner();
    m_hud.gapBannerTimer = m_line.gapBannerTimer();
    m_hud.feed = m_line.feed();

    m_flick.fillHudTrail(m_hud.flickTrail, HudTelemetry::MAX_FLICK_TRAIL, m_hud.flickTrailCount);
    m_hud.flickStick = m_flick.stickPos();
    m_hud.flickActive = m_flick.active();

    m_hud.hallOfMeatActive = (m_state == S_BAIL);
    m_hud.bailReason = m_ragdoll.reason();
    m_hud.bailScore = m_ragdoll.bailScore();
    m_hud.peakGForce = m_ragdoll.peakGForce();
    m_hud.fallDistance = m_ragdoll.fallDistance();
    m_hud.brokenBones = m_ragdoll.brokenBones();
    const uint8_t* bd = m_ragdoll.boneDamage();
    for (int i = 0; i < 6; i++) m_hud.boneDamage[i] = bd[i];
    std::snprintf(m_hud.homPoseName, sizeof(m_hud.homPoseName), "%s", RagdollSim::poseName(m_bailPose));

    // District banner, compass, Gaps, 10-District Own-The-Spot & 12 Secret Spots telemetry
    std::snprintf(m_hud.districtName, sizeof(m_hud.districtName), "%s", m_districtName);
    std::snprintf(m_hud.districtSub,  sizeof(m_hud.districtSub),  "%s", m_districtSub);
    m_hud.districtBannerTimer = m_districtBannerTimer;
    m_hud.activeDistrictIdx   = m_activeDistrictIdx;
    m_hud.compassYaw          = m_yaw;

    m_hud.gapsFound = m_totalGapsFound;
    m_hud.gapsTotal = std::max(1, (int)world.gaps().size());
    int clampedD = (m_activeDistrictIdx < 0) ? 0
                 : (m_activeDistrictIdx >= NUM_DISTRICTS ? NUM_DISTRICTS - 1 : m_activeDistrictIdx);
    const DistrictStatus& ds = m_districts[clampedD];
    std::snprintf(m_hud.spotName, sizeof(m_hud.spotName), "%s", ds.spotName);
    m_hud.spotOwnTarget  = ds.ownTarget;
    m_hud.spotKillTarget = ds.killTarget;
    m_hud.spotBestScore  = ds.bestScore;
    m_hud.spotOwned      = ds.owned;
    m_hud.spotKilled     = ds.killed;
    std::snprintf(m_hud.challengeBanner, sizeof(m_hud.challengeBanner), "%s", m_challengeBanner);
    m_hud.challengeBannerTimer = m_challengeBannerTimer;
    m_hud.districtCount = NUM_DISTRICTS;
    for (int i = 0; i < NUM_DISTRICTS; i++) m_hud.districts[i] = m_districts[i];

    // V4 12 Discoverable Secret Spots HUD state
    m_hud.secretsFound = m_secretsFound;
    m_hud.secretsTotal = world.secretSpots().empty() ? 12 : (int)world.secretSpots().size();
    std::snprintf(m_hud.secretBanner, sizeof(m_hud.secretBanner), "%s", m_secretBanner);
    m_hud.secretBannerTimer = m_secretBannerTimer;

    m_hud.camMode = m_camera.mode();
    m_hud.timeOfDay = m_tod;
    m_hud.muted = m_muted;
    m_hud.showGuide = m_showGuide;
    m_hud.pointerLocked = m_input.isPointerLocked();
    m_hud.hasMarker = m_hasMarker;
    m_hud.outfitIdx = m_outfitIdx;
    m_hud.deckIdx = m_deckIdx;
    m_hud.fps = m_fpsSmoothed;

    // Settings / HUD reflection & perf overlay
    m_hud.pauseMenuOpen     = m_paused;
    m_hud.difficulty        = m_difficulty;
    m_hud.speedUnit         = m_speedUnit;
    m_hud.showFlickAnalyzer = m_showFlickAnalyzer;
    m_hud.showTrickFeed     = m_showTrickFeed;
    m_hud.showWhisperHints  = m_showWhisperHints;
    m_hud.showFps           = m_showFps;
    m_hud.frameMs           = m_perfFrameMs;
    m_hud.drawCalls         = m_perfDrawCalls;
    m_hud.activeTris        = m_perfActiveTris;

    // V3 Career, Modes & Observatory Deathrace
    m_hud.boardSales     = m_boardSales;
    std::snprintf(m_hud.milestoneBanner, sizeof(m_hud.milestoneBanner), "%s", m_milestoneBanner);
    m_hud.milestoneTimer = m_milestoneTimer;
    m_hud.activeMode     = m_activeMode;
    m_hud.modeTimer      = m_modeTimer;
    m_hud.raceGate       = m_raceGate;
    m_hud.raceGateTotal  = m_raceGateTotal;
    m_hud.bestRaceTime   = m_bestRaceTime;
    m_hud.lastRaceTime   = m_lastRaceTime;

    // V3 Prompts, Slow-Mo, Object Dropper & Minimap Radar
    m_hud.skitchPrompt     = m_skitchPrompt;
    m_hud.skitching        = m_skitching;
    m_hud.slowMoActive     = m_manualSlowMo || (m_slowMoTimer > 0.0f);
    m_hud.dropperActive    = m_dropperActive;
    m_hud.dropperKind      = m_dropperKind;
    std::snprintf(m_hud.dropperKindName, sizeof(m_hud.dropperKindName), "%s", dropperKindName(m_dropperKind));
    m_hud.droppedPropCount = world.dynamicPropCount();
    m_hud.showMinimap      = m_showMinimap;
    m_hud.playerX          = m_pos.x;
    m_hud.playerZ          = m_pos.z;
    m_hud.playerYaw        = m_yaw;

    m_hud.blipCount = 0;
    if (living) {
        living->fillMinimapBlips(world, m_pos, m_hasMarker, m_markerPos,
                                 (m_activeMode == 2) ? m_raceGate : -1,
                                 m_hud.blips, m_hud.blipCount, HudTelemetry::MAX_MINIMAP_BLIPS);
    } else {
        auto pushBlip = [&](float bx, float bz, uint8_t kind) {
            if (m_hud.blipCount < HudTelemetry::MAX_MINIMAP_BLIPS) {
                m_hud.blips[m_hud.blipCount++] = MinimapBlip{bx, bz, kind};
            }
        };
        if (m_hasMarker) pushBlip(m_markerPos.x, m_markerPos.z, 3);
        if (m_activeMode == 2 && m_raceGate >= 0 && m_raceGate < (int)world.deathraceGates().size()) {
            const auto& g = world.deathraceGates()[(size_t)m_raceGate];
            pushBlip(g.pos.x, g.pos.z, 4);
        }
        for (const auto& dp : world.dynamicProps()) {
            pushBlip(dp.pos.x, dp.pos.z, 5);
        }
        const auto& secrets = world.secretSpots();
        for (size_t i = 0; i < secrets.size() && i < 32u; ++i) {
            if ((m_discoveredSecretsMask & (1u << (uint32_t)i)) != 0u) continue;
            float dx = secrets[i].pos.x - m_pos.x, dz = secrets[i].pos.z - m_pos.z;
            if (dx * dx + dz * dz < 140.0f * 140.0f) {
                pushBlip(secrets[i].pos.x, secrets[i].pos.z, 6);
            }
        }
        for (const auto& gap : world.gaps()) {
            Vec3 mid = (gap.mn + gap.mx) * 0.5f;
            float dx = mid.x - m_pos.x, dz = mid.z - m_pos.z;
            if (dx * dx + dz * dz < 85.0f * 85.0f) {
                pushBlip(mid.x, mid.z, 2);
            }
        }
    }

    // V3 Radio Toast
    std::snprintf(m_hud.radioTrackName, sizeof(m_hud.radioTrackName), "%s", m_radioTrackName);
    m_hud.radioBannerTimer = m_radioBannerTimer;

    // ---- 3. AudioFrameState ----
    m_audio.onGround = (m_state == S_GROUND || m_state == S_MANUAL);
    m_audio.grinding = (m_state == S_GRIND);
    m_audio.powersliding = m_powersliding || m_reverting;
    m_audio.airborne = (m_state == S_AIR);
    m_audio.bailed = (m_state == S_BAIL);
    m_audio.walking = (m_state == S_WALK);
    m_audio.speed = m_render.speed;
    m_audio.airSpeed = m_vel.len();
    m_audio.surface = m_curSurf;
    m_audio.grindEdge = m_grindEdgeType;
    m_audio.muted = m_muted;
    m_audio.masterVolume  = m_masterVolume;
    m_audio.sfxVolume     = m_sfxVolume;
    m_audio.rollVolume    = m_rollVolume;
    m_audio.ambientVolume = m_ambientVolume;
    m_audio.musicVolume   = m_musicVolume;
    m_audio.radioStation  = (m_radioStation >= 0 && m_radioStation <= 3) ? m_radioStation : 0;
    m_audio.reverbAmount  = world.reverbAt(m_pos.x, m_pos.y, m_pos.z);
    if (living && m_trafficEnabled) {
        living->nearestCarInfo(m_pos, m_audio.nearbyCarDist, m_audio.nearbyCarSpeed);
    } else {
        m_audio.nearbyCarDist = 999.0f;
        m_audio.nearbyCarSpeed = 0.0f;
    }
    m_audio.crowdCheerTrigger = m_crowdCheerTrigger;
    m_audio.slowMoActive = m_manualSlowMo || (m_slowMoTimer > 0.0f);
}
