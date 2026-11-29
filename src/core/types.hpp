#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace suite {

[[nodiscard]] inline bool is_plausible_ptr(uintptr_t address) noexcept {
    // A large-address-aware x86 process can map user pages above 2 GiB.
    static const auto limits = [] {
        SYSTEM_INFO info{};
        GetSystemInfo(&info);
        return info;
    }();
    return address >= reinterpret_cast<uintptr_t>(limits.lpMinimumApplicationAddress) &&
           address <= reinterpret_cast<uintptr_t>(limits.lpMaximumApplicationAddress);
}

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kUnitsPerMeter = 52.49f;

inline constexpr int32_t kInAttack = (1 << 0);
inline constexpr int32_t kInJump = (1 << 1);
inline constexpr int32_t kInDuck = (1 << 2);
inline constexpr int32_t kInUse = (1 << 5);
inline constexpr int32_t kInAttack2 = (1 << 11);
inline constexpr int32_t kInReload = (1 << 13);

inline constexpr int32_t kFlOnGround = (1 << 0);
inline constexpr int32_t kFlDucking = (1 << 1);
inline constexpr uint8_t kMoveTypeNoclip = 8;
inline constexpr uint8_t kMoveTypeLadder = 9;
inline constexpr uint8_t kMoveTypeObserver = 10;

inline constexpr uint32_t kMaskPlayerSolid = 0x201400Bu;
inline constexpr uint32_t kMaskShot = 0x46004003u;
inline constexpr uint32_t kMaskShotHull = 0x600400Bu;
inline constexpr uint32_t kContentsSolid = 0x1u;
inline constexpr uint32_t kContentsWindow = 0x2u;
inline constexpr uint32_t kContentsGrate = 0x8u;
inline constexpr uint32_t kContentsHitbox = 0x40000000u;

inline constexpr uint32_t kBoneUsedByHitbox = 0x00000100u;
inline constexpr uint32_t kEntityM_MoveType = 0x144;

enum ClientFrameStage_t : int32_t {
    FRAME_UNDEFINED = -1,
    FRAME_START = 0,
    FRAME_NET_UPDATE_START = 1,
    FRAME_NET_UPDATE_POSTDATAUPDATE_START = 2,
    FRAME_NET_UPDATE_POSTDATAUPDATE_END = 3,
    FRAME_NET_UPDATE_END = 4,
    FRAME_RENDER_START = 5,
    FRAME_RENDER_END = 6,
};

struct Vec2 {
    float x = 0.0f, y = 0.0f;
};

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;

    [[nodiscard]] constexpr Vec3 operator+(const Vec3& o) const noexcept { return {x + o.x, y + o.y, z + o.z}; }
    [[nodiscard]] constexpr Vec3 operator-(const Vec3& o) const noexcept { return {x - o.x, y - o.y, z - o.z}; }
    [[nodiscard]] constexpr Vec3 operator*(float s) const noexcept { return {x * s, y * s, z * s}; }

    [[nodiscard]] float dot(const Vec3& o) const noexcept { return x * o.x + y * o.y + z * o.z; }
    [[nodiscard]] float length_sq() const noexcept { return x * x + y * y + z * z; }
    [[nodiscard]] float length() const noexcept { return std::sqrt(length_sq()); }
    [[nodiscard]] float length_2d() const noexcept { return std::hypot(x, y); }

    [[nodiscard]] Vec3 normalized() const noexcept {
        const float len = length();
        if (len < 1e-6f) return {};
        return {x / len, y / len, z / len};
    }

    [[nodiscard]] float dist_to(const Vec3& o) const noexcept {
        const float dx = x - o.x, dy = y - o.y, dz = z - o.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }

    [[nodiscard]] float dist_sq(const Vec3& o) const noexcept {
        const float dx = x - o.x, dy = y - o.y, dz = z - o.z;
        return dx * dx + dy * dy + dz * dz;
    }

    [[nodiscard]] bool is_finite() const noexcept {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
    }
};

struct alignas(16) VecAligned {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
};

struct Matrix4x4 {
    float m[4][4]{};
};

struct Matrix3x4 {
    float m[3][4]{};
};

