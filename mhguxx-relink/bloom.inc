// Screen-space hunter bloom. Source texels are masked BEFORE reduction,
// never after blur. This keeps a bright sky from lighting up a dark outfit.
enum { BLOOM_SCENE_ID=259, BLOOM_PING_ID=260, BLOOM_PONG_ID=261,
       B_INV_W=20, B_INV_H, B_THRESH, B_SCALE, B_DX, B_DY, B_TINT, B_EXPOSURE=B_TINT+3 };
static Fragment bloom_fragments[4];
static struct {uint8_t object[4][192] __attribute__((aligned(16)));bool ready;} bloom_passes[16];
static uint64_t bloom_textures[2][64];
static unsigned bloom_width,bloom_height;

static void bloom_shader(uint64_t *out,unsigned *n,unsigned pass)
{
#define E(w) emit(out,n,(w))
#define B_RGB(d,x,y) (U64(0xD84000A000070000)|((uint64_t)((d)+2)<<28)|((uint64_t)(y)<<20)|((x)<<8)|(d))
    E(mask_uniform(6,pass==3?MASK_INV_WIDTH:B_INV_W));
    E(mask_uniform(7,pass==3?MASK_INV_HEIGHT:B_INV_H));
    E(IPA(4,0x70)); E(IPA(5,0x74));
    E(MUL(4,4,6)); E(MUL(5,5,7));
    for(unsigned c=0;c<4;c++)E(MOV(c,255));
    if(pass==0){
        E(mask_uniform(22,B_THRESH)); E(mask_uniform(19,B_SCALE));
        E(IADD(20,255,1.f)); E(mask_uniform(21,B_EXPOSURE));
        // Keep every original 4x4 mask sample. An entirely empty footprint
        // contributes zero, so avoid its 16 HDR reads and threshold operations.
        for(int i=0;i<4;i++){
            E(IMUL(8+i,6,(i-1.5f)*.25f)); E(ADD(8+i,8+i,4));
            E(IMUL(12+i,7,(i-1.5f)*.25f)); E(ADD(12+i,12+i,5));
        }
        E(MOV(40,255));
        for(unsigned i=0;i<16;i++){
            E(sample_visibility(24,8+i%4,12+i/4));
            E(SUB(41+i,20,24)); E(MAX(40,40,41+i));
        }
        E(CMP(2,0,40,255)); E(PRED(EXIT,0));
        for(unsigned i=0;i<16;i++){
            E(B_RGB(16,8+i%4,12+i/4));
            for(unsigned c=16;c<19;c++)E(MUL(c,c,21));
            E(IMUL(23,16,.2126f)); E(IMUL(24,17,.7152f)); E(ADD(23,23,24));
            E(IMUL(24,18,.0722f)); E(ADD(23,23,24));
            E(SUB(23,23,22)); E(MUL(23,23,19)); E(SAT(23,23));
            E(MUL(24,41+i,23)); E(IMUL(24,24,.0625f));
            for(unsigned c=0;c<3;c++)E(FMA(c,16+c,24,c));
        }
    }else if(pass<3){
        // Separable, normalized Gaussian. Sigma = 0.4 * radius.
        static const float weights[]={1.f,.978532f,.916855f,.822578f,.706648f,.581273f,.457833f,
            .345291f,.249352f,.172422f,.114162f,.072377f,.043937f};
        unsigned axis=pass-1;
        E(mask_uniform(18,axis?B_DY:B_DX));
        float sum=1.f;
        for(unsigned i=1;i<=12;i++)sum+=2.f*weights[i];
        for(int t=-12;t<=12;t++){
            E(IMUL(8,18,(float)t)); E(ADD(8,8,4+axis)); E(SAT(8,8));
            E(B_RGB(10,axis?4:8,axis?8:5));
            E(IADD(13,255,weights[t<0?-t:t]/sum));
            for(unsigned c=0;c<3;c++)E(FMA(c,10+c,13,c));
        }
    }else{
        // Reconstruct at pixel centres even when the stock blit uses a point sampler.
        for(unsigned i=0;i<2;i++){
            E(mask_uniform(6+i,B_INV_W+i)); E(RCP(8+i,6+i));
            E(MUL(8+i,8+i,4+i)); E(IADD(8+i,8+i,.5f));
            E(F2I(10+i,8+i)); E(I2F(10+i,10+i)); E(SUB(12+i,8+i,10+i));
            E(IADD(14+i,255,1.f)); E(SUB(14+i,14+i,12+i));
            E(IADD(8+i,10+i,-.5f)); E(MUL(8+i,8+i,6+i));
            E(ADD(10+i,8+i,6+i)); E(SAT(8+i,8+i)); E(SAT(10+i,10+i));
        }
        for(unsigned i=0;i<4;i++){
            E(B_RGB(16,(i&1)?10:8,(i&2)?11:9));
            E(MUL(19,(i&1)?12:14,(i&2)?13:15));
            for(unsigned c=0;c<3;c++)E(FMA(c,16+c,19,c));
        }
        for(unsigned c=0;c<3;c++){
            E(mask_uniform(16,B_TINT+c)); E(MUL(c,c,16));
            E(IADD(17,c,1.f)); E(RCP(17,17)); E(MUL(c,c,17));
        }
    }
#undef B_RGB
#undef E
}

