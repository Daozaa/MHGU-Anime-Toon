static uint64_t sample_mapped_normal(unsigned result,unsigned u,unsigned v)
{
    // TEXS.2D RG, with the albedo sampler mirrored into binding 2.
    return U64(0xD83000CFF0070000)|((uint64_t)v<<20)|(u<<8)|result;
}

static void perturb_normal(uint64_t *out,unsigned *n,unsigned normal)
{
    enum { T=60, B=63, X=66,Y,Z,TMP,LEN,FLOOR,U=74,V=75,SIGN=76 };
#define N(w) emit(out,n,(w))
    for(unsigned i=0;i<3;i++) N(IPA(T+i,0x150+4*i));
    N(IPA(SIGN,0x15C));
    dot3(out,n,TMP,T,normal);
    for(unsigned i=0;i<3;i++) N(NEG_FMA(T+i,normal+i,TMP,T+i));
    dot3(out,n,LEN,T,T);
    N(IADD(FLOOR,255,1e-12f)); N(CMP(1,0,LEN,FLOOR));
    unsigned skip=*n;
    N(NOP);
    N(RSQ(LEN,LEN));
    for(unsigned i=0;i<3;i++) N(MUL(T+i,T+i,LEN));
    cross3(out,n,B,normal,T);
    N(sample_mapped_normal(X,U,V));
    // Map byte 128 exactly to zero. Preserve tiny probe variations in mips.
    for(unsigned i=0;i<2;i++){
        N(IMUL(X+i,X+i,255.f/127.f)); N(IADD(X+i,X+i,-128.f/127.f));
    }
    N(MUL(TMP,X,X)); N(FMA(TMP,Y,Y,TMP));
    N(IADD(Z,255,1.f)); N(SUB(Z,Z,TMP)); N(MAX(Z,Z,FLOOR));
    N(RSQ(TMP,Z)); N(MUL(Z,Z,TMP));
    N(KMUL(X,X,SO_NORMAL_STRENGTH)); N(KMUL(Y,Y,SO_NORMAL_STRENGTH));
    N(CMP(1,0,SIGN,255)); N(PRED(NEG(Y,Y),0));
    N(ABS(TMP,SIGN)); N(IADD(LEN,255,0.5f)); N(CMP(1,0,TMP,LEN));
    unsigned valid=*n;
    N(NOP);
    for(unsigned i=0;i<3;i++){
        N(MUL(T+i,T+i,X)); N(FMA(T+i,B+i,Y,T+i)); N(FMA(T+i,normal+i,Z,T+i));
    }
    dot3(out,n,LEN,T,T); N(MAX(LEN,LEN,FLOOR)); N(RSQ(LEN,LEN));
    for(unsigned i=0;i<3;i++) N(MUL(normal+i,T+i,LEN));
    // Keep the diagnostic colors below the scene's bloom threshold.
    N(LOAD(TMP,SO_NORMAL_DEBUG)); N(CMP(5,0,TMP,255));
    for(unsigned i=0;i<3;i++){
        N(IMUL(TMP,normal+i,0.08f)); N(PRED(IADD(i,TMP,0.08f),0));
    }
    N(PRED(EXIT,0));
    finish_skip(out,*n,skip);
    finish_skip(out,*n,valid);
#undef N
}
