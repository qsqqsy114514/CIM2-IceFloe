// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#include "desktop/desk.h"

#include <commctrl.h>

namespace pf::desk {
namespace {

HWND g_lv = nullptr;          // 桌面（或自建）SysListView32
HWND g_self_host = nullptr;   // selflist 模式下的宿主全屏窗口
DWORD g_lv_pid = 0;
HANDLE g_lv_proc = nullptr;
LPVOID g_mem_remote = nullptr;
BYTE* g_mem_local = nullptr;

bool g_attached = false;
bool g_selflist = false;

int g_dw = 1920;
int g_dh = 1080;
float g_scale = 1.0f;

std::vector<Icon> g_icons;

LONG_PTR g_saved_style = 0;
DWORD g_saved_ex = 0;
LPARAM g_saved_spacing = 0;
bool g_style_hacked = false;

int g_lv_fail = 0;

HINSTANCE g_inst = nullptr;
int g_self_n = 42;

inline LPVOID rem_ptr(std::size_t off) {
    return g_selflist ? static_cast<LPVOID>(g_mem_local + off)
                      : static_cast<LPVOID>(static_cast<BYTE*>(g_mem_remote) + off);
}

bool rem_write(std::size_t off, const void* src, std::size_t n) {
    if (g_selflist) {
        std::memcpy(g_mem_local + off, src, n);
        return true;
    }
    SIZE_T done = 0;
    return WriteProcessMemory(g_lv_proc, static_cast<BYTE*>(g_mem_remote) + off, src, n, &done) != 0;
}

bool rem_read(std::size_t off, void* dst, std::size_t n) {
    if (g_selflist) {
        std::memcpy(dst, g_mem_local + off, n);
        return true;
    }
    SIZE_T done = 0;
    return ReadProcessMemory(g_lv_proc, static_cast<BYTE*>(g_mem_remote) + off, dst, n, &done) != 0;
}

// 发给 ListView 的消息。跨进程时带 100ms 超时，避免 explorer 卡住把本进程拖死。
LRESULT lv_send(UINT msg, WPARAM wp, LPARAM lp) {
    if (g_selflist) return SendMessageW(g_lv, msg, wp, lp);

    if (g_lv_fail > 200) return 0;
    DWORD_PTR res = 0;
    if (!SendMessageTimeoutW(g_lv, msg, wp, lp, SMTO_ABORTIFHUNG | SMTO_NORMAL, 100, &res)) {
        ++g_lv_fail;
        return 0;
    }
    if (g_lv_fail > 0) --g_lv_fail;
    return static_cast<LRESULT>(res);
}

BOOL CALLBACK enum_worker_proc(HWND hwnd, LPARAM lp) {
    wchar_t cls[64] = {0};
    GetClassNameW(hwnd, cls, 64);
    if (wcscmp(cls, L"WorkerW") == 0) {
        HWND def_view = FindWindowExW(hwnd, nullptr, L"SHELLDLL_DefView", nullptr);
        if (def_view) {
            *reinterpret_cast<HWND*>(lp) = def_view;
            return FALSE;
        }
    }
    return TRUE;
}

HWND find_desktop_listview() {
    HWND progman = FindWindowW(L"Progman", nullptr);
    HWND def_view = nullptr;

    if (progman) {
        def_view = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
    }
    if (!def_view) {
        HWND found = nullptr;
        EnumWindows(enum_worker_proc, reinterpret_cast<LPARAM>(&found));
        def_view = found;
    }
    if (!def_view) return nullptr;

    return FindWindowExW(def_view, nullptr, L"SysListView32", nullptr);
}

LRESULT CALLBACK self_host_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND: {
            HDC dc = reinterpret_cast<HDC>(wp);
            RECT rc;
            GetClientRect(hwnd, &rc);
            HBRUSH brush = CreateSolidBrush(RGB(0x1B, 0x2A, 0x44));
            FillRect(dc, &rc, brush);
            DeleteObject(brush);
            return 1;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool selflist_build() {
    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&icc);

    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw <= 0 || vh <= 0) {
        vx = vy = 0;
        vw = GetSystemMetrics(SM_CXSCREEN);
        vh = GetSystemMetrics(SM_CYSCREEN);
    }

    WNDCLASSW wc;
    std::memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = self_host_proc;
    wc.hInstance = g_inst;
    wc.lpszClassName = L"PrankFxSelfHost";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    if (!RegisterClassW(&wc)) return false;

    g_self_host = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"prankfx-desktop",
                                  WS_POPUP, vx, vy, vw, vh, nullptr, nullptr, g_inst, nullptr);
    if (!g_self_host) return false;

    g_lv = CreateWindowExW(0, WC_LISTVIEWW, L"",
                           WS_CHILD | WS_VISIBLE | LVS_ICON | LVS_NOCOLUMNHEADER | LVS_SHOWSELALWAYS,
                           0, 0, vw, vh, g_self_host, nullptr, g_inst, nullptr);
    if (!g_lv) return false;

