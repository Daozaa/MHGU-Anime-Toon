// Native NVN adaptation for Relink Windows. hle_register/lookup_impl are
// exported by Relink, outside the stable public Runtime Mods API.
typedef void (*NvnFn)(Cpu *);
static NvnFn (*lookup)(const char *);
static uint32_t (*register_fn)(const char *,NvnFn);
static _Thread_local Cpu *active_cpu;
static uint32_t setup_stack;
#define NVN_LIST(X) \
 X(TexturePoolRegisterTexture) X(TexturePoolRegisterImage) X(QueuePresentTexture) \
 X(CommandBufferBeginRecording) X(CommandBufferBindProgram) X(CommandBufferBindBlendState) \
 X(CommandBufferBindChannelMaskState) X(CommandBufferBindPolygonState) X(CommandBufferBindColorState) \
 X(CommandBufferBindDepthStencilState) X(CommandBufferBindVertexAttribState) X(CommandBufferBindVertexStreamState) \
 X(CommandBufferBindVertexBuffer) X(CommandBufferBindVertexBuffers) X(CommandBufferBindUniformBuffer) \
 X(CommandBufferBindTexture) X(CommandBufferDrawArrays) X(CommandBufferDrawElements) \
 X(CommandBufferDrawElementsBaseVertex) X(CommandBufferSetViewport) X(CommandBufferSetRenderTargets) \
 X(CommandBufferSetTexturePool) X(CommandBufferClearColor) X(CommandBufferBarrier) \
 X(MemoryPoolBuilderSetDefaults) X(MemoryPoolBuilderSetDevice) X(MemoryPoolBuilderSetStorage) \
 X(MemoryPoolInitialize) X(MemoryPoolFinalize) X(TextureBuilderSetDefaults) X(TextureBuilderSetDevice) \
 X(TextureBuilderSetStorage) X(TextureBuilderSetSize2D) X(TextureBuilderSetLevels) X(TextureBuilderSetFormat) \
 X(TextureBuilderSetFlags) X(TextureBuilderGetStorageSize) X(TextureInitialize) X(TextureFinalize) \
 X(TexturePoolInitialize) X(ProgramInitialize) X(ProgramSetShaders)
#define DECL(name) static NvnFn nv_##name;
NVN_LIST(DECL)
#undef DECL

