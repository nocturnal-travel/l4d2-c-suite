#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>

#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

namespace {

class HandleGuard {
public:
    explicit HandleGuard(HANDLE h = nullptr) noexcept : handle_(h) {}
    ~HandleGuard() { reset(); }
    HandleGuard(const HandleGuard&) = delete;
    HandleGuard& operator=(const HandleGuard&) = delete;
    HandleGuard(HandleGuard&& o) noexcept : handle_(o.handle_) { o.handle_ = nullptr; }
    HandleGuard& operator=(HandleGuard&& o) noexcept {
        if (this != &o) { reset(); handle_ = o.handle_; o.handle_ = nullptr; }
        return *this;
    }
    [[nodiscard]] bool valid() const noexcept { return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE; }
    [[nodiscard]] HANDLE get() const noexcept { return handle_; }
    void reset(HANDLE h = nullptr) noexcept {
        if (valid()) CloseHandle(handle_);
        handle_ = h;
    }
private:
    HANDLE handle_;
};

#pragma pack(push, 4)
struct InterfaceReg32 { uint32_t m_CreateFn, m_pName, m_pNext; };
struct ClientClass32 { uint32_t m_pCreateFn, m_pCreateEventFn, m_pNetworkName, m_pRecvTable, m_pNext; int32_t m_ClassID; };
struct RecvTable32 { uint32_t m_pProps; int32_t m_nProps; uint32_t m_pDecoder, m_pNetTableName; uint8_t m_bInitialized, m_bInMainList; uint16_t pad_; };
struct RecvProp32 {
    uint32_t m_pVarName; int32_t m_RecvType, m_Flags, m_StringBufferSize;
    uint8_t m_bInsideArray, pad_[3];
    uint32_t m_pExtraData, m_pArrayProp, m_ArrayLengthProxy, m_ProxyFn, m_DataTableProxyFn, m_pDataTable;
    int32_t m_Offset, m_ElementStride, m_nElements; uint32_t m_pParentArrayPropName;
};
#pragma pack(pop)

enum SendPropType : int32_t {
    DPT_Int = 0, DPT_Float = 1, DPT_Vector = 2, DPT_VectorXY = 3,
    DPT_String = 4, DPT_Array = 5, DPT_DataTable = 6, DPT_Int64 = 7,
};

const char* prop_type_name(int32_t t) noexcept {
    switch (t) {
        case DPT_Int: return "int";
        case DPT_Float: return "float";
        case DPT_Vector: return "Vector";
        case DPT_VectorXY: return "Vector2D";
        case DPT_String: return "char*";
        case DPT_Array: return "Array";
        case DPT_DataTable: return "DataTable";
        case DPT_Int64: return "int64_t";
        default: return "unknown";
    }
}

struct ModuleInfo {
    std::string name;
    uint32_t base = 0;
    uint32_t size = 0;
    [[nodiscard]] bool contains(uint32_t a) const noexcept { return a >= base && a < base + size; }
};

class RemoteProcess {
public:
    bool attach(const std::wstring& exe_name) {
        HandleGuard snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
        if (!snap.valid()) return false;
        PROCESSENTRY32W pe{}; pe.dwSize = sizeof(pe);
        if (!Process32FirstW(snap.get(), &pe)) return false;
        DWORD target = 0;
        do {
            if (_wcsicmp(pe.szExeFile, exe_name.c_str()) == 0) { target = pe.th32ProcessID; break; }
        } while (Process32NextW(snap.get(), &pe));
        if (!target) return false;
        pid_ = target;
        proc_.reset(OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid_));
        return proc_.valid();
    }

    [[nodiscard]] DWORD pid() const noexcept { return pid_; }

    [[nodiscard]] std::optional<ModuleInfo> find_module(const std::wstring& mod_name) const {
        HandleGuard snap(CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid_));
        if (!snap.valid()) return std::nullopt;
        MODULEENTRY32W me{}; me.dwSize = sizeof(me);
        if (!Module32FirstW(snap.get(), &me)) return std::nullopt;
        do {
            if (_wcsicmp(me.szModule, mod_name.c_str()) == 0) {
                ModuleInfo info;
                info.name.assign(mod_name.begin(), mod_name.end());
                info.base = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(me.modBaseAddr));
                info.size = static_cast<uint32_t>(me.modBaseSize);
                return info;
            }
        } while (Module32NextW(snap.get(), &me));
        return std::nullopt;
    }

    template <typename T>
    [[nodiscard]] bool read(uint32_t addr, T& out) const noexcept {
        if (!addr) return false;
        SIZE_T n = 0;
        return ReadProcessMemory(proc_.get(), reinterpret_cast<LPCVOID>(static_cast<uintptr_t>(addr)),
                                 &out, sizeof(T), &n) && n == sizeof(T);
    }

    [[nodiscard]] bool read_bytes(uint32_t addr, void* buf, size_t len) const noexcept {
        if (!addr || !len) return false;
        SIZE_T n = 0;
        return ReadProcessMemory(proc_.get(), reinterpret_cast<LPCVOID>(static_cast<uintptr_t>(addr)),
                                 buf, len, &n) && n == len;
    }

    [[nodiscard]] std::optional<std::string> read_cstring(uint32_t addr, size_t max_len = 128) const {
        if (!addr) return std::nullopt;
        std::string buf(max_len, '\0');
        SIZE_T n = 0;
        if (!ReadProcessMemory(proc_.get(), reinterpret_cast<LPCVOID>(static_cast<uintptr_t>(addr)),
                               buf.data(), max_len, &n)) {
            std::string res;
            for (size_t i = 0; i < max_len; ++i) {
                char c = 0;
                if (!read(addr + static_cast<uint32_t>(i), c)) return std::nullopt;
                if (c == '\0') return res;
                res.push_back(c);
            }
            return res;
        }
        size_t pos = buf.find('\0');
        if (pos == std::string::npos) return std::nullopt;
        buf.resize(pos);
        return buf;
    }

