// Material registrations may arrive on resource workers. Each slot has a
// single pending value. Only the render thread runs policy callbacks.
enum { ATX_CAPS=ATX_MATERIAL|ATX_FRAMES|ATX_STORAGE|ATX_SURFACE|ATX_OUTLINE|ATX_DRAWS,
       ATX_LIMIT=8, ATX_DISK_MAGIC=0x31585441 };
static AtxExtension atx_clients[ATX_LIMIT];
static unsigned atx_count,atx_exclusive,atx_current,atx_features;
static AtxExtension *atx_outline;
static const char *outfit_dir(unsigned);
typedef struct AtxNode {
    AtxMaterial m;
    unsigned decision,draw_frame;
    struct AtxNode *next,**prev;
} AtxNode;
typedef struct {
    AtxNode *live[REGISTER_SLOTS],*pending[REGISTER_SLOTS],*head,*retired;
    unsigned bits[REGISTER_SLOTS/32],pages[REGISTER_SLOTS/1024];
} AtxCache;
static AtxCache *atx_cache;
static unsigned atx_dirty,atx_token;
static AtxNode atx_removed;
static bool atx_prepare_cache(void)
{
    if(atx_cache)return true;
    AtxCache *c=malloc(sizeof(*c));
    if(!c)return false;
    for(unsigned i=0;i<sizeof(*c)/4;i++)((unsigned*)c)[i]=0;
    atx_cache=c;
    return true;
}
static unsigned atx_owner(unsigned owner)
{
    return owner==PLAYER_ALBEDO?ATX_HUNTER:owner==WEAPON_ALBEDO?ATX_WEAPON:
           owner==PALICO_ALBEDO?ATX_PALICO:ATX_OTHER;
}
static void atx_post(unsigned slot,AtxNode *node)
{
    AtxCache *c=atx_cache;
    AtxNode *old=__atomic_exchange_n(&c->pending[slot],node,__ATOMIC_ACQ_REL);
    if(old && old!=&atx_removed)free(old);
    __atomic_fetch_or(&c->bits[slot/32],1u<<(slot%32),__ATOMIC_RELEASE);
    __atomic_fetch_or(&c->pages[slot/1024],1u<<((slot/32)%32),__ATOMIC_RELEASE);
    __atomic_fetch_or(&atx_dirty,1u<<(slot/1024),__ATOMIC_RELEASE);
}
static void atx_drop(unsigned slot)
{
    if(atx_cache)atx_post(slot,&atx_removed);
}
static void atx_queue(unsigned slot,const char *path,unsigned owner,unsigned flags,unsigned type,bool equip)
{
    if(!atx_cache)return;
    AtxNode *node=malloc(sizeof(*node));
    if(!node){atx_drop(slot);return;}
    AtxMaterial *m=&node->m;
    m->size=sizeof(*m);m->slot=slot;m->owner=atx_owner(owner);
    m->flags=(type==MATERIAL_CONSTANT?ATX_CONSTANT:0) | (equip?ATX_EQUIPMENT:0) |
        (((type==MATERIAL_CONSTANT || player_texture[slot]) && equip)?ATX_ELIGIBLE:0) |
        (flags&PLAYER_CUTOUT?ATX_CUTOUT:0) | (flags&PLAYER_FLAT_BLEND?ATX_BLENDED:0);
    m->material_type=type;
    unsigned n=0;
    while(n<64 && path[n]){m->path[n]=path[n];n++;}
    while(n<sizeof(m->path))m->path[n++]=0;
    m->group=wardrobe_group(m->path);
    m->directory=m->group?outfit_dir(m->group):0;
    atx_post(slot,node);
}
static void atx_decide(AtxNode *node)
{
    unsigned d=0;
    for(unsigned j=0;j<atx_count;j++){
        const AtxExtension *e=atx_clients+j;
        if(!e->on_material)continue;
        unsigned result=e->on_material(&node->m);
        if(e==atx_outline)d|=result&ATX_MATCH;
        if(e->required&ATX_SURFACE)d|=result&(ATX_ADMIT|ATX_KEEP_STOCK);
    }
    node->decision=d;
}
static void atx_replace(AtxCache *c,unsigned slot)
{
    AtxNode *node=__atomic_exchange_n(&c->pending[slot],0,__ATOMIC_ACQUIRE);
    if(!node)return;
    AtxNode *old=c->live[slot];
    if(old){
        c->live[slot]=0;
        *old->prev=old->next;
        if(old->next)old->next->prev=old->prev;
        for(unsigned j=0;j<atx_count;j++)if(atx_clients[j].on_release)
            atx_clients[j].on_release(slot,old->m.token);
        old->next=c->retired;c->retired=old;
    }
    if(node==&atx_removed)return;
    if(!++atx_token)atx_token++;
    node->m.token=atx_token;
    node->draw_frame=ao_frame-1;
    node->next=c->head;node->prev=&c->head;
    if(c->head)c->head->prev=&node->next;
    c->head=c->live[slot]=node;
    atx_decide(node);
}
static void atx_sync(void)
{
    AtxCache *c=atx_cache;
    unsigned pages=__atomic_exchange_n(&atx_dirty,0,__ATOMIC_ACQUIRE);
    for(;pages;pages&=pages-1){
        unsigned page=__builtin_ctz(pages);
        unsigned words=__atomic_exchange_n(&c->pages[page],0,__ATOMIC_ACQUIRE);
        for(;words;words&=words-1){
            unsigned word=page*32+__builtin_ctz(words);
            unsigned slots=__atomic_exchange_n(&c->bits[word],0,__ATOMIC_ACQUIRE);
            for(;slots;slots&=slots-1)atx_replace(c,word*32+__builtin_ctz(slots));
        }
    }
}
static unsigned atx_tags(unsigned slot)
{
    unsigned tags=player_texture[slot];
    if(!(atx_exclusive&ATX_SURFACE))return tags;
    const AtxNode *entry=atx_cache->live[slot];
    if(!entry || !(entry->m.flags&ATX_EQUIPMENT))return tags;
    if(entry->decision&ATX_KEEP_STOCK)return 0;
    if(!(entry->decision&ATX_ADMIT) || tags)return tags;
    unsigned owner=mask_owner[slot]&MODEL_OWNERS;
    if(!owner)return 0;
    if((entry->m.flags&ATX_CUTOUT) && (owner&TWO_SIDED_OWNERS))owner|=PLAYER_CUTOUT;
    if(entry->m.flags&ATX_BLENDED)owner|=PLAYER_FLAT_BLEND;
    return owner;
}
static AtxFrame atx_settings[128];
static AtxStyle atx_style;
static float (*atx_uniforms)[128][64];
static unsigned atx_drawn,atx_matched,atx_composited,atx_custom,atx_lines,atx_filter;
static void atx_publish(unsigned index,unsigned owners)
{
    AtxFrame *s=&atx_settings[index];
    s->size=sizeof(*s);
    s->enabled=(owners&PLAYER_ALBEDO?1:0)|(owners&WEAPON_ALBEDO?2:0)|(owners&PALICO_ALBEDO?4:0);
    s->shading=settings[TOON_shading_enabled];s->shadow=fx.v[SELF_ON];s->bloom=bloom_cfg.enabled;
    s->outline=settings[TOON_outline];s->width_px=settings[TOON_line_width];
    s->opacity=settings[TOON_line_opacity];s->light_quality=settings[TOON_quality]==QUALITY_LIGHT;
    s->rgb=(settings[TOON_line_red]<<16)|(settings[TOON_line_green]<<8)|settings[TOON_line_blue];
}
static void atx_frame(void)
{
    AtxFrame f;
    copy_bytes(&f,&atx_settings[__atomic_load_n(&parameter_slot,__ATOMIC_ACQUIRE)],sizeof(f));
    f.frame=ao_frame;f.scene=active_scene();f.drawn=atx_drawn;f.matched=atx_matched;f.composited=atx_composited;
    atx_drawn=atx_matched=atx_composited=0;
    unsigned refresh=0;
    for(unsigned i=0;i<atx_count;i++)if(atx_clients[i].on_frame)
        refresh|=atx_clients[i].on_frame(&f);
    if(atx_cache){
        while(atx_cache->retired){
            AtxNode *n=atx_cache->retired;
            atx_cache->retired=n->next;free(n);
        }
        if(refresh&ATX_REFRESH)for(AtxNode *n=atx_cache->head;n;n=n->next)atx_decide(n);
        atx_sync();
    }
    if(!atx_outline)return;
    atx_style.size=sizeof(atx_style);
    for(unsigned i=0;i<3;i++)atx_style.line[i]=(AtxLine){ATX_HOST,f.width_px,f.opacity,f.rgb};
    atx_outline->on_style(&f,&atx_style);
    atx_custom=atx_lines=atx_filter=0;
    if(f.light_quality)return;
    for(unsigned i=0;i<3;i++){
        AtxLine *p=atx_style.line+i;
        unsigned bit=1u<<i;
        if(p->mode>ATX_MATCHED || p->width_px<1 || p->width_px>6 || p->opacity>100 || p->rgb>0xffffff)
            p->mode=ATX_HOST;
        if(p->mode==ATX_HOST)*p=(AtxLine){f.outline?ATX_ALL:ATX_OFF,f.width_px,f.opacity,f.rgb};
        else atx_custom|=bit;
        if((f.enabled&bit) && p->mode!=ATX_OFF && p->opacity){
            atx_lines|=bit;
            if(p->mode==ATX_MATCHED)atx_filter|=bit;
        }
    }
}
static bool atx_observe(unsigned slot,unsigned owner,unsigned flags)
{
    AtxNode *n=atx_cache?atx_cache->live[slot]:0;
    if(!n || n->m.owner!=owner)return false;
    bool match=(n->decision&ATX_MATCH)!=0;
    if(match)atx_matched|=owner;
    if(n->draw_frame!=ao_frame && (atx_features&ATX_DRAWS)){
        n->draw_frame=ao_frame;
        for(unsigned j=0;j<atx_count;j++)if(atx_clients[j].on_drawn)
            atx_clients[j].on_drawn(&n->m,flags|(match?ATX_SELECTED:0));
    }
    return match;
}
