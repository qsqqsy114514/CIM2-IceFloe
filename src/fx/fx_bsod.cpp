// ============================================================================
//  fx_bsod.cpp - 逼真假蓝屏（纯 GDI 自适应绘制 + 假二维码 + 收集进度动画）
//  Copyright (c) 2026 Cheat_seal（2026届高一（14）班学生）· MIT License
//
//  彻底取代旧版拉伸 BSOD.png：所有文字/二维码/进度条按虚拟屏幕尺寸自适应
//  排版，任意分辨率（1280x720 / 1920x1080 / 4K）都不会变形或错位。
// ============================================================================
#include "fx_api.h"

#include <atomic>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>

namespace fx {

static std::atomic<HWND> g_bsodHwnd{nullptr};
static std::atomic<bool> g_bsodStop{false};

static void CloseBsod() {
    g_bsodStop.store(true);
    HWND h = g_bsodHwnd.exchange(nullptr);
    if (h && IsWindow(h)) PostMessageW(h, WM_CLOSE, 0, 0);
}

// ---------------------------------------------------------------------------
// 假二维码（纯 GDI）：29x29 矩阵，含 3 个定位符、分隔符、时序线、校正符
// ---------------------------------------------------------------------------
static unsigned QrHash(int r, int c, unsigned seed) {
    unsigned h = (unsigned)(r * 73856093) ^ (unsigned)(c * 19349663) ^ seed;
    h ^= h >> 13;
    h *= 0x5BD1E995u;
    h ^= h >> 15;
    return h;
}

static bool QrDark(int r, int c, int n, unsigned seed) {
    // 三个 7x7 定位符 + 1 格白色分隔符
    const int finders[3][2] = {{0, 0}, {0, n - 7}, {n - 7, 0}};
    for (auto& f : finders) {
        int fr = r - f[0], fc = c - f[1];
        if (fr >= -1 && fr <= 7 && fc >= -1 && fc <= 7) {
            if (fr < 0 || fr > 6 || fc < 0 || fc > 6) return false; // separator
            if (fr == 0 || fr == 6 || fc == 0 || fc == 6) return true;
            if (fr >= 2 && fr <= 4 && fc >= 2 && fc <= 4) return true;
            return false;
        }
    }
    // 时序图案
    if (r == 6 && c >= 8 && c < n - 8) return (c & 1) == 0;
    if (c == 6 && r >= 8 && r < n - 8) return (r & 1) == 0;
    // 右下 5x5 校正图案
    int ar = r - (n - 9), ac = c - (n - 9);
    if (ar >= -1 && ar <= 5 && ac >= -1 && ac <= 5) {
        if (ar < 0 || ar > 4 || ac < 0 || ac > 4) return false;
        if (ar == 0 || ar == 4 || ac == 0 || ac == 4) return true;
        if (ar == 2 && ac == 2) return true;
        return false;
    }
    // 格式信息近似条
    if ((r == 8 && (c < 9 || c >= n - 8)) || (c == 8 && (r < 9 || r >= n - 8)))
        return ((QrHash(r, c, seed) >> 2) & 1) != 0;
    return (QrHash(r, c, seed) & 1) != 0;
}

static void DrawFakeQr(HDC dc, int x, int y, int size, unsigned seed) {
    const int n = 29;
    const int quiet = 2;
    const int cell = size / (n + quiet * 2);
    if (cell < 2) return;
    int ox = x + (size - cell * (n + quiet * 2)) / 2;
    int oy = y + (size - cell * (n + quiet * 2)) / 2;
    RECT card{ox - cell, oy - cell,
              ox + cell * (n + quiet * 2) + cell,
              oy + cell * (n + quiet * 2) + cell};
    HBRUSH white = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(dc, &card, white);
    DeleteObject(white);
    HBRUSH black = CreateSolidBrush(RGB(10, 10, 12));
    for (int r = 0; r < n; ++r) {
        for (int c = 0; c < n; ++c) {
            if (!QrDark(r, c, n, seed)) continue;
            RECT m{ox + (c + quiet) * cell, oy + (r + quiet) * cell,
                   ox + (c + quiet + 1) * cell, oy + (r + quiet + 1) * cell};
            FillRect(dc, &m, black);
        }
    }
    DeleteObject(black);
}

// ---------------------------------------------------------------------------
// 假蓝屏窗口
// ---------------------------------------------------------------------------
struct BsodState {
    DWORD born = 0;
    int durMs = 10000;
    std::wstring code;
    std::function<bool()> shouldStop;
    unsigned qrSeed = 0;
    int lastPct = -1;
};

static HFONT BsodFont(int heightPx, bool bold = false, bool mono = false) {
    return CreateFontW(-heightPx, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL,
                       FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY,
                       (mono ? FIXED_PITCH : DEFAULT_PITCH) |
                       (mono ? FF_MODERN : FF_DONTCARE),
                       mono ? L"Consolas" : L"Microsoft YaHei");
}

static void BsodPaint(HWND h, HDC dc, BsodState* st) {
    RECT rc{};
    GetClientRect(h, &rc);
    int w = rc.right, hgt = rc.bottom;
    if (w < 320 || hgt < 240) return;

    // 自适应缩放：保证 720p ~ 4K 下布局一致
    double scale = (w / 1280.0 < hgt / 720.0) ? (w / 1280.0) : (hgt / 720.0);
    if (scale < 0.65) scale = 0.65;
    if (scale > 2.2) scale = 2.2;
    auto S = [scale](int v) { return (int)(v * scale + 0.5); };

    HBRUSH bg = CreateSolidBrush(RGB(0, 0, 170));
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT);
    COLORREF kWhite = RGB(245, 247, 255);
    COLORREF kSoft  = RGB(195, 210, 255);

