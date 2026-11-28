#include "spread.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../core/sdk.hpp"

namespace suite::spread {
namespace {

constexpr int32_t kIA = 16807;
constexpr int32_t kIM = 2147483647;
constexpr int32_t kIQ = 127773;
constexpr int32_t kIR = 2836;
constexpr int32_t kNDiv = 1 + (kIM - 1) / 32;
constexpr float kAM = 1.0f / static_cast<float>(kIM);
constexpr float kRNMX = 1.0f - 1.2e-7f;

uint32_t crc32_update(uint32_t crc, const uint8_t* data, size_t len) noexcept {
    static constexpr uint32_t kPoly = 0xEDB88320u;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc & 1u) ? ((crc >> 1) ^ kPoly) : (crc >> 1);
        }
    }
    return crc;
}

}  // namespace

void UniformRandomStream::set_seed(int32_t seed) noexcept {
    idum_ = (seed < 0) ? seed : -seed;
    iy_ = 0;
}

int32_t UniformRandomStream::generate_random_number() noexcept {
    if (idum_ <= 0 || !iy_) {
        if (-idum_ < 1) {
            idum_ = 1;
        } else {
            idum_ = -idum_;
        }
        for (int j = kNTab + 7; j >= 0; --j) {
            const int32_t k = idum_ / kIQ;
            idum_ = kIA * (idum_ - k * kIQ) - kIR * k;
            if (idum_ < 0) idum_ += kIM;
            if (j < kNTab) iv_[j] = idum_;
        }
        iy_ = iv_[0];
    }
    const int32_t k = idum_ / kIQ;
    idum_ = kIA * (idum_ - k * kIQ) - kIR * k;
    if (idum_ < 0) idum_ += kIM;
    const int j = iy_ / kNDiv;
    iy_ = iv_[j];
    iv_[j] = idum_;
    return iy_;
}

float UniformRandomStream::random_float(float low, float high) noexcept {
    float fl = kAM * static_cast<float>(generate_random_number());
    if (fl > kRNMX) fl = kRNMX;
    return fl * (high - low) + low;
}

uint32_t md5_pseudo_random(uint32_t seq) noexcept {
    static constexpr uint32_t kK[64] = {
        0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu, 0xf57c0fafu, 0x4787c62au, 0xa8304613u, 0xfd469501u,
        0x698098d8u, 0x8b44f7afu, 0xffff5bb1u, 0x895cd7beu, 0x6b901122u, 0xfd987193u, 0xa679438eu, 0x49b40821u,
        0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau, 0xd62f105du, 0x02441453u, 0xd8a1e681u, 0xe7d3fbc8u,
        0x21e1cde6u, 0xc33707d6u, 0xf4d50d87u, 0x455a14edu, 0xa9e3e905u, 0xfcefa3f8u, 0x676f02d9u, 0x8d2a4c8au,
        0xfffa3942u, 0x8771f681u, 0x6d9d6122u, 0xfde5380cu, 0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u,
        0x289b7ec6u, 0xeaa127fau, 0xd4ef3085u, 0x04881d05u, 0xd9d4d039u, 0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u,
        0xf4292244u, 0x432aff97u, 0xab9423a7u, 0xfc93a039u, 0x655b59c3u, 0x8f0ccc92u, 0xffeff47du, 0x85845dd1u,
        0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u, 0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u
    };
    static constexpr uint32_t kS[64] = {
        7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
        5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20,
        4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
        6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21
    };

    uint32_t m[16]{};
    m[0] = seq;
    m[1] = 0x80u;
    m[14] = 32u;

    uint32_t a = 0x67452301u, b = 0xefcdab89u, c = 0x98badcfeu, d = 0x10325476u;
    for (int i = 0; i < 64; ++i) {
        uint32_t f = 0, g = 0;
        if (i < 16) {
            f = (b & c) | ((~b) & d);
            g = static_cast<uint32_t>(i);
        } else if (i < 32) {
            f = (d & b) | ((~d) & c);
            g = static_cast<uint32_t>((5 * i + 1) & 15);
        } else if (i < 48) {
            f = b ^ c ^ d;
            g = static_cast<uint32_t>((3 * i + 5) & 15);
        } else {
            f = c ^ (b | (~d));
            g = static_cast<uint32_t>((7 * i) & 15);
        }
        const uint32_t tmp = d;
        d = c;
        c = b;
        const uint32_t x = a + f + kK[i] + m[g];
        b = b + ((x << kS[i]) | (x >> (32 - kS[i])));
        a = tmp;
    }
    // Verified live from L4D2 client.dll 0x103de6d6: mov eax, [ebp-0x66] == *(uint32_t*)(digest + 6)
    const uint32_t w1 = b + 0xefcdab89u;
    const uint32_t w2 = c + 0x98badcfeu;
    return (w1 >> 16) | (w2 << 16);
}