// The ARM ABI is only used to marshal NVN arguments. No guest instructions
// execute here. Temporary inputs are copied by the recorder synchronously.
static inline uint32_t temp_base(void){
    return active_cpu ? (active_cpu->r[13]-1024u)&~15u : setup_stack;
}
static inline uint32_t temp(const void *p,unsigned n,unsigned offset){
    if(!p)return 0;
    if(is_guest(p))return H2G(p);
    if(offset+n>1024)return 0;
    uint32_t a=temp_base()+offset;
    memcpy(G2H(a),p,n);return a;
}
static inline uint32_t invoke(NvnFn fn,const uint32_t *args,unsigned n){
    // Most state changes just pass through. Reuse the caller's complete
    // context for those, including any NVN callbacks on the game thread.
    if(active_cpu && !memcmp(active_cpu->r,args,(n<4?n:4)*4) &&
       (n<=4 || !memcmp(G2H(active_cpu->r[13]),args+4,(n-4)*4))){
        fn(active_cpu);
        return active_cpu->r[0];
    }
    Cpu cpu;
    if(active_cpu)cpu=*active_cpu;
    else memset(&cpu,0,sizeof cpu);
    if(n>4){
        cpu.r[13]=temp_base();
        memcpy(G2H(cpu.r[13]),args+4,(n-4)*4);
    }else if(!active_cpu)cpu.r[13]=setup_stack;
    memcpy(cpu.r,args,(n<4?n:4)*4);
    fn(&cpu);return cpu.r[0];
}
#define NV(fn,...) invoke(nv_##fn,(uint32_t[]){__VA_ARGS__},sizeof((uint32_t[]){__VA_ARGS__})/4)
#define LOHI(x) ((uint32_t)(x)),((uint32_t)((x)>>32))
#define PIPE(fn,type,bytes) static void out_##fn(uintptr_t c,const uint8_t *p){NV(CommandBufferBind##type##State,c,temp(p,bytes,128));}
PIPE(blend_state,Blend,8)
PIPE(channel_state,ChannelMask,4)
PIPE(color_state,Color,4)
PIPE(polygon_state,Polygon,4)
PIPE(depth_state,DepthStencil,8)
#undef PIPE
static void out_reg_texture(uintptr_t p,unsigned i,uintptr_t t,uintptr_t v){NV(TexturePoolRegisterTexture,p,i,t,v);}
static void out_reg_image(uintptr_t p,unsigned i,uintptr_t t,uintptr_t v){NV(TexturePoolRegisterImage,p,i,t,v);}
static void out_present(uintptr_t q,uintptr_t w,int i){NV(QueuePresentTexture,q,w,i);}
static void out_begin(uintptr_t c){NV(CommandBufferBeginRecording,c);}
static void out_bind_program(uintptr_t c,uintptr_t p,unsigned m){NV(CommandBufferBindProgram,c,object_addr((void*)p),m);}
static void out_attrib(uintptr_t c,unsigned n,const uint32_t *v){NV(CommandBufferBindVertexAttribState,c,n,temp(v,n*4,128));}
static void out_stream(uintptr_t c,unsigned n,const uint32_t *v){NV(CommandBufferBindVertexStreamState,c,n,temp(v,n*8,128));}
static void out_vertex_buffer(uintptr_t c,unsigned i,uint64_t a,unsigned n){NV(CommandBufferBindVertexBuffer,c,i,LOHI(a),n);}
static void out_vertex_buffers(uintptr_t c,unsigned i,unsigned n,const uint64_t *a){NV(CommandBufferBindVertexBuffers,c,i,n,temp(a,n*16,128));}
static void out_uniform(uintptr_t c,int s,int i,uint64_t a,unsigned n){
    if(a>UINT32_MAX){
        a=mirror((const void *)(uintptr_t)a,n,true);
        if(!a)return;
    }
    NV(CommandBufferBindUniformBuffer,c,s,i,0,LOHI(a),n);
}
static void out_bind_texture(uintptr_t c,int s,int i,uint64_t h){NV(CommandBufferBindTexture,c,s,i,0,LOHI(h));}
static void out_arrays(uintptr_t c,int m,int i,int n){NV(CommandBufferDrawArrays,c,m,i,n);}
static void out_elements(uintptr_t c,int m,int t,int n,uint64_t a){NV(CommandBufferDrawElements,c,m,t,n,LOHI(a));}
static void out_elements_base(uintptr_t c,int m,int t,int n,uint64_t a,int b){NV(CommandBufferDrawElementsBaseVertex,c,m,t,n,LOHI(a),b);}
static void out_viewport(uintptr_t c,int x,int y,int w,int h){NV(CommandBufferSetViewport,c,x,y,w,h);}
static void out_targets(uintptr_t c,int n,const uint32_t *colors,const uint32_t *views,uintptr_t d,uintptr_t v){
    NV(CommandBufferSetRenderTargets,c,n,temp(colors,4*n,128),temp(views,4*n,256),d,v);
}
static void out_pool(uintptr_t c,uintptr_t p){NV(CommandBufferSetTexturePool,c,p);}
static void out_clear(uintptr_t c,int i,const float *rgba,unsigned m){NV(CommandBufferClearColor,c,i,temp(rgba,16,128),m);}
static void out_barrier(uintptr_t c,unsigned m){NV(CommandBufferBarrier,c,m);}

