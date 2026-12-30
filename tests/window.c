#define KKS_WINDOW_TEST
#undef NDEBUG
#include <assert.h>
#include "../src/viewer.c"

static void wait_load(Viewer *v){
    Uint64 start=SDL_GetTicks();
    for(;;){
        assert(frame(v,1.f/60));
        if(!busy(&v->loader))break;
        assert(SDL_GetTicks()-start<30000);
        SDL_Delay(3);
    }
}
static void push_file(const char *path){
    SDL_Event e={.type=SDL_EVENT_DROP_FILE};
    e.drop.data=path;
    assert(SDL_PushEvent(&e));
}
int main(int argc,char **argv){
    if(argc<3)return 2;
    Viewer v={0};
    if(!initialize(&v,true)){fprintf(stderr,"%s\n",SDL_GetError());return 1;}
    printf("window %s\n",SDL_GetGPUDeviceDriver(v.render.gpu));
    assert(frame(&v,0));
    select_root(&v,"missing",false);assert(!v.root);
    push_file(argv[2]);wait_load(&v);assert(v.waiting);
    select_root(&v,argv[1],false);
    wait_load(&v);
    if(!v.active){puts(v.message);shutdown_viewer(&v);return 1;}
    Actor *a=&v.active->actor;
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
    float t=v.motion.time;
    v.camera.yaw=.32f;
    dress(&v,1);dress(&v,0);dress(&v,2);wait_load(&v);
    assert(v.active->actor.slot==2 && v.camera.yaw==.32f && v.motion.time>t);
    Candidate *saved=v.active;
    push_file("does-not-exist.png");wait_load(&v);
    assert(v.active==saved);
    printf("drop -> grip %.3f -> focus loss -> slot %d -> failed drop retained OK\n",travel,v.active->actor.slot);
    shutdown_viewer(&v);
    return 0;
}
