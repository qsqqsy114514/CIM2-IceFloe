// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#include "post/magfx.h"

#include "core/common.h"

namespace pf::magfx {
namespace {

// 不直接静态链接 Magnification.lib：Win7 上没有这些导出，
// 动态加载可以保证程序本身在任何系统上都能启动。
struct MagColorEffect {
    float transform[5][5];
};

typedef BOOL(WINAPI* MagInitializeFn)(void);
typedef BOOL(WINAPI* MagUninitializeFn)(void);
typedef BOOL(WINAPI* MagSetFullscreenTransformFn)(float, int, int);
typedef BOOL(WINAPI* MagSetFullscreenColorEffectFn)(const MagColorEffect*);

HMODULE g_dll = nullptr;
MagInitializeFn p_init = nullptr;
MagUninitializeFn p_uninit = nullptr;
MagSetFullscreenTransformFn p_transform = nullptr;
MagSetFullscreenColorEffectFn p_color = nullptr;

bool g_tried = false;
bool g_inited = false;
bool g_ok = false;
bool g_on = false;
int g_effect = 0;   // 0 = 原色，1 = 反色，2 = 红色警报

const MagColorEffect kIdentity = {{
    {1.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {0.0f, 1.0f, 0.0f, 0.0f, 0.0f},
    {0.0f, 0.0f, 1.0f, 0.0f, 0.0f},
    {0.0f, 0.0f, 0.0f, 1.0f, 0.0f},
    {0.0f, 0.0f, 0.0f, 0.0f, 1.0f}
}};

const MagColorEffect kInvert = {{
    {-1.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {0.0f, -1.0f, 0.0f, 0.0f, 0.0f},
    {0.0f, 0.0f, -1.0f, 0.0f, 0.0f},
    {0.0f, 0.0f, 0.0f, 1.0f, 0.0f},
    {1.0f, 1.0f, 1.0f, 0.0f, 1.0f}
}};

const MagColorEffect kRedAlert = {{
    {1.15f, 0.00f, 0.00f, 0.0f, 0.0f},
    {0.00f, 0.52f, 0.00f, 0.0f, 0.0f},
    {0.00f, 0.00f, 0.52f, 0.0f, 0.0f},
    {0.00f, 0.00f, 0.00f, 1.0f, 0.0f},
    {0.10f, 0.00f, 0.00f, 0.0f, 1.0f}
}};

void apply_effect(int want) {
    if (g_effect == want) return;
    if (!p_color) return;

    const MagColorEffect* eff = &kIdentity;
    if (want == 1) eff = &kInvert;
    else if (want == 2) eff = &kRedAlert;

    if (p_color(eff)) g_effect = want;
}

} // namespace

void init() {
    if (g_tried) return;
    g_tried = true;

    g_dll = LoadLibraryW(L"Magnification.dll");
    if (!g_dll) {
        PF_DBG("[magfx] 无可用的 Magnification.dll，后处理退化\n");
        return;
    }

    p_init = reinterpret_cast<MagInitializeFn>(
        reinterpret_cast<void*>(GetProcAddress(g_dll, "MagInitialize")));
    p_uninit = reinterpret_cast<MagUninitializeFn>(
        reinterpret_cast<void*>(GetProcAddress(g_dll, "MagUninitialize")));
    p_transform = reinterpret_cast<MagSetFullscreenTransformFn>(
        reinterpret_cast<void*>(GetProcAddress(g_dll, "MagSetFullscreenTransform")));
    p_color = reinterpret_cast<MagSetFullscreenColorEffectFn>(
        reinterpret_cast<void*>(GetProcAddress(g_dll, "MagSetFullscreenColorEffect")));

    // 反色 / 红色警报依赖 Win8+ 的全屏颜色矩阵
    if (!p_init || !p_transform || !p_color) {
        PF_DBG("[magfx] 当前系统不支持全屏后处理，退化\n");
        return;
    }

    if (!p_init()) {
        PF_DBG("[magfx] MagInitialize 失败，退化\n");
        return;
    }

    g_inited = true;
    g_ok = true;
    PF_DBG("[magfx] 全屏后处理就绪\n");
}

bool available() {
    return g_ok;
}

void tick(double now_ms, float invert, float red, float shake_px, float zoom) {
    if (!g_ok) return;

    const bool any = invert > 0.01f || red > 0.01f || shake_px > 0.5f ||
                     (zoom > 1.0001f);
    if (!any) {
        reset();
        return;
    }

    // 放大倍率必须 >= 1，轻微推近用于增强冲击；
    // 震屏时留一点放大余量，避免平移后露出屏幕边缘。
    float scale = zoom < 1.0f ? 1.0f : zoom;
    if (shake_px > 0.5f && scale < 1.005f) scale = 1.005f;
    if (scale > 16.0f) scale = 16.0f;

    int ox = 0;
    int oy = 0;
    if (shake_px > 0.1f) {
        const double t = now_ms * 0.001;
        ox = static_cast<int>(sin(t * 37.0) * shake_px + sin(t * 61.0) * shake_px * 0.35);
        oy = static_cast<int>(cos(t * 29.0) * shake_px + cos(t * 53.0) * shake_px * 0.35);
    }

    if (!p_transform(scale, ox, oy)) {
        // 某些系统 / 会话不支持全屏放大，直接放弃并复原
        PF_DBG("[magfx] MagSetFullscreenTransform 失败，后处理关闭\n");
        p_transform(1.0f, 0, 0);
        if (p_color) p_color(&kIdentity);
        g_effect = 0;
        g_ok = false;
        return;
    }

    g_on = true;

    const int want = invert > 0.2f ? 1 : (red > 0.25f ? 2 : 0);
    apply_effect(want);
}

void reset() {
    if (!g_ok || !g_on) return;
    if (p_transform) p_transform(1.0f, 0, 0);
    if (p_color && g_effect != 0) {
        if (p_color(&kIdentity)) g_effect = 0;
    }
    g_on = false;
}

void shutdown() {
    if (g_inited) {
        if (p_transform) p_transform(1.0f, 0, 0);
        if (p_color) p_color(&kIdentity);
        if (p_uninit) p_uninit();
    }
    g_inited = false;
    g_ok = false;
    g_on = false;
    g_effect = 0;
    if (g_dll) {
        FreeLibrary(g_dll);
        g_dll = nullptr;
    }
    p_init = nullptr;
    p_uninit = nullptr;
    p_transform = nullptr;
    p_color = nullptr;
}

} // namespace pf::magfx
