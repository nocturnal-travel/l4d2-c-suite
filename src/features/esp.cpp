#include "esp.hpp"

#include <algorithm>
#include <cstdio>
#include <array>
#include <cmath>

#include "fx.hpp"

#include "../core/config.hpp"

namespace suite::esp {
namespace {

bool world_to_screen(const Matrix4x4& vm, const Vec3& world, float width, float height, Vec2& out) noexcept {
    const float w = vm.m[3][0] * world.x + vm.m[3][1] * world.y + vm.m[3][2] * world.z + vm.m[3][3];
    if (!std::isfinite(w) || w < 0.001f) return false;
    const float x = vm.m[0][0] * world.x + vm.m[0][1] * world.y + vm.m[0][2] * world.z + vm.m[0][3];
    const float y = vm.m[1][0] * world.x + vm.m[1][1] * world.y + vm.m[1][2] * world.z + vm.m[1][3];
    const float inv_w = 1.0f / w;
    out.x = (width * 0.5f) * (1.0f + x * inv_w);
    out.y = (height * 0.5f) * (1.0f - y * inv_w);
    return std::isfinite(out.x) && std::isfinite(out.y) &&
           out.x >= -width * 3.0f && out.x <= width * 4.0f &&
           out.y >= -height * 3.0f && out.y <= height * 4.0f;
}

bool compute_screen_box(const Matrix4x4& vm, const WorldActor& actor, float width, float height,
                        float& left, float& top, float& right, float& bottom) noexcept {
    Vec3 mn = actor.mins;
    Vec3 mx = actor.maxs;
    if (!mn.is_finite() || !mx.is_finite() || mx.z - mn.z < 5.0f) {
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
    if (right - left > width * 2.5f || bottom - top > height * 2.5f) return false;
    left = std::clamp(left, -width * 0.5f, width * 1.5f);
    right = std::clamp(right, -width * 0.5f, width * 1.5f);
    top = std::clamp(top, -height * 0.5f, height * 1.5f);
    bottom = std::clamp(bottom, -height * 0.5f, height * 1.5f);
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

ImU32 alpha(ImU32 c, float a) {
    return (c & 0x00FFFFFFu) | (static_cast<ImU32>(std::clamp(a, 0.0f, 1.0f) * 255.0f) << 24);
}

void pill(ImDrawList* dl, ImVec2 pos, ImU32 col, const char* text, float fade) {
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const ImVec2 end(pos.x + ts.x + 18.0f, pos.y + ts.y + 8.0f);
    dl->AddRectFilled(pos, end, alpha(IM_COL32(7, 12, 24, 255), fade * 0.82f), 7.0f);
    dl->AddRect(pos, end, alpha(col, fade * 0.25f), 7.0f);
    dl->AddRectFilled(ImVec2(pos.x + 4, pos.y + 5), ImVec2(pos.x + 6, end.y - 5), alpha(col, fade), 1);
    dl->AddText(ImVec2(pos.x + 11, pos.y + 4), alpha(col, fade), text);
}

void draw_corner_box(ImDrawList* dl, float l, float t, float r, float b, ImU32 col, float thick) {
    if (g_cfg.esp.box_fill) {
        dl->AddRectFilledMultiColor(ImVec2(l, t), ImVec2(r, b), IM_COL32(5, 9, 20, 12),
            IM_COL32(5, 9, 20, 12), alpha(col, 0.16f), alpha(col, 0.16f));
    }
    const int style = std::clamp(g_cfg.esp.box_style, 0, 2);
    if (style == 1) {
        dl->AddRect(ImVec2(l,t), ImVec2(r,b), alpha(col, 0.12f), 5, 0, 7);
        dl->AddRect(ImVec2(l,t), ImVec2(r,b), alpha(col, 0.28f), 5, 0, 3.5f);
        dl->AddRect(ImVec2(l,t), ImVec2(r,b), col, 5, 0, thick);
        return;
    }
    const float cx = std::min((r-l) * (style == 2 ? 0.18f : 0.28f), 18.0f);
    const float cy = std::min((b-t) * (style == 2 ? 0.12f : 0.28f), 18.0f);
    for (int i = 0; i < 4; ++i) {
        const float x = (i & 1) ? r : l, y = (i & 2) ? b : t;
        const ImVec2 a(x,y), h(x + ((i & 1) ? -cx : cx), y), v(x, y + ((i & 2) ? -cy : cy));
        if (style != 2) {
            dl->AddLine(a, h, alpha(col, 0.16f), 6);
            dl->AddLine(a, v, alpha(col, 0.16f), 6);
        }
        dl->AddLine(a, h, IM_COL32(0,0,0,200), thick + 2);
        dl->AddLine(a, v, IM_COL32(0,0,0,200), thick + 2);
        dl->AddLine(a, h, col, style == 2 ? 1.0f : thick);
        dl->AddLine(a, v, col, style == 2 ? 1.0f : thick);
    }
}

// Snapshot actors have no entity IDs. Match nearby positions and labels once per frame;
// fixed storage bounds both memory and work, and expires between maps/teleports.
struct HealthState {
    Vec3 pos{};
    ActorKind kind{};
    const char* label = nullptr;
    double seen = -10.0;
    int frame = -1;
    float value = 0, trail = 0, damage = 0, target = 0;
};
std::array<HealthState, 128> health_states{};

void draw_health_bar(ImDrawList* dl, float l, float t, float b, const WorldActor& a) {
    const float h = b-t;
    if (h < 8 || a.max_hp <= 0) return;
    const double now = ImGui::GetTime();
    const int frame = ImGui::GetFrameCount();
    HealthState* state = nullptr;
    float best = 160.0f * 160.0f;
    for (auto& item : health_states) {
        if (item.frame == frame || now-item.seen > 0.4 || item.kind != a.kind || item.label != a.label) continue;
        const float d = item.pos.dist_sq(a.origin);
        if (d < best) { best = d; state = &item; }
    }
    const float target = std::clamp(static_cast<float>(a.hp) / a.max_hp, 0.0f, 1.0f);
    if (!state) {
        state = &*std::min_element(health_states.begin(), health_states.end(),
            [](const auto& x, const auto& y) { return x.seen < y.seen; });
        *state = {};
        state->value = state->trail = state->target = target;
        state->seen = now;
    }
    const float dt = std::clamp(static_cast<float>(now-state->seen), 0.0f, 0.05f);
    if (target < state->target - 0.005f) state->damage = 0.28f;
    state->target = target;
    state->damage = std::max(0.0f, state->damage - dt);
    state->value += (target-state->value) * (1-std::exp(-dt*14));
    if (target >= state->trail) state->trail = target;
    else if (state->damage <= 0) state->trail += (state->value-state->trail) * (1-std::exp(-dt*5));
    state->pos = a.origin; state->kind = a.kind; state->label = a.label; state->seen = now; state->frame = frame;
    const float x = l-8, bw = 4;
    const float top = b-h*state->value;
    dl->AddRectFilled(ImVec2(x-2,t-2), ImVec2(x+bw+2,b+2), IM_COL32(4,8,16,220), 3);
    dl->AddRectFilled(ImVec2(x,b-h*state->trail), ImVec2(x+bw,b),
        state->damage > 0.16f ? IM_COL32(255,245,225,220) : IM_COL32(255,115,65,180), 1);
    // Fixed vertical color ramp: red at empty, gold halfway, green at full.
    auto ramp = [](float f) {
        const ImVec4 red(1,0.19f,0.28f,0.96f), gold(1,0.78f,0.22f,0.96f), green(0.2f,1,0.58f,0.96f);
        const ImVec4 lo = f < 0.5f ? red : gold, hi = f < 0.5f ? gold : green;
        const float u = f < 0.5f ? f*2 : (f-0.5f)*2;
        return ImGui::ColorConvertFloat4ToU32(ImVec4(lo.x+(hi.x-lo.x)*u,lo.y+(hi.y-lo.y)*u,lo.z+(hi.z-lo.z)*u,0.96f));
    };
    if (state->value > 0.5f) dl->AddRectFilledMultiColor(ImVec2(x,top), ImVec2(x+bw,b-h*0.5f),
        ramp(state->value),ramp(state->value),ramp(0.5f),ramp(0.5f));
    const float low = std::min(state->value,0.5f);
    dl->AddRectFilledMultiColor(ImVec2(x,b-h*low), ImVec2(x+bw,b),ramp(low),ramp(low),ramp(0),ramp(0));
    if (a.temp_hp > 0 && std::isfinite(a.temp_hp)) {
        const float total = std::clamp(target+a.temp_hp/a.max_hp,0.0f,1.0f);
        dl->AddRectFilled(ImVec2(x,b-h*total), ImVec2(x+bw,b-h*target),IM_COL32(65,225,255,185));
    }
    for (int i=1; i<4; ++i) dl->AddLine(ImVec2(x,b-h*i/4),ImVec2(x+bw,b-h*i/4),IM_COL32(5,10,20,180));
    if (target < 0.3f) {
        char hp[16]{}; std::snprintf(hp,sizeof(hp),"%d",a.hp);
        const ImVec2 ts = ImGui::CalcTextSize(hp);
        dl->AddText(ImVec2(x-ts.x-3,top-ts.y*0.5f),IM_COL32(255,140,125,245),hp);
    }
}

void foot_ring(ImDrawList* dl, const Matrix4x4& vm, const WorldActor& a, float width, float height) {
    const bool danger = a.kind == ActorKind::Tank || (a.kind == ActorKind::Witch && a.witch_rage > 0.3f) || a.pinned;
    const float pulse = danger ? 0.65f + 0.35f*std::sin(static_cast<float>(ImGui::GetTime())*5) : 0.8f;
    const ImU32 col = danger ? IM_COL32(255,45,95,255) : IM_COL32(255,145,45,255);
    const float radius = a.kind == ActorKind::Tank ? 32.0f : 21.0f;
    for (int i=0; i<24; ++i) {
        const float u = i * (kPi*2/24), v = (i+1)*(kPi*2/24);
        const Vec3 p{a.origin.x+std::cos(u)*radius,a.origin.y+std::sin(u)*radius,a.origin.z+2};
        const Vec3 q{a.origin.x+std::cos(v)*radius,a.origin.y+std::sin(v)*radius,a.origin.z+2};
        Vec2 x{},y{};
        if (!fx::project_clipped_segment(vm,p,q,width,height,x,y)) continue;
        dl->AddLine(ImVec2(x.x,x.y),ImVec2(y.x,y.y),alpha(col,0.14f*pulse),7);
        dl->AddLine(ImVec2(x.x,x.y),ImVec2(y.x,y.y),alpha(col,0.85f*pulse),1.6f);
    }
}

}  // namespace

void render(ImDrawList* dl, const WorldSnapshot& snap, float width, float height) {
    if (!snap.in_game) { for (auto& state : health_states) state.seen = -10; return; }
    if (!dl || !g_cfg.esp.enabled || !snap.has_view_matrix || !std::isfinite(width) || !std::isfinite(height) || width <= 0 || height <= 0) return;
    const Matrix4x4& vm = snap.view_matrix;

    // Pass 1: Supplies & Common Infected
    for (const auto& a : snap.actors) {
        if (!a.origin.is_finite() || !std::isfinite(a.dist_units)) continue;
        if (a.kind == ActorKind::Supply) {
            if (!g_cfg.esp.show_supplies || a.dist_units > g_cfg.esp.max_supply_dist) continue;
            Vec2 s{};
            if (!world_to_screen(vm, a.origin, width, height, s)) continue;
            const ImU32 col = actor_color(a);
            const float angle = static_cast<float>(ImGui::GetTime()) * 0.65f;
            ImVec2 pts[4];
            for (int i=0;i<4;++i) pts[i] = ImVec2(s.x+std::cos(angle+i*kPi*0.5f)*5,s.y+std::sin(angle+i*kPi*0.5f)*5);
            dl->AddQuad(pts[0],pts[1],pts[2],pts[3],alpha(col,0.18f),5);
            dl->AddQuad(pts[0],pts[1],pts[2],pts[3],col,1.3f);
            char buf[64]{};
            std::snprintf(buf, sizeof(buf), "%s [%.0fm]", a.label, a.dist_units / kUnitsPerMeter);
            pill(dl, ImVec2(s.x + 9, s.y - 11), col, buf, std::clamp(1-a.dist_units/std::max(g_cfg.esp.max_supply_dist,1.0f),0.22f,0.95f));
        } else if (a.kind == ActorKind::CommonInfected) {
            if (!g_cfg.esp.show_commons || a.dist_units > g_cfg.esp.max_common_dist) continue;
            float l = 0, t = 0, r = 0, b = 0;
            if (!compute_screen_box(vm, a, width, height, l, t, r, b)) continue;
            if (g_cfg.esp.show_boxes) draw_corner_box(dl, l, t, r, b, actor_color(a), 1.0f);
        }
    }

    // Pass 2: Survivors, Special Infected, Tank, Witch
    for (const auto& a : snap.actors) {
        if (!a.origin.is_finite() || !std::isfinite(a.dist_units)) continue;
        if (a.kind == ActorKind::Supply || a.kind == ActorKind::CommonInfected) continue;
        if (a.kind == ActorKind::Survivor && !g_cfg.esp.show_survivors) continue;
        if ((a.kind == ActorKind::SpecialInfected || a.kind == ActorKind::Tank || a.kind == ActorKind::Witch) &&
            !g_cfg.esp.show_specials) {
            continue;
        }

        const ImU32 col = actor_color(a);

        if (g_cfg.esp.foot_rings && (a.kind != ActorKind::Survivor || a.pinned)) foot_ring(dl,vm,a,width,height);
        if (g_cfg.esp.show_skeletons && !a.bones.empty()) {
            const ImU32 skel_col = (col & 0x00FFFFFFu) | 0xB8000000u;
            for (const auto& seg : a.bones) {
                Vec2 sa{}, sb{};
                if (fx::project_clipped_segment(vm, seg.a, seg.b, width, height, sa, sb)) {
                    dl->AddLine(ImVec2(sa.x, sa.y), ImVec2(sb.x, sb.y), alpha(col,0.16f), 5.5f);
                    dl->AddLine(ImVec2(sa.x, sa.y), ImVec2(sb.x, sb.y), skel_col, 1.2f);
                }
            }
            if (a.has_head) {
                Vec2 sh{};
                if (world_to_screen(vm, a.head_pos, width, height, sh)) {
                    const float hrad = std::clamp(2200.0f / std::max(a.dist_units, 80.0f), 2.5f, 10.0f);
                    dl->AddCircle(ImVec2(sh.x, sh.y), hrad+2, alpha(col,0.20f), 20, 4);
                    dl->AddCircle(ImVec2(sh.x, sh.y), hrad+2, skel_col, 20, 1);
                    dl->AddCircle(ImVec2(sh.x, sh.y), hrad, IM_COL32(225,245,255,220), 20, 1);
                }
            }
        }

        float l = 0, t = 0, r = 0, b = 0;
        if (!compute_screen_box(vm, a, width, height, l, t, r, b)) continue;

        if (g_cfg.esp.show_boxes) {
            draw_corner_box(dl, l, t, r, b, col, (a.kind == ActorKind::Tank) ? 2.2f : 1.6f);
        }
        if (g_cfg.esp.show_healthbar && a.kind != ActorKind::Witch) {
            draw_health_bar(dl, l, t, b, a);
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
        const float fade = std::clamp(1.0f-a.dist_units/5000.0f,0.35f,0.95f);
        const ImVec2 ts = ImGui::CalcTextSize(tag);
        pill(dl, ImVec2(std::clamp((l+r-ts.x-18)*0.5f,2.0f,std::max(2.0f,width-ts.x-20)),
            std::max(2.0f,t-ts.y-12)), col, tag, fade);
    }
}

}  // namespace suite::esp
