#include "actor.h"

// The front preset is relative to the head, independent of the viewer
// camera. Its target and the eye positions do not have the same height.
static int node(const Prefab *p,const char *name){
    for(int i=0;i<p->count;i++)if(!strcmp(p->j[i].name,name))return i;
    return -1;
}
static bool controller(EyeRig *rig,Actor *a,Prefab *p,Field f,int pattern){
    Array states=array(field(f,"eyeTypeStates")),eyes=array(field(f,"eyeObjs"));
    if(eyes.n!=2 || pattern<0 || pattern>=states.n)return false;
    Field state=element(states,pattern);
    if(number(field(state,"lookType"))!=3 || !number(field(f,"correct")))return false;
    int front=node(p,"n_cam_front"),center=joint_id(p,pointer(field(f,"trfCenter")));
    if(front<0 || center<0)return false;
    EyeRig g={.root=bone(a,"cf_s_head"),.center=bone(a,p->j[center].name),
        .front=unit(column(p->j[front].world,2)),.distance=real(field(state,"forntTagDis")),
        .separation=real(field(f,"centerEyeLength")),.threshold=real(field(state,"thresholdAngleDifference")),
        .bend=real(field(state,"bendingMultiplier")),.lag=real(field(state,"maxAngleDifference")),
        .low=real(field(state,"minBendingAngle")),.high=real(field(state,"maxBendingAngle")),
        .up=real(field(state,"upBendingAngle")),.down=real(field(state,"downBendingAngle"))};
    if(g.root<0 || g.center<0 || !(g.front.z>0 && g.distance>0 && g.distance<=100 &&
       g.separation>=0 && g.separation<1 && g.low<0 && g.high>0 && g.low>=-180 && g.high<=180 &&
       g.up<0 && g.down>0 && g.up>=-180 && g.down<=180 && g.bend>0 && g.bend<=10 &&
       g.threshold>=0 && g.threshold<=180 && g.lag>=0 && g.lag<=180))return false;
    for(int side=0;side<2;side++){
        Field eye=element(eyes,side);
        int target=joint_id(p,pointer(field(eye,"eyeTransform")));
        if(target<0 || p->j[target].parent<0 || number(field(eye,"eyeLR"))!=side)return false;
        // Custom faces often omit EyeTarget. It is a helper on the
        // pre-tilt pivot, not the rotated iris skinning joint.
        int parent=p->j[target].parent;
        g.pivot[side]=bone(a,p->j[parent].name);
        if(g.pivot[side]<0)return false;
        g.offset[side]=p->j[target].rest.t;
    }
    *rig=g;
    return true;
}
void read_eye_rig(Actor *a,const char *root,int pattern){
    Unity u;
    if(!open_resource(&u,root,"studio/base/00.unity3d"))return;
    Prefab p;
    if(prefab_read(&p,&u,"p_cf_head_bone")){
        Array parts=array(field(fields(&u,p.j[0].go),"m_Component"));
        while(parts.n){
            Object *obj=object(&u,pointer(next_field(&parts)));
            if(obj && obj->type->id==114 && controller(&a->eyes,a,&p,fields(&u,obj),pattern))break;
        }
        prefab_free(&p);
    }
    unity_close(&u);
}
// Directions use rotation only. Eye locations must include non-uniform
// scale from head customization and any per-coordinate bone edits.
static Mat orientation(const Actor *a,int index){
    V4 q=IDQ;
    for(int i=index;i>=0;i=a->bones[i].parent)q=qmul(a->bones[i].pose.r,q);
    return transform((TRS){ZERO,qnorm(q),ONE});
}
static float bend(const EyeRig *r,float angle){
    float degrees=fabsf(angle)*180/PI;
    float softened=fmaxf(0,degrees-r->threshold)*r->bend;
    return copysignf(fmaxf(softened,degrees-r->lag),angle);
}
V3 forward_gaze(const Actor *a){
    const EyeRig *g=&a->eyes;
    if(!g->distance)return ZERO;
    Mat root=a->bones[g->root].world,center=a->bones[g->center].world;
    V3 aim=dir(orientation(a,g->root),g->front);
    V3 target=add(column(root,3),mul(aim,g->distance));
    V3 local=point(inverse(center),target);
    if(local.z<.5f){local.z=.5f;target=point(center,local);}
    V3 right=unit(cross(v(0,1,0),sub(target,column(center,3))));
    float lateral=g->separation*len(column(center,0));
    V3 rate=ZERO;
    for(int i=0;i<2;i++){
        Mat axes=orientation(a,g->pivot[i]);
        V3 eye=point(a->bones[g->pivot[i]].world,g->offset[i]);
        V3 to=sub(add(target,mul(right,i?lateral:-lateral)),eye);
        V3 d=dir(inverse(axes),to);
        float yaw=bend(g,atan2f(d.x,d.z));
        float lo=i?-g->high:g->low,hi=i?-g->low:g->high;
        float h=2*clampf((yaw-lo)/(hi-lo),0,1)-1;
        if(i)rate.z=h;
        else{
            float pitch=bend(g,atan2f(-d.y,hypotf(d.x,d.z)));
            rate.x=h;
            rate.y=clampf(pitch/(pitch<0?-g->up:g->down),-1,1);
        }
    }
    return rate;
}
void update_gaze(Actor *a,V3 look,float blink){
    V3 g=forward_gaze(a);
    a->eye_look=v(clampf(g.x+look.x,-1,1),clampf(g.y+look.y,-1,1),clampf(g.z+look.x,-1,1));
    V3 correct=a->lid_correction;
    float maximum=1-a->rest_lids;
    float pitch=a->eye_look.y;
    float lift=(pitch<0?correct.x:-correct.y)*sqrtf(fabsf(pitch));
    lift-=correct.z*sqrtf(fabsf(a->eye_look.x));
    lift=clampf(lift,-fmaxf(correct.y,correct.z),correct.x);
    float open=fminf(maximum,1-correct.x)+maximum*lift;
    a->eyelids[0]=a->eyelids[1]=1-face_open(open,blink);
}
