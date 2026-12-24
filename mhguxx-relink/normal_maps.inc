// Explicit model opt-in: the MRL has an extra texture-table name formed
// from its Base Color name plus "_ATN". The game does not load that entry.
enum { NORMAL_MAPS=64, NORMAL_MODELS=128, NORMAL_STORE_BYTES=48*1024*1024,
       TEXTURE_ALLOCATOR=0x86C41C, TEXTURE_REGISTER_RETURN=0x86C4F0,
       TEXTURE_POOL_OFFSET=0x540, TEXTURE_WORDS=256,
       NORMAL_MAP_MISSING=~0u,
       NORMAL_TEXTURE=2, MATERIAL_TEXTURE=3, TEXTURE_ID_MASK=0xFFFFF };
typedef struct {
    uint32_t magic, width, height, levels, bytes;
} NormalHeader;
typedef struct {
    char path[64];
    unsigned map, slot, material;
    bool normal;
} NormalModel;
static NormalModel normal_models[NORMAL_MODELS];
static uint8_t normal_model_index[REGISTER_SLOTS];
static struct {
    char path[64];
    NormalHeader header;
    const void *payload;
    uint64_t object[32], pool[32];
    unsigned slot;
    bool material;
} normal_maps[NORMAL_MAPS];
static uintptr_t normal_game_pool;
// One immutable backing per loaded texture. The total aligned size is still
// capped at 48 MiB and the 64 descriptor slots have the same lifetimes.
static void (*pool_defaults)(void *);
static void (*pool_device)(void *,uintptr_t);
static void (*pool_storage)(void *,void *,unsigned);
static int (*pool_init)(void *,void *);
static void (*pool_finalize)(void *);
static unsigned normal_used, normal_end;
static bool normal_api_ready;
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
    if(!n || n>=60) return;
    unsigned index=normal_model_index[slot];
    if(!index){
        unsigned free_slot=0;
        while(free_slot<NORMAL_MODELS && normal_models[free_slot].slot) free_slot++;
        if(free_slot==NORMAL_MODELS) return;
        normal_model_index[slot]=index=free_slot+1;
    }
    NormalModel *model=&normal_models[index-1];
    char path[64];
    copy_bytes(path,base,n);
    copy_bytes(path+n,"_ATN",5);
    if(!model->slot || !name_equal(path,model->path)){
        copy_bytes(model->path,path,n+5);
        model->slot=slot;
        model->map=model->material=0;
        model->normal=false;
    }
    for(unsigned i=0;i<count && !model->normal;i++){
        const uint32_t *entry=(const void *)(table+76*i);
        if(entry[0]==MRL_TEXTURE && name_equal(path,(const char *)(entry+3))) model->normal=true;
    }
}

static bool init_normal_api(void)
{
    if(normal_api_ready) return true;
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
    PROC(pool_defaults,"MemoryPoolBuilderSetDefaults");
    PROC(pool_device,"MemoryPoolBuilderSetDevice");
    PROC(pool_storage,"MemoryPoolBuilderSetStorage");
    PROC(pool_init,"MemoryPoolInitialize");
    PROC(pool_finalize,"MemoryPoolFinalize");
#undef PROC
    if(!normal_builder_defaults || !normal_builder_device || !normal_builder_size || !normal_builder_levels ||
       !normal_builder_format || !normal_builder_storage || !normal_storage_size || !normal_texture_init ||
       !pool_defaults || !pool_device || !pool_storage || !pool_init)
        return false;
    normal_api_ready=true;
    return true;
}

