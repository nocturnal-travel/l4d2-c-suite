#include "menu.hpp"

#include <algorithm>
#include <cstdio>

#include "../../third_party/imgui/imgui.h"
#include "../core/config.hpp"
#include "../features/fastuse.hpp"
#include "../features/fx.hpp"

namespace suite::ui {
namespace {

constexpr ImU32 kAccentU32    = IM_COL32(56, 189, 248, 255);   // #38BDF8
constexpr ImU32 kAccentDimU32 = IM_COL32(56, 189, 248, 70);
constexpr ImVec4 kAccentVec   = ImVec4(0.22f, 0.74f, 0.97f, 1.00f);
constexpr ImVec4 kMutedText   = ImVec4(0.54f, 0.61f, 0.72f, 1.00f);
constexpr ImVec4 kCardBg      = ImVec4(0.075f, 0.098f, 0.145f, 0.94f);
constexpr ImVec4 kSidebarBg   = ImVec4(0.047f, 0.063f, 0.098f, 1.00f);

int g_active_tab = 0;

void hover_tip(const char* zh_desc) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(9.0f, 6.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 5.0f);
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.055f, 0.075f, 0.115f, 0.96f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.22f, 0.74f, 0.97f, 0.40f));
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(260.0f);
        ImGui::TextUnformatted(zh_desc);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(2);
    }
}

void begin_card(const char* id, const char* header, float height = 0.0f) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kCardBg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));
    ImGui::BeginChild(id, ImVec2(0.0f, height), true, ImGuiWindowFlags_None);
    ImGui::TextColored(kAccentVec, "%s", header);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
}

void end_card() {
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

bool sidebar_button(const char* label, const char* tip, bool selected) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = 34.0f;

    ImGui::PushID(label);
    const bool clicked = ImGui::InvisibleButton("##nav", ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();

    if (selected) {
        dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), IM_COL32(56, 189, 248, 28), 5.0f);
        dl->AddRectFilled(ImVec2(pos.x, pos.y + 6.0f), ImVec2(pos.x + 3.0f, pos.y + h - 6.0f), kAccentU32, 1.5f);
    } else if (hovered) {
        dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), IM_COL32(255, 255, 255, 14), 5.0f);
    }

    const ImVec2 tsz = ImGui::CalcTextSize(label);
    const ImU32 tcol = selected ? IM_COL32(238, 246, 255, 255)
                                : (hovered ? IM_COL32(205, 220, 238, 255) : IM_COL32(142, 158, 182, 255));
    dl->AddText(ImVec2(pos.x + 14.0f, pos.y + (h - tsz.y) * 0.5f), tcol, label);
    hover_tip(tip);
    return clicked;
}

