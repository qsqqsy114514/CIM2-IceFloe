// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#include "fake/fakewin.h"

namespace pf::fakewin {
namespace {

const wchar_t* ERR_TITLES[] = {
    L"系统错误", L"Windows", L"磁盘空间不足", L"内存不足",
    L"设备已被移除", L"致命错误", L"Windows 更新", L"安全中心警报"
};
const wchar_t* ERR_MSGS[] = {
    L"检测到不可恢复的异常 0x0000007B。\r\n系统正在收集错误信息，请勿关闭计算机。",
    L"C:\\ 上的磁盘空间不足。\r\n请删除若干文件后重试。",
    L"该操作无法完成，因为文件正在被另一个程序使用。",
    L"Windows 无法访问指定设备、路径或文件。\r\n你可能没有适当的权限。",
    L"你的电脑遇到问题，需要重新启动。",
    L"驱动程序 IRQL_NOT_LESS_OR_EQUAL 已停止响应。",
    L"检测到 3 个安全威胁，正在隔离…",
    L"内存资源不足，无法完成此操作。"
};
const wchar_t* CMD_LINES[] = {
    L"Microsoft Windows [Version 10.0.26100.1]",
    L"(c) Microsoft Corporation. 保留所有权利。",
    L"",
    L"C:\\Users\\User>net user",
    L"",
    L"\\\\.\\pipe\\lsass  已连接",
    L"C:\\Users\\User>sfc /scannow",
    L"开始系统扫描的验证阶段...",
    L"验证 23% 已完成 - 发现完整性冲突",
    L"C:\\Users\\User>shutdown /s /t 60",
    L"系统将在 60 秒后关闭。"
};

const int ERR_N = static_cast<int>(sizeof(ERR_MSGS) / sizeof(ERR_MSGS[0]));
const int TIT_N = static_cast<int>(sizeof(ERR_TITLES) / sizeof(ERR_TITLES[0]));
const int CMD_N = static_cast<int>(sizeof(CMD_LINES) / sizeof(CMD_LINES[0]));

const wchar_t* UI_FACE = L"Microsoft YaHei UI";
const wchar_t* MONO_FACE = L"Consolas";

// 一个假窗口的全部状态。位图缓存让“飘动”只需要 BitBlt，内容只画一次。
struct WinState {
    HWND hwnd = nullptr;
    int kind = 0;
    int seed = 0;
    int w = 0;
    int h = 0;
    float x = 0.0f;
    float y = 0.0f;
    float phase = 0.0f;
    bool drift = false;
    bool dead = false;
    int pct = 0;
    int life_ms = 0;
    ULONGLONG born = 0;
    ULONGLONG last_progress = 0;
    ULONGLONG last_blink = 0;
    int last_sec = -1;
    bool dirty = true;

    HDC mem = nullptr;
    HBITMAP bmp = nullptr;
    HGDIOBJ old_bmp = nullptr;
};

std::vector<WinState> g_wins;
HINSTANCE g_inst = nullptr;
bool g_disabled = false;
bool g_class_ok = false;
ULONGLONG g_last_spawn = 0;

int g_vx = 0;
int g_vy = 0;
int g_vw = 0;
int g_vh = 0;
float g_scale = 1.0f;

WinState* find(HWND hwnd) {
    for (std::size_t i = 0; i < g_wins.size(); ++i) {
        if (g_wins[i].hwnd == hwnd) return &g_wins[i];
    }
    return nullptr;
}

HFONT cf_font(int height, const wchar_t* face, int weight = FW_NORMAL) {
    return CreateFontW(-height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, face);
}

// ---------------------------------------------------------------
// 各种假窗口的绘制
// ---------------------------------------------------------------
void draw_errbox(const WinState& w, HDC dc) {
    const int W = w.w;
    const int H = w.h;
    int cap = static_cast<int>(34 * g_scale);
    if (cap < 26) cap = 26;

    HBRUSH brush = CreateSolidBrush(RGB(0xFF, 0xFF, 0xFF));
    RECT r = {0, 0, W, cap};
    FillRect(dc, &r, brush);
    DeleteObject(brush);

    brush = CreateSolidBrush(RGB(0xE3, 0xE3, 0xE3));
    RECT line = {0, cap - 1, W, cap};
    FillRect(dc, &line, brush);
    DeleteObject(brush);

    HFONT font = cf_font(static_cast<int>(14 * g_scale), UI_FACE, FW_BOLD);
    HGDIOBJ old_font = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0x1A, 0x1A, 0x1A));
    TextOutW(dc, static_cast<int>(12 * g_scale), static_cast<int>(8 * g_scale),
             ERR_TITLES[w.seed % TIT_N], static_cast<int>(wcslen(ERR_TITLES[w.seed % TIT_N])));

