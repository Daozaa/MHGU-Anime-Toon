enum SceneProgram { SCENE_GRADE=1, SCENE_BLOOM, SCENE_BLOOM_EXTRACT, SCENE_OVERLAY };

static struct { uintptr_t program; enum SceneProgram kind; } scene_programs[64];
static unsigned scene_program_count;
static float scene_buffers[32][SCENE_WORDS] __attribute__((aligned(256)));
static const float scene_neutral[SCENE_WORDS] __attribute__((aligned(256))) = { [SC_GAIN]=1.f };
_Static_assert(SC_ROWS+8*(SC_ROW_COUNT+1)<=SCENE_WORDS,"Screen overlay samples must fit in the scene buffer");
static unsigned scene_slot, scene_key;
static bool grade_observed, bloom_observed, threshold_observed;
static float grade_inverse[3][4], gamma_inverse[3], bloom_strength, bloom_threshold;
static uintptr_t graded_target;
static unsigned scene_height, overlay_count;
static void advance_render_fix(unsigned scene);
static struct { float gain[3], offset[3], white[3]; } screen_rows[SC_ROW_COUNT];

static void register_scene_program(uintptr_t program,const uint32_t *shader)
{
    if(!shader[22] || !shader[27] || scene_program_count>=sizeof(scene_programs)/sizeof(scene_programs[0])) return;
    const uint32_t *wrapper=guest_ptr(shader[27]);
    if(wrapper[6]<256 || wrapper[6]>0x10000) return;
    const uint64_t *code=guest_ptr(shader[22]);
    uint64_t expected;
    enum SceneProgram kind;
    switch(code[0x88/8]){
    case U64(0xE003FF87CFF7FF08): kind=SCENE_GRADE; expected=U64(0x71E46E9128AC565F); break;
    case U64(0x0103F8000007F003): kind=SCENE_BLOOM; expected=U64(0xBE361320A2BF7032); break;
    case U64(0xE003FF87CFF7FF06): kind=SCENE_BLOOM_EXTRACT; expected=U64(0x0C0715650B8821DF); break;
    case U64(0xE003FF87CFF7FF04): kind=SCENE_OVERLAY; expected=U64(0xE560AE5487CE2FE2); break;
    default: return;
    }
    if(hash_code(code,256)!=expected) return;
    scene_programs[scene_program_count].program=program;
    scene_programs[scene_program_count++].kind=kind;
}

// Village ID survives Quit Game. A live local actor distinguishes the
// village from the save preview even on later visits to the title screen.
static uintptr_t local_actor(const uint32_t *gc)
{
    const uint32_t *players=guest_ptr(LD32(main_text+0x1885B58));
    return gc && gc[12]<4 && players?players[7+gc[12]]:0;
}

static unsigned active_scene(void)
{
    const uint8_t *control=guest_ptr(LD32(main_text+0x188CA48));
    if(!control || (control[0x48]==255 &&
       (control[0x4C]==255 || !local_actor((const uint32_t *)control)))) return 0;
    return 1u+control[0x48]+((unsigned)control[0x49]<<8)+((unsigned)control[0x4C]<<16)+
           ((unsigned)control[0x4D]<<24);
}

static float scene_clamp(float x,float lo,float hi)
{
    return x<lo?lo:x>hi?hi:x;
}

static const float *scene_uniform(UniformRange range,unsigned bytes)
{
    if(!range.gpu || range.size<bytes || range.gpu>UINT32_MAX-bytes || (range.gpu&3)) return 0;
    return guest_ptr(range.gpu);
}

static void blend_state(uintptr_t command,const uint8_t *values)
{
    State *s=state_for(command);
    if(s && values[0]==0){
        copy_bytes(s->blend_mode,values,sizeof(s->blend_mode));
        s->blend_source=values[1];
        s->blend_destination=values[2];
        s->blend_add=values[5]==1 && !values[7];
    }
    game_blend(command,values);
}

static void color_state(uintptr_t command,const uint8_t *values)
{
    State *s=state_for(command);
    if(s){s->blend=values[0]&1;copy_bytes(s->color_mode,values,4);}
    game_color(command,values);
}

