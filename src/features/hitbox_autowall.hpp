#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "../core/types.hpp"

namespace suite::hitbox {

struct ShotEval {
    bool can_hit = false;
    bool penetrated = false;
    bool blocked_by_teammate = false;
    int pen_count = 0;
    float damage_scale = 1.0f;
};

struct HitboxCandidate {
    Vec3 point{};
    Vec3 center{};
    float approx_radius = 6.0f;
    int hitgroup = 0;
    int priority = 0; // 0 = Head, 1 = Chest, 2 = Stomach/Generic, 3 = Limbs
    bool is_multipoint = false;
};

struct WeaponPenProfile {
    int max_pen_count = 1;
    float max_wall_thickness = 12.0f;
    bool can_pierce_commons = true;
    bool can_pierce_thin_walls = false;
};

[[nodiscard]] WeaponPenProfile get_weapon_pen_profile(const std::string& wcls) noexcept;

// Rebuilds fresh 360° bones via SetupBones (or falls back to m_dwBoneMatrix)
[[nodiscard]] bool build_target_bones(uintptr_t ent, const Vec3& origin, float sim_time,
                                      bool force_setup_bones, Matrix3x4 out_bones[128],
                                      int& out_bone_count) noexcept;

// Extracts true mstudiobbox_t centers + scaled multipoints ordered by hitbox_mode
void collect_hitbox_points(uintptr_t ent, const Vec3& origin, const Vec3& eye_pos,
                           const Matrix3x4 bones[128], int bone_count,
                           int hitbox_mode, bool is_boss_body,
                           bool enable_multipoint, float mp_scale,
                           std::vector<HitboxCandidate>& out_points,
                           bool record_debug_boxes = false) noexcept;

// Evaluates shot visibility, L4D2 penetration (commons/thin cover), and Anti-Friendly-Fire
[[nodiscard]] ShotEval evaluate_shot(uintptr_t lp, uintptr_t target_ent,
                                     const Vec3& eye_pos, const Vec3& target_pt,
                                     const WeaponPenProfile& pen,
                                     bool check_visibility, bool autowall_enabled, bool anti_ff) noexcept;

}  // namespace suite::hitbox
