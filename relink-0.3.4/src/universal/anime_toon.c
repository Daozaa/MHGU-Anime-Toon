#include <stdbool.h>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define COBJMACROS
#include <windows.h>
#include <wincodec.h>

// MHGU Relink 0.3.4 engine module API and NVIDIA shader translator ABI.
typedef struct {
    uint32_t api;
    void (*log)(const char *, ...);
    bool (*setting)(const char *, char *, size_t);
    const char *module_dir;
    const char *port_version;
} MhguHost;

typedef struct {
    const char *name;
    void (*shutdown)(void);
} MhguEngineModule;

typedef struct { char name[128]; bool on; } ModEntry;
typedef struct {
    uint8_t attr_kind[32], rt_kind[8];
    bool depth_minus_one, flip_y, flip_x;
    uint32_t vs_out_mask;
    uint8_t glsl, alpha_func, alpha_coverage, hdr;
} ShaderKey;

typedef struct {
    int stage;
    char *msl;
    uint8_t translator_bindings[0x564 - 16];
    uint32_t attr_mask, out_mask;
} ShaderInfo;

_Static_assert(offsetof(ShaderInfo, out_mask) == 0x568, "unexpected translator layout");
typedef ShaderInfo *(*Translate)(const uint8_t *, size_t, int, const ShaderKey *);
typedef void (*Draw)(void *, bool);
typedef int (*ListMods)(ModEntry *, int);
typedef int (*PutEnv)(const char *, const char *);
typedef void *(*HostAlloc)(size_t);
typedef void (*HostFree)(void *);

static const MhguHost *host;
static Translate original;
static HostAlloc host_alloc;
static HostFree host_free;
static Draw original_draw;
static uint32_t *draw_attributes, *draw_attribute_count, *draw_streams, *draw_stream_count;
static const uint32_t *draw_color_mask;
static const uint8_t *draw_depth;
static void **draw_program;
static bool diagnostics;
static unsigned draw_logs;
static uint64_t logged_draws[64];
static char fragment_code[16384];
static volatile LONG vertex_translations;
static volatile LONG fragment_translations;
enum {
    TOON_NORMAL_INPUT = 15,
    TOON_VARYINGS = (1u << 14) | (1u << 15),
    TOON_SMOOTH = 1,
    TOON_GEOMETRY = 2,
};

__declspec(dllexport) const uint32_t mhgu_engine_module_api = 1;

static const char vertex_varyings[] =
    "layout(location = 14) out vec3 animeViewPosition;\n"
    "layout(location = 15) out vec3 animeNormal;\n";

static const char vertex_project[] =
    "vec3 animeView(vec4 clip, vec2 focal) {\n"
    "  return vec3(clip.xy / focal, clip.w);\n"
    "}\n"
    "vec2 animeFocal() {\n"
    "  vec4 x = uintBitsToFloat(cb4[0]);\n"
    "  vec4 y = uintBitsToFloat(cb4[1]);\n"
    "  vec4 z = uintBitsToFloat(cb4[2]);\n"
    "  return max(vec2(length(vec3(x.x,y.x,z.x)),length(vec3(x.y,y.y,z.y))),vec2(1e-5));\n"
    "}\n";

// Evaluate the game's own position transform at two small tangent offsets.
// Their cross product applies the correct normal transform even with blended
// bone matrices and non-uniform position scales. The final invocation uses a0
// verbatim and writes all of the game's native vertex outputs.
static const char vertex_smooth_main[] =
    "\nvoid main() {\n"
    "  vec2 focal = animeFocal();\n"
    "  vec3 normal = vec3(animePackedNormal.xyz) / 127.0;\n"
    "  float n2 = dot(normal,normal);\n"
    "  bool valid = n2 > 0.55 && n2 < 1.5;\n"
    "  vec3 u = vec3(0.0), v = vec3(0.0);\n"
    "  if (valid) {\n"
    "    normal *= inversesqrt(n2);\n"
    "    vec3 axis = abs(normal.z) < 0.9 ? vec3(0,0,1) : vec3(0,1,0);\n"
    "    vec3 tangent = normalize(cross(axis,normal));\n"
    "    vec3 bitangent = cross(normal,tangent);\n"
    "    animeMesh(a0 + vec4(tangent*0.03125,0));\n"
    "    u = animeView(gl_Position,focal);\n"
    "    animeMesh(a0 + vec4(bitangent*0.03125,0));\n"
    "    v = animeView(gl_Position,focal);\n"
    "  }\n"
    "  animeMesh(a0);\n"
    "  animeViewPosition = animeView(gl_Position,focal);\n"
    "  vec3 n = cross(u-animeViewPosition,v-animeViewPosition);\n"
    "  float len2 = dot(n,n);\n"
    "  animeNormal = valid && len2 > 1e-16 ? n * inversesqrt(len2) : vec3(0.0);\n"
    "}\n";

