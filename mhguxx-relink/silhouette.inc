// Ordinary outlines have three independent coverage channels. The shared
// occluded silhouette uses a separate target for subject and monster coverage.
typedef uintptr_t (*GetNvnProc)(uintptr_t,const char *);
static GetNvnProc silhouette_proc;
static uintptr_t silhouette_device;
static void (*set_pool)(uintptr_t,uintptr_t);
static void (*clear_mask)(uintptr_t,int,const float *,unsigned);
static void (*mask_barrier)(uintptr_t,unsigned);
static unsigned mask_width,mask_height,visible_channels,subject_channels,hidden_channels;
static unsigned glow_sources;
static unsigned captured_occluders, observed_monsters, shadow_subjects, watched_monsters;
enum { OBS_HUNTER=1, OBS_MONSTERS=MASK_MONSTER_OWNER|MASK_SMALL_MONSTER_OWNER, OBS_COMPOSITE=128, OBS_FIELD=256 };
static unsigned contour_status, frame_status;
static bool source_preview;
enum {
    COMPLETE_MASK=1, MONSTER_MASK=2,
    HUNTER_MASK=1, WEAPON_MASK=2, PALICO_MASK=4,
    HIDDEN_TEXTURE_INDEX=256, DEPTH_TEXTURE_INDEX=257, VISIBLE_TEXTURE_INDEX=258, MOD_TEXTURE_INDEX=262, DEPTH_EQUAL=3
};
static uintptr_t source_depth,source_color;
static RegisterTexture register_mask_texture;
static float composite_uniforms[128][64] __attribute__((aligned(256)));
static uint64_t descriptor_pool[64],visible_texture[64],hidden_texture[64];
static Fragment composite_fragment,line_fragment;
static struct {uintptr_t original; bool preview,line_ready; uint8_t object[192],line[192] __attribute__((aligned(16)));} composites[16];
static unsigned composite_count;
// Program objects outlive the temporary shader wrappers used during loading.
// Keep just the sampled texture masks for the lifetime of this program set.
static struct MaskSlots {
    uint32_t program;
    uint8_t slots,flat[FLAT_VARIANTS],blend;
} *mask_slots;
_Static_assert(PROGRAMS<=255 && sizeof(*mask_slots)==8,"Program map must stay compact");
static unsigned mask_limit;
static void draw_elements(uintptr_t,const DrawGeometry *,bool);

static void remember_pool(uintptr_t command,uintptr_t pool)
{
    State *s=state_for(command);
    if(s) s->texture_pool=pool;
    set_pool(command,pool);
}

static bool hook_texture_pool(void){return set_pool!=NULL;}

enum ContourUniform {
    MASK_INV_WIDTH, MASK_INV_HEIGHT, MASK_LINE_WIDTH, MASK_LINE_ALPHA,
    MASK_LINE_RGB, MASK_HIDDEN_ALPHA=7, MASK_HIDDEN_WIDTH, MASK_HIDDEN_RGB, MASK_LINE_CHANNELS=12, MASK_GLOW_ALPHA=15, MASK_GLOW_RADIUS, MASK_GLOW_RGB, MASK_REJECT_UNSELECTED=32,
};

static uint64_t mask_uniform(unsigned reg,unsigned word)
{
    return CB(U64(0x4C98000000070000),reg,0,AO_CBUF,word);
}

static uint64_t sample_visibility(unsigned reg,unsigned x,unsigned y)
{
    // TEXS.LZ RGB on binding 3. The third component uses the second destination.
    return U64(0xD84000E000070000)|((uint64_t)(reg+2)<<28)|((uint64_t)y<<20)|(x<<8)|reg;
}

#include "bloom.inc"

// Independent resources, allocated once on first use. Published pools are
// never relocated or freed while queued GPU commands could still refer to them.
enum { TARGET_BUDGET=14*1024*1024, DESCRIPTOR_BYTES=0x10000 };
typedef struct {
    uint64_t pool[64];
    void *allocation;
    bool attempted,ready;
} TargetPool;
static TargetPool visible_pool,hidden_pool,bloom_pool,mod_pool;
static uint64_t mod_texture[64];
static unsigned mod_size;
static bool hidden_rgb;
static unsigned hidden_size,bloom_stride,bloom_w,bloom_h;
static struct {
    void (*mp_defaults)(void *),(*tx_defaults)(void *);
    void (*mp_device)(void *,uintptr_t),(*tx_device)(void *,uintptr_t);
    void (*mp_storage)(void *,void *,unsigned),(*tx_storage)(void *,void *,uintptr_t);
    void (*tx_size)(void *,int,int),(*tx_format)(void *,int),(*tx_flags)(void *,int);
    unsigned (*required)(void *);
    int (*mp_init)(void *,const void *),(*tx_init)(void *,const void *);
    int (*dp_init)(void *,void *,uintptr_t,int);
    void (*mp_end)(void *),(*tx_end)(void *);
} targets_api;

