#include "hooks.hpp"

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>

#include "../../l4d2_sdk_offsets.hpp"
#include "../../third_party/imgui/imgui.h"
#include "../../third_party/imgui/imgui_impl_dx9.h"
#include "../../third_party/imgui/imgui_impl_win32.h"
#include "../features/aimbot.hpp"
#include "../features/antiaim.hpp"
#include "../features/assist.hpp"
#include "../features/esp.hpp"
#include "../features/fastuse.hpp"
#include "../features/fx.hpp"
#include "../features/movement.hpp"
#include "../features/radar.hpp"
#include "../features/speed.hpp"
#include "../features/world.hpp"
#include "../ui/menu.hpp"
#include "config.hpp"
#include "sdk.hpp"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace suite::hooks {
namespace {

using EndSceneFn = HRESULT(APIENTRY*)(IDirect3DDevice9*);
using PresentFn = HRESULT(APIENTRY*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
using ResetFn = HRESULT(APIENTRY*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
using CreateMoveFn = bool(__thiscall*)(void*, float, CUserCmd*);
using OverrideViewFn = void(__thiscall*)(void*, CViewSetup32*);
using FrameStageNotifyFn = void(__thiscall*)(void*, int32_t);
using LockCursorFn = void(__thiscall*)(void*);
// Verified live on L4D2 engine.dll IEngineSoundClient003 & IEngineSoundServer003 slot[5] (ret 0x38 = 14 stack args)
using EmitSoundFn = void(__thiscall*)(void*, void*, int, int, const char*, float, int, int, int,
                                      const Vec3*, const Vec3*, void*, bool, float, int);

struct VmtPatch {
    uintptr_t* vtable = nullptr;
    size_t slot = 0;
    uintptr_t orig = 0;
};

std::array<VmtPatch, 18> g_patches{};
int g_patch_cnt = 0;

EndSceneFn g_orig_end_scene = nullptr;
PresentFn g_orig_present = nullptr;
ResetFn g_orig_reset = nullptr;
CreateMoveFn g_orig_create_move = nullptr;
OverrideViewFn g_orig_override_view = nullptr;
FrameStageNotifyFn g_orig_fsn = nullptr;
LockCursorFn g_orig_lock_cursor = nullptr;
EmitSoundFn g_orig_emit_sound_client = nullptr;
EmitSoundFn g_orig_emit_sound_server = nullptr;
WNDPROC g_orig_wndproc = nullptr;

speed::ClMoveFn g_orig_cl_move = nullptr;
uint8_t* g_cl_move_trampoline = nullptr;
uintptr_t g_cl_move_target = 0;
uint8_t g_cl_move_orig_bytes[l4d2_ext::kClMovePrologueLen]{};
bool g_cl_move_patched = false;

IDirect3DDevice9* g_bound_device = nullptr;
bool g_imgui_ready = false;
WorldScanner g_world_scanner;
WorldSnapshot g_world_snap;
std::chrono::steady_clock::time_point g_fps_window_start = std::chrono::steady_clock::now();
int g_present_frames = 0;
float g_fps = 60.0f;
bool g_rendered_this_frame = false;
bool g_prev_menu_open = true;

bool g_saved_visual_punch = false;
Vec3 g_orig_visual_punch{};
uintptr_t g_visual_punch_lp = 0;

bool g_saved_tp_vangle = false;
Vec3 g_orig_tp_vangle{};
uintptr_t g_tp_vangle_lp = 0;

int g_applied_light_mode = -1;
float g_applied_vm_fov = -1.0f;

void sync_visual_convars(bool force_restore = false) noexcept {
    const int want_light = force_restore ? 0 : std::clamp(g_cfg.esp.map_light_mode, 0, 3);
    if (want_light != g_applied_light_mode) {
        if (want_light == 0) {
            g_sdk.set_convar_int("mat_fullbright", 0);
            g_sdk.set_convar_int("fog_override", 0);
            g_sdk.set_convar_int("fog_enable", 1);
            g_sdk.set_convar_int("fog_enable_water_fog", 1);
            g_sdk.set_convar_int("r_ambientboost", 1);
            g_sdk.set_convar_float("r_ambientfactor", 5.0f);
            g_sdk.set_convar_float("mat_monitorgamma", 2.2f);
        } else if (want_light == 1) {
            // Clear Boost: removes blinding fog & dark shadows without plastic fullbright
            g_sdk.set_convar_int("mat_fullbright", 0);
            g_sdk.set_convar_int("fog_override", 1);
            g_sdk.set_convar_int("fog_enable", 0);
            g_sdk.set_convar_int("fog_enable_water_fog", 0);
            g_sdk.set_convar_int("r_ambientboost", 1);
            g_sdk.set_convar_float("r_ambientfactor", 25.0f);
            g_sdk.set_convar_float("mat_monitorgamma", 1.6f);
        } else if (want_light == 3) {
            // Preserve directional lighting and remove fog for crisp neon contrast.
            g_sdk.set_convar_int("mat_fullbright", 0);
            g_sdk.set_convar_int("fog_override", 1);
            g_sdk.set_convar_int("fog_enable", 0);
            g_sdk.set_convar_int("fog_enable_water_fog", 0);
            g_sdk.set_convar_int("r_ambientboost", 0);
            g_sdk.set_convar_float("r_ambientfactor", 2.0f);
            g_sdk.set_convar_float("mat_monitorgamma", 2.4f);
        } else {
            // Fullbright: max clarity on pitch-black maps
            g_sdk.set_convar_int("r_ambientboost", 1);
            g_sdk.set_convar_float("r_ambientfactor", 5.0f);
            g_sdk.set_convar_int("mat_fullbright", 1);
            g_sdk.set_convar_int("fog_override", 1);
            g_sdk.set_convar_int("fog_enable", 0);
            g_sdk.set_convar_int("fog_enable_water_fog", 0);
            g_sdk.set_convar_float("mat_monitorgamma", 1.8f);
        }
        g_applied_light_mode = want_light;
    }

    const float want_vm = force_restore ? 51.0f : std::clamp(g_cfg.esp.viewmodel_fov, 51.0f, 95.0f);
    if (std::fabs(want_vm - g_applied_vm_fov) > 0.1f) {
        g_sdk.set_convar_float("cl_viewmodelfovsurvivor", want_vm);
        g_applied_vm_fov = want_vm;
    }
}

void restore_render_overrides() noexcept {
    if (g_saved_visual_punch && is_plausible_ptr(g_visual_punch_lp)) {
        write_mem<Vec3>(g_visual_punch_lp + l4d2::netvars::CTerrorPlayer::m_vecPunchAngle, g_orig_visual_punch);
    }
    g_saved_visual_punch = false;

    if (g_saved_tp_vangle && is_plausible_ptr(g_tp_vangle_lp)) {
        write_mem<Vec3>(g_tp_vangle_lp + l4d2_ext::kPlayerPlVAngle, g_orig_tp_vangle);
    }
    g_saved_tp_vangle = false;
}

bool patch_slot(uintptr_t* vt, size_t slot, uintptr_t new_fn, uintptr_t* out_orig) noexcept {
    if (!vt) return false;
    DWORD old_prot = 0;
    if (!VirtualProtect(&vt[slot], sizeof(uintptr_t), PAGE_EXECUTE_READWRITE, &old_prot)) {
        return false;
    }
    const uintptr_t old_val = vt[slot];
    if (out_orig) *out_orig = old_val;
    vt[slot] = new_fn;
    VirtualProtect(&vt[slot], sizeof(uintptr_t), old_prot, &old_prot);
    if (g_patch_cnt < static_cast<int>(g_patches.size())) {
        g_patches[g_patch_cnt++] = {vt, slot, old_val};
    }
    return true;
}

// Safely walks x86 EBP chain from ClientMode::CreateMove -> CInput::CreateMove -> CHLClient::CreateMove -> CL_Move
// Verified in engine.dll: CL_Move stores bSendPacket at [ebp - 0x1D] (engine.dll + 0x7D31D).
bool* resolve_send_packet_from_frame(void* frame_addr) noexcept {
    uintptr_t ebp = reinterpret_cast<uintptr_t>(frame_addr);
    for (int depth = 0; depth < 6; ++depth) {
        if (!is_plausible_ptr(ebp) || (ebp & 3u) != 0) return nullptr;
        const uintptr_t next_ebp = read_mem<uintptr_t>(ebp);
        const uintptr_t ret_addr = read_mem<uintptr_t>(ebp + 4);
        if (ret_addr >= g_sdk.eng_base && ret_addr < g_sdk.eng_base + g_sdk.eng_size) {
            if (is_plausible_ptr(next_ebp)) {
                auto* sp = reinterpret_cast<uint8_t*>(next_ebp + l4d2_ext::kClMoveSendPacketOffset);
                if (*sp == 0u || *sp == 1u) {
                    return reinterpret_cast<bool*>(sp);
                }
            }
            return nullptr;
        }
        if (next_ebp <= ebp || next_ebp - ebp > 0x4000u) return nullptr;
        ebp = next_ebp;
    }
    return nullptr;
}

void load_chinese_font() {
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    const char* candidates[] = {
        "C:\\Windows\\Fonts\\msyh.ttc",
        "C:\\Windows\\Fonts\\simhei.ttf",
        "C:\\Windows\\Fonts\\simsun.ttc",
    };
    for (const char* path : candidates) {
        if (std::filesystem::exists(path)) {
            if (io.Fonts->AddFontFromFileTTF(path, 16.0f, nullptr, io.Fonts->GetGlyphRangesChineseSimplifiedCommon())) {
                g_cfg.log("[+] Loaded UI font: %s", path);
                return;
            }
        }
    }
    io.Fonts->AddFontDefault();
    g_cfg.log("[!] Fallback to default ImGui font");
}

void ensure_imgui_init(IDirect3DDevice9* dev) {
    if (g_imgui_ready) return;
    if (g_sdk.d3d_device && dev != g_sdk.d3d_device) return;
    D3DDEVICE_CREATION_PARAMETERS cp{};
    if (FAILED(dev->GetCreationParameters(&cp)) || cp.hFocusWindow != g_sdk.game_hwnd) return;
    g_bound_device = dev;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ui::apply_theme();
    load_chinese_font();

    ImGui_ImplWin32_Init(g_sdk.game_hwnd);
    ImGui_ImplDX9_Init(dev);
    g_imgui_ready = true;
    g_cfg.log("[+] ImGui DX9 initialized on device 0x%08X", static_cast<unsigned>(reinterpret_cast<uintptr_t>(dev)));
}

void sync_cursor_state() noexcept {
    const bool open = g_cfg.ui.menu_open;
    if (open && !g_prev_menu_open) {
        if (g_sdk.vgui_surface && g_sdk.unlock_cursor) {
            g_sdk.unlock_cursor(g_sdk.vgui_surface);
        }
    }
    g_prev_menu_open = open;
}

LRESULT CALLBACK hk_wndproc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
        const bool was_down = (lParam & (1 << 30)) != 0;
        if (!was_down) {
            if (wParam == VK_HOME) {
                g_cfg.ui.menu_open = !g_cfg.ui.menu_open;
                sync_cursor_state();
                return 0;
            }
            if (wParam == VK_DELETE) {
                g_cfg.unload_requested.store(true);
                return 0;
            }
        }
    }

    if (g_imgui_ready && g_cfg.ui.menu_open) {
        if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam)) {
            return 1;
        }
        const bool is_mouse = (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST);
        const bool is_key = (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_CHAR ||
                             msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP);
        if (is_mouse || is_key) {
            return 1;
        }
    }

    return CallWindowProcW(g_orig_wndproc, hwnd, msg, wParam, lParam);
}