    SetTextColor(dc, RGB(0x40, 0x40, 0x40));
    TextOutW(dc, W - static_cast<int>(26 * g_scale), static_cast<int>(7 * g_scale),
             L"\u2715", 1);
    DeleteObject(SelectObject(dc, old_font));

    brush = CreateSolidBrush(RGB(0xF6, 0xF6, 0xF6));
    RECT body = {0, cap, W, H};
    FillRect(dc, &body, brush);
    DeleteObject(brush);

    HICON icon = LoadIcon(nullptr, IDI_ERROR);
    DrawIconEx(dc, static_cast<int>(20 * g_scale), cap + static_cast<int>(20 * g_scale), icon,
               static_cast<int>(34 * g_scale), static_cast<int>(34 * g_scale), 0, nullptr, DI_NORMAL);

    SetRect(&r, static_cast<int>(70 * g_scale), cap + static_cast<int>(18 * g_scale),
            W - static_cast<int>(20 * g_scale), H - static_cast<int>(58 * g_scale));
    font = cf_font(static_cast<int>(14 * g_scale), UI_FACE);
    old_font = SelectObject(dc, font);
    SetTextColor(dc, RGB(0x11, 0x11, 0x11));
    DrawTextW(dc, ERR_MSGS[w.seed % ERR_N], -1, &r, DT_LEFT | DT_TOP | DT_WORDBREAK);
    DeleteObject(SelectObject(dc, old_font));

    const int bw = static_cast<int>(96 * g_scale);
    const int bh = static_cast<int>(32 * g_scale);
    RECT br = {W - bw - static_cast<int>(20 * g_scale), H - bh - static_cast<int>(16 * g_scale),
               W - static_cast<int>(20 * g_scale), H - static_cast<int>(16 * g_scale)};

    brush = CreateSolidBrush(RGB(0xE1, 0xE1, 0xE1));
    FillRect(dc, &br, brush);
    DeleteObject(brush);

    HPEN pen = CreatePen(PS_SOLID, 1, RGB(0xAD, 0xAD, 0xAD));
    HGDIOBJ old_pen = SelectObject(dc, pen);
    HGDIOBJ old_brush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, br.left, br.top, br.right, br.bottom);
    SelectObject(dc, old_pen);
    SelectObject(dc, old_brush);
    DeleteObject(pen);

    font = cf_font(static_cast<int>(13 * g_scale), UI_FACE);
    old_font = SelectObject(dc, font);
    SetTextColor(dc, RGB(0x10, 0x10, 0x10));
    DrawTextW(dc, L"确定", -1, &br, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DeleteObject(SelectObject(dc, old_font));
}

