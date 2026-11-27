#include <stdbool.h>
#include "../toon_controls.h"

extern bool igCollapsingHeader_TreeNodeFlags(const char *, int);
extern bool igSliderInt(const char *, int *, int, int, const char *, int);
extern bool igCheckbox(const char *, bool *);
struct ImVec2 { float x, y; };
extern bool igButton(const char *, struct ImVec2);
extern bool igCombo_Str(const char *, int *, const char *, int);
extern void igSameLine(float, float);
extern void igTextUnformatted(const char *, const char *);

typedef struct { uint16_t major, minor, patch; char name[64]; } ForgeInfo;
ToonPanel anime_toon_v52_panel = {.id = TOON_PANEL_ID};

static const struct { const char *label; int low, high; } sliders[] = {
#define UI_CONTROL(id, key, label, value, lo, hi) {label, lo, hi},
    TOON_CONTROLS(UI_CONTROL)
#undef UI_CONTROL
};

static const int32_t defined_look[TOON_COUNT] = {
    [TOON_cutoff] = 52,
    [TOON_width] = 45,
    [TOON_light] = 100,
    [TOON_dark] = 66,
    [TOON_ramp] = 75,
    [TOON_yaw] = -27,
    [TOON_pitch] = 39,
    [TOON_warm] = 0,
    [TOON_rim] = 0,
    [TOON_rim_width] = 27,
    [TOON_rim_warm] = 20,
    [TOON_satin] = 0,
    [TOON_satin_width] = 45,
    [TOON_bounce] = 24,
    [TOON_saturation] = 100,
    [TOON_enabled] = 1,
};

void forge_onLoad(ForgeInfo *info) {
    // ForgeInfo declares the loader API, independently of the Anime Toon release.
    info->major = 2;
    info->minor = 0;
    info->patch = 0;
    const char name[] = "Anime Toon";
    for (unsigned i = 0; i < sizeof name; i++) info->name[i] = name[i];
}

void forge_onImGuiRender(void) {
    ToonPanel *panel = &anime_toon_v52_panel;
    if (!igCollapsingHeader_TreeNodeFlags("卡通光照##AnimeToon", 0)) return;
    if (!__atomic_load_n(&panel->ready, __ATOMIC_ACQUIRE)) {
        igTextUnformatted("着色模块未连接", 0);
        return;
    }
    int value[TOON_COUNT];
    for (unsigned i = 0; i < TOON_COUNT; ++i) value[i] = panel->value[i];
    bool enabled = value[TOON_enabled] != 0;
    bool changed = igCheckbox("启用光照", &enabled);
    value[TOON_enabled] = enabled;
    igSameLine(0, 10);
    bool reset = igButton("默认参数", (struct ImVec2){0,0});
    igSameLine(0, 9);
    bool defined = igButton("加强明暗", (struct ImVec2){0,0});
    if (reset || defined) {
        int palette = value[TOON_palette];
        const int32_t *preset = reset ? toon_defaults : defined_look;
        for (unsigned i = 0; i < TOON_COUNT; ++i) value[i] = preset[i];
        if (defined) value[TOON_palette] = palette;
        changed = true;
    }
    changed |= igCombo_Str("渐变配色", &value[TOON_palette], "冷紫\0暖色\0自定义\0关闭\0", -1);
    changed |= igSliderInt(sliders[TOON_ramp].label, &value[TOON_ramp], 0, 100, "%d", 0);
    for (unsigned i = 0; i < TOON_ramp; ++i)
        changed |= igSliderInt(sliders[i].label, &value[i], sliders[i].low, sliders[i].high, "%d", 0);
    if (igCollapsingHeader_TreeNodeFlags("更多设置", 0)) {
        for (unsigned i = TOON_ramp + 1; i < TOON_enabled; ++i)
            changed |= igSliderInt(sliders[i].label, &value[i], sliders[i].low, sliders[i].high, "%d", 0);
    }
    if (changed) {
        __atomic_add_fetch(&panel->sequence, 1, __ATOMIC_SEQ_CST);
        for (unsigned i = 0; i < TOON_COUNT; ++i) __atomic_store_n(&panel->value[i], value[i], __ATOMIC_RELAXED);
        __atomic_add_fetch(&panel->sequence, 1, __ATOMIC_SEQ_CST);
    }
}

