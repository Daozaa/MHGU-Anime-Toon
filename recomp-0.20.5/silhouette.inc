// Ordinary outlines have three independent coverage channels. The shared
// occluded silhouette uses a separate target for subject and monster coverage.
typedef uintptr_t (*GetNvnProc)(uintptr_t,const char *);
static GetNvnProc silhouette_proc;
static uintptr_t silhouette_device;
static void (*set_pool)(uintptr_t,uintptr_t);
static void (*clear_mask)(uintptr_t,int,const float *,unsigned);
static void (*mask_barrier)(uintptr_t,unsigned);
static unsigned mask_width,mask_height,visible_channels,hidden_channels;
static unsigned nearby_occluders,captured_occluders;
static bool mask_attempted,source_preview;
enum {
    COMPLETE_MASK=1, MONSTER_MASK=2,
    HUNTER_MASK=1, WEAPON_MASK=2, PALICO_MASK=4,
    HIDDEN_TEXTURE_INDEX=256, DEPTH_TEXTURE_INDEX=257, VISIBLE_TEXTURE_INDEX=258, DEPTH_EQUAL=3
};
static uintptr_t source_depth,source_color;
static RegisterTexture register_mask_texture;
static uint8_t mask_memory[0xE00000] __attribute__((aligned(4096)));
static float composite_uniforms[128][64] __attribute__((aligned(256)));
static uint64_t memory_pool[64],descriptor_pool[64],visible_texture[64],hidden_texture[64];
static Fragment composite_fragment;
static struct {uintptr_t original; bool preview; uint8_t object[192] __attribute__((aligned(16)));} composites[16];
static unsigned composite_count;
static const uint32_t *mask_shader_pairs;
static unsigned mask_shader_pair_count;
static struct { uintptr_t program; unsigned slots; } mask_shader_cache[256];
static void draw_elements(uintptr_t,const DrawGeometry *,bool);

static void remember_pool(uintptr_t command,uintptr_t pool)
{
    State *s=state_for(command);
    if(s) s->texture_pool=pool;
    set_pool(command,pool);
}

void forge_onNvnInit(GetNvnProc get,uintptr_t device,uintptr_t queue)
{
    (void)queue;
    if(!get || !device) return;
    silhouette_proc=get;
    silhouette_device=device;
}

static bool hook_texture_pool(void)
{
    if(set_pool) return true;
    if(!silhouette_proc || !main_text) return false;
    uintptr_t original=silhouette_proc(silhouette_device,"nvnCommandBufferSetTexturePool");
    if(!original) return false;
    for(unsigned off=0x191F700;off<0x191FF00;off+=4){
        uintptr_t *slot=(void *)(main_text+off);
        if(*slot!=original) continue;
        set_pool=(__typeof__(set_pool))original;
        *slot=(uintptr_t)remember_pool;
        return true;
    }
    return false;
}

