#include "resolve.h"
#include <ctype.h>

bool redirects_read(Redirects *r,Value info) {
    *r=(Redirects){0};
    if(!info.count)return true;
    if(info.kind!=LIST || info.count>32768 || !(r->refs=calloc(info.count,sizeof(Reference))))return false;
    for(size_t i=0;i<info.count;i++){
        Value bin=unpack(&info.raw);
        Value rec=bin.kind==BIN?unpack(&bin.raw):bin;
        Reference *ref=r->refs+r->count;
        ref->cat=integer(member(rec,"CategoryNo"),-1);
        ref->slot=integer(member(rec,"Slot"),-1);
        ref->local=integer(member(rec,"LocalSlot"),-1);
        if(ref->cat>=0 && ref->slot>=0 &&
           copy_text(ref->guid,sizeof(ref->guid),member(rec,"ModID").raw) &&
           copy_text(ref->property,sizeof(ref->property),member(rec,"Property").raw))r->count++;
    }
    return r->count!=0;
}
// The same numeric part ID can occur in different outfits or accessory
// slots. Scope the match by property as well as category and slot. A
// standalone outfit has its own property names and no outfit prefix.
const Reference *redirect(const Redirects *r,int cat,int id,int outfit,int accessory) {
    char prefix[80]={0};
    if(outfit<0){
        if(accessory>=0)snprintf(prefix,sizeof(prefix),"accessory%d.",accessory);
        else strcpy(prefix,"ChaFileClothes.");
    }else if(accessory>=0)snprintf(prefix,sizeof(prefix),"outfit%d.accessory%d.",outfit,accessory);
    else if((cat>=105 && cat<=119) || (cat>=200 && cat<=212) || cat==430)
        snprintf(prefix,sizeof(prefix),"outfit%d.",outfit);
    for(int i=0;i<r->count;i++){
        const Reference *p=r->refs+i;
        if(p->cat!=cat || (p->slot!=id && p->local!=id))continue;
        if(*prefix && strncmp(p->property,prefix,strlen(prefix)))continue;
        return p;
    }
    return NULL;
}
// Parse one logical row in place. Doubled quotes and line breaks inside
// quotes belong to the same cell. Refuse partial rows on malformed input.
static int row(char **src,char **columns,int capacity) {
    char *from=*src,*to=from;
    if(!*from)return 0;
    int count=0;
    while(count<capacity) {
        columns[count++]=to;
        bool quoted=*from=='"';
        if(quoted)from++;
        while(*from){
            if(quoted && *from=='"'){
                from++;
                if(*from!='"'){quoted=false;break;}
            }else if(!quoted && (*from==',' || *from=='\n' || *from=='\r'))break;
            *to++=*from++;
        }
        if(quoted)return -1;
        while(*from==' ' || *from=='\t')from++;
        char c=*from;
        if(c)from++;
        *to++=0;
        if(c==',')continue;
        if(c && c!='\n' && c!='\r')return -1;
        while(*from=='\n' || *from=='\r')from++;
        *src=from;
        return count;
    }
    return -1;
}
static int numeric(const char *s) {
    char *end=NULL;
    long n=strtol(s,&end,10);
    if(end==s || n<0 || n>=INT32_MAX)return -1;
    while(*end==' ' || *end=='\t')end++;
    if(*end)return -1;
    return (int)n;
}
static const char *cell(char **head,char **data,int n,const char *name) {
    for(int i=0;i<n;i++)if(!SDL_strcasecmp(head[i],name))return data[i];
    return "";
}
ListResult csv_lookup(Bytes csv,int cat,int id,Part *out) {
    if(!csv.p || !csv.n || csv.n>8*1024*1024)return LIST_INVALID;
    char *text=malloc(csv.n+1);
    if(!text)return LIST_INVALID;
    memcpy(text,csv.p,csv.n);text[csv.n]=0;
    char *cur=text,*keys[256],*data[256];
    if(csv.n>=3 && !memcmp(cur,"\xef\xbb\xbf",3))cur+=3;
    ListResult result=LIST_OTHER;
    if(row(&cur,data,256)<1 || numeric(data[0])!=cat)goto done;
    result=LIST_INVALID;
    if(row(&cur,data,256)<1 || row(&cur,data,256)<1)goto done;
    int header=row(&cur,keys,256),n;
    if(header<2 || !*cell(keys,keys,header,"ID"))goto done;
    result=LIST_NO_ID;
    while((n=row(&cur,data,256))>0){
        if(n>header)n=header;
        if(numeric(cell(keys,data,n,"ID"))!=id)continue;
        result=LIST_INVALID;
        Part p={.category=cat,.id=id};
        const char *ab=cell(keys,data,n,"MainAB"),*name=cell(keys,data,n,"MainData");
        if(cat==430){
            ab=cell(keys,data,n,"MainTexAB");
            name=cell(keys,data,n,"MainTex");
        }else if(cat==423){
            name=cell(keys,data,n,"NipTex");
        }else if(cat==409){
            ab=cell(keys,data,n,"ColorMaskAB");
            if(!*ab)ab=cell(keys,data,n,"ColorMaskTexAB");
            name=cell(keys,data,n,"ColorMaskTex");
        }else if(!*name){
            const char *key=cat==414?"NoseTex":cat==404?"LiplineTex":cat==408?"EyeTex":cat==406?"EyebrowTex":
                cat==407?"EyeWhiteTex":cat==410?"EyeHiUpTex":cat==411?"EyeHiDownTex":
                cat==412?"EyelineUpTex":"EyelineDownTex";
            name=cell(keys,data,n,key);
        }
        if(!safe_path(ab) || !*name || strlen(ab)>=sizeof(p.ab) || strlen(name)>=sizeof(p.name))break;
        const char *shadow=cell(keys,data,n,"EyelineShadowTex");
        if(strlen(shadow)<sizeof(p.eye_shadow))strcpy(p.eye_shadow,shadow);
        const char *curve=cell(keys,data,n,"ShapeAnime");
        if(cat==100 && strlen(curve)<sizeof(p.shape_anime))strcpy(p.shape_anime,curve);
        p.coordinate=numeric(cell(keys,data,n,"Coordinate"));
        p.hide_hair=numeric(cell(keys,data,n,"HideHair"))==1;
        const char *shorts=cell(keys,data,n,"HideShorts");
        p.show_shorts=*shorts && numeric(shorts)==0;
        strcpy(p.ab,ab);strcpy(p.name,name);
        const char *bra=cell(keys,data,n,"NotBra"),*uv=cell(keys,data,n,"MabUV");
        p.bra_flag=*bra!=0;p.not_bra=numeric(bra)==1;
        p.bra_atlas=*uv?numeric(uv)==1:p.coordinate==2;
        const char *mask_keys[]={"OverBodyMask","OverBraMask","OverInnerMask"};
        const char *bundles[]={"OverBodyMaskAB","OverBraMaskAB","OverInnerMaskAB"};
        char *names_out[]={p.body_mask,p.bra_mask,p.inner_mask};
        char *paths_out[]={p.body_mask_ab,p.bra_mask_ab,p.inner_mask_ab};
        for(int i=0;i<3;i++){
            const char *name=cell(keys,data,n,mask_keys[i]),*path=cell(keys,data,n,bundles[i]);
            if(strlen(name)<sizeof(p.body_mask) && strlen(path)<sizeof(p.body_mask_ab)){
                strcpy(names_out[i],name);strcpy(paths_out[i],path);
            }
        }
        SDL_strlcpy(p.texture,cell(keys,data,n,"MainTex"),sizeof(p.texture));
        SDL_strlcpy(p.mask,cell(keys,data,n,"ColorMaskTex"),sizeof(p.mask));
        SDL_strlcpy(p.tex_ab,cell(keys,data,n,"MainTexAB"),sizeof(p.tex_ab));
        const char *mask_ab=cell(keys,data,n,"ColorMaskAB");
        if(!*mask_ab)mask_ab=cell(keys,data,n,"ColorMaskTexAB");
        if(strlen(mask_ab)>=sizeof(p.mask_ab) || strlen(cell(keys,data,n,"MainTexAB"))>=sizeof(p.tex_ab))break;
        strcpy(p.mask_ab,mask_ab);
        SDL_strlcpy(p.parent,cell(keys,data,n,"Parent"),sizeof(p.parent));
        *out=p;result=LIST_FOUND;
        break;
    }
    if(n<0)result=LIST_INVALID;
done:
    free(text);return result;
}
bool csv_match(Bytes csv,int cat,int id,Part *out){
    return csv_lookup(csv,cat,id,out)==LIST_FOUND;
}
// An explicit pair of zero tokens in a matched optional map row means
// no texture. Empty fields on an unresolved package are still errors.
bool empty_face_map(const Part *p){
    int cat=p->category;
    return (cat==404 || cat==407 || (cat>=409 && cat<=411) || cat==414 || cat==423) &&
           !strcmp(p->ab,"0") && !strcmp(p->name,"0");
}
bool mounted_png(Mounted *m,Image *image,const char *bundle,const char *name){
    // Loose texture overrides are stored in a directory named after the bundle stem.
    if(!m->archive.file.file || image->pixels || !safe_path(bundle) || !safe_path(name))return false;
    const char *ext=strrchr(bundle,'.');
    if(!ext || SDL_strcasecmp(ext,".unity3d"))return false;
    char path[512];
    int length=snprintf(path,sizeof(path),"abdata/%.*s/%s.png",(int)(ext-bundle),bundle,name);
    if(length<=0 || length>=sizeof(path))return false;
    int index=mz_zip_reader_locate_file(&m->archive.zip,path,NULL,0);
    void *allocation=NULL;
    Bytes png=archive_read(&m->archive,index,32u<<20,&allocation);
    bool ok=image_png(image,png,true);
    mz_free(allocation);
    return ok;
}
// Only the liners and their shadow use a head-specific atlas. Check
// the exact high-poly variant before falling back to the common map.
bool face_map(Image *out,Unity *u,Mounted *m,const Part *map,int head,bool shadow,int *loose){
    const char *name=shadow?map->eye_shadow:map->name;
    if(!*name || !strcmp(name,"0"))return false;
    char variant[sizeof(map->name)+12];
    bool specific=head>0 && (map->category==412 || map->category==413);
    if(specific)snprintf(variant,sizeof(variant),"%s_%d",name,head);
    for(int i=specific;i>=0;i--){
        const char *key=i?variant:name;
        if(m && mounted_png(m,out,map->ab,key)){(*loose)++;return true;}
        if(u){
            Object *obj=i?find_variant(u,28,key,name):find_asset(u,28,key);
            if(texture_read(out,u,obj))return true;
        }
    }
    return false;
}
void unmount_part(Mounted *m){
    for(int i=0;i<m->dependency_count;i++){
        unity_close(&m->dependencies[i].unity);
        mz_free(m->dependencies[i].data);
    }
    unity_close(&m->unity);
    mz_free(m->allocation);
    if(m->archive.file.file)archive_close(&m->archive);
    *m=(Mounted){0};
}
bool mount_part(Mounted *m,const ModIndex *index,const Reference *ref){
    *m=(Mounted){0};
    const Package *p=package_for(index,ref->guid,&m->matches);
    m->issue="缺少兼容包";
    if(!p)return false;
    m->issue="包损坏或不可读";
    if(!archive_open(&m->archive,p->path))return false;
    mz_zip_archive *zip=&m->archive.zip;
    ListResult result=LIST_OTHER;
    for(unsigned i=0;i<mz_zip_reader_get_num_files(zip);i++){
        char name[1024];
        unsigned length=mz_zip_reader_get_filename(zip,i,name,sizeof(name));
        if(length<5 || length>sizeof(name) || !SDL_strcasestr(name,"characustom/") ||
           SDL_strcasecmp(name+length-5,".csv"))continue;
        void *temp=NULL;
        Bytes csv=archive_read(&m->archive,i,8u<<20,&temp);
        ListResult row=csv_lookup(csv,ref->cat,ref->slot,&m->part);
        mz_free(temp);
        if(row>result)result=row;
        if(result==LIST_FOUND)break;
    }
    if(result!=LIST_FOUND){
        m->issue=result==LIST_INVALID?"包内列表无法解析":
            result==LIST_NO_ID?"已装版本不含此编号":"包内无此类别列表";
        return false;
    }
    m->issue="未匹配列表行";
    if(empty_face_map(&m->part))return false;
    m->issue="包内无此资源";
    char path[256];
    snprintf(path,sizeof(path),"abdata/%s",m->part.ab);
    int n=mz_zip_reader_locate_file(zip,path,NULL,0);
    mz_zip_archive_file_stat stat;
    if(n<0){
        // An external list can reuse a stock prefab by its exact virtual
        // path. No numerical slot fallback or loose name matching.
        if(!index->root || !open_resource(&m->unity,index->root,m->part.ab))return false;
        m->issue="原版依赖中无对应对象";
        return true;
    }
    if(!mz_zip_reader_file_stat(zip,n,&stat))return false;
    m->method=stat.m_method;
    Bytes file=archive_read(&m->archive,n,512u<<20,&m->allocation);
    m->issue="压缩格式、大小或数据错误";
    if(!file.p)return false;
    m->issue="资源格式未知或损坏";
    if(!unity_read(&m->unity,file))return false;
    m->issue="对象或网格不支持";
    return true;
}

