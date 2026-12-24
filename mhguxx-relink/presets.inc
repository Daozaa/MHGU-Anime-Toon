// One snapshot covers all editable rendering options. Editing focus, mask
// preview and externally supplied assets are not persistent rendering options.
#include "storage.inc"
typedef struct {
    int32_t shared[TOON_COUNT];
    Profiles groups;
    FeatureSettings atmosphere;
    ShadowLights shadows;
    HunterLight glow;
    HunterBloom bloom;
} ToonSnapshot;
enum { PRESET_COUNT=6 };
// v9.2 set the edge flag whenever self-shadow was enabled. Record a
// separate opt-in in the existing reserved field without changing the layout.
enum { EDGE_GLOW_OPT_IN=0x31474445 };
typedef struct {
    ConfigHeader header;
    unsigned used;
    ToonSnapshot active, slots[PRESET_COUNT];
} ToonBank;
static ToonBank bank, scratch;
static const char *const bank_paths[]={"anime_toon_a.bin","anime_toon_b.bin"};
static bool storage_ready;
static int selected_preset, confirm_slot=-1;
static const char *preset_result;
static void capture_snapshot(ToonSnapshot *p) {
    copy_bytes(p->shared,settings,sizeof(settings));
    copy_bytes(&p->groups,&profiles,sizeof(profiles));
    p->atmosphere=fx;
    p->shadows=lights;
    p->glow=light;
    p->glow.reserved=light.enabled?EDGE_GLOW_OPT_IN:0;
    p->bloom=bloom_cfg;
}
static bool valid_snapshot(const ToonSnapshot *p) {
    const Profiles *q=&p->groups;
    if(q->magic!=0x31505441 || q->independent>7 || q->initialized>7 ||
       (q->independent&~q->initialized) || (unsigned)q->masks>1) return false;
    for(unsigned i=0;i<TOON_COUNT;i++){
        if(p->shared[i]<controls[i].low || p->shared[i]>controls[i].high)return false;
        for(unsigned j=0;j<3;j++)
            if(q->values[j][i]<controls[i].low || q->values[j][i]>controls[i].high)return false;
    }
    for(unsigned i=0;i<3;i++)for(unsigned j=0;j<3;j++)
        if((unsigned)q->response[i][j]>(j==2?100u:250u))return false;
    for(unsigned i=0;i<4;i++)
        if((unsigned)q->polish[i]>100 || (unsigned)p->shadows.pair[i][0]>200 ||
           (unsigned)p->shadows.pair[i][1]>200)return false;
    for(unsigned i=0;i<FX_COUNT;i++)
        if(p->atmosphere.v[i]<fx_low[i] || p->atmosphere.v[i]>fx_high[i])return false;
    const HunterLight *g=&p->glow;
    const HunterBloom *b=&p->bloom;
    return p->atmosphere.magic==0x38385441 && p->shadows.magic==0x324c5341 &&
        g->magic==0x314c4841 && (unsigned)g->lit<=200 && (unsigned)g->enabled<=1 &&
        (unsigned)g->amount<=150 && g->width>=2 && g->width<=24 && g->rgb<=0xffffff &&
        b->magic==0x314d4c42 && (unsigned)b->enabled<=1 && (unsigned)b->threshold<=100 &&
        (unsigned)b->gain<=400 && b->radius>=4 && b->radius<=64 && b->tint<=0xffffff;
}
static void apply_snapshot(const ToonSnapshot *p) {
    copy_bytes(settings,p->shared,sizeof(settings));
    copy_bytes(&profiles,&p->groups,sizeof(profiles));
    // Only the active record owns scene atmosphere. Ignore air values from
    // old slots without changing the v9.2 bank layout.
    for(unsigned i=p==&bank.active?AIR_ON:SELF_ON;i<FX_COUNT;i++)fx.v[i]=p->atmosphere.v[i];
    update_legacy_shadow_color(&fx);
    lights=p->shadows;
    light=p->glow;
    light.enabled=light.enabled && light.reserved==EDGE_GLOW_OPT_IN;
    light.reserved=0;
    bloom_cfg=p->bloom;
    set_shadow_group(fx.v[SELF_ON]);
    mask_preview=0;
    publish_settings();
}
static void restore_settings(void) {
    if(!storage_mount())return;
    bool ok=record_load(bank_paths,&bank.header,&scratch.header,sizeof(bank),0x31425441);

    storage_ready=true;
    if(ok && bank.used<(1u<<PRESET_COUNT) && valid_snapshot(&bank.active)){
        for(unsigned i=0;i<PRESET_COUNT;i++)
            if((bank.used&(1u<<i)) && !valid_snapshot(&bank.slots[i]))bank.used&=~(1u<<i);
        if(!dirty_frames){
            apply_snapshot(&bank.active);
            trace("[Anime Toon] restored revision=%u slots=%x hunter=%d",bank.header.serial,bank.used,settings[TOON_hunter_enabled]);
        }
    }else{
        bank.used=0;
        if(ok)save_status=-1;
        trace("[Anime Toon] using packaged or legacy settings");
    }
}
static bool save_settings(void) {
    save_status=-1;
    capture_snapshot(&bank.active);
    if(!storage_ready || !valid_snapshot(&bank.active) || !storage_mount())return false;
    bool ok=record_commit(bank_paths,&bank.header,&scratch.header,sizeof(bank),0x31425441);

    if(ok){save_status=1;dirty_frames=0;}
    trace("[Anime Toon] saved=%u revision=%u slots=%x hunter=%d shadow=%d bloom=%d edge=%d outline=%d",ok,bank.header.serial,bank.used,settings[TOON_hunter_enabled],fx.v[SELF_ON],bloom_cfg.enabled,light.enabled,settings[TOON_outline]);
    return ok;
}
static void store_preset(unsigned i) {
    static ToonSnapshot backup;
    unsigned old=bank.used;
    copy_bytes(&backup,&bank.slots[i],sizeof(backup));
    capture_snapshot(&bank.slots[i]);
    static const FeatureSettings neutral=FX_DEFAULTS;
    for(unsigned j=AIR_ON;j<SELF_ON;j++)bank.slots[i].atmosphere.v[j]=neutral.v[j];
    bank.used|=1u<<i;
    if(save_settings())preset_result="预设已保存";
    else{
        bank.used=old;
        copy_bytes(&bank.slots[i],&backup,sizeof(backup));
        preset_result="保存失败，原预设已保留";
    }
    confirm_slot=-1;
}
static void preset_panel(void) {
    if(!igCollapsingHeader_TreeNodeFlags("我的预设##AnimeToonPresets",0)){
        confirm_slot=-1;
        return;
    }
    if(!storage_ready){igTextUnformatted("等待存档目录就绪",0);return;}
    if(igCombo_Str("预设槽",&selected_preset,"预设 1\0预设 2\0预设 3\0预设 4\0预设 5\0预设 6\0",6)){
        confirm_slot=-1;
        preset_result=0;
    }
    if((unsigned)selected_preset>=PRESET_COUNT)return;
    bool filled=bank.used&(1u<<selected_preset);
    // Stable ImGui IDs preserve controller focus as the two buttons change labels.
    if(confirm_slot==selected_preset){
        if(igButton("确认覆盖###ToonStore",(struct ImVec2){0,0}))store_preset(selected_preset);
        igSameLine(0,10);
        if(igButton("取消覆盖###ToonApply",(struct ImVec2){0,0}))confirm_slot=-1;
    }else{
        if(igButton("保存当前效果###ToonStore",(struct ImVec2){0,0})){
            if(filled){confirm_slot=selected_preset;preset_result=0;}
            else {
                store_preset(selected_preset);
                filled=bank.used&(1u<<selected_preset);
            }
        }
        igSameLine(0,10);
        if(!filled)igTextUnformatted("空槽",0);
        else if(igButton("应用预设###ToonApply",(struct ImVec2){0,0})){
            apply_snapshot(&bank.slots[selected_preset]);
            if(save_settings())preset_result="已应用并保存";
            else {dirty_frames=180;preset_result="已应用，将重试保存";}
        }
    }
    if(preset_result)igTextUnformatted(preset_result,0);

}
