#include "aimbot.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../../l4d2_sdk_offsets.hpp"
#include "../core/config.hpp"
#include "../core/sdk.hpp"
#include "antiaim.hpp"
#include "fx.hpp"
#include "hitbox_autowall.hpp"
#include "prediction.hpp"
#include "speed.hpp"
#include "spread.hpp"

namespace suite::aimbot {
namespace {

bool is_melee_weapon(const std::string& cls) noexcept {
    return cls == "CTerrorMeleeWeapon" || cls == "CChainsaw";
}

bool is_non_combat_weapon(const std::string& cls) noexcept {
    return cls == "CFirstAidKit" || cls == "CPainPills" || cls == "CItem_Adrenaline" ||
           cls == "CItemDefibrillator" || cls == "CMolotov" || cls == "CPipeBomb" ||
           cls == "CItem_VomitJar" || cls == "CGasCan" || cls == "CPropaneTank" ||
           cls == "COxygenTank" || cls == "CFireworkCrate" || cls == "CColaBottles" ||
           cls == "CGnome" || cls == "CItemUpgradePackIncendiary" || cls == "CItemUpgradePackExplosive";
}

bool is_semi_auto_pistol(const std::string& cls) noexcept {
    return cls == "CPistol" || cls == "CMagnumPistol";
}

bool is_bolt_action_sniper(const std::string& cls) noexcept {
    // Verified live from l4d2_interfaces.txt: CSniper_AWP, CSniper_Scout
    return cls == "CSniper_AWP" || cls == "CSniper_Scout" ||
           cls == "CSniperRifle_AWP" || cls == "CSniperRifle_Scout";
}

// 100% server-legal weapon cycle optimizer (Instant Empty Reload + Reload-Finish Q-Q + Fast-Melee / Bolt-Sniper Q-Q)
struct FastCycleState {
    bool qq_active = false;
    int32_t qq_partner_idx = 0;
    int32_t qq_return_idx = 0;
    int qq_stage = 0;       // 1 = sent partner, 2 = returning to original
    int qq_ticks_left = 0;

    uintptr_t tracked_wep = 0;
    float cancel_cooldown_until = 0.0f;
    int empty_reload_ticks = 0;
    int32_t prev_clip1 = -1;
    uint8_t prev_in_reload = 0;

    float last_melee_next_atk = 0.0f;
    float melee_swing_start_time = 0.0f;
    bool melee_swing_pending_qq = false;

    float last_bolt_next_atk = 0.0f;
    float bolt_fire_time = 0.0f;
    bool bolt_pending_qq = false;