void draw_cmd(const WinState& w, HDC dc) {
    const int W = w.w;
    const int H = w.h;
    int cap = static_cast<int>(30 * g_scale);
    if (cap < 24) cap = 24;

    HBRUSH brush = CreateSolidBrush(RGB(0x1E, 0x1E, 0x1E));
    RECT r = {0, 0, W, cap};
    FillRect(dc, &r, brush);
    DeleteObject(brush);

    HFONT font = cf_font(static_cast<int>(13 * g_scale), UI_FACE);
    HGDIOBJ old_font = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0xE6, 0xE6, 0xE6));
    TextOutW(dc, static_cast<int>(10 * g_scale), static_cast<int>(6 * g_scale),
             L"C:\\Windows\\System32\\cmd.exe", -1);
    DeleteObject(SelectObject(dc, old_font));

    brush = CreateSolidBrush(RGB(0x0C, 0x0C, 0x0C));
    RECT body = {0, cap, W, H};
    FillRect(dc, &body, brush);
    DeleteObject(brush);

    font = cf_font(static_cast<int>(15 * g_scale), MONO_FACE);
    old_font = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0xCC, 0xCC, 0xCC));

    int y = cap + static_cast<int>(10 * g_scale);
    const int line_height = static_cast<int>(21 * g_scale);
    for (int i = 0; i < CMD_N; ++i) {
        TextOutW(dc, static_cast<int>(10 * g_scale), y, CMD_LINES[i],
                 static_cast<int>(wcslen(CMD_LINES[i])));
        y += line_height;
    }

    if ((GetTickCount() / 400) & 1) {
        RECT cursor = {static_cast<int>(10 * g_scale), y,
                       static_cast<int>(20 * g_scale), y + line_height - 4};
        HBRUSH cursor_brush = CreateSolidBrush(RGB(0xCC, 0xCC, 0xCC));
        FillRect(dc, &cursor, cursor_brush);
        DeleteObject(cursor_brush);
    }
    DeleteObject(SelectObject(dc, old_font));
}

void draw_bsod(const WinState& w, HDC dc) {
    const int W = w.w;
    const int H = w.h;

    HBRUSH brush = CreateSolidBrush(RGB(0x00, 0x62, 0xA9));
    RECT rc = {0, 0, W, H};
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
    SetBkMode(dc, TRANSPARENT);

    HFONT font = cf_font(static_cast<int>(120 * g_scale), UI_FACE, FW_LIGHT);
    HGDIOBJ old_font = SelectObject(dc, font);
    SetTextColor(dc, RGB(0xFF, 0xFF, 0xFF));
    TextOutW(dc, static_cast<int>(110 * g_scale), static_cast<int>(120 * g_scale), L":(", 2);
    DeleteObject(SelectObject(dc, old_font));

    font = cf_font(static_cast<int>(26 * g_scale), UI_FACE);
    old_font = SelectObject(dc, font);
    RECT r = {static_cast<int>(110 * g_scale), static_cast<int>(300 * g_scale),
              static_cast<int>(900 * g_scale), static_cast<int>(420 * g_scale)};
    DrawTextW(dc, L"你的电脑遇到问题，需要重新启动。\r\n我们只收集某些错误信息，然后为你重新启动。",
              -1, &r, DT_LEFT | DT_TOP | DT_WORDBREAK);
    DeleteObject(SelectObject(dc, old_font));

    font = cf_font(static_cast<int>(26 * g_scale), UI_FACE);
    old_font = SelectObject(dc, font);
    wchar_t buf[64];
    swprintf(buf, 64, L"%d%% 完成", w.pct);
    TextOutW(dc, static_cast<int>(110 * g_scale), static_cast<int>(470 * g_scale),
             buf, static_cast<int>(wcslen(buf)));
    DeleteObject(SelectObject(dc, old_font));

    font = cf_font(static_cast<int>(15 * g_scale), MONO_FACE);
    old_font = SelectObject(dc, font);
    TextOutW(dc, static_cast<int>(110 * g_scale), static_cast<int>(600 * g_scale),
             L"停止代码：CRITICAL_PROCESS_DIED", -1);
    DeleteObject(SelectObject(dc, old_font));
}

