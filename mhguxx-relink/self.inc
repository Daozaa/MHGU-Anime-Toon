// Binding 4, blue channel. The engine already tested against the light's
// cascaded depth atlas, including geometry outside the camera view.
static uint64_t sample_sun(unsigned dest,unsigned x,unsigned y)
{
    return U64(0xD840000FF0070000)|(U64(16)<<36)|(U64(2)<<50)|((uint64_t)y<<20)|(x<<8)|dest;
}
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
    enum { POS=84, UVZ=87, FAR_UVZ=90, VALID=93 };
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
    SH(MOV(result,255));
    unsigned oneTap=0;
    for(unsigned i=0;i<5;i++){
        if(i==0){
            SH(MOV(U,UVZ)); SH(MOV(V,UVZ+1));
        }else{
            SH(i&1?SUB(U,UVZ,DX):ADD(U,UVZ,DX));
            SH(i&2?SUB(V,UVZ+1,DY):ADD(V,UVZ+1,DY));
        }
        SH(U64(0xD840000FF0070000)|(U64(16)<<36)|((uint64_t)V<<20)|(U<<8)|D);
        SH(SUB(A,UVZ+2,D)); SH(IADD(A,A,-.00008f));
        SH(IMUL(A,A,9000.f)); SH(SAT(A,A));
        if(i==0){
            SH(MOV(result,A));
            oneTap=skip_if_disabled(out,n,SO_SELF_EDGE,A);
            SH(IMUL(result,result,.4f));
        }else{
            SH(IMUL(A,A,.15f)); SH(ADD(result,result,A));
        }
    }
    finish_skip(out,*n,oneTap);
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
        SH(IMUL(result,result,.40f));
        for(unsigned i=0;i<4;i++){
            SH(i&1?SUB(U,X,DX):ADD(U,X,DX)); SH(i&2?SUB(V,Y,DY):ADD(V,Y,DY));
            SH(SAT(U,U)); SH(SAT(V,V)); SH(sample_sun(A,U,V));
            SH(IMUL(A,A,.15f)); SH(ADD(result,result,A));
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