void __thiscall hk_lock_cursor(void* ecx) {
    if (g_cfg.ui.menu_open) {
        if (g_sdk.unlock_cursor) g_sdk.unlock_cursor(ecx);
        return;
    }
    if (g_orig_lock_cursor) g_orig_lock_cursor(ecx);
}

bool should_mute_emitted_sound(int iEntIndex, const char* pSample) noexcept {
    if (g_cfg.unload_requested.load(std::memory_order_relaxed) || !g_cfg.fx.mute_gunshots) {
        return false;
    }
    if (!fx::is_gunshot_sample(pSample)) {
        return false;
    }
    if (!g_cfg.fx.mute_local_only) {
        return true;
    }
    const uintptr_t cs_raw = read_mem<uintptr_t>(g_sdk.eng_base + l4d2::rvas::dwClientStateSlot0Ptr);
    if (!is_plausible_ptr(cs_raw)) return false;
    const uintptr_t cs = cs_raw + l4d2::engine_offsets::ClientState_Add;
    const int32_t local_idx = read_mem<int32_t>(cs + l4d2::engine_offsets::ClientState_PlayerSlot) + 1;
    return (iEntIndex == local_idx || iEntIndex <= 0);
}

void __thiscall hk_emit_sound_client(void* ecx, void* filter, int iEntIndex, int iChannel,
                                     const char* pSample, float flVolume, int iSoundlevel,
                                     int iFlags, int iPitch, const Vec3* pOrigin,
                                     const Vec3* pDirection, void* pUtlVecOrigins,
                                     bool bUpdatePositions, float soundtime, int speakerentity) {
    if (should_mute_emitted_sound(iEntIndex, pSample)) {
        return;
    }
    if (g_orig_emit_sound_client) {
        g_orig_emit_sound_client(ecx, filter, iEntIndex, iChannel, pSample, flVolume, iSoundlevel,
                                 iFlags, iPitch, pOrigin, pDirection, pUtlVecOrigins,
                                 bUpdatePositions, soundtime, speakerentity);
    }
}

