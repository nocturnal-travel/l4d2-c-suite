#pragma once
#include <array>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

namespace suite {

struct EspConfig {
    bool enabled = true;
    bool show_survivors = true;
    bool show_specials = true;
    bool show_commons = false;
    bool show_supplies = true;
    bool show_boxes = true;
    bool show_healthbar = true;
    bool show_skeletons = true;
    bool show_snaplines = true;
    float max_supply_dist = 1800.0f;
    float max_common_dist = 1400.0f;

    int map_light_mode = 1;         // 0: Off, 1: Clear Boost (No Fog + Ambient), 2: Fullbright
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

    std::filesystem::path config_path(int profile_idx) const {
        std::filesystem::path dir = dll_dir.empty()
            ? std::filesystem::current_path()
            : std::filesystem::path(dll_dir);
        dir /= "configs";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        static const char* kNames[3] = {"rage.ini", "legit.ini", "speedrun.ini"};
        const int idx = (profile_idx >= 0 && profile_idx < 3) ? profile_idx : 0;
        return dir / kNames[idx];
    }

    bool save(int profile_idx) {
        const auto p = config_path(profile_idx);
        std::ofstream f(p);
        if (!f.is_open()) return false;
        f << "esp.enabled=" << esp.enabled << "\n"
          << "esp.survivors=" << esp.show_survivors << "\n"
          << "esp.specials=" << esp.show_specials << "\n"
          << "esp.commons=" << esp.show_commons << "\n"
          << "esp.supplies=" << esp.show_supplies << "\n"
          << "esp.boxes=" << esp.show_boxes << "\n"
          << "esp.healthbar=" << esp.show_healthbar << "\n"
          << "esp.skeletons=" << esp.show_skeletons << "\n"
          << "esp.snaplines=" << esp.show_snaplines << "\n"
          << "esp.max_supply_dist=" << esp.max_supply_dist << "\n"
          << "esp.max_common_dist=" << esp.max_common_dist << "\n"
          << "esp.map_light=" << esp.map_light_mode << "\n"
          << "esp.override_fov=" << esp.override_fov << "\n"
          << "esp.camera_fov=" << esp.camera_fov << "\n"
          << "esp.vm_fov=" << esp.viewmodel_fov << "\n"
          << "aim.enabled=" << aim.enabled << "\n"
          << "aim.silent=" << aim.silent << "\n"
          << "aim.psilent=" << aim.psilent << "\n"
          << "aim.auto_fire=" << aim.auto_fire << "\n"
          << "aim.auto_pistol=" << aim.auto_pistol << "\n"
          << "aim.on_fire_only=" << aim.on_fire_only << "\n"
          << "aim.use_alt_key=" << aim.use_alt_key << "\n"
          << "aim.engine_prediction=" << aim.engine_prediction << "\n"
          << "aim.no_recoil=" << aim.no_recoil << "\n"
          << "aim.no_visual_recoil=" << aim.no_visual_recoil << "\n"
          << "aim.no_spread=" << aim.no_spread << "\n"
          << "aim.shotgun_cluster=" << aim.shotgun_cluster << "\n"
          << "aim.melee_aimbot=" << aim.melee_aimbot << "\n"
          << "aim.auto_reload_instant=" << aim.auto_reload_instant << "\n"
          << "aim.fast_reload_cancel=" << aim.fast_reload_cancel << "\n"
          << "aim.shotgun_interrupt=" << aim.shotgun_interrupt_reload << "\n"
          << "aim.fast_melee_qq=" << aim.fast_melee_qq << "\n"
          << "aim.force_setup_bones=" << aim.force_setup_bones << "\n"
          << "aim.multipoint=" << aim.multipoint << "\n"
          << "aim.multipoint_scale=" << aim.multipoint_scale << "\n"
          << "aim.autowall=" << aim.autowall << "\n"
          << "aim.vis_check=" << aim.vis_check << "\n"
          << "aim.anti_ff=" << aim.anti_friendly_fire << "\n"
          << "aim.lagcomp=" << aim.lagcomp_align << "\n"
          << "aim.vel_predict=" << aim.vel_predict << "\n"
          << "aim.specials=" << aim.target_specials << "\n"
          << "aim.tank=" << aim.target_tank << "\n"
          << "aim.witch=" << aim.target_witch << "\n"
          << "aim.witch_enraged=" << aim.witch_only_enraged << "\n"
          << "aim.commons=" << aim.target_commons << "\n"
          << "aim.prio_specials=" << aim.prioritize_specials << "\n"
          << "aim.rescue_pinned=" << aim.rescue_pinned_first << "\n"
          << "aim.avoid_boomer=" << aim.avoid_close_boomer << "\n"
          << "aim.hitbox=" << aim.hitbox_mode << "\n"
          << "aim.prio_mode=" << aim.priority_mode << "\n"
          << "aim.fov=" << aim.fov << "\n"
          << "aim.smooth=" << aim.smooth << "\n"
          << "aim.max_dist=" << aim.max_dist << "\n"
          << "aim.draw_fov=" << aim.draw_fov << "\n"
          << "aim.draw_line=" << aim.draw_target_line << "\n"
          << "aa.enabled=" << aa.enabled << "\n"
          << "aa.pitch=" << aa.pitch_mode << "\n"
          << "aa.yaw=" << aa.yaw_mode << "\n"
          << "aa.spin_speed=" << aa.spin_speed << "\n"
          << "aa.jitter=" << aa.jitter_range << "\n"
          << "aa.fakelag=" << aa.fakelag_choke << "\n"
          << "aa.thirdperson=" << aa.thirdperson << "\n"
          << "aa.tp_dist=" << aa.thirdperson_dist << "\n"
          << "dbg.hitboxes=" << dbg.show_hitboxes << "\n"
          << "dbg.aim_point=" << dbg.show_aim_point << "\n"
          << "dbg.aa_indicator=" << dbg.show_aa_indicator << "\n"
          << "fx.sound=" << fx.sound_enabled << "\n"
          << "fx.sound_style=" << fx.sound_style << "\n"
          << "fx.combo_pitch=" << fx.combo_pitch << "\n"
          << "fx.sound_vol=" << fx.sound_volume << "\n"
          << "fx.mute_gunshots=" << fx.mute_gunshots << "\n"
          << "fx.mute_local_only=" << fx.mute_local_only << "\n"
          << "fx.tracers=" << fx.bullet_tracers << "\n"
          << "fx.shockwave=" << fx.kill_shockwave << "\n"
          << "fx.tags=" << fx.kill_tags << "\n"
          << "fx.hitmarker=" << fx.hitmarker << "\n"
          << "fx.edge_glow=" << fx.kill_edge_glow << "\n"
          << "fx.banner=" << fx.kill_banner << "\n"
          << "fx.arrows=" << fx.offscreen_arrows << "\n"
          << "fx.rainbow=" << fx.rainbow_mode << "\n"
          << "move.bhop=" << move.bhop_enabled << "\n"
          << "move.strafe=" << move.auto_strafe << "\n"
          << "move.strafe_mode=" << move.strafe_mode << "\n"
          << "move.crouch_bhop=" << move.crouch_bhop << "\n"
          << "move.fast_ladder=" << move.fast_ladder << "\n"
          << "move.anti_slow=" << move.anti_slow << "\n"
          << "move.ground_prestrafe=" << move.ground_prestrafe << "\n"
          << "move.fast_stop=" << move.fast_stop << "\n"
          << "move.edgejump=" << move.edge_jump << "\n"
          << "move.strafe_aggr=" << move.strafe_aggressiveness << "\n"
          << "move.speedhack=" << move.speedhack_enabled << "\n"
          << "move.speedhack_always=" << move.speedhack_always_on << "\n"
          << "move.speedhack_key=" << move.speedhack_key << "\n"
          << "move.speedhack_factor=" << move.speedhack_factor << "\n"
          << "move.airstuck=" << move.airstuck_enabled << "\n"
          << "move.airstuck_air=" << move.airstuck_air_only << "\n"
          << "move.airstuck_key=" << move.airstuck_key << "\n"
          << "radar.enabled=" << radar.enabled << "\n"
          << "radar.size=" << radar.size_px << "\n"
          << "radar.range=" << radar.range_units << "\n"
          << "radar.commons=" << radar.show_commons << "\n"
          << "radar.supplies=" << radar.show_supplies << "\n"
          << "radar.alpha=" << radar.bg_alpha << "\n"
          << "ui.watermark=" << ui.show_watermark << "\n";
        log("[+] Saved config to %s", p.filename().string().c_str());
        return true;
    }

