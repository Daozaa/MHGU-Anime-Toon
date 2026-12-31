enum ShadeOption {
    SO_LUMA=0, SO_KEY=4, SO_BAND_SCALE=7, SO_BAND_BIAS=8, SO_DIFFUSE=9,
    SO_FILL=10, SO_BOUNCE=13, SO_DARK=14, SO_LIGHT=17,
    SO_RAMP=18, SO_RIM=20, SO_RIM_SCALE=23, SO_RIM_BIAS=24,
    SO_BACK=25, SO_SATIN=28, SO_SATIN_SCALE=29, SO_SATIN_BIAS=30,
    SO_SCATTER=31, SO_RIM_AMBIENT=32, SO_RIM_DIRECTION=33,
    SO_HIGHLIGHT_KNEE=34, SO_HIGHLIGHT_RANGE=35,
    SO_CORE_SCALE=36, SO_CORE_BIAS=37, SO_AO_STRENGTH=38, SO_AO_RADIUS=39, SO_AO_INK=40,
    SO_GRADE_ACTIVE=43, SO_CONTRAST=44, SO_COLOR_BIAS=45, SO_GAMMA_INV=46, SO_GAMMA_ACTIVE=47,
    SO_HUE_MATRIX=48, SO_SELF_DEPTH_BIAS=51, // padding after the first hue row
    SO_NORMAL_STRENGTH=60, SO_NORMAL_DEBUG=61, SO_AO_DIAGONALS=62, SO_AO_AVERAGE=63,
    SO_LINE_OPACITY=RAMP_WORD+4*RAMP_SAMPLES, SO_LINE_WIDTH, SO_LINE_COLOR,
    SO_HIDDEN_WIDTH=SO_LINE_COLOR+3, SO_HIDDEN_OPACITY, SO_HIDDEN_COLOR,
    SO_MASK_ENABLED=SO_HIDDEN_COLOR+3, SO_MASK_DEBUG, SO_MASK_SATIN,
    SO_MASK_RIM=SO_MASK_SATIN+3, SO_MASK_FILL=SO_MASK_RIM+3,
    SO_POLISH=SO_MASK_FILL+3, SO_WRAP, SO_SPEC_TINT,
    SO_SELF, SO_SELF_EDGE, SO_SELF_FORM, SO_SELF_SCALE, SO_SELF_BIAS, SO_ONLY, SO_SELF_INK,
    SO_AIR=SO_SELF_INK+3, SO_AIR_START, SO_AIR_AUTO, SO_AIR_RGB,
    SO_SHADE_SPEC=SO_AIR_RGB+3, SO_SHADE_RIM, SO_SHADE_SPEC_RGB, SO_SHADE_RIM_RGB=SO_SHADE_SPEC_RGB+3,
    SO_LIT=SO_SHADE_RIM_RGB+3,SO_SHADOW_ACTIVE,SO_GLOW,SO_RADIUS,SO_GLOW_RGB,
    SO_BLOOM=SO_GLOW_RGB+3, SO_BLOOM_THRESHOLD, SO_BLOOM_RANGE, SO_BLOOM_TINT,
};

_Static_assert(SO_BLOOM_TINT+2<OPTION_WORDS,"lighting parameters fit alongside ramp");

enum SceneOption {
    SC_ACTIVE=0, SC_GAIN=1, SC_BLOOM_START=2, SC_BLOOM_RESPONSE=3,
    SC_GAMMA=4, SC_INVERSE=8, SC_HEIGHT_INV=20, SC_COMPOSITE_LIMIT=21, SC_INPUT_LIMIT=22,
    SC_FLAT_KNEE=23, SC_FLAT_SHOULDER=24,
    SC_ROWS=32, SC_ROW_COUNT=33,
};

static void dot_option(uint64_t *out,unsigned *n,unsigned dest,unsigned a,unsigned b)
{
    emit(out,n,KMUL(dest,a,b));
    emit(out,n,KFMA(dest,a+1,b+1,dest));
    emit(out,n,KFMA(dest,a+2,b+2,dest));
}

