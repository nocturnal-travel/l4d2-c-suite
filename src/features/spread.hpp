#pragma once
#include <cstdint>

#include "../core/types.hpp"

namespace suite::spread {

// Exact side-effect-free replica of Valve vstdlib CUniformRandomStream (Park-Miller Lehmer)
class UniformRandomStream {
public:
    void set_seed(int32_t seed) noexcept;
    [[nodiscard]] float random_float(float low, float high) noexcept;

private:
    static constexpr int kNTab = 32;
    int32_t idum_ = 0;
    int32_t iy_ = 0;
    int32_t iv_[kNTab]{};

    [[nodiscard]] int32_t generate_random_number() noexcept;
};

[[nodiscard]] uint32_t md5_pseudo_random(uint32_t seq) noexcept;
[[nodiscard]] uint32_t seed_file_line_hash(uint32_t pred_seed, const char* shared_name, int32_t additional_seed = 0) noexcept;
[[nodiscard]] float shared_random_float(uint32_t pred_seed, const char* shared_name,
                                        float low, float high, int32_t additional_seed = 0) noexcept;

struct WeaponBallistics {
    float spread_deg = 0.0f;
    float range = 3000.0f;
    int32_t pellets = 1;
    float scatter_pitch = 0.0f;
    float scatter_yaw = 0.0f;
};

// Reads verified CCSWeaponInfo (+0x9D0 range, +0x9D8 pellets, +0xC2C/+0xC30 scatter) & m_fSpread
[[nodiscard]] WeaponBallistics query_weapon_ballistics(uintptr_t weapon, float override_spread = -1.0f) noexcept;

// Exact inverse of L4D2 CTerrorGun::FireBullet (client.dll 0x1030c6eb..0x1030c828 & server.dll 0x103e985f..0x103e9993)
[[nodiscard]] Vec3 compensate_single_shot(uint32_t pred_seed, float spread_deg,
                                          const Vec3& desired_angles, const Vec3& punch,
                                          bool remove_spread, bool remove_recoil) noexcept;

// Multi-pellet shotgun cluster optimization using exact CTerrorPlayer::FireBullet scatter equations
[[nodiscard]] Vec3 compensate_shotgun_cluster(uint32_t pred_seed, const WeaponBallistics& wpn,
                                              const Vec3& desired_angles, const Vec3& punch,
                                              float target_angular_radius_deg,
                                              bool remove_spread, bool remove_recoil) noexcept;

}  // namespace suite::spread
