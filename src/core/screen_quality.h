// core/screen_quality.h - 屏幕监视画质 / 帧率预设（IceFloe 与 CIM2 共用）
//
// 不再让用户填“帧间隔 / 质量 / 最大宽”这种无极参数：像游戏画质预设一样，
// 画质和帧率各给几档，选档即生效；宽度可再单独限定一档（默认跟随画质档）。
#pragma once
#ifndef CIM_CORE_SCREEN_QUALITY_H
#define CIM_CORE_SCREEN_QUALITY_H

namespace cim {

struct ScrQualityTier {
    const wchar_t* label;   // 设置界面显示名
    int maxW;               // 采集最大宽（像素）
    int maxH;               // 采集最大高（像素），与 maxW 共同决定长宽比上限
    int quality;            // JPEG 质量
};

// 画质档（0..3）：maxW × maxH 与 JPEG 质量一体，客户端等比缩放到该范围内。
inline const ScrQualityTier* ScrQualityTiers(int& count) {
    static const ScrQualityTier kTiers[] = {
        {L"极致（1920×1080 · 画质优先）", 1920, 1080, 88},
        {L"高清（1600×900 · 推荐）",      1600, 900,  80},
        {L"均衡（1280×720 · 省流）",      1280, 720,  70},
        {L"流畅（960×540 · 高帧率）",     960,  540,  55},
    };
    count = (int)(sizeof(kTiers) / sizeof(kTiers[0]));
    return kTiers;
}

// 帧率档（FPS）：实际帧率 = min(设定值, 采集+编码耗时能达到的上限)。
inline const int* ScrFpsTiers(int& count) {
    static const int kFps[] = {10, 15, 20, 30, 45, 60};
    count = (int)(sizeof(kFps) / sizeof(kFps[0]));
    return kFps;
}

// 画面宽度上限档：0 = 跟随画质档；其余值同时作为 maxW=maxH 的上限
// （只限宽，等比缩放时高度自然不超过该值，4:3 / 16:9 屏都能用）。
inline const int* ScrWidthCaps(int& count) {
    static const int kCaps[] = {0, 1920, 1600, 1280, 1024, 800, 640};
    count = (int)(sizeof(kCaps) / sizeof(kCaps[0]));
    return kCaps;
}

// 把（画质档、宽度上限档）换算成实际的 maxW / maxH / JPEG 质量。
inline void ScrResolve(int qualityTier, int widthCap, int& maxW, int& maxH, int& quality) {
    int n = 0;
    const ScrQualityTier* t = ScrQualityTiers(n);
    if (qualityTier < 0 || qualityTier >= n) qualityTier = 1;
    maxW = t[qualityTier].maxW;
    maxH = t[qualityTier].maxH;
    quality = t[qualityTier].quality;
    if (widthCap > 0) { maxW = widthCap; maxH = widthCap; }
}

}  // namespace cim

#endif  // CIM_CORE_SCREEN_QUALITY_H
