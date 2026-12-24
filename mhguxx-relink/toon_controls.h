#ifndef ANIME_TOON_CONTROLS_H
#define ANIME_TOON_CONTROLS_H
#include <stdint.h>
#define TOON_CONTROLS(X) \
    X(cutoff, "LightCutoff", "暗面范围", 25, 0, 100) \
    X(width, "TransitionWidth", "过渡宽度", 100, 0, 100) \
    X(light, "LightLevel", "亮面亮度", 100, 0, 150) \
    X(dark, "DarkLevel", "暗面亮度", 65, 0, 150) \
    X(ramp, "RampStrength", "渐变色强度", 30, 0, 100) \
    X(yaw, "LightYaw", "光源左右", -60, -180, 180) \
    X(pitch, "LightPitch", "光源高度", 0, -75, 75) \
    X(warm, "WarmShadows", "暗部色温", 100, 0, 100) \
    X(rim, "RimLight", "边缘光强度", 100, 0, 150) \
    X(rim_width, "RimWidth", "边缘光宽度", 35, 0, 100) \
    X(rim_warm, "RimWarmth", "边缘光色温", 50, 0, 100) \
    X(satin, "Satin", "高光强度", 100, 0, 100) \
    X(satin_width, "SatinWidth", "高光范围", 65, 0, 100) \
    X(bounce, "BounceLight", "暗面补光", 65, 0, 100) \
    X(saturation, "Saturation", "饱和度", 105, 0, 150) \
    X(hunter_enabled, "HunterEnabled", "猎人", 1, 0, 1) \
    X(palette, "RampPalette", "渐变配色", 1, 0, 3) \
    X(scatter, "ShadowScatter", "暗部透色", 100, 0, 100) \
    X(palico_enabled, "PalicoEnabled", "随从猫", 1, 0, 1) \
    X(ao, "AmbientOcclusion", "遮蔽强度", 100, 0, 100) \
    X(ao_radius, "OcclusionRadius", "遮蔽范围", 5, 2, 16) \
    X(ao_red, "OcclusionRed", "红", 163, 0, 255) \
    X(ao_green, "OcclusionGreen", "绿", 59, 0, 255) \
    X(ao_blue, "OcclusionBlue", "蓝", 59, 0, 255) \
    X(hue, "Hue", "色相", 0, -180, 180) \
    X(contrast, "Contrast", "对比度", 105, 0, 200) \
    X(gamma, "Gamma", "伽马", 95, 25, 250) \
    X(brightness, "Brightness", "亮度", -5, -100, 100) \
    X(rim_hardness, "RimHardness", "边缘光硬度", 75, 0, 100) \
    X(weapon_enabled, "WeaponEnabled", "武器", 1, 0, 1) \
    X(outline, "OutlineEnabled", "启用描边", 1, 0, 1) \
    X(line_width, "OutlineWidth", "线宽", 1, 1, 6) \
    X(line_opacity, "OutlineOpacity", "不透明度", 25, 0, 100) \
    X(line_red, "OutlineRed", "红", 0, 0, 255) \
    X(line_green, "OutlineGreen", "绿", 0, 0, 255) \
    X(line_blue, "OutlineBlue", "蓝", 0, 0, 255) \
    X(silhouette, "OccludedHunter", "启用遮挡剪影", 1, 0, 1) \
    X(shading_enabled, "ToonEnabled", "卡通着色", 1, 0, 1) \
    X(silhouette_weapon, "OccludedWeapon", "武器##Occluded", 1, 0, 1) \
    X(silhouette_palico, "OccludedPalico", "随从猫##Occluded", 1, 0, 1) \
    X(silhouette_width, "OccludedWidth", "线宽##OccludedContour", 2, 1, 8) \
    X(silhouette_opacity, "OccludedOpacity", "不透明度##OccludedContour", 100, 0, 100) \
    X(silhouette_red, "OccludedRed", "红", 128, 0, 255) \
    X(silhouette_green, "OccludedGreen", "绿", 240, 0, 255) \
    X(silhouette_blue, "OccludedBlue", "蓝", 255, 0, 255) \
    X(normal_strength, "NormalStrength", "法线强度", 100, 0, 200) \
    X(normal_debug, "NormalDebug", "预览变换后的法线", 0, 0, 1) \
    X(quality, "RenderQuality", "渲染质量", 0, 0, 2)
