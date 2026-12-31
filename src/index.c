#include "mods.h"

// Metadata only. Cached file names are comparison keys, never file-open
// instructions. Each hit is re-associated with a freshly enumerated path.
typedef struct {
    uint64_t size,stamp;
    char guid[256],version[64];
    int rank;
    uint32_t length;
} Record;
static bool restore(ModIndex *index,const char *path,const char *root){
    Source file=source_open(path);
    bool ok=false;
    Bytes b=file.bytes;
    if(b.n<16 || b.n>128u*1024*1024)goto done;
    uint32_t crc=u32(&b);
    if(mz_crc32(0,b.p,b.n)!=crc)goto done;
    uint32_t version=u32(&b);
    if(version!=0x31534b4b && version!=0x32534b4b)goto done;
    size_t n=u32(&b);
    if(!eq(take(&b,n),root))goto done;
    int count=(int)u32(&b);
    if(count<=0 || count>100000 || count>b.n/sizeof(Record))goto done;
    index->root=_strdup(root);
    index->items=calloc(count,sizeof(Package));
    if(!index->root || !index->items)goto done;
    for(int i=0;i<count;i++){
        Record rec;
        Bytes data=take(&b,sizeof(rec));
        if(!data.p)goto done;
        memcpy(&rec,data.p,sizeof(rec));
        if(!rec.length || rec.length>131072 || rec.rank<(version==0x31534b4b?0:-1) || rec.rank>3 ||
           rec.guid[sizeof(rec.guid)-1] || rec.version[sizeof(rec.version)-1])goto done;
        Package *p=index->items+index->count++;
        p->path=malloc(rec.length+1);
        if(!p->path || !copy_text(p->path,rec.length+1,take(&b,rec.length)))goto done;
        if(i && strcmp(p[-1].path,p->path)>=0)goto done;
        p->rank=rec.rank;p->size=rec.size;p->stamp=rec.stamp;
        strcpy(p->guid,rec.guid);strcpy(p->version,rec.version);
        // Only v1 rejections can change after dropping empty game tags.
        // Defer those reads until a card actually requests this GUID.
        if(version==0x31534b4b && !p->rank && *p->guid)p->rank=MOD_PENDING;
    }
    ok=!b.n;
done:
    source_close(&file);
    if(!ok)mod_free(index);
    return ok;
}
static void save(const ModIndex *index,const char *path){
    size_t rootlen=strlen(index->root),size=16+rootlen;
    for(int i=0;i<index->count;i++)size+=sizeof(Record)+strlen(index->items[i].path);
    if(size>128u*1024*1024)return;
    uint8_t *data=calloc(1,size);
    if(!data)return;
    uint32_t header[]={0,0x32534b4b,(uint32_t)rootlen};
    memcpy(data,header,12);
    memcpy(data+12,index->root,rootlen);
    memcpy(data+12+rootlen,&index->count,4);
    uint8_t *cursor=data+16+rootlen;
    for(int i=0;i<index->count;i++){
        const Package *p=index->items+i;
        Record rec={p->size,p->stamp};
        strcpy(rec.guid,p->guid);strcpy(rec.version,p->version);
        rec.rank=p->rank;rec.length=(uint32_t)strlen(p->path);
        memcpy(cursor,&rec,sizeof(rec));cursor+=sizeof(rec);
        memcpy(cursor,p->path,rec.length);cursor+=rec.length;
    }
    uint32_t crc=(uint32_t)mz_crc32(0,data+4,size-4);
    memcpy(data,&crc,4);
    char *temp=NULL;
    SDL_asprintf(&temp,"%s.%llu.tmp",path,SDL_GetTicksNS());
    if(temp && SDL_SaveFile(temp,data,size))SDL_RenamePath(temp,path);
    SDL_free(temp);free(data);
}
bool mod_cached(ModIndex *index,const char *root,SDL_AtomicInt *serial,int expected) {
    char *path=NULL;
    SDL_asprintf(&path,"%sviewer.local.index",SDL_GetBasePath());
    if(path && !index->root)restore(index,path,root);
    int previous=index->count;
    bool ok=mod_scan(index,root,serial,expected);
    if(ok && path && (previous!=index->count || index->reused!=index->count))save(index,path);
    SDL_free(path);
    return ok;
}