bool bundle_resource(Unity *u,void **allocation,Mounted *m,const char *root,const char *ab){
    *allocation=NULL;
    if(!safe_path(ab) || strlen(ab)>=160)return false;
    if(m && m->archive.file.file){
        char path[180];
        snprintf(path,sizeof(path),"abdata/%s",ab);
        int n=mz_zip_reader_locate_file(&m->archive.zip,path,NULL,0);
        if(n>=0){
            Bytes data=archive_read(&m->archive,n,512u<<20,allocation);
            if(data.p && unity_read(u,data))return true;
            mz_free(*allocation);*allocation=NULL;
            return false;
        }
    }
    return root && open_resource(u,root,ab);
}
bool named_texture(Image *img,Unity *u,Mounted *m,const char *root,const Part *part,
                   bool mask,int *cross,int *loose){
    const char *name=mask?part->mask:part->texture;
    const char *ab=mask?part->mask_ab:part->tex_ab;
    if(!*name || !strcmp(name,"0") || img->pixels)return false;
    if(!*ab || !strcmp(ab,"0"))ab=part->ab;
    bool external=SDL_strcasecmp(ab,part->ab)!=0;
    if(m && mounted_png(m,img,ab,name)){
        (*loose)++;*cross+=external;return true;
    }
    if(external){
        Unity other;
        void *allocation;
        if(bundle_resource(&other,&allocation,m,root,ab)){
            bool ok=texture_read(img,&other,find_asset(&other,28,name));
            unity_close(&other);mz_free(allocation);
            if(ok){(*cross)++;return true;}
        }
    }
    return texture_read(img,u,find_asset(u,28,name));
}

