// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#pragma once

#include "core/common.h"

#include <string>
#include <vector>

namespace pf::desk {

struct Icon {
    int idx = 0;
    POINT home{0, 0};   // 启动时的原始位置（用于恢复）
    POINT pos{0, 0};    // 当前位置
    float vx = 0.0f;
    float vy = 0.0f;
    float phase = 0.0f;
    bool landed = false;
    std::wstring label;
};

// 附加到真实桌面（或 --selflist 自建桌面）
bool attach(HINSTANCE inst, bool force_selflist, int self_n);

// 恢复图标位置、列表样式、间距，并释放跨进程内存
void restore();

bool attached();
bool is_selflist();

std::vector<Icon>& icons();
int width();
int height();
float scale();

// 把 g_icons[].pos 一次性写回桌面
void apply();

// 图标间距呼吸用
void set_spacing(int pixels);

// 桌面客户区坐标下的鼠标位置
POINT cursor();

} // namespace pf::desk
