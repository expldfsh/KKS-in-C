#include "actor.h"

// The front preset is relative to the head, independent of the viewer
// camera. Its target and the eye positions do not have the same height.
static int node(const Prefab *p,const char *name){
    for(int i=0;i<p->count;i++)if(!strcmp(p->j[i].name,name))return i;
    return -1;
}
static bool controller(EyeRig *rig,Actor *a,Prefab *p,Field f,Value status){
    int pattern=integer(member(status,"eyesLookPtn"),0);
    Array states=array(field(f,"eyeTypeStates")),eyes=array(field(f,"eyeObjs"));
    if(eyes.n!=2 || pattern<0 || pattern>=states.n)return false;
    Field state=element(states,pattern);
    int type=number(field(state,"lookType"));
    // Type 1 can also target an object from a saved scene (pattern 4).
    // Only solve an actual camera target in this single-character viewer.
    bool camera=type==1 && pattern!=4 && integer(member(status,"eyesTargetType"),0)==0;
    if((type!=3 && !camera) || !number(field(f,"correct")))return false;
    int front=node(p,"n_cam_front"),center=joint_id(p,pointer(field(f,"trfCenter")));
    if(front<0 || center<0)return false;
    EyeRig g={.root=bone(a,"cf_s_head"),.center=bone(a,p->j[center].name),
        .front=unit(column(p->j[front].world,2)),.distance=real(field(state,"forntTagDis")),
        .separation=real(field(f,"centerEyeLength")),.threshold=real(field(state,"thresholdAngleDifference")),
        .bend=real(field(state,"bendingMultiplier")),.lag=real(field(state,"maxAngleDifference")),
        .low=real(field(state,"minBendingAngle")),.high=real(field(state,"maxBendingAngle")),
        .up=real(field(state,"upBendingAngle")),.down=real(field(state,"downBendingAngle")),
        .camera=camera,.h_limit=real(field(state,"hAngleLimit")),.v_limit=real(field(state,"vAngleLimit"))};
    if(camera && !(g.h_limit>0 && g.h_limit<=180 && g.v_limit>0 && g.v_limit<=180))return false;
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
void read_eye_rig(Actor *a,Unity *u,Prefab *p,Value status){
    Array parts=array(field(fields(u,p->j[0].go),"m_Component"));
    while(parts.n){
        Object *obj=object(u,pointer(next_field(&parts)));
        if(obj && obj->type->id==114 && controller(&a->eyes,a,p,fields(u,obj),status))break;
    }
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
static V3 solve(const Actor *a,const V3 *camera){
    const EyeRig *g=&a->eyes;
    if(!g->distance)return ZERO;
    Mat root=a->bones[g->root].world,center=a->bones[g->center].world;
    Mat axesRoot=orientation(a,g->root);
    V3 origin=column(root,3);
    V3 target=add(origin,mul(dir(axesRoot,g->front),g->distance));
    if(camera){
        // Test the controller's horizontal and vertical limits separately.
        // Outside the cone the reference uses its forward helper again.
        V3 f=column(axesRoot,2),d=sub(*camera,origin);
        V3 h=unit(v(d.x,f.y,d.z)),vdir=unit(v(f.x,d.y,d.z));
        if(dot(f,h)>=cosf(g->h_limit*PI/180) && dot(f,vdir)>=cosf(g->v_limit*PI/180))
            target=*camera;
    }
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
V3 forward_gaze(const Actor *a){return solve(a,NULL);}
static V3 offset_look(V3 g,V3 look){
    return v(clampf(g.x+look.x,-1,1),clampf(g.y+look.y,-1,1),clampf(g.z+look.x,-1,1));
}
static float lid(const Actor *a,V3 gaze,float blink){
    V3 correct=a->lid_correction;
    float maximum=1-a->rest_lids;
    float pitch=gaze.y;
    float lift=(pitch<0?correct.x:-correct.y)*sqrtf(fabsf(pitch));
    lift-=correct.z*sqrtf(fabsf(gaze.x));
    lift=clampf(lift,-fmaxf(correct.y,correct.z),correct.x);
    float open=fminf(maximum,1-correct.x)+maximum*lift;
    return 1-face_open(open,blink);
}
void update_gaze(Actor *a,V3 look,float blink){
    a->eye_offset=look;
    a->blink_rate=blink;
    a->fixed_lids=false;
    a->eye_look=offset_look(forward_gaze(a),look);
    a->eyelids[0]=a->eyelids[1]=lid(a,a->eye_look,blink);
}
// Compute the camera preset per view. A second export or an orbit must
// not alter animation state or override manual and external eye poses.
V3 view_gaze(const Actor *a,V3 camera,float lids[2]){
    lids[0]=a->eyelids[0];lids[1]=a->eyelids[1];
    if(!a->eyes.camera)return a->eye_look;
    V3 g=offset_look(solve(a,&camera),a->eye_offset);
    if(!a->fixed_lids)lids[0]=lids[1]=lid(a,g,a->blink_rate);
    return g;
}