[[nodiscard]] inline Vec3 vector_transform(const Vec3& in, const Matrix3x4& mat) noexcept {
    return {
        in.x * mat.m[0][0] + in.y * mat.m[0][1] + in.z * mat.m[0][2] + mat.m[0][3],
        in.x * mat.m[1][0] + in.y * mat.m[1][1] + in.z * mat.m[1][2] + mat.m[1][3],
        in.x * mat.m[2][0] + in.y * mat.m[2][1] + in.z * mat.m[2][2] + mat.m[2][3],
    };
}

// Verified live from L4D2 client.dll CInput::CreateMove (sizeof == 0x58)
struct CUserCmd {
    uint32_t vptr;
    int32_t  command_number;
    int32_t  tick_count;
    Vec3     viewangles;
    float    forwardmove;
    float    sidemove;
    float    upmove;
    int32_t  buttons;
    uint8_t  impulse;
    uint8_t  pad1[3];
    int32_t  weaponselect;
    int32_t  weaponsubtype;
    int32_t  random_seed;
    int16_t  mousedx;
    int16_t  mousedy;
    bool     hasbeenpredicted;
    uint8_t  pad2[3];
    float    extra[6];
};
static_assert(sizeof(CUserCmd) == 0x58, "L4D2 CUserCmd size must be 0x58");

// Verified from ClientModeShared::OverrideView (client.dll slot 19)
struct CViewSetup32 {
    int32_t x;
    int32_t x_old;
    int32_t y;
    int32_t y_old;
    int32_t width;
    int32_t width_old;
    int32_t height;
    int32_t height_old;
    bool    ortho;
    uint8_t pad0[3];
    float   ortho_left;
    float   ortho_top;
    float   ortho_right;
    float   ortho_bottom;
    float   fov;
    float   fov_viewmodel;
    Vec3    origin;
    Vec3    angles;
    float   znear;
    float   zfar;
    float   znear_viewmodel;
    float   zfar_viewmodel;
};

#pragma pack(push, 4)
struct CEntInfo32 {
    uint32_t m_pEntity;
    int32_t  m_SerialNumber;
    uint32_t m_pPrev;
    uint32_t m_pNext;
};

struct CGlobalVarsBase32 {
    float   realtime;
    int32_t framecount;
    float   absoluteframetime;
    float   curtime;
    float   frametime;
    int32_t maxClients;
    int32_t tickcount;
    float   interval_per_tick;
};

// Verified live from client.dll (0x10030c4b: hitboxsetindex at +0xB0)
struct StudioHdr32 {
    int32_t id;
    int32_t version;
    int32_t checksum;
    char    name[64];
    int32_t length;
    float   eyeposition[3];
    float   illumposition[3];
    float   hull_min[3];
    float   hull_max[3];
    float   view_bbmin[3];
    float   view_bbmax[3];
    int32_t flags;
    int32_t numbones;
    int32_t boneindex;
    int32_t numbonecontrollers;
    int32_t bonecontrollerindex;
    int32_t numhitboxsets;
    int32_t hitboxsetindex;
};
static_assert(offsetof(StudioHdr32, numhitboxsets) == 0xAC, "StudioHdr32::numhitboxsets offset mismatch");
static_assert(offsetof(StudioHdr32, hitboxsetindex) == 0xB0, "StudioHdr32::hitboxsetindex offset mismatch");

struct MStudioHitboxSet32 {
    int32_t sznameindex;
    int32_t numhitboxes;
    int32_t hitboxindex;
};
static_assert(sizeof(MStudioHitboxSet32) == 12, "MStudioHitboxSet32 size mismatch");

struct MStudioBBox32 {
    int32_t bone;
    int32_t group;
    Vec3    bbmin;
    Vec3    bbmax;
    int32_t szhitboxnameindex;
    int32_t unused[8];
};
static_assert(sizeof(MStudioBBox32) == 68, "MStudioBBox32 size mismatch");

struct MStudioBone32 {
    int32_t sznameindex;
    int32_t parent;
    int32_t bonecontroller[6];
    float   pos[3];
    float   quat[4];
    float   rot[3];
    float   posscale[3];
    float   rotscale[3];
    float   poseToBone[3][4];
    float   qAlignment[4];
    int32_t flags;
    int32_t proctype;
    int32_t procindex;
    int32_t physicsbone;
    int32_t surfacepropidx;
    int32_t contents;
    int32_t unused[8];
};
#pragma pack(pop)
static_assert(sizeof(MStudioBone32) == 216, "MStudioBone32 size mismatch");

