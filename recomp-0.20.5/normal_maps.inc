// Explicit model opt-in: the MRL has an extra texture-table name formed
// from its Base Color name plus "_ATN". The game does not load that entry.
enum { NORMAL_MAPS=16, NORMAL_MODELS=128, NORMAL_STORE_BYTES=12*1024*1024,
       TEXTURE_ALLOCATOR=0x86C41C, TEXTURE_REGISTER_RETURN=0x86C4F0,
       TEXTURE_POOL_OFFSET=0x540, TEXTURE_WORDS=256,
       NORMAL_MAP_MISSING=~0u,
       NORMAL_TEXTURE=2, TEXTURE_ID_MASK=0xFFFFF };
typedef struct {
    uint32_t magic, width, height, levels, bytes;
} NormalHeader;
typedef struct {
    char path[64];
    unsigned map, slot;
} NormalModel;
static NormalModel normal_models[NORMAL_MODELS];
static uint8_t normal_model_index[REGISTER_SLOTS];
static struct {
    char path[64];
    uint64_t object[32];
    unsigned slot;
} normal_maps[NORMAL_MAPS];
static uintptr_t normal_game_pool;
static uint8_t normal_memory[NORMAL_STORE_BYTES] __attribute__((aligned(4096)));
static uint64_t normal_memory_pool[32];
static unsigned normal_used, normal_end;
static bool normal_pool_ready;
static void (*normal_builder_defaults)(void *);
static void (*normal_builder_device)(void *,uintptr_t);
static void (*normal_builder_size)(void *,int,int);
static void (*normal_builder_levels)(void *,int);
static void (*normal_builder_format)(void *,int);
static void (*normal_builder_storage)(void *,void *,uintptr_t);
static unsigned (*normal_storage_size)(void *);
static int (*normal_texture_init)(void *,const void *);

static void clear_normal_model(unsigned index)
{
    if(index>=REGISTER_SLOTS || !normal_model_index[index]) return;
    NormalModel *model=&normal_models[normal_model_index[index]-1];
    model->slot=0;
    normal_model_index[index]=0;
}

static bool name_equal(const char *a,const char *b)
{
    while(*a && *a==*b) { ++a; ++b; }
    return *a==*b;
}

static void register_normal_model(unsigned slot,const char *base,const uint8_t *table,unsigned count)
{
    unsigned n=0;
    while(n<60 && base[n]) n++;
    if(n>=60) return;
    char path[64];
    copy_bytes(path,base,n);
    copy_bytes(path+n,"_ATN",5);
    for(unsigned i=0;i<count;i++){
        const uint32_t *entry=(const void *)(table+76*i);
        const char *name=(const void *)(entry+3);
        if(entry[0]==MRL_TEXTURE && name_equal(path,name)){
            unsigned index=normal_model_index[slot];
            if(!index){
                unsigned free_slot=0;
                while(free_slot<NORMAL_MODELS && normal_models[free_slot].slot) free_slot++;
                if(free_slot==NORMAL_MODELS) return;
                index=free_slot+1;
                normal_model_index[slot]=index;
            }
            NormalModel *model=&normal_models[index-1];
            if(!model->slot || !name_equal(path,model->path)){
                copy_bytes(model->path,path,n+5);
                model->slot=slot;
                model->map=0;
            }
            return;
        }
    }
}

static bool init_normal_pool(void)
{
    if(normal_pool_ready) return true;
    if(!silhouette_proc) return false;
    uintptr_t device=silhouette_device;
#define PROC(var,name) var=(__typeof__(var))silhouette_proc(device,"nvn" name)
    PROC(normal_builder_defaults,"TextureBuilderSetDefaults");
    PROC(normal_builder_device,"TextureBuilderSetDevice");
    PROC(normal_builder_size,"TextureBuilderSetSize2D");
    PROC(normal_builder_levels,"TextureBuilderSetLevels");
    PROC(normal_builder_format,"TextureBuilderSetFormat");
    PROC(normal_builder_storage,"TextureBuilderSetStorage");
    PROC(normal_storage_size,"TextureBuilderGetStorageSize");
    PROC(normal_texture_init,"TextureInitialize");
    void (*defaults)(void *);
    void (*builder_device)(void *,uintptr_t);
    void (*storage)(void *,void *,unsigned);
    int (*init)(void *,void *);
    PROC(defaults,"MemoryPoolBuilderSetDefaults");
    PROC(builder_device,"MemoryPoolBuilderSetDevice");
    PROC(storage,"MemoryPoolBuilderSetStorage");
    PROC(init,"MemoryPoolInitialize");
#undef PROC
    if(!normal_builder_defaults || !normal_builder_device || !normal_builder_size || !normal_builder_levels ||
       !normal_builder_format || !normal_builder_storage || !normal_storage_size || !normal_texture_init ||
       !defaults || !builder_device || !storage || !init)
        return false;
    uint64_t builder[16]={0};
    defaults(builder);
    builder_device(builder,device);
    storage(builder,normal_memory,sizeof(normal_memory));
    normal_pool_ready=init(normal_memory_pool,builder)!=0;
    return normal_pool_ready;
}

