#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>

#include <cstdio>
#include <filesystem>
#include <string>

namespace {

class HandleGuard {
public:
    explicit HandleGuard(HANDLE h = nullptr) noexcept : handle_(h) {}
    ~HandleGuard() { reset(); }
    HandleGuard(const HandleGuard&) = delete;
    HandleGuard& operator=(const HandleGuard&) = delete;
    [[nodiscard]] bool valid() const noexcept { return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE; }
    [[nodiscard]] HANDLE get() const noexcept { return handle_; }
    void reset(HANDLE h = nullptr) noexcept {
        if (valid()) CloseHandle(handle_);
        handle_ = h;
    }
private:
    HANDLE handle_;
};

DWORD find_process_id(const wchar_t* exe_name) noexcept {
    HandleGuard snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snap.valid()) return 0;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (!Process32FirstW(snap.get(), &pe)) return 0;
    do {
        if (_wcsicmp(pe.szExeFile, exe_name) == 0) {
            return pe.th32ProcessID;
        }
    } while (Process32NextW(snap.get(), &pe));
    return 0;
}

bool is_module_loaded(DWORD pid, const wchar_t* mod_name) noexcept {
    HandleGuard snap(CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid));
    if (!snap.valid()) return false;
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    if (!Module32FirstW(snap.get(), &me)) return false;
    do {
        if (_wcsicmp(me.szModule, mod_name) == 0) {
            return true;
        }
    } while (Module32NextW(snap.get(), &me));
    return false;
}

std::wstring default_dll_path() {
    wchar_t exe_path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    std::filesystem::path dir = std::filesystem::path(exe_path).parent_path();
    return (dir / L"l4d2_suite.dll").wstring();
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    const std::wstring dll_path = (argc >= 2) ? std::wstring(argv[1]) : default_dll_path();
    const std::filesystem::path fs_path(dll_path);

    if (!std::filesystem::exists(fs_path)) {
        std::printf("[-] DLL not found: %ls\n", dll_path.c_str());
        return 1;
    }

    const std::wstring abs_dll = std::filesystem::canonical(fs_path).wstring();
    const std::wstring mod_name = fs_path.filename().wstring();

    const DWORD pid = find_process_id(L"left4dead2.exe");
    if (!pid) {
        std::printf("[-] left4dead2.exe is not running.\n");
        return 1;
    }

    if (is_module_loaded(pid, mod_name.c_str())) {
        std::printf("[!] %ls is already loaded in left4dead2.exe (PID %lu). Press [DEL] in-game to unload first.\n",
                    mod_name.c_str(), static_cast<unsigned long>(pid));
        return 0;
    }

    HandleGuard proc(OpenProcess(
        PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
        FALSE, pid));
    if (!proc.valid()) {
        std::printf("[-] OpenProcess failed (err=%lu). Try running as administrator.\n",
                    static_cast<unsigned long>(GetLastError()));
        return 1;
    }

    const size_t bytes = (abs_dll.size() + 1) * sizeof(wchar_t);
    LPVOID remote_buf = VirtualAllocEx(proc.get(), nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote_buf) {
        std::printf("[-] VirtualAllocEx failed (err=%lu).\n", static_cast<unsigned long>(GetLastError()));
        return 1;
    }

    if (!WriteProcessMemory(proc.get(), remote_buf, abs_dll.c_str(), bytes, nullptr)) {
        std::printf("[-] WriteProcessMemory failed (err=%lu).\n", static_cast<unsigned long>(GetLastError()));
        VirtualFreeEx(proc.get(), remote_buf, 0, MEM_RELEASE);
        return 1;
    }

    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    FARPROC load_lib = k32 ? GetProcAddress(k32, "LoadLibraryW") : nullptr;
    if (!load_lib) {
        std::printf("[-] Failed to resolve LoadLibraryW.\n");
        VirtualFreeEx(proc.get(), remote_buf, 0, MEM_RELEASE);
        return 1;
    }

    HandleGuard thread(CreateRemoteThread(
        proc.get(), nullptr, 0,
        reinterpret_cast<LPTHREAD_START_ROUTINE>(reinterpret_cast<void*>(load_lib)),
        remote_buf, 0, nullptr));
    if (!thread.valid()) {
        std::printf("[-] CreateRemoteThread failed (err=%lu).\n", static_cast<unsigned long>(GetLastError()));
        VirtualFreeEx(proc.get(), remote_buf, 0, MEM_RELEASE);
        return 1;
    }

    WaitForSingleObject(thread.get(), 5000);
    DWORD remote_hmod = 0;
    GetExitCodeThread(thread.get(), &remote_hmod);
    VirtualFreeEx(proc.get(), remote_buf, 0, MEM_RELEASE);

    if (!remote_hmod) {
        std::printf("[-] LoadLibraryW returned NULL inside left4dead2.exe.\n");
        return 1;
    }

    std::printf("[+] Injected %ls into left4dead2.exe (PID %lu, HMODULE=0x%08lX)\n",
                mod_name.c_str(), static_cast<unsigned long>(pid), static_cast<unsigned long>(remote_hmod));
    return 0;
}