static void make_bloom(unsigned index,InitProgram init,SetShaders set,uintptr_t device,
                       const uint32_t *vs,const uint32_t *fs,unsigned size)
{
    const uint64_t *stock=guest_ptr(fs[22]);
    for(unsigned p=0;p<4;p++){
        Fragment *f=bloom_fragments+p;
        if(!f->control[0x700/4]){
            copy_bytes(f->code,stock,128);
            unsigned n=0;
            bloom_shader(f->code,&n,p);
            if(!finish_shader(f->code,f->control,FS_BYTES,n,stock,guest_ptr(fs[24]),size))return;
        }
        uintptr_t obj=(uintptr_t)bloom_passes[index].object[p];
        uint64_t stages[]={vs[22],vs[24],(uintptr_t)f->code,(uintptr_t)f->control};
        if(!init(obj,device)||!set(obj,2,stages))return;
    }
    bloom_passes[index].ready=true;
}

static void render_bloom(const State *s,int mode,int first,int count,unsigned index,
                         float *params,const float *options,const uint8_t *color)
{
    uintptr_t cmd=s->command;
    params[B_INV_W]=1.f/bloom_width; params[B_INV_H]=1.f/bloom_height;
    // Match the factor of two used by the world grade pass (see observe_grade).
    params[B_EXPOSURE]=2.f;
    params[B_THRESH]=options[SO_BLOOM_THRESHOLD];
    float gap=1.f-params[B_THRESH];
    params[B_SCALE]=1.f/(gap<.05f?.05f:gap);
    float step=options[SO_BLOOM_RANGE]*s->height/(720.f*12.f);
    params[B_DX]=step/s->width; params[B_DY]=step/s->height;
    for(unsigned c=0;c<3;c++)params[B_TINT+c]=options[SO_BLOOM]*options[SO_BLOOM_TINT+c];
    register_mask_texture(object_addr(descriptor_pool),BLOOM_SCENE_ID,source_color,0);
    game_uniform(cmd,1,AO_BIND,(uintptr_t)params,sizeof(composite_uniforms[0]));
    // Screen blending preserves bright skin and fabric detail. Leave alpha untouched.
    const uint8_t screen[8]={0,10,2,1,2,1,1,0};
    const uint8_t rgb[4]={7,0,0,0};
    game_channels(cmd,rgb);
    uint64_t sampler=s->texture_handle[0]&~U64(0xFFFFF);
    for(unsigned p=0;p<4;p++){
        if(p)mask_barrier(cmd,0x1F);
        if(p==3){
            game_targets(cmd,1,&s->color_target,s->color_view?&s->color_view:0,s->depth,s->depth_view);
            game_viewport(cmd,0,0,s->width,s->height);
            game_color(cmd,color);game_blend(cmd,screen);
        }else{
            uint32_t target=object_addr(bloom_textures[p&1]);
            game_targets(cmd,1,&target,0,0,0);
            game_viewport(cmd,0,0,bloom_width,bloom_height);
        }
        unsigned src=p==0?BLOOM_SCENE_ID:p==2?BLOOM_PONG_ID:BLOOM_PING_ID;
        game_texture(cmd,1,1,sampler|src);
        game_bind_program(cmd,(uintptr_t)bloom_passes[index].object[p],3);
        game_arrays(cmd,mode,first,count);
    }
    game_channels(cmd,s->channel_mode);
    static bool logged;
    if(!logged){
        logged=true;
        trace("[Anime Toon] Hunter Bloom composite %ux%u in gameplay",bloom_width,bloom_height);
    }
}
