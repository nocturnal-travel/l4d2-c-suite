#pragma once
#include <cstdint>

namespace suite::speed {

using ClMoveFn = void(__cdecl*)(float accumulated_extra_samples, bool bFinalTick);

// Pure helper: computes how many extra CL_Move calls to execute on this tick given a
// multiplier (1.05 .. 15.0) and fractional accumulator, clamped to the verified CL_SendMove cap.
[[nodiscard]] inline int compute_extra_ticks(float multiplier, float& accum,
                                             int max_extra_per_apple = 14) noexcept {
    if (multiplier <= 1.005f) {
        accum = 0.0f;
        return 0;
    }
    const float max_mult = static_cast<float>(max_extra_per_apple + 1);
    const float clamped_mult = (multiplier > max_mult) ? max_mult : multiplier;
    accum += (clamped_mult - 1.0f);
    int extra = static_cast<int>(accum);
    if (extra < 0) extra = 0;
    if (extra > max_extra_per_apple) {
        extra = max_extra_per_apple;
    }
    accum -= static_cast<float>(extra);
    if (accum < 0.0f) accum = 0.0f;
    if (accum > 2.0f) accum = 2.0f;
    return extra;
}

// Pure helper: maps UI key index to Win32 virtual key code.
[[nodiscard]] constexpr int resolve_hotkey_vk(int key_idx) noexcept {
    switch (key_idx) {
        case 0: return 0xA0;  // VK_LSHIFT
        case 1: return 0x05;  // VK_XBUTTON1 (Mouse4)
        case 2: return 0x14;  // VK_CAPITAL (CapsLock)
        case 3: return 0xA4;  // VK_LMENU (Left Alt)
        case 4: return 0x56;  // 'V'
        default: return 0xA0;
    }
}

// CL_Move trampoline hook handler.
void on_cl_move(ClMoveFn orig_cl_move, float accumulated_extra_samples, bool bFinalTick) noexcept;

// Query & coordination API for hooks, prediction, movement, aimbot, antiaim.
[[nodiscard]] bool is_speed_active() noexcept;
[[nodiscard]] bool is_in_extra_tick() noexcept;
[[nodiscard]] int step_index() noexcept;
[[nodiscard]] bool should_suppress_fakelag_aa() noexcept;

// Enforces authoritative bSendPacket for speedhack batching inside hk_create_move.
void enforce_send_packet(bool* send_packet) noexcept;

// Resets all runtime state (on disconnect, death, disable, or DLL unload).
void reset() noexcept;

}  // namespace suite::speed
