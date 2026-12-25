// A separate native Runtime Mod, loaded after anime-toon. No draw overrides.
#define ATX_RELINK_DISCOVERY
#include "anime_toon_ext.h"
#include <string.h>
#include <stdio.h>
#include "../host/mod_native.h"
__declspec(dllimport) void * __stdcall GetModuleHandleA(const char *);
__declspec(dllimport) void * __stdcall GetProcAddress(void *,const char *);
static const RmHostApi *api;
static void (*write_log)(const RmHostApi *,int,const char *);
static void drawn(const AtxMaterial *m,uint32_t flags){
    static uint32_t seen;
    if(seen&m->owner)return;
    seen|=m->owner;
    char line[216];
    snprintf(line,sizeof line,"Anime Toon draw owner=%u slot=%u flags=%u path=%s",m->owner,m->slot,flags,m->path);
    write_log(api,1,line);
}
ATX_ENTRY{
    if(host->abi!=ATX_ABI || host->size<sizeof *host || !host->ready || !(host->capabilities&ATX_DRAWS))return 0;
    *out=(AtxExtension){.size=sizeof *out,.abi=ATX_ABI,.required=ATX_DRAWS,.id="sample-observer",.on_drawn=drawn};
    return ATX_OK;
}
RM_NATIVE_EXPORT int rmod_init(const RmHostApi *a){
    if(!a)return -1;
    if(a->version==13 && a->size==sizeof *a)write_log=a->log;
    else if(a->version==17 && a->size==sizeof *a+6*sizeof(void *))
        memcpy(&write_log,(const char*)a+offsetof(RmHostApi,log)+6*sizeof(void*),sizeof write_log);
    else return -1;
    api=a;
    RmNativeQueryInterfaceFn find=(void*)GetProcAddress(GetModuleHandleA(NULL),"rm_native_query_interface");
    if(find){
        RmInterfaceQuery q={sizeof q,1,"anime-toon","anime-toon.register",1,sizeof(AtxService)};
        const AtxService *service=(const AtxService*)find(&q);
        return service && service->attach?service->attach(anime_toon_extension_v1):-1;
    }
    void *host=GetModuleHandleA("anime_toon.dll");
    if(!host)return -1;
    AtxRegister reg=(AtxRegister)GetProcAddress(host,"anime_toon_register_v1");
    return reg?reg(anime_toon_extension_v1):-1;
}

