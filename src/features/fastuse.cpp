#include "fastuse.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include "../core/config.hpp"
#include "../core/sdk.hpp"

namespace suite::fastuse {
namespace {

struct DurationCvar {
    const char* name = nullptr;
    float base = 0.0f;
    bool found = false;
    bool applied = false;
};

// Registered by server.dll for the 2026-11-26 Steam build (verified in
// server.dll string table): every timed "use" action that is driven by a
// server ConVar. Pills/adrenaline have no duration ConVar (animation-bound).
DurationCvar g_cvars[] = {
    {"first_aid_kit_use_duration", 0.0f, false, false},
    {"defibrillator_use_duration", 0.0f, false, false},
    {"survivor_revive_duration", 0.0f, false, false},
    {"ammo_pack_use_duration", 0.0f, false, false},
    {"upgrade_pack_use_duration", 0.0f, false, false},
    {"gas_can_use_duration", 0.0f, false, false},
    {"cola_bottles_use_duration", 0.0f, false, false},
};

constexpr float kMinDuration = 0.10f;  // 3 server ticks; below this the use event can be skipped
constexpr uint64_t kProbeIntervalMs = 250;

int g_applied = 0;
int g_last_logged = -1;
uint64_t g_last_probe_ms = 0;

bool wants_scaling() noexcept {
    return g_cfg.move.fast_use && g_cfg.move.fast_use_mult > 1.01f;
}

float target_multiplier() noexcept {
    return std::clamp(g_cfg.move.fast_use_mult, 1.0f, 20.0f);
}

}  // namespace

bool is_host() noexcept {
    return GetModuleHandleA("server.dll") != nullptr;
}

int applied_count() noexcept {
    return g_applied;
}

void reset() noexcept {
    for (auto& c : g_cvars) {
        if (c.applied && c.found) {
            g_sdk.set_convar_float(c.name, c.base);
        }
        c.base = 0.0f;
        c.found = false;
        c.applied = false;
    }
    g_applied = 0;
    g_cfg.stats.fast_use_active = false;
    g_cfg.stats.fast_use_count = 0;
    if (g_last_logged > 0) {
        g_cfg.log("[*] FastUse: host use-duration cvars restored");
        g_last_logged = 0;
    }
}

void tick() noexcept {
    if (g_cfg.unload_requested.load(std::memory_order_relaxed)) {
        reset();
        return;
    }

    if (!wants_scaling()) {
        if (g_applied > 0) reset();
        return;
    }

    const uint64_t now = GetTickCount64();
    if (g_last_probe_ms != 0 && now - g_last_probe_ms < kProbeIntervalMs) {
        return;
    }
    g_last_probe_ms = now;

    // Remote server / menu-only session: server.dll is not in this process.
    if (!is_host() || !g_sdk.cvar_find) {
        if (g_applied > 0) reset();
        return;
    }

    const float mult = target_multiplier();
    int applied = 0;
    for (auto& c : g_cvars) {
        const float cur = g_sdk.get_convar_float(c.name, std::numeric_limits<float>::quiet_NaN());
        if (!std::isfinite(cur)) {
            // Local server not started yet, or the cvar was unregistered.
            if (c.applied) {
                c.base = 0.0f;
                c.found = false;
                c.applied = false;
            }
            continue;
        }

        if (!c.found) {
            c.base = cur;
            c.found = true;
        }

        const float desired = std::clamp(c.base / mult, kMinDuration, c.base);
        if (std::fabs(cur - desired) > 0.002f) {
            g_sdk.set_convar_float(c.name, desired);
        }
        c.applied = true;
        ++applied;
    }

    g_applied = applied;
    g_cfg.stats.fast_use_active = applied > 0;
    g_cfg.stats.fast_use_count = applied;

    if (applied > 0 && g_last_logged != applied) {
        g_cfg.log("[+] FastUse: scaled %d host use-duration cvars by %.2fx", applied, mult);
        g_last_logged = applied;
    }
}

}  // namespace suite::fastuse