void __thiscall hk_emit_sound_server(void* ecx, void* filter, int iEntIndex, int iChannel,
                                     const char* pSample, float flVolume, int iSoundlevel,
                                     int iFlags, int iPitch, const Vec3* pOrigin,
                                     const Vec3* pDirection, void* pUtlVecOrigins,
                                     bool bUpdatePositions, float soundtime, int speakerentity) {
    if (should_mute_emitted_sound(iEntIndex, pSample)) {
        return;
    }
    if (g_orig_emit_sound_server) {
        g_orig_emit_sound_server(ecx, filter, iEntIndex, iChannel, pSample, flVolume, iSoundlevel,
                                 iFlags, iPitch, pOrigin, pDirection, pUtlVecOrigins,
                                 bUpdatePositions, soundtime, speakerentity);
    }
}

void __cdecl hk_cl_move(float accumulated_extra_samples, bool bFinalTick) {
    speed::on_cl_move(g_orig_cl_move, accumulated_extra_samples, bFinalTick);
}

bool install_cl_move_hook() noexcept {
    if (g_sdk.cl_move_addr == 0) {
        g_cfg.stats.cl_move_hooked = false;
        return false;
    }

    auto* target = reinterpret_cast<uint8_t*>(g_sdk.cl_move_addr);
    constexpr size_t kLen = l4d2_ext::kClMovePrologueLen; // 9 bytes, verified zero relative operands
    static constexpr uint8_t kExpected[kLen] = {
        0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x9C, 0x00, 0x00, 0x00
    };
    if (std::memcmp(target, kExpected, kLen) != 0) {
        g_cfg.log("[!] CL_Move bytes mismatch at hook install; skipping hook");
        g_cfg.stats.cl_move_hooked = false;
        return false;
    }

    auto* tramp = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!tramp) {
        g_cfg.log("[!] VirtualAlloc failed for CL_Move trampoline");
        g_cfg.stats.cl_move_hooked = false;
        return false;
    }

    std::memcpy(g_cl_move_orig_bytes, target, kLen);
    std::memcpy(tramp, g_cl_move_orig_bytes, kLen);
    tramp[kLen] = 0xE9; // JMP rel32 back to CL_Move + 9
    const int32_t back_rel = static_cast<int32_t>(
        (g_sdk.cl_move_addr + kLen) - (reinterpret_cast<uintptr_t>(tramp) + kLen + 5u));
    std::memcpy(tramp + kLen + 1u, &back_rel, sizeof(back_rel));
    FlushInstructionCache(GetCurrentProcess(), tramp, kLen + 5u);

    g_cl_move_trampoline = tramp;
    g_orig_cl_move = reinterpret_cast<speed::ClMoveFn>(tramp);
    g_cl_move_target = g_sdk.cl_move_addr;

    DWORD old_prot = 0;
    if (!VirtualProtect(target, kLen, PAGE_EXECUTE_READWRITE, &old_prot)) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        g_cl_move_trampoline = nullptr;
        g_orig_cl_move = nullptr;
        g_cl_move_target = 0;
        g_cfg.stats.cl_move_hooked = false;
        return false;
    }

    uint8_t patch[kLen]{};
    patch[0] = 0xE9;
    const int32_t fwd_rel = static_cast<int32_t>(
        reinterpret_cast<uintptr_t>(&hk_cl_move) - (g_sdk.cl_move_addr + 5u));
    std::memcpy(patch + 1u, &fwd_rel, sizeof(fwd_rel));
    for (size_t i = 5u; i < kLen; ++i) {
        patch[i] = 0x90; // NOP remaining 4 bytes of sub esp, 0x9C
    }
    std::memcpy(target, patch, kLen);
    VirtualProtect(target, kLen, old_prot, &old_prot);
    FlushInstructionCache(GetCurrentProcess(), target, kLen);

    g_cl_move_patched = true;
    g_cfg.stats.cl_move_hooked = true;
    return true;
}

