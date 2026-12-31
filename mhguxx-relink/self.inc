// Binding 4, blue channel. The engine already tested against the light's
// cascaded depth atlas, including geometry outside the camera view.
static uint64_t sample_sun(unsigned dest,unsigned x,unsigned y)
{
    return U64(0xD840000FF0070000)|(U64(16)<<36)|(U64(2)<<50)|((uint64_t)y<<20)|(x<<8)|dest;
}
static void offset_shadow_tap(uint64_t *out, unsigned *n, unsigned dst, unsigned center,
                              unsigned radius, int offset)
{
    emit(out,n,offset < 0 ? SUB(dst,center,radius) :
               offset > 0 ? ADD(dst,center,radius) : MOV(dst,center));
}

// The center is evaluated first so zero radius can skip the peripheral taps.
static const struct { int x,y; float weight; } shadow_taps[]={
    {-1,0,.125f},{1,0,.125f},{0,-1,.125f},{0,1,.125f},
    {-1,-1,.0625f},{1,-1,.0625f},{-1,1,.0625f},{1,1,.0625f},
};
static void self_shadow(uint64_t *out,unsigned *n,unsigned result,unsigned normal,unsigned coverage,bool fabric)
{
    enum { X=60,Y,DX,DY,U,V,A,B,D,L=70 };
#define SH(w) emit(out,n,(w))
#define SUN(d,i) CB(U64(0x4C98000000070000),d,0,AO_CBUF,i)
    SH(MOV(result,255)); SH(MOV(coverage,255));
    unsigned skip=skip_if_disabled(out,n,SO_SHADOW_ACTIVE,A);
    SH(SUN(A,2)); SH(CMP(2,0,A,255));
    unsigned missing=*n; SH(NOP);
    SH(SUN(A,7)); SH(CMP(fabric?1:2,0,A,255));
    unsigned screen=*n; SH(NOP);
    enum { POS=84, UVZ=87, FAR_UVZ=90, VALID=93, GEOMETRIC=94 };
    for(unsigned i=0;i<3;i++) SH(IPA(POS+i,0x160+4*i));
    for(unsigned layer=0;layer<2;layer++){
        for(unsigned c=0;c<3;c++){
            unsigned row=8+layer*12+c*4, coord=UVZ+3*layer+c;
            SH(SUN(coord,row+3));
            for(unsigned i=0;i<3;i++){
                SH(CB(U64(0x49A0000000070000),coord,POS+i,AO_CBUF,row+i)|((uint64_t)coord<<39));
            }
        }
    }
    // The atlas stacks three 1:1 shadow maps vertically.
    SH(IADD(A,UVZ,-.5f)); SH(ABS(A,A));
    SH(IMUL(B,UVZ+1,3.f)); SH(IADD(B,B,-.5f)); SH(ABS(B,B));
    SH(MAX(A,A,B)); SH(IADD(B,255,.49f)); SH(CMP(4,0,A,B));
    for(unsigned i=0;i<3;i++) SH(PRED(MOV(UVZ+i,FAR_UVZ+i),0));
    // Fade at the edge of the second cascade so a remote actor cannot
    // receive geometry from another tile when the texture coordinates wrap.
    SH(IADD(A,FAR_UVZ,-.5f)); SH(ABS(A,A));
    SH(IMUL(B,FAR_UVZ+1,3.f)); SH(IADD(B,B,-1.5f)); SH(ABS(B,B));
    SH(MAX(A,A,B)); SH(IMUL(A,A,-50.f)); SH(IADD(A,A,24.5f));
    SH(SAT(VALID,A)); SH(IADD(B,255,1.f)); SH(PRED(MOV(VALID,B),8));
    SH(SUN(DX,32)); SH(SUN(DY,33));
    SH(KMUL(DX,DX,SO_SELF_EDGE)); SH(KMUL(DY,DY,SO_SELF_EDGE));
    // A normal map changes lighting but cannot move the depth atlas surface.
    for(unsigned i=0;i<3;i++){
        SH(IPA(GEOMETRIC+i,0x170+4*i));
        SH(SUN(L+i,3+i));
    }
    dot3(out,n,A,GEOMETRIC,GEOMETRIC);
    SH(IADD(B,255,1e-6f)); SH(MAX(A,A,B)); SH(RSQ(A,A));
    dot3(out,n,B,GEOMETRIC,L);
    SH(MUL(B,B,A)); SH(ABS(B,B)); SH(SAT(B,B));
    SH(IMUL(B,B,-.00016f)); SH(IADD(B,B,.00023f));
    SH(KMUL(B,B,SO_SELF_DEPTH_BIAS));
    SH(SUB(UVZ+2,UVZ+2,B));

#define ATLAS_TAP(d,x,y) (U64(0xD840000FF0070000)|(U64(16)<<36)|((uint64_t)(y)<<20)|((x)<<8)|(d))
    SH(ATLAS_TAP(D,UVZ,UVZ+1));
    SH(SUB(A,UVZ+2,D)); SH(IMUL(A,A,7000.f)); SH(SAT(result,A));
    unsigned one_tap=skip_if_disabled(out,n,SO_SELF_EDGE,A);
    SH(IMUL(result,result,.25f));
    for(unsigned i=0;i<sizeof shadow_taps/sizeof *shadow_taps;i++){
        offset_shadow_tap(out,n,U,UVZ,DX,shadow_taps[i].x);
        offset_shadow_tap(out,n,V,UVZ+1,DY,shadow_taps[i].y);
        SH(ATLAS_TAP(D,U,V));
        SH(SUB(A,UVZ+2,D)); SH(IMUL(A,A,7000.f)); SH(SAT(A,A));
        SH(IMUL(A,A,shadow_taps[i].weight)); SH(ADD(result,result,A));
    }
    finish_skip(out,*n,one_tap);
#undef ATLAS_TAP
    SH(MUL(result,result,VALID));
    if(fabric){
        finish_skip(out,*n,screen);
    }else{
        SH(SUN(A,7)); SH(CMP(5,0,A,255));
        unsigned done=*n; SH(NOP);
        finish_skip(out,*n,screen);
        SH(SUN(DX,0)); SH(SUN(DY,1));
        SH(IPA(X,0x70)); SH(MUL(X,X,DX)); SH(IPA(Y,0x74)); SH(MUL(Y,Y,DY));
        SH(sample_sun(result,X,Y));
        unsigned hard=skip_if_disabled(out,n,SO_SELF_EDGE,A);
        SH(KMUL(DX,DX,SO_SELF_EDGE)); SH(KMUL(DY,DY,SO_SELF_EDGE));
        SH(IMUL(result,result,.25f));
        for(unsigned i=0;i<sizeof shadow_taps/sizeof *shadow_taps;i++){
            offset_shadow_tap(out,n,U,X,DX,shadow_taps[i].x);
            offset_shadow_tap(out,n,V,Y,DY,shadow_taps[i].y);
            SH(SAT(U,U)); SH(SAT(V,V)); SH(sample_sun(A,U,V));
            SH(IMUL(A,A,shadow_taps[i].weight)); SH(ADD(result,result,A));
        }
        finish_skip(out,*n,hard);
        finish_skip(out,*n,done);
    }
    SH(LOAD(A,SO_SELF_BIAS)); SH(SAT_KFMA(result,result,SO_SELF_SCALE,A));
    hermite(out,n,result,A);
    // Keep form shading and cast shadows from stacking to black.
    for(unsigned i=0;i<3;i++) SH(SUN(L+i,3+i));
    dot3(out,n,D,normal,L);
    SH(IMUL(D,D,-1.45f)); SH(IADD(D,D,.38f)); SH(SAT(D,D));
    hermite(out,n,D,B);
    SH(KMUL(D,D,SO_SELF_FORM)); SH(SUN(A,6)); SH(MUL(D,D,A)); SH(MAX(result,result,D));
    // Keep the penumbra independent of the user's diffuse shadow strength.
    SH(MOV(coverage,result));
    SH(KMUL(result,result,SO_SELF)); SH(NEG(result,result));
    finish_skip(out,*n,missing);
    finish_skip(out,*n,skip);
#undef SUN
#undef SH
}
