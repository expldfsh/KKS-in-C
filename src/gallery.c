#include "gallery.h"
#include <SDL3/SDL.h>

static bool collect(const char *path,uint64_t size,uint64_t time,void *context){
    Gallery *g=context;
    if(g->count==100000){g->limited=true;return false;}
    if(g->count==g->capacity){
        int n=g->capacity?g->capacity*2:64;
        char **next=realloc(g->paths,sizeof(char*)*n);
        if(!next)return false;
        g->paths=next;g->capacity=n;
    }
    char *copy=SDL_strdup(path);
    if(!copy)return false;
    for(char *p=copy;*p;p++)if(*p=='/')*p='\\';
    g->paths[g->count++]=copy;
    return true;
}
static bool folder(const char *path,uint64_t size,uint64_t time,void *context){
    Gallery *g=context;
    char *marked=NULL;
    if(SDL_asprintf(&marked,"%s\\",path)<0)return false;
    bool ok=collect(marked,0,0,g);
    SDL_free(marked);
    if(ok)g->folders++;
    return ok;
}
void gallery_free(Gallery *g){
    for(int i=0;i<g->count;i++)SDL_free(g->paths[i]);
    free(g->paths);free(g->matches);SDL_free(g->dir);
    *g=(Gallery){0};
}
void gallery_filter(Gallery *g,const char *text){
    SDL_strlcpy(g->filter,text,sizeof(g->filter));
    g->found=g->page=0;
    size_t n=strlen(g->dir);
    for(int i=0;i<g->count;i++)
        if(!*g->filter || SDL_strcasestr(g->paths[i]+n,g->filter))g->matches[g->found++]=i;
}
static int compare(const void *p,const void *q){
    const char *a=*(char*const*)p,*b=*(char*const*)q;
    bool left=a[strlen(a)-1]=='\\',right=b[strlen(b)-1]=='\\';
    if(left!=right)return left?-1:1;
    int c=SDL_strcasecmp(a,b);
    return c?c:strcmp(a,b);
}
void gallery_prioritize(Gallery *g,const char *recent){
    char *key=recent?SDL_strdup(recent):NULL;
    if(!key)return;
    for(char *p=key;*p;p++)if(*p=='/')*p='\\';
    for(int i=g->folders;i<g->count;i++){
        char *path=g->paths[i];
        if(!SDL_strcasecmp(key,path)){
            char **start=g->paths+g->folders;
            memmove(start+1,start,(i-g->folders)*sizeof(*start));*start=path;break;
        }
    }
    SDL_free(key);
}
static bool scan(Gallery *g,const char *dir,bool outfit,bool defaults,const char *recent,size_t root,const char *filter){
    Gallery next={.outfit=outfit,.defaults=defaults,.dir=SDL_strdup(dir)};
    next.root_length=root;
    if(!next.dir || (!list_level(dir,".png",collect,root?folder:NULL,&next) && !next.limited))goto fail;
    if(next.count){
        next.matches=malloc(next.count*sizeof(int));
        if(!next.matches)goto fail;
        qsort(next.paths,next.count,sizeof(char*),compare);
        for(int i=0;i<next.folders;i++)next.paths[i][strlen(next.paths[i])-1]=0;
        gallery_prioritize(&next,recent);
    }
    gallery_filter(&next,filter);
    gallery_free(g);*g=next;
    return true;
fail:
    gallery_free(&next);return false;
}
// Only the offline benchmark enumerates descendants. User navigation
// must resolve each level from the immediately preceding directory list.
bool gallery_batch(Gallery *g,const char *dir){
    return scan(g,dir,false,false,NULL,0,"");
}
bool gallery_scan(Gallery *g,const char *dir,bool outfit,bool defaults,const char *recent){
    return *dir && scan(g,dir,outfit,defaults,recent,strlen(dir),"");
}
bool gallery_folder(const Gallery *g,int cell){
    return gallery_path(g,cell) && g->matches[g->page*PAGE_SIZE+cell]<g->folders;
}
bool gallery_enter(Gallery *g,int cell){
    return gallery_folder(g,cell) && scan(g,gallery_path(g,cell),g->outfit,g->defaults,NULL,g->root_length,"");
}
bool gallery_up(Gallery *g){
    if(!g->dir || strlen(g->dir)<=g->root_length)return false;
    char *child=SDL_strdup(g->dir),*parent=SDL_strdup(g->dir);
    char *sep=parent?strrchr(parent,'\\'):NULL;
    bool ok=false;
    if(child && sep && (size_t)(sep-parent)>=g->root_length){
        *sep=0;
        if((ok=scan(g,parent,g->outfit,g->defaults,NULL,g->root_length,""))){
            for(int i=0;i<g->folders;i++)if(!strcmp(g->paths[i],child))g->page=i/PAGE_SIZE;
        }
    }
    SDL_free(child);SDL_free(parent);
    return ok;
}
bool gallery_refresh(Gallery *g){
    int page=g->page;
    if(!g->dir || !scan(g,g->dir,g->outfit,g->defaults,NULL,g->root_length,g->filter))return false;
    gallery_page(g,page);return true;
}
void gallery_page(Gallery *g,int delta){
    int last=g->found?(g->found-1)/PAGE_SIZE:0;
    g->page=SDL_clamp(g->page+delta,0,last);
}
const char *gallery_path(const Gallery *g,int cell){
    if(cell<0 || cell>=PAGE_SIZE)return NULL;
    int index=g->page*PAGE_SIZE+cell;
    return index<g->found?g->paths[g->matches[index]]:NULL;
}
int gallery_hit(int x,int y){
    int dx=x-38,dy=y-144;
    if(dx<0 || dy<0 || dx>=4*264 || dy>=2*282 || dx%264>=250 || dy%282>=268)return -1;
    return dx/264+4*(dy/282);
}
