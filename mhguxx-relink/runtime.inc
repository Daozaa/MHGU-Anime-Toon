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


