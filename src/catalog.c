#include "catalog.h"
#include <SDL3/SDL.h>

int piece_id(Value list,int index) {
    return integer(member(item(list,index),"id"),-1);
}
int clothes_category(int index) {
    return index==8?112:105+index;
}
int clothing_layer(int category){
    if(category>=105 && category<=111)return category-105;
    if(category==112)return 8;
    if((category>=200 && category<=202) || (category>=210 && category<=212))return 0;
    return -1;
}
bool open_resource(Unity *u,const char *root,const char *ab) {
    if(!safe_path(ab))return false;
    char *path=NULL;
    SDL_asprintf(&path,"%s/abdata/%s",root,ab);
    bool ok=path && unity_open(u,path);
    SDL_free(path);
    return ok;
}
const Part *lookup(const Catalog *c,int category,int id) {
    for(int i=0;i<c->count;i++)
        if(c->parts[i].category==category && c->parts[i].id==id)return c->parts+i;
    return NULL;
}
static void read_table(Catalog *c,Bytes src) {
    Value table=unpack(&src),keys=member(table,"lstKey"),rows=member(table,"dictList");
    int cat=integer(member(table,"categoryNo"),-1);
    if(cat<0 || keys.kind!=LIST || rows.kind!=MAP || keys.count>500)return;
    while(rows.count--){
        int id=integer(unpack(&rows.raw),-1);
        Value row=unpack(&rows.raw),cols=keys;
        if(id<0 || row.kind!=LIST)continue;
        Part p={.category=cat,.id=id};
        bool explicit_uv=false;
        while(cols.raw.n && row.raw.n){
            Bytes key=unpack(&cols.raw).raw,value=unpack(&row.raw).raw;
            // Expression rows have no asset path. Keep the pattern indirection
            // even though these rows are not wearable parts.
            if(cat==2 && id<SDL_arraysize(c->eye_pattern) && eq(key,"EyesPtn")){
                char text[8],*end;
                if(copy_text(text,sizeof(text),value)){
                    long index=strtol(text,&end,10);
                    if(end!=text && !*end && index>=0 && index<512)c->eye_pattern[id]=(int)index;
                }
            }
            if(eq(key,"HideHair"))p.hide_hair=eq(value,"1");
            if(eq(key,"Coordinate"))p.coordinate=eq(value,"2")?2:eq(value,"1")?1:0;
            if(cat==100 && eq(key,"ShapeAnime"))copy_text(p.shape_anime,sizeof(p.shape_anime),value);
            if(eq(key,"MainAB"))copy_text(p.ab,sizeof(p.ab),value);
            if(eq(key,"MainData") || eq(key,"EyeTex") || eq(key,"EyebrowTex") ||
               eq(key,"EyelineUpTex") || eq(key,"EyelineDownTex") || eq(key,"NoseTex") || eq(key,"LiplineTex"))copy_text(p.name,sizeof(p.name),value);
            if(eq(key,"EyeWhiteTex") || eq(key,"EyeHiUpTex") || eq(key,"EyeHiDownTex"))
                copy_text(p.name,sizeof(p.name),value);
            if(eq(key,"EyelineShadowTex"))copy_text(p.eye_shadow,sizeof(p.eye_shadow),value);
            if(eq(key,"NotBra")){p.bra_flag=value.n!=0;p.not_bra=eq(value,"1");}
            if(eq(key,"MabUV")){explicit_uv=value.n!=0;p.bra_atlas=eq(value,"1");}
            if(eq(key,"OverBraMask"))copy_text(p.bra_mask,sizeof(p.bra_mask),value);
            if(eq(key,"OverBraMaskAB"))copy_text(p.bra_mask_ab,sizeof(p.bra_mask_ab),value);
            if(eq(key,"OverInnerMask"))copy_text(p.inner_mask,sizeof(p.inner_mask),value);
            if(eq(key,"OverInnerMaskAB"))copy_text(p.inner_mask_ab,sizeof(p.inner_mask_ab),value);
            if(eq(key,"OverBodyMask"))copy_text(p.body_mask,sizeof(p.body_mask),value);
            if(eq(key,"OverBodyMaskAB"))copy_text(p.body_mask_ab,sizeof(p.body_mask_ab),value);
            if(eq(key,"MainTex"))copy_text(p.texture,sizeof(p.texture),value);
            if(eq(key,"ColorMaskTex"))copy_text(p.mask,sizeof(p.mask),value);
            if(eq(key,"MainTexAB"))copy_text(p.tex_ab,sizeof(p.tex_ab),value);
            if(eq(key,"ColorMaskAB") || eq(key,"ColorMaskTexAB"))copy_text(p.mask_ab,sizeof(p.mask_ab),value);
            if(eq(key,"Parent"))copy_text(p.parent,sizeof(p.parent),value);
        }
        if(!explicit_uv)p.bra_atlas=p.coordinate==2;
        if(cat==409){
            strcpy(p.ab,p.mask_ab);
            strcpy(p.name,p.mask);
        }
        if(!safe_path(p.ab) || !p.name[0] || c->count>=65536)continue;
        if(c->count==c->capacity){
            int n=c->capacity?c->capacity*2:256;
            Part *next=realloc(c->parts,n*sizeof(Part));
            if(!next)return;
            c->parts=next;c->capacity=n;
        }
        c->parts[c->count++]=p;
    }
}
bool catalog_load(Catalog *c,const char *root) {
    *c=(Catalog){0};
    char *path=NULL;
    SDL_asprintf(&path,"%s/abdata/list/characustom",root);
    if(!path)return false;
    int count=0;
    char **names=SDL_GlobDirectory(path,"*.unity3d",SDL_GLOB_CASEINSENSITIVE,&count);
    SDL_free(path);
    for(int i=0;i<count;i++){
        Unity u;
        char ab[512];
        snprintf(ab,sizeof(ab),"list/characustom/%s",names[i]);
        if(!open_resource(&u,root,ab))continue;
        for(int j=0;j<u.count;j++){
            Object *o=u.objects+j;
            if(o->type->id==49)read_table(c,string(field(fields(&u,o),"m_Script")));
        }
        unity_close(&u);
        c->files++;
    }
    SDL_free(names);
    return lookup(c,100,0)!=NULL;
}
void catalog_free(Catalog *c) {
    free(c->parts);
    *c=(Catalog){0};
}