uint32_t seed_file_line_hash(uint32_t pred_seed, const char* shared_name, int32_t additional_seed) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    crc = crc32_update(crc, reinterpret_cast<const uint8_t*>(&pred_seed), sizeof(pred_seed));
    crc = crc32_update(crc, reinterpret_cast<const uint8_t*>(&additional_seed), sizeof(additional_seed));
    crc = crc32_update(crc, reinterpret_cast<const uint8_t*>(shared_name), std::strlen(shared_name));
    return ~crc;
}

float shared_random_float(uint32_t pred_seed, const char* shared_name,
                          float low, float high, int32_t additional_seed) noexcept {
    UniformRandomStream rng;
    rng.set_seed(static_cast<int32_t>(seed_file_line_hash(pred_seed, shared_name, additional_seed)));
    return rng.random_float(low, high);
}

WeaponBallistics query_weapon_ballistics(uintptr_t weapon, float override_spread) noexcept {
    WeaponBallistics wb{};
    if (!is_plausible_ptr(weapon)) return wb;

    wb.spread_deg = (override_spread >= 0.0f)
        ? override_spread
        : read_mem<float>(weapon + l4d2_ext::kWeaponSpreadOffset);
    if (!std::isfinite(wb.spread_deg) || wb.spread_deg < 0.0f || wb.spread_deg > 45.0f) {
        wb.spread_deg = 0.0f;
    }

    if (g_sdk.get_wpn_data) {
        void* info_ptr = g_sdk.get_wpn_data(reinterpret_cast<void*>(weapon));
        const uintptr_t info = reinterpret_cast<uintptr_t>(info_ptr);
        if (is_plausible_ptr(info)) {
            const float rng = read_mem<float>(info + l4d2_ext::kWpnInfoRange);
            if (std::isfinite(rng) && rng > 100.0f && rng < 16384.0f) {
                wb.range = rng;
            }
            const int32_t bullets = read_mem<int32_t>(info + l4d2_ext::kWpnInfoBullets);
            if (bullets >= 1 && bullets <= 32) {
                wb.pellets = bullets;
            }
            const float sp = read_mem<float>(info + l4d2_ext::kWpnInfoScatterPitch);
            const float sy = read_mem<float>(info + l4d2_ext::kWpnInfoScatterYaw);
            if (std::isfinite(sp) && sp >= 0.0f && sp <= 30.0f) wb.scatter_pitch = sp;
            if (std::isfinite(sy) && sy >= 0.0f && sy <= 30.0f) wb.scatter_yaw = sy;
        }
    }
    return wb;
}

Vec3 compensate_single_shot(uint32_t pred_seed, float spread_deg,
                            const Vec3& desired_angles, const Vec3& punch,
                            bool remove_spread, bool remove_recoil) noexcept {
    Vec3 out = desired_angles;
    if (remove_spread && spread_deg > 1e-4f && spread_deg <= 45.0f) {
        const float delta_pitch = shared_random_float(
            pred_seed, "CTerrorGun::FireBullet HorizSpread", -spread_deg, spread_deg, 0);
        const float delta_yaw = shared_random_float(
            pred_seed, "CTerrorGun::FireBullet VertSpread", -spread_deg, spread_deg, 0);
        out.x -= delta_pitch;
        out.y -= delta_yaw;
    }
    if (remove_recoil) {
        out.x -= punch.x;
        out.y -= punch.y;
    }
    return clamp_angles(out);
}

