// Independent global controls. Keep settings.bin and the three v8.6 profiles intact.
enum { AIR_ON, AIR_AMOUNT, AIR_START, AIR_AUTO, AIR_RGB, SELF_ON=AIR_RGB+3,
       SELF_AMOUNT, SELF_SOFT, SELF_GRAD, SELF_FORM, SELF_RGB, FX_COUNT=SELF_RGB+3 };
typedef struct { unsigned magic; int v[FX_COUNT]; } FeatureSettings;
#define FX_DEFAULTS { 0x38385441, {0,25,200,50,255,255,255,1,25,100,100,100,75,27,27} }
static FeatureSettings fx=FX_DEFAULTS;
// F1 tuning is global and does not change the existing preset record.
static float shadow_strength=1.f, shadow_radius=1.f, shadow_depth_bias=1.f;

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
