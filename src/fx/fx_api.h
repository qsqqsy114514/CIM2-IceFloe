// ============================================================================
//  fx_api.h - CIM2 / IceFloe 自研视觉特效引擎（完全独立，不依赖 vendor/prankfx）
//  Copyright (c) 2026 Cheat_seal（2026届高一（14）班学生）· MIT License
//
//  模块职责：
//    fx_art.cpp   真 conhost 彩色终端、ASCII 艺术字、多色进度条、滚动代码流
//    fx_bsod.cpp  逼真假蓝屏（纯 GDI 自适应绘制，含假二维码，不使用任何 PNG）
//    fx_wrath.cpp 自研"上帝之鞭"总编排（原生 MessageBox / 真终端 / 假蓝屏 / 窗口风暴）
// ============================================================================
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <functional>
#include <string>

namespace fx {

enum TerminalMode : int {
    TERM_CIM2_LAUNCH = 0,   // CIM2 执行功能时的炫酷启动终端
    TERM_WRATH       = 1,   // 上帝之鞭：黑入/提权终端
    TERM_ESCAPE      = 2    // 脱控/解除限制终端
};

// 子进程入口。exe 以 "--fxconsole <seed> <slot> <mode>" 启动时调用。
void ConsoleMode(unsigned seed, int slot, int mode);

// 拉起 count 个真 conhost 终端进程，散布在屏幕四周。
void SpawnTerminals(int count, int mode);

// 逼真假蓝屏，纯 GDI 绘制（自动适配任意分辨率，无图片缩放问题）。
// code: 错误码字符串，例如 "DRIVER_IRQL_NOT_LESS_OR_EQUAL"
void ShowBsod(int durationMs, const std::wstring& code,
              const std::function<bool()>& shouldStop = nullptr);

// 在新线程中播放假蓝屏，立即返回。
void ShowBsodAsync(int durationMs, const std::wstring& code,
                   const std::function<bool()>& shouldStop = nullptr);

// 自研"上帝之鞭"完整演出。
// authorNotice: 原作者声明文本（由调用方逐字传入，必须原样展示）。
void RunWrath(int durationMs, const std::wstring& authorNotice,
              const std::function<bool()>& shouldStop);

// 立即关闭本模块创建的全部原生弹窗/窗口（供 StopPranks 调用）。
void StopAll();

// 内部清理钩子（由 fx_wrath.cpp 的 StopAll 统一调度）
void StopTerminals();
void StopBsodInternal();
void CloseWrathWindows();

// 生成 5 行 ASCII 艺术字横幅（支持 A-Z / 0-9 / 空格 / 常用符号）。
std::string AsciiBanner(const std::string& text);

} // namespace fx
