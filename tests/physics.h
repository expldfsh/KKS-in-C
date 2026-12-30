#include "loader.h"
static int physics_test(const char *root,const char *path,int slot){
    Loader loader={0};
    assert(request(&loader,root,path,slot,NULL));
    Candidate *c=finish_load(&loader);
    if(!c || c->error){candidate_free(c);return 2;}
    Actor *a=&c->actor;
    Motion m=motion_start(a);
    printf("prefab chains=%d editor matches=%d\n",a->spring_roots,a->spring_edits);
    m.paused=true;
    play(a,&m,c->clips,0,false);
    int count[2]={0},front[2]={0},back[2]={0};
    int selected=-1;
    for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        if(!b->dynamic || !b->weighted)continue;
        int group=!strncmp(b->name,"cf_j_sk_",8);
        count[group]++;
        for(int side=-1;side<=1;side+=2){
            V3 ray=v(0,0,(float)side),eye=sub(position(a,i),mul(ray,2));
            brush(a,eye,ray,v(.02f,0,0));
            if(len(b->velocity)>.001f){
                if(side<0)front[group]++;else back[group]++;
                int picked=pick_strand(a,eye,ray);
                if(picked>=0)selected=picked;
            }
            for(int j=0;j<a->nb;j++)a->bones[j].velocity=ZERO;
        }
    }
    printf("weighted hair=%d skirt=%d, brush front=%d/%d back=%d/%d\n",count[0],count[1],front[0],front[1],back[0],back[1]);
    if(selected<0){candidate_free(c);return 2;}
    V3 baseline=ZERO;
    for(int rate=30;rate<=120;rate*=2){
        m=motion_start(a);m.paused=true;
        for(int j=0;j<a->nb;j++)a->bones[j].velocity=a->bones[j].swing=ZERO;
        Bone *b=a->bones+selected;
        b->velocity=v(.5f,0,0);
        for(int i=0;i<rate/10;i++)play(a,&m,c->clips,1.f/rate,false);
        assert(m.time==0 && len(b->swing)>.001f);
        if(rate==30)baseline=b->swing;
        printf("fps=%d swing=%.6f diff=%.6f\n",rate,len(b->swing),len(sub(baseline,b->swing)));
        assert(len(sub(baseline,b->swing))<.001f);
        for(int i=0;i<rate*2;i++)play(a,&m,c->clips,1.f/rate,false);
        assert(len(b->swing)<.001f);
    }
    m.strand=selected;m.pull=v(.06f,.04f,.03f);
    for(int i=0;i<60;i++)play(a,&m,c->clips,1.f/60,false);
    float held=len(a->bones[selected].swing);
    assert(held>.001f && held<=.24f);
    motion_release(&m,false);
    for(int i=0;i<120;i++)play(a,&m,c->clips,1.f/60,false);
    assert(m.strand<0 && len(a->bones[selected].swing)<.001f);
    printf("drag=%.4f release OK\n",held);
    candidate_free(c);
    return 0;
}
