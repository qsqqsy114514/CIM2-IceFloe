// ============================================================================
//  IceFloe 浮冰 · 集体控制 —— 开发测试工具
//  Copyright (c) 2026 Cheat_seal（2026届高一（14）班学生）
//  本源码以 MIT License 发布（见仓库根目录/LICENSE 文件）。
// ============================================================================
// restart_jy_student.cpp —— 重启极域学生端（清理测试现场用）
//   枚举常见极域学生端进程名 -> 结束 -> 1.5 秒后用原路径重新拉起。
//   用于测试黑屏/锁定后恢复现场，避免在学习机留下黑屏状态。

#include <windows.h>
#include <tlhelp32.h>
#include <cwchar>

static bool IsJyName(const wchar_t* n) {
    return _wcsicmp(n, L"StudentMain.exe") == 0 || _wcsicmp(n, L"StudentM.exe") == 0 ||
           _wcsicmp(n, L"StudentMain64.exe") == 0 || _wcsicmp(n, L"Student.exe") == 0 ||
           _wcsicmp(n, L"TopMain.exe") == 0 || _wcsicmp(n, L"MasterHelper.exe") == 0;
}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    wchar_t path[MAX_PATH] = {0};
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                if (!IsJyName(pe.szExeFile)) continue;
                HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE,
                                       FALSE, pe.th32ProcessID);
                if (!p) continue;
                DWORD sz = MAX_PATH;
                if (!path[0]) QueryFullProcessImageNameW(p, 0, path, &sz);
                TerminateProcess(p, 0);
                CloseHandle(p);
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
    if (!path[0]) return 1;
    Sleep(1500);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    wchar_t cmd[MAX_PATH + 4];
    swprintf(cmd, MAX_PATH + 4, L"\"%s\"", path);
    if (CreateProcessW(path, cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    return 0;
}
