// Optional host exports. Resolve by name on the running executable. These do
// not extend RmHostApi or change the v17 ABI. Do not link them unconditionally.
#pragma once
#include <stdint.h>

typedef struct {
    uint32_t size, version;  // caller supplies sizeof(RmGuestArenaStats), 1
    uint32_t live_bytes, live_blocks;
    uint32_t reusable_bytes, free_blocks, largest_free;
} RmGuestArenaStats;

// Snapshot of the Runtime Mods arena only, not HLE headroom or GPU memory.
// Returns 0 on success. Unsupported versions / short buffers are left alone.
typedef int (*RmNativeGuestArenaStatsFn)(RmGuestArenaStats *stats);

// Raw AAPCS32 lanes. The caller handles signature-specific padding, VFP
// allocation, aggregate returns and guest pointers. All counts are in words.
typedef struct {
    uint32_t size, version;  // sizeof(RmGuestCallEx), 1
    uint32_t addr, word_count, vfp_count;
    uint32_t words[32];      // r0-r3 followed by 0..28 stack words
    uint32_t vfp[16];        // s0-s15 (d0-d7 as little-endian word pairs)
    uint32_t out_r[4], out_vfp[16];
} RmGuestCallEx;

typedef int (*RmNativeGuestCallExFn)(RmGuestCallEx *call);

// Optional native-to-native interfaces. Game thread only. The provider owns
// the returned immutable table. Consume immediately, never retain on unload.
typedef struct {
    uint32_t size, version;  // sizeof(RmInterfaceQuery), 1
    const char *mod_id, *name;
    uint32_t abi, min_size;  // requested provider ABI and table prefix
} RmInterfaceQuery;
typedef struct { uint32_t size, abi; } RmInterfaceHeader;
typedef const RmInterfaceHeader *(*RmNativeQueryInterfaceFn)(const RmInterfaceQuery *query);
// Optional provider export: rmod_query_interface. Return NULL if unsupported.
typedef const RmInterfaceHeader *(*RmProviderQueryFn)(const char *name, uint32_t abi);
