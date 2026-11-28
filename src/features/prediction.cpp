#include "prediction.hpp"

#include <cstring>

#include "../../l4d2_sdk_offsets.hpp"
#include "../core/config.hpp"
#include "../core/sdk.hpp"
#include "speed.hpp"
#include "spread.hpp"

namespace suite::prediction {
namespace {

using MoveHelperSetHostFn = void(__thiscall*)(void* mh, void* host);
using GameMoveResetFn = void(__thiscall*)(void* gm);

}  // namespace

PredictedState predict_tick(uintptr_t lp, uintptr_t weapon, CUserCmd* cmd,
                            float tick_interval, bool is_gun) noexcept {
    PredictedState out{};
    if (!is_plausible_ptr(lp) || !cmd) return out;

    const int32_t tick_base = read_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_nTickBase);
    const int32_t eff_tick_base = (tick_base > 0) ? (tick_base + speed::step_index()) : 0;
    out.server_time = (eff_tick_base > 0) ? (static_cast<float>(eff_tick_base) * tick_interval) : g_sdk.get_curtime();
    out.pred_seed = (cmd->random_seed != 0)
        ? static_cast<uint32_t>(cmd->random_seed)
        : (spread::md5_pseudo_random(static_cast<uint32_t>(cmd->command_number)) & 0x7FFFFFFFu);