static unsigned reserve_normal_slot(uintptr_t texture)
{
    // Retain the current game's descriptor pool. Its bone and AO textures
    // are already registered by the time Forge's first update runs.
    const uint32_t *entry=(const void *)(main_text+TEXTURE_ALLOCATOR);
    if(entry[0]!=0xE92D4070 || entry[1]!=0xE590250C ||
       entry[2]!=0xE590C004 || entry[46]!=0xE2800D15)
        return 0;
    uint32_t *manager=(void *)(normal_game_pool-TEXTURE_POOL_OFFSET);
    unsigned first=manager[1];
    unsigned cursor=manager[0x50C/4];
    if(!first || first>TEXTURE_ID_MASK-32*TEXTURE_WORDS || cursor>=TEXTURE_WORDS) return 0;
    // The allocator skips its current word. Avoid calling its index-zero
    // fallback when no other word has a free descriptor.
    for(unsigned i=1;i<TEXTURE_WORDS;i++){
        if(manager[3+((cursor+i)%TEXTURE_WORDS)]==~0u) continue;
        unsigned (*allocate)(void *,uintptr_t)=(void *)entry;
        return allocate(manager,texture);
    }
    return 0;
}

static bool valid_normal_header(const NormalHeader *header,uint64_t file_size)
{
    unsigned w=header->width, h=header->height;
    if(header->magic!=0x314E5441 || w<16 || w>2048 || h<16 || h>2048 ||
       (w&(w-1)) || (h&(h-1))) return false;
    unsigned max_levels=32u-(unsigned)__builtin_clz(w|h);
    return header->levels && header->levels<=max_levels && header->bytes &&
           header->bytes<=sizeof(normal_memory)-normal_end &&
           file_size==sizeof(*header)+(uint64_t)header->bytes;
}

static unsigned load_normal_map(const char *name)
{
    for(unsigned i=0;i<normal_used;i++)
        if(name_equal(name,normal_maps[i].path)) return normal_maps[i].slot;
    if(normal_used==NORMAL_MAPS || !init_normal_pool()) return 0;
    const char prefix[]="app:/nativeNX/anime_toon/normals/";
    char path[sizeof(prefix)+64+4];
    copy_bytes(path,prefix,sizeof(prefix)-1);
    unsigned offset=sizeof(prefix)-1;
    while(*name){
        char ch=*name++;
        if(ch!='\\' && ch!='_' && !(ch>='0' && ch<='9') &&
           !(ch>='a' && ch<='z') && !(ch>='A' && ch<='Z')) return 0;
        path[offset++]=ch=='\\'?'/':ch;
    }
    copy_bytes(path+offset,".atn",5);
    unsigned file=igImFileOpen(path,"rb");
    if(!file) return 0;
    NormalHeader h;
    unsigned slot=0;
    if(igImFileRead(&h,sizeof(h),1,file)==1 && valid_normal_header(&h,igImFileGetSize(file))){
        uint64_t builder[32]={0};
        normal_builder_defaults(builder);
        normal_builder_device(builder,silhouette_device);
        normal_builder_size(builder,h.width,h.height);
        normal_builder_format(builder,0x4B); // BC5 UNORM, linear RG.
        normal_builder_levels(builder,h.levels);
        if(h.bytes==normal_storage_size(builder) &&
           igImFileRead(normal_memory+normal_end,h.bytes,1,file)==1){
            normal_builder_storage(builder,normal_memory_pool,normal_end);
            if(normal_texture_init(normal_maps[normal_used].object,builder)){
                slot=reserve_normal_slot((uintptr_t)normal_maps[normal_used].object);
                if(!slot){
                    void (*finalize)(void *)=(void *)silhouette_proc(silhouette_device,"nvnTextureFinalize");
                    if(finalize) finalize(normal_maps[normal_used].object);
                    igImFileClose(file);
                    return 0;
                }
                normal_maps[normal_used].slot=slot;
                const char *at=path+sizeof(prefix)-1;
                char *dest=normal_maps[normal_used].path;
                for(;at<path+offset;at++) *dest++=*at=='/'?'\\':*at;
                *dest=0;
                normal_used++;
                normal_end=(normal_end+h.bytes+4095)&~4095u;
                forge_log_trace("[Anime Toon] Loaded BC5 normal map %s (%ux%u, %u mips, game descriptor %u)",
                                path,h.width,h.height,h.levels,slot);
            }
        }
    }
    igImFileClose(file);
    return slot;
}

static unsigned mapped_texture(const State *s,unsigned slot)
{
    unsigned index=normal_model_index[slot];
    if(!index || !normal_game_pool || s->texture_pool!=normal_game_pool)
        return 0;
    NormalModel *model=&normal_models[index-1];
    unsigned id=model->map;
    if(!id){
        id=load_normal_map(model->path);
        model->map=id?id:NORMAL_MAP_MISSING;
        if(!id) forge_log_trace("[Anime Toon] Normal map unavailable for %s. Using vertex normals.",model->path);
    }
    return id==NORMAL_MAP_MISSING?0:id;
}

static uint32_t packed_tangent(const State *s,uint32_t normal)
{
    unsigned stream=(normal>>8)&31;
    // The supported 28-byte skinned format packs signed XYZ and handedness.
    if(stream>=16 || s->stride[stream]!=28 || normal>>13!=8 ||
       (s->attrib[0]&255)!=0x2B || (s->attrib[TANGENT_INPUT]&255))
        return 0;
    return normal+(4u<<13);
}
