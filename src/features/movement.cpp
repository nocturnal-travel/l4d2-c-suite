#include "movement.hpp"

#include <algorithm>
#include <cmath>

#include "../../l4d2_sdk_offsets.hpp"
#include "../core/config.hpp"
#include "../core/sdk.hpp"

namespace suite::movement {
namespace {

int g_strafe_flip = 1;
float g_uturn_sign = 0.0f;
bool g_has_prev_yaw = false;
float g_prev_yaw = 0.0f;

void sync_move_buttons(CUserCmd* cmd) noexcept {
    constexpr int32_t kMoveBits = (1 << 3) | (1 << 4) | (1 << 9) | (1 << 10);
    cmd->buttons &= ~kMoveBits;
    if (cmd->forwardmove > 1.0f)  cmd->buttons |= (1 << 3);  // IN_FORWARD
    if (cmd->forwardmove < -1.0f) cmd->buttons |= (1 << 4);  // IN_BACK
    if (cmd->sidemove < -1.0f)    cmd->buttons |= (1 << 9);  // IN_MOVELEFT
    if (cmd->sidemove > 1.0f)     cmd->buttons |= (1 << 10); // IN_MOVERIGHT
}

// Pure CS:GO HvH Zero-Loss Circle Omni-Directional Air-Strafer
// Verified against server.dll CTerrorGameMovement::AirMove (0x100F64B0) & AirAccelerate (0x100F48C0):
//   |v'|^2 = v^2 + W^2 - x^2   for x = v * cos(delta) in [W - A, W]
//   where W = 30.0f (wishspd_cap), A = wishspeed * sv_airaccelerate * tick_interval (~73.33 u/s).
//
// Locking x strictly inside [-min(W, A - W), 0] guarantees:
//   1. |v'| >= |v| on EVERY SINGLE TICK (zero speed loss even during 90° carves & 180° S-key U-turns!).
//   2. Straight flight (|phi| <= step_gain * 1.15): x = 0 (delta = +-90°), max +900 v^2 gain, zero oscillation.
//   3. Moderate turn (step_gain * 1.15 < |phi| < step_zero): 7-step binary search finds exact 1-tick snap
//      onto target_yaw while STILL gaining speed!
//   4. Hard carve / 180° U-turn (|phi| >= step_zero): x = -max_neg_x (-30 u/s -> addspeed = 60 u/s,
//      |v'| == |v|, 90° carve in 0.27s & 180° full-speed U-turn in 0.53s with latched U-turn sign!).
void apply_omni_strafe(CUserCmd* cmd, const Vec3& vel, float orig_fwd, float orig_side,
                       float max_speed, float tick_interval, bool holding_jump) noexcept {
    const float speed_2d = std::hypot(vel.x, vel.y);
    const float view_yaw = deg2rad(cmd->viewangles.y);

    float yaw_delta = 0.0f;
    if (g_has_prev_yaw) {
        yaw_delta = normalize_deg(cmd->viewangles.y - g_prev_yaw);
    }
    g_prev_yaw = cmd->viewangles.y;
    g_has_prev_yaw = true;

    // Reconstruct raw player WASD direction cleanly (never hijacked by mouse micro-jitter)
    float in_fwd = orig_fwd;
    float in_side = orig_side;
    if (std::fabs(in_fwd) < 1.0f && std::fabs(in_side) < 1.0f) {
        if (cmd->buttons & (1 << 3)) in_fwd += 450.0f;
        if (cmd->buttons & (1 << 4)) in_fwd -= 450.0f;
        if (cmd->buttons & (1 << 10)) in_side += 450.0f;
        if (cmd->buttons & (1 << 9)) in_side -= 450.0f;
    }
    const bool has_wasd = (std::fabs(in_fwd) > 1.0f || std::fabs(in_side) > 1.0f);

    if (!has_wasd && !holding_jump) {
        g_uturn_sign = 0.0f;
        return;
    }
    if (!has_wasd && speed_2d < 20.0f && std::fabs(yaw_delta) < 0.2f) {
        g_uturn_sign = 0.0f;
        return;
    }

    // Source Engine convention: forward = +view_yaw, right (+sidemove) = view_yaw - 90°
    const float wish_offset = has_wasd ? std::atan2(-in_side, in_fwd) : 0.0f;
    const float target_yaw = normalize_rad(view_yaw + wish_offset);

    // Below kWishCap (25 < 30 u/s): accelerate straight into target_yaw for instant takeoff without 30 u/s deadlock
    if (speed_2d < 25.0f) {
        g_uturn_sign = 0.0f;
        const float rel = normalize_rad(target_yaw - view_yaw);
        cmd->forwardmove = std::cos(rel) * 450.0f;
        cmd->sidemove    = -std::sin(rel) * 450.0f;
        sync_move_buttons(cmd);
        return;
    }

    const float vel_yaw = std::atan2(vel.y, vel.x);
    const float phi = normalize_rad(target_yaw - vel_yaw); // +left, -right in [-pi, pi]
    const float abs_phi = std::fabs(phi);

    constexpr float kWishCap = 30.0f;
    const float wish_spd = std::clamp(max_speed, 180.0f, 320.0f);
    const float air_accel = std::clamp(g_sdk.get_convar_float("sv_airaccelerate", 10.0f), 1.0f, 100.0f);
    const float A = wish_spd * air_accel * tick_interval; // ~73.33 u/s at 30 tick

    const float authority = std::clamp(g_cfg.move.strafe_aggressiveness, 0.0f, 1.0f);
    const bool omni_mode = (g_cfg.move.strafe_mode == 0);

    // Latch U-turn side when |phi| > 145° (e.g. pressing S) so +-179.9° boundary never wiggles
    float sign = 1.0f;
    if (omni_mode && abs_phi > deg2rad(145.0f)) {
        if (g_uturn_sign == 0.0f) {
            // If user is subtly turning mouse while pressing S, honor mouse turn direction
            if (std::fabs(yaw_delta) > 0.15f) {
                g_uturn_sign = (yaw_delta > 0.0f) ? 1.0f : -1.0f;
            } else {
                g_uturn_sign = (phi >= 0.0f) ? 1.0f : -1.0f;
            }
        }
        sign = g_uturn_sign;
    } else {
        g_uturn_sign = 0.0f;
        if (abs_phi > 0.015f) {
            sign = (phi > 0.0f) ? 1.0f : -1.0f;
        } else {
            g_strafe_flip = -g_strafe_flip;
            sign = static_cast<float>(g_strafe_flip);
        }
    }

    float delta = kPi * 0.5f;

    if (omni_mode && authority > 0.01f) {
        // Maximum negative velocity projection inside the zero-loss circle: x in [-max_neg_x, 0]
        const float max_neg_x = std::min(kWishCap, std::max(0.0f, A - kWishCap)) * authority;
        const float step_gain = std::atan2(kWishCap, speed_2d);

        auto turn_for_x = [&](float x) noexcept -> float {
            const float c = std::clamp(x / speed_2d, -0.98f, 0.0f);
            const float s = std::sqrt(std::max(0.0f, 1.0f - c * c));
            const float add = std::min(A, kWishCap - speed_2d * c);
            const float v_par = speed_2d + add * c;
            const float v_perp = add * s;
            return std::atan2(v_perp, v_par);
        };

        const float step_zero = turn_for_x(-max_neg_x);

        if (abs_phi <= step_gain * 1.15f) {
            // Pure maximum speed gain (delta = 90°, zero oscillation)
            delta = kPi * 0.5f;
        } else if (abs_phi >= step_zero) {
            // Maximum zero-loss carving (60 u/s perpendicular impulse, |v_new| >= |v|)
            delta = std::acos(std::clamp(-max_neg_x / speed_2d, -0.98f, 0.0f));
        } else {
            // Exact 1-tick snap onto target_yaw while still gaining speed
            float lo = -max_neg_x;
            float hi = 0.0f;
            for (int iter = 0; iter < 7; ++iter) {
                const float mid = 0.5f * (lo + hi);
                if (turn_for_x(mid) < abs_phi) {
                    hi = mid;
                } else {
                    lo = mid;
                }
            }
            const float x_opt = 0.5f * (lo + hi);
            delta = std::acos(std::clamp(x_opt / speed_2d, -0.98f, 0.0f));
        }
    }

    const float strafe_yaw = normalize_rad(vel_yaw + sign * delta);
    const float rel = normalize_rad(strafe_yaw - view_yaw);
    cmd->forwardmove = std::cos(rel) * 450.0f;
    cmd->sidemove    = -std::sin(rel) * 450.0f;
    sync_move_buttons(cmd);
}

bool will_land_soon(uintptr_t lp, const Vec3& origin, const Vec3& vel, float tick_interval) noexcept {
    if (vel.z > 20.0f) return false;
    if (!g_sdk.engine_trace || !g_sdk.trace_ray) return false;

    const Vec3 mins = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecMins);
    const Vec3 maxs = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecMaxs);
    const float drop = std::max(36.0f, std::fabs(std::min(vel.z, 0.0f)) * tick_interval * 3.5f + 18.0f);
    const Vec3 end{origin.x + vel.x * tick_interval * 2.0f, origin.y + vel.y * tick_interval * 2.0f, origin.z - drop};

