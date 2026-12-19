#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "toon_controls.h"
#include "legacy_ramps.h"

typedef struct { uint16_t major, minor, patch; char name[64]; } ForgeInfo;
typedef struct { uint32_t words[6]; } ForgeHook;
typedef int (*LoadMaterial)(uint32_t *, uintptr_t);
typedef void (*Recording)(uintptr_t);
typedef void (*PipelineState)(uintptr_t, const uint8_t *);
typedef void (*VertexFormat)(uintptr_t, unsigned, const uint32_t *);
typedef void (*VertexBuffer)(uintptr_t, unsigned, uint64_t, unsigned);
typedef void (*VertexBuffers)(uintptr_t, unsigned, unsigned, const uint64_t *);
typedef void (*Viewport)(uintptr_t, int, int, int, int);
typedef void (*RenderTargets)(uintptr_t, int, const uint32_t *, const uint32_t *, uintptr_t, uintptr_t);
typedef void (*Texture)(uintptr_t, int, int, uint64_t);
typedef void (*RegisterTexture)(uintptr_t, unsigned, uintptr_t, uintptr_t);
typedef void (*Uniform)(uintptr_t, int, int, uint64_t, unsigned);
typedef void (*Arrays)(uintptr_t, int, int, int);
typedef void (*Elements)(uintptr_t, int, int, int, uint64_t);
typedef void (*ElementsBase)(uintptr_t, int, int, int, uint64_t, int);
typedef void (*Present)(uintptr_t, uintptr_t, int);
typedef int (*SetShaders)(uintptr_t, int, const uint64_t *);
typedef int (*InitProgram)(uintptr_t, uintptr_t);
typedef void (*BindProgram)(uintptr_t, uintptr_t, unsigned);
extern uintptr_t forge_mem_getMainTextAddr(void);
extern ForgeHook forge_hook_create(void *, LoadMaterial, LoadMaterial *);
extern void forge_log_trace(const char *, ...);
extern unsigned igImFileOpen(const char *, const char *);
extern bool igImFileClose(unsigned);
extern uint64_t igImFileGetSize(unsigned);
extern uint64_t igImFileRead(void *, uint64_t, uint64_t, unsigned);
extern uint64_t igImFileWrite(const void *, uint64_t, uint64_t, unsigned);
extern bool igCollapsingHeader_TreeNodeFlags(const char *, int);
extern bool igSliderInt(const char *, int *, int, int, const char *, int);
extern bool igCheckbox(const char *, bool *);
struct ImVec2 { float x, y; };
extern bool igButton(const char *, struct ImVec2);
extern bool igCombo_Str(const char *, int *, const char *, int);
extern bool igColorEdit3(const char *, float *, int);
extern void igSameLine(float,float);
extern void igTextUnformatted(const char *, const char *);

static const struct { const char *label; int low, high; } controls[] = {
#define CONTROL(id,key,label,value,lo,hi) {label,lo,hi},
    TOON_CONTROLS(CONTROL)
#undef CONTROL
};

enum {
    REGISTER_SLOTS=32768, MATERIAL_CONSTANT=0x23823D1B, MRL_FLAT_ALPHA_BLEND=0xD3B1D18E,
    MRL_STRAIGHT_ALPHA_BLEND=0x23BAF188,
    MRL_TEXTURE=0x241F5DEB, MRL_ALBEDO=0xCD06F371, MRL_TRANSPARENCY=0x171DD572,
    ALPHA_FROM_ALBEDO=0x8E54A573, PLAYER_ALBEDO=1, PLAYER_CUTOUT=2,
    PLAYER_FLAT_BLEND=4, PALICO_ALBEDO=8, WEAPON_ALBEDO=16, TWO_SIDED_OWNERS=PLAYER_ALBEDO|WEAPON_ALBEDO,
    PROGRAMS=40, CONTROL_BYTES=0x740, VS_BYTES=0x4000, FS_BYTES=0x4800,
    TANGENT_INPUT=13, NORMAL_INPUT=15, OPTIONS_CBUF=10, OPTIONS_BIND=7,
    SCENE_CBUF=11, SCENE_BIND=8, AO_CBUF=12, AO_BIND=9,
    OPTION_WORDS=256, RAMP_SAMPLES=33, RAMP_WORD=64, SCENE_WORDS=192,
};

static uintptr_t main_text;
static LoadMaterial game_load_material;
static Recording game_begin;
static PipelineState game_blend,game_color,game_depth_state,game_polygon,game_channels;
static VertexFormat game_attrib, game_stream;
static VertexBuffer game_vertex;
static VertexBuffers game_vertices;
static Viewport game_viewport;
static RenderTargets game_targets;
static Texture game_texture;
static RegisterTexture game_register_texture,game_register_image;
static Uniform game_uniform;
static Arrays game_arrays;
static Present game_present;
static Elements game_elements;
static ElementsBase game_elements_base;
static BindProgram game_bind_program;
static volatile uint8_t player_texture[REGISTER_SLOTS];
static unsigned logged_material;
static int32_t settings[TOON_COUNT];
static unsigned ready, enabled_owners, outline_owners, silhouette_owners;
enum {
    MASK_MONSTER_OWNER=32, MASK_SMALL_MONSTER_OWNER=64,
    MODEL_OWNERS=PLAYER_ALBEDO|PALICO_ALBEDO|WEAPON_ALBEDO
};
static uint8_t mask_owner[REGISTER_SLOTS];
typedef struct {
    uint32_t magic, independent;
    int32_t values[3][TOON_COUNT], masks, response[3][3], polish[4];
    uint32_t initialized;
} Profiles;
static const int32_t defaults_mask[3][3]={{45,70,18},{125,45,5},{180,130,0}};
static Profiles profiles;
static int editing, mask_preview;
static unsigned active_masks, drawn_masks;
_Static_assert(sizeof(Profiles)==644,"Profiles layout must match the shipped sidecar");
static const char profiles_path[]="app:/nativeNX/anime_toon/profiles.bin";
static unsigned group_for(unsigned material)
{
    return (material&WEAPON_ALBEDO)?1:(material&PALICO_ALBEDO)?2:0;
}
static float owner_parameters[3][128][OPTION_WORDS] __attribute__((aligned(256)));
static float parameters[128][OPTION_WORDS] __attribute__((aligned(256)));
static unsigned parameter_slot;
static float custom_ramp[3][3];
static unsigned has_custom_ramp;
static const char settings_path[]="app:/nativeNX/anime_toon/settings.bin";
enum { TON6=0x364E4F54, TON7=0x374E4F54, TON8=0x384E4F54,
       AOC1=0x31434F41, AOC2=0x32434F41, AOC3=0x33434F41, AOC4=0x34434F41, AOC5=0x35434F41, AOC6=0x36434F41, AOC7=0x37434F41, AOC8=0x38434F41, AOC9=0x39434F41, AOCA=0x61434F41, AOCB=0x62434F41, AOCC=0x63434F41 };
static unsigned dirty_frames;
static int save_status;

static void register_normal_model(unsigned,const char *,const uint8_t *,unsigned);
#include "materials.inc"

typedef struct { uint64_t gpu; unsigned size; } UniformRange;
typedef struct {
    uintptr_t command, program, depth, color_target;
    uintptr_t texture_pool,color_view,depth_view;
    uint8_t color_mode[4];
    unsigned stages, colors, attrib_count, stream_count;
    unsigned width, height;
    bool blend, blend_add, depth_test, stencil, polygon_bound;
    uint8_t blend_source, blend_destination, color_mask, polygon[4];
    uint8_t channel_mode[4], depth_mode[8], blend_mode[8];
    unsigned atlas_slot[5], stride[16];
    uint32_t attrib[16];
    uint64_t texture_handle[5];
    UniformRange game_color[4], options, scene, ao, first_vertex, camera;
} State;
static State states[24];
static State *cached;
static State *state_for(uintptr_t command)
{
    if (cached && cached->command==command) return cached;
    for (unsigned i=0; i<24; i++)
        if (states[i].command==command) return cached=&states[i];
    for (unsigned i=0; i<24; i++) if (!states[i].command) {
        states[i].command=command;
        return cached=&states[i];
    }
    return 0;
}

static unsigned word_offset(unsigned instruction)
{
    return 17 + instruction + instruction/3;
}

static uint64_t hash_code(const void *data, unsigned size)
{
    const uint8_t *b=data;
    uint64_t h=UINT64_C(0xCBF29CE484222325);
    for(unsigned i=0;i<size;i++) h=(h ^ b[i])*UINT64_C(0x100000001B3);
    return h;
}

#define U64(x) UINT64_C(x)
#define MOV(d,a) (U64(0x5C98078000070000) | (d) | ((uint64_t)(a)<<20))
#define REG(op,d,a,b) ((op) | (d) | ((uint64_t)(a)<<8) | ((uint64_t)(b)<<20))
#define MUL(d,a,b) REG(U64(0x5C68000000070000),d,a,b)
#define ADD(d,a,b) REG(U64(0x5C58000000070000),d,a,b)
#define SUB(d,a,b) REG(U64(0x5C58200000070000),d,a,b)
#define FMA(d,a,b,c) (REG(U64(0x5980000000070000),d,a,b) | ((uint64_t)(c)<<39))
#define CB(op,d,a,bank,i) (REG(op,d,a,i) | ((uint64_t)(bank)<<34))
#define K(op,d,a,i) CB(op,d,a,OPTIONS_CBUF,i)
#define KMUL(d,a,i) K(U64(0x4C68000000070000),d,a,i)
#define KFMA(d,a,i,c) (K(U64(0x49A0000000070000),d,a,i) | ((uint64_t)(c)<<39))
#define LOAD(d,i) K(U64(0x4C98000000070000),d,0,i)
#define SCENE_LOAD(d,i) CB(U64(0x4C98000000070000),d,0,SCENE_CBUF,i)
#define SCENE_MUL(d,a,i) CB(U64(0x4C68000000070000),d,a,SCENE_CBUF,i)
#define SCENE_FMA(d,a,i,c) (CB(U64(0x49A0000000070000),d,a,SCENE_CBUF,i) | ((uint64_t)(c)<<39))
#define RSQ(d,a) (U64(0x5080000000570000) | (d) | ((uint64_t)(a)<<8))
#define RCP(d,a) (U64(0x5080000000470000) | (d) | ((uint64_t)(a)<<8))
#define LOG2(d,a) (U64(0x5080400000370000) | (d) | ((uint64_t)(a)<<8))
#define EXP2(d,a) (U64(0x5080000000270000) | (d) | ((uint64_t)(a)<<8))
#define ABS(d,a) (ADD(d,a,255) | U64(0x0000400000000000))
#define NEG(d,a) SUB(d,255,a)
#define NEG_FMA(d,a,b,c) (FMA(d,a,b,c) | U64(0x0001000000000000))
#define KADD(d,a,i) K(U64(0x4C58000000070000),d,a,i)
#define MAX(d,a,b) REG(U64(0x5C60078000070000),d,a,b)
#define SAT(d,a) (ADD(d,a,255) | U64(0x0004000000000000))
#define SAT_KFMA(d,a,i,c) (KFMA(d,a,i,c) | U64(0x0004000000000000))
#define CMP(op,p,a,b) (REG(U64(0x5BB0038000070007),0,a,b)|((uint64_t)(op)<<48)|((p)<<3))
#define PRED(op,p) (((op)&~U64(0x0000000000070000)) | ((uint64_t)(p)<<16))
#define F32_BITS(value) ((union { float f; uint32_t u; }){.f=(value)}.u)
#define IMUL(d,a,v) (U64(0x1E00000000070000)|(d)|((uint64_t)(a)<<8)|((uint64_t)F32_BITS(v)<<20))
#define IADD(d,a,v) (U64(0x0800000000070000)|(d)|((uint64_t)(a)<<8)|((uint64_t)F32_BITS(v)<<20))
#define F2I(d,b) REG(U64(0x5CB0018000070A00),d,0,b)
#define I2F(d,b) REG(U64(0x5CB8000000070A00),d,0,b)
#define SHL4(d,a) REG(U64(0x3848000000070000),d,a,4)
#define SHL5(d,a) REG(U64(0x3848000000070000),d,a,5)
#define DYN_LOAD(d,a,bank,word) (U64(0xEF94000000070000)|(d)|((uint64_t)(a)<<8)| \
                                ((uint64_t)(word)*4<<20)|((uint64_t)(bank)<<36))
