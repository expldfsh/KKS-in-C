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
        Clip *clip=active->clips+i;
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
    assert(motion.current==DEFAULT_POSE);
    play(&active->actor,&motion,active->clips,0);
    V3 initial=position(&active->actor,motion.limbs[0].end);
    for(int i=0;i<20;i++)play(&active->actor,&motion,active->clips,.05f);
    assert(len(sub(initial,position(&active->actor,motion.limbs[0].end)))<.0001f);
    assert(!display_clip(active->clips,DEFAULT_POSE));
    for(int i=0;i<2;i++){
        Limb *arm=motion.limbs+i;
        V3 span=sub(position(&active->actor,arm->end),position(&active->actor,arm->top));
        assert(fabsf(span.x)>.25f && fabsf(span.y)<.05f);
    }
    puts("default T-pose, horizontal wrists stable OK");
    choose_clip(&motion,1);
    play(&active->actor,&motion,active->clips,.05f);
    assert(!motion.cut && motion.time==0 && motion.step==0);
    assert(len(sub(initial,position(&active->actor,motion.limbs[0].end)))>.1f);
    for(int i=0;i<20;i++)play(&active->actor,&motion,active->clips,.05f);
    assert(motion.current==1 && fabsf(motion.time-1)<1e-5f);
    choose_clip(&motion,1);
    assert(!motion.cut && motion.time>.99f);
    choose_clip(&motion,DEFAULT_POSE);
    play(&active->actor,&motion,active->clips,0);
    assert(len(sub(initial,position(&active->actor,motion.limbs[0].end)))<.0001f);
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
