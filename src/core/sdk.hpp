#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d9.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>

#include "../../l4d2_sdk_offsets.hpp"
#include "config.hpp"
#include "types.hpp"

namespace suite {

// Verified live from L4D2 client.dll / engine.dll (2026-11-27 build)
namespace l4d2_ext {
    // client.dll RVAs
    inline constexpr uintptr_t kRvaPredictionRandomSeed = 0x6BF868u; // C_BaseEntity::m_nPredictionRandomSeed
    inline constexpr uintptr_t kRvaPredictionPlayer     = 0x7248C4u; // C_BaseEntity::m_pPredictionPlayer
    inline constexpr uintptr_t kRvaMoveHelperSingleton  = 0x780100u; // IMoveHelper::sm_pSingleton
    inline constexpr uintptr_t kRvaGlobalInputPtr       = 0x6E2F04u; // CInput* g_pInput (from VClient[20])
    inline constexpr uintptr_t kRvaUpdateSpread         = 0x30CBA0u; // void __thiscall C_TerrorGun::UpdateSpread()
    inline constexpr uintptr_t kRvaGetCSWpnData         = 0x30F2D0u; // void* __thiscall C_TerrorGun::GetCSWpnData()
    inline constexpr uintptr_t kRvaStudioHdrPSeqdesc    = 0x1A49C0u; // mstudioseqdesc_t* __thiscall CStudioHdr::pSeqdesc(int)

    // C_BasePlayer / C_TerrorGun member offsets
    inline constexpr uintptr_t kPlayerAbsVelocity            = 0x0088u;   // Vector m_vecAbsVelocity (verified SetAbsVelocity 0x1004910a)
    inline constexpr uintptr_t kPlayerAbsOrigin              = 0x00A0u;   // Vector m_vecAbsOrigin (verified SetAbsOrigin 0x10042c48)
    inline constexpr uintptr_t kPlayerEFlags                 = 0x00D8u;   // int m_iEFlags (verified SetAbsVelocity 0x100490fe)
    inline constexpr uintptr_t kPlayerImpulse                = 0x0178u;   // int m_nImpulse (verified FinishMove 0x1017b3f9)
    inline constexpr uintptr_t kPlayerOldButtons             = 0x11E4u;   // int m_nOldButtons (verified SetupMove 0x1017b1c0 / FinishMove 0x1017b42d)
    inline constexpr uintptr_t kPlayerPlVAngle               = 0x1384u;   // QAngle pl.v_angle (deadflag+4, verified 0x10020334)
    inline constexpr uintptr_t kPlayerCurrentCommand         = 0x1428u;   // CUserCmd* m_pCurrentCommand
    inline constexpr uintptr_t kPredLastGround               = 0x0004u;   // CBaseHandle CPrediction::m_hLastGround (verified FinishMove 0x1017b453)
    inline constexpr uintptr_t kWeaponSpreadOffset           = 0x0D0Cu;   // float m_fSpread
    inline constexpr uintptr_t kWeaponReloadsSinglyOffset    = 0x09C1u;   // bool m_bReloadsSingly (verified client.dll 0x10018163)
    inline constexpr uintptr_t kWeaponNextReloadCancelOffset = 0x0A78u;   // float m_flNextReloadCancel (verified client.dll 0x10311D9E)
    inline constexpr uintptr_t kShotgunReloadSubstateOffset  = 0x0D58u;   // int shotgun substate (3 = end-pump, verified 0x102F2350)
    inline constexpr uintptr_t kWpnInfoRange                 = 0x09D0u;   // float flRange
    inline constexpr uintptr_t kWpnInfoBullets               = 0x09D8u;   // int iBullets (pellets)
    inline constexpr uintptr_t kWpnInfoScatterPitch          = 0x0C2Cu;   // float flScatterPitch
    inline constexpr uintptr_t kWpnInfoScatterYaw            = 0x0C30u;   // float flScatterYaw

    // Vtable slots
    inline constexpr size_t kVClientFrameStageNotify    = 34u;
    inline constexpr size_t kClientModeOverrideView     = 19u;
    inline constexpr size_t kClientModeCreateMove       = 27u;
    inline constexpr size_t kPredSetupMove              = 19u;
    inline constexpr size_t kPredFinishMove             = 20u;
    inline constexpr size_t kGameMoveProcessMovement    = 1u;
    inline constexpr size_t kGameMoveReset              = 2u;
    inline constexpr size_t kGameMoveStartTrackErrors   = 3u;
    inline constexpr size_t kGameMoveFinishTrackErrors  = 4u;
    inline constexpr size_t kMoveHelperSetHost          = 1u;
    inline constexpr size_t kRenderableSetupBones       = 13u;
    inline constexpr size_t kInputCamIsThirdPerson      = 30u;
    inline constexpr size_t kInputCamToThirdPerson      = 32u;
    inline constexpr size_t kInputCamToFirstPerson      = 33u;

