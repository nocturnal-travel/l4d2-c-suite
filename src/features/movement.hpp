#pragma once
#include "../core/types.hpp"

namespace suite::movement {

// Runs Bhop, optimal 90° Auto-Strafe, Crouch-Bhop (Air-Duck), EdgeJump, and Fast-Ladder (1.414x).
// Returns true if movement modified cmd->viewangles silently (e.g. Fast-Ladder).
bool on_create_move(CUserCmd* cmd) noexcept;

}  // namespace suite::movement
