// ============================================================================
//  fx_wrath.cpp - 自研"上帝之鞭"完整演出（不依赖任何移植代码）
//  Copyright (c) 2026 Cheat_seal（2026届高一（14）班学生）· MIT License
//
//  全链路使用 Windows 原生控件：
//    · 真 conhost 彩色终端（fx_art.cpp）
//    · 真 MessageBoxW 系统弹窗风暴
//    · 真标题栏/系统菜单窗口 + 动画
//    · 纯 GDI 逼真假蓝屏 + 假二维码（fx_bsod.cpp）
//    · 屏幕反色嵌套叠加、鼠标乱飞、扫描线、彩色 ASCII 艺术字
//  原作者声明文字由调用方逐字传入，必须原样展示。
// ============================================================================
#include "fx_api.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace fx {

static std::atomic<bool> g_wrathStop{false};
static std::mutex g_windowsMu;
static std::vector<HWND> g_windows;

static void TrackWindow(HWND h) {
    std::lock_guard<std::mutex> lk(g_windowsMu);
    g_windows.push_back(h);
}
static void UntrackWindow(HWND h) {
    std::lock_guard<std::mutex> lk(g_windowsMu);
    g_windows.erase(std::remove(g_windows.begin(), g_windows.end(), h), g_windows.end());
}
static void CloseTrackedWindows() {
    std::vector<HWND> snap;
    {
        std::lock_guard<std::mutex> lk(g_windowsMu);
        snap = g_windows;
    }
    for (HWND h : snap)
        if (h && IsWindow(h)) PostMessageW(h, WM_CLOSE, 0, 0);
}

// ===========================================================================
// 1) 炫酷作者声明（全屏，彩色 ASCII 艺术字 + 打字机 + 彩色倒计时进度条）
// ===========================================================================
struct NoticeState {
    DWORD born = 0;
    int totalMs = 4500;
    std::wstring notice;
};

static HFONT WrathFont(int px, bool bold = false, bool mono = false) {
    return CreateFontW(-px, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL,
                       FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY,
                       (mono ? FIXED_PITCH : DEFAULT_PITCH) |
                       (mono ? FF_MODERN : FF_DONTCARE),
                       mono ? L"Consolas" : L"Microsoft YaHei");
}

