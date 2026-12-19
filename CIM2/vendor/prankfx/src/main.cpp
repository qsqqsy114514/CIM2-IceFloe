// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#include "app/director.h"
#include "app/intro.h"
#include "core/common.h"
#include "core/config.h"
#include "desktop/desk.h"
#include "fake/fakewin.h"
#include "overlay/overlay.h"
#include "post/magfx.h"

namespace {

bool g_run = true;
ULONGLONG g_t0 = 0;
ULONGLONG g_last_step = 0;
int g_step_ms = 25;

void main_step() {
    const ULONGLONG now = GetTickCount64();
    if (g_last_step && now - g_last_step + 2 < static_cast<ULONGLONG>(g_step_ms)) return;
    g_last_step = now;

    const double elapsed = static_cast<double>(now - g_t0);

    // 导演推进图标与阶段时间线，并给出本帧的全屏特效强度
    pf::scenes::FxFrame fx;
    pf::director::tick(elapsed, fx);

    // 假窗口（单进程内多个 HWND）统一推进
    pf::fakewin::tick();

    // 叠加层按 30fps 自适应刷新；后处理按需开启
    pf::overlay::render(elapsed, fx.rain, fx.hud, fx.scan, fx.crt);
    pf::magfx::tick(elapsed, fx.invert, fx.red, fx.shake, fx.zoom);

    if (!pf::director::running()) g_run = false;

    PF_DBG("[frame] t=%7.0fms 场景#%d 窗口=%d\n", elapsed,
           pf::director::current_scene(), pf::fakewin::count());
}

LRESULT CALLBACK ctrl_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_HOTKEY:
            if (static_cast<int>(wp) == pf::HOTKEY_EXIT1 ||
                static_cast<int>(wp) == pf::HOTKEY_EXIT2) {
                PF_DBG("[exit] 收到退出热键\n");
                g_run = false;
            }
            return 0;

        case WM_TIMER:
            main_step();
            return 0;

        case WM_DISPLAYCHANGE:
            PF_DBG("[exit] 分辨率变化\n");
            g_run = false;
            return 0;

        case WM_DESTROY:
            g_run = false;
            return 0;

        default:
            break;
    }
    (void)lp;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR cmdLine, int) {
    const pf::Config cfg = pf::parse_config(cmdLine);

    if (cfg.has("--help")) {
        pf::show_usage();
        return 0;
    }

    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"prankfx_real_single_instance");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr, L"已经有一个实例在运行了，不叠加。", L"prankfx",
                    MB_OK | MB_ICONINFORMATION);
        CloseHandle(mutex);
        return 0;
    }

    const auto release_mutex = [&mutex]() {
        if (mutex) {
            ReleaseMutex(mutex);
            CloseHandle(mutex);
            mutex = nullptr;
        }
    };

    SetProcessDPIAware();
    pf::set_rng_seed(0x9E3779B97F4A7C15ull);
    g_step_ms = cfg.step_ms < 5 ? 5 : cfg.step_ms;

    // 恶搞开始前先征求同意
    if (!pf::intro::show(hInst)) {
        release_mutex();
        return 0;
    }

    if (!pf::desk::attach(hInst, cfg.selflist, cfg.self_n)) {
        MessageBoxW(nullptr,
                    L"找不到可用的桌面图标列表（SysListView32）。\n"
                    L"可加 --selflist 参数用自建列表演练。",
                    L"prankfx", MB_OK | MB_ICONWARNING);
        release_mutex();
        return 1;
    }

    // 后处理先初始化（失败会自动退化），叠加层后创建以保证在它上层
    pf::magfx::init();
    pf::overlay::init(hInst);
    pf::fakewin::init(hInst, cfg.nospawn);
    pf::director::init(cfg.duration_s);

    WNDCLASSW wc;
    std::memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = ctrl_proc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"PrankFxCtrl";
    if (!RegisterClassW(&wc)) {
        pf::fakewin::kill_all();
        pf::overlay::destroy();
        pf::magfx::shutdown();
        pf::desk::restore();
        release_mutex();
        return 1;
    }

    // 控制窗口不显示：主进程只做调度，像素内容由各窗口自己缓存
    HWND ctrl = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
                                wc.lpszClassName, L"prankfx-ctrl",
                                WS_POPUP, -32000, -32000, 2, 2,
                                nullptr, nullptr, hInst, nullptr);
    if (!ctrl) {
        UnregisterClassW(wc.lpszClassName, hInst);
        pf::fakewin::kill_all();
        pf::overlay::destroy();
        pf::magfx::shutdown();
        pf::desk::restore();
        release_mutex();
        return 1;
    }

    ShowWindow(ctrl, SW_SHOWNOACTIVATE);
    RegisterHotKey(ctrl, pf::HOTKEY_EXIT1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_F9);
    RegisterHotKey(ctrl, pf::HOTKEY_EXIT2, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'Q');
    SetTimer(ctrl, pf::TIMER_MAIN, 25, nullptr);

    g_t0 = GetTickCount64();

    // 主循环：排空积压消息后无条件推进一次 main_step（内部按 g_step_ms 限频）。
    // 这样即使 WM_TIMER 不可靠，时间线也能跑完。
    MSG msg;
    bool quit = false;
    while (g_run && !quit) {
        bool got_message = false;
        for (int drain = 0; drain < 32; ++drain) {
            if (!PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) break;
            got_message = true;
            if (msg.message == WM_QUIT) {
                quit = true;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!quit) main_step();
        if (!got_message) Sleep(1);
    }

    KillTimer(ctrl, pf::TIMER_MAIN);
    UnregisterHotKey(ctrl, pf::HOTKEY_EXIT1);
    UnregisterHotKey(ctrl, pf::HOTKEY_EXIT2);

    // 必须先撤掉所有覆盖层，再恢复桌面图标
    pf::fakewin::kill_all();
    pf::overlay::destroy();
    pf::magfx::shutdown();
    pf::desk::restore();

    DestroyWindow(ctrl);
    UnregisterClassW(wc.lpszClassName, hInst);
    release_mutex();

    PF_DBG("[exit] 清理完成，无残留\n");
    return 0;
}
