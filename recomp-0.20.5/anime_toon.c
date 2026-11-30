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
extern void igSameLine(float,float);
extern void igTextUnformatted(const char *, const char *);

static const struct { const char *label; int low, high; } controls[] = {
#define CONTROL(id,key,label,value,lo,hi) {label,lo,hi},
    TOON_CONTROLS(CONTROL)
#undef CONTROL
};

enum {
    REGISTER_SLOTS=8192, MATERIAL_CONSTANT=0x23823D1B, MRL_FLAT_ALPHA_BLEND=0xD3B1D18E,
    MRL_TEXTURE=0x241F5DEB, MRL_ALBEDO=0xCD06F371, MRL_TRANSPARENCY=0x171DD572,
    ALPHA_FROM_ALBEDO=0x8E54A573, PLAYER_ALBEDO=1, PLAYER_CUTOUT=2,
    PLAYER_FLAT_BLEND=4, PALICO_ALBEDO=8,
    PROGRAMS=40, CONTROL_BYTES=0x740, VS_BYTES=0x4000, FS_BYTES=0x1800,
    NORMAL_INPUT=15, OPTIONS_CBUF=10, OPTIONS_BIND=7,
    SCENE_CBUF=11, SCENE_BIND=8,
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
static unsigned ready, applied, effect_enabled;
static float parameters[128][OPTION_WORDS] __attribute__((aligned(256)));
static unsigned parameter_slot;
static float custom_ramp[3][3];
static unsigned has_custom_ramp;
static const char settings_path[]="app:/nativeNX/anime_toon/settings.bin";
static const uint32_t settings_magic=0x374E4F54, legacy_settings_magic=0x364E4F54;
static unsigned dirty_frames;
static int save_status;

#include "materials.inc"

typedef struct { uint64_t gpu; unsigned size; } UniformRange;
typedef struct {
    uintptr_t command, program, depth, color_target;
    unsigned stages, colors, attrib_count, stream_count;
    unsigned width, height;
    bool blend, blend_add, depth_test, stencil, polygon_bound;
    uint8_t blend_source, blend_destination, color_mask, polygon[4];
    unsigned atlas_slot[2], stride[16];
    uint32_t attrib[16];
    UniformRange game_color[4], options, scene, first_vertex;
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

typedef struct {
    uintptr_t original, program;
    uint8_t object[192] __attribute__((aligned(16)));
    uint64_t vs[VS_BYTES/8] __attribute__((aligned(256)));
    uint32_t vs_ctl[CONTROL_BYTES/4];
} Program;
static Program programs[PROGRAMS];
static unsigned program_count;
static uint64_t frag_code[FS_BYTES/8] __attribute__((aligned(256)));
static uint32_t frag_ctl[CONTROL_BYTES/4];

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

static bool is_flat_fragment(const uint32_t *shader, unsigned size)
{
    const void *data=(const void *)(uintptr_t)shader[22];
    return size==0x300 && hash_code(data,size)==U64(0x96F18A048B1BCADB);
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

static int create_vertex(Program *out, const uint32_t *shader, unsigned size)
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
        if ((op==0xEFD || op==0xEFF) && a>=0x160 && a<0x180) return 0;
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
    if(word_offset(3*last+90)*8+256>VS_BYTES) return 0;
    copy_bytes(out->vs,code,128);
    // R200+ are outside the validated stock programs' register footprint.
#define V(w) emit(out->vs,&n,(w))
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
    dot3(out->vs,&n,207,204,204);
    V(IADD(208,255,1e-12f)); V(MAX(209,207,208)); V(RSQ(209,209));
    for(unsigned i=0;i<3;i++) V(MUL(204+i,204+i,209));
    V(ABS(209,206)); V(IADD(210,255,0.9f)); V(CMP(4,0,209,210));
    V(NEG(211,205)); V(MOV(212,204)); V(MOV(213,255));
    V(PRED(MOV(211,206),0)); V(PRED(MOV(212,255),0)); V(PRED(NEG(213,204),0));
    dot3(out->vs,&n,209,211,211);
    V(MAX(209,209,208)); V(RSQ(209,209));
    for(unsigned i=0;i<3;i++) V(MUL(211+i,211+i,209));
    cross3(out->vs,&n,214,204,211);
    for(unsigned i=211;i<=216;i++) V(IMUL(i,i,0.03125f));
    offset_view_sample(out->vs,&n,code,last,211,217);
    offset_view_sample(out->vs,&n,code,last,214,220);

    // Remove the camera's focal stretch, as in v5's animeView().
    for(unsigned c=0;c<2;c++){
        for(unsigned i=0;i<3;i++) V(CB(U64(0x4C98000000070000),230+i,0,4,4*i+c));
        dot3(out->vs,&n,233,230,230);
        V(MAX(233,233,208)); V(RSQ(233,233));
        V(MUL(217+c,217+c,233)); V(MUL(220+c,220+c,233));
        V(MUL(234,200+c,233)); V(AST(234,0x160+4*c));
    }
    V(AST(203,0x168));
    cross3(out->vs,&n,224,217,220);
    dot3(out->vs,&n,233,224,224);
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
    return finish_shader(out->vs,out->vs_ctl,VS_BYTES,n,code,ctl,size);
}

#include "legacy_lighting.inc"
#include "two_sided.inc"
#include "scene_color.inc"

static int create_fragment(const uint32_t *shader, unsigned size)
{
    uint64_t *out=frag_code;
    const uint64_t *orig=(const void *)(uintptr_t)shader[22];
    const uint32_t *ctl=(const void *)(uintptr_t)shader[24];
    unsigned cutoff=ctl[0x700/4], n=0;
    copy_bytes(out,orig,128);
    while (word_offset(n)*8<cutoff) {
        uint64_t w=orig[word_offset(n)];
        if (w==EXIT) break;
        emit(out,&n,w);
    }
    if (word_offset(n)*8>=cutoff) return 0;
    shade_fragment(out,&n);
    return finish_shader(out,frag_ctl,FS_BYTES,n,orig,ctl,size);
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
    unsigned candidates=0, rejected=0;
    for(unsigned i=0;i<count;i++,pair+=18){
        const uint32_t *vertex=(const void *)(uintptr_t)pair[8];
        const uint32_t *fragment=(const void *)(uintptr_t)pair[9];
        const uint32_t *original=(const void *)(uintptr_t)pair[14];
        if(!original || original[50]!=3 || !fragment) continue;
        register_scene_program((uintptr_t)(original+2),fragment);
        int size=shader_bytes(fragment);
        if(!size) continue;
        if(!is_flat_fragment(fragment,(unsigned)size)) continue;
        candidates++;
        if(program_count==PROGRAMS) continue;
        int vs_size=shader_bytes(vertex);
        Program *entry=&programs[program_count];
        if(!vs_size || !create_vertex(entry,vertex,(unsigned)vs_size)) {rejected++;continue;}
        if(!frag_ctl[0x700/4] && !create_fragment(fragment,(unsigned)size)) continue;
        uint64_t stages[4]={(uintptr_t)entry->vs,(uintptr_t)entry->vs_ctl,
                           (uintptr_t)frag_code,(uintptr_t)frag_ctl};
        entry->program=(uintptr_t)entry->object;
        if(init(entry->program,graphics[36]) && set(entry->program,2,stages)){
            entry->original=(uintptr_t)(original+2);
            program_count++;
        }
    }
    forge_log_trace("[Anime Toon] Prepared %u flat shaders and found %u scene passes (%u unmatched of %u flat layouts)",
                    program_count,scene_program_count,rejected,candidates);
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
    if(s){s->colors=count;s->depth=depth;s->color_target=count==1 && colors?colors[0]:0;}
    game_targets(command,count,colors,views,depth,view);
}

static void bind_texture(uintptr_t command,int stage,int index,uint64_t handle)
{
    State *s=state_for(command);
    if(s && stage==1 && index>=0 && index<2) s->atlas_slot[index]=(uint32_t)handle & 0xFFFFF;
    game_texture(command,stage,index,handle);
}

static void reg_texture(uintptr_t pool,unsigned index,uintptr_t tex,uintptr_t view)
{
    if(index<REGISTER_SLOTS) player_texture[index]=0;
    game_register_texture(pool,index,tex,view);
}
static void reg_image(uintptr_t pool,unsigned index,uintptr_t tex,uintptr_t view)
{
    if(index<REGISTER_SLOTS) player_texture[index]=0;
    game_register_image(pool,index,tex,view);
}

static void uniform(uintptr_t command,int stage,int index,uint64_t addr,unsigned size)
{
    State *s=state_for(command);
    if(s && stage==1){
        UniformRange range={addr,size};
        if(index>=0 && index<4) s->game_color[index]=range;
        if(index==OPTIONS_BIND) s->options=range;
        if(index==SCENE_BIND) s->scene=range;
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

static bool begin_toon(State *s,int count)
{
    if(!s || !__atomic_load_n(&effect_enabled,__ATOMIC_ACQUIRE) || count<12 || s->colors!=1 || !s->depth ||
       s->stages!=3 || !s->attrib_count || s->attrib_count>16 || (s->attrib[NORMAL_INPUT]&255)) return false;
    unsigned slot=s->atlas_slot[0];
    if(!slot || slot>=REGISTER_SLOTS || !(player_texture[slot]& (PLAYER_ALBEDO|PALICO_ALBEDO))) return false;
    uintptr_t replacement=0;
    for(unsigned i=0;i<program_count;i++)
        if(programs[i].original==s->program){replacement=programs[i].program; break;}
    uint32_t normal=replacement?packed_normal(s):0;
    if(!normal) return false;
    uint32_t attrs[16];
    for(unsigned i=0;i<16;i++) attrs[i]=s->attrib[i];
    attrs[NORMAL_INPUT]=normal;
    game_attrib(s->command,16,attrs);
    game_bind_program(s->command,replacement,3);
    unsigned slot_index=__atomic_load_n(&parameter_slot,__ATOMIC_ACQUIRE);
    game_uniform(s->command,1,OPTIONS_BIND,(uintptr_t)parameters[slot_index],sizeof(parameters[0]));
    const float *scene=scene_parameters();
    game_uniform(s->command,1,SCENE_BIND,(uintptr_t)scene,sizeof(scene_buffers[0]));
    if(!applied++)
        forge_log_trace("[Anime Toon] Applied camera light using the model normals (%d indices)",count);
    static bool logged_scene;
    if(scene[SC_ACTIVE] && !logged_scene){
        logged_scene=true;
        forge_log_trace("[Anime Toon] Applied integrated exposure compensation to a character draw");
    }
    return true;
}

static void end_toon(State *s,bool active)
{
    if(!active) return;
    game_uniform(s->command,1,SCENE_BIND,s->scene.gpu,s->scene.size);
    game_uniform(s->command,1,OPTIONS_BIND,s->options.gpu,s->options.size);
    game_bind_program(s->command,s->program,s->stages);
    game_attrib(s->command,s->attrib_count,s->attrib);
}

static void elements(uintptr_t command,int mode,int type,int count,uint64_t address)
{
    State *s=state_for(command);
    bool active=begin_toon(s,count);
    DrawGeometry draw={address,s?s->first_vertex.gpu:0,mode,type,count,0};
    bool two_sided=bind_two_sided(s,active,&draw);
    game_elements(command,mode,type,count,address);
    if(two_sided) game_polygon(command,s->polygon);
    end_toon(s,active);
}

static void elements_base(uintptr_t command,int mode,int type,int count,uint64_t address,int base)
{
    State *s=state_for(command);
    bool active=begin_toon(s,count);
    DrawGeometry draw={address,s?s->first_vertex.gpu:0,mode,type,count,base};
    bool two_sided=bind_two_sided(s,active,&draw);
    game_elements_base(command,mode,type,count,address,base);
    if(two_sided) game_polygon(command,s->polygon);
    end_toon(s,active);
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

static void publish_settings(void)
{
    unsigned next=(parameter_slot+1)%128;
    float *p=parameters[next];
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
    p[SO_SATURATION]=settings[TOON_saturation]/100.f;
    float rim=0.17f*settings[TOON_rim]/100.f, warmth=settings[TOON_rim_warm]/100.f;
    p[SO_RIM]=rim*(0.54f+0.46f*warmth);
    p[SO_RIM+1]=rim*(0.75f+0.07f*warmth);
    p[SO_RIM+2]=rim*(1.f-0.38f*warmth);
    float start=0.80f-0.48f*settings[TOON_rim_width]/100.f;
    float end=start+0.25f;
    if(end>0.98f) end=0.98f;
    p[SO_RIM_SCALE]=1.f/(end-start); p[SO_RIM_BIAS]=-start*p[SO_RIM_SCALE];
    p[SO_RIM_AMBIENT]=0.32f;
    p[SO_RIM_DIRECTION]=0.68f;
    p[SO_BACK]=0.72f; p[SO_BACK+1]=0.58f; p[SO_BACK+2]=0.37f;
    p[SO_SATIN]=0.18f*settings[TOON_satin]/100.f;
    start=0.977f-0.43f*settings[TOON_satin_width]/100.f;
    p[SO_SATIN_SCALE]=1.f/(0.993f-start); p[SO_SATIN_BIAS]=-start*p[SO_SATIN_SCALE];
    float core_start=start+0.67f*(0.993f-start);
    p[SO_CORE_SCALE]=1.f/(0.995f-core_start); p[SO_CORE_BIAS]=-core_start*p[SO_CORE_SCALE];
    p[SO_SCATTER]=0.19f*settings[TOON_scatter]/100.f;
    p[SO_HIGHLIGHT_KNEE]=0.83f;
    p[SO_HIGHLIGHT_RANGE]=0.20f;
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
    __atomic_store_n(&parameter_slot,next,__ATOMIC_RELEASE);
    __atomic_store_n(&effect_enabled,(unsigned)settings[TOON_enabled],__ATOMIC_RELEASE);
}

typedef struct {
    uint32_t magic;
    int32_t values[TOON_COUNT];
} SettingsFile;

enum { OLD_SETTINGS_SIZE=offsetof(SettingsFile, values)+TOON_scatter*sizeof(int32_t) };

static void read_settings(void)
{
    unsigned handle=igImFileOpen(settings_path,"rb");
    if(!handle) return;
    SettingsFile file;
    uint64_t size=igImFileGetSize(handle);
    if((size==sizeof(file) || size==OLD_SETTINGS_SIZE) &&
       igImFileRead(&file,size,1,handle)==1 &&
       (file.magic==legacy_settings_magic || (file.magic==settings_magic && size==sizeof(file)))){
        // 6.2's last field was a style choice. Defaults apply to the new effect.
        unsigned fields=file.magic==legacy_settings_magic?TOON_scatter:TOON_COUNT;
        for(unsigned i=0;i<fields;i++) {
            int value=file.values[i];
            if(value>=controls[i].low && value<=controls[i].high) settings[i]=value;
        }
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

static void save_settings(void)
{
    unsigned handle=igImFileOpen(settings_path,"rb+");
    save_status=-1;
    if(!handle) return;
    SettingsFile file={.magic=settings_magic};
    uint64_t size=igImFileGetSize(handle);
    bool correct=size==sizeof(file) || size==OLD_SETTINGS_SIZE;
    for(unsigned i=0;i<TOON_COUNT;i++) file.values[i]=settings[i];
    bool written=correct && igImFileWrite(&file,sizeof(file),1,handle)==1;
    if(igImFileClose(handle) && written) save_status=1;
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
    if(!program_count) return;
    reset_rows();
    forge_hook_create(loader,load_material,&game_load_material);
    if(!game_load_material) return;
#define INSTALL(off,old,fn) old=(__typeof__(old))*(uintptr_t *)(main_text+off); *(uintptr_t *)(main_text+off)=(uintptr_t)fn;
    SLOTS(INSTALL)
#undef INSTALL
    detect_render_fix();
    ready=1;
    forge_log_trace("[Anime Toon] Forge-only rendering is ready (v6.4)");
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

void forge_onImGuiRender(void)
{
    if(!igCollapsingHeader_TreeNodeFlags("卡通光照##AnimeToon",0)) return;
    if(!ready) {igTextUnformatted("0.20.5 卡通着色器未载入",0);return;}
    bool enabled=settings[TOON_enabled]!=0;
    bool changed=igCheckbox("启用光照",&enabled);
    settings[TOON_enabled]=enabled;
    igSameLine(0,10);
    if(igButton("默认参数",(struct ImVec2){0,0})){
        for(unsigned i=0;i<TOON_COUNT;i++) settings[i]=toon_defaults[i];
        changed=true;
    }
    changed|=igCombo_Str("渐变配色",&settings[TOON_palette],"冷紫\0暖色\0自定义\0关闭\0",-1);
    if(settings[TOON_palette]==2 && !has_custom_ramp) igTextUnformatted("请填写随包提供的 ramp.txt",0);
    for(unsigned i=0;i<=TOON_ramp;i++)
        changed|=igSliderInt(controls[i].label,&settings[i],controls[i].low,controls[i].high,"%d",0);
    if(igCollapsingHeader_TreeNodeFlags("更多设置##AnimeToon",0)){
        for(unsigned i=TOON_ramp+1;i<TOON_enabled;i++)
            changed|=igSliderInt(controls[i].label,&settings[i],controls[i].low,controls[i].high,"%d",0);
        changed|=igSliderInt(controls[TOON_scatter].label,&settings[TOON_scatter],0,100,"%d",0);
    }
    if(changed){
        publish_settings();
        dirty_frames=20;
        save_status=0;
    }
    if(save_status<0) igTextUnformatted("设置已生效，Mod 文件夹当前无法写入",0);
}
