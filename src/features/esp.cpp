#include "esp.hpp"

#include <algorithm>
#include <cstdio>

#include "../core/config.hpp"

namespace suite::esp {
namespace {

bool world_to_screen(const Matrix4x4& vm, const Vec3& world, float width, float height, Vec2& out) noexcept {
    const float w = vm.m[3][0] * world.x + vm.m[3][1] * world.y + vm.m[3][2] * world.z + vm.m[3][3];
    if (w < 0.001f) return false;
    const float x = vm.m[0][0] * world.x + vm.m[0][1] * world.y + vm.m[0][2] * world.z + vm.m[0][3];
    const float y = vm.m[1][0] * world.x + vm.m[1][1] * world.y + vm.m[1][2] * world.z + vm.m[1][3];
    const float inv_w = 1.0f / w;
    out.x = (width * 0.5f) * (1.0f + x * inv_w);
    out.y = (height * 0.5f) * (1.0f - y * inv_w);
    return true;
}

bool compute_screen_box(const Matrix4x4& vm, const WorldActor& actor, float width, float height,
                        float& left, float& top, float& right, float& bottom) noexcept {
    Vec3 mn = actor.mins;
    Vec3 mx = actor.maxs;
    if (mx.z - mn.z < 5.0f) {
        mn = {-16.0f, -16.0f, 0.0f};
        mx = {16.0f, 16.0f, 70.0f};
    }

    const Vec3 corners[8] = {
        {actor.origin.x + mn.x, actor.origin.y + mn.y, actor.origin.z + mn.z},
        {actor.origin.x + mx.x, actor.origin.y + mn.y, actor.origin.z + mn.z},
        {actor.origin.x + mn.x, actor.origin.y + mx.y, actor.origin.z + mn.z},
        {actor.origin.x + mx.x, actor.origin.y + mx.y, actor.origin.z + mn.z},
        {actor.origin.x + mn.x, actor.origin.y + mn.y, actor.origin.z + mx.z},
        {actor.origin.x + mx.x, actor.origin.y + mn.y, actor.origin.z + mx.z},
        {actor.origin.x + mn.x, actor.origin.y + mx.y, actor.origin.z + mx.z},
        {actor.origin.x + mx.x, actor.origin.y + mx.y, actor.origin.z + mx.z},
    };

    left = 1e9f; top = 1e9f; right = -1e9f; bottom = -1e9f;
    int valid = 0;
    for (const auto& c : corners) {
        Vec2 s{};
        if (world_to_screen(vm, c, width, height, s)) {
            left = std::min(left, s.x);
            top = std::min(top, s.y);
            right = std::max(right, s.x);
            bottom = std::max(bottom, s.y);
            valid++;
        }
    }
    if (valid < 2) return false;
    if (right < 0.0f || left > width || bottom < 0.0f || top > height) return false;
    if (right - left < 4.0f) { const float m = (left + right) * 0.5f; left = m - 4.0f; right = m + 4.0f; }
    if (bottom - top < 6.0f) { const float m = (top + bottom) * 0.5f; top = m - 6.0f; bottom = m + 6.0f; }
    return true;
}

ImU32 to_u32(const float c[4], float alpha_mul = 1.0f) noexcept {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], std::clamp(c[3] * alpha_mul, 0.0f, 1.0f)));
}

ImU32 actor_color(const WorldActor& a) noexcept {
    switch (a.kind) {
        case ActorKind::Survivor:
            if (a.pinned) return IM_COL32(255, 65, 65, 245);
            if (a.incap)  return IM_COL32(255, 200, 45, 245);
            return to_u32(g_cfg.esp.col_survivor);
        case ActorKind::SpecialInfected:
            return to_u32(g_cfg.esp.col_special, a.ghost ? 0.65f : 1.0f);
        case ActorKind::Tank:
            return to_u32(g_cfg.esp.col_tank);
        case ActorKind::Witch:
            return (a.witch_rage > 0.3f) ? IM_COL32(255, 40, 145, 250) : to_u32(g_cfg.esp.col_witch);
        case ActorKind::CommonInfected:
            return to_u32(g_cfg.esp.col_common);
        case ActorKind::Supply:
            return to_u32(g_cfg.esp.col_supply);
    }
    return IM_COL32(255, 255, 255, 255);
}

