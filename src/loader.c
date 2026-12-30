#include "loader.h"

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
    for(int i=0;i<3;i++)clip_free(c->clips+i);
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
    if(l->result->source.slot<0)c->source.slot=card.initial;
    c->error="暂不支持此骨架";
    if(integer(member(card.parameter,"sex"),-1)!=1)goto done;
    c->error="此卡声明了外部部件，无法安全匹配当前资源";
    if(card.resolver.count)goto done;
    if(q.outfit){
        other=source_open(q.outfit);
        c->error="服装卡格式不支持";
        if(card_read(&costume,other.bytes)!=CLOTHES)goto done;
    }
    c->error="无法读取原版资源列表，请重新选择 KKS 文件夹";
    if(q.serial!=SDL_GetAtomicInt(&l->serial) || !catalog_load(&db,q.root))goto done;
    c->error="头模或外衣不完整，未切换角色或装扮";
    if(q.serial!=SDL_GetAtomicInt(&l->serial) ||
       !assemble(&c->actor,q.root,&db,&card,c->source.slot,costume.slots))goto done;
    const char *names[]={"Stand_01_00","ks_f_tachi_00","f_tachi_00_00"};
    for(int i=0;i<3;i++){
        if(q.serial!=SDL_GetAtomicInt(&l->serial))goto done;
        clip_load(c->clips+i,&c->actor,q.root,i?"action/animator/00.unity3d":"custom/custompose.unity3d",names[i]);
    }
    c->error=NULL;
done:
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
    c->source=l->pending;l->pending=(Request){0};
    l->result=c;
    SDL_SetAtomicInt(&l->done,0);
    l->thread=SDL_CreateThread(load,"card",l);
    if(!l->thread){c->error="无法创建加载线程";SDL_SetAtomicInt(&l->done,1);}
}
bool request(Loader *l,const char *root,const char *path,int slot,const char *outfit){
    if(!root || !path)return false;
    Request q={SDL_strdup(root),SDL_strdup(path),outfit?SDL_strdup(outfit):NULL,slot};
    if(!q.root || !q.card || (outfit && !q.outfit)){request_free(&q);return false;}
    q.serial=SDL_AddAtomicInt(&l->serial,1)+1;
    request_free(&l->pending);
    l->pending=q;
    start(l);
    return l->result!=NULL;
}
bool busy(Loader *l){return l->result || l->pending.card;}
Candidate *poll_result(Loader *l){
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
    if(wait && l->result){
        if(l->thread)SDL_WaitThread(l->thread,NULL);
        l->thread=NULL;candidate_free(l->result);l->result=NULL;
    }
}