static void NoticePaint(HWND h, HDC dc, NoticeState* st) {
    RECT rc{};
    GetClientRect(h, &rc);
    int w = rc.right, hgt = rc.bottom;
    HBRUSH bg = CreateSolidBrush(RGB(6, 8, 14));
    FillRect(dc, &rc, bg);
    DeleteObject(bg);

    // CRT 扫描线
    HBRUSH line = CreateSolidBrush(RGB(12, 18, 28));
    for (int y = 0; y < hgt; y += 6) {
        RECT lr{0, y, w, y + 1};
        FillRect(dc, &lr, line);
    }
    DeleteObject(line);

    double scale = w / 1280.0;
    if (scale < 0.7) scale = 0.7;
    if (scale > 2.0) scale = 2.0;
    auto S = [scale](int v) { return (int)(v * scale + 0.5); };

    int elapsed = (int)(GetTickCount() - st->born);
    int pct = st->totalMs > 0 ? elapsed * 100 / st->totalMs : 100;
    if (pct > 100) pct = 100;
    int left = st->totalMs > 0 ? (st->totalMs - elapsed + 999) / 1000 : 0;
    if (left < 0) left = 0;

    SetBkMode(dc, TRANSPARENT);
    HFONT fBig = WrathFont(S(74), true, true);
    HFONT fBody = WrathFont(S(21), false);
    HFONT fMono = WrathFont(S(17), false, true);
    HFONT fSmall = WrathFont(S(15), false, true);

    // 彩色 ASCII 艺术字 "WRATH"（逐行变色）
    static const wchar_t* kArt[] = {
        L" __    __    _    ____  _____ _   _ ",
        L" \\ \\  / /   / \\  |  _ \\|_   _| | | |",
        L"  \\ \\/ /   / _ \\ | |_) | | | | |_| |",
        L"   \\  /   / ___ \\|  _ <  | | |  _  |",
        L"    \\/   /_/   \\_\\_| \\_\\ |_| |_| |_|"
    };
    const COLORREF artColors[5] = {
        RGB(0, 225, 255), RGB(70, 255, 150), RGB(255, 215, 70),
        RGB(255, 110, 90), RGB(220, 110, 255)
    };
    int artTop = hgt / 4 - S(90);
    HGDIOBJ old = SelectObject(dc, fBig);
    for (int i = 0; i < 5; ++i) {
        SetTextColor(dc, artColors[i]);
        RECT ar{S(40), artTop + i * S(26), w - S(40), artTop + (i + 1) * S(26)};
        DrawTextW(dc, kArt[i], -1, &ar, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    }

    // 逐字打字机显示原作者声明（文字内容一字不改）
    int chars = st->notice.size();
    int shown = (int)((long long)elapsed * chars / 2200);
    if (shown > chars) shown = chars;
    std::wstring typed = st->notice.substr(0, (size_t)shown);
    SelectObject(dc, fBody);
    SetTextColor(dc, RGB(232, 238, 248));
    RECT nr{S(90), hgt / 2 - S(40), w - S(90), hgt / 2 + S(110)};
    DrawTextW(dc, typed.c_str(), -1, &nr, DT_CENTER | DT_WORDBREAK);

    // 彩色倒计时进度条
    int bw = w - S(180);
    int bx = S(90), by = hgt - S(100), bh = S(20);
    HBRUSH frame = CreateSolidBrush(RGB(60, 80, 110));
    RECT br{bx, by, bx + bw, by + bh};
    FrameRect(dc, &br, frame);
    COLORREF barColor = pct < 45 ? RGB(0, 225, 255)
                      : (pct < 80 ? RGB(255, 205, 60) : RGB(255, 75, 75));
    HBRUSH fill = CreateSolidBrush(barColor);
    RECT fr{bx + 2, by + 2, bx + 2 + (bw - 4) * pct / 100, by + bh - 2};
    FillRect(dc, &fr, fill);
    DeleteObject(fill);
    DeleteObject(frame);

    SelectObject(dc, fMono);
    SetTextColor(dc, RGB(255, 90, 90));
    wchar_t cd[96];
    swprintf(cd, 96, L">> ATTACK SEQUENCE INITIATING IN %d ... %d%% <<", left, pct);
    RECT cr{S(40), by + S(30), w - S(40), by + S(62)};
    DrawTextW(dc, cd, -1, &cr, DT_CENTER | DT_SINGLELINE);

    SelectObject(dc, fSmall);
    SetTextColor(dc, RGB(90, 180, 210));
    RECT hr{S(24), S(12), w - S(24), S(36)};
    DrawTextW(dc, L"[ CIM2 / ICEFLOE :: ROOT AUTHORITY ENGAGED :: KERNEL HOOK ACTIVE ]",
              -1, &hr, DT_CENTER | DT_SINGLELINE);

    SelectObject(dc, old);
    DeleteObject(fBig); DeleteObject(fBody); DeleteObject(fMono); DeleteObject(fSmall);
}

static LRESULT CALLBACK NoticeProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<NoticeState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE:
        st = reinterpret_cast<NoticeState*>(
            reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)st);
        SetTimer(h, 1, 60, nullptr);
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(h, &ps);
        if (st) NoticePaint(h, dc, st);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_TIMER:
        InvalidateRect(h, nullptr, FALSE);
        if (g_wrathStop.load() ||
            GetTickCount() - st->born >= (DWORD)st->totalMs)
            DestroyWindow(h);
        return 0;
    case WM_KEYDOWN:
    case WM_LBUTTONDOWN:
    case WM_CLOSE:
        DestroyWindow(h);
        return 0;
    case WM_NCDESTROY:
        KillTimer(h, 1);
        delete st;
        return 0;
    default: break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void ShowNotice(const std::wstring& notice, int ms) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = NoticeProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"FxWrathNotice";
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        RegisterClassW(&wc);
        reg = true;
    }
    auto* st = new NoticeState();
    st->born = GetTickCount();
    st->totalMs = ms;
    st->notice = notice;
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    HWND hWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                                L"FxWrathNotice", L"", WS_POPUP | WS_VISIBLE,
                                x, y, w > 0 ? w : 800, h > 0 ? h : 600,
                                nullptr, nullptr, GetModuleHandleW(nullptr), st);
    if (!hWnd) { delete st; return; }
    TrackWindow(hWnd);
    SetWindowPos(hWnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    MSG m;
    while (IsWindow(hWnd) && GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    UntrackWindow(hWnd);
}

// ===========================================================================
// 2) 真 MessageBox 风暴（全部是 Windows 原生对话框，不是自绘假窗口）
// ===========================================================================
static const wchar_t* kMsgTitles[] = {
    L"系统错误", L"Windows 安全中心", L"内核警告",
    L"Microsoft Visual C++ Runtime Library", L"设备管理器",
    L"Windows Defender", L"远程桌面服务", L"启动配置"
};
static const wchar_t* kMsgBodies[] = {
    L"应用程序发生异常 未知软件异常 (0x0eedfade)，位置 0x7C812FD3。\r\n\r\n是否将错误报告发送给 Microsoft？",
    L"0x000000D1 指令引用的 0x00000000 内存。该内存不能为 written。\r\n\r\n终止程序，还是调试程序？",
    L"检测到未经授权的远程会话接管，系统完整性校验失败。\r\n错误代码：0x80070005",
    L"Windows 已阻止一项潜在危险的驱动程序加载：CIM2_Kernel.sys\r\n\r\n签名状态：未签名",
    L"关键系统进程 lsass.exe 的访问控制列表已被修改。\r\n请立即重新验证管理员凭据。",
    L"磁盘卷 C: 的文件系统元数据校验失败，正在尝试自动修复。\r\n请勿关闭计算机。",
    L"网络连接已被策略重置：224.50.50.42:4988\r\n当前会话可能中断。",
    L"安全审核：检测到 Ring-0 提权尝试，来源 0xFFFFF80002A1B3C0。\r\n\r\n是否允许？",
    L"系统资源不足，无法完成请求的服务。\r\n内存页：0x41414141  句柄：0xDEADBEEF",
    L"远程线程注入已成功：目标 StudentMain.exe，模块已映射。\r\n\r\n[ OK ] 继续"
};

static void MessageBoxStorm(int count, int gapMs) {
    for (int i = 0; i < count && !g_wrathStop.load(); ++i) {
        const wchar_t* title = kMsgTitles[std::rand() % 8];
        const wchar_t* body = kMsgBodies[std::rand() % 10];
        UINT flags = MB_TOPMOST | MB_SETFOREGROUND |
                     (i % 3 == 0 ? MB_ICONERROR :
                      (i % 3 == 1 ? MB_ICONWARNING : MB_ICONINFORMATION)) |
                     (i % 4 == 0 ? MB_OKCANCEL : MB_OK);
        std::thread([title, body, flags] {
            MessageBoxW(nullptr, body, title, flags);
        }).detach();
        Sleep(gapMs + std::rand() % 120);
    }
}

// ===========================================================================
// 3) 真实 Windows 风格窗口风暴（标题栏 + 系统菜单 + 确定按钮 + 系统图标）
// ===========================================================================
static HICON WrathIcon(int idx) {
    static HICON icons[4] = {};
    static bool loaded = false;
    if (!loaded) {
        icons[0] = LoadIconW(nullptr, MAKEINTRESOURCEW(32512)); // IDI_ERROR
        icons[1] = LoadIconW(nullptr, MAKEINTRESOURCEW(32515)); // IDI_WARNING
        icons[2] = LoadIconW(nullptr, MAKEINTRESOURCEW(32516)); // IDI_INFORMATION
        icons[3] = LoadIconW(nullptr, MAKEINTRESOURCEW(32514)); // IDI_QUESTION
        loaded = true;
    }
    return icons[idx & 3];
}

struct StormWin {
    HWND h = nullptr;
    int x = 0, y = 0, vx = 0, vy = 0, w = 0, hgt = 0, hx = 0, hy = 0;
    bool scattered = false;
};

static LRESULT CALLBACK StormProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        HWND btn = CreateWindowExW(0, L"BUTTON", L"确定",
            WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
            0, 0, 86, 28, h, (HMENU)(INT_PTR)1,
            GetModuleHandleW(nullptr), nullptr);
        SendMessageW(btn, WM_SETFONT,
                     (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
        HICON ic = WrathIcon((int)(INT_PTR)cs->lpCreateParams);
        SendMessageW(h, WM_SETICON, ICON_SMALL, (LPARAM)ic);
        SendMessageW(h, WM_SETICON, ICON_BIG, (LPARAM)ic);
        return 0;
    }
    case WM_SIZE: {
        HWND btn = GetDlgItem(h, 1);
        if (btn) MoveWindow(btn, LOWORD(lp) - 98, HIWORD(lp) - 44, 86, 28, TRUE);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(h, &ps);
        RECT rc{};
        GetClientRect(h, &rc);
        HICON ic = WrathIcon((int)GetWindowLongPtrW(h, GWLP_USERDATA));
        if (ic) DrawIconEx(dc, 18, 18, ic, 32, 32, 0, nullptr, DI_NORMAL);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
        HFONT f = WrathFont(15);
        HGDIOBJ old = SelectObject(dc, f);
        static const wchar_t* texts[] = {
            L"警告：系统内核已被接管。\r\n远程会话正在执行特权操作。",
            L"检测到未授权的内存写入。\r\n目标进程：StudentMain.exe",
            L"0xC0000005 ACCESS_VIOLATION\r\n指令位置：0x7FFE0000",
            L"你的屏幕、输入与文件系统\r\n已由外部控制台接管。",
            L"PowerShell 执行策略已绕过。\r\n正在枚举受保护进程…",
            L"Ring-0 提权完成。\r\nGOD MODE ENABLED",
            L"正在覆写引导扇区…\r\n（别慌，开玩笑的）",
            L"系统完整性检查失败：\r\n签名颁发者：Cheat_seal"
        };
        RECT tr{60, 16, rc.right - 16, rc.bottom - 52};
        int idx = (((int)(INT_PTR)GetWindowLongPtrW(h, GWLP_USERDATA)) + 7) % 8;
        DrawTextW(dc, texts[idx], -1, &tr, DT_LEFT | DT_TOP | DT_WORDBREAK);
        SelectObject(dc, old);
        DeleteObject(f);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == 1) { DestroyWindow(h); return 0; }
        break;
    case WM_CLOSE:
        DestroyWindow(h);
        return 0;
    case WM_NCDESTROY:
        UntrackWindow(h);
        return 0;
    default: break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void RunStorm(int durMs) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = StormProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"FxWrathStorm";
        wc.hIcon = WrathIcon(0);
        RegisterClassW(&wc);
        reg = true;
    }
    int ox = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int oy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int sw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int sh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    DWORD start = GetTickCount();
    DWORD end = start + (DWORD)durMs;
    int spawnDur = durMs * 30 / 100;
    int shakeDur = durMs * 25 / 100;

    std::vector<StormWin> wins;
    for (int i = 0; i < 14 && !g_wrathStop.load(); ++i) {
        int w = 310 + std::rand() % 90, hgt = 175 + std::rand() % 55;
        int hx = ox + (i % 5) * (sw - w) / 5;
        int hy = oy + (i / 5) * (sh - hgt) / 3;
        int sx = ox + sw + 30 + i * 40;
        static const wchar_t* titles[] = {
            L"系统错误", L"Windows 安全中心", L"内核警告",
            L"远程控制台", L"未知异常", L"Administrator"
        };
        HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
                                     WS_EX_DLGMODALFRAME,
                                 L"FxWrathStorm", titles[i % 6],
                                 WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
                                 sx, hy, w, hgt, nullptr, nullptr,
                                 GetModuleHandleW(nullptr), (LPVOID)(INT_PTR)(i & 3));
        if (h) {
            ShowWindow(h, SW_SHOWNOACTIVATE);
            TrackWindow(h);
            StormWin sw2{};
            sw2.h = h; sw2.x = sx; sw2.y = hy;
            sw2.hx = hx; sw2.hy = hy; sw2.w = w; sw2.hgt = hgt;
            wins.push_back(sw2);
        }
        Sleep(90);
    }
    int frame = 0;
    while (GetTickCount() < end && !g_wrathStop.load()) {
        int el = (int)(GetTickCount() - start);
        int phase = el < spawnDur ? 0 : (el < spawnDur + shakeDur ? 1 : 2);
        for (auto& s : wins) {
            if (!IsWindow(s.h)) continue;
            if (phase == 0) {
                if (s.x > s.hx) s.x -= 30;
                if (s.x < s.hx) s.x = s.hx;
                s.y = s.hy;
            } else if (phase == 1) {
                s.x = s.hx + std::rand() % 15 - 7;
                s.y = s.hy + std::rand() % 13 - 6;
            } else {
                if (!s.scattered) {
                    s.scattered = true;
                    s.vx = (std::rand() % 2 ? 1 : -1) * (12 + std::rand() % 22);
                    s.vy = (std::rand() % 2 ? 1 : -1) * (12 + std::rand() % 22);
                }
                s.x += s.vx; s.y += s.vy;
                if (s.x < ox) { s.x = ox; s.vx = -s.vx; }
                if (s.x + s.w > ox + sw) { s.x = ox + sw - s.w; s.vx = -s.vx; }
                if (s.y < oy) { s.y = oy; s.vy = -s.vy; }
                if (s.y + s.hgt > oy + sh) { s.y = oy + sh - s.hgt; s.vy = -s.vy; }
            }
            SetWindowPos(s.h, nullptr, s.x, s.y, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        if ((frame++ % 5) == 0 && sw > 0 && sh > 0)
            SetCursorPos(ox + std::rand() % sw, oy + std::rand() % sh);
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        Sleep(10);
    }
    for (auto& s : wins)
        if (IsWindow(s.h)) DestroyWindow(s.h);
}

// ===========================================================================
// 4) 屏幕反色 + 嵌套叠加（自研 GDI 实现）
// ===========================================================================
static HBITMAP g_invBmp = nullptr;
static int g_invW = 0, g_invH = 0;

static void CaptureInverted() {
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (w <= 0 || h <= 0) return;
    HDC scr = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(scr);
    HBITMAP cap = CreateCompatibleBitmap(scr, w, h);
    HGDIOBJ old = SelectObject(mem, cap);
    BitBlt(mem, 0, 0, w, h, scr, x, y, SRCCOPY | CAPTUREBLT);

    HDC inv = CreateCompatibleDC(scr);
    HBITMAP invBmp = CreateCompatibleBitmap(scr, w, h);
    HGDIOBJ old2 = SelectObject(inv, invBmp);
    BitBlt(inv, 0, 0, w, h, mem, 0, 0, NOTSRCCOPY);
    SelectObject(inv, old2); DeleteDC(inv);
    SelectObject(mem, old); DeleteObject(cap); DeleteDC(mem);
    ReleaseDC(nullptr, scr);
    if (g_invBmp) DeleteObject(g_invBmp);
    g_invBmp = invBmp; g_invW = w; g_invH = h;
}

static LRESULT CALLBACK InvertProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(h, &ps);
        RECT rc{}; GetClientRect(h, &rc);
        FillRect(dc, &rc, (HBRUSH)GetStockObject(BLACK_BRUSH));
        if (g_invBmp && rc.right > 0 && rc.bottom > 0) {
            HDC mem = CreateCompatibleDC(dc);
            HGDIOBJ old = SelectObject(mem, g_invBmp);
            SetStretchBltMode(dc, HALFTONE);
            SetBrushOrgEx(dc, 0, 0, nullptr);
            StretchBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0,
                       g_invW, g_invH, SRCCOPY);
            double s = 1.0;
            for (int i = 0; i < 6; ++i) {
                s *= 0.70;
                int nw = (int)(rc.right * s), nh = (int)(rc.bottom * s);
                if (nw < 40 || nh < 30) break;
                StretchBlt(dc, (rc.right - nw) / 2, (rc.bottom - nh) / 2,
                           nw, nh, mem, 0, 0, g_invW, g_invH, SRCCOPY);
            }
            SelectObject(mem, old);
            DeleteDC(mem);
        }
        EndPaint(h, &ps);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void RunInvert(int durMs) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = InvertProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"FxWrathInvert";
        RegisterClassW(&wc);
        reg = true;
    }
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    CaptureInverted();  // 窗口显示前抓屏，避免抓到黑窗
    HWND hWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                L"FxWrathInvert", L"", WS_POPUP | WS_VISIBLE,
                                x, y, w > 0 ? w : 800, h > 0 ? h : 600,
                                nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!hWnd) return;
    TrackWindow(hWnd);
    DWORD end = GetTickCount() + (DWORD)durMs;
    while (GetTickCount() < end && !g_wrathStop.load()) {
        InvalidateRect(hWnd, nullptr, FALSE);
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        Sleep(90);
    }
    DestroyWindow(hWnd);
    if (g_invBmp) { DeleteObject(g_invBmp); g_invBmp = nullptr; }
}