// t is already clamped. Overwriting it gives t²(3-2t).
static void hermite(uint64_t *out,unsigned *n,unsigned t,unsigned tmp)
{
    emit(out,n,IMUL(tmp,t,-2.f));
    emit(out,n,IADD(tmp,tmp,3.f));
    emit(out,n,MUL(t,t,t));
    emit(out,n,MUL(t,t,tmp));
}

#include "ambient_shader.inc"
#include "self.inc"
#include "normal_shader.inc"

static void grade_character(uint64_t *out,unsigned *n)
{
    enum { RGB=31, TEMP=11, BIAS=35, FLOOR=36 };
#define G(w) emit(out,n,(w))
    G(LOAD(TEMP,SO_GRADE_ACTIVE)); G(CMP(2,0,TEMP,255));
    unsigned skip=*n;
    G(NOP);
    for(unsigned c=0;c<3;c++)
        dot_option(out,n,RGB+c,0,SO_HUE_MATRIX+4*c);
    G(LOAD(BIAS,SO_COLOR_BIAS));
    G(LOAD(TEMP,SO_GAMMA_ACTIVE)); G(CMP(5,0,TEMP,255));
    G(IADD(FLOOR,255,1e-8f));
    for(unsigned c=0;c<3;c++){
        G(KFMA(c,RGB+c,SO_CONTRAST,BIAS)); G(MAX(c,c,255));
        // Apply gamma to positive values. This keeps true black at zero.
        G(CMP(4,1,c,255));
        G(MAX(TEMP,c,FLOOR));
        G(PRED(LOG2(TEMP,TEMP),0)); G(PRED(KMUL(TEMP,TEMP,SO_GAMMA_INV),0));
        G(PRED(EXP2(TEMP,TEMP),0)); G(PRED(MOV(c,TEMP),1));
    }
    // Maxwell branch displacements are in bytes, relative to the next word.
    unsigned offset=(word_offset(*n)-word_offset(skip)-1)*8;
    out[word_offset(skip)]=PRED(U64(0xE24000000007000F)|((uint64_t)offset<<20),0);
#undef G
}

static void finish_color(uint64_t *out,unsigned *n,bool transparent);
static void resolve_scene_color(uint64_t *out,unsigned *n);

