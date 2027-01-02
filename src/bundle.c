#include "bundle.h"
#include <windows.h>

Bytes zstring(Bytes *b) {
    const uint8_t *end=b->p?memchr(b->p,0,b->n):NULL;
    if(!end){*b=(Bytes){0};return *b;}
    Bytes text=take(b,end-b->p);
    take(b,1);
    return text;
}
static size_t extended(Bytes *b,size_t n) {
    if(n==15) for(;;) {
        if(!b->n)return SIZE_MAX;
        uint8_t x=*take(b,1).p;
        n+=x;
        if(x!=255)break;
    }
    return n;
}
bool lz4_read(Bytes b,uint8_t *out,size_t size) {
    size_t w=0;
    while(b.n) {
        unsigned h=*take(&b,1).p;
        size_t n=extended(&b,h>>4);
        if(n>b.n || n>size-w)return false;
        memcpy(out+w,take(&b,n).p,n);
        w+=n;
        if(!b.n)break;
        size_t d=read_num(&b,2,false);
        n=extended(&b,h&15);
        if(!d || d>w || size-w<4 || n>size-w-4)return false;
        // Overlapping matches repeat the bytes just written.
        for(size_t i=0;i<n+4;i++,w++)out[w]=out[w-d];
    }
    return w==size;
}
static bool expand(Bytes b,int codec,uint8_t *dest,size_t n) {
    if(!b.p)return false;
    if(codec==1)return lzma_block(b,dest,n);
    if(codec==2 || codec==3)return lz4_read(b,dest,n);
    if(codec || n!=b.n)return false;
    memcpy(dest,b.p,n);
    return true;
}
void bundle_close(Bundle *u) {
    if(u->space)VirtualFree(u->space,0,MEM_RELEASE);
    free(u->blocks);
    free(u->entries);
    *u=(Bundle){0};
}
bool bundle_open(Bundle *u,Bytes file) {
    *u=(Bundle){.file=file};
    Bytes b=file;
    if(!eq(zstring(&b),"UnityFS"))return false;
    uint32_t version=be32(&b);
    zstring(&b);zstring(&b);
    uint64_t total=read_num(&b,8,true);
    uint32_t packed=be32(&b),size=be32(&b),flags=be32(&b);
    if(version<6 || version>8 || !b.p || total>file.n || packed>total ||
       !size || size>(32u<<20))return false;
    size_t pos=file.n-b.n;
    if(version>=7)pos=(pos+15)&~15ull;
    bool tail=flags&128;
    Bytes table=slice(file,tail?total-packed:pos,packed);
    if(!tail)pos+=packed;
    if(flags&512)pos=(pos+15)&~15ull;
    uint8_t *temp=malloc(size);
    if(!temp || !expand(table,flags&63,temp,size))goto error;
    Bytes dir={temp,size};
    take(&dir,16);
    uint32_t count=be32(&dir);
    if(!count || count>262144 || !(u->blocks=calloc(count,sizeof(Block))))goto error;
    u->count=(int)count;
    for(int i=0;i<u->count;i++){
        Block *k=u->blocks+i;
        k->offset=pos;
        k->start=u->length;
        k->size=be32(&dir);
        k->packed=be32(&dir);
        k->codec=read_num(&dir,2,true)&63;
        if(!dir.p || !k->size || (!k->codec && k->size!=k->packed))goto error;
        pos+=k->packed;
        u->length+=k->size;
        if(pos>total-(tail?packed:0) || u->length>(8ull<<30))goto error;
    }
    count=be32(&dir);
    if(!count || count>65536 || !(u->entries=calloc(count,sizeof(Entry)+256)))goto error;
    u->files=(int)count;
    for(int i=0;i<u->files;i++){
        Entry *f=u->entries+i;
        f->offset=read_num(&dir,8,true);
        f->size=read_num(&dir,8,true);
        f->flags=be32(&dir);
        Bytes name=zstring(&dir);
        char *dest=(char*)(u->entries+count)+256*i;
        if(!copy_text(dest,256,name) || !safe_path(dest) || f->offset>u->length ||
           f->size>u->length-f->offset)goto error;
        f->name=(Bytes){(uint8_t*)dest,name.n};
    }
    // Reserve one contiguous decoded address range. Committing just the
    // requested blocks later keeps pointers stable even for cross-block reads.
    u->space=VirtualAlloc(NULL,u->length,MEM_RESERVE,PAGE_READWRITE);
    if(!u->space)goto error;
    free(temp);
    return true;
error:
    free(temp);
    bundle_close(u);
    return false;
}
Bytes bundle_get(Bundle *u,int entry,size_t offset,size_t n) {
    if(entry<0 || entry>=u->files)return (Bytes){0};
    Entry f=u->entries[entry];
    if(offset>f.size || n>f.size-offset || n>(512ull<<20))return (Bytes){0};
    // Entry offsets and block starts refer to the decoded stream. Only
    // Block.offset addresses packed bytes in the original file.
    size_t from=f.offset+offset;
    int lo=0,hi=u->count;
    while(hi-lo>1) {
        int m=(lo+hi)/2;
        if(u->blocks[m].start<=from)lo=m;else hi=m;
    }
    Block *k=u->blocks+lo;
    if(u->count==1 && !k->codec && from+n<=k->start+k->size)
        return slice(u->file,k->offset+(from-k->start),n);
    for(;lo<u->count && u->blocks[lo].start<from+n;lo++){
        k=u->blocks+lo;
        if(k->ready)continue;
        if(u->decoded+k->size>(768ull<<20))return (Bytes){0};
        uint8_t *dest=u->space+k->start;
        if(!VirtualAlloc(dest,k->size,MEM_COMMIT,PAGE_READWRITE) ||
           !expand(slice(u->file,k->offset,k->packed),k->codec,dest,k->size))return (Bytes){0};
        u->decoded+=k->size;
        k->ready=true;
    }
    return (Bytes){u->space+from,n};
}