private:
    DWORD pid_ = 0;
    HandleGuard proc_;
};

bool is_ascii(const std::string& s, size_t min_len = 2) noexcept {
    if (s.size() < min_len || s.size() > 120) return false;
    for (unsigned char c : s) {
        if (c < 0x20 || c > 0x7E) return false;
    }
    return true;
}

std::string sanitize_ident(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char c : raw) out.push_back((std::isalnum(c) || c == '_') ? static_cast<char>(c) : '_');
    if (!out.empty() && std::isdigit(static_cast<unsigned char>(out.front()))) out.insert(out.begin(), '_');
    return out;
}

std::optional<uint32_t> find_export(const RemoteProcess& p, const ModuleInfo& m, const std::string& name) {
    IMAGE_DOS_HEADER dos{};
    if (!p.read(m.base, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE) return std::nullopt;
    IMAGE_NT_HEADERS32 nt{};
    if (!p.read(m.base + static_cast<uint32_t>(dos.e_lfanew), nt) || nt.Signature != IMAGE_NT_SIGNATURE) return std::nullopt;
    const auto& dir = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!dir.VirtualAddress) return std::nullopt;
    IMAGE_EXPORT_DIRECTORY exp{};
    if (!p.read(m.base + dir.VirtualAddress, exp)) return std::nullopt;
    for (DWORD i = 0; i < exp.NumberOfNames; ++i) {
        uint32_t nrva = 0;
        if (!p.read(m.base + exp.AddressOfNames + i * 4, nrva)) continue;
        auto s = p.read_cstring(m.base + nrva, 128);
        if (!s || *s != name) continue;
        uint16_t ord = 0;
        uint32_t frva = 0;
        if (!p.read(m.base + exp.AddressOfNameOrdinals + i * 2, ord)) return std::nullopt;
        if (!p.read(m.base + exp.AddressOfFunctions + ord * 4, frva)) return std::nullopt;
        return m.base + frva;
    }
    return std::nullopt;
}

struct DiscoveredInterface { std::string name; uint32_t create_fn = 0; uint32_t singleton = 0; };

uint32_t resolve_singleton(const RemoteProcess& p, const ModuleInfo& m, uint32_t create_fn) {
    uint8_t c[32]{};
    if (!p.read_bytes(create_fn, c, sizeof(c))) return 0;
    for (size_t i = 0; i + 5 <= sizeof(c); ++i) {
        if (c[i] == 0xB8) {
            uint32_t imm = 0;
            std::memcpy(&imm, &c[i + 1], 4);
            if (m.contains(imm)) {
                uint32_t vt = 0;
                if (p.read(imm, vt) && m.contains(vt)) return imm;
            }
        }
    }
    return 0;
}

std::vector<DiscoveredInterface> discover_interfaces(const RemoteProcess& p, const ModuleInfo& m) {
    auto ci = find_export(p, m, "CreateInterface");
    if (!ci) return {};
    std::vector<uint32_t> wins{*ci};
    uint8_t code[96]{};
    if (p.read_bytes(*ci, code, sizeof(code))) {
        for (size_t i = 0; i + 5 <= sizeof(code); ++i) {
            if (code[i] == 0xE9 || code[i] == 0xE8) {
                int32_t rel = 0;
                std::memcpy(&rel, &code[i + 1], 4);
                uint32_t t = *ci + static_cast<uint32_t>(i) + 5 + static_cast<uint32_t>(rel);
                if (m.contains(t)) wins.push_back(t);
            }
        }
    }
    for (uint32_t w : wins) {
        uint8_t buf[96]{};
        if (!p.read_bytes(w, buf, sizeof(buf))) continue;
        for (size_t i = 0; i + 4 <= sizeof(buf); ++i) {
            uint32_t imm = 0;
            std::memcpy(&imm, &buf[i], 4);
            if (!m.contains(imm)) continue;
            uint32_t head = 0;
            if (!p.read(imm, head) || !m.contains(head)) continue;
            std::vector<DiscoveredInterface> out;
            std::unordered_set<uint32_t> vis;
            uint32_t cur = head;
            bool ok = true;
            for (int k = 0; k < 256 && cur; ++k) {
                if (!m.contains(cur) || !vis.insert(cur).second) { ok = false; break; }
                InterfaceReg32 reg{};
                if (!p.read(cur, reg) || !m.contains(reg.m_CreateFn) || !m.contains(reg.m_pName)) { ok = false; break; }
                auto nm = p.read_cstring(reg.m_pName, 96);
                if (!nm || !is_ascii(*nm, 3)) { ok = false; break; }
                out.push_back({*nm, reg.m_CreateFn, resolve_singleton(p, m, reg.m_CreateFn)});
                cur = reg.m_pNext;
            }
            if (ok && out.size() >= 2) return out;
        }
    }
    return {};
}

uint32_t find_by_prefix(const std::vector<DiscoveredInterface>& list, const std::string& prefix) {
    for (const auto& i : list) {
        if (i.name.rfind(prefix, 0) == 0 && i.singleton) return i.singleton;
    }
    return 0;
}

