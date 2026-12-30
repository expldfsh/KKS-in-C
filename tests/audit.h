#include "library.h"
typedef struct {
    int total,counts[7],slots[1025],max_acc,resolver;
} Audit;
static bool inspect_one(const char *path,uint64_t size,uint64_t stamp,void *context) {
    Audit *a=context;
    Source s=source_open(path);
    Card c;
    CardType t=card_read(&c,s.bytes);
    if(t==CHARACTER && c.legacy)t=LEGACY;
    a->total++;
    a->counts[t]++;
    if(t==CHARACTER){
        a->slots[c.count]++;
        if(c.resolver.count)a->resolver++;
        for(int i=0;i<c.count;i++)if(c.slots[i].accessories.count>a->max_acc)
            a->max_acc=(int)c.slots[i].accessories.count;
    }
    card_free(&c);source_close(&s);
    return true;
}
static int audit(const char *dir) {
    Audit a={0};
    Uint64 start=SDL_GetTicks();
    if(!walk_files(dir,".png",inspect_one,&a) || !a.total)return 2;
    printf("total=%d character=%d clothes=%d ordinary=%d legacy=%d unknown=%d malformed=%d unreadable=%d\n",
        a.total,a.counts[0],a.counts[1],a.counts[2],a.counts[3],a.counts[4],a.counts[5],a.counts[6]);
    for(int i=0;i<=1024;i++)if(a.slots[i])printf("%d:%d ",i,a.slots[i]);
    printf("maxAccessories=%d resolver=%d ms=%llu\n",a.max_acc,a.resolver,SDL_GetTicks()-start);
    return 0;
}
