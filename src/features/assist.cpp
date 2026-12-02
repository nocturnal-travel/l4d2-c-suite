#include "assist.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#include "../../l4d2_sdk_offsets.hpp"
#include "../core/config.hpp"
#include "../core/sdk.hpp"
#include "speed.hpp"

namespace suite::assist {
namespace {

struct AssistState {
    bool latch_revive = false;
    bool latch_heal = false;
    int32_t latch_heal_button = 0;
    float latch_heal_arm_until = 0.0f;

    bool prev_action_active = false;
    bool prev_holding_heal_item = false;

    int32_t swap_target_idx = 0;
    int swap_ticks_left = 0;

    int revive_pulse_ticks = 0;
    float suppress_auto_revive_until = 0.0f;

    void reset() noexcept {
        latch_revive = false;
        latch_heal = false;
        latch_heal_button = 0;
        latch_heal_arm_until = 0.0f;
        prev_action_active = false;
        prev_holding_heal_item = false;
        swap_target_idx = 0;
        swap_ticks_left = 0;
        revive_pulse_ticks = 0;
        suppress_auto_revive_until = 0.0f;
    }
};

AssistState g_st{};

constexpr bool is_valid_handle(uint32_t h) noexcept {
    return h != 0u && h != 0xFFFFFFFFu;
}

bool is_healing_or_deploy_item(const std::string& cls) noexcept {
    return cls == "CFirstAidKit" || cls == "CItemDefibrillator" ||
           cls == "CPainPills" || cls == "CItem_Adrenaline" ||
           cls == "CItemUpgradePackIncendiary" || cls == "CItemUpgradePackExplosive";
}

bool is_non_combat_item(const std::string& cls) noexcept {
    return is_healing_or_deploy_item(cls) ||
           cls == "CMolotov" || cls == "CPipeBomb" || cls == "CItem_VomitJar" ||
           cls == "CGasCan" || cls == "CPropaneTank" || cls == "COxygenTank" ||
           cls == "CFireworkCrate" || cls == "CColaBottles" || cls == "CGnome";
}

bool is_secondary_weapon(const std::string& cls) noexcept {
    return cls == "CPistol" || cls == "CMagnumPistol" ||
           cls == "CTerrorMeleeWeapon" || cls == "CChainsaw";
}

int32_t find_best_combat_weapon(uintptr_t lp, int32_t active_idx) noexcept {
    int32_t best_primary = 0;
    int32_t best_secondary = 0;

    for (int i = 0; i < 48; ++i) {
        const uint32_t h = read_mem<uint32_t>(lp + l4d2::netvars::CTerrorPlayer::m_hMyWeapons + i * 4);
        if (!is_valid_handle(h)) continue;
        const int32_t idx = static_cast<int32_t>(h & 0xFFFu);
        if (idx <= 0 || idx == active_idx) continue;
        const uintptr_t w = g_sdk.resolve_handle(h);
        if (!is_plausible_ptr(w)) continue;
        const std::string& cls = g_sdk.resolve_class_name(w);
        if (cls.empty() || is_non_combat_item(cls)) continue;

        if (!is_secondary_weapon(cls)) {
            best_primary = idx;
            break;
        }
        if (best_secondary == 0) {
            best_secondary = idx;
        }
    }
    return best_primary != 0 ? best_primary : best_secondary;
}

bool find_best_revive_target(uintptr_t lp, const Vec3& lp_origin, const Vec3& eye_pos,
                             Vec3& out_aim_pt) noexcept {
    const uintptr_t cs_raw = read_mem<uintptr_t>(g_sdk.eng_base + l4d2::rvas::dwClientStateSlot0Ptr);
    if (!is_plausible_ptr(cs_raw)) return false;
    const uintptr_t cs = cs_raw + l4d2::engine_offsets::ClientState_Add;
    const int32_t local_idx = read_mem<int32_t>(cs + l4d2::engine_offsets::ClientState_PlayerSlot) + 1;

    int32_t highest_idx = read_mem<int32_t>(
        g_sdk.cli_base + l4d2::rvas::dwEntityListIface + l4d2::engine_offsets::EntityList_HighestIdx);
    highest_idx = std::clamp(highest_idx, 1, 4095);
    const auto* ent_arr = reinterpret_cast<const CEntInfo32*>(g_sdk.cli_base + l4d2::rvas::dwEntPtrArray);

    constexpr float kMaxOriginDist = 94.0f;
    constexpr float kMaxEyeDist = 108.0f;

    float best_dist = 1e9f;
    bool found = false;

    for (int idx = 1; idx <= highest_idx; ++idx) {
        if (idx == local_idx) continue;
        const uintptr_t ent = static_cast<uintptr_t>(ent_arr[idx].m_pEntity);
        if (ent == lp || !is_plausible_ptr(ent)) continue;
        if (read_mem<uint8_t>(ent + l4d2::engine_offsets::Entity_m_bDormant)) continue;

        const std::string& cls = g_sdk.resolve_class_name(ent);
        if (cls != "CTerrorPlayer" && cls != "SurvivorBot") continue;
        if (read_mem<uint8_t>(ent + l4d2::netvars::CTerrorPlayer::m_lifeState) != 0) continue;
        if (read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_iTeamNum) != 2) continue;

        const bool incap = read_mem<uint8_t>(ent + l4d2::netvars::CTerrorPlayer::m_isIncapacitated) != 0;
        const bool ledge = read_mem<uint8_t>(ent + l4d2::netvars::CTerrorPlayer::m_isHangingFromLedge) != 0;
        if (!incap && !ledge) continue;

        // Skip teammate already being revived by another survivor
        const uint32_t rev_owner_h = read_mem<uint32_t>(ent + l4d2::netvars::CTerrorPlayer::m_reviveOwner);
        if (is_valid_handle(rev_owner_h)) {
            const uintptr_t owner = g_sdk.resolve_handle(rev_owner_h);
            if (is_plausible_ptr(owner) && owner != lp) continue;
        }

        const Vec3 org = read_mem<Vec3>(ent + l4d2::netvars::CTerrorPlayer::m_vecOrigin);
        if (!org.is_finite()) continue;

        const Vec3 aim_pt{org.x, org.y, org.z + (ledge ? 36.0f : 18.0f)};
        const float d_org = lp_origin.dist_to(org);
        const float d_eye = eye_pos.dist_to(aim_pt);
        if (std::min(d_org, d_eye) > kMaxOriginDist || d_eye > kMaxEyeDist) continue;

        if (d_eye < best_dist) {
            best_dist = d_eye;
            out_aim_pt = aim_pt;
            found = true;
        }
    }
    return found;
}

}  // namespace