    // Pre-prediction baseline snapshot (covers every field mutated by SetupMove/ProcessMovement/FinishMove)
    const Vec3 orig_origin      = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecOrigin);
    const Vec3 orig_abs_origin  = read_mem<Vec3>(lp + l4d2_ext::kPlayerAbsOrigin);
    const Vec3 orig_voff        = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecViewOffset_0_);
    const Vec3 orig_vel         = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecVelocity_0_);
    const Vec3 orig_abs_vel     = read_mem<Vec3>(lp + l4d2_ext::kPlayerAbsVelocity);
    const Vec3 orig_base_vel    = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecBaseVelocity);
    const Vec3 orig_punch       = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecPunchAngle);
    const Vec3 orig_punch_v     = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecPunchAngleVel);
    const int32_t orig_flags    = read_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_fFlags);
    const int32_t orig_eflags   = read_mem<int32_t>(lp + l4d2_ext::kPlayerEFlags);
    const int32_t orig_impulse  = read_mem<int32_t>(lp + l4d2_ext::kPlayerImpulse);
    const int32_t orig_old_btns = read_mem<int32_t>(lp + l4d2_ext::kPlayerOldButtons);
    const float orig_fall       = read_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_flFallVelocity);
    const float orig_stamina    = read_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_flStamina);
    const float orig_stepsize   = read_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_flStepSize);
    const uint32_t orig_gnd     = read_mem<uint32_t>(lp + l4d2::netvars::CTerrorPlayer::m_hGroundEntity);
    const float orig_maxspd     = read_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_flMaxspeed);
    const uint8_t orig_ducked   = read_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_bDucked);
    const uint8_t orig_ducking  = read_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_bDucking);
    const uint8_t orig_induckj  = read_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_bInDuckJump);
    const int32_t orig_duck_ms  = read_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_nDuckTimeMsecs);
    const int32_t orig_dj_ms    = read_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_nDuckJumpTimeMsecs);
    const int32_t orig_jmp_ms   = read_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_nJumpTimeMsecs);
    const float orig_spread     = (is_gun && is_plausible_ptr(weapon))
        ? read_mem<float>(weapon + l4d2_ext::kWeaponSpreadOffset)
        : -1.0f;

    out.origin = orig_origin;
    out.eye_pos = orig_origin + orig_voff;
    out.velocity = orig_vel;
    out.punch = orig_punch;
    out.flags = orig_flags;
    out.spread_deg = orig_spread;

    CGlobalVarsBase32* gv = g_sdk.get_globals();
    if (!g_cfg.aim.engine_prediction || !gv || !g_sdk.prediction || !g_sdk.game_movement ||
        !g_sdk.pred_setup_move || !g_sdk.pred_finish_move || !g_sdk.gm_process_movement) {
        return out;
    }

    void* move_helper = reinterpret_cast<void*>(read_mem<uintptr_t>(g_sdk.cli_base + l4d2_ext::kRvaMoveHelperSingleton));
    if (!is_plausible_ptr(reinterpret_cast<uintptr_t>(move_helper))) {
        return out;
    }
    const uintptr_t* mh_vt = *reinterpret_cast<uintptr_t**>(move_helper);
    if (!mh_vt || !is_plausible_ptr(mh_vt[l4d2_ext::kMoveHelperSetHost])) {
        return out;
    }
    auto mh_set_host = reinterpret_cast<MoveHelperSetHostFn>(mh_vt[l4d2_ext::kMoveHelperSetHost]);

    // Save global prediction context so real engine RunCommand is completely unaffected
    const float saved_curtime = gv->curtime;
    const float saved_frametime = gv->frametime;
    const uintptr_t saved_cur_cmd = read_mem<uintptr_t>(lp + l4d2_ext::kPlayerCurrentCommand);
    const uint32_t saved_seed = read_mem<uint32_t>(g_sdk.cli_base + l4d2_ext::kRvaPredictionRandomSeed);
    const uintptr_t saved_pred_player = read_mem<uintptr_t>(g_sdk.cli_base + l4d2_ext::kRvaPredictionPlayer);
    const uint32_t saved_last_ground = read_mem<uint32_t>(
        reinterpret_cast<uintptr_t>(g_sdk.prediction) + l4d2_ext::kPredLastGround);

    void* player_ptr = reinterpret_cast<void*>(lp);
    write_mem<uintptr_t>(lp + l4d2_ext::kPlayerCurrentCommand, reinterpret_cast<uintptr_t>(cmd));
    write_mem<uint32_t>(g_sdk.cli_base + l4d2_ext::kRvaPredictionRandomSeed, out.pred_seed);
    write_mem<uintptr_t>(g_sdk.cli_base + l4d2_ext::kRvaPredictionPlayer, lp);

    gv->curtime = out.server_time;
    gv->frametime = tick_interval;

    alignas(16) uint8_t move_data[512]{};

    mh_set_host(move_helper, player_ptr);
    if (g_sdk.gm_start_track) {
        g_sdk.gm_start_track(g_sdk.game_movement, player_ptr);
    }

    g_sdk.pred_setup_move(g_sdk.prediction, player_ptr, cmd, move_helper, move_data);
    g_sdk.gm_process_movement(g_sdk.game_movement, player_ptr, move_data);
    g_sdk.pred_finish_move(g_sdk.prediction, player_ptr, cmd, move_data);

    if (g_sdk.gm_finish_track) {
        g_sdk.gm_finish_track(g_sdk.game_movement, player_ptr);
    }
    if (const uintptr_t* gvt = *reinterpret_cast<uintptr_t**>(g_sdk.game_movement)) {
        if (is_plausible_ptr(gvt[l4d2_ext::kGameMoveReset])) {
            reinterpret_cast<GameMoveResetFn>(gvt[l4d2_ext::kGameMoveReset])(g_sdk.game_movement);
        }
    }
    mh_set_host(move_helper, nullptr);

    // Capture exact post-movement eye position, velocity, flags, and decayed PunchAngle
    const Vec3 pred_origin = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecOrigin);
    const Vec3 pred_voff = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecViewOffset_0_);
    const Vec3 pred_vel = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecVelocity_0_);
    const Vec3 pred_punch = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecPunchAngle);
    const int32_t pred_flags = read_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_fFlags);

    if (pred_origin.is_finite() && pred_origin.dist_sq(orig_origin) < 256.0f * 256.0f) {
        out.origin = pred_origin;
        out.eye_pos = pred_origin + pred_voff;
        out.velocity = pred_vel;
        if (pred_punch.is_finite()) out.punch = pred_punch;
        out.flags = pred_flags;
        out.valid = true;
    }

    // Run C_TerrorGun::UpdateSpread() under predicted player velocity, flags, and frametime!
    if (is_gun && is_plausible_ptr(weapon) && g_sdk.update_spread) {
        write_mem<Vec3>(lp + l4d2_ext::kPlayerAbsVelocity, pred_vel);
        g_sdk.update_spread(reinterpret_cast<void*>(weapon));
        const float pred_sp = read_mem<float>(weapon + l4d2_ext::kWeaponSpreadOffset);
        if (std::isfinite(pred_sp) && pred_sp >= 0.0f && pred_sp <= 45.0f) {
            out.spread_deg = pred_sp;
        }
        // Restore weapon m_fSpread so engine ItemPostFrame updates it cleanly on the real tick
        write_mem<float>(weapon + l4d2_ext::kWeaponSpreadOffset, orig_spread);
    }

    // Restore EVERY player/prediction field touched by SetupMove/ProcessMovement/FinishMove
    // (restoring m_nOldButtons + m_vecAbsOrigin + m_iEFlags + m_hLastGround prevents
    //  client prediction from double-stepping origin and blocking IN_JUMP on real RunCommand!)
    write_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecOrigin, orig_origin);
    write_mem<Vec3>(lp + l4d2_ext::kPlayerAbsOrigin, orig_abs_origin);
    write_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecViewOffset_0_, orig_voff);
    write_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecVelocity_0_, orig_vel);
    write_mem<Vec3>(lp + l4d2_ext::kPlayerAbsVelocity, orig_abs_vel);
    write_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecBaseVelocity, orig_base_vel);
    write_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecPunchAngle, orig_punch);
    write_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecPunchAngleVel, orig_punch_v);
    write_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_fFlags, orig_flags);
    write_mem<int32_t>(lp + l4d2_ext::kPlayerEFlags, orig_eflags);
    write_mem<int32_t>(lp + l4d2_ext::kPlayerImpulse, orig_impulse);
    write_mem<int32_t>(lp + l4d2_ext::kPlayerOldButtons, orig_old_btns);
    write_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_flFallVelocity, orig_fall);
    write_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_flStamina, orig_stamina);
    write_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_flStepSize, orig_stepsize);
    write_mem<uint32_t>(lp + l4d2::netvars::CTerrorPlayer::m_hGroundEntity, orig_gnd);
    write_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_flMaxspeed, orig_maxspd);
    write_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_bDucked, orig_ducked);
    write_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_bDucking, orig_ducking);
    write_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_bInDuckJump, orig_induckj);
    write_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_nDuckTimeMsecs, orig_duck_ms);
    write_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_nDuckJumpTimeMsecs, orig_dj_ms);
    write_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_nJumpTimeMsecs, orig_jmp_ms);

    write_mem<uint32_t>(reinterpret_cast<uintptr_t>(g_sdk.prediction) + l4d2_ext::kPredLastGround, saved_last_ground);
    write_mem<uintptr_t>(lp + l4d2_ext::kPlayerCurrentCommand, saved_cur_cmd);
    write_mem<uint32_t>(g_sdk.cli_base + l4d2_ext::kRvaPredictionRandomSeed, saved_seed);
    write_mem<uintptr_t>(g_sdk.cli_base + l4d2_ext::kRvaPredictionPlayer, saved_pred_player);
    gv->curtime = saved_curtime;
    gv->frametime = saved_frametime;

    return out;
}

}  // namespace suite::prediction
