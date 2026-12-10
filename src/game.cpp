// EA Skate 3 Core Gameplay & Physics Simulation Orchestrator.
// Implements 3-scheme controls + Flick-It, 4-stance skating, wheel-aligned carving,
// powerslides, reverts, 3D transition/bowl/mega-ramp/downhill physics & pumping, 64+ flip/stance
// combos, late flips, fingerflips, darkcatch/darkslide, body varials, hippie jumps,
// footplants, 15 grabs, 15 grinds/slides w/ slope gravity & chained edges, manuals,
// coping lip tricks, 15-joint articulated XPBD ragdoll Hall of Meat, off-board walk + Caveman,
// 6-district Own-The-Spot challenges, 28-gap discovery checklist, Easy/Normal/Hardcore modes,
// GameSettings integration, camera, zero-alloc particles, and audio telemetry.
#include "game.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>

static constexpr float GRAV = 14.8f;
static constexpr float PUSH_ACCEL = 7.4f;
static constexpr float PUSH_CAP = 10.6f;
static constexpr float SPRINT_PUSH_CAP = 12.6f;
static constexpr float MAX_SPEED = 38.0f; // allows 100+ km/h Observatory Hill Deathrace!
static constexpr float BOARD_RIDE_H = 0.088f;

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
        d.pumpMul       = 1.15f;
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
        d.pumpMul       = 0.92f;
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
        d.pumpMul       = 1.00f;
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
    static const SpotDef kSpots[6] = {
        {"DOWNTOWN CARVERTON", "CIVIC 12-STAIR & PLAZA",  1500, 4000},
        {"UNIVERSITY & DITCH", "SPILLWAY CONCRETE DITCH", 2000, 5000},
        {"MEMORIAL SKATEPARK", "CLOVER & KIDNEY BOWLS",   2500, 6000},
        {"MEGA PARK & QUARRY", "SUPER ULTRA MEGA GAP",    3500, 8000},
        {"WATERFRONT & PIER",  "BOARDWALK PIER & LOT",    1800, 4500},
        {"OBSERVATORY HILL",   "OBSERVATORY DEATHRACE",   2500, 6500}
    };
    for (int i = 0; i < 6; i++) {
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
        if (dIdx < 0 || dIdx >= 6) dIdx = 0;
        m_gapDistrictIdx[i] = dIdx;
        m_districts[dIdx].gapsTotal++;
    }

    m_activeDistrictIdx = world.districtIndexAt(m_pos.x, m_pos.z);
    if (m_activeDistrictIdx < 0 || m_activeDistrictIdx >= 6) m_activeDistrictIdx = 0;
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
    if (dIdx < 0 || dIdx >= 6) dIdx = 0;
    if (dIdx != m_activeDistrictIdx) {
        m_activeDistrictIdx = dIdx;
        std::snprintf(m_districtName, sizeof(m_districtName), "%s", m_districts[dIdx].name);
        std::snprintf(m_districtSub,  sizeof(m_districtSub),  "%s", m_districts[dIdx].spotName);
        m_districtBannerTimer = 2.8f;
    }
}

