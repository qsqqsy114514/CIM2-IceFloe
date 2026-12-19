// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#include "desktop/iconfx.h"

#include "core/font57.h"
#include "desktop/desk.h"

#include <cmath>

namespace pf::iconfx {
namespace {

std::vector<int> g_col_h;          // 重力堆积：每列已占高度
int g_colw = 88;
double g_last_t = 0.0;             // 上一帧时间（毫秒）
double g_swap_next = 0.0;

std::vector<POINT> g_targets;
std::vector<POINT> g_gather_from;

float frame_dt(double t) {
    float dt = static_cast<float>(t - g_last_t) / 1000.0f;
    g_last_t = t;
    if (dt <= 0.0f || dt > 0.25f) dt = 0.03f;
    return dt;
}

} // namespace

void reset_timing() {
    g_last_t = 0.0;
    g_swap_next = 0.0;
}

// --- 1. 抖动：图标在原地随机高频颤动，幅度随时间放大 ---
void shake(double t, double dur) {
    const float k = static_cast<float>(t / (dur > 0 ? dur : 1));
    const float amp = 2.0f + 46.0f * k * desk::scale();

    std::vector<desk::Icon>& icons = desk::icons();
    for (std::size_t i = 0; i < icons.size(); ++i) {
        desk::Icon& icon = icons[i];
        const float phase = static_cast<float>(t) * 0.03f + icon.phase * 7.0f;
        icon.pos.x = icon.home.x + static_cast<int>(
            sinf(phase * 1.7f) * amp + rr(-amp * 0.35f, amp * 0.35f));
        icon.pos.y = icon.home.y + static_cast<int>(
            cosf(phase * 2.3f) * amp * 0.8f + rr(-amp * 0.35f, amp * 0.35f));
    }
    desk::apply();
}

// --- 2. 重力下落 + 按列堆积 ---
void fall_init() {
    g_colw = static_cast<int>(88.0f * desk::scale());
    if (g_colw < 24) g_colw = 24;

    int columns = desk::width() / g_colw;
    if (columns < 1) columns = 1;
    g_col_h.assign(static_cast<std::size_t>(columns), 0);

    std::vector<desk::Icon>& icons = desk::icons();
    for (std::size_t i = 0; i < icons.size(); ++i) {
        desk::Icon& icon = icons[i];
        icon.pos = icon.home;
        icon.vy = rr(-40.0f, 60.0f);
        icon.vx = rr(-12.0f, 12.0f);
        icon.landed = false;
    }
    g_last_t = 0.0;
}

void fall(double t, double) {
    const float dt = frame_dt(t);
    const float gravity = 3200.0f * desk::scale();

    int unit = static_cast<int>(78.0f * desk::scale());
    if (unit < 20) unit = 20;

    std::vector<desk::Icon>& icons = desk::icons();
    for (std::size_t i = 0; i < icons.size(); ++i) {
        desk::Icon& icon = icons[i];
        if (icon.landed) continue;

        icon.vy += gravity * dt;
        icon.pos.y += static_cast<LONG>(icon.vy * dt);
        icon.pos.x += static_cast<LONG>(icon.vx * dt);
        icon.pos.x = clampi(icon.pos.x, 0, desk::width() - 8);

        const int column = clampi(icon.pos.x / g_colw, 0,
                                  static_cast<int>(g_col_h.size()) - 1);
        int floor_y = desk::height() - unit - g_col_h[static_cast<std::size_t>(column)];
        if (floor_y < 4) floor_y = 4;

        if (icon.pos.y >= floor_y) {
            icon.pos.y = floor_y;
            icon.landed = true;
            g_col_h[static_cast<std::size_t>(column)] += unit;
        }
    }
    desk::apply();
}

// --- 3. 聚拢拼字：把图标排成 5x7 点阵字母 ---
void gather_init(const char* word) {
    std::vector<std::pair<int, int>> cells;
    word_cells(word, cells);

    g_targets.clear();
    const std::size_t icon_count = desk::icons().size();
    if (cells.empty() || icon_count == 0) return;

    int max_col = 0;
    int max_row = 0;
    for (std::size_t i = 0; i < cells.size(); ++i) {
        max_col = std::max(max_col, cells[i].first);
        max_row = std::max(max_row, cells[i].second);
    }

    const int grid_w = max_col + 1;
    const int grid_h = max_row + 1;
    int cell = std::min(desk::width() / (grid_w + 2), desk::height() / (grid_h + 4));
    if (cell < 8) cell = 8;

    const int origin_x = (desk::width() - grid_w * cell) / 2;
    const int origin_y = (desk::height() - grid_h * cell) / 2;

    std::vector<POINT> points;
    points.reserve(cells.size());
    for (std::size_t i = 0; i < cells.size(); ++i) {
        POINT p;
        p.x = origin_x + cells[i].first * cell + cell / 2;
        p.y = origin_y + cells[i].second * cell + cell / 2;
        points.push_back(p);
    }

    // 图标数 <= 格子数：均匀抽样；图标数 > 格子数：多出来的散到屏幕边缘
    g_targets.assign(icon_count, POINT{0, 0});
    const std::size_t target_count = points.size();

    for (std::size_t i = 0; i < icon_count; ++i) {
        if (i < target_count) {
            std::size_t k = (icon_count <= target_count)
                                ? (i * target_count) / icon_count
                                : i;
            if (k >= target_count) k = target_count - 1;
            g_targets[i] = points[k];
        } else {
            g_targets[i].x = ri(0, desk::width() - 8);
            g_targets[i].y = (ri(0, 1) ? ri(0, std::max(1, desk::height() / 6))
                                       : ri(desk::height() * 5 / 6, desk::height() - 8));
        }
    }

    g_gather_from.resize(icon_count);
    std::vector<desk::Icon>& icons = desk::icons();
    for (std::size_t i = 0; i < icon_count; ++i) {
        g_gather_from[i] = icons[i].pos;
    }

    PF_DBG("[fx] 拼字 \"%s\"：格子 %d 个，图标 %d 个，格距 %dpx\n",
           word, static_cast<int>(target_count), static_cast<int>(icon_count), cell);
}

void gather(double t, double dur) {
    const float k = static_cast<float>(
        std::min(1.0, t / std::max(1.0, dur * 0.55)));
    const float eased = 1.0f - powf(1.0f - k, 3.0f);   // easeOutCubic

    std::vector<desk::Icon>& icons = desk::icons();
    for (std::size_t i = 0; i < icons.size() && i < g_targets.size(); ++i) {
        desk::Icon& icon = icons[i];
        const float sx = static_cast<float>(g_gather_from[i].x);
        const float sy = static_cast<float>(g_gather_from[i].y);
        const float wobble = (1.0f - eased) * 6.0f * desk::scale();

        icon.pos.x = static_cast<LONG>(
            sx + (g_targets[i].x - sx) * eased +
            sinf(static_cast<float>(t) * 0.01f + icon.phase) * wobble);
        icon.pos.y = static_cast<LONG>(
            sy + (g_targets[i].y - sy) * eased +
            cosf(static_cast<float>(t) * 0.013f + icon.phase) * wobble);

        icon.pos.x = clampi(icon.pos.x, 0, desk::width() - 8);
        icon.pos.y = clampi(icon.pos.y, 0, desk::height() - 8);
    }
    desk::apply();
}

// --- 4. 龙卷风：绕屏幕中心旋转，角速度随半径变化 ---
void tornado_init() {
    std::vector<desk::Icon>& icons = desk::icons();
    for (std::size_t i = 0; i < icons.size(); ++i) {
        desk::Icon& icon = icons[i];
        icon.vx = static_cast<float>(icon.pos.x);   // 借用速度字段存极角基准
        icon.vy = static_cast<float>(icon.pos.y);
        icon.landed = false;
    }
}

void tornado(double t, double) {
    const float cx = desk::width() * 0.5f;
    const float cy = desk::height() * 0.55f;
    const float ts = static_cast<float>(t) * 0.001f;

    std::vector<desk::Icon>& icons = desk::icons();
    for (std::size_t i = 0; i < icons.size(); ++i) {
        desk::Icon& icon = icons[i];
        const float dx = icon.vx - cx;
        const float dy = icon.vy - cy;
        const float radius = sqrtf(dx * dx + dy * dy) + 1.0f;
        const float base_angle = atan2f(dy, dx);
        const float pull = static_cast<float>(std::min(1.0, t / 3000.0));

        const float r2 = radius * (1.0f - 0.55f * pull) +
                         30.0f * desk::scale() * sinf(ts * 2.0f + icon.phase);
        const float angle = base_angle + ts * (1.6f + 260.0f / radius);

        icon.pos.x = static_cast<LONG>(cx + cosf(angle) * r2);
        icon.pos.y = static_cast<LONG>(
            cy + sinf(angle) * r2 * 0.82f -
            pull * 40.0f * desk::scale() * sinf(icon.phase + ts));

        icon.pos.x = clampi(icon.pos.x, 0, desk::width() - 8);
        icon.pos.y = clampi(icon.pos.y, 0, desk::height() - 8);
    }
    desk::apply();
}

// --- 5. 鼠标排斥：图标被光标推开，带阻尼与边界反弹 ---
void repel_init() {
    std::vector<desk::Icon>& icons = desk::icons();
    for (std::size_t i = 0; i < icons.size(); ++i) {
        desk::Icon& icon = icons[i];
        icon.vx = 0.0f;
        icon.vy = 0.0f;
        icon.landed = false;
        icon.pos.x = clampi(icon.pos.x, 0, desk::width() - 8);
        icon.pos.y = clampi(icon.pos.y, 0, desk::height() - 8);
    }
    g_last_t = 0.0;
}

void repel(double t, double) {
    const float dt = frame_dt(t);
    const POINT mouse = desk::cursor();
    const float radius = 260.0f * desk::scale();
    const float force = 90000.0f * desk::scale();

    std::vector<desk::Icon>& icons = desk::icons();
    for (std::size_t i = 0; i < icons.size(); ++i) {
        desk::Icon& icon = icons[i];
        const float dx = static_cast<float>(icon.pos.x - mouse.x);
        const float dy = static_cast<float>(icon.pos.y - mouse.y);
        const float d2 = dx * dx + dy * dy + 1.0f;
        const float dist = sqrtf(d2);

        if (dist < radius) {
            const float f = force / d2 * dt;
            icon.vx += dx / dist * f;
            icon.vy += dy / dist * f;
        }

        // 轻微回归原位的弹力，避免全部堆到边角
        icon.vx += (icon.home.x - icon.pos.x) * 0.35f * dt;
        icon.vy += (icon.home.y - icon.pos.y) * 0.35f * dt;
        icon.vx *= 0.94f;
        icon.vy *= 0.94f;

        icon.pos.x += static_cast<LONG>(icon.vx * dt);
        icon.pos.y += static_cast<LONG>(icon.vy * dt);

        if (icon.pos.x < 0) {
            icon.pos.x = 0;
            icon.vx = -icon.vx * 0.5f;
        }
        if (icon.pos.x > desk::width() - 8) {
            icon.pos.x = desk::width() - 8;
            icon.vx = -icon.vx * 0.5f;
        }
        if (icon.pos.y < 0) {
            icon.pos.y = 0;
            icon.vy = -icon.vy * 0.5f;
        }
        if (icon.pos.y > desk::height() - 8) {
            icon.pos.y = desk::height() - 8;
            icon.vy = -icon.vy * 0.5f;
        }
    }
    desk::apply();
}

// --- 6. 正弦波浪：整片图标上下起伏 ---
void wave(double t, double) {
    const float ts = static_cast<float>(t) * 0.001f;
    const float amp = 60.0f * desk::scale();
    const float k = 0.006f / std::max(0.4f, desk::scale());

    std::vector<desk::Icon>& icons = desk::icons();
    for (std::size_t i = 0; i < icons.size(); ++i) {
        desk::Icon& icon = icons[i];
        icon.pos.x = icon.home.x + static_cast<int>(
            sinf(ts * 1.3f + icon.home.y * 0.01f) * amp * 0.4f);
        icon.pos.y = icon.home.y + static_cast<int>(
            sinf(icon.home.x * k + ts * 3.0f + icon.phase * 0.2f) * amp);
        icon.pos.y = clampi(icon.pos.y, 0, desk::height() - 8);
    }
    desk::apply();
}

// --- 7. 随机传送：每隔一小段时间，所有图标随机换位 ---
void swap(double t, double) {
    if (t < g_swap_next) return;
    g_swap_next = t + 130.0;

    std::vector<desk::Icon>& icons = desk::icons();
    const std::size_t count = icons.size();
    if (count < 2) return;

    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t j = static_cast<std::size_t>(ri(0, static_cast<int>(count) - 1));
        const POINT tmp = icons[i].pos;
        icons[i].pos = icons[j].pos;
        icons[j].pos = tmp;
    }