    // CL_Move bSendPacket offset relative to CL_Move EBP (verified at engine.dll + 0x7D31D)
    inline constexpr intptr_t kClMoveSendPacketOffset   = -0x1D;
}

using CreateInterfaceFn = void*(__cdecl*)(const char* name, int* return_code);
using TraceRayFn = void(__thiscall*)(void* ecx, const Ray_t& ray, uint32_t fMask, void* pFilter, void* pTrace);
using UnlockCursorFn = void(__thiscall*)(void* ecx);
using RandomSeedFn = void(__cdecl*)(int seed);
using RandomFloatFn = float(__cdecl*)(float min_val, float max_val);

using SetupMoveFn = void(__thiscall*)(void* pred, void* player, CUserCmd* cmd, void* move_helper, void* move_data);
using FinishMoveFn = void(__thiscall*)(void* pred, void* player, CUserCmd* cmd, void* move_data);
using ProcessMovementFn = void(__thiscall*)(void* gm, void* player, void* move_data);
using TrackPredErrorsFn = void(__thiscall*)(void* gm, void* player);
using UpdateSpreadFn = void(__thiscall*)(void* weapon);
using GetCSWpnDataFn = void*(__thiscall*)(void* weapon);
using StudioPSeqdescFn = const void*(__thiscall*)(void* cstudio, int seq);
using SetupBonesFn = bool(__thiscall*)(void* renderable, Matrix3x4* out, int max_bones, int bone_mask, float curtime);
using CamIsThirdPersonFn = int(__thiscall*)(void* input, int slot);
using CamSwitchFn = void(__thiscall*)(void* input);
using FindVarFn = void*(__thiscall*)(void* cvar_iface, const char* name);

struct SdkContext {
    uintptr_t cli_base = 0;
    uintptr_t cli_size = 0;
    uintptr_t eng_base = 0;
    uintptr_t eng_size = 0;
    uintptr_t dx_base = 0;
    uintptr_t vgui_base = 0;
    uintptr_t vstd_base = 0;

    HWND game_hwnd = nullptr;
    IDirect3DDevice9* d3d_device = nullptr;
    uintptr_t* d3d_vtable = nullptr;

    uintptr_t* vclient_vtable = nullptr;
    std::array<uintptr_t*, 2> client_mode_vtables{};
    int client_mode_count = 0;

    void* vgui_surface = nullptr;
    uintptr_t* surface_vtable = nullptr;
    int lock_cursor_slot = -1;
    UnlockCursorFn unlock_cursor = nullptr;

    void* engine_trace = nullptr;
    TraceRayFn trace_ray = nullptr;

    void* prediction = nullptr;
    SetupMoveFn pred_setup_move = nullptr;
    FinishMoveFn pred_finish_move = nullptr;

    void* game_movement = nullptr;
    ProcessMovementFn gm_process_movement = nullptr;
    TrackPredErrorsFn gm_start_track = nullptr;
    TrackPredErrorsFn gm_finish_track = nullptr;

    void* input_ptr = nullptr;
    CamIsThirdPersonFn cam_is_thirdperson = nullptr;
    CamSwitchFn cam_to_thirdperson = nullptr;
    CamSwitchFn cam_to_firstperson = nullptr;

    void* cvar_iface = nullptr;
    FindVarFn cvar_find = nullptr;

    UpdateSpreadFn update_spread = nullptr;
    GetCSWpnDataFn get_wpn_data = nullptr;
    StudioPSeqdescFn studio_pseqdesc = nullptr;

    RandomSeedFn random_seed = nullptr;
    RandomFloatFn random_float = nullptr;

    Matrix4x4 last_vm{};
    bool has_last_vm = false;
    mutable std::mutex cache_mtx_;
    std::unordered_map<uintptr_t, std::string> vtable_class_cache;
    std::unordered_map<uint64_t, bool> seq_death_cache;
    std::string last_error;

    void clear_map_caches() noexcept {
        std::lock_guard<std::mutex> lk(cache_mtx_);
        seq_death_cache.clear();
        has_last_vm = false;
    }

