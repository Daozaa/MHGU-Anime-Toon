// Port of MHGU Character Render Fix v2, Copyright (c) 2026 Daze.
// See CHARACTER-RENDER-FIX-LICENSE.txt. Uses Anime Toon's material and NVN state.
enum {
    FIX_FLAT, FIX_BLEND_VILLAGE, FIX_BLEND_QUEST, FIX_ALPHA_DEPTH, FIX_ALPHA_CASTER, FIX_SOLID_CASTER,
    FIX_PROGRAMS=512, FIX_CUTOUTS=128,
    FIX_SIDES=1, FIX_DEPTH=2, FIX_BLEND=4, FIX_CASTER=8
};
static struct FixProgram {
    uint32_t original, alpha_caster;
    uintptr_t exposure;
    uint64_t vertex_signature;
    unsigned kind;
} fix_programs[FIX_PROGRAMS];
static unsigned fix_program_count;
static Fragment fix_fragments[3];
static uint8_t fix_objects[128][192] __attribute__((aligned(16)));
static unsigned fix_object_count;

static struct FixProgram *find_fix_program(uintptr_t program)
{
    unsigned index=((program>>4)*2654435761u>>16)&(FIX_PROGRAMS-1);
    while(fix_programs[index].original && fix_programs[index].original!=program)
        index=(index+1)&(FIX_PROGRAMS-1);
    return &fix_programs[index];
}

static unsigned world_blend_layout(const uint32_t *fragment,unsigned size)
{
    if(size!=512 && size!=1536) return PREVIEW_BLEND_LAYOUT;
    unsigned layout=size==512?0:1;
    return hash_code(guest_ptr(fragment[22]),size)==blend_layouts[layout].signature
        ?layout:PREVIEW_BLEND_LAYOUT;
}

static uint64_t remove_flat_shadow(uint64_t instruction,unsigned index,bool quest_blend)
{
    // CB9[56] modulates a screen-space shadow at the opaque background's depth.
    return quest_blend && index==79 && instruction==U64(0x4C68102403870404)
        ?MOV(4,255):instruction;
}

static bool build_flat_exposure(Fragment *replacement,const uint32_t *fragment,unsigned size,unsigned kind)
{
    static const unsigned exit_index[]={17,15,93};
    const uint64_t *original=guest_ptr(fragment[22]);
    const uint32_t *control=guest_ptr(fragment[24]);
    unsigned end=control[0x700/4], last=exit_index[kind], n=0;
    if(end>size || word_offset(last)*8+8>end || original[word_offset(last)]!=EXIT) return false;
    uint64_t *out=replacement->code;
    copy_bytes(out,original,128);
    for(unsigned i=0;i<last;i++)
        emit(out,&n,remove_flat_shadow(original[word_offset(i)],i,kind==FIX_BLEND_QUEST));

    // Preserve the stock material output when the scene has no usable grading
    // pass. Keep alpha in R3 for the game's straight-alpha blend.
    enum { PEAK=7, KNEE=8, EXCESS=9, SCALE=10 };
#define FIX_EMIT(word) emit(out,&n,(word))
    FIX_EMIT(SCENE_LOAD(PEAK,SC_ACTIVE)); FIX_EMIT(CMP(2,0,PEAK,255)); FIX_EMIT(PRED(EXIT,0));
    FIX_EMIT(MAX(PEAK,0,1)); FIX_EMIT(MAX(PEAK,PEAK,2));
    FIX_EMIT(SCENE_LOAD(KNEE,SC_FLAT_KNEE)); FIX_EMIT(MAX(PEAK,PEAK,KNEE));
    FIX_EMIT(SUB(EXCESS,PEAK,KNEE));
    FIX_EMIT(IADD(SCALE,255,1.f)); FIX_EMIT(SCENE_FMA(SCALE,EXCESS,SC_FLAT_SHOULDER,SCALE));
    FIX_EMIT(RCP(SCALE,SCALE)); FIX_EMIT(FMA(SCALE,EXCESS,SCALE,KNEE));
    FIX_EMIT(RCP(PEAK,PEAK)); FIX_EMIT(MUL(SCALE,SCALE,PEAK));
    for(unsigned c=0;c<3;c++){
        FIX_EMIT(MUL(c,c,SCALE)); FIX_EMIT(IMUL(c,c,2.f));
    }
#undef FIX_EMIT
    resolve_scene_color(out,&n);
    return finish_shader(out,replacement->control,FS_BYTES,n,original,control,size);
}