    ListView_SetBkColor(g_lv, RGB(0x1B, 0x2A, 0x44));
    ListView_SetTextBkColor(g_lv, RGB(0x1B, 0x2A, 0x44));
    ListView_SetTextColor(g_lv, RGB(0xFF, 0xFF, 0xFF));

    int sz = GetSystemMetrics(SM_CXICON);
    HIMAGELIST il = ImageList_Create(sz, sz, ILC_COLOR32 | ILC_MASK, 8, 0);
    const LPWSTR stock[] = {
        IDI_APPLICATION, IDI_ERROR, IDI_WARNING, IDI_INFORMATION,
        IDI_SHIELD, IDI_EXCLAMATION, IDI_HAND, IDI_QUESTION
    };
    for (int i = 0; i < 8; ++i) {
        ImageList_AddIcon(il, LoadIcon(nullptr, stock[i]));
    }
    ListView_SetImageList(g_lv, il, LVSIL_NORMAL);

    static const wchar_t* kNames[] = {
        L"此电脑", L"回收站", L"控制面板", L"网络", L"记事本", L"命令提示符",
        L"浏览器", L"游戏", L"文档", L"下载", L"图片", L"音乐"
    };

    LVITEMW item;
    std::memset(&item, 0, sizeof(item));
    int total = g_self_n;
    if (total < 1) total = 1;
    if (total > 200) total = 200;

    for (int i = 0; i < total; ++i) {
        item.mask = LVIF_TEXT | LVIF_IMAGE;
        item.iItem = i;
        item.iSubItem = 0;
        item.iImage = i % 8;

        wchar_t buf[64];
        swprintf(buf, 64, L"%ls %d", kNames[i % 12], i / 12 ? i / 12 + 1 : 1);
        item.pszText = buf;
        ListView_InsertItem(g_lv, &item);
    }

    g_lv_pid = GetCurrentProcessId();
    ShowWindow(g_self_host, SW_SHOW);
    UpdateWindow(g_self_host);

    PF_DBG("[selflist] 自建 SysListView32，%d 个图标，尺寸 %dx%d\n", total, vw, vh);
    return true;
}

void set_icon_pos(int idx, int x, int y) {
    x = clampi(x, 0, 32767);
    y = clampi(y, 0, 32767);
    lv_send(LVM_SETITEMPOSITION, static_cast<WPARAM>(idx),
            static_cast<LPARAM>(MAKELPARAM(x, y)));
}

} // namespace