    bool initialize() {
        cli_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"client.dll"));
        eng_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"engine.dll"));
        dx_base  = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"shaderapidx9.dll"));
        vgui_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"vguimatsurface.dll"));
        vstd_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"vstdlib.dll"));
        if (!cli_base || !eng_base || !dx_base || !vgui_base || !vstd_base) {
            last_error = "Missing required game modules (client/engine/shaderapidx9/vguimatsurface/vstdlib).";
            return false;
        }
        random_seed = reinterpret_cast<RandomSeedFn>(reinterpret_cast<void*>(
            GetProcAddress(reinterpret_cast<HMODULE>(vstd_base), "RandomSeed")));
        random_float = reinterpret_cast<RandomFloatFn>(reinterpret_cast<void*>(
            GetProcAddress(reinterpret_cast<HMODULE>(vstd_base), "RandomFloat")));

        auto module_size = [](uintptr_t base) -> uintptr_t {
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
            return nt->OptionalHeader.SizeOfImage;
        };
        cli_size = module_size(cli_base);
        eng_size = module_size(eng_base);

        const uintptr_t vclient_inst = cli_base + l4d2::rvas::dwVClient;
        vclient_vtable = *reinterpret_cast<uintptr_t**>(vclient_inst);

        if (!resolve_client_modes()) {
            last_error = "resolve_client_modes() failed via VClient016->vt[9]->GetClientMode().";
            return false;
        }
        resolve_engine_trace();
        resolve_vgui_surface();
        resolve_prediction_and_input();
        resolve_cvars();

        if (!resolve_d3d9_device()) {
            return false;
        }

        if (d3d_device) {
            D3DDEVICE_CREATION_PARAMETERS cp{};
            if (SUCCEEDED(d3d_device->GetCreationParameters(&cp)) && cp.hFocusWindow) {
                game_hwnd = cp.hFocusWindow;
            }
        }
        if (!game_hwnd) {
            game_hwnd = find_game_window();
        }
        if (!game_hwnd) {
            last_error = "Failed to locate game HWND.";
            return false;
        }

        g_cfg.stats.cli_base = static_cast<uint32_t>(cli_base);
        g_cfg.stats.eng_base = static_cast<uint32_t>(eng_base);
        g_cfg.stats.cm_vtable = client_mode_count > 0 ? static_cast<uint32_t>(reinterpret_cast<uintptr_t>(client_mode_vtables[0])) : 0;
        g_cfg.stats.d3d_device = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(d3d_device));
        g_cfg.stats.surface_inst = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(vgui_surface));
        return true;
    }

    [[nodiscard]] CGlobalVarsBase32* get_globals() const noexcept {
        const uintptr_t gp = read_mem<uintptr_t>(cli_base + l4d2::rvas::dwGlobalVarsPtr);
        return is_plausible_ptr(gp) ? reinterpret_cast<CGlobalVarsBase32*>(gp) : nullptr;
    }

    [[nodiscard]] uintptr_t get_local_player(float& out_tick_interval) const noexcept {
        out_tick_interval = 1.0f / 30.0f;
        if (const auto* gv = get_globals()) {
            if (gv->interval_per_tick > 0.001f && gv->interval_per_tick < 0.2f) {
                out_tick_interval = gv->interval_per_tick;
            }
        }

        const uintptr_t cs_raw = read_mem<uintptr_t>(eng_base + l4d2::rvas::dwClientStateSlot0Ptr);
        if (!is_plausible_ptr(cs_raw)) return 0;
        const uintptr_t cs = cs_raw + l4d2::engine_offsets::ClientState_Add;
        if (read_mem<int32_t>(cs + l4d2::engine_offsets::ClientState_Signon) != 6) return 0;

        const int32_t slot = read_mem<int32_t>(cs + l4d2::engine_offsets::ClientState_PlayerSlot);
        if (slot < 0 || slot >= 64) return 0;

        const auto* ent_arr = reinterpret_cast<const CEntInfo32*>(cli_base + l4d2::rvas::dwEntPtrArray);
        return static_cast<uintptr_t>(ent_arr[slot + 1].m_pEntity);
    }

    [[nodiscard]] uintptr_t resolve_handle(uint32_t handle) const noexcept {
        if (handle == 0 || handle == 0xFFFFFFFFu) return 0;
        const uint32_t idx = handle & 0xFFFu;
        const int32_t serial = static_cast<int32_t>(handle >> 12);
        const auto* ent_arr = reinterpret_cast<const CEntInfo32*>(cli_base + l4d2::rvas::dwEntPtrArray);
        if (!is_plausible_ptr(ent_arr[idx].m_pEntity) || ent_arr[idx].m_SerialNumber != serial) {
            return 0;
        }
        return static_cast<uintptr_t>(ent_arr[idx].m_pEntity);
    }

    [[nodiscard]] float get_curtime() const noexcept {
        const auto* gv = get_globals();
        return gv ? gv->curtime : 0.0f;
    }

    [[nodiscard]] bool is_in_game() const noexcept {
        const uintptr_t cs_raw = read_mem<uintptr_t>(eng_base + l4d2::rvas::dwClientStateSlot0Ptr);
        if (!is_plausible_ptr(cs_raw)) return false;
        const uintptr_t cs = cs_raw + l4d2::engine_offsets::ClientState_Add;
        return read_mem<int32_t>(cs + l4d2::engine_offsets::ClientState_Signon) == 6;
    }

    // Filters out dead/dying Common Infected and Witch entities (including stumbling death animations)
    [[nodiscard]] bool is_infected_alive(uintptr_t ent) noexcept {
        if (!is_plausible_ptr(ent)) return false;
        if (read_mem<uint8_t>(ent + l4d2::netvars::Infected::m_bClientSideRagdoll) != 0) return false;
        if (read_mem<uint8_t>(ent + l4d2::netvars::Infected::m_nSolidType) == 0) return false;
        // FSOLID_NOT_SOLID (0x0004) is set immediately when Infected/Witch dies
        const uint16_t solid_flags = read_mem<uint16_t>(ent + l4d2::netvars::Infected::m_usSolidFlags);
        if ((solid_flags & 0x0004u) != 0) return false;
        // EF_NODRAW (0x0020)
        const int32_t effects = read_mem<int32_t>(ent + l4d2::netvars::Infected::m_fEffects);
        if ((effects & 0x0020) != 0) return false;
        // COLLISION_GROUP_DEBRIS (1) / DEBRIS_TRIGGER (2)
        const int32_t col_grp = read_mem<int32_t>(ent + l4d2::netvars::Infected::m_CollisionGroup);
        if (col_grp == 1 || col_grp == 2) return false;

        // Check active animation sequence name & activity via CStudioHdr::pSeqdesc (handles included anim_common.mdl)
        if (studio_pseqdesc) {
            const uintptr_t cstudio = read_mem<uintptr_t>(ent + l4d2::engine_offsets::Entity_m_pStudioHdr);
            const int32_t seq = read_mem<int32_t>(ent + l4d2::netvars::Infected::m_nSequence);
            if (is_plausible_ptr(cstudio) && seq >= 0 && seq < 4096) {
                // Guard against freshly-spawned horde entities with uninitialized CStudioHdr::m_pStudioHdr / m_pVModel
                const uintptr_t raw_hdr = read_mem<uintptr_t>(cstudio);
                const uintptr_t vmodel = read_mem<uintptr_t>(cstudio + 4);
                const bool hdr_ready = is_plausible_ptr(raw_hdr) &&
                    (vmodel == 0 || (is_plausible_ptr(vmodel) && is_plausible_ptr(read_mem<uintptr_t>(vmodel + 8))));
                if (!hdr_ready) return true;

                const uint64_t key = (static_cast<uint64_t>(cstudio) << 16) | static_cast<uint64_t>(seq);
                {
                    std::lock_guard<std::mutex> lk(cache_mtx_);
                    auto it = seq_death_cache.find(key);
                    if (it != seq_death_cache.end()) {
                        if (it->second) return false;
                        return true;
                    }
                }
                bool is_death_seq = false;
                const uintptr_t seq_ptr = reinterpret_cast<uintptr_t>(
                    studio_pseqdesc(reinterpret_cast<void*>(cstudio), seq));
                if (is_plausible_ptr(seq_ptr)) {
                    const int32_t lbl_off = read_mem<int32_t>(seq_ptr + 0x04);
                    const int32_t act_off = read_mem<int32_t>(seq_ptr + 0x08);
                    auto has_death_kw = [](const char* s) noexcept -> bool {
                        if (!s || !s[0]) return false;
                        auto ci_find = [&](const char* needle) noexcept {
                            const size_t nlen = std::strlen(needle);
                            for (const char* p = s; *p; ++p) {
                                size_t i = 0;
                                while (i < nlen && p[i] &&
                                       ((p[i] >= 'A' && p[i] <= 'Z' ? p[i] + 32 : p[i]) == needle[i])) {
                                    ++i;
                                }
                                if (i == nlen) return true;
                            }
                            return false;
                        };
                        return ci_find("death") || ci_find("dying") || ci_find("die") ||
                               ci_find("ragdoll") || ci_find("dead");
                    };
                    if (lbl_off > 0 && lbl_off < 0x1000000) {
                        const char* lbl = reinterpret_cast<const char*>(seq_ptr + static_cast<uintptr_t>(lbl_off));
                        if (has_death_kw(lbl)) is_death_seq = true;
                    }
                    if (!is_death_seq && act_off > 0 && act_off < 0x1000000) {
                        const char* act = reinterpret_cast<const char*>(seq_ptr + static_cast<uintptr_t>(act_off));
                        if (has_death_kw(act)) is_death_seq = true;
                    }
                }
                {
                    std::lock_guard<std::mutex> lk(cache_mtx_);
                    if (seq_death_cache.size() > 4096) seq_death_cache.clear();
                    seq_death_cache.emplace(key, is_death_seq);
                }
                if (is_death_seq) return false;
            }
        }
        return true;
    }

    [[nodiscard]] bool setup_entity_bones(uintptr_t ent, Matrix3x4* out_bones, int max_bones, float sim_time) const noexcept {
        if (!is_plausible_ptr(ent) || !out_bones || max_bones <= 0) return false;
        void* renderable = reinterpret_cast<void*>(ent + 0x4);
        const uintptr_t vt_addr = read_mem<uintptr_t>(ent + 0x4);
        if (vt_addr < cli_base || vt_addr >= cli_base + cli_size) return false;
        const auto* vt = reinterpret_cast<const uintptr_t*>(vt_addr);
        const uintptr_t fn_addr = vt[l4d2_ext::kRenderableSetupBones];
        if (fn_addr < cli_base || fn_addr >= cli_base + cli_size) return false;
        auto fn = reinterpret_cast<SetupBonesFn>(fn_addr);
        return fn(renderable, out_bones, max_bones, static_cast<int>(kBoneUsedByHitbox), sim_time);
    }

    [[nodiscard]] float get_convar_float(const char* name, float fallback) const noexcept {
        if (!cvar_iface || !cvar_find || !name) return fallback;
        void* cv = cvar_find(cvar_iface, name);
        if (!is_plausible_ptr(reinterpret_cast<uintptr_t>(cv))) return fallback;
        // Source 2007/L4D2 ConVar: m_pParent at +0x1C, m_fValue at +0x2C
        const uintptr_t parent = read_mem<uintptr_t>(reinterpret_cast<uintptr_t>(cv) + 0x1C);
        const uintptr_t real_cv = is_plausible_ptr(parent) ? parent : reinterpret_cast<uintptr_t>(cv);
        const float val = read_mem<float>(real_cv + 0x2C);
        return std::isfinite(val) ? val : fallback;
    }

    void set_convar_value(const char* name, float fval, int32_t ival) const noexcept {
        if (!cvar_iface || !cvar_find || !name) return;
        void* cv = cvar_find(cvar_iface, name);
        if (!is_plausible_ptr(reinterpret_cast<uintptr_t>(cv))) return;
        const uintptr_t parent = read_mem<uintptr_t>(reinterpret_cast<uintptr_t>(cv) + 0x1C);
        const uintptr_t real_cv = is_plausible_ptr(parent) ? parent : reinterpret_cast<uintptr_t>(cv);
        write_mem<float>(real_cv + 0x2C, fval);
        write_mem<int32_t>(real_cv + 0x30, ival);
    }

    void set_convar_int(const char* name, int32_t ival) const noexcept {
        set_convar_value(name, static_cast<float>(ival), ival);
    }

    void set_convar_float(const char* name, float fval) const noexcept {
        set_convar_value(name, fval, static_cast<int32_t>(fval));
    }

    [[nodiscard]] float get_lerp_time() const noexcept {
        const float interp = get_convar_float("cl_interp", 0.1f);
        const float ratio = get_convar_float("cl_interp_ratio", 2.0f);
        const float update = std::max(1.0f, get_convar_float("cl_updaterate", 30.0f));
        const float min_r = get_convar_float("sv_client_min_interp_ratio", 0.0f);
        const float max_r = get_convar_float("sv_client_max_interp_ratio", 5.0f);
        float clamped_ratio = ratio;
        if (min_r > 0.0f && max_r >= min_r) {
            clamped_ratio = std::clamp(ratio, min_r, max_r);
        }
        return std::max(interp, clamped_ratio / update);
    }

    [[nodiscard]] bool read_view_matrix(Matrix4x4& out_mat) noexcept {
        const uintptr_t renderer = read_mem<uintptr_t>(eng_base + l4d2::rvas::dwEngineRendererPtr);
        if (!is_plausible_ptr(renderer)) return false;

        for (int tries = 0; tries < 128; ++tries) {
            const int32_t ss_before = *reinterpret_cast<volatile const int32_t*>(
                renderer + l4d2::engine_offsets::Renderer_StackSize);
            if (ss_before == 1) {
                Matrix4x4 cand{};
                std::memcpy(&cand, reinterpret_cast<const void*>(renderer + l4d2::engine_offsets::Renderer_FallbackMat), sizeof(cand));
                const int32_t ss_after = *reinterpret_cast<volatile const int32_t*>(
                    renderer + l4d2::engine_offsets::Renderer_StackSize);
                if (ss_after == 1) {
                    last_vm = cand;
                    has_last_vm = true;
                    out_mat = cand;
                    return true;
                }
            }
        }
        if (has_last_vm) {
            out_mat = last_vm;
            return true;
        }
        return false;
    }

    const std::string& resolve_class_name(uintptr_t ent) {
        static const std::string kEmpty;
        const uintptr_t net_vt = read_mem<uintptr_t>(ent + 0x8);
        if (net_vt < cli_base || net_vt >= cli_base + cli_size) return kEmpty;

        {
            std::lock_guard<std::mutex> lk(cache_mtx_);
            auto it = vtable_class_cache.find(net_vt);
            if (it != vtable_class_cache.end()) return it->second;
        }

        std::string resolved;
        const uintptr_t fn_get_cc = read_mem<uintptr_t>(net_vt + 4);
        if (fn_get_cc >= cli_base && fn_get_cc < cli_base + cli_size) {
            const auto* b = reinterpret_cast<const uint8_t*>(fn_get_cc);
            if (b[0] == 0xB8) {
                const uintptr_t cc_ptr = *reinterpret_cast<const uintptr_t*>(b + 1);
                if (cc_ptr >= cli_base && cc_ptr < cli_base + cli_size) {
                    const uintptr_t name_ptr = read_mem<uintptr_t>(cc_ptr + 8);
                    if (name_ptr >= cli_base && name_ptr < cli_base + cli_size) {
                        resolved = reinterpret_cast<const char*>(name_ptr);
                    }
                }
            }
        }
        std::lock_guard<std::mutex> lk(cache_mtx_);
        auto [ins, _] = vtable_class_cache.emplace(net_vt, std::move(resolved));
        return ins->second;
    }

