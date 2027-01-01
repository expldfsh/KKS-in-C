#include "card.h"

static void card_test(void) {
    uint8_t buf[112]="\211PNG\r\n\032\n\0\0\0\15IHDR";
    memcpy(buf+37,"IEND",4);
    for(int i=0;i<2;i++){
        int at=i?37:12,n=i?4:17;
        uint32_t crc=(uint32_t)mz_crc32(0,buf+at,n);
        for(int j=0;j<4;j++)buf[at+n+j]=(uint8_t)(crc>>(24-8*j));
    }
    Card card;
    assert(card_read(&card,(Bytes){buf,45})==IMAGE);
    for(size_t i=8;i<45;i++)assert(card_read(&card,(Bytes){buf,i})==DAMAGED);
    memset(buf+49,0x80,5);
    assert(card_read(&card,(Bytes){buf,54})==DAMAGED);
    const char *id="【KoiKatuCharaSun】";
    buf[45]=100;buf[49]=(uint8_t)strlen(id);
    memcpy(buf+50,id,strlen(id));memcpy(buf+50+strlen(id),"\0050.0.0",6);
    Bytes input={buf,56+strlen(id)},png;
    assert(card_peek(input,&png)==CHARACTER && png.n==45);
    assert(card_read(&card,input)==DAMAGED);
    // Identify an outfit-only header without decoding or attaching a slot.
    id="【KoiKatuClothes】";
    buf[49]=(uint8_t)strlen(id);
    memcpy(buf+50,id,strlen(id));memcpy(buf+50+strlen(id),"\0050.0.0",6);
    input=(Bytes){buf,56+strlen(id)};
    assert(card_peek(input,&png)==CLOTHES);
    assert(card_read(&card,input)==CLOTHES && !card.slots && !card.count);
    buf[8]=0xff;
    assert(card_read(&card,(Bytes){buf,45})==DAMAGED);
}

static int inspect(const char *path) {
    Source s=source_open(path);
    Card c;
    CardType t=card_read(&c,s.bytes);
    printf("type=%d slots=%d hair=%zu plugins=%zu resolver=%zu initial=%d legacy=%d\n",
           t,c.count,c.hair.count,c.plugins.count,c.resolver.count,c.initial,c.legacy);
    if(t==CHARACTER)for(int i=0;i<c.count;i++) {
        Outfit o=c.slots[i];
        printf("slot %d accessories=%zu clothes",i,o.accessories.count);
        for(size_t j=0;j<o.clothes.count;j++) printf(" %d",integer(member(item(o.clothes,j),"id"),-1));
        puts("");
    }
    card_free(&c);
    source_close(&s);
    return t==CHARACTER?0:1;
}
