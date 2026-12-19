// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#include "core/config.h"

#include "core/common.h"

#include <cstdlib>
#include <cstring>

namespace pf {

bool Config::has(const char* key) const {
    return key && raw.find(key) != std::string::npos;
}

int Config::get_int(const char* key, int def) const {
    if (!key) return def;
    const std::size_t pos = raw.find(key);
    if (pos == std::string::npos) return def;
    return std::atoi(raw.c_str() + pos + std::strlen(key));
}

Config parse_config(const char* cmdline) {
    Config cfg;
    cfg.raw = cmdline ? cmdline : "";

    cfg.selflist = cfg.has("--selflist");
    cfg.nospawn = cfg.has("--nospawn");
    cfg.self_n = cfg.get_int("--icons=", 42);
    cfg.step_ms = cfg.get_int("--hz-ms=", 25);
    cfg.duration_s = cfg.get_int("--duration=", 0);

    return cfg;
}

void show_usage() {
    MessageBoxW(nullptr,
        L"用法：prankfx.exe [选项]\n\n"
        L"  --duration=秒   总时长（默认 78 秒，按比例缩放各场景）\n"
        L"  --selflist      不动真实桌面，自建一个 SysListView32 演练\n"
        L"  --nospawn       只演示图标与全屏特效，不创建假窗口\n"
        L"  --icons=N       selflist 模式下的图标数（默认 42）\n"
        L"  --hz-ms=N       主循环步进间隔毫秒（默认 25）\n"
        L"  --help          显示本说明\n\n"
        L"启动前会弹出一个提示窗；运行中按 Ctrl+Alt+F9 或 Ctrl+Alt+Q 退出。\n\n"
        L"本程序不碰注册表、不写文件、不自复制、不联网、不安装全局钩子。",
        L"prankfx", MB_OK | MB_ICONINFORMATION);
}

} // namespace pf