bool validate_cc_head(const RemoteProcess& p, const ModuleInfo& m, uint32_t head) {
    if (!m.contains(head)) return false;
    ClientClass32 cc{};
    if (!p.read(head, cc) || !m.contains(cc.m_pNetworkName) || !m.contains(cc.m_pRecvTable)) return false;
    auto nn = p.read_cstring(cc.m_pNetworkName, 64);
    RecvTable32 rt{};
    if (!nn || !is_ascii(*nn, 3) || !p.read(cc.m_pRecvTable, rt) || !m.contains(rt.m_pNetTableName)) return false;
    auto dt = p.read_cstring(rt.m_pNetTableName, 64);
    return dt && dt->rfind("DT_", 0) == 0;
}

uint32_t find_client_class_head(const RemoteProcess& p, const ModuleInfo& m, uint32_t hl_client, int& out_vidx) {
    uint32_t vt = 0;
    if (!p.read(hl_client, vt) || !m.contains(vt)) return 0;
    for (int idx = 4; idx <= 15; ++idx) {
        uint32_t fn = 0;
        if (!p.read(vt + idx * 4, fn) || !m.contains(fn)) continue;
        uint8_t c[32]{};
        if (!p.read_bytes(fn, c, sizeof(c))) continue;
        for (size_t i = 0; i + 5 <= sizeof(c); ++i) {
            uint32_t ptr = 0;
            if (c[i] == 0xA1) std::memcpy(&ptr, &c[i + 1], 4);
            else if (i + 6 <= sizeof(c) && c[i] == 0x8B && c[i + 1] == 0x05) std::memcpy(&ptr, &c[i + 2], 4);
            else continue;
            if (m.contains(ptr)) {
                uint32_t head = 0;
                if (p.read(ptr, head) && validate_cc_head(p, m, head)) {
                    out_vidx = idx;
                    return head;
                }
            }
        }
    }
    return 0;
}

struct NetVarEntry { std::string prop_name, type_name; int32_t offset = 0; };

void collect_recv_table(const RemoteProcess& p, const ModuleInfo& m, uint32_t table_addr,
                        int32_t base_off, std::vector<NetVarEntry>& out, int depth = 0) {
    if (depth > 16 || !m.contains(table_addr)) return;
    RecvTable32 rt{};
    if (!p.read(table_addr, rt) || rt.m_nProps <= 0 || rt.m_nProps > 4096 || !m.contains(rt.m_pProps)) return;
    for (int32_t i = 0; i < rt.m_nProps; ++i) {
        RecvProp32 prop{};
        if (!p.read(rt.m_pProps + static_cast<uint32_t>(i) * sizeof(RecvProp32), prop)) continue;
        auto vn = p.read_cstring(prop.m_pVarName, 96);
        if (!vn || vn->empty() || std::isdigit(static_cast<unsigned char>(vn->front()))) continue;
        int32_t full = base_off + prop.m_Offset;
        if (prop.m_RecvType == DPT_DataTable && m.contains(prop.m_pDataTable)) {
            if (*vn != "baseclass") {
                // Check if child table is an indexed array (e.g. m_iAmmo, m_hMyWeapons -> "000", "001"...)
                RecvTable32 child_rt{};
                RecvProp32 first_child{};
                if (p.read(prop.m_pDataTable, child_rt) && child_rt.m_nProps > 0 &&
                    m.contains(child_rt.m_pProps) && p.read(child_rt.m_pProps, first_child)) {
                    auto cn = p.read_cstring(first_child.m_pVarName, 32);
                    if (cn && !cn->empty() && std::isdigit(static_cast<unsigned char>(cn->front()))) {
                        out.push_back({*vn, "ArrayTable", full});
                        continue;
                    }
                }
            }
            collect_recv_table(p, m, prop.m_pDataTable, full, out, depth + 1);
        } else if (*vn != "baseclass") {
            out.push_back({*vn, prop_type_name(prop.m_RecvType), full});
        }
    }
}

struct DynamicSdkInfo {
    uint32_t client_base = 0;
    uint32_t engine_base = 0;
    uint32_t vclient = 0;
    uint32_t entity_list_iface = 0;
    uint32_t ent_ptr_array = 0;         // CEntInfo m_EntPtrArray[4096] (stride 0x10)
    uint32_t highest_ent_index_off = 0; // relative to entity_list_iface
    uint32_t max_entities_off = 0;      // relative to entity_list_iface
    uint32_t global_vars_ptr = 0;       // client.dll!gpGlobals (addr holding CGlobalVarsBase*)

    uint32_t vengine = 0;
    uint32_t client_state_slot0_ptr = 0; // engine.dll addr holding base pointer (CClientState = *(ptr) + 8)
    uint32_t client_state_add_off = 8;
    uint32_t cs_signon_state_off = 0;    // +0x68
    uint32_t cs_player_slot_off = 0;     // +0xD8
    uint32_t cs_max_clients_off = 0;     // +0x1058
    uint32_t cs_viewangles_off = 0;      // +0x4AA4

    uint32_t engine_renderer_ptr = 0;    // engine.dll addr holding CRender*
    uint32_t r_viewstack_elems_off = 0;  // +0xDC
    uint32_t r_viewstack_size_off = 0;   // +0xE8
    uint32_t r_viewstack_stride = 0;     // 0x194
    int32_t  r_viewstack_tail_off = 0;   // -0x44
    uint32_t r_fallback_matrix_off = 0;  // +0x9C

