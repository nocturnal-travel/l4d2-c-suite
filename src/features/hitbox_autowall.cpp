#include "hitbox_autowall.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../../l4d2_sdk_offsets.hpp"
#include "../core/config.hpp"
#include "../core/sdk.hpp"

namespace suite::hitbox {
namespace {

bool is_survivor_teammate(uintptr_t ent, uintptr_t lp) noexcept {
    if (!is_plausible_ptr(ent) || ent == lp) return false;
    const std::string& cls = g_sdk.resolve_class_name(ent);
    if (cls != "CTerrorPlayer" && cls != "SurvivorBot") return false;
    if (read_mem<uint8_t>(ent + l4d2::netvars::CTerrorPlayer::m_lifeState) != 0) return false;
    return read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_iTeamNum) == 2;
}

bool is_pierceable_entity(uintptr_t ent) noexcept {
    if (!is_plausible_ptr(ent)) return false;
    const std::string& cls = g_sdk.resolve_class_name(ent);
    return cls == "Infected" || cls == "CBreakable" || cls == "CBreakableProp" ||
           cls == "CBreakableSurface" || cls == "CBasePropDoor" || cls == "CPhysicsProp" ||
           cls == "CDynamicProp" || cls == "CFuncReflectiveGlass";
}

bool is_thin_surface_name(const char* name) noexcept {
    if (!name || !name[0]) return false;
    auto has_ci = [&](const char* sub) {
        const size_t slen = std::strlen(sub);
        for (const char* p = name; *p; ++p) {
            size_t i = 0;
            while (i < slen && p[i] &&
                   ((p[i] >= 'A' && p[i] <= 'Z' ? p[i] + 32 : p[i]) == sub[i])) {
                ++i;
            }
            if (i == slen) return true;
        }
        return false;
    };
    return has_ci("wood") || has_ci("glass") || has_ci("grate") || has_ci("fence") ||
           has_ci("chainlink") || has_ci("plaster") || has_ci("sheetrock") ||
           has_ci("cardboard") || has_ci("foliage") || has_ci("plastic") || has_ci("door");
}

}  // namespace

WeaponPenProfile get_weapon_pen_profile(const std::string& wcls) noexcept {
    if (wcls == "CSniperRifle" || wcls == "CSniper_Military" || wcls == "CSniper_Scout" ||
        wcls == "CSniper_AWP" || wcls == "CBaseSniperRifle" || wcls == "CMagnumPistol") {
        return {4, 34.0f, true, true};
    }
    if (wcls == "CAssaultRifle" || wcls == "CRifle_AK47" || wcls == "CRifle_Desert" ||
        wcls == "CRifle_SG552" || wcls == "CRifle_M60" || wcls == "CBaseRifle") {
        return {3, 22.0f, true, true};
    }
    if (wcls == "CSubMachinegun" || wcls == "CSMG_Silenced" || wcls == "CSMG_MP5" || wcls == "CPistol") {
        return {2, 12.0f, true, true};
    }
    // Shotguns pierce commons well at close range
    return {2, 8.0f, true, false};
}