static void shade_fragment(uint64_t *out,unsigned *n,bool ambient_occlusion,bool mapped_normal,bool material)
{
    // The stock fragment put Base Color in R0..R2 and alpha in R3. The
    // classic diffuse grade uses the v5.3 lighting and ramp model.
    enum {
        NORMAL=4, VIEW=7, LEN=10, TEMP=11, NL=12, BAND=13, MIX=14, BOUNCE=15,
        FRESNEL=16, RIM=17, SATIN=18, HALF=19, LUMA=22, TINT_LUMA=23,
        BAND_POS=24, RAMP_INDEX=25, RAMP_FRACTION=26, RAMP_WEIGHT=27,
        RAMP_COLOR=28, TINTED=31, HUE_LUMA=34, A=35, B=36, SCATTER=37, CORE=38,
        AO_AMOUNT=52, EDGE=53, MASK=54, SOFT=57, CHROMA=58, LOBE=59, SELF_AMOUNT_REG=80, SHADOW_COVERAGE=81,
    };
#define F(w) emit(out,n,(w))
    for(unsigned c=0;c<3;c++){
        F(IPA(NORMAL+c,0x170+4*c));
        F(IPA(VIEW+c,0x160+4*c));
    }
    // Invalid normals exit with the identity multiplier on a standalone draw.
    if(ambient_occlusion && !material && !mapped_normal){
        F(LOAD(TEMP,SO_ONLY)); F(CMP(5,0,TEMP,255));
        for(unsigned c=0;c<3;c++) F(PRED(IADD(c,255,1.f),0));
    }
    dot3(out,n,LEN,NORMAL,NORMAL);
    F(IADD(TEMP,255,0.04f)); F(CMP(4,0,LEN,TEMP));
    // Meshes with invalid or missing normals keep the original color.
    F(PRED(EXIT,8));
    F(RSQ(LEN,LEN));
    for(unsigned c=0;c<3;c++) F(MUL(NORMAL+c,NORMAL+c,LEN));
    if(material){
        // TEXS.2D RGB, binding 3, same UV and implicit derivatives as albedo.
        F(U64(0xD82000E000070000)|((uint64_t)(MASK+2)<<28)|(U64(75)<<20)|(74<<8)|MASK);
        F(ADD(A,MASK,MASK+1)); F(ADD(A,A,MASK+2)); F(IADD(B,255,1.f));
        F(MAX(A,A,B)); F(RCP(A,A));
        F(LOAD(TEMP,SO_MASK_DEBUG)); F(CMP(5,0,TEMP,255));
        for(unsigned c=0;c<3;c++){
            F(MUL(MASK+c,MASK+c,A));
            F(PRED(IMUL(c,MASK+c,0.28f),0));
        }
        F(PRED(EXIT,0));
    }
    if(mapped_normal) perturb_normal(out,n,NORMAL);
    dot3(out,n,LEN,VIEW,VIEW);
    F(IADD(TEMP,255,1e-8f)); F(CMP(4,0,LEN,TEMP)); F(PRED(EXIT,8));
    F(RSQ(LEN,LEN)); F(NEG(LEN,LEN));
    for(unsigned c=0;c<3;c++) F(MUL(VIEW+c,VIEW+c,LEN));

    dot3(out,n,TEMP,NORMAL,VIEW);
    F(CMP(1,0,TEMP,255));
    for(unsigned c=0;c<3;c++) F(PRED(NEG(NORMAL+c,NORMAL+c),0));
    F(ABS(TEMP,TEMP)); F(SAT(TEMP,TEMP));
    F(IADD(FRESNEL,255,1.f)); F(SUB(FRESNEL,FRESNEL,TEMP));

    if(ambient_occlusion){
        self_shadow(out,n,SELF_AMOUNT_REG,NORMAL,SHADOW_COVERAGE,false);
        // Preserve cast shadows and interpolate through the penumbra.
        F(IADD(A,255,1.f)); F(SUB(B,A,SHADOW_COVERAGE)); F(KFMA(82,B,SO_LIT,A));
        if(!material && !mapped_normal){
            unsigned toon=skip_if_disabled(out,n,SO_ONLY,TEMP);
            for(unsigned c=0;c<3;c++){
                F(IADD(A,255,1.f)); F(KFMA(c,SELF_AMOUNT_REG,SO_SELF_INK+c,A)); F(MUL(c,c,82));
            }
            F(EXIT);
            finish_skip(out,*n,toon);
        }
    }
    dot_option(out,n,NL,NORMAL,SO_KEY);
    F(LOAD(TEMP,SO_BAND_BIAS)); F(SAT_KFMA(BAND,NL,SO_BAND_SCALE,TEMP));
    hermite(out,n,BAND,TEMP);
    F(IMUL(MIX,NL,0.5f)); F(IADD(MIX,MIX,0.5f)); F(SAT(MIX,MIX));
    F(SUB(MIX,MIX,BAND)); F(KFMA(MIX,MIX,SO_DIFFUSE,BAND));
    // Broad light across the terminator. Preserve the endpoints of the ramp.
    F(IMUL(A,NL,0.5f)); F(IADD(A,A,0.5f)); F(SAT(A,A));
    F(SUB(A,A,MIX)); F(KFMA(MIX,A,SO_WRAP,MIX));
    F(IADD(B,255,1.f)); F(SUB(B,B,MIX)); F(MUL(SOFT,MIX,B));
    F(KMUL(SOFT,SOFT,SO_POLISH));
    dot_option(out,n,BOUNCE,NORMAL,SO_FILL);
    F(IADD(BOUNCE,BOUNCE,-0.02f)); F(IMUL(BOUNCE,BOUNCE,1.f/0.89f)); F(SAT(BOUNCE,BOUNCE));
    hermite(out,n,BOUNCE,TEMP);
    F(IADD(TEMP,255,1.f)); F(SUB(TEMP,TEMP,BAND));
    F(MUL(BOUNCE,BOUNCE,TEMP)); F(KMUL(BOUNCE,BOUNCE,SO_BOUNCE));

    if(material){
        dot_option(out,n,A,MASK,SO_MASK_FILL);
        F(IADD(B,255,1.f)); F(SUB(B,B,MIX)); F(FMA(MIX,A,B,MIX));
    }
    for(unsigned c=0;c<3;c++){
        F(LOAD(A,SO_DARK+c)); F(LOAD(B,SO_LIGHT));
        F(SUB(B,B,A)); F(FMA(A,MIX,B,A));
        F(IMUL(B,BOUNCE,c==2?0.23f:0.22f)); F(ADD(A,A,B));
        // A small amount of warmth in the transition, not the lit plateau.
        const float tone[]={0.105f,-0.028f,0.018f};
        F(IMUL(TEMP,SOFT,tone[c])); F(ADD(A,A,TEMP));
        F(MUL(c,c,A));
    }

    // Old PNG ramps were sampled at 33 points and linearly interpolated.
    // Preserve luminance when tinting, including strongly colored textures.
    unsigned skip_ramp=skip_if_disabled(out,n,SO_RAMP,TEMP);
    F(IMUL(BAND_POS,BAND,32.f)); F(IADD(TEMP,255,31.f));
    F(REG(U64(0x5C60038000070000),RAMP_INDEX,BAND_POS,TEMP));
    F(F2I(RAMP_INDEX,RAMP_INDEX)); F(I2F(TEMP,RAMP_INDEX));
    F(SUB(RAMP_FRACTION,BAND_POS,TEMP)); F(SHL4(RAMP_INDEX,RAMP_INDEX));
    for(unsigned c=0;c<3;c++){
        F(RAMP_LOAD(A,RAMP_INDEX,c)); F(RAMP_LOAD(B,RAMP_INDEX,c+4));
        F(SUB(B,B,A)); F(FMA(RAMP_COLOR+c,RAMP_FRACTION,B,A));
    }
    dot_option(out,n,HUE_LUMA,RAMP_COLOR,SO_LUMA);
    F(IADD(TEMP,255,0.02f)); F(CMP(1,1,HUE_LUMA,TEMP));
    F(MAX(HUE_LUMA,HUE_LUMA,TEMP)); F(RCP(HUE_LUMA,HUE_LUMA));
    F(IADD(A,255,0.30f)); F(IADD(B,255,1.65f));
    for(unsigned c=0;c<3;c++){
        F(MUL(TEMP,RAMP_COLOR+c,HUE_LUMA)); F(MAX(TEMP,TEMP,A));
        F(REG(U64(0x5C60038000070000),TEMP,TEMP,B));
        F(MUL(TINTED+c,c,TEMP));
    }
    dot_option(out,n,LUMA,0,SO_LUMA);
    dot_option(out,n,TINT_LUMA,TINTED,SO_LUMA);
    F(IADD(TEMP,255,1e-5f)); F(CMP(4,0,TINT_LUMA,TEMP));
    F(MAX(TINT_LUMA,TINT_LUMA,TEMP)); F(RCP(TINT_LUMA,TINT_LUMA));
    F(MUL(TINT_LUMA,TINT_LUMA,LUMA)); F(IADD(TEMP,255,1.f));
    F(PRED(MOV(TINT_LUMA,TEMP),8)); // !P0
    F(SUB(RAMP_WEIGHT,TEMP,BAND)); F(MUL(RAMP_WEIGHT,RAMP_WEIGHT,BAND));
    F(IMUL(RAMP_WEIGHT,RAMP_WEIGHT,1.68f)); F(IADD(RAMP_WEIGHT,RAMP_WEIGHT,0.58f));
    F(KMUL(RAMP_WEIGHT,RAMP_WEIGHT,SO_RAMP)); F(PRED(MOV(RAMP_WEIGHT,255),1));
    for(unsigned c=0;c<3;c++){
        F(MUL(TEMP,TINTED+c,TINT_LUMA));
        F(SUB(TEMP,TEMP,c)); F(FMA(c,RAMP_WEIGHT,TEMP,c));
    }
    finish_skip(out,*n,skip_ramp);
    dot_option(out,n,LUMA,0,SO_LUMA);

    F(LOAD(TEMP,SO_RIM_BIAS)); F(SAT_KFMA(RIM,FRESNEL,SO_RIM_SCALE,TEMP));
    hermite(out,n,RIM,TEMP);
    dot_option(out,n,A,NORMAL,SO_BACK);
    // A warm, broad fill on light-facing edges of the dark band. Unlike
    // the rim, it isn't restricted to the silhouette.
    F(IADD(SCATTER,A,-0.08f)); F(IMUL(SCATTER,SCATTER,1.f/0.70f)); F(SAT(SCATTER,SCATTER));
    hermite(out,n,SCATTER,TEMP);
    F(IADD(TEMP,255,1.f)); F(SUB(TEMP,TEMP,BAND)); F(MUL(TEMP,TEMP,TEMP));
    F(MUL(SCATTER,SCATTER,TEMP)); F(KMUL(SCATTER,SCATTER,SO_SCATTER));
    F(IADD(A,A,0.36f)); F(IMUL(A,A,1.f/1.01f)); F(SAT(A,A));
    hermite(out,n,A,TEMP);
    F(KMUL(A,A,SO_RIM_DIRECTION)); F(KADD(A,A,SO_RIM_AMBIENT)); F(MUL(RIM,RIM,A));

    for(unsigned c=0;c<3;c++) F(KADD(HALF+c,VIEW+c,SO_KEY+c));
    dot3(out,n,TEMP,HALF,HALF);
    F(IADD(A,255,1e-8f)); F(MAX(TEMP,TEMP,A)); F(RSQ(TEMP,TEMP));
    for(unsigned c=0;c<3;c++) F(MUL(HALF+c,HALF+c,TEMP));
    dot3(out,n,SATIN,HALF,NORMAL);
    // Preserve the satin lobe and add a tighter core so motion across
    // the camera light reads clearly on fabric, hair and hardware.
    F(LOAD(TEMP,SO_CORE_BIAS)); F(SAT_KFMA(CORE,SATIN,SO_CORE_SCALE,TEMP));
    hermite(out,n,CORE,TEMP);
    F(LOAD(TEMP,SO_SATIN_BIAS)); F(SAT_KFMA(SATIN,SATIN,SO_SATIN_SCALE,TEMP));
    hermite(out,n,SATIN,TEMP);
    F(IMUL(SATIN,SATIN,0.78f)); F(IMUL(CORE,CORE,0.22f)); F(ADD(SATIN,SATIN,CORE));
    // Tighten the broad specular response and give hair a soft directional
    // band that follows the view-space normal and half-vector.
    F(MUL(LOBE,SATIN,SATIN)); F(SUB(LOBE,LOBE,SATIN));
    F(IMUL(LOBE,LOBE,0.64f));
    if(material){
        F(IMUL(A,HALF+1,0.78f)); F(SUB(A,NORMAL+1,A)); F(ABS(A,A));
        F(IMUL(A,A,-6.5f)); F(IADD(A,A,1.f)); F(SAT(A,A));
        hermite(out,n,A,TEMP);
        F(IMUL(B,NL,0.65f)); F(IADD(B,B,0.55f)); F(SAT(B,B));
        F(MUL(A,A,B)); F(IMUL(A,A,1.42f));
        F(IMUL(B,SATIN,-0.46f)); F(ADD(A,A,B));
        F(FMA(LOBE,A,MASK+1,LOBE));
        F(MUL(A,CORE,CORE)); F(IMUL(A,A,1.65f)); F(IMUL(B,SATIN,-0.52f));
        F(ADD(A,A,B)); F(FMA(LOBE,A,MASK+2,LOBE));
    }
    F(KFMA(SATIN,LOBE,SO_POLISH,SATIN)); F(MAX(SATIN,SATIN,255));
    F(MUL(SATIN,SATIN,BAND)); F(KMUL(SATIN,SATIN,SO_SATIN));

    if(material){
        dot_option(out,n,A,MASK,SO_MASK_SATIN); F(FMA(SATIN,A,SATIN,SATIN));
        dot_option(out,n,A,MASK,SO_MASK_RIM); F(FMA(RIM,A,RIM,RIM));
    }
    if(ambient_occlusion){
        // MASK is normalized above. Unassigned coverage retains the fallback pair.
        F(IADD(TEMP,255,1.f));
        F(LOAD(A,SO_SHADE_SPEC));
        if(material)for(unsigned c=0;c<3;c++)F(KFMA(A,MASK+c,SO_SHADE_SPEC_RGB+c,A));
        F(FMA(B,SHADOW_COVERAGE,A,TEMP)); F(MUL(SATIN,SATIN,B));
        if(material){
            F(LOAD(A,SO_SHADE_RIM));
            for(unsigned c=0;c<3;c++)F(KFMA(A,MASK+c,SO_SHADE_RIM_RGB+c,A));
            F(FMA(A,SHADOW_COVERAGE,A,TEMP));
        }else F(KFMA(A,SHADOW_COVERAGE,SO_SHADE_RIM,TEMP));
        F(MUL(RIM,RIM,A));
        F(MOV(AO_AMOUNT,255));
        unsigned skip=skip_if_disabled(out,n,SO_AO_STRENGTH,TEMP);
        sample_ambient_occlusion(out,n,AO_AMOUNT);
        finish_skip(out,*n,skip);
    }
    // Color the diffuse part of the sheen from the actual material;
    // keep a crisp neutral core. Avoid magnifying noise on dark surfaces.
    F(IADD(A,255,0.09f)); F(MAX(CHROMA,LUMA,A)); F(RCP(CHROMA,CHROMA));
    F(IMUL(LUMA,LUMA,2.5f)); F(SAT(LUMA,LUMA));
    for(unsigned c=0;c<3;c++){
        const float satin_tint[]={1.f,0.93f,0.82f};
        const float scatter_tint[]={1.f,0.45f,0.31f};
        F(IMUL(A,SATIN,satin_tint[c]));
        F(MUL(TEMP,c,CHROMA)); F(IMUL(TEMP,TEMP,0.55f)); F(SAT(TEMP,TEMP));
        F(IMUL(TEMP,TEMP,1.81818f)); F(IADD(TEMP,TEMP,-1.f));
        F(KMUL(TEMP,TEMP,SO_SPEC_TINT)); F(FMA(A,TEMP,A,A));
        F(IMUL(TEMP,SCATTER,scatter_tint[c])); F(ADD(A,A,TEMP));
        F(SAT(B,c)); F(IMUL(B,B,-0.82f)); F(IADD(B,B,1.f));
        // Preserve a visible rim on dark fabric while tapering near white.
        F(IMUL(EDGE,B,0.75f)); F(IADD(EDGE,EDGE,0.25f)); F(MUL(EDGE,EDGE,RIM));
        F(MUL(B,B,LUMA));
        if(ambient_occlusion){
            F(IADD(TEMP,255,1.f));
            F(KFMA(TEMP,AO_AMOUNT,SO_AO_INK+c,TEMP));
            F(MUL(c,c,TEMP));
            F(IADD(TEMP,255,1.f)); F(KFMA(TEMP,SELF_AMOUNT_REG,SO_SELF_INK+c,TEMP)); F(MUL(TEMP,TEMP,82));
            F(MUL(c,c,TEMP));
        }
        F(FMA(c,A,B,c)); F(KFMA(c,EDGE,SO_RIM+c,c)); F(MAX(c,c,255));
    }

    finish_color(out,n,false);
#undef F
}