static int init_program(uintptr_t obj,uintptr_t device){
    uint32_t p=new_object((void*)obj);
    return p && NV(ProgramInitialize,p,device);
}
static int set_shaders(uintptr_t obj,int count,const uint64_t *stages){
    uint64_t data[4];
    if(count!=2)return 0;
    for(unsigned i=0;i<4;i+=2){
        if(stages[i]<=UINT32_MAX){data[i]=stages[i];data[i+1]=stages[i+1];continue;}
        const uint32_t *ctl=(void*)(uintptr_t)stages[i+1];
        unsigned bytes=ctl[0x700/4]+ctl[0x6fc/4];
        if(!bytes || bytes>(i?FS_BYTES:VS_BYTES))return 0;
        data[i]=mirror((void*)(uintptr_t)stages[i],bytes,false);
        data[i+1]=mirror(ctl,0x704,false);
        if(!data[i] || !data[i+1])return 0;
    }
    return NV(ProgramSetShaders,object_addr((void*)obj),count,temp(data,sizeof data,128));
}
// Texture and memory builders each have a distinct temporary slot. Persistent
// texture, descriptor and memory objects keep their guest ID in the opaque blob.
static uint32_t btx(void){return temp_base()+512;}
static uint32_t bmp(void){return temp_base()+768;}
static void mp_defaults(void *b){(void)b;memset(G2H(bmp()),0,128);NV(MemoryPoolBuilderSetDefaults,bmp());}
static void mp_device(void *b,uintptr_t dev){(void)b;NV(MemoryPoolBuilderSetDevice,bmp(),dev);}
static void mp_storage(void *b,void *data,unsigned n){(void)b;NV(MemoryPoolBuilderSetStorage,bmp(),H2G(data),n);}
static int mp_init(void *o,const void *b){(void)b;unsigned p=new_object(o);return p && NV(MemoryPoolInitialize,p,bmp());}
static void mp_end(void *o){NV(MemoryPoolFinalize,object_addr(o));}
static void tx_defaults(void *b){(void)b;memset(G2H(btx()),0,256);NV(TextureBuilderSetDefaults,btx());}
static void tx_device(void *b,uintptr_t d){(void)b;NV(TextureBuilderSetDevice,btx(),d);}
static void tx_format(void *b,int f){(void)b;NV(TextureBuilderSetFormat,btx(),f);}
static void tx_flags(void *b,int f){(void)b;NV(TextureBuilderSetFlags,btx(),f);}
static void tx_size(void *b,int w,int h){(void)b;NV(TextureBuilderSetSize2D,btx(),w,h);}
static void tx_levels(void *b,int n){(void)b;NV(TextureBuilderSetLevels,btx(),n);}
static void tx_storage(void *b,void *pool,uintptr_t off){(void)b;NV(TextureBuilderSetStorage,btx(),object_addr(pool),off);}
static unsigned tx_required(void *b){(void)b;return NV(TextureBuilderGetStorageSize,btx());}
static int tx_init(void *o,const void *b){(void)b;unsigned p=new_object(o);return p && NV(TextureInitialize,p,btx());}
static void tx_end(void *o){NV(TextureFinalize,object_addr(o));}
static int dp_init(void *o,void *pool,uintptr_t off,int n){unsigned p=new_object(o);return p && NV(TexturePoolInitialize,p,object_addr(pool),off,n);}
static uintptr_t find_proc(uintptr_t d,const char *name){
    (void)d;
#define MATCH(s,f) if(!strcmp(name,"nvn"#s))return (uintptr_t)f
    MATCH(MemoryPoolBuilderSetDefaults,mp_defaults);MATCH(MemoryPoolBuilderSetDevice,mp_device);
    MATCH(MemoryPoolBuilderSetStorage,mp_storage);MATCH(MemoryPoolInitialize,mp_init);
    MATCH(MemoryPoolFinalize,mp_end);MATCH(TextureBuilderSetDefaults,tx_defaults);
    MATCH(TextureBuilderSetDevice,tx_device);MATCH(TextureBuilderSetFormat,tx_format);
    MATCH(TextureBuilderSetLevels,tx_levels);MATCH(TextureBuilderSetFlags,tx_flags);
    MATCH(TextureBuilderSetSize2D,tx_size);MATCH(TextureBuilderSetStorage,tx_storage);
    MATCH(TextureBuilderGetStorageSize,tx_required);MATCH(TextureInitialize,tx_init);
    MATCH(TextureFinalize,tx_end);MATCH(TexturePoolInitialize,dp_init);
    MATCH(CommandBufferClearColor,out_clear);MATCH(CommandBufferBarrier,out_barrier);
    MATCH(TexturePoolRegisterTexture,out_reg_texture);
#undef MATCH
    return 0;
}

#define ENTER(name,expr) static void on_##name(Cpu *c){ \
    Cpu *prev=active_cpu;active_cpu=c;current_lr=c->r[14]; \
    expr;active_cpu=prev;current_lr=prev?prev->r[14]:0; }
#define A(i) c->r[i]
#define STACK(n) LD32(A(13)+4*(n))
#define WIDE LD64(A(13))
#define R4 A(0),A(1),A(2),A(3)
ENTER(begin,begin(A(0)))
ENTER(bind_program,bind_program(A(0),A(1),A(2)))
ENTER(reg_texture,reg_texture(R4))
ENTER(reg_image,reg_image(R4))
ENTER(present,present(A(0),A(1),A(2)))
ENTER(viewport,viewport(R4,STACK(0)))
ENTER(attrib,attrib(A(0),A(1),guest_ptr(A(2))))
ENTER(stream,stream(A(0),A(1),guest_ptr(A(2))))
ENTER(vertex_buffer,vertex_buffer(A(0),A(1),((uint64_t)A(3)<<32)|A(2),STACK(0)))
ENTER(vertex_buffers,vertex_buffers(A(0),A(1),A(2),guest_ptr(A(3))))
ENTER(targets,targets(A(0),A(1),guest_ptr(A(2)),guest_ptr(A(3)),STACK(0),STACK(1)))
ENTER(bind_texture,bind_texture(A(0),A(1),A(2),WIDE))
ENTER(uniform,uniform(A(0),A(1),A(2),WIDE,STACK(2)))
ENTER(arrays,arrays(R4))
ENTER(elements,elements(R4,WIDE))
ENTER(elements_base,elements_base(R4,WIDE,STACK(2)))
ENTER(pool,remember_pool(A(0),A(1)))
#define STATE(fn) ENTER(fn,fn(A(0),guest_ptr(A(1))))
STATE(channel_state)
STATE(polygon_state)
STATE(color_state)
STATE(depth_state)
STATE(blend_state)
#undef STATE
#undef R4
#undef WIDE
#undef STACK
#undef A
#undef ENTER
#undef NV
#undef LOHI

