#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../core/config.hpp"
#include "../core/sdk.hpp"
#include "../core/types.hpp"

namespace suite {

enum class ActorKind {
    Survivor,
    SpecialInfected,
    Tank,
    Witch,
    CommonInfected,
    Supply,
};

struct BoneSegment {
    Vec3 a{};
    Vec3 b{};
};

struct WorldActor {
    ActorKind kind = ActorKind::CommonInfected;
    Vec3 origin{};
    Vec3 mins{};
    Vec3 maxs{};
    int hp = 0;
    int max_hp = 100;
    float temp_hp = 0.0f;
    float witch_rage = 0.0f;
    float dist_units = 0.0f;
    bool incap = false;
    bool pinned = false;
    bool third_strike = false;
    bool ghost = false;
    const char* label = "";
    bool has_head = false;
    Vec3 head_pos{};
    std::vector<BoneSegment> bones;
};

struct WorldSnapshot {
    bool in_game = false;
    bool has_view_matrix = false;
    Matrix4x4 view_matrix{};
    Vec3 local_origin{};
    float local_yaw = 0.0f;
    int local_hp = 0;
    float local_temp_hp = 0.0f;
    int common_count = 0;
    int special_count = 0;
    std::vector<WorldActor> actors;
};

class WorldScanner {
public:
    void collect(WorldSnapshot& snap) {
        snap.in_game = false;
        snap.has_view_matrix = false;
        snap.common_count = 0;
        snap.special_count = 0;
        snap.actors.clear();

        if (!g_sdk.is_in_game()) {
            if (was_in_game_) {
                skel_cache_.clear();
                g_sdk.clear_map_caches();
                g_cfg.stats.peak_speed_2d = 0.0f;
                was_in_game_ = false;
            }
            g_cfg.stats.in_game = false;
            return;
        }
        was_in_game_ = true;

        const uintptr_t cs_raw = read_mem<uintptr_t>(g_sdk.eng_base + l4d2::rvas::dwClientStateSlot0Ptr);
        if (!is_plausible_ptr(cs_raw)) return;
        const uintptr_t cs = cs_raw + l4d2::engine_offsets::ClientState_Add;
        const int32_t local_idx = read_mem<int32_t>(cs + l4d2::engine_offsets::ClientState_PlayerSlot) + 1;
        const Vec3 va = read_mem<Vec3>(cs + l4d2::engine_offsets::ClientState_ViewAngles);
        snap.local_yaw = va.y;

        int32_t highest_idx = read_mem<int32_t>(
            g_sdk.cli_base + l4d2::rvas::dwEntityListIface + l4d2::engine_offsets::EntityList_HighestIdx);
        highest_idx = std::clamp(highest_idx, 1, 4095);

        const auto* ent_arr = reinterpret_cast<const CEntInfo32*>(g_sdk.cli_base + l4d2::rvas::dwEntPtrArray);
        if (local_idx >= 1 && local_idx <= highest_idx) {
            const uintptr_t lp = static_cast<uintptr_t>(ent_arr[local_idx].m_pEntity);
            if (is_plausible_ptr(lp)) {
                snap.local_origin = read_mem<Vec3>(lp + l4d2::netvars::CTerrorPlayer::m_vecOrigin);
                snap.local_hp = read_mem<int32_t>(lp + l4d2::netvars::CTerrorPlayer::m_iHealth);
                snap.local_temp_hp = read_mem<float>(lp + l4d2::netvars::CTerrorPlayer::m_healthBuffer);
                g_cfg.stats.local_hp = snap.local_hp;
                g_cfg.stats.local_temp_hp = snap.local_temp_hp;
            }
        }

        snap.in_game = true;
        g_cfg.stats.in_game = true;

        const bool want_esp = g_cfg.esp.enabled;
        const bool want_radar = g_cfg.radar.enabled;
        const bool want_vm = want_esp ||
            g_cfg.fx.bullet_tracers || g_cfg.fx.kill_shockwave || g_cfg.fx.kill_tags || g_cfg.fx.offscreen_arrows ||
            (g_cfg.aim.enabled && (g_cfg.aim.draw_target_line || g_cfg.dbg.show_hitboxes || g_cfg.dbg.show_aim_point));
        if (!want_esp && !want_radar) {
            if (want_vm) snap.has_view_matrix = g_sdk.read_view_matrix(snap.view_matrix);
            return;
        }

        const bool need_survivors = (want_esp && g_cfg.esp.show_survivors) || want_radar;
        const bool need_specials = (want_esp && g_cfg.esp.show_specials) || want_radar;
        const bool need_commons = (want_esp && g_cfg.esp.show_commons) || (want_radar && g_cfg.radar.show_commons);
        const bool need_supplies = (want_esp && g_cfg.esp.show_supplies) || (want_radar && g_cfg.radar.show_supplies);
        const bool need_skeletons = (want_esp && g_cfg.esp.show_skeletons);

        for (int idx = 1; idx <= highest_idx; ++idx) {
            if (idx == local_idx) continue;
            const uintptr_t ent = static_cast<uintptr_t>(ent_arr[idx].m_pEntity);
            if (!is_plausible_ptr(ent)) continue;
            if (read_mem<uint8_t>(ent + l4d2::engine_offsets::Entity_m_bDormant)) continue;

            const std::string& cls = g_sdk.resolve_class_name(ent);
            if (cls.empty()) continue;

            if (cls == "CTerrorPlayer" || cls == "SurvivorBot") {
                if (read_mem<uint8_t>(ent + l4d2::netvars::CTerrorPlayer::m_lifeState) != 0) continue;
                const int32_t team = read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_iTeamNum);
                const int32_t hp = read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_iHealth);
                const Vec3 org = read_mem<Vec3>(ent + l4d2::netvars::CTerrorPlayer::m_vecOrigin);
                const float dist = snap.local_origin.dist_to(org);

                if (team == 2) {
                    if (!need_survivors) continue;
                    WorldActor a;
                    a.kind = ActorKind::Survivor;
                    a.origin = org;
                    a.mins = read_mem<Vec3>(ent + l4d2::netvars::CTerrorPlayer::m_vecMins);
                    a.maxs = read_mem<Vec3>(ent + l4d2::netvars::CTerrorPlayer::m_vecMaxs);
                    a.hp = hp;
                    const int32_t mh = read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_iMaxHealth);
                    a.max_hp = std::max(100, mh);
                    a.temp_hp = read_mem<float>(ent + l4d2::netvars::CTerrorPlayer::m_healthBuffer);
                    a.incap = read_mem<uint8_t>(ent + l4d2::netvars::CTerrorPlayer::m_isIncapacitated) != 0;
                    a.third_strike = read_mem<uint8_t>(ent + l4d2::netvars::CTerrorPlayer::m_bIsOnThirdStrike) != 0;
                    a.pinned = is_survivor_pinned(ent);
                    a.dist_units = dist;
                    a.label = (cls == "SurvivorBot") ? "BOT" : "ALLY";
                    if (need_skeletons) fill_skeleton(ent, a);
                    snap.actors.push_back(std::move(a));
                } else if (team == 3) {
                    if (hp <= 0) continue;
                    snap.special_count++;
                    if (!need_specials) continue;
                    const int32_t zc = read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_zombieClass);
                    const bool ghost = read_mem<uint8_t>(ent + l4d2::netvars::CTerrorPlayer::m_isGhost) != 0;
                    add_si(snap, ent, zc, hp, org, dist, ghost, need_skeletons);
                }
            } else if (cls == "Smoker" || cls == "Boomer" || cls == "Hunter" ||
                       cls == "Spitter" || cls == "Jockey" || cls == "Charger" || cls == "Tank") {
                if (read_mem<uint8_t>(ent + l4d2::netvars::CTerrorPlayer::m_lifeState) != 0) continue;
                const int32_t hp = read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_iHealth);
                if (hp <= 0) continue;
                snap.special_count++;
                if (!need_specials) continue;
                const int32_t zc = read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_zombieClass);
                const bool ghost = read_mem<uint8_t>(ent + l4d2::netvars::CTerrorPlayer::m_isGhost) != 0;
                const Vec3 org = read_mem<Vec3>(ent + l4d2::netvars::CTerrorPlayer::m_vecOrigin);
                add_si(snap, ent, zc, hp, org, snap.local_origin.dist_to(org), ghost, need_skeletons);
            } else if (cls == "Witch") {
                if (!g_sdk.is_infected_alive(ent)) continue;
                snap.special_count++;
                if (!need_specials) continue;

                WorldActor a;
                a.kind = ActorKind::Witch;
                a.origin = read_mem<Vec3>(ent + l4d2::netvars::Witch::m_vecOrigin);
                a.mins = read_mem<Vec3>(ent + l4d2::netvars::Witch::m_vecMins);
                a.maxs = read_mem<Vec3>(ent + l4d2::netvars::Witch::m_vecMaxs);
                a.hp = read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_iHealth);
                a.max_hp = 1000;
                a.witch_rage = read_mem<float>(ent + l4d2::netvars::Witch::m_rage);
                a.dist_units = snap.local_origin.dist_to(a.origin);
                a.label = "WITCH";
                if (need_skeletons) fill_skeleton(ent, a);
                snap.actors.push_back(std::move(a));
            } else if (cls == "Infected") {
                if (!g_sdk.is_infected_alive(ent)) continue;
                snap.common_count++;
                if (!need_commons) continue;

                const Vec3 org = read_mem<Vec3>(ent + l4d2::netvars::Infected::m_vecOrigin);
                const float dist = snap.local_origin.dist_to(org);
                const float limit = std::max(g_cfg.esp.max_common_dist, g_cfg.radar.range_units);
                if (dist > limit) continue;

                WorldActor a;
                a.kind = ActorKind::CommonInfected;
                a.origin = org;
                a.mins = read_mem<Vec3>(ent + l4d2::netvars::Infected::m_vecMins);
                a.maxs = read_mem<Vec3>(ent + l4d2::netvars::Infected::m_vecMaxs);
                a.dist_units = dist;
                snap.actors.push_back(std::move(a));
            } else if (need_supplies) {
                if (const char* lbl = supply_label(cls)) {
                    if (cls != "CWeaponSpawn" && cls != "CWeaponAmmoSpawn") {
                        const uint32_t owner = read_mem<uint32_t>(ent + l4d2::netvars::CBaseEntity::m_hOwnerEntity);
                        if (owner != 0xFFFFFFFFu) continue;
                    }
                    const Vec3 org = read_mem<Vec3>(ent + l4d2::netvars::CBaseEntity::m_vecOrigin);
                    const float dist = snap.local_origin.dist_to(org);
                    const float limit = std::max(g_cfg.esp.max_supply_dist, g_cfg.radar.range_units);
                    if (dist > limit) continue;

                    WorldActor a;
                    a.kind = ActorKind::Supply;
                    a.origin = org;
                    a.dist_units = dist;
                    a.label = lbl;
                    snap.actors.push_back(std::move(a));
                }
            }
        }

        g_cfg.stats.special_count = snap.special_count;
        g_cfg.stats.common_count = snap.common_count;
        int surv_cnt = 0;
        for (const auto& a : snap.actors) {
            if (a.kind == ActorKind::Survivor) ++surv_cnt;
        }
        g_cfg.stats.esp_actor_count = static_cast<int>(snap.actors.size());
        g_cfg.stats.esp_survivor_count = surv_cnt;
        if (want_vm) {
            snap.has_view_matrix = g_sdk.read_view_matrix(snap.view_matrix);
        }
        g_cfg.stats.esp_has_vm = snap.has_view_matrix;
    }