    void reset() noexcept {
        qq_active = false;
        qq_partner_idx = 0;
        qq_return_idx = 0;
        qq_stage = 0;
        qq_ticks_left = 0;
        tracked_wep = 0;
        cancel_cooldown_until = 0.0f;
        empty_reload_ticks = 0;
        prev_clip1 = -1;
        prev_in_reload = 0;
        last_melee_next_atk = 0.0f;
        melee_swing_start_time = 0.0f;
        melee_swing_pending_qq = false;
        last_bolt_next_atk = 0.0f;
        bolt_fire_time = 0.0f;
        bolt_pending_qq = false;
    }
};

FastCycleState g_cycle{};

int32_t find_quickswitch_partner(uintptr_t lp, uint32_t h_active) noexcept {
    const int32_t active_idx = static_cast<int32_t>(h_active & 0xFFFu);
    int32_t best_secondary = 0;
    int32_t fallback_any = 0;

    for (int i = 0; i < 48; ++i) {
        const uint32_t h = read_mem<uint32_t>(lp + l4d2::netvars::CTerrorPlayer::m_hMyWeapons + i * 4);
        if (h == 0u || h == 0xFFFFFFFFu) continue;
        const int32_t idx = static_cast<int32_t>(h & 0xFFFu);
        if (idx <= 0 || idx == active_idx) continue;
        const uintptr_t w = g_sdk.resolve_handle(h);
        if (!is_plausible_ptr(w)) continue;
        const std::string& cls = g_sdk.resolve_class_name(w);
        if (cls.empty()) continue;

        if (cls == "CPistol" || cls == "CMagnumPistol" ||
            cls == "CTerrorMeleeWeapon" || cls == "CChainsaw") {
            best_secondary = idx;
            break;
        }
        if (fallback_any == 0) {
            fallback_any = idx;
        }
    }
    return best_secondary != 0 ? best_secondary : fallback_any;
}

bool start_qq_switch(CUserCmd* cmd, uintptr_t lp, uint32_t h_active, float server_time) noexcept {
    const int32_t partner = find_quickswitch_partner(lp, h_active);
    if (partner <= 0) return false;
    const int32_t orig_idx = static_cast<int32_t>(h_active & 0xFFFu);
    if (orig_idx <= 0 || partner == orig_idx) return false;

    cmd->weaponselect = partner;
    cmd->weaponsubtype = 0;
    cmd->buttons &= ~kInAttack;

    g_cycle.qq_active = true;
    g_cycle.qq_partner_idx = partner;
    g_cycle.qq_return_idx = orig_idx;
    g_cycle.qq_stage = 1;
    g_cycle.qq_ticks_left = 6;
    g_cycle.cancel_cooldown_until = server_time + 0.55f;
    return true;
}

// Returns true if this tick initiates a Q-Q switch (caller should pause firing for 1-2 ticks)
bool step_fast_cycle(CUserCmd* cmd, uintptr_t lp, uint32_t h_wep, uintptr_t wep,
                     const std::string& wcls, bool melee, bool reloads_singly,
                     int32_t clip1, uint8_t in_reload, float next_atk, float lp_next_atk,
                     float server_time) noexcept {
    // Do not interfere if user manually picked a weapon or during an accelerated extra tick
    if (cmd->weaponselect != 0 || speed::is_in_extra_tick()) {
        return false;
    }

    if (wep != g_cycle.tracked_wep) {
        g_cycle.tracked_wep = wep;
        g_cycle.empty_reload_ticks = 0;
        g_cycle.prev_clip1 = clip1;
        g_cycle.prev_in_reload = in_reload;
        g_cycle.last_melee_next_atk = next_atk;
        g_cycle.melee_swing_pending_qq = false;
        g_cycle.last_bolt_next_atk = next_atk;
        g_cycle.bolt_pending_qq = false;
    }

    // 1. Instant Auto-Reload on 0 clip (skips 0.15s dry-fire lockout; stops after 4 ticks if reserve is empty)
    if (!melee && g_cfg.aim.auto_reload_instant && clip1 == 0 && in_reload == 0) {
        if (g_cycle.empty_reload_ticks < 4) {
            cmd->buttons &= ~kInAttack;
            cmd->buttons |= kInReload;
            ++g_cycle.empty_reload_ticks;
        }
    } else if (clip1 > 0 || in_reload != 0) {
        g_cycle.empty_reload_ticks = 0;
    }

    const bool off_cd = (server_time >= g_cycle.cancel_cooldown_until);

    // 2. Reload-Finish Q-Q Cancel: the instant clip1 refills on a magazine-fed gun, Q-Q skips wasted tail animation
    if (!melee && !reloads_singly && g_cfg.aim.fast_reload_cancel) {
        const bool just_refilled = (g_cycle.prev_clip1 >= 0) &&
                                   (g_cycle.prev_in_reload != 0 || g_cycle.prev_clip1 == 0) &&
                                   (clip1 > g_cycle.prev_clip1) && (clip1 > 0);
        const float lock_until = std::max(next_atk, lp_next_atk);
        if (just_refilled && (lock_until - server_time) > 0.16f) {
            g_cycle.prev_clip1 = clip1;
            g_cycle.prev_in_reload = in_reload;
            if (start_qq_switch(cmd, lp, h_wep, server_time)) return true;
        }
    }
    g_cycle.prev_clip1 = clip1;
    g_cycle.prev_in_reload = in_reload;

    // 3. Fast-Melee & Bolt-Action Sniper Q-Q Cycle Cancel (100% server-legal)
    if (g_cfg.aim.fast_melee_qq && off_cd) {
        if (melee && wcls == "CTerrorMeleeWeapon") {
            if (next_atk > g_cycle.last_melee_next_atk + 0.20f && (next_atk - server_time) > 0.55f) {
                g_cycle.melee_swing_start_time = server_time;
                g_cycle.melee_swing_pending_qq = true;
            }
            g_cycle.last_melee_next_atk = next_atk;

            if (g_cycle.melee_swing_pending_qq && (server_time - g_cycle.melee_swing_start_time) >= 0.18f) {
                g_cycle.melee_swing_pending_qq = false;
                if ((next_atk - server_time) > 0.48f) {
                    if (start_qq_switch(cmd, lp, h_wep, server_time)) return true;
                }
            }
        } else if (!melee && is_bolt_action_sniper(wcls)) {
            if (next_atk > g_cycle.last_bolt_next_atk + 0.30f && clip1 > 0 && (next_atk - server_time) > 0.70f) {
                g_cycle.bolt_fire_time = server_time;
                g_cycle.bolt_pending_qq = true;
            }
            g_cycle.last_bolt_next_atk = next_atk;

            if (g_cycle.bolt_pending_qq && (server_time - g_cycle.bolt_fire_time) >= 0.04f) {
                g_cycle.bolt_pending_qq = false;
                if ((next_atk - server_time) > 0.58f) {
                    if (start_qq_switch(cmd, lp, h_wep, server_time)) return true;
                }
            }
        }
    }

    return false;
}

const char* special_short_name(int32_t zc) noexcept {
    switch (zc) {
        case 1: return "SMOKER";
        case 2: return "BOOMER";
        case 3: return "HUNTER";
        case 4: return "SPITTER";
        case 5: return "JOCKEY";
        case 6: return "CHARGER";
        case 8: return "TANK";
        default: return "SPECIAL";
    }
}

bool is_pinning_survivor(uintptr_t ent) noexcept {
    // Verified netvars from l4d2_sdk_offsets.hpp (Smoker tongue / Hunter pounce / Jockey ride / Charger carry+pummel)
    auto valid_handle = [](uint32_t h) { return h != 0 && h != 0xFFFFFFFFu; };
    if (valid_handle(read_mem<uint32_t>(ent + l4d2::netvars::CTerrorPlayer::m_tongueVictim))) return true;
    if (valid_handle(read_mem<uint32_t>(ent + l4d2::netvars::CTerrorPlayer::m_pounceVictim))) return true;
    if (valid_handle(read_mem<uint32_t>(ent + l4d2::netvars::CTerrorPlayer::m_jockeyVictim))) return true;
    if (valid_handle(read_mem<uint32_t>(ent + l4d2::netvars::CTerrorPlayer::m_carryVictim))) return true;
    if (valid_handle(read_mem<uint32_t>(ent + l4d2::netvars::CTerrorPlayer::m_pummelVictim))) return true;
    return false;
}

struct CandidateTarget {
    uintptr_t ent = 0;
    Vec3 origin{};
    float dist = 0.0f;
    float sim_time = 0.0f;
    float rough_fov = 0.0f;
    int tier = 99; // 0 = Pinning Rescue, 1 = Special, 2 = Tank/Witch, 3 = Common
    bool is_boss_body = false;
    bool is_boomer = false;
    bool has_vel = false;
    const char* label = "";
};

bool run_melee_aimbot(CUserCmd* cmd, uintptr_t lp, const Vec3& eye_pos, const Vec3& ref_view,
                      const std::vector<CandidateTarget>& candidates, bool can_fire,
                      bool user_attack_held, bool* send_packet) noexcept {
    constexpr float kMeleeHitboxReach = 78.0f;
    const CandidateTarget* best = nullptr;
    Vec3 best_pt{};
    Vec3 best_ang{};

    for (const auto& c : candidates) {
        Vec3 pt = {c.origin.x, c.origin.y, c.origin.z + (c.tier == 3 ? 46.0f : 44.0f)};
        Matrix3x4 bones[128];
        int n_bones = 0;
        if (hitbox::build_target_bones(c.ent, c.origin, c.sim_time, g_cfg.aim.force_setup_bones, bones, n_bones)) {
            std::vector<hitbox::HitboxCandidate> pts;
            hitbox::collect_hitbox_points(c.ent, c.origin, eye_pos, bones, n_bones, 2, true, false, 0.5f, pts, false);
            if (!pts.empty()) pt = pts[0].point;
        }
        // Measure true eye-to-hitbox distance (fixes skipping targets standing directly in front where eye->feet > 74u)
        const Vec3 delta = pt - eye_pos;
        const float reach_sq = delta.length_sq();
        if (!delta.is_finite() || reach_sq < 1e-6f ||
            reach_sq > kMeleeHitboxReach * kMeleeHitboxReach) continue;

        const Vec3 ang = clamp_angles(vector_angles(delta));
        if (g_cfg.aim.fov < 179.0f && angle_fov(ref_view, ang) > g_cfg.aim.fov) continue;

        best = &c;
        best_pt = pt;
        best_ang = ang;
        break;
    }

    if (!best) {
        antiaim::on_create_move(cmd, lp, false, send_packet);
        return g_cfg.aa.enabled;
    }

    g_cfg.stats.aim_has_target = true;
    g_cfg.stats.aim_target_x = best_pt.x;
    g_cfg.stats.aim_target_y = best_pt.y;
    g_cfg.stats.aim_target_z = best_pt.z;
    std::snprintf(g_cfg.stats.aim_target_label, sizeof(g_cfg.stats.aim_target_label), "[MELEE] %s", best->label);

    const bool alt_down = (GetAsyncKeyState(VK_XBUTTON2) & 0x8000) != 0;
    bool trigger = false;
    if (g_cfg.aim.use_alt_key) trigger = alt_down;
    else if (g_cfg.aim.auto_fire) trigger = can_fire;
    else if (g_cfg.aim.on_fire_only) trigger = user_attack_held && can_fire;
    else trigger = true;

    if (!trigger) {
        antiaim::on_create_move(cmd, lp, false, send_packet);
        return g_cfg.aa.enabled;
    }

    if (g_cfg.aim.auto_fire && can_fire) {
        cmd->buttons |= kInAttack;
    }
    if ((cmd->buttons & kInAttack) != 0 && can_fire) {
        fx::on_bullet_fired(eye_pos, best_pt, best->ent, false, true);
    }

    cmd->viewangles = best_ang;
    antiaim::on_create_move(cmd, lp, (cmd->buttons & kInAttack) != 0, send_packet);
    return g_cfg.aim.silent;
}

}  // namespace

bool on_create_move(CUserCmd* cmd, bool* send_packet) noexcept {
    g_cfg.stats.aim_has_target = false;
    g_cfg.stats.last_shot_penetrated = false;
    g_cfg.stats.last_pen_count = 0;
    g_cfg.stats.debug_hb_count = 0;

    float tick_interval = 1.0f / 30.0f;
    const uintptr_t lp = g_sdk.get_local_player(tick_interval);
    if (!is_plausible_ptr(lp)) {
        g_cycle.reset();
        return false;
    }

    if (read_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_lifeState) != 0 ||
        read_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_isIncapacitated) != 0) {
        g_cycle.reset();
        return false;
    }

    const uint32_t h_wep = read_mem<uint32_t>(lp + l4d2::netvars::CTerrorPlayer::m_hActiveWeapon);

    // Always finish an in-progress 2-tick Q-Q switch back to the original weapon even if partner is medkit/melee
    if (g_cycle.qq_active) {
        const int32_t cur_idx = static_cast<int32_t>(h_wep & 0xFFFu);
        if (--g_cycle.qq_ticks_left <= 0 || (g_cycle.qq_stage == 2 && cur_idx == g_cycle.qq_return_idx)) {
            g_cycle.qq_active = false;
        } else {
            cmd->weaponselect = g_cycle.qq_return_idx;
            cmd->weaponsubtype = 0;
            cmd->buttons &= ~kInAttack;
            g_cycle.qq_stage = 2;
            antiaim::on_create_move(cmd, lp, false, send_packet);
            return g_cfg.aa.enabled;
        }
    }

    if (!g_cfg.aim.enabled || g_cfg.aim.paused) {
        antiaim::on_create_move(cmd, lp, (cmd->buttons & kInAttack) != 0, send_packet);
        return g_cfg.aa.enabled;
    }

    const uintptr_t wep = g_sdk.resolve_handle(h_wep);
    if (!is_plausible_ptr(wep)) {
        antiaim::on_create_move(cmd, lp, false, send_packet);
        return g_cfg.aa.enabled;
    }

    const std::string& wcls = g_sdk.resolve_class_name(wep);
    std::snprintf(g_cfg.stats.aim_wep_class, sizeof(g_cfg.stats.aim_wep_class), "%s",
                  wcls.empty() ? "<unknown>" : wcls.c_str());
    g_cfg.stats.aim_trace_ok = (g_sdk.engine_trace != nullptr && g_sdk.trace_ray != nullptr);
    if (is_non_combat_weapon(wcls)) {
        antiaim::on_create_move(cmd, lp, false, send_packet);
        return g_cfg.aa.enabled;
    }

    const bool melee = is_melee_weapon(wcls);
    if (melee && !g_cfg.aim.melee_aimbot) {
        antiaim::on_create_move(cmd, lp, (cmd->buttons & kInAttack) != 0, send_packet);
        return g_cfg.aa.enabled;
    }

    // 1. Run non-destructive L4D2 Engine Prediction + UpdateSpread
    const auto pred = prediction::predict_tick(lp, wep, cmd, tick_interval, !melee);
    const Vec3 eye_pos = pred.eye_pos;
    const Vec3 punch = pred.punch.is_finite() ? pred.punch : Vec3{};
    const float server_time = std::isfinite(pred.server_time) ? pred.server_time : g_sdk.get_curtime();
    const bool valid_eye = eye_pos.is_finite();
    g_cfg.stats.prediction_ok = pred.valid && valid_eye;
    if (!valid_eye) {
        antiaim::on_create_move(cmd, lp, false, send_packet);
        return g_cfg.aa.enabled;
    }

    const uint32_t pred_seed = pred.pred_seed;
    g_cfg.stats.weapon_spread_deg = melee ? 0.0f : read_mem<float>(wep + l4d2_ext::kWeaponSpreadOffset);
    g_cfg.stats.predicted_spread_deg = (pred.spread_deg >= 0.0f) ? pred.spread_deg : g_cfg.stats.weapon_spread_deg;

    const auto ballistics = melee
        ? spread::WeaponBallistics{}
        : spread::query_weapon_ballistics(wep, g_cfg.stats.predicted_spread_deg);
    g_cfg.stats.weapon_pellets = ballistics.pellets;

    const int32_t clip1 = melee ? 1 : read_mem<int32_t>(wep + l4d2::netvars::CTerrorGun::m_iClip1);
    const uint8_t in_reload = melee ? 0 : read_mem<uint8_t>(wep + l4d2::netvars::CTerrorGun::m_bInReload);
    const bool reloads_singly = !melee && (read_mem<uint8_t>(wep + l4d2_ext::kWeaponReloadsSinglyOffset) != 0);
    const float next_atk = read_mem<float>(wep + l4d2::netvars::CTerrorGun::m_flNextPrimaryAttack);
    const float lp_next_atk = read_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_flNextAttack);

    // Run 100% server-legal Instant Reload / Reload-Finish Q-Q / Fast-Melee & Bolt-Sniper Q-Q state machine
    if (step_fast_cycle(cmd, lp, h_wep, wep, wcls, melee, reloads_singly,
                        clip1, in_reload, next_atk, lp_next_atk, server_time)) {
        antiaim::on_create_move(cmd, lp, false, send_packet);
        return g_cfg.aa.enabled;
    }

    // Verified from client.dll 0x10311D20 (CTerrorWeapon::ItemBusyFrame):
    // Shotguns (m_bReloadsSingly) can interrupt reload immediately on IN_ATTACK once clip1 > 0 and curtime >= [wep+0xA78]
    const float next_reload_cancel = reloads_singly
        ? read_mem<float>(wep + l4d2_ext::kWeaponNextReloadCancelOffset)
        : 0.0f;
    const bool shotgun_can_interrupt =
        g_cfg.aim.shotgun_interrupt_reload && reloads_singly && (in_reload != 0) &&
        (clip1 > 0) && (server_time + 1e-4f >= next_reload_cancel);

    const bool in_speed_extra = speed::is_in_extra_tick();
    const bool semi_pistol = !melee && is_semi_auto_pistol(wcls);

    bool can_fire = (clip1 > 0) && (
        ((in_reload == 0) && (server_time + 1e-4f >= next_atk) && (server_time + 1e-4f >= lp_next_atk)) ||
        shotgun_can_interrupt
    );
    // During accelerated multi-tick speedhack frames, pulse semi-auto pistols on even ticks for rising-edge firing
    if (in_speed_extra && semi_pistol && (speed::step_index() & 1) != 0) {
        can_fire = false;
    }

    const bool user_attack_held = (cmd->buttons & kInAttack) != 0;
    if (!melee && g_cfg.aim.auto_pistol && semi_pistol && user_attack_held && !can_fire) {
        cmd->buttons &= ~kInAttack;
    }

    const Vec3 ref_view = clamp_angles({cmd->viewangles.x + punch.x, cmd->viewangles.y + punch.y, 0.0f});

    // 2. Gather and coarsely pre-sort candidate targets (keeps CPU fast even in 100+ horde waves)
    const uintptr_t cs_raw = read_mem<uintptr_t>(g_sdk.eng_base + l4d2::rvas::dwClientStateSlot0Ptr);
    if (!is_plausible_ptr(cs_raw)) return false;
    const uintptr_t cs = cs_raw + l4d2::engine_offsets::ClientState_Add;
    const int32_t local_idx = read_mem<int32_t>(cs + l4d2::engine_offsets::ClientState_PlayerSlot) + 1;

    int32_t highest_idx = read_mem<int32_t>(
        g_sdk.cli_base + l4d2::rvas::dwEntityListIface + l4d2::engine_offsets::EntityList_HighestIdx);
    highest_idx = std::clamp(highest_idx, 1, 4095);
    const auto* ent_arr = reinterpret_cast<const CEntInfo32*>(g_sdk.cli_base + l4d2::rvas::dwEntPtrArray);

    const float max_range = melee ? 130.0f : std::min(g_cfg.aim.max_dist, ballistics.range);
    std::vector<CandidateTarget> candidates;
    candidates.reserve(48);

    for (int idx = 1; idx <= highest_idx; ++idx) {
        if (idx == local_idx) continue;
        const uintptr_t ent = static_cast<uintptr_t>(ent_arr[idx].m_pEntity);
        if (ent == lp || !is_plausible_ptr(ent)) continue;
        if (read_mem<uint8_t>(ent + l4d2::engine_offsets::Entity_m_bDormant)) continue;

        const std::string& cls = g_sdk.resolve_class_name(ent);
        if (cls.empty()) continue;

        CandidateTarget ct{};
        ct.ent = ent;

        if (cls == "CTerrorPlayer" || cls == "SurvivorBot" ||
            cls == "Smoker" || cls == "Boomer" || cls == "Hunter" ||
            cls == "Spitter" || cls == "Jockey" || cls == "Charger" || cls == "Tank") {
            if (read_mem<uint8_t>(ent + l4d2::netvars::CTerrorPlayer::m_lifeState) != 0) continue;
            if (read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_iHealth) <= 0) continue;
            if (read_mem<uint8_t>(ent + l4d2::netvars::CTerrorPlayer::m_isGhost) != 0) continue;
            if ((cls == "CTerrorPlayer" || cls == "SurvivorBot")) {
                if (read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_iTeamNum) != 3) continue;
            }
            const int32_t zc = read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_zombieClass);
            const bool is_tank = (zc == 8 || cls == "Tank");
            if (is_tank) {
                if (!g_cfg.aim.target_tank) continue;
                ct.tier = 2;
                ct.is_boss_body = true;
            } else {
                if (!g_cfg.aim.target_specials) continue;
                ct.is_boomer = (zc == 2 || cls == "Boomer");
                const bool pinning = g_cfg.aim.rescue_pinned_first && is_pinning_survivor(ent);
                ct.tier = pinning ? 0 : 1;
            }
            ct.has_vel = true;
            ct.label = special_short_name(is_tank ? 8 : zc);
        } else if (cls == "Witch") {
            if (!g_cfg.aim.target_witch) continue;
            if (!g_sdk.is_infected_alive(ent)) continue;
            if (g_cfg.aim.witch_only_enraged &&
                read_mem<float>(ent + l4d2::netvars::Witch::m_rage) < 0.05f) {
                continue;
            }
            ct.tier = 2;
            ct.is_boss_body = true;
            ct.label = "WITCH";
        } else if (cls == "Infected") {
            if (!g_cfg.aim.target_commons) continue;
            if (!g_sdk.is_infected_alive(ent)) continue;
            ct.tier = 3;
            ct.label = "INFECTED";
        } else {
            continue;
        }

        ct.origin = read_mem<Vec3>(ent + l4d2::netvars::CTerrorPlayer::m_vecOrigin);
        if (!ct.origin.is_finite()) continue;
        ct.dist = eye_pos.dist_to(ct.origin);
        if (ct.dist > max_range || ct.dist < 1.0f) continue;

        if (ct.is_boomer && g_cfg.aim.avoid_close_boomer && ct.dist < 135.0f) {
            continue;
        }

        const Vec3 rough_pt{ct.origin.x, ct.origin.y, ct.origin.z + 48.0f};
        ct.rough_fov = angle_fov(ref_view, clamp_angles(vector_angles(rough_pt - eye_pos)));
        // Allow slight margin (+12°) for coarse FOV pruning since head/limbs can be inside FOV
        if (g_cfg.aim.fov < 179.0f && ct.rough_fov > g_cfg.aim.fov + 12.0f) continue;

        ct.sim_time = read_mem<float>(ent + l4d2::netvars::CTerrorPlayer::m_flSimulationTime);
        candidates.push_back(ct);
    }

    std::sort(candidates.begin(), candidates.end(), [](const CandidateTarget& a, const CandidateTarget& b) {
        if (a.tier != b.tier && (a.tier == 0 || b.tier == 0 || g_cfg.aim.prioritize_specials)) {
            return a.tier < b.tier;
        }
        // Threat-aware sorting: very close commons (<160u) jump ahead of far-away commons
        if (g_cfg.aim.priority_mode == 1) {
            return a.dist < b.dist;
        }
        return a.rough_fov < b.rough_fov;
    });

    if (melee) {
        return run_melee_aimbot(cmd, lp, eye_pos, ref_view, candidates, can_fire, user_attack_held, send_packet);
    }

    // 3. Detailed Hitbox Multipoint + Autowall evaluation on top candidates
    const auto pen_profile = hitbox::get_weapon_pen_profile(wcls);
    const int max_eval = std::min(static_cast<int>(candidates.size()), 14);
    std::vector<hitbox::HitboxCandidate> hb_points;
    hb_points.reserve(28);

    bool found = false;
    CandidateTarget best_ct{};
    Vec3 best_pt{};
    Vec3 best_ang{};
    float best_hb_radius = 6.0f;
    int best_hitgroup = 0;
    hitbox::ShotEval best_eval{};

    for (int i = 0; i < max_eval; ++i) {
        const auto& c = candidates[i];
        Matrix3x4 bones[128];
        int n_bones = 0;
        const bool want_debug = g_cfg.dbg.show_hitboxes && !found && (i == 0);

        hb_points.clear();
        if (hitbox::build_target_bones(c.ent, c.origin, c.sim_time, g_cfg.aim.force_setup_bones, bones, n_bones)) {
            hitbox::collect_hitbox_points(
                c.ent, c.origin, eye_pos, bones, n_bones,
                g_cfg.aim.hitbox_mode, c.is_boss_body,
                g_cfg.aim.multipoint && (c.tier <= 2 || c.dist < 500.0f),
                g_cfg.aim.multipoint_scale,
                hb_points, want_debug);
        }

        if (hb_points.empty()) {
            const Vec3 mx = read_mem<Vec3>(c.ent + l4d2::netvars::CTerrorPlayer::m_vecMaxs);
            const float h = (mx.z > 10.0f) ? mx.z * 0.78f : 52.0f;
            const Vec3 fallback{c.origin.x, c.origin.y, c.origin.z + h};
            hb_points.push_back({fallback, fallback, 7.0f, 1, 0, false});
        }

        // Only apply legacy manual velocity lead if lagcomp_align is disabled
        Vec3 vel_lead{};
        if (!g_cfg.aim.lagcomp_align && g_cfg.aim.vel_predict && c.has_vel) {
            const Vec3 vel = read_mem<Vec3>(c.ent + l4d2::netvars::CTerrorPlayer::m_vecVelocity_0_);
            if (vel.is_finite()) vel_lead = vel * tick_interval;
        }

        const int max_pts = (c.tier <= 2) ? 10 : 4;
        int checked = 0;
        for (const auto& hp : hb_points) {
            if (++checked > max_pts) break;
            const Vec3 pt = hp.point + vel_lead;
            const Vec3 delta = pt - eye_pos;
            if (!delta.is_finite() || delta.length_sq() < 1e-6f) continue;
            const Vec3 ang = clamp_angles(vector_angles(delta));
            if (g_cfg.aim.fov < 179.0f && angle_fov(ref_view, ang) > g_cfg.aim.fov) continue;

            hitbox::ShotEval eval{};
            if (g_cfg.aim.vis_check || g_cfg.aim.anti_friendly_fire) {
                eval = hitbox::evaluate_shot(lp, c.ent, eye_pos, pt, pen_profile,
                                             g_cfg.aim.vis_check, g_cfg.aim.autowall,
                                             g_cfg.aim.anti_friendly_fire);
                if (!eval.can_hit) continue;
            } else {
                eval.can_hit = true;
            }

            found = true;
            best_ct = c;
            best_pt = pt;
            best_ang = ang;
            best_hb_radius = hp.approx_radius;
            best_hitgroup = hp.hitgroup;
            best_eval = eval;

            if (want_debug) {
                for (int d = 0; d < g_cfg.stats.debug_hb_count; ++d) {
                    auto& box = g_cfg.stats.debug_hbs[d];
                    const Vec3 bc{box.cx, box.cy, box.cz};
                    if (bc.dist_sq(hp.center) < 1.0f) {
                        box.chosen = true;
                        break;
                    }
                }
            }
            break;
        }
        if (found) break;
    }

    if (!found) {
        // Record 3D tracer for manual shots (even without a Ragebot-locked target)
        if (user_attack_held && can_fire && g_cfg.fx.bullet_tracers) {
            Vec3 fwd{}, right{}, up{};
            angle_vectors(cmd->viewangles, fwd, right, up);
            const Vec3 muzzle = eye_pos + right * 4.5f - up * 3.5f + fwd * 8.0f;
            Vec3 end_pt = eye_pos + fwd * std::min(ballistics.range, 2800.0f);
            uintptr_t hit_ent = 0;
            if (g_sdk.engine_trace && g_sdk.trace_ray) {
                Ray_t ray;
                ray.init_ray(eye_pos, end_pt);
                LocalSkipFilter filter(reinterpret_cast<void*>(lp));
                SimpleTraceResult tr;
                g_sdk.trace_ray(g_sdk.engine_trace, ray, kMaskShot, &filter, tr.raw);
                if (tr.fraction() < 1.0f) {
                    end_pt = tr.endpos();
                    hit_ent = tr.hit_entity();
                }
            }
            fx::on_bullet_fired(muzzle, end_pt, hit_ent, false, false);
        }

        // Standalone No-Spread & No-Recoil when manually firing (e.g. shooting walls/props/without locked enemy)
        if (user_attack_held && (clip1 > 0) && (in_reload == 0) &&
            (g_cfg.aim.no_spread || g_cfg.aim.no_recoil)) {
            if (can_fire || g_cfg.aim.silent) {
                const Vec3 desired = cmd->viewangles;
                const bool do_sp = g_cfg.aim.no_spread && (g_cfg.aim.silent || can_fire);
                if (g_cfg.aim.shotgun_cluster && ballistics.pellets > 1 && do_sp) {
                    cmd->viewangles = spread::compensate_shotgun_cluster(
                        pred_seed, ballistics, desired, punch, 1.8f, true, g_cfg.aim.no_recoil);
                } else {
                    cmd->viewangles = spread::compensate_single_shot(
                        pred_seed, ballistics.spread_deg, desired, punch, do_sp, g_cfg.aim.no_recoil);
                }
                antiaim::on_create_move(cmd, lp, can_fire, send_packet);
                return true; // Keep local crosshair completely steady while firing laser-accurate bullets
            }
        }
        antiaim::on_create_move(cmd, lp, user_attack_held && can_fire, send_packet);
        return g_cfg.aa.enabled;
    }

    g_cfg.stats.aim_has_target = true;
    g_cfg.stats.aim_target_x = best_pt.x;
    g_cfg.stats.aim_target_y = best_pt.y;
    g_cfg.stats.aim_target_z = best_pt.z;
    g_cfg.stats.last_shot_penetrated = best_eval.penetrated;
    g_cfg.stats.last_pen_count = best_eval.pen_count;
    std::snprintf(g_cfg.stats.aim_target_label, sizeof(g_cfg.stats.aim_target_label),
                  "%s%s%s",
                  best_ct.tier == 0 ? "[RESCUE] " : "",
                  best_ct.label,
                  best_eval.penetrated ? " [PEN]" : "");

    // 4. Trigger logic
    const bool alt_key_down = (GetAsyncKeyState(VK_XBUTTON2) & 0x8000) != 0;
    bool should_aim = false;
    bool will_fire_now = false;

    if (g_cfg.aim.use_alt_key) {
        should_aim = alt_key_down;
        if (alt_key_down && g_cfg.aim.auto_fire && can_fire) {
            cmd->buttons |= kInAttack;
            will_fire_now = true;
        }
    } else if (g_cfg.aim.auto_fire) {
        if (can_fire) {
            cmd->buttons |= kInAttack;
            should_aim = true;
            will_fire_now = true;
        } else if (semi_pistol) {
            cmd->buttons &= ~kInAttack;
        }
    } else if (g_cfg.aim.on_fire_only) {
        should_aim = user_attack_held && (clip1 > 0) && (in_reload == 0) && can_fire;
        will_fire_now = should_aim;
    } else {
        should_aim = true;
        will_fire_now = user_attack_held && can_fire;
    }

    if (!should_aim) {
        antiaim::on_create_move(cmd, lp, false, send_packet);
        return g_cfg.aa.enabled;
    }

    // 5. Align Source LagComp tick_count to target simulation time + lerp (skip on speedhack extra ticks)
    if (g_cfg.aim.lagcomp_align && !in_speed_extra && will_fire_now && best_ct.sim_time > 0.0f && tick_interval > 0.001f) {
        const float lerp = g_sdk.get_lerp_time();
        const int32_t target_tick = static_cast<int32_t>(std::lround((best_ct.sim_time + lerp) / tick_interval));
        if (std::abs(target_tick - cmd->tick_count) <= 12) {
            cmd->tick_count = target_tick;
        }
    }

    if (will_fire_now) {
        Vec3 fwd{}, right{}, up{};
        angle_vectors(best_ang, fwd, right, up);
        const Vec3 muzzle = eye_pos + right * 4.0f - up * 3.0f + fwd * 6.0f;
        fx::on_bullet_fired(muzzle, best_pt, best_ct.ent, best_hitgroup == 1, false);
    }

    // 6. Exact L4D2 Spread + Shotgun Cluster + Recoil compensation
    Vec3 final_ang = best_ang;
    const bool apply_spread = g_cfg.aim.no_spread && ((cmd->buttons & kInAttack) != 0) && (g_cfg.aim.silent || can_fire);
    if (g_cfg.aim.shotgun_cluster && ballistics.pellets > 1 && apply_spread) {
        const float ang_rad = rad2deg(std::atan2(best_hb_radius, std::max(20.0f, best_ct.dist)));
        final_ang = spread::compensate_shotgun_cluster(
            pred_seed, ballistics, best_ang, punch, ang_rad, true, g_cfg.aim.no_recoil);
    } else {
        final_ang = spread::compensate_single_shot(
            pred_seed, ballistics.spread_deg, best_ang, punch, apply_spread, g_cfg.aim.no_recoil);
    }

    // 7. Apply angles + pSilent packet control (hooks.cpp runs single authoritative movement fix)
    if (g_cfg.aim.silent) {
        cmd->viewangles = final_ang;
        antiaim::on_create_move(cmd, lp, will_fire_now, send_packet);
        return true;
    } else {
        const float sm = std::max(1.0f, g_cfg.aim.smooth);
        const float dp = normalize_deg(final_ang.x - cmd->viewangles.x) / sm;
        const float dy = normalize_deg(final_ang.y - cmd->viewangles.y) / sm;
        cmd->viewangles = clamp_angles({cmd->viewangles.x + dp, cmd->viewangles.y + dy, 0.0f});
        return false;
    }
}

