// MHGUXX-Relink, 64-bit native hosts. Keep host pointers out of the game's 32-bit structs.
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include "host/mod_native.h"
#include "host/mod_native_resources.h"
#include "host/cpu.h"
#include "host/platform.h"
#include "host/wardrobe_assets.h"

static const RmHostApi *api;
static RmHostApi rm;
static char error_text[256];
static _Thread_local uint32_t current_lr;
static inline void *guest_ptr(uint32_t v){return v?G2H(v):NULL;}
static inline bool is_guest(const void *p){return (uintptr_t)p-GUEST_BASE<=UINT32_MAX;}
static void trace(const char *fmt,...) {
    char s[640]; va_list args;
    va_start(args,fmt);vsnprintf(s,sizeof s,fmt,args);va_end(args);
    rm.log(api,1,s);
}
// v17 inserted hit_context, four shared state functions and guest_call_fp within
// the v13 table. Read the exact known layouts only. Pass the original ctx back.
static bool bind_api(const RmHostApi *a){
    if(!a)return false;
    if(a->version==13 && a->size==sizeof rm)rm=*a;
    else if(a->version==17 && a->size==sizeof rm+6*sizeof(void *)){
        size_t end[]={offsetof(RmHostApi,call_next),offsetof(RmHostApi,data_delete),
                      offsetof(RmHostApi,guest_scan),sizeof rm};
        size_t skipped[]={0,1,5,6},start=0;
        for(unsigned i=0;i<4;i++){
            memcpy((char*)&rm+start,(const char*)a+start+skipped[i]*sizeof(void*),end[i]-start);
            start=end[i];
        }
    }else{
        snprintf(error_text,sizeof error_text,"Unsupported Relink native ABI v%u (%u bytes). Expected v13 or v17.",a->version,a->size);
        return false;
    }
    api=a;return true;
}
// Use private assets for stock parameters and the launcher's layered RomFS for maps.
static _Thread_local struct { uint8_t *data; size_t size,offset; bool local; } files[4];
static HwVisitV2 wardrobe_visit;
static HwReadV1 wardrobe_read;
static RmNativeQueryInterfaceFn query_native;

// Resolve tables on the game thread. The provider publishes file readers
// which borrow data only for the duration of a call. Its module stays loaded
// until the host has stopped drawing and begun Runtime Mods shutdown.
static void refresh_wardrobe_assets(void){
    HwVisitV2 visit=NULL;
    HwReadV1 read=NULL;
    if(query_native){
        const RmInterfaceQuery query={sizeof query,1,HW_ASSET_PROVIDER,HW_ASSET_INTERFACE,
                                      HW_ASSET_INTERFACE_ABI,sizeof(HwAssetService)};
        const HwAssetService *service=(const HwAssetService *)query_native(&query);
        if(service){visit=service->visit;read=service->read;}
    }
#ifdef _WIN32
    // beta.6 and older Windows Wardrobe builds export these symbols directly.
    if(!visit && !read && rm.mod_loaded(api,HW_ASSET_PROVIDER)){
        visit=(HwVisitV2)loaded_symbol("hunter_wardrobe.dll","hw_asset_visit_v2");
        read=(HwReadV1)loaded_symbol("hunter_wardrobe.dll","hw_asset_read_v1");
    }
#endif
    __atomic_store_n(&wardrobe_read,read,__ATOMIC_RELEASE);
    __atomic_store_n(&wardrobe_visit,visit,__ATOMIC_RELEASE);
}
static unsigned igImFileOpen(const char *path,const char *mode){
    (void)mode;
    unsigned i=1;
    for(;i<4 && files[i].data;i++){}
    if(i==4)return 0;
    void *p=NULL;int n=0;
    const char *base="app:/nativeNX/anime_toon/";
    bool local=false;
    if(!strncmp(path,"hw:/",4)){
        HwReadV1 read_asset=__atomic_load_n(&wardrobe_read,__ATOMIC_ACQUIRE);
        if(!read_asset)return 0;
        char *tail=NULL; unsigned id=strtoul(path+4,&tail,10);
        if(!id || *tail!='/')return 0;
        const char *rel=tail+1;
        n=read_asset(id,rel,NULL,0);
        if(n<=0 || n>(32<<20) || !(p=malloc(n)))return 0;
        if(read_asset(id,rel,p,n)!=n){free(p);return 0;}
        local=true;
    }else if(!strncmp(path,base,strlen(base)) && !strchr(path+strlen(base),'/')){
        char rel[160]; snprintf(rel,sizeof rel,"defaults/%s",path+strlen(base));
        if(rm.asset_read(api,rel,&p,&n)){
            if(strcmp(rel,"defaults/ramp.txt") || rm.asset_read(api,"defaults/ramp-example.txt",&p,&n))return 0;
        }
    }else if(rm.romfs_read(api,path,&p,&n,32<<20))return 0;
    files[i]=(typeof(files[0])){p,(size_t)n,0,local};
    return i;
}
static bool igImFileClose(unsigned h){
    if(!h || h>=4 || !files[h].data)return false;
    if(files[h].local)free(files[h].data);else rm.asset_free(files[h].data);
    files[h].data=NULL;return true;
}
static uint64_t igImFileGetSize(unsigned h){return h<4?files[h].size:0;}
static uint64_t igImFileRead(void *dst,uint64_t size,uint64_t count,unsigned h){
    if(!h || h>=4 || !files[h].data || !size || count>(files[h].size-files[h].offset)/size)return 0;
    memcpy(dst,files[h].data+files[h].offset,size*count);
    files[h].offset+=size*count;return count;
}

