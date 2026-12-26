// Share the rendering and game code across native host platforms.
#pragma once

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static inline void *host_symbol(const char *name) {
    return (void *)GetProcAddress(GetModuleHandleW(NULL),name);
}

static inline void *loaded_symbol(const char *dll,const char *name) {
    HMODULE module=GetModuleHandleA(dll);
    return module?(void *)GetProcAddress(module,name):NULL;
}
#else
#include <dlfcn.h>

static inline void *library_symbol(const char *library,const char *name) {
    void *module=dlopen(library,RTLD_NOW|RTLD_NOLOAD);
    if(!module)return NULL;
    void *value=dlsym(module,name);
    dlclose(module);
    return value;
}

static inline void *host_symbol(const char *name) {
    // On Android the launcher is an SDL library, which can be loaded locally.
    // Prefer its exports so a symbol in another library cannot shadow them.
#ifdef __ANDROID__
    void *symbol=library_symbol("libmain.so",name);
    if(symbol)return symbol;
#endif
    return dlsym(RTLD_DEFAULT,name);
}
#endif
