#include "../toon_controls.h"

// Recomp 0.17.9 Vulkan descriptor ABI. The game owns transient buffer lifetimes.
typedef struct { uint64_t buf, off; void *ptr; } VkSpan;
typedef VkSpan (*TransientCopy)(const void *, uint64_t, uint64_t);
typedef struct { uint64_t buffer, offset, range; } BufferInfo;
typedef struct {
    uint32_t sType;
    const void *pNext;
    uint64_t dstSet;
    uint32_t binding, array_element, count, type;
    const void *image;
    const BufferInfo *buffer;
    const void *texel;
} DescriptorWrite;
_Static_assert(sizeof(DescriptorWrite) == 64 && offsetof(DescriptorWrite, buffer) == 48, "Unexpected Vulkan ABI");
typedef void (*UpdateDescriptors)(void *, uint32_t, const DescriptorWrite *, uint32_t, const void *);

static const struct { const char *key; int low, high; } controls[] = {
#define ENTRY(id, key, label, value, lo, hi) {key, lo, hi},
    TOON_CONTROLS(ENTRY)
#undef ENTRY
};
static int32_t values[TOON_COUNT];
static char settings_file[1400];
static TransientCopy copy_transient;
static UpdateDescriptors original_update;
static uint32_t (*find_guest_symbol)(const char *);
static ToonPanel *panel;
static uint32_t last_sequence;
static ULONGLONG next_lookup, save_at;
static bool dirty;

static void save_live_settings(void) {
    if (!dirty) return;
    for (unsigned i = 0; i < TOON_COUNT; ++i) {
        char text[16];
        snprintf(text, sizeof text, "%d", values[i]);
        WritePrivateProfileStringA("Toon", controls[i].key, text, settings_file);
    }
    dirty = false;
}

static void read_panel(void) {
    ULONGLONG now = GetTickCount64();
    if (!panel && now >= next_lookup) {
        next_lookup = now + 1000;
        uint32_t address = find_guest_symbol("anime_toon_v52_panel");
        if (address) {
            ToonPanel *candidate = (ToonPanel *)(uintptr_t)(UINT64_C(0x10000000000) + address);
            if (candidate->id == TOON_PANEL_ID) {
                panel = candidate;
                memcpy(panel->value, values, sizeof values);
                __atomic_store_n(&panel->ready, 1, __ATOMIC_RELEASE);
                host->log("[Anime Toon] Forge panel connected\n");
            }
        }
    }
    if (panel) {
        uint32_t sequence = __atomic_load_n(&panel->sequence, __ATOMIC_ACQUIRE);
        if (sequence != last_sequence && !(sequence & 1u)) {
            int32_t fresh[TOON_COUNT];
            for (unsigned i = 0; i < TOON_COUNT; ++i) fresh[i] = __atomic_load_n(&panel->value[i], __ATOMIC_RELAXED);
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            if (sequence == __atomic_load_n(&panel->sequence, __ATOMIC_RELAXED)) {
                for (unsigned i = 0; i < TOON_COUNT; ++i)
                    if (fresh[i] >= controls[i].low && fresh[i] <= controls[i].high) values[i] = fresh[i];
                last_sequence = sequence;
                save_at = now + 650;
                dirty = true;
                if (diagnostics) host->log("[Anime Toon] Live settings: light=%d dark=%d enabled=%d ramp=%d strength=%d\n",
                                           values[TOON_light], values[TOON_dark], values[TOON_enabled],
                                           values[TOON_palette], values[TOON_ramp]);
            }
        }
    }
    if (dirty && now >= save_at) save_live_settings();
}

static bool is_toon_write(const DescriptorWrite *write) {
    return write->binding == 24 && write->type == 6 && write->count == 1;
}

static void update_descriptors(void *device, uint32_t count, const DescriptorWrite *writes,
                               uint32_t copy_count, const void *copies) {
    if (count <= 128) {
        for (uint32_t i = 0; i < count; ++i) {
            if (!is_toon_write(&writes[i])) continue;
            read_panel();
            float params[(TOON_COUNT + 3) & ~3u] = {0};
            for (unsigned j = 0; j < TOON_COUNT; ++j) params[j] = (float)values[j] / 100.0f;
            VkSpan span = copy_transient(params, sizeof params, 256);
            if (!span.buf) break;
            BufferInfo info = {span.buf, span.off, sizeof params};
            DescriptorWrite patched[128];
            memcpy(patched, writes, count * sizeof *writes);
            for (uint32_t j = i; j < count; ++j)
                if (is_toon_write(&patched[j])) patched[j].buffer = &info;
            // Keep both the descriptor array and its buffer info alive for the full call.
            original_update(device, count, patched, copy_count, copies);
            return;
        }
    }
    original_update(device, count, writes, copy_count, copies);
}

static UpdateDescriptors *find_descriptor_import(HMODULE image) {
    uint8_t *base = (uint8_t *)image;
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return NULL;
    const IMAGE_NT_HEADERS64 *pe = (const IMAGE_NT_HEADERS64 *)(base + dos->e_lfanew);
    if (pe->Signature != IMAGE_NT_SIGNATURE || pe->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return NULL;
    IMAGE_DATA_DIRECTORY dir = pe->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return NULL;
    IMAGE_IMPORT_DESCRIPTOR *imports = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress);
    for (unsigned i = 0; i < dir.Size / sizeof *imports && imports[i].Name; ++i) {
        const IMAGE_IMPORT_DESCRIPTOR *entry = imports + i;
        if (_stricmp((const char *)(base + entry->Name), "vulkan-1.dll") || !entry->OriginalFirstThunk) continue;
        const IMAGE_THUNK_DATA64 *names = (const IMAGE_THUNK_DATA64 *)(base + entry->OriginalFirstThunk);
        UpdateDescriptors *slots = (UpdateDescriptors *)(base + entry->FirstThunk);
        for (unsigned j = 0; names[j].u1.AddressOfData; ++j) {
            uint64_t name = names[j].u1.AddressOfData;
            if (IMAGE_SNAP_BY_ORDINAL64(name)) continue;
            const IMAGE_IMPORT_BY_NAME *function = (const IMAGE_IMPORT_BY_NAME *)(base + name);
            if (!strcmp((const char *)function->Name, "vkUpdateDescriptorSets")) return &slots[j];
        }
    }
    return NULL;
}

static bool install_live_renderer(HMODULE image) {
    copy_transient = (TransientCopy)(uintptr_t)GetProcAddress(image, "vk_transient_copy");
    find_guest_symbol = (void *)(uintptr_t)GetProcAddress(image, "loader_find_symbol");
    UpdateDescriptors *slot = find_descriptor_import(image);
    DWORD protection, unused;
    if (!copy_transient || !find_guest_symbol || !slot || !*slot ||
        !VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &protection)) return false;
    original_update = *slot;
    *slot = update_descriptors;
    bool ok = install_translator(image);
    if (!ok) *slot = original_update;
    VirtualProtect(slot, sizeof *slot, protection, &unused);
    return ok;
}
