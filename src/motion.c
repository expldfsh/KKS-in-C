#include "motion.h"
#include <string.h>

V3 position(const Actor *a,int index) {
    return index<0?ZERO:column(a->bones[index].world,3);
}
Motion motion_start(Actor *a){
    Motion m={.current=DEFAULT_POSE,.blink=!a->no_blink,.physics=true};
    motion_bind(&m,a);
    return m;
}
void motion_bind(Motion *m,Actor *a){
    const char *names[][3]={
        {"cf_j_arm00_L","cf_j_forearm01_L","cf_j_hand_L"},
        {"cf_j_arm00_R","cf_j_forearm01_R","cf_j_hand_R"},
        {"cf_j_thigh00_L","cf_j_leg01_L","cf_j_leg03_L"},
        {"cf_j_thigh00_R","cf_j_leg01_R","cf_j_leg03_R"}
    };
    for(int i=0;i<4;i++){
        m->limbs[i]=(Limb){bone(a,names[i][0]),bone(a,names[i][1]),bone(a,names[i][2])};
    }
    m->hips=bone(a,"cf_j_waist02");m->chest=bone(a,"cf_j_spine03");
}
static bool mobile(const Bone *b){
    return b->dynamic && b->weighted && b->parent>=0 && !b->spring.root && len(b->rest.t)>.0001f;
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
        Limb *limb=m->limbs+j;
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
        if(s.stiffness<1){
            // A passing cursor moves the link without towing it. Translate
            // both Verlet samples so the next tick keeps the chain's own
            // velocity rather than accelerating on every motion event.
            p->previous=add(p->previous,p->impulse);
            p->at=add(p->at,p->impulse);
            p->impulse=ZERO;
        }
        p->at=lerp(p->at,add(start,link),s.elasticity);
    }else{
        p->at=add(p->at,movement);
    }
    p->at=constrain(p->at,start,link,s);
    if(s.stiffness>=1 && dot(p->impulse,p->impulse)>0){
        // Like collider contact, this is a temporary displacement, never
        // a change to the rest pose. Release over successive physics ticks.
        p->at=add(p->at,p->impulse);
        if(integrate){
            p->impulse=mul(p->impulse,expf(-12.f/(s.rate>0?s.rate:60)));
            if(dot(p->impulse,p->impulse)<1e-12f)p->impulse=ZERO;
        }
    }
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
static bool thigh(const Actor *a,int i){
    Collider c=a->collider[i];
    return !c.inside && c.radius>0 && !strncmp(a->bones[c.joint].name,"cf_hit_thigh",12);
}
void panel_capsules(const Actor *a,V4 out[2*PANEL_CAPS]){
    Capsule shapes[MAX_COLLIDERS];
    world_colliders(a,shapes);
    int n=0;
    for(int i=0;i<a->colliders && n<2*PANEL_CAPS;i++)if(thigh(a,i)){
        Capsule c=shapes[i];
        V3 axis=sub(c.b,c.a);
        out[n++]=v4(c.a,c.radius);
        out[n++]=v4(axis,1.f/fmaxf(dot(axis,axis),1e-12f));
    }
    while(n<2*PANEL_CAPS)out[n++]=(V4){0};
}
// The middle of a skinned panel can pierce an inner layer even when
// both neighboring links are clear. Blend the authored contact radii
// with the same weights, fading to zero on the rigid waist.
float panel_clearance(const Actor *a,const Mesh *m,int vertex){
    const Vertex *p=m->vertices+vertex;
    float gap=0;
    for(int k=0;k<4;k++)if(p->weights[k]>0)
        gap+=p->weights[k]*a->bones[m->bones[p->joints[k]].joint].spring.panel_radius;
    return gap;
}
static void fit_mounts(Actor *a,const Capsule *shapes){
    // A bead bigger than its link can enclose the attachment itself.
    // For a first accessory link whose entire swing is inside a body
    // collider, fit the pad to the space available in the dressed pose.
    // Do this once, so turning the head cannot flip the contact radius.
    for(int i=0;i<a->ns;i++){
        const Surface *s=a->surfaces+i;
        if(s->kind!=ACCESSORY || s->hidden)continue;
        for(int j=0;j<s->mesh.nb;j++){
            int index=s->mesh.bones[j].joint;
            Bone *b=a->bones+index;
            Spring *p=&b->spring;
            if(!b->weighted || !b->dynamic || !p->authored || p->root || !p->contacts ||
               b->parent!=p->chain || !p->radius)continue;
            V3 at=position(a,index),pin=position(a,p->chain);
            float scale=len(column(a->bones[p->owner].world,0));
            float size=p->radius*scale,reach=len(sub(at,pin)),gap=size;
            if(size<=reach)continue;
            for(int k=0;k<a->colliders;k++){
                Capsule c=shapes[k];
                if(c.inside || len(capsule_delta(pin,c.a,c.b))+reach>=size+c.radius)continue;
                gap=fminf(gap,fmaxf(0,len(capsule_delta(at,c.a,c.b))-c.radius));
            }
            p->pin_overlap=(size-gap)/scale;
        }
    }
}
// Separate point colliders leave a channel between the thighs. The
// cloth spanning that channel can cut through a leg even when every
// spring is clear. Keep the side of the support surface from the fitted
// rest pose. Only bind weighted garment links with authored thickness.
void bind_panels(Actor *a){
    Capsule shapes[MAX_COLLIDERS];
    int legs[MAX_COLLIDERS],count=0;
    for(int i=0;i<a->colliders;i++)if(thigh(a,i))legs[count++]=i;
    world_colliders(a,shapes);
    fit_mounts(a,shapes);
    if(!count)return;
    for(int i=0;i<a->ns;i++){
        const Surface *s=a->surfaces+i;
        if(s->kind!=CLOTH || s->hidden)continue;
        for(int k=0;k<s->mesh.nb;k++){
            int joint=s->mesh.bones[k].joint;
            Bone *b=a->bones+joint;
            Spring *link=&b->spring;
            if(!b->weighted || !b->dynamic || !link->authored || link->root || link->support ||
               !link->contacts || link->radius<=0 || link->axis)continue;
            V3 p=position(a,joint);
            float thickness=link->radius*len(column(a->bones[link->owner].world,0));
            float best=len(sub(p,position(a,b->parent)));
            for(int j=0;j<count;j++){
                int l=legs[j];
                Capsule c=shapes[l];
                const Bone *frame=a->bones+a->collider[l].joint;
                V3 d=capsule_delta(p,c.a,c.b);
                // Between a matching left/right pair use the tangent
                // across both axes. On the outside use the round capsule.
                for(int n=0;n<count;n++){
                    int r=legs[n];
                    const char *name=a->bones[a->collider[r].joint].name;
                    if(l==r || strncmp(frame->name,name,strlen(frame->name)-1))continue;
                    V3 other=capsule_delta(p,shapes[r].a,shapes[r].b);
                    V3 span=sub(d,other);
                    if(dot(d,span)>0 && dot(other,span)<0)d=perpendicular(d,unit(span));
                }
                float distance=len(d),gap=distance-(c.radius+thickness);
                if(distance<c.radius || gap>=best)continue;
                best=gap;
                link->support=l+1;
                V3 side=mul(d,fminf(1,(c.radius+thickness)/distance));
                link->side=dir(inverse(frame->world),side);
            }
            if(!link->support || count>PANEL_CAPS)continue;
            link->panel_radius=thickness;
            // A weighted anchor also drives the first span. Keep its
            // transform pinned and constrain only the attached fabric.
            Bone *parent=a->bones+b->parent;
            if(b->parent==link->chain && parent->children==1)
                parent->spring.panel_radius=thickness;
        }
    }
    // An unpadded hanging strip can be attached above a fitted skirt
    // in the same garment. Keep its outside layer clear of the skirt
    // even if the two sets of controls are in different renderers.
    if(count>PANEL_CAPS)return;
    for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        Spring *s=&b->spring;
        if(!b->dynamic || !b->weighted || !s->authored || s->root || s->radius ||
           !s->contacts || s->stiffness>0 || s->axis || s->force.y>=0)continue;
        V3 root=position(a,s->chain);
        V3 span=sub(position(a,i),root);
        if(-span.y<=fabsf(span.x) || -span.y<=fabsf(span.z))continue;
        float outer=0,top=-INFINITY,thickness=0;
        V3 origin=position(a,s->owner);
        for(int j=0;j<a->nb;j++){
            const Spring *panel=&a->bones[j].spring;
            if(!panel->support || panel->owner!=s->owner)continue;
            V3 p=position(a,panel->chain);
            outer=fmaxf(outer,fabsf(p.x-origin.x));
            top=fmaxf(top,p.y);
            thickness=fmaxf(thickness,panel->panel_radius);
        }
        if(thickness>0 && root.y>top && fabsf(root.x-origin.x)>outer){
            // Separate the two mid-surfaces by both half thicknesses.
            s->panel_radius=2*thickness;
            s->side=sub(position(a,i),position(a,b->parent));
        }
    }
}
// Intersect the support plane with the link sphere before resolving
// individual capsule contacts. Keep both the root and bone length fixed.
static V3 support_panel(V3 at,V3 start,V3 link,V3 side,float particle,Capsule c){
    V3 n=unit(side),d=sub(at,start);
    float reach=len(link);
    float depth=fminf(len(side),particle+c.radius)-dot(capsule_delta(at,c.a,c.b),n);
    if(depth<=0)return at;
    float along=dot(d,n)+depth;
    V3 tangent=perpendicular(d,n);
    if(fabsf(along)>=reach || len(tangent)<1e-7f)return at;
    V3 moved=add(mul(n,along),mul(unit(tangent),sqrtf(fmaxf(0,reach*reach-along*along))));
    return dot(moved,link)>0?add(start,moved):at;
}
// from and to are screen rays with unit depth on the camera axis.
// Intersect the whole pointer segment at the depth of each moving link.
// This keeps fast swipes local, even when the OS coalesces motion events.
static bool obscured(V3 eye,V3 end,const Capsule *shapes,int count){
    V3 ray=unit(sub(end,eye));
    for(int i=0;i<count;i++){
        Capsule c=shapes[i];
        if(c.inside)continue;
        // The closest axis point may be behind a mounted accessory
        // even though the ray already entered the volume containing it.
        V3 mount=capsule_delta(end,c.a,c.b);
        if(dot(mount,mount)<c.radius*c.radius)return true;
        V3 near=segment_near_ray(eye,ray,c.a,c.b);
        if(dot(sub(near,end),ray)>=0 || dot(sub(near,eye),ray)<=0)continue;
        V3 offset=perpendicular(sub(near,eye),ray);
        if(dot(offset,offset)<c.radius*c.radius)return true;
    }
    return false;
}
// from and to are camera rays at unit forward depth. Project the same
// sweep to each mobile joint's depth before measuring contact in world units.
void sweep_dynamics(Actor *a,V3 eye,V3 forward,V3 from,V3 to){
    const float hover_gain=1.65f;
    V3 stroke=sub(to,from);
    float span=len(stroke);
    if(!(span>1e-7f && span<10))return;
    V3 along=mul(stroke,1/span);
    Capsule shapes[MAX_COLLIDERS];
    world_colliders(a,shapes);
    for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        if(!mobile(b))continue;
        Spring s=b->spring;
        if(s.authored && s.weight<=0)continue;
        V3 end=position(a,i),link=sub(end,position(a,b->parent));
        float length=len(link);
        if(length<1e-5f)continue;
        float depth=dot(sub(end,eye),forward);
        if(depth<.01f)continue;
        V3 offset=sub(sub(end,eye),mul(from,depth));
        float at=dot(offset,along);
        // Only the length inside the contact disk transfers momentum.
        // A single long event and subdivided events sweep the same disk.
        float radius=.04f+fminf(s.radius,.04f);
        float gap2=radius*radius-dot(offset,offset)+at*at;
        if(gap2<=0)continue;
        float half=sqrtf(gap2);
        float travel=fminf(span*depth,at+half)-fmaxf(0,at-half);
        if(travel<=0 || obscured(eye,end,shapes,a->colliders))continue;
        V3 direction=perpendicular(along,unit(link));
        float fraction=travel/(2*radius);
        if(s.authored){
            // A fully stiff chain rejects all forces, but still accepts
            // external contact after stiffness. Limit deflection by both
            // the brush radius and the distance from the anchored root.
            PointState *p=&b->particle.joint;
            float reach=len(sub(end,position(a,s.chain)));
            float limit=hover_gain*.25f*length*fminf(.25f,radius/fmaxf(reach,length));
            V3 push=add(p->impulse,mul(direction,limit*fraction*s.weight));
            p->impulse=len(push)>limit?mul(unit(push),limit):push;
        }else{
            // Preserve any existing collision velocity. Limit only the
            // part imparted by hovering, including coalesced events.
            const float speed=hover_gain*.75f;
            V3 spin=mul(cross(unit(link),direction),fraction*speed);
            float limit=fmaxf(speed,len(b->velocity));
            b->velocity=add(b->velocity,spin);
            if(len(b->velocity)>limit)b->velocity=mul(unit(b->velocity),limit);
        }
    }
}
static V3 collide(const Capsule *shapes,int count,V3 p,float particle,V3 start,float length){
    for(int i=0;i<count;i++){
        Capsule c=shapes[i];
        float radius=c.inside?fmaxf(0,c.radius-particle):c.radius+particle;
        V3 d=capsule_delta(p,c.a,c.b);
        float sq=dot(d,d);
        if(sq<=0 || (c.inside?sq<=radius*radius:sq>=radius*radius))continue;
        // A link entirely inside the collider cannot escape. A radial
        // push there only feeds a spurious impulse into the next tick.
        if(!c.inside && radius>length+len(capsule_delta(start,c.a,c.b)))continue;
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
// The sign of the directional derivative of squared overlap tells us
// which way to move along the link's arc when two contacts compete.
static float contact_slope(V3 p,V3 tangent,float particle,const Capsule *shapes,int count){
    float slope=0;
    for(int i=0;i<count;i++){
        Capsule c=shapes[i];
        float r=c.inside?fmaxf(0,c.radius-particle):c.radius+particle;
        V3 d=capsule_delta(p,c.a,c.b);
        float d2=dot(d,d);
        if(d2<1e-16f || (c.inside?d2<=r*r:d2>=r*r))continue;
        slope+=dot(d,tangent)*(1-r/sqrtf(d2));
    }
    return slope;
}
// Length normalization can pull a projected joint back inside a thigh
// or waist capsule. Intersect the link sphere with the contact sphere at
// the nearest point on the capsule. Of that circle, keep the point closest
// to the predicted link. Re-evaluate the nearest point as it slides.
static V3 fit_arc(V3 p,V3 start,V3 plane,float particle,const Capsule *shapes,int count,bool *conflict){
    V3 best=p;
    float best_error=INFINITY;
    float length2=dot(sub(p,start),sub(p,start));
    for(int pass=0;pass<=4;pass++){
        float error=0;
        V3 next=p;
        for(int i=0;i<count;i++){
            Capsule c=shapes[i];
            float r=c.inside?fmaxf(0,c.radius-particle):c.radius+particle;
            V3 delta=capsule_delta(p,c.a,c.b);
            float d2=dot(delta,delta);
            if(c.inside?d2<=r*r:d2>=r*r)continue;
            float penetration=r-sqrtf(d2);
            error+=penetration*penetration;
            if(pass==4)continue;
            V3 at=sub(next,start);
            V3 center=sub(at,capsule_delta(next,c.a,c.b));
            float target=.5f*(length2+dot(center,center)-r*r);
            if(c.inside?dot(at,center)>=target:dot(at,center)<=target)continue;
            V3 axis=perpendicular(center,plane);
            float n=len(axis);
            if(n<1e-7f)continue;
            axis=mul(axis,1/n);
            float along=target/n,side2=length2-along*along;
            V3 tangent=perpendicular(at,axis);
            float tangent2=dot(tangent,tangent);
            // An embedded root may make the constraints incompatible.
            // Do not stretch, flip, or invent an arbitrary bend direction.
            if(side2<0 || tangent2<1e-14f)continue;
            V3 link=add(mul(axis,along),mul(tangent,sqrtf(side2/tangent2)));
            if(dot(link,sub(best,start))>=0)next=add(start,link);
        }
        if(error>=best_error)break;
        best=p;
        best_error=error;
        if(error<1e-12f || pass==4)break;
        *conflict=true;
        V3 chord=sub(next,p);
        if(dot(chord,chord)<1e-14f)break;
        // Projecting onto one surface can penetrate a second. A sign
        // change brackets the minimum overlap between both projections.
        if(contact_slope(next,perpendicular(chord,unit(sub(next,start))),particle,shapes,count)>0){
            float lo=0,hi=1;
            for(int k=0;k<12;k++){
                float t=(lo+hi)*.5f;
                V3 at=fixed_length(start,sub(p,start),lerp(p,next,t));
                V3 tangent=perpendicular(chord,unit(sub(at,start)));
                if(contact_slope(at,tangent,particle,shapes,count)<0)lo=t;
                else hi=t;
            }
            return fixed_length(start,sub(p,start),lerp(p,next,hi));
        }
        p=next;
    }
    return best;
}
static float overlap(V3 p,float particle,const Capsule *shapes,int count){
    float error=0;
    for(int i=0;i<count;i++){
        Capsule c=shapes[i];
        float r=c.inside?fmaxf(0,c.radius-particle):c.radius+particle;
        float d=len(capsule_delta(p,c.a,c.b))-r;
        if(c.inside?d>0:d<0)error+=d*d;
    }
    return error;
}
// On the link sphere each neighboring sphere bounds a half-space.
// The two boundary planes meet in a line. Its nearest intersection
// with the link sphere can clear both contacts without changing length.
// Refit the local spheres when their centers slide on capsule axes.
static V3 contact_pair(V3 p,V3 start,float particle,Capsule a,Capsule b){
    V3 guide=sub(p,start),q=p;
    float l2=dot(guide,guide);
    float ra=a.radius+particle,rb=b.radius+particle;
    for(int pass=0;pass<5;pass++){
        V3 ca=sub(sub(q,start),capsule_delta(q,a.a,a.b));
        V3 cb=sub(sub(q,start),capsule_delta(q,b.a,b.b));
        float la=len(ca);
        if(la<1e-7f)return p;
        V3 x=mul(ca,1/la),y=perpendicular(cb,x);
        float ly=len(y);
        if(ly<1e-7f)return p;
        y=mul(y,1/ly);
        V3 z=cross(x,y);
        float u=(l2+dot(ca,ca)-ra*ra)*.5f/la;
        float v=((l2+dot(cb,cb)-rb*rb)*.5f-u*dot(x,cb))/ly;
        float w2=l2-u*u-v*v,side=dot(guide,z);
        if(w2<0 || fabsf(side)<1e-7f)return p;
        V3 link=add(add(mul(x,u),mul(y,v)),mul(z,copysignf(sqrtf(w2),side)));
        if(dot(guide,link)<=0)return p;
        V3 next=add(start,link);
        if(len(sub(next,q))<1e-6f)return next;
        q=next;
    }
    return q;
}
// An accessory's first joint may be intentionally mounted inside the
// head. If the entire arc lies inside, preserve the authored clearance
// against inward movement. Neither stretch the link nor pin it to a
// world direction. Other contacts retain their full radius.
static V3 fit_contacts(V3 p,V3 start,V3 link,V3 plane,float particle,const Capsule *shapes,int count,Spring s,bool predicted){
    Capsule local[MAX_COLLIDERS];
    float reach=len(link);
    for(int i=0;i<count;i++){
        Capsule c=shapes[i];
        if(c.inside || c.radius+particle<=reach)continue;
        if(len(capsule_delta(start,c.a,c.b))+reach>=c.radius+particle)continue;
        if(shapes!=local){
            memcpy(local,shapes,count*sizeof(*local));
            shapes=local;
        }
        float rest=len(capsule_delta(add(start,link),c.a,c.b));
        local[i].radius=rest-particle;
    }
    bool conflict=false;
    V3 best=fit_arc(p,start,plane,particle,shapes,count,&conflict);
    if(!conflict || dot(plane,plane)>0 || count<2)return best;
    // At a waist or hip two contact planes may each undo the other's
    // correction. Only use the joint solution inside the available swing.
    int first=-1,second=-1;
    float worst=0,other=0;
    for(int i=0;i<count;i++){
        Capsule c=shapes[i];
        if(c.inside)continue;
        float gap=c.radius+particle-len(capsule_delta(best,c.a,c.b));
        if(gap>worst){second=first;other=worst;first=i;worst=gap;}
        else if(gap>other){second=i;other=gap;}
    }
    if(second<0 || worst<1e-6f)return best;
    if(s.stiffness>=1){
        if(!predicted)return best;
        // A locked mount has no free swing. Slide in the common outward
        // direction once per prediction. Allow as much travel as the
        // normal correction already required, even if only a small
        // residual remains. Opposed normals cancel without choosing a
        // side. Do not reapply the slide to an interpolated sample.
        V3 radial=unit(sub(best,start));
        Capsule a=shapes[first],b=shapes[second];
        V3 u=perpendicular(capsule_delta(best,a.a,a.b),radial);
        V3 v=perpendicular(capsule_delta(best,b.a,b.b),radial);
        if(len(u)<1e-7f || len(v)<1e-7f)return best;
        V3 bisector=add(unit(u),unit(v));
        float bound=fmaxf(len(sub(best,p)),sqrtf(worst*worst+other*other));
        V3 slide=mul(bisector,fminf(reach,bound/fmaxf(1e-7f,len(bisector))));
        V3 trial=fixed_length(start,link,add(best,slide));
        // The tangent planes tilt during a slide along a curved waist.
        trial=fit_arc(trial,start,plane,particle,shapes,count,&conflict);
        float error=overlap(trial,particle,shapes,count);
        if(error>=overlap(best,particle,shapes,count))return best;
        if(error>=1e-12f)return trial;
        // Stop at first clearance, without adding excess rigid swing.
        float lo=0,hi=1;
        for(int i=0;i<10;i++){
            float t=(lo+hi)*.5f;
            V3 mid=fixed_length(start,link,lerp(best,trial,t));
            if(overlap(mid,particle,shapes,count)<1e-12f)hi=t;
            else lo=t;
        }
        return fixed_length(start,link,lerp(best,trial,hi));
    }
    V3 better=contact_pair(best,start,particle,shapes[first],shapes[second]);
    if(len(sub(better,best))>2*reach*(1-s.stiffness)*s.weight)return best;
    return overlap(better,particle,shapes,count)<overlap(best,particle,shapes,count)?better:best;
}
static void solve_point(PointState *p,V3 start,V3 link,V4 parent,Spring s,const Particle *root,
                        int step,const Capsule *shapes,int count){
    bool integrate=root->steps>0;
    if(!integrate && !root->initial){
        // Keep both samples in the owner's frame. Reapplying stiffness
        // between ticks can pull a solved contact across a seam, injecting
        // a different velocity at 120 Hz than at the authored 60 Hz.
        p->previous=add(p->previous,root->movement);
        p->at=add(p->at,root->movement);
        return;
    }
    // A new pose has no inertial lag. A corrected parent is already
    // displaced from its input transform, so start the child at its
    // authored offset from that solution rather than inside the obstacle.
    if(root->initial && !step)p->previous=p->at=add(start,link);
    predict(p,start,link,step?ZERO:root->movement,root->force,s,integrate);
    V3 normal=ZERO;
    bool axis=s.axis>=1 && s.axis<=3;
    if(axis)normal=rotation_axis(parent,s.axis-1);
    // Newly attached chains have no prior solution. Revisit contacts once
    // after length correction, before the first fractional redraw.
    float radius=s.radius*root->scale;
    if(s.support)p->at=support_panel(fixed_length(start,link,p->at),start,link,s.side,radius,shapes[s.support-1]);
    for(int i=0;i<2;i++){
        V3 at=p->at;
        if(s.contacts)at=collide(shapes,count,at,radius,start,len(link));
        if(axis)at=add(start,perpendicular(sub(at,start),normal));
        at=fixed_length(start,link,at);
        if(s.contacts && count)at=fit_contacts(at,start,link,normal,radius,shapes,count,s,i==0);
        if(i && overlap(at,radius,shapes,count)>=overlap(p->at,radius,shapes,count))break;
        p->at=at;
        if(!root->initial || !s.contacts || !count || overlap(at,radius,shapes,count)<1e-12f)break;
    }
    if(!integrate)p->previous=p->at;
}
// Interpolate only the displayed pose when rendering faster than the
// authored simulation rate. Keep the Verlet samples intact and reapply
// link and contact constraints relative to the displayed parent.
// Interpolation between two valid particles can shorten a link or cross a
// collider. Restore those constraints for drawing without feeding the display
// position back into the next simulation step.
static V3 present_point(const PointState *p,V3 start,V3 link,V4 parent,Spring s,const Particle *root,
                        float dt,const Capsule *shapes,int count){
    // One frame ahead of the previous sample. At the authored rate
    // this reaches the current solution with no additional delay.
    float phase=root->elapsed+dt*s.rate;
    if(root->initial || !s.rate || (phase>=1 && root->steps))return p->at;
    V3 at=phase>=1?p->at:lerp(p->previous,p->at,phase);
    V3 normal=ZERO;
    if(s.axis>=1 && s.axis<=3){
        normal=rotation_axis(parent,s.axis-1);
        at=add(start,perpendicular(sub(at,start),normal));
    }
    at=fixed_length(start,link,at);
    return s.contacts && count?fit_contacts(at,start,link,normal,s.radius*root->scale,shapes,count,s,false):at;
}
static void aim_link(Actor *a,Bone *b,V4 parent,V3 local,V3 endpoint){
    V3 target=sub(endpoint,b->particle.joint.display);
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
// A free vertical drape inherits its moving anchor, not a rotation
// that would wind the loose end through the torso on a pose cut.
// Use the fitted hanging direction for its elastic target. The posed
// length, authored forces, pointer impulses and contact solve still apply.
static V3 joint_link(const Actor *a,int i,Spring *s,float scale){
    V3 link=sub(position(a,i),position(a,a->bones[i].parent));
    if(!s->radius && s->panel_radius>0 && scale>0 && len(s->side)>1e-7f){
        // At the attachment there is only the sleeve against the
        // torso. The lower spans also have the skirt underneath.
        float gap=a->bones[i].parent==s->chain?.5f*s->panel_radius:s->panel_radius;
        s->radius=gap/scale;
        return mul(unit(s->side),len(link));
    }
    s->radius=fmaxf(0,s->radius-s->pin_overlap);
    return link;
}
static void update_particles(Actor *a,float dt){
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
        p->initial=!p->ready;
        if(p->initial){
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
        if(dt>0){
            if(s.rate==0)p->steps=1;
            else{
                p->elapsed+=dt*s.rate;
                // tick caps dt at 100 ms and asset rates at 240 Hz. Consume
                // all due steps within that bound, retaining the subframe phase.
                p->steps=(int)p->elapsed;
                p->elapsed-=p->steps;
            }
        }
        if(p->steps>loops)loops=p->steps;
    }
    for(int step=0;step<loops;step++)for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        Spring s=b->spring;
        if(!b->dynamic || !s.authored)continue;
        Particle *root=&a->bones[s.chain].particle,*p=&b->particle;
        // Re-presenting a solved pose must not pull joints back toward
        // the animated rest links without a corresponding contact pass.
        if(!dt && !root->initial)continue;
        if(step && step>=root->steps)continue;
        if(!s.root && b->parent>=0){
            Bone *parent=a->bones+b->parent;
            if(parent->spring.chain!=s.chain || !parent->particle.ready)continue;
            V3 link=joint_link(a,i,&s,root->scale);
            if(s.support)s.side=dir(a->bones[a->collider[s.support-1].joint].world,s.side);
            solve_point(&p->joint,parent->particle.joint.at,link,parent->particle.rotation,s,root,step,shapes,a->colliders);
        }
        s.support=0;
        s.radius=b->spring.radius;
        if(!b->children && len(p->tip_local)>0)
            solve_point(&p->tip,p->joint.at,dir(b->world,p->tip_local),p->rotation,s,root,step,shapes,a->colliders);
    }
    for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        Spring s=b->spring;
        if(!b->dynamic || !s.authored)continue;
        Particle *root=&a->bones[s.chain].particle,*p=&b->particle;
        if(!dt && !root->initial)continue;
        p->joint.display=p->joint.at;
        if(!s.root && b->parent>=0){
            Bone *parent=a->bones+b->parent;
            if(parent->spring.chain!=s.chain || !parent->particle.ready)continue;
            V3 link=joint_link(a,i,&s,root->scale);
            p->joint.display=present_point(&p->joint,parent->particle.joint.display,link,parent->particle.rotation,s,root,dt,shapes,a->colliders);
        }
        s.radius=b->spring.radius;
        if(!b->children && len(p->tip_local)>0)
            p->tip.display=present_point(&p->tip,p->joint.display,dir(b->world,p->tip_local),p->rotation,s,root,dt,shapes,a->colliders);
    }
    // Apply one world-space endpoint per joint. Rotate the parent only
    // when it has a single child, never pivot a whole fork toward one tip.
    for(int i=0;i<a->nb;i++){
        Bone *b=a->bones+i;
        V4 rotation=b->parent>=0?a->bones[b->parent].particle.rotation:IDQ;
        Mat parent=b->parent>=0?a->bones[b->parent].world:identity();
        if(b->particle.ready && !b->spring.root){
            V3 local=point(inverse(parent),b->particle.joint.display);
            if(len(local)<10)b->pose.t=local;
        }
        if(b->particle.ready && b->children==1 && i+1<a->nb){
            Bone *child=b+1;
            if(child->parent==i && child->particle.ready && child->spring.chain==b->spring.chain)
                aim_link(a,b,rotation,child->pose.t,child->particle.joint.display);
        }else if(b->particle.ready && !b->children && len(b->particle.tip_local)>0)
            aim_link(a,b,rotation,b->particle.tip_local,b->particle.tip.display);
        b->particle.rotation=qnorm(qmul(rotation,b->pose.r));
        b->world=mm(parent,transform(b->pose));
    }
}
// Unauthored fallback links respond
// to limb contact and motion, without applying extra wind to authored hair.
static void dynamics(Actor *a,Motion *m,float dt) {
    m->step+=dt;
    int steps=(int)(m->step*60.f);
    m->step-=steps/60.f;
    update_particles(a,dt);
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
            Limb *g=m->limbs+h;
            if(g->end<0 || g->mid<0)continue;
            V3 start=position(a,g->mid),arm=sub(position(a,g->end),start);
            float t=clampf(dot(arm,sub(p,start))/fmaxf(dot(arm,arm),1e-6f),0,1);
            V3 to=sub(p,add(start,mul(arm,t)));
            float gap=.043f+fminf(s.radius,.035f)-len(to);
            if(gap>0 && len(to)>.0001f)
                goal=add(goal,mul(cross(along,unit(to)),fminf(.1f,gap/fmaxf(length,.08f))));
        }
        if(len(goal)>.22f)goal=mul(unit(goal),.22f);
        Mat parent=a->bones[b->parent].world;
        V3 lock=ZERO;
        if(s.axis>=1 && s.axis<=3)lock=unit(column(parent,s.axis-1));
        // Measure motion at the unmodified endpoint.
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
static float blink_random(Blink *b){
    b->seed=1664525u*b->seed+1013904223u;
    return (b->seed>>8)*(1.f/16777216.f);
}
static float blink_rate(const Actor *a,Motion *m,float dt){
    enum { START, WAITING, CLOSING, OPENING };
    Blink *b=&m->lids;
    if(!m->blink || m->eyes!=EYES_MOTION){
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
// Start each update from the sampled local transforms. Apply secondary
// motion last so the next sample cannot accumulate last frame's deflection.
static void tick(Actor *a,Motion *m,const Clip *clip,float dt) {
    if(m->cut){
        // A menu selection teleports every anchor. Start secondary motion
        // on the new pose so the jump cannot become a velocity or sweep.
        reset_dynamics(a);
        m->step=0;
        m->cut=false;
        dt=0;
    }
    dt=clampf(dt,0,.1f);
    m->time+=dt;
    sample(a,clip,m->time);
    float rate=blink_rate(a,m,dt);
    a->brow=1-face_open(1-a->rest_brow,a->independent_brow?1:rate);
    world_pose(a);
    update_gaze(a,rate);
    if(m->eyes!=EYES_MOTION){
        a->eyelids[0]=m->eyes==EYES_HALF?.5f:(m->eyes==EYES_CLOSED || m->eyes==EYES_LEFT);
        a->eyelids[1]=m->eyes==EYES_HALF?.5f:(m->eyes==EYES_CLOSED || m->eyes==EYES_RIGHT);
    }
    if(m->physics)dynamics(a,m,dt);
}
void motion_update(Actor *a,Motion *m,const Clip *clip,float dt){
    if(clip && m->current==DEFAULT_POSE)m->current=0;
    tick(a,m,clip,dt);
}
void choose_clip(Motion *m,int next){
    if((unsigned)next>DEFAULT_POSE || m->current==next)return;
    m->cut=true;
    m->current=next;
    m->time=0;
}
void play(Actor *a,Motion *m,const Clip clips[NATIVE_CLIPS],float dt){
    tick(a,m,display_clip(clips,m->current),dt);
}
