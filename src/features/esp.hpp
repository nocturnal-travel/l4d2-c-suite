#pragma once
#include "../../third_party/imgui/imgui.h"
#include "world.hpp"

namespace suite::esp {

void render(ImDrawList* dl, const WorldSnapshot& snap, float width, float height);

}  // namespace suite::esp
