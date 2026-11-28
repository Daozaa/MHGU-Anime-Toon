#ifndef ANIME_TOON_CONTROLS_H
#define ANIME_TOON_CONTROLS_H
#include <stdint.h>
#define TOON_CONTROLS(X) \
    X(cutoff, "LightCutoff", "暗面范围", 30, 0, 100) \
    X(width, "TransitionWidth", "过渡宽度", 100, 0, 100) \
    X(light, "LightLevel", "亮面亮度", 100, 0, 150) \
    X(dark, "DarkLevel", "暗面亮度", 60, 0, 150) \
    X(ramp, "RampStrength", "渐变色强度", 30, 0, 100) \
    X(yaw, "LightYaw", "光源左右", -60, -180, 180) \
    X(pitch, "LightPitch", "光源高度", 0, -75, 75) \
    X(warm, "WarmShadows", "暗部色温", 100, 0, 100) \
    X(rim, "RimLight", "边缘光强度", 85, 0, 100) \
    X(rim_width, "RimWidth", "边缘光宽度", 65, 0, 100) \
    X(rim_warm, "RimWarmth", "边缘光色温", 100, 0, 100) \
    X(satin, "Satin", "高光强度", 100, 0, 100) \
    X(satin_width, "SatinWidth", "高光范围", 85, 0, 100) \
    X(bounce, "BounceLight", "暗面补光", 85, 0, 100) \
    X(saturation, "Saturation", "饱和度", 100, 0, 150) \
    X(enabled, "Enabled", "启用", 1, 0, 1) \
    X(palette, "RampPalette", "渐变配色", 1, 0, 3) \
    X(scatter, "ShadowScatter", "暗部透色", 25, 0, 100)
#define TOON_ENUM(id, key, label, value, lo, hi) TOON_##id,
enum { TOON_CONTROLS(TOON_ENUM) TOON_COUNT };
#define TOON_DEFAULT(id, key, label, value, lo, hi) value,
static const int32_t toon_defaults[TOON_COUNT] = {TOON_CONTROLS(TOON_DEFAULT)};
#define TOON_PANEL_ID 0x324E4F54u
// One Forge writer and one renderer reader. A settings change is published with an even sequence.
typedef struct {
    uint32_t id, ready, sequence;
    int32_t value[TOON_COUNT];
} ToonPanel;
#endif