static bool resolve_targets(void)
{
#define GET(field,name) targets_api.field=(__typeof__(targets_api.field))silhouette_proc(silhouette_device,"nvn" name)
    GET(mp_defaults,"MemoryPoolBuilderSetDefaults");
    GET(mp_device,"MemoryPoolBuilderSetDevice");
    GET(mp_storage,"MemoryPoolBuilderSetStorage");
    GET(mp_init,"MemoryPoolInitialize");
    GET(mp_end,"MemoryPoolFinalize");
    GET(tx_defaults,"TextureBuilderSetDefaults");
    GET(tx_device,"TextureBuilderSetDevice");
    GET(tx_format,"TextureBuilderSetFormat");
    GET(tx_flags,"TextureBuilderSetFlags");
    GET(tx_size,"TextureBuilderSetSize2D");
    GET(tx_storage,"TextureBuilderSetStorage");
    GET(required,"TextureBuilderGetStorageSize");
    GET(tx_init,"TextureInitialize");
    GET(tx_end,"TextureFinalize");
    GET(dp_init,"TexturePoolInitialize");
#undef GET
    clear_mask=(__typeof__(clear_mask))silhouette_proc(silhouette_device,"nvnCommandBufferClearColor");
    mask_barrier=(__typeof__(mask_barrier))silhouette_proc(silhouette_device,"nvnCommandBufferBarrier");
    register_mask_texture=(RegisterTexture)silhouette_proc(silhouette_device,"nvnTexturePoolRegisterTexture");
    return targets_api.mp_defaults && targets_api.mp_device && targets_api.mp_storage && targets_api.mp_init &&
           targets_api.tx_defaults && targets_api.tx_device && targets_api.tx_format && targets_api.tx_flags &&
           targets_api.tx_size && targets_api.tx_storage && targets_api.required && targets_api.tx_init &&
           targets_api.dp_init && clear_mask && mask_barrier && register_mask_texture && hook_texture_pool();
}

static void target_builder(void *builder,unsigned w,unsigned h,unsigned format)
{
    targets_api.tx_defaults(builder);
    targets_api.tx_device(builder,silhouette_device);
    targets_api.tx_size(builder,w,h);
    targets_api.tx_format(builder,format);
    targets_api.tx_flags(builder,8);
}

static unsigned target_bytes(void *builder)
{
    unsigned bytes=targets_api.required(builder);
    return bytes<=TARGET_BUDGET?(bytes+4095)&~4095u:0;
}

static bool make_targets(TargetPool *t,void *builder,unsigned stride,unsigned prefix,
                         void *first,void *second,const char *name)
{
    unsigned bytes=prefix+stride*(second?2:1);
    uint64_t mb[16]={0};
    void *mem=gpu_alloc(bytes+4095);
    if(mem){
        targets_api.mp_defaults(mb);
        targets_api.mp_device(mb,silhouette_device);
        targets_api.mp_storage(mb,(void *)(((uintptr_t)mem+4095)&~(uintptr_t)4095),bytes);
        if(targets_api.mp_init(t->pool,mb)){
            targets_api.tx_storage(builder,t->pool,prefix);
            if(targets_api.tx_init(first,builder)){
                if(second)targets_api.tx_storage(builder,t->pool,prefix+stride);
                if(second?targets_api.tx_init(second,builder):
                   (!prefix || targets_api.dp_init(descriptor_pool,t->pool,0,512))){
                    t->allocation=mem;
                    t->ready=true;
                    trace("[Anime Toon] %s storage %u bytes (heap %u)",name,bytes,bytes+4095);
                    return true;
                }
                if(!targets_api.tx_end)goto failed;
                targets_api.tx_end(first);
            }
            if(!targets_api.mp_end)goto failed;
            targets_api.mp_end(t->pool);
        }
        gpu_free(mem,bytes+4095);
    }
failed:
    trace("[Anime Toon] Could not initialize %s storage (%u bytes)",name,bytes);
    return false;
}

static bool init_mask(unsigned width,unsigned height)
{
    if(visible_pool.attempted)return visible_pool.ready && width==mask_width && height==mask_height;
    if(!silhouette_proc || !main_text || width<640 || height<360 || width>1920 || height>1080)return false;
    visible_pool.attempted=true;
    if(!resolve_targets())return false;
    uint64_t builder[32]={0};
    target_builder(builder,width,height,0x25);
    unsigned visible=target_bytes(builder);
    if(!visible || visible>TARGET_BUDGET-DESCRIPTOR_BYTES)return false;
    if(!make_targets(&visible_pool,builder,visible,DESCRIPTOR_BYTES,visible_texture,0,"Contour"))return false;
    register_mask_texture(object_addr(descriptor_pool),VISIBLE_TEXTURE_INDEX,object_addr(visible_texture),0);
    mask_width=width; mask_height=height;
    // Use the same combined budget and the same 4x / 8x choice as v9.2.1,
    // independently of which effect the player enables first.
    unsigned available=TARGET_BUDGET-DESCRIPTOR_BYTES-visible;
    // Keep a separate one-channel source for character effects. This is
    // only allocated on the first actual mod draw, never for stock armor.
    targets_api.tx_format(builder,1);
    mod_size=target_bytes(builder);
    // Budget the optional R8 separately so an inactive effect never reduces
    // the existing 4x bloom to 8x at 1080p.
    if(mod_size>2560*1024)mod_size=0;
    // When targeted outlines are active, B stores visible rejected subjects
    // for the occlusion pass. Other runs retain the two-channel allocation.
    hidden_rgb=atx_outline && visible<=available && available-visible>=visible/8;
    targets_api.tx_format(builder,hidden_rgb?0x25:0x0D);
    hidden_size=target_bytes(builder);
    if(hidden_size>available)hidden_size=0;
    available-=hidden_size;
    targets_api.tx_format(builder,0x25);
    for(unsigned scale=4;scale<=8;scale*=2){
        unsigned w=(width+scale-1)/scale,h=(height+scale-1)/scale;
        targets_api.tx_size(builder,w,h);
        unsigned bytes=target_bytes(builder);
        if(!bytes || bytes>available/2)continue;
        bloom_w=w; bloom_h=h; bloom_stride=bytes;
        break;
    }
    trace("[Anime Toon] Prepared contour targets (%ux%u, %u bytes)",width,height,visible+hidden_size);
    return true;
}

static bool ensure_mod_mask(void)
{
    if(mod_pool.attempted || !mod_size)return mod_pool.ready;
    mod_pool.attempted=true;
    uint64_t builder[32]={0};
    target_builder(builder,mask_width,mask_height,1);
    if(!make_targets(&mod_pool,builder,mod_size,0,mod_texture,0,"Mod hunter mask"))return false;
    register_mask_texture(object_addr(descriptor_pool),MOD_TEXTURE_INDEX,object_addr(mod_texture),0);
    return true;
}

