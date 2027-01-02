#include "loader.h"
#include "mods.h"

static int SDLCALL warm(void *data){
    Loader *l=data;
    ModIndex index={0};
    bool ok=mod_cached(&index,l->index_root,&l->stop_index,0);
    mod_free(&index);
    SDL_SetAtomicInt(&l->indexing,0);
    return ok?0:1;
}
void finish_index(Loader *l,bool cancel){
    if(!l->warming)return;
    if(cancel)SDL_SetAtomicInt(&l->stop_index,1);
    else if(SDL_GetAtomicInt(&l->indexing))return;
    SDL_WaitThread(l->warming,NULL);
    l->warming=NULL;SDL_free(l->index_root);l->index_root=NULL;
}
void prepare_index(Loader *l,const char *root){
    finish_index(l,true);
    l->index_root=SDL_strdup(root);
    if(!l->index_root)return;
    SDL_SetAtomicInt(&l->stop_index,0);
    SDL_SetAtomicInt(&l->indexing,1);
    l->warming=SDL_CreateThread(warm,"mod-index",l);
    if(!l->warming){
        SDL_SetAtomicInt(&l->indexing,0);
        SDL_free(l->index_root);l->index_root=NULL;
    }
}

bool valid_root(const char *root){
    if(!root || !*root)return false;
    SDL_PathInfo info;
    char *p=NULL;
    SDL_asprintf(&p,"%s/abdata/chara/oo_base.unity3d",root);
    bool ok=p && SDL_GetPathInfo(p,&info) && info.type==SDL_PATHTYPE_FILE;
    SDL_free(p);p=NULL;
    SDL_asprintf(&p,"%s/abdata/list/characustom",root);
    ok=ok && p && SDL_GetPathInfo(p,&info) && info.type==SDL_PATHTYPE_DIRECTORY;
    SDL_free(p);
    return ok;
}
static void request_free(Request *q) {
    SDL_free(q->root);SDL_free(q->card);SDL_free(q->outfit);
    *q=(Request){0};
}
void candidate_free(Candidate *c) {
    if(!c)return;
    actor_free(&c->actor);
    for(int i=0;i<NATIVE_CLIPS;i++)clip_free(c->clips+i);
    request_free(&c->source);free(c);
}
static int SDLCALL load(void *data) {
    Loader *l=data;
    Candidate *c=l->result;
    Request q=c->source;
    Card card={0},costume={0};
    Catalog db={0};
    Source file=source_open(q.card),other={0};
    CardType type=card_read(&card,file.bytes);
    c->error=type==CLOTHES?"请先打开角色卡，再拖入服装卡":card_error(type);
    if(type!=CHARACTER)goto done;
    if(q.slot<0)c->source.slot=card.initial;
    c->error="暂不支持此骨架";
    if(integer(member(card.parameter,"sex"),-1)!=1)goto done;
    if(q.outfit){
        other=source_open(q.outfit);
        c->error="服装卡格式不支持";
        if(card_read(&costume,other.bytes)!=CLOTHES)goto done;
    }
    c->error="无法读取原版资源列表，请重新选择 KKS 文件夹";
    if(q.serial!=SDL_GetAtomicInt(&l->serial) || !catalog_load(&db,q.root))goto done;
    // Stock cards can commit immediately, even during a cold library scan.
    while((card.resolver.count || costume.resolver.count) && SDL_GetAtomicInt(&l->indexing)){
        if(q.serial!=SDL_GetAtomicInt(&l->serial))goto done;
        SDL_Delay(8);
    }
    c->error="装扮编号无效";
    if(q.serial!=SDL_GetAtomicInt(&l->serial) ||
       !assemble_job(&c->actor,q.root,&db,&card,c->source.slot,q.outfit?&costume:NULL,q.wear,&l->serial,q.serial)){
        switch(c->actor.failure){
        case BAD_RESOLVER:c->error="卡片的资源引用无法解析";break;
        case BAD_INDEX:c->error="无法读取 Mod 索引";break;
        case BAD_BODY:c->error="基础骨架或身体加载失败";break;
        case BAD_HEAD:c->error="头模加载失败，所有装扮共用此头模";break;
        default:break;
        }
        goto done;
    }
    load_stands(c->clips,&c->actor,q.root,&l->serial,q.serial);
    c->error=NULL;
done:
    // Assembly must have copied every byte needed by the actor and clips.
    // No borrowed card or catalog view can escape to the rendering thread.
    card_free(&card);card_free(&costume);
    source_close(&file);source_close(&other);
    catalog_free(&db);
    SDL_SetAtomicInt(&l->done,1);
    return 0;
}
static void start(Loader *l){
    if(!l->pending.card || l->result)return;
    Candidate *c=calloc(1,sizeof(Candidate));
    if(!c){request_free(&l->pending);return;}
    // Move the paths into the job. The next selection can now replace pending
    // without changing a path that the worker is using.
    c->source=l->pending;l->pending=(Request){0};
    l->result=c;
    SDL_SetAtomicInt(&l->done,0);
    l->thread=SDL_CreateThread(load,"card",l);
    if(!l->thread){c->error="无法创建加载线程";SDL_SetAtomicInt(&l->done,1);}
}
bool request(Loader *l,const char *root,const char *path,int slot,const char *outfit){
    return request_wear(l,root,path,slot,outfit,(Wear){0});
}
bool request_wear(Loader *l,const char *root,const char *path,int slot,const char *outfit,Wear wear){
    if(!root || !path)return false;
    Request q={SDL_strdup(root),SDL_strdup(path),outfit?SDL_strdup(outfit):NULL,slot,0,wear};
    if(!q.root || !q.card || (outfit && !q.outfit)){request_free(&q);return false;}
    // Increment only after the new paths are safe. A failed allocation must
    // leave the previous selection valid. Older jobs may finish out of order
    // with respect to user input, so poll_result checks the serial again.
    q.serial=SDL_AddAtomicInt(&l->serial,1)+1;
    request_free(&l->pending);
    l->pending=q;
    start(l);
    return l->result!=NULL;
}
bool busy(Loader *l){return l->result || l->pending.card;}
Candidate *poll_result(Loader *l){
    finish_index(l,false);
    if(!l->result || !SDL_GetAtomicInt(&l->done))return NULL;
    if(l->thread)SDL_WaitThread(l->thread,NULL);
    l->thread=NULL;
    Candidate *c=l->result;
    l->result=NULL;
    if(c->source.serial!=SDL_GetAtomicInt(&l->serial)){candidate_free(c);c=NULL;}
    start(l);
    return c;
}
void loader_cancel(Loader *l,bool wait){
    SDL_AddAtomicInt(&l->serial,1);
    request_free(&l->pending);
    if(wait)finish_index(l,true);
    if(wait && l->result){
        if(l->thread)SDL_WaitThread(l->thread,NULL);
        l->thread=NULL;candidate_free(l->result);l->result=NULL;
    }
}
