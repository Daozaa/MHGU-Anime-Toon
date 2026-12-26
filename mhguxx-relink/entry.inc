#include "panel_keys.inc"
#include "panel_api.h"
static int panel_id;
static bool attempted;
static unsigned panel_tick;
static struct Route {
    uint32_t offset;
    const char *name;
    NvnFn *implementation,wrapper;
    uint32_t original,installed;
} routes[]={
#define ROUTE(off,name,handler) {off,"nvn"#name,&nv_##name,on_##handler,0,0}
    ROUTE(0x191F870,TexturePoolRegisterTexture,reg_texture),
    ROUTE(0x191F874,TexturePoolRegisterImage,reg_image),
    ROUTE(0x191F7C8,QueuePresentTexture,present),
    ROUTE(0x191FCD0,CommandBufferDrawArrays,arrays),
    ROUTE(0x191FC5C,CommandBufferBindChannelMaskState,channel_state),
    ROUTE(0x191FC68,CommandBufferBindPolygonState,polygon_state),
    ROUTE(0x191FC58,CommandBufferBindBlendState,blend_state),
    ROUTE(0x191FC60,CommandBufferBindColorState,color_state),
    ROUTE(0x191FC6C,CommandBufferBindDepthStencilState,depth_state),
    ROUTE(0x191FD0C,CommandBufferSetViewport,viewport),
    ROUTE(0x191FC7C,CommandBufferBindVertexBuffer,vertex_buffer),
    ROUTE(0x191FC80,CommandBufferBindVertexBuffers,vertex_buffers),
    ROUTE(0x191FC48,CommandBufferBeginRecording,begin),
    ROUTE(0x191FC70,CommandBufferBindVertexAttribState,attrib),
    ROUTE(0x191FC74,CommandBufferBindVertexStreamState,stream),
    ROUTE(0x191FC78,CommandBufferBindProgram,bind_program),
    ROUTE(0x191FC84,CommandBufferBindUniformBuffer,uniform),
    ROUTE(0x191FC9C,CommandBufferBindTexture,bind_texture),
    ROUTE(0x191FCD4,CommandBufferDrawElements,elements),
    ROUTE(0x191FCD8,CommandBufferDrawElementsBaseVertex,elements_base),
    ROUTE(0x191FDB4,CommandBufferSetRenderTargets,targets),
    ROUTE(0,CommandBufferSetTexturePool,pool)
#undef ROUTE
};
#define EACH_ROUTE for(struct Route *r=routes;r<routes+sizeof routes/sizeof *routes;++r)
static bool install(void){
    uint32_t graphics=LD32(main_text+0x2126998);
    if(!graphics || !LD32(graphics+36*4) || !LD32(main_text+0x2126AFC))return false;
    silhouette_device=LD32(graphics+36*4);
    silhouette_proc=find_proc;
    EACH_ROUTE{
        r->original=register_fn(r->name,*r->implementation);
        if(!r->original){trace("Missing original %s",r->name);return false;}
        if(!r->offset){
            for(unsigned off=0x191F700;off<0x191FF00;off+=4)
                if(LD32(main_text+off)==r->original){r->offset=off;break;}
        }
        if(!r->offset || LD32(main_text+r->offset)!=r->original){
            trace("Cannot attach %s: expected %x got %x. Check duplicate graphics mods.",
                  r->name,r->original,LD32(main_text+r->offset));return false;
        }
    }
    setup_stack=reserve(1024);
    if(!setup_stack)return false;
#define ASSIGN(off,old,fn) old=out_##fn;
    SLOTS(ASSIGN)
#undef ASSIGN
    set_pool=out_pool;
    prepare_programs(init_program,set_shaders);
    if(!program_count[WORLD_FLAT])return false;
    reset_rows();
    EACH_ROUTE{
        char tag[128];snprintf(tag,sizeof tag,"AnimeToon.%s",r->name);
        r->installed=register_fn(tag,r->wrapper);
        if(!r->installed){trace("Could not register %s",tag);return false;}
    }
    EACH_ROUTE ST32(main_text+r->offset,r->installed);
    ready=1;
    trace("Native x64 rendering ready: %u NVN routes, guest=%zu bytes, normal=%d shadow=%d bloom=%d edge=%d outline=%d air=%d",
          (unsigned)(sizeof routes/sizeof *routes),gpu_live,settings[TOON_normal_strength],fx.v[SELF_ON],
          bloom_cfg.enabled,light.enabled,settings[TOON_outline],fx.v[AIR_ON]);
    return true;
}

static void material_after(RmCallHandle *call,const RmHostApi *a,void *user){
    (void)user;
    uint32_t obj=0,result=0;
    if(rm.call_result(a,call,&result) || !result || rm.call_arg(a,call,0,&obj) || !obj)return;
    register_player_materials(guest_ptr(LD32(obj+25*4)));
}