    uint32_t ent_dormant_off = 0;        // 0xDD
    uint32_t ent_index_off = 0;          // 0x58
    uint32_t ent_bone_matrix_off = 0;    // 0x6C0 (m_nForceBone + 0x1C)
    uint32_t ent_studio_hdr_off = 0;     // 0x934 (CStudioHdr*)
};

void reverse_entity_list(const RemoteProcess& p, const ModuleInfo& cli, DynamicSdkInfo& sdk) {
    uint32_t vt = 0;
    if (!p.read(sdk.entity_list_iface, vt) || !cli.contains(vt)) return;

    // vt[3] = GetClientEntity(int entnum): add eax, disp32; add eax, eax; mov ecx, [ecx+eax*8]
    uint32_t fn3 = 0;
    if (p.read(vt + 3 * 4, fn3) && cli.contains(fn3)) {
        uint8_t b[48]{};
        if (p.read_bytes(fn3, b, sizeof(b))) {
            for (size_t i = 0; i + 5 <= sizeof(b); ++i) {
                if (b[i] == 0x05) { // add eax, imm32
                    int32_t bias = 0;
                    std::memcpy(&bias, &b[i + 1], 4);
                    if (bias < 0 && bias > -0x4000) {
                        sdk.ent_ptr_array = static_cast<uint32_t>(static_cast<int32_t>(sdk.entity_list_iface) + bias * 16);
                        break;
                    }
                }
            }
        }
    }

    // vt[6] = GetHighestEntityIndex: mov eax, [ecx + disp8/32]; ret
    uint32_t fn6 = 0;
    if (p.read(vt + 6 * 4, fn6) && cli.contains(fn6)) {
        uint8_t b[8]{};
        if (p.read_bytes(fn6, b, sizeof(b)) && b[0] == 0x8B && b[1] == 0x41 && b[3] == 0xC3) {
            sdk.highest_ent_index_off = b[2];
        }
    }
    // vt[8] = GetMaxEntities: mov eax, [ecx + disp8/32]; ret
    uint32_t fn8 = 0;
    if (p.read(vt + 8 * 4, fn8) && cli.contains(fn8)) {
        uint8_t b[8]{};
        if (p.read_bytes(fn8, b, sizeof(b)) && b[0] == 0x8B && b[1] == 0x41 && b[3] == 0xC3) {
            sdk.max_entities_off = b[2];
        }
    }
}

void reverse_global_vars(const RemoteProcess& p, const ModuleInfo& cli, DynamicSdkInfo& sdk) {
    uint32_t vt = 0;
    if (!p.read(sdk.vclient, vt) || !cli.contains(vt)) return;
    uint32_t fn0 = 0; // Init(..., CGlobalVarsBase* pGlobals)
    if (!p.read(vt + 0, fn0) || !cli.contains(fn0)) return;
    uint8_t b[64]{};
    if (!p.read_bytes(fn0, b, sizeof(b))) return;
    for (size_t i = 0; i + 5 <= sizeof(b); ++i) {
        if (b[i] == 0xA3) { // mov [gpGlobals], eax
            uint32_t addr = 0;
            std::memcpy(&addr, &b[i + 1], 4);
            if (cli.contains(addr)) { sdk.global_vars_ptr = addr; break; }
        }
    }
}

