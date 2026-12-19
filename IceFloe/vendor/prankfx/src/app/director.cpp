// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#include "app/director.h"

#include "app/scenes.h"
#include "core/common.h"

#include <vector>

namespace pf::director {
namespace {

std::vector<int> g_scene_ms;
int g_total_ms = 0;
bool g_running = true;
int g_current = -1;

} // namespace

void init(int duration_s) {
    const int scene_count = scenes::count();
    g_scene_ms.assign(static_cast<std::size_t>(scene_count), 0);

    const scenes::Scene* table = scenes::table();
    for (int i = 0; i < scene_count; ++i) {
        g_scene_ms[static_cast<std::size_t>(i)] = table[i].ms;
    }

    const int base_total = scenes::base_total_ms();

    if (duration_s > 0 && base_total > 0) {
        double scale = static_cast<double>(duration_s * 1000) / base_total;
        if (scale < 0.2) scale = 0.2;

        int sum = 0;
        for (int i = 0; i < scene_count; ++i) {
            int ms = static_cast<int>(table[i].ms * scale);
            if (ms < 500) ms = 500;
            g_scene_ms[static_cast<std::size_t>(i)] = ms;
            sum += ms;
        }
        g_total_ms = sum;
    } else {
        g_total_ms = base_total;
    }

    g_running = true;
    g_current = -1;

    PF_DBG("[init] 场景 %d 个，总时长 %dms\n", scene_count, g_total_ms);
}

void tick(double now_ms, scenes::FxFrame& fx) {
    fx = scenes::FxFrame{};

    double elapsed = 0.0;
    for (int i = 0; i < scenes::count(); ++i) {
        const int duration = g_scene_ms[static_cast<std::size_t>(i)];
        if (now_ms < elapsed + duration) {
            if (i != g_current) {
                g_current = i;
                scenes::begin(i);
            }
            const double t_local = now_ms - elapsed;
            scenes::frame(i, t_local, duration);
            fx = scenes::fx(i, t_local, duration);
            return;
        }
        elapsed += duration;
    }

    g_running = false;   // 时间线走完
}

bool running() {
    return g_running;
}

int current_scene() {
    return g_current;
}

int total_ms() {
    return g_total_ms;
}

} // namespace pf::director
