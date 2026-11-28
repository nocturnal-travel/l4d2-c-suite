#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <filesystem>

#include "core/config.hpp"
#include "core/hooks.hpp"
#include "core/sdk.hpp"

namespace {

HMODULE g_self_module = nullptr;

void sync_debug_console(bool& is_open) {
    const bool want = suite::g_cfg.ui.debug_console;
    if (want && !is_open) {
        if (AllocConsole()) {
            FILE* fp = nullptr;
            freopen_s(&fp, "CONOUT$", "w", stdout);
            SetConsoleOutputCP(CP_UTF8);
            SetConsoleTitleW(L"L4D2 RageSuite Debug Console");
            is_open = true;
            for (const auto& line : suite::g_cfg.copy_logs()) {
                std::printf("%s\n", line.c_str());
            }
        }
    } else if (!want && is_open) {
        FreeConsole();
        is_open = false;
    }
}

DWORD WINAPI main_thread(LPVOID) {
    wchar_t mod_path[MAX_PATH]{};
    GetModuleFileNameW(g_self_module, mod_path, MAX_PATH);
    suite::g_cfg.dll_dir = std::filesystem::path(mod_path).parent_path().wstring();
    suite::g_cfg.load(0);

    while (!GetModuleHandleW(L"client.dll") ||
           !GetModuleHandleW(L"engine.dll") ||
           !GetModuleHandleW(L"shaderapidx9.dll") ||
           !GetModuleHandleW(L"vguimatsurface.dll")) {
        Sleep(100);
    }

    if (!suite::g_sdk.initialize() || !suite::hooks::install()) {
        const std::string err = suite::g_sdk.last_error.empty() ? "unknown error" : suite::g_sdk.last_error;
        {
            std::ofstream lf(std::filesystem::path(suite::g_cfg.dll_dir) / "l4d2_suite_error.log");
            if (lf.is_open()) lf << err << "\n";
        }
        suite::g_cfg.ui.debug_console = true;
        bool con = false;
        sync_debug_console(con);
        std::printf("[-] L4D2 RageSuite initialization failed: %s\n", err.c_str());
        Sleep(4000);
        if (con) FreeConsole();
        FreeLibraryAndExitThread(g_self_module, 1);
        return 1;
    }

    auto key_edge = [](int vk, bool& prev) -> bool {
        const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        const bool trig = down && !prev;
        prev = down;
        return trig;
    };

    bool con_open = false;
    bool p_f5 = false, p_f6 = false, p_f7 = false, p_f8 = false, p_f9 = false;
    while (!suite::g_cfg.unload_requested.load(std::memory_order_acquire)) {
        const bool game_focused = (GetForegroundWindow() == suite::g_sdk.game_hwnd);
        if (game_focused) {
            if (GetAsyncKeyState(VK_DELETE) & 0x8000) {
                suite::g_cfg.unload_requested.store(true);
                break;
            }
            if (key_edge(VK_F5, p_f5)) {
                suite::g_cfg.aa.thirdperson = !suite::g_cfg.aa.thirdperson;
                suite::g_cfg.log("[*] Thirdperson: %s", suite::g_cfg.aa.thirdperson ? "ON" : "OFF");
            }
            if (key_edge(VK_F6, p_f6)) {
                suite::g_cfg.aim.paused = !suite::g_cfg.aim.paused;
                suite::g_cfg.log("[*] Ragebot: %s", suite::g_cfg.aim.paused ? "PAUSED" : "ACTIVE");
            }
            if (key_edge(VK_F7, p_f7)) {
                suite::g_cfg.move.bhop_enabled = !suite::g_cfg.move.bhop_enabled;
                suite::g_cfg.log("[*] Bhop: %s", suite::g_cfg.move.bhop_enabled ? "ON" : "OFF");
            }
            if (key_edge(VK_F8, p_f8)) {
                suite::g_cfg.move.auto_strafe = !suite::g_cfg.move.auto_strafe;
                suite::g_cfg.log("[*] Auto-Strafe: %s", suite::g_cfg.move.auto_strafe ? "ON" : "OFF");
            }
            if (key_edge(VK_F9, p_f9)) {
                suite::g_cfg.move.edge_jump = !suite::g_cfg.move.edge_jump;
                suite::g_cfg.log("[*] EdgeJump: %s", suite::g_cfg.move.edge_jump ? "ON" : "OFF");
            }
        } else {
            p_f5 = p_f6 = p_f7 = p_f8 = p_f9 = false;
        }
        sync_debug_console(con_open);
        Sleep(30);
    }

    suite::hooks::uninstall();
    if (con_open) FreeConsole();
    FreeLibraryAndExitThread(g_self_module, 0);
    return 0;
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        g_self_module = hModule;
        HANDLE th = CreateThread(nullptr, 0, main_thread, nullptr, 0, nullptr);
        if (th) CloseHandle(th);
    }
    return TRUE;
}