    // 叠加一次整体随机偏移，制造「跳帧」感
    for (std::size_t i = 0; i < count; ++i) {
        icons[i].pos.x = clampi(icons[i].pos.x + ri(-18, 18), 0, desk::width() - 8);
        icons[i].pos.y = clampi(icons[i].pos.y + ri(-18, 18), 0, desk::height() - 8);
    }
    desk::apply();
}

// --- 8. 图标间距呼吸（视觉上图标被「压缩 / 撑开」，不动位置） ---
void spacing(double t, double) {
    const int base = 76;
    int value = base + static_cast<int>(34.0f * sinf(static_cast<float>(t) * 0.004f));
    if (value < 24) value = 24;
    desk::set_spacing(value);
}

// --- 9. 归位：所有图标插值回到 home ---
void home_init() {
    std::vector<desk::Icon>& icons = desk::icons();
    for (std::size_t i = 0; i < icons.size(); ++i) {
        icons[i].vx = static_cast<float>(icons[i].pos.x);   // 起点
        icons[i].vy = static_cast<float>(icons[i].pos.y);
    }
}

void home(double t, double dur) {
    const float k = static_cast<float>(
        std::min(1.0, t / std::max(1.0, dur * 0.6)));
    const float eased = 1.0f - powf(1.0f - k, 2.0f);       // easeOutQuad

    std::vector<desk::Icon>& icons = desk::icons();
    for (std::size_t i = 0; i < icons.size(); ++i) {
        desk::Icon& icon = icons[i];
        icon.pos.x = static_cast<LONG>(icon.vx + (icon.home.x - icon.vx) * eased);
        icon.pos.y = static_cast<LONG>(icon.vy + (icon.home.y - icon.vy) * eased);
    }
    desk::apply();
}

// --- 10. 完全静止 ---
void hold(double, double) {
}

} // namespace pf::iconfx
