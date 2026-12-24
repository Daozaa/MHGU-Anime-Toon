typedef struct { ConfigHeader h; unsigned used; uint8_t data[ATX_MAX_DATA]; } AtxRecord;

static int32_t atx_store(unsigned handle,void *out,const void *in,unsigned size)
{
    if(!handle || atx_current!=handle || !size || (!out && !in) || (in && size>ATX_MAX_DATA))
        return ATX_ARGUMENT;
    const AtxExtension *e=&atx_clients[handle-1];
    if(!(e->required&ATX_STORAGE))return ATX_ARGUMENT;
    char a[64]="atx_",b[64];
    unsigned n=sizeof("atx_")-1;
    for(unsigned j=0;e->id[j];j++)a[n++]=e->id[j];
    copy_bytes(a+n,"_a.bin",7);copy_bytes(b,a,n+7);b[n+1]='b';
    const char *paths[2]={a,b};
    AtxRecord *r=malloc(sizeof(*r)*2);
    if(!r)return ATX_IO;
    int result=ATX_IO;
    if(storage_mount()){
        bool found=record_load(paths,&r[0].h,&r[1].h,sizeof(*r),ATX_DISK_MAGIC);
        if(in){
            r->used=size;
            copy_bytes(r->data,in,size);
            for(unsigned i=size;i<sizeof(r->data);i++)r->data[i]=0;
            if(record_commit(paths,&r[0].h,&r[1].h,sizeof(*r),ATX_DISK_MAGIC))result=ATX_OK;
        }else if(!found)result=ATX_MISSING;
        else if(!r->used || r->used>size || r->used>ATX_MAX_DATA)result=ATX_ARGUMENT;
        else {copy_bytes(out,r->data,r->used);result=r->used;}

    }
    free(r);
    return result;
}
static int32_t atx_read(unsigned h,void *d,unsigned n){return atx_store(h,d,0,n);}
static int32_t atx_write(unsigned h,const void *d,unsigned n){return atx_store(h,0,d,n);}
static const AtxHost atx_host={sizeof(AtxHost),ATX_ABI,ATX_VERSION(10,0,0),ATX_CAPS,1,atx_read,atx_write};
static bool atx_valid_id(const char *id)
{
    for(unsigned i=0;i<32;i++){
        unsigned c=id[i];
        if(!c)return i>0;
        if(!(c>='a' && c<='z') && !(i && ((c>='0' && c<='9') || c=='_' || c=='-')))return false;
    }
    return false;
}
static const char *atx_check(AtxExtension *e)
{
    if(e->size!=sizeof(*e) || e->abi!=ATX_ABI)return "ABI or size";
    if(!atx_valid_id(e->id))return "id";
    if(e->required&~ATX_CAPS)return "capabilities";
    for(unsigned j=0;j<atx_count;j++)if(name_equal(e->id,atx_clients[j].id))return "duplicate id";
    if(atx_exclusive&e->required)return "policy occupied";
    if(!e->on_frame && !e->on_update && !e->on_drawn && !e->on_style && !e->on_material)return "no callbacks";
    if((!!(e->required&ATX_OUTLINE)!=!!e->on_style) ||
       ((e->required&ATX_SURFACE) && !e->on_material) ||
       ((e->on_release || e->on_material) && !(e->required&ATX_MATERIAL)) ||
       (e->on_drawn && !(e->required&ATX_DRAWS)) ||
       (e->on_frame && !(e->required&ATX_FRAMES)))return "callback contract";
    return 0;
}
typedef int32_t (*AtxEntry)(const AtxHost *,AtxExtension *);
static int atx_register(AtxEntry entry)
{
    if(!entry || atx_count>=ATX_LIMIT)return -1;
    AtxExtension *e=&atx_clients[atx_count];
    for(unsigned i=0;i<sizeof(*e);i++)((uint8_t*)e)[i]=0;
    const char *reason=entry(&atx_host,e)==ATX_OK?atx_check(e):"entry";
    if(!reason && (e->required&(ATX_MATERIAL|ATX_DRAWS|ATX_SURFACE|ATX_OUTLINE)) && !atx_prepare_cache())reason="material cache";
    void *line_block=0;
    if(!reason && e->on_style && !atx_uniforms){
        line_block=malloc(2*sizeof(*atx_uniforms)+255);
        if(!line_block)reason="line uniforms";
        else atx_uniforms=(void*)(((uintptr_t)line_block+255)&~(uintptr_t)255);
    }
    if(!reason && e->on_ready){
        atx_current=atx_count+1;
        if(e->on_ready(&atx_host,atx_current)!=ATX_OK)reason="initialization";
        atx_current=0;
    }
    if(reason){
        if(line_block){free(line_block);atx_uniforms=0;}
        if(atx_cache && !(atx_features&(ATX_MATERIAL|ATX_DRAWS|ATX_SURFACE|ATX_OUTLINE))){free(atx_cache);atx_cache=0;}
        trace("[ATX] rejected %s ABI %u: %s",atx_valid_id(e->id)?e->id:"?",e->abi,reason);
        return -1;
    }
    if(e->on_style)atx_outline=e;
    atx_exclusive|=e->required&(ATX_OUTLINE|ATX_SURFACE);
    atx_features|=e->required;
    atx_count++;
    trace("[ATX] ready %s ABI %u caps=%u",e->id,e->abi,e->required);
    __atomic_store_n(&atx_active,atx_count,__ATOMIC_RELEASE);
    return 0;
}
static void atx_update(float dt)
{
    for(unsigned i=0;i<atx_count;i++)if(atx_clients[i].on_update){
        atx_current=i+1;
        atx_clients[i].on_update(dt);
        atx_current=0;
    }
}
