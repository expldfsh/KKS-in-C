#include "loader.h"
#include "motion.h"
#include "render.h"
#include "menu.h"
#include "language.h"
#include <SDL3/SDL_main.h>
#include <windows.h>

typedef struct {
    SDL_Window *window;
    Render render;
    Menu menu;
    Loader loader;
    Candidate *active;
    Wear requested_wear;
    int wear_serial;
    char *failed_card,*failed_outfit;
    int failed_slot,failed_count;
    char failure[896];
    Motion motion;
    Camera camera;
    char *root,*waiting,*settings;
    int w,h;
    bool orbit,right_down,pan,quit,keep;
    float press_x,press_y;
    V3 press_target;
    int resume_page,resume_scroll;
    char message[384];
    Bytes preview;
    Gallery gallery;
} Viewer;

#define UI(v,zh,en) ((v)->render.english?(en):(zh))
static void refresh_menu(Viewer *v);
static void status(Viewer *v,const char *text){
    text=localized(v->render.english,text);
    SDL_strlcpy(v->message,text,sizeof(v->message));
    SDL_SetWindowTitle(v->window,v->active && !v->gallery.dir?v->message:"");
    if(!v->active && !v->gallery.dir)welcome(&v->render,v->root!=NULL,text,v->preview);
}
static void hint(Viewer *v){
    if(!v->active)status(v,"");
    else {
        Actor *a=&v->active->actor;
        char s[256];
        snprintf(s,sizeof(s),UI(v,"装扮 %d / %d   ·   %s   ·   %s","Outfit %d / %d   ·   %s   ·   %s"),
            a->slot+1,a->slots,
            v->motion.current==DEFAULT_POSE?UI(v,"默认姿势","Default pose"):
            UI(v,"站姿","Standing pose"),
            a->legacy?UI(v,"旧卡兼容预览","Legacy card"):a->wear.off==ALL_LAYERS?UI(v,"全脱","Undressed"):
            a->partial?UI(v,"半穿","Half dressed"):a->wear.off?UI(v,"自选穿着","Custom clothing"):
            v->active->source.outfit?UI(v,"临时试穿","Try-on"):UI(v,"原装","As saved"));
        status(v,s);
    }
}
static void enqueue(Viewer *v,const char *card,int slot,const char *outfit){
    if(!v->root){
        char *copy=SDL_strdup(card);
        SDL_free(v->waiting);v->waiting=copy;
        status(v,UI(v,"请先选择 KKS 文件夹","Choose the KKS folder first"));return;
    }
    if(request(&v->loader,v->root,card,slot,outfit))status(v,SDL_GetAtomicInt(&v->loader.indexing)?
        UI(v,"正在建立索引…","Indexing…"):UI(v,"正在加载…","Loading…"));
    else status(v,UI(v,"无法开始加载","Could not start loading"));
}
static char *preference(Viewer *v,const char *key,const char *save){
    if(!v->settings)return NULL;
    char *path=NULL,*out=NULL;
    SDL_asprintf(&path,"%s.%s",v->settings,key);
    if(!path)return NULL;
    if(save){
        char *temp=NULL;
        SDL_asprintf(&temp,"%s.tmp",path);
        if(temp && SDL_SaveFile(temp,save,strlen(save)))SDL_RenamePath(temp,path);
        SDL_free(temp);
    }else{
        SDL_PathInfo info;
        if(SDL_GetPathInfo(path,&info) && info.size>0 && info.size<131072)
            out=SDL_LoadFile(path,NULL);
    }
    SDL_free(path);
    return out;
}
static char *recent_selection(Viewer *v,bool outfit,const char *save){
    return preference(v,outfit?"outfit":"recent",save);
}
static void switch_language(Viewer *v){
    v->render.english=!v->render.english;
    preference(v,"language",UI(v,"zh","en"));
    if(v->gallery.dir)gallery_show(&v->render,&v->gallery);
    else hint(v);
}
static void restore_language(Viewer *v){
    char *language=preference(v,"language",NULL);
    v->render.english=language && !strcmp(language,"en");
    SDL_free(language);
    hint(v);
}
static void clear_failure(Viewer *v){
    SDL_free(v->failed_card);SDL_free(v->failed_outfit);
    v->failed_card=v->failed_outfit=NULL;v->failure[0]=0;v->failed_count=0;
}
static void select_root(Viewer *v,const char *path,bool save){
    if(!valid_root(path)){status(v,UI(v,"请选择含 abdata 的 KKS 文件夹","Select a KKS folder containing abdata"));return;}
    loader_cancel(&v->loader,false);
    clear_failure(v);
    SDL_free(v->root);v->root=SDL_strdup(path);
    if(v->root)prepare_index(&v->loader,v->root);
    hint(v);
    if(save && v->settings && v->root){
        char *tmp=NULL;
        SDL_asprintf(&tmp,"%s.tmp",v->settings);
        if(!tmp || !SDL_SaveFile(tmp,v->root,strlen(v->root)) || !SDL_RenamePath(tmp,v->settings))
            status(v,UI(v,"文件夹已选定，未能保存偏好。可继续拖入角色卡","Folder selected. Settings could not be saved"));
        SDL_free(tmp);
    }
    refresh_menu(v);
    if(v->waiting && v->root){
        enqueue(v,v->waiting,-1,NULL);
        SDL_free(v->waiting);v->waiting=NULL;
    }
}
// Both file pickers and drag-and-drop arrive here. Only inspect the envelope
// on the UI thread. Copy any preview before closing the mapped file, then
// queue a path so the worker can open its own view of the card.
static void open_png(Viewer *v,const char *path,bool require_outfit){
    SDL_PathInfo info;
    if(!require_outfit && SDL_GetPathInfo(path,&info) && info.type==SDL_PATHTYPE_DIRECTORY){select_root(v,path,true);return;}
    size_t n=strlen(path);
    if(n<4 || SDL_strcasecmp(path+n-4,".png"))return;
    {
        Source src=source_open(path);
        Bytes png;
        CardType type=card_peek(src.bytes,&png);
        // A coordinate folder may contain character cards too. A failed
        // try-on must not replace the wearer or cancel a pending character.
        if(type==CLOTHES || require_outfit){
            source_close(&src);
            if(type!=CLOTHES)status(v,"服装卡格式不支持");
            else if(!v->active)status(v,"请先打开角色卡，再拖入服装卡");
            else enqueue(v,v->active->source.card,v->active->actor.slot,path);
            return;
        }
        free((void*)v->preview.p);
        v->preview=(Bytes){0};
        if(!v->active && png.n && png.n<=12u<<20 && (type==CHARACTER || type==LEGACY)){
            uint8_t *data=malloc(png.n);
            if(data){memcpy(data,png.p,png.n);v->preview=(Bytes){data,png.n};}
        }
        source_close(&src);
        if(type!=CHARACTER && type!=LEGACY){
            loader_cancel(&v->loader,false);
            SDL_free(v->waiting);v->waiting=NULL;
            status(v,card_error(type));
            return;
        }
    }
    enqueue(v,path,-1,NULL);
}
// Commit point for a card or clothing change. Until render_model succeeds,
// the old CPU actor and the GPU resources on screen must remain a pair.
static void swap(Viewer *v){
    Candidate *c=poll_result(&v->loader);
    if(!c)return;
    clear_failure(v);
    if(c->error || !render_model(&v->render,&c->actor)){
        const char *reason=c->error?c->error:"图形资源上传失败，保留原角色";
        v->failed_card=SDL_strdup(c->source.card);
        if(c->source.outfit)v->failed_outfit=SDL_strdup(c->source.outfit);
        v->failed_slot=c->source.slot;
        if(!c->source.outfit && c->actor.failure!=BAD_HEAD && c->actor.failure!=BAD_BODY && c->actor.failure!=BAD_INDEX)
            v->failed_count=c->actor.slots;
        snprintf(v->failure,sizeof(v->failure),"%s%s",reason,c->actor.report);
        status(v,reason);
        candidate_free(c);refresh_menu(v);return;
    }
    // A reload of the same card can replace every joint and surface. Retain
    // the pose choice, but rebind it to the new actor before drawing frame zero.
    bool same=v->active && !strcmp(c->source.card,v->active->source.card) &&
        !strcmp(c->source.root,v->active->source.root);
    if(!same){
        v->motion=motion_start(&c->actor);
        v->motion.lids.seed=SDL_rand_bits();
    }else motion_bind(&v->motion,&c->actor);
    if(same && c->source.slot==v->active->source.slot){
        const Request *last=&v->active->source;
        bool same_outfit=(!last->outfit && !c->source.outfit) ||
            (last->outfit && c->source.outfit && !strcmp(last->outfit,c->source.outfit));
        if(!same_outfit || last->wear.half!=c->source.wear.half || last->wear.off!=c->source.wear.off){
            int hidden=-1;
            for(int i=0;i<v->active->actor.ns;i++){
                const Surface *s=&v->active->actor.surfaces[i];
                if(s->kind!=ACCESSORY || !s->hidden || s->accessory==hidden)continue;
                if(!same_outfit && s->accessory>=ACCESSORY_SLOTS)continue;
                hidden=s->accessory;
                toggle_accessory(&c->actor,hidden);
            }
        }
    }
    play(&c->actor,&v->motion,c->clips,0);
    if(!same && !v->keep)camera_fit(&v->camera,&c->actor,v->w,v->h);
    if(!same)recent_selection(v,false,c->source.card);
    if(c->source.outfit)recent_selection(v,true,c->source.outfit);
    candidate_free(v->active);
    v->active=c;
    if(v->render.panel)render_panel(&v->render,(Image){0});
    free((void*)v->preview.p);v->preview=(Bytes){0};
    hint(v);
    refresh_menu(v);
}
// A dialog callback can run off the UI thread. The event owns a copy
// because the dialog's file list expires when the callback returns.
static void SDLCALL chosen(void *which,const char *const *files,int filter){
    if(!files || !files[0])return;
    SDL_Event e={.type=SDL_EVENT_USER};
    e.user.code=(int)(intptr_t)which;
    e.user.data1=SDL_strdup(files[0]);
    if(!SDL_PushEvent(&e))SDL_free(e.user.data1);
}
enum { PICK_ROOT=1,PICK_OUTFIT };
static void browse(Viewer *v,bool folder,bool outfit){
    if(folder || !v->root){SDL_ShowOpenFolderDialog(chosen,(void*)PICK_ROOT,v->window,v->root,false);return;}
    static const SDL_DialogFileFilter filters[]={{"PNG","png"}};
    char *dir=NULL;
    SDL_asprintf(&dir,"%s/UserData/%s",v->root,outfit?"coordinate":"chara");
    SDL_ShowOpenFileDialog(chosen,outfit?(void*)PICK_OUTFIT:NULL,v->window,filters,1,dir,false);
    SDL_free(dir);
}
static void dress(Viewer *v,int slot){
    if(v->active && slot>=0 && slot<v->active->actor.slots)
        enqueue(v,v->active->source.card,slot,NULL);
}
static void release_input(Viewer *v){
    v->orbit=v->right_down=v->pan=false;
    menu_release(&v->menu);
    SDL_CaptureMouse(false);
}
// Measure from the original press in SDL window coordinates. Even a drag
// that returns to the starting pixel must not become a menu click.
static void pan_to(Viewer *v,float x,float y){
    float dx=x-v->press_x,dy=y-v->press_y;
    if(!v->pan && dx*dx+dy*dy<=16)return;
    v->pan=true;
    Camera *c=&v->camera;
    if(v->active && !v->gallery.dir && v->h>0)
        c->target=sub(v->press_target,camera_plane(*c,dx,dy,c->distance,v->w,v->h));
}
static void close_gallery(Viewer *v){
    SDL_StopTextInput(v->window);
    gallery_free(&v->gallery);
    render_panel(&v->render,(Image){0});
    v->render.gallery=false;
    hint(v);
}
static void open_gallery(Viewer *v,bool outfit,bool defaults){
    if(!v->root){browse(v,true,false);return;}
    if(outfit && !v->active){status(v,UI(v,"请先打开角色卡，再选择服装","Open a character before choosing an outfit"));return;}
    release_input(v);
    loader_cancel(&v->loader,false);
    char *dir=NULL;
    SDL_asprintf(&dir,"%s\\%s\\%s",v->root,defaults?"DefaultData":"UserData",outfit?"coordinate":"chara");
    const char *current=v->active?(outfit?v->active->source.outfit:v->active->source.card):NULL;
    char *last=current?NULL:recent_selection(v,outfit,NULL);
    // Preferences reorder enumerated results only. Never load arbitrary files from them.
    bool ok=dir && gallery_scan(&v->gallery,dir,outfit,defaults,current?current:last);
    SDL_free(dir);
    if(!ok){
        SDL_free(last);
        // A clean installation may not have a user coordinate directory yet.
        if(outfit && !defaults && !v->gallery.dir){open_gallery(v,true,true);return;}
        status(v,UI(v,"目录读取失败，请检查文件夹","Cannot open this folder"));return;
    }
    Gallery *g=&v->gallery;
    // Start at the supported character directory when present. The parent
    // button still exposes every sibling, including custom folders.
    if(!outfit)for(int i=0;i<g->folders;i++){
        const char *last_sep=strrchr(g->paths[i],'\\');
        if(last_sep && !SDL_strcasecmp(last_sep+1,"female")){
            g->page=i/PAGE_SIZE;
            if(gallery_enter(g,i%PAGE_SIZE))gallery_prioritize(g,current?current:last);
            break;
        }
    }
    SDL_free(last);
    SDL_StartTextInput(v->window);
    gallery_show(&v->render,&v->gallery);
    status(v,"");
}
static void gallery_select(Viewer *v,int cell){
    const char *path=gallery_path(&v->gallery,cell);
    if(!path)return;
    if(gallery_folder(&v->gallery,cell)){
        if(gallery_enter(&v->gallery,cell))gallery_show(&v->render,&v->gallery);
        return;
    }
    char *file=SDL_strdup(path);
    bool outfit=v->gallery.outfit;
    if(file){close_gallery(v);open_png(v,file,outfit);SDL_free(file);}
}
static bool gallery_event(Viewer *v,SDL_Event *e){
    Gallery *g=&v->gallery;
    int delta=0;
    char filter[sizeof(g->filter)];
    SDL_strlcpy(filter,g->filter,sizeof(filter));
    switch(e->type){
    case SDL_EVENT_DROP_FILE:case SDL_EVENT_USER:close_gallery(v);return false;
    case SDL_EVENT_MOUSE_WHEEL:delta=e->wheel.y>0?-1:e->wheel.y<0?1:0;break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if(e->button.button==SDL_BUTTON_LEFT){
            int w,h;SDL_GetWindowSizeInPixels(v->window,&w,&h);
            float scale=panel_scale(true,w,h);
            if(scale>0 && v->w>0 && v->h>0){
                int x=(int)(560+(e->button.x/v->w-.5f)*w/scale);
                int y=(int)(410+(e->button.y/v->h-.5f)*h/scale);
                if(y>=22 && y<80 && x>=918 && x<1080)close_gallery(v);
                else if(y>=22 && y<80 && x>=38 && x<198){
                    if(gallery_up(g))gallery_show(&v->render,g);
                }else if(y>=723 && y<781){
                    if(x>=38 && x<220)open_gallery(v,g->outfit,!g->defaults);
                    else if(x>=238 && x<378){if(gallery_refresh(g))gallery_show(&v->render,g);}
                    else if((x>=730 && x<896) || (x>=914 && x<1080)){
                        gallery_page(g,x<900?-1:1);gallery_show(&v->render,g);
                    }
                }else gallery_select(v,gallery_hit(x,y));
            }
        }
        return true;
    case SDL_EVENT_MOUSE_BUTTON_UP:case SDL_EVENT_MOUSE_MOTION:return true;
    case SDL_EVENT_TEXT_INPUT:
        if(e->text.text && strlen(e->text.text)+strlen(filter)<sizeof(filter))
            SDL_strlcat(filter,e->text.text,sizeof(filter));
        break;
    case SDL_EVENT_KEY_DOWN:
        switch(e->key.key){
        case SDLK_ESCAPE:close_gallery(v);return true;
        case SDLK_RETURN:gallery_select(v,0);return true;
        case SDLK_LEFT:case SDLK_PAGEUP:delta=-1;break;
        case SDLK_RIGHT:case SDLK_PAGEDOWN:delta=1;break;
        case SDLK_F5:if(gallery_refresh(g))gallery_show(&v->render,g);return true;
        case SDLK_TAB:open_gallery(v,g->outfit,!g->defaults);return true;
        case SDLK_BACKSPACE:{
            size_t n=strlen(filter);
            if(!n && gallery_up(g)){gallery_show(&v->render,g);return true;}
            if(n){do{n--;}while(n && (filter[n]&192)==128);filter[n]=0;}
            break;
        }
        default:return true;
        }
        break;
    default:return false;
    }
    int page=g->page;
    bool changed=strcmp(filter,g->filter)!=0;
    if(changed)gallery_filter(g,filter);
    if(delta)gallery_page(g,delta);
    if(changed || page!=g->page)gallery_show(&v->render,g);
    return true;
}
enum { FOLDER=1,OPEN_CARD,OPEN_OUTFIT,UNDO,BLINK,PHYSICS,RESET_CAMERA,
    KEEP,STRETCH_VIEW,REPORT,RETRY,QUIT_APP,CARDS,OUTFITS,FAILED,RELOAD,
    RESET_LIGHT,LANGUAGE,WEAR_FULL,WEAR_HALF,WEAR_OFF,WEAR_LAYER,EYE_MODE=WEAR_LAYER+LAYER_COUNT,
    CLIP=EYE_MODE+EYES_COUNT,SLOT=CLIP+STAND_COUNT+1,FAILED_SLOT=SLOT+1100,ITEM=FAILED_SLOT+1100 };
