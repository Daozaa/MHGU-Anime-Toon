/* Anime Toon extension ABI 1 - MHGUXX-Relink x86-64. */
#ifndef ANIME_TOON_EXT_H
#define ANIME_TOON_EXT_H
#include <stdint.h>
#define ATX_ABI 1u
#define ATX_VERSION(a,b,c) (((a)<<16)|((b)<<8)|(c))
#define ATX_SIGNATURE "AnimToon.Ext.V1"
#define ATX_MAX_DATA 4096u
enum { ATX_MATERIAL=1, ATX_FRAMES=2, ATX_STORAGE=4, ATX_SURFACE=8, ATX_OUTLINE=16, ATX_DRAWS=32 };
enum { ATX_HUNTER=1, ATX_WEAPON=2, ATX_PALICO=4, ATX_OTHER=8 };
enum { ATX_CONSTANT=1, ATX_CUTOUT=2, ATX_BLENDED=4, ATX_ELIGIBLE=8, ATX_EQUIPMENT=16 };
enum { ATX_MATCH=1, ATX_ADMIT=2, ATX_KEEP_STOCK=4 }; /* material decisions */
enum { ATX_REFRESH=1 }; /* on_frame return value */
enum { ATX_HOST=0, ATX_OFF=1, ATX_ALL=2, ATX_MATCHED=3 };
enum { ATX_FLAT=1, ATX_TWO_SIDED=2, ATX_PREVIEW=4, ATX_SELECTED=8 };
enum { ATX_OK=1, ATX_MISSING=0, ATX_IO=-1, ATX_ARGUMENT=-2 };

typedef struct {
    uint32_t size, abi, version, capabilities, ready;
    /* Only in on_ready and on_update. read returns payload size or <=0. */
    int32_t (*read)(uint32_t handle,void *dst,uint32_t capacity);
    int32_t (*write)(uint32_t handle,const void *src,uint32_t bytes);
} AtxHost;
typedef struct {
    uint32_t size, slot, token, owner, flags, material_type, group;
    char path[65]; /* Base Color, NUL terminated. group=0 when untagged */
    const char *directory; /* optional; borrowed */
} AtxMaterial;
typedef struct {
    uint32_t size, frame, scene, drawn, matched, composited, enabled;
    uint32_t shading, shadow, bloom, outline, width_px, opacity, rgb, light_quality;
} AtxFrame;
typedef struct {
    uint32_t mode, width_px, opacity, rgb; /* 1..6, 0..100, 0xRRGGBB */
} AtxLine;
typedef struct { uint32_t size; AtxLine line[3]; } AtxStyle; /* hunter, weapon, Palico */
typedef struct {
    uint32_t size, abi, required;
    char id[32];
    int32_t (*on_ready)(const AtxHost *host,uint32_t handle);
    void (*on_update)(float dt);
    uint32_t (*on_frame)(const AtxFrame *previous);
    uint32_t (*on_material)(const AtxMaterial *material);
    void (*on_release)(uint32_t slot,uint32_t token);
    void (*on_drawn)(const AtxMaterial *material,uint32_t flags);
    void (*on_style)(const AtxFrame *previous,AtxStyle *style);
} AtxExtension;

typedef int (*AtxRegister)(int32_t (*entry)(const AtxHost *, AtxExtension *));
#ifdef ATX_RELINK_DISCOVERY
#include "../host/mod_native_resources.h"
typedef struct { RmInterfaceHeader header; AtxRegister attach; } AtxService;
#endif
#define ATX_ENTRY static int32_t anime_toon_extension_v1(const AtxHost *host, AtxExtension *out)
#endif
