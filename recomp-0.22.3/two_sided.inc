typedef struct {
    uint64_t indices, vertices;
    int mode, type, count, base;
} DrawGeometry;

typedef struct {
    DrawGeometry draw;
    unsigned albedo_slot,next;
} ToonGeometry;

static ToonGeometry toon_geometry[2][128];
// One-based chains retain collisions and the previous frame's full draw identity.
static uint8_t geometry_heads[2][256];
static unsigned geometry_bucket(const DrawGeometry *d)
{
    return ((d->indices>>4)^(d->vertices>>5)^d->count^d->base)&255;
}
static unsigned geometry_count[2], geometry_frame, geometry_scene;
static bool preserve_equipment_sides;
static unsigned active_scene(void);

static void detect_render_fix(void)
{
    // Only carry the patch's two-sided policy when Forge loaded its hooks.
    if((uintptr_t)game_polygon<0x03200000 || (uintptr_t)game_elements<0x03200000) return;
    unsigned file=igImFileOpen("app:/nativeNX/plugins/character_render_fix.nro","rb");
    if(file){
        igImFileClose(file);
        preserve_equipment_sides=true;
    }
}

static void channel_state(uintptr_t command,const uint8_t *values)
{
    State *s=state_for(command);
    if(s){
        s->color_mask=values[0]&15;
        copy_bytes(s->channel_mode,values,sizeof(s->channel_mode));
    }
    game_channels(command,values);
}

static void polygon_state(uintptr_t command,const uint8_t *values)
{
    State *s=state_for(command);
    if(s){
        for(unsigned i=0;i<sizeof(s->polygon);i++) s->polygon[i]=values[i];
        s->polygon_bound=true;
    }
    game_polygon(command,values);
}

static bool same_draw(const DrawGeometry *a,const DrawGeometry *b)
{
    return a->indices==b->indices && a->vertices==b->vertices && a->mode==b->mode &&
           a->type==b->type && a->count==b->count && a->base==b->base;
}

static bool is_toon_geometry(const State *s,bool shaded,const DrawGeometry *draw)
{
    if(!draw->indices || !draw->vertices) return false;
    if(shaded){
        unsigned slot=s->atlas_slot[0];
        // Carry the patch across the temporary Toon program substitution.
        if(!(player_texture[slot]&TWO_SIDED_OWNERS) || s->color_mask!=15) return false;
        unsigned *used=&geometry_count[geometry_frame];
        if(*used<sizeof(toon_geometry[0])/sizeof(toon_geometry[0][0])){
            uint8_t *head=&geometry_heads[geometry_frame][geometry_bucket(draw)];
            toon_geometry[geometry_frame][*used]=(ToonGeometry){*draw,slot,*head};
            *head=++(*used);
        }
        return true;
    }
    if(!s->depth || s->stencil || (s->colors && (s->colors!=1 || s->color_mask!=4 || s->blend)))
        return false;
    unsigned previous=geometry_frame^1;
    unsigned link=geometry_heads[previous][geometry_bucket(draw)];
    if(!link || geometry_scene!=active_scene()) return false;
    unsigned owners=__atomic_load_n(&enabled_owners,__ATOMIC_ACQUIRE)&TWO_SIDED_OWNERS;
    while(link){
        const ToonGeometry *entry=&toon_geometry[previous][link-1];
        link=entry->next;
        if((player_texture[entry->albedo_slot]&owners) && same_draw(&entry->draw,draw))
            return true;
    }
    return false;
}

static bool bind_two_sided(const State *s,bool shaded,const DrawGeometry *draw)
{
    enum { CULL_BACK=2 };
    if(!preserve_equipment_sides || !s || !s->depth_test ||
       (!shaded && (!s->polygon_bound || s->polygon[0]!=CULL_BACK)) ||
       !(__atomic_load_n(&enabled_owners,__ATOMIC_ACQUIRE)&TWO_SIDED_OWNERS) ||
       !is_toon_geometry(s,shaded,draw) || !s->polygon_bound || s->polygon[0]!=CULL_BACK)
        return false;

    uint8_t polygon[]={0,s->polygon[1],s->polygon[2],s->polygon[3]};
    game_polygon(s->command,polygon);
    static unsigned logged;
    unsigned pass=shaded?1:s->colors?2:4;
    if(!(logged&pass)){
        logged|=pass;
        forge_log_trace("[Anime Toon] Preserved two-sided equipment geometry in the %s pass",
                        shaded?"color":s->colors?"screen shadow":"depth");
    }
    return true;
}

static void advance_geometry(unsigned scene)
{
    geometry_scene=scene;
    geometry_frame^=1;
    geometry_count[geometry_frame]=0;
    for(unsigned i=0;i<256;i++)geometry_heads[geometry_frame][i]=0;
}