static char *insert_code(const char *source, const char *first, const char *head,
                         const char *second, const char *body) {
    size_t len = strlen(source), h = strlen(head), b = strlen(body);
    char *result = host_alloc(len + h + b + 1);
    if (!result)
        return NULL;
    char *p = result;
    size_t count = (size_t)(first - source);
    memcpy(p, source, count); p += count;
    memcpy(p, head, h); p += h;
    count = (size_t)(second - first);
    memcpy(p, first, count); p += count;
    memcpy(p, body, b); p += b;
    memcpy(p, second, len - (size_t)(second - source) + 1);
    return result;
}

static bool bind_vertex_effect(ShaderInfo *info, const ShaderKey *key) {
    unsigned mode = key->attr_kind[TOON_NORMAL_INPUT];
    if ((mode != TOON_SMOOTH && mode != TOON_GEOMETRY) || !(info->attr_mask & 1u) ||
        (info->attr_mask & (1u << TOON_NORMAL_INPUT)) ||
        (info->out_mask & TOON_VARYINGS) ||
        !strstr(info->msl, "in vec4 a0;") ||
        !strstr(info->msl, "uniform sampler2D t0;") ||
        !strstr(info->msl, "textureLod(t0,") ||
        !strstr(info->msl, "as_f(cb4[0][0])") || !strstr(info->msl, "as_f(cb4[2][3])") ||
        !strstr(info->msl, "as_f(cb4[3][3])"))
        return false;
    const char *source = info->msl;
    const char *head = strstr(source, "void main()");
    const char *end = strrchr(source, '}');
    if (!head || !end || end <= head)
        return false;
    char *patched;
    if (mode == TOON_SMOOTH) {
        const char *probe = "layout(location = 15) in ivec4 animePackedNormal;\n";
        const char *mesh = "void animeMesh(vec4 a0)";
        const char *body = head + strlen("void main()");
        size_t prefix = (size_t)(head - source);
        size_t capacity = strlen(source) + sizeof vertex_varyings + sizeof vertex_project +
                          sizeof vertex_smooth_main + strlen(probe) + strlen(mesh) + 1;
        patched = host_alloc(capacity);
        if (patched) {
            memcpy(patched, source, prefix);
            snprintf(patched + prefix, capacity - prefix, "%s%s%s%s%s%s",
                     vertex_varyings, probe, vertex_project, mesh, body, vertex_smooth_main);
        }
    } else {
        char header[sizeof vertex_varyings + sizeof vertex_project];
        snprintf(header, sizeof header, "%s%s", vertex_varyings, vertex_project);
        patched = insert_code(source, head, header, end,
            "  animeViewPosition = animeView(gl_Position,animeFocal());\n"
            "  animeNormal = vec3(0.0);\n");
    }
    if (!patched)
        return false;
    host_free(info->msl);
    info->msl = patched;
    if (mode == TOON_SMOOTH)
        info->attr_mask |= 1u << TOON_NORMAL_INPUT;
    info->out_mask |= TOON_VARYINGS;
    return true;
}

static bool bind_fragment_effect(ShaderInfo *info, const ShaderKey *key) {
    if ((key->vs_out_mask & TOON_VARYINGS) != TOON_VARYINGS || (info->attr_mask & TOON_VARYINGS) ||
        (info->out_mask & 15u) != 15u || key->rt_kind[0] ||
        !strstr(info->msl, "uniform sampler2D t0;") ||
        !strstr(info->msl, "layout(location = 0) out vec4 c0;"))
        return false;
    const char *source = info->msl;
    const char *head = strstr(source, "void main() {\n");
    const char *start = head ? head + strlen("void main() {\n") : NULL;
    const char *alpha = start ? strstr(start, "  c0[3] = ") : NULL;
    const char *body = alpha ? strchr(alpha, '\n') : NULL;
    if (!body)
        return false;
    ++body;
    static const char face[] = "  vec3 animeFace = cross(dFdx(animeViewPosition),dFdy(animeViewPosition));\n";
    static const char shade[] = "  c0.rgb = animeShade(c0.rgb, animeNormal, animeViewPosition, animeFace);\n";
    size_t capacity = strlen(source) + strlen(fragment_code) + sizeof face + sizeof shade;
    char *patched = host_alloc(capacity);
    if (!patched)
        return false;
    snprintf(patched, capacity, "%.*s%s%.*s%s%.*s%s%s",
             (int)(head - source), source, fragment_code, (int)(start - head), head,
             face, (int)(body - start), start, shade, body);
    host_free(info->msl);
    info->msl = patched;
    info->attr_mask |= TOON_VARYINGS;
    return true;
}

