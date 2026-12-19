// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#include "overlay/overlay.h"

#include <cwchar>

namespace pf::overlay {
namespace {

// 半角片假名 + 数字 + 大写字母，经典数字雨字符集
const wchar_t* RAIN_GLYPHS =
    L"0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    L"ｱｲｳｴｵｶｷｸｹｺｻｼｽｾｿﾀﾁﾂﾃﾄﾅﾆﾇﾈﾉﾊﾋﾌﾍﾎﾏﾐﾑﾒﾓﾔﾕﾖﾗﾘﾙﾚﾛﾜﾝ";

const int MAX_TAIL = 32;

struct Drop {
    float y = 0.0f;
    float speed = 0.0f;
    int len = 10;
    wchar_t ch[MAX_TAIL] = {0};
};

HWND g_hwnd = nullptr;
HDC g_mem = nullptr;
HBITMAP g_bmp = nullptr;
HGDIOBJ g_old_bmp = nullptr;
HFONT g_rain_font = nullptr;
HFONT g_small_font = nullptr;

int g_vx = 0;
int g_vy = 0;
int g_w = 0;
int g_h = 0;
int g_cellw = 14;
int g_cellh = 22;
float g_scale = 1.0f;

std::vector<Drop> g_drops;
float g_rain = 0.0f;
float g_hud = 0.0f;
float g_scan = 0.0f;
float g_crt = 0.0f;

bool g_class_ok = false;
bool g_active = false;
ULONGLONG g_last_paint = 0;
double g_anim = 0.0;

wchar_t rand_glyph() {
    const int n = static_cast<int>(wcslen(RAIN_GLYPHS));
    if (n <= 0) return L'0';
    return RAIN_GLYPHS[xrnd() % static_cast<std::uint32_t>(n)];
}

void reset_drop(Drop& d, bool spawn_above) {
    d.y = spawn_above ? -rr(0.0f, static_cast<float>(g_h) * 0.6f)
                      : -rr(0.0f, static_cast<float>(g_h));
    d.speed = rr(160.0f, 520.0f) * g_scale;
    d.len = ri(7, 24);
    if (d.len > MAX_TAIL) d.len = MAX_TAIL;
    for (int i = 0; i < MAX_TAIL; ++i) d.ch[i] = rand_glyph();
}

void init_drops() {
    const int cols = (g_w + g_cellw - 1) / g_cellw;
    g_drops.assign(static_cast<std::size_t>(std::max(1, cols)), Drop{});
    for (std::size_t i = 0; i < g_drops.size(); ++i) {
        reset_drop(g_drops[i], false);
        g_drops[i].y = rr(-static_cast<float>(g_h), static_cast<float>(g_h));
    }
}

void ensure_surface() {
    if (g_mem) return;
    HDC screen = GetDC(nullptr);
    g_mem = CreateCompatibleDC(screen);
    g_bmp = CreateCompatibleBitmap(screen, g_w, g_h);
    g_old_bmp = SelectObject(g_mem, g_bmp);
    ReleaseDC(nullptr, screen);
}

void fill_black(HDC dc) {
    RECT rc = {0, 0, g_w, g_h};
    HBRUSH brush = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
}

// 用水平 / 垂直渐变画出偏黑的暗角。远端是纯黑，会被色键抠成透明。
void gradient_edge(HDC dc, const RECT& rc, bool vertical, bool reverse) {
    TRIVERTEX v[2];
    std::memset(v, 0, sizeof(v));

    const COLOR16 dark = 0x0101;   // 约等于 RGB(1,1,1)
    const COLOR16 clear_c = 0x0000;
    const COLOR16 near_c = reverse ? clear_c : dark;
    const COLOR16 far_c = reverse ? dark : clear_c;

    if (vertical) {
        v[0].x = rc.left;
        v[0].y = rc.top;
        v[0].Red = near_c;
        v[0].Green = near_c;
        v[0].Blue = near_c;
        v[0].Alpha = 0xFF00;

        v[1].x = rc.right;
        v[1].y = rc.bottom;
        v[1].Red = far_c;
        v[1].Green = far_c;
        v[1].Blue = far_c;
        v[1].Alpha = 0xFF00;
    } else {
        v[0].x = rc.left;
        v[0].y = rc.top;
        v[0].Red = near_c;
        v[0].Green = near_c;
        v[0].Blue = near_c;
        v[0].Alpha = 0xFF00;

        v[1].x = rc.right;
        v[1].y = rc.bottom;
        v[1].Red = far_c;
        v[1].Green = far_c;
        v[1].Blue = far_c;
        v[1].Alpha = 0xFF00;
    }

    GRADIENT_RECT gr;
    gr.UpperLeft = 0;
    gr.LowerRight = 1;
    GradientFill(dc, v, 2, &gr, 1, vertical ? GRADIENT_FILL_RECT_V : GRADIENT_FILL_RECT_H);
}

void draw_vignette(HDC dc) {
    const int band_x = static_cast<int>(g_w * 0.10f);
    const int band_y = static_cast<int>(g_h * 0.12f);
    if (band_x <= 0 || band_y <= 0) return;

    RECT top = {0, 0, g_w, band_y};
    gradient_edge(dc, top, true, false);

    RECT bottom = {0, g_h - band_y, g_w, g_h};
    gradient_edge(dc, bottom, true, true);

    RECT left = {0, 0, band_x, g_h};
    gradient_edge(dc, left, false, false);

    RECT right = {g_w - band_x, 0, g_w, g_h};
    gradient_edge(dc, right, false, true);
}

void draw_scanlines(HDC dc) {
    if (g_scan <= 0.01f) return;
    const int tint = static_cast<int>(3 + 10 * g_scan);
    HBRUSH brush = CreateSolidBrush(RGB(0, tint, tint / 2));
    for (int y = 0; y < g_h; y += 4) {
        RECT line = {0, y, g_w, y + 1};
        FillRect(dc, &line, brush);
    }
    DeleteObject(brush);
}

void draw_rain(HDC dc) {
    if (g_rain <= 0.01f) return;

    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ old_font = SelectObject(dc, g_rain_font);

    const int cols = static_cast<int>(g_drops.size());
    const int bucket = clampi(static_cast<int>(g_rain * 10.0f + 0.5f), 1, 10);

    for (int i = 0; i < cols; ++i) {
        // 按比例抽稀：低强度时只保留一部分列，密度过渡更自然
        if (bucket < 10 && (i * 7) % 10 >= bucket) continue;

        const Drop& d = g_drops[static_cast<std::size_t>(i)];
        const int x = i * g_cellw;
        const int head = static_cast<int>(d.y);

        for (int j = 0; j < d.len; ++j) {
            const int y = head - j * g_cellh;
            if (y < -g_cellh || y > g_h) continue;

            const int gi = (j * 3 + i) % MAX_TAIL;
            wchar_t s[2] = {d.ch[gi], 0};

            if (j == 0) {
                SetTextColor(dc, RGB(210, 255, 220));
            } else {
                const float f = 1.0f - static_cast<float>(j) / static_cast<float>(d.len);
                const int g = static_cast<int>(45 + 200 * f);
                const int r = static_cast<int>(20 + 110 * f * f);
                const int b = static_cast<int>(35 + 70 * f);
                SetTextColor(dc, RGB(r, g, b));
            }
            TextOutW(dc, x, y, s, 1);
        }
    }

    SelectObject(dc, old_font);
}

void draw_hud(HDC dc) {
    if (g_hud <= 0.01f) return;

    const int a = clampi(static_cast<int>(60 + 195 * g_hud), 0, 255);
    const COLORREF main = RGB(0, a, static_cast<int>(a * 0.32f));

    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ old_font = SelectObject(dc, g_small_font);
    SetTextColor(dc, main);
    TextOutW(dc, 26, 20, L"PRANKFX // SYS.MONITOR", 22);
    TextOutW(dc, 26, 42, L"MODE: OVERDRIVE", 15);

    const int up = static_cast<int>(g_anim);
    wchar_t buf[96];
    swprintf(buf, 96, L"UPTIME %02d:%02d  MEM 99%%  PID %lu",
             (up / 60) % 100, up % 60,
             static_cast<unsigned long>(GetCurrentProcessId()));
    SIZE sz;
    std::memset(&sz, 0, sizeof(sz));
    GetTextExtentPoint32W(dc, buf, static_cast<int>(wcslen(buf)), &sz);
    TextOutW(dc, g_w - sz.cx - 26, 20, buf, static_cast<int>(wcslen(buf)));

    static const wchar_t* kLogs[] = {
        L"[OK] 图标位置已接管",
        L"[..] 正在重排桌面网格",
        L"[OK] 键盘输入已旁路（假的）",
        L"[..] 扫描 143,221 个文件",
        L"[!!] 检测到 3 个无关紧要的异常"
    };
    const int log_n = static_cast<int>(sizeof(kLogs) / sizeof(kLogs[0]));
    const int base = static_cast<int>(g_anim) % log_n;
    int y = g_h - 26 - 5 * 20;
    for (int i = 0; i < 5; ++i) {
        SetTextColor(dc, i == 4 ? RGB(a, static_cast<int>(a * 0.55f), 0) : main);
        const wchar_t* line = kLogs[(base + i) % log_n];
        TextOutW(dc, 26, y + i * 20, line, static_cast<int>(wcslen(line)));
    }

    // 四角框
    HPEN pen = CreatePen(PS_SOLID, 2, main);
    HGDIOBJ old_pen = SelectObject(dc, pen);
    HGDIOBJ old_brush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    const int m = 14;
    const int len = 46;
    MoveToEx(dc, m, m, nullptr); LineTo(dc, m + len, m); LineTo(dc, m, m + len);
    MoveToEx(dc, g_w - m, m, nullptr); LineTo(dc, g_w - m - len, m); LineTo(dc, g_w - m, m + len);
    MoveToEx(dc, m, g_h - m, nullptr); LineTo(dc, m + len, g_h - m); LineTo(dc, m, g_h - m - len);
    MoveToEx(dc, g_w - m, g_h - m, nullptr); LineTo(dc, g_w - m - len, g_h - m);
    LineTo(dc, g_w - m, g_h - m - len);

    const int cx = g_w / 2;
    const int cy = g_h / 2;
    MoveToEx(dc, cx - 22, cy, nullptr); LineTo(dc, cx - 6, cy);
    MoveToEx(dc, cx + 6, cy, nullptr); LineTo(dc, cx + 22, cy);
    MoveToEx(dc, cx, cy - 22, nullptr); LineTo(dc, cx, cy - 6);
    MoveToEx(dc, cx, cy + 6, nullptr); LineTo(dc, cx, cy + 22);

    SelectObject(dc, old_brush);
    SelectObject(dc, old_pen);
    DeleteObject(pen);

    SelectObject(dc, old_font);
}

void draw_crt(HDC dc) {
    if (g_crt <= 0.01f) return;

    const float k = std::min(1.0f, g_crt);
    const int band = static_cast<int>(g_h * 0.5f * k);
    if (band > 0) {
        HBRUSH brush = CreateSolidBrush(RGB(1, 1, 1));   // 不能是纯黑，否则被色键抠掉
        RECT top = {0, 0, g_w, band};
        FillRect(dc, &top, brush);
        RECT bottom = {0, g_h - band, g_w, g_h};
        FillRect(dc, &bottom, brush);
        DeleteObject(brush);
    }

    const int lh = static_cast<int>(3 + 5 * k);
    const int cy = g_h / 2;
    HBRUSH line = CreateSolidBrush(RGB(205, 255, 215));
    RECT lr = {0, cy - lh / 2, g_w, cy - lh / 2 + lh};
    FillRect(dc, &lr, line);
    DeleteObject(line);
}

void paint(HDC dc) {
    fill_black(dc);
    draw_scanlines(dc);
    draw_vignette(dc);
    draw_rain(dc);
    draw_hud(dc);
    draw_crt(dc);
}

void update_drops(double dt) {
    const float fdt = static_cast<float>(dt);
    for (std::size_t i = 0; i < g_drops.size(); ++i) {
        Drop& d = g_drops[i];
        d.y += d.speed * fdt * (0.65f + g_rain);

        if (d.y - static_cast<float>(d.len * g_cellh) > static_cast<float>(g_h)) {
            reset_drop(d, true);
        }

        // 偶尔换掉尾迹中的一个字符，制造闪烁感
        if ((xrnd() & 0x3F) == 0) {
            d.ch[xrnd() % MAX_TAIL] = rand_glyph();
        }
    }
}

LRESULT CALLBACK overlay_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            ensure_surface();
            if (g_mem) {
                paint(g_mem);
                BitBlt(dc, 0, 0, g_w, g_h, g_mem, 0, 0, SRCCOPY);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_NCHITTEST:
            return HTTRANSPARENT;

        default:
            break;
    }
    (void)wp;
    (void)lp;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

void init(HINSTANCE inst) {
    g_vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    g_vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    g_w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    g_h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (g_w <= 0 || g_h <= 0) {
        g_vx = 0;
        g_vy = 0;
        g_w = GetSystemMetrics(SM_CXSCREEN);
        g_h = GetSystemMetrics(SM_CYSCREEN);
    }
    g_scale = static_cast<float>(g_h) / 1080.0f;
    if (g_scale < 0.5f) g_scale = 1.0f;

    g_cellh = static_cast<int>(18 * g_scale);
    if (g_cellh < 12) g_cellh = 12;
    g_cellw = static_cast<int>(13 * g_scale);
    if (g_cellw < 9) g_cellw = 9;

    g_rain_font = CreateFontW(-g_cellh, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              ANTIALIASED_QUALITY, FIXED_PITCH | FF_MODERN, L"MS Gothic");
    g_small_font = CreateFontW(-static_cast<int>(14 * g_scale), 0, 0, 0, FW_NORMAL,
                               FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                               CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                               FIXED_PITCH | FF_MODERN, L"Consolas");

    init_drops();

    WNDCLASSW wc;
    std::memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = overlay_proc;
    wc.hInstance = inst;
    wc.lpszClassName = L"PrankFxOverlay";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    g_class_ok = RegisterClassW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    if (!g_class_ok) return;

    g_hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW |
            WS_EX_TOPMOST | WS_EX_NOACTIVATE,
        L"PrankFxOverlay", L"prankfx-overlay", WS_POPUP,
        g_vx, g_vy, g_w, g_h, nullptr, nullptr, inst, nullptr);
    if (!g_hwnd) return;