bool attach(HINSTANCE inst, bool force_selflist, int self_n) {
    g_inst = inst;
    g_self_n = self_n;
    g_selflist = force_selflist;

    if (!g_selflist) g_lv = find_desktop_listview();

    if (!g_lv) {
        if (!g_selflist) {
            PF_DBG("[attach] 未找到真实桌面 SysListView32（无 explorer？），回退 selflist\n");
        }
        g_selflist = true;
        if (!selflist_build()) return false;
    }

    GetWindowThreadProcessId(g_lv, &g_lv_pid);

    if (g_selflist) {
        g_mem_local = static_cast<BYTE*>(std::malloc(REM_SIZE));
        if (!g_mem_local) return false;
        std::memset(g_mem_local, 0, REM_SIZE);
    } else {
        g_lv_proc = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE |
                                PROCESS_QUERY_INFORMATION, FALSE, g_lv_pid);
        if (!g_lv_proc) {
            PF_DBG("[attach] OpenProcess 失败 err=%lu\n", GetLastError());
            return false;
        }
        g_mem_remote = VirtualAllocEx(g_lv_proc, nullptr, REM_SIZE,
                                      MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!g_mem_remote) {
            PF_DBG("[attach] VirtualAllocEx 失败 err=%lu\n", GetLastError());
            return false;
        }
    }

    int count = static_cast<int>(lv_send(LVM_GETITEMCOUNT, 0, 0));
    PF_DBG("[attach] ListView=%p pid=%lu 图标数=%d selflist=%d\n",
           static_cast<void*>(g_lv), static_cast<unsigned long>(g_lv_pid), count,
           static_cast<int>(g_selflist));
    if (count <= 0) return false;

    RECT rc;
    if (!GetClientRect(g_lv, &rc)) SetRect(&rc, 0, 0, 1920, 1080);
    g_dw = rc.right - rc.left;
    g_dh = rc.bottom - rc.top;
    if (g_dw <= 0 || g_dh <= 0) {
        g_dw = 1920;
        g_dh = 1080;
    }
    g_scale = static_cast<float>(g_dh) / 1080.0f;

    // 备份窗口样式与扩展样式，关掉自动排列 / 对齐网格，否则 SETITEMPOSITION 无效
    g_saved_style = GetWindowLongPtrW(g_lv, GWL_STYLE);
    g_saved_ex = static_cast<DWORD>(lv_send(LVM_GETEXTENDEDLISTVIEWSTYLE, 0, 0));
    g_saved_spacing = lv_send(LVM_SETICONSPACING, 0,
                              static_cast<LPARAM>(MAKELPARAM(-1, -1)));
    if (g_saved_spacing == 0) {
        g_saved_spacing = static_cast<LPARAM>(MAKELPARAM(-1, -1));
    }
    lv_send(LVM_SETICONSPACING, 0, g_saved_spacing); // 立刻还原，仅为了取到旧值

    if (!g_selflist) {
        SetWindowLongPtrW(g_lv, GWL_STYLE, g_saved_style & ~static_cast<LONG_PTR>(LVS_AUTOARRANGE));
        lv_send(LVM_SETEXTENDEDLISTVIEWSTYLE, 0, g_saved_ex & ~LVS_EX_SNAPTOGRID);
        g_style_hacked = true;
    }

    // 读取每个图标的原始位置与文字
    g_icons.clear();
    g_icons.reserve(static_cast<std::size_t>(count));

    for (int i = 0; i < count; ++i) {
        Icon icon;
        icon.idx = i;
        icon.phase = rr(0.0f, 6.28318f);

        POINT pos;
        std::memset(&pos, 0, sizeof(pos));
        if (lv_send(LVM_GETITEMPOSITION, static_cast<WPARAM>(i),
                    reinterpret_cast<LPARAM>(rem_ptr(512)))) {
            if (rem_read(512, &pos, sizeof(pos))) icon.home = pos;
        }
        icon.pos = icon.home;

        wchar_t text[MAX_LABEL] = {0};
        LVITEMW lvi;
        std::memset(&lvi, 0, sizeof(lvi));
        lvi.mask = LVIF_TEXT;
        lvi.iItem = i;
        lvi.iSubItem = 0;
        lvi.pszText = static_cast<LPWSTR>(rem_ptr(1024));
        lvi.cchTextMax = MAX_LABEL;

        if (rem_write(0, &lvi, sizeof(lvi)) &&
            lv_send(LVM_GETITEMTEXTW, static_cast<WPARAM>(i),
                    reinterpret_cast<LPARAM>(rem_ptr(0))) > 0) {
            rem_read(1024, text, sizeof(text) - 2);
            text[MAX_LABEL - 1] = 0;
        }
        icon.label = text;

        g_icons.push_back(icon);
    }

    g_attached = true;
    PF_DBG("[attach] 就绪：%d 个图标，桌面 %dx%d\n",
           static_cast<int>(g_icons.size()), g_dw, g_dh);
    if (!g_icons.empty()) {
        PF_DBG("[attach] 图标[0] = \"%ls\" @ (%d,%d)\n",
               g_icons[0].label.c_str(), g_icons[0].home.x, g_icons[0].home.y);
    }
    return true;
}

void restore() {
    if (g_lv) {
        PF_DBG("[restore] 恢复 %d 个图标位置与列表样式\n", static_cast<int>(g_icons.size()));

        for (std::size_t i = 0; i < g_icons.size(); ++i) {
            set_icon_pos(g_icons[i].idx, g_icons[i].home.x, g_icons[i].home.y);
        }

        if (g_style_hacked) {
            SetWindowLongPtrW(g_lv, GWL_STYLE, g_saved_style);
            lv_send(LVM_SETEXTENDEDLISTVIEWSTYLE, 0, g_saved_ex);
            lv_send(LVM_SETICONSPACING, 0, g_saved_spacing);
        }
        InvalidateRect(g_lv, nullptr, TRUE);
    }

    if (g_mem_remote && g_lv_proc) {
        VirtualFreeEx(g_lv_proc, g_mem_remote, 0, MEM_RELEASE);
        g_mem_remote = nullptr;
    }
    if (g_lv_proc) {
        CloseHandle(g_lv_proc);
        g_lv_proc = nullptr;
    }
    if (g_mem_local) {
        std::free(g_mem_local);
        g_mem_local = nullptr;
    }
    if (g_self_host) {
        DestroyWindow(g_self_host);
        g_self_host = nullptr;
        g_lv = nullptr;
    }

    g_icons.clear();
    g_style_hacked = false;
    g_attached = false;
    g_selflist = false;
}

bool attached() {
    return g_attached;
}

bool is_selflist() {
    return g_selflist;
}

std::vector<Icon>& icons() {
    return g_icons;
}

int width() {
    return g_dw;
}

int height() {
    return g_dh;
}

float scale() {
    return g_scale;
}

void apply() {
    if (!g_attached) return;
    for (std::size_t i = 0; i < g_icons.size(); ++i) {
        set_icon_pos(g_icons[i].idx, static_cast<int>(g_icons[i].pos.x),
                     static_cast<int>(g_icons[i].pos.y));
    }
}

void set_spacing(int pixels) {
    lv_send(LVM_SETICONSPACING, 0, static_cast<LPARAM>(MAKELPARAM(pixels, pixels)));
}

POINT cursor() {
    POINT pos;
    GetCursorPos(&pos);
    if (g_lv) ScreenToClient(g_lv, &pos);
    return pos;
}

} // namespace pf::desk