#define RAMP_LOAD(d,a,i) DYN_LOAD(d,a,OPTIONS_CBUF,RAMP_WORD+(i))
#define SCENE_ROW_LOAD(d,a,i) DYN_LOAD(d,a,SCENE_CBUF,SC_ROWS+(i))
#define AST(r, byte) (U64(0xEFF07F800007FF00) | ((uint64_t)(byte)<<20) | (r))
#define ALD(r, byte) (U64(0xEFD87F800007FF00) | ((uint64_t)(byte)<<20) | (r))
// Screen-correct interpolation yields the varying itself, without multiplying by 1/w.
#define IPA(r, byte) (U64(0xE0C3FF800FF7FF00) | ((uint64_t)(byte)<<28) | (r))
#define EXIT U64(0xE30000000007000F)
#define BRANCH U64(0xE2400FFFFF07000F)
#define NOP U64(0x50B0000000070F00)
#define SCHEDULE U64(0x001F8000FC0007E0)

typedef enum { WORLD_FLAT, SAVE_PREVIEW_FLAT, FLAT_VARIANTS } FlatVariant;

typedef struct {
    uintptr_t original, program, ao_program, mapped_program[2], material_program[2][2];
    uint8_t material_object[2][2][192] __attribute__((aligned(16)));
    uint8_t object[192] __attribute__((aligned(16)));
    uint8_t ao_object[192] __attribute__((aligned(16)));
    uint64_t vs[VS_BYTES/8] __attribute__((aligned(256)));
    uint32_t vs_ctl[CONTROL_BYTES/4];
} Program;
typedef struct {
    uint8_t object[2][192] __attribute__((aligned(16)));
    uint64_t vs[VS_BYTES/8] __attribute__((aligned(256)));
    uint32_t control[CONTROL_BYTES/4];
} MappedVertex;
static MappedVertex mapped_vertices[FLAT_VARIANTS][PROGRAMS];
static Program programs[FLAT_VARIANTS][PROGRAMS];
static unsigned program_count[FLAT_VARIANTS];
typedef struct {
    uint64_t code[FS_BYTES/8] __attribute__((aligned(256)));
    uint32_t control[CONTROL_BYTES/4];
} Fragment;
static Fragment fragments[FLAT_VARIANTS], ao_fragments[FLAT_VARIANTS];
static Fragment normal_fragments[FLAT_VARIANTS][2], material_fragments[FLAT_VARIANTS][2][2];
enum { PREVIEW_BLEND_LAYOUT=2 };
static const struct { uint64_t signature; unsigned size, atlas; } blend_layouts[]={
    {U64(0x6D4C3C10BCCEDEF4), 512, 0},
    {U64(0xE6B554E5C0F46920),1536, 1},
    {U64(0x03222BBF87DABA22), 512, 0}, // save preview
};
static Fragment blend_fragments[sizeof(blend_layouts)/sizeof(*blend_layouts)];
static Fragment shadow_blend_fragments[PREVIEW_BLEND_LAYOUT];
static MappedVertex blend_vertices[PROGRAMS];
static float blend_sun[128][64] __attribute__((aligned(256)));
static struct {
    uintptr_t original, receiver;
    unsigned layout;
    uint8_t object[192] __attribute__((aligned(16)));
} blend_programs[PROGRAMS];
static unsigned blend_program_count;

static void copy_bytes(void *out, const void *in, unsigned count)
{
    uint8_t *to=out;
    const uint8_t *from=in;
    for (unsigned i=0;i<count;i++) to[i]=from[i];
}

static void emit(uint64_t *out,unsigned *index, uint64_t value)
{
    unsigned at=word_offset(*index);
    if (*index%3==0) out[at-1]=SCHEDULE;
    out[at]=value;
    ++*index;
}

static void dot3(uint64_t *out,unsigned *n,unsigned dest,unsigned a,unsigned b)
{
    emit(out,n,MUL(dest,a,b));
    emit(out,n,FMA(dest,a+1,b+1,dest));
    emit(out,n,FMA(dest,a+2,b+2,dest));
}

static void cross3(uint64_t *out,unsigned *n,unsigned dest,unsigned a,unsigned b)
{
    for(unsigned i=0;i<3;i++){
        unsigned j=(i+1)%3, k=(i+2)%3;
        emit(out,n,MUL(dest+i,a+j,b+k));
        emit(out,n,NEG_FMA(dest+i,a+k,b+j,dest+i));
    }
}

static int finish_shader(uint64_t *out, uint32_t *control, unsigned limit, unsigned n,
                         const uint64_t *stock, const uint32_t *original, unsigned size)
{
    unsigned old=original[0x700/4], bytes=original[0x6FC/4];
    if (old>size || bytes>size-old || old<0x80) return 0;
    emit(out,&n,EXIT);
    emit(out,&n,BRANCH);
    while(n%3) emit(out,&n,NOP);
    unsigned next=(word_offset(n)*8+255)&~255u;
    if (next+bytes>limit) return 0;
    copy_bytes((uint8_t *)out+next,(const uint8_t *)stock+old,bytes);
    copy_bytes(control,original,0x704);
    control[0x700/4]=next;
    return 1;
}

static int shader_bytes(const uint32_t *shader)
{
    if(!shader || shader[0]!=main_text+0x1837710 || !shader[22] || !shader[24] || !shader[27])
        return 0;
    const uint32_t *code=(const void *)(uintptr_t)shader[22];
    const uint32_t *wrap=(const void *)(uintptr_t)shader[27];
    return code[0]==0x12345678 && wrap[6]>=256 && wrap[6]<=0x10000 ? (int)wrap[6] : 0;
}

static FlatVariant flat_fragment(const uint32_t *shader, unsigned size)
{
    if(size!=0x300) return FLAT_VARIANTS;
    const void *data=(const void *)(uintptr_t)shader[22];
    switch(hash_code(data,size)){
    case U64(0x96F18A048B1BCADB): return WORLD_FLAT;
    case U64(0xB2ECD7DD466451E9): return SAVE_PREVIEW_FLAT;
    default: return FLAT_VARIANTS;
    }
}

static void offset_view_sample(uint64_t *out,unsigned *n,const uint64_t *code,
                               unsigned last,unsigned delta,unsigned sample)
{
    for(unsigned i=0;i<last;i++){
        uint64_t w=code[word_offset(i)];
        unsigned op=w>>52, a=(w>>20)&1023, r=w&255;
        if(op==0xEFF){
            if(a==0x70 || a==0x74 || a==0x7c){
                unsigned comp=(a-0x70)/4;
                emit(out,n,SUB(sample+(comp==3?2:comp),r,200+comp));
            }
            continue;
        }
        emit(out,n,w);
        if(op==0xEFD && a>=0x80 && a<=0x88)
            emit(out,n,ADD(r,r,delta+(a-0x80)/4));
    }
}

static int create_vertex(uint64_t *out, uint32_t *control,const uint32_t *shader, unsigned size,bool mapped)
{
    const uint64_t *code=(const void *)(uintptr_t)shader[22];
    const uint32_t *ctl=(const void *)(uintptr_t)shader[24];
    unsigned end=ctl[0x700/4], n=0, last=0, loads=0, stores=0;
    if (end<0xA0 || end>size || end>0x1000) return 0;
    for (;word_offset(last)*8<end;last++) {
        uint64_t w=code[word_offset(last)];
        if (w==EXIT) break;
        unsigned op=w>>52, a=(w>>20)&1023;
        // Replay only linear stock vertex programs with scalar position inputs.
        if ((op>=0xE20 && op<=0xE3F) || (op==0xF0F && ((w>>48)&15)==8)) return 0;
        if ((op==0xEFD || op==0xEFF) && a>=(mapped?0x150u:0x160u) && a<0x180) return 0;
        if (op==0xEFD && a>=0x80 && a<=0x88) {
            if (((w>>47)&3) || ((w>>16)&15)!=7) return 0;
            loads|=1u<<((a-0x80)/4);
        }
        if (op==0xEFF && a>=0x70 && a<0x80) {
            if (((w>>47)&3) || ((w>>16)&15)!=7) return 0;
            stores|=1u<<((a-0x70)/4);
        }
    }
    if (loads!=7 || stores!=15 || word_offset(last)*8>=end || !last) return 0;
    if(word_offset((mapped?4:3)*last+(mapped?126:90))*8+256>VS_BYTES) return 0;
    copy_bytes(out,code,128);
    // R200+ are outside the validated stock programs' register footprint.
#define V(w) emit(out,&n,(w))
    for (unsigned i=0;i<last;i++) {
        uint64_t w=code[word_offset(i)];
        unsigned op=w>>52, a=(w>>20)&1023;
        if (op==0xEFF && a>=0x70 && a<0x80)
            V(MOV(200+(a-0x70)/4,(unsigned)(w&255)));
        V(w);
    }
    // v5 uses the cross product of two skinned tangent samples. This is the
    // inverse-transpose normal transform even when bone scales are unequal.
    for(unsigned i=0;i<3;i++) V(ALD(204+i,0x170+4*i));
    dot3(out,&n,207,204,204);
    V(IADD(208,255,1e-12f)); V(MAX(209,207,208)); V(RSQ(209,209));
    for(unsigned i=0;i<3;i++) V(MUL(204+i,204+i,209));
    V(ABS(209,206)); V(IADD(210,255,0.9f)); V(CMP(4,0,209,210));
    V(NEG(211,205)); V(MOV(212,204)); V(MOV(213,255));
    V(PRED(MOV(211,206),0)); V(PRED(MOV(212,255),0)); V(PRED(NEG(213,204),0));
    dot3(out,&n,209,211,211);
    V(MAX(209,209,208)); V(RSQ(209,209));
    for(unsigned i=0;i<3;i++) V(MUL(211+i,211+i,209));
    cross3(out,&n,214,204,211);
    for(unsigned i=211;i<=216;i++) V(IMUL(i,i,0.03125f));
    offset_view_sample(out,&n,code,last,211,217);
    offset_view_sample(out,&n,code,last,214,220);
    if(mapped){
        for(unsigned i=0;i<3;i++){
            V(ALD(235+i,0x150+4*i)); V(IMUL(235+i,235+i,0.03125f));
        }
        offset_view_sample(out,&n,code,last,235,238);
        V(ALD(241,0x15C)); V(AST(241,0x15C));
    }

    // Remove the camera's focal stretch, as in v5's animeView().
    for(unsigned c=0;c<2;c++){
        for(unsigned i=0;i<3;i++) V(CB(U64(0x4C98000000070000),230+i,0,4,4*i+c));
        dot3(out,&n,233,230,230);
        V(MAX(233,233,208)); V(RSQ(233,233));
        V(MUL(217+c,217+c,233)); V(MUL(220+c,220+c,233));
        if(mapped) {V(MUL(238+c,238+c,233)); V(AST(238+c,0x150+4*c));}
        V(MUL(234,200+c,233)); V(AST(234,0x160+4*c));
    }
    V(AST(203,0x168));
    if(mapped) V(AST(240,0x158));
    cross3(out,&n,224,217,220);
    dot3(out,&n,233,224,224);
    V(IADD(234,255,1e-16f)); V(CMP(1,0,233,234));
    V(MAX(233,233,234)); V(RSQ(233,233));
    V(IADD(234,255,0.55f)); V(CMP(1,1,207,234));
    V(IADD(234,255,1.5f)); V(CMP(4,2,207,234));
    for(unsigned i=0;i<3;i++){
        V(MUL(224+i,224+i,233));
        V(PRED(MOV(224+i,255),0)); V(PRED(MOV(224+i,255),1)); V(PRED(MOV(224+i,255),2));
        V(AST(224+i,0x170+4*i));
    }
#undef V
    return finish_shader(out,control,VS_BYTES,n,code,ctl,size);
}