static bool init_mask(unsigned width,unsigned height)
{
    if(!silhouette_proc || !main_text) return false;
    if(mask_attempted) return width==mask_width && height==mask_height;
    if(width<640 || height<360 || width>1920 || height>1080) return false;
    mask_attempted=true;
    uintptr_t dev=silhouette_device;
#define PROC(type,name) ((type)silhouette_proc(dev,"nvn" name))
    typedef void (*Defaults)(void *);
    typedef void (*BuilderDevice)(void *,uintptr_t);
    typedef void (*Value)(void *,int);
    typedef int (*Init)(void *,const void *);
    typedef void (*PoolStorage)(void *,void *,unsigned);
    typedef void (*TexStorage)(void *,void *,uintptr_t);
    typedef void (*Size)(void *,int,int);
    typedef unsigned (*StorageSize)(void *);
    typedef int (*PoolInit)(void *,void *,uintptr_t,int);
    Defaults mp_defaults=PROC(Defaults,"MemoryPoolBuilderSetDefaults"), tx_defaults=PROC(Defaults,"TextureBuilderSetDefaults");
    BuilderDevice mp_device=PROC(BuilderDevice,"MemoryPoolBuilderSetDevice"),tx_device=PROC(BuilderDevice,"TextureBuilderSetDevice");
    PoolStorage mp_storage=PROC(PoolStorage,"MemoryPoolBuilderSetStorage");
    TexStorage tx_storage=PROC(TexStorage,"TextureBuilderSetStorage");
    Size tx_size=PROC(Size,"TextureBuilderSetSize2D");
    Value tx_format=PROC(Value,"TextureBuilderSetFormat"),tx_flags=PROC(Value,"TextureBuilderSetFlags");
    StorageSize required=PROC(StorageSize,"TextureBuilderGetStorageSize");
    PoolInit dp_init=PROC(PoolInit,"TexturePoolInitialize");
    Init mp_init=PROC(Init,"MemoryPoolInitialize"),tx_init=PROC(Init,"TextureInitialize");
    clear_mask=PROC(__typeof__(clear_mask),"CommandBufferClearColor");
    mask_barrier=PROC(__typeof__(mask_barrier),"CommandBufferBarrier");
    register_mask_texture=PROC(RegisterTexture,"TexturePoolRegisterTexture");
#undef PROC
    if(!mp_defaults || !tx_defaults || !mp_device || !tx_device || !mp_storage || !tx_storage ||
       !tx_size || !tx_format || !tx_flags || !required || !dp_init || !mp_init || !tx_init ||
       !clear_mask || !mask_barrier || !register_mask_texture || !hook_texture_pool()) return false;
    uint64_t builder[32]={0};
    tx_defaults(builder); tx_device(builder,dev); tx_size(builder,width,height);
    tx_format(builder,0x25); tx_flags(builder,8);
    unsigned visible_bytes=required(builder);
    tx_format(builder,0x0D); // RG8 for the shared subject and occluder channels.
    unsigned hidden_bytes=required(builder);
    if(!visible_bytes || !hidden_bytes || visible_bytes>sizeof(mask_memory)-0x10000 ||
       hidden_bytes>sizeof(mask_memory)-0x10000-visible_bytes){
        forge_log_trace("[Anime Toon] Contour target storage unavailable (%ux%u)",width,height);
        return false;
    }
    unsigned hidden_offset=(0x10000+visible_bytes+4095)&~4095u;
    if(hidden_offset>sizeof(mask_memory) || hidden_bytes>sizeof(mask_memory)-hidden_offset) return false;
    uint64_t mb[16]={0};
    mp_defaults(mb); mp_device(mb,dev); mp_storage(mb,mask_memory,sizeof(mask_memory));
    if(!mp_init(memory_pool,mb) || !dp_init(descriptor_pool,memory_pool,0,512)) return false;
    tx_storage(builder,memory_pool,hidden_offset);
    if(!tx_init(hidden_texture,builder)) return false;
    tx_format(builder,0x25);
    tx_storage(builder,memory_pool,0x10000);
    if(!tx_init(visible_texture,builder)) return false;
    register_mask_texture((uintptr_t)descriptor_pool,HIDDEN_TEXTURE_INDEX,(uintptr_t)hidden_texture,0);
    register_mask_texture((uintptr_t)descriptor_pool,VISIBLE_TEXTURE_INDEX,(uintptr_t)visible_texture,0);
    mask_width=width; mask_height=height;
    forge_log_trace("[Anime Toon] Prepared contour targets (%ux%u, %u bytes)",width,height,visible_bytes+hidden_bytes);
    return true;
}