static ShaderInfo *translate_toon(const uint8_t *code, size_t size, int stage, const ShaderKey *key) {
    ShaderInfo *info = original(code, size, stage, key);
    if (!info || !info->msl || !key->glsl)
        return info;
    unsigned long long address = (unsigned long long)((uintptr_t)code - UINT64_C(0x10000000000));
    if (stage == 0 && bind_vertex_effect(info, key)) {
        if (InterlockedIncrement(&vertex_translations) <= 8 || diagnostics)
            host->log("[Anime Toon] VS %llx: %s\n", address,
                key->attr_kind[TOON_NORMAL_INPUT] == TOON_SMOOTH ? "model normals" : "surface normals");
    } else if (stage == 1 && bind_fragment_effect(info, key)) {
        if (InterlockedIncrement(&fragment_translations) <= 8 || diagnostics)
            host->log("[Anime Toon] FS %llx: Toon color (alpha test %u)\n", address, key->alpha_func);
    }
    return info;
}

static uint32_t packed_normal(unsigned count) {
    uint32_t position = draw_attributes[0];
    unsigned stream = (position >> 8) & 31;
    unsigned offset = position >> 13;
    unsigned format = position & 255;
    if (stream >= 16 || stream >= *draw_stream_count || draw_streams[2 * stream + 1] > 1)
        return 0;
    unsigned stride = draw_streams[2 * stream];
    if (format != 0x2b && format != 0x22 && format != 0x2e)
        return 0;
    // Use the game's explicitly bound packed normal first.
    uint32_t normal = count > 1 ? draw_attributes[1] : 0;
    unsigned normal_stream = (normal >> 8) & 31;
    if (((normal & 255) == 0x26 || (normal & 255) == 0x28) &&
        normal_stream < 16 && normal_stream < *draw_stream_count &&
        draw_streams[2 * normal_stream + 1] <= 1 &&
        (normal >> 13) + 4 <= draw_streams[2 * normal_stream])
        return (normal & ~255u) | 0x28u;
    // Unlit MT Framework layouts omit the normal binding. In packed short4
    // streams the normal follows the position, before tangent, UV and weights.
    if (!(normal & 255u) && format == 0x2b && stride >= offset + 20) {
        for (unsigned i = 2; i < count; ++i) {
            uint32_t uv = draw_attributes[i];
            unsigned uv_format = uv & 255;
            if (((uv >> 8) & 31) != stream)
                continue;
            bool uv_after_tangent = (uv >> 13) == offset + 16 && uv_format >= 0x11 && uv_format <= 0x15;
            // Four-weight streams place bone indices before the UV and the
            // remaining weights. The game reads UV and weights as a half4.
            bool uv_after_bones = (uv >> 13) == offset + 20 && uv_format == 0x29 &&
                                  stride >= offset + 28;
            if (uv_after_tangent || uv_after_bones)
                return 0x28u | (stream << 8) | ((offset + 8) << 13);
        }
    }
    // A valid 3D position layout can still use per-fragment geometry normals.
    return 0x27u | (stream << 8) | (offset << 13);
}

static void log_draw(const void *command, uint32_t normal) {
    const uint64_t *args = (const uint64_t *)((const char *)command + 8);
    if (args[2] < 10000 || draw_logs == sizeof logged_draws / sizeof logged_draws[0])
        return;
    uint64_t vertex, fragment;
    memcpy(&vertex, (const char *)*draw_program + 8, sizeof vertex);
    memcpy(&fragment, (const char *)*draw_program + 48, sizeof fragment);
    uint64_t signature = vertex ^ (fragment << 32);
    for (unsigned i = 0; i < draw_logs; ++i)
        if (logged_draws[i] == signature)
            return;
    logged_draws[draw_logs++] = signature;
    host->log("[Anime Toon] Candidate draw VS %llx FS %llx indices %llu stride %u normal format %x\n",
        (unsigned long long)vertex, (unsigned long long)fragment, (unsigned long long)args[2],
        draw_streams[2 * ((draw_attributes[0] >> 8) & 31)], normal & 255u);
}