#include "features.inc"
#include "legacy_lighting.inc"
#include "two_sided.inc"
#include "ambient_occlusion.inc"
static void composite_silhouette(const State *,int,int,int);
static void update_silhouette_frame(void);
#include "scene_color.inc"
#include "silhouette.inc"
#include "normal_maps.inc"

typedef enum { TOON_LIGHT, TOON_LIGHT_AO, GRADE_ONLY, BLEND_WORLD, BLEND_SUN, TOON_NORMAL, TOON_NORMAL_AO, MATERIAL_LIGHT, MATERIAL_LIGHT_AO, MATERIAL_NORMAL, MATERIAL_NORMAL_AO } FragmentEffect;

static int create_fragment(Fragment *fragment,const uint32_t *shader,unsigned size,FragmentEffect effect)
{
    uint64_t *out=fragment->code;
    const uint64_t *orig=(const void *)(uintptr_t)shader[22];
    const uint32_t *ctl=(const void *)(uintptr_t)shader[24];
    unsigned cutoff=ctl[0x700/4], n=0;
    if(cutoff<=word_offset(0)*8 || cutoff>size || cutoff>FS_BYTES/2) return 0;
    bool material=effect>=MATERIAL_LIGHT;
    bool normal=effect==TOON_NORMAL || effect==TOON_NORMAL_AO || effect>=MATERIAL_NORMAL;
    bool sampled=false;
    copy_bytes(out,orig,128);
    unsigned i=0;
    while (word_offset(i)*8<cutoff) {
        uint64_t w=orig[word_offset(i++)];
        if (w==EXIT) break;
        // The matched quest blend multiplies the screen-space shadow of
        // the opaque background by CB9[56]. A direct atlas receiver already
        // accounts for the light at its own depth, including without Render Fix.
        if(effect==BLEND_SUN && size==1536 && i==80 && w==U64(0x4C68102403870404))
            w=MOV(4,255);
        if((normal || material) && (w&U64(0xF600000000000000))==U64(0xD000000000000000) &&
           ((w>>36)&8191)==8 && ((w>>53)&15)==1){
            emit(out,&n,MOV(74,(unsigned)(w>>8)&255));
            emit(out,&n,MOV(75,(unsigned)(w>>20)&255));
            sampled=true;
        }
        emit(out,&n,w);
    }
    if(orig[word_offset(i-1)]!=EXIT || ((normal || material) && !sampled)) return 0;
    if(effect==GRADE_ONLY) grade_character(out,&n);
    else if(effect==BLEND_WORLD || effect==BLEND_SUN) shade_translucent(out,&n,effect==BLEND_SUN);
    else shade_fragment(out,&n,effect==TOON_LIGHT_AO || effect==TOON_NORMAL_AO || effect==MATERIAL_LIGHT_AO || effect==MATERIAL_NORMAL_AO,normal,material);
    return finish_shader(out,fragment->control,FS_BYTES,n,orig,ctl,size);
}

static void prepare_blend_program(InitProgram init,SetShaders set,uintptr_t device,
                                  const uint32_t *vertex,const uint32_t *fragment,unsigned size,
                                  uintptr_t original)
{
    if(blend_program_count==PROGRAMS || (size!=512 && size!=1536)) return;
    uint64_t signature=hash_code((const void *)(uintptr_t)fragment[22],size);
    unsigned layout=0;
    while(layout<sizeof(blend_layouts)/sizeof(*blend_layouts) &&
          (blend_layouts[layout].size!=size || blend_layouts[layout].signature!=signature)) layout++;
    if(layout==sizeof(blend_layouts)/sizeof(*blend_layouts) || !shader_bytes(vertex))
        return;
    Fragment *replacement=&blend_fragments[layout];
    if(!replacement->control[0x700/4] && !create_fragment(replacement,fragment,size,
            layout==PREVIEW_BLEND_LAYOUT?GRADE_ONLY:BLEND_WORLD))
        return;
    uint64_t stages[]={vertex[22],vertex[24],(uintptr_t)replacement->code,(uintptr_t)replacement->control};
    unsigned slot=blend_program_count;
    uintptr_t program=(uintptr_t)blend_programs[slot].object;
    if(init(program,device) && set(program,2,stages)){
        blend_programs[slot].original=original;
        blend_programs[slot].layout=layout;
        blend_program_count++;
        if(layout==PREVIEW_BLEND_LAYOUT) return;
        Fragment *lit=&shadow_blend_fragments[layout];
        MappedVertex *v=&blend_vertices[slot];
        if(!create_vertex(v->vs,v->control,vertex,shader_bytes(vertex),false) ||
           (!lit->control[0x700/4] && !create_fragment(lit,fragment,size,BLEND_SUN))) return;
        uint64_t receiver[]={ (uintptr_t)v->vs,(uintptr_t)v->control,(uintptr_t)lit->code,(uintptr_t)lit->control };
        uintptr_t object=(uintptr_t)v->object[0];
        if(init(object,device) && set(object,2,receiver)) blend_programs[slot].receiver=object;
    }
}

static void prepare_programs(InitProgram init,SetShaders set)
{
    const uint32_t *manager=*(const uint32_t **)(main_text+0x2126AFC);
    const uint32_t *graphics=*(const uint32_t **)(main_text+0x2126998);
    if(!manager || !graphics || !graphics[36]) return;
    const uint32_t *package=(const void *)(uintptr_t)manager[274748/4];
    if(!package || package[25]!=0x004B5053 || !package[36]) return;
    unsigned count=package[27]>>16;
    if(!count || count>16384 || package[35]<44+(4106+count*18)*4) return;
    const uint32_t *pair=(const uint32_t *)(uintptr_t)package[36]+4106;
    mask_shader_pairs=pair; mask_shader_pair_count=count;
    unsigned candidates=0, rejected=0, ambient_programs[FLAT_VARIANTS]={0}, mapped_count[FLAT_VARIANTS]={0};
    for(unsigned i=0;i<count;i++,pair+=18){
        const uint32_t *vertex=(const void *)(uintptr_t)pair[8];
        const uint32_t *fragment=(const void *)(uintptr_t)pair[9];
        const uint32_t *original=(const void *)(uintptr_t)pair[14];
        if(!original || original[50]!=3 || !fragment) continue;
        register_scene_program((uintptr_t)(original+2),fragment);
        int size=shader_bytes(fragment);
        if(!size) continue;
        prepare_air(init,set,graphics[36],vertex,fragment,size,(uintptr_t)(original+2));
        prepare_silhouette_program(init,set,graphics[36],vertex,fragment,size,(uintptr_t)(original+2));
        register_depth_copy((uintptr_t)(original+2),fragment,(unsigned)size);
        FlatVariant kind=flat_fragment(fragment,(unsigned)size);
        if(kind==FLAT_VARIANTS){
            prepare_blend_program(init,set,graphics[36],vertex,fragment,(unsigned)size,(uintptr_t)(original+2));
            continue;
        }
        candidates++;
        unsigned used=program_count[kind];
        if(used==PROGRAMS) continue;
        int vs_size=shader_bytes(vertex);
        Program *entry=&programs[kind][used];
        if(!vs_size || !create_vertex(entry->vs,entry->vs_ctl,vertex,(unsigned)vs_size,false)) {rejected++;continue;}
        Fragment *replacement=&fragments[kind];
        if(!replacement->control[0x700/4] && !create_fragment(replacement,fragment,(unsigned)size,TOON_LIGHT)) continue;
        uint64_t stages[4]={(uintptr_t)entry->vs,(uintptr_t)entry->vs_ctl,
                           (uintptr_t)replacement->code,(uintptr_t)replacement->control};
        entry->program=(uintptr_t)entry->object;
        if(init(entry->program,graphics[36]) && set(entry->program,2,stages)){
            entry->original=(uintptr_t)(original+2);
            program_count[kind]++;
            Fragment *ao_fragment=&ao_fragments[kind];
            if(ao_fragment->control[0x700/4] || create_fragment(ao_fragment,fragment,(unsigned)size,TOON_LIGHT_AO)){
                stages[2]=(uintptr_t)ao_fragment->code;
                stages[3]=(uintptr_t)ao_fragment->control;
                uintptr_t ao_program=(uintptr_t)entry->ao_object;
                if(init(ao_program,graphics[36]) && set(ao_program,2,stages)){
                    entry->ao_program=ao_program;
                    ambient_programs[kind]++;
                }
            }
            MappedVertex *mapped=&mapped_vertices[kind][used];
            for(unsigned ao=0;ao<2;ao++){
                Fragment *fs=&material_fragments[kind][0][ao];
                if(!fs->control[0x700/4] &&
                   !create_fragment(fs,fragment,(unsigned)size,ao?MATERIAL_LIGHT_AO:MATERIAL_LIGHT)) continue;
                stages[2]=(uintptr_t)fs->code;
                stages[3]=(uintptr_t)fs->control;
                uintptr_t id=(uintptr_t)entry->material_object[0][ao];
                if(init(id,graphics[36]) && set(id,2,stages)) entry->material_program[0][ao]=id;
            }
            if(!create_vertex(mapped->vs,mapped->control,vertex,(unsigned)vs_size,true)) continue;
            stages[0]=(uintptr_t)mapped->vs;
            stages[1]=(uintptr_t)mapped->control;
            for(unsigned ao=0;ao<2;ao++){
                Fragment *fs=&normal_fragments[kind][ao];
                if(!fs->control[0x700/4] &&
                   !create_fragment(fs,fragment,(unsigned)size,ao?TOON_NORMAL_AO:TOON_NORMAL)) continue;
                stages[2]=(uintptr_t)fs->code;
                stages[3]=(uintptr_t)fs->control;
                uintptr_t object=(uintptr_t)mapped->object[ao];
                if(init(object,graphics[36]) && set(object,2,stages)){
                    entry->mapped_program[ao]=object;
                    if(!ao) mapped_count[kind]++;
                }
                fs=&material_fragments[kind][1][ao];
                if(!fs->control[0x700/4] &&
                   !create_fragment(fs,fragment,(unsigned)size,ao?MATERIAL_NORMAL_AO:MATERIAL_NORMAL)) continue;
                stages[2]=(uintptr_t)fs->code;
                stages[3]=(uintptr_t)fs->control;
                object=(uintptr_t)entry->material_object[1][ao];
                if(init(object,graphics[36]) && set(object,2,stages)) entry->material_program[1][ao]=object;
            }
        }
    }
    forge_log_trace("[Anime Toon] Prepared %u world and %u save-preview shaders, %u scene passes (%u unmatched of %u flat layouts)",
                    program_count[WORLD_FLAT],program_count[SAVE_PREVIEW_FLAT],scene_program_count,rejected,candidates);
    forge_log_trace("[Anime Toon] Prepared %u world AO, %u save-preview AO and %u translucent grade shaders",
                    ambient_programs[WORLD_FLAT],ambient_programs[SAVE_PREVIEW_FLAT],blend_program_count);
    forge_log_trace("[Anime Toon] Prepared %u world and %u preview normal-map shaders",
                    mapped_count[WORLD_FLAT],mapped_count[SAVE_PREVIEW_FLAT]);
}