void render_ragebot_page() {
    // Compact top telemetry & preset bar
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kCardBg);
    ImGui::BeginChild("rage_bar", ImVec2(0.0f, 44.0f), true, ImGuiWindowFlags_NoScrollbar);
    ImGui::Checkbox("Master Enable", &g_cfg.aim.enabled);
    hover_tip("启用自瞄与弹道核心引擎");
    ImGui::SameLine(0.0f, 14.0f);
    ImGui::Checkbox("Pause [F6]", &g_cfg.aim.paused);
    hover_tip("临时暂停自瞄（快捷键 F6）");
    ImGui::SameLine(0.0f, 20.0f);
    if (ImGui::Button("Rage Preset", ImVec2(96.0f, 24.0f))) {
        g_cfg.apply_rage_preset();
    }
    hover_tip("应用大陀螺全自动 Rage 预设");
    ImGui::SameLine(0.0f, 8.0f);
    if (ImGui::Button("Legit Preset", ImVec2(96.0f, 24.0f))) {
        g_cfg.apply_legit_preset();
    }
    hover_tip("应用低 FOV 平滑自然 Legit 预设");
    ImGui::SameLine(0.0f, 16.0f);
    ImGui::TextColored(kMutedText, "Spread %.2f°  |  Pred %s  |  pSilent %s",
                       g_cfg.stats.predicted_spread_deg,
                       g_cfg.stats.prediction_ok ? "OK" : "OFF",
                       g_cfg.stats.psilent_active ? "ON" : "OFF");
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::Spacing();

    if (ImGui::BeginTable("rage_grid", 2, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextColumn();
        begin_card("card_ballistics", "BALLISTICS & HITSCAN", 242.0f);
        ImGui::Checkbox("Silent Aim", &g_cfg.aim.silent);
        hover_tip("静默瞄准：本地镜头不晃动，仅在指令包内锁敌");
        ImGui::SameLine(145.0f);
        ImGui::Checkbox("pSilent", &g_cfg.aim.psilent);
        hover_tip("发包静默：开火帧通过 bSendPacket 扼包隐藏瞬间甩枪");

        ImGui::Checkbox("Engine Prediction", &g_cfg.aim.engine_prediction);
        hover_tip("完整引擎预测（SetupMove + ProcessMovement + UpdateSpread）");
        ImGui::Checkbox("No-Spread", &g_cfg.aim.no_spread);
        hover_tip("基于 SharedRandomFloat 的精准反散布抵消");
        ImGui::SameLine(145.0f);
        ImGui::Checkbox("Shotgun Cluster", &g_cfg.aim.shotgun_cluster);
        hover_tip("霰弹枪多弹丸落点簇中心最优偏移");

        ImGui::Checkbox("No-Recoil", &g_cfg.aim.no_recoil);
        hover_tip("抵消预测后的 PunchAngle 实际枪口上抬");
        ImGui::SameLine(145.0f);
        ImGui::Checkbox("No Visual Recoil", &g_cfg.aim.no_visual_recoil);
        hover_tip("渲染阶段屏蔽镜头后坐力抖动");

        ImGui::Checkbox("SetupBones 360°", &g_cfg.aim.force_setup_bones);
        hover_tip("强制重建离屏与背后目标的实时骨骼矩阵");
        ImGui::Checkbox("Multipoint", &g_cfg.aim.multipoint);
        hover_tip("扫描 Hitbox 中心与边缘多点以打击掩体露头目标");
        if (g_cfg.aim.multipoint) {
            ImGui::SameLine(145.0f);
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::SliderFloat("##mp_scale", &g_cfg.aim.multipoint_scale, 0.25f, 0.85f, "Scale %.2f");
            hover_tip("多点外扩缩放比例（0.25–0.85）");
        }

        ImGui::Checkbox("Autowall", &g_cfg.aim.autowall);
        hover_tip("自动穿透普感尸群与薄木板/铁网/玻璃等可穿掩体");
        ImGui::SameLine(145.0f);
        ImGui::Checkbox("Visibility Check", &g_cfg.aim.vis_check);
        hover_tip("射线可见性检测（与 Autowall 配合使用）");

        ImGui::Checkbox("LagComp Align", &g_cfg.aim.lagcomp_align);
        hover_tip("将 cmd->tick_count 与目标模拟时间 + Lerp 对齐");
        end_card();

        ImGui::Spacing();

        begin_card("card_weapon", "WEAPON & CYCLE", 136.0f);
        ImGui::Checkbox("Melee Aimbot", &g_cfg.aim.melee_aimbot);
        hover_tip("近战武器 360° 自动锁敌挥砍");
        ImGui::SameLine(145.0f);
        ImGui::Checkbox("Auto-Pistol", &g_cfg.aim.auto_pistol);
        hover_tip("按住左键自动连发手枪与马格南");

        ImGui::Checkbox("Instant Reload", &g_cfg.aim.auto_reload_instant);
        hover_tip("空弹夹精确帧立即换弹，跳过 0.15s 干响惩罚");
        ImGui::SameLine(145.0f);
        ImGui::Checkbox("Shotgun Interrupt", &g_cfg.aim.shotgun_interrupt_reload);
        hover_tip("霰弹枪装弹中遇敌立刻打断并射击（装进 >=1 发即可）");

        ImGui::Checkbox("Fast Cycle Q-Q", &g_cfg.aim.fast_melee_qq);
        hover_tip("近战挥砍与栓动狙击（AWP/Scout）自动 Q-Q 取消后摇");
        ImGui::SameLine(145.0f);
        ImGui::Checkbox("Reload Cancel", &g_cfg.aim.fast_reload_cancel);
        hover_tip("弹夹刚补满瞬间自动 Q-Q 跳过剩余收枪动画");
        end_card();

        ImGui::TableNextColumn();
        begin_card("card_trigger", "TARGETING & TRIGGER", 242.0f);
        ImGui::Checkbox("Auto-Fire", &g_cfg.aim.auto_fire);
        hover_tip("发现可命中目标时自动开火");
        ImGui::SameLine(145.0f);
        ImGui::Checkbox("On-Fire Only", &g_cfg.aim.on_fire_only);
        hover_tip("关闭自动开火时，仅在手动开火帧触发锁敌");

        ImGui::Checkbox("Alt Key (Mouse5)", &g_cfg.aim.use_alt_key);
        hover_tip("仅在按住鼠标侧键5时激活自瞄");

        static const char* kHitboxes[] = {"Head", "Chest", "Smart Hitscan"};
        static const char* kPriorities[] = {"FOV", "Threat / Distance"};
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::Combo("##hitbox", &g_cfg.aim.hitbox_mode, kHitboxes, 3);
        hover_tip("瞄准部位：锁头 / 锁胸 / 智能多部位（特感锁头，Boss锁胸）");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::Combo("##prio", &g_cfg.aim.priority_mode, kPriorities, 2);
        hover_tip("目标排序：准星夹角最小 / 距离与威胁度优先");

        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderFloat("##fov", &g_cfg.aim.fov, 1.0f, 180.0f, "FOV  %.1f°");
        hover_tip("最大索敌视场角（180° 为全向 360° 锁敌）");
        if (!g_cfg.aim.silent) {
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::SliderFloat("##smooth", &g_cfg.aim.smooth, 1.0f, 20.0f, "Smooth  %.1f");
            hover_tip("非静默模式下的镜头平滑度");
        }
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderFloat("##maxdist", &g_cfg.aim.max_dist, 400.0f, 4500.0f, "Range  %.0f u");
        hover_tip("最大索敌距离（Source 单位）");

        ImGui::Checkbox("Specials", &g_cfg.aim.target_specials);
        hover_tip("锁定特殊感染者");
        ImGui::SameLine(100.0f);
        ImGui::Checkbox("Tank", &g_cfg.aim.target_tank);
        hover_tip("锁定 Tank");
        ImGui::SameLine(175.0f);
        ImGui::Checkbox("Witch", &g_cfg.aim.target_witch);
        hover_tip("锁定 Witch");
        ImGui::Checkbox("Commons", &g_cfg.aim.target_commons);
        hover_tip("锁定普通感染者");
        ImGui::SameLine(145.0f);
        ImGui::Checkbox("Enraged Witch Only", &g_cfg.aim.witch_only_enraged);
        hover_tip("仅在 Witch 已被激怒后才锁定，避免误触");
        end_card();

        ImGui::Spacing();

        begin_card("card_safety", "TACTICAL FILTERS", 136.0f);
        ImGui::Checkbox("Anti Friendly-Fire", &g_cfg.aim.anti_friendly_fire);
        hover_tip("弹道射线检测到队友阻挡时自动停火，防止友伤");
        ImGui::Checkbox("Rescue Pinned First", &g_cfg.aim.rescue_pinned_first);
        hover_tip("正在控制队友的特感（舌头/猎手/猴/牛）享有最高优先级");
        ImGui::Checkbox("Hold Close Boomer", &g_cfg.aim.avoid_close_boomer);
        hover_tip("Boomer 距离小于 135u 时停火，避免贴脸炸胆汁");
        end_card();

        ImGui::EndTable();
    }
}