static void draw_toon(void *command, bool indexed) {
    uint32_t count = *draw_attribute_count;
    if (!indexed || !*draw_program || count < 2 || count > 16 ||
        (count == 16 && (draw_attributes[TOON_NORMAL_INPUT] & 255u)) ||
        !draw_depth[0] || (*draw_color_mask & 7u) != 7u) {
        original_draw(command, indexed);
        return;
    }
    uint32_t normal = packed_normal(count);
    if (!normal) {
        original_draw(command, indexed);
        return;
    }
    if (diagnostics)
        log_draw(command, normal);
    uint32_t prior[16];
    unsigned first = count < TOON_NORMAL_INPUT ? count : TOON_NORMAL_INPUT;
    memcpy(prior + first, draw_attributes + first, (16 - first) * sizeof prior[0]);
    memset(draw_attributes + first, 0, (TOON_NORMAL_INPUT - first) * sizeof prior[0]);
    draw_attributes[TOON_NORMAL_INPUT] = normal;
    *draw_attribute_count = 16;
    original_draw(command, indexed);
    memcpy(draw_attributes + first, prior + first, (16 - first) * sizeof prior[0]);
    *draw_attribute_count = count;
}

static void write_bridge(uint8_t *code, uintptr_t entry) {
    code[0] = 0x48; code[1] = 0xb8;       // mov rax, address
    memcpy(code + 2, &entry, sizeof entry);
    code[10] = 0xff; code[11] = 0xe0;    // jmp rax
}

static void redirect_call(uint8_t *site, const uint8_t *destination) {
    int32_t displacement = (int32_t)((intptr_t)destination - (intptr_t)(site + 5));
    memcpy(site + 1, &displacement, sizeof displacement);
}

