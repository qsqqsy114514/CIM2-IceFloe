// ============================================================
//  prankfx 与 CIM2Client 的桥接层
//  把 prankfx 的整蛊特效作为“上帝之鞭”的增强版运行在客户端进程内
// ============================================================
#include "app/director.h"
#include "app/scenes.h"
#include "core/common.h"
#include "desktop/desk.h"
#include "fake/fakewin.h"
#include "overlay/overlay.h"
#include "post/magfx.h"

#include <windows.h>
#include <thread>

void RunPrankFxSession(int seconds, bool (*should_stop)()) {
    if (seconds <= 0) seconds = 20;
    std::thread([seconds, should_stop] {
        HINSTANCE inst = GetModuleHandleW(nullptr);
        const bool desk_ok = pf::desk::attach(inst, false, 0);

        pf::magfx::init();
        pf::overlay::init(inst);
        pf::fakewin::init(inst, false);
        pf::director::init(seconds);

        const ULONGLONG start = GetTickCount64();
        while (pf::director::running()) {
            if (should_stop && should_stop()) break;
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            const double elapsed = double(GetTickCount64() - start);
            pf::scenes::FxFrame fx;
            pf::director::tick(elapsed, fx);
            pf::fakewin::tick();
            pf::overlay::render(elapsed, fx.rain, fx.hud, fx.scan, fx.crt);
            pf::magfx::tick(elapsed, fx.invert, fx.red, fx.shake, fx.zoom);
            Sleep(16);
        }

        pf::fakewin::kill_all();
        pf::overlay::destroy();
        pf::magfx::shutdown();
        if (desk_ok) pf::desk::restore();
    }).detach();
}
