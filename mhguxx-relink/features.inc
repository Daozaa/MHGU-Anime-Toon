// Independent global controls. Keep settings.bin and the three v8.6 profiles intact.
enum { AIR_ON, AIR_AMOUNT, AIR_START, AIR_AUTO, AIR_RGB, SELF_ON=AIR_RGB+3,
       SELF_AMOUNT, SELF_SOFT, SELF_GRAD, SELF_FORM, SELF_RGB, FX_COUNT=SELF_RGB+3 };
typedef struct { unsigned magic; int v[FX_COUNT]; } FeatureSettings;
#define FX_DEFAULTS { 0x38385441, {0,25,200,50,255,255,255,1,25,100,100,100,75,27,27} }
static FeatureSettings fx=FX_DEFAULTS;

static void update_legacy_shadow_color(FeatureSettings *settings)
{
    int *rgb=&settings->v[SELF_RGB];
    if(rgb[0]==27 && rgb[1]==37 && rgb[2]==75){
        static const FeatureSettings defaults=FX_DEFAULTS;
        for(unsigned i=0;i<3;i++)rgb[i]=defaults.v[SELF_RGB+i];
    }
}
static const char fx_path[]="app:/nativeNX/anime_toon/atmosphere.bin";
static const int fx_low[]={0,0,20,0,0,0,0,0,0,0,0,0,0,0,0};
static const int fx_high[]={1,100,500,100,255,255,255,1,100,100,100,100,255,255,255};
static bool feature_file(void)
{
    unsigned h=igImFileOpen(fx_path,"rb");
    if(!h) return false;
    FeatureSettings disk;
    bool ok=igImFileGetSize(h)==sizeof(disk);
    if(ok){
        ok=igImFileRead(&disk,sizeof(disk),1,h)==1;
        if(ok && disk.magic==0x37385441){
            // v8.7 stored screen-space length and angle in the last group.
            disk.magic=fx.magic;
            for(unsigned i=SELF_AMOUNT;i<FX_COUNT;i++)disk.v[i]=fx.v[i];
        }
        ok=ok && disk.magic==fx.magic;
        for(unsigned i=0;ok && i<FX_COUNT;i++) ok=disk.v[i]>=fx_low[i] && disk.v[i]<=fx_high[i];
        if(ok){
            update_legacy_shadow_color(&disk);
            fx=disk;
        }
    }
    return igImFileClose(h) && ok;
}
// ASL2. Rows are unmarked, skin, hair and metal. Preserve all ASL1 values.
typedef struct { unsigned magic; int pair[4][2]; } ShadowLights;
static const ShadowLights default_lights={0x324c5341,{{25,45},{25,45},{50,100},{200,100}}};
static ShadowLights lights;
static bool shadow_lights_file(void)
{
    lights=default_lights;
    unsigned h=igImFileOpen("app:/nativeNX/anime_toon/shadow_lights.bin","rb");
    if(!h)return false;
    ShadowLights disk;
    uint64_t size=igImFileGetSize(h);
    bool ok=false;
    if(size==16){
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
    trace("[Anime Toon] ASL %u read=%u base %d/%d skin %d/%d hair %d/%d metal %d/%d",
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
// Separate file so upgrades never replace any existing shadow or material settings.
typedef struct { unsigned magic; int lit,enabled,amount,width; unsigned rgb,reserved; } HunterLight;
#define LIGHT_DEFAULT {0x314c4841,115,0,75,12,0xffff00,0}
static HunterLight light=LIGHT_DEFAULT;
static bool hunter_light_file(void){
    unsigned h=igImFileOpen("app:/nativeNX/anime_toon/hunter_light.bin","rb");
    if(!h)return false;
    HunterLight disk=light;
    bool ok=igImFileGetSize(h)==sizeof(disk);
    if(ok){
        ok=igImFileRead(&disk,sizeof(disk),1,h)==1 && disk.magic==light.magic &&
         (unsigned)disk.lit<=200 && (unsigned)disk.enabled<=1 && (unsigned)disk.amount<=150 &&
         disk.width>=2 && disk.width<=24 && disk.rgb<=0xffffff;
        if(ok)light=disk;
        trace("[Anime Toon] Lit %d%% hunter glow %d strength %d width %d",light.lit,light.enabled,light.amount,light.width);
    }
    igImFileClose(h);return ok;
}
typedef struct { unsigned magic; int enabled,threshold,gain,radius; unsigned tint; } HunterBloom;
#define BLOOM_DEFAULT {0x314d4c42,0,65,175,6,0x6fbbff}
static HunterBloom bloom_cfg=BLOOM_DEFAULT;
static bool bloom_file(void){
    unsigned h=igImFileOpen("app:/nativeNX/anime_toon/bloom.bin","rb");
    if(!h)return false;
    HunterBloom disk=bloom_cfg;
    bool ok=igImFileGetSize(h)==sizeof(disk);
    if(ok){
        ok=igImFileRead(&disk,sizeof(disk),1,h)==1 && disk.magic==bloom_cfg.magic &&
          (unsigned)disk.enabled<=1 && (unsigned)disk.threshold<=100 &&
          (unsigned)disk.gain<=400 && disk.radius>=4 && disk.radius<=64 && disk.tint<=0xffffff;
        if(ok)bloom_cfg=disk;
        trace("[Anime Toon] Hunter bloom %d threshold %d gain %d radius %d tint %x",
            bloom_cfg.enabled,bloom_cfg.threshold,bloom_cfg.gain,bloom_cfg.radius,bloom_cfg.tint);
    }
    igImFileClose(h);
    return ok;
}
// Keep the legacy bloom flag in sync for saved snapshots.
static void set_shadow_group(bool on)
{
    fx.v[SELF_ON]=on;
    bloom_cfg.enabled=on;
}

static void reset_shadow_group(bool on)
{
    static const FeatureSettings defaults=FX_DEFAULTS;
    for(unsigned i=SELF_ON;i<FX_COUNT;i++)fx.v[i]=defaults.v[i];
    lights=default_lights;
    light.lit=((HunterLight)LIGHT_DEFAULT).lit;
    bloom_cfg=(HunterBloom)BLOOM_DEFAULT;
    set_shadow_group(on);
}

static bool packed_color(const char *label,unsigned *value)
{
    float color[3];
    for(unsigned i=0;i<3;i++)color[i]=((*value>>(8*i))&255)/255.f;
    if(!igColorEdit3(label,color,0))return false;
    *value=0;
    for(unsigned i=0;i<3;i++)
        *value|=(color[i]<0?0u:color[i]>1?255u:(unsigned)(color[i]*255.f+.5f))<<(8*i);
    return true;
}

static int shadow_page,zone;
#define SL(i,label,fmt) changed|=igSliderInt(label,&fx.v[i],fx_low[i],fx_high[i],fmt,0)
static bool shadow_panel(void)
{
    bool changed=false;
    if(!igCollapsingHeader_TreeNodeFlags("自阴影与辉光参数##shadowControls",0))return false;
    igCombo_Str("调节项目",&shadow_page,"角色自阴影\0阴影分区\0人物辉光\0",3);
    if(!fx.v[SELF_ON])igTextUnformatted("顶部开关已关闭，调整后开启即可查看。",0);
    else if(shadow_page>=2){
        if(!settings[TOON_hunter_enabled])igTextUnformatted("请先开启猎人效果。",0);
        else igTextUnformatted("辉光在村庄和任务中显示，强度为零时关闭。",0);
    }
    if(shadow_page==0){
        changed|=igSliderInt("受光面亮度",&light.lit,0,200,"%d%%",0);
        SL(SELF_AMOUNT,"阴影强度","%d%%");
        SL(SELF_SOFT,"柔和度","%d%%");
        SL(SELF_GRAD,"明暗过渡","%d%%");
        SL(SELF_FORM,"背光面强度","%d%%");
        changed|=feature_color(SELF_RGB,"阴影颜色");
    }else if(shadow_page==1){
        igCombo_Str("阴影分区",&zone,"衣料与未标记区域\0皮肤 · 红通道\0头发 · 绿通道\0金属 · 蓝通道\0",4);
        changed|=igSliderInt("阴影内高光",&lights.pair[zone][0],0,200,"%d%%",0);
        changed|=igSliderInt("阴影内边缘光",&lights.pair[zone][1],0,200,"%d%%",0);
        if(!profiles.masks)igTextUnformatted("遮罩已关闭，全身沿用未标记区域。",0);
        if(igButton("重置此阴影分区",(struct ImVec2){0,0})){
            copy_bytes(lights.pair[zone],default_lights.pair[zone],sizeof(lights.pair[0]));
            changed=true;
        }
        igSameLine(0,8);
        if(igButton("重置全部阴影分区",(struct ImVec2){0,0})){
            lights=default_lights;changed=true;
        }
    }else{
        changed|=igSliderInt("辉光阈值",&bloom_cfg.threshold,0,100,"%d%%",0);
        changed|=igSliderInt("辉光强度",&bloom_cfg.gain,0,400,"%d%%",0);
        changed|=igSliderInt("辉光范围",&bloom_cfg.radius,4,64,"%d px",0);
        changed|=packed_color("辉光颜色",&bloom_cfg.tint);
        if(igButton("重置人物辉光",(struct ImVec2){0,0})){
            bloom_cfg=(HunterBloom)BLOOM_DEFAULT;
            set_shadow_group(fx.v[SELF_ON]);changed=true;
        }
    }
    if(igButton("重置自阴影与辉光参数",(struct ImVec2){0,0})){
        reset_shadow_group(fx.v[SELF_ON]);changed=true;
    }
    return changed;
}

static bool edge_glow_panel(void)
{
    if(!igCollapsingHeader_TreeNodeFlags("边缘辉光##edgeGlowControls",0))return false;
    bool on=light.enabled;
    bool changed=igCheckbox("启用边缘辉光",&on);
    light.enabled=on;
    changed|=igSliderInt("边缘辉光强度",&light.amount,0,150,"%d%%",0);
    changed|=igSliderInt("边缘辉光半径",&light.width,2,24,"%d px",0);
    changed|=packed_color("边缘辉光颜色",&light.rgb);
    if(igButton("重置边缘辉光",(struct ImVec2){0,0})){
        int lit=light.lit;
        light=(HunterLight)LIGHT_DEFAULT;
        light.lit=lit;
        changed=true;
    }
    return changed;
}

static bool air_panel(void)
{
    if(!igCollapsingHeader_TreeNodeFlags("场景空气透视##airControls",0))return false;
    static const FeatureSettings defaults=FX_DEFAULTS;
    igTextUnformatted("独立保存，不随预设切换。",0);
    bool on=fx.v[AIR_ON],changed=igCheckbox("启用空气透视",&on);
    fx.v[AIR_ON]=on;
    SL(AIR_AMOUNT,"远景浓度","%d%%");
    SL(AIR_START,"起雾距离","%d");
    SL(AIR_AUTO,"跟随场景雾色","%d%%");
    changed|=feature_color(AIR_RGB,"自定雾色");
    if(igButton("重置空气透视",(struct ImVec2){0,0})){
        for(unsigned i=0;i<SELF_ON;i++)fx.v[i]=defaults.v[i];
        changed=true;
    }
    return changed;
}
#undef SL