static bool install_translator(HMODULE image) {
    // Redirect the validated graphics translator and draw calls. Leave compute untouched.
    uint8_t *base = (uint8_t *)image;
    uint8_t *first = base + 0x173f95;
    uint8_t *second = base + 0x173fc4;
    uint8_t *draw = base + 0x1716e2;
    // This instruction references the validated draw-state layout's attribute count.
    const uint8_t *draw_state_ref = base + 0x176e6d;
    if ((uintptr_t)original != (uintptr_t)base + 0x14fbe0 ||
        memcmp(first, "\xe8\x46\xbc\xfd\xff\x48\x89\x06", 8) ||
        memcmp(second, "\xe8\x17\xbc\xfd\xff\x48\x89\x46\x08", 9) ||
        memcmp(draw, "\xe8\x89\x56\x00\x00\xe9\x55\x06\x00", 9) ||
        memcmp(draw_state_ref, "\x8b\x0d\xcd\x56\x4f\x02", 6))
        return false;
    original_draw = (Draw)(uintptr_t)(base + 0x176d70);
    draw_program = (void **)(base + 0x266c480);
    draw_attributes = (uint32_t *)(base + 0x266c500);
    draw_color_mask = (const uint32_t *)(base + 0x266c4c8);
    draw_depth = (const uint8_t *)(base + 0x266c4d0);
    draw_attribute_count = (uint32_t *)(base + 0x266c540);
    draw_streams = (uint32_t *)(base + 0x266c544);
    draw_stream_count = (uint32_t *)(base + 0x266c5c4);
    SYSTEM_INFO sys;
    GetSystemInfo(&sys);
    uintptr_t step = sys.dwAllocationGranularity;
    uint8_t *bridge = NULL;
    for (uintptr_t delta = step; !bridge && delta < 0x08000000; delta += step) {
        uintptr_t address = (uintptr_t)image + delta;
        bridge = VirtualAlloc((void *)address, 32, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    }
    if (!bridge)
        return false;
    write_bridge(bridge, (uintptr_t)translate_toon);
    write_bridge(bridge + 16, (uintptr_t)draw_toon);

    DWORD protection, call_protection, draw_protection;
    size_t call_bytes = (size_t)(second - first) + 5;
    if (!VirtualProtect(bridge, 32, PAGE_EXECUTE_READ, &protection) ||
        !VirtualProtect(first, call_bytes, PAGE_EXECUTE_READWRITE, &call_protection)) {
        VirtualFree(bridge, 0, MEM_RELEASE);
        return false;
    }
    if (!VirtualProtect(draw, 5, PAGE_EXECUTE_READWRITE, &draw_protection)) {
        VirtualProtect(first, call_bytes, call_protection, &protection);
        VirtualFree(bridge, 0, MEM_RELEASE);
        return false;
    }
    redirect_call(first, bridge);
    redirect_call(second, bridge);
    redirect_call(draw, bridge + 16);
    VirtualProtect(first, call_bytes, call_protection, &protection);
    VirtualProtect(draw, 5, draw_protection, &protection);
    FlushInstructionCache(GetCurrentProcess(), bridge, 32);
    FlushInstructionCache(GetCurrentProcess(), first, call_bytes);
    FlushInstructionCache(GetCurrentProcess(), draw, 5);
    return true;
}

#include "live.inc"

static int setting(const char *file, const char *name, int fallback, int low, int high) {
    char text[32];
    if (!GetPrivateProfileStringA("Toon", name, "", text, sizeof text, file))
        return fallback;
    char *end;
    errno = 0;
    long value = strtol(text, &end, 10);
    return !errno && end != text && !*end && value >= low && value <= high ? (int)value : fallback;
}

enum { RAMP_SAMPLES = 33 };

static bool load_ramp(const char *path, uint8_t samples[RAMP_SAMPLES][3]) {
    wchar_t filename[1400];
    if (!MultiByteToWideChar(CP_ACP, 0, path, -1, filename, ARRAYSIZE(filename)))
        return false;
    HRESULT init = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(init) && init != RPC_E_CHANGED_MODE)
        return false;
    IWICImagingFactory *factory = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICFormatConverter *converter = NULL;
    BYTE *row = NULL;
    UINT width, height;
    bool ok = false;
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                               &IID_IWICImagingFactory, (void **)&factory)) ||
        FAILED(IWICImagingFactory_CreateDecoderFromFilename(factory, filename, NULL, GENERIC_READ,
                                                           WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(IWICBitmapDecoder_GetFrame(decoder, 0, &frame)) ||
        FAILED(IWICBitmapFrameDecode_GetSize(frame, &width, &height)) ||
        width < 2 || width > 16384 || !height || height > 16384 ||
        FAILED(IWICImagingFactory_CreateFormatConverter(factory, &converter)) ||
        FAILED(IWICFormatConverter_Initialize(converter, (IWICBitmapSource *)frame,
             &GUID_WICPixelFormat24bppRGB, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom)))
        goto done;
    row = malloc(width * 3);
    WICRect rect = {0, (INT)(height / 2), (INT)width, 1};
    if (!row || FAILED(IWICFormatConverter_CopyPixels(converter, &rect, width * 3, width * 3, row)))
        goto done;
    for (unsigned i = 0; i < RAMP_SAMPLES; ++i) {
        unsigned numerator = i * (width - 1);
        unsigned lo = numerator / (RAMP_SAMPLES - 1);
        unsigned weight = numerator % (RAMP_SAMPLES - 1);
        unsigned hi = lo + (weight != 0);
        for (unsigned channel = 0; channel < 3; ++channel)
            samples[i][channel] = (uint8_t)((row[lo * 3 + channel] * (RAMP_SAMPLES - 1 - weight) +
                  row[hi * 3 + channel] * weight + (RAMP_SAMPLES - 1) / 2) / (RAMP_SAMPLES - 1));
    }
    ok = true;
done:
    free(row);
    if (converter) IWICFormatConverter_Release(converter);
    if (frame) IWICBitmapFrameDecode_Release(frame);
    if (decoder) IWICBitmapDecoder_Release(decoder);
    if (factory) IWICImagingFactory_Release(factory);
    if (SUCCEEDED(init)) CoUninitialize();
    return ok;
}