void render_antiaim_page() {
    if (ImGui::BeginTable("aa_grid", 2, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextColumn();
        begin_card("card_aa_angles", "ANTI-AIM", 300.0f);
        ImGui::Checkbox("Enable Anti-Aim", &g_cfg.aa.enabled);
        hover_tip("启用非开火帧大陀螺 / 偏转视角（不影响本地镜头与移动）");

        static const char* kPitchModes[] = {"Pitch: Off", "Pitch: Down (+89°)", "Pitch: Up (-89°)", "Pitch: Zero (0°)"};
        static const char* kYawModes[] = {"Yaw: Off", "Yaw: Spinbot", "Yaw: Fast Jitter", "Yaw: Backward Jitter"};
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::Combo("##aa_pitch", &g_cfg.aa.pitch_mode, kPitchModes, 4);
        hover_tip("服务端俯仰角模式");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::Combo("##aa_yaw", &g_cfg.aa.yaw_mode, kYawModes, 4);
        hover_tip("服务端偏航角旋转/抖动模式");

        if (g_cfg.aa.yaw_mode == 1) {
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::SliderFloat("##spin", &g_cfg.aa.spin_speed, 5.0f, 95.0f, "Spin  %.1f°/tick");
            hover_tip("每 Tick 陀螺旋转角速度");
        } else if (g_cfg.aa.yaw_mode >= 2) {
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::SliderFloat("##jitter", &g_cfg.aa.jitter_range, 15.0f, 180.0f, "Jitter  %.0f°");
            hover_tip("左右抖动幅度");
        }
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderInt("##fakelag", &g_cfg.aa.fakelag_choke, 0, 6, "FakeLag  %d ticks");
        hover_tip("非开火帧额外扼包数量（0 表示关闭）");

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::TextColored(kMutedText, "Real Pitch: %.1f°   |   Real Yaw: %.1f°",
                           g_cfg.stats.aa_real_pitch, g_cfg.stats.aa_real_yaw);
        ImGui::TextColored(kMutedText, "Choked Packets: %d", g_cfg.stats.choked_ticks);
        end_card();

        ImGui::TableNextColumn();
        begin_card("card_aa_cam", "CAMERA & DEBUG OVERLAY", 300.0f);
        ImGui::Checkbox("Thirdperson [F5]", &g_cfg.aa.thirdperson);
        hover_tip("开启第三人称视角并实时镜像大陀螺姿态（快捷键 F5）");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderFloat("##tpdist", &g_cfg.aa.thirdperson_dist, 60.0f, 220.0f, "Distance  %.0f u");
        hover_tip("第三人称镜头后拉距离（带墙体防穿模检测）");

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::Checkbox("FOV Circle", &g_cfg.aim.draw_fov);
        hover_tip("在准星周围绘制自瞄 FOV 范围圈（FOV < 80° 时显示）");
        ImGui::Checkbox("Target Line", &g_cfg.aim.draw_target_line);
        hover_tip("从屏幕中心绘制连线至当前锁定目标");
        ImGui::Checkbox("Aim Point & PEN Tag", &g_cfg.dbg.show_aim_point);
        hover_tip("显示精确命中落点与穿墙穿透次数标记");
        ImGui::Checkbox("Hitbox Spheres", &g_cfg.dbg.show_hitboxes);
        hover_tip("在目标身上绘制扫描到的 3D Hitbox 调试球体");
        ImGui::Checkbox("AA Yaw Compass", &g_cfg.dbg.show_aa_indicator);
        hover_tip("在准星旁显示当前服务端真实朝向指针");
        end_card();

        ImGui::EndTable();
    }
}

void render_visuals_page() {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(6,5));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,ImVec2(6,3));
    if (ImGui::BeginTable("vis_grid", 2, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextColumn();
        begin_card("card_esp_filter", "ESP ENTITIES", 246);
        ImGui::Checkbox("Enable ESP", &g_cfg.esp.enabled);
        ImGui::Checkbox("Survivors", &g_cfg.esp.show_survivors);
        ImGui::Checkbox("Specials & Bosses", &g_cfg.esp.show_specials);
        ImGui::Checkbox("Common Infected", &g_cfg.esp.show_commons);
        ImGui::Checkbox("Supplies & Weapons", &g_cfg.esp.show_supplies);
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderFloat("##sup_dist", &g_cfg.esp.max_supply_dist,400,3500,"Supply Range %.0f u");
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderFloat("##com_dist", &g_cfg.esp.max_common_dist,400,2500,"Common Range %.0f u");
        end_card();
        ImGui::Spacing();
        begin_card("card_world_fx", "WORLD & CAMERA", 168);
        static const char* modes[] = {"Lighting: Default","Lighting: Clear Boost","Lighting: Fullbright","Lighting: Cyberpunk Night"};
        ImGui::SetNextItemWidth(-1);
        ImGui::Combo("##maplight",&g_cfg.esp.map_light_mode,modes,4);
        hover_tip("Default / Clear Boost / Fullbright / Cyberpunk Night: darker lighting, no fog, subtle blue-purple edges.");
        ImGui::Checkbox("Override FOV",&g_cfg.esp.override_fov);
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderFloat("##camfov",&g_cfg.esp.camera_fov,75,135,"Camera FOV %.0f deg");
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderFloat("##vmfov",&g_cfg.esp.viewmodel_fov,51,95,"Viewmodel FOV %.0f deg");
        end_card();
        ImGui::TableNextColumn();
        begin_card("card_esp_style", "ELEMENTS & COLORS", 416);
        ImGui::Checkbox("Boxes",&g_cfg.esp.show_boxes);
        ImGui::SameLine(130);
        ImGui::Checkbox("Health Bar",&g_cfg.esp.show_healthbar);
        static const char* boxes[] = {"Corner Glow","Full Rounded Glow","Minimal Bracket"};
        ImGui::TextUnformatted("Box style");
        ImGui::SetNextItemWidth(-1);
        ImGui::Combo("##boxstyle",&g_cfg.esp.box_style,boxes,3);
        ImGui::Checkbox("Gradient Fill",&g_cfg.esp.box_fill);
        ImGui::SameLine(130);
        ImGui::Checkbox("Foot Rings",&g_cfg.esp.foot_rings);
        hover_tip("Ground rings for Specials, Tank, Witch and pinned Survivors.");
        ImGui::Checkbox("Skeleton",&g_cfg.esp.show_skeletons);
        ImGui::SameLine(130);
        ImGui::Checkbox("Snaplines",&g_cfg.esp.show_snaplines);
        ImGui::Separator();
        ImGui::ColorEdit4("Survivor",g_cfg.esp.col_survivor,ImGuiColorEditFlags_NoInputs);
        ImGui::SameLine(130);
        ImGui::ColorEdit4("Special",g_cfg.esp.col_special,ImGuiColorEditFlags_NoInputs);
        ImGui::ColorEdit4("Tank",g_cfg.esp.col_tank,ImGuiColorEditFlags_NoInputs);
        ImGui::SameLine(130);
        ImGui::ColorEdit4("Witch",g_cfg.esp.col_witch,ImGuiColorEditFlags_NoInputs);
        ImGui::ColorEdit4("Common",g_cfg.esp.col_common,ImGuiColorEditFlags_NoInputs);
        ImGui::SameLine(130);
        ImGui::ColorEdit4("Supply",g_cfg.esp.col_supply,ImGuiColorEditFlags_NoInputs);
        ImGui::Spacing();
        ImGui::TextColored(kMutedText,"Health: smooth + damage trail");
        ImGui::TextColored(kMutedText,"Skeleton: glow + head rings");
        end_card();
        ImGui::EndTable();
    }
    ImGui::PopStyleVar(2);
}

