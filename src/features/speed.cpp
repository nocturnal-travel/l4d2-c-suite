#include "speed.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>

#include "../../l4d2_sdk_offsets.hpp"
#include "../core/config.hpp"
#include "../core/sdk.hpp"

namespace suite::speed {
namespace {

float g_frac_accum = 0.0f;
bool g_speed_active = false;
bool g_in_speed_batch = false;
bool g_in_extra_tick = false;
int g_step_idx = 0;
bool g_flush_now = true;

uintptr_t get_alive_local_player() noexcept {
    if (!g_sdk.is_in_game()) return 0;
    float tick_interval = 1.0f / 30.0f;
    const uintptr_t lp = g_sdk.get_local_player(tick_interval);
    if (!is_plausible_ptr(lp)) return 0;

    const uint8_t life_state = read_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_lifeState);
    const uint8_t incap = read_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_isIncapacitated);
    const uint8_t move_type = read_mem<uint8_t>(lp + kEntityM_MoveType);
    if (life_state != 0 || incap != 0 || move_type == kMoveTypeObserver) {
        return 0;
    }
    return lp;
}

// Clears CClientState::m_flNextCmdTime (verified engine.dll + 0x7D1EA: fld qword ptr [esi+0x70])
// so CL_Move never throttles CL_SendMove() when dispatching multi-command batches.
void clear_next_cmd_time_throttle() noexcept {
    const uintptr_t cs_raw = read_mem<uintptr_t>(g_sdk.eng_base + l4d2::rvas::dwClientStateSlot0Ptr);
    if (!is_plausible_ptr(cs_raw)) return;
    const uintptr_t cs = cs_raw + l4d2::engine_offsets::ClientState_Add;
    write_mem<double>(cs + l4d2_ext::kClientStateNextCmdTime, 0.0);
}

}  // namespace

void reset() noexcept {
    g_frac_accum = 0.0f;
    g_speed_active = false;
    g_in_speed_batch = false;
    g_in_extra_tick = false;
    g_step_idx = 0;
    g_flush_now = true;
    g_cfg.stats.speedhack_active = false;
    g_cfg.stats.airstuck_active = false;
    g_cfg.stats.active_speed_factor = 1.0f;
}

void on_cl_move(ClMoveFn orig_cl_move, float accumulated_extra_samples, bool bFinalTick) noexcept {
    if (!orig_cl_move) return;

    if (g_cfg.unload_requested.load(std::memory_order_relaxed)) {
        reset();
        orig_cl_move(accumulated_extra_samples, bFinalTick);
        return;
    }

    // Re-entrancy guard for extra speed ticks
    if (g_in_speed_batch) {
        orig_cl_move(accumulated_extra_samples, bFinalTick);
        return;
    }

    const uintptr_t lp = get_alive_local_player();
    if (!lp) {
        reset();
        orig_cl_move(accumulated_extra_samples, bFinalTick);
        return;
    }

    const bool input_active = (GetForegroundWindow() == g_sdk.game_hwnd) && !g_cfg.ui.menu_open;

    // 1. AirStuck: freeze mid-air by skipping CL_Move while hotkey is held
    if (g_cfg.move.airstuck_enabled && input_active) {
        const int as_vk = resolve_hotkey_vk(g_cfg.move.airstuck_key);
        const bool as_down = (GetAsyncKeyState(as_vk) & 0x8000) != 0;
        const bool airborne = (read_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_fFlags) & kFlOnGround) == 0;
        if (as_down && (!g_cfg.move.airstuck_air_only || airborne)) {
            g_cfg.stats.airstuck_active = true;
            g_cfg.stats.speedhack_active = false;
            g_cfg.stats.active_speed_factor = 0.0f;
            g_speed_active = false;
            g_frac_accum = 0.0f;
            return;
        }
    }
    g_cfg.stats.airstuck_active = false;

    // 2. Movement Speedhack (1.05x .. 8.00x via CL_Move extra commands + m_flNextCmdTime clear)
    bool want_speed = false;
    if (g_cfg.move.speedhack_enabled) {
        if (g_cfg.move.speedhack_always_on) {
            want_speed = true;
        } else if (input_active) {
            const int spd_vk = resolve_hotkey_vk(g_cfg.move.speedhack_key);
            want_speed = (GetAsyncKeyState(spd_vk) & 0x8000) != 0;
        }
    }
    const float factor = want_speed ? std::clamp(g_cfg.move.speedhack_factor, 1.05f, 8.00f) : 1.0f;

    if (factor <= 1.005f) {
        g_speed_active = false;
        g_frac_accum = 0.0f;
        g_cfg.stats.speedhack_active = false;
        g_cfg.stats.active_speed_factor = 1.0f;
        orig_cl_move(accumulated_extra_samples, bFinalTick);
        return;
    }

    const int extra = compute_extra_ticks(factor, g_frac_accum, l4d2_ext::kMaxCommandsPerApple - 1);

    g_speed_active = true;
    g_cfg.stats.speedhack_active = true;
    g_cfg.stats.active_speed_factor = factor;

    if (extra <= 0) {
        orig_cl_move(accumulated_extra_samples, bFinalTick);
        return;
    }

    // Clear client cmdrate throttle before dispatching the accelerated command batch
    clear_next_cmd_time_throttle();

    g_in_speed_batch = true;

    // Run extra ticks first (choked into the same CLC_Move batch via bFinalTick=false)
    for (int i = 0; i < extra; ++i) {
        if (g_cfg.unload_requested.load(std::memory_order_relaxed)) {
            break;
        }
        g_in_extra_tick = true;
        g_step_idx = i;
        g_flush_now = false;
        orig_cl_move(0.0f, false);
    }

    // Final tick flushes the entire batch (1 + extra <= 15 commands) immediately
    clear_next_cmd_time_throttle();
    g_in_extra_tick = false;
    g_step_idx = extra;
    g_flush_now = true;
    orig_cl_move(accumulated_extra_samples, true);

    g_in_speed_batch = false;
    g_step_idx = 0;
    g_flush_now = true;
}

bool is_speed_active() noexcept {
    return g_speed_active;
}

bool is_in_extra_tick() noexcept {
    return g_in_speed_batch && g_in_extra_tick;
}

int step_index() noexcept {
    return g_in_speed_batch ? g_step_idx : 0;
}

bool should_suppress_fakelag_aa() noexcept {
    return g_in_speed_batch;
}

void enforce_send_packet(bool* send_packet) noexcept {
    if (!g_in_speed_batch || !send_packet) return;
    *send_packet = g_flush_now;
}

}  // namespace suite::speed
