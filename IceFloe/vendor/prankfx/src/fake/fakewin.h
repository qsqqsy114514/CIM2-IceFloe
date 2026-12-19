// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#pragma once

#include "core/common.h"

namespace pf::fakewin {

// 单进程内的假窗口管理器：所有窗口都在主线程创建，
// 由主循环统一 tick（移动 / 进度 / 回收），不再为每个窗口起子进程。
void init(HINSTANCE inst, bool disabled);

// 创建一个假窗口。kind 取 KIND_ERRBOX / KIND_CMD / KIND_UPDATE / KIND_BSOD / KIND_FINAL。
bool spawn(int kind, int seed, int life_ms);

// 推进一帧：飘动只调 SetWindowPos，内容按需重绘
void tick();

// 销毁全部假窗口（退出前必须调用）
void kill_all();

int count();

} // namespace pf::fakewin