private:
    struct CachedSkeleton {
        int num_bones = 0;
        int head_bone = -1;
        std::vector<std::pair<int, int>> links;
    };

    static bool is_valid_handle(uint32_t h) noexcept { return h != 0 && h != 0xFFFFFFFFu; }

    static bool is_survivor_pinned(uintptr_t ent) noexcept {
        return is_valid_handle(read_mem<uint32_t>(ent + l4d2::netvars::CTerrorPlayer::m_pummelAttacker)) ||
               is_valid_handle(read_mem<uint32_t>(ent + l4d2::netvars::CTerrorPlayer::m_carryAttacker)) ||
               is_valid_handle(read_mem<uint32_t>(ent + l4d2::netvars::CTerrorPlayer::m_tongueOwner)) ||
               is_valid_handle(read_mem<uint32_t>(ent + l4d2::netvars::CTerrorPlayer::m_pounceAttacker)) ||
               is_valid_handle(read_mem<uint32_t>(ent + l4d2::netvars::CTerrorPlayer::m_jockeyAttacker));
    }

    void add_si(WorldSnapshot& snap, uintptr_t ent, int32_t zc, int32_t hp,
                const Vec3& org, float dist, bool ghost, bool with_skel) {
        WorldActor a;
        a.origin = org;
        a.mins = read_mem<Vec3>(ent + l4d2::netvars::CTerrorPlayer::m_vecMins);
        a.maxs = read_mem<Vec3>(ent + l4d2::netvars::CTerrorPlayer::m_vecMaxs);
        a.hp = hp;
        a.dist_units = dist;
        a.ghost = ghost;

        switch (zc) {
            case 1: a.kind = ActorKind::SpecialInfected; a.max_hp = 250;  a.label = "SMOKER";  break;
            case 2: a.kind = ActorKind::SpecialInfected; a.max_hp = 50;   a.label = "BOOMER";  break;
            case 3: a.kind = ActorKind::SpecialInfected; a.max_hp = 250;  a.label = "HUNTER";  break;
            case 4: a.kind = ActorKind::SpecialInfected; a.max_hp = 100;  a.label = "SPITTER"; break;
            case 5: a.kind = ActorKind::SpecialInfected; a.max_hp = 325;  a.label = "JOCKEY";  break;
            case 6: a.kind = ActorKind::SpecialInfected; a.max_hp = 600;  a.label = "CHARGER"; break;
            case 8: a.kind = ActorKind::Tank;            a.max_hp = 4000; a.label = "TANK";    break;
            default: a.kind = ActorKind::SpecialInfected; a.max_hp = 250; a.label = "SPECIAL"; break;
        }
        const int32_t net_max = read_mem<int32_t>(ent + l4d2::netvars::CTerrorPlayer::m_iMaxHealth);
        a.max_hp = (net_max > 0) ? std::max(net_max, hp) : std::max(a.max_hp, hp);
        if (with_skel) fill_skeleton(ent, a);
        snap.actors.push_back(std::move(a));
    }

    static const char* supply_label(const std::string& c) noexcept {
        if (c == "CFirstAidKit") return "MEDKIT";
        if (c == "CPainPills") return "PILLS";
        if (c == "CItem_Adrenaline") return "ADREN";
        if (c == "CItemDefibrillator") return "DEFIB";
        if (c == "CMolotov") return "MOLOTOV";
        if (c == "CPipeBomb") return "PIPE";
        if (c == "CItem_VomitJar") return "BILE";
        if (c == "CGasCan") return "GASCAN";
        if (c == "CWeaponAmmoSpawn") return "AMMO";
        if (c == "CWeaponSpawn") return "SPAWN";
        if (c == "CRifle_M60") return "M60";
        if (c == "CRifle_AK47") return "AK-47";
        if (c == "CRifle_Desert") return "SCAR";
        if (c == "CAssaultRifle") return "M16";
        if (c == "CShotgun_SPAS") return "SPAS-12";
        if (c == "CAutoShotgun") return "AUTO-SG";
        if (c == "CSniper_Military") return "SNIPER";
        if (c == "CGrenadeLauncher") return "GL";
        if (c == "CMagnumPistol") return "DEAGLE";
        if (c == "CChainsaw") return "CHAINSAW";
        return nullptr;
    }

    const CachedSkeleton* get_skeleton_layout(uintptr_t ent) {
        const uintptr_t cstudio = read_mem<uintptr_t>(ent + l4d2::engine_offsets::Entity_m_pStudioHdr);
        if (!is_plausible_ptr(cstudio)) return nullptr;
        const uintptr_t hdr_ptr = read_mem<uintptr_t>(cstudio);
        if (!is_plausible_ptr(hdr_ptr)) return nullptr;

        auto it = skel_cache_.find(hdr_ptr);
        if (it != skel_cache_.end()) {
            return it->second.num_bones > 0 ? &it->second : nullptr;
        }

        CachedSkeleton cs{};
        const auto* hdr = reinterpret_cast<const StudioHdr32*>(hdr_ptr);
        if (hdr->id != 0x54534449 || hdr->numbones <= 0 || hdr->numbones > 256) {
            skel_cache_.emplace(hdr_ptr, cs);
            return nullptr;
        }

        const auto* bones = reinterpret_cast<const MStudioBone32*>(hdr_ptr + static_cast<uint32_t>(hdr->boneindex));
        std::vector<bool> keep(static_cast<size_t>(hdr->numbones), false);
        for (int i = 0; i < hdr->numbones; ++i) {
            if (bones[i].sznameindex <= 0 || bones[i].sznameindex > 0x1000000) continue;
            const uintptr_t baddr = reinterpret_cast<uintptr_t>(&bones[i]);
            const char* bname = reinterpret_cast<const char*>(static_cast<intptr_t>(baddr) + bones[i].sznameindex);
            const bool is_bip = (std::strstr(bname, "Bip01") != nullptr) ||
                                (std::strstr(bname, "ValveBiped") != nullptr);
            const bool is_hitbox = (bones[i].flags & 0x100) != 0;
            if (is_bip || is_hitbox) keep[i] = true;
            if (cs.head_bone < 0 && std::strstr(bname, "Head") != nullptr) cs.head_bone = i;
        }

        cs.num_bones = hdr->numbones;
        for (int i = 0; i < hdr->numbones; ++i) {
            const int p = bones[i].parent;
            if (p >= 0 && p < hdr->numbones && keep[i] && keep[p]) {
                cs.links.emplace_back(i, p);
            }
        }
        auto [ins, _] = skel_cache_.emplace(hdr_ptr, std::move(cs));
        return ins->second.num_bones > 0 ? &ins->second : nullptr;
    }

    void fill_skeleton(uintptr_t ent, WorldActor& actor) {
        const CachedSkeleton* layout = get_skeleton_layout(ent);
        if (!layout) return;
        const uintptr_t bone_ptr = read_mem<uintptr_t>(ent + l4d2::engine_offsets::Entity_m_dwBoneMatrix);
        if (!is_plausible_ptr(bone_ptr)) return;

        const auto* mats = reinterpret_cast<const Matrix3x4*>(bone_ptr);
        auto bpos = [&](int idx) -> Vec3 {
            const auto& m = mats[idx];
            return {m.m[0][3], m.m[1][3], m.m[2][3]};
        };

        if (layout->head_bone >= 0 && layout->head_bone < layout->num_bones) {
            const Vec3 hp = bpos(layout->head_bone);
            if (hp.dist_sq(actor.origin) < 120.0f * 120.0f) {
                actor.has_head = true;
                actor.head_pos = hp;
            }
        }

        actor.bones.reserve(layout->links.size());
        for (const auto& [c, p] : layout->links) {
            const Vec3 pa = bpos(c);
            const Vec3 pb = bpos(p);
            if (pa.dist_sq(pb) < 55.0f * 55.0f) {
                actor.bones.push_back({pa, pb});
            }
        }
    }

    bool was_in_game_ = false;
    std::unordered_map<uintptr_t, CachedSkeleton> skel_cache_;
};

}  // namespace suite