static bool owns_entry(Unity *u,Bytes name){
    if(!u->pack.entries || !name.n)return false;
    Bytes entry=u->pack.entries[u->entry].name;
    return entry.n==name.n && !memcmp(entry.p,name.p,name.n);
}
static Unity *sibling(Mounted *m,Bytes name){
    if(!m || !name.p || !name.n)return NULL;
    for(size_t i=name.n;i>0;i--)if(name.p[i-1]=='/' || name.p[i-1]=='\\'){
        name=slice(name,i,name.n-i);break;
    }
    if(owns_entry(&m->unity,name))return &m->unity;
    for(int i=0;i<m->dependency_count;i++)
        if(owns_entry(&m->dependencies[i].unity,name))return &m->dependencies[i].unity;
    if(!m->archive.file.file || !name.n)return NULL;
    // File IDs are one-based in the referring serialized file. They do
    // not identify a ZIP member. Match the CAB name before using path ID.
    mz_zip_archive *zip=&m->archive.zip;
    while(m->next_entry<mz_zip_reader_get_num_files(zip) && m->dependency_count<4){
        unsigned n=m->next_entry++;
        mz_zip_archive_file_stat stat;
        if(!mz_zip_reader_file_stat(zip,n,&stat))continue;
        const char *path=stat.m_filename,*ext=strrchr(path,'.');
        if(!ext || SDL_strcasecmp(ext,".unity3d") || SDL_strncasecmp(path,"abdata/",7) ||
           !SDL_strcasecmp(path+7,m->part.ab) || stat.m_uncomp_size>(256u<<20)-m->inspected)continue;
        m->inspected+=(size_t)stat.m_uncomp_size;
        Dependency *d=m->dependencies+m->dependency_count;
        Bytes file=archive_read(&m->archive,n,256u<<20,&d->data);
        if(!file.p || !unity_read(&d->unity,file)){
            mz_free(d->data);d->data=NULL;continue;
        }
        m->dependency_count++;
        if(owns_entry(&d->unity,name))return &d->unity;
    }
    return NULL;
}
// A path ID is meaningful only inside its serialized file. Return the
// owner as well as the object so nested references use its external table.
Object *linked_object(Mounted *m,Unity *src,Field ref,Unity **owner){
    *owner=src;
    if(!src || ref.bytes.n<12)return NULL;
    uint32_t file=u32(&ref.bytes);
    int64_t path=(int64_t)u64(&ref.bytes);
    if(!path || file>(uint32_t)src->refs)return NULL;
    if(file){
        Unity *other=sibling(m,src->external[file-1]);
        if(!other)return NULL;
        *owner=other;
    }
    return object(*owner,path);
}
