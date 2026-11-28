#pragma once
#include <cstdint>

#include "../core/types.hpp"

namespace suite::antiaim {

void fix_movement(CUserCmd* cmd, float orig_yaw_deg, float orig_fwd, float orig_side) noexcept;

// Applies Spinbot / Anti-Aim angles on non-firing ticks and manages pSilent/FakeLag bSendPacket
void on_create_move(CUserCmd* cmd, uintptr_t lp, bool is_firing_tick, bool* send_packet) noexcept;

// Syncs CInput thirdperson mode and camera pullback distance
void update_thirdperson(bool in_game) noexcept;

}  // namespace suite::antiaim
