#include "motion.h"

V3 position(const Actor *a,int index) {
    return index<0?ZERO:column(a->bones[index].world,3);
}
Motion motion_start(Actor *a){
    Motion m={.strand=-1,.current=NEUTRAL_STAND,.blink=true,.physics=true,.speed=1,.idle_interval=14,.cadence=1,.gaze_scale=1,.seed=17};
    const char *names[][3]={
        {"cf_j_arm00_L","cf_j_forearm01_L","cf_j_hand_L"},
        {"cf_j_arm00_R","cf_j_forearm01_R","cf_j_hand_R"},
        {"cf_j_thigh00_L","cf_j_leg01_L","cf_j_leg03_L"},
        {"cf_j_thigh00_R","cf_j_leg01_R","cf_j_leg03_R"}
    };
    for(int i=0;i<4;i++){
        m.grip[i]=(Grip){bone(a,names[i][0]),bone(a,names[i][1]),bone(a,names[i][2])};
    }
    m.head=bone(a,"cf_j_head");m.neck=bone(a,"cf_j_neck");
    m.grip[4]=(Grip){m.neck,m.head,m.head};
    return m;
}
void motion_release(Motion *m,bool clear_locks){
    m->strand=-1;m->pull=ZERO;
    for(int i=0;i<5;i++){
        if(m->grip[i].held)m->grip[i].locked=m->pose;
        if(clear_locks)m->grip[i].locked=false;
        m->grip[i].held=false;
    }
}
static void turn(Actor *a,int b,V3 src,V3 dst,float weight){
    int parent=a->bones[b].parent;
    Mat local=parent<0?identity():inverse(a->bones[parent].world);
    V4 delta=between(dir(local,src),dir(local,dst));
    TRS *pose=&a->bones[b].pose;
    pose->r=qnorm(qmul(slerp(IDQ,delta,weight),pose->r));
    world_pose(a);
}
static void solve(Actor *a,Grip *g,bool leg){
    if(g->mix<=.001f || g->end<0 || g->mid<0 || g->top<0)return;
    V3 root=position(a,g->top),mid=position(a,g->mid),end=position(a,g->end);
    V3 u=sub(mid,root),v2=sub(end,mid),to=sub(g->target,root);
    float l=len(u),r=len(v2);
    if(len(to)<.0001f || l<.001f || r<.001f)return;
    if(g->proximal){turn(a,g->top,u,to,g->mix);return;}
    float d=clampf(len(to),fmaxf(fabsf(l-r)+.001f,(l+r)*.24f),(l+r)*.998f);
    V3 axis=unit(to),pole=perpendicular(g->pole,axis);
    if(len(pole)<.001f)pole=perpendicular(u,axis);
    if(len(pole)<.001f)pole=perpendicular(v(0,0,leg?1:-1),axis);
    if(len(pole)<.001f)pole=perpendicular(v(0,-1,0),axis);
    g->pole=unit(pole);
    float x=(l*l-r*r+d*d)/(2*d),h=sqrtf(fmaxf(0,l*l-x*x));
    V3 bent=add(mul(axis,x),mul(g->pole,h));
    turn(a,g->top,u,bent,g->mix);
    turn(a,g->mid,sub(position(a,g->end),position(a,g->mid)),sub(mul(axis,d),bent),g->mix);
}
static float contact(V3 eye,V3 ray,V3 p,float radius){
    float depth=dot(sub(p,eye),ray);
    float off=len(perpendicular(sub(p,eye),ray));
    if(depth<0 || off>radius)return 1e6f;
    return depth-sqrtf(fmaxf(0,radius*radius-off*off));
}
static float body_depth(const Actor *a,V3 eye,V3 ray){
    float depth=1e6f;
    const char *parts[]={"cf_j_spine03","cf_j_spine01","cf_j_waist02","cf_j_head"};
    for(int i=0;i<4;i++){
        V3 center=position(a,bone(a,parts[i]));
        if(i==3)center.y+=.09f;
        depth=fminf(depth,contact(eye,ray,center,i==3?.11f:.12f));
    }
    return depth;
}
int pick_limb(const Actor *a,Motion *m,V3 eye,V3 ray){
    float nearest=body_depth(a,eye,ray)+.03f;
    int pick=-1;
    Grip selected={0};
    for(int i=0;i<5;i++){
        Grip *g=m->grip+i;
        if(g->top<0 || g->mid<0 || g->end<0)continue;
        V3 p=position(a,g->top),q=position(a,g->mid),r=position(a,g->end);
        for(int j=0;j<3;j++){
            V3 pt=j==0?r:j==1?segment_near_ray(eye,ray,q,r):segment_near_ray(eye,ray,p,q);
            float radius=i<2?.048f:.063f;
            if(i==4){pt=add(r,v(0,.09f,0));radius=.128f;}
            float z=contact(eye,ray,pt,radius);
            if(z<nearest && z<1e5f){
                nearest=z;pick=i;
                selected=*g;
                selected.proximal=j==2;
                if(!g->locked || i<4)selected.target=i==4?ZERO:j==2?q:r;
                selected.pole=unit(perpendicular(sub(q,p),unit(sub(r,p))));
            }
        }
    }
    if(pick>=0)m->grip[pick]=selected;
    return pick;
}
int pick_strand(const Actor *a,V3 eye,V3 ray){
    int best=-1;
    float nearest=body_depth(a,eye,ray);
    for(int i=0;i<a->nb;i++){
        const Bone *b=a->bones+i;
        if(!b->dynamic || !b->weighted || b->parent<0)continue;
        V3 p=position(a,i);
        if(len(sub(p,position(a,b->parent)))<.001f)continue;
        float d=contact(eye,ray,p,.038f);
        if(d<nearest){nearest=d;best=i;}
    }
    return best;
}
void brush(Actor *a,V3 eye,V3 ray,V3 delta) {
    float z=body_depth(a,eye,ray);
    int nearest=pick_strand(a,eye,ray);
    if(nearest>=0)z=fminf(z,dot(sub(position(a,nearest),eye),ray)+.03f);
    for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        if(!b->dynamic || !b->weighted)continue;
        V3 p=position(a,i),arm=sub(p,position(a,b->parent));
        float d=contact(eye,ray,p,.052f);
        if(d<z && d<1e5f){
            V3 impulse=cross(unit(arm),delta);
            b->velocity=add(b->velocity,mul(impulse,42));
            if(len(b->velocity)>3)b->velocity=mul(unit(b->velocity),3);
        }
    }
}
void reset_dynamics(Actor *a){
    for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        b->swing=b->velocity=ZERO;
        b->anchored=false;
    }
}
static void dynamics(Actor *a,Motion *m,float dt) {
    m->step+=dt;
    while(m->step>=1.f/60){
        m->step-=1.f/60;
        for(int i=0;i<a->nb;i++){
            Bone *b=a->bones+i;
            if(!b->dynamic || !b->weighted)continue;
            V3 p=position(a,i);
            for(int h=0;h<2;h++){
                V3 to=sub(p,position(a,m->grip[h].end));
                if(len(to)<.065f+fminf(b->spring.radius,.035f))b->velocity=add(b->velocity,mul(cross(v(0,-1,0),unit(to)),.15f));
            }
            V3 goal=ZERO;
            if(i==m->strand && b->parent>=0){
                V3 link=sub(p,position(a,b->parent));
                goal=mul(cross(unit(link),m->pull),1/fmaxf(.055f,len(link)));
                if(len(goal)>.22f)goal=mul(unit(goal),.22f);
            }
            float spring=2.8f,retention=.82f;
            if(b->spring.authored){
                Spring s=b->spring;
                spring=2.f+2.8f*s.elasticity+1.4f*s.stiffness;
                retention=.86f-.23f*s.damping;
                // Parent translation drives lag in world space. Ignore
                // teleports and reset the history on timeline jumps.
                V3 anchor=position(a,b->parent),delta=sub(anchor,b->anchor);
                if(b->anchored && !m->paused && len(delta)<.06f){
                    V3 lag=cross(unit(sub(p,anchor)),delta);
                    b->velocity=sub(b->velocity,mul(lag,24*(1-s.inertia)));
                }
                b->anchor=anchor;b->anchored=true;
                if(s.axis>=1 && s.axis<=3){
                    V3 axis=unit(column(a->bones[b->parent].world,s.axis-1));
                    goal=mul(axis,dot(goal,axis));
                    b->velocity=mul(axis,dot(b->velocity,axis));
                }
            }
            b->velocity=mul(sub(b->velocity,mul(sub(b->swing,goal),spring)),retention);
            b->swing=add(b->swing,mul(b->velocity,1.f/60));
            if(len(b->swing)>.24f)b->swing=mul(unit(b->swing),.24f);
        }
    }
    for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        if(!b->dynamic || !b->weighted || len(b->swing)<.0001f)continue;
        V3 axis_local=dir(inverse(a->bones[b->parent].world),b->swing);
        float weight=b->spring.authored?b->spring.weight:1;
        b->pose.r=qmul(axis(axis_local,len(b->swing)*weight),b->pose.r);
    }
    world_pose(a);
}
static void relaxed(Actor *a,Motion *m) {
    float wave=sinf(m->time*1.7f);
    for(int i=0;i<2;i++){
        int joint=m->grip[i].top;
        if(joint<0)continue;
        V3 dir=sub(position(a,m->grip[i].mid),position(a,joint));
        turn(a,joint,dir,v((i?1.f:-1.f)*.22f,-1,.05f*wave),1);
    }
    int spine=bone(a,"cf_j_spine03");
    if(spine>=0)a->bones[spine].pose.r=qmul(angles(.015f*wave,0,.013f*wave),a->bones[spine].pose.r);
}
static void tick(Actor *a,Motion *m,const Clip *clip,const Clip *prior,float dt) {
    dt=clampf(dt,0,.1f);
    m->clock+=dt;
    if(!m->paused){
        m->time+=dt*m->speed*(m->automatic?m->cadence:1);
        if(m->loop_end>m->loop_start && (m->time>=m->loop_end || m->time<m->loop_start)){
            m->time=m->loop_start+fmodf(fmaxf(0,m->time-m->loop_start),m->loop_end-m->loop_start);
            reset_dynamics(a);
            m->step=0;
        }
    }
    if(m->transition>0){
        if(!m->paused)m->previous_time+=dt*m->speed*(m->automatic?m->cadence:1);
        sample(a,prior,m->prior==NEUTRAL_STAND?0:m->previous_time);
        for(int i=0;i<a->base;i++)a->bones[i].previous=a->bones[i].pose;
    }
    // Hold a relaxed native frame while keeping blink and secondary motion live.
    sample(a,clip,m->external || m->current==NEUTRAL_STAND?0:m->time);
    if(m->current==NATIVE_CLIPS && !m->external)relaxed(a,m);
    if(m->external)vmd_apply(m->external,a,m->time);
    if(m->transition>0){
        if(!m->paused)m->transition=fmaxf(0,m->transition-dt/.75f);
        float x=m->transition*m->transition*(3-2*m->transition);
        for(int i=0;i<a->base;i++){
            Bone *b=a->bones+i;
            b->pose.t=lerp(b->pose.t,b->previous.t,x);
            b->pose.s=lerp(b->pose.s,b->previous.s,x);
            b->pose.r=slerp(b->pose.r,b->previous.r,x);
        }
        world_pose(a);
    }
    for(int i=0;i<5;i++){
        Grip *g=m->grip+i;
        float alpha=1-expf(-dt*(g->held?22:13));
        g->mix=mixf(g->mix,g->held || g->locked?1.f:0.f,alpha);
        if(i<4)solve(a,g,i>=2);
    }
    Grip *head=m->grip+4;
    m->look=lerp(m->look,m->tracking?mul(m->gaze,m->automatic?m->gaze_scale:1):ZERO,1-expf(-6*dt));
    V3 angle=lerp(m->look,head->target,head->mix);
    if(m->head>=0 && m->neck>=0){
        for(int i=0;i<2;i++){
            Bone *b=a->bones+(i?m->neck:m->head);
            float weight=i?.3f:.7f;
            b->pose.r=qmul(angles(weight*clampf(angle.y,-.42f,.42f),weight*clampf(angle.x,-.8f,.8f),0),b->pose.r);
        }
    }
    float blink=m->blink?clampf(1-fabsf(fmodf(m->clock,4.9f)-3.6f)*9,0,1):0;
    float eyelids[2]={blink,blink};
    if(m->eyes!=EYES_MOTION){
        eyelids[0]=m->eyes==EYES_HALF?.5f:(m->eyes==EYES_CLOSED || m->eyes==EYES_LEFT);
        eyelids[1]=m->eyes==EYES_HALF?.5f:(m->eyes==EYES_CLOSED || m->eyes==EYES_RIGHT);
    }else if(m->external && m->external->eye_keys)
        for(int side=0;side<2;side++)eyelids[side]=vmd_eye(m->external,m->time,side!=0);
    for(int i=a->base;i<a->nb;i++){
        Bone *b=a->bones+i;
        if(!strncmp(b->name,"cf_J_Eye_txdam",14))b->pose.s.y*=1-.93f*eyelids[strstr(b->name,"_R")!=NULL];
        if(!strncmp(b->name,"cf_J_hitomi_tx",14)){
            b->pose.t.x+=m->look.x*.022f;
            b->pose.t.y-=m->look.y*.02f;
        }
    }
    world_pose(a);
    if(m->physics)dynamics(a,m,dt);
}
void motion_update(Actor *a,Motion *m,const Clip *clip,float dt){
    if(clip && m->current==NEUTRAL_STAND)m->current=0;
    tick(a,m,clip,NULL,dt);
}
void seek_motion(Actor *a,Motion *m,float time){
    m->time=fmaxf(0,time);m->paused=true;m->automatic=false;
    m->transition=m->step=0;
    reset_dynamics(a);
}
void choose_clip(Motion *m,int next,bool automatic){
    m->loop_start=m->loop_end=0;
    if(m->external){m->external=NULL;m->current=NATIVE_CLIPS;m->time=0;}
    m->automatic=automatic;
    m->paused=false;
    if(m->current==next)return;
    m->previous_time=m->time;
    m->prior=m->current;
    m->transition=m->prior<NATIVE_CLIPS?1.f:0.f;
    m->current=next;
    m->time=0;
}
static void schedule_idle(Motion *m){
    static const struct {float seconds,rate,look;} style[]={
        {14,1,1},{10,1.12f,1.15f},{21,.88f,.72f},{16,.96f,.85f},{13,.95f,.46f},{24,.77f,.67f}
    };
    m->seed=1664525u*m->seed+1013904223u;
    float scatter=(m->seed>>8)*(1.f/16777216.f);
    int k=m->style;
    m->cadence=style[k].rate;m->gaze_scale=style[k].look;
    m->idle_interval=style[k].seconds*m->cadence*(.88f+.24f*scatter);
}
void idle_style(Motion *m,int style,uint32_t seed){
    if(style<0 || style>=IDLE_STYLES)return;
    m->style=style;m->seed=seed;
    choose_clip(m,style==1 || style==4?3:0,true);
    schedule_idle(m);
    m->idle_interval+=m->time;
}
void play(Actor *a,Motion *m,const Clip clips[NATIVE_CLIPS],float dt,bool switching){
    bool ready=m->automatic && m->strand<0 && !m->loop_end && !switching && !m->paused && !m->pose && !m->transition &&
        m->time>=m->idle_interval && clips[0].tracks && clips[3].tracks && clips[0].loop && clips[3].loop;
    for(int i=0;i<5;i++)if(m->grip[i].held || m->grip[i].locked || m->grip[i].mix>.001f)ready=false;
    if(ready && (m->current==0 || m->current==3) && fmodf(m->time,clips[m->current].duration)<.18f){
        choose_clip(m,m->current?0:3,true);
        schedule_idle(m);
    }
    tick(a,m,display_clip(clips,m->current),display_clip(clips,m->prior),dt);
}
