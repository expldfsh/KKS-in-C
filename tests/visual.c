#include "render.h"
#include "menu.h"
#include "clip.h"
#include "loader.h"
#include <miniz.h>
#include "batch.h"
#include <SDL3/SDL_main.h>

static bool block_rows(Render *r){
    // A cursor offset projected back to the window must land on the same
    // pixel even when the projection is narrower or wider than the window.
    const float aspects[]={0,.75f,2};
    for(int j=0;j<SDL_arraysize(aspects);j++)for(int i=-1;i<=1;i++){
        Camera cam=camera_default();cam.yaw=i*1.3f;cam.pitch=i*.61f;
        cam.stretch_aspect=aspects[j];
        V3 eye,delta=camera_plane(cam,37,-19,cam.distance,640,480);
        Mat proj=view(cam,640,480,&eye);
        V3 p=add(cam.target,delta);
        V3 ndc=mul(add(dir(proj,p),column(proj,3)),1/cam.distance);
        if((!i && delta.x>=0) || fabsf(ndc.x*320-37)>.001f || fabsf(ndc.y*240-19)>.001f)return false;
    }
    // With a short row pitch, copying pixel rows instead of BC block rows
    // reads beyond the supplied bytes. Verify both rows survive GPU upload.
    uint8_t bc[16]={0,248,0,0,0,0,0,0,31,0,0,0,0,0,0,0};
    uint8_t rgba[32*64*4];
    SDL_FRect rect={0,0,1,1};
    Image texture={4,8,10,sizeof(bc),bc};
    render_overlay(r,texture,rect);
    bool ok=r->overlay && render_frame(r,NULL,camera_default(),rgba,32,64);
    render_overlay(r,(Image){0},(SDL_FRect){0});
    int upper=(32*10+16)*4,lower=(32*54+16)*4;
    return ok && rgba[upper]>250 && rgba[lower+2]>250 && rgba[upper+2]<5 && rgba[lower]<5;
}