#define TOON_ENUM(id, key, label, value, lo, hi) TOON_##id,
enum { TOON_CONTROLS(TOON_ENUM) TOON_COUNT };
#define TOON_DEFAULT(id, key, label, value, lo, hi) value,
static const int32_t toon_defaults[TOON_COUNT] = {TOON_CONTROLS(TOON_DEFAULT)};
static const int32_t realistic_preset[TOON_COUNT] = {
    [TOON_cutoff] = 45,
    [TOON_width] = 88,
    [TOON_light] = 113,
    [TOON_dark] = 60,
    [TOON_ramp] = 0,
    [TOON_yaw] = -56,
    [TOON_pitch] = 44,
    [TOON_warm] = 100,
    [TOON_rim] = 64,
    [TOON_rim_width] = 39,
    [TOON_rim_warm] = 50,
    [TOON_satin] = 100,
    [TOON_satin_width] = 65,
    [TOON_bounce] = 73,
    [TOON_saturation] = 90,
    [TOON_palette] = 2,
    [TOON_scatter] = 100,
    [TOON_ao] = 65,
    [TOON_ao_radius] = 7,
    [TOON_ao_red] = 80,
    [TOON_ao_green] = 53,
    [TOON_ao_blue] = 53,
    [TOON_hue] = 0,
    [TOON_contrast] = 117,
    [TOON_gamma] = 100,
    [TOON_brightness] = -3,
    [TOON_rim_hardness] = 0,
};
static const int32_t realistic2_preset[TOON_COUNT] = {
    [TOON_cutoff] = 50,
    [TOON_width] = 71,
    [TOON_light] = 114,
    [TOON_dark] = 67,
    [TOON_ramp] = 9,
    [TOON_yaw] = -57,
    [TOON_pitch] = 41,
    [TOON_warm] = 100,
    [TOON_rim] = 29,
    [TOON_rim_width] = 100,
    [TOON_rim_warm] = 50,
    [TOON_satin] = 100,
    [TOON_satin_width] = 67,
    [TOON_bounce] = 76,
    [TOON_saturation] = 90,
    [TOON_hunter_enabled] = 1,
    [TOON_palette] = 1,
    [TOON_scatter] = 100,
    [TOON_palico_enabled] = 1,
    [TOON_ao] = 65,
    [TOON_ao_radius] = 7,
    [TOON_ao_red] = 80,
    [TOON_ao_green] = 53,
    [TOON_ao_blue] = 53,
    [TOON_hue] = 0,
    [TOON_contrast] = 117,
    [TOON_gamma] = 100,
    [TOON_brightness] = -3,
    [TOON_rim_hardness] = 0,
    [TOON_weapon_enabled] = 1,
    [TOON_outline] = 0,
    [TOON_line_width] = 1,
    [TOON_line_opacity] = 75,
    [TOON_line_red] = 0,
    [TOON_line_green] = 0,
    [TOON_line_blue] = 0,
    [TOON_silhouette] = 1,
    [TOON_shading_enabled] = 1,
    [TOON_silhouette_weapon] = 1,
    [TOON_silhouette_palico] = 1,
    [TOON_silhouette_width] = 2,
    [TOON_silhouette_opacity] = 100,
    [TOON_silhouette_red] = 128,
    [TOON_silhouette_green] = 240,
    [TOON_silhouette_blue] = 255,
    [TOON_normal_strength] = 50,
    [TOON_normal_debug] = 0,
};

enum { QUALITY_FULL, QUALITY_BALANCED, QUALITY_LIGHT };
#define TOON_PANEL_ID 0x324E4F54u
// One Forge writer and one renderer reader. A settings change is published with an even sequence.
typedef struct {
    uint32_t id, ready, sequence;
    int32_t value[TOON_COUNT];
} ToonPanel;
#endif