bool build_target_bones(uintptr_t ent, const Vec3& origin, float sim_time,
                        bool force_setup_bones, Matrix3x4 out_bones[128],
                        int& out_bone_count) noexcept {
    out_bone_count = 0;
    const uintptr_t cstudio = read_mem<uintptr_t>(ent + l4d2::engine_offsets::Entity_m_pStudioHdr);
    if (!is_plausible_ptr(cstudio)) return false;
    const uintptr_t hdr_ptr = read_mem<uintptr_t>(cstudio);
    if (!is_plausible_ptr(hdr_ptr)) return false;
    const auto* hdr = reinterpret_cast<const StudioHdr32*>(hdr_ptr);
    if (hdr->id != 0x54534449 || hdr->numbones <= 0 || hdr->numbones > 256) return false;
    const int n_bones = std::min(hdr->numbones, 128);

    if (force_setup_bones) {
        const float t = (sim_time > 0.0f) ? sim_time : g_sdk.get_curtime();
        if (g_sdk.setup_entity_bones(ent, out_bones, n_bones, t)) {
            const Vec3 root{out_bones[0].m[0][3], out_bones[0].m[1][3], out_bones[0].m[2][3]};
            if (root.is_finite() && root.dist_sq(origin) < 160.0f * 160.0f) {
                out_bone_count = n_bones;
                return true;
            }
        }
    }

    // Fallback to live cached m_dwBoneMatrix
    const uintptr_t bone_ptr = read_mem<uintptr_t>(ent + l4d2::engine_offsets::Entity_m_dwBoneMatrix);
    if (!is_plausible_ptr(bone_ptr)) return false;
    std::memcpy(out_bones, reinterpret_cast<const void*>(bone_ptr), sizeof(Matrix3x4) * static_cast<size_t>(n_bones));
    out_bone_count = n_bones;
    return true;
}

