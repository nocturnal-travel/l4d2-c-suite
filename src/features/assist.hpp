#pragma once
#include "../core/types.hpp"

namespace suite::assist {

enum class Result : int {
    None = 0,          // No active assist override; normal Aimbot/AA runs
    SilentUse = 1,     // Silently aimed cmd->viewangles at downed/ledge teammate + IN_USE
    HoldingAction = 2, // Actively latching revive/heal input; free camera, pause Aimbot/AA
};

[[nodiscard]] Result on_create_move(CUserCmd* cmd) noexcept;
void reset() noexcept;

}  // namespace suite::assist