struct Ray_t {
    VecAligned       m_Start;
    VecAligned       m_Delta;
    VecAligned       m_StartOffset;
    VecAligned       m_Extents;
    const Matrix3x4* m_pWorldAxisTransform = nullptr;
    bool             m_IsRay = false;
    bool             m_IsSwept = false;
    uint8_t          pad[2]{};

    void init_hull(const Vec3& start, const Vec3& end, const Vec3& mins, const Vec3& maxs) noexcept {
        m_pWorldAxisTransform = nullptr;
        m_Delta = {end.x - start.x, end.y - start.y, end.z - start.z, 0.0f};
        const float len_sq = m_Delta.x * m_Delta.x + m_Delta.y * m_Delta.y + m_Delta.z * m_Delta.z;
        m_IsSwept = (len_sq > 1e-6f);
        m_Extents = {
            (maxs.x - mins.x) * 0.5f,
            (maxs.y - mins.y) * 0.5f,
            (maxs.z - mins.z) * 0.5f,
            0.0f
        };
        m_IsRay = (m_Extents.x * m_Extents.x + m_Extents.y * m_Extents.y + m_Extents.z * m_Extents.z) < 1e-6f;
        m_StartOffset = {
            (mins.x + maxs.x) * 0.5f,
            (mins.y + maxs.y) * 0.5f,
            (mins.z + maxs.z) * 0.5f,
            0.0f
        };
        m_Start = {
            start.x + m_StartOffset.x,
            start.y + m_StartOffset.y,
            start.z + m_StartOffset.z,
            0.0f
        };
        m_StartOffset.x = -m_StartOffset.x;
        m_StartOffset.y = -m_StartOffset.y;
        m_StartOffset.z = -m_StartOffset.z;
    }

    void init_ray(const Vec3& start, const Vec3& end) noexcept {
        init_hull(start, end, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f});
    }
};
static_assert(offsetof(Ray_t, m_pWorldAxisTransform) == 0x40, "Ray_t::m_pWorldAxisTransform offset mismatch");
static_assert(offsetof(Ray_t, m_IsRay) == 0x44, "Ray_t::m_IsRay offset mismatch");

// Verified byte-exact against live L4D2 CGameTrace dumps (sizeof == 0x54):
// +0x00 startpos, +0x0C endpos, +0x18 plane.normal, +0x24 plane.dist, +0x28 plane.type/signbits
// +0x2C fraction, +0x30 contents, +0x34 dispFlags(u16), +0x36 allsolid, +0x37 startsolid
// +0x38 fractionleftsolid, +0x3C surface.name(ptr), +0x40 surfaceProps(i16)+flags(u16)
// +0x44 hitgroup, +0x48 physicsbone(i16), +0x4C m_pEnt, +0x50 hitbox
struct alignas(16) SimpleTraceResult {
    uint8_t raw[128]{};

    [[nodiscard]] Vec3 endpos() const noexcept {
        Vec3 v{};
        std::memcpy(&v, raw + 0x0C, sizeof(v));
        return v;
    }
    [[nodiscard]] Vec3 plane_normal() const noexcept {
        Vec3 v{};
        std::memcpy(&v, raw + 0x18, sizeof(v));
        return v;
    }
    [[nodiscard]] float fraction() const noexcept {
        float f = 1.0f;
        std::memcpy(&f, raw + 0x2C, sizeof(f));
        return f;
    }
    [[nodiscard]] int32_t contents() const noexcept {
        int32_t c = 0;
        std::memcpy(&c, raw + 0x30, sizeof(c));
        return c;
    }
    [[nodiscard]] bool all_solid() const noexcept { return raw[0x36] != 0; }
    [[nodiscard]] bool start_solid() const noexcept { return raw[0x37] != 0; }
    [[nodiscard]] int32_t hitgroup() const noexcept {
        int32_t h = 0;
        std::memcpy(&h, raw + 0x44, sizeof(h));
        return h;
    }
    [[nodiscard]] uintptr_t hit_entity() const noexcept {
        uintptr_t e = 0;
        std::memcpy(&e, raw + 0x4C, sizeof(e));
        return e;
    }
    [[nodiscard]] int32_t hitbox() const noexcept {
        int32_t h = 0;
        std::memcpy(&h, raw + 0x50, sizeof(h));
        return h;
    }
    [[nodiscard]] const char* surface_name() const noexcept {
        uintptr_t p = 0;
        std::memcpy(&p, raw + 0x3C, sizeof(p));
        return (p >= 0x100000u && is_plausible_ptr(p)) ? reinterpret_cast<const char*>(p) : "";
    }
};

