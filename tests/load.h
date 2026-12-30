#include "loader.h"
static Candidate *finish_load(Loader *l) {
    Uint64 deadline=SDL_GetTicks()+30000;
    while(busy(l) && SDL_GetTicks()<deadline){
        Candidate *c=poll_result(l);
        if(c)return c;
        SDL_Delay(2);
    }
    return NULL;
}
// Exercise state changes without a window, retaining no card data or images.
static int wear_test(const char *root,const char *path,int slot){
    Loader loader={0};
    Wear modes[]={{0},{ALL_LAYERS,0},{0,ALL_LAYERS},{0,3},{0}};
    int body_vertices=-1,full_vertices=0;
    unsigned full=0;
    for(int i=0;i<5;i++){
        assert(request_wear(&loader,root,path,slot,NULL,modes[i]));
        Candidate *c=finish_load(&loader);
        assert(c && !c->error && c->source.slot==slot);
        Actor *a=&c->actor;
        int nv=0,cloth=0;
        for(int j=0;j<a->ns;j++){
            Surface *s=a->surfaces+j;
            if(s->kind==BODY)nv+=s->mesh.nv;
            if(s->kind==CLOTH || (s->kind==ACCESSORY && clothing_layer(s->category)>=0))cloth+=s->mesh.nv;
        }
        assert(nv>0 && (i==0 || nv==body_vertices));
        assert(!(a->garments&modes[i].off) && !(a->partial&~modes[i].half));
        if(!i){body_vertices=nv;full=a->garments;full_vertices=cloth;}
        if(i==2)assert(!cloth && !a->garments && !a->body_masks && !a->cloth_maps);
        if(i==3)assert(!a->body_masks);
        if(i==4)assert(cloth==full_vertices && a->garments==full);
        printf("state=%d body=%d clothing=%d layers=%03x partial=%03x masks=%d warnings=%d\n",
               i,nv,cloth,a->garments,a->partial,a->body_masks,a->missing);
        candidate_free(c);
    }
    return 0;
}
static int load_test(const char *root,const char *path,int cycles){
    Loader l={0};
    assert(valid_root(root) && !valid_root("missing"));
    assert(request(&l,root,path,-1,NULL));
    Candidate *active=finish_load(&l);
    assert(active && !active->error);
    int total=0;
    for(int i=0;i<STAND_COUNT;i++){
        Clip *clip=active->clips+stand_index(i);
        if(!clip->tracks)continue;
        assert(clip->matched==clip->ntracks);
        for(int n=0;n<12;n++){
            sample(&active->actor,clip,clip->duration*n/12);
            float y=position(&active->actor,bone(&active->actor,"cf_j_head")).y;
            assert(y>.3f && y<2.6f);
        }
        total++;
    }
    printf("sampled native standing clips=%d/%d\n",total,STAND_COUNT);
    Motion motion=motion_start(&active->actor);
    assert(!motion.automatic && !motion.tracking && motion.current==NEUTRAL_STAND);
    play(&active->actor,&motion,active->clips,0,false);
    V3 initial=position(&active->actor,motion.grip[0].end);
    for(int i=0;i<20;i++)play(&active->actor,&motion,active->clips,.05f,false);
    assert(len(sub(initial,position(&active->actor,motion.grip[0].end)))<.0001f);
    const Clip *base=display_clip(active->clips,NEUTRAL_STAND);
    assert(base && base->tracks && base->matched==base->ntracks);
    for(int i=0;i<2;i++){
        Grip *arm=motion.grip+i;
        assert(position(&active->actor,arm->end).y+.25f<position(&active->actor,arm->top).y);
    }
    printf("relaxed reference bindings=%d, lowered wrists stable OK\n",base->matched);
    idle_style(&motion,0,17);motion.transition=0;
    motion.time=12*active->clips[0].duration+.01f;
    play(&active->actor,&motion,active->clips,.01f,true);
    assert(motion.current==0);
    play(&active->actor,&motion,active->clips,.01f,false);
    assert(motion.current==3 && motion.transition>.9f);
    for(int i=0;i<60;i++)play(&active->actor,&motion,active->clips,1.f/60,false);
    assert(!motion.transition);
    for(int i=0;i<IDLE_STYLES;i++){
        Motion first=motion_start(&active->actor),second=first;
        idle_style(&first,i,42);idle_style(&second,i,42);
        assert(first.automatic && first.idle_interval==second.idle_interval && first.idle_interval>6);
        int clip=first.current;
        first.transition=0;first.time=100*active->clips[clip].duration+.01f;
        first.grip[0].locked=true;
        play(&active->actor,&first,active->clips,0,false);
        assert(first.current==clip);
        first.grip[0].locked=false;
        play(&active->actor,&first,active->clips,0,false);
        assert(first.current!=clip && first.seed!=second.seed);
        choose_clip(&first,1,false);
        play(&active->actor,&first,active->clips,.03f,false);
        assert(fabsf(first.time-.03f)<1e-5f && first.current==1);
    }
    float saved=motion.time;
    motion.paused=true;
    play(&active->actor,&motion,active->clips,.3f,false);
    assert(saved==motion.time && motion.clock>1);
    choose_clip(&motion,1,false);
    assert(!motion.automatic && !motion.paused && motion.current==1);
    motion.loop_start=.15f;motion.loop_end=.5f;
    seek_motion(&active->actor,&motion,.49f);
    assert(motion.paused && !motion.automatic && !motion.transition);
    motion.paused=false;
    play(&active->actor,&motion,active->clips,.04f,false);
    assert(fabsf(motion.time-.18f)<1e-5f);
    choose_clip(&motion,0,true);
    assert(!motion.loop_start && !motion.loop_end);
    for(int n=0;n<cycles;n++){
        assert(request(&l,root,path,1,NULL));
        assert(request(&l,root,path,2,NULL));
        assert(request(&l,root,path,n%3,NULL));
        Candidate *next=finish_load(&l);
        assert(next && !next->error && next->actor.slot==n%3);
        candidate_free(active);active=next;
    }
    request(&l,root,path,9999,NULL);
    Candidate *bad=finish_load(&l);
    assert(bad && bad->error && active->actor.ns);
    candidate_free(bad);
    request(&l,root,path,0,NULL);
    loader_cancel(&l,true);
    assert(!busy(&l));
    candidate_free(active);
    printf("%d latest-choice swaps, invalid slot, shutdown OK\n",cycles);
    return 0;
}
