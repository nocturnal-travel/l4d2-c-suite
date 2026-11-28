#pragma once
#include "../../third_party/imgui/imgui.h"
#include "../core/types.hpp"

namespace suite::aimbot {

// Runs full Ragebot / Legit Aimbot + Melee Aimbot + Anti-Aim/pSilent pipeline.
// Returns true if CreateMove should return false (Silent Aim / Anti-Aim without camera snap).
bool on_create_move(CUserCmd* cmd, bool* send_packet) noexcept;

void render_overlay(ImDrawList* dl, const Matrix4x4* vm, float width, float height);

}  // namespace suite::aimbot