static bool ensure_hidden(void)
{
    if(hidden_pool.attempted || !hidden_size)return hidden_pool.ready;
    hidden_pool.attempted=true;
    uint64_t builder[32]={0};
    target_builder(builder,mask_width,mask_height,hidden_rgb?0x25:0x0D);
    if(!make_targets(&hidden_pool,builder,hidden_size,0,hidden_texture,0,"Occlusion"))return false;
    register_mask_texture(object_addr(descriptor_pool),HIDDEN_TEXTURE_INDEX,object_addr(hidden_texture),0);
    return true;
}

static bool ensure_bloom(void)
{
    if(bloom_pool.attempted || !bloom_stride)return bloom_pool.ready;
    bloom_pool.attempted=true;
    uint64_t builder[32]={0};
    target_builder(builder,bloom_w,bloom_h,0x25);
    if(!make_targets(&bloom_pool,builder,bloom_stride,0,bloom_textures[0],bloom_textures[1],"Bloom"))return false;
    for(unsigned i=0;i<2;i++)register_mask_texture(object_addr(descriptor_pool),BLOOM_PING_ID+i,object_addr(bloom_textures[i]),0);
    bloom_width=bloom_w; bloom_height=bloom_h;
    return true;
}
static void update_silhouette_frame(void)
{
    __atomic_store_n(&contour_status,frame_status,__ATOMIC_RELEASE);
    if(__atomic_load_n(&atx_active,__ATOMIC_ACQUIRE))atx_frame();
    glow_sources=0;
    captured_occluders=0; visible_channels=0; subject_channels=0; hidden_channels=0;
    source_depth=0; source_color=0; source_preview=false;
    // Use actual camera draws. Network IDs, entity order, distance to a
    // monster's pivot and the number of other players aren't visibility tests.
    // Last frame only schedules the extra subject draws; both masks are
    // cleared on first use and must be present in THIS frame to composite.
    unsigned enabled=__atomic_load_n(&silhouette_owners,__ATOMIC_ACQUIRE);
    const uint8_t *gc=main_text?guest_ptr(LD32(main_text+0x188CA48)):0;
    unsigned scene=enabled && gc && gc[0x48]!=255?active_scene():0;
    watched_monsters=scene?OBS_MONSTERS:0;
    shadow_subjects=scene && scene==scene_key && observed_monsters?enabled:0;
    observed_monsters=0;
    frame_status=scene?OBS_FIELD:0;
}

// Texture bindings survive program changes. Count only slots actually
// sampled by this fragment when distinguishing actor meshes from effects.
static unsigned mask_index(uintptr_t program)
{
    return ((program>>4)*2654435761u>>16)&mask_limit;
}

static void index_mask_program(uintptr_t program,const uint32_t *fs,unsigned size)
{
    if(!mask_slots)return;
    const uint32_t *ctl=guest_ptr(fs[24]);
    const uint64_t *code=guest_ptr(fs[22]);
    unsigned end=ctl[0x700/4]/8,slots=0;
    if(end>size/8)return;
    for(unsigned op=0;word_offset(op)<end;op++){
        uint64_t w=code[word_offset(op)];
        if((w&U64(0xF600000000000000))!=U64(0xD000000000000000) &&
           (w&U64(0xFC38000000000000))!=U64(0xC038000000000000))continue;
        unsigned handle=(w>>36)&8191;
        if(handle>=8 && handle<=14 && !(handle&1))slots|=1u<<((handle-8)/2);
    }
    unsigned index=mask_index(program);
    while(mask_slots[index].program && mask_slots[index].program!=program)
        index=(index+1)&mask_limit;
    mask_slots[index]=(struct MaskSlots){.program=program,.slots=slots};
}

static struct MaskSlots *lookup_program(uintptr_t program)
{
    if(!program || !mask_slots)return 0;
    unsigned index=mask_index(program);
    while(mask_slots[index].program){
        if(mask_slots[index].program==program)return &mask_slots[index];
        index=(index+1)&mask_limit;
    }
    return 0;
}

// Store one-based indices in the padding of the existing texture-use table.
// Retain the scan if the optional allocation failed.
static const Program *flat_program(uintptr_t program,FlatVariant kind)
{
    if(mask_slots){
        const struct MaskSlots *record=lookup_program(program);
        unsigned id=record?record->flat[kind]:0;
        return id?&programs[kind][id-1]:0;
    }
    for(unsigned i=0;i<program_count[kind];i++)
        if(programs[kind][i].original==program)return &programs[kind][i];
    return 0;
}

static unsigned mask_sampled_slots(uintptr_t program)
{
    const struct MaskSlots *record=lookup_program(program);
    if(record)return record->slots;
    if(!mask_slots && program && (flat_program(program,WORLD_FLAT) || flat_program(program,SAVE_PREVIEW_FLAT)))return 1;
    return 0;
}

static void bind_contour_target(const State *s,uint32_t target,unsigned existing,unsigned channels)
{
    game_targets(s->command,1,&target,0,s->depth,s->depth_view);
    if(!existing){
        const float white[4]={1,1,1,1};
        clear_mask(s->command,0,white,15);
    }
    uint8_t writes[4]={(uint8_t)channels};
    game_channels(s->command,writes);
}

// A mesh may bind its albedo at slot zero in the screen shadow pass
// and a different (or shared) texture in its lit pass. Only carry a tag
// across an exact geometry match on this frame and camera attachment.
static struct {
    DrawGeometry geometry;
    unsigned frame, owner, slot, token;
    uintptr_t depth;
} mask_geometry[256];

