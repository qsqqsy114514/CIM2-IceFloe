// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#pragma once

#include "app/scenes.h"

namespace pf::director {

void init(int duration_s);
void tick(double now_ms, scenes::FxFrame& fx);

bool running();
int current_scene();
int total_ms();

} // namespace pf::director