void draw_outlined_text(ImDrawList* dl, ImVec2 pos, ImU32 col, const char* txt) {
    dl->AddText(ImVec2(pos.x + 1.0f, pos.y + 1.0f), IM_COL32(0, 0, 0, 220), txt);
    dl->AddText(pos, col, txt);
}

void draw_corner_box(ImDrawList* dl, float l, float t, float r, float b, ImU32 col, float thick) {
    const float w = r - l;
    const float h = b - t;
    const float cx = std::min(w * 0.28f, 18.0f);
    const float cy = std::min(h * 0.28f, 18.0f);

    dl->AddRect(ImVec2(l, t), ImVec2(r, b), IM_COL32(0, 0, 0, 180), 0.0f, 0, 1.0f);
    dl->AddLine(ImVec2(l, t), ImVec2(l + cx, t), col, thick);
    dl->AddLine(ImVec2(l, t), ImVec2(l, t + cy), col, thick);
    dl->AddLine(ImVec2(r, t), ImVec2(r - cx, t), col, thick);
    dl->AddLine(ImVec2(r, t), ImVec2(r, t + cy), col, thick);
    dl->AddLine(ImVec2(l, b), ImVec2(l + cx, b), col, thick);
    dl->AddLine(ImVec2(l, b), ImVec2(l, b - cy), col, thick);
    dl->AddLine(ImVec2(r, b), ImVec2(r - cx, b), col, thick);
    dl->AddLine(ImVec2(r, b), ImVec2(r, b - cy), col, thick);
}

void draw_health_bar(ImDrawList* dl, float l, float t, float b, int hp, int max_hp, float temp_hp) {
    const float h = b - t;
    if (h < 8.0f || max_hp <= 0) return;
    const float bx = l - 6.0f;
    const float bw = 3.5f;

    dl->AddRectFilled(ImVec2(bx - 1.0f, t - 1.0f), ImVec2(bx + bw + 1.0f, b + 1.0f), IM_COL32(10, 12, 16, 220));
    const float frac = std::clamp(static_cast<float>(hp) / static_cast<float>(max_hp), 0.0f, 1.0f);
    const float fill_top = b - h * frac;
    const int rr = static_cast<int>(std::clamp((1.0f - frac) * 2.0f, 0.1f, 1.0f) * 255.0f);
    const int gg = static_cast<int>(std::clamp(frac * 2.0f, 0.15f, 0.95f) * 255.0f);
    dl->AddRectFilled(ImVec2(bx, fill_top), ImVec2(bx + bw, b), IM_COL32(rr, gg, 50, 245));

    if (temp_hp > 1.0f) {
        const float tot_frac = std::clamp((static_cast<float>(hp) + temp_hp) / static_cast<float>(max_hp), 0.0f, 1.0f);
        const float temp_top = b - h * tot_frac;
        if (temp_top < fill_top) {
            dl->AddRectFilled(ImVec2(bx, temp_top), ImVec2(bx + bw, fill_top), IM_COL32(90, 215, 255, 220));
        }
    }
}

}  // namespace