// Retain the original straight-alpha shader output (including R3). Unlike a
// second multiply pass, shading before blending cannot darken the background.
static void shade_translucent(uint64_t *out,unsigned *n,bool receiver)
{
#define F(w) emit(out,n,(w))
    if(receiver){
        enum { N=4, V=7, T=10, D=11, AMOUNT=80, COVERAGE=81 };
        for(unsigned i=0;i<3;i++){
            F(IPA(N+i,0x170+4*i)); F(IPA(V+i,0x160+4*i));
        }
        dot3(out,n,D,N,N);
        F(IADD(T,255,1e-8f)); F(MAX(D,D,T)); F(RSQ(D,D));
        for(unsigned i=0;i<3;i++) F(MUL(N+i,N+i,D));
        dot3(out,n,D,N,V);
        F(CMP(4,0,D,255));
        for(unsigned i=0;i<3;i++) F(PRED(NEG(N+i,N+i),0));
        self_shadow(out,n,AMOUNT,N,COVERAGE,true);
        F(IADD(T,255,1.f)); F(SUB(D,T,COVERAGE)); F(KFMA(D,D,SO_LIT,T));
        for(unsigned c=0;c<3;c++){
            F(IADD(T,255,1.f)); F(KFMA(T,AMOUNT,SO_SELF_INK+c,T));
            F(MUL(c,c,T)); F(MUL(c,c,D));
        }
    }
    finish_color(out,n,true);
#undef F
}