static void begin(uintptr_t command)
{
    State *s=state_for(command);
    if(s){ for(unsigned i=0;i<sizeof(*s);i++) ((uint8_t*)s)[i]=0; s->command=command; }
    game_begin(command);
}

static void bind_program(uintptr_t command,uintptr_t program,unsigned stages)
{
    State *s=state_for(command);
    if(s){s->program=program;s->stages=stages;}
    game_bind_program(command,program,stages);
}

static void attrib(uintptr_t command,unsigned count,const uint32_t *values)
{
    State *s=state_for(command);
    if(s){
        s->attrib_count=count;
        for(unsigned i=0;i<16;i++) s->attrib[i]=i<count?values[i]:0;
    }
    game_attrib(command,count,values);
}

static void stream(uintptr_t command,unsigned count,const uint32_t *values)
{
    State *s=state_for(command);
    if(s){
        s->stream_count=count;
        for(unsigned i=0;i<16;i++) s->stride[i]=i<count?values[i*2]:0;
    }
    game_stream(command,count,values);
}

static void targets(uintptr_t command,int count,const uint32_t *colors,const uint32_t *views,
                    uintptr_t depth,uintptr_t view)
{
    State *s=state_for(command);
    if(s){s->color_view=count==1 && views?views[0]:0;s->depth_view=view;s->colors=count;s->depth=depth;s->color_target=count==1 && colors?colors[0]:0;}
    game_targets(command,count,colors,views,depth,view);
}

static void bind_texture(uintptr_t command,int stage,int index,uint64_t handle)
{
    State *s=state_for(command);
    if(s && stage==1 && index>=0 && index<5){
        s->atlas_slot[index]=(uint32_t)handle & 0xFFFFF;
        s->texture_handle[index]=handle;
    }
    game_texture(command,stage,index,handle);
}

static void reg_texture(uintptr_t pool,unsigned index,uintptr_t tex,uintptr_t view)
{
    if(index<REGISTER_SLOTS) {player_texture[index]=0;mask_owner[index]=0;}
    if(!normal_game_pool && (uintptr_t)__builtin_return_address(0)==main_text+TEXTURE_REGISTER_RETURN)
        normal_game_pool=pool;
    clear_normal_model(index);
    game_register_texture(pool,index,tex,view);
}
static void reg_image(uintptr_t pool,unsigned index,uintptr_t tex,uintptr_t view)
{
    if(index<REGISTER_SLOTS) {player_texture[index]=0;mask_owner[index]=0;}
    clear_normal_model(index);
    game_register_image(pool,index,tex,view);
}

static void uniform(uintptr_t command,int stage,int index,uint64_t addr,unsigned size)
{
    State *s=state_for(command);
    if(s && stage==0 && index==1) s->camera=(UniformRange){addr,size};
    if(s && stage==1){
        UniformRange range={addr,size};
        if((index==7 || index==9) && size==80) observe_fog(range);
        if(index>=0 && index<4) s->game_color[index]=range;
        if(index==OPTIONS_BIND) s->options=range;
        if(index==SCENE_BIND) s->scene=range;
        if(index==AO_BIND) s->ao=range;
    }
    game_uniform(command,stage,index,addr,size);
}

static uint32_t packed_normal(const State *s)
{
    uint32_t normal=s->attrib[1], position=s->attrib[0];
    unsigned stream_id=(normal>>8)&31, offset=normal>>13;
    unsigned format=normal&255;
    if ((format==0x26 || format==0x28) && stream_id<16 && stream_id<s->stream_count &&
        offset+4<=s->stride[stream_id]) return (normal&~255u)|0x26u;
    stream_id=(position>>8)&31;
    offset=position>>13;
    if (!(normal&255) && (position&255)==0x2B && stream_id<16 && stream_id<s->stream_count &&
        offset+20<=s->stride[stream_id]) return ((offset+8)<<13)|(stream_id<<8)|0x26u;
    return 0;
}

static void draw_elements(uintptr_t command,const DrawGeometry *draw,bool with_base)
{
    if(with_base)
        game_elements_base(command,draw->mode,draw->type,draw->count,draw->indices,draw->base);
    else
        game_elements(command,draw->mode,draw->type,draw->count,draw->indices);
}

static FlatVariant begin_toon(State *s,const DrawGeometry *draw,bool with_base,bool *ambient_occlusion,unsigned *mapped)
{
    if(!s || draw->count<12 || s->colors!=1 || !s->depth ||
       s->stages!=3 || !s->attrib_count || s->attrib_count>16 || (s->attrib[NORMAL_INPUT]&255)) return FLAT_VARIANTS;
    unsigned slot=s->atlas_slot[0];
    if(!slot || slot>=REGISTER_SLOTS) return FLAT_VARIANTS;
    unsigned owner=player_texture[slot] & __atomic_load_n(&enabled_owners,__ATOMIC_ACQUIRE);
    if(!owner) return FLAT_VARIANTS;
    FlatVariant kind=WORLD_FLAT;
    const Program *replacement=0;
    for(unsigned i=0;i<program_count[WORLD_FLAT];i++)
        if(programs[WORLD_FLAT][i].original==s->program){replacement=&programs[WORLD_FLAT][i]; break;}
    if(!replacement && (owner&TWO_SIDED_OWNERS) && !active_scene()){
        kind=SAVE_PREVIEW_FLAT;
        for(unsigned i=0;i<program_count[kind];i++)
            if(programs[kind][i].original==s->program){replacement=&programs[kind][i]; break;}
    }
    uint32_t normal=replacement?packed_normal(s):0;
    if(!normal) return FLAT_VARIANTS;
    unsigned slot_index=__atomic_load_n(&parameter_slot,__ATOMIC_ACQUIRE);
    const float *options=owner_parameters[group_for(owner)][slot_index];
    if(kind==WORLD_FLAT) remember_world_depth(s);
    uint64_t depth_handle=replacement->ao_program?ambient_depth_handle(s,options,kind):0;
    if(options[SO_ONLY] && (!depth_handle || kind!=WORLD_FLAT || !match_sun(s)))return FLAT_VARIANTS;
    // The render fix attaches exposure to the original flat material. In
    // shadow-only mode let it draw normally, then modulate visible pixels.
    bool standalone=options[SO_ONLY]!=0;
    if(standalone){
        if(!s->blend_mode[5] || !s->color_mode[1] || s->stencil) return FLAT_VARIANTS;
        draw_elements(s->command,draw,with_base);
        uint8_t color[4],depth[8];
        copy_bytes(color,s->color_mode,4); color[0]|=1;
        copy_bytes(depth,s->depth_mode,8); depth[1]=0; depth[2]=DEPTH_EQUAL;
        const uint8_t multiply[8]={0,9,1,1,2,1,1,0};
        game_color(s->command,color); game_blend(s->command,multiply); game_depth_state(s->command,depth);
    }
    uintptr_t mapped_shader=replacement->mapped_program[depth_handle!=0];
    uint32_t tangent=0;
    unsigned map_id=0;
    if(!options[SO_ONLY] && mapped_shader && !s->blend && (owner&PLAYER_ALBEDO) && options[SO_NORMAL_STRENGTH]>0.f){
        tangent=packed_tangent(s,normal);
        if(tangent) map_id=mapped_texture(s,slot,false);
    }
    uintptr_t mask_shader=replacement->material_program[map_id!=0][depth_handle!=0];
    unsigned mask_id=!options[SO_ONLY] && mask_shader && !s->blend && options[SO_MASK_ENABLED]>0.f?mapped_texture(s,slot,true):0;
    if(depth_handle && kind==SAVE_PREVIEW_FLAT){
        // Populate the preview's own depth before sampling it. The original
        // draw preserves UVs, alpha rejection and culling on this pass.
        uint8_t no_color[4]={0};
        game_channels(s->command,no_color);
        draw_elements(s->command,draw,with_base);
        game_channels(s->command,s->channel_mode);
        uint8_t read_only[sizeof(s->depth_mode)];
        copy_bytes(read_only,s->depth_mode,sizeof(read_only));
        read_only[1]=0;
        game_depth_state(s->command,read_only);
    }
    uint32_t attrs[16];
    for(unsigned i=0;i<16;i++) attrs[i]=s->attrib[i];
    attrs[NORMAL_INPUT]=normal;
    if(map_id) attrs[TANGENT_INPUT]=tangent;
    game_attrib(s->command,16,attrs);
    *ambient_occlusion=depth_handle!=0;
    if(depth_handle) bind_ambient_occlusion(s,depth_handle,kind,owner,options);
    *mapped=(map_id?1:0)|(mask_id?2:0)|(standalone?4:0);
    if(mask_id){
        drawn_masks|=owner;
        game_texture(s->command,1,MATERIAL_TEXTURE,(s->texture_handle[0]&~(uint64_t)TEXTURE_ID_MASK)|mask_id);
        static unsigned reported[FLAT_VARIANTS];
        if(!(reported[kind]&owner)){
            reported[kind]|=owner;
            forge_log_trace("[Anime Toon] Material mask applied to %s %s (normal=%u AO=%u)",
                            kind==SAVE_PREVIEW_FLAT?"preview":"world",owner_name(owner),!!map_id,!!depth_handle);
        }
    }
    if(map_id){
        game_texture(s->command,1,NORMAL_TEXTURE,(s->texture_handle[0]&~(uint64_t)TEXTURE_ID_MASK)|map_id);
        static unsigned logged;
        if(!(logged&(1u<<kind))){
            logged|=1u<<kind;
            forge_log_trace("[Anime Toon] Applied normal map to %s hunter",kind==SAVE_PREVIEW_FLAT?"save-preview":"world");
        }
    }
    game_bind_program(s->command,mask_id?mask_shader:map_id?mapped_shader:depth_handle?replacement->ao_program:replacement->program,3);
    game_uniform(s->command,1,OPTIONS_BIND,(uintptr_t)options,sizeof(parameters[0]));
    // The save preview renders onto the finished menu image, after scene compositing.
    const float *scene=kind==SAVE_PREVIEW_FLAT?scene_neutral:scene_parameters();
    game_uniform(s->command,1,SCENE_BIND,(uintptr_t)scene,sizeof(scene_buffers[0]));
    static unsigned logged_owners[FLAT_VARIANTS];
    if(kind==WORLD_FLAT) logged_owners[SAVE_PREVIEW_FLAT]=0;
    if(owner&~logged_owners[kind]){
        logged_owners[kind]|=owner;
        forge_log_trace(options[SO_ONLY]?"[Anime Toon] Independent sun shadow on %s%s (%d indices)":
                        "[Anime Toon] Applied camera light to %s%s (%d indices)",
                        kind==SAVE_PREVIEW_FLAT?"save selection ":"",owner_name(owner),draw->count);
    }
    static bool logged_scene;
    if(!standalone && scene[SC_ACTIVE] && !logged_scene){
        logged_scene=true;
        forge_log_trace("[Anime Toon] Applied integrated exposure compensation to a character draw");
    }
    return kind;
}