void render(ImDrawList* dl, const WorldSnapshot& snap, float width, float height) {
    if (!g_cfg.esp.enabled || !snap.in_game || !snap.has_view_matrix) return;
    const Matrix4x4& vm = snap.view_matrix;

    // Pass 1: Supplies & Common Infected
    for (const auto& a : snap.actors) {
        if (a.kind == ActorKind::Supply) {
            if (!g_cfg.esp.show_supplies || a.dist_units > g_cfg.esp.max_supply_dist) continue;
            Vec2 s{};
            if (!world_to_screen(vm, a.origin, width, height, s)) continue;
            const ImU32 col = actor_color(a);
            dl->AddRectFilled(ImVec2(s.x - 3.0f, s.y - 3.0f), ImVec2(s.x + 3.0f, s.y + 3.0f), col);
            char buf[64]{};
            std::snprintf(buf, sizeof(buf), "%s [%.0fm]", a.label, a.dist_units / kUnitsPerMeter);
            draw_outlined_text(dl, ImVec2(s.x + 6.0f, s.y - 7.0f), col, buf);
        } else if (a.kind == ActorKind::CommonInfected) {
            if (!g_cfg.esp.show_commons || a.dist_units > g_cfg.esp.max_common_dist) continue;
            float l = 0, t = 0, r = 0, b = 0;
            if (!compute_screen_box(vm, a, width, height, l, t, r, b)) continue;
            dl->AddRect(ImVec2(l, t), ImVec2(r, b), actor_color(a), 0.0f, 0, 1.0f);
        }
    }

    // Pass 2: Survivors, Special Infected, Tank, Witch
    for (const auto& a : snap.actors) {
        if (a.kind == ActorKind::Supply || a.kind == ActorKind::CommonInfected) continue;
        if (a.kind == ActorKind::Survivor && !g_cfg.esp.show_survivors) continue;
        if ((a.kind == ActorKind::SpecialInfected || a.kind == ActorKind::Tank || a.kind == ActorKind::Witch) &&
            !g_cfg.esp.show_specials) {
            continue;
        }

        const ImU32 col = actor_color(a);

        if (g_cfg.esp.show_skeletons && !a.bones.empty()) {
            const ImU32 skel_col = (col & 0x00FFFFFFu) | 0xB8000000u;
            for (const auto& seg : a.bones) {
                Vec2 sa{}, sb{};
                if (world_to_screen(vm, seg.a, width, height, sa) &&
                    world_to_screen(vm, seg.b, width, height, sb)) {
                    dl->AddLine(ImVec2(sa.x, sa.y), ImVec2(sb.x, sb.y), skel_col, 1.3f);
                }
            }
            if (a.has_head) {
                Vec2 sh{};
                if (world_to_screen(vm, a.head_pos, width, height, sh)) {
                    const float hrad = std::clamp(2200.0f / std::max(a.dist_units, 80.0f), 2.5f, 10.0f);
                    dl->AddCircle(ImVec2(sh.x, sh.y), hrad, skel_col, 16, 1.4f);
                }
            }
        }

        float l = 0, t = 0, r = 0, b = 0;
        if (!compute_screen_box(vm, a, width, height, l, t, r, b)) continue;

        if (g_cfg.esp.show_boxes) {
            draw_corner_box(dl, l, t, r, b, col, (a.kind == ActorKind::Tank) ? 2.2f : 1.6f);
        }
        if (g_cfg.esp.show_healthbar && a.kind != ActorKind::Witch) {
            draw_health_bar(dl, l, t, b, a.hp, a.max_hp, a.temp_hp);
        }
        if (g_cfg.esp.show_snaplines &&
            (a.kind == ActorKind::SpecialInfected || a.kind == ActorKind::Tank || a.kind == ActorKind::Witch)) {
            const ImU32 line_col = (col & 0x00FFFFFFu) | 0x58000000u;
            dl->AddLine(ImVec2(width * 0.5f, height), ImVec2((l + r) * 0.5f, b), line_col, 1.0f);
        }

        char tag[96]{};
        const float meters = a.dist_units / kUnitsPerMeter;
        if (a.kind == ActorKind::Survivor) {
            const int tot = a.hp + static_cast<int>(a.temp_hp);
            std::snprintf(tag, sizeof(tag), "%s%s%s%s %dHP [%.0fm]",
                          a.label,
                          a.pinned ? " [PIN]" : "",
                          a.incap ? " [INCAP]" : "",
                          a.third_strike ? " [B&W]" : "",
                          tot, meters);
        } else if (a.kind == ActorKind::Witch) {
            std::snprintf(tag, sizeof(tag), "WITCH %.0f%% [%.0fm]", a.witch_rage * 100.0f, meters);
        } else {
            std::snprintf(tag, sizeof(tag), "%s%s %dHP [%.0fm]",
                          a.label, a.ghost ? " [GHOST]" : "", a.hp, meters);
        }
        draw_outlined_text(dl, ImVec2(l, std::max(2.0f, t - 17.0f)), col, tag);
    }
}

}  // namespace suite::esp