void collect_hitbox_points(uintptr_t ent, const Vec3& origin, const Vec3& eye_pos,
                           const Matrix3x4 bones[128], int bone_count,
                           int hitbox_mode, bool is_boss_body,
                           bool enable_multipoint, float mp_scale,
                           std::vector<HitboxCandidate>& out_points,
                           bool record_debug_boxes) noexcept {
    out_points.clear();
    if (record_debug_boxes) g_cfg.stats.debug_hb_count = 0;

    const uintptr_t cstudio = read_mem<uintptr_t>(ent + l4d2::engine_offsets::Entity_m_pStudioHdr);
    if (!is_plausible_ptr(cstudio)) return;
    const uintptr_t hdr_ptr = read_mem<uintptr_t>(cstudio);
    if (!is_plausible_ptr(hdr_ptr)) return;
    const auto* hdr = reinterpret_cast<const StudioHdr32*>(hdr_ptr);
    if (hdr->id != 0x54534449 || hdr->numhitboxsets <= 0 || hdr->hitboxsetindex <= 0) return;

    int set_idx = read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_nHitboxSet);
    if (set_idx < 0 || set_idx >= hdr->numhitboxsets) set_idx = 0;

    const auto* hb_set = reinterpret_cast<const MStudioHitboxSet32*>(
        hdr_ptr + static_cast<uint32_t>(hdr->hitboxsetindex) + static_cast<uint32_t>(set_idx) * sizeof(MStudioHitboxSet32));
    if (hb_set->numhitboxes <= 0 || hb_set->numhitboxes > 64 || hb_set->hitboxindex <= 0) return;

    const auto* boxes = reinterpret_cast<const MStudioBBox32*>(
        reinterpret_cast<uintptr_t>(hb_set) + static_cast<uint32_t>(hb_set->hitboxindex));

    // Also identify head/chest bone names as fallback when all hitboxes have hitgroup == 0 (e.g. Infected/Witch/Tank)
    int named_head_bone = -1;
    int named_chest_bone = -1;
    if (hdr->numbones > 0 && hdr->numbones <= 256 && hdr->boneindex > 0) {
        const auto* mbones = reinterpret_cast<const MStudioBone32*>(hdr_ptr + static_cast<uint32_t>(hdr->boneindex));
        for (int i = 0; i < hdr->numbones; ++i) {
            if (mbones[i].sznameindex <= 0 || mbones[i].sznameindex > 0x1000000) continue;
            const uintptr_t baddr = reinterpret_cast<uintptr_t>(&mbones[i]);
            const char* bname = reinterpret_cast<const char*>(static_cast<intptr_t>(baddr) + mbones[i].sznameindex);
            if (named_head_bone < 0 && (std::strstr(bname, "Head") || std::strstr(bname, "head"))) {
                named_head_bone = i;
            }
            if (named_chest_bone < 0 && (std::strstr(bname, "Spine2") || std::strstr(bname, "Spine1") || std::strstr(bname, "Spine"))) {
                named_chest_bone = i;
            }
        }
    }

    const bool prefer_chest = (hitbox_mode == 1) || (hitbox_mode == 2 && is_boss_body);
    const float scale = std::clamp(mp_scale, 0.25f, 0.85f);

    for (int i = 0; i < hb_set->numhitboxes; ++i) {
        const MStudioBBox32& bb = boxes[i];
        if (bb.bone < 0 || bb.bone >= bone_count) continue;

        const Vec3 local_center = (bb.bbmin + bb.bbmax) * 0.5f;
        const Vec3 world_center = vector_transform(local_center, bones[bb.bone]);
        if (!world_center.is_finite() || world_center.dist_sq(origin) > 150.0f * 150.0f) continue;

        const Vec3 extents = (bb.bbmax - bb.bbmin) * 0.5f;
        const float approx_r = std::max(2.5f, std::min({std::fabs(extents.x), std::fabs(extents.y), std::fabs(extents.z)}) +
                                              0.35f * extents.length());

        // Classify hitgroup (Source: 1=Head, 2=Chest, 3=Stomach, 4-5=Arms, 6-7=Legs, 0=Generic)
        const bool is_head = (bb.group == 1) || (bb.bone == named_head_bone);
        const bool is_chest = (bb.group == 2) || (bb.bone == named_chest_bone);
        const bool is_stomach = (bb.group == 3);
        const bool is_limb = (bb.group >= 4 && bb.group <= 7);

        if (hitbox_mode == 0 && !is_head && !is_chest) continue; // Head-focused mode (chest fallback)
        if (hitbox_mode == 1 && !is_chest && !is_stomach && !is_head) continue;

        int prio = 2;
        if (prefer_chest) {
            if (is_chest) prio = 0;
            else if (is_stomach) prio = 1;
            else if (is_head) prio = 2;
            else prio = is_limb ? 4 : 3;
        } else {
            if (is_head) prio = 0;
            else if (is_chest) prio = 1;
            else if (is_stomach) prio = 2;
            else prio = is_limb ? 4 : 3;
        }

        // Skip limbs unless smart hitscan mode
        if (is_limb && hitbox_mode != 2) continue;

        if (record_debug_boxes && g_cfg.stats.debug_hb_count < static_cast<int>(g_cfg.stats.debug_hbs.size())) {
            auto& d = g_cfg.stats.debug_hbs[g_cfg.stats.debug_hb_count++];
            d.cx = world_center.x;
            d.cy = world_center.y;
            d.cz = world_center.z;
            d.radius = approx_r;
            d.hitgroup = is_head ? 1 : (is_chest ? 2 : bb.group);
            d.chosen = false;
        }

        out_points.push_back({world_center, world_center, approx_r, is_head ? 1 : bb.group, prio, false});

        // Add scaled multipoints on head & chest for peeking/partial-cover hitscan
        if (enable_multipoint && (is_head || is_chest)) {
            const Vec3 to_eye = (eye_pos - world_center).normalized();
            Vec3 side{-to_eye.y, to_eye.x, 0.0f};
            const float slen = side.length();
            if (slen > 1e-4f) {
                side = side * (1.0f / slen);
                const float r_xy = std::max(2.0f, std::hypot(extents.x, extents.y) * 0.55f * scale);
                const float r_z  = std::max(2.0f, std::fabs(extents.z) * 0.70f * scale);
                out_points.push_back({world_center + side * r_xy, world_center, approx_r * 0.6f, bb.group, prio + 1, true});
                out_points.push_back({world_center - side * r_xy, world_center, approx_r * 0.6f, bb.group, prio + 1, true});
                if (is_head) {
                    out_points.push_back({{world_center.x, world_center.y, world_center.z + r_z},
                                          world_center, approx_r * 0.55f, 1, prio + 1, true});
                }
            }
        }
    }

    std::stable_sort(out_points.begin(), out_points.end(), [](const HitboxCandidate& a, const HitboxCandidate& b) {
        if (a.priority != b.priority) return a.priority < b.priority;
        return static_cast<int>(a.is_multipoint) < static_cast<int>(b.is_multipoint);
    });
}