static void depth_state(uintptr_t command,const uint8_t *values)
{
    State *s=state_for(command);
    if(s){
        s->depth_test=values[0]!=0;
        s->stencil=values[3]!=0;
        copy_bytes(s->depth_mode,values,sizeof(s->depth_mode));
    }
    game_depth_state(command,values);
}

static void viewport(uintptr_t command,int x,int y,int width,int height)
{
    State *s=state_for(command);
    if(s){
        s->width=x==0 && width>0?(unsigned)width:0;
        s->height=y==0 && height>0?(unsigned)height:0;
    }
    game_viewport(command,x,y,width,height);
}

static void vertex_buffer(uintptr_t command,unsigned index,uint64_t addr,unsigned size)
{
    State *s=state_for(command);
    if(s && index==0) s->first_vertex=(UniformRange){addr,size};
    game_vertex(command,index,addr,size);
}

static void vertex_buffers(uintptr_t command,unsigned first,unsigned count,const uint64_t *ranges)
{
    State *s=state_for(command);
    if(s && first==0 && count)
        s->first_vertex=(UniformRange){ranges[0],ranges[1]<=UINT32_MAX?(unsigned)ranges[1]:0};
    game_vertices(command,first,count,ranges);
}

static void reset_rows(void)
{
    for(unsigned i=0;i<SC_ROW_COUNT;i++){
        for(unsigned c=0;c<3;c++){
            screen_rows[i].gain[c]=1.f;
            screen_rows[i].offset[c]=0.f;
            screen_rows[i].white[c]=1.f;
        }
    }
    overlay_count=0;
}

static void observe_grade(const State *s)
{
    const float *m=scene_uniform(s->game_color[1],64);
    const float *weight=scene_uniform(s->game_color[2],16);
    const float *gamma=scene_uniform(s->game_color[3],12);
    if(!m || !weight || !gamma) return;
    float w=weight[3], mix[3][3], adjugate[3][3];
    if(!(w>=0.f && w<=1.01f)) return;
    for(unsigned r=0;r<3;r++){
        if(!(gamma[r]>=0.4f && gamma[r]<=2.5f && m[12+r]>=-0.5f && m[12+r]<=0.5f)) return;
        for(unsigned c=0;c<3;c++){
            float value=m[4*c+r];
            if(!(value>=-3.f && value<=3.f)) return;
            mix[r][c]=w*value+(r==c?1.f-w:0.f);
        }
    }
    for(unsigned r=0;r<3;r++){
        unsigned a=(r+1)%3,b=(r+2)%3;
        for(unsigned c=0;c<3;c++){
            unsigned x=(c+1)%3,y=(c+2)%3;
            adjugate[r][c]=mix[x][a]*mix[y][b]-mix[x][b]*mix[y][a];
        }
    }
    float det=mix[0][0]*adjugate[0][0]+mix[0][1]*adjugate[1][0]+mix[0][2]*adjugate[2][0];
    if(!(det>0.18f && det<8.f)) return;
    for(unsigned r=0;r<3;r++){
        gamma_inverse[r]=1.f/gamma[r];
        float offset=0.f;
        for(unsigned c=0;c<3;c++){
            // The scene resolve doubles RGB before applying this matrix.
            grade_inverse[r][c]=(0.5f/det)*adjugate[r][c];
            offset-=grade_inverse[r][c]*w*m[12+c];
        }
        grade_inverse[r][3]=offset;
    }
    grade_observed=true;
    graded_target=s->color_target;
    scene_height=s->height;
    bloom_observed=false;
    reset_rows();
}

