#pragma once
#include <cstdint>

#include "../core/types.hpp"

namespace suite::prediction {

struct PredictedState {
    bool valid = false;
    Vec3 eye_pos{};
    Vec3 origin{};
    Vec3 velocity{};
    Vec3 punch{};
    int32_t flags = 0;
    float spread_deg = -1.0f;
    float server_time = 0.0f;
    uint32_t pred_seed = 0;
};

// Runs non-destructive dry-run L4D2 Engine Prediction + C_TerrorGun::UpdateSpread()
// Captures exact firing-tick eye_pos, velocity, flags, and m_fSpread, then restores pre-prediction state.
[[nodiscard]] PredictedState predict_tick(uintptr_t lp, uintptr_t weapon, CUserCmd* cmd,
                                          float tick_interval, bool is_gun) noexcept;

}  // namespace suite::prediction