static void update_silhouette_frame(void)
{
    nearby_occluders=0; captured_occluders=0; visible_channels=0; hidden_channels=0;
    source_depth=0; source_color=0; source_preview=false;
    if(!__atomic_load_n(&silhouette_owners,__ATOMIC_ACQUIRE) || !main_text) return;
    const uint32_t *pl=*(const uint32_t **)(main_text+0x1885B58);
    const uint32_t *en=*(const uint32_t **)(main_text+0x1851FE0);
    const uint32_t *gc=*(const uint32_t **)(main_text+0x188CA48);
    if(!pl || !en || !gc || gc[12]>=4) return;
    uintptr_t hunter=pl[7+gc[12]];
    if(!hunter) return;
    unsigned area=*(const uint8_t *)(hunter+0x1054);
    if(!area || area==255) return;
    for(unsigned i=0;i<4;i++)
        if(i!=gc[12] && pl[7+i] && *(const uint8_t *)(pl[7+i]+0x1054)==area) return;
    const float *pos=(const float *)(hunter+0x40);
    for(unsigned i=0;i<10;i++){
        uintptr_t enemy=en[7+i];
        if(!enemy || *(const uint8_t *)(enemy+0x1054)!=area) continue;
        uintptr_t info=*(const uintptr_t *)(enemy+0x1428);
        if(!info) continue;
        unsigned id=*(const uint16_t *)(info+0x1B6);
        if(id==0xFFFF) continue;
        bool small=id>=10000;
        if(small && scenery_enemy(*(const uint32_t *)(enemy+0xB5F0)-0x1000u)) continue;
        const float *p=(const float *)(info+0x40);
        float x=p[0]-pos[0],y=p[1]-pos[1],z=p[2]-pos[2];
        if(x*x+y*y+z*z<5000.f*5000.f)
            nearby_occluders|=small?MASK_SMALL_MONSTER_OWNER:MASK_MONSTER_OWNER;
    }
}

// Texture bindings survive program changes. Count only slots actually
// sampled by this fragment when distinguishing actor meshes from effects.
static unsigned mask_sampled_slots(uintptr_t program)
{
    unsigned index=((program>>3)^(program>>12))&255;
    if(mask_shader_cache[index].program==program) return mask_shader_cache[index].slots;
    unsigned slots=0;
    const uint32_t *pair=mask_shader_pairs;
    for(unsigned i=0;i<mask_shader_pair_count;i++,pair+=18){
        if(pair[14]+8!=program) continue;
        const uint32_t *fs=(const void *)(uintptr_t)pair[9];
        int size=shader_bytes(fs);
        if(!size) break;
        const uint32_t *ctl=(const void *)(uintptr_t)fs[24];
        const uint64_t *code=(const void *)(uintptr_t)fs[22];
        unsigned end=ctl[0x700/4]/8;
        if(end>(unsigned)size/8) break;
        for(unsigned op=0;word_offset(op)<end;op++){
            uint64_t w=code[word_offset(op)];
            if((w&U64(0xF600000000000000))!=U64(0xD000000000000000) &&
               (w&U64(0xFC38000000000000))!=U64(0xC038000000000000)) continue;
            unsigned handle=(w>>36)&8191;
            if(handle>=8 && handle<=14 && !(handle&1)) slots|=1u<<((handle-8)/2);
        }
        break;
    }
    mask_shader_cache[index].program=program;
    mask_shader_cache[index].slots=slots;
    return slots;
}

static void bind_contour_target(const State *s,uintptr_t target,unsigned existing,unsigned channels)
{
    game_targets(s->command,1,&target,0,s->depth,s->depth_view);
    if(!existing){
        const float white[4]={1,1,1,1};
        clear_mask(s->command,0,white,15);
    }
    uint8_t writes[4]={(uint8_t)channels};
    game_channels(s->command,writes);
}

