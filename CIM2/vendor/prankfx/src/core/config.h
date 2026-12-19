// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#pragma once

#include <string>

namespace pf {

struct Config {
    std::string raw;

    bool selflist = false;
    bool nospawn = false;

    int self_n = 42;
    int step_ms = 25;
    int duration_s = 0;

    bool has(const char* key) const;
    int get_int(const char* key, int def) const;
};

Config parse_config(const char* cmdline);
void show_usage();

} // namespace pf