static unsigned material_token(unsigned slot)
{
    const AtxNode *n=atx_cache?atx_cache->live[slot]:0;
    return n?n->m.token:0;
}
static void capture_contour(const State *s,const DrawGeometry *draw,bool with_base,unsigned draw_flags)
{
    unsigned visible=__atomic_load_n(&outline_owners,__ATOMIC_ACQUIRE);
    unsigned hidden=shadow_subjects;
    unsigned observe=atx_features&(ATX_FRAMES|ATX_DRAWS|ATX_OUTLINE)?MODEL_OWNERS|OBS_MONSTERS:0;
    if(!(visible|hidden|watched_monsters|observe) || !composite_count || !s || !s->depth_test || s->stencil ||
       s->blend || s->colors!=1 || !s->depth || !s->color_target ||
       !s->blend_mode[5] || !s->color_mode[1] || s->width<640 || s->height<360) return;
    unsigned key=geometry_bucket(draw);
    if(s->color_mask!=15){
        unsigned slot=s->atlas_slot[0];
        if((watched_monsters || observe) && s->color_mask==4 && s->depth_mode[1] &&
           draw->indices && draw->vertices && slot && slot<REGISTER_SLOTS &&
           mask_owner[slot] && (mask_sampled_slots(s->program)&1)){
            mask_geometry[key].geometry=*draw;
            mask_geometry[key].owner=mask_owner[slot];
            mask_geometry[key].slot=slot;
            mask_geometry[key].token=material_token(slot);
            mask_geometry[key].depth=s->depth;
            mask_geometry[key].frame=ao_frame;
        }
        return;
    }
    if(source_depth && (source_depth!=s->depth || source_color!=s->color_target)) return;

    unsigned owners[4], touched=0;
    for(unsigned i=0;i<4;i++){
        unsigned slot=s->atlas_slot[i];
        owners[i]=slot<REGISTER_SLOTS?mask_owner[slot]:0;
        touched|=owners[i];
    }
    unsigned occluders=watched_monsters;
    unsigned geometry_owner=0;
    if((watched_monsters || observe) && mask_geometry[key].frame==ao_frame &&
       mask_geometry[key].owner==mask_owner[mask_geometry[key].slot] &&
       mask_geometry[key].token==material_token(mask_geometry[key].slot) &&
       mask_geometry[key].depth==s->depth && same_draw(&mask_geometry[key].geometry,draw))
        geometry_owner=mask_geometry[key].owner;
    if(!((touched|geometry_owner) & (visible|hidden|occluders|observe))) return;
    unsigned scene=active_scene();
    bool preview=!scene && (visible || observe) && flat_program(s->program,SAVE_PREVIEW_FLAT);
    if(preview && !observe){
        unsigned slot=__atomic_load_n(&parameter_slot,__ATOMIC_ACQUIRE);
        if(parameters[slot][SO_LINE_OPACITY]<=0.f) return;
    }
    unsigned depth_slot=depth_texture_slot(s);
    if(!depth_slot || (!preview && !is_world_depth(s,scene,depth_slot))) return;
    unsigned used=mask_sampled_slots(s->program), owner=0;
    for(unsigned i=0;i<4;i++)
        if(used&(1u<<i)) owner|=owners[i];
    if(geometry_owner && (!owner || (owner&geometry_owner))) owner=geometry_owner;
    // Multiple sampled monster textures can belong to either size class.
    // Never use a mixed character/monster draw as an occluder.
    if(!owner || ((owner & ~OBS_MONSTERS) && (owner&(owner-1)))) return;
    unsigned channel=atx_owner(owner);
    bool matched=false,is_mod=false;
    if(observe)atx_drawn|=channel;
    // Never identify a model from a texture left bound but not sampled.
    // Prefer the first sampled albedo. Geometry is only a fallback.
    unsigned source=0;
    for(unsigned i=0;i<4;i++)if((used&(1u<<i)) && owners[i]==owner){
        source=s->atlas_slot[i];break;
    }
    if(!source && geometry_owner==owner)source=mask_geometry[key].slot;
    if(source){
        is_mod=mod_hunter[source]!=0;
        if(observe)matched=atx_observe(source,channel,draw_flags|(preview?ATX_PREVIEW:0));
    }
    if(channel==ATX_OTHER && !(owner&occluders))return;
    if(owner&occluders){
        observed_monsters|=owner;
        frame_status|=owner;
        if(!hidden) return;
    }
    const float *opt=parameters[__atomic_load_n(&parameter_slot,__ATOMIC_ACQUIRE)];
    bool monster=(owner&occluders)!=0;
    bool complete=(owner&hidden)!=0;
    bool effects=!preview && is_mod && owner==PLAYER_ALBEDO && (owner&visible) &&
                 (opt[SO_BLOOM]>0.f || opt[SO_GLOW]>0.f);
    bool stroke=atx_custom ? (channel&atx_lines) && (!(channel&atx_filter) || matched) :
                             (owner&visible) && opt[SO_LINE_OPACITY]>0.f;
    if(!(stroke || effects || complete || monster) || !init_mask(s->width,s->height))return;
    if((monster || complete) && !ensure_hidden()){
        if(monster)return;
        complete=false;
    }
    if(effects && !ensure_mod_mask())effects=false;
    if(!(stroke || effects || complete || monster))return;
    uintptr_t cmd=s->command;
    if(!subject_channels && !hidden_channels && !glow_sources){
        source_depth=s->depth;
        source_color=s->color_target;
        source_preview=preview;
    }
    uint8_t depth[8],color[4];
    copy_bytes(depth,s->depth_mode,8);
    copy_bytes(color,s->color_mode,4);
    depth[1]=0;
    color[0]=1;
    const uint8_t zero[8]={0,1,1,1,1,1,1,0};
    game_color(cmd,color);
    game_blend(cmd,zero);
    depth[2]=DEPTH_EQUAL;
    game_depth_state(cmd,depth);
    if(effects){
        bind_contour_target(s,object_addr(mod_texture),glow_sources,1);
        draw_elements(cmd,draw,with_base);
        glow_sources=1;
    }
    // An outline filter must not turn an unselected but visible mesh into
    // an occluded one. Never put a rejected mesh into a selected channel.
    bool reject=complete && !stroke && atx_custom && (atx_filter&channel);
    if(reject && !hidden_rgb)complete=false;
    if(reject && hidden_rgb){
        bind_contour_target(s,object_addr(hidden_texture),hidden_channels,4);
        draw_elements(cmd,draw,with_base);
        hidden_channels|=4;
    }
    if(!subject_channels && !stroke && (complete || (effects && opt[SO_GLOW]>0.f))){
        // A glow-only or hidden-only frame may not populate any RGB line.
        // A full-screen composite must never read the previous frame's mask.
        bind_contour_target(s,object_addr(visible_texture),0,0);
        subject_channels=8;
    }
    if(stroke || (complete && !reject)){
        bind_contour_target(s,object_addr(visible_texture),subject_channels,channel);
        draw_elements(cmd,draw,with_base);
        subject_channels|=channel;
        if(stroke)visible_channels|=channel;
    }
    if(monster || complete){
        if(complete){
            depth[0]=0;
            game_depth_state(cmd,depth);
        }
        unsigned channel=monster?MONSTER_MASK:COMPLETE_MASK;
        bind_contour_target(s,object_addr(hidden_texture),hidden_channels,channel);
        draw_elements(cmd,draw,with_base);
        hidden_channels|=channel;
        if(monster) captured_occluders|=owner;
        if(complete && owner==PLAYER_ALBEDO) frame_status|=OBS_HUNTER;
        static unsigned traced;
        if(!(traced&owner)){
            traced|=owner;
            if(complete) trace("[Anime Toon] Captured occludable %s",owner_name(owner));
            else trace("[Anime Toon] Captured %s monster occluder",
                                 owner==MASK_SMALL_MONSTER_OWNER?"small":"large");
        }
    }
    game_blend(cmd,s->blend_mode);
    game_color(cmd,s->color_mode);
    game_channels(cmd,s->channel_mode);
    game_depth_state(cmd,s->depth_mode);
    game_targets(cmd,1,&s->color_target,s->color_view?&s->color_view:0,s->depth,s->depth_view);
}

