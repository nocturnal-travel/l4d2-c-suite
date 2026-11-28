#include "antiaim.hpp"

#include <algorithm>
#include <cmath>

#include "../../l4d2_sdk_offsets.hpp"
#include "../core/config.hpp"
#include "../core/sdk.hpp"
#include "speed.hpp"

namespace suite::antiaim {
namespace {

float g_spin_yaw = 0.0f;
bool g_jitter_flip = false;
int g_choked = 0;

}  // namespace

void fix_movement(CUserCmd* cmd, float orig_yaw_deg, float orig_fwd, float orig_side) noexcept {
    if (!cmd) return;
    if (std::fabs(orig_fwd) < 1e-3f && std::fabs(orig_side) < 1e-3f) return;

    // Exact world wishdir preservation with uniform scaling (prevents diagonal clamp angle distortion!)
    const float delta = deg2rad(orig_yaw_deg - cmd->viewangles.y);
    const float c = std::cos(delta);
    const float s = std::sin(delta);
    float new_fwd  =  orig_fwd * c + orig_side * s;
    float new_side = -orig_fwd * s + orig_side * c;

    const float max_abs = std::max(std::fabs(new_fwd), std::fabs(new_side));
    if (max_abs > 450.0f) {
        const float scale = 450.0f / max_abs;
        new_fwd *= scale;
        new_side *= scale;
    }
    cmd->forwardmove = new_fwd;
    cmd->sidemove    = new_side;

    // Keep movement button bits synchronized with rotated forwardmove/sidemove for Source GameMovement
    constexpr int32_t kMoveBits = (1 << 3) | (1 << 4) | (1 << 9) | (1 << 10); // IN_FORWARD|BACK|MOVELEFT|MOVERIGHT
    cmd->buttons &= ~kMoveBits;
    if (new_fwd > 1.0f)  cmd->buttons |= (1 << 3);  // IN_FORWARD
    if (new_fwd < -1.0f) cmd->buttons |= (1 << 4);  // IN_BACK
    if (new_side < -1.0f) cmd->buttons |= (1 << 9); // IN_MOVELEFT
    if (new_side > 1.0f)  cmd->buttons |= (1 << 10);// IN_MOVERIGHT
}

void on_create_move(CUserCmd* cmd, uintptr_t lp, bool is_firing_tick, bool* send_packet) noexcept {
    // Yield packet & angle authority during speedhack multi-tick batches to prevent choke overflow
    if (speed::should_suppress_fakelag_aa()) {
        g_choked = 0;
        g_cfg.stats.psilent_active = false;
        g_cfg.stats.choked_ticks = 0;
        g_cfg.stats.aa_real_yaw = cmd->viewangles.y;
        g_cfg.stats.aa_real_pitch = cmd->viewangles.x;
        return;
    }

    g_cfg.stats.psilent_active = (send_packet != nullptr && g_cfg.aim.psilent);

    // Handle pSilent packet choking on the firing tick
    if (is_firing_tick) {
        if (send_packet && g_cfg.aim.psilent && g_choked < 1) {
            *send_packet = false;
            ++g_choked;
        } else if (send_packet) {
            *send_packet = true;
            g_choked = 0;
        }
        g_cfg.stats.choked_ticks = g_choked;
        g_cfg.stats.aa_real_yaw = cmd->viewangles.y;
        g_cfg.stats.aa_real_pitch = cmd->viewangles.x;
        return;
    }

    // Release choked packet immediately after a pSilent shot or fakelag budget
    const int max_choke = std::clamp(g_cfg.aa.fakelag_choke, 0, 6);
    if (send_packet) {
        if (g_cfg.aa.enabled && max_choke > 0 && g_choked < max_choke) {
            *send_packet = false;
            ++g_choked;
        } else {
            *send_packet = true;
            g_choked = 0;
        }
    }
    g_cfg.stats.choked_ticks = g_choked;

    if (!g_cfg.aa.enabled || !is_plausible_ptr(lp)) {
        g_cfg.stats.aa_real_yaw = cmd->viewangles.y;
        g_cfg.stats.aa_real_pitch = cmd->viewangles.x;
        return;
    }

    // Never interfere with ladders, noclip, observer, +use, or manual shove/throw
    const uint8_t move_type = read_mem<uint8_t>(lp + kEntityM_MoveType);
    if (move_type == kMoveTypeLadder || move_type == kMoveTypeNoclip || move_type == kMoveTypeObserver) {
        return;
    }
    if ((cmd->buttons & (kInUse | kInAttack | kInAttack2)) != 0) {
        return;
    }

    // Do not spin while holding throwables / medkits / pills
    const uint32_t h_wep = read_mem<uint32_t>(lp + l4d2::netvars::CTerrorPlayer::m_hActiveWeapon);
    const uintptr_t wep = g_sdk.resolve_handle(h_wep);
    if (is_plausible_ptr(wep)) {
        const std::string& wcls = g_sdk.resolve_class_name(wep);
        if (wcls == "CMolotov" || wcls == "CPipeBomb" || wcls == "CItem_VomitJar" ||
            wcls == "CFirstAidKit" || wcls == "CPainPills" || wcls == "CItem_Adrenaline" ||
            wcls == "CItemDefibrillator") {
            return;
        }
    }

    const float orig_yaw = cmd->viewangles.y;

    Vec3 aa_ang = cmd->viewangles;
    switch (g_cfg.aa.pitch_mode) {
        case 1: aa_ang.x = 89.0f; break;   // Classic Spinbot Down
        case 2: aa_ang.x = -89.0f; break;  // Up
        case 3: aa_ang.x = 0.0f; break;    // Zero
        default: break;
    }

    g_jitter_flip = !g_jitter_flip;
    switch (g_cfg.aa.yaw_mode) {
        case 1: // High-speed Spinbot
            g_spin_yaw = normalize_deg(g_spin_yaw + g_cfg.aa.spin_speed);
            aa_ang.y = g_spin_yaw;
            break;
        case 2: // Fast Jitter
            aa_ang.y = normalize_deg(orig_yaw + (g_jitter_flip ? g_cfg.aa.jitter_range : -g_cfg.aa.jitter_range));
            break;
        case 3: // Backward + Jitter
            aa_ang.y = normalize_deg(orig_yaw + 180.0f + (g_jitter_flip ? g_cfg.aa.jitter_range * 0.5f : -g_cfg.aa.jitter_range * 0.5f));
            break;
        default:
            break;
    }

    cmd->viewangles = clamp_angles(aa_ang);
    // Movement rotation is applied once authoritatively in hooks.cpp from clean camera yaw

    g_cfg.stats.aa_real_yaw = cmd->viewangles.y;
    g_cfg.stats.aa_real_pitch = cmd->viewangles.x;
}

void update_thirdperson(bool in_game) noexcept {
    if (!g_sdk.input_ptr || !g_sdk.cam_is_thirdperson || !g_sdk.cam_to_thirdperson || !g_sdk.cam_to_firstperson) {
        return;
    }
    const bool want = in_game && g_cfg.aa.thirdperson;
    const bool is_tp = (g_sdk.cam_is_thirdperson(g_sdk.input_ptr, -1) != 0);
    if (want && !is_tp) {
        g_sdk.cam_to_thirdperson(g_sdk.input_ptr);
    } else if (!want && is_tp) {
        g_sdk.cam_to_firstperson(g_sdk.input_ptr);
    }
}

}  // namespace suite::antiaim