static void end_toon(State *s,FlatVariant kind,bool ambient_occlusion,unsigned mapped)
{
    if(kind==FLAT_VARIANTS) return;
    game_uniform(s->command,1,SCENE_BIND,s->scene.gpu,s->scene.size);
    game_uniform(s->command,1,OPTIONS_BIND,s->options.gpu,s->options.size);
    game_bind_program(s->command,s->program,s->stages);
    game_attrib(s->command,s->attrib_count,s->attrib);
    if(mapped&4){
        game_depth_state(s->command,s->depth_mode);
        game_blend(s->command,s->blend_mode);
        game_color(s->command,s->color_mode);
    }
    if(mapped&2) game_texture(s->command,1,MATERIAL_TEXTURE,s->texture_handle[MATERIAL_TEXTURE]);
    if(mapped&1) game_texture(s->command,1,NORMAL_TEXTURE,s->texture_handle[NORMAL_TEXTURE]);
    if(ambient_occlusion){
        game_uniform(s->command,1,AO_BIND,s->ao.gpu,s->ao.size);
        game_texture(s->command,1,1,s->texture_handle[1]);
        game_texture(s->command,1,SUN_TEXTURE,s->texture_handle[SUN_TEXTURE]);
        if(kind==SAVE_PREVIEW_FLAT) game_depth_state(s->command,s->depth_mode);
    }
}

enum { GRADE_BOUND=1, GRADE_TWO_SIDED=2, GRADE_BLEND_CHANGED=4, BLEND_SCENE=8, BLEND_RECEIVER=16,
       BLEND_STRICT_DEPTH=32 };

static unsigned bind_translucent_grade(const State *s)
{
    if(!s || !s->blend || !s->depth_test || s->colors!=1 || s->color_mask!=15 || s->stages!=3) return false;
    unsigned owners=__atomic_load_n(&enabled_owners,__ATOMIC_ACQUIRE);
    unsigned tags[2]={0};
    for(unsigned i=0;i<2;i++){
        unsigned slot=s->atlas_slot[i];
        if(!slot || slot>=REGISTER_SLOTS) continue;
        unsigned material=player_texture[slot];
        if((material&PLAYER_FLAT_BLEND) && (material&owners)) tags[i]=material;
    }
    if(!(tags[0]|tags[1])) return false;

    for(unsigned i=0;i<blend_program_count;i++){
        if(blend_programs[i].original!=s->program) continue;
        unsigned layout=blend_programs[i].layout;
        unsigned material=tags[blend_layouts[layout].atlas];
        if(!material) return false;
        const float *options=owner_parameters[group_for(material)][__atomic_load_n(&parameter_slot,__ATOMIC_ACQUIRE)];
        bool world=layout!=PREVIEW_BLEND_LAYOUT && active_scene();
        uint32_t normal=world && blend_programs[i].receiver && options[SO_SHADOW_ACTIVE] &&
            s->attrib_count && s->attrib_count<=16 && !(s->attrib[NORMAL_INPUT]&255) &&
            match_sun(s)?packed_normal(s):0;
        if(options[SO_ONLY] && !normal) return 0;
        if(!world && (layout!=PREVIEW_BLEND_LAYOUT || !options[SO_GRADE_ACTIVE])) return 0;
        unsigned state=GRADE_BOUND;
        enum { CULL_BACK=2, BLEND_ONE=2, BLEND_SRC_ALPHA=5, BLEND_INV_SRC_ALPHA=6 };
        // When Render Fix is the inner hook, it sees the replacement shader.
        // Carry its world flat-blend policy across the temporary substitution.
        if(preserve_equipment_sides && layout!=PREVIEW_BLEND_LAYOUT && (material&TWO_SIDED_OWNERS) &&
           s->blend_add && s->blend_source==BLEND_SRC_ALPHA &&
           (s->blend_destination==BLEND_ONE || s->blend_destination==BLEND_INV_SRC_ALPHA)){
            if(s->polygon_bound && s->polygon[0]==CULL_BACK){
                uint8_t polygon[]={0,s->polygon[1],s->polygon[2],s->polygon[3]};
                game_polygon(s->command,polygon);
                state|=GRADE_TWO_SIDED;
            }
            if(s->blend_destination==BLEND_ONE){
                uint8_t blend[sizeof(s->blend_mode)];
                copy_bytes(blend,s->blend_mode,sizeof(blend));
                blend[2]=BLEND_INV_SRC_ALPHA;
                game_blend(s->command,blend);
                state|=GRADE_BLEND_CHANGED;
            }
            // The inner render fix cannot identify every substituted program.
            // Keep its opaque depth tie policy during the temporary draw.
            enum { LESS=2, LEQUAL=4 };
            if(s->depth && s->depth_mode[2]==LEQUAL){
                uint8_t depth[sizeof(s->depth_mode)];
                copy_bytes(depth,s->depth_mode,sizeof(depth));
                depth[2]=LESS;
                game_depth_state(s->command,depth);
                state|=BLEND_STRICT_DEPTH;
            }
        }
        if(world){
            game_uniform(s->command,1,SCENE_BIND,(uintptr_t)scene_parameters(),sizeof(scene_buffers[0]));
            state|=BLEND_SCENE;
        }
        if(normal){
            uint32_t attrs[16];
            copy_bytes(attrs,s->attrib,sizeof(attrs));
            attrs[NORMAL_INPUT]=normal;
            game_attrib(s->command,16,attrs);
            float *p=blend_sun[ao_frame%128];
            uint64_t sampler=ao_depth.handle?ao_depth.handle:s->texture_handle[blend_layouts[layout].atlas];
            bind_sun(s,p,sampler,true);
            game_uniform(s->command,1,AO_BIND,(uintptr_t)p,sizeof(blend_sun[0]));
            state|=BLEND_RECEIVER;
            static unsigned reported,atlas;
            if(reported!=sun.scene || atlas!=(p[7]>0)){
                reported=sun.scene; atlas=p[7]>0;
                forge_log_trace("[Anime Toon] Translucent sun receiver %x t%u atlas=%u normal=%x",
                                reported,layout,atlas?sun.atlas:0,normal);
            }
        }
        game_bind_program(s->command,normal?blend_programs[i].receiver:(uintptr_t)blend_programs[i].object,3);
        game_uniform(s->command,1,OPTIONS_BIND,(uintptr_t)options,sizeof(parameters[0]));
        static bool logged;
        if(!logged){
            logged=true;
            forge_log_trace("[Anime Toon] Applied final grading to a straight-alpha character material");
        }
        return state;
    }
    return false;
}

static void render_elements(uintptr_t command,DrawGeometry *draw,bool with_base)
{
    State *s=state_for(command);
    if(s) draw->vertices=s->first_vertex.gpu;
    observe_sun(s);
    observe_depth_copy(s,draw->count);
    bool ambient_occlusion=false;
    unsigned mapped=0;
    FlatVariant kind=begin_toon(s,draw,with_base,&ambient_occlusion,&mapped);
    unsigned translucent_grade=kind==FLAT_VARIANTS?bind_translucent_grade(s):0;
    bool two_sided=!translucent_grade && kind!=SAVE_PREVIEW_FLAT && bind_two_sided(s,kind==WORLD_FLAT,draw);
    draw_elements(command,draw,with_base);
    if(two_sided || (translucent_grade&GRADE_TWO_SIDED)) game_polygon(command,s->polygon);
    if(translucent_grade){
        if(translucent_grade&BLEND_STRICT_DEPTH) game_depth_state(command,s->depth_mode);
        if(translucent_grade&BLEND_RECEIVER){
            game_attrib(command,s->attrib_count,s->attrib);
            game_texture(command,1,SUN_TEXTURE,s->texture_handle[SUN_TEXTURE]);
            game_uniform(command,1,AO_BIND,s->ao.gpu,s->ao.size);
        }
        if(translucent_grade&BLEND_SCENE)
            game_uniform(command,1,SCENE_BIND,s->scene.gpu,s->scene.size);
        if(translucent_grade&GRADE_BLEND_CHANGED) game_blend(command,s->blend_mode);
        game_uniform(command,1,OPTIONS_BIND,s->options.gpu,s->options.size);
        game_bind_program(command,s->program,s->stages);
    }
    end_toon(s,kind,ambient_occlusion,mapped);
    capture_contour(s,draw,with_base);
}

static void elements(uintptr_t command,int mode,int type,int count,uint64_t address)
{
    DrawGeometry draw={address,0,mode,type,count,0};
    render_elements(command,&draw,false);
}

static void elements_base(uintptr_t command,int mode,int type,int count,uint64_t address,int base)
{
    DrawGeometry draw={address,0,mode,type,count,base};
    render_elements(command,&draw,true);
}

static float sin_deg(int degrees)
{
    float x=degrees*0.01745329252f;
    if(x>3.141592654f) x-=6.283185307f;
    if(x>1.570796327f) x=3.141592654f-x;
    if(x< -1.570796327f) x=-3.141592654f-x;
    float q=x*x;
    return x*(1.f+q*(-0.16666667f+q*(0.00833333f+q*(-0.0001984127f+q*0.0000027557319f))));
}

static void publish_grade(float *options,const int32_t *settings)
{
    int hue=settings[TOON_hue], saturation=settings[TOON_saturation];
    int contrast=settings[TOON_contrast], gamma=settings[TOON_gamma], brightness=settings[TOON_brightness];
    options[SO_GRADE_ACTIVE]=hue || saturation!=100 || contrast!=100 || gamma!=100 || brightness;
    options[SO_CONTRAST]=contrast/100.f;
    options[SO_COLOR_BIAS]=0.5f*(1.f-options[SO_CONTRAST])+brightness*0.003f;
    options[SO_GAMMA_INV]=100.f/gamma;
    options[SO_GAMMA_ACTIVE]=gamma!=100;
    float cosine=hue?scene_clamp(sin_deg(90-hue),-1.f,1.f):1.f;
    float rotation=sin_deg(hue)*0.5773502692f;
    float common=(1.f-cosine)/3.f;
    // Rotate chroma around neutral gray, then restore Rec.709 luminance.
    for(unsigned col=0;col<3;col++){
        float rotated[3], luminance=0.f;
        for(unsigned row=0;row<3;row++){
            int axis=(int)((col+3-row)%3);
            rotated[row]=common+(axis==0?cosine:axis==1?-rotation:rotation);
            luminance+=rotated[row]*options[SO_LUMA+row];
        }
        for(unsigned row=0;row<3;row++)
            options[SO_HUE_MATRIX+4*row+col]=options[SO_LUMA+col]+
                (rotated[row]-luminance)*(saturation/100.f);
    }
}

