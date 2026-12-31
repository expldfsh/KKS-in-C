#include "unity.h"
#include <SDL3/SDL_stdinc.h>

static bool parse_type(Bytes *b,Type *t,int version) {
    t->id=u32(b);
    take(b,3+16+(t->id==114?16:0));
    uint32_t count=u32(b),size=u32(b);
    int stride=version>=19?32:24;
    if(!count || count>65536)return false;
    Bytes rows=take(b,(size_t)count*stride),strings=take(b,size);
    if(!b->p || !(t->nodes=calloc(count,sizeof(Node))))return false;
    Node *parents[64]={0};
    int prev=-1;
    for(unsigned i=0;i<count;i++) {
        Bytes r=take(&rows,stride);
        Node *n=t->nodes+i;
        n->depth=r.p[2];
        n->array=(r.p[3]&1)!=0;
        if(n->depth>prev+1 || n->depth>=64 || (i && !n->depth))return false;
        while(prev>=n->depth)parents[prev--]->end=n;
        parents[n->depth]=n;
        prev=n->depth;
        take(&r,8);
        uint32_t key=u32(&r);
        if(key>>31){
            n->common=key&0x7fffffff;
            switch(n->common) {
                case 155:n->name="first";break;
                case 778:n->name="second";break;
                case 427:n->name="m_Name";break;
                case 374:n->name="m_GameObject";break;
                case 349:n->name="m_Enabled";break;
                case 490:n->name="m_Script";break;
                case 795:n->name="size";break;
                case 106:n->name="data";break;
                default:n->name="";
            }
        }else{
            Bytes text=slice(strings,key,strings.n-key);
            n->name=(const char*)zstring(&text).p;
            if(!n->name)return false;
        }
        n->size=(int)u32(&r);
        take(&r,4);
        n->flags=u32(&r);
    }
    while(prev>=0)parents[prev--]->end=t->nodes+count;
    // Fixed-size structures may include a final aligned field. Unity's
    // byteSize excludes its padding (e.g. 10-byte blend shapes occupy 12).
    for(Node *n=t->nodes+count;n!=t->nodes;){
        n--;
        if(n->size>0 && (n->flags&0x8000)){
            size_t span=0;
            for(Node *k=n+1;k<n->end;k=k->end){
                if(k->size<0){span=0;break;}
                span+=k->size;
                if(k->flags&0x4000)span=(span+3)&~3ull;
            }
            if(span>0 && span<INT32_MAX)n->size=(int)span;
        }
    }
    if(version>=21){size_t n=u32(b);take(b,n*4);}
    return b->p!=NULL;
}
static int compare_object(const void *a,const void *b) {
    int64_t x=((const Object*)a)->id,y=((const Object*)b)->id;
    return (x>y)-(x<y);
}
static bool metadata(Unity *u) {
    int e=u->entry;
    Bytes b=bundle_get(&u->pack,e,0,48);
    size_t meta=be32(&b);
    be32(&b);
    int ver=u->version=(int)be32(&b);
    size_t base=be32(&b);
    if(!b.p || b.p[0] || ver<17 || ver>22)return false;
    take(&b,4);
    if(ver==22){meta=be32(&b);take(&b,8);base=read_num(&b,8,true);}
    if(!meta || meta>(64u<<20) || base>u->pack.entries[e].size)return false;
    b=bundle_get(&u->pack,e,ver==22?48:20,meta);
    zstring(&b);
    take(&b,4);
    if(!read_num(&b,1,false))return false;
    u->ntypes=(int)u32(&b);
    if(u->ntypes<=0 || u->ntypes>8192 || !(u->types=calloc(u->ntypes,sizeof(Type))))return false;
    for(int i=0;i<u->ntypes;i++)if(!parse_type(&b,u->types+i,ver))return false;
    // Field alignment is relative to serialized data, not the container file.
    for(int i=0;i<u->ntypes;i++){
        Node *root=u->types[i].nodes;
        for(Node *n=root;n<root->end;n++)n->bias=(int)((uintptr_t)b.p-(meta-b.n)+base)&3;
    }
    u->count=(int)u32(&b);
    if(u->count<=0 || u->count>1000000 || !(u->objects=calloc(u->count,sizeof(Object))))return false;
    for(int i=0;i<u->count;i++){
        take(&b,(meta-b.n+3)/4*4-(meta-b.n));
        Object *o=u->objects+i;
        o->id=(int64_t)u64(&b);
        size_t start=ver==22?u64(&b):u32(&b);
        o->size=u32(&b);
        uint32_t type=u32(&b);
        if(!b.p || type>=(unsigned)u->ntypes || start>u->pack.entries[e].size-base ||
           o->size>u->pack.entries[e].size-base-start)return false;
        o->offset=start+base;
        o->type=u->types+type;
    }
    qsort(u->objects,u->count,sizeof(Object),compare_object);
    size_t scripts=u32(&b);
    take(&b,scripts*12);
    u->refs=(int)u32(&b);
    if(u->refs<0 || u->refs>65536)return false;
    if(u->refs && !(u->external=calloc(u->refs,sizeof(Bytes))))return false;
    for(int i=0;i<u->refs;i++){
        zstring(&b);
        take(&b,20);
        u->external[i]=zstring(&b);
    }
    return b.p!=NULL;
}
void unity_close(Unity *u) {
    if(u->types)for(int i=0;i<u->ntypes;i++)free(u->types[i].nodes);
    free(u->types);free(u->objects);free(u->external);
    bundle_close(&u->pack);
    source_close(&u->source);
    *u=(Unity){0};
}
static bool open_pack(Unity *u,Bytes bytes) {
    if(bundle_open(&u->pack,bytes)){
        for(int i=0;i<u->pack.files;i++)if(u->pack.entries[i].flags&4){u->entry=i;break;}
        if(metadata(u))return true;
    }
    unity_close(u);
    return false;
}
// unity_read borrows an archive member until unity_close.
// unity_open stores its own file mapping in u->source.
bool unity_read(Unity *u,Bytes bytes) {
    *u=(Unity){0};
    return open_pack(u,bytes);
}
bool unity_open(Unity *u,const char *path) {
    *u=(Unity){.source=source_open(path)};
    return open_pack(u,u->source.bytes);
}
Object *object(Unity *u,int64_t id) {
    if(!id || !u->count)return NULL;
    Object o={.id=id};
    return bsearch(&o,u->objects,u->count,sizeof(Object),compare_object);
}
// Pair the type tree with a bounded view of this object's payload.
// Both halves of a Field depend on the owning Unity instance.
Field fields(Unity *u,Object *o) {
    if(!o)return (Field){0};
    return (Field){o->type->nodes,bundle_get(&u->pack,u->entry,o->offset,o->size)};
}
// Unity aligns the end of flagged fields to four bytes. Compute sizes for
// variable trees, skipping fixed-stride arrays without decoding their data.
static void skip(Bytes *b,Node *n,int *budget) {
    if(!b->p || --*budget<0){*b=(Bytes){0};return;}
    if(n->size>=0)take(b,n->size);
    else if(n->array && n->end-n>=3) {
        Node *el=n+2;
        size_t count=u32(b);
        if(el->size>0 && !(el->flags&0x4000))take(b,count*el->size);
        else for(size_t i=0;i<count && b->p;i++)skip(b,el,budget);
    }else if(n+1<n->end) {
        for(Node *k=n+1;k<n->end && b->p;k=k->end)skip(b,k,budget);
    }else *b=(Bytes){0};
    if(n->flags&0x4000)take(b,(n->bias-(uintptr_t)b->p)&3);
}
static Field consume(Bytes *b,Node *n) {
    Bytes start=*b;
    int budget=2000000;
    skip(b,n,&budget);
    if(!b->p)return (Field){0};
    return (Field){n,slice(start,0,start.n-b->n)};
}
Field field(Field f,const char *name) {
    if(f.node && f.bytes.p){
        int budget=2000000;
        for(Node *n=f.node+1;n<f.node->end && f.bytes.p;n=n->end){
            if(!strcmp(n->name,name))return consume(&f.bytes,n);
            skip(&f.bytes,n,&budget);
        }
    }
    return (Field){0};
}
Array array(Field f) {
    Node *n=f.node;
    if(n && !n->array && n+1<n->end)n++;
    if(!n || !n->array || n->end-n<3)return (Array){0};
    int count=(int)u32(&f.bytes);
    Node *el=n+2;
    int stride=el->size;
    if(count<0 || count>268435456 || count>f.bytes.n ||
       (stride>0 && (size_t)count*stride>f.bytes.n))return (Array){0};
    return (Array){{el,f.bytes},count,stride};
}
Field next_field(Array *a) {
    if(a->n<=0)return (Field){0};
    a->n--;
    return consume(&a->element.bytes,a->element.node);
}
Field element(Array a,int i) {
    if(i<0 || i>=a.n)return (Field){0};
    if(a.stride>0)return (Field){a.element.node,slice(a.element.bytes,(size_t)i*a.stride,a.stride)};
    while(i--)next_field(&a);
    return next_field(&a);
}
Bytes string(Field f) {
    size_t n=u32(&f.bytes);
    return take(&f.bytes,n);
}
int number(Field f) {return (int)read_num(&f.bytes,f.bytes.n<4?(int)f.bytes.n:4,false);}
float real(Field f) {
    uint32_t x=u32(&f.bytes);
    float v;
    memcpy(&v,&x,4);
    return v;
}
int64_t pointer(Field f) {
    if(u32(&f.bytes))return 0;
    return (int64_t)u64(&f.bytes);
}
// StreamingInfo points to a sibling entry in this UnityFS archive. Never
// treat a serialized path as a filesystem path or accept a partial basename.
Bytes unity_stream(Unity *u,Field stream,size_t size){
    Field off=field(stream,"offset");
    int stored=number(field(stream,"size"));
    Bytes path=string(field(stream,"path"));
    if((off.bytes.n!=4 && off.bytes.n!=8) || stored<=0 || !size || size>(size_t)stored ||
       !path.n || memchr(path.p,0,path.n))return (Bytes){0};
    size_t offset=off.bytes.n==8?u64(&off.bytes):u32(&off.bytes);
    for(int i=0;i<u->pack.files;i++){
        Bytes name=u->pack.entries[i].name;
        if(!name.n || name.n>path.n)continue;
        size_t at=path.n-name.n;
        if(at && path.p[at-1]!='/' && path.p[at-1]!='\\')continue;
        if(!memcmp(path.p+at,name.p,name.n))return bundle_get(&u->pack,i,offset,size);
    }
    return (Bytes){0};
}
Bytes object_name(Unity *u,Object *o) {
    return string(field(fields(u,o),"m_Name"));
}
// Unity's asset table identifies a prefab root even if a child happens to
// have the same name. Only use a unique, local, correctly typed match.
static Object *container_asset(Unity *u,int type,const char *name){
    Object *match=NULL;
    size_t length=strlen(name);
    if(!length)return NULL;
    for(int i=0;i<u->count;i++){
        Object *o=u->objects+i;
        if(o->type->id!=142)continue;
        Array list=array(field(fields(u,o),"m_Container"));
        if(list.n>65536)return NULL;
        while(list.n){
            Field entry=next_field(&list);
            if(!entry.node)return NULL;
            Bytes path=string(field(entry,"first"));
            if(!path.n || memchr(path.p,0,path.n))continue;
            size_t start=path.n,end=path.n;
            while(start && path.p[start-1]!='/' && path.p[start-1]!='\\'){
                start--;
                if(end==path.n && path.p[start]=='.')end=start;
            }
            if(end-start!=length || SDL_strncasecmp((const char *)path.p+start,name,length))continue;
            Object *candidate=object(u,pointer(field(field(entry,"second"),"asset")));
            if(!candidate || candidate->type->id!=type)continue;
            if(match && candidate!=match)return NULL;
            match=candidate;
        }
    }
    return match;
}
static Object *by_name(Unity *u,int type,const char *name){
    Object *folded=NULL;
    bool ambiguous=false;
    size_t length=strlen(name);
    for(int i=0;i<u->count;i++){
        Object *o=u->objects+i;
        if(o->type->id!=type)continue;
        Bytes key=object_name(u,o);
        if(eq(key,name))return o;
        if(key.n && key.n==length && !SDL_strncasecmp((const char*)key.p,name,length)){
            if(folded)ambiguous=true;
            folded=o;
        }
    }
    return ambiguous?NULL:folded;
}
Object *find_asset(Unity *u,int type,const char *name){
    Object *root=container_asset(u,type,name);
    return root?root:by_name(u,type,name);
}
Object *find_variant(Unity *u,int type,const char *name,const char *base){
    // When the base asset is exported, a variant must also be loadable by
    // its bundle key. Scanning internal object names on every miss can
    // decompress an entire texture library before we even read the base.
    Object *variant=container_asset(u,type,name);
    if(variant || container_asset(u,type,base))return variant;
    return by_name(u,type,name);
}
Object *find_object(Unity *u,int type,const char *name) {
    for(int i=0;i<u->count;i++){
        Object *o=u->objects+i;
        if(o->type->id==type && eq(object_name(u,o),name))return o;
    }
    return NULL;
}
