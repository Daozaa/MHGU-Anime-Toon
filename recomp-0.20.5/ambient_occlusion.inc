static uintptr_t depth_copy_programs[24];
static unsigned depth_copy_count, ao_frame;
static struct {
    uint64_t handle;
    unsigned width, height, scene, frame;
} ao_depth;
static float ao_uniforms[128][64] __attribute__((aligned(256)));

static void register_depth_copy(uintptr_t program,const uint32_t *shader,unsigned size)
{
    if(size==0x200 && depth_copy_count<sizeof(depth_copy_programs)/sizeof(*depth_copy_programs) &&
       hash_code((const void *)(uintptr_t)shader[22],size)==U64(0x3588AAC624F3F3F7))
        depth_copy_programs[depth_copy_count++]=program;
}

static void observe_depth_copy(const State *s,int count)
{
    if(!s || count>6 || s->colors!=1 || !s->depth || !s->color_target ||
       !s->width || !s->height || !s->texture_handle[0]) return;
    for(unsigned i=0;i<depth_copy_count;i++){
        if(s->program!=depth_copy_programs[i]) continue;
        ao_depth.handle=s->texture_handle[0];
        ao_depth.width=s->width;
        ao_depth.height=s->height;
        ao_depth.scene=active_scene();
        ao_depth.frame=ao_frame;
        return;
    }
}

static uint64_t ambient_depth_handle(const State *s,const float *options,FlatVariant kind)
{
    if(options[SO_AO_STRENGTH]<=0.f || !s->depth_test || s->blend || s->color_mask!=15 ||
       !s->depth || (s->depth&3) || !s->width || !s->height) return 0;
    if(kind==WORLD_FLAT &&
       (!ao_depth.handle || ao_frame-ao_depth.frame>1 || s->width/2!=ao_depth.width ||
        s->height/2!=ao_depth.height || ao_depth.scene!=active_scene())) return 0;
    enum { DEPTH_LEQUAL=4, TEXTURE_MASK=0xFFFFF };
    if(kind==SAVE_PREVIEW_FLAT && (!s->depth_mode[1] || s->depth_mode[2]!=DEPTH_LEQUAL || s->stencil))
        return 0;

    // The menu clears the depth attachment again before drawing the hunter.
    // Reuse the stock depth sampler when its texture slot matches.
    const uint32_t *native=(const void *)s->depth;
    if(native[-1]!=s->depth || native[-4]!=0x35 || !native[-3] || native[-3]>TEXTURE_MASK)
        return 0;
    if(native[-3]==(ao_depth.handle&TEXTURE_MASK)) return ao_depth.handle;
    return kind==SAVE_PREVIEW_FLAT?(s->texture_handle[0]&~(uint64_t)TEXTURE_MASK)|native[-3]:0;
}

static void bind_ambient_occlusion(const State *s,uint64_t handle,FlatVariant kind,unsigned owner,const float *options)
{
    float *uniforms=ao_uniforms[ao_frame%128];
    uniforms[0]=1.f/s->width;
    uniforms[1]=1.f/s->height;
    game_uniform(s->command,1,AO_BIND,(uintptr_t)uniforms,sizeof(ao_uniforms[0]));
    game_texture(s->command,1,1,handle);
    static unsigned logged_preview;
    static unsigned logged_scene;
    if(kind==SAVE_PREVIEW_FLAT && (owner&~logged_preview)){
        logged_preview|=owner;
        forge_log_trace("[Anime Toon] Applied colored ambient occlusion to save selection %s",owner_name(owner));
    }else if(kind==WORLD_FLAT && logged_scene!=ao_depth.scene){
        logged_scene=ao_depth.scene;
        forge_log_trace("[Anime Toon] Applied colored ambient occlusion from camera depth");
    }
}
