// ============================================================================
//  fx_art.cpp - 真 conhost 彩色终端、ASCII 艺术字、多色进度条与滚动代码流
//  Copyright (c) 2026 Cheat_seal（2026届高一（14）班学生）· MIT License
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
// 5x5 ASCII 块字库（用于彩色横幅，字符 '#' 渲染为实心方块）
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
    std::string out;
    for (int r = 0; r < 5; ++r) {
        for (char c : rows[r]) out += (c == '#') ? '\xDB' : ' ';  // U+2588 实心块
        out += "\r\n";
    }
    return out;
}

// ---------------------------------------------------------------------------
// ANSI 真彩色控制台输出（Windows 10+ 支持；旧系统退回 16 色）
// ---------------------------------------------------------------------------
static bool g_ansi = false;

static std::string Fg(int r, int g, int b) {
    char buf[40];
    std::snprintf(buf, sizeof(buf), "\x1b[38;2;%d;%d;%dm", r, g, b);
    return g_ansi ? std::string(buf) : std::string();
}
static std::string Reset() { return g_ansi ? "\x1b[0m" : ""; }

static void WriteOut(HANDLE out, const std::string& s) {
    if (s.empty()) return;
    DWORD wrote = 0;
    WriteConsoleA(out, s.data(), (DWORD)s.size(), &wrote, nullptr);
}

enum class Tone { Cyan, Green, Yellow, Red, Magenta, Gray, White };
static std::string ToneCode(Tone t) {
    switch (t) {
    case Tone::Cyan:    return Fg(0, 225, 255);
    case Tone::Green:   return Fg(70, 255, 140);
    case Tone::Yellow:  return Fg(255, 215, 70);
    case Tone::Red:     return Fg(255, 90, 95);
    case Tone::Magenta: return Fg(220, 110, 255);
    case Tone::Gray:    return Fg(130, 150, 170);
    default:            return Fg(235, 240, 250);
    }
}

static void WriteTone(HANDLE out, Tone t, const std::string& s) {
    if (!g_ansi) {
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
        WriteOut(out, s);
        SetConsoleTextAttribute(out, FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
    } else {
        WriteOut(out, ToneCode(t) + s + Reset());
    }
}

static std::string HexAddr() {
    char b[24];
    std::snprintf(b, sizeof(b), "0x%08X", 0x400000u + (unsigned)(std::rand() & 0x3FFFFF));
    return b;
}

// 彩色 ASCII 艺术字横幅（逐行渐变配色）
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
    WriteOut(out, "\r\n");
    for (int r = 0; r < 5; ++r) {
        std::string line;
        for (char c : rows[r]) line += (c == '#') ? '\xDB' : ' ';
        WriteTone(out, rowTones[r], "  " + line + "\r\n");
    }
    WriteOut(out, "\r\n");
}

// 多色动态进度条（原地刷新）
static void PrintProgressBar(HANDLE out, const char* label, int durationMs) {
    const int steps = 40;
    const int width = 28;
    int interval = durationMs > steps * 20 ? durationMs / steps : 55;
    for (int i = 0; i <= steps; ++i) {
        int pct = i * 100 / steps;
        int filled = i * width / steps;
        std::string bar = "\r  " + std::string(label) + " [";
        Tone tone = pct < 40 ? Tone::Cyan : (pct < 75 ? Tone::Yellow : Tone::Green);
        std::string fillPart(filled, '\xDB');
        std::string emptyPart(width - filled, '\xB0');
        std::string line = "  " + std::string(label) + " ";
        WriteOut(out, "\r");
        WriteTone(out, Tone::Gray, line);
        WriteTone(out, tone, std::string("[") + fillPart);
        WriteTone(out, Tone::Gray, emptyPart);
        char tail[48];
        std::snprintf(tail, sizeof(tail), "] %3d%%", pct);
        WriteTone(out, tone, tail);
        Sleep(interval);
        if (g_stopAll.load()) break;
    }
    WriteOut(out, "\r\n\r\n");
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
    WriteTone(out, Tone::Gray, "  ");
    WriteTone(out, t, prefix);
    WriteTone(out, Tone::White, body);
    WriteOut(out, "\r\n");
}

// ---------------------------------------------------------------------------
// 子进程：真实 conhost 控制台 + 彩色 ASCII 艺术字 + 动态进度条 + 滚动代码流
// ---------------------------------------------------------------------------
void ConsoleMode(unsigned seed, int slot, int mode) {
    std::srand(seed ? seed : (unsigned)GetTickCount64());
    g_stopAll.store(false);

    if (!AllocConsole()) return;
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out == INVALID_HANDLE_VALUE || !out) { FreeConsole(); return; }

    DWORD cmode = 0;
    g_ansi = GetConsoleMode(out, &cmode) &&
             SetConsoleMode(out, cmode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);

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

    // Windows 横幅
    WriteTone(out, Tone::Gray,
              "Microsoft Windows [Version 10.0.19045.4046]\r\n"
              "(c) Microsoft Corporation. All rights reserved.\r\n\r\n");

    const char* bannerWord =
        (mode == TERM_WRATH)  ? "GODS WRATH" :
        (mode == TERM_ESCAPE) ? "UNLOCKING" : "CIM2";
    PrintBanner(out, bannerWord);
    WriteTone(out, Tone::Cyan, "  ::  ICEFLOE / CIM2 TACTICAL CONSOLE  ::  BUILD 2026.12  ::\r\n\r\n");

    const char* barLabel =
        (mode == TERM_WRATH)  ? "BREACHING KERNEL" :
        (mode == TERM_ESCAPE) ? "BYPASSING LOCKS " : "DEPLOYING PAYLOAD";
    PrintProgressBar(out, barLabel, 1200 + std::rand() % 700);

    int lines = 22 + std::rand() % 20;
    for (int i = 0; i < lines && !g_stopAll.load(); ++i) {
        PrintCodeLine(out);
        Sleep(35 + std::rand() % 75);
    }
    PrintBanner(out, "ACCESS GRANTED");
    WriteTone(out, Tone::Green,
              "  [+] 0 Warning(s)   0 Error(s)   all objectives completed.\r\n"
              "  C:\\build\\src> _\r\n");
    Sleep(1600);
    FreeConsole();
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
