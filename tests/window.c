#define KKS_WINDOW_TEST
#undef NDEBUG
#include <assert.h>
#include "../src/viewer.c"
#include <miniz.h>
#include <psapi.h>
#include "budget.h"

// A second GPU backend can be exercising another card at the same time.
// Give each process its own settings and recent-selection sidecars.
static char *test_settings;
static void remove_test_settings(void){
    const char *suffix[]={"",".language",".recent",".outfit"};
    for(int i=0;i<SDL_arraysize(suffix);i++){
        char *path=NULL;
        SDL_asprintf(&path,"%s%s",test_settings,suffix[i]);
        if(path)SDL_RemovePath(path);
        SDL_free(path);
    }
    SDL_free(test_settings);
}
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
        play(a,&v->motion,v->active->clips,1.f/60);
        assert(render_frame(&v->render,a,v->camera,pixels,w,h));
        if(i>=0)ns[i]=SDL_GetTicksNS()-start;
    }
    qsort(ns,120,sizeof(Uint64),by_elapsed);
    printf("640x880 update + GPU + synchronous readback, 120 frames p50=%.3f p95=%.3f max=%.3f ms\n",
           ns[59]/1e6,ns[113]/1e6,ns[119]/1e6);
    v->motion=saved;play(a,&v->motion,v->active->clips,0);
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
static void back_page(Viewer *v){
    int to=v->menu.parent;
    click_ui(v,SDL_BUTTON_LEFT,v->menu.x+18,v->menu.y+24);
    assert(to && v->menu.page==to);
}
// Compare the same simulation ticks with and without a pointer sweep.
// Send a whole stroke as one event to exercise coalesced OS input.
static void hover_test(Viewer *v){
    Actor *a=&v->active->actor;
    Mat *control=malloc(a->nb*sizeof(Mat));
    assert(control);
    int changed=0,hair=0,skirt=0;
    enum { STILL, HELD, ORBIT, PAN, MENU_OPEN, DISABLED, HOVER };
    Camera camera=v->camera;
    for(int pass=STILL;pass<=HOVER;pass++){
        reset_dynamics(a);
        Motion m=motion_start(a);
        m.blink=false;
        for(int k=0;k<8;k++)motion_update(a,&m,NULL,1.f/60);
        v->motion=m;
        if(pass){
            v->motion.physics=pass!=DISABLED;
            bool drag=pass==ORBIT || pass==PAN;
            SDL_Event button={.type=SDL_EVENT_MOUSE_BUTTON_DOWN};
            button.button.button=pass==ORBIT?SDL_BUTTON_LEFT:SDL_BUTTON_RIGHT;
            button.button.x=v->w*.2f;
            button.button.y=v->h*.5f;
            if(drag)event(v,&button);
            if(pass==MENU_OPEN)toggle_menu(v,button.button.x,button.button.y);
            for(int y=0;y<v->h;y+=14){
                SDL_Event e={.type=SDL_EVENT_MOUSE_MOTION};
                e.motion.x=.8f*v->w;e.motion.y=(float)y;e.motion.xrel=.6f*v->w;
                e.motion.state=pass==HELD?SDL_BUTTON_MMASK:drag?SDL_BUTTON_MASK(button.button.button):0;
                event(v,&e);
            }
            if(drag){
                assert(pass==PAN?v->pan:v->orbit);
                button.type=SDL_EVENT_MOUSE_BUTTON_UP;
                button.button.x=v->w*.8f;
                event(v,&button);
            }
            if(pass==MENU_OPEN)toggle_menu(v,button.button.x,button.button.y);
            assert(!v->menu.page && !v->orbit && !v->right_down);
            v->camera=camera;
            v->motion.physics=true;
        }
        for(int k=0;k<3;k++)motion_update(a,&v->motion,NULL,1.f/60);
        for(int i=0;i<a->nb;i++){
            Bone *b=a->bones+i;
            if(!pass){control[i]=b->world;continue;}
            float delta=len(sub(position(a,i),column(control[i],3)));
            if(pass!=HOVER || i==v->motion.hips || i==v->motion.chest)assert(delta<1e-6f);
            if(pass==HOVER && b->dynamic && b->weighted && delta>1e-5f){
                changed++;
                if(SDL_strcasestr(b->name,"hair"))hair++;
                if(SDL_strcasestr(b->name,"skirt") || strstr(b->name,"_sk_"))skirt++;
            }
        }
        for(int j=0;j<4;j++){
            Limb limb=v->motion.limbs[j];
            int chain[]={limb.top,limb.mid,limb.end};
            for(int k=0;k<3;k++)if(chain[k]>=0)
                assert(!memcmp(&control[chain[k]],&a->bones[chain[k]].world,sizeof(Mat)));
        }
    }
    printf("hover slot=%d moved=%d hair=%d skirt=%d blocked=0 limbs=0\n",a->slot,changed,hair,skirt);
    assert(changed>0);
    free(control);
}
static void gesture_test(Viewer *v){
    Camera saved=v->camera;
    SDL_Event e={.type=SDL_EVENT_MOUSE_BUTTON_DOWN};
    e.button.button=SDL_BUTTON_RIGHT;e.button.x=380;e.button.y=120;event(v,&e);
    assert(v->right_down && !v->menu.page);
    SDL_Event move={.type=SDL_EVENT_MOUSE_MOTION};move.motion.x=384;move.motion.y=120;event(v,&move);
    assert(!v->pan && !v->menu.page);
    move.motion.x=413;move.motion.y=94;event(v,&move);
    assert(v->pan && !v->menu.page);
    V3 wanted=sub(saved.target,camera_plane(saved,33,-26,saved.distance,v->w,v->h));
    assert(len(sub(wanted,v->camera.target))<.00001f);
    e.type=SDL_EVENT_MOUSE_BUTTON_UP;event(v,&e);
    assert(!v->right_down && !v->menu.page && len(sub(saved.target,v->camera.target))<.00001f);
    e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;event(v,&e);
    SDL_Event lost={.type=SDL_EVENT_WINDOW_FOCUS_LOST};event(v,&lost);
    e.type=SDL_EVENT_MOUSE_BUTTON_UP;event(v,&e);assert(!v->menu.page);
    e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;event(v,&e);
    e.button.x+=29;e.type=SDL_EVENT_MOUSE_BUTTON_UP;event(v,&e);
    assert(!v->menu.page && len(sub(saved.target,v->camera.target))>.01f);
    v->camera=saved;
    e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;e.button.button=SDL_BUTTON_MIDDLE;event(v,&e);
    event(v,&move);e.type=SDL_EVENT_MOUSE_BUTTON_UP;event(v,&e);
    assert(!v->pan && !v->orbit && len(sub(v->camera.target,saved.target))<1e-6f);
    puts("right drag pan, click slop, release-only travel and focus loss OK");
}
// Measure the rendered silhouette in window coordinates. The menu has its
// own composite pass and must stay the same size while the scene stretches.
static SDL_Point scene_size(Viewer *v,int w,int h){
    assert(SDL_SetWindowSize(v->window,w,h) && SDL_SyncWindow(v->window));
    assert(frame(v,0) && v->w==w && v->h==h && v->menu.page==CAMERA);
    assert(fabsf(v->render.overlay_rect.w*w-(MENU_W+3))<.01f);
    Camera cam=v->camera;cam.transparent=true;
    Uint8 *pixels=malloc(w*h*4);
    assert(pixels && render_frame(&v->render,&v->active->actor,cam,pixels,w,h));
    int left=w,right=-1,top=h,bottom=-1;
    for(int y=0;y<h;y++)for(int x=0;x<w;x++)if(pixels[4*(y*w+x)+3]>=128){
        left=SDL_min(left,x);right=SDL_max(right,x);
        top=SDL_min(top,y);bottom=SDL_max(bottom,y);
    }
    free(pixels);
    assert(right>left && bottom>top);
    return (SDL_Point){right-left+1,bottom-top+1};
}
static void stretch_test(Viewer *v){
    int w=v->w,h=v->h;
    assert(v->camera.stretch_aspect==0);
    SDL_Point base=scene_size(v,480,480);
    menu_choose(v,STRETCH_VIEW);
    assert(v->camera.stretch_aspect==1);
    SDL_Point tall=scene_size(v,480,720);
    SDL_Point wide=scene_size(v,720,480);
    assert(abs(tall.x-base.x)<=3 && fabsf(tall.y-1.5f*base.y)<=3);
    assert(abs(wide.y-base.y)<=3 && fabsf(wide.x-1.5f*base.x)<=3);
    menu_choose(v,STRETCH_VIEW);
    SDL_Point normal=scene_size(v,720,480);
    assert(abs(normal.x-base.x)<=3 && abs(normal.y-base.y)<=3);
    menu_choose(v,STRETCH_VIEW);
    menu_choose(v,RESET_CAMERA);
    assert(v->camera.stretch_aspect==1.5f);
    menu_choose(v,STRETCH_VIEW);
    assert(SDL_SetWindowSize(v->window,w,h) && SDL_SyncWindow(v->window) && frame(v,0));
    printf("resize: base=%dx%d tall=%dx%d wide=%dx%d restored=%dx%d\n",
           base.x,base.y,tall.x,tall.y,wide.x,wide.y,normal.x,normal.y);
}
static void camera_test(Viewer *v){
    menu_choose(v,CAMERA);
    Menu *m=&v->menu;
    Camera saved=v->camera;
    assert(v->camera.background==0x36393fu);
    stretch_test(v);
    for(int i=0;i<m->count;i++){
        MenuEntry *r=m->rows+i;
        if(!r->value)continue;
        SDL_Event e={.type=SDL_EVENT_MOUSE_BUTTON_DOWN};
        e.button.button=SDL_BUTTON_LEFT;e.button.x=m->x+92;e.button.y=m->y+MENU_TOP+i*MENU_ROW+18;
        event(v,&e);
        assert(menu_dragging(m) && r->value && fabsf(*r->value-r->min)<.001f);
        SDL_Event move={.type=SDL_EVENT_MOUSE_MOTION};move.motion.x=m->x+150;move.motion.y=m->y;
        event(v,&move);
        assert(fabsf(*r->value-(r->min+r->max)*.5f)<.001f);
        e.type=SDL_EVENT_MOUSE_BUTTON_UP;e.button.x=m->x+350;event(v,&e);
        assert(!menu_dragging(m) && fabsf(*r->value-r->max)<.001f && m->page==CAMERA);
    }
    menu_choose(v,RESET_CAMERA);assert(v->camera.fov==23 && v->camera.light>1.5f);
    menu_choose(v,RESET_LIGHT);assert(v->camera.light==1 && m->page==CAMERA);
    menu_choose(v,BACKGROUND);
    assert(m->color && m->h<=380);
    click_ui(v,SDL_BUTTON_LEFT,m->x+16,m->y+62);assert(*m->color==0xffffff);
    click_ui(v,SDL_BUTTON_LEFT,m->x+143,m->y+215);
    click_ui(v,SDL_BUTTON_LEFT,m->x+270,m->y+62);assert(*m->color==0x00ffff);
    click_ui(v,SDL_BUTTON_LEFT,m->x+255,m->y+250);assert(*m->color==0x01ffff);
    click_ui(v,SDL_BUTTON_LEFT,m->x+59,m->y+282);assert(*m->color==0x01feff);
    click_ui(v,SDL_BUTTON_LEFT,m->x+81,m->y+314);assert(*m->color==0x01fe00);
    click_ui(v,SDL_BUTTON_LEFT,m->x+100,m->y+192);assert(*m->color==0);
    click_ui(v,SDL_BUTTON_RIGHT,15,15);click_ui(v,SDL_BUTTON_RIGHT,20,20);
    assert(m->page==BACKGROUND && *m->color==0);
    click_ui(v,SDL_BUTTON_LEFT,m->x+120,m->y+350);assert(*m->color==0x36393f);
    back_page(v);assert(m->page==CAMERA);
    v->camera=saved;
    back_page(v);
    puts("HSV, RGB channels, exact black and reset OK");
    puts("camera drag bounds, brightness and independent resets OK");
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
        menu_choose(v,MOTIONS);assert(v->menu.page==MOTIONS && v->menu.count==4);
        assert(!wcscmp(v->menu.rows[0].label,L"默认姿势") && v->menu.rows[0].on);
        assert(!wcscmp(v->menu.rows[1].label,L"基本姿势"));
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
        assert(v->menu.page==EYE_POSES);menu_choose(v,EYE_MODE+EYES_MOTION);
        assert(v->motion.eyes==EYES_MOTION);
        back_page(v);menu_choose(v,STANDS);
        assert(v->menu.count==STAND_COUNT && v->menu.visible<v->menu.count);
        SDL_Event wheel={.type=SDL_EVENT_MOUSE_WHEEL};wheel.wheel.y=-20;
        wheel.wheel.mouse_x=v->menu.x+30;wheel.wheel.mouse_y=v->menu.y+90;
        event(v,&wheel);assert(frame(v,0));
        assert(v->menu.scroll==STAND_COUNT-v->menu.visible);
        menu_choose(v,CLIP+39);
        assert(v->menu.page==STANDS && v->motion.current==39 && v->menu.rows[39].on);
        assert(frame(v,1.f/60));
        assert(!v->motion.cut && v->motion.time==0);
        assert(fabsf(position(a,v->motion.limbs[0].end).y-position(a,v->motion.limbs[0].top).y)>.05f);
        int scroll=v->menu.scroll;
        click_ui(v,SDL_BUTTON_RIGHT,50,60);
        assert(!v->menu.page);
        click_ui(v,SDL_BUTTON_RIGHT,50,60);
        assert(v->menu.page==STANDS && v->menu.scroll==scroll);
        back_page(v);menu_choose(v,CLIP+DEFAULT_POSE);
        assert(v->menu.page==MOTIONS && v->motion.current==DEFAULT_POSE && v->menu.rows[0].on);
        assert(frame(v,1.f/60));
        assert(!v->motion.cut && v->motion.time==0);
        for(int j=0;j<2;j++){
            Limb arm=v->motion.limbs[j];
            V3 span=sub(position(a,arm.end),position(a,arm.top));
            assert(fabsf(span.x)>.25f && fabsf(span.y)<.05f);
        }
        puts("basic poses -> default T-pose OK");
        back_page(v);camera_test(v);
        menu_choose(v,LOOKS);assert(v->menu.page==LOOKS);
        menu_draw(&v->menu,&v->render,420,400);
        assert(v->menu.h<=380);
    }
    int page=v->menu.page;
    click_ui(v,SDL_BUTTON_LEFT,0,0);
    assert(v->menu.page==page && !v->orbit);
    SDL_Event lost={.type=SDL_EVENT_WINDOW_FOCUS_LOST};event(v,&lost);
    assert(v->menu.page==page);
    if(v->menu.parent)back_page(v);
    click_ui(v,SDL_BUTTON_RIGHT,0,0);
    assert(!v->menu.page && !v->render.overlay);
    puts("persistent menu, language, scroll restore, focus loss and outside clicks OK");
}
static void library_pick(Viewer *v,const char *target){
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
    printf("library clicks=%d page turns=%d\n",depth,pages);
}
static void library_click(Viewer *v,const char *target,int slot){
    library_pick(v,target);
    assert(v->active && !SDL_strcasecmp(v->active->source.card,target));
    int first=v->active->actor.slot;
    assert(first==v->active->source.slot && v->active->actor.nv>0);
    click_ui(v,SDL_BUTTON_RIGHT,30,30);menu_choose(v,LOOKS);
    assert(v->menu.rows[first].on);
    menu_choose(v,SLOT+slot);
    wait_load(v);
    assert(!v->failed_card && v->active->actor.slot==slot && frame(v,1.f/60));
    assert(v->menu.page==LOOKS && v->menu.rows[slot].on);
    printf("first=%d menu slot=%d vertices=%d\n",first,slot,v->active->actor.nv);
}
// Use the renderer's final parent chain, independent of the card's declared
// accessory category. Bone indices change when the new outfit adds joints.
static uint32_t head_signature(const Actor *a){
    uint32_t hash=0;
    int props=0;
    for(int i=0;i<a->ns;i++){
        const Surface *s=&a->surfaces[i];
        if(s->kind==BODY || s->kind==CLOTH)continue;
        if(s->kind==ACCESSORY){
            int j=s->renderer;
            while(j>=0 && strcmp(a->bones[j].name,"cf_j_head") && strcmp(a->bones[j].name,"cf_s_head"))
                j=a->bones[j].parent;
            if(j<0)continue;
            assert(s->accessory<ACCESSORY_SLOTS);
            props++;
        }
        int fields[]={s->kind,s->shader,s->accessory,s->category,s->hidden,s->mesh.nv,s->mesh.ni,s->tex.w,s->tex.h};
        hash=(uint32_t)mz_crc32(hash,(const void*)fields,sizeof(fields));
        hash=(uint32_t)mz_crc32(hash,(const void*)s->colors,sizeof(s->colors));
        hash=(uint32_t)mz_crc32(hash,(const void*)&a->bones[s->renderer].path,sizeof(uint32_t));
        if(s->tex.pixels)hash=(uint32_t)mz_crc32(hash,s->tex.pixels,s->tex.size);
    }
    printf("head signature %08x, accessory surfaces %d\n",hash,props);
    return hash;
}
static bool prop_visible(const Actor *a,int slot){
    for(int i=0;i<a->ns;i++){
        const Surface *s=&a->surfaces[i];
        if(s->kind==ACCESSORY && s->accessory==slot && !s->hidden)return true;
    }
    return false;
}
static void try_on_test(Viewer *v,const char *outfit){
    int slot=v->active->actor.slot,ns=v->active->actor.ns;
    uint32_t head=head_signature(&v->active->actor);
    v->camera.yaw=.32f;
    SDL_Event key={.type=SDL_EVENT_KEY_DOWN};
    key.key.key=SDLK_F3;event(v,&key);
    assert(v->gallery.dir && v->gallery.outfit);
    if(SDL_strncasecmp(outfit,v->gallery.dir,strlen(v->gallery.dir))){
        key.key.key=SDLK_TAB;event(v,&key);
        assert(v->gallery.dir && v->gallery.outfit && v->gallery.defaults);
    }
    library_pick(v,outfit);
    assert(!v->failed_card && v->active->source.outfit && !SDL_strcasecmp(v->active->source.outfit,outfit));
    assert(v->active->actor.slot==slot && v->camera.yaw==.32f && head_signature(&v->active->actor)==head);
    // A character PNG chosen in the outfit dialog must not start a load.
    const char *wrong[]={v->active->source.card,NULL};
    int serial=SDL_GetAtomicInt(&v->loader.serial);
    chosen((void*)PICK_OUTFIT,wrong,0);wait_load(v);
    assert(SDL_GetAtomicInt(&v->loader.serial)==serial && v->active->source.outfit);
    // Recheck the type on the worker as well, for a file that changed
    // between preview and mapping. Keep both the outfit and its GPU model.
    Candidate *saved=v->active;
    enqueue(v,saved->source.card,slot,saved->source.card);wait_load(v);
    assert(v->active==saved && v->failed_outfit && !v->failed_count && frame(v,0));
    click_ui(v,SDL_BUTTON_RIGHT,20,20);menu_choose(v,LOOKS);
    Actor *a=&v->active->actor;
    for(int i=0;i<a->ns;i++){
        int id=a->surfaces[i].accessory;
        if(id<0 || id>=ACCESSORY_SLOTS || !prop_visible(a,id) || !prop_visible(a,id+ACCESSORY_SLOTS))continue;
        menu_choose(v,PROPS);
        menu_choose(v,ITEM+ACCESSORY_SLOTS+id);
        assert(prop_visible(a,id) && !prop_visible(a,id+ACCESSORY_SLOTS));
        menu_choose(v,ITEM+ACCESSORY_SLOTS+id);
        menu_choose(v,ITEM+id);
        assert(!prop_visible(a,id) && prop_visible(a,id+ACCESSORY_SLOTS));
        menu_choose(v,ITEM+id);
        back_page(v);
        printf("independent accessory toggles in shared slot %d OK\n",id);
        break;
    }
    menu_choose(v,WEAR_PAGE);menu_choose(v,WEAR_HALF);wait_load(v);
    assert(!v->failed_card && v->active->source.outfit && v->active->source.wear.half==ALL_LAYERS);
    assert(head_signature(&v->active->actor)==head);
    back_page(v);menu_choose(v,UNDO);wait_load(v);
    assert(!v->failed_card && !v->active->source.outfit && v->active->actor.slot==slot);
    assert(v->active->actor.ns==ns && head_signature(&v->active->actor)==head);
    assert(v->menu.page==LOOKS && v->menu.rows[slot].on && v->camera.yaw==.32f);
    const char *selected[]={outfit,NULL};
    chosen((void*)PICK_OUTFIT,selected,0);wait_load(v);
    assert(!v->failed_card && v->active->source.outfit && !strcmp(v->active->source.outfit,outfit));
    assert(head_signature(&v->active->actor)==head && v->menu.page==LOOKS);
    puts("try-on -> layer change -> restore: head and camera preserved");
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
    assert(welcome_hit(true,false,560,470)==START_NONE);
    assert(welcome_hit(true,false,756,470)==START_FOLDER);
    assert(welcome_hit(true,true,560,470)==START_CARD);
    assert(welcome_hit(false,false,12,13)==START_NONE);
    assert(welcome_hit(false,false,1000,52)==START_LANGUAGE);
    assert(welcome_hit(true,false,1000,52)==START_LANGUAGE);
    SDL_asprintf(&test_settings,"%swindow-test-%lu.local.ini",SDL_GetBasePath(),GetCurrentProcessId());
    assert(test_settings && atexit(remove_test_settings)==0);
    v.settings=SDL_strdup(test_settings);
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
    click_panel(&v,false,560,470);assert(!v.menu.page);
    SDL_Event shortcut={.type=SDL_EVENT_KEY_DOWN};
    shortcut.key.key=SDLK_F2;event(&v,&shortcut);assert(!v.gallery.dir);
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
        click_ui(&v,SDL_BUTTON_RIGHT,20,20);menu_choose(&v,LOOKS);menu_choose(&v,UNDO);wait_load(&v);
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
    v.settings=SDL_strdup(test_settings);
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
    assert(v.motion.current==DEFAULT_POSE);
    if(argc==5 && !strcmp(argv[3],"try-on")){
        try_on_test(&v,argv[4]);
        shutdown_viewer(&v);return 0;
    }
    if(argc==4 && !strcmp(argv[3],"hover")){
        hover_test(&v);
        if(v.active->actor.slots>4){
            dress(&v,4);wait_load(&v);
            assert(v.active->actor.slot==4);
            hover_test(&v);
        }
        shutdown_viewer(&v);return 0;
    }
    gesture_test(&v);menu_test(&v);
    benchmark(&v);
    if((argc==4 || argc==5) && !strcmp(argv[3],"wear")){
        click_ui(&v,SDL_BUTTON_RIGHT,20,20);menu_choose(&v,LOOKS);
        if(argc==5){
            int slot=atoi(argv[4]);
            assert(slot>=0 && slot<v.active->actor.slots);
            menu_choose(&v,SLOT+slot);wait_load(&v);
            assert(!v.failed_card && v.active->actor.slot==slot && v.menu.page==LOOKS);
        }
        // One-piece outfits may have no separate bottom. Exercise layers
        // that actually loaded and still have controls with everything off.
        const Actor *initial=&v.active->actor;
        unsigned loaded=initial->configured & initial->garments;
        int first=-1,second=-1;
        for(int i=0;i<LAYER_COUNT;i++)if(loaded&(1u<<i)){
            if(first<0)first=i;
            else{second=i;break;}
        }
        if(second<0){
            fputs("The clothing menu test needs two loaded layers.\n",stderr);
            shutdown_viewer(&v);return 2;
        }
        unsigned one=1u<<first,two=1u<<second,half=initial->has_half;
        unsigned remaining=ALL_LAYERS&~(one|two);
        int actions[]={WEAR_HALF,WEAR_OFF,WEAR_LAYER+first,WEAR_FULL,WEAR_LAYER+second,WEAR_FULL};
        int original=initial->nv;
        menu_choose(&v,WEAR_PAGE);
        for(int i=0;i<6;i++){
            menu_choose(&v,actions[i]);
            Uint64 start=SDL_GetTicks();
            while(busy(&v.loader)){swap(&v);assert(SDL_GetTicks()-start<30000);SDL_Delay(2);}
            assert(v.menu.page==WEAR_PAGE);
            Actor *model=&v.active->actor;
            assert(!v.failed_card && v.motion.current==DEFAULT_POSE);
            if(!i){
                assert(model->wear.half==ALL_LAYERS && !model->wear.off);
                if(half&one)assert(model->partial&one);
            }
            if(i==1)assert(!model->garments && !model->body_masks);
            if(i==2)assert(model->garments==one && model->wear.off==(ALL_LAYERS&~one));
            if(i==4){
                if(half&two)assert(model->wear.half==two && (model->partial&two));
                else assert(model->wear.off==two && !(model->garments&two));
            }
            if(i==3 || i==5)assert(model->nv==original && !model->wear.off && !model->wear.half);
        }
        menu_choose(&v,WEAR_OFF);
        menu_choose(&v,WEAR_LAYER+first);
        menu_choose(&v,WEAR_LAYER+second);
        assert(changing_wear(&v) && v.requested_wear.off==remaining);
        wait_load(&v);
        assert(!changing_wear(&v) && v.menu.page==WEAR_PAGE);
        assert(v.active->actor.wear.off==remaining);
        menu_choose(&v,WEAR_FULL);wait_load(&v);
        assert(v.active->actor.nv==original);
        puts("clothing menu: half / off / individual / full / rapid edits OK");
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
    float t=v.motion.time;
    v.camera.yaw=.32f;
    int target=argc>3?atoi(argv[3]):2;
    click_ui(&v,SDL_BUTTON_RIGHT,26,42);menu_choose(&v,LOOKS);
    menu_choose(&v,SLOT+1);menu_choose(&v,SLOT);menu_choose(&v,SLOT+target);wait_load(&v);
    assert(v.menu.page==LOOKS && v.menu.rows[target].on);
    assert(v.active->actor.slot==target && v.camera.yaw==.32f && v.motion.time>t);
    Candidate *saved=v.active;
    push_file("does-not-exist.png");wait_load(&v);
    assert(v.active==saved && v.menu.page==LOOKS);
    back_page(&v);click_ui(&v,SDL_BUTTON_RIGHT,10,10);
    printf("drop -> slot %d -> failed drop retained OK\n",v.active->actor.slot);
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
        choose_clip(&v.motion,0);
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
                Camera cam=v.camera;cam.transparent=true;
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