void render_fx_page() {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(6,4));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,ImVec2(6,3));
    if (ImGui::BeginTable("fx_grid", 2, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextColumn();
        begin_card("card_fx_vis", "VISUAL EFFECTS", 412.0f);
        ImGui::Checkbox("Kill Beam",&g_cfg.fx.kill_beam);
        hover_tip("0.55-second neon columns for Special, Tank, Witch and headshot kills.");
        ImGui::Checkbox("Dynamic Crosshair",&g_cfg.fx.custom_crosshair);
        ImGui::Checkbox("Velocity HUD",&g_cfg.fx.velocity_hud);
        ImGui::Checkbox("3D Bullet Tracers", &g_cfg.fx.bullet_tracers);
        hover_tip("开火时绘制发光 3D 霓虹激光弹道与命中星芒（自瞄与手动均生效）");
        ImGui::Checkbox("Kill Shockwave & Sparks", &g_cfg.fx.kill_shockwave);
        hover_tip("击杀丧尸时在 3D 死亡位置炸出霓虹冲击波环与物理火花粒子（特感/Boss 双环爆发）");
        ImGui::Checkbox("Floating Kill Tags", &g_cfg.fx.kill_tags);
        hover_tip("击杀位置升起 3D 霓虹飘字（HEADSHOT! / HUNTER / TANK SLAIN!）");
        ImGui::Checkbox("Crosshair Hitmarker", &g_cfg.fx.hitmarker);
        hover_tip("命中/击杀时准星中心弹出动态扩展 X 标记（爆头/特感红金强化）");
        ImGui::Checkbox("Kill Edge Glow", &g_cfg.fx.kill_edge_glow);
        hover_tip("击杀瞬间屏幕四周微闪半透明霓虹辉光，不遮挡中心视野");
        ImGui::Checkbox("Kill Streak & Feed", &g_cfg.fx.kill_banner);
        hover_tip("准星下方显示连杀横幅（DOUBLE KILL -> GODLIKE!）与右上角击杀播报");
        ImGui::Checkbox("Off-Screen Threat Arrows", &g_cfg.fx.offscreen_arrows);
        hover_tip("在准星外圈绘制指向视野外特感/Tank/Witch 的方向预警箭头");

        ImGui::Separator();

        ImGui::Checkbox("Rainbow RGB Mode", &g_cfg.fx.rainbow_mode);
        hover_tip("弹道与击杀特效启用彩虹流光循环配色");

        ImGui::ColorEdit4("Tracer Color", g_cfg.fx.col_tracer, ImGuiColorEditFlags_NoInputs);
        hover_tip("3D 激光弹道自定义颜色");
        ImGui::SameLine(130.0f);
        ImGui::ColorEdit4("Kill FX Color", g_cfg.fx.col_kill, ImGuiColorEditFlags_NoInputs);
        hover_tip("击杀冲击波与粒子自定义主色");
        end_card();

        ImGui::TableNextColumn();
        begin_card("card_fx_audio", "AUDIO FEEDBACK", 412.0f);
        ImGui::Checkbox("Enable Kill Sound", &g_cfg.fx.sound_enabled);
        hover_tip("击杀丧尸时播放内置零延迟合成音效（无需外部音频文件）");

        static const char* kSoundStyles[] = {
            "Style: Skeet Metallic",
            "Style: Valorant Crystal",
            "Style: Retro Arcade",
            "Style: Heavy Bass"
        };
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::Combo("##fx_style", &g_cfg.fx.sound_style, kSoundStyles, 4);
        hover_tip("选择击杀音效风格（清脆金属 / 瓦罗兰特水晶和弦 / 复古金币 / 重低音冲击）");

        ImGui::Checkbox("Ascending Combo Pitch", &g_cfg.fx.combo_pitch);
        hover_tip("连杀时按五声音阶逐级升调（连杀越爽音调越高）");

        float volume_percent = g_cfg.fx.sound_volume * 100.0f;
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::SliderFloat("##fx_vol", &volume_percent, 10.0f, 100.0f, "Volume  %.0f%%",
                               ImGuiSliderFlags_AlwaysClamp)) {
            g_cfg.fx.sound_volume = volume_percent / 100.0f;
        }
        hover_tip("击杀音效音量");

        ImGui::Separator();

        ImGui::Checkbox("Mute Gunshots", &g_cfg.fx.mute_gunshots);
        hover_tip("精准屏蔽全部武器开火枪声（保留特感提示音、换弹声与内置击杀音效）");
        ImGui::SameLine(130.0f);
        ImGui::Checkbox("Local Only", &g_cfg.fx.mute_local_only);
        hover_tip("勾选后仅屏蔽自己的枪声，保留队友枪声");
        ImGui::TextColored(kMutedText, "Sound Hook: %s", g_cfg.stats.sound_hooked ? "ACTIVE" : "OFF");

        ImGui::Separator();

        if (ImGui::Button("Test Kill Sound", ImVec2(126.0f, 28.0f))) {
            fx::play_preview_sound(false);
        }
        hover_tip("立刻试听当前风格的普通击杀音效");
        ImGui::SameLine(0.0f, 8.0f);
        if (ImGui::Button("Test Boss / HS", ImVec2(-1.0f, 28.0f))) {
            fx::play_preview_sound(true);
        }
        hover_tip("立刻试听爆头 / 特感 / Boss 终结和弦音效");

        ImGui::TextWrapped("Built-in kill audio. Rainbow also colors the dynamic crosshair.");
        end_card();

        ImGui::EndTable();
    }
    ImGui::PopStyleVar(2);
}

