// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#include "app/scenes.h"

#include "core/common.h"
#include "desktop/desk.h"
#include "desktop/iconfx.h"
#include "fake/fakewin.h"

namespace pf::scenes {
namespace {

void in_noop() {}
void in_fall() { iconfx::fall_init(); }
void in_bye() { iconfx::gather_init("BYE"); }
void in_tornado() { iconfx::tornado_init(); }
void in_repel() { iconfx::repel_init(); }
void in_home() { iconfx::home_init(); }

void fr_shake(double t, double d) { iconfx::shake(t, d); }
void fr_fall(double t, double d) { iconfx::fall(t, d); }
void fr_gather(double t, double d) { iconfx::gather(t, d); }
void fr_tornado(double t, double d) { iconfx::tornado(t, d); }
void fr_repel(double t, double d) { iconfx::repel(t, d); }
void fr_home(double t, double d) { iconfx::home(t, d); }
void fr_hold(double t, double d) { iconfx::hold(t, d); }

// 阶段化时间线：同一时刻只让一个“主角”特效发力，
// 其余通道压低到 35% 以下做氛围，避免四五种特效糊成一片。
const Scene kScenes[] = {
    // 名称                 时长   进入       每帧        窗口类型      数量 寿命   雨    HUD   扫描  CRT   渐变  反色 闪烁  红    震屏 推近
    {"扫描线预热",           6000, in_noop,   fr_hold,   -1,           0,   0,     0.00f, 0.25f, 0.55f, 0.00f, false, 0.00f, false, 0.00f, 0.0f, 1.000f},
    {"图标抖动 + 低量数字雨", 8000, in_noop,   fr_shake,  -1,           0,   0,     0.30f, 0.30f, 0.35f, 0.00f, false, 0.00f, false, 0.00f, 0.0f, 1.000f},
    {"重力下落堆积",         8000, in_fall,   fr_fall,   -1,           0,   0,     0.00f, 0.25f, 0.30f, 0.00f, false, 0.00f, false, 0.00f, 0.0f, 1.000f},
    {"数字雨 + CMD 弹窗",   10000, in_noop,   fr_hold,   KIND_CMD,     4,   6000,  0.90f, 0.80f, 0.40f, 0.00f, false, 0.00f, false, 0.00f, 0.0f, 1.000f},
    {"屏幕反色 + 震屏",      4000, in_noop,   fr_hold,   -1,           0,   0,     0.00f, 0.12f, 0.25f, 0.00f, false, 1.00f, true,  0.00f, 10.0f, 1.012f},
    {"龙卷风 + 报错弹窗",   10000, in_tornado, fr_tornado, KIND_ERRBOX, 3,   5500,  0.30f, 0.55f, 0.40f, 0.00f, false, 0.00f, false, 0.00f, 3.0f, 1.000f},
    {"红色警报 + 鼠标排斥",   8000, in_repel,  fr_repel,  KIND_ERRBOX,  2,   6000,  0.10f, 0.45f, 0.35f, 0.00f, false, 0.00f, false, 0.85f, 2.0f, 1.000f},
    {"假蓝屏",               8000, in_noop,   fr_hold,   KIND_BSOD,    1,   8000,  0.00f, 0.00f, 0.15f, 0.00f, false, 0.00f, false, 0.00f, 0.0f, 1.000f},
    {"拼字 BYE + CRT 关机",  8000, in_bye,    fr_gather, -1,           0,   0,     0.25f, 0.30f, 0.30f, 1.00f, true,  0.00f, false, 0.00f, 0.0f, 1.000f},
    {"收尾归位",             8000, in_home,   fr_home,   KIND_FINAL,   1,   8000,  0.00f, 0.00f, 0.10f, 0.00f, false, 0.00f, false, 0.00f, 0.0f, 1.000f},
};

const int kSceneCount = static_cast<int>(sizeof(kScenes) / sizeof(kScenes[0]));

int g_spawned = 0;
double g_next_spawn = 0.0;

} // namespace

const Scene* table() {
    return kScenes;
}

int count() {
    return kSceneCount;
}

int base_total_ms() {
    int total = 0;
    for (int i = 0; i < kSceneCount; ++i) total += kScenes[i].ms;
    return total;
}

void begin(int index) {
    if (index < 0 || index >= kSceneCount) return;

    g_spawned = 0;
    g_next_spawn = 400.0;
    iconfx::reset_timing();

    if (kScenes[index].init) kScenes[index].init();

    PF_DBG("[scene] #%d %s  图标数 %d\n", index, kScenes[index].name,
           static_cast<int>(desk::icons().size()));
}

void frame(int index, double t_local, int duration_ms) {
    if (index < 0 || index >= kSceneCount) return;

    const Scene& scene = kScenes[index];

    // 弹窗多到一定程度就冻结图标运动，让画面有主次
    const bool frozen = scene.spawn_kind >= 0 && fakewin::count() > 3;
    if (scene.frame && !frozen) {
        scene.frame(t_local, static_cast<double>(duration_ms));
    }

    if (scene.spawn_kind >= 0 && scene.spawn_count > 0 &&
        g_spawned < scene.spawn_count && t_local >= g_next_spawn) {
        int life = scene.spawn_life_ms;
        if (life <= 0) life = duration_ms + 800;

        const int seed = static_cast<int>(GetTickCount64() & 0xFFFF) + g_spawned;
        if (fakewin::spawn(scene.spawn_kind, seed, life)) {
            ++g_spawned;
            g_next_spawn = t_local + static_cast<double>(duration_ms) / (scene.spawn_count + 1.0);
        }
    }
}

FxFrame fx(int index, double t_local, int duration_ms) {
    FxFrame f;
    if (index < 0 || index >= kSceneCount) return f;

    const Scene& s = kScenes[index];
    f.rain = s.rain;
    f.hud = s.hud;
    f.scan = s.scan;
    f.invert = s.invert;
    f.red = s.red;
    f.shake = s.shake;
    f.zoom = s.zoom;

    if (s.crt_ramp && duration_ms > 0) {
        double k = t_local / static_cast<double>(duration_ms);
        if (k < 0.0) k = 0.0;
        if (k > 1.0) k = 1.0;
        f.crt = s.crt * static_cast<float>(k);
    } else {
        f.crt = s.crt;
    }

    if (s.invert_flash) {
        // 300ms 反色 + 110ms 余辉，约 1Hz，给眼睛留出喘气时间
        const double period = 1000.0;
        const double on = 300.0;
        const double fade = 110.0;
        double ph = std::fmod(t_local, period);
        if (ph < on) {
            f.invert = s.invert;
            f.zoom = s.zoom;
        } else if (ph < on + fade) {
            f.invert = s.invert * static_cast<float>(1.0 - (ph - on) / fade);
            f.zoom = s.zoom;
        } else {
            f.invert = 0.0f;
            f.zoom = 1.0f;
        }
    }

    // 硬规则：反色时不叠数字雨，防止画面糊掉
    if (f.invert > 0.01f) f.rain = 0.0f;

    return f;
}

} // namespace pf::scenes
