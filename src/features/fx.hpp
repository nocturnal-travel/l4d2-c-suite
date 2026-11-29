#pragma once
#include <cstdint>
#include <vector>

#include "../../third_party/imgui/imgui.h"
#include "../core/types.hpp"

namespace suite::fx {

struct WorldSnapshot; // forward not needed; we include world.hpp in fx.cpp

// Pure helper: synthesizes a self-contained 16-bit mono 44.1kHz RIFF/WAV buffer in memory.
// style: 0=Skeet Metallic, 1=Valorant Crystal, 2=Retro Arcade, 3=Heavy Bass
// combo_step: 0..5 ascending pentatonic pitch index; boss_or_hs adds harmonic shimmer / punch.
[[nodiscard]] std::vector<uint8_t> build_wav_pcm16(int style, int combo_step,
                                                   bool boss_or_hs, float volume) noexcept;

// Pure helper: clips a 3D world segment against the camera near plane (w >= 0.1)
// so bullet tracers starting near the local eye never invert or streak off-screen.
[[nodiscard]] bool project_clipped_segment(const Matrix4x4& vm, const Vec3& a, const Vec3& b,
                                           float width, float height,
                                           Vec2& out_a, Vec2& out_b) noexcept;

// Pure helper: returns true if an IEngineSound sample path is a weapon gunshot
// (matches verified L4D2 weapons/*/gunfire/*, grenade_launcher_fire, 50cal_shoot, machinegun_fire
//  while preserving reload/deploy/melee/infected/voice audio).
[[nodiscard]] bool is_gunshot_sample(const char* sample) noexcept;

// Pure helper: maps streak count (2+) to display title (returns nullptr for < 2).
[[nodiscard]] constexpr const char* streak_title(int streak) noexcept {
    if (streak >= 10) return "GODLIKE!";
    if (streak >= 7)  return "UNSTOPPABLE";
    if (streak >= 5)  return "RAMPAGE";
    if (streak == 4)  return "QUADRA KILL";
    if (streak == 3)  return "TRIPLE KILL";
    if (streak == 2)  return "DOUBLE KILL";
    return nullptr;
}

// Called from CreateMove (aimbot.cpp) whenever a shot is fired (thread-safe).
void on_bullet_fired(const Vec3& start_pos, const Vec3& end_pos,
                     uintptr_t hit_ent, bool headshot_aim, bool is_melee) noexcept;

// Auditions the currently selected sound pack directly from the ImGui menu.
void play_preview_sound(bool boss_finisher) noexcept;

// Clears all active particles, tracers, and stops any async audio before DLL unload.
void shutdown() noexcept;

// Drawn before ESP so the subtle night tint never dims neon overlays.
void render_atmosphere(ImDrawList* dl, bool in_game, float width, float height) noexcept;

// Updates kill tracking / physics and renders all 3D/2D visual effects & off-screen arrows.
void update_and_render(ImDrawList* dl, const Matrix4x4* vm,
                       const Vec3& local_origin, float local_yaw,
                       bool in_game, float width, float height) noexcept;

}  // namespace suite::fx
