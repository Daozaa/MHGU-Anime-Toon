static uintptr_t depth_copy_programs[24];
static unsigned depth_copy_count, ao_frame;
static struct {
    uint64_t handle;
    unsigned scene, frame;
} ao_depth;
static struct {
    uintptr_t depth;
    unsigned width, height, scene, frame;
} world_depth;
static float ao_uniforms[128][2][64] __attribute__((aligned(256)));
enum { DEPTH_TEXTURE_MASK=0xFFFFF };

static void register_depth_copy(uintptr_t program,const uint32_t *shader,unsigned size)
{
    if(size==0x200 && depth_copy_count<sizeof(depth_copy_programs)/sizeof(*depth_copy_programs) &&
       hash_code(guest_ptr(shader[22]),size)==U64(0x3588AAC624F3F3F7))
        depth_copy_programs[depth_copy_count++]=program;
}

static void observe_depth_copy(const State *s,int count)
{
    if(!s || count>6 || s->colors!=1 || !s->depth || !s->color_target ||
       !s->width || !s->height || !s->texture_handle[0]) return;
    for(unsigned i=0;i<depth_copy_count;i++){
        if(s->program!=depth_copy_programs[i]) continue;
        ao_depth.handle=s->texture_handle[0];
        ao_depth.scene=active_scene();
        ao_depth.frame=ao_frame;
        return;
    }
}

static unsigned depth_texture_slot(const State *s)
{
    if(!s->depth || (s->depth&3)) return 0;
    const uint32_t *native=guest_ptr(s->depth);
    return native[-1]==s->depth && native[-4]==0x35 && native[-3]<=DEPTH_TEXTURE_MASK?native[-3]:0;
}

static void remember_world_depth(const State *s)
{
    if(!s->depth_test || s->color_mask!=15 || s->width<320 || s->height<180 ||
       !s->texture_handle[0] || !s->color_target || !depth_texture_slot(s)) return;
    unsigned scene=active_scene();
    if(!scene) return;
    world_depth.depth=s->depth;
    world_depth.width=s->width;
    world_depth.height=s->height;
    world_depth.scene=scene;
    world_depth.frame=ao_frame;
}

static bool is_world_depth(const State *s,unsigned scene,unsigned slot)
{
    if(!slot || !scene) return false;
    // The camera texture may be downsampled at a different ratio, or the
    // scene may not run the copying quad. Match the actual depth attachment.
    if(ao_depth.handle && ao_depth.scene==scene && ao_frame-ao_depth.frame<=1 &&
       (ao_depth.handle&DEPTH_TEXTURE_MASK)==slot) return true;
    return world_depth.depth==s->depth && world_depth.scene==scene && ao_frame-world_depth.frame<=1 &&
           world_depth.width==s->width && world_depth.height==s->height;
}

static uint64_t ambient_depth_handle(const State *s,const float *options,FlatVariant kind)
{
    if((options[SO_AO_STRENGTH]<=0.f && (kind!=WORLD_FLAT || options[SO_SELF]<=0.f)) || !s->depth_test || s->blend || s->color_mask!=15 ||
       !s->depth || (s->depth&3) || !s->width || !s->height) return 0;
    enum { DEPTH_LEQUAL=4 };
    if(kind==SAVE_PREVIEW_FLAT && (!options[SO_AO_DIAGONALS] ||
       !s->depth_mode[1] || s->depth_mode[2]!=DEPTH_LEQUAL || s->stencil))
        return 0;

    unsigned slot=depth_texture_slot(s);
    if(!slot || (kind==WORLD_FLAT && !is_world_depth(s,active_scene(),slot))) return 0;
    if(slot==(ao_depth.handle&DEPTH_TEXTURE_MASK)) return ao_depth.handle;
    // Keep the game's depth sampler when available, even during a scene
    // change. The texture part comes from this draw's own camera target.
    uint64_t sampler=ao_depth.handle?ao_depth.handle:s->texture_handle[0];
    static bool logged_fallback;
    if(kind==WORLD_FLAT && !logged_fallback){
        logged_fallback=true;
        trace("[Anime Toon] Recovered the world camera depth from its active attachment");
    }
    return (sampler&~(uint64_t)DEPTH_TEXTURE_MASK)|slot;
}

#include "sun.inc"

static void bind_ambient_occlusion(const State *s,uint64_t handle,FlatVariant kind,unsigned owner,const float *options)
{
    bool receiver=kind==WORLD_FLAT && options[SO_SELF]>0.f && match_sun(s);
    float *uniforms=ao_uniforms[ao_frame%128][receiver];
    uniforms[2]=0.f;
    if(receiver)bind_sun(s,uniforms,handle,false);
    else game_texture(s->command,1,SUN_TEXTURE,s->texture_handle[0]);
    uniforms[0]=1.f/s->width;
    uniforms[1]=1.f/s->height;
    game_uniform(s->command,1,AO_BIND,(uintptr_t)uniforms,sizeof(ao_uniforms[0][0]));
    game_texture(s->command,1,1,handle);
    static unsigned logged_preview;
    static unsigned logged_scene;
    if(kind==SAVE_PREVIEW_FLAT && (owner&~logged_preview)){
        logged_preview|=owner;
        trace("[Anime Toon] Applied colored ambient occlusion to save selection %s",owner_name(owner));
    }else if(kind==WORLD_FLAT && logged_scene!=active_scene()){
        logged_scene=active_scene();
        trace("[Anime Toon] Character depth active (AO %u, sun shadow %u)",(unsigned)(!options[SO_ONLY] && options[SO_AO_STRENGTH]>0),(unsigned)receiver);
    }
}