static void observe_overlay(const State *s,int first)
{
    enum { ONE=2, SRC_ALPHA=5, ONE_MINUS_SRC_ALPHA=6, DST_COLOR=9 };
    bool multiply=s->blend_source==DST_COLOR && s->blend_destination==ONE_MINUS_SRC_ALPHA;
    bool alpha=s->blend_source==SRC_ALPHA && s->blend_destination==ONE_MINUS_SRC_ALPHA;
    bool add=s->blend_source==SRC_ALPHA && s->blend_destination==ONE;
    if(!(multiply || (grade_observed && (alpha || add)))) return;
    if(s->attrib[0]!=0x16 || s->attrib[1]!=0x10025 || s->attrib[2] || s->stride[0]!=12) return;
    struct GradientVertex { float x,y; uint32_t rgba; };
    UniformRange range=s->first_vertex;
    unsigned size=sizeof(struct GradientVertex);
    if(range.size<4*size || first<0 || (unsigned)first>(range.size-4*size)/size) return;
    unsigned offset=(unsigned)first*size;
    const struct GradientVertex *v=(const void *)scene_uniform(range,offset+4*size);
    if(!v) return;
    v+=first;
    if(!(v[0].x==-1.f && v[1].x==1.f && v[2].x==-1.f && v[3].x==1.f &&
         v[0].y==v[1].y && v[2].y==v[3].y && v[0].y<=16.f && v[2].y>=-16.f &&
         v[0].y-v[2].y>0.01f)) return;
    // A full-screen white or black solid fade remains a fade.
    if(alpha && v[0].rgba==v[1].rgba && v[0].rgba==v[2].rgba && v[0].rgba==v[3].rgba &&
       (!(v[0].rgba&0xffffff) || (v[0].rgba&0xffffff)==0xffffff)) return;
    unsigned top[4],bottom[4];
    for(unsigned c=0;c<4;c++){
        unsigned shift=8*c;
        top[c]=((v[0].rgba>>shift)&255)+((v[1].rgba>>shift)&255);
        bottom[c]=((v[2].rgba>>shift)&255)+((v[3].rgba>>shift)&255);
    }
    for(unsigned row=0;row<SC_ROW_COUNT;row++){
        float y=1.f-2.f*row/(SC_ROW_COUNT-1);
        if(y>v[0].y || y<v[2].y) continue;
        float t=(v[0].y-y)/(v[0].y-v[2].y);
        float a=(top[3]+t*((float)bottom[3]-top[3]))/510.f;
        for(unsigned c=0;c<3;c++){
            float rgb=(top[c]+t*((float)bottom[c]-top[c]))/510.f;
            float gain=(add?1.f:1.f-a)+(multiply?rgb:0.f);
            float offset=multiply?0.f:rgb*a;
            screen_rows[row].gain[c]*=gain;
            screen_rows[row].offset[c]=screen_rows[row].offset[c]*gain+offset;
            // Propagate the brightest representable colour through every blend.
            // A later dark gradient cannot undo an earlier saturated highlight.
            screen_rows[row].white[c]=scene_clamp(screen_rows[row].white[c]*gain+offset,0.f,1.f);
        }
    }
    overlay_count++;
    if(!grade_observed) scene_height=s->height;
}

#include "air.inc"

static void arrays(uintptr_t command,int mode,int first,int count)
{
    State *s=state_for(command);
    observe_depth_copy(s,count);
    if(s && mode==5 && count==4 && s->color_target && !s->depth_test && s->width && s->height){
        for(unsigned i=0;i<scene_program_count;i++){
            if(scene_programs[i].program!=s->program) continue;
            switch(scene_programs[i].kind){
            case SCENE_GRADE:
                if(!s->blend && s->width>=320 && s->height>=180) observe_grade(s);
                break;
            case SCENE_BLOOM: {
                const float *color=scene_uniform(s->game_color[0],12);
                if(s->blend && s->blend_add && s->blend_source==2 && s->blend_destination==2 &&
                   s->color_target==graded_target && color && color[0]>=0.f && color[0]<=2.f &&
                   color[1]>=0.f && color[1]<=2.f &&
                   color[2]>=0.f && color[2]<=2.f){
                    bloom_strength=scene_clamp(0.2126f*color[0]+0.7152f*color[1]+0.0722f*color[2],0.f,1.f);
                    bloom_observed=true;
                }
                break;
            }
            case SCENE_BLOOM_EXTRACT: {
                const float *settings=scene_uniform(s->game_color[1],16);
                if(!s->blend && settings && settings[3]>=0.f && settings[3]<=1.f){
                    bloom_threshold=settings[3];
                    threshold_observed=true;
                }
                break;
            }
            case SCENE_OVERLAY:
                if(s->blend && s->blend_add && s->width>=320 && s->height>=180 &&
                   (s->color_target==graded_target || !grade_observed)) observe_overlay(s,first);
                break;
            }
            break;
        }
    }
    if(!render_air(s,command,mode,first,count)) game_arrays(command,mode,first,count);
    composite_silhouette(s,mode,first,count);
}