static uint64_t sample_camera_depth(unsigned reg,unsigned x,unsigned y)
{
    return sample_depth(reg,x,y)+(U64(2)<<36); // Texture binding 2.
}

static void contour_neighbor(uint64_t *out,unsigned *n,unsigned side)
{
    const uint64_t xs[]={ADD(11,4,6),SUB(11,4,6),MOV(11,4),MOV(11,4)};
    const uint64_t ys[]={MOV(12,5),MOV(12,5),ADD(12,5,7),SUB(12,5,7)};
    emit(out,n,xs[side]);
    emit(out,n,ys[side]);
    emit(out,n,SAT(11,11));
    emit(out,n,SAT(12,12));
}

static void shade_contours(uint64_t *out,unsigned *n,bool line_only)
{
#define E(w) emit(out,n,(w))
    E(mask_uniform(16,MASK_INV_WIDTH));
    E(mask_uniform(17,MASK_INV_HEIGHT));
    E(IPA(4,0x70)); E(IPA(5,0x74)); E(MUL(4,4,16)); E(MUL(5,5,17));
    E(IADD(10,255,1.f));
    E(mask_uniform(0,MASK_LINE_RGB)); E(mask_uniform(1,MASK_LINE_RGB+1)); E(mask_uniform(2,MASK_LINE_RGB+2));
    E(MOV(3,255));

    E(mask_uniform(18,MASK_LINE_ALPHA));
    unsigned skip_line=0;
    if(!line_only){E(CMP(2,0,18,255)); skip_line=*n; E(NOP);}
    E(mask_uniform(30,MASK_LINE_WIDTH)); E(MUL(6,16,30)); E(MUL(7,17,30));
    if(line_only){
        // Most pixels have no neighbouring model at all. With all four
        // samples white, depth rejection cannot produce any stroke.
        E(MOV(28,255));
        for(unsigned side=0;side<4;side++){
            contour_neighbor(out,n,side);
            unsigned base=32+side*3;
            E(sample_visibility(base,11,12));
            for(unsigned c=0;c<3;c++){
                E(SUB(base+c,10,base+c));
                E(MAX(28,28,base+c));
            }
        }
        E(CMP(2,0,28,255)); E(PRED(EXIT,0));
    }
    E(sample_visibility(19,4,5)); E(sample_camera_depth(29,4,5));
    for(unsigned c=0;c<3;c++) E(MOV(22+c,255));
    E(IADD(31,255,0.003f));
    for(unsigned side=0;side<4;side++){
        contour_neighbor(out,n,side);
        if(!line_only)E(sample_visibility(13,11,12));
        E(sample_camera_depth(30,11,12)); E(SUB(30,30,29));
        // Leave closer terrain or other models clear at the expanded edge.
        E(CMP(4,0,30,31));
        for(unsigned c=0;c<3;c++){
            unsigned coverage=line_only?32+side*3+c:13+c;
            if(!line_only)E(SUB(coverage,10,coverage));
            E(PRED(MOV(coverage,255),0));
            E(MAX(22+c,22+c,coverage));
        }
    }
    // Evaluate each edge with its own coverage and apply the stroke opacity once.
    for(unsigned c=0;c<3;c++){
        E(MUL(22+c,19+c,22+c));
        E(mask_uniform(30,MASK_LINE_CHANNELS+c)); E(MUL(22+c,22+c,30));
    }
    E(MAX(3,22,23)); E(MAX(3,3,24)); E(MUL(3,3,18));
    if(line_only)return;
    finish_skip(out,*n,skip_line);

    // The visible mask is white outside the hunter. Accumulate a soft halo
    // from three staggered rings, behind the ordinary stroke, never through
    // closer geometry. A uniform branch avoids all taps when disabled.
    E(mask_uniform(18,MASK_GLOW_ALPHA)); E(CMP(2,0,18,255));
    unsigned skip_glow=*n; E(NOP);
    // Binding 4 is the mod-only R8 coverage, independent of outline policy.
    E(sample_depth(19,4,5)+(U64(6)<<36)); E(sample_camera_depth(29,4,5));
    E(mask_uniform(30,MASK_GLOW_RADIUS));
    E(MUL(6,16,30)); E(MUL(7,17,30)); E(MOV(22,255));
    E(IADD(31,255,.003f));
    static const float kernel[3][4]={
        {.22f,.0f,.15556f,.15556f},{.509f,.2105f,.2105f,.509f},{1.f,0.f,.7071f,.7071f}};
    for(unsigned ring=0;ring<3;ring++){
        E(MOV(23,255));
        for(unsigned i=0;i<8;i++){
            unsigned j=2*(i&1);
            float dx=kernel[ring][j],dy=kernel[ring][j+1];
            for(unsigned r=0;r<i/2;r++){float t=dx;dx=-dy;dy=t;}
            E(IMUL(11,6,dx)); E(IMUL(12,7,dy));
            E(ADD(11,11,4)); E(ADD(12,12,5)); E(SAT(11,11)); E(SAT(12,12));
            E(sample_depth(13,11,12)+(U64(6)<<36)); E(sample_camera_depth(30,11,12));
            E(SUB(30,30,29)); E(CMP(4,0,30,31));
            E(SUB(13,10,13)); E(PRED(MOV(13,255),0)); E(ADD(23,23,13));
        }
        E(IMUL(23,23,ring==0?.12f:ring==1?.075f:.035f)); E(ADD(22,22,23));
    }
    E(MUL(22,22,19)); E(MUL(22,22,18)); E(SAT(22,22));
    E(SUB(23,10,3)); E(MUL(22,22,23)); E(ADD(23,3,22));
    E(IADD(24,255,.0001f)); E(MAX(24,24,23)); E(RCP(24,24));
    for(unsigned c=0;c<3;c++){
        E(mask_uniform(25,MASK_GLOW_RGB+c)); E(MUL(c,c,3));
        E(FMA(c,25,22,c)); E(MUL(c,c,24));
    }
    E(MOV(3,23)); finish_skip(out,*n,skip_glow);

    E(mask_uniform(25,MASK_HIDDEN_ALPHA)); E(CMP(2,0,25,255)); E(PRED(EXIT,0));
    E(sample_depth(8,4,5)|(U64(4)<<50));
    // R must be outside the subject. G must be inside the visible monster.
    E(SUB(9,10,9)); E(MUL(21,8,9));
    E(CMP(2,0,21,255)); E(PRED(EXIT,0));
    E(mask_uniform(26,MASK_HIDDEN_WIDTH));
    E(MUL(6,16,26)); E(MUL(7,17,26));
    E(IMUL(6,6,0.8f)); E(IMUL(7,7,0.8f));
    E(MOV(14,255)); E(MOV(15,255));
    for(unsigned band=0;band<2;band++){
        unsigned stroke=14+band;
        for(unsigned side=0;side<4;side++){
            contour_neighbor(out,n,side);
            E(sample_visibility(19,11,12));
            E(sample_visibility(27,11,12)-(U64(4)<<36)); // Subject, monster, excluded visible subject.
            E(MAX(13,27,28)); E(SUB(13,10,13));
            E(mask_uniform(27,MASK_REJECT_UNSELECTED));
            E(SUB(29,10,29)); E(MUL(29,29,27)); E(SUB(29,10,29)); E(MUL(13,13,29));
            // Visible subject coverage wins, even if the monster was submitted first.
            for(unsigned c=0;c<3;c++) E(SUB(19+c,10,19+c));
            E(MAX(19,19,20)); E(MAX(19,19,21)); E(SUB(19,10,19));
            E(MUL(13,13,19)); E(MAX(stroke,stroke,13));
        }
        if(!band){
            // Leave a contrasting outer edge even for a narrow bright line.
            E(IMUL(6,6,1.25f)); E(IMUL(7,7,1.25f));
            E(IMUL(11,16,0.5f)); E(IMUL(12,17,0.5f));
            E(ADD(6,6,11)); E(ADD(7,7,12));
        }
    }
    E(MAX(15,15,14)); E(MUL(15,15,8)); E(MUL(15,15,9)); E(MUL(15,15,25));
    E(CMP(4,0,15,3)); E(PRED(MOV(3,15),0));
    E(IMUL(14,14,1.29f)); E(SAT(14,14));
    // Keep a dark backing derived from the selected line color.
    for(unsigned c=0;c<3;c++){
        const float backing[]={0.06f,0.064f,0.10f};
        E(IMUL(21,14,1.f-backing[c])); E(IADD(21,21,backing[c]));
        E(mask_uniform(22,MASK_HIDDEN_RGB+c)); E(MUL(22,22,21));
        E(PRED(MOV(c,22),0));
    }
#undef E
}