void restore_cl_move_bytes() noexcept {
    if (!g_cl_move_patched || !g_cl_move_target) return;
    constexpr size_t kLen = l4d2_ext::kClMovePrologueLen;
    auto* target = reinterpret_cast<uint8_t*>(g_cl_move_target);
    DWORD old_prot = 0;
    if (VirtualProtect(target, kLen, PAGE_EXECUTE_READWRITE, &old_prot)) {
        std::memcpy(target, g_cl_move_orig_bytes, kLen);
        VirtualProtect(target, kLen, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), target, kLen);
    }
    g_cl_move_patched = false;
    g_cfg.stats.cl_move_hooked = false;
}

bool __thiscall hk_create_move(void* ecx, float flInputSampleTime, CUserCmd* cmd) {
    // Safety guard: ensure render-time punch/v_angle overrides are never active during simulation
    restore_render_overrides();

    const bool ret = g_orig_create_move ? g_orig_create_move(ecx, flInputSampleTime, cmd) : true;
    if (g_cfg.unload_requested.load(std::memory_order_relaxed) || !cmd || cmd->command_number == 0) {
        return ret;
    }

    bool* send_packet = resolve_send_packet_from_frame(__builtin_frame_address(0));
    const float cam_yaw = cmd->viewangles.y;

    // 1. Run movement first relative to clean camera yaw (Bhop, 90° Auto-Strafe, Crouch-Bhop, Fast-Ladder)
    const bool ladder_silent = movement::on_create_move(cmd);
    if (ladder_silent) {
        // Fast-Ladder controls viewangles & move directly while on ladder; do not overwrite with aimbot/AA
        speed::enforce_send_packet(send_packet);
        return false;
    }

    const float desired_fwd = cmd->forwardmove;
    const float desired_side = cmd->sidemove;

    // 2. Run Silent 360° Auto-Revive & Use/Heal Latch / Zero-Tick Finish Swap
    const auto assist_res = assist::on_create_move(cmd);
    if (assist_res == assist::Result::SilentUse) {
        antiaim::fix_movement(cmd, cam_yaw, desired_fwd, desired_side);
        speed::enforce_send_packet(send_packet);
        return false;
    }

    // 3. Run Ragebot + Anti-Aim (pause firing/AA while actively latching a revive or heal)
    const bool silent_aim = (assist_res == assist::Result::HoldingAction)
        ? false
        : aimbot::on_create_move(cmd, send_packet);

    // 4. Single authoritative distortion-free movement fix from clean camera yaw to final cmd->viewangles
    if (silent_aim || std::fabs(normalize_deg(cmd->viewangles.y - cam_yaw)) > 1e-3f) {
        antiaim::fix_movement(cmd, cam_yaw, desired_fwd, desired_side);
    }

    // 5. Authoritative command batching during speedhack CL_Move loops
    speed::enforce_send_packet(send_packet);
    return silent_aim ? false : ret;
}