    bool load(int profile_idx) {
        const auto p = config_path(profile_idx);
        std::ifstream f(p);
        if (!f.is_open()) return false;
        std::string line;
        while (std::getline(f, line)) {
            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            const std::string k = line.substr(0, eq);
            const std::string v = line.substr(eq + 1);
            auto as_b = [&]() { return v == "1" || v == "true"; };
            auto as_i = [&]() { return std::atoi(v.c_str()); };
            auto as_f = [&]() { return std::strtof(v.c_str(), nullptr); };

            if (k == "esp.enabled") esp.enabled = as_b();
            else if (k == "esp.survivors") esp.show_survivors = as_b();
            else if (k == "esp.specials") esp.show_specials = as_b();
            else if (k == "esp.commons") esp.show_commons = as_b();
            else if (k == "esp.supplies") esp.show_supplies = as_b();
            else if (k == "esp.boxes") esp.show_boxes = as_b();
            else if (k == "esp.healthbar") esp.show_healthbar = as_b();
            else if (k == "esp.skeletons") esp.show_skeletons = as_b();
            else if (k == "esp.snaplines") esp.show_snaplines = as_b();
            else if (k == "esp.max_supply_dist") esp.max_supply_dist = as_f();
            else if (k == "esp.max_common_dist") esp.max_common_dist = as_f();
            else if (k == "esp.map_light") esp.map_light_mode = as_i();
            else if (k == "esp.override_fov") esp.override_fov = as_b();
            else if (k == "esp.camera_fov") esp.camera_fov = as_f();
            else if (k == "esp.vm_fov") esp.viewmodel_fov = as_f();
            else if (k == "aim.enabled") aim.enabled = as_b();
            else if (k == "aim.silent") aim.silent = as_b();
            else if (k == "aim.psilent") aim.psilent = as_b();
            else if (k == "aim.auto_fire") aim.auto_fire = as_b();
            else if (k == "aim.auto_pistol") aim.auto_pistol = as_b();
            else if (k == "aim.on_fire_only") aim.on_fire_only = as_b();
            else if (k == "aim.use_alt_key") aim.use_alt_key = as_b();
            else if (k == "aim.engine_prediction") aim.engine_prediction = as_b();
            else if (k == "aim.no_recoil") aim.no_recoil = as_b();
            else if (k == "aim.no_visual_recoil") aim.no_visual_recoil = as_b();
            else if (k == "aim.no_spread") aim.no_spread = as_b();
            else if (k == "aim.shotgun_cluster") aim.shotgun_cluster = as_b();
            else if (k == "aim.melee_aimbot") aim.melee_aimbot = as_b();
            else if (k == "aim.auto_reload_instant") aim.auto_reload_instant = as_b();
            else if (k == "aim.fast_reload_cancel") aim.fast_reload_cancel = as_b();
            else if (k == "aim.shotgun_interrupt") aim.shotgun_interrupt_reload = as_b();
            else if (k == "aim.fast_melee_qq") aim.fast_melee_qq = as_b();
            else if (k == "aim.force_setup_bones") aim.force_setup_bones = as_b();
            else if (k == "aim.multipoint") aim.multipoint = as_b();
            else if (k == "aim.multipoint_scale") aim.multipoint_scale = as_f();
            else if (k == "aim.autowall") aim.autowall = as_b();
            else if (k == "aim.vis_check") aim.vis_check = as_b();
            else if (k == "aim.anti_ff") aim.anti_friendly_fire = as_b();
            else if (k == "aim.lagcomp") aim.lagcomp_align = as_b();
            else if (k == "aim.vel_predict") aim.vel_predict = as_b();
            else if (k == "aim.specials") aim.target_specials = as_b();
            else if (k == "aim.tank") aim.target_tank = as_b();
            else if (k == "aim.witch") aim.target_witch = as_b();
            else if (k == "aim.witch_enraged") aim.witch_only_enraged = as_b();
            else if (k == "aim.commons") aim.target_commons = as_b();
            else if (k == "aim.prio_specials") aim.prioritize_specials = as_b();
            else if (k == "aim.rescue_pinned") aim.rescue_pinned_first = as_b();
            else if (k == "aim.avoid_boomer") aim.avoid_close_boomer = as_b();
            else if (k == "aim.hitbox") aim.hitbox_mode = as_i();
            else if (k == "aim.prio_mode") aim.priority_mode = as_i();
            else if (k == "aim.fov") aim.fov = as_f();
            else if (k == "aim.smooth") aim.smooth = as_f();
            else if (k == "aim.max_dist") aim.max_dist = as_f();
            else if (k == "aim.draw_fov") aim.draw_fov = as_b();
            else if (k == "aim.draw_line") aim.draw_target_line = as_b();
            else if (k == "aa.enabled") aa.enabled = as_b();
            else if (k == "aa.pitch") aa.pitch_mode = as_i();
            else if (k == "aa.yaw") aa.yaw_mode = as_i();
            else if (k == "aa.spin_speed") aa.spin_speed = as_f();
            else if (k == "aa.jitter") aa.jitter_range = as_f();
            else if (k == "aa.fakelag") aa.fakelag_choke = as_i();
            else if (k == "aa.thirdperson") aa.thirdperson = as_b();
            else if (k == "aa.tp_dist") aa.thirdperson_dist = as_f();
            else if (k == "dbg.hitboxes") dbg.show_hitboxes = as_b();
            else if (k == "dbg.aim_point") dbg.show_aim_point = as_b();
            else if (k == "dbg.aa_indicator") dbg.show_aa_indicator = as_b();
            else if (k == "fx.sound") fx.sound_enabled = as_b();
            else if (k == "fx.sound_style") fx.sound_style = as_i();
            else if (k == "fx.combo_pitch") fx.combo_pitch = as_b();
            else if (k == "fx.sound_vol") fx.sound_volume = as_f();
            else if (k == "fx.mute_gunshots") fx.mute_gunshots = as_b();
            else if (k == "fx.mute_local_only") fx.mute_local_only = as_b();
            else if (k == "fx.tracers") fx.bullet_tracers = as_b();
            else if (k == "fx.shockwave") fx.kill_shockwave = as_b();
            else if (k == "fx.tags") fx.kill_tags = as_b();
            else if (k == "fx.hitmarker") fx.hitmarker = as_b();
            else if (k == "fx.edge_glow") fx.kill_edge_glow = as_b();
            else if (k == "fx.banner") fx.kill_banner = as_b();
            else if (k == "fx.arrows") fx.offscreen_arrows = as_b();
            else if (k == "fx.rainbow") fx.rainbow_mode = as_b();
            else if (k == "move.bhop") move.bhop_enabled = as_b();
            else if (k == "move.strafe") move.auto_strafe = as_b();
            else if (k == "move.strafe_mode") move.strafe_mode = as_i();
            else if (k == "move.crouch_bhop") move.crouch_bhop = as_b();
            else if (k == "move.fast_ladder") move.fast_ladder = as_b();
            else if (k == "move.anti_slow") move.anti_slow = as_b();
            else if (k == "move.ground_prestrafe") move.ground_prestrafe = as_b();
            else if (k == "move.fast_stop") move.fast_stop = as_b();
            else if (k == "move.edgejump") move.edge_jump = as_b();
            else if (k == "move.strafe_aggr") move.strafe_aggressiveness = as_f();
            else if (k == "move.speedhack") move.speedhack_enabled = as_b();
            else if (k == "move.speedhack_always") move.speedhack_always_on = as_b();
            else if (k == "move.speedhack_key") move.speedhack_key = as_i();
            else if (k == "move.speedhack_factor") move.speedhack_factor = as_f();
            else if (k == "move.airstuck") move.airstuck_enabled = as_b();
            else if (k == "move.airstuck_air") move.airstuck_air_only = as_b();
            else if (k == "move.airstuck_key") move.airstuck_key = as_i();
            else if (k == "radar.enabled") radar.enabled = as_b();
            else if (k == "radar.size") radar.size_px = as_f();
            else if (k == "radar.range") radar.range_units = as_f();
            else if (k == "radar.commons") radar.show_commons = as_b();
            else if (k == "radar.supplies") radar.show_supplies = as_b();
            else if (k == "radar.alpha") radar.bg_alpha = as_f();
            else if (k == "ui.watermark") ui.show_watermark = as_b();
        }
        log("[+] Loaded config %s", p.filename().string().c_str());
        return true;
    }

private:
    std::mutex log_mtx_;
    std::vector<std::string> logs_;
};

inline AppConfig g_cfg;

}  // namespace suite
