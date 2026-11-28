#include "radar.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "../../third_party/imgui/imgui.h"
#include "../core/config.hpp"

namespace suite::radar {

void render(const WorldSnapshot& snap) {
    if (!g_cfg.radar.enabled) return;

    const float sz = std::clamp(g_cfg.radar.size_px, 150.0f, 420.0f);
    ImGui::SetNextWindowPos(ImVec2(16.0f, 70.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(sz, sz + 26.0f), ImGuiCond_Always);

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoCollapse |
        (g_cfg.ui.menu_open ? 0 : ImGuiWindowFlags_NoInputs);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.055f, 0.075f, 0.115f, g_cfg.radar.bg_alpha));
    ImGui::PushStyleColor(ImGuiCol_TitleBg, ImVec4(0.045f, 0.062f, 0.098f, 0.95f));
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, ImVec4(0.055f, 0.080f, 0.125f, 0.98f));
    if (ImGui::Begin("Radar##L4D2Radar", nullptr, flags)) {
        const ImVec2 win_pos = ImGui::GetWindowPos();
        const ImVec2 win_sz = ImGui::GetWindowSize();
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const float radius = std::min(avail.x, avail.y) * 0.5f - 8.0f;
        const ImVec2 center(p0.x + avail.x * 0.5f, p0.y + avail.y * 0.5f);
        ImDrawList* dl = ImGui::GetWindowDrawList();

        // Top subtle cyan accent line
        dl->AddRectFilled(win_pos, ImVec2(win_pos.x + win_sz.x, win_pos.y + 2.0f), IM_COL32(56, 189, 248, 220));

        // Rings & FOV cone
        for (int r = 1; r <= 3; ++r) {
            dl->AddCircle(center, radius * (static_cast<float>(r) / 3.0f), IM_COL32(45, 58, 80, 170), 48, 1.0f);
        }
        dl->AddLine(ImVec2(center.x - radius, center.y), ImVec2(center.x + radius, center.y), IM_COL32(40, 52, 72, 160));
        dl->AddLine(ImVec2(center.x, center.y - radius), ImVec2(center.x, center.y + radius), IM_COL32(40, 52, 72, 160));
        const float fov_d = radius * 0.7071f;
        dl->AddLine(center, ImVec2(center.x - fov_d, center.y - fov_d), IM_COL32(65, 115, 165, 130));
        dl->AddLine(center, ImVec2(center.x + fov_d, center.y - fov_d), IM_COL32(65, 115, 165, 130));

        if (snap.in_game) {
            const float scale = radius / std::max(g_cfg.radar.range_units, 400.0f);
            const float yaw_rad = deg2rad(snap.local_yaw);
            const float fx = std::cos(yaw_rad);
            const float fy = std::sin(yaw_rad);
            const float rx = std::sin(yaw_rad);
            const float ry = -std::cos(yaw_rad);

            auto project = [&](const Vec3& pos) -> ImVec2 {
                const float dx = pos.x - snap.local_origin.x;
                const float dy = pos.y - snap.local_origin.y;
                const float fwd = dx * fx + dy * fy;
                const float right = dx * rx + dy * ry;
                float px = right * scale;
                float py = -fwd * scale;
                const float dist = std::hypot(px, py);
                if (dist > radius) {
                    px *= (radius / dist);
                    py *= (radius / dist);
                }
                return ImVec2(center.x + px, center.y + py);
            };

            auto draw_diamond = [&](ImVec2 c, float r, ImU32 fill, ImU32 border) {
                ImVec2 pts[4] = {{c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y}};
                dl->AddQuadFilled(pts[0], pts[1], pts[2], pts[3], fill);
                dl->AddQuad(pts[0], pts[1], pts[2], pts[3], border, 1.0f);
            };

            // Pass 1: Supplies & Commons
            for (const auto& a : snap.actors) {
                if (a.kind == ActorKind::Supply && g_cfg.radar.show_supplies && a.dist_units <= g_cfg.radar.range_units) {
                    const ImVec2 pt = project(a.origin);
                    dl->AddRectFilled(ImVec2(pt.x - 2.5f, pt.y - 2.5f), ImVec2(pt.x + 2.5f, pt.y + 2.5f), IM_COL32(70, 210, 230, 220));
                } else if (a.kind == ActorKind::CommonInfected && g_cfg.radar.show_commons && a.dist_units <= g_cfg.radar.range_units) {
                    const ImVec2 pt = project(a.origin);
                    dl->AddCircleFilled(pt, 2.5f, IM_COL32(215, 65, 65, 190));
                }
            }

            // Pass 2: Survivors & Specials
            for (const auto& a : snap.actors) {
                if (a.kind == ActorKind::Supply || a.kind == ActorKind::CommonInfected) continue;
                const ImVec2 pt = project(a.origin);
                if (a.kind == ActorKind::Survivor) {
                    const ImU32 fill = a.pinned ? IM_COL32(255, 65, 65, 245)
                                                : (a.incap ? IM_COL32(255, 200, 50, 245) : IM_COL32(60, 230, 120, 245));
                    dl->AddCircleFilled(pt, 4.5f, fill);
                    dl->AddCircle(pt, 4.5f, IM_COL32(255, 255, 255, 200));
                } else if (a.kind == ActorKind::Tank) {
                    draw_diamond(pt, 7.0f, IM_COL32(240, 35, 55, 250), IM_COL32(255, 230, 230, 250));
                    dl->AddText(ImVec2(pt.x + 8.0f, pt.y - 6.0f), IM_COL32(255, 110, 120, 255), "TANK");
                } else if (a.kind == ActorKind::Witch) {
                    draw_diamond(pt, 5.5f, IM_COL32(225, 70, 245, 245), IM_COL32(255, 220, 255, 245));
                    dl->AddText(ImVec2(pt.x + 7.0f, pt.y - 6.0f), IM_COL32(245, 150, 255, 255), "W");
                } else {
                    draw_diamond(pt, 5.0f, IM_COL32(255, 135, 35, 245), IM_COL32(255, 235, 200, 240));
                }
            }
        }

        // Local triangle
        dl->AddTriangleFilled(
            ImVec2(center.x, center.y - 6.5f),
            ImVec2(center.x + 5.0f, center.y + 5.0f),
            ImVec2(center.x - 5.0f, center.y + 5.0f),
            IM_COL32(70, 230, 255, 255));
    }
    ImGui::End();
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(2);
}

}  // namespace suite::radar
