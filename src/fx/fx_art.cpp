// ============================================================================
//  fx_art.cpp - 真 conhost 彩色终端、ASCII 艺术字、多色进度条与滚动代码流
//  Copyright (c) 2026 Cheat_seal（2026届高一（14）班学生）· MIT License
//
//  [2026-12-20 编码修复]
//  旧实现用 WriteConsoleA 往控制台写单字节 '\xDB' / '\xB0'（原 DOS OEM 块字符）。
//  在中文 Windows 的控制台代码页（cp936/GBK）下，0xDB/0xB0 是双字节汉字的
//  首字节，会吞掉后面一个字符 → 满屏「圹圹」「??」「] 鞍[0m」。
//  现全部改为宽字符 WriteConsoleW + 真正的 Unicode 块字符：
//      实心块 U+2588 █   /   浅色块 U+2591 ░
//  同时兼容 stdout 被重定向（管道/文件）的情况：按 UTF-8 写出、自动关闭 ANSI 着色，
//  方便自动化抓取输出做校验。
// ============================================================================
#include "fx_api.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace fx {

static std::atomic<bool> g_stopAll{false};

void StopTerminals() { g_stopAll.store(true); }

// ---------------------------------------------------------------------------
// 5x5 ASCII 块字库（用于彩色横幅，字符 '#' 渲染为实心方块 U+2588）
// ---------------------------------------------------------------------------
static const std::map<char, std::vector<std::string>>& Glyphs() {
    static const std::map<char, std::vector<std::string>> g = {
        {'A', {" ### ","#   #","#####","#   #","#   #"}},
        {'B', {"#### ","#   #","#### ","#   #","#### "}},
        {'C', {" ####","#    ","#    ","#    "," ####"}},
        {'D', {"#### ","#   #","#   #","#   #","#### "}},
        {'E', {"#####","#    ","#### ","#    ","#####"}},
        {'F', {"#####","#    ","#### ","#    ","#    "}},
        {'G', {" ####","#    ","#  ##","#   #"," ####"}},
        {'H', {"#   #","#   #","#####","#   #","#   #"}},
        {'I', {"#####","  #  ","  #  ","  #  ","#####"}},
        {'J', {"#####","   # ","   # ","#  # "," ##  "}},
        {'K', {"#   #","#  # ","###  ","#  # ","#   #"}},
        {'L', {"#    ","#    ","#    ","#    ","#####"}},
        {'M', {"#   #","## ##","# # #","#   #","#   #"}},
        {'N', {"#   #","##  #","# # #","#  ##","#   #"}},
        {'O', {" ### ","#   #","#   #","#   #"," ### "}},
        {'P', {"#### ","#   #","#### ","#    ","#    "}},
        {'Q', {" ### ","#   #","#   #","# # #"," ## #"}},
        {'R', {"#### ","#   #","#### ","#  # ","#   #"}},
        {'S', {" ####","#    "," ### ","    #","#### "}},
        {'T', {"#####","  #  ","  #  ","  #  ","  #  "}},
        {'U', {"#   #","#   #","#   #","#   #"," ### "}},
        {'V', {"#   #","#   #","#   #"," # # ","  #  "}},
        {'W', {"#   #","#   #","# # #","## ##","#   #"}},
        {'X', {"#   #"," # # ","  #  "," # # ","#   #"}},
        {'Y', {"#   #"," # # ","  #  ","  #  ","  #  "}},
        {'Z', {"#####","   # ","  #  "," #   ","#####"}},
        {'0', {" ### ","#  ##","# # #","##  #"," ### "}},
        {'1', {"  #  "," ##  ","  #  ","  #  ","#####"}},
        {'2', {" ### ","#   #","   # ","  #  ","#####"}},
        {'3', {"#### ","    #"," ### ","    #","#### "}},
        {'4', {"#   #","#   #","#####","    #","    #"}},
        {'5', {"#####","#    ","#### ","    #","#### "}},
        {'6', {" ####","#    ","#### ","#   #"," ### "}},
        {'7', {"#####","   # ","  #  "," #   "," #   "}},
        {'8', {" ### ","#   #"," ### ","#   #"," ### "}},
        {'9', {" ### ","#   #"," ####","    #"," ### "}},
        {' ', {"     ","     ","     ","     ","     "}},
        {'-', {"     ","     ","#####","     ","     "}},
        {'_', {"     ","     ","     ","     ","#####"}},
        {'.', {"     ","     ","     ","     ","  #  "}},
        {':', {"     ","  #  ","     ","  #  ","     "}},
        {'/', {"    #","   # ","  #  "," #   ","#    "}},
        {'#', {" # # ","#####"," # # ","#####"," # # "}}
    };
    return g;
}

