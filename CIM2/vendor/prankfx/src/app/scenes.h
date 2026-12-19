// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#pragma once

namespace pf::scenes {

// 一帧的全屏特效强度，由导演交给 overlay / magfx 使用。
// rain/hud/scan/crt/invert/red 为 0~1，shake 为像素，zoom 为倍率。
struct FxFrame {
    float rain = 0.0f;
    float hud = 0.0f;
    float scan = 0.0f;
    float crt = 0.0f;
    float invert = 0.0f;
    float red = 0.0f;
    float shake = 0.0f;
    float zoom = 1.0f;
};

typedef void (*SceneInit)();
typedef void (*SceneFrame)(double t, double duration);

struct Scene {
    const char* name;
    int ms;
    SceneInit init;
    SceneFrame frame;
    int spawn_kind;      // -1 = 不创建假窗口
    int spawn_count;     // 该场景内总共创建几个
    int spawn_life_ms;   // 假窗口寿命（0 = 场景时长 + 800ms）

    float rain;
    float hud;
    float scan;
    float crt;
    bool crt_ramp;       // crt 随时间从 0 推到设定值（关机效果）
    float invert;
    bool invert_flash;   // 反色按节拍闪烁，而不是常亮
    float red;
    float shake;
    float zoom;
};

const Scene* table();
int count();
int base_total_ms();

// 进入新场景：重置计时/计数并调用 init
void begin(int index);

// 推进一帧：执行图标效果 + 按时间均匀创建假窗口
void frame(int index, double t_local, int duration_ms);

// 当前帧的全屏特效强度
FxFrame fx(int index, double t_local, int duration_ms);

} // namespace pf::scenes