// Transparent captures are premultiplied until PNG conversion. Against
// black the same foreground must survive the contour and contact passes.
static bool check_composite(Render *r,Actor *a,Camera cam){
    enum { W=640,H=880 };
    Uint8 *clear=malloc(W*H*4),*black=malloc(W*H*4);
    cam.transparent=true;
    bool ok=clear && black && render_frame(r,a,cam,clear,W,H);
    cam.transparent=false;cam.background=0;
    ok=ok && render_frame(r,a,cam,black,W,H);
    int empty=0,solid=0,partial=0,delta=0;
    for(int i=0;ok && i<W*H*4;i+=4){
        int alpha=clear[i+3];
        if(!alpha)empty++;
        else if(alpha==255)solid++;
        else partial++;
        ok=black[i+3]==255;
        for(int j=i;j<i+3;j++){
            if(!alpha && clear[j])ok=false;
            delta=SDL_max(delta,abs((int)clear[j]-black[j]));
        }
    }
    // Camera effects operate on the model alone. Even subpixel edges
    // must composite over an arbitrary background in display space.
    cam.background=DEFAULT_BACKGROUND;
    ok=ok && render_frame(r,a,cam,black,W,H);
    int backdrop=0,changed=0;
    for(int i=0;ok && i<W*H*4;i+=4){
        ok=black[i+3]==255;
        for(int c=0;c<3;c++){
            int bg=(cam.background>>(16-8*c))&255;
            int expected=clear[i+c]+(bg*(255-clear[i+3])+127)/255;
            backdrop=SDL_max(backdrop,abs(black[i+c]-expected));
        }
    }
    int size=r->model.grade_size;
    if(size>1 && ok){
        r->model.grade_size=0;
        cam.transparent=true;
        ok=render_frame(r,a,cam,black,W,H);
        r->model.grade_size=size;
        for(int i=0;ok && i<W*H*4;i+=4){
            ok=black[i+3]==clear[i+3];
            if(memcmp(black+i,clear+i,3)){
                if(!black[i+3])ok=false;
                changed++;
            }
        }
    }
    printf("clear=%d solid=%d partial=%d rgbDelta=%d backdropDelta=%d gradePixels=%d\n",
           empty,solid,partial,delta,backdrop,changed);
    free(black);free(clear);
    return ok && empty>1000 && solid>1000 && (partial || !r->samples) && delta<=1 && backdrop<=1;
}
// Weight each pixel by how much that iris contributes to the final image.
// Fixed screen rectangles can include sclera or hair as gaze and poses vary.
// Print individual centroids even when the head is off the camera axis.
static bool check_irises(Render *r,Actor *a,Camera cam,const SDL_Surface *s){
    uint8_t *without=malloc((size_t)s->w*s->h*4);
    if(!without)return false;
    int layers=0,visible=0;
    for(int i=0;i<a->ns;i++){
        Surface *part=a->surfaces+i;
        if(part->kind!=IRIS || part->hidden)continue;
        part->hidden=true;
        bool ok=render_frame(r,a,cam,without,s->w,s->h);
        part->hidden=false;
        if(!ok){free(without);return false;}
        layers++;
        double mass=0,cx=0,cy=0,rgb[3]={0};
        for(int y=0;y<s->h;y++){
            const uint8_t *row=(const uint8_t*)s->pixels+y*s->pitch;
            for(int x=0;x<s->w;x++){
                const uint8_t *p=row+4*x,*q=without+4*(y*s->w+x);
                int weight=0;
                for(int k=0;k<3;k++)weight+=abs(p[k]-q[k]);
                if(!weight)continue;
                mass+=weight;cx+=weight*x;cy+=weight*y;
                for(int k=0;k<3;k++)rgb[k]+=weight*p[k];
            }
        }
        if(mass>0){
            visible++;
            printf("iris=%d center=%.1f/%.1f weightedRGB=%.1f/%.1f/%.1f delta=%.0f\n",
                   i,cx/mass,cy/mass,rgb[0]/mass,rgb[1]/mass,rgb[2]/mass,mass);
        }
    }
    free(without);
    printf("irises=%d visible=%d\n",layers,visible);
    return visible>0;
}
// Never save images in batch mode. Verify real GPU uploads and alpha
// coverage on each successfully assembled slot from two views.
static bool visible_views(Render *r,Actor *a,bool portrait,const char *tag){
    enum { W=320,H=440 };
    uint8_t *pixels=malloc(W*H*4);
    if(!pixels)return false;
    Camera camera=camera_default();camera.transparent=true;
    camera_fit(&camera,a,W,H);
    if(portrait){
        int head=bone(a,"cf_j_head");
        if(head<0){free(pixels);return false;}
        camera.target=add(position(a,head),v(0,.09f,0));camera.distance=.93f;camera.fov=31;camera.pitch=0;
    }
    bool ok=true;
    for(int angle=0;angle<2 && ok;angle++){
        camera.yaw=angle*1.3f;
        ok=render_frame(r,a,camera,pixels,W,H);
        if(!ok)break;
        int visible=0;
        for(int i=3;i<W*H*4;i+=4)visible+=pixels[i]>0;
        if(SDL_getenv("KKS_BATCH_TRACE")){
            printf("%s=%d visible=%d\n",tag,angle,visible);
            // Large shading errors can leave coverage completely unchanged.
            // Keep only the means, in thousandths, alongside the existing trace.
            if(visible){
                uint64_t sum[3]={0};
                for(int i=0;i<W*H*4;i+=4)if(pixels[i+3])
                    for(int j=0;j<3;j++)sum[j]+=pixels[i+j];
                printf("mean=%s%d rgb1000=%u/%u/%u\n",tag,angle,
                       (unsigned)(1000*sum[0]/visible),(unsigned)(1000*sum[1]/visible),
                       (unsigned)(1000*sum[2]/visible));
            }
            fflush(stdout);
        }
        ok=visible>W*H/100 && visible<W*H-W*H/100;
    }
    free(pixels);return ok;
}
static bool visible_frame(void *state,Actor *a){
    Render *r=state;
    if(SDL_getenv("KKS_BATCH_TRACE")){puts("upload=begin");fflush(stdout);}
    if(!render_model(r,a))return false;
    if(SDL_getenv("KKS_BATCH_TRACE")){printf("uploaded=%d\n",r->model.upload_batches);fflush(stdout);}
    const char *mode=SDL_getenv("KKS_TEST_PORTRAIT");
    if(mode && !strcmp(mode,"both") && !visible_views(r,a,false,"body"))return false;
    return visible_views(r,a,mode!=NULL,"view");
}
// Follow the same asynchronous initial request as a drop, including legacy cards.
static int open_batch(const char *root,const char *dir,int limit,Render *r){
    Gallery files={0};
    Loader loader={0};
    if(limit<1 || !gallery_batch(&files,dir))return 2;
    int opened=0,blocked=0,failed=0,legacy=0,old_opened=0,total=0;
    mz_ulong crc=0;
    for(int i=0;i<files.count && total<limit;i++){
        Source file=source_open(files.paths[i]);
        Card card={0};
        bool eligible=card_read(&card,file.bytes)==CHARACTER && integer(member(card.parameter,"sex"),-1)==1;
        int initial=card.initial;
        bool old=card.legacy;
        if(eligible)crc=mz_crc32(crc,file.bytes.p,file.bytes.n);
        card_free(&card);source_close(&file);
        if(!eligible)continue;
        total++;legacy+=old;
        Candidate *c=NULL;
        Uint64 start=SDL_GetTicks();
        if(request(&loader,root,files.paths[i],-1,NULL)){
            while(!(c=poll_result(&loader)) && busy(&loader) && SDL_GetTicks()-start<180000)SDL_Delay(2);
        }
        if(!c){failed++;break;}
        bool visible=false;
        if(c->error)blocked++;
        else{
            Motion m=motion_start(&c->actor);
            play(&c->actor,&m,c->clips,1.f/60);
            visible=c->source.slot==c->actor.slot && initial==c->actor.slot && visible_frame(r,&c->actor);
            if(visible){opened++;old_opened+=old;}
            else failed++;
        }
        printf("open=%d legacy=%d initial=%d slot=%d visible=%d missing=%d issue=%s\n",
            i,old,initial,c->source.slot,visible,c->actor.missing,c->error?c->error:"-");
        fflush(stdout);
        candidate_free(c);
    }
    loader_cancel(&loader,true);gallery_free(&files);
    printf("total=%d visible=%d blocked=%d failed=%d legacy=%d legacyVisible=%d sample=%08lx\n",
        total,opened,blocked,failed,legacy,old_opened,crc);
    return opened && !failed?0:1;
}
// A small viewport and one twice as large can share the same scene
// attachments. The resolve must always use the current output dimensions.
static bool check_resize(Render *r,Actor *a,Camera cam){
    static const int sizes[][3]={
        {640,880,20},{1280,1760,15},{975,1073,20},{1601,901,15},
        {1920,1080,15},{2560,1440,12},{2561,1441,10},{640,880,20}
    };
    size_t bytes=640*880*4;
    Uint8 *first=malloc(bytes);
    bool ok=first && r->edge;
    cam.transparent=true;
    for(int i=0;ok && i<SDL_arraysize(sizes);i++){
        int w=sizes[i][0],h=sizes[i][1],scale=sizes[i][2];
        Uint8 *pixels=malloc(w*h*4);
        Camera view=cam;
        camera_fit(&view,a,w,h);
        ok=pixels && render_frame(r,a,view,pixels,w,h) && r->graded &&
           r->w==scale*w/10 && r->h==scale*h/10;
        int clear=0,partial=0,solid=0;
        for(int j=3;ok && j<w*h*4;j+=4){
            if(!pixels[j])clear++;
            else if(pixels[j]==255)solid++;
            else partial++;
        }
        printf("output=%dx%d scene=%dx%d clear=%d partial=%d solid=%d\n",
               w,h,r->w,r->h,clear,partial,solid);
        ok=ok && clear && partial && solid;
        if(ok && !i)memcpy(first,pixels,bytes);
        if(ok && i==SDL_arraysize(sizes)-1)ok=!memcmp(first,pixels,bytes);
        free(pixels);
    }
    free(first);
    return ok;
}
// Compare the same subpixel camera sweep with and without the edge pass.
// Use final display values so a change in the support of a translucent
// edge doesn't count as flicker simply for crossing an alpha threshold.
static bool edge_sweep(Render *r,Actor *a,Camera cam){
    bool large=SDL_getenv("KKS_TEST_LARGE")!=NULL;
    int W=large?1280:480,H=large?1760:660,N=W*H*4;
    Uint8 *frames=malloc(3*N);
    bool ok=frames && render_frame(r,a,cam,frames,W,H);
    SDL_GPUGraphicsPipeline *edge=r->edge;
    int jumps[2]={0},reversals[2]={0};
    double squared[2]={0};
    for(int aa=0;ok && aa<2;aa++){
        r->edge=aa?edge:NULL;
        for(int view=0;ok && view<4;view++)for(int frame=0;frame<9;frame++){
            cam.yaw=(view%2)*PI+frame*.0001f;
            cam.pitch=view<2?0:-.8f;
            Uint8 *pixels=frames+(frame%3)*N;
            if(!render_frame(r,a,cam,pixels,W,H)){ok=false;break;}
            if(!frame)continue;
            Uint8 *last=frames+((frame+2)%3)*N,*older=frames+((frame+1)%3)*N;
            for(int i=1;i<N;i+=4){
                int change=pixels[i]-last[i];
                jumps[aa]+=abs(change)>=16;
                squared[aa]+=change*change;
                if(frame>1 && change*(last[i]-older[i])<0 &&
                   abs(change)>=8 && abs(last[i]-older[i])>=8)reversals[aa]++;
            }
        }
        printf("edge=%d energy=%.0f jumps=%d reversals=%d\n",aa,squared[aa],jumps[aa],reversals[aa]);
    }
    r->edge=edge;
    free(frames);
    printf("scene=%dx%d output=%dx%d\n",r->w,r->h,W,H);
    return ok && edge && r->graded && squared[0]>0 && squared[1]<squared[0];
}