static unsigned reserve_normal_slot(uintptr_t texture)
{
    // Retain the current game's descriptor pool. Its bone and AO textures
    // are already registered by the time the first frame.
    const uint32_t *entry=guest_ptr(main_text+TEXTURE_ALLOCATOR);
    if(entry[0]!=0xE92D4070 || entry[1]!=0xE590250C ||
       entry[2]!=0xE590C004 || entry[46]!=0xE2800D15)
        return 0;
    uint32_t *manager=guest_ptr(normal_game_pool-TEXTURE_POOL_OFFSET);
    unsigned first=manager[1];
    unsigned cursor=manager[0x50C/4];
    if(!first || first>TEXTURE_ID_MASK-32*TEXTURE_WORDS || cursor>=TEXTURE_WORDS) return 0;
    // The allocator skips its current word. Avoid calling its index-zero
    // fallback when no other word has a free descriptor.
    for(unsigned i=1;i<TEXTURE_WORDS;i++){
        if(manager[3+((cursor+i)%TEXTURE_WORDS)]==~0u) continue;
        uint32_t slot=0,args[]={H2G(manager),object_addr((void*)texture)};
        if(!args[1] || rm.guest_call(api,main_text+TEXTURE_ALLOCATOR,args,2,&slot))return 0;
        return slot;
    }
    return 0;
}

static bool valid_normal_header(const NormalHeader *header,uint64_t file_size,bool material)
{
    unsigned w=header->width, h=header->height;
    if(header->magic!=(material?0x314D5441u:0x314E5441u) || w<16 || w>(material?1024u:2048u) || h<16 || h>(material?1024u:2048u) ||
       (w&(w-1)) || (h&(h-1))) return false;
    unsigned max_levels=32u-(unsigned)__builtin_clz(w|h);
    return header->levels && header->levels<=max_levels && header->bytes &&
           header->bytes<=NORMAL_STORE_BYTES &&
           file_size==sizeof(*header)+(uint64_t)header->bytes;
}