static void index_render_fix(InitProgram init,SetShaders set,uintptr_t device,
                             const uint32_t *vertex,const uint32_t *fragment,unsigned size,
                             uintptr_t program,FlatVariant flat,unsigned blend)
{
    if(fix_program_count==FIX_PROGRAMS-1) return;
    unsigned kind;
    if(flat==WORLD_FLAT) kind=FIX_FLAT;
    else if(blend<PREVIEW_BLEND_LAYOUT) kind=FIX_BLEND_VILLAGE+blend;
    else {
        if(size<256) return;
        const uint64_t *code=guest_ptr(fragment[22]);
        switch(code[0x88/8]){
        case U64(0x5C9807800FF70001):
            if(hash_code(code,256)!=U64(0x5488FE13A76118A6)) return;
            kind=FIX_ALPHA_DEPTH; break;
        case U64(0xE003FF87CFF7FF01):
            if(hash_code(code,256)!=U64(0xBDA8B088FE1BD870)) return;
            kind=FIX_ALPHA_CASTER; break;
        case U64(0x5C9807800FF70000):
            if(hash_code(code,256)!=U64(0x969F1592D43F5994)) return;
            kind=FIX_SOLID_CASTER; break;
        default: return;
        }
    }
    struct FixProgram *entry=find_fix_program(program);
    if(entry->original) return;
    *entry=(struct FixProgram){.original=(uint32_t)program,.kind=kind};
    fix_program_count++;
    unsigned vertex_size=shader_bytes(vertex);
    if(kind>=FIX_ALPHA_CASTER && vertex_size)
        entry->vertex_signature=hash_code(guest_ptr(vertex[22]),vertex_size);
    if(kind>FIX_BLEND_QUEST || !vertex_size || fix_object_count==sizeof(fix_objects)/sizeof(*fix_objects)) return;
    Fragment *replacement=&fix_fragments[kind];
    if(!replacement->control[0x700/4] && !build_flat_exposure(replacement,fragment,size,kind)) return;
    uint64_t stages[]={vertex[22],vertex[24],(uintptr_t)replacement->code,(uintptr_t)replacement->control};
    uintptr_t object=(uintptr_t)fix_objects[fix_object_count];
    if(init(object,device) && set(object,2,stages)){
        entry->exposure=object;
        fix_object_count++;
    }
}

static void link_alpha_casters(void)
{
    unsigned pairs=0;
    for(unsigned i=0;i<FIX_PROGRAMS;i++){
        struct FixProgram *solid=&fix_programs[i];
        if(solid->kind!=FIX_SOLID_CASTER || !solid->vertex_signature) continue;
        for(unsigned j=0;j<FIX_PROGRAMS;j++){
            const struct FixProgram *alpha=&fix_programs[j];
            if(alpha->kind==FIX_ALPHA_CASTER && alpha->vertex_signature==solid->vertex_signature){
                solid->alpha_caster=alpha->original;
                pairs++;
                break;
            }
        }
    }
    trace("[Character Render Fix] Integrated: %u flat exposure programs, %u alpha caster pairs",
          fix_object_count,pairs);
}

typedef struct {
    DrawGeometry geometry;
    uint64_t albedo;
    uint32_t depth, depth_view;
    unsigned width, height;
} FixCutout;
static FixCutout fix_cutouts[2][FIX_CUTOUTS];
static unsigned fix_cutout_count[2];

static void advance_render_fix(unsigned scene)
{
    if(scene!=geometry_scene) fix_cutout_count[geometry_frame]=0;
    advance_geometry(scene);
    fix_cutout_count[geometry_frame]=0;
}

static unsigned fix_tags(unsigned slot)
{
    return slot<REGISTER_SLOTS?player_texture[slot]:0;
}