void __thiscall hk_override_view(void* ecx, CViewSetup32* view) {
    if (g_orig_override_view) {
        g_orig_override_view(ecx, view);
    }
    if (g_cfg.unload_requested.load(std::memory_order_relaxed) || !view) {
        return;
    }

    const bool in_game = g_sdk.is_in_game();
    antiaim::update_thirdperson(in_game);
    sync_visual_convars(!in_game);
    if (!in_game) return;

    float tick_interval = 1.0f / 30.0f;
    const uintptr_t lp = g_sdk.get_local_player(tick_interval);
    if (!is_plausible_ptr(lp)) return;

    const bool alive_free =
        read_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_lifeState) == 0 &&
        read_mem<uint8_t>(lp + l4d2::netvars::CTerrorPlayer::m_isIncapacitated) == 0;

    // 1. True Zero-Shake / No Visual Recoil (removes weapon punch, explosion shake, Tank rock wobble, roll tilt)
    if (alive_free && (g_cfg.aim.no_visual_recoil || (g_cfg.aa.thirdperson && g_cfg.aa.enabled))) {
        const uintptr_t cs_raw = read_mem<uintptr_t>(g_sdk.eng_base + l4d2::rvas::dwClientStateSlot0Ptr);
        if (is_plausible_ptr(cs_raw)) {
            const uintptr_t cs = cs_raw + l4d2::engine_offsets::ClientState_Add;
            const Vec3 cs_va = read_mem<Vec3>(cs + l4d2::engine_offsets::ClientState_ViewAngles);
            if (cs_va.is_finite()) {
                // Only lock camera when not in a scripted cutscene camera
                if (g_cfg.aa.thirdperson || std::fabs(normalize_deg(view->angles.y - cs_va.y)) < 35.0f) {
                    view->angles = {cs_va.x, cs_va.y, 0.0f};
                }
            }
        }
    }

    // 2. Camera FOV Override (keeps sniper scope zoom intact when view->fov < 62°)
    if (g_cfg.esp.override_fov && view->fov >= 62.0f) {
        view->fov = std::clamp(g_cfg.esp.camera_fov, 75.0f, 135.0f);
    }

    // 3. Thirdperson camera behind local eye with wall-clip hull trace
    if (g_cfg.aa.thirdperson) {
        const Vec3 org = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecOrigin);
        const Vec3 voff = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecViewOffset_0_);
        const Vec3 eye = org + voff;

        Vec3 fwd{}, right{}, up{};
        angle_vectors(view->angles, fwd, right, up);
        const float want_dist = std::clamp(g_cfg.aa.thirdperson_dist, 50.0f, 240.0f);
        Vec3 cam_pos = eye - fwd * want_dist + up * 8.0f;

        if (g_sdk.engine_trace && g_sdk.trace_ray) {
            Ray_t ray;
            ray.init_hull(eye, cam_pos, {-10.0f, -10.0f, -10.0f}, {10.0f, 10.0f, 10.0f});
            LocalSkipFilter filter(reinterpret_cast<void*>(lp));
            SimpleTraceResult tr;
            g_sdk.trace_ray(g_sdk.engine_trace, ray, kMaskPlayerSolid, &filter, tr.raw);
            if (tr.fraction() < 0.99f) {
                cam_pos = eye + (cam_pos - eye) * std::max(0.15f, tr.fraction() - 0.05f);
            }
        }
        view->origin = cam_pos;
    }
}