static void make_parameters(float *p,const int32_t *settings,int quality_global,int polish)
{
    float yaw_s=sin_deg(settings[TOON_yaw]),yaw_c=sin_deg(90-settings[TOON_yaw]);
    float pitch_s=sin_deg(settings[TOON_pitch]),pitch_c=sin_deg(90-settings[TOON_pitch]);
    float cutoff=-0.78f+1.56f*settings[TOON_cutoff]/100.f;
    float width=0.008f+0.502f*settings[TOON_width]/100.f;
    p[SO_LUMA]=0.2126f; p[SO_LUMA+1]=0.7152f; p[SO_LUMA+2]=0.0722f;
    p[SO_KEY]=yaw_s*pitch_c; p[SO_KEY+1]=pitch_s; p[SO_KEY+2]=-yaw_c*pitch_c;
    p[SO_BAND_SCALE]=0.5f/width; p[SO_BAND_BIAS]=0.5f-cutoff*p[SO_BAND_SCALE];
    p[SO_DIFFUSE]=settings[TOON_width]*0.0032f;
    p[SO_FILL]=0.66f; p[SO_FILL+1]=-0.38f; p[SO_FILL+2]=-0.65f;
    p[SO_BOUNCE]=settings[TOON_bounce]/100.f;
    static const float shadow_hue[]={0.97f,0.89f,0.96f};
    float warm=settings[TOON_warm]/100.f;
    for(unsigned c=0;c<3;c++)
        p[SO_DARK+c]=settings[TOON_dark]/100.f*(1.f+(shadow_hue[c]-1.f)*warm);
    p[SO_LIGHT]=settings[TOON_light]/100.f;
    unsigned palette=(unsigned)settings[TOON_palette];
    p[SO_RAMP]=palette<3?settings[TOON_ramp]/100.f:0.f;
    float rim=0.25f*settings[TOON_rim]/100.f, warmth=settings[TOON_rim_warm]/100.f;
    p[SO_RIM]=rim*(0.54f+0.46f*warmth);
    p[SO_RIM+1]=rim*(0.75f+0.07f*warmth);
    p[SO_RIM+2]=rim*(1.f-0.38f*warmth);
    float rim_midpoint=0.88f-0.435f*settings[TOON_rim_width]/100.f;
    float rim_falloff=scene_clamp(0.20f-0.0018f*settings[TOON_rim_hardness],0.02f,1.f-rim_midpoint);
    p[SO_RIM_SCALE]=0.5f/rim_falloff;
    p[SO_RIM_BIAS]=0.5f-rim_midpoint*p[SO_RIM_SCALE];
    p[SO_RIM_AMBIENT]=0.60f;
    p[SO_RIM_DIRECTION]=0.40f;
    p[SO_BACK]=0.72f; p[SO_BACK+1]=0.58f; p[SO_BACK+2]=0.37f;
    p[SO_SATIN]=0.18f*settings[TOON_satin]/100.f;
    float start=0.977f-0.43f*settings[TOON_satin_width]/100.f;
    p[SO_SATIN_SCALE]=1.f/(0.993f-start); p[SO_SATIN_BIAS]=-start*p[SO_SATIN_SCALE];
    float core_start=start+0.67f*(0.993f-start);
    p[SO_CORE_SCALE]=1.f/(0.995f-core_start); p[SO_CORE_BIAS]=-core_start*p[SO_CORE_SCALE];
    p[SO_SCATTER]=0.19f*settings[TOON_scatter]/100.f;
    p[SO_HIGHLIGHT_KNEE]=0.83f;
    p[SO_HIGHLIGHT_RANGE]=0.20f;
    p[SO_NORMAL_STRENGTH]=settings[TOON_normal_strength]/100.f;
    p[SO_NORMAL_DEBUG]=settings[TOON_normal_debug];
    p[SO_AO_STRENGTH]=settings[TOON_ao]*0.007f;
    p[SO_AO_RADIUS]=(float)settings[TOON_ao_radius];
    unsigned quality=quality_global;
    p[SO_AO_DIAGONALS]=quality==QUALITY_FULL?1.f:0.f;
    p[SO_AO_AVERAGE]=quality==QUALITY_FULL?0.25f:0.5f;
    for(unsigned c=0;c<3;c++) p[SO_AO_INK+c]=0.72f*(1.f-settings[TOON_ao_red+c]/255.f);
    p[SO_LINE_WIDTH]=settings[TOON_line_width];
    p[SO_LINE_OPACITY]=settings[TOON_outline]?settings[TOON_line_opacity]/100.f:0.f;
    for(unsigned c=0;c<3;c++) p[SO_LINE_COLOR+c]=settings[TOON_line_red+c]/255.f;

    p[SO_HIDDEN_WIDTH]=settings[TOON_silhouette_width];
    p[SO_HIDDEN_OPACITY]=settings[TOON_silhouette]?settings[TOON_silhouette_opacity]/100.f:0.f;
    for(unsigned c=0;c<3;c++) p[SO_HIDDEN_COLOR+c]=settings[TOON_silhouette_red+c]/255.f;

    p[SO_AIR]=fx.v[AIR_ON]?fx.v[AIR_AMOUNT]*.01f:0.f;
    p[SO_AIR_AUTO]=fx.v[AIR_AUTO]*.01f;
    p[SO_AIR_START]=fx.v[AIR_START];
    p[SO_LIT]=fx.v[SELF_ON]?(light.lit-100)*.01f:0.f;
    p[SO_SHADOW_ACTIVE]=fx.v[SELF_ON] && (fx.v[SELF_AMOUNT] || light.lit!=100);
    p[SO_BLOOM]=bloom_cfg.enabled && quality!=QUALITY_LIGHT && bloom_cfg.threshold<100 ? bloom_cfg.gain*.01f:0.f;
    p[SO_BLOOM_THRESHOLD]=bloom_cfg.threshold*.01f;
    p[SO_BLOOM_RANGE]=bloom_cfg.radius;
    for(unsigned i=0;i<3;i++)p[SO_BLOOM_TINT+i]=((bloom_cfg.tint>>(8*i))&255)/255.f;
    p[SO_GLOW]=light.enabled && quality!=QUALITY_LIGHT ? light.amount*.01f:0.f;
    p[SO_RADIUS]=light.width;
    for(unsigned i=0;i<3;i++)p[SO_GLOW_RGB+i]=((light.rgb>>(8*i))&255)/255.f;
    p[SO_SELF]=fx.v[SELF_ON]?fx.v[SELF_AMOUNT]*.01f:0.f;
    p[SO_SHADE_SPEC]=(lights.pair[0][0]-100)*.01f;
    p[SO_SHADE_RIM]=(lights.pair[0][1]-100)*.01f;
    for(unsigned c=0;c<3;c++){
        p[SO_SHADE_SPEC_RGB+c]=(lights.pair[c+1][0]-lights.pair[0][0])*.01f;
        p[SO_SHADE_RIM_RGB+c]=(lights.pair[c+1][1]-lights.pair[0][1])*.01f;
    }
    p[SO_SELF_FORM]=fx.v[SELF_FORM]*.01f;
    p[SO_SELF_EDGE]=quality==QUALITY_LIGHT?0.f:fx.v[SELF_SOFT]*(quality==QUALITY_FULL?.018f:.010f);
    float grad=.12f+fx.v[SELF_GRAD]*.011f;
    p[SO_SELF_SCALE]=1.f/grad;
    p[SO_SELF_BIAS]=.5f-.5f/grad;
    for(unsigned c=0;c<3;c++){
        p[SO_AIR_RGB+c]=fx.v[AIR_RGB+c]/255.f;
        p[SO_SELF_INK+c]=1.f-fx.v[SELF_RGB+c]/255.f;
    }
    p[SO_POLISH]=polish*0.01f;
    p[SO_WRAP]=polish*0.0023f;
    p[SO_SPEC_TINT]=polish*0.004f;
    p[SO_MASK_ENABLED]=profiles.masks;
    p[SO_MASK_DEBUG]=mask_preview;
    for(unsigned c=0;c<3;c++){
        p[SO_MASK_SATIN+c]=profiles.response[c][0]/100.f-1.f;
        p[SO_MASK_RIM+c]=profiles.response[c][1]/100.f-1.f;
        p[SO_MASK_FILL+c]=profiles.response[c][2]/100.f;
    }
    publish_grade(p,settings);
    for(unsigned i=0;i<RAMP_SAMPLES;i++){
        for(unsigned c=0;c<3;c++){
            float sample=1.f;
            if(palette<3) sample=legacy_ramps[palette][i][c]/255.f;
            if(palette==2 && has_custom_ramp){
                unsigned left=i<16?0:1;
                float mix=(i-left*16)/16.f;
                sample=custom_ramp[left][c]+(custom_ramp[left+1][c]-custom_ramp[left][c])*mix;
            }
            p[RAMP_WORD+4*i+c]=sample;
        }
    }
}

static void publish_settings(void)
{
    unsigned next=(parameter_slot+1)%128;
    float *p=parameters[next];
    unsigned quality=settings[TOON_quality];
    make_parameters(p,settings,quality,profiles.polish[0]);
    p[SO_ONLY]=!settings[TOON_shading_enabled];
    for(unsigned i=0;i<3;i++){
        if(profiles.independent&(1u<<i)) make_parameters(owner_parameters[i][next],profiles.values[i],quality,profiles.polish[i+1]);
        else copy_bytes(owner_parameters[i][next],p,sizeof(parameters[0]));
        owner_parameters[i][next][SO_ONLY]=p[SO_ONLY];
        owner_parameters[i][next][SO_NORMAL_DEBUG]=settings[TOON_normal_debug];
    }
    unsigned owners=(settings[TOON_hunter_enabled]?PLAYER_ALBEDO:0) |
                    (settings[TOON_palico_enabled]?PALICO_ALBEDO:0) |
                    (settings[TOON_weapon_enabled]?WEAPON_ALBEDO:0);
    if(!(owners&PLAYER_ALBEDO)){
        p[SO_GLOW]=0.f;
        p[SO_BLOOM]=0.f;
    }
    unsigned outlined=p[SO_LINE_OPACITY]>0.f ? owners : 0;
    if(p[SO_GLOW]>0.f || p[SO_BLOOM]>0.f) outlined|=PLAYER_ALBEDO;
    unsigned hidden=owners & (PLAYER_ALBEDO |
        (settings[TOON_silhouette_weapon]?WEAPON_ALBEDO:0) |
        (settings[TOON_silhouette_palico]?PALICO_ALBEDO:0));
    __atomic_store_n(&parameter_slot,next,__ATOMIC_RELEASE);
    __atomic_store_n(&silhouette_owners,quality!=QUALITY_LIGHT && p[SO_HIDDEN_OPACITY]>0.f?hidden:0,__ATOMIC_RELEASE);
    __atomic_store_n(&outline_owners,quality!=QUALITY_LIGHT?outlined:0,__ATOMIC_RELEASE);
    __atomic_store_n(&enabled_owners,(settings[TOON_shading_enabled] || p[SO_SHADOW_ACTIVE]>0.f)?owners:0,__ATOMIC_RELEASE);
}

typedef struct {
    uint32_t magic;
    int32_t values[TOON_COUNT];
} SettingsFile;

typedef struct {
    SettingsFile settings;
    int32_t reserved[3];
} ExtendedSettingsFile;