static void finish_color(uint64_t *out,unsigned *n,bool transparent)
{
    enum { LEN=10,TEMP=11,A=35,B=36 };
#define F(w) emit(out,n,(w))
    // Compress the highlight peak with a continuous knee. Scale all channels
    // equally to retain colored fabric and skin hue as highlights approach white.
    for(unsigned c=0;c<3;c++) F(SCENE_MUL(c,c,SC_GAIN));
    F(MAX(A,0,1)); F(MAX(A,A,2));
    F(LOAD(TEMP,SO_HIGHLIGHT_KNEE));
    F(MOV(LEN,TEMP));
    F(SUB(B,A,TEMP)); F(MAX(B,B,255));
    F(KADD(TEMP,B,SO_HIGHLIGHT_RANGE)); F(RCP(TEMP,TEMP));
    F(MUL(TEMP,TEMP,B)); F(MUL(TEMP,TEMP,B));
    F(MAX(A,A,LEN)); F(RCP(A,A));
    F(MUL(TEMP,TEMP,A)); F(IADD(B,255,1.f)); F(SUB(TEMP,B,TEMP));
    for(unsigned c=0;c<3;c++) F(MUL(c,c,TEMP));

    // Final creative pass, before encoding for the stock scene compositor.
    if(transparent){
        F(LOAD(TEMP,SO_ONLY)); F(CMP(5,0,TEMP,255));
        unsigned ungraded=*n; F(NOP);
        grade_character(out,n);
        finish_skip(out,*n,ungraded);
    }else grade_character(out,n);

    resolve_scene_color(out,n);
#undef F
}