void __thiscall hk_frame_stage_notify(void* ecx, int32_t stage) {
    const bool unloading = g_cfg.unload_requested.load(std::memory_order_relaxed);

    if (!unloading && stage == FRAME_RENDER_START && g_sdk.is_in_game()) {
        restore_render_overrides();
        float tick_interval = 1.0f / 30.0f;
        const uintptr_t lp = g_sdk.get_local_player(tick_interval);
        if (is_plausible_ptr(lp)) {
            if (g_cfg.aim.no_visual_recoil) {
                // Keep m_vecPunchAngle zeroed across CalcView + OverrideView + RenderView + DrawViewModels
                // (restored in FRAME_RENDER_END so real prediction/recoil is untouched!)
                g_orig_visual_punch = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecPunchAngle);
                g_visual_punch_lp = lp;
                g_saved_visual_punch = true;
                write_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecPunchAngle, {0.0f, 0.0f, 0.0f});
            }
            if (g_cfg.aa.thirdperson && g_cfg.aa.enabled) {
                // Verified live from client.dll 0x10020334: C_BasePlayer::EyeAngles() returns lp + 0x1384 (pl.v_angle),
                // which UpdateClientSideAnimation() feeds directly into CTerrorPlayerAnimState::Update!
                g_orig_tp_vangle = read_mem<Vec3>(lp + l4d2_ext::kPlayerPlVAngle);
                g_tp_vangle_lp = lp;
                g_saved_tp_vangle = true;
                const Vec3 real_aa{g_cfg.stats.aa_real_pitch, g_cfg.stats.aa_real_yaw, 0.0f};
                write_mem<Vec3>(lp + l4d2_ext::kPlayerPlVAngle, real_aa);
                write_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_angEyeAngles_0_, real_aa.x);
                write_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_angEyeAngles_1_, real_aa.y);
            }
        }
    }

    if (g_orig_fsn) {
        g_orig_fsn(ecx, stage);
    }

    if (stage == FRAME_RENDER_END || unloading) {
        restore_render_overrides();
    }
}

HRESULT APIENTRY hk_reset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* params) {
    if (g_imgui_ready && dev == g_bound_device) {
        ImGui_ImplDX9_InvalidateDeviceObjects();
    }
    g_rendered_this_frame = false;
    g_present_frames = 0;
    g_fps_window_start = std::chrono::steady_clock::now();
    const HRESULT hr = g_orig_reset(dev, params);
    if (g_imgui_ready && dev == g_bound_device && SUCCEEDED(hr)) {
        ImGui_ImplDX9_CreateDeviceObjects();
    }
    return hr;
}

HRESULT APIENTRY hk_present(IDirect3DDevice9* dev, const RECT* src, const RECT* dst,
                            HWND dst_hwnd, const RGNDATA* dirty) {
    // Host-side FastUse pump: scales / restores server use-duration ConVars.
    fastuse::tick();

    if (!g_cfg.unload_requested.load(std::memory_order_relaxed) &&
        (!g_bound_device || dev == g_bound_device)) {
        // Present fires strictly once per displayed frame -> accurate real FPS
        ++g_present_frames;
        const auto now = std::chrono::steady_clock::now();
        const float elapsed = std::chrono::duration<float>(now - g_fps_window_start).count();
        if (elapsed >= 0.25f) {
            const float inst_fps = static_cast<float>(g_present_frames) / elapsed;
            g_fps = (g_fps <= 1.0f) ? inst_fps : (g_fps * 0.65f + inst_fps * 0.35f);
            g_present_frames = 0;
            g_fps_window_start = now;
        }
        g_rendered_this_frame = false;
    }
    return g_orig_present(dev, src, dst, dst_hwnd, dirty);
}