void render_movement_page() {
    static const char* kHotkeys[] = {
        "Key: Left Shift", "Key: Mouse4", "Key: CapsLock", "Key: Left Alt", "Key: V"
    };

    if (ImGui::BeginTable("move_grid", 2, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextColumn();
        begin_card("card_move_air", "AIR CONTROL", 214.0f);
        ImGui::Checkbox("Bunnyhop [F7]", &g_cfg.move.bhop_enabled);
        hover_tip("按住空格完美落地起跳（含起跳帧加速，快捷键 F7）");
        ImGui::Checkbox("Auto-Strafe [F8]", &g_cfg.move.auto_strafe);
        hover_tip("全向解析空中加速与转向（仅跳跃/腾空连跳时生效，不影响直走，快捷键 F8）");
        static const char* kStrafeModes[] = {"Mode: Omni-Directional", "Mode: Speed Focus (90°)"};
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::Combo("##strafemode", &g_cfg.move.strafe_mode, kStrafeModes, 2);
        hover_tip("零掉速全向空中甩尾 / 纯 90° 直线加速");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderFloat("##aggr", &g_cfg.move.strafe_aggressiveness, 0.0f, 1.0f, "Turn Authority  %.2f");
        hover_tip("零掉速转向力度（1.0 = 满额高速甩尾，0.0 = 纯 90° 加速）");
        ImGui::Checkbox("Crouch-Bhop", &g_cfg.move.crouch_bhop);
        hover_tip("空中自动下蹲抬脚越障（默认关闭，台阶/斜坡建议关闭防掉速）");
        end_card();

        ImGui::Spacing();

        begin_card("card_move_util", "GROUND & UTILITY", 196.0f);
        ImGui::Checkbox("Ground Pre-Strafe", &g_cfg.move.ground_prestrafe);
        hover_tip("地面大幅度转向（>2.5°/tick）时辅助切角（默认关闭，保证笔直走路）");
        ImGui::SameLine(145.0f);
        ImGui::Checkbox("Fast Stop", &g_cfg.move.fast_stop);
        hover_tip("松开方向键瞬间反拉急停，消除高速滑行惯性");
        ImGui::Checkbox("Anti-Slow", &g_cfg.move.anti_slow);
        hover_tip("受击减速/红血跛行/泥水/抱油桶时自动连跳空速绕过减速");
        ImGui::SameLine(145.0f);
        ImGui::Checkbox("Fast-Ladder", &g_cfg.move.fast_ladder);
        hover_tip("45° 斜角静默极速爬梯（约 1.41× 速度）");
        ImGui::Checkbox("EdgeJump [F9]", &g_cfg.move.edge_jump);
        hover_tip("按住左 Alt 在平台边缘精确起跳（快捷键 F9）");
        ImGui::Separator();
        ImGui::Checkbox("Silent Auto-Revive", &g_cfg.move.auto_revive);
        hover_tip("进入倒地/挂边队友最大合法交互半径时，360° 静默拉起（不晃镜头，跳跃/右键随时打断）");
        ImGui::Checkbox("Use/Heal Latch", &g_cfg.move.use_heal_latch);
        hover_tip("点一下 E 拉人或点一下打包/电击器即自动维持至完成（跳跃/推搡/切枪立刻取消）");
        ImGui::SameLine(145.0f);
        ImGui::Checkbox("Instant Swap", &g_cfg.move.finish_weapon_swap);
        hover_tip("救人或打包/吃药结束的精确同一 Tick 自动切回主武器，消除收手空窗");
        end_card();

        ImGui::Spacing();

        begin_card("card_move_host", "HOST RULES", 150.0f);
        ImGui::Checkbox("Fast Use (Host)", &g_cfg.move.fast_use);
        hover_tip("仅本地主机生效：直接缩放服务端 use 动作时长（医疗包/电击器/救人/弹药包/升级包/油桶/可乐），不依赖发包");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderFloat("##fastuse_mult", &g_cfg.move.fast_use_mult, 1.0f, 20.0f, "Use Speed  %.1fx");
        hover_tip("服务端动作时长 = 原始值 ÷ 倍率（下限 0.10s）；对本地主机全体幸存者生效，关闭或卸载自动还原");
        ImGui::TextColored(kMutedText, "Server: %s   |   Scaled: %d cvars",
                           fastuse::is_host() ? "LOCAL HOST" : "NOT HOST",
                           g_cfg.stats.fast_use_count);
        end_card();

        ImGui::TableNextColumn();
        begin_card("card_move_speed", "SPEED & ENGINE", 316.0f);
        ImGui::Checkbox("Speedhack", &g_cfg.move.speedhack_enabled);
        hover_tip("连续多帧模拟引擎移动加速（支持 1.05x 微调至 8.00x 全速）");
        ImGui::SameLine(145.0f);
        ImGui::Checkbox("Always On", &g_cfg.move.speedhack_always_on);
        hover_tip("常驻开启倍速（关闭时按住下方热键触发）");

        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderFloat("##spdfactor", &g_cfg.move.speedhack_factor, 1.05f, 8.00f, "Multiplier  %.2fx");
        hover_tip("引擎倍速倍率（1.05x 微提速 - 8.00x 高倍速）");

        if (!g_cfg.move.speedhack_always_on) {
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::Combo("##spdkey", &g_cfg.move.speedhack_key, kHotkeys, 5);
            hover_tip("按住此键触发倍速（默认 Left Shift）");
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::Checkbox("AirStuck", &g_cfg.move.airstuck_enabled);
        hover_tip("按住热键定格在空中（躲避冲撞、落石或悬空滞留）");
        ImGui::SameLine(145.0f);
        ImGui::Checkbox("Air Only", &g_cfg.move.airstuck_air_only);
        hover_tip("仅在离地腾空状态下允许定格");

        if (g_cfg.move.airstuck_enabled) {
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::Combo("##askey", &g_cfg.move.airstuck_key, kHotkeys, 5);
            hover_tip("AirStuck 触发热键（默认 V）");
        }

        ImGui::Spacing();
        const char* st_str = g_cfg.stats.speedhack_active
            ? "BOOST"
            : (g_cfg.stats.airstuck_active ? "STUCK" : "NORMAL");
        ImGui::TextColored(kMutedText, "CL_Move Hook: %s   |   State: %s",
                           g_cfg.stats.cl_move_hooked ? "ACTIVE" : "OFF", st_str);
        end_card();

        ImGui::Spacing();

        begin_card("card_move_meter", "SPEED TELEMETRY", 94.0f);
        const float spd = g_cfg.stats.speed_2d;
        char spd_buf[64]{};
        std::snprintf(spd_buf, sizeof(spd_buf), "%.1f u/s  (Peak %.0f)", spd, g_cfg.stats.peak_speed_2d);
        ImGui::ProgressBar(std::clamp(spd / 550.0f, 0.0f, 1.0f), ImVec2(-106.0f, 22.0f), spd_buf);
        ImGui::SameLine(0.0f, 8.0f);
        if (ImGui::Button("Reset Peak", ImVec2(98.0f, 22.0f))) {
            g_cfg.stats.peak_speed_2d = 0.0f;
        }
        hover_tip("重置本局历史最高地速记录");
        end_card();

        ImGui::EndTable();
    }
}

void render_radar_page() {
    begin_card("card_radar", "2D RADAR", 270.0f);
    ImGui::Checkbox("Enable Radar", &g_cfg.radar.enabled);
    hover_tip("开启独立 2D 战术雷达窗口（菜单打开时可拖动）");
    ImGui::Spacing();

    ImGui::SetNextItemWidth(280.0f);
    ImGui::SliderFloat("Size", &g_cfg.radar.size_px, 160.0f, 400.0f, "%.0f px");
    hover_tip("雷达窗口尺寸");
    ImGui::SetNextItemWidth(280.0f);
    ImGui::SliderFloat("Range", &g_cfg.radar.range_units, 600.0f, 4500.0f, "%.0f u");
    hover_tip("雷达探测半径");
    ImGui::SetNextItemWidth(280.0f);
    ImGui::SliderFloat("Opacity", &g_cfg.radar.bg_alpha, 0.20f, 0.95f, "%.2f");
    hover_tip("雷达背景不透明度");

    ImGui::Spacing();
    ImGui::Checkbox("Show Commons", &g_cfg.radar.show_commons);
    hover_tip("在雷达上显示普通感染者红点");
    ImGui::SameLine(160.0f);
    ImGui::Checkbox("Show Supplies", &g_cfg.radar.show_supplies);
    hover_tip("在雷达上显示医疗与投掷物资");
    end_card();
}

void render_config_page() {
    if (ImGui::BeginTable("cfg_grid", 2, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextColumn();
        begin_card("card_cfg_prof", "PROFILES & SYSTEM", 185.0f);
        static const char* kProfiles[] = {"rage.ini", "legit.ini", "speedrun.ini"};
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::Combo("##prof", &g_cfg.ui.active_profile, kProfiles, 3);
        hover_tip("选择本地配置文件槽位");

        if (ImGui::Button("Save", ImVec2(82.0f, 26.0f))) {
            g_cfg.save(g_cfg.ui.active_profile);
        }
        hover_tip("保存当前配置到文件");
        ImGui::SameLine(0.0f, 8.0f);
        if (ImGui::Button("Load", ImVec2(82.0f, 26.0f))) {
            g_cfg.load(g_cfg.ui.active_profile);
        }
        hover_tip("从文件加载配置");
        ImGui::SameLine(0.0f, 8.0f);
        if (ImGui::Button("Unload [DEL]", ImVec2(-1.0f, 26.0f))) {
            g_cfg.unload_requested.store(true);
        }
        hover_tip("恢复所有 Hook 并安全卸载 DLL（快捷键 DEL）");

        ImGui::Spacing();
        ImGui::Checkbox("Watermark", &g_cfg.ui.show_watermark);
        hover_tip("显示右上角极简状态水印");
        ImGui::SameLine(145.0f);
        ImGui::Checkbox("Debug Console", &g_cfg.ui.debug_console);
        hover_tip("打开外部控制台输出日志");
        end_card();

        ImGui::TableNextColumn();
        begin_card("card_cfg_info", "RUNTIME MODULES", 185.0f);
        ImGui::TextColored(kMutedText, "client.dll     0x%08X", g_cfg.stats.cli_base);
        ImGui::TextColored(kMutedText, "engine.dll     0x%08X", g_cfg.stats.eng_base);
        ImGui::TextColored(kMutedText, "ClientMode VT  0x%08X", g_cfg.stats.cm_vtable);
        ImGui::TextColored(kMutedText, "D3D9 Device    0x%08X", g_cfg.stats.d3d_device);
        ImGui::TextColored(kMutedText, "CL_Move        0x%08X (%s)",
                           g_cfg.stats.cl_move_addr,
                           g_cfg.stats.cl_move_hooked ? "OK" : "OFF");
        ImGui::TextColored(kMutedText, "ESP VM:%d  Act:%d  Surv:%d",
                           g_cfg.stats.esp_has_vm ? 1 : 0,
                           g_cfg.stats.esp_actor_count,
                           g_cfg.stats.esp_survivor_count);
        ImGui::TextColored(kMutedText, "Aim Trace:%d  Wpn:%s",
                           g_cfg.stats.aim_trace_ok ? 1 : 0,
                           g_cfg.stats.aim_wep_class[0] ? g_cfg.stats.aim_wep_class : "-");
        end_card();

        ImGui::EndTable();
    }

    ImGui::Spacing();
    begin_card("card_cfg_log", "EVENT LOG", 190.0f);
    const auto logs = g_cfg.copy_logs();
    for (const auto& line : logs) {
        ImGui::TextUnformatted(line.c_str());
    }
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) {
        ImGui::SetScrollHereY(1.0f);
    }
    end_card();
}

}  // namespace

void apply_theme() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding    = 8.0f;
    s.ChildRounding     = 6.0f;
    s.FrameRounding     = 4.0f;
    s.GrabRounding      = 4.0f;
    s.PopupRounding     = 5.0f;
    s.ScrollbarRounding = 6.0f;
    s.WindowPadding     = ImVec2(0.0f, 0.0f);
    s.FramePadding      = ImVec2(8.0f, 4.0f);
    s.ItemSpacing       = ImVec2(8.0f, 7.0f);
    s.WindowBorderSize  = 1.0f;
    s.ChildBorderSize   = 1.0f;
    s.FrameBorderSize   = 0.0f;
    s.ScrollbarSize     = 8.0f;

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text]                 = ImVec4(0.91f, 0.94f, 0.98f, 1.00f);
    c[ImGuiCol_TextDisabled]         = ImVec4(0.48f, 0.55f, 0.65f, 1.00f);
    c[ImGuiCol_WindowBg]             = ImVec4(0.055f, 0.072f, 0.110f, 0.97f);
    c[ImGuiCol_ChildBg]              = kCardBg;
    c[ImGuiCol_PopupBg]              = ImVec4(0.060f, 0.080f, 0.125f, 0.98f);
    c[ImGuiCol_Border]               = ImVec4(0.15f, 0.22f, 0.34f, 0.72f);
    c[ImGuiCol_FrameBg]              = ImVec4(0.105f, 0.138f, 0.205f, 1.00f);
    c[ImGuiCol_FrameBgHovered]       = ImVec4(0.145f, 0.195f, 0.285f, 1.00f);
    c[ImGuiCol_FrameBgActive]        = ImVec4(0.180f, 0.255f, 0.375f, 1.00f);
    c[ImGuiCol_TitleBg]              = ImVec4(0.047f, 0.063f, 0.098f, 1.00f);
    c[ImGuiCol_TitleBgActive]        = ImVec4(0.055f, 0.075f, 0.118f, 1.00f);
    c[ImGuiCol_CheckMark]            = kAccentVec;
    c[ImGuiCol_SliderGrab]           = kAccentVec;
    c[ImGuiCol_SliderGrabActive]     = ImVec4(0.42f, 0.84f, 1.00f, 1.00f);
    c[ImGuiCol_Button]               = ImVec4(0.125f, 0.175f, 0.265f, 1.00f);
    c[ImGuiCol_ButtonHovered]        = ImVec4(0.175f, 0.265f, 0.400f, 1.00f);
    c[ImGuiCol_ButtonActive]         = ImVec4(0.200f, 0.360f, 0.560f, 1.00f);
    c[ImGuiCol_Header]               = ImVec4(0.140f, 0.240f, 0.370f, 0.85f);
    c[ImGuiCol_HeaderHovered]        = ImVec4(0.180f, 0.320f, 0.490f, 0.92f);
    c[ImGuiCol_HeaderActive]         = ImVec4(0.220f, 0.400f, 0.600f, 1.00f);
    c[ImGuiCol_PlotHistogram]        = kAccentVec;
    c[ImGuiCol_Separator]            = ImVec4(0.16f, 0.23f, 0.35f, 0.65f);
}