RM_NATIVE_EXPORT int anime_toon_close_panel_v1(void);
static void panel_cb(const RmHostApi *a,void *u){
    (void)a;(void)u;
#ifdef __ANDROID__
    if(rm.ui_button(a,"返回设置")){anime_toon_close_panel_v1();return;}
#endif
    panel_tick=4;draw_panel();end_group();panel_padding(1);
}
RM_NATIVE_EXPORT int anime_toon_close_panel_v1(void){
    if(!api || !panel_id || rm.ui_panel_remove(api,panel_id))return 0;
    panel_id=0;
    if(mask_preview){mask_preview=0;publish_settings();}
    if(dirty_frames && !save_settings())dirty_frames=180;
    return 1;
}
static void show_panel(const RmHostApi *a,void *u){
    (void)u;
    if(panel_id && panel_focus && panel_focus(a,panel_id,1))return;
    if(anime_toon_close_panel_v1())return;
    close_peer("hunter-wardrobe","hunter_wardrobe.dll","hw_close_panel_v1");
    close_peer("better-camera","better_camera.dll","better_camera_close_panel_v1");
    reset_armed=false;confirm_slot=-1;expanded=NULL;
#ifdef __ANDROID__
    const char *title="Anime Toon 10###ToonEditor";
#else
    const char *title=panel_focus?"Anime Toon 10   F1 切换   Esc 返回###ToonEditor":"Anime Toon 10 · Relink###DazeModPanel";
#endif
    if(rm.ui_panel_add_ex(a,title,panel_cb,NULL,1,1,8,24,1,panel_focus?354:286,650,&panel_id))
        trace("Could not open settings: %s",rm.last_error(a));
    else if(panel_focus)panel_focus(a,panel_id,1);
}
static void frame_cb(const RmHostApi *a,void *u,const char *event,double dt){
    (void)u;(void)event;
    refresh_wardrobe_assets();
    if(panel_focus){
        if(panel_id && !panel_focus(a,panel_id,0))panel_id=0;
    }else if(menu_back())anime_toon_close_panel_v1();
    uint32_t graphics=attempted?0:LD32(main_text+0x2126998);
    if(graphics && LD32(graphics+36*4) && LD32(main_text+0x2126AFC)){
        attempted=true;
        if(!install())trace("Renderer unavailable: check GU 1.4.0, NVN providers and launcher version.");
    }
    (void)a;
    if(panel_tick && (!panel_focus || !panel_id) && !--panel_tick){
        if(mask_preview){mask_preview=0;publish_settings();}
        reset_armed=false;confirm_slot=-1;expanded=NULL;
        if(dirty_frames && !save_settings())dirty_frames=180;
    }
    if(atx_count)atx_update((float)dt);
    if(dirty_frames && !--dirty_frames){
        if(!save_settings())dirty_frames=180;else preset_result=NULL;
    }
}
RM_NATIVE_EXPORT int anime_toon_register_v1(AtxEntry entry){
    return api && !attempted?atx_register(entry):-1;
}
RM_NATIVE_EXPORT const RmInterfaceHeader *rmod_query_interface(const char *name,uint32_t abi){
    static const PanelControls panel={{sizeof panel,1},anime_toon_close_panel_v1};
    static const AtxService service={{sizeof service,1},anime_toon_register_v1};
    if(!api || abi!=1 || !name)return NULL;
    if(!strcmp(name,"settings.panel"))return &panel.header;
    if(!strcmp(name,"anime-toon.register"))return &service.header;
    return NULL;
}
RM_NATIVE_EXPORT const char *rmod_last_error(void){return error_text;}
RM_NATIVE_EXPORT int rmod_init(const RmHostApi *a){
    if(!bind_api(a))return -1;
    trace("Anime Toon 10.0.0-beta.7 / Runtime Mods native ABI v%u, size %u",a->version,a->size);
    main_text=rm.game_base(a);
    uint32_t first=0;
    if(main_text!=0x200000 || rm.guest_read_u32(a,main_text+0xB4570C,&first) ||
       first!=0xE92D4FF0 || LD32(main_text+0xB45710)!=0xE24DD024){
        snprintf(error_text,sizeof error_text,"Unexpected GU material loader: %x, %x",main_text,first);return -1;
    }
    query_native=(RmNativeQueryInterfaceFn)host_symbol("rm_native_query_interface");
    arena_stats=(RmNativeGuestArenaStatsFn)host_symbol("rm_native_guest_arena_stats");
    lookup=(void*)host_symbol("hle_lookup_impl");
    register_fn=(void*)host_symbol("hle_register");
    if(!lookup || !register_fn){strcpy(error_text,"Relink NVN exports unavailable");return -1;}
#define RESOLVE(name) if(!(nv_##name=lookup("nvn"#name))){strcpy(error_text,"Missing nvn"#name);return -1;}
    NVN_LIST(RESOLVE)
#undef RESOLVE
    init_settings();
    int handle;
    if(rm.hook_add_addr(a,main_text+0xB4570C,RM_HOOK_AFTER,0,material_after,NULL,0,&handle) ||
       rm.event_add(a,"host.frame",0,frame_cb,NULL,&handle) ||
       rm.setting_action(a,"anime-toon.open","mods","Anime Toon · 打开面板","在左侧调整，自动保存。按 Esc 返回。",show_panel,NULL)<0){
        snprintf(error_text,sizeof error_text,"Registration failed: %s",rm.last_error(a));return -1;
    }
    panel_keys_start();
    return 0;
}
RM_NATIVE_EXPORT void rmod_shutdown(void){
    panel_keys_stop();
    release_padding();
    if(ready){
        EACH_ROUTE if(LD32(main_text+r->offset)==r->installed)ST32(main_text+r->offset,r->original);
        ready=0;
    }
    if(dirty_frames)save_settings();
    api=NULL;
}