void reset() noexcept {
    g_st.reset();
}

Result on_create_move(CUserCmd* cmd) noexcept {
    if (!cmd) return Result::None;
    if (!g_cfg.move.auto_revive && !g_cfg.move.use_heal_latch && !g_cfg.move.finish_weapon_swap) {
        g_st.reset();
        return Result::None;
    }

    float tick_interval = 1.0f / 30.0f;
    const uintptr_t lp = g_sdk.get_local_player(tick_interval);
    if (!is_plausible_ptr(lp)) {
        g_st.reset();
        return Result::None;
    }

    const uint8_t life_state = read_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_lifeState);
    const uint8_t incap = read_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_isIncapacitated);
    const uint8_t ledge = read_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_isHangingFromLedge);
    const uint8_t move_type = read_mem<uint8_t>(lp + kEntityM_MoveType);
    if (life_state != 0 || incap != 0 || ledge != 0 ||
        move_type == kMoveTypeObserver || move_type == kMoveTypeLadder || move_type == kMoveTypeNoclip) {
        g_st.reset();
        return Result::None;
    }

    const float curtime = g_sdk.get_curtime();
    const uint32_t h_wep = read_mem<uint32_t>(lp + l4d2::netvars::CTerrorPlayer::m_hActiveWeapon);
    const int32_t active_wep_idx = is_valid_handle(h_wep) ? static_cast<int32_t>(h_wep & 0xFFFu) : 0;
    const uintptr_t wep = g_sdk.resolve_handle(h_wep);
    static const std::string kEmptyCls;
    const std::string& wcls = is_plausible_ptr(wep) ? g_sdk.resolve_class_name(wep) : kEmptyCls;
    const bool holding_heal_item = !wcls.empty() && is_healing_or_deploy_item(wcls);

    const uint32_t rev_tgt_h = read_mem<uint32_t>(lp + l4d2::netvars::CTerrorPlayer::m_reviveTarget);
    const bool has_revive_target = is_valid_handle(rev_tgt_h) && is_plausible_ptr(g_sdk.resolve_handle(rev_tgt_h));

    const uint32_t use_tgt_h = read_mem<uint32_t>(lp + l4d2::netvars::CTerrorPlayer::m_useActionTarget);
    const int32_t cur_use_act = read_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_iCurrentUseAction);
    const float prog_dur = read_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_flProgressBarDuration);
    const float prog_start = read_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_flProgressBarStartTime);
    const bool prog_running = std::isfinite(prog_dur) && std::isfinite(prog_start) &&
                              prog_dur > 0.05f && curtime >= prog_start - 0.10f &&
                              curtime < prog_start + prog_dur + 0.12f;
    const bool has_use_action = (cur_use_act != 0) || is_valid_handle(use_tgt_h) || prog_running;
    const bool action_active = has_revive_target || has_use_action;

    // 1. Zero-tick finish weapon swap: the exact tick a revive/heal action finishes, swap back to combat weapon
    if (g_cfg.move.finish_weapon_swap && !speed::is_in_extra_tick()) {
        const bool just_finished = g_st.prev_action_active && !action_active;
        if (just_finished && (wcls.empty() || is_non_combat_item(wcls) || g_st.prev_holding_heal_item)) {
            if (wcls.empty() || is_non_combat_item(wcls)) {
                const int32_t best = find_best_combat_weapon(lp, active_wep_idx);
                if (best > 0) {
                    g_st.swap_target_idx = best;
                    g_st.swap_ticks_left = 4;
                }
            }
        }

        if (g_st.swap_ticks_left > 0) {
            if (cmd->weaponselect != 0 || active_wep_idx == g_st.swap_target_idx) {
                g_st.swap_ticks_left = 0;
            } else {
                cmd->weaponselect = g_st.swap_target_idx;
                cmd->weaponsubtype = 0;
                --g_st.swap_ticks_left;
            }
        }
    } else if (!g_cfg.move.finish_weapon_swap) {
        g_st.swap_ticks_left = 0;
    }

    g_st.prev_action_active = action_active;
    g_st.prev_holding_heal_item = holding_heal_item;

    // 2. Respect explicit user cancellation (Jump / Shove / Weapon Switch)
    const bool user_jump = (cmd->buttons & kInJump) != 0;
    const bool user_atk1 = (cmd->buttons & kInAttack) != 0;
    const bool user_atk2 = (cmd->buttons & kInAttack2) != 0;
    const bool user_switch = (cmd->weaponselect != 0);

    if (g_st.latch_revive && (user_jump || user_atk2 || user_switch)) {
        g_st.latch_revive = false;
        g_st.revive_pulse_ticks = 0;
        g_st.suppress_auto_revive_until = curtime + 0.85f;
        cmd->buttons &= ~kInUse;
        return Result::None;
    }
    if (g_st.latch_heal) {
        const bool opp_btn = (g_st.latch_heal_button == kInAttack) ? user_atk2 : user_atk1;
        if (user_jump || user_switch || opp_btn) {
            g_st.latch_heal = false;
            g_st.latch_heal_button = 0;
            return Result::None;
        }
    }

    // 3. Use / Heal Latch: auto-hold IN_USE (revive) or IN_ATTACK/IN_ATTACK2 (heal/defib) until server finishes
    if (g_cfg.move.use_heal_latch) {
        if (has_revive_target) {
            g_st.latch_revive = true;
            g_st.revive_pulse_ticks = 0;
            cmd->buttons |= kInUse;
            cmd->buttons &= ~kInAttack;
            return Result::HoldingAction;
        }
        g_st.latch_revive = false;

        if (holding_heal_item) {
            if (user_atk1) {
                g_st.latch_heal_button = kInAttack;
                g_st.latch_heal_arm_until = curtime + 0.35f;
            } else if (user_atk2) {
                g_st.latch_heal_button = kInAttack2;
                g_st.latch_heal_arm_until = curtime + 0.35f;
            }

            if (has_use_action && g_st.latch_heal_button != 0) {
                g_st.latch_heal = true;
                cmd->buttons |= g_st.latch_heal_button;
                return Result::HoldingAction;
            }
            if (!has_use_action && g_st.latch_heal_button != 0 && curtime < g_st.latch_heal_arm_until) {
                cmd->buttons |= g_st.latch_heal_button;
                return Result::HoldingAction;
            }
            if (!has_use_action && !user_atk1 && !user_atk2) {
                g_st.latch_heal = false;
                g_st.latch_heal_button = 0;
                g_st.latch_heal_arm_until = 0.0f;
            }
        } else {
            g_st.latch_heal = false;
            g_st.latch_heal_button = 0;
            g_st.latch_heal_arm_until = 0.0f;
        }
    } else {
        g_st.latch_revive = false;
        g_st.latch_heal = false;
        g_st.latch_heal_button = 0;
    }

    // 4. Silent 360° Max-Radius Auto-Revive (no camera snap; works at legal edge of server +use sphere)
    if (g_cfg.move.auto_revive && !action_active && !speed::is_in_extra_tick() &&
        curtime >= g_st.suppress_auto_revive_until &&
        !user_atk1 && !user_atk2 && !user_jump && !user_switch) {
        const Vec3 lp_org = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecOrigin);
        const Vec3 voff = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecViewOffset_0_);
        const Vec3 eye_pos = lp_org + voff;
        Vec3 aim_pt{};
        if (lp_org.is_finite() && eye_pos.is_finite() &&
            find_best_revive_target(lp, lp_org, eye_pos, aim_pt)) {
            const Vec3 delta = aim_pt - eye_pos;
            if (delta.is_finite() && delta.length_sq() > 1e-4f) {
                cmd->viewangles = clamp_angles(vector_angles(delta));
                // Re-pulse rising edge every 6 ticks if server didn't latch on first frame (e.g. obstacle edge)
                if ((g_st.revive_pulse_ticks % 6) != 5) {
                    cmd->buttons |= kInUse;
                } else {
                    cmd->buttons &= ~kInUse;
                }
                ++g_st.revive_pulse_ticks;
                return Result::SilentUse;
            }
        }
    }

    g_st.revive_pulse_ticks = 0;
    return Result::None;
}

}  // namespace suite::assist
