// GU resolves the sun atlas into blue on a separate camera-sized target.
// Record the attachment only while the corresponding light block is live.
static const float *scene_uniform(UniformRange,unsigned);
enum { SUN_TEXTURE=4 };
static struct {
    uintptr_t target,depth;
    unsigned scene,frame,width,height,slot;
    float incoming[3];
    unsigned atlas, town;
    float projection[2][16],texel[2];
} sun;
// The first draw using the atlas may bind an alpha-tested material at
// t0. Match the light depth target itself instead of assuming a fixed slot.
static void observe_sun(const State *s)
{
    static uintptr_t atlas_target;
    static unsigned atlas_frame, atlas_slot, atlas_size;
    if(s && !s->colors && s->depth && !(s->depth&3) && s->width==s->height && s->width>=128){
        if(atlas_target!=s->depth || atlas_frame!=ao_frame){
            const uint32_t *depth=guest_ptr(s->depth);
            if(depth[-1]==s->depth && depth[-3] && depth[-3]<REGISTER_SLOTS){
                atlas_target=s->depth;
                atlas_slot=depth[-3];
                atlas_size=s->width;
                atlas_frame=ao_frame;
            }
        }
        return;
    }
    if(!s || s->colors!=1 || s->color_mask!=4 || !s->depth_test || s->blend ||
       !s->depth || !s->color_target || (s->color_target&3) || s->width<320 || s->height<180 ||
       (sun.frame==ao_frame && sun.target==s->color_target && sun.depth==s->depth)) return;
    const uint32_t *t=guest_ptr(s->color_target);
    if(t[-1]!=s->color_target || t[-4]!=0x25 || !t[-3] || t[-3]>=REGISTER_SLOTS) return;
    for(unsigned j=2;j<=3;j++){
        if(s->game_color[j].size!=368)continue;
        const float *f=scene_uniform(s->game_color[j],368);
        if(!f || !(f[68]>=128 && f[69]>=f[68] && f[68]*f[70]>.99f && f[68]*f[70]<1.01f))continue;
        float norm=f[5]*f[5]+f[6]*f[6]+f[7]*f[7];
        if(!(norm>.98f && norm<1.02f)) continue;
        sun.scene=active_scene();
        sun.atlas=0;
        sun.town=sun.scene && !(sun.scene&255);
        if(atlas_frame==ao_frame && atlas_size==f[68] &&
           (s->atlas_slot[0]==atlas_slot || s->atlas_slot[1]==atlas_slot) &&
           f[69]==3.f*f[68] && f[71]>0 && f[71]*f[69]>.99f && f[71]*f[69]<1.01f){
            sun.atlas=atlas_slot;
            copy_bytes(sun.projection,f+12,sizeof(sun.projection));
            sun.texel[0]=f[70]; sun.texel[1]=f[71];
        }
        sun.frame=ao_frame; sun.target=s->color_target; sun.slot=t[-3];
        sun.depth=s->depth; sun.width=s->width; sun.height=s->height;
        for(unsigned c=0;c<3;c++)sun.incoming[c]=f[5+c];
        return;
    }
}
static bool match_sun(const State *s)
{
    return sun.scene && sun.frame==ao_frame && sun.depth==s->depth && sun.target!=s->color_target &&
        sun.width==s->width && sun.height==s->height && sun.scene==active_scene();
}
static void bind_sun(const State *s,float *p,uint64_t sampler,bool transparent)
{
    p[2]=1.f; p[6]=0.f; p[7]=0.f;
    const float *m=scene_uniform(s->camera,432);
    p[3]=p[4]=p[5]=0.f;
    if(m && m[63]==0.f && m[71]==-1.f){
        p[6]=1.f;
        if(sun.atlas && (sun.town || transparent)){
            // Transparent layers do not write the camera depth used by the
            // blue-channel resolve. Project their own surface instead. Combine the
            // inverse camera with the two nearest light-space atlas transforms.
            for(unsigned layer=0;layer<2;layer++){
                const float *light=sun.projection[layer];
                for(unsigned c=0;c<3;c++){
                    for(unsigned i=0;i<4;i++){
                        float value=i==3?light[12+c]:0.f;
                        for(unsigned j=0;j<3;j++)value+=m[44+4*i+j]*light[4*j+c];
                        p[8+12*layer+4*c+i]=i==2?-value:value;
                    }
                }
            }
            p[32]=sun.texel[0]; p[33]=sun.texel[1];
            p[7]=1.f;
        }
        // Vertex normals are in camera X,Y,+forward. Camera Z points backwards.
        for(unsigned i=0;i<3;i++){
            float d=0.f;
            for(unsigned j=0;j<3;j++)d+=sun.incoming[j]*m[44+4*i+j];
            p[3+i]=i==2?d:-d;
        }
    }
    // Without a valid atlas, only use the surface's own normal. Never project
    // the opaque surface *behind* a translucent layer onto that layer.
    if(transparent && !p[7])p[7]=-1.f;
    game_texture(s->command,1,SUN_TEXTURE,(sampler&~(uint64_t)DEPTH_TEXTURE_MASK)|(p[7]>0?sun.atlas:sun.slot));
    static unsigned logged;
    if(logged!=sun.scene){
        logged=sun.scene;
        trace("[Anime Toon] Sun receiver %x slot %u atlas %u, light x1000 %d %d %d, view %d %d %d",logged,sun.slot,p[7]>0?sun.atlas:0,
            (int)(-1000*sun.incoming[0]),(int)(-1000*sun.incoming[1]),(int)(-1000*sun.incoming[2]),
            (int)(1000*p[3]),(int)(1000*p[4]),(int)(1000*p[5]));
    }
}

