#include "../src/catalog.h"
static int resolve(const char *root,const char *path) {
    Source s=source_open(path);
    Card c={0};
    Catalog db;
    bool ok=catalog_load(&db,root) && card_read(&c,s.bytes)==CHARACTER;
    printf("tables=%d parts=%d\n",db.files,db.count);
    if(ok)for(int i=0;i<14;i++){
        int cat=i<5?100+i:clothes_category(i-5);
        int id=!i?integer(member(c.face,"headId"),-1):i<5?piece_id(c.hair,i-1):piece_id(c.slots[0].clothes,i-5);
        const Part *p=lookup(&db,cat,id);
        if(p)printf("%d:%d %s %s %s %s\n",cat,id,p->ab,p->name,p->texture,p->mask);
        else printf("%d:%d missing\n",cat,id);
    }
    card_free(&c);
    catalog_free(&db);
    source_close(&s);
    return !ok;
}