ShotEval evaluate_shot(uintptr_t lp, uintptr_t target_ent,
                       const Vec3& eye_pos, const Vec3& target_pt,
                       const WeaponPenProfile& pen,
                       bool check_visibility, bool autowall_enabled, bool anti_ff) noexcept {
    ShotEval res{};
    if (!g_sdk.engine_trace || !g_sdk.trace_ray) {
        res.can_hit = true;
        return res;
    }

    const Vec3 delta = target_pt - eye_pos;
    const float total_dist = delta.length();
    if (!std::isfinite(total_dist) || total_dist < 1e-3f) return res;
    const Vec3 dir = delta * (1.0f / total_dist);

    MultiSkipFilter filter;
    filter.add(reinterpret_cast<void*>(lp));

    Vec3 cur_start = eye_pos;
    int pens_left = autowall_enabled ? pen.max_pen_count : 0;
    float dmg_scale = 1.0f;

    for (int step = 0; step < 6; ++step) {
        Ray_t ray;
        ray.init_ray(cur_start, target_pt);
        SimpleTraceResult tr;
        g_sdk.trace_ray(g_sdk.engine_trace, ray, kMaskShot, &filter, tr.raw);

        const uintptr_t hit = tr.hit_entity();
        if (anti_ff && is_survivor_teammate(hit, lp)) {
            res.can_hit = false;
            res.blocked_by_teammate = true;
            return res;
        }

        if (!check_visibility || hit == target_ent || tr.fraction() >= 0.98f) {
            res.can_hit = true;
            res.penetrated = (res.pen_count > 0);
            res.damage_scale = dmg_scale;
            return res;
        }

        if (!autowall_enabled || pens_left <= 0) {
            return res;
        }

        // Case 1: Blocking entity is a Common Infected or breakable prop/door/glass
        if (pen.can_pierce_commons && is_pierceable_entity(hit)) {
            filter.add(reinterpret_cast<void*>(hit));
            cur_start = tr.endpos() + dir * 2.0f;
            ++res.pen_count;
            --pens_left;
            dmg_scale *= 0.85f;
            continue;
        }

        // Case 2: Thin penetrable wall / fence / grate / glass / wooden door
        const bool is_grate_or_window = (tr.contents() & (kContentsGrate | kContentsWindow)) != 0;
        if (pen.can_pierce_thin_walls || is_grate_or_window) {
            const float max_thick = is_grate_or_window ? 18.0f : pen.max_wall_thickness;
            const bool surface_ok = is_grate_or_window || is_thin_surface_name(tr.surface_name());
            if (!surface_ok) {
                return res;
            }

            // Step forward through thin obstacle to find exit point
            bool exited = false;
            Vec3 exit_pt{};
            for (float d = 4.0f; d <= max_thick; d += 4.0f) {
                const Vec3 probe = tr.endpos() + dir * d;
                if ((probe - eye_pos).dot(dir) >= total_dist - 1.0f) {
                    res.can_hit = true;
                    res.penetrated = true;
                    ++res.pen_count;
                    res.damage_scale = dmg_scale * 0.72f;
                    return res;
                }
                Ray_t exit_ray;
                exit_ray.init_ray(probe, tr.endpos());
                SimpleTraceResult exit_tr;
                g_sdk.trace_ray(g_sdk.engine_trace, exit_ray, kMaskShot, &filter, exit_tr.raw);
                if (!exit_tr.start_solid() && !exit_tr.all_solid()) {
                    exit_pt = probe;
                    exited = true;
                    break;
                }
            }
            if (exited) {
                cur_start = exit_pt;
                ++res.pen_count;
                --pens_left;
                dmg_scale *= 0.72f;
                continue;
            }
        }

        return res;
    }

    return res;
}

}  // namespace suite::hitbox