static void resolve_scene_color(uint64_t *out,unsigned *n)
{
    enum { TEMP=11,BAND_POS=24,RAMP_INDEX=25,RAMP_FRACTION=26,TINTED=31,A=35,B=36 };
#define F(w) emit(out,n,(w))
    // Undo the observed screen overlays before the game's scene resolve.
    // The final row is duplicated so the interpolation is valid at the edge.
    F(SCENE_LOAD(TEMP,SC_ACTIVE)); F(CMP(2,0,TEMP,255)); F(PRED(EXIT,0));
    F(U64(0xE003FF874FF7FF00)|BAND_POS); // screen y
    F(SCENE_MUL(BAND_POS,BAND_POS,SC_HEIGHT_INV)); F(SAT(BAND_POS,BAND_POS));
    F(IMUL(BAND_POS,BAND_POS,SC_ROW_COUNT-1.f)); F(F2I(RAMP_INDEX,BAND_POS));
    F(I2F(TEMP,RAMP_INDEX)); F(SUB(RAMP_FRACTION,BAND_POS,TEMP)); F(SHL5(RAMP_INDEX,RAMP_INDEX));
    // Each UNORM overlay can clip before the next one darkens the screen.
    // Compress highlights in the desired final RGB, before the inverse affine
    // transform. x/(1+k*x) has unit slope at black and maps white to 1/(1+k).
    // Use a single scale for all channels to preserve hue, including on cloth.
    F(SCENE_ROW_LOAD(A,RAMP_INDEX,3)); F(SCENE_ROW_LOAD(B,RAMP_INDEX,11));
    F(SUB(B,B,A)); F(FMA(A,RAMP_FRACTION,B,A));
    F(MAX(B,0,1)); F(MAX(B,B,2)); F(IADD(TEMP,255,1.f));
    F(FMA(A,A,B,TEMP)); F(RCP(A,A));
    for(unsigned c=0;c<3;c++) F(MUL(c,c,A));
    for(unsigned c=0;c<3;c++){
        for(unsigned part=0;part<2;part++){
            unsigned off=c+4*part;
            F(SCENE_ROW_LOAD(A,RAMP_INDEX,off)); F(SCENE_ROW_LOAD(B,RAMP_INDEX,off+8));
            F(SUB(B,B,A)); F(FMA(A,RAMP_FRACTION,B,A));
            F(part?ADD(c,c,A):MUL(c,c,A));
        }
        F(MAX(c,c,255));
    }
    F(MAX(A,0,1)); F(MAX(A,A,2)); F(SCENE_LOAD(B,SC_COMPOSITE_LIMIT));
    F(MAX(A,A,B)); F(RCP(A,A)); F(MUL(A,A,B));
    F(IADD(B,255,1e-8f));
    for(unsigned c=0;c<3;c++){
        F(MUL(c,c,A));
        F(MAX(c,c,B)); F(LOG2(c,c)); F(SCENE_MUL(c,c,SC_GAMMA+c)); F(EXP2(c,c));
    }
    for(unsigned row=0;row<3;row++){
        unsigned dst=TINTED+row, offset=SC_INVERSE+4*row;
        F(SCENE_LOAD(dst,offset+3));
        for(unsigned c=0;c<3;c++) F(SCENE_FMA(dst,c,offset+c,dst));
        F(MAX(dst,dst,255));
    }
    F(MAX(A,TINTED,TINTED+1)); F(MAX(A,A,TINTED+2));
    F(SCENE_LOAD(TEMP,SC_BLOOM_START)); F(SUB(B,A,TEMP)); F(MAX(B,B,255));
    F(SCENE_FMA(B,B,SC_BLOOM_RESPONSE,A));
    F(SCENE_LOAD(TEMP,SC_INPUT_LIMIT)); F(REG(U64(0x5C60038000070000),B,B,TEMP));
    F(IADD(TEMP,255,1e-8f)); F(MAX(A,A,TEMP)); F(RCP(A,A)); F(MUL(A,A,B));
    for(unsigned c=0;c<3;c++) F(MUL(c,TINTED+c,A));
#undef F
}
