// bda3906c keeps capturing game input if an input panel survives the
// settings menu. Observe only the menu back keys in Relink's SDL3 queue.
// A held-key poll alone misses taps that start and end in the same frame.
#ifdef _WIN32
typedef struct {
    uint32_t type,reserved;
    uint64_t timestamp;
    uint32_t window_id,keyboard_id,scan,key;
    uint16_t mod,raw;
    bool down,repeat;
} MenuKey;
typedef bool (*MenuWatch)(void*,const MenuKey*);
static void (*remove_watch)(MenuWatch,void*);
#endif
// On hosts with integrated editors F1 belongs to the launcher. The host
// reports title-bar / Esc closes so a stale handle cannot swallow a click.
#include "host/mod_native_scoped.h"
static RmNativePanelFocusV1 panel_focus;
#ifdef _WIN32
static unsigned back_requested;
static bool watch_back(void *unused,const MenuKey *e){
    (void)unused;
    if(e->type==0x300 && !e->repeat && (e->scan==58 || e->scan==41))
        __atomic_store_n(&back_requested,1,__ATOMIC_RELEASE);
    return true;
}
#endif
static void panel_keys_start(void){
    panel_focus=(RmNativePanelFocusV1)host_symbol("rm_native_panel_focus_v1");
#ifdef _WIN32
    if(panel_focus)return;
    void *sdl=GetModuleHandleA("SDL3.dll");
    if(!sdl)return;
    bool (*add)(MenuWatch,void*)=(void*)GetProcAddress(sdl,"SDL_AddEventWatch");
    remove_watch=(void*)GetProcAddress(sdl,"SDL_RemoveEventWatch");
    if(!add || !remove_watch || !add(watch_back,NULL))remove_watch=NULL;
#endif
}
static bool menu_back(void){
#ifdef _WIN32
    return __atomic_exchange_n(&back_requested,0,__ATOMIC_ACQUIRE) ||
           (!remove_watch && (rm.input_pressed(api,58) || rm.input_pressed(api,41)));
#else
    return rm.input_pressed(api,41);
#endif
}
static void panel_keys_stop(void){
#ifdef _WIN32
    if(remove_watch)remove_watch(watch_back,NULL);
    remove_watch=NULL;
#endif
}