void draw_update(const WinState& w, HDC dc) {
    const int W = w.w;
    const int H = w.h;

    HBRUSH brush = CreateSolidBrush(RGB(0x20, 0x20, 0x20));
    RECT rc = {0, 0, W, H};
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
    SetBkMode(dc, TRANSPARENT);

    HFONT font = cf_font(static_cast<int>(20 * g_scale), UI_FACE);
    HGDIOBJ old_font = SelectObject(dc, font);
    SetTextColor(dc, RGB(0xF0, 0xF0, 0xF0));
    TextOutW(dc, static_cast<int>(28 * g_scale), static_cast<int>(26 * g_scale),
             L"正在更新 Windows", -1);
    DeleteObject(SelectObject(dc, old_font));

    font = cf_font(static_cast<int>(15 * g_scale), UI_FACE);
    old_font = SelectObject(dc, font);
    SetTextColor(dc, RGB(0xB8, 0xB8, 0xB8));
    TextOutW(dc, static_cast<int>(28 * g_scale), static_cast<int>(62 * g_scale),
             L"请勿关闭计算机。这可能需要一些时间。", -1);
    DeleteObject(SelectObject(dc, old_font));

    RECT bar = {static_cast<int>(28 * g_scale), static_cast<int>(110 * g_scale),
                W - static_cast<int>(28 * g_scale), static_cast<int>(120 * g_scale)};
    brush = CreateSolidBrush(RGB(0x40, 0x40, 0x40));
    FillRect(dc, &bar, brush);
    DeleteObject(brush);

    RECT fill = bar;
    fill.right = fill.left + static_cast<LONG>((fill.right - fill.left) * w.pct / 100.0);
    brush = CreateSolidBrush(RGB(0x4C, 0xC2, 0xFF));
    FillRect(dc, &fill, brush);
    DeleteObject(brush);

    wchar_t buf[32];
    swprintf(buf, 32, L"%d%%", w.pct);
    font = cf_font(static_cast<int>(15 * g_scale), UI_FACE);
    old_font = SelectObject(dc, font);
    SetTextColor(dc, RGB(0xF0, 0xF0, 0xF0));
    TextOutW(dc, static_cast<int>(28 * g_scale), static_cast<int>(132 * g_scale),
             buf, static_cast<int>(wcslen(buf)));
    DeleteObject(SelectObject(dc, old_font));
}

