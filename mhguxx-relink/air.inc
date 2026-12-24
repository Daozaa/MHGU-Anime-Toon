// Extend the game's scene resolve, before outlines / UI. Keep the stock color
// math, its alpha, and the original UVs (including any viewport adjustment).
static struct {
    uintptr_t original;
    uint8_t object[192] __attribute__((aligned(16)));
} air_programs[8];
static unsigned air_count, air_cursor, fog_key, fog_frame, air_key, air_age;
static bool air_logged;
static float fog_rgb[3];
static float air_buffers[128][64] __attribute__((aligned(256)));
static Fragment air_fragment;
enum { AF_DISTANCE, AF_STRENGTH, AF_RESERVE, AF_COLOR };
static void observe_fog(UniformRange range)
{
    const float *f=scene_uniform(range,80);
    if(!f || !(f[4]>0 && f[5]<=0)) return;
    for(unsigned c=0;c<4;c++) if(!(f[c]>=0 && f[c]<=1)) return;
    if(fog_key && ao_frame==fog_frame) return;
    unsigned key=active_scene();
    if(!key) return;
    for(unsigned c=0;c<3;c++) fog_rgb[c]=f[c];
    fog_key=key; fog_frame=ao_frame;
}
static bool air_shader(const uint32_t *fs,unsigned size)
{
    Fragment *f=&air_fragment;
    if(f->control[0x700/4]) return true;
    const uint64_t *stock=guest_ptr(fs[22]);
    const uint32_t *ctl=guest_ptr(fs[24]);
    unsigned end=ctl[0x700/4],n=0,i=0;
    if(end>size || end>0x800) return false;
    uint64_t *out=f->code;
    copy_bytes(out,stock,128);
    bool sampled=false;
    enum { U=10,V,Z,ONE,T,D,A,B,FOG };
#define PUT(w) emit(out,&n,(w))
    while(word_offset(i)*8<end){
        uint64_t op=stock[word_offset(i++)];
        if(op==EXIT) break;
        if(op==U64(0xD83200A020170000)){
            PUT(MOV(U,0)); PUT(MOV(V,1)); sampled=true;
        }
        PUT(op);
    }
    if(!sampled || !i || stock[word_offset(i-1)]!=EXIT) return false;
    PUT(U64(0xD84000CFF0070000)|((uint64_t)V<<20)|(U<<8)|Z);
    PUT(IADD(ONE,255,1.f)); PUT(SUB(T,ONE,Z));
    PUT(SAT_KFMA(D,T,AF_DISTANCE,ONE)); PUT(MUL(D,D,D)); PUT(KMUL(FOG,D,AF_STRENGTH));
    // Reserve headroom only for distant bright pixels, before native bloom.
    PUT(MAX(A,0,1)); PUT(MAX(A,A,2)); PUT(IADD(A,A,-.42f)); PUT(IMUL(A,A,1.72f)); PUT(SAT(A,A));
    PUT(MUL(A,A,D)); PUT(KMUL(A,A,AF_RESERVE)); PUT(SUB(A,ONE,A));
    for(unsigned c=0;c<3;c++){
        PUT(LOAD(B,AF_COLOR+c)); PUT(SUB(B,B,c)); PUT(FMA(c,B,FOG,c)); PUT(MUL(c,c,A));
    }
#undef PUT
    return finish_shader(out,f->control,FS_BYTES,n,stock,ctl,size);
}
static void prepare_air(InitProgram init,SetShaders set,uintptr_t device,const uint32_t *vs,
                        const uint32_t *fs,unsigned size,uintptr_t original)
{
    if(air_count>=8 || hash_code(guest_ptr(fs[22]),256)!=U64(0x71E46E9128AC565F) ||
       !shader_bytes(vs) || !air_shader(fs,size)) return;
    uintptr_t id=(uintptr_t)air_programs[air_count].object;
    uint64_t stages[]={vs[22],vs[24],(uintptr_t)air_fragment.code,(uintptr_t)air_fragment.control};
    if(init(id,device) && set(id,2,stages)) air_programs[air_count++].original=original;
}
static bool render_air(const State *s,uintptr_t cmd,int mode,int first,int count)
{
    if(!s || count!=4 || mode!=5 || s->stages!=3 || !s->color_target || !s->texture_handle[1] ||
       s->width<320 || s->height<180 || ao_depth.frame!=ao_frame || !ao_depth.handle) return false;
    unsigned i=0;
    while(i<air_count && air_programs[i].original!=s->program) i++;
    if(i==air_count) return false;
    const float *p=parameters[__atomic_load_n(&parameter_slot,__ATOMIC_ACQUIRE)];
    if(p[SO_AIR]<=0) return false;
    unsigned key=active_scene();
    if(!key || key!=ao_depth.scene) return false;
    float *a=air_buffers[air_cursor++%128];
    // Fog is a map constant. Hold it across frames where only effects are
    // drawn, never across a scene boundary.
    if(air_key!=key){
        air_key=key; air_age=0; air_logged=false;
    }
    if(air_age<60) air_age++;
    bool native=fog_key==key;
    float mix=native?p[SO_AIR_AUTO]:0.f;
    float light=native?.21f*fog_rgb[0]+.72f*fog_rgb[1]+.07f*fog_rgb[2]:.6f;
    float day=scene_clamp((light-.10f)*2.5f,0.f,1.f);
    a[AF_DISTANCE]=-p[SO_AIR_START];
    a[AF_STRENGTH]=p[SO_AIR]*(1.f-.85f*mix*(1.f-day));
    float reserve=.06f+.29f*scene_clamp((bloom_strength-.60f)/.30f,0,1);
    if((key&0xffff)==0x0802 && reserve>.095f) reserve=.095f;
    if((key&0xffff)==0x0502 && reserve<.40f) reserve=.40f;
    a[AF_RESERVE]=reserve*scene_clamp(p[SO_AIR]*3.3f,0,1)*day;
    for(unsigned c=0;c<3;c++) a[AF_COLOR+c]=(1.f-mix)*p[SO_AIR_RGB+c]+mix*fog_rgb[c];
    if(!air_logged && air_age>=45 && native && (key&0xff00)!=0xff00){
        air_logged=true;
        trace("[Anime Toon] Scene air %x %ux%u fog %u %u %u",key,s->width,s->height,
            (unsigned)(fog_rgb[0]*255),(unsigned)(fog_rgb[1]*255),(unsigned)(fog_rgb[2]*255));
    }
    game_texture(cmd,1,2,ao_depth.handle);
    game_uniform(cmd,1,OPTIONS_BIND,(uintptr_t)a,sizeof(air_buffers[0]));
    game_bind_program(cmd,(uintptr_t)air_programs[i].object,3);
    game_arrays(cmd,mode,first,count);
    game_bind_program(cmd,s->program,s->stages);
    game_uniform(cmd,1,OPTIONS_BIND,s->options.gpu,s->options.size);
    game_texture(cmd,1,2,s->texture_handle[2]);
    return true;
}
