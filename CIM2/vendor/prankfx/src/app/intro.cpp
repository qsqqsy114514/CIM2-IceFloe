// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#include "app/intro.h"

namespace pf::intro {
namespace {

bool g_result = false;
bool g_done = false;
HWND g_hwnd = nullptr;

HFONT g_font_small = nullptr;
HFONT g_font_title = nullptr;
HFONT g_font_body = nullptr;
HFONT g_font_button = nullptr;

HFONT make_font(int pixel_height, bool bold, const wchar_t* face = L"Microsoft YaHei UI") {
    return CreateFontW(-pixel_height, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL,
                       FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, face);
}

void finish(bool start) {
    g_result = start;
    if (g_hwnd) DestroyWindow(g_hwnd);
}

void paint_intro(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);

    RECT rc;
    GetClientRect(hwnd, &rc);

    HBRUSH background = CreateSolidBrush(RGB(0x10, 0x12, 0x16));
    FillRect(dc, &rc, background);
    DeleteObject(background);

    RECT accent = {0, 0, rc.right, 4};
    HBRUSH accent_brush = CreateSolidBrush(RGB(0x2F, 0xD8, 0x6A));
    FillRect(dc, &accent, accent_brush);
    DeleteObject(accent_brush);

    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ old_font = SelectObject(dc, g_font_small);

    SetTextColor(dc, RGB(0x2F, 0xD8, 0x6A));
    RECT label = {32, 24, rc.right - 32, 48};
    DrawTextW(dc, L"PRANKFX · SYSTEM NOTICE", -1, &label,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    SelectObject(dc, g_font_title);
    SetTextColor(dc, RGB(0xF2, 0xF5, 0xF7));
    RECT title = {32, 54, rc.right - 32, 98};
    DrawTextW(dc, L"友情提示：前方高能（但真的无害）", -1, &title,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    SelectObject(dc, g_font_body);
    SetTextColor(dc, RGB(0xC8, 0xCE, 0xD4));
    RECT body = {32, 110, rc.right - 32, rc.bottom - 92};
    const wchar_t* text =
        L"你即将被整蛊，预计占用 1～2 分钟。\r\n"
        L"放心，本节目不删文件、不改注册表、不偷数据、不联网、不安装任何东西。\r\n"
        L"只会让你的桌面图标乱跑，外加数字雨、屏幕反色、假报错、一次假蓝屏和一点点赛博冒犯。\r\n"
        L"所以，放松点，just enjoy it。\r\n"
        L"实在受不了，随时按 Ctrl+Alt+F9 或 Ctrl+Alt+Q 跑路。";
    DrawTextW(dc, text, -1, &body, DT_LEFT | DT_TOP | DT_WORDBREAK);

    SelectObject(dc, old_font);
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK intro_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_font_small = make_font(12, true);
            g_font_title = make_font(26, true);
            g_font_body = make_font(15, false);
            g_font_button = make_font(15, true);

            HINSTANCE inst = reinterpret_cast<CREATESTRUCTW*>(lp)->hInstance;

            HWND start_button = CreateWindowExW(
                0, L"BUTTON", L"开始整活",
                WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                468, 330, 140, 38, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)), inst, nullptr);

            HWND cancel_button = CreateWindowExW(
                0, L"BUTTON", L"我认怂，退出",
                WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                316, 330, 140, 38, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)), inst, nullptr);

            if (g_font_button) {
                SendMessageW(start_button, WM_SETFONT,
                             reinterpret_cast<WPARAM>(g_font_button), TRUE);
                SendMessageW(cancel_button, WM_SETFONT,
                             reinterpret_cast<WPARAM>(g_font_button), TRUE);
            }
            return 0;
        }

        case WM_COMMAND:
            if (LOWORD(wp) == IDOK) {
                finish(true);
                return 0;
            }
            if (LOWORD(wp) == IDCANCEL) {
                finish(false);
                return 0;
            }
            return 0;

        case WM_CLOSE:
            finish(false);
            return 0;

        case WM_DESTROY:
            if (g_font_small) { DeleteObject(g_font_small); g_font_small = nullptr; }
            if (g_font_title) { DeleteObject(g_font_title); g_font_title = nullptr; }
            if (g_font_body) { DeleteObject(g_font_body); g_font_body = nullptr; }
            if (g_font_button) { DeleteObject(g_font_button); g_font_button = nullptr; }
            g_hwnd = nullptr;
            g_done = true;
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT:
            paint_intro(hwnd);
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

bool show(HINSTANCE inst) {
    g_result = false;
    g_done = false;
    g_hwnd = nullptr;

    WNDCLASSW wc;
    std::memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = intro_proc;
    wc.hInstance = inst;
    wc.lpszClassName = L"PrankFxIntro";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    if (!RegisterClassW(&wc)) return false;

    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
    RECT rc = {0, 0, 640, 400};
    AdjustWindowRect(&rc, style, FALSE);

    const int width = rc.right - rc.left;
    const int height = rc.bottom - rc.top;
    const int screen_w = GetSystemMetrics(SM_CXSCREEN);
    const int screen_h = GetSystemMetrics(SM_CYSCREEN);
    const int x = (screen_w - width) / 2;
    const int y = (screen_h - height) / 2;

    g_hwnd = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"PrankFX · 友情提示",
                             style, x, y, width, height,
                             nullptr, nullptr, inst, nullptr);
    if (!g_hwnd) {
        UnregisterClassW(wc.lpszClassName, inst);
        return false;
    }

    ShowWindow(g_hwnd, SW_SHOW);
    UpdateWindow(g_hwnd);
    SetForegroundWindow(g_hwnd);
    SetFocus(g_hwnd);

    MSG msg;
    while (!g_done) {
        if (GetMessageW(&msg, nullptr, 0, 0) <= 0) break;

        // 无论焦点在窗口还是按钮上，Esc / Enter 都能生效
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_ESCAPE) {
                finish(false);
                break;
            }
            if (msg.wParam == VK_RETURN) {
                finish(true);
                break;
            }
        }

        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_hwnd) DestroyWindow(g_hwnd);
    UnregisterClassW(wc.lpszClassName, inst);
    return g_result;
}

} // namespace pf::intro
