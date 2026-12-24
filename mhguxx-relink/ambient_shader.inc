static uint64_t sample_depth(unsigned dest,unsigned x,unsigned y)
{
    // TEXS.LZ: one red component from NVN texture binding 1 (camera depth).
    return U64(0xD84000AFF0070000)|((uint64_t)y<<20)|(x<<8)|dest;
}

static unsigned skip_if_disabled(uint64_t *out,unsigned *n,unsigned option,unsigned temp);
static void finish_skip(uint64_t *out,unsigned end,unsigned at);

static void sample_ambient_occlusion(uint64_t *out,unsigned *n,unsigned coverage)
{
    enum { X=39,Y,Z,DX,DY,U,V,FRONT,BACK,TERM,FALLOFF,SCALE,ONE };
#define E(w) emit(out,n,(w))
    E(CB(U64(0x4C98000000070000),DX,0,AO_CBUF,0));
    E(CB(U64(0x4C98000000070000),DY,0,AO_CBUF,1));
    E(IPA(X,0x70)); E(MUL(X,X,DX)); E(IPA(Y,0x74)); E(MUL(Y,Y,DY));
    E(KMUL(DX,DX,SO_AO_RADIUS)); E(KMUL(DY,DY,SO_AO_RADIUS));
    E(IPA(Z,0x78)); E(IADD(ONE,255,1.f)); E(SUB(SCALE,ONE,Z));
    E(IADD(TERM,255,0.0001f)); E(MAX(SCALE,SCALE,TERM)); E(RCP(SCALE,SCALE));
    E(MOV(coverage,255));

    // Opposed sample pairs reject planar slopes. Fade samples outside the
    // immediate depth neighborhood so occlusion stays near contact edges.
    const int8_t directions[4][2]={{1,0},{0,1},{1,1},{1,-1}};
    unsigned skip_diagonals=0;
    for(unsigned i=0;i<4;i++){
        int dx=directions[i][0], dy=directions[i][1];
        for(unsigned side=0;side<2;side++){
            int sign=side?-1:1;
            E(!dx?MOV(U,X):dx*sign>0?ADD(U,X,DX):SUB(U,X,DX));
            E(!dy?MOV(V,Y):dy*sign>0?ADD(V,Y,DY):SUB(V,Y,DY));
            E(SAT(U,U)); E(SAT(V,V));
            unsigned sample=side?BACK:FRONT;
            E(sample_depth(sample,U,V));
            E(SUB(sample,Z,sample)); E(MUL(sample,sample,SCALE));
        }
        E(ADD(TERM,FRONT,BACK)); E(IADD(TERM,TERM,-0.002f));
        E(IMUL(TERM,TERM,125.f)); E(SAT(TERM,TERM));
        E(MAX(FALLOFF,FRONT,BACK)); E(IADD(FALLOFF,FALLOFF,-0.035f));
        E(IMUL(FALLOFF,FALLOFF,16.f)); E(SAT(FALLOFF,FALLOFF));
        E(SUB(FALLOFF,ONE,FALLOFF)); E(FMA(coverage,TERM,FALLOFF,coverage));
        if(i==1){
            skip_diagonals=skip_if_disabled(out,n,SO_AO_DIAGONALS,TERM);
            E(IMUL(DX,DX,0.7071068f)); E(IMUL(DY,DY,0.7071068f));
        }
    }
    finish_skip(out,*n,skip_diagonals);
    E(KMUL(coverage,coverage,SO_AO_AVERAGE));
    E(KMUL(coverage,coverage,SO_AO_STRENGTH));
    E(NEG(coverage,coverage));
#undef E
}

// Branch uniformly for a disabled effect, before its first texture fetch.
static unsigned skip_if_disabled(uint64_t *out,unsigned *n,unsigned option,unsigned temp)
{
    emit(out,n,LOAD(temp,option));
    emit(out,n,CMP(2,0,temp,255));
    unsigned at=*n;
    emit(out,n,NOP);
    return at;
}

static void finish_skip(uint64_t *out,unsigned end,unsigned at)
{
    unsigned offset=(word_offset(end)-word_offset(at)-1)*8;
    out[word_offset(at)]=PRED(U64(0xE24000000007000F)|((uint64_t)offset<<20),0);
}
