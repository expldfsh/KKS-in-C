#include "motion.h"

V3 position(const Actor *a,int index) {
    return index<0?ZERO:column(a->bones[index].world,3);
}
Motion motion_start(Actor *a){
    Motion m={.strand=-1,.current=NEUTRAL_STAND,.blink=!a->no_blink,.physics=true,.speed=1,.idle_interval=14,.cadence=1,.gaze_scale=1,.seed=17};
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
    m.hips=bone(a,"cf_j_waist02");m.chest=bone(a,"cf_j_spine03");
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
static bool mobile(const Bone *b){
    return b->dynamic && b->weighted && b->parent>=0 && !b->spring.root && len(b->rest.t)>.0001f;
}
int pick_strand(const Actor *a,V3 eye,V3 ray){
    int best=-1;
    float nearest=body_depth(a,eye,ray);
    for(int i=0;i<a->nb;i++){
        const Bone *b=a->bones+i;
        if(!mobile(b))continue;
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
        if(!mobile(b))continue;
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
        b->particle=(Particle){0};
    }
}
static V3 capsule_delta(V3 p,V3 start,V3 end){
    V3 axis=sub(end,start);
    float t=clampf(dot(axis,sub(p,start))/fmaxf(dot(axis,axis),1e-8f),0,1);
    return sub(p,add(start,mul(axis,t)));
}
// Some packaged chains leave null collider references for the character
// controller to populate. Respect existing intersections in the rest pose.
V3 limit_swing(V3 rest,V3 trial,V3 start,V3 end,float radius){
    V3 delta=capsule_delta(trial,start,end);
    if(dot(delta,delta)>=radius*radius)return trial;
    V3 initial=capsule_delta(rest,start,end);
    float distance=len(delta),bound=fminf(radius,len(initial));
    if(distance>=bound)return trial;
    V3 outside=distance>1e-6f?unit(delta):unit(initial);
    return add(trial,mul(outside,bound-distance));
}
static V3 body_contact(Actor *a,Motion *m,V3 rest,V3 trial,float size){
    if(m->hips>=0 && m->chest>=0)
        trial=limit_swing(rest,trial,position(a,m->hips),position(a,m->chest),.10f+size);
    for(int j=0;j<4;j++){
        Grip *limb=m->grip+j;
        if(limb->top<0 || limb->mid<0)continue;
        V3 root=position(a,limb->top),joint=position(a,limb->mid);
        float radius=clampf(len(sub(root,joint))*.16f,.022f,.079f);
        trial=limit_swing(rest,trial,root,joint,radius+size);
        if(limb->end>=0)trial=limit_swing(rest,trial,joint,position(a,limb->end),radius*.77f+size);
    }
    return trial;
}
// Simulate the positions of the prefab hierarchy before writing any rotations.
// The animated link vector stays fixed for the entire pass. In particular,
// bending a parent must not bend the child's elastic target a second time.
static V3 constrain(V3 p,V3 start,V3 link,Spring s){
    V3 goal=add(start,link),d=sub(p,goal);
    float limit=2*len(link)*(1-s.stiffness)*s.weight;
    if(len(d)>limit)p=add(goal,mul(unit(d),limit));
    return p;
}
static void predict(PointState *p,V3 start,V3 link,V3 movement,V3 force,Spring s,bool integrate){
    if(integrate){
        V3 velocity=mul(sub(p->at,p->previous),1-s.damping);
        p->previous=add(p->at,mul(movement,s.inertia));
        p->at=add(p->previous,add(velocity,force));
        p->at=lerp(p->at,add(start,link),s.elasticity);
    }else{
        p->at=add(p->at,movement);
        p->previous=add(p->previous,movement);
    }
    p->at=constrain(p->at,start,link,s);
}
static V3 fixed_length(V3 start,V3 link,V3 p){
    V3 d=sub(p,start);
    float n=len(d);
    return add(start,n>1e-8f?mul(d,len(link)/n):link);
}
typedef struct {V3 a,b;float radius;bool inside;} Capsule;
static void world_colliders(const Actor *a,Capsule *out){
    for(int i=0;i<a->colliders;i++){
        Collider c=a->collider[i];
        Mat frame=a->bones[c.joint].world;
        V3 center=point(frame,c.center);
        // KKS uses Z scale for the radius and (height - radius)/2
        // along the selected local axis, including on nonuniform joints.
        V3 offset=mul(column(frame,c.axis),.5f*fmaxf(0,c.height-c.radius));
        out[i]=(Capsule){sub(center,offset),add(center,offset),c.radius*len(column(frame,2)),c.inside};
    }
}
static V3 collide(const Capsule *shapes,int count,V3 p,float particle){
    for(int i=0;i<count;i++){
        Capsule c=shapes[i];
        float radius=c.inside?fmaxf(0,c.radius-particle):c.radius+particle;
        V3 d=capsule_delta(p,c.a,c.b);
        float sq=dot(d,d);
        if(sq>0 && (c.inside?sq>radius*radius:sq<radius*radius))
            p=add(p,mul(d,radius/sqrtf(sq)-1));
    }
    return p;
}
// Unity direction transforms use the composed quaternion. The columns
// of a scaled hierarchy can be skew even after normalization.
static V3 rotate_vector(V4 rotation,V3 vector){
    V3 q=xyz(rotation),t=mul(cross(q,vector),2);
    return add(vector,add(mul(t,rotation.w),cross(q,t)));
}
static V4 conjugate(V4 q){return v4(mul(xyz(q),-1),q.w);}
static V3 rotation_axis(V4 q,int i){
    return rotate_vector(q,v(i==0,i==1,i==2));
}
static void solve_point(PointState *p,V3 start,V3 link,V4 parent,Spring s,const Particle *root,
                        int step,const Capsule *shapes,int count){
    predict(p,start,link,step?ZERO:root->movement,root->force,s,root->steps>0);
    if(root->steps){
        if(s.contacts)p->at=collide(shapes,count,p->at,s.radius*root->scale);
        if(s.axis>=1 && s.axis<=3){
            V3 normal=rotation_axis(parent,s.axis-1);
            p->at=add(start,perpendicular(sub(p->at,start),normal));
        }
    }
    p->at=fixed_length(start,link,p->at);
}
static void aim_link(Actor *a,Bone *b,V4 parent,V3 local,V3 endpoint){
    V3 target=sub(endpoint,b->particle.joint.at);
    // A mirrored component (or its immediate parent) reverses the
    // matching world direction once, even when both scales are negative.
    int owner=b->spring.owner;
    unsigned reflected=0;
    for(int k=0;k<2 && owner>=0;k++){
        const Bone *frame=a->bones+owner;
        V3 scale=frame->pose.s;
        unsigned mask=(scale.x<0) | ((scale.y<0)<<1) | ((scale.z<0)<<2);
        for(int axis=0;axis<3;axis++)if((mask&~reflected)&(1u<<axis)){
            V3 n=rotation_axis(frame->particle.rotation,axis);
            target=sub(target,mul(n,2*dot(target,n)));
        }
        reflected|=mask;
        owner=frame->parent;
    }
    target=rotate_vector(conjugate(parent),target);
    V3 original=rotate_vector(b->pose.r,local);
    if(len(original)>1e-6f && len(target)>1e-6f)
        b->pose.r=qnorm(qmul(between(original,target),b->pose.r));
}
static void update_particles(Actor *a,Motion *m,float dt){
    Capsule shapes[MAX_COLLIDERS];
    world_colliders(a,shapes);
    for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        V4 parent=b->parent<0?IDQ:a->bones[b->parent].particle.rotation;
        b->particle.rotation=qnorm(qmul(parent,b->pose.r));
    }
    int loops=1;
    for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        Spring s=b->spring;
        if(!b->dynamic || !s.authored)continue;
        Particle *p=&b->particle;
        V3 at=position(a,i);
        if(!p->ready){
            p->ready=true;
            p->joint.at=p->joint.previous=at;
            // EndLength extrapolates the last link. EndOffset is authored
            // in the component frame. Neither creates a new skin joint.
            if(!b->children && (s.end_length>0 || len(s.end_offset)>0)){
                V3 axis=s.end_length>0?mul(sub(at,position(a,b->parent)),s.end_length):
                    rotate_vector(a->bones[s.owner].particle.rotation,s.end_offset);
                p->tip_local=dir(inverse(b->world),axis);
                p->tip.at=p->tip.previous=add(at,axis);
            }
            p->owner=position(a,s.owner);
            p->local_gravity=rotate_vector(conjugate(p->rotation),s.gravity);
        }
        if(!s.root)continue;
        V3 owner=position(a,s.owner);
        p->movement=sub(owner,p->owner);
        p->owner=owner;
        p->joint.at=at;
        V3 down=unit(s.gravity);
        V3 local=rotate_vector(p->rotation,p->local_gravity);
        V3 gravity=sub(s.gravity,mul(down,fmaxf(0,dot(local,down))));
        p->scale=len(column(a->bones[s.owner].world,0));
        p->force=mul(add(s.force,gravity),p->scale);
        p->steps=0;
        if(!m->paused && !m->pose && dt>0){
            if(s.rate==0)p->steps=1;
            else{
                p->elapsed+=dt*s.rate;
                p->steps=(int)fminf(3,p->elapsed);
                p->elapsed=p->steps==3?0:p->elapsed-p->steps;
            }
        }
        if(p->steps>loops)loops=p->steps;
    }
    for(int step=0;step<loops;step++)for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        Spring s=b->spring;
        if(!b->dynamic || !s.authored)continue;
        Particle *root=&a->bones[s.chain].particle,*p=&b->particle;
        if(step && step>=root->steps)continue;
        if(!s.root && b->parent>=0){
            Bone *parent=a->bones+b->parent;
            if(parent->spring.chain!=s.chain || !parent->particle.ready)continue;
            V3 link=sub(position(a,i),position(a,b->parent));
            solve_point(&p->joint,parent->particle.joint.at,link,parent->particle.rotation,s,root,step,shapes,a->colliders);
        }
        if(!b->children && len(p->tip_local)>0)
            solve_point(&p->tip,p->joint.at,dir(b->world,p->tip_local),p->rotation,s,root,step,shapes,a->colliders);
    }
    // Apply one world-space endpoint per joint. Rotate the parent only
    // when it has a single child, never pivot a whole fork toward one tip.
    for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        V4 rotation=b->parent>=0?a->bones[b->parent].particle.rotation:IDQ;
        Mat parent=b->parent>=0?a->bones[b->parent].world:identity();
        if(b->particle.ready && !b->spring.root){
            V3 local=point(inverse(parent),b->particle.joint.at);
            if(len(local)<10)b->pose.t=local;
        }
        if(b->particle.ready && b->children==1 && i+1<a->nb){
            Bone *child=b+1;
            if(child->parent==i && child->particle.ready && child->spring.chain==b->spring.chain)
                aim_link(a,b,rotation,child->pose.t,child->particle.joint.at);
        }else if(b->particle.ready && !b->children && len(b->particle.tip_local)>0)
            aim_link(a,b,rotation,b->particle.tip_local,b->particle.tip.at);
        b->particle.rotation=qnorm(qmul(rotation,b->pose.r));
        b->world=mm(parent,transform(b->pose));
    }
}
// Manual brushing remains additive. Unauthored fallback links respond
// to limb contact and motion, without applying extra wind to authored hair.
static void dynamics(Actor *a,Motion *m,float dt) {
    m->step+=dt;
    int steps=(int)(m->step*60.f);
    m->step-=steps/60.f;
    update_particles(a,m,dt);
    for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        if(!mobile(b))continue;
        Spring s=b->spring;
        V3 p=position(a,i),link=sub(p,position(a,b->parent));
        float length=len(link);
        if(length<.0001f)continue;
        V3 along=unit(link);
        float spring=s.authored?2.f+2.8f*s.elasticity+1.4f*s.stiffness:2.8f;
        float retention=s.authored?.86f-.23f*s.damping:.82f;
        V3 goal=ZERO;
        // Collide with the wrist and forearm capsules, not just the hand point.
        if(!s.authored)for(int h=0;h<2;h++){
            Grip *g=m->grip+h;
            if(g->end<0 || g->mid<0)continue;
            V3 start=position(a,g->mid),arm=sub(position(a,g->end),start);
            float t=clampf(dot(arm,sub(p,start))/fmaxf(dot(arm,arm),1e-6f),0,1);
            V3 to=sub(p,add(start,mul(arm,t)));
            float gap=.043f+fminf(s.radius,.035f)-len(to);
            if(gap>0 && len(to)>.0001f)
                goal=add(goal,mul(cross(along,unit(to)),fminf(.1f,gap/fmaxf(length,.08f))));
        }
        if(i==m->strand)goal=mul(cross(along,m->pull),1/fmaxf(.035f,length));
        if(len(goal)>.22f)goal=mul(unit(goal),.22f);
        Mat parent=a->bones[b->parent].world;
        V3 lock=ZERO;
        if(s.axis>=1 && s.axis<=3)lock=unit(column(parent,s.axis-1));
        // Measure motion at the unmodified endpoint. Rotation about a stationary
        // socket and IK edits while paused both contribute to the inertial lag.
        V3 delta=sub(p,b->anchor),impulse=ZERO;
        if(steps){
            if(!s.authored && b->anchored && len(delta)<.09f)
                impulse=mul(cross(along,delta),-6.f*(1-s.inertia)/(steps*fmaxf(length,.06f)));
            b->anchor=p;b->anchored=true;
        }
        for(int step=0;step<steps;step++){
            V3 target=goal;
            b->velocity=add(b->velocity,impulse);
            b->velocity=mul(sub(b->velocity,mul(sub(b->swing,target),spring)),retention);
            if(s.axis>=1 && s.axis<=3)b->velocity=mul(lock,dot(b->velocity,lock));
            if(len(b->velocity)>4)b->velocity=mul(unit(b->velocity),4);
            b->swing=add(b->swing,mul(b->velocity,1.f/60));
            if(len(b->swing)>.24f)b->swing=mul(unit(b->swing),.24f);
        }
        if(len(b->swing)<.00001f)continue;
        float weight=s.authored?s.weight:1;
        // Move the endpoint itself. A leaf rotated around its own pivot
        // would leave every vertex near that pivot virtually stationary.
        V4 q=axis(b->swing,len(b->swing)*weight);
        V3 moved=dir(transform((TRS){ZERO,q,ONE}),link);
        if(!s.authored){
            V3 at=column(parent,3);
            V3 limited=body_contact(a,m,p,add(at,moved),fminf(s.radius,.03f));
            V3 adjusted=sub(limited,at);
            if(len(adjusted)>1e-5f)moved=mul(unit(adjusted),length);
        }
        V3 local=dir(inverse(parent),moved);
        if(!(len(local)>.00001f && len(local)<2))continue;
        V4 change=between(b->pose.t,local);
        b->pose.t=local;
        b->pose.r=qnorm(qmul(slerp(IDQ,change,.42f),b->pose.r));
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
// Keep the blink generator independent of idle selection and of animation
// time. Seeking or changing clothing must not restart an in-flight blink.
static float blink_random(Blink *b){
    b->seed=1664525u*b->seed+1013904223u;
    return (b->seed>>8)*(1.f/16777216.f);
}
static float blink_rate(const Actor *a,Motion *m,float dt){
    enum { START, WAITING, CLOSING, OPENING };
    Blink *b=&m->lids;
    if(!m->blink || m->eyes!=EYES_MOTION || (m->external && m->external->eye_keys)){
        b->stage=START;
        return 1;
    }
    // The controller chooses a delay in units of 0.2 s and varies the
    // opening and closing speeds independently. Hold is counted in frames.
    float speed=a->blink_speed>0?a->blink_speed:.15f;
    if(b->stage==START){
        int frequency=a->blink_frequency>0?a->blink_frequency:30;
        b->remaining=.2f*(int)(frequency*blink_random(b));
        b->stage=WAITING;
    }
    b->remaining=fmaxf(0,b->remaining-dt);
    if(b->stage==WAITING){
        if(!b->remaining && dt>0){
            b->stage=CLOSING;
            b->remaining=b->duration=speed+.05f*blink_random(b);
            b->hold=1+(int)(3*blink_random(b));
        }
        return 1;
    }
    float fraction=b->remaining/b->duration;
    if(b->stage==CLOSING){
        if(!b->remaining && dt>0 && --b->hold<=0){
            b->stage=OPENING;
            b->remaining=b->duration=speed+.05f*blink_random(b);
        }
        return fraction;
    }
    if(!b->remaining)b->stage=START;
    return 1-fraction;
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
    float rate=blink_rate(a,m,dt);
    a->brow=1-face_open(1-a->rest_brow,a->independent_brow?1:rate);
    V3 correct=a->lid_correction;
    float maximum=1-a->rest_lids;
    float pitch=m->look.y;
    float lift=(pitch<0?correct.x:-correct.y)*sqrtf(fabsf(pitch));
    lift-=correct.z*sqrtf(fabsf(m->look.x));
    lift=clampf(lift,-fmaxf(correct.y,correct.z),correct.x);
    float open=fminf(maximum,1-correct.x)+maximum*lift;
    float blink=1-face_open(open,rate);
    float eyelids[2]={blink,blink};
    if(m->eyes!=EYES_MOTION){
        eyelids[0]=m->eyes==EYES_HALF?.5f:(m->eyes==EYES_CLOSED || m->eyes==EYES_LEFT);
        eyelids[1]=m->eyes==EYES_HALF?.5f:(m->eyes==EYES_CLOSED || m->eyes==EYES_RIGHT);
    }else if(m->external && m->external->eye_keys)
        for(int side=0;side<2;side++)eyelids[side]=vmd_eye(m->external,m->time,side!=0);
    a->eyelids[0]=eyelids[0];a->eyelids[1]=eyelids[1];
    a->eye_look=m->look;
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
