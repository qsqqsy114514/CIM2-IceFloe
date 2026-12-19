// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#pragma once

namespace pf::iconfx {

// 每次进入新场景时调用：重置帧间计时与随机传送节拍
void reset_timing();

// 1. 抖动
void shake(double t, double dur);

// 2. 重力下落 + 按列堆积
void fall_init();
void fall(double t, double dur);

// 3. 聚拢拼字
void gather_init(const char* word);
void gather(double t, double dur);

// 4. 龙卷风
void tornado_init();
void tornado(double t, double dur);

// 5. 鼠标排斥
void repel_init();
void repel(double t, double dur);

// 6. 正弦波浪
void wave(double t, double dur);

// 7. 随机传送
void swap(double t, double dur);

// 8. 图标间距呼吸
void spacing(double t, double dur);

// 9. 归位
void home_init();
void home(double t, double dur);

// 10. 静止
void hold(double t, double dur);

} // namespace pf::iconfx