// Recomp's code signature for the final menu blit excludes the constant
// payload and includes the command schedule. Match it before reusing its quad.
static bool is_menu_resolve(const uint64_t *code,unsigned size)
{
    if(size<0xa0 || size>0x400) return false;
    unsigned limit=(size-0x80)/8, i=0;
    for(;i<limit;i++){
        if(!(i&3)) continue;
        uint64_t word=code[16+i];
        if((word&U64(0xFFF0000000000000))==U64(0xE240000000000000) &&
           ((word>>20)&0xffffff)==0xfffff8 && i>1){i++;break;}
        if(!word && i>4){i++;break;}
    }
    uint64_t h=U64(0x84222325CBF29CE4)^i;
    for(unsigned j=0;j<16+i;j++){
        h=(h^code[j])*U64(0x9E3779B97F4A7C15);
        h^=h>>29;
    }
    return (h^(h>>32))==U64(0x39BB9565677735A6);
}

static void prepare_silhouette_program(InitProgram init,SetShaders set,uintptr_t device,const uint32_t *vs,
                                       const uint32_t *fs,unsigned size,uintptr_t original)
{
    bool grade=scene_program_count && scene_programs[scene_program_count-1].program==original &&
               scene_programs[scene_program_count-1].kind==SCENE_GRADE;
    const uint64_t *stock=guest_ptr(fs[22]);
    bool menu=!grade && is_menu_resolve(stock,size);
    if((!grade && !menu) || composite_count==sizeof(composites)/sizeof(*composites) || !shader_bytes(vs)) return;
    Fragment *f=&composite_fragment;
    if(!f->control[0x700/4]){
        copy_bytes(f->code,stock,128);
        unsigned n=0;
        shade_contours(f->code,&n,false);
        if(!finish_shader(f->code,f->control,FS_BYTES,n,stock,guest_ptr(fs[24]),size)) return;
    }
    uintptr_t obj=(uintptr_t)composites[composite_count].object;
    uint64_t stages[]={vs[22],vs[24],(uintptr_t)f->code,(uintptr_t)f->control};
    if(init(obj,device) && set(obj,2,stages)){
        // Most frames only need the depth-aware four-neighbour outline.
        // Keep the full shader as a fallback and for edge glow or occlusion.
        Fragment *line=&line_fragment;
        if(!line->control[0x700/4]){
            copy_bytes(line->code,stock,128);
            unsigned n=0;
            shade_contours(line->code,&n,true);
            finish_shader(line->code,line->control,FS_BYTES,n,stock,guest_ptr(fs[24]),size);
        }
        if(line->control[0x700/4]){
            uintptr_t id=(uintptr_t)composites[composite_count].line;
            stages[2]=(uintptr_t)line->code;
            stages[3]=(uintptr_t)line->control;
            composites[composite_count].line_ready=init(id,device) && set(id,2,stages);
        }
        if(grade) make_bloom(composite_count,init,set,device,vs,fs,size);
        composites[composite_count].original=original;
        composites[composite_count++].preview=menu;
    }
}

