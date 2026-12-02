#pragma once

namespace suite::fastuse {

// Host-side "Fast Use" engine: scales the server-owned use-action durations
// (first aid kit / defibrillator / revive / ammo pack / upgrade pack / gas can /
// cola bottles) by writing the live server ConVars through ICvar.
//
// Only meaningful on a local listen server: server.dll must be loaded in the
// same process. On a remote server the cvars do not exist and nothing happens.

// Throttled (250 ms) apply/restore pump. Safe to call every rendered frame.
void tick() noexcept;

// Restores every touched ConVar to its captured original value and clears state.
void reset() noexcept;

// True when server.dll is loaded in this process (local host / listen server).
[[nodiscard]] bool is_host() noexcept;

// Number of server ConVars currently scaled by this module.
[[nodiscard]] int applied_count() noexcept;

}  // namespace suite::fastuse