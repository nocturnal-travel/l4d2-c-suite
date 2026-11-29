#include "fx.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "../../l4d2_sdk_offsets.hpp"
#include "../core/config.hpp"
#include "../core/sdk.hpp"

namespace suite::fx {
namespace {

using SteadyClock = std::chrono::steady_clock;

constexpr uint32_t kSampleRate = 44100u;
constexpr float kTwoPi = 6.28318530717958647692f;

// Pentatonic ascending pitch ratios (C -> D -> E -> G -> A -> C+oct)
constexpr float kComboPitch[6] = {1.0000f, 1.1225f, 1.2599f, 1.4983f, 1.6818f, 2.0000f};

struct PendingTracer {
    Vec3 start{};
    Vec3 end{};
    uintptr_t hit_ent = 0;
    bool headshot = false;
    bool melee = false;
};

struct ActiveTracer {
    Vec3 start{};
    Vec3 end{};
    float age = 0.0f;
    float lifetime = 0.45f;
    bool headshot = false;
    float hue_seed = 0.0f;
};

struct Shockwave {
    Vec3 pos{};
    float age = 0.0f;
    float lifetime = 0.50f;
    float r_start = 6.0f;
    float r_end = 48.0f;
    ImU32 color = 0;
    bool double_ring = false;
};

struct KillBeam {
    Vec3 pos{};
    float age = 0;
    ImU32 color = 0;
};

struct SparkParticle {
    Vec3 pos{};
    Vec3 prev_pos{};
    Vec3 vel{};
    float age = 0.0f;
    float lifetime = 0.65f;
    ImU32 color = 0;
};

struct FloatingTag {
    Vec3 pos{};
    float age = 0.0f;
    float lifetime = 0.95f;
    ImU32 color = 0;
    char text[32]{};
};

struct KillFeedItem {
    float age = 0.0f;
    float lifetime = 3.2f;
    ImU32 accent = 0;
    char text[48]{};
};

struct TrackedEnemy {
    uintptr_t ent = 0;
    Vec3 origin{};
    Vec3 head{};
    int kind = 0; // 0=Common, 1=Special, 2=Tank, 3=Witch
    const char* label = "INFECTED";
    int last_seen_frame = 0;
};

// Audio cache (6 combo pitch buffers + 1 boss/HS finisher buffer)
int g_cached_style = -1;
int g_cached_vol_pct = -1;
std::array<std::vector<uint8_t>, 6> g_combo_wavs{};
std::vector<uint8_t> g_boss_wav{};
SteadyClock::time_point g_last_sound_tp{};

// Thread-safe bridge from CreateMove -> EndScene
std::mutex g_pending_mtx;
std::vector<PendingTracer> g_pending_tracers;
uintptr_t g_last_shot_ent = 0;
SteadyClock::time_point g_last_fire_tp{};

// Active render FX pools
std::vector<KillBeam> g_beams;
float g_display_speed = 0;
float g_crosshair_gap = 5;
std::vector<ActiveTracer> g_tracers;
std::vector<Shockwave> g_shockwaves;
std::vector<SparkParticle> g_particles;
std::vector<FloatingTag> g_tags;
std::vector<KillFeedItem> g_killfeed;
std::unordered_map<int, TrackedEnemy> g_tracked;

// Kill counters & combo state
bool g_counters_init = false;
int32_t g_prev_zkills = 0;
int32_t g_prev_pzkills = 0;
int32_t g_prev_hs = 0;
int32_t g_prev_melee = 0;
int g_frame_seq = 0;
uint32_t g_rng_state = 0x9E3779B9u;

int g_combo_count = 0;
float g_combo_timer = 0.0f;
float g_combo_pop = 0.0f;
float g_hitmarker_age = 99.0f;
bool g_hitmarker_crit = false;
float g_edge_flash_age = 99.0f;
ImU32 g_edge_flash_col = IM_COL32(56, 189, 248, 255);
SteadyClock::time_point g_last_frame_tp{};
bool g_has_frame_tp = false;
float g_rainbow_phase = 0.0f;

float fast_rand01() noexcept {
    g_rng_state ^= g_rng_state << 13;
    g_rng_state ^= g_rng_state >> 17;
    g_rng_state ^= g_rng_state << 5;
    return static_cast<float>(g_rng_state & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

ImU32 hsv_to_u32(float h, float s, float v, float a) noexcept {
    float r = 0.0f, g = 0.0f, b = 0.0f;
    ImGui::ColorConvertHSVtoRGB(std::fmod(std::fabs(h), 1.0f), s, v, r, g, b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, std::clamp(a, 0.0f, 1.0f)));
}

ImU32 with_alpha(ImU32 col, float alpha_01) noexcept {
    const uint32_t a = static_cast<uint32_t>(std::clamp(alpha_01, 0.0f, 1.0f) * 255.0f);
    return (col & 0x00FFFFFFu) | (a << 24);
}

ImU32 float4_to_u32(const float c[4], float alpha_mul = 1.0f) noexcept {
    return ImGui::ColorConvertFloat4ToU32(
        ImVec4(c[0], c[1], c[2], std::clamp(c[3] * alpha_mul, 0.0f, 1.0f)));
}

bool world_to_screen_pt(const Matrix4x4& vm, const Vec3& wpos, float width, float height, Vec2& out) noexcept {
    const float w = vm.m[3][0] * wpos.x + vm.m[3][1] * wpos.y + vm.m[3][2] * wpos.z + vm.m[3][3];
    if (!std::isfinite(w) || w < 0.05f || !std::isfinite(width) || !std::isfinite(height) || width <= 0 || height <= 0) return false;
    const float x = vm.m[0][0] * wpos.x + vm.m[0][1] * wpos.y + vm.m[0][2] * wpos.z + vm.m[0][3];
    const float y = vm.m[1][0] * wpos.x + vm.m[1][1] * wpos.y + vm.m[1][2] * wpos.z + vm.m[1][3];
    const float inv_w = 1.0f / w;
    out.x = (width * 0.5f) * (1.0f + x * inv_w);
    out.y = (height * 0.5f) * (1.0f - y * inv_w);
    return std::isfinite(out.x) && std::isfinite(out.y);
}

void ensure_audio_cache() noexcept {
    const int style = std::clamp(g_cfg.fx.sound_style, 0, 3);
    const int vol_pct = std::clamp(static_cast<int>(std::lround(g_cfg.fx.sound_volume * 100.0f)), 5, 100);
    if (style == g_cached_style && vol_pct == g_cached_vol_pct && !g_boss_wav.empty()) {
        return;
    }
    const float vol = static_cast<float>(vol_pct) * 0.01f;
    for (int i = 0; i < 6; ++i) {
        g_combo_wavs[i] = build_wav_pcm16(style, i, false, vol);
    }
    g_boss_wav = build_wav_pcm16(style, 5, true, vol);
    g_cached_style = style;
    g_cached_vol_pct = vol_pct;
}

void trigger_kill_sound(int combo_count, bool boss_or_hs) noexcept {
    if (!g_cfg.fx.sound_enabled) return;
    const auto now = SteadyClock::now();
    const float since_ms = std::chrono::duration<float, std::milli>(now - g_last_sound_tp).count();
    if (since_ms < 45.0f && !boss_or_hs) return;
    if (since_ms < 28.0f) return;

    ensure_audio_cache();
    g_last_sound_tp = now;

    const std::vector<uint8_t>* buf = nullptr;
    if (boss_or_hs) {
        buf = &g_boss_wav;
    } else {
        const int idx = g_cfg.fx.combo_pitch ? std::clamp(combo_count - 1, 0, 5) : 0;
        buf = &g_combo_wavs[idx];
    }
    if (buf && buf->size() > 44u) {
        PlaySoundA(reinterpret_cast<LPCSTR>(buf->data()), nullptr,
                   SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
    }
}

void spawn_kill_fx(const Vec3& pos, const Vec3& head, int kind, const char* label,
                   bool is_hs, bool is_melee) noexcept {
    const bool is_boss = (kind == 2 || kind == 3);
    const bool is_special = (kind == 1);
    const bool is_crit = is_hs || is_boss || is_special;

    ++g_combo_count;
    g_combo_timer = 3.6f;
    g_combo_pop = 1.0f;

    g_hitmarker_age = 0.0f;
    g_hitmarker_crit = is_crit;

    ImU32 fx_col = g_cfg.fx.rainbow_mode
        ? hsv_to_u32(g_rainbow_phase + fast_rand01() * 0.15f, 0.88f, 1.0f, 1.0f)
        : float4_to_u32(g_cfg.fx.col_kill);
    if (is_boss) {
        fx_col = IM_COL32(255, 65, 110, 255);
    } else if (is_hs) {
        fx_col = IM_COL32(255, 205, 55, 255);
    } else if (is_special) {
        fx_col = IM_COL32(255, 128, 36, 255);
    }

    if (g_cfg.fx.kill_beam && is_crit && pos.is_finite()) {
        if (g_beams.size() >= 24) g_beams.erase(g_beams.begin());
        g_beams.push_back({pos, 0, fx_col});
    }
    g_edge_flash_age = 0.0f;
    g_edge_flash_col = fx_col;

    trigger_kill_sound(g_combo_count, is_boss || is_hs || is_special);

    const Vec3 burst_origin = (head.dist_sq(pos) > 1.0f && head.dist_sq(pos) < 120.0f * 120.0f)
        ? head
        : Vec3{pos.x, pos.y, pos.z + 46.0f};

    if (g_cfg.fx.kill_shockwave) {
        if (g_shockwaves.size() >= 28) g_shockwaves.erase(g_shockwaves.begin());
        Shockwave sw{};
        sw.pos = {pos.x, pos.y, pos.z + 4.0f};
        sw.lifetime = is_boss ? 0.85f : (is_special ? 0.62f : 0.44f);
        sw.r_start = is_boss ? 12.0f : 6.0f;
        sw.r_end = is_boss ? 110.0f : (is_special ? 72.0f : 44.0f);
        sw.color = fx_col;
        sw.double_ring = is_crit;
        g_shockwaves.push_back(sw);

        const int pcount = is_boss ? 28 : (is_special || is_hs ? 16 : 9);
        for (int i = 0; i < pcount; ++i) {
            if (g_particles.size() >= 220) g_particles.erase(g_particles.begin());
            const float ang = fast_rand01() * kTwoPi;
            const float spd_xy = (is_boss ? 140.0f : 85.0f) * (0.45f + fast_rand01() * 0.95f);
            const float spd_z = (is_boss ? 190.0f : 125.0f) * (0.40f + fast_rand01() * 0.95f);
            SparkParticle sp{};
            sp.pos = burst_origin;
            sp.prev_pos = burst_origin;
            sp.vel = {std::cos(ang) * spd_xy, std::sin(ang) * spd_xy, spd_z};
            sp.lifetime = (is_boss ? 0.85f : 0.55f) * (0.7f + fast_rand01() * 0.5f);
            sp.color = (i % 3 == 0) ? IM_COL32(255, 255, 255, 255) : fx_col;
            g_particles.push_back(sp);
        }
    }

    if (g_cfg.fx.kill_tags) {
        if (g_tags.size() >= 18) g_tags.erase(g_tags.begin());
        FloatingTag tag{};
        tag.pos = {burst_origin.x, burst_origin.y, burst_origin.z + 10.0f};
        tag.lifetime = is_crit ? 1.15f : 0.72f;
        tag.color = fx_col;
        if (is_boss) {
            std::snprintf(tag.text, sizeof(tag.text), "%s SLAIN!", label);
        } else if (is_special) {
            std::snprintf(tag.text, sizeof(tag.text), "%s%s", is_hs ? "[HS] " : "", label);
        } else if (is_hs) {
            std::snprintf(tag.text, sizeof(tag.text), "HEADSHOT!");
        } else if (is_melee) {
            std::snprintf(tag.text, sizeof(tag.text), "SLASH!");
        } else {
            std::snprintf(tag.text, sizeof(tag.text), "+1");
        }
        g_tags.push_back(tag);
    }

    if (g_cfg.fx.kill_banner && (is_crit || (g_combo_count % 5 == 0))) {
        if (g_killfeed.size() >= 6) g_killfeed.erase(g_killfeed.begin());
        KillFeedItem item{};
        item.accent = fx_col;
        if (is_boss) {
            std::snprintf(item.text, sizeof(item.text), "%s ELIMINATED", label);
        } else if (is_special) {
            std::snprintf(item.text, sizeof(item.text), "%s%s KILLED", is_hs ? "[HEADSHOT] " : "", label);
        } else if (is_hs) {
            std::snprintf(item.text, sizeof(item.text), "[HEADSHOT] INFECTED  x%d", g_combo_count);
        } else {
            std::snprintf(item.text, sizeof(item.text), "STREAK x%d", g_combo_count);
        }
        g_killfeed.push_back(item);
    }
}

void clear_runtime_state() noexcept {
    {
        std::lock_guard<std::mutex> lk(g_pending_mtx);
        g_pending_tracers.clear();
        g_last_shot_ent = 0;
    }
    g_beams.clear();
    g_display_speed = 0;
    g_crosshair_gap = 5;
    g_tracers.clear();
    g_shockwaves.clear();
    g_particles.clear();
    g_tags.clear();
    g_killfeed.clear();
    g_tracked.clear();
    g_counters_init = false;
    g_combo_count = 0;
    g_combo_timer = 0.0f;
    g_combo_pop = 0.0f;
    g_hitmarker_age = 99.0f;
    g_edge_flash_age = 99.0f;
}

const char* special_name(int32_t zc) noexcept {
    switch (zc) {
        case 1: return "SMOKER";
        case 2: return "BOOMER";
        case 3: return "HUNTER";
        case 4: return "SPITTER";
        case 5: return "JOCKEY";
        case 6: return "CHARGER";
        case 8: return "TANK";
        default: return "SPECIAL";
    }
}

void draw_outlined_text(ImDrawList* dl, ImVec2 pos, ImU32 col, const char* txt) noexcept {
    const uint32_t a = (col >> 24) & 0xFFu;
    dl->AddText(ImVec2(pos.x + 1.0f, pos.y + 1.0f), IM_COL32(0, 0, 0, static_cast<int>(a * 85 / 100)), txt);
    dl->AddText(pos, col, txt);
}

void render_offscreen_arrows(ImDrawList* dl, const Matrix4x4& vm,
                             const Vec3& local_origin, float local_yaw_deg,
                             float width, float height) noexcept {
    if (!g_cfg.fx.offscreen_arrows) return;

    const float cx = width * 0.5f;
    const float cy = height * 0.5f;
    const float ring_r = std::min(width, height) * 0.14f + 36.0f;
    const float cam_rad = deg2rad(local_yaw_deg);
    const float pulse = 0.72f + 0.28f * std::sin(g_rainbow_phase * 18.0f);

    for (const auto& [slot, te] : g_tracked) {
        if (te.kind == 0) continue; // Only Special / Tank / Witch
        Vec2 scr{};
        const bool on_screen = world_to_screen_pt(vm, te.head, width, height, scr) &&
                               scr.x >= 20.0f && scr.x <= width - 20.0f &&
                               scr.y >= 20.0f && scr.y <= height - 20.0f;
        if (on_screen) continue;

        const float dx = te.origin.x - local_origin.x;
        const float dy = te.origin.y - local_origin.y;
        const float dist = std::hypot(dx, dy);
        if (dist < 10.0f || dist > 2600.0f) continue;

        // Relative angle from player forward: +left, -right -> screen angle (up = -pi/2)
        const float rel = normalize_rad(std::atan2(dy, dx) - cam_rad);
        const float screen_ang = -kPi * 0.5f - rel;
        const float dir_x = std::cos(screen_ang);
        const float dir_y = std::sin(screen_ang);
        const float perp_x = -dir_y;
        const float perp_y = dir_x;

        const bool urgent = (dist < 550.0f);
        const float alpha = urgent ? (0.85f * pulse) : std::clamp(1.0f - dist / 2800.0f, 0.35f, 0.85f);
        ImU32 col = (te.kind == 2)
            ? with_alpha(IM_COL32(255, 55, 85, 255), alpha)
            : ((te.kind == 3)
                   ? with_alpha(IM_COL32(235, 85, 255, 255), alpha)
                   : with_alpha(IM_COL32(255, 145, 40, 255), alpha));

        const float tip_r = ring_r + (urgent ? 8.0f : 0.0f);
        const ImVec2 tip(cx + dir_x * tip_r, cy + dir_y * tip_r);
        const ImVec2 left(cx + dir_x * (tip_r - 13.0f) + perp_x * 7.5f,
                          cy + dir_y * (tip_r - 13.0f) + perp_y * 7.5f);
        const ImVec2 right(cx + dir_x * (tip_r - 13.0f) - perp_x * 7.5f,
                           cy + dir_y * (tip_r - 13.0f) - perp_y * 7.5f);
        dl->AddTriangleFilled(tip, left, right, col);
        dl->AddTriangle(tip, left, right, IM_COL32(0, 0, 0, 180), 1.0f);
    }
}

}  // namespace

bool is_gunshot_sample(const char* sample) noexcept {
    if (!sample || !sample[0]) return false;

    // Strip leading Source Engine sound flags (')', '*', '#', '^', '@', '>', '<', '!')
    const char* s = sample;
    while (*s == ')' || *s == '*' || *s == '#' || *s == '^' ||
           *s == '@' || *s == '>' || *s == '<' || *s == '!') {
        ++s;
    }

    // Normalize slashes and lowercase into a small stack buffer (zero heap alloc on audio hot path)
    char norm[192]{};
    size_t len = 0;
    while (s[len] && len + 1 < sizeof(norm)) {
        char c = s[len];
        if (c == '\\') c = '/';
        else if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        norm[len++] = c;
    }
    norm[len] = '\0';

    if (std::strstr(norm, "weapons/") == nullptr) {
        return false;
    }
    return (std::strstr(norm, "/gunfire/") != nullptr) ||
           (std::strstr(norm, "grenade_launcher_fire") != nullptr) ||
           (std::strstr(norm, "50cal_shoot") != nullptr) ||
           (std::strstr(norm, "machinegun_fire") != nullptr);
}

std::vector<uint8_t> build_wav_pcm16(int style, int combo_step,
                                     bool boss_or_hs, float volume) noexcept {
    const float vol = std::clamp(volume, 0.05f, 1.0f);
    const int step = std::clamp(combo_step, 0, 5);
    const float pitch = kComboPitch[step];

    float dur_s = 0.14f;
    if (style == 1) dur_s = boss_or_hs ? 0.30f : 0.20f;
    else if (style == 2) dur_s = boss_or_hs ? 0.22f : 0.15f;
    else if (style == 3) dur_s = boss_or_hs ? 0.24f : 0.14f;
    else dur_s = boss_or_hs ? 0.24f : 0.15f;

    const uint32_t num_samples = static_cast<uint32_t>(dur_s * static_cast<float>(kSampleRate));
    const uint32_t data_bytes = num_samples * sizeof(int16_t);
    const uint32_t riff_size = 36u + data_bytes;

    std::vector<uint8_t> wav(44u + data_bytes, 0);
    std::memcpy(wav.data() + 0, "RIFF", 4);
    std::memcpy(wav.data() + 4, &riff_size, 4);
    std::memcpy(wav.data() + 8, "WAVEfmt ", 8);
    const uint32_t fmt_sz = 16u;
    const uint16_t audio_fmt = 1u; // PCM
    const uint16_t channels = 1u;
    const uint32_t byte_rate = kSampleRate * sizeof(int16_t);
    const uint16_t block_align = sizeof(int16_t);
    const uint16_t bits_per_sample = 16u;
    std::memcpy(wav.data() + 16, &fmt_sz, 4);
    std::memcpy(wav.data() + 20, &audio_fmt, 2);
    std::memcpy(wav.data() + 22, &channels, 2);
    std::memcpy(wav.data() + 24, &kSampleRate, 4);
    std::memcpy(wav.data() + 28, &byte_rate, 4);
    std::memcpy(wav.data() + 32, &block_align, 2);
    std::memcpy(wav.data() + 34, &bits_per_sample, 2);
    std::memcpy(wav.data() + 36, "data", 4);
    std::memcpy(wav.data() + 40, &data_bytes, 4);

    auto* pcm = reinterpret_cast<int16_t*>(wav.data() + 44);
    for (uint32_t i = 0; i < num_samples; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kSampleRate);
        const float attack = std::min(1.0f, t / 0.002f);
        float s = 0.0f;

        if (style == 0) {
            // Skeet / Gamesense crisp metallic bell ping
            const float f0 = (boss_or_hs ? 1760.0f : 1318.5f) * pitch;
            const float env1 = std::exp(-t * (boss_or_hs ? 14.0f : 22.0f));
            const float env2 = std::exp(-t * 48.0f);
            s = 0.55f * std::sin(kTwoPi * f0 * t) * env1
              + 0.28f * std::sin(kTwoPi * (f0 * 2.0f) * t) * env2
              + 0.16f * std::sin(kTwoPi * (f0 * 2.997f) * t) * std::exp(-t * 70.0f);
            if (boss_or_hs) {
                s += 0.35f * std::sin(kTwoPi * (f0 * 1.498f) * t) * std::exp(-t * 12.0f);
            }
        } else if (style == 1) {
            // Valorant-inspired crystalline chord + subtle low thump
            const float f0 = 523.25f * pitch; // C5 base
            const float env = std::exp(-t * (boss_or_hs ? 9.5f : 14.5f));
            const float fm = 0.35f * std::sin(kTwoPi * (f0 * 3.0f) * t) * std::exp(-t * 28.0f);
            s = 0.45f * std::sin(kTwoPi * f0 * t + fm) * env
              + 0.32f * std::sin(kTwoPi * (f0 * 1.498f) * t) * env
              + 0.22f * std::sin(kTwoPi * (f0 * 2.0f) * t) * std::exp(-t * 20.0f);
            if (boss_or_hs) {
                s += 0.45f * std::sin(kTwoPi * (98.0f - 28.0f * t) * t) * std::exp(-t * 14.0f);
            }
        } else if (style == 2) {
            // Crisp Retro Arcade 2-tone coin chime
            const float f_first = 987.77f * pitch;
            const float f_second = 1318.51f * pitch;
            const float f = (t < 0.045f) ? f_first : f_second;
            const float env = std::exp(-std::max(0.0f, t - 0.045f) * (boss_or_hs ? 13.0f : 20.0f));
            const float sq = (std::sin(kTwoPi * f * t) >= 0.0f) ? 1.0f : -1.0f;
            const float sine = std::sin(kTwoPi * f * t);
            s = (0.35f * sq + 0.55f * sine) * env;
        } else {
            // Heavy Tactical Click + Deep Sub-Bass Drop
            const float click = std::sin(kTwoPi * (2200.0f * pitch) * t) * std::exp(-t * 130.0f);
            const float f_sub = boss_or_hs ? (92.0f * std::exp(-t * 4.5f)) : (120.0f * std::exp(-t * 7.0f));
            const float sub = std::sin(kTwoPi * f_sub * t) * std::exp(-t * (boss_or_hs ? 11.0f : 22.0f));
            s = 0.50f * click + 0.85f * sub;
        }

        const float shaped = std::tanh(s * attack * vol * 1.35f);
        pcm[i] = static_cast<int16_t>(std::clamp(shaped, -1.0f, 1.0f) * 32000.0f);
    }
    return wav;
}

bool project_clipped_segment(const Matrix4x4& vm, const Vec3& a, const Vec3& b,
                             float width, float height,
                             Vec2& out_a, Vec2& out_b) noexcept {
    if (!a.is_finite() || !b.is_finite() || !std::isfinite(width) || !std::isfinite(height) || width <= 0 || height <= 0) return false;
    constexpr float kNearW = 0.1f;
    const float wa = vm.m[3][0] * a.x + vm.m[3][1] * a.y + vm.m[3][2] * a.z + vm.m[3][3];
    const float wb = vm.m[3][0] * b.x + vm.m[3][1] * b.y + vm.m[3][2] * b.z + vm.m[3][3];
    if (!std::isfinite(wa) || !std::isfinite(wb) || (wa < kNearW && wb < kNearW)) return false;

    Vec3 pa = a;
    Vec3 pb = b;
    if (wa < kNearW) {
        const float t = (kNearW - wa) / (wb - wa);
        pa = a + (b - a) * t;
    } else if (wb < kNearW) {
        const float t = (kNearW - wb) / (wa - wb);
        pb = b + (a - b) * t;
    }

    if (!world_to_screen_pt(vm, pa, width, height, out_a) ||
        !world_to_screen_pt(vm, pb, width, height, out_b)) return false;
    // Liang-Barsky screen clipping also bounds geometry when a near-plane crossing
    // projects thousands of pixels beyond a screen edge. Use doubles for deltas.
    double lo = 0, hi = 1;
    const double dx = static_cast<double>(out_b.x)-out_a.x, dy = static_cast<double>(out_b.y)-out_a.y;
    auto clip = [&](double p, double q) {
        if (p == 0) return q >= 0;
        const double r = q/p;
        if (p < 0) { if (r > hi) return false; lo = std::max(lo,r); }
        else { if (r < lo) return false; hi = std::min(hi,r); }
        return true;
    };
    if (!clip(-dx,out_a.x) || !clip(dx,width-out_a.x) || !clip(-dy,out_a.y) || !clip(dy,height-out_a.y)) return false;
    const Vec2 base = out_a;
    out_a = {static_cast<float>(base.x+lo*dx),static_cast<float>(base.y+lo*dy)};
    out_b = {static_cast<float>(base.x+hi*dx),static_cast<float>(base.y+hi*dy)};
    return std::isfinite(out_a.x) && std::isfinite(out_a.y) && std::isfinite(out_b.x) && std::isfinite(out_b.y);
}

void on_bullet_fired(const Vec3& start_pos, const Vec3& end_pos,
                     uintptr_t hit_ent, bool headshot_aim, bool is_melee) noexcept {
    std::lock_guard<std::mutex> lk(g_pending_mtx);
    g_last_fire_tp = SteadyClock::now();
    if (hit_ent) g_last_shot_ent = hit_ent;
    if (g_cfg.fx.bullet_tracers && !is_melee && g_pending_tracers.size() < 24) {
        g_pending_tracers.push_back({start_pos, end_pos, hit_ent, headshot_aim, is_melee});
    }
}

void play_preview_sound(bool boss_finisher) noexcept {
    ensure_audio_cache();
    const auto& buf = boss_finisher ? g_boss_wav : g_combo_wavs[2];
    if (buf.size() > 44u) {
        PlaySoundA(reinterpret_cast<LPCSTR>(buf.data()), nullptr,
                   SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
    }
}

void shutdown() noexcept {
    PlaySoundA(nullptr, nullptr, 0);
    clear_runtime_state();
}

void render_atmosphere(ImDrawList* dl, bool in_game, float width, float height) noexcept {
    if (!dl || !in_game || g_cfg.esp.map_light_mode != 3 || !std::isfinite(width) || !std::isfinite(height) || width <= 0 || height <= 0) return;
    const float edge = std::min(width,height)*0.13f;
    const ImU32 blue = IM_COL32(14,22,65,38), purple = IM_COL32(37,12,65,32), clear = IM_COL32(12,16,40,0);
    dl->AddRectFilledMultiColor(ImVec2(0,0),ImVec2(width,edge),blue,purple,clear,clear);
    dl->AddRectFilledMultiColor(ImVec2(0,height-edge),ImVec2(width,height),clear,clear,purple,blue);
    dl->AddRectFilledMultiColor(ImVec2(0,0),ImVec2(edge,height),blue,clear,clear,blue);
    dl->AddRectFilledMultiColor(ImVec2(width-edge,0),ImVec2(width,height),clear,purple,purple,clear);
}

void update_and_render(ImDrawList* dl, const Matrix4x4* vm,
                       const Vec3& local_origin, float local_yaw,
                       bool in_game, float width, float height) noexcept {
    if (!in_game || !dl || !std::isfinite(width) || !std::isfinite(height) || width <= 0 || height <= 0) {
        if (g_counters_init || !g_tracked.empty() || !g_tracers.empty()) {
            clear_runtime_state();
        }
        g_has_frame_tp = false;
        return;
    }

    const auto now = SteadyClock::now();
    float dt = 1.0f / 60.0f;
    if (g_has_frame_tp) {
        dt = std::clamp(std::chrono::duration<float>(now - g_last_frame_tp).count(), 0.001f, 0.05f);
    }
    g_last_frame_tp = now;
    g_has_frame_tp = true;
    g_rainbow_phase = std::fmod(g_rainbow_phase + dt * 0.45f, 1.0f);

    // 1. Drain bullet tracers queued by CreateMove
    uintptr_t recent_shot_ent = 0;
    bool fired_recently = false;
    float fire_age = 99;
    {
        std::lock_guard<std::mutex> lk(g_pending_mtx);
        recent_shot_ent = g_last_shot_ent;
        fire_age = std::chrono::duration<float>(now - g_last_fire_tp).count();
        fired_recently = fire_age < 1.35f;
        for (const auto& pt : g_pending_tracers) {
            if (g_tracers.size() >= 36) g_tracers.erase(g_tracers.begin());
            ActiveTracer tr{};
            tr.start = pt.start;
            tr.end = pt.end;
            tr.lifetime = 0.48f;
            tr.headshot = pt.headshot;
            tr.hue_seed = g_rainbow_phase;
            g_tracers.push_back(tr);
        }
        g_pending_tracers.clear();
    }

    // 2. Poll local player kill counters & scan live enemy slots for exact 3D death locations
    const bool any_kill_fx = g_cfg.fx.kill_beam || g_cfg.fx.sound_enabled || g_cfg.fx.kill_shockwave || g_cfg.fx.kill_tags ||
                             g_cfg.fx.hitmarker || g_cfg.fx.kill_edge_glow || g_cfg.fx.kill_banner ||
                             g_cfg.fx.offscreen_arrows;
    if (any_kill_fx) {
        float tick_interval = 1.0f / 30.0f;
        const uintptr_t lp = g_sdk.get_local_player(tick_interval);
        int delta_kills = 0;
        int delta_hs = 0;
        int delta_melee = 0;

        if (is_plausible_ptr(lp)) {
            const int32_t zk = read_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_checkpointZombieKills_0_);
            const int32_t pzk = read_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_checkpointPZKills);
            const int32_t hs = read_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_checkpointHeadshots);
            const int32_t mk = read_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_checkpointMeleeKills);