    SetLayeredWindowAttributes(g_hwnd, RGB(0, 0, 0), 255, LWA_COLORKEY);

    ShowWindow(g_hwnd, SW_SHOWNOACTIVATE);
    ensure_surface();
    if (g_mem) {
        fill_black(g_mem);
        HDC dc = GetDC(g_hwnd);
        BitBlt(dc, 0, 0, g_w, g_h, g_mem, 0, 0, SRCCOPY);
        ReleaseDC(g_hwnd, dc);
    }

    g_last_paint = 0;
    g_anim = 0.0;
    g_active = false;
    PF_DBG("[overlay] 全屏叠加层就绪 %dx%d @ (%d,%d)\n", g_w, g_h, g_vx, g_vy);
}

void render(double now_ms, float rain, float hud, float scan, float crt) {
    if (!g_hwnd) return;

    const bool active = rain > 0.01f || hud > 0.01f || scan > 0.01f || crt > 0.01f;
    if (!active) {
        if (g_active) clear();
        return;
    }

    g_rain = rain;
    g_hud = hud;
    g_scan = scan;
    g_crt = crt;

    if (now_ms - static_cast<double>(g_last_paint) < 30.0) return;

    double dt = (now_ms - static_cast<double>(g_last_paint)) / 1000.0;
    g_last_paint = static_cast<ULONGLONG>(now_ms);
    if (dt <= 0.0 || dt > 0.2) dt = 0.033;
    g_anim += dt;

    if (g_rain > 0.01f) update_drops(dt);

    g_active = true;
    InvalidateRect(g_hwnd, nullptr, FALSE);
}

void clear() {
    g_active = false;
    g_rain = g_hud = g_scan = g_crt = 0.0f;
    if (!g_hwnd || !g_mem) return;

    fill_black(g_mem);
    HDC dc = GetDC(g_hwnd);
    BitBlt(dc, 0, 0, g_w, g_h, g_mem, 0, 0, SRCCOPY);
    ReleaseDC(g_hwnd, dc);
}

void destroy() {
    if (g_hwnd) {
        DestroyWindow(g_hwnd);
        g_hwnd = nullptr;
    }
    if (g_mem) {
        if (g_old_bmp) SelectObject(g_mem, g_old_bmp);
        if (g_bmp) DeleteObject(g_bmp);
        DeleteDC(g_mem);
        g_mem = nullptr;
        g_bmp = nullptr;
        g_old_bmp = nullptr;
    }
    if (g_rain_font) { DeleteObject(g_rain_font); g_rain_font = nullptr; }
    if (g_small_font) { DeleteObject(g_small_font); g_small_font = nullptr; }
    g_drops.clear();
}

} // namespace pf::overlay