// Measure the visible fraction of a lower garment with and without the
// other fitted layers. Keep alpha, skinning and depth intact. A constant
// red channel prevents a moving textile pattern from scoring as a seam.
static Surface *upload_layer_probe(Render *r,Actor *a){
    Surface *item=NULL;
    int overlays=0;
    for(int i=0;i<a->ns;i++){
        Surface *s=a->surfaces+i;
        if(s->hidden || !s->hosiery)continue;
        if(s->category!=106){overlays++;continue;}
        if(s->kind==CLOTH && !s->mask.pixels && !s->replace && !s->cap.uts &&
           s->tex.format==4 && s->tex.pixels && (!item || s->mesh.nv>item->mesh.nv))item=s;
    }
    if(!item || !overlays){
        fprintf(stderr,"Need an unmasked RGBA bottom with a separate fitted layer.\n");
        return NULL;
    }
    Image source=item->tex;
    size_t count=(size_t)source.w*source.h;
    if(!count || count>source.size/4)return NULL;
    uint8_t *marker=malloc(source.size);
    if(!marker)return NULL;
    memcpy(marker,source.pixels,source.size);
    for(size_t i=0;i<count;i++)marker[4*i]=255;
    item->tex.pixels=marker;
    item->tex.ref=NULL;
    bool ok=render_model(r,a);
    item->tex=source;
    free(marker);
    return ok?item:NULL;
}
static bool layer_sweep(Render *r,Actor *a,Camera cam,Surface *item){
    enum { W=480,H=660,N=W*H };
    bool ok=true;

    // Two RGBA frames and the last pair of layer responses. The control
    // changes first at each camera step. Count only changes where that
    // control was stable, separately from the normal silhouette motion.
    uint8_t *pixels=malloc(11*N);
    bool *hidden=malloc(a->ns*sizeof(*hidden));
    if(!pixels || !hidden){free(pixels);free(hidden);return false;}
    for(int i=0;i<a->ns;i++)hidden[i]=a->surfaces[i].hidden;
    V3 saved=item->colors[0];
    cam.channel=ALBEDO;
    int total=0,control=0;
    for(int view=0;ok && view<4;view++){
        int jumps=0,edges=0,visible[2]={0};
        for(int frame=0;ok && frame<9;frame++){
            cam.yaw=view%2*PI+frame*.0001f;
            cam.pitch=-.8f-.15f*(view/2);
            for(int full=0;ok && full<2;full++){
                for(int i=0;i<a->ns;i++){
                    Surface *s=a->surfaces+i;
                    if(s->hosiery && s->category!=106)s->hidden=hidden[i] || !full;
                }
                item->colors[0]=ONE;
                ok=render_frame(r,a,cam,pixels,W,H);
                item->colors[0]=ZERO;
                if(ok)ok=render_frame(r,a,cam,pixels+4*N,W,H);
                if(!ok)break;
                for(int i=0;i<N;i++){
                    int delta=abs(pixels[4*i]-pixels[4*i+4*N]);
                    visible[full]+=delta>4;
                    uint8_t *last=pixels+8*N+3*i;
                    if(!full){last[2]=(uint8_t)delta;continue;}
                    if(frame){
                        edges+=(last[2]>4)!=(last[0]>4);
                        jumps+=last[2]==last[0] && abs(delta-last[1])>=16;
                    }
                    last[0]=last[2];
                    last[1]=(uint8_t)delta;
                }
            }
        }
        if(ok)printf("layers=%d visible=%d control=%d boundary=%d jumps=%d\n",
            view,visible[1],visible[0],edges,jumps);
        total+=visible[1];control+=visible[0];
    }
    item->colors[0]=saved;
    for(int i=0;i<a->ns;i++)a->surfaces[i].hidden=hidden[i];
    free(hidden);free(pixels);
    return ok && total>0 && control>0;
}