            if (!g_counters_init) {
                g_prev_zkills = zk;
                g_prev_pzkills = pzk;
                g_prev_hs = hs;
                g_prev_melee = mk;
                g_counters_init = true;
            } else {
                if (zk > g_prev_zkills) delta_kills += (zk - g_prev_zkills);
                if (pzk > g_prev_pzkills) delta_kills += (pzk - g_prev_pzkills);
                if (hs > g_prev_hs) delta_hs = (hs - g_prev_hs);
                if (mk > g_prev_melee) delta_melee = (mk - g_prev_melee);
                g_prev_zkills = zk;
                g_prev_pzkills = pzk;
                g_prev_hs = hs;
                g_prev_melee = mk;
            }
        }

        ++g_frame_seq;
        const uintptr_t cs_raw = read_mem<uintptr_t>(g_sdk.eng_base + l4d2::rvas::dwClientStateSlot0Ptr);
        int32_t local_idx = -1;
        if (is_plausible_ptr(cs_raw)) {
            const uintptr_t cs = cs_raw + l4d2::engine_offsets::ClientState_Add;
            local_idx = read_mem<int32_t>(cs + l4d2::engine_offsets::ClientState_PlayerSlot) + 1;
        }

        int32_t highest_idx = read_mem<int32_t>(
            g_sdk.cli_base + l4d2::rvas::dwEntityListIface + l4d2::engine_offsets::EntityList_HighestIdx);
        highest_idx = std::clamp(highest_idx, 1, 4095);
        const auto* ent_arr = reinterpret_cast<const CEntInfo32*>(g_sdk.cli_base + l4d2::rvas::dwEntPtrArray);

