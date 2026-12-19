// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#pragma once

#include "core/common.h"

namespace pf::overlay {

// 全屏叠加层（纯黑做色键透明，鼠标穿透）。
// rain/hud/scan/crt 都是 0~1 的强度，由导演按阶段给出。
void init(HINSTANCE inst);
void render(double now_ms, float rain, float hud, float scan, float crt);
void clear();
void destroy();

} // namespace pf::overlay
