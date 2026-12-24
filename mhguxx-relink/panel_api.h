// Game thread only. Older hosts have no query export.
#pragma once
#include "host/mod_native_resources.h"
// Older hosts index panel geometry by handle instead of visible index after
// closing a panel. Reuse one ImGui window ID for the two mutually exclusive
// settings panels and maintain a minimum content width in auto-resize mode.
static int padding_texture;
static float legacy_scale(void){
    static void *(*focus)(void);
    static bool (*size)(void*,int*,int*);
    static bool checked;
    if(!checked){
        checked=true;
        void *sdl=GetModuleHandleA("SDL3.dll");
        if(sdl){
            focus=(void*)GetProcAddress(sdl,"SDL_GetKeyboardFocus");
            size=(void*)GetProcAddress(sdl,"SDL_GetWindowSizeInPixels");
        }
    }
    void *window=focus?focus():NULL;
    int w=0,h=0;
    static float scale=1;
    if(window && size && size(window,&w,&h) && h>0)scale=h>720?h/720.f:1.f;
    return scale;
}
static void panel_padding(float h){
    if(!padding_texture){
        const uint32_t transparent=0;
        padding_texture=rm.ui_texture_raw(api,&transparent,1,1);
    }
    if(padding_texture>0)rm.ui_image(padding_texture,262.f*legacy_scale(),h>1?h:1);
}
static void release_padding(void){
    if(padding_texture>0)rm.ui_texture_destroy(padding_texture);
    padding_texture=0;
}
typedef struct {
    RmInterfaceHeader header;
    int (*close)(void);
} PanelControls;
static void close_peer(const char *id,const char *dll,const char *symbol){
    RmNativeQueryInterfaceFn find=(RmNativeQueryInterfaceFn)GetProcAddress(GetModuleHandleA(NULL),"rm_native_query_interface");
    if(find){
        RmInterfaceQuery q={sizeof q,1,id,"settings.panel",1,sizeof(PanelControls)};
        const PanelControls *ctrl=(const PanelControls*)find(&q);
        if(ctrl && ctrl->close)ctrl->close();
    }else{
        void *peer=GetModuleHandleA(dll);
        int (*close_peer_panel)(void)=peer?(void*)GetProcAddress(peer,symbol):NULL;
        if(close_peer_panel)close_peer_panel();
    }
}