    Ray_t ray;
    ray.init_hull(origin, end, mins, maxs);
    LocalSkipFilter filter(reinterpret_cast<void*>(lp));
    SimpleTraceResult tr;
    g_sdk.trace_ray(g_sdk.engine_trace, ray, kMaskPlayerSolid, &filter, tr.raw);
    return tr.fraction() < 0.98f;
}

bool should_edge_jump(uintptr_t lp, const Vec3& origin, const Vec3& vel, float tick_interval) noexcept {
    if (!g_sdk.engine_trace || !g_sdk.trace_ray) return false;
    if (std::hypot(vel.x, vel.y) < 40.0f) return false;

    const Vec3 mins = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecMins);
    const Vec3 maxs = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecMaxs);
    const Vec3 next_pos{
        origin.x + vel.x * tick_interval,
        origin.y + vel.y * tick_interval,
        origin.z
    };
    const Vec3 start{next_pos.x, next_pos.y, next_pos.z + 2.0f};
    const Vec3 end{next_pos.x, next_pos.y, next_pos.z - 18.0f};

    Ray_t ray;
    ray.init_hull(start, end, mins, maxs);
    LocalSkipFilter filter(reinterpret_cast<void*>(lp));
    SimpleTraceResult tr;
    g_sdk.trace_ray(g_sdk.engine_trace, ray, kMaskPlayerSolid, &filter, tr.raw);
    return tr.fraction() >= 0.99f;
}