void Game::evaluateSpotScore(int linePts) {
    if (linePts <= 0) return;
    int d = (m_activeDistrictIdx >= 0 && m_activeDistrictIdx < 6) ? m_activeDistrictIdx : 0;
    DistrictStatus& ds = m_districts[d];
    if (linePts > ds.bestScore) ds.bestScore = linePts;

    if (!ds.owned && ds.bestScore >= ds.ownTarget) {
        ds.owned = true;
        std::snprintf(m_challengeBanner, sizeof(m_challengeBanner),
                      "SPOT OWNED: %s", ds.spotName);
        m_challengeBannerTimer = 3.2f;
        emitAudio(AUD_MULT_UP, 1.1f);
    }
    if (!ds.killed && ds.bestScore >= ds.killTarget) {
        ds.killed = true;
        std::snprintf(m_challengeBanner, sizeof(m_challengeBanner),
                      "SPOT KILLED: %s!", ds.spotName);
        m_challengeBannerTimer = 3.8f;
        emitAudio(AUD_MULT_UP, 1.25f);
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

    m_bailPose = BAIL_RAGDOLL;
    m_slowMoTimer = 0.0f;
    m_timeScale = 1.0f;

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
    applySettings(settings);
    m_camera.snapBehind(m_pos, m_yaw);
    initDistrictSpots(world);
    syncOutputs(world);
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
    m_showFps           = settings.graphics.showFps;
    m_particleDensity   = clampf(settings.graphics.particleDensity, 0.0f, 1.0f);

    m_muted         = settings.audio.muted;
    m_masterVolume  = clampf(settings.audio.masterVolume,  0.0f, 1.0f);
    m_sfxVolume     = clampf(settings.audio.sfxVolume,     0.0f, 1.0f);
    m_rollVolume    = clampf(settings.audio.rollVolume,    0.0f, 1.0f);
    m_ambientVolume = clampf(settings.audio.ambientVolume, 0.0f, 1.0f);
}

void Game::syncToSettings(GameSettings& settings) const {
    settings.gameplay.defaultStance = (m_baseStance == STANCE_GOOFY) ? 1 : 0;
    settings.gameplay.defaultCamera = (int)m_camera.mode();
    settings.gameplay.timeOfDay     = (int)m_tod;
    settings.gameplay.outfitIdx     = m_outfitIdx;
    settings.gameplay.deckIdx       = m_deckIdx;
    settings.gameplay.difficulty    = m_difficulty;
    settings.gameplay.speedUnit     = m_speedUnit;
    settings.audio.muted            = m_muted;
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
        if (banked > 0) evaluateSpotScore(banked);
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
    m_ragdoll.reset();
    m_grindEdge = -1;
    m_lipEdge = -1;
    m_hippieJump = false;
    m_darkcatch = false;
    m_powersliding = false;
    m_reverting = false;
    m_crouch = 0.0f;
    m_speedTuck = 0.0f;
    m_balance = m_balVel = 0.0f;
    m_slowMoTimer = 0.0f;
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
        if (banked > 0) evaluateSpotScore(banked);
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
    m_onTransition = sup.onRamp || sup.onBowl || sup.normal.y < 0.92f;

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
    m_ragdoll.reset();
    m_grindEdge = -1;
    m_lipEdge = -1;
    m_hippieJump = false;
    m_darkcatch = false;
    m_powersliding = false;
    m_reverting = false;
    m_crouch = m_crouchVis = 0.0f;
    m_speedTuck = 0.0f;
    m_balance = m_balVel = 0.0f;
    m_slowMoTimer = 0.0f;
    m_timeScale = 1.0f;

    int dIdx = world.districtIndexAt(m_pos.x, m_pos.z);
    if (dIdx < 0 || dIdx >= 6) dIdx = (idx >= 0 && idx < 6) ? idx : 0;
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
}

// ---- Core Tricks, Pops, Grinds, Manuals, Bails ----

void Game::doOllie(float power, bool nollie, FlipKind immediateFlip, const World& world) {
    (void)world;
    float p = clampf(power, 0.35f, 1.0f);
    float vy = (4.35f + p * 2.55f) * diffParams().popMul;
    // Preserve any existing upward ramp velocity and boost along surface normal slightly
    Vec3 popVec = m_supNormal * (vy * 0.22f) + Vec3(0.0f, vy * 0.78f, 0.0f);
    if (m_vel.y > 0.0f) m_vel.y = std::max(m_vel.y, 0.0f) + vy * 0.68f;
    else m_vel += popVec;

    m_state = S_AIR;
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

    std::fill(m_gapVisited.begin(), m_gapVisited.end(), false);

    emitAudio(AUD_POP, 0.65f + p * 0.35f);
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

    // Update switch stance if skater spun an odd multiple of 180 degrees in air
    int spin180 = (int)std::round(std::fabs(m_totalAirSpin) / PI);
    int spinDeg = spin180 * 180;
    if (spin180 % 2 == 1) {
        m_isSwitch = !m_isSwitch;
    }
    if (spinDeg >= 180 && !m_flipScored && m_scoredGrab == GRAB_NONE) {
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

    // Check board-vs-velocity yaw alignment on landing
    Vec3 tangVel = m_vel.projectOnPlane(sup.normal);
    float tangSpd = tangVel.len();
    if (tangSpd > 6.5f) {
        Vec3 fwd = fwdFromYaw(m_yaw);
        Vec3 vdir = tangVel * (1.0f / tangSpd);
        float cosA = std::fabs(fwd.dot(vdir));
        if (cosA < dp.landCosMin && tangSpd > 11.5f && !m_input.state().revertPressed) {
            triggerBail("CAUGHT AN EDGE", -vdir, world);
            return;
        }
        m_isFakie = (fwd.dot(vdir) < -0.35f);
        if (cosA < 0.72f) {
            m_revertSaveWindow = 0.40f;
            m_windmilling = (fwd.cross(vdir).y >= 0.0f) ? 0.65f : -0.65f;
        }
    } else {
        m_isFakie = false;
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
    m_onTransition = sup.onRamp || sup.onBowl || sup.normal.y < 0.92f;
    m_activeFlip = FLIP_NONE;
    m_grab = GRAB_NONE;
    m_grabBlend = 0.0f;
    m_darkcatch = false;
    m_boardRoll = m_boardSpin = m_boardPitch = m_boardLift = 0.0f;
    m_bodyVarialActive = false;
    m_bodyVarialOffset = 0.0f;
    m_bodyYaw = m_yaw;
    m_landingImpact = clampf(normImpact / 12.0f, 0.15f, 1.0f);
    // Elastic shock-absorption knee squat velocity impulse!
    m_landingSquatVel += clampf(normImpact / 8.0f, 0.25f, 1.35f) * 8.2f;
    m_footShuffle = std::max(m_footShuffle, clampf(normImpact / 14.0f, 0.15f, 0.55f));

    if (m_line.onCleanLanding(m_airTime > 0.35f)) {
        emitAudio(AUD_MULT_UP, 0.9f);
    }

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
    Vec3 standPos = m_ragdoll.pelvisPos();
    SupportInfo sup = world.supportInfo(standPos.x, standPos.z, standPos.y + 1.5f);
    m_pos = {standPos.x, sup.y, standPos.z};
    m_groundY = sup.y;
    m_supNormal = sup.normal;
    m_curSurf = sup.surf;
    m_vel = {0, 0, 0};
    m_state = S_GROUND;
    m_ragdoll.reset();
    m_crouch = m_crouchVis = 0.0f;
    m_lean = m_carveLean = 0.0f;
    m_balance = m_balVel = 0.0f;
    m_slowMoTimer = 0.0f;
    m_timeScale = 1.0f;
    m_bodyYaw = m_yaw;
    m_standUpBlend = 1.0f; // smooth procedural get-up recovery blend!
}

void Game::toggleOffBoard(const World& world) {
    // Bug A defense-in-depth: prevent accidental 2-frame double-toggle immediately throwing down board
    if (m_offBoardCooldown > 0.0f) return;
    m_offBoardCooldown = 0.25f;

    if (m_state == S_GROUND || m_state == S_MANUAL) {
        m_state = S_WALK;
        m_walkGrounded = true;
        m_walkSpeed = std::min(m_horizSpeed, 4.0f);
        m_powersliding = false;
        m_manualPitch = 0.0f;
        m_balance = m_balVel = 0.0f;
        m_crouch = 0.0f;
        m_speedTuck = 0.0f;
        m_line.setNotice("OFF BOARD [F TO RIDE]", 1.3f);
    } else if (m_state == S_WALK) {
        if (!m_walkGrounded && m_vel.y > -6.0f) {
            // CAVEMAN! Jump back onto board mid-air!
            m_state = S_AIR;
            m_airTime = 0.08f;
            m_fallStartY = m_pos.y;
            m_totalAirSpin = 0.0f;
            m_activeFlip = FLIP_NONE;
            m_flipCaught = true;
            m_grab = GRAB_NONE;
            m_vel += fwdFromYaw(m_yaw) * 2.2f;
            if (m_line.recordTrick("CAVEMAN", "CAVEMAN", 320)) emitAudio(AUD_MULT_UP, 0.9f);
            emitAudio(AUD_POP, 0.9f);
        } else {
            // Running throw-down onto board!
            m_state = S_GROUND;
            SupportInfo sup = world.supportInfo(m_pos.x, m_pos.z, m_pos.y + 0.6f);
            m_pos.y = sup.y;
            m_supNormal = sup.normal;
            m_curSurf = sup.surf;
            Vec3 fwd = fwdFromYaw(m_yaw);
            float spd = std::max(m_walkSpeed, 4.2f);
            m_vel = fwd.projectOnPlane(sup.normal).normalized() * spd;
            m_landingSquatVel += 3.5f;
            emitAudio(AUD_LAND, 0.55f);
            m_line.setNotice("THROW DOWN", 1.0f);
        }
    }
}

// ---- Gap Detection ----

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

// ---- State-by-State Substep Physics ----

void Game::updateGround(float dt, const World& world) {
    const InputState& in = m_input.state();
    DifficultyParams dp = diffParams();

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

    // Pre-pop keyboard trick buffer (if player taps Arrow while holding crouch)
    if (in.kbTrickPressed && !in.deckCyclePressed && !in.todCyclePressed) {
        m_bufferedFlip = FlickIt::classifyKeyboardDir(in.kbTrickX, in.kbTrickY, in.kbTrickDoubleTap,
                                                      false, false, effectiveGoofy());
        m_bufferedFlipTimer = 0.28f;
    }

    // Crouch charge (either keyboard crouch OR Flick-It load)
    float targetCrouch = std::max(in.crouchHeld ? 1.0f : 0.0f, m_flick.crouchLoad());
    m_crouch = dampf(m_crouch, targetCrouch, targetCrouch > m_crouch ? 9.5f : 15.0f, dt);

    // Pre-pop spin windup while crouched (hold A/D before pop for fast 360/540/720!)
    if (m_crouch > 0.25f && std::fabs(in.steer) > 0.15f) {
        m_spinWindup = clampf(m_spinWindup + in.steer * dt * 2.8f, -1.0f, 1.0f);
    } else if (m_crouch < 0.15f) {
        m_spinWindup = dampf(m_spinWindup, 0.0f, 8.0f, dt);
    }

    // Hippie Jump on flat ground only; on ramps/bowls, Shift(pump)+Space pops a clean ollie!
    if (in.hippieJumpPressed) {
        if (m_onTransition || m_supNormal.y < 0.92f) {
            doOllie(clampf(0.78f + m_crouch * 0.22f, 0.78f, 1.0f), in.nollieMod, FLIP_NONE, world);
        } else {
            doHippieJump(world);
        }
        return;
    }

    // Flick-It pop!
    if (fr.triggered) {
        doOllie(fr.popPower, fr.isNollie || in.nollieMod, fr.flip, world);
        return;
    }
    // Keyboard crouch-release (even 1-frame Space tap!) or Space press while already crouched!
    if (in.crouchReleased && m_crouch > 0.01f) {
        doOllie(clampf(0.54f + m_crouch * 0.46f, 0.54f, 1.0f), in.nollieMod, FLIP_NONE, world);
        return;
    }
    if (in.popPressed && (!in.crouchHeld || m_crouch > 0.28f)) {
        doOllie(clampf(0.62f + m_crouch * 0.38f, 0.62f, 1.0f), in.nollieMod, FLIP_NONE, world);
        return;
    }

    // Enter Manual / Nose Manual from ground
    int manIntent = m_flick.manualIntent();
    if ((in.manualBackHeld || in.manualFrontHeld || manIntent != 0) && m_horizSpeed > 1.6f) {
        bool nose = in.manualFrontHeld || (manIntent < 0);
        enterManual(nose);
        return;
    }

    // Revert on ground (or landing save!)
    if (in.revertPressed && !m_powersliding && (m_revertSaveWindow > 0.0f || std::fabs(in.steer) < 0.45f)) {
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

    // Pushing (Regular or Mongo) with synchronized foot-strike impulse!
    float cap = in.sprintHeld ? SPRINT_PUSH_CAP : PUSH_CAP;
    if ((in.pushTap || in.mongoPushTap || (in.pushHeld && m_pushTimer <= 0.0f)) && m_horizSpeed < cap && !m_powersliding) {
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
        // Push impulse peaks smoothly during foot pavement strike (0.20..0.64)
        if (phase > 0.16f && phase < 0.68f && m_horizSpeed < cap) {
            float strike = std::sin(clampf((phase - 0.16f) / 0.52f, 0.0f, 1.0f) * PI);
            targetPushImp = strike;
            Vec3 pushDir = fwdFromYaw(m_yaw).projectOnPlane(m_supNormal).normalized();
            float boost = (in.pushTap || in.sprintHeld) ? 1.25f : 1.0f;
            m_vel += pushDir * (PUSH_ACCEL * boost * (0.65f + 0.65f * strike) * dt);
        }
        if (m_pushTimer <= 0.0f) {
            m_footShuffle = std::max(m_footShuffle, 0.45f);
        }
    }
    m_pushImpulse = dampf(m_pushImpulse, targetPushImp, 18.0f, dt);

    // Surface query & 3D slope physics
    SupportInfo sup = world.supportInfo(m_pos.x, m_pos.z, m_pos.y + World::STEP);
    m_supNormal = sup.normal;
    m_curSurf = sup.surf;

    // Project 3D velocity onto surface tangent while preserving kinetic energy on curved transitions!
    float preLen = m_vel.len();
    Vec3 tangVel = m_vel.projectOnPlane(sup.normal);
    if ((sup.onRamp || sup.onBowl) && preLen > 0.5f && tangVel.len() > 0.1f) {
        tangVel = tangVel.normalized() * lerpf(tangVel.len(), preLen, 0.94f);
    }
    m_vel = tangVel;

    // Downhill Speed Tuck (Observatory Hill Deathrace & Mega-Ramp):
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

    // Gravity along surface slope (accelerates down Mega-Ramp, Observatory Hill & bowl walls!)
    Vec3 slopeGrav = Vec3(0.0f, -GRAV, 0.0f).projectOnPlane(sup.normal);
    float downhillBoost = (goingDownhill && m_speedTuck > 0.1f) ? (1.0f + m_speedTuck * 0.24f) : 1.0f;
    m_vel += slopeGrav * (downhillBoost * dt);

    // Transition, Bowl & Downhill Pumping! (Shift or LT/RT boosts speed!)
    if ((sup.onRamp || sup.onBowl) && in.pumpHeld && preLen > 1.8f) {
        float slopeChange = std::fabs(sup.normal.y - m_prevNormalY) / std::max(dt, 1e-4f);
        float pumpStrength = ((slopeChange > 0.05f || sup.normal.y < 0.96f) ? 4.4f : 1.8f) * dp.pumpMul;
        if (goingDownhill && m_speedTuck > 0.2f) pumpStrength += 1.6f * m_speedTuck;
        Vec3 dir = m_vel.normalized();
        if (dir.len2() > 0.01f && m_vel.len() < 31.5f) {
            m_vel += dir * (pumpStrength * dt);
        }
    }
    m_prevNormalY = sup.normal.y;

    // Carving & Wheel-Aligned Lateral Grip!
    bool wantPowerslide = in.powerslideHeld && m_horizSpeed > 3.6f && !m_reverting;
    if (wantPowerslide && !m_powersliding) {
        emitAudio(AUD_POWERSLIDE_BURST, clampf(m_horizSpeed / 12.0f, 0.4f, 1.0f));
        m_powerslideScoreTimer = 0.0f;
    }
    m_powersliding = wantPowerslide;

    float steer = in.steer;
    float yawRate = steer * (2.35f - clampf(m_horizSpeed * 0.042f, 0.0f, 0.92f));
    if (m_powersliding) yawRate *= 0.45f;
    if (!m_reverting) m_yaw = wrapAngle(m_yaw + yawRate * dt);
    m_bodyYaw = m_yaw;

    m_truckSteer = dampf(m_truckSteer, steer, 12.0f, dt);
    m_lean = dampf(m_lean, steer * (m_powersliding ? 0.85f : 0.62f), 9.0f, dt);
    // Centrifugal carve bank increases smoothly with speed & turn rate for authentic bowl/hairpin carving!
    float centriCarve = clampf(steer * (0.45f + clampf(m_horizSpeed / 22.0f, 0.0f, 0.55f)), -1.0f, 1.0f);
    if (m_powersliding) centriCarve = steer * 0.95f;
    m_carveLean = dampf(m_carveLean, centriCarve, 8.0f, dt);
    m_slideYaw = dampf(m_slideYaw, m_powersliding ? (steer >= 0.0f ? 1.32f : -1.32f) : 0.0f, 12.0f, dt);

    // Decompose tangent velocity into board-aligned forward & lateral components
    Vec3 boardFwd = fwdFromYaw(m_yaw).projectOnPlane(sup.normal).normalized();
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
        // Authentic urethane tire carving: strong lateral grip redirects momentum into forward arc!
        float latGrip = (sup.surf == SURF_GRASS) ? 5.0f : 15.0f;
        float latTransfer = vLat * (1.0f - std::exp(-latGrip * dt));
        float newLat = vLat - latTransfer;
        float signF = (vFwd >= -0.05f) ? 1.0f : -1.0f;
        float speedPreserved = std::hypot(vFwd, vLat) * (1.0f - std::fabs(steer) * 0.055f * dt);
        float newFwd = lerpf(vFwd, signF * speedPreserved, 1.0f - std::exp(-latGrip * 0.85f * dt));
        m_vel = boardFwd * newFwd + boardRgt * newLat;

        bool nowFakie = (newFwd < -0.65f);
        if (nowFakie != m_isFakie) m_footShuffle = std::max(m_footShuffle, 0.50f);
        m_isFakie = nowFakie;
    }

    // Surface rolling resistance, speed-tuck aero drag reduction & foot brake
    float rollFric = 0.21f;
    if (sup.surf == SURF_ASPHALT) rollFric = goingDownhill ? 0.11f : 0.28f;
    else if (sup.surf == SURF_WOOD) rollFric = 0.13f; // fast Skatelite mega-ramp!
    else if (sup.surf == SURF_GRASS) rollFric = 2.60f;
    rollFric *= lerpf(1.0f, 0.36f, m_speedTuck); // aerodynamic speed tuck cuts drag sharply!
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
            Vec3 inward = Vec3(sup.normal.x, 0.0f, sup.normal.z).normalized();
            m_vel = inward * (launchSpd * 0.14f) + Vec3(0.0f, std::max(m_vel.y, launchSpd * 0.90f), 0.0f);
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
        std::fill(m_gapVisited.begin(), m_gapVisited.end(), false);
    } else {
        m_pos = {nextPos.x, nextSup.y, nextPos.z};
        m_groundY = nextSup.y;
        m_supNormal = nextSup.normal;
        m_curSurf = nextSup.surf;
        m_onTransition = nextSup.onRamp || nextSup.onBowl || nextSup.normal.y < 0.92f;
    }
}

void Game::updateManual(float dt, const World& world) {
    const InputState& in = m_input.state();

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
}

void Game::updateAir(float dt, const World& world) {
    const InputState& in = m_input.state();

    // On-demand Hall of Meat dive launch in mid-air (Backspace / Ctrl+B / LT+RT+L3+R3)!
    if (in.manualBailPressed) {
        m_vel += fwdFromYaw(m_yaw) * 2.4f + Vec3(0.0f, 1.4f, 0.0f);
        triggerBail("HALL OF MEAT DIVE", fwdFromYaw(m_yaw), world);
        m_bailPose = BAIL_TORPEDO;
        return;
    }

    m_airTime += dt;
    m_vel.y -= GRAV * dt;
    if (m_pos.y > m_fallStartY) m_fallStartY = m_pos.y;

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
    if (in.bodyVarialPressed && !m_bodyVarialActive && !m_hippieJump) {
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
    if (in.footplantPressed) {
        tryFootplant(world);
    }

    // 4. Grabs (15 Skate 3 grabs with float score accumulator!)
    GrabKind wantGrab = classifyGrab(in.grabLeftHeld, in.grabRightHeld, in.grabDir);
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
    if (!m_hippieJump) {
        bool canInitialFlip = (m_activeFlip == FLIP_NONE || !getFlipSpec(m_activeFlip).isFlip);
        bool canLateFlip = (!m_lateFlipDone && m_flipCaught && m_airTime > 0.24f);

        if (in.kbTrickPressed) {
            if (m_grab != GRAB_NONE) {
                m_grab = GRAB_NONE;
                startFlip(FLIP_FINGERFLIP, false);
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
                startFlip(FLIP_FINGERFLIP, false);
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

    // 7. Integrate air motion & collisions
    Vec3 nextPos = m_pos + m_vel * dt;
    WallHit wh = world.collideSphere(nextPos, m_vel, 0.30f);
    m_pos = nextPos;
    if (wh.hit) {
        float wallImpact = -m_vel.dot(wh.normal);
        if (wallImpact > diffParams().wallBailSpeed * 0.92f) {
            triggerBail("SLAMMED INTO A WALL", wh.normal, world);
            return;
        }
        m_vel = m_vel.projectOnPlane(wh.normal) * 0.70f;
    }

    // Check park GapZones while airborne!
    checkGapZones(world);

    // Track current ground beneath skater for contact shadow & air height HUD
    SupportInfo sup = world.supportInfo(m_pos.x, m_pos.z, m_pos.y + 0.32f);
    m_groundY = sup.y;

    // 8. Check Grind / Lip lock when descending or near apex!
    if (m_vel.y <= 1.1f && !m_hippieJump) {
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

void Game::updateWalk(float dt, const World& world) {
    const InputState& in = m_input.state();

    if (in.offBoardPressed) {
        toggleOffBoard(world);
        return;
    }

    // Rotate walking heading with A/D, walk forward/back with W/S
    m_yaw = wrapAngle(m_yaw + in.steer * 2.8f * dt);
    m_bodyYaw = m_yaw;
    Vec3 fwd = fwdFromYaw(m_yaw);

    float maxWalk = in.sprintHeld ? 6.4f : 3.9f;
    float targetSpd = in.moveY * maxWalk;
    m_walkSpeed = dampf(m_walkSpeed, targetSpd, 11.0f, dt);
    m_vel.x = fwd.x * m_walkSpeed;
    m_vel.z = fwd.z * m_walkSpeed;

    if (m_walkGrounded) {
        if (in.popPressed) {
            m_vel.y = 5.4f; // generous step-up jump to climb ledges & mega-ramp!
            m_walkGrounded = false;
            emitAudio(AUD_PUSH_FOOT, 0.8f);
        }
    } else {
        m_vel.y -= GRAV * dt;
    }

    Vec3 nextPos = m_pos + m_vel * dt;
    WallHit wh = world.collideSphere(nextPos, m_vel, 0.30f);
    (void)wh;

    // Generous step height (0.65m) while walking so skater climbs stairs & ledges effortlessly!
    SupportInfo sup = world.supportInfo(nextPos.x, nextPos.z, nextPos.y + 0.65f);
    if (nextPos.y <= sup.y + 0.06f && m_vel.y <= 0.0f) {
        nextPos.y = sup.y;
        m_vel.y = 0.0f;
        m_walkGrounded = true;
    } else if (nextPos.y > sup.y + 0.12f) {
        m_walkGrounded = false;
    }

    m_pos = nextPos;
    m_groundY = sup.y;
    m_supNormal = sup.normal;
    m_curSurf = sup.surf;
    if (m_walkGrounded && std::fabs(m_walkSpeed) > 0.25f) {
        m_walkPhase += std::fabs(m_walkSpeed) * dt * 2.6f;
    }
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
        // Carried tucked cleanly under skater's right arm!
        Vec3 fwd = fwdFromYaw(m_yaw);
        Vec3 rgt = rightFromYaw(m_yaw);
        Vec3 carryPos = m_pos + Vec3(0.0f, 0.96f, 0.0f) + rgt * 0.28f + fwd * 0.05f;
        return Mat4::translation(carryPos)
             * Mat4::yawMatrix(m_yaw)
             * Mat4::rotateZ(0.20f)
             * Mat4::rotateX(1.38f);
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
    return m;
}

// ---- Main Frame Update & Output Synchronization ----

void Game::stepSubstep(float dt, const World& world) {
    // Cooldowns & timers
    m_horizSpeed = std::hypot(m_vel.x, m_vel.z);
    if (m_state == S_GROUND || m_state == S_MANUAL) {
        m_wheelSpin += m_horizSpeed * dt / 0.028f;
    } else if (m_state == S_AIR) {
        m_wheelSpin += m_horizSpeed * dt * 0.25f / 0.028f;
    }
    m_landingImpact = dampf(m_landingImpact, 0.0f, 8.0f, dt);
    m_popTimer = std::max(0.0f, m_popTimer - dt);
    m_revertSaveWindow = std::max(0.0f, m_revertSaveWindow - dt);
    m_grindLockoutTimer = std::max(0.0f, m_grindLockoutTimer - dt);
    m_footplantCooldown = std::max(0.0f, m_footplantCooldown - dt);
    m_offBoardCooldown = std::max(0.0f, m_offBoardCooldown - dt);
    m_bufferedFlipTimer = std::max(0.0f, m_bufferedFlipTimer - dt);
    if (m_bufferedFlipTimer <= 0.0f) m_bufferedFlip = FLIP_NONE;

    // Elastic shock-absorption landing squat spring (damped harmonic spring!)
    float squatAcc = -95.0f * m_landingSquat - 15.5f * m_landingSquatVel;
    m_landingSquatVel += squatAcc * dt;
    m_landingSquat = clampf(m_landingSquat + m_landingSquatVel * dt, 0.0f, 1.0f);
    if (m_landingSquat < 0.002f && std::fabs(m_landingSquatVel) < 0.02f) {
        m_landingSquat = 0.0f;
        m_landingSquatVel = 0.0f;
    }

    // Smooth decay of dynamic animation channels
    m_standUpBlend = std::max(0.0f, m_standUpBlend - dt * 2.2f);
    m_footShuffle  = dampf(m_footShuffle, 0.0f, 7.5f, dt);
    if (m_state != S_AIR) {
        m_flickAnkle = dampf(m_flickAnkle, 0.0f, 14.0f, dt);
    }
    if (m_state != S_GROUND) {
        m_speedTuck = dampf(m_speedTuck, 0.0f, 10.0f, dt);
        m_pushImpulse = dampf(m_pushImpulse, 0.0f, 12.0f, dt);
    }
    if (m_state != S_GRIND && m_state != S_MANUAL && m_state != S_LIP && m_state != S_AIR) {
        m_windmilling = dampf(m_windmilling, 0.0f, 8.0f, dt);
    }
    if (m_state != S_GROUND && m_state != S_MANUAL) {
        m_carveLean = dampf(m_carveLean, m_lean, 7.0f, dt);
    }

    m_crouchVis = dampf(m_crouchVis, m_crouch, 14.0f, dt);

    switch (m_state) {
    case S_GROUND: updateGround(dt, world); break;
    case S_MANUAL: updateManual(dt, world); break;
    case S_AIR:    updateAir(dt, world); break;
    case S_GRIND:  updateGrind(dt, world); break;
    case S_LIP:    updateLip(dt, world); break;
    case S_WALK:   updateWalk(dt, world); break;
    case S_BAIL:   updateBail(dt, world); break;
    }

    // Award any gap triggers crossed during a grind/air once landed + update Gap Checklist!
    if (m_state == S_GROUND || m_state == S_MANUAL) {
        const auto& gaps = world.gaps();
        for (size_t i = 0; i < m_gapVisited.size() && i < gaps.size(); i++) {
            if (m_gapVisited[i]) {
                m_gapVisited[i] = false;
                if (i < m_gapDiscovered.size() && !m_gapDiscovered[i]) {
                    m_gapDiscovered[i] = true;
                    m_totalGapsFound++;
                    int dIdx = (i < m_gapDistrictIdx.size()) ? m_gapDistrictIdx[i] : m_activeDistrictIdx;
                    if (dIdx >= 0 && dIdx < 6) {
                        m_districts[dIdx].gapsFound++;
                    }
                }
                if (m_line.recordTrick(gaps[i].name, "GAP_" + gaps[i].name, gaps[i].pts, true)) {
                    emitAudio(AUD_MULT_UP, 1.0f);
                } else {
                    emitAudio(AUD_TRICK_CHIME, 1.0f);
                }
            }
        }
    }

    // Update live Own-The-Spot challenge score on active line or clean bank
    bool keepLineAlive = (m_state == S_AIR || m_state == S_GRIND || m_state == S_MANUAL || m_state == S_LIP);
    if (m_line.update(dt, keepLineAlive)) {
        evaluateSpotScore(m_line.lastBankedScore());
        emitAudio(AUD_TRICK_CHIME, 1.0f);
    } else if (m_state == S_GROUND && m_line.lineScore() > 0) {
        evaluateSpotScore(m_line.lineScore());
    }

    updateDistrictTracking(dt, world);
    updateParticles(dt);
}

void Game::update(float dt, const World& world) {
    m_audio.clearEvents();
    m_audioEvents.clear();
    float rawDt = clampf(dt, 0.0001f, 0.05f);
    m_fpsSmoothed = dampf(m_fpsSmoothed, 1.0f / std::max(rawDt, 0.001f), 4.0f, rawDt);

    // Poll frame inputs ONCE before substeps
    m_input.pollFrame(rawDt, m_camera.mode() == CAM_ORBIT);

    const InputState& in = m_input.state();
    if (in.quitPressed) m_wantsQuit = true;
    if (in.menuTogglePressed) m_pendingMenuToggle = true;
    if (in.guideTogglePressed) m_pendingGuideToggle = true;

    // While Pause Menu is open, freeze physics & mute continuous rolling audio cleanly
    if (m_paused) {
        m_input.consumeOneShots();
        syncOutputs(world);
        m_audio.speed = 0.0f;
        m_audio.airSpeed = 0.0f;
        m_audio.grinding = false;
        m_audio.powersliding = false;
        return;
    }

    handleMetaInputs(world);

    // Hall of Meat brief slow-mo scale
    if (m_slowMoTimer > 0.0f) {
        m_slowMoTimer = std::max(0.0f, m_slowMoTimer - rawDt);
        m_timeScale = dampf(m_timeScale, 0.45f, 16.0f, rawDt);
    } else {
        m_timeScale = dampf(m_timeScale, 1.0f, 8.0f, rawDt);
    }

    // Fixed 120Hz physics substeps; consume one-shot edge triggers right after substep 1!
    float simDt = rawDt * m_timeScale;
    float rem = simDt;
    bool firstStep = true;
    int maxSteps = 8;
    while (rem > 1e-6f && maxSteps-- > 0) {
        float step = std::min(rem, 1.0f / 120.0f);
        stepSubstep(step, world);
        if (firstStep) {
            m_input.consumeOneShots();
            firstStep = false;
        }
        rem -= step;
    }

    // Populate SkaterRenderState BEFORE camera so camera reads up-to-date pose/ragdoll
    syncOutputs(world);
    m_camera.update(rawDt, m_render, m_input.state(), world, m_tod);
}

void Game::syncOutputs(const World& world) {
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

    // ---- 2. HudTelemetry ----
    m_hud.state = m_state;
    m_hud.baseStance = m_baseStance;
    m_hud.isSwitch = m_isSwitch;
    m_hud.isFakie = m_isFakie;
    m_hud.offBoard = (m_state == S_WALK);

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

    // District banner, compass, Gaps & Own-The-Spot telemetry
    std::snprintf(m_hud.districtName, sizeof(m_hud.districtName), "%s", m_districtName);
    std::snprintf(m_hud.districtSub,  sizeof(m_hud.districtSub),  "%s", m_districtSub);
    m_hud.districtBannerTimer = m_districtBannerTimer;
    m_hud.activeDistrictIdx   = m_activeDistrictIdx;
    m_hud.compassYaw          = m_yaw;

    m_hud.gapsFound = m_totalGapsFound;
    m_hud.gapsTotal = std::max(1, (int)world.gaps().size());
    const DistrictStatus& ds = m_districts[clampf((float)m_activeDistrictIdx, 0.0f, 5.0f) >= 0.0f
                                           ? std::min(std::max(m_activeDistrictIdx, 0), 5) : 0];
    std::snprintf(m_hud.spotName, sizeof(m_hud.spotName), "%s", ds.spotName);
    m_hud.spotOwnTarget  = ds.ownTarget;
    m_hud.spotKillTarget = ds.killTarget;
    m_hud.spotBestScore  = ds.bestScore;
    m_hud.spotOwned      = ds.owned;
    m_hud.spotKilled     = ds.killed;
    std::snprintf(m_hud.challengeBanner, sizeof(m_hud.challengeBanner), "%s", m_challengeBanner);
    m_hud.challengeBannerTimer = m_challengeBannerTimer;
    for (int i = 0; i < 6; i++) m_hud.districts[i] = m_districts[i];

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
}
