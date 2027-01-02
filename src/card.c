#include "card.h"
#include <miniz.h>

const char *card_error(CardType t) {
    static const char *msg[]={"角色卡","仅支持角色卡，不支持独立服装卡","图片不含附加数据，请使用原始角色卡 PNG",
        "此旧版 KK 卡的块版本或结构暂不支持","未知类型或版本","卡片结构损坏","无法读取文件"};
    return msg[t];
}
V3 vector(Value a,V3 fallback) {
    if(a.kind!=LIST || a.count<3) return fallback;
    Value x=unpack(&a.raw),y=unpack(&a.raw),z=unpack(&a.raw);
    if(x.kind!=NUMBER || y.kind!=NUMBER || z.kind!=NUMBER ||
       fabs(x.number)>10000 || fabs(y.number)>10000 || fabs(z.number)>10000) return fallback;
    return v((float)x.number,(float)y.number,(float)z.number);
}
static Bytes sized(Bytes *src) {
    size_t size=u32(src);
    return take(src,size);
}
static Bytes net_string(Bytes *src) {
    size_t size=0;
    for(int i=0;i<5 && src->n;i++) {
        unsigned b=*take(src,1).p;
        size|=(size_t)(b&127)<<(i*7);
        if(b<128 && size<4096) return take(src,size);
    }
    *src=(Bytes){0};
    return *src;
}
static Value segment(Bytes *src) {
    Bytes b=sized(src);
    Value val=unpack(&b);
    return !b.p || b.n ? (Value){0}:val;
}
static bool outfit(Outfit *o,Bytes b) {
    Value clothes=segment(&b),acc=segment(&b);
    o->clothes=member(clothes,"parts");
    o->sub=member(clothes,"subPartsId");
    o->accessories=member(acc,"parts");
    return o->clothes.kind==LIST && o->accessories.kind==LIST && o->accessories.count<=4096;
}
void card_free(Card *c) {
    free(c->slots);
    *c=(Card){0};
}
// The PNG and the card share a file. Walk chunk lengths and verify CRCs
// to find the real IEND. Its byte pattern can also occur inside image data.
// PNG lengths are big-endian. The following product ID is little-endian.
static CardType header(Bytes src,Bytes *preview,Bytes *tail) {
    *preview=(Bytes){0};
    if(!src.p) return CANNOT_OPEN;
    Bytes b=src,sig=take(&b,8);
    if(!sig.p || memcmp(sig.p,"\211PNG\r\n\032\n",8)) return UNKNOWN;
    for(unsigned i=0;;i++) {
        uint32_t n=be32(&b);
        Bytes type=take(&b,4);
        take(&b,n);
        uint32_t crc=be32(&b);
        if(!b.p || n>(64u<<20) || i>65536 || src.n-b.n>(64u<<20) ||
           crc!=mz_crc32(0,type.p,n+4)) return DAMAGED;
        if(!i && (!eq(type,"IHDR") || n!=13)) return DAMAGED;
        if(eq(type,"IEND")) {
            if(n) return DAMAGED;
            break;
        }
    }
    *preview=slice(src,0,src.n-b.n);
    if(!b.n) return IMAGE;
    uint32_t product=u32(&b);
    Bytes mark=net_string(&b),ver=net_string(&b);
    if(!b.p) return DAMAGED;
    if(product!=100 || !eq(ver,"0.0.0")) return UNKNOWN;
    *tail=b;
    if(eq(mark,"【KoiKatuChara】") || eq(mark,"【KoiKatuCharaSP】"))return LEGACY;
    if(eq(mark,"【KoiKatuClothes】"))return CLOTHES;
    return eq(mark,"【KoiKatuCharaSun】")?CHARACTER:UNKNOWN;
}
CardType card_peek(Bytes src,Bytes *preview){
    Bytes tail;
    return header(src,preview,&tail);
}
// The two non-Sun families observed locally share this exact directory
// and shape layout. Reject other versions before interpreting any blocks.
static bool legacy_layout(Value info){
    if(info.kind!=LIST || info.count!=5)return false;
    const char *names[]={"Custom","Coordinate","Parameter","Status","KKEx"};
    const char *versions[]={"0.0.0","0.0.0","0.0.5","0.0.0","3"};
    unsigned seen=0;
    for(int i=0;i<5;i++){
        Value row=unpack(&info.raw);
        for(int j=0;j<5;j++)if(eq(member(row,"name").raw,names[j]) &&
            eq(member(row,"version").raw,versions[j]))seen|=1<<j;
    }
    return seen==31;
}
CardType card_read(Card *c, Bytes src) {
    *c=(Card){0};
    Bytes b;
    CardType kind=header(src,&c->png,&b);
    if(kind==CLOTHES){
        // A standalone coordinate has a name and one length-prefixed outfit.
        // Its extension data belongs to this file, never to the wearer.
        if(!net_string(&b).p)return DAMAGED;
        Outfit single={0};
        if(!outfit(&single,sized(&b)))return DAMAGED;
        if(b.n){
            Bytes tag=net_string(&b);
            if(!tag.p || b.n<4)return DAMAGED;
            if(!eq(tag,"KKEx") || u32(&b)!=3)return UNKNOWN;
            c->plugins=segment(&b);
            if(c->plugins.kind!=MAP)return DAMAGED;
            Value resolver=member(c->plugins,"com.bepis.sideloader.universalautoresolver");
            c->resolver=member(item(resolver,1),"info");
        }
        c->slots=malloc(sizeof(single));
        if(!c->slots)return DAMAGED;
        *c->slots=single;c->count=1;
        return CLOTHES;
    }
    c->legacy=kind==LEGACY;
    if(!c->legacy && kind!=CHARACTER)return kind;
    sized(&b);
    Value info=member(segment(&b),"lstInfo");
    if(c->legacy && !legacy_layout(info))return LEGACY;
    uint64_t n=u64(&b);
    // Directory positions start at the block payload, independent of PNG
    // size and directory order. Bound each block against that region alone.
    Bytes data=take(&b,n);
    if(!data.p || info.kind!=LIST || info.count>1024) return DAMAGED;
    for(size_t i=0;i<info.count;i++) {
        Value entry=unpack(&info.raw);
        Bytes name=member(entry,"name").raw;
        int pos=integer(member(entry,"pos"),-1),size=integer(member(entry,"size"),-1);
        Bytes block=slice(data,pos,size);
        if(!block.p || !name.p) return DAMAGED;
        if(eq(name,"Custom")) {
            c->face=segment(&block);
            c->body=segment(&block);
            c->hair=member(segment(&block),"parts");
        } else if(eq(name,"Coordinate")) c->outfits=unpack(&block);
        else if(eq(name,"Parameter")) c->parameter=unpack(&block);
        else if(eq(name,"Status")){
            c->status=unpack(&block);
            c->initial=integer(member(c->status,"coordinateType"),0);
        }
        else if(eq(name,"KKEx")) {
            c->plugins=unpack(&block);
            Value resolver=member(c->plugins,"com.bepis.sideloader.universalautoresolver");
            c->resolver=member(item(resolver,1),"info");
        }
    }
    Value list=c->outfits;
    if(c->face.kind!=MAP || c->body.kind!=MAP || c->hair.kind!=LIST ||
       list.kind!=LIST || !list.count || list.count>CARD_SLOT_LIMIT) return DAMAGED;
    if(c->legacy && (list.count!=7 || c->hair.count!=4 || member(c->face,"shapeValueFace").count!=52 ||
        member(c->body,"shapeValueBody").count!=44))return LEGACY;
    c->slots=calloc(list.count,sizeof(Outfit));
    if(!c->slots) return DAMAGED;
    c->count=(int)list.count;
    if(c->initial<0 || c->initial>=c->count)c->initial=0;
    for(int i=0;i<c->count;i++) {
        Value bin=unpack(&list.raw);
        if(bin.kind!=BIN || !outfit(c->slots+i,bin.raw)) return DAMAGED;
        if(c->legacy && c->slots[i].clothes.count!=9)return LEGACY;
    }
    return CHARACTER;
}