bool is_rendering_to_backbuffer(IDirect3DDevice9* dev) noexcept {
    IDirect3DSurface9* rt = nullptr;
    IDirect3DSurface9* bb = nullptr;
    if (FAILED(dev->GetRenderTarget(0, &rt)) || !rt) {
        return true; // Fallback: allow render
    }
    bool same = true;
    if (SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) && bb) {
        same = (rt == bb);
        bb->Release();
    }
    rt->Release();
    return same;
}

HRESULT APIENTRY hk_end_scene(IDirect3DDevice9* dev) {
    if (!g_cfg.unload_requested.load(std::memory_order_relaxed) && !g_rendered_this_frame) {
        ensure_imgui_init(dev);
        if (g_imgui_ready && dev == g_bound_device && is_rendering_to_backbuffer(dev)) {
            g_rendered_this_frame = true;

            DWORD prev_srgb = FALSE;
            DWORD prev_colorwrite = 0xFu;
            dev->GetRenderState(D3DRS_SRGBWRITEENABLE, &prev_srgb);
            dev->GetRenderState(D3DRS_COLORWRITEENABLE, &prev_colorwrite);
            dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
            dev->SetRenderState(D3DRS_COLORWRITEENABLE, 0xFu);

            ImGui_ImplDX9_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();

            ImGuiIO& io = ImGui::GetIO();
            io.MouseDrawCursor = g_cfg.ui.menu_open;

            g_world_scanner.collect(g_world_snap);
            // WorldScanner predates kill beams: acquire the matrix even with all ESP disabled.
            if (g_world_snap.in_game && g_cfg.fx.kill_beam && !g_world_snap.has_view_matrix)
                g_world_snap.has_view_matrix = g_sdk.read_view_matrix(g_world_snap.view_matrix);
            ImDrawList* bg_dl = ImGui::GetBackgroundDrawList();
            fx::render_atmosphere(bg_dl, g_world_snap.in_game, io.DisplaySize.x, io.DisplaySize.y);
            esp::render(bg_dl, g_world_snap, io.DisplaySize.x, io.DisplaySize.y);
            aimbot::render_overlay(bg_dl, g_world_snap.has_view_matrix ? &g_world_snap.view_matrix : nullptr,
                                   io.DisplaySize.x, io.DisplaySize.y);
            fx::update_and_render(bg_dl, g_world_snap.has_view_matrix ? &g_world_snap.view_matrix : nullptr,
                                  g_world_snap.local_origin, g_world_snap.local_yaw,
                                  g_world_snap.in_game, io.DisplaySize.x, io.DisplaySize.y);
            radar::render(g_world_snap);
            ui::render_watermark(g_fps);
            ui::render_menu();

            ImGui::EndFrame();
            ImGui::Render();
            ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());

            dev->SetRenderState(D3DRS_COLORWRITEENABLE, prev_colorwrite);
            dev->SetRenderState(D3DRS_SRGBWRITEENABLE, prev_srgb);
        }
    }
    return g_orig_end_scene(dev);
}

}  // namespace