static bool repaired_blend(const State *s,const struct FixProgram *program)
{
    if(!program->original || (program->kind!=FIX_BLEND_VILLAGE && program->kind!=FIX_BLEND_QUEST) ||
       !s->blend || !s->blend_add || !s->depth_test || !s->depth || s->stencil ||
       s->colors!=1 || s->color_mask!=15 || s->stages!=3 ||
       s->blend_source!=5 || (s->blend_destination!=2 && s->blend_destination!=6))
        return false;
    unsigned tags=fix_tags(s->atlas_slot[program->kind==FIX_BLEND_QUEST]);
    return (tags&TWO_SIDED_OWNERS) && (tags&PLAYER_FLAT_BLEND);
}

static bool bind_flat_exposure(const State *s,const struct FixProgram *program,bool translucent)
{
    if(!program->exposure || !s->depth_test || !s->depth || s->colors!=1 || s->color_mask!=15 ||
       s->stages!=3 || s->width<320 || s->height<180) return false;
    unsigned tags=fix_tags(s->atlas_slot[0]);
    const float *scene=scene_parameters();
    if(!translucent){
        if(program->kind!=FIX_FLAT || s->blend || !(tags&MODEL_OWNERS) || !scene[SC_ACTIVE]) return false;
        const float *material=scene_uniform(s->game_color[1],64);
        if(!material) return false;
        for(unsigned i=8;i<16;i++)
            if((i&3)!=3 && material[i]!=1.f) return false;
    }
    const float *env=scene_uniform(s->game_color[0],16);
    // Keep the quest fragment's shadow subtraction disabled even if the scene
    // has not published exposure parameters for this frame.
    if(!env || env[0]!=0.5f || env[1]!=2.f)
        scene=scene_neutral;
    if(!scene[SC_ACTIVE] && (!translucent || program->kind!=FIX_BLEND_QUEST)) return false;
    game_bind_program(s->command,program->exposure,s->stages);
    game_uniform(s->command,1,SCENE_BIND,(uintptr_t)scene,sizeof(scene_buffers[0]));
    static unsigned logged;
    unsigned bit=1u<<program->kind;
    if(!(logged&bit)){
        logged|=bit;
        trace("[Character Render Fix] Stock flat material correction (layout %u, exposure=%u)",
              program->kind,scene[SC_ACTIVE]!=0.f);
    }
    return true;
}

static void end_flat_exposure(const State *s)
{
    game_uniform(s->command,1,SCENE_BIND,s->scene.gpu,s->scene.size);
    game_bind_program(s->command,s->program,s->stages);
}

static void fix_depth(const State *s,unsigned func,bool read_only)
{
    uint8_t depth[sizeof(s->depth_mode)];
    copy_bytes(depth,s->depth_mode,sizeof(depth));
    if(read_only) depth[1]=0;
    depth[2]=func;
    game_depth_state(s->command,depth);
}

static const float fix_alpha_params[8] __attribute__((aligned(256)))={0.5f,0,0,0,1.f};
static const float fix_alpha_reject[4] __attribute__((aligned(256)))={0};
static const float fix_alpha_scale[4] __attribute__((aligned(256)))={0,0,0,1.f};

