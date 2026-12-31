// ============================================================================
//  fx_bsod.cpp - Windows 10 蓝屏还原（纯 GDI 自适应绘制 + 假二维码 + 收集进度）
//  Copyright (c) 2026 Cheat_seal（2026届高一（14）班学生）· MIT License
//
//  按 Windows 10 中文版蓝屏版面 1:1 绘制：
//    蓝底 RGB(0,120,215)、大号 ":("、主/副提示、动态 "N% 完成"、
//    左下角二维码 + 停止代码/支持信息；所有元素按屏幕高度自适应缩放。
//  停止代码默认 YOU ARE HACKED（由调用方传入）。
//
//  [2026-12-20 抗闪烁]
//  旧实现 WM_TIMER 每 100ms 就 InvalidateRect(全窗口,FALSE) → WM_PAINT 直接往屏幕
//  DC 上 FillRect 整屏 + 800 次小矩形画二维码 + 反复 DrawText，刷新时肉眼可见
//  “先刷蓝底再画字”的闪动。
//  现改三层：
//    1) 静态层（蓝底、":("、提示语、假二维码、网址、停止代码）只在初次/改尺寸时
//       画一次到 staticDC 的位图；
//    2) 每帧只需 static 位图 → frameDC（BitBlt）→ 再画动态百分比 → BitBlt 到窗口；
//    3) 定时器只在百分比真正变化时让百分比那一行矩形失效（局部刷新），
//       屏幕其余区域根本不再重绘，因此完全不闪。
// ============================================================================
#include "fx_api.h"

#include <algorithm>
#include <atomic>
#include <cmath>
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
    int side = cell * (n + quiet * 2);
    RECT card{ox, oy, ox + side, oy + side};
    HBRUSH white = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(dc, &card, white);
    DeleteObject(white);
    HBRUSH black = CreateSolidBrush(RGB(0, 0, 0));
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

    // 双缓冲 + 静态层缓存
    HDC frameDC = nullptr;      // 帧缓冲 DC（选中 frameBmp）
    HBITMAP frameBmp = nullptr;
    HGDIOBJ oldFrame = nullptr;
    HDC staticDC = nullptr;     // 静态层 DC（选中 staticBmp）
    HBITMAP staticBmp = nullptr;
    HGDIOBJ oldStatic = nullptr;
    int bw = 0, bh = 0;         // 缓冲尺寸（客户区像素）
    RECT pctRc{};               // 动态百分比文字区域
    int pctFontPx = 22;
};

