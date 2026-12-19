// ============================================================================
//  IceFloe 浮冰 · 集体控制 —— 开发测试工具
//  Copyright (c) 2026 Cheat_seal（2026届高一（14）班学生）
//  本源码以 MIT License 发布（见仓库根目录/LICENSE 文件）。
// ============================================================================
// send_escape.cpp —— 向本机当前前台窗口发送 N 次 ESC（SendInput）
//   常规验证用 fake_server.py 的 `esc` 命令走 MSG_INPUT 即可；
//   本工具用于真实服务端/本机直接验证黑屏窗口的 ESC 切换。

#include <windows.h>
#include <cstdlib>

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR lpCmdLine, int) {
    int count = 1;
    if (lpCmdLine && *lpCmdLine) {
        int v = atoi(lpCmdLine);
        if (v > 0 && v <= 20) count = v;
    }
    for (int i = 0; i < count; ++i) {
        INPUT in[2]{};
        in[0].type = INPUT_KEYBOARD;
        in[0].ki.wVk = VK_ESCAPE;
        in[0].ki.wScan = (WORD)MapVirtualKeyW(VK_ESCAPE, MAPVK_VK_TO_VSC);
        in[1] = in[0];
        in[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, in, sizeof(INPUT));
        Sleep(250);
    }
    return 0;
}
