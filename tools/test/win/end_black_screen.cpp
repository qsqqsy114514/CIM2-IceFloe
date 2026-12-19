// ============================================================================
//  IceFloe 浮冰 · 集体控制 —— 开发测试工具
//  Copyright (c) 2026 Cheat_seal（2026届高一（14）班学生）
//  本源码以 MIT License 发布（见仓库根目录/LICENSE 文件）。
// ============================================================================
// end_black_screen.cpp —— 销毁测试用的极域黑屏窗口
//   在测试学生机上运行（可用极域控制台投递并执行）：
//   - 带 HiddenMenuAdded 属性的窗口（BroadcastCtrl 接管）发 WM_SYSCOMMAND 0xFF00；
//   - 其余黑屏窗口投递 WM_KEYDOWN/WM_KEYUP(VK_ESCAPE) 让其自行退出。

#include <windows.h>
#include <cwchar>

static bool IsBlackTitle(const wchar_t* t) {
    return t && (wcsstr(t, L"BlackScreen") || wcsstr(t, L"黑屏"));
}

static BOOL CALLBACK EnumProc(HWND h, LPARAM) {
    if (!IsWindowVisible(h)) return TRUE;
    wchar_t t[128] = {0};
    GetWindowTextW(h, t, 128);
    if (!IsBlackTitle(t)) return TRUE;
    if (GetPropW(h, L"HiddenMenuAdded"))
        PostMessageW(h, WM_SYSCOMMAND, 0xFF00, 0);
    else {
        PostMessageW(h, WM_KEYDOWN, VK_ESCAPE, 0x00010001);
        PostMessageW(h, WM_KEYUP, VK_ESCAPE, 0xC0010001);
    }
    return TRUE;
}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    EnumWindows(EnumProc, 0);
    return 0;
}