void draw_final(const WinState& w, HDC dc) {
    const int W = w.w;
    const int H = w.h;

    HBRUSH brush = CreateSolidBrush(RGB(0x00, 0x00, 0x00));
    RECT rc = {0, 0, W, H};
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
    SetBkMode(dc, TRANSPARENT);

    HFONT font = cf_font(static_cast<int>(64 * g_scale), UI_FACE, FW_BOLD);
    HGDIOBJ old_font = SelectObject(dc, font);
    SetTextColor(dc, RGB(0xFF, 0xFF, 0xFF));
    RECT r = {0, H / 2 - static_cast<int>(120 * g_scale), W, H / 2};
    DrawTextW(dc, L"别慌，什么都没发生", -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DeleteObject(SelectObject(dc, old_font));

    font = cf_font(static_cast<int>(26 * g_scale), UI_FACE);
    old_font = SelectObject(dc, font);
    SetTextColor(dc, RGB(0x9A, 0x9A, 0x9A));
    RECT r2 = {0, H / 2 + static_cast<int>(10 * g_scale), W,
               H / 2 + static_cast<int>(80 * g_scale)};
    DrawTextW(dc, L"桌面图标位置已恢复，所有窗口即将关闭", -1, &r2,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DeleteObject(SelectObject(dc, old_font));

    long long remain = 0;
    if (w.life_ms > 0) {
        remain = static_cast<long long>(w.life_ms) -
                 static_cast<long long>(GetTickCount64() - w.born);
        if (remain < 0) remain = 0;
    }
    wchar_t buf[64];
    swprintf(buf, 64, L"%lld 秒后自动结束", remain / 1000);
    font = cf_font(static_cast<int>(22 * g_scale), UI_FACE);
    old_font = SelectObject(dc, font);
    SetTextColor(dc, RGB(0x6A, 0x6A, 0x6A));
    RECT r3 = {0, H / 2 + static_cast<int>(90 * g_scale), W,
               H / 2 + static_cast<int>(150 * g_scale)};
    DrawTextW(dc, buf, -1, &r3, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DeleteObject(SelectObject(dc, old_font));
}

void render(WinState& w) {
    if (!w.mem) return;
    switch (w.kind) {
        case KIND_ERRBOX: draw_errbox(w, w.mem); break;
        case KIND_CMD: draw_cmd(w, w.mem); break;
        case KIND_BSOD: draw_bsod(w, w.mem); break;
        case KIND_UPDATE: draw_update(w, w.mem); break;
        case KIND_FINAL: draw_final(w, w.mem); break;
        default: break;
    }
}

void ensure_backbuffer(WinState& w) {
    if (w.mem) return;
    HDC screen = GetDC(nullptr);
    w.mem = CreateCompatibleDC(screen);
    w.bmp = CreateCompatibleBitmap(screen, w.w, w.h);
    w.old_bmp = SelectObject(w.mem, w.bmp);
    ReleaseDC(nullptr, screen);

    HBRUSH black = CreateSolidBrush(RGB(0, 0, 0));
    RECT rc = {0, 0, w.w, w.h};
    FillRect(w.mem, &rc, black);
    DeleteObject(black);
}

void release(WinState& w) {
    if (w.hwnd) {
        DestroyWindow(w.hwnd);
        w.hwnd = nullptr;
    }
    if (w.mem) {
        if (w.old_bmp) SelectObject(w.mem, w.old_bmp);
        if (w.bmp) DeleteObject(w.bmp);
        DeleteDC(w.mem);
        w.mem = nullptr;
        w.bmp = nullptr;
        w.old_bmp = nullptr;
    }
}

LRESULT CALLBACK fake_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            WinState* w = find(hwnd);
            if (w) {
                ensure_backbuffer(*w);
                if (w->dirty) {
                    render(*w);
                    w->dirty = false;
                }
                if (w->mem) BitBlt(dc, 0, 0, w->w, w->h, w->mem, 0, 0, SRCCOPY);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_CLOSE: {
            WinState* w = find(hwnd);
            if (w) w->dead = true;
            return 0;
        }

        default:
            break;
    }
    (void)wp;
    (void)lp;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

void init(HINSTANCE inst, bool disabled) {
    g_inst = inst;
    g_disabled = disabled;
    g_wins.clear();
    g_last_spawn = 0;

    g_vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    g_vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    g_vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    g_vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (g_vw <= 0 || g_vh <= 0) {
        g_vx = 0;
        g_vy = 0;
        g_vw = GetSystemMetrics(SM_CXSCREEN);
        g_vh = GetSystemMetrics(SM_CYSCREEN);
    }
    g_scale = static_cast<float>(g_vh) / 1080.0f;
    if (g_scale < 0.5f) g_scale = 1.0f;

    WNDCLASSW wc;
    std::memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = fake_proc;
    wc.hInstance = inst;
    wc.lpszClassName = L"PrankFxFakeWin";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    g_class_ok = RegisterClassW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

bool spawn(int kind, int seed, int life_ms) {
    if (g_disabled || !g_class_ok) return false;
    if (static_cast<int>(g_wins.size()) >= MAX_KIDS) return false;

    const ULONGLONG now = GetTickCount64();
    if (g_last_spawn && now - g_last_spawn < static_cast<ULONGLONG>(SPAWN_GAP_MS)) return false;
    g_last_spawn = now;

    WinState w;
    w.kind = kind;
    w.seed = seed;
    w.life_ms = life_ms;
    w.born = now;
    w.last_progress = now;
    w.last_blink = now;
    w.phase = static_cast<float>(seed % 17) * 0.7f;

    int x = 0;
    int y = 0;
    const wchar_t* title = L"";

    switch (kind) {
        case KIND_ERRBOX: {
            w.w = static_cast<int>(460 * g_scale);
            w.h = static_cast<int>(220 * g_scale);
            x = g_vx + ri(0, std::max(1, g_vw - w.w));
            y = g_vy + ri(0, std::max(1, g_vh - w.h));
            w.drift = true;
            title = ERR_TITLES[seed % TIT_N];
            break;
        }
        case KIND_CMD: {
            w.w = static_cast<int>(700 * g_scale);
            w.h = static_cast<int>(360 * g_scale);
            x = g_vx + ri(0, std::max(1, g_vw - w.w));
            y = g_vy + ri(0, std::max(1, g_vh - w.h));
            w.drift = true;
            title = L"C:\\Windows\\System32\\cmd.exe";
            break;
        }
        case KIND_UPDATE: {
            w.w = static_cast<int>(560 * g_scale);
            w.h = static_cast<int>(190 * g_scale);
            x = g_vx + (g_vw - w.w) / 2;
            y = g_vy + (g_vh - w.h) / 2;
            title = L"Windows 更新";
            break;
        }
        case KIND_BSOD:
        case KIND_FINAL:
        default: {
            w.w = g_vw;
            w.h = g_vh;
            x = g_vx;
            y = g_vy;
            break;
        }
    }

    w.x = static_cast<float>(x);
    w.y = static_cast<float>(y);

    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                                L"PrankFxFakeWin", title, WS_POPUP,
                                x, y, w.w, w.h, nullptr, nullptr, g_inst, nullptr);
    if (!hwnd) {
        PF_DBG("[fakewin] CreateWindow 失败 kind=%d err=%lu\n", kind, GetLastError());
        return false;
    }
    w.hwnd = hwnd;
    g_wins.push_back(w);

    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(hwnd);
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    PF_DBG("[fakewin] kind=%d seed=%d life=%dms 当前窗口数=%d\n",
           kind, seed, life_ms, static_cast<int>(g_wins.size()));
    return true;
}

void tick() {
    if (g_wins.empty()) return;

    const ULONGLONG now = GetTickCount64();

    for (std::size_t i = 0; i < g_wins.size(); ++i) {
        WinState& w = g_wins[i];
        if (w.dead) continue;

        if (w.life_ms > 0 && now - w.born > static_cast<ULONGLONG>(w.life_ms)) {
            w.dead = true;
            continue;
        }

        // 飘动：只调 SetWindowPos，像素内容来自缓存位图
        if (w.drift) {
            const double t = static_cast<double>(now - w.born) * 0.001;
            const int nx = static_cast<int>(
                w.x + sinf(static_cast<float>(t) * 1.7f + w.phase) * 160.0f * g_scale);
            const int ny = static_cast<int>(
                w.y + cosf(static_cast<float>(t) * 1.3f + w.phase * 1.4f) * 110.0f * g_scale);
            SetWindowPos(w.hwnd, nullptr, nx, ny, 0, 0,
                         SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
        }

        if (w.kind == KIND_BSOD || w.kind == KIND_UPDATE) {
            if (now - w.last_progress > 400) {
                w.last_progress = now;
                const int cap = (w.kind == KIND_BSOD) ? 100 : 99;
                if (w.pct < cap) {
                    w.pct += ri(1, 4);
                    if (w.pct > cap) w.pct = cap;
                    w.dirty = true;
                    InvalidateRect(w.hwnd, nullptr, FALSE);
                }
            }
        } else if (w.kind == KIND_CMD) {
            if (now - w.last_blink > 400) {
                w.last_blink = now;
                w.dirty = true;
                InvalidateRect(w.hwnd, nullptr, FALSE);
            }
        } else if (w.kind == KIND_FINAL) {
            const int sec = w.life_ms > 0
                                ? (w.life_ms - static_cast<int>(now - w.born)) / 1000
                                : -1;
            if (sec != w.last_sec) {
                w.last_sec = sec;
                w.dirty = true;
                InvalidateRect(w.hwnd, nullptr, FALSE);
            }
        }
    }

    for (std::size_t i = 0; i < g_wins.size();) {
        if (g_wins[i].dead) {
            release(g_wins[i]);
            g_wins.erase(g_wins.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
}

void kill_all() {
    for (std::size_t i = 0; i < g_wins.size(); ++i) {
        release(g_wins[i]);
    }
    if (!g_wins.empty()) {
        PF_DBG("[fakewin] 已销毁 %d 个假窗口\n", static_cast<int>(g_wins.size()));
    }
    g_wins.clear();
}

int count() {
    return static_cast<int>(g_wins.size());
}

} // namespace pf::fakewin