enum { HOME=-20,LOOKS,WEAR_PAGE,PROPS,MOTIONS,STANDS,EYE_POSES,CAMERA,BACKGROUND,OTHER_SLOTS };
// The menu stays open during assembly. Compose consecutive clicks on
// the latest request, discarding it on cancellation or a different load.
static bool changing_wear(Viewer *v){
    return busy(&v->loader) && v->wear_serial==SDL_GetAtomicInt(&v->loader.serial);
}
static void show_page(Viewer *v,int page){
    Menu *p=&v->menu;
    Motion *m=&v->motion;
    Actor *a=v->active?&v->active->actor:NULL;
    bool en=v->render.english;
    if(page==OTHER_SLOTS && (!v->failed_card || v->failed_count<2))page=HOME;
    if(!a && page!=HOME && page!=OTHER_SLOTS)page=HOME;
    #define PAGE(parent,zh,eng) menu_page(p,page,parent,en?L##eng:L##zh)
    #define LINK(cmd,zh,eng) menu_add(p,cmd,en?L##eng:L##zh,false,true)
    #define ROW(cmd,zh,eng,check) menu_add(p,cmd,en?L##eng:L##zh,check,false)
    switch(page){
    case HOME:
        PAGE(0,"菜单","Menu");
        if(v->root)ROW(CARDS,"角色库","Library",false);
        if(v->root)ROW(OPEN_CARD,"打开角色卡…","Open card…",false);
        if(v->failed_card){
            ROW(FAILED,"加载详情","Load details",false);
            ROW(RELOAD,"重试","Retry",false);
            if(v->failed_count>1)LINK(OTHER_SLOTS,"尝试其他装扮","Try another outfit");
        }
        if(a){
            LINK(LOOKS,"角色装扮","Outfits");
            LINK(MOTIONS,"动作与表情","Motion & expressions");
            ROW(PHYSICS,"头发与衣摆物理","Hair & cloth physics",m->physics);
            LINK(CAMERA,"镜头与灯光","Camera & light");
            ROW(REPORT,"部件信息","Part details",false);
            ROW(RETRY,"刷新角色","Reload character",false);
        }
        ROW(FOLDER,"选择 KKS 文件夹…","Choose KKS folder…",false);
        ROW(LANGUAGE,"English","中文",false);
        ROW(QUIT_APP,"退出","Quit",false);
        break;
    case OTHER_SLOTS:case LOOKS:{
        bool retry=page==OTHER_SLOTS;
        if(retry)PAGE(HOME,"尝试其他装扮","Try another outfit");
        else PAGE(HOME,"角色装扮","Outfits");
        int count=retry?v->failed_count:a->slots;
        for(int i=0;i<count;i++){
            bool current=!retry && a->slot==i && !v->active->source.outfit;
            wchar_t s[48];swprintf(s,48,en?L"Outfit %d":L"装扮 %d",i+1);
            menu_add(p,(retry?FAILED_SLOT:SLOT)+i,s,current,false);
        }
        if(retry)break;
        LINK(WEAR_PAGE,"穿着状态","Clothing state");
        ROW(OUTFITS,"服装库","Outfit library",false);
        ROW(OPEN_OUTFIT,"试穿服装卡…","Try outfit card…",false);
        if(v->active->source.outfit)ROW(UNDO,"恢复原装","Restore outfit",false);
        for(int i=0;i<a->ns;i++)if(a->surfaces[i].kind==ACCESSORY){
            LINK(PROPS,"饰品","Accessories");break;
        }
        break;
    }
    case WEAR_PAGE:{
        PAGE(LOOKS,"穿着状态","Clothing state");
        bool pending=changing_wear(v);
        Wear w=pending?v->requested_wear:a->wear;
        ROW(WEAR_FULL,"全穿","Fully dressed",!w.half && !w.off);
        ROW(WEAR_HALF,"半穿","Half dressed",w.half==ALL_LAYERS);
        ROW(WEAR_OFF,"全脱","Remove all clothing",w.off==ALL_LAYERS);
        static const wchar_t *names[][2]={
            {L"上装",L"Top"},{L"下装",L"Bottom"},{L"内衣",L"Inner top"},{L"内裤",L"Inner bottom"},
            {L"手套",L"Gloves"},{L"连裤袜",L"Tights"},{L"袜子",L"Socks"},{NULL,NULL},{L"鞋",L"Shoes"}
        };
        for(int i=0;i<LAYER_COUNT;i++){
            unsigned bit=1u<<i;
            if(!((a->configured|a->garments)&bit))continue;
            unsigned changed=(w.off^a->wear.off)|(w.half^a->wear.half);
            const wchar_t *state=pending && (changed&bit)?L"…":
                w.off&bit?(en?L"Off":L"脱下"):
                a->partial&bit?(en?L"Half":L"半穿"):
                a->garments&bit?(en?L"On":L"穿上"):(en?L"Auto":L"自动");
            wchar_t label[48];swprintf(label,48,L"%ls   ·   %ls",names[i][en],state);
            menu_add(p,WEAR_LAYER+i,label,false,false);
        }
        break;
    }
    case PROPS:{
        PAGE(LOOKS,"饰品","Accessories");
        int last=-1;
        for(int i=0;i<a->ns;i++){
            Surface *s=a->surfaces+i;
            if(s->kind!=ACCESSORY || s->accessory==last)continue;
            wchar_t name[72];
            last=s->accessory;
            if(last>=ACCESSORY_SLOTS)
                swprintf(name,72,en?L"Outfit item %d  ·  %d":L"服装饰品 %d  ·  %d",last-ACCESSORY_SLOTS+1,s->category);
            else swprintf(name,72,en?L"Accessory %d  ·  %d":L"饰品 %d  ·  %d",last+1,s->category);
            menu_add(p,ITEM+last,name,!s->hidden,false);
        }
        break;
    }
    case MOTIONS:{
        PAGE(HOME,"动作与表情","Motion & expressions");
        ROW(CLIP+DEFAULT_POSE,"默认姿势","Default pose",m->current==DEFAULT_POSE);
        LINK(STANDS,"基本姿势","Basic poses");
        ROW(BLINK,"自动眨眼","Auto blink",m->blink && m->eyes==EYES_MOTION);
        LINK(EYE_POSES,"眼部表情","Eye expressions");
        break;
    }
    case EYE_POSES:{
        PAGE(MOTIONS,"眼部表情","Eye expressions");
        const wchar_t *zh[]={L"自然",L"半闭眼",L"闭眼",L"闭左眼",L"闭右眼"};
        const wchar_t *eng[]={L"Natural",L"Half closed",L"Closed",L"Close left eye",L"Close right eye"};
        for(int i=0;i<EYES_COUNT;i++)menu_add(p,EYE_MODE+i,en?eng[i]:zh[i],m->eyes==i,false);
        break;
    }
    case STANDS:{
        PAGE(MOTIONS,"基本姿势","Basic poses");
        for(int n=0;n<STAND_COUNT;n++){
            int i=n;
            const Clip *c=v->active->clips+i;
            if(!c->tracks)continue;
            wchar_t name[64];
            swprintf(name,64,en?L"Stand %02d     %.1f s":L"站姿 %02d     %.1f 秒",n,c->duration);
            menu_add(p,CLIP+i,name,m->current==i,false);
        }
        break;
    }
    case CAMERA:
        PAGE(HOME,"镜头与灯光","Camera & light");
        ROW(RESET_CAMERA,"恢复默认相机位置","Reset camera position",false);
        ROW(KEEP,"切换角色保留镜头","Keep camera on switch",v->keep);
        ROW(STRETCH_VIEW,"拉伸画面","Stretch on resize",v->camera.stretch_aspect>0);
        menu_slider(p,en?L"FOV":L"视场角",&v->camera.fov,12,70,1,L"°");
        menu_slider(p,en?L"Light":L"亮度",&v->camera.light,.5f,1.6f,100,L"%");
        ROW(RESET_LIGHT,"恢复默认亮度","Reset brightness",false);
        LINK(BACKGROUND,"背景颜色","Background color");
        break;
    case BACKGROUND:
        PAGE(CAMERA,"背景颜色","Background");
        menu_color(p,&v->camera.background);
        break;
    }
    #undef PAGE
    #undef LINK
    #undef ROW
    if(!p->count && !p->color && p->parent){show_page(v,p->parent);return;}
    menu_draw(p,&v->render,v->w,v->h);
}
static void refresh_menu(Viewer *v){
    // These two pages hold stable camera pointers. Async model completion
    // must not release a slider or color picker while the button is down.
    if(menu_dragging(&v->menu) && (v->menu.page==CAMERA || v->menu.page==BACKGROUND))return;
    if(v->menu.page)show_page(v,v->menu.page);
}
static void toggle_menu(Viewer *v,float x,float y){
    Menu *m=&v->menu;
    if(m->page){
        v->resume_page=m->page;v->resume_scroll=m->scroll;
        menu_close(m,&v->render);
    }else{
        m->anchor_x=(int)x;m->anchor_y=(int)y;
        m->page=v->resume_page;m->scroll=v->resume_scroll;m->hover=-1;
        show_page(v,m->page?m->page:HOME);
    }
}
static void change_wear(Viewer *v,int id){
    Request *q=&v->active->source;
    Wear w=changing_wear(v)?v->requested_wear:q->wear;
    if(id==WEAR_FULL)w=(Wear){0};
    else if(id==WEAR_HALF)w=(Wear){ALL_LAYERS,0};
    else if(id==WEAR_OFF)w=(Wear){0,ALL_LAYERS};
    else if(id!=RETRY){
        int i=id-WEAR_LAYER;
        unsigned bit=1u<<i;
        if(w.off&bit)w.off&=~bit;
        else if((v->active->actor.has_half&bit) && !(w.half&bit))w.half|=bit;
        else{w.half&=~bit;w.off|=bit;}
    }
    if(request_wear(&v->loader,q->root,q->card,q->slot,q->outfit,w)){
        v->requested_wear=w;
        v->wear_serial=SDL_GetAtomicInt(&v->loader.serial);
        status(v,UI(v,"正在加载…","Loading…"));
    }else status(v,UI(v,"无法开始加载","Could not start loading"));
}
static void command(Viewer *v,int id){
    Motion *m=&v->motion;
    Camera *c=&v->camera;
    if(id==LANGUAGE)switch_language(v);
    else if(id>=WEAR_FULL && id<EYE_MODE)change_wear(v,id);
    else if(id>=ITEM)toggle_accessory(&v->active->actor,id-ITEM);
    else if(id>=FAILED_SLOT)enqueue(v,v->failed_card,id-FAILED_SLOT,NULL);
    else if(id>=SLOT)dress(v,id-SLOT);
    else if(id>=CLIP){choose_clip(m,id-CLIP);hint(v);}
    else if(id>=EYE_MODE)m->eyes=id-EYE_MODE;
    else switch(id){
    case CARDS:case OUTFITS:open_gallery(v,id==OUTFITS,false);break;
    case FOLDER:case OPEN_CARD:case OPEN_OUTFIT:browse(v,id==FOLDER,id==OPEN_OUTFIT);break;
    case FAILED:{
        char details[1536];
        local_details(v->render.english,v->failure,details,sizeof(details));
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING,UI(v,"上次加载失败","Load details"),details,v->window);break;
    }
    case RELOAD:enqueue(v,v->failed_card,v->failed_slot,v->failed_outfit);break;
    case RETRY:change_wear(v,RETRY);break;
    case UNDO:enqueue(v,v->active->source.card,v->active->actor.slot,NULL);break;
    case BLINK:m->blink=m->eyes!=EYES_MOTION || !m->blink;m->eyes=EYES_MOTION;break;
    case PHYSICS:reset_dynamics(&v->active->actor);m->step=0;m->physics=!m->physics;break;
    case RESET_CAMERA:camera_fit(c,&v->active->actor,v->w,v->h);break;
    case KEEP:v->keep=!v->keep;break;
    case STRETCH_VIEW:
        if(c->stretch_aspect>0)c->stretch_aspect=0;
        else if(v->w>0 && v->h>0)c->stretch_aspect=(float)v->w/v->h;
        break;
    case RESET_LIGHT:c->light=1;break;
    case REPORT:{
        Actor *a=&v->active->actor;
        char info[2048],details[1024];
        local_details(v->render.english,a->report,details,sizeof(details));
        const char *format=UI(v,
            "装扮 %d / %d，网格 %d，节点 %d\n"
            "Mod 部件 %d，独立图 %d，跨包图 %d，重复 GUID %d\n"
            "体型映射 %d，ABMX %d，忽略 %d\n"
            "材质编辑 %d，皮肤叠图 %d，身体遮罩 %d，服装贴图 %d\n"
            "动态链 %d，动态骨骼编辑 %d，缩小纹理 %d\n"
            "缺失或不支持 %d%s",
            "Outfit %d / %d, meshes %d, joints %d\n"
            "Mod parts %d, standalone maps %d, external maps %d, duplicate GUIDs %d\n"
            "Shape rows %d, ABMX %d, skipped %d\n"
            "Material edits %d, skin layers %d, body masks %d, clothing maps %d\n"
            "Spring chains %d, dynamic edits %d, reduced textures %d\n"
            "Missing or unsupported %d%s");
        snprintf(info,sizeof(info),format,a->slot+1,a->slots,a->ns,a->nb,a->custom,a->loose,a->cross_maps,
            a->conflicts,a->shape_rows,a->modifiers,a->ignored,a->edited,a->overlays,a->body_masks,
            a->cloth_maps,a->spring_roots,a->spring_edits,a->reduced,a->missing,details);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION,UI(v,"部件信息","Part details"),info,v->window);
        break;
    }
    case QUIT_APP:v->quit=true;break;
    }
}
static void event(Viewer *v,SDL_Event *e){
    Menu *p=&v->menu;
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button==SDL_BUTTON_RIGHT){
        release_input(v);
        v->press_x=e->button.x;v->press_y=e->button.y;
        v->press_target=v->camera.target;v->right_down=true;
        SDL_CaptureMouse(true);
        return;
    }
    if(e->type==SDL_EVENT_MOUSE_BUTTON_UP && e->button.button==SDL_BUTTON_RIGHT){
        if(!v->right_down)return;
        pan_to(v,e->button.x,e->button.y);
        bool click=!v->pan;
        release_input(v);
        if(click){
            if(v->gallery.dir)close_gallery(v);
            else toggle_menu(v,e->button.x,e->button.y);
        }
        return;
    }
    if(v->right_down){
        if(e->type==SDL_EVENT_MOUSE_MOTION){pan_to(v,e->motion.x,e->motion.y);return;}
        if(e->type==SDL_EVENT_MOUSE_WHEEL || e->type==SDL_EVENT_MOUSE_BUTTON_DOWN ||
           e->type==SDL_EVENT_MOUSE_BUTTON_UP)return;
    }
    if(v->gallery.dir && gallery_event(v,e))return;
    if(p->page && !v->orbit){
        bool down=e->type==SDL_EVENT_MOUSE_BUTTON_DOWN && menu_contains(p,e->button.x,e->button.y);
        bool wheel=e->type==SDL_EVENT_MOUSE_WHEEL && menu_contains(p,e->wheel.mouse_x,e->wheel.mouse_y);
        if(down || wheel || e->type==SDL_EVENT_MOUSE_BUTTON_UP || e->type==SDL_EVENT_MOUSE_MOTION ||
           e->type==SDL_EVENT_KEY_DOWN){
            int id=menu_input(p,e);
            if(id==MENU_BACK)show_page(v,p->parent);
            else if(id<=OTHER_SLOTS)show_page(v,id);
            else if(id>0){command(v,id);refresh_menu(v);}
            if(down && menu_dragging(p))SDL_CaptureMouse(true);
            if(e->type==SDL_EVENT_MOUSE_BUTTON_UP && e->button.button==SDL_BUTTON_LEFT)
                SDL_CaptureMouse(false);
            return;
        }
    }
    switch(e->type){
    case SDL_EVENT_QUIT:case SDL_EVENT_WINDOW_CLOSE_REQUESTED:v->quit=true;break;
    case SDL_EVENT_DROP_FILE:if(e->drop.data)open_png(v,e->drop.data,false);break;
    case SDL_EVENT_USER:
        if(e->user.data1){
            if(e->user.code==PICK_ROOT)select_root(v,e->user.data1,true);
            else open_png(v,e->user.data1,e->user.code==PICK_OUTFIT);
            SDL_free(e->user.data1);
        }
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:case SDL_EVENT_WINDOW_MINIMIZED:release_input(v);break;
    case SDL_EVENT_MOUSE_MOTION:
        if(v->orbit){
            v->camera.yaw+=e->motion.xrel*.008f;
            v->camera.pitch=clampf(v->camera.pitch+e->motion.yrel*.008f,-1.45f,1.45f);
        }else if(!e->motion.state && v->active && v->motion.physics && v->w>0 && v->h>0 &&
                 e->motion.which!=SDL_TOUCH_MOUSEID && !v->gallery.dir && !p->page){
            // Motion events carry logical window coordinates, even on HiDPI.
            Camera c=v->camera;
            V3 eye;
            view(c,v->w,v->h,&eye);
            V3 forward=unit(sub(c.target,eye));
            V3 to=add(forward,camera_plane(c,e->motion.x-v->w*.5f,e->motion.y-v->h*.5f,1,v->w,v->h));
            V3 delta=camera_plane(c,e->motion.xrel,e->motion.yrel,1,v->w,v->h);
            sweep_dynamics(&v->active->actor,eye,forward,sub(to,delta),to);
        }
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        v->camera.distance=clampf(v->camera.distance*expf(-e->wheel.y*.1f),.32f,12);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if(e->button.button!=SDL_BUTTON_LEFT)break;
        if(!v->active){
            int w,h;SDL_GetWindowSizeInPixels(v->window,&w,&h);
            float scale=panel_scale(false,w,h);
            if(scale<=0 || v->w<=0 || v->h<=0)break;
            int x=(int)(560+(e->button.x/v->w-.5f)*w/scale);
            int y=(int)(410+(e->button.y/v->h-.5f)*h/scale);
            switch(welcome_hit(v->root!=NULL,v->preview.p!=NULL,x,y)){
            case START_LANGUAGE:switch_language(v);refresh_menu(v);break;
            case START_FOLDER:browse(v,true,false);break;
            case START_CARD:browse(v,false,false);break;
            case START_LIBRARY:open_gallery(v,false,false);break;
            default:break;
            }
            break;
        }
        if(e->button.clicks==2)camera_fit(&v->camera,&v->active->actor,v->w,v->h);
        else v->orbit=true;
        SDL_CaptureMouse(true);
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if(e->button.button==SDL_BUTTON_LEFT)release_input(v);
        break;
    case SDL_EVENT_KEY_DOWN:
        // Start pages use buttons and drop targets. Escape still cancels
        // a pending load. Menu and library input are handled above.
        if(e->key.repeat || (!v->active && e->key.key!=SDLK_ESCAPE))break;
        if(e->key.key==SDLK_ESCAPE){
            loader_cancel(&v->loader,false);hint(v);
        }
        else if(e->key.key>=SDLK_1 && e->key.key<=SDLK_9)dress(v,e->key.key-SDLK_1);
        else if(e->key.key==SDLK_F2 || e->key.key==SDLK_F3)open_gallery(v,e->key.key==SDLK_F3,false);
        else if(e->key.key==SDLK_O)browse(v,false,false);
        else if(e->key.key==SDLK_R)browse(v,true,false);
        break;
    }
}
static bool frame(Viewer *v,float dt){
    SDL_GetWindowSize(v->window,&v->w,&v->h);
    SDL_Event e;
    while(SDL_PollEvent(&e))event(v,&e);
    if(!v->w || !v->h){SDL_Delay(20);return true;}
    swap(v);
    if(v->active)play(&v->active->actor,&v->motion,v->active->clips,dt);
    menu_draw(&v->menu,&v->render,v->w,v->h);
    return render_frame(&v->render,v->active?&v->active->actor:NULL,v->camera,NULL,0,0);
}
static void shutdown_viewer(Viewer *v){
    menu_close(&v->menu,&v->render);
    loader_cancel(&v->loader,true);
    gallery_free(&v->gallery);
    candidate_free(v->active);
    clear_failure(v);
    free((void*)v->preview.p);
    SDL_free(v->root);SDL_free(v->waiting);SDL_free(v->settings);
    render_close(&v->render);
    if(v->window)SDL_DestroyWindow(v->window);
    SDL_Quit();
}
static bool initialize(Viewer *v,bool hidden){
    if(!SDL_Init(SDL_INIT_VIDEO))return false;
    v->window=SDL_CreateWindow("",840,900,SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY|(hidden?SDL_WINDOW_HIDDEN:0));
    if(!v->window || !render_open(&v->render,v->window))return false;
    SDL_SetWindowMinimumSize(v->window,420,400);
    v->camera=camera_default();
    hint(v);
    return true;
}
#ifndef KKS_WINDOW_TEST
int main(int argc,char **argv){
    Viewer v={0};
    bool smoke=argc==2 && !strcmp(argv[1],"--smoke-test");
    if(!initialize(&v,smoke)){
        if(smoke){shutdown_viewer(&v);return 1;}
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"图形设备初始化失败",SDL_GetError(),NULL);
        shutdown_viewer(&v);return 1;
    }
    if(smoke){
        bool ok=frame(&v,0) && v.render.panel && frame(&v,1.f/60);
        shutdown_viewer(&v);
        return ok?0:1;
    }
    SDL_asprintf(&v.settings,"%sviewer.local.ini",SDL_GetBasePath());
    restore_language(&v);
    char *root=v.settings?SDL_LoadFile(v.settings,NULL):NULL;
    if(root){select_root(&v,root,false);SDL_free(root);}
    for(int i=1;i<argc;i++)open_png(&v,argv[i],false);
    Uint64 last=SDL_GetTicksNS();
    while(!v.quit){
        Uint64 now=SDL_GetTicksNS();
        bool ok=frame(&v,(now-last)*1e-9f);
        last=now;
        if(!ok){SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,UI((&v),"绘制失败","Rendering failed"),SDL_GetError(),v.window);break;}
        if(!v.active)SDL_Delay(16);
    }
    shutdown_viewer(&v);
    return 0;
}
#endif