enum {
    TON6_SIZE=offsetof(SettingsFile, values)+TOON_scatter*sizeof(int32_t),
    TON7_SIZE=offsetof(SettingsFile, values)+TOON_palico_enabled*sizeof(int32_t),
    TON8_SIZE=offsetof(SettingsFile, values)+TOON_ao*sizeof(int32_t),
    AOC1_SIZE=offsetof(SettingsFile, values)+TOON_hue*sizeof(int32_t),
    AOC7_SIZE=offsetof(SettingsFile, values)+TOON_silhouette_width*sizeof(int32_t),
    AOC6_SIZE=offsetof(SettingsFile, values)+TOON_shading_enabled*sizeof(int32_t),
    AOC5_SIZE=offsetof(SettingsFile, values)+TOON_silhouette*sizeof(int32_t),
    AOC4_SIZE=offsetof(SettingsFile, values)+TOON_outline*sizeof(int32_t),
    AOC3_SIZE=offsetof(SettingsFile, values)+TOON_weapon_enabled*sizeof(int32_t),
    AOC2_SIZE=offsetof(SettingsFile, values)+TOON_rim_hardness*sizeof(int32_t),
    AOC8_SIZE=offsetof(SettingsFile, values)+TOON_normal_strength*sizeof(int32_t),
    AOC9_SIZE=offsetof(SettingsFile, values)+TOON_quality*sizeof(int32_t),
};

static bool valid_settings_size(uint64_t size)
{
    return size==sizeof(SettingsFile) || size==sizeof(ExtendedSettingsFile) || size==AOC9_SIZE || size==AOC8_SIZE || size==AOC7_SIZE || size==AOC6_SIZE || size==AOC5_SIZE || size==AOC4_SIZE || size==AOC3_SIZE || size==AOC2_SIZE || size==AOC1_SIZE || size==TON8_SIZE ||
           size==TON7_SIZE || size==TON6_SIZE;
}

static void read_settings(void)
{
    unsigned handle=igImFileOpen(settings_path,"rb");
    if(!handle) return;
    SettingsFile file;
    uint64_t size=igImFileGetSize(handle);
    unsigned bytes=size>sizeof(file)?sizeof(file):(unsigned)size;
    if(valid_settings_size(size) && igImFileRead(&file,bytes,1,handle)==1){
        // 6.2's last field was a style choice. Defaults apply to the new effect.
        unsigned fields=0;
        if(file.magic==AOCA && size==sizeof(file)) fields=TOON_COUNT;
        if(size==sizeof(ExtendedSettingsFile) && (file.magic==AOCA || file.magic==AOCB || file.magic==AOCC))
            fields=TOON_COUNT;
        if(file.magic==AOC9 && size==AOC9_SIZE) fields=TOON_quality;
        if(file.magic==AOC8 && size==AOC8_SIZE) fields=TOON_normal_strength;
        if(file.magic==AOC7 && size==AOC7_SIZE) fields=TOON_silhouette_width;
        if(file.magic==AOC6 && size==AOC6_SIZE) fields=TOON_shading_enabled;
        if(file.magic==AOC5 && size==AOC5_SIZE) fields=TOON_silhouette;
        if(file.magic==AOC4 && size==AOC4_SIZE) fields=TOON_outline;
        if(file.magic==AOC3 && size==AOC3_SIZE) fields=TOON_weapon_enabled;
        if(file.magic==AOC2 && size==AOC2_SIZE) fields=TOON_rim_hardness;
        if(file.magic==AOC1 && size==AOC1_SIZE) fields=TOON_hue;
        if(file.magic==TON8 && size==TON8_SIZE) fields=TOON_ao;
        if(file.magic==TON7 && size==TON7_SIZE) fields=TOON_palico_enabled;
        if(file.magic==TON6 && (size==TON6_SIZE || size==TON7_SIZE)) fields=TOON_scatter;
        for(unsigned i=0;i<fields;i++) {
            int value=file.values[i];
            if(value>=controls[i].low && value<=controls[i].high) settings[i]=value;
        }
        if(fields && fields<=TOON_palico_enabled) settings[TOON_palico_enabled]=settings[TOON_hunter_enabled];
    }
    igImFileClose(handle);
}

static void read_custom_ramp(void)
{
    unsigned handle=igImFileOpen("app:/nativeNX/anime_toon/ramp.txt","rb");
    if(!handle) return;
    unsigned size=(unsigned)igImFileGetSize(handle);
    char text[96];
    if(size<sizeof(text) && igImFileRead(text,1,size,handle)==size){
        unsigned at=0, colors[9], count=0;
        while (at<size && count<9) {
            while(at<size && (text[at]==' ' || text[at]=='\t' || text[at]=='\r' || text[at]=='\n')) at++;
            if(at==size || text[at]<'0' || text[at]>'9') break;
            unsigned value=0;
            do {
                value=value*10+(unsigned)(text[at++]-'0');
            } while(value<=255 && at<size && text[at]>='0' && text[at]<='9');
            if(value>255) break;
            colors[count++]=value;
        }
        if(count==9){
            has_custom_ramp=1;
            for(unsigned step=0;step<3;step++)
                for(unsigned c=0;c<3;c++)
                    custom_ramp[step][c]=colors[step*3+c]/255.f;
        }
    }
    igImFileClose(handle);
}

static bool profile_field(unsigned i)
{
    return (i<TOON_weapon_enabled && i!=TOON_hunter_enabled && i!=TOON_palico_enabled) || i==TOON_normal_strength;
}

static void read_profiles(void)
{
    profiles.magic=0x31505441; // ATP1
    profiles.masks=1;
    profiles.polish[0]=100;
    for(unsigned i=1;i<4;i++) profiles.polish[i]=profiles.polish[0];
    for(unsigned i=0;i<3;i++){
        copy_bytes(profiles.values[i],settings,sizeof(settings));
        copy_bytes(profiles.response[i],defaults_mask[i],sizeof(defaults_mask[i]));
    }
    unsigned handle=igImFileOpen(profiles_path,"rb");
    if(!handle) return;
    Profiles disk;
    bool ok=igImFileGetSize(handle)==sizeof(disk) && igImFileRead(&disk,sizeof(disk),1,handle)==1;
    igImFileClose(handle);
    if(!ok || disk.magic!=profiles.magic || disk.independent>7 || (unsigned)disk.masks>1) return;
    for(unsigned i=0;i<3;i++){
        for(unsigned f=0;f<TOON_COUNT;f++)
            if(disk.values[i][f]<controls[f].low || disk.values[i][f]>controls[f].high) return;
        for(unsigned f=0;f<3;f++) if((unsigned)disk.response[i][f]>(f==2?100u:250u)) return;
    }
    if(disk.initialized>7 || (disk.independent&~disk.initialized)) return;
    for(unsigned i=0;i<4;i++) if((unsigned)disk.polish[i]>100) return;
    copy_bytes(&profiles,&disk,sizeof(disk));
}

static bool save_profiles(void)
{
    unsigned handle=igImFileOpen(profiles_path,"rb+");
    if(!handle) return false;
    bool ok=igImFileGetSize(handle)==sizeof(profiles) && igImFileWrite(&profiles,sizeof(profiles),1,handle)==1;
    return igImFileClose(handle) && ok;
}

static void save_settings(void)
{
    unsigned handle=igImFileOpen(settings_path,"rb+");
    save_status=-1;
    if(!handle) return;
    ExtendedSettingsFile file={.settings.magic=AOCA};
    uint64_t size=igImFileGetSize(handle);
    // The Forge write is in place. Keep a legacy extended file's size and clear its retired fields.
    unsigned bytes=size==sizeof(file)?sizeof(file):sizeof(file.settings);
    bool correct=valid_settings_size(size);
    for(unsigned i=0;i<TOON_COUNT;i++) file.settings.values[i]=settings[i];
    bool written=correct && igImFileWrite(&file,bytes,1,handle)==1;
    bool closed=igImFileClose(handle);
    bool saved=save_profiles();
    saved=feature_file(true) && saved;
    saved=shadow_lights_file(true) && saved;
    saved=hunter_light_file(true) && saved;
    saved=bloom_file(true) && saved;
    if(closed && written && saved) save_status=1;
}

#define SLOTS(X) \
    X(0x191F870,game_register_texture,reg_texture) X(0x191F874,game_register_image,reg_image) \
    X(0x191F7C8,game_present,present) X(0x191FCD0,game_arrays,arrays) \
    X(0x191FC5C,game_channels,channel_state) X(0x191FC68,game_polygon,polygon_state) \
    X(0x191FC58,game_blend,blend_state) X(0x191FC60,game_color,color_state) \
    X(0x191FC6C,game_depth_state,depth_state) X(0x191FD0C,game_viewport,viewport) \
    X(0x191FC7C,game_vertex,vertex_buffer) X(0x191FC80,game_vertices,vertex_buffers) \
    X(0x191FC48,game_begin,begin) X(0x191FC70,game_attrib,attrib) X(0x191FC74,game_stream,stream) \
    X(0x191FC78,game_bind_program,bind_program) X(0x191FC84,game_uniform,uniform) \
    X(0x191FC9C,game_texture,bind_texture) X(0x191FCD4,game_elements,elements) \
    X(0x191FCD8,game_elements_base,elements_base) X(0x191FDB4,game_targets,targets)

static void install(void)
{
    main_text=forge_mem_getMainTextAddr();
    uint32_t *loader=(void *)(main_text+0xB4570C);
    if(loader[0]!=0xE51FF004 && (loader[0]!=0xE92D4FF0 || loader[1]!=0xE24DD024 ||
                                loader[2]!=0xE24DDB02 || loader[3]!=0xE1A05001)) return;
    uintptr_t factory=*(uintptr_t *)(main_text+0x191F810), setters=*(uintptr_t *)(main_text+0x191F81C);
    if(factory<0x03000000 || factory>=0x03200000 || setters<0x03000000 || setters>=0x03200000) return;
#define VALIDATE(off,old,fn) if(*(uintptr_t *)(main_text+off)<0x03000000) return;
    SLOTS(VALIDATE)
#undef VALIDATE
    prepare_programs((InitProgram)factory,(SetShaders)setters);
    if(!program_count[WORLD_FLAT]) return;
    reset_rows();
    forge_hook_create(loader,load_material,&game_load_material);
    if(!game_load_material) return;
#define INSTALL(off,old,fn) old=(__typeof__(old))*(uintptr_t *)(main_text+off); *(uintptr_t *)(main_text+off)=(uintptr_t)fn;
    SLOTS(INSTALL)
#undef INSTALL
    hook_texture_pool();
    detect_render_fix();
    ready=1;
    forge_log_trace("[Anime Toon] Forge-only rendering is ready (v8.15), shared normal strength %d%%", settings[TOON_normal_strength]);
}

void forge_onLoad(ForgeInfo *info)
{
    static const char name[]="Anime Toon";
    info->major=2;info->minor=0;info->patch=0;
    copy_bytes(info->name,name,sizeof(name));
}

void forge_onInit(void)
{
    for(unsigned i=0;i<TOON_COUNT;i++) settings[i]=toon_defaults[i];
    read_settings();
    read_profiles();
    feature_file(false);
    shadow_lights_file(false);
    hunter_light_file(false);
    bloom_file(false);
    read_custom_ramp();
    publish_settings();
}

void forge_onUpdate(float dt)
{
    (void)dt;
    static unsigned once;
    if(!once){once=1;install();}
    if(dirty_frames && !--dirty_frames) save_settings();
}

static bool slider(unsigned field,const char *format)
{
    int32_t *values=editing && profile_field(field)?profiles.values[editing-1]:settings;
    return igSliderInt(controls[field].label,&values[field],controls[field].low,controls[field].high,format,0);
}

static bool edit_color(const char *label,unsigned first)
{
    float color[3];
    for(unsigned i=0;i<3;i++) color[i]=settings[first+i]/255.f;
    if(!igColorEdit3(label,color,0)) return false;
    for(unsigned i=0;i<3;i++) settings[first+i]=(int)(scene_clamp(color[i],0.f,1.f)*255.f+0.5f);
    return true;
}