static unsigned fix_cutout_pass(const State *s,const struct FixProgram *program,
                                const DrawGeometry *draw,unsigned scene)
{
    if(!s->depth_test || !s->depth || !s->depth_mode[1] || s->stencil || !draw->indices || !draw->vertices)
        return 0;
    if(s->colors==0 && s->depth_mode[2]==4 && s->width && s->height &&
       program->original && program->kind==FIX_ALPHA_DEPTH &&
       (fix_tags(s->atlas_slot[0])&TWO_SIDED_OWNERS)){
        unsigned *used=&fix_cutout_count[geometry_frame];
        if(*used<FIX_CUTOUTS)
            fix_cutouts[geometry_frame][(*used)++]=(FixCutout){
                *draw,s->texture_handle[0],s->depth,s->depth_view,s->width,s->height
            };
        return FIX_SIDES;
    }
    if(s->colors==1 && s->color_mask==4 && !s->blend && s->depth_mode[2]==4){
        for(unsigned i=0;i<fix_cutout_count[geometry_frame];i++){
            const FixCutout *cutout=&fix_cutouts[geometry_frame][i];
            if(cutout->depth!=s->depth || cutout->depth_view!=s->depth_view ||
               cutout->width!=s->width || cutout->height!=s->height || !same_draw(&cutout->geometry,draw)) continue;
            fix_depth(s,3,true); // Equal to the texel-aware camera depth.
            static bool logged;
            if(!logged){logged=true;trace("[Character Render Fix] Matched alpha depth to screen shadow");}
            return FIX_DEPTH|FIX_SIDES;
        }
    }
    if(s->colors || !program->alpha_caster || scene!=geometry_scene || s->stages!=3) return 0;
    unsigned previous=geometry_frame^1;
    for(unsigned i=0;i<fix_cutout_count[previous];i++){
        const FixCutout *cutout=&fix_cutouts[previous][i];
        unsigned slot=cutout->albedo&0xFFFFF;
        if(cutout->depth==s->depth || !(fix_tags(slot)&PLAYER_CUTOUT) || !same_draw(&cutout->geometry,draw)) continue;
        game_bind_program(s->command,program->alpha_caster,s->stages);
        game_texture(s->command,1,0,cutout->albedo);
        game_uniform(s->command,1,1,(uintptr_t)fix_alpha_params,sizeof(fix_alpha_params));
        game_uniform(s->command,1,2,(uintptr_t)fix_alpha_reject,sizeof(fix_alpha_reject));
        game_uniform(s->command,1,4,(uintptr_t)fix_alpha_scale,sizeof(fix_alpha_scale));
        static bool logged;
        if(!logged){logged=true;trace("[Character Render Fix] Applied albedo alpha to a shadow caster");}
        return FIX_CASTER|FIX_SIDES;
    }
    return 0;
}

static unsigned begin_render_fix(const State *s,const struct FixProgram *program,
                                 const DrawGeometry *draw,unsigned scene,bool translucent)
{
    if(!scene) return 0;
    unsigned flags=fix_cutout_pass(s,program,draw,scene);
    bool flat=program->original && program->kind==FIX_FLAT && !s->blend && s->colors==1;
    bool sides=translucent || (flags&FIX_SIDES) || is_two_sided_geometry(s,flat,draw);
    flags&=~FIX_SIDES;
    if(bind_two_sided(s,sides)) flags|=FIX_SIDES;
    if(translucent){
        if(s->blend_destination==2){
            uint8_t blend[sizeof(s->blend_mode)];
            copy_bytes(blend,s->blend_mode,sizeof(blend));
            blend[2]=6; // One minus source alpha.
            game_blend(s->command,blend);
            flags|=FIX_BLEND;
        }
        if(s->depth_mode[2]==4){
            fix_depth(s,2,false); // Less, so quantized ties keep the opaque surface.
            flags|=FIX_DEPTH;
        }
        static unsigned logged;
        unsigned bit=1u<<program->kind;
        if(!(logged&bit)){
            logged|=bit;
            trace("[Character Render Fix] Translucent equipment (t%u, blend=%u depth=%u)",
                  program->kind==FIX_BLEND_QUEST,!!(flags&FIX_BLEND),!!(flags&FIX_DEPTH));
        }
    }
    return flags;
}

static void end_render_fix(const State *s,unsigned flags)
{
    if(flags&FIX_CASTER){
        const unsigned bindings[]={1,2,4};
        for(unsigned i=0;i<sizeof(bindings)/sizeof(*bindings);i++){
            unsigned slot=bindings[i];
            game_uniform(s->command,1,slot,s->game_color[slot].gpu,s->game_color[slot].size);
        }
        game_texture(s->command,1,0,s->texture_handle[0]);
        game_bind_program(s->command,s->program,s->stages);
    }
    if(flags&FIX_BLEND) game_blend(s->command,s->blend_mode);
    if(flags&FIX_DEPTH) game_depth_state(s->command,s->depth_mode);
    if(flags&FIX_SIDES) game_polygon(s->command,s->polygon);
}