static void capture_contour(const State *s,const DrawGeometry *draw,bool with_base)
{
    unsigned visible=__atomic_load_n(&outline_owners,__ATOMIC_ACQUIRE);
    unsigned hidden=nearby_occluders?__atomic_load_n(&silhouette_owners,__ATOMIC_ACQUIRE):0;
    if(!(visible|hidden) || !composite_count || !s || !s->depth_test || s->stencil ||
       s->blend || s->colors!=1 || s->color_mask!=15 || !s->depth || !s->color_target ||
       !s->blend_mode[5] || !s->color_mode[1] || s->width<640 || s->height<360) return;
    unsigned scene=active_scene();
    bool preview=false;
    if(!scene && visible){
        for(unsigned i=0;i<program_count[SAVE_PREVIEW_FLAT];i++)
            if(programs[SAVE_PREVIEW_FLAT][i].original==s->program){preview=true;break;}
    }
    if(!preview && (!scene || !ao_depth.handle || ao_depth.scene!=scene || ao_frame-ao_depth.frame>1 ||
       s->width/2!=ao_depth.width || s->height/2!=ao_depth.height)) return;
    const uint32_t *depth_header=(const void *)s->depth;
    if(depth_header[-1]!=s->depth || depth_header[-4]!=0x35 ||
       (!preview && depth_header[-3]!=(ao_depth.handle&0xFFFFF))) return;
    if(source_depth && (source_depth!=s->depth || source_color!=s->color_target)) return;

    unsigned owners[4], touched=0;
    for(unsigned i=0;i<4;i++){
        unsigned slot=s->atlas_slot[i];
        owners[i]=slot<REGISTER_SLOTS?mask_owner[slot]:0;
        touched|=owners[i];
    }
    unsigned occluders=hidden?nearby_occluders:0;
    if(!(touched & (visible|hidden|occluders))) return;
    unsigned used=mask_sampled_slots(s->program), owner=0;
    for(unsigned i=0;i<4;i++)
        if(used&(1u<<i)) owner|=owners[i];
    if(!owner || (owner&(owner-1))) return;
    unsigned line_channel=0;
    if(owner&visible)
        line_channel=owner==PLAYER_ALBEDO?HUNTER_MASK:owner==WEAPON_ALBEDO?WEAPON_MASK:PALICO_MASK;
    bool monster=(owner&occluders)!=0;
    bool complete=(owner&hidden)!=0;
    if((!line_channel && !monster && !complete) || !init_mask(s->width,s->height)) return;

    uintptr_t cmd=s->command;
    if(!visible_channels && !hidden_channels){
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
    if(line_channel){
        bind_contour_target(s,(uintptr_t)visible_texture,visible_channels,line_channel);
        draw_elements(cmd,draw,with_base);
        visible_channels|=line_channel;
    }
    if(monster || complete){
        if(complete){
            depth[0]=0;
            game_depth_state(cmd,depth);
        }
        unsigned channel=monster?MONSTER_MASK:COMPLETE_MASK;
        bind_contour_target(s,(uintptr_t)hidden_texture,hidden_channels,channel);
        draw_elements(cmd,draw,with_base);
        hidden_channels|=channel;
        if(monster) captured_occluders|=owner;
        static unsigned traced;
        if(!(traced&owner)){
            traced|=owner;
            if(complete) forge_log_trace("[Anime Toon] Captured occludable %s",owner_name(owner));
            else forge_log_trace("[Anime Toon] Captured %s monster occluder",
                                 owner==MASK_SMALL_MONSTER_OWNER?"small":"large");
        }
    }
    game_blend(cmd,s->blend_mode);
    game_color(cmd,s->color_mode);
    game_channels(cmd,s->channel_mode);
    game_depth_state(cmd,s->depth_mode);
    game_targets(cmd,1,&s->color_target,s->color_view?&s->color_view:0,s->depth,s->depth_view);
}

enum ContourUniform {
    MASK_INV_WIDTH, MASK_INV_HEIGHT, MASK_LINE_WIDTH, MASK_LINE_ALPHA,
    MASK_LINE_RGB, MASK_HIDDEN_ALPHA=7, MASK_HIDDEN_WIDTH, MASK_HIDDEN_RGB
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

static void shade_contours(uint64_t *out,unsigned *n)
{
#define E(w) emit(out,n,(w))
    E(mask_uniform(16,MASK_INV_WIDTH));
    E(mask_uniform(17,MASK_INV_HEIGHT));
    E(IPA(4,0x70)); E(IPA(5,0x74)); E(MUL(4,4,16)); E(MUL(5,5,17));
    E(IADD(10,255,1.f));
    E(mask_uniform(0,MASK_LINE_RGB)); E(mask_uniform(1,MASK_LINE_RGB+1)); E(mask_uniform(2,MASK_LINE_RGB+2));
    E(MOV(3,255));

    E(mask_uniform(18,MASK_LINE_ALPHA)); E(CMP(2,0,18,255));
    unsigned skip_line=*n; E(NOP);
    E(sample_visibility(19,4,5));
    E(sample_camera_depth(29,4,5));
    E(mask_uniform(30,MASK_LINE_WIDTH)); E(MUL(6,16,30)); E(MUL(7,17,30));
    for(unsigned c=0;c<3;c++) E(MOV(22+c,255));
    E(IADD(31,255,0.003f));
    for(unsigned side=0;side<4;side++){
        contour_neighbor(out,n,side);
        E(sample_visibility(13,11,12));
        E(sample_camera_depth(30,11,12)); E(SUB(30,30,29));
        // Leave closer terrain or other models clear at the expanded edge.
        E(CMP(4,0,30,31));
        for(unsigned c=0;c<3;c++){
            E(SUB(13+c,10,13+c)); E(PRED(MOV(13+c,255),0));
            E(MAX(22+c,22+c,13+c));
        }
    }
    // Evaluate each edge with its own coverage and apply the stroke opacity once.
    for(unsigned c=0;c<3;c++) E(MUL(22+c,19+c,22+c));
    E(MAX(3,22,23)); E(MAX(3,3,24)); E(MUL(3,3,18));
    finish_skip(out,*n,skip_line);

    E(mask_uniform(25,MASK_HIDDEN_ALPHA)); E(CMP(2,0,25,255)); E(PRED(EXIT,0));
    E(sample_depth(8,4,5)|(U64(4)<<50));
    // R must be outside the subject. G must be inside the visible monster.
    E(SUB(9,10,9)); E(MUL(21,8,9));
    E(CMP(2,0,21,255)); E(PRED(EXIT,0));
    E(mask_uniform(26,MASK_HIDDEN_WIDTH));
    E(MUL(6,16,26)); E(MUL(7,17,26));
    E(IMUL(6,6,0.575f)); E(IMUL(7,7,0.575f));
    E(MOV(14,255)); E(MOV(15,255));
    for(unsigned band=0;band<2;band++){
        unsigned stroke=14+band;
        for(unsigned side=0;side<4;side++){
            contour_neighbor(out,n,side);
            E(sample_depth(12,11,12)|(U64(4)<<50)); // Red and green at neighbor.
            E(MAX(13,12,13)); E(SUB(13,10,13)); E(MAX(stroke,stroke,13));
        }
        if(!band){E(IMUL(6,6,1.78f)); E(IMUL(7,7,1.78f));}
    }
    E(MAX(15,15,14)); E(MUL(15,15,21)); E(MUL(15,15,25));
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
    const uint64_t *stock=(const void *)(uintptr_t)fs[22];
    bool menu=!grade && is_menu_resolve(stock,size);
    if((!grade && !menu) || composite_count==sizeof(composites)/sizeof(*composites) || !shader_bytes(vs)) return;
    Fragment *f=&composite_fragment;
    if(!f->control[0x700/4]){
        copy_bytes(f->code,stock,128);
        unsigned n=0;
        shade_contours(f->code,&n);
        if(!finish_shader(f->code,f->control,FS_BYTES,n,stock,(const void *)(uintptr_t)fs[24],size)) return;
    }
    uintptr_t obj=(uintptr_t)composites[composite_count].object;
    uint64_t stages[]={vs[22],vs[24],(uintptr_t)f->code,(uintptr_t)f->control};
    if(init(obj,device) && set(obj,2,stages)){
        composites[composite_count].original=original;
        composites[composite_count++].preview=menu;
    }
}

static void composite_silhouette(const State *s,int mode,int first,int count)
{
    bool hidden=(hidden_channels&(COMPLETE_MASK|MONSTER_MASK))==(COMPLETE_MASK|MONSTER_MASK);
    if((!hidden && !visible_channels) || !s || !s->texture_pool || mode!=5 || count!=4 || s->blend || s->depth_test ||
       s->width!=mask_width || s->height!=mask_height || !s->color_target) return;
    for(unsigned i=0;i<composite_count;i++){
        if(composites[i].original!=s->program || composites[i].preview!=source_preview) continue;
        if(source_preview){
            const uint32_t *target=(const void *)source_color;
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
        params[MASK_HIDDEN_ALPHA]=hidden?options[SO_HIDDEN_OPACITY]:0.f;
        params[MASK_HIDDEN_WIDTH]=options[SO_HIDDEN_WIDTH];
        for(unsigned c=0;c<3;c++){
            params[MASK_LINE_RGB+c]=options[SO_LINE_COLOR+c];
            params[MASK_HIDDEN_RGB+c]=options[SO_HIDDEN_COLOR+c];
        }
        register_mask_texture((uintptr_t)descriptor_pool,DEPTH_TEXTURE_INDEX,source_depth,0);
        mask_barrier(cmd,0x1F);
        set_pool(cmd,(uintptr_t)descriptor_pool);
        game_texture(cmd,1,1,(s->texture_handle[0]&~U64(0xFFFFF))|HIDDEN_TEXTURE_INDEX);
        game_texture(cmd,1,2,(s->texture_handle[0]&~U64(0xFFFFF))|DEPTH_TEXTURE_INDEX);
        game_texture(cmd,1,3,(s->texture_handle[0]&~U64(0xFFFFF))|VISIBLE_TEXTURE_INDEX);
        game_bind_program(cmd,(uintptr_t)composites[i].object,3);
        game_uniform(cmd,1,AO_BIND,(uintptr_t)params,sizeof(composite_uniforms[0]));
        game_color(cmd,color);game_blend(cmd,blend);game_arrays(cmd,mode,first,count);
        game_blend(cmd,s->blend_mode);game_color(cmd,s->color_mode);
        game_uniform(cmd,1,AO_BIND,s->ao.gpu,s->ao.size);
        game_bind_program(cmd,s->program,s->stages);
        set_pool(cmd,s->texture_pool);
        game_texture(cmd,1,1,s->texture_handle[1]);
        game_texture(cmd,1,2,s->texture_handle[2]);
        game_texture(cmd,1,3,s->texture_handle[3]);
        static bool logged_hidden;
        static unsigned logged_visible,logged_occluders;
        if(hidden && !logged_hidden){logged_hidden=true;forge_log_trace("[Anime Toon] Composited occluded model outer contour");}
        if(hidden && (captured_occluders&~logged_occluders&MASK_SMALL_MONSTER_OWNER))
            forge_log_trace("[Anime Toon] Composited occluded contour with small monster coverage");
        if(hidden) logged_occluders|=captured_occluders;
        unsigned new_channels=visible_channels&~logged_visible;
        if(new_channels){
            if(!logged_visible) forge_log_trace("[Anime Toon] Composited visible model outer contour");
            if(new_channels&HUNTER_MASK) forge_log_trace("[Anime Toon] Composited independent hunter outline");
            if(new_channels&WEAPON_MASK) forge_log_trace("[Anime Toon] Composited independent weapon outline");
            if(new_channels&PALICO_MASK) forge_log_trace("[Anime Toon] Composited independent Palico outline");
            logged_visible|=new_channels;
        }
        static bool logged_preview;
        if(source_preview && !logged_preview){logged_preview=true;forge_log_trace("[Anime Toon] Composited save preview outer contour");}
        visible_channels=0; hidden_channels=0; captured_occluders=0;
        break;
    }
}