static const float *scene_parameters(void)
{
    unsigned slot=__atomic_load_n(&scene_slot,__ATOMIC_ACQUIRE);
    return scene_buffers[slot][SC_ACTIVE] && scene_key==active_scene()?scene_buffers[slot]:scene_neutral;
}

static void present(uintptr_t queue,uintptr_t window,int texture)
{
    __atomic_store_n(&active_masks,drawn_masks,__ATOMIC_RELEASE);
    drawn_masks=0;
    update_silhouette_frame();
    ao_frame++;
    static bool logged,logged_overlay;
    unsigned next=(scene_slot+1)%32;
    float *p=scene_buffers[next];
    p[SC_ACTIVE]=scene_height && (grade_observed || overlay_count)?1.f:0.f;
    if(p[SC_ACTIVE]){
        // GU's world material already applied a factor of 0.5. Undo it
        // exactly, leaving intentional brightening to the lighting controls.
        p[SC_GAIN]=grade_observed?2.f:1.f;
        p[SC_HEIGHT_INV]=1.f/scene_height;
        float reserve=0.f;
        float bloom=0.f;
        if(bloom_observed && threshold_observed){
            bloom=2.3f*bloom_strength*scene_clamp((bloom_threshold-0.25f)/0.30f,0.f,1.f);
            reserve=scene_clamp((0.55f-bloom_threshold)/0.45f,0.f,1.f)*scene_clamp(bloom_strength,0.f,0.15f);
        }
        p[SC_BLOOM_START]=threshold_observed?0.5f*scene_clamp(bloom_threshold,0.10f,1.f):0.50f;
        p[SC_BLOOM_RESPONSE]=-bloom/(1.f+bloom);
        p[SC_INPUT_LIMIT]=grade_observed?0.50f:1.f;
        p[SC_COMPOSITE_LIMIT]=0.95f-reserve;
        // Render Fix v2's highlight shoulder, in the stock half-range.
        p[SC_FLAT_KNEE]=0.50f*(0.935f-reserve)-0.10f;
        p[SC_FLAT_SHOULDER]=grade_observed?10.f-1.f/(0.50f-p[SC_FLAT_KNEE]):0.f;
        for(unsigned c=0;c<3;c++){
            p[SC_GAMMA+c]=grade_observed?gamma_inverse[c]:1.f;
            for(unsigned i=0;i<4;i++)
                p[SC_INVERSE+4*c+i]=grade_observed?grade_inverse[c][i]:(i==c?1.f:0.f);
        }
        for(unsigned i=0;i<=SC_ROW_COUNT;i++){
            unsigned row=i<SC_ROW_COUNT?i:SC_ROW_COUNT-1;
            float luma=0.2126f*screen_rows[row].gain[0]+0.7152f*screen_rows[row].gain[1]+
                       0.0722f*screen_rows[row].gain[2];
            float fallback=scene_clamp(1.f/scene_clamp(luma,0.35f,2.5f),0.58f,1.24f);
            float white=1.f;
            for(unsigned c=0;c<3;c++){
                if(screen_rows[row].white[c]<white)white=screen_rows[row].white[c];
                float inv=1.f/scene_clamp(screen_rows[row].gain[c],0.22f,2.5f);
                p[SC_ROWS+8*i+c]=grade_observed?inv:fallback;
                p[SC_ROWS+8*i+4+c]=grade_observed?-screen_rows[row].offset[c]*inv:0.f;
            }
            p[SC_ROWS+8*i+3]=grade_observed?1.f/scene_clamp(white,0.22f,1.f)-1.f:0.f;
        }
        if(!logged){
            logged=true;
            trace("[Anime Toon] Observed the game's exposure pass");
        }
        if(overlay_count && !logged_overlay){
            logged_overlay=true;
            trace("[Anime Toon] Inverting %u scene color overlays",overlay_count);
        }
    }
    scene_key=active_scene();
    if(fog_key!=scene_key) fog_key=0;
    if(air_key!=scene_key) air_key=0;
    advance_render_fix(scene_key);
    __atomic_store_n(&scene_slot,next,__ATOMIC_RELEASE);
    grade_observed=bloom_observed=threshold_observed=false;
    graded_target=0;
    scene_height=0;
    reset_rows();
    game_present(queue,window,texture);
}
