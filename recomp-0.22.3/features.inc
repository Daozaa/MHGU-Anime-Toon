// Independent global controls. Keep settings.bin and the three v8.6 profiles intact.
enum { AIR_ON, AIR_AMOUNT, AIR_START, AIR_AUTO, AIR_RGB, SELF_ON=AIR_RGB+3,
       SELF_AMOUNT, SELF_SOFT, SELF_GRAD, SELF_FORM, SELF_RGB, FX_COUNT=SELF_RGB+3 };
typedef struct { unsigned magic; int v[FX_COUNT]; } FeatureSettings;
#define FX_DEFAULTS { 0x38385441, {1,25,200,50,255,255,255,1,15,100,100,100,27,37,75} }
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
// ASL2. Rows are unmarked, skin, hair and metal. Preserve all ASL1 values.
typedef struct { unsigned magic; int pair[4][2]; } ShadowLights;
static const ShadowLights default_lights={0x324c5341,{{25,45},{25,45},{50,100},{200,100}}};
static ShadowLights lights;
static bool shadow_lights_file(bool save)
{
    if(!save)lights=default_lights;
    unsigned h=igImFileOpen("app:/nativeNX/anime_toon/shadow_lights.bin",save?"rb+":"rb");
    if(!h)return false;
    ShadowLights disk;
    uint64_t size=igImFileGetSize(h);
    bool ok=false;
    if(save)ok=igImFileWrite(&lights,sizeof(lights),1,h)==1;
    else if(size==16){
        unsigned v[4];
        ok=igImFileRead(v,16,1,h)==1 && v[0]==0x314c5341 && v[1]<=200 && v[2]<=200 && v[3]<=200;
        if(ok)for(unsigned i=0;i<4;i++){
            lights.pair[i][0]=i==2?v[3]:v[1];
            lights.pair[i][1]=v[2];
        }
    }else if(size==sizeof(disk)){
        ok=igImFileRead(&disk,sizeof(disk),1,h)==1 && disk.magic==lights.magic;
        for(unsigned i=0;ok&&i<4;i++)
            ok=(unsigned)disk.pair[i][0]<=200 && (unsigned)disk.pair[i][1]<=200;
        if(ok)lights=disk;
    }
    bool closed=igImFileClose(h);
    if(!save)forge_log_trace("[Anime Toon] ASL %u read=%u base %d/%d skin %d/%d hair %d/%d metal %d/%d",
        (unsigned)size,ok,lights.pair[0][0],lights.pair[0][1],lights.pair[1][0],lights.pair[1][1],
        lights.pair[2][0],lights.pair[2][1],lights.pair[3][0],lights.pair[3][1]);
    return closed && ok;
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
        static int zone;
        igTextUnformatted("阴影内光效 · 100% 保持受光时的强度",0);
        igCombo_Str("阴影分区",&zone,"衣料与未标记区域\0皮肤 · 红通道\0头发 · 绿通道\0金属 · 蓝通道\0",4);
        changed|=igSliderInt("阴影内高光",&lights.pair[zone][0],0,200,"%d%%",0);
        changed|=igSliderInt("阴影内边缘光",&lights.pair[zone][1],0,200,"%d%%",0);
        if(!profiles.masks)igTextUnformatted("遮罩已关闭，全身沿用未标记区域。",0);
        else igTextUnformatted("分区沿用材质遮罩，无遮罩时使用未标记区域。",0);
        if(igButton("重置当前阴影分区",(struct ImVec2){0,0})){
            copy_bytes(lights.pair[zone],default_lights.pair[zone],sizeof(lights.pair[0]));
            changed=true;
        }
        igSameLine(0,10);
        if(igButton("重置全部阴影光效",(struct ImVec2){0,0})){
            lights=default_lights;
            changed=true;
        }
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