void reverse_engine_client(const RemoteProcess& p, const ModuleInfo& eng, DynamicSdkInfo& sdk) {
    uint32_t vt = 0;
    if (!p.read(sdk.vengine, vt) || !eng.contains(vt)) return;

    // vt[12] = GetLocalPlayer: 6A FF E8 <GetBaseLocalClient> 8B 80 <m_nPlayerSlot>
    uint32_t fn12 = 0;
    if (p.read(vt + 12 * 4, fn12) && eng.contains(fn12)) {
        uint8_t b[32]{};
        if (p.read_bytes(fn12, b, sizeof(b))) {
            for (size_t i = 0; i + 11 <= sizeof(b); ++i) {
                if (b[i] == 0xE8) {
                    int32_t rel = 0;
                    std::memcpy(&rel, &b[i + 1], 4);
                    uint32_t get_base = fn12 + static_cast<uint32_t>(i) + 5 + static_cast<uint32_t>(rel);
                    if (eng.contains(get_base)) {
                        uint8_t gb[48]{};
                        if (p.read_bytes(get_base, gb, sizeof(gb))) {
                            for (size_t j = 0; j + 7 <= sizeof(gb); ++j) {
                                // mov eax, [eax*4 + slot0_ptr] -> 8B 04 85 <addr32>
                                if (gb[j] == 0x8B && gb[j + 1] == 0x04 && gb[j + 2] == 0x85) {
                                    std::memcpy(&sdk.client_state_slot0_ptr, &gb[j + 3], 4);
                                    if (j + 9 < sizeof(gb) && gb[j + 7] == 0x83 && gb[j + 8] == 0xC0) {
                                        sdk.client_state_add_off = gb[j + 9];
                                    }
                                    break;
                                }
                            }
                        }
                    }
                    if (b[i + 5] == 0x8B && b[i + 6] == 0x80) {
                        std::memcpy(&sdk.cs_player_slot_off, &b[i + 7], 4);
                    }
                    break;
                }
            }
        }
    }

    // vt[19] = GetViewAngles: ... d9 80 <viewangles_off>
    uint32_t fn19 = 0;
    if (p.read(vt + 19 * 4, fn19) && eng.contains(fn19)) {
        uint8_t b[32]{};
        if (p.read_bytes(fn19, b, sizeof(b))) {
            for (size_t i = 0; i + 6 <= sizeof(b); ++i) {
                if (b[i] == 0xD9 && b[i + 1] == 0x80) {
                    std::memcpy(&sdk.cs_viewangles_off, &b[i + 2], 4);
                    break;
                }
            }
        }
    }

    // vt[21] = GetMaxClients: e8 ... 8b 80 <max_clients_off>
    uint32_t fn21 = 0;
    if (p.read(vt + 21 * 4, fn21) && eng.contains(fn21)) {
        uint8_t b[16]{};
        if (p.read_bytes(fn21, b, sizeof(b))) {
            for (size_t i = 0; i + 6 <= sizeof(b); ++i) {
                if (b[i] == 0x8B && b[i + 1] == 0x80) {
                    std::memcpy(&sdk.cs_max_clients_off, &b[i + 2], 4);
                    break;
                }
            }
        }
    }

    // vt[26] = IsInGame: e8 ... 33 c9 83 78 <signon_off> 06
    uint32_t fn26 = 0;
    if (p.read(vt + 26 * 4, fn26) && eng.contains(fn26)) {
        uint8_t b[16]{};
        if (p.read_bytes(fn26, b, sizeof(b))) {
            for (size_t i = 0; i + 4 <= sizeof(b); ++i) {
                if (b[i] == 0x83 && b[i + 1] == 0x78 && b[i + 3] == 0x06) {
                    sdk.cs_signon_state_off = b[i + 2];
                    break;
                }
            }
        }
    }

    // vt[37] = WorldToScreenMatrix: mov ecx, [g_EngineRenderer]; mov eax, [ecx]; mov edx, [eax+0x34]; jmp edx
    uint32_t fn37 = 0;
    if (p.read(vt + 37 * 4, fn37) && eng.contains(fn37)) {
        uint8_t b[16]{};
        if (p.read_bytes(fn37, b, sizeof(b)) && b[0] == 0x8B && b[1] == 0x0D) {
            uint32_t ptr = 0;
            std::memcpy(&ptr, &b[2], 4);
            if (eng.contains(ptr)) {
                sdk.engine_renderer_ptr = ptr;
                uint32_t renderer = 0, rvt = 0, w2s_fn = 0;
                if (p.read(ptr, renderer) && renderer && p.read(renderer, rvt) &&
                    p.read(rvt + 13 * 4, w2s_fn) && eng.contains(w2s_fn)) {
                    uint8_t rb[48]{};
                    if (p.read_bytes(w2s_fn, rb, sizeof(rb))) {
                        // cmp [ecx + size_off], 1
                        if (rb[0] == 0x83 && rb[1] == 0xB9) {
                            std::memcpy(&sdk.r_viewstack_size_off, &rb[2], 4);
                        }
                        // mov ecx, [ecx + elems_off] (8B 89 <off32>)
                        for (size_t i = 0; i + 6 <= sizeof(rb); ++i) {
                            if (rb[i] == 0x8B && rb[i + 1] == 0x89) {
                                std::memcpy(&sdk.r_viewstack_elems_off, &rb[i + 2], 4);
                            } else if (rb[i] == 0x69 && rb[i + 1] == 0xC0) {
                                std::memcpy(&sdk.r_viewstack_stride, &rb[i + 2], 4);
                            } else if (rb[i] == 0x8D && rb[i + 1] == 0x44 && rb[i + 2] == 0x08) {
                                sdk.r_viewstack_tail_off = static_cast<int8_t>(rb[i + 3]);
                            } else if (rb[i] == 0x8D && rb[i + 1] == 0x81) {
                                std::memcpy(&sdk.r_fallback_matrix_off, &rb[i + 2], 4);
                            }
                        }
                    }
                }
            }
        }
    }
}

