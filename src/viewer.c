#include "loader.h"
#include "pose.h"
#include "desktop.h"
#include "render.h"
#include "menu.h"
#include "language.h"
#include <SDL3/SDL_main.h>
#include <windows.h>

typedef struct {
    SDL_Window *window;
    Render render;
    Menu menu;
    Desktop desktop;
    Loader loader;
    Candidate *active;
    char *failed_card,*failed_outfit;
    int failed_slot,failed_count;
    char failure[896];
    Motion motion,undo;
    Vmd vmd;
    bool can_undo;
    Camera camera;
    char *root,*waiting,*settings;
    int drag,w,h;
    Grip before_drag;
    V3 start;
    float x,y;
    Uint64 pressed;
    bool orbit,pan,quit,keep,timeline,seeking;
    char message[384];
    Bytes preview;
    Gallery gallery;
} Viewer;

#define UI(v,zh,en) ((v)->render.english?(en):(zh))
static void status(Viewer *v,const char *text){
    text=localized(v->render.english,text);
    SDL_strlcpy(v->message,text,sizeof(v->message));
    SDL_SetWindowTitle(v->window,v->active && !v->gallery.dir?v->message:"");
    if(!v->active && !v->gallery.dir)welcome(&v->render,v->root!=NULL,text,v->preview);
}
static float duration(Viewer *v){
    if(v->motion.external)return v->motion.external->duration;
    if(!v->active || v->motion.current==NEUTRAL_STAND || v->motion.current>=NATIVE_CLIPS)return 0;
    return v->active->clips[v->motion.current].duration;
}
static void hint(Viewer *v){
    if(!v->active)status(v,"");
    else if(v->timeline && duration(v)>0)
        status(v,UI(v,"时间轴","Timeline"));
    else {
        Actor *a=&v->active->actor;
        char s[256];
        snprintf(s,sizeof(s),UI(v,"装扮 %d / %d   ·   %s   ·   %s","Outfit %d / %d   ·   %s   ·   %s"),
            a->slot+1,a->slots,v->active->source.outfit?UI(v,"临时试穿","Try-on"):v->motion.paused?UI(v,"静态姿势","Paused"):
            v->motion.external?"VMD":v->motion.current==NEUTRAL_STAND?UI(v,"自然站立","Relaxed stance"):
            v->motion.current<NATIVE_CLIPS && v->active->clips[v->motion.current].tracks?(v->motion.automatic?UI(v,"自然待机","Auto idle"):UI(v,"原生动作","Animation")):UI(v,"备用待机","Idle"),
            a->legacy?UI(v,"旧卡兼容预览","Legacy card"):a->wear.off==ALL_LAYERS?UI(v,"全脱","Undressed"):
            a->partial?UI(v,"半穿","Half dressed"):a->wear.off?UI(v,"自选穿着","Custom clothing"):UI(v,"原装","As saved"));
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
    if(v->waiting && v->root){
        enqueue(v,v->waiting,-1,NULL);
        SDL_free(v->waiting);v->waiting=NULL;
    }
}
static void snapshot_pose(Viewer *v){
    v->undo=v->motion;v->can_undo=true;v->undo.strand=-1;v->undo.pull=ZERO;
    for(int i=0;i<5;i++)v->undo.grip[i].held=false;
}
static void restore_pose(Viewer *v){
    if(!v->can_undo)return;
    v->motion=v->undo;v->can_undo=false;v->drag=-1;
    hint(v);
}
static void drop(Viewer *v,const char *path){
    SDL_PathInfo info;
    if(SDL_GetPathInfo(path,&info) && info.type==SDL_PATHTYPE_DIRECTORY){select_root(v,path,true);return;}
    size_t n=strlen(path);
    if(n>=4 && !SDL_strcasecmp(path+n-4,".dat")){
        if(!v->active){status(v,UI(v,"请先打开角色卡，再载入姿势","Open a character before loading a pose"));return;}
        Source src=source_open(path);
        V3 points[13];
        StudioType type=studio_targets(src.bytes,points);
        source_close(&src);
        Motion next=v->motion;
        if(type==STUDIO_STANDING && studio_apply(&v->active->actor,v->active->clips,&next,points)){
            snapshot_pose(v);v->motion=next;v->drag=-1;
            status(v,UI(v,"Studio 站姿预览   ·   仅四肢 IK   ·   Ctrl+Z 撤销","Studio pose · Limb IK only"));
        }else if(type==STUDIO_IK_OFF)status(v,UI(v,"此姿势未开启 IK，暂不支持 Studio FK","IK disabled. Studio FK is unsupported"));
        else status(v,UI(v,"不支持此姿势，仅支持 Studio 101 部分站姿 IK","Only selected Studio 101 standing poses work"));
        return;
    }
    if(n>=4 && !SDL_strcasecmp(path+n-4,".vmd")){
        if(!v->active){status(v,UI(v,"请先打开角色卡，再载入 VMD","Open a character before loading VMD"));return;}
        Source src=source_open(path);
        if(vmd_load(&v->vmd,&v->active->actor,src.bytes)){
            v->can_undo=false;
            Motion *m=&v->motion;
            choose_clip(m,0,false);
            seek_motion(&v->active->actor,m,0);
            m->external=&v->vmd;m->paused=false;
            status(v,UI(v,"VMD   ·   身体与手指旋转","VMD · Body and fingers"));
        }else status(v,UI(v,"VMD 格式有误或没有可映射的骨骼轨道","Invalid VMD or no matching bone tracks"));
        source_close(&src);
        return;
    }
    if(n>=7 && !SDL_strcasecmp(path+n-7,".kkpose")){
        if(!v->active){status(v,UI(v,"请先打开角色卡，再载入姿势","Open a character before loading a pose"));return;}
        Source src=source_open(path);
        Motion next=v->motion;
        if(pose_read(src.bytes,&v->active->actor,v->active->clips,&next)){
            snapshot_pose(v);v->motion=next;v->drag=-1;hint(v);
        }else status(v,UI(v,"姿势文件损坏，或当前角色缺少对应关节或动作","Invalid pose, missing joint or missing clip"));
        source_close(&src);
        return;
    }
    {
        Source src=source_open(path);
        Bytes png;
        CardType type=card_peek(src.bytes,&png);
        free((void*)v->preview.p);
        v->preview=(Bytes){0};
        if(!v->active && png.n && png.n<=12u<<20 && (type==CHARACTER || type==LEGACY)){
            uint8_t *data=malloc(png.n);
            if(data){memcpy(data,png.p,png.n);v->preview=(Bytes){data,png.n};}
        }
        source_close(&src);
        if(type!=CHARACTER && type!=LEGACY && (type!=CLOTHES || !v->active)){
            loader_cancel(&v->loader,false);
            SDL_free(v->waiting);v->waiting=NULL;
            status(v,type==CLOTHES?"请先打开角色卡，再拖入服装卡":card_error(type));
            return;
        }
        if(v->active && type==CLOTHES){
            enqueue(v,v->active->source.card,v->active->actor.slot,path);
            return;
        }
    }
    enqueue(v,path,-1,NULL);
}
static void swap(Viewer *v){
    Candidate *c=poll_result(&v->loader);
    if(!c)return;
    menu_close(&v->menu,&v->render);
    clear_failure(v);
    if(c->error || !render_model(&v->render,&c->actor)){
        const char *reason=c->error?c->error:"图形资源上传失败，保留原角色";
        v->failed_card=SDL_strdup(c->source.card);
        if(c->source.outfit)v->failed_outfit=SDL_strdup(c->source.outfit);
        v->failed_slot=c->source.slot;
        if(c->actor.failure!=BAD_HEAD && c->actor.failure!=BAD_BODY && c->actor.failure!=BAD_INDEX)
            v->failed_count=c->actor.slots;
        snprintf(v->failure,sizeof(v->failure),"%s%s",reason,c->actor.report);
        status(v,reason);
        candidate_free(c);return;
    }
    bool same=v->active && !strcmp(c->source.card,v->active->source.card) &&
        !strcmp(c->source.root,v->active->source.root);
    if(!same){
        vmd_free(&v->vmd);
        v->can_undo=v->timeline=v->seeking=false;
        v->motion=motion_start(&c->actor);
        play(&c->actor,&v->motion,c->clips,0,false);
        if(!v->keep)camera_fit(&v->camera,&c->actor,v->w,v->h);
        v->drag=-1;v->orbit=false;v->pan=false;
    }
    if(same && c->source.slot==v->active->source.slot){
        const Request *last=&v->active->source;
        bool outfit=(!last->outfit && !c->source.outfit) ||
            (last->outfit && c->source.outfit && !strcmp(last->outfit,c->source.outfit));
        if(outfit && (last->wear.half!=c->source.wear.half || last->wear.off!=c->source.wear.off)){
            int hidden=-1;
            for(int i=0;i<v->active->actor.ns;i++){
                const Surface *s=&v->active->actor.surfaces[i];
                if(s->kind!=ACCESSORY || !s->hidden || s->accessory==hidden)continue;
                hidden=s->accessory;
                toggle_accessory(&c->actor,hidden);
            }
        }
    }
    if(!same)recent_selection(v,false,c->source.card);
    if(c->source.outfit)recent_selection(v,true,c->source.outfit);
    candidate_free(v->active);
    v->active=c;
    v->motion.strand=-1;v->motion.pull=ZERO;
    if(v->render.panel)render_panel(&v->render,(Image){0});
    free((void*)v->preview.p);v->preview=(Bytes){0};
    hint(v);
}
static void SDLCALL chosen(void *which,const char *const *files,int filter){
    if(!files || !files[0])return;
    SDL_Event e={.type=SDL_EVENT_USER};
    e.user.code=(int)(intptr_t)which;
    e.user.data1=SDL_strdup(files[0]);
    if(!SDL_PushEvent(&e))SDL_free(e.user.data1);
}
enum { PICK_ROOT=1, SAVE_PHOTO, SAVE_ALPHA, SAVE_POSE };
static void photo_dialog(Viewer *v,bool transparent){
    static const SDL_DialogFileFilter png={"PNG","png"};
    SDL_ShowSaveFileDialog(chosen,(void*)(intptr_t)(transparent?SAVE_ALPHA:SAVE_PHOTO),v->window,&png,1,NULL);
}
static void browse(Viewer *v,bool folder,bool outfit){
    if(folder || !v->root){SDL_ShowOpenFolderDialog(chosen,(void*)1,v->window,v->root,false);return;}
    static const SDL_DialogFileFilter filters[]={{"PNG","png"}};
    char *dir=NULL;
    SDL_asprintf(&dir,"%s/UserData/%s",v->root,outfit?"coordinate":"chara");
    SDL_ShowOpenFileDialog(chosen,NULL,v->window,filters,1,dir,false);
    SDL_free(dir);
}
static void dress(Viewer *v,int slot){
    if(v->active && slot>=0 && slot<v->active->actor.slots)
        enqueue(v,v->active->source.card,slot,NULL);
}
static V3 plane(Camera cam,float dx,float dy,float depth,float height){
    float scale=2*depth*tanf(cam.fov*PI/360)/height;
    return dir(transform((TRS){ZERO,angles(-cam.pitch,cam.yaw,0),ONE}),v(dx*scale,-dy*scale,0));
}
static V3 mouse_ray(Viewer *v,float x,float y,V3 *eye){
    view(v->camera,v->w,v->h,eye);
    V3 offset=plane(v->camera,x-v->w*.5f,y-v->h*.5f,1,(float)v->h);
    return unit(add(unit(sub(v->camera.target,*eye)),offset));
}
static void release_input(Viewer *v,bool cancel){
    if(v->drag>=0){
        Grip *g=v->motion.grip+v->drag;
        if((cancel || !g->held) && v->before_drag.locked)*g=v->before_drag;
        if(cancel)g->held=false;
    }
    if(!cancel && v->motion.pose && v->drag>=0 && v->motion.grip[v->drag].held){
        snapshot_pose(v);
        v->undo.grip[v->drag]=v->before_drag;
    }
    motion_release(&v->motion,false);
    v->motion.gaze=ZERO;
    v->drag=-1;v->orbit=false;v->pan=false;
    v->seeking=false;
    SDL_CaptureMouse(false);
}
static void scrub(Viewer *v,float x){
    float t=clampf((x/v->w-.06f)/.88f,0,.99999f)*duration(v);
    seek_motion(&v->active->actor,&v->motion,t);
    char label[180];
    snprintf(label,sizeof(label),UI(v,"%.2f / %.2f 秒","%.2f / %.2f s"),t,duration(v));
    status(v,label);
}
static void pointer_move(Viewer *v,SDL_MouseMotionEvent e){
    Camera *c=&v->camera;
    if(v->seeking && v->active){scrub(v,e.x);return;}
    if(v->pan)c->target=sub(c->target,plane(*c,e.xrel,e.yrel,c->distance,(float)v->h));
    else if(v->orbit){
        c->yaw-=e.xrel*.008f;
        c->pitch=clampf(c->pitch+e.yrel*.008f,-1.45f,1.45f);
    }else if(v->active){
        Motion *m=&v->motion;
        m->gaze=(V3){(e.x/v->w-.5f)*.6f,(e.y/v->h-.5f)*.36f,0};
        V3 eye,ray=mouse_ray(v,e.x,e.y,&eye);
        if(v->drag>=0){
            Grip *g=m->grip+v->drag;
            float dx=e.x-v->x,dy=e.y-v->y;
            if(SDL_GetTicks()-v->pressed>=150 || dx*dx+dy*dy>16)g->held=true;
            float depth=dot(sub(v->start,eye),unit(sub(c->target,eye)));
            g->target=v->drag==4?add(v->start,(V3){dx*.008f,dy*.008f,0}):add(v->start,plane(*c,dx,dy,depth,(float)v->h));
        }else if(m->strand>=0){
            float depth=dot(sub(v->start,eye),unit(sub(c->target,eye)));
            m->pull=plane(*c,e.x-v->x,e.y-v->y,depth,(float)v->h);
        }else if(m->physics){
            V3 delta=plane(*c,e.xrel,e.yrel,c->distance,(float)v->h);
            int n=(int)clampf(ceilf(len(delta)/.03f),1,12);
            for(int i=1;i<=n;i++){
                float s=1-(float)i/n;
                V3 dir=mouse_ray(v,e.x-e.xrel*s,e.y-e.yrel*s,&eye);
                brush(&v->active->actor,eye,dir,mul(delta,1.f/n));
            }
        }
    }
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
    release_input(v,true);
    loader_cancel(&v->loader,false);
    char *dir=NULL;
    SDL_asprintf(&dir,"%s\\%s\\%s",v->root,defaults?"DefaultData":"UserData",outfit?"coordinate":"chara");
    const char *current=v->active?(outfit?v->active->source.outfit:v->active->source.card):NULL;
    char *last=current?NULL:recent_selection(v,outfit,NULL);
    // Preferences reorder enumerated results only. Never load arbitrary files from them.
    bool ok=dir && gallery_scan(&v->gallery,dir,outfit,defaults,current?current:last);
    SDL_free(dir);
    if(!ok){SDL_free(last);status(v,UI(v,"目录读取失败，请检查文件夹","Cannot open this folder"));return;}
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
    if(file){close_gallery(v);drop(v,file);SDL_free(file);}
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
        if(e->button.button==SDL_BUTTON_RIGHT)close_gallery(v);
        else if(e->button.button==SDL_BUTTON_LEFT){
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
enum { FOLDER=1,OPEN_CARD,OPEN_OUTFIT,UNDO,PAUSE,BLINK,GAZE,PHYSICS,POSE,RESET_POSE,RESET_CAMERA,
    BACKGROUND,BRIGHTER,DIMMER,WIDER,NARROWER,KEEP,REPORT,RETRY,QUIT_APP,NATURAL,SLOW,REGULAR,FAST,STEP,CARDS,OUTFITS,FAILED,RELOAD,PHOTO,ALPHA_PHOTO,POSE_OPEN,POSE_WRITE,POSE_UNDO,TIMELINE,VMD_OPEN,DESK_TOGGLE,DESK_TOP,DESK_PASS,OUTLINE,RESET_LIGHT,LANGUAGE,VMD_TRAVEL,MARK_IN,MARK_OUT,MARK_CLEAR,PREVIOUS_FRAME,
    WEAR_FULL,WEAR_HALF,WEAR_OFF,WEAR_LAYER,EYE_MODE=WEAR_LAYER+LAYER_COUNT,UNLOCK=EYE_MODE+EYES_COUNT,CLIP=UNLOCK+5,STYLE=CLIP+NATIVE_CLIPS+1,SLOT=STYLE+IDLE_STYLES,
    FAILED_SLOT=SLOT+1100,ITEM=FAILED_SLOT+1100 };
static void toggle_desktop(Viewer *v){
    if(v->desktop.hwnd){desktop_close(&v->desktop,&v->render);hint(v);}
    else if(v->active){
        status(v,desktop_open(&v->desktop,false)?UI(v,"左键拖动小窗   ·   主窗口 F8 关闭","Drag the companion to move it"):UI(v,"无法建立透明小窗","Could not open desktop companion"));
    }
}
enum { HOME=-20,LOOKS,WEAR_PAGE,PROPS,MOTIONS,STANDS,PACE,PLAYBACK,EYE_POSES,JOINTS,CAMERA,PHOTOS,DESK,OTHER_SLOTS };
static void show_page(Viewer *v,int page){
    Menu *p=&v->menu;
    Motion *m=&v->motion;
    Actor *a=v->active?&v->active->actor:NULL;
    bool en=v->render.english;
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
            LINK(JOINTS,"互动与摆姿","Interaction & posing");
            LINK(CAMERA,"镜头与灯光","Camera & light");
            LINK(PHOTOS,"拍照","Photo");
            LINK(DESK,"桌面小窗","Desktop companion");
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
        Wear w=a->wear;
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
            const wchar_t *state=w.off&bit?(en?L"Off":L"脱下"):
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
            swprintf(name,72,en?L"Accessory %d  ·  %d":L"饰品 %d  ·  %d",last+1,s->category);
            menu_add(p,ITEM+last,name,!s->hidden,false);
        }
        break;
    }
    case MOTIONS:{
        PAGE(HOME,"动作与表情","Motion & expressions");
        const wchar_t *zh[]={NULL,L"日常 00",L"日常长循环"};
        const wchar_t *eng[]={NULL,L"Everyday 00",L"Everyday loop"};
        ROW(CLIP+NEUTRAL_STAND,"自然站立","Relaxed stance",!m->external && m->current==NEUTRAL_STAND);
        if(v->active->clips[STUDIO_POSE].tracks)
            ROW(CLIP+STUDIO_POSE,"工作室姿势 1","Studio pose 1",!m->external && m->current==STUDIO_POSE);
        ROW(NATURAL,"自然待机","Auto idle",m->automatic);
        if(v->active->clips[0].tracks && v->active->clips[3].tracks)LINK(PACE,"待机节奏与视线","Idle style & gaze");
        for(int n=0;n<STAND_COUNT;n++)if(v->active->clips[stand_index(n)].tracks){
            LINK(STANDS,"站姿库","Standing poses");break;
        }
        for(int i=1;i<=2;i++)if(v->active->clips[i].tracks)
            menu_add(p,CLIP+i,en?eng[i]:zh[i],!m->automatic && !m->external && m->current==i,false);
        ROW(CLIP+NATIVE_CLIPS,"程序待机","Procedural idle",!m->external && m->current==NATIVE_CLIPS);
        ROW(SLOW,"半速","0.5× speed",m->speed==.5f);
        ROW(REGULAR,"原速","Normal speed",m->speed==1);
        ROW(FAST,"加速 1.5×","1.5× speed",m->speed==1.5f);
        ROW(VMD_OPEN,"打开 VMD 动作…","Open VMD…",m->external!=NULL);
        if(m->external)ROW(VMD_TRAVEL,"应用 VMD 位移","VMD translation",v->vmd.travel);
        if(duration(v)>0)LINK(PLAYBACK,"时间轴与循环","Timeline & loop");
        ROW(PAUSE,"暂停","Pause",m->paused);
        LINK(EYE_POSES,"眼部表情","Eye expressions");
        ROW(BLINK,"自动眨眼","Auto blink",m->blink && m->eyes==EYES_MOTION);
        ROW(GAZE,"跟随视线","Follow pointer",m->tracking);
        break;
    }
    case EYE_POSES:{
        PAGE(MOTIONS,"眼部表情","Eye expressions");
        const wchar_t *zh[]={L"跟随动作",L"半闭眼",L"闭眼",L"闭左眼",L"闭右眼"};
        const wchar_t *eng[]={L"Follow motion",L"Half closed",L"Closed",L"Close left eye",L"Close right eye"};
        for(int i=0;i<EYES_COUNT;i++)menu_add(p,EYE_MODE+i,en?eng[i]:zh[i],m->eyes==i,false);
        break;
    }
    case PLAYBACK:{
        PAGE(MOTIONS,"时间轴与循环","Timeline & loop");
        ROW(TIMELINE,"显示时间轴","Show timeline",v->timeline);
        ROW(PAUSE,"暂停","Pause",m->paused);
        ROW(PREVIOUS_FRAME,"上一帧","Previous frame",false);
        ROW(STEP,"下一帧","Next frame",false);
        ROW(MARK_IN,"设置起点","Set start",false);
        ROW(MARK_OUT,"设置终点","Set end",false);
        ROW(MARK_CLEAR,"清除区间","Clear loop",false);
        break;
    }
    case STANDS:{
        PAGE(MOTIONS,"站姿库","Standing poses");
        for(int n=0;n<STAND_COUNT;n++){
            int i=stand_index(n);
            const Clip *c=v->active->clips+i;
            if(!c->tracks)continue;
            wchar_t name[64];
            swprintf(name,64,en?L"Stand %02d     %.1f s":L"站姿 %02d     %.1f 秒",n,c->duration);
            menu_add(p,CLIP+i,name,!m->automatic && !m->external && m->current==i,false);
        }
        break;
    }
    case PACE:{
        PAGE(MOTIONS,"待机节奏与视线","Idle style & gaze");
        const wchar_t *zh[]={L"中性",L"活泼",L"文静",L"优雅",L"害羞",L"慵懒"};
        const wchar_t *eng[]={L"Neutral",L"Lively",L"Quiet",L"Elegant",L"Shy",L"Relaxed"};
        for(int i=0;i<IDLE_STYLES;i++)menu_add(p,STYLE+i,en?eng[i]:zh[i],m->automatic && m->style==i,false);
        break;
    }
    case JOINTS:{
        PAGE(HOME,"互动与摆姿","Interaction & posing");
        ROW(POSE,"摆姿锁定","Lock pose",m->pose);
        const wchar_t *zh[]={L"释放左臂",L"释放右臂",L"释放左腿",L"释放右腿",L"释放头部"};
        const wchar_t *eng[]={L"Free left arm",L"Free right arm",L"Free left leg",L"Free right leg",L"Free head"};
        for(int i=0;i<5;i++)if(m->grip[i].locked)menu_add(p,UNLOCK+i,en?eng[i]:zh[i],false,false);
        ROW(RESET_POSE,"释放所有关节","Free all joints",false);
        if(v->can_undo)ROW(POSE_UNDO,"撤销摆姿","Undo pose",false);
        if(!m->external)ROW(POSE_WRITE,"保存姿势…","Save pose…",false);
        ROW(POSE_OPEN,"载入姿势…","Load pose…",false);
        break;
    }
    case CAMERA:
        PAGE(HOME,"镜头与灯光","Camera & light");
        ROW(RESET_CAMERA,"恢复构图","Frame character",false);
        ROW(KEEP,"切换角色保留镜头","Keep camera on switch",v->keep);
        ROW(WIDER,"扩大视场角","Wider field of view",false);
        ROW(NARROWER,"缩小视场角","Narrower field of view",false);
        ROW(BRIGHTER,"调亮","Brighter",false);
        ROW(DIMMER,"调暗","Dimmer",false);
        ROW(OUTLINE,"加深轮廓","Darken outlines",v->camera.outline);
        ROW(RESET_LIGHT,"恢复默认光照与背景","Reset lighting & background",false);
        ROW(BACKGROUND,"切换背景","Change background",false);
        break;
    case PHOTOS:
        PAGE(HOME,"拍照","Photo");
        ROW(PHOTO,"保存 PNG…","Save PNG…",false);
        ROW(ALPHA_PHOTO,"保存透明 PNG…","Save transparent PNG…",false);
        break;
    case DESK:
        PAGE(HOME,"桌面小窗","Desktop companion");
        ROW(DESK_TOGGLE,"显示透明小窗","Show companion",v->desktop.hwnd!=NULL);
        if(v->desktop.hwnd){
            LONG_PTR style=GetWindowLongPtrW(v->desktop.hwnd,GWL_EXSTYLE);
            ROW(DESK_TOP,"置顶","Always on top",(style&WS_EX_TOPMOST)!=0);
            ROW(DESK_PASS,"鼠标穿透","Click through",(style&WS_EX_TRANSPARENT)!=0);
        }
        break;
    }
    #undef PAGE
    #undef LINK
    #undef ROW
    menu_draw(p,&v->render,v->w,v->h);
}
static void open_menu(Viewer *v,float x,float y){
    release_input(v,true);
    v->menu.anchor_x=(int)x;v->menu.anchor_y=(int)y;
    show_page(v,HOME);
}
static void change_wear(Viewer *v,int id){
    Request *q=&v->active->source;
    Wear w=q->wear;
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
    if(request_wear(&v->loader,q->root,q->card,q->slot,q->outfit,w))
        status(v,UI(v,"正在加载…","Loading…"));
    else status(v,UI(v,"无法开始加载","Could not start loading"));
}
static void command(Viewer *v,int id){
    Motion *m=&v->motion;
    Camera *c=&v->camera;
    if(id==LANGUAGE)switch_language(v);
    else if(id==VMD_TRAVEL){v->vmd.travel=!v->vmd.travel;reset_dynamics(&v->active->actor);}
    else if(id>=WEAR_FULL && id<EYE_MODE)change_wear(v,id);
    else if(id>=ITEM)toggle_accessory(&v->active->actor,id-ITEM);
    else if(id>=FAILED_SLOT)enqueue(v,v->failed_card,id-FAILED_SLOT,NULL);
    else if(id>=SLOT)dress(v,id-SLOT);
    else if(id>=STYLE){idle_style(m,id-STYLE,17);hint(v);}
    else if(id>=CLIP){choose_clip(m,id-CLIP,false);hint(v);}
    else if(id>=UNLOCK && id<UNLOCK+5){snapshot_pose(v);m->grip[id-UNLOCK].locked=false;}
    else if(id>=EYE_MODE && id<EYE_MODE+EYES_COUNT){snapshot_pose(v);m->eyes=id-EYE_MODE;}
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
    case NATURAL:idle_style(m,0,17);hint(v);break;
    case SLOW:case REGULAR:case FAST:m->speed=id==SLOW?.5f:id==FAST?1.5f:1;break;
    case VMD_OPEN:{
        static const SDL_DialogFileFilter filter={"VMD","vmd"};
        SDL_ShowOpenFileDialog(chosen,NULL,v->window,&filter,1,NULL,false);
        break;
    }
    case TIMELINE:v->timeline=!v->timeline;hint(v);break;
    case PREVIOUS_FRAME:case STEP:
        seek_motion(&v->active->actor,m,m->time+(id==STEP?1.f:-1.f)/30);hint(v);break;
    case MARK_IN:case MARK_OUT:case MARK_CLEAR:{
        float length=duration(v);
        if(!(length>0))break;
        float t=fmodf(m->time,length);
        v->timeline=true;
        if(id==MARK_CLEAR){m->loop_start=m->loop_end=0;hint(v);}
        else if(id==MARK_IN){m->loop_start=t;m->loop_end=0;status(v,UI(v,"已设起点","Loop start set"));}
        else if(t>m->loop_start+.03f){m->automatic=false;m->loop_end=t;status(v,UI(v,"区间循环已启用","Loop enabled"));}
        else status(v,UI(v,"终点须在起点之后","End must be after start"));
        break;
    }
    case PAUSE:m->paused=!m->paused;hint(v);break;
    case BLINK:m->blink=m->eyes!=EYES_MOTION || !m->blink;m->eyes=EYES_MOTION;break;
    case GAZE:m->tracking=!m->tracking;break;
    case PHYSICS:reset_dynamics(&v->active->actor);m->step=0;m->physics=!m->physics;break;
    case POSE:snapshot_pose(v);m->pose=!m->pose;motion_release(m,true);break;
    case RESET_POSE:snapshot_pose(v);motion_release(m,true);break;
    case POSE_UNDO:restore_pose(v);break;
    case POSE_OPEN:case POSE_WRITE:{
        static const SDL_DialogFileFilter filter={"KKS-in-C","kkpose"};
        if(id==POSE_WRITE)SDL_ShowSaveFileDialog(chosen,(void*)SAVE_POSE,v->window,&filter,1,NULL);
        else{
            static const SDL_DialogFileFilter pose_filters[]={{"KKS-in-C","kkpose"},{"Studio IK","dat"}};
            SDL_ShowOpenFileDialog(chosen,NULL,v->window,pose_filters,2,NULL,false);
        }
        break;
    }
    case RESET_CAMERA:camera_fit(c,&v->active->actor,v->w,v->h);break;
    case KEEP:v->keep=!v->keep;break;
    case OUTLINE:c->outline=!c->outline;break;
    case RESET_LIGHT:c->background=0;c->light=1;c->outline=false;break;
    case BACKGROUND:c->background=(c->background+1)%3;break;
    case WIDER:case NARROWER:c->fov=clampf(c->fov+(id==WIDER?3:-3),12,70);break;
    case BRIGHTER:case DIMMER:c->light=clampf(c->light+(id==BRIGHTER?.1f:-.1f),.5f,1.6f);break;
    case PHOTO:case ALPHA_PHOTO:photo_dialog(v,id==ALPHA_PHOTO);break;
    case DESK_TOGGLE:toggle_desktop(v);break;
    case DESK_TOP:case DESK_PASS:
        if(!desktop_option(&v->desktop,id==DESK_TOP))status(v,UI(v,"无法更改小窗设置","Could not change companion settings"));
        else status(v,UI(v,"主窗口按 F8 即可关闭小窗","Companion settings updated"));
        break;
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
static void event(Viewer *v,SDL_Event *e) {
    if(v->menu.page){
        if(e->type==SDL_EVENT_DROP_FILE || e->type==SDL_EVENT_USER || e->type==SDL_EVENT_WINDOW_FOCUS_LOST){
            menu_close(&v->menu,&v->render);
        }else if(e->type==SDL_EVENT_MOUSE_WHEEL || e->type==SDL_EVENT_MOUSE_MOTION ||
                 e->type==SDL_EVENT_MOUSE_BUTTON_DOWN || e->type==SDL_EVENT_MOUSE_BUTTON_UP ||
                 e->type==SDL_EVENT_KEY_DOWN){
            int id=menu_input(&v->menu,e);
            if(id==MENU_BACK)show_page(v,v->menu.parent);
            else if(id<=OTHER_SLOTS)show_page(v,id);
            else if(id==MENU_CLOSE)menu_close(&v->menu,&v->render);
            else if(id>0){
                int page=v->menu.page,scroll=v->menu.scroll;
                bool keep=id==LANGUAGE || id==BRIGHTER || id==DIMMER || id==WIDER || id==NARROWER ||
                    id==OUTLINE || id==PHYSICS || id==GAZE || id==BLINK || id==STEP || id==PREVIOUS_FRAME || id>=ITEM;
                if(!keep)menu_close(&v->menu,&v->render);
                command(v,id);
                if(keep){show_page(v,page);v->menu.scroll=scroll;v->menu.dirty=true;}
            }
            return;
        }
    }
    if(v->gallery.dir && gallery_event(v,e))return;
    switch(e->type){
    case SDL_EVENT_QUIT:case SDL_EVENT_WINDOW_CLOSE_REQUESTED:v->quit=true;break;
    case SDL_EVENT_DROP_FILE:if(e->drop.data)drop(v,e->drop.data);break;
    case SDL_EVENT_USER:
        if(e->user.data1){
            if(e->user.code==PICK_ROOT)select_root(v,e->user.data1,true);
            else if(e->user.code==SAVE_POSE){
                bool ok=v->active && pose_save(e->user.data1,&v->active->actor,&v->motion);
                status(v,ok?UI(v,"已保存动作时间和锁定关节","Pose saved"):UI(v,"未保存，请选择新的 .kkpose 文件名","Choose an unused .kkpose name"));
            }
            else if(e->user.code==SAVE_PHOTO || e->user.code==SAVE_ALPHA){
                int w,h;SDL_GetWindowSizeInPixels(v->window,&w,&h);
                bool ok=v->active && photograph(&v->render,&v->active->actor,v->camera,w,h,
                    e->user.code==SAVE_ALPHA,e->user.data1);
                status(v,ok?UI(v,"照片已保存","Photo saved"):UI(v,"未保存，请选不存在的 .png 文件名，或缩小窗口再试","Choose an unused PNG name or reduce the window size"));
            }else drop(v,e->user.data1);
            SDL_free(e->user.data1);
        }
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:release_input(v,true);break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:v->motion.gaze=ZERO;break;
    case SDL_EVENT_MOUSE_MOTION:pointer_move(v,e->motion);break;
    case SDL_EVENT_MOUSE_WHEEL:
        v->camera.distance=clampf(v->camera.distance*expf(-e->wheel.y*.1f),.32f,12);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if(e->button.button==SDL_BUTTON_RIGHT){open_menu(v,e->button.x,e->button.y);break;}
        if(e->button.button==SDL_BUTTON_MIDDLE)v->pan=true;
        if(e->button.button!=SDL_BUTTON_LEFT)break;
        if(!v->active){
            int w,h;SDL_GetWindowSizeInPixels(v->window,&w,&h);
            float scale=panel_scale(false,w,h);
            if(scale<=0 || v->w<=0 || v->h<=0)break;
            int x=(int)(560+(e->button.x/v->w-.5f)*w/scale);
            int y=(int)(410+(e->button.y/v->h-.5f)*h/scale);
            switch(welcome_hit(v->root!=NULL,v->preview.p!=NULL,x,y)){
            case START_LANGUAGE:switch_language(v);break;
            case START_FOLDER:browse(v,true,false);break;
            case START_CARD:browse(v,false,false);break;
            case START_LIBRARY:open_gallery(v,false,false);break;
            case START_MENU:open_menu(v,e->button.x,e->button.y);break;
            }
            break;
        }
        if(v->timeline && duration(v)>0 && fabsf(e->button.y/v->h-.95f)<.036f){
            release_input(v,true);v->seeking=true;SDL_CaptureMouse(true);scrub(v,e->button.x);break;
        }
        V3 eye,ray=mouse_ray(v,e->button.x,e->button.y,&eye);
        Grip prior[5];memcpy(prior,v->motion.grip,sizeof(prior));
        v->drag=pick_limb(&v->active->actor,&v->motion,eye,ray);
        if(v->motion.physics && (v->drag<0 || v->drag==4)){
            int picked=pick_strand(&v->active->actor,eye,ray);
            if(picked>=0){
                if(v->drag>=0)v->motion.grip[v->drag]=prior[v->drag];
                v->drag=-1;v->motion.strand=picked;v->motion.pull=ZERO;
                v->start=position(&v->active->actor,picked);
                v->x=e->button.x;v->y=e->button.y;
                SDL_CaptureMouse(true);break;
            }
        }
        if(v->drag>=0){
            v->x=e->button.x;v->y=e->button.y;v->pressed=SDL_GetTicks();
            v->before_drag=prior[v->drag];
            v->start=v->motion.grip[v->drag].target;
        }else if(e->button.clicks==2){
            camera_fit(&v->camera,&v->active->actor,v->w,v->h);
        }else v->orbit=true;
        SDL_CaptureMouse(true);
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if(e->button.button==SDL_BUTTON_LEFT)release_input(v,false);
        if(e->button.button==SDL_BUTTON_MIDDLE)v->pan=false;
        break;
    case SDL_EVENT_KEY_DOWN:
        // Start pages use buttons and drop targets. Escape still cancels
        // a pending load. Menu and library input are handled above.
        if(e->key.repeat || (!v->active && e->key.key!=SDLK_ESCAPE))break;
        if(e->key.key==SDLK_ESCAPE){
            if(v->drag>=0 || v->motion.strand>=0 || v->seeking)release_input(v,true);
            else if(v->timeline){v->timeline=false;hint(v);}
            else if(v->desktop.hwnd)toggle_desktop(v);
            else{loader_cancel(&v->loader,false);hint(v);}
        }else if(e->key.key==SDLK_SPACE){v->motion.paused=!v->motion.paused;hint(v);}
        else if(e->key.key==SDLK_F8)toggle_desktop(v);
        else if(e->key.key==SDLK_T && duration(v)>0){v->timeline=!v->timeline;hint(v);}
        else if(v->timeline && duration(v)>0 && (e->key.key==SDLK_I || e->key.key==SDLK_O || e->key.key==SDLK_C)){
            command(v,e->key.key==SDLK_C?MARK_CLEAR:e->key.key==SDLK_I?MARK_IN:MARK_OUT);
        }
        else if(v->active && (e->key.key==SDLK_RIGHT || e->key.key==SDLK_LEFT)){
            command(v,e->key.key==SDLK_RIGHT?STEP:PREVIOUS_FRAME);
        }
        else if(e->key.key>=SDLK_1 && e->key.key<=SDLK_9)dress(v,e->key.key-SDLK_1);
        else if(e->key.key==SDLK_Z && (e->key.mod & SDL_KMOD_CTRL))restore_pose(v);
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
    if(v->active)play(&v->active->actor,&v->motion,v->active->clips,dt,busy(&v->loader));
    float seconds=duration(v);
    v->render.timeline=v->timeline && seconds>0;
    if(v->render.timeline){
        v->render.progress=fmodf(v->motion.time,seconds)/seconds;
        v->render.mark_in=v->motion.loop_start/seconds;
        v->render.mark_out=v->motion.loop_end/seconds;
    }
    if(v->active && v->desktop.hwnd && !desktop_update(&v->desktop,&v->render,&v->active->actor,v->camera)){
        desktop_close(&v->desktop,&v->render);
        status(v,UI(v,"小窗绘制失败，已恢复普通模式","Companion rendering failed"));
    }
    menu_draw(&v->menu,&v->render,v->w,v->h);
    return render_frame(&v->render,v->active?&v->active->actor:NULL,v->camera,NULL,0,0);
}
static void shutdown_viewer(Viewer *v){
    menu_close(&v->menu,&v->render);
    loader_cancel(&v->loader,true);
    vmd_free(&v->vmd);
    gallery_free(&v->gallery);
    candidate_free(v->active);
    clear_failure(v);
    free((void*)v->preview.p);
    SDL_free(v->root);SDL_free(v->waiting);SDL_free(v->settings);
    desktop_close(&v->desktop,&v->render);
    render_close(&v->render);
    if(v->window)SDL_DestroyWindow(v->window);
    SDL_Quit();
}
static bool initialize(Viewer *v,bool hidden){
    if(!SDL_Init(SDL_INIT_VIDEO))return false;
    v->window=SDL_CreateWindow("",840,900,SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY|(hidden?SDL_WINDOW_HIDDEN:0));
    if(!v->window || !render_open(&v->render,v->window))return false;
    SDL_SetWindowMinimumSize(v->window,420,400);
    v->camera=camera_default();v->drag=-1;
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
    for(int i=1;i<argc;i++)drop(&v,argv[i]);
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