    int padX = S(72), padY = S(56);
    int colW = w - padX * 2;

    // ":(" 表情
    HFONT fFace = BsodFont(S(112), false);
    HFONT fTitle = BsodFont(S(32), false);
    HFONT fBody  = BsodFont(S(20), false);
    HFONT fMono  = BsodFont(S(18), false, true);
    HFONT fSmall = BsodFont(S(16), false);

    SetTextColor(dc, kWhite);
    RECT rFace{padX, padY, padX + S(180), padY + S(140)};
    HGDIOBJ old = SelectObject(dc, fFace);
    DrawTextW(dc, L":(", -1, &rFace, DT_LEFT | DT_TOP | DT_SINGLELINE);

    int y = padY + S(150);
    SelectObject(dc, fTitle);
    RECT r1{padX, y, padX + colW, y + S(52)};
    DrawTextW(dc, L"你的电脑遇到问题，需要重新启动。", -1, &r1,
              DT_LEFT | DT_TOP | DT_SINGLELINE);
    y += S(48);
    SelectObject(dc, fBody);
    RECT r2{padX, y, padX + colW, y + S(36)};
    DrawTextW(dc, L"我们只收集某些错误信息，然后为你重新启动。", -1, &r2,
              DT_LEFT | DT_TOP | DT_SINGLELINE);
    y += S(46);

    int pct = st->durMs > 0
        ? (int)(((long long)(GetTickCount() - st->born) * 100) / (st->durMs * 75 / 100))
        : 100;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;

    if (pct < 100) {
        RECT r3{padX, y, padX + colW, y + S(90)};
        DrawTextW(dc, L"如果你想了解更多信息，可以在线查阅此错误代码：", -1, &r3,
                  DT_LEFT | DT_TOP | DT_WORDBREAK);
        y += S(42);
        std::wstring code = st->code.empty()
            ? L"DRIVER_IRQL_NOT_LESS_OR_EQUAL (0x000000D1)" : st->code;
        SelectObject(dc, fMono);
        RECT r4{padX, y, padX + colW, y + S(34)};
        DrawTextW(dc, code.c_str(), -1, &r4, DT_LEFT | DT_TOP | DT_SINGLELINE);
        y += S(52);
    } else {
        SelectObject(dc, fBody);
        RECT r5{padX, y, padX + colW, y + S(34)};
        DrawTextW(dc, L"正在收集错误信息，即将自动重新启动…", -1, &r5,
                  DT_LEFT | DT_TOP | DT_SINGLELINE);
        y += S(52);
    }