void render_watermark(float fps) {
    if (!g_cfg.ui.show_watermark) return;

    char text[128]{};
    const int fps_i = std::max(0, static_cast<int>(fps + 0.5f));
    if (g_cfg.stats.in_game) {
        const char* mode = !g_cfg.aim.enabled
            ? "AIM OFF"
            : (g_cfg.aim.paused
                ? "PAUSED"
                : (g_cfg.aa.enabled ? "RAGE" : (g_cfg.aim.silent ? "SILENT" : "LEGIT")));
        if (g_cfg.stats.speedhack_active) {
            std::snprintf(text, sizeof(text), "L4D2 Suite  |  %s  |  %.2fx SPD  |  %d fps  |  %.0f u/s",
                          mode, g_cfg.stats.active_speed_factor, fps_i, g_cfg.stats.speed_2d);
        } else if (g_cfg.stats.airstuck_active) {
            std::snprintf(text, sizeof(text), "L4D2 Suite  |  %s  |  STUCK  |  %d fps  |  %.0f u/s",
                          mode, fps_i, g_cfg.stats.speed_2d);
        } else {
            std::snprintf(text, sizeof(text), "L4D2 Suite  |  %s  |  %d fps  |  %.0f u/s  |  HOME",
                          mode, fps_i, g_cfg.stats.speed_2d);
        }
    } else {
        std::snprintf(text, sizeof(text), "L4D2 Suite  |  IDLE  |  %d fps  |  HOME", fps_i);
    }

    const ImVec2 tsz = ImGui::CalcTextSize(text);
    const float pad_x = 12.0f;
    const float pad_y = 6.0f;
    const float pill_w = tsz.x + pad_x * 2.0f;
    const float pill_h = tsz.y + pad_y * 2.0f + 2.0f;
    const float disp_w = ImGui::GetIO().DisplaySize.x;

    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 p0(disp_w - pill_w - 16.0f, 14.0f);
    const ImVec2 p1(p0.x + pill_w, p0.y + pill_h);

    dl->AddRectFilled(ImVec2(p0.x-3,p0.y+2),ImVec2(p1.x+3,p1.y+4),IM_COL32(0,2,8,75),9);
    dl->AddRectFilled(p0, p1, IM_COL32(8, 14, 28, 232), 7.0f);
    dl->AddRectFilledMultiColor(ImVec2(p0.x+5,p0.y+3),ImVec2(p1.x-5,p0.y+10),
        IM_COL32(65,220,255,18),IM_COL32(185,90,255,18),IM_COL32(185,90,255,0),IM_COL32(65,220,255,0));
    dl->AddRect(p0, p1, IM_COL32(38, 56, 86, 175), 5.0f, 0, 1.0f);
    dl->AddRectFilledMultiColor(ImVec2(p0.x+6,p0.y),ImVec2(p1.x-6,p0.y+2),
        IM_COL32(65,225,255,245),IM_COL32(210,85,255,245),IM_COL32(210,85,255,245),IM_COL32(65,225,255,245));
    dl->AddText(ImVec2(p0.x + pad_x, p0.y + pad_y + 1.0f), IM_COL32(232, 240, 250, 245), text);
}