int main(int argc,char **argv){
    if(argc<5 && !(argc==2 && !strcmp(argv[1],"blocks")))return 2;
    Render r={0};
    Catalog db={0};
    Card card={0},trial={0};
    Actor a={0};
    Clip c={0};
    Source costume={0};
    Source src=argc==2 || !strcmp(argv[1],"batch")?(Source){0}:source_open(argv[2]);
    int result=1;
    if(!SDL_Init(SDL_INIT_VIDEO) || !render_open(&r,NULL))goto done;
    printf("driver: %s samples=%d\n",SDL_GetGPUDeviceDriver(r.gpu),1<<r.samples);
    if(argc==2){result=block_rows(&r)?0:1;goto done;}
    if(!strcmp(argv[1],"batch")){
        if(argc==6 && !strcmp(argv[5],"open"))result=open_batch(argv[2],argv[3],atoi(argv[4]),&r);
        else result=batch(argv[2],argv[3],atoi(argv[4]),true,visible_frame,&r);
        goto done;
    }
    if(!strcmp(argv[2],"menu") || !strcmp(argv[2],"picker") || !strcmp(argv[2],"sliders")){
        Menu m={.anchor_x=380,.anchor_y=144};
        menu_page(&m,1,0,L"菜单");
        menu_add(&m,1,L"角色库",false,false);
        menu_add(&m,2,L"角色装扮",false,true);
        menu_add(&m,3,L"自动眨眼",true,false);
        menu_add(&m,4,L"English",false,false);
        Camera lens=camera_default();
        if(!strcmp(argv[2],"picker")){
            menu_page(&m,2,1,L"背景颜色");
            menu_color(&m,&lens.background);
        }else if(!strcmp(argv[2],"sliders")){
            menu_page(&m,3,1,L"镜头与灯光");
            menu_add(&m,1,L"恢复默认相机位置",false,false);
            menu_add(&m,2,L"切换角色保留镜头",true,false);
            menu_slider(&m,L"视场角",&lens.fov,12,70,1,L"°");
            menu_slider(&m,L"亮度",&lens.light,.5f,1.6f,100,L"%");
            menu_add(&m,3,L"恢复默认亮度",false,false);
            menu_add(&m,4,L"背景颜色",false,true);
        }else m.hover=1;
        menu_draw(&m,&r,640,400);
        SDL_Surface *frame=SDL_CreateSurface(640,400,SDL_PIXELFORMAT_RGBA32);
        if(r.overlay && frame && render_frame(&r,NULL,camera_default(),frame->pixels,640,400) &&
           SDL_SaveBMP(frame,argv[4]))result=0;
        SDL_DestroySurface(frame);menu_close(&m,&r);goto done;
    }
    if(!strcmp(argv[2],"overlay")){
        uint8_t tex[]={255,0,0,128},pixels[64*64*4];
        render_overlay(&r,(Image){1,1,4,sizeof(tex),tex},(SDL_FRect){.25f,.25f,.5f,.5f});
        if(render_frame(&r,NULL,camera_default(),pixels,64,64)){
            const uint8_t *mid=pixels+(32*64+32)*4;
            if(mid[0]>pixels[0] && abs(mid[1]*2-pixels[1])<4 && pixels[0]==54 && pixels[1]==57 && pixels[2]==63 && mid[3]==255)result=0;
        }
        render_overlay(&r,(Image){0},(SDL_FRect){0});
        goto done;
    }
    if(!strcmp(argv[2],"empty") || !strcmp(argv[2],"ready")){
        r.english=atoi(argv[3])!=0;
        welcome(&r,!strcmp(argv[2],"ready"),"",(Bytes){0});
        SDL_Surface *blank=SDL_CreateSurface(740,560,SDL_PIXELFORMAT_RGBA32);
        if(blank && render_frame(&r,NULL,camera_default(),blank->pixels,740,560) && SDL_SaveBMP(blank,argv[4]))result=0;
        SDL_DestroySurface(blank);goto done;
    }
    const char *outfit=SDL_getenv("KKS_TEST_OUTFIT");
    if(outfit){
        costume=source_open(outfit);
        if(card_read(&trial,costume.bytes)!=CLOTHES)goto done;
    }
    if(!catalog_load(&db,argv[1]) || card_read(&card,src.bytes)!=CHARACTER ||
       !assemble_job(&a,argv[1],&db,&card,atoi(argv[3]),outfit?&trial:NULL,
                     (Wear){.off=!strcmp(argv[4],"skin-layer")?ALL_LAYERS:0},NULL,0))goto done;
    Surface *probe=NULL;
    if(!strcmp(argv[4],"layers")){
        probe=upload_layer_probe(&r,&a);
        if(!probe)goto done;
    }else if(!render_model(&r,&a))goto done;
    printf("unique=%d batches=%d peakTexturePayload=%zu\n",r.model.unique,r.model.upload_batches,r.model.peak_staging);
    const char *name=argc>5?argv[5]:"ks_f_tachi_00";
    float stamp=argc>6?(float)atof(argv[6]):0;
    if(!strcmp(name,"rest")){
        if(SDL_getenv("KKS_TEST_SETTLE"))settle_pose(&a,NULL);
        else sample(&a,NULL,0);
    }else{
        bool studio=!strncmp(name,"studio/",7);
        const char *bundle=studio?"studio/anime/00.unity3d":
            !strncmp(name,"Stand",5)?"custom/custompose.unity3d":"action/animator/00.unity3d";
        if(!clip_load(&c,&a,argv[1],bundle,studio?name+7:name))goto done;
        printf("pose bindings=%d/%d duration=%.3f frames=%d\n",c.matched,c.ntracks,c.duration,c.frames);
        sample(&a,&c,stamp);
        // A raw clip samples the skeleton before the garment solver.
        // Start in the default pose before the menu selection.
        const char *frames=SDL_getenv("KKS_TEST_POSE_FRAMES");
        if(SDL_getenv("KKS_TEST_FIRST_FRAME") && !strncmp(name,"Stand_",6)){
            Motion motion=motion_start(&a);
            motion.blink=false;
            motion_update(&a,&motion,&c,0);
        }else if(frames && !strncmp(name,"Stand_",6)){
            int index=atoi(name+6),steps=atoi(frames);
            if((unsigned)index>=STAND_COUNT || steps<1 || steps>600)goto done;
            Clip poses[NATIVE_CLIPS]={0};
            Motion motion=settle_pose(&a,NULL);
            poses[index]=c;
            choose_clip(&motion,index);
            for(int i=0;i<steps;i++)play(&a,&motion,poses,1.f/60);
            printf("standing=%d frames=%d time=%.3f\n",index,steps,motion.time);
        }else if(SDL_getenv("KKS_TEST_SETTLE") && !strcmp(name,"Stand_05_00")){
            settle_pose(&a,&c);
            int active=0,moved=0;
            for(int i=0;i<a.nb;i++){
                const Bone *b=a.bones+i;
                active+=b->weighted && b->dynamic && !b->spring.root;
                moved+=len(b->swing)>1e-5f || (b->weighted && b->particle.ready && !b->spring.root &&
                    len(sub(b->pose.t,b->rest.t))>1e-5f);
            }
            printf("settled links=%d moved=%d\n",active,moved);
        }
    }
    if(argc>9){
        a.eyelids[0]=clampf((float)atof(argv[9]),0,1);
        a.eyelids[1]=argc>10?clampf((float)atof(argv[10]),0,1):a.eyelids[0];
        printf("blink meshes=%d\n",a.blink_meshes);
    }
    Camera cam=camera_default();
    camera_fit(&cam,&a,640,880);
    if(SDL_getenv("KKS_TEST_BLACK"))cam.background=0;
    printf("studioLut=%d ramp=%dx%d shadowDepth=%.3f line=%.3f/%.3f\n",
           r.model.grade_size,a.ramp.w,a.ramp.h,a.light.shadow_depth,a.light.line_depth,a.light.line_width);
    if(SDL_getenv("KKS_TEST_NO_LUT"))r.model.grade_size=0;
    const char *channel=SDL_getenv("KKS_TEST_CHANNEL");
    if(channel && !strcmp(channel,"albedo"))cam.channel=ALBEDO;
    if(channel && !strcmp(channel,"normals"))cam.channel=NORMALS;
    if(channel && !strcmp(channel,"mask"))cam.channel=COLOR_MASK;
    if(argc>7)cam.yaw=(float)atof(argv[7]);
    if(argc>8){cam.target=add(column(a.bones[bone(&a,"cf_j_head")].world,3),v(0,.087f,0));cam.distance=.85f;cam.fov=31;cam.pitch=0;}
    const char *pitch=SDL_getenv("KKS_TEST_PITCH");
    if(pitch)cam.pitch=clampf((float)atof(pitch),-1.4f,1.4f);
    if(probe){
        if(layer_sweep(&r,&a,cam,probe))result=0;
        goto done;
    }
    if(!strcmp(argv[4],"resize")){
        if(check_resize(&r,&a,cam))result=0;
        goto done;
    }
    if(!strcmp(argv[4],"edges")){
        if(edge_sweep(&r,&a,cam))result=0;
        goto done;
    }
    if(!strcmp(argv[4],"compose")){
        if(check_composite(&r,&a,cam))result=0;
        goto done;
    }
    int scale=SDL_getenv("KKS_TEST_LARGE") && strcmp(argv[4],"channels") && strcmp(argv[4],"maps")?2:1;
    SDL_Surface *s=SDL_CreateSurface(640*scale,880*scale,SDL_PIXELFORMAT_RGBA32);
    if(s && render_frame(&r,&a,cam,s->pixels,s->w,s->h)){
        if(!strcmp(argv[4],"iris")){
            if(check_irises(&r,&a,cam,s))result=0;
        }else if(!strcmp(argv[4],"skin-layer")){
            Uint32 *plain=malloc((size_t)s->pitch*s->h);
            int layers=0,changed=0,coverage=0;
            for(int i=0;i<a.ns;i++){
                Surface *body=a.surfaces+i;
                if(body->kind!=BODY || !body->glint[0].pixels)continue;
                body->glint_color[0].w=0;
                layers++;
            }
            if(plain && layers && render_frame(&r,&a,cam,plain,s->w,s->h)){
                for(int i=0;i<s->w*s->h;i++){
                    Uint32 delta=((Uint32*)s->pixels)[i]^plain[i];
                    changed+=delta!=0;
                    coverage+=(delta>>24)!=0;
                }
                if(changed && !coverage)result=0;
            }
            printf("skin=%d changed=%d coverage=%d\n",layers,changed,coverage);
            free(plain);
        }else if(!strcmp(argv[4],"fabric")){
            // Isolate the stocking material response without changing
            // geometry, blend order, opacity or any unrelated draw.
            Uint32 *plain=malloc((size_t)s->pitch*s->h);
            int layers=0,changed=0;
            for(int i=0;i<a.ns;i++){
                Surface *item=a.surfaces+i;
                if(!item->hosiery)continue;
                if(item->knit.enabled){
                    item->knit.denier=0;
                    item->knit.pattern=item->knit.pattern2=item->knit.highlight=item->cap.amount=0;
                    layers++;
                    continue;
                }
                if(item->cap.uts && item->fx[FX_CAP].pixels){
                    item->cap.amount=0;
                    layers++;
                    continue;
                }
                if(item->shader!=SHADER_IBL_ALPHA)continue;
                item->metallic=item->gloss=item->normal_scale=item->normal_scale2=0;
                item->parallax=item->occlusion=0;
                item->hosiery=false;
                layers++;
            }
            if(plain && layers && render_frame(&r,&a,cam,plain,s->w,s->h)){
                for(int i=0;i<s->w*s->h;i++)changed+=((Uint32*)s->pixels)[i]!=plain[i];
                if(changed)result=0;
            }
            printf("fabric=%d changed=%d\n",layers,changed);
            free(plain);
        }else if(!strcmp(argv[4],"channels")){
            // Switch off one bound texture family at a time on the same pose.
            Uint32 *plain=malloc(640*880*4);
            int pixels=0;
            bool complete=true;
            for(int k=MAP_NORMAL;plain && k<MAP_COUNT;k++){
                SDL_GPUTexture *saved[512]={0};
                int bindings=0,changed=0;
                for(int i=0;i<a.ns;i++){
                    SDL_GPUTexture **slot=r.model.images+i*MAP_COUNT+k;
                    saved[i]=*slot;bindings+=*slot!=NULL;*slot=NULL;
                }
                bool rendered=render_frame(&r,&a,cam,plain,640,880);
                for(int i=0;i<a.ns;i++)r.model.images[i*MAP_COUNT+k]=saved[i];
                if(!rendered){complete=false;break;}
                for(int i=0;i<640*880;i++)changed+=((Uint32*)s->pixels)[i]!=plain[i];
                printf("channel=%d bindings=%d changed=%d\n",k,bindings,changed);
                pixels+=changed;
            }
            if(plain && complete){
                float saved[512];
                int emitters=0,changed=0;
                for(int i=0;i<a.ns;i++){
                    saved[i]=a.surfaces[i].emission;
                    emitters+=saved[i]>0;
                    a.surfaces[i].emission=0;
                }
                bool ok=!emitters || render_frame(&r,&a,cam,plain,640,880);
                for(int i=0;i<a.ns;i++)a.surfaces[i].emission=saved[i];
                if(ok && emitters){
                    for(int i=0;i<640*880;i++)changed+=((Uint32*)s->pixels)[i]!=plain[i];
                    printf("emitters=%d changed=%d\n",emitters,changed);
                }
                if(ok && (pixels || changed))result=0;
            }
            free(plain);
        }else if(!strcmp(argv[4],"maps")){
            // Compare identical poses with and without each class of KCOX
            // data. Keep both renders in memory and report pixel counts only.
            SDL_Surface *plain=SDL_CreateSurface(640,880,SDL_PIXELFORMAT_RGBA32);
            int changed[2]={0};
            SDL_GPUTexture *saved[512]={0};
            for(int pass=0;plain && pass<2;pass++){
                for(int i=0;i<a.ns;i++){
                    Surface *part=a.surfaces+i;
                    if(!part->clothes_map || (part->kind==BODY)!=(pass==0))continue;
                    int slot=MAP_COUNT*i+(pass?3:1);
                    saved[i]=r.model.images[slot];r.model.images[slot]=NULL;
                    part->replace=false;
                }
                if(!render_frame(&r,&a,cam,plain->pixels,640,880))break;
                for(int i=0;i<640*880;i++)changed[pass]+=((Uint32*)s->pixels)[i]!=((Uint32*)plain->pixels)[i];
                SDL_Surface *swap=plain;plain=s;s=swap;
                if(pass==1 && (a.body_masks || a.cloth_maps))result=0;
            }
            for(int i=0;i<a.ns;i++)if(saved[i])r.model.images[MAP_COUNT*i+(a.surfaces[i].kind==BODY?1:3)]=saved[i];
            printf("KCOX masks=%d cloth=%d bodyPixels=%d clothPixels=%d\n",a.body_masks,a.cloth_maps,changed[0],changed[1]);
            SDL_DestroySurface(plain);
        }else if(SDL_SaveBMP(s,argv[4]))result=0;
    }
    SDL_DestroySurface(s);
done:
    if(result && strcmp(argv[1],"batch"))fprintf(stderr,"GPU check failed: %s %s\n",SDL_GetError(),a.report);
    render_close(&r);SDL_Quit();
    clip_free(&c);actor_free(&a);catalog_free(&db);card_free(&card);source_close(&src);
    card_free(&trial);source_close(&costume);
    return result;
}