    // 假二维码 + 说明（放在底部右侧，绝不覆盖正文）
    int qrSize = S(168);
    int qrY = hgt - padY - qrSize - S(26);
    if (qrY > y + S(20)) {
        int qrX = w - padX - qrSize;
        DrawFakeQr(dc, qrX, qrY, qrSize, st->qrSeed);
        SelectObject(dc, fSmall);
        SetTextColor(dc, kSoft);
        RECT rq{qrX - S(20), qrY - S(26), qrX + qrSize + S(60), qrY - S(2)};
        DrawTextW(dc, L"扫描二维码获取恢复说明", -1, &rq,
                  DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        RECT ru{padX, qrY + S(16), qrX - S(24), qrY + S(80)};
        DrawTextW(dc, L"https://aka.ms/win-recovery\r\n"
                      L"更多详细信息请访问 Windows 恢复门户",
                  -1, &ru, DT_LEFT | DT_TOP | DT_WORDBREAK);
        SetTextColor(dc, kWhite);
    }

    // 底部收集进度条 + 提示
    int barY = hgt - padY - S(26);
    int barW = qrSize;
    int barX = w - padX - barW;
    RECT br{barX, barY, barX + barW, barY + S(14)};
    HBRUSH frame = CreateSolidBrush(kSoft);
    FrameRect(dc, &br, frame);
    RECT fill{br.left + 2, br.top + 2,
              br.left + 2 + (br.right - br.left - 4) * pct / 100,
              br.bottom - 2};
    HBRUSH fb = CreateSolidBrush(kWhite);
    FillRect(dc, &fill, fb);
    DeleteObject(fb);
    DeleteObject(frame);

    wchar_t pbuf[96];
    swprintf(pbuf, 96, L"正在收集错误信息  %d%%   按任意键尝试重新启动", pct);
    SelectObject(dc, fSmall);
    SetTextColor(dc, kSoft);
    RECT rp{padX, barY - S(8), barX - S(20), barY + S(22)};
    DrawTextW(dc, pbuf, -1, &rp, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SetTextColor(dc, kWhite);

    SelectObject(dc, old);
    DeleteObject(fFace);
    DeleteObject(fTitle);
    DeleteObject(fBody);
    DeleteObject(fMono);
    DeleteObject(fSmall);
}

static LRESULT CALLBACK BsodProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<BsodState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        st = reinterpret_cast<BsodState*>(
            reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)st);
        SetTimer(h, 1, 120, nullptr);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(h, &ps);
        if (st) BsodPaint(h, dc, st);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_TIMER: {
        int pct = st->durMs > 0
            ? (int)(((long long)(GetTickCount() - st->born) * 100) /
                    (st->durMs * 75 / 100)) : 100;
        if (pct > 100) pct = 100;
        if (pct != st->lastPct) {
            st->lastPct = pct;
            st->qrSeed ^= 0x9E3779B9u;  // 二维码随进度轻微变化，更像活着
            InvalidateRect(h, nullptr, FALSE);
        }
        if ((st->shouldStop && st->shouldStop()) || g_bsodStop.load() ||
            GetTickCount() - st->born >= (DWORD)st->durMs) {
            DestroyWindow(h);
        }
        return 0;
    }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
        // 吞掉按键，不真的重启；只响应取消标志与超时
        return 0;
    case WM_SETCURSOR:
        SetCursor(nullptr);
        return TRUE;
    case WM_CLOSE:
        DestroyWindow(h);
        return 0;
    case WM_NCDESTROY:
        KillTimer(h, 1);
        if (g_bsodHwnd.load() == h) g_bsodHwnd.store(nullptr);
        delete st;
        return 0;
    default:
        break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void BsodThread(int durationMs, std::wstring code,
                       std::function<bool()> shouldStop) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = BsodProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"FxBsodClass";
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        RegisterClassW(&wc);
        registered = true;
    }
    auto* st = new BsodState();
    st->born = GetTickCount();
    st->durMs = durationMs > 0 ? durationMs : 10000;
    st->code = std::move(code);
    st->shouldStop = std::move(shouldStop);
    st->qrSeed = (unsigned)GetTickCount64() ^ 0x5A3C91F7u;

    int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    HWND hWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                                L"FxBsodClass", L"", WS_POPUP | WS_VISIBLE,
                                x, y, w > 0 ? w : 800, h > 0 ? h : 600,
                                nullptr, nullptr, GetModuleHandleW(nullptr), st);
    if (!hWnd) { delete st; return; }
    g_bsodHwnd.store(hWnd);
    SetWindowPos(hWnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    InvalidateRect(hWnd, nullptr, TRUE);

    MSG m;
    while (IsWindow(hWnd) && GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}

void StopBsodInternal() { CloseBsod(); }

void ShowBsod(int durationMs, const std::wstring& code,
              const std::function<bool()>& shouldStop) {
    g_bsodStop.store(false);
    BsodThread(durationMs, code, shouldStop);
}

void ShowBsodAsync(int durationMs, const std::wstring& code,
                   const std::function<bool()>& shouldStop) {
    g_bsodStop.store(false);
    std::thread(BsodThread, durationMs, code,
                shouldStop ? std::function<bool()>(shouldStop)
                           : std::function<bool()>()).detach();
}

} // namespace fx
