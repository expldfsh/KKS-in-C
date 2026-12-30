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
    g->paths[g->count++]=copy;
    return true;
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
    int c=SDL_strcasecmp(a,b);
    return c?c:strcmp(a,b);
}
bool gallery_scan(Gallery *g,const char *dir,bool outfit,bool defaults,const char *recent){
    Gallery next={.outfit=outfit,.defaults=defaults,.dir=SDL_strdup(dir)};
    if(!next.dir || (!walk_files(dir,".png",collect,&next) && !next.limited))goto fail;
    if(next.count){
        next.matches=malloc(next.count*sizeof(int));
        if(!next.matches)goto fail;
        qsort(next.paths,next.count,sizeof(char*),compare);
        char *key=recent?SDL_strdup(recent):NULL;
        if(key){
            for(char *p=key;*p;p++)if(*p=='/')*p='\\';
            for(int i=0;i<next.count;i++){
                char *path=next.paths[i];
                for(char *p=path;*p;p++)if(*p=='/')*p='\\';
                if(!SDL_strcasecmp(key,path)){
                    memmove(next.paths+1,next.paths,i*sizeof(*next.paths));next.paths[0]=path;break;
                }
            }
            SDL_free(key);
        }
    }
    gallery_filter(&next,g->filter);
    gallery_free(g);*g=next;
    return true;
fail:
    gallery_free(&next);return false;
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