// One pass per distinct style, sharing the depth-aware line shader and RGB mask.
// Identical strokes blend once even where two outlines intersect.
static unsigned prepare_strokes(float *first,unsigned visible)
{
    unsigned passes=0,keys[3];
    for(unsigned c=0;c<3;c++)if(visible&(1u<<c)){
        const AtxLine *line=atx_style.line+c;
        unsigned p=0;
        for(;p<passes;p++){
            const AtxLine *other=atx_style.line+keys[p];
            if(line->width_px==other->width_px && line->opacity==other->opacity && line->rgb==other->rgb)break;
        }
        float *dst=p?atx_uniforms[p-1][ao_frame%128]:first;
        if(p==passes){
            keys[passes++]=c;
            if(p){
                dst[MASK_INV_WIDTH]=first[MASK_INV_WIDTH];dst[MASK_INV_HEIGHT]=first[MASK_INV_HEIGHT];
                dst[MASK_GLOW_ALPHA]=dst[MASK_HIDDEN_ALPHA]=0.f;
            }
            dst[MASK_LINE_WIDTH]=line->width_px;
            dst[MASK_LINE_ALPHA]=line->opacity*.01f;
            for(unsigned k=0;k<3;k++){
                dst[MASK_LINE_RGB+k]=((line->rgb>>(16-8*k))&255)/255.f;
                dst[MASK_LINE_CHANNELS+k]=0.f;
            }
        }
        dst[MASK_LINE_CHANNELS+c]=1.f;
    }
    return passes;
}
static void composite_silhouette(const State *s,int mode,int first,int count)
{
    bool hidden=(hidden_channels&(COMPLETE_MASK|MONSTER_MASK))==(COMPLETE_MASK|MONSTER_MASK);
    if((!hidden && !visible_channels && !glow_sources) || !s || !s->texture_pool || mode!=5 || count!=4 || s->blend || s->depth_test ||
       s->width!=mask_width || s->height!=mask_height || !s->color_target) return;
    for(unsigned i=0;i<composite_count;i++){
        if(composites[i].original!=s->program || composites[i].preview!=source_preview) continue;
        if(source_preview){
            const uint32_t *target=guest_ptr(source_color);
            if(target[-1]!=source_color || target[-3]!=s->atlas_slot[0]) continue;
        }
        uintptr_t cmd=s->command;
        uint8_t color[4];copy_bytes(color,s->color_mode,4);color[0]=1;
        const uint8_t blend[8]={0,5,6,1,2,1,1,0};
        float *params=composite_uniforms[ao_frame%128];
        const float *options=parameters[__atomic_load_n(&parameter_slot,__ATOMIC_ACQUIRE)];
        params[MASK_INV_WIDTH]=1.f/s->width;
        params[MASK_INV_HEIGHT]=1.f/s->height;
        params[MASK_LINE_WIDTH]=options[SO_LINE_WIDTH];
        params[MASK_LINE_ALPHA]=visible_channels?options[SO_LINE_OPACITY]:0.f;
        params[MASK_GLOW_ALPHA]=!source_preview && glow_sources?options[SO_GLOW]:0.f;
        params[MASK_REJECT_UNSELECTED]=(hidden_channels&4)?1.f:0.f;
        params[MASK_GLOW_RADIUS]=options[SO_RADIUS]*s->height/720.f;
        for(unsigned c=0;c<3;c++)params[MASK_GLOW_RGB+c]=options[SO_GLOW_RGB+c];
        params[MASK_HIDDEN_ALPHA]=hidden?options[SO_HIDDEN_OPACITY]:0.f;
        params[MASK_HIDDEN_WIDTH]=options[SO_HIDDEN_WIDTH];
        for(unsigned c=0;c<3;c++){
            params[MASK_LINE_RGB+c]=options[SO_LINE_COLOR+c];
            params[MASK_HIDDEN_RGB+c]=options[SO_HIDDEN_COLOR+c];
            params[MASK_LINE_CHANNELS+c]=!!(visible_channels&(1u<<c));
        }
        unsigned passes=atx_custom?prepare_strokes(params,visible_channels):1;
        bool line_only=composites[i].line_ready && !hidden && params[MASK_GLOW_ALPHA]<=0.f;
        bool contour=params[MASK_LINE_ALPHA]>0.f || params[MASK_GLOW_ALPHA]>0.f || params[MASK_HIDDEN_ALPHA]>0.f;
        bool bloom=!source_preview && bloom_passes[i].ready && options[SO_BLOOM]>0.f &&
                   glow_sources && source_color && source_color!=s->color_target && ensure_bloom();
        if(!contour && !bloom){
            glow_sources=visible_channels=hidden_channels=captured_occluders=0;
            break;
        }
        if(contour)register_mask_texture(object_addr(descriptor_pool),DEPTH_TEXTURE_INDEX,source_depth,0);
        mask_barrier(cmd,0x1F);
        set_pool(cmd,object_addr(descriptor_pool));
        uint64_t sampler=s->texture_handle[0]&~U64(0xFFFFF);
        if(bloom){
            game_texture(cmd,1,3,sampler|MOD_TEXTURE_INDEX);
            render_bloom(s,mode,first,count,i,params,options,color);
        }
        game_texture(cmd,1,3,sampler|VISIBLE_TEXTURE_INDEX);
        if(!line_only)game_texture(cmd,1,4,sampler|(glow_sources?MOD_TEXTURE_INDEX:VISIBLE_TEXTURE_INDEX));
        if(contour){
            if(!line_only)game_texture(cmd,1,1,sampler|(hidden?HIDDEN_TEXTURE_INDEX:VISIBLE_TEXTURE_INDEX));
            game_texture(cmd,1,2,sampler|DEPTH_TEXTURE_INDEX);
            game_bind_program(cmd,(uintptr_t)(line_only?composites[i].line:composites[i].object),3);
            if(!bloom)game_uniform(cmd,1,AO_BIND,(uintptr_t)params,sizeof(composite_uniforms[0]));
            if(!bloom)game_color(cmd,color);
            game_blend(cmd,blend);game_arrays(cmd,mode,first,count);
            if(passes>1){
                if(!line_only && composites[i].line_ready)game_bind_program(cmd,(uintptr_t)composites[i].line,3);
                for(unsigned j=1;j<passes;j++){
                    float *extra=atx_uniforms[j-1][ao_frame%128];
                    game_uniform(cmd,1,AO_BIND,(uintptr_t)extra,sizeof(composite_uniforms[0]));
                    game_arrays(cmd,mode,first,count);
                }
            }
        }
        game_blend(cmd,s->blend_mode);game_color(cmd,s->color_mode);
        game_uniform(cmd,1,AO_BIND,s->ao.gpu,s->ao.size);
        game_bind_program(cmd,s->program,s->stages);
        set_pool(cmd,s->texture_pool);
        if(bloom || !line_only)game_texture(cmd,1,1,s->texture_handle[1]);
        if(contour)game_texture(cmd,1,2,s->texture_handle[2]);
        game_texture(cmd,1,3,s->texture_handle[3]);
        if(!line_only)game_texture(cmd,1,4,s->texture_handle[4]);
        if(hidden) frame_status|=OBS_COMPOSITE;
        static bool logged_glow;
        if(!logged_glow && params[MASK_GLOW_ALPHA]>0.f){
            logged_glow=true;
            trace("[Anime Toon] Hunter edge glow composite %ux%u",s->width,s->height);
        }
        static bool logged_hidden;
        static unsigned logged_visible,logged_occluders;
        if(hidden && !logged_hidden){logged_hidden=true;trace("[Anime Toon] Composited occluded model outer contour");}
        if(hidden && (captured_occluders&~logged_occluders&MASK_SMALL_MONSTER_OWNER))
            trace("[Anime Toon] Composited occluded contour with small monster coverage");
        if(hidden) logged_occluders|=captured_occluders;
        unsigned new_channels=params[MASK_LINE_ALPHA]>0.f?visible_channels&~logged_visible:0;
        if(new_channels){
            if(!logged_visible) trace("[Anime Toon] Composited visible model outer contour");
            if(new_channels&HUNTER_MASK) trace("[Anime Toon] Composited independent hunter outline");
            if(new_channels&WEAPON_MASK) trace("[Anime Toon] Composited independent weapon outline");
            if(new_channels&PALICO_MASK) trace("[Anime Toon] Composited independent Palico outline");
            logged_visible|=new_channels;
        }
        static bool logged_preview;
        if(source_preview && !logged_preview){logged_preview=true;trace("[Anime Toon] Composited save preview outer contour");}
        if(atx_active && params[MASK_LINE_ALPHA]>0.f)atx_composited|=visible_channels;
        glow_sources=visible_channels=hidden_channels=captured_occluders=0;
        break;
    }
}