        for (int idx = 1; idx <= highest_idx; ++idx) {
            if (idx == local_idx) continue;
            const uintptr_t ent = static_cast<uintptr_t>(ent_arr[idx].m_pEntity);
            if (!is_plausible_ptr(ent)) continue;
            if (read_mem<uint8_t>(ent + l4d2::engine_offsets::Entity_m_bDormant)) continue;

            const std::string& cls = g_sdk.resolve_class_name(ent);
            if (cls.empty()) continue;

            int kind = -1;
            const char* lbl = "INFECTED";
            if (cls == "CTerrorPlayer" || cls == "SurvivorBot" ||
                cls == "Smoker" || cls == "Boomer" || cls == "Hunter" ||
                cls == "Spitter" || cls == "Jockey" || cls == "Charger" || cls == "Tank") {
                if (read_mem<uint8_t>(ent + l4d2::netvars::CTerrorPlayer::m_lifeState) != 0) continue;
                if (read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_iHealth) <= 0) continue;
                if (read_mem<uint8_t>(ent + l4d2::netvars::CTerrorPlayer::m_isGhost) != 0) continue;
                if ((cls == "CTerrorPlayer" || cls == "SurvivorBot") &&
                    read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_iTeamNum) != 3) {
                    continue;
                }
                const int32_t zc = read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_zombieClass);
                kind = (zc == 8 || cls == "Tank") ? 2 : 1;
                lbl = special_name(kind == 2 ? 8 : zc);
            } else if (cls == "Witch") {
                if (!g_sdk.is_infected_alive(ent)) continue;
                kind = 3;
                lbl = "WITCH";
            } else if (cls == "Infected") {
                if (!g_sdk.is_infected_alive(ent)) continue;
                kind = 0;
                lbl = "INFECTED";
            } else {
                continue;
            }

            const Vec3 org = read_mem<Vec3>(ent + l4d2::netvars::CTerrorPlayer::m_vecOrigin);
            if (!org.is_finite()) continue;
            if (kind == 0 && org.dist_sq(local_origin) > 2200.0f * 2200.0f) continue;

            auto& slot = g_tracked[idx];
            slot.ent = ent;
            slot.origin = org;
            slot.head = {org.x, org.y, org.z + (kind == 2 ? 64.0f : 52.0f)};
            slot.kind = kind;
            slot.label = lbl;
            slot.last_seen_frame = g_frame_seq;
        }

        // Detect transitions from alive -> dead
        int spawned_from_entities = 0;
        for (auto it = g_tracked.begin(); it != g_tracked.end();) {
            if (it->second.last_seen_frame == g_frame_seq) {
                ++it;
                continue;
            }
            const TrackedEnemy dead = it->second;
            it = g_tracked.erase(it);

            const bool likely_local = (delta_kills > 0) || (delta_hs > 0) || (delta_melee > 0) ||
                                      (dead.ent == recent_shot_ent) ||
                                      (fired_recently && dead.origin.dist_sq(local_origin) < 2200.0f * 2200.0f);
            if (likely_local) {
                const bool is_hs = (delta_hs > 0);
                const bool is_mk = (delta_melee > 0);
                if (delta_hs > 0) --delta_hs;
                if (delta_melee > 0) --delta_melee;
                if (delta_kills > 0) --delta_kills;
                spawn_kill_fx(dead.origin, dead.head, dead.kind, dead.label, is_hs, is_mk);
                ++spawned_from_entities;
            }
        }

        // Fallback if local kill counter incremented for an out-of-range / untracked kill
        if (spawned_from_entities == 0 && (delta_kills > 0 || delta_hs > 0 || delta_melee > 0)) {
            ++g_combo_count;
            g_combo_timer = 3.6f;
            g_combo_pop = 1.0f;
            g_hitmarker_age = 0.0f;
            g_hitmarker_crit = (delta_hs > 0);
            g_edge_flash_age = 0.0f;
            g_edge_flash_col = (delta_hs > 0) ? IM_COL32(255, 205, 55, 255) : float4_to_u32(g_cfg.fx.col_kill);
            trigger_kill_sound(g_combo_count, delta_hs > 0);
        }
    }

    // 3. Advance timers & particle physics
    if (g_combo_timer > 0.0f) {
        g_combo_timer -= dt;
        if (g_combo_timer <= 0.0f) {
            g_combo_timer = 0.0f;
            g_combo_count = 0;
        }
    }
    if (g_combo_pop > 0.0f) g_combo_pop = std::max(0.0f, g_combo_pop - dt * 4.5f);
    if (g_hitmarker_age < 2.0f) g_hitmarker_age += dt;
    if (g_edge_flash_age < 2.0f) g_edge_flash_age += dt;

    // A capped 0.55-second light column: several world-space ribbons taper
    // upwards, giving a real volume silhouette at oblique viewing angles.
    for (size_t i=0; i<g_beams.size();) {
        auto& beam = g_beams[i];
        beam.age += dt;
        if (!g_cfg.fx.kill_beam || beam.age >= 0.55f) {
            g_beams.erase(g_beams.begin()+static_cast<ptrdiff_t>(i)); continue;
        }
        if (vm) {
            const float progress = beam.age/0.55f;
            const float fade = std::sin(std::min(progress*7.0f, kPi*0.5f))*(1-progress)*(1-progress);
            const float rise = 110+100*std::min(progress*4,1.0f);
            const float facing = deg2rad(local_yaw)+kPi*0.5f;
            for (int layer=3; layer>=0; --layer) {
                const float half = 1.5f + layer*4.5f;
                for (int band=0; band<6; ++band) {
                    const float u = band/6.0f, v = (band+1)/6.0f;
                    const Vec3 p{beam.pos.x,beam.pos.y,beam.pos.z+rise*u};
                    const Vec3 q{beam.pos.x,beam.pos.y,beam.pos.z+rise*v};
                    const Vec3 side{std::cos(facing)*half,std::sin(facing)*half,0};
                    Vec2 a{},b{},c{},d{};
                    // Reject near-plane quads; clipped core remains safe and continuous.
                    if (world_to_screen_pt(*vm,p-side,width,height,a) && world_to_screen_pt(*vm,p+side,width,height,b) &&
                        world_to_screen_pt(*vm,q+side*0.45f,width,height,c) && world_to_screen_pt(*vm,q-side*0.45f,width,height,d) &&
                        a.x>=0 && a.x<=width && b.x>=0 && b.x<=width && c.x>=0 && c.x<=width && d.x>=0 && d.x<=width &&
                        a.y>=0 && a.y<=height && b.y>=0 && b.y<=height && c.y>=0 && c.y<=height && d.y>=0 && d.y<=height)
                        dl->AddQuadFilled(ImVec2(a.x,a.y),ImVec2(b.x,b.y),ImVec2(c.x,c.y),ImVec2(d.x,d.y),
                            with_alpha(beam.color,fade*(1-u)*(layer==0 ? 0.32f : 0.07f)));
                }
            }
            Vec2 a{},b{};
            if (project_clipped_segment(*vm,beam.pos,beam.pos+Vec3{0,0,rise},width,height,a,b)) {
                dl->AddLine(ImVec2(a.x,a.y),ImVec2(b.x,b.y),with_alpha(beam.color,fade*0.25f),8);
                dl->AddLine(ImVec2(a.x,a.y),ImVec2(b.x,b.y),with_alpha(IM_COL32(235,250,255,255),fade*0.65f),1);
            }
        }
        ++i;
    }

    const float raw_speed = std::isfinite(g_cfg.stats.speed_2d) ? std::clamp(g_cfg.stats.speed_2d,0.0f,10000.0f) : 0;
    g_display_speed += (raw_speed-g_display_speed)*(1-std::exp(-dt*9));
    if (g_cfg.fx.custom_crosshair) {
        const float target = 5 + std::min(raw_speed/140,4.0f) + std::max(0.0f,1-fire_age/0.16f)*4;
        g_crosshair_gap += (target-g_crosshair_gap)*(1-std::exp(-dt*20));
        const float gap = g_crosshair_gap + std::sin(g_rainbow_phase*kTwoPi*2)*0.35f;
        const ImU32 color = g_cfg.fx.rainbow_mode ? hsv_to_u32(g_rainbow_phase,0.7f,1,1) : IM_COL32(100,235,255,245);
        const ImVec2 center(width*0.5f,height*0.5f);
        for (int i=0;i<4;++i) {
            const float a = i*kPi*0.5f;
            const ImVec2 p(center.x+std::cos(a)*gap,center.y+std::sin(a)*gap);
            const ImVec2 q(center.x+std::cos(a)*(gap+6),center.y+std::sin(a)*(gap+6));
            dl->AddLine(p,q,with_alpha(color,0.16f),6);
            dl->AddLine(p,q,IM_COL32(0,5,12,240),3.5f);
            dl->AddLine(p,q,color,1.3f);
        }
        dl->AddCircleFilled(center,3,IM_COL32(0,4,12,210),12);
        dl->AddCircleFilled(center,1.3f,IM_COL32(235,255,255,255),12);
    }
    if (g_cfg.fx.velocity_hud) {
        const float cx = width*0.5f, y = height*0.79f;
        const float ceiling = std::max(600.0f,g_display_speed*1.1f);
        const float fill = std::clamp(g_display_speed/ceiling,0.0f,1.0f);
        auto speed_color = [](float f) {
            const ImVec4 a = f<0.5f ? ImVec4(0.3f,0.93f,1,1) : ImVec4(0.62f,0.35f,1,1);
            const ImVec4 b = f<0.5f ? ImVec4(0.62f,0.35f,1,1) : ImVec4(1,0.22f,0.66f,1);
            const float t = f<0.5f ? f*2 : (f-0.5f)*2;
            return ImGui::ColorConvertFloat4ToU32(ImVec4(a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t,0.9f));
        };
        auto curve = [&](float f) { const float x = (f-0.5f)*180; return ImVec2(cx+x,y+7*(1-(x*x)/(90*90))); };
        for (int i=0;i<36;++i) {
            const float a = i/36.0f, b = (i+1)/36.0f;
            dl->AddLine(curve(a),curve(b),IM_COL32(8,16,30,180),5);
            if (a<fill) {
                const ImU32 color = speed_color(std::min(g_display_speed/600,1.0f)*a/std::max(fill,0.001f));
                dl->AddLine(curve(a),curve(std::min(b,fill)),with_alpha(color,0.15f),7);
                dl->AddLine(curve(a),curve(std::min(b,fill)),color,2);
            }
        }
        const float peak = std::isfinite(g_cfg.stats.peak_speed_2d) ? std::max(0.0f,g_cfg.stats.peak_speed_2d) : 0;
        const ImVec2 mark = curve(std::clamp(peak/ceiling,0.0f,1.0f));
        dl->AddLine(ImVec2(mark.x,mark.y-4),ImVec2(mark.x,mark.y+4),IM_COL32(240,225,255,180),1);
        char label[64]{}; std::snprintf(label,sizeof(label),"%.0f u/s   |   Peak %.0f",g_display_speed,peak);
        const ImVec2 ts = ImGui::CalcTextSize(label);
        dl->AddText(ImVec2(cx-ts.x*0.5f,y+14),IM_COL32(200,224,245,215),label);
    }

    // 4. Render 3D Bullet Tracers
    if (g_cfg.fx.bullet_tracers && vm) {
        for (size_t i = 0; i < g_tracers.size();) {
            auto& tr = g_tracers[i];
            tr.age += dt;
            if (tr.age >= tr.lifetime) {
                g_tracers.erase(g_tracers.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
            const float a = std::pow(1.0f - tr.age / tr.lifetime, 1.35f);
            Vec2 sa{}, sb{};
            if (project_clipped_segment(*vm, tr.start, tr.end, width, height, sa, sb)) {
                ImU32 glow = g_cfg.fx.rainbow_mode
                    ? hsv_to_u32(tr.hue_seed, 0.90f, 1.0f, a)
                    : float4_to_u32(g_cfg.fx.col_tracer, a);
                if (tr.headshot && !g_cfg.fx.rainbow_mode) {
                    glow = with_alpha(IM_COL32(255, 195, 55, 255), a);
                }
                dl->AddLine(ImVec2(sa.x, sa.y), ImVec2(sb.x, sb.y), with_alpha(glow, a * 0.25f), 5.5f);
                dl->AddLine(ImVec2(sa.x, sa.y), ImVec2(sb.x, sb.y), with_alpha(glow, a * 0.78f), 2.4f);
                dl->AddLine(ImVec2(sa.x, sa.y), ImVec2(sb.x, sb.y), with_alpha(IM_COL32(255, 255, 255, 255), a * 0.92f), 1.0f);

                // Impact spark star
                const float sr = 3.5f + 3.0f * (tr.age / tr.lifetime);
                dl->AddLine(ImVec2(sb.x - sr, sb.y), ImVec2(sb.x + sr, sb.y), with_alpha(glow, a * 0.9f), 1.4f);
                dl->AddLine(ImVec2(sb.x, sb.y - sr), ImVec2(sb.x, sb.y + sr), with_alpha(glow, a * 0.9f), 1.4f);
            }
            ++i;
        }
    } else {
        g_tracers.clear();
    }

    // 5. Render 3D Kill Shockwave Rings
    if (g_cfg.fx.kill_shockwave && vm) {
        for (size_t i = 0; i < g_shockwaves.size();) {
            auto& sw = g_shockwaves[i];
            sw.age += dt;
            if (sw.age >= sw.lifetime) {
                g_shockwaves.erase(g_shockwaves.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
            const float t = sw.age / sw.lifetime;
            const float ease = 1.0f - (1.0f - t) * (1.0f - t);
            const float alpha = 1.0f - t;

            auto draw_ring = [&](float r, float a_mul, float thick) {
                constexpr int kSegs = 24;
                for (int s = 0; s < kSegs; ++s) {
                    const float a0 = static_cast<float>(s) / kSegs * kTwoPi;
                    const float a1 = static_cast<float>(s+1) / kSegs * kTwoPi;
                    const Vec3 p{sw.pos.x+std::cos(a0)*r,sw.pos.y+std::sin(a0)*r,sw.pos.z};
                    const Vec3 q{sw.pos.x+std::cos(a1)*r,sw.pos.y+std::sin(a1)*r,sw.pos.z};
                    Vec2 x{}, y{};
                    if (project_clipped_segment(*vm,p,q,width,height,x,y))
                        dl->AddLine(ImVec2(x.x,x.y),ImVec2(y.x,y.y),with_alpha(sw.color,alpha*a_mul),thick);
                }
            };

            const float r1 = sw.r_start + (sw.r_end - sw.r_start) * ease;
            draw_ring(r1, 0.30f, 4.5f);
            draw_ring(r1, 0.92f, 1.8f);
            if (sw.double_ring) {
                draw_ring(r1 * 0.62f, 0.72f, 1.4f);
            }
            ++i;
        }

        // 6. Render 3D Spark Particles
        for (size_t i = 0; i < g_particles.size();) {
            auto& sp = g_particles[i];
            sp.age += dt;
            if (sp.age >= sp.lifetime) {
                g_particles.erase(g_particles.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
            sp.prev_pos = sp.pos;
            sp.vel.z -= 420.0f * dt;
            sp.pos = sp.pos + sp.vel * dt;

            const float alpha = 1.0f - (sp.age / sp.lifetime);
            Vec2 sa{}, sb{};
            if (project_clipped_segment(*vm, sp.prev_pos, sp.pos, width, height, sa, sb)) {
                dl->AddLine(ImVec2(sa.x, sa.y), ImVec2(sb.x, sb.y), with_alpha(sp.color, alpha * 0.95f), 2.0f);
                dl->AddCircleFilled(ImVec2(sb.x, sb.y), 2.0f, with_alpha(IM_COL32(255, 255, 255, 255), alpha));
            }
            ++i;
        }
    } else {
        g_shockwaves.clear();
        g_particles.clear();
    }

    // 7. Render Floating 3D Kill Tags
    if (g_cfg.fx.kill_tags && vm) {
        for (size_t i = 0; i < g_tags.size();) {
            auto& tg = g_tags[i];
            tg.age += dt;
            if (tg.age >= tg.lifetime) {
                g_tags.erase(g_tags.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
            tg.pos.z += 28.0f * dt;
            const float alpha = std::clamp(1.25f - (tg.age / tg.lifetime) * 1.25f, 0.0f, 1.0f);
            Vec2 sp{};
            if (world_to_screen_pt(*vm, tg.pos, width, height, sp)) {
                const ImVec2 tsz = ImGui::CalcTextSize(tg.text);
                draw_outlined_text(dl, ImVec2(sp.x - tsz.x * 0.5f, sp.y - tsz.y * 0.5f),
                                   with_alpha(tg.color, alpha), tg.text);
            }
            ++i;
        }
    } else {
        g_tags.clear();
    }

    // 8. Off-screen Special Threat Arrows
    if (vm) {
        render_offscreen_arrows(dl, *vm, local_origin, local_yaw, width, height);
    }

    // 9. Kill Screen Edge Vignette Glow (brief translucent border pulse)
    if (g_cfg.fx.kill_edge_glow && g_edge_flash_age < 0.24f) {
        const float a = (1.0f - g_edge_flash_age / 0.24f) * 0.28f;
        const ImU32 c_in = with_alpha(g_edge_flash_col, a);
        const ImU32 c_out = with_alpha(g_edge_flash_col, 0.0f);
        const float bw = 54.0f;
        dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(width, bw), c_in, c_in, c_out, c_out);
        dl->AddRectFilledMultiColor(ImVec2(0, height - bw), ImVec2(width, height), c_out, c_out, c_in, c_in);
        dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(bw, height), c_in, c_out, c_out, c_in);
        dl->AddRectFilledMultiColor(ImVec2(width - bw, 0), ImVec2(width, height), c_out, c_in, c_in, c_out);
    }

    // 10. Dynamic Crosshair Hitmarker
    if (g_cfg.fx.hitmarker && g_hitmarker_age < 0.22f) {
        const float t = g_hitmarker_age / 0.22f;
        const float a = 1.0f - t;
        const float cx = width * 0.5f;
        const float cy = height * 0.5f;
        const float inner = 4.5f + t * 4.5f;
        const float outer = (g_hitmarker_crit ? 14.0f : 10.5f) + t * 5.0f;
        const ImU32 col = g_hitmarker_crit
            ? with_alpha(IM_COL32(255, 75, 95, 255), a)
            : with_alpha(IM_COL32(240, 248, 255, 255), a);
        const float thick = g_hitmarker_crit ? 2.2f : 1.6f;

        dl->AddLine(ImVec2(cx - outer, cy - outer), ImVec2(cx - inner, cy - inner), col, thick);
        dl->AddLine(ImVec2(cx + outer, cy - outer), ImVec2(cx + inner, cy - inner), col, thick);
        dl->AddLine(ImVec2(cx - outer, cy + outer), ImVec2(cx - inner, cy + inner), col, thick);
        dl->AddLine(ImVec2(cx + outer, cy + outer), ImVec2(cx + inner, cy + inner), col, thick);
    }

    // 11. Kill Streak Combo Banner + Upper-Right Killfeed
    if (g_cfg.fx.kill_banner) {
        if (g_combo_count >= 2 && g_combo_timer > 0.0f) {
            const float cx = width * 0.5f;
            const float by = height * 0.5f + 44.0f - g_combo_pop * 6.0f;
            const float a = std::clamp(g_combo_timer * 1.4f, 0.0f, 1.0f);
            const char* title = streak_title(g_combo_count);
            char cbuf[64]{};
            std::snprintf(cbuf, sizeof(cbuf), "%s  x%d", title ? title : "COMBO", g_combo_count);

            const ImVec2 tsz = ImGui::CalcTextSize(cbuf);
            const float pw = std::max(tsz.x + 22.0f, 118.0f);
            const float ph = tsz.y + 13.0f;
            const ImVec2 p0(cx - pw * 0.5f, by);
            const ImVec2 p1(cx + pw * 0.5f, by + ph);

            const ImU32 accent = (g_combo_count >= 5)
                ? with_alpha(IM_COL32(255, 75, 110, 255), a)
                : with_alpha(IM_COL32(56, 189, 248, 255), a);

            dl->AddRectFilled(p0, p1, with_alpha(IM_COL32(11, 16, 26, 255), a * 0.84f), 5.0f);
            dl->AddRect(p0, p1, with_alpha(accent, a * 0.72f), 5.0f, 0, 1.2f);
            draw_outlined_text(dl, ImVec2(cx - tsz.x * 0.5f, by + 4.0f), with_alpha(accent, a), cbuf);

            const float frac = std::clamp(g_combo_timer / 3.6f, 0.0f, 1.0f);
            dl->AddRectFilled(ImVec2(p0.x + 3.0f, p1.y - 3.5f),
                              ImVec2(p0.x + 3.0f + (pw - 6.0f) * frac, p1.y - 1.5f),
                              accent, 1.0f);
        }

        float feed_y = 54.0f;
        for (size_t i = 0; i < g_killfeed.size();) {
            auto& kf = g_killfeed[i];
            kf.age += dt;
            if (kf.age >= kf.lifetime) {
                g_killfeed.erase(g_killfeed.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
            const float a = std::clamp((kf.lifetime - kf.age) * 1.8f, 0.0f, 1.0f);
            const float slide = std::max(0.0f, 1.0f - kf.age * 8.0f) * 28.0f;
            const ImVec2 tsz = ImGui::CalcTextSize(kf.text);
            const float pw = tsz.x + 22.0f;
            const float ph = tsz.y + 8.0f;
            const ImVec2 p0(width - pw - 16.0f + slide, feed_y);
            const ImVec2 p1(p0.x + pw, p0.y + ph);

            dl->AddRectFilled(p0, p1, with_alpha(IM_COL32(12, 17, 27, 255), a * 0.82f), 4.0f);
            dl->AddRectFilled(p0, ImVec2(p0.x + 3.0f, p1.y), with_alpha(kf.accent, a), 2.0f);
            draw_outlined_text(dl, ImVec2(p0.x + 11.0f, p0.y + 4.0f),
                               with_alpha(IM_COL32(238, 245, 255, 255), a), kf.text);
            feed_y += ph + 5.0f;
            ++i;
        }
    } else {
        g_killfeed.clear();
    }
}

}  // namespace suite::fx