void render_menu() {
    if (!g_cfg.ui.menu_open) return;

    ImGui::SetNextWindowSize(ImVec2(768.0f, 510.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(220.0f, 100.0f), ImGuiCond_FirstUseEver);

    const ImGuiWindowFlags win_flags =
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize;

    if (ImGui::Begin("##L4D2SuiteMain", &g_cfg.ui.menu_open, win_flags)) {
        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsz = ImGui::GetWindowSize();
        ImDrawList* wdl = ImGui::GetWindowDrawList();

        // Top accent bar + sleek 34px draggable header (native ImGui drag on non-child area)
        constexpr float kHeaderH = 34.0f;
        wdl->AddRectFilled(wpos, ImVec2(wpos.x + wsz.x, wpos.y + kHeaderH), IM_COL32(11, 15, 24, 255));
        wdl->AddRectFilledMultiColor(wpos, ImVec2(wpos.x + wsz.x, wpos.y + 2.0f),
            IM_COL32(65,225,255,255),IM_COL32(205,85,255,255),IM_COL32(205,85,255,255),IM_COL32(65,225,255,255));
        wdl->AddLine(ImVec2(wpos.x, wpos.y + kHeaderH), ImVec2(wpos.x + wsz.x, wpos.y + kHeaderH),
                     IM_COL32(36, 52, 78, 175), 1.0f);

        wdl->AddText(ImVec2(wpos.x + 14.0f, wpos.y + 9.0f), kAccentU32, "L4D2 SUITE");
        wdl->AddText(ImVec2(wpos.x + 106.0f, wpos.y + 9.0f), IM_COL32(125, 142, 168, 220), "v2.4");

        // Top-right close button inside header
        ImGui::SetCursorPos(ImVec2(wsz.x - 32.0f, 6.0f));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.85f, 0.22f, 0.28f, 0.70f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.95f, 0.25f, 0.32f, 0.90f));
        if (ImGui::Button("X", ImVec2(24.0f, 22.0f))) {
            g_cfg.ui.menu_open = false;
        }
        hover_tip("关闭菜单（快捷键 HOME）");
        ImGui::PopStyleColor(3);

        // Move below header bar
        ImGui::SetCursorPos(ImVec2(0.0f, kHeaderH));

        // Left Navigation Sidebar
        ImGui::PushStyleColor(ImGuiCol_ChildBg, kSidebarBg);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 12.0f));
        ImGui::BeginChild("sidebar", ImVec2(150.0f, 0.0f), false);

        if (sidebar_button("Ragebot", "自瞄、无散布、无后坐力、穿墙与武器循环", g_active_tab == 0)) g_active_tab = 0;
        if (sidebar_button("Anti-Aim", "大陀螺偏转、第三人称与弹道调试叠加层", g_active_tab == 1)) g_active_tab = 1;
        if (sidebar_button("Visuals", "3D 透视、骨骼、血条与物资筛选", g_active_tab == 2)) g_active_tab = 2;
        if (sidebar_button("FX & Audio", "激光弹道、击杀粒子冲击波、连杀播报与合成音效", g_active_tab == 3)) g_active_tab = 3;
        if (sidebar_button("Movement", "连跳、90° 自动加速、蹲跳与极速爬梯", g_active_tab == 4)) g_active_tab = 4;
        if (sidebar_button("Radar", "2D 战术雷达尺寸与目标过滤", g_active_tab == 5)) g_active_tab = 5;
        if (sidebar_button("Config", "配置文件读写、模块信息与事件日志", g_active_tab == 6)) g_active_tab = 6;

        // Bottom live status block inside sidebar
        ImGui::SetCursorPosY(ImGui::GetWindowHeight() - 56.0f);
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::TextColored(kMutedText, "Lock: %s",
                           g_cfg.stats.aim_has_target ? g_cfg.stats.aim_target_label : "-");
        ImGui::TextColored(kMutedText, "HOME Menu | DEL Exit");

        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();

        // Vertical divider + Right Content Area
        ImGui::SameLine(0.0f, 0.0f);
        const ImVec2 div_p = ImGui::GetCursorScreenPos();
        wdl->AddLine(div_p, ImVec2(div_p.x, wpos.y + wsz.y), IM_COL32(36, 52, 78, 175), 1.0f);

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.055f, 0.072f, 0.110f, 1.00f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 12.0f));
        ImGui::BeginChild("content_area", ImVec2(0.0f, 0.0f), false);

        switch (g_active_tab) {
            case 0: render_ragebot_page(); break;
            case 1: render_antiaim_page(); break;
            case 2: render_visuals_page(); break;
            case 3: render_fx_page(); break;
            case 4: render_movement_page(); break;
            case 5: render_radar_page(); break;
            case 6: render_config_page(); break;
            default: break;
        }

        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }
    ImGui::End();
}

}  // namespace suite::ui
