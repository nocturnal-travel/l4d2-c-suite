#pragma once
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace suite {

struct EspConfig {
    bool enabled = true;
    bool show_survivors = true;
    bool show_specials = true;
    bool show_commons = false;
    bool show_supplies = true;
    bool show_boxes = true;
    int box_style = 0;             // 0: Corner Glow, 1: Full Rounded Glow, 2: Minimal Bracket
    bool box_fill = true;
    bool foot_rings = true;
    bool show_healthbar = true;
    bool show_skeletons = true;
    bool show_snaplines = true;
    float max_supply_dist = 1800.0f;
    float max_common_dist = 1400.0f;

    int map_light_mode = 1;         // 0: Off, 1: Clear Boost (No Fog + Ambient), 2: Fullbright, 3: Cyberpunk Night
    bool override_fov = true;       // Override world camera FOV
    float camera_fov = 105.0f;      // 90 .. 135 deg
    float viewmodel_fov = 68.0f;    // 51 .. 95 deg (cl_viewmodelfovsurvivor)

    float col_survivor[4] = {0.25f, 0.92f, 0.50f, 0.95f};
    float col_special[4]  = {1.00f, 0.52f, 0.12f, 0.95f};
    float col_tank[4]     = {0.96f, 0.15f, 0.24f, 0.98f};
    float col_witch[4]    = {0.88f, 0.35f, 0.96f, 0.95f};
    float col_common[4]   = {0.85f, 0.28f, 0.28f, 0.65f};
    float col_supply[4]   = {0.30f, 0.86f, 0.96f, 0.90f};
};

struct AimbotConfig {
    bool enabled = true;
    bool paused = false;            // Quick pause via F6 hotkey
    bool silent = true;             // Client silent aim (return false from CreateMove)
    bool psilent = true;            // True pSilent via CL_Move bSendPacket choke on fire tick
    bool auto_fire = true;          // Rage full-auto 360° fire when target can be hit
    bool auto_pistol = true;        // Hold left-click rapid fire for semi-auto pistols/magnum
    bool on_fire_only = false;      // If !auto_fire, only lock on firing ticks
    bool use_alt_key = false;       // Optional dedicated key (Mouse5 / XBUTTON2)

    bool engine_prediction = true;  // Run IPrediction + IGameMovement + C_TerrorGun::UpdateSpread
    bool no_recoil = true;          // Compensate predicted m_vecPunchAngle
    bool no_visual_recoil = true;   // Remove camera punch shake during render
    bool no_spread = true;          // Exact L4D2 SharedRandomFloat + UpdateSpread compensation
    bool shotgun_cluster = true;    // Optimize multi-pellet shotgun cluster center
    bool melee_aimbot = true;       // 360° melee auto-lock & auto-swing within reach
    bool auto_reload_instant = true;// Zero-delay IN_RELOAD on 0 clip (skips 0.15s dry-fire lockout)
    bool fast_reload_cancel = true; // Auto Q-Q cancel tail animation the instant clip refills
    bool shotgun_interrupt_reload = true; // Interrupt shotgun single-shell reload immediately when enemies appear
    bool fast_melee_qq = true;      // Q-Q cancel melee swing & bolt-sniper cycle recovery (~1.6x-2x DPS)

    bool force_setup_bones = true;  // Rebuild fresh hitboxes via IClientRenderable::SetupBones
    bool multipoint = true;         // Scan hitbox center + scaled multipoints
    float multipoint_scale = 0.62f; // 0.30 .. 0.85
    bool autowall = true;           // Pierce commons / thin wood / fences / glass
    bool vis_check = true;          // Ray visibility check (combined with autowall)
    bool anti_friendly_fire = true; // Never fire through Survivor teammates
    bool lagcomp_align = true;      // Align cmd->tick_count with target simulation time + lerp
    bool vel_predict = false;       // Legacy linear lead (off by default when lagcomp_align is on)

    bool target_specials = true;
    bool target_tank = true;
    bool target_witch = true;
    bool witch_only_enraged = true;
    bool target_commons = true;
    bool prioritize_specials = true;
    bool rescue_pinned_first = true; // Tier-0 emergency priority for pinning Smoker/Hunter/Jockey/Charger
    bool avoid_close_boomer = false; // Optional: hold fire if Boomer is within splash radius (<135u)

    int hitbox_mode = 2;            // 0: Head, 1: Chest, 2: Smart (Head->Neck->Chest->Pelvis hitscan)
    int priority_mode = 1;          // 0: Closest FOV, 1: Closest Distance / Threat
    float fov = 180.0f;             // Max FOV degrees (180 = full 360° sphere)
    float smooth = 4.0f;            // Used when !silent
    float max_dist = 3200.0f;
    bool draw_fov = true;
    bool draw_target_line = true;
};

struct AntiAimConfig {
    bool enabled = true;
    int pitch_mode = 1;             // 0: Off, 1: Down (+89°), 2: Up (-89°), 3: Zero
    int yaw_mode = 1;               // 0: Off, 1: Spinbot, 2: Fast Jitter, 3: Backward + Jitter
    float spin_speed = 37.0f;       // Degrees per tick (30 tick -> ~1110 deg/s)
    float jitter_range = 65.0f;     // Degrees for jitter modes
    int fakelag_choke = 0;          // Extra choked ticks (0..6) on non-firing ticks
    bool thirdperson = false;       // Toggleable via menu or F5 hotkey
    float thirdperson_dist = 120.0f;
};

struct MovementConfig {
    bool bhop_enabled = true;
    bool auto_strafe = true;
    int strafe_mode = 0;            // 0: Omni-Directional (CS:GO Rage WASD full air control), 1: Speed Focus (90°)
    bool crouch_bhop = false;       // Optional air-duck (off by default to prevent stair/slope crouch-land slowdown)
    bool fast_ladder = true;        // 45° diagonal ladder climb (~1.414x speed, 100% server-legal)
    bool anti_slow = true;          // Auto-bhop + omni-strafe over hit-slow, <40HP limp, mud/water & heavy carry
    bool ground_prestrafe = false;  // Off by default; only kicks in on deliberate turns (>2.5 deg/tick)
    bool fast_stop = true;          // Zero-overshoot counter-strafe brake when releasing WASD on ground
    bool edge_jump = true;
    float strafe_aggressiveness = 1.0f; // Turn authority (1.0 = full 73.33 u/s CS:GO Rage air carving)

    bool speedhack_enabled = true;  // CL_Move multi-tick movement speed multiplier + m_flNextCmdTime clear
    bool speedhack_always_on = false;
    int speedhack_key = 0;          // 0: Left Shift, 1: Mouse4, 2: CapsLock, 3: Left Alt, 4: V
    float speedhack_factor = 3.0f;  // 1.05 .. 8.00x (supports subtle closet multipliers)

    bool airstuck_enabled = false;  // Hold key to freeze mid-air
    bool airstuck_air_only = true;
    int airstuck_key = 4;           // Default 'V'

    bool auto_revive = true;        // Silent 360° auto-revive at max server +use radius
    bool use_heal_latch = true;     // Auto-hold revive/medkit/defib until progress finishes
    bool finish_weapon_swap = true; // Zero-tick switch back to combat weapon when revive/heal completes

    bool fast_use = false;          // Host-only: scale server use-action ConVars (true FastUse)
    float fast_use_mult = 5.0f;     // 1.0 .. 20.0, duration = base / multiplier
};

struct DebugOverlayConfig {
    bool show_hitboxes = false;     // Draw scanned target hitbox 3D boxes
    bool show_aim_point = true;     // Draw exact locked hitbox point & penetration tag
    bool show_aa_indicator = true;  // Draw real Anti-Aim yaw compass near crosshair
};

struct FxConfig {
    bool sound_enabled = true;      // Procedural in-memory WAV kill audio
    int sound_style = 0;            // 0: Skeet Metallic, 1: Valorant Crystal, 2: Retro Arcade, 3: Heavy Bass
    bool combo_pitch = true;        // Ascending pentatonic pitch on kill streaks
    float sound_volume = 0.72f;     // 0.10 .. 1.00
    bool mute_gunshots = false;     // Mute weapon gunfire via IEngineSound::EmitSound VMT hook
    bool mute_local_only = false;   // When mute_gunshots is on, only mute local player's own shots

    bool kill_beam = true;
    bool custom_crosshair = true;
    bool velocity_hud = true;
    bool bullet_tracers = true;     // 3D glowing neon bullet tracers
    bool kill_shockwave = true;     // 3D expanding shockwave rings + spark burst on kill
    bool kill_tags = true;          // Floating 3D kill/headshot tags
    bool hitmarker = true;          // Animated crosshair hitmarker X
    bool kill_edge_glow = true;     // Subtle translucent border pulse on kill
    bool kill_banner = true;        // Combo streak pill & upper-right killfeed
    bool offscreen_arrows = true;   // Directional threat chevrons for off-screen Specials/Tank/Witch
    bool rainbow_mode = false;      // RGB cycling for tracers & kill FX

    float col_tracer[4] = {0.22f, 0.78f, 1.00f, 0.95f};
    float col_kill[4]   = {0.25f, 0.95f, 0.65f, 0.95f};
};

struct RadarConfig {
    bool enabled = true;
    float size_px = 230.0f;
    float range_units = 1800.0f;
    bool show_commons = true;
    bool show_supplies = true;
    float bg_alpha = 0.72f;
};

struct UiConfig {
    bool menu_open = true;
    bool show_watermark = true;
    bool debug_console = false;
    int active_profile = 0;
};

struct DebugHitboxSnap {
    float cx = 0.0f, cy = 0.0f, cz = 0.0f;
    float radius = 6.0f;
    int hitgroup = 0;
    bool chosen = false;
};

struct TelemetryState {
    bool in_game = false;
    int local_hp = 0;
    float local_temp_hp = 0.0f;
    float speed_2d = 0.0f;
    float peak_speed_2d = 0.0f;
    int special_count = 0;
    int common_count = 0;
    int esp_actor_count = 0;
    int esp_survivor_count = 0;
    bool esp_has_vm = false;
    bool aim_trace_ok = false;
    char aim_wep_class[32]{};

    float weapon_spread_deg = 0.0f;
    float predicted_spread_deg = 0.0f;
    int weapon_pellets = 1;
    bool prediction_ok = false;
    bool psilent_active = false;
    bool last_shot_penetrated = false;
    int last_pen_count = 0;
    float aa_real_yaw = 0.0f;
    float aa_real_pitch = 0.0f;
    int choked_ticks = 0;

    bool aim_has_target = false;
    float aim_target_x = 0.0f;
    float aim_target_y = 0.0f;
    float aim_target_z = 0.0f;
    char aim_target_label[48]{};

    int debug_hb_count = 0;
    std::array<DebugHitboxSnap, 24> debug_hbs{};

    bool speedhack_active = false;
    bool airstuck_active = false;
    float active_speed_factor = 1.0f;
    bool fast_use_active = false;
    int fast_use_count = 0;
    bool cl_move_hooked = false;
    bool sound_hooked = false;
    uint32_t cl_move_addr = 0;

    uint32_t cli_base = 0;
    uint32_t eng_base = 0;
    uint32_t cm_vtable = 0;
    uint32_t d3d_device = 0;
    uint32_t surface_inst = 0;
};

class AppConfig {
public:
    EspConfig esp;
    AimbotConfig aim;
    AntiAimConfig aa;
    DebugOverlayConfig dbg;
    FxConfig fx;
    MovementConfig move;
    RadarConfig radar;
    UiConfig ui;
    TelemetryState stats;

    std::atomic<bool> unload_requested{false};
    std::wstring dll_dir;

    void apply_rage_preset() {
        aim.enabled = true;
        aim.paused = false;
        aim.silent = true;
        aim.psilent = true;
        aim.auto_fire = true;
        aim.auto_pistol = true;
        aim.on_fire_only = false;
        aim.use_alt_key = false;
        aim.engine_prediction = true;
        aim.no_recoil = true;
        aim.no_visual_recoil = true;
        aim.no_spread = true;
        aim.shotgun_cluster = true;
        aim.melee_aimbot = true;
        aim.auto_reload_instant = true;
        aim.fast_reload_cancel = true;
        aim.shotgun_interrupt_reload = true;
        aim.fast_melee_qq = true;
        aim.force_setup_bones = true;
        aim.multipoint = true;
        aim.multipoint_scale = 0.62f;
        aim.autowall = true;
        aim.vis_check = true;
        aim.anti_friendly_fire = true;
        aim.lagcomp_align = true;
        aim.vel_predict = false;
        aim.target_specials = true;
        aim.target_tank = true;
        aim.target_witch = true;
        aim.witch_only_enraged = true;
        aim.target_commons = true;
        aim.prioritize_specials = true;
        aim.rescue_pinned_first = true;
        aim.hitbox_mode = 2;
        aim.priority_mode = 1;
        aim.fov = 180.0f;
        aim.max_dist = 3200.0f;

        aa.enabled = true;
        aa.pitch_mode = 1;
        aa.yaw_mode = 1;
        aa.spin_speed = 37.0f;
        move.speedhack_enabled = true;
        move.speedhack_always_on = false;
        move.ground_prestrafe = false;
        move.fast_stop = true;
        log("[+] Applied Rage Spinbot preset");
    }

    void apply_legit_preset() {
        aim.enabled = true;
        aim.paused = false;
        aim.silent = false;
        aim.psilent = false;
        aim.auto_fire = false;
        aim.auto_pistol = true;
        aim.on_fire_only = true;
        aim.use_alt_key = false;
        aim.engine_prediction = true;
        aim.no_recoil = true;
        aim.no_visual_recoil = false;
        aim.no_spread = false;
        aim.shotgun_cluster = false;
        aim.melee_aimbot = false;
        aim.auto_reload_instant = true;
        aim.shotgun_interrupt_reload = false;
        aim.fast_melee_qq = false;
        aim.force_setup_bones = true;
        aim.multipoint = false;
        aim.autowall = false;
        aim.vis_check = true;
        aim.anti_friendly_fire = true;
        aim.lagcomp_align = true;
        aim.vel_predict = false;
        aim.target_specials = true;
        aim.target_tank = true;
        aim.target_witch = true;
        aim.witch_only_enraged = true;
        aim.target_commons = false;
        aim.hitbox_mode = 0;
        aim.priority_mode = 0;
        aim.fov = 18.0f;
        aim.smooth = 4.5f;

        aa.enabled = false;
        aa.thirdperson = false;
        aim.fast_reload_cancel = false;
        move.ground_prestrafe = false;
        move.speedhack_enabled = false;
        move.speedhack_always_on = false;
        log("[+] Applied Legit preset");
    }

    void log(const char* fmt, ...) {
        char buf[512]{};
        va_list ap;
        va_start(ap, fmt);
        std::vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);

        std::lock_guard<std::mutex> lk(log_mtx_);
        if (logs_.size() >= 120) {
            logs_.erase(logs_.begin());
        }
        logs_.emplace_back(buf);
        if (ui.debug_console) {
            std::printf("%s\n", buf);
        }
    }

    std::vector<std::string> copy_logs() {
        std::lock_guard<std::mutex> lk(log_mtx_);
        return logs_;
    }

    bool save(int profile_idx) {
        std::error_code ec;
        const auto path = config_path(profile_idx, ec);
        if (ec) return profile_error("resolve", path);
        const auto dir = path.parent_path();
        std::filesystem::create_directories(dir, ec);
        if (ec) return profile_error("create directory for", path);

        // Each writer owns its staging directory until the replacement completes.
        std::filesystem::path staging;
        for (int slot = 0; slot < 32; ++slot) {
            staging = dir / (".profile-save-" + std::to_string(slot));
            if (std::filesystem::create_directory(staging, ec)) break;
            if (ec) return profile_error("stage", path);
            staging.clear();
        }
        if (staging.empty()) return profile_error("stage", path);

        const auto temporary = staging / path.filename();
        std::ofstream file(temporary);
        file.imbue(std::locale::classic());
        file << std::setprecision(std::numeric_limits<float>::max_digits10);
        profile_fields([&](const char* key, const auto& value) {
            file << key << '=';
            write_value(file, value);
            file << '\n';
        });
        file.close();

        bool saved = !file.fail();
        if (saved) {
            std::filesystem::rename(temporary, path, ec);
            saved = !ec;
        }
        std::filesystem::remove(temporary, ec);
        std::filesystem::remove(staging, ec);

        if (!saved) return profile_error("save", path);
        log("[+] Saved config to %s", path.filename().string().c_str());
        return true;
    }

    bool load(int profile_idx) {
        std::error_code ec;
        const auto path = config_path(profile_idx, ec);
        if (ec) return profile_error("resolve", path);
        std::ifstream file(path);
        if (!file) return profile_error("open", path);

        std::unordered_map<std::string, std::string> values;
        std::string line;
        while (std::getline(file, line)) {
            std::string_view entry = line;
            if (entry.starts_with("\xEF\xBB\xBF")) entry.remove_prefix(3);
            entry = trim(entry);
            if (entry.empty() || entry.front() == '#' || entry.front() == ';') continue;
            const auto eq = entry.find('=');
            if (eq == std::string_view::npos) continue;
            values.insert_or_assign(std::string(trim(entry.substr(0, eq))),
                                    std::string(trim(entry.substr(eq + 1))));
        }
        if (file.bad() || !file.eof()) return profile_error("read", path);

        int invalid_values = 0;
        profile_fields([&](const char* key, auto& value) {
            const auto found = values.find(key);
            if (found != values.end() && !parse_value(found->second, value)) ++invalid_values;
        });
        if (invalid_values) {
            log("[!] Ignored %d invalid value(s) in %s", invalid_values, path.filename().string().c_str());
        }
        log("[+] Loaded config %s", path.filename().string().c_str());
        return true;
    }

private:
    std::filesystem::path config_path(int profile_idx, std::error_code& ec) const {
        const auto dir = dll_dir.empty()
            ? std::filesystem::current_path(ec)
            : std::filesystem::path(dll_dir);
        static constexpr const char* names[] = {"rage.ini", "legit.ini", "speedrun.ini"};
        const int index = profile_idx >= 0 && profile_idx < 3 ? profile_idx : 0;
        return dir / "configs" / names[index];
    }

    bool profile_error(const char* action, const std::filesystem::path& path) {
        log("[-] Failed to %s config %s", action, path.filename().string().c_str());
        return false;
    }

    static std::string_view trim(std::string_view text) {
        constexpr std::string_view whitespace = " \t\r\n";
        const auto first = text.find_first_not_of(whitespace);
        if (first == std::string_view::npos) return {};
        return text.substr(first, text.find_last_not_of(whitespace) - first + 1);
    }

    static bool parse_value(std::string_view text, bool& value) {
        if (text == "1" || text == "true") {
            value = true;
        } else if (text == "0" || text == "false") {
            value = false;
        } else {
            return false;
        }
        return true;
    }

    template <typename Number>
    static bool parse_value(std::string_view text, Number& value) {
        if (text.starts_with('+')) {
            text.remove_prefix(1);
            if (text.starts_with('-')) return false;
        }
        if (text.empty()) return false;
        Number parsed{};
        const auto end = text.data() + text.size();
        const auto result = std::from_chars(text.data(), end, parsed);
        if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(parsed)) return false;
        value = parsed;
        return true;
    }

    static bool parse_value(std::string_view text, float (&value)[4]) {
        float parsed[4]{};
        for (int i = 0; i < 4; ++i) {
            const auto comma = text.find(',');
            if ((comma == std::string_view::npos) != (i == 3)) return false;
            if (!parse_value(trim(text.substr(0, comma)), parsed[i]) ||
                parsed[i] < 0.0f || parsed[i] > 1.0f) {
                return false;
            }
            if (comma != std::string_view::npos) text.remove_prefix(comma + 1);
        }
        for (int i = 0; i < 4; ++i) value[i] = parsed[i];
        return true;
    }

    template <typename Value>
    static void write_value(std::ostream& file, const Value& value) {
        file << value;
    }

    static void write_value(std::ostream& file, const float (&rgba)[4]) {
        file << rgba[0] << ',' << rgba[1] << ',' << rgba[2] << ',' << rgba[3];
    }

    template <typename Field>
    void profile_fields(Field&& field) {
        field("esp.enabled", esp.enabled);
        field("esp.survivors", esp.show_survivors);
        field("esp.specials", esp.show_specials);
        field("esp.commons", esp.show_commons);
        field("esp.supplies", esp.show_supplies);
        field("esp.boxes", esp.show_boxes);
        field("esp.box_style", esp.box_style);
        field("esp.box_fill", esp.box_fill);
        field("esp.foot_rings", esp.foot_rings);
        field("esp.healthbar", esp.show_healthbar);
        field("esp.skeletons", esp.show_skeletons);
        field("esp.snaplines", esp.show_snaplines);
        field("esp.max_supply_dist", esp.max_supply_dist);
        field("esp.max_common_dist", esp.max_common_dist);
        field("esp.map_light", esp.map_light_mode);
        field("esp.override_fov", esp.override_fov);
        field("esp.camera_fov", esp.camera_fov);
        field("esp.vm_fov", esp.viewmodel_fov);
        field("esp.color_survivor", esp.col_survivor);
        field("esp.color_special", esp.col_special);
        field("esp.color_tank", esp.col_tank);
        field("esp.color_witch", esp.col_witch);
        field("esp.color_common", esp.col_common);
        field("esp.color_supply", esp.col_supply);
        field("aim.enabled", aim.enabled);
        field("aim.silent", aim.silent);
        field("aim.psilent", aim.psilent);
        field("aim.auto_fire", aim.auto_fire);
        field("aim.auto_pistol", aim.auto_pistol);
        field("aim.on_fire_only", aim.on_fire_only);
        field("aim.use_alt_key", aim.use_alt_key);
        field("aim.engine_prediction", aim.engine_prediction);
        field("aim.no_recoil", aim.no_recoil);
        field("aim.no_visual_recoil", aim.no_visual_recoil);
        field("aim.no_spread", aim.no_spread);
        field("aim.shotgun_cluster", aim.shotgun_cluster);
        field("aim.melee_aimbot", aim.melee_aimbot);
        field("aim.auto_reload_instant", aim.auto_reload_instant);
        field("aim.fast_reload_cancel", aim.fast_reload_cancel);
        field("aim.shotgun_interrupt", aim.shotgun_interrupt_reload);
        field("aim.fast_melee_qq", aim.fast_melee_qq);
        field("aim.force_setup_bones", aim.force_setup_bones);
        field("aim.multipoint", aim.multipoint);
        field("aim.multipoint_scale", aim.multipoint_scale);
        field("aim.autowall", aim.autowall);
        field("aim.vis_check", aim.vis_check);
        field("aim.anti_ff", aim.anti_friendly_fire);
        field("aim.lagcomp", aim.lagcomp_align);
        field("aim.vel_predict", aim.vel_predict);
        field("aim.specials", aim.target_specials);
        field("aim.tank", aim.target_tank);
        field("aim.witch", aim.target_witch);
        field("aim.witch_enraged", aim.witch_only_enraged);
        field("aim.commons", aim.target_commons);
        field("aim.prio_specials", aim.prioritize_specials);
        field("aim.rescue_pinned", aim.rescue_pinned_first);
        field("aim.avoid_boomer", aim.avoid_close_boomer);
        field("aim.hitbox", aim.hitbox_mode);
        field("aim.prio_mode", aim.priority_mode);
        field("aim.fov", aim.fov);
        field("aim.smooth", aim.smooth);
        field("aim.max_dist", aim.max_dist);
        field("aim.draw_fov", aim.draw_fov);
        field("aim.draw_line", aim.draw_target_line);
        field("aa.enabled", aa.enabled);
        field("aa.pitch", aa.pitch_mode);
        field("aa.yaw", aa.yaw_mode);
        field("aa.spin_speed", aa.spin_speed);
        field("aa.jitter", aa.jitter_range);
        field("aa.fakelag", aa.fakelag_choke);
        field("aa.thirdperson", aa.thirdperson);
        field("aa.tp_dist", aa.thirdperson_dist);
        field("dbg.hitboxes", dbg.show_hitboxes);
        field("dbg.aim_point", dbg.show_aim_point);
        field("dbg.aa_indicator", dbg.show_aa_indicator);
        field("fx.sound", fx.sound_enabled);
        field("fx.sound_style", fx.sound_style);
        field("fx.combo_pitch", fx.combo_pitch);
        field("fx.sound_vol", fx.sound_volume);
        field("fx.mute_gunshots", fx.mute_gunshots);
        field("fx.mute_local_only", fx.mute_local_only);
        field("fx.kill_beam", fx.kill_beam);
        field("fx.custom_crosshair", fx.custom_crosshair);
        field("fx.velocity_hud", fx.velocity_hud);
        field("fx.tracers", fx.bullet_tracers);
        field("fx.shockwave", fx.kill_shockwave);
        field("fx.tags", fx.kill_tags);
        field("fx.hitmarker", fx.hitmarker);
        field("fx.edge_glow", fx.kill_edge_glow);
        field("fx.banner", fx.kill_banner);
        field("fx.arrows", fx.offscreen_arrows);
        field("fx.rainbow", fx.rainbow_mode);
        field("fx.color_tracer", fx.col_tracer);
        field("fx.color_kill", fx.col_kill);
        field("move.bhop", move.bhop_enabled);
        field("move.strafe", move.auto_strafe);
        field("move.strafe_mode", move.strafe_mode);
        field("move.crouch_bhop", move.crouch_bhop);
        field("move.fast_ladder", move.fast_ladder);
        field("move.anti_slow", move.anti_slow);
        field("move.ground_prestrafe", move.ground_prestrafe);
        field("move.fast_stop", move.fast_stop);
        field("move.edgejump", move.edge_jump);
        field("move.strafe_aggr", move.strafe_aggressiveness);
        field("move.speedhack", move.speedhack_enabled);
        field("move.speedhack_always", move.speedhack_always_on);
        field("move.speedhack_key", move.speedhack_key);
        field("move.speedhack_factor", move.speedhack_factor);
        field("move.airstuck", move.airstuck_enabled);
        field("move.airstuck_air", move.airstuck_air_only);
        field("move.airstuck_key", move.airstuck_key);
        field("move.auto_revive", move.auto_revive);
        field("move.use_heal_latch", move.use_heal_latch);
        field("move.finish_swap", move.finish_weapon_swap);
        field("move.fast_use", move.fast_use);
        field("move.fast_use_mult", move.fast_use_mult);
        field("radar.enabled", radar.enabled);
        field("radar.size", radar.size_px);
        field("radar.range", radar.range_units);
        field("radar.commons", radar.show_commons);
        field("radar.supplies", radar.show_supplies);
        field("radar.alpha", radar.bg_alpha);
        field("ui.watermark", ui.show_watermark);
    }

    std::mutex log_mtx_;
    std::vector<std::string> logs_;
};

inline AppConfig g_cfg;

}  // namespace suite