// Relink UI. The tree API needs a matching end for both open and closed nodes.
static bool group_open;
static void end_group(void){if(group_open)rm.ui_tree_end(api);group_open=false;}
static bool igCollapsingHeader_TreeNodeFlags(const char *s,int flags){
    (void)flags;end_group();group_open=true;return rm.ui_tree(api,s)!=0;
}
static bool igSliderInt(const char *label,int *v,int lo,int hi,const char *fmt,int flags){
    (void)flags;(void)fmt;
    double d=rm.ui_slider(api,label,*v,lo,hi,1);
    int n=d<lo?lo:d>hi?hi:(int)(d+(d<0?-.5:.5));
    if(*v==n)return false;
    *v=n;return true;
}
static bool igCheckbox(const char *label,bool *v){
    bool n=rm.ui_checkbox(api,label,*v)!=0;
    if(*v==n)return false;
    *v=n;return true;
}
struct ImVec2{float x,y;};
static bool igButton(const char *label,struct ImVec2 ignored){(void)ignored;return rm.ui_button(api,label)!=0;}
// The F1 window can claim popup focus every frame in bda3906c. Inline
// choices stay usable with F1 open and never need to steal focus from it.
static const char *expanded;
static bool igCombo_Str(const char *label,int *v,const char *opts,int count){
    char buf[192];const char *items[12];
    int n=0;
    while(*opts && n<count && n<12){items[n++]=opts;opts+=strlen(opts)+1;}
    if(!n)return false;
    if(*v<0 || *v>=n)*v=0;
    snprintf(buf,sizeof buf,"%s   %s   %s###pick-%s",label,items[*v],expanded==label?"-":"+",label);
    if(rm.ui_button(api,buf))expanded=expanded==label?NULL:label;
    if(expanded==label)for(int i=0;i<n;i++){
        snprintf(buf,sizeof buf,"  %s  %s##%s-%d",i==*v?"*":" ",items[i],label,i);
        if(rm.ui_button(api,buf)){
            expanded=NULL;
            if(i==*v)return false;
            *v=i;return true;
        }
    }
    return false;
}
static bool igColorEdit3(const char *label,float *value,int flags){
    bool changed=false;
    for(int i=0;i<3;i++){
        char name[180];snprintf(name,sizeof name,"%c · %s","RGB"[i],label);
        int v=(int)(255*value[i]+.5f);
        if(igSliderInt(name,&v,0,255,"%d",flags)){value[i]=v/255.f;changed=true;}
    }
    return changed;
}
static void igSameLine(float a,float b){(void)a;(void)b;}
static void igTextUnformatted(const char *s,const char *end){(void)end;rm.ui_text(api,s);}

static size_t gpu_live,gpu_peak;
static RmNativeGuestArenaStatsFn arena_stats;
static unsigned gpu_failures;
static void *gpu_alloc(unsigned n){
    uint32_t p=rm.guest_alloc(api,n);
    if(!p){gpu_failures++;trace("Guest allocation failed (%u): %s",n,rm.last_error(api));return NULL;}
    gpu_live+=n;
    if(gpu_peak<gpu_live)gpu_peak=gpu_live;
    if(n>(256u<<10)+255)trace("Guest allocation +%u, live %zu bytes",n,gpu_live);
    return G2H(p);
}
static void gpu_free(void *p,unsigned n){
    if(p && !rm.guest_free(api,H2G(p)) && gpu_live>=n)gpu_live-=n;
}
// Shader bytes and NVN objects must stay alive as long as the render backend
// can reference them. Small allocations share pages. Game IDs pass through.
static uint32_t arena,available;
static uint32_t reserve(unsigned bytes){
    bytes=(bytes+255u)&~255u;
    if(bytes>available){
        unsigned n=bytes>(256u<<10)?bytes:(256u<<10);
        void *p=gpu_alloc(n+255);
        if(!p)return 0;
        arena=(H2G(p)+255)&~255u;available=n;
    }
    unsigned out=arena; arena+=bytes;available-=bytes;return out;
}
static struct Mapping {const void *key;uint32_t guest,size;} mapping[8192];
static uint32_t mirror(const void *src,unsigned n,bool update){
    if(is_guest(src))return H2G(src);
    if((uintptr_t)src<=UINT32_MAX)return (uint32_t)(uintptr_t)src;
    unsigned i=((unsigned)((uintptr_t)src>>4)*2654435761u)>>19;
    for(unsigned k=0;k<8192;k++,i=(i+1)&8191){
        struct Mapping *m=mapping+i;
        if(!m->key){
            unsigned a=reserve(n);if(!a)return 0;
            *m=(struct Mapping){src,a,n};
            update=true;
        }
        if(m->key!=src)continue;
        if(n>m->size)return 0;
        if(update)memcpy(G2H(m->guest),src,n);
        return m->guest;
    }
    return 0;
}
// Opaque object memory is initialized by NVN, never copied out of the native struct.
static uint32_t object_addr(const void *obj){
    if((uintptr_t)obj<=UINT32_MAX)return (uint32_t)(uintptr_t)obj;
    if(is_guest(obj))return H2G(obj);
    uint32_t addr;memcpy(&addr,obj,4);
    return addr;
}
static uint32_t new_object(void *obj){
    uint32_t addr=reserve(256);memcpy(obj,&addr,4);return addr;
}


