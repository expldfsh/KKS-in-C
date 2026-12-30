#define KKS_WINDOW_TEST
#undef NDEBUG
#include <assert.h>
#include "../src/viewer.c"
#include <psapi.h>
#include "budget.h"

static void wait_load(Viewer *v){
    Uint64 start=SDL_GetTicks();
    for(;;){
        assert(frame(v,1.f/60));
        if(!busy(&v->loader))break;
        assert(SDL_GetTicks()-start<600000);
        SDL_Delay(3);
    }
}
static void push_file(const char *path){
    SDL_Event e={.type=SDL_EVENT_DROP_FILE};
    e.drop.data=path;
    assert(SDL_PushEvent(&e));
}
static int by_elapsed(const void *a,const void *b){
    Uint64 x=*(const Uint64*)a,y=*(const Uint64*)b;
    return (x>y)-(x<y);
}
static void benchmark(Viewer *v){
    const int w=640,h=880;
    void *pixels=malloc(w*h*4);
    Uint64 ns[120];
    Actor *a=&v->active->actor;
    Motion saved=v->motion;
    assert(pixels);
    for(int i=-5;i<120;i++){
        Uint64 start=SDL_GetTicksNS();
        play(a,&v->motion,v->active->clips,1.f/60,false);
        assert(render_frame(&v->render,a,v->camera,pixels,w,h));
        if(i>=0)ns[i]=SDL_GetTicksNS()-start;
    }
    qsort(ns,120,sizeof(Uint64),by_elapsed);
    printf("640x880 update + GPU + synchronous readback, 120 frames p50=%.3f p95=%.3f max=%.3f ms\n",
           ns[59]/1e6,ns[113]/1e6,ns[119]/1e6);
    v->motion=saved;play(a,&v->motion,v->active->clips,0,false);
    free(pixels);
}
static void click_ui(Viewer *v,int button,float x,float y){
    SDL_Event e={.type=SDL_EVENT_MOUSE_BUTTON_DOWN};
    e.button.button=button;e.button.x=x;e.button.y=y;event(v,&e);
    e.type=SDL_EVENT_MOUSE_BUTTON_UP;event(v,&e);
}
static void click_panel(Viewer *v,bool gallery,int x,int y){
    int w,h;
    assert(SDL_GetWindowSizeInPixels(v->window,&w,&h) && w && h);
    float scale=panel_scale(gallery,w,h);
    click_ui(v,SDL_BUTTON_LEFT,v->w*(.5f+(x-560)*scale/w),v->h*(.5f+(y-410)*scale/h));
}
static void menu_choose(Viewer *v,int action){
    Menu *p=&v->menu;
    for(int i=0;i<p->count;i++)if(p->rows[i].command==action){
        assert(i>=p->scroll && i<p->scroll+p->visible);
        click_ui(v,SDL_BUTTON_LEFT,p->x+52,p->y+MENU_TOP+(i-p->scroll)*MENU_ROW+16);
        return;
    }
    assert(0);
}
static void menu_test(Viewer *v){
    click_ui(v,SDL_BUTTON_RIGHT,v->w-1,v->h-1);
    assert(v->menu.page==HOME && v->render.overlay && v->menu.x+MENU_W<=v->w);
    menu_choose(v,LANGUAGE);assert(v->render.english && !wcscmp(v->menu.title,L"Menu"));
    char detail[192];
    local_details(true,"无法读取文件\n105/42  无可用上装  test.guid",detail,sizeof(detail));
    assert(strstr(detail,"Cannot read") && strstr(detail,"105/42 No usable top  test.guid"));
    if(v->active)assert(strstr(v->message,"Outfit"));
    menu_choose(v,LANGUAGE);assert(!v->render.english);
    if(v->active){
        float t=v->motion.time;
        menu_choose(v,MOTIONS);assert(v->menu.page==MOTIONS);
        assert(frame(v,1.f/60) && v->motion.time!=t);
        bool old=v->motion.blink;menu_choose(v,BLINK);assert(old!=v->motion.blink);
        menu_choose(v,BLINK);assert(old==v->motion.blink);
        menu_choose(v,EYE_POSES);menu_choose(v,EYE_MODE+EYES_LEFT);
        assert(v->motion.eyes==EYES_LEFT && frame(v,0));
        float scale[2]={0};
        Actor *a=&v->active->actor;
        for(int i=a->base;i<a->nb;i++){
            Bone *b=a->bones+i;
            if(!strncmp(b->name,"cf_J_Eye_txdam",14) && fabsf(b->rest.s.y)>.0001f)
                scale[strstr(b->name,"_R")!=NULL]=fabsf(b->pose.s.y/b->rest.s.y);
        }
        printf("left wink: relative eye scales %.3f %.3f\n",scale[0],scale[1]);
        assert(scale[0]>.5f && scale[1]>.5f);
        assert(a->eyelids[0]==1 && a->eyelids[1]==0 && a->blink_meshes>0);
        // Combined heads have fewer renderers. Check both sets of actual
        // lid deltas instead of counting face, lashes and brows as meshes.
        int moved[2]={0};
        for(int i=0;i<a->ns;i++){
            const Surface *s=a->surfaces+i;
            if(s->kind!=FACE && s->kind!=EYELINE)continue;
            for(int j=0;j<s->mesh.nv;j++){
                const Vertex *p=s->mesh.vertices+j;
                if(len(p->blink)>.00001f)moved[p->pos.x>=0]++;
            }
        }
        printf("lid vertices %d/%d in %d expression meshes\n",moved[0],moved[1],a->blink_meshes);
        assert(moved[0] && moved[1]);
        restore_pose(v);assert(v->motion.eyes==EYES_MOTION);
        open_menu(v,25,35);menu_choose(v,MOTIONS);menu_choose(v,STANDS);
        assert(v->menu.count==STAND_COUNT && v->menu.visible<v->menu.count);
        SDL_Event wheel={.type=SDL_EVENT_MOUSE_WHEEL};wheel.wheel.y=-20;
        event(v,&wheel);assert(frame(v,0));
        assert(v->menu.scroll==STAND_COUNT-v->menu.visible);
        Motion saved=v->motion;
        menu_choose(v,CLIP+stand_index(39));
        assert(!v->menu.page && v->motion.current==stand_index(39));
        assert(frame(v,1.f/60));v->motion=saved;
        open_menu(v,50,60);menu_choose(v,MOTIONS);
        click_ui(v,SDL_BUTTON_LEFT,v->menu.x+18,v->menu.y+24);
        assert(v->menu.page==HOME);
        menu_choose(v,LOOKS);assert(v->menu.page==LOOKS);
        menu_draw(&v->menu,&v->render,420,400);
        assert(v->menu.h<=380);
    }
    click_ui(v,SDL_BUTTON_LEFT,0,0);
    assert(!v->menu.page && !v->render.overlay && !v->orbit && v->drag<0);
    puts("client menu: bounds, language, outside dismiss verified");
}
static void library_click(Viewer *v,const char *target,int slot){
    Gallery *g=&v->gallery;
    int depth=0,pages=0;
    while(g->dir){
        int i=0;
        for(;i<g->found;i++){
            int entry=g->matches[i];
            const char *path=g->paths[entry];
            size_t n=strlen(path);
            if(entry<g->folders){
                if(strlen(target)>n && target[n]=='\\' && !SDL_strncasecmp(path,target,n))break;
            }else if(!SDL_strcasecmp(path,target))break;
        }
        assert(i<g->found && depth<64);
        while(g->page<i/PAGE_SIZE){
            int before=g->page;
            click_panel(v,true,990,752);
            assert(g->page==before+1);
            pages++;
        }
        int cell=i%PAGE_SIZE;
        click_panel(v,true,160+264*(cell%4),260+282*(cell/4));
        depth++;
    }
    wait_load(v);
    if(!v->active)puts(v->message);
    assert(v->active && !SDL_strcasecmp(v->active->source.card,target));
    int first=v->active->actor.slot;
    assert(first==v->active->source.slot && v->active->actor.nv>0);
    click_ui(v,SDL_BUTTON_RIGHT,30,30);menu_choose(v,LOOKS);
    assert(v->menu.rows[first].on);
    menu_choose(v,SLOT+slot);
    wait_load(v);
    assert(!v->failed_card && v->active->actor.slot==slot && frame(v,1.f/60));
    printf("library clicks=%d page turns=%d first=%d menu slot=%d vertices=%d\n",
           depth,pages,first,slot,v->active->actor.nv);
}
int main(int argc,char **argv){
    _set_error_mode(_OUT_TO_STDERR);
    if(argc<3)return 2;
    Viewer v={0};
    if(!initialize(&v,true)){fprintf(stderr,"%s\n",SDL_GetError());return 1;}
    printf("window %s\n",SDL_GetGPUDeviceDriver(v.render.gpu));
    assert(frame(&v,0));
    assert(!*SDL_GetWindowTitle(v.window));
    assert(welcome_hit(false,false,560,410)==START_FOLDER);
    assert(welcome_hit(true,false,560,355)==START_CARD);
    assert(welcome_hit(true,false,360,470)==START_LIBRARY);
    assert(welcome_hit(true,false,560,470)==START_MENU);
    assert(welcome_hit(true,false,756,470)==START_FOLDER);
    assert(welcome_hit(true,true,560,470)==START_CARD);
    assert(welcome_hit(false,false,12,13)==START_NONE);
    assert(welcome_hit(false,false,1000,52)==START_LANGUAGE);
    assert(welcome_hit(true,false,1000,52)==START_LANGUAGE);
    SDL_asprintf(&v.settings,"%swindow-test.local.ini",SDL_GetBasePath());
    click_panel(&v,false,1000,52);assert(v.render.english && frame(&v,0));
    v.render.english=false;restore_language(&v);assert(v.render.english);
    switch_language(&v);assert(!v.render.english);
    SDL_free(v.settings);v.settings=NULL;
    menu_test(&v);
    select_root(&v,"missing",false);assert(!v.root);
    SDL_asprintf(&v.settings,"%skks-window.exe/invalid.ini",SDL_GetBasePath());
    select_root(&v,argv[1],true);
    assert(v.root && strstr(v.message,"未能保存"));
    click_panel(&v,false,1000,52);assert(v.render.english);
    click_panel(&v,false,1000,52);assert(!v.render.english);
    click_panel(&v,false,560,470);assert(v.menu.page==HOME);
    click_ui(&v,SDL_BUTTON_LEFT,0,0);assert(!v.menu.page);
    SDL_Event shortcut={.type=SDL_EVENT_KEY_DOWN};
    shortcut.key.key=SDLK_F2;event(&v,&shortcut);assert(!v.gallery.dir);
    shortcut.key.key=SDLK_SPACE;event(&v,&shortcut);assert(!v.motion.paused);
    click_panel(&v,false,360,470);assert(v.gallery.dir);
    if(argc==5 && !strcmp(argv[3],"library")){
        library_click(&v,argv[2],atoi(argv[4]));
        shutdown_viewer(&v);
        return 0;
    }
    click_panel(&v,true,990,45);assert(!v.gallery.dir);
    if(argc==5 && !strcmp(argv[3],"partial")){
        push_file(argv[2]);wait_load(&v);
        assert(v.active && !v.failed_card && v.active->actor.nv>0);
        int slot=v.active->actor.slot;
        unsigned original=v.active->actor.garments;
        assert((original&3)!=3 && !(original&1) && !v.active->actor.body_masks);
        push_file(argv[4]);wait_load(&v);
        assert(v.active && v.active->source.outfit && (v.active->actor.garments&1));
        open_menu(&v,20,20);menu_choose(&v,LOOKS);menu_choose(&v,UNDO);wait_load(&v);
        assert(v.active && !v.active->source.outfit && v.active->actor.slot==slot);
        assert(!v.failed_card && v.active->actor.garments==original);
        puts("partial outfit -> try-on -> restore exact layers OK");
        shutdown_viewer(&v);
        return 0;
    }
    SDL_free(v.settings);v.settings=NULL;SDL_free(v.root);v.root=NULL;
    if(argc>5){
        select_root(&v,argv[1],false);
        push_file(argv[5]);wait_load(&v);
        assert(!v.active && strstr(v.message,"先打开角色卡"));
        SDL_free(v.root);v.root=NULL;
    }
    Uint64 start=SDL_GetTicksNS();
    push_file(argv[2]);wait_load(&v);assert(v.waiting && v.preview.n);
    Uint64 preview=SDL_GetTicksNS();
    SDL_asprintf(&v.settings,"%swindow-test.local.ini",SDL_GetBasePath());
    select_root(&v,argv[1],true);
    assert(v.loader.warming || !SDL_GetAtomicInt(&v.loader.indexing));
    char *remembered=SDL_LoadFile(v.settings,NULL);
    assert(remembered && !strcmp(remembered,argv[1]) && valid_root(remembered));
    SDL_free(remembered);
    wait_load(&v);
    if(!v.active){puts(v.message);shutdown_viewer(&v);return 1;}
    Uint64 loaded=SDL_GetTicksNS();
    printf("drop to preview submitted=%.1f, request through model submission=%.1f ms\n",
        (preview-start)/1e6,(loaded-preview)/1e6);
    assert(v.motion.current==NEUTRAL_STAND && !v.motion.automatic && !v.motion.tracking);
    menu_test(&v);
    benchmark(&v);
    if(argc==4 && !strcmp(argv[3],"wear")){
        int actions[]={WEAR_HALF,WEAR_OFF,WEAR_LAYER,WEAR_FULL,WEAR_LAYER+1,WEAR_FULL};
        int original=v.active->actor.nv;
        for(int i=0;i<6;i++){
            open_menu(&v,20,20);menu_choose(&v,LOOKS);menu_choose(&v,WEAR_PAGE);
            menu_choose(&v,actions[i]);
            Uint64 start=SDL_GetTicks();
            while(busy(&v.loader)){swap(&v);assert(SDL_GetTicks()-start<30000);SDL_Delay(2);}
            Actor *model=&v.active->actor;
            assert(!v.failed_card && v.motion.current==NEUTRAL_STAND);
            if(!i)assert(model->partial&1);
            if(i==1)assert(!model->garments && !model->body_masks);
            if(i==2)assert(model->garments==1);
            if(i==4)assert(model->wear.off==2 && !(model->garments&2));
            if(i==3 || i==5)assert(model->nv==original && !model->wear.off && !model->wear.half);
        }
        puts("clothing menu: half / off / individual / full roundtrip OK");
        shutdown_viewer(&v);return 0;
    }
    char *last=recent_selection(&v,false,NULL);
    assert(last && !strcmp(last,argv[2]));SDL_free(last);
    SDL_Event key={.type=SDL_EVENT_KEY_DOWN};
    open_gallery(&v,false,false);
    assert(v.gallery.folders && gallery_folder(&v.gallery,0));
    char *parent=SDL_strdup(v.gallery.dir);
    int cells=SDL_min(v.gallery.folders,PAGE_SIZE);
    for(int cell=0;cell<cells;cell++){
        char *child=SDL_strdup(gallery_path(&v.gallery,cell));
        click_panel(&v,true,160+264*(cell%4),260+282*(cell/4));
        assert(!strcmp(v.gallery.dir,child));
        for(int i=0;i<v.gallery.count;i++){
            char *path=v.gallery.paths[i];
            assert(!strncmp(path,child,strlen(child)) && strrchr(path,'\\')==path+strlen(child));
        }
        SDL_free(child);
        if(cell==0){key.key.key=SDLK_BACKSPACE;event(&v,&key);}
        else click_panel(&v,true,92,45);
        assert(!strcmp(parent,v.gallery.dir));
    }
    printf("library folders=%d, direct entries and parent verified\n",v.gallery.folders);
    SDL_free(parent);
    open_gallery(&v,false,true);
    assert(v.gallery.found>8 && v.render.panel && v.render.gallery);
    float distance=v.camera.distance;
    SDL_Event wheel={.type=SDL_EVENT_MOUSE_WHEEL};wheel.wheel.y=-1;event(&v,&wheel);
    assert(v.gallery.page==1 && v.camera.distance==distance);
    SDL_Event text={.type=SDL_EVENT_TEXT_INPUT};text.text.text="不存在的名字 甲";event(&v,&text);
    assert(!v.gallery.found);
    key.key.key=SDLK_BACKSPACE;event(&v,&key);assert(!strcmp(v.gallery.filter,"不存在的名字 "));
    key.key.key=SDLK_F5;event(&v,&key);assert(!v.gallery.found);
    key.key.key=SDLK_ESCAPE;event(&v,&key);
    assert(!v.gallery.dir && !v.render.panel);
    open_gallery(&v,true,true);
    assert(v.gallery.found && v.gallery.outfit);
    printf("library: wheel, search, refresh, outfits=%d\n",v.gallery.found);
    close_gallery(&v);
    Actor *a=&v.active->actor;
    for(int i=0;i<a->ns;i++)if(a->surfaces[i].kind==ACCESSORY){
        int index=a->surfaces[i].accessory;
        bool hidden[512];
        assert(a->ns<=SDL_arraysize(hidden));
        for(int j=0;j<a->ns;j++)hidden[j]=a->surfaces[j].hidden;
        toggle_accessory(a,index);
        bool covered=false;
        for(int j=0;j<a->ns;j++){
            const Surface *part=a->surfaces+j;
            if(part->kind==ACCESSORY && !part->hidden && part->hide_hair)covered=true;
        }
        for(int j=0;j<a->ns;j++){
            const Surface *part=a->surfaces+j;
            bool changed=part->kind==ACCESSORY && part->accessory==index;
            assert(part->hidden==(part->kind==HAIR?covered:(hidden[j]!=changed)));
        }
        assert(frame(&v,0));
        toggle_accessory(a,index);
        for(int j=0;j<a->ns;j++)assert(a->surfaces[j].hidden==hidden[j]);
        puts("accessory group toggled and restored");
        break;
    }
    if(argc>7){
        Camera styled=v.camera;styled.light=.9f;styled.background=1;styled.outline=true;
        camera_fit(&styled,a,v.w,v.h);
        assert(styled.outline && styled.background==1 && styled.light==.9f);
        unsigned char plain[100*100*4],lined[100*100*4];
        assert(render_frame(&v.render,a,styled,lined,100,100));
        styled.outline=false;
        assert(render_frame(&v.render,a,styled,plain,100,100) && memcmp(plain,lined,sizeof(plain)));
        for(int mode=0;mode<4;mode++){
            char *path=NULL;
            SDL_asprintf(&path,"%s-%d.png",argv[7],mode);
            Camera c=v.camera;c.background=mode;
            assert(photograph(&v.render,a,c,420,450,mode==3,path));
            assert(!save_new(path,".png",(Bytes){(void*)"x",1}));
            Source file=source_open(path);Image img={0};
            assert(image_png(&img,file.bytes,false) && img.w==420 && img.h==450);
            int clear=0,partial=0;
            for(int i=3;i<img.size;i+=4){
                clear+=img.pixels[i]==0;
                partial+=img.pixels[i]!=0 && img.pixels[i]!=255;
            }
            printf("photo %d transparent=%d edges=%d\n",mode,clear,partial);
            if(mode<3)assert(!partial && !clear);
            else assert(clear>1000 && clear<420*450-1000 && (!v.render.samples || partial));
            source_close(&file);free(img.pixels);SDL_free(path);
        }
    }
    V3 eye,p=position(a,v.motion.grip[0].end);
    Mat vp=view(v.camera,v.w,v.h,&eye);
    V3 ndc=point(vp,p);
    float depth=vp.m[3]*p.x+vp.m[7]*p.y+vp.m[11]*p.z+vp.m[15];
    SDL_Event e={.type=SDL_EVENT_MOUSE_BUTTON_DOWN};
    e.button.button=SDL_BUTTON_LEFT;
    e.button.x=(ndc.x/depth+1)*v.w/2;e.button.y=(1-ndc.y/depth)*v.h/2;
    float x=e.button.x,y=e.button.y;
    event(&v,&e);
    printf("selected limb %d\n",v.drag);
    assert(v.drag==0);
    e.type=SDL_EVENT_MOUSE_MOTION;
    e.motion.x=x-60;e.motion.y=y-30;
    event(&v,&e);
    for(int i=0;i<30;i++)assert(frame(&v,1.f/60));
    float travel=len(sub(position(a,v.motion.grip[0].end),p));
    assert(travel>.04f);
    e.type=SDL_EVENT_WINDOW_FOCUS_LOST;
    event(&v,&e);
    assert(v.drag<0 && !v.motion.grip[0].held);
    if(argc>7){
        char *path=NULL;SDL_asprintf(&path,"%s.kkpose",argv[7]);
        Motion prior=v.motion;
        for(int i=0;i<5;i++){
            Grip *g=v.motion.grip+i;g->locked=true;
            g->target=i==4?(V3){.2f,.1f,0}:add(position(a,g->end),(V3){.02f,.03f,.01f});
        }
        char *legacy=NULL;SDL_asprintf(&legacy,"%s-v1.kkpose",argv[7]);
        assert(pose_save(legacy,a,&v.motion));
        Motion check=v.motion;check.eyes=EYES_CLOSED;
        Source original=source_open(legacy);
        assert(pose_read(original.bytes,a,v.active->clips,&check) && check.eyes==EYES_MOTION);
        source_close(&original);SDL_free(legacy);
        v.motion.eyes=EYES_RIGHT;
        assert(pose_save(path,a,&v.motion) && !pose_save(path,a,&v.motion));
        v.motion=prior;
        push_file(path);wait_load(&v);
        assert(v.motion.pose && v.motion.paused && v.motion.grip[4].locked && v.can_undo);
        assert(v.motion.eyes==EYES_RIGHT);
        for(int i=0;i<5;i++)assert(v.motion.grip[i].locked && v.motion.grip[i].mix==1);
        V3 wrist=position(a,v.motion.grip[0].end);
        restore_pose(&v);assert(!v.motion.grip[0].locked);
        push_file(path);wait_load(&v);
        assert(len(sub(wrist,position(a,v.motion.grip[0].end)))<.00001f);
        restore_pose(&v);
        assert(!pose_read((Bytes){(void*)"bad",3},a,v.active->clips,&v.motion));
        SDL_free(path);puts("pose five locks, restore and undo OK");
    }
    if(argc>9){
        push_file(argv[8]);wait_load(&v);
        assert(v.motion.external && duration(&v)>0);
        float seconds=duration(&v);
        open_menu(&v,25,35);menu_choose(&v,MOTIONS);
        assert(!v.vmd.travel);menu_choose(&v,VMD_TRAVEL);assert(v.vmd.travel);
        assert(frame(&v,1.f/60));
        int root=bone(a,"cf_j_root");
        assert(root>=0 && len(sub(sub(a->bones[root].pose.t,a->bones[root].rest.t),
            vmd_offset(&v.vmd,v.motion.time)))<.0001f);
        push_file(argv[9]);wait_load(&v);
        assert(v.motion.external && duration(&v)==seconds);
        for(int i=0;i<60;i++)assert(frame(&v,1.f/60));
        char *capture=NULL;SDL_asprintf(&capture,"%s-vmd.png",argv[7]);
        assert(photograph(&v.render,a,v.camera,420,450,false,capture));
        SDL_free(capture);
        choose_clip(&v.motion,0,true);assert(!v.motion.external);
        puts("VMD drop, reject camera, return to idle OK");
    }
    if(argc>11){
        push_file(argv[10]);wait_load(&v);
        assert(v.motion.pose && v.motion.grip[3].locked && v.motion.paused);
        V3 end=position(a,v.motion.grip[1].end);
        assert(len(end)<3);
        push_file(argv[11]);wait_load(&v);
        assert(v.motion.grip[3].locked && len(sub(position(a,v.motion.grip[1].end),end))<.001f);
        restore_pose(&v);
        assert(!v.motion.pose);
        puts("Studio IK standing pose, FK rejection and undo OK");
    }
    if(v.motion.current==NEUTRAL_STAND)choose_clip(&v.motion,0,false);
    open_menu(&v,20,50);menu_choose(&v,MOTIONS);menu_choose(&v,PLAYBACK);
    menu_choose(&v,TIMELINE);assert(v.timeline && !v.menu.page);
    SDL_Event down={.type=SDL_EVENT_MOUSE_BUTTON_DOWN};down.button.button=SDL_BUTTON_LEFT;
    down.button.x=.28f*v.w;down.button.y=.95f*v.h;event(&v,&down);
    assert(v.seeking && v.motion.paused);
    key.key.key=SDLK_I;event(&v,&key);
    SDL_Event move={.type=SDL_EVENT_MOUSE_MOTION};move.motion.x=.72f*v.w;event(&v,&move);
    down.type=SDL_EVENT_MOUSE_BUTTON_UP;event(&v,&down);
    click_ui(&v,SDL_BUTTON_RIGHT,20,50);menu_choose(&v,MOTIONS);menu_choose(&v,PLAYBACK);
    menu_choose(&v,STEP);menu_choose(&v,PREVIOUS_FRAME);menu_choose(&v,MARK_OUT);
    assert(frame(&v,.016f) && fabsf(v.render.mark_in-.25f)<.001f && fabsf(v.render.mark_out-.75f)<.001f);
    key.key.key=SDLK_SPACE;event(&v,&key);
    assert(frame(&v,.016f) && v.render.progress<.3f);
    open_menu(&v,20,50);menu_choose(&v,MOTIONS);menu_choose(&v,PLAYBACK);menu_choose(&v,MARK_CLEAR);
    assert(!v.motion.loop_end && !v.motion.loop_start);
    key.key.key=SDLK_ESCAPE;event(&v,&key);
    assert(!v.timeline && !v.motion.loop_end && !v.seeking);
    puts("timeline 25% to 75% and loop wrap OK");
    if(argc>7){
        assert(desktop_open(&v.desktop,true));
        assert(frame(&v,0) && v.desktop.hwnd && !IsWindowVisible(v.desktop.hwnd));
        assert(v.desktop.pixels[3]==0 && v.desktop.depth);
        assert(desktop_option(&v.desktop,true) && desktop_option(&v.desktop,false));
        LONG_PTR ex=GetWindowLongPtrW(v.desktop.hwnd,GWL_EXSTYLE);
        assert((ex&WS_EX_TOPMOST) && (ex&WS_EX_TRANSPARENT));
        key.key.key=SDLK_F8;event(&v,&key);
        assert(!v.desktop.hwnd && !v.desktop.depth && frame(&v,0));
        assert(desktop_open(&v.desktop,true) && desktop_update(&v.desktop,&v.render,a,v.camera));
        SendMessageW(v.desktop.hwnd,WM_CLOSE,0,0);
        assert(frame(&v,0) && !v.desktop.hwnd);
        puts("layered window upload, style switches and recovery OK");
    }
    float t=v.motion.time;
    v.camera.yaw=.32f;
    int target=argc>3?atoi(argv[3]):2;
    dress(&v,1);dress(&v,0);dress(&v,target);wait_load(&v);
    assert(v.active->actor.slot==target && v.camera.yaw==.32f && v.motion.time>t);
    Candidate *saved=v.active;
    push_file("does-not-exist.png");wait_load(&v);
    assert(v.active==saved);
    printf("drop -> grip %.3f -> focus loss -> slot %d -> failed drop retained OK\n",travel,v.active->actor.slot);
    if(argc>5){
        int count=saved->actor.ns;
        push_file(argv[5]);wait_load(&v);
        assert(v.active && v.active->source.outfit && !strcmp(v.active->source.outfit,argv[5]));
        assert(v.active->actor.slot==target && !strcmp(v.active->source.card,argv[2]));
        last=recent_selection(&v,true,NULL);
        assert(last && !strcmp(last,argv[5]));SDL_free(last);
        printf("try-on surfaces=%d",v.active->actor.ns);
        if(argc>6){
            push_file(argv[6]);wait_load(&v);
            assert(v.active && v.active->source.outfit && !v.failed_card);
            assert(!strcmp(v.active->source.outfit,argv[6]) && v.active->actor.slot==target);
        }
        dress(&v,target);wait_load(&v);
        assert(!v.failed_card && !v.active->source.outfit && v.active->actor.ns==count && v.active->actor.slot==target);
        printf(" restored=%d OK\n",count);
    }
    int cycles=argc>4?atoi(argv[4]):0;
    if(cycles<0){
        int slots=v.active->actor.slots,accepted=0,rejected=0;
        choose_clip(&v.motion,0,false);
        for(int i=0;i<slots;i++){
            Candidate *before=v.active;
            float time=v.motion.time;
            dress(&v,i);wait_load(&v);
            assert(v.camera.yaw==.32f && v.motion.time>time);
            if(v.failed_card){
                assert(before==v.active && v.failed_slot==i && v.failed_count==slots);
                rejected++;
            }else{
                assert(v.active->actor.slot==i);
                unsigned char pixels[160*220*4];
                Camera cam=v.camera;cam.background=3;
                assert(render_frame(&v.render,&v.active->actor,cam,pixels,160,220));
                int visible=0;
                for(int k=3;k<sizeof(pixels);k+=4)visible+=pixels[k]>0;
                assert(visible>400 && visible<160*220-400);
                accepted++;
            }
        }
        printf("all %d slots: GPU snapshots=%d retained=%d\n",slots,accepted,rejected);
    }
    for(int i=1;i<=cycles;i++){
        int slot=i%2?0:target;
        dress(&v,slot);wait_load(&v);
        assert(v.active->actor.slot==slot);
        if(i%5==0){
            SDL_WaitForGPUIdle(v.render.gpu);
            PROCESS_MEMORY_COUNTERS_EX stats={0};
            if(GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&stats,sizeof(stats)))
                printf("cycle=%d workingMiB=%zu commitMiB=%zu gpuLocalMiB=%lld\n",i,stats.WorkingSetSize>>20,stats.PrivateUsage>>20,local_budget());
            fflush(stdout);
        }
    }
    if(cycles>0){
        for(int i=0;i<600;i++)assert(frame(&v,1.f/60));
        assert(!busy(&v.loader) && !v.loader.thread);
        SDL_WaitForGPUIdle(v.render.gpu);
        printf("idle gpuLocalMiB=%lld, jobs=0\n",local_budget());
    }
    prepare_index(&v.loader,argv[1]);
    shutdown_viewer(&v);
    assert(!v.loader.warming && !SDL_GetAtomicInt(&v.loader.indexing));
    return 0;
}