void reverse_terror_player_non_netvars(const RemoteProcess& p, const ModuleInfo& cli,
                                       uint32_t terror_create_fn, int32_t n_force_bone, DynamicSdkInfo& sdk) {
    uint8_t c[64]{};
    if (!p.read_bytes(terror_create_fn, c, sizeof(c))) return;
    for (size_t i = 0; i + 5 <= sizeof(c); ++i) {
        if (c[i] != 0xE8) continue;
        int32_t rel = 0;
        std::memcpy(&rel, &c[i + 1], 4);
        uint32_t ctor = terror_create_fn + static_cast<uint32_t>(i) + 5 + static_cast<uint32_t>(rel);
        if (!cli.contains(ctor)) continue;
        uint8_t cb[80]{};
        if (!p.read_bytes(ctor, cb, sizeof(cb))) continue;
        uint32_t ren_vt = 0, net_vt = 0;
        for (size_t j = 0; j + 7 <= sizeof(cb); ++j) {
            if (cb[j] == 0xC7 && cb[j + 1] == 0x46 && cb[j + 2] == 0x04) {
                std::memcpy(&ren_vt, &cb[j + 3], 4);
            } else if (cb[j] == 0xC7 && cb[j + 1] == 0x46 && cb[j + 2] == 0x08) {
                std::memcpy(&net_vt, &cb[j + 3], 4);
            }
        }
        if (cli.contains(net_vt)) {
            uint32_t fn_dormant = 0, fn_idx = 0;
            if (p.read(net_vt + 7 * 4, fn_dormant) && cli.contains(fn_dormant)) {
                uint8_t db[16]{};
                if (p.read_bytes(fn_dormant, db, sizeof(db))) {
                    // 83 79 50 FF 74 07 8A 81 <off32>
                    if (db[6] == 0x8A && db[7] == 0x81) {
                        uint32_t off = 0;
                        std::memcpy(&off, &db[8], 4);
                        sdk.ent_dormant_off = off + 8;
                    }
                }
            }
            if (p.read(net_vt + 8 * 4, fn_idx) && cli.contains(fn_idx)) {
                uint8_t ib[8]{};
                if (p.read_bytes(fn_idx, ib, sizeof(ib)) && ib[0] == 0x8B && ib[1] == 0x41 && ib[3] == 0xC3) {
                    sdk.ent_index_off = static_cast<uint32_t>(ib[2]) + 8;
                }
            }
        }
        if (cli.contains(ren_vt) && n_force_bone > 0) {
            uint32_t fn_sb = 0;
            if (p.read(ren_vt + 13 * 4, fn_sb) && cli.contains(fn_sb)) {
                std::vector<uint8_t> sb(2048);
                if (p.read_bytes(fn_sb, sb.data(), sb.size())) {
                    // Verify m_pBones read (mov reg, [esi + (m_nForceBone + 0x18)])
                    const int32_t expected_ren_off = n_force_bone + 0x18;
                    for (size_t j = 0; j + 6 <= sb.size(); ++j) {
                        if (sb[j] == 0x8B && (sb[j + 1] & 0xC7) == 0x86) {
                            int32_t d = 0;
                            std::memcpy(&d, &sb[j + 2], 4);
                            if (d == expected_ren_off) {
                                sdk.ent_bone_matrix_off = static_cast<uint32_t>(d + 4);
                                break;
                            }
                        }
                    }
                }
            }
            // Also extract m_pStudioHdr from IClientRenderable::vt[14]: cmp dword ptr [esi + disp32], 0
            uint32_t fn_14 = 0;
            if (p.read(ren_vt + 14 * 4, fn_14) && cli.contains(fn_14)) {
                uint8_t b14[32]{};
                if (p.read_bytes(fn_14, b14, sizeof(b14))) {
                    for (size_t j = 0; j + 7 <= sizeof(b14); ++j) {
                        if (b14[j] == 0x83 && b14[j + 1] == 0xBE && b14[j + 6] == 0x00) {
                            uint32_t d = 0;
                            std::memcpy(&d, &b14[j + 2], 4);
                            sdk.ent_studio_hdr_off = d + 4;
                            break;
                        }
                    }
                }
            }
        }
        if (sdk.ent_dormant_off && sdk.ent_bone_matrix_off && sdk.ent_studio_hdr_off) break;
    }
}

}  // namespace