// ===========================================================================
// 总编排
// ===========================================================================
void CloseWrathWindows() { CloseTrackedWindows(); }

static BOOL CALLBACK CloseMsgBoxProc(HWND h, LPARAM) {
    wchar_t title[128] = {0};
    GetWindowTextW(h, title, 128);
    for (const wchar_t* t : kMsgTitles) {
        if (wcscmp(title, t) == 0) {
            PostMessageW(h, WM_CLOSE, 0, 0);
            break;
        }
    }
    return TRUE;
}

void StopAll() {
    g_wrathStop.store(true);
    StopTerminals();
    StopBsodInternal();
    CloseTrackedWindows();
    EnumWindows(CloseMsgBoxProc, 0);
}

void RunWrath(int durationMs, const std::wstring& authorNotice,
              const std::function<bool()>& shouldStop) {
    g_wrathStop.store(false);
    StopBsodInternal();
    if (durationMs <= 0) durationMs = 30000;
    auto cancelled = [&shouldStop]() {
        return g_wrathStop.load() || (shouldStop && shouldStop());
    };

    // 阶段 0：炫酷作者声明（原文字逐字保留）
    ShowNotice(authorNotice, 4200);
    if (cancelled()) { CloseTrackedWindows(); return; }

    // 阶段 1：真终端 + 真 MessageBox 风暴
    SpawnTerminals(4, TERM_WRATH);
    int phase1 = durationMs * 25 / 100;
    if (phase1 < 3000) phase1 = 3000;
    std::thread mbThread([phase1] { MessageBoxStorm(9, 260); });
    DWORD t1 = GetTickCount();
    while (GetTickCount() - t1 < (DWORD)phase1 && !cancelled()) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        Sleep(20);
    }
    if (cancelled()) { g_wrathStop.store(true); CloseTrackedWindows(); return; }

    // 阶段 2：原生窗口风暴 + 反色嵌套叠加
    int phase2 = durationMs * 40 / 100;
    if (phase2 < 2500) phase2 = 2500;
    std::thread stormThread([phase2] { RunStorm(phase2); });
    RunInvert(phase2);
    if (stormThread.joinable()) stormThread.join();
    if (cancelled()) { g_wrathStop.store(true); CloseTrackedWindows(); return; }

    // 阶段 3：逼真假蓝屏（纯 GDI + 假二维码）
    int bsodMs = durationMs * 25 / 100;
    if (bsodMs < 2800) bsodMs = 2800;
    if (bsodMs > 6000) bsodMs = 6000;
    ShowBsod(bsodMs, L"WRATH_KERNEL_PANIC (0x000000ED)", shouldStop);

    g_wrathStop.store(true);
    CloseTrackedWindows();
    EnumWindows(CloseMsgBoxProc, 0);
}

} // namespace fx
