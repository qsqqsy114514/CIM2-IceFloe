// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#pragma once

#include <utility>
#include <vector>

namespace pf {

// 取出一个单词点亮的 5x7 点阵格子坐标（格子单位，字符间距 1 格）
void word_cells(const char* word, std::vector<std::pair<int, int>>& out);

} // namespace pf