static HFONT BsodFont(int heightPx, const wchar_t* face, int weight = FW_NORMAL) {
    return CreateFontW(-heightPx, 0, 0, 0, weight,
                       FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

static int BsodPercent(const BsodState* st) {
    // 收集进度：在总时长的前 75% 内从 0 涨到 100，之后停在 100%
    if (st->durMs <= 0) return 100;
    long long span = (long long)st->durMs * 75 / 100;
    if (span < 1) span = 1;
    long long el = (long long)(GetTickCount() - st->born);
    int pct = (int)(el * 100 / span);
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    return pct;
}

// 静态层：只画不随进度变化的所有元素（背景、大表情、提示语、二维码、停止代码…）
static void BsodPaintStatic(HDC dc, int w, int hgt, BsodState* st) {
    RECT rc{0, 0, w, hgt};
    HBRUSH bg = CreateSolidBrush(RGB(0, 120, 215));
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    // 不透明背景 + 蓝底：内存位图上 ClearType 才能正常抗锯齿（透明模式会退回灰度）
    SetBkMode(dc, OPAQUE);
    SetBkColor(dc, RGB(0, 120, 215));
    SetTextColor(dc, RGB(255, 255, 255));

    // 以 1080p 为基准，按屏幕高度等比缩放
    double s = hgt / 1080.0;
    if (s < 0.5) s = 0.5;
    auto S = [s](double v) { return (int)(v * s + 0.5); };

    int left = (int)(w * 0.125);
    int maxLeft = S(248);
    if (left > maxLeft) left = maxLeft;
    int colW = w - left - left;
    if (colW < S(640)) colW = w - left * 2;

    HFONT fFace  = BsodFont(S(124), L"Segoe UI Light");
    HFONT fTitle = BsodFont(S(37), L"Microsoft YaHei UI");
    HFONT fBody  = BsodFont(S(22), L"Microsoft YaHei UI");
    HFONT fSmall = BsodFont(S(18), L"Microsoft YaHei UI");

    int y = S(112);
    HGDIOBJ old = SelectObject(dc, fFace);
    RECT rFace{left, y, left + S(420), y + S(150)};
    DrawTextW(dc, L":(", -1, &rFace, DT_LEFT | DT_TOP | DT_SINGLELINE);
    y += S(188);

    SelectObject(dc, fTitle);
    RECT rTitle{left, y, left + colW, y + S(56)};
    DrawTextW(dc, L"你的设备遇到问题，需要重新启动。", -1, &rTitle,
              DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
    y += S(74);

    SelectObject(dc, fBody);
    RECT rBody{left, y, left + colW, y + S(36)};
    DrawTextW(dc, L"我们只收集某些错误信息，然后为你重新启动。", -1, &rBody,
              DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
    y += S(56);

    // 百分比这一行留给动态层逐帧绘制，记录区域供 Timer 局部失效
    st->pctRc = RECT{left, y, left + colW, y + S(36)};
    st->pctFontPx = std::max(8, S(22));

    // 下半部分：二维码 + 恢复链接 + 支持信息 + 停止代码
    int qrSide = S(158);
    int qrX = left;
    int qrY = S(566);
    if (qrY + qrSide > hgt - S(40)) qrY = hgt - S(40) - qrSide;
    DrawFakeQr(dc, qrX, qrY, qrSide, st->qrSeed);

    int tx = qrX + qrSide + S(46);
    int tw = w - tx - S(80);
    if (tw < S(360)) tw = w - tx - S(20);

    SelectObject(dc, fSmall);
    RECT rUrl{tx, qrY + S(8), tx + tw, qrY + S(80)};
    DrawTextW(dc, L"有关此问题的详细信息和可能的解决方法，请访问 "
                  L"https://www.windows.com/stopcode",
              -1, &rUrl, DT_LEFT | DT_TOP | DT_WORDBREAK);

    RECT rSup{tx, qrY + S(82), tx + tw, qrY + S(112)};
    DrawTextW(dc, L"如果致电支持人员，请向他们提供以下信息：", -1, &rSup,
              DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);

    std::wstring code = st->code.empty() ? std::wstring(L"YOU ARE HACKED") : st->code;
    std::wstring stopLine = L"停止代码: " + code;
    RECT rCode{tx, qrY + S(116), tx + tw, qrY + S(148)};
    DrawTextW(dc, stopLine.c_str(), -1, &rCode,
              DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);

    SelectObject(dc, old);
    DeleteObject(fFace);
    DeleteObject(fTitle);
    DeleteObject(fBody);
    DeleteObject(fSmall);
}

// 动态层：在帧缓冲上把百分比文字画到对应矩形（不透明蓝底先擦掉旧字）
static void BsodDrawPercent(BsodState* st) {
    if (!st->frameDC || st->pctRc.right <= st->pctRc.left) return;
    HDC dc = st->frameDC;
    HFONT f = BsodFont(st->pctFontPx, L"Microsoft YaHei UI");
    HGDIOBJ old = SelectObject(dc, f);
    SetBkMode(dc, OPAQUE);
    SetBkColor(dc, RGB(0, 120, 215));
    SetTextColor(dc, RGB(255, 255, 255));
    wchar_t pbuf[64];
    std::swprintf(pbuf, 64, L"%d%% 完成", BsodPercent(st));
    RECT r = st->pctRc;
    DrawTextW(dc, pbuf, -1, &r, DT_LEFT | DT_TOP | DT_SINGLELINE);
    SelectObject(dc, old);
    DeleteObject(f);
}

static void FreeBsodBuffers(BsodState* st) {
    if (!st) return;
    if (st->frameDC) {
        if (st->oldFrame) SelectObject(st->frameDC, st->oldFrame);
        DeleteDC(st->frameDC);
        st->frameDC = nullptr;
        st->oldFrame = nullptr;
    }
    if (st->frameBmp) { DeleteObject(st->frameBmp); st->frameBmp = nullptr; }
    if (st->staticDC) {
        if (st->oldStatic) SelectObject(st->staticDC, st->oldStatic);
        DeleteDC(st->staticDC);
        st->staticDC = nullptr;
        st->oldStatic = nullptr;
    }
    if (st->staticBmp) { DeleteObject(st->staticBmp); st->staticBmp = nullptr; }
    st->bw = st->bh = 0;
    st->pctRc = RECT{};
}

static void EnsureBsodBuffers(BsodState* st, HDC ref, int w, int h) {
    if (st->frameDC && st->staticDC && st->bw == w && st->bh == h) return;
    FreeBsodBuffers(st);
    if (w <= 0 || h <= 0) return;

    st->staticDC = CreateCompatibleDC(ref);
    st->staticBmp = CreateCompatibleBitmap(ref, w, h);
    if (!st->staticDC || !st->staticBmp) { FreeBsodBuffers(st); return; }
    st->oldStatic = SelectObject(st->staticDC, st->staticBmp);
    BsodPaintStatic(st->staticDC, w, h, st);

    st->frameDC = CreateCompatibleDC(ref);
    st->frameBmp = CreateCompatibleBitmap(ref, w, h);
    if (!st->frameDC || !st->frameBmp) { FreeBsodBuffers(st); return; }
    st->oldFrame = SelectObject(st->frameDC, st->frameBmp);

    st->bw = w;
    st->bh = h;
}

static LRESULT CALLBACK BsodProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<BsodState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        st = reinterpret_cast<BsodState*>(
            reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)st);
        SetTimer(h, 1, 100, nullptr);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        if (st) {
            FreeBsodBuffers(st);
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(h, &ps);
        if (st) {
            RECT rc{};
            GetClientRect(h, &rc);
            int w = rc.right, hh = rc.bottom;
            EnsureBsodBuffers(st, dc, w, hh);
            if (st->frameDC && st->staticDC && w > 0 && hh > 0) {
                // 帧 = 静态层 + 动态百分比（全部在内存位图完成）
                BitBlt(st->frameDC, 0, 0, w, hh, st->staticDC, 0, 0, SRCCOPY);
                BsodDrawPercent(st);
                // 一次性把需要刷新的部分贴到屏幕（Timer 只失效百分比行 → 只贴那一行）
                int x0 = std::max<int>(ps.rcPaint.left, 0);
                int y0 = std::max<int>(ps.rcPaint.top, 0);
                int x1 = std::min<int>(ps.rcPaint.right, w);
                int y1 = std::min<int>(ps.rcPaint.bottom, hh);
                if (x1 > x0 && y1 > y0)
                    BitBlt(dc, x0, y0, x1 - x0, y1 - y0,
                           st->frameDC, x0, y0, SRCCOPY);
            } else {
                // 兜底：极小窗口/显存不足时直接画静态层
                BsodPaintStatic(dc, w, hh, st);
            }
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_TIMER: {
        if (!st) return 0;
        int pct = BsodPercent(st);
        if (pct != st->lastPct) {
            st->lastPct = pct;
            // 只让百分比那一行失效（静态层与二维码完全不重绘）
            if (st->pctRc.right > st->pctRc.left) {
                RECT r = st->pctRc;
                InflateRect(&r, 2, 2);
                InvalidateRect(h, &r, FALSE);
            } else {
                InvalidateRect(h, nullptr, FALSE);
            }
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
        // 吞掉输入，不响应；只由取消标志/超时退出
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
        FreeBsodBuffers(st);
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
    st->qrSeed = 0x5A3C91F7u;   // 固定种子 → 固定二维码，和真蓝屏一样不闪变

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
    SetWindowPos(hWnd, HWND_TOPMOST, x, y, w, h, SWP_SHOWWINDOW);
    SetForegroundWindow(hWnd);
    InvalidateRect(hWnd, nullptr, FALSE);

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