Vec3 compensate_shotgun_cluster(uint32_t pred_seed, const WeaponBallistics& wpn,
                                const Vec3& desired_angles, const Vec3& punch,
                                float target_angular_radius_deg,
                                bool remove_spread, bool remove_recoil) noexcept {
    if (wpn.pellets <= 1 || wpn.scatter_yaw <= 1e-4f) {
        return compensate_single_shot(pred_seed, wpn.spread_deg, desired_angles, punch, remove_spread, remove_recoil);
    }

    // Simulate all deterministic shotgun pellets relative to base fire angle (client.dll 0x102f6020..0x102f60f5)
    struct PelletOff { float dp; float dy; };
    PelletOff offs[32]{};
    const int n = std::clamp(static_cast<int>(wpn.pellets), 1, 32);
    offs[0] = {0.0f, 0.0f}; // Pellet 0 has zero scatter

    const float ratio = (wpn.scatter_pitch > 0.0f && wpn.scatter_yaw > 0.0f)
        ? (wpn.scatter_pitch / wpn.scatter_yaw)
        : 1.0f;

    float sum_p = 0.0f, sum_y = 0.0f;
    for (int k = 1; k < n; ++k) {
        // Verified live from client.dll (0x102f62b3) & server.dll (0x103c7845):
        // FX_FireBullets passes iSeed=0, incremented before each pellet -> additionalSeed = k + 1
        const int32_t seed_i = k + 1;
        const float r = shared_random_float(
            pred_seed, "CTerrorPlayer::FireBullet Spread", -wpn.scatter_yaw, wpn.scatter_yaw, seed_i);
        const float dir_deg = shared_random_float(
            pred_seed, "CTerrorPlayer::FireBullet SpreadDir", 0.0f, 180.0f, seed_i) * 2.0f;
        const float dir_rad = dir_deg * (kPi / 180.0f);
        offs[k].dp = std::sin(dir_rad) * r * ratio;
        offs[k].dy = std::cos(dir_rad) * r;
        sum_p += offs[k].dp;
        sum_y += offs[k].dy;
    }

    // Evaluate candidate shifts: pellet-0 center, full cluster centroid, and each pellet center
    const float rad = std::max(0.6f, target_angular_radius_deg);
    const float rad_sq = rad * rad;

    PelletOff best_shift{sum_p / static_cast<float>(n), sum_y / static_cast<float>(n)};
    int best_hits = -1;
    float best_err = 1e9f;

    auto eval_candidate = [&](float sp, float sy) {
        int hits = 0;
        float err = 0.0f;
        for (int k = 0; k < n; ++k) {
            const float ep = offs[k].dp - sp;
            const float ey = offs[k].dy - sy;
            const float d2 = ep * ep + ey * ey;
            if (d2 <= rad_sq) ++hits;
            err += d2;
        }
        if (hits > best_hits || (hits == best_hits && err < best_err)) {
            best_hits = hits;
            best_err = err;
            best_shift = {sp, sy};
        }
    };

    eval_candidate(0.0f, 0.0f);
    eval_candidate(sum_p / static_cast<float>(n), sum_y / static_cast<float>(n));
    for (int k = 1; k < n; ++k) {
        eval_candidate(offs[k].dp, offs[k].dy);
    }

    const Vec3 shifted_desired = clamp_angles({
        desired_angles.x - best_shift.dp,
        desired_angles.y - best_shift.dy,
        0.0f
    });
    return compensate_single_shot(pred_seed, wpn.spread_deg, shifted_desired, punch, remove_spread, remove_recoil);
}

}  // namespace suite::spread