class LocalSkipFilter {
public:
    explicit LocalSkipFilter(void* skip) noexcept : skip_ent_(skip) {}
    virtual bool ShouldHitEntity(void* pEntity, int /*contentsMask*/) {
        return pEntity != skip_ent_;
    }
    virtual int GetTraceType() const {
        return 0;
    }
private:
    void* skip_ent_ = nullptr;
};

class MultiSkipFilter {
public:
    void add(void* ent) noexcept {
        if (ent && count_ < kMax) list_[count_++] = ent;
    }
    virtual bool ShouldHitEntity(void* pEntity, int /*contentsMask*/) {
        for (int i = 0; i < count_; ++i) {
            if (pEntity == list_[i]) return false;
        }
        return true;
    }
    virtual int GetTraceType() const { return 0; }
private:
    static constexpr int kMax = 16;
    void* list_[kMax]{};
    int count_ = 0;
};

[[nodiscard]] inline float deg2rad(float deg) noexcept { return deg * (kPi / 180.0f); }
[[nodiscard]] inline float rad2deg(float rad) noexcept { return rad * (180.0f / kPi); }

[[nodiscard]] inline float normalize_rad(float a) noexcept {
    while (a > kPi) a -= 2.0f * kPi;
    while (a < -kPi) a += 2.0f * kPi;
    return a;
}

[[nodiscard]] inline float normalize_deg(float a) noexcept {
    if (!std::isfinite(a)) return 0.0f;
    a = std::fmod(a, 360.0f);
    if (a > 180.0f) a -= 360.0f;
    if (a < -180.0f) a += 360.0f;
    return a;
}

[[nodiscard]] inline Vec3 clamp_angles(Vec3 a) noexcept {
    a.x = std::clamp(normalize_deg(a.x), -89.0f, 89.0f);
    a.y = normalize_deg(a.y);
    a.z = 0.0f;
    return a;
}

inline void angle_vectors(const Vec3& ang, Vec3& fwd, Vec3& right, Vec3& up) noexcept {
    const float sp = std::sin(deg2rad(ang.x));
    const float cp = std::cos(deg2rad(ang.x));
    const float sy = std::sin(deg2rad(ang.y));
    const float cy = std::cos(deg2rad(ang.y));
    const float sr = std::sin(deg2rad(ang.z));
    const float cr = std::cos(deg2rad(ang.z));

    fwd   = {cp * cy, cp * sy, -sp};
    right = {-sr * sp * cy + cr * sy, -sr * sp * sy - cr * cy, -sr * cp};
    up    = {cr * sp * cy + sr * sy,  cr * sp * sy - sr * cy,  cr * cp};
}

[[nodiscard]] inline Vec3 vector_angles(const Vec3& dir) noexcept {
    Vec3 ang{};
    const float hyp = std::hypot(dir.x, dir.y);
    if (hyp < 1e-6f && std::fabs(dir.z) < 1e-6f) return ang;
    ang.x = std::atan2(-dir.z, hyp) * (180.0f / kPi);
    ang.y = std::atan2(dir.y, dir.x) * (180.0f / kPi);
    ang.z = 0.0f;
    return ang;
}

[[nodiscard]] inline float angle_fov(const Vec3& view_ang, const Vec3& target_ang) noexcept {
    Vec3 vf{}, vr{}, vu{}, tf{}, tr{}, tu{};
    angle_vectors(view_ang, vf, vr, vu);
    angle_vectors(target_ang, tf, tr, tu);
    const float dot = std::clamp(vf.dot(tf), -1.0f, 1.0f);
    return std::acos(dot) * (180.0f / kPi);
}

template <typename T>
[[nodiscard]] inline T read_mem(uintptr_t addr) noexcept {
    return *reinterpret_cast<const T*>(addr);
}

template <typename T>
inline void write_mem(uintptr_t addr, const T& val) noexcept {
    *reinterpret_cast<T*>(addr) = val;
}

}  // namespace suite
