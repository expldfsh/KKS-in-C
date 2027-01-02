#include "bundle.h"

// UnityFS stores LZMA1 properties followed by a range-coded stream. The
// block table gives the exact output size, so the destination itself is the
// history window. Never allocate a dictionary based on an untrusted header.
typedef struct {
    Bytes input;
    uint32_t range,code;
    bool failed;
} Decoder;
typedef uint16_t Prob;
typedef struct {
    Prob choice[2],low[16][8],mid[16][8],high[256];
} LengthModel;
typedef struct {
    Prob match[12][16],repeat[12],recent[12][3],long_run[12][16];
    LengthModel length[2];
    Prob slot[4][64],suffix[10][32],align[16];
    Prob literal[][768];
} Models;

static void normalize_range(Decoder *d){
    if(d->range >= (1u<<24))return;
    if(!d->input.n){d->failed=true;return;}
    d->range<<=8;
    d->code=(d->code<<8)|*d->input.p++;
    d->input.n--;
}
static unsigned bit(Decoder *d,Prob *p){
    normalize_range(d);
    uint32_t split=(d->range>>11)*(*p);
    if(d->code<split){
        d->range=split;
        *p+=(2048-*p)>>5;
        return 0;
    }
    d->code-=split;
    d->range-=split;
    *p-=*p>>5;
    return 1;
}
static unsigned tree(Decoder *d,Prob *nodes,unsigned depth,bool reverse){
    unsigned index=1,value=0;
    for(unsigned i=0;i<depth;i++){
        unsigned b=bit(d,nodes+index);
        index=index*2+b;
        value|=b<<i;
    }
    return reverse?value:index-(1u<<depth);
}
static unsigned run_length(Decoder *d,LengthModel *m,unsigned pos){
    if(!bit(d,m->choice))return 2+tree(d,m->low[pos],3,false);
    if(!bit(d,m->choice+1))return 10+tree(d,m->mid[pos],3,false);
    return 18+tree(d,m->high,8,false);
}
// The first two distance bits select the slot. Nearby distances use
// adaptive low bits. Long distances end in four alignment bits.
static uint32_t distance_code(Decoder *d,Models *m,unsigned length){
    unsigned slot=tree(d,m->slot[length<5?length-2:3],6,false);
    if(slot<4)return slot;
    unsigned bits=slot/2-1;
    uint32_t base=(2u+(slot&1))<<bits;
    if(slot<14)return base+tree(d,m->suffix[slot-4],bits,true);
    for(unsigned i=bits;i>4;i--){
        normalize_range(d);
        d->range>>=1;
        if(d->code>=d->range){
            d->code-=d->range;
            base|=1u<<(i-1);
        }
    }
    return base+tree(d,m->align,4,true);
}
static bool decode(Decoder *d,Models *m,uint8_t *out,size_t size,uint32_t window,
                   unsigned lc,unsigned lp,unsigned pb){
    unsigned state=0;
    uint32_t back[4]={1,1,1,1};
    size_t pos=0;
    for(;;){
        normalize_range(d);
        if(d->failed)return false;
        // Some encoders append an explicit end marker. Others terminate
        // at the declared length with the final range flush.
        if(pos==size && !d->input.n && !d->code)return true;
        unsigned context=(unsigned)pos & ((1u<<pb)-1);
        if(!bit(d,&m->match[state][context])){
            if(pos==size)return false;
            unsigned prior=pos?out[pos-1]:0;
            unsigned prefix=((unsigned)pos & ((1u<<lp)-1))<<lc;
            Prob *probs=m->literal[prefix+(prior>>(8-lc))];
            unsigned node=1;
            if(state>=7){
                // Follow the preceding match until the first different bit.
                if(back[0]>pos)return false;
                unsigned predicted=out[pos-back[0]];
                for(int i=7;i>=0;i--){
                    unsigned b=(predicted>>i)&1;
                    unsigned actual=bit(d,probs+node+256*(1+b));
                    node=node*2+actual;
                    if(actual!=b)break;
                }
            }
            while(node<256)node=node*2+bit(d,probs+node);
            out[pos++]=(uint8_t)node;
            state=state<4?0:state<10?state-3:state-6;
            continue;
        }
        unsigned length;
        if(!bit(d,&m->repeat[state])){
            length=run_length(d,m->length,context);
            uint32_t code=distance_code(d,m,length);
            if(code==UINT32_MAX){
                normalize_range(d);
                return pos==size && !d->failed && !d->code && !d->input.n;
            }
            back[3]=back[2];back[2]=back[1];back[1]=back[0];back[0]=code+1;
            state=state<7?7:10;
        }else{
            unsigned rank=0;
            while(rank<3 && bit(d,&m->recent[state][rank]))rank++;
            if(!rank && !bit(d,&m->long_run[state][context])){
                length=1;
                state=state<7?9:11;
            }else{
                uint32_t distance=back[rank];
                for(unsigned i=rank;i;i--)back[i]=back[i-1];
                back[0]=distance;
                length=run_length(d,m->length+1,context);
                state=state<7?8:11;
            }
        }
        if(d->failed || back[0]>pos || back[0]>window || length>size-pos)return false;
        for(unsigned i=0;i<length;i++,pos++)out[pos]=out[pos-back[0]];
    }
}
bool lzma_block(Bytes src,uint8_t *out,size_t size){
    if(!src.p || src.n<10 || !out || !size || src.p[0]>=225 || src.p[5]!=0)return false;
    unsigned props=*take(&src,1).p,lc=props%9,lp=props/9%5,pb=props/45;
    uint32_t window=u32(&src);
    if(window<4096)window=4096;
    take(&src,1);
    Decoder d={.range=UINT32_MAX,.code=be32(&src)};
    d.input=src;
    if(d.code==UINT32_MAX)return false;
    // lc <= 8, lp <= 4 and pb <= 4 bound every probability context.
    size_t bytes=sizeof(Models)+(sizeof(Prob)*768u<<(lc+lp));
    Models *m=malloc(bytes);
    if(!m)return false;
    for(size_t i=0;i<bytes;i+=sizeof(Prob)){
        const Prob half=1024;
        memcpy((uint8_t*)m+i,&half,sizeof(half));
    }
    bool ok=decode(&d,m,out,size,window,lc,lp,pb);
    free(m);
    return ok;
}