void forge_onImGuiRender(void)
{
    enum { DEFAULT_OPEN=1<<5 };
    if(!igCollapsingHeader_TreeNodeFlags("Anime Toon##AnimeToon",0)){
        if(mask_preview){mask_preview=0; publish_settings();}
        return;
    }
    if(!ready) {igTextUnformatted("卡通着色器未载入，请检查 Recomp 版本及日志",0);return;}
    bool hunter=settings[TOON_hunter_enabled]!=0, palico=settings[TOON_palico_enabled]!=0;
    bool changed=igCheckbox(controls[TOON_hunter_enabled].label,&hunter);
    igSameLine(0,10);
    changed|=igCheckbox(controls[TOON_palico_enabled].label,&palico);
    igSameLine(0,10);
    bool weapon=settings[TOON_weapon_enabled]!=0;
    changed|=igCheckbox(controls[TOON_weapon_enabled].label,&weapon);
    settings[TOON_weapon_enabled]=weapon;
    settings[TOON_hunter_enabled]=hunter;
    settings[TOON_palico_enabled]=palico;
    changed|=feature_panel();
    igCombo_Str("调节对象",&editing,"共用参数\0猎人\0武器\0随从猫\0",4);
    bool edit_profile=true;
    int32_t *values=editing?profiles.values[editing-1]:settings;
    if(editing){
        unsigned bit=1u<<(editing-1);
        bool independent=(profiles.independent&bit)!=0;
        if(igCheckbox("独立着色",&independent)){
            if(independent && !(profiles.initialized&bit)){
                copy_bytes(values,settings,sizeof(settings));
                profiles.polish[editing]=profiles.polish[0];
                profiles.initialized|=bit;
            }
            if(independent) profiles.independent|=bit;
            else profiles.independent&=~bit;
            changed=true;
        }
        igSameLine(0,10);
        if(igButton("复制共用参数",(struct ImVec2){0,0})){
            copy_bytes(values,settings,sizeof(settings));
            profiles.polish[editing]=profiles.polish[0];
            profiles.initialized|=bit;
            profiles.independent|=bit;
            independent=true; changed=true;
        }
        edit_profile=independent;
        if(!independent) igTextUnformatted("跟随共用参数，勾选后可单独调整",0);
    }
    const int32_t *preset=0;
    if(edit_profile){
        if(igButton("卡通",(struct ImVec2){0,0})) preset=toon_defaults;
        igSameLine(0,10);
        if(igButton("写实",(struct ImVec2){0,0})) preset=realistic_preset;
        igSameLine(0,10);
        if(igButton("写实2",(struct ImVec2){0,0})) preset=realistic2_preset;
    }
    if(preset){
        if(editing){
            for(unsigned i=0;i<TOON_COUNT;i++) if(profile_field(i) && (preset!=realistic_preset || i!=TOON_normal_strength)) values[i]=preset[i];
        }else if(preset==realistic2_preset){
            for(unsigned i=0;i<TOON_quality;i++) settings[i]=preset[i];
        }else{
            for(unsigned i=0;i<TOON_outline;i++)
                if(i!=TOON_hunter_enabled && i!=TOON_palico_enabled && i!=TOON_weapon_enabled)
                    settings[i]=preset[i];
            settings[TOON_outline]=preset[TOON_outline];
            if(preset==toon_defaults){
                for(unsigned i=TOON_line_width;i<=TOON_line_blue;i++) settings[i]=preset[i];
                settings[TOON_normal_strength]=preset[TOON_normal_strength];
            }
        }
        changed=true;
    }
    changed|=igCombo_Str(controls[TOON_quality].label,&settings[TOON_quality],
                        "完整\0均衡\0省电\0",3);
    if(settings[TOON_quality]==QUALITY_LIGHT)
        igTextUnformatted("省电模式暂停两种描边，自阴影使用单次采样。",0);
    bool shading=settings[TOON_shading_enabled]!=0;
    changed|=igCheckbox(controls[TOON_shading_enabled].label,&shading);
    settings[TOON_shading_enabled]=shading;
    if(edit_profile)
        changed|=igSliderInt("光影细化",&profiles.polish[editing],0,100,"%d%%",0);
    if(igCollapsingHeader_TreeNodeFlags("遮挡剪影##AnimeToon",0)){
        bool silhouette=settings[TOON_silhouette]!=0;
        changed|=igCheckbox(controls[TOON_silhouette].label,&silhouette);
        settings[TOON_silhouette]=silhouette;
        bool weapon_shadow=settings[TOON_silhouette_weapon]!=0;
        changed|=igCheckbox(controls[TOON_silhouette_weapon].label,&weapon_shadow);
        settings[TOON_silhouette_weapon]=weapon_shadow;
        igSameLine(0,10);
        bool palico_shadow=settings[TOON_silhouette_palico]!=0;
        changed|=igCheckbox(controls[TOON_silhouette_palico].label,&palico_shadow);
        settings[TOON_silhouette_palico]=palico_shadow;
        changed|=slider(TOON_silhouette_width,"%d px");
        changed|=slider(TOON_silhouette_opacity,"%d%%");
        changed|=edit_color("剪影颜色",TOON_silhouette_red);
        unsigned status=__atomic_load_n(&contour_status,__ATOMIC_ACQUIRE);
        igTextUnformatted(!silhouette?"剪影已关闭":
            settings[TOON_quality]==QUALITY_LIGHT?"省电模式已暂停剪影":
            !settings[TOON_silhouette_opacity]?"不透明度为零，剪影不可见":
            !(status&OBS_FIELD)?"等待进入任务":
            !(status&OBS_MONSTERS)?"等待怪物入镜":
            !(status&OBS_HUNTER)?"等待猎人模型":
            !(status&OBS_COMPOSITE)?"等待画面合成":
            (status&MASK_MONSTER_OWNER)?"已检测到大型怪物，遮挡时显示剪影":
            "已检测到小型怪物，遮挡时显示剪影",0);
    }
    if(igCollapsingHeader_TreeNodeFlags("模型描边##AnimeToon",0)){
        bool outline=settings[TOON_outline]!=0;
        changed|=igCheckbox(controls[TOON_outline].label,&outline);
        settings[TOON_outline]=outline;
        changed|=slider(TOON_line_width,"%d px");
        changed|=slider(TOON_line_opacity,"%d%%");
        changed|=edit_color("线条颜色",TOON_line_red);
    }
    if(igCollapsingHeader_TreeNodeFlags("材质遮罩 · 全局##AnimeToon",0)){
        bool enabled=profiles.masks!=0;
        changed|=igCheckbox("使用模型遮罩",&enabled);
        profiles.masks=enabled;
        if(enabled){
            bool debug=mask_preview!=0;
            igSameLine(0,10);
            changed|=igCheckbox("预览分区",&debug);
            mask_preview=debug;
            static int channel;
            igCombo_Str("材质分区",&channel,"皮肤 · 红通道\0头发 · 绿通道\0金属 · 蓝通道\0",3);
            int32_t *r=profiles.response[channel];
            changed|=igSliderInt("高光倍率",r,0,250,"%d%%",0);
            changed|=igSliderInt("边缘光倍率",r+1,0,250,"%d%%",0);
            changed|=igSliderInt("暗面提亮",r+2,0,100,"%d%%",0);
            if(igButton("重置此分区",(struct ImVec2){0,0})){
                copy_bytes(r,defaults_mask[channel],sizeof(defaults_mask[0]));
                changed=true;
            }
            unsigned seen=__atomic_load_n(&active_masks,__ATOMIC_ACQUIRE);
            if(!seen) igTextUnformatted("当前未绘制带 .atm 遮罩的模型",0);
            else {
                igTextUnformatted("正在使用遮罩",0);
                if(seen&PLAYER_ALBEDO){igSameLine(0,8);igTextUnformatted("猎人",0);}
                if(seen&WEAPON_ALBEDO){igSameLine(0,8);igTextUnformatted("武器",0);}
                if(seen&PALICO_ALBEDO){igSameLine(0,8);igTextUnformatted("随从猫",0);}
            }
        }else mask_preview=0;
    }else if(mask_preview){
        mask_preview=0;
        changed=true;
    }
    if(edit_profile){
        if(igCollapsingHeader_TreeNodeFlags("整体调色##AnimeToon",DEFAULT_OPEN)){
            changed|=slider(TOON_hue,"%+d°");
            changed|=slider(TOON_saturation,"%d%%");
            changed|=slider(TOON_brightness,"%+d%%");
            changed|=slider(TOON_contrast,"%d%%");
            changed|=slider(TOON_gamma,"%d%%");
            if(igButton("重置调色",(struct ImVec2){0,0})){
                values[TOON_saturation]=toon_defaults[TOON_saturation];
                for(unsigned i=TOON_hue;i<=TOON_brightness;i++) values[i]=toon_defaults[i];
                changed=true;
            }
        }
        if(igCollapsingHeader_TreeNodeFlags("环境光遮蔽##AnimeToon",0)){
            changed|=slider(TOON_ao,"%d%%");
            changed|=slider(TOON_ao_radius,"%d");
            float color[3];
            for(unsigned c=0;c<3;c++) color[c]=values[TOON_ao_red+c]/255.f;
            if(igColorEdit3("遮蔽颜色",color,0)){
                for(unsigned c=0;c<3;c++)
                    values[TOON_ao_red+c]=(int)(scene_clamp(color[c],0.f,1.f)*255.f+0.5f);
                changed=true;
            }
        }
        if(igCollapsingHeader_TreeNodeFlags("镜头光照与阴影##AnimeToon",0)){
            for(unsigned i=TOON_cutoff;i<=TOON_dark;i++) changed|=slider(i,"%d%%");
            changed|=slider(TOON_yaw,"%d°");
            changed|=slider(TOON_pitch,"%d°");
            changed|=slider(TOON_bounce,"%d%%");
            changed|=slider(TOON_scatter,"%d%%");
            changed|=slider(TOON_warm,"%d%%");
            changed|=igCombo_Str("渐变配色",&values[TOON_palette],"冷紫\0暖色\0自定义\0关闭\0",-1);
            if(values[TOON_palette]==2 && !has_custom_ramp) igTextUnformatted("请填写随包提供的 ramp.txt",0);
            if(values[TOON_palette]!=3) changed|=slider(TOON_ramp,"%d%%");
        }
        if(igCollapsingHeader_TreeNodeFlags("边缘光与高光##AnimeToon",0)){
            changed|=slider(TOON_rim,"%d%%");
            changed|=slider(TOON_rim_width,"%d%%");
            changed|=slider(TOON_rim_hardness,"%d%%");
            changed|=slider(TOON_rim_warm,"%d%%");
            changed|=slider(TOON_satin,"%d%%");
            changed|=slider(TOON_satin_width,"%d%%");
        }
        if((!editing || editing==1) && igCollapsingHeader_TreeNodeFlags("法线贴图##AnimeToon",0)){
            changed|=slider(TOON_normal_strength,"%d%%");
            bool debug=settings[TOON_normal_debug]!=0;
            changed|=igCheckbox(controls[TOON_normal_debug].label,&debug);
            settings[TOON_normal_debug]=debug;
        }
    }
    if(changed){
        publish_settings();
        dirty_frames=20;
        save_status=0;
    }
    if(save_status<0) igTextUnformatted("设置已生效，Mod 文件夹当前无法写入",0);
}