static bool configure(const char *directory) {
    char path[1400];
    if (snprintf(path, sizeof path, "%s/anime_toon.ini", directory) >= (int)sizeof path)
        return false;
    snprintf(settings_file, sizeof settings_file, "%s", path);
    for (unsigned i = 0; i < TOON_COUNT; ++i)
        values[i] = setting(path, controls[i].key, toon_defaults[i], controls[i].low, controls[i].high);
    size_t length = 0;
    diagnostics = setting(path, "Diagnostics", 0, 0, 1) != 0;
    char custom[260];
    DWORD name_length = GetPrivateProfileStringA("Toon", "RampFile", "ramp_neutral.png", custom, sizeof custom, path);
    if (name_length >= sizeof custom - 1) custom[0] = '\0';
    const char *palette[] = {"ramp_lilac.png", "ramp_sunset.png", custom};
    length += (size_t)snprintf(fragment_code + length, sizeof fragment_code - length,
                              "const vec3 animeRamp[%d] = vec3[%d](\n", 3 * RAMP_SAMPLES, 3 * RAMP_SAMPLES);
    for (unsigned p = 0; p < ARRAYSIZE(palette); ++p) {
        const char *name = palette[p];
        uint8_t ramp[RAMP_SAMPLES][3];
        memset(ramp, 255, sizeof ramp);
        if (*name && _stricmp(name, "Off")) {
            bool loaded = !strpbrk(name, "/\\:") &&
                snprintf(path, sizeof path, "%s/%s", directory, name) < (int)sizeof path &&
                load_ramp(path, ramp);
            host->log(loaded ? "[Anime Toon] Ramp loaded: %s (%d samples)\n"
                             : "[Anime Toon] Ramp unavailable: %s; using neutral colors (%d samples)\n",
                      name, RAMP_SAMPLES);
        }
        for (unsigned i = 0; i < RAMP_SAMPLES; ++i)
            length += (size_t)snprintf(fragment_code + length, sizeof fragment_code - length,
                        "vec3(%u.0,%u.0,%u.0)/255.0%s\n", (unsigned)ramp[i][0], (unsigned)ramp[i][1],
                        (unsigned)ramp[i][2], i + 1 == RAMP_SAMPLES && p + 1 == ARRAYSIZE(palette) ? ");" : ",");
    }

    if (snprintf(path, sizeof path, "%s/anime.frag.glsl", directory) >= (int)sizeof path)
        return false;
    FILE *shader = fopen(path, "rb");
    if (!shader)
        return false;
    size_t remaining = sizeof fragment_code - length - 1;
    size_t got = fread(fragment_code + length, 1, remaining, shader);
    bool ok = got > 0 && got < remaining && !ferror(shader);
    fclose(shader);
    fragment_code[length + got] = '\0';
    return ok;
}

__declspec(dllexport) bool mhgu_engine_module_entry(const MhguHost *api, MhguEngineModule *module) {
    host = api;
    if (!api->port_version || strcmp(api->port_version, "0.3.4") != 0) {
        api->log("[Anime Toon] This module requires MHGU Relink 0.3.4 (host: %s)\n",
                 api->port_version ? api->port_version : "unknown");
        return false;
    }
    HMODULE image = GetModuleHandleA(NULL);
    HMODULE crt = GetModuleHandleA("ucrtbase.dll");
    ListMods list_mods = (ListMods)(uintptr_t)GetProcAddress(image, "mods_installed");
    if (!list_mods || !crt)
        return false;
    ModEntry mods[256];
    int count = list_mods(mods, 256);
    bool enabled = false;
    for (int i = 0; i < count && i < 256; ++i)
        if (mods[i].on && !strcmp(mods[i].name, "Anime_Toon"))
            enabled = true;
    if (!enabled) {
        module->name = "Anime Toon (off)";
        return true;
    }
    original = (Translate)(uintptr_t)GetProcAddress(image, "maxwell_translate");
    host_alloc = (HostAlloc)(uintptr_t)GetProcAddress(crt, "malloc");
    host_free = (HostFree)(uintptr_t)GetProcAddress(crt, "free");
    PutEnv putenv = (PutEnv)(uintptr_t)GetProcAddress(crt, "_putenv_s");
    if (!original || !host_alloc || !host_free || !putenv || !configure(api->module_dir) ||
        !install_live_renderer(image)) {
        api->log("[Anime Toon] Renderer or shader configuration unavailable\n");
        return false;
    }
    putenv("MHGU_NO_PROGRAM_CACHE", "1");
    module->name = "Anime Toon";
    module->shutdown = save_live_settings;
    api->log("[Anime Toon] v5.4 Relink enabled with live Forge controls\n");
    return true;
}