private:
    struct EnumCtx { DWORD pid; HWND best; LONG area; };

    static BOOL CALLBACK enum_windows_cb(HWND hw, LPARAM lp) noexcept {
        auto* c = reinterpret_cast<EnumCtx*>(lp);
        DWORD wpid = 0;
        GetWindowThreadProcessId(hw, &wpid);
        if (wpid != c->pid || !IsWindowVisible(hw)) return TRUE;
        RECT rc{};
        if (GetClientRect(hw, &rc)) {
            const LONG a = (rc.right - rc.left) * (rc.bottom - rc.top);
            if (a > c->area) { c->area = a; c->best = hw; }
        }
        return TRUE;
    }

    static HWND find_game_window() noexcept {
        EnumCtx ctx{GetCurrentProcessId(), nullptr, 0};
        EnumWindows(&enum_windows_cb, reinterpret_cast<LPARAM>(&ctx));
        return ctx.best ? ctx.best : FindWindowW(L"Valve001", nullptr);
    }

    bool resolve_client_modes() {
        const uintptr_t vclient = cli_base + l4d2::rvas::dwVClient;
        const uintptr_t* chl_vt = *reinterpret_cast<uintptr_t**>(vclient);
        const auto* fn9 = reinterpret_cast<const uint8_t*>(chl_vt[9]);
        if (!fn9 || fn9[3] != 0xE8) return false;

        const int32_t rel = *reinterpret_cast<const int32_t*>(fn9 + 4);
        const uint8_t* get_cm = fn9 + 8 + rel;
        if (reinterpret_cast<uintptr_t>(get_cm) < cli_base ||
            reinterpret_cast<uintptr_t>(get_cm) >= cli_base + cli_size) {
            return false;
        }

        uintptr_t cm_arr_addr = 0, cm_norm_addr = 0;
        for (int i = 0; i < 40; ++i) {
            if (get_cm[i] == 0x8B && get_cm[i + 1] == 0x04 && get_cm[i + 2] == 0x85) {
                cm_arr_addr = *reinterpret_cast<const uintptr_t*>(get_cm + i + 3);
            } else if (get_cm[i] == 0xA1 && i > 16) {
                cm_norm_addr = *reinterpret_cast<const uintptr_t*>(get_cm + i + 1);
            }
        }

        auto add_cm = [&](uintptr_t ptr_addr) {
            if (!is_plausible_ptr(ptr_addr)) return;
            const uintptr_t cm_obj = *reinterpret_cast<uintptr_t*>(ptr_addr);
            if (!is_plausible_ptr(cm_obj)) return;
            uintptr_t* vt = *reinterpret_cast<uintptr_t**>(cm_obj);
            if (!vt) return;
            for (int i = 0; i < client_mode_count; ++i) {
                if (client_mode_vtables[i] == vt) return;
            }
            if (client_mode_count < 2) client_mode_vtables[client_mode_count++] = vt;
        };
        add_cm(cm_arr_addr);
        add_cm(cm_norm_addr);
        return client_mode_count > 0;
    }

    void resolve_engine_trace() {
        auto ci = reinterpret_cast<CreateInterfaceFn>(reinterpret_cast<void*>(
            GetProcAddress(reinterpret_cast<HMODULE>(eng_base), "CreateInterface")));
        if (ci) engine_trace = ci("EngineTraceClient003", nullptr);
        if (!engine_trace) engine_trace = reinterpret_cast<void*>(eng_base + 0x42FA5C);
        const uintptr_t* vt = *reinterpret_cast<uintptr_t**>(engine_trace);
        if (vt) trace_ray = reinterpret_cast<TraceRayFn>(vt[5]);
    }

    void resolve_vgui_surface() {
        auto ci = reinterpret_cast<CreateInterfaceFn>(reinterpret_cast<void*>(
            GetProcAddress(reinterpret_cast<HMODULE>(vgui_base), "CreateInterface")));
        if (!ci) return;
        vgui_surface = ci("VGUI_Surface031", nullptr);
        if (!vgui_surface) vgui_surface = ci("VGUI_Surface030", nullptr);
        if (!vgui_surface) return;
        surface_vtable = *reinterpret_cast<uintptr_t**>(vgui_surface);
        if (!surface_vtable) return;

        for (int s = 55; s <= 65; ++s) {
            const auto* fn = reinterpret_cast<const uint8_t*>(surface_vtable[s]);
            if (!fn) continue;
            if (fn[0] == 0x6A && fn[1] == 0x00 && fn[2] == 0xE8) {
                unlock_cursor = reinterpret_cast<UnlockCursorFn>(surface_vtable[s]);
            } else if (fn[0] == 0x6A && fn[1] == 0x01 && fn[2] == 0xE8) {
                lock_cursor_slot = s;
            }
        }
    }

    void resolve_prediction_and_input() {
        auto ci = reinterpret_cast<CreateInterfaceFn>(reinterpret_cast<void*>(
            GetProcAddress(reinterpret_cast<HMODULE>(cli_base), "CreateInterface")));
        if (ci) {
            prediction = ci("VClientPrediction001", nullptr);
            game_movement = ci("GameMovement001", nullptr);
        }
        if (prediction) {
            const uintptr_t* pvt = *reinterpret_cast<uintptr_t**>(prediction);
            if (pvt) {
                pred_setup_move = reinterpret_cast<SetupMoveFn>(pvt[l4d2_ext::kPredSetupMove]);
                pred_finish_move = reinterpret_cast<FinishMoveFn>(pvt[l4d2_ext::kPredFinishMove]);
            }
        }
        if (game_movement) {
            const uintptr_t* gvt = *reinterpret_cast<uintptr_t**>(game_movement);
            if (gvt) {
                gm_process_movement = reinterpret_cast<ProcessMovementFn>(gvt[l4d2_ext::kGameMoveProcessMovement]);
                gm_start_track = reinterpret_cast<TrackPredErrorsFn>(gvt[l4d2_ext::kGameMoveStartTrackErrors]);
                gm_finish_track = reinterpret_cast<TrackPredErrorsFn>(gvt[l4d2_ext::kGameMoveFinishTrackErrors]);
            }
        }

        // Resolve g_pInput dynamically from VClient[20] (CreateMove) with fallback to verified RVA
        uintptr_t inp = 0;
        if (vclient_vtable) {
            const auto* cm20 = reinterpret_cast<const uint8_t*>(vclient_vtable[20]);
            if (cm20) {
                for (int i = 0; i < 64; ++i) {
                    if (cm20[i] == 0x8B && cm20[i + 1] == 0x0D && cm20[i + 6] == 0x8B && cm20[i + 7] == 0x01) {
                        const uintptr_t p_addr = *reinterpret_cast<const uintptr_t*>(cm20 + i + 2);
                        if (p_addr >= cli_base && p_addr < cli_base + cli_size) {
                            inp = read_mem<uintptr_t>(p_addr);
                            break;
                        }
                    }
                }
            }
        }
        if (!is_plausible_ptr(inp)) {
            inp = read_mem<uintptr_t>(cli_base + l4d2_ext::kRvaGlobalInputPtr);
        }
        if (is_plausible_ptr(inp)) {
            input_ptr = reinterpret_cast<void*>(inp);
            const uintptr_t* ivt = *reinterpret_cast<uintptr_t**>(input_ptr);
            if (ivt) {
                cam_is_thirdperson = reinterpret_cast<CamIsThirdPersonFn>(ivt[l4d2_ext::kInputCamIsThirdPerson]);
                cam_to_thirdperson = reinterpret_cast<CamSwitchFn>(ivt[l4d2_ext::kInputCamToThirdPerson]);
                cam_to_firstperson = reinterpret_cast<CamSwitchFn>(ivt[l4d2_ext::kInputCamToFirstPerson]);
            }
        }

        // Validate UpdateSpread prologue (53 8B DC 83 EC 08 83 E4 F0) and GetCSWpnData
        const auto* us_bytes = reinterpret_cast<const uint8_t*>(cli_base + l4d2_ext::kRvaUpdateSpread);
        if (us_bytes[0] == 0x53 && us_bytes[1] == 0x8B && us_bytes[2] == 0xDC) {
            update_spread = reinterpret_cast<UpdateSpreadFn>(cli_base + l4d2_ext::kRvaUpdateSpread);
        }
        get_wpn_data = reinterpret_cast<GetCSWpnDataFn>(cli_base + l4d2_ext::kRvaGetCSWpnData);

        const auto* ps_bytes = reinterpret_cast<const uint8_t*>(cli_base + l4d2_ext::kRvaStudioHdrPSeqdesc);
        if (ps_bytes[0] == 0x55 && ps_bytes[1] == 0x8B && ps_bytes[2] == 0xEC) {
            studio_pseqdesc = reinterpret_cast<StudioPSeqdescFn>(cli_base + l4d2_ext::kRvaStudioHdrPSeqdesc);
        }

        g_cfg.log("[+] Prediction=%p GameMove=%p Input=%p UpdateSpread=%p",
                  prediction, game_movement, input_ptr, reinterpret_cast<void*>(update_spread));
    }

    void resolve_cvars() {
        auto ci = reinterpret_cast<CreateInterfaceFn>(reinterpret_cast<void*>(
            GetProcAddress(reinterpret_cast<HMODULE>(vstd_base), "CreateInterface")));
        if (!ci) return;
        cvar_iface = ci("VEngineCvar007", nullptr);
        if (!cvar_iface) return;
        const uintptr_t* vt = *reinterpret_cast<uintptr_t**>(cvar_iface);
        // Verified live from client.dll 0x100A7A92: mov edx, [eax+0x34] -> slot 13
        if (vt && is_plausible_ptr(vt[13])) {
            cvar_find = reinterpret_cast<FindVarFn>(vt[13]);
        }
    }

    bool resolve_d3d9_device() {
        auto ci = reinterpret_cast<CreateInterfaceFn>(reinterpret_cast<void*>(
            GetProcAddress(reinterpret_cast<HMODULE>(dx_base), "CreateInterface")));
        void* shader_dev = ci ? ci("ShaderDevice001", nullptr) : nullptr;
        if (shader_dev) {
            const uintptr_t* sd_vt = *reinterpret_cast<uintptr_t**>(shader_dev);
            if (sd_vt) {
                for (int slot : {5, 4, 6}) {
                    const auto* fn = reinterpret_cast<const uint8_t*>(sd_vt[slot]);
                    if (!fn) continue;
                    for (int i = 0; i < 16; ++i) {
                        if (fn[i] == 0x39 && fn[i + 1] == 0x05) {
                            const uintptr_t dev_ptr_addr = *reinterpret_cast<const uintptr_t*>(fn + i + 2);
                            if (is_plausible_ptr(dev_ptr_addr)) {
                                for (int w = 0; w < 30; ++w) {
                                    auto* dev = *reinterpret_cast<IDirect3DDevice9**>(dev_ptr_addr);
                                    if (is_plausible_ptr(reinterpret_cast<uintptr_t>(dev))) {
                                        d3d_device = dev;
                                        d3d_vtable = *reinterpret_cast<uintptr_t**>(dev);
                                        if (d3d_vtable) {
                                            g_cfg.log("[+] Resolved live IDirect3DDevice9=%p vt=%p via ShaderDevice001::vt[%d]",
                                                      dev, d3d_vtable, slot);
                                            return true;
                                        }
                                    }
                                    Sleep(50);
                                }
                            }
                        }
                    }
                }
            }
        }

        IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
        if (!d3d) {
            last_error = "Direct3DCreate9 failed and ShaderDevice001->vt[5] pattern did not yield device.";
            return false;
        }

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"L4D2SuiteDummyD3D";
        RegisterClassExW(&wc);

        HWND dummy_hwnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW,
                                          0, 0, 64, 64, nullptr, nullptr, wc.hInstance, nullptr);
        D3DPRESENT_PARAMETERS pp{};
        pp.Windowed = TRUE;
        pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
        pp.BackBufferFormat = D3DFMT_UNKNOWN;
        pp.BackBufferWidth = 64;
        pp.BackBufferHeight = 64;
        pp.hDeviceWindow = dummy_hwnd;

        IDirect3DDevice9* dev = nullptr;
        const HRESULT hr = d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, dummy_hwnd,
                                             D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dev);
        if (SUCCEEDED(hr) && dev) {
            d3d_vtable = *reinterpret_cast<uintptr_t**>(dev);
            dev->Release();
        } else {
            char ebuf[128]{};
            std::snprintf(ebuf, sizeof(ebuf),
                          "Both ShaderDevice001 device lookup and fallback CreateDevice failed (hr=0x%08lX).",
                          static_cast<unsigned long>(hr));
            last_error = ebuf;
        }
        d3d->Release();
        if (dummy_hwnd) DestroyWindow(dummy_hwnd);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return d3d_vtable != nullptr;
    }
};

inline SdkContext g_sdk;

}  // namespace suite
