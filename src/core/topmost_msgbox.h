// ============================================================================
//  topmost_msgbox.h —— 置顶 MessageBox（header-only，C++17）
//
//  原生 MessageBox 的对话框是标准 "#32770" 窗口，但旧版/部分调用场景下
//  会被其他窗口盖住。本实现用「线程级 CBT Hook + 子类化 + 置顶」把它钉在
//  最前：
//    1. SetWindowsHookExW(WH_CBT) 只挂当前线程；
//    2. HCBT_ACTIVATE 里拿到即将激活的 #32770 对话框并子类化；
//    3. 子类过程在转发完 WM_ACTIVATE 之后 SetWindowPos(HWND_TOPMOST)；
//    4. 同时给 MessageBoxW 传 MB_TOPMOST 作为双保险（钩子失效时仍置顶）。
//
//  来源：置顶MessageBox写法.md / topmost_msgbox.c（CBT Hook 方案验证稿），
//        改造为线程安全、可嵌套的 header-only 版本。
//  用法：直接调用 TopMostMessageBox(hWnd, text, caption, type)，参数与
//        MessageBoxW 完全一致。
// ============================================================================
#pragma once
#ifndef CORE_TOPMOST_MSGBOX_H_
#define CORE_TOPMOST_MSGBOX_H_

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace topmost_msgbox_detail {

// 每个被接管的对话框占一个槽位（thread_local：每线程独立，允许嵌套弹窗）
struct Slot {
    HWND    hwnd    = nullptr;
    WNDPROC oldProc = nullptr;
    BOOL    applied = FALSE;
};

inline constexpr int kMaxSlots = 8;
inline thread_local Slot g_slots[kMaxSlots];

inline Slot* FindSlot(HWND hwnd) {
    for (int i = 0; i < kMaxSlots; ++i)
        if (g_slots[i].hwnd == hwnd) return &g_slots[i];
    return nullptr;
}

// 子类窗口过程：原过程处理完 WM_ACTIVATE 后再提升为 HWND_TOPMOST
inline LRESULT CALLBACK DialogSubProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    Slot* s = FindSlot(hwnd);
    if (!s || !s->oldProc)
        return DefWindowProcW(hwnd, msg, wParam, lParam);

    WNDPROC old = s->oldProc;
    LRESULT ret = CallWindowProcW(old, hwnd, msg, wParam, lParam);

    if (msg == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE && !s->applied) {
        s->applied = TRUE;
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)old);
        s->hwnd = nullptr;
        s->oldProc = nullptr;
        s->applied = FALSE;
    }
    return ret;
}

// CBT 钩子：对话框首次激活前接管它的窗口过程（只认 #32770，不误伤普通窗口）
inline LRESULT CALLBACK CbtProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HCBT_ACTIVATE && wParam) {
        HWND hwnd = (HWND)wParam;
        if (!FindSlot(hwnd)) {
            wchar_t cls[16] = {};
            if (GetClassNameW(hwnd, cls, 16) && lstrcmpW(cls, L"#32770") == 0) {
                for (int i = 0; i < kMaxSlots; ++i) {
                    if (g_slots[i].hwnd) continue;
                    WNDPROC old = (WNDPROC)SetWindowLongPtrW(
                        hwnd, GWLP_WNDPROC, (LONG_PTR)DialogSubProc);
                    if (old) {
                        g_slots[i].hwnd = hwnd;
                        g_slots[i].oldProc = old;
                        g_slots[i].applied = FALSE;
                    }
                    break;
                }
            }
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

} // namespace topmost_msgbox_detail

// 置顶版 MessageBox，参数与返回值同 MessageBoxW。
// 钩子安装失败时退化为带 MB_TOPMOST 的普通 MessageBoxW。
inline int TopMostMessageBox(HWND hWnd, LPCWSTR lpText, LPCWSTR lpCaption, UINT uType) {
    HHOOK hHook = SetWindowsHookExW(WH_CBT, topmost_msgbox_detail::CbtProc,
                                    nullptr, GetCurrentThreadId());
    if (!hHook)
        return MessageBoxW(hWnd, lpText, lpCaption, uType | MB_TOPMOST);
    int ret = MessageBoxW(hWnd, lpText, lpCaption, uType | MB_TOPMOST);
    UnhookWindowsHookEx(hHook);
    return ret;
}

#endif // CORE_TOPMOST_MSGBOX_H_