bool install() {
    g_orig_wndproc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(g_sdk.game_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&hk_wndproc)));
    if (!g_orig_wndproc) {
        char ebuf[128]{};
        std::snprintf(ebuf, sizeof(ebuf), "SetWindowLongPtrW(GWLP_WNDPROC) failed on hwnd=%p (err=%lu).",
                      g_sdk.game_hwnd, static_cast<unsigned long>(GetLastError()));
        g_sdk.last_error = ebuf;
        return false;
    }

    for (int i = 0; i < g_sdk.client_mode_count; ++i) {
        uintptr_t old_cm = 0, old_ov = 0;
        patch_slot(g_sdk.client_mode_vtables[i], l4d2_ext::kClientModeCreateMove,
                   reinterpret_cast<uintptr_t>(&hk_create_move), &old_cm);
        patch_slot(g_sdk.client_mode_vtables[i], l4d2_ext::kClientModeOverrideView,
                   reinterpret_cast<uintptr_t>(&hk_override_view), &old_ov);
        if (i == 0) {
            g_orig_create_move = reinterpret_cast<CreateMoveFn>(old_cm);
            g_orig_override_view = reinterpret_cast<OverrideViewFn>(old_ov);
        }
    }

    if (g_sdk.vclient_vtable) {
        uintptr_t old_fsn = 0;
        patch_slot(g_sdk.vclient_vtable, l4d2_ext::kVClientFrameStageNotify,
                   reinterpret_cast<uintptr_t>(&hk_frame_stage_notify), &old_fsn);
        g_orig_fsn = reinterpret_cast<FrameStageNotifyFn>(old_fsn);
    }

    if (g_sdk.surface_vtable && g_sdk.lock_cursor_slot >= 0) {
        uintptr_t old_lc = 0;
        patch_slot(g_sdk.surface_vtable, static_cast<size_t>(g_sdk.lock_cursor_slot),
                   reinterpret_cast<uintptr_t>(&hk_lock_cursor), &old_lc);
        g_orig_lock_cursor = reinterpret_cast<LockCursorFn>(old_lc);
    }

    bool sound_ok = false;
    if (g_sdk.sound_client_vtable) {
        uintptr_t old_sc = 0;
        if (patch_slot(g_sdk.sound_client_vtable, l4d2_ext::kEngineSoundEmitSound,
                       reinterpret_cast<uintptr_t>(&hk_emit_sound_client), &old_sc)) {
            g_orig_emit_sound_client = reinterpret_cast<EmitSoundFn>(old_sc);
            sound_ok = true;
        }
    }
    if (g_sdk.sound_server_vtable && g_sdk.sound_server_vtable != g_sdk.sound_client_vtable) {
        uintptr_t old_ss = 0;
        if (patch_slot(g_sdk.sound_server_vtable, l4d2_ext::kEngineSoundEmitSound,
                       reinterpret_cast<uintptr_t>(&hk_emit_sound_server), &old_ss)) {
            g_orig_emit_sound_server = reinterpret_cast<EmitSoundFn>(old_ss);
            sound_ok = true;
        }
    }
    g_cfg.stats.sound_hooked = sound_ok;

    uintptr_t old_reset = 0, old_present = 0, old_end = 0;
    patch_slot(g_sdk.d3d_vtable, 16, reinterpret_cast<uintptr_t>(&hk_reset), &old_reset);
    patch_slot(g_sdk.d3d_vtable, 17, reinterpret_cast<uintptr_t>(&hk_present), &old_present);
    patch_slot(g_sdk.d3d_vtable, 42, reinterpret_cast<uintptr_t>(&hk_end_scene), &old_end);
    g_orig_reset = reinterpret_cast<ResetFn>(old_reset);
    g_orig_present = reinterpret_cast<PresentFn>(old_present);
    g_orig_end_scene = reinterpret_cast<EndSceneFn>(old_end);

    install_cl_move_hook();

    g_cfg.log("[+] Hooks installed: CreateMove=%p, OverrideView=%p, FSN=%p, Present=%p, EndScene=%p, CL_Move=%p",
              reinterpret_cast<void*>(g_orig_create_move),
              reinterpret_cast<void*>(g_orig_override_view),
              reinterpret_cast<void*>(g_orig_fsn),
              reinterpret_cast<void*>(g_orig_present),
              reinterpret_cast<void*>(g_orig_end_scene),
              reinterpret_cast<void*>(g_cl_move_target));
    return true;
}

void uninstall() {
    g_cfg.unload_requested.store(true);
    assist::reset();
    speed::reset();
    fastuse::reset();
    fx::shutdown();
    g_cfg.ui.menu_open = false;
    g_cfg.aa.thirdperson = false;
    restore_render_overrides();
    sync_visual_convars(true);
    antiaim::update_thirdperson(false);
    Sleep(80);

    restore_cl_move_bytes();

    if (g_orig_wndproc && g_sdk.game_hwnd) {
        SetWindowLongPtrW(g_sdk.game_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_orig_wndproc));
        g_orig_wndproc = nullptr;
    }

    for (int i = g_patch_cnt - 1; i >= 0; --i) {
        if (g_patches[i].vtable && g_patches[i].orig) {
            DWORD old_prot = 0;
            if (VirtualProtect(&g_patches[i].vtable[g_patches[i].slot], sizeof(uintptr_t),
                               PAGE_EXECUTE_READWRITE, &old_prot)) {
                g_patches[i].vtable[g_patches[i].slot] = g_patches[i].orig;
                VirtualProtect(&g_patches[i].vtable[g_patches[i].slot], sizeof(uintptr_t), old_prot, &old_prot);
            }
        }
    }
    g_patch_cnt = 0;

    Sleep(60);
    if (g_cl_move_trampoline) {
        VirtualFree(g_cl_move_trampoline, 0, MEM_RELEASE);
        g_cl_move_trampoline = nullptr;
        g_orig_cl_move = nullptr;
        g_cl_move_target = 0;
    }
    if (g_imgui_ready) {
        ImGui_ImplDX9_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        g_imgui_ready = false;
        g_bound_device = nullptr;
    }
}

}  // namespace suite::hooks
