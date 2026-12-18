// Independent global controls. Keep settings.bin and the three v8.6 profiles intact.
enum { AIR_ON, AIR_AMOUNT, AIR_START, AIR_AUTO, AIR_RGB, SELF_ON=AIR_RGB+3,
       SELF_AMOUNT, SELF_SOFT, SELF_GRAD, SELF_FORM, SELF_RGB, FX_COUNT=SELF_RGB+3 };
typedef struct { unsigned magic; int v[FX_COUNT]; } FeatureSettings;
#define FX_DEFAULTS { 0x38385441, {1,25,200,50,255,255,255,1,25,55,75,32,54,59,73} }
static FeatureSettings fx=FX_DEFAULTS;
static const char fx_path[]="app:/nativeNX/anime_toon/atmosphere.bin";
static const int fx_low[]={0,0,20,0,0,0,0,0,0,0,0,0,0,0,0};
static const int fx_high[]={1,100,500,100,255,255,255,1,100,100,100,100,255,255,255};
static bool feature_file(bool save)
{
    unsigned h=igImFileOpen(fx_path,save?"rb+":"rb");
    if(!h) return false;
    FeatureSettings disk;
    bool ok=igImFileGetSize(h)==sizeof(disk);
    if(ok && save) ok=igImFileWrite(&fx,sizeof(fx),1,h)==1;
    if(ok && !save){
        ok=igImFileRead(&disk,sizeof(disk),1,h)==1;
        if(ok && disk.magic==0x37385441){
            // v8.7 stored screen-space length and angle in the last group.
            disk.magic=fx.magic;
            for(unsigned i=SELF_AMOUNT;i<FX_COUNT;i++)disk.v[i]=fx.v[i];
        }
        ok=ok && disk.magic==fx.magic;
        for(unsigned i=0;ok && i<FX_COUNT;i++) ok=disk.v[i]>=fx_low[i] && disk.v[i]<=fx_high[i];
        if(ok) copy_bytes(&fx,&disk,sizeof(fx));
    }
    return igImFileClose(h) && ok;
}
// Separate file so installing this update never replaces live v8.8 settings.
typedef struct { unsigned magic; int satin,rim,hair; } ShadowLights;
static const ShadowLights default_lights={0x314C5341,25,45,30};
static ShadowLights lights;
static bool shadow_lights_file(bool save)
{
    if(!save) lights=default_lights;
    unsigned h=igImFileOpen("app:/nativeNX/anime_toon/shadow_lights.bin",save?"rb+":"rb");
    if(!h)return false;
    ShadowLights disk;
    bool ok=igImFileGetSize(h)==sizeof(disk);
    if(ok && save)ok=igImFileWrite(&lights,sizeof(lights),1,h)==1;
    if(ok && !save){
        ok=igImFileRead(&disk,sizeof(disk),1,h)==1 && disk.magic==lights.magic &&
            (unsigned)disk.satin<=200 && (unsigned)disk.rim<=200 && (unsigned)disk.hair<=200;
        if(ok)lights=disk;
    }
    return igImFileClose(h) && ok;
}
static bool feature_color(unsigned first,const char *label)
{
    float color[3];
    for(unsigned c=0;c<3;c++) color[c]=fx.v[first+c]/255.f;
    if(!igColorEdit3(label,color,0)) return false;
    for(unsigned c=0;c<3;c++) fx.v[first+c]=color[c]<0?0:color[c]>1?255:(int)(color[c]*255.f+.5f);
    return true;
}
static bool feature_panel(void)
{
    bool changed=false;
    static const FeatureSettings defaults=FX_DEFAULTS;
#define SL(i,label,fmt) changed|=igSliderInt(label,&fx.v[i],fx_low[i],fx_high[i],fmt,0)
    if(igCollapsingHeader_TreeNodeFlags("场景空气透视",0)){
        bool on=fx.v[AIR_ON];
        changed|=igCheckbox("启用全景空气透视",&on);
        fx.v[AIR_ON]=on;
        SL(AIR_AMOUNT,"远景浓度","%d%%");
        SL(AIR_START,"起雾距离","%d");
        SL(AIR_AUTO,"跟随场景雾色","%d%%");
        changed|=feature_color(AIR_RGB,"自定雾色");
        if(igButton("重置空气透视",(struct ImVec2){0,0})){
            for(unsigned i=0;i<SELF_ON;i++)fx.v[i]=defaults.v[i];
            changed=true;
        }
    }
    if(igCollapsingHeader_TreeNodeFlags("角色自阴影",0)){
        bool on=fx.v[SELF_ON];
        changed|=igCheckbox("启用角色自阴影",&on);
        fx.v[SELF_ON]=on;
        SL(SELF_AMOUNT,"自阴影强度","%d%%");
        SL(SELF_SOFT,"渐变柔和度","%d%%");
        SL(SELF_GRAD,"明暗过渡","%d%%");
        SL(SELF_FORM,"背光面强度","%d%%");
        changed|=feature_color(SELF_RGB,"自阴影颜色");
        igTextUnformatted("阴影内的卡通光效 · 100% 保持原强度",0);
        changed|=igSliderInt("阴影内高光",&lights.satin,0,200,"%d%%",0);
        changed|=igSliderInt("阴影内边缘光",&lights.rim,0,200,"%d%%",0);
        changed|=igSliderInt("阴影内头发高光",&lights.hair,0,200,"%d%%",0);
        igTextUnformatted("头发分区需材质遮罩，无分区时跟随高光。",0);
        if(igButton("重置阴影内光效",(struct ImVec2){0,0})){
            lights=default_lights;
            changed=true;
        }
        igSameLine(0,10);
        if(igButton("重置自阴影",(struct ImVec2){0,0})){
            for(unsigned i=SELF_ON;i<FX_COUNT;i++)fx.v[i]=defaults.v[i];
            lights=default_lights;
            changed=true;
        }
        igTextUnformatted("跟随场景光源，可独立于卡通着色使用。",0);
    }
#undef SL
    return changed;
}
