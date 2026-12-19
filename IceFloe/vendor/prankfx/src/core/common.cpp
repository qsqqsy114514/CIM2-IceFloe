// ============================================================
//  prankfx - 桌面整蛊特效
//  作者: Cheat_seal
//  使用 DeepSeek-V4.1-Flash 制作
// ============================================================
#include "core/common.h"

namespace pf {
namespace {

std::uint64_t g_rng = 0x9E3779B97F4A7C15ull;

} // namespace

void set_rng_seed(std::uint64_t seed) {
    g_rng = seed;
}

void mix_rng(std::uint64_t value) {
    g_rng ^= value;
}

std::uint32_t xrnd() {
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 7;
    g_rng ^= g_rng << 17;
    return static_cast<std::uint32_t>(g_rng >> 32);
}

void dbg(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    fflush(stderr);
    va_end(ap);
}

} // namespace pf