#include "wardrobe.inc"
typedef int (*AssetConsumer)(void*,const void*,uint32_t);
typedef int (*WardrobeVisit)(uint32_t,const char*,AssetConsumer,void*);
typedef struct { const char *name,*path; bool material; unsigned slot; } MapRequest;
static struct {char name[64]; bool material; unsigned slot;} aliases[512];
static unsigned alias_count, map_failures, direct_views;
static uint64_t map_saved;
static int unavailable(MapRequest *r,const char *reason){
    map_failures++;
    if(map_failures<20 || !(map_failures%100))
        trace("[Anime Toon] Sidecar fallback %s: %s",r->path,reason);
    return 0;
}
// Called synchronously while the external read-only mapping is still valid.
// On a hit the original immutable GPU texture stays alive, with its original ID.
static int upload_map(void *ctx,const void *src,uint32_t size){
    MapRequest *r=ctx;
    bool material=r->material;
    NormalHeader h;
    if(size<sizeof h)return unavailable(r,"short header");
    memcpy(&h,src,sizeof h);
    if(!valid_normal_header(&h,size,material))return unavailable(r,"invalid header");
    const unsigned char *pixels=(const unsigned char*)src+sizeof h;
    unsigned bytes=(h.bytes+4095)&~4095u;
    for(unsigned i=0;i<normal_used;i++){
        if(normal_maps[i].material!=material || memcmp(&h,&normal_maps[i].header,sizeof h) ||
           memcmp(pixels,normal_maps[i].payload,h.bytes))continue;
        r->slot=normal_maps[i].slot;
        if(alias_count<sizeof aliases/sizeof aliases[0]){
            unsigned k=alias_count++;
            strcpy(aliases[k].name,r->name);
            aliases[k].material=material;
            aliases[k].slot=r->slot;
            map_saved+=bytes;
            trace("[Anime Toon] Shared identical texture %s slot=%u saved=%u",r->path,r->slot,bytes);
        }
        return 1;
    }
    if(normal_used==NORMAL_MAPS || bytes>NORMAL_STORE_BYTES-normal_end)return unavailable(r,"map cache full");
    if(!init_normal_api())return unavailable(r,"NVN texture API unavailable");
    uint64_t builder[32]={0};
    normal_builder_defaults(builder);
    normal_builder_device(builder,silhouette_device);
    normal_builder_size(builder,h.width,h.height);
    normal_builder_format(builder,material?0x25:0x4B);
    normal_builder_levels(builder,h.levels);
    if(h.bytes!=normal_storage_size(builder))return unavailable(r,"texture storage size mismatch");
    void *raw=gpu_alloc(bytes+4095);
    if(!raw)return unavailable(r,"guest allocation failed");
    void *data=(void *)(((uintptr_t)raw+4095u)&~(uintptr_t)4095);
    uint64_t mb[16]={0};
    uint64_t *pool=normal_maps[normal_used].pool;
    pool_defaults(mb);
    pool_device(mb,silhouette_device);
    pool_storage(mb,data,bytes);
    memcpy(data,pixels,h.bytes);
    if(!pool_init(pool,mb)){
        gpu_free(raw,bytes+4095);
        return unavailable(r,"pool init failed");
    }
    normal_builder_storage(builder,pool,0);
    void *object=normal_maps[normal_used].object;
    bool created=normal_texture_init(object,builder)!=0;
    if(created)r->slot=reserve_normal_slot((uintptr_t)object);
    if(!r->slot){
        void (*finish)(void *)=(void *)silhouette_proc(silhouette_device,"nvnTextureFinalize");
        if(created && finish)finish(object);
        if((!created || finish) && pool_finalize){
            pool_finalize(pool);
            gpu_free(raw,bytes+4095);
        }
        return unavailable(r,"texture or descriptor unavailable");
    }
    normal_maps[normal_used].slot=r->slot;
    normal_maps[normal_used].material=material;
    normal_maps[normal_used].header=h;
    normal_maps[normal_used].payload=data;
    strcpy(normal_maps[normal_used].path,r->name);
    normal_used++;
    normal_end+=bytes;
    trace("[Anime Toon] Loaded %s %s (%ux%u, %u mips, game descriptor %u) map bytes=%u",
          material?"material mask":"BC5 normal map",r->path,h.width,h.height,h.levels,r->slot,normal_end);
    return 1;
}
static unsigned load_model_map(const char *name,bool material){
    for(unsigned i=0;i<normal_used;i++)
        if(material==normal_maps[i].material && name_equal(name,normal_maps[i].path))return normal_maps[i].slot;
    for(unsigned i=0;i<alias_count;i++)
        if(material==aliases[i].material && name_equal(name,aliases[i].name))return aliases[i].slot;
    char path[384];
    if(!sidecar(path,name,material))return 0;
    MapRequest req={name,path,material,0};
    if(!strncmp(path,"hw:/",4)){
        void *dll=GetModuleHandleA("hunter_wardrobe.dll");
        WardrobeVisit visit=dll?(WardrobeVisit)GetProcAddress(dll,"hw_asset_visit_v2"):NULL;
        if(visit){
            char *tail;
            unsigned index=strtoul(path+4,&tail,10);
            if(index && *tail=='/' && visit(index,tail+1,upload_map,&req)>0){
                if(!direct_views++)trace("[Anime Toon] Wardrobe mapped sidecar API v2 active");
            }
            return req.slot;
        }
    }
    unsigned file=igImFileOpen(path,"rb");
    if(!file)return 0;
    upload_map(&req,files[file].data,(uint32_t)files[file].size);
    igImFileClose(file);
    return req.slot;
}

static unsigned mapped_texture(const State *s,unsigned slot,bool material)
{
    unsigned index=normal_model_index[slot];
    if(!index || !normal_game_pool || s->texture_pool!=normal_game_pool)
        return 0;
    NormalModel *model=&normal_models[index-1];
    if(!material && !model->normal) return 0;
    unsigned *cached=material?&model->material:&model->map;
    unsigned id=*cached;
    if(!id){
        id=load_model_map(model->path,material);
        *cached=id?id:NORMAL_MAP_MISSING;
        if(!id && !material) trace("[Anime Toon] Normal map unavailable for %s. Using vertex normals.",model->path);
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