static const wchar_t kBlockFull  = (wchar_t)0x2588;  // █
static const wchar_t kBlockLight = (wchar_t)0x2591;  // ░

static std::wstring WidenAscii(const char* s) {
    std::wstring w;
    if (!s) return w;
    for (; *s; ++s) w.push_back((wchar_t)(unsigned char)*s);
    return w;
}

static std::wstring WidenUtf8(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return WidenAscii(s.c_str());
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string AsciiBanner(const std::string& text) {
    const auto& g = Glyphs();
    std::vector<std::string> rows(5);
    for (char ch : text) {
        char up = (char)toupper((unsigned char)ch);
        auto it = g.find(up);
        if (it == g.end()) it = g.find(' ');
        for (int r = 0; r < 5; ++r) {
            rows[r] += it->second[r];
            rows[r] += ' ';
        }
    }
    // 返回 UTF-8：实心块 U+2588 = E2 96 88
    static const char kFullUtf8[] = "\xE2\x96\x88";
    std::string out;
    for (int r = 0; r < 5; ++r) {
        for (char c : rows[r]) out += (c == '#') ? std::string(kFullUtf8) : std::string(" ");
        out += "\r\n";
    }
    return out;
}

// ---------------------------------------------------------------------------
// 输出层：控制台 → WriteConsoleW（Unicode，与代码页无关）；
//         管道/文件 → UTF-8 字节（WideCharToMultiByte）
//          字体：先尝试 ANSI 颜色转义（再尝试 VT）；若 VT 模式启用成功，则用 24-bit 彩色输出
//         否则退回 SetConsoleTextAttribute；若被重定向（非控制台），则不输出不可见 ANSI 转义，
//         而是输出纯文本 UTF-8（由管道/终端自行处理）。
// ---------------------------------------------------------------------------
static bool g_ansi = false;
static bool g_isConsole = false;

static std::wstring FgW(int r, int g, int b) {
    if (!g_ansi) return std::wstring();
    wchar_t buf[40];
    std::swprintf(buf, 40, L"\x1b[38;2;%d;%d;%dm", r, g, b);
    return std::wstring(buf);
}
static std::wstring ResetW() { return g_ansi ? std::wstring(L"\x1b[0m") : std::wstring(); }

static void WriteOutW(HANDLE out, const std::wstring& s) {
    if (s.empty()) return;
    if (g_isConsole) {
        DWORD wrote = 0;
        WriteConsoleW(out, s.data(), (DWORD)s.size(), &wrote, nullptr);
        return;
    }
    // 管道/文件：用 UTF-8（无 BOM）写出，避免受代码页影响
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(),
                                nullptr, 0, nullptr, nullptr);
    if (n <= 0) return;
    std::string u((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(),
                        &u[0], n, nullptr, nullptr);
    DWORD wrote = 0;
    WriteFile(out, u.data(), (DWORD)u.size(), &wrote, nullptr);
}

enum class Tone { Cyan, Green, Yellow, Red, Magenta, Gray, White };
static std::wstring ToneCode(Tone t) {
    switch (t) {
    case Tone::Cyan:    return FgW(0, 225, 255);
    case Tone::Green:   return FgW(70, 255, 140);
    case Tone::Yellow:  return FgW(255, 215, 70);
    case Tone::Red:     return FgW(255, 90, 95);
    case Tone::Magenta: return FgW(220, 110, 255);
    case Tone::Gray:    return FgW(130, 150, 170);
    default:            return FgW(235, 240, 250);
    }
}

static void WriteTone(HANDLE out, Tone t, const std::wstring& s) {
    if (!g_ansi) {
        if (g_isConsole) {
            WORD attr = FOREGROUND_INTENSITY;
            switch (t) {
            case Tone::Cyan:    attr |= FOREGROUND_BLUE | FOREGROUND_GREEN; break;
            case Tone::Green:   attr |= FOREGROUND_GREEN; break;
            case Tone::Yellow:  attr |= FOREGROUND_RED | FOREGROUND_GREEN; break;
            case Tone::Red:     attr |= FOREGROUND_RED; break;
            case Tone::Magenta: attr |= FOREGROUND_RED | FOREGROUND_BLUE; break;
            case Tone::Gray:    attr = FOREGROUND_BLUE | FOREGROUND_GREEN | FOREGROUND_RED; break;
            default:            attr |= FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE; break;
            }
            SetConsoleTextAttribute(out, attr);
            WriteOutW(out, s);
            SetConsoleTextAttribute(out, FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
        } else {
            WriteOutW(out, s);  // 重定向：不带 ANSI 颜色
        }
    } else {
        WriteOutW(out, ToneCode(t) + s + ResetW());
    }
}

static std::string HexAddr() {
    char b[24];
    std::snprintf(b, sizeof(b), "0x%08X", 0x400000u + (unsigned)(std::rand() & 0x3FFFFF));
    return b;
}

// 彩色 ASCII 艺术字横幅（逐行渐变配色，U+2588 实心块）
static void PrintBanner(HANDLE out, const std::string& word) {
    const auto& g = Glyphs();
    std::vector<std::string> rows(5);
    for (char ch : word) {
        auto it = g.find((char)toupper((unsigned char)ch));
        if (it == g.end()) it = g.find(' ');
        for (int r = 0; r < 5; ++r) {
            rows[r] += it->second[r];
            rows[r] += ' ';
        }
    }
    const Tone rowTones[5] = {Tone::Cyan, Tone::Cyan, Tone::Green,
                              Tone::Green, Tone::Magenta};
    WriteOutW(out, L"\r\n");
    for (int r = 0; r < 5; ++r) {
        std::wstring line;
        for (char c : rows[r]) line.push_back(c == '#' ? kBlockFull : L' ');
        WriteTone(out, rowTones[r], L"  " + line + L"\r\n");
    }
    WriteOutW(out, L"\r\n");
}

// 多色动态进度条（原地刷新）
static void PrintProgressBar(HANDLE out, const char* label, int durationMs) {
    const int steps = 40;
    const int width = 28;
    int interval = durationMs > steps * 20 ? durationMs / steps : 55;
    std::wstring wlabel = WidenAscii(label);
    for (int i = 0; i <= steps; ++i) {
        int pct = i * 100 / steps;
        int filled = i * width / steps;
        Tone tone = pct < 40 ? Tone::Cyan : (pct < 75 ? Tone::Yellow : Tone::Green);
        WriteOutW(out, L"\r");
        WriteTone(out, Tone::Gray, L"  " + wlabel + L" ");
        WriteTone(out, tone, std::wstring(L"[") + std::wstring((size_t)filled, kBlockFull));
        WriteTone(out, Tone::Gray, std::wstring((size_t)(width - filled), kBlockLight));
        wchar_t tail[48];
        std::swprintf(tail, 48, L"] %3d%%", pct);
        WriteTone(out, tone, tail);
        Sleep(interval);
        if (g_stopAll.load()) break;
    }
    WriteOutW(out, L"\r\n\r\n");
}

static const char* kFiles[] = {
    "src/net/tunnel.cpp", "src/core/dispatch.cpp", "src/hook/message.cpp",
    "src/crypto/aes.cpp", "src/ui/overlay.cpp", "src/drv/tdkeybd.cpp",
    "src/inject/remote.cpp", "src/util/buffer.cpp", "src/net/protocol.cc",
    "src/core/scheduler.cpp", "src/hide/capture.cpp", "src/fx/wrath.cpp",
    "src/fx/bsod.cpp", "src/fx/art.cpp", "src/main.cpp"
};
static const char* kLogPool[][2] = {
    {"[ OK ]", "handshake with %s ... accepted"},
    {"[INFO]", "resolving symbol NtQuerySystemInformation @ %s"},
    {"[EXEC]", "injecting reflective stub @ %s"},
    {"[ OK ]", "hook chain patched (user32.dll) -> %s"},
    {"[WARN]", "signature mismatch in module %s, forcing override"},
    {"[INFO]", "IOCTL 0x220000 -> \\\\.\\TDKeybd -> %s"},
    {"[ OK ]", "LSP filter stripped from Winsock catalog"},
    {"[EXEC]", "enumerating protected processes @ %s"},
    {"[ OK ]", "stealth layer engaged (WDA_EXCLUDEFROMCAPTURE)"},
    {"[INFO]", "certutil -hashfile payload.bin SHA256 -> %s"},
    {"[ OK ]", "token elevation: SE_DEBUG_NAME granted"},
    {"[WARN]", "patching authentication stub @ %s"},
    {"[EXEC]", "broadcast channel 224.50.50.42:4988 bound"},
    {"[ OK ]", "kernel callback table verified @ %s"},
    {"[INFO]", "compiling shaders / CRT scanlines / glyph atlas"},
    {"[ OK ]", "desktop composition snapshot captured"},
    {"[WARN]", "firewall rules temporarily bypassed for session"},
    {"[ OK ]", "ring-3->ring-0 bridge ready @ %s"}
};
static const int kLogCount = (int)(sizeof(kLogPool) / sizeof(kLogPool[0]));

static void PrintCodeLine(HANDLE out) {
    const auto& kv = kLogPool[std::rand() % kLogCount];
    const char* tag = kv[0];
    Tone t = Tone::Green;
    if (!strcmp(tag, "[WARN]")) t = Tone::Yellow;
    else if (!strcmp(tag, "[EXEC]")) t = Tone::Magenta;
    else if (!strcmp(tag, "[INFO]")) t = Tone::Cyan;

    char body[220];
    if (strstr(kv[1], "%s"))
        std::snprintf(body, sizeof(body), kv[1], HexAddr().c_str());
    else
        std::snprintf(body, sizeof(body), "%s", kv[1]);

    char prefix[160];
    std::snprintf(prefix, sizeof(prefix), "%s:%d: %s ",
                  kFiles[std::rand() % (sizeof(kFiles) / sizeof(kFiles[0]))],
                  20 + std::rand() % 480, tag);
    WriteTone(out, Tone::Gray, L"  ");
    WriteTone(out, t, WidenAscii(prefix));
    WriteTone(out, Tone::White, WidenUtf8(body));
    WriteOutW(out, L"\r\n");
}

// ---------------------------------------------------------------------------
// 子进程：真实 conhost 控制台 + 彩色 ASCII 艺术字 + 动态进度条 + 滚动代码流
// ---------------------------------------------------------------------------
void ConsoleMode(unsigned seed, int slot, int mode) {
    std::srand(seed ? seed : (unsigned)GetTickCount64());
    g_stopAll.store(false);

    // 先看当前 stdout 是否已经是控制台（或重定向的管道/文件）；
    // 都没有才 AllocConsole 新建真终端窗口。
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD cmode = 0;
    bool isConsole = false, allocated = false;
    DWORD ftype = (out && out != INVALID_HANDLE_VALUE) ? GetFileType(out) : FILE_TYPE_UNKNOWN;
    bool redirected = (ftype == FILE_TYPE_PIPE || ftype == FILE_TYPE_DISK);

    if (out && out != INVALID_HANDLE_VALUE && GetConsoleMode(out, &cmode)) {
        isConsole = true;
    } else if (!redirected) {
        if (!AllocConsole()) return;
        allocated = true;
        // AllocConsole 后 GetStdHandle 可能仍指向父进程传下来的 NUL/无效句柄，
        // 这里直接打开 CONOUT$ 拿到真正的控制台输出句柄（否则控制台会“闪一下就没了”）。
        HANDLE conout = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                    OPEN_EXISTING, 0, nullptr);
        if (conout != INVALID_HANDLE_VALUE) {
            out = conout;
            SetStdHandle(STD_OUTPUT_HANDLE, conout);
        } else {
            out = GetStdHandle(STD_OUTPUT_HANDLE);
        }
        if (!out || out == INVALID_HANDLE_VALUE || !GetConsoleMode(out, &cmode)) {
            FreeConsole();
            return;
        }
        isConsole = true;
    }

    g_isConsole = isConsole;
    if (isConsole) {
        // 统一 UTF-8 输出代码页（WriteConsoleW 本身与代码页无关，这里同时照顾 conhost 的默认行为）
        SetConsoleOutputCP(CP_UTF8);
        g_ansi = SetConsoleMode(out, cmode | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0;
    } else {
        g_ansi = false;
    }

    if (isConsole) {
        static const wchar_t* titles[] = {
            L"cmd.exe",
            L"Administrator: C:\\Windows\\System32\\cmd.exe",
            L"Windows PowerShell",
            L"CIM2 :: Kernel Console [elevated]"
        };
        SetConsoleTitleW(titles[(mode + slot + std::rand()) % 4]);

        int sw = GetSystemMetrics(SM_CXSCREEN);
        int sh = GetSystemMetrics(SM_CYSCREEN);
        int ww = 620 + std::rand() % 200;
        int wh = 360 + std::rand() % 160;
        if (ww >= sw) ww = sw - 30;
        if (wh >= sh) wh = sh - 30;
        int x = 0, y = 0;
        switch (slot & 3) {
        case 0: x = std::rand() % (sw - ww > 0 ? sw - ww : 1); y = std::rand() % 40; break;
        case 1: x = sw - ww - std::rand() % 40; y = std::rand() % (sh - wh > 0 ? sh - wh : 1); break;
        case 2: x = std::rand() % (sw - ww > 0 ? sw - ww : 1); y = sh - wh - std::rand() % 40; break;
        default: x = std::rand() % 40; y = std::rand() % (sh - wh > 0 ? sh - wh : 1); break;
        }
        HWND hw = GetConsoleWindow();
        if (hw) {
            MoveWindow(hw, x, y, ww, wh, TRUE);
            ShowWindow(hw, SW_SHOWNORMAL);
        }
    }

    // Windows 横幅
    WriteTone(out, Tone::Gray,
              L"Microsoft Windows [Version 10.0.19045.4046]\r\n"
              L"(c) Microsoft Corporation. All rights reserved.\r\n\r\n");

    const char* bannerWord =
        (mode == TERM_WRATH)  ? "GODS WRATH" :
        (mode == TERM_ESCAPE) ? "UNLOCKING" : "CIM2";
    PrintBanner(out, bannerWord);
    WriteTone(out, Tone::Cyan, L"  ::  ICEFLOE / CIM2 TACTICAL CONSOLE  ::  BUILD 2026.12  ::\r\n\r\n");

    const char* barLabel =
        (mode == TERM_WRATH)  ? "BREACHING KERNEL" :
        (mode == TERM_ESCAPE) ? "BYPASSING LOCKS " : "DEPLOYING PAYLOAD";
    PrintProgressBar(out, barLabel, 1200 + std::rand() % 700);

    int lines = 22 + std::rand() % 20;
    for (int i = 0; i < lines && !g_stopAll.load(); ++i) {
        PrintCodeLine(out);
        Sleep(35 + std::rand() % 75);
    }
    if (!g_stopAll.load()) {
        PrintBanner(out, "ACCESS GRANTED");
        WriteTone(out, Tone::Green,
                  L"  [+] 0 Warning(s)   0 Error(s)   all objectives completed.\r\n"
                  L"  C:\\build\\src> _\r\n");
        Sleep(1600);
    }
    if (allocated) FreeConsole();
}

// 拉起若干真终端子进程
void SpawnTerminals(int count, int mode) {
    if (count <= 0) return;
    wchar_t exe[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    unsigned base = (unsigned)GetTickCount64() ^ ((unsigned)std::rand() << 16);
    for (int i = 0; i < count; ++i) {
        wchar_t cmd[768];
        swprintf(cmd, 768, L"\"%s\" --fxconsole %u %d %d",
                 exe, base + (unsigned)i * 7919u, i, mode);
        STARTUPINFOW si{}; si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(exe, cmd, nullptr, nullptr, FALSE,
                           0, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
}

} // namespace fx