// 100% server-legal Fast-Ladder (~1.414x climb speed)
bool apply_fast_ladder(CUserCmd* cmd, uintptr_t lp) noexcept {
    if (!g_cfg.move.fast_ladder) return false;
    if ((cmd->buttons & (kInJump | kInAttack | kInAttack2)) != 0) return false;
    if (std::fabs(cmd->forwardmove) < 10.0f) return false;

    const Vec3 normal = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecLadderNormal);
    if (!normal.is_finite() || normal.length_2d() < 0.2f) return false;

    const bool climbing_up = (cmd->forwardmove > 0.0f);
    const float into_yaw = rad2deg(std::atan2(-normal.y, -normal.x));
    const float side_sign = (cmd->sidemove < -10.0f) ? -1.0f : 1.0f;

    Vec3 ladder_ang{};
    ladder_ang.x = climbing_up ? -38.0f : 38.0f;
    ladder_ang.y = normalize_deg(into_yaw + side_sign * 45.0f);
    ladder_ang.z = 0.0f;

    cmd->viewangles = clamp_angles(ladder_ang);
    cmd->forwardmove = climbing_up ? 450.0f : -450.0f;
    cmd->sidemove = -side_sign * 450.0f;
    sync_move_buttons(cmd);
    return true;
}

}  // namespace