void render_overlay(ImDrawList* dl, const Matrix4x4* vm, float width, float height) {
    if (!g_cfg.stats.in_game) return;

    auto w2s = [&](float wx, float wy, float wz, ImVec2& out) -> bool {
        if (!vm) return false;
        const float w = vm->m[3][0] * wx + vm->m[3][1] * wy + vm->m[3][2] * wz + vm->m[3][3];
        if (w < 0.001f) return false;
        const float x = vm->m[0][0] * wx + vm->m[0][1] * wy + vm->m[0][2] * wz + vm->m[0][3];
        const float y = vm->m[1][0] * wx + vm->m[1][1] * wy + vm->m[1][2] * wz + vm->m[1][3];
        out.x = (width * 0.5f) * (1.0f + x / w);
        out.y = (height * 0.5f) * (1.0f - y / w);
        return true;
    };

    const ImVec2 center(width * 0.5f, height * 0.5f);

    if (g_cfg.aim.enabled && !g_cfg.aim.paused && g_cfg.aim.draw_fov && g_cfg.aim.fov < 80.0f) {
        const float rad = std::tan(deg2rad(g_cfg.aim.fov)) * (width * 0.5f);
        if (rad > 2.0f && rad < width * 1.2f) {
            dl->AddCircle(center, rad, IM_COL32(110, 210, 255, 110), 64, 1.2f);
        }
    }

    // Debug Hitbox spheres projected to screen
    if (g_cfg.dbg.show_hitboxes && vm) {
        for (int i = 0; i < g_cfg.stats.debug_hb_count; ++i) {
            const auto& hb = g_cfg.stats.debug_hbs[i];
            ImVec2 p{};
            if (!w2s(hb.cx, hb.cy, hb.cz, p)) continue;
            ImVec2 p_top{};
            float px_r = 6.0f;
            if (w2s(hb.cx, hb.cy, hb.cz + hb.radius, p_top)) {
                px_r = std::clamp(std::fabs(p.y - p_top.y), 3.0f, 36.0f);
            }
            const ImU32 col = hb.chosen
                ? IM_COL32(55, 255, 120, 235)
                : (hb.hitgroup == 1 ? IM_COL32(255, 95, 95, 190) : IM_COL32(90, 200, 255, 140));
            dl->AddCircle(p, px_r, col, 16, hb.chosen ? 2.0f : 1.1f);
        }
    }

    if (g_cfg.aim.enabled && !g_cfg.aim.paused && g_cfg.stats.aim_has_target && vm) {
        ImVec2 tgt{};
        if (w2s(g_cfg.stats.aim_target_x, g_cfg.stats.aim_target_y, g_cfg.stats.aim_target_z, tgt)) {
            const ImU32 col = g_cfg.stats.last_shot_penetrated
                ? IM_COL32(255, 190, 50, 220)
                : IM_COL32(255, 70, 95, 215);
            if (g_cfg.aim.draw_target_line) {
                dl->AddLine(center, tgt, col, 1.3f);
            }
            if (g_cfg.dbg.show_aim_point) {
                dl->AddCircle(tgt, 5.0f, col, 16, 1.8f);
                dl->AddCircleFilled(tgt, 2.2f, IM_COL32(255, 255, 255, 240));
                if (g_cfg.stats.last_shot_penetrated) {
                    char pbuf[32]{};
                    std::snprintf(pbuf, sizeof(pbuf), "PEN x%d", g_cfg.stats.last_pen_count);
                    dl->AddText(ImVec2(tgt.x + 8.0f, tgt.y - 7.0f), IM_COL32(255, 210, 60, 240), pbuf);
                }
            }
        }
    }

    // Anti-Aim real-yaw compass around crosshair
    if (g_cfg.aa.enabled && g_cfg.dbg.show_aa_indicator) {
        const float rad = deg2rad(g_cfg.stats.aa_real_yaw);
        const float r_in = 14.0f, r_out = 26.0f;
        const ImVec2 a(center.x + std::cos(rad) * r_in, center.y - std::sin(rad) * r_in);
        const ImVec2 b(center.x + std::cos(rad) * r_out, center.y - std::sin(rad) * r_out);
        dl->AddLine(a, b, IM_COL32(70, 235, 255, 220), 2.2f);
        dl->AddCircleFilled(b, 2.5f, IM_COL32(70, 235, 255, 240));
    }
}

}  // namespace suite::aimbot
