#include "mods.h"
#include "library.h"
#include <ctype.h>
#include <windows.h>

bool archive_open(Archive *a,const char *path){
    *a=(Archive){.file=source_open(path)};
    Bytes b=a->file.bytes;
    if(b.p && mz_zip_reader_init_mem(&a->zip,b.p,b.n,0))return true;
    source_close(&a->file);
    return false;
}
void archive_close(Archive *a){
    mz_zip_reader_end(&a->zip);
    source_close(&a->file);
}
Bytes archive_read(Archive *a,int index,size_t limit,void **allocation){
    mz_zip_archive_file_stat stat;
    *allocation=NULL;
    if(index<0 || !mz_zip_reader_file_stat(&a->zip,index,&stat) ||
       !safe_path(stat.m_filename) || stat.m_is_encrypted || !stat.m_is_supported ||
       !stat.m_uncomp_size || stat.m_uncomp_size>limit)return (Bytes){0};
    if(stat.m_method==0){
        Bytes h=slice(a->file.bytes,stat.m_local_header_ofs,30);
        if(!h.p || u32(&h)!=0x04034b50 || stat.m_comp_size!=stat.m_uncomp_size)return (Bytes){0};
        take(&h,22);
        size_t name=read_num(&h,2,false),extra=read_num(&h,2,false);
        size_t start=stat.m_local_header_ofs+30;
        if(!eq(slice(a->file.bytes,start,name),stat.m_filename))return (Bytes){0};
        return slice(a->file.bytes,start+name+extra,stat.m_uncomp_size);
    }
    if(stat.m_method!=8 || stat.m_uncomp_size>stat.m_comp_size*1024ull+(1u<<20))return (Bytes){0};
    size_t n=0;
    *allocation=mz_zip_reader_extract_to_heap(&a->zip,index,&n,0);
    return (Bytes){*allocation,*allocation?n:0};
}
static const char *tag(const char *src,const char *key,char *dest,size_t cap){
    char open[64],close[64];
    snprintf(open,sizeof(open),"<%s>",key);snprintf(close,sizeof(close),"</%s>",key);
    const char *p=SDL_strcasestr(src,open);
    if(!p)return NULL;
    p+=strlen(open);
    const char *end=SDL_strcasestr(p,close);
    if(!end)return NULL;
    while(p<end && isspace((unsigned char)*p))p++;
    const char *last=end;
    while(p<last && isspace((unsigned char)last[-1]))last--;
    if(!copy_text(dest,cap,(Bytes){(void*)p,last-p}))return NULL;
    return end+strlen(close);
}
void mod_manifest(Package *p,const char *xml){
    if(SDL_strcasestr(xml,"<!DOCTYPE") || SDL_strcasestr(xml,"<!ENTITY") ||
       !tag(xml,"guid",p->guid,sizeof(p->guid)) || !*p->guid)return;
    tag(xml,"version",p->version,sizeof(p->version));
    char game[128];
    bool declared=false;
    while((xml=tag(xml,"game",game,sizeof(game)))){
        // The loader trims entries and removes empty game declarations
        // before deciding whether the package restricts its target.
        if(!*game)continue;
        declared=true;
        if(SDL_strcasestr(game,"sunshine") || !SDL_strcasecmp(game,"KKS"))p->rank=3;
        else if(!p->rank && (SDL_strcasestr(game,"koikatu") || SDL_strcasestr(game,"koikatsu")))p->rank=1;
    }
    if(!declared)p->rank=2;
}
void mod_free(ModIndex *index){
    for(int i=0;i<index->count;i++)free(index->items[i].path);
    free(index->items);free(index->root);
    *index=(ModIndex){0};
}
static int by_path(const void *a,const void *b){
    return strcmp(((const Package*)a)->path,((const Package*)b)->path);
}
static bool read_manifest(Package *p,int *parsed){
    const char *path=p->path;
    uint64_t size=p->size;
    // Scanning never maps entire archives. Read only the ZIP directory and manifest.
    int length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,NULL,0);
    wchar_t *w=calloc(length,sizeof(wchar_t));
    if(!w || !length){free(w);return false;}
    MultiByteToWideChar(CP_UTF8,0,path,-1,w,length);
    FILE *file=_wfopen(w,L"rb");
    free(w);
    if(!file)return true;
    mz_zip_archive zip={0};
    if(mz_zip_reader_init_cfile(&zip,file,size,0)){
        int n=mz_zip_reader_locate_file(&zip,"manifest.xml",NULL,0);
        mz_zip_archive_file_stat st;
        if(n>=0 && mz_zip_reader_file_stat(&zip,n,&st) && st.m_uncomp_size<(1u<<20)){
            char *xml=calloc(st.m_uncomp_size+1,1);
            if(xml && mz_zip_reader_extract_to_mem(&zip,n,xml,st.m_uncomp_size,0)){
                mod_manifest(p,xml);
                if(parsed)(*parsed)++;
            }
            free(xml);
        }
        mz_zip_reader_end(&zip);
    }
    fclose(file);
    return true;
}
typedef struct {ModIndex *dst,*old;SDL_AtomicInt *serial;int expected;} Scan;
static bool index_file(const char *path,uint64_t size,uint64_t stamp,void *ctx){
    Scan *scan=ctx;
    if(scan->serial && SDL_GetAtomicInt(scan->serial)!=scan->expected)return false;
    ModIndex *index=scan->dst;
    if(index->count>=100000)return false;
    if(index->count==index->capacity){
        int cap=index->capacity?index->capacity*2:512;
        Package *more=realloc(index->items,cap*sizeof(Package));
        if(!more)return false;
        index->items=more;index->capacity=cap;
    }
    Package *p=index->items+index->count++;
    *p=(Package){.path=_strdup(path),.size=size,.stamp=stamp};
    if(!p->path)return false;
    if(scan->old && scan->old->count){
        Package *old=bsearch(p,scan->old->items,scan->old->count,sizeof(Package),by_path);
        if(old && old->size==size && old->stamp==stamp){
            char *name=p->path;*p=*old;p->path=name;index->reused++;return true;
        }
    }
    return read_manifest(p,&index->parsed);
}
bool mod_scan(ModIndex *index,const char *root,SDL_AtomicInt *serial,int expected){
    ModIndex next={.root=_strdup(root)};
    char *dir=NULL;
    SDL_asprintf(&dir,"%s/mods",root);
    Scan scan={&next,index->root && !strcmp(root,index->root)?index:NULL,serial,expected};
    bool ok=dir && next.root && walk_files(dir,".zipmod",index_file,&scan);
    SDL_free(dir);
    if(!ok){mod_free(&next);return false;}
    if(next.count)qsort(next.items,next.count,sizeof(Package),by_path);
    mod_free(index);*index=next;
    return true;
}
static int compare_version(const char *a,const char *b){
    for(int i=0;i<8;i++){
        while(*a && !isdigit((unsigned char)*a))a++;
        while(*b && !isdigit((unsigned char)*b))b++;
        char *x,*y;
        unsigned long left=strtoul(a,&x,10),right=strtoul(b,&y,10);
        if(left!=right)return left>right?1:-1;
        a=x;b=y;
    }
    return 0;
}
const Package *package_for(const ModIndex *index,const char *guid,int *matches){
    const Package *best=NULL;
    *matches=0;
    if(!index)return NULL;
    for(int i=0;i<index->count;i++){
        Package *p=index->items+i;
        if(!p->rank || SDL_strcasecmp(guid,p->guid))continue;
        if(p->rank==MOD_PENDING){
            // A matching name alone cannot make an old rejection eligible.
            // The file path has already been revalidated by index_file.
            Package current={.path=p->path,.size=p->size,.stamp=p->stamp};
            if(!p->path || !read_manifest(&current,NULL) || current.rank<=0 ||
               SDL_strcasecmp(guid,current.guid))continue;
            *p=current;
        }
        (*matches)++;
        if(!best || p->rank>best->rank || (p->rank==best->rank &&
            compare_version(p->version,best->version)>0))best=p;
    }
    return best;
}