bool on_create_move(CUserCmd* cmd) noexcept {
    float tick_interval = 1.0f / 30.0f;
    const uintptr_t lp = g_sdk.get_local_player(tick_interval);
    if (!is_plausible_ptr(lp)) {
        g_has_prev_yaw = false;
        g_uturn_sign = 0.0f;
        g_cfg.stats.speed_2d = 0.0f;
        return false;
    }

    const uint8_t life_state = read_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_lifeState);
    const uint8_t incap = read_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_isIncapacitated);
    const uint8_t move_type = read_mem<uint8_t>(lp + kEntityM_MoveType);
    const uint8_t water_level = read_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_nWaterLevel);

    const Vec3 vel = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecVelocity_0_);
    const float speed_2d = std::hypot(vel.x, vel.y);
    g_cfg.stats.speed_2d = speed_2d;
    if (speed_2d > g_cfg.stats.peak_speed_2d) {
        g_cfg.stats.peak_speed_2d = speed_2d;
    }

    if (life_state != 0 || incap != 0 || move_type == kMoveTypeNoclip || move_type == kMoveTypeObserver) {
        g_has_prev_yaw = false;
        g_uturn_sign = 0.0f;
        return false;
    }

    if (move_type == kMoveTypeLadder) {
        g_has_prev_yaw = false;
        g_uturn_sign = 0.0f;
        return apply_fast_ladder(cmd, lp);
    }

    if (water_level >= 2) {
        g_has_prev_yaw = false;
        g_uturn_sign = 0.0f;
        return false;
    }

    const int32_t flags = read_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_fFlags);
    const bool on_ground = (flags & kFlOnGround) != 0;
    const Vec3 origin = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecOrigin);
    const float max_spd = read_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_flMaxspeed);
    const float orig_fwd = cmd->forwardmove;
    const float orig_side = cmd->sidemove;
    const bool has_wasd = (std::fabs(orig_fwd) > 10.0f || std::fabs(orig_side) > 10.0f);
    bool holding_jump = (cmd->buttons & kInJump) != 0;

    // Server-legal Anti-Slowdown: detects hit-stun, low-HP limp (<40HP), shallow water/mud, or heavy carry
    // and automatically chains Bhop + Zero-Loss Omni-Strafe to bypass ground slowdown friction.
    bool anti_slow_active = false;
    if (g_cfg.move.anti_slow && has_wasd && !(cmd->buttons & kInDuck)) {
        const float vel_mod = read_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_flVelocityModifier);
        const float lag_mov = read_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_flLaggedMovementValue);
        const int32_t hp = read_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_iHealth);
        const float temp_hp = read_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_healthBuffer);
        const bool is_slowed =
            (vel_mod > 0.01f && vel_mod < 0.97f) ||
            (lag_mov > 0.01f && lag_mov < 0.97f) ||
            (max_spd > 10.0f && max_spd < 205.0f) ||
            (static_cast<float>(hp) + temp_hp < 40.0f) ||
            (water_level == 1);
        if (is_slowed) {
            anti_slow_active = true;
            if (on_ground) {
                cmd->buttons |= kInJump;
            }
            holding_jump = true;
        }
    }

    // Perfect 1-tick Bunnyhop:
    // 1. Clear IN_JUMP while airborne so m_nOldButtons & IN_JUMP == 0 on landing tick.
    // 2. If m_nOldButtons somehow still holds IN_JUMP on ground, release for 1 tick to re-arm rising edge.
    const int32_t old_buttons = read_mem<int32_t>(lp + l4d2_ext::kPlayerOldButtons);
    if (g_cfg.move.bhop_enabled || anti_slow_active) {
        if (holding_jump && (!on_ground || (old_buttons & kInJump) != 0)) {
            cmd->buttons &= ~kInJump;
        }
    }

    // Optional Crouch-Bhop (Air-Duck) with generous 3.5-tick pre-land unduck
    if (g_cfg.move.crouch_bhop && (g_cfg.move.bhop_enabled || anti_slow_active) && holding_jump) {
        if (!on_ground) {
            if (!will_land_soon(lp, origin, vel, tick_interval)) {
                cmd->buttons |= kInDuck;
            } else {
                cmd->buttons &= ~kInDuck;
            }
        } else {
            cmd->buttons &= ~kInDuck;
        }
    }

    if (g_cfg.move.edge_jump) {
        const bool alt_held = (GetAsyncKeyState(VK_LMENU) & 0x8000) != 0;
        if (alt_held && on_ground && !(cmd->buttons & kInJump) && !(old_buttons & kInJump)) {
            if (should_edge_jump(lp, origin, vel, tick_interval)) {
                cmd->buttons |= kInJump;
            }
        }
    }

    // Source executes CheckJumpButton -> AirMove on the EXACT jump-off ground tick (zero ground friction!)
    const bool jumping_now = on_ground && ((cmd->buttons & kInJump) != 0) && ((old_buttons & kInJump) == 0);
    if ((g_cfg.move.auto_strafe || anti_slow_active) && (!on_ground || jumping_now)) {
        const float effective_max = (max_spd > 50.0f && max_spd < 600.0f) ? max_spd : 220.0f;
        apply_omni_strafe(cmd, vel, orig_fwd, orig_side, effective_max, tick_interval, holding_jump);
    } else {
        g_has_prev_yaw = false;
        g_uturn_sign = 0.0f;
    }

    return false;
}

}  // namespace suite::movement