int main() {
    std::cout << "=== Left 4 Dead 2 Full SDK & Offset Scanner ===\n";

    RemoteProcess proc;
    if (!proc.attach(L"left4dead2.exe")) {
        std::cerr << "[-] Could not open left4dead2.exe. Launch L4D2 (-insecure -console) first.\n";
        return 1;
    }
    std::cout << "[+] Attached to left4dead2.exe (PID: " << proc.pid() << ")\n";

    auto cli = proc.find_module(L"client.dll");
    auto eng = proc.find_module(L"engine.dll");
    auto vst = proc.find_module(L"vstdlib.dll");
    if (!cli || !eng) {
        std::cerr << "[-] client.dll or engine.dll not loaded.\n";
        return 1;
    }

    auto cli_ifaces = discover_interfaces(proc, *cli);
    auto eng_ifaces = discover_interfaces(proc, *eng);
    std::vector<DiscoveredInterface> vst_ifaces;
    if (vst) vst_ifaces = discover_interfaces(proc, *vst);

    std::cout << "[+] Interfaces discovered: client.dll=" << cli_ifaces.size()
              << ", engine.dll=" << eng_ifaces.size()
              << ", vstdlib.dll=" << vst_ifaces.size() << "\n";

    DynamicSdkInfo sdk{};
    sdk.client_base = cli->base;
    sdk.engine_base = eng->base;
    sdk.vclient = find_by_prefix(cli_ifaces, "VClient0");
    sdk.entity_list_iface = find_by_prefix(cli_ifaces, "VClientEntityList0");
    sdk.vengine = find_by_prefix(eng_ifaces, "VEngineClient0");

    if (!sdk.vclient || !sdk.entity_list_iface || !sdk.vengine) {
        std::cerr << "[-] Missing critical interfaces.\n";
        return 1;
    }

    reverse_entity_list(proc, *cli, sdk);
    reverse_global_vars(proc, *cli, sdk);
    reverse_engine_client(proc, *eng, sdk);

    int gac_idx = -1;
    uint32_t cc_head = find_client_class_head(proc, *cli, sdk.vclient, gac_idx);
    if (!cc_head) {
        std::cerr << "[-] Failed to locate ClientClass list.\n";
        return 1;
    }

    struct ClassDump { std::string net_name, dt_name; int32_t id = 0; std::vector<NetVarEntry> props; };
    std::vector<ClassDump> classes;
    std::unordered_set<uint32_t> vis_cc;
    uint32_t terror_create_fn = 0;
    int32_t force_bone_off = 0;
    size_t total_props = 0;

    for (uint32_t cur = cc_head; cur && cli->contains(cur) && vis_cc.insert(cur).second;) {
        ClientClass32 cc{};
        if (!proc.read(cur, cc)) break;
        auto nn = proc.read_cstring(cc.m_pNetworkName, 64);
        RecvTable32 rt{};
        std::optional<std::string> dt;
        if (cli->contains(cc.m_pRecvTable) && proc.read(cc.m_pRecvTable, rt)) {
            dt = proc.read_cstring(rt.m_pNetTableName, 64);
        }
        if (nn && dt) {
            ClassDump cd{*nn, *dt, cc.m_ClassID, {}};
            collect_recv_table(proc, *cli, cc.m_pRecvTable, 0, cd.props);
            if (*nn == "CTerrorPlayer") {
                terror_create_fn = cc.m_pCreateFn;
                for (const auto& pr : cd.props) {
                    if (pr.prop_name == "m_nForceBone") { force_bone_off = pr.offset; break; }
                }
            }
            total_props += cd.props.size();
            classes.push_back(std::move(cd));
        }
        cur = cc.m_pNext;
    }

    if (terror_create_fn) {
        reverse_terror_player_non_netvars(proc, *cli, terror_create_fn, force_bone_off, sdk);
    }

    const std::filesystem::path out_dir = std::filesystem::current_path();

    // 1. Write comprehensive SDK report
    {
        std::ofstream rep(out_dir / "l4d2_sdk_report.txt");
        auto write_ifaces = [&](const char* mod_title, uint32_t base, const auto& list) {
            rep << "=== " << mod_title << " (base=0x" << std::hex << base << std::dec << ", " << list.size() << " interfaces) ===\n";
            for (const auto& it : list) {
                rep << "  " << std::left << std::setw(40) << it.name
                    << " CreateFn=0x" << std::hex << it.create_fn
                    << " Singleton=0x" << it.singleton
                    << " (RVA=0x" << (it.singleton ? it.singleton - base : 0) << ")" << std::dec << "\n";
            }
            rep << "\n";
        };
        write_ifaces("client.dll", cli->base, cli_ifaces);
        write_ifaces("engine.dll", eng->base, eng_ifaces);
        if (vst) write_ifaces("vstdlib.dll", vst->base, vst_ifaces);

        rep << "=== Dynamic Offsets & RVAs Summary ===\n";
        rep << std::hex;
        rep << "  dwEntityList_Iface   = client.dll + 0x" << (sdk.entity_list_iface - cli->base) << "\n";
        rep << "  dwEntPtrArray        = client.dll + 0x" << (sdk.ent_ptr_array ? sdk.ent_ptr_array - cli->base : 0) << "\n";
        rep << "  dwGlobalVarsPtr      = client.dll + 0x" << (sdk.global_vars_ptr ? sdk.global_vars_ptr - cli->base : 0) << "\n";
        rep << "  dwClientStateSlot0   = engine.dll + 0x" << (sdk.client_state_slot0_ptr ? sdk.client_state_slot0_ptr - eng->base : 0)
            << " (add +0x" << sdk.client_state_add_off << ")\n";
        rep << "  dwEngineRendererPtr  = engine.dll + 0x" << (sdk.engine_renderer_ptr ? sdk.engine_renderer_ptr - eng->base : 0) << "\n";
        rep << "  CEnt_m_bDormant      = 0x" << sdk.ent_dormant_off << "\n";
        rep << "  CEnt_m_iIndex        = 0x" << sdk.ent_index_off << "\n";
        rep << "  CEnt_m_dwBoneMatrix  = 0x" << sdk.ent_bone_matrix_off << "\n";
        rep << "  CEnt_m_pStudioHdr    = 0x" << sdk.ent_studio_hdr_off << "\n";
        rep << std::dec;
    }

    // 2. Write clean C++ header: l4d2_sdk_offsets.hpp (RVAs + engine offsets + all NetVars)
    {
        std::ofstream hpp(out_dir / "l4d2_sdk_offsets.hpp");
        hpp << "#pragma once\n#include <cstdint>\n\n// Auto-generated by l4d2_sdk_dumper.cpp from live left4dead2.exe\n"
            << "namespace l4d2 {\n\nnamespace rvas {\n" << std::hex
            << "    // Relative to client.dll base\n"
            << "    inline constexpr std::uint32_t dwVClient              = 0x" << (sdk.vclient - cli->base) << ";\n"
            << "    inline constexpr std::uint32_t dwEntityListIface      = 0x" << (sdk.entity_list_iface - cli->base) << ";\n"
            << "    inline constexpr std::uint32_t dwEntPtrArray          = 0x" << (sdk.ent_ptr_array ? sdk.ent_ptr_array - cli->base : 0) << ";\n"
            << "    inline constexpr std::uint32_t dwGlobalVarsPtr        = 0x" << (sdk.global_vars_ptr ? sdk.global_vars_ptr - cli->base : 0) << ";\n\n"
            << "    // Relative to engine.dll base\n"
            << "    inline constexpr std::uint32_t dwVEngineClient        = 0x" << (sdk.vengine - eng->base) << ";\n"
            << "    inline constexpr std::uint32_t dwClientStateSlot0Ptr  = 0x" << (sdk.client_state_slot0_ptr ? sdk.client_state_slot0_ptr - eng->base : 0) << ";\n"
            << "    inline constexpr std::uint32_t dwEngineRendererPtr    = 0x" << (sdk.engine_renderer_ptr ? sdk.engine_renderer_ptr - eng->base : 0) << ";\n"
            << "} // namespace rvas\n\nnamespace engine_offsets {\n"
            << "    inline constexpr std::uint32_t CEntInfo_Stride        = 0x10;\n"
            << "    inline constexpr std::uint32_t EntityList_HighestIdx  = 0x" << sdk.highest_ent_index_off << ";\n"
            << "    inline constexpr std::uint32_t EntityList_MaxEnts     = 0x" << sdk.max_entities_off << ";\n\n"
            << "    inline constexpr std::uint32_t ClientState_Add        = 0x" << sdk.client_state_add_off << ";\n"
            << "    inline constexpr std::uint32_t ClientState_Signon     = 0x" << sdk.cs_signon_state_off << ";\n"
            << "    inline constexpr std::uint32_t ClientState_PlayerSlot = 0x" << sdk.cs_player_slot_off << ";\n"
            << "    inline constexpr std::uint32_t ClientState_MaxClients = 0x" << sdk.cs_max_clients_off << ";\n"
            << "    inline constexpr std::uint32_t ClientState_ViewAngles = 0x" << sdk.cs_viewangles_off << ";\n\n"
            << "    inline constexpr std::uint32_t Renderer_StackElems    = 0x" << sdk.r_viewstack_elems_off << ";\n"
            << "    inline constexpr std::uint32_t Renderer_StackSize     = 0x" << sdk.r_viewstack_size_off << ";\n"
            << "    inline constexpr std::uint32_t Renderer_StackStride   = 0x" << sdk.r_viewstack_stride << ";\n"
            << "    inline constexpr std::int32_t  Renderer_StackTailOff  = -0x" << (-sdk.r_viewstack_tail_off) << ";\n"
            << "    inline constexpr std::uint32_t Renderer_FallbackMat   = 0x" << sdk.r_fallback_matrix_off << ";\n\n"
            << "    inline constexpr std::uint32_t Entity_m_iIndex        = 0x" << sdk.ent_index_off << ";\n"
            << "    inline constexpr std::uint32_t Entity_m_bDormant      = 0x" << sdk.ent_dormant_off << ";\n"
            << "    inline constexpr std::uint32_t Entity_m_dwBoneMatrix  = 0x" << sdk.ent_bone_matrix_off << ";\n"
            << "    inline constexpr std::uint32_t Entity_m_pStudioHdr    = 0x" << sdk.ent_studio_hdr_off << ";\n"
            << "} // namespace engine_offsets\n\nnamespace netvars {\n\n" << std::dec;

        for (const auto& c : classes) {
            hpp << "namespace " << sanitize_ident(c.net_name) << " {\n";
            std::unordered_set<std::string> emitted;
            std::unordered_set<std::string> seen_exact;
            for (const auto& pr : c.props) {
                std::string id = sanitize_ident(pr.prop_name);
                const std::string exact_key = id + ":" + std::to_string(pr.offset);
                if (!seen_exact.insert(exact_key).second) {
                    continue; // Same property name & exact same offset (e.g. Vector vs Vector2D split)
                }
                if (!emitted.insert(id).second) {
                    std::ostringstream ss;
                    ss << id << "_0x" << std::hex << pr.offset;
                    id = ss.str();
                    while (!emitted.insert(id).second) {
                        id += "_dup";
                    }
                }
                hpp << "    inline constexpr std::uintptr_t " << id
                    << " = 0x" << std::hex << pr.offset << std::dec
                    << "; // " << pr.type_name << "\n";
            }
            hpp << "} // namespace " << sanitize_ident(c.net_name) << "\n\n";
        }
        hpp << "} // namespace netvars\n} // namespace l4d2\n";
    }

    std::cout << std::hex
              << "[+] GetAllClasses() vtable[" << std::dec << gac_idx << "], "
              << classes.size() << " ClientClasses, " << total_props << " NetVars\n" << std::hex
              << "[+] dwEntPtrArray        = client.dll + 0x" << (sdk.ent_ptr_array - cli->base) << "\n"
              << "[+] dwGlobalVarsPtr      = client.dll + 0x" << (sdk.global_vars_ptr - cli->base) << "\n"
              << "[+] dwClientStateSlot0   = engine.dll + 0x" << (sdk.client_state_slot0_ptr - eng->base)
              << " (+0x" << sdk.client_state_add_off << "), Signon=+0x" << sdk.cs_signon_state_off
              << ", PlayerSlot=+0x" << sdk.cs_player_slot_off
              << ", ViewAngles=+0x" << sdk.cs_viewangles_off << "\n"
              << "[+] dwEngineRendererPtr  = engine.dll + 0x" << (sdk.engine_renderer_ptr - eng->base)
              << " (StackElems=+0x" << sdk.r_viewstack_elems_off
              << ", Size=+0x" << sdk.r_viewstack_size_off
              << ", Stride=0x" << sdk.r_viewstack_stride
              << ", Tail=-0x" << (-sdk.r_viewstack_tail_off) << ")\n"
              << "[+] Entity Non-NetVars   : m_iIndex=0x" << sdk.ent_index_off
              << ", m_bDormant=0x" << sdk.ent_dormant_off
              << ", m_dwBoneMatrix=0x" << sdk.ent_bone_matrix_off
              << ", m_pStudioHdr=0x" << sdk.ent_studio_hdr_off << "\n" << std::dec
              << "[+] Saved l4d2_sdk_report.txt and l4d2_sdk_offsets.hpp\n";
    return 0;
}
