// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#pragma once

namespace pf::magfx {

// 基于 Windows 放大镜 API 的全屏后处理：
//   invert 反色、red 红色警报、shake_px 震屏、zoom 轻微推近。
// 全部失败时自动退化为空操作，不影响其它特效。
void init();
void tick(double now_ms, float invert, float red, float shake_px, float zoom);
void reset();
void shutdown();

bool available();

} // namespace pf::magfx
