// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace pf {

constexpr int HOTKEY_EXIT1 = 0xB001;
constexpr int HOTKEY_EXIT2 = 0xB002;
constexpr UINT TIMER_MAIN = 1;
constexpr UINT TIMER_CHILD = 2;
constexpr int MAX_KIDS = 24;
constexpr int SPAWN_GAP_MS = 320;
constexpr std::size_t REM_SIZE = 8192;
constexpr int MAX_LABEL = 128;

// 假窗口子进程的类型
enum ChildKind {
    KIND_ERRBOX = 0,
    KIND_CMD,
    KIND_BSOD,
    KIND_FINAL,
    KIND_UPDATE,
    KIND__N
};

void set_rng_seed(std::uint64_t seed);
void mix_rng(std::uint64_t value);
std::uint32_t xrnd();

// 确定性随机（可复现，且比 rand() 快）
inline float rf() {
    return static_cast<float>(xrnd() % 100000u) / 100000.0f;
}
inline float rr(float a, float b) {
    return a + (b - a) * rf();
}
inline int ri(int a, int b) {
    return a + static_cast<int>(xrnd() % static_cast<std::uint32_t>(b - a + 1));
}
inline int clampi(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

void dbg(const char* fmt, ...);

} // namespace pf

#ifdef PRANKFX_DEBUG
#define PF_DBG(...) ::pf::dbg(__VA_ARGS__)
#else
#define PF_DBG(...) ((void)0)
#endif
